#include "unity.h"
#include "connection_machine.h"
#include "connection_policy.h"

using namespace policy;

static constexpr uint8_t kReasonBeaconTimeout = 200;
static constexpr uint8_t kReasonNoApFound = 201;
static constexpr uint8_t kReasonAuthFail = 202;

// What the driver has counted so far (the tests' Wi-Fi event handler).
static uint32_t drops = 0;
static uint8_t drop_reason = 0;

// The driver reports that the station was thrown out or an attempt failed.
static void drop(uint8_t reason) {
    drops++;
    drop_reason = reason;
}

static Link link(bool joined, bool has_ip) {
    Link now;
    now.joined = joined;
    now.has_ip = has_ip;
    now.drops = drops;
    now.drop_reason = drop_reason;
    return now;
}

static const bool kJoined = true;
static const bool kHasIp = true;

static ConnectionMachine startedMachine(bool ever_connected = true) {
    drops = 0;
    drop_reason = 0;
    ConnectionMachine machine;
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.start(0, ever_connected, drops));
    return machine;
}

// Starts a machine and brings the link up at t = 1 s.
static ConnectionMachine connectedMachine(void) {
    ConnectionMachine machine = startedMachine();
    machine.tick(500, link(kJoined, !kHasIp));
    machine.tick(1000, link(kJoined, kHasIp));
    TEST_ASSERT_TRUE(machine.linkUp());
    machine.takeLinkCameUp();
    machine.takeChanged();
    return machine;
}

void test_machine_does_nothing_before_it_is_started(void) {
    ConnectionMachine machine;
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(0, link(false, false)));
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(100000, link(kJoined, kHasIp)));
    TEST_ASSERT_FALSE(machine.linkUp());
    TEST_ASSERT_EQUAL_UINT8(0, machine.problemCode(100000));
}

void test_machine_retries_immediately_then_after_5_s(void) {
    ConnectionMachine machine = startedMachine();

    // The first failure: the next attempt at once.
    drop(kReasonNoApFound);
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(2000, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());

    // The second: 5 s.
    drop(kReasonNoApFound);
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(4000, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(2, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(8999, link(false, false)));
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(9000, link(false, false)));
}

// Immediately, 5 s, 10 s, 30 s, then every 60 s.
void test_machine_retry_delays(void) {
    ConnectionMachine machine = startedMachine();
    const uint32_t delays_s[] = { 0, 5, 10, 30, 60, 60, 60 };
    uint32_t now = 1000;
    for (uint32_t delay_s : delays_s) {
        drop(kReasonNoApFound);
        if (delay_s == 0) {
            TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(now, link(false, false)));
        } else {
            TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(now, link(false, false)));
            TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(now + delay_s * 1000 - 1, link(false, false)));
            TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(now + delay_s * 1000, link(false, false)));
        }
        now += delay_s * 1000 + 2000;
    }
}

void test_machine_link_up_and_lost_reconnects_at_once(void) {
    ConnectionMachine machine = connectedMachine();
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(59000, link(kJoined, kHasIp)));

    // The driver reports the loss: no wait, and the reason is known.
    drop(kReasonBeaconTimeout);
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(60000, link(false, false)));
    TEST_ASSERT_FALSE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeChanged());
    TEST_ASSERT_EQUAL_UINT8(kCodeSignalLost, machine.problemCode(60000));

    machine.tick(62000, link(kJoined, kHasIp));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeLinkCameUp());
    TEST_ASSERT_EQUAL_UINT8(0, machine.problemCode(62000));
}

void test_machine_synchronous_error_restarts_next_time(void) {
    ConnectionMachine machine = startedMachine();
    machine.onActionFailed(WifiAction::RESTART, 0);
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.tick(0, link(false, false)));

    // A failing connect() call also leads to a full restart, after a delay.
    machine.onActionFailed(WifiAction::RESTART, 100);
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(5000, link(false, false)));
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.tick(5100, link(false, false)));

    // A failing disconnect() call changes nothing.
    machine.onActionFailed(WifiAction::DISCONNECT, 5200);
    TEST_ASSERT_EQUAL_UINT32(2, machine.failures());
}

void test_machine_an_attempt_nothing_comes_of_ends_at_its_deadline(void) {
    ConnectionMachine machine = startedMachine();
    // The driver never says anything.
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(ConnectionMachine::kAttemptDeadlineMs, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT,
                      machine.tick(ConnectionMachine::kAttemptDeadlineMs + 1, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}

void test_machine_link_check_notices_a_lost_link(void) {
    ConnectionMachine machine = connectedMachine();
    // The driver says nothing, but the link is gone. A moment to be sure.
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(10000, link(false, false)));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_EQUAL(WifiAction::NONE,
                      machine.tick(10000 + ConnectionMachine::kLinkCheckGraceMs - 1, link(false, false)));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT,
                      machine.tick(10000 + ConnectionMachine::kLinkCheckGraceMs, link(false, false)));
    TEST_ASSERT_FALSE(machine.linkUp());
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}

void test_machine_link_check_ignores_a_short_blip(void) {
    ConnectionMachine machine = connectedMachine();
    machine.tick(10000, link(kJoined, !kHasIp));
    machine.tick(11000, link(kJoined, kHasIp));
    machine.tick(20000, link(kJoined, !kHasIp));
    TEST_ASSERT_TRUE(machine.linkUp());
}

// Still with the router, but the address is gone (this is also how a lost
// address shows): leave the router, then connect again.
void test_machine_joined_without_ip_disconnects_then_connects(void) {
    ConnectionMachine machine = connectedMachine();
    machine.tick(10000, link(kJoined, !kHasIp));
    TEST_ASSERT_EQUAL(WifiAction::DISCONNECT, machine.tick(13000, link(kJoined, !kHasIp)));
    TEST_ASSERT_FALSE(machine.linkUp());
    // Our own leaving is not counted by the driver's handler, so it is not
    // another failure.
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(13000, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(14000, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}

void test_machine_comes_up_when_the_link_is_up(void) {
    ConnectionMachine machine = startedMachine();
    machine.tick(500, link(kJoined, !kHasIp));
    TEST_ASSERT_FALSE(machine.linkUp());
    machine.tick(2000, link(kJoined, kHasIp));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeLinkCameUp());
    TEST_ASSERT_FALSE(machine.takeLinkCameUp());
    TEST_ASSERT_TRUE(machine.everConnected());
}

// Also while it waits for a retry: the link is what counts.
void test_machine_comes_up_while_waiting(void) {
    ConnectionMachine machine = startedMachine();
    drop(kReasonNoApFound);
    machine.tick(1000, link(false, false));     // failed, tries again at once
    drop(kReasonNoApFound);
    machine.tick(2000, link(false, false));     // failed, waits 5 s
    machine.tick(3000, link(kJoined, kHasIp));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(7000, link(kJoined, kHasIp)));
}

void test_machine_no_ip_deadline_disconnects(void) {
    ConnectionMachine machine = startedMachine();
    machine.tick(1000, link(kJoined, !kHasIp));
    TEST_ASSERT_EQUAL(WifiAction::NONE,
                      machine.tick(1000 + ConnectionMachine::kNoIpDeadlineMs, link(kJoined, !kHasIp)));
    TEST_ASSERT_EQUAL(WifiAction::DISCONNECT,
                      machine.tick(1001 + ConnectionMachine::kNoIpDeadlineMs, link(kJoined, !kHasIp)));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());

    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(31500, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
}

void test_machine_never_gives_up(void) {
    ConnectionMachine machine = startedMachine();
    uint32_t now = 0;
    for (int i = 0; i < 1000; i++) {
        drop(kReasonNoApFound);
        WifiAction action = machine.tick(now, link(false, false));
        if (action != WifiAction::CONNECT) {
            now += 60000;
            action = machine.tick(now, link(false, false));
        }
        TEST_ASSERT_EQUAL(WifiAction::CONNECT, action);
        now += 1000;
    }
    TEST_ASSERT_EQUAL_UINT32(1000, machine.failures());
    TEST_ASSERT_EQUAL_UINT8(kCodeRouterNotFound, machine.problemCode(now));
}

void test_machine_wrong_password_on_new_settings_shows_setup_needed(void) {
    ConnectionMachine machine = startedMachine(false);
    uint32_t now = 0;
    for (uint32_t i = 0; i < kSettingsProblemAttempts; i++) {
        TEST_ASSERT_NOT_EQUAL(kCodePasswordRejected, machine.problemCode(now));
        drop(kReasonAuthFail);
        machine.tick(now, link(false, false));
        now += 10000;   // stays under kSettingsProblemMs, so the count decides
        machine.tick(now, link(false, false));
    }
    TEST_ASSERT_EQUAL_UINT8(kCodePasswordRejected, machine.problemCode(now));

    // Once these settings work, they are never a settings problem again.
    machine.tick(now, link(kJoined, kHasIp));
    TEST_ASSERT_TRUE(machine.everConnected());
    drop(kReasonAuthFail);
    machine.tick(now + 1, link(false, false));
    for (int i = 0; i < 5; i++) {
        now += 60000;
        machine.tick(now, link(false, false));
        drop(kReasonAuthFail);
        machine.tick(now, link(false, false));
    }
    TEST_ASSERT_NOT_EQUAL(kCodePasswordRejected, machine.problemCode(now));
}

// The setup page's Wi-Fi tests may have failed many times before the normal
// start: those drops are not this connection's.
void test_machine_drops_from_before_the_start_do_not_count(void) {
    drops = 7;
    drop_reason = kReasonAuthFail;
    ConnectionMachine machine;
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.start(0, true, drops));
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(200, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(0, machine.failures());
    TEST_ASSERT_EQUAL_UINT8(0, machine.problemCode(200));

    // A real failure after that still counts.
    drop(kReasonNoApFound);
    machine.tick(3000, link(false, false));
    TEST_ASSERT_EQUAL_UINT32(1, machine.failures());
    TEST_ASSERT_EQUAL_UINT8(kCodeRouterNotFound, machine.problemCode(3000));
}

// A report that comes while waiting belongs to an attempt already counted:
// only its reason is kept.
void test_machine_a_drop_while_waiting_only_updates_the_reason(void) {
    ConnectionMachine machine = startedMachine();
    drop(kReasonNoApFound);
    machine.tick(1000, link(false, false));     // failure 1, tries again at once
    drop(kReasonNoApFound);
    machine.tick(2000, link(false, false));     // failure 2, waits until 7 s
    TEST_ASSERT_EQUAL_UINT32(2, machine.failures());

    drop(kReasonBeaconTimeout);
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(3000, link(false, false)));
    TEST_ASSERT_EQUAL_UINT32(2, machine.failures());
    TEST_ASSERT_EQUAL_UINT8(kReasonBeaconTimeout, machine.lastReason());
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(7000, link(false, false)));
}

void test_machine_rejoin_restarts_without_a_problem(void) {
    ConnectionMachine machine = connectedMachine();
    TEST_ASSERT_EQUAL(WifiAction::RESTART, machine.rejoin(400000));
    TEST_ASSERT_FALSE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeChanged());
    TEST_ASSERT_EQUAL_UINT8(0, machine.problemCode(400000));

    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(401000, link(false, false)));
    machine.tick(403000, link(kJoined, kHasIp));
    TEST_ASSERT_TRUE(machine.linkUp());
    TEST_ASSERT_TRUE(machine.takeLinkCameUp());
}

void test_machine_rejoin_that_fails_retries_as_usual(void) {
    ConnectionMachine machine = connectedMachine();
    machine.rejoin(400000);
    drop(kReasonNoApFound);
    TEST_ASSERT_EQUAL(WifiAction::CONNECT, machine.tick(402000, link(false, false)));
    TEST_ASSERT_EQUAL_UINT8(kCodeRouterNotFound, machine.problemCode(402000));
}

void test_machine_rejoin_does_nothing_while_the_link_is_down(void) {
    ConnectionMachine machine = startedMachine();
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.rejoin(1000));
    TEST_ASSERT_EQUAL(WifiAction::NONE, machine.tick(2000, link(false, false)));
}
