#include "connection_policy.h"

namespace policy {

uint32_t retryDelayMs(uint32_t failures) {
    switch (failures) {
        case 0:
        case 1:
            return 0;
        case 2:
            return 5 * 1000;
        case 3:
            return 10 * 1000;
        case 4:
            return 30 * 1000;
        default:
            return 60 * 1000;
    }
}

uint32_t fetchRetryDelayMs(uint32_t failures, uint32_t failing_ms) {
    if (failures == 0) {
        return 0;
    }
    if (failing_ms >= kFastRetryMs) {
        return 60 * 1000;
    }
    switch (failures) {
        case 1:
            return 5 * 1000;
        case 2:
            return 10 * 1000;
        default:
            return 15 * 1000;
    }
}

void RejoinTimer::notReached(uint32_t now_ms) {
    if (unreached_) {
        return;
    }
    unreached_ = true;
    since_ = now_ms;
    wait_from_ = now_ms;
    wait_ms_ = kFirstMs;
}

bool RejoinTimer::due(uint32_t now_ms) const {
    return unreached_ && now_ms - wait_from_ >= wait_ms_;
}

void RejoinTimer::rejoined(uint32_t now_ms) {
    wait_from_ = now_ms;
    wait_ms_ = kAgainMs;
}

// Wi-Fi disconnect reasons, from wifi_err_reason_t (esp_wifi_types_generic.h,
// IDF 5.5). Named here so the rules stay host-testable without the IDF.
static constexpr uint8_t kReasonAuthExpire = 2;
static constexpr uint8_t kReason4wayHandshakeTimeout = 15;
static constexpr uint8_t kReason8021xAuthFailed = 23;
static constexpr uint8_t kReasonMissingAcks = 34;
static constexpr uint8_t kReasonBeaconTimeout = 200;
static constexpr uint8_t kReasonNoApFound = 201;
static constexpr uint8_t kReasonAuthFail = 202;
static constexpr uint8_t kReasonHandshakeTimeout = 204;
static constexpr uint8_t kReasonNoApWithCompatibleSecurity = 210;
static constexpr uint8_t kReasonNoApInAuthmodeThreshold = 211;
static constexpr uint8_t kReasonNoApInRssiThreshold = 212;

static bool mayMeanWrongPassword(uint8_t reason) {
    switch (reason) {
        case kReasonAuthExpire:
        case kReason4wayHandshakeTimeout:
        case kReason8021xAuthFailed:
        case kReasonAuthFail:
        case kReasonHandshakeTimeout:
            return true;
        default:
            return false;
    }
}

static bool isNotFound(uint8_t reason) {
    switch (reason) {
        case kReasonNoApFound:
        case kReasonNoApWithCompatibleSecurity:
        case kReasonNoApInAuthmodeThreshold:
        case kReasonNoApInRssiThreshold:
            return true;
        default:
            return false;
    }
}

static bool isSignalLoss(uint8_t reason) {
    return reason == kReasonBeaconTimeout || reason == kReasonMissingAcks;
}

uint8_t wifiProblemCode(uint8_t reason, bool ever_connected, uint32_t failures, uint32_t down_ms) {
    bool settled = failures >= kSettingsProblemAttempts || down_ms >= kSettingsProblemMs;

    if (!ever_connected && settled) {
        if (mayMeanWrongPassword(reason)) {
            return kCodePasswordRejected;
        }
        if (isNotFound(reason)) {
            return kCodeNetworkNeverFound;
        }
    }

    if (isNotFound(reason)) {
        return kCodeRouterNotFound;
    }
    if (isSignalLoss(reason)) {
        return kCodeSignalLost;
    }
    return kCodeWifiFailed;
}

uint8_t fetchProblemCode(eventlog::FetchError error, int http_status, bool dns_failed, bool timed_out) {
    using eventlog::FetchError;

    switch (error) {
        case FetchError::NO_BUFFER:
            return kCodeOutOfMemory;
        case FetchError::CLIENT_INIT:
        case FetchError::CONNECT:
            return dns_failed ? kCodeDnsFailed : kCodeCantConnect;
        case FetchError::TIMEOUT:
        case FetchError::READ:
            return kCodeTimeout;
        case FetchError::HTTP_STATUS:
            return http_status == kHttpTooManyRequests ? kCodeSlTooManyRequests : kCodeSlServerError;
        case FetchError::TOO_LARGE:
            return kCodeSlTooLarge;
        case FetchError::HEADERS:
            return timed_out ? kCodeTimeout : kCodeSlBadData;
        case FetchError::INCOMPLETE:
        case FetchError::EMPTY:
        case FetchError::BAD_JSON:
        case FetchError::BAD_GZIP:
        case FetchError::EMPTY_LIST:
            return kCodeSlBadData;
        case FetchError::NONE:
            break;
    }
    return kCodeSlServerError;
}

WifiTestOutcome wifiTestOutcome(uint8_t reason) {
    if (mayMeanWrongPassword(reason)) {
        return WifiTestOutcome::WRONG_PASSWORD;
    }
    if (isNotFound(reason)) {
        return WifiTestOutcome::NOT_FOUND;
    }
    return WifiTestOutcome::NO_ANSWER;
}

bool isSingleRefusal(const eventlog::FetchFailPayload& now) {
    return now.failures == 1 && now.http_status == kHttpTooManyRequests;
}

bool fetchFailIsNew(const eventlog::FetchFailPayload& last_recorded,
                    const eventlog::FetchFailPayload& now, bool run_recorded) {
    if (!run_recorded) {
        return !isSingleRefusal(now);
    }
    bool had_body = last_recorded.body_size > 0;
    bool has_body = now.body_size > 0;
    return now.error != last_recorded.error ||
           now.http_status != last_recorded.http_status ||
           now.esp_err != last_recorded.esp_err ||
           has_body != had_body;
}

bool isStopRejectedStatus(int http_status) {
    return http_status == 400 || http_status == 404;
}

uint32_t settingsHash(const char* ssid, const char* password) {
    // FNV-1a over "ssid\0password".
    uint32_t hash = 2166136261u;
    auto mix = [&hash](const char* text) {
        for (const char* p = text != nullptr ? text : ""; *p != '\0'; p++) {
            hash ^= static_cast<uint8_t>(*p);
            hash *= 16777619u;
        }
        hash ^= 0;
        hash *= 16777619u;
    };
    mix(ssid);
    mix(password);
    return hash == 0 ? 1 : hash;
}

}  // namespace policy
