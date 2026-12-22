#include "unity.h"

void test_portal_setup_ssid_fits_and_carries_the_address(void);
void test_portal_random_below_rejects_biased_values(void);
void test_portal_probe_paths(void);
void test_portal_host_and_subnet_checks(void);
void test_portal_redirect_body_points_at_the_setup_page(void);
void test_portal_dns_answers_a_queries_with_the_setup_address(void);
void test_portal_dns_fuzz(void);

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

    return UNITY_END();
}
