#include "system_manager.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "settings_storage.h"
#include "event_log.h"
#include "problem_codes.h"
#include "sun_times.h"
#include <string.h>

static const char *TAG = "system manager";
static constexpr uint32_t kControlQueueSendTimeoutMs = 10;
static constexpr uint32_t kHoldFillStartMs = 500;
static constexpr size_t kBootsChecked = 8;

static uint32_t ticksToMs(TickType_t ticks) {
    return static_cast<uint32_t>(ticks) * portTICK_PERIOD_MS;
}

// A length of time that may be very long: stops at the largest value instead
// of starting again from 0 (32 bits of ms are 49 days).
static uint32_t longTicksToMs(TickType_t ticks) {
    return ticks > UINT32_MAX / portTICK_PERIOD_MS ? UINT32_MAX : ticksToMs(ticks);
}

// The restarts are over: the setup page stops explaining them. Other saved
// failures are the network side's.
static void clearSavedRestarts() {
    uint32_t code = 0;
    if (loadStateValue(kStateKeySetupFailure, &code) && code == policy::kCodeRepeatedRestarts) {
        saveStateValue(kStateKeySetupFailure, 0);
    }
}

static void logSetupEnd(eventlog::SetupEndReason reason) {
    eventlog::SetupEndPayload payload { static_cast<uint8_t>(reason) };
    eventLogRecordPayload(eventlog::RecordType::SETUP_END, payload);
}

SystemManager::SystemManager(Queues* queues, Display* display)
    : system_in_queue_(queues->system_in_queue),
      network_in_queue_(queues->network_in_queue),
      network_state_box_(queues->network_state_box),
      mode_request_box_(queues->mode_request_box),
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
        restarts_saved_ = true;
    }
    else {
        clearSavedRestarts();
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
        setup_started_tick_ = xTaskGetTickCount();
        eventLogRecord(eventlog::RecordType::SETUP_START);
        requestMode(NetworkMode::SETUP);
    }
    else {
        startNormalMode();
    }
    updateScreen(xTaskGetTickCount());
}

void SystemManager::startNormalMode() {
    local_problem_code_ = 0;
    preview_active_ = false;
    leave_setup_pending_ = false;
    mode_start_tick_ = xTaskGetTickCount();
    screen_machine_.reset();
    requestMode(NetworkMode::NORMAL);
}

// Asks the network side for a mode. The request sits in a one-slot mailbox,
// so it always gets through; the command only wakes the network task (if its
// queue is full, it finds the request at its next turn anyway).
void SystemManager::requestMode(NetworkMode mode) {
    ModeRequest request {};
    request.id = ++mode_id_;
    request.mode = mode;
    request.settings = settings_;
    xQueueOverwrite(mode_request_box_, &request);

    NetworkCommand wake {};
    wake.type = NetworkCommandType::MODE_REQUEST;
    (void)xQueueSend(network_in_queue_, &wake, 0);

    // Until the network side answers, this is what it is doing.
    network_state_ = {};
    network_state_.mode_id = mode_id_;
    network_state_.mode = mode;
}

// The network side's latest state. One from before the last mode request is
// out of date (the answer to the request is on its way) and is dropped.
void SystemManager::readNetworkState() {
    NetworkState network_state {};
    if (xQueueReceive(network_state_box_, &network_state, 0) != pdTRUE ||
        network_state.mode_id != mode_id_) {
        return;
    }
    handleNetworkState(network_state);
}

void SystemManager::handleNetworkState(const NetworkState& network_state) {
    bool locked_now = network_state.mode == NetworkMode::SETUP_LOCKED &&
                      network_state_.mode != NetworkMode::SETUP_LOCKED;
    bool new_reply = network_state.has_fetched &&
                     (!network_state_.has_fetched ||
                      network_state.last_fetch_ok_tick != network_state_.last_fetch_ok_tick);

    // A time that only moved a few seconds later keeps the time already shown.
    static Departures shown;    // system task only; static to spare the stack
    shown = network_state_.departures;
    network_state_ = network_state;
    countdown::holdSmallDelays(shown, &network_state_.departures);

    if (new_reply) {
        compareWithSl();
    }
    if (locked_now) {
        handleSetupLockout();
    }
    updateScreen(xTaskGetTickCount());
}

// SL's clock now: its clock when the last reply arrived, plus the time since.
uint32_t SystemManager::slNow(TickType_t now) const {
    return network_state_.sl_time_s + (now - network_state_.last_fetch_ok_tick) / configTICK_RATE_HZ;
}

// Each reply carries SL's own text for every departure. The device's number
// is checked against it: two minutes or more apart is noted at once (once per
// train and difference), the rest is counted and noted once an hour.
void SystemManager::compareWithSl() {
    if (tally_.replies < UINT16_MAX) {
        tally_.replies++;
    }

    for (uint8_t d = 0; d < kMaxDepartureDirections; d++) {
        const DirectionDepartures& direction = network_state_.departures.directions[d];
        for (uint8_t i = 0; i < direction.count; i++) {
            const Departure& departure = direction.departures[i];
            int apart = 0;
            if (!countdown::differenceFromSl(departure, network_state_.sl_time_s, &apart)) {
                continue;
            }
            if (tally_.compared < UINT16_MAX) {
                tally_.compared++;
                if (apart == 0) tally_.same++;
                else if (apart == -1) tally_.device_lower++;
                else if (apart == 1) tally_.device_higher++;
                else tally_.far_apart++;
            }
            if (apart > -2 && apart < 2) {
                continue;
            }

            RecordedDiff& recorded = recorded_diffs_[d][i];
            if (recorded.journey_id == departure.journey_id && recorded.line == departure.id &&
                recorded.minutes_apart == apart) {
                continue;
            }
            recorded.journey_id = departure.journey_id;
            recorded.line = departure.id;
            recorded.minutes_apart = static_cast<int16_t>(apart);

            eventlog::CountdownDiffPayload payload {};
            payload.direction = departure.direction_code;
            payload.at_stop = departure.at_stop ? 1 : 0;
            payload.line = departure.id;
            payload.seconds_left = countdown::secondsLeft(departure, network_state_.sl_time_s);
            payload.minutes_apart = static_cast<int16_t>(apart);
            memcpy(payload.sl_text, departure.display, sizeof(payload.sl_text));
            eventLogRecordPayload(eventlog::RecordType::COUNTDOWN_DIFF, payload);
        }
    }
}

void SystemManager::recordTally(TickType_t now) {
    if (ticksToMs(now - tally_started_tick_) < kTallyIntervalMs_) {
        return;
    }
    if (tally_.compared > 0) {
        eventLogRecordPayload(eventlog::RecordType::COUNTDOWN_TALLY, tally_);
    }
    tally_ = {};
    tally_started_tick_ = now;
}

// Setup closed after too many wrong codes: a red `x` for 3 s, then what the
// box did before setup. Without settings, `!` until the button is pressed.
// Night mode: the night look while the sun is down in Stockholm. The time is
// SL's clock, so there is no night before the first reply. None in setup
// either, where the code has to be read.
void SystemManager::updateNight(TickType_t now) {
    bool night = settings_.night_mode &&
                 network_state_.mode == NetworkMode::NORMAL &&
                 network_state_.sl_time_s != 0 &&
                 sun::isDown(slNow(now));
    if (night == night_) {
        return;
    }
    night_ = night;
    ESP_LOGI(TAG, "Night mode %s", night ? "on" : "off");
    eventlog::NightModePayload payload { static_cast<uint8_t>(night ? 1 : 0) };
    eventLogRecordPayload(eventlog::RecordType::NIGHT_MODE, payload);
}

void SystemManager::handleSetupLockout() {
    ESP_LOGW(TAG, "Setup locked out");
    logSetupEnd(eventlog::SetupEndReason::LOCKOUT);
    display_->playAnimation(DisplayAnimation::LOCKOUT);
    if (decideBootMode(settings_) == BootMode::NORMAL) {
        startNormalMode();
    }
}

void SystemManager::handleShortPress() {
    // In setup, a short press cancels it, but only when there are settings to
    // go back to; without them setup stays open until it's finished.
    bool in_setup = network_state_.mode == NetworkMode::SETUP ||
                    network_state_.mode == NetworkMode::SETUP_ERROR;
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
    if (network_state_.mode == NetworkMode::SETUP) {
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
    setup_started_tick_ = xTaskGetTickCount();
    eventLogRecord(eventlog::RecordType::SETUP_START);
    screen_machine_.reset();
    requestMode(NetworkMode::SETUP);
    display_->playAnimation(DisplayAnimation::NONE);
    updateScreen(xTaskGetTickCount());
}

void SystemManager::handleSetupConfig(const DeviceSettings& setup_config, uint32_t request_id) {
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
        updateScreen(xTaskGetTickCount());
    }
}

void SystemManager::handleSystemEvent(const SystemEvent& system_event) {
    switch (system_event.type) {
        case SystemEventType::BUTTON_DOWN:
            button_down_ = true;
            button_down_tick_ = xTaskGetTickCount();
            // Every press is answered at once, whatever it goes on to do.
            display_->playRipple();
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

        case SystemEventType::PREVIEW_DISPLAY:
            // Only while setup is open; leaving setup without saving rolls back.
            if (network_state_.mode == NetworkMode::SETUP) {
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

bool SystemManager::saveSetupConfig(const DeviceSettings& setup_config) {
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

// Setup closes by itself after 10 min, but only when the box has settings
// to go back to. Without settings it stays open until it's finished.
void SystemManager::checkSetupTimeout(TickType_t now) {
    if (network_state_.mode != NetworkMode::SETUP ||
        decideBootMode(settings_) != BootMode::NORMAL ||
        ticksToMs(now - setup_started_tick_) < kSetupTimeoutMs_) {
        return;
    }
    ESP_LOGI(TAG, "Setup timed out");
    logSetupEnd(eventlog::SetupEndReason::TIMEOUT);
    startNormalMode();
    updateScreen(xTaskGetTickCount());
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
    if (restarts_saved_ && now_ms >= screen::kRepeatedCrashShowMs) {
        restarts_saved_ = false;
        clearSavedRestarts();
    }

    screen::Inputs in;
    in.mode = network_state_.mode;
    in.link_up = network_state_.link_up;
    in.problem_code = network_state_.problem_code;
    in.has_fetched = network_state_.has_fetched;
    in.data_age_ms = longTicksToMs(now - (network_state_.has_fetched ? network_state_.last_fetch_ok_tick
                                                                 : mode_start_tick_));
    in.consecutive_ok = network_state_.consecutive_ok;
    in.has_departure = hasSelectedDeparture();
    in.empty_replies = network_state_.empty_replies;
    in.empty_age_ms = longTicksToMs(now - network_state_.last_empty_tick);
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
    display_state.night = night_;
    if (screen_.state == SystemState::SETUP) {
        memcpy(display_state.setup_code, network_state_.setup_code, sizeof(display_state.setup_code));
    }
    display_state.walk_time_minutes = settings_.walk_time_minutes;
    display_state.brightness = preview_active_ ? preview_brightness_ : settings_.brightness;
    display_state.rotate_display_180 = preview_active_ ? preview_rotate_180_ : settings_.rotate_display_180;

    if (!hasSelectedDeparture()) {
        return display_state;
    }

    // The number is counted here, from the departure's time and SL's clock.
    const DirectionDepartures& active_departures =
        network_state_.departures.directions[selected_direction_ - 1];
    uint32_t now_s = slNow(xTaskGetTickCount());
    const Departure* departure = countdown::current(active_departures, network_state_.sl_time_s, now_s);
    if (departure != nullptr) {
        countdown::formatText(*departure, now_s, display_state.departure_text, sizeof(display_state.departure_text));
    }
    return display_state;
}

void SystemManager::systemTask(void* pvParameters) {
    auto* self = static_cast<SystemManager*>(pvParameters);
    // A hung loop restarts the device (task watchdog, 30 s, sdkconfig).
    esp_task_wdt_add(nullptr);
    self->startRuntime();
    TickType_t next_frame = xTaskGetTickCount();

    while(true) {
        esp_task_wdt_reset();

        // Sleep until the next frame is due. An event (a button press, the
        // setup page) wakes the loop at once, so the display reacts to it
        // without waiting for the frame.
        TickType_t now = xTaskGetTickCount();
        TickType_t wait = static_cast<int32_t>(next_frame - now) > 0 ? next_frame - now : 0;
        SystemEvent system_event {};
        if (xQueueReceive(self->system_in_queue_, &system_event, wait) == pdTRUE) {
            do {
                self->handleSystemEvent(system_event);
            } while (xQueueReceive(self->system_in_queue_, &system_event, 0) == pdTRUE);
        }

        self->readNetworkState();

        // Time alone changes the screen (data gets old, `?` becomes `x`).
        self->checkLeaveSetup(xTaskGetTickCount());
        self->checkSetupTimeout(xTaskGetTickCount());
        self->recordTally(xTaskGetTickCount());
        self->updateNight(xTaskGetTickCount());
        self->updateScreen(xTaskGetTickCount());

        self->display_->setState(self->buildDisplayState());
        self->display_->update(ticksToMs(xTaskGetTickCount()));
        next_frame = xTaskGetTickCount() + pdMS_TO_TICKS(self->kFrameMs_);
    }
}
