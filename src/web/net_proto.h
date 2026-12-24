// Mensajes de la API para jugar en red (JSON). Lógica pura. Cualquier cambio aquí obliga a subir NET_API_VERSION (include/version.h).
//   GET  /api/hello          qué ofrece este aparato (hello_json)
//   POST /api/join           {"api":1,"name":"Luis"}  ->  {"r":"ok","key":"..."}
//   GET  /api/events?p=key   por SSE: event:ask mientras el anfitrión no contesta, y luego la partida (player_json)
//   POST /api/cmd            {"key":"...","do":"move","id":<partida>,"n":<jugadas hechas>,"m":"e2e4"}  ->  {"r":"ok"}
#pragma once
#include <stddef.h>
#include "game_view.h"

constexpr size_t HELLO_MAX = 320, BODY_MAX = 256, REPLY_MAX = 80;
constexpr size_t PLAYER_MAX = STATE_MAX + 800;     // con cualquier posición legal cabe

struct HelloInfo {
    bool live = false, code = false;   // se puede mirar, y si pide código
    bool play = false;                 // «Jugar en red» está encendido
};
size_t hello_json(const HelloInfo &h, const NetView &n, char *out, size_t cap);

// Lo que ve quien juega: el estado de siempre más "p" (su color, la partida, sus jugadas legales y lo que hay pendiente)
size_t player_json(const GameView &v, char *out, size_t cap);

size_t reply_json(NetReply r, const char *key, char *out, size_t cap);     // key puede ser nullptr
size_t reply_api_json(char *out, size_t cap);                              // «no hablamos la misma versión»

struct JoinMsg { int api = 0; char name[NAME_LEN] = ""; };
bool parse_join(const char *body, size_t len, JoinMsg &out);

enum class NetVerb : uint8_t { ORDER, CANCEL, PING };   // jugar algo, dejar de pedir sitio, sigo aquí
struct CmdMsg { char key[NET_KEY_LEN] = ""; NetVerb verb = NetVerb::PING; NetCmd cmd; };
bool parse_cmd(const char *body, size_t len, CmdMsg &out);

// ── El otro lado: una pantalla que juega en otra ──
struct HelloMsg { int api = 0; bool play = false, asking = false, fresh = true, hostWhite = true; int net = 0, minutes = 0; char host[NAME_LEN] = "", guest[NAME_LEN] = ""; };
bool parse_hello(const char *body, size_t len, HelloMsg &out);          // con otra versión de la API solo se rellena `api`
size_t join_json(const char *name, char *out, size_t cap);
size_t cmd_json(const char *key, NetVerb verb, const NetCmd &c, char *out, size_t cap);
struct ReplyMsg { NetReply r = NetReply::CLOSED; int api = 0; char key[NET_KEY_LEN] = ""; };   // api: la del otro, si no es la nuestra
bool parse_reply(const char *body, size_t len, ReplyMsg &out);
// Un player_json convertido en lo que enseña la pantalla, visto desde quien juega aquí: s.humanWhite es su color, y en `v` HOST es
// este lado y GUEST el otro. El reloj va en s.clock. No se fía de nada: false si el mensaje no tiene sentido.
bool parse_player(const char *body, size_t len, Snapshot &s, NetView &v, bool &clockRunning);

// Contra páginas ajenas que usen el navegador de casa para mandar órdenes: el aparato solo atiende por su IP o un nombre local, y si la
// petición dice de qué página viene, tiene que ser la suya.
bool host_is_local(const char *host);
bool origin_ok(const char *origin, const char *host);
