#include "unity.h"
#include "connection_machine.h"
#include "connection_policy.h"

using namespace policy;

static constexpr uint8_t kReasonBeaconTimeout = 200;
static constexpr uint8_t kReasonNoApFound = 201;
static constexpr uint8_t kReasonAuthFail = 202;

// Starts a machine and brings the link up at t = 1 s.
static ConnectionMachine connectedMachine(void) {
    ConnectionMachine machine;
    machine.start(0, true, false);
    machine.onEvent(LinkEvent::ASSOCIATED, 0, 500);
    machine.onEvent(LinkEvent::GOT_IP, 0, 1000);
    machine.takeLinkCameUp();
    machine.takeChanged();
    return machine;
}

void test_machine_retries_immediately_then_after_5_s(void) {
    ConnectionMachine machine;
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.start(0, true, false));

    machine.onEvent(LinkEvent::DISCONNECTED, kReasonNoApFound, 2000);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(2000, false, false));

    machine.onEvent(LinkEvent::DISCONNECTED, kReasonNoApFound, 4000);
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(8999, false, false));
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(9000, false, false));
}

void test_machine_link_up_and_lost_reconnects_at_once(void) {
    ConnectionMachine machine = connectedMachine();
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());

    machine.onEvent(LinkEvent::DISCONNECTED, kReasonBeaconTimeout, 60000);
    TEST_ASSERT_FALSE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeChanged());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(60000, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSignalLost, machine.problemCode(60000));

    machine.onEvent(LinkEvent::GOT_IP, 0, 62000);
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeLinkCameUp());
    TEST_ASSERT_EQUAL_UINT8(0, machine.problemCode(62000));
}

void test_machine_synchronous_error_restarts_next_time(void) {
    ConnectionMachine machine;
    machine.start(0, true, false);
    machine.onActionFailed(WifiAction::RESTART, 0);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.tick(0, false, false));

    // A failing connect() call also leads to a full restart, after a delay.
    machine.onActionFailed(WifiAction::RESTART, 100);
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(5000, false, false));
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.tick(5100, false, false));
}

void test_machine_lost_event_is_caught_by_the_attempt_deadline(void) {
    ConnectionMachine machine;
    machine.start(0, true, false);
    // No event ever arrives.
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(ConnectionMachine::kAttemptDeadlineMs, false, false));
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());
    machine.tick(ConnectionMachine::kAttemptDeadlineMs + 1, false, false);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(ConnectionMachine::kAttemptDeadlineMs + 2, false, false));
}

void test_machine_link_check_notices_a_lost_link(void) {
    ConnectionMachine machine = connectedMachine();
    // The disconnect event is lost; the check waits a moment for it first.
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(10000, false, false));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(10000 + ConnectionMachine::kLinkCheckGraceMs - 1, false, false));
    TEST_ASSERT_TRUE(machine.linkUp());
    machine.tick(10000 + ConnectionMachine::kLinkCheckGraceMs, false, false);
    TEST_ASSERT_FALSE(machine.linkUp());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(13001, false, false));
}

void test_machine_link_check_ignores_a_short_blip(void) {
    ConnectionMachine machine = connectedMachine();
    machine.tick(10000, true, false);
    machine.tick(11000, true, true);
    machine.tick(20000, true, false);
    TEST_ASSERT_TRUE(machine.linkUp());
}

void test_machine_associated_without_ip_disconnects_later(void) {
    ConnectionMachine machine = connectedMachine();
    // Associated, but the IP is gone for longer than the grace time.
    machine.tick(10000, true, false);
    TEST_ASSERT_EQUAL(WifiAction::DISCONNECT, machine.tick(13000, true, false));
    TEST_ASSERT_FALSE(machine.linkUp());
    // The disconnect we caused is not counted as another failure.
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(13000, false, false));
    machine.onEvent(LinkEvent::DISCONNECTED, 8, 13100);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}

void test_machine_missed_got_ip_is_caught_by_the_check(void) {
    ConnectionMachine machine;
    machine.start(0, true, false);
    machine.onEvent(LinkEvent::ASSOCIATED, 0, 500);
    machine.tick(2000, true, true);
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeLinkCameUp());
}

void test_machine_no_ip_deadline_disconnects_and_ignores_its_own_event(void) {
    ConnectionMachine machine;
    machine.start(0, true, false);
    machine.onEvent(LinkEvent::ASSOCIATED, 0, 1000);
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(1000 + ConnectionMachine::kNoIpDeadlineMs, true, false));
    TEST_ASSERT_EQUAL(WifiAction::DISCONNECT,
                      machine.tick(1001 + ConnectionMachine::kNoIpDeadlineMs, true, false));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());

    machine.onEvent(LinkEvent::DISCONNECTED, 8, 31500);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}

void test_machine_lost_ip_disconnects_and_reconnects(void) {
    ConnectionMachine machine = connectedMachine();
    TEST_ASSERT_EQUAL(WifiAction::DISCONNECT, machine.onEvent(LinkEvent::LOST_IP, 0, 5000));
    TEST_ASSERT_FALSE(machine.linkUp());
    machine.onEvent(LinkEvent::DISCONNECTED, 8, 5100);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(5200, false, false));
}

void test_machine_never_gives_up(void) {
    ConnectionMachine machine;
    machine.start(0, true, false);
    uint32_t now = 0;
    for (int i = 0; i < 1000; i++) {
        machine.onEvent(LinkEvent::DISCONNECTED, kReasonNoApFound, now);
        now += 60000;
        TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(now, false, false));
    }
    TEST_ASSERT_EQUAL_UINT32(1000, machine.failures());
    TEST_ASSERT_EQUAL_UINT8(kCodeRouterNotFound, machine.problemCode(now));
}

void test_machine_wrong_password_on_new_settings_shows_setup_needed(void) {
    ConnectionMachine machine;
    machine.start(0, false, false);
    uint32_t now = 0;
    for (uint32_t i = 0; i < kSettingsProblemAttempts; i++) {
        TEST_ASSERT_NOT_EQUAL(kCodePasswordRejected, machine.problemCode(now));
        machine.onEvent(LinkEvent::DISCONNECTED, kReasonAuthFail, now);
        now += 10000;   // stays under kSettingsProblemMs, so the count decides
        machine.tick(now, false, false);
    }
    TEST_ASSERT_EQUAL_UINT8(kCodePasswordRejected, machine.problemCode(now));

    // Once these settings work, they are never a settings problem again.
    machine.onEvent(LinkEvent::GOT_IP, 0, now);
    TEST_ASSERT_TRUE(machine.everConnected());
    machine.onEvent(LinkEvent::DISCONNECTED, kReasonAuthFail, now + 1);
    for (int i = 0; i < 5; i++) {
        now += 60000;
        machine.tick(now, false, false);
        machine.onEvent(LinkEvent::DISCONNECTED, kReasonAuthFail, now);
    }
    TEST_ASSERT_NOT_EQUAL(kCodePasswordRejected, machine.problemCode(now));
}

void test_machine_restart_after_setup_test_ignores_its_own_disconnect(void) {
    // The setup page's Wi-Fi test left the station joined; stopping it for
    // the normal start reports a disconnect that is not a failure.
    ConnectionMachine machine;
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.start(0, true, true));
    machine.onEvent(LinkEvent::DISCONNECTED, 8, 100);
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(200, false, false));

    // A real failure after that still counts.
    machine.onEvent(LinkEvent::DISCONNECTED, kReasonNoApFound, 3000);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}
