/*
 * slint_nativeforge.h: runs Slint C++ user interfaces full screen on Android through SDL3
 * (NativeForge's SDL host). Part of NativeForge's "slint" package. SPDX-License-Identifier: Zlib
 *
 * Slint draws with its software renderer into a pixel buffer; this header puts that buffer on
 * an SDL window and turns SDL's touch, keyboard, resize and lifecycle events into Slint events.
 * Only the parts of the screen that changed are drawn again.
 *
 * Typical program (NativeForge compiles src/app.slint to app.h before the C++ files):
 *
 *     #include "app.h"                 // generated from app.slint
 *     #include <slint_nativeforge.h>   // also renames main() to SDL_main, which the host calls
 *
 *     int main(int argc, char *argv[]) {
 *         slint_nativeforge::init();   // before the first component is created
 *         auto ui = App::create();
 *         ui->run();                   // returns when the app is closed
 *         return 0;
 *     }
 *
 * One Slint logical pixel is one Android density-independent pixel (dp). Include this header in
 * one source file only: it holds the whole implementation.
 *
 * On a desktop, leave the header out and Slint's own backends open the window.
 */
#ifndef SLINT_NATIVEFORGE_H
#define SLINT_NATIVEFORGE_H

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <slint-platform.h>
#include <slint.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace slint_nativeforge {

/** Space taken by the status bar, camera cutout and navigation bar, in logical pixels (dp). */
struct Insets {
    float top = 0, left = 0, bottom = 0, right = 0;
};

namespace detail {

class Window;

struct State {
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    Window *adapter = nullptr;
    Uint32 wake_event = 0;
    bool quit = false;
    std::mutex tasks_mutex;
    std::deque<slint::platform::Platform::Task> tasks;
    std::function<void(Insets)> on_insets_changed;
};

inline State &state()
{
    static State s;
    return s;
}

inline void wake()
{
    SDL_Event event {};
    event.type = state().wake_event;
    SDL_PushEvent(&event);
}

/** The SDL window as a Slint window: a pixel buffer drawn by the software renderer. */
class Window : public slint::platform::WindowAdapter
{
public:
    Window() : renderer_(slint::platform::SoftwareRenderer::RepaintBufferType::ReusedBuffer) { }

    ~Window() override
    {
        if (texture_)
            SDL_DestroyTexture(texture_);
        if (state().adapter == this)
            state().adapter = nullptr;
    }

    slint::platform::AbstractRenderer &renderer() override { return renderer_; }

    slint::PhysicalSize size() override
    {
        return slint::PhysicalSize({ uint32_t(width_), uint32_t(height_) });
    }

    void request_redraw() override { needs_redraw_ = true; }

    void set_visible(bool visible) override
    {
        if (!visible)
            return;
        SDL_ShowWindow(state().window);
        sync_size();
        window().dispatch_scale_factor_change_event(scale_);
        window().dispatch_resize_event(logical_size());
        needs_redraw_ = true;
    }

    /** Reads the window's pixel size and density; recreates the buffer and texture on a change. */
    void sync_size()
    {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(state().window, &w, &h);
        int points_w = 0, points_h = 0;
        SDL_GetWindowSize(state().window, &points_w, &points_h);
        pixels_per_point_ = points_w > 0 ? float(w) / float(points_w) : 1.0f;
        // SLINT_SCALE_FACTOR overrides the screen density, as in Slint's own backends.
        const char *forced = SDL_getenv("SLINT_SCALE_FACTOR");
        float scale = forced ? float(SDL_atof(forced)) : SDL_GetWindowDisplayScale(state().window);
        scale_ = scale > 0 ? scale : 1.0f;
        if (w == width_ && h == height_ && texture_)
            return;
        width_ = std::max(w, 1);
        height_ = std::max(h, 1);
        buffer_.assign(size_t(width_) * size_t(height_), slint::Rgb8Pixel { 0, 0, 0 });
        recreate_texture();
    }

    void recreate_texture()
    {
        if (texture_)
            SDL_DestroyTexture(texture_);
        texture_ = SDL_CreateTexture(state().renderer, SDL_PIXELFORMAT_RGB24,
                                     SDL_TEXTUREACCESS_STREAMING, width_, height_);
        full_upload_ = true;
        needs_redraw_ = true;
    }

    slint::LogicalSize logical_size() const
    {
        return slint::LogicalSize({ float(width_) / scale_, float(height_) / scale_ });
    }

    /** SDL event coordinates (window points) to Slint logical pixels. */
    slint::LogicalPosition to_logical(float x, float y) const
    {
        float f = pixels_per_point_ / scale_;
        return slint::LogicalPosition({ x * f, y * f });
    }

    Insets insets() const
    {
        SDL_Rect safe {};
        int points_w = 0, points_h = 0;
        SDL_GetWindowSize(state().window, &points_w, &points_h);
        if (!SDL_GetWindowSafeArea(state().window, &safe) || safe.w <= 0 || safe.h <= 0)
            return {};
        float f = pixels_per_point_ / scale_;
        return Insets { safe.y * f, safe.x * f, (points_h - safe.y - safe.h) * f,
                        (points_w - safe.x - safe.w) * f };
    }

    void handle_scale_or_size_change()
    {
        float old_scale = scale_;
        sync_size();
        if (scale_ != old_scale)
            window().dispatch_scale_factor_change_event(scale_);
        window().dispatch_resize_event(logical_size());
        needs_redraw_ = true;
    }

    /** Renders what changed since the last frame and shows it. */
    void render_if_needed()
    {
        if (!needs_redraw_ && !window().has_active_animations())
            return;
        needs_redraw_ = false;
        auto region = renderer_.render(std::span<slint::Rgb8Pixel>(buffer_), size_t(width_));
        if (!texture_)
            return;
        SDL_Rect dirty { 0, 0, width_, height_ };
        if (!full_upload_) {
            auto origin = region.bounding_box_origin();
            auto size = region.bounding_box_size();
            dirty = SDL_Rect { int(origin.x), int(origin.y), int(size.width), int(size.height) };
            SDL_Rect all { 0, 0, width_, height_ };
            if (!SDL_GetRectIntersection(&dirty, &all, &dirty))
                dirty = SDL_Rect { 0, 0, 0, 0 };
        }
        full_upload_ = false;
        if (dirty.w > 0 && dirty.h > 0) {
            const auto *first = buffer_.data() + size_t(dirty.y) * size_t(width_) + size_t(dirty.x);
            SDL_UpdateTexture(texture_, &dirty, first, width_ * int(sizeof(slint::Rgb8Pixel)));
        }
        SDL_RenderTexture(state().renderer, texture_, nullptr, nullptr);
        SDL_RenderPresent(state().renderer);
    }

    /** After the app returns from the background: the GPU texture may be gone. */
    void reset_gpu()
    {
        recreate_texture();
    }

    bool redraw_pending() const { return needs_redraw_ || window().has_active_animations(); }

private:
    slint::platform::SoftwareRenderer renderer_;
    std::vector<slint::Rgb8Pixel> buffer_;
    SDL_Texture *texture_ = nullptr;
    int width_ = 0, height_ = 0;
    float scale_ = 1.0f;
    float pixels_per_point_ = 1.0f;
    bool needs_redraw_ = true;
    bool full_upload_ = true;
};

inline std::optional<std::u8string_view> special_key(SDL_Keycode key)
{
    namespace k = slint::platform::key_codes;
    switch (key) {
    case SDLK_BACKSPACE: return k::Backspace;
    case SDLK_TAB: return k::Tab;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return k::Return;
    case SDLK_ESCAPE: return k::Escape;
    case SDLK_DELETE: return k::Delete;
    case SDLK_UP: return k::UpArrow;
    case SDLK_DOWN: return k::DownArrow;
    case SDLK_LEFT: return k::LeftArrow;
    case SDLK_RIGHT: return k::RightArrow;
    case SDLK_HOME: return k::Home;
    case SDLK_END: return k::End;
    case SDLK_PAGEUP: return k::PageUp;
    case SDLK_PAGEDOWN: return k::PageDown;
    case SDLK_LSHIFT: return k::Shift;
    case SDLK_RSHIFT: return k::ShiftR;
    case SDLK_LCTRL: return k::Control;
    case SDLK_RCTRL: return k::ControlR;
    case SDLK_LALT: return k::Alt;
    case SDLK_RALT: return k::AltGr;
    default: return std::nullopt;
    }
}

inline void handle_event(const SDL_Event &e)
{
    State &s = state();
    Window *w = s.adapter;
    switch (e.type) {
    case SDL_EVENT_QUIT:
        s.quit = true;
        return;
    default: break;
    }
    if (!w)
        return;
    slint::Window &win = w->window();
    switch (e.type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        win.dispatch_close_requested_event();
        s.quit = true;
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        w->handle_scale_or_size_change();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        if (s.on_insets_changed)
            s.on_insets_changed(w->insets());
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
        w->request_redraw();
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: win.dispatch_window_active_changed_event(true); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: win.dispatch_window_active_changed_event(false); break;
    case SDL_EVENT_RENDER_TARGETS_RESET:
    case SDL_EVENT_RENDER_DEVICE_RESET:
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        w->reset_gpu();
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        auto button = e.button.button == SDL_BUTTON_RIGHT ? slint::PointerEventButton::Right
                : e.button.button == SDL_BUTTON_MIDDLE    ? slint::PointerEventButton::Middle
                                                          : slint::PointerEventButton::Left;
        auto pos = w->to_logical(e.button.x, e.button.y);
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            win.dispatch_pointer_move_event(pos);
            win.dispatch_pointer_press_event(pos, button);
        } else {
            win.dispatch_pointer_release_event(pos, button);
            // A lifted finger is no longer over anything: hover effects end.
            if (e.button.which == SDL_TOUCH_MOUSEID)
                win.dispatch_pointer_exit_event();
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        win.dispatch_pointer_move_event(w->to_logical(e.motion.x, e.motion.y));
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        float x = 0, y = 0;
        SDL_GetMouseState(&x, &y);
        win.dispatch_pointer_scroll_event(w->to_logical(x, y), e.wheel.x * 40.0f, e.wheel.y * 40.0f);
        break;
    }
    case SDL_EVENT_TEXT_INPUT: {
        slint::SharedString text(e.text.text);
        win.dispatch_key_press_event(text);
        win.dispatch_key_release_event(text);
        break;
    }
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (auto key = special_key(e.key.key)) {
            slint::SharedString text(*key);
            if (e.type == SDL_EVENT_KEY_UP)
                win.dispatch_key_release_event(text);
            else if (e.key.repeat)
                win.dispatch_key_press_repeat_event(text);
            else
                win.dispatch_key_press_event(text);
        }
        break;
    default: break;
    }
}

class Platform : public slint::platform::Platform
{
public:
    std::unique_ptr<slint::platform::WindowAdapter> create_window_adapter() override
    {
        State &s = state();
        if (s.adapter) {
            SDL_Log("slint_nativeforge: only one Slint window at a time is supported");
            return nullptr;
        }
        if (!s.window) {
            SDL_WindowFlags flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY
                    | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN;
            s.window = SDL_CreateWindow("Slint", 0, 0, flags);
            if (!s.window) {
                SDL_Log("slint_nativeforge: SDL_CreateWindow failed: %s", SDL_GetError());
                return nullptr;
            }
            s.renderer = SDL_CreateRenderer(s.window, nullptr);
            if (!s.renderer) {
                SDL_Log("slint_nativeforge: SDL_CreateRenderer failed: %s", SDL_GetError());
                return nullptr;
            }
            SDL_SetRenderVSync(s.renderer, 1);
        }
        auto adapter = std::make_unique<Window>();
        adapter->sync_size();
        s.adapter = adapter.get();
        return adapter;
    }

    void run_event_loop() override
    {
        State &s = state();
        s.quit = false;
        while (!s.quit) {
            run_tasks();
            slint::platform::update_timers_and_animations();
            if (s.adapter)
                s.adapter->render_if_needed();
            if (s.quit)
                break;

            // Sleep until an event arrives, a Slint timer is due, or straight on while an
            // animation runs (SDL_RenderPresent waits for the display's refresh).
            Sint32 timeout = -1;
            if (auto next = slint::platform::duration_until_next_timer_update())
                timeout = Sint32(std::min<int64_t>(next->count(), 1000 * 60 * 60));
            if (s.adapter && s.adapter->redraw_pending())
                timeout = 0;
            SDL_Event event;
            if (SDL_WaitEventTimeout(&event, timeout)) {
                handle_event(event);
                while (SDL_PollEvent(&event))
                    handle_event(event);
            }
        }
    }

    void quit_event_loop() override
    {
        state().quit = true;
        wake();
    }

    void run_in_event_loop(Task task) override
    {
        {
            std::lock_guard lock(state().tasks_mutex);
            state().tasks.push_back(std::move(task));
        }
        wake();
    }

    void set_clipboard_text(const slint::SharedString &text, Clipboard clipboard) override
    {
        if (clipboard == Clipboard::DefaultClipboard)
            SDL_SetClipboardText(text.data());
    }

    std::optional<slint::SharedString> clipboard_text(Clipboard clipboard) override
    {
        if (clipboard != Clipboard::DefaultClipboard || !SDL_HasClipboardText())
            return std::nullopt;
        char *text = SDL_GetClipboardText();
        slint::SharedString result(text ? text : "");
        SDL_free(text);
        return result;
    }

private:
    static void run_tasks()
    {
        std::deque<Task> pending;
        {
            std::lock_guard lock(state().tasks_mutex);
            pending.swap(state().tasks);
        }
        for (auto &task : pending)
            std::move(task).run();
    }
};

} // namespace detail

/**
 * Sets up SDL and registers the platform with Slint. Call it once, before creating the first
 * Slint component. Returns false (and logs why) when SDL's video cannot start.
 */
inline bool init()
{
    static bool done = false;
    if (done)
        return true;
    // Taps arrive as mouse clicks (SDL's default), which is what Slint's widgets expect.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        SDL_Log("slint_nativeforge: SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    detail::state().wake_event = SDL_RegisterEvents(1);
    slint::platform::set_platform(std::make_unique<detail::Platform>());
    done = true;
    return true;
}

/** Shows (true) or hides (false) the on-screen keyboard, for example when a TextInput is focused. */
inline void show_keyboard(bool show)
{
    SDL_Window *window = detail::state().window;
    if (!window)
        return;
    if (show)
        SDL_StartTextInput(window);
    else
        SDL_StopTextInput(window);
}

/** Space the system bars and the camera cutout cover, in logical pixels (dp). */
inline Insets insets()
{
    auto *adapter = detail::state().adapter;
    return adapter ? adapter->insets() : Insets {};
}

/** Calls [callback] with the new insets whenever they change (rotation, bars shown or hidden). */
inline void on_insets_changed(std::function<void(Insets)> callback)
{
    detail::state().on_insets_changed = std::move(callback);
}

/** The SDL window Slint draws into (null before the first component is created). */
inline SDL_Window *sdl_window()
{
    return detail::state().window;
}

} // namespace slint_nativeforge

#endif // SLINT_NATIVEFORGE_H
