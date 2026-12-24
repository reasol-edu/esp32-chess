#include "fw_logic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ArduinoJson.h>

FwVersion fw_version(const char *s) {
    FwVersion v;
    if (!s) return v;
    if (*s == 'v') s++;
    int *part[] = {&v.major, &v.minor, &v.patch};
    for (int i = 0; i < 3; i++) {
        if (*s < '0' || *s > '9') return v;
        char *end;
        long n = strtol(s, &end, 10);
        if (n > 9999) return v;
        *part[i] = (int)n;
        s = end;
        if (*s != '.') break;
        if (i < 2) s++;
    }
    v.prerelease = *s == '-';
    v.valid = !*s || *s == '-' || *s == '+';
    return v;
}

int fw_compare(const FwVersion &a, const FwVersion &b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return (int)b.prerelease - (int)a.prerelease;
}

bool fw_is_newer(const char *current, const char *candidate) {
    FwVersion a = fw_version(current), b = fw_version(candidate);
    return a.valid && b.valid && fw_compare(a, b) < 0;
}

bool fw_asset_is(const char *asset, const char *tag, const char *suffix) {
    char want[96];
    snprintf(want, sizeof want, "esp32-chess-%s%s-app.bin", tag, suffix);
    return !strcmp(asset, want);
}

int fw_model_asset(const char *asset, const char *tag) {
    char pre[64];
    int n = snprintf(pre, sizeof pre, "esp32-chess-%s-datos-", tag);
    if (strncmp(asset, pre, n)) return 0;
    char *end;
    long v = strtol(asset + n, &end, 10);
    return v > 0 && v < 10000 && !strcmp(end, ".txt") ? (int)v : 0;
}

static bool parse_digest(const char *s, uint8_t out[32]) {
    if (strncmp(s, "sha256:", 7) || strlen(s) != 71) return false;
    for (int i = 0; i < 64; i++) {
        char c = s[7 + i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        out[i / 2] = i % 2 ? out[i / 2] | d : d << 4;
    }
    return true;
}

static bool fill(JsonObjectConst o, const char *suffix, uint32_t maxSize, FwRelease &r) {
    const char *tag = o["tag_name"] | "";
    if (!*tag || strlen(tag) >= sizeof r.tag || (o["draft"] | false)) return false;
    strcpy(r.tag, tag);
    r.prerelease = (o["prerelease"] | false) || fw_version(tag).prerelease;
    bool ok = false;
    for (JsonObjectConst a : o["assets"].as<JsonArrayConst>()) {
        const char *name = a["name"] | "";
        if (int m = fw_model_asset(name, tag)) r.model = m;
        if (!fw_asset_is(name, tag, suffix)) continue;
        const char *url = a["browser_download_url"] | "";
        r.size = a["size"] | 0u;
        if (strncmp(url, "https://", 8) || strlen(url) >= sizeof r.url || !r.size || r.size > maxSize) return false;
        strcpy(r.url, url);
        ok = parse_digest(a["digest"] | "", r.sha256);
    }
    return ok;
}

bool fw_parse_releases(const char *json, const char *suffix, const char *minVersion, uint32_t maxSize, FwReleaseList &out) {
    out = FwReleaseList();
    JsonDocument filter, doc;
    JsonObject f = filter.add<JsonObject>();   // lo demás (las notas pueden ser largas) no ocupa memoria
    for (const char *k : {"tag_name", "draft", "prerelease"}) f[k] = true;
    for (const char *k : {"name", "size", "digest", "browser_download_url"}) f["assets"][0][k] = true;
    if (deserializeJson(doc, json, DeserializationOption::Filter(filter)) || !doc.is<JsonArray>()) return false;
    out.readable = true;
    FwVersion least = fw_version(minVersion);
    for (JsonObjectConst o : doc.as<JsonArrayConst>()) {
        FwRelease r;
        if (!fill(o, suffix, maxSize, r)) continue;
        FwVersion v = fw_version(r.tag);
        if (!v.valid || fw_compare(v, least) < 0 || fw_find(out, r.tag) >= 0) continue;
        int pos = out.n;
        while (pos > 0 && fw_compare(fw_version(out.rel[pos - 1].tag), v) < 0) pos--;
        if (pos >= FW_MAX_RELEASES) continue;
        if (out.n < FW_MAX_RELEASES) out.n++;
        for (int i = out.n - 1; i > pos; i--) out.rel[i] = out.rel[i - 1];
        out.rel[pos] = r;
    }
    return true;
}

int fw_latest(const FwReleaseList &l) {
    for (int i = 0; i < l.n; i++) if (!l.rel[i].prerelease) return i;
    return -1;
}
int fw_find(const FwReleaseList &l, const char *tag) {
    for (int i = 0; i < l.n; i++) if (!strcmp(l.rel[i].tag, tag)) return i;
    return -1;
}
