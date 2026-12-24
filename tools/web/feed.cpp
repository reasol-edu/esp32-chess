// Partida para probar la página sin la placa: lee órdenes por la entrada y escribe tras cada una el estado y la lista de jugadas,
// en dos líneas, con el mismo código que usa el aparato. Lo maneja tools/web/dev.py.
//   new <1|2> <nivel|minutos> [nombre1] [nombre2] | m <e2e4> | cpu | auto | undo | resign <1|2> | clock <ms> <ms> <0|1>
#include <Arduino.h>
#include <iostream>
#include <sstream>
#include <string>
#include "game_view.h"

int main() {
    static GameCore g;
    static GameView v;
    g.seed(7);
    std::string line, op;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        in >> op;
        if (op == "new") {
            NewGameOpts o;
            int n = 1, x = 0;
            std::string a, b;
            in >> n >> x >> a >> b;
            o.twoPlayer = n == 2;
            if (n == 2) o.clockMin = x; else o.level = x;
            strncpy(o.name1, a.c_str(), NAME_LEN - 1);
            strncpy(o.name2, b.c_str(), NAME_LEN - 1);
            o.coach = false;
            g.newGame(o);
            v.clock = ClockState();
            v.clock.minutes = n == 2 ? x : 0;
            v.clock.left[0] = v.clock.left[1] = v.clock.minutes * 60000;
            v.clockRunning = false;
        } else if (op == "m") {
            std::string u;
            in >> u;
            auto sq = [&](int i) { return (int8_t)((8 - (u[i + 1] - '0')) * 8 + u[i] - 'a'); };
            g.humanMove({sq(0), sq(2), u.size() > 4 ? u[4] : (char)0});
        } else if (op == "cpu") g.cpuMove();
        else if (op == "auto") {   // jugada razonable del bando que mueve
            ce::Move m;
            int sc;
            if (!g.over() && ce::search({3, 150}, m, sc)) g.humanMove(m);
        } else if (op == "undo") g.undo();
        else if (op == "resign") { int w = 1; in >> w; g.resign(w == 1); }
        else if (op == "clock") { long a, b; int r; in >> a >> b >> r; v.clock.left[0] = a; v.clock.left[1] = b; v.clockRunning = r; }
        view_from(v, g.snap());
        for (int i = 0; i < v.plies; i++) ce::historyMove(i, v.moves[i]);
        char s[STATE_MAX];
        std::cout.write(s, state_json(v, s, sizeof s)) << "\n";
        moves_json(v, [](void *, const char *t, size_t n) { std::cout.write(t, n); return true; }, nullptr);
        std::cout << std::endl;
    }
}
