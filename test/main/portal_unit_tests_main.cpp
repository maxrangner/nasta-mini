#include "unity.h"

void test_portal_setup_ssid_fits_and_carries_the_address(void);
void test_portal_random_below_rejects_biased_values(void);
void test_portal_probe_paths(void);
void test_portal_host_and_subnet_checks(void);
void test_portal_redirect_body_points_at_the_setup_page(void);
void test_portal_dns_answers_a_queries_with_the_setup_address(void);
void test_portal_dns_fuzz(void);
void test_setup_api_code_and_token_format(void);
void test_setup_api_token_and_origin_checks(void);
void test_setup_api_form_values(void);
void test_setup_api_parses_the_settings_form(void);
void test_setup_api_json_escape(void);
void test_setup_api_form_fuzz(void);
void test_stop_list_parses_the_real_payload_in_any_chunk_size(void);
void test_stop_list_parser_handles_escapes_and_long_names(void);
void test_stop_list_parser_rejects_broken_json(void);
void test_stop_list_records_round_trip(void);
void test_stop_list_header_and_crc(void);
void test_stop_list_match_rank(void);
void test_stop_list_search_orders_best_first(void);

void setUp(void)
{
}

void tearDown(void)
{
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_portal_setup_ssid_fits_and_carries_the_address);
    RUN_TEST(test_portal_random_below_rejects_biased_values);
    RUN_TEST(test_portal_probe_paths);
    RUN_TEST(test_portal_host_and_subnet_checks);
    RUN_TEST(test_portal_redirect_body_points_at_the_setup_page);
    RUN_TEST(test_portal_dns_answers_a_queries_with_the_setup_address);
    RUN_TEST(test_portal_dns_fuzz);
    RUN_TEST(test_setup_api_code_and_token_format);
    RUN_TEST(test_setup_api_token_and_origin_checks);
    RUN_TEST(test_setup_api_form_values);
    RUN_TEST(test_setup_api_parses_the_settings_form);
    RUN_TEST(test_setup_api_json_escape);
    RUN_TEST(test_setup_api_form_fuzz);
    RUN_TEST(test_stop_list_parses_the_real_payload_in_any_chunk_size);
    RUN_TEST(test_stop_list_parser_handles_escapes_and_long_names);
    RUN_TEST(test_stop_list_parser_rejects_broken_json);
    RUN_TEST(test_stop_list_records_round_trip);
    RUN_TEST(test_stop_list_header_and_crc);
    RUN_TEST(test_stop_list_match_rank);
    RUN_TEST(test_stop_list_search_orders_best_first);

    return UNITY_END();
}
