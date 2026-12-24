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

class GameService : public GameHost, public GameFeed {
public:
    void begin();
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
    void clock(ClockState &c, bool &running) override;   // para la UI y para los espectadores
    void pause_clock(bool on) override { pause_ = on; }

private:
    enum Type : uint8_t { NEW, MOVE, UNDO, HINT, CONFIRM, SAVE, LOAD, DELETE_, RESIGN, RESUME };
    struct Cmd { Type type; bool white; ce::Move move; int slot; NewGameOpts opts; };
    static void taskEntry(void *self) { ((GameService *)self)->run(); }
    void run();
    void post(const Cmd &c);
    void publish();
    void thinkIfNeeded();
    void autosave();
    bool tick();
    void share_clock();
    volatile bool pause_ = false;
    ClockState clock_;   // copia del reloj para quien pregunte (protegida por mu_)
    bool clockRunning_ = false;
    ce::Move *moves_ = nullptr;   // jugadas del último snapshot, para los espectadores (PSRAM, protegido por mu_)
    GameCore core_;
    NvsSaveStore nvs_;
    Snapshot pub_;
    uint32_t pubSeq_ = 0, seenSeq_ = 0;
    QueueHandle_t q_ = nullptr;
    SemaphoreHandle_t mu_ = nullptr;
};
