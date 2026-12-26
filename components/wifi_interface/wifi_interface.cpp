#include "wifi_interface.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "settings_storage.h"
#include "event_log.h"
#include "lwip/ip4_addr.h"
#include <string.h>

static const char *TAG = "wifi interface";
static constexpr uint32_t kLinkEventSendTimeoutMs = 10;
// The "left" event comes within moments of our own disconnect or stop.
static constexpr uint32_t kOwnLeaveMs = 2000;

WifiInterface::WifiInterface(QueueHandle_t queue) 
    : network_in_queue_(queue) {
}

// Safe to call again after a failure: every step that already worked is skipped.
esp_err_t WifiInterface::init() {
    if (sta_netif_ == nullptr) {
        sta_netif_ = esp_netif_create_default_wifi_sta();
        if (sta_netif_ == nullptr) {
            return ESP_FAIL;
        }
    }

    if (ap_netif_ == nullptr) {
        ap_netif_ = esp_netif_create_default_wifi_ap();
        if (ap_netif_ == nullptr) {
            return ESP_FAIL;
        }
    }

    esp_err_t err = ESP_OK;
    if (!wifi_initialized_) {
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        err = esp_wifi_init(&cfg);
        if (err != ESP_OK) {
            return err;
        }
        wifi_initialized_ = true;

        clearLegacyDriverConfig();

        // The app owns the credentials (settings blob in NVS). The driver keeps
        // nothing in flash, so a failed Wi-Fi test or the setup code never persist.
        err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
        if (err != ESP_OK) {
            return err;
        }
    }

    if (handlers_registered_) {
        return ESP_OK;
    }

    err = esp_event_handler_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        &wifiEventCallback,
        this);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        &wifiEventCallback,
        this);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_LOST_IP,
        &wifiEventCallback,
        this);
    if (err != ESP_OK) {
        return err;
    }
    
    handlers_registered_ = true;
    ESP_LOGI(TAG, "wifi init finished");
    return ESP_OK;
}

// Firmware 1.0.0 let the driver store its config (home Wi-Fi password, AP
// config) in its own NVS area. Wipe that once, while storage is still FLASH.
void WifiInterface::clearLegacyDriverConfig() {
    uint32_t cleared = 0;
    if (loadStateValue(kStateKeyWifiDriverCleared, &cleared) && cleared == 1) {
        return;
    }

    esp_err_t err = esp_wifi_restore();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_restore failed: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "Cleared Wi-Fi driver config left by older firmware");
    saveStateValue(kStateKeyWifiDriverCleared, 1);
}

esp_err_t WifiInterface::start() {
    ESP_LOGI(TAG, "start");
    return esp_wifi_start();
}

// The driver reports our own leaving as a disconnect with reason ASSOC_LEAVE,
// within moments. A router can send the same reason, so the reason alone
// doesn't tell them apart: the one that follows our own call is ours.
void WifiInterface::noteLeaveAsked() {
    leave_asked_tick_.store(xTaskGetTickCount());
    leave_asked_.store(true);
}

bool WifiInterface::takeOwnLeave() {
    if (!leave_asked_.exchange(false)) {
        return false;
    }
    uint32_t since_ms = (xTaskGetTickCount() - leave_asked_tick_.load()) * portTICK_PERIOD_MS;
    return since_ms < kOwnLeaveMs;
}

esp_err_t WifiInterface::stop() {
    ESP_LOGI(TAG, "stop");
    noteLeaveAsked();
    esp_err_t err = esp_wifi_stop();
    if (err != ESP_OK &&
        err != ESP_ERR_WIFI_NOT_INIT &&
        err != ESP_ERR_WIFI_NOT_STARTED) {
        return err;
    }

    return ESP_OK;
}

esp_err_t WifiInterface::connect() {
    ESP_LOGI(TAG, "connect");
    return esp_wifi_connect();
}

esp_err_t WifiInterface::disconnect() {
    ESP_LOGI(TAG, "disconnect");
    noteLeaveAsked();
    return esp_wifi_disconnect();
}

LinkStatus WifiInterface::linkStatus() const {
    LinkStatus status {};
    wifi_ap_record_t ap_info {};
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        status.associated = true;
        status.rssi = ap_info.rssi;
    }

    if (sta_netif_ != nullptr) {
        status.interface_up = esp_netif_is_netif_up(sta_netif_);
        esp_netif_ip_info_t ip_info {};
        // A down interface can return a cached address (esp_netif.h), so the
        // address only counts while the interface is up.
        status.has_ip = status.interface_up &&
                        esp_netif_get_ip_info(sta_netif_, &ip_info) == ESP_OK &&
                        ip_info.ip.addr != 0;
    }
    // The count first: once it has changed, the reason read after it is the
    // new one (the handler writes the reason first).
    status.drops = drops_.load();
    status.drop_reason = drop_reason_.load();
    return status;
}

esp_err_t WifiInterface::setStaMode() {
    ESP_LOGI(TAG, "setStaMode");
    return esp_wifi_set_mode(WIFI_MODE_STA);
}

esp_err_t WifiInterface::setApMode() {
    ESP_LOGI(TAG, "setApMode");
    return esp_wifi_set_mode(WIFI_MODE_AP);
}

esp_err_t WifiInterface::setApStaMode() {
    ESP_LOGI(TAG, "setApStaMode");
    return esp_wifi_set_mode(WIFI_MODE_APSTA);
}

esp_err_t WifiInterface::startScan() {
    return esp_wifi_scan_start(nullptr, false);
}

// Copies the last scan's results and frees the driver's copy.
uint16_t WifiInterface::scanRecords(wifi_ap_record_t* out, uint16_t max) {
    uint16_t count = max;
    if (esp_wifi_scan_get_ap_records(&count, out) != ESP_OK) {
        esp_wifi_clear_ap_list();
        return 0;
    }
    return count;
}

esp_err_t WifiInterface::setStaConfig(const WifiSettings& settings) {
    wifi_config_t credentials = toStaConfig(settings);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &credentials);
    if (err != ESP_OK) {
        return err;
    }

    // No power save: a radio that naps between the router's beacons misses
    // more when the signal is weak, and the device has mains power.
    return esp_wifi_set_ps(WIFI_PS_NONE);
}

esp_err_t WifiInterface::setApConfig(const char* ssid, const char* password) {
    esp_err_t err = setApAddress();
    if (err != ESP_OK) {
        return err;
    }
    wifi_config_t ap_config = toApConfig(ssid, password);
    err = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
    memset(&ap_config, 0, sizeof(ap_config));
    return err;
}

esp_err_t WifiInterface::deauthPhones() {
    return esp_wifi_deauth_sta(0);
}

// Runs in the event task. Counting here (not through the network queue,
// where an event could be lost or late) makes the limit hold. At the limit
// the phones are dropped at once; the network task then closes the network.
void WifiInterface::countWrongCode() {
    uint8_t count = static_cast<uint8_t>(wrong_codes_.fetch_add(1) + 1);
    eventLogRecord(eventlog::RecordType::SETUP_WRONG_CODE);
    if (count == kMaxWrongSetupCodes) {
        ESP_LOGW(TAG, "Too many wrong setup codes, closing setup");
        esp_wifi_deauth_sta(0);
        eventLogRecord(eventlog::RecordType::SETUP_LOCKOUT);
        sendLinkEvent(WifiLinkEvent::LINK_AP_LOCKOUT, 0);
    }
}

// The setup network uses 4.3.2.1 (see portal_http.h for why). The DHCP
// server hands out addresses in that subnet and names the box as DNS.
esp_err_t WifiInterface::setApAddress() {
    if (ap_netif_ == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_netif_ip_info_t ip_info {};
    IP4_ADDR(&ip_info.ip, 4, 3, 2, 1);
    IP4_ADDR(&ip_info.gw, 4, 3, 2, 1);
    IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);

    esp_err_t err = esp_netif_dhcps_stop(ap_netif_);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        return err;
    }
    err = esp_netif_set_ip_info(ap_netif_, &ip_info);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_netif_dhcps_start(ap_netif_);
    if (err == ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED) {
        err = ESP_OK;
    }
    return err;
}

void WifiInterface::wifiEventCallback(void* arg, 
    esp_event_base_t event_base,
    int32_t event_id,
    void* event_data) {
    auto* self = static_cast<WifiInterface*>(arg);
    logWifiEvent(event_base, event_id, event_data);
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_WRONG_PASSWORD) {
        self->countWrongCode();
        return;
    }
    // The connection is followed by reading the link (linkStatus()), not by
    // these events. What only an event can tell is kept here: that the driver
    // gave up or was thrown out, and why.
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED && event_data != nullptr) {
        uint8_t reason = static_cast<const wifi_event_sta_disconnected_t*>(event_data)->reason;
        // Leaving because we told it to (disconnect() or stop()) is not a
        // failure. The same reason sent by the router is.
        bool own_leave = reason == WIFI_REASON_ASSOC_LEAVE && self->takeOwnLeave();
        if (!own_leave) {
            self->drop_reason_.store(reason);
            self->drops_.fetch_add(1);
        }
    }

    // To the network task: setup needs some of them, and in normal mode any
    // of them wakes the task so it reads the link at once.
    WifiLinkEvent event {};
    if (self->toWifiLinkEvent(event_base, event_id, &event)) {
        uint8_t reason = 0;
        if (event == WifiLinkEvent::LINK_DISCONNECTED && event_data != nullptr) {
            reason = static_cast<const wifi_event_sta_disconnected_t*>(event_data)->reason;
        }
        self->sendLinkEvent(event, reason);
    }
}

wifi_config_t WifiInterface::toStaConfig(const WifiSettings& settings) {
    wifi_config_t credentials = {};
    size_t ssid_length = strnlen(settings.ssid, kMaxWifiSsidLength);
    size_t password_length = strnlen(settings.password, kMaxWifiPasswordLength);

    memcpy(credentials.sta.ssid, settings.ssid, ssid_length);
    memcpy(credentials.sta.password, settings.password, password_length);
    // Scan every channel and join the strongest access point with this name
    // (mesh systems have several), instead of the first one found.
    credentials.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    credentials.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    return credentials;
}

wifi_config_t WifiInterface::toApConfig(const char* ssid, const char* password) {
    wifi_config_t config = {};
    size_t ssid_length = strnlen(ssid, sizeof(config.ap.ssid));
    size_t password_length = strnlen(password, sizeof(config.ap.password) - 1);

    memcpy(config.ap.ssid, ssid, ssid_length);
    config.ap.ssid_len = ssid_length;
    memcpy(config.ap.password, password, password_length);
    // One phone at a time: setup is done by one person.
    config.ap.max_connection = 1;
    config.ap.channel = 1;
    // WPA3 only, never mixed with WPA2: with WPA2 an 8-digit code could be
    // cracked offline from one recorded handshake. Both fields set explicitly
    // (zero means "unspecified", not the documented default).
    config.ap.authmode = WIFI_AUTH_WPA3_PSK;
    config.ap.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.ap.pmf_cfg.capable = true;
    config.ap.pmf_cfg.required = true;

    return config;
}

// Records Wi-Fi events in the persistent log. Runs in the system event task.
void WifiInterface::logWifiEvent(esp_event_base_t base, int32_t id, void* event_data) {
    using eventlog::RecordType;

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED && event_data != nullptr) {
        const auto* data = static_cast<const wifi_event_sta_connected_t*>(event_data);
        eventlog::WifiConnectPayload payload {};
        memcpy(payload.bssid, data->bssid, sizeof(payload.bssid));
        payload.channel = data->channel;
        wifi_ap_record_t ap_info {};
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            payload.rssi = ap_info.rssi;
        }
        eventLogRecordPayload(RecordType::WIFI_CONNECT, payload);
        ESP_LOGI(TAG, "Connected, channel %u, RSSI %d", payload.channel, payload.rssi);
    }
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && event_data != nullptr) {
        const auto* data = static_cast<const wifi_event_sta_disconnected_t*>(event_data);
        eventlog::WifiDisconnectPayload payload {};
        memcpy(payload.bssid, data->bssid, sizeof(payload.bssid));
        payload.reason = data->reason;
        payload.rssi = data->rssi;
        eventLogRecordPayload(RecordType::WIFI_DISCONNECT, payload);
        ESP_LOGW(TAG, "Disconnected, reason %u, RSSI %d", data->reason, data->rssi);
    }
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        eventLogRecord(RecordType::WIFI_GOT_IP);
    }
    else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        eventLogRecord(RecordType::WIFI_LOST_IP);
    }
    else if (base == WIFI_EVENT && (id == WIFI_EVENT_AP_STACONNECTED || id == WIFI_EVENT_AP_STADISCONNECTED)) {
        // No MAC address: the log is copied and shared.
        eventlog::SetupPhonePayload payload { static_cast<uint8_t>(id == WIFI_EVENT_AP_STACONNECTED ? 1 : 0) };
        eventLogRecordPayload(RecordType::SETUP_PHONE, payload);
    }
}

void WifiInterface::sendLinkEvent(WifiLinkEvent event, uint8_t reason) {
    NetworkCommand command {};
    command.type = NetworkCommandType::WIFI_LINK_EVENT;
    command.wifi_link_event = event;
    command.wifi_reason = reason;
    if (xQueueSend(
        network_in_queue_,
        &command,
        pdMS_TO_TICKS(kLinkEventSendTimeoutMs)
    ) != pdTRUE) {
        ESP_LOGW(TAG, "Failed to queue network command: %d", static_cast<int>(command.type));
        eventlog::QueueFullPayload payload { 0 };
        eventLogRecordPayload(eventlog::RecordType::QUEUE_FULL, payload);
    }
}

bool WifiInterface::toWifiLinkEvent(esp_event_base_t base, int32_t id, WifiLinkEvent* event) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        *event = WifiLinkEvent::LINK_CONNECTED_STA;
        return true;
    }

    if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        *event = WifiLinkEvent::LINK_LOST_IP;
        return true;
    }


    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        *event = WifiLinkEvent::LINK_DISCONNECTED;
        return true;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_AP_START) {
        *event = WifiLinkEvent::LINK_AP_ACTIVE;
        return true;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        *event = WifiLinkEvent::LINK_SCAN_DONE;
        return true;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        *event = WifiLinkEvent::LINK_AP_PHONE_JOINED;
        return true;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        *event = WifiLinkEvent::LINK_AP_PHONE_LEFT;
        return true;
    }

    return false;
}
