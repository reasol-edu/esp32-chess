#include <Arduino.h>
#include <unity.h>
#include <string>
#include <string.h>
#include <vector>
#include "game_view.h"
#include "notation.h"
void setUp() {}
void tearDown() {}

static int at(const char *s) { return (8 - (s[1] - '0')) * 8 + (s[0] - 'a'); }
static ce::Move mv(const char *s) { return {(int8_t)at(s), (int8_t)at(s + 2), s[4]}; }
static void play(NotationBoard &b, const char *u, const char *want) {
    char o[SAN_LEN];
    b.san(mv(u), o);
    TEST_ASSERT_EQUAL_STRING(want, o);
    b.apply(mv(u));
}
static NotationBoard place(const char *fen, bool white) {   // solo la parte de las piezas
    NotationBoard b; memset(b.sq, 0, 64); b.white = white;
    int s = 0;
    for (; *fen; fen++) {
        if (*fen == '/') continue;
        if (*fen > '0' && *fen < '9') { s += *fen - '0'; continue; }
        const char *L = "PNBRQKpnbrqk"; int i = strchr(L, *fen) - L;
        b.sq[s++] = i < 6 ? i + 1 : 5 - i;
    }
    return b;
}

void test_san_basics() {
    NotationBoard b;
    play(b, "e2e4", "e4"); play(b, "e7e5", "e5"); play(b, "g1f3", "Cf3"); play(b, "b8c6", "Cc6"); play(b, "f1b5", "Ab5"); play(b, "a7a6", "a6");
    play(b, "b5c6", "Axc6"); play(b, "d7c6", "dxc6"); play(b, "e1g1", "O-O"); play(b, "d8d2", "Dxd2"); play(b, "c1d2", "Axd2"); play(b, "c8h3", "Ah3");
    play(b, "g2h3", "gxh3"); play(b, "e8c8", "O-O-O");
    TEST_ASSERT_EQUAL(-4, b.sq[at("d8")]); TEST_ASSERT_EQUAL(0, b.sq[at("a8")]); TEST_ASSERT_EQUAL(4, b.sq[at("f1")]);
}
void test_san_mate_and_check() {
    NotationBoard b;
    play(b, "f2f3", "f3"); play(b, "e7e5", "e5"); play(b, "g2g4", "g4"); play(b, "d8h4", "Dh4#");
    NotationBoard c;
    play(c, "e2e4", "e4"); play(c, "f7f5", "f5"); play(c, "d1h5", "Dh5+");
}
void test_san_en_passant_and_promotion() {
    NotationBoard b;
    play(b, "e2e4", "e4"); play(b, "a7a6", "a6"); play(b, "e4e5", "e5"); play(b, "d7d5", "d5"); play(b, "e5d6", "exd6");
    TEST_ASSERT_EQUAL(0, b.sq[at("d5")]);
    NotationBoard p = place("3r3k/4P3/8/8/8/8/8/K7", true);
    play(p, "e7d8q", "exd8=D+");
    p = place("7k/4P3/8/8/8/8/8/K7", true);
    play(p, "e7e8n", "e8=C");
}
void test_san_disambiguation() {
    char o[SAN_LEN];
    auto is = [&](const char *fen, const char *u, const char *want) { place(fen, true).san(mv(u), o); TEST_ASSERT_EQUAL_STRING(want, o); };
    is("k7/8/8/8/8/8/8/KN3N2", "b1d2", "Cbd2");
    is("8/8/8/R7/7k/8/8/R3K3", "a1a3", "T1a3");
    is("8/6k1/8/8/4Q2Q/8/8/K6Q", "h4e1", "Dh4e1");        // tres damas: columna y fila
    is("k3r3/8/8/8/8/8/4N3/1N2K3", "b1c3", "Cc3");         // el otro caballo está clavado
}

// Partidas al azar contra el motor: mismo tablero, mismos jaques y mates, y ninguna notación repetida entre las jugadas legales
void test_san_agrees_with_engine() {
    uint32_t r = 2024;
    int mates = 0;
    for (int g = 0; g < 60; g++) {
        ce::newGame();
        NotationBoard b;
        for (int ply = 0; ply < 200 && ce::status() < ce::ST_MATE; ply++) {
            ce::Move l[256];
            int n = ce::legalMoves(l, 256);
            std::vector<std::string> all;
            for (int i = 0; i < n; i++) {
                char o[SAN_LEN];
                b.san(l[i], o);
                for (auto &x : all) TEST_ASSERT_TRUE_MESSAGE(x != o, o);
                all.push_back(o);
            }
            r = r * 1103515245u + 12345u;
            int k = (r >> 16) % n;
            TEST_ASSERT_TRUE(ce::play(l[k]));
            b.apply(l[k]);
            TEST_ASSERT_EQUAL_MEMORY(ce::board(), b.sq, 64);
            char end = all[k].back();
            ce::Status st = ce::status();
            TEST_ASSERT_EQUAL(st == ce::ST_MATE, end == '#');
            if (st == ce::ST_CHECK || st == ce::ST_PLAY) TEST_ASSERT_EQUAL(st == ce::ST_CHECK, end == '+');
            mates += st == ce::ST_MATE;
        }
    }
    TEST_ASSERT_GREATER_THAN(0, mates);
}

static GameView view(GameCore &g) {
    GameView v;
    view_from(v, g.snap());
    for (int i = 0; i < v.plies; i++) ce::historyMove(i, v.moves[i]);
    return v;
}
static std::string state(const GameView &v) { char b[STATE_MAX]; size_t n = state_json(v, b, sizeof b); TEST_ASSERT_GREATER_THAN(0, n); return std::string(b, n); }
static std::string moves(const GameView &v) {
    std::string s;
    TEST_ASSERT_TRUE(moves_json(v, [](void *c, const char *t, size_t n) { ((std::string *)c)->append(t, n); return true; }, &s));
    return s;
}

void test_state_message() {
    GameCore g;
    NewGameOpts o; o.twoPlayer = true; strcpy(o.name1, "A\"n\\a"); strcpy(o.name2, "Íñigo");
    g.newGame(o);
    TEST_ASSERT_TRUE(state(view(g)).find("\"n\":0,\"h\":2166136261,\"b\":\"rnbqkbnrpppppppp") != std::string::npos);
    g.humanMove(mv("e2e4"));
    GameView v = view(g);
    v.clock.minutes = 5; v.clock.left[0] = 299000; v.clock.left[1] = 300000; v.clockRunning = true;
    std::string s = state(v);
    TEST_ASSERT_TRUE(s.find("\"m\":\"e2e4 e4\"") != std::string::npos);
    TEST_ASSERT_TRUE(s.find("\"n1\":\"A\\\"n\\\\a\",\"n2\":\"Íñigo\",\"c\":[5,299000,300000,1]}") != std::string::npos);
    TEST_ASSERT_LESS_THAN(330, s.size());
}
void test_state_fits_worst_case() {
    GameView v;
    v.game = v.plies = 0;
    memset(v.name1, '"', NAME_LEN - 1); memset(v.name2, '\\', NAME_LEN - 1);
    v.game = 0xFFFFFFFF; v.clock.minutes = 255; v.clock.left[0] = v.clock.left[1] = -2147483647;
    char b[STATE_MAX];
    TEST_ASSERT_GREATER_THAN(0, state_json(v, b, sizeof b));
    TEST_ASSERT_EQUAL(0, state_json(v, b, 100));
}
void test_moves_message_and_hash() {
    GameCore g; g.seed(3); g.newGame(true, 0, false, false);
    TEST_ASSERT_TRUE(moves(view(g)).find("\"m\":\"\"}") != std::string::npos);
    g.humanMove(mv("e2e4"));
    uint32_t h1 = moves_hash(view(g), 1);
    TEST_ASSERT_EQUAL_HEX32(((((2166136261u ^ 52) * 16777619u) ^ 36) * 16777619u ^ 0) * 16777619u, h1);
    g.cpuMove();
    TEST_ASSERT_EQUAL_HEX32(h1, moves_hash(view(g), 1));
    std::string m = moves(view(g));
    TEST_ASSERT_TRUE(m.find("\"m\":\"e2e4 e4,") != std::string::npos);
    TEST_ASSERT_EQUAL('}', m.back());
}
void test_moves_message_long_game() {   // muchas jugadas: varios trozos, todas presentes
    GameView v;
    const char *w[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
    v.plies = VIEW_MAX_PLIES;
    for (int i = 0; i < VIEW_MAX_PLIES; i++) v.moves[i] = mv(w[i % 4]);
    std::string m = moves(v);
    int commas = 0;
    for (char c : m) commas += c == ',';
    TEST_ASSERT_EQUAL(VIEW_MAX_PLIES, commas);   // una es la que separa "g" de "m"
    TEST_ASSERT_FALSE(moves_json(v, [](void *, const char *, size_t) { return false; }, nullptr));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_san_basics);
    RUN_TEST(test_san_mate_and_check);
    RUN_TEST(test_san_en_passant_and_promotion);
    RUN_TEST(test_san_disambiguation);
    RUN_TEST(test_san_agrees_with_engine);
    RUN_TEST(test_state_message);
    RUN_TEST(test_state_fits_worst_case);
    RUN_TEST(test_moves_message_and_hash);
    RUN_TEST(test_moves_message_long_game);
    return UNITY_END();
}
