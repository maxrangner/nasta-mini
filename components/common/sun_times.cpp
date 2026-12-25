#include "sun_times.h"

#include <math.h>
#include "sl_time.h"

namespace sun {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kLatitudeRad = 59.33f * kPi / 180.0f;
constexpr float kLongitudeDeg = 18.07f;
// The sun counts as down when its centre is 0.833 degrees under the horizon
// (its own half width, and the bending of light in the air): cos(90.833).
constexpr float kCosZenithAtHorizon = -0.014538f;

}

// The formulas are NOAA's short ones (a few sine terms for the sun's
// declination and for the difference between sun time and clock time).
bool isDown(uint32_t utc_s) {
    const uint32_t day_s = utc_s % 86400;
    const int64_t days = utc_s / 86400;

    int year = 0;
    unsigned month = 0;
    unsigned day = 0;
    sl::civilFromDays(days, &year, &month, &day);
    const int day_of_year = static_cast<int>(days - sl::daysFromCivil(year, 1, 1));    // 0 = 1 January

    const float hours = day_s / 3600.0f;
    const float year_angle = 2.0f * kPi / 365.0f * (day_of_year + (hours - 12.0f) / 24.0f);

    // Sun time minus clock time, in minutes.
    const float equation_of_time = 229.18f * (0.000075f
        + 0.001868f * cosf(year_angle) - 0.032077f * sinf(year_angle)
        - 0.014615f * cosf(2 * year_angle) - 0.040849f * sinf(2 * year_angle));

    // How far north of the equator the sun stands, in radians.
    const float declination = 0.006918f
        - 0.399912f * cosf(year_angle) + 0.070257f * sinf(year_angle)
        - 0.006758f * cosf(2 * year_angle) + 0.000907f * sinf(2 * year_angle)
        - 0.002697f * cosf(3 * year_angle) + 0.00148f * sinf(3 * year_angle);

    // Sun time in Stockholm, in minutes, and the sun's angle from due south.
    const float sun_minutes = day_s / 60.0f + equation_of_time + 4.0f * kLongitudeDeg;
    const float hour_angle = (sun_minutes / 4.0f - 180.0f) * kPi / 180.0f;

    const float cos_zenith = sinf(kLatitudeRad) * sinf(declination)
        + cosf(kLatitudeRad) * cosf(declination) * cosf(hour_angle);
    return cos_zenith < kCosZenithAtHorizon;
}

}
