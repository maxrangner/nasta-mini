#pragma once

// The one firmware version: PROJECT_VER in the top CMakeLists.txt. The build
// stores it in the app image, which is also where an update would read it.
#ifdef ESP_PLATFORM
#include "esp_app_desc.h"

inline const char* firmwareVersion() {
    return esp_app_get_description()->version;
}
#else
inline const char* firmwareVersion() {
    return "host";
}
#endif
