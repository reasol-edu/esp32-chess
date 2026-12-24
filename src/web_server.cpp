#include "web_server.h"
#include <lwip/sockets.h>
#include <new>
#include "page_data.h"
#include "version.h"

static const uint32_t BEAT_MS = 10000;          // la página da por perdida la conexión a los 25 s sin noticias
static const uint32_t CODE_LOCK_MS = 60000;
static const uint8_t CODE_FAILS = 5;
static const uint32_t SILENCE_MS = 13000;       // quien juega da señales cada 4 s: con este silencio se le da por desconectado

struct Lock { SemaphoreHandle_t m; Lock(SemaphoreHandle_t x) : m(x) { xSemaphoreTake(m, portMAX_DELAY); } ~Lock() { xSemaphoreGive(m); } };

void WebServer::begin(GameFeed *feed) {
    feed_ = feed;
    mu_ = xSemaphoreCreateMutex();
}

void WebServer::want(bool live, bool play, const char *code) {
    const bool on = live || play;
    Lock l(mu_);
    want_ = on;
    live_ = live;
    play_ = play;
    if (strcmp(code, code_)) { strlcpy(code_, code, sizeof code_); codeSeq_++; lock_ = PinLock(); }
    if (on && !new_) {   // sin web no se gasta nada
        void *a = heap_caps_malloc(sizeof(GameView), MALLOC_CAP_SPIRAM), *b = heap_caps_malloc(sizeof(GameView), MALLOC_CAP_SPIRAM), *m = heap_caps_malloc(PLAYER_MAX + 16, MALLOC_CAP_SPIRAM);
        if (!a || !b || !m) { heap_caps_free(a); heap_caps_free(b); heap_caps_free(m); return; }
        playMsg_ = (char *)m;
        view_ = new (a) GameView();
        movesView_ = new (b) GameView();
        new_ = xQueueCreate(MAX_VIEWERS + MAX_PLAYERS, sizeof(Viewer));
        xTaskCreatePinnedToCore([](void *s) { ((WebServer *)s)->run(); }, "web", 6144, this, 2, nullptr, 0);
    }
}

// ── Peticiones (tarea de esp_http_server) ─────────────────────────────────
static WebServer *self_of(httpd_req_t *r) { return (WebServer *)r->user_ctx; }
static bool arg(httpd_req_t *r, const char *key, char *out, size_t cap) {
    char q[128];
    out[0] = 0;
    return httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK && httpd_query_key_value(q, key, out, cap) == ESP_OK;
}
static void common_headers(httpd_req_t *r) {
    httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(r, "Referrer-Policy", "no-referrer");
}

bool WebServer::allowed(httpd_req_t *r) {
    char k[8], p[NET_KEY_LEN];
    if (arg(r, "p", p, sizeof p) && feed_->net_seat(p) != NetSeat::NONE) return true;
    bool given = arg(r, "k", k, sizeof k);
    static char wait[12];
    uint32_t left;
    {
        Lock l(mu_);
        if (!live_) {
            httpd_resp_set_status(r, "403 Forbidden");
            httpd_resp_send(r, "", 0);
            return false;
        }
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
    arg(r, "p", v.key, sizeof v.key);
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

static esp_err_t reply(httpd_req_t *r, const char *s, size_t n) {
    common_headers(r);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_type(r, "application/json");
    return httpd_resp_send(r, s, n);
}

esp_err_t WebServer::on_hello(httpd_req_t *r) {
    WebServer *w = self_of(r);
    HelloInfo h;
    { Lock l(w->mu_); h.live = w->live_; h.code = pin_required(w->code_); h.play = w->play_; }
    char b[HELLO_MAX];
    return reply(r, b, hello_json(h, w->feed_->own_net(), b, sizeof b));
}

// Cuerpo de una orden. Rechaza las que manda una página ajena: el navegador no deja poner X-Ajedrez desde otro sitio, ni mentir en Origin.
// Si devuelve false ya está contestada, y `end` es lo que debe devolver el manejador.
bool WebServer::read_post(httpd_req_t *r, char *body, size_t &len, esp_err_t &end) {
    char mark[4], host[64], origin[80] = "";
    esp_err_t o = httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof origin);
    const char *no = nullptr;
    if (httpd_req_get_hdr_value_str(r, "X-Ajedrez", mark, sizeof mark) != ESP_OK || httpd_req_get_hdr_value_str(r, "Host", host, sizeof host) != ESP_OK ||
        (o != ESP_OK && o != ESP_ERR_NOT_FOUND) || !host_is_local(host) || !origin_ok(origin, host)) no = "403 Forbidden";
    else if (!r->content_len || r->content_len > BODY_MAX) no = "400 Bad Request";
    if (no) {
        httpd_resp_set_status(r, no);
        httpd_resp_send(r, "", 0);
        end = r->content_len > 4096 ? ESP_FAIL : ESP_OK;   // con ESP_OK el servidor acaba de leer el cuerpo; cortar sin leerlo se llevaría la respuesta
        return false;
    }
    end = ESP_FAIL;
    for (len = 0; len < r->content_len;) {
        int k = httpd_req_recv(r, body + len, r->content_len - len);
        if (k <= 0) return false;
        len += k;
    }
    return true;
}

static uint32_t peer_ip(httpd_req_t *r) {
    sockaddr_in6 a;
    socklen_t n = sizeof a;
    if (getpeername(httpd_req_to_sockfd(r), (sockaddr *)&a, &n)) return 0;
    if (a.sin6_family == AF_INET) return ((sockaddr_in *)&a)->sin_addr.s_addr;
    return a.sin6_addr.un.u32_addr[3];   // las IPv4 llegan como ::ffff:a.b.c.d
}

esp_err_t WebServer::on_join(httpd_req_t *r) {
    WebServer *w = self_of(r);
    char body[BODY_MAX], out[REPLY_MAX], key[NET_KEY_LEN] = "";
    size_t n;
    esp_err_t end;
    JoinMsg j;
    if (!read_post(r, body, n, end)) return end;
    if (!parse_join(body, n, j)) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "");
    if (j.api != NET_API_VERSION) return reply(r, out, reply_api_json(out, sizeof out));
    NetReply a = w->play_ ? w->feed_->net_join(j.name, peer_ip(r), key) : NetReply::CLOSED;
    w->heard_[(int)NetSeat::ASKING] = millis();
    return reply(r, out, reply_json(a, key, out, sizeof out));
}

esp_err_t WebServer::on_cmd(httpd_req_t *r) {
    WebServer *w = self_of(r);
    char body[BODY_MAX], out[REPLY_MAX];
    size_t n;
    esp_err_t end;
    CmdMsg c;
    if (!read_post(r, body, n, end)) return end;
    if (!parse_cmd(body, n, c)) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "");
    NetSeat seat = w->feed_->net_seat(c.key);
    w->heard_[(int)seat] = millis();
    if (seat == NetSeat::GUEST) w->feed_->net_heard();
    NetReply a = seat == NetSeat::NONE ? NetReply::CLOSED : NetReply::OK;
    if (c.verb == NetVerb::CANCEL) w->feed_->net_cancel(c.key);
    else if (c.verb == NetVerb::ORDER && !w->feed_->net_command(c.key, c.cmd, a)) {
        httpd_resp_set_status(r, "503 Service Unavailable");   // que lo repita: no pasa nada si ya se hizo
        return httpd_resp_send(r, "", 0);
    }
    return reply(r, out, reply_json(a, nullptr, out, sizeof out));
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

void WebServer::drop_all(Viewer *v, int n) { for (int i = 0; i < n; i++) drop(v[i]); }

// Quien juega o pide sitio
void WebServer::close_player(Viewer &v, const char *bye) {
    if (!v.req) return;
    if (bye) send(v, bye, strlen(bye));
    drop(v);
    feed_->net_link(v.key, false);
}

void WebServer::push(Viewer &v) {   // le cuenta lo que haya cambiado, según qué sitio tenga ahora
    NetSeat s = feed_->net_seat(v.key);
    if (s == NetSeat::NONE) { close_player(v, v.seat == NetSeat::ASKING ? "event:no\ndata:\n\n" : "event:end\ndata:\n\n"); return; }
    if (s != v.seat) { v.seat = s; v.since = millis(); }
    if (s == NetSeat::GUEST && playLen_ && !send(v, playMsg_, playLen_)) close_player(v, nullptr);
}

void WebServer::accept_player(Viewer &n) {
    n.seat = feed_->net_seat(n.key);
    Viewer *slot = nullptr;
    // Primero se cierra la conexión anterior con la misma clave: así la sesión ve el corte antes que la vuelta
    for (Viewer &v : player_) if (v.req) {
        if (!strcmp(v.key, n.key)) close_player(v, strcmp(v.id, n.id) ? "event:other\ndata:\n\n" : nullptr);   // otra pestaña del mismo navegador
        else push(v);                                                                                            // si ya no tiene sitio, se va
    }
    for (Viewer &v : player_) if (!v.req) slot = &v;
    if (!slot || n.seat == NetSeat::NONE || (n.seat == NetSeat::ASKING && !send(n, "event:ask\ndata:\n\n", 17))) { drop(n); return; }
    n.since = millis();
    *slot = n;
    feed_->net_link(n.key, true);   // cambia la vista: el estado le llega en la vuelta siguiente
}

void WebServer::accept() {
    static const char HEAD[] = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\nConnection: close\r\nX-Accel-Buffering: no\r\n\r\n";
    Viewer n;
    while (xQueueReceive(new_, &n, 0) == pdTRUE) {
        if (n.key[0]) {
            if (accepting_ && play_ && send(n, HEAD, sizeof HEAD - 1)) accept_player(n); else drop(n);
            continue;
        }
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
    feed_->own_clock(c, run);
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
    playLen_ = 0;
    if (view_->net.phase == NetPhase::PLAYING && view_->match) {
        memcpy(playMsg_, "data:", 5);
        n = player_json(*view_, playMsg_ + 5, PLAYER_MAX);
        memcpy(playMsg_ + 5 + n, "\n\n", 2);
        playLen_ = n ? n + 7 : 0;
    }
    for (Viewer &v : player_) if (v.req) push(v);
}

bool WebServer::gone(Viewer &v) {   // el servidor no vigila estas conexiones: si el navegador se ha ido, se nota aquí
    char b;
    int k = recv(httpd_req_to_sockfd(v.req), &b, 1, MSG_DONTWAIT);
    return k == 0 || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK);
}

bool WebServer::start() {
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.core_id = 0;               // el 1 es del motor
    c.task_priority = 2;
    c.stack_size = 6144;
    c.max_open_sockets = 12;     // los espectadores, quien juega, quien pide sitio y lo justo para cargar la página y mandar órdenes
    c.lru_purge_enable = true;   // al llenarse, sobra la conexión ociosa más antigua (nunca un espectador)
    c.recv_wait_timeout = c.send_wait_timeout = 3;
    c.keep_alive_enable = true;
    c.keep_alive_idle = 10;
    c.keep_alive_interval = 5;
    c.keep_alive_count = 3;
    if (httpd_start(&srv_, &c) != ESP_OK) { srv_ = nullptr; Serial.println("[web] no arranca"); return false; }
    const httpd_uri_t U[] = {{.uri = "/", .method = HTTP_GET, .handler = on_page, .user_ctx = this},
                             {.uri = "/api/moves", .method = HTTP_GET, .handler = on_moves, .user_ctx = this},
                             {.uri = "/api/events", .method = HTTP_GET, .handler = on_events, .user_ctx = this},
                             {.uri = "/api/hello", .method = HTTP_GET, .handler = on_hello, .user_ctx = this},
                             {.uri = "/api/join", .method = HTTP_POST, .handler = on_join, .user_ctx = this},
                             {.uri = "/api/cmd", .method = HTTP_POST, .handler = on_cmd, .user_ctx = this}};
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
    drop_all(v_, MAX_VIEWERS);
    for (Viewer &v : player_) close_player(v, "event:off\ndata:\n\n");
    count_ = 0;
    playing_ = false;
    httpd_stop(srv_);
    srv_ = nullptr;
    up_ = false;
    Serial.printf("[web] parado, ram_libre=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void WebServer::run() {
    uint32_t retry = 0;
    for (;; delay(100)) {
        bool on, newCode, live;
        { Lock l(mu_); on = want_; live = live_; newCode = codeSeq_ != codeSeen_; codeSeen_ = codeSeq_; }
        if (!on) { if (srv_) stop(); retry = 0; continue; }
        if (!srv_) {
            if (retry && (int32_t)(millis() - retry) < 0) continue;
            if (!start()) { retry = millis() + 10000; continue; }
        }
        if (newCode) drop_all(v_, MAX_VIEWERS);   // al volver se les pide el nuevo
        if (!live && count_) { send_all("event:off\ndata:\n\n", 17); drop_all(v_, MAX_VIEWERS); }
        if (!play_) for (Viewer &v : player_) close_player(v, "event:off\ndata:\n\n");   // conserva el sitio, por si se vuelve a permitir
        refresh();
        accept();
        if (millis() - beatAt_ > BEAT_MS) { beatAt_ = millis(); send_all("event:p\ndata:\n\n", 15); for (Viewer &v : player_) if (v.req && !send(v, "event:p\ndata:\n\n", 15)) close_player(v, nullptr); }
        int n = 0;
        for (Viewer &v : v_) {
            if (v.req && gone(v)) drop(v);
            n += v.req != nullptr;
        }
        count_ = n;
        for (Viewer &v : player_) {
            if (!v.req) continue;
            uint32_t last = heard_[(int)v.seat];
            if ((int32_t)(v.since - last) > 0) last = v.since;
            if (gone(v) || (int32_t)(millis() - last) > (int32_t)SILENCE_MS) close_player(v, nullptr);   // un móvil que pierde el WiFi no se despide
        }
        playing_ = view_->net.phase == NetPhase::PLAYING;
    }
}
