#include "unity.h"
#include "screen_policy.h"

using namespace screen;

static Inputs freshDepartures(void) {
    Inputs in;
    in.link_up = true;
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

void test_screen_number_goes_after_60_s_and_question_becomes_cross_at_10_min(void) {
    Inputs in = freshDepartures();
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

void test_screen_only_empty_replies_for_a_minute_is_z_not_a_problem(void) {
    Inputs in = freshDepartures();
    in.problem_code = 33;
    in.consecutive_ok = 0;
    in.empty_replies = 3;
    in.empty_age_ms = 5000;
    ScreenMachine machine;

    // The number counts on for the whole minute, then Z z, never `?`.
    in.data_age_ms = kFreshDataMs - 1;
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, machine.update(in, 1000).state);
    in.data_age_ms = kFreshDataMs;
    TEST_ASSERT_EQUAL(SystemState::NO_DEPARTURES, machine.update(in, 1020).state);

    // Then nothing more from SL: the usual limits, from the last empty reply.
    in.data_age_ms = 200000;
    in.empty_age_ms = kFreshDataMs;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::SL);
    in.data_age_ms = kDownMs + 60000;
    in.empty_age_ms = kDownMs - 1;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::SL);
    in.empty_age_ms = kDownMs;
    assertProblem(decide(in), ProblemSymbol::CROSS, ProblemWord::SL);

    // Too few empty replies: `?` as for any problem.
    in.empty_replies = 2;
    in.empty_age_ms = 5000;
    in.data_age_ms = kFreshDataMs;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::SL);
}

void test_screen_wifi_problem_names_wifi_not_sl(void) {
    Inputs in = freshDepartures();
    in.link_up = false;
    in.problem_code = 12;
    in.data_age_ms = 90000;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::WIFI);
}

void test_screen_no_data_since_start_spins_then_counts_from_start(void) {
    Inputs in;
    in.link_up = false;
    in.data_age_ms = 5000;
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, decide(in).state);
    in.link_up = true;
    TEST_ASSERT_EQUAL(SystemState::CONNECTED, decide(in).state);

    in.link_up = false;
    in.data_age_ms = kFreshDataMs;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::WIFI);
    in.data_age_ms = kDownMs;
    assertProblem(decide(in), ProblemSymbol::CROSS, ProblemWord::WIFI);
}

void test_screen_priority_bang_then_cross_then_question(void) {
    Inputs in = freshDepartures();
    in.data_age_ms = 90000;
    in.problem_code = 31;
    assertProblem(decide(in), ProblemSymbol::QUESTION, ProblemWord::SL);

    in.problem_code = 51;
    assertProblem(decide(in), ProblemSymbol::CROSS, ProblemWord::CODE);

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
    in.mode = NetworkMode::SETUP;
    TEST_ASSERT_EQUAL(SystemState::SETUP, decide(in).state);
    in.local_problem_code = 52;
    Screen screen = decide(in);
    assertProblem(screen, ProblemSymbol::CROSS, ProblemWord::CODE);
    TEST_ASSERT_EQUAL_UINT8(52, screen.code);
}

void test_screen_needs_two_good_fetches_then_shows_the_check(void) {
    ScreenMachine machine;
    Inputs in = freshDepartures();
    in.problem_code = 31;
    in.data_age_ms = 70000;
    in.consecutive_ok = 0;
    assertProblem(machine.update(in, 100000), ProblemSymbol::QUESTION, ProblemWord::SL);

    // One good fetch: data is fresh, but the problem screen stays.
    in.problem_code = 0;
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
    in.link_up = false;
    in.problem_code = 12;
    in.data_age_ms = 70000;
    assertProblem(machine.update(in, 0), ProblemSymbol::QUESTION, ProblemWord::WIFI);

    // Wi-Fi is back, nothing fetched yet: still WI FI, not SL.
    in.link_up = true;
    in.problem_code = 0;
    assertProblem(machine.update(in, 1000), ProblemSymbol::QUESTION, ProblemWord::WIFI);
}

void test_screen_no_check_without_a_problem_shown(void) {
    ScreenMachine machine;
    Inputs in;
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, machine.update(in, 0).state);
    in = freshDepartures();
    in.consecutive_ok = 1;
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, machine.update(in, 1000).state);
}
