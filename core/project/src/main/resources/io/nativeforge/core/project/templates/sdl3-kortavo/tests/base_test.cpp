#include "base/files.h"
#include "base/text.h"
#include "base/time.h"
#include "base/sha256.h"
#include "check.h"
#include "fakes.h"

using namespace kortavo;

TEST(times_are_written_like_clocks) {
    CHECK_EQ(std::string("0:05"), clockText(5 * kSecond));
    CHECK_EQ(std::string("1:02:03"), clockText(3723 * kSecond));
    CHECK_EQ(std::string("1:05.3"), preciseClockText(65 * kSecond + 390'000));
    CHECK_EQ(std::string("0:00.0"), preciseClockText(-5));
}

TEST(text_is_cut_at_characters) {
    const std::string text = "aç€😀";
    CHECK_EQ(size_t{4}, characterCount(text));
    CHECK_EQ(size_t{1}, characterStart(text, 2));
    CHECK_EQ(size_t{6}, nextCharacter(text, 3));
    CHECK_EQ(std::string("ok é"), validUtf8("ok\xff \xc3\xa9\xc3"));
}

TEST(lines_end_in_three_ways) {
    CHECK_EQ(size_t{4}, linesOf("a\nb\r\nc\rd").size());
    CHECK_EQ(size_t{3}, linesOf("a\n\nb").size());
}

TEST(a_file_is_known_by_its_sum) {
    const fakes::TemporaryFolder folder;
    const std::string path = files::join(folder.path(), "file");
    CHECK(sha256Of(path).empty());
    CHECK(files::write(path, "abc").ok());
    CHECK_EQ(std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), sha256Of(path));
    CHECK(files::write(path, std::string(1'000'000, 'a')).ok());
    CHECK_EQ(std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"), sha256Of(path));
    CHECK(files::write(path, std::string(size_t{1} << 18, 'a')).ok());  // no more than one full piece
    CHECK_EQ(size_t{64}, sha256Of(path).size());
}
