#include "unity.h"

#include "sl_time.h"
#include "sun_times.h"

// Sunrise and sunset in Stockholm, UTC, worked out with NOAA's full solar
// calculator (the long formulas, in double precision). 21 December and
// 21 June agree with the almanac: up 08:43 and down 14:48, up 03:31 and down
// 22:08, Swedish time.
struct SunDay {
    const char* date;
    uint32_t rise_s;
    uint32_t set_s;
};

static const SunDay kDays[] = {
    { "2026-12-21", 1797839010u, 1797860910u },     // 07:43:30, 13:48:30
    { "2026-12-25", 1798184700u, 1798206660u },     // 07:45:00, 13:51:00
    { "2027-01-15", 1799998260u, 1800023040u },     // 07:31:00, 14:24:00
    { "2027-03-20", 1805518260u, 1805562090u },     // 04:51:00, 17:01:30
    { "2027-05-01", 1809139800u, 1809196890u },     // 02:50:00, 18:41:30
    { "2027-06-21", 1813541460u, 1813608510u },     // 01:31:00, 20:08:30
    { "2027-08-10", 1817866380u, 1817923920u },     // 02:53:00, 18:52:00
    { "2027-09-23", 1821674040u, 1821717930u },     // 04:34:00, 16:45:30
    { "2027-11-01", 1825049190u, 1825080930u },     // 06:06:30, 14:55:30
    { "2028-02-29", 1835416020u, 1835453700u },     // 05:47:00, 16:15:00
    { "2030-06-21", 1908235860u, 1908302910u },     // 01:31:00, 20:08:30
    { "2035-12-21", 2081835810u, 2081857710u },     // 07:43:30, 13:48:30
};

void test_sun_rises_and_sets_within_four_minutes_of_the_almanac(void)
{
    const uint32_t kMargin = 4 * 60;
    for (const SunDay& day : kDays) {
        TEST_ASSERT_TRUE_MESSAGE(sun::isDown(day.rise_s - kMargin), day.date);
        TEST_ASSERT_FALSE_MESSAGE(sun::isDown(day.rise_s + kMargin), day.date);
        TEST_ASSERT_FALSE_MESSAGE(sun::isDown(day.set_s - kMargin), day.date);
        TEST_ASSERT_TRUE_MESSAGE(sun::isDown(day.set_s + kMargin), day.date);
    }
}

// Each day of ten years: down at midnight Swedish winter time, up at noon,
// and one sunrise and one sunset in between.
void test_sun_is_down_at_midnight_and_up_at_noon_every_day(void)
{
    const int64_t first = sl::daysFromCivil(2026, 1, 1);
    const int64_t last = sl::daysFromCivil(2036, 1, 1);
    for (int64_t day = first; day < last; day++) {
        const uint32_t midnight = static_cast<uint32_t>(day * 86400 - 3600);    // 23:00 UTC
        TEST_ASSERT_TRUE(sun::isDown(midnight));
        TEST_ASSERT_FALSE(sun::isDown(midnight + 12 * 3600));

        int changes = 0;
        bool down = true;
        for (uint32_t s = 0; s <= 86400; s += 120) {
            const bool now_down = sun::isDown(midnight + s);
            if (now_down != down) changes++;
            down = now_down;
        }
        TEST_ASSERT_EQUAL_INT(2, changes);
    }
}

// The plan's own example: in late December the night is about 14:50 to 08:45.
void test_sun_december_night_is_about_ten_to_three_until_quarter_to_nine(void)
{
    uint32_t utc = 0;
    // 25 December 2026, Swedish time (UTC + 1 h).
    const uint32_t day = static_cast<uint32_t>(sl::daysFromCivil(2026, 12, 25) * 86400);
    utc = day + 8 * 3600 + 30 * 60 - 3600;      // 08:30
    TEST_ASSERT_TRUE(sun::isDown(utc));
    utc = day + 9 * 3600 - 3600;                // 09:00
    TEST_ASSERT_FALSE(sun::isDown(utc));
    utc = day + 14 * 3600 + 40 * 60 - 3600;     // 14:40
    TEST_ASSERT_FALSE(sun::isDown(utc));
    utc = day + 15 * 3600 - 3600;               // 15:00
    TEST_ASSERT_TRUE(sun::isDown(utc));
}
