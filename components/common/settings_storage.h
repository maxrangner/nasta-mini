#pragma once

#include <stdint.h>
#include "settings.h"

// Settings are saved one NVS key per setting. A device coming from firmware
// 1.0 or 1.1 has them in one blob: the first load moves them to the keys and
// leaves the blob in place.
// False: nothing is saved (the settings are the defaults).
bool loadDeviceSettings(DeviceSettings* settings);
bool saveDeviceSettings(const DeviceSettings& settings);
bool eraseDeviceSettings();

// Small runtime values that aren't settings, each under its own NVS key.
static constexpr const char* kStateKeyBootCount = "boot_count";
static constexpr const char* kStateKeyEverConnected = "ever_conn";
static constexpr const char* kStateKeySetupFailure = "setup_fail";
static constexpr const char* kStateKeyWifiDriverCleared = "wifi_clean";

bool loadStateValue(const char* key, uint32_t* value);
bool saveStateValue(const char* key, uint32_t value);
bool eraseAllStateValues();
