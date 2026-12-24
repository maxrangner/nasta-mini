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
    const char* expected;
    uint64_t journey;
};

static const ExpectedDeparture kExpected[] = {
    { 1, "Ropsten", "3 min", 13, "2026-12-25T00:13:06", 2026122426308ull },
    { 1, "Södersjukhuset", "5 min", 3, "2026-12-25T00:15:00", 2026122425061ull },
    { 1, "Tanto", "6 min", 55, "2026-12-25T00:16:04", 2026122425836ull },
    { 2, "Norrtull", "4 min", 2, "2026-12-25T00:13:36", 2026122424988ull },
    { 2, "Henriksdalsberget", "6 min", 55, "2026-12-25T00:15:38", 2026122425876ull },
    { 2, "Karolinska sjukhuset", "8 min", 3, "2026-12-25T00:17:18", 2026122425134ull },
    { 1, "Hässelby strand", "4 min", 19, "2026-12-25T00:13:43", 2026122416887ull },
    { 1, "Ropsten", "7 min", 13, "2026-12-25T00:16:48", 2026122426308ull },
    { 1, "Skansen", "10 min", 7, "2026-12-25T00:20:00", 2026122401159ull },
    { 2, "Farsta strand", "5 min", 18, "2026-12-25T00:15:12", 2026122416897ull },
    { 2, "Fruängen", "6 min", 14, "2026-12-25T00:16:06", 2026122426200ull },
    { 2, "Kungsträdgården", "8 min", 11, "2026-12-25T00:17:42", 2026122436377ull },
    { 1, "Hässelby strand", "3 min", 19, "2026-12-25T00:13:43", 2026122416887ull },
    { 1, "Ropsten", "6 min", 13, "2026-12-25T00:16:48", 2026122426308ull },
    { 1, "Hjulsta", "12 min", 10, "2026-12-25T00:22:54", 2026122436386ull },
    { 2, "Farsta strand", "4 min", 18, "2026-12-25T00:15:12", 2026122416897ull },
    { 2, "Fruängen", "5 min", 14, "2026-12-25T00:16:06", 2026122426200ull },
    { 2, "Kungsträdgården", "7 min", 11, "2026-12-25T00:17:42", 2026122436377ull },
    { 1, "Hornsberg", "Nu", 61, "2026-12-25T00:11:00", 2026122426106ull },
    { 1, "Henriksdalsberget", "3 min", 53, "2026-12-25T00:13:46", 2026122425674ull },
    { 1, "Gullmarsplan", "7 min", 4, "2026-12-25T00:17:52", 2026122425222ull },
    { 2, "Uppsala C", "Nu", 40, "2026-12-25T00:10:00", 2026122402280ull },
    { 2, "Radiohuset", "3 min", 4, "2026-12-25T00:13:13", 2026122425311ull },
    { 2, "Frösundavik", "5 min", 67, "2026-12-25T00:16:00", 2026122426357ull },
    { 1, "Norsborg", "01:05", 191, "2026-12-25T01:05:59", 2026122400001ull },
    { 1, "Farsta strand", "01:11", 193, "2026-12-25T01:11:00", 2026122400001ull },
    { 1, "Fruängen", "01:20", 192, "2026-12-25T01:20:59", 2026122400001ull },
    { 2, "Centralen", "8 min", 69, "2026-12-25T00:17:44", 2026122426437ull },
    { 2, "Stockholm C", "01:01", 195, "2026-12-25T01:01:51", 2026122400002ull },
    { 2, "Stockholm C", "01:14", 194, "2026-12-25T01:14:51", 2026122400002ull },
    { 1, "Ropsten", "3 min", 13, "2026-12-25T00:13:06", 2026122426308ull },
    { 1, "Vällingby", "10 min", 18, "2026-12-25T00:19:18", 2026122416894ull },
    { 1, "Mörby Centrum", "10 min", 14, "2026-12-25T00:19:20", 2026122426088ull },
    { 2, "Farsta strand", "9 min", 18, "2026-12-25T00:18:44", 2026122416897ull },
    { 2, "Fruängen", "10 min", 14, "2026-12-25T00:19:42", 2026122426200ull },
    { 2, "Norsborg", "17 min", 13, "2026-12-25T00:26:36", 2026122426400ull },
};

struct FixtureCase {
    const char* name;
    TransportMode filter;
    uint16_t listed;
    size_t first;       // index into kExpected
    uint8_t count_1;
    uint8_t count_2;
};

static const FixtureCase kCases[] = {
    { "slussen", TransportMode::UNKNOWN, 144, 0, 3, 3 },
    { "tcentralen", TransportMode::UNKNOWN, 101, 6, 3, 3 },
    { "tcentralen_metro", TransportMode::METRO, 42, 12, 3, 3 },
    { "odenplan", TransportMode::UNKNOWN, 105, 18, 3, 3 },
    { "empty", TransportMode::UNKNOWN, 0, 24, 0, 0 },
    { "tcentralen", TransportMode::BUS, 101, 24, 3, 3 },
    { "slussen", TransportMode::METRO, 144, 30, 3, 3 },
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
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want.expected, got.expected, fixture.name);
            TEST_ASSERT_TRUE_MESSAGE(want.journey == got.journey_id, fixture.name);
            TEST_ASSERT_FALSE_MESSAGE(got.at_stop, fixture.name);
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

    std::string good = reply("Skarpn\xC3\xA4" "ck", "2", "EXPECTED", "METRO");
    parser.reset(TransportMode::UNKNOWN);
    TEST_ASSERT_TRUE(parser.feed(good.data(), good.size()));
    TEST_ASSERT_TRUE(parser.complete());
    TEST_ASSERT_EQUAL_UINT8(0, parser.result().directions[0].count);
    TEST_ASSERT_EQUAL_UINT8(1, parser.result().directions[1].count);
    const Departure& departure = parser.result().directions[1].departures[0];
    TEST_ASSERT_EQUAL_STRING("Skarpn\xC3\xA4" "ck", departure.destination);
    TEST_ASSERT_EQUAL_STRING("5 min", departure.display);
    TEST_ASSERT_EQUAL_STRING("2026-12-24T23:39:39", departure.expected);
    TEST_ASSERT_EQUAL_UINT16(17, departure.id);        // the line's id, not the stop area's
    TEST_ASSERT_TRUE(departure.journey_id == 2026122416853ull);

    struct { const char* direction; const char* state; const char* mode; TransportMode filter; } skipped[] = {
        { "3", "EXPECTED", "METRO", TransportMode::UNKNOWN },      // no such direction
        { "0", "EXPECTED", "METRO", TransportMode::UNKNOWN },
        { "\"1\"", "EXPECTED", "METRO", TransportMode::UNKNOWN },  // not a number
        { "1", "CANCELLED", "METRO", TransportMode::UNKNOWN },
        { "1", "ATSTOP", "METRO", TransportMode::UNKNOWN },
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
