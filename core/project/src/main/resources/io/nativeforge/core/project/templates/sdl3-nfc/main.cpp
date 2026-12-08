#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>
#endif

// NFC tag reader, low-level edition. Hold a tag, card, sticker, key fob or phone to the back of
// the phone and this program dumps what it can learn about it, as a terminal log:
//
//   - the UID, its size and the chip maker (ISO/IEC 7816-6), and the technologies Android found;
//   - what the anticollision told Android: NFC-A ATQA and SAK bits with a chip guess, NFC-B
//     protocol info (frame size, wait time), FeliCa IDm/PMm and system code, ISO 15693 DSFID,
//     ISO-DEP historical bytes and frame limits;
//   - the NDEF message as raw bytes, each record's header bits, TNF and type, and its payload
//     decoded: text, URI and its prefix code, smart poster, Wi-Fi, Bluetooth, Android app;
//   - commands sent to the tag with transceive(), shown as a trace (">>" sent, "<<" received):
//     GET_VERSION, READ_SIG and a page dump on MIFARE Ultralight and NTAG; a sector dump of
//     MIFARE Classic with the public default keys and the access bits decoded; GET SYSTEM INFO
//     and a block dump on ISO 15693; APDUs on smart cards (DESFire GetVersion, SELECT PPSE with
//     its BER-TLV answer as a tree, the NFC Forum Type 4 NDEF application and its CC file).
//
// Every command only reads: nothing is ever written to the tag. On bank cards it stops at the
// list of payment applications; the card number would need commands this program never sends.
//
// The screen is drawn with SDL3's 2D renderer and its 8x8 debug font. The tag is read with
// Android's own Java classes (android.nfc.Tag, android.nfc.tech.*) called from C++ through JNI
// (<jni.h>), on a std::thread of its own, so the screen keeps moving while a card is dumped.
//
// Android delivers tags to a Java callback, which C++ cannot implement, so the NativeForge host
// provides a tiny one: io.nativeforge.feature.runner.NfcReader. This program calls its static
// methods start(), status(), poll() and stop(). Exported apps need the NFC permission: this
// project already turns it on in its export settings (Export > Permissions > NFC).

using Bytes = std::vector<uint8_t>;

// What NfcReader.status() returns, plus one for when the host has no NfcReader.
enum class NfcStatus {
    Unsupported = 0,   // the phone has no NFC chip
    Disabled = 1,      // NFC is turned off in the settings
    Enabled = 2,       // ready: tags held to the phone arrive in poll()
    NoPermission = 3,  // an exported app without android.permission.NFC
    NoHost = 4,        // not running in NativeForge on Android
};

// ---------------------------------------------------------------- the log

// Colours, phosphor style.
enum Ink : uint8_t { Text, Dim, Key, Head, Ok, Warn, Err, Tx, Rx, Addr, InkCount };
constexpr uint32_t palette[InkCount] = {
    0x9cffb4,  // text: green
    0x4a8a5c,  // dim
    0xffb347,  // keys: amber
    0xeafff0,  // headings and decoded data: almost white
    0x4dff7c,  // ok
    0xffd75e,  // warnings
    0xff5f5f,  // errors
    0x6ccfff,  // bytes sent: cyan
    0xc9a0ff,  // bytes received: violet
    0x5fb8a0,  // hex dump addresses
};

constexpr size_t kMaxLines = 1400;
constexpr int kKeyColumns = 8;  // the left column: "UID", ">>", "S07"...

// One entry of the log: a key and its text, a section title, or a hex dump.
struct Line {
    enum class Kind { Plain, Section, Hex };
    Line(Kind kind, Ink ink, std::string key = {}, std::string text = {})
        : kind(kind), ink(ink), key(std::move(key)), text(std::move(text)) {}

    Kind kind;
    Ink ink;
    std::string key, text;
    Bytes bytes;      // Hex: the bytes
    int base = 0;     // Hex: address of the first byte
    int unit = 0;     // Hex: rows of this many bytes labelled by index (4 = pages, 16 = blocks), 0 = by address
    char prefix = 0;  // Hex with unit: 'p' for pages, 'b' for blocks
};

// Everything about the last tag. The scan thread writes it, the screen reads it: both hold the mutex.
struct Report {
    std::mutex mutex;
    std::vector<Line> lines;
    int tagsRead = 0;
    uint64_t readAt = 0;  // SDL_GetTicks() when the last tag arrived
    bool busy = false;    // still talking to it
    std::string uid;

    void add(Line line) {
        std::lock_guard<std::mutex> lock(mutex);
        if (lines.size() >= kMaxLines) return;
        if (lines.size() == kMaxLines - 1) line = {Line::Kind::Plain, Err, "!!", "log full: the rest is not shown"};
        lines.push_back(std::move(line));
    }
};

static Report report;

static std::string format(SDL_PRINTF_FORMAT_STRING const char* fmt, ...) SDL_PRINTF_VARARG_FUNC(1);
static std::string format(const char* fmt, ...) {
    char text[512];
    va_list args;
    va_start(args, fmt);
    SDL_vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    return text;
}

// Tags may hold any bytes: show control characters as dots.
static std::string printable(std::string text) {
    for (char& c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = '.';
    }
    return text;
}

static void emit(Ink ink, const std::string& key, const std::string& text) {
    report.add({Line::Kind::Plain, ink, key, printable(text)});
}

static void section(const std::string& title) { report.add({Line::Kind::Section, Head, {}, title}); }

// A hex dump; base is the address of the first byte. With a unit, rows hold one page or block each.
static void emitHex(Ink ink, Bytes bytes, int base = 0, int unit = 0, char prefix = 0) {
    if (bytes.empty()) return;
    Line line{Line::Kind::Hex, ink};
    line.bytes = std::move(bytes);
    line.base = base;
    line.unit = unit;
    line.prefix = prefix;
    report.add(std::move(line));
}

// Bytes as "04 A1 5C" or "04:A1:5C" (separator 0 for none).
static std::string hex(const uint8_t* bytes, size_t length, char separator = ' ') {
    std::string out;
    for (size_t i = 0; i < length; i++) {
        if (i > 0 && separator) out += separator;
        out += format("%02X", bytes[i]);
    }
    return out;
}

static std::string hex(const Bytes& bytes, char separator = ' ') { return hex(bytes.data(), bytes.size(), separator); }

// Short byte strings on the key's line, longer ones as a hex dump below it.
static void emitBytes(Ink ink, const std::string& key, const std::string& note, const Bytes& bytes) {
    std::string tail = note.empty() ? "" : "  " + note;
    if (bytes.size() <= 16) {
        emit(ink, key, (bytes.empty() ? std::string("(none)") : hex(bytes)) + tail);
    } else {
        emit(ink, key, format("%d bytes", static_cast<int>(bytes.size())) + tail);
        emitHex(ink, bytes);
    }
}

// "0010 0000"
static std::string bits8(unsigned value) {
    std::string out;
    for (int i = 0; i < 8; i++) {
        if (i == 4) out += ' ';
        out += (value & (0x80u >> i)) ? '1' : '0';
    }
    return out;
}

// Text from a tag for display: UTF-8 as is, UTF-16 converted (with or without a byte order mark).
static std::string textFrom(const uint8_t* bytes, size_t length, bool utf16 = false) {
    if (!utf16) return std::string(reinterpret_cast<const char*>(bytes), length);
    const char* from = "UTF-16BE";
    if (length >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) from = "UTF-16LE";
    if (length >= 2 && ((bytes[0] == 0xFF && bytes[1] == 0xFE) || (bytes[0] == 0xFE && bytes[1] == 0xFF))) {
        bytes += 2;
        length -= 2;
    }
    char* utf8 = SDL_iconv_string("UTF-8", from, reinterpret_cast<const char*>(bytes), length);
    if (!utf8) return {};
    std::string text(utf8);
    SDL_free(utf8);
    return text;
}

// ---------------------------------------------------------------- decoding (plain C++, no JNI)

// IC manufacturer codes of ISO/IEC 7816-6: the first byte of a 7 or 10 byte UID.
static const char* manufacturer(uint8_t code) {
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

// The chip family from ATQA and SAK, after NXP's application note AN10833. A guess: clones and phones copy them.
static const char* chipGuess(int atqa, int sak) {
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
        default: return (sak >= 0 && (sak & 0x20)) ? "ISO 14443-4 card" : "unknown chip";
    }
}

// ISO 7816-4 status words, and the DESFire ones (91xx).
static const char* swMeaning(int sw) {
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

// Who registered an application ID: its first 5 bytes (the RID).
static const char* aidName(const uint8_t* aid, size_t length) {
    struct Known {
        uint8_t rid[5];
        const char* name;
    };
    static const Known known[] = {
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
    for (const Known& k : known) {
        if (std::equal(k.rid, k.rid + 5, aid)) return k.name;
    }
    return "?";
}

constexpr const char* tnfNames[8] = {
    "empty", "NFC Forum well-known", "MIME type (RFC 2046)", "absolute URI (RFC 3986)",
    "NFC Forum external", "unknown", "unchanged (chunk)", "reserved",
};

// NFC Forum URI record: the first payload byte abbreviates the start of the URI.
constexpr const char* uriPrefixes[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:", "ftp://anonymous:anonymous@",
    "ftp://ftp.", "ftps://", "sftp://", "smb://", "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:",
    "rtsp://", "urn:", "pop:", "sip:", "sips:", "tftp:", "btspp://", "btl2cap://", "btgoep://", "tcpobex://",
    "irdaobex://", "file://", "urn:epc:id:", "urn:epc:tag:", "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:",
};

// Wi-Fi Simple Configuration attributes (application/vnd.wfa.wsc): 2-byte type, 2-byte length, value.
static void wifiAttributes(const uint8_t* p, size_t size, int depth) {
    for (size_t i = 0; i + 4 <= size;) {
        int type = p[i] << 8 | p[i + 1];
        size_t length = static_cast<size_t>(p[i + 2] << 8 | p[i + 3]);
        const uint8_t* value = p + i + 4;
        if (i + 4 + length > size) {
            emit(Err, "!!", format("attribute %04X runs past the payload", type));
            return;
        }
        int number = length >= 2 ? value[0] << 8 | value[1] : 0;
        auto flag = [number](int bit, const char* name) { return (number & bit) ? std::string(" ") + name : std::string(); };
        switch (type) {
            case 0x100E:
                emit(Dim, "", format("100E credential (%d bytes):", static_cast<int>(length)));
                if (depth < 2) wifiAttributes(value, length, depth + 1);
                break;
            case 0x1045: emit(Head, "", "SSID \"" + textFrom(value, length) + "\""); break;
            case 0x1003:
                emit(Text, "", format("auth %04X:", number) + flag(0x01, "open") + flag(0x02, "WPA-PSK") + flag(0x04, "shared") +
                                   flag(0x08, "WPA-EAP") + flag(0x10, "WPA2-EAP") + flag(0x20, "WPA2-PSK"));
                break;
            case 0x100F:
                emit(Text, "", format("encryption %04X:", number) + flag(0x01, "none") + flag(0x02, "WEP") + flag(0x04, "TKIP") +
                                   flag(0x08, "AES"));
                break;
            case 0x1027: emit(Text, "", format("network key: %d characters (not shown)", static_cast<int>(length))); break;
            case 0x1020: emit(Text, "", "MAC " + hex(value, length, ':')); break;
            default: break;
        }
        i += 4 + length;
    }
}

// Bluetooth EIR or LE advertising data: length, type, data.
static void bluetoothFields(const uint8_t* p, size_t size) {
    for (size_t i = 0; i < size;) {
        size_t length = p[i];
        if (length == 0) break;
        if (i + 1 + length > size) {
            emit(Err, "!!", format("field at %d runs past the payload", static_cast<int>(i)));
            return;
        }
        uint8_t type = p[i + 1];
        const uint8_t* d = p + i + 2;
        size_t count = length - 1;
        if ((type == 0x08 || type == 0x09) && count > 0) {
            emit(Head, "", std::string(type == 0x09 ? "device" : "short") + " name \"" + textFrom(d, count) + "\"");
        } else if (type == 0x0D && count == 3) {
            emit(Text, "", format("class of device %02X%02X%02X", d[2], d[1], d[0]));
        } else if (type == 0x1B && count == 7) {
            emit(Text, "", format("LE address %02X:%02X:%02X:%02X:%02X:%02X (%s)", d[5], d[4], d[3], d[2], d[1], d[0], d[6] ? "random" : "public"));
        } else {
            emit(Dim, "", format("field type %02X, %d bytes", type, static_cast<int>(count)));
        }
        i += 1 + length;
    }
}

static void ndefRecords(const uint8_t* message, size_t size, int base, const std::string& prefix, int depth);

// What a record's payload means, for the types worth decoding.
static void ndefPayload(int tnf, const std::string& type, const uint8_t* payload, size_t length, int base, const std::string& key, int depth) {
    if (tnf == 1 && type == "T" && length >= 1) {
        // Text: a status byte (bit 7 = UTF-16, bits 5..0 = length of the IANA language code), the code, the text.
        size_t language = payload[0] & 0x3F;
        bool utf16 = (payload[0] & 0x80) != 0;
        if (1 + language <= length) {
            emit(Dim, "", format("status %02X: %s, language \"%s\"", payload[0], utf16 ? "UTF-16" : "UTF-8", textFrom(payload + 1, language).c_str()));
            emit(Head, "", "\"" + textFrom(payload + 1 + language, length - 1 - language, utf16) + "\"");
            return;
        }
    } else if (tnf == 1 && type == "U" && length >= 1) {
        uint8_t code = payload[0];
        bool known = code < SDL_arraysize(uriPrefixes);
        const char* start = known ? uriPrefixes[code] : "";
        emit(Dim, "", format("prefix code %02X = \"%s\"%s", code, start, known ? "" : " (RFU)"));
        emit(Head, "", "-> " + std::string(start) + textFrom(payload + 1, length - 1));
        return;
    } else if (tnf == 1 && type == "Sp") {
        emit(Dim, "", "smart poster: a nested NDEF message");
        if (depth < 2) ndefRecords(payload, length, base, key + ".", depth + 1);
        return;
    } else if (tnf == 1 && (type == "Hs" || type == "Hr") && length >= 1) {
        emit(Dim, "", format("connection handover %s, version %d.%d", type[1] == 's' ? "select" : "request", payload[0] >> 4, payload[0] & 0x0F));
        if (depth < 2) ndefRecords(payload + 1, length - 1, base + 1, key + ".", depth + 1);
        return;
    } else if (tnf == 2) {
        if (type.rfind("text/", 0) == 0 || type == "application/json") {
            emit(Head, "", "\"" + textFrom(payload, length) + "\"");
            return;
        }
        if (type == "application/vnd.wfa.wsc") {
            emit(Dim, "", "Wi-Fi Simple Configuration (WSC) token");
            wifiAttributes(payload, length, 0);
            return;
        }
        if (type == "application/vnd.bluetooth.ep.oob" && length >= 8) {
            emit(Text, "", format("Bluetooth pairing, BD_ADDR %02X:%02X:%02X:%02X:%02X:%02X", payload[7], payload[6], payload[5], payload[4], payload[3], payload[2]));
            bluetoothFields(payload + 8, length - 8);
            return;
        }
        if (type == "application/vnd.bluetooth.le.oob") {
            emit(Text, "", "Bluetooth LE pairing");
            bluetoothFields(payload, length);
            return;
        }
    } else if (tnf == 3) {
        emit(Head, "", "-> " + type);
        return;
    } else if (tnf == 4 && type == "android.com:pkg") {
        emit(Head, "", "Android Application Record: opens " + textFrom(payload, length));
        return;
    } else if (tnf == 0) {
        return;
    }
    emitHex(Text, Bytes(payload, payload + length));
}

// Parses an NDEF message byte by byte (NFC Forum NDEF 1.0), instead of asking NdefMessage.
static void ndefRecords(const uint8_t* message, size_t size, int base, const std::string& prefix, int depth) {
    size_t offset = 0;
    int number = 0;
    while (offset < size) {
        uint8_t header = message[offset];
        size_t at = offset + 1;
        auto truncated = [&] { emit(Err, "!!", format("record at @%04X is cut short", base + static_cast<int>(offset))); };
        if (at >= size) return truncated();
        size_t typeLength = message[at++];
        uint64_t payloadLength;
        if (header & 0x10) {  // SR: short record, 1-byte payload length
            if (at >= size) return truncated();
            payloadLength = message[at++];
        } else {
            if (at + 4 > size) return truncated();
            payloadLength = uint64_t{message[at]} << 24 | uint64_t{message[at + 1]} << 16 | uint64_t{message[at + 2]} << 8 | message[at + 3];
            at += 4;
        }
        size_t idLength = 0;
        if (header & 0x08) {  // IL: an ID length follows
            if (at >= size) return truncated();
            idLength = message[at++];
        }
        if (at + typeLength + idLength + payloadLength > size) return truncated();
        size_t payloadAt = at + typeLength + idLength;
        int tnf = header & 0x07;
        std::string key = prefix + std::to_string(++number);
        std::string type = printable(textFrom(message + at, typeLength));
        std::string id = textFrom(message + at + typeLength, idLength);
        auto flag = [header](int bit, const char* name) { return (header & bit) ? name : ".."; };
        emit(Key, key, format("@%04X hdr %02X  %s %s %s %s %s  TNF %d", base + static_cast<int>(offset), header, flag(0x80, "MB"), flag(0x40, "ME"),
                              flag(0x20, "CF"), flag(0x10, "SR"), flag(0x08, "IL"), tnf));
        emit(Dim, "", format("TNF %d = %s", tnf, tnfNames[tnf]));
        emit(Text, "", format("type \"%s\" (%d B)%s, payload %u B @%04X", type.c_str(), static_cast<int>(typeLength),
                              idLength ? (", id \"" + id + "\"").c_str() : "", static_cast<unsigned>(payloadLength), base + static_cast<int>(payloadAt)));
        ndefPayload(tnf, type, message + payloadAt, static_cast<size_t>(payloadLength), base + static_cast<int>(payloadAt), key, depth);
        offset = payloadAt + static_cast<size_t>(payloadLength);
        if (header & 0x40) break;  // ME: message end
    }
}

// BER-TLV (ISO 7816-4, EMV) as an indented tree: tag, length, value; constructed tags hold more TLVs.
static void tlvTree(const uint8_t* p, size_t size, int depth) {
    struct Name {
        unsigned tag;
        const char* name;
        bool text;
    };
    static const Name names[] = {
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
    std::string indent(static_cast<size_t>(std::min(2 * depth, 15)), ' ');
    auto malformed = [&] { emit(Err, "!!", indent + "malformed TLV"); };
    for (size_t i = 0; i < size;) {
        if (p[i] == 0x00 || p[i] == 0xFF) {  // padding
            i++;
            continue;
        }
        unsigned tag = p[i++];
        bool constructed = (tag & 0x20) != 0;
        if ((tag & 0x1F) == 0x1F) {  // the tag goes on while bit 8 is set
            do {
                if (i >= size) return malformed();
                tag = tag << 8 | p[i];
            } while (p[i++] & 0x80);
        }
        if (i >= size) return malformed();
        size_t length = p[i++];
        if (length == 0x81 || length == 0x82) {
            size_t count = length - 0x80;
            if (i + count > size) return malformed();
            length = count == 1 ? p[i] : static_cast<size_t>(p[i] << 8 | p[i + 1]);
            i += count;
        } else if (length > 0x80) {
            return malformed();
        }
        if (i + length > size) return malformed();
        const Name* found = nullptr;
        for (const Name& n : names) {
            if (n.tag == tag) found = &n;
        }
        const char* name = found ? found->name : "?";
        std::string head = indent + format("%X %s", tag, name);
        if (constructed) {
            emit(Text, "", head + format(" (%d B)", static_cast<int>(length)));
            if (depth < 6) tlvTree(p + i, length, depth + 1);
        } else if (found && found->text) {
            emit(Text, "", head + ": \"" + textFrom(p + i, length) + "\"");
        } else if (tag == 0x4F) {
            emit(Head, "", indent + "4F AID " + hex(p + i, length, 0) + " (" + aidName(p + i, length) + ")");
        } else {
            emit(Text, "", head + ": " + hex(p + i, length));
        }
        i += length;
    }
}

// GET_VERSION answers of the NXP Type 2 chips: product type and storage size byte.
struct Type2Product {
    uint8_t type, storage;
    const char* name;
    int pages;
};
constexpr Type2Product type2Products[] = {
    {0x03, 0x0B, "MIFARE Ultralight EV1 (MF0UL11)", 20},
    {0x03, 0x0E, "MIFARE Ultralight EV1 (MF0UL21)", 41},
    {0x04, 0x0B, "NTAG210", 20},
    {0x04, 0x0E, "NTAG212", 41},
    {0x04, 0x0F, "NTAG213", 45},
    {0x04, 0x11, "NTAG215", 135},
    {0x04, 0x13, "NTAG216", 231},
};

// What the first pages and the configuration pages of a Type 2 tag say.
static void type2Notes(const Bytes& memory, int productPages) {
    int pages = static_cast<int>(memory.size() / 4);
    const uint8_t* m = memory.data();
    if (pages >= 3) {
        uint8_t bcc0 = 0x88 ^ m[0] ^ m[1] ^ m[2], bcc1 = m[4] ^ m[5] ^ m[6] ^ m[7];
        emit(Dim, "p00", format("UID0-2 + BCC0 %02X (%s)", m[3], bcc0 == m[3] ? "ok" : "bad"));
        emit(Dim, "p01", format("UID3-6, p02 BCC1 %02X (%s)", m[8], bcc1 == m[8] ? "ok" : "bad"));
        emit(Dim, "p02", format("static lock bytes %02X %02X: %s", m[10], m[11], (m[10] | m[11]) ? "some pages locked" : "unlocked"));
    }
    if (pages >= 4) {
        const uint8_t* cc = m + 12;
        emit(Dim, "p03", format("CC %02X %02X %02X %02X: %s, version %d.%d, %d data bytes, %s", cc[0], cc[1], cc[2], cc[3],
                                cc[0] == 0xE1 ? "NDEF magic E1" : "no NDEF magic", cc[1] >> 4, cc[1] & 0x0F, cc[2] * 8,
                                cc[3] == 0x00 ? "read/write" : cc[3] == 0x0F ? "read-only" : "custom access"));
    }
    // NTAG21x and Ultralight EV1: CFG0 (mirror, AUTH0), CFG1 (ACCESS), PWD, PACK are the last four pages.
    if (productPages > 0 && pages >= productPages) {
        const uint8_t* cfg0 = m + (productPages - 4) * 4;
        const uint8_t* cfg1 = cfg0 + 4;
        int auth0 = cfg0[3];
        emit(Dim, "CFG", format("AUTH0 %02X: %s", auth0, auth0 >= productPages ? "no password protection" : "password from that page on"));
        if (auth0 < productPages) emit(Warn, "", format("PROT %d: the password guards %s", cfg1[0] >> 7, (cfg1[0] & 0x80) ? "reads and writes" : "writes"));
        emit(Dim, "", format("ACCESS %02X: CFGLCK %d, AUTHLIM %d; PWD and PACK always read as 00", cfg1[0], (cfg1[0] >> 6) & 1, cfg1[0] & 7));
    }
}

// The access conditions C1 C2 C3 of each block, from trailer bytes 6..8, with their inverted copies.
static void classicAccess(const uint8_t* trailer, int sector) {
    uint8_t b6 = trailer[6], b7 = trailer[7], b8 = trailer[8];
    bool valid = ((~b6) & 0x0F) == (b7 >> 4) && ((~b6 >> 4) & 0x0F) == (b8 & 0x0F) && ((~b7) & 0x0F) == (b8 >> 4);
    std::string text = format("access %02X %02X %02X  C1C2C3:", b6, b7, b8);
    for (int i = 0; i < 4; i++) text += format(" %s%d%d%d", i == 3 ? "T=" : "", (b7 >> (4 + i)) & 1, (b8 >> i) & 1, (b8 >> (4 + i)) & 1);
    emit(valid ? Dim : Err, "", text + (valid ? "" : "  INVALID"));
    if (sector == 0) {
        emit(Dim, "", format("GPB %02X%s", trailer[9], trailer[9] == 0xC1 ? ": MAD v1 present" : trailer[9] == 0xC2 ? ": MAD v2 present" : ""));
    }
}

// ---------------------------------------------------------------- JNI

static std::atomic<bool> quitting{false};  // set when the program ends: the scan thread stops

#ifdef __ANDROID__

// SDL attaches each thread to the Java VM, std::thread ones too; local references live until a frame is popped.
static JNIEnv* jni() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }

// Frees the local references made inside a scope.
struct LocalFrame {
    JNIEnv* env;
    LocalFrame(JNIEnv* e, int capacity) : env(e) { env->PushLocalFrame(capacity); }
    ~LocalFrame() { env->PopLocalFrame(nullptr); }
    LocalFrame(const LocalFrame&) = delete;
    LocalFrame& operator=(const LocalFrame&) = delete;
};

// A Java exception must be cleared before the next JNI call. Returns true if there was one.
static bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();  // prints it to the Android log
    env->ExceptionClear();
    return true;
}

static std::string toString(JNIEnv* env, jstring text) {
    if (!text) return {};
    const char* utf = env->GetStringUTFChars(text, nullptr);
    if (!utf) return {};
    std::string result(utf);
    env->ReleaseStringUTFChars(text, utf);
    return result;
}

static Bytes bytesOf(JNIEnv* env, jbyteArray array) {
    if (!array) return {};
    Bytes bytes(static_cast<size_t>(env->GetArrayLength(array)));
    env->GetByteArrayRegion(array, 0, static_cast<jsize>(bytes.size()), reinterpret_cast<jbyte*>(bytes.data()));
    return bytes;
}

static jbyteArray newBytes(JNIEnv* env, const Bytes& bytes) {
    jbyteArray array = env->NewByteArray(static_cast<jsize>(bytes.size()));
    env->SetByteArrayRegion(array, 0, static_cast<jsize>(bytes.size()), reinterpret_cast<const jbyte*>(bytes.data()));
    return array;
}

// The host's NfcReader: start(), status(), poll(), stop() and openSettings().
class NfcBridge {
public:
    // Finds NfcReader. FindClass() on a native thread only sees Android's own classes, so the
    // class is loaded through the activity's class loader: activity.getClass().getClassLoader().
    bool open() {
        JNIEnv* env = jni();
        if (!env) return false;
        LocalFrame frame(env, 16);
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return false;
        jmethodID getLoader = env->GetMethodID(env->FindClass("java/lang/Class"), "getClassLoader", "()Ljava/lang/ClassLoader;");
        jobject loader = env->CallObjectMethod(env->GetObjectClass(activity), getLoader);
        jmethodID load = env->GetMethodID(env->FindClass("java/lang/ClassLoader"), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        jobject found = loader ? env->CallObjectMethod(loader, load, env->NewStringUTF("io.nativeforge.feature.runner.NfcReader")) : nullptr;
        if (failed(env) || !found) {
            SDL_Log("NfcReader not found: this NativeForge is too old to read NFC tags");
            return false;
        }
        auto reader = static_cast<jclass>(found);
        start_ = env->GetStaticMethodID(reader, "start", "(Landroid/app/Activity;)I");
        stop_ = env->GetStaticMethodID(reader, "stop", "(Landroid/app/Activity;)V");
        status_ = env->GetStaticMethodID(reader, "status", "(Landroid/content/Context;)I");
        poll_ = env->GetStaticMethodID(reader, "poll", "()Landroid/nfc/Tag;");
        openSettings_ = env->GetStaticMethodID(reader, "openSettings", "(Landroid/app/Activity;)Z");
        if (failed(env)) return false;
        reader_ = static_cast<jclass>(env->NewGlobalRef(reader));
        activity_ = env->NewGlobalRef(activity);
        return true;
    }

    bool isOpen() const { return reader_ != nullptr; }

    NfcStatus start() { return callStatus(start_); }
    NfcStatus status() { return callStatus(status_); }

    void openSettings() {
        if (!reader_) return;
        JNIEnv* env = jni();
        env->CallStaticBooleanMethod(reader_, openSettings_, activity_);
        failed(env);
    }

    // The oldest tag read since the last call (a local reference), or null. Any thread may call it.
    jobject poll(JNIEnv* env) {
        jobject tag = env->CallStaticObjectMethod(reader_, poll_);
        return failed(env) ? nullptr : tag;
    }

    void close() {
        if (!reader_) return;
        JNIEnv* env = jni();
        env->CallStaticVoidMethod(reader_, stop_, activity_);
        failed(env);
        env->DeleteGlobalRef(reader_);
        env->DeleteGlobalRef(activity_);
        reader_ = nullptr;
        activity_ = nullptr;
    }

private:
    NfcStatus callStatus(jmethodID method) {
        if (!reader_) return NfcStatus::NoHost;
        JNIEnv* env = jni();
        jint status = env->CallStaticIntMethod(reader_, method, activity_);
        return failed(env) ? NfcStatus::NoHost : static_cast<NfcStatus>(status);
    }

    jclass reader_ = nullptr;
    jobject activity_ = nullptr;
    jmethodID start_ = nullptr, stop_ = nullptr, status_ = nullptr, poll_ = nullptr, openSettings_ = nullptr;
};

// ---------------------------------------------------------------- talking to the tag

// A Java object and its class: the Tag, or one of its technologies (NfcA, IsoDep...).
struct Tech {
    jobject object = nullptr;
    jclass type = nullptr;
};

// One tag being read, on the scan thread: JNI calls with their exceptions caught and kept as text.
class Scan {
public:
    explicit Scan(JNIEnv* env) : env(env) {}

    JNIEnv* env;
    std::string error;  // the last Java exception, e.g. "TagLostException: Tag was lost."
    bool lost = false;  // the tag left the field: stop talking to it
    int commands = 0, sent = 0, received = 0;

    // Give up on a tag that left, or when the program ends.
    bool stopped() const { return lost || quitting; }

    // Clears a pending Java exception and keeps its text. Returns true if there was one.
    bool caught() {
        jthrowable thrown = env->ExceptionOccurred();
        if (!thrown) return false;
        env->ExceptionClear();
        jclass type = env->GetObjectClass(thrown);
        auto text = static_cast<jstring>(env->CallObjectMethod(thrown, env->GetMethodID(type, "toString", "()Ljava/lang/String;")));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            text = nullptr;
        }
        std::string full = toString(env, text);
        // "android.nfc.TagLostException: Tag was lost." without the package
        size_t colon = std::min(full.find(':'), full.size());
        size_t dot = full.rfind('.', colon);
        error = dot == std::string::npos ? full : full.substr(dot + 1);
        if (full.find("TagLostException") != std::string::npos) lost = true;
        if (text) env->DeleteLocalRef(text);
        env->DeleteLocalRef(type);
        env->DeleteLocalRef(thrown);
        return true;
    }

    jmethodID method(const Tech& t, const char* name, const char* signature) {
        jmethodID id = env->GetMethodID(t.type, name, signature);
        return caught() ? nullptr : id;
    }

    // Getters with no arguments; -1 when they throw.
    int getInt(const Tech& t, const char* name) {
        jmethodID id = method(t, name, "()I");
        if (!id) return -1;
        jint value = env->CallIntMethod(t.object, id);
        return caught() ? -1 : value;
    }

    int getShort(const Tech& t, const char* name) {
        jmethodID id = method(t, name, "()S");
        if (!id) return -1;
        jshort value = env->CallShortMethod(t.object, id);
        return caught() ? -1 : (value & 0xFFFF);
    }

    int getByte(const Tech& t, const char* name) {
        jmethodID id = method(t, name, "()B");
        if (!id) return -1;
        jbyte value = env->CallByteMethod(t.object, id);
        return caught() ? -1 : (value & 0xFF);
    }

    bool getBool(const Tech& t, const char* name) {
        jmethodID id = method(t, name, "()Z");
        if (!id) return false;
        jboolean value = env->CallBooleanMethod(t.object, id);
        return !caught() && value;
    }

    std::string getString(const Tech& t, const char* name) {
        jmethodID id = method(t, name, "()Ljava/lang/String;");
        if (!id) return {};
        auto text = static_cast<jstring>(env->CallObjectMethod(t.object, id));
        if (caught()) return {};
        std::string result = toString(env, text);
        if (text) env->DeleteLocalRef(text);
        return result;
    }

    // A getter returning byte[]; empty for null or an exception.
    Bytes getBytes(const Tech& t, const char* name) {
        jmethodID id = method(t, name, "()[B");
        if (!id) return {};
        auto array = static_cast<jbyteArray>(env->CallObjectMethod(t.object, id));
        if (caught() || !array) return {};
        Bytes bytes = bytesOf(env, array);
        env->DeleteLocalRef(array);
        return bytes;
    }

    // NfcA.get(tag), IsoDep.get(tag)...: nothing when the tag does not speak that technology.
    std::optional<Tech> tech(jobject tag, const char* name) {
        std::string className = std::string("android/nfc/tech/") + name;
        std::string signature = "(Landroid/nfc/Tag;)L" + className + ";";
        jclass type = env->FindClass(className.c_str());
        if (caught() || !type) return std::nullopt;
        jmethodID get = env->GetStaticMethodID(type, "get", signature.c_str());
        jobject object = get ? env->CallStaticObjectMethod(type, get, tag) : nullptr;
        if (caught() || !object) return std::nullopt;
        return Tech{object, type};
    }

    // Only one technology of a tag can be connected at a time.
    bool connect(const Tech& t) {
        jmethodID id = method(t, "connect", "()V");
        if (!id) return false;
        env->CallVoidMethod(t.object, id);
        if (!caught()) return true;
        emit(Err, "!!", "connect(): " + error);
        return false;
    }

    void close(const Tech& t) {
        if (jmethodID id = method(t, "close", "()V")) env->CallVoidMethod(t.object, id);
        caught();
    }

    // After a NAK or a failed authentication the chip falls back to idle: select it again.
    bool reconnect(const Tech& t) {
        close(t);
        if (lost) return false;
        jmethodID id = method(t, "connect", "()V");
        if (id) env->CallVoidMethod(t.object, id);
        if (id && !caught()) return true;
        lost = true;
        return false;
    }

    // tech.transceive(command): raw bytes to the tag and its answer; nothing if it throws.
    std::optional<Bytes> transceive(const Tech& t, const Bytes& command) {
        jmethodID id = method(t, "transceive", "([B)[B");
        if (!id) return std::nullopt;
        jbyteArray bytes = newBytes(env, command);
        auto reply = static_cast<jbyteArray>(env->CallObjectMethod(t.object, id, bytes));
        env->DeleteLocalRef(bytes);
        commands++;
        sent += static_cast<int>(command.size());
        if (caught()) return std::nullopt;
        Bytes answer = bytesOf(env, reply);
        if (reply) env->DeleteLocalRef(reply);
        received += static_cast<int>(answer.size());
        return answer;
    }

    // transceive() with a trace: ">>" what was sent, "<<" the answer and how long it took.
    std::optional<Bytes> exchange(const Tech& t, const std::string& what, const Bytes& command) {
        emit(Dim, "", what);
        emitBytes(Tx, ">>", "", command);
        uint64_t start = SDL_GetTicksNS();
        auto answer = transceive(t, command);
        if (!answer) {
            emit(Err, "!!", error);
            return std::nullopt;
        }
        emitBytes(Rx, "<<", format("%.1f ms", static_cast<double>(SDL_GetTicksNS() - start) / 1e6), *answer);
        return answer;
    }

    // An ISO 7816-4 APDU: the answer ends in a two-byte status word (returned in sw, -1 without one).
    std::optional<Bytes> apdu(const Tech& t, const std::string& what, const Bytes& command, int& sw) {
        sw = -1;
        auto answer = exchange(t, what, command);
        if (!answer || answer->size() < 2) return answer;
        sw = (*answer)[answer->size() - 2] << 8 | answer->back();
        emit(sw == 0x9000 || sw == 0x9100 || sw == 0x91AF ? Ok : Warn, "SW", format("%04X  %s", sw, swMeaning(sw)));
        return answer;
    }
};

// ---------------------------------------------------------------- what the tag said during discovery

static void readUid(const Bytes& uid, bool nfcv, bool nfcf) {
    emit(Head, "UID", uid.empty() ? "(none)" : hex(uid, ':'));
    size_t length = uid.size();
    if (nfcv && length == 8) {
        // ISO 15693 sends the UID least significant byte first: E0, maker, chip, serial.
        Bytes msb(uid.rbegin(), uid.rend());
        emit(Text, "", "MSB first " + hex(msb));
        emit(Dim, "", format("%s, maker %02X %s", msb[0] == 0xE0 ? "E0 = ISO 15693" : "not an E0 UID", msb[1], manufacturer(msb[1])));
    } else if (nfcf && length == 8) {
        emit(Dim, "", format("IDm: maker code %02X%02X, card id ", uid[0], uid[1]) + hex(uid.data() + 2, 6, 0));
    } else if (length == 4) {
        if (uid[0] == 0x08) emit(Warn, "", "4 B, random ID (RID 08): a new one every tap");
        else if ((uid[0] & 0x0F) == 0x0F) emit(Dim, "", format("4 B, non-unique ID (NUID x%X)", uid[0] >> 4));
        else emit(Dim, "", "4 B single size UID");
    } else if (length == 7 || length == 10) {
        emit(Dim, "", format("%d B %s size UID, maker %02X = %s", static_cast<int>(length), length == 7 ? "double" : "triple", uid[0], manufacturer(uid[0])));
    } else if (length > 0) {
        emit(Dim, "", format("%d B", static_cast<int>(length)));
    }
}

static void readNfcA(Scan& s, const Tech& t, int& atqa, int& sak) {
    section("NFC-A  ISO/IEC 14443-3 type A");
    Bytes atqaBytes = s.getBytes(t, "getAtqa");
    sak = s.getShort(t, "getSak");
    atqa = atqaBytes.size() == 2 ? atqaBytes[0] | atqaBytes[1] << 8 : -1;  // sent least significant byte first
    if (atqa >= 0) {
        static const char* const sizes[4] = {"single", "double", "triple", "RFU"};
        int frame = atqa & 0x1F, bit = 0;
        while (frame > 1) {
            frame >>= 1;
            bit++;
        }
        emit(Text, "ATQA", format("%02X %02X  = 0x%04X", atqaBytes[0], atqaBytes[1], atqa));
        emit(Dim, "", format("b8..7 %s size UID, b5..1 anticollision frame bit %d", sizes[(atqa >> 6) & 3], bit + 1));
    }
    if (sak >= 0) {
        emit(Text, "SAK", format("%02X  = ", sak & 0xFF) + bits8(static_cast<unsigned>(sak) & 0xFF));
        emit(Dim, "", format("b6 %d: %s", (sak >> 5) & 1, (sak & 0x20) ? "speaks ISO 14443-4 (APDUs)" : "no ISO 14443-4"));
        emit(Dim, "", format("b3 %d: UID %s", (sak >> 2) & 1, (sak & 0x04) ? "not complete (cascade)" : "complete"));
        if (sak & 0x08) emit(Dim, "", "b4 1: MIFARE Classic style memory");
    }
    emit(Ok, "CHIP", chipGuess(atqa, sak));
    emit(Dim, "", format("max transceive %d B", s.getInt(t, "getMaxTransceiveLength")));
}

static void readNfcB(Scan& s, const Tech& t) {
    static const int frameSizes[13] = {16, 24, 32, 40, 48, 64, 96, 128, 256, 512, 1024, 2048, 4096};
    section("NFC-B  ISO/IEC 14443-3 type B");
    Bytes info = s.getBytes(t, "getProtocolInfo");
    emitBytes(Text, "APP", "ATQB application data", s.getBytes(t, "getApplicationData"));
    emitBytes(Text, "PROTO", "protocol info", info);
    if (info.size() >= 3) {
        int fsci = info[1] >> 4, fwi = info[2] >> 4;
        emit(Dim, "", format("bit rates %02X, max frame %d B (FSCI %d)", info[0], fsci < 13 ? frameSizes[fsci] : 0, fsci));
        emit(Dim, "", format("ISO 14443-4: %s, NAD %s, CID %s", (info[1] & 0x01) ? "yes" : "no", (info[2] & 0x02) ? "yes" : "no",
                             (info[2] & 0x01) ? "yes" : "no"));
        // Frame waiting time = 256 * 16 / fc * 2^FWI, fc = 13.56 MHz
        emit(Dim, "", format("FWI %d: frame waiting time %.2f ms", fwi, 4096.0 / 13.56e6 * static_cast<double>(1 << fwi) * 1000.0));
    }
    emit(Dim, "", format("max transceive %d B", s.getInt(t, "getMaxTransceiveLength")));
}

static void readNfcF(Scan& s, const Tech& t) {
    section("NFC-F  JIS X 6319-4 (FeliCa)");
    Bytes pmm = s.getBytes(t, "getManufacturer");
    Bytes code = s.getBytes(t, "getSystemCode");
    emitBytes(Text, "PMm", "", pmm);
    if (pmm.size() == 8) emit(Dim, "", format("IC code %02X %02X, response time parameters %02X..%02X", pmm[0], pmm[1], pmm[2], pmm[7]));
    if (code.size() == 2) {
        int system = code[0] << 8 | code[1];
        const char* name = system == 0x0003   ? "transit IC (Suica, PASMO...)"
                           : system == 0x12FC ? "NFC Forum Type 3 (NDEF)"
                           : system == 0x88B4 ? "FeliCa Lite-S"
                           : system == 0xFE00 ? "common area (e-money)"
                                              : "?";
        emit(Text, "SYS", format("%04X  %s", system, name));
    }
    emit(Dim, "", format("max transceive %d B", s.getInt(t, "getMaxTransceiveLength")));
}

static void readIsoDep(Scan& s, const Tech& t, bool nfca) {
    section("ISO-DEP  ISO/IEC 14443-4");
    // NFC-A cards send historical bytes in their ATS, NFC-B cards a higher layer response in ATTRIB.
    Bytes bytes = s.getBytes(t, nfca ? "getHistoricalBytes" : "getHiLayerResponse");
    emitBytes(Text, nfca ? "HIST" : "HILR", nfca ? "historical bytes (ATS)" : "higher layer response", bytes);
    if (!bytes.empty()) {
        auto letters = std::count_if(bytes.begin(), bytes.end(), [](uint8_t b) { return b >= 0x20 && b < 0x7F; });
        if (letters * 4 >= static_cast<long>(bytes.size()) * 3) emit(Dim, "", "as text: \"" + textFrom(bytes.data(), bytes.size()) + "\"");
        else if (bytes[0] == 0x80) emit(Dim, "", "category 80: compact-TLV objects (ISO 7816-4)");
    }
    emit(Dim, "", std::string("extended length APDUs: ") + (s.getBool(t, "isExtendedLengthApduSupported") ? "yes" : "no"));
    emit(Dim, "", format("max transceive %d B, timeout %d ms", s.getInt(t, "getMaxTransceiveLength"), s.getInt(t, "getTimeout")));
}

// ---------------------------------------------------------------- NDEF

static void readNdef(Scan& s, const Tech& ndef) {
    section("NDEF  NFC Forum data format");
    std::string type = s.getString(ndef, "getType");
    const std::string forum = "org.nfcforum.ndef.type";
    if (type.rfind(forum, 0) == 0) emit(Text, "TYPE", "NFC Forum Type " + type.substr(forum.size()) + " (" + type + ")");
    else emit(Text, "TYPE", type == "com.nxp.ndef.mifareclassic" ? "MIFARE Classic (NXP mapping)" : type);
    emit(Text, "SIZE", format("max %d B, %s%s", s.getInt(ndef, "getMaxSize"), s.getBool(ndef, "isWritable") ? "writable" : "read-only",
                              s.getBool(ndef, "canMakeReadOnly") ? ", can be locked" : ""));

    // Android read the message during discovery: no I/O here.
    jmethodID getMessage = s.method(ndef, "getCachedNdefMessage", "()Landroid/nfc/NdefMessage;");
    jobject message = getMessage ? s.env->CallObjectMethod(ndef.object, getMessage) : nullptr;
    if (s.caught()) message = nullptr;
    if (!message) {
        emit(Warn, "MSG", "none: the tag is formatted but empty");
        return;
    }
    Bytes raw = s.getBytes(Tech{message, s.env->GetObjectClass(message)}, "toByteArray");
    if (raw.empty()) {
        emit(Warn, "MSG", "empty");
        return;
    }
    emit(Text, "MSG", format("%d bytes raw", static_cast<int>(raw.size())));
    emitHex(Text, raw);
    ndefRecords(raw.data(), raw.size(), 0, "R", 0);
}

// ---------------------------------------------------------------- MIFARE Ultralight / NTAG

static void probeUltralight(Scan& s, const Tech& t) {
    section("MIFARE Ultralight / NTAG  commands");
    int type = s.getInt(t, "getType");
    emit(Text, "TYPE", type == 1 ? "ULTRALIGHT" : type == 2 ? "ULTRALIGHT_C" : "unknown");
    if (!s.connect(t)) return;

    std::string name = type == 2 ? "MIFARE Ultralight C" : "MIFARE Ultralight or NTAG203";
    int pages = type == 2 ? 48 : 16, productPages = 0;
    auto version = s.exchange(t, "GET_VERSION", {0x60});
    if (version && version->size() == 8) {
        const Bytes& v = *version;
        emit(Dim, "", format("vendor %02X %s, type %02X, subtype %02X, v%d.%d, storage %02X, protocol %02X", v[1], manufacturer(v[1]), v[2], v[3],
                             v[4], v[5], v[6], v[7]));
        emit(Dim, "", format("user memory %s%d B", (v[6] & 1) ? "between " : "", 1 << std::min(v[6] >> 1, 30)));
        for (const Type2Product& product : type2Products) {
            if (product.type == v[2] && product.storage == v[6]) {
                name = product.name;
                pages = productPages = product.pages;
            }
        }
        // The originality signature: 32 bytes of ECC (secp128r1) over the UID, signed by NXP.
        if (!s.exchange(t, "READ_SIG (originality signature, ECC secp128r1)", {0x3C, 0x00}) && !s.reconnect(t)) return;
    } else {
        // Older chips answer GET_VERSION with a NAK and fall back to idle.
        emit(Dim, "", "no GET_VERSION: an older chip");
        if (!s.reconnect(t)) return;
    }
    emit(Ok, "CHIP", name + format(", %d pages of 4 bytes", pages));

    // READ (30 nn) answers four pages, 16 bytes, at a time.
    emit(Dim, "READ", "30 nn, four pages per command:");
    Bytes memory;
    while (static_cast<int>(memory.size()) < pages * 4 && !s.stopped()) {
        int page = static_cast<int>(memory.size() / 4);
        auto answer = s.transceive(t, {0x30, static_cast<uint8_t>(page)});
        if (!answer || answer->size() < 16) {
            emit(Warn, "!!", format("READ p%02X: %s (pages behind a password answer NAK)", page, answer ? "short answer" : s.error.c_str()));
            s.reconnect(t);
            break;
        }
        size_t take = static_cast<size_t>(std::min(4, pages - page)) * 4;
        memory.insert(memory.end(), answer->begin(), answer->begin() + static_cast<long>(take));
    }
    emitHex(Text, memory, 0, 4, 'p');
    type2Notes(memory, productPages);
    s.close(t);
}

// ---------------------------------------------------------------- MIFARE Classic

static void probeClassic(Scan& s, const Tech& t) {
    // Keys anyone can know: factory default, the MAD key, the NFC Forum key, zeros.
    static const Bytes keys[4] = {
        {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
        {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5},
        {0xD3, 0xF7, 0xD3, 0xF7, 0xD3, 0xF7},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    static const char* const types[3] = {"CLASSIC", "PLUS", "PRO"};
    JNIEnv* env = s.env;
    section("MIFARE Classic  sector dump");
    int type = s.getInt(t, "getType");
    int sectors = s.getInt(t, "getSectorCount");
    emit(Text, "TYPE", format("%s, %d B, %d sectors, %d blocks of 16 B", type >= 0 && type < 3 ? types[type] : "?", s.getInt(t, "getSize"), sectors,
                              s.getInt(t, "getBlockCount")));
    emit(Dim, "", "key A: FFFFFFFFFFFF A0A1A2A3A4A5 D3F7D3F7D3F7 000000000000, key B: FFFFFFFFFFFF");
    if (sectors <= 0 || !s.connect(t)) return;
    jmethodID auth[2] = {s.method(t, "authenticateSectorWithKeyA", "(I[B)Z"), s.method(t, "authenticateSectorWithKeyB", "(I[B)Z")};
    jmethodID firstBlock = s.method(t, "sectorToBlock", "(I)I");
    jmethodID blockCount = s.method(t, "getBlockCountInSector", "(I)I");
    jmethodID readBlock = s.method(t, "readBlock", "(I)[B");
    if (!auth[0] || !auth[1] || !firstBlock || !blockCount || !readBlock) return;

    int opened = 0;
    for (int sector = 0; sector < sectors && !s.stopped(); sector++) {
        std::string keyName = format("S%02d", sector);
        int found = -1, side = 0;
        for (int k = 0; k < 5 && found < 0 && !s.stopped(); k++) {
            side = k == 4;  // key A with each key, then key B with the factory key
            jbyteArray key = newBytes(env, keys[k % 4]);
            jboolean ok = env->CallBooleanMethod(t.object, auth[side], static_cast<jint>(sector), key);
            env->DeleteLocalRef(key);
            s.commands++;
            if (s.caught()) ok = JNI_FALSE;
            if (ok) found = k % 4;
            else if (!s.reconnect(t)) break;  // a failed authentication halts the card
        }
        if (found < 0) {
            if (!s.lost) emit(Warn, keyName, "locked: none of the default keys");
            continue;
        }
        opened++;
        int first = env->CallIntMethod(t.object, firstBlock, static_cast<jint>(sector));
        int count = env->CallIntMethod(t.object, blockCount, static_cast<jint>(sector));
        if (s.caught()) continue;
        emit(Ok, keyName, format("key %c ", side ? 'B' : 'A') + hex(keys[found], 0) + format(", blocks %d-%d", first, first + count - 1));
        Bytes data;
        for (int b = 0; b < count; b++) {
            auto block = static_cast<jbyteArray>(env->CallObjectMethod(t.object, readBlock, static_cast<jint>(first + b)));
            s.commands++;
            if (s.caught() || !block) {
                emit(Warn, "", format("block %d: ", first + b) + s.error);
                break;
            }
            Bytes bytes = bytesOf(env, block);
            env->DeleteLocalRef(block);
            s.received += static_cast<int>(bytes.size());
            data.insert(data.end(), bytes.begin(), bytes.end());
        }
        emitHex(Text, data, first * 16, 16, 'b');
        if (sector == 0 && data.size() >= 16) {
            // The manufacturer block: NUID, BCC, then what the maker wrote (often SAK and ATQA).
            uint8_t bcc = data[0] ^ data[1] ^ data[2] ^ data[3];
            emit(Dim, "", format("block 0: UID %02X%02X%02X%02X BCC %02X (%s), maker data %02X %02X %02X..", data[0], data[1], data[2], data[3],
                                 data[4], bcc == data[4] ? "ok" : "bad", data[5], data[6], data[7]));
        }
        if (data.size() >= 16 && data.size() == static_cast<size_t>(count) * 16) classicAccess(data.data() + data.size() - 16, sector);
    }
    emit(opened == sectors ? Ok : Text, "SUM", format("%d of %d sectors open with default keys", opened, sectors));
    if (opened > 0) emit(Dim, "", "key A always reads back as 00; so does key B unless the access bits allow");
    s.close(t);
}

// ---------------------------------------------------------------- ISO 15693

static void probeNfcV(Scan& s, const Tech& t) {
    section("NFC-V  ISO/IEC 15693");
    emit(Text, "DSFID", format("%02X", s.getByte(t, "getDsfId")));
    emit(Text, "FLAGS", format("%02X  response flags", s.getByte(t, "getResponseFlags")));
    if (!s.connect(t)) return;
    // Request flags 02: high data rate, not addressed (only one tag in the field).
    auto info = s.exchange(t, "GET SYSTEM INFORMATION", {0x02, 0x2B});
    int blocks = 0, blockSize = 0;
    if (info && info->size() >= 10 && ((*info)[0] & 0x01) == 0) {
        const Bytes& a = *info;
        int flags = a[1];
        size_t at = 10;
        emit(Dim, "", format("info flags %02X", flags));
        if ((flags & 0x01) && at < a.size()) emit(Dim, "", format("DSFID %02X", a[at++]));
        if ((flags & 0x02) && at < a.size()) emit(Dim, "", format("AFI %02X", a[at++]));
        if ((flags & 0x04) && at + 1 < a.size()) {
            blocks = a[at] + 1;
            blockSize = (a[at + 1] & 0x1F) + 1;
            emit(Dim, "", format("memory %d blocks of %d B = %d B", blocks, blockSize, blocks * blockSize));
            at += 2;
        }
        if ((flags & 0x08) && at < a.size()) emit(Dim, "", format("IC reference %02X", a[at]));
    } else if (info && info->size() >= 2) {
        emit(Warn, "", format("error flag set, code %02X", (*info)[1]));
    }
    if (blocks == 0) {
        if (!info && !s.reconnect(t)) return;
        blocks = 8;  // not told: try the first few
        blockSize = 4;
    }
    emit(Dim, "READ", "02 20 nn: READ SINGLE BLOCK");
    Bytes memory;
    for (int block = 0; block < std::min(blocks, 64) && !s.stopped(); block++) {
        auto answer = s.transceive(t, {0x02, 0x20, static_cast<uint8_t>(block)});
        if (!answer || answer->size() < static_cast<size_t>(1 + blockSize) || ((*answer)[0] & 0x01)) {
            emit(Warn, "!!", format("block %d: %s", block, answer ? "error or short answer" : s.error.c_str()));
            break;
        }
        memory.insert(memory.end(), answer->begin() + 1, answer->begin() + 1 + blockSize);
    }
    emitHex(Text, memory, 0, blockSize, 'b');
    s.close(t);
}

// ---------------------------------------------------------------- smart cards (ISO-DEP)

static void desfireVersion(Scan& s, const Tech& t) {
    const Bytes getVersion = {0x90, 0x60, 0x00, 0x00, 0x00};  // native command 60 wrapped in an APDU
    const Bytes more = {0x90, 0xAF, 0x00, 0x00, 0x00};
    int sw;
    auto hw = s.apdu(t, "DESFire GetVersion, part 1: hardware", getVersion, sw);
    if (!hw || hw->size() != 9 || sw != 0x91AF) return;
    auto sw2 = s.apdu(t, "part 2: software (AF = continue)", more, sw);
    if (!sw2 || sw2->size() != 9 || sw != 0x91AF) return;
    auto last = s.apdu(t, "part 3: UID, batch, production date", more, sw);
    const Bytes& h = *hw;
    const char* family = h[1] == 0x01 ? "MIFARE DESFire" : h[1] == 0x02 ? "MIFARE Plus" : h[1] == 0x04 ? "NTAG (424 DNA?)" : h[1] == 0x08 ? "MIFARE DESFire Light" : "?";
    const char* version = h[1] != 0x01 ? "" : h[3] == 0x00 ? " EV0" : h[3] == 0x01 ? " EV1" : h[3] == 0x12 ? " EV2" : h[3] == 0x33 ? " EV3" : "";
    emit(Ok, "CHIP", format("%s%s, vendor %02X %s", family, version, h[0], manufacturer(h[0])));
    emit(Dim, "", format("hw %d.%d, sw %d.%d, storage %s%d B, protocol %02X", h[3], h[4], (*sw2)[3], (*sw2)[4], (h[5] & 1) ? "> " : "", 1 << std::min(h[5] >> 1, 30), h[6]));
    if (last && last->size() == 16 && sw == 0x9100) {
        const Bytes& l = *last;
        emit(Dim, "", format("produced week %02X of 20%02X (BCD), batch ", l[12], l[13]) + hex(l.data() + 7, 5, 0));
    }
}

static void probeIsoDep(Scan& s, const Tech& t, bool nfca) {
    section("ISO-DEP  APDU trace");
    if (!s.connect(t)) return;
    if (nfca) desfireVersion(s, t);

    // The Proximity Payment System Environment lists a payment card's applications. Nothing personal: that needs GPO and READ RECORD.
    const Bytes selectPpse = {0x00, 0xA4, 0x04, 0x00, 0x0E, '2', 'P', 'A', 'Y', '.', 'S', 'Y', 'S', '.', 'D', 'D', 'F', '0', '1', 0x00};
    int sw = -1;
    auto answer = s.lost ? std::nullopt : s.apdu(t, "SELECT PPSE \"2PAY.SYS.DDF01\" (contactless payment directory)", selectPpse, sw);
    if (answer && answer->size() > 2 && sw == 0x9000) {
        emit(Dim, "TLV", "answer as a BER-TLV tree:");
        tlvTree(answer->data(), answer->size() - 2, 1);
    } else if (!s.lost) {
        // NFC Forum Type 4: the NDEF application, its Capability Container file E103.
        answer = s.apdu(t, "SELECT the NFC Forum Type 4 NDEF application", {0x00, 0xA4, 0x04, 0x00, 0x07, 0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01, 0x00}, sw);
        if (answer && sw == 0x9000) answer = s.apdu(t, "SELECT the CC file E103", {0x00, 0xA4, 0x00, 0x0C, 0x02, 0xE1, 0x03}, sw);
        if (answer && sw == 0x9000) answer = s.apdu(t, "READ BINARY 15 bytes of CC", {0x00, 0xB0, 0x00, 0x00, 0x0F}, sw);
        if (answer && answer->size() >= 17 && sw == 0x9000) {
            const Bytes& cc = *answer;
            emit(Dim, "CC", format("length %d, mapping version %d.%d, MLe %d, MLc %d", cc[0] << 8 | cc[1], cc[2] >> 4, cc[2] & 0x0F, cc[3] << 8 | cc[4],
                                   cc[5] << 8 | cc[6]));
            if (cc[7] == 0x04) {
                emit(Dim, "", format("NDEF file %02X%02X, max %d B, read %s, write %s", cc[9], cc[10], cc[11] << 8 | cc[12], cc[13] == 0x00 ? "free" : "locked",
                                     cc[14] == 0x00 ? "free" : cc[14] == 0xFF ? "never" : "proprietary"));
            }
        }
    }
    s.close(t);
}

// ---------------------------------------------------------------- one tag, start to end

static void readTag(JNIEnv* env, jobject tagObject) {
    Scan s(env);
    uint64_t start = SDL_GetTicksNS();
    Tech tag{tagObject, env->FindClass("android/nfc/Tag")};

    Bytes uid = s.getBytes(tag, "getId");
    {
        std::lock_guard<std::mutex> lock(report.mutex);
        report.uid = hex(uid, ':');
    }
    SDL_Log("Tag: UID %s", hex(uid, ':').c_str());

    // Which technologies: getTechList() names classes, "android.nfc.tech.NfcA"...
    std::string list;
    bool formatable = false;
    jmethodID getTechs = s.method(tag, "getTechList", "()[Ljava/lang/String;");
    auto techs = getTechs ? static_cast<jobjectArray>(env->CallObjectMethod(tagObject, getTechs)) : nullptr;
    if (s.caught()) techs = nullptr;
    for (jsize i = 0; techs && i < env->GetArrayLength(techs); i++) {
        auto item = static_cast<jstring>(env->GetObjectArrayElement(techs, i));
        std::string name = toString(env, item);
        env->DeleteLocalRef(item);
        if (name.rfind("android.nfc.tech.", 0) == 0) name.erase(0, 17);
        if (name == "NdefFormatable") formatable = true;
        list += (list.empty() ? "" : " ") + name;
    }

    auto nfca = s.tech(tagObject, "NfcA"), nfcb = s.tech(tagObject, "NfcB");
    auto nfcf = s.tech(tagObject, "NfcF"), nfcv = s.tech(tagObject, "NfcV");
    auto isodep = s.tech(tagObject, "IsoDep");
    auto classic = s.tech(tagObject, "MifareClassic");
    auto ultralight = s.tech(tagObject, "MifareUltralight");
    auto ndef = s.tech(tagObject, "Ndef");
    auto barcode = s.tech(tagObject, "NfcBarcode");

    readUid(uid, nfcv.has_value(), nfcf.has_value());
    emit(Text, "TECH", list);

    // What the tag told Android while it was being discovered: no I/O yet.
    int atqa = -1, sak = -1;
    if (nfca) readNfcA(s, *nfca, atqa, sak);
    if (nfcb) readNfcB(s, *nfcb);
    if (nfcf) readNfcF(s, *nfcf);
    if (isodep) readIsoDep(s, *isodep, nfca.has_value());
    if (barcode) {
        section("NFC BARCODE  Kovio");
        emit(Text, "TYPE", format("%d", s.getInt(*barcode, "getType")));
        emitBytes(Text, "DATA", "", s.getBytes(*barcode, "getBarcode"));
    }
    if (ndef) readNdef(s, *ndef);
    else if (formatable) emit(Warn, "NDEF", "blank: NdefFormatable, can be formatted for NDEF");
    else emit(Dim, "NDEF", "none");

    // Then ask the tag itself, one technology at a time.
    if (ultralight && !s.stopped()) probeUltralight(s, *ultralight);
    if (classic && !s.stopped()) probeClassic(s, *classic);
    if (nfcv && !s.stopped()) probeNfcV(s, *nfcv);
    if (isodep && !s.stopped()) probeIsoDep(s, *isodep, nfca.has_value());

    section("END");
    if (s.lost) emit(Err, "LOST", "the tag left the field: hold it still until END");
    emit(Dim, "STATS", format("%d commands, %d B sent, %d B received, %.0f ms", s.commands, s.sent, s.received,
                              static_cast<double>(SDL_GetTicksNS() - start) / 1e6));
}

static NfcBridge nfc;

// The scan thread: waits for tags from NfcReader.poll() and reads each, so the screen never waits for a card.
static std::thread startScanner() {
    if (!nfc.isOpen()) return {};
    return std::thread([] {
        JNIEnv* env = jni();  // attaches this thread to the Java VM; SDL detaches it when the thread ends
        while (!quitting) {
            LocalFrame frame(env, 256);
            jobject tag = nfc.poll(env);
            if (!tag) {
                SDL_Delay(20);
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(report.mutex);
                report.lines.clear();
                report.tagsRead++;
                report.readAt = SDL_GetTicks();
                report.busy = true;
            }
            readTag(env, tag);
            std::lock_guard<std::mutex> lock(report.mutex);
            report.busy = false;
        }
    });
}

#else  // not Android: the program still builds and explains itself

struct NfcBridge {
    bool open() { return false; }
    NfcStatus start() { return NfcStatus::NoHost; }
    NfcStatus status() { return NfcStatus::NoHost; }
    void openSettings() {}
    void close() {}
};
static NfcBridge nfc;
static std::thread startScanner() { return {}; }

#endif

// ---------------------------------------------------------------- drawing

enum Button { Smaller, Bigger, Copy, Settings, ButtonCount };
constexpr const char* buttonLabels[ButtonCount] = {"A-", "A+", "COPY", "NFC SETTINGS"};

// Text uses SDL's 8x8 debug font at a whole zoom, so it stays sharp: 8 * zoom pixels per character.
class Screen {
public:
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    float width = 0, height = 0;
    SDL_FRect safe{};  // not under a notch or the system bars, in pixels
    float unit = 1;    // 1/360 of the short side, which counts as at most 480 dp on a tablet
    int zoom = 0;
    float scroll = 0, contentHeight = 0, bodyTop = 0;
    SDL_FRect buttons[ButtonCount]{};
    bool buttonShown[ButtonCount]{};
    std::string toast;
    uint64_t toastUntil = 0;

    void layout() {
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer, &w, &h);
        width = static_cast<float>(w);
        height = static_cast<float>(h);
        // On a tablet the short side counts as at most 480 dp, so text and buttons keep a phone-like size.
        unit = std::min(static_cast<float>(std::min(w, h)), 480.0f * std::max(1.0f, SDL_GetWindowDisplayScale(window))) / 360.0f;
        if (zoom == 0) zoom = std::max(1, static_cast<int>(SDL_roundf(unit)));
        safe = {0, 0, width, height};
        SDL_Rect area;
        float density = SDL_GetWindowPixelDensity(window);
        if (density > 0 && SDL_GetWindowSafeArea(window, &area)) safe = {area.x * density, area.y * density, area.w * density, area.h * density};
    }

    float charWidth() const { return 8.0f * static_cast<float>(zoom); }
    float lineHeight() const { return 10.0f * static_cast<float>(zoom); }
    float margin() const { return 8.0f * unit; }
    float left() const { return safe.x + margin(); }
    int columns() const { return std::max(16, static_cast<int>((safe.w - 2 * margin()) / charWidth())); }

    void scrollBy(float pixels) {
        float limit = std::max(0.0f, contentHeight - (height - bodyTop));
        scroll = std::clamp(scroll + pixels, 0.0f, limit);
    }

    void setInk(Ink ink) const {
        uint32_t rgb = palette[ink];
        SDL_SetRenderDrawColor(renderer, static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb), 255);
    }

    void textAt(float x, float y, Ink ink, const std::string& text) const {
        auto z = static_cast<float>(zoom);
        setInk(ink);
        SDL_SetRenderScale(renderer, z, z);
        SDL_RenderDebugText(renderer, SDL_floorf(x / z), SDL_floorf(y / z), text.c_str());
        SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    }

    // Draws text in lines of at most `width` characters, breaking at spaces when it can. Returns the number of lines.
    int wrap(const std::string& text, float x, float y, int cols, Ink ink, bool draw) const {
        cols = std::max(cols, 4);
        size_t p = 0;
        int lines = 0;
        do {
            size_t end = p, space = std::string::npos;
            int count = 0;
            while (end < text.size() && count < cols) {
                if (text[end] == ' ') space = end;
                do end++;
                while (end < text.size() && (text[end] & 0xC0) == 0x80);  // the rest of a UTF-8 character
                count++;
            }
            if (end < text.size() && text[end] != ' ' && space != std::string::npos && space > p) end = space;
            if (draw) textAt(x, y + static_cast<float>(lines) * lineHeight(), ink, text.substr(p, end - p));
            lines++;
            p = end < text.size() && text[end] == ' ' ? end + 1 : end;
        } while (p < text.size());
        return lines;
    }

    // Draws (or only measures) one log line at y. Returns its height.
    float drawLine(const Line& line, float y, int cols, bool draw) const {
        float x = left(), lh = lineHeight(), cw = charWidth();
        if (line.kind == Line::Kind::Section) {
            y += lh / 2;
            int length = static_cast<int>(SDL_utf8strlen(line.text.c_str()));
            if (length + 4 > cols) return lh / 2 + lh * static_cast<float>(wrap(line.text, x, y, cols, Head, draw));
            if (draw) {
                textAt(x, y, Dim, "--");
                textAt(x + 3 * cw, y, Head, line.text);
                textAt(x + static_cast<float>(length + 4) * cw, y, Dim, std::string(static_cast<size_t>(std::max(cols - length - 4, 0)), '-'));
            }
            return lh * 1.5f;
        }
        if (line.kind == Line::Kind::Hex) return drawHex(line, y, cols, draw);
        int textWidth = cols - kKeyColumns;
        int lines = wrap(line.text, x + kKeyColumns * cw, y, textWidth, line.ink, false);
        if (draw && y + lh * static_cast<float>(lines) >= bodyTop && y <= height) {
            bool own = line.ink == Err || line.ink == Warn || line.ink == Tx || line.ink == Rx;
            if (!line.key.empty()) textAt(x, y, own ? line.ink : Key, line.key);
            wrap(line.text, x + kKeyColumns * cw, y, textWidth, line.ink, true);
        }
        return lh * static_cast<float>(lines);
    }

    // A hex dump: as many bytes per row as fit (or one page or block per row), an ASCII column when there is room.
    float drawHex(const Line& line, float y, int cols, bool draw) const {
        float x = left(), lh = lineHeight(), cw = charWidth();
        bool byIndex = false, ascii = true;
        int perRow = 4;
        if (line.unit > 0 && 6 + 4 * line.unit <= cols) {
            byIndex = true;
            perRow = line.unit;  // "p0A " + "XX " each + "|....|"
        } else if (line.unit > 0 && 4 + 3 * line.unit <= cols) {
            byIndex = true;
            ascii = false;
            perRow = line.unit;
        } else {
            perRow = 7 + 4 * 16 <= cols ? 16 : 7 + 4 * 8 <= cols ? 8 : 4;  // "0000 " + "XX " each + "|....|"
            ascii = 7 + 4 * perRow <= cols;
        }
        const Bytes& bytes = line.bytes;
        int length = static_cast<int>(bytes.size());
        int rows = (length + perRow - 1) / perRow;
        int shown = 0;
        bool starred = false;
        for (int r = 0; r < rows; r++) {
            int offset = r * perRow, count = std::min(perRow, length - offset);
            // Like hexdump: a row equal to the one before becomes "*", and further ones vanish.
            bool repeat = r > 0 && count == perRow && std::equal(bytes.begin() + offset, bytes.begin() + offset + perRow, bytes.begin() + offset - perRow);
            if (repeat && starred) continue;
            starred = repeat;
            float rowY = y + lh * static_cast<float>(shown++);
            if (!draw || rowY + lh < bodyTop || rowY > height) continue;
            if (repeat) {
                textAt(x, rowY, Addr, "*");
                continue;
            }
            std::string label = byIndex ? format("%c%02X", line.prefix, (line.base + offset) / line.unit) : format("%04X", line.base + offset);
            std::string data, zeros, text;
            for (int i = 0; i < perRow; i++) {
                bool present = i < count;
                uint8_t b = present ? bytes[static_cast<size_t>(offset + i)] : 0;
                // zero bytes in a dimmer colour, like most hex viewers
                data += present && b != 0 ? format("%02X ", b) : "   ";
                zeros += present && b == 0 ? "00 " : "   ";
                if (present) text += b >= 0x20 && b < 0x7F ? static_cast<char>(b) : '.';
            }
            float dataX = x + static_cast<float>(byIndex ? 4 : 5) * cw;
            textAt(x, rowY, Addr, label);
            textAt(dataX, rowY, line.ink, data);
            textAt(dataX, rowY, Dim, zeros);
            if (ascii) {
                float ax = dataX + static_cast<float>(perRow * 3) * cw;
                textAt(ax, rowY, Dim, "|");
                textAt(ax + cw, rowY, Key, text);
                textAt(ax + static_cast<float>(count + 1) * cw, rowY, Dim, "|");
            }
        }
        return lh * static_cast<float>(shown);
    }

    void button(Button id, float& x, float y, float h) {
        float cw = charWidth();
        std::string label = buttonLabels[id];
        float w = std::max(static_cast<float>(label.size() + 2) * cw, 44.0f * unit);
        SDL_FRect box = {x, y, w, h};
        buttons[id] = box;
        buttonShown[id] = true;
        SDL_SetRenderDrawColor(renderer, 20, 44, 28, 255);
        SDL_RenderFillRect(renderer, &box);
        setInk(id == Settings ? Warn : Text);
        SDL_RenderRect(renderer, &box);
        textAt(box.x + (box.w - static_cast<float>(label.size()) * cw) / 2, box.y + (box.h - 8.0f * static_cast<float>(zoom)) / 2,
               id == Settings ? Warn : Head, label);
        x += w + 8 * unit;
    }
};

// What the log shows before the first tag: a little boot sequence that depends on the NFC status.
static std::vector<Line> bootLines(NfcStatus status, bool cursor) {
    struct Step {
        std::optional<NfcStatus> status;
        Ink ink;
        const char *key, *text;
    };
    static const Step script[] = {
        {std::nullopt, Head, "", "nfc-reader 2.0"},
        {std::nullopt, Dim, "", "SDL3 + JNI + android.nfc"},
        {NfcStatus::NoHost, Text, "$", "loadClass(\"io.nativeforge.feature.runner.NfcReader\")"},
        {NfcStatus::NoHost, Err, "FAIL", "needs NativeForge on an Android phone"},
        {NfcStatus::Unsupported, Text, "$", "NfcAdapter.getDefaultAdapter()"},
        {NfcStatus::Unsupported, Err, "FAIL", "null: this phone has no NFC chip"},
        {NfcStatus::NoPermission, Text, "$", "checkSelfPermission(\"android.permission.NFC\")"},
        {NfcStatus::NoPermission, Err, "DENIED", "turn on Export > Permissions > NFC and export again"},
        {NfcStatus::Disabled, Text, "$", "NfcAdapter.isEnabled()"},
        {NfcStatus::Disabled, Warn, "OFF", "NFC is turned off: tap NFC SETTINGS, switch it on, come back"},
        {NfcStatus::Enabled, Text, "$", "NfcReader.start(activity)"},
        {NfcStatus::Enabled, Ok, "OK", "reader mode: NFC-A B F V + barcode, NDEF check on"},
        {NfcStatus::Enabled, Dim, "", "hold a card, sticker, key fob, passport or phone to the back of the phone"},
        {NfcStatus::Enabled, Dim, "", "and keep it there until END: dumps take a second"},
    };
    std::vector<Line> lines;
    for (const Step& step : script) {
        if (!step.status || *step.status == status) lines.push_back({Line::Kind::Plain, step.ink, step.key, step.text});
    }
    if (status == NfcStatus::Enabled) lines.push_back({Line::Kind::Plain, Text, ">", std::string("waiting for a tag") + (cursor ? "_" : "")});
    return lines;
}

static void draw(Screen& s, NfcStatus status) {
    SDL_Renderer* renderer = s.renderer;
    uint64_t now = SDL_GetTicks();
    float lh = s.lineHeight(), cw = s.charWidth();
    int cols = s.columns();
    SDL_SetRenderDrawColor(renderer, 6, 12, 8, 255);
    SDL_RenderClear(renderer);

    std::unique_lock<std::mutex> lock(report.mutex);

    // The log, scrolled. What scrolls above the body is painted over by the header, drawn next.
    float y = s.bodyTop + lh / 2 - s.scroll;
    if (report.tagsRead == 0) {
        for (const Line& line : bootLines(status, (now / 500) % 2 == 0)) y += s.drawLine(line, y, cols, true);
    } else {
        for (const Line& line : report.lines) {
            float h = s.drawLine(line, y, cols, false);
            if (y + h >= s.bodyTop && y <= s.height) s.drawLine(line, y, cols, true);
            y += h;
        }
        if (report.busy) {
            s.textAt(s.left() + kKeyColumns * cw, y + lh / 2, Warn, std::string("reading ") + "|/-\\"[(now / 120) % 4]);
            y += lh * 1.5f;
        }
    }
    s.contentHeight = y + s.scroll - s.bodyTop + lh;

    // The header: title, RF status, counters, buttons.
    float top = s.safe.y + s.margin() / 2, x = s.left();
    SDL_FRect bar = {0, 0, s.width, s.bodyTop};
    SDL_SetRenderDrawColor(renderer, 10, 22, 14, 255);
    SDL_RenderFillRect(renderer, &bar);
    s.textAt(x, top, Head, "NFC//READER");
    std::string badge;
    Ink badgeInk;
    if (report.busy) {
        badge = "[ RF  READING ]";
        badgeInk = Warn;
    } else if (status == NfcStatus::Enabled) {
        badge = (now / 600) % 2 ? "[ RF  ON  * ]" : "[ RF  ON    ]";
        badgeInk = report.tagsRead > 0 && now - report.readAt < 800 ? Head : Ok;
    } else {
        badge = status == NfcStatus::Disabled ? "[ RF  OFF ]" : status == NfcStatus::Unsupported ? "[ NO NFC ]" : status == NfcStatus::NoPermission ? "[ NO PERM ]" : "[ NO HOST ]";
        badgeInk = status == NfcStatus::Disabled ? Warn : Err;
    }
    s.textAt(s.safe.x + s.safe.w - s.margin() - static_cast<float>(badge.size()) * cw, top, badgeInk, badge);
    std::string counters = "tags 000  no tag yet";
    if (report.tagsRead > 0) {
        uint64_t age = (now - report.readAt) / 100;
        counters = format("tags %03d  t-%d.%ds  uid %s", report.tagsRead, static_cast<int>(age / 10), static_cast<int>(age % 10), report.uid.c_str());
    }
    lock.unlock();
    if (now < s.toastUntil) s.textAt(x, top + lh, Head, s.toast);
    else s.textAt(x, top + lh, Dim, counters);

    float buttonY = top + 2.3f * lh, buttonHeight = std::max(lh + 12 * s.unit, 30 * s.unit);
    float bx = x;
    std::fill(std::begin(s.buttonShown), std::end(s.buttonShown), false);
    s.button(Smaller, bx, buttonY, buttonHeight);
    s.button(Bigger, bx, buttonY, buttonHeight);
    s.button(Copy, bx, buttonY, buttonHeight);
    if (status == NfcStatus::Disabled) s.button(Settings, bx, buttonY, buttonHeight);
    s.bodyTop = buttonY + buttonHeight + 6 * s.unit;
    s.setInk(Dim);
    SDL_RenderLine(renderer, 0, s.bodyTop - 1, s.width, s.bodyTop - 1);

    // Scanlines: a dark line through every row of the font's dots, for the CRT look.
    if (s.zoom >= 2) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 70);
        for (auto line = static_cast<float>(s.zoom - 1); line < s.height; line += static_cast<float>(s.zoom)) SDL_RenderLine(renderer, 0, line, s.width, line);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
    SDL_RenderPresent(renderer);
}

// COPY: the whole log as text, hex dumps 16 bytes per row, to the clipboard.
static void copyLog(Screen& s) {
    std::string text;
    size_t lines;
    {
        std::lock_guard<std::mutex> lock(report.mutex);
        lines = report.lines.size();
        for (const Line& line : report.lines) {
            if (line.kind == Line::Kind::Section) {
                text += "\n-- " + line.text + " --\n";
            } else if (line.kind == Line::Kind::Plain) {
                text += format("%-7s ", line.key.c_str()) + line.text + "\n";
            } else {
                for (size_t offset = 0; offset < line.bytes.size(); offset += 16) {
                    size_t count = std::min<size_t>(16, line.bytes.size() - offset);
                    std::string ascii;
                    for (size_t b = 0; b < count; b++) {
                        uint8_t c = line.bytes[offset + b];
                        ascii += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '.';
                    }
                    text += format("        %04X  %-47s  |%s|\n", line.base + static_cast<int>(offset), hex(line.bytes.data() + offset, count).c_str(), ascii.c_str());
                }
            }
        }
    }
    if (lines == 0) s.toast = "nothing to copy yet";
    else if (SDL_SetClipboardText(text.c_str())) s.toast = format("copied %d lines to the clipboard", static_cast<int>(lines));
    else s.toast = std::string("copy failed: ") + SDL_GetError();
    s.toastUntil = SDL_GetTicks() + 2000;
}

static void tap(Screen& s, SDL_FPoint point) {
    for (int id = 0; id < ButtonCount; id++) {
        if (!s.buttonShown[id] || !SDL_PointInRectFloat(&point, &s.buttons[id])) continue;
        if (id == Smaller) s.zoom = std::max(1, s.zoom - 1);
        if (id == Bigger) s.zoom = std::min(8, s.zoom + 1);
        if (id == Copy) copyLog(s);
        if (id == Settings) nfc.openSettings();
    }
}

int main(int, char*[]) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    Screen screen;
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN, &screen.window, &screen.renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(screen.renderer, 1);
    screen.layout();

    NfcStatus status = nfc.open() ? nfc.start() : NfcStatus::NoHost;
    std::thread scanner = startScanner();
    uint64_t lastStatusCheck = SDL_GetTicks();
    int lastTags = 0;

    bool running = true, dragging = false;
    float dragY = 0, dragDistance = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
                    screen.layout();
                    screen.scrollBy(0);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) running = false;
                    else if (event.key.key == SDLK_DOWN) screen.scrollBy(4 * screen.lineHeight());
                    else if (event.key.key == SDLK_UP) screen.scrollBy(-4 * screen.lineHeight());
                    else if (event.key.key == SDLK_EQUALS || event.key.key == SDLK_KP_PLUS) screen.zoom = std::min(8, screen.zoom + 1);
                    else if (event.key.key == SDLK_MINUS || event.key.key == SDLK_KP_MINUS) screen.zoom = std::max(1, screen.zoom - 1);
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    screen.scrollBy(-event.wheel.y * 3 * screen.lineHeight());
                    break;
                case SDL_EVENT_FINGER_DOWN:
                    dragging = true;
                    dragY = event.tfinger.y * screen.height;
                    dragDistance = 0;
                    break;
                case SDL_EVENT_FINGER_MOTION:
                    if (dragging) {
                        float y = event.tfinger.y * screen.height;
                        screen.scrollBy(dragY - y);
                        dragDistance += SDL_fabsf(dragY - y);
                        dragY = y;
                    }
                    break;
                case SDL_EVENT_FINGER_UP:
                    dragging = false;
                    if (dragDistance < 12 * screen.unit) tap(screen, {event.tfinger.x * screen.width, event.tfinger.y * screen.height});
                    break;
                case SDL_EVENT_DID_ENTER_FOREGROUND:  // back from the settings: NFC may be on now
                    lastStatusCheck = 0;
                    break;
                default:
                    break;
            }
        }

        // NFC can be switched on and off at any time: check twice a second.
        uint64_t now = SDL_GetTicks();
        if (now - lastStatusCheck >= 500) {
            lastStatusCheck = now;
            NfcStatus current = nfc.status();
            // Turned on since the start: start reader mode again so tags come to this app.
            if (current == NfcStatus::Enabled && status != NfcStatus::Enabled) current = nfc.start();
            status = current;
        }
        int tags;
        {
            std::lock_guard<std::mutex> lock(report.mutex);
            tags = report.tagsRead;
        }
        if (tags != lastTags) {  // a new tag: back to the top
            lastTags = tags;
            screen.scroll = 0;
        }
        draw(screen, status);
    }

    quitting = true;
    if (scanner.joinable()) scanner.join();
    nfc.close();
    SDL_DestroyRenderer(screen.renderer);
    SDL_DestroyWindow(screen.window);
    SDL_Quit();
    return 0;
}
