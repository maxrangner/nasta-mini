#include "log_ring.h"

#include <string.h>

namespace eventlog {

LogRing::LogRing(LogFlash* flash)
    : flash_(flash) {
}

bool LogRing::readSectorHeader(uint32_t sector, SectorHeader* header) {
    if (!flash_->read(sector * kSectorSize, header, sizeof(*header))) {
        return false;
    }

    SectorHeader check = *header;
    check.crc = 0;
    uint16_t crc = crc16(reinterpret_cast<const uint8_t*>(&check), sizeof(check));
    return header->magic == kMagic && header->version == kVersion && header->crc == crc;
}

bool LogRing::startSector(uint32_t sector, uint32_t sector_seq) {
    if (!flash_->eraseSector(sector)) {
        return false;
    }

    SectorHeader header {};
    header.magic = kMagic;
    header.sector_seq = sector_seq;
    header.version = kVersion;
    header.crc = 0;
    header.crc = crc16(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    if (!flash_->write(sector * kSectorSize, &header, sizeof(header))) {
        return false;
    }

    current_sector_ = sector;
    current_sector_seq_ = sector_seq;
    write_offset_ = sizeof(SectorHeader);
    return true;
}

bool LogRing::isErased(uint32_t offset, uint32_t len) {
    uint8_t buf[64];
    while (len > 0) {
        uint32_t chunk = len < sizeof(buf) ? len : sizeof(buf);
        if (!flash_->read(offset, buf, chunk)) {
            return false;
        }
        for (uint32_t i = 0; i < chunk; i++) {
            if (buf[i] != 0xFF) {
                return false;
            }
        }
        offset += chunk;
        len -= chunk;
    }
    return true;
}

uint32_t LogRing::scanSector(uint32_t sector, Visitor visitor, void* context,
                             uint32_t* max_seq, bool* stopped) {
    uint32_t base = sector * kSectorSize;
    uint32_t offset = sizeof(SectorHeader);

    while (offset + sizeof(RecordHeader) <= kSectorSize) {
        Record record {};
        if (!flash_->read(base + offset, &record.header, sizeof(record.header))) {
            return kSectorSize;
        }

        if (record.header.marker == 0xFF) {
            // Free space only if everything after it is still erased; a record
            // torn by a power cut leaves programmed bytes behind.
            return isErased(base + offset, kSectorSize - offset) ? offset : kSectorSize;
        }

        if (record.header.marker != kRecordMarker ||
            record.header.payload_len > kMaxPayload) {
            return kSectorSize;
        }

        size_t size = recordFlashSize(record.header.payload_len);
        if (offset + size > kSectorSize) {
            return kSectorSize;
        }

        if (record.header.payload_len > 0 &&
            !flash_->read(base + offset + sizeof(RecordHeader), record.payload, record.header.payload_len)) {
            return kSectorSize;
        }

        if (recordIsValid(record)) {
            if (max_seq != nullptr && record.header.seq > *max_seq) {
                *max_seq = record.header.seq;
            }
            if (visitor != nullptr && !visitor(record, context)) {
                if (stopped != nullptr) {
                    *stopped = true;
                }
                return offset + size;
            }
        }

        offset += size;
    }

    return kSectorSize;
}

bool LogRing::init() {
    ready_ = false;
    sectors_ = flash_->sectorCount();
    if (sectors_ < 2) {
        return false;
    }

    bool found = false;
    uint32_t newest_sector = 0;
    uint32_t newest_seq = 0;
    uint32_t max_seq = 0;

    for (uint32_t sector = 0; sector < sectors_; sector++) {
        SectorHeader header {};
        if (!readSectorHeader(sector, &header)) {
            continue;
        }
        if (!found || header.sector_seq > newest_seq) {
            newest_seq = header.sector_seq;
            newest_sector = sector;
        }
        found = true;
        scanSector(sector, nullptr, nullptr, &max_seq, nullptr);
    }

    if (!found) {
        // Nothing readable: old flash data or a new partition. The other
        // sectors are ignored until they are erased for use.
        next_seq_ = 1;
        if (!startSector(0, 1)) {
            return false;
        }
        ready_ = true;
        return true;
    }

    current_sector_ = newest_sector;
    current_sector_seq_ = newest_seq;
    write_offset_ = scanSector(newest_sector, nullptr, nullptr, nullptr, nullptr);
    next_seq_ = max_seq + 1;
    ready_ = true;
    return true;
}

bool LogRing::append(Record* record) {
    if (!ready_ || record == nullptr || record->header.payload_len > kMaxPayload) {
        return false;
    }

    size_t size = recordFlashSize(record->header.payload_len);
    if (write_offset_ + size > kSectorSize) {
        uint32_t next_sector = (current_sector_ + 1) % sectors_;
        if (!startSector(next_sector, current_sector_seq_ + 1)) {
            return false;
        }
    }

    record->header.marker = kRecordMarker;
    record->header.seq = next_seq_;
    record->header.crc = recordCrc(*record);

    uint8_t buf[sizeof(RecordHeader) + kMaxPayload + 4];
    memset(buf, 0xFF, sizeof(buf));
    memcpy(buf, &record->header, sizeof(RecordHeader));
    memcpy(buf + sizeof(RecordHeader), record->payload, record->header.payload_len);

    if (!flash_->write(current_sector_ * kSectorSize + write_offset_, buf, size)) {
        // Don't reuse a half-written spot.
        write_offset_ = kSectorSize;
        return false;
    }

    write_offset_ += size;
    next_seq_++;
    return true;
}

bool LogRing::eraseAll() {
    if (!flash_->eraseAll()) {
        return false;
    }
    next_seq_ = 1;
    if (!startSector(0, 1)) {
        ready_ = false;
        return false;
    }
    ready_ = true;
    return true;
}

void LogRing::forEach(Visitor visitor, void* context) {
    if (!ready_ || visitor == nullptr) {
        return;
    }

    // Oldest sector first: the one after the newest, going round the ring.
    for (uint32_t i = 1; i <= sectors_; i++) {
        uint32_t sector = (current_sector_ + i) % sectors_;
        SectorHeader header {};
        if (!readSectorHeader(sector, &header)) {
            continue;
        }
        bool stopped = false;
        scanSector(sector, visitor, context, nullptr, &stopped);
        if (stopped) {
            return;
        }
    }
}

bool LogRing::visitNextSector(uint32_t* next_sector_seq, Visitor visitor, void* context) {
    if (!ready_ || next_sector_seq == nullptr || visitor == nullptr) {
        return false;
    }

    // Sector sequence numbers follow each other around the ring.
    uint32_t oldest_seq = current_sector_seq_ >= sectors_ ? current_sector_seq_ - sectors_ + 1 : 1;
    uint32_t seq = *next_sector_seq > oldest_seq ? *next_sector_seq : oldest_seq;
    for (; seq <= current_sector_seq_; seq++) {
        uint32_t sector = (current_sector_ + sectors_ - (current_sector_seq_ - seq)) % sectors_;
        SectorHeader header {};
        if (!readSectorHeader(sector, &header) || header.sector_seq != seq) {
            continue;
        }
        scanSector(sector, visitor, context, nullptr, nullptr);
        *next_sector_seq = seq + 1;
        return true;
    }
    return false;
}

}  // namespace eventlog
