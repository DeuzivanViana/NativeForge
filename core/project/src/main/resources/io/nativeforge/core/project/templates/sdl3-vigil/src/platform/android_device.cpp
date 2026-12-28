// The phone through NativeForge's android-bridge library: see the headers in <nf/>.
#ifdef __ANDROID__

#include <SDL3/SDL.h>
#include <nf/android.hpp>

#include "platform/android_camera.h"
#include "platform/device.h"

namespace vigil::platform {
namespace {

constexpr char kKeyName[] = "vigil-master";

class AndroidDevice final : public Device {
public:
    void copy(const std::string& text) override { nf::clipboard::set(text); }

    void askOwner(const std::string& why, std::function<void()> answer) override {
        const nf_result result = nf::biometric::status();
        if (result == NF_OK) {
            answer_ = std::move(answer);
            // Another number each time, so a late answer to an old question opens nothing.
            nf::biometric::ask(++question_, why, "Vigil");
            return;
        }
        // Without a screen lock there is nothing to ask for: whoever holds the phone has everything on it.
        SDL_Log("The phone has no screen lock to ask for (%d)", static_cast<int>(result));
        answer();
    }

    void update() override {
        while (const auto event = nf::poll()) {
            if (event->type != NF_EVENT_BIOMETRIC || event->id != question_) continue;
            const auto answer = std::exchange(answer_, nullptr);
            if (event->result == NF_OK && answer) answer();
        }
    }

private:
    std::function<void()> answer_;
    int question_ = 0;
};

class KeystoreVault final : public security::KeyVault {
public:
    std::optional<security::Bytes> wrap(const security::Bytes& secret) override { return nf::secret::seal(kKeyName, secret); }
    std::optional<security::Bytes> unwrap(const security::Bytes& wrapped) override { return nf::secret::open(kKeyName, wrapped); }
    std::string name() const override { return "Android Keystore"; }
};

}  // namespace

std::unique_ptr<Device> makeDevice() { return std::make_unique<AndroidDevice>(); }
std::unique_ptr<security::KeyVault> makeKeyVault() { return std::make_unique<KeystoreVault>(); }
std::unique_ptr<watch::Camera> makeCamera() { return std::make_unique<AndroidCamera>(); }

}  // namespace vigil::platform

#endif
