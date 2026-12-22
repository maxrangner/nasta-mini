#include "log_queue.h"

#include <string.h>

namespace eventlog {

bool PendingQueue::push(const Record& record) {
    if (count_ > 0) {
        Record& newest = records_[(head_ + count_ - 1) % kCapacity];
        bool same =
            newest.header.type == record.header.type &&
            newest.header.payload_len == record.header.payload_len &&
            memcmp(newest.payload, record.payload, record.header.payload_len) == 0;
        if (same) {
            if (newest.header.repeat < 0xFF) {
                newest.header.repeat++;
            }
            return true;
        }
    }

    if (count_ >= kCapacity) {
        dropped_++;
        return false;
    }

    records_[(head_ + count_) % kCapacity] = record;
    count_++;
    return true;
}

bool PendingQueue::pop(Record* record) {
    if (count_ == 0 || record == nullptr) {
        return false;
    }

    *record = records_[head_];
    head_ = (head_ + 1) % kCapacity;
    count_--;
    return true;
}

uint32_t PendingQueue::takeDropped() {
    uint32_t dropped = dropped_;
    dropped_ = 0;
    return dropped;
}

}  // namespace eventlog
