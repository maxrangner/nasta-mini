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
const char* eventLogPreviousText(size_t* len) { if (len) *len = 0; return nullptr; }
size_t eventLogRecentBoots(BootSummary*, size_t) { return 0; }
