#include "setup_portal.h"

#include "esp_netif.h"
#include "esp_log.h"
#include "message_types.h"
#include "utils.h"
#include "portal_http.h"
#include "esp_timer.h"
#include "lwip/inet.h"
#include "lwip/ip4_addr.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include <net/if.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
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
// Handlers: the page, save and the probes; room for the phase 6 API.
static constexpr uint16_t kMaxUriHandlers = 24;
static constexpr size_t kMaxEncodedSsidLength = kMaxWifiSsidLength * 3;
static constexpr size_t kMaxEncodedPasswordLength = kMaxWifiPasswordLength * 3;
static constexpr size_t kMaxSiteIdLength = 10;
static constexpr size_t kMaxTransportValueLength = 15;
static constexpr size_t kMaxDirectionValueLength = 3;
static constexpr size_t kMaxWalkTimeValueLength = 3;
static constexpr size_t kMaxBrightnessValueLength = 4;
static constexpr size_t kMaxArrowDirectionValueLength = 7;
static constexpr size_t kMaxRotateDisplayValueLength = 7;

static constexpr size_t kMaxSetupRequestLength =
    sizeof("ssid=") - 1 +
    kMaxEncodedSsidLength +
    sizeof("&password=") - 1 +
    kMaxEncodedPasswordLength +
    sizeof("&site_id=") - 1 +
    kMaxSiteIdLength +
    sizeof("&transport=") - 1 +
    kMaxTransportValueLength +
    sizeof("&direction=") - 1 +
    kMaxDirectionValueLength +
    sizeof("&walk_time=") - 1 +
    kMaxWalkTimeValueLength +
    sizeof("&brightness=") - 1 +
    kMaxBrightnessValueLength +
    sizeof("&arrow_direction=") - 1 +
    kMaxArrowDirectionValueLength +
    sizeof("&rotate_display=") - 1 +
    kMaxRotateDisplayValueLength +
    1;

static const char* kSharedStyle = R"css(
:root {
    /* Theme variables: update these to restyle the portal quickly. */
    --bg: #eef3f7;
    --bg-accent: #d7e5f2;
    --card: #ffffff;
    --card-border: #d8e1e8;
    --text: #14212b;
    --muted: #5c6b76;
    --accent: #0f6d95;
    --accent-contrast: #ffffff;
    --input-bg: #f8fbfd;
    --input-border: #c6d2db;
    --input-focus: #0f6d95;
    --danger: #b53d32;
    --success: #1f7a4f;
    --radius: 20px;
    --shadow: 0 18px 48px rgba(20, 33, 43, 0.12);
    --space: 18px;
    --max-width: 520px;
}

* { box-sizing: border-box; }

body {
    margin: 0;
    min-height: 100vh;
    font-family: Arial, Helvetica, sans-serif;
    color: var(--text);
    background:
        radial-gradient(circle at top, var(--bg-accent), transparent 40%),
        linear-gradient(180deg, #f7fafc 0%, var(--bg) 100%);
    padding: 20px 14px 28px;
}

.shell {
    max-width: var(--max-width);
    margin: 0 auto;
}

.card {
    background: var(--card);
    border: 1px solid var(--card-border);
    border-radius: var(--radius);
    box-shadow: var(--shadow);
    overflow: hidden;
}

.hero,
.content {
    padding: 22px;
}

.hero {
    border-bottom: 1px solid var(--card-border);
}

.badge {
    display: inline-block;
    padding: 6px 10px;
    border-radius: 999px;
    background: rgba(15, 109, 149, 0.1);
    color: var(--accent);
    font-size: 13px;
    font-weight: 700;
    letter-spacing: 0.02em;
    text-transform: uppercase;
}

h1 {
    margin: 14px 0 10px;
    font-size: 30px;
    line-height: 1.05;
}

h2 {
    margin: 0 0 6px;
    font-size: 18px;
}

p {
    margin: 0;
    color: var(--muted);
    line-height: 1.5;
}

form {
    margin: 0;
}

fieldset {
    margin: 0 0 24px;
    padding: 0;
    border: 0;
}

legend {
    margin-bottom: 12px;
    padding: 0;
    font-size: 18px;
    font-weight: 700;
}

.field {
    margin-top: 14px;
}

label {
    display: block;
    margin-bottom: 6px;
    font-weight: 700;
}

.hint {
    display: block;
    margin-top: 6px;
    color: var(--muted);
    font-size: 14px;
}

input,
select,
button {
    width: 100%;
    border-radius: 14px;
    border: 1px solid var(--input-border);
    background: var(--input-bg);
    color: var(--text);
    font: inherit;
}

input,
select {
    padding: 13px 14px;
}

input:focus,
select:focus,
button:focus {
    outline: none;
    border-color: var(--input-focus);
    box-shadow: 0 0 0 4px rgba(15, 109, 149, 0.14);
}

.password-wrap {
    position: relative;
}

.password-wrap input {
    padding-right: 92px;
}

.toggle {
    position: absolute;
    top: 50%;
    right: 8px;
    width: auto;
    margin: 0;
    padding: 8px 12px;
    transform: translateY(-50%);
    border-radius: 10px;
    background: #ffffff;
    font-size: 14px;
    font-weight: 700;
}

.primary {
    margin-top: 6px;
    padding: 14px 16px;
    border: 0;
    background: var(--accent);
    color: var(--accent-contrast);
    font-weight: 700;
    cursor: pointer;
}

.primary[disabled] {
    opacity: 0.78;
    cursor: default;
}

.status {
    border-left: 4px solid var(--accent);
    padding-left: 12px;
}

.status.success {
    border-left-color: var(--success);
}

.status.error {
    border-left-color: var(--danger);
}

.footer-note {
    margin-top: 14px;
    font-size: 14px;
}

.legal-note {
    margin-top: 16px;
    font-size: 12px;
    line-height: 1.6;
}

.link {
    color: var(--accent);
    font-weight: 700;
    text-decoration: none;
}

@media (min-width: 720px) {
    body {
        padding: 44px 22px;
    }

    .hero,
    .content {
        padding: 28px;
    }

    h1 {
        font-size: 34px;
    }
}
)css";

static const char* kSetupSavedPageBody = R"html(
<div class="shell">
  <div class="card">
    <div class="hero">
      <span class="badge">Saved</span>
      <h1>Settings saved</h1>
      <p>The device is switching to normal Wi-Fi mode now.</p>
    </div>
    <div class="content">
      <p class="status success">You can close this page. The display should reconnect with the new settings shortly.</p>
      <p class="footer-note legal-note">This product is based on information retrieved from <a class="link" href="https://www.trafiklab.se/">Trafiklab.se</a>.</p>
    </div>
  </div>
</div>
)html";

static const char* kSetupErrorPageBody = R"html(
<div class="shell">
  <div class="card">
    <div class="hero">
      <span class="badge">Setup error</span>
      <h1>Submitted settings were invalid</h1>
      <p>Please go back and try again.</p>
    </div>
    <div class="content">
      <p class="status error">Check that Wi-Fi name, SL site id, and startup direction were filled in correctly.</p>
      <p class="footer-note"><a class="link" href="/">Return to setup</a></p>
      <p class="footer-note legal-note">This product is based on information retrieved from <a class="link" href="https://www.trafiklab.se/">Trafiklab.se</a>.</p>
    </div>
  </div>
</div>
)html";

static int s_dns_socket = -1;
static uint8_t s_ap_ip_bytes[4] = {};
static DeviceSettings s_setup_settings = {};

static void urlDecode(char* destination, size_t destination_size, const char* source) {
    if (destination == nullptr || destination_size == 0) {
        return;
    }

    size_t write_index = 0;

    for (size_t i = 0; source[i] != '\0' && write_index + 1 < destination_size; i++) {
        if (source[i] == '+') {
            destination[write_index++] = ' ';
            continue;
        }

        if (source[i] == '%' &&
            source[i + 1] != '\0' &&
            source[i + 2] != '\0') {
            char hex[3] = { source[i + 1], source[i + 2], '\0' };
            destination[write_index++] = static_cast<char>(strtol(hex, nullptr, 16));
            i += 2;
            continue;
        }

        destination[write_index++] = source[i];
    }

    destination[write_index] = '\0';
}

static esp_err_t sendHtmlDocumentStart(httpd_req_t* req, const char* title) {
    httpd_resp_set_type(req, "text/html");

    esp_err_t err = httpd_resp_sendstr_chunk(
        req,
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
        "<title>"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(req, title);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(req, "</title><style>");
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(req, kSharedStyle);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(req, "</style></head>");
    if (err != ESP_OK) {
        return err;
    }

    return httpd_resp_sendstr_chunk(req, "<body>");
}

static esp_err_t sendHtmlDocumentEnd(httpd_req_t* req) {
    esp_err_t err = httpd_resp_sendstr_chunk(req, "</body></html>");
    if (err != ESP_OK) {
        return err;
    }

    return httpd_resp_sendstr_chunk(req, nullptr);
}

static esp_err_t sendHtmlDocument(httpd_req_t* req, const char* title, const char* body_html) {
    esp_err_t err = sendHtmlDocumentStart(req, title);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(req, body_html);
    if (err != ESP_OK) {
        return err;
    }

    return sendHtmlDocumentEnd(req);
}

// Every unknown URL and every probe goes to the setup page: a 302 with a
// small page as fallback for browsers that don't follow it.
static esp_err_t sendRedirectToSetup(httpd_req_t* req) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Location", portal::kSetupUrl);
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, portal::redirectBody(), HTTPD_RESP_USE_STRLEN);
}

static esp_err_t sendSetupErrorResponse(httpd_req_t* req) {
    httpd_resp_set_status(req, "400 Bad Request");
    return sendHtmlDocument(req, "Setup error", kSetupErrorPageBody);
}

static esp_err_t sendEscapedHtmlAttribute(httpd_req_t* req, const char* value) {
    if (value == nullptr) {
        return ESP_OK;
    }

    char buffer[16] = {};
    size_t buffer_length = 0;

    auto flush_buffer = [&]() -> esp_err_t {
        if (buffer_length == 0) {
            return ESP_OK;
        }

        buffer[buffer_length] = '\0';
        esp_err_t err = httpd_resp_sendstr_chunk(req, buffer);
        buffer_length = 0;
        return err;
    };

    for (size_t i = 0; value[i] != '\0'; i++) {
        const char* escaped = nullptr;

        switch (value[i]) {
            case '&':
                escaped = "&amp;";
                break;

            case '"':
                escaped = "&quot;";
                break;

            case '\'':
                escaped = "&#39;";
                break;

            case '<':
                escaped = "&lt;";
                break;

            case '>':
                escaped = "&gt;";
                break;

            default:
                break;
        }

        if (escaped != nullptr) {
            esp_err_t err = flush_buffer();
            if (err != ESP_OK) {
                return err;
            }

            err = httpd_resp_sendstr_chunk(req, escaped);
            if (err != ESP_OK) {
                return err;
            }
            continue;
        }

        buffer[buffer_length++] = value[i];
        if (buffer_length + 1 >= sizeof(buffer)) {
            esp_err_t err = flush_buffer();
            if (err != ESP_OK) {
                return err;
            }
        }
    }

    return flush_buffer();
}

static const char* portalTransportValue(TransportMode transport_mode) {
    switch (transport_mode) {
        case TransportMode::METRO:
            return "METRO";

        case TransportMode::TRAIN:
            return "TRAIN";

        case TransportMode::BUS:
            return "BUS";

        case TransportMode::TRAM:
            return "TRAM";

        case TransportMode::UNKNOWN:
        case TransportMode::SHIP:
        case TransportMode::FERRY:
        case TransportMode::TAXI:
        default:
            return "";
    }
}

static const char* portalBrightnessValue(DisplayBrightness brightness) {
    return brightness == DisplayBrightness::LOW ? "low" : "high";
}

static esp_err_t sendSelectedAttribute(httpd_req_t* req, bool selected) {
    if (!selected) {
        return ESP_OK;
    }

    return httpd_resp_sendstr_chunk(req, " selected");
}

static esp_err_t sendSetupPage(httpd_req_t* req) {
    esp_err_t err = sendHtmlDocumentStart(req, "Nästa Mini setup");
    if (err != ESP_OK) {
        return err;
    }

    char site_id_value[16] = {};
    if (s_setup_settings.site.site_id != 0) {
        snprintf(
            site_id_value,
            sizeof(site_id_value),
            "%lu",
            static_cast<unsigned long>(s_setup_settings.site.site_id)
        );
    }

    uint8_t startup_direction =
        s_setup_settings.startup_direction == 2 ? 2 : 1;
    const char* transport_value = portalTransportValue(s_setup_settings.site.transport_filter);
    const char* brightness_value = portalBrightnessValue(s_setup_settings.brightness);
    const char* arrow_direction_value =
        s_setup_settings.flip_direction_arrows ? "flipped" : "normal";
    const char* rotate_display_value =
        s_setup_settings.rotate_display_180 ? "rotated" : "normal";
    char walk_time_value[4] = {};
    snprintf(
        walk_time_value,
        sizeof(walk_time_value),
        "%u",
        static_cast<unsigned>(s_setup_settings.walk_time_minutes)
    );

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(<div class="shell">
  <div class="card">
    <div class="hero">
      <span class="badge">Setup mode</span>
      <h1>Nästa Mini</h1>
      <p>Connect Wi-Fi and choose a stop for live departures. If this page does not open automatically, visit <strong>http://setup.nasta-mini/</strong>.</p>
    </div>
    <div class="content">
      <form method="post" action="/save" id="setup-form">
        <fieldset>
          <legend>Wi-Fi</legend>

          <div class="field">
            <label for="ssid">Wi-Fi name</label>
            <input id="ssid" name="ssid" maxlength="32" placeholder="Home Wi-Fi" autocomplete="username" required value=")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendEscapedHtmlAttribute(req, s_setup_settings.wifi.ssid);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(">
          </div>

          <div class="field">
            <label for="password">Wi-Fi password</label>
            <div class="password-wrap">
              <input id="password" name="password" type="password" maxlength="64" autocomplete="current-password" placeholder="Optional for open networks" value=")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendEscapedHtmlAttribute(req, s_setup_settings.wifi.password);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(">
              <button class="toggle" type="button" id="toggle-password" aria-label="Show password">Show</button>
            </div>
          </div>
        </fieldset>

        <fieldset>
          <legend>Departure settings</legend>

          <div class="field">
            <label for="site_id">SL site id</label>
            <input id="site_id" name="site_id" type="number" min="1" inputmode="numeric" placeholder="Example: 9192" required value=")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendEscapedHtmlAttribute(req, site_id_value);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(">
            <span class="hint">Enter the stop or station id used by the SL API.</span>
          </div>

          <div class="field">
            <label for="transport">Transport filter</label>
            <select id="transport" name="transport">
              <option value="")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, transport_value[0] == '\0');
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Any</option>
              <option value="METRO")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(transport_value, "METRO") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Metro</option>
              <option value="TRAIN")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(transport_value, "TRAIN") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Train</option>
              <option value="BUS")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(transport_value, "BUS") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Bus</option>
              <option value="TRAM")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(transport_value, "TRAM") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Tram</option>
            </select>
          </div>
        </fieldset>

        <fieldset>
          <legend>Display</legend>

          <div class="field">
            <label for="walk_time">Walk time (minutes)</label>
            <input id="walk_time" name="walk_time" type="number" min="0" max="255" inputmode="numeric" required value=")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendEscapedHtmlAttribute(req, walk_time_value);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(">
            <span class="hint">Used to calculate when a departure is no longer realistically reachable.</span>
          </div>

          <div class="field">
            <label for="brightness">Brightness</label>
            <select id="brightness" name="brightness">
              <option value="low")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(brightness_value, "low") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Low</option>
              <option value="high")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(brightness_value, "high") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>High</option>
            </select>
            <span class="hint">Low uses LED level 1. High uses LED level 5.</span>
          </div>

          <div class="field">
            <label for="direction">Startup direction</label>
            <select id="direction" name="direction">
              <option value="1")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, startup_direction == 1);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Direction 1</option>
              <option value="2")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, startup_direction == 2);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Direction 2</option>
            </select>
            <span class="hint">A short button press switches direction later.</span>
          </div>

          <div class="field">
            <label for="arrow_direction">Direction arrows</label>
            <select id="arrow_direction" name="arrow_direction">
              <option value="normal")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(arrow_direction_value, "normal") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Normal</option>
              <option value="flipped")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(arrow_direction_value, "flipped") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Flipped</option>
            </select>
            <span class="hint">Flip left and right arrow feedback if the current mapping feels backwards.</span>
          </div>

          <div class="field">
            <label for="rotate_display">Display rotation</label>
            <select id="rotate_display" name="rotate_display">
              <option value="normal")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(rotate_display_value, "normal") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Normal</option>
              <option value="rotated")html"
    );
    if (err != ESP_OK) {
        return err;
    }

    err = sendSelectedAttribute(req, strcmp(rotate_display_value, "rotated") == 0);
    if (err != ESP_OK) {
        return err;
    }

    err = httpd_resp_sendstr_chunk(
        req,
        R"html(>Rotated 180°</option>
            </select>
            <span class="hint">Rotate 180° if the device is mounted upside-down.</span>
          </div>
        </fieldset>

        <button class="primary" type="submit" id="save-button">Save and restart</button>
        <p class="footer-note">The device leaves setup mode after saving.</p>
        <p class="footer-note legal-note">This product is based on information retrieved from <a class="link" href="https://www.trafiklab.se/">Trafiklab.se</a>.</p>
      </form>
    </div>
  </div>
</div>
<script>
(function () {
  var form = document.getElementById('setup-form');
  var password = document.getElementById('password');
  var toggle = document.getElementById('toggle-password');
  var saveButton = document.getElementById('save-button');

  if (toggle && password) {
    toggle.addEventListener('click', function () {
      var isHidden = password.type === 'password';
      password.type = isHidden ? 'text' : 'password';
      toggle.textContent = isHidden ? 'Hide' : 'Show';
      toggle.setAttribute('aria-label', isHidden ? 'Hide password' : 'Show password');
    });
  }

  if (form && saveButton) {
    form.addEventListener('submit', function () {
      saveButton.disabled = true;
      saveButton.textContent = 'Saving...';
    });
  }
})();
</script>)html"
    );
    if (err != ESP_OK) {
        return err;
    }

    return sendHtmlDocumentEnd(req);
}

static bool requestIsForSetupHost(httpd_req_t* req) {
    char host[64] = {};
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) {
        return httpd_req_get_hdr_value_len(req, "Host") == 0;
    }
    return portal::isSetupHost(host);
}

static esp_err_t handleSetupGetRequest(httpd_req_t* req) {
    // A page asked for under another name (a probe host) moves to the box's
    // own address, so the phone shows the address that will keep working.
    if (!requestIsForSetupHost(req)) {
        return sendRedirectToSetup(req);
    }
    return sendSetupPage(req);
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

static esp_err_t handleSetupSaveRequest(httpd_req_t* req) {
    QueueHandle_t system_in_queue = reinterpret_cast<QueueHandle_t>(req->user_ctx);
    char body[kMaxSetupRequestLength] = {};

    if (req->content_len <= 0 || req->content_len >= sizeof(body)) {
        return sendSetupErrorResponse(req);
    }

    int received = 0;
    while (received < req->content_len) {
        int read = httpd_req_recv(req, body + received, req->content_len - received);
        if (read <= 0) {
            return sendSetupErrorResponse(req);
        }

        received += read;
    }
    body[received] = '\0';

    SetupConfig config {};
    char encoded_ssid[kMaxWifiSsidLength * 3 + 1] = {};
    char encoded_password[kMaxWifiPasswordLength * 3 + 1] = {};
    char site_id_buffer[16] = {};
    char direction_buffer[4] = {};
    char transport_buffer[16] = {};
    char walk_time_buffer[4] = {};
    char brightness_buffer[8] = {};
    char arrow_direction_buffer[8] = {};
    char rotate_display_buffer[8] = {};

    if (httpd_query_key_value(body, "ssid", encoded_ssid, sizeof(encoded_ssid)) != ESP_OK ||
        httpd_query_key_value(body, "site_id", site_id_buffer, sizeof(site_id_buffer)) != ESP_OK ||
        httpd_query_key_value(body, "direction", direction_buffer, sizeof(direction_buffer)) != ESP_OK ||
        httpd_query_key_value(body, "walk_time", walk_time_buffer, sizeof(walk_time_buffer)) != ESP_OK ||
        httpd_query_key_value(body, "brightness", brightness_buffer, sizeof(brightness_buffer)) != ESP_OK ||
        httpd_query_key_value(
            body,
            "arrow_direction",
            arrow_direction_buffer,
            sizeof(arrow_direction_buffer)
        ) != ESP_OK ||
        httpd_query_key_value(
            body,
            "rotate_display",
            rotate_display_buffer,
            sizeof(rotate_display_buffer)
        ) != ESP_OK) {
        return sendSetupErrorResponse(req);
    }

    httpd_query_key_value(body, "password", encoded_password, sizeof(encoded_password));
    httpd_query_key_value(body, "transport", transport_buffer, sizeof(transport_buffer));

    urlDecode(config.wifi.ssid, sizeof(config.wifi.ssid), encoded_ssid);
    urlDecode(config.wifi.password, sizeof(config.wifi.password), encoded_password);

    char* site_id_end = nullptr;
    unsigned long site_id = strtoul(site_id_buffer, &site_id_end, 10);
    if (site_id_end == site_id_buffer || *site_id_end != '\0') {
        return sendSetupErrorResponse(req);
    }
    config.site.site_id = static_cast<uint32_t>(site_id);

    char* direction_end = nullptr;
    unsigned long direction = strtoul(direction_buffer, &direction_end, 10);
    if (direction_end == direction_buffer || *direction_end != '\0') {
        return sendSetupErrorResponse(req);
    }
    config.startup_direction = static_cast<uint8_t>(direction);
    config.site.transport_filter = toTransportMode(transport_buffer);

    char* walk_time_end = nullptr;
    unsigned long walk_time = strtoul(walk_time_buffer, &walk_time_end, 10);
    if (walk_time_end == walk_time_buffer ||
        *walk_time_end != '\0' ||
        walk_time > 255) {
        return sendSetupErrorResponse(req);
    }
    config.walk_time_minutes = static_cast<uint8_t>(walk_time);

    if (strcmp(brightness_buffer, "low") == 0) {
        config.brightness = DisplayBrightness::LOW;
    } else if (strcmp(brightness_buffer, "high") == 0) {
        config.brightness = DisplayBrightness::HIGH;
    } else {
        return sendSetupErrorResponse(req);
    }

    if (strcmp(arrow_direction_buffer, "normal") == 0) {
        config.flip_direction_arrows = false;
    } else if (strcmp(arrow_direction_buffer, "flipped") == 0) {
        config.flip_direction_arrows = true;
    } else {
        return sendSetupErrorResponse(req);
    }

    if (strcmp(rotate_display_buffer, "normal") == 0) {
        config.rotate_display_180 = false;
    } else if (strcmp(rotate_display_buffer, "rotated") == 0) {
        config.rotate_display_180 = true;
    } else {
        return sendSetupErrorResponse(req);
    }

    if (!isValidSetupConfig(config)) {
        return sendSetupErrorResponse(req);
    }

    SystemEvent event {};
    event.type = SystemEventType::SETUP_CONFIG;
    event.setup_config = config;

    if (xQueueSend(system_in_queue, &event, 0) != pdTRUE) {
        return sendSetupErrorResponse(req);
    }

    return sendHtmlDocument(req, "Saved", kSetupSavedPageBody);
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

bool startSetupPortal(httpd_handle_t* server, QueueHandle_t system_in_queue, const DeviceSettings& settings) {
    if (server == nullptr) {
        return false;
    }

    if (*server != nullptr) {
        return true;
    }

    s_setup_settings = settings;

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

    httpd_uri_t page_handler = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = &handleSetupGetRequest,
        .user_ctx = system_in_queue
    };

    httpd_uri_t save_handler = {
        .uri = "/save",
        .method = HTTP_POST,
        .handler = &handleSetupSaveRequest,
        .user_ctx = system_in_queue
    };

    httpd_uri_t probe_handler = {
        .uri = nullptr,
        .method = HTTP_GET,
        .handler = &handleProbeRequest,
        .user_ctx = nullptr
    };

    bool registered =
        httpd_register_uri_handler(*server, &page_handler) == ESP_OK &&
        httpd_register_uri_handler(*server, &save_handler) == ESP_OK &&
        httpd_register_err_handler(*server, HTTPD_404_NOT_FOUND, &handleNotFound) == ESP_OK;

    // Probes get an explicit redirect; anything else unknown gets the 404 one.
    for (size_t i = 0; i < portal::kCaptiveProbeCount; i++) {
        probe_handler.uri = portal::kCaptiveProbePaths[i];
        registered = registered && httpd_register_uri_handler(*server, &probe_handler) == ESP_OK;
    }

    if (!registered) {
        httpd_stop(*server);
        *server = nullptr;
        return false;
    }

    if (!startDnsServer()) {
        httpd_stop(*server);
        *server = nullptr;
        return false;
    }

    ESP_LOGI(TAG, "Setup portal started");
    return true;
}

void stopSetupPortal(httpd_handle_t* server) {
    if (server == nullptr || *server == nullptr) {
        stopDnsServer();
        return;
    }

    stopDnsServer();
    httpd_stop(*server);
    *server = nullptr;
    ESP_LOGI(TAG, "Setup portal stopped");
}

void pollSetupPortal() {
    pollDnsServer();
}
