#pragma once

#include <stdint.h>
#include "log_record.h"
#include "message_types.h"

// Pure connection rules (host-testable). Codes follow ERROR_DISPLAY.md:
// 1x Wi-Fi, 2x internet, 3x SL, 4x settings, 5x device.
namespace policy {

static constexpr uint8_t kCodeRouterNotFound = 11;
static constexpr uint8_t kCodeSignalLost = 12;
static constexpr uint8_t kCodeWifiFailed = 13;
static constexpr uint8_t kCodeDnsFailed = 21;
static constexpr uint8_t kCodeCantConnect = 22;
static constexpr uint8_t kCodeTimeout = 23;
static constexpr uint8_t kCodeSlServerError = 31;
static constexpr uint8_t kCodeSlTooManyRequests = 32;
static constexpr uint8_t kCodeSlBadData = 33;
static constexpr uint8_t kCodeSlTooLarge = 34;
static constexpr uint8_t kCodePasswordRejected = 41;
static constexpr uint8_t kCodeNetworkNeverFound = 42;
static constexpr uint8_t kCodeStopNotFound = 43;
static constexpr uint8_t kCodeOutOfMemory = 51;
static constexpr uint8_t kCodeStorageFailure = 52;
static constexpr uint8_t kCodeRepeatedRestarts = 53;

// Wi-Fi retries: immediately, then 5 s, 10 s, 30 s, then every 60 s, forever.
// failures = consecutive failed attempts, counting the one that just failed.
uint32_t retryDelayMs(uint32_t failures);

// "These settings never connected" only becomes a settings problem (`!`)
// after this many attempts or this long, so one bad attempt never shows `!`.
static constexpr uint32_t kSettingsProblemAttempts = 3;
static constexpr uint32_t kSettingsProblemMs = 60 * 1000;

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
