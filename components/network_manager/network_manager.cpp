#include "network_manager.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_tls_errors.h"
#include "cJSON.h"
#include "setup_portal.h"
#include "utils.h"
#include "event_log.h"
#include "log_text.h"
#include "connection_policy.h"
#include "connection_machine.h"
#include "settings_storage.h"
#include "portal_http.h"
#include "setup_api.h"
#include "esp_system.h"
#include "bootloader_random.h"
#include "esp_random.h"
#include <strings.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "network manager";

static bool hasAnyDepartures(const Departures& departures) {
    for (uint8_t i = 0; i < kMaxDepartureDirections; i++) {
        if (departures.directions[i].count > 0) {
            return true;
        }
    }

    return false;
}

static bool reached(TickType_t now, TickType_t at) {
    return static_cast<int32_t>(now - at) >= 0;
}

static uint32_t elapsedMs(TickType_t now, TickType_t since) {
    return static_cast<uint32_t>(now - since) * portTICK_PERIOD_MS;
}

static uint32_t nowMs(TickType_t now) {
    return static_cast<uint32_t>(now) * portTICK_PERIOD_MS;
}

NetworkManager::NetworkManager(Queues* queues)
    : system_in_queue_(queues->system_in_queue),
      network_in_queue_(queues->network_in_queue),
      wifi_interface_(queues->network_in_queue) {
}

void NetworkManager::setNetworkStatus(NetworkStatus new_status) {
    if (network_state_.status == new_status) {
        return;
    }

    network_state_.status = new_status;
    ESP_LOGI(TAG, "Status -> %d", static_cast<int>(network_state_.status));
}

void NetworkManager::setProblem(uint8_t code) {
    if (network_state_.problem_code == code) {
        return;
    }

    network_state_.problem_code = code;
    network_state_.problem = policy::areaForCode(code);
    ESP_LOGI(TAG, "Problem -> %u", code);

    // The setup page explains the last setup-related failure.
    if (network_state_.problem == ProblemArea::SETUP_NEEDED) {
        saveStateValue(kStateKeySetupFailure, code);
    }
}

void NetworkManager::sendNetworkState() {
    SystemEvent event {};
    event.type = SystemEventType::NETWORK_STATE;
    event.network_state = network_state_;
    if (xQueueSend(system_in_queue_, &event, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Failed to queue system event: %d", static_cast<int>(event.type));
        eventlog::QueueFullPayload payload { 1 };
        eventLogRecordPayload(eventlog::RecordType::QUEUE_FULL, payload);
    }
}

bool NetworkManager::buildApiUrl() {
    const char* transport_filter = toTransportModeApiString(applied_settings_.site.transport_filter);
    const char* transport_filter_log = transport_filter[0] != '\0' ? transport_filter : "ANY";

    ESP_LOGI(
        TAG,
        "Fetch config - site_id: %lu, transport: %s",
        static_cast<unsigned long>(applied_settings_.site.site_id),
        transport_filter_log
    );

    if (transport_filter[0] == '\0') {
        int written = snprintf(
            api_url_,
            sizeof(api_url_),
            "https://transport.integration.sl.se/v1/sites/%lu/departures?forecast=500",
            static_cast<unsigned long>(applied_settings_.site.site_id)
        );

        return written > 0 && written < sizeof(api_url_);
    }

    int written = snprintf(
        api_url_,
        sizeof(api_url_),
        "https://transport.integration.sl.se/v1/sites/%lu/departures?transport=%s&forecast=500",
        static_cast<unsigned long>(applied_settings_.site.site_id),
        transport_filter
    );

    return written > 0 && written < sizeof(api_url_);
}

// Wi-Fi init runs in the network task and is retried until it works, so a
// failed init can never leave the box without a task to recover it.
bool NetworkManager::ensureWifi(TickType_t now) {
    if (wifi_ready_) {
        return true;
    }
    if (!reached(now, next_wifi_init_)) {
        return false;
    }

    esp_err_t err = wifi_interface_.init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi init failed: %s, retrying", esp_err_to_name(err));
        next_wifi_init_ = now + pdMS_TO_TICKS(kWifiInitRetryMs_);
        if (mode_ == Mode::NORMAL) {
            setProblem(policy::kCodeWifiFailed);
            sendNetworkState();
        }
        return false;
    }

    wifi_ready_ = true;
    if (mode_ == Mode::NORMAL) {
        runWifiAction(connection_.start(nowMs(now), ever_connected_), now);
        publishConnection(now);
    }
    else if (mode_ == Mode::SETUP) {
        // Re-run setup start now that Wi-Fi works.
        mode_ = Mode::NONE;
        startSetupMode();
    }
    return true;
}

void NetworkManager::startNormalMode(const DeviceSettings& settings) {
    mode_ = Mode::NORMAL;
    applied_settings_ = settings;

    fetch_now_ = false;
    api_failures_ = 0;
    stop_rejections_ = 0;

    // "Ever connected" is a hash of the Wi-Fi settings. No value at all is an
    // upgraded box that worked before, which counts as connected (no false `!`).
    settings_hash_ = policy::settingsHash(settings.wifi.ssid, settings.wifi.password);
    uint32_t saved_hash = 0;
    ever_connected_ = !loadStateValue(kStateKeyEverConnected, &saved_hash) || saved_hash == settings_hash_;

    stopSetupPortal(&setup_server_);

    network_state_.departures = {};
    network_state_.has_fetched = false;
    network_state_.last_fetch_ok_tick = 0;
    network_state_.consecutive_ok = 0;
    setProblem(0);

    if (!buildApiUrl()) {
        ESP_LOGW(TAG, "Failed to build API URL from settings");
    }

    if (api_buffer == nullptr) {
        // PSRAM: the buffer is large and only used by the network task.
        api_buffer = static_cast<char*>(heap_caps_malloc(kMaxApiBufferSize_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (api_buffer == nullptr) {
            ESP_LOGW(TAG, "API buffer allocation failed");
            setProblem(policy::kCodeOutOfMemory);
        }
    }

    http_cfg_ = {};
    http_cfg_.url = api_url_;
    http_cfg_.method = HTTP_METHOD_GET;
    http_cfg_.timeout_ms = 5000;
    http_cfg_.crt_bundle_attach = esp_crt_bundle_attach;
    http_cfg_.event_handler = httpEventHandler;

    setNetworkStatus(NetworkStatus::CONNECTING);
    sendNetworkState();

    if (wifi_ready_) {
        TickType_t now = xTaskGetTickCount();
        runWifiAction(connection_.start(nowMs(now), ever_connected_), now);
        publishConnection(now);
    }
}

void NetworkManager::startSetupMode() {
    if (mode_ == Mode::SETUP) {
        return;
    }
    mode_ = Mode::SETUP;

    connection_ = policy::ConnectionMachine {};
    fetch_now_ = false;
    api_failures_ = 0;
    stopSetupPortal(&setup_server_);

    // The download buffer isn't needed in setup; give the memory back.
    heap_caps_free(api_buffer);
    api_buffer = nullptr;

    network_state_.departures = {};
    setProblem(0);
    setNetworkStatus(NetworkStatus::SETUP);
    sendNetworkState();

    if (!wifi_ready_) {
        return;   // ensureWifi() starts setup once Wi-Fi works
    }

    esp_err_t err = wifi_interface_.stop();
    makeSetupSecrets();
    wifi_interface_.resetWrongCodes();
    phone_joined_ = false;

    if (err == ESP_OK) err = wifi_interface_.setApMode();
    if (err == ESP_OK) err = wifi_interface_.setApConfig(setup_ssid_, setup_code_);
    if (err == ESP_OK) err = wifi_interface_.start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Starting setup network failed: %s", esp_err_to_name(err));
        setNetworkStatus(NetworkStatus::SETUP_ERROR);
        sendNetworkState();
        return;
    }

    // The code goes to the display only (RAM, never logged).
    SystemEvent event {};
    event.type = SystemEventType::SHOW_SETUP_CODE;
    memcpy(event.setup_code, setup_code_, sizeof(event.setup_code));
    if (xQueueSend(system_in_queue_, &event, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "Failed to queue the setup code");
    }
    memset(&event, 0, sizeof(event));
}

// A new network name, code and page token at every setup (SETUP_FINDINGS.md):
// no phone ever rejoins by itself with an old code. The radio is off here,
// so the ADC noise source makes esp_random() truly random.
void NetworkManager::makeSetupSecrets() {
    uint8_t token[setupapi::kTokenBytes];

    bootloader_random_enable();
    uint16_t suffix = static_cast<uint16_t>(portal::randomBelow(0x10000, esp_random));
    uint32_t code = portal::randomBelow(100000000u, esp_random);
    esp_fill_random(token, sizeof(token));
    bootloader_random_disable();

    portal::formatSetupSsid(suffix, setup_ssid_, sizeof(setup_ssid_));
    setupapi::formatSetupCode(code, setup_code_);
    setupapi::formatToken(token, setup_token_);
    memset(token, 0, sizeof(token));
    code = 0;
    ESP_LOGI(TAG, "Setup network: %s", setup_ssid_);
}

void NetworkManager::clearSetupSecrets() {
    memset(setup_code_, 0, sizeof(setup_code_));
    memset(setup_token_, 0, sizeof(setup_token_));
}

// Runs every loop in setup: the lockout (counted in the Wi-Fi event handler)
// and phones that join but never open the page.
void NetworkManager::processSetup(TickType_t now) {
    if (mode_ != Mode::SETUP || !wifi_ready_) {
        return;
    }

    if (wifi_interface_.wrongCodeCount() >= kMaxWrongSetupCodes) {
        ESP_LOGW(TAG, "Setup closed after %u wrong codes", kMaxWrongSetupCodes);
        stopSetupPortal(&setup_server_);
        wifi_interface_.stop();
        clearSetupSecrets();
        phone_joined_ = false;
        mode_ = Mode::NONE;   // a new button press starts a new setup
        setNetworkStatus(NetworkStatus::SETUP_LOCKED);
        sendNetworkState();
        return;
    }

    // The single slot can't be held by a phone that isn't doing setup.
    if (phone_joined_ &&
        static_cast<int32_t>(setupPortalLastRequestTick() - phone_joined_tick_) < 0 &&   // no request since joining
        elapsedMs(now, phone_joined_tick_) >= kIdlePhoneMs_) {
        ESP_LOGI(TAG, "Dropping a phone that never opened the page");
        wifi_interface_.deauthPhones();
        phone_joined_ = false;
    }
}

// From the setup page (double confirmed there). Done here, in the network
// task, so nothing writes the log while it's erased.
void NetworkManager::factoryReset() {
    ESP_LOGW(TAG, "Factory reset");
    stopSetupPortal(&setup_server_);
    wifi_interface_.stop();
    clearSetupSecrets();

    eraseDeviceSettings();
    eraseAllStateValues();
    wifi_interface_.restoreDriverConfig();
    eventLogEraseAll();
    eventLogRecord(eventlog::RecordType::FACTORY_RESET);
    eventLogFlush();

    esp_restart();
}

// Carries out what the connection machine asks for. A synchronous error is
// reported back as a failed attempt; it never parks the box.
void NetworkManager::runWifiAction(policy::WifiAction action, TickType_t now) {
    using policy::WifiAction;
    esp_err_t err = ESP_OK;

    switch (action) {
        case WifiAction::NONE:
            return;

        case WifiAction::RESTART:
            ESP_LOGI(TAG, "Wi-Fi start (failures so far: %lu)",
                     static_cast<unsigned long>(connection_.failures()));
            err = wifi_interface_.stop();
            if (err == ESP_OK) err = wifi_interface_.setStaMode();
            if (err == ESP_OK) err = wifi_interface_.setStaConfig(applied_settings_.wifi);
            if (err == ESP_OK) err = wifi_interface_.start();
            if (err == ESP_OK) err = wifi_interface_.connect();
            break;

        case WifiAction::CONNECT:
            ESP_LOGI(TAG, "Wi-Fi attempt %lu", static_cast<unsigned long>(connection_.failures() + 1));
            err = wifi_interface_.connect();
            break;

        case WifiAction::DISCONNECT:
            err = wifi_interface_.disconnect();
            break;
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi action %d failed: %s", static_cast<int>(action), esp_err_to_name(err));
        connection_.onActionFailed(action, nowMs(now));
    }
}

// Publishes connection changes: link up (save "ever connected", fetch now)
// or the Wi-Fi problem while it's down.
void NetworkManager::publishConnection(TickType_t now) {
    if (connection_.takeLinkCameUp()) {
        uint32_t saved_hash = 0;
        if (!loadStateValue(kStateKeyEverConnected, &saved_hash) || saved_hash != settings_hash_) {
            saveStateValue(kStateKeyEverConnected, settings_hash_);
        }
        // Wi-Fi works, so Wi-Fi and Wi-Fi settings problems are over.
        if (network_state_.problem == ProblemArea::WIFI ||
            network_state_.problem_code == policy::kCodePasswordRejected ||
            network_state_.problem_code == policy::kCodeNetworkNeverFound) {
            setProblem(0);
        }
        fetch_now_ = true;
        setNetworkStatus(NetworkStatus::CONNECTED);
        sendNetworkState();
        connection_.takeChanged();
        return;
    }

    if (!connection_.takeChanged()) {
        return;
    }

    if (!connection_.linkUp()) {
        ESP_LOGI(TAG, "Wi-Fi down: failures %lu, reason %u",
                 static_cast<unsigned long>(connection_.failures()), connection_.lastReason());
        // Lowest layer wins: while Wi-Fi is down, SL problems aren't shown.
        uint8_t code = connection_.problemCode(nowMs(now));
        if (code != 0) {
            setProblem(code);
        }
        setNetworkStatus(NetworkStatus::CONNECTING);
    }
    sendNetworkState();
}

void NetworkManager::handleWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now) {
    if (mode_ == Mode::SETUP) {
        if (event == WifiLinkEvent::LINK_AP_ACTIVE) {
            PortalContext context { system_in_queue_, network_in_queue_, setup_token_ };
            if (!startSetupPortal(&setup_server_, context, applied_settings_)) {
                setNetworkStatus(NetworkStatus::SETUP_ERROR);
                sendNetworkState();
            }
        }
        else if (event == WifiLinkEvent::LINK_AP_PHONE_JOINED) {
            phone_joined_ = true;
            phone_joined_tick_ = now;
        }
        else if (event == WifiLinkEvent::LINK_AP_PHONE_LEFT) {
            phone_joined_ = false;
        }
        // LINK_AP_LOCKOUT: processSetup() reads the counter itself.
        return;
    }

    if (mode_ != Mode::NORMAL) {
        return;
    }

    policy::LinkEvent link_event;
    switch (event) {
        case WifiLinkEvent::LINK_ASSOCIATED:
            link_event = policy::LinkEvent::ASSOCIATED;
            break;
        case WifiLinkEvent::LINK_CONNECTED_STA:
            link_event = policy::LinkEvent::GOT_IP;
            break;
        case WifiLinkEvent::LINK_DISCONNECTED:
            link_event = policy::LinkEvent::DISCONNECTED;
            break;
        case WifiLinkEvent::LINK_LOST_IP:
            link_event = policy::LinkEvent::LOST_IP;
            break;
        default:
            return;
    }

    runWifiAction(connection_.onEvent(link_event, reason, nowMs(now)), now);
    publishConnection(now);
}

// Runs every tick: deadlines, scheduled retries and a direct link check,
// because events can be lost (full queue).
void NetworkManager::processConnection(TickType_t now) {
    if (mode_ != Mode::NORMAL || !wifi_ready_) {
        return;
    }

    LinkStatus link = wifi_interface_.linkStatus();
    bool was_up = connection_.linkUp();
    policy::WifiAction action = connection_.tick(nowMs(now), link.associated, link.has_ip);
    if (was_up && !connection_.linkUp()) {
        ESP_LOGW(TAG, "Link check: associated %d, up %d, IP %d",
                 link.associated, link.interface_up, link.has_ip);
        eventlog::WifiDisconnectPayload payload {};
        payload.rssi = link.rssi;
        eventLogRecordPayload(eventlog::RecordType::WIFI_DISCONNECT, payload);
    }
    runWifiAction(action, now);
    publishConnection(now);
}

void NetworkManager::init() {
    if (task_network_manager_ != nullptr) {
        return;
    }

    // The task is created first; Wi-Fi init happens (and is retried) inside it.
    xTaskCreatePinnedToCore(       // Network Task
        networkTask,               // Function to implement the task
        "networkTask",             // Name of the task
        8192,                      // Stack size in words
        this,                      // Task input parameter
        1,                         // Priority of the task
        &task_network_manager_,    // Task handle.
        kTaskCore_                 // Core where the task should run
    );
}

void NetworkManager::fetchDepartures(TickType_t now) {
    bool fetch_due =
        mode_ == Mode::NORMAL &&
        connection_.linkUp() &&
        (fetch_now_ || elapsedMs(now, prev_api_fetch_) >= kApiTiming_);

    if (!fetch_due) {
        return;
    }

    fetch_now_ = false;
    prev_api_fetch_ = now;

    Departures latest_departures {};
    bool fetch_ok = apiFetch();
    if (fetch_ok && !jsonParser(api_buffer, &latest_departures)) {
        failFetch(nullptr, eventlog::FetchError::BAD_JSON, 200, ESP_OK, last_body_size_);
        fetch_ok = false;
    }

    if (fetch_ok) {
        if (api_failures_ > 0) {
            eventlog::FetchRecoveredPayload payload { api_failures_ };
            eventLogRecordPayload(eventlog::RecordType::FETCH_RECOVERED, payload);
        }
        api_failures_ = 0;
        stop_rejections_ = 0;
        network_state_.departures = latest_departures;
        network_state_.has_fetched = true;
        network_state_.last_fetch_ok_tick = now;
        if (network_state_.consecutive_ok < 0xFF) {
            network_state_.consecutive_ok++;
        }
        if (network_state_.problem != ProblemArea::WIFI) {
            setProblem(0);
        }

        // The new firmware works end to end: cancel a pending rollback.
        if (!app_marked_valid_) {
            app_marked_valid_ = true;
            esp_ota_mark_app_valid_cancel_rollback();
        }

        setNetworkStatus(hasAnyDepartures(latest_departures)
            ? NetworkStatus::DEPARTURES
            : NetworkStatus::NO_DEPARTURES);
        sendNetworkState();
        return;
    }

    if (api_failures_ < 0xFF) {
        api_failures_++;
    }
    network_state_.consecutive_ok = 0;
    last_fetch_fail_.failures = api_failures_;
    last_fetch_fail_.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    eventLogRecordPayload(eventlog::RecordType::FETCH_FAIL, last_fetch_fail_);

    auto error = static_cast<eventlog::FetchError>(last_fetch_fail_.error);
    bool dns_failed = last_fetch_fail_.esp_err == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME;
    uint8_t code = policy::fetchProblemCode(error, last_fetch_fail_.http_status, dns_failed);

    if (error == eventlog::FetchError::HTTP_STATUS &&
        policy::isStopRejectedStatus(last_fetch_fail_.http_status)) {
        if (stop_rejections_ < 0xFF) {
            stop_rejections_++;
        }
    }
    else {
        stop_rejections_ = 0;
    }
    if (stop_rejections_ >= policy::kStopRejectedCount && !network_state_.has_fetched) {
        code = policy::kCodeStopNotFound;
    }

    // Failures are published at once; the display decides from the data age.
    setProblem(code);
    sendNetworkState();
}

void NetworkManager::recordHealth(TickType_t now) {
    if (health_recorded_ && elapsedMs(now, prev_health_) < kHealthInterval_) {
        return;
    }
    health_recorded_ = true;
    prev_health_ = now;
    eventLogRecordHealth(wifi_interface_.linkStatus().rssi);
}

void NetworkManager::networkTask(void* pvParameters) {
    auto* self = static_cast<NetworkManager*>(pvParameters);
    NetworkCommand command {};

    while(true) {
        TickType_t wait_ticks = pdMS_TO_TICKS(
            self->setup_server_ != nullptr ? self->kSetupPortalPollInterval_ : self->kUpdateInterval_
        );

        if (xQueueReceive(self->network_in_queue_, &command, wait_ticks)) {
            TickType_t now = xTaskGetTickCount();
            switch (command.type) {
                case NetworkCommandType::WIFI_LINK_EVENT:
                    ESP_LOGI(TAG, "Command - WIFI_LINK_EVENT: %d (reason %u)",
                             static_cast<int>(command.wifi_link_event), command.wifi_reason);
                    self->handleWifiEvent(command.wifi_link_event, command.wifi_reason, now);
                    break;

                case NetworkCommandType::START_SETUP_MODE:
                    ESP_LOGI(TAG, "Command - START_SETUP_MODE");
                    self->applied_settings_ = command.settings;
                    self->startSetupMode();
                    break;

                case NetworkCommandType::START_NORMAL_MODE:
                    ESP_LOGI(TAG, "Command - START_NORMAL_MODE");
                    self->clearSetupSecrets();
                    self->startNormalMode(command.settings);
                    break;

                case NetworkCommandType::FACTORY_RESET:
                    ESP_LOGI(TAG, "Command - FACTORY_RESET");
                    if (self->mode_ == Mode::SETUP) {
                        self->factoryReset();
                    }
                    break;
            }
        }

        pollSetupPortal();
        TickType_t now = xTaskGetTickCount();
        self->ensureWifi(now);
        self->processSetup(now);
        self->processConnection(now);
        self->fetchDepartures(now);
        self->recordHealth(now);
        eventLogFlush();
    }
}

bool NetworkManager::failFetch(esp_http_client_handle_t client, eventlog::FetchError error,
                               int http_status, esp_err_t err, uint32_t body_size) {
    if (client != nullptr) {
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
    }
    last_fetch_fail_ = {};
    last_fetch_fail_.error = static_cast<uint8_t>(error);
    last_fetch_fail_.http_status = static_cast<uint16_t>(http_status < 0 ? 0 : http_status);
    last_fetch_fail_.esp_err = err;
    last_fetch_fail_.body_size = body_size;
    ESP_LOGW(TAG, "Fetch failed: %s (HTTP %d, %s)", eventlog::fetchErrorName(last_fetch_fail_.error),
             http_status, esp_err_to_name(err));
    return false;
}

// Reads the SL Date header to anchor log times to UTC (once per boot).
esp_err_t NetworkManager::httpEventHandler(esp_http_client_event_t* event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER &&
        event->header_key != nullptr && event->header_value != nullptr &&
        strcasecmp(event->header_key, "Date") == 0) {
        uint32_t epoch_s = 0;
        if (eventlog::parseHttpDate(event->header_value, &epoch_s)) {
            eventLogSetWallClock(epoch_s);
        }
    }
    return ESP_OK;
}

bool NetworkManager::apiFetch() {
    using eventlog::FetchError;

    if (api_buffer == nullptr) {
        return failFetch(nullptr, FetchError::NO_BUFFER, 0, ESP_ERR_NO_MEM, 0);
    }

    ESP_LOGI(TAG, "Fetching API");

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg_);
    if (!client) {
        return failFetch(nullptr, FetchError::CLIENT_INIT, 0, ESP_FAIL, 0);
    }
    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        // The TLS layer's last error tells DNS, TCP and TLS failures apart.
        int tls_code = 0;
        int tls_flags = 0;
        esp_err_t tls_err = esp_http_client_get_and_clear_last_tls_error(client, &tls_code, &tls_flags);
        return failFetch(client, FetchError::CONNECT, 0, tls_err != ESP_OK ? tls_err : err, 0);
    }

    int32_t header_length = esp_http_client_fetch_headers(client);
    if (header_length < 0) {
        return failFetch(client, FetchError::HEADERS, 0, header_length, 0);
    }

    int status_code = esp_http_client_get_status_code(client);
    if (status_code < 200 || status_code >= 300) {
        return failFetch(client, FetchError::HTTP_STATUS, status_code, ESP_OK, 0);
    }

    int64_t content_length = esp_http_client_get_content_length(client);
    if (content_length >= static_cast<int64_t>(kMaxApiBufferSize_)) {
        return failFetch(client, FetchError::TOO_LARGE, status_code, ESP_OK, static_cast<uint32_t>(content_length));
    }

    uint32_t total_read = 0;
    uint32_t start_tick = xTaskGetTickCount();
    const uint32_t max_wait_ticks = pdMS_TO_TICKS(5000);

    while (true) {
        int32_t bytes_left = static_cast<int32_t>(kMaxApiBufferSize_ - total_read - 1);
        if (bytes_left <= 0) {
            return failFetch(client, FetchError::TOO_LARGE, status_code, ESP_OK, total_read);
        }

        if (content_length > 0) {
            int64_t remaining = content_length - total_read;
            if (remaining <= 0) {
                break;
            }

            if (remaining < bytes_left) {
                bytes_left = static_cast<int32_t>(remaining);
            }
        }

        int32_t read = esp_http_client_read(client,
            api_buffer + total_read,
            bytes_left
        );
        if (read < 0) {
            return failFetch(client, FetchError::READ, status_code, read, total_read);
        }
        if (read == 0) {
            if (esp_http_client_is_complete_data_received(client)) {
                break;
            }

            if ((xTaskGetTickCount() - start_tick) > max_wait_ticks) {
                return failFetch(client, FetchError::TIMEOUT, status_code, ESP_ERR_TIMEOUT, total_read);
            }

            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        total_read += read;
        start_tick = xTaskGetTickCount();
    }

    if (!esp_http_client_is_complete_data_received(client)) {
        return failFetch(client, FetchError::INCOMPLETE, status_code, ESP_OK, total_read);
    }

    if (content_length > 0 && total_read != static_cast<uint32_t>(content_length)) {
        return failFetch(client, FetchError::INCOMPLETE, status_code, ESP_OK, total_read);
    }

    if (total_read == 0) {
        return failFetch(client, FetchError::EMPTY, status_code, ESP_OK, 0);
    }

    api_buffer[total_read] = '\0';
    last_body_size_ = total_read;
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return true;
}

bool NetworkManager::jsonParser(const char* buffer, Departures* departures_out) {
    if (buffer == nullptr) {
        ESP_LOGW(TAG, "No API buffer to parse");
        return false;
    }
    if (departures_out == nullptr) {
        ESP_LOGW(TAG, "No departures output provided");
        return false;
    }

    ESP_LOGI(TAG, "Parsing json");

    if (!jsonNestingWithin(buffer, kMaxJsonNesting_)) {
        ESP_LOGW(TAG, "JSON nests too deep");
        return false;
    }

    // cJSON allocates in PSRAM (hooks set in systemInit); a NULL root also
    // covers running out of memory, which counts as bad API data.
    cJSON* root = cJSON_Parse(buffer);
    if (root == nullptr) {
        ESP_LOGW(TAG, "Error parsing root");
        return false;
    }
    
    cJSON* departures = cJSON_GetObjectItem(root, "departures");
    if (departures == nullptr || !cJSON_IsArray(departures)) {
        ESP_LOGW(TAG, "Error parsing departures");
        cJSON_Delete(root);
        return false;
    }
    
    Departures new_departures {};
    
    int count = cJSON_GetArraySize(departures);
    ESP_LOGI(TAG, "Departures: %d", count);

    for (int i = 0; i < count; i++) {
        cJSON* departure = cJSON_GetArrayItem(departures, i);
        cJSON* state = cJSON_GetObjectItem(departure, "state");
        if (!cJSON_IsString(state) || strcmp(state->valuestring, "EXPECTED") != 0) {
            continue;
        }

        cJSON* destination_json = cJSON_GetObjectItem(departure, "destination");
        cJSON* direction_json = cJSON_GetObjectItem(departure, "direction_code");
        cJSON* display_json = cJSON_GetObjectItem(departure, "display");
        cJSON* line_json = cJSON_GetObjectItem(departure, "line");
        cJSON* id_json =
            cJSON_IsObject(line_json) ? cJSON_GetObjectItem(line_json, "id") : nullptr;
        cJSON* transport_mode_json =
            cJSON_IsObject(line_json) ? cJSON_GetObjectItem(line_json, "transport_mode") : nullptr;

        if (!cJSON_IsString(destination_json) ||
            !cJSON_IsNumber(direction_json) ||
            !cJSON_IsString(display_json) ||
            !cJSON_IsString(transport_mode_json) ||
            !cJSON_IsNumber(id_json)) {
            continue;
        }

        int direction = direction_json->valueint;
        if (direction < 1 || direction > kMaxDepartureDirections) {
            continue;
        }

        TransportMode transport_mode = toTransportMode(transport_mode_json->valuestring);
        if (applied_settings_.site.transport_filter != TransportMode::UNKNOWN &&
            transport_mode != applied_settings_.site.transport_filter) {
            continue;
        }

        DirectionDepartures& direction_departures = new_departures.directions[direction - 1];
        if (direction_departures.count >= kMaxDeparturesPerDirection) {
            continue;
        }

        Departure new_departure {};
        snprintf(
            new_departure.destination,
            sizeof(new_departure.destination),
            "%s",
            destination_json->valuestring
        );
        snprintf(
            new_departure.display,
            sizeof(new_departure.display),
            "%s",
            display_json->valuestring
        );
        new_departure.direction_code = direction;
        new_departure.id = id_json->valueint;
        direction_departures.departures[direction_departures.count] = new_departure;

        ESP_LOGI(TAG, "Parsed departure (dir %d):        %d. %s %s", new_departure.direction_code, new_departure.id, new_departure.destination, new_departure.display);
        direction_departures.count++;
    }
    *departures_out = new_departures;
    cJSON_Delete(root);
    return true;
}
