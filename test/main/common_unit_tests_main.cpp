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
void test_v7_settings_blob_with_wrong_size_or_version_is_refused(void);
void test_v7_settings_blob_with_bad_values_gets_defaults(void);
void test_settings_new_device_has_nothing_saved(void);
void test_settings_save_and_load_every_field(void);
void test_settings_move_from_the_v7_blob(void);
void test_settings_keys_win_over_the_blob(void);
void test_settings_interrupted_move_runs_again(void);
void test_settings_interrupted_save_asks_for_setup(void);
void test_settings_missing_key_gives_the_default(void);
void test_settings_erase_removes_keys_and_blob(void);
void test_state_values_are_separate_from_settings(void);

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
    RUN_TEST(test_v7_settings_blob_with_wrong_size_or_version_is_refused);
    RUN_TEST(test_v7_settings_blob_with_bad_values_gets_defaults);
    RUN_TEST(test_settings_new_device_has_nothing_saved);
    RUN_TEST(test_settings_save_and_load_every_field);
    RUN_TEST(test_settings_move_from_the_v7_blob);
    RUN_TEST(test_settings_keys_win_over_the_blob);
    RUN_TEST(test_settings_interrupted_move_runs_again);
    RUN_TEST(test_settings_interrupted_save_asks_for_setup);
    RUN_TEST(test_settings_missing_key_gives_the_default);
    RUN_TEST(test_settings_erase_removes_keys_and_blob);
    RUN_TEST(test_state_values_are_separate_from_settings);

    return UNITY_END();
}
