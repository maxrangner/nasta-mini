#pragma once

#include <stdint.h>
#include "settings.h"

bool loadDeviceSettings(DeviceSettings* settings);
bool saveDeviceSettings(const DeviceSettings& settings);
bool eraseDeviceSettings();

// Small runtime values kept outside the DeviceSettings blob, each under its
// own NVS key, so the v7 settings blob never changes shape.
static constexpr const char* kStateKeyBootCount = "boot_count";
static constexpr const char* kStateKeyEverConnected = "ever_conn";
static constexpr const char* kStateKeySetupFailure = "setup_fail";
static constexpr const char* kStateKeyWifiDriverCleared = "wifi_clean";

bool loadStateValue(const char* key, uint32_t* value);
bool saveStateValue(const char* key, uint32_t value);
bool eraseAllStateValues();
