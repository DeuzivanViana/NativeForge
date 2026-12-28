#include <cstdio>

#include "archive/formats.h"
#include "archive/zip_writer.h"
#include "check.h"
#include "temp_folder.h"

using namespace inode;

namespace {

archive::ArchivePtr opened(const std::string& path) {
    Progress progress;
    Status status;
    archive::ArchivePtr archive = archive::open(path, progress, status);
    if (!status.ok()) check::fail(__FILE__, __LINE__, status.message());
    return archive;
}

std::string tarEntry(const std::string& name, const std::string& contents) {
    std::string header(512, '\0');
    header.replace(0, name.size(), name);
    std::snprintf(&header[100], 8, "%07o", 0644);
    std::snprintf(&header[124], 12, "%011zo", contents.size());
    std::snprintf(&header[136], 12, "%011o", 0);
    header[156] = '0';
    header.replace(257, 8, std::string("ustar\00000", 8));
    header.replace(148, 8, 8, ' ');
    unsigned sum = 0;
    for (const char c : header) sum += static_cast<unsigned char>(c);
    std::snprintf(&header[148], 8, "%06o", sum);
    std::string padded = contents;
    padded.resize((contents.size() + 511) / 512 * 512, '\0');
    return header + padded;
}

}  // namespace

TEST(aZipHoldsWhatWasPutInIt) {
    const TempFolder folder;
    const std::string text(100000, 'z');
    folder.write("pack/long.txt", text);
    folder.write("pack/empty", "");
    folder.write("pack/deep/\xC3\xA7\xC3\xA3o.txt", "accents");
    Progress progress;
    Report report;
    CHECK(archive::createZip({folder.at("pack")}, folder.at("out.zip"), progress, report).ok());
    CHECK(folder.read("out.zip").size() < 5000);

    const archive::ArchivePtr zip = opened(folder.at("out.zip"));
    if (!zip) return;
    CHECK(zip->format() == archive::Format::Zip);
    CHECK(zip->extract(zip->children(""), "", folder.path() + "/again", files::Conflict::Skip, progress, report).ok());
    CHECK(folder.read("again/pack/long.txt") == text);
    CHECK_EQ("accents", folder.read("again/pack/deep/\xC3\xA7\xC3\xA3o.txt"));
    CHECK(folder.has("again/pack/empty"));
}

TEST(aCancelledZipLeavesNoFile) {
    const TempFolder folder;
    const std::string source = folder.write("a.txt", "text");
    Progress progress;
    progress.cancel();
    Report report;
    CHECK(archive::createZip({source}, folder.at("out.zip"), progress, report).wasCancelled());
    CHECK(!folder.has("out.zip"));
}

TEST(aTarIsBrowsedLikeAFolder) {
    const TempFolder folder;
    folder.write("a.tar", tarEntry("docs/readme.md", "# Hi") + std::string(1024, '\0'));
    const archive::ArchivePtr tar = opened(folder.at("a.tar"));
    if (!tar) return;
    CHECK_EQ(size_t{1}, tar->children("").size());
    const archive::Entry* entry = tar->find("docs/readme.md");
    CHECK(entry != nullptr && entry->size == 4);
}

TEST(entriesCannotLeaveTheDestination) {
    const TempFolder folder;
    folder.write("evil.tar", tarEntry("../outside.txt", "x") + tarEntry("/absolute.txt", "y") + tarEntry("fine.txt", "z") + std::string(1024, '\0'));
    const archive::ArchivePtr tar = opened(folder.at("evil.tar"));
    if (!tar) return;
    Progress progress;
    Report report;
    CHECK(tar->extract(tar->children(""), "", folder.at("to"), files::Conflict::Overwrite, progress, report).ok());
    CHECK(!folder.has("outside.txt"));
    CHECK_EQ("z", folder.read("to/fine.txt"));
    CHECK_EQ("y", folder.read("to/absolute.txt"));
}

TEST(folderNamesDropTheExtension) {
    CHECK_EQ("app", archive::folderNameFor("app.apk"));
    CHECK_EQ("backup", archive::folderNameFor("backup.tar.gz"));
}
