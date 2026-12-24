#include "net_proto.h"
#include <ArduinoJson.h>
#include <stdio.h>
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

bool parse_cmd(const char *body, size_t len, CmdMsg &out) {
    static const struct { const char *name; NetVerb verb; NetOrder order; } V[] = {
        {"move", NetVerb::ORDER, NetOrder::MOVE}, {"resign", NetVerb::ORDER, NetOrder::RESIGN}, {"undo", NetVerb::ORDER, NetOrder::UNDO_ASK},
        {"yes", NetVerb::ORDER, NetOrder::UNDO_YES}, {"no", NetVerb::ORDER, NetOrder::UNDO_NO}, {"again", NetVerb::ORDER, NetOrder::REMATCH},
        {"leave", NetVerb::ORDER, NetOrder::LEAVE}, {"cancel", NetVerb::CANCEL, NetOrder::LEAVE}, {"ping", NetVerb::PING, NetOrder::LEAVE}};
    JsonDocument d;
    if (deserializeJson(d, body, len)) return false;
    const char *key = d["key"] | "", *what = d["do"] | "";
    if (strlen(key) != NET_KEY_LEN - 1) return false;
    CmdMsg c;
    memcpy(c.key, key, NET_KEY_LEN);
    bool known = false;
    for (auto &v : V) if (!strcmp(v.name, what)) { c.verb = v.verb; c.cmd.order = v.order; known = true; }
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
