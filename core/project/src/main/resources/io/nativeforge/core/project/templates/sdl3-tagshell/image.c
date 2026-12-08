/*
 * Small images for tags.
 *
 * An NTAG215 holds 504 bytes and an NTAG216 888, so a picture for a tag must be tiny: up to
 * 64x64 pixels with 2 or 4 colours. It is written as a real PNG (MIME type image/png), so other
 * apps can show it too, made here by hand to keep it small:
 *
 *   - indexed colour with 1 or 2 bits per pixel and a palette of 2 or 4 colours;
 *   - zlib data compressed with deflate, fixed Huffman codes and a simple LZ77 search.
 *
 * Pictures come in through stb_image (PNG, JPEG, GIF, BMP), are scaled down with a box filter
 * and dithered with Atkinson's error diffusion, the look of early Macintosh screens.
 */
/* stb first: its parameter names would shadow this program's globals. */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_NO_LINEAR /* no float conversions: no libm needed */
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 8192 /* a phone photo fits; a hostile file cannot ask for gigabytes */
#include <stb_image.h>

#include "tagshell.h"

/* ---------------------------------------------------------------- colours */

static const Uint32 palettes[PALETTE_COUNT][4] = {
    [PALETTE_PHOSPHOR] = {0x03100a, 0x0f5a26, 0x22b04a, 0x6dff96},
    [PALETTE_MONO] = {0x000000, 0x555555, 0xaaaaaa, 0xffffff},
    [PALETTE_AMBER] = {0x140900, 0x6b3a00, 0xc77700, 0xffc040},
    [PALETTE_CYAN] = {0x00121c, 0x075a78, 0x14a8d8, 0x7ff0ff},
};

Uint32 art_color(int palette, int depth, int index)
{
    palette = SDL_clamp(palette, 0, PALETTE_COUNT - 1);
    if (depth == 1) return palettes[palette][index ? 3 : 0];
    return palettes[palette][SDL_clamp(index, 0, 3)];
}

void art_clear(Art *art, int width, int height, int depth, int palette)
{
    art->width = SDL_clamp(width, 4, ART_MAX);
    art->height = SDL_clamp(height, 4, ART_MAX);
    art->depth = depth == 2 ? 2 : 1;
    art->palette = palette;
    SDL_memset(art->pixels, 0, sizeof art->pixels);
}

/* ---------------------------------------------------------------- RGBA -> art */

void art_from_rgba(Art *art, const Uint8 *rgba, int width, int height, bool dither, float contrast)
{
    int w = art->width, h = art->height;
    static float light[ART_MAX * ART_MAX];
    /* Box filter: each art pixel is the average of the source pixels it covers, over black. */
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int x0 = x * width / w, x1 = SDL_max(x0 + 1, (x + 1) * width / w);
            int y0 = y * height / h, y1 = SDL_max(y0 + 1, (y + 1) * height / h);
            double sum = 0;
            int count = 0;
            for (int sy = y0; sy < y1 && sy < height; sy++) {
                for (int sx = x0; sx < x1 && sx < width; sx++) {
                    const Uint8 *p = rgba + ((size_t)sy * (size_t)width + (size_t)sx) * 4;
                    double luma = (0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]) / 255.0;
                    sum += luma * p[3] / 255.0;
                    count++;
                }
            }
            float v = count ? (float)(sum / count) : 0;
            v = (v - 0.5f) * contrast + 0.5f;
            light[y * w + x] = SDL_clamp(v, 0.0f, 1.0f);
        }
    }
    int levels = 1 << art->depth;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float v = SDL_clamp(light[y * w + x], 0.0f, 1.0f);
            int index = (int)SDL_roundf(v * (float)(levels - 1));
            art->pixels[y * w + x] = (Uint8)index;
            if (!dither) continue;
            /* Atkinson: 1/8 of the error to six neighbours (only 3/4 is spread: crisper, more contrast). */
            float error = (v - (float)index / (float)(levels - 1)) / 8.0f;
            static const int spread[6][2] = {{1, 0}, {2, 0}, {-1, 1}, {0, 1}, {1, 1}, {0, 2}};
            for (int i = 0; i < 6; i++) {
                int nx = x + spread[i][0], ny = y + spread[i][1];
                if (nx >= 0 && nx < w && ny < h) light[ny * w + nx] += error;
            }
        }
    }
}

Uint8 *image_decode(const Uint8 *bytes, int length, int *width, int *height)
{
    int channels = 0;
    if (bytes == NULL || length <= 0) return NULL;
    return stbi_load_from_memory(bytes, length, width, height, &channels, 4);
}

void image_free(Uint8 *pixels)
{
    if (pixels) stbi_image_free(pixels);
}

bool art_from_bytes(Art *art, const Uint8 *bytes, int length)
{
    int w = 0, h = 0;
    Uint8 *rgba = image_decode(bytes, length, &w, &h);
    if (rgba == NULL) return false;
    float scale = SDL_min(1.0f, (float)ART_MAX / (float)SDL_max(w, h));
    art_clear(art, SDL_max(4, (int)(w * scale)), SDL_max(4, (int)(h * scale)), 2, PALETTE_PHOSPHOR);
    art_from_rgba(art, rgba, w, h, scale < 1.0f, 1.0f);
    image_free(rgba);
    return true;
}

/* ---------------------------------------------------------------- PNG writer */

typedef struct {
    Uint8 *data;
    int length, max;
    bool overflow;
    Uint32 bits; /* deflate bit writer: pending bits, least significant first */
    int bit_count;
} Out;

static void out_byte(Out *o, Uint8 b)
{
    if (o->length >= o->max) {
        o->overflow = true;
        return;
    }
    o->data[o->length++] = b;
}

static void out_u32(Out *o, Uint32 v)
{
    out_byte(o, (Uint8)(v >> 24));
    out_byte(o, (Uint8)(v >> 16));
    out_byte(o, (Uint8)(v >> 8));
    out_byte(o, (Uint8)v);
}

static Uint32 crc_table[256];

static Uint32 crc32(Uint32 crc, const Uint8 *p, int n)
{
    if (crc_table[1] == 0) {
        for (Uint32 i = 0; i < 256; i++) {
            Uint32 c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            crc_table[i] = c;
        }
    }
    crc = ~crc;
    for (int i = 0; i < n; i++) crc = crc_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* Starts a chunk: its length is patched in by chunk_end(). */
static int chunk_begin(Out *o, const char *name)
{
    int start = o->length;
    out_u32(o, 0);
    for (int i = 0; i < 4; i++) out_byte(o, (Uint8)name[i]);
    return start;
}

static void chunk_end(Out *o, int start)
{
    if (o->overflow) return;
    Uint32 length = (Uint32)(o->length - start - 8);
    o->data[start] = (Uint8)(length >> 24);
    o->data[start + 1] = (Uint8)(length >> 16);
    o->data[start + 2] = (Uint8)(length >> 8);
    o->data[start + 3] = (Uint8)length;
    out_u32(o, crc32(0, o->data + start + 4, (int)length + 4));
}

static void put_bits(Out *o, Uint32 value, int count)
{
    o->bits |= value << o->bit_count;
    o->bit_count += count;
    while (o->bit_count >= 8) {
        out_byte(o, (Uint8)o->bits);
        o->bits >>= 8;
        o->bit_count -= 8;
    }
}

/* Huffman codes go most significant bit first. */
static void put_code(Out *o, Uint32 code, int length)
{
    Uint32 reversed = 0;
    for (int i = 0; i < length; i++) reversed |= ((code >> i) & 1) << (length - 1 - i);
    put_bits(o, reversed, length);
}

/* The fixed literal/length code of deflate (RFC 1951, 3.2.6). */
static void put_symbol(Out *o, int symbol)
{
    if (symbol < 144) put_code(o, 0x30 + (Uint32)symbol, 8);
    else if (symbol < 256) put_code(o, 0x190 + (Uint32)(symbol - 144), 9);
    else if (symbol < 280) put_code(o, (Uint32)(symbol - 256), 7);
    else put_code(o, 0xC0 + (Uint32)(symbol - 280), 8);
}

static const int length_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const int length_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const int distance_base[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const int distance_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static void put_match(Out *o, int length, int distance)
{
    int i = 28;
    while (length_base[i] > length) i--;
    put_symbol(o, 257 + i);
    put_bits(o, (Uint32)(length - length_base[i]), length_extra[i]);
    int d = 29;
    while (distance_base[d] > distance) d--;
    put_code(o, (Uint32)d, 5);
    put_bits(o, (Uint32)(distance - distance_base[d]), distance_extra[d]);
}

/* One final block with fixed codes; a brute force LZ77 search is fast enough for 1 KB. */
static void deflate(Out *o, const Uint8 *data, int n)
{
    put_bits(o, 1, 1); /* BFINAL */
    put_bits(o, 1, 2); /* BTYPE = 01, fixed Huffman */
    for (int i = 0; i < n;) {
        int best = 0, best_distance = 0;
        for (int start = SDL_max(0, i - 4096); start < i; start++) {
            int length = 0;
            while (length < 258 && i + length < n && data[start + length] == data[i + length]) length++;
            if (length >= best) { /* ">=": prefer the nearest, shorter distances cost fewer bits */
                best = length;
                best_distance = i - start;
            }
        }
        if (best >= 3) {
            put_match(o, best, best_distance);
            i += best;
        } else {
            put_symbol(o, data[i]);
            i++;
        }
    }
    put_symbol(o, 256); /* end of block */
    if (o->bit_count > 0) put_bits(o, 0, 8 - o->bit_count);
}

int art_encode_png(const Art *art, Uint8 *out, int max)
{
    Out o = {out, 0, max, false, 0, 0};
    static const Uint8 signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    for (int i = 0; i < 8; i++) out_byte(&o, signature[i]);

    int start = chunk_begin(&o, "IHDR");
    out_u32(&o, (Uint32)art->width);
    out_u32(&o, (Uint32)art->height);
    out_byte(&o, (Uint8)art->depth); /* bits per pixel */
    out_byte(&o, 3);                 /* colour type: indexed */
    out_byte(&o, 0);                 /* deflate */
    out_byte(&o, 0);                 /* adaptive filtering */
    out_byte(&o, 0);                 /* not interlaced */
    chunk_end(&o, start);

    start = chunk_begin(&o, "PLTE");
    for (int i = 0; i < (1 << art->depth); i++) {
        Uint32 rgb = art_color(art->palette, art->depth, i);
        out_byte(&o, (Uint8)(rgb >> 16));
        out_byte(&o, (Uint8)(rgb >> 8));
        out_byte(&o, (Uint8)rgb);
    }
    chunk_end(&o, start);

    /* The pixels, packed most significant bits first, each row after a filter byte (0 = none). */
    static Uint8 raw[ART_MAX * (1 + ART_MAX / 4)];
    int row_bytes = (art->width * art->depth + 7) / 8, n = 0;
    for (int y = 0; y < art->height; y++) {
        raw[n++] = 0;
        SDL_memset(raw + n, 0, (size_t)row_bytes);
        for (int x = 0; x < art->width; x++) {
            int bit = x * art->depth;
            raw[n + bit / 8] |= (Uint8)((art->pixels[y * art->width + x] & ((1 << art->depth) - 1)) << (8 - art->depth - bit % 8));
        }
        n += row_bytes;
    }

    start = chunk_begin(&o, "IDAT");
    out_byte(&o, 0x78); /* zlib: deflate, 32 KB window */
    out_byte(&o, 0x01); /* no dictionary, fastest; (0x78 << 8 | 0x01) is a multiple of 31 */
    deflate(&o, raw, n);
    Uint32 a = 1, b = 0; /* Adler-32 of the uncompressed data */
    for (int i = 0; i < n; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    out_u32(&o, b << 16 | a);
    chunk_end(&o, start);

    start = chunk_begin(&o, "IEND");
    chunk_end(&o, start);
    return o.overflow ? -1 : o.length;
}
