#pragma once

#include <stddef.h>
#include <stdint.h>

// Pure helpers for the setup portal (host-tested): the setup network's
// address and name, captive-portal probes, redirects and the DNS answer.
namespace portal {

// A public-looking address: some Samsung phones don't open the page on
// 192.168.x.x (WLED uses the same). Numbers, not a name: phones sometimes
// send typed names to the internet instead of to the box.
static constexpr uint8_t kSetupIp[4] = { 4, 3, 2, 1 };
static constexpr const char* kSetupHost = "4.3.2.1";
static constexpr const char* kSetupUrl = "http://4.3.2.1/";
static constexpr size_t kMaxDnsPacketSize = 512;

// "Nasta Mini XXXX http://4.3.2.1": XXXX is new at every setup, so phones
// never rejoin by themselves. out needs 33 bytes (SSID max is 32).
void formatSetupSsid(uint16_t suffix, char* out, size_t out_len);

// A uniformly random value below bound (rejection sampling, no modulo bias).
uint32_t randomBelow(uint32_t bound, uint32_t (*next_random)(void));

// URLs phones and computers request to detect a captive portal.
extern const char* const kCaptiveProbePaths[];
extern const size_t kCaptiveProbeCount;
bool isCaptiveProbePath(const char* uri);

// True when the request's Host header names the box (or is missing).
bool isSetupHost(const char* host);

// True for an IPv4 address (network byte order bytes) in the setup subnet.
bool isInSetupSubnet(const uint8_t ip[4]);

// The body sent with every redirect to the setup page.
const char* redirectBody();

// Turns the DNS query in packet (packet_length bytes, buffer of
// kMaxDnsPacketSize) into an answer pointing every A query at ip.
// Returns the answer length, or -1 to drop the packet.
int buildDnsResponse(uint8_t* packet, int packet_length, const uint8_t ip[4]);

}  // namespace portal
