#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

/*
 * NFC tag reader, low-level edition. Hold a tag, card, sticker, key fob or phone to the back of
 * the phone and this program dumps what it can learn about it, as a terminal log:
 *
 *   - the UID, its size and the chip maker (ISO/IEC 7816-6), and the technologies Android found;
 *   - what the anticollision told Android: NFC-A ATQA and SAK bits with a chip guess, NFC-B
 *     protocol info (frame size, wait time), FeliCa IDm/PMm and system code, ISO 15693 DSFID,
 *     ISO-DEP historical bytes and frame limits;
 *   - the NDEF message as raw bytes, each record's header bits, TNF and type, and its payload
 *     decoded: text, URI and its prefix code, smart poster, Wi-Fi, Bluetooth, Android app;
 *   - commands sent to the tag with transceive(), shown as a trace (">>" sent, "<<" received):
 *     GET_VERSION, READ_SIG and a page dump on MIFARE Ultralight and NTAG; a sector dump of
 *     MIFARE Classic with the public default keys and the access bits decoded; GET SYSTEM INFO
 *     and a block dump on ISO 15693; APDUs on smart cards (DESFire GetVersion, SELECT PPSE with
 *     its BER-TLV answer as a tree, the NFC Forum Type 4 NDEF application and its CC file).
 *
 * Every command only reads: nothing is ever written to the tag. On bank cards it stops at the
 * list of payment applications; the card number would need commands this program never sends.
 *
 * The screen is drawn with SDL3's 2D renderer and its 8x8 debug font. The tag is read with
 * Android's own Java classes (android.nfc.Tag, android.nfc.tech.*) called from C through JNI
 * (<jni.h>), on a thread of its own, so the screen keeps moving while a card is dumped.
 *
 * Android delivers tags to a Java callback, which C cannot implement, so the NativeForge host
 * provides a tiny one: io.nativeforge.feature.runner.NfcReader. This program calls its static
 * methods start(), status(), poll() and stop(). Exported apps need the NFC permission: this
 * project already turns it on in its export settings (Export > Permissions > NFC).
 */

/* What NfcReader.status() returns, plus one for when the host has no NfcReader. */
enum {
    NFC_UNSUPPORTED = 0,   /* the phone has no NFC chip */
    NFC_DISABLED = 1,      /* NFC is turned off in the settings */
    NFC_ENABLED = 2,       /* ready: tags held to the phone arrive in poll() */
    NFC_NO_PERMISSION = 3, /* an exported app without android.permission.NFC */
    NFC_NO_HOST = 4        /* not running in NativeForge on Android */
};

/* ---------------------------------------------------------------- the log */

/* Colours, phosphor style. */
enum { INK_TEXT, INK_DIM, INK_KEY, INK_HEAD, INK_OK, INK_WARN, INK_ERR, INK_TX, INK_RX, INK_ADDR, INK_COUNT };
static const Uint32 palette[INK_COUNT] = {
    0x9cffb4, /* text: green */
    0x4a8a5c, /* dim */
    0xffb347, /* keys: amber */
    0xeafff0, /* headings and decoded data: almost white */
    0x4dff7c, /* ok */
    0xffd75e, /* warnings */
    0xff5f5f, /* errors */
    0x6ccfff, /* bytes sent: cyan */
    0xc9a0ff, /* bytes received: violet */
    0x5fb8a0, /* hex dump addresses */
};

#define MAX_LINES 1400
#define LINE_TEXT 256
#define KEY_SIZE 8     /* the left column: up to 7 characters, "UID", ">>", "S07"... */
#define KEY_COLUMNS 8
#define BLOB_SIZE 32768

enum { LINE_PLAIN, LINE_SECTION, LINE_HEX };

/* One entry of the log: a key and its text, a section title, or a hex dump. */
typedef struct {
    Uint8 kind;
    Uint8 ink;
    Uint8 unit;  /* LINE_HEX: rows of this many bytes labelled by index (4 = pages, 16 = blocks), 0 = by address */
    char prefix; /* LINE_HEX with unit: 'p' for pages, 'b' for blocks */
    char key[KEY_SIZE];
    char text[LINE_TEXT];
    int blob, length, base; /* LINE_HEX: where the bytes are in report.blob, and the address of the first */
} Line;

/* Everything about the last tag. The scan thread writes it, the screen reads it: both hold the lock. */
typedef struct {
    SDL_Mutex *lock;
    Line lines[MAX_LINES];
    int line_count;
    Uint8 blob[BLOB_SIZE];
    int blob_used;
    int tags_read;
    Uint64 read_at; /* SDL_GetTicks() when the last tag arrived */
    bool busy;      /* still talking to it */
    char uid[40];
} Report;

static Report report; /* about 400 KB: static, not on the stack */

/* Tags may hold any bytes: show control characters as dots. */
static void printable(char *text)
{
    for (unsigned char *c = (unsigned char *)text; *c != '\0'; c++) {
        if (*c < 0x20 || *c == 0x7F) *c = '.';
    }
}

/* The next free line, with the lock held. NULL once the log is full (its last line says so). */
static Line *next_line(Uint8 kind, Uint8 ink)
{
    if (report.line_count >= MAX_LINES) return NULL;
    Line *line = &report.lines[report.line_count++];
    SDL_zerop(line);
    if (report.line_count == MAX_LINES) {
        line->ink = INK_ERR;
        SDL_strlcpy(line->key, "!!", sizeof line->key);
        SDL_strlcpy(line->text, "log full: the rest is not shown", sizeof line->text);
        return NULL;
    }
    line->kind = kind;
    line->ink = ink;
    return line;
}

static void emit(Uint8 ink, const char *key, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(3);
static void section(SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(1);

/* Adds "key  text" to the log. */
static void emit(Uint8 ink, const char *key, const char *format, ...)
{
    char text[LINE_TEXT];
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(text, sizeof text, format, args);
    va_end(args);
    printable(text);
    SDL_LockMutex(report.lock);
    Line *line = next_line(LINE_PLAIN, ink);
    if (line != NULL) {
        SDL_strlcpy(line->key, key, sizeof line->key);
        SDL_strlcpy(line->text, text, sizeof line->text);
    }
    SDL_UnlockMutex(report.lock);
}

/* Adds a section title: "-- NFC-A ------". */
static void section(const char *format, ...)
{
    SDL_LockMutex(report.lock);
    Line *line = next_line(LINE_SECTION, INK_HEAD);
    if (line != NULL) {
        va_list args;
        va_start(args, format);
        SDL_vsnprintf(line->text, sizeof line->text, format, args);
        va_end(args);
    }
    SDL_UnlockMutex(report.lock);
}

/* Adds a hex dump of bytes; base is the address of the first. With a unit, rows hold one page or block each. */
static void emit_hex(Uint8 ink, const Uint8 *bytes, int length, int base, Uint8 unit, char prefix)
{
    if (length <= 0) return;
    SDL_LockMutex(report.lock);
    if (report.blob_used + length > BLOB_SIZE) {
        Line *line = next_line(LINE_PLAIN, INK_ERR);
        if (line != NULL) {
            SDL_strlcpy(line->key, "!!", sizeof line->key);
            SDL_strlcpy(line->text, "hex buffer full", sizeof line->text);
        }
    } else {
        Line *line = next_line(LINE_HEX, ink);
        if (line != NULL) {
            SDL_memcpy(report.blob + report.blob_used, bytes, (size_t)length);
            line->blob = report.blob_used;
            line->length = length;
            line->base = base;
            line->unit = unit;
            line->prefix = prefix;
            report.blob_used += length;
        }
    }
    SDL_UnlockMutex(report.lock);
}

/* Bytes as "04 A1 5C" or "04:A1:5C" (separator 0 for none); ends in ".." if they do not fit in out. */
static const char *hex_text(const Uint8 *bytes, int length, char separator, char *out, size_t size)
{
    size_t used = 0;
    out[0] = '\0';
    for (int i = 0; i < length; i++) {
        if (used + 6 > size) {
            SDL_strlcpy(out + used, "..", size - used);
            break;
        }
        if (i > 0 && separator != 0) out[used++] = separator;
        used += (size_t)SDL_snprintf(out + used, size - used, "%02X", bytes[i]);
    }
    return out;
}

/* Short byte strings on the key's line, longer ones as a hex dump below it. */
static void emit_bytes(Uint8 ink, const char *key, const char *note, const Uint8 *bytes, int length)
{
    char hex[52];
    if (length <= 16) {
        emit(ink, key, "%s%s%s", length > 0 ? hex_text(bytes, length, ' ', hex, sizeof hex) : "(none)", note[0] ? "  " : "", note);
    } else {
        emit(ink, key, "%d bytes%s%s", length, note[0] ? "  " : "", note);
        emit_hex(ink, bytes, length, 0, 0, 0);
    }
}

/* "0010 0000" */
static const char *bits8(unsigned value, char out[10])
{
    for (int i = 0, j = 0; i < 8; i++) {
        if (i == 4) out[j++] = ' ';
        out[j++] = (value & (0x80u >> i)) ? '1' : '0';
        out[j] = '\0';
    }
    return out;
}

/* Copies text from a tag for display: UTF-8 as is, UTF-16 converted (with or without a byte order mark). */
static void text_from(const Uint8 *bytes, int length, bool utf16, char *out, size_t size)
{
    out[0] = '\0';
    if (length <= 0) return;
    if (!utf16) {
        size_t count = SDL_min((size_t)length, size - 1);
        SDL_memcpy(out, bytes, count);
        out[count] = '\0';
        return;
    }
    const char *from = "UTF-16BE";
    if (length >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) from = "UTF-16LE";
    if (length >= 2 && ((bytes[0] == 0xFF && bytes[1] == 0xFE) || (bytes[0] == 0xFE && bytes[1] == 0xFF))) {
        bytes += 2;
        length -= 2;
    }
    char *utf8 = SDL_iconv_string("UTF-8", from, (const char *)bytes, (size_t)length);
    if (utf8 != NULL) {
        SDL_utf8strlcpy(out, utf8, size);
        SDL_free(utf8);
    }
}

/* ---------------------------------------------------------------- decoding (plain C, no JNI) */

/* IC manufacturer codes of ISO/IEC 7816-6: the first byte of a 7 or 10 byte UID. */
static const char *manufacturer(Uint8 code)
{
    switch (code) {
        case 0x01: return "Motorola";
        case 0x02: return "STMicroelectronics";
        case 0x03: return "Hitachi";
        case 0x04: return "NXP Semiconductors";
        case 0x05: return "Infineon";
        case 0x06: return "Cylink";
        case 0x07: return "Texas Instruments";
        case 0x08: return "Fujitsu";
        case 0x09: return "Matsushita";
        case 0x0A: return "NEC";
        case 0x0B: return "Oki";
        case 0x0C: return "Toshiba";
        case 0x0D: return "Mitsubishi";
        case 0x0E: return "Samsung";
        case 0x0F: return "Hynix";
        case 0x10: return "LG";
        case 0x12: return "INSIDE Secure";
        case 0x15: return "Atmel";
        case 0x16: return "EM Microelectronic";
        default: return "unknown maker";
    }
}

/* The chip family from ATQA and SAK, after NXP's application note AN10833. A guess: clones and phones copy them. */
static const char *chip_guess(int atqa, int sak)
{
    switch (sak) {
        case 0x00: return atqa == 0x0044 ? "MIFARE Ultralight or NTAG (NFC Forum Type 2)" : "Type 2 tag (Ultralight family)";
        case 0x08: return "MIFARE Classic 1K, or MIFARE Plus in SL1";
        case 0x09: return "MIFARE Mini (320 bytes)";
        case 0x10: return "MIFARE Plus 2K in SL2";
        case 0x11: return "MIFARE Plus 4K in SL2";
        case 0x18: return "MIFARE Classic 4K, or MIFARE Plus 4K in SL1";
        case 0x20: return atqa == 0x0344 ? "MIFARE DESFire (EV1, EV2, EV3)"
                                         : "ISO 14443-4 card: DESFire, Plus SL3, JavaCard, bank card or a phone";
        case 0x28: return "SmartMX with MIFARE Classic 1K emulation";
        case 0x38: return "SmartMX with MIFARE Classic 4K emulation";
        case 0x88: return "MIFARE Classic 1K (Infineon)";
        default: return (sak & 0x20) ? "ISO 14443-4 card" : "unknown chip";
    }
}

/* ISO 7816-4 status words, and the DESFire ones (91xx). */
static const char *sw_meaning(int sw)
{
    if (sw == 0x9000 || sw == 0x9100) return "OK";
    if ((sw >> 8) == 0x61) return "OK, more data waiting (GET RESPONSE)";
    if ((sw >> 8) == 0x6C) return "wrong Le: SW2 has the right one";
    switch (sw) {
        case 0x91AF: return "additional frame: more follows";
        case 0x911C: return "DESFire: command not supported";
        case 0x917E: return "DESFire: length error";
        case 0x91AE: return "DESFire: authentication error";
        case 0x6283: return "selected file deactivated";
        case 0x6700: return "wrong length";
        case 0x6982: return "security status not satisfied";
        case 0x6985: return "conditions of use not satisfied";
        case 0x6A81: return "function not supported";
        case 0x6A82: return "file or application not found";
        case 0x6A86: return "incorrect P1 P2";
        case 0x6D00: return "instruction not supported";
        case 0x6E00: return "class not supported";
        case 0x6F00: return "no precise diagnosis";
        default: return "?";
    }
}

/* Who registered an application ID: its first 5 bytes (the RID). */
static const char *aid_name(const Uint8 *aid, int length)
{
    static const struct {
        Uint8 rid[5];
        const char *name;
    } known[] = {
        {{0xA0, 0x00, 0x00, 0x00, 0x03}, "Visa"},
        {{0xA0, 0x00, 0x00, 0x00, 0x04}, "Mastercard"},
        {{0xA0, 0x00, 0x00, 0x00, 0x25}, "American Express"},
        {{0xA0, 0x00, 0x00, 0x00, 0x65}, "JCB"},
        {{0xA0, 0x00, 0x00, 0x01, 0x52}, "Discover"},
        {{0xA0, 0x00, 0x00, 0x02, 0x77}, "Interac"},
        {{0xA0, 0x00, 0x00, 0x03, 0x33}, "UnionPay"},
        {{0xD2, 0x76, 0x00, 0x00, 0x85}, "NFC Forum"},
    };
    if (length < 5) return "?";
    for (size_t i = 0; i < SDL_arraysize(known); i++) {
        if (SDL_memcmp(aid, known[i].rid, 5) == 0) return known[i].name;
    }
    return "?";
}

static const char *const tnf_names[8] = {
    "empty", "NFC Forum well-known", "MIME type (RFC 2046)", "absolute URI (RFC 3986)",
    "NFC Forum external", "unknown", "unchanged (chunk)", "reserved",
};

/* NFC Forum URI record: the first payload byte abbreviates the start of the URI. */
static const char *const uri_prefixes[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:", "ftp://anonymous:anonymous@",
    "ftp://ftp.", "ftps://", "sftp://", "smb://", "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:",
    "rtsp://", "urn:", "pop:", "sip:", "sips:", "tftp:", "btspp://", "btl2cap://", "btgoep://", "tcpobex://",
    "irdaobex://", "file://", "urn:epc:id:", "urn:epc:tag:", "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:",
};

/* Wi-Fi Simple Configuration attributes (application/vnd.wfa.wsc): 2-byte type, 2-byte length, value. */
static void wifi_attributes(const Uint8 *p, int size, int depth)
{
    for (int i = 0; i + 4 <= size;) {
        int type = p[i] << 8 | p[i + 1], length = p[i + 2] << 8 | p[i + 3];
        const Uint8 *value = p + i + 4;
        if (i + 4 + length > size) {
            emit(INK_ERR, "!!", "attribute %04X runs past the payload", type);
            return;
        }
        int number = length >= 2 ? value[0] << 8 | value[1] : 0;
        char text[96];
        switch (type) {
            case 0x100E:
                emit(INK_DIM, "", "1 0 0 E credential (%d bytes):", length);
                if (depth < 2) wifi_attributes(value, length, depth + 1);
                break;
            case 0x1045:
                text_from(value, length, false, text, sizeof text);
                emit(INK_HEAD, "", "SSID \"%s\"", text);
                break;
            case 0x1003:
                emit(INK_TEXT, "", "auth %04X:%s%s%s%s%s%s", number, number & 0x01 ? " open" : "", number & 0x02 ? " WPA-PSK" : "",
                     number & 0x04 ? " shared" : "", number & 0x08 ? " WPA-EAP" : "", number & 0x10 ? " WPA2-EAP" : "",
                     number & 0x20 ? " WPA2-PSK" : "");
                break;
            case 0x100F:
                emit(INK_TEXT, "", "encryption %04X:%s%s%s%s", number, number & 0x01 ? " none" : "", number & 0x02 ? " WEP" : "",
                     number & 0x04 ? " TKIP" : "", number & 0x08 ? " AES" : "");
                break;
            case 0x1027:
                emit(INK_TEXT, "", "network key: %d characters (not shown)", length);
                break;
            case 0x1020:
                emit(INK_TEXT, "", "MAC %s", hex_text(value, length, ':', text, sizeof text));
                break;
            default:
                break;
        }
        i += 4 + length;
    }
}

/* Bluetooth EIR or LE advertising data: length, type, data. */
static void bluetooth_fields(const Uint8 *p, int size)
{
    for (int i = 0; i < size;) {
        int length = p[i];
        if (length == 0) break;
        if (i + 1 + length > size) {
            emit(INK_ERR, "!!", "field at %d runs past the payload", i);
            return;
        }
        Uint8 type = p[i + 1];
        const Uint8 *data = p + i + 2;
        int count = length - 1;
        char text[96];
        if ((type == 0x08 || type == 0x09) && count > 0) {
            text_from(data, count, false, text, sizeof text);
            emit(INK_HEAD, "", "%s name \"%s\"", type == 0x09 ? "device" : "short", text);
        } else if (type == 0x0D && count == 3) {
            emit(INK_TEXT, "", "class of device %02X%02X%02X", data[2], data[1], data[0]);
        } else if (type == 0x1B && count == 7) {
            emit(INK_TEXT, "", "LE address %02X:%02X:%02X:%02X:%02X:%02X (%s)", data[5], data[4], data[3], data[2], data[1], data[0],
                 data[6] ? "random" : "public");
        } else {
            emit(INK_DIM, "", "field type %02X, %d bytes", type, count);
        }
        i += 1 + length;
    }
}

static void ndef_records(const Uint8 *message, int size, int base, const char *prefix, int depth);

/* What a record's payload means, for the types worth decoding. */
static void ndef_payload(int tnf, const char *type, const Uint8 *payload, int length, int base, const char *key, int depth)
{
    char text[LINE_TEXT];
    char child[KEY_SIZE];
    SDL_snprintf(child, sizeof child, "%s.", key);
    if (tnf == 1 && SDL_strcmp(type, "T") == 0 && length >= 1) {
        /* Text: a status byte (bit 7 = UTF-16, bits 5..0 = length of the IANA language code), the code, the text. */
        int language = payload[0] & 0x3F;
        bool utf16 = (payload[0] & 0x80) != 0;
        if (1 + language <= length) {
            char code[16];
            text_from(payload + 1, language, false, code, sizeof code);
            emit(INK_DIM, "", "status %02X: %s, language \"%s\"", payload[0], utf16 ? "UTF-16" : "UTF-8", code);
            text_from(payload + 1 + language, length - 1 - language, utf16, text, sizeof text);
            emit(INK_HEAD, "", "\"%s\"", text);
            return;
        }
    } else if (tnf == 1 && SDL_strcmp(type, "U") == 0 && length >= 1) {
        Uint8 code = payload[0];
        const char *start = code < SDL_arraysize(uri_prefixes) ? uri_prefixes[code] : "";
        text_from(payload + 1, length - 1, false, text, sizeof text);
        emit(INK_DIM, "", "prefix code %02X = \"%s\"%s", code, start, code < SDL_arraysize(uri_prefixes) ? "" : " (RFU)");
        emit(INK_HEAD, "", "-> %s%s", start, text);
        return;
    } else if (tnf == 1 && SDL_strcmp(type, "Sp") == 0) {
        emit(INK_DIM, "", "smart poster: a nested NDEF message");
        if (depth < 2) ndef_records(payload, length, base, child, depth + 1);
        return;
    } else if (tnf == 1 && (SDL_strcmp(type, "Hs") == 0 || SDL_strcmp(type, "Hr") == 0) && length >= 1) {
        emit(INK_DIM, "", "connection handover %s, version %d.%d", type[1] == 's' ? "select" : "request", payload[0] >> 4, payload[0] & 0x0F);
        if (depth < 2) ndef_records(payload + 1, length - 1, base + 1, child, depth + 1);
        return;
    } else if (tnf == 2) {
        if (SDL_strncmp(type, "text/", 5) == 0 || SDL_strcmp(type, "application/json") == 0) {
            text_from(payload, length, false, text, sizeof text);
            emit(INK_HEAD, "", "\"%s\"", text);
            return;
        }
        if (SDL_strcmp(type, "application/vnd.wfa.wsc") == 0) {
            emit(INK_DIM, "", "Wi-Fi Simple Configuration (WSC) token");
            wifi_attributes(payload, length, 0);
            return;
        }
        if (SDL_strcmp(type, "application/vnd.bluetooth.ep.oob") == 0 && length >= 8) {
            emit(INK_TEXT, "", "Bluetooth pairing, BD_ADDR %02X:%02X:%02X:%02X:%02X:%02X", payload[7], payload[6], payload[5], payload[4],
                 payload[3], payload[2]);
            bluetooth_fields(payload + 8, length - 8);
            return;
        }
        if (SDL_strcmp(type, "application/vnd.bluetooth.le.oob") == 0) {
            emit(INK_TEXT, "", "Bluetooth LE pairing");
            bluetooth_fields(payload, length);
            return;
        }
    } else if (tnf == 3) {
        emit(INK_HEAD, "", "-> %s", type);
        return;
    } else if (tnf == 4) {
        text_from(payload, length, false, text, sizeof text);
        if (SDL_strcmp(type, "android.com:pkg") == 0) {
            emit(INK_HEAD, "", "Android Application Record: opens %s", text);
            return;
        }
    } else if (tnf == 0) {
        return;
    }
    emit_hex(INK_TEXT, payload, length, 0, 0, 0);
}

/* Parses an NDEF message byte by byte (NFC Forum NDEF 1.0), instead of asking NdefMessage. */
static void ndef_records(const Uint8 *message, int size, int base, const char *prefix, int depth)
{
    int offset = 0, number = 0;
    while (offset < size) {
        Uint8 header = message[offset];
        int at = offset + 1;
        if (at >= size) goto truncated;
        int type_length = message[at++];
        Uint32 payload_length;
        if (header & 0x10) { /* SR: short record, 1-byte payload length */
            if (at >= size) goto truncated;
            payload_length = message[at++];
        } else {
            if (at + 4 > size) goto truncated;
            payload_length = (Uint32)message[at] << 24 | (Uint32)message[at + 1] << 16 | (Uint32)message[at + 2] << 8 | message[at + 3];
            at += 4;
        }
        int id_length = 0;
        if (header & 0x08) { /* IL: an ID length follows */
            if (at >= size) goto truncated;
            id_length = message[at++];
        }
        if ((Uint64)at + (Uint64)type_length + (Uint64)id_length + payload_length > (Uint64)size) goto truncated;
        const Uint8 *type = message + at;
        const Uint8 *id = type + type_length;
        const Uint8 *payload = id + id_length;
        int payload_at = at + type_length + id_length;
        int tnf = header & 0x07;
        char key[KEY_SIZE], type_text[96], id_text[64];
        SDL_snprintf(key, sizeof key, "%s%d", prefix, ++number);
        text_from(type, type_length, false, type_text, sizeof type_text);
        text_from(id, id_length, false, id_text, sizeof id_text);
        printable(type_text);
        emit(INK_KEY, key, "@%04X hdr %02X  %s %s %s %s %s  TNF %d", base + offset, header, header & 0x80 ? "MB" : "..",
             header & 0x40 ? "ME" : "..", header & 0x20 ? "CF" : "..", header & 0x10 ? "SR" : "..", header & 0x08 ? "IL" : "..", tnf);
        emit(INK_DIM, "", "TNF %d = %s", tnf, tnf_names[tnf]);
        emit(INK_TEXT, "", "type \"%s\" (%d B)%s%s%s, payload %u B @%04X", type_text, type_length, id_length ? ", id \"" : "",
             id_text, id_length ? "\"" : "", (unsigned)payload_length, base + payload_at);
        ndef_payload(tnf, type_text, payload, (int)payload_length, base + payload_at, key, depth);
        offset = payload_at + (int)payload_length;
        if (header & 0x40) break; /* ME: message end */
    }
    return;
truncated:
    emit(INK_ERR, "!!", "record at @%04X is cut short", base + offset);
}

/* BER-TLV (ISO 7816-4, EMV) as an indented tree: tag, length, value; constructed tags hold more TLVs. */
static void tlv_tree(const Uint8 *p, int size, int depth)
{
    static const struct {
        unsigned tag;
        const char *name;
        bool text;
    } names[] = {
        {0x6F, "FCI template", false},
        {0x84, "DF name", true},
        {0xA5, "FCI proprietary template", false},
        {0xBF0C, "FCI issuer discretionary data", false},
        {0x61, "application template", false},
        {0x4F, "AID", false},
        {0x50, "application label", true},
        {0x87, "priority indicator", false},
        {0x9F12, "preferred name", true},
        {0x5F2D, "language preference", true},
        {0x9F38, "PDOL", false},
        {0x88, "SFI", false},
    };
    char indent[16];
    SDL_memset(indent, ' ', sizeof indent);
    indent[SDL_min(2 * depth, (int)sizeof indent - 1)] = '\0';
    for (int i = 0; i < size;) {
        if (p[i] == 0x00 || p[i] == 0xFF) { /* padding */
            i++;
            continue;
        }
        unsigned tag = p[i++];
        bool constructed = (tag & 0x20) != 0;
        if ((tag & 0x1F) == 0x1F) { /* the tag goes on while bit 8 is set */
            do {
                if (i >= size) goto malformed;
                tag = tag << 8 | p[i];
            } while (p[i++] & 0x80);
        }
        if (i >= size) goto malformed;
        int length = p[i++];
        if (length == 0x81 || length == 0x82) {
            int count = length - 0x80;
            if (i + count > size) goto malformed;
            length = count == 1 ? p[i] : p[i] << 8 | p[i + 1];
            i += count;
        } else if (length > 0x80) {
            goto malformed;
        }
        if (i + length > size) goto malformed;
        const char *name = "?";
        bool text = false;
        for (size_t n = 0; n < SDL_arraysize(names); n++) {
            if (names[n].tag == tag) {
                name = names[n].name;
                text = names[n].text;
            }
        }
        char value[LINE_TEXT];
        if (constructed) {
            emit(INK_TEXT, "", "%s%X %s (%d B)", indent, tag, name, length);
            if (depth < 6) tlv_tree(p + i, length, depth + 1);
        } else if (text) {
            text_from(p + i, length, false, value, sizeof value);
            emit(INK_TEXT, "", "%s%X %s: \"%s\"", indent, tag, name, value);
        } else if (tag == 0x4F) {
            emit(INK_HEAD, "", "%s4F AID %s (%s)", indent, hex_text(p + i, length, 0, value, sizeof value), aid_name(p + i, length));
        } else {
            emit(INK_TEXT, "", "%s%X %s: %s", indent, tag, name, hex_text(p + i, length, ' ', value, sizeof value));
        }
        i += length;
    }
    return;
malformed:
    emit(INK_ERR, "!!", "%smalformed TLV", indent);
}

/* GET_VERSION answers of the NXP Type 2 chips: product type and storage size byte. */
static const struct {
    Uint8 type, storage;
    const char *name;
    int pages;
} type2_products[] = {
    {0x03, 0x0B, "MIFARE Ultralight EV1 (MF0UL11)", 20},
    {0x03, 0x0E, "MIFARE Ultralight EV1 (MF0UL21)", 41},
    {0x04, 0x0B, "NTAG210", 20},
    {0x04, 0x0E, "NTAG212", 41},
    {0x04, 0x0F, "NTAG213", 45},
    {0x04, 0x11, "NTAG215", 135},
    {0x04, 0x13, "NTAG216", 231},
};

/* What the first pages and the configuration pages of a Type 2 tag say. */
static void type2_notes(const Uint8 *memory, int pages, int product_pages)
{
    if (pages >= 3) {
        Uint8 bcc0 = 0x88 ^ memory[0] ^ memory[1] ^ memory[2], bcc1 = memory[4] ^ memory[5] ^ memory[6] ^ memory[7];
        emit(INK_DIM, "p00", "UID0-2 + BCC0 %02X (%s)", memory[3], bcc0 == memory[3] ? "ok" : "bad");
        emit(INK_DIM, "p01", "UID3-6, p02 BCC1 %02X (%s)", memory[8], bcc1 == memory[8] ? "ok" : "bad");
        emit(INK_DIM, "p02", "static lock bytes %02X %02X: %s", memory[10], memory[11], memory[10] | memory[11] ? "some pages locked" : "unlocked");
    }
    if (pages >= 4) {
        const Uint8 *cc = memory + 12;
        emit(INK_DIM, "p03", "CC %02X %02X %02X %02X: %s, version %d.%d, %d data bytes, %s", cc[0], cc[1], cc[2], cc[3],
             cc[0] == 0xE1 ? "NDEF magic E1" : "no NDEF magic", cc[1] >> 4, cc[1] & 0x0F, cc[2] * 8,
             cc[3] == 0x00 ? "read/write" : cc[3] == 0x0F ? "read-only" : "custom access");
    }
    /* NTAG21x and Ultralight EV1: CFG0 (mirror, AUTH0), CFG1 (ACCESS), PWD, PACK are the last four pages. */
    if (product_pages > 0 && pages >= product_pages) {
        const Uint8 *cfg0 = memory + (product_pages - 4) * 4, *cfg1 = cfg0 + 4;
        int auth0 = cfg0[3];
        emit(INK_DIM, "CFG", "AUTH0 %02X: %s", auth0, auth0 >= product_pages ? "no password protection" : "password from that page on");
        if (auth0 < product_pages) emit(INK_WARN, "", "PROT %d: the password guards %s", cfg1[0] >> 7, cfg1[0] & 0x80 ? "reads and writes" : "writes");
        emit(INK_DIM, "", "ACCESS %02X: CFGLCK %d, AUTHLIM %d; PWD and PACK always read as 00", cfg1[0], (cfg1[0] >> 6) & 1, cfg1[0] & 7);
    }
}

/* The access conditions C1 C2 C3 of each block, from trailer bytes 6..8, with their inverted copies. */
static void classic_access(const Uint8 *trailer, int sector)
{
    Uint8 b6 = trailer[6], b7 = trailer[7], b8 = trailer[8];
    bool valid = (Uint8)(~b6 & 0x0F) == (b7 >> 4) && (Uint8)((~b6 >> 4) & 0x0F) == (b8 & 0x0F) && (Uint8)(~b7 & 0x0F) == (b8 >> 4);
    char text[96];
    int used = SDL_snprintf(text, sizeof text, "%02X %02X %02X  C1C2C3:", b6, b7, b8);
    for (int i = 0; i < 4; i++) {
        used += SDL_snprintf(text + used, sizeof text - (size_t)used, " %s%d%d%d", i == 3 ? "T=" : "", (b7 >> (4 + i)) & 1, (b8 >> i) & 1,
                             (b8 >> (4 + i)) & 1);
    }
    emit(valid ? INK_DIM : INK_ERR, "", "access %s%s", text, valid ? "" : "  INVALID");
    if (sector == 0) emit(INK_DIM, "", "GPB %02X%s", trailer[9], trailer[9] == 0xC1 ? ": MAD v1 present" : trailer[9] == 0xC2 ? ": MAD v2 present" : "");
}

/* ---------------------------------------------------------------- JNI */

static SDL_AtomicInt quitting; /* set when the program ends: the scan thread stops */

#ifdef __ANDROID__

/* The host's NfcReader class and the activity, kept as global references for the whole run. */
static struct {
    jclass reader;
    jobject activity;
    jmethodID start, stop, status, poll, open_settings;
} nfc;

/* SDL attaches each thread to the Java VM; local references live until a frame is popped. */
static JNIEnv *jni(void)
{
    return (JNIEnv *)SDL_GetAndroidJNIEnv();
}

/* A Java exception must be cleared before the next JNI call. Returns true if there was one. */
static bool failed(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionDescribe(env); /* prints it to the Android log */
    (*env)->ExceptionClear(env);
    return true;
}

/* Copies a Java string into out (UTF-8, never cut inside a character). */
static void java_string(JNIEnv *env, jstring text, char *out, size_t size)
{
    out[0] = '\0';
    if (text == NULL) return;
    const char *utf = (*env)->GetStringUTFChars(env, text, NULL);
    if (utf == NULL) return;
    SDL_utf8strlcpy(out, utf, size);
    (*env)->ReleaseStringUTFChars(env, text, utf);
}

/*
 * Finds NfcReader. FindClass() on a native thread only sees Android's own classes, so the
 * class is loaded through the activity's class loader: activity.getClass().getClassLoader().
 */
static bool nfc_open(void)
{
    JNIEnv *env = jni();
    if (env == NULL) return false;
    (*env)->PushLocalFrame(env, 16);
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass class_class = (*env)->FindClass(env, "java/lang/Class");
    jmethodID get_loader = (*env)->GetMethodID(env, class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = activity ? (*env)->CallObjectMethod(env, (*env)->GetObjectClass(env, activity), get_loader) : NULL;
    jclass loader_class = (*env)->FindClass(env, "java/lang/ClassLoader");
    jmethodID load = (*env)->GetMethodID(env, loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jobject found = loader ? (*env)->CallObjectMethod(env, loader, load, (*env)->NewStringUTF(env, "io.nativeforge.feature.runner.NfcReader")) : NULL;
    if (failed(env) || found == NULL) {
        SDL_Log("NfcReader not found: this NativeForge is too old to read NFC tags");
        (*env)->PopLocalFrame(env, NULL);
        return false;
    }
    jclass reader = (jclass)found;
    nfc.start = (*env)->GetStaticMethodID(env, reader, "start", "(Landroid/app/Activity;)I");
    nfc.stop = (*env)->GetStaticMethodID(env, reader, "stop", "(Landroid/app/Activity;)V");
    nfc.status = (*env)->GetStaticMethodID(env, reader, "status", "(Landroid/content/Context;)I");
    nfc.poll = (*env)->GetStaticMethodID(env, reader, "poll", "()Landroid/nfc/Tag;");
    nfc.open_settings = (*env)->GetStaticMethodID(env, reader, "openSettings", "(Landroid/app/Activity;)Z");
    if (failed(env)) {
        (*env)->PopLocalFrame(env, NULL);
        return false;
    }
    nfc.reader = (jclass)(*env)->NewGlobalRef(env, reader);
    nfc.activity = (*env)->NewGlobalRef(env, activity);
    (*env)->PopLocalFrame(env, NULL);
    return true;
}

static int nfc_start(void)
{
    if (nfc.reader == NULL) return NFC_NO_HOST;
    JNIEnv *env = jni();
    int status = (*env)->CallStaticIntMethod(env, nfc.reader, nfc.start, nfc.activity);
    return failed(env) ? NFC_NO_HOST : status;
}

static int nfc_status(void)
{
    if (nfc.reader == NULL) return NFC_NO_HOST;
    JNIEnv *env = jni();
    int status = (*env)->CallStaticIntMethod(env, nfc.reader, nfc.status, nfc.activity);
    return failed(env) ? NFC_NO_HOST : status;
}

static void nfc_open_settings(void)
{
    if (nfc.reader == NULL) return;
    JNIEnv *env = jni();
    (*env)->CallStaticBooleanMethod(env, nfc.reader, nfc.open_settings, nfc.activity);
    failed(env);
}

static void nfc_close(void)
{
    if (nfc.reader == NULL) return;
    JNIEnv *env = jni();
    (*env)->CallStaticVoidMethod(env, nfc.reader, nfc.stop, nfc.activity);
    failed(env);
    (*env)->DeleteGlobalRef(env, nfc.reader);
    (*env)->DeleteGlobalRef(env, nfc.activity);
    nfc.reader = NULL;
    nfc.activity = NULL;
}

/* ---------------------------------------------------------------- talking to the tag */

/* One tag being read, on the scan thread. */
typedef struct {
    JNIEnv *env;
    char error[160]; /* the last Java exception, e.g. "TagLostException: Tag was lost." */
    bool lost;       /* the tag left the field: stop talking to it */
    int commands, sent, received;
} Scan;

/* Give up on a tag that left, or when the program ends. */
static bool stopped(const Scan *s)
{
    return s->lost || SDL_GetAtomicInt(&quitting) != 0;
}

/* A Java object and its class: the Tag, or one of its technologies (NfcA, IsoDep...). */
typedef struct {
    jobject object;
    jclass type;
} Tech;

/* Clears a pending Java exception and keeps its text. Returns true if there was one. */
static bool caught(Scan *s)
{
    JNIEnv *env = s->env;
    jthrowable error = (*env)->ExceptionOccurred(env);
    if (error == NULL) return false;
    (*env)->ExceptionClear(env);
    jclass type = (*env)->GetObjectClass(env, error);
    jstring text = (jstring)(*env)->CallObjectMethod(env, error, (*env)->GetMethodID(env, type, "toString", "()Ljava/lang/String;"));
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        text = NULL;
    }
    char full[200];
    java_string(env, text, full, sizeof full);
    /* "android.nfc.TagLostException: Tag was lost." without the package */
    const char *name = full;
    for (const char *c = full; *c != '\0' && *c != ':'; c++) {
        if (*c == '.') name = c + 1;
    }
    SDL_strlcpy(s->error, name, sizeof s->error);
    if (SDL_strstr(full, "TagLostException") != NULL) s->lost = true;
    if (text != NULL) (*env)->DeleteLocalRef(env, text);
    (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, error);
    return true;
}

static jmethodID method(Scan *s, const Tech *t, const char *name, const char *signature)
{
    jmethodID id = (*s->env)->GetMethodID(s->env, t->type, name, signature);
    return caught(s) ? NULL : id;
}

/* Getters with no arguments; -1 when they throw. */
static int call_int(Scan *s, const Tech *t, const char *name)
{
    jmethodID id = method(s, t, name, "()I");
    if (id == NULL) return -1;
    jint value = (*s->env)->CallIntMethod(s->env, t->object, id);
    return caught(s) ? -1 : (int)value;
}

static int call_short(Scan *s, const Tech *t, const char *name)
{
    jmethodID id = method(s, t, name, "()S");
    if (id == NULL) return -1;
    jshort value = (*s->env)->CallShortMethod(s->env, t->object, id);
    return caught(s) ? -1 : (value & 0xFFFF);
}

static int call_byte(Scan *s, const Tech *t, const char *name)
{
    jmethodID id = method(s, t, name, "()B");
    if (id == NULL) return -1;
    jbyte value = (*s->env)->CallByteMethod(s->env, t->object, id);
    return caught(s) ? -1 : (value & 0xFF);
}

static bool call_bool(Scan *s, const Tech *t, const char *name)
{
    jmethodID id = method(s, t, name, "()Z");
    if (id == NULL) return false;
    jboolean value = (*s->env)->CallBooleanMethod(s->env, t->object, id);
    return !caught(s) && value;
}

static int copy_bytes(JNIEnv *env, jbyteArray array, Uint8 *out, int max)
{
    jsize count = SDL_min((*env)->GetArrayLength(env, array), (jsize)max);
    (*env)->GetByteArrayRegion(env, array, 0, count, (jbyte *)out);
    return (int)count;
}

/* A getter returning byte[]: copies at most max bytes. Returns how many, or -1 for null or an exception. */
static int call_bytes(Scan *s, const Tech *t, const char *name, Uint8 *out, int max)
{
    jmethodID id = method(s, t, name, "()[B");
    if (id == NULL) return -1;
    jbyteArray array = (jbyteArray)(*s->env)->CallObjectMethod(s->env, t->object, id);
    if (caught(s) || array == NULL) return -1;
    int count = copy_bytes(s->env, array, out, max);
    (*s->env)->DeleteLocalRef(s->env, array);
    return count;
}

/* NfcA.get(tag), IsoDep.get(tag)...: false when the tag does not speak that technology. */
static bool tech_get(Scan *s, jobject tag, const char *name, Tech *tech)
{
    JNIEnv *env = s->env;
    char class_name[64], signature[128];
    SDL_snprintf(class_name, sizeof class_name, "android/nfc/tech/%s", name);
    SDL_snprintf(signature, sizeof signature, "(Landroid/nfc/Tag;)Landroid/nfc/tech/%s;", name);
    jclass type = (*env)->FindClass(env, class_name);
    if (caught(s) || type == NULL) return false;
    jmethodID get = (*env)->GetStaticMethodID(env, type, "get", signature);
    jobject object = get ? (*env)->CallStaticObjectMethod(env, type, get, tag) : NULL;
    if (caught(s) || object == NULL) return false;
    tech->object = object;
    tech->type = type;
    return true;
}

/* Only one technology of a tag can be connected at a time. */
static bool tech_connect(Scan *s, const Tech *t)
{
    jmethodID id = method(s, t, "connect", "()V");
    if (id == NULL) return false;
    (*s->env)->CallVoidMethod(s->env, t->object, id);
    if (!caught(s)) return true;
    emit(INK_ERR, "!!", "connect(): %s", s->error);
    return false;
}

static void tech_close(Scan *s, const Tech *t)
{
    jmethodID id = method(s, t, "close", "()V");
    if (id != NULL) (*s->env)->CallVoidMethod(s->env, t->object, id);
    caught(s);
}

/* After a NAK or a failed authentication the chip falls back to idle: select it again. */
static bool reconnect(Scan *s, const Tech *t)
{
    tech_close(s, t);
    if (s->lost) return false;
    jmethodID id = method(s, t, "connect", "()V");
    if (id != NULL) (*s->env)->CallVoidMethod(s->env, t->object, id);
    if (id != NULL && !caught(s)) return true;
    s->lost = true;
    return false;
}

/* tech.transceive(command): raw bytes to the tag and its answer. Returns the answer's length, or -1. */
static int transceive(Scan *s, const Tech *t, const Uint8 *command, int length, Uint8 *answer, int max)
{
    JNIEnv *env = s->env;
    jmethodID id = method(s, t, "transceive", "([B)[B");
    if (id == NULL) return -1;
    jbyteArray bytes = (*env)->NewByteArray(env, length);
    (*env)->SetByteArrayRegion(env, bytes, 0, length, (const jbyte *)command);
    jbyteArray reply = (jbyteArray)(*env)->CallObjectMethod(env, t->object, id, bytes);
    (*env)->DeleteLocalRef(env, bytes);
    s->commands++;
    s->sent += length;
    if (caught(s)) return -1;
    if (reply == NULL) return 0;
    int count = copy_bytes(env, reply, answer, max);
    (*env)->DeleteLocalRef(env, reply);
    s->received += count;
    return count;
}

/* transceive() with a trace: ">>" what was sent, "<<" the answer and how long it took. */
static int exchange(Scan *s, const Tech *t, const char *what, const Uint8 *command, int length, Uint8 *answer, int max)
{
    emit(INK_DIM, "", "%s", what);
    emit_bytes(INK_TX, ">>", "", command, length);
    Uint64 start = SDL_GetTicksNS();
    int count = transceive(s, t, command, length, answer, max);
    if (count < 0) {
        emit(INK_ERR, "!!", "%s", s->error);
        return -1;
    }
    char note[32];
    SDL_snprintf(note, sizeof note, "%.1f ms", (double)(SDL_GetTicksNS() - start) / 1e6);
    emit_bytes(INK_RX, "<<", note, answer, count);
    return count;
}

/* An ISO 7816-4 APDU: the answer ends in a two-byte status word. Returns the answer's length, or -1. */
static int apdu(Scan *s, const Tech *t, const char *what, const Uint8 *command, int length, Uint8 *answer, int max, int *sw)
{
    *sw = -1;
    int count = exchange(s, t, what, command, length, answer, max);
    if (count < 2) return count;
    *sw = answer[count - 2] << 8 | answer[count - 1];
    emit(*sw == 0x9000 || *sw == 0x9100 || *sw == 0x91AF ? INK_OK : INK_WARN, "SW", "%04X  %s", *sw, sw_meaning(*sw));
    return count;
}

/* ---------------------------------------------------------------- what the tag said during discovery */

static void read_uid(const Uint8 *uid, int length, bool nfcv, bool nfcf)
{
    char hex[64];
    emit(INK_HEAD, "UID", "%s", length > 0 ? hex_text(uid, length, ':', hex, sizeof hex) : "(none)");
    if (nfcv && length == 8) {
        /* ISO 15693 sends the UID least significant byte first: E0, maker, chip, serial. */
        Uint8 msb[8];
        for (int i = 0; i < 8; i++) msb[i] = uid[7 - i];
        emit(INK_TEXT, "", "MSB first %s", hex_text(msb, 8, ' ', hex, sizeof hex));
        emit(INK_DIM, "", "%s, maker %02X %s", msb[0] == 0xE0 ? "E0 = ISO 15693" : "not an E0 UID", msb[1], manufacturer(msb[1]));
    } else if (nfcf && length == 8) {
        emit(INK_DIM, "", "IDm: maker code %02X%02X, card id %s", uid[0], uid[1], hex_text(uid + 2, 6, 0, hex, sizeof hex));
    } else if (length == 4) {
        if (uid[0] == 0x08) emit(INK_WARN, "", "4 B, random ID (RID 08): a new one every tap");
        else if ((uid[0] & 0x0F) == 0x0F) emit(INK_DIM, "", "4 B, non-unique ID (NUID x%X)", uid[0] >> 4);
        else emit(INK_DIM, "", "4 B single size UID");
    } else if (length == 7 || length == 10) {
        emit(INK_DIM, "", "%d B %s size UID, maker %02X = %s", length, length == 7 ? "double" : "triple", uid[0], manufacturer(uid[0]));
    } else if (length > 0) {
        emit(INK_DIM, "", "%d B", length);
    }
}

static void read_nfca(Scan *s, const Tech *t, int *atqa_out, int *sak_out)
{
    Uint8 atqa_bytes[2] = {0, 0};
    char bits[10];
    section("NFC-A  ISO/IEC 14443-3 type A");
    int count = call_bytes(s, t, "getAtqa", atqa_bytes, 2);
    int sak = call_short(s, t, "getSak");
    int atqa = count == 2 ? atqa_bytes[0] | atqa_bytes[1] << 8 : -1; /* sent least significant byte first */
    if (atqa >= 0) {
        static const char *const sizes[4] = {"single", "double", "triple", "RFU"};
        int frame = atqa & 0x1F, bit = 0;
        while (frame > 1) {
            frame >>= 1;
            bit++;
        }
        emit(INK_TEXT, "ATQA", "%02X %02X  = 0x%04X", atqa_bytes[0], atqa_bytes[1], atqa);
        emit(INK_DIM, "", "b8..7 %s size UID, b5..1 anticollision frame bit %d", sizes[(atqa >> 6) & 3], bit + 1);
    }
    if (sak >= 0) {
        emit(INK_TEXT, "SAK", "%02X  = %s", sak & 0xFF, bits8((unsigned)sak & 0xFF, bits));
        emit(INK_DIM, "", "b6 %d: %s", (sak >> 5) & 1, sak & 0x20 ? "speaks ISO 14443-4 (APDUs)" : "no ISO 14443-4");
        emit(INK_DIM, "", "b3 %d: UID %s", (sak >> 2) & 1, sak & 0x04 ? "not complete (cascade)" : "complete");
        if (sak & 0x08) emit(INK_DIM, "", "b4 1: MIFARE Classic style memory");
    }
    emit(INK_OK, "CHIP", "%s", chip_guess(atqa, sak));
    emit(INK_DIM, "", "max transceive %d B", call_int(s, t, "getMaxTransceiveLength"));
    *atqa_out = atqa;
    *sak_out = sak;
}

static void read_nfcb(Scan *s, const Tech *t)
{
    static const int frame_sizes[13] = {16, 24, 32, 40, 48, 64, 96, 128, 256, 512, 1024, 2048, 4096};
    Uint8 data[8], info[8];
    section("NFC-B  ISO/IEC 14443-3 type B");
    int data_count = call_bytes(s, t, "getApplicationData", data, sizeof data);
    int info_count = call_bytes(s, t, "getProtocolInfo", info, sizeof info);
    emit_bytes(INK_TEXT, "APP", "ATQB application data", data, SDL_max(data_count, 0));
    emit_bytes(INK_TEXT, "PROTO", "protocol info", info, SDL_max(info_count, 0));
    if (info_count >= 3) {
        int fsci = info[1] >> 4, fwi = info[2] >> 4;
        emit(INK_DIM, "", "bit rates %02X, max frame %d B (FSCI %d)", info[0], fsci < 13 ? frame_sizes[fsci] : 0, fsci);
        emit(INK_DIM, "", "ISO 14443-4: %s, NAD %s, CID %s", info[1] & 0x01 ? "yes" : "no", info[2] & 0x02 ? "yes" : "no",
             info[2] & 0x01 ? "yes" : "no");
        /* Frame waiting time = 256 * 16 / fc * 2^FWI, fc = 13.56 MHz */
        emit(INK_DIM, "", "FWI %d: frame waiting time %.2f ms", fwi, 4096.0 / 13.56e6 * (double)(1 << fwi) * 1000.0);
    }
    emit(INK_DIM, "", "max transceive %d B", call_int(s, t, "getMaxTransceiveLength"));
}

static void read_nfcf(Scan *s, const Tech *t)
{
    Uint8 pmm[8], code[2];
    section("NFC-F  JIS X 6319-4 (FeliCa)");
    int pmm_count = call_bytes(s, t, "getManufacturer", pmm, sizeof pmm);
    int code_count = call_bytes(s, t, "getSystemCode", code, sizeof code);
    emit_bytes(INK_TEXT, "PMm", "", pmm, SDL_max(pmm_count, 0));
    if (pmm_count == 8) emit(INK_DIM, "", "IC code %02X %02X, response time parameters %02X..%02X", pmm[0], pmm[1], pmm[2], pmm[7]);
    if (code_count == 2) {
        int system = code[0] << 8 | code[1];
        const char *name = system == 0x0003 ? "transit IC (Suica, PASMO...)"
                         : system == 0x12FC ? "NFC Forum Type 3 (NDEF)"
                         : system == 0x88B4 ? "FeliCa Lite-S"
                         : system == 0xFE00 ? "common area (e-money)"
                         : "?";
        emit(INK_TEXT, "SYS", "%04X  %s", system, name);
    }
    emit(INK_DIM, "", "max transceive %d B", call_int(s, t, "getMaxTransceiveLength"));
}

static void read_isodep(Scan *s, const Tech *t, bool nfca)
{
    Uint8 bytes[64];
    char text[80];
    section("ISO-DEP  ISO/IEC 14443-4");
    /* NFC-A cards send historical bytes in their ATS, NFC-B cards a higher layer response in ATTRIB. */
    int count = call_bytes(s, t, nfca ? "getHistoricalBytes" : "getHiLayerResponse", bytes, sizeof bytes);
    emit_bytes(INK_TEXT, nfca ? "HIST" : "HILR", nfca ? "historical bytes (ATS)" : "higher layer response", bytes, SDL_max(count, 0));
    if (count > 0) {
        int letters = 0;
        for (int i = 0; i < count; i++) letters += bytes[i] >= 0x20 && bytes[i] < 0x7F;
        if (letters * 4 >= count * 3) {
            text_from(bytes, count, false, text, sizeof text);
            emit(INK_DIM, "", "as text: \"%s\"", text);
        } else if (bytes[0] == 0x80) {
            emit(INK_DIM, "", "category 80: compact-TLV objects (ISO 7816-4)");
        }
    }
    emit(INK_DIM, "", "extended length APDUs: %s", call_bool(s, t, "isExtendedLengthApduSupported") ? "yes" : "no");
    emit(INK_DIM, "", "max transceive %d B, timeout %d ms", call_int(s, t, "getMaxTransceiveLength"), call_int(s, t, "getTimeout"));
}

/* ---------------------------------------------------------------- NDEF */

static void read_ndef(Scan *s, const Tech *ndef)
{
    static Uint8 raw[8192];
    char type[96];
    section("NDEF  NFC Forum data format");
    jmethodID get_type = method(s, ndef, "getType", "()Ljava/lang/String;");
    jstring type_string = get_type ? (jstring)(*s->env)->CallObjectMethod(s->env, ndef->object, get_type) : NULL;
    if (caught(s)) type_string = NULL;
    java_string(s->env, type_string, type, sizeof type);
    const char *forum = SDL_strncmp(type, "org.nfcforum.ndef.type", 22) == 0 ? type + 22 : NULL;
    if (forum != NULL) emit(INK_TEXT, "TYPE", "NFC Forum Type %s (%s)", forum, type);
    else emit(INK_TEXT, "TYPE", "%s", SDL_strcmp(type, "com.nxp.ndef.mifareclassic") == 0 ? "MIFARE Classic (NXP mapping)" : type);
    emit(INK_TEXT, "SIZE", "max %d B, %s%s", call_int(s, ndef, "getMaxSize"), call_bool(s, ndef, "isWritable") ? "writable" : "read-only",
         call_bool(s, ndef, "canMakeReadOnly") ? ", can be locked" : "");

    /* Android read the message during discovery: no I/O here. */
    jmethodID get_message = method(s, ndef, "getCachedNdefMessage", "()Landroid/nfc/NdefMessage;");
    jobject message = get_message ? (*s->env)->CallObjectMethod(s->env, ndef->object, get_message) : NULL;
    if (caught(s)) message = NULL;
    if (message == NULL) {
        emit(INK_WARN, "MSG", "none: the tag is formatted but empty");
        return;
    }
    Tech msg = {message, (*s->env)->GetObjectClass(s->env, message)};
    int length = call_bytes(s, &msg, "toByteArray", raw, sizeof raw);
    if (length <= 0) {
        emit(INK_WARN, "MSG", "empty");
        return;
    }
    emit(INK_TEXT, "MSG", "%d bytes raw", length);
    emit_hex(INK_TEXT, raw, length, 0, 0, 0);
    ndef_records(raw, length, 0, "R", 0);
}

/* ---------------------------------------------------------------- MIFARE Ultralight / NTAG */

static void probe_ultralight(Scan *s, const Tech *t)
{
    Uint8 answer[64];
    static Uint8 memory[256 * 4];
    section("MIFARE Ultralight / NTAG  commands");
    int type = call_int(s, t, "getType");
    emit(INK_TEXT, "TYPE", "%s", type == 1 ? "ULTRALIGHT" : type == 2 ? "ULTRALIGHT_C" : "unknown");
    if (!tech_connect(s, t)) return;

    const char *name = type == 2 ? "MIFARE Ultralight C" : "MIFARE Ultralight or NTAG203";
    int pages = type == 2 ? 48 : 16, product_pages = 0;
    static const Uint8 get_version[] = {0x60};
    int count = exchange(s, t, "GET_VERSION", get_version, 1, answer, sizeof answer);
    if (count == 8) {
        emit(INK_DIM, "", "vendor %02X %s, type %02X, subtype %02X, v%d.%d, storage %02X, protocol %02X", answer[1], manufacturer(answer[1]),
             answer[2], answer[3], answer[4], answer[5], answer[6], answer[7]);
        int bytes = 1 << SDL_min(answer[6] >> 1, 30); /* the byte comes from the tag: keep the shift defined */
        emit(INK_DIM, "", "user memory %s%d B", answer[6] & 1 ? "between " : "", bytes);
        for (size_t i = 0; i < SDL_arraysize(type2_products); i++) {
            if (type2_products[i].type == answer[2] && type2_products[i].storage == answer[6]) {
                name = type2_products[i].name;
                pages = product_pages = type2_products[i].pages;
            }
        }
        /* The originality signature: 32 bytes of ECC (secp128r1) over the UID, signed by NXP. */
        static const Uint8 read_sig[] = {0x3C, 0x00};
        count = exchange(s, t, "READ_SIG (originality signature, ECC secp128r1)", read_sig, 2, answer, sizeof answer);
        if (count < 0 && !reconnect(s, t)) return;
    } else {
        /* Older chips answer GET_VERSION with a NAK and fall back to idle. */
        emit(INK_DIM, "", "no GET_VERSION: an older chip");
        if (!reconnect(s, t)) return;
    }
    emit(INK_OK, "CHIP", "%s, %d pages of 4 bytes", name, pages);

    /* READ (30 nn) answers four pages, 16 bytes, at a time. */
    emit(INK_DIM, "READ", "30 nn, four pages per command:");
    int read = 0;
    while (read < pages && !stopped(s)) {
        Uint8 command[2] = {0x30, (Uint8)read};
        count = transceive(s, t, command, 2, answer, sizeof answer);
        if (count < 16) {
            emit(INK_WARN, "!!", "READ p%02X: %s (pages behind a password answer NAK)", read, count < 0 ? s->error : "short answer");
            reconnect(s, t);
            break;
        }
        int take = SDL_min(4, pages - read);
        SDL_memcpy(memory + read * 4, answer, (size_t)take * 4);
        read += take;
    }
    emit_hex(INK_TEXT, memory, read * 4, 0, 4, 'p');
    type2_notes(memory, read, product_pages);
    tech_close(s, t);
}

/* ---------------------------------------------------------------- MIFARE Classic */

static void probe_classic(Scan *s, const Tech *t)
{
    /* Keys anyone can know: factory default, the MAD key, the NFC Forum key, zeros. */
    static const Uint8 keys[4][6] = {
        {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
        {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5},
        {0xD3, 0xF7, 0xD3, 0xF7, 0xD3, 0xF7},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    static const char *const types[3] = {"CLASSIC", "PLUS", "PRO"};
    JNIEnv *env = s->env;
    section("MIFARE Classic  sector dump");
    int type = call_int(s, t, "getType");
    int sectors = call_int(s, t, "getSectorCount");
    emit(INK_TEXT, "TYPE", "%s, %d B, %d sectors, %d blocks of 16 B", type >= 0 && type < 3 ? types[type] : "?", call_int(s, t, "getSize"),
         sectors, call_int(s, t, "getBlockCount"));
    emit(INK_DIM, "", "key A: FFFFFFFFFFFF A0A1A2A3A4A5 D3F7D3F7D3F7 000000000000, key B: FFFFFFFFFFFF");
    if (sectors <= 0 || !tech_connect(s, t)) return;
    jmethodID auth[2] = {method(s, t, "authenticateSectorWithKeyA", "(I[B)Z"), method(s, t, "authenticateSectorWithKeyB", "(I[B)Z")};
    jmethodID first_block = method(s, t, "sectorToBlock", "(I)I");
    jmethodID block_count = method(s, t, "getBlockCountInSector", "(I)I");
    jmethodID read_block = method(s, t, "readBlock", "(I)[B");
    if (!auth[0] || !auth[1] || !first_block || !block_count || !read_block) return;

    int opened = 0;
    for (int sector = 0; sector < sectors && !stopped(s); sector++) {
        char key_name[8];
        SDL_snprintf(key_name, sizeof key_name, "S%02d", sector);
        int found = -1, side = 0;
        for (int k = 0; k < 5 && found < 0 && !stopped(s); k++) {
            side = k == 4; /* key A with each key, then key B with the factory key */
            jbyteArray key = (*env)->NewByteArray(env, 6);
            (*env)->SetByteArrayRegion(env, key, 0, 6, (const jbyte *)keys[k % 4]);
            jboolean ok = (*env)->CallBooleanMethod(env, t->object, auth[side], (jint)sector, key);
            (*env)->DeleteLocalRef(env, key);
            s->commands++;
            if (caught(s)) ok = JNI_FALSE;
            if (ok) found = k % 4;
            else if (!reconnect(s, t)) break; /* a failed authentication halts the card */
        }
        if (found < 0) {
            if (!s->lost) emit(INK_WARN, key_name, "locked: none of the default keys");
            continue;
        }
        opened++;
        int first = (*env)->CallIntMethod(env, t->object, first_block, (jint)sector);
        int count = (*env)->CallIntMethod(env, t->object, block_count, (jint)sector);
        if (caught(s)) continue;
        char hex[16];
        emit(INK_OK, key_name, "key %c %s, blocks %d-%d", side ? 'B' : 'A', hex_text(keys[found], 6, 0, hex, sizeof hex), first, first + count - 1);
        Uint8 data[16 * 16];
        int got = 0;
        for (int b = 0; b < count && b < 16; b++) {
            jbyteArray block = (jbyteArray)(*env)->CallObjectMethod(env, t->object, read_block, (jint)(first + b));
            s->commands++;
            if (caught(s) || block == NULL) {
                emit(INK_WARN, "", "block %d: %s", first + b, s->error);
                break;
            }
            copy_bytes(env, block, data + got, 16);
            (*env)->DeleteLocalRef(env, block);
            got += 16;
            s->received += 16;
        }
        emit_hex(INK_TEXT, data, got, first * 16, 16, 'b');
        if (sector == 0 && got >= 16) {
            /* The manufacturer block: NUID, BCC, then what the maker wrote (often SAK and ATQA). */
            Uint8 bcc = data[0] ^ data[1] ^ data[2] ^ data[3];
            emit(INK_DIM, "", "block 0: UID %02X%02X%02X%02X BCC %02X (%s), maker data %02X %02X %02X..", data[0], data[1], data[2], data[3],
                 data[4], bcc == data[4] ? "ok" : "bad", data[5], data[6], data[7]);
        }
        if (got >= 16 && got == count * 16) classic_access(data + got - 16, sector);
    }
    emit(opened == sectors ? INK_OK : INK_TEXT, "SUM", "%d of %d sectors open with default keys", opened, sectors);
    if (opened > 0) emit(INK_DIM, "", "key A always reads back as 00; so does key B unless the access bits allow");
    tech_close(s, t);
}

/* ---------------------------------------------------------------- ISO 15693 */

static void probe_nfcv(Scan *s, const Tech *t)
{
    Uint8 answer[64];
    static Uint8 memory[64 * 32];
    section("NFC-V  ISO/IEC 15693");
    emit(INK_TEXT, "DSFID", "%02X", call_byte(s, t, "getDsfId"));
    emit(INK_TEXT, "FLAGS", "%02X  response flags", call_byte(s, t, "getResponseFlags"));
    if (!tech_connect(s, t)) return;
    /* Request flags 02: high data rate, not addressed (only one tag in the field). */
    static const Uint8 system_info[] = {0x02, 0x2B};
    int count = exchange(s, t, "GET SYSTEM INFORMATION", system_info, 2, answer, sizeof answer);
    int blocks = 0, block_size = 0;
    if (count >= 10 && (answer[0] & 0x01) == 0) {
        int info = answer[1], at = 10;
        emit(INK_DIM, "", "info flags %02X", info);
        if ((info & 0x01) && at < count) emit(INK_DIM, "", "DSFID %02X", answer[at++]);
        if ((info & 0x02) && at < count) emit(INK_DIM, "", "AFI %02X", answer[at++]);
        if ((info & 0x04) && at + 1 < count) {
            blocks = answer[at] + 1;
            block_size = (answer[at + 1] & 0x1F) + 1;
            emit(INK_DIM, "", "memory %d blocks of %d B = %d B", blocks, block_size, blocks * block_size);
            at += 2;
        }
        if ((info & 0x08) && at < count) emit(INK_DIM, "", "IC reference %02X", answer[at]);
    } else if (count >= 2) {
        emit(INK_WARN, "", "error flag set, code %02X", answer[1]);
    }
    if (blocks == 0) {
        if (count < 0 && !reconnect(s, t)) return;
        blocks = 8; /* not told: try the first few */
        block_size = 4;
    }
    blocks = SDL_min(blocks, 64);
    emit(INK_DIM, "READ", "02 20 nn: READ SINGLE BLOCK");
    int read = 0;
    for (; read < blocks && block_size <= 32 && !stopped(s); read++) {
        Uint8 command[3] = {0x02, 0x20, (Uint8)read};
        count = transceive(s, t, command, 3, answer, sizeof answer);
        if (count < 1 + block_size || (answer[0] & 0x01)) {
            emit(INK_WARN, "!!", "block %d: %s", read, count < 0 ? s->error : "error or short answer");
            break;
        }
        SDL_memcpy(memory + read * block_size, answer + 1, (size_t)block_size);
    }
    emit_hex(INK_TEXT, memory, read * block_size, 0, (Uint8)block_size, 'b');
    tech_close(s, t);
}

/* ---------------------------------------------------------------- smart cards (ISO-DEP) */

static void desfire_version(Scan *s, const Tech *t)
{
    static const Uint8 get_version[] = {0x90, 0x60, 0x00, 0x00, 0x00}; /* native command 60 wrapped in an APDU */
    static const Uint8 more[] = {0x90, 0xAF, 0x00, 0x00, 0x00};
    Uint8 hw[9], sw_part[9], last[18];
    int sw;
    int count = apdu(s, t, "DESFire GetVersion, part 1: hardware", get_version, 5, hw, sizeof hw, &sw);
    if (count != 9 || sw != 0x91AF) return;
    count = apdu(s, t, "part 2: software (AF = continue)", more, 5, sw_part, sizeof sw_part, &sw);
    if (count != 9 || sw != 0x91AF) return;
    count = apdu(s, t, "part 3: UID, batch, production date", more, 5, last, sizeof last, &sw);
    const char *family = hw[1] == 0x01 ? "MIFARE DESFire" : hw[1] == 0x02 ? "MIFARE Plus" : hw[1] == 0x04 ? "NTAG (424 DNA?)" : hw[1] == 0x08 ? "MIFARE DESFire Light" : "?";
    const char *version = hw[1] != 0x01 ? "" : hw[3] == 0x00 ? " EV0" : hw[3] == 0x01 ? " EV1" : hw[3] == 0x12 ? " EV2" : hw[3] == 0x33 ? " EV3" : "";
    emit(INK_OK, "CHIP", "%s%s, vendor %02X %s", family, version, hw[0], manufacturer(hw[0]));
    emit(INK_DIM, "", "hw %d.%d, sw %d.%d, storage %s%d B, protocol %02X", hw[3], hw[4], sw_part[3], sw_part[4], hw[5] & 1 ? "> " : "",
         1 << SDL_min(hw[5] >> 1, 30), hw[6]);
    if (count == 16 && sw == 0x9100) emit(INK_DIM, "", "produced week %02X of 20%02X (BCD), batch %02X%02X%02X%02X%02X", last[12], last[13],
                                           last[7], last[8], last[9], last[10], last[11]);
}

static void probe_isodep(Scan *s, const Tech *t, bool nfca)
{
    static Uint8 answer[512];
    int sw;
    section("ISO-DEP  APDU trace");
    if (!tech_connect(s, t)) return;
    if (nfca) desfire_version(s, t);

    /* The Proximity Payment System Environment lists a payment card's applications. Nothing personal: that needs GPO and READ RECORD. */
    static const Uint8 select_ppse[] = {0x00, 0xA4, 0x04, 0x00, 0x0E, '2', 'P', 'A', 'Y', '.', 'S', 'Y', 'S', '.', 'D', 'D', 'F', '0', '1', 0x00};
    int count = s->lost ? -1 : apdu(s, t, "SELECT PPSE \"2PAY.SYS.DDF01\" (contactless payment directory)", select_ppse, sizeof select_ppse, answer, sizeof answer, &sw);
    if (count > 2 && sw == 0x9000) {
        emit(INK_DIM, "TLV", "answer as a BER-TLV tree:");
        tlv_tree(answer, count - 2, 1);
    } else if (!s->lost) {
        /* NFC Forum Type 4: the NDEF application, its Capability Container file E103. */
        static const Uint8 select_app[] = {0x00, 0xA4, 0x04, 0x00, 0x07, 0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01, 0x00};
        static const Uint8 select_cc[] = {0x00, 0xA4, 0x00, 0x0C, 0x02, 0xE1, 0x03};
        static const Uint8 read_cc[] = {0x00, 0xB0, 0x00, 0x00, 0x0F};
        count = apdu(s, t, "SELECT the NFC Forum Type 4 NDEF application", select_app, sizeof select_app, answer, sizeof answer, &sw);
        if (count >= 2 && sw == 0x9000) count = apdu(s, t, "SELECT the CC file E103", select_cc, sizeof select_cc, answer, sizeof answer, &sw);
        if (count >= 2 && sw == 0x9000) count = apdu(s, t, "READ BINARY 15 bytes of CC", read_cc, sizeof read_cc, answer, sizeof answer, &sw);
        if (count >= 17 && sw == 0x9000) {
            const Uint8 *cc = answer;
            emit(INK_DIM, "CC", "length %d, mapping version %d.%d, MLe %d, MLc %d", cc[0] << 8 | cc[1], cc[2] >> 4, cc[2] & 0x0F,
                 cc[3] << 8 | cc[4], cc[5] << 8 | cc[6]);
            if (cc[7] == 0x04) {
                emit(INK_DIM, "", "NDEF file %02X%02X, max %d B, read %s, write %s", cc[9], cc[10], cc[11] << 8 | cc[12],
                     cc[13] == 0x00 ? "free" : "locked", cc[14] == 0x00 ? "free" : cc[14] == 0xFF ? "never" : "proprietary");
            }
        }
    }
    tech_close(s, t);
}

/* ---------------------------------------------------------------- one tag, start to end */

static void read_tag(JNIEnv *env, jobject tag_object)
{
    Scan scan;
    SDL_zero(scan);
    scan.env = env;
    Scan *s = &scan;
    Uint64 start = SDL_GetTicksNS();
    Tech tag = {tag_object, (*env)->FindClass(env, "android/nfc/Tag")};

    Uint8 uid[16];
    int uid_length = SDL_max(call_bytes(s, &tag, "getId", uid, sizeof uid), 0);
    char hex[48];
    SDL_LockMutex(report.lock);
    hex_text(uid, uid_length, ':', report.uid, sizeof report.uid);
    SDL_UnlockMutex(report.lock);
    SDL_Log("Tag: UID %s", hex_text(uid, uid_length, ':', hex, sizeof hex));

    /* Which technologies: getTechList() names classes, "android.nfc.tech.NfcA"... */
    jmethodID get_techs = method(s, &tag, "getTechList", "()[Ljava/lang/String;");
    jobjectArray techs = get_techs ? (jobjectArray)(*env)->CallObjectMethod(env, tag_object, get_techs) : NULL;
    if (caught(s)) techs = NULL;
    char list[256] = "";
    bool formatable = false;
    for (jsize i = 0; techs != NULL && i < (*env)->GetArrayLength(env, techs); i++) {
        char name[80];
        jstring item = (jstring)(*env)->GetObjectArrayElement(env, techs, i);
        java_string(env, item, name, sizeof name);
        (*env)->DeleteLocalRef(env, item);
        const char *shortName = SDL_strncmp(name, "android.nfc.tech.", 17) == 0 ? name + 17 : name;
        if (SDL_strcmp(shortName, "NdefFormatable") == 0) formatable = true;
        if (list[0] != '\0') SDL_strlcat(list, " ", sizeof list);
        SDL_strlcat(list, shortName, sizeof list);
    }

    Tech nfca, nfcb, nfcf, nfcv, isodep, classic, ultralight, ndef, barcode;
    bool has_a = tech_get(s, tag_object, "NfcA", &nfca), has_b = tech_get(s, tag_object, "NfcB", &nfcb);
    bool has_f = tech_get(s, tag_object, "NfcF", &nfcf), has_v = tech_get(s, tag_object, "NfcV", &nfcv);
    bool has_isodep = tech_get(s, tag_object, "IsoDep", &isodep);
    bool has_classic = tech_get(s, tag_object, "MifareClassic", &classic);
    bool has_ultralight = tech_get(s, tag_object, "MifareUltralight", &ultralight);
    bool has_ndef = tech_get(s, tag_object, "Ndef", &ndef);
    bool has_barcode = tech_get(s, tag_object, "NfcBarcode", &barcode);

    read_uid(uid, uid_length, has_v, has_f);
    emit(INK_TEXT, "TECH", "%s", list);

    /* What the tag told Android while it was being discovered: no I/O yet. */
    int atqa = -1, sak = -1;
    if (has_a) read_nfca(s, &nfca, &atqa, &sak);
    if (has_b) read_nfcb(s, &nfcb);
    if (has_f) read_nfcf(s, &nfcf);
    if (has_isodep) read_isodep(s, &isodep, has_a);
    if (has_barcode) {
        Uint8 code[32];
        section("NFC BARCODE  Kovio");
        emit(INK_TEXT, "TYPE", "%d", call_int(s, &barcode, "getType"));
        emit_bytes(INK_TEXT, "DATA", "", code, SDL_max(call_bytes(s, &barcode, "getBarcode", code, sizeof code), 0));
    }
    if (has_ndef) read_ndef(s, &ndef);
    else if (formatable) emit(INK_WARN, "NDEF", "blank: NdefFormatable, can be formatted for NDEF");
    else emit(INK_DIM, "NDEF", "none");

    /* Then ask the tag itself, one technology at a time. */
    if (has_ultralight && !stopped(s)) probe_ultralight(s, &ultralight);
    if (has_classic && !stopped(s)) probe_classic(s, &classic);
    if (has_v && !stopped(s)) probe_nfcv(s, &nfcv);
    if (has_isodep && !stopped(s)) probe_isodep(s, &isodep, has_a);

    section("END");
    if (s->lost) emit(INK_ERR, "LOST", "the tag left the field: hold it still until END");
    emit(INK_DIM, "STATS", "%d commands, %d B sent, %d B received, %.0f ms", s->commands, s->sent, s->received,
         (double)(SDL_GetTicksNS() - start) / 1e6);
}

/* The scan thread: waits for tags from NfcReader.poll() and reads each, so the screen never waits for a card. */
static int SDLCALL scan_thread(void *unused)
{
    (void)unused;
    JNIEnv *env = jni(); /* SDL attaches threads it created to the Java VM */
    while (!SDL_GetAtomicInt(&quitting)) {
        (*env)->PushLocalFrame(env, 256);
        jobject tag = (*env)->CallStaticObjectMethod(env, nfc.reader, nfc.poll);
        if (failed(env)) tag = NULL;
        if (tag == NULL) {
            (*env)->PopLocalFrame(env, NULL);
            SDL_Delay(20);
            continue;
        }
        SDL_LockMutex(report.lock);
        report.line_count = 0;
        report.blob_used = 0;
        report.tags_read++;
        report.read_at = SDL_GetTicks();
        report.busy = true;
        SDL_UnlockMutex(report.lock);
        read_tag(env, tag);
        SDL_LockMutex(report.lock);
        report.busy = false;
        SDL_UnlockMutex(report.lock);
        (*env)->PopLocalFrame(env, NULL);
    }
    return 0;
}

static SDL_Thread *scan_start(void)
{
    return nfc.reader != NULL ? SDL_CreateThread(scan_thread, "nfc-scan", NULL) : NULL;
}

#else /* not Android: the program still builds and explains itself */

static bool nfc_open(void) { return false; }
static int nfc_start(void) { return NFC_NO_HOST; }
static int nfc_status(void) { return NFC_NO_HOST; }
static void nfc_open_settings(void) {}
static void nfc_close(void) {}
static SDL_Thread *scan_start(void) { return NULL; }

#endif

/* ---------------------------------------------------------------- drawing */

enum { BUTTON_SMALLER, BUTTON_BIGGER, BUTTON_COPY, BUTTON_SETTINGS, BUTTON_COUNT };
static const char *const button_labels[BUTTON_COUNT] = {"A-", "A+", "COPY", "NFC SETTINGS"};

/* Text uses SDL's 8x8 debug font at a whole zoom, so it stays sharp: 8 * zoom pixels per character. */
typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    float width, height;
    SDL_FRect safe; /* not under a notch or the system bars, in pixels */
    float unit;     /* 1/360 of the short side, which counts as at most 480 dp on a tablet */
    int zoom;
    float scroll, content_height, body_top;
    SDL_FRect buttons[BUTTON_COUNT];
    bool button_shown[BUTTON_COUNT];
    char toast[64];
    Uint64 toast_until;
} Screen;

static void layout(Screen *screen)
{
    int width = 0, height = 0;
    SDL_GetRenderOutputSize(screen->renderer, &width, &height);
    screen->width = (float)width;
    screen->height = (float)height;
    /* On a tablet the short side counts as at most 480 dp, so text and buttons keep a phone-like size. */
    screen->unit = SDL_min((float)SDL_min(width, height), 480.0f * SDL_max(1.0f, SDL_GetWindowDisplayScale(screen->window))) / 360.0f;
    if (screen->zoom == 0) screen->zoom = SDL_max(1, (int)SDL_roundf(screen->unit));
    screen->safe = (SDL_FRect){0, 0, (float)width, (float)height};
    SDL_Rect safe;
    float density = SDL_GetWindowPixelDensity(screen->window);
    if (density > 0 && SDL_GetWindowSafeArea(screen->window, &safe)) {
        screen->safe = (SDL_FRect){safe.x * density, safe.y * density, safe.w * density, safe.h * density};
    }
}

static float char_width(const Screen *s) { return 8.0f * (float)s->zoom; }
static float line_height(const Screen *s) { return 10.0f * (float)s->zoom; }
static float margin(const Screen *s) { return 8.0f * s->unit; }
static float left(const Screen *s) { return s->safe.x + margin(s); }

static int columns(const Screen *s)
{
    return SDL_max(16, (int)((s->safe.w - 2 * margin(s)) / char_width(s)));
}

static void set_ink(SDL_Renderer *renderer, Uint8 ink)
{
    Uint32 rgb = palette[ink];
    SDL_SetRenderDrawColor(renderer, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255);
}

static void text_at(const Screen *s, float x, float y, Uint8 ink, const char *text)
{
    float zoom = (float)s->zoom;
    set_ink(s->renderer, ink);
    SDL_SetRenderScale(s->renderer, zoom, zoom);
    SDL_RenderDebugText(s->renderer, SDL_floorf(x / zoom), SDL_floorf(y / zoom), text);
    SDL_SetRenderScale(s->renderer, 1.0f, 1.0f);
}

/* Draws text in lines of at most `width` characters, breaking at spaces when it can. Returns the number of lines. */
static int wrap(const Screen *s, const char *text, float x, float y, int width, Uint8 ink, bool draw)
{
    char line[LINE_TEXT + 8];
    const char *p = text;
    int lines = 0;
    width = SDL_max(width, 4);
    do {
        const char *end = p, *space = NULL;
        int count = 0;
        while (*end != '\0' && count < width) {
            if (*end == ' ') space = end;
            do end++; while ((*end & 0xC0) == 0x80); /* the rest of a UTF-8 character */
            count++;
        }
        if (*end != '\0' && *end != ' ' && space != NULL && space > p) end = space;
        if (draw) {
            size_t length = SDL_min((size_t)(end - p), sizeof line - 1);
            SDL_memcpy(line, p, length);
            line[length] = '\0';
            text_at(s, x, y + (float)lines * line_height(s), ink, line);
        }
        lines++;
        p = *end == ' ' ? end + 1 : end;
    } while (*p != '\0');
    return lines;
}

/* How a hex dump fits in `cols` characters: bytes per row, labelled by index or address, with an ASCII column or not. */
static int hex_layout(const Line *line, int cols, bool *by_index, bool *ascii)
{
    *by_index = false;
    *ascii = true;
    if (line->unit > 0) {
        *by_index = true;
        if (6 + 4 * line->unit <= cols) return line->unit; /* "p0A " + "XX " each + "|....|" */
        *ascii = false;
        if (4 + 3 * line->unit <= cols) return line->unit;
        *by_index = false;
        *ascii = true;
    }
    for (int n = 16; n >= 4; n /= 2) {
        if (7 + 4 * n <= cols) return n; /* "0000 " + "XX " each + "|....|" */
    }
    *ascii = false;
    return 4;
}

/* Draws (or only measures) one log line at y. Returns its height. */
static float draw_line(const Screen *s, const Line *line, float y, int cols, bool draw)
{
    float x = left(s), lh = line_height(s), cw = char_width(s);
    if (line->kind == LINE_SECTION) {
        y += lh / 2;
        int length = (int)SDL_utf8strlen(line->text);
        if (length + 4 > cols) return lh / 2 + lh * (float)wrap(s, line->text, x, y, cols, INK_HEAD, draw);
        if (draw) {
            char rule[256];
            int fill = SDL_min(cols - length - 4, (int)sizeof rule - 1);
            SDL_memset(rule, '-', (size_t)SDL_max(fill, 0));
            rule[SDL_max(fill, 0)] = '\0';
            text_at(s, x, y, INK_DIM, "--");
            text_at(s, x + 3 * cw, y, INK_HEAD, line->text);
            text_at(s, x + (float)(length + 4) * cw, y, INK_DIM, rule);
        }
        return lh * 1.5f;
    }
    if (line->kind == LINE_HEX) {
        bool by_index, ascii;
        int per_row = hex_layout(line, cols, &by_index, &ascii);
        int rows = (line->length + per_row - 1) / per_row;
        const Uint8 *bytes = report.blob + line->blob;
        int shown = 0;
        bool starred = false;
        for (int r = 0; r < rows; r++) {
            int offset = r * per_row, count = SDL_min(per_row, line->length - offset);
            /* Like hexdump: a row equal to the one before becomes "*", and further ones vanish. */
            bool repeat = r > 0 && count == per_row && SDL_memcmp(bytes + offset, bytes + offset - per_row, (size_t)per_row) == 0;
            if (repeat && starred) continue;
            starred = repeat;
            float row_y = y + lh * (float)shown++;
            if (!draw || row_y + lh < s->body_top || row_y > s->height) continue;
            if (repeat) {
                text_at(s, x, row_y, INK_ADDR, "*");
                continue;
            }
            char label[16], data[16 * 3 + 1], zeros[16 * 3 + 1], text[20];
            if (by_index) SDL_snprintf(label, sizeof label, "%c%02X", line->prefix, (line->base + offset) / line->unit);
            else SDL_snprintf(label, sizeof label, "%04X", line->base + offset);
            /* zero bytes in a dimmer colour, like most hex viewers */
            for (int i = 0; i < per_row; i++) {
                const char *cell = "   ";
                char digits[4];
                if (i < count) {
                    SDL_snprintf(digits, sizeof digits, "%02X ", bytes[offset + i]);
                    cell = digits;
                }
                bool zero = i < count && bytes[offset + i] == 0;
                SDL_memcpy(data + i * 3, zero ? "   " : cell, 3);
                SDL_memcpy(zeros + i * 3, zero ? "00 " : "   ", 3);
                Uint8 c = i < count ? bytes[offset + i] : ' ';
                text[i] = c >= 0x20 && c < 0x7F ? (char)c : '.';
            }
            data[per_row * 3] = zeros[per_row * 3] = '\0';
            text[count] = '\0';
            int label_width = by_index ? 4 : 5;
            text_at(s, x, row_y, INK_ADDR, label);
            text_at(s, x + (float)label_width * cw, row_y, line->ink, data);
            text_at(s, x + (float)label_width * cw, row_y, INK_DIM, zeros);
            if (ascii) {
                float ax = x + (float)(label_width + per_row * 3) * cw;
                text_at(s, ax, row_y, INK_DIM, "|");
                text_at(s, ax + cw, row_y, INK_KEY, text);
                text_at(s, ax + (float)(count + 1) * cw, row_y, INK_DIM, "|");
            }
        }
        return lh * (float)shown;
    }
    int width = cols - KEY_COLUMNS;
    int lines = wrap(s, line->text, x + KEY_COLUMNS * cw, y, width, line->ink, false);
    if (draw && y + lh * (float)lines >= s->body_top && y <= s->height) {
        bool own = line->ink == INK_ERR || line->ink == INK_WARN || line->ink == INK_TX || line->ink == INK_RX;
        if (line->key[0] != '\0') text_at(s, x, y, own ? line->ink : INK_KEY, line->key);
        wrap(s, line->text, x + KEY_COLUMNS * cw, y, width, line->ink, true);
    }
    return lh * (float)lines;
}

/* What the log shows before the first tag: a little boot sequence that depends on the NFC status. */
static int boot_lines(int status, Line *lines, bool cursor)
{
    static const struct {
        int status;
        Uint8 ink;
        const char *key, *text;
    } script[] = {
        {-1, INK_HEAD, "", "nfc-reader 2.0"},
        {-1, INK_DIM, "", "SDL3 + JNI + android.nfc"},
        {NFC_NO_HOST, INK_TEXT, "$", "loadClass(\"io.nativeforge.feature.runner.NfcReader\")"},
        {NFC_NO_HOST, INK_ERR, "FAIL", "needs NativeForge on an Android phone"},
        {NFC_UNSUPPORTED, INK_TEXT, "$", "NfcAdapter.getDefaultAdapter()"},
        {NFC_UNSUPPORTED, INK_ERR, "FAIL", "null: this phone has no NFC chip"},
        {NFC_NO_PERMISSION, INK_TEXT, "$", "checkSelfPermission(\"android.permission.NFC\")"},
        {NFC_NO_PERMISSION, INK_ERR, "DENIED", "turn on Export > Permissions > NFC and export again"},
        {NFC_DISABLED, INK_TEXT, "$", "NfcAdapter.isEnabled()"},
        {NFC_DISABLED, INK_WARN, "OFF", "NFC is turned off: tap NFC SETTINGS, switch it on, come back"},
        {NFC_ENABLED, INK_TEXT, "$", "NfcReader.start(activity)"},
        {NFC_ENABLED, INK_OK, "OK", "reader mode: NFC-A B F V + barcode, NDEF check on"},
        {NFC_ENABLED, INK_DIM, "", "hold a card, sticker, key fob, passport or phone to the back of the phone"},
        {NFC_ENABLED, INK_DIM, "", "and keep it there until END: dumps take a second"},
    };
    int count = 0;
    for (size_t i = 0; i < SDL_arraysize(script); i++) {
        if (script[i].status != -1 && script[i].status != status) continue;
        Line *line = &lines[count++];
        SDL_zerop(line);
        line->ink = script[i].ink;
        SDL_strlcpy(line->key, script[i].key, sizeof line->key);
        SDL_strlcpy(line->text, script[i].text, sizeof line->text);
    }
    if (status == NFC_ENABLED) {
        Line *line = &lines[count++];
        SDL_zerop(line);
        line->ink = INK_TEXT;
        SDL_strlcpy(line->key, ">", sizeof line->key);
        SDL_snprintf(line->text, sizeof line->text, "waiting for a tag%s", cursor ? "_" : "");
    }
    return count;
}

static void button(Screen *s, int id, float *x, float y, float height)
{
    float cw = char_width(s);
    float width = SDL_max((float)(SDL_strlen(button_labels[id]) + 2) * cw, 44.0f * s->unit);
    SDL_FRect box = {*x, y, width, height};
    s->buttons[id] = box;
    s->button_shown[id] = true;
    SDL_SetRenderDrawColor(s->renderer, 20, 44, 28, 255);
    SDL_RenderFillRect(s->renderer, &box);
    set_ink(s->renderer, id == BUTTON_SETTINGS ? INK_WARN : INK_TEXT);
    SDL_RenderRect(s->renderer, &box);
    float label_width = (float)SDL_strlen(button_labels[id]) * cw;
    text_at(s, box.x + (box.w - label_width) / 2, box.y + (box.h - 8.0f * (float)s->zoom) / 2, id == BUTTON_SETTINGS ? INK_WARN : INK_HEAD,
            button_labels[id]);
    *x += width + 8 * s->unit;
}

static void draw(Screen *s, int status)
{
    SDL_Renderer *renderer = s->renderer;
    Uint64 now = SDL_GetTicks();
    float lh = line_height(s), cw = char_width(s);
    int cols = columns(s);
    SDL_SetRenderDrawColor(renderer, 6, 12, 8, 255);
    SDL_RenderClear(renderer);

    SDL_LockMutex(report.lock);

    /* The log, scrolled. What scrolls above the body is painted over by the header, drawn next. */
    float y = s->body_top + lh / 2 - s->scroll;
    if (report.tags_read == 0) {
        static Line boot[20];
        int count = boot_lines(status, boot, (now / 500) % 2 == 0);
        for (int i = 0; i < count; i++) y += draw_line(s, &boot[i], y, cols, true);
    } else {
        for (int i = 0; i < report.line_count; i++) {
            float height = draw_line(s, &report.lines[i], y, cols, false);
            if (y + height >= s->body_top && y <= s->height) draw_line(s, &report.lines[i], y, cols, true);
            y += height;
        }
        if (report.busy) {
            char spinner[24];
            SDL_snprintf(spinner, sizeof spinner, "reading %c", "|/-\\"[(now / 120) % 4]);
            text_at(s, left(s) + KEY_COLUMNS * cw, y + lh / 2, INK_WARN, spinner);
            y += lh * 1.5f;
        }
    }
    s->content_height = y + s->scroll - s->body_top + lh;

    /* The header: title, RF status, counters, buttons. */
    float top = s->safe.y + margin(s) / 2, x = left(s);
    SDL_FRect bar = {0, 0, s->width, s->body_top};
    SDL_SetRenderDrawColor(renderer, 10, 22, 14, 255);
    SDL_RenderFillRect(renderer, &bar);
    text_at(s, x, top, INK_HEAD, "NFC//READER");
    const char *badge;
    Uint8 badge_ink;
    if (report.busy) {
        badge = "[ RF  READING ]";
        badge_ink = INK_WARN;
    } else if (status == NFC_ENABLED) {
        badge = (now / 600) % 2 ? "[ RF  ON  * ]" : "[ RF  ON    ]";
        badge_ink = now - report.read_at < 800 && report.tags_read > 0 ? INK_HEAD : INK_OK;
    } else {
        badge = status == NFC_DISABLED ? "[ RF  OFF ]" : status == NFC_UNSUPPORTED ? "[ NO NFC ]" : status == NFC_NO_PERMISSION ? "[ NO PERM ]" : "[ NO HOST ]";
        badge_ink = status == NFC_DISABLED ? INK_WARN : INK_ERR;
    }
    text_at(s, s->safe.x + s->safe.w - margin(s) - (float)SDL_strlen(badge) * cw, top, badge_ink, badge);
    char counters[96];
    if (report.tags_read == 0) {
        SDL_snprintf(counters, sizeof counters, "tags 000  no tag yet");
    } else {
        Uint64 age = (now - report.read_at) / 100;
        SDL_snprintf(counters, sizeof counters, "tags %03d  t-%d.%ds  uid %s", report.tags_read, (int)(age / 10), (int)(age % 10), report.uid);
    }
    SDL_UnlockMutex(report.lock);
    if (now < s->toast_until) text_at(s, x, top + lh, INK_HEAD, s->toast);
    else text_at(s, x, top + lh, INK_DIM, counters);

    float button_y = top + 2.3f * lh, button_height = SDL_max(lh + 12 * s->unit, 30 * s->unit);
    float bx = x;
    SDL_zeroa(s->button_shown);
    button(s, BUTTON_SMALLER, &bx, button_y, button_height);
    button(s, BUTTON_BIGGER, &bx, button_y, button_height);
    button(s, BUTTON_COPY, &bx, button_y, button_height);
    if (status == NFC_DISABLED) button(s, BUTTON_SETTINGS, &bx, button_y, button_height);
    s->body_top = button_y + button_height + 6 * s->unit;
    set_ink(renderer, INK_DIM);
    SDL_RenderLine(renderer, 0, s->body_top - 1, s->width, s->body_top - 1);

    /* Scanlines: a dark line through every row of the font's dots, for the CRT look. */
    if (s->zoom >= 2) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 70);
        for (float line = (float)(s->zoom - 1); line < s->height; line += (float)s->zoom) SDL_RenderLine(renderer, 0, line, s->width, line);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
    SDL_RenderPresent(renderer);
}

static void scroll_by(Screen *s, float pixels)
{
    float limit = SDL_max(0.0f, s->content_height - (s->height - s->body_top));
    s->scroll = SDL_clamp(s->scroll + pixels, 0.0f, limit);
}

/* snprintf at text + *used that never runs past size, even when cut. */
static void append(char *text, size_t size, size_t *used, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(4);
static void append(char *text, size_t size, size_t *used, const char *format, ...)
{
    if (*used + 1 >= size) return;
    va_list args;
    va_start(args, format);
    int count = SDL_vsnprintf(text + *used, size - *used, format, args);
    va_end(args);
    if (count > 0) *used = SDL_min(*used + (size_t)count, size - 1);
}

/* COPY: the whole log as text, hex dumps 16 bytes per row, to the clipboard. */
static void copy_log(Screen *s)
{
    SDL_LockMutex(report.lock);
    size_t size = (size_t)report.line_count * (LINE_TEXT + KEY_SIZE + 8) + (size_t)(report.blob_used / 4 + 16) * 24 + 1;
    char *text = (char *)SDL_malloc(size);
    size_t used = 0;
    if (text != NULL) text[0] = '\0';
    for (int i = 0; text != NULL && i < report.line_count; i++) {
        const Line *line = &report.lines[i];
        if (line->kind == LINE_SECTION) {
            append(text, size, &used, "\n-- %s --\n", line->text);
        } else if (line->kind == LINE_PLAIN) {
            append(text, size, &used, "%-7s %s\n", line->key, line->text);
        } else {
            for (int offset = 0; offset < line->length; offset += 16) {
                int count = SDL_min(16, line->length - offset);
                const Uint8 *bytes = report.blob + line->blob + offset;
                char hex[52], ascii[17];
                for (int b = 0; b < count; b++) ascii[b] = bytes[b] >= 0x20 && bytes[b] < 0x7F ? (char)bytes[b] : '.';
                ascii[count] = '\0';
                append(text, size, &used, "        %04X  %-47s  |%s|\n", line->base + offset, hex_text(bytes, count, ' ', hex, sizeof hex), ascii);
            }
        }
    }
    int lines = report.line_count;
    SDL_UnlockMutex(report.lock);
    if (text == NULL) return;
    if (lines == 0) SDL_snprintf(s->toast, sizeof s->toast, "nothing to copy yet");
    else if (SDL_SetClipboardText(text)) SDL_snprintf(s->toast, sizeof s->toast, "copied %d lines to the clipboard", lines);
    else SDL_snprintf(s->toast, sizeof s->toast, "copy failed: %s", SDL_GetError());
    s->toast_until = SDL_GetTicks() + 2000;
    SDL_free(text);
}

static void tap(Screen *s, SDL_FPoint point)
{
    for (int id = 0; id < BUTTON_COUNT; id++) {
        if (!s->button_shown[id] || !SDL_PointInRectFloat(&point, &s->buttons[id])) continue;
        if (id == BUTTON_SMALLER) s->zoom = SDL_max(1, s->zoom - 1);
        if (id == BUTTON_BIGGER) s->zoom = SDL_min(8, s->zoom + 1);
        if (id == BUTTON_COPY) copy_log(s);
        if (id == BUTTON_SETTINGS) nfc_open_settings();
    }
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    Screen screen;
    SDL_zero(screen);
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN, &screen.window, &screen.renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(screen.renderer, 1);
    layout(&screen);

    report.lock = SDL_CreateMutex();
    int status = nfc_open() ? nfc_start() : NFC_NO_HOST;
    SDL_Thread *scanner = scan_start();
    Uint64 last_status_check = SDL_GetTicks();
    int last_tags = 0;

    bool running = true, dragging = false;
    float drag_y = 0, drag_distance = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
                    layout(&screen);
                    scroll_by(&screen, 0);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) running = false;
                    else if (event.key.key == SDLK_DOWN) scroll_by(&screen, 4 * line_height(&screen));
                    else if (event.key.key == SDLK_UP) scroll_by(&screen, -4 * line_height(&screen));
                    else if (event.key.key == SDLK_EQUALS || event.key.key == SDLK_KP_PLUS) screen.zoom = SDL_min(8, screen.zoom + 1);
                    else if (event.key.key == SDLK_MINUS || event.key.key == SDLK_KP_MINUS) screen.zoom = SDL_max(1, screen.zoom - 1);
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    scroll_by(&screen, -event.wheel.y * 3 * line_height(&screen));
                    break;
                case SDL_EVENT_FINGER_DOWN:
                    dragging = true;
                    drag_y = event.tfinger.y * screen.height;
                    drag_distance = 0;
                    break;
                case SDL_EVENT_FINGER_MOTION:
                    if (dragging) {
                        float y = event.tfinger.y * screen.height;
                        scroll_by(&screen, drag_y - y);
                        drag_distance += SDL_fabsf(drag_y - y);
                        drag_y = y;
                    }
                    break;
                case SDL_EVENT_FINGER_UP:
                    dragging = false;
                    if (drag_distance < 12 * screen.unit) tap(&screen, (SDL_FPoint){event.tfinger.x * screen.width, event.tfinger.y * screen.height});
                    break;
                case SDL_EVENT_DID_ENTER_FOREGROUND: /* back from the settings: NFC may be on now */
                    last_status_check = 0;
                    break;
                default:
                    break;
            }
        }

        /* NFC can be switched on and off at any time: check twice a second. */
        Uint64 now = SDL_GetTicks();
        if (now - last_status_check >= 500) {
            last_status_check = now;
            int current = nfc_status();
            /* Turned on since the start: start reader mode again so tags come to this app. */
            if (current == NFC_ENABLED && status != NFC_ENABLED) current = nfc_start();
            status = current;
        }
        SDL_LockMutex(report.lock);
        int tags = report.tags_read;
        SDL_UnlockMutex(report.lock);
        if (tags != last_tags) { /* a new tag: back to the top */
            last_tags = tags;
            screen.scroll = 0;
        }
        draw(&screen, status);
    }

    SDL_SetAtomicInt(&quitting, 1);
    if (scanner != NULL) SDL_WaitThread(scanner, NULL);
    nfc_close();
    SDL_DestroyMutex(report.lock);
    SDL_DestroyRenderer(screen.renderer);
    SDL_DestroyWindow(screen.window);
    SDL_Quit();
    return 0;
}
