/*
 * The old phone. Instead of drawing "noise" over a good picture, every step below repeats what
 * the hardware of 2002 to 2006 did to it, in the same order:
 *
 *   1. a plastic lens: soft, worse in the corners, darker there, slightly bent, color fringes
 *   2. a tiny sensor where each pixel sees only red, green or blue, with noise and few steps
 *   3. the image processor: guesses the missing colors, gets the white balance wrong, pushes
 *      the contrast, smears the noise away with the detail, and hides the blur by sharpening until edges have halos
 *   4. JPEG with strong compression (stb's encoder, a real file)
 *   5. in the viewfinder, a screen with 65,536 or 4,096 colors
 *
 * Nothing here uses SDL or Android: it runs on any computer.
 */
#include "pixelcam.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

/* The numbers are typical of each kind of phone, not measured on one unit. Try your own. */
const phone_model MODELS[MODEL_COUNT] = {
    {
        .name = "3GP 03", .detail = "3GP VIDEO 2003",
        .photo_w = 144, .photo_h = 176, .photo_quality = 12,
        .preview_w = 144, .preview_h = 176, .preview_quality = 12, .fps = 10,
        .lcd_levels = { 32, 64, 32 },
        .blur = 2.0f, .edge_blur = 0.8f, .barrel = 0.05f, .fringe = 0.006f, .vignette = 0.45f,
        .haze = 0.020f, .exposure = 1.35f, .shot_noise = 0.035f, .read_noise = 0.010f, .column_noise = 0.005f, .adc_levels = 255,
        .cast = { 0.98f, 1.05f, 0.90f }, .saturation = 0.70f, .contrast = 0.50f, .black = 0.05f,
        .smear = 14.0f, .sharpen = 0.9f, .ghost = 0.40f,
    },
    {
        .name = "CIF 02", .detail = "CIF 0.1 MP 2002",
        .photo_w = 288, .photo_h = 352, .photo_quality = 22,
        .preview_w = 144, .preview_h = 176, .preview_quality = 30, .fps = 8,
        .lcd_levels = { 16, 16, 16 },
        .blur = 2.4f, .edge_blur = 1.2f, .barrel = 0.07f, .fringe = 0.008f, .vignette = 0.55f,
        .haze = 0.040f, .exposure = 1.40f, .shot_noise = 0.060f, .read_noise = 0.018f, .column_noise = 0.010f, .adc_levels = 127,
        .cast = { 0.92f, 1.06f, 0.96f }, .saturation = 0.60f, .contrast = 0.45f, .black = 0.03f,
        .smear = 0.0f, .sharpen = 1.4f, .ghost = 0.35f,
    },
    {
        .name = "VGA 04", .detail = "VGA 0.3 MP 2004",
        .photo_w = 480, .photo_h = 640, .photo_quality = 32,
        .preview_w = 240, .preview_h = 320, .preview_quality = 40, .fps = 12,
        .lcd_levels = { 32, 64, 32 },
        .blur = 3.4f, .edge_blur = 1.6f, .barrel = 0.05f, .fringe = 0.005f, .vignette = 0.45f,
        .haze = 0.030f, .exposure = 1.35f, .shot_noise = 0.045f, .read_noise = 0.012f, .column_noise = 0.006f, .adc_levels = 255,
        .cast = { 1.04f, 1.00f, 0.88f }, .saturation = 0.62f, .contrast = 0.40f, .black = 0.05f,
        .smear = 16.0f, .sharpen = 2.0f, .ghost = 0.25f,
    },
    {
        .name = "1.3 06", .detail = "1.3 MP 2006",
        .photo_w = 960, .photo_h = 1280, .photo_quality = 45,
        .preview_w = 240, .preview_h = 320, .preview_quality = 60, .fps = 15,
        .lcd_levels = { 32, 64, 32 },
        .blur = 3.6f, .edge_blur = 1.4f, .barrel = 0.03f, .fringe = 0.003f, .vignette = 0.35f,
        .haze = 0.015f, .exposure = 1.25f, .shot_noise = 0.040f, .read_noise = 0.009f, .column_noise = 0.003f, .adc_levels = 511,
        .cast = { 0.96f, 1.00f, 1.06f }, .saturation = 0.80f, .contrast = 0.55f, .black = 0.05f,
        .smear = 16.0f, .sharpen = 2.4f, .ghost = 0.12f,
    },
};

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static uint8_t to_byte(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)(v + 0.5f); }

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

/* Close to a normal distribution (mean 0, deviation 1): the sum of four random bytes. */
static float random_normal(uint32_t *state)
{
    uint32_t r = next_random(state);
    int sum = (int)(r & 255) + (int)(r >> 8 & 255) + (int)(r >> 16 & 255) + (int)(r >> 24);
    return (float)(sum - 510) / 147.8f;
}

enum { RED, GREEN, BLUE };

/* The Bayer pattern: which color each sensor pixel sees. Half of them see green. */
static int bayer(int x, int y) { return (x & 1) == (y & 1) ? GREEN : (y & 1) ? BLUE : RED; }

/* ---- 1. lens ---- */

typedef struct {
    const yuv_image *frame;
    float crop_w, crop_h;    /* the part of the upright frame that the sensor sees */
    int rotation;
    bool mirror;
} projector;

/* One color of the frame, 0 to 255, averaged over the spot of light that reaches a sensor pixel.
 * nx and ny go from -0.5 to 0.5 over the picture; size is the spot's diameter in frame pixels. */
static float sample(const projector *p, float nx, float ny, float size, int color)
{
    const yuv_image *f = p->frame;
    float ux = nx * p->crop_w, uy = ny * p->crop_h;
    if (p->mirror) ux = -ux;
    float sx = ux, sy = uy;  /* from the upright picture back to the sensor of the real phone */
    if (p->rotation == 90) { sx = uy; sy = -ux; }
    else if (p->rotation == 180) { sx = -ux; sy = -uy; }
    else if (p->rotation == 270) { sx = -uy; sy = ux; }
    sx += (float)f->width * 0.5f;
    sy += (float)f->height * 0.5f;

    int taps = size < 2 ? 2 : size < 5 ? 3 : 4;
    float step = size / (float)taps, first = -0.5f * size + 0.5f * step;
    int luma = 0, u = 0, v = 0;
    for (int j = 0; j < taps; j++) {
        int y = (int)(sy + first + (float)j * step);
        y = y < 0 ? 0 : y >= f->height ? f->height - 1 : y;
        const uint8_t *row = f->y + (ptrdiff_t)y * f->y_stride;
        ptrdiff_t uv_row = (ptrdiff_t)(y / 2) * f->uv_stride;
        for (int i = 0; i < taps; i++) {
            int x = (int)(sx + first + (float)i * step);
            x = x < 0 ? 0 : x >= f->width ? f->width - 1 : x;
            ptrdiff_t uv = uv_row + (ptrdiff_t)(x / 2) * f->uv_pixel;
            luma += row[x];
            if (color != RED) u += f->u[uv];
            if (color != BLUE) v += f->v[uv];
        }
    }
    float scale = 1.0f / (float)(taps * taps), l = (float)luma * scale;
    float cb = (float)u * scale - 128, cr = (float)v * scale - 128;
    if (color == RED) return l + 1.402f * cr;
    if (color == BLUE) return l + 1.772f * cb;
    return l - 0.344f * cb - 0.714f * cr;
}

/* ---- 2. sensor ---- */

/* Fills raw (w x h) with what the sensor measured, 0 to 1 and linear, one color per pixel. */
static bool expose(const phone_model *m, const projector *lens, const shot_settings *shot, int w, int h, float *raw)
{
    float linear[256];  /* photos store light with a gamma curve; sensors count it */
    for (int i = 0; i < 256; i++) linear[i] = powf((float)i / 255.0f, 2.2f);

    float *columns = malloc((size_t)w * sizeof *columns);
    if (columns == NULL) return false;
    uint32_t unit = 0x9E3779B9u;  /* fixed: every picture of this sensor has the same faint stripes */
    for (int x = 0; x < w; x++) columns[x] = random_normal(&unit) * m->column_noise;

    uint32_t noise = shot->seed * 2654435761u + 1;
    if (noise == 0) noise = 1;  /* xorshift never leaves zero */
    const float dark = clamp01(shot->darkness);
    const float gain = 1 + 2.5f * dark;  /* little light, so the signal is amplified with its noise */
    const float exposure = m->exposure * (1 - 0.45f * dark);
    const float spot = lens->crop_w / (float)w * m->blur;
    const float levels = (float)m->adc_levels;

    for (int y = 0; y < h; y++) {
        float ny = ((float)y + 0.5f) / (float)h - 0.5f;
        float row = random_normal(&noise) * m->column_noise * 0.5f;  /* flickers from frame to frame */
        for (int x = 0; x < w; x++) {
            int color = bayer(x, y);
            float nx = ((float)x + 0.5f) / (float)w - 0.5f;
            float r2 = (nx * nx + ny * ny) * 2;  /* 0 in the center, 1 in the corners */
            float bend = 1 - m->barrel * (1 - r2);
            if (color == RED) bend *= 1 - m->fringe * r2;
            else if (color == BLUE) bend *= 1 + m->fringe * r2;

            float value = sample(lens, nx * bend, ny * bend, spot * (1 + m->edge_blur * r2 * r2), color);
            float light = linear[to_byte(value)] * exposure * m->cast[color] * (1 - m->vignette * r2) + m->haze;
            float sigma = m->shot_noise * sqrtf(light) + m->read_noise;
            light += (random_normal(&noise) * sigma + columns[x] + row) * gain;
            raw[y * w + x] = floorf(clamp01(light) * levels + 0.5f) / levels;
        }
    }
    free(columns);
    return true;
}

/* ---- 3. image processor ---- */

/* The colors a sensor pixel did not see are the average of its neighbors that did. This is
 * what puts colored dots along edges and fine patterns. */
static void demosaic(const float *raw, int w, int h, int x, int y, float rgb[3])
{
    float sum[3] = { 0, 0, 0 };
    int count[3] = { 0, 0, 0 };
    for (int dy = -1; dy <= 1; dy++) {
        int yy = y + dy;
        if (yy < 0 || yy >= h) continue;
        for (int dx = -1; dx <= 1; dx++) {
            int xx = x + dx;
            if (xx < 0 || xx >= w) continue;
            int color = bayer(xx, yy);
            sum[color] += raw[yy * w + xx];
            count[color]++;
        }
    }
    for (int c = 0; c < 3; c++) rgb[c] = count[c] > 0 ? sum[c] / (float)count[c] : 0;
    rgb[bayer(x, y)] = raw[y * w + x];
}

enum { CURVE = 1024 };

static void tone_curve(const phone_model *m, uint8_t curve[CURVE + 1])
{
    for (int i = 0; i <= CURVE; i++) {
        float v = powf((float)i / CURVE, 1 / 2.2f);
        v = clamp01((v - m->black) / (1 - m->black));
        float s = v * v * (3 - 2 * v);  /* steeper in the middle, flat at both ends */
        curve[i] = to_byte(255 * (v + (s - v) * m->contrast));
    }
}

static void develop(const phone_model *m, const float *raw, int w, int h, uint8_t *rgb)
{
    uint8_t curve[CURVE + 1];
    tone_curve(m, curve);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float c[3];
            demosaic(raw, w, h, x, y, c);
            float grey = 0.3f * c[RED] + 0.6f * c[GREEN] + 0.1f * c[BLUE];
            uint8_t *out = rgb + ((size_t)y * (size_t)w + (size_t)x) * 3;
            for (int k = 0; k < 3; k++) {
                float v = clamp01(grey + (c[k] - grey) * m->saturation);
                out[k] = curve[(int)(v * CURVE)];
            }
        }
    }
}

static int luma_of(const uint8_t *p) { return (p[0] * 77 + p[1] * 151 + p[2] * 28) >> 8; }

/* Averages each pixel with the neighbors that look like it. Edges stay, and with the noise go
 * skin, grass and everything else that is almost flat. */
static bool smear(uint8_t *rgb, int w, int h, int threshold)
{
    if (threshold <= 0) return true;
    size_t count = (size_t)w * (size_t)h;
    uint8_t *copy = malloc(count * 3);
    if (copy == NULL) return false;
    memcpy(copy, rgb, count * 3);
    for (int y = 1; y < h - 1; y++) {
        for (int x = 1; x < w - 1; x++) {
            const uint8_t *center = copy + ((size_t)y * (size_t)w + (size_t)x) * 3;
            int own = luma_of(center), sum[3] = { 0, 0, 0 }, used = 0;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    const uint8_t *p = center + (dy * w + dx) * 3;
                    if (abs(luma_of(p) - own) > threshold) continue;
                    for (int k = 0; k < 3; k++) sum[k] += p[k];
                    used++;
                }
            }
            uint8_t *out = rgb + (center - copy);
            for (int k = 0; k < 3; k++) out[k] = (uint8_t)(sum[k] / used);
        }
    }
    free(copy);
    return true;
}

/* Adds the difference between each pixel and its surroundings. Overdone, as it was. */
static bool sharpen(uint8_t *rgb, int w, int h, float amount)
{
    size_t count = (size_t)w * (size_t)h;
    uint8_t *luma = malloc(count);
    if (luma == NULL) return false;
    for (size_t i = 0; i < count; i++) luma[i] = (uint8_t)luma_of(rgb + i * 3);
    for (int y = 1; y < h - 1; y++) {
        for (int x = 1; x < w - 1; x++) {
            const uint8_t *p = luma + (size_t)y * (size_t)w + x;
            int around = p[-w - 1] + p[-w] + p[-w + 1] + p[-1] + p[1] + p[w - 1] + p[w] + p[w + 1];
            float detail = ((float)*p - (float)around / 8) * amount;
            uint8_t *out = rgb + ((size_t)y * (size_t)w + (size_t)x) * 3;
            for (int k = 0; k < 3; k++) out[k] = to_byte((float)out[k] + detail);
        }
    }
    free(luma);
    return true;
}

/* "Digital zoom": the few pixels in the middle, enlarged. */
static void enlarge(const uint8_t *from, int fw, int fh, uint8_t *to, int w, int h)
{
    for (int y = 0; y < h; y++) {
        float fy = ((float)y + 0.5f) * (float)fh / (float)h - 0.5f;
        fy = fy < 0 ? 0 : fy;
        int y0 = (int)fy, y1 = y0 + 1 < fh ? y0 + 1 : y0;
        float ty = fy - (float)y0;
        for (int x = 0; x < w; x++) {
            float fx = ((float)x + 0.5f) * (float)fw / (float)w - 0.5f;
            fx = fx < 0 ? 0 : fx;
            int x0 = (int)fx, x1 = x0 + 1 < fw ? x0 + 1 : x0;
            float tx = fx - (float)x0;
            for (int k = 0; k < 3; k++) {
                float top = (float)from[(y0 * fw + x0) * 3 + k] * (1 - tx) + (float)from[(y0 * fw + x1) * 3 + k] * tx;
                float bottom = (float)from[(y1 * fw + x0) * 3 + k] * (1 - tx) + (float)from[(y1 * fw + x1) * 3 + k] * tx;
                *to++ = to_byte(top * (1 - ty) + bottom * ty);
            }
        }
    }
}

bool filter_shoot(const phone_model *model, const yuv_image *frame, const shot_settings *shot, int w, int h, picture *out)
{
    *out = (picture){ 0 };
    int zoom = shot->zoom < 1 ? 1 : shot->zoom;
    int sw = w / zoom, sh = h / zoom;
    if (sw < 2 || sh < 2 || frame->width < 2 || frame->height < 2) return false;

    /* The largest part of the upright frame with the shape of the old picture. */
    projector lens = { .frame = frame, .rotation = shot->rotation, .mirror = shot->mirror };
    bool sideways = shot->rotation == 90 || shot->rotation == 270;
    float fw = (float)(sideways ? frame->height : frame->width), fh = (float)(sideways ? frame->width : frame->height);
    float scale = fminf(fw / (float)w, fh / (float)h) / (float)zoom;
    lens.crop_w = scale * (float)w;
    lens.crop_h = scale * (float)h;

    size_t pixels = (size_t)sw * (size_t)sh;
    float *raw = malloc(pixels * sizeof *raw);
    uint8_t *rgb = malloc(pixels * 3);
    bool ok = raw != NULL && rgb != NULL && expose(model, &lens, shot, sw, sh, raw);
    if (ok) {
        develop(model, raw, sw, sh, rgb);
        int threshold = (int)(model->smear * (1 + clamp01(shot->darkness)));
        ok = smear(rgb, sw, sh, threshold) && sharpen(rgb, sw, sh, model->sharpen);
    }
    free(raw);
    if (ok && zoom > 1) {
        uint8_t *large = malloc((size_t)w * (size_t)h * 3);
        if (large != NULL) enlarge(rgb, sw, sh, large, w, h);
        free(rgb);
        rgb = large;
        ok = large != NULL;
    }
    if (!ok) {
        free(rgb);
        return false;
    }
    *out = (picture){ rgb, w, h };
    return true;
}

/* ---- viewfinder and files ---- */

void filter_ghost(picture *now, const picture *before, float amount)
{
    if (now->rgb == NULL || before->rgb == NULL || now->width != before->width || now->height != before->height) return;
    size_t count = (size_t)now->width * (size_t)now->height * 3;
    int keep = (int)(amount * 256);
    for (size_t i = 0; i < count; i++) now->rgb[i] = (uint8_t)((now->rgb[i] * (256 - keep) + before->rgb[i] * keep) >> 8);
}

bool filter_turn(picture *image, int degrees)
{
    if (degrees == 0) return true;
    int w = image->width, h = image->height;
    size_t count = (size_t)w * (size_t)h;
    uint8_t *turned = malloc(count * 3);
    if (turned == NULL) return false;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int tx = x, ty = y, tw = w;
            if (degrees == 90) { tx = h - 1 - y; ty = x; tw = h; }
            else if (degrees == 180) { tx = w - 1 - x; ty = h - 1 - y; }
            else if (degrees == 270) { tx = y; ty = w - 1 - x; tw = h; }
            memcpy(turned + (size_t)(ty * tw + tx) * 3, image->rgb + (size_t)(y * w + x) * 3, 3);
        }
    }
    free(image->rgb);
    image->rgb = turned;
    if (degrees != 180) {
        image->width = h;
        image->height = w;
    }
    return true;
}

void filter_lcd(picture *image, const phone_model *model)
{
    static const uint8_t order[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    uint8_t *p = image->rgb;
    for (int y = 0; y < image->height; y++) {
        for (int x = 0; x < image->width; x++) {
            int threshold = order[y & 3][x & 3] * 2 + 1;  /* of 32 */
            for (int k = 0; k < 3; k++, p++) {
                int top = model->lcd_levels[k] - 1;
                int step = (*p * top * 32 / 255 + threshold) / 32;
                *p = (uint8_t)((step > top ? top : step) * 255 / top);
            }
        }
    }
}

typedef struct {
    uint8_t *data;
    size_t size, capacity;
    bool failed;
} byte_buffer;

static void append_bytes(void *context, void *data, int size)
{
    byte_buffer *b = context;
    if (b->failed) return;
    if (b->size + (size_t)size > b->capacity) {
        size_t capacity = (b->size + (size_t)size) * 2;
        uint8_t *grown = realloc(b->data, capacity);
        if (grown == NULL) {
            b->failed = true;
            return;
        }
        b->data = grown;
        b->capacity = capacity;
    }
    memcpy(b->data + b->size, data, (size_t)size);
    b->size += (size_t)size;
}

bool jpeg_encode(const picture *image, int quality, uint8_t **data, size_t *size)
{
    byte_buffer b = { 0 };
    *data = NULL;
    *size = 0;
    int written = stbi_write_jpg_to_func(append_bytes, &b, image->width, image->height, 3, image->rgb, quality);
    if (written == 0 || b.failed || b.size == 0) {
        free(b.data);
        return false;
    }
    *data = b.data;
    *size = b.size;
    return true;
}

bool jpeg_decode(const uint8_t *data, size_t size, picture *out)
{
    int channels = 0;
    *out = (picture){ 0 };
    if (size > INT32_MAX) return false;
    out->rgb = stbi_load_from_memory(data, (int)size, &out->width, &out->height, &channels, 3);
    return out->rgb != NULL;
}

void picture_free(picture *image)
{
    free(image->rgb);  /* stb_image allocates with malloc() too */
    *image = (picture){ 0 };
}
