#include "json_reader.h"

#include <string.h>

namespace json {

// Cuts a trailing incomplete UTF-8 sequence left by a length limit.
static void trimUtf8(char* text, size_t* length) {
    size_t end = *length;
    size_t start = end;
    while (start > 0 && (static_cast<uint8_t>(text[start - 1]) & 0xC0) == 0x80) {
        start--;
    }
    if (start > 0) {
        uint8_t lead = static_cast<uint8_t>(text[start - 1]);
        size_t needed = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if (needed > 1 && end - (start - 1) < needed) {
            end = start - 1;
        }
    }
    *length = end;
    text[end] = '\0';
}

static int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool isNumberChar(char c) {
    return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
}

void Reader::reset() {
    *this = Reader {};
}

bool Reader::inObject() const {
    return depth_ > 0 && (object_levels_ & (1u << (depth_ - 1))) != 0;
}

// A value may start here: at the top (once), in an array, or after "key":.
bool Reader::startValue() {
    if (complete_) {
        return false;
    }
    return !inObject() || after_colon_;
}

void Reader::endValue() {
    after_colon_ = false;
    if (depth_ == 0) {
        complete_ = true;
    }
}

bool Reader::emit(Token token, const char* text, Handler handler, void* context) {
    Value value {};
    value.token = token;
    value.depth = static_cast<uint8_t>(depth_);
    bool is_end = token == Token::OBJECT_END || token == Token::ARRAY_END;
    value.key = inObject() && !is_end ? key_ : "";
    value.text = text;
    return handler(value, context);
}

bool Reader::open(bool object, Handler handler, void* context) {
    if (!startValue() || depth_ >= kMaxDepth) {
        return false;
    }
    if (!emit(object ? Token::OBJECT_START : Token::ARRAY_START, "", handler, context)) {
        return false;
    }
    depth_++;
    if (object) {
        object_levels_ |= 1u << (depth_ - 1);
    } else {
        object_levels_ &= ~(1u << (depth_ - 1));
    }
    after_colon_ = false;
    return true;
}

bool Reader::close(bool object, Handler handler, void* context) {
    // The bracket must match, and "key": needs its value first.
    if (depth_ == 0 || inObject() != object || after_colon_) {
        return false;
    }
    depth_--;
    if (!emit(object ? Token::OBJECT_END : Token::ARRAY_END, "", handler, context)) {
        return false;
    }
    endValue();
    return true;
}

void Reader::appendText(char c) {
    if (text_length_ < kMaxText) {
        text_[text_length_++] = c;
    }
}

void Reader::appendCodePoint(uint32_t code_point) {
    // UTF-8, BMP only (SL sends plain UTF-8; escapes are a fallback).
    if (code_point < 0x80) {
        appendText(static_cast<char>(code_point));
    } else if (code_point < 0x800) {
        appendText(static_cast<char>(0xC0 | (code_point >> 6)));
        appendText(static_cast<char>(0x80 | (code_point & 0x3F)));
    } else if (code_point >= 0xD800 && code_point <= 0xDFFF) {
        appendText('?');
    } else {
        appendText(static_cast<char>(0xE0 | (code_point >> 12)));
        appendText(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
        appendText(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
}

bool Reader::finishString(Handler handler, void* context) {
    in_string_ = false;
    if (string_is_key_) {
        size_t length = text_length_ < kMaxKey ? text_length_ : kMaxKey;
        memcpy(key_, text_, length);
        key_[length] = '\0';
        return true;
    }
    trimUtf8(text_, &text_length_);
    if (!emit(Token::STRING, text_, handler, context)) {
        return false;
    }
    endValue();
    return true;
}

bool Reader::finishNumber(Handler handler, void* context) {
    in_number_ = false;
    text_[text_length_] = '\0';
    if (!emit(Token::NUMBER, text_, handler, context)) {
        return false;
    }
    endValue();
    return true;
}

bool Reader::finishLiteral(Handler handler, void* context) {
    in_literal_ = false;
    text_[text_length_] = '\0';
    Token token;
    if (strcmp(text_, "true") == 0) {
        token = Token::BOOL_TRUE;
    } else if (strcmp(text_, "false") == 0) {
        token = Token::BOOL_FALSE;
    } else if (strcmp(text_, "null") == 0) {
        token = Token::NUL;
    } else {
        return false;
    }
    if (!emit(token, "", handler, context)) {
        return false;
    }
    endValue();
    return true;
}

bool Reader::feed(const char* data, size_t length, Handler handler, void* context) {
    if (failed_) {
        return false;
    }

    for (size_t i = 0; i < length; i++) {
        const char c = data[i];
        bool ok = true;

        if (in_string_) {
            if (unicode_left_ > 0) {
                int digit = hexDigit(c);
                if (digit < 0) {
                    ok = false;
                } else {
                    unicode_value_ = (unicode_value_ << 4) | static_cast<uint32_t>(digit);
                    if (--unicode_left_ == 0) {
                        appendCodePoint(unicode_value_);
                    }
                }
            } else if (escape_) {
                escape_ = false;
                switch (c) {
                    case 'u': unicode_left_ = 4; unicode_value_ = 0; break;
                    case 'n': case 't': case 'r': case 'b': case 'f': appendText(' '); break;
                    default: appendText(c); break;
                }
            } else if (c == '\\') {
                escape_ = true;
            } else if (c == '"') {
                ok = finishString(handler, context);
            } else {
                appendText(c);
            }
            if (!ok) {
                failed_ = true;
                return false;
            }
            continue;
        }

        // A number or true/false/null ends at the first character that
        // isn't part of it; that character is then handled as usual.
        if (in_number_) {
            if (isNumberChar(c)) {
                appendText(c);
                continue;
            }
            ok = finishNumber(handler, context);
        } else if (in_literal_) {
            if (c >= 'a' && c <= 'z') {
                appendText(c);
                continue;
            }
            ok = finishLiteral(handler, context);
        }

        if (ok) {
            switch (c) {
                case ' ': case '\t': case '\r': case '\n':
                    break;
                case '"':
                    string_is_key_ = inObject() && !after_colon_;
                    ok = string_is_key_ || startValue();
                    in_string_ = true;
                    text_length_ = 0;
                    break;
                case ':':
                    ok = inObject() && !after_colon_;
                    after_colon_ = true;
                    break;
                case ',':
                    ok = depth_ > 0 && !after_colon_;
                    break;
                case '{':
                    ok = open(true, handler, context);
                    break;
                case '[':
                    ok = open(false, handler, context);
                    break;
                case '}':
                    ok = close(true, handler, context);
                    break;
                case ']':
                    ok = close(false, handler, context);
                    break;
                default:
                    if ((c >= '0' && c <= '9') || c == '-') {
                        ok = startValue();
                        in_number_ = true;
                    } else if (c == 't' || c == 'f' || c == 'n') {
                        ok = startValue();
                        in_literal_ = true;
                    } else {
                        ok = false;
                    }
                    text_length_ = 0;
                    appendText(c);
                    break;
            }
        }

        if (!ok) {
            failed_ = true;
            return false;
        }
    }
    return true;
}

bool toUint64(const char* text, uint64_t* value) {
    if (text == nullptr || value == nullptr || text[0] == '\0') {
        return false;
    }
    uint64_t result = 0;
    for (const char* p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        uint64_t digit = static_cast<uint64_t>(*p - '0');
        if (result > (UINT64_MAX - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    *value = result;
    return true;
}

bool toUint32(const char* text, uint32_t* value) {
    uint64_t wide = 0;
    if (value == nullptr || !toUint64(text, &wide) || wide > UINT32_MAX) {
        return false;
    }
    *value = static_cast<uint32_t>(wide);
    return true;
}

void copyText(char* out, size_t size, const char* text) {
    if (out == nullptr || size == 0) {
        return;
    }
    size_t length = text != nullptr ? strlen(text) : 0;
    if (length > size - 1) {
        length = size - 1;
    }
    if (length > 0) {
        memcpy(out, text, length);
    }
    trimUtf8(out, &length);
}

}  // namespace json
