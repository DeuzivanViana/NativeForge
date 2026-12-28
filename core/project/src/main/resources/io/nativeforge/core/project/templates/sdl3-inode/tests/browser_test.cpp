#include "browser/browser.h"

#include "archive/zip_writer.h"
#include "browser/archive_place.h"
#include "browser/bin_place.h"
#include "browser/folder_place.h"
#include "check.h"
#include "temp_folder.h"

using namespace inode;

namespace {

const browser::Row* rowNamed(const browser::Pane& pane, const std::string& name) {
    for (const browser::Row& row : pane.rows()) {
        if (row.name == name) return &row;
    }
    return nullptr;
}

}  // namespace

TEST(foldersComeFirstAndHiddenFilesOnlyWhenAsked) {
    const TempFolder folder;
    folder.write("a.txt", "");
    folder.write("z/inside", "");
    folder.write(".secret", "");
    browser::Browser browser({}, {folder.path(), folder.path()});
    CHECK_EQ(size_t{2}, browser.active().rows().size());
    CHECK_EQ("z", browser.active().rows().front().name);
    browser::ViewOptions view = browser.view();
    view.showHidden = true;
    browser.setView(view);
    CHECK_EQ(size_t{3}, browser.active().rows().size());
}

TEST(aPaneRemembersWhereItHasBeen) {
    const TempFolder folder;
    folder.write("a/b/file", "");
    browser::Browser browser({}, {folder.path(), folder.path()});
    browser.open(browser::folderAt(folder.at("a/b")));
    CHECK(browser.goUp());
    CHECK_EQ(folder.at("a"), browser.active().place().path());
    CHECK_EQ(0, browser.active().takeRevealed());  // shows the folder it came from
    browser.goBack();
    CHECK_EQ(folder.at("a/b"), browser.active().place().path());
    browser.goBack();
    CHECK_EQ(folder.path(), browser.active().place().path());
    browser.goForward();
    CHECK_EQ(folder.at("a/b"), browser.active().place().path());
    CHECK_EQ(folder.path(), browser.other().place().path());
}

TEST(selectionFollowsTheRowsThatExist) {
    const TempFolder folder;
    folder.write("a", "");
    folder.write("b", "");
    browser::Browser browser({}, {folder.path(), folder.path()});
    browser.active().selectAll();
    CHECK_EQ(size_t{2}, browser.active().selectedCount());
    std::filesystem::remove(folder.at("a"));
    browser.reload();
    CHECK_EQ(size_t{1}, browser.active().selectedCount());
    browser.active().invertSelection();
    CHECK(!browser.active().isSelecting());
}

TEST(archivesOpenAsPlacesAndLeadBackOut) {
    const TempFolder folder;
    folder.write("in/deep/file.txt", "text");
    Progress progress;
    Report report;
    CHECK(archive::createZip({folder.at("in")}, folder.at("a.zip"), progress, report).ok());
    Status status;
    const auto archive = archive::open(folder.at("a.zip"), progress, status);
    browser::Browser browser({}, {folder.path(), folder.path()});
    browser.open(std::make_shared<browser::ArchivePlace>(archive, "", browser.active().placePtr()));
    CHECK(browser.active().place().writableFolder().empty());
    const browser::Row* inner = rowNamed(browser.active(), "in");
    CHECK(inner != nullptr);
    if (inner == nullptr) return;
    browser.open(browser.active().place().enter(*inner));
    CHECK(rowNamed(browser.active(), "deep") != nullptr);
    CHECK(browser.goUp() && browser.goUp());
    CHECK_EQ(folder.path(), browser.active().place().path());
}

TEST(settingsSurviveARoundTrip) {
    browser::Settings settings;
    settings.view = {true, {browser::SortKey::Date, true}};
    settings.alwaysTwoPanes = true;
    settings.folders = {"/a b", "/c=d"};
    settings.bookmarks = {"/one", "/two=2"};
    CHECK(browser::parseSettings(browser::serialize(settings)) == settings);
    CHECK(browser::parseSettings("nonsense\nunknown=1\n") == browser::Settings{});
}

TEST(forgottenFoldersFallBack) {
    const TempFolder folder;
    browser::Settings settings;
    settings.folders = {folder.at("gone"), ""};
    const browser::Browser browser(settings, {folder.path(), folder.path()});
    CHECK_EQ(folder.path(), browser.pane(0).place().path());
}
