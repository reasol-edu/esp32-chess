// Niveles de dificultad pensados para niños: profundidad y tiempo de búsqueda del motor más una
// probabilidad de "despiste" (jugada legal al azar). Lógica pura, probada en nativo.
#pragma once
#include <stdint.h>

struct Level {
    const char *name;     // nombre del animal
    const char *tagline;  // frase corta para la tarjeta
    int depth;            // plies máximos de la búsqueda
    uint32_t timeMs;      // tiempo máximo
    int randomPct;        // % de jugadas al azar (despistes)
};

constexpr int LEVEL_COUNT = 6;

inline const Level &level_info(int idx) {
    static const Level L[LEVEL_COUNT] = {
        {"Pollito",  "Acaba de aprender",   1,   300, 55},
        {"Tortuga",  "Despacito y sin prisa", 1, 400, 25},
        {"Conejo",   "Rápido pero se despista", 2, 500, 10},
        {"Zorro",    "Listo y astuto",      3,   800,  3},
        {"Búho",     "Piensa mucho",        5,  3000,  0},
        {"Dragón",   "¡El maestro!",       20,  5000,  0},
    };
    return L[idx < 0 ? 0 : (idx >= LEVEL_COUNT ? LEVEL_COUNT - 1 : idx)];
}

// Los niveles altos se pueden ajustar en Configuración, Dificultad: el resto son fijos.
struct LevelTune {
    uint8_t depth;       // 1..TUNE_MAX_DEPTH
    uint8_t randomPct;   // 0..TUNE_MAX_RANDOM
    uint16_t time100;    // décimas de segundo, 1..TUNE_MAX_TIME
    bool operator==(const LevelTune &o) const { return depth == o.depth && randomPct == o.randomPct && time100 == o.time100; }
};
constexpr int TUNE_FIRST = 3, TUNE_COUNT = LEVEL_COUNT - TUNE_FIRST;   // Zorro, Búho y Dragón
constexpr int TUNE_MAX_DEPTH = 20, TUNE_MAX_RANDOM = 50, TUNE_MAX_TIME = 600;

struct Tuning {
    LevelTune t[TUNE_COUNT];
    Tuning() {
        for (int i = 0; i < TUNE_COUNT; i++) {
            const Level &l = level_info(TUNE_FIRST + i);
            t[i] = {(uint8_t)l.depth, (uint8_t)l.randomPct, (uint16_t)(l.timeMs / 100)};
        }
    }
    bool operator==(const Tuning &o) const {
        for (int i = 0; i < TUNE_COUNT; i++) if (!(t[i] == o.t[i])) return false;
        return true;
    }
    // Lo que usa de verdad la CPU en ese nivel
    Level level(int idx) const {
        Level l = level_info(idx);
        if (idx < TUNE_FIRST) return l;
        const LevelTune &x = t[idx < LEVEL_COUNT ? idx - TUNE_FIRST : TUNE_COUNT - 1];
        l.depth = x.depth;
        l.randomPct = x.randomPct;
        l.timeMs = x.time100 * 100u;
        return l;
    }
};
