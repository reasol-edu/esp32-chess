#include "updater.h"
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <lwip/tcp.h>
#include <mbedtls/sha256.h>
#include <memory>
#include <new>
#include <time.h>
#include "fw_ca.h"
#include "fw_marker.h"
#include "version.h"

#ifdef PANEL_JC1060P470_V1
#define FW_BOARD "jc1060p470_v1"
static const char *const ASSET_SUFFIX = "-placa-original";
#else
#define FW_BOARD "jc1060p470"
static const char *const ASSET_SUFFIX = "";
#endif
#define STR2(x) #x
#define STR(x) STR2(x)
static const char MARK[] __attribute__((used)) = FW_MARK_PREFIX FW_BOARD ":" STR(DATA_MODEL_VERSION);

static const char *const RELEASES_URL = "https://api.github.com/repos/" FW_REPO "/releases?per_page=10";
static const char *const NS = "config", *const KEY = "upd";
static const char *const DATA_NS = "chess", *const MODEL_KEY = "model";
static const uint32_t DAY_S = 86400, TIME_OK = 1760000000;   // un reloj anterior a octubre de 2025 no está en hora
static const uint32_t CONFIRM_MS = 15000;

static uint32_t free_ram() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL); }

struct Lock { SemaphoreHandle_t m; Lock(SemaphoreHandle_t x) : m(x) { xSemaphoreTake(m, portMAX_DELAY); } ~Lock() { xSemaphoreGive(m); } };

void Updater::begin(RadioControl *r) {
    radio_ = r;
    mu_ = xSemaphoreCreateMutex();
    list_ = new (heap_caps_malloc(sizeof(FwReleaseList), MALLOC_CAP_SPIRAM)) FwReleaseList();
    target_ = new (heap_caps_malloc(sizeof(FwRelease), MALLOC_CAP_SPIRAM)) FwRelease();
    Preferences p;
    if (p.begin(NS, true)) {
        Memo m;
        if (p.isKey(KEY) && p.getBytes(KEY, &m, sizeof m) == sizeof m) { m.tag[sizeof m.tag - 1] = 0; memo_ = m; }
        p.end();
    }
    // Con las partidas se guarda la versión más alta que ha escrito datos aquí: si alguien graba por USB un programa más antiguo, sigue
    // contando la de los datos. «Borrar todo» la quita junto con ellos.
    model_ = DATA_MODEL_VERSION;
    if (p.begin(DATA_NS, false)) {
        int saved = p.isKey(MODEL_KEY) ? p.getInt(MODEL_KEY, 0) : 0;
        if (saved > model_) { model_ = saved; Serial.printf("[upd] los datos son de una versión posterior (%d, este programa usa %d)\n", saved, DATA_MODEL_VERSION); }
        else if (saved < model_) p.putInt(MODEL_KEY, model_);
        p.end();
    }
    if (fw_is_newer(APP_VERSION, memo_.tag)) strlcpy(st_.newest, memo_.tag, sizeof st_.newest);
}

bool Updater::installing() { Lock l(mu_); return st_.state == UpdState::DOWNLOADING || st_.state == UpdState::WRITING || st_.state == UpdState::DONE; }
UpdStatus Updater::status() { Lock l(mu_); return st_; }
void Updater::set(UpdState s) { Lock l(mu_); st_.state = s; st_.error[0] = 0; }
void Updater::fail(const char *fmt, ...) {
    char b[sizeof st_.error];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    Serial.printf("[upd] %s\n", b);
    Lock l(mu_);
    st_.state = UpdState::FAILED;
    strlcpy(st_.error, b, sizeof st_.error);
}

void Updater::remember(const char *newest) {
    memo_.when = time(nullptr);
    strlcpy(memo_.tag, newest, sizeof memo_.tag);
    Preferences p;
    if (p.begin(NS, false)) { p.putBytes(KEY, &memo_, sizeof memo_); p.end(); }
}
void Updater::forget() { memo_ = Memo(); Lock l(mu_); st_.newest[0] = 0; }   // el espacio NVS lo borra quien llama

bool Updater::spawn(void (Updater::*job)(), const char *name) {
    {
        Lock l(mu_);
        if (busy_) return false;
        busy_ = true;
    }
    job_ = job;
    // Pila interna y generosa: el apretón TLS va en ella
    if (xTaskCreatePinnedToCore([](void *s) { Updater *u = (Updater *)s; (u->*(u->job_))(); u->busy_ = false; vTaskDelete(nullptr); }, name, 16 * 1024, this, 1, nullptr, 0) == pdPASS) return true;
    busy_ = false;
    return false;
}

bool Updater::check() {
    if (!spawn(&Updater::do_check, "upd_check")) return false;
    set(UpdState::CHECKING);
    return true;
}

bool Updater::install(const char *tag) {
    {
        Lock l(mu_);
        int i = fw_find(*list_, tag);
        if (busy_ || i < 0 || st_.rel[i].blocked) return false;
        *target_ = list_->rel[i];
        st_.state = UpdState::DOWNLOADING;
        st_.error[0] = 0;
        st_.done = 0;
        st_.size = target_->size;
        strlcpy(st_.target, target_->tag, sizeof st_.target);
    }
    return spawn(&Updater::do_install, "upd_install");
}

// ── Conexión ──────────────────────────────────────────────────────────────
// Destino de HTTPClient::writeToStream(). Mientras no llega nada, ese bucle no suelta el núcleo (llama aquí con 0 bytes y sigue): con la red
// lenta, a los 5 s el vigilante reiniciaba la placa. Así que se descansa aquí, y se cuelga si el servidor se queda callado.
class Sink : public Stream {
public:
    NetworkClientSecure *tls = nullptr;
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t *d, size_t n) override {
        const uint32_t now = millis();
        if (n || !data_) data_ = now;
        if (!n && now - data_ > STALL_MS && tls) tls->stop();
        if (!n || now - rest_ > 50) { delay(1); rest_ = millis(); }
        return n ? take(d, n) : 0;
    }

protected:
    virtual size_t take(const uint8_t *d, size_t n) = 0;

private:
    static constexpr uint32_t STALL_MS = 20000;
    uint32_t data_ = 0, rest_ = 0;   // cuándo llegó algo y cuándo se descansó por última vez
};

// Cuerpo de la respuesta en PSRAM, con tope y terminado en NUL
class TextSink : public Sink {
public:
    static constexpr size_t LIMIT = 512 * 1024;
    TextSink() : b_((char *)heap_caps_malloc(LIMIT + 1, MALLOC_CAP_SPIRAM)) { if (b_) b_[0] = 0; }
    ~TextSink() { heap_caps_free(b_); }
    size_t take(const uint8_t *d, size_t n) override {
        if (!b_ || n_ + n > LIMIT) return 0;
        memcpy(b_ + n_, d, n);
        b_[n_ += n] = 0;
        return n;
    }
    const char *text() const { return b_ ? b_ : ""; }

private:
    char *b_;
    size_t n_ = 0;
};

// La imagen entera en PSRAM. Va calculando la huella y buscando la marca, y corta en cuanto algo no cuadra.
class ImageSink : public Sink {
public:
    ImageSink(uint32_t size, volatile uint32_t &done) : b_((uint8_t *)heap_caps_malloc(size, MALLOC_CAP_SPIRAM)), size_(size), done_(done) {
        mbedtls_sha256_init(&sha_);
        mbedtls_sha256_starts(&sha_, 0);
    }
    ~ImageSink() { mbedtls_sha256_free(&sha_); heap_caps_free(b_); }
    size_t take(const uint8_t *d, size_t n) override {
        if (!b_ || n_ + n > size_ || (n_ == 0 && n && d[0] != 0xE9)) { bad_ = true; return 0; }   // 0xE9: cabecera de imagen
        memcpy(b_ + n_, d, n);
        mbedtls_sha256_update(&sha_, d, n);
        mark_.feed(d, n);
        done_ = n_ += n;
        return n;
    }
    bool ready() const { return b_; }
    bool bad() const { return bad_; }
    uint32_t count() const { return n_; }
    uint8_t *data() { return b_; }
    bool hash_is(const uint8_t want[32]) { uint8_t h[32]; mbedtls_sha256_finish(&sha_, h); return !memcmp(h, want, 32); }
    const FwMarkScanner &mark() const { return mark_; }

private:
    uint8_t *b_;
    uint32_t size_, n_ = 0;
    volatile uint32_t &done_;
    bool bad_ = false;
    mbedtls_sha256_context sha_;
    FwMarkScanner mark_;
};

static bool time_ready() {   // sin la hora no se puede comprobar la caducidad de los certificados
    if (time(nullptr) > (time_t)TIME_OK) return true;
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    for (int i = 0; i < 150 && time(nullptr) < (time_t)TIME_OK; i++) delay(100);
    return time(nullptr) > (time_t)TIME_OK;
}

// Lo que GitHub puede mandar sin esperar confirmación. Con los 64 KB de fábrica, las ráfagas agotan la RAM interna que el controlador del C6 y
// el cifrado necesitan para el DMA (con la plataforma 55.03.311 quedaban 108 B): el WiFi deja de responder o se corta la descarga.
// lwIP no deja elegirlo por conexión, así que se resta al conectar: después solo repone lo que se va leyendo. Enlazado con -Wl,--wrap.
static constexpr tcpwnd_size_t WINDOW = 16 * 1024;
static volatile bool smallWindow;
extern "C" err_t __real_tcp_connect(struct tcp_pcb *pcb, const ip_addr_t *ip, u16_t port, tcp_connected_fn done);
extern "C" err_t __wrap_tcp_connect(struct tcp_pcb *pcb, const ip_addr_t *ip, u16_t port, tcp_connected_fn done) {
    const err_t e = __real_tcp_connect(pcb, ip, port, done);
    if (e == ERR_OK && smallWindow && pcb->rcv_wnd > WINDOW) pcb->rcv_wnd = pcb->rcv_ann_wnd = WINDOW;
    return e;
}

struct Fetch {
    NetworkClientSecure tls;             // antes que http: se destruye después
    HTTPClient http;
    // GET siguiendo las redirecciones a mano: cada salto cierra la conexión anterior y nunca se sale de HTTPS. Código HTTP, o negativo.
    int get(String url, const char *accept) {
        const char *hdr[] = {"Location"};
        for (int hop = 0; hop < 4; hop++) {
            http.end();
            tls.stop();
            if (!url.startsWith("https://")) return -100;
            tls.setCACert(FW_UPDATE_ROOT_CAS);
            tls.setHandshakeTimeout(20);
            http.setConnectTimeout(15000);
            http.setTimeout(15000);
            http.setReuse(false);
            http.setUserAgent("esp32-chess/" APP_VERSION);
            http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
            http.collectHeaders(hdr, 1);
            if (!http.begin(tls, url)) return -101;
            http.addHeader("Accept", accept);
            smallWindow = true;
            int code = http.GET();
            smallWindow = false;
            if (code < 300 || code > 399 || code == 304) return code;
            url = http.header("Location");
        }
        return -102;
    }
    int save(Sink &to) { to.tls = &tls; return http.writeToStream(&to); }
};

// ── Consulta ──────────────────────────────────────────────────────────────
bool Updater::fetch_list(FwReleaseList &out) {
    if (WiFi.status() != WL_CONNECTED) { fail("Hace falta conectar el WiFi"); return false; }
    if (!time_ready()) { fail("No se ha podido poner en hora. ¿Hay conexión a internet?"); return false; }
    for (int attempt = 0;; attempt++) {
        auto f = std::make_unique<Fetch>();
        TextSink body;
        uint32_t t0 = millis();
        int code = f->get(RELEASES_URL, "application/vnd.github+json");
        int got = code == 200 ? f->save(body) : 0;
        char why[80] = "";
        if (code < 0) f->tls.lastError(why, sizeof why);
        Serial.printf("[upd] consulta: HTTP %d, %d B en %lu ms, ram_libre=%u %s\n", code, got, (unsigned long)(millis() - t0), (unsigned)free_ram(), why);
        if (code == 200 && got >= 0 && fw_parse_releases(body.text(), ASSET_SUFFIX, FW_MIN_VERSION, esp_ota_get_next_update_partition(nullptr)->size, out)) return true;
        if (code == 403 || code == 429) { fail("GitHub pide esperar un rato. Prueba más tarde"); return false; }
        if (attempt == 1) {
            if (code == 200) fail("La respuesta de GitHub no se entiende. Prueba más tarde");
            else if (code < 0) fail("No se ha podido conectar con GitHub");
            else fail("GitHub ha respondido con un error (%d)", code);
            return false;
        }
        delay(1500);
    }
}

void Updater::do_check() {
    auto l = std::unique_ptr<FwReleaseList>(new FwReleaseList());
    if (!fetch_list(*l)) return;
    int i = fw_latest(*l);
    const char *newest = i >= 0 && !(l->rel[i].model && l->rel[i].model < model_) && fw_is_newer(APP_VERSION, l->rel[i].tag) ? l->rel[i].tag : "";
    remember(newest);
    Lock k(mu_);
    *list_ = *l;
    st_.n = l->n;
    for (int j = 0; j < l->n; j++) {
        UpdRelease &r = st_.rel[j];
        strlcpy(r.tag, l->rel[j].tag, sizeof r.tag);
        r.prerelease = l->rel[j].prerelease;
        r.blocked = l->rel[j].model && l->rel[j].model < model_;
        r.cmp = fw_compare(fw_version(l->rel[j].tag), fw_version(APP_VERSION));
    }
    strlcpy(st_.newest, newest, sizeof st_.newest);
    st_.state = UpdState::READY;
    st_.error[0] = 0;
}

void Updater::auto_check(bool enabled, bool online) {
    if (!enabled || !online) { autoAt_ = 0; return; }
    if (!autoAt_) { autoAt_ = millis() + 60000; return; }        // al encender, primero se juega
    if ((int32_t)(millis() - autoAt_) < 0 || busy_) return;
    autoAt_ = millis() + 3600000;                                // si falla, otra vez en una hora
    if (time(nullptr) > (time_t)TIME_OK && time(nullptr) - memo_.when < DAY_S) return;
    spawn(&Updater::do_check, "upd_auto");
}

// ── Instalación ───────────────────────────────────────────────────────────
void Updater::do_install() {
    const FwRelease r = *target_;
    if (WiFi.status() != WL_CONNECTED) { fail("Hace falta conectar el WiFi"); return; }
    if (!time_ready()) { fail("No se ha podido poner en hora. ¿Hay conexión a internet?"); return; }
    ImageSink img(r.size, st_.done);
    if (!img.ready()) { fail("No queda memoria para la descarga. Reinicia el aparato y prueba otra vez"); return; }
    {
        auto f = std::make_unique<Fetch>();
        uint32_t t0 = millis();
        int code = f->get(r.url, "application/octet-stream");
        if (code == 200) f->save(img);
        Serial.printf("[upd] %s: HTTP %d, %u de %u B en %lu ms, ram_libre=%u\n", r.tag, code, (unsigned)img.count(), (unsigned)r.size, (unsigned long)(millis() - t0), (unsigned)free_ram());
        if (code != 200) { fail("No se ha podido descargar (%d). Prueba otra vez", code); return; }
    }
    if (!img.bad() && img.count() < r.size) { fail("La descarga se ha cortado. Prueba otra vez"); return; }
    if (img.bad() || !img.hash_is(r.sha256)) { fail("La descarga no es la que publicó GitHub. No se ha instalado"); return; }
    FwMark mine;
    fw_mark_parse(MARK + sizeof FW_MARK_PREFIX - 1, mine);
    mine.model = model_;
    switch (fw_mark_check(img.mark(), mine)) {
        case FwMarkCheck::OK: break;
        case FwMarkCheck::OLD_MODEL: fail("Esa versión no sabe leer las partidas y ajustes de ahora"); return;
        default: fail("Esa versión no es para esta placa"); return;
    }

    set(UpdState::WRITING);
    st_.done = 0;
    if (!radio_->radio_hold(true)) { radio_->radio_hold(false); fail("No se ha podido parar el WiFi. Prueba otra vez"); return; }
    uint32_t t0 = millis();
    bool ok = Update.begin(r.size);
    for (uint32_t i = 0; ok && i < r.size; i += 4096) {
        size_t n = min<uint32_t>(4096, r.size - i);
        ok = Update.write(img.data() + i, n) == n;
        st_.done = i + n;
        delay(2);   // cada escritura para los dos núcleos: que la pantalla pueda avanzar
    }
    ok = ok && Update.end();   // relee y valida la imagen, y la deja como siguiente arranque
    Serial.printf("[upd] escritura: %s en %lu ms\n", ok ? "bien" : Update.errorString(), (unsigned long)(millis() - t0));
    if (!ok) {
        Update.abort();
        radio_->radio_hold(false);
        fail("No se ha podido guardar. Sigue funcionando la versión de antes");
        return;
    }
    set(UpdState::DONE);
    delay(2500);
    ESP.restart();
}

// ── Primer arranque de una versión nueva ──────────────────────────────────
// Arduino la daría por buena nada más empezar. Así, si se cuelga o se reinicia antes, el cargador recupera la anterior.
extern "C" bool verifyRollbackLater() { return true; }
void updater_confirm_boot() {
    static bool done;
    if (done || millis() < CONFIRM_MS) return;
    done = true;
    esp_ota_img_states_t s;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        Serial.println("[upd] versión nueva confirmada");
    }
}
