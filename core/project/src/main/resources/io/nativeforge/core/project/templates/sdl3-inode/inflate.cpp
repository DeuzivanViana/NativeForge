// A streaming DEFLATE decoder (RFC 1951) and gzip reader (RFC 1952).
//
// DEFLATE data is a series of blocks. Each block is stored as is, or Huffman coded with either
// a fixed code or a code described at the start of the block. Codes stand for literal bytes,
// the end of the block, or "copy <length> bytes from <distance> bytes back" (LZ77), so the
// decoder keeps the last 32 KB of output in a ring buffer.
//
// Huffman codes are decoded with a 1024-entry table indexed by the next 10 bits, which covers
// almost every code in practice; longer codes (up to 15 bits) fall back to walking the
// canonical code one bit at a time, as zlib's reference decoder "puff" does.
#include "inflate.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>

namespace inode::deflate {

// ---------------------------------------------------------------- CRC-32

uint32_t crc32(uint32_t crc, const void* data, size_t size) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    auto bytes = static_cast<const uint8_t*>(data);
    crc = ~crc;
    for (size_t i = 0; i < size; i++) crc = table[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

bool MemorySink::write(const uint8_t* data, size_t size) {
    size_t room = limit_ - std::min(limit_, bytes.size());
    bytes.insert(bytes.end(), data, data + std::min(size, room));
    return size <= room;
}

// ---------------------------------------------------------------- bits and bytes

bool BitReader::fill() {
    if (ended_ || failed_) return false;
    long count = source_.read(buffer_, sizeof buffer_);
    if (count < 0) failed_ = true;
    if (count <= 0) {
        ended_ = true;
        return false;
    }
    position_ = 0;
    size_ = static_cast<size_t>(count);
    return true;
}

bool BitReader::need(int count) {
    while (available_ < count) {
        if (position_ == size_ && !fill()) return false;
        bits_ |= static_cast<uint64_t>(buffer_[position_++]) << available_;
        available_ += 8;
    }
    return true;
}

bool BitReader::readByte(uint8_t& byte) {
    if (available_ >= 8) {
        byte = static_cast<uint8_t>(bits_);
        drop(8);
        return true;
    }
    if (position_ == size_ && !fill()) return false;
    byte = buffer_[position_++];
    return true;
}

bool BitReader::readBytes(uint8_t* out, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (!readByte(out[i])) return false;
    }
    return true;
}

bool BitReader::atEnd() {
    return available_ == 0 && position_ == size_ && !fill();
}

namespace {

constexpr int kMaxBits = 15;   // longest code DEFLATE allows
constexpr int kFastBits = 10;  // bits looked up in one step
constexpr size_t kWindow = 32768;

// ---------------------------------------------------------------- Huffman codes

struct Huffman {
    uint16_t count[kMaxBits + 1];  // number of codes of each length
    uint16_t symbol[288];          // symbols ordered by code
    uint16_t fast[1 << kFastBits]; // (symbol << 4) | length for codes up to kFastBits; 0 = longer
};

uint32_t reverseBits(uint32_t code, int length) {
    uint32_t out = 0;
    for (int i = 0; i < length; i++) {
        out = (out << 1) | (code & 1);
        code >>= 1;
    }
    return out;
}

// Builds the canonical code from code lengths. False when the lengths describe an impossible
// (over-subscribed) code. Incomplete codes are allowed: an unused pattern just fails to decode.
bool build(Huffman& h, const uint8_t* lengths, int symbols) {
    std::fill(std::begin(h.count), std::end(h.count), 0);
    std::fill(std::begin(h.fast), std::end(h.fast), 0);
    for (int s = 0; s < symbols; s++) h.count[lengths[s]]++;
    h.count[0] = 0;
    int left = 1;
    for (int length = 1; length <= kMaxBits; length++) {
        left = (left << 1) - h.count[length];
        if (left < 0) return false;
    }
    uint16_t offset[kMaxBits + 2] = {};
    for (int length = 1; length <= kMaxBits; length++) offset[length + 1] = static_cast<uint16_t>(offset[length] + h.count[length]);
    uint32_t next[kMaxBits + 1] = {};
    uint32_t code = 0;
    for (int length = 1; length <= kMaxBits; length++) {
        code = (code + h.count[length - 1]) << 1;
        next[length] = code;
    }
    for (int s = 0; s < symbols; s++) {
        int length = lengths[s];
        if (length == 0) continue;
        h.symbol[offset[length]++] = static_cast<uint16_t>(s);
        uint32_t reversed = reverseBits(next[length]++, length);
        if (length <= kFastBits) {
            for (uint32_t i = reversed; i < (1u << kFastBits); i += 1u << length) {
                h.fast[i] = static_cast<uint16_t>((s << 4) | length);
            }
        }
    }
    return true;
}

// The next symbol, or -1 when the input ended or the bits match no code.
int decode(BitReader& in, const Huffman& h) {
    in.need(kFastBits);  // may come up short at the very end; peek() then pads with zeros
    uint16_t entry = h.fast[in.peek(kFastBits)];
    if (entry != 0) {
        int length = entry & 15;
        if (length > in.available()) return -1;
        in.drop(length);
        return entry >> 4;
    }
    int code = 0, first = 0, index = 0;
    for (int length = 1; length <= kMaxBits; length++) {
        if (!in.need(1)) return -1;
        code |= static_cast<int>(in.peek(1));
        in.drop(1);
        int count = h.count[length];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

bool bits(BitReader& in, int count, uint32_t& value) {
    if (count == 0) {
        value = 0;
        return true;
    }
    if (!in.need(count)) return false;
    value = in.peek(count);
    in.drop(count);
    return true;
}

// ---------------------------------------------------------------- output window

// The last 64 KB of output in a ring. Bytes go to the sink 32 KB at a time, so the 32 KB a
// back-reference may reach are always still in the ring.
class Window {
public:
    Window(Sink& sink, const std::atomic<bool>* cancel) : sink_(sink), cancel_(cancel), ring_(new uint8_t[kRing]) {}

    bool put(uint8_t byte) {
        ring_[total_ & kMask] = byte;
        total_++;
        return total_ - flushed_ < kWindow || flush();
    }

    // Copies `length` bytes from `distance` back; false if that is before the start.
    bool copy(uint32_t distance, uint32_t length, bool& tooFar) {
        if (distance > total_) {
            tooFar = true;
            return false;
        }
        for (uint32_t i = 0; i < length; i++) {
            if (!put(ring_[(total_ - distance) & kMask])) return false;
        }
        return true;
    }

    bool flush() {
        size_t count = static_cast<size_t>(total_ - flushed_);
        size_t start = static_cast<size_t>(flushed_ & kMask);
        flushed_ = total_;
        if (count > 0 && !sink_.write(ring_.get() + start, count)) {
            stopped_ = true;
            return false;
        }
        if (cancel_ != nullptr && cancel_->load(std::memory_order_relaxed)) {
            cancelled_ = true;
            return false;
        }
        return true;
    }

    bool stopped() const { return stopped_; }
    bool cancelled() const { return cancelled_; }

private:
    static constexpr size_t kRing = 65536, kMask = kRing - 1;
    Sink& sink_;
    const std::atomic<bool>* cancel_;
    std::unique_ptr<uint8_t[]> ring_;
    uint64_t total_ = 0, flushed_ = 0;
    bool stopped_ = false, cancelled_ = false;
};

const uint16_t kLengthBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                  35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistanceBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
                                    513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistanceExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

enum class Step { Ok, Stop, Corrupt, Truncated, TooFar };

// One Huffman-coded block, up to and including its end-of-block code.
Step codes(BitReader& in, Window& out, const Huffman& literals, const Huffman& distances) {
    for (;;) {
        int symbol = decode(in, literals);
        if (symbol < 0) return in.available() == 0 ? Step::Truncated : Step::Corrupt;
        if (symbol < 256) {
            if (!out.put(static_cast<uint8_t>(symbol))) return Step::Stop;
            continue;
        }
        if (symbol == 256) return Step::Ok;
        symbol -= 257;
        if (symbol >= 29) return Step::Corrupt;
        uint32_t extra;
        if (!bits(in, kLengthExtra[symbol], extra)) return Step::Truncated;
        uint32_t length = kLengthBase[symbol] + extra;
        int code = decode(in, distances);
        if (code < 0) return Step::Truncated;
        if (code >= 30) return Step::Corrupt;
        if (!bits(in, kDistanceExtra[code], extra)) return Step::Truncated;
        bool tooFar = false;
        if (!out.copy(kDistanceBase[code] + extra, length, tooFar)) return tooFar ? Step::TooFar : Step::Stop;
    }
}

const Huffman& fixedLiterals() {
    static const Huffman h = [] {
        uint8_t lengths[288];
        std::fill(lengths, lengths + 144, 8);
        std::fill(lengths + 144, lengths + 256, 9);
        std::fill(lengths + 256, lengths + 280, 7);
        std::fill(lengths + 280, lengths + 288, 8);
        Huffman out;
        build(out, lengths, 288);
        return out;
    }();
    return h;
}

const Huffman& fixedDistances() {
    static const Huffman h = [] {
        uint8_t lengths[30];
        std::fill(lengths, lengths + 30, 5);
        Huffman out;
        build(out, lengths, 30);
        return out;
    }();
    return h;
}

// Reads the code lengths at the start of a dynamic block and builds its two codes.
Step dynamicCodes(BitReader& in, Huffman& literals, Huffman& distances) {
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint32_t hlit, hdist, hclen;
    if (!bits(in, 5, hlit) || !bits(in, 5, hdist) || !bits(in, 4, hclen)) return Step::Truncated;
    hlit += 257;
    hdist += 1;
    hclen += 4;
    if (hlit > 286 || hdist > 30) return Step::Corrupt;

    uint8_t lengths[320] = {};
    for (uint32_t i = 0; i < hclen; i++) {
        uint32_t value;
        if (!bits(in, 3, value)) return Step::Truncated;
        lengths[order[i]] = static_cast<uint8_t>(value);
    }
    Huffman lengthCode;
    if (!build(lengthCode, lengths, 19)) return Step::Corrupt;

    std::fill(std::begin(lengths), std::end(lengths), 0);
    uint32_t index = 0;
    while (index < hlit + hdist) {
        int symbol = decode(in, lengthCode);
        if (symbol < 0) return Step::Corrupt;
        if (symbol < 16) {
            lengths[index++] = static_cast<uint8_t>(symbol);
            continue;
        }
        uint8_t value = 0;
        uint32_t repeat;
        if (symbol == 16) {
            if (index == 0) return Step::Corrupt;  // nothing to repeat
            value = lengths[index - 1];
            if (!bits(in, 2, repeat)) return Step::Truncated;
            repeat += 3;
        } else if (symbol == 17) {
            if (!bits(in, 3, repeat)) return Step::Truncated;
            repeat += 3;
        } else {
            if (!bits(in, 7, repeat)) return Step::Truncated;
            repeat += 11;
        }
        if (index + repeat > hlit + hdist) return Step::Corrupt;
        while (repeat-- > 0) lengths[index++] = value;
    }
    if (lengths[256] == 0) return Step::Corrupt;  // no end-of-block code
    if (!build(literals, lengths, static_cast<int>(hlit))) return Step::Corrupt;
    if (!build(distances, lengths + hlit, static_cast<int>(hdist))) return Step::Corrupt;
    return Step::Ok;
}

}  // namespace

Status inflate(BitReader& in, Sink& sink, const std::atomic<bool>* cancel, bool* stopped) {
    Window out(sink, cancel);
    auto dynamic = std::make_unique<Huffman[]>(2);
    bool last = false;
    while (!last) {
        uint32_t header;
        if (!bits(in, 3, header)) return Status::failure(in.failed() ? in.error() : "Compressed data is cut short");
        last = header & 1;
        Step step = Step::Ok;
        switch (header >> 1) {
            case 0: {  // stored: LEN, NLEN (its complement), then LEN raw bytes
                in.alignToByte();
                uint8_t sizes[4];
                if (!in.readBytes(sizes, 4)) {
                    step = Step::Truncated;
                    break;
                }
                uint16_t length = static_cast<uint16_t>(sizes[0] | sizes[1] << 8);
                uint16_t check = static_cast<uint16_t>(sizes[2] | sizes[3] << 8);
                if (length != static_cast<uint16_t>(~check)) {
                    step = Step::Corrupt;
                    break;
                }
                for (uint32_t i = 0; i < length && step == Step::Ok; i++) {
                    uint8_t byte;
                    if (!in.readByte(byte)) step = Step::Truncated;
                    else if (!out.put(byte)) step = Step::Stop;
                }
                break;
            }
            case 1:
                step = codes(in, out, fixedLiterals(), fixedDistances());
                break;
            case 2:
                step = dynamicCodes(in, dynamic[0], dynamic[1]);
                if (step == Step::Ok) step = codes(in, out, dynamic[0], dynamic[1]);
                break;
            default:
                step = Step::Corrupt;
                break;
        }
        if (step == Step::Ok && last && !out.flush()) step = Step::Stop;
        switch (step) {
            case Step::Ok:
                break;
            case Step::Stop:
                if (out.cancelled()) return Status::cancelled();
                if (stopped != nullptr) *stopped = true;
                return Status::success();
            case Step::Truncated:
                return Status::failure(in.failed() ? in.error() : "Compressed data is cut short");
            case Step::TooFar:
                return Status::failure("Corrupt compressed data (reference before the start)");
            case Step::Corrupt:
                return Status::failure("Corrupt compressed data");
        }
        if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) return Status::cancelled();
    }
    return Status::success();
}

// ---------------------------------------------------------------- gzip

bool isGzip(const uint8_t* bytes, size_t size) {
    return size >= 3 && bytes[0] == 0x1F && bytes[1] == 0x8B && bytes[2] == 8;
}

namespace {

// Passes data on while keeping the CRC-32 and length a gzip trailer is checked against.
class CheckedSink : public Sink {
public:
    explicit CheckedSink(Sink& next) : next_(next) {}
    bool write(const uint8_t* data, size_t size) override {
        crc = crc32(crc, data, size);
        length += size;
        return next_.write(data, size);
    }
    uint32_t crc = 0;
    uint64_t length = 0;

private:
    Sink& next_;
};

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

bool skipZeroTerminated(BitReader& in, std::string* text) {
    uint8_t byte;
    while (in.readByte(byte)) {
        if (byte == 0) return true;
        if (text != nullptr && text->size() < 1024) *text += static_cast<char>(byte);
    }
    return false;
}

}  // namespace

Status gunzip(Source& source, Sink& sink, const std::atomic<bool>* cancel, GzipHeader* header) {
    BitReader in(source);
    for (int member = 0;; member++) {
        if (member > 0 && in.atEnd()) return Status::success();
        uint8_t h[10];
        if (!in.readBytes(h, sizeof h)) {
            if (member > 0) return Status::success();
            return Status::failure(in.failed() ? in.error() : "Not a gzip file (too short)");
        }
        if (h[0] != 0x1F || h[1] != 0x8B) {
            // Some tools pad a .gz with zeros after the last member; that is not an error.
            if (member > 0) return Status::success();
            return Status::failure("Not a gzip file");
        }
        if (h[2] != 8) return Status::failure("Unknown gzip compression method");
        uint8_t flags = h[3];
        std::string name;
        if (flags & 0x04) {  // FEXTRA
            uint8_t size[2];
            if (!in.readBytes(size, 2)) return Status::failure("gzip header is cut short");
            for (int i = 0, n = size[0] | size[1] << 8; i < n; i++) {
                uint8_t skip;
                if (!in.readByte(skip)) return Status::failure("gzip header is cut short");
            }
        }
        if ((flags & 0x08) && !skipZeroTerminated(in, &name)) return Status::failure("gzip header is cut short");
        if ((flags & 0x10) && !skipZeroTerminated(in, nullptr)) return Status::failure("gzip header is cut short");
        if (flags & 0x02) {  // FHCRC
            uint8_t crc[2];
            if (!in.readBytes(crc, 2)) return Status::failure("gzip header is cut short");
        }
        if (member == 0 && header != nullptr) {
            header->name = name;
            header->modified = le32(h + 4);
        }

        CheckedSink checked(sink);
        bool stopped = false;
        Status status = inflate(in, checked, cancel, &stopped);
        if (!status.ok() || stopped) return status;
        in.alignToByte();
        uint8_t trailer[8];
        if (!in.readBytes(trailer, sizeof trailer)) return Status::failure("gzip file is cut short (no trailer)");
        if (le32(trailer) != checked.crc) return Status::failure("CRC-32 mismatch: the data is damaged");
        if (le32(trailer + 4) != static_cast<uint32_t>(checked.length)) return Status::failure("Length mismatch: the data is damaged");
    }
}

}  // namespace inode::deflate
