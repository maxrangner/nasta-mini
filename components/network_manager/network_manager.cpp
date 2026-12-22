#include "network_manager.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "setup_portal.h"
#include "utils.h"
#include "event_log.h"
#include "log_text.h"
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

bool NetworkManager::handleWifiError(esp_err_t err, const char* action, NetworkStatus error_status) {
    if (err == ESP_OK) {
        return true;
    }

    ESP_LOGW(TAG, "%s failed: %s", action, esp_err_to_name(err));
    setNetworkStatus(error_status);
    sendNetworkState();
    return false;
}

void NetworkManager::handleWifiEvent(WifiLinkEvent event) {
    switch (event) {
        case WifiLinkEvent::LINK_CONNECTED_STA:
            if (network_state_.status == NetworkStatus::SETUP ||
                network_state_.status == NetworkStatus::SETUP_ERROR) {
                ESP_LOGI(TAG, "Ignoring STA connect in setup mode");
                break;
            }

            reconnection_attempts_ = 0;
            prev_reconnect_attempt_ = 0;
            prev_api_fetch_ = 0;
            api_failures_ = 0;
            setNetworkStatus(NetworkStatus::CONNECTED);
            sendNetworkState();
            break;

        case WifiLinkEvent::LINK_AP_ACTIVE:
            if (network_state_.status != NetworkStatus::SETUP) {
                ESP_LOGI(TAG, "Ignoring AP start outside setup mode");
                break;
            }

            reconnection_attempts_ = 0;
            prev_reconnect_attempt_ = 0;
            prev_api_fetch_ = 0;
            api_failures_ = 0;
            if (!startSetupPortal(&setup_server_, system_in_queue_, applied_settings_)) {
                setNetworkStatus(NetworkStatus::SETUP_ERROR);
                sendNetworkState();
            }
            break;

        case WifiLinkEvent::LINK_DISCONNECTED:
            if (network_state_.status == NetworkStatus::SETUP ||
                network_state_.status == NetworkStatus::SETUP_ERROR) {
                ESP_LOGI(TAG, "Ignoring disconnect in setup mode");
                break;
            }

            prev_api_fetch_ = 0;
            api_failures_ = 0;
            prev_reconnect_attempt_ = xTaskGetTickCount();
            setNetworkStatus(NetworkStatus::CONNECTING);
            sendNetworkState();
            break;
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

void NetworkManager::startNormalMode(const DeviceSettings& settings) {
    applied_settings_ = settings;
    reconnection_attempts_ = 0;
    prev_reconnect_attempt_ = 0;
    prev_api_fetch_ = 0;
    api_failures_ = 0;

    stopSetupPortal(&setup_server_);

    if (!handleWifiError(wifi_interface_.stop(), "stop Wi-Fi", NetworkStatus::NETWORK_ERROR)) {
        return;
    }

    if (!buildApiUrl()) {
        ESP_LOGW(TAG, "Failed to build API URL from settings");
        setNetworkStatus(NetworkStatus::NETWORK_ERROR);
        sendNetworkState();
        return;
    }

    if (api_buffer == nullptr) {
        // PSRAM: the buffer is large and only used by the network task.
        api_buffer = static_cast<char*>(heap_caps_malloc(kMaxApiBufferSize_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (api_buffer == nullptr) {
            ESP_LOGW(TAG, "API buffer allocation failed");
            setNetworkStatus(NetworkStatus::NETWORK_ERROR);
            sendNetworkState();
            return;
        }
    }

    http_cfg_ = {};
    http_cfg_.url = api_url_;
    http_cfg_.method = HTTP_METHOD_GET;
    http_cfg_.timeout_ms = 5000;
    http_cfg_.crt_bundle_attach = esp_crt_bundle_attach;
    http_cfg_.event_handler = httpEventHandler;

    network_state_.departures = {};
    setNetworkStatus(NetworkStatus::CONNECTING);
    sendNetworkState();

    if (!handleWifiError(wifi_interface_.setStaMode(), "set STA mode", NetworkStatus::NETWORK_ERROR)) {
        return;
    }
    if (!handleWifiError(
        wifi_interface_.setStaConfig(applied_settings_.wifi),
        "set STA config",
        NetworkStatus::NETWORK_ERROR
    )) {
        return;
    }
    if (!handleWifiError(wifi_interface_.start(), "start STA mode", NetworkStatus::NETWORK_ERROR)) {
        return;
    }

    handleWifiError(wifi_interface_.connect(), "connect STA", NetworkStatus::NETWORK_ERROR);
}

void NetworkManager::startSetupMode() {
    if (network_state_.status == NetworkStatus::SETUP) {
        return;
    }

    reconnection_attempts_ = 0;
    prev_reconnect_attempt_ = 0;
    prev_api_fetch_ = 0;
    api_failures_ = 0;
    stopSetupPortal(&setup_server_);

    // The download buffer isn't needed in setup; give the memory back.
    heap_caps_free(api_buffer);
    api_buffer = nullptr;

    if (!handleWifiError(wifi_interface_.stop(), "stop Wi-Fi", NetworkStatus::SETUP_ERROR)) {
        return;
    }

    network_state_.departures = {};
    setNetworkStatus(NetworkStatus::SETUP);
    sendNetworkState();

    if (!handleWifiError(wifi_interface_.setApMode(), "set AP mode", NetworkStatus::SETUP_ERROR)) {
        return;
    }
    if (!handleWifiError(wifi_interface_.setApConfig(), "set AP config", NetworkStatus::SETUP_ERROR)) {
        return;
    }
    handleWifiError(wifi_interface_.start(), "start AP mode", NetworkStatus::SETUP_ERROR);
}

void NetworkManager::init() {
    if (task_network_manager_ != nullptr) {
        return;
    }

    if (!handleWifiError(wifi_interface_.init(), "initialize Wi-Fi", NetworkStatus::NETWORK_ERROR)) {
        return;
    }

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

void NetworkManager::processReconnect(TickType_t now) {
    bool reconnect_due =
        network_state_.status == NetworkStatus::CONNECTING &&
        prev_reconnect_attempt_ != 0 &&
        (now - prev_reconnect_attempt_) >= pdMS_TO_TICKS(kReconnectTiming_);

    if (!reconnect_due) {
        return;
    }

    if (reconnection_attempts_ >= kMaxRetries_) {
        ESP_LOGW(TAG, "Too many Wi-Fi reconnect failures, switching to setup mode");
        startSetupMode();
        return;
    }

    reconnection_attempts_++;
    prev_reconnect_attempt_ = now;

    if (!handleWifiError(wifi_interface_.setStaMode(), "set STA mode", NetworkStatus::NETWORK_ERROR)) {
        return;
    }

    handleWifiError(wifi_interface_.connect(), "connect STA", NetworkStatus::NETWORK_ERROR);
}

void NetworkManager::fetchDepartures(TickType_t now) {
    bool fetch_due =
        (network_state_.status == NetworkStatus::CONNECTED ||
         network_state_.status == NetworkStatus::NO_DEPARTURES ||
         network_state_.status == NetworkStatus::DEPARTURES ||
         network_state_.status == NetworkStatus::API_ERROR) &&
        (prev_api_fetch_ == 0 ||
        (now - prev_api_fetch_) >= pdMS_TO_TICKS(kApiTiming_));

    if (!fetch_due) {
        return;
    }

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
        network_state_.departures = latest_departures;
        if (hasAnyDepartures(latest_departures)) {
            setNetworkStatus(NetworkStatus::DEPARTURES);
        }
        else {
            setNetworkStatus(NetworkStatus::NO_DEPARTURES);
        }
        sendNetworkState();
        return;
    }

    if (api_failures_ < 0xFF) {
        last_fetch_fail_.failures = static_cast<uint8_t>(api_failures_ + 1);
    }
    last_fetch_fail_.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    eventLogRecordPayload(eventlog::RecordType::FETCH_FAIL, last_fetch_fail_);

    if (api_failures_ < kMaxApiFailures_) {
        api_failures_++;

        if (api_failures_ >= kMaxApiFailures_) {
            setNetworkStatus(NetworkStatus::API_ERROR);
            sendNetworkState();
        }
    }
}

void NetworkManager::recordHealth(TickType_t now) {
    if (prev_health_ != 0 && (now - prev_health_) < pdMS_TO_TICKS(kHealthInterval_)) {
        return;
    }
    prev_health_ = now;

    wifi_ap_record_t ap_info {};
    int8_t rssi = esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK ? ap_info.rssi : 0;
    eventLogRecordHealth(rssi);
}

void NetworkManager::networkTask(void* pvParameters) {
    auto* self = static_cast<NetworkManager*>(pvParameters);
    TickType_t now = 0;
    NetworkCommand command {};

    while(true) {
        TickType_t wait_ticks = pdMS_TO_TICKS(
            self->setup_server_ != nullptr ? self->kSetupPortalPollInterval_ : self->kUpdateInterval_
        );

        if (xQueueReceive(self->network_in_queue_, &command, wait_ticks)) {
            switch (command.type) {
                case NetworkCommandType::WIFI_LINK_EVENT:
                    ESP_LOGI(TAG, "Command - WIFI_LINK_EVENT: %d", static_cast<int>(command.wifi_link_event));
                    self->handleWifiEvent(command.wifi_link_event);
                    break;

                case NetworkCommandType::START_SETUP_MODE:
                    ESP_LOGI(TAG, "Command - START_SETUP_MODE");
                    self->applied_settings_ = command.settings;
                    self->startSetupMode();
                    break;

                case NetworkCommandType::START_NORMAL_MODE:
                    ESP_LOGI(TAG, "Command - START_NORMAL_MODE");
                    self->startNormalMode(command.settings);
                    break;
            }
        }

        pollSetupPortal();
        now = xTaskGetTickCount();
        self->processReconnect(now);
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
