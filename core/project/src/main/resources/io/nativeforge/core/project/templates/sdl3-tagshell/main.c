#include "tagshell.h"

#include <SDL3/SDL_main.h>

/*
 * TAGSHELL: an NFC toolkit with a terminal look.
 *
 *   READ   hold a tag to the phone: type, technologies, serial number, ATQA/SAK, NXP originality
 *          signature, password protection, memory, NDEF size, writable, and every record
 *          (open a link, see its bytes, copy it, edit it in WRITE).
 *   WRITE  build a list of records (text, URL, phone, e-mail, SMS, location, Wi-Fi, contact,
 *          app, image, custom MIME, Bluetooth), then write them; batch mode writes many tags,
 *          and the tag can be locked after writing.
 *   MEM    the raw memory map with its regions coloured; tap a user page to edit its 4 bytes.
 *   TASKS  copy, erase, format, lock read-only, set/remove a password, unlock and read, raw
 *          commands in hex, a virtual tag for phones without NFC, and the settings.
 *   LOG    every command sent to the tag (>>) and every answer (<<), as a live trace.
 *
 * Irreversible actions (lock read-only, set a password, lock after writing) need a button held
 * down for a few seconds. Tags are handled on a thread of their own (tag.c).
 */

/* ================================================================ state */

enum { TAB_READ, TAB_WRITE, TAB_MEM, TAB_TASKS, TAB_LOG, TAB_COUNT };
static const char *const tab_names[TAB_COUNT] = {"READ", "WRITE", "MEM", "TASKS", "LOG"};

enum { OV_NONE, OV_MENU, OV_FORM, OV_PICKER, OV_CONFIRM, OV_DETAILS, OV_IMAGE };

/* What a tap on a hit region does. */
enum {
    A_NONE, A_BLOCK, A_TAB, A_SOUND, A_VIRTUAL_TAP, A_NFC_SETTINGS, A_USE_VIRTUAL,
    A_ROW, A_RECORD, A_LOAD_TO_WRITE, A_COPY_UID,
    A_ADD, A_OPTIONS, A_WRITE, A_ITEM, A_TOGGLE_LOCK, A_TOGGLE_BATCH,
    A_MEM_VIEW, A_PAGE,
    A_TASK,
    A_LOG_CLEAR, A_LOG_COPY,
    A_MENU_ITEM, A_CLOSE_OVERLAY,
    A_FIELD, A_FORM_OK, A_FORM_PASTE, A_CHOICE,
    A_PICK,
    A_HOLD,
    A_DETAILS_COPY,
    A_JOB_CANCEL, A_JOB_CLOSE,
    A_ART_TOOL, A_ART_COLOR, A_ART_SIZE, A_ART_DEPTH, A_ART_PALETTE, A_ART_INVERT, A_ART_CLEAR,
    A_ART_IMPORT, A_ART_DITHER, A_ART_CONTRAST, A_ART_SAVE,
    A_BOOT_SKIP,
};

typedef struct {
    SDL_FRect r;
    int action, arg;
} Hit;

#define HITS 400

/* Menus */
enum { MENU_ROW, MENU_RECORD, MENU_OPTIONS, MENU_ITEM, MENU_ERASE, MENU_VIRTUAL_RESET };
enum { M_COPY, M_REVEAL, M_OPEN, M_DETAILS, M_EDIT, M_EDIT_ALL, M_UP, M_DOWN, M_DUPLICATE, M_DELETE, M_LOAD, M_CLEAR, M_PASSWORD, M_NO_PASSWORD, M_YES, M_CANCEL };

typedef struct {
    int code, icon;
    char label[64];
    Uint32 color;
} MenuItem;

/* Forms */
enum { FORM_RECORD, FORM_SET_PASSWORD, FORM_PASSWORD, FORM_RAW, FORM_PAGE, FORM_WRITE_PASSWORD };
enum { F_TEXT, F_CHOICE, F_TOGGLE };

typedef struct {
    int type;
    char label[48];
    char *text;
    size_t size;
    int input; /* SDL_TextInputType */
    int *choice;
    const char *const *choices;
    int choice_count;
    bool *toggle;
} Field;

/* Tasks */
enum { T_COPY, T_ERASE, T_FORMAT, T_LOCK, T_SET_PASSWORD, T_REMOVE_PASSWORD, T_UNLOCK, T_RAW, T_VIRTUAL, T_VIRTUAL_RESET,
       T_SOUND, T_EFFECTS, T_TEXT_SMALLER, T_TEXT_BIGGER, T_NFC_SETTINGS, T_COUNT };

static const struct {
    int icon;
    const char *title, *hint;
    Uint32 color;
    int section;
} tasks[T_COUNT] = {
    [T_COPY] = {ICON_COPY, "Copy tag", "read one tag, write its NDEF to others", COL_GREEN, 0},
    [T_ERASE] = {ICON_TRASH, "Erase tag", "write an empty NDEF message", COL_AMBER, 0},
    [T_FORMAT] = {ICON_FORMAT, "Format tag", "prepare a blank tag for NDEF", COL_GREEN, 0},
    [T_LOCK] = {ICON_LOCK, "Lock tag (read-only)", "PERMANENT: nobody can write it again", COL_RED, 0},
    [T_SET_PASSWORD] = {ICON_KEY, "Set password", "NTAG21x / Ultralight EV1: guard writes or reads", COL_RED, 0},
    [T_REMOVE_PASSWORD] = {ICON_UNLOCK, "Remove password", "needs the current password", COL_AMBER, 0},
    [T_UNLOCK] = {ICON_EYE, "Unlock + read", "read a tag that a password protects", COL_GREEN, 0},
    [T_RAW] = {ICON_TERMINAL, "Raw command", "send any bytes in hex, see the answer", COL_CYAN, 0},
    [T_VIRTUAL] = {ICON_GHOST, "Virtual tag", "an NTAG215 simulated in memory", COL_VIOLET, 1},
    [T_VIRTUAL_RESET] = {ICON_BOLT, "Reset virtual tag", "back to a blank, unlocked tag", COL_VIOLET, 1},
    [T_SOUND] = {ICON_SOUND, "Sound effects", "", COL_GREEN, 2},
    [T_EFFECTS] = {ICON_RADAR, "Screen effects", "rain, scanlines, glitches", COL_GREEN, 2},
    [T_TEXT_SMALLER] = {ICON_DOWN, "Text smaller", "", COL_GREEN, 2},
    [T_TEXT_BIGGER] = {ICON_UP, "Text bigger", "", COL_GREEN, 2},
    [T_NFC_SETTINGS] = {ICON_GEAR, "NFC settings", "the phone's NFC switch", COL_GREEN, 2},
};

static const char *const raw_techs[RAW_COUNT] = {"auto", "NfcA", "IsoDep", "NfcV", "NfcB", "NfcF"};

static struct {
    int tab, previous_tab;
    Uint64 tab_time;
    float scroll[TAB_COUNT], content[TAB_COUNT];
    SDL_FRect body; /* where tab content goes */

    /* the WRITE list */
    Record list[MAX_RECORDS];
    int list_count;
    int list_version;
    bool lock_after, batch;
    bool use_password;
    Uint8 password[4];

    /* the last tag, copied from the tag thread */
    TagInfo view;
    int view_serial;
    Uint64 reveal_time;
    int mem_view; /* 0 = memory map, 1 = NDEF bytes */

    /* overlays */
    int overlay;
    Uint64 overlay_time;
    int menu_kind, menu_arg;
    char menu_title[64];
    MenuItem menu[12];
    int menu_count;
    int form_kind, form_arg;
    char form_title[64];
    Field fields[6];
    int field_count, focus;
    char form_error[120];
    int confirm_kind;
    char confirm_title[64], confirm_text[320];
    float hold;
    bool holding;
    Uint64 last_alarm;
    Job pending; /* waits for the confirmation */
    char details_title[64];
    char details[6000];
    float details_scroll;

    /* the job panel */
    bool job_ui;
    int seen_done, seen_state;
    Uint64 state_time, last_ping;
    bool copy_flow;

    /* pointer */
    bool down;
    float down_x, down_y, last_x, last_y, travel;
    Uint64 down_time;
    int press_action, press_arg;
    Uint64 press_time;
    bool scrolling;

    char toast[120];
    Uint64 toast_until;
    int status;
    Uint64 status_time;
    bool boot;
    Uint64 boot_time;
    int seen_log;
    Uint64 last_type_sound;
    bool log_follow;
} app;

static Hit hits[HITS], hits_drawn[HITS];
static int hit_count, hits_drawn_count;

/* form scratch space */
static Record scratch;
static char form_text[6][FIELD_SIZE];
static int form_choice;
static bool form_toggle;

/* the image editor */
static struct {
    Art art;
    int tool; /* 0 pen, 1 eraser, 2 fill */
    int color;
    int target; /* list index, or -1 for a new record */
    Uint8 *rgba; /* the imported picture, kept to convert again at another size */
    int rgba_w, rgba_h;
    bool dither;
    float contrast;
    SDL_FRect canvas;
    bool painting;
    int last_px, last_py;
    int size_bytes;
} ed;

/* a file chosen in the system picker arrives on another thread */
static SDL_Mutex *dialog_lock;
static char dialog_path[2048];
static bool dialog_ready;

/* ================================================================ small helpers */

static float U(float units) { return units * g.unit; }
static float lh(int zoom) { return SDL_floorf(char_w(zoom) * 1.35f); }

static void hit(SDL_FRect r, int action, int arg)
{
    if (hit_count < HITS) hits[hit_count++] = (Hit){r, action, arg};
}

static void toast(const char *format, ...) SDL_PRINTF_VARARG_FUNC(1);
static void toast(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(app.toast, sizeof app.toast, format, args);
    va_end(args);
    app.toast_until = g.now + 2600;
}

static void open_overlay(int overlay)
{
    app.overlay = overlay;
    app.overlay_time = g.now;
    sfx(SFX_CLICK);
}

static void close_overlay(void)
{
    if (app.overlay == OV_FORM) SDL_StopTextInput(g.window);
    app.overlay = OV_NONE;
    app.holding = false;
    app.hold = 0;
}

/* The centred column: at most 540 units wide on tablets and in landscape. */
static SDL_FRect column(void)
{
    float width = SDL_min(g.safe.w - U(20), U(540));
    return (SDL_FRect){g.safe.x + (g.safe.w - width) / 2, g.safe.y, width, g.safe.h};
}

static bool pressed(int action, int arg)
{
    return app.press_action == action && app.press_arg == arg && g.now - app.press_time < 140;
}

enum { B_NORMAL, B_PRIMARY, B_DANGER, B_GHOST, B_ON };

static void button(SDL_FRect r, const char *label, int icon, int style, int action, int arg)
{
    Uint32 color = style == B_DANGER ? COL_RED : style == B_GHOST ? COL_DIM : style == B_ON ? COL_CYAN : COL_GREEN;
    bool down = pressed(action, arg);
    if (style == B_PRIMARY || down) fill_rect(r, color, down ? 255 : 46);
    else fill_rect(r, COL_PANEL2, 230);
    outline(r, color, style == B_GHOST ? 120 : 220);
    if (style == B_PRIMARY) brackets((SDL_FRect){r.x - U(2), r.y - U(2), r.w + U(4), r.h + U(4)}, U(6), color, 255);
    int zoom = g.zoom_small;
    float icon_size = icon >= 0 ? U(12) : 0, gap = icon >= 0 ? U(5) : 0;
    float width = icon_size + gap + text_width(label, zoom);
    float x = r.x + SDL_max(U(6), (r.w - width) / 2);
    Uint32 ink = down ? COL_BG : style == B_PRIMARY ? COL_WHITE : color;
    if (icon >= 0) draw_icon(icon, x, r.y + (r.h - icon_size) / 2, icon_size, ink, 255);
    int fit = (int)((r.w - U(12) - icon_size - gap) / char_w(zoom));
    draw_text_fit(x + icon_size + gap, r.y + (r.h - char_w(zoom)) / 2, zoom, ink, 255, label, fit);
    hit(r, action, arg);
}

static void panel(SDL_FRect r, Uint32 accent)
{
    fill_rect(r, COL_PANEL, 245);
    outline(r, COL_FAINT, 255);
    brackets(r, U(10), accent, 255);
}

/* A section title: "// RECORDS ----------" */
static float section_title(float x, float y, float width, const char *title)
{
    int zoom = g.zoom_small;
    char text[64];
    SDL_snprintf(text, sizeof text, "// %s ", title);
    float w = draw_text(x, y, zoom, COL_DIM, 255, text);
    draw_line(x + w, y + char_w(zoom) / 2, x + width, y + char_w(zoom) / 2, COL_FAINT, 255);
    return y + lh(zoom) + U(4);
}

static const char *nfc_label(int status, Uint32 *color)
{
    SDL_LockMutex(shared.lock);
    bool virtual_mode = shared.virtual_mode;
    SDL_UnlockMutex(shared.lock);
    if (virtual_mode) return *color = COL_VIOLET, "VIRTUAL";
    switch (status) {
        case NFC_ENABLED: return *color = COL_GREEN, "NFC ON";
        case NFC_DISABLED: return *color = COL_AMBER, "NFC OFF";
        case NFC_NO_PERMISSION: return *color = COL_RED, "NO PERM";
        default: return *color = COL_RED, "NO NFC";
    }
}

static bool virtual_mode(void)
{
    SDL_LockMutex(shared.lock);
    bool on = shared.virtual_mode;
    SDL_UnlockMutex(shared.lock);
    return on;
}

static void virtual_tap(void)
{
    SDL_LockMutex(shared.lock);
    shared.virtual_tap = true;
    SDL_UnlockMutex(shared.lock);
    sfx(SFX_CLICK);
}

/* ================================================================ picture cache (records with images) */

static struct {
    Uint32 hash;
    int length;
    SDL_Texture *texture;
    Uint64 used;
} pictures[8];

static SDL_Texture *picture(const Uint8 *bytes, int length)
{
    Uint32 hash = 2166136261u;
    for (int i = 0; i < length; i++) hash = (hash ^ bytes[i]) * 16777619u;
    int slot = 0;
    for (int i = 0; i < 8; i++) {
        if (pictures[i].texture && pictures[i].hash == hash && pictures[i].length == length) {
            pictures[i].used = g.now;
            return pictures[i].texture;
        }
        if (pictures[i].used < pictures[slot].used) slot = i;
    }
    if (pictures[slot].texture) SDL_DestroyTexture(pictures[slot].texture);
    pictures[slot].hash = hash;
    pictures[slot].length = length;
    pictures[slot].texture = NULL;
    pictures[slot].used = g.now;
    int w, h;
    Uint8 *rgba = image_decode(bytes, length, &w, &h);
    if (rgba == NULL) return NULL;
    SDL_Surface *surface = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, rgba, w * 4);
    if (surface) {
        pictures[slot].texture = SDL_CreateTextureFromSurface(g.renderer, surface);
        if (pictures[slot].texture) SDL_SetTextureScaleMode(pictures[slot].texture, SDL_SCALEMODE_NEAREST);
        SDL_DestroySurface(surface);
    }
    image_free(rgba);
    return pictures[slot].texture;
}

static void draw_record_picture(const Record *r, SDL_FRect box)
{
    fill_rect(box, COL_BG, 255);
    if (r->raw_length > 0) {
        SDL_Texture *texture = picture(r->raw, r->raw_length);
        if (texture) {
            float w, h;
            SDL_GetTextureSize(texture, &w, &h);
            float scale = SDL_min(box.w / w, box.h / h);
            SDL_FRect dest = {box.x + (box.w - w * scale) / 2, box.y + (box.h - h * scale) / 2, w * scale, h * scale};
            SDL_RenderTexture(g.renderer, texture, NULL, &dest);
        } else {
            draw_icon(ICON_WARN, box.x + box.w / 4, box.y + box.h / 4, box.w / 2, COL_RED, 255);
        }
    } else {
        float scale = SDL_min(box.w / (float)r->art.width, box.h / (float)r->art.height);
        SDL_FRect dest = {box.x + (box.w - r->art.width * scale) / 2, box.y + (box.h - r->art.height * scale) / 2, r->art.width * scale, r->art.height * scale};
        draw_art(&r->art, dest, false);
    }
    outline(box, COL_DIM, 255);
}

/* ================================================================ jobs from the screen */

static void submit(const Job *job)
{
    tag_submit(job);
    app.job_ui = true;
    app.state_time = g.now;
    app.last_ping = 0;
    sfx(SFX_ARM);
    glitch(120);
}

static bool parse_password(const char *text, Uint8 out[4])
{
    if (SDL_strlen(text) == 8 && parse_hex(text, out, 4) == 4) return true;
    if (SDL_strlen(text) == 4) {
        for (int i = 0; i < 4; i++) {
            if ((unsigned char)text[i] < 0x20 || (unsigned char)text[i] > 0x7E) return false;
            out[i] = (Uint8)text[i];
        }
        return true;
    }
    return false;
}

static void open_confirm(int kind, const char *title, const char *text)
{
    app.confirm_kind = kind;
    SDL_strlcpy(app.confirm_title, title, sizeof app.confirm_title);
    SDL_strlcpy(app.confirm_text, text, sizeof app.confirm_text);
    app.hold = 0;
    app.holding = false;
    open_overlay(OV_CONFIRM);
    sfx(SFX_DENIED);
    glitch(200);
}

static void start_write(void)
{
    if (app.list_count == 0) {
        toast("add a record first");
        sfx(SFX_DENIED);
        return;
    }
    Job job;
    SDL_zero(job);
    job.kind = JOB_WRITE;
    job.ndef_length = ndef_encode(app.list, app.list_count, job.ndef, sizeof job.ndef);
    if (job.ndef_length < 0) {
        toast("the message is too big");
        sfx(SFX_DENIED);
        return;
    }
    job.repeat = app.batch;
    job.lock_after = app.lock_after;
    job.has_password = app.use_password;
    SDL_memcpy(job.password, app.password, 4);
    if (job.lock_after) {
        app.pending = job;
        open_confirm(JOB_WRITE, "WRITE + LOCK",
                     "After writing, the tag becomes READ-ONLY forever. Nobody, not even this app, can change or erase it again.");
        return;
    }
    submit(&job);
}

/* ================================================================ menus */

static void menu_begin(int kind, int arg, const char *title)
{
    app.menu_kind = kind;
    app.menu_arg = arg;
    app.menu_count = 0;
    SDL_strlcpy(app.menu_title, title, sizeof app.menu_title);
}

static void menu_add(int code, int icon, const char *label, Uint32 color)
{
    if (app.menu_count >= (int)SDL_arraysize(app.menu)) return;
    MenuItem *m = &app.menu[app.menu_count++];
    m->code = code;
    m->icon = icon;
    m->color = color;
    SDL_strlcpy(m->label, label, sizeof m->label);
}

static void show_details(const char *title, const char *text)
{
    SDL_strlcpy(app.details_title, title, sizeof app.details_title);
    SDL_strlcpy(app.details, text, sizeof app.details);
    app.details_scroll = 0;
    open_overlay(OV_DETAILS);
}

/* ================================================================ forms */

static void form_begin(int kind, int arg, const char *title)
{
    app.form_kind = kind;
    app.form_arg = arg;
    app.field_count = 0;
    app.focus = -1;
    app.form_error[0] = '\0';
    SDL_strlcpy(app.form_title, title, sizeof app.form_title);
}

static void field_text(const char *label, char *text, size_t size, int input)
{
    Field *f = &app.fields[app.field_count++];
    SDL_zerop(f);
    f->type = F_TEXT;
    SDL_strlcpy(f->label, label, sizeof f->label);
    f->text = text;
    f->size = size;
    f->input = input;
}

static void field_choice(const char *label, int *choice, const char *const *choices, int count)
{
    Field *f = &app.fields[app.field_count++];
    SDL_zerop(f);
    f->type = F_CHOICE;
    SDL_strlcpy(f->label, label, sizeof f->label);
    f->choice = choice;
    f->choices = choices;
    f->choice_count = count;
}

static void field_toggle(const char *label, bool *toggle)
{
    Field *f = &app.fields[app.field_count++];
    SDL_zerop(f);
    f->type = F_TOGGLE;
    SDL_strlcpy(f->label, label, sizeof f->label);
    f->toggle = toggle;
}

static void focus_field(int index)
{
    app.focus = index;
    if (index < 0 || app.fields[index].type != F_TEXT) {
        SDL_StopTextInput(g.window);
        return;
    }
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, app.fields[index].input);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER,
                          app.fields[index].input == SDL_TEXTINPUT_TYPE_TEXT ? SDL_CAPITALIZE_SENTENCES : SDL_CAPITALIZE_NONE);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
    SDL_StartTextInputWithProperties(g.window, props);
    SDL_DestroyProperties(props);
}

static void form_open(void)
{
    open_overlay(OV_FORM);
    for (int i = 0; i < app.field_count; i++) {
        if (app.fields[i].type == F_TEXT) {
            focus_field(i);
            break;
        }
    }
}

static void edit_record(int index, const Record *record)
{
    scratch = *record;
    char title[64];
    SDL_snprintf(title, sizeof title, "%s %s", index < 0 ? "NEW" : "EDIT", record_kind_name(record->kind));
    form_begin(FORM_RECORD, index, title);
    for (int i = 0; i < record_field_count(record->kind); i++) {
        field_text(record_field_label(record->kind, i), scratch.field[i], FIELD_SIZE, record_field_input(record->kind, i));
    }
    int count = 0;
    const char *const *names = record_option_names(record->kind, &count);
    if (count > 0) field_choice("Security", &scratch.option, names, count);
    form_open();
}

static void open_editor(int index, const Record *record);

static void list_add(const Record *r)
{
    if (app.list_count >= MAX_RECORDS) {
        toast("at most %d records", MAX_RECORDS);
        return;
    }
    app.list[app.list_count++] = *r;
    app.list_version++;
}

/* OK on a form. */
static void form_ok(void)
{
    app.form_error[0] = '\0';
    Job job;
    SDL_zero(job);
    switch (app.form_kind) {
        case FORM_RECORD: {
            scratch.keep_raw = false;
            if (scratch.kind != REC_IMAGE) scratch.raw_length = 0;
            if (!record_validate(&scratch, app.form_error, sizeof app.form_error)) {
                sfx(SFX_DENIED);
                return;
            }
            if (app.form_arg < 0) list_add(&scratch);
            else app.list[app.form_arg] = scratch;
            app.list_version++;
            close_overlay();
            app.tab = TAB_WRITE;
            sfx(SFX_OK);
            return;
        }
        case FORM_SET_PASSWORD: {
            if (!parse_password(form_text[0], job.new_password)) {
                SDL_strlcpy(app.form_error, "the password is 4 characters or 8 hex digits", sizeof app.form_error);
                sfx(SFX_DENIED);
                return;
            }
            if (form_text[1][0] && parse_hex(form_text[1], job.pack, 2) != 2) {
                SDL_strlcpy(app.form_error, "PACK is 4 hex digits, e.g. 4E46", sizeof app.form_error);
                sfx(SFX_DENIED);
                return;
            }
            if (form_text[2][0]) {
                if (!parse_password(form_text[2], job.password)) {
                    SDL_strlcpy(app.form_error, "the current password is 4 characters or 8 hex digits", sizeof app.form_error);
                    sfx(SFX_DENIED);
                    return;
                }
                job.has_password = true;
            }
            job.kind = JOB_SET_PASSWORD;
            job.protect_reads = form_toggle;
            close_overlay();
            app.pending = job;
            char text[320];
            char hex[16];
            SDL_snprintf(text, sizeof text,
                         "Password %s will guard %s. Without it the tag cannot be written%s again. Write it down: if it is lost, the tag stays locked.",
                         hex_string(job.new_password, 4, 0, hex, sizeof hex), form_toggle ? "reading and writing" : "writing", form_toggle ? " or read" : "");
            open_confirm(JOB_SET_PASSWORD, "SET PASSWORD", text);
            return;
        }
        case FORM_PASSWORD:
        case FORM_WRITE_PASSWORD: {
            Uint8 password[4];
            if (!parse_password(form_text[0], password)) {
                SDL_strlcpy(app.form_error, "4 characters or 8 hex digits", sizeof app.form_error);
                sfx(SFX_DENIED);
                return;
            }
            close_overlay();
            if (app.form_kind == FORM_WRITE_PASSWORD) {
                app.use_password = true;
                SDL_memcpy(app.password, password, 4);
                toast("writes will log in first");
                return;
            }
            job.kind = app.form_arg;
            job.has_password = true;
            SDL_memcpy(job.password, password, 4);
            submit(&job);
            return;
        }
        case FORM_RAW: {
            job.raw_length = parse_hex(form_text[0], job.raw, sizeof job.raw);
            if (job.raw_length <= 0) {
                SDL_strlcpy(app.form_error, "type bytes in hex, e.g. 30 04 (READ page 4)", sizeof app.form_error);
                sfx(SFX_DENIED);
                return;
            }
            job.kind = JOB_RAW;
            job.raw_tech = form_choice;
            close_overlay();
            submit(&job);
            return;
        }
        case FORM_PAGE: {
            if (parse_hex(form_text[0], job.page_data, 4) != 4) {
                SDL_strlcpy(app.form_error, "a page is 4 bytes: 8 hex digits", sizeof app.form_error);
                sfx(SFX_DENIED);
                return;
            }
            job.kind = JOB_WRITE_PAGE;
            job.page = app.form_arg;
            job.has_password = app.use_password;
            SDL_memcpy(job.password, app.password, 4);
            close_overlay();
            submit(&job);
            return;
        }
        default:
            close_overlay();
    }
}

/* ================================================================ tasks */

static void run_task(int task)
{
    Job job;
    SDL_zero(job);
    for (int i = 0; i < 6; i++) form_text[i][0] = '\0';
    switch (task) {
        case T_COPY:
            job.kind = JOB_COPY_SOURCE;
            app.copy_flow = true;
            submit(&job);
            break;
        case T_ERASE:
            menu_begin(MENU_ERASE, 0, "ERASE THE TAG?");
            menu_add(M_YES, ICON_TRASH, "Erase: write an empty message", COL_AMBER);
            menu_add(M_CANCEL, ICON_CROSS, "Cancel", COL_DIM);
            open_overlay(OV_MENU);
            break;
        case T_FORMAT:
            job.kind = JOB_FORMAT;
            submit(&job);
            break;
        case T_LOCK:
            job.kind = JOB_LOCK;
            app.pending = job;
            open_confirm(JOB_LOCK, "LOCK READ-ONLY",
                         "This is PERMANENT. The tag keeps what it holds now and can never be written, erased or formatted again, by any app.");
            break;
        case T_SET_PASSWORD:
            SDL_strlcpy(form_text[1], "4E46", FIELD_SIZE);
            form_toggle = false;
            form_begin(FORM_SET_PASSWORD, 0, "SET PASSWORD");
            field_text("New password (4 chars or 8 hex)", form_text[0], 16, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE);
            field_text("PACK, the tag's reply (4 hex)", form_text[1], 8, SDL_TEXTINPUT_TYPE_TEXT_USERNAME);
            field_toggle("Also protect reading", &form_toggle);
            field_text("Current password, if any", form_text[2], 16, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE);
            form_open();
            break;
        case T_REMOVE_PASSWORD:
        case T_UNLOCK:
            form_begin(FORM_PASSWORD, task == T_UNLOCK ? JOB_UNLOCK_READ : JOB_REMOVE_PASSWORD, task == T_UNLOCK ? "UNLOCK + READ" : "REMOVE PASSWORD");
            field_text("Password (4 chars or 8 hex)", form_text[0], 16, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE);
            form_open();
            break;
        case T_RAW:
            SDL_strlcpy(form_text[0], "60", FIELD_SIZE);
            form_choice = RAW_AUTO;
            form_begin(FORM_RAW, 0, "RAW COMMAND");
            field_text("Bytes in hex (60 = GET_VERSION)", form_text[0], FIELD_SIZE, SDL_TEXTINPUT_TYPE_TEXT_USERNAME);
            field_choice("Technology", &form_choice, raw_techs, RAW_COUNT);
            form_open();
            break;
        case T_VIRTUAL: {
            SDL_LockMutex(shared.lock);
            shared.virtual_mode = !shared.virtual_mode;
            bool on = shared.virtual_mode;
            SDL_UnlockMutex(shared.lock);
            toast(on ? "virtual tag on: tap it on the READ screen" : "virtual tag off: real tags again");
            sfx(SFX_CLICK);
            break;
        }
        case T_VIRTUAL_RESET:
            menu_begin(MENU_VIRTUAL_RESET, 0, "RESET THE VIRTUAL TAG?");
            menu_add(M_YES, ICON_BOLT, "Reset to a blank NTAG215", COL_VIOLET);
            menu_add(M_CANCEL, ICON_CROSS, "Cancel", COL_DIM);
            open_overlay(OV_MENU);
            break;
        case T_SOUND:
            sound_enable(!sound_enabled());
            sfx(SFX_CLICK);
            break;
        case T_EFFECTS:
            g.effects = !g.effects;
            sfx(SFX_CLICK);
            break;
        case T_TEXT_SMALLER:
        case T_TEXT_BIGGER:
            g.zoom_offset = SDL_clamp(g.zoom_offset + (task == T_TEXT_BIGGER ? 1 : -1), -2, 3);
            gfx_layout();
            sfx(SFX_CLICK);
            break;
        case T_NFC_SETTINGS:
            tag_open_settings();
            break;
        default:
            break;
    }
}

static void menu_choose(int code)
{
    int arg = app.menu_arg;
    char text[512];
    close_overlay();
    sfx(SFX_CLICK);
    switch (app.menu_kind) {
        case MENU_ROW:
            if (code == M_COPY && arg < app.view.row_count) {
                SDL_SetClipboardText(app.view.rows[arg].value);
                toast("copied");
            }
            if (code == M_DETAILS && arg < app.view.row_count) show_details(app.view.rows[arg].key, app.view.rows[arg].value);
            if (code == M_REVEAL && arg == app.view.card_row) {
                /* Masked by default, so a screenshot or someone looking over a shoulder gets nothing. */
                InfoRow *r = &app.view.rows[arg];
                bool shown = SDL_strcmp(r->value, app.view.card_number) == 0;
                SDL_strlcpy(r->value, shown ? app.view.card_masked : app.view.card_number, sizeof r->value);
            }
            break;
        case MENU_RECORD: {
            if (arg >= app.view.record_count) break;
            const Record *r = &app.view.records[arg];
            if (code == M_OPEN && record_link(r, text, sizeof text)) {
                if (!SDL_OpenURL(text)) toast("cannot open: %s", SDL_GetError());
            }
            if (code == M_DETAILS) {
                static char details[6000];
                record_details(r, details, sizeof details);
                show_details(record_kind_name(r->kind), details);
            }
            if (code == M_COPY) {
                record_text(r, text, sizeof text);
                SDL_SetClipboardText(text);
                toast("copied");
            }
            if (code == M_EDIT) {
                list_add(r);
                app.tab = TAB_WRITE;
                app.tab_time = g.now;
                toast("added to the WRITE list");
            }
            break;
        }
        case MENU_OPTIONS:
            if (code == M_LOAD) {
                app.list_count = 0;
                for (int i = 0; i < app.view.record_count; i++) list_add(&app.view.records[i]);
                toast(app.view.record_count ? "%d record(s) loaded" : "the last tag had no records", app.view.record_count);
            }
            if (code == M_CLEAR) {
                app.list_count = 0;
                app.list_version++;
            }
            if (code == M_PASSWORD) {
                form_text[0][0] = '\0';
                form_begin(FORM_WRITE_PASSWORD, 0, "PASSWORD FOR WRITES");
                field_text("Password (4 chars or 8 hex)", form_text[0], 16, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE);
                form_open();
            }
            if (code == M_NO_PASSWORD) app.use_password = false;
            break;
        case MENU_ITEM: {
            if (arg >= app.list_count) break;
            if (code == M_EDIT) {
                Record *r = &app.list[arg];
                if (r->kind == REC_IMAGE) open_editor(arg, r);
                else if (r->kind == REC_RAW) toast("raw records cannot be edited, only kept or deleted");
                else edit_record(arg, r);
            }
            if (code == M_DETAILS) {
                static char details[6000];
                record_details(&app.list[arg], details, sizeof details);
                show_details(record_kind_name(app.list[arg].kind), details);
            }
            if (code == M_UP && arg > 0) {
                Record t = app.list[arg];
                app.list[arg] = app.list[arg - 1];
                app.list[arg - 1] = t;
            }
            if (code == M_DOWN && arg + 1 < app.list_count) {
                Record t = app.list[arg];
                app.list[arg] = app.list[arg + 1];
                app.list[arg + 1] = t;
            }
            if (code == M_DUPLICATE) {
                Record copy = app.list[arg];
                list_add(&copy);
            }
            if (code == M_DELETE) {
                for (int i = arg; i + 1 < app.list_count; i++) app.list[i] = app.list[i + 1];
                app.list_count--;
            }
            app.list_version++;
            break;
        }
        case MENU_ERASE:
            if (code == M_YES) {
                Job job;
                SDL_zero(job);
                job.kind = JOB_ERASE;
                job.has_password = app.use_password;
                SDL_memcpy(job.password, app.password, 4);
                submit(&job);
            }
            break;
        case MENU_VIRTUAL_RESET:
            if (code == M_YES) {
                tag_virtual_reset();
                toast("virtual tag reset");
            }
            break;
        default:
            break;
    }
}

/* ================================================================ the image editor */

static void editor_size(void)
{
    static Uint8 png[NDEF_MAX];
    ed.size_bytes = art_encode_png(&ed.art, png, sizeof png);
}

static void editor_convert(void)
{
    if (ed.rgba) art_from_rgba(&ed.art, ed.rgba, ed.rgba_w, ed.rgba_h, ed.dither, ed.contrast);
    editor_size();
}

static void open_editor(int index, const Record *record)
{
    ed.target = index;
    ed.tool = 0;
    ed.color = 1;
    ed.dither = true;
    ed.contrast = 1.0f;
    image_free(ed.rgba);
    ed.rgba = NULL;
    if (record && record->kind == REC_IMAGE && record->raw_length > 0) {
        /* a picture read from a tag: decode it, it becomes editable art */
        int w, h;
        ed.rgba = image_decode(record->raw, record->raw_length, &w, &h);
        ed.rgba_w = w;
        ed.rgba_h = h;
        if (!art_from_bytes(&ed.art, record->raw, record->raw_length)) art_clear(&ed.art, 32, 32, 1, PALETTE_PHOSPHOR);
    } else if (record && record->kind == REC_IMAGE) {
        ed.art = record->art;
    } else {
        art_clear(&ed.art, 32, 32, 1, PALETTE_PHOSPHOR);
    }
    editor_size();
    open_overlay(OV_IMAGE);
}

static void SDLCALL picked(void *userdata, const char *const *files, int filter)
{
    (void)userdata;
    (void)filter;
    if (files == NULL || files[0] == NULL) return;
    SDL_LockMutex(dialog_lock);
    SDL_strlcpy(dialog_path, files[0], sizeof dialog_path);
    dialog_ready = true;
    SDL_UnlockMutex(dialog_lock);
}

static void editor_import_check(void)
{
    char path[sizeof dialog_path];
    SDL_LockMutex(dialog_lock);
    bool ready = dialog_ready;
    dialog_ready = false;
    SDL_strlcpy(path, dialog_path, sizeof path);
    SDL_UnlockMutex(dialog_lock);
    if (!ready) return;
    size_t size = 0;
    void *data = SDL_LoadFile(path, &size); /* also reads content:// URIs on Android */
    if (data == NULL || size > 32 * 1024 * 1024) {
        toast("cannot read the picture");
        SDL_free(data);
        return;
    }
    int w, h;
    Uint8 *rgba = image_decode(data, (int)size, &w, &h);
    SDL_free(data);
    if (rgba == NULL) {
        toast("not a PNG, JPEG, GIF or BMP picture");
        sfx(SFX_DENIED);
        return;
    }
    image_free(ed.rgba);
    ed.rgba = rgba;
    ed.rgba_w = w;
    ed.rgba_h = h;
    /* keep the picture's shape, longest side = the chosen size */
    int side = SDL_max(ed.art.width, ed.art.height);
    float scale = (float)side / (float)SDL_max(w, h);
    art_clear(&ed.art, SDL_max(4, (int)SDL_roundf(w * scale)), SDL_max(4, (int)SDL_roundf(h * scale)), ed.art.depth, ed.art.palette);
    editor_convert();
    sfx(SFX_DETECT);
    glitch(150);
}

static void flood(Art *a, int x, int y, Uint8 from, Uint8 to)
{
    if (from == to) return;
    static Sint16 stack[ART_MAX * ART_MAX * 2][2];
    int top = 0;
    stack[top][0] = (Sint16)x, stack[top][1] = (Sint16)y, top++;
    while (top > 0) {
        top--;
        int px = stack[top][0], py = stack[top][1];
        if (px < 0 || py < 0 || px >= a->width || py >= a->height || a->pixels[py * a->width + px] != from) continue;
        a->pixels[py * a->width + px] = to;
        int around[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int i = 0; i < 4 && top < (int)SDL_arraysize(stack); i++) {
            stack[top][0] = (Sint16)(px + around[i][0]), stack[top][1] = (Sint16)(py + around[i][1]), top++;
        }
    }
}

static void editor_paint(float x, float y, bool start)
{
    SDL_FRect c = ed.canvas;
    int px = (int)((x - c.x) / c.w * (float)ed.art.width), py = (int)((y - c.y) / c.h * (float)ed.art.height);
    if (px < 0 || py < 0 || px >= ed.art.width || py >= ed.art.height) return;
    Uint8 value = (Uint8)(ed.tool == 1 ? 0 : ed.color);
    if (ed.tool == 2) {
        if (start) flood(&ed.art, px, py, ed.art.pixels[py * ed.art.width + px], value);
    } else {
        /* a line from the last point, so fast strokes have no gaps */
        int x0 = start ? px : ed.last_px, y0 = start ? py : ed.last_py;
        int dx = SDL_abs(px - x0), dy = -SDL_abs(py - y0), sx = x0 < px ? 1 : -1, sy = y0 < py ? 1 : -1, err = dx + dy;
        for (;;) {
            ed.art.pixels[y0 * ed.art.width + x0] = value;
            if (x0 == px && y0 == py) break;
            int e2 = 2 * err;
            if (e2 >= dy) err += dy, x0 += sx;
            if (e2 <= dx) err += dx, y0 += sy;
        }
    }
    ed.last_px = px;
    ed.last_py = py;
    ed.rgba_w = ed.rgba ? ed.rgba_w : 0;
    editor_size();
}

static void editor_action(int action, int arg)
{
    sfx(SFX_CLICK);
    switch (action) {
        case A_ART_TOOL: ed.tool = arg; break;
        case A_ART_COLOR: ed.color = arg; if (ed.tool == 1) ed.tool = 0; break;
        case A_ART_SIZE: {
            static const int sizes[] = {16, 24, 32, 48, 64};
            int side = SDL_max(ed.art.width, ed.art.height), next = sizes[0];
            for (int i = 0; i < 5; i++) {
                if (sizes[i] == side) next = sizes[(i + 1) % 5];
            }
            Art old = ed.art;
            float scale = (float)next / (float)side;
            art_clear(&ed.art, SDL_max(4, (int)SDL_roundf(old.width * scale)), SDL_max(4, (int)SDL_roundf(old.height * scale)), old.depth, old.palette);
            if (ed.rgba) {
                editor_convert();
            } else { /* nearest neighbour */
                for (int y = 0; y < ed.art.height; y++) {
                    for (int x = 0; x < ed.art.width; x++) ed.art.pixels[y * ed.art.width + x] = old.pixels[(y * old.height / ed.art.height) * old.width + x * old.width / ed.art.width];
                }
            }
            break;
        }
        case A_ART_DEPTH:
            ed.art.depth = ed.art.depth == 1 ? 2 : 1;
            if (ed.rgba) editor_convert();
            else for (int i = 0; i < ed.art.width * ed.art.height; i++) ed.art.pixels[i] = ed.art.depth == 1 ? ed.art.pixels[i] >= 2 : ed.art.pixels[i] * 3;
            ed.color = ed.art.depth == 1 ? 1 : 3;
            break;
        case A_ART_PALETTE: ed.art.palette = (ed.art.palette + 1) % PALETTE_COUNT; break;
        case A_ART_INVERT:
            for (int i = 0; i < ed.art.width * ed.art.height; i++) ed.art.pixels[i] = (Uint8)(((1 << ed.art.depth) - 1) - ed.art.pixels[i]);
            break;
        case A_ART_CLEAR:
            SDL_memset(ed.art.pixels, 0, sizeof ed.art.pixels);
            image_free(ed.rgba);
            ed.rgba = NULL;
            break;
        case A_ART_IMPORT: {
            static const SDL_DialogFileFilter filters[] = {{"Pictures", "png;jpg;jpeg;gif;bmp"}};
            SDL_ShowOpenFileDialog(picked, NULL, g.window, filters, 1, NULL, false);
            break;
        }
        case A_ART_DITHER: ed.dither = !ed.dither; editor_convert(); break;
        case A_ART_CONTRAST:
            ed.contrast = SDL_clamp(ed.contrast + (arg ? 0.25f : -0.25f), 0.5f, 3.0f);
            editor_convert();
            break;
        case A_ART_SAVE: {
            Record r;
            record_init(&r, REC_IMAGE);
            r.art = ed.art;
            if (ed.size_bytes < 0) {
                toast("too big");
                sfx(SFX_DENIED);
                return;
            }
            if (ed.target >= 0 && ed.target < app.list_count) app.list[ed.target] = r;
            else list_add(&r);
            app.list_version++;
            image_free(ed.rgba);
            ed.rgba = NULL;
            close_overlay();
            app.tab = TAB_WRITE;
            sfx(SFX_OK);
            return;
        }
        default:
            break;
    }
    editor_size();
}

/* ================================================================ drawing: top, tabs, status */

static float top_height(void) { return U(34); }
static float tabs_height(void) { return U(30); }
static float status_height(void) { return U(20); }

static void draw_top(void)
{
    float y = g.safe.y, h = top_height();
    SDL_FRect bar = {0, 0, g.w, y + h};
    fill_rect(bar, COL_BG, 255);
    float x = g.safe.x + U(10);
    float ty = y + (h - char_w(g.zoom)) / 2;
    draw_glitch_text(x, ty, g.zoom, COL_GREEN, APP_NAME);
    float w = text_width(APP_NAME, g.zoom);
    if ((g.now / 500) % 2 == 0) fill_rect((SDL_FRect){x + w + U(2), ty, char_w(g.zoom) * 0.7f, char_w(g.zoom)}, COL_GREEN, 255);
    draw_text(x + w + char_w(g.zoom) + U(4), ty + char_w(g.zoom) - char_w(g.zoom_small), g.zoom_small, COL_DIM, 255, "v" APP_VERSION);

    /* right side: NFC state and the sound switch */
    float right = g.safe.x + g.safe.w - U(10);
    SDL_FRect sound = {right - U(26), y + U(5), U(26), h - U(10)};
    outline(sound, COL_DIM, 200);
    draw_icon(sound_enabled() ? ICON_SOUND : ICON_MUTE, sound.x + U(6), sound.y + (sound.h - U(14)) / 2, U(14), sound_enabled() ? COL_GREEN : COL_DIM, 255);
    hit(sound, A_SOUND, 0);
    Uint32 color;
    const char *label = nfc_label(app.status, &color);
    float lw = text_width(label, g.zoom_small) + U(22);
    SDL_FRect chip = {sound.x - U(6) - lw, sound.y, lw, sound.h};
    outline(chip, color, 200);
    float pulse = 0.5f + 0.5f * SDL_sinf((float)g.now / 260.0f);
    fill_rect((SDL_FRect){chip.x + U(6), chip.y + chip.h / 2 - U(3), U(6), U(6)}, color, (Uint8)(120 + 135 * pulse));
    draw_text(chip.x + U(16), chip.y + (chip.h - char_w(g.zoom_small)) / 2, g.zoom_small, color, 255, label);
    hit(chip, A_TASK, T_VIRTUAL);
    draw_line(0, y + h - 1, g.w, y + h - 1, COL_FAINT, 255);
}

static void draw_tabs(void)
{
    float y = g.safe.y + top_height(), h = tabs_height();
    fill_rect((SDL_FRect){0, y, g.w, h}, COL_BG, 255);
    SDL_FRect col = column();
    float width = col.w / TAB_COUNT;
    for (int i = 0; i < TAB_COUNT; i++) {
        SDL_FRect r = {col.x + width * (float)i, y, width, h};
        bool on = i == app.tab;
        Uint32 color = on ? COL_WHITE : COL_DIM;
        if (i == TAB_LOG) {
            SDL_LockMutex(shared.lock);
            bool fresh = shared.log_total != app.seen_log;
            SDL_UnlockMutex(shared.lock);
            if (fresh && !on) fill_rect((SDL_FRect){r.x + r.w - U(10), r.y + U(7), U(4), U(4)}, COL_AMBER, 255);
        }
        draw_text_center(r.x + r.w / 2, r.y + (h - char_w(g.zoom_small)) / 2, g.zoom_small, color, 255, tab_names[i]);
        hit(r, A_TAB, i);
    }
    /* the marker slides to the active tab */
    float t = ease_out((float)(g.now - app.tab_time) / 220.0f);
    float from = col.x + width * (float)app.previous_tab, to = col.x + width * (float)app.tab;
    float x = from + (to - from) * t;
    fill_rect((SDL_FRect){x + U(6), y + h - U(3), width - U(12), U(2)}, COL_GREEN, 255);
    draw_line(0, y + h - 1, g.w, y + h - 1, COL_FAINT, 255);
}

static void draw_status(void)
{
    float h = status_height(), y = g.safe.y + g.safe.h - h;
    fill_rect((SDL_FRect){0, y, g.w, g.h - y}, COL_BG, 255);
    draw_line(0, y, g.w, y, COL_FAINT, 255);
    char last[160] = "";
    int commands, sent, received;
    SDL_LockMutex(shared.lock);
    if (shared.log_count > 0) {
        const LogLine *line = &shared.log[(shared.log_first + shared.log_count - 1) % LOG_LINES];
        SDL_snprintf(last, sizeof last, "%s %s", line->key, line->text);
    }
    commands = shared.commands;
    sent = shared.bytes_sent;
    received = shared.bytes_received;
    SDL_UnlockMutex(shared.lock);
    char counters[64];
    SDL_snprintf(counters, sizeof counters, "CMD %d  TX %d  RX %d", commands, sent, received);
    int zoom = g.zoom_small;
    float cw = char_w(zoom), ty = y + (h - cw) / 2;
    float right = g.safe.x + g.safe.w - U(10);
    float cw_counters = text_width(counters, zoom);
    bool room = g.safe.w > cw_counters + cw * 24;
    if (room) draw_text(right - cw_counters, ty, zoom, COL_DIM, 255, counters);
    float x = g.safe.x + U(10);
    draw_text(x, ty, zoom, COL_GREEN, 255, ">");
    int fit = (int)(((room ? right - cw_counters : right) - x - cw * 3) / cw);
    float w = draw_text_fit(x + cw * 2, ty, zoom, COL_TEXT, 200, last, fit);
    if ((g.now / 400) % 2 == 0) fill_rect((SDL_FRect){x + cw * 2 + w + U(2), ty, cw * 0.6f, cw}, COL_GREEN, 255);
}

/* ================================================================ READ */

static void draw_info_row(float x, float y, float width, int icon, Uint32 color, const char *key, const char *value, float reveal, int action, int arg, float *height)
{
    int zoom = g.zoom_small;
    float rh = U(14) + lh(zoom) * 2;
    *height = rh;
    if (y + rh < app.body.y || y > app.body.y + app.body.h) return;
    SDL_FRect r = {x, y, width, rh - U(3)};
    fill_rect(r, pressed(action, arg) ? COL_PANEL2 : COL_PANEL, 210);
    fill_rect((SDL_FRect){x, y, U(2), r.h}, color, 200);
    float icon_size = U(16);
    draw_icon(icon, x + U(9), y + (r.h - icon_size) / 2, icon_size, color, 255);
    float tx = x + U(34);
    int fit = (int)((width - U(42)) / char_w(zoom));
    float ky = y + SDL_floorf((r.h - lh(zoom) - char_w(zoom) - U(2)) / 2);
    draw_text_fit(tx, ky, zoom, 0x45a865, 255, key, fit);
    if (reveal < 1.0f) draw_scramble(tx, ky + lh(zoom) + U(2), zoom, COL_WHITE, value, reveal, fit);
    else draw_text_fit(tx, ky + lh(zoom) + U(2), zoom, COL_WHITE, 255, value, fit);
    hit(r, action, arg);
}

static void draw_waiting(SDL_FRect area, int status)
{
    float cx = area.x + area.w / 2, radius = SDL_max(U(30), SDL_min(SDL_min(area.w * 0.36f, U(120)), (area.h - U(170)) / 2));
    float cy = area.y + radius + U(30);
    bool virtual_on = virtual_mode();
    draw_radar(cx, cy, radius, virtual_on ? COL_VIOLET : COL_GREEN);
    draw_icon(virtual_on ? ICON_GHOST : ICON_TAG, cx - U(12), cy - U(12), U(24), virtual_on ? COL_VIOLET : COL_GREEN, 255);
    float y = cy + radius + U(22);
    const char *headline = "HOLD A TAG NEAR THE PHONE";
    const char *hint = "near the camera on most phones; keep it still until the beep";
    if (virtual_on) {
        headline = "VIRTUAL TAG READY";
        hint = "a simulated NTAG215: tap it below, as if it touched the phone";
    } else if (status == NFC_DISABLED) {
        headline = "NFC IS OFF";
        hint = "turn it on in the phone's settings";
    } else if (status == NFC_UNSUPPORTED) {
        headline = "THIS PHONE HAS NO NFC";
        hint = "the virtual tag still lets you try every feature";
    } else if (status == NFC_NO_PERMISSION) {
        headline = "NO NFC PERMISSION";
        hint = "export with Export > Permissions > NFC on";
    } else if (status == NFC_NO_HOST) {
        headline = "NO NFC HERE";
        hint = "run it on an Android phone, or use the virtual tag";
    }
    draw_text_center(cx, y, g.zoom, virtual_on || status == NFC_ENABLED ? COL_WHITE : COL_AMBER, 255, headline);
    y += lh(g.zoom) + U(4);
    int columns = (int)(area.w / char_w(g.zoom_small));
    int lines = draw_wrapped(0, 0, g.zoom_small, 0, 0, hint, columns, 0, false);
    for (int i = 0; i < lines; i++) (void)i;
    char line[256];
    SDL_strlcpy(line, hint, sizeof line);
    draw_wrapped(area.x + (area.w - SDL_min((float)utf8_length(hint), (float)columns) * char_w(g.zoom_small)) / 2, y, g.zoom_small, COL_DIM, 255, line, columns,
                 lh(g.zoom_small), true);
    y += (float)lines * lh(g.zoom_small) + U(14);
    float bw = SDL_min(area.w, U(260));
    SDL_FRect b = {cx - bw / 2, y, bw, U(34)};
    if (virtual_on) {
        button(b, "TAP VIRTUAL TAG", ICON_GHOST, B_PRIMARY, A_VIRTUAL_TAP, 0);
    } else if (status == NFC_DISABLED) {
        button(b, "NFC SETTINGS", ICON_GEAR, B_PRIMARY, A_NFC_SETTINGS, 0);
    } else if (status != NFC_ENABLED) {
        button(b, "USE THE VIRTUAL TAG", ICON_GHOST, B_PRIMARY, A_USE_VIRTUAL, 0);
    }
}

static float draw_read(SDL_FRect col, float y, int status)
{
    TagInfo *v = &app.view;
    if (v->serial == 0) {
        draw_waiting((SDL_FRect){col.x, y, col.w, app.body.h}, status);
        return app.body.h;
    }
    float top = y;
    /* header: UID in big letters */
    float reveal = SDL_clamp((float)(g.now - app.reveal_time) / 500.0f, 0.0f, 1.0f);
    SDL_FRect head = {col.x, y, col.w, U(24) + lh(g.zoom) + lh(g.zoom_small) * 2};
    panel(head, v->is_virtual ? COL_VIOLET : COL_GREEN);
    int fit = (int)((col.w - U(20)) / char_w(g.zoom));
    if (reveal < 1) draw_scramble(head.x + U(10), head.y + U(9), g.zoom, COL_WHITE, v->uid[0] ? v->uid : "NO UID", reveal, fit);
    else draw_text_fit(head.x + U(10), head.y + U(9), g.zoom, COL_WHITE, 255, v->uid[0] ? v->uid : "NO UID", fit);
    char sub[96];
    SDL_snprintf(sub, sizeof sub, "%s%s", v->chip[0] ? v->chip : "unknown chip", v->is_virtual ? "  [VIRTUAL]" : "");
    draw_text_fit(head.x + U(10), head.y + U(12) + lh(g.zoom), g.zoom_small, v->is_virtual ? COL_VIOLET : COL_GREEN, 255, sub,
                  (int)((col.w - U(20)) / char_w(g.zoom_small)));
    char summary[128];
    SDL_snprintf(summary, sizeof summary, "%d record(s)  %d/%d B  %s%s", v->record_count, v->ndef_length, SDL_max(v->ndef_capacity, 0),
                 v->writable ? "RW" : "RO", v->protected_by_password ? "  PWD" : "");
    draw_text_fit(head.x + U(10), head.y + U(12) + lh(g.zoom) + lh(g.zoom_small), g.zoom_small, COL_DIM, 255, summary,
                  (int)((col.w - U(20)) / char_w(g.zoom_small)));
    hit(head, A_COPY_UID, 0);
    y += head.h + U(8);

    /* while a plain read runs: a progress line */
    SDL_LockMutex(shared.lock);
    bool reading = shared.state == STATE_RUNNING && shared.running_kind == JOB_NONE;
    float progress = shared.progress;
    SDL_UnlockMutex(shared.lock);
    if (reading) {
        fill_rect((SDL_FRect){col.x, y - U(5), col.w * progress, U(2)}, COL_CYAN, 255);
    }

    if (v->is_virtual) {
        button((SDL_FRect){col.x, y, col.w, U(30)}, "TAP VIRTUAL TAG AGAIN", ICON_GHOST, B_NORMAL, A_VIRTUAL_TAP, 0);
        y += U(38);
    }

    y = section_title(col.x, y, col.w, "TAG");
    for (int i = 0; i < v->row_count; i++) {
        float rh;
        float row_reveal = SDL_clamp((float)((Sint64)(g.now - app.reveal_time) - i * 55) / 320.0f, 0.0f, 1.0f);
        draw_info_row(col.x, y, col.w, v->rows[i].icon, ink_color(v->rows[i].ink), v->rows[i].key, v->rows[i].value, row_reveal, A_ROW, i, &rh);
        y += rh;
    }
    y += U(6);
    char title[48];
    SDL_snprintf(title, sizeof title, "RECORDS (%d)", v->record_count);
    y = section_title(col.x, y, col.w, title);
    if (v->record_count == 0) {
        draw_text(col.x, y, g.zoom_small, COL_DIM, 255, v->has_ndef ? "empty NDEF message" : "no NDEF message on this tag");
        y += lh(g.zoom_small) + U(6);
    }
    for (int i = 0; i < v->record_count; i++) {
        const Record *r = &v->records[i];
        char name[96], detail[256];
        record_summary(r, name, sizeof name, detail, sizeof detail);
        char key[112];
        SDL_snprintf(key, sizeof key, "#%d %s", i + 1, name);
        float rh;
        float row_reveal = SDL_clamp((float)((Sint64)(g.now - app.reveal_time) - (v->row_count + i) * 55) / 320.0f, 0.0f, 1.0f);
        float width = r->kind == REC_IMAGE ? col.w - U(52) : col.w;
        draw_info_row(col.x, y, width, record_icon(r->kind), COL_CYAN, key, detail, row_reveal, A_RECORD, i, &rh);
        if (r->kind == REC_IMAGE) draw_record_picture(r, (SDL_FRect){col.x + col.w - U(48), y, U(48), rh - U(3)});
        y += rh;
    }
    y += U(8);
    float half = (col.w - U(8)) / 2;
    button((SDL_FRect){col.x, y, half, U(32)}, "EDIT IN WRITE", ICON_PEN, B_NORMAL, A_LOAD_TO_WRITE, 0);
    button((SDL_FRect){col.x + half + U(8), y, half, U(32)}, "MEMORY MAP", ICON_MEMORY, B_NORMAL, A_TAB, TAB_MEM);
    y += U(40);
    return y - top;
}

/* ================================================================ WRITE */

static int list_bytes(void)
{
    static int version = -1, bytes = 0;
    if (version != app.list_version) {
        static Uint8 message[NDEF_MAX];
        bytes = app.list_count ? ndef_encode(app.list, app.list_count, message, sizeof message) : 0;
        version = app.list_version;
    }
    return bytes;
}

static float draw_write(SDL_FRect col, float y)
{
    float top = y;
    int bytes = list_bytes();
    char label[64];
    float rh;
    draw_info_row(col.x, y, col.w, ICON_PLUS, COL_GREEN, "Add a record", "text, URL, Wi-Fi, contact, image...", 1, A_ADD, 0, &rh);
    y += rh;
    draw_info_row(col.x, y, col.w, ICON_GEAR, COL_GREEN, "More options", "load from tag, password, clear", 1, A_OPTIONS, 0, &rh);
    y += rh + U(4);

    /* the write button */
    SDL_snprintf(label, sizeof label, bytes < 0 ? "WRITE / TOO BIG" : "WRITE / %d BYTES", bytes);
    button((SDL_FRect){col.x, y, col.w, U(40)}, label, ICON_PLAY, app.list_count ? B_PRIMARY : B_GHOST, A_WRITE, 0);
    y += U(48);

    /* how full the last tag would be */
    if (app.view.ndef_capacity > 0 && bytes > 0) {
        float fill = SDL_min(1.0f, (float)bytes / (float)app.view.ndef_capacity);
        Uint32 color = bytes > app.view.ndef_capacity ? COL_RED : fill > 0.85f ? COL_AMBER : COL_GREEN;
        SDL_FRect bar = {col.x, y, col.w, U(6)};
        fill_rect(bar, COL_PANEL2, 255);
        fill_rect((SDL_FRect){bar.x, bar.y, bar.w * fill, bar.h}, color, 255);
        y += U(10);
        SDL_snprintf(label, sizeof label, "%d / %d bytes on the last tag (%s)", bytes, app.view.ndef_capacity, app.view.chip[0] ? app.view.chip : "?");
        draw_text_fit(col.x, y, g.zoom_small, color, 255, label, (int)(col.w / char_w(g.zoom_small)));
        y += lh(g.zoom_small) + U(4);
    }

    /* switches */
    float third = (col.w - U(12)) / 3;
    button((SDL_FRect){col.x, y, third, U(28)}, app.lock_after ? "LOCK: ON" : "LOCK: OFF", ICON_LOCK, app.lock_after ? B_DANGER : B_GHOST, A_TOGGLE_LOCK, 0);
    button((SDL_FRect){col.x + third + U(6), y, third, U(28)}, app.batch ? "BATCH: ON" : "BATCH: OFF", ICON_COPY, app.batch ? B_ON : B_GHOST, A_TOGGLE_BATCH, 0);
    button((SDL_FRect){col.x + 2 * (third + U(6)), y, third, U(28)}, app.use_password ? "PWD: ON" : "PWD: OFF", ICON_KEY, app.use_password ? B_ON : B_GHOST, A_OPTIONS, 0);
    y += U(38);

    char title[48];
    SDL_snprintf(title, sizeof title, "RECORDS (%d/%d)", app.list_count, MAX_RECORDS);
    y = section_title(col.x, y, col.w, title);
    if (app.list_count == 0) {
        int columns = (int)(col.w / char_w(g.zoom_small));
        int lines = draw_wrapped(col.x, y, g.zoom_small, COL_DIM, 255,
                                 "Nothing yet. Add records, or load them from the last tag you read (More options), then press WRITE and hold a tag to the phone.",
                                 columns, lh(g.zoom_small), true);
        y += (float)lines * lh(g.zoom_small);
    }
    for (int i = 0; i < app.list_count; i++) {
        const Record *r = &app.list[i];
        char name[96], detail[256], key[112];
        record_summary(r, name, sizeof name, detail, sizeof detail);
        SDL_snprintf(key, sizeof key, "#%d %s%s", i + 1, name, r->keep_raw ? " (from tag)" : "");
        float width = r->kind == REC_IMAGE ? col.w - U(52) : col.w;
        draw_info_row(col.x, y, width, record_icon(r->kind), COL_CYAN, key, detail, 1, A_ITEM, i, &rh);
        if (r->kind == REC_IMAGE) draw_record_picture(r, (SDL_FRect){col.x + col.w - U(48), y, U(48), rh - U(3)});
        y += rh;
    }
    return y - top + U(10);
}

/* ================================================================ MEM */

static const Uint32 region_colors[REGION_COUNT] = {COL_AMBER, COL_RED, COL_VIOLET, COL_TEXT, COL_RED, COL_CYAN, 0xff6ad5, COL_FAINT};

static float draw_mem(SDL_FRect col, float y)
{
    TagInfo *v = &app.view;
    float top = y;
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    if (v->serial == 0) {
        draw_text(col.x, y, zoom, COL_DIM, 255, "read a tag first");
        return line;
    }
    float half = (col.w - U(8)) / 2;
    button((SDL_FRect){col.x, y, half, U(28)}, "MEMORY MAP", ICON_MEMORY, app.mem_view == 0 ? B_ON : B_GHOST, A_MEM_VIEW, 0);
    button((SDL_FRect){col.x + half + U(8), y, half, U(28)}, "NDEF BYTES", ICON_RAW, app.mem_view == 1 ? B_ON : B_GHOST, A_MEM_VIEW, 1);
    y += U(36);
    char text[160];
    if (app.mem_view == 1) {
        SDL_snprintf(text, sizeof text, "NDEF message: %d bytes", v->ndef_length);
        draw_text(col.x, y, zoom, COL_WHITE, 255, text);
        y += line + U(4);
        int per_row = SDL_clamp((int)((col.w / cw - 6) / 4), 4, 16);
        per_row = per_row >= 8 ? 8 : 4;
        for (int i = 0; i < v->ndef_length; i += per_row) {
            if (y + line >= app.body.y && y <= app.body.y + app.body.h) {
                char hex[64], ascii[20];
                int n = SDL_min(per_row, v->ndef_length - i);
                for (int k = 0; k < n; k++) ascii[k] = v->ndef[i + k] >= 0x20 && v->ndef[i + k] < 0x7F ? (char)v->ndef[i + k] : '.';
                ascii[n] = '\0';
                SDL_snprintf(text, sizeof text, "%04X", i);
                draw_text(col.x, y, zoom, COL_DIM, 255, text);
                draw_text(col.x + cw * 5, y, zoom, COL_TEXT, 255, hex_string(v->ndef + i, n, ' ', hex, sizeof hex));
                draw_text(col.x + cw * (5 + per_row * 3), y, zoom, COL_DIM, 255, ascii);
            }
            y += line;
        }
        return y - top + U(10);
    }
    if (v->memory_kind == MEM_NONE || v->memory_units == 0) {
        draw_wrapped(col.x, y, zoom, COL_DIM, 255, "This tag's memory is not readable as pages or blocks here. The NDEF bytes are in the other view.",
                     (int)(col.w / cw), line, true);
        return y - top + line * 3;
    }
    SDL_snprintf(text, sizeof text, "%s: %d of %d %s, %d bytes each", v->chip, v->memory_units, v->total_units, v->unit_size == 4 ? "pages" : "blocks", v->unit_size);
    y += (float)draw_wrapped(col.x, y, zoom, COL_WHITE, 255, text, (int)(col.w / cw), line, true) * line + U(4);
    /* legend */
    float x = col.x;
    for (int r = 0; r < REGION_COUNT; r++) {
        if (r == REGION_DYNLOCK) continue;
        float w = text_width(region_name(r), zoom) + U(14);
        if (x + w > col.x + col.w) {
            x = col.x;
            y += line + U(2);
        }
        fill_rect((SDL_FRect){x, y + cw / 4, U(6), cw / 2}, region_colors[r], 255);
        draw_text(x + U(9), y, zoom, COL_DIM, 255, region_name(r));
        x += w;
    }
    y += line + U(8);
    if (v->memory_kind == MEM_TYPE2) {
        draw_text(col.x, y, zoom, COL_DIM, 255, "tap a user data page to edit it");
        y += line + U(4);
    }
    bool wide = v->unit_size == 16;
    float row_h = line + U(6);
    for (int u = 0; u < v->memory_units; u++) {
        if (y + row_h >= app.body.y && y <= app.body.y + app.body.h) {
            int region = v->region[u];
            Uint32 color = region_colors[region];
            const Uint8 *bytes = v->memory + u * v->unit_size;
            SDL_FRect r = {col.x, y, col.w, row_h - U(2)};
            if (pressed(A_PAGE, u)) fill_rect(r, COL_PANEL2, 255);
            fill_rect((SDL_FRect){col.x, y, U(2), r.h}, color, 255);
            SDL_snprintf(text, sizeof text, "%s%02X", wide ? "B" : "p", u);
            draw_text(col.x + U(6), y + U(3), zoom, COL_DIM, 255, text);
            char hex[64];
            if (region == REGION_UNREAD) SDL_strlcpy(hex, wide ? "-- -- -- -- (no key)" : "?? ?? ?? ??", sizeof hex);
            else hex_string(bytes, v->unit_size, wide && col.w / cw < 56 ? 0 : ' ', hex, sizeof hex);
            draw_text_fit(col.x + U(6) + cw * 4, y + U(3), zoom, color, 255, hex, (int)((col.w - U(6)) / cw) - 4);
            if (!wide && region != REGION_UNREAD) {
                char ascii[5];
                for (int k = 0; k < 4; k++) ascii[k] = bytes[k] >= 0x20 && bytes[k] < 0x7F ? (char)bytes[k] : '.';
                ascii[4] = '\0';
                draw_text(col.x + U(6) + cw * 17, y + U(3), zoom, COL_DIM, 255, ascii);
                if (col.w / cw > 30) draw_text(col.x + U(6) + cw * 23, y + U(3), zoom, COL_FAINT, 255, region_name(region));
            }
            hit(r, A_PAGE, u);
        }
        y += row_h;
    }
    return y - top + U(10);
}

/* ================================================================ TASKS */

static float draw_tasks(SDL_FRect col, float y)
{
    float top = y;
    static const char *const sections[3] = {"TAG TASKS", "VIRTUAL TAG", "SETTINGS"};
    int section = -1;
    for (int t = 0; t < T_COUNT; t++) {
        if (tasks[t].section != section) {
            section = tasks[t].section;
            y += section ? U(6) : 0;
            y = section_title(col.x, y, col.w, sections[section]);
        }
        char hint[96];
        SDL_strlcpy(hint, tasks[t].hint, sizeof hint);
        if (t == T_VIRTUAL) SDL_snprintf(hint, sizeof hint, "%s: an NTAG215 simulated in memory", virtual_mode() ? "ON" : "OFF");
        if (t == T_SOUND) SDL_strlcpy(hint, sound_enabled() ? "ON" : "OFF", sizeof hint);
        if (t == T_EFFECTS) SDL_snprintf(hint, sizeof hint, "%s: rain, scanlines, glitches", g.effects ? "ON" : "OFF");
        if (t == T_TEXT_SMALLER || t == T_TEXT_BIGGER) SDL_snprintf(hint, sizeof hint, "now %dx", g.zoom);
        float rh;
        draw_info_row(col.x, y, col.w, tasks[t].icon, tasks[t].color, tasks[t].title, hint, 1, A_TASK, t, &rh);
        y += rh;
    }
    return y - top + U(10);
}

/* ================================================================ LOG */

static float draw_log(SDL_FRect col, float y)
{
    float top = y;
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    float half = (col.w - U(8)) / 2;
    button((SDL_FRect){col.x, y, half, U(28)}, "CLEAR", ICON_TRASH, B_GHOST, A_LOG_CLEAR, 0);
    button((SDL_FRect){col.x + half + U(8), y, half, U(28)}, "COPY ALL", ICON_COPY, B_GHOST, A_LOG_COPY, 0);
    y += U(36);
    int columns = (int)(col.w / cw) - 5;
    SDL_LockMutex(shared.lock);
    app.seen_log = shared.log_total;
    for (int i = 0; i < shared.log_count; i++) {
        const LogLine *l = &shared.log[(shared.log_first + i) % LOG_LINES];
        if (y + line >= app.body.y && y <= app.body.y + app.body.h) {
            Uint32 color = ink_color(l->ink);
            draw_text(col.x, y, zoom, l->ink == INK_TX || l->ink == INK_RX ? color : COL_AMBER, 255, l->key);
            /* new lines are typed out */
            int shown = (int)((g.now - l->time) / 3);
            char text[sizeof l->text];
            SDL_strlcpy(text, l->text, sizeof text);
            if (shown < (int)SDL_strlen(text)) text[SDL_max(shown, 0)] = '\0';
            draw_text_fit(col.x + cw * 5, y, zoom, color, 255, text, columns);
        }
        y += line;
    }
    SDL_UnlockMutex(shared.lock);
    return y - top + U(10);
}

/* ================================================================ overlays */

static void dim_background(void)
{
    fill_rect((SDL_FRect){0, 0, g.w, g.h}, 0x000000, 170);
    hit((SDL_FRect){0, 0, g.w, g.h}, A_CLOSE_OVERLAY, 0);
}

static SDL_FRect overlay_panel(float height, Uint32 accent)
{
    SDL_FRect col = column();
    float t = ease_out((float)(g.now - app.overlay_time) / 180.0f);
    float w = SDL_min(col.w, U(420));
    height = SDL_min(height, g.safe.h - U(20));
    SDL_FRect r = {col.x + (col.w - w) / 2, g.safe.y + (g.safe.h - height) / 2 + (1 - t) * U(30), w, height};
    panel(r, accent);
    hit(r, A_BLOCK, 0);
    return r;
}

static void draw_menu(void)
{
    dim_background();
    float item_h = U(36);
    SDL_FRect r = overlay_panel(U(46) + item_h * (float)app.menu_count + U(8), COL_GREEN);
    draw_text(r.x + U(12), r.y + U(12), g.zoom_small, COL_GREEN, 255, app.menu_title);
    float y = r.y + U(36);
    for (int i = 0; i < app.menu_count; i++) {
        SDL_FRect b = {r.x + U(10), y, r.w - U(20), item_h - U(5)};
        button(b, app.menu[i].label, app.menu[i].icon, app.menu[i].color == COL_RED ? B_DANGER : app.menu[i].color == COL_DIM ? B_GHOST : B_NORMAL, A_MENU_ITEM, i);
        y += item_h;
    }
}

static void draw_form(void)
{
    fill_rect((SDL_FRect){0, 0, g.w, g.h}, 0x000000, 190);
    SDL_FRect col = column();
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    float field_h = U(30);
    float height = U(44) + (float)app.field_count * (line + field_h + U(8)) + (app.form_error[0] ? line * 2 : 0) + U(48);
    /* at the top: the keyboard covers the bottom of the screen */
    float t = ease_out((float)(g.now - app.overlay_time) / 180.0f);
    SDL_FRect r = {col.x, g.safe.y + U(8) - (1 - t) * U(30), col.w, height};
    panel(r, COL_GREEN);
    hit(r, A_BLOCK, 0);
    draw_text(r.x + U(12), r.y + U(12), zoom, COL_GREEN, 255, app.form_title);
    float y = r.y + U(34);
    for (int i = 0; i < app.field_count; i++) {
        Field *f = &app.fields[i];
        draw_text(r.x + U(12), y, zoom, COL_DIM, 255, f->label);
        y += line;
        SDL_FRect box = {r.x + U(12), y, r.w - U(24), field_h};
        bool focused = i == app.focus;
        fill_rect(box, COL_BG, 255);
        outline(box, focused ? COL_GREEN : COL_FAINT, 255);
        float ty = box.y + (field_h - cw) / 2;
        int fit = (int)((box.w - U(16)) / cw);
        if (f->type == F_TEXT) {
            const char *text = f->text;
            int length = utf8_length(text);
            /* show the end of long text, where the cursor is */
            const char *start = text;
            for (int skip = length - (fit - 1); skip > 0 && *start; skip--) {
                do start++; while ((*start & 0xC0) == 0x80);
            }
            float w = draw_text(box.x + U(8), ty, zoom, COL_WHITE, 255, start);
            if (focused && (g.now / 450) % 2 == 0) fill_rect((SDL_FRect){box.x + U(8) + w + U(1), ty, cw * 0.6f, cw}, COL_GREEN, 255);
            if (focused) SDL_SetTextInputArea(g.window, &(SDL_Rect){(int)box.x, (int)box.y, (int)box.w, (int)box.h}, 0);
            hit(box, A_FIELD, i);
        } else if (f->type == F_CHOICE) {
            char text[96];
            SDL_snprintf(text, sizeof text, "< %s >", f->choices[*f->choice]);
            draw_text_fit(box.x + U(8), ty, zoom, COL_CYAN, 255, text, fit);
            hit(box, A_CHOICE, i);
        } else {
            char text[96];
            SDL_snprintf(text, sizeof text, "[%c] %s", *f->toggle ? 'X' : ' ', *f->toggle ? "yes" : "no");
            draw_text(box.x + U(8), ty, zoom, *f->toggle ? COL_AMBER : COL_DIM, 255, text);
            hit(box, A_CHOICE, i);
        }
        y += field_h + U(8);
    }
    if (app.form_error[0]) {
        y += (float)draw_wrapped(r.x + U(12), y, zoom, COL_RED, 255, app.form_error, (int)((r.w - U(24)) / cw), line, true) * line;
    }
    float third = (r.w - U(24) - U(12)) / 3;
    button((SDL_FRect){r.x + U(12), y + U(4), third, U(32)}, "PASTE", ICON_COPY, B_GHOST, A_FORM_PASTE, 0);
    button((SDL_FRect){r.x + U(12) + third + U(6), y + U(4), third, U(32)}, "CANCEL", ICON_CROSS, B_GHOST, A_CLOSE_OVERLAY, 0);
    button((SDL_FRect){r.x + U(12) + 2 * (third + U(6)), y + U(4), third, U(32)}, "OK", ICON_CHECK, B_PRIMARY, A_FORM_OK, 0);
}

static void draw_picker(void)
{
    dim_background();
    int kinds = REC_KIND_COUNT - 1; /* not RAW */
    int per_row = 3;
    float cell = U(70);
    int rows = (kinds + per_row - 1) / per_row;
    SDL_FRect r = overlay_panel(U(44) + cell * (float)rows + U(10), COL_GREEN);
    draw_text(r.x + U(12), r.y + U(12), g.zoom_small, COL_GREEN, 255, "ADD A RECORD");
    float cw = (r.w - U(20)) / (float)per_row;
    for (int k = 0; k < kinds; k++) {
        SDL_FRect c = {r.x + U(10) + cw * (float)(k % per_row), r.y + U(36) + cell * (float)(k / per_row), cw - U(6), cell - U(6)};
        bool down = pressed(A_PICK, k);
        fill_rect(c, down ? COL_GREEN : COL_PANEL2, down ? 255 : 230);
        outline(c, COL_FAINT, 255);
        Uint32 ink = down ? COL_BG : COL_GREEN;
        draw_icon(record_icon(k), c.x + (c.w - U(20)) / 2, c.y + U(10), U(20), ink, 255);
        const char *name = record_kind_name(k);
        int fit = (int)((c.w - U(4)) / char_w(g.zoom_small));
        char cut[32];
        SDL_strlcpy(cut, name, sizeof cut);
        if (utf8_length(cut) > fit) cut[SDL_max(fit, 1)] = '\0';
        draw_text_center(c.x + c.w / 2, c.y + U(38), g.zoom_small, down ? COL_BG : COL_TEXT, 255, cut);
        hit(c, A_PICK, k);
    }
}

static void draw_confirm(void)
{
    fill_rect((SDL_FRect){0, 0, g.w, g.h}, 0x200006, 200);
    hit((SDL_FRect){0, 0, g.w, g.h}, A_BLOCK, 0);
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    SDL_FRect col = column();
    float w = SDL_min(col.w, U(420));
    int columns = (int)((w - U(28)) / cw);
    int lines = draw_wrapped(0, 0, zoom, 0, 0, app.confirm_text, columns, line, false);
    SDL_FRect r = overlay_panel(U(110) + (float)lines * line + U(100), COL_RED);
    outline(r, COL_RED, (Uint8)(120 + 120 * SDL_sinf((float)g.now / 120.0f)));
    bool blink = (g.now / 300) % 2 == 0;
    draw_icon(ICON_WARN, r.x + U(14), r.y + U(14), U(26), blink ? COL_RED : COL_AMBER, 255);
    draw_glitch_text(r.x + U(50), r.y + U(16), g.zoom, COL_RED, app.confirm_title);
    draw_text(r.x + U(50), r.y + U(18) + lh(g.zoom), zoom, COL_AMBER, 255, "IRREVERSIBLE ON A REAL TAG");
    float y = r.y + U(64);
    draw_wrapped(r.x + U(14), y, zoom, COL_WHITE, 255, app.confirm_text, columns, line, true);
    y += (float)lines * line + U(14);
    SDL_FRect hold = {r.x + U(14), y, r.w - U(28), U(44)};
    fill_rect(hold, 0x2a0008, 255);
    fill_rect((SDL_FRect){hold.x, hold.y, hold.w * app.hold, hold.h}, COL_RED, 255);
    outline(hold, COL_RED, 255);
    char label[64];
    if (app.holding) SDL_snprintf(label, sizeof label, "KEEP HOLDING... %d%%", (int)(app.hold * 100));
    else SDL_strlcpy(label, "HOLD 3 S TO CONFIRM", sizeof label);
    draw_text_center(hold.x + hold.w / 2, hold.y + (hold.h - cw) / 2, zoom, app.hold > 0.5f ? COL_WHITE : COL_RED, 255, label);
    hit(hold, A_HOLD, 0);
    y += hold.h + U(10);
    button((SDL_FRect){r.x + U(14), y, r.w - U(28), U(32)}, "CANCEL", ICON_CROSS, B_GHOST, A_CLOSE_OVERLAY, 0);
}

static void draw_details(void)
{
    dim_background();
    SDL_FRect col = column();
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    SDL_FRect r = overlay_panel(g.safe.h - U(40), COL_CYAN);
    draw_text(r.x + U(12), r.y + U(12), zoom, COL_CYAN, 255, app.details_title);
    SDL_FRect text = {r.x + U(12), r.y + U(34), r.w - U(24), r.h - U(84)};
    SDL_Rect clip = {(int)text.x, (int)text.y, (int)text.w, (int)text.h};
    set_clip(&clip);
    int columns = (int)(text.w / cw);
    int lines = draw_wrapped(text.x, text.y - app.details_scroll, zoom, COL_TEXT, 255, app.details, columns, line, true);
    set_clip(NULL);
    float max_scroll = SDL_max(0.0f, (float)lines * line - text.h);
    app.details_scroll = SDL_clamp(app.details_scroll, 0, max_scroll);
    float half = (r.w - U(30)) / 2;
    button((SDL_FRect){r.x + U(12), r.y + r.h - U(44), half, U(32)}, "COPY", ICON_COPY, B_GHOST, A_DETAILS_COPY, 0);
    button((SDL_FRect){r.x + U(18) + half, r.y + r.h - U(44), half, U(32)}, "CLOSE", ICON_CROSS, B_NORMAL, A_CLOSE_OVERLAY, 0);
    (void)col;
}

static void draw_editor(void)
{
    fill_rect((SDL_FRect){0, 0, g.w, g.h}, COL_BG, 255);
    hit((SDL_FRect){0, 0, g.w, g.h}, A_BLOCK, 0);
    SDL_FRect col = column();
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    float y = g.safe.y + U(10);
    draw_glitch_text(col.x, y, g.zoom, COL_GREEN, "IMAGE EDITOR");
    y += lh(g.zoom) + U(2);
    char text[160];
    Uint32 size_color = ed.size_bytes < 0 ? COL_RED : ed.size_bytes > 888 ? COL_RED : ed.size_bytes > 496 ? COL_AMBER : COL_GREEN;
    SDL_snprintf(text, sizeof text, "%dx%d  %d colours  PNG %d B", ed.art.width, ed.art.height, 1 << ed.art.depth, ed.size_bytes);
    draw_text(col.x, y, zoom, size_color, 255, text);
    y += line;
    const char *fits = ed.size_bytes <= 0 ? "too big" : ed.size_bytes + 40 <= 137 ? "fits NTAG213, 215, 216" : ed.size_bytes + 40 <= 496 ? "fits NTAG215 and 216" : ed.size_bytes + 40 <= 868 ? "fits NTAG216 only" : "too big for NTAG tags";
    draw_text(col.x, y, zoom, COL_DIM, 255, fits);
    y += line + U(6);

    /* the canvas: as big as the space allows, keeping the art's shape */
    float tools_h = U(4 * 38 + 10);
    float avail_h = g.safe.y + g.safe.h - y - tools_h;
    float scale = SDL_min(col.w / (float)ed.art.width, avail_h / (float)ed.art.height);
    SDL_FRect canvas = {col.x + (col.w - ed.art.width * scale) / 2, y, ed.art.width * scale, ed.art.height * scale};
    ed.canvas = canvas;
    draw_art(&ed.art, canvas, true);
    brackets((SDL_FRect){canvas.x - U(4), canvas.y - U(4), canvas.w + U(8), canvas.h + U(8)}, U(10), COL_GREEN, 255);
    y = canvas.y + canvas.h + U(12);

    float gap = U(6);
    float bw = (col.w - 3 * gap) / 4, bh = U(32);
    /* row 1: tools and colours */
    static const char *const tool_names[3] = {"PEN", "ERASE", "FILL"};
    static const int tool_icons[3] = {ICON_PEN, ICON_TRASH, ICON_FORMAT};
    for (int i = 0; i < 3; i++) button((SDL_FRect){col.x + (bw + gap) * (float)i, y, bw, bh}, tool_names[i], tool_icons[i], ed.tool == i ? B_ON : B_GHOST, A_ART_TOOL, i);
    int colours = 1 << ed.art.depth;
    float sw = (bw - U(2) * (float)(colours - 1)) / (float)colours;
    for (int i = 0; i < colours; i++) {
        SDL_FRect s = {col.x + (bw + gap) * 3 + (sw + U(2)) * (float)i, y, sw, bh};
        fill_rect(s, art_color(ed.art.palette, ed.art.depth, i), 255);
        outline(s, ed.color == i && ed.tool != 1 ? COL_WHITE : COL_DIM, 255);
        if (ed.color == i && ed.tool != 1) outline((SDL_FRect){s.x + 2, s.y + 2, s.w - 4, s.h - 4}, COL_BG, 255);
        hit(s, A_ART_COLOR, i);
    }
    y += bh + gap;
    /* row 2: size, colours, palette, invert */
    SDL_snprintf(text, sizeof text, "%dPX", SDL_max(ed.art.width, ed.art.height));
    button((SDL_FRect){col.x, y, bw, bh}, text, ICON_SIZE, B_NORMAL, A_ART_SIZE, 0);
    button((SDL_FRect){col.x + (bw + gap), y, bw, bh}, ed.art.depth == 1 ? "2 COL" : "4 COL", ICON_IMAGE, B_NORMAL, A_ART_DEPTH, 0);
    static const char *const palette_names[PALETTE_COUNT] = {"GREEN", "MONO", "AMBER", "CYAN"};
    button((SDL_FRect){col.x + (bw + gap) * 2, y, bw, bh}, palette_names[ed.art.palette], ICON_EYE, B_NORMAL, A_ART_PALETTE, 0);
    button((SDL_FRect){col.x + (bw + gap) * 3, y, bw, bh}, "INVERT", ICON_BOLT, B_NORMAL, A_ART_INVERT, 0);
    y += bh + gap;
    /* row 3: picture import and its settings */
    button((SDL_FRect){col.x, y, bw * 2 + gap, bh}, "IMPORT PICTURE", ICON_IMAGE, B_NORMAL, A_ART_IMPORT, 0);
    button((SDL_FRect){col.x + (bw + gap) * 2, y, bw, bh}, ed.dither ? "DITHER" : "FLAT", ICON_RAW, ed.rgba ? (ed.dither ? B_ON : B_GHOST) : B_GHOST, A_ART_DITHER, 0);
    float half = (bw - U(4)) / 2;
    button((SDL_FRect){col.x + (bw + gap) * 3, y, half, bh}, "-", -1, ed.rgba ? B_NORMAL : B_GHOST, A_ART_CONTRAST, 0);
    button((SDL_FRect){col.x + (bw + gap) * 3 + half + U(4), y, half, bh}, "+", -1, ed.rgba ? B_NORMAL : B_GHOST, A_ART_CONTRAST, 1);
    y += bh + gap;
    /* row 4 */
    button((SDL_FRect){col.x, y, bw, bh}, "CLEAR", ICON_CROSS, B_GHOST, A_ART_CLEAR, 0);
    button((SDL_FRect){col.x + bw + gap, y, bw, bh}, "CANCEL", ICON_CROSS, B_GHOST, A_CLOSE_OVERLAY, 0);
    button((SDL_FRect){col.x + (bw + gap) * 2, y, bw * 2 + gap, bh}, ed.target >= 0 ? "SAVE RECORD" : "ADD RECORD", ICON_CHECK, B_PRIMARY, A_ART_SAVE, 0);
    (void)cw;
}

/* The job panel: waiting for a tag (radar), working (progress), then the result. */
static void draw_job(void)
{
    SDL_LockMutex(shared.lock);
    int state = shared.state, kind = shared.job.kind, repeat_count = shared.repeat_count;
    bool repeat = shared.job.repeat, ok = shared.ok;
    float progress = shared.progress;
    char step[sizeof shared.step], result[sizeof shared.result];
    SDL_strlcpy(step, shared.step, sizeof step);
    SDL_strlcpy(result, shared.result, sizeof result);
    int bytes = shared.job.ndef_length;
    SDL_UnlockMutex(shared.lock);
    if (state == STATE_IDLE) {
        app.job_ui = false;
        return;
    }
    if (state != app.seen_state) {
        app.seen_state = state;
        app.state_time = g.now;
    }
    fill_rect((SDL_FRect){0, 0, g.w, g.h}, 0x000000, 185);
    hit((SDL_FRect){0, 0, g.w, g.h}, A_BLOCK, 0);
    Uint32 accent = state == STATE_DONE ? (ok ? COL_GREEN : COL_RED) : virtual_mode() ? COL_VIOLET : COL_GREEN;
    SDL_FRect r = overlay_panel(U(360), accent);
    int zoom = g.zoom_small;
    float cw = char_w(zoom), line = lh(zoom);
    char title[96];
    if (app.copy_flow && kind == JOB_WRITE) SDL_snprintf(title, sizeof title, "COPY // %d B", bytes);
    else if (kind == JOB_WRITE) SDL_snprintf(title, sizeof title, "WRITE // %d B", bytes);
    else SDL_snprintf(title, sizeof title, "%s", job_name(kind));
    for (char *c = title; *c; c++) *c = (char)SDL_toupper((unsigned char)*c);
    draw_glitch_text(r.x + U(14), r.y + U(14), g.zoom, accent, title);
    float y = r.y + U(18) + lh(g.zoom);
    float cx = r.x + r.w / 2;
    if (state == STATE_ARMED) {
        float radius = SDL_min(r.w * 0.3f, U(80));
        draw_radar(cx, y + radius + U(8), radius, accent);
        draw_icon(ICON_TAG, cx - U(10), y + radius + U(8) - U(10), U(20), accent, 255);
        y += radius * 2 + U(22);
        const char *what = app.copy_flow && kind == JOB_COPY_SOURCE ? "HOLD THE TAG TO COPY FROM" : app.copy_flow ? "HOLD A TAG TO WRITE THE COPY" : "HOLD A TAG TO THE PHONE";
        draw_text_center(cx, y, zoom, COL_WHITE, 255, what);
        y += line;
        if (repeat) {
            char count[64];
            SDL_snprintf(count, sizeof count, "%d tag(s) done, next one...", repeat_count);
            draw_text_center(cx, y, zoom, COL_CYAN, 255, count);
        }
        y += line + U(6);
        if (g.now - app.last_ping > 1500) {
            sfx(SFX_PING);
            app.last_ping = g.now;
        }
    } else if (state == STATE_RUNNING) {
        y += U(10);
        /* a segmented bar */
        int segments = 24;
        float sw = (r.w - U(28)) / (float)segments;
        for (int i = 0; i < segments; i++) {
            bool on = (float)i < progress * (float)segments;
            fill_rect((SDL_FRect){r.x + U(14) + sw * (float)i, y, sw - U(2), U(14)}, on ? accent : COL_FAINT, 255);
        }
        y += U(22);
        char percent[32];
        SDL_snprintf(percent, sizeof percent, "%3d%%", (int)(progress * 100));
        draw_text(r.x + U(14), y, g.zoom, COL_WHITE, 255, percent);
        y += lh(g.zoom) + U(4);
        draw_text_fit(r.x + U(14), y, zoom, COL_TEXT, 255, step, (int)((r.w - U(28)) / cw));
        y += line + U(10);
        /* a stream of bytes, for the show */
        for (int i = 0; i < 6; i++) {
            char hex[64];
            Uint8 bytes_line[8];
            for (int k = 0; k < 8; k++) bytes_line[k] = (Uint8)SDL_rand(256);
            hex_string(bytes_line, 8, ' ', hex, sizeof hex);
            draw_text_fit(r.x + U(14), y, zoom, COL_DIM, (Uint8)(200 - i * 30), hex, (int)((r.w - U(28)) / cw));
            y += line;
        }
    } else {
        /* the stamp grows in */
        float t = ease_out((float)(g.now - app.state_time) / 250.0f);
        int big = SDL_max(1, (int)SDL_roundf((float)(g.zoom * 2) * (0.6f + 0.4f * t)));
        const char *stamp = ok ? "[ OK ]" : "[ FAIL ]";
        float sy = y + U(20);
        draw_glitch_text(cx - text_width(stamp, big) / 2, sy, big, accent, stamp);
        y = sy + char_w(big) + U(20);
        int lines = draw_wrapped(r.x + U(14), y, zoom, COL_WHITE, 255, result, (int)((r.w - U(28)) / cw), line, true);
        y += (float)lines * line + U(10);
        if (ok && g.now - app.state_time > 2200 && !app.copy_flow) {
            tag_cancel();
            app.job_ui = false;
        }
    }
    float by = r.y + r.h - U(46);
    if (state == STATE_ARMED && virtual_mode()) {
        float half = (r.w - U(34)) / 2;
        button((SDL_FRect){r.x + U(14), by, half, U(34)}, "TAP VIRTUAL", ICON_GHOST, B_PRIMARY, A_VIRTUAL_TAP, 0);
        button((SDL_FRect){r.x + U(20) + half, by, half, U(34)}, "CANCEL", ICON_CROSS, B_GHOST, A_JOB_CANCEL, 0);
    } else if (state == STATE_ARMED) {
        button((SDL_FRect){r.x + U(14), by, r.w - U(28), U(34)}, repeat ? "STOP" : "CANCEL", ICON_CROSS, B_GHOST, A_JOB_CANCEL, 0);
    } else if (state == STATE_DONE) {
        button((SDL_FRect){r.x + U(14), by, r.w - U(28), U(34)}, "CLOSE", ICON_CHECK, B_NORMAL, A_JOB_CLOSE, 0);
    }
}

static const char *const boot_lines[] = {
    APP_NAME " v" APP_VERSION " // nfc toolkit",
    "[ ok ] rf frontend ......... 13.56 MHz",
    "[ ok ] iso14443 a/b  felica  iso15693",
    "[ ok ] ndef codec + png encoder",
    "[ ok ] secp128r1 signature engine",
    "[ ok ] audio synth ......... 44.1 kHz",
    "[ ok ] tag thread online",
};

static void draw_boot(void)
{
    float t = (float)(g.now - app.boot_time);
    if (t > 2300) {
        app.boot = false;
        glitch(180);
        return;
    }
    Uint8 alpha = t > 2000 ? (Uint8)(255 * (1 - (t - 2000) / 300)) : 255;
    fill_rect((SDL_FRect){0, 0, g.w, g.h}, COL_BG, alpha);
    hit((SDL_FRect){0, 0, g.w, g.h}, A_BOOT_SKIP, 0);
    SDL_FRect col = column();
    int zoom = g.zoom_small;
    float line = lh(zoom), y = g.safe.y + g.safe.h * 0.3f;
    static int typed_lines = 0;
    for (int i = 0; i < (int)SDL_arraysize(boot_lines); i++) {
        float start = (float)i * 230.0f;
        if (t < start) break;
        int chars = (int)((t - start) / 9.0f);
        char text[96];
        SDL_strlcpy(text, boot_lines[i], sizeof text);
        if (chars < (int)SDL_strlen(text)) text[chars] = '\0';
        Uint32 color = i == 0 ? COL_WHITE : SDL_strncmp(text, "[ ok ]", 6) == 0 ? COL_GREEN : COL_TEXT;
        draw_text(col.x, y, i == 0 ? g.zoom : zoom, color, alpha, text);
        y += i == 0 ? lh(g.zoom) + U(6) : line;
        if (i >= typed_lines) {
            typed_lines = i + 1;
            sfx(SFX_TYPE);
        }
    }
    if ((g.now / 300) % 2 == 0) draw_text(col.x, y + U(4), zoom, COL_GREEN, alpha, "> _");
}

/* ================================================================ one frame */

static void draw_frame(void)
{
    hit_count = 0;
    gfx_begin();
    draw_rain();

    float body_top = g.safe.y + top_height() + tabs_height();
    float body_bottom = g.safe.y + g.safe.h - status_height();
    app.body = (SDL_FRect){0, body_top, g.w, body_bottom - body_top};
    SDL_FRect col = column();
    SDL_Rect clip = {0, (int)body_top, (int)g.w, (int)(body_bottom - body_top)};
    set_clip(&clip);
    /* switching tabs: the new one slides in */
    float t = ease_out((float)(g.now - app.tab_time) / 220.0f);
    float slide = (1 - t) * U(36) * (app.tab >= app.previous_tab ? 1.0f : -1.0f);
    col.x += slide;
    float y = body_top + U(10) - app.scroll[app.tab];
    float height = 0;
    switch (app.tab) {
        case TAB_READ: height = draw_read(col, y, app.status); break;
        case TAB_WRITE: height = draw_write(col, y); break;
        case TAB_MEM: height = draw_mem(col, y); break;
        case TAB_TASKS: height = draw_tasks(col, y); break;
        default: height = draw_log(col, y); break;
    }
    app.content[app.tab] = height + U(20);
    if (app.tab == TAB_LOG && app.log_follow) app.scroll[TAB_LOG] = SDL_max(0.0f, app.content[TAB_LOG] - app.body.h);
    set_clip(NULL);
    /* a scroll bar when it scrolls */
    float view = body_bottom - body_top;
    if (app.content[app.tab] > view) {
        float bar = view * view / app.content[app.tab];
        float pos = body_top + (view - bar) * app.scroll[app.tab] / (app.content[app.tab] - view);
        fill_rect((SDL_FRect){g.safe.x + g.safe.w - U(3), pos, U(2), bar}, COL_DIM, 200);
    }

    draw_top();
    draw_tabs();
    draw_status();

    if (app.toast_until > g.now) {
        int zoom = g.zoom_small;
        float w = text_width(app.toast, zoom) + U(24);
        SDL_FRect r = {g.w / 2 - w / 2, body_bottom - U(40), w, U(28)};
        fill_rect(r, COL_PANEL2, 245);
        outline(r, COL_GREEN, 255);
        draw_text(r.x + U(12), r.y + (r.h - char_w(zoom)) / 2, zoom, COL_WHITE, 255, app.toast);
    }

    switch (app.overlay) {
        case OV_MENU: draw_menu(); break;
        case OV_FORM: draw_form(); break;
        case OV_PICKER: draw_picker(); break;
        case OV_CONFIRM: draw_confirm(); break;
        case OV_DETAILS: draw_details(); break;
        case OV_IMAGE: draw_editor(); break;
        default: break;
    }
    if (app.job_ui) draw_job();
    if (app.boot) draw_boot();

    gfx_end();
    SDL_memcpy(hits_drawn, hits, sizeof(Hit) * (size_t)hit_count);
    hits_drawn_count = hit_count;
}

/* ================================================================ input */

static void switch_tab(int tab)
{
    if (tab == app.tab) {
        app.scroll[tab] = 0;
        return;
    }
    app.previous_tab = app.tab;
    app.tab = tab;
    app.tab_time = g.now;
    sfx(SFX_TAB);
    if (tab == TAB_LOG) app.log_follow = true;
}

static void do_action(int action, int arg)
{
    app.press_action = action;
    app.press_arg = arg;
    app.press_time = g.now;
    if (action >= A_ART_TOOL && action <= A_ART_SAVE) {
        editor_action(action, arg);
        return;
    }
    switch (action) {
        case A_TAB: switch_tab(arg); break;
        case A_SOUND:
            sound_enable(!sound_enabled());
            sfx(SFX_CLICK);
            break;
        case A_VIRTUAL_TAP: virtual_tap(); break;
        case A_NFC_SETTINGS: tag_open_settings(); break;
        case A_USE_VIRTUAL:
            SDL_LockMutex(shared.lock);
            shared.virtual_mode = true;
            SDL_UnlockMutex(shared.lock);
            sfx(SFX_CLICK);
            break;
        case A_ROW:
            if (arg < app.view.row_count) {
                menu_begin(MENU_ROW, arg, app.view.rows[arg].key);
                if (arg == app.view.card_row && app.view.card_number[0]) {
                    bool shown = SDL_strcmp(app.view.rows[arg].value, app.view.card_number) == 0;
                    menu_add(M_REVEAL, ICON_EYE, shown ? "Hide the card number" : "Show the full card number", COL_AMBER);
                }
                menu_add(M_COPY, ICON_COPY, "Copy to clipboard", COL_GREEN);
                menu_add(M_DETAILS, ICON_EYE, "View in full", COL_GREEN);
                menu_add(M_CANCEL, ICON_CROSS, "Cancel", COL_DIM);
                open_overlay(OV_MENU);
            }
            break;
        case A_RECORD:
            if (arg < app.view.record_count) {
                const Record *r = &app.view.records[arg];
                char link_text[256], title[64];
                SDL_snprintf(title, sizeof title, "RECORD %d // %s", arg + 1, record_kind_name(r->kind));
                menu_begin(MENU_RECORD, arg, title);
                if (record_link(r, link_text, sizeof link_text)) menu_add(M_OPEN, ICON_LINK, "Open", COL_GREEN);
                menu_add(M_DETAILS, ICON_EYE, "View details + hex", COL_GREEN);
                menu_add(M_COPY, ICON_COPY, "Copy to clipboard", COL_GREEN);
                menu_add(M_EDIT, ICON_PEN, "Edit a copy in WRITE", COL_GREEN);
                menu_add(M_CANCEL, ICON_CROSS, "Cancel", COL_DIM);
                open_overlay(OV_MENU);
            }
            break;
        case A_LOAD_TO_WRITE:
            app.list_count = 0;
            for (int i = 0; i < app.view.record_count; i++) list_add(&app.view.records[i]);
            app.list_version++;
            switch_tab(TAB_WRITE);
            toast("%d record(s) ready to edit", app.view.record_count);
            break;
        case A_COPY_UID:
            if (app.view.uid[0]) {
                SDL_SetClipboardText(app.view.uid);
                toast("serial number copied");
                sfx(SFX_CLICK);
            }
            break;
        case A_ADD:
            open_overlay(OV_PICKER);
            break;
        case A_OPTIONS:
            menu_begin(MENU_OPTIONS, 0, "WRITE OPTIONS");
            menu_add(M_LOAD, ICON_DOWN, "Load records from the last tag", COL_GREEN);
            if (app.use_password) menu_add(M_NO_PASSWORD, ICON_UNLOCK, "Stop using the password", COL_GREEN);
            else menu_add(M_PASSWORD, ICON_KEY, "Password for protected tags", COL_GREEN);
            menu_add(M_CLEAR, ICON_TRASH, "Clear the list", COL_AMBER);
            menu_add(M_CANCEL, ICON_CROSS, "Cancel", COL_DIM);
            open_overlay(OV_MENU);
            break;
        case A_WRITE: start_write(); break;
        case A_TOGGLE_LOCK:
            app.lock_after = !app.lock_after;
            sfx(app.lock_after ? SFX_DENIED : SFX_CLICK);
            if (app.lock_after) toast("tags will be READ-ONLY after writing");
            break;
        case A_TOGGLE_BATCH:
            app.batch = !app.batch;
            sfx(SFX_CLICK);
            if (app.batch) toast("batch: keeps writing tag after tag");
            break;
        case A_ITEM:
            if (arg < app.list_count) {
                char title[64];
                SDL_snprintf(title, sizeof title, "RECORD %d // %s", arg + 1, record_kind_name(app.list[arg].kind));
                menu_begin(MENU_ITEM, arg, title);
                if (app.list[arg].kind != REC_RAW) menu_add(M_EDIT, ICON_PEN, "Edit", COL_GREEN);
                menu_add(M_DETAILS, ICON_EYE, "View details + hex", COL_GREEN);
                if (arg > 0) menu_add(M_UP, ICON_UP, "Move up", COL_GREEN);
                if (arg + 1 < app.list_count) menu_add(M_DOWN, ICON_DOWN, "Move down", COL_GREEN);
                menu_add(M_DUPLICATE, ICON_COPY, "Duplicate", COL_GREEN);
                menu_add(M_DELETE, ICON_TRASH, "Delete", COL_RED);
                menu_add(M_CANCEL, ICON_CROSS, "Cancel", COL_DIM);
                open_overlay(OV_MENU);
            }
            break;
        case A_MEM_VIEW:
            app.mem_view = arg;
            sfx(SFX_CLICK);
            break;
        case A_PAGE: {
            TagInfo *v = &app.view;
            if (v->memory_kind != MEM_TYPE2) break;
            if (arg < v->user_first || arg > v->user_last || v->region[arg] != REGION_DATA) {
                toast("page %02X is %s: not editable here", arg, region_name(v->region[arg]));
                sfx(SFX_DENIED);
                break;
            }
            char title[48];
            hex_string(v->memory + arg * 4, 4, ' ', form_text[0], FIELD_SIZE);
            SDL_snprintf(title, sizeof title, "WRITE PAGE %02X", arg);
            form_begin(FORM_PAGE, arg, title);
            field_text("4 bytes in hex", form_text[0], 16, SDL_TEXTINPUT_TYPE_TEXT_USERNAME);
            form_open();
            break;
        }
        case A_TASK: run_task(arg); break;
        case A_LOG_CLEAR:
            SDL_LockMutex(shared.lock);
            shared.log_count = 0;
            shared.log_first = 0;
            SDL_UnlockMutex(shared.lock);
            app.scroll[TAB_LOG] = 0;
            sfx(SFX_CLICK);
            break;
        case A_LOG_COPY: {
            static char text[LOG_LINES * 140];
            size_t used = 0;
            SDL_LockMutex(shared.lock);
            for (int i = 0; i < shared.log_count && used + 140 < sizeof text; i++) {
                const LogLine *l = &shared.log[(shared.log_first + i) % LOG_LINES];
                used += (size_t)SDL_snprintf(text + used, sizeof text - used, "%-5s %s\n", l->key, l->text);
            }
            SDL_UnlockMutex(shared.lock);
            SDL_SetClipboardText(text);
            toast("log copied");
            break;
        }
        case A_MENU_ITEM:
            if (arg < app.menu_count) menu_choose(app.menu[arg].code);
            break;
        case A_CLOSE_OVERLAY:
            if (app.overlay == OV_IMAGE) {
                image_free(ed.rgba);
                ed.rgba = NULL;
            }
            close_overlay();
            sfx(SFX_CLICK);
            break;
        case A_FIELD:
            focus_field(arg);
            break;
        case A_CHOICE: {
            Field *f = &app.fields[arg];
            if (f->type == F_CHOICE) *f->choice = (*f->choice + 1) % f->choice_count;
            else *f->toggle = !*f->toggle;
            sfx(SFX_CLICK);
            break;
        }
        case A_FORM_OK: form_ok(); break;
        case A_FORM_PASTE:
            if (app.focus >= 0 && app.fields[app.focus].type == F_TEXT && SDL_HasClipboardText()) {
                char *clip = SDL_GetClipboardText();
                Field *f = &app.fields[app.focus];
                SDL_strlcat(f->text, clip, f->size);
                SDL_free(clip);
                sfx(SFX_KEY);
            }
            break;
        case A_PICK:
            close_overlay();
            if (arg == REC_IMAGE) {
                open_editor(-1, NULL);
            } else {
                Record r;
                record_init(&r, arg);
                edit_record(-1, &r);
            }
            break;
        case A_DETAILS_COPY:
            SDL_SetClipboardText(app.details);
            toast("copied");
            break;
        case A_JOB_CANCEL:
            tag_cancel();
            app.job_ui = false;
            app.copy_flow = false;
            sfx(SFX_CLICK);
            break;
        case A_JOB_CLOSE:
            tag_cancel();
            app.job_ui = false;
            app.copy_flow = false;
            sfx(SFX_CLICK);
            break;
        case A_BOOT_SKIP:
            app.boot_time = g.now - 2000;
            break;
        default:
            break;
    }
}

static const Hit *hit_at(float x, float y)
{
    for (int i = hits_drawn_count - 1; i >= 0; i--) {
        SDL_FPoint p = {x, y};
        if (SDL_PointInRectFloat(&p, &hits_drawn[i].r)) return &hits_drawn[i];
    }
    return NULL;
}

static void scroll_by(float pixels)
{
    if (app.overlay == OV_DETAILS) {
        app.details_scroll += pixels;
        return;
    }
    float max = SDL_max(0.0f, app.content[app.tab] - app.body.h);
    app.scroll[app.tab] = SDL_clamp(app.scroll[app.tab] + pixels, 0, max);
    if (app.tab == TAB_LOG) app.log_follow = app.scroll[app.tab] >= max - U(4);
}

static void pointer_down(float x, float y)
{
    app.down = true;
    app.down_x = app.last_x = x;
    app.down_y = app.last_y = y;
    app.travel = 0;
    app.down_time = g.now;
    app.scrolling = false;
    const Hit *h = hit_at(x, y);
    if (h && h->action == A_HOLD) {
        app.holding = true;
        sfx(SFX_ALARM);
    }
    if (app.overlay == OV_IMAGE && !app.job_ui) {
        SDL_FPoint p = {x, y};
        if (SDL_PointInRectFloat(&p, &ed.canvas)) {
            ed.painting = true;
            editor_paint(x, y, true);
            sfx(SFX_KEY);
        }
    }
}

static void pointer_move(float x, float y)
{
    if (!app.down) return;
    float dy = app.last_y - y;
    app.travel += SDL_fabsf(x - app.last_x) + SDL_fabsf(dy);
    app.last_x = x;
    app.last_y = y;
    if (ed.painting) {
        if (ed.tool != 2) editor_paint(x, y, false);
        return;
    }
    if (app.holding) return;
    if (app.travel > U(10)) app.scrolling = true;
    if (app.scrolling && (app.overlay == OV_NONE || app.overlay == OV_DETAILS) && !app.job_ui) scroll_by(dy);
}

static void pointer_up(float x, float y)
{
    if (!app.down) return;
    app.down = false;
    app.holding = false;
    if (ed.painting) {
        ed.painting = false;
        return;
    }
    if (app.travel < U(10)) {
        const Hit *h = hit_at(x, y);
        if (h && h->action != A_HOLD && h->action != A_BLOCK) do_action(h->action, h->arg);
    }
}

static void text_typed(const char *text)
{
    if (app.overlay != OV_FORM || app.focus < 0) return;
    Field *f = &app.fields[app.focus];
    if (f->type != F_TEXT) return;
    SDL_strlcat(f->text, text, f->size);
    sfx(SFX_KEY);
}

static void backspace(void)
{
    if (app.overlay != OV_FORM || app.focus < 0 || app.fields[app.focus].type != F_TEXT) return;
    char *text = app.fields[app.focus].text;
    size_t n = SDL_strlen(text);
    while (n > 0) {
        n--;
        if (((unsigned char)text[n] & 0xC0) != 0x80) break;
    }
    text[n] = '\0';
    sfx(SFX_KEY);
}

static bool back(void)
{
    if (app.job_ui) {
        do_action(A_JOB_CANCEL, 0);
        return true;
    }
    if (app.overlay != OV_NONE) {
        do_action(A_CLOSE_OVERLAY, 0);
        return true;
    }
    if (app.tab != TAB_READ) {
        switch_tab(TAB_READ);
        return true;
    }
    return false;
}

/* ================================================================ things the tag thread did */

static void follow_tag_thread(void)
{
    SDL_LockMutex(shared.lock);
    int serial = shared.info.serial, done = shared.done_count, done_kind = shared.done_kind;
    bool ok = shared.ok;
    int state = shared.state;
    if (serial != app.view_serial) {
        app.view = shared.info;
        app.view_serial = serial;
    }
    int log_total = shared.log_total;
    SDL_UnlockMutex(shared.lock);

    static int last_serial = 0;
    if (serial != last_serial) {
        last_serial = serial;
        app.reveal_time = g.now;
        app.scroll[TAB_READ] = 0;
        glitch(160);
        if (!app.job_ui && app.overlay == OV_NONE) switch_tab(TAB_READ);
    }
    if (done != app.seen_done) {
        app.seen_done = done;
        glitch(ok ? 120 : 300);
        if (!app.job_ui && state == STATE_DONE) tag_cancel(); /* nobody is watching: no result panel */
        if (ok && done_kind == JOB_COPY_SOURCE && app.copy_flow) {
            /* step two of a copy: write what was read to other tags */
            Job job;
            SDL_zero(job);
            job.kind = JOB_WRITE;
            SDL_LockMutex(shared.lock);
            job.ndef_length = shared.copy_length;
            SDL_memcpy(job.ndef, shared.copy, (size_t)shared.copy_length);
            SDL_UnlockMutex(shared.lock);
            job.repeat = true;
            submit(&job);
        }
        if (done_kind == JOB_RAW && ok) toast("answer in the LOG");
    }
    /* a soft tick for new trace lines */
    static int last_log = 0;
    if (log_total != last_log) {
        if (g.now - app.last_type_sound > 60 && app.tab == TAB_LOG) {
            sfx(SFX_TYPE);
            app.last_type_sound = g.now;
        }
        last_log = log_total;
        if (app.tab == TAB_LOG && app.log_follow) app.scroll[TAB_LOG] = SDL_max(0.0f, app.content[TAB_LOG] - app.body.h);
    }
}

/* ================================================================ main */

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0"); /* fingers come as finger events only */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *window;
    SDL_Renderer *renderer;
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    gfx_init(window, renderer);
    sound_init();
    dialog_lock = SDL_CreateMutex();
    tag_init();
    app.status = tag_status();
    app.status_time = SDL_GetTicks();
    app.boot = true;
    app.boot_time = SDL_GetTicks();
    app.press_action = A_NONE;
    sfx(SFX_BOOT);

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
                    gfx_layout();
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) {
                        if (!back()) running = false;
                    } else if (event.key.key == SDLK_BACKSPACE) {
                        backspace();
                    } else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER) {
                        if (app.overlay == OV_FORM) {
                            int next = -1;
                            for (int i = app.focus + 1; i < app.field_count && next < 0; i++) {
                                if (app.fields[i].type == F_TEXT) next = i;
                            }
                            if (next >= 0) focus_field(next);
                            else form_ok();
                        }
                    } else if (event.key.key == SDLK_DOWN) {
                        scroll_by(U(40));
                    } else if (event.key.key == SDLK_UP) {
                        scroll_by(-U(40));
                    } else if (event.key.key == SDLK_V && (event.key.mod & SDL_KMOD_CTRL)) {
                        do_action(A_FORM_PASTE, 0);
                    }
                    break;
                case SDL_EVENT_TEXT_INPUT:
                    text_typed(event.text.text);
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    scroll_by(-event.wheel.y * U(40));
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (event.button.which != SDL_TOUCH_MOUSEID) pointer_down(event.button.x * SDL_GetWindowPixelDensity(window), event.button.y * SDL_GetWindowPixelDensity(window));
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    if (event.motion.which != SDL_TOUCH_MOUSEID) pointer_move(event.motion.x * SDL_GetWindowPixelDensity(window), event.motion.y * SDL_GetWindowPixelDensity(window));
                    break;
                case SDL_EVENT_MOUSE_BUTTON_UP:
                    if (event.button.which != SDL_TOUCH_MOUSEID) pointer_up(event.button.x * SDL_GetWindowPixelDensity(window), event.button.y * SDL_GetWindowPixelDensity(window));
                    break;
                case SDL_EVENT_FINGER_DOWN:
                    pointer_down(event.tfinger.x * g.w, event.tfinger.y * g.h);
                    break;
                case SDL_EVENT_FINGER_MOTION:
                    pointer_move(event.tfinger.x * g.w, event.tfinger.y * g.h);
                    break;
                case SDL_EVENT_FINGER_UP:
                    pointer_up(event.tfinger.x * g.w, event.tfinger.y * g.h);
                    break;
                case SDL_EVENT_DID_ENTER_FOREGROUND:
                    app.status_time = 0; /* back from the settings: NFC may be on now */
                    break;
                default:
                    break;
            }
        }

        /* NFC can be switched on and off at any time: check twice a second. */
        Uint64 now = SDL_GetTicks();
        if (now - app.status_time >= 500) {
            app.status_time = now;
            int current = tag_status();
            if (current == NFC_ENABLED && app.status != NFC_ENABLED) current = tag_restart();
            app.status = current;
        }

        /* holding a dangerous button */
        if (app.overlay == OV_CONFIRM) {
            if (app.holding) {
                app.hold += g.dt / 3.0f;
                if (g.now - app.last_alarm > 200) {
                    sfx(SFX_ALARM);
                    app.last_alarm = g.now;
                }
                if (app.hold >= 1.0f) {
                    app.holding = false;
                    close_overlay();
                    submit(&app.pending);
                }
            } else {
                app.hold = SDL_max(0.0f, app.hold - g.dt * 2.0f);
            }
        }
        if (app.overlay == OV_IMAGE) editor_import_check();
        follow_tag_thread();
        draw_frame();
    }

    tag_quit();
    sound_quit();
    for (int i = 0; i < 8; i++) {
        if (pictures[i].texture) SDL_DestroyTexture(pictures[i].texture);
    }
    image_free(ed.rgba);
    SDL_DestroyMutex(dialog_lock);
    gfx_quit();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
