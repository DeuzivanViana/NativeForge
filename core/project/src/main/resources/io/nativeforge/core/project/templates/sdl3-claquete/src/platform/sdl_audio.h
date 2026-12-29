#pragma once

#include <atomic>
#include <functional>

#include "engine/devices.h"
#include "platform/mailbox.h"
#include "platform/sdl_handles.h"

namespace claquete::platform {

class SdlSpeaker final : public engine::AudioOutput {
public:
    bool start(std::function<void(float* samples, size_t frames)> fill) override;
    void stop() override { stream_.reset(); }
    Micros latency() const override { return latency_; }

private:
    static void SDLCALL onWanted(void* self, SDL_AudioStream* stream, int wanted, int total);

    std::function<void(float*, size_t)> fill_;
    std::vector<float> block_;  // of the thread of the loudspeaker
    std::atomic<Micros> latency_{0};
    AudioStreamHandle stream_;  // goes first: its thread uses the rest
};

// Writes a WAV file.
class SdlRecorder final : public engine::SoundRecorder {
public:
    explicit SdlRecorder(Mailbox& mailbox) : mailbox_(mailbox) {}

    void start(const std::string& path, std::function<void(const Status&)> started) override;
    Status stop() override;
    float level() const override { return level_; }

private:
    static void SDLCALL onRecorded(void* self, SDL_AudioStream* stream, int more, int total);
    Status open(const std::string& path);

    [[maybe_unused]] Mailbox& mailbox_;  // only phones ask for the permission
    std::string path_;
    std::vector<int16_t> samples_;  // of the recording thread while it runs
    std::atomic<float> level_{0};
    AudioStreamHandle stream_;
};

}  // namespace claquete::platform
