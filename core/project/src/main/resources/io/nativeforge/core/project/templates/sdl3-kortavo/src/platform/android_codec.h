// Owners of the objects of Android's media library, and the functions that came with Android 8: programs are linked for
// older versions as well, so those are looked up when the program runs.
#pragma once

#ifdef __ANDROID__

#include <android/hardware_buffer.h>
#include <media/NdkImageReader.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkMediaMuxer.h>
#include <unistd.h>

#include <memory>
#include <string>
#include <string_view>

#include "base/time.h"
#include "platform/sdl_handles.h"

namespace kortavo::platform {

struct CodecCloser {
    void operator()(AMediaCodec* codec) const {
        AMediaCodec_stop(codec);
        AMediaCodec_delete(codec);
    }
};
using CodecHandle = std::unique_ptr<AMediaCodec, CodecCloser>;
using FormatHandle = std::unique_ptr<AMediaFormat, Deleter<AMediaFormat_delete>>;
using ExtractorHandle = std::unique_ptr<AMediaExtractor, Deleter<AMediaExtractor_delete>>;
using MuxerHandle = std::unique_ptr<AMediaMuxer, Deleter<AMediaMuxer_delete>>;
using WindowHandleNative = std::unique_ptr<ANativeWindow, Deleter<ANativeWindow_release>>;

class FileDescriptor {
public:
    explicit FileDescriptor(int number) : number_(number) {}
    ~FileDescriptor() {
        if (number_ >= 0) ::close(number_);
    }
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    bool valid() const { return number_ >= 0; }
    int number() const { return number_; }

private:
    int number_;
};

struct Android8 {
    media_status_t (*newImageReader)(int32_t width, int32_t height, int32_t format, uint64_t usage, int32_t maxImages, AImageReader** reader);
    media_status_t (*hardwareBufferOf)(const AImage* image, AHardwareBuffer** buffer);
    void (*describe)(const AHardwareBuffer* buffer, AHardwareBuffer_Desc* description);
    media_status_t (*createInputSurface)(AMediaCodec* codec, ANativeWindow** surface);
    media_status_t (*signalEndOfInput)(AMediaCodec* codec);

    // Null on older phones.
    static const Android8* get();
};

int32_t intOf(AMediaFormat* format, const char* key, int32_t otherwise = 0);
int64_t longOf(AMediaFormat* format, const char* key, int64_t otherwise = 0);
std::string typeOf(AMediaFormat* format);

// One track of a file with its decoder: turns "give me the next output" into feeding, waiting and format changes.
class TrackDecoder {
public:
    struct Output {
        size_t index = 0;
        AMediaCodecBufferInfo info{};
    };

    // `kind` is "video/" or "audio/". `surface` takes the pictures, and may be null. Null when it does not work.
    static std::unique_ptr<TrackDecoder> open(const std::string& path, std::string_view kind, ANativeWindow* surface);

    // The next thing decoded, which must be released. False at the end of the track or when the decoder has failed.
    bool next(Output& output);
    void release(const Output& output, bool render) { AMediaCodec_releaseOutputBuffer(codec_.get(), output.index, render); }
    const uint8_t* bytes(const Output& output);
    // Goes on at the last sync point before `time`. Outputs that were not released are gone.
    void seek(Micros time);
    // True when it said so itself, or has said nothing for a long time. The phone may also have taken it away for another app.
    bool failed() const { return failed_; }
    // Where seek(time) would go on, without going there.
    Micros syncBefore(Micros time);

    AMediaFormat* format() const { return format_.get(); }  // of what comes out

private:
    TrackDecoder(const std::string& path);
    void feed();

    FileDescriptor file_;
    ExtractorHandle extractor_{AMediaExtractor_new()};
    CodecHandle codec_;
    FormatHandle format_;
    ExtractorHandle finder_;  // for syncBefore(): looking with the other one would lose its place
    std::string path_, kind_;
    bool fedAll_ = false, ended_ = false, failed_ = false;
};

}  // namespace kortavo::platform

#endif
