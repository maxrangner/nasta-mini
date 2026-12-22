#include "log_record.h"

#include <string.h>

namespace eventlog {

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc) {
    // CRC-16/CCITT-FALSE
    for (size_t i = 0; i < len; i++) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                                 : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

uint16_t recordCrc(const Record& record) {
    RecordHeader header = record.header;
    header.crc = 0;
    uint16_t crc = crc16(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    size_t len = record.header.payload_len <= kMaxPayload ? record.header.payload_len : kMaxPayload;
    return crc16(record.payload, len, crc);
}

bool recordIsValid(const Record& record) {
    return record.header.marker == kRecordMarker &&
           record.header.payload_len <= kMaxPayload &&
           record.header.crc == recordCrc(record);
}

size_t recordFlashSize(uint8_t payload_len) {
    size_t size = sizeof(RecordHeader) + payload_len;
    return (size + 3) & ~static_cast<size_t>(3);
}

void makeRecord(Record* record, RecordType type, const void* payload, size_t payload_len) {
    *record = Record {};
    if (payload_len > kMaxPayload) {
        payload_len = kMaxPayload;
    }
    record->header.marker = kRecordMarker;
    record->header.type = static_cast<uint8_t>(type);
    record->header.payload_len = static_cast<uint8_t>(payload_len);
    if (payload != nullptr && payload_len > 0) {
        memcpy(record->payload, payload, payload_len);
    }
}

}  // namespace eventlog
