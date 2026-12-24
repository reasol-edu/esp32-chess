// Una pantalla invitada en la terminal, con el mismo cliente que usa el aparato: para probar el juego entre pantallas con una sola.
//   tools/net/guest.sh <ip[:puerto]> [nombre]
// Órdenes: e2e4 | auto (juega solo) | manual | undo | yes | no | resign | again | leave | look (qué ofrece). Ctrl-D sale.
#include <Arduino.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include "net_guest.h"
#include "notation.h"

static uint32_t now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int main(int argc, char **argv) {
    unsigned a, b, c, d, port = 80;
    if (argc < 2 || sscanf(argv[1], "%u.%u.%u.%u:%u", &a, &b, &c, &d, &port) < 4) { fprintf(stderr, "uso: guest <ip[:puerto]> [nombre]\n"); return 1; }
    const uint32_t ip = a << 24 | b << 16 | c << 8 | d;
    static NetGuest g(now);
    std::atomic<bool> stop{false}, play{false};
    std::thread net([&] { while (!stop) if (!g.step()) std::this_thread::sleep_for(std::chrono::milliseconds(20)); });
    g.join(ip, argc > 2 ? argv[2] : "Terminal", port);
    std::thread show([&] {
        static const char *const ST[] = {"fuera", "llamando", "pidiendo sitio", "jugando", "cortado", "terminado"};
        static const char *const END[] = {"", "no contesta", "ha dicho que no", "ha dicho que no hace poco", "ocupado", "cerrado", "otra versión"};
        GuestView was;
        NetView nw;
        uint32_t seen = 0, r = now();
        int moved = -1;
        uint32_t movedIn = 0;
        while (!stop) {
            GuestView v = g.view();
            if (!(v == was)) printf("[%s] %s %s\n", ST[(int)v.state], v.host, END[(int)v.end]);
            was = v;
            static Snapshot s;
            NetView n = g.net();
            bool fresh = g.poll(seen, s);
            if (fresh || !(n == nw)) {
                char m[6] = "-";
                if (s.hasLast) { int k = square_name(s.last.from, m); m[k + square_name(s.last.to, m + k)] = 0; }
                ClockState c; bool run; g.clock(c, run);
                printf("n=%d ult=%s turno=%s color=%s est=%d fin=%d rend=%d legales=%d deshacer=%d/%d revancha=%d%d reloj=%ld,%ld,%d %s-%s\n", s.plies, m, s.whiteToMove ? "b" : "n", s.humanWhite ? "b" : "n",
                       s.status, s.over, s.resigned, s.nLegal, (int)n.undoAsker, (int)n.undoRefused, n.rematch[0], n.rematch[1], (long)c.left[0], (long)c.left[1], run, s.name1, s.name2);
                nw = n;
            }
            fflush(stdout);
            if (play && v.state == GuestState::PLAYING && s.nLegal && !s.over && (moved != s.plies || movedIn != s.match)) {
                moved = s.plies;
                movedIn = s.match;
                r = r * 1103515245u + 12345u;
                g.order(NetOrder::MOVE, s.legal[(r >> 16) % s.nLegal]);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });
    for (std::string l; std::getline(std::cin, l);) {
        ce::Move m;
        if (move_parse(l.c_str(), m)) g.order(NetOrder::MOVE, m);
        else if (l == "auto" || l == "manual") play = l == "auto";
        else if (l == "undo") g.order(NetOrder::UNDO_ASK);
        else if (l == "yes") g.order(NetOrder::UNDO_YES);
        else if (l == "no") g.order(NetOrder::UNDO_NO);
        else if (l == "resign") g.order(NetOrder::RESIGN);
        else if (l == "again") g.order(NetOrder::REMATCH);
        else if (l == "leave") g.leave();
        else if (l == "join") g.join(ip, argc > 2 ? argv[2] : "Terminal", port);
        else if (l == "look") {
            g.find(true); g.add(ip, true, port);
            std::this_thread::sleep_for(std::chrono::milliseconds(1200));
            FoundGame f[FOUND_MAX]; int n = g.games(f, FOUND_MAX);
            for (int i = 0; i < n; i++) printf("aparato contesta=%d api=%d red=%d anfitrión=%s blancas=%d minutos=%d\n", f[i].answered, f[i].hello.api, f[i].hello.net, f[i].hello.host, f[i].hello.hostWhite, f[i].hello.minutes);
            g.find(false);
        }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    stop = true;
    show.join();
    net.join();
}
