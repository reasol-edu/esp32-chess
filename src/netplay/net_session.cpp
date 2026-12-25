#include "net_session.h"
#include <string.h>

static NetStep say(NetReply r) { NetStep s; s.reply = r; return s; }
static bool host_white(const Snapshot &s) { return s.humanWhite; }

uint32_t NetSession::new_match() {
    uint32_t m = 0;
    while (!m) random_(&m, sizeof m);
    return m;
}

void NetSession::open(bool hostWhite) {
    close();
    phase_ = NetPhase::OPEN;
    hostWhite_ = hostWhite;
    fresh_ = true;
}

void NetSession::reopen() {
    close();
    phase_ = NetPhase::OPEN;
    fresh_ = false;
}

void NetSession::close() {
    phase_ = NetPhase::OFF;
    guest_ = ask_ = Peer();
    undo_ = refused_ = Mark();
    denied_ = false;
}

// ── Pedir sitio ───────────────────────────────────────────────────────────
// También se puede pedir con el sitio ocupado si su dueño se ha cortado: quien cierra el navegador o reinicia su aparato pierde la
// clave, y así vuelve a entrar. Sigue decidiéndolo el anfitrión.
NetReply NetSession::join(const char *name, uint32_t who, uint32_t now, char key[NET_KEY_LEN]) {
    key[0] = 0;
    if (phase_ == NetPhase::OFF) return NetReply::CLOSED;
    if (phase_ == NetPhase::PLAYING && guest_.up) return NetReply::BUSY;
    if (denied_ && deniedWho_ == who && now - deniedAt_ < NET_DENIED_MS) return NetReply::DENIED;
    if (asking() && ask_.who != who) return NetReply::BUSY;   // si es el mismo aparato, su petición nueva sustituye a la anterior
    uint8_t r[(NET_KEY_LEN - 1) / 2];
    random_(r, sizeof r);
    ask_ = Peer();
    for (size_t i = 0; i < sizeof r; i++) {
        ask_.key[2 * i] = "0123456789abcdef"[r[i] >> 4];
        ask_.key[2 * i + 1] = "0123456789abcdef"[r[i] & 15];
    }
    ask_.key[NET_KEY_LEN - 1] = 0;
    name_sanitize(ask_.name, name);
    ask_.who = who;
    ask_.at = now;
    memcpy(key, ask_.key, NET_KEY_LEN);
    return NetReply::OK;
}

NetStep NetSession::answer(bool yes, uint32_t now) {
    if (!asking()) return say(NetReply::NOT_NOW);   // se cansó de esperar
    NetStep s;
    if (!yes) {
        denied_ = true;
        deniedWho_ = ask_.who;
        deniedAt_ = now;
        ask_ = Peer();
        return s;
    }
    guest_ = ask_;
    ask_ = Peer();
    if (!guest_.up) guest_.at = now;
    phase_ = NetPhase::PLAYING;
    undo_ = refused_ = Mark();
    s.act = fresh_ ? NetDo::START : NetDo::ATTACH;
    s.match = new_match();
    s.white = hostWhite_;
    fresh_ = false;   // si se corta y entra otra vez, es para seguir esta
    return s;
}

NetSeat NetSession::seat(const char *key) const {
    if (!key || strlen(key) != NET_KEY_LEN - 1) return NetSeat::NONE;   // descarta también las claves vacías de un sitio libre
    if (!strcmp(key, guest_.key)) return NetSeat::GUEST;
    return !strcmp(key, ask_.key) ? NetSeat::ASKING : NetSeat::NONE;
}

void NetSession::cancel(const char *key) {
    if (seat(key) == NetSeat::ASKING) ask_ = Peer();
}

void NetSession::link(const char *key, bool up, uint32_t now) {
    NetSeat st = seat(key);
    if (st == NetSeat::NONE) return;
    Peer &p = st == NetSeat::GUEST ? guest_ : ask_;
    if (p.up != up) p.at = now;
    p.up = up;
    if (st == NetSeat::GUEST && up) ask_ = Peer();   // ha vuelto: el sitio ya no se puede pedir
}

void NetSession::tick(uint32_t now) {
    if (asking() && !ask_.up && now - ask_.at >= NET_ASK_LOST_MS) ask_ = Peer();
    if (denied_ && now - deniedAt_ >= NET_DENIED_MS) denied_ = false;
}

// ── Órdenes ───────────────────────────────────────────────────────────────
NetSide NetSession::undo_asker(const Snapshot &s) const { return at(undo_, s) ? undo_.side : NetSide::NONE; }
NetSide NetSession::undo_refused(const Snapshot &s) const { return at(refused_, s) ? refused_.side : NetSide::NONE; }
bool NetSession::wants_rematch(NetSide side, const Snapshot &s) const {
    return side != NetSide::NONE && s.over && s.match && rematch_ == s.match && wants_[side == NetSide::GUEST];
}

NetStep NetSession::undo(const NetCmd &c, NetSide from, const Snapshot &s) {
    if (c.ply != s.plies) return say(NetReply::STALE);
    NetSide other = from == NetSide::HOST ? NetSide::GUEST : NetSide::HOST, asker = undo_asker(s);
    if (c.order == NetOrder::UNDO_ASK) {
        bool white = (from == NetSide::HOST) == host_white(s);
        if (asker == from) return say(NetReply::REPEATED);
        if (s.plies < (s.whiteToMove == white ? 2 : 1)) return say(NetReply::NOT_NOW);   // no ha jugado nada que retirar
        if (at(refused_, s) && refused_.side == from) return say(NetReply::NOT_NOW);
        if (asker != other) {
            undo_.side = from;
            undo_.match = s.match;
            undo_.ply = s.plies;
            return NetStep();
        }
        // los dos lo han pedido a la vez: están de acuerdo
    } else {
        if (asker != other) return say(NetReply::NOT_NOW);
        if (c.order == NetOrder::UNDO_NO) {
            refused_ = undo_;
            undo_ = Mark();
            return NetStep();
        }
    }
    undo_ = refused_ = Mark();   // la partida cambia de rumbo: lo dicho antes ya no cuenta
    rematch_ = 0;
    NetStep r;
    r.act = NetDo::UNDO;
    r.white = (other == NetSide::HOST) == host_white(s);
    r.ply = s.plies;
    return r;
}

NetStep NetSession::command(NetSide from, const NetCmd &c, const Snapshot &s) {
    if (from == NetSide::NONE || phase_ != NetPhase::PLAYING) return say(NetReply::CLOSED);
    if (c.order > NetOrder::LEAVE) return say(NetReply::NOT_NOW);
    if (c.order == NetOrder::LEAVE) {   // vale siempre: no depende de la posición
        if (from == NetSide::HOST) { close(); return NetStep(); }
        char name[NAME_LEN];
        memcpy(name, guest_.name, NAME_LEN);
        guest_ = Peer();
        memcpy(guest_.name, name, NAME_LEN);
        undo_ = refused_ = Mark();
        phase_ = NetPhase::OPEN;
        fresh_ = s.over;                // terminada no hay nada que seguir: el siguiente empieza otra
        hostWhite_ = host_white(s);
        return NetStep();
    }
    if (!s.match || c.match != s.match) return say(NetReply::STALE);
    const bool white = (from == NetSide::HOST) == host_white(s);
    NetStep r;
    switch (c.order) {
        case NetOrder::MOVE: {
            if (c.ply == s.plies - 1 && s.hasLast && s.last == c.move && s.whiteToMove != white) return say(NetReply::REPEATED);
            if (c.ply != s.plies) return say(NetReply::STALE);
            if (s.over || s.whiteToMove != white) return say(NetReply::NOT_NOW);
            bool legal = false;
            for (int i = 0; i < s.nLegal; i++) legal |= s.legal[i] == c.move;
            if (!legal) return say(NetReply::ILLEGAL);
            r.act = NetDo::MOVE;
            r.move = c.move;
            r.ply = c.ply;
            return r;
        }
        case NetOrder::RESIGN:
            if (s.resigned == (white ? 1 : 2)) return say(NetReply::REPEATED);
            if (s.over || !s.plies) return say(NetReply::NOT_NOW);
            r.act = NetDo::RESIGN;
            r.white = white;
            return r;
        case NetOrder::REMATCH:
            if (rematched_ == s.match) return say(NetReply::REPEATED);   // ya está en marcha
            if (!s.over) return say(NetReply::NOT_NOW);
            if (rematch_ != s.match) { rematch_ = s.match; wants_[0] = wants_[1] = false; }
            if (wants_[from == NetSide::GUEST]) return say(NetReply::REPEATED);
            wants_[from == NetSide::GUEST] = true;
            if (!wants_[0] || !wants_[1]) return r;
            rematched_ = s.match;
            r.act = NetDo::REMATCH;
            r.match = new_match();
            r.white = !host_white(s);   // con los colores cambiados
            return r;
        default: return undo(c, from, s);
    }
}
