// The archive formats this program can open. To add one, write a reader (a subclass of Archive) and add a line
// to the table in formats.cpp: the browser, extraction and the viewers then work with it unchanged.
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "archive/archive.h"

namespace inode::archive {

using ArchivePtr = std::shared_ptr<const Archive>;

// Opens `path`, choosing the reader from the first bytes (not the name). Reading the entries of
// a large tar.gz means decompressing all of it, so progress is reported and can be cancelled.
ArchivePtr open(const std::string& path, Progress& progress, Status& status);

// The name of the folder an archive unpacks into: "app" for app.apk, "backup" for backup.tar.gz.
std::string folderNameFor(std::string_view archiveName);

// A 512-byte tar header with a valid checksum.
bool isTarHeader(const uint8_t* block);

// The readers, one per file: zip_reader.cpp, tar_reader.cpp, gzip_reader.cpp.
ArchivePtr openZip(const std::string& path, Status& status);
ArchivePtr openTar(const std::string& path, bool gzipped, Progress& progress, Status& status);
ArchivePtr openGzip(const std::string& path, Status& status);

}  // namespace inode::archive
