#include "unity.h"
#include "portal_http.h"

#include <string.h>

using namespace portal;

void test_portal_setup_ssid_fits_and_carries_the_address(void) {
    char ssid[33];
    formatSetupSsid(0xA1F0, ssid, sizeof(ssid));
    TEST_ASSERT_EQUAL_STRING("Nasta Mini A1F0 http://4.3.2.1", ssid);
    formatSetupSsid(0x0005, ssid, sizeof(ssid));
    TEST_ASSERT_EQUAL_STRING("Nasta Mini 0005 http://4.3.2.1", ssid);
    TEST_ASSERT_TRUE(strlen(ssid) <= 32);
}

static uint32_t s_sequence[4];
static int s_sequence_pos;
static uint32_t nextFromSequence(void) {
    return s_sequence[s_sequence_pos++];
}

void test_portal_random_below_rejects_biased_values(void) {
    // bound 10: values from 4294967290 up are rejected.
    s_sequence[0] = 4294967295u;
    s_sequence[1] = 4294967290u;
    s_sequence[2] = 4294967289u;
    s_sequence_pos = 0;
    TEST_ASSERT_EQUAL_UINT32(9, randomBelow(10, nextFromSequence));
    TEST_ASSERT_EQUAL_INT(3, s_sequence_pos);

    s_sequence[0] = 12345;
    s_sequence_pos = 0;
    TEST_ASSERT_EQUAL_UINT32(12345 % 0x10000, randomBelow(0x10000, nextFromSequence));
    TEST_ASSERT_EQUAL_UINT32(0, randomBelow(1, nextFromSequence));
}

void test_portal_probe_paths(void) {
    TEST_ASSERT_TRUE(isCaptiveProbePath("/generate_204"));
    TEST_ASSERT_TRUE(isCaptiveProbePath("/hotspot-detect.html"));
    TEST_ASSERT_TRUE(isCaptiveProbePath("/connecttest.txt"));
    TEST_ASSERT_TRUE(isCaptiveProbePath("/success.txt?ipv4"));
    TEST_ASSERT_FALSE(isCaptiveProbePath("/"));
    TEST_ASSERT_FALSE(isCaptiveProbePath("/generate_2045"));
    TEST_ASSERT_FALSE(isCaptiveProbePath(nullptr));
    TEST_ASSERT_TRUE(kCaptiveProbeCount >= 9);
}

void test_portal_host_and_subnet_checks(void) {
    TEST_ASSERT_TRUE(isSetupHost("4.3.2.1"));
    TEST_ASSERT_TRUE(isSetupHost("4.3.2.1:80"));
    TEST_ASSERT_TRUE(isSetupHost(""));
    TEST_ASSERT_TRUE(isSetupHost(nullptr));
    TEST_ASSERT_FALSE(isSetupHost("captive.apple.com"));
    TEST_ASSERT_FALSE(isSetupHost("4.3.2.10"));
    TEST_ASSERT_FALSE(isSetupHost("evil.4.3.2.1"));

    const uint8_t phone[4] = { 4, 3, 2, 2 };
    const uint8_t home[4] = { 192, 168, 1, 20 };
    TEST_ASSERT_TRUE(isInSetupSubnet(phone));
    TEST_ASSERT_FALSE(isInSetupSubnet(home));
}

void test_portal_redirect_body_points_at_the_setup_page(void) {
    TEST_ASSERT_NOT_NULL(strstr(redirectBody(), "http://4.3.2.1/"));
}

// A query for "a.se", type A, class IN.
static int makeQuery(uint8_t* packet, uint16_t type) {
    const uint8_t query[] = {
        0x12, 0x34, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 'a', 0x02, 's', 'e', 0x00,
        static_cast<uint8_t>(type >> 8), static_cast<uint8_t>(type), 0x00, 0x01,
    };
    memset(packet, 0, kMaxDnsPacketSize);
    memcpy(packet, query, sizeof(query));
    return static_cast<int>(sizeof(query));
}

void test_portal_dns_answers_a_queries_with_the_setup_address(void) {
    uint8_t packet[kMaxDnsPacketSize];
    int length = makeQuery(packet, 1);
    int answer = buildDnsResponse(packet, length, kSetupIp);
    TEST_ASSERT_EQUAL_INT(length + 16, answer);
    TEST_ASSERT_EQUAL_HEX8(0x12, packet[0]);
    TEST_ASSERT_TRUE((packet[2] & 0x80) != 0);
    TEST_ASSERT_EQUAL_UINT8(1, packet[7]);              // one answer
    TEST_ASSERT_EQUAL_MEMORY(kSetupIp, packet + answer - 4, 4);

    // AAAA: an empty answer.
    length = makeQuery(packet, 28);
    TEST_ASSERT_EQUAL_INT(length, buildDnsResponse(packet, length, kSetupIp));
    TEST_ASSERT_EQUAL_UINT8(0, packet[7]);

    // A response is never answered.
    length = makeQuery(packet, 1);
    packet[2] |= 0x80;
    TEST_ASSERT_EQUAL_INT(-1, buildDnsResponse(packet, length, kSetupIp));

    // Too short, or a name running past the end.
    TEST_ASSERT_EQUAL_INT(-1, buildDnsResponse(packet, 11, kSetupIp));
    length = makeQuery(packet, 1);
    packet[12] = 60;
    TEST_ASSERT_EQUAL_INT(-1, buildDnsResponse(packet, length, kSetupIp));
}

// Random packets never make the builder write past the buffer or report a
// length past it. Bytes past the buffer are watched with a guard area.
void test_portal_dns_fuzz(void) {
    static uint8_t buffer[kMaxDnsPacketSize + 64];
    uint32_t seed = 12345;
    for (int round = 0; round < 20000; round++) {
        int length = 0;
        seed = seed * 1103515245u + 12345u;
        length = static_cast<int>((seed >> 8) % (kMaxDnsPacketSize + 1));
        for (size_t i = 0; i < sizeof(buffer); i++) {
            seed = seed * 1103515245u + 12345u;
            buffer[i] = i < kMaxDnsPacketSize ? static_cast<uint8_t>(seed >> 16) : 0xAA;
        }
        // Make a valid-looking header half of the time, so the name paths run.
        if (round % 2 == 0 && length >= 12) {
            buffer[2] = 0x01;
            buffer[4] = 0x00;
            buffer[5] = 0x01;
        }
        int answer = buildDnsResponse(buffer, length, kSetupIp);
        TEST_ASSERT_TRUE(answer <= static_cast<int>(kMaxDnsPacketSize));
        for (size_t i = kMaxDnsPacketSize; i < sizeof(buffer); i++) {
            TEST_ASSERT_EQUAL_HEX8(0xAA, buffer[i]);
        }
    }
}
