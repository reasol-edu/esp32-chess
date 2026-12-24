// Notación algebraica en español (R D T A C) a partir de las jugadas hechas. Tablero propio y sin motor: el de `ce` solo lo puede
// usar su tarea. Lógica pura, contrastada con el motor en test/test_web.
#pragma once
#include <stdint.h>
#include "chess_api.h"

constexpr int SAN_LEN = 12;   // "Cb1xd2+" y "exd8=D#" caben de sobra

// "e2" en out, sin NUL; devuelve 2
inline int square_name(int s, char *out) { out[0] = 'a' + (s & 7); out[1] = '8' - (s >> 3); return 2; }
// "e2e4" o "e7e8q"; false si no tiene esa forma (que sea legal lo dice el motor)
bool move_parse(const char *t, ce::Move &m);

struct NotationBoard {
    int8_t sq[64];
    int8_t ep;                // casilla a la que se puede capturar al paso, o -1
    bool white;               // a quién le toca
    NotationBoard();          // posición inicial
    void apply(const ce::Move &m);
    bool attacked(int s, bool byWhite) const;
    bool in_check(bool white) const;
    void san(const ce::Move &m, char out[SAN_LEN]) const;   // antes de aplicarla

private:
    bool reaches(int from, int to) const;     // la pieza puede ir (o capturar) ahí, sin mirar si deja al rey en jaque
    bool safe(const ce::Move &m) const;       // y el rey propio queda a salvo
    bool any_move() const;
};
