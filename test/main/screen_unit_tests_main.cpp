#include "unity.h"

void test_screen_fresh_data_shows_the_departure_or_z(void);
void test_screen_number_goes_after_60_s_and_question_becomes_cross_at_10_min(void);
void test_screen_only_empty_replies_for_a_minute_is_z_not_a_problem(void);
void test_screen_wifi_problem_names_wifi_not_sl(void);
void test_screen_no_data_since_start_spins_then_counts_from_start(void);
void test_screen_priority_bang_then_cross_then_question(void);
void test_screen_setup_and_save_failure(void);
void test_screen_needs_two_good_fetches_then_shows_the_check(void);
void test_screen_keeps_the_word_between_reconnect_and_fetch(void);
void test_screen_no_check_without_a_problem_shown(void);
void test_button_release_thresholds(void);

void setUp(void)
{
}

void tearDown(void)
{
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_screen_fresh_data_shows_the_departure_or_z);
    RUN_TEST(test_screen_number_goes_after_60_s_and_question_becomes_cross_at_10_min);
    RUN_TEST(test_screen_only_empty_replies_for_a_minute_is_z_not_a_problem);
    RUN_TEST(test_screen_wifi_problem_names_wifi_not_sl);
    RUN_TEST(test_screen_no_data_since_start_spins_then_counts_from_start);
    RUN_TEST(test_screen_priority_bang_then_cross_then_question);
    RUN_TEST(test_screen_setup_and_save_failure);
    RUN_TEST(test_screen_needs_two_good_fetches_then_shows_the_check);
    RUN_TEST(test_screen_keeps_the_word_between_reconnect_and_fetch);
    RUN_TEST(test_screen_no_check_without_a_problem_shown);
    RUN_TEST(test_button_release_thresholds);

    return UNITY_END();
}
