#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "app_context.h"
#include "button_driver.h"
#include "display.h"
#include "message_types.h"
#include "screen_policy.h"

class SystemManager {
    static constexpr uint32_t kMainButtonPin_ = 3;
    static constexpr bool kMainButtonHasPullup_ = true;
    static constexpr uint16_t kButtonDebounceMs_ = 50;
    static constexpr uint16_t kButtonShortPressMaxMs_ = 500;
    static constexpr uint16_t kButtonLongPressMs_ = 3000;
    static constexpr BaseType_t kTaskCore_ = 0;
    static constexpr uint32_t kUpdateInterval_ = 100;
    static constexpr uint32_t kSetupTimeoutMs_ = 10 * 60 * 1000;
    static constexpr uint32_t kLeaveSetupDelayMs_ = 2000;   // after saving, so the page can confirm

    TaskHandle_t task_system_manager_ = nullptr;
    QueueHandle_t system_in_queue_ = nullptr;
    QueueHandle_t network_in_queue_ = nullptr;
    Display* display_ = nullptr;
    button_t main_button_ {};
    DeviceSettings settings_ {};
    NetworkState network_state_ {};
    uint8_t selected_direction_ = 1;

    // Error display (ERROR_DISPLAY.md).
    screen::ScreenMachine screen_machine_ {};
    screen::Screen screen_ {};
    TickType_t mode_start_tick_ = 0;    // problem age before the first fetch counts from here
    bool repeated_crashes_ = false;     // `!` 53
    uint8_t local_problem_code_ = 0;    // 52 when saving settings failed

    TickType_t setup_started_tick_ = 0;
    char setup_code_[kSetupCodeLength + 1] = {};   // RAM only, never logged
    bool leave_setup_pending_ = false;
    TickType_t leave_setup_tick_ = 0;
    // Brightness and rotation tried on the setup page (rolled back unless saved).
    bool preview_active_ = false;
    DisplayBrightness preview_brightness_ = kDefaultDisplayBrightness;
    bool preview_rotate_180_ = false;

    // Long-press fill.
    bool button_down_ = false;
    TickType_t button_down_tick_ = 0;
    uint8_t hold_rows_ = 0;

    // A mode request the full queue refused; retried every loop.
    bool command_pending_ = false;
    NetworkCommandType pending_command_ = NetworkCommandType::START_NORMAL_MODE;

    friend struct SystemManagerHostTestAccess;
public:
    SystemManager(Queues* queues, Display* display);
    void init();
private:
    static void systemTask(void* pvParameters);
    static void handleButtonCallback(button_event_t event, uint8_t gpio_num, void* user_data);
    void startRuntime();
    void handleSystemEvent(const SystemEvent& system_event);
    void handleNetworkState(const NetworkState& network_state);
    void handleSetupCode(const char* code);
    void handleSetupLockout();
    void handleShortPress();
    void handleToggleDirection();
    void handleForceSetup();
    void startNormalMode();
    void sendModeRequest(NetworkCommandType command_type);
    void retryPendingRequest();
    void checkSetupTimeout(TickType_t now);
    void updateScreen(TickType_t now);
    void handleSetupConfig(const SetupConfig& setup_config, uint32_t request_id);
    void sendSaveResult(uint32_t request_id, bool ok);
    void checkLeaveSetup(TickType_t now);
    bool saveSetupConfig(const SetupConfig& setup_config);
    bool requestMode(NetworkCommandType command_type);
    void setScreen(const screen::Screen& new_screen);
    bool hasSelectedDeparture() const;
    DisplayState buildDisplayState() const;
};
