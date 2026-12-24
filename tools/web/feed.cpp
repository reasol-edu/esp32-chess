// Partida para probar la página sin la placa: lee órdenes por la entrada y escribe tras cada una el estado y la lista de jugadas,
// en cuatro líneas (estado, jugadas, estado para quien juega y respuesta), con el mismo código que usa el aparato. Lo maneja tools/web/dev.py.
//   new <1|2> <nivel|minutos> [nombre1] [nombre2] | m <e2e4> | cpu | auto | undo | resign <1|2> | clock <ms> <ms> <0|1>
// Partida en red. Del anfitrión: open <w|b> <minutos> [nombre] | yes | no | close | hm <e2e4> | hundo | hyes | hno | hresign | hagain
// Del servidor: hello <mirar> <código> | join <ip> <json> | cmd <json> | link <clave> <0|1> | seat <clave>
#include <Arduino.h>
#include <iostream>
#include <sstream>
#include <string>
#include <random>
#include "net_proto.h"
#include "notation.h"
#include "version.h"

int main() {
    static GameCore g;
    static GameView v;
    g.seed(7);
    static NetSession net([](void *o, size_t n) { static std::random_device r; for (size_t i = 0; i < n; i++) ((char *)o)[i] = r(); });
    NewGameOpts offer;
    auto step = [&](const NetStep &st) { net_apply(g, st, offer, net.guest_name()); if (st.act != NetDo::NONE) v.clock = g.clock(); return st.reply; };
    auto host = [&](NetOrder o, ce::Move m = {0, 0, 0}) { NetCmd c; c.order = o; c.match = g.snap().match; c.ply = g.snap().plies; c.move = m; step(net.command(NetSide::HOST, c, g.snap())); };
    std::string line, op;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        in >> op;
        char out[PLAYER_MAX] = "-";
        size_t outLen = 1;
        std::string rest, key;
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
            net.close();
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
        else if (op == "open") { char w = 'w'; int m = 0; in >> w >> m >> rest; offer = NewGameOpts(); offer.clockMin = m; strncpy(offer.name1, rest.c_str(), NAME_LEN - 1); net.open(w == 'w'); }
        else if (op == "yes" || op == "no") step(net.answer(op == "yes", 0));
        else if (op == "close") net.close();
        else if (op == "hm") { ce::Move m; in >> rest; if (move_parse(rest.c_str(), m)) host(NetOrder::MOVE, m); }
        else if (op == "hundo") host(NetOrder::UNDO_ASK);
        else if (op == "hyes") host(NetOrder::UNDO_YES);
        else if (op == "hno") host(NetOrder::UNDO_NO);
        else if (op == "hresign") host(NetOrder::RESIGN);
        else if (op == "hagain") host(NetOrder::REMATCH);
        else if (op == "link") { int up = 0; in >> key >> up; net.link(key.c_str(), up, 0); }
        else if (op == "seat") { in >> key; out[0] = '0' + (int)net.seat(key.c_str()); }
        else if (op == "hello") { HelloInfo h; h.play = true; in >> h.live >> h.code; outLen = hello_json(h, net_view(net, offer, g.snap()), out, sizeof out); }
        else if (op == "join") {
            uint32_t who = 0; JoinMsg j; char k[NET_KEY_LEN] = "";
            in >> who; std::getline(in, rest);
            outLen = !parse_join(rest.data(), rest.size(), j) ? 0 : j.api != NET_API_VERSION ? reply_api_json(out, sizeof out) : (net.tick(0), reply_json(net.join(j.name, who, 0, k), k, out, sizeof out));
        } else if (op == "cmd") {
            CmdMsg c;
            std::getline(in, rest);
            if (!parse_cmd(rest.data(), rest.size(), c)) outLen = 0;
            else {
                NetSeat s = net.seat(c.key);
                NetReply r = s == NetSeat::NONE ? NetReply::CLOSED : NetReply::OK;
                if (c.verb == NetVerb::CANCEL) net.cancel(c.key);
                else if (c.verb == NetVerb::ORDER) r = s == NetSeat::GUEST ? step(net.command(NetSide::GUEST, c.cmd, g.snap())) : NetReply::CLOSED;
                outLen = reply_json(r, nullptr, out, sizeof out);
            }
        }
        view_from(v, g.snap());
        v.net = net_view(net, offer, g.snap());
        for (int i = 0; i < v.plies; i++) ce::historyMove(i, v.moves[i]);
        char s[STATE_MAX];
        std::cout.write(s, state_json(v, s, sizeof s)) << "\n";
        moves_json(v, [](void *, const char *t, size_t n) { std::cout.write(t, n); return true; }, nullptr);
        char p[PLAYER_MAX];
        size_t n = net.phase() == NetPhase::PLAYING ? player_json(v, p, sizeof p) : 0;
        std::cout << "\n" << std::string(p, n) << "\n" << std::string(out, outLen) << std::endl;
    }
}
