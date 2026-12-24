#include "net_game.h"

NetView net_view(const NetSession &n, const NewGameOpts &offer, const Snapshot &s) {
    NetView v;
    v.phase = n.phase();
    if (v.phase == NetPhase::OFF) return v;
    v.linked = n.linked();
    v.asking = n.asking();
    v.fresh = n.fresh();
    v.hostWhite = v.fresh ? n.offer_white() : s.humanWhite;
    v.minutes = v.fresh ? offer.clockMin : s.clock.minutes;
    memcpy(v.host, v.fresh ? offer.name1 : s.humanWhite ? s.name1 : s.name2, NAME_LEN);
    memcpy(v.guest, n.guest_name(), NAME_LEN);
    memcpy(v.ask, n.asking_name(), NAME_LEN);
    if (v.phase == NetPhase::PLAYING) {
        v.undoAsker = n.undo_asker(s);
        v.undoRefused = n.undo_refused(s);
        v.rematch[0] = n.wants_rematch(NetSide::HOST, s);
        v.rematch[1] = n.wants_rematch(NetSide::GUEST, s);
    }
    return v;
}

bool net_apply(GameCore &g, const NetStep &st, const NewGameOpts &offer, const char *guest) {
    switch (st.act) {
        case NetDo::NONE: return true;
        case NetDo::ATTACH: return g.attach(st.match);
        case NetDo::MOVE: return g.snap().whiteToMove == g.snap().humanWhite ? g.humanMove(st.move) : g.remoteMove(st.move, st.ply);
        case NetDo::RESIGN: return g.resign(st.white);
        case NetDo::UNDO: return g.undoFor(st.white, st.ply);
        case NetDo::START: case NetDo::REMATCH: {
            NewGameOpts o = offer;
            o.net = o.twoPlayer = true;
            o.match = st.match;
            o.humanWhite = st.white;
            name_sanitize(o.name1, st.white ? offer.name1 : guest);   // en la partida, name1 son las blancas
            name_sanitize(o.name2, st.white ? guest : offer.name1);
            g.newGame(o);
            return true;
        }
    }
    return false;
}
