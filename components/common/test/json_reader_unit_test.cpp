#include "unity.h"
#include "json_reader.h"

#include <string.h>
#include <string>

// Every value the reader reports, written out as one line of text, so a whole
// document can be compared at once.
static bool record(const json::Value& value, void* context) {
    static const char* const kNames[] = { "{", "}", "[", "]", "str", "num", "true", "false", "null" };
    std::string& out = *static_cast<std::string*>(context);
    out += std::to_string(value.depth);
    out += kNames[static_cast<int>(value.token)];
    if (value.key[0] != '\0') {
        out += std::string("(") + value.key + ")";
    }
    if (value.token == json::Token::STRING || value.token == json::Token::NUMBER) {
        out += std::string("=") + value.text;
    }
    out += " ";
    return true;
}

static bool read(const char* text, size_t chunk, std::string* out, bool* complete) {
    json::Reader reader;
    size_t length = strlen(text);
    out->clear();
    for (size_t offset = 0; offset < length; offset += chunk) {
        size_t piece = length - offset < chunk ? length - offset : chunk;
        if (!reader.feed(text + offset, piece, record, out)) {
            return false;
        }
    }
    *complete = reader.complete();
    return true;
}

static void expectValues(const char* text, const char* expected) {
    // The result is the same however the text is split.
    for (size_t chunk : { strlen(text) + 1, size_t(1), size_t(2), size_t(3), size_t(5) }) {
        std::string out;
        bool complete = false;
        TEST_ASSERT_TRUE_MESSAGE(read(text, chunk, &out, &complete), text);
        TEST_ASSERT_TRUE_MESSAGE(complete, text);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(expected, out.c_str(), text);
    }
}

static void expectRefused(const char* text) {
    for (size_t chunk : { strlen(text) + 1, size_t(1) }) {
        std::string out;
        bool complete = false;
        TEST_ASSERT_FALSE_MESSAGE(read(text, chunk, &out, &complete) && complete, text);
    }
}

void test_json_reader_reports_keys_values_and_depth(void) {
    expectValues(R"({"a":1,"b":"two","c":[true,false,null],"d":{"e":-3.5e+2}})",
                 "0{ 1num(a)=1 1str(b)=two 1[(c) 2true 2false 2null 1] 1{(d) 2num(e)=-3.5e+2 1} 0} ");
    expectValues(" [ 1 , [ 2 ] , { \"k\" : \"v\" } ] ",
                 "0[ 1num=1 1[ 2num=2 1] 1{ 2str(k)=v 1} 0] ");
    expectValues("[]", "0[ 0] ");
    expectValues("{}", "0{ 0} ");
    expectValues("\"alone\"", "0str=alone ");
}

void test_json_reader_sl_shaped_reply(void) {
    expectValues(
        R"({"departures":[{"destination":"Ropsten","direction_code":1,"line":{"id":13,"transport_mode":"METRO"},"deviations":[]}],"stop_deviations":[]})",
        "0{ 1[(departures) 2{ 3str(destination)=Ropsten 3num(direction_code)=1 3{(line) 4num(id)=13 "
        "4str(transport_mode)=METRO 3} 3[(deviations) 3] 2} 1] 1[(stop_deviations) 1] 0} ");
}

void test_json_reader_string_escapes(void) {
    expectValues(R"(["a\"b\\c\/d","\u00d6stra","line\nbreak","\ud83d\ude00"])",
                 "0[ 1str=a\"b\\c/d 1str=\xC3\x96stra 1str=line break 1str=?? 0] ");
    // Brackets and commas inside strings are text.
    expectValues(R"({"k":"[{,:}]"})", "0{ 1str(k)=[{,:}] 0} ");
}

void test_json_reader_cuts_long_text_without_breaking_letters(void) {
    std::string name(json::kMaxText - 1, 'a');
    std::string text = "[\"" + name + "\xC3\xB6" "tail\"]";
    std::string out;
    bool complete = false;
    TEST_ASSERT_TRUE(read(text.c_str(), 4, &out, &complete));
    TEST_ASSERT_EQUAL_STRING(("0[ 1str=" + name + " 0] ").c_str(), out.c_str());

    // A long key is cut; it then matches no known key.
    std::string key(40, 'k');
    text = "{\"" + key + "\":1}";
    TEST_ASSERT_TRUE(read(text.c_str(), 100, &out, &complete));
    TEST_ASSERT_EQUAL_STRING(("0{ 1num(" + std::string(json::kMaxKey, 'k') + ")=1 0} ").c_str(), out.c_str());
}

void test_json_reader_refuses_broken_documents(void) {
    expectRefused("]");
    expectRefused("[}");
    expectRefused("{]");
    expectRefused("{\"a\"}x");
    expectRefused("{\"a\":}");
    expectRefused("{\"a\":,}");
    expectRefused("{1:2}");
    expectRefused("[1,2");                  // cut off: never complete
    expectRefused("{\"a\":\"unterminated");
    expectRefused("[\"\\uZZZZ\"]");
    expectRefused("[tru]");
    expectRefused("[nul]");
    expectRefused("[1] [2]");               // something after the document
    expectRefused("[1],");
    expectRefused("@");
    std::string deep(json::kMaxDepth + 1, '[');
    expectRefused(deep.c_str());
}

void test_json_reader_depth_limit_is_exact(void) {
    std::string text = std::string(json::kMaxDepth, '[') + std::string(json::kMaxDepth, ']');
    std::string out;
    bool complete = false;
    TEST_ASSERT_TRUE(read(text.c_str(), 3, &out, &complete));
    TEST_ASSERT_TRUE(complete);
}

void test_json_reader_stays_failed_and_handler_can_stop(void) {
    json::Reader reader;
    std::string out;
    TEST_ASSERT_FALSE(reader.feed("]", 1, record, &out));
    TEST_ASSERT_FALSE(reader.feed("[1]", 3, record, &out));
    reader.reset();
    TEST_ASSERT_TRUE(reader.feed("[1]", 3, record, &out));
    TEST_ASSERT_TRUE(reader.complete());

    auto stop_at_two = [](const json::Value& value, void*) {
        return !(value.token == json::Token::NUMBER && strcmp(value.text, "2") == 0);
    };
    reader.reset();
    TEST_ASSERT_FALSE(reader.feed("[1,2,3]", 7, stop_at_two, nullptr));
}

void test_json_number_and_text_helpers(void) {
    uint32_t small = 0;
    TEST_ASSERT_TRUE(json::toUint32("9192", &small));
    TEST_ASSERT_EQUAL_UINT32(9192, small);
    TEST_ASSERT_TRUE(json::toUint32("4294967295", &small));
    TEST_ASSERT_FALSE(json::toUint32("4294967296", &small));
    TEST_ASSERT_FALSE(json::toUint32("-1", &small));
    TEST_ASSERT_FALSE(json::toUint32("1.5", &small));
    TEST_ASSERT_FALSE(json::toUint32("", &small));

    uint64_t big = 0;
    TEST_ASSERT_TRUE(json::toUint64("2026122416853", &big));
    TEST_ASSERT_TRUE(big == 2026122416853ull);
    TEST_ASSERT_TRUE(json::toUint64("18446744073709551615", &big));
    TEST_ASSERT_FALSE(json::toUint64("18446744073709551616", &big));

    char out[6];
    json::copyText(out, sizeof(out), "abcdefgh");
    TEST_ASSERT_EQUAL_STRING("abcde", out);
    json::copyText(out, sizeof(out), "abcd\xC3\xA5");     // the letter doesn't fit
    TEST_ASSERT_EQUAL_STRING("abcd", out);
    json::copyText(out, sizeof(out), nullptr);
    TEST_ASSERT_EQUAL_STRING("", out);
}
