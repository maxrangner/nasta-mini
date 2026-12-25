#pragma once

#include "driver/gpio.h"
#include "frame.h"
#include "led_strip.h"

// The 64 LEDs. Only sends frames: what a frame looks like is decided in
// scenes.cpp and display.cpp.
class LedMatrix {
public:
    void init();
    // Sends the frame to the LEDs if it differs from the one they show.
    void show(const Frame& frame);

private:
    static constexpr gpio_num_t kLedPin_ = GPIO_NUM_14;

    led_strip_handle_t led_strip_ = nullptr;
    Frame shown_ {};
};
