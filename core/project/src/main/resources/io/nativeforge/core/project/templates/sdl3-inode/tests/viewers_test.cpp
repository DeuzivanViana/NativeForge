#include <cmath>

#include <filesystem>

#include "check.h"
#include "temp_folder.h"
#include "viewers/image_view.h"
#include "viewers/text_buffer.h"
#include "viewers/text_document.h"
#include "viewers/text_layout.h"

using namespace inode;

TEST(textIsMadeSafeAndWrapped) {
    viewers::TextDocument document;
    document.setBytes("ab\tc\r\nlong line", 14);
    document.wrap(5);
    CHECK_EQ(size_t{2}, document.sourceLines());
    CHECK_EQ(size_t{4}, document.lines().size());
    CHECK_EQ("ab   ", std::string(document.text(document.lines()[0])));
    CHECK_EQ(size_t{0}, document.lines()[1].number);
    CHECK_EQ(size_t{2}, document.lines()[2].number);
}

TEST(wrappingCountsCharactersNotBytes) {
    viewers::TextDocument document;
    document.setBytes("\xC3\xA7\xC3\xA3\xC3\xB5", 6);
    document.wrap(2);
    CHECK_EQ(size_t{2}, document.lines().size());
    CHECK_EQ("\xC3\xA7\xC3\xA3", std::string(document.text(document.lines()[0])));
}

TEST(bytesThatAreNotUtf8AreLatin1) {
    viewers::TextDocument document;
    document.setBytes("caf\xE9", 4);
    document.wrap(80);
    CHECK(document.isLatin1());
    CHECK_EQ("caf\xC3\xA9", std::string(document.text(document.lines()[0])));
}

TEST(zoomKeepsThePointUnderTheFingers) {
    viewers::ImageView view;
    view.setArea({0, 0, 100, 100});
    view.setPicture(200, 200);
    CHECK_EQ(0.5f, view.scale());
    const ui::Point at{30, 40};
    view.zoom(at, at, 4);
    CHECK_EQ(2.0f, view.scale());
    // The pixel at (60, 80) was there, and still is.
    CHECK(std::fabs(view.rect().x + 60 * 2 - 30) < 0.01f);
    CHECK(std::fabs(view.rect().y + 80 * 2 - 40) < 0.01f);
    view.pan({1000, 0});
    CHECK_EQ(0.0f, view.rect().x);
    view.zoom(at, at, 0.01f);
    CHECK(view.isFitted());
}

// ---------------------------------------------------------------- editing

namespace {

viewers::TextBuffer bufferWith(const std::string& bytes) {
    viewers::TextBuffer buffer;
    CHECK(buffer.setBytes(bytes).ok());
    return buffer;
}

}  // namespace

TEST(whatWasTypedInARowIsUndoneTogether) {
    viewers::TextBuffer buffer = bufferWith("ab");
    buffer.moveTo(1);
    buffer.insert("x");
    buffer.insert("y");
    buffer.moveTo(0);
    buffer.insert("z");
    CHECK_EQ("zaxyb", buffer.text());
    buffer.undo();
    CHECK_EQ("axyb", buffer.text());
    buffer.undo();
    CHECK_EQ("ab", buffer.text());
    CHECK(!buffer.canUndo());
    CHECK(!buffer.isModified());
    buffer.redo();
    CHECK_EQ("axyb", buffer.text());
    CHECK_EQ(size_t{3}, buffer.cursor());
}

TEST(erasingTakesWholeCharacters) {
    viewers::TextBuffer buffer = bufferWith("a\xC3\xA7\xC3\xA3o");
    buffer.moveTo(3);
    buffer.eraseBefore();
    CHECK_EQ("a\xC3\xA3o", buffer.text());
    buffer.eraseAfter();
    CHECK_EQ("ao", buffer.text());
    buffer.undo();
    buffer.undo();
    CHECK_EQ("a\xC3\xA7\xC3\xA3o", buffer.text());
}

TEST(aNewLineStartsLikeTheOneAbove) {
    viewers::TextBuffer buffer = bufferWith("\t  if x");
    buffer.moveTo(7);
    buffer.insertLineBreak();
    CHECK_EQ("\t  if x\n\t  ", buffer.text());
    buffer.moveTo(1);
    buffer.insertLineBreak();
    CHECK_EQ("\t\n\t  if x\n\t  ", buffer.text());
}

TEST(savingKeepsLineEndingsAndPermissions) {
    const TempFolder folder;
    const std::string path = folder.write("run.sh", "one\r\ntwo\r\n");
    std::filesystem::permissions(path, std::filesystem::perms(0755));
    viewers::TextBuffer buffer;
    CHECK(buffer.load(path).ok());
    CHECK_EQ("one\ntwo\n", buffer.text());
    buffer.insert("zero\n");
    CHECK(buffer.isModified());
    CHECK(buffer.save(path).ok());
    CHECK(!buffer.isModified());
    CHECK_EQ("zero\r\none\r\ntwo\r\n", folder.read("run.sh"));
    CHECK(std::filesystem::status(path).permissions() == std::filesystem::perms(0755));
    CHECK_EQ(1, static_cast<int>(std::distance(std::filesystem::directory_iterator(folder.path()), std::filesystem::directory_iterator())));
    buffer.undo();
    CHECK(buffer.isModified());  // the file has more than this
    buffer.insert("x");
    buffer.undo();
    CHECK(buffer.isModified());
}

TEST(whatWouldNotComeBackUnharmedIsNotEdited) {
    viewers::TextBuffer buffer;
    CHECK(!buffer.setBytes(std::string("a\0b", 3)).ok());
    CHECK(!buffer.setBytes("caf\xE9").ok());
    CHECK_EQ("a\r\nb\nc", bufferWith("a\r\nb\nc").bytes());  // mixed line endings stay mixed
}

TEST(linesBreakAroundTabs) {
    viewers::TextLayout layout;
    const std::string text = "\tabcdef\n\nz";
    layout.wrap(text, 8);
    CHECK_EQ(size_t{4}, layout.lines().size());
    CHECK_EQ(size_t{5}, layout.lines()[0].end);
    CHECK_EQ(size_t{0}, layout.lines()[1].number);
    CHECK_EQ(size_t{3}, layout.lines()[3].number);
    CHECK_EQ(size_t{0}, layout.lineOf(4));
    CHECK_EQ(size_t{1}, layout.lineOf(5));
    CHECK_EQ(size_t{2}, layout.lineOf(8));
    CHECK_EQ(size_t{0}, viewers::TextLayout::positionAt(text, layout.lines()[0], 3));
    CHECK_EQ(size_t{2}, viewers::TextLayout::positionAt(text, layout.lines()[0], 5));
}
