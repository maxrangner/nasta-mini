#pragma once

#include <stdint.h>
#include "frame.h"
#include "message_types.h"

class LedMatrix;

enum class DisplayAnimation : uint8_t {
    NONE,
    BOOT,
    DIRECTION_LEFT,
    DIRECTION_RIGHT,
    SHOW_CODE,          // the problem code for 3 s (short press on a problem)
    LOCKOUT             // red `x` for 3 s: setup closed after wrong codes
};

struct DisplayState {
    SystemState system_state = SystemState::BOOT;
    char departure_text[sizeof(Departure {}.display)] = {};
    uint8_t walk_time_minutes = 0;
    DisplayBrightness brightness = kDefaultDisplayBrightness;
    bool rotate_display_180 = false;
    ProblemSymbol problem_symbol = ProblemSymbol::NONE;    // for SystemState::PROBLEM
    ProblemWord problem_word = ProblemWord::NONE;
    uint8_t problem_code = 0;
    uint8_t hold_rows = 0;      // long-press fill, 0 = not shown
    bool night = false;         // the night look, whatever the brightness is
    char setup_code[kSetupCodeLength + 1] = {};   // in setup: the network's code
};

// Setup code cycle: a white `>` then the 4 digit pairs, 2 s each.
static constexpr uint32_t kSetupCodeSlotMs = 2000;

// Problem message sequence: the symbol for 5 s, then each word for 1 s.
// Returns the 2-character text to show this long after the message started,
// or nullptr while the symbol shows.
static constexpr uint32_t kProblemSymbolMs = 5000;
static constexpr uint32_t kProblemWordMs = 1000;
const char* problemSequenceText(ProblemSymbol symbol, ProblemWord word, uint8_t code,
                                uint32_t elapsed_ms, char code_text[3]);

// A direction change: the screen slides out and the arrow in, the arrow's
// way; the arrow stays; then the arrow slides out and the screen for the new
// direction in. A slide moves one column every 20 ms.
static constexpr uint32_t kSlideStepMs = 20;
static constexpr uint32_t kSlideMs = kSlideSteps * kSlideStepMs;       // 0.2 s
static constexpr uint32_t kArrowStaysMs = 300;
static constexpr uint32_t kDirectionChangeMs = kSlideMs + kArrowStaysMs + kSlideMs;

// How long the other short animations run.
static constexpr uint32_t kShowCodeMs = 3000;
static constexpr uint32_t kLockoutMs = 3000;

// The night look: the dimmest the LEDs can do. Everything is drawn at LED
// value 1, and the departure numbers in one colour, red: a single colour at
// value 1 is the least light an LED can give.
static constexpr uint8_t kNightLevel = 1;

// The ripple on a press: four square rings from the centre, one at a time.
static constexpr uint32_t kRippleRingMs = 50;
static constexpr uint32_t kRippleMs = 4 * kRippleRingMs;

// Builds each frame from the state and the time, in layers: the screen for
// the state, or a running animation in its place, or the long-press fill over
// everything; the press ripple goes on top of them all. Time is the caller's clock in ms; nothing counts update() calls,
// so the display looks the same however often it is updated.
class Display {
public:
    void init();
    void setState(const DisplayState& state);
    void playAnimation(DisplayAnimation animation);
    void playRipple();
    // Builds the frame for this moment and sends it to the LEDs.
    void update(uint32_t now_ms);

private:
    LedMatrix* matrix_ = nullptr;
    DisplayState state_ {};
    DisplayAnimation animation_ = DisplayAnimation::NONE;
    // An animation and a message start at the first update after they are set.
    bool animation_starting_ = false;
    uint32_t animation_start_ms_ = 0;
    bool message_starting_ = true;
    uint32_t message_start_ms_ = 0;
    Frame last_frame_ {};       // what the last update showed, without the ripple
    Frame slide_from_ {};       // the screen a direction change slides out
    bool ripple_ = false;
    bool ripple_starting_ = false;
    uint32_t ripple_start_ms_ = 0;

    void drawFrame(Frame& frame, uint32_t now_ms);
    void drawAnimation(Frame& frame, uint32_t elapsed_ms, uint32_t now_ms) const;
    void drawDirectionChange(Frame& frame, bool to_left, uint32_t elapsed_ms, uint32_t now_ms) const;
    void drawState(Frame& frame, uint32_t now_ms) const;
    void drawDeparture(Frame& frame, uint32_t now_ms) const;
    void drawProblem(Frame& frame, uint32_t elapsed_ms) const;
    void drawSetup(Frame& frame, uint32_t now_ms) const;
    uint8_t level() const;
    Rgb problemColor() const;
};
