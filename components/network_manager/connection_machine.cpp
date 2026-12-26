#include "connection_machine.h"

#include "connection_policy.h"

namespace policy {

static bool reached(uint32_t now_ms, uint32_t at_ms) {
    return static_cast<int32_t>(now_ms - at_ms) >= 0;
}

WifiAction ConnectionMachine::start(uint32_t now_ms, bool ever_connected, uint32_t drops) {
    *this = ConnectionMachine {};
    started_ = true;
    ever_connected_ = ever_connected;
    drops_seen_ = drops;
    down_since_ = now_ms;
    state_ = State::TRYING;
    attempt_started_ = now_ms;
    changed_ = true;
    return WifiAction::RESTART;
}

WifiAction ConnectionMachine::rejoin(uint32_t now_ms) {
    if (state_ != State::UP) {
        return WifiAction::NONE;
    }
    state_ = State::TRYING;
    attempt_started_ = now_ms;
    joined_ = false;
    looks_down_ = false;
    failures_ = 0;
    down_since_ = now_ms;
    changed_ = true;
    return WifiAction::RESTART;
}

void ConnectionMachine::onActionFailed(WifiAction action, uint32_t now_ms) {
    if (action == WifiAction::DISCONNECT) {
        return;
    }
    // A synchronous error never parks the device: count it as a failed
    // attempt and do a full restart next time.
    restart_needed_ = true;
    if (started_ && state_ == State::TRYING) {
        attemptFailed(now_ms);
    }
}

WifiAction ConnectionMachine::tick(uint32_t now_ms, const Link& link) {
    if (!started_) {
        return WifiAction::NONE;
    }
    const bool dropped = link.drops != drops_seen_;
    drops_seen_ = link.drops;
    if (dropped && link.drop_reason != 0) {
        last_reason_ = link.drop_reason;
    }
    const bool link_is_up = link.joined && link.has_ip;
    WifiAction action = WifiAction::NONE;

    switch (state_) {
        case State::UP:
            if (!dropped) {
                if (link_is_up) {
                    looks_down_ = false;
                    break;
                }
                // The driver has said nothing: it may be over in a moment.
                if (!looks_down_) {
                    looks_down_ = true;
                    looks_down_since_ = now_ms;
                }
                if (now_ms - looks_down_since_ < kLinkCheckGraceMs) {
                    break;
                }
            }
            // The link is lost. The first attempt to get it back is immediate.
            failures_ = 0;
            down_since_ = now_ms;
            attemptFailed(now_ms);
            if (link.joined) {
                // Still with the router but without an address: leave it first.
                action = WifiAction::DISCONNECT;
            }
            break;

        case State::TRYING:
            if (link_is_up) {
                cameUp();
                break;
            }
            if (dropped) {
                attemptFailed(now_ms);
                break;
            }
            if (link.joined && !joined_) {
                joined_ = true;
                joined_at_ = now_ms;
            }
            if (joined_ ? now_ms - joined_at_ > kNoIpDeadlineMs
                        : now_ms - attempt_started_ > kAttemptDeadlineMs) {
                attemptFailed(now_ms);
                if (link.joined) {
                    action = WifiAction::DISCONNECT;
                }
            }
            break;

        case State::WAITING:
            if (link_is_up) {
                cameUp();
            }
            break;
    }

    if (action == WifiAction::NONE && state_ == State::WAITING && reached(now_ms, retry_at_)) {
        state_ = State::TRYING;
        attempt_started_ = now_ms;
        joined_ = false;
        action = restart_needed_ ? WifiAction::RESTART : WifiAction::CONNECT;
        restart_needed_ = false;
    }
    return action;
}

uint8_t ConnectionMachine::problemCode(uint32_t now_ms) const {
    if (state_ == State::UP || failures_ == 0) {
        return 0;
    }
    return wifiProblemCode(last_reason_, ever_connected_, failures_, now_ms - down_since_);
}

bool ConnectionMachine::takeLinkCameUp() {
    bool came_up = came_up_;
    came_up_ = false;
    return came_up;
}

bool ConnectionMachine::takeChanged() {
    bool changed = changed_;
    changed_ = false;
    return changed;
}

void ConnectionMachine::cameUp() {
    state_ = State::UP;
    looks_down_ = false;
    restart_needed_ = false;
    failures_ = 0;
    ever_connected_ = true;
    came_up_ = true;
    changed_ = true;
}

void ConnectionMachine::attemptFailed(uint32_t now_ms) {
    if (failures_ < 0xFFFFFFFFu) {
        failures_++;
    }
    state_ = State::WAITING;
    retry_at_ = now_ms + retryDelayMs(failures_);
    changed_ = true;
}

}  // namespace policy
