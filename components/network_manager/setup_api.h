#pragma once

#include <stddef.h>
#include <stdint.h>
#include "settings.h"

// Pure helpers for the setup page's API (host-tested and fuzzed).
namespace setupapi {

static constexpr size_t kTokenBytes = 16;
static constexpr size_t kTokenLength = kTokenBytes * 2;

// The setup network's password: 8 digits, leading zeros kept.
void formatSetupCode(uint32_t code, char out[9]);

void formatToken(const uint8_t bytes[kTokenBytes], char out[kTokenLength + 1]);

// Constant-time compare; an empty expected token never matches.
bool tokenMatches(const char* expected, const char* given);

// A missing Origin is fine (same-origin GETs); otherwise it must be the box.
bool isAllowedOrigin(const char* origin);

// The url-decoded value of key in an application/x-www-form-urlencoded
// body. False if the key is missing, the value doesn't fit or is malformed.
bool formValue(const char* body, const char* key, char* out, size_t out_len);

// The settings form. False if anything is missing or out of range.
bool parseSetupForm(const char* body, DeviceSettings* out);

// value escaped for a JSON string. False if it doesn't fit.
bool jsonEscape(const char* value, char* out, size_t out_len);

// The form value for a transport filter ("" = any).
const char* transportValue(TransportMode transport_mode);

}  // namespace setupapi
