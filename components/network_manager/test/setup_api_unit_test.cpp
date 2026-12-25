#include "unity.h"
#include "setup_api.h"

#include <string.h>

using namespace setupapi;

static const char* kValidForm =
    "ssid=Home+Wi-Fi&password=p%40ss+word&site_id=9192&transport=METRO&direction=2"
    "&walk_time=4&brightness=low&arrow_direction=flipped&rotate_display=normal&night_mode=on";

void test_setup_api_code_and_token_format(void) {
    char code[9];
    formatSetupCode(42, code);
    TEST_ASSERT_EQUAL_STRING("00000042", code);
    formatSetupCode(99999999, code);
    TEST_ASSERT_EQUAL_STRING("99999999", code);

    uint8_t bytes[kTokenBytes];
    for (size_t i = 0; i < kTokenBytes; i++) {
        bytes[i] = static_cast<uint8_t>(i * 17);
    }
    char token[kTokenLength + 1];
    formatToken(bytes, token);
    TEST_ASSERT_EQUAL_size_t(32, strlen(token));
    TEST_ASSERT_EQUAL_STRING_LEN("00112233", token, 8);
}

void test_setup_api_token_and_origin_checks(void) {
    TEST_ASSERT_TRUE(tokenMatches("abc123", "abc123"));
    TEST_ASSERT_FALSE(tokenMatches("abc123", "abc124"));
    TEST_ASSERT_FALSE(tokenMatches("abc123", "abc12"));
    TEST_ASSERT_FALSE(tokenMatches("abc123", ""));
    TEST_ASSERT_FALSE(tokenMatches("", ""));            // no session: nothing matches
    TEST_ASSERT_FALSE(tokenMatches("abc123", nullptr));

    TEST_ASSERT_TRUE(isAllowedOrigin(nullptr));
    TEST_ASSERT_TRUE(isAllowedOrigin(""));
    TEST_ASSERT_TRUE(isAllowedOrigin("http://4.3.2.1"));
    TEST_ASSERT_FALSE(isAllowedOrigin("http://4.3.2.1.evil.com"));
    TEST_ASSERT_FALSE(isAllowedOrigin("https://4.3.2.1"));
    TEST_ASSERT_FALSE(isAllowedOrigin("null"));
}

void test_setup_api_form_values(void) {
    char value[16];
    TEST_ASSERT_TRUE(formValue("a=1&b=two+words&c=%41%42", "b", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("two words", value);
    TEST_ASSERT_TRUE(formValue("a=1&b=two+words&c=%41%42", "c", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("AB", value);
    TEST_ASSERT_TRUE(formValue("ab=1&a=2", "a", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("2", value);
    TEST_ASSERT_TRUE(formValue("a=", "a", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("", value);

    TEST_ASSERT_FALSE(formValue("a=1", "b", value, sizeof(value)));            // missing
    TEST_ASSERT_FALSE(formValue("a=%4", "a", value, sizeof(value)));           // cut escape
    TEST_ASSERT_FALSE(formValue("a=%zz", "a", value, sizeof(value)));          // bad escape
    TEST_ASSERT_FALSE(formValue("a=%00", "a", value, sizeof(value)));          // NUL
    TEST_ASSERT_FALSE(formValue("a=12345678901234567", "a", value, sizeof(value)));  // too long
}

void test_setup_api_parses_the_settings_form(void) {
    DeviceSettings config {};
    TEST_ASSERT_TRUE(parseSetupForm(kValidForm, &config));
    TEST_ASSERT_EQUAL_STRING("Home Wi-Fi", config.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("p@ss word", config.wifi.password);
    TEST_ASSERT_EQUAL_UINT32(9192, config.site.site_id);
    TEST_ASSERT_EQUAL(TransportMode::METRO, config.site.transport_filter);
    TEST_ASSERT_EQUAL_UINT8(2, config.startup_direction);
    TEST_ASSERT_EQUAL_UINT8(4, config.walk_time_minutes);
    TEST_ASSERT_EQUAL(DisplayBrightness::LOW, config.brightness);
    TEST_ASSERT_TRUE(config.flip_direction_arrows);
    TEST_ASSERT_FALSE(config.rotate_display_180);
    TEST_ASSERT_TRUE(config.night_mode);

    // No password field: empty, which keeps the saved one (settings.h).
    TEST_ASSERT_TRUE(parseSetupForm("ssid=A&site_id=1&direction=1&walk_time=0&brightness=high"
                                    "&arrow_direction=normal&rotate_display=rotated&night_mode=off", &config));
    TEST_ASSERT_EQUAL_STRING("", config.wifi.password);
    TEST_ASSERT_TRUE(config.rotate_display_180);
    TEST_ASSERT_FALSE(config.night_mode);

    const char* bad_forms[] = {
        "ssid=&site_id=1&direction=1&walk_time=0&brightness=high&arrow_direction=normal&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=0&direction=1&walk_time=0&brightness=high&arrow_direction=normal&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=-1&direction=1&walk_time=0&brightness=high&arrow_direction=normal&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=1&direction=3&walk_time=0&brightness=high&arrow_direction=normal&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=1&direction=1&walk_time=256&brightness=high&arrow_direction=normal&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=1&direction=1&walk_time=0&brightness=max&arrow_direction=normal&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=1&direction=1&walk_time=0&brightness=high&arrow_direction=up&rotate_display=normal&night_mode=on",
        "ssid=A&site_id=1&direction=1&walk_time=0&brightness=high&arrow_direction=normal&night_mode=on",
        "ssid=A&site_id=1&direction=1&walk_time=0&brightness=high&arrow_direction=normal&rotate_display=normal",
        "ssid=A&site_id=1&direction=1&walk_time=0&brightness=high&arrow_direction=normal&rotate_display=normal"
        "&night_mode=dusk",
        "ssid=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA&site_id=1&direction=1&walk_time=0&brightness=high"
        "&arrow_direction=normal&rotate_display=normal&night_mode=on",
    };
    for (const char* form : bad_forms) {
        TEST_ASSERT_FALSE_MESSAGE(parseSetupForm(form, &config), form);
    }
}

void test_setup_api_json_escape(void) {
    char out[64];
    TEST_ASSERT_TRUE(jsonEscape("a\"b\\c<d>\n", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("a\\\"b\\\\c\\u003cd\\u003e\\u000a", out);
    TEST_ASSERT_FALSE(jsonEscape("<<<<<<<<<<", out, 20));
}

// Random bodies never crash the parser and always leave terminated strings.
void test_setup_api_form_fuzz(void) {
    static const char kAlphabet[] = "abcdefghijklmnopqrstuvwxyz_=&%+0123456789ABCDEF\x01\xff";
    char body[300];
    uint32_t seed = 777;
    for (int round = 0; round < 20000; round++) {
        seed = seed * 1103515245u + 12345u;
        size_t length = (seed >> 8) % (sizeof(body) - 1);
        for (size_t i = 0; i < length; i++) {
            seed = seed * 1103515245u + 12345u;
            body[i] = kAlphabet[(seed >> 16) % (sizeof(kAlphabet) - 1)];
        }
        body[length] = '\0';
        if (round % 3 == 0) {
            // Start from a valid form so the deeper paths run.
            snprintf(body, sizeof(body), "%s&%s", kValidForm, body + length / 2);
        }

        DeviceSettings config {};
        parseSetupForm(body, &config);
        TEST_ASSERT_TRUE(strlen(config.wifi.ssid) < sizeof(config.wifi.ssid));
        TEST_ASSERT_TRUE(strlen(config.wifi.password) < sizeof(config.wifi.password));

        char value[8];
        if (formValue(body, "ssid", value, sizeof(value))) {
            TEST_ASSERT_TRUE(strlen(value) < sizeof(value));
        }
    }
}
