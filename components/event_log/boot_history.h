#pragma once

#include <stddef.h>
#include <stdint.h>

// One boot from the event log, for the "repeated crashes" rule.
struct BootSummary {
    uint8_t reset_reason;     // why the previous run ended (esp_reset_reason_t)
    uint32_t prev_uptime_s;   // how long that previous run lasted
};

namespace eventlog {

static constexpr size_t kRepeatedCrashCount = 3;
static constexpr uint32_t kRepeatedCrashWindowS = 60 * 60;

// True for reset reasons that mean the firmware or hardware failed
// (panic, watchdogs, brownout, lock-up), not a plain power cycle or restart.
bool isFaultReset(uint8_t reset_reason);

// boots: newest first. True if the last kRepeatedCrashCount runs all ended
// in a fault and together lasted less than an hour.
bool hasRepeatedCrashes(const BootSummary* boots, size_t count);

}  // namespace eventlog
