// Sesión de juego por red contra partidas de verdad (GameCore), sin red.
#include <Arduino.h>
#include <unity.h>
#include <random>
#include <string>
#include <vector>
#include "net_game.h"
#include "net_clock.h"
#include "net_guest.h"
using namespace ce;

static std::mt19937 rng(5);
static void rnd(void *o, size_t n) { for (size_t i = 0; i < n; i++) ((uint8_t *)o)[i] = rng(); }
static Move mv(const char *u) { return Move{(int8_t)((8 - (u[1] - '0')) * 8 + u[0] - 'a'), (int8_t)((8 - (u[3] - '0')) * 8 + u[2] - 'a'), u[4]}; }
void setUp() {}
void tearDown() {}

// Anfitrión completo: la sesión decide y la partida obedece, como hará la tarea del motor
struct Table {
    GameCore g;
    NetSession n{rnd};
    NewGameOpts offer;
    Table() { strcpy(offer.name1, "Ana"); offer.clockMin = 5; }
    char key[NET_KEY_LEN] = "";
    bool apply(const NetStep &s) {
        return net_apply(g, s, offer, n.guest_name());
    }
    NetView view() { return net_view(n, offer, g.snap()); }
    NetReply send(NetSide side, NetOrder o, const char *u = nullptr) { return send(side, make(o, u)); }
    NetCmd make(NetOrder o, const char *u = nullptr) { NetCmd c; c.order = o; c.match = g.snap().match; c.ply = g.snap().plies; if (u) c.move = mv(u); return c; }
    NetReply send(NetSide side, const NetCmd &c) {
        NetStep s = n.command(side, c, g.snap());
        if (s.reply != NetReply::OK) TEST_ASSERT_TRUE(s.act == NetDo::NONE);
        TEST_ASSERT_TRUE(apply(s));                      // lo que la sesión aprueba, la partida lo acepta siempre
        return s.reply;
    }
    void sit(bool hostWhite, const char *name = "Lucía") {
        n.open(hostWhite);
        TEST_ASSERT_TRUE(NetReply::OK == n.join(name, 1, 0, key));
        n.link(key, true, 0);
        TEST_ASSERT_TRUE(apply(n.answer(true, 0)));
    }
    void host(const char *u) { TEST_ASSERT_TRUE_MESSAGE(g.humanMove(mv(u)), u); }
    void guest(const char *u) { TEST_ASSERT_TRUE_MESSAGE(NetReply::OK == send(NetSide::GUEST, NetOrder::MOVE, u), u); }
    void fools_mate() { host("f2f3"); guest("e7e5"); host("g2g4"); guest("d8h4"); TEST_ASSERT_TRUE(g.over()); }   // anfitrión con blancas
};
#define REPLY(r, x) TEST_ASSERT_EQUAL((int)NetReply::r, (int)(x))

void test_join_needs_the_host() {
    Table t; char k[NET_KEY_LEN], k2[NET_KEY_LEN];
    REPLY(CLOSED, t.n.join("Lucía", 1, 0, k));
    t.n.open(false);
    REPLY(OK, t.n.join("  Lucía\x01 ", 1, 0, k));
    TEST_ASSERT_EQUAL(32, strlen(k)); TEST_ASSERT_EQUAL_STRING("Lucía", t.n.asking_name());
    TEST_ASSERT_TRUE(NetSeat::ASKING == t.n.seat(k)); TEST_ASSERT_TRUE(t.n.phase() == NetPhase::OPEN);
    REPLY(CLOSED, t.send(NetSide::GUEST, NetOrder::MOVE, "e2e4"));      // pedir no es jugar
    REPLY(BUSY, t.n.join("Otro", 2, 0, k2)); TEST_ASSERT_EQUAL_STRING("", k2);
    REPLY(OK, t.n.join("Lucía", 1, 0, k2));                            // recargó la página: vale la última
    TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(k)); TEST_ASSERT_TRUE(strcmp(k, k2) != 0);
    t.n.link(k2, true, 0);
    TEST_ASSERT_TRUE(t.apply(t.n.answer(true, 5)));
    TEST_ASSERT_TRUE(NetSeat::GUEST == t.n.seat(k2)); TEST_ASSERT_TRUE(t.n.linked()); TEST_ASSERT_FALSE(t.n.asking());
    TEST_ASSERT_FALSE(t.g.snap().humanWhite); TEST_ASSERT_NOT_EQUAL(0, t.g.snap().match);
    REPLY(BUSY, t.n.join("Otro", 2, 9, k));
    for (const char *bad : {"", "x", "00000000000000000000000000000000"}) TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(bad));
    TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(nullptr));
    t.n.close(); TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(k2)); REPLY(CLOSED, t.send(NetSide::GUEST, NetOrder::MOVE, "e2e4"));
}

void test_denied_cancelled_and_forgotten() {
    Table t; char k[NET_KEY_LEN];
    t.n.open(true);
    t.n.join("Pesado", 7, 1000, k); t.apply(t.n.answer(false, 1000));
    TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(k)); TEST_ASSERT_TRUE(t.n.phase() == NetPhase::OPEN);
    REPLY(DENIED, t.n.join("Pesado", 7, 1000 + NET_DENIED_MS - 1, k));
    REPLY(OK, t.n.join("Lucía", 8, 2000, k)); t.n.cancel(k); TEST_ASSERT_FALSE(t.n.asking());
    REPLY(OK, t.n.join("Pesado", 7, 1000 + NET_DENIED_MS, k));
    t.n.tick(1000 + NET_DENIED_MS + NET_ASK_LOST_MS - 1); TEST_ASSERT_TRUE(t.n.asking());
    t.n.tick(1000 + NET_DENIED_MS + NET_ASK_LOST_MS); TEST_ASSERT_FALSE(t.n.asking());   // nunca llegó a conectarse
    REPLY(NOT_NOW, t.n.answer(true, 0).reply); TEST_ASSERT_TRUE(t.n.phase() == NetPhase::OPEN);
    t.n.join("Lucía", 8, 100000, k); t.n.link(k, true, 100000); t.n.tick(900000); TEST_ASSERT_TRUE(t.n.asking());   // sigue ahí, esperando
}

void test_moves() {
    Table t; t.sit(true);
    REPLY(NOT_NOW, t.send(NetSide::GUEST, NetOrder::MOVE, "e7e5"));     // empieza el anfitrión
    t.host("e2e4");
    REPLY(ILLEGAL, t.send(NetSide::GUEST, NetOrder::MOVE, "e7e4"));
    REPLY(ILLEGAL, t.send(NetSide::GUEST, NetOrder::MOVE, "d2d4"));     // pieza del otro
    NetCmd c = t.make(NetOrder::MOVE, "e7e5");
    REPLY(OK, t.send(NetSide::GUEST, c));
    REPLY(REPEATED, t.send(NetSide::GUEST, c)); TEST_ASSERT_EQUAL(2, t.g.snap().plies);
    t.host("g1f3");
    REPLY(STALE, t.send(NetSide::GUEST, c));
    c = t.make(NetOrder::MOVE, "b8c6"); c.match ^= 1; REPLY(STALE, t.send(NetSide::GUEST, c));
    t.guest("b8c6"); TEST_ASSERT_EQUAL(4, t.g.snap().plies);
}

void test_undo_needs_agreement() {
    Table t; t.sit(true);
    REPLY(NOT_NOW, t.send(NetSide::HOST, NetOrder::UNDO_ASK));          // aún no ha jugado
    t.host("e2e4");
    REPLY(NOT_NOW, t.send(NetSide::GUEST, NetOrder::UNDO_ASK));
    REPLY(NOT_NOW, t.send(NetSide::GUEST, NetOrder::UNDO_YES));         // nadie ha pedido nada
    REPLY(OK, t.send(NetSide::HOST, NetOrder::UNDO_ASK)); TEST_ASSERT_TRUE(NetSide::HOST == t.n.undo_asker(t.g.snap()));
    REPLY(REPEATED, t.send(NetSide::HOST, NetOrder::UNDO_ASK));
    REPLY(NOT_NOW, t.send(NetSide::HOST, NetOrder::UNDO_YES));          // no puede contestarse a sí mismo
    TEST_ASSERT_EQUAL(1, t.g.snap().plies);
    REPLY(OK, t.send(NetSide::GUEST, NetOrder::UNDO_NO)); TEST_ASSERT_TRUE(NetSide::NONE == t.n.undo_asker(t.g.snap()));
    REPLY(NOT_NOW, t.send(NetSide::HOST, NetOrder::UNDO_ASK));          // no se insiste en la misma posición
    t.guest("e7e5");
    REPLY(OK, t.send(NetSide::HOST, NetOrder::UNDO_ASK));
    t.host("d2d4"); TEST_ASSERT_TRUE(NetSide::NONE == t.n.undo_asker(t.g.snap()));   // jugó en vez de esperar
    REPLY(OK, t.send(NetSide::GUEST, NetOrder::UNDO_ASK));
    REPLY(OK, t.send(NetSide::HOST, NetOrder::UNDO_YES));
    TEST_ASSERT_EQUAL(1, t.g.snap().plies); TEST_ASSERT_FALSE(t.g.snap().whiteToMove);   // recupera el turno quien lo pidió
    REPLY(OK, t.send(NetSide::HOST, NetOrder::UNDO_ASK)); REPLY(REPEATED, t.send(NetSide::HOST, NetOrder::UNDO_ASK));
    NetCmd late = t.make(NetOrder::UNDO_YES);
    t.guest("c7c5"); REPLY(STALE, t.send(NetSide::GUEST, late));
    t.send(NetSide::HOST, NetOrder::UNDO_ASK); REPLY(OK, t.send(NetSide::GUEST, NetOrder::UNDO_ASK));   // los dos a la vez
    TEST_ASSERT_EQUAL(0, t.g.snap().plies);
}

void test_resign_and_rematch_swaps_colours() {
    Table t; t.sit(true);
    REPLY(NOT_NOW, t.send(NetSide::GUEST, NetOrder::RESIGN)); REPLY(NOT_NOW, t.send(NetSide::GUEST, NetOrder::REMATCH));
    t.host("e2e4");
    REPLY(OK, t.send(NetSide::GUEST, NetOrder::RESIGN)); TEST_ASSERT_EQUAL(2, t.g.snap().resigned);
    REPLY(REPEATED, t.send(NetSide::GUEST, NetOrder::RESIGN)); REPLY(NOT_NOW, t.send(NetSide::HOST, NetOrder::RESIGN));
    NetCmd again = t.make(NetOrder::REMATCH);
    REPLY(OK, t.send(NetSide::GUEST, again)); REPLY(REPEATED, t.send(NetSide::GUEST, again));
    TEST_ASSERT_TRUE(t.n.wants_rematch(NetSide::GUEST, t.g.snap())); TEST_ASSERT_FALSE(t.n.wants_rematch(NetSide::HOST, t.g.snap()));
    Snapshot old = t.g.snap();
    REPLY(OK, t.send(NetSide::HOST, NetOrder::REMATCH));
    TEST_ASSERT_FALSE(t.g.snap().humanWhite); TEST_ASSERT_EQUAL(0, t.g.snap().plies); TEST_ASSERT_NOT_EQUAL(old.match, t.g.snap().match);
    REPLY(REPEATED, t.n.command(NetSide::GUEST, again, old).reply);     // reintento antes de que la partida haya cambiado
    REPLY(STALE, t.send(NetSide::GUEST, again));                       // y después
    TEST_ASSERT_FALSE(t.n.wants_rematch(NetSide::GUEST, t.g.snap()));
    t.guest("e2e4"); t.host("e7e5");
}

void test_undo_after_mate_cancels_rematch() {
    Table t; t.sit(true); t.fools_mate();
    t.send(NetSide::GUEST, NetOrder::REMATCH);
    REPLY(OK, t.send(NetSide::HOST, NetOrder::UNDO_ASK)); REPLY(OK, t.send(NetSide::GUEST, NetOrder::UNDO_YES));
    TEST_ASSERT_FALSE(t.g.over()); TEST_ASSERT_EQUAL(2, t.g.snap().plies);
    t.host("g2g4"); t.guest("d8h4"); TEST_ASSERT_TRUE(t.g.over());
    TEST_ASSERT_FALSE(t.n.wants_rematch(NetSide::GUEST, t.g.snap()));
}

void test_cut_and_return() {
    Table t; t.sit(true); t.host("e2e4");
    uint32_t match = t.g.snap().match; char k[NET_KEY_LEN];
    t.n.link(t.key, false, 500); TEST_ASSERT_FALSE(t.n.linked()); TEST_ASSERT_EQUAL(500, t.n.down_since()); TEST_ASSERT_TRUE(t.n.phase() == NetPhase::PLAYING);
    t.n.link(t.key, false, 900); TEST_ASSERT_EQUAL(500, t.n.down_since());
    REPLY(OK, t.n.join("Lucía", 2, 1000, k)); TEST_ASSERT_TRUE(t.n.asking());   // desde otro móvil…
    t.n.link(t.key, true, 1100); TEST_ASSERT_TRUE(t.n.linked()); TEST_ASSERT_FALSE(t.n.asking());   // …pero vuelve el primero
    t.guest("e7e5"); TEST_ASSERT_EQUAL(match, t.g.snap().match);
    t.n.link(t.key, false, 2000); t.n.join("Lucía", 2, 2100, k); t.n.link(k, true, 2100);
    t.apply(t.n.answer(true, 2200));                                    // ahora sí la sustituye, y sigue la misma partida
    TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(t.key)); TEST_ASSERT_TRUE(NetSeat::GUEST == t.n.seat(k));
    TEST_ASSERT_EQUAL(2, t.g.snap().plies); TEST_ASSERT_NOT_EQUAL(match, t.g.snap().match);
    t.host("g1f3"); t.guest("b8c6");
}

void test_leave() {
    Table t; t.sit(true); t.host("e2e4"); char k[NET_KEY_LEN];
    REPLY(OK, t.send(NetSide::GUEST, NetOrder::LEAVE));
    TEST_ASSERT_TRUE(t.n.phase() == NetPhase::OPEN); TEST_ASSERT_TRUE(NetSeat::NONE == t.n.seat(t.key)); TEST_ASSERT_EQUAL_STRING("Lucía", t.n.guest_name());
    REPLY(CLOSED, t.send(NetSide::GUEST, NetOrder::MOVE, "e7e5"));
    t.n.join("Marta", 3, 0, k); t.n.link(k, true, 0); t.apply(t.n.answer(true, 0));
    TEST_ASSERT_EQUAL(1, t.g.snap().plies); t.guest("e7e5");             // otra persona sigue la partida
    t.send(NetSide::GUEST, NetOrder::RESIGN); t.send(NetSide::GUEST, NetOrder::LEAVE);
    t.n.join("Lucía", 1, 0, k); t.apply(t.n.answer(true, 0));
    TEST_ASSERT_EQUAL(0, t.g.snap().plies); TEST_ASSERT_TRUE(t.g.snap().humanWhite);   // terminada: empieza otra
    REPLY(OK, t.send(NetSide::HOST, NetOrder::LEAVE)); TEST_ASSERT_TRUE(t.n.phase() == NetPhase::OFF);
}

void test_reopen_saved_game() {
    MemSaveStore st;
    { Table t; t.g.setStore(&st); t.sit(false); t.guest("e2e4"); t.host("e7e5"); TEST_ASSERT_TRUE(t.g.autosave()); }
    Table t; t.g.setStore(&st); t.g.resumeAuto();
    t.n.reopen(); t.n.join("Lucía", 1, 0, t.key); t.n.link(t.key, true, 0);
    TEST_ASSERT_TRUE(t.apply(t.n.answer(true, 0)));
    TEST_ASSERT_EQUAL(2, t.g.snap().plies); TEST_ASSERT_FALSE(t.g.snap().humanWhite); t.guest("g1f3");
}

// Red mala: las órdenes del invitado se repiten, se retrasan y se desordenan. La partida nunca puede hacer nada que él no pidiera
// para esa posición exacta, y nunca se atasca.
void test_hostile_network() {
    int games = 0, moves = 0, undos = 0;
    Table t; t.sit(true);
    std::vector<NetCmd> late;
    for (int i = 0; i < 60000; i++) {
        const Snapshot &s = t.g.snap();
        NetSide side = rng() % 2 ? NetSide::GUEST : NetSide::HOST;
        NetCmd c = t.make((NetOrder)(rng() % 6));
        if (c.order == NetOrder::RESIGN && rng() % 20) c.order = NetOrder::MOVE;
        if (c.order == NetOrder::MOVE && s.nLegal) c.move = s.legal[rng() % s.nLegal];
        if (side == NetSide::GUEST) {
            late.push_back(c);
            if (late.size() > 12) late.erase(late.begin());
            c = late[rng() % late.size()];
        } else if (c.order == NetOrder::MOVE) {   // el anfitrión juega directamente en su pantalla
            if (s.nLegal) { int p = s.plies; bool turn = s.whiteToMove == s.humanWhite; TEST_ASSERT_EQUAL(turn, t.g.humanMove(c.move)); moves += turn; TEST_ASSERT_EQUAL(p + turn, t.g.snap().plies); }
            continue;
        }
        const int plies = s.plies; const uint32_t match = s.match; const bool guestTurn = s.whiteToMove != s.humanWhite;
        NetStep st = t.n.command(side, c, s);
        if (st.act == NetDo::MOVE) { TEST_ASSERT_EQUAL(plies, c.ply); TEST_ASSERT_EQUAL(match, c.match); TEST_ASSERT_TRUE(guestTurn); moves++; }
        if (st.act == NetDo::UNDO) { TEST_ASSERT_EQUAL(plies, c.ply); undos++; }
        if (st.act == NetDo::REMATCH) games++;
        if (st.act != NetDo::NONE) TEST_ASSERT_EQUAL(match, c.match);
        TEST_ASSERT_TRUE(t.apply(st));
    }
    char m[80]; snprintf(m, sizeof m, "%d partidas, %d jugadas, %d deshechas", games, moves, undos); TEST_MESSAGE(m);
    TEST_ASSERT_GREATER_THAN(20, games); TEST_ASSERT_GREATER_THAN(1000, moves); TEST_ASSERT_GREATER_THAN(100, undos);
}

// Lo que enseñan la pantalla y el navegador en cada momento
void test_view() {
    Table t; TEST_ASSERT_TRUE(t.view().phase == NetPhase::OFF);
    t.n.open(false); NetView v = t.view();
    TEST_ASSERT_TRUE(v.phase == NetPhase::OPEN && v.fresh && !v.hostWhite && !v.asking && !v.linked); TEST_ASSERT_EQUAL(5, v.minutes); TEST_ASSERT_EQUAL_STRING("Ana", v.host);
    t.n.join("Lucía", 1, 0, t.key); v = t.view(); TEST_ASSERT_TRUE(v.asking); TEST_ASSERT_EQUAL_STRING("Lucía", v.ask);
    t.n.link(t.key, true, 0); t.apply(t.n.answer(true, 0)); v = t.view();
    TEST_ASSERT_TRUE(v.phase == NetPhase::PLAYING && v.linked && !v.fresh && !v.hostWhite); TEST_ASSERT_EQUAL_STRING("Ana", v.host); TEST_ASSERT_EQUAL_STRING("Lucía", v.guest);
    TEST_ASSERT_EQUAL_STRING("Lucía", t.g.snap().name1); TEST_ASSERT_EQUAL_STRING("Ana", t.g.snap().name2); TEST_ASSERT_EQUAL(5, t.g.clock().minutes);
    t.guest("e2e4"); t.host("e7e5");
    t.send(NetSide::GUEST, NetOrder::UNDO_ASK); TEST_ASSERT_TRUE(t.view().undoAsker == NetSide::GUEST);
    t.send(NetSide::HOST, NetOrder::UNDO_NO); TEST_ASSERT_TRUE(t.view().undoAsker == NetSide::NONE && t.view().undoRefused == NetSide::GUEST);
    t.guest("g1f3"); TEST_ASSERT_TRUE(t.view().undoRefused == NetSide::NONE);
    t.send(NetSide::HOST, NetOrder::RESIGN); t.send(NetSide::GUEST, NetOrder::REMATCH); TEST_ASSERT_TRUE(t.view().rematch[1] && !t.view().rematch[0]);
    t.send(NetSide::HOST, NetOrder::REMATCH); v = t.view();             // colores cambiados: ahora las blancas son del anfitrión
    TEST_ASSERT_TRUE(v.hostWhite && !v.rematch[1]); TEST_ASSERT_EQUAL_STRING("Ana", t.g.snap().name1); TEST_ASSERT_EQUAL_STRING("Lucía", t.g.snap().name2);
    REPLY(OK, t.send(NetSide::HOST, NetOrder::MOVE, "e2e4")); TEST_ASSERT_EQUAL(1, t.g.snap().plies);   // el anfitrión, también por la sesión
    t.n.link(t.key, false, 9); v = t.view(); TEST_ASSERT_TRUE(v.phase == NetPhase::PLAYING && !v.linked); TEST_ASSERT_EQUAL_STRING("Lucía", v.guest);
}

// Quien juega da señales cada 4 s. `alive(t)` dice si las da en ese momento; `link(t)`, si el aparato aún lo cree conectado.
struct Ticking {
    Table t; NetClock c; uint32_t now = 1000, heard = 1000; bool linked = true, fell = false;
    Ticking(int left) { t.sit(true); t.host("e2e4"); step(0); ClockState k = t.g.clock(); k.left[1] = left; t.g.setClock(k); }
    void step(int ms, bool alive = false) { for (int e = now + ms; (int)now < e || !ms; ms = 1) { if (alive && now % 4000 == 0) heard = now; c.before(t.g, linked, heard, now); fell |= t.g.clockTick(now); if (e == (int)now) break; now += 100; } }
    int left() { return t.g.clock().left[1]; }
};
void test_clock_forgives_a_cut() {
    { Ticking k(60000); k.step(20000, true); TEST_ASSERT_INT_WITHIN(200, 40000, k.left());      // pensando, con señales: corre
      uint32_t h = k.heard; k.step(13000); TEST_ASSERT_INT_WITHIN(300, 60000 - (h - 1000), k.left());   // enmudece: solo cuenta hasta la última señal
      k.linked = false; k.step(30000); TEST_ASSERT_INT_WITHIN(300, 60000 - (h - 1000), k.left());       // se le da por cortado, y no se le devuelve dos veces
      k.linked = true; k.heard = k.now; int l = k.left(); k.step(3000); TEST_ASSERT_INT_WITHIN(200, l - 3000, k.left()); TEST_ASSERT_FALSE(k.fell); }
    { Ticking k(3000); k.step(14000); TEST_ASSERT_FALSE(k.fell); TEST_ASSERT_INT_WITHIN(200, 3000, k.left());   // le quedaban 3 s y se corta: no pierde
      k.linked = false; k.step(60000); TEST_ASSERT_FALSE(k.fell); TEST_ASSERT_FALSE(k.t.g.over()); }
    { Ticking k(3000); k.step(3500); TEST_ASSERT_FALSE(k.fell); k.heard = k.now; k.step(300); TEST_ASSERT_TRUE(k.fell); TEST_ASSERT_EQUAL(2, k.t.g.snap().flagFell); }   // sigue ahí: sí pierde
    { Ticking k(60000); k.step(2000); k.t.guest("e7e5"); k.heard = k.now; ClockState s = k.t.g.clock(); s.left[0] = 2000; k.t.g.setClock(s); k.step(5000, true); TEST_ASSERT_TRUE(k.fell); TEST_ASSERT_EQUAL(1, k.t.g.snap().flagFell); }   // al anfitrión no se le espera
    { Ticking k(60000); k.step(5000); int l = k.left(); k.linked = false; k.step(100); TEST_ASSERT_GREATER_THAN(l, k.left()); TEST_ASSERT_LESS_OR_EQUAL(60000, k.left()); }
}

// Sin nada que preguntar, step() tiene que decirlo: si no, su tarea no descansa y el perro guardián reinicia la placa
static uint32_t guestNow = 1000;
void test_guest_rests_while_searching() {
    NetGuest g([] { return guestNow; });
    TEST_ASSERT_FALSE(g.step());
    g.find(true);
    for (int i = 0; i < 100; i++, guestNow += 50) TEST_ASSERT_FALSE(g.step());   // buscando, y no aparece nadie
    g.add(0x7F000001, true, 1);                                                  // uno que no contesta
    TEST_ASSERT_TRUE(g.step());
    TEST_ASSERT_FALSE(g.step());                                                 // hasta que le vuelva a tocar
    guestNow += 10000;
    TEST_ASSERT_TRUE(g.step());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_join_needs_the_host); RUN_TEST(test_denied_cancelled_and_forgotten); RUN_TEST(test_moves);
    RUN_TEST(test_undo_needs_agreement); RUN_TEST(test_resign_and_rematch_swaps_colours); RUN_TEST(test_undo_after_mate_cancels_rematch);
    RUN_TEST(test_cut_and_return); RUN_TEST(test_leave); RUN_TEST(test_reopen_saved_game); RUN_TEST(test_hostile_network); RUN_TEST(test_view); RUN_TEST(test_clock_forgives_a_cut); RUN_TEST(test_guest_rests_while_searching);
    return UNITY_END();
}
