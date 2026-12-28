#include "storage/clip.h"

#include <unistd.h>

#include <algorithm>
#include <functional>

#include "link/bytes.h"

namespace vigil::storage {
namespace {

using link::ByteReader;
using link::ByteWriter;
using security::Bytes;
using security::Key;
using Salt = std::array<uint8_t, 16>;

constexpr char kPartStart[] = "VGP1", kClipStart[] = "VGC1";
constexpr size_t kStartSize = 4, kVideoPiece = 64 * 1024;
constexpr uint32_t kLargestPiece = 16 * 1024 * 1024;
constexpr char kInfo = 'I', kThumbnail = 'T', kFormat = 'F', kSample = 'S';
constexpr uint32_t kUsualDuration = 66, kLongestDuration = 2000;  // milliseconds of a frame

// Numbers of the pieces of a finished file.
constexpr uint64_t kInfoNumber = 0, kThumbnailNumber = 1, kFirstVideoNumber = 2;

Key keyOf(const Key& master, const Salt& salt) {
    return security::deriveKey(master, "vigil clip", {reinterpret_cast<const char*>(salt.data()), salt.size()});
}

bool put(std::FILE* file, const void* data, size_t size) { return std::fwrite(data, 1, size, file) == size; }
bool get(std::FILE* file, void* out, size_t size) { return std::fread(out, 1, size, file) == size; }

Bytes encode(const ClipInfo& info) {
    return ByteWriter()
        .number(info.startedAt)
        .number(static_cast<uint8_t>(info.kind))
        .number(info.confidence)
        .number(info.duration)
        .number(info.videoSize)
        .number(static_cast<uint8_t>(info.interrupted))
        .take();
}

bool decode(const Bytes& bytes, ClipInfo& info) {
    ByteReader reader(bytes);
    info.startedAt = reader.number<int64_t>();
    const auto kind = reader.number<uint8_t>();
    info.kind = static_cast<vision::Kind>(kind);
    info.confidence = reader.number<uint8_t>();
    info.duration = reader.number<uint32_t>();
    info.videoSize = reader.number<uint64_t>();
    info.interrupted = reader.number<uint8_t>() != 0;
    return reader.finished() && kind < vision::kKinds;
}

// Pieces of any size, one after the other: length, then the encrypted bytes.
bool putPiece(std::FILE* file, const Key& key, uint64_t number, std::string_view id, const Bytes& content) {
    const Bytes sealed = security::encrypt(key, number, id, content.data(), content.size());
    const Bytes length = ByteWriter().number(static_cast<uint32_t>(sealed.size())).take();
    return put(file, length.data(), length.size()) && put(file, sealed.data(), sealed.size());
}

std::optional<Bytes> getPiece(std::FILE* file, const Key& key, uint64_t number, std::string_view id) {
    Bytes length(4);
    if (!get(file, length.data(), length.size())) return std::nullopt;
    const auto size = ByteReader(length).number<uint32_t>();
    if (size > kLargestPiece) return std::nullopt;
    Bytes sealed(size);
    if (!get(file, sealed.data(), sealed.size())) return std::nullopt;
    return security::decrypt(key, number, id, sealed.data(), sealed.size());
}

// Opens a file and makes its key. Null when it does not begin as it should.
FileHandle openFile(const std::string& path, const char* start, const Key& master, Key& key) {
    FileHandle file(std::fopen(path.c_str(), "rbe"));
    char begin[kStartSize];
    Salt salt;
    if (!file || !get(file.get(), begin, sizeof begin) || !std::equal(begin, begin + kStartSize, start)) return nullptr;
    if (!get(file.get(), salt.data(), salt.size())) return nullptr;
    key = keyOf(master, salt);
    return file;
}

FileHandle createFile(const std::string& path, const char* start, const Key& master, Key& key) {
    FileHandle file(std::fopen(path.c_str(), "wbe"));
    const auto salt = security::randomArray<Salt>();
    key = keyOf(master, salt);
    if (!file || !put(file.get(), start, kStartSize) || !put(file.get(), salt.data(), salt.size())) return nullptr;
    return file;
}

std::string idOf(const std::string& path) {
    const size_t name = path.rfind('/') + 1;
    return path.substr(name, path.rfind('.') - name);
}

// What is in a .part file.
struct PartVisitor {
    std::function<void(const ClipInfo&)> onInfo = [](const ClipInfo&) {};
    std::function<void(Bytes)> onThumbnail = [](Bytes) {};
    std::function<void(const media::VideoFormat&)> onFormat = [](const media::VideoFormat&) {};
    std::function<void(int64_t time, bool key, const uint8_t* data, size_t size)> onSample;
};

void visitPart(const std::string& path, const Key& master, const PartVisitor& visitor) {
    Key key;
    const FileHandle file = openFile(path, kPartStart, master, key);
    if (!file) return;
    const std::string id = idOf(path);
    for (uint64_t number = 0;; number++) {
        const auto piece = getPiece(file.get(), key, number, id);
        if (!piece || piece->empty()) return;  // the end, or where the power went out
        const char type = static_cast<char>(piece->front());
        const Bytes content(piece->begin() + 1, piece->end());
        ByteReader reader(content);
        if (type == kInfo) {
            ClipInfo info;
            info.id = id;
            if (decode(content, info)) visitor.onInfo(info);
        } else if (type == kThumbnail) {
            visitor.onThumbnail(content);
        } else if (type == kFormat) {
            media::VideoFormat format;
            format.size.width = reader.number<uint16_t>();
            format.size.height = reader.number<uint16_t>();
            format.rotation = reader.number<uint16_t>();
            format.sps.resize(reader.number<uint16_t>());
            reader.raw(format.sps.data(), format.sps.size());
            format.pps.resize(reader.number<uint16_t>());
            reader.raw(format.pps.data(), format.pps.size());
            if (reader.finished()) visitor.onFormat(format);
        } else if (type == kSample) {
            const auto time = reader.number<int64_t>();
            const bool isKey = reader.number<uint8_t>() != 0;
            constexpr size_t kHead = 9;
            if (reader.ok()) visitor.onSample(time, isKey, content.data() + kHead, content.size() - kHead);
        }
    }
}

// Encrypts the MP4 file piece by piece as it is made.
class VideoWriter {
public:
    VideoWriter(std::FILE* file, const Key& key, std::string id) : file_(file), key_(key), id_(std::move(id)) {}

    void add(const uint8_t* data, size_t size) {
        while (size > 0) {
            const size_t part = std::min(size, kVideoPiece - pending_.size());
            pending_.insert(pending_.end(), data, data + part);
            data += part;
            size -= part;
            if (pending_.size() == kVideoPiece) flush();
        }
    }
    bool finish() {
        if (!pending_.empty()) flush();
        return good_;
    }

private:
    void flush() {
        const Bytes sealed = security::encrypt(key_, number_++, id_, pending_.data(), pending_.size());
        good_ = good_ && put(file_, sealed.data(), sealed.size());
        pending_.clear();
    }

    std::FILE* file_;
    const Key& key_;
    std::string id_;
    Bytes pending_;
    uint64_t number_ = kFirstVideoNumber;
    bool good_ = true;
};

// Each frame lasts until the next one.
void setDurations(std::vector<media::SampleEntry>& samples, const std::vector<int64_t>& times) {
    for (size_t i = 0; i < samples.size(); i++) {
        const int64_t length = i + 1 < times.size() ? (times[i + 1] - times[0]) / 1000 - (times[i] - times[0]) / 1000 : kUsualDuration;
        samples[i].duration = static_cast<uint32_t>(std::clamp<int64_t>(length, 1, kLongestDuration));
    }
}

}  // namespace

std::unique_ptr<ClipRecorder> ClipRecorder::begin(const std::string& folder, const Key& master, const ClipInfo& info,
                                                  const std::vector<uint8_t>& thumbnail) {
    std::unique_ptr<ClipRecorder> recorder(new ClipRecorder);
    recorder->info_ = info;
    recorder->path_ = folder + "/" + info.id + ".part";
    recorder->file_ = createFile(recorder->path_, kPartStart, master, recorder->key_);
    if (!recorder->file_ || !recorder->addPiece(kInfo, encode(info)) || !recorder->addPiece(kThumbnail, thumbnail)) return nullptr;
    return recorder;
}

bool ClipRecorder::addPiece(char type, const std::vector<uint8_t>& content) {
    Bytes piece(1, static_cast<uint8_t>(type));
    piece.insert(piece.end(), content.begin(), content.end());
    // Handed to the system at once: from there it is saved even if this program ends.
    return file_ && putPiece(file_.get(), key_, pieces_++, info_.id, piece) && std::fflush(file_.get()) == 0;
}

bool ClipRecorder::add(const media::VideoFormat& format, const media::VideoSample& sample) {
    if (!wroteFormat_) {
        if (!format.isKnown()) return true;
        ByteWriter writer;
        writer.number(static_cast<uint16_t>(format.size.width)).number(static_cast<uint16_t>(format.size.height));
        writer.number(static_cast<uint16_t>(format.rotation));
        writer.number(static_cast<uint16_t>(format.sps.size())).raw(format.sps.data(), format.sps.size());
        writer.number(static_cast<uint16_t>(format.pps.size())).raw(format.pps.data(), format.pps.size());
        if (!addPiece(kFormat, writer.take())) return false;
        wroteFormat_ = true;
    }
    return addPiece(kSample, ByteWriter()
                                 .number(sample.time)
                                 .number(static_cast<uint8_t>(sample.key))
                                 .raw(sample.data.data(), sample.data.size())
                                 .take());
}

bool ClipRecorder::update(vision::Kind kind, uint8_t confidence) {
    info_.kind = kind;
    info_.confidence = confidence;
    return addPiece(kInfo, encode(info_));
}

bool ClipRecorder::setPicture(const std::vector<uint8_t>& jpeg) { return addPiece(kThumbnail, jpeg); }

std::optional<ClipInfo> finishClip(const std::string& folder, const std::string& partPath, const Key& master, bool interrupted) {
    // First the sizes, which come before the video in an MP4 file, then the video itself.
    ClipInfo info;
    Bytes thumbnail;
    media::VideoFormat format;
    std::vector<media::SampleEntry> samples;
    std::vector<int64_t> times;
    PartVisitor first;
    first.onInfo = [&](const ClipInfo& read) { info = read; };
    first.onThumbnail = [&](Bytes read) { thumbnail = std::move(read); };
    first.onFormat = [&](const media::VideoFormat& read) { format = read; };
    first.onSample = [&](int64_t time, bool key, const uint8_t*, size_t size) {
        samples.push_back({static_cast<uint32_t>(size), 0, key});
        times.push_back(time);
    };
    visitPart(partPath, master, first);
    if (info.id.empty()) return std::nullopt;
    setDurations(samples, times);
    const Bytes header = samples.empty() || !format.isKnown() ? Bytes() : media::mp4Header(format, samples, info.startedAt);
    info.interrupted = interrupted;
    info.duration = 0;
    info.videoSize = header.size();
    for (const media::SampleEntry& sample : samples) {
        info.duration += sample.duration;
        if (!header.empty()) info.videoSize += sample.size;
    }

    const std::string path = folder + "/" + info.id + ".clip", temporary = path + ".new";
    Key key;
    FileHandle file = createFile(temporary, kClipStart, master, key);
    if (!file || !putPiece(file.get(), key, kInfoNumber, info.id, encode(info)) || !putPiece(file.get(), key, kThumbnailNumber, info.id, thumbnail)) {
        std::remove(temporary.c_str());
        return std::nullopt;
    }
    VideoWriter video(file.get(), key, info.id);
    video.add(header.data(), header.size());
    PartVisitor second;
    second.onSample = [&](int64_t, bool, const uint8_t* data, size_t size) {
        if (!header.empty()) video.add(data, size);
    };
    visitPart(partPath, master, second);
    const bool good = video.finish() && std::fflush(file.get()) == 0 && ::fsync(fileno(file.get())) == 0;
    file.reset();
    if (!good || std::rename(temporary.c_str(), path.c_str()) != 0) {
        std::remove(temporary.c_str());
        return std::nullopt;
    }
    std::remove(partPath.c_str());
    return info;
}

std::unique_ptr<ClipReader> ClipReader::open(const std::string& folder, const std::string& id, const Key& master) {
    std::unique_ptr<ClipReader> reader(new ClipReader);
    reader->file_ = openFile(folder + "/" + id + ".clip", kClipStart, master, reader->key_);
    if (!reader->file_) return nullptr;
    const auto info = getPiece(reader->file_.get(), reader->key_, kInfoNumber, id);
    reader->info_.id = id;
    if (!info || !decode(*info, reader->info_)) return nullptr;
    reader->thumbnailAt_ = std::ftell(reader->file_.get());
    Bytes length(4);
    if (!get(reader->file_.get(), length.data(), length.size())) return nullptr;
    reader->videoAt_ = reader->thumbnailAt_ + 4 + static_cast<long>(ByteReader(length).number<uint32_t>());
    return reader;
}

std::vector<uint8_t> ClipReader::thumbnail() {
    if (std::fseek(file_.get(), thumbnailAt_, SEEK_SET) != 0) return {};
    return getPiece(file_.get(), key_, kThumbnailNumber, info_.id).value_or(Bytes());
}

bool ClipReader::loadPiece(uint64_t index) {
    if (loaded_ == index) return true;
    const uint64_t begin = index * kVideoPiece;
    if (begin >= info_.videoSize) return false;
    Bytes sealed(static_cast<size_t>(std::min<uint64_t>(kVideoPiece, info_.videoSize - begin)) + security::kTagSize);
    const long at = videoAt_ + static_cast<long>(index * (kVideoPiece + security::kTagSize));
    if (std::fseek(file_.get(), at, SEEK_SET) != 0 || !get(file_.get(), sealed.data(), sealed.size())) return false;
    auto piece = security::decrypt(key_, kFirstVideoNumber + index, info_.id, sealed.data(), sealed.size());
    if (!piece) return false;
    piece_ = std::move(*piece);
    loaded_ = index;
    return true;
}

bool ClipReader::read(uint64_t offset, uint8_t* out, size_t size) {
    while (size > 0) {
        if (!loadPiece(offset / kVideoPiece)) return false;
        const auto within = static_cast<size_t>(offset % kVideoPiece);
        if (within >= piece_.size()) return false;
        const size_t part = std::min(size, piece_.size() - within);
        std::copy_n(piece_.begin() + static_cast<long>(within), part, out);
        out += part;
        offset += part;
        size -= part;
    }
    return true;
}

}  // namespace vigil::storage
