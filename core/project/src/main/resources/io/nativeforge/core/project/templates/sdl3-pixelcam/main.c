/*
 * The screen, the buttons and the shutter sound, and the worker thread that owns the camera.
 *
 * The interface is drawn on a small canvas, 240 pixels wide like a phone of the time, and
 * enlarged to the real screen. The worker takes the newest camera frame, runs the filter and
 * publishes the picture; frames that arrive meanwhile are dropped, so the viewfinder is slow
 * but never late.
 */
#include "pixelcam.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <math.h>
#include <stdlib.h>

enum { CANVAS_W = 240, CANVAS_MIN_H = 320, STATUS_H = 14, CONTROLS_H = 100, CHAR = 8 };

typedef enum { PERMISSION_ASKING, PERMISSION_GRANTED, PERMISSION_DENIED } permission_state;
typedef enum { SCREEN_CAMERA, SCREEN_ALBUM } screen_id;
typedef enum {
    NO_BUTTON, BUTTON_MODEL,  /* + index of the model */
    BUTTON_SHUTTER = BUTTON_MODEL + MODEL_COUNT,
    BUTTON_ALBUM, BUTTON_ZOOM, BUTTON_FLIP, BUTTON_LIGHT, BUTTON_ASK,
    BUTTON_PREVIOUS, BUTTON_NEXT, BUTTON_SHARE, BUTTON_GALLERY, BUTTON_DELETE, BUTTON_BACK,
} button_id;

typedef struct {
    SDL_FRect area;  /* on the canvas */
    button_id id;
} button;

/* What the worker and the screen share. The atomics are wishes and facts; the lock guards the
 * pictures and the text. */
static struct {
    SDL_AtomicInt quit, paused, permission, model, zoom, front, light, display_rotation, tilt;
    SDL_AtomicInt shoot;       /* the button was pressed: the next frame is a photo */
    SDL_AtomicInt live, has_light;
    SDL_Mutex *lock;
    picture preview;           /* newest viewfinder picture, taken by the screen */
    picture photo;             /* the photo just saved, to show it for a moment */
    bool photo_ready, photo_failed;
    char photo_name[32];
    size_t photo_size;
} shared;

static struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *canvas, *view, *photo;
    SDL_AudioStream *audio;
    SDL_Sensor *accelerometer;
    int canvas_h;
    float scale, offset_x, offset_y;  /* from canvas to window */
    SDL_FRect view_area;
    button buttons[20];
    int button_count;
    button_id pressed;
    screen_id screen;
    bool running, saving;
    Uint64 shutter_at, review_until, toast_until, delete_until, back_until;
    char toast[40], info[40];
    int album_index;
} app;

/* ---- worker thread ---- */

static void publish_preview(picture *image)
{
    SDL_LockMutex(shared.lock);
    picture_free(&shared.preview);
    shared.preview = *image;
    SDL_UnlockMutex(shared.lock);
    *image = (picture){ 0 };
}

/* What a file would hold: the picture after a trip through JPEG. */
static bool through_jpeg(picture *image, int quality)
{
    uint8_t *data = NULL;
    size_t size = 0;
    picture decoded;
    if (!jpeg_encode(image, quality, &data, &size)) return false;
    bool ok = jpeg_decode(data, size, &decoded);
    free(data);
    if (!ok) return false;
    picture_free(image);
    *image = decoded;
    return true;
}

static void take_photo(const phone_model *model, const camera_frame *frame, const shot_settings *shot)
{
    picture image;
    uint8_t *data = NULL;
    size_t size = 0;
    char name[32] = "";
    /* The interface stays upright, so a phone held sideways is seen by its accelerometer. */
    int turn = (SDL_GetAtomicInt(&shared.tilt) + SDL_GetAtomicInt(&shared.display_rotation)) % 360;
    bool ok = filter_shoot(model, &frame->image, shot, model->photo_w, model->photo_h, &image) &&
              filter_turn(&image, turn) && jpeg_encode(&image, model->photo_quality, &data, &size);
    picture_free(&image);

    SDL_LockMutex(shared.lock);  /* also guards the photo list while it changes */
    ok = ok && photos_save(data, size, name, sizeof name);
    picture_free(&shared.photo);
    if (ok) ok = jpeg_decode(data, size, &shared.photo);  /* what was saved, not what was meant */
    shared.photo_ready = ok;
    shared.photo_failed = !ok;
    shared.photo_size = size;
    SDL_strlcpy(shared.photo_name, name, sizeof shared.photo_name);
    SDL_UnlockMutex(shared.lock);
    free(data);
}

static shot_settings settings_for(const camera_frame *frame, uint32_t seed)
{
    int display = SDL_GetAtomicInt(&shared.display_rotation);
    int turn = frame->front ? frame->rotation + display : frame->rotation - display;
    return (shot_settings){
        .rotation = ((turn % 360) + 360) % 360,
        .mirror = frame->front,
        .zoom = SDL_GetAtomicInt(&shared.zoom),
        .darkness = frame->darkness,
        .seed = seed,
    };
}

static int SDLCALL worker(void *userdata)
{
    (void)userdata;
    bool open = false, front = false, light = false;
    Uint64 retry_at = 0, next_frame = 0;
    uint32_t seed = 1;
    picture last = { 0 };  /* for the ghost of the previous frame */

    while (SDL_GetAtomicInt(&shared.quit) == 0) {
        Uint64 now = SDL_GetTicks();
        bool want_front = SDL_GetAtomicInt(&shared.front) != 0;
        bool allowed = SDL_GetAtomicInt(&shared.permission) == PERMISSION_GRANTED;
        if (SDL_GetAtomicInt(&shared.paused) != 0) {
            /* Android takes the camera from apps in the background: give it back first. */
            if (open) camera_close();
            open = false;
            SDL_SetAtomicInt(&shared.live, 0);
            SDL_Delay(20);
            continue;
        }
        if (open && (camera_failed() || front != want_front)) {
            if (camera_failed()) retry_at = now + 1500;
            camera_close();
            open = false;
        }
        if (!open && allowed && now >= retry_at) {
            front = want_front;
            open = camera_open(front);
            light = false;
            if (!open) retry_at = now + 1500;
            SDL_SetAtomicInt(&shared.has_light, open && camera_has_light());
        }
        SDL_SetAtomicInt(&shared.live, open);
        if (open && light != (SDL_GetAtomicInt(&shared.light) != 0)) {
            light = !light;
            camera_set_light(light);
        }

        const phone_model *model = &MODELS[SDL_GetAtomicInt(&shared.model)];
        bool shoot = SDL_GetAtomicInt(&shared.shoot) != 0;
        camera_frame frame;
        if ((now < next_frame && !shoot) || !(open ? camera_acquire(&frame) : scene_acquire(&frame))) {
            SDL_Delay(4);
            continue;
        }
        next_frame = now + 1000 / (Uint64)model->fps;
        shot_settings shot = settings_for(&frame, seed++);
        if (shoot) {
            take_photo(model, &frame, &shot);
            SDL_SetAtomicInt(&shared.shoot, 0);
        } else {
            picture image;
            if (filter_shoot(model, &frame.image, &shot, model->preview_w, model->preview_h, &image)) {
                filter_ghost(&image, &last, model->ghost * (1 + shot.darkness) * 0.6f);
                picture copy = { malloc((size_t)image.width * (size_t)image.height * 3), image.width, image.height };
                picture_free(&last);
                if (copy.rgb != NULL) {
                    SDL_memcpy(copy.rgb, image.rgb, (size_t)image.width * (size_t)image.height * 3);
                    last = copy;
                }
                through_jpeg(&image, model->preview_quality);
                filter_lcd(&image, model);
                publish_preview(&image);
            }
        }
        if (open) camera_release();
    }
    if (open) camera_close();
    scene_free();
    picture_free(&last);
    return 0;
}

/* ---- sound ---- */

/* A tiny speaker: 8 bits, 8 kHz. Two bursts of noise are the shutter opening and closing. */
static void play_shutter(void)
{
    enum { RATE = 8000, LENGTH = RATE / 5 };
    static Uint8 clip[LENGTH];
    if (app.audio == NULL) return;
    if (clip[0] == 0) {
        for (int i = 0; i < LENGTH; i++) {
            float t = (float)i / RATE, second = t - 0.085f;
            float level = SDL_expf(-t * 90) + (second > 0 ? 0.8f * SDL_expf(-second * 60) : 0);
            float tone = SDL_sinf(t * 2 * SDL_PI_F * 1900) * 0.35f;
            clip[i] = (Uint8)(128 + 110 * level * (SDL_randf() * 1.3f - 0.65f + tone));
        }
    }
    SDL_ClearAudioStream(app.audio);
    SDL_PutAudioStreamData(app.audio, clip, LENGTH);
}

/* ---- drawing on the canvas ---- */

static const SDL_Color INK = { 230, 238, 255, 255 }, DIM = { 130, 150, 190, 255 }, HOT = { 255, 150, 30, 255 };
static const SDL_Color BAR_TOP = { 58, 92, 160, 255 }, BAR_BOTTOM = { 18, 32, 74, 255 }, BODY = { 10, 16, 36, 255 };

static void set_color(SDL_Color c) { SDL_SetRenderDrawColor(app.renderer, c.r, c.g, c.b, c.a); }

static void fill(float x, float y, float w, float h, SDL_Color color)
{
    set_color(color);
    SDL_RenderFillRect(app.renderer, &(SDL_FRect){ x, y, w, h });
}

/* The glossy gradient every menu had, one line at a time. */
static void gradient(SDL_FRect r, SDL_Color top, SDL_Color bottom)
{
    for (int i = 0; i < (int)r.h; i++) {
        float t = (float)i / r.h, gloss = i < (int)r.h / 2 ? 1.18f : 1.0f;
        SDL_Color c = { (Uint8)SDL_min(255, ((float)top.r + (float)(bottom.r - top.r) * t) * gloss),
                        (Uint8)SDL_min(255, ((float)top.g + (float)(bottom.g - top.g) * t) * gloss),
                        (Uint8)SDL_min(255, ((float)top.b + (float)(bottom.b - top.b) * t) * gloss), 255 };
        fill(r.x, r.y + (float)i, r.w, 1, c);
    }
}

static void text(float x, float y, const char *s, SDL_Color color)
{
    set_color(color);
    SDL_RenderDebugText(app.renderer, SDL_floorf(x), SDL_floorf(y), s);
}

static void text_centered(float x, float y, const char *s, SDL_Color color)
{
    text(x - (float)SDL_strlen(s) * CHAR / 2, y, s, color);
}

static void text_shadow(float x, float y, const char *s, SDL_Color color)
{
    text(x + 1, y + 1, s, (SDL_Color){ 0, 0, 0, 255 });
    text(x, y, s, color);
}

static void add_button(SDL_FRect r, button_id id)
{
    if (app.button_count < (int)SDL_arraysize(app.buttons)) app.buttons[app.button_count++] = (button){ r, id };
}

static void draw_button(SDL_FRect r, button_id id, const char *label, bool on)
{
    bool down = app.pressed == id;
    add_button(r, id);
    fill(r.x, r.y, r.w, r.h, (SDL_Color){ 0, 0, 0, 255 });
    SDL_FRect inner = { r.x + 1, r.y + 1, r.w - 2, r.h - 2 };
    if (on) gradient(inner, HOT, (SDL_Color){ 170, 70, 0, 255 });
    else if (down) gradient(inner, BAR_BOTTOM, BAR_TOP);
    else gradient(inner, BAR_TOP, BAR_BOTTOM);
    text_centered(r.x + r.w / 2, r.y + (r.h - CHAR) / 2 + (down ? 1 : 0), label, INK);
}

static void disc(float cx, float cy, float radius, SDL_Color color)
{
    for (int y = (int)-radius; y <= (int)radius; y++) {
        float half = SDL_floorf(SDL_sqrtf(radius * radius - (float)(y * y)));
        fill(cx - half, cy + (float)y, half * 2, 1, color);
    }
}

static void toast(const char *message)
{
    SDL_strlcpy(app.toast, message, sizeof app.toast);
    app.toast_until = SDL_GetTicks() + 2200;
}

static void draw_status(void)
{
    gradient((SDL_FRect){ 0, 0, CANVAS_W, STATUS_H }, BAR_TOP, BAR_BOTTOM);
    for (int i = 0; i < 5; i++) fill(4 + (float)i * 4, (float)(9 - i * 2 + 2), 3, (float)(i * 2 + 1), INK);
    text_centered(CANVAS_W / 2, 3, app.screen == SCREEN_ALBUM ? "PHOTOS" : MODELS[SDL_GetAtomicInt(&shared.model)].detail, INK);

    int percent = -1;
    SDL_GetPowerInfo(NULL, &percent);
    float charge = percent < 0 ? 1 : (float)percent / 100;
    fill(CANVAS_W - 25, 3, 19, 8, INK);
    fill(CANVAS_W - 6, 5, 2, 4, INK);
    fill(CANVAS_W - 24, 4, 17, 6, BAR_BOTTOM);
    fill(CANVAS_W - 23, 5, SDL_ceilf(15 * charge), 4, percent >= 0 && percent < 15 ? HOT : (SDL_Color){ 120, 230, 90, 255 });
}

static void draw_camera_controls(float top)
{
    int model = SDL_GetAtomicInt(&shared.model), zoom = SDL_GetAtomicInt(&shared.zoom);
    const float w = (float)CANVAS_W / MODEL_COUNT;
    for (int i = 0; i < MODEL_COUNT; i++) {
        draw_button((SDL_FRect){ (float)i * w, top, w, 26 }, (button_id)(BUTTON_MODEL + i), MODELS[i].name, i == model);
    }
    char label[16];
    SDL_snprintf(label, sizeof label, "ZOOM x%d", zoom);
    const float left = 3, right = CANVAS_W - 79, y1 = top + 31, y2 = top + 64;
    draw_button((SDL_FRect){ left, y1, 76, 30 }, BUTTON_ALBUM, "PHOTOS", false);
    draw_button((SDL_FRect){ left, y2, 76, 30 }, BUTTON_ZOOM, label, zoom > 1);
    draw_button((SDL_FRect){ right, y1, 76, 30 }, BUTTON_FLIP, SDL_GetAtomicInt(&shared.front) ? "BACK CAM" : "SELFIE", false);
    if (SDL_GetAtomicInt(&shared.has_light)) {
        draw_button((SDL_FRect){ right, y2, 76, 30 }, BUTTON_LIGHT, "LIGHT", SDL_GetAtomicInt(&shared.light) != 0);
    }

    const float cx = CANVAS_W / 2, cy = top + 62;
    bool down = app.pressed == BUTTON_SHUTTER || app.saving;
    add_button((SDL_FRect){ cx - 36, cy - 34, 72, 68 }, BUTTON_SHUTTER);
    disc(cx, cy, 31, (SDL_Color){ 0, 0, 0, 255 });
    disc(cx, cy, 30, (SDL_Color){ 170, 180, 200, 255 });
    disc(cx, cy, 25, (SDL_Color){ 70, 80, 105, 255 });
    disc(cx, cy, down ? 20 : 23, down ? HOT : INK);
}

static void draw_album_controls(float top)
{
    char label[24];
    int count = photos_count();
    bool sure = SDL_GetTicks() < app.delete_until;
    draw_button((SDL_FRect){ 0, top, 60, 26 }, BUTTON_PREVIOUS, "<", false);
    draw_button((SDL_FRect){ CANVAS_W - 60, top, 60, 26 }, BUTTON_NEXT, ">", false);
    SDL_snprintf(label, sizeof label, "%d / %d", count > 0 ? app.album_index + 1 : 0, count);
    text_centered(CANVAS_W / 2, top + 9, label, INK);
    const float w = CANVAS_W / 2 - 4, y1 = top + 31, y2 = top + 64;
    if (count > 0) {
        draw_button((SDL_FRect){ 3, y1, w, 30 }, BUTTON_SHARE, "SHARE", false);
        draw_button((SDL_FRect){ CANVAS_W / 2 + 1, y1, w, 30 }, BUTTON_GALLERY, "TO GALLERY", false);
        draw_button((SDL_FRect){ 3, y2, w, 30 }, BUTTON_DELETE, sure ? "SURE?" : "DELETE", sure);
    }
    draw_button((SDL_FRect){ CANVAS_W / 2 + 1, y2, w, 30 }, BUTTON_BACK, "CAMERA", false);
}

static void draw_over_view(void)
{
    const SDL_FRect v = app.view_area;
    Uint64 now = SDL_GetTicks();
    permission_state permission = (permission_state)SDL_GetAtomicInt(&shared.permission);
    if (app.screen == SCREEN_ALBUM) {
        if (photos_count() == 0) text_centered(v.x + v.w / 2, v.y + v.h / 2, "NO PHOTOS YET", DIM);
        else text_shadow(v.x + 4, v.y + 4, app.info, INK);
    } else if (now < app.review_until) {
        text_shadow(v.x + 4, v.y + 4, app.info, INK);
    } else {
        const phone_model *m = &MODELS[SDL_GetAtomicInt(&shared.model)];
        char size[24];
        SDL_snprintf(size, sizeof size, "%dx%d", m->photo_w, m->photo_h);
        text_shadow(v.x + 4, v.y + 4, size, INK);
        if (SDL_GetAtomicInt(&shared.live) == 0) {
            text_shadow(v.x + 4, v.y + 16, permission == PERMISSION_GRANTED ? "NO CAMERA: TEST" : "TEST PICTURE", HOT);
        }
        if (permission == PERMISSION_DENIED) {
            draw_button((SDL_FRect){ v.x + v.w / 2 - 72, v.y + v.h - 40, 144, 30 }, BUTTON_ASK, "ALLOW THE CAMERA", true);
        }
    }

    /* The blades of the shutter: closed until the photo is saved. */
    float closed = app.saving ? SDL_min(1.0f, (float)(now - app.shutter_at) / 90.0f) : 0;
    if (closed > 0) {
        float h = SDL_ceilf(v.h / 2 * closed);
        fill(v.x, v.y, v.w, h, BODY);
        fill(v.x, v.y + v.h - h, v.w, h, BODY);
        if (closed >= 1) text_centered(v.x + v.w / 2, v.y + v.h / 2 - 4, "SAVING...", INK);
    }
    if (now < app.toast_until) {
        float w = (float)SDL_strlen(app.toast) * CHAR + 12;
        fill(CANVAS_W / 2 - w / 2, v.y + v.h / 2 - 10, w, 20, HOT);
        text_centered(CANVAS_W / 2, v.y + v.h / 2 - 4, app.toast, (SDL_Color){ 30, 12, 0, 255 });
    }
}

/* ---- layout ---- */

static void layout(void)
{
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    SDL_Rect safe = { 0, 0, w, h };
    int points_w = 0, points_h = 0;
    SDL_GetWindowSize(app.window, &points_w, &points_h);
    if (SDL_GetWindowSafeArea(app.window, &safe) && points_w > 0 && points_h > 0) {  /* window units to pixels */
        float fx = (float)w / (float)points_w, fy = (float)h / (float)points_h;
        safe = (SDL_Rect){ (int)((float)safe.x * fx), (int)((float)safe.y * fy), (int)((float)safe.w * fx), (int)((float)safe.h * fy) };
    }
    if (safe.w <= 0 || safe.h <= 0) return;
    /* As wide as the screen, or as tall as it on a tablet held sideways. */
    app.scale = SDL_min((float)safe.w / CANVAS_W, (float)safe.h / CANVAS_MIN_H);
    int canvas_h = SDL_min((int)((float)safe.h / app.scale), CANVAS_W * 5 / 2);
    app.offset_x = (float)safe.x + ((float)safe.w - CANVAS_W * app.scale) / 2;
    app.offset_y = (float)safe.y + ((float)safe.h - (float)canvas_h * app.scale) / 2;
    if (app.canvas == NULL || canvas_h != app.canvas_h) {
        if (app.canvas != NULL) SDL_DestroyTexture(app.canvas);
        app.canvas = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, CANVAS_W, canvas_h);
        SDL_SetTextureBlendMode(app.canvas, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(app.canvas, SDL_SCALEMODE_PIXELART);
        app.canvas_h = canvas_h;
    }
    float room = (float)(canvas_h - STATUS_H - CONTROLS_H);
    float view_h = SDL_min(room, 320.0f), view_w = SDL_floorf(view_h * 3 / 4);
    app.view_area = (SDL_FRect){ SDL_floorf((CANVAS_W - view_w) / 2), STATUS_H + SDL_floorf((room - view_h) / 2), view_w, view_h };
}

static void show_picture(SDL_Texture **texture, const picture *image, SDL_ScaleMode mode)
{
    float w = 0, h = 0;
    if (*texture != NULL) SDL_GetTextureSize(*texture, &w, &h);
    if (*texture == NULL || (int)w != image->width || (int)h != image->height) {
        if (*texture != NULL) SDL_DestroyTexture(*texture);
        *texture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, image->width, image->height);
        if (*texture == NULL) return;
    }
    SDL_SetTextureScaleMode(*texture, mode);
    SDL_UpdateTexture(*texture, NULL, image->rgb, image->width * 3);
}

/* The picture goes to the real screen, as large as fits in the viewfinder, not to the canvas. */
static void draw_picture(SDL_Texture *texture)
{
    float w = 0, h = 0;
    if (texture == NULL || !SDL_GetTextureSize(texture, &w, &h) || w <= 0 || h <= 0) return;
    const SDL_FRect v = app.view_area;
    float fit = SDL_min(v.w / w, v.h / h) * app.scale;
    SDL_FRect to = { app.offset_x + (v.x + v.w / 2) * app.scale - w * fit / 2, app.offset_y + (v.y + v.h / 2) * app.scale - h * fit / 2, w * fit, h * fit };
    SDL_RenderTexture(app.renderer, texture, NULL, &to);
}

static void draw(void)
{
    layout();
    if (app.canvas == NULL) return;
    app.button_count = 0;
    SDL_SetRenderTarget(app.renderer, app.canvas);
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
    fill(0, 0, CANVAS_W, (float)app.canvas_h, BODY);
    fill(app.view_area.x, app.view_area.y, app.view_area.w, app.view_area.h, (SDL_Color){ 0, 0, 0, 0 });  /* a hole */
    draw_status();
    SDL_LockMutex(shared.lock);  /* the photo list changes when a photo is saved */
    if (app.screen == SCREEN_CAMERA) draw_camera_controls((float)(app.canvas_h - CONTROLS_H + 2));
    else draw_album_controls((float)(app.canvas_h - CONTROLS_H + 2));
    draw_over_view();
    SDL_UnlockMutex(shared.lock);

    SDL_SetRenderTarget(app.renderer, NULL);
    set_color((SDL_Color){ 0, 0, 0, 255 });
    SDL_RenderClear(app.renderer);
    bool still = app.screen == SCREEN_ALBUM || SDL_GetTicks() < app.review_until;
    draw_picture(still ? app.photo : app.view);
    SDL_FRect to = { app.offset_x, app.offset_y, CANVAS_W * app.scale, (float)app.canvas_h * app.scale };
    SDL_RenderTexture(app.renderer, app.canvas, NULL, &to);
    SDL_RenderPresent(app.renderer);
}

/* ---- actions ---- */

static void SDLCALL on_permission(void *userdata, const char *permission, bool granted)
{
    (void)userdata;
    (void)permission;
    SDL_SetAtomicInt(&shared.permission, granted ? PERMISSION_GRANTED : PERMISSION_DENIED);
}

static void ask_for_camera(void)
{
#ifdef __ANDROID__
    SDL_SetAtomicInt(&shared.permission, PERMISSION_ASKING);
    /* Answers at once if it was already given. */
    if (!SDL_RequestAndroidPermission("android.permission.CAMERA", on_permission, NULL)) on_permission(NULL, NULL, false);
#else
    on_permission(NULL, NULL, true);
#endif
}

static void show_album_photo(int index)
{
    int count = photos_count();
    if (app.photo != NULL) SDL_DestroyTexture(app.photo);
    app.photo = NULL;
    app.info[0] = '\0';
    app.delete_until = 0;
    if (count == 0) return;
    app.album_index = SDL_clamp(index, 0, count - 1);
    picture image;
    size_t size = 0;
    if (photos_load(app.album_index, &image, &size)) {
        show_picture(&app.photo, &image, SDL_SCALEMODE_LINEAR);
        SDL_snprintf(app.info, sizeof app.info, "%s %d KB", photos_name(app.album_index), (int)((size + 1023) / 1024));
        picture_free(&image);
    } else {
        SDL_snprintf(app.info, sizeof app.info, "CANNOT READ %s", photos_name(app.album_index));
    }
}

static void shoot(void)
{
    if (app.saving) return;
    app.saving = true;
    app.shutter_at = SDL_GetTicks();
    app.review_until = 0;
    play_shutter();
    SDL_SetAtomicInt(&shared.shoot, 1);
}

static void press(button_id id)
{
    if (id >= BUTTON_MODEL && id < BUTTON_MODEL + MODEL_COUNT) {
        SDL_SetAtomicInt(&shared.model, (int)id - BUTTON_MODEL);
        app.review_until = 0;
        return;
    }
    if (app.saving) return;  /* one thing at a time, like the original */
    switch (id) {
    case BUTTON_SHUTTER: shoot(); break;
    case BUTTON_ALBUM:
        app.screen = SCREEN_ALBUM;
        show_album_photo(photos_count() - 1);
        break;
    case BUTTON_ZOOM: {
        int zoom = SDL_GetAtomicInt(&shared.zoom);
        SDL_SetAtomicInt(&shared.zoom, zoom >= 4 ? 1 : zoom * 2);
        break;
    }
    case BUTTON_FLIP:
        SDL_SetAtomicInt(&shared.light, 0);
        SDL_SetAtomicInt(&shared.front, !SDL_GetAtomicInt(&shared.front));
        break;
    case BUTTON_LIGHT: SDL_SetAtomicInt(&shared.light, !SDL_GetAtomicInt(&shared.light)); break;
    case BUTTON_ASK: ask_for_camera(); break;
    case BUTTON_PREVIOUS: show_album_photo(app.album_index - 1); break;
    case BUTTON_NEXT: show_album_photo(app.album_index + 1); break;
    case BUTTON_SHARE:
        if (!photos_share(app.album_index)) toast("COULD NOT SHARE");
        break;
    case BUTTON_GALLERY:
        toast(photos_copy_to_gallery(app.album_index) ? "IN PICTURES/PIXELCAM" : "FAILED: TRY SHARE");
        break;
    case BUTTON_DELETE:
        if (SDL_GetTicks() >= app.delete_until) {
            app.delete_until = SDL_GetTicks() + 3000;
        } else {
            if (!photos_delete(app.album_index)) toast("COULD NOT DELETE");
            show_album_photo(app.album_index);
        }
        break;
    case BUTTON_BACK:
        app.screen = SCREEN_CAMERA;
        app.review_until = 0;
        break;
    default: break;
    }
}

static button_id button_at(float x, float y)
{
    SDL_FPoint p = { (x - app.offset_x) / app.scale, (y - app.offset_y) / app.scale };
    for (int i = app.button_count - 1; i >= 0; i--) {
        if (SDL_PointInRectFloat(&p, &app.buttons[i].area)) return app.buttons[i].id;
    }
    return NO_BUTTON;
}

static void go_back(void)
{
    if (app.screen == SCREEN_ALBUM) {
        press(BUTTON_BACK);
    } else if (SDL_GetTicks() < app.back_until) {
        app.running = false;
    } else {
        app.back_until = SDL_GetTicks() + 2000;
        toast("BACK AGAIN TO LEAVE");
    }
}

/* Which way is up for the photo, from gravity. Flat on a table it keeps the last answer. */
static void update_tilt(const float *gravity)
{
    if (gravity[0] > 7) SDL_SetAtomicInt(&shared.tilt, 270);
    else if (gravity[0] < -7) SDL_SetAtomicInt(&shared.tilt, 90);
    else if (gravity[1] > 7) SDL_SetAtomicInt(&shared.tilt, 0);
    else if (gravity[1] < -7) SDL_SetAtomicInt(&shared.tilt, 180);
}

static int degrees_of(SDL_DisplayOrientation orientation)
{
    switch (orientation) {
    case SDL_ORIENTATION_LANDSCAPE: return 90;
    case SDL_ORIENTATION_PORTRAIT_FLIPPED: return 180;
    case SDL_ORIENTATION_LANDSCAPE_FLIPPED: return 270;
    default: return 0;
    }
}

/* How far the screen is turned from the position the camera's angle is measured in. */
static void update_display_rotation(void)
{
    SDL_DisplayID display = SDL_GetDisplayForWindow(app.window);
    int turn = degrees_of(SDL_GetCurrentDisplayOrientation(display)) - degrees_of(SDL_GetNaturalDisplayOrientation(display));
#ifndef __ANDROID__
    turn = 0;  /* the test scene is always upright */
#endif
    SDL_SetAtomicInt(&shared.display_rotation, (turn + 360) % 360);
}

/* Runs as soon as Android says it: the event loop sleeps while the app is in the background. */
static bool SDLCALL on_lifecycle(void *userdata, SDL_Event *event)
{
    (void)userdata;
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND) SDL_SetAtomicInt(&shared.paused, 1);
    else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND) SDL_SetAtomicInt(&shared.paused, 0);
    return true;
}

static void handle(const SDL_Event *event)
{
    float x = 0, y = 0;
    switch (event->type) {
    case SDL_EVENT_QUIT: app.running = false; break;
    case SDL_EVENT_KEY_DOWN:
        if (event->key.repeat) break;
        if (event->key.key == SDLK_AC_BACK || event->key.key == SDLK_ESCAPE) go_back();
        else if (event->key.key == SDLK_SPACE && app.screen == SCREEN_CAMERA) press(BUTTON_SHUTTER);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:  /* SDL also sends touches as the mouse */
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        float density = SDL_GetWindowPixelDensity(app.window);
        x = event->button.x * density;
        y = event->button.y * density;
        button_id id = button_at(x, y);
        if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            app.pressed = id;
        } else {
            if (id != NO_BUTTON && id == app.pressed) press(id);
            app.pressed = NO_BUTTON;
        }
        break;
    }
    case SDL_EVENT_SENSOR_UPDATE: update_tilt(event->sensor.data); break;
    default: break;
    }
}

/* Takes what the worker finished. */
static void collect(void)
{
    SDL_LockMutex(shared.lock);
    if (shared.preview.rgb != NULL) {
        show_picture(&app.view, &shared.preview, SDL_SCALEMODE_PIXELART);
        picture_free(&shared.preview);
    }
    if (shared.photo_ready || shared.photo_failed) {
        if (shared.photo_ready) {
            show_picture(&app.photo, &shared.photo, SDL_SCALEMODE_LINEAR);
            SDL_snprintf(app.info, sizeof app.info, "%s %d KB", shared.photo_name, (int)((shared.photo_size + 1023) / 1024));
            app.review_until = SDL_GetTicks() + 1800;
        } else {
            toast("PHOTO NOT SAVED");
        }
        picture_free(&shared.photo);
        shared.photo_ready = shared.photo_failed = false;
        app.saving = false;
    }
    SDL_UnlockMutex(shared.lock);
}

static void open_accelerometer(void)
{
    int count = 0;
    SDL_SensorID *sensors = SDL_GetSensors(&count);
    for (int i = 0; i < count && app.accelerometer == NULL; i++) {
        if (SDL_GetSensorTypeForID(sensors[i]) == SDL_SENSOR_ACCEL) app.accelerometer = SDL_OpenSensor(sensors[i]);
    }
    SDL_free(sensors);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  /* Back arrives as SDLK_AC_BACK */
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 420, 860, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE,
                                     &app.window, &app.renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(app.renderer, 1);
    /* Sound and tilt are extras: the camera works without them. */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_AudioSpec spec = { SDL_AUDIO_U8, 1, 8000 };
        app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (app.audio != NULL) SDL_ResumeAudioStreamDevice(app.audio);
    }
    if (SDL_InitSubSystem(SDL_INIT_SENSOR)) open_accelerometer();

    photos_open();
    shared.lock = SDL_CreateMutex();
    SDL_SetAtomicInt(&shared.model, MODEL_DEFAULT);
    SDL_SetAtomicInt(&shared.zoom, 1);
    SDL_AddEventWatch(on_lifecycle, NULL);
    ask_for_camera();
    SDL_Thread *thread = SDL_CreateThread(worker, "camera", NULL);
    if (thread == NULL) SDL_Log("Could not start the camera thread: %s", SDL_GetError());

    app.running = thread != NULL;
    while (app.running) {
        SDL_Event event;
        while (app.running && SDL_PollEvent(&event)) handle(&event);
        update_display_rotation();
        collect();
        draw();
        SDL_Delay(8);  /* the viewfinder has 15 frames per second at most: no need to hurry */
    }

    SDL_SetAtomicInt(&shared.quit, 1);
    SDL_WaitThread(thread, NULL);
    SDL_RemoveEventWatch(on_lifecycle, NULL);
    picture_free(&shared.preview);
    picture_free(&shared.photo);
    photos_close();
    SDL_DestroyMutex(shared.lock);
    if (app.accelerometer != NULL) SDL_CloseSensor(app.accelerometer);
    if (app.audio != NULL) SDL_DestroyAudioStream(app.audio);
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    return 0;
}
