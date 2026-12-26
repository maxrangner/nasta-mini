#include "log_text.h"

#include <stdio.h>
#include <string.h>
#include "sl_time.h"

namespace eventlog {

bool parseHttpDate(const char* text, uint32_t* epoch_s) {
    if (text == nullptr || epoch_s == nullptr) {
        return false;
    }

    static const char* const kMonths[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };

    char weekday[4] = {};
    char month_name[4] = {};
    char zone[4] = {};
    int day = 0;
    int year = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;

    int fields = sscanf(text, "%3s, %d %3s %d %d:%d:%d %3s",
                        weekday, &day, month_name, &year, &hour, &minute, &second, zone);
    if (fields != 8 || strcmp(zone, "GMT") != 0) {
        return false;
    }

    int month = 0;
    for (int i = 0; i < 12; i++) {
        if (strcmp(month_name, kMonths[i]) == 0) {
            month = i + 1;
            break;
        }
    }

    if (month == 0 || day < 1 || day > 31 || year < 2020 || year > 2105 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) {
        return false;
    }

    int64_t days = sl::daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    int64_t seconds = days * 86400 + hour * 3600 + minute * 60 + second;
    if (seconds < 0 || seconds > 0xFFFFFFFFLL) {
        return false;
    }

    *epoch_s = static_cast<uint32_t>(seconds);
    return true;
}

uint32_t uptimeFromLogTail(const char* text, size_t len) {
    if (text == nullptr) {
        return 0;
    }

    // Walk backwards to the last "(digits)" that follows a log level letter.
    for (size_t end = len; end > 0; end--) {
        if (text[end - 1] != ')') {
            continue;
        }

        size_t start = end - 1;
        while (start > 0 && text[start - 1] >= '0' && text[start - 1] <= '9') {
            start--;
        }
        if (start == end - 1 || start < 3 || text[start - 1] != '(' || text[start - 2] != ' ') {
            continue;
        }

        char level = text[start - 3];
        if (level != 'E' && level != 'W' && level != 'I' && level != 'D' && level != 'V') {
            continue;
        }

        uint64_t ms = 0;
        for (size_t i = start; i < end - 1; i++) {
            ms = ms * 10 + static_cast<uint64_t>(text[i] - '0');
            if (ms > 0xFFFFFFFFULL * 1000ULL) {
                break;
            }
        }
        return static_cast<uint32_t>(ms / 1000);
    }

    return 0;
}

const char* recordTypeName(RecordType type) {
    switch (type) {
        case RecordType::BOOT: return "boot";
        case RecordType::CRASH: return "crash";
        case RecordType::TIME_ANCHOR: return "clock";
        case RecordType::WIFI_CONNECT: return "wifi-connect";
        case RecordType::WIFI_DISCONNECT: return "wifi-disconnect";
        case RecordType::FETCH_FAIL: return "sl-fail";
        case RecordType::FETCH_REFUSED: return "sl-refused";
        case RecordType::FETCH_RECOVERED: return "sl-ok";
        case RecordType::SETUP_START: return "setup-start";
        case RecordType::SETUP_END: return "setup-end";
        case RecordType::SETUP_PHONE: return "setup-phone";
        case RecordType::SETUP_WRONG_CODE: return "setup-wrong-code";
        case RecordType::SETUP_LOCKOUT: return "setup-lockout";
        case RecordType::SETTINGS_SAVED: return "settings-saved";
        case RecordType::DISPLAY_STATE: return "display";
        case RecordType::FACTORY_RESET: return "factory-reset";
        case RecordType::QUEUE_FULL: return "queue-full";
        case RecordType::HEALTH: return "health";
        case RecordType::NVS_ERASED: return "nvs-erased";
        case RecordType::LOG_DROPPED: return "log-dropped";
        case RecordType::WIFI_GOT_IP: return "wifi-got-ip";
        case RecordType::WIFI_LOST_IP: return "wifi-lost-ip";
        case RecordType::SL_CONNECTION: return "sl-connection";
        case RecordType::GZIP_OFF: return "gzip-off";
        case RecordType::COUNTDOWN_DIFF: return "countdown-diff";
        case RecordType::COUNTDOWN_TALLY: return "countdown-tally";
        case RecordType::NIGHT_MODE: return "night-mode";
        case RecordType::WIFI_REJOIN: return "wifi-rejoin";
    }
    return "unknown";
}

const char* resetReasonName(uint8_t reason) {
    // Order of esp_reset_reason_t (esp_system.h, IDF 5.5).
    static const char* const kNames[] = {
        "unknown", "power-on", "external", "software", "panic", "int-watchdog",
        "task-watchdog", "watchdog", "deep-sleep", "brownout", "sdio", "usb",
        "jtag", "efuse", "power-glitch", "cpu-lockup"
    };
    return reason < sizeof(kNames) / sizeof(kNames[0]) ? kNames[reason] : "unknown";
}

const char* wifiReasonName(uint8_t reason) {
    switch (reason) {
        case 1: return "unspecified";
        case 2: return "auth expired";
        case 3: return "auth leave";
        case 4: return "inactivity";
        case 5: return "router full";
        case 6: return "not authed";
        case 7: return "not associated";
        case 8: return "router said bye";
        case 14: return "MIC failure";
        case 15: return "4-way handshake timeout (password?)";
        case 16: return "group key timeout";
        case 23: return "802.1X auth failed";
        case 34: return "missing acks";
        case 39: return "timeout";
        case 200: return "beacon timeout (signal lost)";
        case 201: return "no AP found";
        case 202: return "auth failed";
        case 203: return "assoc failed";
        case 204: return "handshake timeout (password?)";
        case 205: return "connection failed";
        case 206: return "AP TSF reset";
        case 207: return "roaming";
        case 208: return "assoc comeback too long";
        case 209: return "SA query timeout";
        case 210: return "no AP with compatible security";
        case 211: return "no AP in authmode threshold";
        case 212: return "no AP in RSSI threshold";
        default: return "other";
    }
}

const char* fetchErrorName(uint8_t error) {
    switch (static_cast<FetchError>(error)) {
        case FetchError::NONE: return "none";
        case FetchError::NO_BUFFER: return "no buffer";
        case FetchError::CLIENT_INIT: return "client init";
        case FetchError::CONNECT: return "connect (DNS/TCP/TLS)";
        case FetchError::HEADERS: return "headers";
        case FetchError::HTTP_STATUS: return "HTTP status";
        case FetchError::TOO_LARGE: return "too large";
        case FetchError::READ: return "read";
        case FetchError::TIMEOUT: return "timeout";
        case FetchError::INCOMPLETE: return "incomplete";
        case FetchError::EMPTY: return "empty";
        case FetchError::BAD_JSON: return "bad data";
        case FetchError::BAD_GZIP: return "bad compressed data";
        case FetchError::EMPTY_LIST: return "empty list while a train is still to come";
    }
    return "unknown";
}

template <typename T>
static bool readPayload(const Record& record, T* out) {
    if (record.header.payload_len < sizeof(T)) {
        return false;
    }
    memcpy(out, record.payload, sizeof(T));
    return true;
}

static void formatBssid(const uint8_t* bssid, char* out, size_t out_len) {
    snprintf(out, out_len, "%02x:%02x:%02x:%02x:%02x:%02x",
             bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
}

void describeRecord(const Record& record, char* out, size_t out_len) {
    if (out == nullptr || out_len == 0) {
        return;
    }
    out[0] = '\0';

    char bssid[18] = {};
    switch (static_cast<RecordType>(record.header.type)) {
        case RecordType::BOOT: {
            BootPayload p {};
            if (readPayload(record, &p)) {
                char version[sizeof(p.version) + 1] = {};
                memcpy(version, p.version, sizeof(p.version));
                snprintf(out, out_len, "boot #%lu, reset: %s, previous uptime %lus%s, firmware %s",
                         static_cast<unsigned long>(p.boot_count), resetReasonName(p.reset_reason),
                         static_cast<unsigned long>(p.prev_uptime_s),
                         p.coredump_present ? ", crash dump found" : "", version);
            }
            break;
        }
        case RecordType::CRASH: {
            CrashPayload p {};
            if (readPayload(record, &p)) {
                char task[sizeof(p.task) + 1] = {};
                char sha[sizeof(p.elf_sha) + 1] = {};
                memcpy(task, p.task, sizeof(p.task));
                memcpy(sha, p.elf_sha, sizeof(p.elf_sha));
                int n = snprintf(out, out_len, "crash in task %s at 0x%08lx, elf %s, backtrace%s:",
                                 task, static_cast<unsigned long>(p.pc), sha,
                                 p.corrupted ? " (corrupted)" : "");
                uint8_t depth = p.depth > 16 ? 16 : p.depth;
                for (uint8_t i = 0; i < depth && n > 0 && static_cast<size_t>(n) < out_len; i++) {
                    n += snprintf(out + n, out_len - n, " 0x%08lx", static_cast<unsigned long>(p.backtrace[i]));
                }
            }
            break;
        }
        case RecordType::TIME_ANCHOR: {
            TimeAnchorPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "clock set from SL: %lu", static_cast<unsigned long>(p.epoch_s));
            }
            break;
        }
        case RecordType::WIFI_CONNECT: {
            WifiConnectPayload p {};
            if (readPayload(record, &p)) {
                formatBssid(p.bssid, bssid, sizeof(bssid));
                snprintf(out, out_len, "connected to %s, channel %u, signal %d dBm",
                         bssid, p.channel, p.rssi);
            }
            break;
        }
        case RecordType::WIFI_DISCONNECT: {
            WifiDisconnectPayload p {};
            if (readPayload(record, &p)) {
                formatBssid(p.bssid, bssid, sizeof(bssid));
                snprintf(out, out_len, "Wi-Fi lost: reason %u (%s), signal %d dBm, AP %s",
                         p.reason, wifiReasonName(p.reason), p.rssi, bssid);
            }
            break;
        }
        case RecordType::WIFI_GOT_IP:
            snprintf(out, out_len, "got IP address");
            break;
        case RecordType::WIFI_LOST_IP:
            snprintf(out, out_len, "lost IP address");
            break;
        case RecordType::FETCH_FAIL: {
            FetchFailPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "SL fetch failed: %s, HTTP %u, err %ld, %lu bytes, failure %u, free RAM %lu",
                         fetchErrorName(p.error), p.http_status, static_cast<long>(p.esp_err),
                         static_cast<unsigned long>(p.body_size), p.failures,
                         static_cast<unsigned long>(p.free_internal));
            }
            break;
        }
        case RecordType::FETCH_REFUSED: {
            FetchRefusedPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "SL refused a fetch: HTTP 429, free RAM %lu",
                         static_cast<unsigned long>(p.free_internal));
            }
            break;
        }
        case RecordType::FETCH_RECOVERED: {
            FetchRecoveredPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "SL fetch OK again after %u failures", p.failures);
            }
            break;
        }
        case RecordType::SETUP_START:
            snprintf(out, out_len, "setup started");
            break;
        case RecordType::SETUP_END: {
            SetupEndPayload p {};
            static const char* const kReasons[] = { "saved", "cancelled", "timeout", "lockout", "factory reset" };
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "setup ended: %s", p.reason < 5 ? kReasons[p.reason] : "other");
            }
            break;
        }
        case RecordType::SETUP_PHONE: {
            SetupPhonePayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "setup: a phone %s", p.joined ? "joined" : "left");
            }
            break;
        }
        case RecordType::SETUP_WRONG_CODE: {
            CountPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "setup: wrong code (%u so far)", p.count);
            }
            break;
        }
        case RecordType::SETUP_LOCKOUT:
            snprintf(out, out_len, "setup closed after too many wrong codes");
            break;
        case RecordType::SETTINGS_SAVED:
            snprintf(out, out_len, "settings saved");
            break;
        case RecordType::DISPLAY_STATE: {
            DisplayStatePayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "display state %u, code %u", p.state, p.code);
            }
            break;
        }
        case RecordType::FACTORY_RESET:
            snprintf(out, out_len, "factory reset");
            break;
        case RecordType::QUEUE_FULL: {
            QueueFullPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "%s queue full, message lost", p.queue == 0 ? "network" : "system");
            }
            break;
        }
        case RecordType::HEALTH: {
            HealthPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "health: signal %d dBm, RAM free %lu (min %lu, block %lu), PSRAM free %lu",
                         p.rssi, static_cast<unsigned long>(p.free_internal),
                         static_cast<unsigned long>(p.min_free_internal),
                         static_cast<unsigned long>(p.largest_internal),
                         static_cast<unsigned long>(p.free_psram));
            }
            break;
        }
        case RecordType::NVS_ERASED:
            snprintf(out, out_len, "saved settings storage was unusable and got erased");
            break;
        case RecordType::LOG_DROPPED: {
            CountPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "%u log events dropped (queue full)", p.count);
            }
            break;
        }
        case RecordType::SL_CONNECTION: {
            SlConnectionPayload p {};
            static const char* const kCauses[] = {
                "the first one", "after a failed fetch", "SL had closed the old one", "another address"
            };
            if (readPayload(record, &p)) {
                int written = snprintf(out, out_len, "new connection to SL: %s", p.cause < 4 ? kCauses[p.cause] : "other");
                if (p.connect_tenths > 0 && written > 0 && static_cast<size_t>(written) < out_len) {
                    written += snprintf(out + written, out_len - written, ", took %u.%u s",
                                        p.connect_tenths / 10, p.connect_tenths % 10);
                }
                if (p.previous_requests > 0 && written > 0 && static_cast<size_t>(written) < out_len) {
                    written += snprintf(out + written, out_len - written, " (old one: %lu requests, opened %lu s ago)",
                                        static_cast<unsigned long>(p.previous_requests),
                                        static_cast<unsigned long>(p.previous_lifetime_s));
                }
                if (written > 0 && static_cast<size_t>(written) < out_len) {
                    written += snprintf(out + written, out_len - written, ", free RAM %lu",
                                        static_cast<unsigned long>(p.free_internal));
                }
                if (p.unrecorded > 0 && written > 0 && static_cast<size_t>(written) < out_len) {
                    snprintf(out + written, out_len - written, ", %u more since the last note", p.unrecorded);
                }
            }
            break;
        }
        case RecordType::COUNTDOWN_DIFF: {
            CountdownDiffPayload p {};
            if (readPayload(record, &p)) {
                char sl_text[sizeof(p.sl_text) + 1] = {};
                memcpy(sl_text, p.sl_text, sizeof(p.sl_text));
                snprintf(out, out_len, "countdown %+d min from SL: direction %u line %u%s, %ld s left, SL said \"%s\"",
                         p.minutes_apart, p.direction, p.line, p.at_stop ? " (at the stop)" : "",
                         static_cast<long>(p.seconds_left), sl_text);
            }
            break;
        }
        case RecordType::COUNTDOWN_TALLY: {
            CountdownTallyPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len,
                         "countdown against SL, last hour: %u replies, %u compared, %u same, "
                         "%u one lower, %u one higher, %u two or more apart",
                         p.replies, p.compared, p.same, p.device_lower, p.device_higher, p.far_apart);
            }
            break;
        }
        case RecordType::WIFI_REJOIN: {
            WifiRejoinPayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "joining Wi-Fi again: SL not reached for %lu s",
                         static_cast<unsigned long>(p.unreached_s));
            }
            break;
        }
        case RecordType::NIGHT_MODE: {
            NightModePayload p {};
            if (readPayload(record, &p)) {
                snprintf(out, out_len, p.on ? "night mode on: the sun is down in Stockholm"
                                            : "night mode off");
            }
            break;
        }
        case RecordType::GZIP_OFF: {
            GzipOffPayload p {};
            static const char* const kReasons[] = {
                "unpacking failed", "length or CRC didn't match", "no memory", "bad data after unpacking"
            };
            if (readPayload(record, &p)) {
                snprintf(out, out_len, "compressed replies off until restart: %s (%lu bytes)",
                         p.reason < 4 ? kReasons[p.reason] : "other", static_cast<unsigned long>(p.body_size));
            }
            break;
        }
    }

    if (out[0] == '\0') {
        snprintf(out, out_len, "%s", recordTypeName(static_cast<RecordType>(record.header.type)));
    }
}

void formatRecordLine(const Record& record, ClockAnchor* clock, char* out, size_t out_len) {
    if (out == nullptr || out_len == 0) {
        return;
    }
    out[0] = '\0';

    const RecordHeader& header = record.header;
    if (clock != nullptr && static_cast<RecordType>(header.type) == RecordType::TIME_ANCHOR) {
        TimeAnchorPayload p {};
        if (readPayload(record, &p)) {
            clock->known = true;
            clock->boot = header.boot;
            clock->uptime_s = header.uptime_s;
            clock->epoch_s = p.epoch_s;
        }
    }

    uint32_t up = header.uptime_s;
    int n = snprintf(out, out_len, "boot %u  up %lu:%02lu:%02lu  ", header.boot,
                     static_cast<unsigned long>(up / 3600),
                     static_cast<unsigned long>(up / 60 % 60),
                     static_cast<unsigned long>(up % 60));

    if (clock != nullptr && clock->known && clock->boot == header.boot && n > 0 &&
        static_cast<size_t>(n) < out_len) {
        int64_t epoch = static_cast<int64_t>(clock->epoch_s) + header.uptime_s - clock->uptime_s;
        int64_t days = epoch / 86400;
        int64_t seconds = epoch % 86400;
        int year = 0;
        unsigned month = 0;
        unsigned day = 0;
        sl::civilFromDays(days, &year, &month, &day);
        n += snprintf(out + n, out_len - n, "%04d-%02u-%02u %02u:%02u:%02u UTC  ", year, month, day,
                      static_cast<unsigned>(seconds / 3600), static_cast<unsigned>(seconds / 60 % 60),
                      static_cast<unsigned>(seconds % 60));
    }

    if (n > 0 && static_cast<size_t>(n) < out_len) {
        describeRecord(record, out + n, out_len - n);
        n += static_cast<int>(strlen(out + n));
    }

    // repeat = extra identical events folded into this record.
    if (header.repeat > 0 && n > 0 && static_cast<size_t>(n) < out_len) {
        snprintf(out + n, out_len - n, "  (x%u)", header.repeat + 1);
    }
}

}  // namespace eventlog
