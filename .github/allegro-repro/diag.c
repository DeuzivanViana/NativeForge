/* Temporary: logs each Allegro start-up step to logcat (tag NFDIAG). */
#include <allegro5/allegro.h>
#include <allegro5/allegro_font.h>
#include <allegro5/allegro_primitives.h>
#include <allegro5/allegro_ttf.h>
#include <android/log.h>
#include <SDL.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "NFDIAG", __VA_ARGS__)
#define STEP(name, expr) do { LOG("step %s ...", name); bool ok_ = (expr); LOG("step %s -> %d (SDL: %s, errno %d)", name, ok_, SDL_GetError(), al_get_errno()); } while (0)

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    LOG("main start, version %x", al_get_allegro_version());
    STEP("al_init", al_init());
    STEP("keyboard", al_install_keyboard());
    STEP("mouse", al_install_mouse());
    STEP("touch", al_install_touch_input());
    STEP("primitives", al_init_primitives_addon());
    STEP("font", al_init_font_addon());
    STEP("ttf", al_init_ttf_addon());
    al_set_new_display_flags(ALLEGRO_FULLSCREEN_WINDOW);
    LOG("creating display");
    ALLEGRO_DISPLAY *d = al_create_display(0, 0);
    LOG("display %p (SDL: %s)", (void *)d, SDL_GetError());
    if (!d) return 1;
    LOG("size %dx%d", al_get_display_width(d), al_get_display_height(d));
    ALLEGRO_FONT *f = al_load_ttf_font("/system/fonts/Roboto-Regular.ttf", -40, 0);
    LOG("ttf font %p", (void *)f);
    if (!f) f = al_create_builtin_font();
    for (int i = 0; i < 120; i++) {
        al_clear_to_color(al_map_rgb(0, 80, 160));
        al_draw_filled_circle(200 + i * 4, 400, 80, al_map_rgb(255, 200, 0));
        al_draw_text(f, al_map_rgb(255, 255, 255), 40, 40, 0, "Allegro diag");
        al_flip_display();
        if (i == 0) LOG("first frame done");
        al_rest(1.0 / 60);
    }
    LOG("frames done");
    ALLEGRO_TIMER *t = al_create_timer(1.0 / 60);
    ALLEGRO_EVENT_QUEUE *q = al_create_event_queue();
    al_register_event_source(q, al_get_timer_event_source(t));
    al_register_event_source(q, al_get_display_event_source(d));
    al_start_timer(t);
    for (int i = 0; i < 120; i++) {
        ALLEGRO_EVENT e;
        al_wait_for_event(q, &e);
        if (e.type != ALLEGRO_EVENT_TIMER) LOG("event %d", e.type);
    }
    LOG("event loop done; exiting");
    return 0;
}
