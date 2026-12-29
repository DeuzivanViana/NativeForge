#include "platform/sdl_audio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "base/files.h"
#include "media/media_library.h"

namespace claquete::platform {
namespace {

constexpr int kRecordRate = 48'000;
constexpr size_t kLongest = static_cast<size_t>(kRecordRate) * 60 * 30;  // half an hour

template <typename Value>
void put(std::string& file, Value value) {
    file.append(reinterpret_cast<const char*>(&value), sizeof value);  // phones and PCs are little-endian, as WAV is
}

std::string wavOf(const std::vector<int16_t>& samples) {
    const auto bytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    std::string file = "RIFF";
    put<uint32_t>(file, 36 + bytes);
    file += "WAVEfmt ";
    put<uint32_t>(file, 16);
    put<uint16_t>(file, 1);  // plain numbers
    put<uint16_t>(file, 1);  // one channel
    put<uint32_t>(file, kRecordRate);
    put<uint32_t>(file, kRecordRate * 2);
    put<uint16_t>(file, 2);
    put<uint16_t>(file, 16);
    file += "data";
    put<uint32_t>(file, bytes);
    file.append(reinterpret_cast<const char*>(samples.data()), bytes);
    return file;
}

}  // namespace

// ---------------------------------------------------------------- loudspeaker

bool SdlSpeaker::start(std::function<void(float*, size_t)> fill) {
    stream_.reset();
    fill_ = std::move(fill);
    constexpr SDL_AudioSpec wanted{SDL_AUDIO_F32, media::kChannels, media::kSampleRate};
    stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &wanted, onWanted, this));
    if (!stream_) return false;
    // What the device holds is heard after what is asked for now; phones add about as much again on the way.
    SDL_AudioSpec device{};
    int frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_.get()), &device, &frames) && device.freq > 0) latency_ = 2 * frames * kSecond / device.freq;
    return SDL_ResumeAudioStreamDevice(stream_.get());
}

void SDLCALL SdlSpeaker::onWanted(void* self, SDL_AudioStream* stream, int wanted, int) {
    auto& speaker = *static_cast<SdlSpeaker*>(self);
    const size_t frames = static_cast<size_t>(std::max(wanted, 0)) / (sizeof(float) * media::kChannels);
    if (frames == 0) return;
    speaker.block_.resize(frames * media::kChannels);
    speaker.fill_(speaker.block_.data(), frames);
    SDL_PutAudioStreamData(stream, speaker.block_.data(), static_cast<int>(speaker.block_.size() * sizeof(float)));
}

// ---------------------------------------------------------------- microphone

void SdlRecorder::start(const std::string& path, std::function<void(const Status&)> started) {
#ifdef SDL_PLATFORM_ANDROID
    struct Question {
        SdlRecorder& recorder;
        std::string path;
        std::function<void(const Status&)> started;
    };
    auto* const question = new Question{*this, path, std::move(started)};
    const auto answered = [](void* data, const char*, bool granted) {
        const std::shared_ptr<Question> asked(static_cast<Question*>(data));
        asked->recorder.mailbox_.post([asked, granted] {
            asked->started(granted ? asked->recorder.open(asked->path)
                                   : Status::failure("The microphone is not allowed. Export the app with the Microphone permission, and allow it when it asks"));
        });
    };
    if (!SDL_RequestAndroidPermission("android.permission.RECORD_AUDIO", answered, question)) answered(question, "", false);
#else
    started(open(path));
#endif
}

Status SdlRecorder::open(const std::string& path) {
    path_ = path;
    samples_.clear();
    level_ = 0;
    constexpr SDL_AudioSpec wanted{SDL_AUDIO_S16, 1, kRecordRate};
    stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &wanted, onRecorded, this));
    if (!stream_ || !SDL_ResumeAudioStreamDevice(stream_.get())) {
        stream_.reset();
        return Status::failure("The microphone does not open: another app may be using it");
    }
    return Status::success();
}

void SDLCALL SdlRecorder::onRecorded(void* self, SDL_AudioStream* stream, int, int) {
    auto& recorder = *static_cast<SdlRecorder*>(self);
    const int bytes = SDL_GetAudioStreamAvailable(stream);
    if (bytes <= 0 || recorder.samples_.size() >= kLongest) return;
    const size_t before = recorder.samples_.size();
    recorder.samples_.resize(before + static_cast<size_t>(bytes) / sizeof(int16_t));
    const int got = SDL_GetAudioStreamData(stream, recorder.samples_.data() + before, bytes);
    recorder.samples_.resize(before + static_cast<size_t>(std::max(got, 0)) / sizeof(int16_t));
    int loudest = 0;
    for (size_t i = before; i < recorder.samples_.size(); i++) loudest = std::max(loudest, std::abs(static_cast<int>(recorder.samples_[i])));
    recorder.level_ = std::max(static_cast<float>(loudest) / 32768.0f, recorder.level_ * 0.8f);
}

Status SdlRecorder::stop() {
    if (!stream_) return Status::failure("Nothing was recorded");
    stream_.reset();
    if (samples_.empty()) return Status::failure("The microphone gave no sound");
    const Status written = files::write(path_, wavOf(samples_));
    samples_ = {};
    return written;
}

}  // namespace claquete::platform
