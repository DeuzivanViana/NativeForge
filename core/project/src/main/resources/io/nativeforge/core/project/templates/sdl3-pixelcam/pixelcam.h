/*
 * Pixelcam: a camera with the picture quality of a phone from 2002 to 2006.
 *
 *   camera.c  frames from Android's camera, through the NDK's Camera2 API
 *   filter.c  the old phone: lens, sensor, image processor, JPEG and screen (plain C)
 *   photos.c  the photo folder, sharing and the phone's gallery
 *   main.c    screen, touch, shutter sound and the thread that runs camera and filter
 */
#ifndef PIXELCAM_H
#define PIXELCAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- filter.c ---- */

/* A YUV 4:2:0 frame as Android delivers it. U and V may be separate planes (uv_pixel 1) or
 * interleaved (uv_pixel 2), and rows may be longer than the picture: it depends on the phone. */
typedef struct {
    const uint8_t *y, *u, *v;
    int width, height;
    int y_stride, uv_stride;  /* bytes from one row to the next */
    int uv_pixel;             /* bytes from one U (or V) to the next */
} yuv_image;

/* 8-bit RGB without padding. */
typedef struct {
    uint8_t *rgb;
    int width, height;
} picture;

/* What makes one old phone different from another. */
typedef struct {
    const char *name, *detail;
    int photo_w, photo_h, photo_quality;        /* held upright; JPEG quality 1 to 100 */
    int preview_w, preview_h, preview_quality;
    int fps;                /* of the viewfinder */
    int lcd_levels[3];      /* steps per channel of the phone's screen: 32, 64, 32 is "65k colors" */
    float blur;             /* size of a point of light, in sensor pixels */
    float edge_blur;        /* how much worse the lens is in the corners */
    float barrel;           /* straight lines bend outwards */
    float fringe;           /* red and blue focus at different sizes */
    float vignette;         /* darker corners */
    float haze;             /* light scattered inside the lens: no true black */
    float exposure;         /* above 1 the sky burns out */
    float shot_noise, read_noise, column_noise;
    int adc_levels;         /* steps of the sensor's converter, before gamma: bands in the shadows */
    float cast[3];          /* wrong white balance */
    float saturation, contrast, black;
    float smear;            /* noise reduction, in steps of 255: it melts fine detail like watercolor */
    float sharpen;          /* the processor's cure for the blur: halos around edges */
    float ghost;            /* how much of the last frame stays in the viewfinder */
} phone_model;

enum { MODEL_COUNT = 4, MODEL_DEFAULT = 2 };
extern const phone_model MODELS[MODEL_COUNT];

typedef struct {
    int rotation;     /* degrees clockwise that turn the frame upright: 0, 90, 180 or 270 */
    bool mirror;      /* front camera */
    int zoom;         /* 1, 2 or 4: fewer sensor pixels, enlarged */
    float darkness;   /* 0 daylight to 1 night: noise grows and the picture gets darker */
    uint32_t seed;    /* of the noise: a different one for every frame */
} shot_settings;

/* Takes a w x h picture of the frame with the old phone. Free the result with picture_free(). */
bool filter_shoot(const phone_model *model, const yuv_image *frame, const shot_settings *shot, int w, int h, picture *out);
/* Mixes the previous viewfinder frame into this one, like a slow sensor. */
void filter_ghost(picture *now, const picture *before, float amount);
/* Turns the picture clockwise by 0, 90, 180 or 270 degrees. */
bool filter_turn(picture *image, int degrees);
/* Reduces the colors to those of the phone's screen, with an ordered dither. */
void filter_lcd(picture *image, const phone_model *model);

bool jpeg_encode(const picture *image, int quality, uint8_t **data, size_t *size);  /* free(data) */
bool jpeg_decode(const uint8_t *data, size_t size, picture *out);
void picture_free(picture *image);

/* ---- camera.c: every function on the same thread ---- */

typedef struct {
    yuv_image image;
    int rotation;     /* clockwise, for the phone held in its natural position */
    bool front;
    float darkness;   /* from the exposure time and the sensitivity the camera chose */
} camera_frame;

bool camera_open(bool front);
void camera_close(void);
bool camera_failed(void);              /* unplugged, or taken by another app */
bool camera_has_light(void);
void camera_set_light(bool on);
bool camera_acquire(camera_frame *out);  /* false: no new frame yet */
void camera_release(void);
/* A drawn scene for phones without a camera or without the permission. */
bool scene_acquire(camera_frame *out);
void scene_free(void);

/* ---- photos.c ---- */

void photos_open(void);
void photos_close(void);
int photos_count(void);
const char *photos_name(int index);    /* oldest first */
bool photos_save(const void *data, size_t size, char *name, size_t name_size);
bool photos_load(int index, picture *out, size_t *file_size);
bool photos_delete(int index);
bool photos_share(int index);
bool photos_copy_to_gallery(int index);  /* Pictures/Pixelcam, Android 10 or newer */

#endif
