/*
 * Contactless payment cards (EMV), read like a payment terminal starts a sale, but stopping
 * before any payment:
 *
 *   1. SELECT the PPSE ("2PAY.SYS.DDF01"): the card lists its payment applications.
 *      Older cards without one get each well-known application tried in turn.
 *   2. SELECT the application, then GET PROCESSING OPTIONS with made-up terminal data:
 *      the card answers with where its records are (the AFL).
 *   3. READ RECORD each of them: card number, expiry date, cardholder name, country...
 *   4. GET DATA for the PIN try counter and the transaction counter, and the transaction log
 *      when the card keeps one (date, amount, currency of the last purchases).
 *
 * All of this is public: any terminal reads it. A card never hands out its PIN, the CVV
 * printed on the back, or its keys, so this data cannot be used to pay.
 *
 * Answers are BER-TLV (tag, length, value, nested), parsed by tlv_next() below.
 */
#include "tagshell.h"

typedef struct {
    EmvSend send;
    void *user;
    int sent;
} Io;

/* ---------------------------------------------------------------- APDUs */

/* Sends a command; follows 61xx (more data: GET RESPONSE) and 6Cxx (wrong Le: send again).
 * Returns the data length without the status word, or -1 if the card is gone. */
static int apdu(Io *io, const Uint8 *command, int length, Uint8 *out, int max, Uint16 *sw)
{
    Uint8 buffer[300], again[300];
    *sw = 0;
    if (length > (int)sizeof again) return -1;
    SDL_memcpy(again, command, (size_t)length);
    int total = 0;
    for (int round = 0; round < 8; round++) {
        if (io->sent++ > 400) return -1; /* a broken card could loop forever */
        int n = io->send(io->user, again, length, buffer, (int)sizeof buffer);
        if (n < 2) return -1;
        Uint8 sw1 = buffer[n - 2], sw2 = buffer[n - 1];
        int data = n - 2;
        if (sw1 == 0x6C) { /* "use Le = sw2" */
            again[length - 1] = sw2;
            continue;
        }
        int take = SDL_min(data, max - total);
        if (take > 0) SDL_memcpy(out + total, buffer, (size_t)take);
        total += SDL_max(take, 0);
        if (sw1 == 0x61) { /* more data waits: GET RESPONSE */
            const Uint8 get_response[5] = {0x00, 0xC0, 0x00, 0x00, sw2};
            SDL_memcpy(again, get_response, 5);
            length = 5;
            continue;
        }
        *sw = (Uint16)(sw1 << 8 | sw2);
        return total;
    }
    return -1;
}

static int select_aid(Io *io, const Uint8 *aid, int aid_length, Uint8 *out, int max, Uint16 *sw)
{
    Uint8 command[32] = {0x00, 0xA4, 0x04, 0x00, (Uint8)aid_length};
    SDL_memcpy(command + 5, aid, (size_t)aid_length);
    command[5 + aid_length] = 0x00;
    return apdu(io, command, 6 + aid_length, out, max, sw);
}

/* ---------------------------------------------------------------- BER-TLV */

/* The next object in data[*pos..length): its tag, where its value starts and how long it is.
 * Skips the 00 and FF padding some cards put between objects. */
static bool tlv_next(const Uint8 *data, int length, int *pos, Uint32 *tag, int *value_at, int *value_length)
{
    int i = *pos;
    while (i < length && (data[i] == 0x00 || data[i] == 0xFF)) i++;
    if (i >= length) return false;
    Uint32 t = data[i++];
    if ((t & 0x1F) == 0x1F) { /* the tag goes on in the next bytes */
        for (int k = 0; k < 3; k++) {
            if (i >= length) return false;
            t = t << 8 | data[i];
            if (!(data[i++] & 0x80)) break;
        }
    }
    if (i >= length) return false;
    int n = data[i++];
    if (n == 0x81) {
        if (i >= length) return false;
        n = data[i++];
    } else if (n == 0x82) {
        if (i + 1 >= length) return false;
        n = data[i] << 8 | data[i + 1];
        i += 2;
    } else if (n > 0x80) {
        return false;
    }
    if (n > length - i) return false;
    *tag = t;
    *value_at = i;
    *value_length = n;
    *pos = i + n;
    return true;
}

static bool constructed(Uint32 tag)
{
    while (tag > 0xFF) tag >>= 8;
    return (tag & 0x20) != 0;
}

/* The first object with this tag, searching inside templates too. */
static const Uint8 *tlv_find_tag(const Uint8 *data, int length, Uint32 tag, int *found_length, int depth)
{
    int pos = 0, at, n;
    Uint32 t;
    while (depth < 8 && tlv_next(data, length, &pos, &t, &at, &n)) {
        if (t == tag) {
            *found_length = n;
            return data + at;
        }
        if (constructed(t)) {
            const Uint8 *inner = tlv_find_tag(data + at, n, tag, found_length, depth + 1);
            if (inner) return inner;
        }
    }
    return NULL;
}

static const Uint8 *find(const Uint8 *data, int length, Uint32 tag, int *found_length)
{
    return tlv_find_tag(data, length, tag, found_length, 0);
}

/* ---------------------------------------------------------------- values */

static void bcd_digits(const Uint8 *bytes, int length, char *out, size_t size)
{
    size_t o = 0;
    for (int i = 0; i < length * 2 && o + 1 < size; i++) {
        int digit = i % 2 ? bytes[i / 2] & 0x0F : bytes[i / 2] >> 4;
        if (digit > 9) break; /* F pads an odd number of digits */
        out[o++] = (char)('0' + digit);
    }
    out[o] = '\0';
}

static int bcd_number(const Uint8 *bytes, int length)
{
    char digits[16];
    bcd_digits(bytes, SDL_min(length, 4), digits, sizeof digits);
    return digits[0] ? SDL_atoi(digits) : -1;
}

static void ascii(const Uint8 *bytes, int length, char *out, size_t size)
{
    size_t o = 0;
    for (int i = 0; i < length && o + 1 < size; i++) out[o++] = bytes[i] >= 0x20 && bytes[i] < 0x7F ? (char)bytes[i] : ' ';
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
}

static void hex(const Uint8 *bytes, int length, char *out, size_t size)
{
    static const char digits[] = "0123456789ABCDEF";
    size_t o = 0;
    for (int i = 0; i < length && o + 2 < size; i++) {
        out[o++] = digits[bytes[i] >> 4];
        out[o++] = digits[bytes[i] & 0x0F];
    }
    out[o] = '\0';
}

static const char *brand_of(const Uint8 *aid, int length)
{
    static const struct { Uint8 rid[5]; const char *name; } brands[] = {
        {{0xA0, 0x00, 0x00, 0x00, 0x03}, "Visa"},
        {{0xA0, 0x00, 0x00, 0x00, 0x04}, "Mastercard"},
        {{0xA0, 0x00, 0x00, 0x00, 0x25}, "American Express"},
        {{0xA0, 0x00, 0x00, 0x00, 0x65}, "JCB"},
        {{0xA0, 0x00, 0x00, 0x01, 0x52}, "Discover / Diners"},
        {{0xA0, 0x00, 0x00, 0x03, 0x33}, "UnionPay"},
    };
    if (length < 5) return NULL;
    for (size_t i = 0; i < SDL_arraysize(brands); i++) {
        if (SDL_memcmp(aid, brands[i].rid, 5) == 0) return brands[i].name;
    }
    return NULL;
}

const char *emv_country(int code)
{
    static const struct { int code; const char *name; } countries[] = {
        {76, "Brazil"}, {840, "United States"}, {620, "Portugal"}, {32, "Argentina"}, {152, "Chile"},
        {170, "Colombia"}, {484, "Mexico"}, {604, "Peru"}, {858, "Uruguay"}, {600, "Paraguay"},
        {724, "Spain"}, {826, "United Kingdom"}, {250, "France"}, {276, "Germany"}, {380, "Italy"},
        {528, "Netherlands"}, {124, "Canada"}, {392, "Japan"}, {156, "China"}, {36, "Australia"},
    };
    for (size_t i = 0; i < SDL_arraysize(countries); i++) {
        if (countries[i].code == code) return countries[i].name;
    }
    return NULL;
}

static const char *currency_code(int code)
{
    static const struct { int code; const char *name; } currencies[] = {
        {986, "BRL"}, {840, "USD"}, {978, "EUR"}, {826, "GBP"}, {32, "ARS"}, {152, "CLP"},
        {484, "MXN"}, {858, "UYU"}, {600, "PYG"}, {124, "CAD"}, {392, "JPY"}, {156, "CNY"},
    };
    for (size_t i = 0; i < SDL_arraysize(currencies); i++) {
        if (currencies[i].code == code) return currencies[i].name;
    }
    return NULL;
}

/* "4111111111111111" as "4111 1111 1111 1111", or "4111 **** **** 1111" masked. */
void emv_group_pan(const char *pan, bool masked, char *out, size_t size)
{
    size_t o = 0;
    int length = (int)SDL_strlen(pan);
    for (int i = 0; i < length && o + 2 < size; i++) {
        if (i > 0 && i % 4 == 0) out[o++] = ' ';
        bool hide = masked && i >= 4 && i < length - 4;
        out[o++] = hide ? '*' : pan[i];
    }
    out[o] = '\0';
}

/* Takes what the card tells in any answer: number, dates, name, country, log entry. */
static void harvest(EmvCard *card, const Uint8 *data, int length, int *log_sfi)
{
    int n;
    const Uint8 *v;
    if ((v = find(data, length, 0x5A, &n)) != NULL) bcd_digits(v, n, card->pan, sizeof card->pan);
    if ((v = find(data, length, 0x57, &n)) != NULL && card->pan[0] == '\0') {
        /* Track 2 equivalent: PAN, separator D, YYMM, service code... */
        char digits[48];
        size_t o = 0;
        for (int i = 0; i < n * 2 && o + 1 < sizeof digits; i++) {
            int d = i % 2 ? v[i / 2] & 0x0F : v[i / 2] >> 4;
            digits[o++] = d == 0x0D ? 'D' : d <= 9 ? (char)('0' + d) : '\0';
            if (digits[o - 1] == '\0') break;
        }
        digits[o] = '\0';
        char *separator = SDL_strchr(digits, 'D');
        if (separator) {
            *separator = '\0';
            SDL_strlcpy(card->pan, digits, sizeof card->pan);
            if (card->expiry[0] == '\0' && SDL_strlen(separator + 1) >= 4) SDL_strlcpy(card->expiry, separator + 1, 5);
        }
    }
    if ((v = find(data, length, 0x5F24, &n)) != NULL && n >= 2) {
        char digits[8];
        bcd_digits(v, 2, digits, sizeof digits);
        SDL_strlcpy(card->expiry, digits, sizeof card->expiry);
    }
    if ((v = find(data, length, 0x5F25, &n)) != NULL && n >= 2) {
        char digits[8];
        bcd_digits(v, 2, digits, sizeof digits);
        SDL_strlcpy(card->effective, digits, sizeof card->effective);
    }
    if ((v = find(data, length, 0x5F20, &n)) != NULL) {
        ascii(v, n, card->name, sizeof card->name);
        if (SDL_strcmp(card->name, "/") == 0) card->name[0] = '\0';
    }
    if ((v = find(data, length, 0x5F28, &n)) != NULL && n == 2) card->country = bcd_number(v, 2);
    if ((v = find(data, length, 0x9F4D, &n)) != NULL && n == 2) {
        *log_sfi = v[0];
        card->log_offered = v[1];
    }
}

/* GET PROCESSING OPTIONS needs the terminal data the card's PDOL asks for: made-up but
 * plausible values (Brazil, BRL, today, amount zero), zeros for anything else. */
static int build_pdol(const Uint8 *pdol, int pdol_length, Uint8 *out, int max)
{
    SDL_Time now_ns = 0;
    SDL_DateTime now;
    SDL_zero(now);
    if (SDL_GetCurrentTime(&now_ns)) SDL_TimeToDateTime(now_ns, &now, true);
    int o = 0, i = 0;
    while (i < pdol_length) {
        Uint32 tag = pdol[i++];
        if ((tag & 0x1F) == 0x1F) {
            while (i < pdol_length) {
                Uint8 b = pdol[i++];
                tag = tag << 8 | b;
                if (!(b & 0x80)) break;
            }
        }
        if (i >= pdol_length) break;
        int length = pdol[i++];
        if (o + length > max) break;
        Uint8 *v = out + o;
        SDL_memset(v, 0, (size_t)length);
        Uint8 value[8] = {0};
        int known = 0;
        switch (tag) {
            case 0x9F66: /* terminal transaction qualifiers: contactless EMV, online PIN, signature */
                value[0] = 0x36; value[1] = 0x00; value[2] = 0x40; value[3] = 0x00; known = 4; break;
            case 0x9F1A: value[0] = 0x00; value[1] = 0x76; known = 2; break; /* country: Brazil */
            case 0x5F2A: value[0] = 0x09; value[1] = 0x86; known = 2; break; /* currency: BRL */
            case 0x9A: /* date, YYMMDD in BCD */
                value[0] = (Uint8)(((now.year % 100) / 10) << 4 | (now.year % 10));
                value[1] = (Uint8)((now.month / 10) << 4 | (now.month % 10));
                value[2] = (Uint8)((now.day / 10) << 4 | (now.day % 10));
                known = 3; break;
            case 0x9F21:
                value[0] = (Uint8)((now.hour / 10) << 4 | (now.hour % 10));
                value[1] = (Uint8)((now.minute / 10) << 4 | (now.minute % 10));
                value[2] = (Uint8)((now.second / 10) << 4 | (now.second % 10));
                known = 3; break;
            case 0x9F37: /* unpredictable number */
                for (int k = 0; k < 4; k++) value[k] = (Uint8)SDL_rand(256);
                known = 4; break;
            case 0x9F35: value[0] = 0x22; known = 1; break;                 /* attended, online */
            case 0x9F33: value[0] = 0xE0; value[1] = 0xF0; value[2] = 0xC8; known = 3; break;
            case 0x9F40: value[0] = 0x60; value[1] = 0x00; value[2] = 0xF0; value[3] = 0xA0; value[4] = 0x01; known = 5; break;
            default: break;
        }
        SDL_memcpy(v, value, (size_t)SDL_min(known, length));
        o += length;
    }
    return o;
}

/* The transaction log: GET DATA 9F4F says which fields each record holds. */
static void read_log(Io *io, EmvCard *card, int sfi)
{
    Uint8 answer[300];
    Uint16 sw;
    static const Uint8 get_format[5] = {0x80, 0xCA, 0x9F, 0x4F, 0x00};
    int n = apdu(io, get_format, 5, answer, sizeof answer, &sw);
    if (n < 0) return;
    int format_length;
    const Uint8 *found = sw == 0x9000 ? find(answer, n, 0x9F4F, &format_length) : NULL;
    if (found == NULL) {
        SDL_strlcpy(card->note, "the card hides its log format", sizeof card->note);
        return;
    }
    Uint8 format[64]; /* a copy: answer is reused for the records */
    format_length = SDL_min(format_length, (int)sizeof format);
    SDL_memcpy(format, found, (size_t)format_length);
    for (int record = 1; record <= card->log_offered && card->log_count < EMV_LOG; record++) {
        Uint8 command[5] = {0x00, 0xB2, (Uint8)record, (Uint8)(sfi << 3 | 4), 0x00};
        n = apdu(io, command, 5, answer, sizeof answer, &sw);
        if (n < 0) return;
        if (sw != 0x9000) break; /* fewer records than slots */
        /* Walk the format (tag, length pairs) over the record's bytes. */
        char date[16] = "", time[8] = "", amount[24] = "", where[40] = "", currency[8] = "";
        int kind = -1, at = 0, i = 0;
        while (i < format_length && at < n) {
            Uint32 tag = format[i++];
            if ((tag & 0x1F) == 0x1F) {
                while (i < format_length) {
                    Uint8 b = format[i++];
                    tag = tag << 8 | b;
                    if (!(b & 0x80)) break;
                }
            }
            if (i >= format_length) break;
            int length = format[i++];
            if (at + length > n) break;
            const Uint8 *v = answer + at;
            char digits[24];
            switch (tag) {
                case 0x9A:
                    bcd_digits(v, length, digits, sizeof digits);
                    if (SDL_strlen(digits) == 6) SDL_snprintf(date, sizeof date, "20%.2s-%.2s-%.2s", digits, digits + 2, digits + 4);
                    break;
                case 0x9F21:
                    bcd_digits(v, length, digits, sizeof digits);
                    if (SDL_strlen(digits) >= 4) SDL_snprintf(time, sizeof time, "%.2s:%.2s", digits, digits + 2);
                    break;
                case 0x9F02: {
                    bcd_digits(v, length, digits, sizeof digits);
                    long long cents = SDL_strtoll(digits, NULL, 10);
                    SDL_snprintf(amount, sizeof amount, "%lld.%02lld", cents / 100, cents % 100);
                    break;
                }
                case 0x5F2A: {
                    int code = bcd_number(v, length);
                    const char *name = currency_code(code);
                    if (name) SDL_strlcpy(currency, name, sizeof currency);
                    else SDL_snprintf(currency, sizeof currency, "%03d", code);
                    break;
                }
                case 0x9F4E: ascii(v, length, where, sizeof where); break;
                case 0x9C: kind = v[0]; break;
                default: break;
            }
            at += length;
        }
        const char *what = kind == 0x01 ? "cash" : kind == 0x20 ? "refund" : kind == 0x09 ? "cashback" : "";
        SDL_snprintf(card->log[card->log_count++], sizeof card->log[0], "%s %s  %s %s %s %s", date[0] ? date : "(no date)", time,
                     currency, amount[0] ? amount : "?", what, where);
    }
}

static void read_counters(Io *io, EmvCard *card)
{
    Uint8 answer[64];
    Uint16 sw;
    static const Uint8 pin_tries[5] = {0x80, 0xCA, 0x9F, 0x17, 0x00};
    static const Uint8 counter[5] = {0x80, 0xCA, 0x9F, 0x36, 0x00};
    int n = apdu(io, pin_tries, 5, answer, sizeof answer, &sw), length;
    const Uint8 *v = n > 0 && sw == 0x9000 ? find(answer, n, 0x9F17, &length) : NULL;
    if (v && length == 1) card->pin_tries = v[0];
    n = apdu(io, counter, 5, answer, sizeof answer, &sw);
    v = n > 0 && sw == 0x9000 ? find(answer, n, 0x9F36, &length) : NULL;
    if (v && length == 2) card->atc = v[0] << 8 | v[1];
}

/* Records the AFL points at: 4 bytes each, SFI << 3, first record, last record, offline count. */
static int read_records(Io *io, EmvCard *card, const Uint8 *afl, int afl_length, int *log_sfi)
{
    Uint8 answer[300];
    Uint16 sw;
    int read = 0;
    for (int i = 0; i + 3 < afl_length; i += 4) {
        int sfi = afl[i] >> 3;
        for (int record = afl[i + 1]; record <= afl[i + 2] && record > 0; record++) {
            Uint8 command[5] = {0x00, 0xB2, (Uint8)record, (Uint8)(sfi << 3 | 4), 0x00};
            int n = apdu(io, command, 5, answer, sizeof answer, &sw);
            if (n < 0) return -1;
            if (sw == 0x9000) {
                harvest(card, answer, n, log_sfi);
                read++;
            }
        }
    }
    return read;
}

/* Cards that refuse GET PROCESSING OPTIONS: try the usual record files one by one. */
static int scan_records(Io *io, EmvCard *card, int *log_sfi)
{
    Uint8 answer[300];
    Uint16 sw;
    int read = 0;
    for (int sfi = 1; sfi <= 10; sfi++) {
        for (int record = 1; record <= 16; record++) {
            Uint8 command[5] = {0x00, 0xB2, (Uint8)record, (Uint8)(sfi << 3 | 4), 0x00};
            int n = apdu(io, command, 5, answer, sizeof answer, &sw);
            if (n < 0) return -1;
            if (sw != 0x9000) break; /* 6A83: no such record, next file */
            harvest(card, answer, n, log_sfi);
            read++;
        }
    }
    return read;
}

static void add_app(EmvCard *card, const Uint8 *aid, int aid_length, const char *label)
{
    if (card->app_count >= EMV_APPS || aid_length < 5 || aid_length > 16) return;
    EmvApp *app = &card->apps[card->app_count++];
    SDL_memcpy(app->aid_bytes, aid, (size_t)aid_length);
    app->aid_length = aid_length;
    hex(aid, aid_length, app->aid, sizeof app->aid);
    SDL_strlcpy(app->label, label && label[0] ? label : brand_of(aid, aid_length) ? brand_of(aid, aid_length) : "payment app", sizeof app->label);
}

bool emv_read(EmvSend send, void *user, EmvCard *card)
{
    SDL_zerop(card);
    card->country = card->pin_tries = card->atc = card->log_offered = -1;
    Io io = {send, user, 0};
    Uint8 answer[300];
    Uint16 sw;

    /* 1. The PPSE lists the applications (tag 61: 4F AID, 50 label). */
    static const Uint8 ppse[] = {'2', 'P', 'A', 'Y', '.', 'S', 'Y', 'S', '.', 'D', 'D', 'F', '0', '1'};
    int n = select_aid(&io, ppse, (int)sizeof ppse, answer, sizeof answer, &sw);
    if (n < 0) return false;
    int fci_length;
    if (sw == 0x9000 && find(answer, n, 0x6F, &fci_length)) {
        int directory_length;
        const Uint8 *directory = find(answer, n, 0xBF0C, &directory_length);
        int pos = 0, at, length;
        Uint32 tag;
        while (directory && tlv_next(directory, directory_length, &pos, &tag, &at, &length)) {
            if (tag != 0x61) continue;
            int aid_length, label_length;
            const Uint8 *aid = find(directory + at, length, 0x4F, &aid_length);
            const Uint8 *label = find(directory + at, length, 0x50, &label_length);
            char text[40] = "";
            if (label) ascii(label, label_length, text, sizeof text);
            if (aid) add_app(card, aid, aid_length, text);
        }
    }
    /* 2. No PPSE: try the applications every terminal knows. */
    if (card->app_count == 0) {
        static const Uint8 known[][7] = {
            {0xA0, 0x00, 0x00, 0x00, 0x03, 0x10, 0x10}, /* Visa credit/debit */
            {0xA0, 0x00, 0x00, 0x00, 0x03, 0x20, 0x10}, /* Visa Electron */
            {0xA0, 0x00, 0x00, 0x00, 0x04, 0x10, 0x10}, /* Mastercard */
            {0xA0, 0x00, 0x00, 0x00, 0x04, 0x30, 0x60}, /* Maestro */
            {0xA0, 0x00, 0x00, 0x00, 0x25, 0x01, 0x00}, /* American Express (6 bytes) */
            {0xA0, 0x00, 0x00, 0x00, 0x65, 0x10, 0x10}, /* JCB */
            {0xA0, 0x00, 0x00, 0x01, 0x52, 0x30, 0x10}, /* Discover */
        };
        for (size_t i = 0; i < SDL_arraysize(known) && card->app_count == 0; i++) {
            int aid_length = known[i][4] == 0x25 ? 6 : 7;
            n = select_aid(&io, known[i], aid_length, answer, sizeof answer, &sw);
            if (n < 0) return false;
            /* A real application answers with its FCI (6F); some tags say 9000 to anything. */
            int fci;
            if (sw == 0x9000 && find(answer, n, 0x6F, &fci)) add_app(card, known[i], aid_length, NULL);
        }
    }
    if (card->app_count == 0) {
        SDL_strlcpy(card->note, "no payment application answered", sizeof card->note);
        return true;
    }
    card->answered = true;

    /* 3. Select the first application; its FCI may hold the PDOL and the log entry. */
    const EmvApp *app = &card->apps[0];
    card->chosen = 0;
    const char *brand = brand_of(app->aid_bytes, app->aid_length);
    SDL_strlcpy(card->brand, brand ? brand : app->label, sizeof card->brand);
    n = select_aid(&io, app->aid_bytes, app->aid_length, answer, sizeof answer, &sw);
    if (n < 0) return false;
    int log_sfi = 0;
    Uint8 pdol_data[200];
    int pdol_data_length = 0;
    if (sw == 0x9000) {
        int length;
        const Uint8 *label = find(answer, n, 0x50, &length);
        if (label && SDL_strcmp(card->apps[0].label, "payment app") == 0) ascii(label, length, card->apps[0].label, sizeof card->apps[0].label);
        harvest(card, answer, n, &log_sfi);
        const Uint8 *pdol = find(answer, n, 0x9F38, &length);
        if (pdol) pdol_data_length = build_pdol(pdol, length, pdol_data, sizeof pdol_data);
    }

    /* 4. GET PROCESSING OPTIONS: 80 = AIP + AFL; 77 = template with 94 AFL (and often track 2). */
    Uint8 gpo[220] = {0x80, 0xA8, 0x00, 0x00, (Uint8)(pdol_data_length + 2), 0x83, (Uint8)pdol_data_length};
    SDL_memcpy(gpo + 7, pdol_data, (size_t)pdol_data_length);
    gpo[7 + pdol_data_length] = 0x00;
    n = apdu(&io, gpo, 8 + pdol_data_length, answer, sizeof answer, &sw);
    if (n < 0) return false;
    int read = 0;
    if (sw == 0x9000 && n > 2) {
        harvest(card, answer, n, &log_sfi);
        const Uint8 *afl = NULL;
        int afl_length = 0;
        if (answer[0] == 0x80 && n > 4) {
            int pos = 0, at, length;
            Uint32 tag;
            if (tlv_next(answer, n, &pos, &tag, &at, &length) && length > 2) {
                afl = answer + at + 2;
                afl_length = length - 2;
            }
        } else {
            afl = find(answer, n, 0x94, &afl_length);
        }
        Uint8 copy[64];
        if (afl) {
            afl_length = SDL_min(afl_length, (int)sizeof copy);
            SDL_memcpy(copy, afl, (size_t)afl_length); /* answer is reused below */
            read = read_records(&io, card, copy, afl_length, &log_sfi);
            if (read < 0) return false;
        }
    }
    if (card->pan[0] == '\0' && read == 0) {
        if (scan_records(&io, card, &log_sfi) < 0) return false;
    }

    /* 5. Counters, then the last purchases when the card keeps a log. */
    read_counters(&io, card);
    if (log_sfi > 0 && card->log_offered > 0) read_log(&io, card, log_sfi);
    if (card->pan[0] == '\0' && card->note[0] == '\0') SDL_strlcpy(card->note, "the card did not give its number", sizeof card->note);
    return true;
}
