#include "unity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>
#include <vector>

#include "crc32.h"
#include "display.h"
#include "display_scenarios.h"
#include "led_matrix.h"
#include "matrix_animations.h"
#include "matrix_graphics.h"

// The LEDs of the test: the last frame the display sent.
static Frame shown {};
static uint32_t show_calls = 0;

void LedMatrix::init() {
}

void LedMatrix::show(const Frame& frame) {
    shown = frame;
    show_calls++;
}

static_assert(sizeof(Frame) == 64 * 3, "a frame is the 64 LEDs' r, g, b");

static Display* display = nullptr;
static uint32_t now_ms = 0;

static void newDisplay() {
    delete display;
    display = new Display;
    display->init();
    now_ms = 0;
    shown = Frame {};
    show_calls = 0;
}

// One update now, then the clock moves on.
static void runMs(uint32_t ms, uint32_t step_ms = 100) {
    for (uint32_t passed = 0; passed < ms; passed += step_ms) {
        display->update(now_ms);
        now_ms += step_ms;
    }
}

static void showState(const DisplayState& state) {
    display->setState(state);
    display->update(now_ms);
}

static void printFrame(const Frame& frame) {
    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t col = 0; col < 8; col++) {
            const Rgb& color = frame.px[row * 8 + col];
            printf(" %02x%02x%02x", color.r, color.g, color.b);
        }
        printf("\n");
    }
}

static void assertFrame(const Frame& expected, int line) {
    if (memcmp(&expected, &shown, sizeof(Frame)) == 0) return;
    printf("expected:\n");
    printFrame(expected);
    printf("shown:\n");
    printFrame(shown);
    UNITY_TEST_FAIL(line, "the display shows another frame");
}

// The graphic in one colour, the rest dark.
static void assertGraphicAt(const uint8_t* graphic, Rgb color, int line) {
    Frame expected {};
    for (uint8_t i = 0; i < 64; i++) {
        if (graphic[i] == 1) expected.px[i] = color;
    }
    assertFrame(expected, line);
}

static void assertTextAt(const char* text, Rgb color, uint8_t bar_leds, int line) {
    uint8_t graphic[64] = {};
    drawTextGraphic(text, graphic);
    for (uint8_t col = 0; col < bar_leds; col++) graphic[56 + col] = 1;
    assertGraphicAt(graphic, color, line);
}

#define ASSERT_GRAPHIC(graphic, ...) assertGraphicAt(graphic, Rgb { __VA_ARGS__ }, __LINE__)
#define ASSERT_TEXT(text, bar_leds, ...) assertTextAt(text, Rgb { __VA_ARGS__ }, bar_leds, __LINE__)
#define ASSERT_DARK() assertFrame(Frame {}, __LINE__)

static DisplayState departureState(const char* text, uint8_t walk_minutes = 0) {
    return scenarioDeparture(text, walk_minutes, DisplayBrightness::HIGH);
}

void setUp(void) {
    newDisplay();
}

void tearDown(void) {
}

// ---- The same frames as v1.1 ----

static std::vector<uint32_t> readV11Frames() {
    std::vector<uint32_t> frames;
    FILE* file = fopen(FIXTURE_DIR "/display/v1_1_frames.txt", "r");
    TEST_ASSERT_NOT_NULL_MESSAGE(file, "test/fixtures/display/v1_1_frames.txt is missing");
    char line[128];
    while (fgets(line, sizeof(line), file) != nullptr) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        frames.push_back(static_cast<uint32_t>(strtoul(line, nullptr, 16)));
    }
    fclose(file);
    return frames;
}

static uint32_t frameCrc(const Frame& frame) {
    return crc32(0, reinterpret_cast<const uint8_t*>(&frame), sizeof(frame));
}

// Is this the frame v1.1 showed? At High it must be the very same. At Low two
// things were changed on purpose, and the frame must be v1.1's but for those:
// - the level is LED value 2 where it was 1, so halving every value gives
//   v1.1's frame;
// - a departure number has its own Low colours where v1.1 drew the High ones.
// (The setup pattern has its own values at both settings and is the same.)
static bool sameAsV11(const Frame& frame, bool low, uint32_t v11_crc) {
    if (frameCrc(frame) == v11_crc) return true;
    if (!low) return false;

    Frame halved = frame;
    for (Rgb& led : halved.px) {
        led = { static_cast<uint8_t>(led.r / 2), static_cast<uint8_t>(led.g / 2), static_cast<uint8_t>(led.b / 2) };
    }
    if (frameCrc(halved) == v11_crc) return true;

    static const Rgb kLow[6] = { {2, 0, 0}, {2, 1, 0}, {2, 2, 0}, {1, 2, 0}, {0, 2, 0}, {2, 2, 2} };
    static const Rgb kHigh[6] = { {5, 0, 0}, {5, 1, 0}, {4, 2, 0}, {1, 5, 0}, {0, 5, 0}, {5, 5, 5} };
    for (uint8_t color = 0; color < 6; color++) {
        Frame number = frame;
        for (Rgb& led : number.px) {
            if (led == kLow[color]) led = kHigh[color];
        }
        if (frameCrc(number) == v11_crc) return true;
    }
    return false;
}

// Runs the scripted screens and compares every frame with the recorded one.
// updates_per_frame > 1 updates the display more often than v1.1 did; what it
// shows at each moment must stay the same.
struct CompareRunner : ScenarioRunner {
    std::vector<uint32_t> expected;
    size_t next = 0;
    size_t compared = 0;
    uint32_t updates_per_frame = 1;
    const char* scenario = "";
    uint32_t scenario_frame = 0;

    void begin(const char* name) override {
        newDisplay();
        scenario = name;
        scenario_frame = 0;
        direction_change_until_ms = 0;
        low = false;
    }
    // Changed on purpose since v1.1, so not compared: a direction change
    // (then the arrow for 0.5 s, now a slide in and out).
    uint32_t direction_change_until_ms = 0;

    bool low = false;

    void setState(const DisplayState& state) override {
        display->setState(state);
        low = state.brightness == DisplayBrightness::LOW;
    }
    void play(DisplayAnimation animation) override {
        display->playAnimation(animation);
        bool direction_change = animation == DisplayAnimation::DIRECTION_LEFT ||
                                animation == DisplayAnimation::DIRECTION_RIGHT;
        direction_change_until_ms = direction_change ? now_ms + kDirectionChangeMs : 0;
    }
    void step(int frames) override {
        for (int i = 0; i < frames; i++) {
            TEST_ASSERT_TRUE_MESSAGE(next < expected.size(), "more frames than were recorded");
            for (uint32_t update = 0; update < updates_per_frame; update++) {
                display->update(now_ms + update * (100 / updates_per_frame));
                if (now_ms < direction_change_until_ms) {
                    continue;
                }
                compared++;
                if (!sameAsV11(shown, low, expected[next])) {
                    char message[160];
                    snprintf(message, sizeof(message),
                             "\"%s\", frame %lu (recorded frame %lu), update %lu: not the frame v1.1 showed",
                             scenario, static_cast<unsigned long>(scenario_frame),
                             static_cast<unsigned long>(next), static_cast<unsigned long>(update));
                    printFrame(shown);
                    TEST_FAIL_MESSAGE(message);
                }
            }
            now_ms += 100;
            next++;
            scenario_frame++;
        }
    }
};

void test_display_shows_the_same_frames_as_v1_1(void)
{
    CompareRunner runner;
    runner.expected = readV11Frames();
    TEST_ASSERT_TRUE(runner.expected.size() > 5000);

    runDisplayScenarios(runner);

    TEST_ASSERT_EQUAL_UINT32(runner.expected.size(), runner.next);
    // Nearly all of them are compared.
    TEST_ASSERT_TRUE(runner.compared > runner.expected.size() - 40);
}

void test_display_shows_the_same_frames_when_updated_every_20_ms(void)
{
    CompareRunner runner;
    runner.expected = readV11Frames();
    runner.updates_per_frame = 5;

    runDisplayScenarios(runner);

    TEST_ASSERT_EQUAL_UINT32(runner.expected.size(), runner.next);
}

// A display updated once a second shows, at each of those moments, what one
// updated ten times a second shows: nothing counts the updates.
void test_display_goes_by_the_clock_not_by_the_number_of_updates(void)
{
    for (SystemState system_state : { SystemState::CONNECTING, SystemState::NO_DEPARTURES, SystemState::SETUP }) {
        std::vector<Frame> often;
        newDisplay();
        display->setState(scenarioState(system_state));
        for (uint32_t ms = 0; ms <= 9000; ms += 100) {
            display->update(ms);
            if (ms % 1000 == 0) often.push_back(shown);
        }

        newDisplay();
        display->setState(scenarioState(system_state));
        for (uint32_t ms = 0; ms <= 9000; ms += 1000) {
            display->update(ms);
            assertFrame(often[ms / 1000], __LINE__);
        }
    }
}

void test_display_sends_the_frame_turned_when_rotated(void)
{
    showState(departureState("7 min"));
    Frame upright = shown;

    DisplayState rotated = departureState("7 min");
    rotated.rotate_display_180 = true;
    showState(rotated);

    for (uint8_t i = 0; i < 64; i++) {
        TEST_ASSERT_TRUE(shown.px[63 - i] == upright.px[i]);
    }
    TEST_ASSERT_TRUE(memcmp(&shown, &upright, sizeof(Frame)) != 0);
}

// ---- Animations ----

void test_display_boot_animation_runs_full_length_before_rendering_state(void)
{
    display->setState(scenarioState(SystemState::CONNECTED));
    display->playAnimation(DisplayAnimation::BOOT);

    for (uint32_t picture = 0; picture < 71; picture++) {
        runMs(100);
        ASSERT_GRAPHIC(kBootAnimation[picture], 5, 5, 5);
    }

    runMs(100);
    ASSERT_GRAPHIC(kOk, 0, 5, 0);
}

// ---- Direction change ----

static Frame graphicFrame(const uint8_t* graphic, Rgb color) {
    Frame frame {};
    for (uint8_t i = 0; i < 64; i++) {
        if (graphic[i] == 1) frame.px[i] = color;
    }
    return frame;
}

// The column of a frame, or dark outside it.
static Rgb at(const Frame& frame, uint8_t row, int col) {
    return col >= 0 && col < 8 ? frame.px[row * 8 + col] : Rgb {};
}

void test_slide_moves_one_frame_out_and_the_other_in(void)
{
    Frame from = graphicFrame(kNumbers[5], { 5, 0, 0 });
    Frame to = graphicFrame(kArrowLeft, { 5, 5, 5 });

    TEST_ASSERT_EQUAL_UINT8(10, kSlideSteps);
    for (uint8_t step = 0; step <= kSlideSteps; step++) {
        // To the left: `from` has moved `step` columns left, `to` follows
        // two dark columns behind it.
        Frame left = slid(from, to, true, step);
        // To the right: the mirror of that.
        Frame right = slid(from, to, false, step);
        for (uint8_t row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                Rgb from_left = at(from, row, col + step);
                Rgb to_left = at(to, row, col + step - 10);
                TEST_ASSERT_TRUE(left.px[row * 8 + col] == (from_left != Rgb {} ? from_left : to_left));

                Rgb from_right = at(from, row, col - step);
                Rgb to_right = at(to, row, col - step + 10);
                TEST_ASSERT_TRUE(right.px[row * 8 + col] == (from_right != Rgb {} ? from_right : to_right));
            }
        }
    }

    TEST_ASSERT_TRUE(memcmp(&from, &to, sizeof(Frame)) != 0);
    Frame start = slid(from, to, true, 0);
    Frame end = slid(from, to, true, kSlideSteps);
    TEST_ASSERT_EQUAL_MEMORY(&from, &start, sizeof(Frame));
    TEST_ASSERT_EQUAL_MEMORY(&to, &end, sizeof(Frame));
    end = slid(from, to, false, kSlideSteps);
    TEST_ASSERT_EQUAL_MEMORY(&to, &end, sizeof(Frame));
}

// The old number slides out and the arrow in (0.2 s), the arrow stays (0.3 s),
// then the arrow slides out and the new number in (0.2 s).
void test_display_direction_change_slides_the_arrows_way(void)
{
    for (bool to_left : { true, false }) {
        newDisplay();
        const Frame old_number = graphicFrame(kNumbers[5], { 5, 5, 5 });
        const Frame new_number = graphicFrame(kNumbers[9], { 5, 5, 5 });
        const Frame arrow = graphicFrame(to_left ? kArrowLeft : kArrowRight, { 5, 5, 5 });

        showState(departureState("5 min"));
        assertFrame(old_number, __LINE__);

        display->playAnimation(to_left ? DisplayAnimation::DIRECTION_LEFT : DisplayAnimation::DIRECTION_RIGHT);
        // The other direction's number is there at once; it shows after the arrow.
        display->setState(departureState("9 min"));

        for (uint8_t step = 0; step < kSlideSteps; step++) {
            runMs(20, 20);
            assertFrame(slid(old_number, arrow, to_left, step), __LINE__);
        }
        for (uint32_t ms = 0; ms < kArrowStaysMs; ms += 20) {
            runMs(20, 20);
            assertFrame(arrow, __LINE__);
        }
        for (uint8_t step = 0; step < kSlideSteps; step++) {
            runMs(20, 20);
            assertFrame(slid(arrow, new_number, to_left, step), __LINE__);
        }
        runMs(20, 20);
        assertFrame(new_number, __LINE__);
    }

    TEST_ASSERT_EQUAL_UINT32(200, kSlideMs);
    TEST_ASSERT_EQUAL_UINT32(700, kDirectionChangeMs);
}

// Pressed again before the change is over: what shows right then slides out.
void test_display_direction_change_again_slides_out_what_shows(void)
{
    const Frame number = graphicFrame(kNumbers[5], { 5, 5, 5 });
    const Frame left_arrow = graphicFrame(kArrowLeft, { 5, 5, 5 });
    const Frame right_arrow = graphicFrame(kArrowRight, { 5, 5, 5 });

    showState(departureState("5 min"));
    display->playAnimation(DisplayAnimation::DIRECTION_LEFT);
    runMs(80, 20);      // 4 updates: the slide is at step 3
    const Frame halfway = slid(number, left_arrow, true, 3);
    assertFrame(halfway, __LINE__);

    display->playAnimation(DisplayAnimation::DIRECTION_RIGHT);
    runMs(20, 20);
    assertFrame(halfway, __LINE__);
    runMs(60, 20);
    assertFrame(slid(halfway, right_arrow, false, 3), __LINE__);
    runMs(140, 20);
    assertFrame(right_arrow, __LINE__);
}

// Z z, or the clock time moving past, slides in like a number.
void test_display_direction_change_slides_in_whatever_the_new_direction_shows(void)
{
    showState(departureState("5 min"));
    display->playAnimation(DisplayAnimation::DIRECTION_LEFT);
    display->setState(scenarioState(SystemState::NO_DEPARTURES));
    runMs(kSlideMs + kArrowStaysMs + 100, 20);      // 5 steps into the second slide

    const Frame arrow = graphicFrame(kArrowLeft, { 5, 5, 5 });
    const Frame sleeping = graphicFrame(kSleep1, { 0, 0, 5 });
    assertFrame(slid(arrow, sleeping, true, 4), __LINE__);

    runMs(120, 20);
    assertFrame(sleeping, __LINE__);
}

void test_display_show_code_animation_lasts_3_s(void)
{
    showState(scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::SL, 32));
    display->playAnimation(DisplayAnimation::SHOW_CODE);

    runMs(kShowCodeMs);
    ASSERT_TEXT("32", 0, 5, 5, 0);

    runMs(100);
    TEST_ASSERT_TRUE(shown.px[0] == Rgb {});
    Frame after = shown;
    Frame text {};
    {
        uint8_t graphic[64] = {};
        drawTextGraphic("32", graphic);
        for (uint8_t i = 0; i < 64; i++) if (graphic[i]) text.px[i] = { 5, 5, 0 };
    }
    TEST_ASSERT_TRUE(memcmp(&after, &text, sizeof(Frame)) != 0);
}

void test_display_lockout_shows_cross_for_3_s(void)
{
    showState(scenarioState(SystemState::CONNECTED));
    display->playAnimation(DisplayAnimation::LOCKOUT);

    runMs(kLockoutMs);
    ASSERT_GRAPHIC(kCross, 5, 0, 0);

    runMs(100);
    ASSERT_GRAPHIC(kOk, 0, 5, 0);
}

void test_display_hold_fill_covers_everything(void)
{
    DisplayState state = departureState("5 min");
    state.hold_rows = 3;
    showState(state);

    for (uint8_t i = 0; i < 64; i++) {
        TEST_ASSERT_TRUE(shown.px[i] == (i >= 40 ? Rgb { 5, 5, 5 } : Rgb {}));
    }

    // Also over a running animation.
    display->playAnimation(DisplayAnimation::LOCKOUT);
    runMs(100);
    TEST_ASSERT_TRUE(shown.px[0] == Rgb {});
    TEST_ASSERT_TRUE(shown.px[63] == (Rgb { 5, 5, 5 }));

    state.hold_rows = 0;
    showState(state);
    ASSERT_GRAPHIC(kCross, 5, 0, 0);
}

// ---- The ripple on a press ----

// The ring's LEDs, 0 = the middle four, 3 = the outer edge.
static bool inRing(uint8_t i, uint8_t ring) {
    static const char* const kRings[8] = {
        "33333333",
        "32222223",
        "32111123",
        "32100123",
        "32100123",
        "32111123",
        "32222223",
        "33333333",
    };
    return kRings[i / 8][i % 8] == '0' + ring;
}

void test_display_ripple_goes_out_from_the_centre_in_four_rings(void)
{
    showState(scenarioState(SystemState::BOOT));    // a dark screen
    display->playRipple();

    for (uint8_t ring = 0; ring < 4; ring++) {
        for (uint32_t ms = 0; ms < kRippleRingMs; ms += 10) {
            runMs(10, 10);
            for (uint8_t i = 0; i < 64; i++) {
                TEST_ASSERT_TRUE(shown.px[i] == (inRing(i, ring) ? Rgb { 5, 5, 5 } : Rgb {}));
            }
        }
    }

    // 0.2 s in all.
    TEST_ASSERT_EQUAL_UINT32(200, kRippleMs);
    runMs(10, 10);
    ASSERT_DARK();
}

void test_display_ripple_inverts_what_is_shown(void)
{
    showState(departureState("8 min", 4));      // green
    Frame number = shown;
    display->playRipple();

    for (uint8_t ring = 0; ring < 4; ring++) {
        runMs(kRippleRingMs, kRippleRingMs);
        for (uint8_t i = 0; i < 64; i++) {
            Rgb expected = number.px[i];
            if (inRing(i, ring)) expected = expected == Rgb {} ? Rgb { 5, 5, 5 } : Rgb {};
            TEST_ASSERT_TRUE(shown.px[i] == expected);
        }
    }

    runMs(100);
    assertFrame(number, __LINE__);
}

void test_display_ripple_shows_on_every_layer_and_at_low_brightness(void)
{
    // Over an animation.
    showState(scenarioState(SystemState::CONNECTED));
    display->playAnimation(DisplayAnimation::LOCKOUT);
    display->playRipple();
    runMs(100);
    TEST_ASSERT_TRUE(shown.px[27] == (kCross[27] == 1 ? Rgb {} : Rgb { 5, 5, 5 }));

    // Over the long-press fill: the full rows turn dark where the ring is.
    newDisplay();
    DisplayState held = departureState("8 min");
    held.hold_rows = 8;
    display->setState(held);
    display->playRipple();
    runMs(100);
    TEST_ASSERT_TRUE(shown.px[27] == Rgb {});
    TEST_ASSERT_TRUE(shown.px[0] == (Rgb { 5, 5, 5 }));

    // At Low the ring is as dim as the rest.
    newDisplay();
    DisplayState low = scenarioState(SystemState::BOOT);
    low.brightness = DisplayBrightness::LOW;
    display->setState(low);
    display->playRipple();
    runMs(100);
    TEST_ASSERT_TRUE(shown.px[27] == (Rgb { 2, 2, 2 }));
}

// A second press while the rings still go starts them again from the centre.
void test_display_ripple_starts_again_on_a_new_press(void)
{
    showState(scenarioState(SystemState::BOOT));
    display->playRipple();
    runMs(120, 20);
    TEST_ASSERT_TRUE(shown.px[27] == Rgb {});

    display->playRipple();
    runMs(20, 20);
    TEST_ASSERT_TRUE(shown.px[27] == (Rgb { 5, 5, 5 }));
}

// ---- Departures ----

void test_display_shows_minutes_for_numeric_departure_text(void)
{
    showState(departureState("12 min", 2));
    ASSERT_GRAPHIC(kNumbers[12], 5, 5, 5);
}

void test_display_shows_minutes_for_nu_departure_text(void)
{
    showState(departureState("Nu", 2));
    ASSERT_GRAPHIC(kNumbers[0], 5, 0, 0);
}

// Red when the walk can't be made, then one step for each minute to spare,
// white from five.
void test_display_colours_by_minutes_to_spare(void)
{
    struct { const char* text; uint8_t minutes; Rgb color; } rows[] = {
        { "3 min", 3, { 5, 0, 0 } },
        { "4 min", 4, { 5, 0, 0 } },
        { "5 min", 5, { 5, 1, 0 } },
        { "6 min", 6, { 4, 2, 0 } },
        { "7 min", 7, { 1, 5, 0 } },
        { "8 min", 8, { 0, 5, 0 } },
        { "9 min", 9, { 5, 5, 5 } },
        { "20 min", 20, { 5, 5, 5 } },
    };
    for (const auto& row : rows) {
        showState(departureState(row.text, 4));
        assertGraphicAt(kNumbers[row.minutes], row.color, __LINE__);
    }
}

void test_display_shows_30_plus_above_30_minutes(void)
{
    showState(departureState("30 min"));
    ASSERT_GRAPHIC(kNumbers[30], 5, 5, 5);
    showState(departureState("31 min"));
    ASSERT_GRAPHIC(kThirtyPlus, 5, 5, 5);
}

// At Low the numbers dim with everything else, and keep six colours.
void test_display_colours_by_minutes_to_spare_at_low_brightness(void)
{
    struct { const char* text; uint8_t minutes; Rgb color; } rows[] = {
        { "Nu", 0, { 2, 0, 0 } },
        { "4 min", 4, { 2, 0, 0 } },
        { "5 min", 5, { 2, 1, 0 } },
        { "6 min", 6, { 2, 2, 0 } },
        { "7 min", 7, { 1, 2, 0 } },
        { "8 min", 8, { 0, 2, 0 } },
        { "9 min", 9, { 2, 2, 2 } },
        { "20 min", 20, { 2, 2, 2 } },
    };
    for (const auto& row : rows) {
        showState(scenarioDeparture(row.text, 4, DisplayBrightness::LOW));
        assertGraphicAt(kNumbers[row.minutes], row.color, __LINE__);
    }

    // Six different colours, none brighter than 2.
    for (uint8_t a = 1; a <= 6; a++) {
        for (uint8_t b = a + 1; b <= 6; b++) {
            TEST_ASSERT_TRUE(rows[a].color != rows[b].color);
        }
    }
}

// Everything else at Low: LED value 2.
void test_display_low_brightness_is_led_value_2(void)
{
    DisplayState state = scenarioState(SystemState::CONNECTED);
    state.brightness = DisplayBrightness::LOW;
    showState(state);
    ASSERT_GRAPHIC(kOk, 0, 2, 0);

    state = scenarioProblem(ProblemSymbol::CROSS, ProblemWord::SL, 23);
    state.brightness = DisplayBrightness::LOW;
    showState(state);
    ASSERT_GRAPHIC(kCross, 2, 0, 0);

    showState(scenarioDeparture("", 0, DisplayBrightness::LOW));
    ASSERT_GRAPHIC(kQuestion, 2, 2, 0);

    state = scenarioState(SystemState::NO_DEPARTURES);
    state.brightness = DisplayBrightness::LOW;
    showState(state);
    ASSERT_GRAPHIC(kSleep1, 0, 0, 2);
}

// The clock time moves past, one column every third of a second.
void test_display_shows_clock_for_clock_departure_text(void)
{
    showState(departureState("12:34"));

    // First the "1" and the left part of the "2", white.
    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t col = 0; col < 8; col++) {
            const uint8_t* digit = col < 6 ? kNumbers[1] : kNumbers[2];
            const uint8_t digit_col = (col % 6) + 1;
            const Rgb expected = digit[row * 8 + digit_col] == 1 ? Rgb { 5, 5, 5 } : Rgb {};
            TEST_ASSERT_TRUE(shown.px[row * 8 + col] == expected);
        }
    }

    Frame start = shown;
    runMs(300);
    assertFrame(start, __LINE__);
    runMs(200);
    // One column on: every column is the one that was to its right.
    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t col = 0; col < 7; col++) {
            TEST_ASSERT_TRUE(shown.px[row * 8 + col] == start.px[row * 8 + col + 1]);
        }
    }
}

void test_display_shows_question_for_unknown_departure_text(void)
{
    showState(departureState("soon"));
    ASSERT_GRAPHIC(kQuestion, 5, 5, 0);
    showState(departureState(""));
    ASSERT_GRAPHIC(kQuestion, 5, 5, 0);
}

void test_display_shows_no_departures_for_empty_selected_direction(void)
{
    showState(scenarioState(SystemState::NO_DEPARTURES));
    ASSERT_GRAPHIC(kSleep1, 0, 0, 5);
    runMs(1100);
    ASSERT_GRAPHIC(kSleep2, 0, 0, 5);
    runMs(1000);
    ASSERT_GRAPHIC(kSleep1, 0, 0, 5);
}

// ---- Night ----

// At night everything is at LED value 1, whatever the brightness is, and the
// numbers are red whatever the minutes are.
void test_display_night_look_is_the_dimmest_and_numbers_are_red(void)
{
    for (DisplayBrightness brightness : { DisplayBrightness::HIGH, DisplayBrightness::LOW }) {
        for (const char* text : { "Nu", "4 min", "6 min", "9 min", "25 min" }) {
            DisplayState state = scenarioDeparture(text, 4, brightness);
            state.night = true;
            showState(state);
            uint8_t minutes = text[0] == 'N' ? 0 : static_cast<uint8_t>(atoi(text));
            assertGraphicAt(kNumbers[minutes], { 1, 0, 0 }, __LINE__);
        }

        // The clock time too.
        DisplayState state = scenarioDeparture("12:34", 4, brightness);
        state.night = true;
        showState(state);
        bool lit = false;
        for (const Rgb& led : shown.px) {
            TEST_ASSERT_TRUE(led == Rgb {} || led == (Rgb { 1, 0, 0 }));
            lit = lit || led != Rgb {};
        }
        TEST_ASSERT_TRUE(lit);

        // Icons keep their colours.
        state = scenarioState(SystemState::NO_DEPARTURES);
        state.brightness = brightness;
        state.night = true;
        showState(state);
        ASSERT_GRAPHIC(kSleep1, 0, 0, 1);

        state = scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::SL, 32);
        state.brightness = brightness;
        state.night = true;
        showState(state);
        ASSERT_GRAPHIC(kQuestion, 1, 1, 0);

        state = scenarioState(SystemState::RECOVERED);
        state.brightness = brightness;
        state.night = true;
        showState(state);
        ASSERT_GRAPHIC(kCheck, 0, 1, 0);
    }
}

// No LED value above 1 at night, on any screen with a clock behind it.
void test_display_night_look_never_goes_above_led_value_1(void)
{
    DisplayState states[] = {
        scenarioDeparture("7 min", 2, DisplayBrightness::HIGH),
        scenarioDeparture("23:59", 2, DisplayBrightness::HIGH),
        scenarioDeparture("", 2, DisplayBrightness::HIGH),
        scenarioState(SystemState::NO_DEPARTURES),
        scenarioState(SystemState::CONNECTING),
        scenarioState(SystemState::RECOVERED),
        scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::WIFI, 12),
        scenarioProblem(ProblemSymbol::CROSS, ProblemWord::SL, 23),
        scenarioProblem(ProblemSymbol::BANG, ProblemWord::NONE, 41),
    };
    for (DisplayState state : states) {
        newDisplay();
        state.night = true;
        display->setState(state);
        display->playAnimation(DisplayAnimation::DIRECTION_LEFT);
        for (uint32_t ms = 0; ms < 9000; ms += 20) {
            if (ms == 3000) display->playRipple();
            if (ms == 4000) display->playAnimation(DisplayAnimation::SHOW_CODE);
            state.hold_rows = ms >= 8000 ? 5 : 0;
            display->setState(state);
            display->update(ms);
            for (const Rgb& led : shown.px) {
                TEST_ASSERT_TRUE(led.r <= 1 && led.g <= 1 && led.b <= 1);
            }
        }
    }
}

// ---- Problems ----

void test_display_problem_sequence_symbol_5_s_then_words_1_s_each(void)
{
    display->setState(scenarioProblem(ProblemSymbol::CROSS, ProblemWord::WIFI, 11));

    runMs(kProblemSymbolMs);
    ASSERT_GRAPHIC(kCross, 5, 0, 0);
    runMs(kProblemWordMs);
    ASSERT_TEXT("NO", 0, 5, 0, 0);
    runMs(kProblemWordMs);
    ASSERT_TEXT("WI", 0, 5, 0, 0);
    runMs(kProblemWordMs);
    ASSERT_TEXT("FI", 0, 5, 0, 0);
    runMs(100);
    ASSERT_GRAPHIC(kCross, 5, 0, 0);
}

void test_display_problem_sequence_texts(void)
{
    char code[3];
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31, 0, code));
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31,
                                         kProblemSymbolMs - 1, code));
    TEST_ASSERT_EQUAL_STRING("SL", problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31,
                                                       kProblemSymbolMs, code));
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::QUESTION, ProblemWord::SL, 31,
                                         kProblemSymbolMs + kProblemWordMs, code));
    TEST_ASSERT_EQUAL_STRING("NO", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::SL, 31,
                                                       kProblemSymbolMs, code));
    TEST_ASSERT_EQUAL_STRING("SL", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::SL, 31,
                                                       kProblemSymbolMs + kProblemWordMs, code));
    TEST_ASSERT_EQUAL_STRING("51", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::CODE, 51,
                                                       kProblemSymbolMs, code));
    TEST_ASSERT_EQUAL_STRING("07", problemSequenceText(ProblemSymbol::CROSS, ProblemWord::CODE, 7,
                                                       kProblemSymbolMs, code));
    // `!` has no words.
    TEST_ASSERT_NULL(problemSequenceText(ProblemSymbol::BANG, ProblemWord::NONE, 41,
                                         kProblemSymbolMs, code));
}

void test_display_question_is_yellow_words(void)
{
    display->setState(scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::WIFI, 12));
    runMs(100);
    ASSERT_GRAPHIC(kQuestion, 5, 5, 0);

    runMs(kProblemSymbolMs);
    ASSERT_TEXT("WI", 0, 5, 5, 0);
}

void test_display_new_message_starts_from_its_symbol(void)
{
    display->setState(scenarioProblem(ProblemSymbol::CROSS, ProblemWord::SL, 23));
    runMs(kProblemSymbolMs + 100);
    ASSERT_TEXT("NO", 0, 5, 0, 0);

    // The same message again changes nothing.
    display->setState(scenarioProblem(ProblemSymbol::CROSS, ProblemWord::SL, 23));
    runMs(100);
    ASSERT_TEXT("NO", 0, 5, 0, 0);

    display->setState(scenarioProblem(ProblemSymbol::CROSS, ProblemWord::SL, 22));
    runMs(100);
    ASSERT_GRAPHIC(kCross, 5, 0, 0);
}

void test_display_bang_sleeping_and_check(void)
{
    // `!` hops up one row for 0.2 s every 2 s.
    display->setState(scenarioProblem(ProblemSymbol::BANG, ProblemWord::NONE, 41));
    runMs(100);
    for (uint8_t i = 0; i < 56; i++) {
        TEST_ASSERT_TRUE(shown.px[i] == (kBang[i + 8] == 1 ? Rgb { 5, 0, 0 } : Rgb {}));
    }
    runMs(200);
    ASSERT_GRAPHIC(kBang, 5, 0, 0);
    runMs(kProblemSymbolMs + 500);
    ASSERT_GRAPHIC(kBang, 5, 0, 0);

    showState(scenarioState(SystemState::RECOVERED));
    ASSERT_GRAPHIC(kCheck, 0, 5, 0);
}

// ---- Setup ----

void test_display_setup_code_cycles_marker_then_pairs(void)
{
    DisplayState state = scenarioState(SystemState::SETUP);
    display->setState(state);
    runMs(100);
    // No code yet: the setup pattern, lit in every corner or the centre.
    TEST_ASSERT_TRUE(shown.px[0] != Rgb {} || shown.px[27] != Rgb {});

    strcpy(state.setup_code, "12345678");
    display->setState(state);
    runMs(kSetupCodeSlotMs);
    ASSERT_GRAPHIC(kStartMarker, 5, 5, 5);
    runMs(kSetupCodeSlotMs);
    ASSERT_TEXT("12", 2, 5, 5, 5);
    runMs(kSetupCodeSlotMs);
    ASSERT_TEXT("34", 4, 5, 5, 5);
    runMs(kSetupCodeSlotMs);
    ASSERT_TEXT("56", 6, 5, 5, 5);
    runMs(kSetupCodeSlotMs);
    ASSERT_TEXT("78", 8, 5, 5, 5);
    runMs(100);
    ASSERT_GRAPHIC(kStartMarker, 5, 5, 5);
}

void test_display_is_dark_before_boot(void)
{
    showState(scenarioState(SystemState::BOOT));
    ASSERT_DARK();
    TEST_ASSERT_EQUAL_UINT32(1, show_calls);
}

// ---- The font ----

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
