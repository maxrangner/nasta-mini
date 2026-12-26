#include "connection_policy.h"
#include "unity.h"

using namespace policy;

void test_retry_schedule_is_immediate_then_5_10_30_then_60_forever(void)
{
    TEST_ASSERT_EQUAL_UINT32(0, retryDelayMs(1));
    TEST_ASSERT_EQUAL_UINT32(5000, retryDelayMs(2));
    TEST_ASSERT_EQUAL_UINT32(10000, retryDelayMs(3));
    TEST_ASSERT_EQUAL_UINT32(30000, retryDelayMs(4));
    TEST_ASSERT_EQUAL_UINT32(60000, retryDelayMs(5));
    TEST_ASSERT_EQUAL_UINT32(60000, retryDelayMs(500));
    TEST_ASSERT_EQUAL_UINT32(60000, retryDelayMs(0xFFFFFFFFu));
}

void test_wrong_password_on_never_connected_settings_needs_attempts_before_setup_needed(void)
{
    // One rejected attempt is just a Wi-Fi problem, never `!`.
    TEST_ASSERT_EQUAL_UINT8(kCodeWifiFailed, wifiProblemCode(15, false, 1, 1000));
    TEST_ASSERT_EQUAL_UINT8(kCodeWifiFailed, wifiProblemCode(204, false, 2, 20000));
    // After 3 attempts, or a minute, it is a settings problem.
    TEST_ASSERT_EQUAL_UINT8(kCodePasswordRejected, wifiProblemCode(204, false, 3, 20000));
    TEST_ASSERT_EQUAL_UINT8(kCodePasswordRejected, wifiProblemCode(15, false, 2, 60000));
    TEST_ASSERT_EQUAL_UINT8(kCodeNetworkNeverFound, wifiProblemCode(201, false, 5, 1000));
}

void test_settings_that_connected_before_never_show_setup_needed(void)
{
    TEST_ASSERT_EQUAL_UINT8(kCodeWifiFailed, wifiProblemCode(204, true, 50, 3600000));
    TEST_ASSERT_EQUAL_UINT8(kCodeRouterNotFound, wifiProblemCode(201, true, 50, 3600000));
    TEST_ASSERT_EQUAL_UINT8(kCodeSignalLost, wifiProblemCode(200, true, 1, 0));
}

void test_fetch_retry_waits_5_10_then_15_s_and_60_s_after_5_minutes(void)
{
    TEST_ASSERT_EQUAL_UINT32(0, fetchRetryDelayMs(0, 0));
    TEST_ASSERT_EQUAL_UINT32(5000, fetchRetryDelayMs(1, 0));
    TEST_ASSERT_EQUAL_UINT32(10000, fetchRetryDelayMs(2, 5000));
    TEST_ASSERT_EQUAL_UINT32(15000, fetchRetryDelayMs(3, 15000));
    TEST_ASSERT_EQUAL_UINT32(15000, fetchRetryDelayMs(4, 30000));
    TEST_ASSERT_EQUAL_UINT32(15000, fetchRetryDelayMs(20, kFastRetryMs - 1));
    TEST_ASSERT_EQUAL_UINT32(60000, fetchRetryDelayMs(20, kFastRetryMs));
    TEST_ASSERT_EQUAL_UINT32(60000, fetchRetryDelayMs(0xFFFFFFFFu, 0xFFFFFFFFu));
}

void test_rejoin_after_5_minutes_without_sl_then_every_10(void)
{
    const uint32_t start = 0xFFFFFF00u;     // the clock wraps during the outage
    RejoinTimer timer;
    TEST_ASSERT_FALSE(timer.due(start));

    timer.notReached(start);
    timer.notReached(start + 60000);        // later failures don't move the start
    TEST_ASSERT_FALSE(timer.due(start + RejoinTimer::kFirstMs - 1));
    TEST_ASSERT_TRUE(timer.due(start + RejoinTimer::kFirstMs));
    TEST_ASSERT_EQUAL_UINT32(300000, timer.unreachedMs(start + 300000));

    timer.rejoined(start + 300000);
    timer.notReached(start + 310000);
    TEST_ASSERT_FALSE(timer.due(start + 300000 + RejoinTimer::kAgainMs - 1));
    TEST_ASSERT_TRUE(timer.due(start + 300000 + RejoinTimer::kAgainMs));
    TEST_ASSERT_EQUAL_UINT32(900000, timer.unreachedMs(start + 900000));
}

void test_rejoin_starts_over_when_sl_answers(void)
{
    RejoinTimer timer;
    timer.notReached(1000);
    timer.rejoined(301000);
    timer.reached();
    TEST_ASSERT_FALSE(timer.due(5000000));

    timer.notReached(5000000);
    TEST_ASSERT_FALSE(timer.due(5000000 + RejoinTimer::kFirstMs - 1));
    TEST_ASSERT_TRUE(timer.due(5000000 + RejoinTimer::kFirstMs));
}

void test_fetch_problem_codes(void)
{
    using eventlog::FetchError;
    TEST_ASSERT_EQUAL_UINT8(kCodeDnsFailed, fetchProblemCode(FetchError::CONNECT, 0, true, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeCantConnect, fetchProblemCode(FetchError::CONNECT, 0, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeTimeout, fetchProblemCode(FetchError::TIMEOUT, 200, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeTimeout, fetchProblemCode(FetchError::HEADERS, 0, false, true));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlBadData, fetchProblemCode(FetchError::HEADERS, 200, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlTooManyRequests, fetchProblemCode(FetchError::HTTP_STATUS, 429, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlServerError, fetchProblemCode(FetchError::HTTP_STATUS, 503, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlBadData, fetchProblemCode(FetchError::BAD_JSON, 200, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlBadData, fetchProblemCode(FetchError::BAD_GZIP, 200, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlBadData, fetchProblemCode(FetchError::EMPTY_LIST, 200, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeSlTooLarge, fetchProblemCode(FetchError::TOO_LARGE, 200, false, false));
    TEST_ASSERT_EQUAL_UINT8(kCodeOutOfMemory, fetchProblemCode(FetchError::NO_BUFFER, 0, false, false));
    TEST_ASSERT_TRUE(isStopRejectedStatus(404));
    TEST_ASSERT_TRUE(isStopRejectedStatus(400));
    TEST_ASSERT_FALSE(isStopRejectedStatus(429));
}

void test_problem_areas_follow_code_ranges(void)
{
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::NONE, (int)areaForCode(0));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::WIFI, (int)areaForCode(kCodeRouterNotFound));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::DATA, (int)areaForCode(kCodeDnsFailed));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::DATA, (int)areaForCode(kCodeSlBadData));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::SETUP_NEEDED, (int)areaForCode(kCodePasswordRejected));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::SETUP_NEEDED, (int)areaForCode(kCodeStopNotFound));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::SETUP_NEEDED, (int)areaForCode(kCodeRepeatedRestarts));
    TEST_ASSERT_EQUAL_INT((int)ProblemArea::DEVICE, (int)areaForCode(kCodeOutOfMemory));
}

void test_settings_hash_tells_settings_apart_and_is_never_zero(void)
{
    uint32_t a = settingsHash("Home", "secret");
    TEST_ASSERT_NOT_EQUAL(0, a);
    TEST_ASSERT_EQUAL_UINT32(a, settingsHash("Home", "secret"));
    TEST_ASSERT_NOT_EQUAL(a, settingsHash("Home", "secret2"));
    TEST_ASSERT_NOT_EQUAL(a, settingsHash("Homes", "ecret"));
    TEST_ASSERT_NOT_EQUAL(0, settingsHash(nullptr, nullptr));
}

void test_wifi_test_outcome_names_the_problem(void) {
    TEST_ASSERT_EQUAL(WifiTestOutcome::WRONG_PASSWORD, wifiTestOutcome(15));
    TEST_ASSERT_EQUAL(WifiTestOutcome::WRONG_PASSWORD, wifiTestOutcome(202));
    TEST_ASSERT_EQUAL(WifiTestOutcome::WRONG_PASSWORD, wifiTestOutcome(204));
    TEST_ASSERT_EQUAL(WifiTestOutcome::NOT_FOUND, wifiTestOutcome(201));
    TEST_ASSERT_EQUAL(WifiTestOutcome::NOT_FOUND, wifiTestOutcome(211));
    TEST_ASSERT_EQUAL(WifiTestOutcome::NO_ANSWER, wifiTestOutcome(200));
    TEST_ASSERT_EQUAL(WifiTestOutcome::NO_ANSWER, wifiTestOutcome(0));
}

void test_fetch_fail_recorded_when_it_starts_or_changes(void)
{
    eventlog::FetchFailPayload last {};
    last.error = static_cast<uint8_t>(eventlog::FetchError::CONNECT);
    last.esp_err = -1;
    eventlog::FetchFailPayload now = last;

    // The first failure always, then the same failure never again.
    now.failures = 1;
    TEST_ASSERT_TRUE(fetchFailIsNew(last, now, false));
    now.failures = 7;
    now.free_internal = 12345;
    TEST_ASSERT_FALSE(fetchFailIsNew(last, now, true));

    // A different error, status or esp_err is a new record.
    now.error = static_cast<uint8_t>(eventlog::FetchError::TIMEOUT);
    TEST_ASSERT_TRUE(fetchFailIsNew(last, now, true));
    now = last;
    now.http_status = 503;
    TEST_ASSERT_TRUE(fetchFailIsNew(last, now, true));
    now = last;
    now.esp_err = -2;
    TEST_ASSERT_TRUE(fetchFailIsNew(last, now, true));

    // A body appearing is new; a body of another size is not.
    now = last;
    now.body_size = 900;
    TEST_ASSERT_TRUE(fetchFailIsNew(last, now, true));
    last.body_size = 900;
    now.body_size = 1200;
    TEST_ASSERT_FALSE(fetchFailIsNew(last, now, true));
}

void test_single_429_gets_its_own_small_record(void)
{
    eventlog::FetchFailPayload refused {};
    refused.error = static_cast<uint8_t>(eventlog::FetchError::HTTP_STATUS);
    refused.http_status = 429;
    refused.failures = 1;

    // One refused fetch: a FETCH_REFUSED record, not a FETCH_FAIL.
    TEST_ASSERT_TRUE(isSingleRefusal(refused));
    TEST_ASSERT_FALSE(fetchFailIsNew(refused, refused, false));

    // Two in a row are recorded, also when an earlier run ended with the same error.
    eventlog::FetchFailPayload second = refused;
    second.failures = 2;
    TEST_ASSERT_FALSE(isSingleRefusal(second));
    TEST_ASSERT_TRUE(fetchFailIsNew(refused, second, false));
    TEST_ASSERT_FALSE(fetchFailIsNew(refused, second, true));

    // Any other single failure is recorded, also when it was seen before.
    eventlog::FetchFailPayload server_error = refused;
    server_error.http_status = 500;
    TEST_ASSERT_FALSE(isSingleRefusal(server_error));
    TEST_ASSERT_TRUE(fetchFailIsNew(server_error, server_error, false));

    // A 429 in the middle of another problem is a change, so it's recorded.
    refused.failures = 3;
    TEST_ASSERT_TRUE(fetchFailIsNew(server_error, refused, true));
}
