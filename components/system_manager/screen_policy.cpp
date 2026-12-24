#include "screen_policy.h"

#include "problem_codes.h"

namespace screen {

bool operator==(const Screen& a, const Screen& b) {
    return a.state == b.state && a.symbol == b.symbol && a.word == b.word && a.code == b.code;
}

static Screen problemScreen(ProblemSymbol symbol, ProblemWord word, uint8_t code) {
    Screen screen;
    screen.state = SystemState::PROBLEM;
    screen.symbol = symbol;
    screen.word = word;
    screen.code = code;
    return screen;
}

static Screen stateScreen(SystemState state) {
    Screen screen;
    screen.state = state;
    return screen;
}

Screen decide(const Inputs& in) {
    // A SystemManager failure (saving settings) shows even in setup.
    if (in.local_problem_code != 0) {
        return problemScreen(ProblemSymbol::CROSS, ProblemWord::CODE, in.local_problem_code);
    }
    if (in.status == NetworkStatus::SETUP) {
        return stateScreen(SystemState::SETUP);
    }
    if (in.status == NetworkStatus::SETUP_ERROR) {
        return problemScreen(ProblemSymbol::CROSS, ProblemWord::NONE, 0);
    }
    // Setup closed after wrong codes on a box without settings: open setup
    // again with the button.
    if (in.status == NetworkStatus::SETUP_LOCKED) {
        return problemScreen(ProblemSymbol::BANG, ProblemWord::NONE, 0);
    }

    // `!`: go to setup. Wins over everything else.
    if (in.problem == ProblemArea::SETUP_NEEDED) {
        return problemScreen(ProblemSymbol::BANG, ProblemWord::NONE, in.problem_code);
    }
    if (in.repeated_crashes) {
        return problemScreen(ProblemSymbol::BANG, ProblemWord::NONE, policy::kCodeRepeatedRestarts);
    }

    // Internal failure: `x` and the code, no word.
    if (in.problem == ProblemArea::DEVICE) {
        return problemScreen(ProblemSymbol::CROSS, ProblemWord::CODE, in.problem_code);
    }

    if (in.data_age_ms < kFreshDataMs) {
        if (in.has_fetched) {
            return stateScreen(in.has_departure ? SystemState::DEPARTURES : SystemState::NO_DEPARTURES);
        }
        // No data yet since start: spinner, or the "connected" mark while
        // the first fetch runs (as before).
        return stateScreen(in.status == NetworkStatus::CONNECTED ? SystemState::CONNECTED
                                                                 : SystemState::CONNECTING);
    }

    // Stale data: the lowest layer with a problem is named.
    bool wifi = in.problem == ProblemArea::WIFI ||
                (in.problem == ProblemArea::NONE && in.status == NetworkStatus::CONNECTING);
    ProblemWord word = wifi ? ProblemWord::WIFI : ProblemWord::SL;
    ProblemSymbol symbol = in.data_age_ms >= kDownMs ? ProblemSymbol::CROSS : ProblemSymbol::QUESTION;
    return problemScreen(symbol, word, in.problem_code);
}

void ScreenMachine::reset() {
    *this = ScreenMachine {};
}

Screen ScreenMachine::update(const Inputs& in, uint32_t now_ms) {
    Screen screen = decide(in);

    if (screen.state == SystemState::SETUP) {
        reset();
        return screen;
    }

    if (screen.state == SystemState::PROBLEM) {
        // Between a reconnect and the next fetch there's no known cause;
        // keep naming the one shown instead of flipping the word.
        if (problem_shown_ && in.problem == ProblemArea::NONE && in.local_problem_code == 0 &&
            !in.repeated_crashes && last_problem_.symbol == screen.symbol) {
            screen = last_problem_;
        }
        problem_shown_ = true;
        recovering_ = false;
        last_problem_ = screen;
        return screen;
    }

    if (problem_shown_) {
        if (in.consecutive_ok < kRecoveryFetches) {
            return last_problem_;
        }
        problem_shown_ = false;
        recovering_ = true;
        recovered_at_ = now_ms;
    }

    if (recovering_) {
        if (now_ms - recovered_at_ < kRecoveredMs) {
            return stateScreen(SystemState::RECOVERED);
        }
        recovering_ = false;
    }

    return screen;
}

}  // namespace screen
