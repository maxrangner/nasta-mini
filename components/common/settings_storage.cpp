#include "settings_storage.h"

#include "esp_log.h"
#include "nvs.h"

static const char* TAG = "settings storage";
static constexpr const char* kSettingsNamespace = "device";
static constexpr const char* kSettingsKey = "settings";
static constexpr const char* kStateNamespace = "state";

// The saved v7 blob must keep this exact layout, or upgraded boxes lose
// their settings and drop into setup. Add new values as state keys instead.
static_assert(kDeviceSettingsVersion == 7, "settings blob version changed");
static_assert(sizeof(DeviceSettings) == kDeviceSettingsV7Size, "settings blob layout changed");

bool loadDeviceSettings(DeviceSettings* settings) {
    if (settings == nullptr) {
        return false;
    }

    *settings = DeviceSettings {};

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kSettingsNamespace, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "No saved device settings");
        return false;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open read failed: %s", esp_err_to_name(err));
        return false;
    }

    size_t size = 0;
    err = nvs_get_blob(handle, kSettingsKey, nullptr, &size);

    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(handle);
        ESP_LOGI(TAG, "No settings blob saved");
        return false;
    }
    if (err != ESP_OK) {
        nvs_close(handle);
        ESP_LOGW(TAG, "nvs_get_blob failed: %s", esp_err_to_name(err));
        return false;
    }

    DeviceSettings loaded_settings {};

    if (size != sizeof(DeviceSettings)) {
        nvs_close(handle);
        ESP_LOGW(TAG, "Saved settings size mismatch: %u", static_cast<unsigned>(size));
        return false;
    }

    size_t read_size = size;
    err = nvs_get_blob(handle, kSettingsKey, &loaded_settings, &read_size);
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_get_blob read failed: %s", esp_err_to_name(err));
        return false;
    }

    if (loaded_settings.version != kDeviceSettingsVersion) {
        ESP_LOGW(TAG, "Saved settings version mismatch: %u", loaded_settings.version);
        return false;
    }

    *settings = loaded_settings;
    return true;
}

bool saveDeviceSettings(const DeviceSettings& settings) {
    DeviceSettings settings_to_save = settings;
    settings_to_save.version = kDeviceSettingsVersion;

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kSettingsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open write failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_blob(handle, kSettingsKey, &settings_to_save, sizeof(settings_to_save));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_set_blob failed: %s", esp_err_to_name(err));
        nvs_close(handle);
        return false;
    }

    err = nvs_commit(handle);
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_commit failed: %s", esp_err_to_name(err));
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
