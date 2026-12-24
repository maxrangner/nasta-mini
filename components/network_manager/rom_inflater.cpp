#include "rom_inflater.h"

#include "esp_heap_caps.h"
#include "miniz.h"   // esp_rom: declarations for the ROM's tinfl

bool RomInflater::init() {
    if (state_ != nullptr && window_ != nullptr) {
        return true;
    }
    if (state_ == nullptr) {
        state_ = static_cast<tinfl_decompressor*>(
            heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (window_ == nullptr) {
        window_ = static_cast<uint8_t*>(heap_caps_malloc(TINFL_LZ_DICT_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (state_ == nullptr || window_ == nullptr) {
        return false;
    }
    reset();
    return true;
}

void RomInflater::reset() {
    if (state_ != nullptr) {
        tinfl_init(state_);
    }
    window_position_ = 0;
    done_ = false;
}

// The window is tinfl's output buffer and its dictionary: it is filled round
// and round, and each newly written part is handed on.
bool RomInflater::feed(const uint8_t* data, size_t length, gzip::Output output, void* context) {
    if (state_ == nullptr || window_ == nullptr) {
        return false;
    }

    size_t used = 0;
    while (!done_) {
        size_t in_size = length - used;
        size_t out_size = TINFL_LZ_DICT_SIZE - window_position_;
        tinfl_status status = tinfl_decompress(state_, data + used, &in_size, window_,
                                               window_ + window_position_, &out_size,
                                               TINFL_FLAG_HAS_MORE_INPUT);
        used += in_size;

        if (out_size > 0 && !output(window_ + window_position_, out_size, context)) {
            return false;
        }
        window_position_ = (window_position_ + out_size) & (TINFL_LZ_DICT_SIZE - 1);

        if (status == TINFL_STATUS_DONE) {
            done_ = true;
        } else if (status == TINFL_STATUS_NEEDS_MORE_INPUT && used >= length) {
            return true;        // wait for the next piece
        } else if (status != TINFL_STATUS_NEEDS_MORE_INPUT && status != TINFL_STATUS_HAS_MORE_OUTPUT) {
            return false;       // bad data
        } else if (in_size == 0 && out_size == 0) {
            return false;       // no progress: never loop forever
        }
    }
    return true;
}
