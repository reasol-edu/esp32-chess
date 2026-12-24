#include "web_server.h"
#include <lwip/sockets.h>
#include <new>
#include "page_data.h"

static const uint32_t BEAT_MS = 10000;          // la página da por perdida la conexión a los 25 s sin noticias
static const uint32_t CODE_LOCK_MS = 60000;
static const uint8_t CODE_FAILS = 5;

struct Lock { SemaphoreHandle_t m; Lock(SemaphoreHandle_t x) : m(x) { xSemaphoreTake(m, portMAX_DELAY); } ~Lock() { xSemaphoreGive(m); } };

void WebServer::begin(GameFeed *feed) {
    feed_ = feed;
    mu_ = xSemaphoreCreateMutex();
}

void WebServer::want(bool on, const char *code) {
    Lock l(mu_);
    want_ = on;
    if (strcmp(code, code_)) { strlcpy(code_, code, sizeof code_); codeSeq_++; lock_ = PinLock(); }
    if (on && !new_) {   // sin web no se gasta nada
        void *a = heap_caps_malloc(sizeof(GameView), MALLOC_CAP_SPIRAM), *b = heap_caps_malloc(sizeof(GameView), MALLOC_CAP_SPIRAM);
        if (!a || !b) { heap_caps_free(a); heap_caps_free(b); return; }
        view_ = new (a) GameView();
        movesView_ = new (b) GameView();
        new_ = xQueueCreate(MAX_VIEWERS, sizeof(Viewer));
        xTaskCreatePinnedToCore([](void *s) { ((WebServer *)s)->run(); }, "web", 6144, this, 2, nullptr, 0);
    }
}

// ── Peticiones (tarea de esp_http_server) ─────────────────────────────────
static WebServer *self_of(httpd_req_t *r) { return (WebServer *)r->user_ctx; }
static bool arg(httpd_req_t *r, const char *key, char *out, size_t cap) {
    char q[64];
    out[0] = 0;
    return httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK && httpd_query_key_value(q, key, out, cap) == ESP_OK;
}
static void common_headers(httpd_req_t *r) {
    httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(r, "Referrer-Policy", "no-referrer");
}

bool WebServer::allowed(httpd_req_t *r) {
    char k[8];
    bool given = arg(r, "k", k, sizeof k);
    static char wait[12];
    uint32_t left;
    {
        Lock l(mu_);
        if (!pin_required(code_)) return true;
        if (given && pin_try(lock_, k, code_, millis(), 0, CODE_FAILS, CODE_LOCK_MS) == PIN_OK) return true;
        left = pin_lock_left_ms(lock_, millis());
    }
    if (left) {
        snprintf(wait, sizeof wait, "%u", (unsigned)(left / 1000 + 1));
        httpd_resp_set_hdr(r, "Retry-After", wait);
    }
    httpd_resp_set_status(r, left ? "429 Too Many Requests" : "401 Unauthorized");
    httpd_resp_send(r, "", 0);
    return false;
}

esp_err_t WebServer::on_page(httpd_req_t *r) {
    char tag[24] = "";
    common_headers(r);
    httpd_resp_set_hdr(r, "ETag", PAGE_ETAG);
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");   // se guarda, pero se pregunta si ha cambiado
    httpd_resp_set_hdr(r, "Content-Security-Policy",
                       "default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline';img-src data:;connect-src 'self';base-uri 'none';form-action 'none';frame-ancestors 'none'");
    if (httpd_req_get_hdr_value_str(r, "If-None-Match", tag, sizeof tag) == ESP_OK && strstr(tag, PAGE_ETAG)) {
        httpd_resp_set_status(r, "304 Not Modified");
        return httpd_resp_send(r, nullptr, 0);
    }
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
    return httpd_resp_send(r, (const char *)PAGE_GZ, sizeof PAGE_GZ);
}

esp_err_t WebServer::on_moves(httpd_req_t *r) {
    WebServer *w = self_of(r);
    common_headers(r);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    if (!w->allowed(r)) return ESP_OK;
    uint32_t seen = 0;
    w->feed_->view(seen, *w->movesView_);
    httpd_resp_set_type(r, "application/json");
    bool ok = moves_json(*w->movesView_, [](void *c, const char *s, size_t n) { return httpd_resp_send_chunk((httpd_req_t *)c, s, n) == ESP_OK; }, r);
    return ok ? httpd_resp_send_chunk(r, nullptr, 0) : ESP_FAIL;
}

esp_err_t WebServer::on_events(httpd_req_t *r) {
    WebServer *w = self_of(r);
    if (!w->allowed(r)) return ESP_OK;
    Viewer v;
    arg(r, "c", v.id, sizeof v.id);
    if (!w->accepting_ || httpd_req_async_handler_begin(r, &v.req) != ESP_OK) {
        httpd_resp_set_status(r, "503 Service Unavailable");
        return httpd_resp_send(r, "", 0);
    }
    if (xQueueSend(w->new_, &v, 0) != pdTRUE) {   // llegan más de golpe de los que se atienden: que vuelva a probar
        httpd_req_async_handler_complete(v.req);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// ── Envío (tarea propia) ──────────────────────────────────────────────────
// Nunca espera a nadie: si a un navegador no le cabe el mensaje entero, se le corta y él solo vuelve a conectarse.
bool WebServer::send(Viewer &v, const char *s, size_t n) {
    return ::send(httpd_req_to_sockfd(v.req), s, n, MSG_DONTWAIT) == (int)n;
}

void WebServer::drop(Viewer &v) {
    if (!v.req) return;
    shutdown(httpd_req_to_sockfd(v.req), SHUT_RDWR);
    httpd_req_async_handler_complete(v.req);
    httpd_queue_work(srv_, [](void *) {}, nullptr);   // despierta al servidor, que ve el corte y libera la conexión
    v.req = nullptr;
}

void WebServer::send_all(const char *s, size_t n) {
    for (Viewer &v : v_) if (v.req && !send(v, s, n)) drop(v);
}

void WebServer::accept() {
    static const char HEAD[] = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\nConnection: close\r\nX-Accel-Buffering: no\r\n\r\n";
    Viewer n;
    while (xQueueReceive(new_, &n, 0) == pdTRUE) {
        Viewer *slot = nullptr;
        for (Viewer &v : v_) if (v.req && n.id[0] && !strcmp(v.id, n.id)) drop(v);   // la misma pestaña, que ha vuelto a conectarse
        for (Viewer &v : v_) if (!v.req) { slot = &v; break; }
        bool ok = accepting_ && send(n, HEAD, sizeof HEAD - 1);
        if (ok && !slot) send(n, "event:full\ndata:\n\n", 18);
        if (!ok || !slot || !send(n, msg_, msgLen_)) { drop(n); continue; }
        *slot = n;
    }
}

// Mensaje nuevo si ha cambiado la partida, o si el reloj no va como supone el navegador, que lo hace avanzar por su cuenta.
void WebServer::refresh() {
    bool changed = feed_->view(seen_, *view_) || !msgLen_;
    ClockState c;
    bool run;
    feed_->clock(c, run);
    const ClockState &o = view_->clock;
    uint32_t now = millis();
    if (c.minutes != o.minutes || run != view_->clockRunning) changed = true;
    for (int i = 0; i < 2 && !changed; i++) {
        int32_t expected = o.left[i] - (run && (i == 0) == view_->whiteToMove ? (int32_t)(now - clockAt_) : 0);
        if (abs(expected - c.left[i]) > 1500) changed = true;
    }
    if (!changed) return;
    view_->clock = c;
    view_->clockRunning = run;
    clockAt_ = now;
    memcpy(msg_, "data:", 5);
    size_t n = state_json(*view_, msg_ + 5, STATE_MAX);
    memcpy(msg_ + 5 + n, "\n\n", 2);
    msgLen_ = n + 7;
    beatAt_ = now;
    send_all(msg_, msgLen_);
}

bool WebServer::start() {
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.core_id = 0;               // el 1 es del motor
    c.task_priority = 2;
    c.stack_size = 6144;
    c.max_open_sockets = 11;     // los espectadores y sitio para cargar la página
    c.lru_purge_enable = true;   // al llenarse, sobra la conexión ociosa más antigua (nunca un espectador)
    c.recv_wait_timeout = c.send_wait_timeout = 3;
    c.keep_alive_enable = true;
    c.keep_alive_idle = 10;
    c.keep_alive_interval = 5;
    c.keep_alive_count = 3;
    if (httpd_start(&srv_, &c) != ESP_OK) { srv_ = nullptr; Serial.println("[web] no arranca"); return false; }
    const httpd_uri_t U[] = {{.uri = "/", .method = HTTP_GET, .handler = on_page, .user_ctx = this},
                             {.uri = "/api/moves", .method = HTTP_GET, .handler = on_moves, .user_ctx = this},
                             {.uri = "/api/events", .method = HTTP_GET, .handler = on_events, .user_ctx = this}};
    for (auto &u : U) httpd_register_uri_handler(srv_, &u);
    msgLen_ = 0;
    refresh();
    accepting_ = up_ = true;
    Serial.printf("[web] en marcha, ram_libre=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    return true;
}

void WebServer::stop() {
    // Se deja de aceptar desde la propia tarea del servidor: así no queda ninguna petición a medio entregar
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    struct Ctx { WebServer *w; SemaphoreHandle_t s; } ctx = {this, done};
    if (httpd_queue_work(srv_, [](void *p) { Ctx *c = (Ctx *)p; c->w->accepting_ = false; xSemaphoreGive(c->s); }, &ctx) == ESP_OK) xSemaphoreTake(done, portMAX_DELAY);
    else accepting_ = false;
    vSemaphoreDelete(done);
    accept();
    send_all("event:off\ndata:\n\n", 17);
    for (Viewer &v : v_) drop(v);
    count_ = 0;
    httpd_stop(srv_);
    srv_ = nullptr;
    up_ = false;
    Serial.printf("[web] parado, ram_libre=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void WebServer::run() {
    uint32_t retry = 0;
    for (;; delay(100)) {
        bool on, newCode;
        { Lock l(mu_); on = want_; newCode = codeSeq_ != codeSeen_; codeSeen_ = codeSeq_; }
        if (!on) { if (srv_) stop(); retry = 0; continue; }
        if (!srv_) {
            if (retry && (int32_t)(millis() - retry) < 0) continue;
            if (!start()) { retry = millis() + 10000; continue; }
        }
        if (newCode) for (Viewer &v : v_) drop(v);   // al volver se les pide el nuevo
        refresh();
        accept();
        if (millis() - beatAt_ > BEAT_MS) { beatAt_ = millis(); send_all("event:p\ndata:\n\n", 15); }
        int n = 0;
        for (Viewer &v : v_) {
            char b;   // el servidor no vigila estas conexiones: si el navegador se ha ido, se nota aquí
            if (v.req) { int k = recv(httpd_req_to_sockfd(v.req), &b, 1, MSG_DONTWAIT); if (k == 0 || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) drop(v); }
            n += v.req != nullptr;
        }
        count_ = n;
    }
}
