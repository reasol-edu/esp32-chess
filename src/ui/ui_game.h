// Pantalla de juego: tablero, piezas, panel de la mascota, diálogos y confeti.
#pragma once
#include <lvgl.h>
#include "game_core.h"
#include "net_guest.h"

// Puente con el motor de partida. En el dispositivo lo implementa GameService (tarea propia);
// en el simulador y en los tests, un host síncrono sobre GameCore.
struct GameHost {
    virtual ~GameHost() {}
    virtual void post_new(const NewGameOpts &o) = 0;
    virtual void post_human_move(const ce::Move &m) = 0;  // el host responde luego con la jugada de la CPU
    virtual void post_undo() = 0;
    virtual void post_hint() = 0;
    virtual void post_confirm() = 0;  // seguir adelante pese al aviso de peligro
    virtual void post_resign(bool white) = 0;  // dos jugadores: se rinde un bando
    virtual void post_save(int slot) = 0;
    virtual void post_load(int slot) = 0;
    virtual void post_delete(int slot) = 0;
    virtual void post_resume() = 0;   // seguir la partida interrumpida (Snapshot::resume)
    virtual void clock(ClockState &c, bool &running) = 0;   // el reloj ahora mismo
    virtual void pause_clock(bool on) = 0;                  // hay una ventana delante del tablero
    virtual void stop_search() = 0;   // corta la búsqueda en curso; llamar DESPUÉS del post_* que la hace innecesaria
    // Partida en red. En ella post_human_move, post_undo y post_resign pasan por las reglas entre los dos (deshacer solo pide permiso),
    // y empezar o cargar otra partida la cierra.
    virtual void net_open(const NewGameOpts &o) = 0;   // busca a alguien para una nueva; name1 = quien juega aquí, sea cual sea su color
    virtual void net_wait() = 0;                       // …o para seguir la que hay en el tablero
    virtual void net_close() = 0;
    virtual void net_answer(bool yes) = 0;             // a quien pide sitio
    virtual void net_order(NetOrder o) = 0;            // UNDO_YES, UNDO_NO o REMATCH, sobre la posición actual
    virtual NetView net() = 0;
    // Jugar en otra pantalla. Mientras se está en su partida (guest().board), poll(), net() y clock() cuentan la de allí, las órdenes van
    // allí y la de aquí no se toca. En net(), HOST es siempre este lado.
    virtual void find_games(bool on) = 0;
    virtual int found_games(FoundGame *out, int max) = 0;
    virtual void find_add(uint32_t ip) = 0;                        // una dirección escrita a mano
    virtual void guest_join(uint32_t ip, uint16_t port, const char *name) = 0;
    virtual void guest_leave() = 0;
    virtual GuestView guest() = 0;
    // Copia el último snapshot publicado si es nuevo (distinto seq) y devuelve true.
    virtual bool poll(Snapshot &out) = 0;
};

void ui_game_create(lv_obj_t *screen, GameHost *host);

// Solo simulador/tests: acciones sintéticas.
void ui_game_debug_tap_square(int sq);
void ui_game_debug_open_new_dialog();
void ui_game_debug_tap(const char *what);  // "undo" | "hint" | "new" | "play" | "lvl:N" | "white" | "black" | "coach" | "adapt" | "mode:1|2|3" | "name:N:texto" | "edit:N" | "resign:N" | "slots" | "save:N" | "load:N" | "del:N" | "promo:q|r|b|n" | "resume" | "other" | "config" | "vale" | "no" | "find" | "addr" | "invite" | "waitbtn"
