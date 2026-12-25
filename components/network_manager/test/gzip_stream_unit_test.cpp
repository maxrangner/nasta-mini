#include "unity.h"

#include <string.h>
#include <string>
#include <vector>

#include "crc32.h"
#include "departure_parser.h"
#include "gzip_stream.h"
#include "test_inflate.h"

std::string readFixture(const char* name);

namespace {

// Stands in for the device's unpacker: collects the packed data and unpacks
// it once it is all there. The output goes out in pieces, as on the device.
class WholeInflater : public gzip::Inflater {
public:
    void reset() override {
        packed_.clear();
        done_ = false;
    }

    bool feed(const uint8_t* data, size_t length, gzip::Output output, void* context) override {
        packed_.insert(packed_.end(), data, data + length);
        std::vector<uint8_t> unpacked;
        InflateResult result = testInflate(packed_.data(), packed_.size(), &unpacked);
        if (result == InflateResult::NEED_MORE) {
            return true;
        }
        if (result == InflateResult::BAD) {
            return false;
        }
        done_ = true;
        for (size_t sent = 0; sent < unpacked.size(); sent += 1000) {
            size_t piece = unpacked.size() - sent < 1000 ? unpacked.size() - sent : 1000;
            if (!output(unpacked.data() + sent, piece, context)) {
                return false;
            }
        }
        return true;
    }

    bool done() const override { return done_; }

private:
    std::vector<uint8_t> packed_;
    bool done_ = false;
};

bool collectOutput(const uint8_t* data, size_t length, void* context) {
    static_cast<std::string*>(context)->append(reinterpret_cast<const char*>(data), length);
    return true;
}

bool refuseOutput(const uint8_t*, size_t, void*) {
    return false;
}

bool feedParser(const uint8_t* data, size_t length, void* context) {
    return static_cast<sl::DepartureParser*>(context)->feed(reinterpret_cast<const char*>(data), length);
}

void appendLittleEndian(std::string* out, uint32_t value, int bytes) {
    for (int i = 0; i < bytes; i++) {
        out->push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

constexpr uint8_t kHeaderCrc = 0x02;
constexpr uint8_t kExtra = 0x04;
constexpr uint8_t kName = 0x08;
constexpr uint8_t kComment = 0x10;

// A gzip file made by hand: the header parts the flags name, the text as one
// unpacked ("stored") deflate block, then the CRC-32 and the length.
std::string makeGzip(uint8_t flags, const std::string& text) {
    std::string file;
    file.push_back('\x1f');
    file.push_back('\x8b');
    file.push_back('\x08');
    file.push_back(static_cast<char>(flags));
    file.append(4, '\0');       // time
    file.push_back('\0');       // extra flags
    file.push_back('\xff');     // system: unknown
    if (flags & kExtra) {
        appendLittleEndian(&file, 5, 2);
        file.append("ab\0cd", 5);
    }
    if (flags & kName) {
        file.append("reply.json");
        file.push_back('\0');
    }
    if (flags & kComment) {
        file.append("a comment");
        file.push_back('\0');
    }
    if (flags & kHeaderCrc) {
        file.append("\x12\x34", 2);
    }

    file.push_back('\x01');     // last block, stored
    appendLittleEndian(&file, static_cast<uint32_t>(text.size()), 2);
    appendLittleEndian(&file, ~static_cast<uint32_t>(text.size()), 2);
    file.append(text);

    appendLittleEndian(&file, crc32(0, reinterpret_cast<const uint8_t*>(text.data()), text.size()), 4);
    appendLittleEndian(&file, static_cast<uint32_t>(text.size()), 4);
    return file;
}

struct Unpacked {
    bool fed = true;
    bool finished = false;
    std::string text;
};

Unpacked unpackInChunks(const std::string& file, size_t chunk) {
    WholeInflater inflater;
    gzip::Stream stream;
    Unpacked result;
    stream.begin(&inflater, collectOutput, &result.text);
    for (size_t offset = 0; offset < file.size() && result.fed; offset += chunk) {
        size_t length = file.size() - offset < chunk ? file.size() - offset : chunk;
        result.fed = stream.feed(reinterpret_cast<const uint8_t*>(file.data()) + offset, length);
    }
    result.finished = result.fed && stream.finish();
    return result;
}

const char* const kText = "{\"departures\":[],\"stop_deviations\":[]}";

}  // namespace

void test_crc32_matches_the_standard_value(void) {
    const uint8_t* digits = reinterpret_cast<const uint8_t*>("123456789");
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(0, digits, 9));
    // In pieces gives the same as in one go.
    uint32_t crc = crc32(0, digits, 4);
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(crc, digits + 4, 5));
    TEST_ASSERT_EQUAL_HEX32(0u, crc32(0, digits, 0));
}

void test_gzip_unpacks_the_real_sl_replies(void) {
    for (const char* name : { "slussen", "tcentralen", "tcentralen_metro", "odenplan", "odenplan_night", "empty" }) {
        std::string packed = readFixture((std::string(name) + ".gz").c_str());
        std::string plain = readFixture((std::string(name) + ".json").c_str());
        // In the device's read size, and in smaller pieces.
        for (size_t chunk : { size_t(2048), size_t(700) }) {
            Unpacked unpacked = unpackInChunks(packed, chunk);
            TEST_ASSERT_TRUE_MESSAGE(unpacked.fed, name);
            TEST_ASSERT_TRUE_MESSAGE(unpacked.finished, name);
            TEST_ASSERT_TRUE_MESSAGE(unpacked.text == plain, name);
        }
    }
}

void test_gzip_reply_gives_the_same_departures_as_the_plain_one(void) {
    std::string packed = readFixture("slussen.gz");
    std::string plain = readFixture("slussen.json");

    sl::DepartureParser from_plain;
    from_plain.reset(TransportMode::UNKNOWN);
    TEST_ASSERT_TRUE(from_plain.feed(plain.data(), plain.size()));
    TEST_ASSERT_TRUE(from_plain.complete());

    sl::DepartureParser from_packed;
    from_packed.reset(TransportMode::UNKNOWN);
    WholeInflater inflater;
    gzip::Stream stream;
    stream.begin(&inflater, feedParser, &from_packed);
    for (size_t offset = 0; offset < packed.size(); offset += 2048) {
        size_t length = packed.size() - offset < 2048 ? packed.size() - offset : 2048;
        TEST_ASSERT_TRUE(stream.feed(reinterpret_cast<const uint8_t*>(packed.data()) + offset, length));
    }
    TEST_ASSERT_TRUE(stream.finish());
    TEST_ASSERT_TRUE(from_packed.complete());
    TEST_ASSERT_EQUAL_UINT32(plain.size(), stream.unpackedSize());
    TEST_ASSERT_EQUAL_UINT(from_plain.listed(), from_packed.listed());
    TEST_ASSERT_TRUE(from_plain.listed() > 0);
    TEST_ASSERT_EQUAL_MEMORY(&from_plain.result(), &from_packed.result(), sizeof(Departures));
}

void test_gzip_header_parts_at_every_split(void) {
    for (uint8_t flags : { uint8_t(0), kExtra, kName, kComment, kHeaderCrc,
                           uint8_t(kExtra | kName | kComment | kHeaderCrc) }) {
        std::string file = makeGzip(flags, kText);
        // One byte at a time is every possible split point.
        for (size_t chunk : { file.size(), size_t(1), size_t(3) }) {
            Unpacked unpacked = unpackInChunks(file, chunk);
            TEST_ASSERT_TRUE(unpacked.fed);
            TEST_ASSERT_TRUE(unpacked.finished);
            TEST_ASSERT_EQUAL_STRING(kText, unpacked.text.c_str());
        }
    }

    // Nothing in it is fine too.
    Unpacked empty = unpackInChunks(makeGzip(0, ""), 1);
    TEST_ASSERT_TRUE(empty.finished);
    TEST_ASSERT_EQUAL_UINT(0, empty.text.size());
}

void test_gzip_refuses_what_is_not_gzip(void) {
    // A plain JSON reply, as SL sends when it ignores the request for gzip.
    TEST_ASSERT_FALSE(unpackInChunks(kText, 1).fed);

    std::string file = makeGzip(0, kText);
    std::string wrong_magic = file;
    wrong_magic[1] = '\x8c';
    TEST_ASSERT_FALSE(unpackInChunks(wrong_magic, 1).fed);

    std::string wrong_method = file;
    wrong_method[2] = '\x07';
    TEST_ASSERT_FALSE(unpackInChunks(wrong_method, 1).fed);

    std::string unknown_flag = file;
    unknown_flag[3] = '\x20';
    TEST_ASSERT_FALSE(unpackInChunks(unknown_flag, 1).fed);

    // The packed part itself is broken: block type 3 doesn't exist.
    std::string bad_block = file;
    bad_block[10] = '\x07';
    TEST_ASSERT_FALSE(unpackInChunks(bad_block, file.size()).fed);
}

void test_gzip_checks_crc_and_length_at_the_end(void) {
    std::string file = makeGzip(kName, kText);

    std::string wrong_crc = file;
    wrong_crc[file.size() - 8] ^= 0x01;
    Unpacked unpacked = unpackInChunks(wrong_crc, 5);
    TEST_ASSERT_TRUE(unpacked.fed);
    TEST_ASSERT_FALSE(unpacked.finished);

    std::string wrong_length = file;
    wrong_length[file.size() - 4] ^= 0x01;
    TEST_ASSERT_FALSE(unpackInChunks(wrong_length, 5).finished);

    // One byte of the text changed on the way.
    std::string changed = file;
    changed[file.size() - 12] ^= 0x20;
    TEST_ASSERT_FALSE(unpackInChunks(changed, 5).finished);

    // Something after the end.
    TEST_ASSERT_FALSE(unpackInChunks(file + "x", 5).finished);
}

void test_gzip_cut_off_anywhere_is_never_accepted(void) {
    std::string file = makeGzip(kExtra | kName, kText);
    for (size_t length = 0; length < file.size(); length++) {
        TEST_ASSERT_FALSE(unpackInChunks(file.substr(0, length), 4).finished);
    }

    std::string packed = readFixture("empty.gz");
    for (size_t length : { size_t(9), size_t(10), size_t(11), packed.size() / 2, packed.size() - 9,
                           packed.size() - 8, packed.size() - 1 }) {
        TEST_ASSERT_FALSE(unpackInChunks(packed.substr(0, length), 2048).finished);
    }
}

void test_gzip_stops_when_the_output_says_stop_and_can_start_again(void) {
    std::string file = makeGzip(0, kText);
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(file.data());

    WholeInflater inflater;
    gzip::Stream stream;
    stream.begin(&inflater, refuseOutput, nullptr);
    TEST_ASSERT_FALSE(stream.feed(bytes, file.size()));
    TEST_ASSERT_FALSE(stream.outputAccepted());
    // It stays failed.
    TEST_ASSERT_FALSE(stream.feed(bytes, 1));
    TEST_ASSERT_FALSE(stream.finish());

    // Bad gzip data is told apart from the output saying stop.
    std::string text;
    stream.begin(&inflater, collectOutput, &text);
    TEST_ASSERT_TRUE(stream.outputAccepted());
    TEST_ASSERT_FALSE(stream.feed(reinterpret_cast<const uint8_t*>("no"), 2));
    TEST_ASSERT_TRUE(stream.outputAccepted());

    // The same stream and inflater take the next reply.
    stream.begin(&inflater, collectOutput, &text);
    TEST_ASSERT_TRUE(stream.feed(bytes, file.size()));
    TEST_ASSERT_TRUE(stream.finish());
    TEST_ASSERT_EQUAL_STRING(kText, text.c_str());

    // Nothing fed at all is not a reply.
    stream.begin(&inflater, collectOutput, &text);
    TEST_ASSERT_FALSE(stream.finish());
}
