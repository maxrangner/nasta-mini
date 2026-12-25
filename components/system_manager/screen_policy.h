#pragma once

#include <stdint.h>
#include "message_types.h"

// What the display shows, decided from the network state and time
// (ERROR_DISPLAY.md). Pure logic so it can be host-tested.
namespace screen {

static constexpr uint32_t kFreshDataMs = 60 * 1000;          // the countdown shows only while the last reply is this fresh
static constexpr uint32_t kDownMs = 10 * 60 * 1000;          // `?` becomes `x` after this
static constexpr uint32_t kRecoveredMs = 1000;               // green check
static constexpr uint8_t kRecoveryFetches = 2;               // good fetches in a row before leaving a problem
static constexpr uint32_t kRepeatedCrashShowMs = 60 * 60 * 1000;  // `!` 53 clears after this much uptime

struct Inputs {
    NetworkMode mode = NetworkMode::NORMAL;
    bool link_up = false;           // Wi-Fi is connected
    uint8_t problem_code = 0;       // its range says which layer (problem_codes.h)
    bool has_fetched = false;
    uint32_t data_age_ms = 0;       // since the last good fetch, or since normal mode started
    uint8_t consecutive_ok = 0;
    bool has_departure = false;     // the selected direction has a departure
    uint8_t empty_replies = 0;      // empty lists from SL since the last good reply
    uint32_t empty_age_ms = 0;      // since the last of those
    bool repeated_crashes = false;  // `!` 53
    uint8_t local_problem_code = 0; // a SystemManager failure, e.g. 52 when saving failed
};

struct Screen {
    SystemState state = SystemState::BOOT;
    ProblemSymbol symbol = ProblemSymbol::NONE;
    ProblemWord word = ProblemWord::NONE;
    uint8_t code = 0;
};

bool operator==(const Screen& a, const Screen& b);
inline bool operator!=(const Screen& a, const Screen& b) { return !(a == b); }

// The screen for this moment, without memory of earlier screens.
Screen decide(const Inputs& in);

// Adds memory: once a problem was shown it stays until kRecoveryFetches good
// fetches in a row, then a green check shows for kRecoveredMs.
class ScreenMachine {
public:
    void reset();
    Screen update(const Inputs& in, uint32_t now_ms);

private:
    bool problem_shown_ = false;
    Screen last_problem_ {};
    bool recovering_ = false;
    uint32_t recovered_at_ = 0;
};

}  // namespace screen
