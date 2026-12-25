#include "unity.h"
#include "departure_parser.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

// The parser against real SL replies (test/fixtures/sl). The expected values
// below were worked out from the same files by a separate script that follows
// the rules of the old cJSON parser: state EXPECTED, the transport filter,
// the first three per direction.

std::string readFixture(const char* name) {
    std::string path = std::string(FIXTURE_DIR) + "/sl/" + name;
    FILE* file = fopen(path.c_str(), "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(file, path.c_str());
    std::string content;
    char buffer[4096];
    size_t read = 0;
    while ((read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        content.append(buffer, read);
    }
    fclose(file);
    return content;
}

struct ExpectedDeparture {
    uint8_t direction;
    const char* destination;
    const char* display;
    uint16_t line;
    uint32_t expected_s;    // Unix seconds, UTC
    uint64_t journey;
    bool at_stop;
};

// Made from the fixture files by a separate script following the same rules:
// state EXPECTED or ATSTOP, the first three per direction, times as UTC.
static const ExpectedDeparture kExpected[] = {
    { 1, "H\xC3\xA4" "sselby strand", "Nu", 19, 1798153800u, 2026122416887ull, true },
    { 1, "Ropsten", "3 min", 13, 1798153986u, 2026122426308ull, false },
    { 1, "S\xC3\xB6" "dersjukhuset", "5 min", 3, 1798154100u, 2026122425061ull, false },
    { 2, "Norrtull", "4 min", 2, 1798154016u, 2026122424988ull, false },
    { 2, "Henriksdalsberget", "6 min", 55, 1798154138u, 2026122425876ull, false },
    { 2, "Karolinska sjukhuset", "8 min", 3, 1798154238u, 2026122425134ull, false },
    { 1, "\xC3\x84" "lvsj\xC3\xB6" "", "Nu", 41, 1798153740u, 2026122402981ull, true },
    { 1, "H\xC3\xA4" "sselby strand", "4 min", 19, 1798154023u, 2026122416887ull, false },
    { 1, "Ropsten", "7 min", 13, 1798154208u, 2026122426308ull, false },
    { 2, "Kungstr\xC3\xA4" "dg\xC3\xA5" "rden", "Nu", 10, 1798153800u, 2026122436374ull, true },
    { 2, "Farsta strand", "5 min", 18, 1798154112u, 2026122416897ull, false },
    { 2, "Fru\xC3\xA4" "ngen", "6 min", 14, 1798154166u, 2026122426200ull, false },
    { 1, "H\xC3\xA4" "sselby strand", "3 min", 19, 1798154023u, 2026122416887ull, false },
    { 1, "Ropsten", "6 min", 13, 1798154208u, 2026122426308ull, false },
    { 1, "Hjulsta", "12 min", 10, 1798154574u, 2026122436386ull, false },
    { 2, "Farsta strand", "4 min", 18, 1798154112u, 2026122416897ull, false },
    { 2, "Fru\xC3\xA4" "ngen", "5 min", 14, 1798154166u, 2026122426200ull, false },
    { 2, "Kungstr\xC3\xA4" "dg\xC3\xA5" "rden", "7 min", 11, 1798154262u, 2026122436377ull, false },
    { 1, "Sofia", "Nu", 2, 1798153780u, 2026122424913ull, true },
    { 1, "Hornsberg", "Nu", 61, 1798153860u, 2026122426106ull, false },
    { 1, "Henriksdalsberget", "3 min", 53, 1798154026u, 2026122425674ull, false },
    { 2, "Uppsala C", "Nu", 40, 1798153800u, 2026122402280ull, false },
    { 2, "Solna centrum", "Nu", 6, 1798153817u, 2026122425544ull, true },
    { 2, "Farsta strand", "Nu", 18, 1798153847u, 2026122416897ull, true },
    { 1, "Norsborg", "01:05", 191, 1798157159u, 2026122400001ull, false },
    { 1, "Farsta strand", "01:11", 193, 1798157460u, 2026122400001ull, false },
    { 1, "Fru\xC3\xA4" "ngen", "01:20", 192, 1798158059u, 2026122400001ull, false },
    { 2, "Centralen", "8 min", 69, 1798154264u, 2026122426437ull, false },
    { 2, "Stockholm C", "01:01", 195, 1798156911u, 2026122400002ull, false },
    { 2, "Stockholm C", "01:14", 194, 1798157691u, 2026122400002ull, false },
    { 1, "H\xC3\xA4" "sselby strand", "Nu", 19, 1798153800u, 2026122416887ull, true },
    { 1, "Ropsten", "3 min", 13, 1798153986u, 2026122426308ull, false },
    { 1, "V\xC3\xA4" "llingby", "10 min", 18, 1798154358u, 2026122416894ull, false },
    { 2, "Farsta strand", "9 min", 18, 1798154324u, 2026122416897ull, false },
    { 2, "Fru\xC3\xA4" "ngen", "10 min", 14, 1798154382u, 2026122426200ull, false },
    { 2, "Norsborg", "17 min", 13, 1798154796u, 2026122426400ull, false },
};

struct FixtureCase {
    const char* name;
    TransportMode filter;
    uint32_t reply_s;   // the reply's Date header (fixtures/sl/README.md)
    uint16_t listed;
    size_t first;       // index into kExpected
    uint8_t count_1;
    uint8_t count_2;
};

static const FixtureCase kCases[] = {
    { "slussen", TransportMode::UNKNOWN, 1798153771u, 144, 0, 3, 3 },
    { "tcentralen", TransportMode::UNKNOWN, 1798153786u, 101, 6, 3, 3 },
    { "tcentralen_metro", TransportMode::METRO, 1798153860u, 42, 12, 3, 3 },
    { "odenplan", TransportMode::UNKNOWN, 1798153816u, 105, 18, 3, 3 },
    { "empty", TransportMode::UNKNOWN, 1798153832u, 0, 24, 0, 0 },
    { "tcentralen", TransportMode::BUS, 1798153786u, 101, 24, 3, 3 },
    { "slussen", TransportMode::METRO, 1798153771u, 144, 30, 3, 3 },
};

static bool parseInChunks(sl::DepartureParser& parser, const std::string& json, size_t chunk) {
    for (size_t offset = 0; offset < json.size(); offset += chunk) {
        size_t piece = json.size() - offset < chunk ? json.size() - offset : chunk;
        if (!parser.feed(json.data() + offset, piece)) {
            return false;
        }
    }
    return true;
}

static void checkCase(const FixtureCase& fixture, const sl::DepartureParser& parser) {
    TEST_ASSERT_TRUE_MESSAGE(parser.complete(), fixture.name);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(fixture.listed, parser.listed(), fixture.name);
    const Departures& result = parser.result();
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(fixture.count_1, result.directions[0].count, fixture.name);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(fixture.count_2, result.directions[1].count, fixture.name);

    size_t index = fixture.first;
    for (uint8_t direction = 0; direction < 2; direction++) {
        for (uint8_t i = 0; i < result.directions[direction].count; i++) {
            const Departure& got = result.directions[direction].departures[i];
            const ExpectedDeparture& want = kExpected[index++];
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(want.direction, got.direction_code, fixture.name);
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want.destination, got.destination, fixture.name);
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want.display, got.display, fixture.name);
            TEST_ASSERT_EQUAL_UINT16_MESSAGE(want.line, got.id, fixture.name);
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.expected_s, got.expected_s, fixture.name);
            TEST_ASSERT_TRUE_MESSAGE(want.journey == got.journey_id, fixture.name);
            TEST_ASSERT_EQUAL_MESSAGE(want.at_stop, got.at_stop, fixture.name);
        }
    }
}

void test_departure_parser_reads_the_real_sl_replies(void) {
    for (const FixtureCase& fixture : kCases) {
        std::string json = readFixture((std::string(fixture.name) + ".json").c_str());
        // Whole, in network-sized pieces, and in awkward small ones.
        for (size_t chunk : { json.size(), size_t(1024), size_t(512), size_t(97), size_t(7) }) {
            sl::DepartureParser parser;
            parser.reset(fixture.filter);
            parser.setReplyTime(fixture.reply_s);
            TEST_ASSERT_TRUE_MESSAGE(parseInChunks(parser, json, chunk), fixture.name);
            checkCase(fixture, parser);
        }
    }
}

void test_departure_parser_gives_the_same_result_at_every_split(void) {
    // One byte at a time is every possible split point.
    for (const FixtureCase& fixture : kCases) {
        std::string json = readFixture((std::string(fixture.name) + ".json").c_str());
        sl::DepartureParser parser;
        parser.reset(fixture.filter);
        parser.setReplyTime(fixture.reply_s);
        TEST_ASSERT_TRUE_MESSAGE(parseInChunks(parser, json, 1), fixture.name);
        checkCase(fixture, parser);
    }
}

void test_departure_parser_empty_list_is_a_good_reply(void) {
    sl::DepartureParser parser;
    parser.reset(TransportMode::UNKNOWN);
    const char* json = "{\"departures\":[],\"stop_deviations\":[]}";
    TEST_ASSERT_TRUE(parser.feed(json, strlen(json)));
    TEST_ASSERT_TRUE(parser.complete());
    TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[0].count);
    TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[1].count);
}

// SL's "Quota has been exceeded" body and other replies without a list.
void test_departure_parser_reply_without_a_list_is_not_complete(void) {
    std::string refused = readFixture("refused_429.json");
    sl::DepartureParser parser;
    parser.reset(TransportMode::UNKNOWN);
    TEST_ASSERT_TRUE(parser.feed(refused.data(), refused.size()));
    TEST_ASSERT_FALSE(parser.complete());

    for (const char* json : { "{}", "[]", "{\"departures\":null}", "{\"departures\":{}}", "{\"other\":[{}]}", "" }) {
        parser.reset(TransportMode::UNKNOWN);
        parser.feed(json, strlen(json));
        TEST_ASSERT_FALSE_MESSAGE(parser.complete(), json);
    }
}

void test_departure_parser_cut_off_reply_is_not_complete(void) {
    std::string json = readFixture("tcentralen_metro.json");
    size_t list_end = json.find("\"stop_deviations\"");
    TEST_ASSERT_TRUE(list_end != std::string::npos);

    // Cut anywhere inside the list: never complete, never a crash.
    for (size_t cut = 0; cut + 2 < list_end; cut += 211) {
        sl::DepartureParser parser;
        parser.reset(TransportMode::UNKNOWN);
        parser.feed(json.data(), cut);
        TEST_ASSERT_FALSE(parser.complete());
    }

    // Once the list has ended the rest doesn't matter.
    sl::DepartureParser parser;
    parser.reset(TransportMode::UNKNOWN);
    TEST_ASSERT_TRUE(parser.feed(json.data(), list_end));
    TEST_ASSERT_TRUE(parser.complete());
    TEST_ASSERT_TRUE(parser.feed("garbage ]]]", 11));
    TEST_ASSERT_EQUAL_UINT8(3, parser.result().directions[0].count);
}

void test_departure_parser_broken_json_is_refused(void) {
    for (const char* json : {
             "{\"departures\":[{\"destination\":\"A\"]}",        // wrong bracket
             "{\"departures\":[{\"destination\" \"A\"}}",         // no colon, stray }
             "{\"departures\":[{\"x\":\"\\uZZZZ\"}]}",          // bad escape
             "{\"departures\":[[[[[[[[[[[[[[[[[[[[[[",              // too deep
         }) {
        sl::DepartureParser parser;
        parser.reset(TransportMode::UNKNOWN);
        TEST_ASSERT_FALSE_MESSAGE(parser.feed(json, strlen(json)) && parser.complete(), json);
        TEST_ASSERT_FALSE_MESSAGE(parser.complete(), json);
    }
}

static const char* kOneDeparture =
    "{\"destination\":\"%s\",\"direction_code\":%s,\"state\":\"%s\",\"display\":\"5 min\","
    "\"expected\":\"2026-12-24T23:39:39\",\"journey\":{\"id\":2026122416853,\"state\":\"NORMALPROGRESS\"},"
    "\"stop_area\":{\"id\":1051,\"name\":\"Other\"},"
    "\"line\":{\"id\":17,\"designation\":\"17\",\"transport_mode\":\"%s\"},"
    "\"deviations\":[{\"importance_level\":2,\"message\":\"Late\"}]}";

static std::string reply(const char* destination, const char* direction, const char* state, const char* mode) {
    char departure[600];
    snprintf(departure, sizeof(departure), kOneDeparture, destination, direction, state, mode);
    return std::string("{\"departures\":[") + departure + "],\"stop_deviations\":[]}";
}

void test_departure_parser_keeps_only_usable_departures(void) {
    sl::DepartureParser parser;

    // 2026-12-24 22:30:00 UTC; the departure's "expected" is 23:39:39 Swedish time.
    static constexpr uint32_t kReplyTime = 1798151400u;
    std::string good = reply("Skarpn\xC3\xA4" "ck", "2", "EXPECTED", "METRO");
    parser.reset(TransportMode::UNKNOWN);
    parser.setReplyTime(kReplyTime);
    TEST_ASSERT_TRUE(parser.feed(good.data(), good.size()));
    TEST_ASSERT_TRUE(parser.complete());
    TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[0].count);
    TEST_ASSERT_EQUAL_UINT8(1, parser.result().directions[1].count);
    const Departure& departure = parser.result().directions[1].departures[0];
    TEST_ASSERT_EQUAL_STRING("Skarpn\xC3\xA4" "ck", departure.destination);
    TEST_ASSERT_EQUAL_STRING("5 min", departure.display);
    TEST_ASSERT_EQUAL_UINT32(kReplyTime + 9 * 60 + 39, departure.expected_s);
    TEST_ASSERT_FALSE(departure.at_stop);
    TEST_ASSERT_EQUAL_UINT16(17, departure.id);        // the line's id, not the stop area's
    TEST_ASSERT_TRUE(departure.journey_id == 2026122416853ull);

    // A train standing at the stop counts too.
    std::string standing = reply("Ropsten", "1", "ATSTOP", "METRO");
    parser.reset(TransportMode::UNKNOWN);
    parser.setReplyTime(kReplyTime);
    TEST_ASSERT_TRUE(parser.feed(standing.data(), standing.size()));
    TEST_ASSERT_EQUAL_UINT8(1, parser.result().directions[0].count);
    TEST_ASSERT_TRUE(parser.result().directions[0].departures[0].at_stop);

    // Without a usable time there is nothing to count down to.
    std::string no_time = good;
    no_time.replace(no_time.find("2026-12-24T23:39:39"), 19, "soon");
    parser.reset(TransportMode::UNKNOWN);
    parser.setReplyTime(kReplyTime);
    TEST_ASSERT_TRUE(parser.feed(no_time.data(), no_time.size()));
    TEST_ASSERT_TRUE(parser.complete());
    TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[1].count);

    struct { const char* direction; const char* state; const char* mode; TransportMode filter; } skipped[] = {
        { "3", "EXPECTED", "METRO", TransportMode::UNKNOWN },      // no such direction
        { "0", "EXPECTED", "METRO", TransportMode::UNKNOWN },
        { "\"1\"", "EXPECTED", "METRO", TransportMode::UNKNOWN },  // not a number
        { "1", "CANCELLED", "METRO", TransportMode::UNKNOWN },
        { "1", "NOTEXPECTED", "METRO", TransportMode::UNKNOWN },
        { "1", "EXPECTED", "BUS", TransportMode::METRO },          // filtered out
    };
    for (const auto& item : skipped) {
        std::string json = reply("Somewhere", item.direction, item.state, item.mode);
        parser.reset(item.filter);
        TEST_ASSERT_TRUE(parser.feed(json.data(), json.size()));
        TEST_ASSERT_TRUE(parser.complete());
        TEST_ASSERT_EQUAL_UINT16(1, parser.listed());
        TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[0].count);
        TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[1].count);
    }
}

// A real reply at night: the first metro is cancelled and the next ones are
// more than four hours away.
void test_departure_parser_night_reply_skips_the_cancelled_metro(void) {
    std::string json = readFixture("odenplan_night.json");
    sl::DepartureParser parser;
    parser.reset(TransportMode::METRO);
    parser.setReplyTime(1798158928u);
    TEST_ASSERT_TRUE(parser.feed(json.data(), json.size()));
    TEST_ASSERT_TRUE(parser.complete());
    TEST_ASSERT_EQUAL_UINT16(105, parser.listed());

    const Departures& result = parser.result();
    TEST_ASSERT_EQUAL_UINT8(3, result.directions[0].count);
    TEST_ASSERT_EQUAL_UINT8(3, result.directions[1].count);
    TEST_ASSERT_EQUAL_STRING("06:12", result.directions[0].departures[0].display);
    TEST_ASSERT_EQUAL_UINT16(17, result.directions[0].departures[0].id);
    TEST_ASSERT_EQUAL_UINT32(1798175556u, result.directions[0].departures[0].expected_s);
    TEST_ASSERT_EQUAL_STRING("05:57", result.directions[1].departures[0].display);
    TEST_ASSERT_EQUAL_UINT16(18, result.directions[1].departures[0].id);
    TEST_ASSERT_EQUAL_UINT32(1798174620u, result.directions[1].departures[0].expected_s);
}

void test_departure_parser_long_destination_is_cut_cleanly(void) {
    // 48 letters and then an "ä": the cut must not leave half of it.
    std::string name(48, 'a');
    name += "\xC3\xA4" "bc";
    std::string json = reply(name.c_str(), "1", "EXPECTED", "BUS");
    sl::DepartureParser parser;
    parser.reset(TransportMode::UNKNOWN);
    TEST_ASSERT_TRUE(parser.feed(json.data(), json.size()));
    const Departure& departure = parser.result().directions[0].departures[0];
    TEST_ASSERT_EQUAL_size_t(48, strlen(departure.destination));
}
