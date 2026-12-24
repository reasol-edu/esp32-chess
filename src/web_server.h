// Página para seguir la partida desde un navegador o, si se permite, jugarla contra quien está ante la pantalla.
//   GET /            página (una sola petición, comprimida y con ETag)
//   GET /api/moves   lista de jugadas
//   GET /api/events  estado por SSE: un mensaje completo (~250 bytes) cada vez que algo cambia, y un latido cada 10 s
// Con código, esas dos rutas de /api piden ?k=1234. Para jugar (mensajes en net_proto.h):
//   GET /api/hello, POST /api/join, POST /api/cmd y GET /api/events?p=clave
// Quien juega tiene su sitio reservado aparte de los espectadores, y no necesita el código: decide el anfitrión.
#pragma once
#include <Arduino.h>
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "game_view.h"
#include "net_proto.h"
#include "pin_lock.h"

// De dónde sale la partida (lo implementa GameService). Siempre la de este aparato, aunque se esté jugando en otro.
struct GameFeed {
    virtual ~GameFeed() {}
    virtual bool view(uint32_t &seen, GameView &out) = 0;             // copia la partida si es más nueva que `seen`; no toca el reloj
    virtual void own_clock(ClockState &c, bool &running) = 0;
    // Quien juega por red. `key` es la clave que recibió al pedir sitio.
    virtual NetView own_net() = 0;
    virtual NetReply net_join(const char *name, uint32_t who, char key[NET_KEY_LEN]) = 0;
    virtual void net_cancel(const char *key) = 0;
    virtual NetSeat net_seat(const char *key) = 0;
    virtual void net_heard() = 0;          // quien juega ha dado señales de vida
    virtual void net_link(const char *key, bool up) = 0;
    virtual bool net_command(const char *key, const NetCmd &c, NetReply &r) = 0;   // espera a que se haga; false si no hay respuesta a tiempo
    // Buscar otras pantallas: la red dice dónde están
    virtual bool finding() = 0;
    virtual void found(uint32_t ip, uint16_t port) = 0;
    virtual bool away() = 0;               // se está jugando en otra
};

class WebServer {
public:
    static constexpr int MAX_VIEWERS = 6, MAX_PLAYERS = 2;   // de los segundos, uno juega y otro pide sitio
    void begin(GameFeed *feed);
    void want(bool live, bool play, const char *code);   // se puede llamar cuantas veces se quiera; lo aplica la tarea
    bool up() const { return up_; }
    int viewers() const { return count_; }
    bool playing() const { return playing_; }   // hay una partida en red en marcha

private:
    struct Viewer { httpd_req_t *req = nullptr; char id[12] = "", key[NET_KEY_LEN] = ""; uint32_t since = 0; NetSeat seat = NetSeat::NONE; };
    void run();
    bool start();
    void stop();
    void accept();
    void refresh();
    bool send(Viewer &v, const char *s, size_t n);
    void send_all(const char *s, size_t n);
    void drop(Viewer &v);
    void drop_all(Viewer *v, int n);
    void accept_player(Viewer &n);
    void push(Viewer &v);
    void close_player(Viewer &v, const char *bye);
    bool gone(Viewer &v);
    bool allowed(httpd_req_t *r);
    static bool read_post(httpd_req_t *r, char *body, size_t &len, esp_err_t &end);
    static esp_err_t on_hello(httpd_req_t *r);
    static esp_err_t on_join(httpd_req_t *r);
    static esp_err_t on_cmd(httpd_req_t *r);
    static esp_err_t on_page(httpd_req_t *r);
    static esp_err_t on_moves(httpd_req_t *r);
    static esp_err_t on_events(httpd_req_t *r);

    GameFeed *feed_ = nullptr;
    httpd_handle_t srv_ = nullptr;
    QueueHandle_t new_ = nullptr;           // espectadores recién llegados, de la tarea del servidor a la nuestra
    SemaphoreHandle_t mu_ = nullptr;        // protege want_, live_, code_, codeSeq_ y lock_
    bool want_ = false, live_ = false;
    volatile bool play_ = false;
    char code_[5] = "";
    uint32_t codeSeq_ = 0, codeSeen_ = 0;
    PinLock lock_ = {};
    volatile bool up_ = false, accepting_ = false, playing_ = false;
    volatile int count_ = 0;
    volatile uint32_t heard_[3] = {0, 0, 0};   // última orden de cada tipo de sitio (NetSeat)
    // Solo de la tarea
    Viewer v_[MAX_VIEWERS], player_[MAX_PLAYERS];
    char *playMsg_ = nullptr;              // PLAYER_MAX, en PSRAM
    size_t playLen_ = 0;
    GameView *view_ = nullptr, *movesView_ = nullptr;   // en PSRAM; el segundo es de la tarea del servidor
    uint32_t seen_ = 0, clockAt_ = 0, beatAt_ = 0;
    char msg_[STATE_MAX + 16];
    size_t msgLen_ = 0;
};
