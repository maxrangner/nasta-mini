#include "unity.h"
#include "stop_list.h"

#include <string.h>
#include <string>
#include <vector>

using namespace stops;

// An excerpt of SL's real /v1/sites?expand=false reply (2026-12-23).
static const char* kRealPayload = R"json([
  {
    "id": 102,
    "gid": 9091001000000102,
    "name": "Styrsvik",
    "note": "Runmarö",
    "lat": 59.2802666088178,
    "lon": 18.7313783519481,
    "valid": {
      "from": "2012-06-23T00:00:00"
    }
  },
  {
    "id": 103,
    "gid": 9091001000000103,
    "name": "Nämdöböte",
    "note": "Nämdö",
    "lat": 59.2088268465829,
    "lon": 18.7399218125326,
    "valid": {
      "from": "2012-06-23T00:00:00"
    }
  },
  {
    "id": 104,
    "gid": 9091001000000104,
    "name": "Aspö",
    "note": "vid Nämdö",
    "lat": 59.2157454470392,
    "lon": 18.753322503205,
    "valid": {
      "from": "2021-02-24T00:00:00"
    }
  },
  {
    "id": 9001,
    "gid": 9091001000009001,
    "name": "T-Centralen",
    "alias": [
      "Tcentralen"
    ],
    "abbreviation": "TCE",
    "lat": 59.3313754153065,
    "lon": 18.0604334292973,
    "valid": {
      "from": "2018-11-23T00:00:00"
    }
  },
  {
    "id": 9192,
    "gid": 9091001000009192,
    "name": "Slussen",
    "abbreviation": "SLU",
    "lat": 59.3203176773338,
    "lon": 18.0724531524889,
    "valid": {
      "from": "2026-11-24T00:00:00"
    }
  }
])json";

static bool collect(const Stop& stop, void* context) {
    static_cast<std::vector<Stop>*>(context)->push_back(stop);
    return true;
}

static std::vector<Stop> parseInChunks(const char* json, size_t chunk) {
    std::vector<Stop> result;
    StopListParser parser;
    size_t length = strlen(json);
    for (size_t offset = 0; offset < length; offset += chunk) {
        size_t piece = length - offset < chunk ? length - offset : chunk;
        TEST_ASSERT_TRUE(parser.feed(json + offset, piece, collect, &result));
    }
    return result;
}

void test_stop_list_parses_the_real_payload_in_any_chunk_size(void) {
    for (size_t chunk = 1; chunk < 200; chunk++) {
        std::vector<Stop> list = parseInChunks(kRealPayload, chunk);
        TEST_ASSERT_EQUAL_size_t(5, list.size());
        TEST_ASSERT_EQUAL_UINT32(102, list[0].id);
        TEST_ASSERT_EQUAL_STRING("Styrsvik", list[0].name);
        TEST_ASSERT_EQUAL_STRING("Runmarö", list[0].note);
        TEST_ASSERT_EQUAL_STRING("Nämdöböte", list[1].name);
        TEST_ASSERT_EQUAL_STRING("T-Centralen", list[3].name);
        TEST_ASSERT_EQUAL_STRING("", list[3].note);     // alias array ignored
        TEST_ASSERT_EQUAL_UINT32(9192, list[4].id);
        TEST_ASSERT_EQUAL_STRING("Slussen", list[4].name);
    }
}

void test_stop_list_parser_handles_escapes_and_long_names(void) {
    std::vector<Stop> list = parseInChunks(
        "[{\"id\":7,\"name\":\"\\u00d6stra \\\"station\\\"\"},"
        "{\"id\":8,\"name\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"},"
        "{\"id\":-1,\"name\":\"negative\"},{\"name\":\"no id\"},{\"id\":9}]", 7);
    TEST_ASSERT_EQUAL_size_t(2, list.size());
    TEST_ASSERT_EQUAL_STRING("Östra \"station\"", list[0].name);
    TEST_ASSERT_EQUAL_size_t(kMaxText, strlen(list[1].name));

    // A cut in the middle of "ö" never leaves half a letter.
    std::string name(kMaxText - 1, 'a');
    name += "ö";
    std::string json = "[{\"id\":5,\"name\":\"" + name + "\"}]";
    list = parseInChunks(json.c_str(), 3);
    TEST_ASSERT_EQUAL_size_t(kMaxText - 1, strlen(list[0].name));
}

void test_stop_list_parser_rejects_broken_json(void) {
    std::vector<Stop> list;
    StopListParser parser;
    TEST_ASSERT_FALSE(parser.feed("]]", 2, collect, &list));
    parser.reset();
    std::string deep(40, '[');
    TEST_ASSERT_FALSE(parser.feed(deep.c_str(), deep.size(), collect, &list));
    parser.reset();
    TEST_ASSERT_FALSE(parser.feed("[{\"id\":1,\"name\":\"\\uZZZZ\"}]", 25, collect, &list));
}

void test_stop_list_records_round_trip(void) {
    Stop stop;
    stop.id = 0x01020304;
    strcpy(stop.name, "Slussen");
    strcpy(stop.note, "ersättningstrafik");
    uint8_t buffer[kMaxRecordSize];
    size_t size = encodeRecord(stop, buffer, sizeof(buffer));
    TEST_ASSERT_EQUAL_size_t(6 + 7 + strlen(stop.note), size);

    Stop back;
    TEST_ASSERT_EQUAL_size_t(size, decodeRecord(buffer, size, &back));
    TEST_ASSERT_EQUAL_UINT32(stop.id, back.id);
    TEST_ASSERT_EQUAL_STRING("Slussen", back.name);
    TEST_ASSERT_EQUAL_STRING("ersättningstrafik", back.note);

    TEST_ASSERT_EQUAL_size_t(0, decodeRecord(buffer, size - 1, &back));   // cut
    TEST_ASSERT_EQUAL_size_t(0, encodeRecord(stop, buffer, 10));          // no room
}

void test_stop_list_header_and_crc(void) {
    // CRC-32 check value.
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926, crc32(0, reinterpret_cast<const uint8_t*>("123456789"), 9));

    ListHeader header = makeHeader(6507, 123751, 0xDEADBEEF);
    TEST_ASSERT_TRUE(headerIsValid(header, 0x40000));
    TEST_ASSERT_FALSE(headerIsValid(header, 0x10000));      // data wouldn't fit
    header.count = 1;
    TEST_ASSERT_FALSE(headerIsValid(header, 0x40000));      // CRC no longer matches
    ListHeader erased;
    memset(&erased, 0xFF, sizeof(erased));
    TEST_ASSERT_FALSE(headerIsValid(erased, 0x40000));
}

void test_stop_list_match_rank(void) {
    TEST_ASSERT_EQUAL_INT(4, matchRank("Slussen", "slussen"));
    TEST_ASSERT_EQUAL_INT(3, matchRank("Slussen", "SLU"));
    TEST_ASSERT_EQUAL_INT(2, matchRank("Stockholm Odenplan", "oden"));
    TEST_ASSERT_EQUAL_INT(2, matchRank("T-Centralen", "central"));
    TEST_ASSERT_EQUAL_INT(1, matchRank("Nämdöböte", "böte"));
    TEST_ASSERT_EQUAL_INT(3, matchRank("Östra station", "öst"));
    TEST_ASSERT_EQUAL_INT(3, matchRank("Östra station", "ÖSTRA"));
    TEST_ASSERT_EQUAL_INT(0, matchRank("Slussen", "gamla"));
    TEST_ASSERT_EQUAL_INT(0, matchRank("Slussen", ""));
}

void test_stop_list_search_orders_best_first(void) {
    std::vector<uint8_t> data;
    const char* names[] = { "Gamla stan", "Slussen", "Slussplan", "Södra Slussen", "Eslussen" };
    for (uint32_t i = 0; i < 5; i++) {
        Stop stop;
        stop.id = 100 + i;
        strcpy(stop.name, names[i]);
        uint8_t buffer[kMaxRecordSize];
        size_t size = encodeRecord(stop, buffer, sizeof(buffer));
        data.insert(data.end(), buffer, buffer + size);
    }

    SearchResult results[3];
    size_t count = search(data.data(), data.size(), "slussen", results, 3);
    TEST_ASSERT_EQUAL_size_t(3, count);
    TEST_ASSERT_EQUAL_STRING("Slussen", results[0].stop.name);         // exact
    TEST_ASSERT_EQUAL_STRING("Södra Slussen", results[1].stop.name);   // word
    TEST_ASSERT_EQUAL_STRING("Eslussen", results[2].stop.name);        // inside

    count = search(data.data(), data.size(), "sluss", results, 3);
    TEST_ASSERT_EQUAL_size_t(3, count);
    TEST_ASSERT_EQUAL_STRING("Slussen", results[0].stop.name);
    TEST_ASSERT_EQUAL_STRING("Slussplan", results[1].stop.name);
    TEST_ASSERT_EQUAL_STRING("Södra Slussen", results[2].stop.name);
}
