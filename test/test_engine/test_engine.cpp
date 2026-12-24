#include <Arduino.h>
#include <unity.h>
#include "chess_api.h"
using namespace ce;

static int perft_like(int depth) {  // cuenta nodos usando solo la API (play/undo)
    if (depth == 0) return 1;
    Move mv[200];
    int n = legalMoves(mv, 200), total = 0;
    for (int i = 0; i < n; i++) {
        TEST_ASSERT_TRUE(play(mv[i]));
        total += perft_like(depth - 1);
        TEST_ASSERT_TRUE(undoPly());
    }
    return total;
}

void setUp() {}
void tearDown() {}

void test_start_has_20_moves() {
    newGame();
    Move mv[200];
    TEST_ASSERT_EQUAL(20, legalMoves(mv, 200));
    TEST_ASSERT_TRUE(whiteToMove());
}

void test_perft_start() {  // valores de referencia: 20, 400, 8902
    newGame();
    TEST_ASSERT_EQUAL(20, perft_like(1));
    TEST_ASSERT_EQUAL(400, perft_like(2));
    TEST_ASSERT_EQUAL(8902, perft_like(3));
}

void test_perft_kiwipete() {  // posición con enroques, al paso y coronaciones; referencia: 48, 2039
    TEST_ASSERT_TRUE(setFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -"));
    TEST_ASSERT_EQUAL(48, perft_like(1));
    TEST_ASSERT_EQUAL(2039, perft_like(2));
}

void test_fools_mate() {
    newGame();
    const char *seq[][2] = {{"f2", "f3"}, {"e7", "e5"}, {"g2", "g4"}, {"d8", "h4"}};
    for (auto &m : seq) {
        Move mv{(int8_t)((8 - (m[0][1] - '0')) * 8 + (m[0][0] - 'a')), (int8_t)((8 - (m[1][1] - '0')) * 8 + (m[1][0] - 'a')), 0};
        TEST_ASSERT_TRUE(play(mv));
    }
    TEST_ASSERT_EQUAL(ST_MATE, status());
}

void test_stalemate() {
    TEST_ASSERT_TRUE(setFen("7k/5Q2/6K1/8/8/8/8/8 b - -"));
    TEST_ASSERT_EQUAL(ST_STALEMATE, status());
}

void test_search_finds_mate_in_one() {
    TEST_ASSERT_TRUE(setFen("6k1/5ppp/8/8/8/8/8/R5K1 w - -"));  // Ra8#
    Move best; int sc;
    TEST_ASSERT_TRUE(search({4, 2000}, best, sc));
    TEST_ASSERT_EQUAL(56, best.from);  // a1
    TEST_ASSERT_EQUAL(0, best.to);     // a8
}

void test_depth1_is_fast_and_legal() {
    newGame();
    Move best; int sc;
    unsigned long t0 = millis();
    TEST_ASSERT_TRUE(search({1, 5000}, best, sc));
    TEST_ASSERT_LESS_THAN(500, (int)(millis() - t0));
    TEST_ASSERT_TRUE(play(best));
}

static bool is_legal(const Move &m) {
    Move mv[256];
    int n = legalMoves(mv, 256);
    for (int i = 0; i < n; i++) if (mv[i] == m) return true;
    return false;
}

static Move sq(const char *a, const char *b, char promo = 0) {
    return Move{(int8_t)((8 - (a[1] - '0')) * 8 + (a[0] - 'a')), (int8_t)((8 - (b[1] - '0')) * 8 + (b[0] - 'a')), promo};
}

void test_castling_and_undo() {
    TEST_ASSERT_TRUE(setFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq -"));
    TEST_ASSERT_TRUE(play(sq("e1", "g1")));  // enroque corto
    TEST_ASSERT_EQUAL(6, board()[62] == 6 ? 6 : 0);
    TEST_ASSERT_EQUAL(4, board()[61]);       // torre en f1
    TEST_ASSERT_TRUE(play(sq("e8", "c8")));  // enroque largo negro
    TEST_ASSERT_EQUAL(-4, board()[3]);       // torre en d8
    TEST_ASSERT_TRUE(undoPly());
    TEST_ASSERT_TRUE(undoPly());
    TEST_ASSERT_EQUAL(6, board()[60]);       // rey blanco de vuelta en e1
    TEST_ASSERT_EQUAL(4, board()[63]);
    TEST_ASSERT_EQUAL(0, plies());
}

void test_en_passant() {
    TEST_ASSERT_TRUE(setFen("4k3/8/8/8/3p4/8/4P3/4K3 w - -"));
    TEST_ASSERT_TRUE(play(sq("e2", "e4")));
    TEST_ASSERT_TRUE(play(sq("d4", "e3")));  // captura al paso
    TEST_ASSERT_EQUAL(0, board()[36]);       // el peón blanco de e4 desaparece
    TEST_ASSERT_EQUAL(-1, board()[44]);
}

void test_promotion() {
    TEST_ASSERT_TRUE(setFen("8/P6k/8/8/8/8/8/K7 w - -"));
    Move mv[50];
    int n = legalMoves(mv, 50), promos = 0;
    for (int i = 0; i < n; i++) if (mv[i].promo) promos++;
    TEST_ASSERT_EQUAL(4, promos);
    TEST_ASSERT_TRUE(play(sq("a7", "a8", 'n')));
    TEST_ASSERT_EQUAL(2, board()[0]);
}

void test_illegal_move_rejected() {
    newGame();
    TEST_ASSERT_FALSE(play(sq("e2", "e5")));
    TEST_ASSERT_FALSE(play(sq("e7", "e5")));  // no es su turno
    TEST_ASSERT_EQUAL(0, plies());
}

void test_threefold_repetition() {
    newGame();
    const char *s[] = {"g1","f3","g8","f6","f3","g1","f6","g8"};
    for (int r = 0; r < 2; r++)
        for (int i = 0; i < 8; i += 2) TEST_ASSERT_TRUE(play(sq(s[i], s[i + 1])));
    TEST_ASSERT_EQUAL(ST_DRAW_REPETITION, status());
}

void test_search_time_by_level() {
    const int depths[] = {1, 2, 3, 4, 5, 6};
    for (int d : depths) {
        newGame();
        play(sq("e2", "e4")); play(sq("e7", "e5")); play(sq("g1", "f3")); play(sq("b8", "c6"));
        Move best; int sc;
        unsigned long t0 = millis();
        TEST_ASSERT_TRUE(search({d, 4000}, best, sc));
        printf("  profundidad %d: %lu ms\n", d, millis() - t0);
        TEST_ASSERT_TRUE(play(best));
    }
}

void test_no_castling_with_another_rook() {  // la torre de h1 se captura y otra ocupa su casilla: ya no se puede enrocar
    TEST_ASSERT_TRUE(setFen("4k3/8/8/8/8/6n1/8/R3K2R b KQ -"));
    const char *seq[][2] = {{"g3", "h1"}, {"a1", "a4"}, {"h1", "g3"}, {"a4", "h4"}, {"e8", "d8"}, {"h4", "h1"}, {"g3", "f5"}};
    for (auto &m : seq) TEST_ASSERT_TRUE(play(sq(m[0], m[1])));
    TEST_ASSERT_FALSE(is_legal(sq("e1", "g1")));
}

void test_position_with_218_moves() {  // muchas damas: antes se desbordaba la lista y devolvía 0 (ahogado)
    TEST_ASSERT_TRUE(setFen("R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 w - -"));
    Move mv[256];
    TEST_ASSERT_EQUAL(218, legalMoves(mv, 256));
    TEST_ASSERT_EQUAL(ST_PLAY, status());
    Move best; int sc;
    TEST_ASSERT_TRUE(search({6, 300}, best, sc));
    TEST_ASSERT_TRUE(is_legal(best));
}

void test_perft_deeper() {  // al paso, clavadas, coronaciones y pérdida de enroques; referencias publicadas
    TEST_ASSERT_TRUE(setFen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - -"));
    TEST_ASSERT_EQUAL(2812, perft_like(3));
    TEST_ASSERT_TRUE(setFen("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq -"));
    TEST_ASSERT_EQUAL(9467, perft_like(3));
}

void test_undo_restores_whole_position() {
    TEST_ASSERT_TRUE(setFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -"));
    uint32_t r = 12345;
    char fen0[100], fen1[100];
    for (int step = 0; step < 60 && status() < ST_MATE; step++) {
        toFen(fen0, sizeof fen0);
        Move mv[256];
        int n = legalMoves(mv, 256);
        for (int i = 0; i < n; i++) {
            TEST_ASSERT_TRUE(play(mv[i]));
            TEST_ASSERT_TRUE(undoPly());
            toFen(fen1, sizeof fen1);
            TEST_ASSERT_EQUAL_STRING(fen0, fen1);
        }
        r = r * 1103515245u + 12345u;
        TEST_ASSERT_TRUE(play(mv[(r >> 16) % n]));
    }
}

void test_interrupted_search_keeps_a_sound_move() {  // la dama se pierde si no se mueve: una rama a medias no debe tapar eso
    for (int ms = 1; ms <= 40; ms += 3) {
        TEST_ASSERT_TRUE(setFen("r1b1kbnr/pppp1ppp/2n5/4p1q1/4P3/3P4/PPPN1PPP/R1BQKBNR w KQkq -"));  // Cf3 o Axg5: hay dama gratis
        TEST_ASSERT_TRUE(play(sq("d2", "f3")));
        Move best; int sc;
        TEST_ASSERT_TRUE(search({20, (uint32_t)ms}, best, sc));
        TEST_ASSERT_EQUAL(sq("g5", "g5").from, best.from);   // la dama negra atacada se mueve
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_start_has_20_moves);
    RUN_TEST(test_perft_start);
    RUN_TEST(test_perft_kiwipete);
    RUN_TEST(test_fools_mate);
    RUN_TEST(test_stalemate);
    RUN_TEST(test_search_finds_mate_in_one);
    RUN_TEST(test_depth1_is_fast_and_legal);
    RUN_TEST(test_castling_and_undo);
    RUN_TEST(test_en_passant);
    RUN_TEST(test_promotion);
    RUN_TEST(test_illegal_move_rejected);
    RUN_TEST(test_threefold_repetition);
    RUN_TEST(test_search_time_by_level);
    RUN_TEST(test_no_castling_with_another_rook);
    RUN_TEST(test_position_with_218_moves);
    RUN_TEST(test_perft_deeper);
    RUN_TEST(test_undo_restores_whole_position);
    RUN_TEST(test_interrupted_search_keeps_a_sound_move);
    return UNITY_END();
}
