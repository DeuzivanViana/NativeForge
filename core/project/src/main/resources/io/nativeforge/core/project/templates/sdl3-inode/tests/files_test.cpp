#include "check.h"
#include "files/batch_rename.h"
#include "files/kind.h"
#include "files/listing.h"
#include "files/natural_order.h"
#include "files/operations.h"
#include "files/path.h"
#include "files/recycle_bin.h"
#include "files/search.h"
#include "temp_folder.h"

using namespace inode;
using files::Conflict;

TEST(namesSortAsPeopleCount) {
    CHECK(files::naturalCompare("file2", "file10") < 0);
    CHECK(files::naturalCompare("File2", "file2") != 0);
    CHECK(files::naturalCompare("a", "B") < 0);
}

TEST(pathsKnowTheirFolderAndExtension) {
    CHECK_EQ("/a", files::parentOf("/a/b"));
    CHECK_EQ("/", files::parentOf("/a"));
    CHECK_EQ("gz", files::extensionOf("backup.TAR.GZ"));
    CHECK(files::isInside("/a/b", "/a"));
    CHECK(!files::isInside("/ab", "/a"));
    CHECK(!files::checkName("..").ok());
    CHECK(!files::checkName("a/b").ok());
}

TEST(copyBringsWholeFolders) {
    const TempFolder folder;
    folder.write("from/deep/note.txt", "hello");
    folder.write("to/x", "");
    Progress progress;
    Report report;
    CHECK(files::copy({folder.at("from")}, folder.at("to"), Conflict::Skip, progress, report).ok());
    CHECK_EQ("hello", folder.read("to/from/deep/note.txt"));
}

TEST(aNameThatExistsIsKeptReplacedOrSkipped) {
    const TempFolder folder;
    const std::string source = folder.write("a.txt", "new");
    folder.write("to/a.txt", "old");
    Progress progress;
    Report report;
    CHECK(files::copy({source}, folder.at("to"), Conflict::Skip, progress, report).ok());
    CHECK_EQ("old", folder.read("to/a.txt"));
    CHECK(files::copy({source}, folder.at("to"), Conflict::KeepBoth, progress, report).ok());
    CHECK_EQ("new", folder.read("to/a (2).txt"));
    CHECK_EQ("old", folder.read("to/a.txt"));
    CHECK(files::copy({source}, folder.at("to"), Conflict::Overwrite, progress, report).ok());
    CHECK_EQ("new", folder.read("to/a.txt"));
}

TEST(aFolderDoesNotGoIntoItself) {
    const TempFolder folder;
    folder.write("a/b/file", "x");
    Progress progress;
    Report report;
    const Status status = files::copy({folder.at("a")}, folder.at("a/b"), Conflict::KeepBoth, progress, report);
    CHECK(!status.ok() || report.failed > 0);
    CHECK(!folder.has("a/b/a"));
}

TEST(movingTakesTheFileAway) {
    const TempFolder folder;
    folder.write("a.txt", "text");
    folder.write("to/x", "");
    Progress progress;
    Report report;
    CHECK(files::move({folder.at("a.txt")}, folder.at("to"), Conflict::Skip, progress, report).ok());
    CHECK(!folder.has("a.txt"));
    CHECK_EQ("text", folder.read("to/a.txt"));
}

TEST(theRecycleBinGivesBackWhatItGot) {
    const TempFolder volume;
    const std::string file = volume.write("notes/a.txt", "first");
    const files::RecycleBin bin({volume.path()});
    CHECK(bin.accepts(file));
    CHECK(!bin.accepts(volume.path()));
    CHECK(!bin.accepts("/elsewhere/a.txt"));

    Progress progress;
    Report report;
    CHECK(bin.put({file}, progress, report).ok());
    CHECK(!volume.has("notes/a.txt"));
    CHECK_EQ(size_t{1}, bin.items().size());
    CHECK_EQ(file, bin.items().front().original);

    // Something else took the name meanwhile: both stay.
    volume.write("notes/a.txt", "second");
    CHECK(bin.restore({bin.items().front().stored}, progress, report).ok());
    CHECK_EQ("second", volume.read("notes/a.txt"));
    CHECK_EQ("first", volume.read("notes/a (2).txt"));
    CHECK(bin.items().empty());
}

TEST(theRecycleBinForgetsWhatIsErased) {
    const TempFolder volume;
    const files::RecycleBin bin({volume.path()});
    volume.write("folder/inside.txt", "x");
    Progress progress;
    Report report;
    CHECK(bin.put({volume.at("folder")}, progress, report).ok());
    const std::string stored = bin.items().front().stored;
    CHECK(!bin.accepts(stored));
    CHECK(bin.erase({stored}, progress, report).ok());
    CHECK(bin.items().empty());
    CHECK(!files::exists(stored));
}

TEST(searchFindsNamesPatternsAndText) {
    const TempFolder folder;
    folder.write("photo.JPG", "");
    folder.write("deep/photos.txt", "the needle is here");
    folder.write(".hidden/photo.jpg", "");
    const auto found = [&folder](const files::Query& query) {
        std::vector<std::string> paths;
        Progress progress;
        CHECK(files::search(folder.path(), query, paths, progress).ok());
        return paths.size();
    };
    CHECK_EQ(size_t{2}, found({.name = "photo"}));
    CHECK_EQ(size_t{3}, found({.name = "photo", .hidden = true}));
    CHECK_EQ(size_t{1}, found({.name = "*.jpg"}));
    CHECK_EQ(size_t{0}, found({.name = "*.jpg", .matchCase = true}));
    CHECK_EQ(size_t{1}, found({.name = "photo", .subfolders = false}));
    CHECK_EQ(size_t{1}, found({.contents = "Needle"}));
    CHECK_EQ(size_t{0}, found({.contents = "Needle", .matchCase = true}));
}

TEST(kindsComeFromNamesAndThenFromBytes) {
    CHECK(files::kindOf("a.apk", false) == files::Kind::Package);
    CHECK(files::kindOf("a.png", false) == files::Kind::Image);
    const TempFolder folder;
    CHECK(files::sniff(folder.write("noname", "\x89PNG\r\n\x1a\n0000")) == files::Kind::Image);
    CHECK(files::sniff(folder.write("words", "just some text\n")) == files::Kind::Text);
}

TEST(manyFilesAreRenamedByAPattern) {
    const TempFolder folder;
    const std::vector<std::string> paths{folder.write("b.JPG", "b"), folder.write("a b.png", "a"), folder.write("dir.d/x", "")};
    files::RenameRule rule;
    rule.find = " ";
    rule.replace = "_";
    rule.pattern = "trip-##-*";
    rule.first = 9;
    const std::vector<files::Renaming> plan = files::planRenames({paths[0], paths[1], folder.at("dir.d")}, rule);
    CHECK_EQ(folder.at("trip-09-b.JPG"), plan[0].to);
    CHECK_EQ(folder.at("trip-10-a_b.png"), plan[1].to);
    CHECK_EQ(folder.at("trip-11-dir.d"), plan[2].to);  // folders have no extension
    CHECK(files::checkRenames(plan).ok());
    Progress progress;
    Report report;
    files::renameAll(plan, progress, report);
    CHECK_EQ(uint64_t{3}, report.done);
    CHECK_EQ("a", folder.read("trip-10-a_b.png"));
}

TEST(renamedFilesMayTradeNames) {
    const TempFolder folder;
    folder.write("1.txt", "one");
    folder.write("2.txt", "two");
    folder.write("3.txt", "three");
    const std::vector<files::Renaming> plan{{folder.at("1.txt"), folder.at("2.txt")}, {folder.at("2.txt"), folder.at("3.txt")}, {folder.at("3.txt"), folder.at("1.txt")}};
    CHECK(files::checkRenames(plan).ok());
    Progress progress;
    Report report;
    files::renameAll(plan, progress, report);
    CHECK_EQ(uint64_t{0}, report.failed);
    CHECK_EQ("one", folder.read("2.txt"));
    CHECK_EQ("two", folder.read("3.txt"));
    CHECK_EQ("three", folder.read("1.txt"));
}

TEST(renamesThatWouldLoseAFileAreRefused) {
    const TempFolder folder;
    const std::vector<std::string> paths{folder.write("a.txt", ""), folder.write("b.txt", "")};
    folder.write("same.txt", "");
    files::RenameRule rule;
    CHECK(!files::checkRenames(files::planRenames(paths, rule)).ok());  // nothing changes
    rule.pattern = "new";
    CHECK(!files::checkRenames(files::planRenames(paths, rule)).ok());  // twice the same
    rule.pattern = "same";
    CHECK(!files::checkRenames(files::planRenames({paths[0]}, rule)).ok());  // taken
    rule.pattern = "x/y#";
    CHECK(!files::checkRenames(files::planRenames(paths, rule)).ok());
    rule = {.find = "a", .replace = ""};
    CHECK(!files::checkRenames(files::planRenames(paths, rule)).ok());  // no name left
}
