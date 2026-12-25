#include "countdown.h"

#include <stdio.h>
#include <string.h>
#include "sl_time.h"

namespace countdown {

int32_t secondsLeft(const Departure& departure, uint32_t now_s) {
    int64_t left = static_cast<int64_t>(departure.expected_s) - static_cast<int64_t>(now_s);
    if (left > INT32_MAX) return INT32_MAX;
    if (left < INT32_MIN) return INT32_MIN;
    return static_cast<int32_t>(left);
}

void formatText(const Departure& departure, uint32_t now_s, char* out, size_t out_len) {
    int32_t left = secondsLeft(departure, now_s);
    if (left < 60) {
        snprintf(out, out_len, "Nu");
    } else if (left < kClockFromS) {
        snprintf(out, out_len, "%d min", static_cast<int>(left / 60));
    } else {
        uint8_t hour = 0;
        uint8_t minute = 0;
        sl::swedishClock(departure.expected_s, &hour, &minute);
        snprintf(out, out_len, "%02u:%02u", hour, minute);
    }
}

bool hasLeft(const Departure& departure, uint32_t reply_s, uint32_t now_s) {
    uint32_t last_seen = departure.expected_s > reply_s ? departure.expected_s : reply_s;
    return static_cast<int64_t>(now_s) - static_cast<int64_t>(last_seen) >= static_cast<int64_t>(kGoneAfterS);
}

const Departure* current(const DirectionDepartures& direction, uint32_t reply_s, uint32_t now_s) {
    if (direction.count == 0) {
        return nullptr;
    }
    for (uint8_t i = 0; i < direction.count; i++) {
        if (!hasLeft(direction.departures[i], reply_s, now_s)) {
            return &direction.departures[i];
        }
    }
    return &direction.departures[direction.count - 1];
}

bool sameRun(const Departure& a, const Departure& b) {
    return a.id == b.id && a.journey_id == b.journey_id && a.direction_code == b.direction_code;
}

void holdSmallDelays(const Departures& shown, Departures* latest) {
    for (uint8_t d = 0; d < kMaxDepartureDirections; d++) {
        DirectionDepartures& fresh = latest->directions[d];
        const DirectionDepartures& old = shown.directions[d];
        for (uint8_t i = 0; i < fresh.count; i++) {
            Departure& departure = fresh.departures[i];
            for (uint8_t j = 0; j < old.count; j++) {
                const Departure& before = old.departures[j];
                if (sameRun(departure, before) && departure.expected_s > before.expected_s &&
                    departure.expected_s - before.expected_s <= kHoldLaterS) {
                    departure.expected_s = before.expected_s;
                    break;
                }
            }
        }
    }
}

bool isEmpty(const Departures& departures) {
    for (uint8_t d = 0; d < kMaxDepartureDirections; d++) {
        if (departures.directions[d].count > 0) {
            return false;
        }
    }
    return true;
}

EmptyReply judgeEmptyReply(const Departures& known, uint32_t known_reply_s, bool has_fetched,
                           uint8_t empties_before, uint32_t now_s) {
    bool enough = empties_before + 1 >= kEmptyRepliesBelieved;
    if (has_fetched) {
        int64_t age_s = static_cast<int64_t>(now_s) - static_cast<int64_t>(known_reply_s);
        if (enough && age_s >= static_cast<int64_t>(kEmptyBelievedAfterS)) {
            return EmptyReply::ACCEPT;
        }
        for (uint8_t d = 0; d < kMaxDepartureDirections; d++) {
            for (uint8_t i = 0; i < known.directions[d].count; i++) {
                if (!hasLeft(known.directions[d].departures[i], known_reply_s, now_s)) {
                    return EmptyReply::FAILED;
                }
            }
        }
        return EmptyReply::ACCEPT;
    }
    return enough ? EmptyReply::ACCEPT : EmptyReply::ASK_AGAIN;
}

static bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

bool differenceFromSl(const Departure& departure, uint32_t now_s, int* minutes) {
    const char* text = departure.display;
    int32_t left = secondsLeft(departure, now_s);
    int device = left < 0 ? 0 : left / 60;

    if (strcmp(text, "Nu") == 0) {
        *minutes = device;
        return true;
    }

    // "HH:MM": compare the clocks, whatever the device would show.
    if (isDigit(text[0]) && isDigit(text[1]) && text[2] == ':' && isDigit(text[3]) && isDigit(text[4]) &&
        text[5] == '\0') {
        uint8_t hour = 0;
        uint8_t minute = 0;
        sl::swedishClock(departure.expected_s, &hour, &minute);
        int sl_minute_of_day = ((text[0] - '0') * 10 + (text[1] - '0')) * 60 + (text[3] - '0') * 10 + (text[4] - '0');
        int apart = hour * 60 + minute - sl_minute_of_day;
        if (apart > 720) apart -= 1440;
        if (apart < -720) apart += 1440;
        *minutes = apart;
        return true;
    }

    // "5 min"
    if (!isDigit(text[0])) {
        return false;
    }
    int sl_minutes = 0;
    while (isDigit(*text) && sl_minutes < 10000) {
        sl_minutes = sl_minutes * 10 + (*text - '0');
        text++;
    }
    if (strcmp(text, " min") != 0) {
        return false;
    }
    *minutes = device - sl_minutes;
    return true;
}

}  // namespace countdown
