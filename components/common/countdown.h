#pragma once

#include <stddef.h>
#include <stdint.h>
#include "message_types.h"

// The departure number is counted on the device, from the exact time in SL's
// reply and SL's clock, so it stays right between replies and when a fetch
// fails. All times here are Unix seconds on SL's clock. Pure code,
// host-tested.
namespace countdown {

// A train past its time is "Nu" this long after its time or the last reply
// (whichever is later). With no new reply by then it counts as gone.
static constexpr uint32_t kGoneAfterS = 30;
// A time that moves later by up to this much doesn't move the number up.
static constexpr uint32_t kHoldLaterS = 20;
// From 30 minutes away the clock time is shown instead of minutes.
static constexpr int32_t kClockFromS = 30 * 60;
// SL sometimes sends an empty list between two full ones. This many empty
// replies, with no full one between them, are believed: just after start at
// once, with a known train still to come when the last good reply is this old
// (the train was cancelled, or taken off SL's list early).
static constexpr uint8_t kEmptyRepliesBelieved = 3;
static constexpr uint32_t kEmptyBelievedAfterS = 60;
// Just after start an empty reply is asked again after this long.
static constexpr uint32_t kEmptyRetryMs = 5 * 1000;

// --- what to show -----------------------------------------------------------

int32_t secondsLeft(const Departure& departure, uint32_t now_s);

// "Nu" under one minute, "5 min" (rounded down, as SL does), or the clock
// time "00:12" from 30 minutes.
void formatText(const Departure& departure, uint32_t now_s, char* out, size_t out_len);

// reply_s: when the list holding this departure arrived.
bool hasLeft(const Departure& departure, uint32_t reply_s, uint32_t now_s);

// The departure to show: the first that hasn't left. While replies keep
// coming a listed train stays ("Nu" until SL removes it). When every stored
// one has left, the last stays until a new reply. Null for an empty list.
const Departure* current(const DirectionDepartures& direction, uint32_t reply_s, uint32_t now_s);

// --- a new reply ------------------------------------------------------------

// The same vehicle run in two replies. (SL's journey ids alone aren't unique:
// night buses share them across lines.)
bool sameRun(const Departure& a, const Departure& b);

// Times shift a few seconds back and forth between replies. A train whose
// time moved later by no more than kHoldLaterS keeps the time already shown,
// so the number doesn't step up and down. Earlier, or later by more, follows SL.
void holdSmallDelays(const Departures& shown, Departures* latest);

bool isEmpty(const Departures& departures);

// An empty list. Z z means the last train has left, it is never an error:
//  - FAILED: a known train hasn't left yet, so the reply is probably wrong
//    and counts as a failed fetch, until enough of them have come (above);
//  - ASK_AGAIN: nothing is known yet (just started), ask again soon;
//  - ACCEPT: there really are no departures.
enum class EmptyReply : uint8_t { ACCEPT, FAILED, ASK_AGAIN };

// known, known_reply_s: the last accepted list and when it arrived.
// has_fetched: a list has been accepted since the mode started.
// empties_before: empty replies since that list (or since the start).
EmptyReply judgeEmptyReply(const Departures& known, uint32_t known_reply_s, bool has_fetched,
                           uint8_t empties_before, uint32_t now_s);

// --- checking against SL's own text (for the log) ----------------------------

// The device's number minus SL's, in minutes, at the moment the reply was
// made. For a clock-style text: the difference between the two clock times.
// False when SL's text is neither.
bool differenceFromSl(const Departure& departure, uint32_t now_s, int* minutes);

}  // namespace countdown
