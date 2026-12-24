#include "settings.h"
#include "unity.h"

void test_decideBootMode_returns_setup_when_needs_setup_is_true(void)
{
    DeviceSettings settings {};
    settings.setup.needs_setup = true;

    BootMode mode = decideBootMode(settings);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(BootMode::SETUP),
        static_cast<int>(mode)
    );
}

void test_decideBootMode_returns_setup_when_wifi_ssid_is_empty(void)
{
    DeviceSettings settings {};
    settings.setup.needs_setup = false;
    settings.site.site_id = 1;
    settings.wifi.ssid[0] = '\0';

    BootMode mode = decideBootMode(settings);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(BootMode::SETUP),
        static_cast<int>(mode)
    );
}

void test_decideBootMode_returns_setup_when_site_id_is_zero(void)
{
    DeviceSettings settings {};
    settings.setup.needs_setup = false;
    settings.wifi.ssid[0] = 'A';
    settings.site.site_id = 0;

    BootMode mode = decideBootMode(settings);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(BootMode::SETUP),
        static_cast<int>(mode)
    );
}

void test_decideBootMode_returns_normal_when_settings_are_valid(void)
{
    DeviceSettings settings {};
    settings.setup.needs_setup = false;
    settings.wifi.ssid[0] = 'A';
    settings.site.site_id = 1;

    BootMode mode = decideBootMode(settings);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(BootMode::NORMAL),
        static_cast<int>(mode)
    );
}

void test_applySetupConfig_copies_walk_time_minutes(void)
{
    DeviceSettings settings {};
    DeviceSettings config {};
    config.wifi.ssid[0] = 'A';
    config.site.site_id = 1;
    config.startup_direction = 2;
    config.walk_time_minutes = 7;
    config.brightness = DisplayBrightness::LOW;

    applySetupConfig(settings, config);

    TEST_ASSERT_EQUAL_UINT8(7, settings.walk_time_minutes);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(DisplayBrightness::LOW),
        static_cast<int>(settings.brightness)
    );
    TEST_ASSERT_FALSE(settings.setup.needs_setup);
}

void test_applySetupConfig_copies_arrow_flip_setting(void)
{
    DeviceSettings settings {};
    DeviceSettings config {};
    config.wifi.ssid[0] = 'A';
    config.site.site_id = 1;
    config.flip_direction_arrows = true;

    applySetupConfig(settings, config);

    TEST_ASSERT_TRUE(settings.flip_direction_arrows);
}

#include <cstddef>
#include <cstring>

// A settings blob exactly as firmware 1.0.0 (v7) wrote it to NVS.
// New firmware must read it unchanged, or upgraded devices drop into setup.
void makeV7Blob(uint8_t blob[kSettingsBlobV7Size])
{
    memset(blob, 0, kSettingsBlobV7Size);
    blob[0] = 7;                                    // version
    memcpy(&blob[1], "HomeWifi", 8);                // wifi.ssid[33]
    memcpy(&blob[34], "secret123", 9);              // wifi.password[65]
    const uint32_t site_id = 9192;
    memcpy(&blob[100], &site_id, sizeof(site_id));  // site.site_id
    blob[104] = static_cast<uint8_t>(TransportMode::BUS);
    blob[108] = 2;                                  // startup_direction
    blob[109] = 0;                                  // setup.needs_setup
    blob[110] = 4;                                  // walk_time_minutes
    blob[111] = static_cast<uint8_t>(DisplayBrightness::LOW);
    blob[112] = 1;                                  // flip_direction_arrows
    blob[113] = 1;                                  // rotate_display_180
}

void test_v7_settings_blob_from_1_0_0_still_loads(void)
{
    uint8_t blob[kSettingsBlobV7Size];
    makeV7Blob(blob);

    DeviceSettings settings {};
    TEST_ASSERT_TRUE(settingsFromV7Blob(blob, sizeof(blob), &settings));

    TEST_ASSERT_EQUAL_STRING("HomeWifi", settings.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("secret123", settings.wifi.password);
    TEST_ASSERT_EQUAL_UINT32(9192, settings.site.site_id);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(TransportMode::BUS), static_cast<int>(settings.site.transport_filter));
    TEST_ASSERT_EQUAL_UINT8(2, settings.startup_direction);
    TEST_ASSERT_FALSE(settings.setup.needs_setup);
    TEST_ASSERT_EQUAL_UINT8(4, settings.walk_time_minutes);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(DisplayBrightness::LOW), static_cast<int>(settings.brightness));
    TEST_ASSERT_TRUE(settings.flip_direction_arrows);
    TEST_ASSERT_TRUE(settings.rotate_display_180);
    TEST_ASSERT_TRUE(settings.night_mode);   // didn't exist in v7: the default
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BootMode::NORMAL), static_cast<int>(decideBootMode(settings)));
}

void test_v7_settings_blob_with_wrong_size_or_version_is_refused(void)
{
    uint8_t blob[kSettingsBlobV7Size];
    makeV7Blob(blob);
    DeviceSettings settings {};

    TEST_ASSERT_FALSE(settingsFromV7Blob(blob, sizeof(blob) - 1, &settings));
    blob[0] = 6;
    TEST_ASSERT_FALSE(settingsFromV7Blob(blob, sizeof(blob), &settings));
}

void test_v7_settings_blob_with_bad_values_gets_defaults(void)
{
    uint8_t blob[kSettingsBlobV7Size];
    makeV7Blob(blob);
    blob[108] = 9;      // startup_direction
    blob[111] = 200;    // brightness
    blob[104] = 99;     // transport filter

    DeviceSettings settings {};
    TEST_ASSERT_TRUE(settingsFromV7Blob(blob, sizeof(blob), &settings));
    TEST_ASSERT_EQUAL_UINT8(1, settings.startup_direction);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(kDefaultDisplayBrightness), static_cast<int>(settings.brightness));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(TransportMode::UNKNOWN), static_cast<int>(settings.site.transport_filter));
}

void test_applySetupConfig_empty_password_keeps_the_saved_one_for_the_same_network(void)
{
    DeviceSettings settings {};
    strcpy(settings.wifi.ssid, "Home");
    strcpy(settings.wifi.password, "secret123");

    DeviceSettings config {};
    strcpy(config.wifi.ssid, "Home");
    applySetupConfig(settings, config);
    TEST_ASSERT_EQUAL_STRING("secret123", settings.wifi.password);

    // A new password replaces it.
    strcpy(config.wifi.password, "newpass99");
    applySetupConfig(settings, config);
    TEST_ASSERT_EQUAL_STRING("newpass99", settings.wifi.password);

    // Another network with an empty field has no password.
    DeviceSettings other {};
    strcpy(other.wifi.ssid, "Cafe");
    applySetupConfig(settings, other);
    TEST_ASSERT_EQUAL_STRING("Cafe", settings.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("", settings.wifi.password);
}
