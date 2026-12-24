#include "game_view.h"
#include <stdio.h>
#include <string.h>
#include "notation.h"

void view_from(GameView &v, const Snapshot &s) {
    v.game = s.game;
    memcpy(v.board, s.board, 64);
    v.whiteToMove = s.whiteToMove;
    v.humanWhite = s.humanWhite;
    v.twoPlayer = s.twoPlayer;
    v.over = s.over;
    v.awaiting = s.awaiting;
    v.status = s.status;
    v.resigned = s.resigned;
    v.level = s.level;
    v.plies = s.plies < VIEW_MAX_PLIES ? s.plies : VIEW_MAX_PLIES;
    memcpy(v.name1, s.name1, NAME_LEN);
    memcpy(v.name2, s.name2, NAME_LEN);
    v.match = s.match;
    v.nLegal = s.net ? s.nLegal : 0;
    memcpy(v.legal, s.legal, v.nLegal * sizeof *v.legal);
}

int net_code(const NetView &n) { return n.phase == NetPhase::OFF ? 0 : n.phase == NetPhase::OPEN ? 1 : n.linked ? 2 : 3; }

uint32_t moves_hash(const GameView &v, int n) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++)
        for (uint8_t b : {(uint8_t)v.moves[i].from, (uint8_t)v.moves[i].to, (uint8_t)v.moves[i].promo}) h = (h ^ b) * 16777619u;
    return h;
}

static void uci(const ce::Move &m, char o[6]) {   // e2e4, e7e8q
    o += square_name(m.from, o);
    o += square_name(m.to, o);
    if (m.promo) *o++ = m.promo;
    *o = 0;
}

void json_escape(const char *in, char *out) {   // los nombres vienen saneados, sin caracteres de control
    for (; *in; in++) {
        if ((uint8_t)*in < 0x20) continue;
        if (*in == '"' || *in == '\\') *out++ = '\\';
        *out++ = *in;
    }
    *out = 0;
}

size_t state_json(const GameView &v, char *out, size_t cap) {
    char b[65], n1[2 * NAME_LEN], n2[2 * NAME_LEN], mv[40] = "";
    for (int i = 0; i < 64; i++) { int p = v.board[i]; b[i] = p > 0 ? " PNBRQK"[p] : p < 0 ? " pnbrqk"[-p] : '.'; }
    b[64] = 0;
    json_escape(v.name1, n1);
    json_escape(v.name2, n2);
    if (v.plies > 0) {
        NotationBoard nb;
        for (int i = 0; i < v.plies - 1; i++) nb.apply(v.moves[i]);
        char san[SAN_LEN], u[6];
        nb.san(v.moves[v.plies - 1], san);
        uci(v.moves[v.plies - 1], u);
        snprintf(mv, sizeof mv, ",\"m\":\"%s %s\"", u, san);
    }
    int n = snprintf(out, cap,
                     "{\"g\":%lu,\"n\":%d,\"h\":%lu%s,\"b\":\"%s\",\"w\":%d,\"st\":%d,\"over\":%d,\"res\":%d,\"two\":%d,\"lv\":%d,\"hw\":%d,\"wait\":%d,\"net\":%d,"
                     "\"n1\":\"%s\",\"n2\":\"%s\",\"c\":[%d,%ld,%ld,%d]}",
                     (unsigned long)v.game, v.plies, (unsigned long)moves_hash(v, v.plies), mv, b, v.whiteToMove, (int)v.status, v.over, v.resigned, v.twoPlayer, v.level,
                     v.humanWhite, v.awaiting, net_code(v.net), n1, n2, v.clock.minutes, (long)v.clock.left[0], (long)v.clock.left[1], v.clockRunning);
    return n > 0 && (size_t)n < cap ? n : 0;
}

bool moves_json(const GameView &v, bool (*put)(void *, const char *, size_t), void *ctx) {
    char t[700];
    size_t n = snprintf(t, sizeof t, "{\"g\":%lu,\"m\":\"", (unsigned long)v.game);
    NotationBoard nb;
    for (int i = 0; i < v.plies; i++) {
        char san[SAN_LEN], u[6];
        nb.san(v.moves[i], san);
        uci(v.moves[i], u);
        nb.apply(v.moves[i]);
        n += snprintf(t + n, sizeof t - n, "%s%s %s", i ? "," : "", u, san);
        if (n > sizeof t - 40) { if (!put(ctx, t, n)) return false; n = 0; }
    }
    n += snprintf(t + n, sizeof t - n, "\"}");
    return put(ctx, t, n);
}
