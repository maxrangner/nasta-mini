#pragma once

#include <stdint.h>

// The normal-mode Wi-Fi connection as a pure state machine (host-testable).
// It never gives up: after a failure it schedules the next attempt
// (immediately, 5 s, 10 s, 30 s, then every 60 s). Events can be lost, so
// every attempt has a deadline and the real link state is checked each tick.
// NetworkManager carries out the returned actions.
namespace policy {

enum class LinkEvent : uint8_t {
    ASSOCIATED,     // joined the router, no IP yet
    GOT_IP,
    DISCONNECTED,
    LOST_IP,
};

enum class WifiAction : uint8_t {
    NONE,
    RESTART,        // stop, set station mode and config, start, connect
    CONNECT,        // esp_wifi_connect()
    DISCONNECT,     // esp_wifi_disconnect(); its disconnect event is ignored
};

class ConnectionMachine {
public:
    static constexpr uint32_t kNoIpDeadlineMs = 30 * 1000;
    static constexpr uint32_t kAttemptDeadlineMs = 45 * 1000;
    static constexpr uint32_t kLinkCheckGraceMs = 3 * 1000;   // link check vs. a late event

    // New settings: a full start. ever_connected: these settings worked before.
    // station_associated: the station is joined to a router now (e.g. after
    // the setup page's Wi-Fi test), so the restart's disconnect is ours.
    WifiAction start(uint32_t now_ms, bool ever_connected, bool station_associated);
    WifiAction onEvent(LinkEvent event, uint8_t reason, uint32_t now_ms);
    // The last action's call returned an error.
    void onActionFailed(WifiAction action, uint32_t now_ms);
    WifiAction tick(uint32_t now_ms, bool associated, bool has_ip);

    bool linkUp() const { return link_up_; }
    bool everConnected() const { return ever_connected_; }
    uint32_t failures() const { return failures_; }
    uint8_t lastReason() const { return last_reason_; }
    // ERROR_DISPLAY.md code while the link is down, 0 when up.
    uint8_t problemCode(uint32_t now_ms) const;

    // True once after the link came up.
    bool takeLinkCameUp();
    // True once after something worth publishing changed.
    bool takeChanged();

private:
    void linkCameUp();
    void linkLost(uint32_t now_ms, uint8_t reason);
    void attemptFailed(uint32_t now_ms, uint8_t reason);

    bool link_up_ = false;
    bool link_bad_ = false;           // link check saw the link down while link_up_
    uint32_t link_bad_since_ = 0;
    bool in_flight_ = false;
    uint32_t attempt_started_ = 0;
    bool associated_ = false;
    uint32_t associated_at_ = 0;
    bool retry_scheduled_ = false;
    uint32_t retry_at_ = 0;
    bool restart_needed_ = false;
    bool ignore_disconnect_ = false;
    uint32_t failures_ = 0;
    bool down_ = true;
    uint32_t down_since_ = 0;
    uint8_t last_reason_ = 0;
    bool ever_connected_ = true;
    bool came_up_ = false;
    bool changed_ = false;
};

}  // namespace policy
