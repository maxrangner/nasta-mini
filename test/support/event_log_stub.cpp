// Host stand-in for the device event log: records are dropped.
#include "event_log.h"

bool eventLogInit(const char*, bool) { return true; }
void eventLogRecord(eventlog::RecordType, const void*, size_t) {}
void eventLogFlush() {}
void eventLogSetWallClock(uint32_t) {}
void eventLogRecordHealth(int8_t) {}
uint32_t eventLogBootCount() { return 1; }
bool eventLogEraseAll() { return true; }
void eventLogForEach(eventlog::LogRing::Visitor, void*) {}
bool eventLogVisitNextSector(uint32_t*, eventlog::LogRing::Visitor, void*) { return false; }
const char* eventLogPreviousText(size_t* len) { if (len) *len = 0; return nullptr; }

// Tests set these to simulate earlier boots (newest first).
BootSummary g_stub_boots[8] {};
size_t g_stub_boot_count = 0;

size_t eventLogRecentBoots(BootSummary* out, size_t max) {
    size_t count = g_stub_boot_count < max ? g_stub_boot_count : max;
    for (size_t i = 0; i < count; i++) {
        out[i] = g_stub_boots[i];
    }
    return count;
}
