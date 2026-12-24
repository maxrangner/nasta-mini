#include "connection_machine.h"

#include "connection_policy.h"

namespace policy {

static bool reached(uint32_t now_ms, uint32_t at_ms) {
    return static_cast<int32_t>(now_ms - at_ms) >= 0;
}

WifiAction ConnectionMachine::start(uint32_t now_ms, bool ever_connected, bool station_associated) {
    bool was_associated = link_up_ || associated_ || station_associated;
    *this = ConnectionMachine {};
    ever_connected_ = ever_connected;
    down_since_ = now_ms;
    in_flight_ = true;
    attempt_started_ = now_ms;
    // Stopping a connected station reports a disconnect we caused.
    ignore_disconnect_ = was_associated;
    changed_ = true;
    return WifiAction::RESTART;
}

WifiAction ConnectionMachine::onEvent(LinkEvent event, uint8_t reason, uint32_t now_ms) {
    switch (event) {
        case LinkEvent::ASSOCIATED:
            if (in_flight_) {
                associated_ = true;
                associated_at_ = now_ms;
            }
            return WifiAction::NONE;

        case LinkEvent::GOT_IP:
            if (!link_up_) {
                linkCameUp();
            }
            return WifiAction::NONE;

        case LinkEvent::DISCONNECTED:
            if (ignore_disconnect_) {
                ignore_disconnect_ = false;
                return WifiAction::NONE;
            }
            if (link_up_) {
                linkLost(now_ms, reason);
            }
            else if (in_flight_) {
                attemptFailed(now_ms, reason);
            }
            else if (reason != 0) {
                // A late event for an attempt already counted (deadline).
                last_reason_ = reason;
            }
            return WifiAction::NONE;

        case LinkEvent::LOST_IP:
            if (link_up_) {
                linkLost(now_ms, 0);
                ignore_disconnect_ = true;
                return WifiAction::DISCONNECT;
            }
            return WifiAction::NONE;
    }
    return WifiAction::NONE;
}

void ConnectionMachine::onActionFailed(WifiAction action, uint32_t now_ms) {
    if (action == WifiAction::DISCONNECT) {
        ignore_disconnect_ = false;
        return;
    }
    // A synchronous error never parks the box: count it as a failed attempt
    // and do a full restart next time.
    restart_needed_ = true;
    if (in_flight_) {
        attemptFailed(now_ms, 0);
    }
}

WifiAction ConnectionMachine::tick(uint32_t now_ms, bool associated, bool has_ip) {
    if (link_up_) {
        if (associated && has_ip) {
            link_bad_ = false;
            return WifiAction::NONE;
        }
        // Give the real event (it carries the reason) a moment to arrive.
        if (!link_bad_) {
            link_bad_ = true;
            link_bad_since_ = now_ms;
        }
        if (now_ms - link_bad_since_ < kLinkCheckGraceMs) {
            return WifiAction::NONE;
        }
        linkLost(now_ms, 0);
        if (associated) {
            ignore_disconnect_ = true;
            return WifiAction::DISCONNECT;
        }
        return WifiAction::NONE;
    }

    if (associated && has_ip) {
        // The got-IP event was lost.
        linkCameUp();
        return WifiAction::NONE;
    }

    if (in_flight_) {
        if (associated_ && now_ms - associated_at_ > kNoIpDeadlineMs) {
            attemptFailed(now_ms, 0);
            ignore_disconnect_ = true;
            return WifiAction::DISCONNECT;
        }
        if (!associated_ && now_ms - attempt_started_ > kAttemptDeadlineMs) {
            // No event at all for this attempt.
            attemptFailed(now_ms, 0);
        }
        return WifiAction::NONE;
    }

    if (retry_scheduled_ && reached(now_ms, retry_at_)) {
        retry_scheduled_ = false;
        in_flight_ = true;
        attempt_started_ = now_ms;
        associated_ = false;
        WifiAction action = restart_needed_ ? WifiAction::RESTART : WifiAction::CONNECT;
        restart_needed_ = false;
        return action;
    }

    return WifiAction::NONE;
}

uint8_t ConnectionMachine::problemCode(uint32_t now_ms) const {
    if (link_up_ || failures_ == 0) {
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

void ConnectionMachine::linkCameUp() {
    link_up_ = true;
    link_bad_ = false;
    in_flight_ = false;
    associated_ = true;
    retry_scheduled_ = false;
    restart_needed_ = false;
    failures_ = 0;
    down_ = false;
    ever_connected_ = true;
    came_up_ = true;
    changed_ = true;
}

void ConnectionMachine::linkLost(uint32_t now_ms, uint8_t reason) {
    link_up_ = false;
    associated_ = false;
    failures_ = 0;   // the first reconnect attempt is immediate
    down_ = true;
    down_since_ = now_ms;
    in_flight_ = true;
    attemptFailed(now_ms, reason);
}

void ConnectionMachine::attemptFailed(uint32_t now_ms, uint8_t reason) {
    in_flight_ = false;
    associated_ = false;
    if (failures_ < 0xFFFFFFFFu) {
        failures_++;
    }
    if (reason != 0) {
        last_reason_ = reason;
    }
    if (!down_) {
        down_ = true;
        down_since_ = now_ms;
    }
    retry_scheduled_ = true;
    retry_at_ = now_ms + retryDelayMs(failures_);
    changed_ = true;
}

}  // namespace policy
