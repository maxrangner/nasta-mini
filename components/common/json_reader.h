#pragma once

#include <stddef.h>
#include <stdint.h>

// A small streaming JSON reader. The text is fed in pieces of any size; for
// every value the handler gets the key it sits under and how deep it is.
// Nothing is allocated and only the current string is held, so a reply of any
// size can be read. Pure code, host-tested.
namespace json {

static constexpr size_t kMaxText = 63;      // strings and numbers are cut to this many bytes
static constexpr size_t kMaxKey = 23;       // longer keys are cut (and then match nothing)
static constexpr int kMaxDepth = 16;

enum class Token : uint8_t {
    OBJECT_START,
    OBJECT_END,
    ARRAY_START,
    ARRAY_END,
    STRING,
    NUMBER,
    BOOL_TRUE,
    BOOL_FALSE,
    NUL,
};

struct Value {
    Token token;
    uint8_t depth;      // objects and arrays open around this value (0 = the top value)
    const char* key;    // its key in the enclosing object; "" in an array and for *_END
    const char* text;   // STRING: the text. NUMBER: as written. Otherwise "".
};

class Reader {
public:
    using Handler = bool (*)(const Value& value, void* context);   // false stops reading

    void reset();
    // False when the JSON is malformed or the handler asked to stop.
    bool feed(const char* data, size_t length, Handler handler, void* context);
    // The top value has ended: the document is complete.
    bool complete() const { return complete_; }

private:
    bool inObject() const;
    bool startValue();
    void endValue();
    bool emit(Token token, const char* text, Handler handler, void* context);
    bool open(bool object, Handler handler, void* context);
    bool close(bool object, Handler handler, void* context);
    void appendText(char c);
    void appendCodePoint(uint32_t code_point);
    bool finishString(Handler handler, void* context);
    bool finishNumber(Handler handler, void* context);
    bool finishLiteral(Handler handler, void* context);

    int depth_ = 0;
    uint32_t object_levels_ = 0;    // bit n: the container at depth n + 1 is an object
    bool failed_ = false;
    bool complete_ = false;
    bool after_colon_ = false;      // in an object: the key and ':' were read
    bool in_string_ = false;
    bool string_is_key_ = false;
    bool escape_ = false;
    uint8_t unicode_left_ = 0;
    uint32_t unicode_value_ = 0;
    bool in_number_ = false;
    bool in_literal_ = false;
    char text_[kMaxText + 1] = {};
    size_t text_length_ = 0;
    char key_[kMaxKey + 1] = {};
};

// "9192" -> 9192. False for anything but plain digits that fit.
bool toUint32(const char* text, uint32_t* value);
bool toUint64(const char* text, uint64_t* value);

// Copies text into out (size bytes, always terminated). A cut never leaves
// half a UTF-8 letter.
void copyText(char* out, size_t size, const char* text);

}  // namespace json
