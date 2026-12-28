// Encrypted recordings.
//
// Each file has its own key, made from the master key and a random salt, and is a row of pieces encrypted with AES-256-GCM.
// The number of a piece is part of its seal: pieces cannot be changed, swapped, dropped or taken from another recording.
//
//   name.part   while recording: pieces are added as the frames come, so a crash or an empty battery loses about a second
//   name.clip   finished: information, picture, and an MP4 file in pieces of 64 KB that can be read from anywhere
#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "media/video.h"
#include "security/crypto.h"
#include "vision/detection.h"

namespace vigil::storage {

struct ClipInfo {
    std::string id;         // also the file's name: letters, digits and dashes
    int64_t startedAt = 0;  // seconds since 1970
    vision::Kind kind = vision::Kind::None;
    uint8_t confidence = 0;
    uint32_t duration = 0;   // milliseconds
    uint64_t videoSize = 0;  // bytes; 0 when there was no video, only the picture
    bool interrupted = false;  // the program ended before the recording did
};

struct FileCloser {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using FileHandle = std::unique_ptr<std::FILE, FileCloser>;

// A recording in progress.
class ClipRecorder {
public:
    // Null when there is no room for it.
    static std::unique_ptr<ClipRecorder> begin(const std::string& folder, const security::Key& master, const ClipInfo& info,
                                               const std::vector<uint8_t>& thumbnail);

    bool add(const media::VideoFormat& format, const media::VideoSample& sample);
    // The event turned out to be more than it seemed.
    bool update(vision::Kind kind, uint8_t confidence);
    // A better picture of it than the first one.
    bool setPicture(const std::vector<uint8_t>& jpeg) ;

    const ClipInfo& info() const { return info_; }
    const std::string& path() const { return path_; }
    // Ends the .part file; finishClip() does the rest.
    void close() { file_.reset(); }

private:
    ClipRecorder() = default;
    bool addPiece(char type, const std::vector<uint8_t>& content);

    ClipInfo info_;
    std::string path_;
    FileHandle file_;
    security::Key key_{};
    uint64_t pieces_ = 0;
    bool wroteFormat_ = false;
};

// Turns a .part file into a .clip file and deletes it. Works with what is left of an interrupted one too.
std::optional<ClipInfo> finishClip(const std::string& folder, const std::string& partPath, const security::Key& master, bool interrupted);

// Reads a finished recording. One reader belongs to one thread.
class ClipReader {
public:
    // Null when the file is not there or not what this program wrote.
    static std::unique_ptr<ClipReader> open(const std::string& folder, const std::string& id, const security::Key& master);

    const ClipInfo& info() const { return info_; }
    std::vector<uint8_t> thumbnail();
    // Part of the MP4 file. False when the pieces were changed.
    bool read(uint64_t offset, uint8_t* out, size_t size);

private:
    ClipReader() = default;
    bool loadPiece(uint64_t index);

    ClipInfo info_;
    FileHandle file_;
    security::Key key_{};
    long thumbnailAt_ = 0, videoAt_ = 0;
    std::optional<uint64_t> loaded_;
    security::Bytes piece_;
};

}  // namespace vigil::storage
