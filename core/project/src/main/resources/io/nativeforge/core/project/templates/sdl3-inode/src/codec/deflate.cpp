// DEFLATE works in two steps. LZ77 replaces a string seen in the last 32 KB by "copy <length> bytes from
// <distance> bytes back"; then the most frequent symbols get the shortest Huffman codes. The input is cut into
// blocks, each with codes made for it.
#include "codec/deflate.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace inode::codec {
namespace {

constexpr size_t kWindow = 32768;
constexpr size_t kBuffer = kWindow * 4;
constexpr size_t kShortestMatch = 3, kLongestMatch = 258;
constexpr int kChainLimit = 64;          // earlier strings compared for each position
constexpr size_t kGoodEnough = 64;       // a match this long is taken without looking further
constexpr size_t kBlockSymbols = 32768;  // literals and matches per block
constexpr int kHashBits = 15;
constexpr int kNone = -1;

constexpr int kEndOfBlock = 256, kFirstLength = 257;
constexpr int kLiterals = 286, kDistances = 30, kCodeLengths = 19;
constexpr int kLongestCode = 15, kLongestLengthCode = 7;

constexpr std::array<uint16_t, 29> kLengthBase{3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                              31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<uint8_t, 29> kLengthExtra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<uint16_t, 30> kDistanceBase{1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                                193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<uint8_t, 30> kDistanceExtra{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
constexpr std::array<uint8_t, kCodeLengths> kCodeLengthOrder{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

template <typename Table>
int codeFor(const Table& base, size_t value) {
    return static_cast<int>(std::upper_bound(base.begin(), base.end(), value) - base.begin()) - 1;
}

// ---------------------------------------------------------------- bits

class BitWriter {
public:
    explicit BitWriter(Sink& sink) : sink_(sink) {}

    void put(uint32_t value, int count) {
        bits_ |= static_cast<uint64_t>(value) << used_;
        used_ += count;
        while (used_ >= 8) {
            bytes_.push_back(static_cast<uint8_t>(bits_));
            bits_ >>= 8;
            used_ -= 8;
        }
        if (bytes_.size() >= kFlushAt) flush();
    }
    void finish() {
        if (used_ > 0) put(0, 8 - used_);
        flush();
    }
    bool stopped() const { return stopped_; }

private:
    static constexpr size_t kFlushAt = 1 << 16;

    void flush() {
        if (!bytes_.empty() && !stopped_) stopped_ = !sink_.write(bytes_.data(), bytes_.size());
        bytes_.clear();
    }

    Sink& sink_;
    std::vector<uint8_t> bytes_;
    uint64_t bits_ = 0;
    int used_ = 0;
    bool stopped_ = false;
};

// ---------------------------------------------------------------- Huffman codes

struct Code {
    std::vector<uint8_t> lengths;
    std::vector<uint16_t> bits;  // the code reversed, as DEFLATE sends it

    void write(BitWriter& out, int symbol) const {
        out.put(bits[static_cast<size_t>(symbol)], lengths[static_cast<size_t>(symbol)]);
    }
};

// The depth of every used symbol in the Huffman tree.
std::vector<uint8_t> treeDepths(const std::vector<uint32_t>& counts) {
    struct Node {
        uint64_t weight;
        int parent;
    };
    std::vector<Node> nodes;
    std::vector<size_t> symbols;
    for (size_t i = 0; i < counts.size(); i++) {
        if (counts[i] == 0) continue;
        nodes.push_back({counts[i], kNone});
        symbols.push_back(i);
    }
    using Entry = std::pair<uint64_t, int>;
    std::vector<Entry> heap;
    for (size_t i = 0; i < nodes.size(); i++) heap.emplace_back(nodes[i].weight, static_cast<int>(i));
    const auto lightestFirst = std::greater<Entry>();
    std::make_heap(heap.begin(), heap.end(), lightestFirst);
    const auto takeLightest = [&] {
        std::pop_heap(heap.begin(), heap.end(), lightestFirst);
        const int node = heap.back().second;
        heap.pop_back();
        return node;
    };
    while (heap.size() > 1) {
        const int first = takeLightest(), second = takeLightest(), parent = static_cast<int>(nodes.size());
        nodes.push_back({nodes[static_cast<size_t>(first)].weight + nodes[static_cast<size_t>(second)].weight, kNone});
        nodes[static_cast<size_t>(first)].parent = nodes[static_cast<size_t>(second)].parent = parent;
        heap.emplace_back(nodes.back().weight, parent);
        std::push_heap(heap.begin(), heap.end(), lightestFirst);
    }
    std::vector<uint8_t> depths(counts.size(), 0);
    for (size_t i = 0; i < symbols.size(); i++) {
        uint8_t depth = 0;
        for (int node = nodes[i].parent; node != kNone; node = nodes[static_cast<size_t>(node)].parent) depth++;
        depths[symbols[i]] = std::max<uint8_t>(depth, 1);
    }
    return depths;
}

Code makeCode(std::vector<uint32_t> counts, int longest) {
    // Decoders want at least two codes.
    for (size_t i = 0; std::count_if(counts.begin(), counts.end(), [](uint32_t n) { return n > 0; }) < 2; i++) {
        if (counts[i] == 0) counts[i] = 1;
    }
    Code code;
    code.lengths = treeDepths(counts);
    // A tree that is too deep gets flatter as the counts get closer to each other.
    while (*std::max_element(code.lengths.begin(), code.lengths.end()) > longest) {
        for (uint32_t& count : counts) count = count == 0 ? 0 : count / 2 + 1;
        code.lengths = treeDepths(counts);
    }
    // Canonical codes: numbered by length, then by symbol.
    code.bits.resize(counts.size());
    uint32_t next = 0;
    for (int length = 1; length <= longest; length++) {
        for (size_t symbol = 0; symbol < counts.size(); symbol++) {
            if (code.lengths[symbol] != length) continue;
            for (int bit = 0; bit < length; bit++) {
                if (next >> bit & 1) code.bits[symbol] |= static_cast<uint16_t>(1 << (length - 1 - bit));
            }
            next++;
        }
        next <<= 1;
    }
    return code;
}

// ---------------------------------------------------------------- blocks

class BlockWriter {
public:
    explicit BlockWriter(BitWriter& out) : out_(out) { reset(); }

    void literal(uint8_t byte) {
        symbols_.push_back({byte, 0});
        literalCounts_[byte]++;
    }
    void match(size_t length, size_t distance) {
        symbols_.push_back({static_cast<uint16_t>(length), static_cast<uint16_t>(distance)});
        literalCounts_[static_cast<size_t>(kFirstLength + codeFor(kLengthBase, length))]++;
        distanceCounts_[static_cast<size_t>(codeFor(kDistanceBase, distance))]++;
    }
    bool full() const { return symbols_.size() >= kBlockSymbols; }

    void write(bool last) {
        literalCounts_[kEndOfBlock]++;
        const Code literals = makeCode(literalCounts_, kLongestCode), distances = makeCode(distanceCounts_, kLongestCode);
        out_.put(last ? 1 : 0, 1);
        out_.put(2, 2);  // a block with its own codes
        writeCodes(literals, distances);
        for (const Symbol& symbol : symbols_) writeSymbol(symbol, literals, distances);
        literals.write(out_, kEndOfBlock);
        reset();
    }

private:
    struct Symbol {
        uint16_t value;     // a byte, or the length of a match
        uint16_t distance;  // 0 for a byte
    };

    void reset() {
        symbols_.clear();
        literalCounts_.assign(kLiterals, 0);
        distanceCounts_.assign(kDistances, 0);
    }

    void writeSymbol(const Symbol& symbol, const Code& literals, const Code& distances) {
        if (symbol.distance == 0) {
            literals.write(out_, symbol.value);
            return;
        }
        const int length = codeFor(kLengthBase, symbol.value), distance = codeFor(kDistanceBase, symbol.distance);
        const auto l = static_cast<size_t>(length), d = static_cast<size_t>(distance);
        literals.write(out_, kFirstLength + length);
        out_.put(static_cast<uint32_t>(symbol.value - kLengthBase[l]), kLengthExtra[l]);
        distances.write(out_, distance);
        out_.put(static_cast<uint32_t>(symbol.distance - kDistanceBase[d]), kDistanceExtra[d]);
    }

    // The code lengths of both codes, themselves run-length and Huffman coded.
    void writeCodes(const Code& literals, const Code& distances) {
        std::vector<uint8_t> lengths = literals.lengths;
        lengths.insert(lengths.end(), distances.lengths.begin(), distances.lengths.end());
        struct Run {
            int symbol, extra, extraBits;
        };
        std::vector<Run> runs;
        for (size_t at = 0; at < lengths.size();) {
            const uint8_t length = lengths[at];
            size_t count = 1;
            while (at + count < lengths.size() && lengths[at + count] == length) count++;
            at += count;
            if (length != 0) {
                runs.push_back({length, 0, 0});
                count--;
            }
            while (count >= 3) {
                const size_t most = length != 0 ? 6 : count > 10 ? 138 : 10, taken = std::min(count, most);
                if (length != 0) runs.push_back({16, static_cast<int>(taken - 3), 2});
                else if (most == 10) runs.push_back({17, static_cast<int>(taken - 3), 3});
                else runs.push_back({18, static_cast<int>(taken - 11), 7});
                count -= taken;
            }
            for (; count > 0; count--) runs.push_back({length, 0, 0});
        }
        std::vector<uint32_t> counts(kCodeLengths, 0);
        for (const Run& run : runs) counts[static_cast<size_t>(run.symbol)]++;
        const Code code = makeCode(counts, kLongestLengthCode);
        size_t sent = kCodeLengths;
        while (sent > 4 && code.lengths[kCodeLengthOrder[sent - 1]] == 0) sent--;
        out_.put(kLiterals - 257, 5);
        out_.put(kDistances - 1, 5);
        out_.put(static_cast<uint32_t>(sent - 4), 4);
        for (size_t i = 0; i < sent; i++) out_.put(code.lengths[kCodeLengthOrder[i]], 3);
        for (const Run& run : runs) {
            code.write(out_, run.symbol);
            out_.put(static_cast<uint32_t>(run.extra), run.extraBits);
        }
    }

    BitWriter& out_;
    std::vector<Symbol> symbols_;
    std::vector<uint32_t> literalCounts_, distanceCounts_;
};

// ---------------------------------------------------------------- earlier strings

struct Match {
    size_t length = 0, distance = 0;
};

// The input around the current position, and where each three bytes were seen before.
class History {
public:
    History() : bytes_(kBuffer), heads_(size_t{1} << kHashBits, kNone), previous_(kBuffer, kNone) {}

    // Reads until the buffer is full or the input ends; false on a read error.
    bool fill(Source& in) {
        if (at_ >= kBuffer - kLongestMatch) slide();
        while (!ended_ && end_ < kBuffer) {
            const long count = in.read(bytes_.data() + end_, kBuffer - end_);
            if (count < 0) return false;
            if (count == 0) ended_ = true;
            end_ += static_cast<size_t>(count);
        }
        return true;
    }
    size_t ahead() const { return end_ - at_; }
    bool ended() const { return ended_; }
    uint8_t current() const { return bytes_[at_]; }

    void advance(size_t count) {
        for (; count > 0; count--, at_++) {
            if (ahead() < kShortestMatch) continue;
            int& head = heads_[hash()];
            previous_[at_] = head;
            head = static_cast<int>(at_);
        }
    }

    Match longestMatch() const {
        Match best;
        const size_t most = std::min(ahead(), kLongestMatch);
        if (most < kShortestMatch) return best;
        int candidate = heads_[hash()];
        for (int tries = 0; candidate != kNone && tries < kChainLimit; tries++) {
            const auto from = static_cast<size_t>(candidate);
            if (at_ - from > kWindow) break;
            const size_t length = commonLength(from, most);
            if (length > best.length) best = {length, at_ - from};
            if (best.length >= std::min(kGoodEnough, most)) break;
            candidate = previous_[from];
        }
        return best.length >= kShortestMatch ? best : Match{};
    }

private:
    size_t hash() const {
        const uint32_t three = bytes_[at_] | bytes_[at_ + 1] << 8 | static_cast<uint32_t>(bytes_[at_ + 2]) << 16;
        return three * 2654435761u >> (32 - kHashBits);
    }
    size_t commonLength(size_t from, size_t most) const {
        size_t length = 0;
        while (length < most && bytes_[from + length] == bytes_[at_ + length]) length++;
        return length;
    }
    // Drops what is too far back to be copied from.
    void slide() {
        const size_t dropped = at_ - kWindow;
        std::memmove(bytes_.data(), bytes_.data() + dropped, end_ - dropped);
        const auto moved = [dropped](int position) { return position < static_cast<int>(dropped) ? kNone : position - static_cast<int>(dropped); };
        for (int& head : heads_) head = moved(head);
        for (size_t i = dropped; i < at_; i++) previous_[i - dropped] = moved(previous_[i]);
        at_ -= dropped;
        end_ -= dropped;
    }

    std::vector<uint8_t> bytes_;
    std::vector<int> heads_, previous_;
    size_t at_ = 0, end_ = 0;
    bool ended_ = false;
};

}  // namespace

Status deflate(Source& in, Sink& sink, const std::atomic<bool>* cancel) {
    BitWriter out(sink);
    BlockWriter block(out);
    History history;
    Match pending;  // found one position earlier: used unless the next position has a longer one
    uint8_t pendingByte = 0;
    bool hasPending = false;
    for (;;) {
        if (history.ahead() <= kLongestMatch && !history.ended() && !history.fill(in)) return Status::failure(in.error());
        if (history.ahead() == 0) break;
        const Match match = pending.length >= kGoodEnough ? Match{} : history.longestMatch();
        if (pending.length > 0 && pending.length >= match.length) {
            block.match(pending.length, pending.distance);
            history.advance(pending.length - 1);  // its first byte was passed already
            pending = {};
            hasPending = false;
        } else {
            if (hasPending) block.literal(pendingByte);
            pending = match;
            pendingByte = history.current();
            hasPending = true;
            history.advance(1);
        }
        if (block.full()) {
            if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) return Status::cancelled();
            block.write(false);
            if (out.stopped()) return Status::success();
        }
    }
    if (hasPending) block.literal(pendingByte);
    block.write(true);
    out.finish();
    return Status::success();
}

}  // namespace inode::codec
