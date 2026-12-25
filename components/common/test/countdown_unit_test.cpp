#include "unity.h"

#include <string.h>
#include <initializer_list>
#include <string>

#include "countdown.h"
#include "departure_parser.h"

std::string readFixture(const char* name);

using namespace countdown;

// 2026-12-24 23:09:31 UTC (00:09:31 in Sweden).
static constexpr uint32_t kNow = 1798153771u;

static Departure train(uint16_t line, uint64_t journey, uint32_t expected_s, const char* sl_text = "") {
    Departure departure {};
    departure.direction_code = 1;
    departure.id = line;
    departure.journey_id = journey;
    departure.expected_s = expected_s;
    strncpy(departure.display, sl_text, sizeof(departure.display) - 1);
    return departure;
}

static Departures list(std::initializer_list<Departure> trains) {
    Departures departures {};
    for (const Departure& departure : trains) {
        DirectionDepartures& direction = departures.directions[0];
        direction.departures[direction.count++] = departure;
    }
    return departures;
}

static std::string text(const Departure& departure, uint32_t now_s) {
    char out[10];
    formatText(departure, now_s, out, sizeof(out));
    return out;
}

void test_countdown_minutes_are_rounded_down_and_under_one_is_nu(void) {
    Departure departure = train(19, 1, kNow + 300);
    TEST_ASSERT_EQUAL_STRING("5 min", text(departure, kNow).c_str());
    TEST_ASSERT_EQUAL_STRING("4 min", text(departure, kNow + 1).c_str());
    TEST_ASSERT_EQUAL_STRING("2 min", text(departure, kNow + 180).c_str());
    TEST_ASSERT_EQUAL_STRING("1 min", text(departure, kNow + 181).c_str());
    TEST_ASSERT_EQUAL_STRING("1 min", text(departure, kNow + 240).c_str());
    TEST_ASSERT_EQUAL_STRING("Nu", text(departure, kNow + 241).c_str());
    TEST_ASSERT_EQUAL_STRING("Nu", text(departure, kNow + 300).c_str());
    // Past its time and still listed: "Nu".
    TEST_ASSERT_EQUAL_STRING("Nu", text(departure, kNow + 900).c_str());
}

void test_countdown_shows_the_clock_from_30_minutes(void) {
    Departure departure = train(19, 1, kNow + 30 * 60 - 1);
    TEST_ASSERT_EQUAL_STRING("29 min", text(departure, kNow).c_str());
    departure.expected_s = kNow + 30 * 60;      // 00:39:31 in Sweden
    TEST_ASSERT_EQUAL_STRING("00:39", text(departure, kNow).c_str());
    departure.expected_s = kNow + 8 * 3600;
    TEST_ASSERT_EQUAL_STRING("08:09", text(departure, kNow).c_str());
    // Summer time: 2027-07-01 22:30 UTC is 00:30 in Sweden.
    departure.expected_s = 1814481000u;
    TEST_ASSERT_EQUAL_STRING("00:30", text(departure, 1814481000u - 3600).c_str());
}

void test_countdown_a_time_that_moves_follows_sl_but_small_delays_are_held(void) {
    Departures shown = list({ train(19, 1, kNow + 185) });

    // A few seconds later: the number must not step up (3 min stays 3 min).
    Departures latest = list({ train(19, 1, kNow + 193) });
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 185, latest.directions[0].departures[0].expected_s);

    latest = list({ train(19, 1, kNow + 205) });      // exactly 20 s: still held
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 185, latest.directions[0].departures[0].expected_s);

    latest = list({ train(19, 1, kNow + 206) });      // more than 20 s: held up, follow SL
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 206, latest.directions[0].departures[0].expected_s);

    latest = list({ train(19, 1, kNow + 180) });      // earlier: follow SL at once
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 180, latest.directions[0].departures[0].expected_s);

    // Small delays add up: once they pass 20 s in all, the time follows.
    shown = list({ train(19, 1, kNow + 185) });
    for (uint32_t later : { 8u, 16u }) {
        latest = list({ train(19, 1, kNow + 185 + later) });
        holdSmallDelays(shown, &latest);
        TEST_ASSERT_EQUAL_UINT32(kNow + 185, latest.directions[0].departures[0].expected_s);
        shown = latest;
    }
    latest = list({ train(19, 1, kNow + 185 + 24) });
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 209, latest.directions[0].departures[0].expected_s);
}

void test_countdown_holds_only_the_same_run(void) {
    Departures shown = list({ train(19, 7, kNow + 185), train(191, 1, kNow + 400) });

    // Another run of the same line, and the same journey number on another
    // line (SL's night buses share them): neither is the train shown.
    Departures latest = list({ train(19, 8, kNow + 190), train(193, 1, kNow + 405) });
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 190, latest.directions[0].departures[0].expected_s);
    TEST_ASSERT_EQUAL_UINT32(kNow + 405, latest.directions[0].departures[1].expected_s);

    // The same run found at another place in the list is still held.
    latest = list({ train(19, 6, kNow + 100), train(19, 7, kNow + 190) });
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT32(kNow + 100, latest.directions[0].departures[0].expected_s);
    TEST_ASSERT_EQUAL_UINT32(kNow + 185, latest.directions[0].departures[1].expected_s);

    // A cancelled train is simply not in the new list: nothing brings it back.
    latest = list({ train(13, 9, kNow + 500) });
    holdSmallDelays(shown, &latest);
    TEST_ASSERT_EQUAL_UINT8(1, latest.directions[0].count);
    TEST_ASSERT_EQUAL_UINT16(13, latest.directions[0].departures[0].id);
}

void test_countdown_nu_stays_while_sl_lists_the_train(void) {
    Departures departures = list({ train(19, 1, kNow + 30), train(13, 2, kNow + 400) });
    const DirectionDepartures& direction = departures.directions[0];

    // Replies keep coming every 20 s and still list it: it stays, however late.
    for (uint32_t after = 0; after <= 600; after += 20) {
        uint32_t reply_s = kNow + after;
        const Departure* shown = current(direction, reply_s, reply_s + 19);
        TEST_ASSERT_EQUAL_UINT16(19, shown->id);
    }
    // One fetch refused (the next reply 25 s after the last): still there.
    TEST_ASSERT_EQUAL_UINT16(19, current(direction, kNow + 600, kNow + 625)->id);
}

void test_countdown_fetch_failing_nu_for_30_s_then_the_next_train(void) {
    Departures departures = list({ train(19, 1, kNow + 100), train(13, 2, kNow + 400) });
    const DirectionDepartures& direction = departures.directions[0];
    uint32_t reply_s = kNow;    // no reply after this one

    TEST_ASSERT_EQUAL_UINT16(19, current(direction, reply_s, kNow + 99)->id);
    TEST_ASSERT_EQUAL_STRING("Nu", text(*current(direction, reply_s, kNow + 100), kNow + 100).c_str());
    TEST_ASSERT_EQUAL_UINT16(19, current(direction, reply_s, kNow + 129)->id);
    // 30 s after its time: the next train, with its own countdown.
    const Departure* next = current(direction, reply_s, kNow + 130);
    TEST_ASSERT_EQUAL_UINT16(13, next->id);
    TEST_ASSERT_EQUAL_STRING("4 min", text(*next, kNow + 130).c_str());

    // A train already past its time when the last reply came: 30 s from the reply.
    departures = list({ train(19, 1, kNow - 50), train(13, 2, kNow + 400) });
    TEST_ASSERT_EQUAL_UINT16(19, current(departures.directions[0], kNow, kNow + 29)->id);
    TEST_ASSERT_EQUAL_UINT16(13, current(departures.directions[0], kNow, kNow + 30)->id);

    // Every stored train gone: the last one stays ("Nu") until a new reply.
    TEST_ASSERT_EQUAL_UINT16(13, current(departures.directions[0], kNow, kNow + 5000)->id);
    TEST_ASSERT_EQUAL_STRING("Nu", text(*current(departures.directions[0], kNow, kNow + 5000), kNow + 5000).c_str());

    Departures none {};
    TEST_ASSERT_NULL(current(none.directions[0], kNow, kNow));
}

void test_countdown_empty_reply_with_a_train_still_to_come_is_a_failed_fetch(void) {
    Departures known = list({ train(19, 1, kNow + 200) });
    Departures other_direction {};
    other_direction.directions[1] = known.directions[0];

    // The train hasn't left: the empty list is wrong.
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 0, kNow + 20));
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(other_direction, kNow, true, 0, kNow + 20));
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 1, kNow + 229));
    // The last known train has left: now it is Z z.
    TEST_ASSERT_EQUAL(EmptyReply::ACCEPT, judgeEmptyReply(known, kNow, true, 0, kNow + 230));

    // It was at "Nu" in the last reply; the next one, 20 s later, is empty.
    known = list({ train(19, 1, kNow - 10) });
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 0, kNow + 20));
    TEST_ASSERT_EQUAL(EmptyReply::ACCEPT, judgeEmptyReply(known, kNow, true, 0, kNow + 30));

    // Already Z z: empty stays right.
    Departures none {};
    TEST_ASSERT_EQUAL(EmptyReply::ACCEPT, judgeEmptyReply(none, kNow, true, 0, kNow + 20));
}

// The only train was cancelled: believed after a minute and three replies.
void test_countdown_empty_replies_are_believed_after_a_minute(void) {
    Departures known = list({ train(19, 1, kNow + 1500) });
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 2, kNow + 59));
    TEST_ASSERT_EQUAL(EmptyReply::ACCEPT, judgeEmptyReply(known, kNow, true, 2, kNow + 60));
    TEST_ASSERT_EQUAL(EmptyReply::ACCEPT, judgeEmptyReply(known, kNow, true, 0xFF, kNow + 300));
    // Too few of them, however long it took.
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 0, kNow + 300));
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 1, kNow + 300));
    // SL's clock a second behind the last reply's.
    TEST_ASSERT_EQUAL(EmptyReply::FAILED, judgeEmptyReply(known, kNow, true, 2, kNow - 1));
}

void test_countdown_empty_replies_just_after_start_need_three_in_a_row(void) {
    Departures none {};
    TEST_ASSERT_EQUAL(EmptyReply::ASK_AGAIN, judgeEmptyReply(none, 0, false, 0, kNow));
    TEST_ASSERT_EQUAL(EmptyReply::ASK_AGAIN, judgeEmptyReply(none, 0, false, 1, kNow + 5));
    TEST_ASSERT_EQUAL(EmptyReply::ACCEPT, judgeEmptyReply(none, 0, false, 2, kNow + 10));
    TEST_ASSERT_TRUE(isEmpty(none));
    TEST_ASSERT_FALSE(isEmpty(list({ train(19, 1, kNow) })));
}

void test_countdown_difference_from_sls_text(void) {
    int apart = 99;
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 185, "3 min"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(0, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 175, "3 min"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(-1, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 400, "3 min"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(3, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 30, "Nu"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(0, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow - 300, "Nu"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(0, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 200, "Nu"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(3, apart);

    // Clock times: 00:39:31 in Sweden.
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 1800, "00:39"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(0, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 1800, "00:42"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(-3, apart);
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 1800, "23:59"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(40, apart);
    // SL still says minutes where the device shows the clock.
    TEST_ASSERT_TRUE(differenceFromSl(train(19, 1, kNow + 1810, "29 min"), kNow, &apart));
    TEST_ASSERT_EQUAL_INT(1, apart);

    for (const char* other : { "", "-", "Inställd", "5", "5 minuter", "0:39", "00:3" }) {
        TEST_ASSERT_FALSE_MESSAGE(differenceFromSl(train(19, 1, kNow + 185, other), kNow, &apart), other);
    }
}

// SL's real replies: at the moment each was made, the device's number must be
// SL's own text or one minute less (SL works its text out a little earlier),
// and a clock time must be the same clock time.
void test_countdown_matches_sls_text_in_the_real_replies(void) {
    struct { const char* name; TransportMode filter; uint32_t reply_s; } cases[] = {
        { "slussen.json", TransportMode::UNKNOWN, 1798153771u },
        { "slussen.json", TransportMode::METRO, 1798153771u },
        { "slussen.json", TransportMode::BUS, 1798153771u },
        { "tcentralen.json", TransportMode::UNKNOWN, 1798153786u },
        { "tcentralen.json", TransportMode::BUS, 1798153786u },
        { "tcentralen.json", TransportMode::TRAIN, 1798153786u },
        { "tcentralen_metro.json", TransportMode::METRO, 1798153860u },
        { "odenplan.json", TransportMode::UNKNOWN, 1798153816u },
        { "odenplan.json", TransportMode::BUS, 1798153816u },
        { "odenplan_night.json", TransportMode::UNKNOWN, 1798158928u },
        { "odenplan_night.json", TransportMode::METRO, 1798158928u },
        { "odenplan_night.json", TransportMode::TRAIN, 1798158928u },
    };
    int compared = 0;
    for (const auto& item : cases) {
        std::string json = readFixture(item.name);
        sl::DepartureParser parser;
        parser.reset(item.filter);
        parser.setReplyTime(item.reply_s);
        TEST_ASSERT_TRUE(parser.feed(json.data(), json.size()));
        TEST_ASSERT_TRUE(parser.complete());

        for (uint8_t d = 0; d < kMaxDepartureDirections; d++) {
            const DirectionDepartures& direction = parser.result().directions[d];
            for (uint8_t i = 0; i < direction.count; i++) {
                const Departure& departure = direction.departures[i];
                int apart = 99;
                TEST_ASSERT_TRUE_MESSAGE(differenceFromSl(departure, item.reply_s, &apart), departure.display);
                TEST_ASSERT_TRUE_MESSAGE(apart == 0 || apart == -1, departure.destination);
                if (apart == 0) {
                    TEST_ASSERT_EQUAL_STRING_MESSAGE(departure.display, text(departure, item.reply_s).c_str(),
                                                     departure.destination);
                }
                compared++;
            }
        }
    }
    TEST_ASSERT_TRUE(compared >= 40);
}
