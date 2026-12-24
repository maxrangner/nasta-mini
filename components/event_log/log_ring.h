#pragma once

#include <stddef.h>
#include <stdint.h>
#include "log_record.h"

namespace eventlog {

static constexpr uint32_t kSectorSize = 4096;

// Raw access to the log area. The device uses the "eventlog" partition;
// host tests use a RAM fake with NOR-flash semantics.
class LogFlash {
public:
    virtual ~LogFlash() = default;
    virtual bool read(uint32_t offset, void* dst, size_t len) = 0;
    virtual bool write(uint32_t offset, const void* src, size_t len) = 0;
    virtual bool eraseSector(uint32_t sector) = 0;
    virtual bool eraseAll() = 0;
    virtual uint32_t sectorCount() const = 0;
};

// Append-only ring of sectors. Each sector starts with a header holding an
// increasing sector sequence number; the newest sector is found at init and
// the oldest is erased when the ring is full. Not thread-safe: the caller
// serialises access.
class LogRing {
public:
    explicit LogRing(LogFlash* flash);

    // Scans the flash. Starts a new ring if there is no valid sector.
    bool init();

    // Stamps seq and crc, then writes the record.
    bool append(Record* record);

    // Erases everything and starts a fresh ring.
    bool eraseAll();

    // Visits valid records, oldest first. Return false from the visitor to stop.
    using Visitor = bool (*)(const Record& record, void* context);
    void forEach(Visitor visitor, void* context);

    // Reads the log one sector per call, oldest first, so the caller can let
    // others write in between. Start with *next_sector_seq = 0; returns false
    // when there is nothing more to read.
    bool visitNextSector(uint32_t* next_sector_seq, Visitor visitor, void* context);

    uint32_t nextSeq() const { return next_seq_; }

private:
    struct SectorHeader {
        uint32_t magic;
        uint32_t sector_seq;
        uint16_t version;
        uint16_t crc;
        uint32_t reserved;
    };
    static_assert(sizeof(SectorHeader) == 16, "sector header layout");

    static constexpr uint32_t kMagic = 0x474F4C4E;   // "NLOG"
    static constexpr uint16_t kVersion = 1;

    bool readSectorHeader(uint32_t sector, SectorHeader* header);
    bool startSector(uint32_t sector, uint32_t sector_seq);
    // Scans records in a sector. Returns the offset of the first free byte,
    // or kSectorSize if the rest of the sector can't be used.
    uint32_t scanSector(uint32_t sector, Visitor visitor, void* context, uint32_t* max_seq, bool* stopped);
    bool isErased(uint32_t offset, uint32_t len);

    LogFlash* flash_;
    uint32_t sectors_ = 0;
    uint32_t current_sector_ = 0;
    uint32_t current_sector_seq_ = 0;
    uint32_t write_offset_ = 0;
    uint32_t next_seq_ = 1;
    bool ready_ = false;
};

}  // namespace eventlog
