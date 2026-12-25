#include "settings.h"
#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include "ip_logic.h"
#include "pin_lock.h"
#include "save_format.h"

static const uint8_t MAGIC = 0xC8, VERSION = 2;

size_t settings_encode(const Settings &s, uint8_t *b, size_t cap) {
    if (cap < SETTINGS_BYTES) return 0;
    memset(b, 0, SETTINGS_BYTES);
    uint8_t *p = b;
    *p++ = MAGIC;
    *p++ = VERSION;
    *p++ = (s.wifiOn ? 1 : 0) | (s.ipManual ? 2 : 0) | (s.webOn ? 4 : 0) | (s.updNotify ? 8 : 0) | (s.playOn ? 16 : 0);
    memcpy(p, s.ssid, strnlen(s.ssid, SSID_LEN - 1)); p += SSID_LEN;
    memcpy(p, s.pass, strnlen(s.pass, WPASS_LEN - 1)); p += WPASS_LEN;
    memcpy(p, s.host, strnlen(s.host, HOST_LEN - 1)); p += HOST_LEN;
    for (uint32_t v : {s.ip, s.mask, s.gw, s.dns}) for (int i = 0; i < 4; i++) *p++ = (uint8_t)(v >> (8 * i));
    memcpy(p, s.pin, strnlen(s.pin, 4)); p += 5;
    memcpy(p, s.webCode, strnlen(s.webCode, 4)); p += 5;
    uint16_t c = save_crc16(b, p - b);
    *p++ = c & 0xFF;
    *p++ = c >> 8;
    return p - b;
}

bool settings_decode(const uint8_t *b, size_t len, Settings &out) {
    if (len < 2 || b[0] != MAGIC || b[1] < 1 || b[1] > VERSION || len != (b[1] == 1 ? SETTINGS_BYTES_V1 : SETTINGS_BYTES)) return false;
    if ((b[len - 2] | (b[len - 1] << 8)) != save_crc16(b, len - 2)) return false;
    Settings s;
    const uint8_t *p = b + 2;
    s.wifiOn = *p & 1;
    s.ipManual = *p & 2;
    s.webOn = *p & 4;
    s.updNotify = *p & 8;
    s.playOn = *p & 16;
    p++;
    memcpy(s.ssid, p, SSID_LEN - 1); p += SSID_LEN;
    memcpy(s.pass, p, WPASS_LEN - 1); p += WPASS_LEN;
    char h[HOST_LEN] = "";
    memcpy(h, p, HOST_LEN - 1); p += HOST_LEN;
    host_sanitize(s.host, h);
    for (uint32_t *v : {&s.ip, &s.mask, &s.gw, &s.dns}) { *v = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; p += 4; }
    memcpy(s.pin, p, 4); p += 5;
    if (!pin_format_ok(s.pin)) s.pin[0] = 0;
    if (b[1] >= 2) memcpy(s.webCode, p, 4);
    if (!pin_format_ok(s.webCode)) s.webCode[0] = 0;
    out = s;
    return true;
}

static const uint8_t EXTRA_MAGIC = 0xC9;

size_t extra_encode(const Settings &s, uint8_t *b, size_t cap) {
    if (cap < EXTRA_BYTES) return 0;
    uint8_t *p = b;
    *p++ = EXTRA_MAGIC;
    *p++ = 1;
    *p++ = s.bright;
    *p++ = s.flip;
    for (const LevelTune &t : s.tuning.t) { *p++ = t.depth; *p++ = t.randomPct; *p++ = t.time100 & 0xFF; *p++ = t.time100 >> 8; }
    uint16_t c = save_crc16(b, p - b);
    *p++ = c & 0xFF;
    *p++ = c >> 8;
    return p - b;
}

static int within(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool extra_decode(const uint8_t *b, size_t len, Settings &out) {
    if (len < 6 || b[0] != EXTRA_MAGIC || (b[len - 2] | (b[len - 1] << 8)) != save_crc16(b, len - 2)) return false;
    const uint8_t *p = b + 2, *end = b + len - 2;
    out.bright = within(p[0], BRIGHT_MIN, 100);
    out.flip = p[1] & 1;
    p += 2;
    out.tuning = Tuning();
    for (LevelTune &t : out.tuning.t) {
        if (end - p < 4) break;
        t.depth = within(p[0], 1, TUNE_MAX_DEPTH);
        t.randomPct = within(p[1], 0, TUNE_MAX_RANDOM);
        t.time100 = within(p[2] | p[3] << 8, 1, TUNE_MAX_TIME);
        p += 4;
    }
    return true;
}

void host_sanitize(char out[HOST_LEN], const char *in) {
    // Segundo byte UTF-8 (tras 0xC3) de las letras españolas y su equivalente
    static const struct { uint8_t b; char c; } MAP[] = {{0xA1, 'a'}, {0xA9, 'e'}, {0xAD, 'i'}, {0xB3, 'o'}, {0xBA, 'u'}, {0xBC, 'u'}, {0xB1, 'n'},
                                                        {0x81, 'a'}, {0x89, 'e'}, {0x8D, 'i'}, {0x93, 'o'}, {0x9A, 'u'}, {0x9C, 'u'}, {0x91, 'n'}};
    size_t n = 0;
    for (; in && *in && n < HOST_LEN - 1; in++) {
        char c = *in;
        if (c >= 'A' && c <= 'Z') c += 32;
        if ((uint8_t)c == 0xC3 && in[1]) {
            c = 0;
            in++;
            for (auto &m : MAP) if (m.b == (uint8_t)*in) c = m.c;
        }
        if (c == ' ' || c == '_') c = '-';
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && n > 0 && out[n - 1] != '-')) out[n++] = c;
    }
    while (n > 0 && out[n - 1] == '-') n--;
    out[n] = 0;
    if (!n) strcpy(out, DEFAULT_HOST);
}

int wifi_pass_check(const char *p) {
    size_t n = strlen(p);
    if (n < 8) return 1;
    if (n > 63) return 2;
    for (; *p; p++) if (*p < 32 || *p > 126) return 3;
    return 0;
}

void ip_text(uint32_t ip, char out[16]) {
    snprintf(out, 16, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip & 255));
}
