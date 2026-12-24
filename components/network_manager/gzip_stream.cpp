#include "gzip_stream.h"

#include <string.h>
#include "crc32.h"

namespace gzip {

// RFC 1952. The header is 10 fixed bytes and then the parts its flags name.
static constexpr uint8_t kMagic1 = 0x1F;
static constexpr uint8_t kMagic2 = 0x8B;
static constexpr uint8_t kMethodDeflate = 8;
static constexpr uint8_t kFlagHeaderCrc = 0x02;
static constexpr uint8_t kFlagExtra = 0x04;
static constexpr uint8_t kFlagName = 0x08;
static constexpr uint8_t kFlagComment = 0x10;
static constexpr uint8_t kFlagsReserved = 0xE0;
static constexpr uint32_t kFixedHeaderSize = 10;
static constexpr uint32_t kTrailerSize = 8;

static uint32_t littleEndian32(const uint8_t* bytes) {
    return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
}

void Stream::begin(Inflater* inflater, Output output, void* context) {
    *this = Stream {};
    inflater_ = inflater;
    output_ = output;
    context_ = context;
    if (inflater_ != nullptr) {
        inflater_->reset();
    }
}

bool Stream::onOutput(const uint8_t* data, size_t length, void* context) {
    auto* self = static_cast<Stream*>(context);
    self->crc_ = crc32(self->crc_, data, length);
    self->size_ += static_cast<uint32_t>(length);
    if (!self->output_(data, length, self->context_)) {
        self->output_ok_ = false;
        return false;
    }
    return true;
}

// The optional header parts come in this order.
void Stream::nextHeaderPart() {
    part_bytes_ = 0;
    if (flags_ & kFlagExtra) {
        flags_ &= ~kFlagExtra;
        part_ = Part::EXTRA_LENGTH;
    } else if (flags_ & kFlagName) {
        flags_ &= ~kFlagName;
        part_ = Part::NAME;
    } else if (flags_ & kFlagComment) {
        flags_ &= ~kFlagComment;
        part_ = Part::COMMENT;
    } else if (flags_ & kFlagHeaderCrc) {
        flags_ &= ~kFlagHeaderCrc;
        part_ = Part::HEADER_CRC;
    } else {
        part_ = Part::DATA;
    }
}

bool Stream::feed(const uint8_t* data, size_t length) {
    if (failed_ || inflater_ == nullptr || output_ == nullptr) {
        return false;
    }

    size_t used = 0;
    while (used < length && part_ != Part::DATA) {
        uint8_t byte = data[used++];
        switch (part_) {
            case Part::FIXED_HEADER: {
                bool ok = true;
                if (part_bytes_ == 0) ok = byte == kMagic1;
                if (part_bytes_ == 1) ok = byte == kMagic2;
                if (part_bytes_ == 2) ok = byte == kMethodDeflate;
                if (part_bytes_ == 3) {
                    ok = (byte & kFlagsReserved) == 0;
                    flags_ = byte;
                }
                if (!ok) {
                    failed_ = true;
                    return false;
                }
                if (++part_bytes_ == kFixedHeaderSize) {
                    nextHeaderPart();
                }
                break;
            }
            case Part::EXTRA_LENGTH:
                extra_length_ |= static_cast<uint32_t>(byte) << (8 * part_bytes_);
                if (++part_bytes_ == 2) {
                    part_bytes_ = 0;
                    part_ = Part::EXTRA;
                    if (extra_length_ == 0) {
                        nextHeaderPart();
                    }
                }
                break;
            case Part::EXTRA:
                if (++part_bytes_ == extra_length_) {
                    nextHeaderPart();
                }
                break;
            case Part::NAME:
            case Part::COMMENT:
                if (byte == 0) {
                    nextHeaderPart();
                }
                break;
            case Part::HEADER_CRC:
                if (++part_bytes_ == 2) {
                    nextHeaderPart();
                }
                break;
            case Part::DATA:
                break;
        }
    }

    if (used == length) {
        return true;
    }

    // The rest is packed data and, at the very end, the 8-byte trailer. Where
    // the packed data ends only the inflater knows, so the last 8 bytes are
    // kept aside and everything is offered to the inflater.
    const uint8_t* body = data + used;
    size_t body_length = length - used;
    data_bytes_ += static_cast<uint32_t>(body_length);
    if (body_length >= kTrailerSize) {
        memcpy(tail_, body + body_length - kTrailerSize, kTrailerSize);
    } else {
        memmove(tail_, tail_ + body_length, kTrailerSize - body_length);
        memcpy(tail_ + kTrailerSize - body_length, body, body_length);
    }

    if (!inflater_->done() && !inflater_->feed(body, body_length, onOutput, this)) {
        failed_ = true;
        return false;
    }
    return true;
}

bool Stream::finish() {
    if (failed_ || inflater_ == nullptr || part_ != Part::DATA) {
        return false;
    }
    if (!inflater_->done() || data_bytes_ < kTrailerSize) {
        return false;
    }
    return littleEndian32(tail_) == crc_ && littleEndian32(tail_ + 4) == size_;
}

}  // namespace gzip
