#include "platform/clipboard.h"

#include <SDL3/SDL.h>

#include <memory>

namespace inode::platform {

std::string readClipboard() {
    const std::unique_ptr<char, decltype(&SDL_free)> text(SDL_GetClipboardText(), SDL_free);
    return text ? text.get() : "";
}

void writeClipboard(const std::string& text) {
    if (!SDL_SetClipboardText(text.c_str())) SDL_Log("Clipboard: %s", SDL_GetError());
}

}  // namespace inode::platform
