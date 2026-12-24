#pragma once
#include <stddef.h>
#include <stdint.h>
#include "settings.h"

enum class WifiLinkEvent {
    LINK_DISCONNECTED,      // carries the disconnect reason
    LINK_CONNECTED_STA,     // got an IP address
    LINK_AP_ACTIVE,
    LINK_ASSOCIATED,        // joined the router, no IP yet
    LINK_LOST_IP,
    LINK_AP_PHONE_JOINED,   // a phone joined the setup network
    LINK_AP_PHONE_LEFT,
    LINK_AP_LOCKOUT,        // too many wrong setup codes
    LINK_SCAN_DONE          // a Wi-Fi scan finished (setup)
};

enum class NetworkCommandType {
    WIFI_LINK_EVENT,
    START_NORMAL_MODE,
    START_SETUP_MODE,
    FACTORY_RESET,          // from the setup page; done by the network task
    SAVE_RESULT             // SystemManager saved (or failed to save) settings
};

struct NetworkCommand {
    NetworkCommandType type = NetworkCommandType::WIFI_LINK_EVENT;
    WifiLinkEvent wifi_link_event = WifiLinkEvent::LINK_DISCONNECTED;
    uint8_t wifi_reason = 0;
    DeviceSettings settings {};
    uint32_t request_id = 0;    // SAVE_RESULT: the page's save request
    bool ok = false;            // SAVE_RESULT
};

enum class NetworkStatus : uint8_t {
    CONNECTING,
    SETUP,
    SETUP_ERROR,
    SETUP_LOCKED,           // setup closed after too many wrong codes
    CONNECTED,
    NO_DEPARTURES,
    DEPARTURES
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
    char display[10];           // SL's own text: "5 min", "Nu", "00:12"
    uint8_t direction_code;
    uint16_t id;                // the line
    char expected[20];          // SL's expected time, Swedish local: "2026-12-24T23:39:39"
    uint64_t journey_id;        // the same vehicle run keeps it between replies
    bool at_stop;               // SL's state is ATSTOP
};

struct DirectionDepartures {
    Departure departures[kMaxDeparturesPerDirection];
    uint8_t count;
};

struct Departures {
    DirectionDepartures directions[kMaxDepartureDirections];
};

// Which layer has a problem; the display shows the lowest one.
enum class ProblemArea : uint8_t {
    NONE,
    WIFI,           // `?`/`x` + WI FI
    DATA,           // internet or SL: `?`/`x` + SL
    SETUP_NEEDED,   // `!`: settings or repeated faults, the setup page explains
    DEVICE          // `x` + code: internal failure
};

struct NetworkState {
    NetworkStatus status = NetworkStatus::CONNECTING;
    Departures departures {};
    ProblemArea problem = ProblemArea::NONE;
    uint8_t problem_code = 0;           // ERROR_DISPLAY.md codes, 0 = none
    bool has_fetched = false;           // a fetch has worked since boot
    uint32_t last_fetch_ok_tick = 0;    // xTaskGetTickCount() of the last good fetch
    uint8_t consecutive_ok = 0;         // good fetches in a row (saturates)
};

enum class SystemEventType {
    NETWORK_STATE,
    BUTTON_DOWN,        // the button went down (starts the hold fill)
    SHORT_PRESS,        // released before 0.5 s
    BUTTON_CANCEL,      // released between 0.5 and 3 s: nothing happens
    FORCE_SETUP,        // released after 3 s or more
    SETUP_CONFIG,
    SHOW_SETUP_CODE,    // the setup network's code, shown on the display
    PREVIEW_DISPLAY,    // setup page: try brightness and rotation (rolled back on cancel)
    SETUP_PROGRESS      // the setup page is in use: restart the setup timeout
};

static constexpr size_t kSetupCodeLength = 8;
// Wrong setup codes before the setup network closes (one count per button press).
static constexpr uint8_t kMaxWrongSetupCodes = 3;

struct SystemEvent {
    SystemEventType type = SystemEventType::NETWORK_STATE;
    NetworkState network_state {};
    SetupConfig setup_config {};
    char setup_code[kSetupCodeLength + 1] = {};   // RAM only, never logged
    uint32_t request_id = 0;                        // SETUP_CONFIG: answered with SAVE_RESULT
    DisplayBrightness preview_brightness = kDefaultDisplayBrightness;
    bool preview_rotate_180 = false;
};
