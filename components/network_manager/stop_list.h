#pragma once

#include <stddef.h>
#include <stdint.h>

// SL's stop list (/v1/sites?expand=false, ~1.35 MB, ~6,500 stops) kept as a
// compact copy in the `stoplist` partition (~124 KB), so the setup page can
// search stops while the phone has no internet. Pure code, host-tested.
namespace stops {

static constexpr size_t kMaxText = 63;      // name and note are cut to this many bytes

struct Stop {
    uint32_t id = 0;
    char name[kMaxText + 1] = {};
    char note[kMaxText + 1] = {};           // e.g. the island or "ersättningstrafik"
};

// Reads the JSON array in chunks of any size and calls emit for every stop
// (an object with a numeric "id" and a string "name"). Never holds the list.
class StopListParser {
public:
    using Emit = bool (*)(const Stop& stop, void* context);   // false stops parsing

    void reset();
    // False when the JSON is malformed or emit asked to stop.
    bool feed(const char* data, size_t length, Emit emit, void* context);

private:
    void appendToString(char c);
    void appendCodePoint(uint32_t code_point);
    bool finishString();
    void finishNumber();
    bool endObject(Emit emit, void* context);

    int depth_ = 0;
    bool in_string_ = false;
    bool escape_ = false;
    uint8_t unicode_left_ = 0;
    uint32_t unicode_value_ = 0;
    bool after_colon_ = false;
    bool string_is_key_ = false;
    char text_[kMaxText + 1] = {};
    size_t text_length_ = 0;
    char key_[8] = {};
    bool in_number_ = false;
    bool number_ok_ = false;
    uint32_t number_ = 0;
    Stop stop_ {};
    bool has_id_ = false;
    bool has_name_ = false;
};

// Record in flash: u32 id (little endian), u8 name length, name, u8 note
// length, note. Returns the bytes written, or 0 if out is too small.
size_t encodeRecord(const Stop& stop, uint8_t* out, size_t out_length);
static constexpr size_t kMaxRecordSize = 4 + 1 + kMaxText + 1 + kMaxText;

// Reads the record at data. Returns its size, or 0 if it's cut or invalid.
size_t decodeRecord(const uint8_t* data, size_t length, Stop* out);

// The partition starts with this header; records follow at kDataOffset.
struct ListHeader {
    char magic[4];          // "STOP"
    uint16_t version;       // kListVersion
    uint16_t reserved;
    uint32_t count;
    uint32_t data_length;
    uint32_t data_crc;      // CRC-32 of the records
    uint32_t header_crc;    // CRC-32 of the fields above
};
static constexpr uint16_t kListVersion = 1;
static constexpr size_t kDataOffset = 4096;

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t length);
ListHeader makeHeader(uint32_t count, uint32_t data_length, uint32_t data_crc);
bool headerIsValid(const ListHeader& header, size_t partition_size);

// How well name matches query (case and å/ä/ö insensitive):
// 0 no match, 1 inside a word, 2 a word starts with it, 3 the name starts with it, 4 equal.
int matchRank(const char* name, const char* query);

struct SearchResult {
    Stop stop;
    int rank = 0;
};

// The best matches among the records in data, best first. Returns how many.
size_t search(const uint8_t* data, size_t length, const char* query,
              SearchResult* results, size_t max_results);

}  // namespace stops
