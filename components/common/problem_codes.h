#pragma once

#include <stdint.h>

// Problem codes shown on the display and in the log (ERROR_DISPLAY.md):
// 1x Wi-Fi, 2x internet, 3x SL, 4x settings, 5x device.
namespace policy {

static constexpr uint8_t kCodeRouterNotFound = 11;
static constexpr uint8_t kCodeSignalLost = 12;
static constexpr uint8_t kCodeWifiFailed = 13;
static constexpr uint8_t kCodeDnsFailed = 21;
static constexpr uint8_t kCodeCantConnect = 22;
static constexpr uint8_t kCodeTimeout = 23;
static constexpr uint8_t kCodeSlServerError = 31;
static constexpr uint8_t kCodeSlTooManyRequests = 32;
static constexpr uint8_t kCodeSlBadData = 33;
static constexpr uint8_t kCodeSlTooLarge = 34;
static constexpr uint8_t kCodePasswordRejected = 41;
static constexpr uint8_t kCodeNetworkNeverFound = 42;
static constexpr uint8_t kCodeStopNotFound = 43;
static constexpr uint8_t kCodeOutOfMemory = 51;
static constexpr uint8_t kCodeStorageFailure = 52;
static constexpr uint8_t kCodeRepeatedRestarts = 53;

}  // namespace policy
