// Une la sesión (net_session.h) con la partida (game_core.h): ejecuta lo que aquella decide y resume su estado para quien lo enseña.
#pragma once
#include "net_session.h"

// Lo que saben de la partida en red la pantalla y los navegadores. Se compara campo a campo: sin punteros.
struct NetView {
    NetPhase phase = NetPhase::OFF;
    bool linked = false;                  // el otro está conectado ahora mismo
    bool asking = false;                  // alguien pide sitio
    bool fresh = true;                    // la que se ofrece es nueva; si no, seguir la del tablero
    bool hostWhite = true;                // color del anfitrión en la que se ofrece
    uint8_t minutes = 0;                  // y su reloj
    NetSide undoAsker = NetSide::NONE, undoRefused = NetSide::NONE;
    bool rematch[2] = {false, false};     // quién quiere la revancha: anfitrión, invitado
    char host[NAME_LEN] = "", guest[NAME_LEN] = "", ask[NAME_LEN] = "";
};

NetView net_view(const NetSession &n, const NewGameOpts &offer, const Snapshot &s);

// Ejecuta un paso ya aprobado. `offer` es lo que eligió el anfitrión al abrir la partida (name1 = su nombre, sea cual sea su color).
bool net_apply(GameCore &g, const NetStep &st, const NewGameOpts &offer, const char *guest);
