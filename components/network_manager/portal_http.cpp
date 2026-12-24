#include "portal_http.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

namespace portal {

void formatSetupSsid(uint16_t suffix, char* out, size_t out_len) {
    snprintf(out, out_len, "Nasta Mini %04X %s", suffix, "http://4.3.2.1");
}

uint32_t randomBelow(uint32_t bound, uint32_t (*next_random)(void)) {
    if (bound <= 1) {
        return 0;
    }
    // Values at or above the largest multiple of bound would make the low
    // results more likely; draw again instead.
    const uint32_t limit = UINT32_MAX - (UINT32_MAX % bound);
    uint32_t value;
    do {
        value = next_random();
    } while (value >= limit);
    return value % bound;
}

const char* const kCaptiveProbePaths[] = {
    "/generate_204",               // Android, Chrome
    "/gen_204",
    "/hotspot-detect.html",        // Apple
    "/library/test/success.html",
    "/connecttest.txt",            // Windows
    "/ncsi.txt",
    "/redirect",
    "/canonical.html",             // Firefox
    "/success.txt",
};
const size_t kCaptiveProbeCount = sizeof(kCaptiveProbePaths) / sizeof(kCaptiveProbePaths[0]);

bool isCaptiveProbePath(const char* uri) {
    if (uri == nullptr) {
        return false;
    }
    size_t length = strcspn(uri, "?");
    for (size_t i = 0; i < kCaptiveProbeCount; i++) {
        const char* probe = kCaptiveProbePaths[i];
        if (strlen(probe) == length && strncmp(uri, probe, length) == 0) {
            return true;
        }
    }
    return false;
}

bool isSetupHost(const char* host) {
    if (host == nullptr || host[0] == '\0') {
        return true;
    }
    size_t length = strcspn(host, ":");   // ignore a port
    return length == strlen(kSetupHost) && strncasecmp(host, kSetupHost, length) == 0;
}

bool isInSetupSubnet(const uint8_t ip[4]) {
    return ip[0] == kSetupIp[0] && ip[1] == kSetupIp[1] && ip[2] == kSetupIp[2];
}

const char* redirectBody() {
    return "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
           "<meta http-equiv=\"refresh\" content=\"0;url=http://4.3.2.1/\">"
           "<title>Nasta Mini</title></head>"
           "<body><a href=\"http://4.3.2.1/\">Open Nasta Mini setup</a></body></html>";
}

static size_t skipDnsQuestionName(const uint8_t* packet, size_t packet_length, size_t offset) {
    while (offset < packet_length) {
        uint8_t label_length = packet[offset];
        if (label_length == 0) {
            return offset + 1;
        }

        if ((label_length & 0xc0) != 0 || offset + label_length >= packet_length) {
            return 0;
        }

        offset += label_length + 1;
    }

    return 0;
}

int buildDnsResponse(uint8_t* packet, int packet_length, const uint8_t ip[4]) {
    if (packet == nullptr || packet_length < 12 || packet_length > static_cast<int>(kMaxDnsPacketSize)) {
        return -1;
    }

    // Only standard queries; never answer an answer.
    if ((packet[2] & 0x80) != 0 || (packet[2] & 0x78) != 0) {
        return -1;
    }

    uint16_t question_count = static_cast<uint16_t>((packet[4] << 8) | packet[5]);
    if (question_count == 0) {
        return -1;
    }

    size_t name_end = skipDnsQuestionName(packet, static_cast<size_t>(packet_length), 12);
    if (name_end == 0 || name_end + 4 > static_cast<size_t>(packet_length)) {
        return -1;
    }

    uint16_t query_type = static_cast<uint16_t>((packet[name_end] << 8) | packet[name_end + 1]);
    uint16_t query_class = static_cast<uint16_t>((packet[name_end + 2] << 8) | packet[name_end + 3]);

    packet[2] |= 0x84;      // response, authoritative
    packet[3] = 0x00;
    packet[4] = 0x00;
    packet[5] = 0x01;       // the first question only
    packet[8] = 0x00;
    packet[9] = 0x00;
    packet[10] = 0x00;
    packet[11] = 0x00;

    if (query_type != 1 || query_class != 1) {
        // Not an IPv4 address query: no answer, so the phone falls back to A.
        packet[6] = 0x00;
        packet[7] = 0x00;
        return static_cast<int>(name_end + 4);
    }

    size_t response_length = name_end + 4;
    if (response_length + 16 > kMaxDnsPacketSize) {
        return -1;
    }

    packet[6] = 0x00;
    packet[7] = 0x01;

    static const uint8_t kAnswerHeader[] = {
        0xc0, 0x0c,             // name: the question's
        0x00, 0x01,             // type A
        0x00, 0x01,             // class IN
        0x00, 0x00, 0x00, 0x00, // TTL 0: don't cache
        0x00, 0x04,             // 4 bytes of address
    };
    memcpy(packet + response_length, kAnswerHeader, sizeof(kAnswerHeader));
    response_length += sizeof(kAnswerHeader);
    memcpy(packet + response_length, ip, 4);
    response_length += 4;

    return static_cast<int>(response_length);
}

}  // namespace portal
