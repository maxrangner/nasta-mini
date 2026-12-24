#include "unity.h"
#include "screen_policy.h"

using namespace screen;

static Inputs freshDepartures(void) {
    Inputs in;
    in.status = NetworkStatus::DEPARTURES;
    in.has_fetched = true;
    in.data_age_ms = 1000;
    in.consecutive_ok = 5;
    in.has_departure = true;
    return in;
}

static void assertProblem(const Screen& screen, ProblemSymbol symbol, ProblemWord word) {
    TEST_ASSERT_EQUAL(SystemState::PROBLEM, screen.state);
    TEST_ASSERT_EQUAL(symbol, screen.symbol);
    TEST_ASSERT_EQUAL(word, screen.word);
}

void test_screen_fresh_data_shows_the_departure_or_z(void) {
    Inputs in = freshDepartures();
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, decide(in).state);
    in.has_departure = false;
    TEST_ASSERT_EQUAL(SystemState::NO_DEPARTURES, decide(in).state);
}

void test_screen_number_goes_after_30_s_and_question_becomes_cross_at_10_min(void) {
    Inputs in = freshDepartures();
    in.problem = ProblemArea::DATA;
    in.problem_code = 22;

    in.data_age_ms = kFreshDataMs - 1;
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, decide(in).state);

    in.data_age_ms = kFreshDataMs;
    Screen screen = decide(in);
    assertProblem(screen, ProblemSymbol::QUESTION, ProblemWord::SL);
    TEST_ASSERT_EQUAL_UINT8(22, screen.code);

    in.data_age_ms = kDownMs - 1;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::SL);
    in.data_age_ms = kDownMs;
    assertProblem(decide(in), ProblemSymbol::CROSS, ProblemWord::SL);
}

void test_screen_wifi_problem_names_wifi_not_sl(void) {
    Inputs in = freshDepartures();
    in.status = NetworkStatus::CONNECTING;
    in.problem = ProblemArea::WIFI;
    in.problem_code = 12;
    in.data_age_ms = 60000;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::WIFI);
}

void test_screen_no_data_since_start_spins_then_counts_from_start(void) {
    Inputs in;
    in.status = NetworkStatus::CONNECTING;
    in.data_age_ms = 5000;
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, decide(in).state);
    in.status = NetworkStatus::CONNECTED;
    TEST_ASSERT_EQUAL(SystemState::CONNECTED, decide(in).state);

    in.status = NetworkStatus::CONNECTING;
    in.data_age_ms = kFreshDataMs;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::WIFI);
    in.data_age_ms = kDownMs;
    assertProblem(decide(in), ProblemSymbol::CROSS, ProblemWord::WIFI);
}

void test_screen_priority_bang_then_cross_then_question(void) {
    Inputs in = freshDepartures();
    in.data_age_ms = 60000;
    in.problem = ProblemArea::DATA;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::SL);

    in.problem = ProblemArea::DEVICE;
    in.problem_code = 51;
    assertProblem(decide(in), ProblemSymbol::CROSS, ProblemWord::CODE);

    in.problem = ProblemArea::SETUP_NEEDED;
    in.problem_code = 43;
    Screen screen = decide(in);
    assertProblem(screen, ProblemSymbol::BANG, ProblemWord::NONE);
    TEST_ASSERT_EQUAL_UINT8(43, screen.code);

    // `!` even with fresh data.
    in = freshDepartures();
    in.repeated_crashes = true;
    screen = decide(in);
    assertProblem(screen, ProblemSymbol::BANG, ProblemWord::NONE);
    TEST_ASSERT_EQUAL_UINT8(53, screen.code);
}

void test_screen_setup_and_save_failure(void) {
    Inputs in;
    in.status = NetworkStatus::SETUP;
    TEST_ASSERT_EQUAL(SystemState::SETUP, decide(in).state);
    in.local_problem_code = 52;
    Screen screen = decide(in);
    assertProblem(screen, ProblemSymbol::CROSS, ProblemWord::CODE);
    TEST_ASSERT_EQUAL_UINT8(52, screen.code);
}

void test_screen_needs_two_good_fetches_then_shows_the_check(void) {
    ScreenMachine machine;
    Inputs in = freshDepartures();
    in.problem = ProblemArea::DATA;
    in.data_age_ms = 40000;
    in.consecutive_ok = 0;
    assertProblem(machine.update(in, 100000), ProblemSymbol::QUESTION, ProblemWord::SL);

    // One good fetch: data is fresh, but the problem screen stays.
    in.problem = ProblemArea::NONE;
    in.data_age_ms = 0;
    in.consecutive_ok = 1;
    assertProblem(machine.update(in, 101000), ProblemSymbol::QUESTION, ProblemWord::SL);

    in.consecutive_ok = 2;
    TEST_ASSERT_EQUAL(SystemState::RECOVERED, machine.update(in, 111000).state);
    TEST_ASSERT_EQUAL(SystemState::RECOVERED, machine.update(in, 111000 + kRecoveredMs - 1).state);
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, machine.update(in, 111000 + kRecoveredMs).state);
}

void test_screen_keeps_the_word_between_reconnect_and_fetch(void) {
    ScreenMachine machine;
    Inputs in = freshDepartures();
    in.status = NetworkStatus::CONNECTING;
    in.problem = ProblemArea::WIFI;
    in.data_age_ms = 40000;
    assertProblem(machine.update(in, 0), ProblemSymbol::QUESTION, ProblemWord::WIFI);

    // Wi-Fi is back, nothing fetched yet: still WI FI, not SL.
    in.status = NetworkStatus::CONNECTED;
    in.problem = ProblemArea::NONE;
    assertProblem(machine.update(in, 1000), ProblemSymbol::QUESTION, ProblemWord::WIFI);
}

void test_screen_no_check_without_a_problem_shown(void) {
    ScreenMachine machine;
    Inputs in;
    in.status = NetworkStatus::CONNECTING;
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, machine.update(in, 0).state);
    in = freshDepartures();
    in.consecutive_ok = 1;
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, machine.update(in, 1000).state);
}
