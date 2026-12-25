// Une la sesión (net_session.h) con la partida (game_core.h): ejecuta lo que aquella decide y resume su estado para quien lo enseña.
#pragma once
#include "net_session.h"

enum class NetEnding : uint8_t { NORMAL, AGREED, ABSENCE, VOID_ };   // cómo acabó, si no fue en el tablero: tablas de acuerdo, no volvió, sin resultado

// Lo que saben de la partida en red la pantalla y los navegadores.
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
    // Solo en un servidor de Internet (src/online). Allí `linked` es esta pantalla con el servidor, y el rival puede no estar.
    bool online = false, watching = false, rivalHere = true;
    bool held = false;                    // suspendida: falta alguien desde hace rato
    bool canClaim = false;                // lleva tanto fuera que se la puede dar por ganada
    bool canDraw = false, drawRefused = false;
    NetSide drawAsker = NetSide::NONE;    // quién ofrece tablas
    NetEnding ending = NetEnding::NORMAL;
    bool same_online(const NetView &o) const {
        return online == o.online && watching == o.watching && rivalHere == o.rivalHere && held == o.held && canClaim == o.canClaim && canDraw == o.canDraw &&
               drawRefused == o.drawRefused && drawAsker == o.drawAsker && ending == o.ending;
    }
    bool operator==(const NetView &o) const {
        return same_online(o) && phase == o.phase && linked == o.linked && asking == o.asking && fresh == o.fresh && hostWhite == o.hostWhite && minutes == o.minutes &&
               undoAsker == o.undoAsker && undoRefused == o.undoRefused && rematch[0] == o.rematch[0] && rematch[1] == o.rematch[1] &&
               !strcmp(host, o.host) && !strcmp(guest, o.guest) && !strcmp(ask, o.ask);
    }
};

NetView net_view(const NetSession &n, const NewGameOpts &offer, const Snapshot &s);

// Ejecuta un paso ya aprobado. `offer` es lo que eligió el anfitrión al abrir la partida (name1 = su nombre, sea cual sea su color).
bool net_apply(GameCore &g, const NetStep &st, const NewGameOpts &offer, const char *guest);
