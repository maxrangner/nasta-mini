#pragma once

#include <stddef.h>
#include <stdint.h>

// A gzip reply read in pieces: SL packs its replies about 8 times smaller
// when asked to. Pure code, host-tested; the unpacking itself is behind
// Inflater (on the device: the code in the ESP32-S3 ROM, rom_inflater.cpp).
namespace gzip {

// Gets the unpacked data piece by piece. False stops (the data is no good).
using Output = bool (*)(const uint8_t* data, size_t length, void* context);

// Unpacks raw deflate data fed in pieces.
class Inflater {
public:
    virtual ~Inflater() = default;
    virtual void reset() = 0;
    // False on bad data or when output said stop. Bytes after the end of the
    // packed data are ignored.
    virtual bool feed(const uint8_t* data, size_t length, Output output, void* context) = 0;
    // The end of the packed data was reached.
    virtual bool done() const = 0;
};

// Checks the gzip header, hands the packed data to the inflater and, at the
// end, compares the unpacked data's length and CRC-32 with the file's last
// 8 bytes. Nothing unpacked is trusted before finish() says so.
class Stream {
public:
    void begin(Inflater* inflater, Output output, void* context);
    // False: not gzip, bad packed data, or output said stop.
    bool feed(const uint8_t* data, size_t length);
    // After the last piece. True when the data was complete and the checks match.
    bool finish();
    // False once output has said stop (as opposed to bad gzip data).
    bool outputAccepted() const { return output_ok_; }
    uint32_t unpackedSize() const { return size_; }

private:
    enum class Part : uint8_t { FIXED_HEADER, EXTRA_LENGTH, EXTRA, NAME, COMMENT, HEADER_CRC, DATA };

    static bool onOutput(const uint8_t* data, size_t length, void* context);
    void nextHeaderPart();

    Inflater* inflater_ = nullptr;
    Output output_ = nullptr;
    void* context_ = nullptr;
    Part part_ = Part::FIXED_HEADER;
    uint8_t flags_ = 0;
    uint32_t part_bytes_ = 0;       // bytes read of the current header part
    uint32_t extra_length_ = 0;
    bool failed_ = false;
    bool output_ok_ = true;
    uint32_t crc_ = 0;
    uint32_t size_ = 0;
    uint8_t tail_[8] = {};          // the last 8 bytes of the data part
    uint32_t data_bytes_ = 0;
};

}  // namespace gzip
