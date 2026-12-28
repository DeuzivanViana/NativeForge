#include "check.h"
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
