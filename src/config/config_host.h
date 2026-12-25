// Puente entre las pantallas de configuración y el aparato. Lo implementa NetService (tarea propia); en el simulador, uno de mentira.
// Ninguna llamada bloquea: la red trabaja aparte y las pantallas consultan el estado.
#pragma once
#include "settings.h"

enum class NetState : uint8_t { OFF, STARTING, IDLE, CONNECTING, CONNECTED, FAILED, NO_RADIO };
enum class NetFail : uint8_t { NONE, PASSWORD, NOT_FOUND, OTHER };

// Motivo de desconexión del WiFi (wifi_err_reason_t) en algo que se pueda explicar. ASSOC_LEAVE no es un fallo.
constexpr int REASON_ASSOC_LEAVE = 8;
inline NetFail net_fail(int reason) {
    switch (reason) {
        case REASON_ASSOC_LEAVE: return NetFail::NONE;
        case 2: case 14: case 15: case 202: case 204: return NetFail::PASSWORD;   // AUTH_EXPIRE, MIC, 4WAY_TIMEOUT, AUTH_FAIL, HANDSHAKE
        case 201: case 210: case 211: case 212: return NetFail::NOT_FOUND;        // NO_AP_FOUND y variantes
        default: return NetFail::OTHER;
    }
}

struct NetAp { char ssid[SSID_LEN]; int8_t rssi; bool secure; };
constexpr int NET_MAX_APS = 20;
// Añade una red a la lista: sin ocultas ni repetidas (se queda la señal mejor), de más a menos señal.
void net_ap_add(NetAp *list, int &n, const char *ssid, int rssi, bool secure);

struct NetStatus {
    NetState state = NetState::OFF;
    NetFail fail = NetFail::NONE;
    uint32_t ip = 0, mask = 0, gw = 0, dns = 0;
    int rssi = 0;
    char mac[18] = "";
    bool scanning = false;
    uint32_t scanSeq = 0;      // cambia al terminar cada búsqueda
};

enum class UpdState : uint8_t { IDLE, CHECKING, READY, DOWNLOADING, WRITING, DONE, FAILED };
constexpr int UPD_MAX = 6;
struct UpdRelease {
    char tag[24];
    bool prerelease;
    int8_t cmp;        // frente a la instalada: -1 anterior, 0 la misma, 1 más nueva
    bool blocked;      // no sabría leer los datos que hay guardados: no se puede instalar
};
struct UpdStatus {
    UpdState state = UpdState::IDLE;
    char error[96] = "";
    char newest[24] = "";          // versión estable más nueva que la instalada, si la hay ("" = al día o sin mirar)
    char target[24] = "";          // la que se está instalando
    uint32_t done = 0, size = 0;
    int n = 0;
    UpdRelease rel[UPD_MAX];       // de la más nueva a la más antigua
};

struct WebStatus { bool up = false; int viewers = 0; bool playing = false; };   // playing: hay una partida en red en marcha

struct SysInfo { char radio[16] = ""; char chip[24] = ""; uint32_t ramFree = 0, psramFree = 0, uptime = 0; };

struct ConfigHost {
    virtual ~ConfigHost() {}
    virtual Settings settings() = 0;
    virtual void apply(const Settings &s) = 0;       // guarda y aplica
    virtual void preview_bright(int pct) = 0;        // sin guardar, mientras se mueve el dedo; apply() lo anula
    virtual NetStatus net_status() = 0;
    virtual void net_scan() = 0;
    virtual int net_aps(NetAp *out, int max) = 0;
    virtual void factory_reset(bool everything) = 0; // false: solo ajustes; true: también partidas y nombres, y reinicia
    virtual WebStatus web_status() = 0;
    virtual UpdStatus upd_status() = 0;
    virtual void upd_check() = 0;
    virtual void upd_install(const char *tag) = 0;   // si todo va bien, acaba reiniciando
    virtual SysInfo sys_info() = 0;
};
