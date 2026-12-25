// Quién juega por red y qué puede hacer: pedir sitio, órdenes, permiso para deshacer, revancha y cortes. Es la parte del anfitrión,
// que tiene la partida buena; el invitado puede ser un navegador u otra pantalla. Lógica pura: sin red, sin reloj propio y sin tocar
// el motor. Cada paso dice qué hay que hacer con la partida (NetDo) y lo ejecuta la tarea del motor.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "game_core.h"

constexpr int NET_KEY_LEN = 33;                       // 16 bytes al azar en hexadecimal, con el NUL
constexpr uint32_t NET_ASK_LOST_MS = 10000;           // quien pide sitio y desaparece deja de estorbar
constexpr uint32_t NET_DENIED_MS = 60000;             // tras un «No», ese aparato no puede volver a preguntar enseguida

enum class NetPhase : uint8_t { OFF, OPEN, PLAYING };  // apagado, esperando a alguien, con el sitio ocupado (aunque se haya cortado)
enum class NetSide : uint8_t { NONE, HOST, GUEST };
enum class NetSeat : uint8_t { NONE, ASKING, GUEST };  // qué es quien presenta una clave
enum class NetOrder : uint8_t { MOVE, RESIGN, UNDO_ASK, UNDO_YES, UNDO_NO, REMATCH, LEAVE,
                                DRAW_ASK, DRAW_YES, DRAW_NO, CLAIM };   // estas, solo en un servidor de Internet
enum class NetReply : uint8_t {
    OK,
    REPEATED,   // ya estaba hecho: para quien la mandó es un sí
    STALE,      // era para otra posición u otra partida
    NOT_NOW,    // no toca
    ILLEGAL,
    BUSY,       // el sitio está ocupado, o ya hay alguien preguntando
    DENIED,     // le han dicho que no hace poco
    CLOSED,     // no hay partida abierta, o la clave no vale
};
enum class NetDo : uint8_t { NONE, START, ATTACH, MOVE, RESIGN, UNDO, REMATCH };

struct NetCmd {
    NetOrder order;
    uint32_t match = 0;   // de qué partida habla
    int ply = 0;          // y cuántas jugadas había
    ce::Move move = {0, 0, 0};
};

struct NetStep {
    NetReply reply = NetReply::OK;
    NetDo act = NetDo::NONE;
    uint32_t match = 0;   // START, ATTACH y REMATCH: identificador que debe llevar la partida
    bool white = false;   // START y REMATCH: color del anfitrión; RESIGN: quién se rinde; UNDO: quién recupera el turno
    int ply = 0;          // MOVE y UNDO: jugadas que había
    ce::Move move = {0, 0, 0};
};

class NetSession {
public:
    using Random = void (*)(void *out, size_t n);     // tiene que ser impredecible: de aquí salen las claves
    explicit NetSession(Random r) : random_(r) {}

    // Anfitrión
    void open(bool hostWhite);                        // espera a alguien para una partida nueva
    void reopen();                                    // …para seguir la partida en red que hay en el tablero
    void close();
    NetStep answer(bool yes, uint32_t now);           // a quien pide sitio

    // Invitado. `who` identifica al aparato (su IP). Si se admite la petición, deja en `key` la clave con la que hablará.
    NetReply join(const char *name, uint32_t who, uint32_t now, char key[NET_KEY_LEN]);
    NetSeat seat(const char *key) const;
    void cancel(const char *key);                     // deja de pedir sitio
    // Su conexión en directo se ha abierto o cerrado. Si abre otra sin haber cerrado la primera, avisar antes del cierre de esta.
    void link(const char *key, bool up, uint32_t now);

    NetStep command(NetSide from, const NetCmd &c, const Snapshot &s);
    void tick(uint32_t now);                          // de vez en cuando: caduca la petición de quien se fue

    // Estado
    NetPhase phase() const { return phase_; }
    bool asking() const { return ask_.key[0] != 0; }
    const char *asking_name() const { return ask_.name; }
    const char *guest_name() const { return guest_.name; }    // se conserva cuando se va, para poder decir quién era
    bool linked() const { return phase_ == NetPhase::PLAYING && guest_.up; }
    uint32_t down_since() const { return guest_.at; }         // desde cuándo falta (si !linked())
    NetSide undo_asker(const Snapshot &s) const;              // quién espera permiso para deshacer
    NetSide undo_refused(const Snapshot &s) const;            // a quién le acaban de decir que no en esta posición
    bool offer_white() const { return hostWhite_; }          // color del anfitrión en la partida que se está ofreciendo
    bool fresh() const { return fresh_; }                     // quien entre empieza una nueva; si no, sigue la que hay
    bool wants_rematch(NetSide side, const Snapshot &s) const;

private:
    struct Peer { char key[NET_KEY_LEN] = "", name[NAME_LEN] = ""; uint32_t who = 0, at = 0; bool up = false; };
    struct Mark { NetSide side = NetSide::NONE; uint32_t match = 0; int ply = -1; };   // algo dicho en una posición concreta
    static bool at(const Mark &m, const Snapshot &s) { return m.side != NetSide::NONE && m.match == s.match && m.ply == s.plies; }
    uint32_t new_match();
    NetStep undo(const NetCmd &c, NetSide from, const Snapshot &s);

    Random random_;
    NetPhase phase_ = NetPhase::OFF;
    bool hostWhite_ = true;
    bool fresh_ = true;         // quien se siente empieza una partida nueva; si no, sigue la que hay
    Peer guest_, ask_;
    uint32_t deniedWho_ = 0, deniedAt_ = 0;
    bool denied_ = false;
    Mark undo_, refused_;       // petición pendiente, y la última rechazada (no se puede insistir en la misma posición)
    uint32_t rematch_ = 0;      // partida a la que se refieren los dos siguientes
    bool wants_[2] = {false, false};
    uint32_t rematched_ = 0;    // partida que ya tuvo su revancha
};
