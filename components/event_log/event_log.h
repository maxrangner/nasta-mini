#pragma once

#include <stddef.h>
#include <stdint.h>
#include "log_record.h"
#include "log_ring.h"

// Persistent event log for field diagnostics. A library, not a task:
// - eventLogRecord() can be called from any task (queued in RAM),
// - the network task writes the queue to flash with eventLogFlush(),
// - an 8 KB RAM text log keeps the last ESP_LOG lines across a reset.
// Never record passwords, setup codes or phone MAC addresses.

// Call once from app_main after NVS is initialised.
bool eventLogInit(const char* firmware_version, bool nvs_was_erased);

void eventLogRecord(eventlog::RecordType type, const void* payload = nullptr, size_t payload_len = 0);

template <typename T>
inline void eventLogRecordPayload(eventlog::RecordType type, const T& payload) {
    eventLogRecord(type, &payload, sizeof(payload));
}

// Writes queued records to flash. Network task only.
void eventLogFlush();

// Anchors log times to UTC once per boot (from the SL Date header).
void eventLogSetWallClock(uint32_t epoch_s);

void eventLogRecordHealth(int8_t rssi);

uint32_t eventLogBootCount();

// Factory reset: erases the flash ring and the RAM text log.
bool eventLogEraseAll();

// Visits records oldest first while holding the log lock.
void eventLogForEach(eventlog::LogRing::Visitor visitor, void* context);

// The previous boot's RAM text log (sanitised), or nullptr if none survived.
const char* eventLogPreviousText(size_t* len);

// Boot records, newest first, for the "repeated crashes" rule.
struct BootSummary {
    uint8_t reset_reason;
    uint32_t prev_uptime_s;   // uptime of the boot before this one
};
size_t eventLogRecentBoots(BootSummary* out, size_t max);
