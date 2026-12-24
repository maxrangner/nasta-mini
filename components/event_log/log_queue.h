#pragma once

#include <stddef.h>
#include <stdint.h>
#include "log_record.h"

namespace eventlog {

// Records waiting in RAM to be written to flash by the network task.
// An event identical to the newest pending one is folded into it (repeat
// count) instead of taking a new slot. Not thread-safe: the device wraps
// calls in a spinlock.
class PendingQueue {
public:
    static constexpr size_t kCapacity = 24;

    // False if the queue is full; the event is then counted as dropped.
    bool push(const Record& record);
    bool pop(Record* record);
    size_t size() const { return count_; }

    // Returns and clears the number of dropped events.
    uint32_t takeDropped();

private:
    Record records_[kCapacity] {};
    size_t head_ = 0;
    size_t count_ = 0;
    uint32_t dropped_ = 0;
};

}  // namespace eventlog
