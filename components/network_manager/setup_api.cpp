#include "setup_api.h"

#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace setupapi {

void formatSetupCode(uint32_t code, char out[9]) {
    snprintf(out, 9, "%08lu", static_cast<unsigned long>(code % 100000000u));
}

void formatToken(const uint8_t bytes[kTokenBytes], char out[kTokenLength + 1]) {
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < kTokenBytes; i++) {
        out[i * 2] = kHex[bytes[i] >> 4];
        out[i * 2 + 1] = kHex[bytes[i] & 0x0f];
    }
    out[kTokenLength] = '\0';
}

bool tokenMatches(const char* expected, const char* given) {
    if (expected == nullptr || given == nullptr || expected[0] == '\0') {
        return false;
    }
    size_t length = strlen(expected);
    if (strlen(given) != length) {
        return false;
    }
    uint8_t difference = 0;
    for (size_t i = 0; i < length; i++) {
        difference |= static_cast<uint8_t>(expected[i] ^ given[i]);
    }
    return difference == 0;
}

bool isAllowedOrigin(const char* origin) {
    if (origin == nullptr || origin[0] == '\0') {
        return true;
    }
    return strcmp(origin, "http://4.3.2.1") == 0;
}

static int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool formValue(const char* body, const char* key, char* out, size_t out_len) {
    if (body == nullptr || key == nullptr || out == nullptr || out_len == 0) {
        return false;
    }
    size_t key_length = strlen(key);
    const char* pair = body;

    while (*pair != '\0') {
        const char* pair_end = strchr(pair, '&');
        if (pair_end == nullptr) {
            pair_end = pair + strlen(pair);
        }

        if (static_cast<size_t>(pair_end - pair) > key_length &&
            strncmp(pair, key, key_length) == 0 && pair[key_length] == '=') {
            size_t written = 0;
            for (const char* c = pair + key_length + 1; c < pair_end; c++) {
                char decoded = *c;
                if (*c == '+') {
                    decoded = ' ';
                }
                else if (*c == '%') {
                    if (pair_end - c < 3) {
                        return false;
                    }
                    int high = hexValue(c[1]);
                    int low = hexValue(c[2]);
                    if (high < 0 || low < 0) {
                        return false;
                    }
                    decoded = static_cast<char>((high << 4) | low);
                    c += 2;
                }
                if (decoded == '\0' || written + 1 >= out_len) {
                    return false;
                }
                out[written++] = decoded;
            }
            out[written] = '\0';
            return true;
        }
        else if (static_cast<size_t>(pair_end - pair) == key_length &&
                 strncmp(pair, key, key_length) == 0) {
            out[0] = '\0';      // "key" with no '='
            return true;
        }

        pair = *pair_end == '&' ? pair_end + 1 : pair_end;
    }
    return false;
}

static bool parseNumber(const char* text, unsigned long max, unsigned long* out) {
    if (text[0] < '0' || text[0] > '9') {
        return false;
    }
    char* end = nullptr;
    unsigned long value = strtoul(text, &end, 10);
    if (*end != '\0' || value > max) {
        return false;
    }
    *out = value;
    return true;
}

bool parseSetupForm(const char* body, DeviceSettings* out) {
    if (body == nullptr || out == nullptr) {
        return false;
    }

    DeviceSettings config {};
    char site_id[16] = {};
    char direction[4] = {};
    char walk_time[4] = {};
    char brightness[8] = {};
    char arrows[10] = {};
    char rotate[10] = {};
    char night[4] = {};
    char transport[16] = {};

    if (!formValue(body, "ssid", config.wifi.ssid, sizeof(config.wifi.ssid)) ||
        !formValue(body, "site_id", site_id, sizeof(site_id)) ||
        !formValue(body, "direction", direction, sizeof(direction)) ||
        !formValue(body, "walk_time", walk_time, sizeof(walk_time)) ||
        !formValue(body, "brightness", brightness, sizeof(brightness)) ||
        !formValue(body, "arrow_direction", arrows, sizeof(arrows)) ||
        !formValue(body, "rotate_display", rotate, sizeof(rotate)) ||
        !formValue(body, "night_mode", night, sizeof(night))) {
        return false;
    }

    // Optional: an empty or missing password keeps the saved one (settings.h).
    if (!formValue(body, "password", config.wifi.password, sizeof(config.wifi.password))) {
        config.wifi.password[0] = '\0';
    }
    if (!formValue(body, "transport", transport, sizeof(transport))) {
        transport[0] = '\0';
    }

    unsigned long number = 0;
    if (!parseNumber(site_id, 0xFFFFFFFFul, &number)) {
        return false;
    }
    config.site.site_id = static_cast<uint32_t>(number);
    config.site.transport_filter = toTransportMode(transport);

    if (!parseNumber(direction, 2, &number)) {
        return false;
    }
    config.startup_direction = static_cast<uint8_t>(number);

    if (!parseNumber(walk_time, 255, &number)) {
        return false;
    }
    config.walk_time_minutes = static_cast<uint8_t>(number);

    if (strcmp(brightness, "low") == 0) {
        config.brightness = DisplayBrightness::LOW;
    } else if (strcmp(brightness, "high") == 0) {
        config.brightness = DisplayBrightness::HIGH;
    } else {
        return false;
    }

    if (strcmp(arrows, "normal") == 0) {
        config.flip_direction_arrows = false;
    } else if (strcmp(arrows, "flipped") == 0) {
        config.flip_direction_arrows = true;
    } else {
        return false;
    }

    if (strcmp(rotate, "normal") == 0) {
        config.rotate_display_180 = false;
    } else if (strcmp(rotate, "rotated") == 0) {
        config.rotate_display_180 = true;
    } else {
        return false;
    }

    if (strcmp(night, "on") == 0) {
        config.night_mode = true;
    } else if (strcmp(night, "off") == 0) {
        config.night_mode = false;
    } else {
        return false;
    }

    if (!isValidSetupConfig(config)) {
        return false;
    }
    *out = config;
    return true;
}

bool jsonEscape(const char* value, char* out, size_t out_len) {
    if (value == nullptr || out == nullptr || out_len == 0) {
        return false;
    }
    size_t written = 0;
    for (const unsigned char* c = reinterpret_cast<const unsigned char*>(value); *c != '\0'; c++) {
        char buffer[7];
        const char* piece = buffer;
        if (*c == '"') {
            piece = "\\\"";
        } else if (*c == '\\') {
            piece = "\\\\";
        } else if (*c < 0x20 || *c == '<' || *c == '>' || *c == '&') {
            // Control characters, and the HTML ones so the value is safe anywhere.
            snprintf(buffer, sizeof(buffer), "\\u%04x", *c);
        } else {
            buffer[0] = static_cast<char>(*c);
            buffer[1] = '\0';
        }
        size_t length = strlen(piece);
        if (written + length + 1 > out_len) {
            return false;
        }
        memcpy(out + written, piece, length);
        written += length;
    }
    out[written] = '\0';
    return true;
}

const char* transportValue(TransportMode transport_mode) {
    switch (transport_mode) {
        case TransportMode::METRO: return "METRO";
        case TransportMode::TRAIN: return "TRAIN";
        case TransportMode::BUS:   return "BUS";
        case TransportMode::TRAM:  return "TRAM";
        default:                   return "";
    }
}

}  // namespace setupapi
