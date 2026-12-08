/*
 * NDEF, the NFC Forum Data Exchange Format: what phones read from a tag.
 *
 * A message is a list of records. Each record starts with a header byte
 *
 *     MB ME CF SR IL TNF(3)    message begin, message end, chunk, short record, ID present
 *
 * then the type length, the payload length (1 byte if SR, else 4), the ID length (if IL),
 * the type ("T", "U", "text/vcard"...), the ID and the payload. This file builds records
 * from the fields of the WRITE screen and turns the records of a tag back into fields.
 * Plain C: nothing here talks to a tag.
 */
#include "tagshell.h"

enum { TNF_EMPTY, TNF_WELL_KNOWN, TNF_MIME, TNF_ABSOLUTE_URI, TNF_EXTERNAL, TNF_UNKNOWN, TNF_UNCHANGED };

/* ---------------------------------------------------------------- what each kind of record holds */

static const struct {
    const char *name;
    const char *hint;
    int icon;
    int fields;
    const char *labels[FIELDS];
    int inputs[FIELDS];
} kinds[REC_KIND_COUNT] = {
    [REC_TEXT] = {"Text", "Plain text, with its language", ICON_TEXT, 2, {"Text", "Language (en, pt...)"},
                  {SDL_TEXTINPUT_TYPE_TEXT, SDL_TEXTINPUT_TYPE_TEXT_USERNAME}},
    [REC_URL] = {"URL", "A web address or any URI", ICON_LINK, 1, {"URL"}, {SDL_TEXTINPUT_TYPE_TEXT_USERNAME}},
    [REC_PHONE] = {"Phone", "Calls a number", ICON_PHONE, 1, {"Phone number"}, {SDL_TEXTINPUT_TYPE_NUMBER}},
    [REC_EMAIL] = {"E-mail", "Starts an e-mail", ICON_MAIL, 3, {"To", "Subject", "Message"},
                   {SDL_TEXTINPUT_TYPE_TEXT_EMAIL, SDL_TEXTINPUT_TYPE_TEXT, SDL_TEXTINPUT_TYPE_TEXT}},
    [REC_SMS] = {"SMS", "Starts a text message", ICON_SMS, 2, {"Phone number", "Message"},
                 {SDL_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT}},
    [REC_GEO] = {"Location", "Opens a map at a point", ICON_GEO, 2, {"Latitude", "Longitude"},
                 {SDL_TEXTINPUT_TYPE_TEXT_USERNAME, SDL_TEXTINPUT_TYPE_TEXT_USERNAME}},
    [REC_WIFI] = {"Wi-Fi network", "Joins a network (Android)", ICON_WIFI, 2, {"Network name (SSID)", "Password"},
                  {SDL_TEXTINPUT_TYPE_TEXT_USERNAME, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE}},
    [REC_CONTACT] = {"Contact", "A business card (vCard)", ICON_CONTACT, 4, {"Name", "Phone", "E-mail", "Company"},
                     {SDL_TEXTINPUT_TYPE_TEXT_NAME, SDL_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT_EMAIL, SDL_TEXTINPUT_TYPE_TEXT}},
    [REC_APP] = {"Application", "Opens an Android app", ICON_APP, 1, {"Package name"}, {SDL_TEXTINPUT_TYPE_TEXT_USERNAME}},
    [REC_IMAGE] = {"Image", "A tiny picture (PNG)", ICON_IMAGE, 0, {""}, {0}},
    [REC_MIME] = {"Custom data", "Any MIME type with text", ICON_MIME, 2, {"MIME type", "Content"},
                  {SDL_TEXTINPUT_TYPE_TEXT_USERNAME, SDL_TEXTINPUT_TYPE_TEXT}},
    [REC_BLUETOOTH] = {"Bluetooth", "Pairs a device", ICON_BLUETOOTH, 2, {"MAC address", "Device name"},
                       {SDL_TEXTINPUT_TYPE_TEXT_USERNAME, SDL_TEXTINPUT_TYPE_TEXT}},
    [REC_RAW] = {"Raw record", "Kept byte for byte", ICON_RAW, 0, {""}, {0}},
};

static const char *const wifi_names[WIFI_COUNT] = {"Open (no password)", "WPA2-Personal", "WPA/WPA2-Personal"};

const char *record_kind_name(int kind) { return kind >= 0 && kind < REC_KIND_COUNT ? kinds[kind].name : "?"; }
const char *record_kind_hint(int kind) { return kind >= 0 && kind < REC_KIND_COUNT ? kinds[kind].hint : ""; }
int record_field_count(int kind) { return kinds[kind].fields; }
const char *record_field_label(int kind, int field) { return kinds[kind].labels[field]; }
int record_field_input(int kind, int field) { return kinds[kind].inputs[field]; }
int record_icon(int kind) { return kinds[kind].icon; }

const char *const *record_option_names(int kind, int *count)
{
    if (kind == REC_WIFI) {
        *count = WIFI_COUNT;
        return wifi_names;
    }
    *count = 0;
    return NULL;
}

void record_init(Record *record, int kind)
{
    SDL_zerop(record);
    record->kind = kind;
    if (kind == REC_TEXT) SDL_strlcpy(record->field[1], "en", FIELD_SIZE);
    if (kind == REC_URL) SDL_strlcpy(record->field[0], "https://", FIELD_SIZE);
    if (kind == REC_WIFI) record->option = WIFI_WPA2;
    if (kind == REC_MIME) SDL_strlcpy(record->field[0], "text/plain", FIELD_SIZE);
    if (kind == REC_IMAGE) art_clear(&record->art, 32, 32, 1, PALETTE_PHOSPHOR);
}

/* ---------------------------------------------------------------- small helpers */

/* A growing byte buffer that refuses to overflow. */
typedef struct {
    Uint8 *data;
    int length, max;
    bool overflow;
} Buffer;

static void put(Buffer *b, const void *bytes, int length)
{
    if (length < 0 || b->length + length > b->max) {
        b->overflow = true;
        return;
    }
    SDL_memcpy(b->data + b->length, bytes, (size_t)length);
    b->length += length;
}

static void put_byte(Buffer *b, Uint8 byte) { put(b, &byte, 1); }
static void put_text(Buffer *b, const char *text) { put(b, text, (int)SDL_strlen(text)); }

static void put_u16(Buffer *b, int value)
{
    put_byte(b, (Uint8)(value >> 8));
    put_byte(b, (Uint8)value);
}

/* Wi-Fi Simple Configuration attribute: 2-byte type, 2-byte length, value. */
static void put_attribute(Buffer *b, int type, const void *value, int length)
{
    put_u16(b, type);
    put_u16(b, length);
    put(b, value, length);
}

/* Percent-encoding for the query part of mailto: and sms: URIs. */
static void put_escaped(Buffer *b, const char *text)
{
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0'; c++) {
        if (SDL_isalnum(*c) || SDL_strchr("-_.~", *c) != NULL) {
            put_byte(b, *c);
        } else {
            char code[3] = {'%', hex[*c >> 4], hex[*c & 15]};
            put(b, code, 3);
        }
    }
}

static void unescape(const char *in, size_t length, char *out, size_t size)
{
    size_t o = 0;
    for (size_t i = 0; i < length && o + 1 < size; i++) {
        if (in[i] == '%' && i + 2 < length + 0 && SDL_isxdigit((unsigned char)in[i + 1]) && SDL_isxdigit((unsigned char)in[i + 2])) {
            char code[3] = {in[i + 1], in[i + 2], 0};
            out[o++] = (char)SDL_strtol(code, NULL, 16);
            i += 2;
        } else {
            out[o++] = in[i] == '+' ? ' ' : in[i];
        }
    }
    out[o] = '\0';
}

/* Copies bytes as text, replacing control characters, never cutting a UTF-8 character. */
static void bytes_to_text(const Uint8 *bytes, int length, char *out, size_t size)
{
    size_t o = 0;
    for (int i = 0; i < length && o + 1 < size; i++) {
        Uint8 c = bytes[i];
        out[o++] = (c < 0x20 && c != '\n' && c != '\r' && c != '\t') || c == 0x7F ? '.' : (char)c;
    }
    out[o] = '\0';
    /* drop a partial character at the end */
    while (o > 0 && ((Uint8)out[o - 1] & 0xC0) == 0x80) o--;
    if (o > 0 && ((Uint8)out[o - 1] & 0xC0) == 0xC0) out[o - 1] = '\0';
}

/* The NFC Forum URI record abbreviates the start of the URI with one byte. */
static const char *const uri_prefixes[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:", "ftp://anonymous:anonymous@",
    "ftp://ftp.", "ftps://", "sftp://", "smb://", "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:",
    "rtsp://", "urn:", "pop:", "sip:", "sips:", "tftp:", "btspp://", "btl2cap://", "btgoep://", "tcpobex://",
    "irdaobex://", "file://", "urn:epc:id:", "urn:epc:tag:", "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:",
};

static void put_uri(Buffer *b, const char *uri)
{
    int best = 0;
    size_t best_length = 0;
    for (int i = 1; i < (int)SDL_arraysize(uri_prefixes); i++) {
        size_t n = SDL_strlen(uri_prefixes[i]);
        if (n > best_length && SDL_strncasecmp(uri, uri_prefixes[i], n) == 0) {
            best = i;
            best_length = n;
        }
    }
    put_byte(b, (Uint8)best);
    put_text(b, uri + best_length);
}

/* "AA:BB:CC:DD:EE:FF" into 6 bytes. */
static bool parse_mac(const char *text, Uint8 mac[6])
{
    Uint8 bytes[8];
    int count = parse_hex(text, bytes, 8);
    if (count != 6) return false;
    SDL_memcpy(mac, bytes, 6);
    return true;
}

static bool is_number(const char *text)
{
    char *end = NULL;
    SDL_strtod(text, &end);
    return end != text && *end == '\0';
}

/* The URL field, with https:// added when no scheme was typed. */
static void full_url(const char *typed, char *out, size_t size)
{
    while (*typed == ' ') typed++;
    if (SDL_strstr(typed, ":") == NULL) SDL_snprintf(out, size, "https://%s", typed);
    else SDL_strlcpy(out, typed, size);
}

/* ---------------------------------------------------------------- fields -> payload */

int record_payload(const Record *record, Uint8 *tnf, char *type, size_t type_size, Uint8 *out, int max)
{
    Buffer b = {out, 0, max, false};
    const char (*f)[FIELD_SIZE] = record->field;
    if (record->keep_raw || record->kind == REC_RAW) {
        *tnf = record->tnf;
        SDL_strlcpy(type, record->type, type_size);
        put(&b, record->raw, record->raw_length);
        return b.overflow ? -1 : b.length;
    }
    *tnf = TNF_WELL_KNOWN;
    type[0] = '\0';
    char uri[FIELD_SIZE * 4];
    switch (record->kind) {
        case REC_TEXT: {
            /* status byte: bit 7 = UTF-16 (we write UTF-8), bits 5..0 = length of the language code */
            const char *language = f[1][0] ? f[1] : "en";
            size_t n = SDL_min(SDL_strlen(language), 63);
            SDL_strlcpy(type, "T", type_size);
            put_byte(&b, (Uint8)n);
            put(&b, language, (int)n);
            put_text(&b, f[0]);
            break;
        }
        case REC_URL:
            full_url(f[0], uri, sizeof uri);
            SDL_strlcpy(type, "U", type_size);
            put_uri(&b, uri);
            break;
        case REC_PHONE:
            SDL_snprintf(uri, sizeof uri, "tel:%s", f[0]);
            SDL_strlcpy(type, "U", type_size);
            put_uri(&b, uri);
            break;
        case REC_EMAIL: {
            SDL_strlcpy(type, "U", type_size);
            Uint8 query[FIELD_SIZE * 8];
            Buffer q = {query, 0, sizeof query, false};
            put_text(&q, "mailto:");
            put_text(&q, f[0]);
            if (f[1][0]) {
                put_text(&q, "?subject=");
                put_escaped(&q, f[1]);
            }
            if (f[2][0]) {
                put_text(&q, f[1][0] ? "&body=" : "?body=");
                put_escaped(&q, f[2]);
            }
            put_byte(&q, 0);
            if (q.overflow) return -1;
            put_uri(&b, (const char *)query);
            break;
        }
        case REC_SMS: {
            SDL_strlcpy(type, "U", type_size);
            Uint8 query[FIELD_SIZE * 8];
            Buffer q = {query, 0, sizeof query, false};
            put_text(&q, "sms:");
            put_text(&q, f[0]);
            if (f[1][0]) {
                put_text(&q, "?body=");
                put_escaped(&q, f[1]);
            }
            put_byte(&q, 0);
            if (q.overflow) return -1;
            put_uri(&b, (const char *)query);
            break;
        }
        case REC_GEO:
            SDL_snprintf(uri, sizeof uri, "geo:%s,%s", f[0], f[1]);
            SDL_strlcpy(type, "U", type_size);
            put_uri(&b, uri);
            break;
        case REC_WIFI: {
            /* Wi-Fi Simple Configuration "Credential", the format Android joins networks from. */
            static const int auth[WIFI_COUNT] = {0x0001, 0x0020, 0x0022};    /* open, WPA2-PSK, WPA/WPA2-PSK */
            static const int crypt[WIFI_COUNT] = {0x0001, 0x0008, 0x000C};   /* none, AES, AES+TKIP */
            int option = SDL_clamp(record->option, 0, WIFI_COUNT - 1);
            Uint8 credential[FIELD_SIZE * 2 + 64];
            Buffer c = {credential, 0, sizeof credential, false};
            Uint8 one = 1, broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, v[2];
            put_attribute(&c, 0x1026, &one, 1); /* network index */
            put_attribute(&c, 0x1045, f[0], (int)SDL_strlen(f[0]));
            v[0] = (Uint8)(auth[option] >> 8), v[1] = (Uint8)auth[option];
            put_attribute(&c, 0x1003, v, 2);
            v[0] = (Uint8)(crypt[option] >> 8), v[1] = (Uint8)crypt[option];
            put_attribute(&c, 0x100F, v, 2);
            put_attribute(&c, 0x1027, option == WIFI_OPEN ? "" : f[1], option == WIFI_OPEN ? 0 : (int)SDL_strlen(f[1]));
            put_attribute(&c, 0x1020, broadcast, 6);
            if (c.overflow) return -1;
            *tnf = TNF_MIME;
            SDL_strlcpy(type, "application/vnd.wfa.wsc", type_size);
            Uint8 version = 0x10;
            put_attribute(&b, 0x104A, &version, 1);
            put_attribute(&b, 0x100E, credential, c.length);
            break;
        }
        case REC_CONTACT:
            *tnf = TNF_MIME;
            SDL_strlcpy(type, "text/vcard", type_size);
            put_text(&b, "BEGIN:VCARD\r\nVERSION:3.0\r\n");
            put_text(&b, "FN:");
            put_text(&b, f[0]);
            put_text(&b, "\r\n");
            if (f[1][0]) {
                put_text(&b, "TEL:");
                put_text(&b, f[1]);
                put_text(&b, "\r\n");
            }
            if (f[2][0]) {
                put_text(&b, "EMAIL:");
                put_text(&b, f[2]);
                put_text(&b, "\r\n");
            }
            if (f[3][0]) {
                put_text(&b, "ORG:");
                put_text(&b, f[3]);
                put_text(&b, "\r\n");
            }
            put_text(&b, "END:VCARD\r\n");
            break;
        case REC_APP:
            /* Android Application Record: Android opens (or offers to install) this package. */
            *tnf = TNF_EXTERNAL;
            SDL_strlcpy(type, "android.com:pkg", type_size);
            put_text(&b, f[0]);
            break;
        case REC_IMAGE: {
            *tnf = TNF_MIME;
            SDL_strlcpy(type, "image/png", type_size);
            if (record->raw_length > 0) { /* a picture read from a tag and not edited */
                put(&b, record->raw, record->raw_length);
            } else {
                int n = art_encode_png(&record->art, out, max);
                if (n < 0) return -1;
                b.length = n;
            }
            break;
        }
        case REC_MIME:
            *tnf = TNF_MIME;
            SDL_strlcpy(type, f[0][0] ? f[0] : "text/plain", type_size);
            put_text(&b, f[1]);
            break;
        case REC_BLUETOOTH: {
            /* Bluetooth OOB: total length (LE), address (reversed), then EIR fields: here the name. */
            Uint8 mac[6] = {0};
            parse_mac(f[0], mac);
            *tnf = TNF_MIME;
            SDL_strlcpy(type, "application/vnd.bluetooth.ep.oob", type_size);
            int name = (int)SDL_min(SDL_strlen(f[1]), 240);
            int total = 2 + 6 + (name > 0 ? name + 2 : 0);
            put_byte(&b, (Uint8)total);
            put_byte(&b, (Uint8)(total >> 8));
            for (int i = 5; i >= 0; i--) put_byte(&b, mac[i]);
            if (name > 0) {
                put_byte(&b, (Uint8)(name + 1));
                put_byte(&b, 0x09); /* complete local name */
                put(&b, f[1], name);
            }
            break;
        }
        default:
            break;
    }
    return b.overflow ? -1 : b.length;
}

bool record_validate(const Record *record, char *error, size_t size)
{
    const char (*f)[FIELD_SIZE] = record->field;
    error[0] = '\0';
    if (record->keep_raw || record->kind == REC_RAW) return true;
    switch (record->kind) {
        case REC_TEXT:
            if (!f[0][0]) SDL_strlcpy(error, "type some text", size);
            break;
        case REC_URL:
            if (!f[0][0] || SDL_strcmp(f[0], "https://") == 0 || SDL_strcmp(f[0], "http://") == 0) SDL_strlcpy(error, "type an address", size);
            break;
        case REC_PHONE:
        case REC_SMS:
            if (!f[0][0]) SDL_strlcpy(error, "type a phone number", size);
            break;
        case REC_EMAIL:
            if (SDL_strchr(f[0], '@') == NULL) SDL_strlcpy(error, "the address needs an @", size);
            break;
        case REC_GEO:
            if (!is_number(f[0]) || !is_number(f[1]) || SDL_fabs(SDL_atof(f[0])) > 90 || SDL_fabs(SDL_atof(f[1])) > 180) {
                SDL_strlcpy(error, "latitude -90..90 and longitude -180..180, e.g. -23.55", size);
            }
            break;
        case REC_WIFI:
            if (!f[0][0]) SDL_strlcpy(error, "type the network name", size);
            else if (record->option != WIFI_OPEN && (SDL_strlen(f[1]) < 8 || SDL_strlen(f[1]) > 63)) SDL_strlcpy(error, "WPA passwords have 8 to 63 characters", size);
            break;
        case REC_CONTACT:
            if (!f[0][0]) SDL_strlcpy(error, "type a name", size);
            break;
        case REC_APP:
            if (SDL_strchr(f[0], '.') == NULL) SDL_strlcpy(error, "a package name looks like com.example.app", size);
            break;
        case REC_MIME:
            if (SDL_strchr(f[0], '/') == NULL) SDL_strlcpy(error, "a MIME type looks like text/plain", size);
            break;
        case REC_BLUETOOTH: {
            Uint8 mac[6];
            if (!parse_mac(f[0], mac)) SDL_strlcpy(error, "the address is 6 bytes, e.g. 00:11:22:AA:BB:CC", size);
            break;
        }
        default:
            break;
    }
    return error[0] == '\0';
}

/* ---------------------------------------------------------------- the message */

int ndef_encode(const Record *records, int count, Uint8 *out, int max)
{
    Buffer b = {out, 0, max, false};
    if (count == 0) {
        static const Uint8 empty[] = {0xD0, 0x00, 0x00}; /* MB ME SR, TNF empty */
        put(&b, empty, 3);
        return b.overflow ? -1 : b.length;
    }
    static Uint8 payload[NDEF_MAX];
    for (int i = 0; i < count; i++) {
        Uint8 tnf;
        char type[64];
        int length = record_payload(&records[i], &tnf, type, sizeof type, payload, sizeof payload);
        if (length < 0) return -1;
        int type_length = (int)SDL_strlen(type);
        bool short_record = length < 256;
        Uint8 header = (Uint8)((i == 0 ? 0x80 : 0) | (i == count - 1 ? 0x40 : 0) | (short_record ? 0x10 : 0) | (tnf & 7));
        put_byte(&b, header);
        put_byte(&b, (Uint8)type_length);
        if (short_record) {
            put_byte(&b, (Uint8)length);
        } else {
            put_byte(&b, (Uint8)(length >> 24));
            put_byte(&b, (Uint8)(length >> 16));
            put_byte(&b, (Uint8)(length >> 8));
            put_byte(&b, (Uint8)length);
        }
        put(&b, type, type_length);
        put(&b, payload, length);
    }
    return b.overflow ? -1 : b.length;
}

/* ---------------------------------------------------------------- payload -> fields */

/* "key=value" from a URI query: "?subject=Hi&body=..." */
static void query_value(const char *query, const char *key, char *out, size_t size)
{
    out[0] = '\0';
    size_t n = SDL_strlen(key);
    for (const char *p = query; p != NULL && *p != '\0';) {
        if (*p == '?' || *p == '&') p++;
        if (SDL_strncasecmp(p, key, n) == 0 && p[n] == '=') {
            const char *start = p + n + 1, *end = SDL_strchr(start, '&');
            unescape(start, end ? (size_t)(end - start) : SDL_strlen(start), out, size);
            return;
        }
        p = SDL_strchr(p, '&');
    }
}

static void decode_uri(Record *r, const char *uri)
{
    if (SDL_strncasecmp(uri, "tel:", 4) == 0) {
        r->kind = REC_PHONE;
        SDL_strlcpy(r->field[0], uri + 4, FIELD_SIZE);
    } else if (SDL_strncasecmp(uri, "mailto:", 7) == 0) {
        r->kind = REC_EMAIL;
        const char *q = SDL_strchr(uri, '?');
        size_t n = q ? (size_t)(q - uri - 7) : SDL_strlen(uri + 7);
        unescape(uri + 7, n, r->field[0], FIELD_SIZE);
        if (q) {
            query_value(q, "subject", r->field[1], FIELD_SIZE);
            query_value(q, "body", r->field[2], FIELD_SIZE);
        }
    } else if (SDL_strncasecmp(uri, "sms:", 4) == 0 || SDL_strncasecmp(uri, "smsto:", 6) == 0) {
        r->kind = REC_SMS;
        const char *start = SDL_strchr(uri, ':') + 1, *q = SDL_strchr(uri, '?');
        size_t n = q ? (size_t)(q - start) : SDL_strlen(start);
        unescape(start, n, r->field[0], FIELD_SIZE);
        if (q) query_value(q, "body", r->field[1], FIELD_SIZE);
    } else if (SDL_strncasecmp(uri, "geo:", 4) == 0) {
        r->kind = REC_GEO;
        const char *comma = SDL_strchr(uri + 4, ',');
        if (comma) {
            SDL_strlcpy(r->field[0], uri + 4, (size_t)SDL_min((size_t)(comma - uri - 4 + 1), (size_t)FIELD_SIZE));
            const char *end = comma + 1;
            while (*end && *end != ',' && *end != ';' && *end != '?') end++;
            SDL_strlcpy(r->field[1], comma + 1, (size_t)SDL_min((size_t)(end - comma), (size_t)FIELD_SIZE));
        } else {
            SDL_strlcpy(r->field[0], uri + 4, FIELD_SIZE);
        }
    } else {
        r->kind = REC_URL;
        SDL_strlcpy(r->field[0], uri, FIELD_SIZE);
    }
}

static void decode_wifi(Record *r, const Uint8 *p, int size, int depth)
{
    for (int i = 0; i + 4 <= size;) {
        int type = p[i] << 8 | p[i + 1], length = p[i + 2] << 8 | p[i + 3];
        const Uint8 *value = p + i + 4;
        if (i + 4 + length > size) break;
        if (type == 0x100E && depth < 2) decode_wifi(r, value, length, depth + 1);
        if (type == 0x1045) bytes_to_text(value, length, r->field[0], FIELD_SIZE);
        if (type == 0x1027) bytes_to_text(value, length, r->field[1], FIELD_SIZE);
        if (type == 0x1003 && length == 2) {
            int auth = value[0] << 8 | value[1];
            r->option = auth == 0x0001 ? WIFI_OPEN : auth == 0x0020 ? WIFI_WPA2 : WIFI_WPA_WPA2;
        }
        i += 4 + length;
    }
}

/* A vCard line "KEY;params:value" -> value, for the first line whose key matches. */
static void vcard_value(const char *card, const char *key, char *out, size_t size)
{
    out[0] = '\0';
    size_t n = SDL_strlen(key);
    for (const char *line = card; line != NULL && *line != '\0';) {
        if (SDL_strncasecmp(line, key, n) == 0 && (line[n] == ':' || line[n] == ';')) {
            const char *colon = SDL_strchr(line, ':');
            if (colon == NULL) return;
            const char *end = colon + 1;
            while (*end && *end != '\r' && *end != '\n') end++;
            SDL_strlcpy(out, colon + 1, SDL_min((size_t)(end - colon), size));
            return;
        }
        line = SDL_strchr(line, '\n');
        if (line) line++;
    }
}

static void decode_record(Record *r, int tnf, const char *type, const Uint8 *payload, int length)
{
    record_init(r, REC_RAW);
    r->keep_raw = true;
    r->tnf = (Uint8)tnf;
    SDL_strlcpy(r->type, type, sizeof r->type);
    r->raw_length = SDL_min(length, RECORD_RAW_MAX);
    SDL_memcpy(r->raw, payload, (size_t)r->raw_length);
    if (length > RECORD_RAW_MAX) return; /* too big to edit: keep it as a (cut) raw record */

    static char text[RECORD_RAW_MAX + 64];
    if (tnf == TNF_WELL_KNOWN && SDL_strcmp(type, "T") == 0 && length >= 1) {
        int language = payload[0] & 0x3F;
        if (1 + language > length) return;
        r->kind = REC_TEXT;
        bytes_to_text(payload + 1, language, r->field[1], FIELD_SIZE);
        if (payload[0] & 0x80) { /* UTF-16: keep the ASCII part, which covers most tags */
            int o = 0;
            const Uint8 *p = payload + 1 + language;
            int n = length - 1 - language;
            bool big_endian = !(n >= 2 && p[0] == 0xFF && p[1] == 0xFE);
            for (int i = (n >= 2 && (p[0] == 0xFF || p[0] == 0xFE)) ? 2 : 0; i + 1 < n && o + 1 < FIELD_SIZE; i += 2) {
                int unit = big_endian ? p[i] << 8 | p[i + 1] : p[i + 1] << 8 | p[i];
                r->field[0][o++] = unit >= 0x20 && unit < 0x7F ? (char)unit : '?';
            }
            r->field[0][o] = '\0';
        } else {
            bytes_to_text(payload + 1 + language, length - 1 - language, r->field[0], FIELD_SIZE);
        }
    } else if (tnf == TNF_WELL_KNOWN && SDL_strcmp(type, "U") == 0 && length >= 1) {
        const char *prefix = payload[0] < SDL_arraysize(uri_prefixes) ? uri_prefixes[payload[0]] : "";
        char rest[RECORD_RAW_MAX];
        bytes_to_text(payload + 1, length - 1, rest, sizeof rest);
        SDL_snprintf(text, sizeof text, "%s%s", prefix, rest);
        decode_uri(r, text);
    } else if (tnf == TNF_MIME && SDL_strcasecmp(type, "application/vnd.wfa.wsc") == 0) {
        r->kind = REC_WIFI;
        r->option = WIFI_WPA2;
        decode_wifi(r, payload, length, 0);
    } else if (tnf == TNF_MIME && (SDL_strcasecmp(type, "text/vcard") == 0 || SDL_strcasecmp(type, "text/x-vcard") == 0)) {
        r->kind = REC_CONTACT;
        bytes_to_text(payload, length, text, sizeof text);
        vcard_value(text, "FN", r->field[0], FIELD_SIZE);
        if (!r->field[0][0]) vcard_value(text, "N", r->field[0], FIELD_SIZE);
        vcard_value(text, "TEL", r->field[1], FIELD_SIZE);
        vcard_value(text, "EMAIL", r->field[2], FIELD_SIZE);
        vcard_value(text, "ORG", r->field[3], FIELD_SIZE);
    } else if (tnf == TNF_MIME && SDL_strncasecmp(type, "image/", 6) == 0) {
        r->kind = REC_IMAGE;
    } else if (tnf == TNF_MIME && SDL_strcasecmp(type, "application/vnd.bluetooth.ep.oob") == 0 && length >= 8) {
        r->kind = REC_BLUETOOTH;
        SDL_snprintf(r->field[0], FIELD_SIZE, "%02X:%02X:%02X:%02X:%02X:%02X", payload[7], payload[6], payload[5], payload[4], payload[3], payload[2]);
        for (int i = 8; i + 1 < length;) {
            int n = payload[i];
            if (n == 0 || i + 1 + n > length) break;
            if (payload[i + 1] == 0x09 || payload[i + 1] == 0x08) bytes_to_text(payload + i + 2, n - 1, r->field[1], FIELD_SIZE);
            i += 1 + n;
        }
    } else if (tnf == TNF_MIME && (SDL_strncasecmp(type, "text/", 5) == 0 || SDL_strstr(type, "json") || SDL_strstr(type, "xml"))) {
        r->kind = REC_MIME;
        SDL_strlcpy(r->field[0], type, FIELD_SIZE);
        bytes_to_text(payload, length, r->field[1], FIELD_SIZE);
    } else if (tnf == TNF_EXTERNAL && SDL_strcmp(type, "android.com:pkg") == 0) {
        r->kind = REC_APP;
        bytes_to_text(payload, length, r->field[0], FIELD_SIZE);
    } else if (tnf == TNF_ABSOLUTE_URI) {
        r->kind = REC_URL;
        SDL_strlcpy(r->field[0], type, FIELD_SIZE);
    }
}

int ndef_decode(const Uint8 *message, int length, Record *out, int max)
{
    int count = 0;
    for (int i = 0; i < length;) {
        if (i + 3 > length) return -1;
        Uint8 header = message[i];
        int tnf = header & 7, type_length = message[i + 1], pos = i + 2;
        Uint32 payload_length;
        if (header & 0x10) {
            payload_length = message[pos++];
        } else {
            if (pos + 4 > length) return -1;
            payload_length = (Uint32)message[pos] << 24 | (Uint32)message[pos + 1] << 16 | (Uint32)message[pos + 2] << 8 | message[pos + 3];
            pos += 4;
        }
        int id_length = 0;
        if (header & 0x08) {
            if (pos >= length) return -1;
            id_length = message[pos++];
        }
        if (payload_length > (Uint32)length || pos + type_length + id_length + (int)payload_length > length) return -1;
        char type[64];
        bytes_to_text(message + pos, SDL_min(type_length, 63), type, sizeof type);
        const Uint8 *payload = message + pos + type_length + id_length;
        if (tnf != TNF_EMPTY && count < max) decode_record(&out[count++], tnf, type, payload, (int)payload_length);
        i = pos + type_length + id_length + (int)payload_length;
        if (header & 0x40) break; /* message end */
    }
    return count;
}

/* ---------------------------------------------------------------- describing records */

static const char *tnf_label(int tnf)
{
    static const char *const names[8] = {"empty", "well-known", "MIME", "absolute URI", "external", "unknown", "unchanged", "reserved"};
    return names[tnf & 7];
}

void record_summary(const Record *r, char *title, size_t title_size, char *detail, size_t detail_size)
{
    static Uint8 payload[NDEF_MAX];
    Uint8 tnf;
    char type[64];
    int size = record_payload(r, &tnf, type, sizeof type, payload, sizeof payload);
    SDL_snprintf(title, title_size, "%s : %d bytes", record_kind_name(r->kind), SDL_max(size, 0));
    const char (*f)[FIELD_SIZE] = r->field;
    switch (r->kind) {
        case REC_TEXT: SDL_snprintf(detail, detail_size, "%s", f[0]); break;
        case REC_URL: {
            char uri[FIELD_SIZE + 16];
            full_url(f[0], uri, sizeof uri);
            SDL_snprintf(detail, detail_size, "%s", uri);
            break;
        }
        case REC_PHONE: SDL_snprintf(detail, detail_size, "tel:%s", f[0]); break;
        case REC_EMAIL: SDL_snprintf(detail, detail_size, "%s%s%s", f[0], f[1][0] ? "  re: " : "", f[1]); break;
        case REC_SMS: SDL_snprintf(detail, detail_size, "%s  \"%s\"", f[0], f[1]); break;
        case REC_GEO: SDL_snprintf(detail, detail_size, "%s, %s", f[0], f[1]); break;
        case REC_WIFI: SDL_snprintf(detail, detail_size, "%s  [%s]", f[0], wifi_names[SDL_clamp(r->option, 0, WIFI_COUNT - 1)]); break;
        case REC_CONTACT: SDL_snprintf(detail, detail_size, "%s  %s", f[0], f[1]); break;
        case REC_APP: SDL_snprintf(detail, detail_size, "%s", f[0]); break;
        case REC_IMAGE:
            if (r->raw_length > 0) SDL_snprintf(detail, detail_size, "%s, from a tag", r->type[0] ? r->type : "image");
            else SDL_snprintf(detail, detail_size, "%dx%d, %d colours, PNG", r->art.width, r->art.height, 1 << r->art.depth);
            break;
        case REC_MIME: SDL_snprintf(detail, detail_size, "%s: %s", f[0], f[1]); break;
        case REC_BLUETOOTH: SDL_snprintf(detail, detail_size, "%s  %s", f[0], f[1]); break;
        default: {
            char hex[64];
            SDL_snprintf(detail, detail_size, "%s \"%s\" %s", tnf_label(r->tnf), r->type, hex_string(r->raw, SDL_min(r->raw_length, 12), ' ', hex, sizeof hex));
            break;
        }
    }
}

void record_details(const Record *r, char *out, size_t size)
{
    static Uint8 payload[NDEF_MAX];
    Uint8 tnf;
    char type[64], hex[3 * 48 + 8];
    int length = record_payload(r, &tnf, type, sizeof type, payload, sizeof payload);
    size_t used = 0;
#define ADD(...) used += (size_t)SDL_snprintf(out + used, used < size ? size - used : 0, __VA_ARGS__)
    ADD("KIND     %s\n", record_kind_name(r->kind));
    ADD("TNF      %d (%s)\n", tnf, tnf_label(tnf));
    ADD("TYPE     \"%s\"\n", type);
    ADD("PAYLOAD  %d bytes\n", length);
    for (int i = 0; i < record_field_count(r->kind); i++) {
        if (r->field[i][0]) ADD("%-8.8s %s\n", record_field_label(r->kind, i), r->field[i]);
    }
    if (r->kind == REC_WIFI) ADD("SECURITY %s\n", wifi_names[SDL_clamp(r->option, 0, WIFI_COUNT - 1)]);
    ADD("\nHEX DUMP\n");
    for (int i = 0; i < length && i < 512; i += 8) {
        int n = SDL_min(8, length - i);
        char ascii[9];
        for (int k = 0; k < n; k++) ascii[k] = payload[i + k] >= 0x20 && payload[i + k] < 0x7F ? (char)payload[i + k] : '.';
        ascii[n] = '\0';
        ADD("%04X  %-24s %s\n", i, hex_string(payload + i, n, ' ', hex, sizeof hex), ascii);
    }
    if (length > 512) ADD("... %d more bytes\n", length - 512);
#undef ADD
}

bool record_link(const Record *r, char *out, size_t size)
{
    const char (*f)[FIELD_SIZE] = r->field;
    switch (r->kind) {
        case REC_URL: full_url(f[0], out, size); return true;
        case REC_PHONE: SDL_snprintf(out, size, "tel:%s", f[0]); return true;
        case REC_GEO: SDL_snprintf(out, size, "geo:%s,%s", f[0], f[1]); return true;
        case REC_EMAIL:
        case REC_SMS: {
            Uint8 payload[FIELD_SIZE * 10];
            Uint8 tnf;
            char type[64];
            Record copy = *r;
            copy.keep_raw = false;
            int n = record_payload(&copy, &tnf, type, sizeof type, payload, sizeof payload - 1);
            if (n < 1) return false;
            payload[n] = '\0';
            const char *prefix = payload[0] < SDL_arraysize(uri_prefixes) ? uri_prefixes[payload[0]] : "";
            SDL_snprintf(out, size, "%s%s", prefix, (const char *)payload + 1);
            return true;
        }
        case REC_APP: SDL_snprintf(out, size, "https://play.google.com/store/apps/details?id=%s", f[0]); return true;
        default: return false;
    }
}

void record_text(const Record *r, char *out, size_t size)
{
    const char (*f)[FIELD_SIZE] = r->field;
    switch (r->kind) {
        case REC_TEXT: SDL_strlcpy(out, f[0], size); break;
        case REC_WIFI: SDL_snprintf(out, size, "%s / %s", f[0], f[1]); break;
        case REC_CONTACT: SDL_snprintf(out, size, "%s %s %s %s", f[0], f[1], f[2], f[3]); break;
        case REC_MIME: SDL_strlcpy(out, f[1], size); break;
        case REC_BLUETOOTH: SDL_snprintf(out, size, "%s %s", f[0], f[1]); break;
        case REC_IMAGE:
        case REC_RAW: hex_string(r->raw, SDL_min(r->raw_length, (int)(size / 3) - 1), ' ', out, size); break;
        default:
            if (!record_link(r, out, size)) SDL_strlcpy(out, f[0], size);
            break;
    }
}
