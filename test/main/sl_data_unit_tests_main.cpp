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
void test_departure_parser_long_destination_is_cut_cleanly(void);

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
    RUN_TEST(test_departure_parser_long_destination_is_cut_cleanly);

    return UNITY_END();
}
