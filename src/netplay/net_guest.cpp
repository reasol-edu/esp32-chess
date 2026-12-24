#include "net_guest.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <lwip/sockets.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static const int DIAL_MS = 2000, REPLY_MS = 4000;
static const uint32_t SILENCE_MS = 25000, PING_MS = 4000, RETRY_MS = 1500, LOOK_MS = 3000;

// ── HTTP, lo justo ────────────────────────────────────────────────────────
static bool wait_fd(int fd, bool write, int ms) {
    fd_set s;
    FD_ZERO(&s);
    FD_SET(fd, &s);
    timeval t = {ms / 1000, (ms % 1000) * 1000};
    return select(fd + 1, write ? nullptr : &s, write ? &s : nullptr, nullptr, &t) > 0;
}

static int dial(uint32_t ip, uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(ip);
    int e = 0;
    socklen_t n = sizeof e;
    if (connect(fd, (sockaddr *)&a, sizeof a) && (errno != EINPROGRESS || !wait_fd(fd, true, DIAL_MS) || getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &n) || e)) { close(fd); return -1; }
    return fd;
}

static bool send_request(int fd, const NetGuest *, uint32_t ip, const char *method, const char *path, const char *body) {
    char h[BODY_MAX + 256];
    int n = snprintf(h, sizeof h, "%s %s HTTP/1.1\r\nHost: %u.%u.%u.%u\r\nX-Ajedrez: 1\r\nConnection: close\r\nContent-Length: %u\r\n\r\n%s", method, path,
                     (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip & 255), (unsigned)strlen(body), body);
    if (n <= 0 || n >= (int)sizeof h) return false;
    for (int k = 0; k < n;) {
        if (!wait_fd(fd, true, REPLY_MS)) return false;
        int w = send(fd, h + k, n - k, MSG_NOSIGNAL);
        if (w <= 0) return false;
        k += w;
    }
    return true;
}

// Petición corta. Devuelve la longitud del cuerpo si la respuesta es un 200, o -1.
static int request(uint32_t ip, uint16_t port, const char *method, const char *path, const char *body, char *out, size_t cap, uint32_t (*now)()) {
    int fd = dial(ip, port), res = -1;
    if (fd < 0) return -1;
    if (send_request(fd, nullptr, ip, method, path, body)) {
        size_t n = 0;
        for (uint32_t t0 = now(); now() - t0 < (uint32_t)REPLY_MS;) {
            if (!wait_fd(fd, false, 200)) continue;
            int k = n < cap - 1 ? recv(fd, out + n, cap - 1 - n, 0) : 0;
            if (k > 0) n += k;
            out[n] = 0;
            char *b = strstr(out, "\r\n\r\n"), *l = strstr(out, "Content-Length:");
            size_t head = b ? b + 4 - out : 0;
            if (b && l && l < b && n >= head + atoi(l + 15)) k = 0;   // entera: sin esperar a que cierre
            if (k > 0) continue;
            if (b && !strncmp(out + 8, " 200", 4)) { res = n - head; memmove(out, out + head, res + 1); }
            break;
        }
    }
    close(fd);
    return res;
}

// ── Desde fuera ───────────────────────────────────────────────────────────
typedef std::lock_guard<std::mutex> Guard;

void NetGuest::find(bool on) {
    Guard g(mu_);
    if (on && !finding_) nFound_ = 0;
    finding_ = on;
}

void NetGuest::add(uint32_t ip, bool byHand, uint16_t port) {
    Guard g(mu_);
    for (int i = 0; i < nFound_; i++) if (found_[i].ip == ip && found_[i].port == port) { found_[i].keep |= byHand; found_[i].misses = 0; return; }
    if (nFound_ == FOUND_MAX) return;
    FoundGame f;
    f.ip = ip;
    f.port = port;
    f.keep = byHand;
    f.next = now_();
    found_[nFound_++] = f;
}

int NetGuest::games(FoundGame *out, int max) {
    Guard g(mu_);
    int n = nFound_ < max ? nFound_ : max;
    for (int i = 0; i < n; i++) out[i] = found_[i];
    return n;
}

void NetGuest::join(uint32_t ip, const char *name, uint16_t port) {
    Guard g(mu_);
    joinTo_.ip = ip;
    joinTo_.port = port;
    name_sanitize(joinName_, name);
    wantJoin_ = true;
    wantLeave_ = false;
    nOrders_ = 0;
    view_ = GuestView();
    view_.state = GuestState::CALLING;
    for (int i = 0; i < nFound_; i++) if (found_[i].ip == ip && found_[i].port == port) memcpy(view_.host, found_[i].hello.host, NAME_LEN);
}

void NetGuest::order(NetOrder o, const ce::Move &m) {
    Guard g(mu_);
    if (view_.state != GuestState::PLAYING || nOrders_ == 4) return;
    NetCmd c;
    c.order = o;
    c.match = snap_.match;
    c.ply = snap_.plies;
    c.move = m;
    orders_[nOrders_++].cmd = c;
}

void NetGuest::leave() {
    Guard g(mu_);
    wantLeave_ = true;
    wantJoin_ = false;
    nOrders_ = 0;
    view_ = GuestView();   // para quien juega aquí, ya está fuera
}

GuestView NetGuest::view() { Guard g(mu_); return view_; }

bool NetGuest::poll(uint32_t &seen, Snapshot &out) {
    Guard g(mu_);
    if (!view_.board || seen == seq_) return false;
    seen = seq_;
    out = snap_;
    return true;
}

NetView NetGuest::net() {
    Guard g(mu_);
    NetView v = net_;
    v.linked = view_.state == GuestState::PLAYING;
    if (view_.state != GuestState::PLAYING) { v.undoAsker = v.undoRefused = NetSide::NONE; v.rematch[0] = v.rematch[1] = false; }
    if (view_.state == GuestState::ENDED) v.phase = NetPhase::OFF;
    return v;
}

void NetGuest::clock(ClockState &c, bool &running) {
    Guard g(mu_);
    c = snap_.clock;
    running = running_ && view_.state == GuestState::PLAYING;
    if (!running) return;
    int32_t &l = c.left[snap_.whiteToMove ? 0 : 1];
    l -= (int32_t)(now_() - clockAt_);
    if (l < 0) l = 0;   // quién pierde por tiempo lo decide el anfitrión
}

// ── Desde la tarea ────────────────────────────────────────────────────────
void NetGuest::set(GuestState s, GuestEnd e) {
    Guard g(mu_);
    if (wantLeave_ || wantJoin_) return;   // ya no le interesa: lo que cuenta es lo siguiente
    if (view_.state == GuestState::PLAYING && s != GuestState::PLAYING) {   // se congela el reloj donde iba
        if (running_) snap_.clock.left[snap_.whiteToMove ? 0 : 1] -= (int32_t)(now_() - clockAt_);
        running_ = false;
    }
    view_.state = s;
    view_.end = e;
}

void NetGuest::hang_up() {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    len_ = 0;
    headed_ = false;
}

void NetGuest::finish(GuestEnd e) {
    hang_up();
    key_[0] = 0;
    set(GuestState::ENDED, e);
}

bool NetGuest::send_cmd(NetVerb v, const NetCmd &c, ReplyMsg &r) {
    char b[BODY_MAX], out[512];
    if (!cmd_json(key_, v, c, b, sizeof b)) return false;
    int n = request(at_.ip, at_.port, "POST", "/api/cmd", b, out, sizeof out, now_);
    return n >= 0 && parse_reply(out, n, r);
}

void NetGuest::do_join(const Addr &a, const char *name) {
    hang_up();
    at_ = a;
    key_[0] = 0;
    char b[BODY_MAX], out[512];
    ReplyMsg r;
    int n = join_json(name, b, sizeof b) ? request(a.ip, a.port, "POST", "/api/join", b, out, sizeof out, now_) : -1;
    if (n < 0 || !parse_reply(out, n, r)) { finish(GuestEnd::NO_ANSWER); return; }
    if (r.api) { { Guard g(mu_); view_.api = r.api; } finish(GuestEnd::API); return; }
    if (r.r != NetReply::OK || !r.key[0]) { finish(r.r == NetReply::BUSY ? GuestEnd::BUSY : r.r == NetReply::DENIED ? GuestEnd::REFUSED_BEFORE : GuestEnd::CLOSED); return; }
    memcpy(key_, r.key, NET_KEY_LEN);
    set(GuestState::ASKING);
    retry_ = now_();
}

void NetGuest::reopen() {
    ReplyMsg r;
    retry_ = now_() + RETRY_MS;
    if (!send_cmd(NetVerb::PING, NetCmd{NetOrder::LEAVE}, r)) return;
    if (r.r == NetReply::CLOSED) { finish(GuestEnd::CLOSED); return; }
    char path[80];
    snprintf(path, sizeof path, "/api/events?c=pantalla&p=%s", key_);
    fd_ = dial(at_.ip, at_.port);
    len_ = 0;
    headed_ = false;
    if (fd_ >= 0 && !send_request(fd_, this, at_.ip, "GET", path, "")) hang_up();
    heard_ = pinged_ = now_();
}

void NetGuest::event(char *name, char *data, size_t n) {
    heard_ = now_();
    if (!strcmp(name, "no")) finish(GuestEnd::REFUSED);
    else if (!strcmp(name, "end") || !strcmp(name, "other")) finish(GuestEnd::CLOSED);
    else if (!strcmp(name, "off")) { hang_up(); retry_ = now_() + RETRY_MS; }
    if (name[0] || !n) return;
    NetView v;
    bool run;
    if (!parse_player(data, n, tmp_, v, run)) return;
    Guard g(mu_);
    if (wantLeave_ || wantJoin_) return;
    // El reloj no cuenta como cambio: se pregunta aparte
    ClockState c = tmp_.clock;
    tmp_.clock = snap_.clock;
    if (!view_.board || memcmp(&tmp_, &snap_, sizeof tmp_)) seq_++;
    snap_ = tmp_;
    snap_.clock = c;
    net_ = v;
    running_ = run;
    clockAt_ = now_();
    memcpy(view_.host, v.guest, NAME_LEN);
    view_.state = GuestState::PLAYING;
    view_.board = true;
}

void NetGuest::listen() {
    if (!wait_fd(fd_, false, 100)) return;
    int k = recv(fd_, buf_ + len_, sizeof buf_ - 1 - len_, 0);
    if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
    if (k <= 0) { hang_up(); retry_ = now_() + 300; return; }
    len_ += k;
    buf_[len_] = 0;
    for (;;) {
        char *e = strstr(buf_, headed_ ? "\n\n" : "\r\n\r\n");
        if (!e) break;
        const size_t used = e - buf_ + (headed_ ? 2 : 4);
        if (!headed_) {
            if (strncmp(buf_ + 8, " 200", 4)) { hang_up(); retry_ = now_() + RETRY_MS; return; }
            headed_ = true;
        } else {   // "data:{…}" o "event:x\ndata:"
            *e = 0;
            char none[1] = "", *name = none, *data = buf_;
            if (!strncmp(data, "event:", 6)) { name = data + 6; data = strchr(name, '\n'); if (data) *data++ = 0; }
            if (data && !strncmp(data, "data:", 5)) event(name, data + 5, strlen(data + 5));
            if (fd_ < 0) return;   // ese mensaje cerraba la conexión
        }
        len_ -= used;
        memmove(buf_, buf_ + used, len_ + 1);
    }
    if (len_ >= sizeof buf_ - 1) { hang_up(); retry_ = now_() + RETRY_MS; }   // no es de los nuestros
}

// Pregunta a uno de los aparatos encontrados. false: a ninguno le toca todavía
bool NetGuest::look() {
    Addr a;
    {
        Guard g(mu_);
        int best = -1;
        for (int i = 0; i < nFound_; i++) if ((int32_t)(now_() - found_[i].next) >= 0 && (best < 0 || (int32_t)(found_[i].next - found_[best].next) < 0)) best = i;
        if (best < 0) return false;
        found_[best].next = now_() + LOOK_MS;
        a.ip = found_[best].ip;
        a.port = found_[best].port;
    }
    char out[768];
    HelloMsg h;
    int n = request(a.ip, a.port, "GET", "/api/hello", "", out, sizeof out, now_);
    bool ok = n > 0 && parse_hello(out, n, h);
    Guard g(mu_);
    for (int i = 0; i < nFound_; i++) {
        FoundGame &f = found_[i];
        if (f.ip != a.ip || f.port != a.port) continue;
        f.next = now_() + LOOK_MS;
        if (ok) { f.answered = true; f.misses = 0; f.hello = h; }
        else if (++f.misses >= 3) {
            f.answered = false;
            if (!f.keep) { for (int k = i; k + 1 < nFound_; k++) found_[k] = found_[k + 1]; nFound_--; }
        }
        break;
    }
    return true;
}

bool NetGuest::out_of_time() {   // a cero, el anfitrión solo espera a saber que seguimos aquí
    ClockState c;
    bool run;
    clock(c, run);
    Guard g(mu_);
    return run && snap_.whiteToMove == snap_.humanWhite && c.left[snap_.whiteToMove ? 0 : 1] <= 0;
}

bool NetGuest::step() {
    bool in, out, some;
    Addr to;
    char name[NAME_LEN];
    Order o;
    {
        Guard g(mu_);
        in = wantJoin_;
        out = wantLeave_;
        to = joinTo_;
        memcpy(name, joinName_, NAME_LEN);
        wantJoin_ = wantLeave_ = false;
    }
    ReplyMsg r;
    if ((out || in) && key_[0]) {   // a quien se deja plantado se le avisa
        const bool seated = send_cmd(NetVerb::PING, NetCmd{NetOrder::LEAVE}, r) && r.r != NetReply::CLOSED;
        if (seated && !(send_cmd(NetVerb::ORDER, NetCmd{NetOrder::LEAVE}, r) && r.r == NetReply::OK)) send_cmd(NetVerb::CANCEL, NetCmd{NetOrder::LEAVE}, r);
        key_[0] = 0;
    }
    if (out) { hang_up(); return true; }
    if (in) { do_join(to, name); return true; }
    if (!key_[0]) {
        return finding_ && look();
    }
    if (fd_ < 0) {
        if ((int32_t)(now_() - retry_) < 0) return false;
        if (view().state == GuestState::PLAYING) set(GuestState::LOST);
        reopen();
        return true;
    }
    listen();
    if (fd_ < 0) return true;
    { Guard g(mu_); some = nOrders_ > 0; if (some) o = orders_[0]; }
    if (some) {
        bool done = false;
        for (int i = 0; i < 3 && !done; i++) done = send_cmd(NetVerb::ORDER, o.cmd, r);   // repetirla no hace nada: el otro sabe si ya estaba hecha
        { Guard g(mu_); if (nOrders_) { for (int k = 0; k + 1 < nOrders_; k++) orders_[k] = orders_[k + 1]; nOrders_--; } }
        pinged_ = now_();
        if (!done) { hang_up(); retry_ = now_(); return true; }
        if (r.r == NetReply::CLOSED) { finish(GuestEnd::CLOSED); return true; }
    }
    if (now_() - pinged_ > (out_of_time() ? 700 : PING_MS)) {
        pinged_ = now_();
        if (send_cmd(NetVerb::PING, NetCmd{NetOrder::LEAVE}, r) && r.r == NetReply::CLOSED) { /* el motivo llega por los eventos */ }
    }
    if (now_() - heard_ > SILENCE_MS) { hang_up(); retry_ = now_(); }
    return true;
}
