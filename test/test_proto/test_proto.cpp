// Mensajes para jugar en red. Lo que hay aquí escrito a mano es el contrato con otros aparatos y con páginas ya abiertas: si un cambio
// obliga a tocarlo, hay que subir NET_API_VERSION (include/version.h).
#include <Arduino.h>
#include <unity.h>
#include <string>
#include <string.h>
#include "net_proto.h"
#include "notation.h"
#include "version.h"
void setUp() {}
void tearDown() {}

static void rnd(void *o, size_t n) { static uint8_t k = 0; for (size_t i = 0; i < n; i++) ((uint8_t *)o)[i] = ++k; }
static ce::Move mv(const char *u) { ce::Move m; TEST_ASSERT_TRUE(move_parse(u, m)); return m; }

struct Table {
    GameCore g; NetSession n{rnd}; NewGameOpts offer; char key[NET_KEY_LEN];
    Table() { strcpy(offer.name1, "Ana"); offer.clockMin = 5; }
    void sit() { n.open(true); n.join("Luis", 1, 0, key); n.link(key, true, 0); net_apply(g, n.answer(true, 0), offer, "Luis"); }
    void send(NetSide s, NetOrder o, const char *u = nullptr) {
        NetCmd c; c.order = o; c.match = g.snap().match; c.ply = g.snap().plies; if (u) c.move = mv(u);
        NetStep st = n.command(s, c, g.snap()); TEST_ASSERT_TRUE(st.reply == NetReply::OK); net_apply(g, st, offer, "Luis");
    }
    GameView view() {
        GameView v; view_from(v, g.snap()); v.net = net_view(n, offer, g.snap()); v.clock = g.clock();
        for (int i = 0; i < v.plies; i++) ce::historyMove(i, v.moves[i]);
        return v;
    }
    std::string player() { char b[PLAYER_MAX]; size_t k = player_json(view(), b, sizeof b); TEST_ASSERT_GREATER_THAN(0, k); return std::string(b, k); }
    std::string p() { std::string s = player(); return s.substr(s.find("\"p\":")); }
    std::string hello(HelloInfo h = {true, false, true}) { char b[HELLO_MAX]; size_t k = hello_json(h, net_view(n, offer, g.snap()), b, sizeof b); return std::string(b, k); }
};

void test_contract() {
    TEST_ASSERT_EQUAL_MESSAGE(1, NET_API_VERSION, "al subir la versión, revisar aquí todos los mensajes");
    Table t; const std::string A = "{\"api\":1,\"app\":\"" APP_VERSION "\",";
    TEST_ASSERT_EQUAL_STRING((A + "\"live\":1,\"code\":0,\"play\":1,\"net\":0,\"ask\":0,\"new\":1,\"hw\":1,\"min\":0,\"host\":\"\",\"guest\":\"\"}").c_str(), t.hello().c_str());
    t.n.open(true);
    TEST_ASSERT_EQUAL_STRING((A + "\"live\":0,\"code\":0,\"play\":1,\"net\":1,\"ask\":0,\"new\":1,\"hw\":1,\"min\":5,\"host\":\"Ana\",\"guest\":\"\"}").c_str(), t.hello({false, false, true}).c_str());
    t.sit();
    TEST_ASSERT_EQUAL_STRING((A + "\"live\":1,\"code\":0,\"play\":1,\"net\":2,\"ask\":0,\"new\":0,\"hw\":1,\"min\":5,\"host\":\"Ana\",\"guest\":\"Luis\"}").c_str(), t.hello().c_str());
    std::string id = std::to_string(t.g.snap().match);
    t.send(NetSide::HOST, NetOrder::MOVE, "e2e4");
    TEST_ASSERT_EQUAL_STRING(("{\"g\":" + std::to_string(t.g.snap().game) + ",\"n\":1,\"h\":4061291807,\"m\":\"e2e4 e4\",\"b\":\"rnbqkbnrpppppppp....................P...........PPPP.PPPRNBQKBNR\",\"w\":0,\"st\":0,\"over\":0,"
        "\"res\":0,\"two\":1,\"lv\":1,\"hw\":1,\"wait\":0,\"net\":2,\"n1\":\"Ana\",\"n2\":\"Luis\",\"c\":[5,300000,300000,0],\"p\":{\"id\":" + id + ",\"w\":0,\"u\":0,\"r\":0,"
        "\"l\":\"b8c6a6 g8h6f6 a7a6a5 b7b6b5 c7c6c5 d7d6d5 e7e6e5 f7f6f5 g7g6g5 h7h6h5\"}}").c_str(), t.player().c_str());
    char b[REPLY_MAX];
    static const char *const R[] = {"ok", "repeated", "stale", "not_now", "illegal", "busy", "denied", "closed"};
    for (int i = 0; i < 8; i++) { reply_json((NetReply)i, nullptr, b, sizeof b); TEST_ASSERT_EQUAL_STRING((std::string("{\"r\":\"") + R[i] + "\"}").c_str(), b); }
    TEST_ASSERT_GREATER_THAN(0, reply_json(NetReply::OK, t.key, b, sizeof b));
    TEST_ASSERT_EQUAL_STRING((std::string("{\"r\":\"ok\",\"key\":\"") + t.key + "\"}").c_str(), b);
    reply_api_json(b, sizeof b); TEST_ASSERT_EQUAL_STRING("{\"r\":\"api\",\"api\":1}", b);
}

void test_pending_things() {
    Table t; t.sit(); std::string id = "\"p\":{\"id\":" + std::to_string(t.g.snap().match) + ",\"w\":0,";
    TEST_ASSERT_EQUAL_STRING((id + "\"u\":0,\"r\":0,\"l\":\"\"}}").c_str(), t.p().c_str());     // no le toca: sin jugadas
    t.send(NetSide::HOST, NetOrder::MOVE, "f2f3"); t.send(NetSide::GUEST, NetOrder::MOVE, "e7e5");
    t.send(NetSide::GUEST, NetOrder::UNDO_ASK); TEST_ASSERT_TRUE(t.p().find("\"u\":1") != std::string::npos);
    t.send(NetSide::HOST, NetOrder::UNDO_NO); TEST_ASSERT_TRUE(t.p().find("\"u\":3") != std::string::npos);
    t.send(NetSide::HOST, NetOrder::MOVE, "g2g4"); TEST_ASSERT_TRUE(t.p().find("\"u\":0") != std::string::npos);
    t.send(NetSide::HOST, NetOrder::UNDO_ASK); TEST_ASSERT_TRUE(t.p().find("\"u\":2") != std::string::npos);
    t.send(NetSide::GUEST, NetOrder::MOVE, "d8h4"); TEST_ASSERT_TRUE(t.g.over());
    t.send(NetSide::GUEST, NetOrder::REMATCH); TEST_ASSERT_TRUE(t.p().find("\"r\":1,\"l\":\"\"") != std::string::npos);
    TEST_ASSERT_TRUE(t.player().find("\"net\":2") != std::string::npos);
    t.n.link(t.key, false, 5); TEST_ASSERT_TRUE(t.hello().find("\"net\":3") != std::string::npos);
}

// Una posición con 218 jugadas legales, nombres llenos de caracteres que hay que escapar y números enormes
void test_player_message_fits() {
    static GameView v;
    GameCore g; TEST_ASSERT_TRUE(g.loadFen("R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 w - -", true, 0));
    view_from(v, g.snap()); v.nLegal = g.snap().nLegal; memcpy(v.legal, g.snap().legal, sizeof v.legal); TEST_ASSERT_EQUAL(218, v.nLegal);
    v.humanWhite = false; v.match = v.game = 0xFFFFFFFF; v.clock.minutes = 255; v.clock.left[0] = v.clock.left[1] = -2147483647; v.plies = 0;
    memset(v.name1, '"', NAME_LEN - 1); memset(v.name2, '\\', NAME_LEN - 1);
    char b[PLAYER_MAX]; size_t n = player_json(v, b, sizeof b);
    TEST_ASSERT_GREATER_THAN(700, n); TEST_ASSERT_EQUAL('}', b[n - 1]); char m[40]; snprintf(m, sizeof m, "%u de %u bytes", (unsigned)n, (unsigned)PLAYER_MAX); TEST_MESSAGE(m);
    for (size_t cap = 0; cap < n; cap += 7) TEST_ASSERT_EQUAL(0, player_json(v, b, cap));      // y si no cabe, no se sale
    NetView w; memset(w.host, '"', NAME_LEN - 1); memset(w.guest, '\\', NAME_LEN - 1); w.phase = NetPhase::OPEN; w.minutes = 255;
    char h[HELLO_MAX]; TEST_ASSERT_GREATER_THAN(0, hello_json({true, true, true}, w, h, sizeof h));
}
void test_promotions_are_one_destination() {
    static GameView v; GameCore g; g.loadFen("8/P6k/8/8/8/8/8/K7 w - -", true, 0);
    view_from(v, g.snap()); v.nLegal = g.snap().nLegal; memcpy(v.legal, g.snap().legal, sizeof v.legal); v.humanWhite = false; v.plies = 0;
    char b[PLAYER_MAX]; player_json(v, b, sizeof b); TEST_ASSERT_NOT_NULL(strstr(b, "\"l\":\"a7a8 a1"));
}

static bool cmd(const std::string &s, CmdMsg &m) { return parse_cmd(s.data(), s.size(), m); }
void test_parse() {
    JoinMsg j; std::string s = "{\"api\":1,\"name\":\"  Lucía\\u0007 \",\"nuevo\":[1,2]}";
    TEST_ASSERT_TRUE(parse_join(s.data(), s.size(), j)); TEST_ASSERT_EQUAL(1, j.api); TEST_ASSERT_EQUAL_STRING("Lucía", j.name);
    s = "{\"api\":2}"; TEST_ASSERT_TRUE(parse_join(s.data(), s.size(), j)); TEST_ASSERT_EQUAL(2, j.api); TEST_ASSERT_EQUAL_STRING("Invitado", j.name);
    for (const char *bad : {"", "{", "[]", "null", "{\"name\":\"x\"}", "{\"api\":\"1\"}"}) TEST_ASSERT_FALSE_MESSAGE(parse_join(bad, strlen(bad), j), bad);
    const std::string K = "\"key\":\"0123456789abcdef0123456789abcdef\"";
    CmdMsg m;
    TEST_ASSERT_TRUE(cmd("{" + K + ",\"do\":\"move\",\"id\":4294967295,\"n\":12,\"m\":\"e7e8q\"}", m));
    TEST_ASSERT_TRUE(m.verb == NetVerb::ORDER && m.cmd.order == NetOrder::MOVE); TEST_ASSERT_EQUAL_UINT32(4294967295u, m.cmd.match); TEST_ASSERT_EQUAL(12, m.cmd.ply);
    TEST_ASSERT_EQUAL(12, m.cmd.move.from); TEST_ASSERT_EQUAL(4, m.cmd.move.to); TEST_ASSERT_EQUAL('q', m.cmd.move.promo);
    TEST_ASSERT_TRUE(cmd("{" + K + ",\"do\":\"ping\"}", m) && m.verb == NetVerb::PING);
    TEST_ASSERT_TRUE(cmd("{" + K + ",\"do\":\"cancel\"}", m) && m.verb == NetVerb::CANCEL);
    TEST_ASSERT_TRUE(cmd("{" + K + ",\"do\":\"leave\"}", m) && m.cmd.order == NetOrder::LEAVE);
    TEST_ASSERT_TRUE(cmd("{" + K + ",\"do\":\"no\",\"id\":7,\"n\":0}", m) && m.cmd.order == NetOrder::UNDO_NO);
    for (const char *bad : {",\"do\":\"move\",\"id\":1,\"n\":0}", ",\"do\":\"move\",\"id\":1,\"n\":0,\"m\":\"e2e9\"}", ",\"do\":\"move\",\"id\":1,\"n\":0,\"m\":\"e7e8k\"}",
                            ",\"do\":\"move\",\"id\":-1,\"n\":0,\"m\":\"e2e4\"}", ",\"do\":\"resign\",\"n\":0}", ",\"do\":\"resign\",\"id\":1,\"n\":\"0\"}", ",\"do\":\"baila\"}", "}", ",\"do\":3}"})
        TEST_ASSERT_FALSE_MESSAGE(cmd("{" + K + bad, m), bad);
    TEST_ASSERT_FALSE(cmd("{\"key\":\"corta\",\"do\":\"ping\"}", m)); TEST_ASSERT_FALSE(cmd("{\"key\":5,\"do\":\"ping\"}", m));
}
void test_who_may_ask() {
    for (const char *h : {"192.168.1.50", "192.168.1.50:80", "ajedrez.local", "Ajedrez.LOCAL:80", "ajedrez", "ajedrez.lan"}) TEST_ASSERT_TRUE_MESSAGE(host_is_local(h), h);
    for (const char *h : {"", ":80", "malo.com", "192.168.1.50.malo.com", "ajedrez.local.malo.com", ".local", "xlocal.es"}) TEST_ASSERT_FALSE_MESSAGE(host_is_local(h), h);
    TEST_ASSERT_TRUE(origin_ok("", "192.168.1.50")); TEST_ASSERT_TRUE(origin_ok("http://192.168.1.50", "192.168.1.50")); TEST_ASSERT_TRUE(origin_ok("http://ajedrez.local", "ajedrez.local"));
    for (const char *o : {"null", "http://malo.com", "https://192.168.1.50", "http://192.168.1.5", "http://192.168.1.50.malo.com"}) TEST_ASSERT_FALSE_MESSAGE(origin_ok(o, "192.168.1.50"), o);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_contract); RUN_TEST(test_pending_things); RUN_TEST(test_player_message_fits); RUN_TEST(test_promotions_are_one_destination);
    RUN_TEST(test_parse); RUN_TEST(test_who_may_ask);
    return UNITY_END();
}
