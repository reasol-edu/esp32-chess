// Lo que se habla con un servidor edu-chess, sin red: direcciones, HTTP y mensajes.
#include <Arduino.h>
#include <unity.h>
#include <string>
#include <vector>
#include "srv_proto.h"
using std::string;

void setUp() {}
void tearDown() {}

void test_addresses() {
    static const struct { const char *in; AddrError e; const char *host; int port; bool tls; const char *text; } T[] = {
        {"ajedrez.example.org", AddrError::OK, "ajedrez.example.org", 443, true, "ajedrez.example.org"},
        {"  https://Ajedrez.Example.org/#/ ", AddrError::OK, "ajedrez.example.org", 443, true, "ajedrez.example.org"},
        {"a.es:8443", AddrError::OK, "a.es", 8443, true, "a.es:8443"},
        {"192.168.1.20", AddrError::OK, "192.168.1.20", 8080, false, "192.168.1.20:8080"},
        {"http://10.0.0.2", AddrError::OK, "10.0.0.2", 80, false, "10.0.0.2:80"},
        {"https://10.0.0.2", AddrError::OK, "10.0.0.2", 443, true, "https://10.0.0.2"},
        {"8.8.8.8", AddrError::OK, "8.8.8.8", 443, true, "8.8.8.8"},
        {"http://ajedrez.example.org", AddrError::PLAIN}, {"http://8.8.8.8:8080", AddrError::PLAIN},
        {"", AddrError::EMPTY}, {"   ", AddrError::EMPTY}, {"ajedrez", AddrError::BAD}, {"a.es/juego", AddrError::BAD}, {"a.es:0", AddrError::BAD}, {"a.es:x", AddrError::BAD},
        {"1.2.3", AddrError::BAD}, {"a b.es", AddrError::BAD}, {"a_b.es", AddrError::BAD}, {".es", AddrError::BAD}, {"es.", AddrError::BAD}};
    for (auto &t : T) {
        SrvAddr a;
        TEST_ASSERT_EQUAL_MESSAGE((int)t.e, (int)srv_addr_parse(t.in, a), t.in);
        if (t.e != AddrError::OK) continue;
        TEST_ASSERT_EQUAL_STRING(t.host, a.host);
        TEST_ASSERT_EQUAL_MESSAGE(t.port, a.port, t.in);
        TEST_ASSERT_EQUAL_MESSAGE(t.tls, a.tls, t.in);
        char s[SRV_ADDR_LEN];
        srv_addr_text(a, s);
        TEST_ASSERT_EQUAL_STRING(t.text, s);
        SrvAddr b;
        TEST_ASSERT_EQUAL((int)AddrError::OK, (int)srv_addr_parse(s, b));   // y al volver a leerla, es la misma
        TEST_ASSERT_TRUE(!strcmp(a.host, b.host) && a.port == b.port && a.tls == b.tls);
    }
}

// Da lo mismo cómo se parta la respuesta
static string read_all(HttpReader &h, const string &raw, size_t step) {
    string body;
    char out[512];
    h.reset();
    for (size_t i = 0; i < raw.size(); i += step) { string p = raw.substr(i, step); body.append(out, h.feed(p.data(), p.size(), out)); }
    return body;
}

void test_http() {
    static const struct { const char *raw, *body; int status; bool done, keep, bad; } T[] = {
        {"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhola!", "hola!", 200, true, true, false},
        {"HTTP/1.1 200 OK\r\ncontent-length: 5\r\nConnection: close\r\n\r\nhola!", "hola!", 200, true, false, false},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nhola\r\nB;x=1\r\n, ¿qué ta\r\n0\r\n\r\n", "hola, ¿qué ta", 200, true, true, false},
        {"HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", "", 404, true, true, false},
        {"HTTP/1.1 204 No Content\r\n\r\n", "", 204, true, true, false},
        {"HTTP/1.0 200 OK\r\n\r\nhasta el final", "hasta el final", 200, false, false, false},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", "", 200, false, true, true},
        {"SSH-2.0-OpenSSH_9\r\n", "", 0, false, true, true}};
    for (auto &t : T)
        for (size_t step : {1, 2, 3, 7, 500}) {
            HttpReader h;
            string b = read_all(h, t.raw, step);
            TEST_ASSERT_EQUAL_STRING(t.body, b.c_str());
            TEST_ASSERT_EQUAL(t.status, h.status());
            TEST_ASSERT_EQUAL_MESSAGE(t.done, h.done(), t.raw);
            TEST_ASSERT_EQUAL_MESSAGE(t.bad, h.bad(), t.raw);
            if (t.done) TEST_ASSERT_EQUAL(t.keep, h.keep());
        }
    string big = "HTTP/1.1 200 OK\r\nX-Larga: " + string(3000, 'x') + "\r\nContent-Length: 2\r\n\r\nok";
    HttpReader h;
    TEST_ASSERT_EQUAL_STRING("ok", read_all(h, big, 100).c_str());
}

void test_request() {
    char b[400];
    SrvAddr a;
    srv_addr_parse("a.es:8443", a);
    TEST_ASSERT_GREATER_THAN(0, http_request(b, sizeof b, a, "POST", "games/x/cmd", "clave", "{}"));
    for (const char *w : {"POST /api/v1/games/x/cmd HTTP/1.1\r\n", "Host: a.es:8443\r\n", "Authorization: Bearer clave\r\n", "X-Edu-Chess: 1\r\n", "Content-Length: 2\r\n\r\n{}"}) TEST_ASSERT_NOT_NULL_MESSAGE(strstr(b, w), w);
    TEST_ASSERT_EQUAL(0, http_request(b, 60, a, "POST", "games/x/cmd", "clave", "{}"));
}

static std::vector<string> got;
static void on(void *, const char *name, char *data, size_t n) { got.push_back(string(name) + "|" + string(data, n)); }
void test_sse() {
    const string s = "data: {\"a\":1}\n\nevent: beat\ndata: 1\n\n: comentario\n\ndata: " + string(200, 'x') + "\n\ndata: fin\n\n";
    for (size_t step : {1, 5, 1000}) {
        static char buf[64];
        SseReader r(buf, sizeof buf);
        got.clear();
        for (size_t i = 0; i < s.size(); i += step) { string p = s.substr(i, step); r.feed(p.data(), p.size(), on, nullptr); }
        TEST_ASSERT_EQUAL(3, got.size());
        TEST_ASSERT_EQUAL_STRING("|{\"a\":1}", got[0].c_str());
        TEST_ASSERT_EQUAL_STRING("beat|1", got[1].c_str());
        TEST_ASSERT_EQUAL_STRING("|fin", got[2].c_str());   // el que no cabe se tira, y sigue
    }
}

void test_me_and_list() {
    SrvMe m;
    const char *t = "{\"api\":1,\"server\":\"Colegio\",\"setup\":false,\"guests\":true,\"name\":\"Ana\",\"guest\":true}";
    TEST_ASSERT_TRUE(srv_parse_me(t, strlen(t), m));
    TEST_ASSERT_TRUE(m.known && m.guest && m.guests && !m.change);
    TEST_ASSERT_EQUAL_STRING("Colegio", m.server);
    t = "{\"api\":1,\"guests\":false,\"setup\":false,\"server\":\"x\"}";
    TEST_ASSERT_TRUE(srv_parse_me(t, strlen(t), m) && !m.known);
    TEST_ASSERT_FALSE(srv_parse_me("<html>", 6, m));

    static SrvList l;
    t = "{\"mine\":[{\"id\":\"abc\",\"ph\":1,\"rival\":\"Luis\",\"guest\":true,\"color\":1,\"min\":5,\"n\":7,\"turn\":true,\"here\":true}],\"open\":[{\"id\":\"MAL!\",\"ph\":0},{\"id\":\"x2\",\"ph\":0,\"rival\":\"Eva\",\"color\":-1,\"min\":0,\"n\":0}],"
        "\"live\":[{\"id\":\"x3\",\"ph\":1,\"names\":[\"Leo\",\"Nora\"],\"see\":true,\"color\":0,\"min\":3,\"n\":2}],\"held\":[]}";
    TEST_ASSERT_TRUE(srv_parse_list(t, strlen(t), l));
    TEST_ASSERT_EQUAL(3, l.n);
    TEST_ASSERT_TRUE(l.row[0].kind == RowKind::MINE && !l.row[0].waiting && l.row[0].turn && l.row[0].here && l.row[0].color == 1 && l.row[0].n == 7);
    TEST_ASSERT_TRUE(l.row[1].kind == RowKind::OPEN && l.row[1].waiting && l.row[1].color == -1);
    TEST_ASSERT_EQUAL_STRING("Nora", l.row[2].b);
    TEST_ASSERT_TRUE(l.row[2].see);
    string many = "{\"mine\":[";
    for (int i = 0; i < 50; i++) many += string(i ? "," : "") + "{\"id\":\"a\"}";
    many += "],\"open\":[],\"live\":[],\"held\":[]}";
    TEST_ASSERT_TRUE(srv_parse_list(many.data(), many.size(), l));
    TEST_ASSERT_EQUAL(SRV_ROWS_EACH, l.n);
}

static const char *START = "rnbqkbnrpppppppp................................PPPPPPPPRNBQKBNR";
static string game(const string &more, const char *board = START) {
    return string("{\"id\":\"p1\",\"b\":\"") + board + "\",\"names\":[\"Ana\",\"Luis\"],\"guest\":[true,false],\"here\":[true,false],\"min\":5,\"left\":[300000,200000]," + more + "}";
}
static bool parse(const string &t, Snapshot &s, NetView &v, SrvGame &g) { return srv_parse_game(t.data(), t.size(), s, v, g); }

void test_game() {
    static Snapshot s;
    NetView v;
    SrvGame g;
    TEST_ASSERT_TRUE(parse(game("\"v\":3,\"ph\":1,\"n\":2,\"m\":\"e7e5 e5\",\"w\":true,\"win\":-1,\"run\":true,\"me\":0,\"u\":2,\"cu\":true,\"l\":\"e2e3e4 g1f3h3\",\"d\":1,\"cd\":false,\"r\":0"), s, v, g));
    TEST_ASSERT_TRUE(s.net && s.twoPlayer && s.humanWhite && s.whiteToMove && !s.over && s.nLegal == 4 && s.plies == 2 && s.hasLast);
    TEST_ASSERT_EQUAL(-4, s.board[0]);
    TEST_ASSERT_EQUAL(200000, s.clock.left[1]);
    TEST_ASSERT_TRUE(v.online && !v.watching && !v.rivalHere && v.undoAsker == NetSide::GUEST && v.drawAsker == NetSide::HOST);
    TEST_ASSERT_EQUAL_STRING("Luis", v.guest);
    TEST_ASSERT_TRUE(g.v == 3 && g.run && !g.waiting);
    const uint32_t match = s.match;
    // Desde el otro lado, y mirando
    TEST_ASSERT_TRUE(parse(game("\"v\":3,\"ph\":1,\"n\":2,\"w\":true,\"win\":-1,\"me\":1,\"l\":\"\""), s, v, g));
    TEST_ASSERT_TRUE(!s.humanWhite && v.rivalHere && s.match == match);
    TEST_ASSERT_EQUAL_STRING("Ana", v.guest);
    TEST_ASSERT_TRUE(parse(game("\"v\":3,\"ph\":1,\"n\":2,\"w\":true,\"win\":-1,\"me\":-1,\"l\":\"\""), s, v, g));
    TEST_ASSERT_TRUE(v.watching && s.humanWhite && s.nLegal == 0);
    // Una coronación cuenta como cuatro jugadas
    string b(64, '.');
    b[8] = 'P'; b[60] = 'K'; b[7] = 'k';
    TEST_ASSERT_TRUE(parse(game("\"v\":3,\"ph\":1,\"n\":2,\"w\":true,\"win\":-1,\"me\":0,\"l\":\"a7a8\"", b.c_str()), s, v, g));
    TEST_ASSERT_EQUAL(4, s.nLegal);
    // Esperando rival
    TEST_ASSERT_TRUE(parse(game("\"v\":0,\"ph\":0,\"n\":0,\"w\":true,\"win\":-1,\"me\":-1,\"l\":\"\",\"want\":2,\"code\":\"abc234\""), s, v, g));
    TEST_ASSERT_TRUE(g.waiting && g.want == 2);
    TEST_ASSERT_EQUAL_STRING("abc234", g.code);
}

void test_endings() {
    static Snapshot s;
    NetView v;
    SrvGame g;
    static const struct { const char *why; int win; ce::Status st; int resigned, flag; NetEnding e; } T[] = {
        {"mate", 0, ce::ST_MATE, 0, 0, NetEnding::NORMAL}, {"resign", 0, ce::ST_PLAY, 2, 0, NetEnding::NORMAL}, {"time", 1, ce::ST_PLAY, 1, 1, NetEnding::NORMAL},
        {"absence", 0, ce::ST_PLAY, 2, 0, NetEnding::ABSENCE}, {"agreed", -1, ce::ST_PLAY, 0, 0, NetEnding::AGREED}, {"stalemate", -1, ce::ST_STALEMATE, 0, 0, NetEnding::NORMAL},
        {"fifty", -1, ce::ST_DRAW_50, 0, 0, NetEnding::NORMAL}, {"closed", -1, ce::ST_PLAY, 0, 0, NetEnding::VOID_}, {"cancelled", -1, ce::ST_PLAY, 0, 0, NetEnding::VOID_}};
    for (auto &t : T) {
        TEST_ASSERT_TRUE(parse(game(string("\"v\":9,\"ph\":2,\"n\":4,\"w\":true,\"me\":0,\"l\":\"\",\"win\":") + std::to_string(t.win) + ",\"why\":\"" + t.why + "\",\"r\":2,\"next\":\"p2\""), s, v, g));
        TEST_ASSERT_TRUE_MESSAGE(s.over && s.status == t.st && s.resigned == t.resigned && s.flagFell == t.flag && v.ending == t.e, t.why);
        TEST_ASSERT_TRUE(v.rematch[1] && !v.rematch[0]);
        TEST_ASSERT_EQUAL_STRING("p2", g.next);
    }
}

void test_nonsense() {
    static Snapshot s;
    NetView v;
    SrvGame g;
    const string ok = "\"v\":3,\"ph\":1,\"n\":2,\"w\":true,\"win\":-1,\"me\":0,\"l\":\"e2e4\"";
    TEST_ASSERT_TRUE(parse(game(ok), s, v, g));
    TEST_ASSERT_FALSE(parse(game(ok, "corto"), s, v, g));
    TEST_ASSERT_FALSE(parse(game(ok, string(64, 'z').c_str()), s, v, g));
    for (const char *bad : {"\"ph\":7,\"n\":2,\"me\":0", "\"ph\":1,\"n\":-2,\"me\":0", "\"ph\":1,\"n\":2,\"me\":5", "\"ph\":1,\"n\":2,\"me\":0,\"l\":\"z9e4\"", "\"ph\":1,\"n\":2,\"me\":0,\"l\":\"e2e\"", "\"ph\":1,\"n\":2,\"me\":0,\"win\":4"})
        TEST_ASSERT_FALSE_MESSAGE(parse(game(bad), s, v, g), bad);
    string t = game(ok);   // cortado por cualquier sitio, ni se cae ni se lo cree
    for (size_t n = 0; n < t.size(); n++) TEST_ASSERT_FALSE(srv_parse_game(t.data(), n, s, v, g));
}

void test_orders() {
    char b[100];
    TEST_ASSERT_GREATER_THAN(0, srv_cmd_json(NetOrder::MOVE, 7, ce::Move{8, 0, 'q'}, b, sizeof b));
    TEST_ASSERT_EQUAL_STRING("{\"do\":\"move\",\"v\":7,\"m\":\"a7a8q\"}", b);
    srv_cmd_json(NetOrder::DRAW_YES, 7, {0, 0, 0}, b, sizeof b);
    TEST_ASSERT_EQUAL_STRING("{\"do\":\"drawyes\",\"v\":7,\"m\":\"\"}", b);
    TEST_ASSERT_EQUAL(0, srv_cmd_json(NetOrder::LEAVE, 7, {0, 0, 0}, b, sizeof b));
    SrvNew n;
    n.color = 2; n.minutes = 10; n.watch = 1; n.code = true;
    srv_new_json(n, b, sizeof b);
    TEST_ASSERT_EQUAL_STRING("{\"color\":2,\"minutes\":10,\"watch\":1,\"users\":false,\"private\":true}", b);
    srv_name_json("A\"b\\", b, sizeof b);
    TEST_ASSERT_EQUAL_STRING("{\"name\":\"A\\\"b\\\\\",\"device\":true}", b);
    char f[8];
    TEST_ASSERT_TRUE(srv_field("{\"id\":\"abc\"}", 12, "id", f, sizeof f));
    TEST_ASSERT_FALSE(srv_field("{\"id\":\"abcdefghi\"}", 18, "id", f, sizeof f));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_addresses);
    RUN_TEST(test_http);
    RUN_TEST(test_request);
    RUN_TEST(test_sse);
    RUN_TEST(test_me_and_list);
    RUN_TEST(test_game);
    RUN_TEST(test_endings);
    RUN_TEST(test_nonsense);
    RUN_TEST(test_orders);
    return UNITY_END();
}
