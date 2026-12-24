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

// Reason codes from wifi_err_reason_t (esp_wifi_types_generic.h, IDF 5.5).
static bool mayMeanWrongPassword(uint8_t reason) {
    switch (reason) {
        case 2:    // AUTH_EXPIRE
        case 15:   // 4WAY_HANDSHAKE_TIMEOUT
        case 23:   // 802_1X_AUTH_FAILED
        case 202:  // AUTH_FAIL
        case 204:  // HANDSHAKE_TIMEOUT
            return true;
        default:
            return false;
    }
}

static bool isNotFound(uint8_t reason) {
    switch (reason) {
        case 201:  // NO_AP_FOUND
        case 210:  // NO_AP_FOUND_W_COMPATIBLE_SECURITY
        case 211:  // NO_AP_FOUND_IN_AUTHMODE_THRESHOLD
        case 212:  // NO_AP_FOUND_IN_RSSI_THRESHOLD
            return true;
        default:
            return false;
    }
}

static bool isSignalLoss(uint8_t reason) {
    return reason == 200 /* BEACON_TIMEOUT */ || reason == 34 /* MISSING_ACKS */;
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

uint8_t fetchProblemCode(eventlog::FetchError error, int http_status, bool dns_failed) {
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
        case FetchError::INCOMPLETE:
        case FetchError::EMPTY:
        case FetchError::BAD_JSON:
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

ProblemArea areaForCode(uint8_t code) {
    if (code == 0) {
        return ProblemArea::NONE;
    }
    if (code < 20) {
        return ProblemArea::WIFI;
    }
    if (code < 40) {
        return ProblemArea::DATA;
    }
    if (code < 50 || code == kCodeRepeatedRestarts) {
        return ProblemArea::SETUP_NEEDED;
    }
    return ProblemArea::DEVICE;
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
