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

// After a failed SL fetch: try again after 5 s, then 10 s, then every 15 s;
// once it has gone on for 5 minutes, every 60 s until one works.
// failures = failed fetches in a row, counting the one that just failed.
// failing_ms = how long they have gone on, or since Wi-Fi last came up.
// The display shows a problem after a minute without a good reply, so the
// tries stay close together while a problem is new.
static constexpr uint32_t kFastRetryMs = 5 * 60 * 1000;
uint32_t fetchRetryDelayMs(uint32_t failures, uint32_t failing_ms);

// When to leave Wi-Fi and join it again because SL can't be reached although
// Wi-Fi looks fine: after 5 minutes, then every 10 minutes while it lasts.
// Any answer from SL, a refusal too, shows that the connection works.
class RejoinTimer {
public:
    static constexpr uint32_t kFirstMs = 5 * 60 * 1000;
    static constexpr uint32_t kAgainMs = 10 * 60 * 1000;

    void reached() { unreached_ = false; }
    void notReached(uint32_t now_ms);
    bool due(uint32_t now_ms) const;
    // The rejoin was done: the same outage goes on.
    void rejoined(uint32_t now_ms);
    uint32_t unreachedMs(uint32_t now_ms) const { return unreached_ ? now_ms - since_ : 0; }

private:
    bool unreached_ = false;
    uint32_t since_ = 0;
    uint32_t wait_from_ = 0;
    uint32_t wait_ms_ = kFirstMs;
};

// Classifies a Wi-Fi failure. ever_connected: these exact settings have
// connected before (an upgraded box without the flag counts as yes).
uint8_t wifiProblemCode(uint8_t reason, bool ever_connected, uint32_t failures, uint32_t down_ms);

// Classifies an SL fetch failure. dns_failed: the host name didn't resolve.
// timed_out: nothing came in time (only looked at for HEADERS, which can also
// fail in other ways).
uint8_t fetchProblemCode(eventlog::FetchError error, int http_status, bool dns_failed, bool timed_out);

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

// Identifies saved Wi-Fi settings without storing them. Never 0 (0 means
// "saved but never connected").
uint32_t settingsHash(const char* ssid, const char* password);

}  // namespace policy
