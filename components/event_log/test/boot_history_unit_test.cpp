#include "boot_history.h"
#include "unity.h"

void test_repeated_crashes_needs_three_fault_runs_within_an_hour(void)
{
    // reset reasons: 1 power-on, 3 software, 4 panic, 6 task watchdog, 9 brownout
    BootSummary crashes[] = { {4, 120}, {6, 300}, {4, 600} };
    TEST_ASSERT_TRUE(eventlog::hasRepeatedCrashes(crashes, 3));

    BootSummary slow[] = { {4, 1800}, {6, 1200}, {4, 1200} };   // 70 min together
    TEST_ASSERT_FALSE(eventlog::hasRepeatedCrashes(slow, 3));

    BootSummary with_power_cycle[] = { {4, 60}, {1, 60}, {4, 60} };
    TEST_ASSERT_FALSE(eventlog::hasRepeatedCrashes(with_power_cycle, 3));

    BootSummary with_restart[] = { {4, 60}, {3, 60}, {9, 60} };
    TEST_ASSERT_FALSE(eventlog::hasRepeatedCrashes(with_restart, 3));

    TEST_ASSERT_FALSE(eventlog::hasRepeatedCrashes(crashes, 2));
    TEST_ASSERT_FALSE(eventlog::hasRepeatedCrashes(nullptr, 3));
}
