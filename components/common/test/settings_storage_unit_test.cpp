#include "settings_storage.h"
#include "nvs.h"
#include "unity.h"

#include <cstring>

void makeV7Blob(uint8_t blob[kSettingsBlobV7Size]);   // settings_unit_test.cpp

static void storeV7Blob() {
    uint8_t blob[kSettingsBlobV7Size];
    makeV7Blob(blob);
    nvs_handle_t handle = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, nvs_open("device", NVS_READWRITE, &handle));
    TEST_ASSERT_EQUAL_INT(ESP_OK, nvs_set_blob(handle, "settings", blob, sizeof(blob)));
    nvs_close(handle);
}

static DeviceSettings someSettings() {
    DeviceSettings settings {};
    strcpy(settings.wifi.ssid, "Cabin");
    strcpy(settings.wifi.password, "longer password 123");
    settings.site.site_id = 9001;
    settings.site.transport_filter = TransportMode::METRO;
    settings.startup_direction = 2;
    settings.setup.needs_setup = false;
    settings.walk_time_minutes = 6;
    settings.brightness = DisplayBrightness::LOW;
    settings.flip_direction_arrows = true;
    settings.rotate_display_180 = true;
    settings.night_mode = false;
    return settings;
}

void test_settings_new_device_has_nothing_saved(void)
{
    nvsFakeReset();
    DeviceSettings settings = someSettings();

    TEST_ASSERT_FALSE(loadDeviceSettings(&settings));
    TEST_ASSERT_TRUE(settings.setup.needs_setup);
    TEST_ASSERT_EQUAL_STRING("", settings.wifi.ssid);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BootMode::SETUP), static_cast<int>(decideBootMode(settings)));
}

void test_settings_save_and_load_every_field(void)
{
    nvsFakeReset();
    TEST_ASSERT_TRUE(saveDeviceSettings(someSettings()));

    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));
    TEST_ASSERT_EQUAL_STRING("Cabin", loaded.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("longer password 123", loaded.wifi.password);
    TEST_ASSERT_EQUAL_UINT32(9001, loaded.site.site_id);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(TransportMode::METRO), static_cast<int>(loaded.site.transport_filter));
    TEST_ASSERT_EQUAL_UINT8(2, loaded.startup_direction);
    TEST_ASSERT_FALSE(loaded.setup.needs_setup);
    TEST_ASSERT_EQUAL_UINT8(6, loaded.walk_time_minutes);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(DisplayBrightness::LOW), static_cast<int>(loaded.brightness));
    TEST_ASSERT_TRUE(loaded.flip_direction_arrows);
    TEST_ASSERT_TRUE(loaded.rotate_display_180);
    TEST_ASSERT_FALSE(loaded.night_mode);
}

// A device coming from firmware 1.0 or 1.1: its blob is moved to the keys
// at the first load, and stays where it is for going back to 1.1.
void test_settings_move_from_the_v7_blob(void)
{
    nvsFakeReset();
    storeV7Blob();

    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));
    TEST_ASSERT_EQUAL_STRING("HomeWifi", loaded.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("secret123", loaded.wifi.password);
    TEST_ASSERT_EQUAL_UINT32(9192, loaded.site.site_id);
    TEST_ASSERT_EQUAL_UINT8(2, loaded.startup_direction);
    TEST_ASSERT_FALSE(loaded.setup.needs_setup);
    TEST_ASSERT_TRUE(loaded.night_mode);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BootMode::NORMAL), static_cast<int>(decideBootMode(loaded)));

    TEST_ASSERT_TRUE(nvsFakeHasKey("device", "stored"));
    TEST_ASSERT_TRUE(nvsFakeHasKey("device", "wifi_ssid"));
    TEST_ASSERT_TRUE(nvsFakeHasKey("device", "settings"));   // the blob is kept

    // The second load reads the keys and gives the same settings.
    DeviceSettings again {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&again));
    TEST_ASSERT_EQUAL_STRING("HomeWifi", again.wifi.ssid);
    TEST_ASSERT_EQUAL_UINT32(9192, again.site.site_id);
}

void test_settings_keys_win_over_the_blob(void)
{
    nvsFakeReset();
    storeV7Blob();
    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));

    TEST_ASSERT_TRUE(saveDeviceSettings(someSettings()));

    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));
    TEST_ASSERT_EQUAL_STRING("Cabin", loaded.wifi.ssid);
    TEST_ASSERT_EQUAL_UINT32(9001, loaded.site.site_id);
}

// The move is cut off (power loss): nothing is lost, it runs again next time.
void test_settings_interrupted_move_runs_again(void)
{
    nvsFakeReset();
    storeV7Blob();
    nvsFakeFailAfter(4);

    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));       // the blob's settings are used
    TEST_ASSERT_EQUAL_STRING("HomeWifi", loaded.wifi.ssid);
    TEST_ASSERT_FALSE(nvsFakeHasKey("device", "stored"));

    nvsFakeFailAfter(-1);
    DeviceSettings again {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&again));
    TEST_ASSERT_EQUAL_STRING("secret123", again.wifi.password);
    TEST_ASSERT_FALSE(again.setup.needs_setup);
    TEST_ASSERT_TRUE(nvsFakeHasKey("device", "stored"));
}

// A save is cut off: the keys are a mix of old and new, so setup is needed.
void test_settings_interrupted_save_asks_for_setup(void)
{
    nvsFakeReset();
    TEST_ASSERT_TRUE(saveDeviceSettings(someSettings()));

    DeviceSettings changed = someSettings();
    strcpy(changed.wifi.ssid, "Other");
    strcpy(changed.wifi.password, "other password");
    nvsFakeFailAfter(2);                                  // the marker and the name only
    TEST_ASSERT_FALSE(saveDeviceSettings(changed));
    nvsFakeFailAfter(-1);

    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));
    TEST_ASSERT_TRUE(loaded.setup.needs_setup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BootMode::SETUP), static_cast<int>(decideBootMode(loaded)));

    // The next complete save puts it right.
    TEST_ASSERT_TRUE(saveDeviceSettings(changed));
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));
    TEST_ASSERT_FALSE(loaded.setup.needs_setup);
    TEST_ASSERT_EQUAL_STRING("Other", loaded.wifi.ssid);
}

// A setting added later has no key on an older device: it gets its default.
void test_settings_missing_key_gives_the_default(void)
{
    nvsFakeReset();
    nvs_handle_t handle = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, nvs_open("device", NVS_READWRITE, &handle));
    nvs_set_u8(handle, "stored", 1);
    nvs_set_str(handle, "wifi_ssid", "Home");
    nvs_set_u32(handle, "site_id", 9117);
    nvs_set_u8(handle, "needs_setup", 0);
    nvs_close(handle);

    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));
    TEST_ASSERT_EQUAL_STRING("Home", loaded.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("", loaded.wifi.password);
    TEST_ASSERT_EQUAL_UINT32(9117, loaded.site.site_id);
    TEST_ASSERT_EQUAL_UINT8(1, loaded.startup_direction);
    TEST_ASSERT_TRUE(loaded.night_mode);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(kDefaultDisplayBrightness), static_cast<int>(loaded.brightness));
}

void test_settings_erase_removes_keys_and_blob(void)
{
    nvsFakeReset();
    storeV7Blob();
    DeviceSettings loaded {};
    TEST_ASSERT_TRUE(loadDeviceSettings(&loaded));

    TEST_ASSERT_TRUE(eraseDeviceSettings());
    TEST_ASSERT_FALSE(loadDeviceSettings(&loaded));
    TEST_ASSERT_TRUE(loaded.setup.needs_setup);
}

void test_state_values_are_separate_from_settings(void)
{
    nvsFakeReset();
    uint32_t value = 0;
    TEST_ASSERT_FALSE(loadStateValue(kStateKeyBootCount, &value));
    TEST_ASSERT_TRUE(saveStateValue(kStateKeyBootCount, 12));
    TEST_ASSERT_TRUE(loadStateValue(kStateKeyBootCount, &value));
    TEST_ASSERT_EQUAL_UINT32(12, value);

    TEST_ASSERT_TRUE(eraseDeviceSettings());
    TEST_ASSERT_TRUE(loadStateValue(kStateKeyBootCount, &value));
    TEST_ASSERT_TRUE(eraseAllStateValues());
    TEST_ASSERT_FALSE(loadStateValue(kStateKeyBootCount, &value));
}
