// Numbers and texts as bytes, little end first. Reading never goes past the end: it fails and stays failed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace vigil::link {

class ByteWriter {
public:
    template <typename Number>
    ByteWriter& number(Number value) {
        static_assert(std::is_integral_v<Number>);
        auto rest = static_cast<uint64_t>(value);
        for (size_t i = 0; i < sizeof(Number); i++, rest >>= 8) bytes_.push_back(static_cast<uint8_t>(rest));
        return *this;
    }
    ByteWriter& raw(const void* data, size_t size) {
        const auto* from = static_cast<const uint8_t*>(data);
        bytes_.insert(bytes_.end(), from, from + size);
        return *this;
    }
    // At most 255 bytes of it.
    ByteWriter& text(const std::string& value) {
        const size_t size = value.size() < 255 ? value.size() : 255;
        return number(static_cast<uint8_t>(size)).raw(value.data(), size);
    }
    std::vector<uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<uint8_t> bytes_;
};

class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t size) : at_(data), left_(size) {}
    explicit ByteReader(const std::vector<uint8_t>& bytes) : ByteReader(bytes.data(), bytes.size()) {}

    template <typename Number>
    Number number() {
        static_assert(std::is_integral_v<Number>);
        uint8_t bytes[sizeof(Number)] = {};
        raw(bytes, sizeof bytes);
        uint64_t value = 0;
        for (size_t i = sizeof bytes; i-- > 0;) value = value << 8 | bytes[i];
        return static_cast<Number>(value);
    }
    void raw(void* out, size_t size) {
        if (!take(size)) return;
        std::memcpy(out, at_ - size, size);
    }
    std::string text() {
        const size_t size = number<uint8_t>();
        return take(size) ? std::string(reinterpret_cast<const char*>(at_ - size), size) : std::string();
    }
    bool ok() const { return ok_; }
    // Everything was read, and nothing was missing.
    bool finished() const { return ok_ && left_ == 0; }

private:
    bool take(size_t size) {
        ok_ = ok_ && size <= left_;
        if (!ok_) return false;
        at_ += size;
        left_ -= size;
        return true;
    }

    const uint8_t* at_;
    size_t left_;
    bool ok_ = true;
};

}  // namespace vigil::link
