#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "app_context.h"
#include "button_driver.h"
#include "countdown.h"
#include "log_record.h"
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
    static constexpr uint32_t kFrameMs_ = 20;       // the display is drawn this often
    static constexpr bool kRippleOnPress_ = false;  // off for now: the arrow and the hold fill answer a press
    static constexpr uint32_t kSetupTimeoutMs_ = 10 * 60 * 1000;
    static constexpr uint32_t kLeaveSetupDelayMs_ = 2000;   // after saving, so the page can confirm

    TaskHandle_t task_system_manager_ = nullptr;
    QueueHandle_t system_in_queue_ = nullptr;
    QueueHandle_t network_in_queue_ = nullptr;
    QueueHandle_t network_state_box_ = nullptr;
    QueueHandle_t mode_request_box_ = nullptr;
    Display* display_ = nullptr;
    button_t main_button_ {};
    DeviceSettings settings_ {};
    NetworkState network_state_ {};
    uint32_t mode_id_ = 0;              // the last mode request; older network states are dropped
    uint8_t selected_direction_ = 1;

    // Error display (ERROR_DISPLAY.md).
    screen::ScreenMachine screen_machine_ {};
    screen::Screen screen_ {};
    TickType_t mode_start_tick_ = 0;    // problem age before the first fetch counts from here
    bool repeated_crashes_ = false;     // `!` 53
    bool restarts_saved_ = false;       // the setup page explains 53, for as long as `!` 53 can show
    uint8_t local_problem_code_ = 0;    // 52 when saving settings failed

    TickType_t setup_started_tick_ = 0;
    bool leave_setup_pending_ = false;
    TickType_t leave_setup_tick_ = 0;
    // Brightness and rotation tried on the setup page (rolled back unless saved).
    bool preview_active_ = false;
    DisplayBrightness preview_brightness_ = kDefaultDisplayBrightness;
    bool preview_rotate_180_ = false;

    // The device's numbers against SL's own texts, for the log.
    static constexpr uint32_t kTallyIntervalMs_ = 60 * 60 * 1000;
    eventlog::CountdownTallyPayload tally_ {};
    TickType_t tally_started_tick_ = 0;
    struct RecordedDiff {
        uint64_t journey_id = 0;
        uint16_t line = 0;
        int16_t minutes_apart = 0;
    };
    RecordedDiff recorded_diffs_[kMaxDepartureDirections][kMaxDeparturesPerDirection] {};

    bool night_ = false;        // the display has its night look

    // Long-press fill.
    bool button_down_ = false;
    TickType_t button_down_tick_ = 0;
    uint8_t hold_rows_ = 0;

    friend struct SystemManagerHostTestAccess;
public:
    SystemManager(Queues* queues, Display* display);
    void init();
private:
    static void systemTask(void* pvParameters);
    static void handleButtonCallback(button_event_t event, uint8_t gpio_num, void* user_data);
    void startRuntime();
    void handleSystemEvent(const SystemEvent& system_event);
    void readNetworkState();
    void handleNetworkState(const NetworkState& network_state);
    uint32_t slNow(TickType_t now) const;
    void compareWithSl();
    void recordTally(TickType_t now);
    void updateNight(TickType_t now);
    void handleSetupLockout();
    void handleShortPress();
    void handleToggleDirection();
    void handleForceSetup();
    void startNormalMode();
    void requestMode(NetworkMode mode);
    void checkSetupTimeout(TickType_t now);
    void updateScreen(TickType_t now);
    void handleSetupConfig(const DeviceSettings& setup_config, uint32_t request_id);
    void sendSaveResult(uint32_t request_id, bool ok);
    void checkLeaveSetup(TickType_t now);
    bool saveSetupConfig(const DeviceSettings& setup_config);
    void setScreen(const screen::Screen& new_screen);
    bool hasSelectedDeparture() const;
    DisplayState buildDisplayState() const;
};
