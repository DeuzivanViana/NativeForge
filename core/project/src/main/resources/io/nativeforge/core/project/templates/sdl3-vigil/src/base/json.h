// Writes JSON. Every text is escaped, so nothing a device or a browser sent can end a string early.
#pragma once

#include <concepts>
#include <string>
#include <string_view>

namespace vigil {

class Json {
public:
    Json& beginObject() { return open('{'); }
    Json& endObject() { return close('}'); }
    Json& beginArray() { return open('['); }
    Json& endArray() { return close(']'); }

    Json& key(std::string_view name) {
        separate();
        quote(name);
        text_ += ':';
        needsComma_ = false;
        return *this;
    }

    Json& value(std::string_view text) {
        separate();
        quote(text);
        return *this;
    }
    Json& value(const char* text) { return value(std::string_view(text)); }
    Json& value(bool flag) { return raw(flag ? "true" : "false"); }
    Json& value(std::integral auto number) { return raw(std::to_string(number)); }

    template <typename Value>
    Json& field(std::string_view name, const Value& content) {
        return key(name).value(content);
    }

    const std::string& text() const { return text_; }

private:
    Json& open(char bracket) {
        separate();
        text_ += bracket;
        needsComma_ = false;
        return *this;
    }
    Json& close(char bracket) {
        text_ += bracket;
        needsComma_ = true;
        return *this;
    }
    Json& raw(std::string_view literal) {
        separate();
        text_ += literal;
        return *this;
    }
    void separate() {
        if (needsComma_) text_ += ',';
        needsComma_ = true;
    }
    void quote(std::string_view text) {
        constexpr char kHex[] = "0123456789abcdef";
        text_ += '"';
        for (const char c : text) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte < 0x20 || c == '"' || c == '\\' || c == '<' || c == '>') {
                text_ += "\\u00";
                text_ += kHex[byte >> 4];
                text_ += kHex[byte & 15];
            } else {
                text_ += c;
            }
        }
        text_ += '"';
    }

    std::string text_;
    bool needsComma_ = false;
};

}  // namespace vigil
