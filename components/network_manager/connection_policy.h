#pragma once

#include <stdint.h>
#include "log_record.h"
#include "message_types.h"
#include "problem_codes.h"

// Pure connection rules (host-testable). The problem codes are in
// problem_codes.h.
namespace policy {

// Wi-Fi retries: immediately, then 5 s, 10 s, 30 s, then every 60 s, forever.
// failures = consecutive failed attempts, counting the one that just failed.
uint32_t retryDelayMs(uint32_t failures);

// "These settings never connected" only becomes a settings problem (`!`)
// after this many attempts or this long, so one bad attempt never shows `!`.
static constexpr uint32_t kSettingsProblemAttempts = 3;
static constexpr uint32_t kSettingsProblemMs = 60 * 1000;

// After a failed SL fetch: try again after 5 s, then 10, 20, 40, then every
// 60 s until one works. failures = failed fetches in a row, counting the one
// that just failed. SL refuses some fetches (HTTP 429) even at a slow pace,
// so the first retry is quick; asking faster when it keeps failing only
// makes it worse.
uint32_t fetchRetryDelayMs(uint32_t failures);

// Classifies a Wi-Fi failure. ever_connected: these exact settings have
// connected before (an upgraded box without the flag counts as yes).
uint8_t wifiProblemCode(uint8_t reason, bool ever_connected, uint32_t failures, uint32_t down_ms);

// Classifies an SL fetch failure. dns_failed: the host name didn't resolve.
uint8_t fetchProblemCode(eventlog::FetchError error, int http_status, bool dns_failed);

// A run of SL failures is one record in the event log: a new record only for
// the first failure, or when the error, HTTP status, esp_err or "got a body
// or not" changes. FETCH_RECOVERED carries the total count.
// A single refused fetch is a FETCH_REFUSED record instead (isSingleRefusal).
// run_recorded: this run already has a FETCH_FAIL (last_recorded).
bool fetchFailIsNew(const eventlog::FetchFailPayload& last_recorded,
                    const eventlog::FetchFailPayload& now, bool run_recorded);
static constexpr uint16_t kHttpTooManyRequests = 429;
// The first failure after a good fetch, and SL refused it (HTTP 429).
bool isSingleRefusal(const eventlog::FetchFailPayload& now);

// SL rejected the stop: HTTP 400/404 this many times in a row, and no fetch
// has worked with these settings since boot.
static constexpr uint32_t kStopRejectedCount = 3;
bool isStopRejectedStatus(int http_status);

// The Wi-Fi test on the setup page: what a failed attempt's reason means.
enum class WifiTestOutcome : uint8_t {
    WRONG_PASSWORD,
    NOT_FOUND,
    NO_ANSWER,
};
WifiTestOutcome wifiTestOutcome(uint8_t reason);

ProblemArea areaForCode(uint8_t code);

// Identifies saved Wi-Fi settings without storing them. Never 0 (0 means
// "saved but never connected").
uint32_t settingsHash(const char* ssid, const char* password);

}  // namespace policy
