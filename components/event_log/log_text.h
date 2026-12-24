#pragma once

#include <stddef.h>
#include <stdint.h>
#include "log_record.h"

// Pure text helpers for the event log (host-testable).
namespace eventlog {

// Parses an HTTP Date header ("Tue, 22 Dec 2026 21:30:00 GMT") to UTC seconds.
bool parseHttpDate(const char* text, uint32_t* epoch_s);

// Finds the uptime of the last ESP-IDF log line ("I (123456) tag: ...") in a
// block of log text. Returns seconds, or 0 if no line carries a timestamp.
uint32_t uptimeFromLogTail(const char* text, size_t len);

const char* recordTypeName(RecordType type);
const char* resetReasonName(uint8_t reason);
const char* wifiReasonName(uint8_t reason);
const char* fetchErrorName(uint8_t error);

// One-line description of a record's payload, without the common header
// fields (seq, boot, time). Never contains passwords, codes or MAC addresses
// of phones.
void describeRecord(const Record& record, char* out, size_t out_len);

// Wall time for one boot, taken from that boot's TIME_ANCHOR record.
struct ClockAnchor {
    bool known = false;
    uint16_t boot = 0;
    uint32_t uptime_s = 0;
    uint32_t epoch_s = 0;
};

// One line of the diagnostics, for records read oldest first:
// "boot 12  up 1:00:05  2026-12-22 21:30:05 UTC  Wi-Fi lost: ...  (x5)".
// The UTC time shows once the boot's clock is known; clock is updated
// from TIME_ANCHOR records as they pass.
void formatRecordLine(const Record& record, ClockAnchor* clock, char* out, size_t out_len);

}  // namespace eventlog
