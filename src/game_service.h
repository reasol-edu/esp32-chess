// Tarea del motor (núcleo 1): ejecuta las órdenes de la UI sobre GameCore y publica snapshots.
// El hilo de LVGL nunca toca el motor; solo llama a post_* y poll().
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "ui_game.h"
#include "save_store_nvs.h"
#include "web_server.h"
#include "net_clock.h"
#include "srv_client.h"

class GameService : public GameHost, public GameFeed, public OnlineHost {
public:
    GameService();
    void begin();
    void tune(const Tuning &t) { Lock l(mu_); tuning_ = t; }   // límites de los niveles altos: desde la siguiente jugada
    void post_new(const NewGameOpts &o) override;
    void post_human_move(const ce::Move &m) override;
    void post_undo() override;
    void post_hint() override;
    void post_confirm() override;
    void post_resign(bool white) override;
    void post_save(int slot) override;
    void post_load(int slot) override;
    void post_delete(int slot) override;
    void post_resume() override;
    void stop_search() override { core_.stopSearch(); }
    bool poll(Snapshot &out) override;
    bool view(uint32_t &seen, GameView &out) override;
    void clock(ClockState &c, bool &running) override;
    void own_clock(ClockState &c, bool &running) override;
    void pause_clock(bool on) override { pause_ = on; }
    void net_open(const NewGameOpts &o) override;
    void net_wait() override;
    void net_close() override;
    void net_answer(bool yes) override;
    void net_order(NetOrder o) override;
    NetView net() override;
    NetView own_net() override;
    void find_games(bool on) override;
    int found_games(FoundGame *out, int max) override { return guest_->games(out, max); }
    void find_add(uint32_t ip) override { guest_->add(ip, true); }
    void guest_join(uint32_t ip, uint16_t port, const char *name) override;
    void guest_leave() override { if (srv_->board()) srv_->leave(); else guest_->leave(); }
    GuestView guest() override { return srv_->board() ? srv_->guest() : guest_->view(); }
    bool finding() override { return guest_->finding(); }
    void found(uint32_t ip, uint16_t port) override { guest_->add(ip, false, port); }
    bool away() override { return guest_->board() || srv_->board(); }
    // Jugar por Internet
    void address(char out[SRV_ADDR_LEN]) override;
    AddrError set_address(const char *text) override;
    void online(bool on) override;
    SrvView online_view() override;
    bool online_list(uint32_t &seen, SrvList &out) override { return srv_->list(seen, out); }
    void enter_guest(const char *name) override { srv_->enter_guest(name); }
    void pair() override { srv_->pair(); }
    void back() override { srv_->back(); }
    void logout() override { srv_->logout(); }
    void create(const SrvNew &o) override { srv_->create(o); }
    void join(const char *id) override { srv_->join(id); }
    void join_code(const char *code) override { srv_->join_code(code); }
    void open_game(const char *id) override { srv_->open_game(id); }
    NetReply net_join(const char *name, uint32_t who, char key[NET_KEY_LEN]) override;
    void net_cancel(const char *key) override;
    NetSeat net_seat(const char *key) override;
    void net_heard() override { heard_ = millis(); }
    void net_link(const char *key, bool up) override;
    bool net_command(const char *key, const NetCmd &c, NetReply &r) override;

private:
    enum Type : uint8_t { NEW, MOVE, UNDO, HINT, CONFIRM, SAVE, LOAD, DELETE_, RESIGN, RESUME, NET_OPEN, NET_WAIT, NET_CLOSE, NET_ANSWER, NET_ORDER, NET_GUEST };
    struct Cmd { Type type; bool white; ce::Move move; int slot; NewGameOpts opts; NetCmd net; uint32_t ticket; };
    static void taskEntry(void *self) { ((GameService *)self)->run(); }
    void run();
    void post(const Cmd &c);
    void publish();
    void thinkIfNeeded();
    void autosave();
    bool tick();
    void share_clock();
    void guest_task();
    NetGuest *guest_ = nullptr;            // en PSRAM; su tarea no arranca hasta que se busca o se entra en otra pantalla
    SrvClient *srv_ = nullptr;             // lo mismo, para el servidor de Internet
    bool guestTask_ = false, srvTask_ = false;   // solo del hilo de la UI
    int wasAway_ = 0;                      // de quién era lo último que se enseñó: 0 de aquí, 1 de otra pantalla, 2 del servidor
    uint32_t guestSeen_ = 0;
    void away_order(NetOrder o, const ce::Move &m = {0, 0, 0}) { if (srv_->board()) srv_->order(o, m); else guest_->order(o, m); }
    void net_step(const NetStep &st);
    NetReply net_do(NetSide from, const NetCmd &c);
    NetReply host_order(NetOrder o, const ce::Move &m = {0, 0, 0});
    void net_loaded();
    struct Lock { SemaphoreHandle_t m; Lock(SemaphoreHandle_t x) : m(x) { xSemaphoreTake(m, portMAX_DELAY); } ~Lock() { xSemaphoreGive(m); } };
    NetClock netClock_;
    volatile uint32_t heard_ = 0;          // última señal del invitado
    NetSession session_;                   // protegida por mu_; las órdenes de la partida, solo desde la tarea del motor
    NewGameOpts offer_;                    // lo que se ofrece al abrirla (protegido por mu_)
    uint32_t netRev_ = 0;                  // cambia con ella
    // Respuesta a la última orden del invitado: la pide la tarea del servidor, de una en una
    uint32_t ticket_ = 0, answered_ = 0;
    NetReply reply_ = NetReply::OK;
    SemaphoreHandle_t done_ = nullptr;
    volatile bool pause_ = false;
    ClockState clock_;   // copia del reloj para quien pregunte (protegida por mu_)
    bool clockRunning_ = false;
    ce::Move *moves_ = nullptr;   // jugadas del último snapshot, para los espectadores (PSRAM, protegido por mu_)
    Tuning tuning_;               // protegido por mu_
    GameCore core_;
    NvsSaveStore nvs_;
    Snapshot pub_;
    uint32_t pubSeq_ = 0, seenSeq_ = 0;
    QueueHandle_t q_ = nullptr;
    SemaphoreHandle_t mu_ = nullptr;
};
