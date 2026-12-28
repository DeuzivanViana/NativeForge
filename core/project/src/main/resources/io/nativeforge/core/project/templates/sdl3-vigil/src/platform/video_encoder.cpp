#ifdef __ANDROID__

#include "platform/video_encoder.h"

#include <SDL3/SDL.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <media/NdkMediaFormat.h>

namespace vigil::platform {
namespace {

constexpr char kMime[] = "video/avc";
constexpr int32_t kColorFormatSurface = 0x7F000789;  // MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface
constexpr int32_t kFramesPerSecond = 30;
constexpr int32_t kSecondsBetweenKeys = 1;  // a recording begins at a key frame
constexpr uint32_t kFlagKeyFrame = 1;       // MediaCodec.BUFFER_FLAG_KEY_FRAME

// It exists since Android 8, and the program is built for Android 7, where the encoder is then left out.
using CreateInputSurface = media_status_t (*)(AMediaCodec*, ANativeWindow**);
CreateInputSurface findCreateInputSurface() {
    static const auto function = [] {
        void* library = ::dlopen("libmediandk.so", RTLD_NOW);
        return library == nullptr ? nullptr : reinterpret_cast<CreateInputSurface>(::dlsym(library, "AMediaCodec_createInputSurface"));
    }();
    return function;
}

struct FormatDeleter {
    void operator()(AMediaFormat* format) const { AMediaFormat_delete(format); }
};

}  // namespace

std::unique_ptr<VideoEncoder> VideoEncoder::create(media::Size size, int bitsPerSecond, media::Rotation rotation) {
    const CreateInputSurface createInputSurface = findCreateInputSurface();
    if (createInputSurface == nullptr) return nullptr;
    std::unique_ptr<VideoEncoder> encoder(new VideoEncoder);
    encoder->codec_ = AMediaCodec_createEncoderByType(kMime);
    if (encoder->codec_ == nullptr) return nullptr;

    const std::unique_ptr<AMediaFormat, FormatDeleter> format(AMediaFormat_new());
    AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, kMime);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_WIDTH, size.width);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_HEIGHT, size.height);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_BIT_RATE, bitsPerSecond);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_FRAME_RATE, kFramesPerSecond);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, kSecondsBetweenKeys);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, kColorFormatSurface);
    AMediaCodec* codec = encoder->codec_;
    if (AMediaCodec_configure(codec, format.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK) return nullptr;
    if (createInputSurface(codec, &encoder->surface_) != AMEDIA_OK || AMediaCodec_start(codec) != AMEDIA_OK) return nullptr;
    encoder->started_ = true;
    encoder->format_.size = size;
    encoder->format_.rotation = rotation;
    return encoder;
}

VideoEncoder::~VideoEncoder() {
    if (started_) AMediaCodec_stop(codec_);
    if (surface_ != nullptr) ANativeWindow_release(surface_);
    if (codec_ != nullptr) AMediaCodec_delete(codec_);
}

void VideoEncoder::drain(const std::function<void(media::VideoSample)>& take) {
    AMediaCodecBufferInfo info;
    for (;;) {
        const ssize_t index = AMediaCodec_dequeueOutputBuffer(codec_, &info, 0);
        if (index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED || index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) continue;
        if (index < 0) return;
        size_t capacity = 0;
        const uint8_t* data = AMediaCodec_getOutputBuffer(codec_, static_cast<size_t>(index), &capacity);
        if (data != nullptr && info.size > 0) {
            media::VideoSample sample;
            sample.time = info.presentationTimeUs;
            sample.key = (info.flags & kFlagKeyFrame) != 0;
            // The first buffer has only the SPS and PPS, which go to the format.
            sample.data = media::toMp4Sample(data + info.offset, static_cast<size_t>(info.size), format_);
            if (!sample.data.empty()) take(std::move(sample));
        }
        AMediaCodec_releaseOutputBuffer(codec_, static_cast<size_t>(index), false);
    }
}

}  // namespace vigil::platform

#endif
