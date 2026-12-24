#pragma once

#include <stdint.h>

// Time as SL gives it. Departure times come as Swedish local time without a
// zone ("2026-12-24T23:39:39"); SL's clock comes from the reply's Date header
// (UTC). Pure code, host-tested.
namespace sl {

// Days since 1970-01-01 for a date, and back.
int64_t daysFromCivil(int year, unsigned month, unsigned day);
void civilFromDays(int64_t days, int* year, unsigned* month, unsigned* day);

// SL's local time text as seconds since 1970, counted as if it were UTC.
bool parseLocalTime(const char* text, int64_t* local_s);

// Sweden's offset from UTC in seconds: 3600 in winter, 7200 in summer. The EU
// rule: summer time runs from the last Sunday of March to the last Sunday of
// October, changing at 01:00 UTC.
int32_t swedishOffsetS(uint32_t utc_s);

// A Swedish local time as Unix seconds (UTC). One hour in October comes
// twice; near_utc_s (SL's clock now) picks the reading closest to it.
bool localToUtc(int64_t local_s, uint32_t near_utc_s, uint32_t* utc_s);

// What a Swedish clock shows at this moment.
void swedishClock(uint32_t utc_s, uint8_t* hour, uint8_t* minute);

}  // namespace sl
