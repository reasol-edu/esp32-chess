// Lo que habla la pantalla con un servidor edu-chess (https://github.com/reasol-edu/edu-chess): direcciones, HTTP y mensajes. Lógica
// pura: sin red. Las rutas están en internal/web/web.go de aquel proyecto; esta es la versión 1 de su API.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "net_game.h"

constexpr int SRV_API = 1;
constexpr int SRV_ID_LEN = 16, SRV_TOKEN_LEN = 64, SRV_HOST_LEN = 64, SRV_ADDR_LEN = 80, SRV_TITLE_LEN = 48;   // con el NUL

struct SrvAddr { char host[SRV_HOST_LEN] = ""; uint16_t port = 443; bool tls = true; };
// Entiende "ajedrez.example.org", "https://ajedrez.example.org:8443" y "192.168.1.20:8080". Sin cifrar, solo en la red de casa.
enum class AddrError : uint8_t { OK, EMPTY, BAD, PLAIN };   // PLAIN: pide ir sin cifrar por Internet
AddrError srv_addr_parse(const char *text, SrvAddr &out);
void srv_addr_text(const SrvAddr &a, char out[SRV_ADDR_LEN]);   // como la escribiría una persona

// ── HTTP ──
size_t http_request(char *out, size_t cap, const SrvAddr &a, const char *method, const char *path, const char *token, const char *body);   // longitud, o 0

// Va separando el cuerpo de una respuesta, llegue como llegue: con longitud, a trozos (chunked) o hasta que se cierre.
class HttpReader {
public:
    void reset() { *this = HttpReader(); }
    // Consume n bytes y copia a `out` los del cuerpo; devuelve cuántos. `out` tiene que tener sitio para n.
    size_t feed(const char *in, size_t n, char *out);
    bool head() const { return state_ > HEAD; }
    bool done() const { return state_ == DONE; }
    bool bad() const { return state_ == BAD; }
    bool keep() const { return keep_; }       // la conexión se puede volver a usar
    int status() const { return status_; }

private:
    enum State : uint8_t { HEAD, LENGTH, UNTIL_CLOSE, SIZE, CHUNK, CHUNK_END, TRAILER, DONE, BAD };
    void line();
    State state_ = HEAD;
    bool first_ = true, chunked_ = false, keep_ = true, sized_ = false;
    int status_ = 0;
    uint32_t left_ = 0;
    char ln_[128];
    size_t n_ = 0;
};

// Junta los mensajes en directo (SSE): llama a `on(ctx, nombre, datos)` con cada uno; nombre "" para los normales.
class SseReader {
public:
    SseReader(char *buf, size_t cap) : b_(buf), cap_(cap) {}
    void reset() { n_ = 0; skip_ = false; }
    void feed(const char *in, size_t n, void (*on)(void *ctx, const char *name, char *data, size_t len), void *ctx);

private:
    char *b_;
    size_t cap_, n_ = 0;
    bool skip_ = false;   // el mensaje no cabe: se tira entero
};

// ── Mensajes ──
struct SrvMe {
    int api = 0;
    bool setup = false, guests = false, known = false, guest = false, change = false;
    char name[NAME_LEN] = "", server[SRV_TITLE_LEN] = "";
};
bool srv_parse_me(const char *b, size_t n, SrvMe &out);

enum class RowKind : uint8_t { MINE, OPEN, LIVE, HELD };
struct SrvRow {
    char id[SRV_ID_LEN] = "", a[NAME_LEN] = "", b[NAME_LEN] = "";   // a: el rival (o quien la creó); en las de otros, blancas y negras
    RowKind kind = RowKind::OPEN;
    bool waiting = false, guest = false, turn = false, here = false, hold = false, code = false, see = false;
    int8_t color = -1;                                             // el que me toca: 0 blancas, 1 negras, -1 al azar
    uint8_t min = 0;
    uint16_t n = 0;
};
constexpr int SRV_ROWS_EACH = 12, SRV_ROWS = 4 * SRV_ROWS_EACH;
struct SrvList { int n = 0; SrvRow row[SRV_ROWS]; };
bool srv_parse_list(const char *b, size_t n, SrvList &out);

struct SrvGame {                   // lo que no cabe en Snapshot ni en NetView
    char id[SRV_ID_LEN] = "", next[SRV_ID_LEN] = "", code[8] = "";
    int v = 0;
    bool waiting = false, run = false;
    int8_t want = 0;               // esperando rival: 0 al azar, 1 blancas, 2 negras
    uint8_t minutes = 0;
};
// Como parse_player: la partida vista desde quien juega aquí. No se fía de nada: false si el mensaje no tiene sentido.
bool srv_parse_game(const char *b, size_t n, Snapshot &s, NetView &v, SrvGame &g);

struct SrvNew { uint8_t color = 0, minutes = 0, watch = 0; bool users = false, code = false; };   // color y watch, como en la API
size_t srv_new_json(const SrvNew &o, char *out, size_t cap);
size_t srv_cmd_json(NetOrder o, int v, const ce::Move &m, char *out, size_t cap);
size_t srv_name_json(const char *name, char *out, size_t cap);      // entrar como invitado
// Una cadena de un JSON sencillo ("id", "error", "code"…); false si no está o no cabe
bool srv_field(const char *b, size_t n, const char *key, char *out, size_t cap);
