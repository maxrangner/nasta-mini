#pragma once

#include <stdint.h>
#include "settings.h"

// State shared between the setup page's handlers (web server task) and the
// network task, behind one mutex. Handlers only set requests and read
// results; they never wait. The network task does the work in time budgets.
namespace setupjobs {

static constexpr uint8_t kMaxNetworks = 20;

enum class JobState : uint8_t { IDLE, RUNNING, DONE, FAILED };

enum class WifiTest : uint8_t {
    IDLE,
    RUNNING,
    CONNECTED,
    WRONG_PASSWORD,
    NOT_FOUND,
    NO_ANSWER,
};

struct Network {
    char ssid[33];
    int8_t rssi;
    bool secure;
};

struct DirectionPreview {
    char destination[50];
    char display[10];
};

struct State {
    // Requests from the page.
    bool scan_requested;
    bool test_requested;
    WifiSettings test_wifi;
    bool stops_requested;
    bool preview_requested;
    uint32_t preview_site_id;

    // Results.
    JobState scan;
    uint8_t network_count;
    Network networks[kMaxNetworks];

    WifiTest test;

    JobState stops;
    uint8_t stops_percent;
    uint32_t stops_count;       // stops in the stored list (0 = none)

    JobState preview;
    uint32_t preview_for_site;
    DirectionPreview directions[2];

    uint32_t save_id;           // the last save request
    JobState save;
};

void init();
// Locks the shared state; always pair with unlock().
State* lock();
void unlock();
// Back to nothing requested or known (new setup, cancel, lockout, reset).
void reset();

}  // namespace setupjobs
