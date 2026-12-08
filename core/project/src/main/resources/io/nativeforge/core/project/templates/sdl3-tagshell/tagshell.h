/*
 * TAGSHELL: what the files of this program share.
 *
 *   main.c   the screens (READ, WRITE, MEM, TASKS, LOG), dialogs and the event loop
 *   gfx.c    drawing: text, icons, buttons, and the effects (rain, scanlines, glitch, radar)
 *   sound.c  sound effects, synthesized on the fly: no sound files
 *   ndef.c   NDEF records: building them from fields and decoding what a tag holds
 *   image.c  small images for tags: dithering, a tiny PNG encoder, decoding with stb_image
 *   tag.c    talking to tags: the tag thread, jobs (write, erase, lock, password...), the
 *            Android side through JNI, and a virtual NTAG215 for phones without NFC
 *   ecc.c    NXP originality signature check (ECDSA on secp128r1)
 */
#ifndef TAGSHELL_H
#define TAGSHELL_H

#include <SDL3/SDL.h>

#define APP_NAME "TAGSHELL"
#define APP_VERSION "1.0"

/* ================================================================ records (ndef.c) */

enum {
    REC_TEXT,
    REC_URL,
    REC_PHONE,
    REC_EMAIL,
    REC_SMS,
    REC_GEO,
    REC_WIFI,
    REC_CONTACT,
    REC_APP,
    REC_IMAGE,
    REC_MIME,
    REC_BLUETOOTH,
    REC_RAW, /* anything else, kept byte for byte */
    REC_KIND_COUNT
};

/* Wi-Fi security choices (REC_WIFI option). */
enum { WIFI_OPEN, WIFI_WPA2, WIFI_WPA_WPA2, WIFI_COUNT };

/* Image colours (Art.palette). */
enum { PALETTE_PHOSPHOR, PALETTE_MONO, PALETTE_AMBER, PALETTE_CYAN, PALETTE_COUNT };

#define FIELDS 4
#define FIELD_SIZE 200
#define RECORD_RAW_MAX 4096
#define ART_MAX 64
#define MAX_RECORDS 12
#define NDEF_MAX 8192

/* A small picture made of palette indexes: 1 bit (2 colours) or 2 bits (4 colours) per pixel. */
typedef struct {
    int width, height;
    int depth;
    int palette;
    Uint8 pixels[ART_MAX * ART_MAX];
} Art;

typedef struct {
    int kind;
    char field[FIELDS][FIELD_SIZE]; /* meaning per kind: see record_field_label() */
    int option;                     /* REC_WIFI: WIFI_* */
    Art art;                        /* REC_IMAGE made or edited here */
    /* The record as it came from a tag. Written back unchanged until it is edited. */
    bool keep_raw;
    Uint8 tnf;
    char type[64];
    Uint8 raw[RECORD_RAW_MAX];
    int raw_length;
} Record;

void record_init(Record *record, int kind);
const char *record_kind_name(int kind);
const char *record_kind_hint(int kind);
int record_field_count(int kind);
const char *record_field_label(int kind, int field);
int record_field_input(int kind, int field); /* an SDL_TextInputType */
const char *const *record_option_names(int kind, int *count);
/* Encoded size of the payload, or -1 if it does not fit. */
int record_payload(const Record *record, Uint8 *tnf, char *type, size_t type_size, Uint8 *out, int max);
/* "Text : 27 bytes" and a one-line preview. */
void record_summary(const Record *record, char *title, size_t title_size, char *detail, size_t detail_size);
/* Several lines describing the record, for the details dialog. */
void record_details(const Record *record, char *out, size_t size);
/* Something SDL_OpenURL() can open (https:, tel:, mailto:, geo:...), or false. */
bool record_link(const Record *record, char *out, size_t size);
/* Text for the clipboard. */
void record_text(const Record *record, char *out, size_t size);
/* Checks the fields; false with a reason in error. */
bool record_validate(const Record *record, char *error, size_t size);
int record_icon(int kind);

/* The whole NDEF message. An empty list gives the empty record (D0 00 00). */
int ndef_encode(const Record *records, int count, Uint8 *out, int max);
/* Splits a message into records; returns how many (at most max), or -1 if it is malformed. */
int ndef_decode(const Uint8 *message, int length, Record *out, int max);

/* ================================================================ images (image.c) */

Uint32 art_color(int palette, int depth, int index); /* 0xRRGGBB */
void art_clear(Art *art, int width, int height, int depth, int palette);
/* Scales an RGBA picture into art (its size, depth and palette already set), with dithering. */
void art_from_rgba(Art *art, const Uint8 *rgba, int width, int height, bool dither, float contrast);
/* A PNG of the art (indexed colour, deflate). Returns its length, or -1. */
int art_encode_png(const Art *art, Uint8 *out, int max);
/* Any PNG, JPEG, GIF or BMP into RGBA (free with image_free), or NULL. */
Uint8 *image_decode(const Uint8 *bytes, int length, int *width, int *height);
void image_free(Uint8 *pixels);
/* A record's picture as art, for editing a picture read from a tag. */
bool art_from_bytes(Art *art, const Uint8 *bytes, int length);

/* ================================================================ sound (sound.c) */

enum {
    SFX_KEY,     /* a key on the keyboard */
    SFX_CLICK,   /* a button */
    SFX_TAB,     /* switching screens */
    SFX_PING,    /* sonar while waiting for a tag */
    SFX_DETECT,  /* a tag arrived */
    SFX_DATA,    /* bytes going to or coming from the tag */
    SFX_OK,      /* done */
    SFX_FAIL,    /* failed */
    SFX_ALARM,   /* holding a dangerous button */
    SFX_ARM,     /* a job is waiting for a tag */
    SFX_BOOT,    /* start-up chord */
    SFX_TYPE,    /* a typed character on screen */
    SFX_DENIED,  /* not allowed */
    SFX_COUNT
};

void sound_init(void);
void sound_quit(void);
void sound_enable(bool on);
bool sound_enabled(void);
void sfx(int effect);

/* ================================================================ tags (tag.c) */

/* What NfcReader.status() returns, plus one for when the host has no NfcReader. */
enum { NFC_UNSUPPORTED, NFC_DISABLED, NFC_ENABLED, NFC_NO_PERMISSION, NFC_NO_HOST };

enum {
    JOB_NONE,
    JOB_WRITE,           /* write job.ndef, optionally then make the tag read-only */
    JOB_ERASE,           /* write an empty NDEF message */
    JOB_FORMAT,          /* turn a blank tag into an NDEF tag */
    JOB_LOCK,            /* make it read-only, forever */
    JOB_SET_PASSWORD,    /* NTAG21x / Ultralight EV1 */
    JOB_REMOVE_PASSWORD,
    JOB_UNLOCK_READ,     /* read a tag that a password protects */
    JOB_WRITE_PAGE,      /* one page of a Type 2 tag, from the memory view */
    JOB_RAW,             /* any command, typed in hex */
    JOB_COPY_SOURCE,     /* read a tag to copy its NDEF message */
    JOB_KIND_COUNT
};

/* Technologies Android may report for a tag. */
enum {
    TECH_NFCA, TECH_NFCB, TECH_NFCF, TECH_NFCV, TECH_ISODEP, TECH_NDEF, TECH_FORMATABLE,
    TECH_CLASSIC, TECH_ULTRALIGHT, TECH_BARCODE, TECH_COUNT
};

/* RAW command: which technology carries it. */
enum { RAW_AUTO, RAW_NFCA, RAW_ISODEP, RAW_NFCV, RAW_NFCB, RAW_NFCF, RAW_COUNT };

typedef struct {
    int kind;
    Uint8 ndef[NDEF_MAX];
    int ndef_length;
    bool lock_after;       /* JOB_WRITE: make read-only once written */
    bool repeat;           /* stay ready for the next tag (batch writing, copies) */
    bool has_password;     /* authenticate first (Type 2) */
    Uint8 password[4];
    Uint8 new_password[4]; /* JOB_SET_PASSWORD */
    Uint8 pack[2];
    bool protect_reads;    /* JOB_SET_PASSWORD: the password also guards reading */
    int page;              /* JOB_WRITE_PAGE */
    Uint8 page_data[4];
    Uint8 raw[256];        /* JOB_RAW */
    int raw_length;
    int raw_tech;
} Job;

enum { STATE_IDLE, STATE_ARMED, STATE_RUNNING, STATE_DONE };

/* Memory map regions of a Type 2 tag, for colours in the memory view. */
enum { REGION_UID, REGION_LOCK, REGION_CC, REGION_DATA, REGION_DYNLOCK, REGION_CONFIG, REGION_SECRET, REGION_UNREAD, REGION_COUNT };
enum { MEM_NONE, MEM_TYPE2, MEM_CLASSIC, MEM_NFCV };

#define INFO_ROWS 36
#define MEM_MAX 4096

typedef struct {
    int icon;
    char key[32];
    char value[200];
    Uint8 ink;
} InfoRow;

/* Everything learnt about the last tag. */
typedef struct {
    int serial; /* counts tags read: 0 = none yet */
    bool is_virtual;
    char uid[40];
    Uint8 uid_bytes[10];
    int uid_length;
    char chip[64];
    bool techs[TECH_COUNT];
    InfoRow rows[INFO_ROWS];
    int row_count;
    Record records[MAX_RECORDS];
    int record_count;
    bool has_ndef;
    Uint8 ndef[NDEF_MAX];
    int ndef_length;
    int ndef_capacity; /* bytes an NDEF message may use, 0 if unknown */
    bool writable;
    bool protected_by_password;
    /* Raw memory, for the MEM screen. */
    int memory_kind;
    Uint8 memory[MEM_MAX];
    int memory_units;  /* pages (Type 2, 4 bytes) or blocks (16 or 4 bytes) read */
    int unit_size;
    int total_units;
    Uint8 region[MEM_MAX / 4];
    int user_first, user_last; /* Type 2 pages a page write may touch */
    /* Payment cards: the row that shows the card number masked, and the number in full. */
    int card_row;              /* -1 when there is none */
    char card_number[32];
    char card_masked[32];
} TagInfo;

/* One line of the trace in the LOG screen. */
enum { INK_TEXT, INK_DIM, INK_KEY, INK_HEAD, INK_OK, INK_WARN, INK_ERR, INK_TX, INK_RX, INK_ADDR, INK_ACCENT, INK_COUNT };
typedef struct {
    Uint8 ink;
    char key[8];
    char text[120];
    Uint64 time;
} LogLine;

#define LOG_LINES 800

/* The tag thread and the screen share this: hold `lock` to touch it. */
typedef struct {
    SDL_Mutex *lock;
    TagInfo info;
    /* the job */
    Job job;
    int state;
    float progress;    /* 0..1 while running */
    char step[96];     /* what it is doing now */
    bool ok;           /* STATE_DONE: the result */
    char result[160];
    int done_count;    /* jobs finished: the screen plays a sound when it changes */
    int done_kind;
    int running_kind;  /* STATE_RUNNING: the job, or JOB_NONE for a plain read */
    int repeat_count;  /* tags written in repeat mode */
    /* copy buffer */
    Uint8 copy[NDEF_MAX];
    int copy_length;
    /* virtual tag */
    bool virtual_mode;
    bool virtual_tap;  /* the screen asks: "hold" the virtual tag to the phone */
    bool virtual_present;
    /* trace */
    LogLine log[LOG_LINES];
    int log_first, log_count;
    int log_total;
    /* counters for the status line */
    int commands;
    int bytes_sent, bytes_received;
} Shared;

extern Shared shared;

/* ---------------------------------------------------------------- payment cards (emv.c) */

/* Sends one APDU and returns the answer's length with its two status bytes, or -1 when the card is gone. */
typedef int (*EmvSend)(void *user, const Uint8 *command, int length, Uint8 *answer, int max);

#define EMV_APPS 4
#define EMV_LOG 10

typedef struct {
    char label[40];  /* "VISA DEBITO", from the card */
    char aid[40];    /* hex */
    Uint8 aid_bytes[16];
    int aid_length;
} EmvApp;

typedef struct {
    bool answered;           /* a payment application was found */
    EmvApp apps[EMV_APPS];
    int app_count;
    int chosen;              /* the application read */
    char brand[24];          /* from the AID: "Visa", "Mastercard"... or the card's label */
    char pan[24];            /* digits only */
    char expiry[8];          /* "YYMM" */
    char effective[8];       /* "YYMM" */
    char name[32];           /* cardholder, often empty on contactless */
    int country;             /* ISO 3166 numeric, -1 if unknown */
    int pin_tries;           /* -1 if the card does not tell */
    int atc;                 /* transactions made, -1 if unknown */
    int log_offered;         /* records in the card's transaction log, -1 = no log */
    char log[EMV_LOG][96];
    int log_count;
    char note[96];           /* why something is missing */
} EmvCard;

/* Reads a contactless payment card: PPSE, then the first application. Only public data:
 * a card never gives its PIN, CVV or keys, and a copy of this data cannot pay. */
bool emv_read(EmvSend send, void *user, EmvCard *card);
const char *emv_country(int code);
void emv_group_pan(const char *pan, bool masked, char *out, size_t size);

void tag_init(void);   /* finds the host's NfcReader and starts the tag thread */
void tag_quit(void);
int tag_status(void);  /* NFC_*, cheap */
int tag_restart(void); /* reader mode again, e.g. after NFC was switched on */
void tag_open_settings(void);
void tag_submit(const Job *job); /* arms a job: it runs on the next tag (or the one still held) */
void tag_cancel(void);
void tag_virtual_reset(void);
const char *job_name(int kind);
const char *tech_name(int tech);
const char *region_name(int region);

void trace(Uint8 ink, const char *key, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(3);
void trace_bytes(Uint8 ink, const char *key, const Uint8 *bytes, int length, const char *note);
const char *hex_string(const Uint8 *bytes, int length, char separator, char *out, size_t size);
/* "04 A1 FF" or "04a1ff" into bytes; returns how many, or -1 on a bad character. */
int parse_hex(const char *text, Uint8 *out, int max);

/* ================================================================ ecc.c */

/* Which NXP key signed this UID ("NTAG21x", "Ultralight EV1"), or NULL. */
const char *signature_check(const Uint8 *uid, int uid_length, const Uint8 signature[32]);

/* ================================================================ icons (gfx.c) */

enum {
    ICON_TAG, ICON_CHIP, ICON_KEY, ICON_LOCK, ICON_UNLOCK, ICON_SIGN, ICON_MEMORY, ICON_FORMAT,
    ICON_SIZE, ICON_PEN, ICON_EYE, ICON_LINK, ICON_TEXT, ICON_PHONE, ICON_MAIL, ICON_SMS,
    ICON_GEO, ICON_WIFI, ICON_CONTACT, ICON_APP, ICON_IMAGE, ICON_MIME, ICON_BLUETOOTH, ICON_RAW,
    ICON_TRASH, ICON_COPY, ICON_SHIELD, ICON_TERMINAL, ICON_SOUND, ICON_MUTE, ICON_PLUS, ICON_GEAR,
    ICON_PLAY, ICON_UP, ICON_DOWN, ICON_WARN, ICON_CHECK, ICON_CROSS, ICON_RADAR, ICON_GHOST,
    ICON_INFO, ICON_BOLT, ICON_CARD, ICON_COUNT
};

/* ================================================================ drawing (gfx.c) */

/* Colours, 0xRRGGBB. */
#define COL_BG 0x040906
#define COL_PANEL 0x0a1810
#define COL_PANEL2 0x0f2418
#define COL_GREEN 0x39ff7a
#define COL_DIM 0x2c7444
#define COL_FAINT 0x163a24
#define COL_TEXT 0xb8ffd0
#define COL_WHITE 0xeafff0
#define COL_AMBER 0xffb347
#define COL_RED 0xff4d5e
#define COL_CYAN 0x5ce1ff
#define COL_VIOLET 0xc59bff

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    float w, h;      /* pixels */
    SDL_FRect safe;  /* not under a notch or the system bars */
    float unit;      /* 1/360 of the short side, which counts as at most 480 dp on a tablet */
    int zoom;        /* text: SDL's 8x8 debug font times this, so it stays sharp */
    int zoom_small;
    int zoom_offset; /* the A-/A+ setting */
    Uint64 now;      /* ms */
    float dt;        /* seconds since the last frame */
    bool effects;    /* rain, scanlines, glitches */
    Uint64 glitch_until;
    SDL_Texture *target, *icons, *scanlines;
} Gfx;

extern Gfx g;

void gfx_init(SDL_Window *window, SDL_Renderer *renderer);
void gfx_layout(void);
void gfx_quit(void);
void gfx_begin(void);
void gfx_end(void);
void glitch(int ms);
Uint32 ink_color(Uint8 ink);
void set_color(Uint32 rgb, Uint8 alpha);
void set_clip(const SDL_Rect *rect); /* NULL: no clipping */
void fill_rect(SDL_FRect r, Uint32 rgb, Uint8 alpha);
void outline(SDL_FRect r, Uint32 rgb, Uint8 alpha);
void brackets(SDL_FRect r, float size, Uint32 rgb, Uint8 alpha);
void draw_line(float x1, float y1, float x2, float y2, Uint32 rgb, Uint8 alpha);
void draw_circle(float cx, float cy, float radius, Uint32 rgb, Uint8 alpha);
float char_w(int zoom);
int utf8_length(const char *text);
float text_width(const char *text, int zoom);
float draw_text(float x, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text);
/* Draws at most max_chars characters, ending in "~" when cut. */
float draw_text_fit(float x, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text, int max_chars);
void draw_text_center(float cx, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text);
/* Random characters that settle into the text from left to right as progress goes 0..1. */
void draw_scramble(float x, float y, int zoom, Uint32 rgb, const char *text, float progress, int max_chars);
/* Text with a red/cyan split and jitter now and then. */
void draw_glitch_text(float x, float y, int zoom, Uint32 rgb, const char *text);
/* Lines of at most `columns` characters, breaking at spaces; returns the number of lines. */
int draw_wrapped(float x, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text, int columns, float line_height, bool draw);
void draw_icon(int icon, float x, float y, float size, Uint32 rgb, Uint8 alpha);
void draw_radar(float cx, float cy, float radius, Uint32 rgb);
void draw_rain(void);
void draw_art(const Art *art, SDL_FRect box, bool grid);
float ease_out(float t);

#endif
