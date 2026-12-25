#include "game_service.h"
#include <Preferences.h>
#include <esp_random.h>
#include <new>

static const uint32_t NET_REPLY_MS = 3000, NET_TICK_MS = 500;

GameService::GameService() : session_([](void *o, size_t n) { esp_fill_random(o, n); }) {}

void GameService::begin() {
    q_ = xQueueCreate(8, sizeof(Cmd));
    mu_ = xSemaphoreCreateMutex();
    done_ = xSemaphoreCreateBinary();
    moves_ = (ce::Move *)heap_caps_malloc(VIEW_MAX_PLIES * sizeof(ce::Move), MALLOC_CAP_SPIRAM);
    guest_ = new (heap_caps_calloc(1, sizeof(NetGuest), MALLOC_CAP_SPIRAM)) NetGuest([]() -> uint32_t { return millis(); });
    srv_ = new (heap_caps_calloc(1, sizeof(SrvClient), MALLOC_CAP_SPIRAM)) SrvClient([]() -> uint32_t { return millis(); });
    core_.seed(esp_random());
    core_.setStore(&nvs_);
    core_.newGameFromPrefs();  // la última elección (modo, nivel, nombres…) sobrevive al reinicio
    publish();
    // Núcleo 1: LVGL y la E/S corren en el 0 (loop() va ahí por -DARDUINO_RUNNING_CORE=0 en platformio.ini). Pila generosa: la búsqueda es recursiva.
    xTaskCreatePinnedToCore(taskEntry, "chess", 24 * 1024, this, 1, nullptr, 1);
}

void GameService::post(const Cmd &c) { xQueueSend(q_, &c, pdMS_TO_TICKS(20)); }
void GameService::post_new(const NewGameOpts &o) { guest_->leave(); Cmd c{}; c.type = NEW; c.opts = o; post(c); }
void GameService::post_human_move(const ce::Move &m) { if (away()) { away_order(NetOrder::MOVE, m); return; } Cmd c{}; c.type = MOVE; c.move = m; post(c); }
void GameService::post_undo() { if (away()) { away_order(NetOrder::UNDO_ASK); return; } Cmd c{}; c.type = UNDO; post(c); }
void GameService::post_hint() { Cmd c{}; c.type = HINT; post(c); }
void GameService::post_confirm() { Cmd c{}; c.type = CONFIRM; post(c); }
void GameService::post_resign(bool white) { if (away()) { away_order(NetOrder::RESIGN); return; } Cmd c{}; c.type = RESIGN; c.white = white; post(c); }
void GameService::post_save(int s) { Cmd c{}; c.type = SAVE; c.slot = s; post(c); }
void GameService::post_load(int s) { Cmd c{}; c.type = LOAD; c.slot = s; post(c); }
void GameService::post_delete(int s) { Cmd c{}; c.type = DELETE_; c.slot = s; post(c); }

void GameService::post_resume() { Cmd c{}; c.type = RESUME; post(c); }

// Pone el reloj al día; si a alguien se le acaba el tiempo, publica el final
bool GameService::tick() {
    bool away;
    {
        Lock l(mu_);
        bool asked = session_.asking();
        session_.tick(millis());
        if (asked != session_.asking()) netRev_++;
        away = !session_.linked();
    }
    const uint32_t heard = heard_, now = millis();
    if (core_.snap().net) netClock_.before(core_, !away, heard, now);   // en red no se para al abrir una ventana, sino cuando falta el otro
    else { core_.clockHold(false); core_.clockPause(pause_ || this->away()); }
    bool fell = core_.clockTick(now);
    if (fell) publish();
    else share_clock();
    return fell;
}

void GameService::share_clock() {
    xSemaphoreTake(mu_, portMAX_DELAY);
    clock_ = core_.clock();
    clockRunning_ = core_.clockRunning();
    xSemaphoreGive(mu_);
}

void GameService::autosave() {
    uint32_t t0 = millis();
    if (core_.autosave()) Serial.printf("[chess] guardado automático: %lu ms\n", (unsigned long)(millis() - t0));
}

void GameService::publish() {
    xSemaphoreTake(mu_, portMAX_DELAY);
    // Si la UI aún no ha visto el anterior, sus avisos de un solo uso no se pueden perder al sobrescribirlo
    bool unseen = pubSeq_ != seenSeq_;
    int op = unseen ? pub_.lastOp : 0, ev = unseen ? pub_.adaptEvent : 0;
    pub_ = core_.snap();
    core_.clearEvents();
    if (!pub_.lastOp) pub_.lastOp = op;
    if (!pub_.adaptEvent) pub_.adaptEvent = ev;
    if (moves_) for (int i = 0; i < pub_.plies && i < VIEW_MAX_PLIES; i++) ce::historyMove(i, moves_[i]);
    clock_ = core_.clock();
    clockRunning_ = core_.clockRunning();
    pub_.seq = ++pubSeq_;
    xSemaphoreGive(mu_);
}

bool GameService::poll(Snapshot &out) {
    bool changed = false;
    const int now = srv_->board() ? 2 : guest_->board() ? 1 : 0;
    if (now != wasAway_) {   // se cambia de partida: que la UI reciba entera la que toca
        wasAway_ = now;
        guestSeen_ = 0;
        Lock l(mu_);
        seenSeq_ = pubSeq_ - 1;
    }
    if (now) {
        if (!(now == 2 ? srv_->poll(guestSeen_, out) : guest_->poll(guestSeen_, out))) return false;
        Lock l(mu_);
        out.prefs = pub_.prefs;
        memcpy(out.slots, pub_.slots, sizeof out.slots);
        return true;
    }
    xSemaphoreTake(mu_, portMAX_DELAY);
    if (pubSeq_ != seenSeq_) {
        out = pub_;
        seenSeq_ = pubSeq_;
        changed = true;
    }
    xSemaphoreGive(mu_);
    return changed;
}

// Para la página web: cada quien lleva su `seen`, así que no interfiere con poll()
bool GameService::view(uint32_t &seen, GameView &out) {
    xSemaphoreTake(mu_, portMAX_DELAY);
    const uint32_t now = pubSeq_ + netRev_;   // las dos solo crecen
    bool changed = moves_ && seen != now;
    if (changed) {
        seen = now;
        view_from(out, pub_);
        out.net = net_view(session_, offer_, pub_);
        memcpy(out.moves, moves_, out.plies * sizeof *moves_);
    }
    xSemaphoreGive(mu_);
    return changed;
}

void GameService::clock(ClockState &c, bool &running) {
    if (srv_->board()) srv_->clock(c, running);
    else if (guest_->board()) guest_->clock(c, running);
    else own_clock(c, running);
}
void GameService::own_clock(ClockState &c, bool &running) {
    xSemaphoreTake(mu_, portMAX_DELAY);
    c = clock_;
    running = clockRunning_;
    xSemaphoreGive(mu_);
}

// ── Partida en red ────────────────────────────────────────────────────────
void GameService::net_open(const NewGameOpts &o) { guest_->leave(); Cmd c{}; c.type = NET_OPEN; c.opts = o; post(c); }
void GameService::net_wait() { Cmd c{}; c.type = NET_WAIT; post(c); }
void GameService::net_close() { Cmd c{}; c.type = NET_CLOSE; post(c); }
void GameService::net_answer(bool yes) { Cmd c{}; c.type = NET_ANSWER; c.white = yes; post(c); }
void GameService::net_order(NetOrder o) { if (away()) { away_order(o); return; } Cmd c{}; c.type = NET_ORDER; c.net.order = o; post(c); }

NetView GameService::net() { return srv_->board() ? srv_->net() : guest_->board() ? guest_->net() : own_net(); }

// ── Jugar por Internet ────────────────────────────────────────────────────
// La dirección y la clave van en su propio espacio de la NVS: las versiones anteriores no lo miran, así que se puede volver a ellas.
static const char *const SRV_NS = "srv";
static void srv_get(const char *key, char *out, size_t cap) {
    Preferences p;
    out[0] = 0;
    if (!p.begin(SRV_NS, true)) return;
    if (p.isKey(key)) p.getString(key, out, cap);
    p.end();
}
static void srv_put(const char *key, const char *v) {
    Preferences p;
    if (!p.begin(SRV_NS, false)) return;
    if (v[0]) p.putString(key, v); else p.remove(key);
    p.end();
}

void GameService::address(char out[SRV_ADDR_LEN]) {   // la preguntan a menudo: de la NVS solo se lee una vez
    if (!addrRead_) { srv_get("addr", addr_, sizeof addr_); addrRead_ = true; }
    memcpy(out, addr_, sizeof addr_);
}

AddrError GameService::set_address(const char *text) {
    SrvAddr a;
    char t[SRV_ADDR_LEN] = "", old[SRV_ADDR_LEN];
    const AddrError e = srv_addr_parse(text, a);
    if (e == AddrError::OK) srv_addr_text(a, t);
    else if (e != AddrError::EMPTY) return e;
    address(old);
    if (strcmp(old, t)) { srv_->stop(); srv_put("token", ""); srv_put("addr", t); memcpy(addr_, t, sizeof addr_); }   // la clave era de otro servidor
    return AddrError::OK;
}

void GameService::online(bool on) {
    if (!on) { srv_->stop(); return; }
    char t[SRV_ADDR_LEN], token[SRV_TOKEN_LEN];
    SrvAddr a;
    address(t);
    if (srv_addr_parse(t, a) != AddrError::OK) return;
    net_close();   // no se puede ser anfitrión y estar en otro sitio a la vez
    guest_->leave();
    srv_get("token", token, sizeof token);
    if (!srvTask_)   // pila interna y generosa: el cifrado va en ella. En el núcleo 1: abrir una conexión son 1-2 s de cálculo, y en el 0 se pararía la pantalla
        srvTask_ = xTaskCreatePinnedToCore([](void *s) { for (;;) delay(((SrvClient *)s)->step() ? 1 : 50); }, "online", 16 * 1024, srv_, 1, nullptr, 1) == pdPASS;
    srv_->start(a, token);
}

SrvView GameService::online_view() {
    char t[SRV_TOKEN_LEN];
    if (srv_->take_token(t)) srv_put("token", t);
    return srv_->view();
}

// ── Jugar en otra pantalla ────────────────────────────────────────────────
void GameService::guest_task() {
    if (guestTask_) return;
    guestTask_ = xTaskCreatePinnedToCore([](void *g) { for (;;) delay(((NetGuest *)g)->step() ? 1 : 50); }, "guest", 8192, guest_, 1, nullptr, 0) == pdPASS;
}
void GameService::find_games(bool on) { if (on) guest_task(); guest_->find(on); }
void GameService::guest_join(uint32_t ip, uint16_t port, const char *name) {
    net_close();   // no se puede ser anfitrión e invitado a la vez
    guest_task();
    guest_->join(ip, name, port);
}

NetView GameService::own_net() { Lock l(mu_); return net_view(session_, offer_, pub_); }
NetReply GameService::net_join(const char *name, uint32_t who, char key[NET_KEY_LEN]) {
    Lock l(mu_);
    netRev_++;
    return session_.join(name, who, millis(), key);
}
void GameService::net_cancel(const char *key) { Lock l(mu_); session_.cancel(key); netRev_++; }
NetSeat GameService::net_seat(const char *key) { Lock l(mu_); return session_.seat(key); }
void GameService::net_link(const char *key, bool up) { Lock l(mu_); if (up) heard_ = millis(); session_.link(key, up, millis()); netRev_++; }

bool GameService::net_command(const char *key, const NetCmd &n, NetReply &r) {
    if (net_seat(key) != NetSeat::GUEST) { r = NetReply::CLOSED; return true; }
    Cmd c{};
    c.type = NET_GUEST;
    c.net = n;
    c.ticket = ++ticket_;
    xSemaphoreTake(done_, 0);   // un aviso que llegó tarde a la orden anterior
    if (xQueueSend(q_, &c, pdMS_TO_TICKS(20)) != pdTRUE) return false;
    for (uint32_t t0 = millis(), dt; (dt = millis() - t0) < NET_REPLY_MS;) {
        if (xSemaphoreTake(done_, pdMS_TO_TICKS(NET_REPLY_MS - dt)) != pdTRUE) return false;
        Lock l(mu_);
        if (answered_ == c.ticket) { r = reply_; return true; }
    }
    return false;
}

void GameService::net_step(const NetStep &st) {   // solo la tarea del motor cambia offer_ y core_: aquí se leen sin cerrojo
    if (st.act == NetDo::NONE) return;
    char guest[NAME_LEN];
    { Lock l(mu_); memcpy(guest, session_.guest_name(), NAME_LEN); }
    NewGameOpts o = offer_;
    if (st.act == NetDo::REMATCH) {   // con quien esté jugando ahora, aunque la partida viniera de un hueco
        const Snapshot &s = core_.snap();
        memcpy(o.name1, s.humanWhite ? s.name1 : s.name2, NAME_LEN);
        o.clockMin = core_.clock().minutes;
    }
    if (!net_apply(core_, st, o, guest)) Serial.println("[chess] orden de red sin efecto");
}

NetReply GameService::net_do(NetSide from, const NetCmd &c) {
    NetStep st;
    { Lock l(mu_); st = session_.command(from, c, core_.snap()); netRev_++; }
    net_step(st);
    return st.reply;
}

NetReply GameService::host_order(NetOrder o, const ce::Move &m) {
    NetCmd c;
    c.order = o;
    c.match = core_.snap().match;
    c.ply = core_.snap().plies;
    c.move = m;
    return net_do(NetSide::HOST, c);
}

// Hay otra partida en el tablero: si es en red, se vuelve a buscar con quién seguirla
void GameService::net_loaded() {
    Lock l(mu_);
    if (core_.snap().net) session_.reopen(); else session_.close();
    netRev_++;
}

// Si le toca a la CPU: el snapshot anterior ya mostró "piensa..."; ahora busca y publica la jugada.
void GameService::thinkIfNeeded() {
    if (!core_.cpuMayMove()) return;  // sin aviso de peligro pendiente
    { Lock l(mu_); if (session_.phase() != NetPhase::OFF) return; }   // se busca a alguien: si se cancela, sigue
    uint32_t t0 = millis();
    core_.cpuMove();
    uint32_t dt = millis() - t0;
    Serial.printf("[chess] CPU nivel %d: %lu ms\n", core_.snap().level, (unsigned long)dt);
    // Pausa mínima: los niveles bajos contestan en milisegundos y así parece que piensan; en los demás, da tiempo a ver
    // la jugada propia antes de una respuesta inmediata (forzada). Una orden nueva de la UI la interrumpe.
    const uint32_t minMs = core_.snap().level <= 2 ? 800 : 500;
    Cmd c;
    if (dt < minMs) xQueuePeek(q_, &c, pdMS_TO_TICKS(minMs - dt));
    publish();
}

void GameService::run() {
    // Escribir en la flash detiene los dos núcleos un momento: se espera a que la partida lleve un rato quieta, con la
    // animación de la última jugada (280 ms) ya terminada.
    const uint32_t QUIET_MS = 800, CLOCK_MS = 100;
    bool unsaved = false;
    uint32_t changed = 0;
    Cmd c;
    for (;;) {
        uint32_t idle = millis() - changed;
        uint32_t wait = !unsaved ? UINT32_MAX : idle < QUIET_MS ? QUIET_MS - idle : 0;
        if (core_.clockOn() && wait > CLOCK_MS) wait = CLOCK_MS;
        if (session_.phase() != NetPhase::OFF && wait > NET_TICK_MS) wait = NET_TICK_MS;
        bool got = xQueueReceive(q_, &c, wait == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(wait)) == pdTRUE;
        if (tick()) { unsaved = true; changed = millis(); }
        if (!got) {
            if (unsaved && millis() - changed >= QUIET_MS) { autosave(); unsaved = false; }
            continue;
        }
        unsaved = true;
        switch (c.type) {
            case NEW: core_.newGame(c.opts); net_loaded(); break;
            case MOVE: if (core_.snap().net) host_order(NetOrder::MOVE, c.move); else core_.humanMove(c.move); break;
            case UNDO: if (core_.snap().net) host_order(NetOrder::UNDO_ASK); else core_.undo(); break;
            case HINT:  // si ya hay otra orden esperando (jugó sin esperar a la pista), la pista sobra
                if (!uxQueueMessagesWaiting(q_)) core_.hint();
                if (uxQueueMessagesWaiting(q_)) continue;
                break;
            case CONFIRM: core_.confirm(); break;
            case RESIGN: if (core_.snap().net) host_order(NetOrder::RESIGN); else core_.resign(c.white); break;
            case SAVE: core_.saveSlot(c.slot); break;
            case LOAD: if (core_.loadSlot(c.slot)) net_loaded(); break;
            case RESUME: if (core_.resumeAuto()) net_loaded(); break;
            case NET_OPEN: { Lock l(mu_); offer_ = c.opts; session_.open(c.opts.humanWhite); netRev_++; } break;
            case NET_WAIT: if (core_.snap().net) net_loaded(); break;
            case NET_CLOSE: { Lock l(mu_); session_.close(); netRev_++; } break;
            case NET_ANSWER: {
                NetStep st;
                { Lock l(mu_); st = session_.answer(c.white, millis()); netRev_++; }
                net_step(st);
                break;
            }
            case NET_ORDER: host_order(c.net.order); break;
            case NET_GUEST: {
                NetReply r = net_do(NetSide::GUEST, c.net);
                { Lock l(mu_); reply_ = r; answered_ = c.ticket; }
                xSemaphoreGive(done_);
                break;
            }
            case DELETE_: core_.deleteSlot(c.slot); break;
        }
        publish();
        if (!uxQueueMessagesWaiting(q_)) thinkIfNeeded();  // con órdenes pendientes, primero se atienden
        changed = millis();
    }
}
