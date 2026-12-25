// Dos pantallas jugando en un servidor edu-chess de verdad, con el mismo cliente que lleva el aparato: tools/online/play.sh <carpeta de edu-chess>
// Comprueba el recorrido entero: entrar, crear, unirse, jugar, tablas, revancha, código, mirar, cortes y salir.
#include <Arduino.h>
#include <chrono>
#include <functional>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <thread>
#include <unistd.h>
#include "srv_client.h"
#include "notation.h"

static uint32_t now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int checks = 0;
static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Screen {
    SrvClient c{now};
    std::string who, token;
    bool stop = false;
    std::thread t;
    Snapshot s;
    uint32_t seen = 0, lseen = 0;
    SrvList l;
    explicit Screen(const char *n) : who(n), t([this] { while (!stop) if (!c.step()) sleep_ms(20); }) {}
    ~Screen() { stop = true; t.join(); }
    void look() {
        c.poll(seen, s);
        c.list(lseen, l);
        char k[SRV_TOKEN_LEN];
        if (c.take_token(k)) token = k;
    }
    void until(const char *what, std::function<bool()> ok, int ms = 6000) {
        for (uint32_t t0 = now(); now() - t0 < (uint32_t)ms; sleep_ms(5)) { look(); if (ok()) { printf("  ok %s: %s\n", who.c_str(), what); checks++; return; } }
        SrvView v = c.view();
        printf("FALLO %s: %s (estado %d, fallo %d, cortado %d, lista %d, jugadas %d)\n", who.c_str(), what, (int)v.state, (int)v.fail, v.lost, l.n, s.plies);
        exit(1);
    }
    bool in(SrvState st) { return c.view().state == st; }
    bool turn() { return c.board() && !s.over && s.nLegal > 0; }
    const SrvRow *row(RowKind k) { for (int i = 0; i < l.n; i++) if (l.row[i].kind == k) return &l.row[i]; return nullptr; }
    void move(const char *u) {
        ce::Move m;
        move_parse(u, m);
        until("me toca", [&] { return turn(); });
        const int n = s.plies;
        c.order(NetOrder::MOVE, m);
        until(u, [&] { return s.plies == n + 1 || s.over; });
    }
};

int main(int argc, char **argv) {
    SrvAddr a;
    if (argc < 2 || srv_addr_parse(argv[1], a) != AddrError::OK) { fprintf(stderr, "uso: play <ip:puerto>\n"); return 1; }
    const std::string cut = argc > 2 ? argv[2] : "";   // orden que tira y levanta el servidor
    static Screen ana("Ana"), luis("Luis"), eva("Eva");
    for (Screen *p : {&ana, &luis, &eva}) {
        p->c.start(a, "");
        p->until("hay que entrar", [&] { return p->in(SrvState::GATE); });
        p->c.enter_guest(p->who.c_str());
        p->until("dentro", [&] { return p->in(SrvState::LOBBY) && !p->token.empty() && p->c.view().name == p->who; });
    }
    SrvNew n;
    n.color = 1; n.minutes = 5; n.watch = 2;
    ana.c.create(n);
    ana.until("espera rival", [&] { return ana.in(SrvState::WAITING); });
    luis.until("la ve en la lista", [&] { return luis.row(RowKind::OPEN); });
    luis.c.join(luis.row(RowKind::OPEN)->id);
    luis.until("empieza", [&] { return luis.c.board() && !luis.s.humanWhite; });
    ana.until("empieza", [&] { return ana.turn() && ana.s.humanWhite; });
    ana.move("e2e4");
    luis.move("e7e5");
    eva.until("puede mirar", [&] { return eva.row(RowKind::LIVE) && eva.row(RowKind::LIVE)->see; });
    eva.c.open_game(eva.row(RowKind::LIVE)->id);
    eva.until("mira", [&] { return eva.c.board() && eva.c.net().watching && eva.s.plies == 2; });
    ana.move("f1c4");
    eva.until("ve la jugada", [&] { return eva.s.plies == 3; });
    ana.c.order(NetOrder::UNDO_ASK);
    luis.until("le piden deshacer", [&] { return luis.c.net().undoAsker == NetSide::GUEST; });
    luis.c.order(NetOrder::UNDO_YES);
    ana.until("deshecho", [&] { return ana.s.plies == 2 && ana.turn(); });
    if (!cut.empty()) {
        if (system(cut.c_str())) return 1;
        ana.until("el servidor se ha caído y ha vuelto", [&] { return ana.c.guest().state == GuestState::PLAYING && ana.c.net().rivalHere && ana.s.plies == 2; }, 20000);
        luis.until("y sigue", [&] { return luis.c.guest().state == GuestState::PLAYING && luis.c.net().rivalHere; }, 20000);
    }
    ana.move("d1h5"); luis.move("b8c6"); ana.move("f1c4"); luis.move("g8f6"); ana.move("h5f7");
    luis.until("mate", [&] { return luis.s.over && luis.s.status == ce::ST_MATE; });
    eva.c.leave();
    ana.c.order(NetOrder::REMATCH);
    luis.until("quiere la revancha", [&] { return luis.c.net().rematch[1]; });
    luis.c.order(NetOrder::REMATCH);
    luis.until("colores cambiados", [&] { return luis.turn() && luis.s.humanWhite && luis.s.plies == 0; });
    ana.until("también", [&] { return ana.c.board() && !ana.s.humanWhite && !ana.s.over; });
    luis.move("e2e4"); ana.move("e7e5");
    luis.c.order(NetOrder::DRAW_ASK);
    ana.until("le ofrecen tablas", [&] { return ana.c.net().drawAsker == NetSide::GUEST; });
    ana.c.order(NetOrder::DRAW_YES);
    luis.until("tablas", [&] { return luis.s.over && luis.c.net().ending == NetEnding::AGREED; });
    ana.c.leave(); luis.c.leave();
    ana.until("fuera", [&] { return ana.in(SrvState::LOBBY) && !ana.c.board(); });
    // Con código, y retirarla
    n.code = true;
    ana.c.create(n);
    ana.until("con código", [&] { return ana.in(SrvState::WAITING) && ana.c.view().code[0]; });
    eva.c.join_code("zzzzzz");
    eva.until("código malo", [&] { return eva.c.view().fail == SrvFail::NO_CODE; });
    eva.c.join_code(ana.c.view().code);
    eva.until("entra con el código", [&] { return eva.c.board(); });
    ana.until("empieza", [&] { return ana.turn(); });
    ana.c.order(NetOrder::RESIGN);
    eva.until("anulada sin empezar", [&] { return eva.s.over && eva.c.net().ending == NetEnding::VOID_; });
    ana.c.leave(); eva.c.leave();
    ana.until("fuera", [&] { return ana.in(SrvState::LOBBY); });
    ana.c.create(n);
    ana.until("otra", [&] { return ana.in(SrvState::WAITING); });
    ana.c.back();
    ana.until("la retira", [&] { return ana.in(SrvState::LOBBY) && !ana.row(RowKind::MINE); });
    // Volver con la clave guardada, y salir
    ana.c.stop();
    ana.c.start(a, ana.token.c_str());
    ana.until("la recuerda", [&] { return ana.in(SrvState::LOBBY) && ana.c.view().name == ana.who; });
    ana.c.pair();   // desde dentro no hace falta, pero tampoco rompe nada
    ana.until("código para vincular", [&] { return ana.in(SrvState::PAIRING) && strlen(ana.c.view().code) == 6; });
    ana.c.logout();
    ana.until("ha salido", [&] { return ana.in(SrvState::GATE) && ana.token.empty(); });
    printf("%d comprobaciones\n", checks);
    for (Screen *p : {&ana, &luis, &eva}) p->c.stop();
    fflush(stdout);
    _exit(0);
}
