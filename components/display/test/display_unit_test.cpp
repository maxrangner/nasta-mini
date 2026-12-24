#include "unity.h"

#include <string.h>

#include "display.h"
#include "led_matrix.h"
#include "matrix_graphics.h"

enum class RenderKind : uint8_t {
    NONE,
    CLEAR,
    BOOT,
    CONNECTING,
    CONNECTED,
    SETUP,
    DEPARTURE_MINUTES,
    DEPARTURE_CLOCK,
    DEPARTURE_UNKNOWN,
    SLEEPING,
    QUESTION,
    CROSS,
    BANG,
    CHECK,
    TEXT,
    HOLD_FILL,
    START_MARKER,
    DIRECTION_LEFT,
    DIRECTION_RIGHT
};

struct RenderCall {
    RenderKind kind = RenderKind::NONE;
    uint8_t brightness = 0;
    uint32_t frame = 0;
    uint8_t minutes = 0;
    char text[6] = {};
    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;
    uint8_t rows = 0;
    uint8_t bar_leds = 0;
};

static Display display_under_test {};
static RenderCall last_render {};
static uint8_t current_brightness = kDisplayBrightnessHighValue;

static void clearLastRender() {
    uint8_t brightness = current_brightness;
    last_render = RenderCall {};
    last_render.brightness = brightness;
}

void LedMatrix::init() {
    current_brightness = kDisplayBrightnessHighValue;
    clearLastRender();
}

void LedMatrix::setBrightness(uint8_t brightness) {
    current_brightness = brightness;
    last_render.brightness = brightness;
}

void LedMatrix::setRotation(bool rotated_180) {
    (void)rotated_180;
}

void LedMatrix::clear() {
    clearLastRender();
    last_render.kind = RenderKind::CLEAR;
}

void LedMatrix::showBootFrame(uint32_t frame) {
    clearLastRender();
    last_render.kind = RenderKind::BOOT;
    last_render.frame = frame;
}

void LedMatrix::showConnecting(uint32_t frame) {
    clearLastRender();
    last_render.kind = RenderKind::CONNECTING;
    last_render.frame = frame;
}

void LedMatrix::showConnected() {
    clearLastRender();
    last_render.kind = RenderKind::CONNECTED;
}

void LedMatrix::showSetup(uint32_t frame) {
    clearLastRender();
    last_render.kind = RenderKind::SETUP;
    last_render.frame = frame;
}

void LedMatrix::showDepartureMinutes(uint8_t minutes, uint8_t r, uint8_t g, uint8_t b) {
    clearLastRender();
    last_render.kind = RenderKind::DEPARTURE_MINUTES;
    last_render.minutes = minutes;
    last_render.red = r;
    last_render.green = g;
    last_render.blue = b;
}

void LedMatrix::showDepartureClock(const char* time_str, uint32_t frame, uint8_t r, uint8_t g, uint8_t b) {
    clearLastRender();
    last_render.kind = RenderKind::DEPARTURE_CLOCK;
    last_render.frame = frame;
    last_render.red = r;
    last_render.green = g;
    last_render.blue = b;

    if (time_str != nullptr) {
        memcpy(last_render.text, time_str, 5);
        last_render.text[5] = '\0';
    }
}

void LedMatrix::showDepartureUnknown() {
    clearLastRender();
    last_render.kind = RenderKind::DEPARTURE_UNKNOWN;
}

void LedMatrix::showSleeping(uint32_t frame) {
    clearLastRender();
    last_render.kind = RenderKind::SLEEPING;
    last_render.frame = frame;
}

void LedMatrix::showQuestion(uint32_t frame) {
    clearLastRender();
    last_render.kind = RenderKind::QUESTION;
    last_render.frame = frame;
}

void LedMatrix::showCross() {
    clearLastRender();
    last_render.kind = RenderKind::CROSS;
}

void LedMatrix::showBang(uint32_t frame) {
    clearLastRender();
    last_render.kind = RenderKind::BANG;
    last_render.frame = frame;
}

void LedMatrix::showCheck() {
    clearLastRender();
    last_render.kind = RenderKind::CHECK;
}

void LedMatrix::showText(const char* text, uint8_t r, uint8_t g, uint8_t b, uint8_t bar_leds) {
    clearLastRender();
    last_render.kind = RenderKind::TEXT;
    memcpy(last_render.text, text, 2);
    last_render.text[2] = '\0';
    last_render.bar_leds = bar_leds;
    last_render.red = r;
    last_render.green = g;
    last_render.blue = b;
}

void LedMatrix::showStartMarker() {
    clearLastRender();
    last_render.kind = RenderKind::START_MARKER;
}

void LedMatrix::showHoldFill(uint8_t rows) {
    clearLastRender();
    last_render.kind = RenderKind::HOLD_FILL;
    last_render.rows = rows;
}

void LedMatrix::showDirectionLeft() {
    clearLastRender();
    last_render.kind = RenderKind::DIRECTION_LEFT;
}

void LedMatrix::showDirectionRight() {
    clearLastRender();
    last_render.kind = RenderKind::DIRECTION_RIGHT;
}

void setUp(void)
{
    display_under_test = Display {};
    display_under_test.init();
    display_under_test.playAnimation(DisplayAnimation::NONE);
    display_under_test.setState(DisplayState {});
    current_brightness = kDisplayBrightnessHighValue;
    clearLastRender();
}

void tearDown(void)
{
}

void test_display_boot_animation_runs_full_length_before_rendering_state(void)
{
    DisplayState state {};
    state.system_state = SystemState::CONNECTING;
    display_under_test.setState(state);
    display_under_test.playAnimation(DisplayAnimation::BOOT);

    for (uint32_t frame = 0; frame < LedMatrix::kBootFrameCount; frame++) {
        clearLastRender();
        display_under_test.update();
        TEST_ASSERT_EQUAL_INT(static_cast<int>(RenderKind::BOOT), static_cast<int>(last_render.kind));
        TEST_ASSERT_EQUAL_UINT32(frame, last_render.frame);
    }

    clearLastRender();
    display_under_test.update();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(RenderKind::CONNECTING), static_cast<int>(last_render.kind));
}

void test_display_direction_animation_finishes_after_state_changes(void)
{
    DisplayState state {};
    state.system_state = SystemState::CONNECTING;
    display_under_test.setState(state);
    display_under_test.playAnimation(DisplayAnimation::DIRECTION_LEFT);

    clearLastRender();
    display_under_test.update();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(RenderKind::DIRECTION_LEFT), static_cast<int>(last_render.kind));

    state.system_state = SystemState::CONNECTED;
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(RenderKind::DIRECTION_LEFT), static_cast<int>(last_render.kind));

    bool finished = false;
    for (uint8_t i = 0; i < 10; i++) {
        clearLastRender();
        display_under_test.update();

        if (last_render.kind == RenderKind::CONNECTED) {
            finished = true;
            break;
        }

        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(RenderKind::DIRECTION_LEFT),
            static_cast<int>(last_render.kind)
        );
    }

    TEST_ASSERT_TRUE(finished);
}

void test_display_shows_minutes_for_numeric_departure_text(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "5 min", sizeof("5 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(5, last_render.minutes);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.blue);
}

void test_display_shows_minutes_for_nu_departure_text(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    memcpy(state.departure_text, "Nu", sizeof("Nu"));
    state.walk_time_minutes = 5;
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(0, last_render.minutes);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.blue);
}

void test_display_uses_white_for_departure_five_minutes_after_walk_time(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "10 min", sizeof("10 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(5, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.blue);
}

void test_display_moves_toward_green_one_minute_after_walk_time(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "6 min", sizeof("6 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(5, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(1, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.blue);
}

void test_display_uses_midpoint_color_two_minutes_after_walk_time(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "7 min", sizeof("7 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(4, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(2, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.blue);
}

void test_display_uses_green_four_minutes_after_walk_time(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "9 min", sizeof("9 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(0, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.blue);
}

void test_display_clamps_to_white_beyond_top_of_color_map(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "11 min", sizeof("11 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(5, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.blue);
}

void test_display_keeps_global_low_brightness_with_direct_color_map(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    state.brightness = DisplayBrightness::LOW;
    state.walk_time_minutes = 5;
    memcpy(state.departure_text, "9 min", sizeof("9 min"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_UINT8(kDisplayBrightnessLowValue, last_render.brightness);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_MINUTES),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_UINT8(0, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(5, last_render.green);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.blue);
}

void test_display_shows_clock_for_clock_departure_text(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    memcpy(state.departure_text, "12:34", sizeof("12:34"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_CLOCK),
        static_cast<int>(last_render.kind)
    );
    TEST_ASSERT_EQUAL_STRING("12:34", last_render.text);
}

void test_display_shows_question_for_unknown_departure_text(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    memcpy(state.departure_text, "Soon", sizeof("Soon"));
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_UNKNOWN),
        static_cast<int>(last_render.kind)
    );
}

void test_display_shows_no_departures_for_empty_selected_direction(void)
{
    DisplayState state {};
    state.system_state = SystemState::DEPARTURES;
    display_under_test.setState(state);

    clearLastRender();
    display_under_test.update();

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(RenderKind::DEPARTURE_UNKNOWN),
        static_cast<int>(last_render.kind)
    );
}

static DisplayState problemState(ProblemSymbol symbol, ProblemWord word, uint8_t code) {
    DisplayState state {};
    state.system_state = SystemState::PROBLEM;
    state.problem_symbol = symbol;
    state.problem_word = word;
    state.problem_code = code;
    return state;
}

static void runFrames(uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        display_under_test.update();
    }
}

void test_display_problem_sequence_symbol_5_s_then_words_1_s_each(void)
{
    display_under_test.setState(problemState(ProblemSymbol::CROSS, ProblemWord::WIFI, 12));

    runFrames(kProblemSymbolFrames);
    TEST_ASSERT_EQUAL(RenderKind::CROSS, last_render.kind);
    TEST_ASSERT_EQUAL_UINT8(kDisplayBrightnessHighValue, last_render.brightness);

    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::TEXT, last_render.kind);
    TEST_ASSERT_EQUAL_STRING("NO", last_render.text);
    TEST_ASSERT_EQUAL_UINT8(0, last_render.green);   // red like the `x`

    runFrames(kProblemWordFrames);
    TEST_ASSERT_EQUAL_STRING("WI", last_render.text);
    runFrames(kProblemWordFrames);
    TEST_ASSERT_EQUAL_STRING("FI", last_render.text);
    runFrames(kProblemWordFrames);
    TEST_ASSERT_EQUAL(RenderKind::CROSS, last_render.kind);
}

void test_display_problem_sequence_texts(void)
{
    char code[3];
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31, 0, code));
    TEST_ASSERT_EQUAL_STRING("SL", problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31,
                                                       kProblemSymbolFrames, code));
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31,
                                         kProblemSymbolFrames + kProblemWordFrames, code));
    TEST_ASSERT_EQUAL_STRING("NO", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::SL, 31,
                                                       kProblemSymbolFrames, code));
    TEST_ASSERT_EQUAL_STRING("51", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::CODE, 51,
                                                       kProblemSymbolFrames, code));
    TEST_ASSERT_EQUAL_STRING("07", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::CODE, 7,
                                                       kProblemSymbolFrames, code));
    // `!` has no words.
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::BANG, ProblemWord::NONE, 41,
                                         kProblemSymbolFrames, code));
}

void test_display_question_is_yellow_words(void)
{
    display_under_test.setState(problemState(ProblemSymbol::QUESTION, ProblemWord::WIFI, 11));
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::QUESTION, last_render.kind);
    runFrames(kProblemSymbolFrames);
    TEST_ASSERT_EQUAL(RenderKind::TEXT, last_render.kind);
    TEST_ASSERT_EQUAL_STRING("WI", last_render.text);
    TEST_ASSERT_EQUAL_UINT8(kDisplayBrightnessHighValue, last_render.red);
    TEST_ASSERT_EQUAL_UINT8(kDisplayBrightnessHighValue, last_render.green);
}

void test_display_new_message_starts_from_its_symbol(void)
{
    display_under_test.setState(problemState(ProblemSymbol::QUESTION, ProblemWord::SL, 31));
    runFrames(kProblemSymbolFrames + 1);
    TEST_ASSERT_EQUAL(RenderKind::TEXT, last_render.kind);

    display_under_test.setState(problemState(ProblemSymbol::QUESTION, ProblemWord::WIFI, 12));
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::QUESTION, last_render.kind);
}

void test_display_bang_sleeping_and_check(void)
{
    display_under_test.setState(problemState(ProblemSymbol::BANG, ProblemWord::NONE, 41));
    runFrames(kProblemSymbolFrames + 5);
    TEST_ASSERT_EQUAL(RenderKind::BANG, last_render.kind);

    DisplayState state {};
    state.system_state = SystemState::NO_DEPARTURES;
    display_under_test.setState(state);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::SLEEPING, last_render.kind);

    state.system_state = SystemState::RECOVERED;
    display_under_test.setState(state);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::CHECK, last_render.kind);
}

void test_display_show_code_animation_lasts_3_s(void)
{
    display_under_test.setState(problemState(ProblemSymbol::BANG, ProblemWord::NONE, 43));
    display_under_test.playAnimation(DisplayAnimation::SHOW_CODE);
    runFrames(30);
    TEST_ASSERT_EQUAL(RenderKind::TEXT, last_render.kind);
    TEST_ASSERT_EQUAL_STRING("43", last_render.text);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::BANG, last_render.kind);
}

void test_display_hold_fill_covers_everything(void)
{
    DisplayState state = problemState(ProblemSymbol::CROSS, ProblemWord::SL, 31);
    state.hold_rows = 3;
    display_under_test.setState(state);
    display_under_test.playAnimation(DisplayAnimation::DIRECTION_LEFT);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::HOLD_FILL, last_render.kind);
    TEST_ASSERT_EQUAL_UINT8(3, last_render.rows);
}

void test_display_setup_code_cycles_marker_then_pairs(void)
{
    DisplayState state {};
    state.system_state = SystemState::SETUP;
    display_under_test.setState(state);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::SETUP, last_render.kind);   // no code yet: pattern

    strcpy(state.setup_code, "12345678");
    display_under_test.setState(state);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::START_MARKER, last_render.kind);
    runFrames(kSetupCodeSlotFrames);
    TEST_ASSERT_EQUAL(RenderKind::TEXT, last_render.kind);
    TEST_ASSERT_EQUAL_STRING("12", last_render.text);
    TEST_ASSERT_EQUAL_UINT8(2, last_render.bar_leds);
    TEST_ASSERT_EQUAL_UINT8(last_render.red, last_render.blue);   // white
    runFrames(kSetupCodeSlotFrames * 3);
    TEST_ASSERT_EQUAL_STRING("78", last_render.text);
    TEST_ASSERT_EQUAL_UINT8(8, last_render.bar_leds);   // full at the last pair
    runFrames(kSetupCodeSlotFrames);
    TEST_ASSERT_EQUAL(RenderKind::START_MARKER, last_render.kind);
}

void test_display_lockout_shows_cross_for_3_s(void)
{
    DisplayState state {};
    state.system_state = SystemState::CONNECTING;
    display_under_test.setState(state);
    display_under_test.playAnimation(DisplayAnimation::LOCKOUT);
    runFrames(30);
    TEST_ASSERT_EQUAL(RenderKind::CROSS, last_render.kind);
    runFrames(1);
    TEST_ASSERT_EQUAL(RenderKind::CONNECTING, last_render.kind);
}

// Draws the text and compares rows 1-5; the other rows stay free.
static void assertTextLooksLike(const char* text, const char* const rows[5]) {
    uint8_t graphic[64] = {};
    drawTextGraphic(text, graphic);
    for (uint8_t row = 0; row < 8; row++) {
        char line[9] = {};
        for (uint8_t col = 0; col < 8; col++) {
            line[col] = graphic[row * 8 + col] == 1 ? '#' : '.';
        }
        TEST_ASSERT_EQUAL_STRING(row >= 1 && row <= 5 ? rows[row - 1] : "........", line);
    }
}

void test_text_glyphs_fit_and_look_as_agreed(void)
{
    static const char* const kWi[5] = {
        "#...#.#.",
        "#...#.#.",
        "#.#.#.#.",
        "#.#.#.#.",
        ".#.#..#.",
    };
    assertTextLooksLike("WI", kWi);
    static const char* const kFi[5] = {
        ".###.#..",
        ".#...#..",
        ".##..#..",
        ".#...#..",
        ".#...#..",
    };
    assertTextLooksLike("FI", kFi);
    static const char* const kNo[5] = {
        "#..#.###",
        "##.#.#.#",
        "#.##.#.#",
        "#..#.#.#",
        "#..#.###",
    };
    assertTextLooksLike("NO", kNo);
    static const char* const kTen[5] = {
        ".#..###.",
        "##..#.#.",
        ".#..#.#.",
        ".#..#.#.",
        "###.###.",
    };
    assertTextLooksLike("10", kTen);
}
