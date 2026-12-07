#include <allegro5/allegro.h> /* on Android it also renames main() to SDL_main for the SDL2 host */
#include <allegro5/allegro_color.h>
#include <allegro5/allegro_font.h>
#include <allegro5/allegro_primitives.h>
#include <allegro5/allegro_ttf.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Bouncing balls with Allegro 5: a timer drives the game loop, events bring taps, clicks and
   keys, the primitives add-on draws, and the font add-ons write text. Tap to add a ball.
   Documentation: https://liballeg.org/a5docs/trunk/ */

#define MAX_BALLS 200

typedef struct {
    float x, y, vx, vy, radius;
    ALLEGRO_COLOR color;
} Ball;

static Ball balls[MAX_BALLS];
static int ball_count = 0;

static float random_between(float low, float high)
{
    return low + (high - low) * (float)rand() / (float)RAND_MAX;
}

static void add_ball(float x, float y, float unit)
{
    if (ball_count == MAX_BALLS) { /* full: the oldest ball makes room */
        memmove(balls, balls + 1, (MAX_BALLS - 1) * sizeof balls[0]);
        ball_count--;
    }
    Ball *b = &balls[ball_count++];
    b->x = x;
    b->y = y;
    b->radius = random_between(10, 24) * unit;
    b->vx = random_between(-160, 160) * unit;
    b->vy = random_between(-260, -60) * unit;
    b->color = al_color_hsv(random_between(0, 360), 0.6f, 0.95f); /* color add-on */
}

/* A font about size pixels tall: Android's Roboto, a desktop font, or Allegro's 8x8 built-in one. */
static ALLEGRO_FONT *load_font(int size, float *scale)
{
    const char *paths[] = {
        "/system/fonts/Roboto-Regular.ttf", "/system/fonts/DroidSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "C:/Windows/Fonts/arial.ttf",
    };
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) {
        ALLEGRO_FONT *font = al_load_ttf_font(paths[i], -size, 0); /* negative: pixel height */
        if (font) {
            *scale = 1;
            return font;
        }
    }
    *scale = size / 8.0f; /* the built-in font is drawn bigger with a transform */
    return al_create_builtin_font();
}

static void draw_text(ALLEGRO_FONT *font, float scale, ALLEGRO_COLOR color, float x, float y, const char *text)
{
    ALLEGRO_TRANSFORM transform;
    al_identity_transform(&transform);
    al_scale_transform(&transform, scale, scale);
    al_translate_transform(&transform, x, y);
    al_use_transform(&transform);
    al_draw_text(font, color, 0, 0, 0, text);
    al_identity_transform(&transform);
    al_use_transform(&transform);
}

int main(int argc, char **argv) /* Allegro wants this form of main() on every platform */
{
    (void)argc;
    (void)argv;
    srand((unsigned)time(NULL));
    if (!al_init()) {
        fprintf(stderr, "al_init failed\n");
        return 1;
    }
    al_init_primitives_addon();
    al_init_font_addon();
    al_init_ttf_addon();

#ifdef __ANDROID__
    al_set_new_display_flags(ALLEGRO_FULLSCREEN_WINDOW); /* the whole screen */
    ALLEGRO_DISPLAY *display = al_create_display(0, 0);
#else
    al_set_new_display_flags(ALLEGRO_WINDOWED | ALLEGRO_RESIZABLE);
    ALLEGRO_DISPLAY *display = al_create_display(540, 960);
#endif
    if (!display) {
        fprintf(stderr, "al_create_display failed\n");
        return 1;
    }
    al_set_window_title(display, "@PROJECT_NAME@");

    float width = al_get_display_width(display), height = al_get_display_height(display);
    /* Sizes are in units of 1/360 of the screen's short side, so the game looks the same on
       small and large phones, upright or sideways. */
    float unit = fminf(width, height) / 360.0f;
    float title_scale, text_scale;
    ALLEGRO_FONT *title_font = load_font((int)(24 * unit), &title_scale);
    ALLEGRO_FONT *text_font = load_font((int)(15 * unit), &text_scale);

    ALLEGRO_TIMER *timer = al_create_timer(1.0 / 60);
    ALLEGRO_EVENT_QUEUE *queue = al_create_event_queue();
    al_register_event_source(queue, al_get_display_event_source(display));
    al_register_event_source(queue, al_get_timer_event_source(timer));
    /* Input devices a computer or phone may not have (a desktop has no touch screen). */
    if (al_install_keyboard()) al_register_event_source(queue, al_get_keyboard_event_source());
    if (al_install_mouse()) al_register_event_source(queue, al_get_mouse_event_source());
    if (al_install_touch_input()) al_register_event_source(queue, al_get_touch_input_event_source());

    for (int i = 0; i < 5; i++) add_ball(random_between(0.2f, 0.8f) * width, height / 2, unit);

    bool running = true, redraw = true;
    double last = al_get_time();
    al_start_timer(timer);
    while (running) {
        ALLEGRO_EVENT event;
        al_wait_for_event(queue, &event);
        switch (event.type) {
        case ALLEGRO_EVENT_TIMER:
            redraw = true;
            break;
        case ALLEGRO_EVENT_TOUCH_BEGIN: /* a finger touches the screen */
            add_ball(event.touch.x, event.touch.y, unit);
            break;
        case ALLEGRO_EVENT_MOUSE_BUTTON_DOWN: /* a mouse click (taps come as touch events) */
            add_ball(event.mouse.x, event.mouse.y, unit);
            break;
        case ALLEGRO_EVENT_KEY_DOWN:
            if (event.keyboard.keycode == ALLEGRO_KEY_ESCAPE) running = false;
            if (event.keyboard.keycode == ALLEGRO_KEY_SPACE) ball_count = 0;
            break;
        case ALLEGRO_EVENT_DISPLAY_RESIZE: /* the phone was turned */
            al_acknowledge_resize(display);
            width = al_get_display_width(display);
            height = al_get_display_height(display);
            break;
        case ALLEGRO_EVENT_DISPLAY_CLOSE: /* the Back button or the window's close box */
            running = false;
            break;
        }
        if (!redraw || !al_is_event_queue_empty(queue)) continue;
        redraw = false;

        /* Move by the time that really passed (at most 1/20 s, e.g. after a pause). */
        const double now = al_get_time();
        const float dt = (float)fmin(now - last, 0.05);
        last = now;
        const float gravity = 600 * unit;
        for (int i = 0; i < ball_count; i++) {
            Ball *b = &balls[i];
            b->vy += gravity * dt;
            b->x += b->vx * dt;
            b->y += b->vy * dt;
            if (b->x < b->radius) { b->x = b->radius; b->vx = fabsf(b->vx); }
            if (b->x > width - b->radius) { b->x = width - b->radius; b->vx = -fabsf(b->vx); }
            if (b->y > height - b->radius) { b->y = height - b->radius; b->vy = -fabsf(b->vy) * 0.9f; }
        }

        al_clear_to_color(al_map_rgb(24, 26, 33));
        for (int i = 0; i < ball_count; i++) {
            al_draw_filled_circle(balls[i].x, balls[i].y, balls[i].radius, balls[i].color);
            al_draw_circle(balls[i].x, balls[i].y, balls[i].radius, al_map_rgba(0, 0, 0, 90), 2 * unit);
        }
        const float margin = 16 * unit;
        char line[64];
        snprintf(line, sizeof line, "Balls: %d", ball_count);
        draw_text(title_font, title_scale, al_map_rgb(255, 255, 255), margin, margin, "Hello from @PROJECT_NAME@!");
        draw_text(text_font, text_scale, al_map_rgb(150, 156, 170), margin, margin + 36 * unit, "Tap to add a ball");
        draw_text(text_font, text_scale, al_color_name("gold"), margin, margin + 58 * unit, line);
        al_flip_display();
    }

    al_destroy_font(title_font);
    al_destroy_font(text_font);
    al_destroy_event_queue(queue);
    al_destroy_timer(timer);
    al_destroy_display(display);
    return 0;
}
