#include "platform/sdl_window.h"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace kortavo::platform {
namespace {

using ui::Key;
using ui::PointerAction;

constexpr Sint32 kKeyboardMs = 80;  // how often to look at the keyboard while text can be typed
constexpr float kUnitsAcross = 392, kWidestInDp = 480;

// On a computer the program is a window shaped like a phone. On Android it gets all there is anyway; asking for the full
// screen would hide the clock, the notifications and the navigation buttons (see Phone::showSystemBars).
constexpr int kWindowWidth = 440, kWindowHeight = 880;
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;

std::optional<Key> keyOf(const SDL_KeyboardEvent& event) {
    const bool control = (event.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0, shift = (event.mod & SDL_KMOD_SHIFT) != 0;
    switch (event.key) {
        case SDLK_AC_BACK:
        case SDLK_ESCAPE: return Key::Back;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return Key::Enter;
        case SDLK_BACKSPACE: return Key::Backspace;
        case SDLK_DELETE: return Key::Delete;
        case SDLK_LEFT: return Key::Left;
        case SDLK_RIGHT: return Key::Right;
        case SDLK_HOME: return Key::Home;
        case SDLK_END: return Key::End;
        case SDLK_SPACE: return Key::Space;
        case SDLK_Z: return control ? std::optional(shift ? Key::Redo : Key::Undo) : std::nullopt;
        case SDLK_Y: return control ? std::optional(Key::Redo) : std::nullopt;
        case SDLK_B: return control ? std::optional(Key::Split) : std::nullopt;
        default: return std::nullopt;
    }
}

}  // namespace

SdlLibrary::SdlLibrary() {
    // Back arrives as a key instead of closing the program: it leaves panels and projects first.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    // The music goes on being heard where it is, and other apps stop theirs.
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "movie");
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) throw std::runtime_error(SDL_GetError());
    SDL_InitSubSystem(SDL_INIT_AUDIO);  // without sound there is still a picture
}

SdlLibrary::~SdlLibrary() {
    TTF_Quit();
    SDL_Quit();
}

SdlWindow::SdlWindow(const std::string& title) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    window_.reset(SDL_CreateWindow(title.c_str(), kWindowWidth, kWindowHeight, kWindowFlags));
    if (window_) context_ = SDL_GL_CreateContext(window_.get());
    if (context_ == nullptr) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetSwapInterval(1);
}

SdlWindow::~SdlWindow() {
    canvas_.reset();
    SDL_GL_DestroyContext(context_);
}

void SdlWindow::wake() {
    SDL_Event event{};
    event.type = SDL_EVENT_USER;
    SDL_PushEvent(&event);
}

void SdlWindow::run(ui::App& app, SdlPhone& phone, Mailbox& mailbox) {
    while (open_ && app.isRunning()) {
        waitForEvents(app);
        step(app, phone, mailbox);
    }
    app.onPause();
}

void SdlWindow::waitForEvents(const ui::App& app) {
    auto wait = static_cast<Sint32>(app.nextFrame() * 1000);
    // The keyboard slides in and out without telling.
    if (keyboardHeight_ > 0 || SDL_TextInputActive(window_.get())) wait = std::min(wait, kKeyboardMs);
    if (fitted_ && wait > 0) SDL_WaitEventTimeout(nullptr, wait);
}

void SdlWindow::step(ui::App& app, SdlPhone& phone, Mailbox& mailbox) {
    if (!fitted_) fitToWindow(app);
    SDL_Event event;
    while (open_ && app.isRunning() && SDL_PollEvent(&event)) handle(event, app);
    mailbox.deliver();
    phone.update();
    followKeyboard(app, phone);
    app.update(SDL_GetTicks());
    updateKeyboard(app);
    canvas_->beginFrame(static_cast<int>(size_.x), static_cast<int>(size_.y));
    app.draw(*canvas_, SDL_GetTicks());
    canvas_->endFrame();
    SDL_GL_SwapWindow(window_.get());
}

void SdlWindow::handle(const SDL_Event& event, ui::App& app) {
    switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_TERMINATING: open_ = false; break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: fitToWindow(app); break;
        case SDL_EVENT_RENDER_DEVICE_RESET:
            canvas_.reset();  // its textures are gone
            app.onGraphicsLost();
            fitToWindow(app);
            break;
        case SDL_EVENT_WILL_ENTER_BACKGROUND: app.onPause(); break;
        case SDL_EVENT_KEY_DOWN:
            if (const auto key = keyOf(event.key)) app.onKey(*key);
            break;
        case SDL_EVENT_TEXT_INPUT: app.onText(event.text.text); break;
        default: handlePointer(event, app); break;
    }
}

void SdlWindow::handlePointer(const SDL_Event& event, ui::App& app) {
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) pinch_.onTouchDown();
    const uint64_t now = SDL_GetTicks();
    if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_MOTION || event.type == SDL_EVENT_FINGER_CANCELED) {
        const bool wasPinching = pinch_.isActive();
        if (const auto pinch = pinch_.handle(event.tfinger, size_)) app.onPinch(*pinch);
        if (pinch_.isActive() && !wasPinching) app.onPointer(PointerAction::Cancel, {}, now);
        if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) app.onPinchEnd();
        if (event.type == SDL_EVENT_FINGER_CANCELED) app.onPointer(PointerAction::Cancel, {}, now);
    }
    if (pinch_.isActive()) return;
    // SDL reports the first finger as a mouse too, so one kind of event covers both.
    const auto pixels = [this](float x, float y) { return ui::Point{x * density_.x, y * density_.y}; };
    switch (event.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event.button.button == SDL_BUTTON_LEFT) app.onPointer(PointerAction::Down, pixels(event.button.x, event.button.y), now);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == SDL_BUTTON_LEFT) app.onPointer(PointerAction::Up, pixels(event.button.x, event.button.y), now);
            break;
        case SDL_EVENT_MOUSE_MOTION: app.onPointer(PointerAction::Move, pixels(event.motion.x, event.motion.y), now); break;
        case SDL_EVENT_MOUSE_WHEEL: {  // zooms, on a computer
            const ui::Point at = pixels(event.wheel.mouse_x, event.wheel.mouse_y);
            app.onPinch({at, at, event.wheel.y > 0 ? 1.15f : 1 / 1.15f, 0});
            app.onPinchEnd();
            break;
        }
        default: break;
    }
}

void SdlWindow::fitToWindow(ui::App& app) {
    int pixelWidth = 0, pixelHeight = 0, windowWidth = 0, windowHeight = 0;
    SDL_GetWindowSizeInPixels(window_.get(), &pixelWidth, &pixelHeight);
    SDL_GetWindowSize(window_.get(), &windowWidth, &windowHeight);
    const auto width = static_cast<float>(pixelWidth), height = static_cast<float>(pixelHeight);
    size_ = {width, height};
    density_ = {windowWidth > 0 ? width / static_cast<float>(windowWidth) : 1, windowHeight > 0 ? height / static_cast<float>(windowHeight) : 1};

    // A unit is 1/392 of the short side. A tablet counts as at most 480 dp wide, so text keeps the size it has on a
    // phone and the extra room shows more of the timeline.
    const float dp = std::max(1.0f, SDL_GetWindowDisplayScale(window_.get()));
    const float unit = std::max(1.0f, std::min(std::min(width, height), kWidestInDp * dp) / kUnitsAcross);

    // The safe area leaves out the status bar, rounded corners and camera cutouts.
    ui::Rect safe{0, 0, width, height};
    if (SDL_Rect area; SDL_GetWindowSafeArea(window_.get(), &area)) {
        safe = {static_cast<float>(area.x) * density_.x, static_cast<float>(area.y) * density_.y, static_cast<float>(area.w) * density_.x, static_cast<float>(area.h) * density_.y};
    }
    // Upright, what Android leaves out at the sides is only where its gestures begin, and nothing lies there.
    if (height > width) {
        safe.x = 0;
        safe.w = width;
    }
    safe.h = std::max(height / 4, std::min(safe.h, height - static_cast<float>(keyboardHeight_) - safe.y));
    if (canvas_ == nullptr || unit != unit_) {
        canvas_.reset();  // first, so there are never two sets of fonts in memory
        canvas_ = std::make_unique<GlCanvas>(unit);
        unit_ = unit;
    }
    app.resize({{0, 0, width, height}, safe, unit});
    fitted_ = true;
}

void SdlWindow::followKeyboard(ui::App& app, const SdlPhone& phone) {
    const bool open = SDL_TextInputActive(window_.get());
    const uint64_t now = SDL_GetTicks();
    if ((!open && keyboardHeight_ == 0) || now - keyboardLookedAt_ < kKeyboardMs) return;
    keyboardLookedAt_ = now;
    const int covered = phone.keyboardHeight();
    if (covered == keyboardHeight_) return;
    keyboardHeight_ = covered;
    fitToWindow(app);
}

void SdlWindow::updateKeyboard(const ui::App& app) {
    const bool wanted = app.wantsKeyboard();
    if (wanted == SDL_TextInputActive(window_.get())) return;
    if (wanted) SDL_StartTextInput(window_.get());
    else SDL_StopTextInput(window_.get());
}

}  // namespace kortavo::platform
