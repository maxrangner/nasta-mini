#include "scenes.h"

#include "matrix_animations.h"
#include "matrix_graphics.h"

namespace {

// The moving scenes step 10 times a second.
constexpr uint32_t kStepMs = 100;

constexpr uint8_t kCenterRings[64] = {
    6,5,4,3,3,4,5,6,
    5,4,3,2,2,3,4,5,
    4,3,2,1,1,2,3,4,
    3,2,1,0,0,1,2,3,
    3,2,1,0,0,1,2,3,
    4,3,2,1,1,2,3,4,
    5,4,3,2,2,3,4,5,
    6,5,4,3,3,4,5,6
};

constexpr uint8_t kSetupLevels[7] = { 0, 1, 2, 4, 6, 8, 10 };

Rgb white(uint8_t level) { return { level, level, level }; }
Rgb red(uint8_t level) { return { level, 0, 0 }; }
Rgb green(uint8_t level) { return { 0, level, 0 }; }
Rgb blue(uint8_t level) { return { 0, 0, level }; }
Rgb yellow(uint8_t level) { return { level, level, 0 }; }

uint8_t lerpChannel(uint8_t from, uint8_t to, uint8_t blend) {
    const uint16_t start = static_cast<uint16_t>(from) * (255 - blend);
    const uint16_t end = static_cast<uint16_t>(to) * blend;
    return static_cast<uint8_t>((start + end) / 255);
}

Rgb rainbowColor(uint8_t level, uint8_t hue) {
    const Rgb kStops[6] = {
        { level, 0, 0 },
        { level, level, 0 },
        { 0, level, 0 },
        { 0, level, level },
        { 0, 0, level },
        { level, 0, level },
    };

    const uint16_t scaled = static_cast<uint16_t>(hue) * 6;
    const uint8_t segment = (scaled / 256) % 6;
    const uint8_t blend = scaled % 256;
    const Rgb from = kStops[segment];
    const Rgb to = kStops[(segment + 1) % 6];

    return {
        lerpChannel(from.r, to.r, blend),
        lerpChannel(from.g, to.g, blend),
        lerpChannel(from.b, to.b, blend),
    };
}

void drawGraphic(Frame& frame, const uint8_t* graphic, Rgb color) {
    for (uint8_t i = 0; i < Frame::kLedCount; i++) {
        frame.px[i] = graphic[i] == 1 ? color : Rgb {};
    }
}

void drawGraphicShifted(Frame& frame, const uint8_t* graphic, int8_t dx, int8_t dy, Rgb color) {
    for (int16_t row = 0; row < Frame::kWidth; row++) {
        for (int16_t col = 0; col < Frame::kWidth; col++) {
            const int16_t src_row = row - dy;
            const int16_t src_col = col - dx;
            const bool inside = src_row >= 0 && src_row < Frame::kWidth &&
                                src_col >= 0 && src_col < Frame::kWidth;
            const bool lit = inside && graphic[src_row * Frame::kWidth + src_col] == 1;
            frame.px[row * Frame::kWidth + col] = lit ? color : Rgb {};
        }
    }
}

// The graphics side by side, 6 columns each, moving left one column at a time.
void drawScrolled(Frame& frame, const uint8_t* const* graphics, uint8_t count, uint32_t column, Rgb color) {
    const uint8_t kPitch = 6;       // columns from one graphic to the next
    const uint8_t kFirstColumn = 1; // the graphics' own first column is empty

    for (uint8_t row = 0; row < Frame::kWidth; row++) {
        for (uint8_t col = 0; col < Frame::kWidth; col++) {
            const uint32_t logical_col = col + column;
            const uint8_t* graphic = graphics[(logical_col / kPitch) % count];
            const uint8_t graphic_col = (logical_col % kPitch) + kFirstColumn;
            const bool lit = graphic[row * Frame::kWidth + graphic_col] == 1;
            frame.px[row * Frame::kWidth + col] = lit ? color : Rgb {};
        }
    }
}

}

namespace scene {

constexpr uint32_t kBootPictures = sizeof(kBootAnimation) / sizeof(kBootAnimation[0]);
static_assert(kBootMs == kBootPictures * kStepMs, "kBootMs is the length of the boot animation");

void boot(Frame& frame, uint32_t ms, uint8_t level) {
    drawGraphic(frame, kBootAnimation[(ms / kStepMs) % kBootPictures], white(level));
}

// The work animation, going through the rainbow.
void connecting(Frame& frame, uint32_t ms, uint8_t level) {
    const uint32_t step = ms / kStepMs;
    const uint8_t hue = static_cast<uint8_t>(step * 9);
    drawGraphic(frame, kWorkAnimation[step % 4], rainbowColor(level, hue));
}

void connected(Frame& frame, uint8_t level) {
    drawGraphic(frame, kOk, green(level));
}

// White rings moving in to the centre. Its own levels, whatever the setting.
void setupPattern(Frame& frame, uint32_t ms) {
    const uint8_t phase = (ms / kStepMs) % 7;
    for (uint8_t i = 0; i < Frame::kLedCount; i++) {
        frame.px[i] = white(kSetupLevels[(kCenterRings[i] + phase) % 7]);
    }
}

// White `>` before the setup code.
void startMarker(Frame& frame, uint8_t level) {
    drawGraphic(frame, kStartMarker, white(level));
}

void departureMinutes(Frame& frame, uint8_t minutes, Rgb color) {
    drawGraphic(frame, minutes > 30 ? kThirtyPlus : kNumbers[minutes], color);
}

// "HH:MM" moving past, 3 columns a second, with a gap before it comes again.
void departureClock(Frame& frame, const char* time_text, uint32_t ms, Rgb color) {
    const uint8_t* const sequence[7] = {
        kNumbers[time_text[0] - '0'],
        kNumbers[time_text[1] - '0'],
        kColon,
        kNumbers[time_text[3] - '0'],
        kNumbers[time_text[4] - '0'],
        kBlank,
        kBlank,
    };
    drawScrolled(frame, sequence, 7, (ms / kStepMs) * 3 / 10, color);
}

void departureUnknown(Frame& frame, uint8_t level) {
    drawGraphic(frame, kQuestion, yellow(level));
}

// Z z, blue, two pictures of 1 s each.
void sleeping(Frame& frame, uint32_t ms, uint8_t level) {
    drawGraphic(frame, (ms / 1000) % 2 == 0 ? kSleep1 : kSleep2, blue(level));
}

// Yellow `?` that sways one column left and right.
void question(Frame& frame, uint32_t ms, uint8_t level) {
    static constexpr int8_t kSway[4] = { 0, 1, 0, -1 };
    drawGraphicShifted(frame, kQuestion, kSway[(ms / 600) % 4], 0, yellow(level));
}

void cross(Frame& frame, uint8_t level) {
    drawGraphic(frame, kCross, red(level));
}

// Red `!` that hops one row every 2 s.
void bang(Frame& frame, uint32_t ms, uint8_t level) {
    drawGraphicShifted(frame, kBang, 0, (ms % 2000) < 200 ? -1 : 0, red(level));
}

void check(Frame& frame, uint8_t level) {
    drawGraphic(frame, kCheck, green(level));
}

void text(Frame& frame, const char* text, Rgb color, uint8_t bar_leds) {
    uint8_t graphic[Frame::kLedCount] = {};
    drawTextGraphic(text, graphic);
    for (uint8_t col = 0; col < bar_leds && col < Frame::kWidth; col++) {
        graphic[(Frame::kWidth - 1) * Frame::kWidth + col] = 1;
    }
    drawGraphic(frame, graphic, color);
}

// Long-press progress: white rows filling from the bottom.
void holdFill(Frame& frame, uint8_t rows, uint8_t level) {
    if (rows > Frame::kWidth) rows = Frame::kWidth;
    for (uint8_t row = 0; row < Frame::kWidth; row++) {
        const bool lit = row >= Frame::kWidth - rows;
        for (uint8_t col = 0; col < Frame::kWidth; col++) {
            frame.px[row * Frame::kWidth + col] = lit ? white(level) : Rgb {};
        }
    }
}

void arrowLeft(Frame& frame, uint8_t level) {
    drawGraphic(frame, kArrowLeft, white(level));
}

void arrowRight(Frame& frame, uint8_t level) {
    drawGraphic(frame, kArrowRight, white(level));
}

void invertRing(Frame& frame, uint8_t ring, uint8_t level) {
    for (int8_t row = 0; row < Frame::kWidth; row++) {
        for (int8_t col = 0; col < Frame::kWidth; col++) {
            // Steps out from the centre, which lies between the LEDs.
            const int8_t from_row = row < 4 ? 3 - row : row - 4;
            const int8_t from_col = col < 4 ? 3 - col : col - 4;
            if ((from_row > from_col ? from_row : from_col) != ring) continue;

            Rgb& led = frame.px[row * Frame::kWidth + col];
            led = led == Rgb {} ? white(level) : Rgb {};
        }
    }
}

}
