#include "unity.h"

void test_json_reader_reports_keys_values_and_depth(void);
void test_json_reader_sl_shaped_reply(void);
void test_json_reader_string_escapes(void);
void test_json_reader_cuts_long_text_without_breaking_letters(void);
void test_json_reader_refuses_broken_documents(void);
void test_json_reader_depth_limit_is_exact(void);
void test_json_reader_stays_failed_and_handler_can_stop(void);
void test_json_number_and_text_helpers(void);
void test_departure_parser_reads_the_real_sl_replies(void);
void test_departure_parser_gives_the_same_result_at_every_split(void);
void test_departure_parser_empty_list_is_a_good_reply(void);
void test_departure_parser_reply_without_a_list_is_not_complete(void);
void test_departure_parser_cut_off_reply_is_not_complete(void);
void test_departure_parser_broken_json_is_refused(void);
void test_departure_parser_keeps_only_usable_departures(void);
void test_departure_parser_night_reply_skips_the_cancelled_metro(void);
void test_departure_parser_long_destination_is_cut_cleanly(void);
void test_sl_time_reads_sl_local_time(void);
void test_sl_time_swedish_summer_time_follows_the_eu_rule(void);
void test_sl_time_local_to_utc_in_winter_summer_and_over_midnight(void);
void test_sl_time_local_to_utc_on_the_days_the_clocks_change(void);
void test_sl_time_swedish_clock(void);
void test_sun_rises_and_sets_within_four_minutes_of_the_almanac(void);
void test_sun_is_down_at_midnight_and_up_at_noon_every_day(void);
void test_sun_december_night_is_about_ten_to_three_until_quarter_to_nine(void);
void test_countdown_minutes_are_rounded_down_and_under_one_is_nu(void);
void test_countdown_shows_the_clock_from_30_minutes(void);
void test_countdown_a_time_that_moves_follows_sl_but_small_delays_are_held(void);
void test_countdown_holds_only_the_same_run(void);
void test_countdown_nu_stays_while_sl_lists_the_train(void);
void test_countdown_fetch_failing_nu_for_30_s_then_the_next_train(void);
void test_countdown_empty_reply_with_a_train_still_to_come_is_a_failed_fetch(void);
void test_countdown_empty_replies_are_believed_after_a_minute(void);
void test_countdown_empty_replies_just_after_start_need_three_in_a_row(void);
void test_countdown_difference_from_sls_text(void);
void test_countdown_matches_sls_text_in_the_real_replies(void);
void test_crc32_matches_the_standard_value(void);
void test_gzip_unpacks_the_real_sl_replies(void);
void test_gzip_reply_gives_the_same_departures_as_the_plain_one(void);
void test_gzip_header_parts_at_every_split(void);
void test_gzip_refuses_what_is_not_gzip(void);
void test_gzip_checks_crc_and_length_at_the_end(void);
void test_gzip_cut_off_anywhere_is_never_accepted(void);
void test_gzip_stops_when_the_output_says_stop_and_can_start_again(void);

void setUp(void)
{
}

void tearDown(void)
{
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_json_reader_reports_keys_values_and_depth);
    RUN_TEST(test_json_reader_sl_shaped_reply);
    RUN_TEST(test_json_reader_string_escapes);
    RUN_TEST(test_json_reader_cuts_long_text_without_breaking_letters);
    RUN_TEST(test_json_reader_refuses_broken_documents);
    RUN_TEST(test_json_reader_depth_limit_is_exact);
    RUN_TEST(test_json_reader_stays_failed_and_handler_can_stop);
    RUN_TEST(test_json_number_and_text_helpers);
    RUN_TEST(test_departure_parser_reads_the_real_sl_replies);
    RUN_TEST(test_departure_parser_gives_the_same_result_at_every_split);
    RUN_TEST(test_departure_parser_empty_list_is_a_good_reply);
    RUN_TEST(test_departure_parser_reply_without_a_list_is_not_complete);
    RUN_TEST(test_departure_parser_cut_off_reply_is_not_complete);
    RUN_TEST(test_departure_parser_broken_json_is_refused);
    RUN_TEST(test_departure_parser_keeps_only_usable_departures);
    RUN_TEST(test_departure_parser_night_reply_skips_the_cancelled_metro);
    RUN_TEST(test_departure_parser_long_destination_is_cut_cleanly);
    RUN_TEST(test_sl_time_reads_sl_local_time);
    RUN_TEST(test_sl_time_swedish_summer_time_follows_the_eu_rule);
    RUN_TEST(test_sl_time_local_to_utc_in_winter_summer_and_over_midnight);
    RUN_TEST(test_sl_time_local_to_utc_on_the_days_the_clocks_change);
    RUN_TEST(test_sl_time_swedish_clock);
    RUN_TEST(test_sun_rises_and_sets_within_four_minutes_of_the_almanac);
    RUN_TEST(test_sun_is_down_at_midnight_and_up_at_noon_every_day);
    RUN_TEST(test_sun_december_night_is_about_ten_to_three_until_quarter_to_nine);
    RUN_TEST(test_countdown_minutes_are_rounded_down_and_under_one_is_nu);
    RUN_TEST(test_countdown_shows_the_clock_from_30_minutes);
    RUN_TEST(test_countdown_a_time_that_moves_follows_sl_but_small_delays_are_held);
    RUN_TEST(test_countdown_holds_only_the_same_run);
    RUN_TEST(test_countdown_nu_stays_while_sl_lists_the_train);
    RUN_TEST(test_countdown_fetch_failing_nu_for_30_s_then_the_next_train);
    RUN_TEST(test_countdown_empty_reply_with_a_train_still_to_come_is_a_failed_fetch);
    RUN_TEST(test_countdown_empty_replies_are_believed_after_a_minute);
    RUN_TEST(test_countdown_empty_replies_just_after_start_need_three_in_a_row);
    RUN_TEST(test_countdown_difference_from_sls_text);
    RUN_TEST(test_countdown_matches_sls_text_in_the_real_replies);
    RUN_TEST(test_crc32_matches_the_standard_value);
    RUN_TEST(test_gzip_unpacks_the_real_sl_replies);
    RUN_TEST(test_gzip_reply_gives_the_same_departures_as_the_plain_one);
    RUN_TEST(test_gzip_header_parts_at_every_split);
    RUN_TEST(test_gzip_refuses_what_is_not_gzip);
    RUN_TEST(test_gzip_checks_crc_and_length_at_the_end);
    RUN_TEST(test_gzip_cut_off_anywhere_is_never_accepted);
    RUN_TEST(test_gzip_stops_when_the_output_says_stop_and_can_start_again);

    return UNITY_END();
}
