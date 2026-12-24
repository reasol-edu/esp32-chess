// Actualización desde las releases de GitHub, siempre a petición de una persona. Garantías:
//  - TLS con las raíces de src/update/fw_ca.h, y SHA-256 contra el que publica la API;
//  - la imagen se descarga entera a PSRAM y se comprueba (tamaño, huella, placa y modelo de datos) antes de tocar la flash;
//  - no se puede pasar a una versión que no sepa leer los datos guardados (DATA_MODEL_VERSION): ni sale como instalable, ni se
//    acepta aunque se descargue;
//  - se escribe en la partición que no se usa, con el WiFi apagado (escribir mientras llega tráfico cuelga el SDIO del C6);
//  - si la versión nueva no llega a arrancar bien, el cargador vuelve sola a la anterior (updater_confirm_boot).
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "config_host.h"
#include "fw_logic.h"

struct RadioControl {                    // lo implementa NetService
    virtual ~RadioControl() {}
    virtual bool radio_hold(bool on) = 0;   // apaga el WiFi (o lo devuelve a su estado); espera a que esté hecho
};

class Updater {
public:
    void begin(RadioControl *r);
    bool check();                        // en segundo plano; false si ya hay algo en marcha
    bool install(const char *tag);
    UpdStatus status();
    bool installing();
    void auto_check(bool enabled, bool online);   // aviso diario; llamar a menudo desde la tarea de red
    void forget();                       // valores de fábrica

private:
    void do_check();
    void do_install();
    bool fetch_list(FwReleaseList &out);
    void fail(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
    void set(UpdState s);
    bool spawn(void (Updater::*job)(), const char *name);
    void remember(const char *newest);

    RadioControl *radio_ = nullptr;
    SemaphoreHandle_t mu_ = nullptr;     // protege st_ y list_
    UpdStatus st_;
    FwReleaseList *list_ = nullptr;      // PSRAM
    FwRelease *target_ = nullptr;
    volatile bool busy_ = false;
    void (Updater::*job_)() = nullptr;
    struct Memo { uint32_t when = 0; char tag[24] = ""; } memo_;   // última consulta y versión que se vio (NVS)
    uint32_t autoAt_ = 0;
    int model_ = 0;                      // versión de los datos que hay guardados en el aparato
};

// Da por buena la versión recién instalada cuando lleva un rato funcionando. Llamar en cada vuelta de loop().
void updater_confirm_boot();
