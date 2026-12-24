#include "sl_time.h"

#include <stdio.h>
#include <string.h>

namespace sl {

static constexpr int32_t kWinterOffsetS = 3600;
static constexpr int32_t kSummerOffsetS = 7200;
static constexpr int64_t kDayS = 86400;

int64_t daysFromCivil(int year, unsigned month, unsigned day) {
    // Howard Hinnant's days_from_civil: days since 1970-01-01.
    year -= month <= 2 ? 1 : 0;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

// The reverse (civil_from_days, same source).
void civilFromDays(int64_t days, int* year, unsigned* month, unsigned* day) {
    days += 719468;
    const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *day = doy - (153 * mp + 2) / 5 + 1;
    *month = mp < 10 ? mp + 3 : mp - 9;
    *year = static_cast<int>(yoe + era * 400 + (*month <= 2 ? 1 : 0));
}

bool parseLocalTime(const char* text, int64_t* local_s) {
    if (text == nullptr || local_s == nullptr || strlen(text) < 19) {
        return false;
    }
    // Exactly "YYYY-MM-DDTHH:MM:SS"; anything after the seconds is ignored.
    static const char kShape[] = "dddd-dd-ddTdd:dd:dd";
    for (int i = 0; i < 19; i++) {
        bool digit = text[i] >= '0' && text[i] <= '9';
        if (kShape[i] == 'd' ? !digit : text[i] != kShape[i]) {
            return false;
        }
    }

    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (sscanf(text, "%4d-%2d-%2dT%2d:%2d:%2d", &year, &month, &day, &hour, &minute, &second) != 6) {
        return false;
    }
    if (year < 2020 || year > 2105 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 60) {
        return false;
    }

    *local_s = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)) * kDayS +
               hour * 3600 + minute * 60 + second;
    return true;
}

// 01:00 UTC on the last Sunday of a 31-day month.
static int64_t lastSundayChange(int year, unsigned month) {
    int64_t last_day = daysFromCivil(year, month, 31);
    // 1970-01-01 was a Thursday: (days + 4) % 7 is 0 on a Sunday.
    int64_t sunday = last_day - (last_day + 4) % 7;
    return sunday * kDayS + 3600;
}

int32_t swedishOffsetS(uint32_t utc_s) {
    int year = 0;
    unsigned month = 0;
    unsigned day = 0;
    civilFromDays(utc_s / kDayS, &year, &month, &day);
    bool summer = utc_s >= lastSundayChange(year, 3) && utc_s < lastSundayChange(year, 10);
    return summer ? kSummerOffsetS : kWinterOffsetS;
}

bool localToUtc(int64_t local_s, uint32_t near_utc_s, uint32_t* utc_s) {
    if (utc_s == nullptr || local_s < kSummerOffsetS || local_s > 0xFFFFFFFFLL) {
        return false;
    }

    // A reading is right when the offset it assumes is the one in force then.
    uint32_t as_winter = static_cast<uint32_t>(local_s - kWinterOffsetS);
    uint32_t as_summer = static_cast<uint32_t>(local_s - kSummerOffsetS);
    bool winter_ok = swedishOffsetS(as_winter) == kWinterOffsetS;
    bool summer_ok = swedishOffsetS(as_summer) == kSummerOffsetS;

    if (winter_ok && summer_ok) {
        // The hour that comes twice in October.
        int64_t winter_away = static_cast<int64_t>(as_winter) - near_utc_s;
        int64_t summer_away = static_cast<int64_t>(as_summer) - near_utc_s;
        if (winter_away < 0) winter_away = -winter_away;
        if (summer_away < 0) summer_away = -summer_away;
        *utc_s = summer_away <= winter_away ? as_summer : as_winter;
    } else if (winter_ok) {
        *utc_s = as_winter;
    } else if (summer_ok) {
        *utc_s = as_summer;
    } else {
        // The hour that is skipped in March: go by the offset in force now.
        *utc_s = static_cast<uint32_t>(local_s - swedishOffsetS(near_utc_s));
    }
    return true;
}

void swedishClock(uint32_t utc_s, uint8_t* hour, uint8_t* minute) {
    uint32_t seconds_of_day = static_cast<uint32_t>(
        (static_cast<uint64_t>(utc_s) + static_cast<uint32_t>(swedishOffsetS(utc_s))) % kDayS);
    *hour = static_cast<uint8_t>(seconds_of_day / 3600);
    *minute = static_cast<uint8_t>(seconds_of_day / 60 % 60);
}

}  // namespace sl
