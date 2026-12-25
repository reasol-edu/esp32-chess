#include "net_service.h"
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <mdns.h>
#include "version.h"
#include "esp32-hal-hosted.h"

static const char *NS = "config", *KEY = "s", *KEY_EXTRA = "x";
static const uint32_t CONNECT_MS = 20000;   // sin conseguirlo en este tiempo, se da por fallida
static const uint32_t RETRY_MS = 30000;     // y se vuelve a probar sola

static bool due(uint32_t t) { return (int32_t)(millis() - t) >= 0; }
static IPAddress addr(uint32_t v) { return IPAddress(v >> 24, v >> 16 & 255, v >> 8 & 255, v & 255); }
static uint32_t num(const IPAddress &a) { return (uint32_t)a[0] << 24 | a[1] << 16 | a[2] << 8 | a[3]; }

void NetService::begin(GameFeed *game) {
    game_ = game;
    web_.begin(game);
    upd_.begin(this);
    mu_ = xSemaphoreCreateMutex();
    reasons_ = xQueueCreate(8, sizeof(int));
    Preferences p;
    if (p.begin(NS, false)) {   // de escritura para crear el espacio la primera vez; sin ajustes, valores de fábrica
        uint8_t b[SETTINGS_BYTES];
        if (p.isKey(KEY)) settings_decode(b, p.getBytes(KEY, b, sizeof b), set_);
        uint8_t x[EXTRA_MAX];
        if (p.isKey(KEY_EXTRA)) extra_decode(x, p.getBytes(KEY_EXTRA, x, sizeof x), set_);
        p.end();
    }
    cur_ = set_;
    xTaskCreatePinnedToCore([](void *s) { ((NetService *)s)->run(); }, "net", 8192, this, 1, nullptr, 0);
}

Settings NetService::settings() { Lock l(mu_); return set_; }
void NetService::apply(const Settings &s) { Lock l(mu_); set_ = s; dirty_ = true; preview_ = 0; rev_ = rev_ + 1; }
bool NetService::changed(uint32_t &seen, Settings &out) {
    if (seen == rev_) return false;   // se pregunta en cada vuelta: sin cerrojo mientras no haya nada
    Lock l(mu_);
    seen = rev_;
    out = set_;
    if (preview_) out.bright = preview_;
    return true;
}
NetStatus NetService::net_status() { Lock l(mu_); return st_; }
int NetService::net_aps(NetAp *out, int max) {
    Lock l(mu_);
    int n = nAps_ < max ? nAps_ : max;
    memcpy(out, aps_, n * sizeof *out);
    return n;
}

bool NetService::radio_hold(bool on) {
    held_ = false;
    hold_ = on;
    for (int i = 0; on && !held_ && i < 100; i++) delay(100);
    return held_ == on;
}

SysInfo NetService::sys_info() {
    SysInfo i;
    { Lock l(mu_); strlcpy(i.radio, radioVer_, sizeof i.radio); }
    snprintf(i.chip, sizeof i.chip, "ESP32-P4 v%d.%d", (int)ESP.getChipRevision() / 100, (int)ESP.getChipRevision() % 100);
    i.ramFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    i.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    i.uptime = millis() / 1000;
    return i;
}

void NetService::store(const Settings &s) {
    uint8_t b[SETTINGS_BYTES], x[EXTRA_MAX];
    size_t n = settings_encode(s, b, sizeof b), m = extra_encode(s, x, sizeof x);
    Preferences p;   // la NVS no reescribe lo que no ha cambiado
    if (!p.begin(NS, false) || p.putBytes(KEY, b, n) != n || p.putBytes(KEY_EXTRA, x, m) != m) Serial.println("[net] no se pudieron guardar los ajustes");
    p.end();
}

void NetService::set_state(NetState st, NetFail f) {
    Lock l(mu_);
    st_.state = st;
    st_.fail = f;
    if (st != NetState::CONNECTED) st_.ip = 0;
}

// Se le pide al C6: WiFi.macAddress() da ceros hasta que el sistema procesa el arranque del WiFi
void NetService::read_mac() {
    uint8_t m[6] = {};
    if (esp_wifi_get_mac(WIFI_IF_STA, m) != ESP_OK || !(m[0] | m[1] | m[2] | m[3] | m[4] | m[5])) return;
    Lock l(mu_);
    snprintf(st_.mac, sizeof st_.mac, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

void NetService::radio_on() {
    if (!due(radioRetry_)) return;
    set_state(NetState::STARTING);
    static bool once = false;
    if (!once) {
        once = true;
        WiFi.persistent(false);
        WiFi.setAutoReconnect(false);   // los reintentos los lleva esta tarea
        WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t i) { int r = i.wifi_sta_disconnected.reason; xQueueSend(reasons_, &r, 0); },
                     ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    }
    WiFi.setHostname(cur_.host);
    if (!WiFi.mode(WIFI_STA)) {
        Serial.println("[net] el C6 no responde");
        set_state(NetState::NO_RADIO);
        radioRetry_ = millis() + RETRY_MS;
        return;
    }
    radio_ = true;
    awake_ = false;
    uint32_t a = 0, b = 0, c = 0;
    hostedGetSlaveVersion(&a, &b, &c);
    read_mac();
    {
        Lock l(mu_);
        snprintf(radioVer_, sizeof radioVer_, "%u.%u.%u", (unsigned)a, (unsigned)b, (unsigned)c);
    }
    Serial.printf("[net] WiFi encendido, C6 v%s, ram_libre=%u\n", radioVer_, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    if (cur_.ssid[0]) connect(); else set_state(NetState::IDLE);
}

void NetService::radio_off() {
    stop_mdns();
    if (scanning_) { WiFi.scanDelete(); scanning_ = false; }
    connecting_ = false;
    WiFi.mode(WIFI_OFF);
    radio_ = false;
    { Lock l(mu_); st_.scanning = false; nAps_ = 0; }
    set_state(NetState::OFF);
    Serial.println("[net] WiFi apagado");
}

// No se llama a WiFi.disconnect(): en el P4, antes de la primera conexión, puede colgar el driver (visto en deye-monitor).
// WiFi.begin() ya corta la conexión anterior si la hay.
void NetService::connect() {
    connecting_ = true;
    fails_ = 0;
    lastFail_ = NetFail::NONE;
    since_ = millis();
    nextTry_ = since_ + 1500;
    xQueueReset(reasons_);
    if (cur_.ipManual) WiFi.config(addr(cur_.ip), addr(cur_.gw), addr(cur_.mask), addr(cur_.dns));
    else WiFi.config(IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0));
    WiFi.begin(cur_.ssid, cur_.pass[0] ? cur_.pass : nullptr);
    set_state(NetState::CONNECTING);
}

void NetService::give_up(NetFail why) {
    connecting_ = false;
    nextTry_ = millis() + RETRY_MS;
    set_state(NetState::FAILED, why);
    Serial.printf("[net] sin conexion, causa=%d\n", (int)why);
}

void NetService::on_disconnected(int reason) {
    Serial.printf("[net] desconectado, motivo=%d a los %lu ms\n", reason, (unsigned long)(millis() - since_));
    if (!connecting_) return;
    NetFail f = net_fail(reason);
    if (f != NetFail::NONE) {
        lastFail_ = f;
        if (++fails_ >= (f == NetFail::PASSWORD ? 2 : 3) && f != NetFail::OTHER)   // cada intento con mala clave tarda unos 7 s
            { give_up(f); return; }
    }
    nextTry_ = millis() + 300;   // el C6 (2.3.2) descarta el primer intento con ASSOC_LEAVE: hay que repetirlo
}

void NetService::step_connection() {
    int reason;
    while (xQueueReceive(reasons_, &reason, 0) == pdTRUE) on_disconnected(reason);
    if (!cur_.ssid[0]) {
        if (WiFi.status() == WL_CONNECTED) esp_wifi_disconnect();   // se olvidó la red a medio conectar
        return;
    }
    bool up = WiFi.status() == WL_CONNECTED && num(WiFi.localIP()) != 0;
    NetState state = net_status().state;
    if (up && state != NetState::CONNECTED) {
        connecting_ = false;
        {
            Lock l(mu_);
            st_.ip = num(WiFi.localIP()); st_.mask = num(WiFi.subnetMask()); st_.gw = num(WiFi.gatewayIP()); st_.dns = num(WiFi.dnsIP());
            st_.state = NetState::CONNECTED;
            st_.fail = NetFail::NONE;
        }
        rssiAt_ = 0;
        if (!net_status().mac[0]) read_mac();
        Serial.printf("[net] conectado en %lu ms, ram_libre=%u\n", (unsigned long)(millis() - since_), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    } else if (!up && state == NetState::CONNECTED) {
        connect();   // se perdió la red
    } else if (!up && connecting_) {
        if (millis() - since_ > CONNECT_MS) give_up(lastFail_ == NetFail::NONE ? NetFail::OTHER : lastFail_);
        else if (due(nextTry_) && !scanReq_) { nextTry_ = millis() + 8000; esp_wifi_connect(); }
    } else if (!up && state == NetState::FAILED && due(nextTry_) && !scanning_ && !scanReq_) {
        connect();
    }
    if (up && due(rssiAt_)) {
        rssiAt_ = millis() + 2000;
        int r = WiFi.RSSI();
        Lock l(mu_);
        st_.rssi = r;
    }
}

// Buscar y conectar se estorban (una orden cancela la otra): mientras se busca no se reintenta la conexión, y al revés, si el driver
// está ocupado conectando, la búsqueda se repite hasta que la acepte.
void NetService::step_scan() {
    if (scanReq_ && !scanning_) {
        if (!scanSince_) { scanSince_ = millis(); scanTry_ = scanSince_; Lock l(mu_); st_.scanning = true; }
        if (!due(scanTry_)) return;
        scanTry_ = millis() + 500;
        if (WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING) { scanning_ = true; scanReq_ = false; return; }
        if (millis() - scanSince_ < 15000) return;
        scanReq_ = false;
    } else if (!scanning_) return;
    int n = scanning_ ? WiFi.scanComplete() : 0;
    if (n == WIFI_SCAN_RUNNING && millis() - scanSince_ < 25000) return;
    {
        Lock l(mu_);
        nAps_ = 0;
        for (int i = 0; i < n; i++) net_ap_add(aps_, nAps_, WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
        st_.scanning = false;
        st_.scanSeq++;
    }
    WiFi.scanDelete();
    scanning_ = false;
    scanSince_ = 0;
    if (connecting_) connect();   // la búsqueda interrumpió el intento: desde el principio
}

void NetService::step_mdns() {
    bool want = net_status().state == NetState::CONNECTED;
    if (want == mdns_) return;
    if (want) {
        if (!MDNS.begin(cur_.host)) return;
        mdns_ = true;
        if (cur_.webOn || cur_.playOn) MDNS.addService("http", "tcp", 80);
        if (cur_.playOn) {   // así lo encuentran las otras pantallas
            char api[8];
            snprintf(api, sizeof api, "%d", NET_API_VERSION);
            MDNS.addService("ajedrez", "tcp", 80);
            MDNS.addServiceTxt("ajedrez", "tcp", "api", (const char *)api);
        }
    } else stop_mdns();
}

void NetService::stop_mdns() {
    if (search_) {   // hay que esperar a que acabe para poder borrarla
        mdns_result_t *r = nullptr;
        mdns_query_async_get_results(search_, 3000, &r, nullptr);
        mdns_query_results_free(r);
        mdns_query_async_delete(search_);
        search_ = nullptr;
    }
    if (mdns_) MDNS.end();
    mdns_ = false;
}

// Mientras alguien busca partidas en la pantalla, se pregunta cada poco qué otros ajedreces hay en la red
void NetService::step_find() {
    if (search_) {
        mdns_result_t *r = nullptr;
        if (!mdns_query_async_get_results(search_, 0, &r, nullptr)) return;
        const uint32_t own = net_status().ip;
        for (mdns_result_t *k = r; k; k = k->next)
            for (mdns_ip_addr_t *a = k->addr; a; a = a->next)
                if (a->addr.type == ESP_IPADDR_TYPE_V4) { uint32_t ip = ntohl(a->addr.u_addr.ip4.addr); if (ip && ip != own) game_->found(ip, k->port); }
        mdns_query_results_free(r);
        mdns_query_async_delete(search_);
        search_ = nullptr;
        searchAt_ = millis() + 1500;
    } else if (mdns_ && game_->finding() && due(searchAt_)) {
        search_ = mdns_query_async_new(nullptr, "_ajedrez", "_tcp", MDNS_TYPE_PTR, 1500, FOUND_MAX, nullptr);
    }
}

void NetService::run() {
    for (;; delay(50)) {
        if (resetReq_) {
            Preferences p;
            if (p.begin(NS, false)) { p.clear(); p.end(); }
            if (p.begin("srv", false)) { p.clear(); p.end(); }   // el servidor de Internet y su clave (game_service.cpp)
            if (resetReq_ == 2) {
                if (p.begin("chess", false)) { p.clear(); p.end(); }   // partidas, guardado automático y nombres
                Serial.println("[net] valores de fábrica: reinicio");
                delay(300);
                ESP.restart();
            }
            resetReq_ = 0;
            upd_.forget();
            Lock l(mu_);
            set_ = Settings();
            preview_ = 0;
            rev_ = rev_ + 1;
            dirty_ = false;
            nAps_ = 0;
        }
        Settings s;
        bool save;
        { Lock l(mu_); s = set_; save = dirty_; dirty_ = false; }
        if (save) store(s);
        bool net = strcmp(s.ssid, cur_.ssid) || strcmp(s.pass, cur_.pass) || s.ipManual != cur_.ipManual ||
                   (s.ipManual && (s.ip != cur_.ip || s.mask != cur_.mask || s.gw != cur_.gw || s.dns != cur_.dns));
        bool host = strcmp(s.host, cur_.host) || s.webOn != cur_.webOn || s.playOn != cur_.playOn;   // también cambia lo que se anuncia
        cur_ = s;
        if (!cur_.wifiOn || hold_) {
            scanReq_ = false;
            scanSince_ = 0;
            web_.want(false, false, cur_.webCode);
            if (radio_) radio_off();
            else if (net_status().state != NetState::OFF) set_state(NetState::OFF);
            radioRetry_ = millis();
            upd_.auto_check(false, false);
            held_ = hold_ && !web_.up();
            continue;
        }
        if (!radio_) { radio_on(); continue; }
        if (host) stop_mdns();
        if (net) {
            if (cur_.ssid[0]) connect();
            else {   // red olvidada
                connecting_ = false;
                if (net_status().state == NetState::CONNECTED) esp_wifi_disconnect();
                set_state(NetState::IDLE);
            }
        }
        step_connection();
        step_scan();
        step_mdns();
        step_find();
        const bool web = cur_.webOn || cur_.playOn;
        if (web != awake_) {   // sin el ahorro de energía del WiFi la página responde en 20 ms en vez de en 95
            awake_ = web;
            WiFi.setSleep(!awake_);
        }
        upd_.auto_check(cur_.updNotify, net_status().state == NetState::CONNECTED);
        const bool can = net_status().state == NetState::CONNECTED && !upd_.installing();
        web_.want(can && cur_.webOn, can && cur_.playOn, cur_.webCode);
    }
}
