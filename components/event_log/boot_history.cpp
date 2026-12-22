#include "boot_history.h"

namespace eventlog {

bool isFaultReset(uint8_t reset_reason) {
    // Values of esp_reset_reason_t (esp_system.h, IDF 5.5).
    switch (reset_reason) {
        case 4:   // PANIC
        case 5:   // INT_WDT
        case 6:   // TASK_WDT
        case 7:   // WDT
        case 9:   // BROWNOUT
        case 14:  // PWR_GLITCH
        case 15:  // CPU_LOCKUP
            return true;
        default:
            return false;
    }
}

bool hasRepeatedCrashes(const BootSummary* boots, size_t count) {
    if (boots == nullptr || count < kRepeatedCrashCount) {
        return false;
    }

    uint32_t total_uptime_s = 0;
    for (size_t i = 0; i < kRepeatedCrashCount; i++) {
        if (!isFaultReset(boots[i].reset_reason)) {
            return false;
        }
        total_uptime_s += boots[i].prev_uptime_s;
    }
    return total_uptime_s < kRepeatedCrashWindowS;
}

}  // namespace eventlog
