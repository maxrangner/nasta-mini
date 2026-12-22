#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "message_types.h"
#include "settings.h"

// What the driver and netif report right now, independent of events.
struct LinkStatus {
    bool associated = false;   // joined the router
    bool interface_up = false;
    bool has_ip = false;
    int8_t rssi = 0;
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
    esp_err_t setStaConfig(const WifiSettings& settings);
    esp_err_t setApConfig(const char* ssid);

private:
    static void wifiEventCallback(void* arg, 
        esp_event_base_t event_base,
        int32_t event_id,
        void* event_data);
    wifi_config_t toStaConfig(const WifiSettings& settings);
    wifi_config_t toApConfig(const char* ssid);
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
};
