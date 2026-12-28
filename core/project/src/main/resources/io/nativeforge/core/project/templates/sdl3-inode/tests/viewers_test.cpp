#include <cmath>

#include "check.h"
#include "viewers/image_view.h"
#include "viewers/text_document.h"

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
