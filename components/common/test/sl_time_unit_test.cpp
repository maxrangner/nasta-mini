#include "unity.h"

#include <initializer_list>

#include "sl_time.h"

// Reference times worked out separately (Python's calendar.timegm).
static constexpr uint32_t kMarch2027Change = 1806195600u;      // 2027-03-28 01:00:00 UTC
static constexpr uint32_t kOctober2027Change = 1824944400u;    // 2027-10-31 01:00:00 UTC
static constexpr uint32_t kMarchDay = 1806192000u;             // 2027-03-28 00:00:00, as local seconds too
static constexpr uint32_t kOctoberDay = 1824940800u;           // 2027-10-31 00:00:00

void test_sl_time_reads_sl_local_time(void) {
    int64_t local = 0;
    TEST_ASSERT_TRUE(sl::parseLocalTime("2026-12-24T23:39:39", &local));
    TEST_ASSERT_TRUE(local == 1798155579);
    // Anything after the seconds is ignored.
    TEST_ASSERT_TRUE(sl::parseLocalTime("2026-12-24T23:39:39.500", &local));
    TEST_ASSERT_TRUE(local == 1798155579);
    // A leap day.
    TEST_ASSERT_TRUE(sl::parseLocalTime("2028-02-29T00:00:00", &local));
    TEST_ASSERT_TRUE(local == 1835395200);

    for (const char* bad : { "", "2026-12-24", "2026-12-24 23:39:39", "2026-13-24T23:39:39",
                             "2026-12-24T24:00:00", "2026-12-24T23:60:00", "2026-12-00T23:39:39",
                             "1999-12-24T23:39:39", "abcd-ef-ghTij:kl:mn", "2026-12-24T23:39:3",
                             " 026-12-24T23:39:39" }) {
        TEST_ASSERT_FALSE_MESSAGE(sl::parseLocalTime(bad, &local), bad);
    }
    TEST_ASSERT_FALSE(sl::parseLocalTime(nullptr, &local));
}

void test_sl_time_swedish_summer_time_follows_the_eu_rule(void) {
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(1800014400u));    // 2027-01-15
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(1814443200u));    // 2027-07-01

    // The last Sunday of March and of October, at 01:00 UTC.
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(kMarch2027Change - 1));
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(kMarch2027Change));
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(kOctober2027Change - 1));
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(kOctober2027Change));

    // Other years: 2026-03-29, 2026-10-25, 2028-03-26, 2028-10-29.
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(1774746000u - 1));
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(1774746000u));
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(1792890000u - 1));
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(1792890000u));
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(1837645200u - 1));
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(1837645200u));
    TEST_ASSERT_EQUAL_INT32(7200, sl::swedishOffsetS(1856394000u - 1));
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(1856394000u));

    // New Year's Eve is winter on both sides.
    TEST_ASSERT_EQUAL_INT32(3600, sl::swedishOffsetS(1798759800u));
}

void test_sl_time_local_to_utc_in_winter_summer_and_over_midnight(void) {
    uint32_t utc = 0;
    // Christmas Eve 23:09:31 UTC; a departure at 00:10:00 local the next day.
    TEST_ASSERT_TRUE(sl::localToUtc(1798157400, 1798153771u, &utc));
    TEST_ASSERT_EQUAL_UINT32(1798153800u, utc);

    // Summer: 08:00 local is 06:00 UTC.
    TEST_ASSERT_TRUE(sl::localToUtc(1814428800, 1814421000u, &utc));
    TEST_ASSERT_EQUAL_UINT32(1814421600u, utc);

    TEST_ASSERT_FALSE(sl::localToUtc(0, 0, &utc));
    TEST_ASSERT_FALSE(sl::localToUtc(0x200000000LL, 0, &utc));
}

void test_sl_time_local_to_utc_on_the_days_the_clocks_change(void) {
    uint32_t utc = 0;
    uint32_t near = kMarch2027Change - 600;

    // March: 01:59:59 is the last winter second, 03:00:00 the first summer one.
    TEST_ASSERT_TRUE(sl::localToUtc(kMarchDay + 2 * 3600 - 1, near, &utc));
    TEST_ASSERT_EQUAL_UINT32(kMarch2027Change - 1, utc);
    TEST_ASSERT_TRUE(sl::localToUtc(kMarchDay + 3 * 3600, near, &utc));
    TEST_ASSERT_EQUAL_UINT32(kMarch2027Change, utc);
    // 02:30 doesn't exist that night: read with the offset in force now.
    TEST_ASSERT_TRUE(sl::localToUtc(kMarchDay + 2 * 3600 + 1800, near, &utc));
    TEST_ASSERT_EQUAL_UINT32(kMarch2027Change + 1800, utc);

    // October: 02:00-03:00 comes twice.
    near = kOctober2027Change - 2400;   // 00:20 UTC, 02:20 summer time
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 2 * 3600 - 1, near, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change - 3601, utc);
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 3 * 3600, near, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change + 3600, utc);

    // 02:30 local, asked at 00:20 UTC: the first one, 10 minutes away.
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 2 * 3600 + 1800, near, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change - 1800, utc);
    // Asked at 01:10 UTC (the second 02:10): the second one, 20 minutes away.
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 2 * 3600 + 1800, kOctober2027Change + 600, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change + 1800, utc);
    // Asked at 00:50 UTC (02:50 summer time) about 02:05: the one after the change.
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 2 * 3600 + 300, kOctober2027Change - 600, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change + 300, utc);
    // Asked at 01:05 UTC (the second 02:05) about 02:40: 35 minutes ahead,
    // not the first 02:40, which was 25 minutes ago.
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 2 * 3600 + 2400, kOctober2027Change + 300, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change + 2400, utc);
    // A train one minute past its time is still the first one.
    TEST_ASSERT_TRUE(sl::localToUtc(kOctoberDay + 2 * 3600 + 1140, kOctober2027Change - 2400, &utc));
    TEST_ASSERT_EQUAL_UINT32(kOctober2027Change - 2460, utc);
}

void test_sl_time_swedish_clock(void) {
    uint8_t hour = 99;
    uint8_t minute = 99;
    sl::swedishClock(1798153800u, &hour, &minute);      // 2026-12-24 23:10:00 UTC
    TEST_ASSERT_EQUAL_UINT8(0, hour);
    TEST_ASSERT_EQUAL_UINT8(10, minute);
    sl::swedishClock(1814481000u + 59, &hour, &minute); // 2027-07-01 22:30:59 UTC
    TEST_ASSERT_EQUAL_UINT8(0, hour);
    TEST_ASSERT_EQUAL_UINT8(30, minute);
    sl::swedishClock(kOctober2027Change - 1, &hour, &minute);
    TEST_ASSERT_EQUAL_UINT8(2, hour);
    TEST_ASSERT_EQUAL_UINT8(59, minute);
    sl::swedishClock(kOctober2027Change, &hour, &minute);
    TEST_ASSERT_EQUAL_UINT8(2, hour);
    TEST_ASSERT_EQUAL_UINT8(0, minute);
}
