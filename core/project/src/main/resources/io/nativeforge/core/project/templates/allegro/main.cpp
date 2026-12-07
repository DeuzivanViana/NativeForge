#include <allegro5/allegro.h> // on Android it also renames main() to SDL_main for the SDL2 host
#include <allegro5/allegro_color.h>
#include <allegro5/allegro_font.h>
#include <allegro5/allegro_primitives.h>
#include <allegro5/allegro_ttf.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

// Bouncing balls with Allegro 5: a timer drives the game loop, events bring taps, clicks and
// keys, the primitives add-on draws, and the font add-ons write text. Tap to add a ball.
// Allegro is a C library; unique_ptr with the matching al_destroy_* function frees each object.
// Documentation: https://liballeg.org/a5docs/trunk/

namespace {

template <typename T, void (*Destroy)(T*)>
struct Deleter {
    void operator()(T* p) const { if (p) Destroy(p); }
};
using Display = std::unique_ptr<ALLEGRO_DISPLAY, Deleter<ALLEGRO_DISPLAY, al_destroy_display>>;
using Timer = std::unique_ptr<ALLEGRO_TIMER, Deleter<ALLEGRO_TIMER, al_destroy_timer>>;
using EventQueue = std::unique_ptr<ALLEGRO_EVENT_QUEUE, Deleter<ALLEGRO_EVENT_QUEUE, al_destroy_event_queue>>;
using FontPtr = std::unique_ptr<ALLEGRO_FONT, Deleter<ALLEGRO_FONT, al_destroy_font>>;

// A font about size pixels tall: Android's Roboto, a desktop font, or Allegro's 8x8 built-in
// one, which is drawn bigger with a transform.
class Text {
public:
    explicit Text(int size) {
        for (const char* path : {"/system/fonts/Roboto-Regular.ttf", "/system/fonts/DroidSans.ttf",
                                 "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "C:/Windows/Fonts/arial.ttf"}) {
            font_.reset(al_load_ttf_font(path, -size, 0)); // negative: pixel height
            if (font_) return;
        }
        font_.reset(al_create_builtin_font());
        scale_ = size / 8.0f;
    }

    void draw(ALLEGRO_COLOR color, float x, float y, const std::string& text) const {
        ALLEGRO_TRANSFORM transform;
        al_identity_transform(&transform);
        al_scale_transform(&transform, scale_, scale_);
        al_translate_transform(&transform, x, y);
        al_use_transform(&transform);
        al_draw_text(font_.get(), color, 0, 0, 0, text.c_str());
        al_identity_transform(&transform);
        al_use_transform(&transform);
    }

private:
    FontPtr font_;
    float scale_ = 1;
};

struct Ball {
    float x, y, vx, vy, radius;
    ALLEGRO_COLOR color;
};

class Game {
public:
    explicit Game(float unit) : unit_(unit) {}

    void add(float x, float y) {
        if (balls_.size() == kMaxBalls) balls_.erase(balls_.begin()); // the oldest makes room
        balls_.push_back({x, y, random(-160, 160) * unit_, random(-260, -60) * unit_, random(10, 24) * unit_,
                          al_color_hsv(random(0, 360), 0.6f, 0.95f)}); // color add-on
    }

    void clear() { balls_.clear(); }
    size_t count() const { return balls_.size(); }

    void update(float dt, float width, float height) {
        const float gravity = 600 * unit_;
        for (Ball& b : balls_) {
            b.vy += gravity * dt;
            b.x += b.vx * dt;
            b.y += b.vy * dt;
            if (b.x < b.radius) { b.x = b.radius; b.vx = std::abs(b.vx); }
            if (b.x > width - b.radius) { b.x = width - b.radius; b.vx = -std::abs(b.vx); }
            if (b.y > height - b.radius) { b.y = height - b.radius; b.vy = -std::abs(b.vy) * 0.9f; }
        }
    }

    void draw() const {
        for (const Ball& b : balls_) {
            al_draw_filled_circle(b.x, b.y, b.radius, b.color);
            al_draw_circle(b.x, b.y, b.radius, al_map_rgba(0, 0, 0, 90), 2 * unit_);
        }
    }

private:
    static constexpr size_t kMaxBalls = 200;

    float random(float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng_); }

    float unit_;
    std::vector<Ball> balls_;
    std::mt19937 rng_{std::random_device{}()};
};

} // namespace

int main(int argc, char** argv) { // Allegro wants this form of main() on every platform
    (void)argc;
    (void)argv;
    if (!al_init()) {
        std::fprintf(stderr, "al_init failed\n");
        return 1;
    }
    al_init_primitives_addon();
    al_init_font_addon();
    al_init_ttf_addon();

#ifdef __ANDROID__
    al_set_new_display_flags(ALLEGRO_FULLSCREEN_WINDOW); // the whole screen
    Display display(al_create_display(0, 0));
#else
    al_set_new_display_flags(ALLEGRO_WINDOWED | ALLEGRO_RESIZABLE);
    Display display(al_create_display(540, 960));
#endif
    if (!display) {
        std::fprintf(stderr, "al_create_display failed\n");
        return 1;
    }
    al_set_window_title(display.get(), "@PROJECT_NAME@");

    float width = al_get_display_width(display.get()), height = al_get_display_height(display.get());
    // Sizes are in units of 1/360 of the screen's short side, so the game looks the same on
    // small and large phones, upright or sideways.
    const float unit = std::min(width, height) / 360.0f;
    const Text title(static_cast<int>(24 * unit)), text(static_cast<int>(15 * unit));

    Timer timer(al_create_timer(1.0 / 60));
    EventQueue queue(al_create_event_queue());
    al_register_event_source(queue.get(), al_get_display_event_source(display.get()));
    al_register_event_source(queue.get(), al_get_timer_event_source(timer.get()));
    // Input devices a computer or phone may not have (a desktop has no touch screen).
    if (al_install_keyboard()) al_register_event_source(queue.get(), al_get_keyboard_event_source());
    if (al_install_mouse()) al_register_event_source(queue.get(), al_get_mouse_event_source());
    if (al_install_touch_input()) al_register_event_source(queue.get(), al_get_touch_input_event_source());

    Game game(unit);
    for (int i = 0; i < 5; i++) game.add(width * (0.2f + 0.15f * i), height / 2);

    bool running = true, redraw = true;
    double last = al_get_time();
    al_start_timer(timer.get());
    while (running) {
        ALLEGRO_EVENT event;
        al_wait_for_event(queue.get(), &event);
        switch (event.type) {
        case ALLEGRO_EVENT_TIMER:
            redraw = true;
            break;
        case ALLEGRO_EVENT_TOUCH_BEGIN: // a finger touches the screen
            game.add(event.touch.x, event.touch.y);
            break;
        case ALLEGRO_EVENT_MOUSE_BUTTON_DOWN: // a mouse click (taps come as touch events)
            game.add(event.mouse.x, event.mouse.y);
            break;
        case ALLEGRO_EVENT_KEY_DOWN:
            if (event.keyboard.keycode == ALLEGRO_KEY_ESCAPE) running = false;
            if (event.keyboard.keycode == ALLEGRO_KEY_SPACE) game.clear();
            break;
        case ALLEGRO_EVENT_DISPLAY_RESIZE: // the phone was turned
            al_acknowledge_resize(display.get());
            width = al_get_display_width(display.get());
            height = al_get_display_height(display.get());
            break;
        case ALLEGRO_EVENT_DISPLAY_CLOSE: // the Back button or the window's close box
            running = false;
            break;
        }
        if (!redraw || !al_is_event_queue_empty(queue.get())) continue;
        redraw = false;

        // Move by the time that really passed (at most 1/20 s, e.g. after a pause).
        const double now = al_get_time();
        game.update(static_cast<float>(std::min(now - last, 0.05)), width, height);
        last = now;

        al_clear_to_color(al_map_rgb(24, 26, 33));
        game.draw();
        const float margin = 16 * unit;
        title.draw(al_map_rgb(255, 255, 255), margin, margin, "Hello from @PROJECT_NAME@!");
        text.draw(al_map_rgb(150, 156, 170), margin, margin + 36 * unit, "Tap to add a ball");
        text.draw(al_color_name("gold"), margin, margin + 58 * unit, "Balls: " + std::to_string(game.count()));
        al_flip_display();
    }
    return 0; // the unique_ptrs destroy the fonts, queue, timer and display in reverse order
}
