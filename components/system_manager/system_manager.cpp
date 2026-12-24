#include "system_manager.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "settings_storage.h"
#include "event_log.h"
#include "problem_codes.h"
#include <string.h>

static const char *TAG = "system manager";
static constexpr uint32_t kControlQueueSendTimeoutMs = 10;
static constexpr uint32_t kHoldFillStartMs = 500;
static constexpr size_t kBootsChecked = 8;

static uint32_t ticksToMs(TickType_t ticks) {
    return static_cast<uint32_t>(ticks) * portTICK_PERIOD_MS;
}

static void logSetupEnd(eventlog::SetupEndReason reason) {
    eventlog::SetupEndPayload payload { static_cast<uint8_t>(reason) };
    eventLogRecordPayload(eventlog::RecordType::SETUP_END, payload);
}

SystemManager::SystemManager(Queues* queues, Display* display)
    : system_in_queue_(queues->system_in_queue),
      network_in_queue_(queues->network_in_queue),
      display_(display) {
}

void SystemManager::init() {
    if (task_system_manager_ != nullptr) {
        return;
    }

    if (!loadDeviceSettings(&settings_)) {
        ESP_LOGI(TAG, "No stored settings loaded, using defaults");
    }

    if (settings_.startup_direction != 1 &&
        settings_.startup_direction != 2) {
        settings_.startup_direction = 1;
    }
    if (!isValidDisplayBrightness(settings_.brightness)) {
        settings_.brightness = kDefaultDisplayBrightness;
    }

    selected_direction_ = settings_.startup_direction;

    // Several crashes in a short time: show `!` so the owner opens setup,
    // where the diagnostics explain (ERROR_DISPLAY.md, device faults).
    BootSummary boots[kBootsChecked] {};
    size_t boot_count = eventLogRecentBoots(boots, kBootsChecked);
    repeated_crashes_ = eventlog::hasRepeatedCrashes(boots, boot_count);
    if (repeated_crashes_) {
        ESP_LOGW(TAG, "Repeated restarts detected");
        saveStateValue(kStateKeySetupFailure, policy::kCodeRepeatedRestarts);
    }

    button_service_init();

    button_cfg_t button_cfg = {
        .gpio_num = kMainButtonPin_,
        .hasPullup = kMainButtonHasPullup_,
        .debounce = kButtonDebounceMs_,
        .short_press_max = kButtonShortPressMaxMs_,
        .long_press_dur = kButtonLongPressMs_,
        .btn_callback = handleButtonCallback,
        .user_data = this,
    };
    button_init(&button_cfg, &main_button_);

    xTaskCreatePinnedToCore(       // UI Task
        systemTask,                // Function to implement the task
        "systemTask",              // Name of the task
        8192,                      // Stack size in words
        this,                      // Task input parameter
        2,                         // Priority of the task
        &task_system_manager_,     // Task handle.
        kTaskCore_                 // Core where the task should run
    );
}

void SystemManager::handleButtonCallback(button_event_t event, uint8_t gpio_num, void* user_data) {
    (void)gpio_num;

    auto* self = static_cast<SystemManager*>(user_data);
    if (self == nullptr || self->system_in_queue_ == nullptr) {
        return;
    }

    SystemEvent system_event {};

    switch (event) {
        case BTN_PRESS_START:
            system_event.type = SystemEventType::BUTTON_DOWN;
            break;

        case BTN_SHORT_PRESS:
            system_event.type = SystemEventType::SHORT_PRESS;
            break;

        case BTN_PRESS_CANCEL:
            system_event.type = SystemEventType::BUTTON_CANCEL;
            break;

        case BTN_LONG_PRESS:
            system_event.type = SystemEventType::FORCE_SETUP;
            break;

        default:
            return;
    }

    (void)xQueueSend(self->system_in_queue_, &system_event, 0);
}

void SystemManager::startRuntime() {
    BootMode boot_mode = decideBootMode(settings_);
    ESP_LOGI(TAG, "Boot mode -> %d", static_cast<int>(boot_mode));

    display_->playAnimation(DisplayAnimation::BOOT);

    if (boot_mode == BootMode::SETUP) {
        network_state_ = {};
        network_state_.status = NetworkStatus::SETUP;
        setup_started_tick_ = xTaskGetTickCount();
        eventLogRecord(eventlog::RecordType::SETUP_START);
        sendModeRequest(NetworkCommandType::START_SETUP_MODE);
    }
    else {
        startNormalMode();
    }
    updateScreen(xTaskGetTickCount());
}

void SystemManager::startNormalMode() {
    local_problem_code_ = 0;
    memset(setup_code_, 0, sizeof(setup_code_));
    preview_active_ = false;
    leave_setup_pending_ = false;
    network_state_ = {};
    network_state_.status = NetworkStatus::CONNECTING;
    mode_start_tick_ = xTaskGetTickCount();
    screen_machine_.reset();
    sendModeRequest(NetworkCommandType::START_NORMAL_MODE);
}

void SystemManager::handleNetworkState(const NetworkState& network_state) {
    bool locked_now = network_state.status == NetworkStatus::SETUP_LOCKED &&
                      network_state_.status != NetworkStatus::SETUP_LOCKED;
    network_state_ = network_state;
    if (locked_now) {
        handleSetupLockout();
    }
    updateScreen(xTaskGetTickCount());
}

void SystemManager::handleSetupCode(const char* code) {
    if (network_state_.status != NetworkStatus::SETUP) {
        return;
    }
    memcpy(setup_code_, code, sizeof(setup_code_));
    setup_code_[kSetupCodeLength] = '\0';
}

// Setup closed after too many wrong codes: a red `x` for 3 s, then what the
// box did before setup. Without settings, `!` until the button is pressed.
void SystemManager::handleSetupLockout() {
    ESP_LOGW(TAG, "Setup locked out");
    memset(setup_code_, 0, sizeof(setup_code_));
    logSetupEnd(eventlog::SetupEndReason::LOCKOUT);
    display_->playAnimation(DisplayAnimation::LOCKOUT);
    if (decideBootMode(settings_) == BootMode::NORMAL) {
        startNormalMode();
    }
}

void SystemManager::handleShortPress() {
    // In setup, a short press cancels it, but only when there are settings to
    // go back to; without them setup stays open until it's finished.
    bool in_setup = network_state_.status == NetworkStatus::SETUP ||
                    network_state_.status == NetworkStatus::SETUP_ERROR;
    if (in_setup && decideBootMode(settings_) == BootMode::NORMAL) {
        ESP_LOGI(TAG, "Button cancelled setup");
        logSetupEnd(eventlog::SetupEndReason::CANCELLED);
        startNormalMode();
        updateScreen(xTaskGetTickCount());
        return;
    }

    // On a problem, a short press shows its code for 3 s.
    if (screen_.state == SystemState::PROBLEM && screen_.code != 0) {
        display_->playAnimation(DisplayAnimation::SHOW_CODE);
        return;
    }

    if (in_setup) {
        return;
    }

    handleToggleDirection();
}

void SystemManager::handleToggleDirection() {
    selected_direction_ = selected_direction_ == 1 ? 2 : 1;
    ESP_LOGI(TAG, "Direction -> %u", static_cast<unsigned>(selected_direction_));

    bool show_left_arrow = selected_direction_ == 1;
    if (settings_.flip_direction_arrows) {
        show_left_arrow = !show_left_arrow;
    }

    display_->playAnimation(
        show_left_arrow
            ? DisplayAnimation::DIRECTION_LEFT
            : DisplayAnimation::DIRECTION_RIGHT
    );
    updateScreen(xTaskGetTickCount());
}

void SystemManager::handleForceSetup() {
    // Setup is already open: starting it again would hide the code.
    if (network_state_.status == NetworkStatus::SETUP) {
        ESP_LOGI(TAG, "Button held, setup already open");
        updateScreen(xTaskGetTickCount());
        return;
    }

    ESP_LOGI(TAG, "Button requested setup mode");

    // Opening setup is the answer to `!` 53; the setup page explains.
    repeated_crashes_ = false;
    local_problem_code_ = 0;
    preview_active_ = false;
    leave_setup_pending_ = false;
    memset(setup_code_, 0, sizeof(setup_code_));
    network_state_ = {};
    network_state_.status = NetworkStatus::SETUP;
    setup_started_tick_ = xTaskGetTickCount();
    eventLogRecord(eventlog::RecordType::SETUP_START);
    screen_machine_.reset();
    sendModeRequest(NetworkCommandType::START_SETUP_MODE);
    display_->playAnimation(DisplayAnimation::NONE);
    updateScreen(xTaskGetTickCount());
}

void SystemManager::handleSetupConfig(const SetupConfig& setup_config, uint32_t request_id) {
    bool saved = isValidSetupConfig(setup_config) && saveSetupConfig(setup_config);
    sendSaveResult(request_id, saved);

    if (!saved) {
        ESP_LOGW(TAG, "Setup config not saved");
        local_problem_code_ = policy::kCodeStorageFailure;
        display_->playAnimation(DisplayAnimation::NONE);
        updateScreen(xTaskGetTickCount());
        return;
    }

    // Setup closes a moment later, so the page can show that it was saved.
    local_problem_code_ = 0;
    preview_active_ = false;
    logSetupEnd(eventlog::SetupEndReason::SAVED);
    leave_setup_pending_ = true;
    leave_setup_tick_ = xTaskGetTickCount() + pdMS_TO_TICKS(kLeaveSetupDelayMs_);
    updateScreen(xTaskGetTickCount());
}

// The page waits for this before it says "saved".
void SystemManager::sendSaveResult(uint32_t request_id, bool ok) {
    if (request_id == 0) {
        return;
    }
    NetworkCommand command {};
    command.type = NetworkCommandType::SAVE_RESULT;
    command.request_id = request_id;
    command.ok = ok;
    if (xQueueSend(network_in_queue_, &command, pdMS_TO_TICKS(kControlQueueSendTimeoutMs)) != pdTRUE) {
        ESP_LOGW(TAG, "Failed to queue the save result");
    }
}

void SystemManager::checkLeaveSetup(TickType_t now) {
    if (leave_setup_pending_ && static_cast<int32_t>(now - leave_setup_tick_) >= 0) {
        leave_setup_pending_ = false;
        startNormalMode();
        updateScreen(now);
    }
}

void SystemManager::handleSystemEvent(const SystemEvent& system_event) {
    switch (system_event.type) {
        case SystemEventType::NETWORK_STATE:
            handleNetworkState(system_event.network_state);
            break;

        case SystemEventType::BUTTON_DOWN:
            button_down_ = true;
            button_down_tick_ = xTaskGetTickCount();
            break;

        case SystemEventType::SHORT_PRESS:
            button_down_ = false;
            handleShortPress();
            break;

        case SystemEventType::BUTTON_CANCEL:
            button_down_ = false;
            break;

        case SystemEventType::FORCE_SETUP:
            button_down_ = false;
            handleForceSetup();
            break;

        case SystemEventType::SETUP_CONFIG:
            handleSetupConfig(system_event.setup_config, system_event.request_id);
            break;

        case SystemEventType::SHOW_SETUP_CODE:
            handleSetupCode(system_event.setup_code);
            break;

        case SystemEventType::PREVIEW_DISPLAY:
            // Only while setup is open; leaving setup without saving rolls back.
            if (network_state_.status == NetworkStatus::SETUP) {
                preview_active_ = true;
                preview_brightness_ = system_event.preview_brightness;
                preview_rotate_180_ = system_event.preview_rotate_180;
            }
            break;

        case SystemEventType::SETUP_PROGRESS:
            setup_started_tick_ = xTaskGetTickCount();
            break;
    }
}

bool SystemManager::saveSetupConfig(const SetupConfig& setup_config) {
    DeviceSettings updated_settings = settings_;
    applySetupConfig(updated_settings, setup_config);

    if (!saveDeviceSettings(updated_settings)) {
        ESP_LOGW(TAG, "Failed to save setup config");
        return false;
    }

    // New Wi-Fi details haven't connected yet. Until they do, a rejected
    // password may show `!` (CONNECTION_LOGGING.md, "ever connected").
    bool wifi_changed =
        strncmp(settings_.wifi.ssid, updated_settings.wifi.ssid, sizeof(settings_.wifi.ssid)) != 0 ||
        strncmp(settings_.wifi.password, updated_settings.wifi.password, sizeof(settings_.wifi.password)) != 0;
    if (wifi_changed) {
        saveStateValue(kStateKeyEverConnected, 0);
    }
    // New settings: the last setup failure no longer applies.
    saveStateValue(kStateKeySetupFailure, 0);

    settings_ = updated_settings;
    selected_direction_ = settings_.startup_direction;
    eventLogRecord(eventlog::RecordType::SETTINGS_SAVED);
    return true;
}

bool SystemManager::requestMode(NetworkCommandType command_type) {
    NetworkCommand command {};
    command.type = command_type;

    if (command_type == NetworkCommandType::START_NORMAL_MODE ||
        command_type == NetworkCommandType::START_SETUP_MODE) {
        command.settings = settings_;
    }

    if (xQueueSend(
        network_in_queue_,
        &command,
        pdMS_TO_TICKS(kControlQueueSendTimeoutMs)
    ) == pdTRUE) {
        return true;
    }

    ESP_LOGW(TAG, "Failed to queue network command: %d", static_cast<int>(command.type));
    return false;
}

// A full queue never leaves the box stuck: the request is retried.
void SystemManager::sendModeRequest(NetworkCommandType command_type) {
    command_pending_ = !requestMode(command_type);
    pending_command_ = command_type;
}

// Setup closes by itself after 10 min, but only when the box has settings
// to go back to. Without settings it stays open until it's finished.
void SystemManager::checkSetupTimeout(TickType_t now) {
    if (network_state_.status != NetworkStatus::SETUP ||
        decideBootMode(settings_) != BootMode::NORMAL ||
        ticksToMs(now - setup_started_tick_) < kSetupTimeoutMs_) {
        return;
    }
    ESP_LOGI(TAG, "Setup timed out");
    logSetupEnd(eventlog::SetupEndReason::TIMEOUT);
    startNormalMode();
    updateScreen(now);
}

void SystemManager::retryPendingRequest() {
    if (command_pending_) {
        sendModeRequest(pending_command_);
    }
}

bool SystemManager::hasSelectedDeparture() const {
    if (selected_direction_ < 1 || selected_direction_ > kMaxDepartureDirections) {
        return false;
    }
    return network_state_.departures.directions[selected_direction_ - 1].count > 0;
}

void SystemManager::updateScreen(TickType_t now) {
    uint32_t now_ms = ticksToMs(now);

    // `!` 53 clears once the box has run this long without a restart.
    if (repeated_crashes_ && now_ms >= screen::kRepeatedCrashShowMs) {
        repeated_crashes_ = false;
    }

    screen::Inputs in;
    in.status = network_state_.status;
    in.problem = network_state_.problem;
    in.problem_code = network_state_.problem_code;
    in.has_fetched = network_state_.has_fetched;
    in.data_age_ms = ticksToMs(now - (network_state_.has_fetched ? network_state_.last_fetch_ok_tick
                                                                 : mode_start_tick_));
    in.consecutive_ok = network_state_.consecutive_ok;
    in.has_departure = hasSelectedDeparture();
    in.repeated_crashes = repeated_crashes_;
    in.local_problem_code = local_problem_code_;
    setScreen(screen_machine_.update(in, now_ms));

    // Long-press fill: from 0.5 s, full at 3 s.
    hold_rows_ = 0;
    if (button_down_) {
        uint32_t held_ms = ticksToMs(now - button_down_tick_);
        if (held_ms >= kHoldFillStartMs) {
            uint32_t rows = 1 + (held_ms - kHoldFillStartMs) * 7 / (kButtonLongPressMs_ - kHoldFillStartMs);
            hold_rows_ = static_cast<uint8_t>(rows > 8 ? 8 : rows);
        }
    }
}

void SystemManager::setScreen(const screen::Screen& new_screen) {
    if (screen_ == new_screen) {
        return;
    }

    screen_ = new_screen;
    ESP_LOGI(TAG, "Screen -> state %d, symbol %d, word %d, code %u",
             static_cast<int>(screen_.state), static_cast<int>(screen_.symbol),
             static_cast<int>(screen_.word), screen_.code);
    eventlog::DisplayStatePayload payload { static_cast<uint8_t>(screen_.state), screen_.code };
    eventLogRecordPayload(eventlog::RecordType::DISPLAY_STATE, payload);
}

DisplayState SystemManager::buildDisplayState() const {
    DisplayState display_state {};
    display_state.system_state = screen_.state;
    display_state.problem_symbol = screen_.symbol;
    display_state.problem_word = screen_.word;
    display_state.problem_code = screen_.code;
    display_state.hold_rows = hold_rows_;
    if (screen_.state == SystemState::SETUP) {
        memcpy(display_state.setup_code, setup_code_, sizeof(display_state.setup_code));
    }
    display_state.walk_time_minutes = settings_.walk_time_minutes;
    display_state.brightness = preview_active_ ? preview_brightness_ : settings_.brightness;
    display_state.rotate_display_180 = preview_active_ ? preview_rotate_180_ : settings_.rotate_display_180;

    if (!hasSelectedDeparture()) {
        return display_state;
    }

    const DirectionDepartures& active_departures =
        network_state_.departures.directions[selected_direction_ - 1];
    memcpy(
        display_state.departure_text,
        active_departures.departures[0].display,
        sizeof(display_state.departure_text)
    );
    return display_state;
}

void SystemManager::systemTask(void* pvParameters) {
    auto* self = static_cast<SystemManager*>(pvParameters);
    // A hung loop restarts the device (task watchdog, 30 s, sdkconfig).
    esp_task_wdt_add(nullptr);
    self->startRuntime();
    TickType_t next_update = xTaskGetTickCount();

    while(true) {
        esp_task_wdt_reset();
        SystemEvent system_event {};

        while (xQueueReceive(self->system_in_queue_, &system_event, 0) == pdTRUE) {
            self->handleSystemEvent(system_event);
        }

        // Time alone changes the screen (data gets old, `?` becomes `x`).
        self->retryPendingRequest();
        self->checkLeaveSetup(xTaskGetTickCount());
        self->checkSetupTimeout(xTaskGetTickCount());
        self->updateScreen(xTaskGetTickCount());

        self->display_->setState(self->buildDisplayState());
        self->display_->update();
        vTaskDelayUntil(&next_update, pdMS_TO_TICKS(self->kUpdateInterval_));
    }
}
