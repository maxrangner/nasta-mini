#pragma once
#include <stddef.h>
#include <stdint.h>
#include "settings.h"

enum class WifiLinkEvent {
    LINK_DISCONNECTED,      // carries the disconnect reason
    LINK_CONNECTED_STA,     // got an IP address
    LINK_AP_ACTIVE,
    LINK_LOST_IP,
    LINK_AP_PHONE_JOINED,   // a phone joined the setup network
    LINK_AP_PHONE_LEFT,
    LINK_AP_LOCKOUT,        // too many wrong setup codes
    LINK_SCAN_DONE          // a Wi-Fi scan finished (setup)
};

enum class NetworkCommandType {
    WIFI_LINK_EVENT,
    MODE_REQUEST,           // a new request is in the mode mailbox; this only wakes the network task
    FACTORY_RESET,          // from the setup page; done by the network task
    SAVE_RESULT             // SystemManager saved (or failed to save) settings
};

struct NetworkCommand {
    NetworkCommandType type = NetworkCommandType::WIFI_LINK_EVENT;
    WifiLinkEvent wifi_link_event = WifiLinkEvent::LINK_DISCONNECTED;
    uint8_t wifi_reason = 0;
    uint32_t request_id = 0;    // SAVE_RESULT: the page's save request
    bool ok = false;            // SAVE_RESULT
};

// What the network side is doing.
enum class NetworkMode : uint8_t {
    NORMAL,
    SETUP,
    SETUP_ERROR,            // the setup network couldn't start
    SETUP_LOCKED            // setup closed after too many wrong codes
};

// SystemManager asks for a mode. The request sits in a one-slot mailbox
// (xQueueOverwrite): the latest one always gets through, whatever is queued.
struct ModeRequest {
    uint32_t id = 0;                            // counts up; the network state names the request it answers
    NetworkMode mode = NetworkMode::NORMAL;     // NORMAL or SETUP
    DeviceSettings settings {};
};

enum class SystemState {
    BOOT,
    CONNECTING,
    CONNECTED,
    SETUP,
    DEPARTURES,
    NO_DEPARTURES,      // Z z
    PROBLEM,            // `?` / `x` / `!`, see ProblemSymbol
    RECOVERED           // green check, a problem just cleared
};

// ERROR_DISPLAY.md: `?` temporary (yellow), `x` down (red), `!` open setup (red).
enum class ProblemSymbol : uint8_t {
    NONE,
    QUESTION,
    CROSS,
    BANG
};

// The words after the symbol (`x` adds NO); CODE shows the 2-digit code.
enum class ProblemWord : uint8_t {
    NONE,
    WIFI,
    SL,
    CODE
};

static constexpr uint8_t kMaxDepartureDirections = 2;
static constexpr uint8_t kMaxDeparturesPerDirection = 3;

struct Departure {
    char destination[50];
    char display[10];           // SL's own text ("5 min", "Nu", "00:12"); only compared with the device's count
    uint8_t direction_code;
    uint16_t id;                // the line
    uint32_t expected_s;        // SL's expected time, Unix seconds (UTC): what the device counts down to
    uint64_t journey_id;        // with the line: the same vehicle run in the next reply
    bool at_stop;               // SL's state is ATSTOP
};

struct DirectionDepartures {
    Departure departures[kMaxDeparturesPerDirection];
    uint8_t count;
};

struct Departures {
    DirectionDepartures directions[kMaxDepartureDirections];
};

static constexpr size_t kSetupCodeLength = 8;
// Wrong setup codes before the setup network closes (one count per button press).
static constexpr uint8_t kMaxWrongSetupCodes = 3;

// The countdown shows only while the last good reply is this fresh; after
// that the display shows a problem.
static constexpr uint32_t kFreshDataMs = 60 * 1000;
// Good fetches in a row before the display leaves a problem.
static constexpr uint8_t kRecoveryFetches = 2;

// The network side's state. It sits in a one-slot mailbox (xQueueOverwrite):
// SystemManager always finds the latest one, and it can never be full.
struct NetworkState {
    uint32_t mode_id = 0;               // the ModeRequest this state answers
    NetworkMode mode = NetworkMode::NORMAL;
    bool link_up = false;               // Wi-Fi is connected and has an address
    uint8_t problem_code = 0;           // ERROR_DISPLAY.md codes, 0 = none
    bool has_fetched = false;           // a fetch has worked since the mode started
    uint32_t last_fetch_ok_tick = 0;    // xTaskGetTickCount() when the last good reply arrived
    uint32_t sl_time_s = 0;             // SL's clock at that moment (Unix seconds, UTC)
    uint8_t consecutive_ok = 0;         // good fetches in a row (saturates)
    uint8_t empty_replies = 0;          // empty lists since the last good reply, not believed yet (saturates)
    uint32_t last_empty_tick = 0;       // xTaskGetTickCount() when the last of those arrived
    Departures departures {};
    char setup_code[kSetupCodeLength + 1] = {};   // setup: the code to show. RAM only, never logged
};

// Things that happen: the button and the setup page. Small on purpose; state
// doesn't travel here.
enum class SystemEventType {
    BUTTON_DOWN,        // the button went down (starts the hold fill)
    SHORT_PRESS,        // released before 0.5 s
    BUTTON_CANCEL,      // released between 0.5 and 3 s: nothing happens
    FORCE_SETUP,        // released after 3 s or more
    SETUP_CONFIG,       // the setup page saved: settings to store
    PREVIEW_DISPLAY,    // setup page: try brightness and rotation (rolled back on cancel)
    SETUP_PROGRESS      // the setup page is in use: restart the setup timeout
};

struct SystemEvent {
    SystemEventType type = SystemEventType::BUTTON_DOWN;
    DeviceSettings setup_config {};                 // SETUP_CONFIG: what the page sent
    uint32_t request_id = 0;                        // SETUP_CONFIG: answered with SAVE_RESULT
    DisplayBrightness preview_brightness = kDefaultDisplayBrightness;
    bool preview_rotate_180 = false;
};
