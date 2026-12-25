#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "message_types.h"
#include "settings.h"
#include <atomic>

// What the driver and netif report right now.
struct LinkStatus {
    bool associated = false;   // joined the router
    bool interface_up = false;
    bool has_ip = false;
    int8_t rssi = 0;
    // Times the station was disconnected or an attempt failed, not counting
    // when we left ourselves (disconnect() or stop()), and the reason of the
    // last one.
    uint32_t drops = 0;
    uint8_t drop_reason = 0;
};

// WifiInterface is a thin Wi-Fi helper owned by NetworkManager.
class WifiInterface {
public:
    explicit WifiInterface(QueueHandle_t network_queue);
    esp_err_t init();
    esp_err_t start();
    esp_err_t stop();
    esp_err_t connect();
    esp_err_t disconnect();
    LinkStatus linkStatus() const;
    esp_err_t setStaMode();
    esp_err_t setApMode();
    esp_err_t setApStaMode();       // setup: the setup network plus a station for scan and test
    esp_err_t startScan();          // non-blocking; LINK_SCAN_DONE when finished
    uint16_t scanRecords(wifi_ap_record_t* out, uint16_t max);
    esp_err_t setStaConfig(const WifiSettings& settings);
    // WPA3-only setup network; password is the 8-digit setup code.
    esp_err_t setApConfig(const char* ssid, const char* password);
    esp_err_t deauthPhones();
    // Factory reset: forget anything the driver keeps in flash.
    esp_err_t restoreDriverConfig() { return esp_wifi_restore(); }
    // Wrong setup codes since the last reset (counted in the event handler).
    uint8_t wrongCodeCount() const { return wrong_codes_.load(); }
    void resetWrongCodes() { wrong_codes_.store(0); }

private:
    static void wifiEventCallback(void* arg, 
        esp_event_base_t event_base,
        int32_t event_id,
        void* event_data);
    wifi_config_t toStaConfig(const WifiSettings& settings);
    wifi_config_t toApConfig(const char* ssid, const char* password);
    void countWrongCode();
    esp_err_t setApAddress();
    void clearLegacyDriverConfig();
    static void logWifiEvent(esp_event_base_t base, int32_t id, void* event_data);
    void sendLinkEvent(WifiLinkEvent event, uint8_t reason);
    bool toWifiLinkEvent(esp_event_base_t base, int32_t id, WifiLinkEvent* event);

    QueueHandle_t network_in_queue_;
    esp_netif_t* sta_netif_ = nullptr;
    esp_netif_t* ap_netif_ = nullptr;
    bool wifi_initialized_ = false;
    bool handlers_registered_ = false;
    std::atomic<uint8_t> wrong_codes_ {0};
    // Written by the event handler, read by the network task (linkStatus()).
    std::atomic<uint32_t> drops_ {0};
    std::atomic<uint8_t> drop_reason_ {0};
    // Set by disconnect() and stop(): the "left" event that follows is our
    // own doing. Read by the event handler.
    std::atomic<bool> leave_asked_ {false};
    std::atomic<uint32_t> leave_asked_tick_ {0};

    void noteLeaveAsked();
    bool takeOwnLeave();
};
