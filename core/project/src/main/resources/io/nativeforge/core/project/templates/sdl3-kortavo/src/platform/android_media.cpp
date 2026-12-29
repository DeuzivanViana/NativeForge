// Reads files with the decoders of the phone. Pictures of videos stay in the memory of its video hardware.
#ifdef __ANDROID__

#include <fcntl.h>
#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <optional>
#include <thread>

#include "audio/pcm_converter.h"
#include "platform/android_codec.h"
#include "platform/image_files.h"
#include "platform/platform_media.h"

namespace kortavo::platform {
namespace {

using timeline::Asset;
using timeline::AssetKind;

// Pictures in use at once: the preview shows one, the GPU still reads some, and one is on its way.
constexpr int kImages = 8;
constexpr Micros kTolerance = 2'000;               // times of frames are rounded in files
constexpr Micros kWorthASeek = kSecond * 3 / 2;    // decoding this far is slower than looking for a sync point
constexpr auto kImageWait = std::chrono::milliseconds(500);

using ReaderPtr = std::shared_ptr<AImageReader>;

class HardwareFrame final : public media::Frame {
public:
    HardwareFrame(ReaderPtr reader, AImage* image, AHardwareBuffer* buffer) : reader_(std::move(reader)), image_(image), buffer_(buffer) {}
    ~HardwareFrame() override { AImage_delete(image_); }
    HardwareFrame(const HardwareFrame&) = delete;
    HardwareFrame& operator=(const HardwareFrame&) = delete;

    void* hardwareBuffer() const override { return buffer_; }

private:
    ReaderPtr reader_;  // images must not outlive it
    AImage* image_;
    AHardwareBuffer* buffer_;
};

class CodecVideo final : public media::VideoReader {
public:
    static std::unique_ptr<CodecVideo> open(const std::string& path, const Asset& asset, int rotation) {
        const Android8* const android = Android8::get();
        const bool turned = rotation % 180 != 0;
        const int width = turned ? asset.height : asset.width, height = turned ? asset.width : asset.height;
        AImageReader* reader = nullptr;
        if (android == nullptr || android->newImageReader(width, height, AIMAGE_FORMAT_PRIVATE, AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE, kImages, &reader) != AMEDIA_OK) return nullptr;
        std::unique_ptr<CodecVideo> video(new CodecVideo(ReaderPtr(reader, AImageReader_delete), width, height, rotation));
        ANativeWindow* window = nullptr;  // belongs to the reader
        if (AImageReader_getWindow(reader, &window) != AMEDIA_OK) return nullptr;
        video->decoder_ = TrackDecoder::open(path, "video/", window);
        return video->decoder_ ? std::move(video) : nullptr;
    }

    media::FramePtr frameAt(Micros time) override {
        bool there = false;
        return go(time, std::nullopt, there);
    }

    media::FramePtr frameBy(Micros time, std::chrono::milliseconds patience, bool& there) override {
        return go(time, std::chrono::steady_clock::now() + patience, there);
    }

    void stopWhen(const std::atomic<bool>* stop) override { stop_ = stop; }

    // The picture a decoder can begin with. Those after it need all before them.
    media::FramePtr frameNear(Micros time) override {
        if (!lost_ && frame_ && time >= frame_->time && time <= position_ + kWorthASeek) return frameAt(time);
        seek(time);
        TrackDecoder::Output output;
        return decoder_->next(output) && show(output) ? frame_ : nullptr;
    }

private:
    CodecVideo(ReaderPtr reader, int width, int height, int rotation) : reader_(std::move(reader)), width_(width), height_(height), rotation_(rotation) {}

    // Up to `time`, or as far as it gets until `until`.
    media::FramePtr go(Micros time, std::optional<std::chrono::steady_clock::time_point> until, bool& there) {
        there = true;
        const Micros upTo = time + kTolerance;
        if (frame_ && frame_->time <= upTo && (ended_ || (following_ && following_->info.presentationTimeUs > upTo))) return frame_;
        // Far ahead, a seek helps only when there is a sync point in between. Without one it would go back, and a decoder
        // that cannot keep up with a long way between two of them would show the first one again and again.
        const bool isFar = upTo > position_ + kWorthASeek && decoder_->syncBefore(time) > position_;
        if (lost_ || isFar || (frame_ && upTo < frame_->time)) seek(time);

        // Goes through the frames up to `time` and shows only the last of them; the one after it is kept for the next call.
        std::optional<TrackDecoder::Output> last;
        while (!following_ || following_->info.presentationTimeUs <= upTo) {
            if (stop_ != nullptr && *stop_) {
                if (last) decoder_->release(*last, false);
                lost_ = true;
                return nullptr;
            }
            if (following_) {
                if (last) decoder_->release(*last, false);
                last = std::exchange(following_, std::nullopt);
                if (until && std::chrono::steady_clock::now() > *until) {
                    there = false;
                    return show(*last) ? frame_ : nullptr;
                }
            }
            TrackDecoder::Output output;
            if (!decoder_->next(output)) {
                // The last picture would stand still for as long as the movie plays.
                if (decoder_->failed()) return nullptr;
                ended_ = true;
                break;
            }
            position_ = output.info.presentationTimeUs;
            following_ = output;
        }
        // Before the first frame, that one is shown.
        if (!last && !frame_) last = std::exchange(following_, std::nullopt);
        if (last && !show(*last)) return nullptr;
        return frame_;
    }

    void seek(Micros time) {
        following_.reset();
        ended_ = lost_ = false;
        frame_.reset();
        decoder_->seek(time);
        position_ = time;
    }

    // False when the picture does not come, and then none will.
    bool show(const TrackDecoder::Output& output) {
        decoder_->release(output, true);
        AImage* image = nullptr;
        const auto until = std::chrono::steady_clock::now() + kImageWait;
        while (AImageReader_acquireNextImage(reader_.get(), &image) != AMEDIA_OK) {
            if (std::chrono::steady_clock::now() > until) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const Android8& android = *Android8::get();
        AHardwareBuffer* buffer = nullptr;
        if (android.hardwareBufferOf(image, &buffer) != AMEDIA_OK || buffer == nullptr) {
            AImage_delete(image);
            return false;
        }
        auto frame = std::make_shared<HardwareFrame>(reader_, image, buffer);
        frame->width = width_;
        frame->height = height_;
        frame->rotation = rotation_;
        frame->time = output.info.presentationTimeUs;
        AHardwareBuffer_Desc about{};
        android.describe(buffer, &about);
        frame->usedWidth = usedPart(width_, static_cast<int>(about.width));
        frame->usedHeight = usedPart(height_, static_cast<int>(about.height));
        frame_ = std::move(frame);
        return true;
    }

    static float usedPart(int picture, int buffer) { return buffer > picture ? static_cast<float>(picture) / static_cast<float>(buffer) : 1.0f; }

    ReaderPtr reader_;
    int width_, height_, rotation_;
    std::unique_ptr<TrackDecoder> decoder_;  // goes before the reader it draws into
    std::optional<TrackDecoder::Output> following_;
    Micros position_ = 0;
    bool ended_ = false;
    bool lost_ = false;  // stopped halfway: only a seek helps
    const std::atomic<bool>* stop_ = nullptr;
    media::FramePtr frame_;
};

class CodecAudio final : public media::AudioReader {
public:
    explicit CodecAudio(std::unique_ptr<TrackDecoder> decoder) : decoder_(std::move(decoder)) {}

    void seek(Micros time) override {
        decoder_->seek(time);
        ready_.clear();
        taken_ = 0;
        converter_.reset();
        startAt_ = time;
    }

    size_t read(float* samples, size_t frames) override {
        while (ready_.size() / 2 - taken_ < frames && decodeMore()) {}
        const size_t count = std::min(frames, ready_.size() / 2 - taken_);
        std::copy_n(ready_.begin() + static_cast<std::ptrdiff_t>(taken_ * 2), count * 2, samples);
        taken_ += count;
        if (taken_ > kKeep) {
            ready_.erase(ready_.begin(), ready_.begin() + static_cast<std::ptrdiff_t>(taken_ * 2));
            taken_ = 0;
        }
        return count;
    }

private:
    static constexpr size_t kKeep = 16'384;
    static constexpr int kFloat = 4;  // AudioFormat.ENCODING_PCM_FLOAT

    bool decodeMore() {
        TrackDecoder::Output output;
        if (!decoder_->next(output)) return false;
        const int channels = std::max(1, intOf(decoder_->format(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, 2));
        const int rate = std::max(1, intOf(decoder_->format(), AMEDIAFORMAT_KEY_SAMPLE_RATE, media::kSampleRate));
        const bool isFloat = intOf(decoder_->format(), "pcm-encoding", 2) == kFloat;
        const size_t frames = static_cast<size_t>(output.info.size) / (isFloat ? sizeof(float) : sizeof(int16_t)) / static_cast<size_t>(channels);
        if (const uint8_t* const bytes = decoder_->bytes(output)) {
            decoded_.resize(frames * static_cast<size_t>(channels));
            if (isFloat) {
                std::copy_n(reinterpret_cast<const float*>(bytes), decoded_.size(), decoded_.begin());
            } else {
                std::transform(reinterpret_cast<const int16_t*>(bytes), reinterpret_cast<const int16_t*>(bytes) + decoded_.size(), decoded_.begin(),
                               [](int16_t sample) { return static_cast<float>(sample) / 32768.0f; });
            }
        }
        decoder_->release(output, false);

        size_t skipped = 0;
        if (startAt_) {
            // Sync points lie before the wanted time; and some tracks begin late, which is silence.
            const Micros early = *startAt_ - output.info.presentationTimeUs;
            if (early > 0) skipped = std::min(frames, static_cast<size_t>(early * rate / kSecond));
            if (early < 0) ready_.resize(ready_.size() + static_cast<size_t>(media::timeToSamples(std::min(-early, kSecond * 60))) * 2, 0.0f);
            if (skipped == frames) return true;
            startAt_.reset();
        }
        if (!converter_) converter_.emplace(rate, channels);
        converter_->convert(decoded_.data() + skipped * static_cast<size_t>(channels), frames - skipped, ready_);
        return true;
    }

    std::unique_ptr<TrackDecoder> decoder_;
    std::optional<audio::PcmConverter> converter_;  // made when the decoder has said what it gives
    std::optional<Micros> startAt_ = 0;             // until the first sound after a seek
    std::vector<float> decoded_, ready_;
    size_t taken_ = 0;  // pairs of ready_
};

class AndroidLibrary final : public media::MediaLibrary {
public:
    Status probe(const std::string& path, Asset& asset) override {
        int rotation = 0;
        return probe(path, asset, rotation);
    }

    std::unique_ptr<media::VideoReader> openVideo(const std::string& path) override {
        Asset asset;
        int rotation = 0;
        if (!probe(path, asset, rotation).ok() || asset.kind != AssetKind::Video) return nullptr;
        return CodecVideo::open(path, asset, rotation);
    }

    std::unique_ptr<media::AudioReader> openAudio(const std::string& path) override {
        std::unique_ptr<TrackDecoder> decoder = TrackDecoder::open(path, "audio/", nullptr);
        return decoder ? std::make_unique<CodecAudio>(std::move(decoder)) : nullptr;
    }

    media::FramePtr loadImage(const std::string& path) override { return platform::loadImage(path); }

private:
    static Status probe(const std::string& path, Asset& asset, int& rotation) {
        asset.path = path;
        asset.width = asset.height = 0;
        asset.hasAudio = false;
        asset.duration = 0;
        bool hasVideo = false;
        const FileDescriptor file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
        struct stat about {};
        if (!file.valid() || fstat(file.number(), &about) != 0) return Status::failure("The file cannot be opened");
        const ExtractorHandle extractor(AMediaExtractor_new());
        if (AMediaExtractor_setDataSourceFd(extractor.get(), file.number(), 0, about.st_size) == AMEDIA_OK) {
            for (size_t i = 0; i < AMediaExtractor_getTrackCount(extractor.get()); i++) {
                const FormatHandle format(AMediaExtractor_getTrackFormat(extractor.get(), i));
                const std::string type = typeOf(format.get());
                if (type.starts_with("audio/")) asset.hasAudio = true;
                if (type.starts_with("video/") && !hasVideo) {
                    hasVideo = true;
                    asset.width = intOf(format.get(), AMEDIAFORMAT_KEY_WIDTH);
                    asset.height = intOf(format.get(), AMEDIAFORMAT_KEY_HEIGHT);
                    rotation = ((intOf(format.get(), "rotation-degrees") % 360) + 360) % 360;
                    if (rotation % 180 != 0) std::swap(asset.width, asset.height);
                }
                if (type.starts_with("audio/") || type.starts_with("video/")) asset.duration = std::max<Micros>(asset.duration, longOf(format.get(), AMEDIAFORMAT_KEY_DURATION));
            }
        }
        if (hasVideo && (asset.width <= 0 || asset.height <= 0)) return Status::failure("This video has no size");
        if (hasVideo && Android8::get() == nullptr) return Status::failure("Videos need Android 8 or newer");
        if ((hasVideo || asset.hasAudio) && asset.duration > 0) {
            asset.kind = hasVideo ? AssetKind::Video : AssetKind::Audio;
            return Status::success();
        }
        const media::FramePtr image = platform::loadImage(path);
        if (!image) return Status::failure("This is no video, picture or sound that can be read");
        asset.kind = AssetKind::Image;
        asset.width = image->shownWidth();
        asset.height = image->shownHeight();
        asset.hasAudio = false;
        asset.duration = 0;
        return Status::success();
    }
};

}  // namespace

std::unique_ptr<media::MediaLibrary> makeMediaLibrary() { return std::make_unique<AndroidLibrary>(); }

}  // namespace kortavo::platform

#endif
