// Red y ajustes: tarea propia en el núcleo 0. El ESP32-P4 no tiene WiFi; lo pone un ESP32-C6 por SDIO (ESP-Hosted), y encenderlo
// tarda unos 2 s, así que nada de esto puede ir en el hilo de LVGL.
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "config_host.h"
#include "net_guest.h"
#include "updater.h"
#include "web_server.h"

class NetService : public ConfigHost, private RadioControl {
public:
    void begin(GameFeed *game);
    Settings settings() override;
    void apply(const Settings &s) override;
    void preview_bright(int pct) override { Lock l(mu_); preview_ = (uint8_t)pct; rev_ = rev_ + 1; }
    // Para lo que no es de la red (pantalla y dificultad): true si algo ha cambiado desde `seen`
    bool changed(uint32_t &seen, Settings &out);
    NetStatus net_status() override;
    void net_scan() override { scanReq_ = true; }
    int net_aps(NetAp *out, int max) override;
    void factory_reset(bool everything) override { resetReq_ = everything ? 2 : 1; }
    WebStatus web_status() override { WebStatus w; w.up = web_.up(); w.viewers = web_.viewers(); w.playing = web_.playing() || game_->away(); return w; }
    UpdStatus upd_status() override { return upd_.status(); }
    void upd_check() override { upd_.check(); }
    void upd_install(const char *tag) override { upd_.install(tag); }
    SysInfo sys_info() override;

private:
    bool radio_hold(bool on) override;
    void run();
    void store(const Settings &s);
    void read_mac();
    void radio_on();
    void radio_off();
    void connect();
    void give_up(NetFail why);
    void on_disconnected(int reason);
    void step_connection();
    void step_scan();
    void step_mdns();
    void step_find();
    void stop_mdns();
    void set_state(NetState st, NetFail f = NetFail::NONE);
    struct Lock { SemaphoreHandle_t m; Lock(SemaphoreHandle_t x) : m(x) { xSemaphoreTake(m, portMAX_DELAY); } ~Lock() { xSemaphoreGive(m); } };

    SemaphoreHandle_t mu_ = nullptr;
    // Compartido (protegido por mu_)
    Settings set_;
    NetStatus st_;
    NetAp aps_[NET_MAX_APS];
    int nAps_ = 0;
    char radioVer_[16] = "";
    bool dirty_ = false;
    uint8_t preview_ = 0;                // brillo de prueba; 0 = el guardado
    volatile uint32_t rev_ = 1;          // cambia con set_ y preview_
    volatile bool scanReq_ = false;
    volatile uint8_t resetReq_ = 0;
    // Solo de la tarea
    Settings cur_;                       // lo aplicado
    bool radio_ = false, connecting_ = false, scanning_ = false, mdns_ = false, awake_ = false;
    uint32_t radioRetry_ = 0, since_ = 0, nextTry_ = 0, rssiAt_ = 0, scanSince_ = 0, scanTry_ = 0;
    int fails_ = 0;
    GameFeed *game_ = nullptr;
    struct mdns_search_once_s *search_ = nullptr;
    uint32_t searchAt_ = 0;
    NetFail lastFail_ = NetFail::NONE;
    WebServer web_;
    Updater upd_;
    volatile bool hold_ = false, held_ = false;   // WiFi apagado mientras se escribe el firmware
    QueueHandle_t reasons_ = nullptr;    // motivos de desconexión, desde la tarea de eventos del WiFi
};
