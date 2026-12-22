#include "utils.h"
#include "unity.h"

void test_toTransportMode_returns_metro_for_metro_string(void)
{
    const char* transport_mode = "METRO";

    TransportMode mode = toTransportMode(transport_mode);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(TransportMode::METRO),
        static_cast<int>(mode)
    );
}

void test_toTransportModeApiString_returns_metro_for_transport_mode_metro(void)
{
    TransportMode transport_mode = TransportMode::METRO;

    const char* mode = toTransportModeApiString(transport_mode);

    TEST_ASSERT_EQUAL_STRING("METRO", mode);
}

void test_jsonNestingWithin_accepts_sl_shaped_json(void)
{
    const char* json = "{\"departures\":[{\"line\":{\"id\":53},\"deviations\":[]}]}";

    TEST_ASSERT_TRUE(jsonNestingWithin(json, 4));
    TEST_ASSERT_FALSE(jsonNestingWithin(json, 3));
}

void test_jsonNestingWithin_ignores_brackets_inside_strings(void)
{
    const char* json = "{\"destination\":\"[[[[{{{{ \\\" ]]]\"}";

    TEST_ASSERT_TRUE(jsonNestingWithin(json, 1));
}

void test_jsonNestingWithin_rejects_deep_nesting_and_null(void)
{
    TEST_ASSERT_FALSE(jsonNestingWithin("[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]]", 16));
    TEST_ASSERT_FALSE(jsonNestingWithin(nullptr, 16));
}
