#include "display.h"
#include "led_matrix.h"

#include <ctype.h>
#include <string.h>

static LedMatrix matrix_instance {};

static constexpr uint32_t kDirectionHoldFrames_ = 5;
static constexpr uint32_t kShowCodeFrames_ = 30;
static constexpr uint32_t kLockoutFrames_ = 30;

struct DepartureColor { uint8_t red; uint8_t green; uint8_t blue; };

static uint32_t animationFrameLimit(DisplayAnimation animation) {
    switch (animation) {
        case DisplayAnimation::BOOT:            return LedMatrix::kBootFrameCount;
        case DisplayAnimation::DIRECTION_LEFT:
        case DisplayAnimation::DIRECTION_RIGHT: return kDirectionHoldFrames_;
        case DisplayAnimation::SHOW_CODE:       return kShowCodeFrames_;
        case DisplayAnimation::LOCKOUT:         return kLockoutFrames_;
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

static DepartureColor departureColorForMinutes(uint8_t departure_minutes, uint8_t walk_time_minutes) {
    static constexpr DepartureColor kColors[] = {
        {5, 0, 0},
        {5, 1, 0},
        {4, 2, 0},
        {1, 5, 0},
        {0, 5, 0},
        {5, 5, 5},
    };
    if (departure_minutes <= walk_time_minutes) return kColors[0];
    uint8_t offset = departure_minutes - walk_time_minutes;
    if (offset >= sizeof(kColors) / sizeof(kColors[0]))
        return kColors[(sizeof(kColors) / sizeof(kColors[0])) - 1];
    return kColors[offset];
}

static void formatCode(uint8_t code, char out[3]) {
    out[0] = static_cast<char>('0' + (code / 10) % 10);
    out[1] = static_cast<char>('0' + code % 10);
    out[2] = '\0';
}

const char* problemSequenceText(ProblemSymbol symbol, ProblemWord word, uint8_t code,
                                uint32_t frame, char code_text[3]) {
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

    uint32_t position = frame % (kProblemSymbolFrames + count * kProblemWordFrames);
    if (position < kProblemSymbolFrames) {
        return nullptr;
    }
    return words[(position - kProblemSymbolFrames) / kProblemWordFrames];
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
        problem_frame_ = 0;
    }
    state_ = state;
}

void Display::playAnimation(DisplayAnimation animation) {
    animation_ = animation;
    anim_frame_ = 0;
}

void Display::update() {
    matrix_->setBrightness(displayBrightnessValue(state_.brightness));
    matrix_->setRotation(state_.rotate_display_180);

    if (state_.hold_rows > 0) {
        matrix_->showHoldFill(state_.hold_rows);
    } else if (animation_ != DisplayAnimation::NONE) {
        switch (animation_) {
            case DisplayAnimation::BOOT:            matrix_->showBootFrame(anim_frame_); break;
            case DisplayAnimation::DIRECTION_LEFT:  matrix_->showDirectionLeft();        break;
            case DisplayAnimation::DIRECTION_RIGHT: matrix_->showDirectionRight();       break;
            case DisplayAnimation::SHOW_CODE: {
                char code_text[3];
                formatCode(state_.problem_code, code_text);
                uint8_t r, g, b;
                problemColor(&r, &g, &b);
                matrix_->showText(code_text, r, g, b);
                break;
            }
            case DisplayAnimation::LOCKOUT:         matrix_->showCross();             break;
            case DisplayAnimation::NONE:            break;
        }
        anim_frame_++;
        if (anim_frame_ >= animationFrameLimit(animation_)) {
            animation_ = DisplayAnimation::NONE;
            anim_frame_ = 0;
        }
    } else {
        renderState();
    }

    frame_++;
    problem_frame_++;
}

void Display::renderState() {
    switch (state_.system_state) {
        case SystemState::BOOT:           matrix_->clear();                  break;
        case SystemState::CONNECTING:     matrix_->showConnecting(frame_);   break;
        case SystemState::CONNECTED:      matrix_->showConnected();          break;
        case SystemState::SETUP:          showSetup();                       break;
        case SystemState::NO_DEPARTURES:  matrix_->showSleeping(frame_);     break;
        case SystemState::PROBLEM:        showProblem();                     break;
        case SystemState::RECOVERED:      matrix_->showCheck();              break;
        case SystemState::DEPARTURES:     showDeparture();                  break;
    }
}

// The setup code: white `>` marks the start, then the 4 pairs with a bar at
// the bottom that is full at the last one. Before the code is known, the
// setup pattern.
void Display::showSetup() {
    if (state_.setup_code[0] == '\0') {
        matrix_->showSetup(frame_);
        return;
    }

    uint32_t slot = (problem_frame_ / kSetupCodeSlotFrames) % 5;
    if (slot == 0) {
        matrix_->showStartMarker();
        return;
    }
    char pair[3] = { state_.setup_code[(slot - 1) * 2], state_.setup_code[(slot - 1) * 2 + 1], '\0' };
    uint8_t level = displayBrightnessValue(state_.brightness);
    matrix_->showText(pair, level, level, level, static_cast<uint8_t>(slot * 2));
}

// `?` yellow, `x` and `!` red; the words take the symbol's colour.
void Display::problemColor(uint8_t* r, uint8_t* g, uint8_t* b) const {
    uint8_t level = displayBrightnessValue(state_.brightness);
    *r = level;
    *g = state_.problem_symbol == ProblemSymbol::QUESTION ? level : 0;
    *b = 0;
}

void Display::showProblem() {
    char code_text[3];
    const char* text = problemSequenceText(state_.problem_symbol, state_.problem_word,
                                           state_.problem_code, problem_frame_, code_text);
    if (text != nullptr) {
        uint8_t r, g, b;
        problemColor(&r, &g, &b);
        matrix_->showText(text, r, g, b);
        return;
    }

    switch (state_.problem_symbol) {
        case ProblemSymbol::QUESTION: matrix_->showQuestion(problem_frame_); break;
        case ProblemSymbol::BANG:     matrix_->showBang(problem_frame_);     break;
        case ProblemSymbol::CROSS:
        case ProblemSymbol::NONE:     matrix_->showCross();                  break;
    }
}

void Display::showDeparture() {
    const char* text = state_.departure_text;
    uint8_t brightness = displayBrightnessValue(state_.brightness);

    if (text[0] == '\0') {
        matrix_->showDepartureUnknown();
        return;
    }

    if (looksLikeClockTime(text)) {
        matrix_->showDepartureClock(text, frame_, brightness, brightness, brightness);
        return;
    }

    while (*text == ' ') text++;

    uint8_t minutes = 0;

    if (strcmp(text, "Nu") == 0 || strcmp(text, "NU") == 0) {
        minutes = 0;
    } else if (!isdigit(static_cast<unsigned char>(*text))) {
        matrix_->showDepartureUnknown();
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

    DepartureColor color = departureColorForMinutes(minutes, state_.walk_time_minutes);
    matrix_->showDepartureMinutes(minutes, color.red, color.green, color.blue);
}
