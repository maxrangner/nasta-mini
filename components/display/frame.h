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

// One frame pushing another off the display. The two stand side by side with
// kSlideGap dark columns between them and move one column for each step:
// at step 0 `from` is in place, at kSlideSteps `to` is. to_left = they move
// to the left, so `to` comes in from the right.
static constexpr uint8_t kSlideGap = 2;
static constexpr uint8_t kSlideSteps = Frame::kWidth + kSlideGap;

inline Frame slid(const Frame& from, const Frame& to, bool to_left, uint8_t step) {
    if (step > kSlideSteps) step = kSlideSteps;
    // The strip, left to right: the frame that leaves to the left comes first.
    const Frame& first = to_left ? from : to;
    const Frame& second = to_left ? to : from;
    const uint8_t window = to_left ? step : kSlideSteps - step;

    Frame out {};
    for (uint8_t col = 0; col < Frame::kWidth; col++) {
        const uint8_t strip_col = window + col;
        const Frame* source = nullptr;
        uint8_t source_col = 0;
        if (strip_col < Frame::kWidth) {
            source = &first;
            source_col = strip_col;
        } else if (strip_col >= Frame::kWidth + kSlideGap) {
            source = &second;
            source_col = strip_col - Frame::kWidth - kSlideGap;
        }
        if (source == nullptr) continue;
        for (uint8_t row = 0; row < Frame::kWidth; row++) {
            out.px[row * Frame::kWidth + col] = source->px[row * Frame::kWidth + source_col];
        }
    }
    return out;
}

// The frame turned upside down, for a device mounted the other way.
inline Frame rotated180(const Frame& frame) {
    Frame out {};
    for (uint8_t i = 0; i < Frame::kLedCount; i++) {
        out.px[Frame::kLedCount - 1 - i] = frame.px[i];
    }
    return out;
}
