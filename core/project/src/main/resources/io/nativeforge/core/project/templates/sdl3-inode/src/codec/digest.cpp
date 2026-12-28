#include "codec/digest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

#include "base/format.h"
#include "codec/crc32.h"

namespace inode::codec {
namespace {

class Crc32 final : public Digest {
public:
    const char* name() const override { return "CRC-32"; }
    void add(const uint8_t* data, size_t size) override { crc_ = crc32(crc_, data, size); }
    std::string finish() override { return format("%08x", crc_); }

private:
    uint32_t crc_ = 0;
};

// What MD5 (RFC 1321) and SHA (FIPS 180-4) share: 64-byte blocks, and a last one with a 1 bit and the length.
template <size_t Words, std::endian Order>
class BlockDigest : public Digest {
public:
    void add(const uint8_t* data, size_t size) final {
        length_ += size;
        while (size > 0) {
            const size_t taken = std::min(size, kBlock - used_);
            std::memcpy(block_.data() + used_, data, taken);
            used_ += taken;
            data += taken;
            size -= taken;
            if (used_ == kBlock) endBlock();
        }
    }

    std::string finish() final {
        const uint64_t bits = length_ * 8;
        const uint8_t one = 0x80, zero = 0;
        add(&one, 1);
        while (used_ != kBlock - sizeof bits) add(&zero, 1);
        std::array<uint8_t, sizeof bits> tail;
        for (size_t i = 0; i < tail.size(); i++) tail[i] = static_cast<uint8_t>(bits >> shiftOf(i, tail.size()));
        add(tail.data(), tail.size());
        std::string text;
        for (const uint32_t word : state_) {
            for (size_t i = 0; i < 4; i++) text += format("%02x", word >> shiftOf(i, 4) & 0xFF);
        }
        return text;
    }

protected:
    using State = std::array<uint32_t, Words>;
    using Block = std::array<uint32_t, 16>;

    explicit BlockDigest(const State& initial) : state_(initial) {}
    // The new state after one block, before the old one is added to it.
    virtual State transform(State state, const Block& block) const = 0;

private:
    static constexpr size_t kBlock = 64;

    static size_t shiftOf(size_t byte, size_t size) { return 8 * (Order == std::endian::little ? byte : size - 1 - byte); }

    void endBlock() {
        Block words{};
        for (size_t i = 0; i < kBlock; i++) words[i / 4] |= static_cast<uint32_t>(block_[i]) << shiftOf(i % 4, 4);
        const State next = transform(state_, words);
        for (size_t i = 0; i < Words; i++) state_[i] += next[i];
        used_ = 0;
    }

    State state_;
    std::array<uint8_t, kBlock> block_{};
    size_t used_ = 0;
    uint64_t length_ = 0;
};

class Md5 final : public BlockDigest<4, std::endian::little> {
public:
    Md5() : BlockDigest({0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476}) {}
    const char* name() const override { return "MD5"; }

private:
    State transform(State s, const Block& block) const override {
        static constexpr int kRotations[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
        static constexpr uint32_t kSines[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1,
            0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453,
            0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942,
            0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
            0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d,
            0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        auto [a, b, c, d] = s;
        for (uint32_t i = 0; i < 64; i++) {
            uint32_t mixed = 0, word = 0;
            switch (i / 16) {
                case 0: mixed = (b & c) | (~b & d); word = i; break;
                case 1: mixed = (d & b) | (~d & c); word = 5 * i + 1; break;
                case 2: mixed = b ^ c ^ d; word = 3 * i + 5; break;
                default: mixed = c ^ (b | ~d); word = 7 * i; break;
            }
            const uint32_t next = b + std::rotl(a + mixed + kSines[i] + block[word % 16], kRotations[i / 16][i % 4]);
            a = d;
            d = c;
            c = b;
            b = next;
        }
        return {a, b, c, d};
    }
};

class Sha1 final : public BlockDigest<5, std::endian::big> {
public:
    Sha1() : BlockDigest({0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0}) {}
    const char* name() const override { return "SHA-1"; }

private:
    State transform(State s, const Block& block) const override {
        std::array<uint32_t, 80> w;
        std::copy(block.begin(), block.end(), w.begin());
        for (size_t i = 16; i < w.size(); i++) w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        auto [a, b, c, d, e] = s;
        for (size_t i = 0; i < w.size(); i++) {
            uint32_t mixed = 0, constant = 0;
            switch (i / 20) {
                case 0: mixed = (b & c) | (~b & d); constant = 0x5a827999; break;
                case 1: mixed = b ^ c ^ d; constant = 0x6ed9eba1; break;
                case 2: mixed = (b & c) | (b & d) | (c & d); constant = 0x8f1bbcdc; break;
                default: mixed = b ^ c ^ d; constant = 0xca62c1d6; break;
            }
            const uint32_t next = std::rotl(a, 5) + mixed + e + constant + w[i];
            e = d;
            d = c;
            c = std::rotl(b, 30);
            b = a;
            a = next;
        }
        return {a, b, c, d, e};
    }
};

class Sha256 final : public BlockDigest<8, std::endian::big> {
public:
    Sha256() : BlockDigest({0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}) {}
    const char* name() const override { return "SHA-256"; }

private:
    State transform(State s, const Block& block) const override {
        static constexpr uint32_t kConstants[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::array<uint32_t, 64> w;
        std::copy(block.begin(), block.end(), w.begin());
        for (size_t i = 16; i < w.size(); i++) {
            const uint32_t small = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ w[i - 15] >> 3;
            const uint32_t large = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ w[i - 2] >> 10;
            w[i] = w[i - 16] + small + w[i - 7] + large;
        }
        for (size_t i = 0; i < w.size(); i++) {
            auto& [a, b, c, d, e, f, g, h] = s;
            const uint32_t choice = (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) + ((e & f) ^ (~e & g));
            const uint32_t majority = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            const uint32_t first = h + choice + kConstants[i] + w[i];
            s = {first + majority, a, b, c, d + first, e, f, g};
        }
        return s;
    }
};

}  // namespace

std::vector<std::unique_ptr<Digest>> standardDigests() {
    std::vector<std::unique_ptr<Digest>> digests;
    digests.push_back(std::make_unique<Crc32>());
    digests.push_back(std::make_unique<Md5>());
    digests.push_back(std::make_unique<Sha1>());
    digests.push_back(std::make_unique<Sha256>());
    return digests;
}

}  // namespace inode::codec
