#pragma once

#include <stdint.h>

// One LED's colour, as the values sent to the LED (0-255 each).
struct Rgb {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;

    bool operator==(const Rgb& other) const { return r == other.r && g == other.g && b == other.b; }
    bool operator!=(const Rgb& other) const { return !(*this == other); }
};

// The whole 8x8 display, row by row from the top left: px[row * 8 + col].
struct Frame {
    static constexpr uint8_t kWidth = 8;
    static constexpr uint8_t kLedCount = 64;

    Rgb px[kLedCount] {};
};

// The frame turned upside down, for a device mounted the other way.
inline Frame rotated180(const Frame& frame) {
    Frame out {};
    for (uint8_t i = 0; i < Frame::kLedCount; i++) {
        out.px[Frame::kLedCount - 1 - i] = frame.px[i];
    }
    return out;
}
