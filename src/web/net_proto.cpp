#include "net_proto.h"
#include <ArduinoJson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "notation.h"
#include "version.h"

static size_t done(int n, size_t cap) { return n > 0 && (size_t)n < cap ? n : 0; }

size_t hello_json(const HelloInfo &h, const NetView &n, char *out, size_t cap) {
    char a[2 * NAME_LEN], b[2 * NAME_LEN];
    json_escape(n.host, a);
    json_escape(n.guest, b);
    return done(snprintf(out, cap, "{\"api\":%d,\"app\":\"%s\",\"live\":%d,\"code\":%d,\"play\":%d,\"net\":%d,\"ask\":%d,\"new\":%d,\"hw\":%d,\"min\":%d,\"host\":\"%s\",\"guest\":\"%s\"}",
                         NET_API_VERSION, APP_VERSION, h.live, h.code, h.play, net_code(n), n.asking, n.fresh, n.hostWhite, n.minutes, a, b), cap);
}

size_t player_json(const GameView &v, char *out, size_t cap) {
    size_t n = state_json(v, out, cap);
    if (!n) return 0;
    const bool white = !v.humanWhite;
    const NetView &t = v.net;
    int undo = t.undoAsker == NetSide::GUEST ? 1 : t.undoAsker == NetSide::HOST ? 2 : t.undoRefused == NetSide::GUEST ? 3 : 0;
    n--;   // se reabre el objeto
    int k = snprintf(out + n, cap - n, ",\"p\":{\"id\":%lu,\"w\":%d,\"u\":%d,\"r\":%d,\"l\":\"", (unsigned long)v.match, white, undo, t.rematch[1] | t.rematch[0] << 1);
    if (k < 0 || (size_t)k >= cap - n) return 0;
    n += k;
    // Origen y destinos seguidos, un grupo por pieza: "e2e3e4 g1f3h3". Las cuatro coronaciones cuentan como una.
    if (!v.over && v.whiteToMove == white) {
        bool first = true;
        for (int s = 0; s < 64; s++) {
            bool any = false;
            for (int i = 0; i < v.nLegal; i++) {
                const ce::Move &m = v.legal[i];
                if (m.from != s || (m.promo && m.promo != 'q')) continue;
                if (cap - n < 12) return 0;
                if (!any) { if (!first) out[n++] = ' '; n += square_name(s, out + n); }
                any = true;
                first = false;
                n += square_name(m.to, out + n);
            }
        }
    }
    if (cap - n < 4) return 0;
    memcpy(out + n, "\"}}", 4);
    return n + 3;
}

static const char *const REPLY[] = {"ok", "repeated", "stale", "not_now", "illegal", "busy", "denied", "closed"};   // en el orden de NetReply

size_t reply_json(NetReply r, const char *key, char *out, size_t cap) {
    if (key && key[0]) return done(snprintf(out, cap, "{\"r\":\"%s\",\"key\":\"%s\"}", REPLY[(int)r], key), cap);
    return done(snprintf(out, cap, "{\"r\":\"%s\"}", REPLY[(int)r]), cap);
}
size_t reply_api_json(char *out, size_t cap) { return done(snprintf(out, cap, "{\"r\":\"api\",\"api\":%d}", NET_API_VERSION), cap); }

bool parse_join(const char *body, size_t len, JoinMsg &out) {
    JsonDocument d;
    if (deserializeJson(d, body, len) || !d["api"].is<int>()) return false;
    out.api = d["api"];
    name_sanitize(out.name, d["name"] | "");
    if (!out.name[0]) strcpy(out.name, "Invitado");
    return true;
}

static const struct { const char *name; NetVerb verb; NetOrder order; } VERBS[] = {
        {"move", NetVerb::ORDER, NetOrder::MOVE}, {"resign", NetVerb::ORDER, NetOrder::RESIGN}, {"undo", NetVerb::ORDER, NetOrder::UNDO_ASK},
        {"yes", NetVerb::ORDER, NetOrder::UNDO_YES}, {"no", NetVerb::ORDER, NetOrder::UNDO_NO}, {"again", NetVerb::ORDER, NetOrder::REMATCH},
        {"leave", NetVerb::ORDER, NetOrder::LEAVE}, {"cancel", NetVerb::CANCEL, NetOrder::LEAVE}, {"ping", NetVerb::PING, NetOrder::LEAVE}};

bool parse_cmd(const char *body, size_t len, CmdMsg &out) {
    JsonDocument d;
    if (deserializeJson(d, body, len)) return false;
    const char *key = d["key"] | "", *what = d["do"] | "";
    if (strlen(key) != NET_KEY_LEN - 1) return false;
    CmdMsg c;
    memcpy(c.key, key, NET_KEY_LEN);
    bool known = false;
    for (auto &v : VERBS) if (!strcmp(v.name, what)) { c.verb = v.verb; c.cmd.order = v.order; known = true; }
    if (!known) return false;
    if (c.verb == NetVerb::ORDER && c.cmd.order != NetOrder::LEAVE) {
        if (!d["id"].is<uint32_t>() || !d["n"].is<int>()) return false;
        c.cmd.match = d["id"];
        c.cmd.ply = d["n"];
        if (c.cmd.order == NetOrder::MOVE && !move_parse(d["m"] | "", c.cmd.move)) return false;
    }
    out = c;
    return true;
}

// ── El otro lado ──────────────────────────────────────────────────────────
bool parse_hello(const char *body, size_t len, HelloMsg &out) {
    JsonDocument d;
    if (deserializeJson(d, body, len) || !d["api"].is<int>()) return false;
    out = HelloMsg();
    out.api = d["api"];
    if (out.api != NET_API_VERSION) return true;
    out.play = d["play"] | 0;
    out.asking = d["ask"] | 0;
    out.fresh = d["new"] | 1;
    out.hostWhite = d["hw"] | 1;
    out.net = d["net"] | 0;
    out.minutes = d["min"] | 0;
    name_sanitize(out.host, d["host"] | "");
    name_sanitize(out.guest, d["guest"] | "");
    return true;
}

size_t join_json(const char *name, char *out, size_t cap) {
    char n[2 * NAME_LEN];
    json_escape(name, n);
    return done(snprintf(out, cap, "{\"api\":%d,\"name\":\"%s\"}", NET_API_VERSION, n), cap);
}

size_t cmd_json(const char *key, NetVerb verb, const NetCmd &c, char *out, size_t cap) {
    const char *what = "ping";
    for (auto &v : VERBS) if (v.verb == verb && (verb != NetVerb::ORDER || v.order == c.order)) what = v.name;
    char m[6] = "";
    if (c.order == NetOrder::MOVE) { int n = square_name(c.move.from, m); n += square_name(c.move.to, m + n); if (c.move.promo) m[n++] = c.move.promo; m[n] = 0; }
    return done(snprintf(out, cap, "{\"key\":\"%s\",\"do\":\"%s\",\"id\":%lu,\"n\":%d,\"m\":\"%s\"}", key, what, (unsigned long)c.match, c.ply, m), cap);
}

bool parse_reply(const char *body, size_t len, ReplyMsg &out) {
    JsonDocument d;
    if (deserializeJson(d, body, len)) return false;
    const char *r = d["r"] | "", *k = d["key"] | "";
    out = ReplyMsg();
    if (!strcmp(r, "api")) { out.api = d["api"] | 0; return true; }
    for (int i = 0; i < (int)(sizeof REPLY / sizeof *REPLY); i++) if (!strcmp(r, REPLY[i])) {
        out.r = (NetReply)i;
        if (strlen(k) == NET_KEY_LEN - 1 && strspn(k, "0123456789abcdef") == NET_KEY_LEN - 1) memcpy(out.key, k, NET_KEY_LEN);
        return true;
    }
    return false;
}

static int square(const char *t) { return t[0] >= 'a' && t[0] <= 'h' && t[1] >= '1' && t[1] <= '8' ? ('8' - t[1]) * 8 + t[0] - 'a' : -1; }

bool parse_player(const char *body, size_t len, Snapshot &s, NetView &v, bool &clockRunning) {
    JsonDocument d;
    if (deserializeJson(d, body, len) || !d["p"]["id"].is<uint32_t>()) return false;
    memset(&s, 0, sizeof s);
    const char *b = d["b"] | "";
    if (strlen(b) != 64) return false;
    for (int i = 0; i < 64; i++) {
        static const char L[] = "PNBRQKpnbrqk";
        const char *k = strchr(L, b[i]);
        if (b[i] == '.') continue;
        if (!k) return false;
        s.board[i] = k - L < 6 ? k - L + 1 : 5 - (k - L);
    }
    s.game = d["g"] | 0u;
    s.plies = d["n"] | 0;
    s.whiteToMove = d["w"] | 0;
    int st = d["st"] | 0;
    if (st < 0 || st > ce::ST_DRAW_50 || s.plies < 0) return false;
    s.status = (ce::Status)st;
    s.over = d["over"] | 0;
    s.resigned = d["res"] | 0;
    s.twoPlayer = s.net = true;
    s.match = d["p"]["id"];
    const bool white = s.humanWhite = d["p"]["w"] | 0;
    s.dangerSq = -1;
    char m[6];
    snprintf(m, sizeof m, "%s", d["m"] | "");
    if (char *sp = strchr(m, ' ')) *sp = 0;
    s.hasLast = move_parse(m, s.last);
    missing_pieces(s.board, s.missingWhite, s.missingBlack);
    name_sanitize(s.name1, d["n1"] | "");
    name_sanitize(s.name2, d["n2"] | "");
    s.clock.minutes = d["c"][0] | 0;
    for (int i = 0; i < 2; i++) s.clock.left[i] = d["c"][1 + i] | 0;
    clockRunning = d["c"][3] | 0;
    if (s.resigned < 0 || s.resigned > 2) return false;
    if (s.resigned && s.clock.minutes && s.clock.left[s.resigned - 1] <= 0) s.flagFell = s.resigned;
    s.canUndo = s.plies >= (s.whiteToMove == white ? 2 : 1);
    for (const char *t = d["p"]["l"] | ""; *t;) {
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
    v = NetView();
    v.phase = NetPhase::PLAYING;
    v.linked = true;
    v.fresh = false;
    v.hostWhite = white;
    v.minutes = s.clock.minutes;
    memcpy(v.host, white ? s.name1 : s.name2, NAME_LEN);
    memcpy(v.guest, white ? s.name2 : s.name1, NAME_LEN);
    int u = d["p"]["u"] | 0, r = d["p"]["r"] | 0;
    v.undoAsker = u == 1 ? NetSide::HOST : u == 2 ? NetSide::GUEST : NetSide::NONE;
    v.undoRefused = u == 3 ? NetSide::HOST : NetSide::NONE;
    v.rematch[0] = r & 1;
    v.rematch[1] = r & 2;
    return true;
}

bool host_is_local(const char *h) {
    size_t n = strcspn(h, ":");                      // sin el puerto
    if (!n || strspn(h, "0123456789.") == n) return n > 0;
    if (!memchr(h, '.', n)) return true;             // "ajedrez" a secas: lo resuelve el router
    static const char *const END[] = {".local", ".lan", ".home", ".home.arpa", ".internal", ".localdomain"};
    for (const char *e : END) { size_t k = strlen(e); if (n > k && !strncasecmp(h + n - k, e, k)) return true; }
    return false;
}

bool origin_ok(const char *o, const char *host) {
    if (!o[0]) return true;                          // otra pantalla, o un navegador que no lo dice
    return !strncmp(o, "http://", 7) && !strcasecmp(o + 7, host);
}
