#include "display.h"
#include "led_matrix.h"
#include "scenes.h"

#include <ctype.h>
#include <string.h>

static LedMatrix matrix_instance {};

static uint32_t animationMs(DisplayAnimation animation) {
    switch (animation) {
        case DisplayAnimation::BOOT:            return scene::kBootMs;
        case DisplayAnimation::DIRECTION_LEFT:
        case DisplayAnimation::DIRECTION_RIGHT: return kDirectionChangeMs;
        case DisplayAnimation::SHOW_CODE:       return kShowCodeMs;
        case DisplayAnimation::LOCKOUT:         return kLockoutMs;
        case DisplayAnimation::NONE:            return 0;
    }
    return 0;
}

static bool looksLikeClockTime(const char* text) {
    if (text == nullptr || strlen(text) != 5) return false;
    return isdigit(static_cast<unsigned char>(text[0])) &&
           isdigit(static_cast<unsigned char>(text[1])) &&
           text[2] == ':' &&
           isdigit(static_cast<unsigned char>(text[3])) &&
           isdigit(static_cast<unsigned char>(text[4]));
}

// A departure number's colour, by the minutes to spare after the walk to the
// stop: red when it can't be made, then orange, yellow, lime, green, and
// white from five minutes. One table for each brightness, in LED values.
static constexpr uint8_t kDepartureColorCount = 6;
static constexpr Rgb kDepartureColorsHigh[kDepartureColorCount] = {
    {5, 0, 0},
    {5, 1, 0},
    {4, 2, 0},
    {1, 5, 0},
    {0, 5, 0},
    {5, 5, 5},
};
static constexpr Rgb kDepartureColorsLow[kDepartureColorCount] = {
    {2, 0, 0},
    {2, 1, 0},
    {2, 2, 0},
    {1, 2, 0},
    {0, 2, 0},
    {2, 2, 2},
};
static_assert(kDisplayBrightnessHighValue == 5 && kDisplayBrightnessLowValue == 2,
              "the departure colours are written for these two levels");

static Rgb departureColorForMinutes(uint8_t departure_minutes, uint8_t walk_time_minutes,
                                    DisplayBrightness brightness) {
    const Rgb* colors = brightness == DisplayBrightness::LOW ? kDepartureColorsLow : kDepartureColorsHigh;
    if (departure_minutes <= walk_time_minutes) return colors[0];
    uint8_t offset = departure_minutes - walk_time_minutes;
    return colors[offset < kDepartureColorCount ? offset : kDepartureColorCount - 1];
}

static void formatCode(uint8_t code, char out[3]) {
    out[0] = static_cast<char>('0' + (code / 10) % 10);
    out[1] = static_cast<char>('0' + code % 10);
    out[2] = '\0';
}

const char* problemSequenceText(ProblemSymbol symbol, ProblemWord word, uint8_t code,
                                uint32_t elapsed_ms, char code_text[3]) {
    static const char* const kQuestionWifi[] = { "WI", "FI" };
    static const char* const kQuestionSl[] = { "SL" };
    static const char* const kCrossWifi[] = { "NO", "WI", "FI" };
    static const char* const kCrossSl[] = { "NO", "SL" };

    // `!` has no words: the setup page explains.
    if (symbol == ProblemSymbol::BANG || symbol == ProblemSymbol::NONE) {
        return nullptr;
    }

    const char* const* words = nullptr;
    uint32_t count = 0;
    formatCode(code, code_text);
    const char* const code_words[] = { code_text };

    if (word == ProblemWord::WIFI) {
        words = symbol == ProblemSymbol::CROSS ? kCrossWifi : kQuestionWifi;
        count = symbol == ProblemSymbol::CROSS ? 3 : 2;
    }
    else if (word == ProblemWord::SL) {
        words = symbol == ProblemSymbol::CROSS ? kCrossSl : kQuestionSl;
        count = symbol == ProblemSymbol::CROSS ? 2 : 1;
    }
    else if (word == ProblemWord::CODE) {
        words = code_words;
        count = 1;
    }

    uint32_t position = elapsed_ms % (kProblemSymbolMs + count * kProblemWordMs);
    if (position < kProblemSymbolMs) {
        return nullptr;
    }
    return words[(position - kProblemSymbolMs) / kProblemWordMs];
}

void Display::init() {
    matrix_ = &matrix_instance;
    matrix_->init();
}

void Display::setState(const DisplayState& state) {
    // A new message starts from its symbol.
    if (state.system_state != state_.system_state ||
        state.problem_symbol != state_.problem_symbol ||
        state.problem_word != state_.problem_word ||
        state.problem_code != state_.problem_code ||
        strcmp(state.setup_code, state_.setup_code) != 0) {
        message_starting_ = true;
    }
    state_ = state;
}

void Display::playAnimation(DisplayAnimation animation) {
    animation_ = animation;
    animation_starting_ = true;
    // A direction change slides out whatever shows now.
    slide_from_ = last_frame_;
}

void Display::playRipple() {
    ripple_ = true;
    ripple_starting_ = true;
}

void Display::update(uint32_t now_ms) {
    Frame frame {};
    drawFrame(frame, now_ms);
    matrix_->show(state_.rotate_display_180 ? rotated180(frame) : frame);
}

void Display::drawFrame(Frame& frame, uint32_t now_ms) {
    if (message_starting_) {
        message_start_ms_ = now_ms;
        message_starting_ = false;
    }
    if (animation_starting_) {
        animation_start_ms_ = now_ms;
        animation_starting_ = false;
    }
    if (animation_ != DisplayAnimation::NONE &&
        now_ms - animation_start_ms_ >= animationMs(animation_)) {
        animation_ = DisplayAnimation::NONE;
    }

    if (state_.hold_rows > 0) {
        scene::holdFill(frame, state_.hold_rows, level());
    } else if (animation_ != DisplayAnimation::NONE) {
        drawAnimation(frame, now_ms - animation_start_ms_, now_ms);
    } else {
        drawState(frame, now_ms);
    }
    last_frame_ = frame;

    if (ripple_starting_) {
        ripple_start_ms_ = now_ms;
        ripple_starting_ = false;
    }
    if (ripple_ && now_ms - ripple_start_ms_ >= kRippleMs) {
        ripple_ = false;
    }
    if (ripple_) {
        scene::invertRing(frame, static_cast<uint8_t>((now_ms - ripple_start_ms_) / kRippleRingMs), level());
    }
}

void Display::drawAnimation(Frame& frame, uint32_t elapsed_ms, uint32_t now_ms) const {
    switch (animation_) {
        case DisplayAnimation::BOOT:            scene::boot(frame, elapsed_ms, level());    break;
        case DisplayAnimation::DIRECTION_LEFT:  drawDirectionChange(frame, true, elapsed_ms, now_ms);  break;
        case DisplayAnimation::DIRECTION_RIGHT: drawDirectionChange(frame, false, elapsed_ms, now_ms); break;
        case DisplayAnimation::SHOW_CODE: {
            char code_text[3];
            formatCode(state_.problem_code, code_text);
            scene::text(frame, code_text, problemColor());
            break;
        }
        case DisplayAnimation::LOCKOUT:         scene::cross(frame, level());               break;
        case DisplayAnimation::NONE:            break;
    }
}

void Display::drawDirectionChange(Frame& frame, bool to_left, uint32_t elapsed_ms, uint32_t now_ms) const {
    Frame arrow {};
    if (to_left) {
        scene::arrowLeft(arrow, level());
    } else {
        scene::arrowRight(arrow, level());
    }

    if (elapsed_ms < kSlideMs) {
        frame = slid(slide_from_, arrow, to_left, static_cast<uint8_t>(elapsed_ms / kSlideStepMs));
    } else if (elapsed_ms < kSlideMs + kArrowStaysMs) {
        frame = arrow;
    } else {
        Frame screen {};
        drawState(screen, now_ms);
        uint32_t slide_ms = elapsed_ms - kSlideMs - kArrowStaysMs;
        frame = slid(arrow, screen, to_left, static_cast<uint8_t>(slide_ms / kSlideStepMs));
    }
}

void Display::drawState(Frame& frame, uint32_t now_ms) const {
    switch (state_.system_state) {
        case SystemState::BOOT:           break;      // dark
        case SystemState::CONNECTING:     scene::connecting(frame, now_ms, level());        break;
        case SystemState::CONNECTED:      scene::connected(frame, level());                 break;
        case SystemState::SETUP:          drawSetup(frame, now_ms);                         break;
        case SystemState::NO_DEPARTURES:  scene::sleeping(frame, now_ms, level());          break;
        case SystemState::PROBLEM:        drawProblem(frame, now_ms - message_start_ms_);   break;
        case SystemState::RECOVERED:      scene::check(frame, level());                     break;
        case SystemState::DEPARTURES:     drawDeparture(frame, now_ms);                     break;
    }
}

// The setup code: white `>` marks the start, then the 4 pairs with a bar at
// the bottom that is full at the last one. Before the code is known, the
// setup pattern.
void Display::drawSetup(Frame& frame, uint32_t now_ms) const {
    if (state_.setup_code[0] == '\0') {
        scene::setupPattern(frame, now_ms);
        return;
    }

    uint32_t slot = ((now_ms - message_start_ms_) / kSetupCodeSlotMs) % 5;
    if (slot == 0) {
        scene::startMarker(frame, level());
        return;
    }
    char pair[3] = { state_.setup_code[(slot - 1) * 2], state_.setup_code[(slot - 1) * 2 + 1], '\0' };
    scene::text(frame, pair, { level(), level(), level() }, static_cast<uint8_t>(slot * 2));
}

// The colour level of everything but the departure numbers: 2 at Low, 5 at
// High, 1 at night.
uint8_t Display::level() const {
    return state_.night ? kNightLevel : displayBrightnessValue(state_.brightness);
}

// `?` yellow, `x` and `!` red; the words take the symbol's colour.
Rgb Display::problemColor() const {
    return { level(), state_.problem_symbol == ProblemSymbol::QUESTION ? level() : uint8_t(0), 0 };
}

void Display::drawProblem(Frame& frame, uint32_t elapsed_ms) const {
    char code_text[3];
    const char* text = problemSequenceText(state_.problem_symbol, state_.problem_word,
                                           state_.problem_code, elapsed_ms, code_text);
    if (text != nullptr) {
        scene::text(frame, text, problemColor());
        return;
    }

    switch (state_.problem_symbol) {
        case ProblemSymbol::QUESTION: scene::question(frame, elapsed_ms, level()); break;
        case ProblemSymbol::BANG:     scene::bang(frame, elapsed_ms, level());     break;
        case ProblemSymbol::CROSS:
        case ProblemSymbol::NONE:     scene::cross(frame, level());                break;
    }
}

void Display::drawDeparture(Frame& frame, uint32_t now_ms) const {
    const char* text = state_.departure_text;

    if (text[0] == '\0') {
        scene::departureUnknown(frame, level());
        return;
    }

    const Rgb night_color = { kNightLevel, 0, 0 };

    if (looksLikeClockTime(text)) {
        scene::departureClock(frame, text, now_ms, state_.night ? night_color : Rgb { level(), level(), level() });
        return;
    }

    while (*text == ' ') text++;

    uint8_t minutes = 0;

    if (strcmp(text, "Nu") == 0 || strcmp(text, "NU") == 0) {
        minutes = 0;
    } else if (!isdigit(static_cast<unsigned char>(*text))) {
        scene::departureUnknown(frame, level());
        return;
    } else {
        uint16_t parsed_minutes = 0;
        while (isdigit(static_cast<unsigned char>(*text))) {
            parsed_minutes = parsed_minutes * 10 + static_cast<uint8_t>(*text - '0');
            if (parsed_minutes >= 255) {
                parsed_minutes = 255;
                break;
            }
            text++;
        }
        minutes = static_cast<uint8_t>(parsed_minutes);
    }

    scene::departureMinutes(frame, minutes, state_.night
        ? night_color
        : departureColorForMinutes(minutes, state_.walk_time_minutes, state_.brightness));
}
