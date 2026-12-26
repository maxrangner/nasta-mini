#include "unity.h"

void test_retry_schedule_is_immediate_then_5_10_30_then_60_forever(void);
void test_wrong_password_on_never_connected_settings_needs_attempts_before_setup_needed(void);
void test_settings_that_connected_before_never_show_setup_needed(void);
void test_fetch_retry_waits_5_10_then_15_s_and_60_s_after_5_minutes(void);
void test_fetch_problem_codes(void);
void test_problem_areas_follow_code_ranges(void);
void test_settings_hash_tells_settings_apart_and_is_never_zero(void);
void test_repeated_crashes_needs_three_fault_runs_within_an_hour(void);
void test_wifi_test_outcome_names_the_problem(void);
void test_machine_does_nothing_before_it_is_started(void);
void test_machine_retries_immediately_then_after_5_s(void);
void test_machine_retry_delays(void);
void test_machine_link_up_and_lost_reconnects_at_once(void);
void test_machine_synchronous_error_restarts_next_time(void);
void test_machine_an_attempt_nothing_comes_of_ends_at_its_deadline(void);
void test_machine_link_check_notices_a_lost_link(void);
void test_machine_link_check_ignores_a_short_blip(void);
void test_machine_joined_without_ip_disconnects_then_connects(void);
void test_machine_comes_up_when_the_link_is_up(void);
void test_machine_comes_up_while_waiting(void);
void test_machine_no_ip_deadline_disconnects(void);
void test_machine_never_gives_up(void);
void test_machine_wrong_password_on_new_settings_shows_setup_needed(void);
void test_machine_drops_from_before_the_start_do_not_count(void);
void test_machine_a_drop_while_waiting_only_updates_the_reason(void);
void test_machine_rejoin_does_nothing_while_the_link_is_down(void);
void test_machine_rejoin_that_fails_retries_as_usual(void);
void test_machine_rejoin_restarts_without_a_problem(void);
void test_rejoin_starts_over_when_sl_answers(void);
void test_rejoin_after_5_minutes_without_sl_then_every_10(void);
void test_fetch_fail_recorded_when_it_starts_or_changes(void);
void test_single_429_gets_its_own_small_record(void);

void setUp(void)
{
}

void tearDown(void)
{
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_retry_schedule_is_immediate_then_5_10_30_then_60_forever);
    RUN_TEST(test_wrong_password_on_never_connected_settings_needs_attempts_before_setup_needed);
    RUN_TEST(test_settings_that_connected_before_never_show_setup_needed);
    RUN_TEST(test_fetch_retry_waits_5_10_then_15_s_and_60_s_after_5_minutes);
    RUN_TEST(test_fetch_problem_codes);
    RUN_TEST(test_problem_areas_follow_code_ranges);
    RUN_TEST(test_settings_hash_tells_settings_apart_and_is_never_zero);
    RUN_TEST(test_repeated_crashes_needs_three_fault_runs_within_an_hour);
    RUN_TEST(test_wifi_test_outcome_names_the_problem);
    RUN_TEST(test_machine_does_nothing_before_it_is_started);
    RUN_TEST(test_machine_retries_immediately_then_after_5_s);
    RUN_TEST(test_machine_retry_delays);
    RUN_TEST(test_machine_link_up_and_lost_reconnects_at_once);
    RUN_TEST(test_machine_synchronous_error_restarts_next_time);
    RUN_TEST(test_machine_an_attempt_nothing_comes_of_ends_at_its_deadline);
    RUN_TEST(test_machine_link_check_notices_a_lost_link);
    RUN_TEST(test_machine_link_check_ignores_a_short_blip);
    RUN_TEST(test_machine_joined_without_ip_disconnects_then_connects);
    RUN_TEST(test_machine_comes_up_when_the_link_is_up);
    RUN_TEST(test_machine_comes_up_while_waiting);
    RUN_TEST(test_machine_no_ip_deadline_disconnects);
    RUN_TEST(test_machine_never_gives_up);
    RUN_TEST(test_machine_wrong_password_on_new_settings_shows_setup_needed);
    RUN_TEST(test_machine_drops_from_before_the_start_do_not_count);
    RUN_TEST(test_machine_a_drop_while_waiting_only_updates_the_reason);
    RUN_TEST(test_machine_rejoin_does_nothing_while_the_link_is_down);
    RUN_TEST(test_machine_rejoin_that_fails_retries_as_usual);
    RUN_TEST(test_machine_rejoin_restarts_without_a_problem);
    RUN_TEST(test_rejoin_starts_over_when_sl_answers);
    RUN_TEST(test_rejoin_after_5_minutes_without_sl_then_every_10);
    RUN_TEST(test_fetch_fail_recorded_when_it_starts_or_changes);
    RUN_TEST(test_single_429_gets_its_own_small_record);

    return UNITY_END();
}
