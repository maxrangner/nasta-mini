#pragma once

#include <stdint.h>
#include "frame.h"

// What the display can show. Each scene fills the whole frame, from the time
// in ms where it moves and the colour level (the LED value: 2 at Low, 5 at
// High). No hardware here, so every scene can be tested on a PC.
namespace scene {

static constexpr uint32_t kBootMs = 7100;

void boot(Frame& frame, uint32_t ms, uint8_t level);
void connecting(Frame& frame, uint32_t ms, uint8_t level);
void connected(Frame& frame, uint8_t level);
void setupPattern(Frame& frame, uint32_t ms);
void startMarker(Frame& frame, uint8_t level);
void departureMinutes(Frame& frame, uint8_t minutes, Rgb color);
void departureClock(Frame& frame, const char* time_text, uint32_t ms, Rgb color);
void departureUnknown(Frame& frame, uint8_t level);
void sleeping(Frame& frame, uint32_t ms, uint8_t level);
void question(Frame& frame, uint32_t ms, uint8_t level);
void cross(Frame& frame, uint8_t level);
void bang(Frame& frame, uint32_t ms, uint8_t level);
void check(Frame& frame, uint8_t level);
// Two characters side by side. bar_leds lights that many LEDs of the bottom
// row, from the left.
void text(Frame& frame, const char* text, Rgb color, uint8_t bar_leds = 0);
void holdFill(Frame& frame, uint8_t rows, uint8_t level);
void arrowLeft(Frame& frame, uint8_t level);
void arrowRight(Frame& frame, uint8_t level);

// Drawn over what the frame already holds: one square ring around the centre
// (0 = the middle four LEDs, 3 = the outer edge) with its LEDs inverted.
// A dark LED turns white, a lit one goes dark.
void invertRing(Frame& frame, uint8_t ring, uint8_t level);

}
