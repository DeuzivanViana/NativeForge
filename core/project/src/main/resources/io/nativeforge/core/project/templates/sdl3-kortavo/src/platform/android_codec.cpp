#ifdef __ANDROID__

#include "platform/android_codec.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <chrono>

namespace kortavo::platform {
namespace {

constexpr int64_t kWait = 10'000;                       // microseconds for one look at the decoder
constexpr auto kGiveUp = std::chrono::seconds(4);       // of a decoder that says nothing

template <typename Function>
bool look(void* library, const char* name, Function& function) {
    function = reinterpret_cast<Function>(library == nullptr ? nullptr : dlsym(library, name));
    return function != nullptr;
}

}  // namespace

const Android8* Android8::get() {
    static const Android8* const found = []() -> const Android8* {
        static Android8 functions;
        void* const media = dlopen("libmediandk.so", RTLD_NOW);
        void* const android = dlopen("libandroid.so", RTLD_NOW);
        const bool all = look(media, "AImageReader_newWithUsage", functions.newImageReader) && look(media, "AImage_getHardwareBuffer", functions.hardwareBufferOf) &&
                         look(android, "AHardwareBuffer_describe", functions.describe) && look(media, "AMediaCodec_createInputSurface", functions.createInputSurface) &&
                         look(media, "AMediaCodec_signalEndOfInputStream", functions.signalEndOfInput);
        return all ? &functions : nullptr;
    }();
    return found;
}

int32_t intOf(AMediaFormat* format, const char* key, int32_t otherwise) {
    int32_t value = otherwise;
    return AMediaFormat_getInt32(format, key, &value) ? value : otherwise;
}

int64_t longOf(AMediaFormat* format, const char* key, int64_t otherwise) {
    int64_t value = otherwise;
    return AMediaFormat_getInt64(format, key, &value) ? value : otherwise;
}

std::string typeOf(AMediaFormat* format) {
    const char* type = nullptr;
    return AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &type) && type != nullptr ? type : "";
}

TrackDecoder::TrackDecoder(const std::string& path) : file_(::open(path.c_str(), O_RDONLY | O_CLOEXEC)), path_(path) {}

std::unique_ptr<TrackDecoder> TrackDecoder::open(const std::string& path, std::string_view kind, ANativeWindow* surface) {
    std::unique_ptr<TrackDecoder> decoder(new TrackDecoder(path));
    struct stat about {};
    if (!decoder->file_.valid() || fstat(decoder->file_.number(), &about) != 0) return nullptr;
    AMediaExtractor* const extractor = decoder->extractor_.get();
    if (AMediaExtractor_setDataSourceFd(extractor, decoder->file_.number(), 0, about.st_size) != AMEDIA_OK) return nullptr;
    for (size_t i = 0; i < AMediaExtractor_getTrackCount(extractor); i++) {
        FormatHandle format(AMediaExtractor_getTrackFormat(extractor, i));
        const std::string type = typeOf(format.get());
        if (!type.starts_with(kind)) continue;
        AMediaExtractor_selectTrack(extractor, i);
        decoder->codec_.reset(AMediaCodec_createDecoderByType(type.c_str()));
        if (!decoder->codec_) return nullptr;
        // Whoever draws the picture turns it.
        AMediaFormat_setInt32(format.get(), "rotation-degrees", 0);
        if (AMediaCodec_configure(decoder->codec_.get(), format.get(), surface, nullptr, 0) != AMEDIA_OK) return nullptr;
        if (AMediaCodec_start(decoder->codec_.get()) != AMEDIA_OK) return nullptr;
        decoder->format_ = std::move(format);
        decoder->kind_ = kind;
        return decoder;
    }
    return nullptr;
}

void TrackDecoder::feed() {
    while (!fedAll_) {
        const ssize_t index = AMediaCodec_dequeueInputBuffer(codec_.get(), 0);
        if (index < 0) return;
        size_t room = 0;
        uint8_t* const buffer = AMediaCodec_getInputBuffer(codec_.get(), static_cast<size_t>(index), &room);
        const ssize_t size = buffer == nullptr ? -1 : AMediaExtractor_readSampleData(extractor_.get(), buffer, room);
        if (size < 0) {
            AMediaCodec_queueInputBuffer(codec_.get(), static_cast<size_t>(index), 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
            fedAll_ = true;
            return;
        }
        const int64_t time = AMediaExtractor_getSampleTime(extractor_.get());
        AMediaCodec_queueInputBuffer(codec_.get(), static_cast<size_t>(index), 0, static_cast<size_t>(size), static_cast<uint64_t>(std::max<int64_t>(time, 0)), 0);
        AMediaExtractor_advance(extractor_.get());
    }
}

bool TrackDecoder::next(Output& output) {
    const auto started = std::chrono::steady_clock::now();
    while (!ended_ && !failed_) {
        feed();
        const ssize_t index = AMediaCodec_dequeueOutputBuffer(codec_.get(), &output.info, kWait);
        if (index >= 0) {
            output.index = static_cast<size_t>(index);
            ended_ = (output.info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
            if (output.info.size > 0) return true;
            release(output, false);
        } else if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            format_.reset(AMediaCodec_getOutputFormat(codec_.get()));
        } else if (index != AMEDIACODEC_INFO_TRY_AGAIN_LATER && index != AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
            failed_ = true;
        } else if (std::chrono::steady_clock::now() - started > kGiveUp) {
            failed_ = true;
        }
    }
    return false;
}

const uint8_t* TrackDecoder::bytes(const Output& output) {
    size_t size = 0;
    const uint8_t* const buffer = AMediaCodec_getOutputBuffer(codec_.get(), output.index, &size);
    return buffer == nullptr ? nullptr : buffer + output.info.offset;
}

void TrackDecoder::seek(Micros time) {
    AMediaExtractor_seekTo(extractor_.get(), time, AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
    AMediaCodec_flush(codec_.get());
    fedAll_ = ended_ = false;
}

Micros TrackDecoder::syncBefore(Micros time) {
    if (!finder_) {
        finder_.reset(AMediaExtractor_new());
        // A descriptor of its own: two that share one would move each other's place in the file.
        const FileDescriptor file(::open(path_.c_str(), O_RDONLY | O_CLOEXEC));
        struct stat about {};
        if (file.valid() && fstat(file.number(), &about) == 0 && AMediaExtractor_setDataSourceFd(finder_.get(), file.number(), 0, about.st_size) == AMEDIA_OK) {
            for (size_t i = 0; i < AMediaExtractor_getTrackCount(finder_.get()); i++) {
                const FormatHandle format(AMediaExtractor_getTrackFormat(finder_.get(), i));
                if (!typeOf(format.get()).starts_with(kind_)) continue;
                AMediaExtractor_selectTrack(finder_.get(), i);
                break;
            }
        }
    }
    AMediaExtractor_seekTo(finder_.get(), time, AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
    return AMediaExtractor_getSampleTime(finder_.get());
}

}  // namespace kortavo::platform

#endif
