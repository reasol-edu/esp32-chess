#include "srv_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t REPLY_MS = 8000, SILENCE_MS = 25000, PING_MS = 4000, PAIR_MS = 2500;
typedef std::lock_guard<std::mutex> Guard;
static void put(char *out, size_t cap, const char *in) { snprintf(out, cap, "%s", in); }

// ── Desde fuera ───────────────────────────────────────────────────────────
void SrvClient::start(const SrvAddr &a, const char *token) {
    Guard g(mu_);
    on_ = restart_ = true;
    newAddr_ = a;
    put(newToken_, sizeof newToken_, token);
    ask_ = Ask::NONE;
    nOrders_ = 0;
    ended_ = false;
    const uint32_t f = view_.failSeq;
    view_ = SrvView();
    view_.failSeq = f;
    view_.state = SrvState::CALLING;
    view_.addr = a;
}

void SrvClient::stop() {
    Guard g(mu_);
    on_ = false;
    ask_ = Ask::NONE;
    nOrders_ = 0;
    const uint32_t f = view_.failSeq;
    view_ = SrvView();
    view_.failSeq = f;
}

SrvView SrvClient::view() { Guard g(mu_); return view_; }

bool SrvClient::list(uint32_t &seen, SrvList &out) {
    Guard g(mu_);
    if (seen == listSeq_) return false;
    seen = listSeq_;
    out = list_;
    return true;
}

void SrvClient::ask(Ask a, const char *arg) {
    Guard g(mu_);
    if (!on_) return;
    ask_ = a;
    put(arg_, sizeof arg_, arg);
    view_.busy = true;
    if (a == Ask::LEAVE) {   // para quien juega aquí, ya está fuera
        nOrders_ = 0;
        view_.state = SrvState::LOBBY;
        view_.lost = ended_ = false;
        game_ = SrvGame();
    }
}

void SrvClient::create(const SrvNew &o) { { Guard g(mu_); new_ = o; } ask(Ask::CREATE); }

bool SrvClient::take_token(char out[SRV_TOKEN_LEN]) {
    Guard g(mu_);
    if (!saveToken_) return false;
    saveToken_ = false;
    memcpy(out, token_, SRV_TOKEN_LEN);
    return true;
}

bool SrvClient::board() { Guard g(mu_); return view_.state == SrvState::GAME; }

GuestView SrvClient::guest() {
    Guard g(mu_);
    GuestView v;
    if (view_.state != SrvState::GAME) return v;
    v.board = true;
    v.state = ended_ ? GuestState::ENDED : view_.lost ? GuestState::LOST : GuestState::PLAYING;
    if (ended_) v.end = GuestEnd::CLOSED;
    memcpy(v.host, net_.guest, NAME_LEN);
    return v;
}

bool SrvClient::poll(uint32_t &seen, Snapshot &out) {
    Guard g(mu_);
    if (view_.state != SrvState::GAME || seen == seq_) return false;
    seen = seq_;
    out = snap_;
    return true;
}

NetView SrvClient::net() {
    Guard g(mu_);
    NetView v = net_;
    v.linked = view_.state == SrvState::GAME && !view_.lost && !ended_;
    if (!v.linked) { v.undoAsker = v.undoRefused = v.drawAsker = NetSide::NONE; v.rematch[0] = v.rematch[1] = v.canClaim = v.canDraw = v.drawRefused = false; }
    if (ended_) v.phase = NetPhase::OFF;
    return v;
}

void SrvClient::clock(ClockState &c, bool &running) {
    Guard g(mu_);
    c = snap_.clock;
    running = game_.run && !view_.lost && !ended_;
    if (!running) return;
    int32_t &l = c.left[snap_.whiteToMove ? 0 : 1];
    l -= (int32_t)(now_() - clockAt_);
    if (l < 0) l = 0;   // quién pierde por tiempo lo decide el servidor
}

void SrvClient::order(NetOrder o, const ce::Move &m) {
    Guard g(mu_);
    if (view_.state != SrvState::GAME || view_.lost || ended_ || nOrders_ == 4) return;
    orders_[nOrders_++] = {o, game_.v, m};
}

// ── Desde la tarea ────────────────────────────────────────────────────────
void SrvClient::fail(SrvFail f, bool fatal) {
    Guard g(mu_);
    if (!on_ || restart_) return;
    view_.fail = f;
    view_.failSeq++;
    if (fatal) view_.state = SrvState::FAILED;
}

void SrvClient::go(SrvState s) {
    Guard g(mu_);
    if (!on_ || restart_) return;
    view_.state = s;
    view_.lost = false;
    if (s != SrvState::PAIRING && s != SrvState::WAITING) view_.code[0] = 0;
}

void SrvClient::set_token(const char *t) {
    Guard g(mu_);
    if (!on_ || restart_ || !strcmp(token_, t)) return;
    put(token_, sizeof token_, t);
    saveToken_ = true;
}

// Petición corta por una conexión que se reutiliza: abrir otra cifrada cuesta medio segundo. Todas se pueden repetir sin daño.
int SrvClient::call(const char *method, const char *path, const char *body) {
    static_assert(sizeof body_ >= 900, "cabeceras, clave y cuerpo");
    const size_t n = http_request(body_, sizeof body_, addr_, method, path, token_, body);
    if (!n) return -1;
    for (int turn = 0; turn < 2; turn++) {
        const bool old = cmd_.up();
        if (!old && !cmd_.open(addr_)) return -1;
        HttpReader h;
        size_t len = 0;
        bool shut = !cmd_.write(body_, n);
        for (uint32_t t0 = now_(); !shut && !h.done() && !h.bad() && now_() - t0 < REPLY_MS;) {
            const int k = cmd_.read(in_, sizeof in_, 200);
            if (k < 0) { shut = true; break; }
            char part[sizeof in_];
            const size_t w = h.feed(in_, k, part), room = sizeof ans_ - 1 - len;
            memcpy(ans_ + len, part, w < room ? w : room);
            len += w < room ? w : room;
        }
        ans_[len] = 0;
        if (h.done()) { if (!h.keep()) cmd_.close(); return h.status(); }
        cmd_.close();
        if (h.head() && shut && h.status()) return h.status();   // sin longitud: acaba al cerrarse
        if (!old) return -1;                                      // la reutilizada podía estar muerta; una nueva, no
    }
    return -1;
}

SrvFail SrvClient::why(int status) {
    if (status < 0) return cmd_.fail() == LinkFail::CERT ? SrvFail::CERT : SrvFail::NO_ANSWER;
    char e[24] = "";
    srv_field(ans_, strlen(ans_), "error", e, sizeof e);
    static const struct { const char *t; SrvFail f; } T[] = {{"no_guests", SrvFail::NO_GUESTS}, {"name", SrvFail::NAME}, {"expired", SrvFail::EXPIRED}, {"taken", SrvFail::TAKEN}, {"busy", SrvFail::BUSY},
        {"many", SrvFail::MANY}, {"not_found", SrvFail::GONE}, {"users", SrvFail::USERS}, {"slow_down", SrvFail::SLOW}, {"change", SrvFail::PASSWORD}};
    for (auto &x : T) if (!strcmp(e, x.t)) return x.f;
    return SrvFail::OTHER;
}

// Quién soy y qué servidor es
void SrvClient::hello() {
    const int st = call("GET", "me", "");
    SrvMe me;
    const bool ours = st == 200 && srv_parse_me(ans_, strlen(ans_), me);
    if (!ours) {
        const bool again = st < 0 && cmd_.fail() != LinkFail::CERT;
        fail(st < 0 ? why(st) : SrvFail::NOT_OURS, true);
        retry_ = now_() + (again ? 5000 : 30000);   // por si vuelve
        return;
    }
    {
        Guard g(mu_);
        if (!on_ || restart_) return;
        put(view_.server, sizeof view_.server, me.server);
        view_.guests = me.guests;
        view_.guest = me.guest;
        put(view_.name, sizeof view_.name, me.name);
    }
    tries_ = 0;
    if (me.api != SRV_API) { retry_ = now_() + 30000; return fail(me.api > SRV_API ? SrvFail::OLDER : SrvFail::NEWER, true); }
    if (me.setup) { retry_ = now_() + 5000; return fail(SrvFail::SETUP, true); }
    if (me.known && me.change) { retry_ = now_() + 5000; return fail(SrvFail::PASSWORD, true); }
    if (!me.known) { set_token(""); live_.close(); id_[0] = 0; return go(SrvState::GATE); }
    if (!id_[0]) go(SrvState::LOBBY);
    retry_ = now_();
}

void SrvClient::lobby() {
    live_.close();
    id_[0] = 0;
    retry_ = now_();
    go(SrvState::LOBBY);
}

void SrvClient::sit(const char *id) {
    live_.close();
    put(id_, sizeof id_, id);
    retry_ = now_();
}

void SrvClient::do_ask(Ask a, const char *arg, const SrvNew &n) {
    char b[160] = "", p[64], id[SRV_ID_LEN] = "";
    int st = 200;
    switch (a) {
        case Ask::GUEST: {
            char t[SRV_TOKEN_LEN];
            if (!srv_name_json(arg, b, sizeof b)) break;
            set_token("");
            st = call("POST", "guest", b);
            if (st == 200 && srv_field(ans_, strlen(ans_), "token", t, sizeof t)) { set_token(t); hello(); }
            else fail(why(st));
            break;
        }
        case Ask::PAIR:
            st = call("POST", "device", "{}");
            if (st == 200 && srv_field(ans_, strlen(ans_), "poll", poll_, sizeof poll_) && srv_field(ans_, strlen(ans_), "code", id, 8)) {
                polled_ = now_();
                Guard g(mu_);
                if (on_ && !restart_) { view_.state = SrvState::PAIRING; put(view_.code, sizeof view_.code, id); }
            } else fail(why(st));
            break;
        case Ask::BACK:
            if (view().state == SrvState::PAIRING) go(SrvState::GATE);
            else if (id_[0]) { snprintf(p, sizeof p, "games/%s", id_); call("DELETE", p, ""); lobby(); }
            break;
        case Ask::LOGOUT:
            call("DELETE", "session", "");
            set_token("");
            live_.close();
            id_[0] = 0;
            hello();
            break;
        case Ask::CREATE:
            srv_new_json(n, b, sizeof b);
            st = call("POST", "games", b);
            if ((st == 201 || st == 409) && srv_field(ans_, strlen(ans_), "id", id, sizeof id)) sit(id);   // 409: ya tenía una a medias; se abre esa
            if (st != 201) fail(why(st));
            break;
        case Ask::CODE:
            for (const char *c = arg; *c; c++) if (!strchr("abcdefghijklmnopqrstuvwxyz0123456789", *c)) { fail(SrvFail::NO_CODE); return; }
            snprintf(p, sizeof p, "codes/%s", arg);
            st = call("GET", p, "");
            if (st != 200 || !srv_field(ans_, strlen(ans_), "id", id, sizeof id)) { fail(st == 404 ? SrvFail::NO_CODE : why(st)); break; }
            arg = id;
            // fallthrough
        case Ask::JOIN:
            snprintf(p, sizeof p, "games/%s/join", arg);
            st = call("POST", p, "");
            if (st == 200) sit(arg); else fail(why(st));
            break;
        case Ask::OPEN: sit(arg); break;
        case Ask::LEAVE: lobby(); break;
        case Ask::NONE: break;
    }
    if (st == 401) hello();
}

// Abre la conexión en directo: la de la lista o la de la partida
void SrvClient::dial() {
    char p[64];
    if (id_[0]) snprintf(p, sizeof p, "games/%s/events", id_); else snprintf(p, sizeof p, "lobby/events?max=%d", SRV_ROWS_EACH);
    const size_t n = http_request(body_, sizeof body_, addr_, "GET", p, token_, "");
    head_.reset();
    sse_.reset();
    if (!n || !live_.open(addr_) || !live_.write(body_, n)) return gone();
    heard_ = pinged_ = now_();
}

// Se ha cortado. ¿Es la conexión, o es que ya no se puede?
void SrvClient::gone() {
    live_.close();
    { Guard g(mu_); if (on_ && !restart_ && ++tries_ > 1) view_.lost = true; }
    const uint32_t wait = tries_ < 6 ? 400u << (tries_ < 1 ? 0 : tries_ - 1) : 10000;
    retry_ = now_() + wait;
    if (tries_ < 2) return;   // la primera vez se vuelve a llamar sin más
    const int st = call("GET", "me", "");
    SrvMe me;
    if (st != 200 || !srv_parse_me(ans_, strlen(ans_), me)) return;
    if (!me.known || me.change || me.api != SRV_API) { Guard g(mu_); if (view_.state == SrvState::GAME) ended_ = true; }
    if (!me.known || me.change || me.api != SRV_API) { live_.close(); id_[0] = 0; return hello(); }
    retry_ = now_();
}

void SrvClient::event(const char *name, char *data, size_t n) {
    heard_ = now_();
    if (tries_) { tries_ = 0; Guard g(mu_); view_.lost = false; }
    if (!strcmp(name, "gone")) {   // la han retirado
        live_.close();
        lobby();
        return fail(SrvFail::GONE);
    }
    if (name[0]) return;
    if (!id_[0]) {
        if (!srv_parse_list(data, n, tmpList_)) return;
        Guard g(mu_);
        list_ = tmpList_;
        listSeq_++;
        return;
    }
    NetView v;
    SrvGame gm;
    if (!srv_parse_game(data, n, tmp_, v, gm) || strcmp(gm.id, id_)) return;
    if (gm.next[0] && !v.watching && tmp_.over) return sit(gm.next);   // empieza la revancha
    Guard g(mu_);
    if (!on_ || restart_ || ask_ == Ask::LEAVE) return;
    if (gm.waiting) {
        view_.state = SrvState::WAITING;
        view_.minutes = gm.minutes;
        put(view_.code, sizeof view_.code, gm.code);
        return;
    }
    const bool first = view_.state != SrvState::GAME;
    ClockState c = tmp_.clock;   // el reloj no cuenta como cambio: se pregunta aparte
    tmp_.clock = snap_.clock;
    if (first || memcmp(&tmp_, &snap_, sizeof tmp_)) seq_++;
    snap_ = tmp_;
    snap_.clock = c;
    net_ = v;
    game_ = gm;
    clockAt_ = now_();
    ended_ = false;
    view_.state = SrvState::GAME;
    view_.code[0] = 0;
}

void SrvClient::listen() {
    const int k = live_.read(in_, sizeof in_, 100);
    if (k < 0) return gone();
    if (k > 0) {
        char part[sizeof in_];
        const bool was = head_.head();
        const size_t w = head_.feed(in_, k, part);
        if (!was && head_.head() && head_.status() != 200) {
            const int st = head_.status();
            live_.close();
            if (st == 404 && id_[0]) {   // ya no está, o no se puede mirar
                bool playing;
                { Guard g(mu_); playing = view_.state == SrvState::GAME; if (playing) ended_ = true; }
                retry_ = now_() + 30000;
                if (!playing) { lobby(); fail(SrvFail::GONE); }
                return;
            }
            tries_ = tries_ < 2 ? 2 : tries_;
            return gone();
        }
        sse_.feed(part, w, on_event, this);
        if (head_.done() || head_.bad()) return gone();
    }
    if (live_.up() && now_() - heard_ > SILENCE_MS) gone();
}

bool SrvClient::out_of_time() {   // a cero, el servidor solo espera a saber que seguimos aquí
    ClockState c;
    bool run;
    clock(c, run);
    Guard g(mu_);
    return run && !net_.watching && snap_.whiteToMove == snap_.humanWhite && c.left[snap_.whiteToMove ? 0 : 1] <= 0;
}

bool SrvClient::step() {
    Ask a;
    char arg[NAME_LEN];
    SrvNew n;
    SrvState state;
    bool restart;
    {
        Guard g(mu_);
        restart = restart_;
        restart_ = false;
        if (!on_) a = Ask::NONE;
        else { a = ask_; ask_ = Ask::NONE; }
        memcpy(arg, arg_, sizeof arg);
        n = new_;
        state = on_ ? view_.state : SrvState::OFF;
        if (restart) { addr_ = newAddr_; memcpy(token_, newToken_, sizeof token_); saveToken_ = false; }
    }
    if (restart || state == SrvState::OFF) {
        live_.close();
        cmd_.close();
        id_[0] = 0;
        tries_ = 0;
        retry_ = now_();
        if (state == SrvState::OFF) return false;
    }
    if (a != Ask::NONE) {
        do_ask(a, arg, n);
        Guard g(mu_);
        if (ask_ == Ask::NONE) view_.busy = false;
        return true;
    }
    const bool due = (int32_t)(now_() - retry_) >= 0;
    if (state == SrvState::CALLING || state == SrvState::FAILED) { if (!due) return false; hello(); return true; }
    if (state == SrvState::GATE) return false;
    if (state == SrvState::PAIRING) {
        if (now_() - polled_ < PAIR_MS) return false;
        polled_ = now_();
        char b[SRV_TOKEN_LEN + 16], t[SRV_TOKEN_LEN], r[8] = "";
        snprintf(b, sizeof b, "{\"poll\":\"%s\"}", poll_);
        const int st = call("POST", "device/poll", b);
        if (st == 200 && srv_field(ans_, strlen(ans_), "r", r, sizeof r) && !strcmp(r, "ok") && srv_field(ans_, strlen(ans_), "token", t, sizeof t)) { set_token(t); hello(); }
        else if (st == 404) { go(SrvState::GATE); fail(SrvFail::EXPIRED); }
        return true;
    }
    if (!live_.up()) {
        if (!due) return false;
        dial();
        return true;
    }
    listen();
    if (!id_[0] || !live_.up()) return true;
    Order o;
    bool some, watching;
    { Guard g(mu_); some = nOrders_ > 0; if (some) o = orders_[0]; watching = net_.watching && state == SrvState::GAME; }
    char p[64], b[96];
    if (some) {
        snprintf(p, sizeof p, "games/%s/cmd", id_);
        int st = -1;
        if (srv_cmd_json(o.what, o.v, o.move, b, sizeof b)) for (int i = 0; i < 3 && st < 0; i++) st = call("POST", p, b);   // repetirla no hace nada
        { Guard g(mu_); if (nOrders_) { for (int k = 0; k + 1 < nOrders_; k++) orders_[k] = orders_[k + 1]; nOrders_--; } seq_ += st != 200; }   // si no ha llegado, que la pantalla vuelva a lo que hay
        pinged_ = now_();
        if (st < 0) gone();
        else if (st != 200) fail(why(st));
        return true;
    }
    if (!watching && now_() - pinged_ > (out_of_time() ? 700 : PING_MS)) {
        pinged_ = now_();
        snprintf(p, sizeof p, "games/%s/ping", id_);
        call("POST", p, "{}");
    }
    return true;
}
