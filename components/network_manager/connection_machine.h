#pragma once

#include <stdint.h>

// The normal-mode Wi-Fi connection as a pure state machine (host-testable).
//
// It does not follow Wi-Fi events. Each loop it is shown the link as it is
// right now (read from the driver) and decides from that. Once started it is
// always in one of three states: up, waiting until it is time for the next
// attempt, or trying with a deadline.
//
// It never gives up: after a failure the next attempt comes immediately, then
// after 5 s, 10 s, 30 s, then every 60 s. NetworkManager carries out the
// returned actions.
namespace policy {

// The station right now.
struct Link {
    bool joined = false;        // associated with a router
    bool has_ip = false;
    // Times the driver has reported that the station was disconnected or an
    // attempt failed (not counting when we left ourselves), and the reason
    // of the last one. Counted where the driver reports it.
    uint32_t drops = 0;
    uint8_t drop_reason = 0;
};

enum class WifiAction : uint8_t {
    NONE,
    RESTART,        // stop, set station mode and config, start, connect
    CONNECT,        // esp_wifi_connect()
    DISCONNECT,     // esp_wifi_disconnect()
};

class ConnectionMachine {
public:
    static constexpr uint32_t kNoIpDeadlineMs = 30 * 1000;      // joined a router, but no address
    static constexpr uint32_t kAttemptDeadlineMs = 45 * 1000;   // nothing happened at all
    static constexpr uint32_t kLinkCheckGraceMs = 3 * 1000;     // a link that only looks down for a moment

    // New settings: a full start. ever_connected: these settings worked before.
    // drops: the count right now, so older ones aren't taken for this attempt's.
    WifiAction start(uint32_t now_ms, bool ever_connected, uint32_t drops);
    // Leave the router and join again, although the link looks up (SL can't be
    // reached). Not a failure: no problem code comes from it.
    WifiAction rejoin(uint32_t now_ms);
    // The last action's call returned an error.
    void onActionFailed(WifiAction action, uint32_t now_ms);
    // Every loop.
    WifiAction tick(uint32_t now_ms, const Link& link);

    bool linkUp() const { return state_ == State::UP; }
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
    enum class State : uint8_t {
        WAITING,    // until retry_at_
        TRYING,     // since attempt_started_
        UP,
    };

    void cameUp();
    void attemptFailed(uint32_t now_ms);

    bool started_ = false;              // nothing happens before start()
    State state_ = State::WAITING;
    uint32_t retry_at_ = 0;
    bool restart_needed_ = false;       // the next attempt is a full restart
    uint32_t attempt_started_ = 0;
    bool joined_ = false;               // this attempt has reached the router
    uint32_t joined_at_ = 0;
    bool looks_down_ = false;           // up, but the last look said otherwise
    uint32_t looks_down_since_ = 0;
    uint32_t drops_seen_ = 0;
    uint32_t failures_ = 0;
    uint32_t down_since_ = 0;
    uint8_t last_reason_ = 0;
    bool ever_connected_ = true;
    bool came_up_ = false;
    bool changed_ = false;
};

}  // namespace policy
