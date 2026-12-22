#pragma once

#include <stdint.h>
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
    char setup_code[kSetupCodeLength + 1] = {};   // in setup: the network's code
};

// Setup code cycle: a white `>` then the 4 digit pairs, about 1.5 s each.
static constexpr uint32_t kSetupCodeSlotFrames = 15;

// Problem message sequence: the symbol for about 5 s, then each word frame
// for about 1 s (frames are 100 ms). Returns the 2-character text to show at
// this point, or nullptr while the symbol shows.
static constexpr uint32_t kProblemSymbolFrames = 50;
static constexpr uint32_t kProblemWordFrames = 10;
const char* problemSequenceText(ProblemSymbol symbol, ProblemWord word, uint8_t code,
                                uint32_t frame, char code_text[3]);

class Display {
public:
    void init();
    void setState(const DisplayState& state);
    void playAnimation(DisplayAnimation animation);
    void update();

private:
    LedMatrix* matrix_ = nullptr;
    DisplayState state_ {};
    DisplayAnimation animation_ = DisplayAnimation::NONE;
    uint32_t frame_ = 0;
    uint32_t anim_frame_ = 0;
    uint32_t problem_frame_ = 0;

    void renderState();
    void showDeparture();
    void showProblem();
    void showSetup();
    void problemColor(uint8_t* r, uint8_t* g, uint8_t* b) const;
};
