// Writes MP4 files with the encoders of the phone. OpenGL draws right into the input of the video encoder.
#ifdef __ANDROID__

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <optional>
#include <vector>

#include "media/media_library.h"
#include "platform/android_codec.h"
#include "platform/egl_context.h"
#include "platform/platform_media.h"

namespace kortavo::platform {
namespace {

constexpr int32_t kFromSurface = 0x7F000789;  // MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface
constexpr int64_t kWait = 10'000;
constexpr auto kGiveUp = std::chrono::seconds(10);  // of an encoder that says nothing at the end

// An encoder and its track of the file.
struct Encoder {
    CodecHandle codec;
    std::optional<size_t> track;  // known when the encoder has said its format
    bool ended = false;
};

// What came out before both tracks were known.
struct Packet {
    const Encoder* from;
    std::vector<uint8_t> bytes;
    AMediaCodecBufferInfo info;
};

const char* typeOf(media::VideoCodec codec) { return codec == media::VideoCodec::Hevc ? "video/hevc" : "video/avc"; }

class CodecWriter final : public media::MovieWriter {
public:
    static std::unique_ptr<CodecWriter> open(const std::string& path, const media::MovieFormat& format, Status& status) {
        std::unique_ptr<CodecWriter> writer(new CodecWriter(path));
        status = writer->prepare(format);
        return status.ok() ? std::move(writer) : nullptr;
    }

    ~CodecWriter() override {
        if (started_) AMediaMuxer_stop(muxer_.get());
    }

    unsigned beginFrame() override { return 0; }

    Status endFrame(Micros time) override {
        if (!context_->present(time * 1000)) return Status::failure("The video encoder stopped");
        return drain(video_, 0);
    }

    Status addSound(const float* samples, size_t frames) override {
        while (frames > 0) {
            const ssize_t index = AMediaCodec_dequeueInputBuffer(audio_.codec.get(), kWait);
            if (Status status = drain(audio_, 0); !status.ok()) return status;
            if (index < 0) continue;
            size_t room = 0;
            auto* const buffer = reinterpret_cast<int16_t*>(AMediaCodec_getInputBuffer(audio_.codec.get(), static_cast<size_t>(index), &room));
            if (buffer == nullptr) return Status::failure("The sound encoder stopped");
            const size_t count = std::min(frames, room / (2 * sizeof(int16_t)));
            std::transform(samples, samples + count * 2, buffer, [](float sample) { return static_cast<int16_t>(std::clamp(sample, -1.0f, 1.0f) * 32767.0f); });
            AMediaCodec_queueInputBuffer(audio_.codec.get(), static_cast<size_t>(index), 0, count * 2 * sizeof(int16_t), static_cast<uint64_t>(media::samplesToTime(soundFrames_)), 0);
            soundFrames_ += static_cast<int64_t>(count);
            samples += count * 2;
            frames -= count;
        }
        return Status::success();
    }

    Status finish() override {
        Android8::get()->signalEndOfInput(video_.codec.get());
        bool told = false;
        const auto until = std::chrono::steady_clock::now() + kGiveUp;
        while (!video_.ended || !audio_.ended) {
            if (!told) {
                const ssize_t index = AMediaCodec_dequeueInputBuffer(audio_.codec.get(), 0);
                told = index >= 0;
                if (told) AMediaCodec_queueInputBuffer(audio_.codec.get(), static_cast<size_t>(index), 0, 0, static_cast<uint64_t>(media::samplesToTime(soundFrames_)), AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
            }
            for (Encoder* encoder : {&video_, &audio_}) {
                if (Status status = drain(*encoder, kWait); !status.ok()) return status;
            }
            if (std::chrono::steady_clock::now() > until) return Status::failure("The encoder did not finish");
        }
        if (!started_) return Status::failure("The encoder gave nothing");
        started_ = false;
        return AMediaMuxer_stop(muxer_.get()) == AMEDIA_OK ? Status::success() : Status::failure("The movie could not be completed. Is the storage full?");
    }

private:
    explicit CodecWriter(const std::string& path) : file_(::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644)) {}

    Status prepare(const media::MovieFormat& format) {
        const Android8* const android = Android8::get();
        if (android == nullptr) return Status::failure("Exports need Android 8 or newer");
        if (!file_.valid()) return Status::failure("The movie file cannot be created");
        muxer_.reset(AMediaMuxer_new(file_.number(), AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4));

        const bool hevc = format.codec == media::VideoCodec::Hevc;
        const char* const type = typeOf(format.codec);
        video_.codec.reset(AMediaCodec_createEncoderByType(type));
        if (!video_.codec) return Status::failure(hevc ? "This phone has no H.265 encoder. Choose H.264" : "This phone has no H.264 encoder");
        const FormatHandle video(AMediaFormat_new());
        AMediaFormat_setString(video.get(), AMEDIAFORMAT_KEY_MIME, type);
        AMediaFormat_setInt32(video.get(), AMEDIAFORMAT_KEY_WIDTH, format.width);
        AMediaFormat_setInt32(video.get(), AMEDIAFORMAT_KEY_HEIGHT, format.height);
        AMediaFormat_setInt32(video.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, kFromSurface);
        AMediaFormat_setInt32(video.get(), AMEDIAFORMAT_KEY_BIT_RATE, format.videoBitRate);
        AMediaFormat_setInt32(video.get(), AMEDIAFORMAT_KEY_FRAME_RATE, format.framesPerSecond);
        AMediaFormat_setInt32(video.get(), AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, format.everyFrameWhole ? 0 : 1);  // seconds, so the movie is easy to edit again
        // BT.709, limited range: what players expect of a video that does not say.
        AMediaFormat_setInt32(video.get(), "color-standard", 1);
        AMediaFormat_setInt32(video.get(), "color-transfer", 3);
        AMediaFormat_setInt32(video.get(), "color-range", 2);
        if (AMediaCodec_configure(video_.codec.get(), video.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK) return unsupported(format);
        ANativeWindow* window = nullptr;
        if (android->createInputSurface(video_.codec.get(), &window) != AMEDIA_OK) return unsupported(format);
        window_.reset(window);
        if (AMediaCodec_start(video_.codec.get()) != AMEDIA_OK) return unsupported(format);

        audio_.codec.reset(AMediaCodec_createEncoderByType("audio/mp4a-latm"));
        const FormatHandle audio(AMediaFormat_new());
        AMediaFormat_setString(audio.get(), AMEDIAFORMAT_KEY_MIME, "audio/mp4a-latm");
        AMediaFormat_setInt32(audio.get(), AMEDIAFORMAT_KEY_SAMPLE_RATE, media::kSampleRate);
        AMediaFormat_setInt32(audio.get(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, media::kChannels);
        AMediaFormat_setInt32(audio.get(), AMEDIAFORMAT_KEY_BIT_RATE, format.audioBitRate);
        AMediaFormat_setInt32(audio.get(), AMEDIAFORMAT_KEY_AAC_PROFILE, 2);  // low complexity
        if (!audio_.codec || AMediaCodec_configure(audio_.codec.get(), audio.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK ||
            AMediaCodec_start(audio_.codec.get()) != AMEDIA_OK) {
            return Status::failure("This phone cannot encode the sound");
        }
        context_ = EglContext::create(window_.get());
        return context_ ? Status::success() : Status::failure("OpenGL cannot draw for the video encoder");
    }

    static Status unsupported(const media::MovieFormat& format) {
        return Status::failure("This phone cannot encode " + std::to_string(format.width) + " x " + std::to_string(format.height) + ". Choose a smaller size");
    }

    // Moves what the encoder has finished into the file.
    Status drain(Encoder& encoder, int64_t wait) {
        while (!encoder.ended) {
            AMediaCodecBufferInfo info{};
            const ssize_t index = AMediaCodec_dequeueOutputBuffer(encoder.codec.get(), &info, wait);
            if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) return Status::success();
            if (index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
                const FormatHandle format(AMediaCodec_getOutputFormat(encoder.codec.get()));
                const ssize_t track = AMediaMuxer_addTrack(muxer_.get(), format.get());
                if (track < 0) return Status::failure("The movie file refuses this format");
                encoder.track = static_cast<size_t>(track);
                if (Status status = startWhenKnown(); !status.ok()) return status;
                continue;
            }
            if (index < 0) return Status::failure("The encoder stopped");
            size_t size = 0;
            const uint8_t* const buffer = AMediaCodec_getOutputBuffer(encoder.codec.get(), static_cast<size_t>(index), &size);
            Status status = Status::success();
            // The settings of the codec are in the format already.
            if (buffer != nullptr && info.size > 0 && (info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0) status = store(encoder, buffer, info);
            encoder.ended = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
            AMediaCodec_releaseOutputBuffer(encoder.codec.get(), static_cast<size_t>(index), false);
            if (!status.ok()) return status;
        }
        return Status::success();
    }

    Status startWhenKnown() {
        if (!video_.track || !audio_.track) return Status::success();
        if (AMediaMuxer_start(muxer_.get()) != AMEDIA_OK) return Status::failure("The movie file cannot be written");
        started_ = true;
        for (const Packet& packet : waiting_) {
            if (Status status = store(*packet.from, packet.bytes.data(), packet.info); !status.ok()) return status;
        }
        waiting_.clear();
        return Status::success();
    }

    Status store(const Encoder& encoder, const uint8_t* buffer, const AMediaCodecBufferInfo& info) {
        if (!started_) {
            Packet packet{&encoder, std::vector<uint8_t>(buffer + info.offset, buffer + info.offset + info.size), info};
            packet.info.offset = 0;
            waiting_.push_back(std::move(packet));
            return Status::success();
        }
        const bool written = AMediaMuxer_writeSampleData(muxer_.get(), *encoder.track, buffer, &info) == AMEDIA_OK;
        return written ? Status::success() : Status::failure("The movie cannot be written. Is the storage full?");
    }

    FileDescriptor file_;
    MuxerHandle muxer_;
    WindowHandleNative window_;
    Encoder video_, audio_;
    std::unique_ptr<EglContext> context_;  // goes first: it draws into the encoder
    std::vector<Packet> waiting_;
    bool started_ = false;
    int64_t soundFrames_ = 0;
};

// "the phone's encoder chip", and its name. Android puts chips before programs, so this is the one an export gets.
std::string nameOfEncoder(const char* type) {
    using GetName = media_status_t (*)(AMediaCodec*, char**);
    using ReleaseName = void (*)(AMediaCodec*, char*);
    static const auto getName = reinterpret_cast<GetName>(dlsym(RTLD_DEFAULT, "AMediaCodec_getName"));  // Android 9
    static const auto releaseName = reinterpret_cast<ReleaseName>(dlsym(RTLD_DEFAULT, "AMediaCodec_releaseName"));
    const CodecHandle codec(AMediaCodec_createEncoderByType(type));
    if (!codec) return "none on this phone";
    char* found = nullptr;
    if (getName == nullptr || releaseName == nullptr || getName(codec.get(), &found) != AMEDIA_OK || found == nullptr) return "";
    const std::string name = found;
    releaseName(codec.get(), found);
    const bool isProgram = name.starts_with("c2.android.") || name.starts_with("OMX.google.");
    return (isProgram ? "a program: " : "the chip: ") + name;
}

class AndroidWriters final : public media::MovieWriterFactory {
public:
    std::unique_ptr<media::MovieWriter> create(const std::string& path, const media::MovieFormat& format, Status& status) override { return CodecWriter::open(path, format, status); }

    std::string encoderName(media::VideoCodec codec) override {
        // Asking takes a moment, so it happens beside, once.
        std::shared_future<std::string>& name = names_[codec == media::VideoCodec::Hevc ? 1 : 0];
        if (!name.valid()) name = std::async(std::launch::async, nameOfEncoder, typeOf(codec)).share();
        return name.wait_for(std::chrono::seconds(0)) == std::future_status::ready ? name.get() : "";
    }

private:
    std::array<std::shared_future<std::string>, 2> names_;
};

}  // namespace

std::unique_ptr<media::MovieWriterFactory> makeMovieWriters() { return std::make_unique<AndroidWriters>(); }

}  // namespace kortavo::platform

#endif
