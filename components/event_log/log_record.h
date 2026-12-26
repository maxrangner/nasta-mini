#pragma once

#include <stddef.h>
#include <stdint.h>

// One event in the persistent log. Records are appended to a flash ring and
// never updated in place. Payloads are small fixed structs copied as bytes.
namespace eventlog {

enum class RecordType : uint8_t {
    BOOT = 1,
    CRASH = 2,
    TIME_ANCHOR = 3,
    WIFI_CONNECT = 4,
    WIFI_DISCONNECT = 5,
    FETCH_FAIL = 6,
    FETCH_RECOVERED = 7,
    SETUP_START = 8,
    SETUP_END = 9,
    SETUP_PHONE = 10,
    SETUP_WRONG_CODE = 11,
    SETUP_LOCKOUT = 12,
    SETTINGS_SAVED = 13,
    DISPLAY_STATE = 14,
    FACTORY_RESET = 15,
    QUEUE_FULL = 16,
    HEALTH = 17,
    NVS_ERASED = 18,
    LOG_DROPPED = 19,
    WIFI_GOT_IP = 20,
    WIFI_LOST_IP = 21,
    FETCH_REFUSED = 22,
    SL_CONNECTION = 23,
    GZIP_OFF = 24,
    COUNTDOWN_DIFF = 25,      // the device's number and SL's text were 2 minutes or more apart
    COUNTDOWN_TALLY = 26,     // once an hour: how the device's numbers compared with SL's texts
    NIGHT_MODE = 27,          // the display went to its night look, or back
    WIFI_REJOIN = 28,         // Wi-Fi left and joined again because SL couldn't be reached
};

static constexpr uint8_t kRecordMarker = 0xA5;
static constexpr size_t kMaxPayload = 96;

struct RecordHeader {
    uint8_t marker;       // kRecordMarker; 0xFF = free flash
    uint8_t type;         // RecordType
    uint8_t payload_len;
    uint8_t repeat;       // extra identical events folded into this one (saturates)
    uint16_t boot;        // boot number (low 16 bits)
    uint16_t crc;         // CRC-16 over the header (crc = 0) and payload
    uint32_t seq;         // increasing across the whole log
    uint32_t uptime_s;    // seconds since this boot started
};
static_assert(sizeof(RecordHeader) == 16, "record header layout");

struct Record {
    RecordHeader header {};
    uint8_t payload[kMaxPayload] {};
};

// --- payloads ---------------------------------------------------------------

struct BootPayload {
    uint32_t boot_count;
    uint32_t prev_uptime_s;   // last uptime seen in the previous boot's RAM log, 0 if unknown
    uint8_t reset_reason;     // esp_reset_reason_t
    uint8_t coredump_present;
    char version[10];
};

struct CrashPayload {
    uint32_t pc;
    uint8_t depth;
    uint8_t corrupted;
    char task[10];
    char elf_sha[8];
    uint32_t backtrace[16];
};

struct TimeAnchorPayload {
    uint32_t epoch_s;         // UTC seconds, from the SL Date header
};

struct WifiConnectPayload {
    uint8_t bssid[6];
    uint8_t channel;
    int8_t rssi;
};

struct WifiDisconnectPayload {
    uint8_t bssid[6];
    uint8_t reason;           // wifi_err_reason_t
    int8_t rssi;
};

enum class FetchError : uint8_t {
    NONE = 0,
    NO_BUFFER,
    CLIENT_INIT,
    CONNECT,                  // DNS, TCP or TLS failed
    HEADERS,
    HTTP_STATUS,
    TOO_LARGE,
    READ,
    TIMEOUT,
    INCOMPLETE,
    EMPTY,
    BAD_JSON,
    BAD_GZIP,                 // a compressed reply didn't unpack or its check failed
    EMPTY_LIST,               // no departures listed although a known train hasn't left
};

struct FetchFailPayload {
    uint8_t error;            // FetchError
    uint8_t failures;         // consecutive failures so far
    uint16_t http_status;
    int32_t esp_err;
    uint32_t body_size;
    uint32_t free_internal;
};

// One fetch refused by SL (HTTP 429). SL does this often, so it has a small
// record of its own; if the next fetch fails too, a FETCH_FAIL follows.
struct FetchRefusedPayload {
    uint32_t free_internal;
};

// A new connection to SL was opened (it is kept open between fetches).
struct SlConnectionPayload {
    uint8_t cause;            // 0 first, 1 after a failed fetch, 2 SL had closed the old one, 3 other
    uint8_t connect_tenths;   // tenths of a second it took to open (0 in older logs)
    uint16_t unrecorded;      // new connections since the last record that got no record of their own
    uint32_t previous_requests;   // requests the connection before this one served
    uint32_t previous_lifetime_s; // and how long it lasted
    uint32_t free_internal;
};

// Compressed replies were turned off until the next restart.
// The device counts the minutes itself; each reply's own text is the check.
struct CountdownDiffPayload {
    uint8_t direction;        // 1 or 2
    uint8_t at_stop;          // SL said the train was standing at the stop
    uint16_t line;
    int32_t seconds_left;     // by the device's count, when the reply was made
    int16_t minutes_apart;    // the device's number minus SL's
    char sl_text[10];         // what SL showed
};

struct CountdownTallyPayload {
    uint16_t replies;
    uint16_t compared;        // departures compared
    uint16_t same;
    uint16_t device_lower;    // the device showed one minute less than SL
    uint16_t device_higher;   // one minute more
    uint16_t far_apart;       // two minutes or more
};

struct WifiRejoinPayload {
    uint32_t unreached_s;     // how long SL had not been reached
};

struct NightModePayload {
    uint8_t on;
};

struct GzipOffPayload {
    uint8_t reason;           // GzipOffReason
    uint8_t reserved[3];
    uint32_t body_size;       // compressed bytes received
};

enum class GzipOffReason : uint8_t {
    UNPACK_FAILED = 0,
    CHECK_FAILED = 1,         // the unpacked length or CRC-32 didn't match
    NO_MEMORY = 2,
    BAD_DATA = 3,             // unpacked and checked, but repeatedly not SL's JSON
};

struct FetchRecoveredPayload {
    uint8_t failures;         // failures before this success
};

struct SetupEndPayload {
    uint8_t reason;           // SetupEndReason
};

enum class SetupEndReason : uint8_t {
    SAVED = 0,
    CANCELLED = 1,
    TIMEOUT = 2,
    LOCKOUT = 3,
    FACTORY_RESET = 4,
};

struct SetupPhonePayload {
    uint8_t joined;           // 1 joined, 0 left (no MAC address: the log is shared)
};

struct CountPayload {
    uint8_t count;
};

struct DisplayStatePayload {
    uint8_t state;
    uint8_t code;
};

struct QueueFullPayload {
    uint8_t queue;            // 0 network, 1 system
};

struct HealthPayload {
    int8_t rssi;
    uint8_t reserved[3];
    uint32_t free_internal;
    uint32_t min_free_internal;
    uint32_t largest_internal;
    uint32_t free_psram;
};

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = 0xFFFF);
uint16_t recordCrc(const Record& record);
bool recordIsValid(const Record& record);
size_t recordFlashSize(uint8_t payload_len);   // header + payload, padded to 4 bytes

// Fills in type, payload and length; seq, boot, uptime and crc are set later.
void makeRecord(Record* record, RecordType type, const void* payload, size_t payload_len);

}  // namespace eventlog
