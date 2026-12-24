#include "settings_storage.h"

#include "esp_log.h"
#include "nvs.h"

static const char* TAG = "settings storage";
static constexpr const char* kSettingsNamespace = "device";
static constexpr const char* kStateNamespace = "state";

// One NVS key per setting. A setting whose key is missing has its default,
// so a new setting never needs a migration.
static constexpr const char* kKeyWifiSsid = "wifi_ssid";
static constexpr const char* kKeyWifiPassword = "wifi_pass";
static constexpr const char* kKeySiteId = "site_id";
static constexpr const char* kKeyTransport = "transport";
static constexpr const char* kKeyStartDirection = "start_dir";
static constexpr const char* kKeyNeedsSetup = "needs_setup";
static constexpr const char* kKeyWalkMinutes = "walk_min";
static constexpr const char* kKeyBrightness = "brightness";
static constexpr const char* kKeyFlipArrows = "flip_arrows";
static constexpr const char* kKeyRotate180 = "rotate_180";
static constexpr const char* kKeyNightMode = "night_mode";

// 1 once all keys are written. 0 while a save is running: if the power is cut
// then, the keys are a mix of old and new and the device asks for setup.
// Missing: the keys were never written (new device, or settings still in the
// blob of firmware 1.0 and 1.1).
static constexpr const char* kKeyStored = "stored";
static constexpr uint8_t kStoredComplete = 1;
static constexpr uint8_t kStoredSaving = 0;

// The blob of firmware 1.0 and 1.1. It is read once and left in place, so
// flashing 1.1 again still finds its settings.
static constexpr const char* kBlobKeyV7 = "settings";

static void readU8(nvs_handle_t handle, const char* key, uint8_t* value) {
    uint8_t stored = 0;
    if (nvs_get_u8(handle, key, &stored) == ESP_OK) {
        *value = stored;
    }
}

static void readBool(nvs_handle_t handle, const char* key, bool* value) {
    uint8_t stored = 0;
    if (nvs_get_u8(handle, key, &stored) == ESP_OK) {
        *value = stored != 0;
    }
}

static void readText(nvs_handle_t handle, const char* key, char* text, size_t size) {
    size_t length = size;
    if (nvs_get_str(handle, key, text, &length) != ESP_OK) {
        text[0] = '\0';
    }
}

static void readKeys(nvs_handle_t handle, DeviceSettings* settings) {
    *settings = DeviceSettings {};

    readText(handle, kKeyWifiSsid, settings->wifi.ssid, sizeof(settings->wifi.ssid));
    readText(handle, kKeyWifiPassword, settings->wifi.password, sizeof(settings->wifi.password));
    uint32_t site_id = 0;
    if (nvs_get_u32(handle, kKeySiteId, &site_id) == ESP_OK) {
        settings->site.site_id = site_id;
    }
    uint8_t transport = static_cast<uint8_t>(settings->site.transport_filter);
    readU8(handle, kKeyTransport, &transport);
    settings->site.transport_filter = static_cast<TransportMode>(transport);
    readU8(handle, kKeyStartDirection, &settings->startup_direction);
    readBool(handle, kKeyNeedsSetup, &settings->setup.needs_setup);
    readU8(handle, kKeyWalkMinutes, &settings->walk_time_minutes);
    uint8_t brightness = static_cast<uint8_t>(settings->brightness);
    readU8(handle, kKeyBrightness, &brightness);
    settings->brightness = static_cast<DisplayBrightness>(brightness);
    readBool(handle, kKeyFlipArrows, &settings->flip_direction_arrows);
    readBool(handle, kKeyRotate180, &settings->rotate_display_180);
    readBool(handle, kKeyNightMode, &settings->night_mode);

    sanitizeDeviceSettings(*settings);
}

static esp_err_t writeKeys(nvs_handle_t handle, const DeviceSettings& settings) {
    esp_err_t err = nvs_set_str(handle, kKeyWifiSsid, settings.wifi.ssid);
    if (err == ESP_OK) err = nvs_set_str(handle, kKeyWifiPassword, settings.wifi.password);
    if (err == ESP_OK) err = nvs_set_u32(handle, kKeySiteId, settings.site.site_id);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyTransport, static_cast<uint8_t>(settings.site.transport_filter));
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyStartDirection, settings.startup_direction);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyNeedsSetup, settings.setup.needs_setup ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyWalkMinutes, settings.walk_time_minutes);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyBrightness, static_cast<uint8_t>(settings.brightness));
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyFlipArrows, settings.flip_direction_arrows ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyRotate180, settings.rotate_display_180 ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyNightMode, settings.night_mode ? 1 : 0);
    return err;
}

static bool readBlobV7(nvs_handle_t handle, DeviceSettings* settings) {
    uint8_t blob[kSettingsBlobV7Size] = {};
    size_t size = sizeof(blob);
    if (nvs_get_blob(handle, kBlobKeyV7, blob, &size) != ESP_OK) {
        return false;
    }
    bool ok = settingsFromV7Blob(blob, size, settings);
    memset(blob, 0, sizeof(blob));   // it holds the Wi-Fi password
    return ok;
}

bool loadDeviceSettings(DeviceSettings* settings) {
    if (settings == nullptr) {
        return false;
    }

    *settings = DeviceSettings {};

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kSettingsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }

    uint8_t stored = 0;
    err = nvs_get_u8(handle, kKeyStored, &stored);
    if (err == ESP_OK) {
        readKeys(handle, settings);
        nvs_close(handle);
        if (stored != kStoredComplete) {
            ESP_LOGW(TAG, "The last save didn't finish, setup is needed");
            settings->setup.needs_setup = true;
        }
        return true;
    }

    // No keys yet: move the settings of firmware 1.0 and 1.1 over, once.
    // "stored" is written last, so an interrupted move simply runs again.
    if (!readBlobV7(handle, settings)) {
        nvs_close(handle);
        *settings = DeviceSettings {};
        ESP_LOGI(TAG, "No saved device settings");
        return false;
    }

    err = writeKeys(handle, *settings);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyStored, kStoredComplete);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Moving the old settings failed: %s", esp_err_to_name(err));
    }
    else {
        ESP_LOGI(TAG, "Settings moved to one key per setting");
    }
    return true;
}

bool saveDeviceSettings(const DeviceSettings& settings) {
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kSettingsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open write failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_u8(handle, kKeyStored, kStoredSaving);
    if (err == ESP_OK) err = writeKeys(handle, settings);
    if (err == ESP_OK) err = nvs_set_u8(handle, kKeyStored, kStoredComplete);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Saving settings failed: %s", esp_err_to_name(err));
        return false;
    }

    return true;
}

bool eraseDeviceSettings() {
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kSettingsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return false;
    }

    err = nvs_erase_all(handle);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err == ESP_OK;
}

bool loadStateValue(const char* key, uint32_t* value) {
    if (key == nullptr || value == nullptr) {
        return false;
    }

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kStateNamespace, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return false;
    }

    err = nvs_get_u32(handle, key, value);
    nvs_close(handle);
    return err == ESP_OK;
}

bool saveStateValue(const char* key, uint32_t value) {
    if (key == nullptr) {
        return false;
    }

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kStateNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open state failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_u32(handle, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "save state %s failed: %s", key, esp_err_to_name(err));
        return false;
    }

    return true;
}

bool eraseAllStateValues() {
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kStateNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return false;
    }

    err = nvs_erase_all(handle);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err == ESP_OK;
}
