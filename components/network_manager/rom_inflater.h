#pragma once

#include "gzip_stream.h"

struct tinfl_decompressor_tag;

// Unpacks deflate data with the tinfl code in the ESP32-S3 ROM (no flash
// used). Needs about 43 KB for its state and a 32 KB window, taken from
// PSRAM once and kept.
class RomInflater : public gzip::Inflater {
public:
    // False when the memory can't be had.
    bool init();
    void reset() override;
    bool feed(const uint8_t* data, size_t length, gzip::Output output, void* context) override;
    bool done() const override { return done_; }

private:
    tinfl_decompressor_tag* state_ = nullptr;
    uint8_t* window_ = nullptr;
    size_t window_position_ = 0;
    bool done_ = false;
};
