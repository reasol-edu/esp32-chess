// Lo que ve un espectador, y los mensajes que recibe su navegador (JSON). Lógica pura.
#pragma once
#include <stddef.h>
#include "game_core.h"
#include "net_game.h"

constexpr int VIEW_MAX_PLIES = 1000;   // el historial del motor

struct GameView {
    uint32_t game = 0;
    int8_t board[64] = {0};
    bool whiteToMove = true, humanWhite = true, twoPlayer = false, over = false, awaiting = false;
    ce::Status status = ce::ST_PLAY;
    int resigned = 0, level = 0, plies = 0;
    char name1[NAME_LEN] = "", name2[NAME_LEN] = "";
    ClockState clock;                  // minutes = 0: sin reloj
    bool clockRunning = false;
    ce::Move moves[VIEW_MAX_PLIES];
    // Partida en red
    NetView net;
    uint32_t match = 0;
    int nLegal = 0;                    // jugadas legales, solo si la partida es en red
    ce::Move legal[256];
};

void view_from(GameView &v, const Snapshot &s);              // todo menos las jugadas y el reloj

// Cómo va lo de jugar en red, en un número: 0 no hay, 1 se busca a alguien, 2 jugando, 3 se ha cortado
int net_code(const NetView &n);

void json_escape(const char *in, char *out);                 // out: el doble que in

// Huella de las primeras n jugadas (FNV-1a de 32 bits). El navegador lleva la misma cuenta y así sabe si su lista encaja.
uint32_t moves_hash(const GameView &v, int n);

// Estado completo con la última jugada; longitud, o 0 si no cabe. Con STATE_MAX siempre cabe.
constexpr size_t STATE_MAX = 640;
size_t state_json(const GameView &v, char *out, size_t cap);

// Lista de jugadas por trozos: entrega texto a `put` hasta que acaba o `put` devuelve false.
bool moves_json(const GameView &v, bool (*put)(void *ctx, const char *s, size_t n), void *ctx);
