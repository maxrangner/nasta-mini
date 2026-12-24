#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "types.h"

static constexpr uint8_t kMaxWifiSsidLength = 32;
static constexpr uint8_t kMaxWifiPasswordLength = 64;

enum class DisplayBrightness : uint8_t {
    LOW = 0,
    HIGH = 1
};

static constexpr DisplayBrightness kDefaultDisplayBrightness = DisplayBrightness::HIGH;
static constexpr uint8_t kDisplayBrightnessLowValue = 1;
static constexpr uint8_t kDisplayBrightnessHighValue = 5;

struct WifiSettings {
    char ssid[kMaxWifiSsidLength + 1] = {};
    char password[kMaxWifiPasswordLength + 1] = {};
};

struct SiteSettings {
    uint32_t site_id = 0;
    TransportMode transport_filter = TransportMode::UNKNOWN;
};

struct SetupSettings {
    bool needs_setup = true;
};

// Saved one NVS key per setting (settings_storage.cpp), so a new setting is
// just a new field here and a new key there.
struct DeviceSettings {
    WifiSettings wifi {};
    SiteSettings site {};
    uint8_t startup_direction = 1;
    SetupSettings setup {};
    uint8_t walk_time_minutes = 0;
    DisplayBrightness brightness = kDefaultDisplayBrightness;
    bool flip_direction_arrows = false;
    bool rotate_display_180 = false;
    bool night_mode = true;     // dim between sunset and sunrise
};

// Firmware 1.0 and 1.1 saved all settings as one blob (version 7, 116 bytes).
// It is read once, to move a device's settings to the keys. This struct is
// that blob's exact layout and must never change.
static constexpr uint8_t kSettingsBlobV7Version = 7;
static constexpr unsigned kSettingsBlobV7Size = 116;

struct SettingsBlobV7 {
    uint8_t version;
    WifiSettings wifi;
    SiteSettings site;
    uint8_t startup_direction;
    SetupSettings setup;
    uint8_t walk_time_minutes;
    DisplayBrightness brightness;
    bool flip_direction_arrows;
    bool rotate_display_180;
};
static_assert(sizeof(SettingsBlobV7) == kSettingsBlobV7Size, "the v7 settings blob layout changed");

struct SetupConfig {
    WifiSettings wifi {};
    SiteSettings site {};
    uint8_t startup_direction = 1;
    uint8_t walk_time_minutes = 0;
    DisplayBrightness brightness = kDefaultDisplayBrightness;
    bool flip_direction_arrows = false;
    bool rotate_display_180 = false;
};

inline bool isValidDisplayBrightness(DisplayBrightness brightness) {
    return brightness == DisplayBrightness::LOW ||
           brightness == DisplayBrightness::HIGH;
}

inline uint8_t displayBrightnessValue(DisplayBrightness brightness) {
    return brightness == DisplayBrightness::LOW
        ? kDisplayBrightnessLowValue
        : kDisplayBrightnessHighValue;
}

inline bool isValidSetupConfig(const SetupConfig& config) {
    if (config.wifi.ssid[0] == '\0') {
        return false;
    }

    if (config.site.site_id == 0) {
        return false;
    }

    if (config.startup_direction != 1 &&
        config.startup_direction != 2) {
        return false;
    }

    if (!isValidDisplayBrightness(config.brightness)) {
        return false;
    }

    return true;
}

// The setup page never gets the saved Wi-Fi password back, so an empty
// password field means "keep the saved one" for the same network. For a
// different network an empty field means it has no password.
inline void applySetupConfig(DeviceSettings& settings, const SetupConfig& config) {
    bool same_network = strncmp(settings.wifi.ssid, config.wifi.ssid, sizeof(settings.wifi.ssid)) == 0;
    bool keep_password = config.wifi.password[0] == '\0' && same_network;
    WifiSettings old_wifi = settings.wifi;
    settings.wifi = config.wifi;
    if (keep_password) {
        memcpy(settings.wifi.password, old_wifi.password, sizeof(settings.wifi.password));
    }
    settings.site = config.site;
    settings.startup_direction = config.startup_direction;
    settings.setup.needs_setup = false;
    settings.walk_time_minutes = config.walk_time_minutes;
    settings.brightness = config.brightness;
    settings.flip_direction_arrows = config.flip_direction_arrows;
    settings.rotate_display_180 = config.rotate_display_180;
}

// Values out of range (a damaged or half-written save) go back to defaults.
inline void sanitizeDeviceSettings(DeviceSettings& settings) {
    settings.wifi.ssid[kMaxWifiSsidLength] = '\0';
    settings.wifi.password[kMaxWifiPasswordLength] = '\0';
    if (static_cast<uint8_t>(settings.site.transport_filter) > static_cast<uint8_t>(TransportMode::UNKNOWN)) {
        settings.site.transport_filter = TransportMode::UNKNOWN;
    }
    if (settings.startup_direction != 1 && settings.startup_direction != 2) {
        settings.startup_direction = 1;
    }
    if (!isValidDisplayBrightness(settings.brightness)) {
        settings.brightness = kDefaultDisplayBrightness;
    }
}

// Reads a blob as firmware 1.0 and 1.1 wrote it. Settings that didn't exist
// then keep their defaults.
inline bool settingsFromV7Blob(const void* blob, size_t size, DeviceSettings* settings) {
    if (blob == nullptr || settings == nullptr || size != kSettingsBlobV7Size) {
        return false;
    }
    SettingsBlobV7 old {};
    memcpy(static_cast<void*>(&old), blob, sizeof(old));
    if (old.version != kSettingsBlobV7Version) {
        return false;
    }

    *settings = DeviceSettings {};
    settings->wifi = old.wifi;
    settings->site = old.site;
    settings->startup_direction = old.startup_direction;
    settings->setup = old.setup;
    settings->walk_time_minutes = old.walk_time_minutes;
    settings->brightness = old.brightness;
    settings->flip_direction_arrows = old.flip_direction_arrows;
    settings->rotate_display_180 = old.rotate_display_180;
    sanitizeDeviceSettings(*settings);
    return true;
}

enum class BootMode : uint8_t {
    NORMAL,
    SETUP
};

inline BootMode decideBootMode(const DeviceSettings& settings) {
    if (settings.setup.needs_setup) {
        return BootMode::SETUP;
    }

    if (settings.wifi.ssid[0] == '\0') {
        return BootMode::SETUP;
    }

    if (settings.site.site_id == 0) {
        return BootMode::SETUP;
    }

    return BootMode::NORMAL;
}
