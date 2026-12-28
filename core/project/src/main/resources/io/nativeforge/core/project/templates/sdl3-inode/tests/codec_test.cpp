#include <random>
#include <string>

#include "check.h"
#include "codec/deflate.h"
#include "codec/digest.h"
#include "codec/inflate.h"

using namespace inode;

namespace {

// Hands out a string in small pieces, as a file would.
class TextSource final : public codec::Source {
public:
    explicit TextSource(const std::string& text) : text_(text) {}
    long read(uint8_t* buffer, size_t capacity) override {
        const size_t count = text_.copy(reinterpret_cast<char*>(buffer), std::min<size_t>(capacity, 7001), at_);
        at_ += count;
        return static_cast<long>(count);
    }

private:
    const std::string& text_;
    size_t at_ = 0;
};

std::string compressed(const std::string& text) {
    TextSource source(text);
    codec::MemorySink sink(1u << 26);
    CHECK(codec::deflate(source, sink).ok());
    return {sink.bytes.begin(), sink.bytes.end()};
}

std::string restored(const std::string& packed) {
    TextSource source(packed);
    codec::BitReader bits(source);
    codec::MemorySink sink(1u << 26);
    CHECK(codec::inflate(bits, sink).ok());
    return {sink.bytes.begin(), sink.bytes.end()};
}

std::string noise(size_t size, int letters) {
    std::mt19937 random(7);
    std::string text(size, '\0');
    for (char& c : text) c = static_cast<char>(random() % static_cast<unsigned>(letters));
    return text;
}

std::string digestOf(size_t which, const std::string& text) {
    const auto digests = codec::standardDigests();
    // In two parts, to cross the ends of their blocks.
    const auto* bytes = reinterpret_cast<const uint8_t*>(text.data());
    digests[which]->add(bytes, text.size() / 3);
    digests[which]->add(bytes + text.size() / 3, text.size() - text.size() / 3);
    return digests[which]->finish();
}

}  // namespace

TEST(whatIsDeflatedInflatesToTheSame) {
    std::string log;
    for (int i = 0; i < 40000; i++) log += "line " + std::to_string(i * 37 % 1000) + " of the log\n";
    for (const std::string& text : {std::string(), std::string("a"), std::string("abcabcabcabcabcabc"), std::string(300000, 'x'), noise(200000, 256),
                                    noise(200000, 3), log}) {
        CHECK(restored(compressed(text)) == text);
    }
}

TEST(deflateMakesRepetitiveDataSmall) {
    CHECK(compressed(std::string(300000, 'x')).size() < 1000);
    const std::string incompressible = noise(200000, 256);
    CHECK(compressed(incompressible).size() < incompressible.size() + 1000);
}

TEST(digestsMatchThePublishedExamples) {
    enum { Crc32, Md5, Sha1, Sha256 };
    CHECK_EQ("cbf43926", digestOf(Crc32, "123456789"));
    CHECK_EQ("900150983cd24fb0d6963f7d28e17f72", digestOf(Md5, "abc"));
    CHECK_EQ("d41d8cd98f00b204e9800998ecf8427e", digestOf(Md5, ""));
    CHECK_EQ("a9993e364706816aba3e25717850c26c9cd0d89d", digestOf(Sha1, "abc"));
    CHECK_EQ("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", digestOf(Sha256, "abc"));
    CHECK_EQ("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", digestOf(Sha256, std::string(1000000, 'a')));
}
