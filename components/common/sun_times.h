#pragma once

#include <stdint.h>

// Where the sun is, for night mode. The device has no place setting: SL is
// Stockholm's transit, so the place is Stockholm.
namespace sun {

// Is the sun below the horizon in Stockholm at this time (UTC, seconds since
// 1970)? Sunrise and sunset come out within a few minutes of the almanac.
bool isDown(uint32_t utc_s);

}
