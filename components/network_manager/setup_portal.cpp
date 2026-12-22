#include "setup_portal.h"

#include "esp_netif.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "message_types.h"
#include "app_context.h"
#include "settings_storage.h"
#include "portal_http.h"
#include "setup_api.h"
#include "lwip/inet.h"
#include "lwip/ip4_addr.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include <net/if.h>
#include <atomic>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char* TAG = "setup portal";
static constexpr const char* kApNetifKey = "WIFI_AP_DEF";
static constexpr uint16_t kDnsPort = 53;
static constexpr size_t kMaxDnsPacketSize = portal::kMaxDnsPacketSize;
static constexpr int64_t kDnsBudgetUs = 20 * 1000;     // per poll, so one phone can't stall the task
// Sockets (LWIP_MAX_SOCKETS = 16): web server 4 + 3 internal, DNS 1, the
// rest for outbound HTTPS (Wi-Fi test, stop list) and headroom.
static constexpr uint16_t kMaxWebSockets = 4;
// Handlers: the page, the API and the probes; room for the setup steps.
static constexpr uint16_t kMaxUriHandlers = 24;
static constexpr size_t kMaxFormBody = 1024;

// The setup page, gzipped at build time (web/setup.html).
extern const uint8_t kSetupPageStart[] asm("_binary_setup_html_gz_start");
extern const uint8_t kSetupPageEnd[] asm("_binary_setup_html_gz_end");

static int s_dns_socket = -1;
static uint8_t s_ap_ip_bytes[4] = {};
static DeviceSettings s_setup_settings = {};
static PortalContext s_context = {};
static char s_token[setupapi::kTokenLength + 1] = {};
static std::atomic<TickType_t> s_last_request_tick {0};

TickType_t setupPortalLastRequestTick() {
    return s_last_request_tick.load();
}

static void noteRequest() {
    s_last_request_tick.store(xTaskGetTickCount());
}

// Every unknown URL and every probe goes to the setup page: a 302 with a
// small page as fallback for browsers that don't follow it.
static esp_err_t sendRedirectToSetup(httpd_req_t* req) {
    noteRequest();
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Location", portal::kSetupUrl);
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, portal::redirectBody(), HTTPD_RESP_USE_STRLEN);
}

static esp_err_t sendJson(httpd_req_t* req, const char* status, const char* json) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static bool requestIsForSetupHost(httpd_req_t* req) {
    char host[64] = {};
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) {
        return httpd_req_get_hdr_value_len(req, "Host") == 0;
    }
    return portal::isSetupHost(host);
}

// WPA3 protects the air, not the page: API requests must name the box as
// host (no DNS rebinding), come from its own page (Origin) and, when they
// change something, carry this setup's token.
static bool apiRequestAllowed(httpd_req_t* req, bool needs_token) {
    if (!requestIsForSetupHost(req)) {
        return false;
    }

    char origin[64] = {};
    size_t origin_length = httpd_req_get_hdr_value_len(req, "Origin");
    if (origin_length > 0 &&
        (origin_length >= sizeof(origin) ||
         httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK ||
         !setupapi::isAllowedOrigin(origin))) {
        return false;
    }

    if (!needs_token) {
        return true;
    }
    char token[setupapi::kTokenLength + 1] = {};
    if (httpd_req_get_hdr_value_str(req, "X-Setup-Token", token, sizeof(token)) != ESP_OK) {
        return false;
    }
    return setupapi::tokenMatches(s_token, token);
}

static bool readBody(httpd_req_t* req, char* body, size_t body_size) {
    if (req->content_len == 0 || req->content_len >= body_size) {
        return false;
    }
    size_t received = 0;
    while (received < req->content_len) {
        int read = httpd_req_recv(req, body + received, req->content_len - received);
        if (read <= 0) {
            return false;
        }
        received += static_cast<size_t>(read);
    }
    body[received] = '\0';
    return true;
}

static esp_err_t handlePage(httpd_req_t* req) {
    // A page asked for under another name (a probe host) moves to the box's
    // own address, so the phone shows the address that will keep working.
    if (!requestIsForSetupHost(req)) {
        return sendRedirectToSetup(req);
    }
    noteRequest();
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, reinterpret_cast<const char*>(kSetupPageStart),
                           kSetupPageEnd - kSetupPageStart);
}

// The saved settings for the page. Never the Wi-Fi password: only whether
// one is saved.
static esp_err_t handleState(httpd_req_t* req) {
    noteRequest();
    if (!apiRequestAllowed(req, false)) {
        return sendJson(req, "403 Forbidden", "{\"error\":\"forbidden\"}");
    }

    char ssid[kMaxWifiSsidLength * 6 + 1] = {};
    setupapi::jsonEscape(s_setup_settings.wifi.ssid, ssid, sizeof(ssid));
    uint32_t failure = 0;
    loadStateValue(kStateKeySetupFailure, &failure);

    static char json[640];
    snprintf(json, sizeof(json),
             "{\"token\":\"%s\",\"version\":\"%s\",\"ssid\":\"%s\",\"has_password\":%s,"
             "\"site_id\":%lu,\"transport\":\"%s\",\"direction\":%u,\"walk_time\":%u,"
             "\"brightness\":\"%s\",\"arrows\":\"%s\",\"rotate\":\"%s\",\"failure\":%lu}",
             s_token, kFirmwareVersion, ssid,
             s_setup_settings.wifi.password[0] != '\0' ? "true" : "false",
             static_cast<unsigned long>(s_setup_settings.site.site_id),
             setupapi::transportValue(s_setup_settings.site.transport_filter),
             s_setup_settings.startup_direction == 2 ? 2u : 1u,
             static_cast<unsigned>(s_setup_settings.walk_time_minutes),
             s_setup_settings.brightness == DisplayBrightness::LOW ? "low" : "high",
             s_setup_settings.flip_direction_arrows ? "flipped" : "normal",
             s_setup_settings.rotate_display_180 ? "rotated" : "normal",
             static_cast<unsigned long>(failure));
    return sendJson(req, "200 OK", json);
}

static esp_err_t handleSave(httpd_req_t* req) {
    noteRequest();
    if (!apiRequestAllowed(req, true)) {
        return sendJson(req, "403 Forbidden", "{\"error\":\"forbidden\"}");
    }

    static char body[kMaxFormBody];
    SystemEvent event {};
    bool ok = readBody(req, body, sizeof(body)) &&
              setupapi::parseSetupForm(body, &event.setup_config);
    memset(body, 0, sizeof(body));
    if (!ok) {
        return sendJson(req, "400 Bad Request", "{\"error\":\"invalid\"}");
    }

    event.type = SystemEventType::SETUP_CONFIG;
    ok = xQueueSend(s_context.system_in_queue, &event, 0) == pdTRUE;
    memset(&event, 0, sizeof(event));
    if (!ok) {
        return sendJson(req, "503 Service Unavailable", "{\"error\":\"busy\"}");
    }
    return sendJson(req, "200 OK", "{\"ok\":true}");
}

// Factory reset, already confirmed twice on the page. The network task
// does it (no race with the log), then restarts.
static esp_err_t handleReset(httpd_req_t* req) {
    noteRequest();
    if (!apiRequestAllowed(req, true)) {
        return sendJson(req, "403 Forbidden", "{\"error\":\"forbidden\"}");
    }

    char body[32] = {};
    char confirm[16] = {};
    if (!readBody(req, body, sizeof(body)) ||
        !setupapi::formValue(body, "confirm", confirm, sizeof(confirm)) ||
        strcmp(confirm, "erase") != 0) {
        return sendJson(req, "400 Bad Request", "{\"error\":\"invalid\"}");
    }

    NetworkCommand command {};
    command.type = NetworkCommandType::FACTORY_RESET;
    if (xQueueSend(s_context.network_in_queue, &command, 0) != pdTRUE) {
        return sendJson(req, "503 Service Unavailable", "{\"error\":\"busy\"}");
    }
    return sendJson(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t handleProbeRequest(httpd_req_t* req) {
    return sendRedirectToSetup(req);
}

static esp_err_t handleNotFound(httpd_req_t* req, httpd_err_code_t error) {
    (void)error;
    return sendRedirectToSetup(req);
}

// Answers only phones on the setup network. The web server always listens on
// every interface, so a connection from the home network (during the Wi-Fi
// test the box is on both) is closed here.
static bool sockaddrIpv4(const sockaddr_storage& address, uint8_t out[4]) {
    if (address.ss_family == AF_INET) {
        const auto* v4 = reinterpret_cast<const sockaddr_in*>(&address);
        memcpy(out, &v4->sin_addr.s_addr, 4);
        return true;
    }
    if (address.ss_family == AF_INET6) {
        const auto* v6 = reinterpret_cast<const sockaddr_in6*>(&address);
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&v6->sin6_addr);
        static const uint8_t kMappedPrefix[12] = { 0,0,0,0,0,0,0,0,0,0,0xff,0xff };
        if (memcmp(bytes, kMappedPrefix, sizeof(kMappedPrefix)) == 0) {
            memcpy(out, bytes + 12, 4);
            return true;
        }
    }
    return false;
}

static esp_err_t filterConnection(httpd_handle_t server, int sockfd) {
    (void)server;
    sockaddr_storage local {};
    sockaddr_storage peer {};
    socklen_t local_length = sizeof(local);
    socklen_t peer_length = sizeof(peer);
    uint8_t local_ip[4] = {};
    uint8_t peer_ip[4] = {};

    bool allowed =
        getsockname(sockfd, reinterpret_cast<sockaddr*>(&local), &local_length) == 0 &&
        getpeername(sockfd, reinterpret_cast<sockaddr*>(&peer), &peer_length) == 0 &&
        sockaddrIpv4(local, local_ip) && sockaddrIpv4(peer, peer_ip) &&
        memcmp(local_ip, portal::kSetupIp, 4) == 0 &&
        portal::isInSetupSubnet(peer_ip);

    if (!allowed) {
        ESP_LOGW(TAG, "Closed a connection from outside the setup network");
        return ESP_FAIL;
    }
    return ESP_OK;
}

static bool refreshApIpAddress() {
    esp_netif_t* ap_netif = esp_netif_get_handle_from_ifkey(kApNetifKey);
    if (ap_netif == nullptr) {
        ESP_LOGW(TAG, "AP netif not available");
        return false;
    }

    esp_netif_ip_info_t ip_info {};
    if (esp_netif_get_ip_info(ap_netif, &ip_info) != ESP_OK) {
        ESP_LOGW(TAG, "Failed to read AP IP info");
        return false;
    }

    s_ap_ip_bytes[0] = ip4_addr1(&ip_info.ip);
    s_ap_ip_bytes[1] = ip4_addr2(&ip_info.ip);
    s_ap_ip_bytes[2] = ip4_addr3(&ip_info.ip);
    s_ap_ip_bytes[3] = ip4_addr4(&ip_info.ip);
    return true;
}

static bool startDnsServer() {
    if (s_dns_socket >= 0) {
        return true;
    }

    if (!refreshApIpAddress()) {
        return false;
    }

    int dns_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (dns_socket < 0) {
        ESP_LOGW(TAG, "DNS socket create failed: errno %d", errno);
        return false;
    }

    int flags = fcntl(dns_socket, F_GETFL, 0);
    if (flags < 0 || fcntl(dns_socket, F_SETFL, flags | O_NONBLOCK) < 0) {
        ESP_LOGW(TAG, "DNS socket non-blocking setup failed: errno %d", errno);
        close(dns_socket);
        return false;
    }

    // Answer only on the setup network, never on the home network.
    esp_netif_t* ap_netif = esp_netif_get_handle_from_ifkey(kApNetifKey);
    ifreq iface {};
    if (ap_netif == nullptr ||
        esp_netif_get_netif_impl_name(ap_netif, iface.ifr_name) != ESP_OK ||
        setsockopt(dns_socket, SOL_SOCKET, SO_BINDTODEVICE, &iface, sizeof(iface)) < 0) {
        ESP_LOGW(TAG, "DNS bind to setup network failed: errno %d", errno);
        close(dns_socket);
        return false;
    }

    sockaddr_in bind_addr {};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(kDnsPort);
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(dns_socket, reinterpret_cast<sockaddr*>(&bind_addr), sizeof(bind_addr)) < 0) {
        ESP_LOGW(TAG, "DNS bind failed: errno %d", errno);
        close(dns_socket);
        return false;
    }

    s_dns_socket = dns_socket;
    ESP_LOGI(
        TAG,
        "DNS captive portal active at %u.%u.%u.%u",
        s_ap_ip_bytes[0],
        s_ap_ip_bytes[1],
        s_ap_ip_bytes[2],
        s_ap_ip_bytes[3]
    );
    return true;
}

static void stopDnsServer() {
    if (s_dns_socket < 0) {
        return;
    }

    close(s_dns_socket);
    s_dns_socket = -1;
}

static void pollDnsServer() {
    if (s_dns_socket < 0) {
        return;
    }

    // Drain everything queued, within a time budget.
    const int64_t deadline = esp_timer_get_time() + kDnsBudgetUs;
    while (esp_timer_get_time() < deadline) {
        uint8_t packet[kMaxDnsPacketSize] = {};
        sockaddr_storage source_addr {};
        socklen_t source_addr_length = sizeof(source_addr);

        int received = recvfrom(
            s_dns_socket,
            packet,
            sizeof(packet),
            0,
            reinterpret_cast<sockaddr*>(&source_addr),
            &source_addr_length
        );
        if (received < 0) {
            if (errno == EWOULDBLOCK || errno == EAGAIN) {
                return;
            }

            ESP_LOGW(TAG, "DNS recv failed: errno %d", errno);
            return;
        }

        int response_length = portal::buildDnsResponse(packet, received, s_ap_ip_bytes);
        if (response_length <= 0) {
            continue;
        }

        int sent = sendto(
            s_dns_socket,
            packet,
            response_length,
            0,
            reinterpret_cast<sockaddr*>(&source_addr),
            source_addr_length
        );
        if (sent < 0) {
            ESP_LOGW(TAG, "DNS send failed: errno %d", errno);
            return;
        }
    }
}

bool startSetupPortal(httpd_handle_t* server, const PortalContext& context, const DeviceSettings& settings) {
    if (server == nullptr) {
        return false;
    }

    if (*server != nullptr) {
        return true;
    }

    s_setup_settings = settings;
    s_context = context;
    snprintf(s_token, sizeof(s_token), "%s", context.token != nullptr ? context.token : "");
    s_context.token = nullptr;
    s_last_request_tick.store(0);

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = kMaxUriHandlers;
    config.max_open_sockets = kMaxWebSockets;
    config.lru_purge_enable = true;
    config.open_fn = filterConnection;

    esp_err_t err = httpd_start(server, &config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        *server = nullptr;
        return false;
    }

    const httpd_uri_t handlers[] = {
        { .uri = "/", .method = HTTP_GET, .handler = &handlePage, .user_ctx = nullptr },
        { .uri = "/api/state", .method = HTTP_GET, .handler = &handleState, .user_ctx = nullptr },
        { .uri = "/api/save", .method = HTTP_POST, .handler = &handleSave, .user_ctx = nullptr },
        { .uri = "/api/reset", .method = HTTP_POST, .handler = &handleReset, .user_ctx = nullptr },
    };

    bool registered = httpd_register_err_handler(*server, HTTPD_404_NOT_FOUND, &handleNotFound) == ESP_OK;
    for (const httpd_uri_t& handler : handlers) {
        registered = registered && httpd_register_uri_handler(*server, &handler) == ESP_OK;
    }

    // Probes get an explicit redirect; anything else unknown gets the 404 one.
    httpd_uri_t probe_handler = {
        .uri = nullptr,
        .method = HTTP_GET,
        .handler = &handleProbeRequest,
        .user_ctx = nullptr
    };
    for (size_t i = 0; i < portal::kCaptiveProbeCount; i++) {
        probe_handler.uri = portal::kCaptiveProbePaths[i];
        registered = registered && httpd_register_uri_handler(*server, &probe_handler) == ESP_OK;
    }

    if (!registered || !startDnsServer()) {
        httpd_stop(*server);
        *server = nullptr;
        return false;
    }

    ESP_LOGI(TAG, "Setup portal started");
    return true;
}

void stopSetupPortal(httpd_handle_t* server) {
    // The token dies with the session (cancel, lockout, timeout, reset).
    memset(s_token, 0, sizeof(s_token));

    stopDnsServer();
    if (server == nullptr || *server == nullptr) {
        return;
    }

    httpd_stop(*server);
    *server = nullptr;
    ESP_LOGI(TAG, "Setup portal stopped");
}

void pollSetupPortal() {
    pollDnsServer();
}
