#include "notation.h"
#include <stdlib.h>
#include <string.h>

NotationBoard::NotationBoard() : ep(-1), white(true) {
    static const int8_t B[8] = {4, 2, 3, 5, 6, 3, 2, 4};   // T C A D R A C T
    memset(sq, 0, sizeof sq);
    for (int i = 0; i < 8; i++) { sq[i] = -B[i]; sq[8 + i] = -1; sq[48 + i] = 1; sq[56 + i] = B[i]; }
}

void NotationBoard::apply(const ce::Move &m) {
    int8_t p = sq[m.from];
    int a = abs(p), d = m.to - m.from;
    if (a == 1 && m.to == ep) sq[m.to + (p > 0 ? 8 : -8)] = 0;
    if (a == 6 && abs(d) == 2) {   // enroque: también la torre
        int r = d > 0 ? m.from + 3 : m.from - 4;
        sq[m.from + d / 2] = sq[r];
        sq[r] = 0;
    }
    ep = a == 1 && abs(d) == 16 ? (m.from + m.to) / 2 : -1;
    if (m.promo) {
        int q = m.promo == 'n' ? 2 : m.promo == 'b' ? 3 : m.promo == 'r' ? 4 : 5;
        p = p > 0 ? q : -q;
    }
    sq[m.to] = p;
    sq[m.from] = 0;
    white = !white;
}

bool NotationBoard::reaches(int f, int t) const {
    int p = sq[f], a = abs(p);
    if (f == t || !p || (sq[t] && (sq[t] > 0) == (p > 0))) return false;
    int dx = (t & 7) - (f & 7), dy = (t >> 3) - (f >> 3), ax = abs(dx), ay = abs(dy);
    if (a == 1) {
        int up = p > 0 ? -1 : 1;
        if (dx == 0) return !sq[t] && (dy == up || (dy == 2 * up && (f >> 3) == (p > 0 ? 6 : 1) && !sq[f + 8 * up]));
        return ax == 1 && dy == up && (sq[t] || t == ep);
    }
    if (a == 2) return ax * ay == 2;
    if (a == 6) return ax <= 1 && ay <= 1;
    bool diag = ax == ay, line = !dx || !dy;
    if (!(a == 5 ? diag || line : a == 3 ? diag : line)) return false;
    int st = (dx > 0) - (dx < 0) + 8 * ((dy > 0) - (dy < 0));
    for (int s = f + st; s != t; s += st) if (sq[s]) return false;
    return true;
}

bool NotationBoard::attacked(int s, bool byWhite) const {
    NotationBoard b = *this;
    if (!b.sq[s] || (b.sq[s] > 0) == byWhite) b.sq[s] = byWhite ? -1 : 1;   // así los peones "capturan" en la casilla
    b.ep = -1;
    for (int f = 0; f < 64; f++) if (b.sq[f] && (b.sq[f] > 0) == byWhite && f != s && b.reaches(f, s)) return true;
    return false;
}

bool NotationBoard::in_check(bool w) const {
    for (int s = 0; s < 64; s++) if (sq[s] == (w ? 6 : -6)) return attacked(s, !w);
    return false;
}

bool NotationBoard::safe(const ce::Move &m) const {
    NotationBoard b = *this;
    b.apply(m);
    return !b.in_check(white);
}

bool NotationBoard::any_move() const {   // solo se consulta con jaque, así que el enroque no cuenta
    for (int f = 0; f < 64; f++)
        if (sq[f] && (sq[f] > 0) == white)
            for (int t = 0; t < 64; t++) if (reaches(f, t) && safe({(int8_t)f, (int8_t)t, 0})) return true;
    return false;
}

void NotationBoard::san(const ce::Move &m, char *o) const {
    static const char L[] = "  CATDR";
    auto file = [](int s) { return (char)('a' + (s & 7)); };
    auto rank = [](int s) { return (char)('8' - (s >> 3)); };
    int p = sq[m.from], a = abs(p);
    bool cap = sq[m.to] || (a == 1 && m.to == ep);
    if (a == 6 && abs(m.to - m.from) == 2) {
        strcpy(o, m.to > m.from ? "O-O" : "O-O-O");
        o += strlen(o);
    } else {
        if (a == 1) { if (cap) *o++ = file(m.from); }
        else {
            *o++ = L[a];
            bool other = false, sameFile = false, sameRank = false;
            for (int s = 0; s < 64; s++) {
                if (s == m.from || sq[s] != p || !reaches(s, m.to) || !safe({(int8_t)s, m.to, 0})) continue;
                other = true;
                sameFile |= (s & 7) == (m.from & 7);
                sameRank |= (s >> 3) == (m.from >> 3);
            }
            if (other && (!sameFile || sameRank)) *o++ = file(m.from);
            if (other && sameFile) *o++ = rank(m.from);
        }
        if (cap) *o++ = 'x';
        *o++ = file(m.to);
        *o++ = rank(m.to);
        if (m.promo) { *o++ = '='; *o++ = m.promo == 'n' ? 'C' : m.promo == 'b' ? 'A' : m.promo == 'r' ? 'T' : 'D'; }
    }
    NotationBoard b = *this;
    b.apply(m);
    if (b.in_check(b.white)) *o++ = b.any_move() ? '+' : '#';
    *o = 0;
}

bool move_parse(const char *t, ce::Move &m) {
    size_t n = strlen(t);
    if (n != 4 && n != 5) return false;
    for (int i = 0; i < 4; i += 2) if (t[i] < 'a' || t[i] > 'h' || t[i + 1] < '1' || t[i + 1] > '8') return false;
    if (n == 5 && !strchr("qrbn", t[4])) return false;
    m.from = (int8_t)(('8' - t[1]) * 8 + t[0] - 'a');
    m.to = (int8_t)(('8' - t[3]) * 8 + t[2] - 'a');
    m.promo = n == 5 ? t[4] : 0;
    return true;
}
