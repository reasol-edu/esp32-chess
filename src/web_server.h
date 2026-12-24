// Página para seguir la partida desde un navegador. Solo lectura: no hay ninguna orden que cambie el juego.
//   GET /            página (una sola petición, comprimida y con ETag)
//   GET /api/moves   lista de jugadas
//   GET /api/events  estado por SSE: un mensaje completo (~250 bytes) cada vez que algo cambia, y un latido cada 10 s
// Con código, las dos rutas de /api piden ?k=1234.
#pragma once
#include <Arduino.h>
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "game_view.h"
#include "pin_lock.h"

// De dónde sale la partida (lo implementa GameService)
struct GameFeed {
    virtual ~GameFeed() {}
    virtual bool view(uint32_t &seen, GameView &out) = 0;             // copia la partida si es más nueva que `seen`; no toca el reloj
    virtual void clock(ClockState &c, bool &running) = 0;
};

class WebServer {
public:
    static constexpr int MAX_VIEWERS = 6;
    void begin(GameFeed *feed);
    void want(bool on, const char *code);   // se puede llamar cuantas veces se quiera; lo aplica la tarea
    bool up() const { return up_; }
    int viewers() const { return count_; }

private:
    struct Viewer { httpd_req_t *req = nullptr; char id[12] = ""; };
    void run();
    bool start();
    void stop();
    void accept();
    void refresh();
    bool send(Viewer &v, const char *s, size_t n);
    void send_all(const char *s, size_t n);
    void drop(Viewer &v);
    bool allowed(httpd_req_t *r);
    static esp_err_t on_page(httpd_req_t *r);
    static esp_err_t on_moves(httpd_req_t *r);
    static esp_err_t on_events(httpd_req_t *r);

    GameFeed *feed_ = nullptr;
    httpd_handle_t srv_ = nullptr;
    QueueHandle_t new_ = nullptr;           // espectadores recién llegados, de la tarea del servidor a la nuestra
    SemaphoreHandle_t mu_ = nullptr;        // protege want_, code_, codeSeq_ y lock_
    bool want_ = false;
    char code_[5] = "";
    uint32_t codeSeq_ = 0, codeSeen_ = 0;
    PinLock lock_ = {};
    volatile bool up_ = false, accepting_ = false;
    volatile int count_ = 0;
    // Solo de la tarea
    Viewer v_[MAX_VIEWERS];
    GameView *view_ = nullptr, *movesView_ = nullptr;   // en PSRAM; el segundo es de la tarea del servidor
    uint32_t seen_ = 0, clockAt_ = 0, beatAt_ = 0;
    char msg_[STATE_MAX + 16];
    size_t msgLen_ = 0;
};
