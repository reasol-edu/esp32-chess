#include "srv_proto.h"
#include <ArduinoJson.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "game_view.h"
#include "ip_logic.h"
#include "notation.h"

// ── Direcciones ───────────────────────────────────────────────────────────
static bool is_private(uint32_t ip) { return ip >> 24 == 10 || ip >> 16 == 0xC0A8 || ip >> 20 == 0xAC1 || ip >> 24 == 127 || ip >> 16 == 0xA9FE; }

AddrError srv_addr_parse(const char *t, SrvAddr &out) {
    SrvAddr a;
    while (*t == ' ') t++;
    int scheme = 0;   // 0 no lo dice, 1 http, 2 https
    if (!strncasecmp(t, "https://", 8)) { scheme = 2; t += 8; }
    else if (!strncasecmp(t, "http://", 7)) { scheme = 1; t += 7; }
    size_t n = strcspn(t, ":/ #");
    if (!n) return *t ? AddrError::BAD : AddrError::EMPTY;
    if (n >= sizeof a.host) return AddrError::BAD;
    for (size_t i = 0; i < n; i++) {
        if (!isalnum((unsigned char)t[i]) && t[i] != '.' && t[i] != '-') return AddrError::BAD;
        a.host[i] = tolower((unsigned char)t[i]);
    }
    a.host[n] = 0;
    const char *p = t + n;
    long port = 0;
    if (*p == ':') {
        char *e;
        port = strtol(p + 1, &e, 10);
        if (e == p + 1 || port < 1 || port > 65535) return AddrError::BAD;
        p = e;
    }
    if (*p == '/') p++;
    if (*p && *p != ' ' && *p != '#') return AddrError::BAD;   // no puede estar dentro de una carpeta
    uint32_t ip = 0;
    const bool number = strspn(a.host, "0123456789.") == n;
    if (number && !ip_parse(a.host, ip)) return AddrError::BAD;
    if (!number && (!strchr(a.host, '.') || a.host[0] == '.' || a.host[n - 1] == '.')) return AddrError::BAD;
    const bool home = number && is_private(ip);
    if (scheme == 1 && !home) return AddrError::PLAIN;
    a.tls = scheme == 2 || (!scheme && !home);
    a.port = port ? port : a.tls ? 443 : scheme == 1 ? 80 : 8080;   // 8080, el de fábrica del servidor
    out = a;
    return AddrError::OK;
}

void srv_addr_text(const SrvAddr &a, char out[SRV_ADDR_LEN]) {
    uint32_t ip;
    const bool home = ip_parse(a.host, ip) && is_private(ip);
    const char *scheme = home && a.tls ? "https://" : "";
    if (a.port == (a.tls ? 443 : 0)) snprintf(out, SRV_ADDR_LEN, "%s%s", scheme, a.host);
    else snprintf(out, SRV_ADDR_LEN, "%s%s:%u", scheme, a.host, a.port);
}

// ── HTTP ──────────────────────────────────────────────────────────────────
size_t http_request(char *out, size_t cap, const SrvAddr &a, const char *method, const char *path, const char *token, const char *body) {
    char host[SRV_ADDR_LEN];
    if (a.port == (a.tls ? 443 : 80)) snprintf(host, sizeof host, "%s", a.host); else snprintf(host, sizeof host, "%s:%u", a.host, a.port);
    int n = snprintf(out, cap, "%s /api/v1/%s HTTP/1.1\r\nHost: %s\r\nUser-Agent: esp32-chess\r\nX-Edu-Chess: 1\r\n%s%s%sContent-Length: %u\r\n\r\n%s", method, path, host,
                     token[0] ? "Authorization: Bearer " : "", token, token[0] ? "\r\n" : "", (unsigned)strlen(body), body);
    return n > 0 && (size_t)n < cap ? n : 0;
}

void HttpReader::line() {
    ln_[n_] = 0;
    n_ = 0;
    if (state_ == HEAD) {
        if (first_) {
            first_ = false;
            if (strncmp(ln_, "HTTP/1.", 7) || strlen(ln_) < 12) { state_ = BAD; return; }
            status_ = atoi(ln_ + 9);
            if (ln_[7] == '0') keep_ = false;
            return;
        }
        if (ln_[0]) {
            const char *v = strchr(ln_, ':');
            if (!v) return;
            const size_t k = v++ - ln_;
            while (*v == ' ') v++;
            if (k == 14 && !strncasecmp(ln_, "Content-Length", 14)) { left_ = strtoul(v, nullptr, 10); sized_ = true; }
            else if (k == 17 && !strncasecmp(ln_, "Transfer-Encoding", 17)) chunked_ = strcasestr(v, "chunked");
            else if (k == 10 && !strncasecmp(ln_, "Connection", 10) && !strncasecmp(v, "close", 5)) keep_ = false;
            return;
        }
        if (status_ / 100 == 1) { first_ = true; return; }   // «100 Continue»: la de verdad viene detrás
        if (status_ == 204 || status_ == 304) state_ = DONE;
        else if (chunked_) state_ = SIZE;
        else if (sized_) state_ = left_ ? LENGTH : DONE;
        else { state_ = UNTIL_CLOSE; keep_ = false; }
        return;
    }
    if (state_ == SIZE) {
        char *e;
        left_ = strtoul(ln_, &e, 16);
        if (e == ln_) state_ = BAD; else state_ = left_ ? CHUNK : TRAILER;
    } else if (state_ == CHUNK_END) state_ = ln_[0] ? BAD : SIZE;
    else if (state_ == TRAILER && !ln_[0]) state_ = DONE;
}

size_t HttpReader::feed(const char *in, size_t n, char *out) {
    size_t w = 0;
    for (size_t i = 0; i < n && state_ < DONE;) {
        if (state_ == LENGTH || state_ == CHUNK || state_ == UNTIL_CLOSE) {
            size_t k = n - i;
            if (state_ != UNTIL_CLOSE && k > left_) k = left_;
            memcpy(out + w, in + i, k);
            w += k;
            i += k;
            if (state_ != UNTIL_CLOSE && !(left_ -= k)) state_ = state_ == LENGTH ? DONE : CHUNK_END;
            continue;
        }
        const char c = in[i++];
        if (c == '\n') line();
        else if (c != '\r' && n_ < sizeof ln_ - 1) ln_[n_++] = c;   // de una cabecera muy larga basta con el principio
    }
    return w;
}

void SseReader::feed(const char *in, size_t n, void (*on)(void *, const char *, char *, size_t), void *ctx) {
    for (size_t i = 0; i < n; i++) {
        if (in[i] == '\r') continue;
        if (in[i] != '\n' || !n_ || b_[n_ - 1] != '\n') {
            if (n_ < cap_ - 1) b_[n_++] = in[i];
            else { skip_ = true; b_[n_ - 1] = in[i]; }   // se sigue mirando dónde acaba
            continue;
        }
        b_[n_ - 1] = 0;   // línea en blanco: mensaje completo
        const bool ok = !skip_;
        n_ = 0;
        skip_ = false;
        if (!ok) continue;
        const char *name = "";
        char *data = nullptr;
        for (char *l = b_, *e; l; l = e) {
            e = strchr(l, '\n');
            if (e) *e++ = 0;
            char *v = strchr(l, ':');
            if (!v) continue;
            *v++ = 0;
            if (*v == ' ') v++;
            if (!strcmp(l, "event")) name = v;
            else if (!strcmp(l, "data")) data = v;
        }
        if (data) on(ctx, name, data, strlen(data));
    }
}

// ── Mensajes ──────────────────────────────────────────────────────────────
static void copy(char *out, size_t cap, const char *in) { snprintf(out, cap, "%s", in ? in : ""); }
static size_t fits(int n, size_t cap) { return n > 0 && (size_t)n < cap ? n : 0; }

bool srv_field(const char *b, size_t n, const char *key, char *out, size_t cap) {
    JsonDocument d;
    if (deserializeJson(d, b, n) || !d[key].is<const char *>()) return false;
    const char *v = d[key];
    if (strlen(v) >= cap) return false;
    strcpy(out, v);
    return true;
}

bool srv_parse_me(const char *b, size_t n, SrvMe &out) {
    JsonDocument d;
    if (deserializeJson(d, b, n) || !d["api"].is<int>()) return false;
    out = SrvMe();
    out.api = d["api"];
    out.setup = d["setup"] | false;
    out.guests = d["guests"] | false;
    out.known = d["name"].is<const char *>();
    out.guest = d["guest"] | false;
    out.change = d["change"] | false;
    name_sanitize(out.name, d["name"] | "");
    copy(out.server, sizeof out.server, d["server"] | "");
    return true;
}

static bool id_ok(const char *id) { size_t n = strlen(id); return n > 0 && n < (size_t)SRV_ID_LEN && strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789") == n; }

bool srv_parse_list(const char *b, size_t n, SrvList &out) {
    JsonDocument d;
    if (deserializeJson(d, b, n) || !d["mine"].is<JsonArray>()) return false;
    out.n = 0;
    static const char *const KEYS[] = {"mine", "open", "live", "held"};
    for (int k = 0; k < 4; k++) {
        int each = 0;
        for (JsonObject o : d[KEYS[k]].as<JsonArray>()) {
            if (each++ == SRV_ROWS_EACH) break;
            if (!id_ok(o["id"] | "")) continue;
            SrvRow &r = out.row[out.n++] = SrvRow();
            r.kind = (RowKind)k;
            copy(r.id, sizeof r.id, o["id"]);
            const bool others = o["names"].is<JsonArray>();
            name_sanitize(r.a, others ? o["names"][0] | "" : o["rival"] | "");
            name_sanitize(r.b, others ? o["names"][1] | "" : "");
            r.waiting = (o["ph"] | 0) == 0;
            r.guest = o["guest"] | false;
            r.turn = o["turn"] | false;
            r.here = o["here"] | false;
            r.hold = o["hold"] | false;
            r.code = o["code"] | false;
            r.see = o["see"] | false;
            r.color = o["color"] | -1;
            r.min = o["min"] | 0;
            r.n = o["n"] | 0;
        }
    }
    return true;
}

static int square(const char *t) { return t[0] >= 'a' && t[0] <= 'h' && t[1] >= '1' && t[1] <= '8' ? ('8' - t[1]) * 8 + t[0] - 'a' : -1; }

bool srv_parse_game(const char *b, size_t n, Snapshot &s, NetView &v, SrvGame &g) {
    JsonDocument d;
    if (deserializeJson(d, b, n) || !id_ok(d["id"] | "")) return false;
    const char *bd = d["b"] | "";
    if (strlen(bd) != 64) return false;
    memset(&s, 0, sizeof s);
    for (int i = 0; i < 64; i++) {
        static const char L[] = "PNBRQKpnbrqk";
        if (bd[i] == '.') continue;
        const char *k = strchr(L, bd[i]);
        if (!k) return false;
        s.board[i] = k - L < 6 ? k - L + 1 : 5 - (k - L);
    }
    const int phase = d["ph"] | -1, me = d["me"] | -1, win = d["win"] | -1;
    s.plies = d["n"] | -1;
    if (phase < 0 || phase > 2 || me < -1 || me > 1 || win < -1 || win > 1 || s.plies < 0) return false;
    g = SrvGame();
    copy(g.id, sizeof g.id, d["id"]);
    if (id_ok(d["next"] | "")) copy(g.next, sizeof g.next, d["next"]);
    copy(g.code, sizeof g.code, d["code"] | "");
    g.v = d["v"] | 0;
    g.waiting = phase == 0;
    g.run = d["run"] | false;
    g.want = d["want"] | 0;

    uint32_t h = 2166136261u;
    for (const char *c = g.id; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    s.match = s.game = h ? h : 1;   // para distinguirla de otra
    s.twoPlayer = s.net = true;
    s.humanWhite = me != 1;
    s.whiteToMove = d["w"] | false;
    s.dangerSq = -1;
    s.over = phase == 2;
    v = NetView();
    const char *why = d["why"] | "";
    s.status = d["k"] | false ? ce::ST_CHECK : ce::ST_PLAY;
    if (s.over) {
        static const struct { const char *t; ce::Status st; } END[] = {{"mate", ce::ST_MATE}, {"stalemate", ce::ST_STALEMATE}, {"material", ce::ST_DRAW_MATERIAL}, {"repetition", ce::ST_DRAW_REPETITION}, {"fifty", ce::ST_DRAW_50}};
        s.status = ce::ST_PLAY;
        for (auto &e : END) if (!strcmp(e.t, why)) s.status = e.st;
        if (s.status == ce::ST_PLAY) {   // no la ha acabado el tablero
            v.ending = !strcmp(why, "agreed") ? NetEnding::AGREED : !strcmp(why, "absence") ? NetEnding::ABSENCE : win < 0 ? NetEnding::VOID_ : NetEnding::NORMAL;
            if (win >= 0) { s.resigned = win == 0 ? 2 : 1; if (!strcmp(why, "time")) s.flagFell = s.resigned; }
        }
    }
    char m[6];
    copy(m, sizeof m, d["m"] | "");
    if (char *sp = strchr(m, ' ')) *sp = 0;
    s.hasLast = move_parse(m, s.last);
    missing_pieces(s.board, s.missingWhite, s.missingBlack);
    name_sanitize(s.name1, d["names"][0] | "");
    name_sanitize(s.name2, d["names"][1] | "");
    g.minutes = s.clock.minutes = d["min"] | 0;
    for (int i = 0; i < 2; i++) s.clock.left[i] = d["left"][i] | 0;
    s.canUndo = d["cu"] | false;
    for (const char *t = d["l"] | ""; *t;) {
        int from = square(t);
        if (from < 0) return false;
        for (t += 2; *t && *t != ' '; t += 2) {
            int to = square(t);
            if (to < 0) return false;
            bool promo = abs(s.board[from]) == 1 && (to < 8 || to > 55);
            for (const char *p = promo ? "qrbn" : "-"; *p; p++) if (s.nLegal < 256) s.legal[s.nLegal++] = {(int8_t)from, (int8_t)to, promo ? *p : (char)0};
        }
        if (*t == ' ') t++;
    }

    const int his = me == 1 ? 0 : 1;
    v.phase = NetPhase::PLAYING;
    v.linked = true;                 // esta pantalla con el servidor; el rival, en rivalHere
    v.fresh = false;
    v.hostWhite = s.humanWhite;
    v.minutes = s.clock.minutes;
    memcpy(v.host, his ? s.name1 : s.name2, NAME_LEN);
    memcpy(v.guest, his ? s.name2 : s.name1, NAME_LEN);
    const int u = d["u"] | 0, dr = d["d"] | 0, r = d["r"] | 0;
    v.undoAsker = u == 1 ? NetSide::HOST : u == 2 ? NetSide::GUEST : NetSide::NONE;
    v.undoRefused = u == 3 ? NetSide::HOST : NetSide::NONE;
    v.rematch[0] = r & 1;
    v.rematch[1] = r & 2;
    v.online = true;
    v.watching = me < 0;
    v.rivalHere = d["here"][his] | false;
    v.held = d["hold"] | false;
    v.canClaim = d["claim"] | false;
    v.canDraw = d["cd"] | false;
    v.drawAsker = dr == 1 ? NetSide::HOST : dr == 2 ? NetSide::GUEST : NetSide::NONE;
    v.drawRefused = dr == 3;
    return true;
}

size_t srv_new_json(const SrvNew &o, char *out, size_t cap) {
    return fits(snprintf(out, cap, "{\"color\":%d,\"minutes\":%d,\"watch\":%d,\"users\":%s,\"private\":%s}", o.color, o.minutes, o.watch, o.users ? "true" : "false", o.code ? "true" : "false"), cap);
}

size_t srv_name_json(const char *name, char *out, size_t cap) {
    char n[2 * NAME_LEN];
    json_escape(name, n);
    return fits(snprintf(out, cap, "{\"name\":\"%s\",\"device\":true}", n), cap);
}

size_t srv_cmd_json(NetOrder o, int v, const ce::Move &mv, char *out, size_t cap) {
    const char *what = nullptr;
    switch (o) {
        case NetOrder::MOVE: what = "move"; break;
        case NetOrder::RESIGN: what = "resign"; break;
        case NetOrder::UNDO_ASK: what = "undo"; break;
        case NetOrder::UNDO_YES: what = "yes"; break;
        case NetOrder::UNDO_NO: what = "no"; break;
        case NetOrder::REMATCH: what = "again"; break;
        case NetOrder::DRAW_ASK: what = "draw"; break;
        case NetOrder::DRAW_YES: what = "drawyes"; break;
        case NetOrder::DRAW_NO: what = "drawno"; break;
        case NetOrder::CLAIM: what = "claim"; break;
        case NetOrder::LEAVE: return 0;
    }
    char m[6] = "";
    if (o == NetOrder::MOVE) { int n = square_name(mv.from, m); n += square_name(mv.to, m + n); if (mv.promo) m[n++] = mv.promo; m[n] = 0; }
    return fits(snprintf(out, cap, "{\"do\":\"%s\",\"v\":%d,\"m\":\"%s\"}", what, v, m), cap);
}
