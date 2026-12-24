#include "unity.h"

void test_decideBootMode_returns_setup_when_needs_setup_is_true(void);
void test_decideBootMode_returns_setup_when_wifi_ssid_is_empty(void);
void test_decideBootMode_returns_setup_when_site_id_is_zero(void);
void test_decideBootMode_returns_normal_when_settings_are_valid(void);
void test_applySetupConfig_copies_walk_time_minutes(void);
void test_applySetupConfig_copies_arrow_flip_setting(void);
void test_toTransportMode_returns_metro_for_metro_string(void);
void test_toTransportModeApiString_returns_metro_for_transport_mode_metro(void);
void test_v7_settings_blob_from_1_0_0_still_loads(void);
void test_jsonNestingWithin_accepts_sl_shaped_json(void);
void test_jsonNestingWithin_ignores_brackets_inside_strings(void);
void test_jsonNestingWithin_rejects_deep_nesting_and_null(void);
void test_applySetupConfig_empty_password_keeps_the_saved_one_for_the_same_network(void);

void setUp(void)
{
}

void tearDown(void)
{
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_decideBootMode_returns_setup_when_needs_setup_is_true);
    RUN_TEST(test_decideBootMode_returns_setup_when_wifi_ssid_is_empty);
    RUN_TEST(test_decideBootMode_returns_setup_when_site_id_is_zero);
    RUN_TEST(test_decideBootMode_returns_normal_when_settings_are_valid);
    RUN_TEST(test_applySetupConfig_copies_walk_time_minutes);
    RUN_TEST(test_applySetupConfig_copies_arrow_flip_setting);
    RUN_TEST(test_toTransportMode_returns_metro_for_metro_string);
    RUN_TEST(test_toTransportModeApiString_returns_metro_for_transport_mode_metro);
    RUN_TEST(test_v7_settings_blob_from_1_0_0_still_loads);
    RUN_TEST(test_jsonNestingWithin_accepts_sl_shaped_json);
    RUN_TEST(test_jsonNestingWithin_ignores_brackets_inside_strings);
    RUN_TEST(test_jsonNestingWithin_rejects_deep_nesting_and_null);
    RUN_TEST(test_applySetupConfig_empty_password_keeps_the_saved_one_for_the_same_network);

    return UNITY_END();
}
