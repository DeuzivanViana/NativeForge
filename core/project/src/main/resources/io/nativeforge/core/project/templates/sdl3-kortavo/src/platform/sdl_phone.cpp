#include "platform/sdl_phone.h"

#include <array>

#include "base/files.h"
#include "base/text.h"
#include "platform/image_files.h"

namespace kortavo::platform {
namespace {

using studio::PickedFile;
using studio::PickKind;

constexpr SDL_DialogFileFilter kVisuals{"Videos and photos", "mp4;mov;mkv;webm;3gp;m4v;avi;jpg;jpeg;png;webp;gif;bmp"};
constexpr SDL_DialogFileFilter kSounds{"Music and videos", "mp3;m4a;aac;wav;ogg;opus;flac;mp4;mov;mkv;webm"};
constexpr size_t kBlock = 1 << 20;

int hexOf(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// A name for people from a path or an address such as "content://…/document/primary%3ADCIM%2Fbeach.mp4".
std::string readableName(const std::string& source) {
    std::string plain;
    for (size_t i = 0; i < source.size(); i++) {
        const int high = source[i] == '%' && i + 2 < source.size() ? hexOf(source[i + 1]) : -1, low = high < 0 ? -1 : hexOf(source[i + 2]);
        if (low >= 0) {
            plain += static_cast<char>(high * 16 + low);
            i += 2;
        } else {
            plain += source[i];
        }
    }
    std::string name = validUtf8(plain.substr(plain.find_last_of("/:") + 1));
    // Many apps give only a number.
    if (name.empty() || name.find_first_not_of("0123456789") == std::string::npos) name = "Clip " + name;
    return name;
}

}  // namespace

void SdlPhone::pick(PickKind kind, bool many, std::function<void(std::vector<PickedFile>)> picked) {
    struct Question {
        Mailbox& mailbox;
        std::function<void(std::vector<PickedFile>)> picked;
    };
    auto* const question = new Question{mailbox_, std::move(picked)};
    const auto answered = [](void* data, const char* const* chosen, int) {
        const std::shared_ptr<Question> asked(static_cast<Question*>(data));
        std::vector<PickedFile> files;
        for (; chosen != nullptr && *chosen != nullptr; chosen++) files.push_back({*chosen, readableName(*chosen)});
        if (!files.empty()) asked->mailbox.post([asked, files = std::move(files)] { asked->picked(files); });
    };
    // Phones know no type for .srt or for models, so there everything is offered.
    const SDL_DialogFileFilter* const filter = kind == PickKind::Visuals ? &kVisuals : kind == PickKind::Sounds ? &kSounds : nullptr;
    SDL_ShowOpenFileDialog(answered, question, window_, filter, filter == nullptr ? 0 : 1, nullptr, many);
}

Status SdlPhone::copy(const std::string& source, const std::string& path, Progress& progress) {
    const StreamHandle from(SDL_IOFromFile(source.c_str(), "rb"));
    if (!from) return Status::failure("The file cannot be opened");
    StreamHandle to(SDL_IOFromFile(path.c_str(), "wb"));
    if (!to) return Status::failure("The copy cannot be written");
    const Sint64 size = SDL_GetIOSize(from.get());
    std::vector<uint8_t> block(kBlock);
    Sint64 done = 0;
    while (const size_t got = SDL_ReadIO(from.get(), block.data(), block.size())) {
        if (progress.cancelled()) return Status::cancelled();
        if (SDL_WriteIO(to.get(), block.data(), got) != got) return Status::failure("The storage is full");
        done += static_cast<Sint64>(got);
        if (size > 0) progress.report(static_cast<double>(done) / static_cast<double>(size));
    }
    if (SDL_GetIOStatus(from.get()) == SDL_IO_STATUS_ERROR) return Status::failure("The file cannot be read to its end");
    return SDL_CloseIO(to.release()) ? Status::success() : Status::failure("The storage is full");
}

Status SdlPhone::savePicture(const Pixels& pixels, const std::string& path) { return savePng(pixels, path); }

void SdlPhone::keepAwake(bool awake) {
    if (awake) SDL_DisableScreenSaver();
    else SDL_EnableScreenSaver();
}

bool SdlPhone::prefersDark() const { return SDL_GetSystemTheme() != SDL_SYSTEM_THEME_LIGHT; }

std::string SdlPhone::clipboard() const {
    const std::unique_ptr<char, decltype(&SDL_free)> text(SDL_GetClipboardText(), SDL_free);
    return text ? validUtf8(text.get()) : "";
}

void SdlPhone::setClipboard(const std::string& text) { SDL_SetClipboardText(text.c_str()); }

std::string SdlPhone::language() const {
    int count = 0;
    const std::unique_ptr<SDL_Locale*, decltype(&SDL_free)> all(SDL_GetPreferredLocales(&count), SDL_free);
    return all && count > 0 ? all.get()[0]->language : "";
}

Status SdlPhone::openPage(const std::string& address) { return SDL_OpenURL(address.c_str()) ? Status::success() : Status::failure("No browser opened"); }

}  // namespace kortavo::platform
