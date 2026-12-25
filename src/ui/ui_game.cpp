#include "ui_game.h"
#include "ui_avatar.h"
#include "ui_config.h"
#include "ui_online.h"
#include "ip_logic.h"
#include "version.h"
#include "pieces.h"
#include "ppa_fx.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <initializer_list>

LV_FONT_DECLARE(lv_font_montserrat_14);
LV_FONT_DECLARE(lv_font_montserrat_28);
LV_FONT_DECLARE(lv_font_montserrat_32);
LV_FONT_DECLARE(lv_font_montserrat_42);
LV_FONT_DECLARE(lv_font_montserrat_48);

// ── Geometría (pantalla 1024x600) ─────────────────────────────────────────
static const int SQ = 70;                 // casilla
static const int BX = 20, BY = 20;        // esquina del tablero
static const int PX = 612, PW = 392;      // panel derecho
static const int PIECE_OFF = (SQ - PIECE_PX) / 2;

// ── Paleta ────────────────────────────────────────────────────────────────
static lv_color_t C(uint32_t h) { return lv_color_hex(h); }
static const uint32_t COL_LIGHT = 0xF0D9B5, COL_DARK = 0xB58863;
static const uint32_t COL_LAST_L = 0xD9DE72, COL_LAST_D = 0xB5B445;
static const uint32_t COL_SEL_L = 0x8BE07A, COL_SEL_D = 0x62BE52;
static const uint32_t COL_CHECK = 0xE8554E;
static const uint32_t COL_HINT_L = 0x8CCBF5, COL_HINT_D = 0x5AA4DC;
static const uint32_t COL_DANGER = 0xFF8A3D;

// ── Estado ────────────────────────────────────────────────────────────────
static GameHost *host;
static Snapshot snap, prev;
static bool have_snap;
static lv_obj_t *scr, *board, *frame;
static lv_obj_t *sq_obj[64], *dot_obj[64], *ring_obj[64];
static lv_obj_t *p_obj[64];               // imagen de la pieza mostrada en cada casilla
static int8_t p_type[64];                 // pieza mostrada (código del motor)
static lv_obj_t *file_lbl[8], *rank_lbl[8];
static bool flipped;
static int sel = -1;
static bool target[64];

static lv_obj_t *card, *status_lbl, *speech_lbl, *name_lbl, *spinner;
static Avatar avatar;
static int avatar_level = -1;
static lv_obj_t *tray_cont;
static lv_obj_t *btn_undo, *btn_hint, *btn_new, *btn_slots;
static lv_obj_t *dlg_new, *dlg_promo, *dlg_slots, *dlg_resume, *dlg_wait, *dlg_ask, *dlg_find, *dlg_addr, *dlg_call, *banner;
static lv_obj_t *res_av, *res_name, *res_detail;
static bool resume_offer;                   // hay una partida interrumpida que ofrecer (solo al arrancar)
static lv_obj_t *slot_name[SAVE_SLOTS], *slot_detail[SAVE_SLOTS], *slot_av[SAVE_SLOTS], *slot_btn[SAVE_SLOTS][3], *slot_toast;
enum { K_SAVE, K_LOAD, K_DEL };
static int armed_slot = -1, armed_kind = -1;
static lv_timer_t *armed_timer, *toast_timer;
static lv_obj_t *lvl_card[LEVEL_COUNT];
static lv_obj_t *col_btn[2], *coach_btn, *adapt_btn, *clock_btn, *face_btn, *face_hint;
static lv_obj_t *warn_card, *warn_title, *warn_sub, *lvl_dot[LEVEL_COUNT];
static bool dlg_coach = true, dlg_adapt = true;
static int dlg_level = 1;
static bool dlg_white = true;
static int promo_from = -1, promo_to = -1;
static bool banner_shown;
static bool hint_wait;                      // pista pedida y aún sin respuesta
static bool wait_new;                       // partida nueva pedida: se ignoran los snapshots de la anterior (wait_game)
static uint32_t wait_game;
static lv_obj_t *back_btn;                  // "Volver" del diálogo de nueva partida
static lv_obj_t *news_dot;                  // punto en el engranaje: hay una versión nueva
static bool cfg_open;                       // la configuración tapa el juego
static bool spin_on;                        // la CPU piensa o se busca una pista

// Modo dos jugadores
static bool s_two;                          // modo que muestra la pantalla ahora mismo
static bool s_rot;                          // dos jugadores cara a cara: lo del bando de arriba va girado 180°
static bool dlg_face = true, game_face = true;   // elegido en el diálogo / de la partida en curso (false = se pasan el aparato)
struct SidePanel { lv_obj_t *root, *dot, *name, *status, *tray, *resign, *note; };
static SidePanel side[2];                   // 0 = blancas (abajo), 1 = negras (arriba, girado 180°)
static lv_obj_t *mid_strip, *mid_undo, *mid_slots, *mid_new, *status_pill, *banner2;
static int resign_armed = -1;
static lv_timer_t *resign_timer;

// Partida en red: usa los mismos paneles, con el de quien juega aquí siempre abajo
static bool s_net;                          // la partida que se ve es en red
static NetView nv;                          // cómo está la conexión con el otro
static GuestView gv;                        // y, si se juega en otra pantalla, cómo va eso (gv.board)
static bool find_show;                      // enseñar la lista de partidas de otras pantallas
static bool wait_show;                      // enseñar la ventana con el QR
static int own() { return snap.humanWhite ? 0 : 1; }   // panel de quien juega aquí (en red)

// Diálogo de nueva partida: modo, nombres y editor de nombres con teclado
static bool dlg_two, dlg_net;              // ninguno de los dos: contra la máquina
static char dlg_n1[NAME_LEN], dlg_n2[NAME_LEN];
static lv_obj_t *grp_one, *grp_two, *grp_net, *mode_btn[3], *play_btn, *net_name_btn, *net_col_btn[2], *net_clock_btn, *net_cfg_btn, *net_find_btn, *net_hint, *name_btn_1p, *name_btn_2p[2];
static lv_obj_t *dlg_name, *name_ta, *name_title, *name_kb;
static int name_target;
static bool kb_upper = true;

static void paint_dialog();
static void refresh_dialog();
static void update_buttons();
static void drop_hint();
static void set_btn_text(lv_obj_t *b, const char *txt);
static void open_name_editor(int target);

// ── Utilidades ────────────────────────────────────────────────────────────
static inline int sq_col(int s) { return s & 7; }
static inline int sq_row(int s) { return s >> 3; }
static int disp_x(int s) { return (flipped ? 7 - sq_col(s) : sq_col(s)) * SQ; }
static int disp_y(int s) { return (flipped ? 7 - sq_row(s) : sq_row(s)) * SQ; }
static bool is_light(int s) { return ((sq_col(s) + sq_row(s)) & 1) == 0; }

static lv_obj_t *mk(lv_obj_t *parent, int x, int y, int w, int h, uint32_t col, int radius = 0, int opa = 255) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, C(col), 0);
    lv_obj_set_style_bg_opa(o, (lv_opa_t)opa, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, const char *txt, const lv_font_t *font, uint32_t col, int x, int y) {
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, C(col), 0);
    lv_obj_set_pos(l, x, y);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *txt, uint32_t col, int x, int y, int w, int h, lv_event_cb_t cb, void *ud = nullptr, const lv_font_t *font = nullptr) {
    lv_obj_t *b = mk(parent, x, y, w, h, col, 22);
    lv_obj_set_style_bg_grad_color(b, lv_color_darken(C(col), 35), 0);
    lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_shadow_width(b, 14, 0);
    lv_obj_set_style_shadow_opa(b, LV_OPA_40, 0);
    lv_obj_set_style_shadow_offset_y(b, 5, 0);
    lv_obj_set_style_shadow_color(b, C(0x000000), 0);
    lv_obj_set_style_translate_y(b, 4, LV_STATE_PRESSED);
    lv_obj_set_style_opa(b, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font ? font : &lv_font_montserrat_32, 0);
    lv_obj_set_style_text_color(l, C(0xFFFFFF), 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}

static void anim_x(void *o, int32_t v) { lv_obj_set_x((lv_obj_t *)o, v); }
static void anim_y(void *o, int32_t v) { lv_obj_set_y((lv_obj_t *)o, v); }
static void anim_opa(void *o, int32_t v) { lv_obj_set_style_opa((lv_obj_t *)o, (lv_opa_t)v, 0); }
static void anim_del_cb(lv_anim_t *a) { lv_obj_delete_async((lv_obj_t *)a->var); }

static void run_anim(lv_obj_t *o, lv_anim_exec_xcb_t cb, int from, int to, int ms, lv_anim_path_cb_t path, int delay = 0, bool del_end = false) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path);
    if (del_end) lv_anim_set_completed_cb(&a, anim_del_cb);
    lv_anim_start(&a);
}

// ── Piezas ────────────────────────────────────────────────────────────────
// En el modo cara a cara las negras se dibujan giradas 180° para que las vea derechas quien juega desde arriba.
static const lv_image_dsc_t *sprite(int8_t p) {
    int i = piece_index(p);
    return (s_rot && p < 0) ? piece_rot180(i) : &piece_sprites[i];
}

// Coloca una pieza cancelando el desplazamiento que tuviera a medias (si no, la animación la devolvería a su sitio)
static void place(lv_obj_t *o, int x, int y) {
    lv_anim_delete(o, anim_x);
    lv_anim_delete(o, anim_y);
    lv_obj_set_pos(o, x, y);
}

static lv_obj_t *new_piece(int s, int8_t p) {
    lv_obj_t *im = lv_image_create(board);
    lv_image_set_src(im, sprite(p));
    lv_obj_set_pos(im, disp_x(s) + PIECE_OFF, disp_y(s) + PIECE_OFF);
    lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE);
    return im;
}

static void drop_piece(int s, bool fade) {
    lv_obj_t *o = p_obj[s];
    p_obj[s] = nullptr;
    p_type[s] = 0;
    if (!o) return;
    if (fade) run_anim(o, anim_opa, 255, 0, 260, lv_anim_path_ease_out, 0, true);
    else lv_obj_delete(o);
}

static void unlift(int s) {
    if (s < 0 || !p_obj[s]) return;
    lv_image_set_src(p_obj[s], sprite(p_type[s]));
    lv_image_set_scale(p_obj[s], 256);
    place(p_obj[s], disp_x(s) + PIECE_OFF, disp_y(s) + PIECE_OFF);
}

static void lift(int s) {
    if (s < 0 || !p_obj[s]) return;
    const lv_image_dsc_t *big = (s_rot && p_type[s] < 0) ? nullptr : ppa_fx_lifted(piece_index(p_type[s]));  // el levantado del PPA no está girado
    if (big) {  // sprite escalado por el PPA al arrancar
        lv_image_set_src(p_obj[s], big);
        place(p_obj[s], disp_x(s) + (SQ - big->header.w) / 2, disp_y(s) + (SQ - big->header.h) / 2 - 4);
    } else {    // respaldo: escala por software
        lv_image_set_pivot(p_obj[s], PIECE_PX / 2, PIECE_PX / 2);
        lv_image_set_scale(p_obj[s], 320);
        place(p_obj[s], disp_x(s) + PIECE_OFF, disp_y(s) + PIECE_OFF - 4);
    }
    lv_obj_move_foreground(p_obj[s]);
}

static void move_piece(int from, int to, int8_t shown, bool animate) {
    lv_obj_t *o = p_obj[from];
    if (!o) return;
    if (p_obj[to]) drop_piece(to, true);
    p_obj[to] = o;
    p_type[to] = shown;
    p_obj[from] = nullptr;
    p_type[from] = 0;
    lv_image_set_src(o, sprite(shown));
    lv_image_set_scale(o, 256);
    lv_obj_move_foreground(o);
    int tx = disp_x(to) + PIECE_OFF, ty = disp_y(to) + PIECE_OFF;
    if (animate) {
        run_anim(o, anim_x, lv_obj_get_x(o), tx, 280, lv_anim_path_ease_out);
        run_anim(o, anim_y, lv_obj_get_y(o), ty, 280, lv_anim_path_ease_out);
    } else {
        place(o, tx, ty);
    }
}

static void sync_pieces(bool animate) {
    if (animate && snap.hasLast && p_obj[snap.last.from]) {
        int f = snap.last.from, t = snap.last.to;
        int8_t mover = p_type[f];
        move_piece(f, t, snap.board[t], true);
        if (abs(mover) == 6 && abs(sq_col(t) - sq_col(f)) == 2) {  // enroque: mueve también la torre
            int row = sq_row(t), rf = row * 8 + (t > f ? 7 : 0), rt = row * 8 + (t > f ? 5 : 3);
            move_piece(rf, rt, snap.board[rt], true);
        }
    }
    for (int s = 0; s < 64; s++) {
        if (p_type[s] == snap.board[s]) continue;
        if (p_obj[s]) drop_piece(s, false);
        if (snap.board[s]) {
            p_obj[s] = new_piece(s, snap.board[s]);
            p_type[s] = snap.board[s];
        }
    }
}

static void relayout() {
    for (int s = 0; s < 64; s++) {
        lv_obj_set_pos(sq_obj[s], disp_x(s), disp_y(s));
        if (p_obj[s]) place(p_obj[s], disp_x(s) + PIECE_OFF, disp_y(s) + PIECE_OFF);
    }
    for (int i = 0; i < 8; i++) {
        char t[2] = {(char)('a' + (flipped ? 7 - i : i)), 0};
        lv_label_set_text(file_lbl[i], t);
        char r[2] = {(char)('1' + (flipped ? i : 7 - i)), 0};
        lv_label_set_text(rank_lbl[i], r);
    }
}

// ── Casillas ──────────────────────────────────────────────────────────────
static int king_square(bool white) {
    for (int s = 0; s < 64; s++)
        if (snap.board[s] == (white ? 6 : -6)) return s;
    return -1;
}

static void paint_squares() {
    int checked = (snap.status == ce::ST_CHECK || snap.status == ce::ST_MATE) ? king_square(snap.whiteToMove) : -1;
    for (int s = 0; s < 64; s++) {
        bool l = is_light(s);
        uint32_t col = l ? COL_LIGHT : COL_DARK;
        if (snap.hasLast && (s == snap.last.from || s == snap.last.to)) col = l ? COL_LAST_L : COL_LAST_D;
        if (snap.hasHint && (s == snap.hint.from || s == snap.hint.to)) col = l ? COL_HINT_L : COL_HINT_D;
        if (s == sel) col = l ? COL_SEL_L : COL_SEL_D;
        if (s == checked) col = COL_CHECK;
        bool danger = snap.awaiting && s == snap.dangerSq;
        if (danger) col = COL_DANGER;
        lv_obj_set_style_bg_color(sq_obj[s], C(col), 0);
        lv_obj_set_style_border_color(ring_obj[s], C(danger ? 0xD32F2F : 0x2E7D32), 0);
        bool cap = (target[s] && snap.board[s] != 0) || danger;
        if (target[s] && !cap) lv_obj_remove_flag(dot_obj[s], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(dot_obj[s], LV_OBJ_FLAG_HIDDEN);
        if (cap) lv_obj_remove_flag(ring_obj[s], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(ring_obj[s], LV_OBJ_FLAG_HIDDEN);
    }
}

static void select_square(int s) {
    unlift(sel);
    sel = s;
    memset(target, 0, sizeof target);
    if (s >= 0) {
        for (int i = 0; i < snap.nLegal; i++)
            if (snap.legal[i].from == s) target[snap.legal[i].to] = true;
        lift(s);
    }
    paint_squares();
}

// ── Mascota, estado y bandeja ─────────────────────────────────────────────
static const char *pick(const char *const *v, int n) { return v[lv_rand(0, n - 1)]; }

static void set_speech(const char *t, Mood m) {
    lv_label_set_text(speech_lbl, t);
    avatar_set_mood(avatar, m);
}

static void build_avatar(int level) {
    if (avatar_level == level) return;
    avatar_level = level;
    if (avatar.root) lv_obj_delete(avatar.root);
    avatar = avatar_create(card, level, 124);
    lv_obj_set_pos(avatar.root, 14, 26);
    const Level &lv = level_info(level);
    lv_label_set_text(name_lbl, lv.name);
}

static bool human_turn() { return have_snap && !snap.over && !snap.awaiting && ((snap.twoPlayer && !snap.net) || snap.whiteToMove == snap.humanWhite) && (!snap.net || (nv.phase == NetPhase::PLAYING && !nv.watching && (!gv.board || nv.linked))); }
static bool game_over() { return have_snap && snap.over; }
// Nombre mostrado de cada bando en dos jugadores
static const char *pname(int i) {
    const char *n = i == 0 ? snap.name1 : snap.name2;
    return n[0] ? n : (i == 0 ? "Blancas" : "Negras");
}
static bool dialogs_closed() {
    return !cfg_open && !ui_online_visible() && lv_obj_has_flag(dlg_new, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(dlg_promo, LV_OBJ_FLAG_HIDDEN) &&
           lv_obj_has_flag(dlg_slots, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(dlg_resume, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(dlg_name, LV_OBJ_FLAG_HIDDEN) &&
           lv_obj_has_flag(dlg_wait, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(dlg_ask, LV_OBJ_FLAG_HIDDEN) &&
           lv_obj_has_flag(dlg_find, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(dlg_call, LV_OBJ_FLAG_HIDDEN);
}
// Girando detrás de un diálogo obligaría a repintar la pantalla entera (unos 130 ms en la placa) sin parar
static void show_spinner() {
    if (spin_on && dialogs_closed()) lv_obj_remove_flag(spinner, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
}
static void set_spinner(bool on) { spin_on = on; show_spinner(); }
static bool interactive() { return human_turn() && dialogs_closed(); }

// ── Reloj de ajedrez (opcional) ───────────────────────────────────────────
// Lo lleva GameCore; aquí se enseña y se pide la pausa mientras hay un diálogo abierto.
static int dlg_clock;                                    // elegido en el diálogo
static ClockState clk;                                   // el de la partida en curso, según la última consulta
static lv_obj_t *chip_root[2], *chip_lbl[2];             // marcador de cada bando, en su panel

static lv_obj_t *make_chip(lv_obj_t *parent, int x, int y, int w, int h, lv_obj_t **lbl) {
    lv_obj_t *r = mk(parent, x, y, w, h, 0x1B1940, h / 2);
    lv_obj_set_style_border_width(r, 2, 0);
    lv_obj_set_style_border_color(r, C(0x4A4780), 0);
    *lbl = label(r, "0:00", &lv_font_montserrat_32, 0xFFFFFF, 0, 0);
    lv_obj_set_width(*lbl, w - 8);
    lv_obj_set_style_text_align(*lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(*lbl, LV_ALIGN_CENTER, 0, -2);
    return r;
}

// Cada cambio de estilo o texto repinta la pantalla entera (modo FULL), así que solo se toca lo que se ve distinto.
static void update_clock_ui() {
    static int shown[2] = {-1, -1};
    bool run;
    host->clock(clk, run);
    bool on = clk.minutes > 0 && s_two;
    bool running = have_snap && !snap.over && snap.plies > 0;
    for (int c = 0; c < 2; c++) {
        int key = on ? ((clk.left[c] + 999) / 1000) * 4 + 2 + (running && (c == 0) == snap.whiteToMove) : 0;
        if (key == shown[c]) continue;
        shown[c] = key;
        if (on) lv_obj_remove_flag(chip_root[c], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(chip_root[c], LV_OBJ_FLAG_HIDDEN);
        int sec = (clk.left[c] + 999) / 1000;
        char buf[16];
        snprintf(buf, sizeof buf, "%d:%02d", sec / 60, sec % 60);
        lv_label_set_text(chip_lbl[c], buf);
        bool active = running && (c == 0) == snap.whiteToMove;
        lv_obj_set_style_text_color(chip_lbl[c], C(sec <= 20 ? 0xFF8F8F : 0xFFFFFF), 0);
        lv_obj_set_style_border_color(chip_root[c], C(active ? 0xFFB300 : 0x4A4780), 0);
        lv_obj_set_style_border_width(chip_root[c], active ? 5 : 2, 0);
    }
}

static void net_paint();
static void paint_find();
static void clock_tick(lv_timer_t *) {
    host->pause_clock(!dialogs_closed());
    if (!lv_obj_has_flag(dlg_wait, LV_OBJ_FLAG_HIDDEN) || (cfg_open ? false : nv.asking && lv_obj_has_flag(dlg_ask, LV_OBJ_FLAG_HIDDEN))) net_paint();
    if (have_snap && !wait_new) update_clock_ui();
    if (find_show) paint_find();
}


// Fila de piezas capturadas (dama ... peón) con su contador; devuelve la x final.
static int tray_row(lv_obj_t *parent, int x, int y, const uint8_t *miss, bool white_pieces) {
    for (int t = 4; t >= 0; t--) {
        if (!miss[t]) continue;
        int idx = (white_pieces ? 0 : 6) + t;
        lv_obj_t *im = lv_image_create(parent);
        const lv_image_dsc_t *mini = ppa_fx_mini(idx);
        if (mini) {
            lv_image_set_src(im, mini);
        } else {
            lv_image_set_src(im, &piece_sprites[idx]);
            lv_image_set_pivot(im, 0, 0);
            lv_image_set_scale(im, 128);
        }
        lv_obj_set_pos(im, x, y);
        x += 32;
        if (miss[t] > 1) {
            char b[8];
            snprintf(b, sizeof b, "x%d", miss[t]);
            label(parent, b, &lv_font_montserrat_14, 0xFFFFFF, x, y + 22);
            x += 24;
        }
        x += 6;
    }
    return x;
}

static void rebuild_tray() {
    lv_obj_clean(tray_cont);
    // Insignia del jugador: su inicial si puso nombre, "Tú" si no
    char ini[8] = "Tú";
    if (snap.name1[0]) {
        size_t n = 1;
        while ((snap.name1[n] & 0xC0) == 0x80) n++;   // primer carácter UTF-8
        memcpy(ini, snap.name1, n);
        ini[n] = 0;
    }
    lv_obj_t *me = mk(tray_cont, 4, 8, 50, 50, 0x3F8CE6, LV_RADIUS_CIRCLE);
    lv_obj_t *me_l = label(me, ini, &lv_font_montserrat_28, 0xFFFFFF, 0, 0);
    lv_obj_center(me_l);
    Avatar cpu = avatar_create(tray_cont, snap.level, 50);                    // y la mascota del rival
    lv_obj_set_pos(cpu.root, 4, 68);
    for (int row = 0; row < 2; row++) {
        const uint8_t *miss = (row == 0) == snap.humanWhite ? snap.missingBlack : snap.missingWhite;  // lo que falta al otro bando
        tray_row(tray_cont, 66, 14 + row * 60, miss, !((row == 0) == snap.humanWhite));
    }
}

static const char *const S_THINK[] = {"Hmm... déjame pensar", "Veamos qué hago...", "Estoy pensando..."};
static const char *const S_HINT[] = {"¡Mira lo azul!", "¿Y esta jugada?", "Yo haría esto"};
static const char *const S_TURN[] = {"¡Te toca!", "¡Tu turno!", "¿Qué jugarás?"};
static const char *const S_CAPTURE_ME[] = {"¡Ñam! Me la comí", "¡Gracias por la pieza!"};
static const char *const S_CAPTURE_YOU[] = {"¡Ay, mi pieza!", "¡Buena captura!"};
static const char *const S_CHECK_HUMAN[] = {"¡Jaque! Cuida tu rey", "¡Cuidado con tu rey!"};
static const char *const S_CHECK_CPU[] = {"¡Uy, mi rey está en peligro!", "¡Me has dado jaque!"};

static void update_status(bool cap_by_cpu, bool cap_by_human) {
    const Level &lv = level_info(snap.level);
    char buf[64];
    bool human_on_move = snap.whiteToMove == snap.humanWhite;
    if (game_over()) {
        set_spinner(false);
        lv_obj_set_x(status_lbl, 24);
        switch (snap.status) {
            case ce::ST_MATE:
                if (human_on_move) { snprintf(buf, sizeof buf, "¡Jaque mate! Perdiste"); set_speech("¡Gané! ¿Revancha?", Mood::Happy); }
                else { snprintf(buf, sizeof buf, "¡Jaque mate! ¡Ganaste!"); set_speech("¡Qué bien jugaste!", Mood::Sad); }
                break;
            case ce::ST_STALEMATE: snprintf(buf, sizeof buf, "Tablas: rey ahogado"); set_speech("¡Quedamos empate!", Mood::Surprised); break;
            case ce::ST_DRAW_REPETITION: snprintf(buf, sizeof buf, "Tablas: repetición"); set_speech("¡Quedamos empate!", Mood::Surprised); break;
            case ce::ST_DRAW_50: snprintf(buf, sizeof buf, "Tablas: 50 jugadas"); set_speech("¡Quedamos empate!", Mood::Surprised); break;
            default: snprintf(buf, sizeof buf, "Tablas: sin material"); set_speech("¡Quedamos empate!", Mood::Surprised); break;
        }
        lv_label_set_text(status_lbl, buf);
        return;
    }
    if (snap.awaiting) {  // aviso de pieza en peligro: la CPU espera la decisión
        static const char *const NAME[] = {"", "el peón", "el caballo", "el alfil", "la torre", "la dama", "el rey"};
        int pc = snap.board[snap.dangerSq];
        pc = pc < 0 ? -pc : pc;
        set_spinner(false);
        lv_obj_set_x(status_lbl, 24);
        lv_label_set_text(status_lbl, "¡Pieza en peligro!");
        snprintf(buf, sizeof buf, "¡Ojo! Pueden comerte %s", NAME[pc > 6 ? 0 : pc]);
        set_speech(buf, Mood::Surprised);
        return;
    }
    if (!human_on_move) {  // piensa la CPU
        set_spinner(true);
        lv_obj_set_x(status_lbl, 64);
        snprintf(buf, sizeof buf, "Piensa el %s...", lv.name);
        lv_label_set_text(status_lbl, buf);
        if (snap.status == ce::ST_CHECK) set_speech(pick(S_CHECK_CPU, 2), Mood::Surprised);
        else if (cap_by_human) set_speech(pick(S_CAPTURE_YOU, 2), Mood::Surprised);
        else set_speech(pick(S_THINK, 3), Mood::Thinking);
    } else {
        set_spinner(false);
        lv_obj_set_x(status_lbl, 24);
        if (snap.adaptEvent < 0) { lv_label_set_text(status_lbl, "Tu turno"); set_speech("¡Voy más despacio!", Mood::Happy); }
        else if (snap.adaptEvent > 0) { lv_label_set_text(status_lbl, "Tu turno"); set_speech("¡Ahora me esfuerzo más!", Mood::Normal); }
        else if (snap.status == ce::ST_CHECK) { lv_label_set_text(status_lbl, "¡Estás en jaque!"); set_speech(pick(S_CHECK_HUMAN, 2), Mood::Happy); }
        else {
            lv_label_set_text(status_lbl, "Tu turno");
            set_speech(cap_by_cpu ? pick(S_CAPTURE_ME, 2) : pick(S_TURN, 3), cap_by_cpu ? Mood::Happy : Mood::Normal);
        }
    }
}

// Pista: aviso mientras se calcula (hasta 1,5 s) y al llegar
static void show_hint_status() {
    if (hint_wait) {
        set_spinner(true);
        lv_obj_set_x(status_lbl, 64);
        lv_label_set_text(status_lbl, "Busco una pista...");
        set_speech("A ver, a ver...", Mood::Thinking);
        return;
    }
    update_status(false, false);
    if (snap.hasHint) set_speech(pick(S_HINT, 3), Mood::Happy);
}

static void set_btn_text(lv_obj_t *b, const char *txt) { lv_label_set_text(lv_obj_get_child(b, 0), txt); }

static void update_dots() {
    for (int i = 0; i < LEVEL_COUNT; i++)
        lv_obj_set_style_bg_color(lvl_dot[i], C(i <= snap.effLevel ? (snap.adaptive && snap.effLevel != snap.level ? 0x4DD0E1 : 0xFFB300) : 0x4A4780), 0);
}

static void set_enabled(lv_obj_t *b, bool on) { if (on) lv_obj_remove_state(b, LV_STATE_DISABLED); else lv_obj_add_state(b, LV_STATE_DISABLED); }

static void update_buttons() {
    bool dlg_closed = dialogs_closed();
    show_spinner();
    if (s_two) {  // dos jugadores: deshacer (cualquiera) y rendirse (cada uno)
        if (s_net) {
            const int me = own();
            bool on = nv.phase == NetPhase::PLAYING && (!gv.board || nv.linked), mine = snap.whiteToMove == snap.humanWhite;
            if (nv.online) {   // qué se puede lo dice el servidor
                set_enabled(mid_undo, dlg_closed && on && snap.canUndo && nv.undoAsker == NetSide::NONE && nv.undoRefused != NetSide::HOST);
                set_enabled(mid_slots, dlg_closed && on && nv.canDraw);
                set_enabled(side[me].resign, dlg_closed && on && !(snap.over && nv.rematch[0]));
                set_enabled(side[1 - me].resign, dlg_closed && on && nv.canClaim);
                return;
            }
            set_enabled(mid_undo, dlg_closed && on && snap.plies >= (mine ? 2 : 1) && nv.undoAsker == NetSide::NONE && nv.undoRefused != NetSide::HOST);
            set_enabled(side[me].resign, dlg_closed && on && (snap.over ? !nv.rematch[0] : snap.plies > 0));
            set_enabled(side[1 - me].resign, dlg_closed);
            set_enabled(mid_slots, !gv.board);   // la guarda quien la ofreció
            return;
        }
        set_enabled(mid_slots, true);
        set_enabled(mid_undo, dlg_closed && snap.canUndo);
        for (int i = 0; i < 2; i++) set_enabled(side[i].resign, dlg_closed && !snap.over && snap.plies > 0);
        return;
    }
    if (snap.awaiting) {  // aviso: "Deshacer" retira la jugada, "Seguir" deja que la CPU responda
        set_btn_text(btn_undo, "Deshacer");
        set_btn_text(btn_hint, "Seguir");
        lv_obj_remove_flag(warn_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_state(btn_undo, LV_STATE_DISABLED);
        if (dlg_closed) lv_obj_remove_state(btn_hint, LV_STATE_DISABLED);
        return;
    }
    set_btn_text(btn_hint, "Pista");
    lv_obj_add_flag(warn_card, LV_OBJ_FLAG_HIDDEN);
    bool can = human_turn() && dlg_closed;
    set_enabled(btn_undo, dlg_closed && (can || game_over()) && snap.canUndo);   // también tras el mate: se aprende probando otra
    set_enabled(btn_hint, can && !hint_wait);
}

// ── Confeti y banner de fin ───────────────────────────────────────────────
static void confetti() {
    static const uint32_t cols[] = {0xFF5C5C, 0xFFD23F, 0x4CD964, 0x4DB5FF, 0xC07CFF, 0xFF8FD0};
    for (int i = 0; i < 44; i++) {
        lv_obj_t *c = mk(lv_layer_top(), lv_rand(0, 1000), -30, lv_rand(8, 16), lv_rand(12, 22), cols[lv_rand(0, 5)], 3);
        lv_obj_set_style_transform_rotation(c, lv_rand(0, 3500), 0);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
        run_anim(c, anim_y, -30, 620, lv_rand(1800, 3200), lv_anim_path_ease_in, lv_rand(0, 900), true);
    }
}

static void banner_cb(lv_event_t *) {
    lv_obj_add_flag(banner, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(banner2, LV_OBJ_FLAG_HIDDEN);
}

static void show_banner(const char *title, const char *sub, uint32_t col) {
    for (lv_obj_t *b : {banner, banner2}) {
        lv_obj_t *t = lv_obj_get_child(b, 0), *s = lv_obj_get_child(b, 1);
        lv_label_set_text(t, title);
        lv_label_set_text(s, sub);
        lv_obj_set_style_text_font(t, strlen(title) > 14 ? &lv_font_montserrat_42 : &lv_font_montserrat_48, 0);
        lv_obj_set_style_text_color(t, C(col), 0);
        if (b == banner || s_rot) { lv_obj_remove_flag(b, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(b); }
    }
}

static void end_effects() {
    if (banner_shown) return;
    banner_shown = true;
    char title[64], sub[64];
    if (s_two) {  // gana un nombre, no "tú"
        int win = -1;                                  // 0 blancas, 1 negras, -1 tablas
        if (snap.resigned) win = snap.resigned == 1 ? 1 : 0;
        else if (snap.status == ce::ST_MATE) win = snap.whiteToMove ? 1 : 0;
        if (s_net && nv.ending == NetEnding::VOID_) show_banner("Partida anulada", "No cuenta para nadie", 0x9BD3FF);
        else if (s_net && nv.ending == NetEnding::AGREED) show_banner("¡Tablas!", "De común acuerdo", 0x9BD3FF);
        else if (win >= 0 && s_net && nv.ending == NetEnding::ABSENCE && !nv.watching) {
            if (win == own()) { snprintf(sub, sizeof sub, "%s no ha vuelto", pname(1 - win)); show_banner("¡Ganaste!", sub, 0xFFD23F); confetti(); }
            else show_banner("Casi...", "Has tardado demasiado en volver", 0xFF8F8F);
        } else if (win >= 0 && s_net && !nv.watching) {
            const char *how = snap.flagFell ? "Se acabó el tiempo" : snap.resigned ? "Por rendición" : "¡Jaque mate!";
            if (win == own()) { show_banner("¡Ganaste!", how, 0xFFD23F); confetti(); }
            else { snprintf(sub, sizeof sub, "%s Esta vez ganó %s.", snap.resigned ? "" : how, pname(win)); show_banner("Casi...", sub + (snap.resigned ? 1 : 0), 0xFF8F8F); }
        } else if (win >= 0) {
            snprintf(title, sizeof title, "¡Ganó %s!", pname(win));
            snprintf(sub, sizeof sub, snap.flagFell ? "Se acabó el tiempo de %s" : s_net && nv.ending == NetEnding::ABSENCE ? "%s no ha vuelto" : snap.resigned ? "%s se ha rendido" : "¡Jaque mate!", pname(1 - win));
            show_banner(title, sub, 0xFFD23F);
            confetti();
        } else {
            show_banner("¡Tablas!", "Nadie ha ganado", 0x9BD3FF);
        }
        return;
    }
    bool human_on_move = snap.whiteToMove == snap.humanWhite;
    if (snap.status == ce::ST_MATE && !human_on_move) { show_banner("¡Ganaste!", "¡Jaque mate! Toca para cerrar", 0xFFD23F); confetti(); }
    else if (snap.status == ce::ST_MATE) show_banner("Casi...", "Esta vez ganó el rival. ¡Otra!", 0xFF8F8F);
    else show_banner("¡Tablas!", "Nadie ha ganado. Toca para cerrar", 0x9BD3FF);
}

// ── Acciones ──────────────────────────────────────────────────────────────
static void send_move(int from, int to, char promo) {
    ce::Move m{(int8_t)from, (int8_t)to, promo};
    select_square(-1);
    host->post_human_move(m);
    drop_hint();
}

// Al jugar o deshacer sin esperar a la pista, se corta su búsqueda para que no retrase la jugada
static void drop_hint() {
    if (!hint_wait) return;
    hint_wait = false;
    host->stop_search();
}

static void on_square(lv_event_t *e) {
    int s = (int)(intptr_t)lv_event_get_user_data(e);
    ui_game_debug_tap_square(s);
}

static void promo_choose(char p) {
    lv_obj_add_flag(dlg_promo, LV_OBJ_FLAG_HIDDEN);
    send_move(promo_from, promo_to, p);
}

static void open_promo(int from, int to) {
    promo_from = from;
    promo_to = to;
    bool w = s_two && !s_net ? snap.whiteToMove : snap.humanWhite;   // en dos jugadores promociona quien tiene el turno
    lv_obj_set_style_transform_pivot_x(dlg_promo, 512, 0);
    lv_obj_set_style_transform_pivot_y(dlg_promo, 300, 0);
    lv_obj_set_style_transform_rotation(dlg_promo, (s_rot && !w) ? 1800 : 0, 0);   // las negras lo ven derecho desde arriba
    lv_obj_t *row = lv_obj_get_child(dlg_promo, 1);
    static const char ps[4] = {'q', 'r', 'b', 'n'};
    static const int type[4] = {5, 4, 3, 2};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *c = lv_obj_get_child(row, i);
        lv_obj_t *im = lv_obj_get_child(c, 0);
        lv_image_set_src(im, &piece_sprites[(w ? 0 : 6) + type[i] - 1]);
        (void)ps;
    }
    lv_obj_remove_flag(dlg_promo, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(dlg_promo);
}

static void toggle_style(lv_obj_t *b, bool on);
static void paint_net_group();

static void paint_dialog() {
    const int mode = dlg_net ? 2 : dlg_two ? 1 : 0;
    lv_obj_t *const GRP[3] = {grp_one, grp_two, grp_net};
    for (int i = 0; i < 3; i++) {
        toggle_style(mode_btn[i], i == mode);
        if (i == mode) lv_obj_remove_flag(GRP[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(GRP[i], LV_OBJ_FLAG_HIDDEN);
    }
    paint_net_group();
    for (int i = 0; i < LEVEL_COUNT; i++) {
        lv_obj_set_style_border_color(lvl_card[i], C(i == dlg_level ? 0xFFB300 : 0x4A4780), 0);
        lv_obj_set_style_border_width(lvl_card[i], i == dlg_level ? 6 : 2, 0);
    }
    for (int i = 0; i < 2; i++) toggle_style(col_btn[i], (i == 0) == dlg_white);
    toggle_style(coach_btn, dlg_coach);
    toggle_style(adapt_btn, dlg_adapt);
    {
        char t[24];
        if (dlg_clock) snprintf(t, sizeof t, "Reloj: %d min", dlg_clock); else snprintf(t, sizeof t, "Reloj: No");
        toggle_style(clock_btn, dlg_clock > 0);
        set_btn_text(clock_btn, t);
    }
    toggle_style(face_btn, dlg_face);
    set_btn_text(face_btn, dlg_face ? "Cara a cara" : "Pasar el aparato");
    lv_label_set_text(face_hint, dlg_face ? "El aparato en la mesa, cada uno a un lado." : "Os pasáis el aparato; no se gira nada.");
    set_btn_text(coach_btn, dlg_coach ? "Avisos: Sí" : "Avisos: No");
    set_btn_text(adapt_btn, dlg_adapt ? "Adaptable: Sí" : "Adaptable: No");
    set_btn_text(name_btn_1p, dlg_n1[0] ? dlg_n1 : "Mi nombre");
    for (int i = 0; i < 2; i++) {
        const char *n = i == 0 ? dlg_n1 : dlg_n2;
        lv_obj_t *l = lv_obj_get_child(name_btn_2p[i], 0);
        lv_label_set_text(l, n[0] ? n : "Toca para escribir el nombre");
        lv_obj_set_style_text_font(l, n[0] ? &lv_font_montserrat_42 : &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(l, C(n[0] ? 0xFFFFFF : 0xB8B4DD), 0);
        lv_obj_center(l);
    }
}

// "Volver" solo aparece si hay una partida que recuperar (la persona ya ha jugado algo, o se ofreció seguir la interrumpida)
static void layout_back_button() {
    bool on = have_snap && (snap.canUndo || resume_offer);
    if (on) lv_obj_remove_flag(back_btn, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(back_btn, LV_OBJ_FLAG_HIDDEN);
    static const int W[2][3] = {{306, 276, 224}, {284, 222, 130}};   // caben también Volver y el botón de configuración
    for (int i = 0, x = 38; i < 3; i++) {
        lv_obj_set_width(mode_btn[i], W[on][i]);
        lv_obj_set_x(mode_btn[i], x);
        x += W[on][i] + 10;
    }
}
static void on_back(lv_event_t *) {
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    if (resume_offer) lv_obj_remove_flag(dlg_resume, LV_OBJ_FLAG_HIDDEN);
    update_buttons();
}

static void config_closed() {
    cfg_open = false;
    net_paint();
    refresh_dialog();
}
static void on_config(lv_event_t *) {
    cfg_open = true;
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    update_buttons();
    ui_config_open(config_closed);
}

static void refresh_dialog() {
    paint_dialog();
    layout_back_button();
    if (ui_config_has_news()) lv_obj_remove_flag(news_dot, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(news_dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(dlg_new);
    update_buttons();
}

static void open_new_dialog() { refresh_dialog(); }
static void start_net();

static void start_game() {
    if (dlg_net) { start_net(); return; }
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    banner_cb(nullptr);
    banner_shown = false;
    select_square(-1);
    have_snap = false;
    hint_wait = false;
    resume_offer = false;
    wait_new = true;
    wait_game = snap.game;
    game_face = dlg_face;
    NewGameOpts o;
    o.humanWhite = dlg_white;
    o.level = dlg_level;
    o.coach = dlg_coach;
    o.adaptive = dlg_adapt;
    o.twoPlayer = dlg_two;
    o.faceToFace = dlg_face;
    o.clockMin = (uint8_t)dlg_clock;
    name_sanitize(o.name1, dlg_n1);
    name_sanitize(o.name2, dlg_n2);
    host->post_new(o);
    host->stop_search();
}

static bool leave_action();
static void on_new(lv_event_t *) { if (!leave_action()) open_new_dialog(); }   // sin cortar a la CPU: se puede volver a la partida
static void on_undo(lv_event_t *) {
    if (s_net) { host->post_undo(); return; }   // solo pide permiso
    if (!snap.canUndo || !(human_turn() || snap.awaiting || game_over())) return;
    select_square(-1);
    host->post_undo();
    drop_hint();
}
static void on_hint(lv_event_t *) {
    if (snap.awaiting) host->post_confirm();
    else if (human_turn() && !hint_wait) {   // una sola petición a la vez: cada una cuesta hasta 1,5 s
        hint_wait = true;
        host->post_hint();
        show_hint_status();
        update_buttons();
    }
}
static void on_play(lv_event_t *) { start_game(); }
static void on_clock(lv_event_t *) {  // rota: sin reloj → 3 → 5 → 10 → 15 minutos
    int i = 0;
    while (i < CLOCK_CHOICES_N && CLOCK_MINUTES[i] != dlg_clock) i++;
    dlg_clock = CLOCK_MINUTES[(i + 1) % CLOCK_CHOICES_N];
    paint_dialog();
}
static void on_level(lv_event_t *e) { dlg_level = (int)(intptr_t)lv_event_get_user_data(e); paint_dialog(); }
static void set_mode(int m) { dlg_two = m == 1; dlg_net = m == 2; paint_dialog(); }
static void on_mode(lv_event_t *e) { set_mode((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_name_btn(lv_event_t *e) { open_name_editor((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_color(lv_event_t *e) { dlg_white = (intptr_t)lv_event_get_user_data(e) == 0; paint_dialog(); }
static void on_promo(lv_event_t *e) { promo_choose("qrbn"[(intptr_t)lv_event_get_user_data(e)]); }

static void on_slots_open(lv_event_t *);

// ── Construcción ──────────────────────────────────────────────────────────
static void build_board() {
    frame = mk(scr, 4, 4, 592, 592, 0x5A3A22, 22);
    lv_obj_set_style_bg_grad_color(frame, C(0x3E2614), 0);
    lv_obj_set_style_bg_grad_dir(frame, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_shadow_width(frame, 30, 0);
    lv_obj_set_style_shadow_opa(frame, LV_OPA_50, 0);
    lv_obj_set_style_shadow_offset_y(frame, 8, 0);
    lv_obj_set_style_shadow_color(frame, C(0x000000), 0);
    lv_obj_set_style_border_width(frame, 2, 0);
    lv_obj_set_style_border_color(frame, C(0x7A5233), 0);

    board = mk(scr, BX, BY, 8 * SQ, 8 * SQ, 0x000000, 4, 0);
    for (int s = 0; s < 64; s++) {
        sq_obj[s] = mk(board, disp_x(s), disp_y(s), SQ, SQ, is_light(s) ? COL_LIGHT : COL_DARK);
        lv_obj_add_flag(sq_obj[s], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(sq_obj[s], on_square, LV_EVENT_CLICKED, (void *)(intptr_t)s);
    }
    for (int s = 0; s < 64; s++) {  // marcas de jugadas legales (hijas de la casilla)
        dot_obj[s] = mk(sq_obj[s], 24, 24, 22, 22, 0x2E7D32, LV_RADIUS_CIRCLE, 150);
        lv_obj_remove_flag(dot_obj[s], LV_OBJ_FLAG_CLICKABLE);   // si no, se llevan el toque y la casilla no se entera
        lv_obj_add_flag(dot_obj[s], LV_OBJ_FLAG_HIDDEN);
        ring_obj[s] = mk(sq_obj[s], 3, 3, 64, 64, 0x000000, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ring_obj[s], 7, 0);
        lv_obj_set_style_border_color(ring_obj[s], C(0x2E7D32), 0);
        lv_obj_set_style_border_opa(ring_obj[s], LV_OPA_60, 0);
        lv_obj_remove_flag(ring_obj[s], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(ring_obj[s], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 8; i++) {  // coordenadas sobre el marco
        file_lbl[i] = label(scr, "a", &lv_font_montserrat_14, 0xE6D3B3, BX + i * SQ + SQ / 2 - 4, BY + 8 * SQ + 1);
        rank_lbl[i] = label(scr, "1", &lv_font_montserrat_14, 0xE6D3B3, 7, BY + i * SQ + SQ / 2 - 8);
    }
    relayout();
}

static void build_panel() {
    card = mk(scr, PX, 8, PW, 188, 0x2D2A5A, 28);
    lv_obj_set_style_bg_grad_color(card, C(0x221F47), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_border_color(card, C(0x4A4780), 0);
    name_lbl = label(card, "", &lv_font_montserrat_42, 0xFFFFFF, 160, 14);
    for (int i = 0; i < LEVEL_COUNT; i++)  // nivel efectivo de la CPU (cambia en el modo adaptable)
        lvl_dot[i] = mk(card, 18 + i * 21, 164, 14, 14, 0x4A4780, LV_RADIUS_CIRCLE);
    // Bocadillo
    lv_obj_t *bub = mk(card, 152, 70, 226, 104, 0xFFFFFF, 20);
    speech_lbl = label(bub, "", &lv_font_montserrat_28, 0x2D2A5A, 12, 10);
    lv_obj_set_width(speech_lbl, 202);
    lv_label_set_long_mode(speech_lbl, LV_LABEL_LONG_WRAP);

    lv_obj_t *pill = status_pill = mk(scr, PX, 206, PW, 62, 0x1B1940, 31);
    spinner = lv_spinner_create(pill);
    lv_spinner_set_anim_params(spinner, 1000, 200);
    lv_obj_set_size(spinner, 40, 40);
    lv_obj_set_pos(spinner, 12, 11);
    lv_obj_set_style_arc_width(spinner, 6, LV_PART_MAIN);
    lv_obj_set_style_arc_width(spinner, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(spinner, C(0x35336B), LV_PART_MAIN);
    lv_obj_set_style_arc_color(spinner, C(0xFFB300), LV_PART_INDICATOR);
    lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
    status_lbl = label(pill, "", &lv_font_montserrat_28, 0xFFFFFF, 64, 14);
    lv_obj_set_width(status_lbl, PW - 40);
    lv_label_set_long_mode(status_lbl, LV_LABEL_LONG_CLIP);

    tray_cont = mk(scr, PX, 278, PW, 124, 0x000000, 0, 0);

    warn_card = mk(scr, PX, 278, PW, 124, 0xE8641B, 26);
    lv_obj_set_style_bg_grad_color(warn_card, C(0xC0392B), 0);
    lv_obj_set_style_bg_grad_dir(warn_card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(warn_card, 3, 0);
    lv_obj_set_style_border_color(warn_card, C(0xFFD23F), 0);
    warn_title = label(warn_card, "¡Cuidado!", &lv_font_montserrat_42, 0xFFFFFF, 18, 8);
    warn_sub = label(warn_card, "¿Deshacer o seguir?", &lv_font_montserrat_28, 0xFFF1C1, 18, 70);
    lv_obj_add_flag(warn_card, LV_OBJ_FLAG_HIDDEN);

    int bw = (PW - 16) / 2;
    btn_undo = button(scr, "Deshacer", 0x3F8CE6, PX, 410, bw, 82, [](lv_event_t *e) { on_undo(e); });
    btn_hint = button(scr, "Pista", 0x2FB67C, PX + bw + 16, 410, bw, 82, [](lv_event_t *e) { on_hint(e); });
    btn_new = button(scr, "Nueva", 0xF08A24, PX, 508, bw, 82, [](lv_event_t *e) { on_new(e); });
    btn_slots = button(scr, "Partidas", 0x8E6CD8, PX + bw + 16, 508, bw, 82, [](lv_event_t *e) { on_slots_open(e); });
}

static void toggle_style(lv_obj_t *b, bool on) {
    lv_obj_set_style_bg_color(b, C(on ? 0xFFB300 : 0x4A4780), 0);
    lv_obj_set_style_bg_grad_color(b, C(on ? 0xE08F00 : 0x35336B), 0);
}

static void group_box(lv_obj_t **out, lv_obj_t *parent) {
    *out = mk(parent, 0, 0, 976, 584, 0x000000, 0, 0);
    lv_obj_remove_flag(*out, LV_OBJ_FLAG_CLICKABLE);
}

static void build_net_group(lv_obj_t *p);
static void build_new_dialog() {
    dlg_new = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p = mk(dlg_new, 24, 8, 976, 584, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(0x4A4780), 0);
    static const char *const MODE[3] = {"Contra la máquina", "Dos jugadores", "En red"};
    for (int i = 0; i < 3; i++) mode_btn[i] = button(p, MODE[i], 0x4A4780, 38, 12, 200, 60, on_mode, (void *)(intptr_t)i, &lv_font_montserrat_28);
    back_btn = button(p, "Volver", 0x3F8CE6, 708, 12, 156, 60, on_back);
    button(p, LV_SYMBOL_SETTINGS, 0x4A4780, 878, 12, 60, 60, on_config);
    news_dot = mk(p, 922, 6, 22, 22, 0xFFB300, 11);   // hay una versión nueva
    lv_obj_remove_flag(news_dot, LV_OBJ_FLAG_CLICKABLE);

    // — Un jugador: mascota, color, nombre y ayudas —
    group_box(&grp_one, p);
    for (int i = 0; i < LEVEL_COUNT; i++) {
        int cx = 38 + (i % 3) * 308, cy = 84 + (i / 3) * 158;
        lv_obj_t *c = mk(grp_one, cx, cy, 292, 146, 0x221F47, 26);
        lv_obj_set_style_border_width(c, 2, 0);
        lv_obj_set_style_border_color(c, C(0x4A4780), 0);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(c, on_level, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        Avatar a = avatar_create(c, i, 92);
        lv_obj_set_pos(a.root, 14, 26);
        lv_obj_remove_flag(a.root, LV_OBJ_FLAG_CLICKABLE);
        const Level &lv = level_info(i);
        label(c, lv.name, &lv_font_montserrat_32, 0xFFFFFF, 124, 14);
        for (int k = 0; k < 5; k++)  // puntos de dificultad
            mk(c, 126 + k * 26, 64, 18, 18, k <= i * 4 / 5 ? 0xFFB300 : 0x4A4780, LV_RADIUS_CIRCLE);
        lv_obj_t *tg = label(c, lv.tagline, &lv_font_montserrat_14, 0xB8B4DD, 124, 94);
        lv_obj_set_width(tg, 160);
        lvl_card[i] = c;
    }
    label(grp_one, "Juego con:", &lv_font_montserrat_28, 0xB8B4DD, 38, 414);
    col_btn[0] = button(grp_one, "Blancas", 0xFFB300, 224, 400, 180, 58, on_color, (void *)0);
    col_btn[1] = button(grp_one, "Negras", 0x4A4780, 416, 400, 180, 58, on_color, (void *)1);
    name_btn_1p = button(grp_one, "", 0x3F8CE6, 616, 400, 322, 58, on_name_btn, (void *)0);
    coach_btn = button(grp_one, "", 0xFFB300, 38, 470, 296, 64, [](lv_event_t *) { dlg_coach = !dlg_coach; paint_dialog(); });
    adapt_btn = button(grp_one, "", 0xFFB300, 346, 470, 316, 64, [](lv_event_t *) { dlg_adapt = !dlg_adapt; paint_dialog(); });
    label(grp_one, "Avisos: te avisa si dejas una pieza en peligro.  Adaptable: se ajusta a tu juego.", &lv_font_montserrat_14, 0xB8B4DD, 38, 548);

    // — Dos jugadores: un nombre para cada bando —
    group_box(&grp_two, p);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *c = mk(grp_two, 38, 96 + i * 160, 900, 148, 0x221F47, 26);
        lv_obj_set_style_border_width(c, 2, 0);
        lv_obj_set_style_border_color(c, C(0x4A4780), 0);
        lv_obj_t *king = lv_image_create(c);
        lv_image_set_src(king, &piece_sprites[i == 0 ? 5 : 11]);
        lv_image_set_pivot(king, 0, 0);
        lv_image_set_scale(king, 360);
        lv_obj_set_pos(king, 30, 26);
        lv_obj_remove_flag(king, LV_OBJ_FLAG_CLICKABLE);
        label(c, i == 0 ? "Juegan las blancas" : "Juegan las negras", &lv_font_montserrat_28, 0xB8B4DD, 150, 14);
        name_btn_2p[i] = button(c, "", 0x3F8CE6, 150, 60, 724, 72, on_name_btn, (void *)(intptr_t)i, &lv_font_montserrat_42);
    }
    face_hint = label(grp_two, "", &lv_font_montserrat_28, 0xB8B4DD, 38, 420);
    clock_btn = button(grp_two, "", 0xFFB300, 38, 470, 296, 64, on_clock);
    face_btn = button(grp_two, "", 0xFFB300, 346, 470, 340, 64, [](lv_event_t *) { dlg_face = !dlg_face; paint_dialog(); });
    lv_obj_add_flag(grp_two, LV_OBJ_FLAG_HIDDEN);

    build_net_group(p);
    play_btn = button(p, "¡A jugar!", 0x2FB67C, 700, 470, 238, 64, on_play);
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
}

// ── Editor de nombres: teclado en pantalla con ñ y vocales con tilde ──────
static const char *const KM_LOWER[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
                                       "a", "s", "d", "f", "g", "h", "j", "k", "l", "ñ", "\n",
                                       "Mayús", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
                                       "Acentos", "Espacio", "Aceptar", ""};
static const char *const KM_UPPER[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
                                       "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ñ", "\n",
                                       "Mayús", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
                                       "Acentos", "Espacio", "Aceptar", ""};
static const char *const KM_ACCENT[] = {"á", "é", "í", "ó", "ú", "ü", "\n",
                                        "Á", "É", "Í", "Ó", "Ú", "Ü", "\n",
                                        "Letras", LV_SYMBOL_BACKSPACE, "\n",
                                        "Espacio", "Aceptar", ""};
// Anchos relativos de cada tecla (el máximo de LVGL es 15); se convierten a lv_buttonmatrix_ctrl_t al construir.
static const uint8_t KW_MAIN[] = {2, 2, 2, 2, 2, 2, 2, 2, 2, 2,  2, 2, 2, 2, 2, 2, 2, 2, 2, 2,  3, 2, 2, 2, 2, 2, 2, 2, 3,  4, 10, 6};
static const uint8_t KW_ACCENT[] = {3, 3, 3, 3, 3, 3,  3, 3, 3, 3, 3, 3,  10, 6,  10, 6};
static lv_buttonmatrix_ctrl_t kc_main[sizeof KW_MAIN], kc_accent[sizeof KW_ACCENT];

static void kb_set_letters() { lv_keyboard_set_mode(name_kb, kb_upper ? LV_KEYBOARD_MODE_USER_2 : LV_KEYBOARD_MODE_USER_1); }

static void name_accept() {
    char tmp[NAME_LEN];
    name_sanitize(tmp, lv_textarea_get_text(name_ta));
    memcpy(name_target == 0 ? dlg_n1 : dlg_n2, tmp, NAME_LEN);
    lv_obj_add_flag(dlg_name, LV_OBJ_FLAG_HIDDEN);
    paint_dialog();
}

static void kb_press(const char *tx) {
    if (!tx) return;
    if (!strcmp(tx, "Mayús")) { kb_upper = !kb_upper; kb_set_letters(); return; }
    if (!strcmp(tx, "Acentos")) { lv_keyboard_set_mode(name_kb, LV_KEYBOARD_MODE_USER_3); return; }
    if (!strcmp(tx, "Letras")) { kb_set_letters(); return; }
    if (!strcmp(tx, "Aceptar")) { name_accept(); return; }
    if (!strcmp(tx, LV_SYMBOL_BACKSPACE)) {
        lv_textarea_delete_char(name_ta);
        if (!lv_textarea_get_text(name_ta)[0]) kb_upper = true;   // vacío: vuelve la mayúscula inicial
        kb_set_letters();
        return;
    }
    if (!strcmp(tx, "Espacio")) tx = " ";
    lv_textarea_add_text(name_ta, tx);
    kb_upper = false;                                            // mayúscula solo en la primera letra
    kb_set_letters();
}

static void kb_event(lv_event_t *) {
    uint32_t id = lv_buttonmatrix_get_selected_button(name_kb);
    if (id == LV_BUTTONMATRIX_BUTTON_NONE) return;
    kb_press(lv_buttonmatrix_get_button_text(name_kb, id));
}

static void open_name_editor(int target) {
    name_target = target;
    const char *cur = target == 0 ? dlg_n1 : dlg_n2;
    lv_label_set_text(name_title, !dlg_two ? "¿Cómo te llamas?" : (target == 0 ? "Jugador de blancas" : "Jugador de negras"));
    lv_textarea_set_text(name_ta, cur);
    kb_upper = cur[0] == 0;
    kb_set_letters();
    lv_obj_remove_flag(dlg_name, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(dlg_name);
}

static void build_name_dialog() {
    dlg_name = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 245);
    lv_obj_add_flag(dlg_name, LV_OBJ_FLAG_CLICKABLE);
    name_title = label(dlg_name, "", &lv_font_montserrat_42, 0xFFFFFF, 0, 14);
    lv_obj_set_width(name_title, 1024);
    lv_obj_set_style_text_align(name_title, LV_TEXT_ALIGN_CENTER, 0);
    name_ta = lv_textarea_create(dlg_name);
    lv_obj_set_size(name_ta, 640, 84);
    lv_obj_set_pos(name_ta, 192, 84);
    lv_textarea_set_one_line(name_ta, true);
    lv_textarea_set_max_length(name_ta, NAME_MAX_CHARS);
    lv_textarea_set_placeholder_text(name_ta, "Escribe aquí");
    lv_obj_set_style_text_font(name_ta, &lv_font_montserrat_42, 0);
    lv_obj_set_style_bg_color(name_ta, C(0xF4EFFF), 0);
    lv_obj_set_style_text_color(name_ta, C(0x2D2A5A), 0);
    lv_obj_set_style_radius(name_ta, 22, 0);
    lv_obj_set_style_border_width(name_ta, 4, 0);
    lv_obj_set_style_border_color(name_ta, C(0xFFB300), 0);
    lv_obj_set_style_pad_left(name_ta, 22, 0);
    label(dlg_name, "Un nombre corto o un apodo. Solo se guarda aquí.", &lv_font_montserrat_28, 0xB8B4DD, 192, 184);
    button(dlg_name, "Cancelar", 0x4A4780, 30, 20, 170, 56, [](lv_event_t *) { lv_obj_add_flag(dlg_name, LV_OBJ_FLAG_HIDDEN); }, nullptr, &lv_font_montserrat_28);
    name_kb = lv_keyboard_create(dlg_name);
    lv_obj_set_size(name_kb, 1024, 340);
    lv_obj_align(name_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    for (size_t i = 0; i < sizeof KW_MAIN; i++) kc_main[i] = (lv_buttonmatrix_ctrl_t)KW_MAIN[i];
    for (size_t i = 0; i < sizeof KW_ACCENT; i++) kc_accent[i] = (lv_buttonmatrix_ctrl_t)KW_ACCENT[i];
    lv_keyboard_set_map(name_kb, LV_KEYBOARD_MODE_USER_1, KM_LOWER, kc_main);
    lv_keyboard_set_map(name_kb, LV_KEYBOARD_MODE_USER_2, KM_UPPER, kc_main);
    lv_keyboard_set_map(name_kb, LV_KEYBOARD_MODE_USER_3, KM_ACCENT, kc_accent);
    lv_obj_set_style_text_font(name_kb, &lv_font_montserrat_32, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(name_kb, C(0x15122E), 0);
    lv_obj_set_style_bg_color(name_kb, C(0x3A3680), LV_PART_ITEMS);
    lv_obj_set_style_text_color(name_kb, C(0xFFFFFF), LV_PART_ITEMS);
    lv_obj_set_style_radius(name_kb, 16, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(name_kb, C(0xFFB300), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(name_kb, kb_event, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_flag(dlg_name, LV_OBJ_FLAG_HIDDEN);
}

// ── Dos jugadores: un panel por jugador (el de arriba, girado 180°) ──────
static const int ARM_LEAVE = 2;             // resign_armed: 0 y 1, la rendición de cada bando; 2, salir de la partida de otra pantalla
static void resign_labels() {
    for (int i = 0; i < 2; i++) {
        const char *t = resign_armed == i ? "¿Seguro?" : "Rendirse";
        bool rematch = s_net && i == own() && snap.over;
        if (rematch) t = nv.rematch[0] ? "Esperando..." : "Revancha";
        const bool claim = s_net && nv.online && i != own();   // el rival lleva días sin volver
        if (claim) t = resign_armed == i ? "¿Seguro?" : "Darla por ganada";
        else if (s_net && i != own()) t = "Invitar";
        set_btn_text(side[i].resign, t);
        uint32_t col = rematch || claim ? 0x2FB67C : s_net && i != own() ? 0x3F8CE6 : 0xD9534F;
        lv_obj_set_style_bg_color(side[i].resign, C(col), 0);
        lv_obj_set_style_bg_grad_color(side[i].resign, lv_color_darken(C(col), 35), 0);
    }
}
static void disarm_resign() {
    if (resign_armed == ARM_LEAVE) set_btn_text(mid_new, "Salir");
    resign_armed = -1;
    if (resign_timer) { lv_timer_delete(resign_timer); resign_timer = nullptr; }
    resign_labels();
}
static void resign_timeout(lv_timer_t *) { resign_timer = nullptr; disarm_resign(); }
static void net_invite();
static void resign_action(int i) {
    const bool claim = s_net && nv.online && i != own();
    if (s_net && i != own() && !claim) { net_invite(); return; }
    if (s_net && snap.over) { if (!claim) host->net_order(NetOrder::REMATCH); return; }
    if (!snap.twoPlayer || snap.over || (snap.plies == 0 && !nv.online)) return;
    if (resign_armed != i) {  // primer toque: pedir confirmación
        disarm_resign();
        resign_armed = i;
        resign_timer = lv_timer_create(resign_timeout, 3000, nullptr);
        lv_timer_set_repeat_count(resign_timer, 1);
        resign_labels();
        return;
    }
    disarm_resign();
    if (claim) host->net_order(NetOrder::CLAIM); else host->post_resign(i == 0);
}
// «Nueva» es «Salir» mientras se juega en otra pantalla. false si no es el caso.
static bool leave_action() {
    if (!gv.board) return false;
    if (nv.online) {   // sin preguntar: la partida se queda en el servidor y se puede seguir luego
        disarm_resign();
        banner_cb(nullptr);
        host->guest_leave();
        ui_online_back_to_list();
        return true;
    }
    if (gv.state != GuestState::ENDED && !snap.over && resign_armed != ARM_LEAVE) {   // primer toque: pedir confirmación
        disarm_resign();
        resign_armed = ARM_LEAVE;
        resign_timer = lv_timer_create(resign_timeout, 3000, nullptr);
        lv_timer_set_repeat_count(resign_timer, 1);
        set_btn_text(mid_new, "¿Sí?");
        return true;
    }
    disarm_resign();
    banner_cb(nullptr);
    host->guest_leave();
    open_new_dialog();
    return true;
}
static void on_resign(lv_event_t *e) { resign_action((int)(intptr_t)lv_event_get_user_data(e)); }

static void build_two_panels() {
    for (int i = 0; i < 2; i++) {
        SidePanel &s = side[i];
        s.root = mk(scr, PX, i == 0 ? 344 : 6, PW, 250, 0x221F47, 30);
        lv_obj_set_style_border_width(s.root, 3, 0);
        lv_obj_set_style_border_color(s.root, C(0x4A4780), 0);
        s.dot = mk(s.root, 18, 16, 38, 38, i == 0 ? 0xF5F5F5 : 0x1B1B1B, LV_RADIUS_CIRCLE);
        lv_obj_set_style_border_width(s.dot, 3, 0);
        lv_obj_set_style_border_color(s.dot, C(0x9A97C8), 0);
        s.name = label(s.root, "", &lv_font_montserrat_42, 0xFFFFFF, 70, 8);
        lv_obj_set_width(s.name, 300);
        lv_label_set_long_mode(s.name, LV_LABEL_LONG_CLIP);
        s.status = label(s.root, "", &lv_font_montserrat_28, 0xFFD23F, 18, 68);
        lv_obj_set_width(s.status, 236);
        lv_label_set_long_mode(s.status, LV_LABEL_LONG_CLIP);
        chip_root[i] = make_chip(s.root, 262, 62, 112, 44, &chip_lbl[i]);
        s.tray = mk(s.root, 12, 108, 368, 44, 0x000000, 0, 0);
        s.resign = button(s.root, "Rendirse", 0xD9534F, 18, 160, 356, 74, on_resign, (void *)(intptr_t)i);
        s.note = label(s.root, "", &lv_font_montserrat_28, 0xFFFFFF, 18, 160);
        lv_obj_set_width(s.note, 356);
        lv_label_set_long_mode(s.note, LV_LABEL_LONG_WRAP);
        if (i == 1) {  // quien juega con negras está al otro lado de la mesa
            lv_obj_set_style_transform_pivot_x(s.root, PW / 2, 0);
            lv_obj_set_style_transform_pivot_y(s.root, 125, 0);
        }
    }
    mid_strip = mk(scr, PX, 262, PW, 76, 0x000000, 0, 0);
    mid_undo = button(mid_strip, "Deshacer", 0x3F8CE6, 0, 2, 142, 72, [](lv_event_t *e) { on_undo(e); }, nullptr, &lv_font_montserrat_28);
    mid_slots = button(mid_strip, "Partidas", 0x8E6CD8, 149, 2, 132, 72, [](lv_event_t *e) { if (s_net && nv.online) host->net_order(NetOrder::DRAW_ASK); else on_slots_open(e); },nullptr, &lv_font_montserrat_28);
    mid_new = button(mid_strip, "Nueva", 0xF08A24, 288, 2, 104, 72, [](lv_event_t *e) { on_new(e); }, nullptr, &lv_font_montserrat_28);
}

static void rebuild_tray_two() {
    for (int i = 0; i < 2; i++) {
        lv_obj_clean(side[i].tray);
        tray_row(side[i].tray, 0, 4, i == 0 ? snap.missingBlack : snap.missingWhite, i == 1);  // cada uno muestra lo que ha capturado
    }
}

// En el panel del rival: cómo está él y lo que hay pendiente entre los dos
static const char *rival_status(bool his_turn) {
    if (nv.phase == NetPhase::OFF) return "No está";
    if (nv.phase == NetPhase::OPEN) return "Se le espera";
    if (!nv.linked) return nv.online ? "" : "Se ha cortado";
    if (snap.over && nv.ending != NetEnding::NORMAL) return nv.ending == NetEnding::ABSENCE && snap.resigned == (own() == 0 ? 2 : 1) ? "No ha vuelto" : "";
    if (!snap.over && !nv.rivalHere) return "No está ahora";
    if (snap.over) return snap.resigned == (own() == 0 ? 2 : 1) && !snap.flagFell ? "Se ha rendido" : "";
    return his_turn ? "Está pensando" : "Espera";
}
static const char *rival_note() {
    if (nv.online) {
        if (gv.state == GuestState::LOST) return "Sin conexión. Vuelvo a llamar...";
        if (gv.state == GuestState::ENDED) return "La partida ya no está en el servidor";
        if (nv.watching) return "";
        if (nv.drawAsker == NetSide::HOST) return "Le has ofrecido tablas. A ver qué dice...";
        if (nv.drawRefused) return "Prefiere seguir jugando";
        if (!snap.over && !nv.rivalHere) return nv.held ? "Suspendida. Podéis seguir otro día" : "Se ha cortado. A ver si vuelve...";
    }
    if (gv.board && gv.state == GuestState::LOST) return "Se ha cortado. Vuelvo a llamar...";
    if (gv.board && gv.state == GuestState::ENDED) return "Ha cerrado la partida";
    if (nv.phase != NetPhase::PLAYING || !nv.linked) return "";
    if (nv.undoAsker == NetSide::HOST) return "Le has pedido deshacer. A ver qué dice...";
    if (nv.undoRefused == NetSide::HOST) return "Prefiere no deshacer esta vez";
    if (snap.over && nv.rematch[1]) return "¡Quiere la revancha!";
    if (snap.over && nv.rematch[0]) return "Le has pedido la revancha. A ver qué dice...";
    return "";
}
static void show(lv_obj_t *o, bool on) { if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

// Quien mira ve a los dos por igual
static const char *watched_status(int i, bool his_turn) {
    if (!snap.over) return !his_turn ? "Espera" : snap.status == ce::ST_CHECK ? "En jaque" : "Está pensando";
    if (nv.ending == NetEnding::VOID_) return "Anulada";
    const bool lost = snap.resigned ? snap.resigned == (i == 0 ? 1 : 2) : (i == 0) == snap.whiteToMove;
    if (!snap.resigned && snap.status != ce::ST_MATE) return "Tablas";
    if (!lost) return "¡Ha ganado!";
    return snap.flagFell ? "Sin tiempo" : nv.ending == NetEnding::ABSENCE ? "No ha vuelto" : snap.resigned ? "Se ha rendido" : "Jaque mate";
}

static void update_two_player() {
    bool wtm = snap.whiteToMove;
    for (int i = 0; i < 2; i++) {
        bool mine = !snap.over && (i == 0) == wtm;
        lv_label_set_text(side[i].name, pname(i));
        const char *st;
        if (snap.over) {
            if (s_net && nv.ending == NetEnding::VOID_) st = "Anulada";
            else if (snap.resigned) st = snap.resigned == (i == 0 ? 1 : 2) ? (snap.flagFell ? "¡Sin tiempo!" : s_net && nv.ending == NetEnding::ABSENCE ? "No volviste" : "Te has rendido") : "¡Has ganado!";
            else if (snap.status == ce::ST_MATE) st = (i == 0) == wtm ? "Jaque mate" : "¡Has ganado!";
            else st = "¡Tablas!";
        } else if (mine) st = snap.status == ce::ST_CHECK ? "¡Estás en jaque!" : "¡Tu turno!";
        else st = "Espera";
        if (s_net && nv.watching) st = watched_status(i, mine);
        else if (s_net && i != own()) st = rival_status(mine);
        lv_label_set_text(side[i].status, st);
        lv_obj_set_style_text_color(side[i].status, C(mine ? 0xFFD23F : 0xB8B4DD), 0);
        lv_obj_set_style_bg_color(side[i].root, C(mine ? 0x3A3680 : 0x221F47), 0);
        lv_obj_set_style_border_color(side[i].root, C(mine ? 0xFFB300 : 0x4A4780), 0);
        lv_obj_set_style_border_width(side[i].root, mine ? 6 : 3, 0);
    }
    disarm_resign();
    const bool web = s_net && nv.online;
    set_btn_text(mid_new, gv.board ? "Salir" : "Nueva");
    set_btn_text(mid_slots, web ? "Tablas" : "Partidas");
    show(mid_undo, !(web && nv.watching));
    show(mid_slots, !(web && nv.watching));
    for (int i = 0; i < 2; i++) {
        bool rival = s_net && i != own();
        const bool claim = web && rival && nv.canClaim;
        show(side[i].resign, web ? !nv.watching && (!rival || claim) : !rival || (!nv.linked && !gv.board));
        show(side[i].note, rival && !claim && (nv.linked || gv.board));
        if (rival) lv_label_set_text(side[i].note, rival_note());
    }
}

static void apply_mode() {
    lv_obj_t *one[] = {card, status_pill, tray_cont, btn_undo, btn_hint, btn_new, btn_slots};
    for (lv_obj_t *o : one) { if (s_two) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); }
    if (s_two) lv_obj_add_flag(warn_card, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 2; i++) { if (s_two) lv_obj_remove_flag(side[i].root, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(side[i].root, LV_OBJ_FLAG_HIDDEN); }
    if (s_two) lv_obj_remove_flag(mid_strip, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(mid_strip, LV_OBJ_FLAG_HIDDEN);
    // Carteles de fin: uno en el centro, o dos (uno girado) en la mitad de cada jugador
    set_btn_text(mid_new, gv.board ? "Salir" : "Nueva");
    lv_obj_set_style_transform_rotation(side[1].root, s_rot ? 1800 : 0, 0);
    const int low = s_net ? own() : 0;
    for (int i = 0; i < 2; i++) lv_obj_set_y(side[i].root, i == low ? 344 : 6);
    lv_obj_set_pos(banner, BX + 40, s_rot ? BY + 300 : BY + 205);
    lv_obj_set_pos(banner2, BX + 40, BY + 110);
}

// ── Partidas guardadas ────────────────────────────────────────────────────
static bool needs_confirm(int kind, int slot) {
    if (kind == K_SAVE) return snap.slots[slot].used;                    // sobrescribir
    if (kind == K_DEL) return true;
    return snap.plies > 0 && !game_over();                               // cargar sustituye la partida en curso
}

// Mascota (o los dos reyes), nombres y jugadas de una partida guardada
static void describe_slot(const SlotInfo &s, lv_obj_t *av, lv_obj_t *name, lv_obj_t *detail) {
    char nm[64], b[48];
    lv_obj_clean(av);
    if (s.twoPlayer) {
        for (int k = 0; k < 2; k++) {
            lv_obj_t *king = lv_image_create(av);
            lv_image_set_src(king, &piece_sprites[k == 0 ? 5 : 11]);
            lv_image_set_pivot(king, 0, 0);
            lv_image_set_scale(king, 200);
            lv_obj_set_pos(king, k * 38, 16 + k * 12);
            lv_obj_remove_flag(king, LV_OBJ_FLAG_CLICKABLE);
        }
        snprintf(nm, sizeof nm, "%s vs %s", s.name1[0] ? s.name1 : "Blancas", s.name2[0] ? s.name2 : "Negras");
        snprintf(b, sizeof b, s.net ? "%d jugadas, en red" : "%d jugadas", s.plies);
    } else {
        Avatar a = avatar_create(av, s.level, 84);
        lv_obj_remove_flag(a.root, LV_OBJ_FLAG_CLICKABLE);
        if (s.name1[0]) snprintf(nm, sizeof nm, "%s vs %s", s.name1, level_info(s.level).name);
        else snprintf(nm, sizeof nm, "%s", level_info(s.level).name);
        snprintf(b, sizeof b, "%d jugadas, %s", s.plies, s.humanWhite ? "Blancas" : "Negras");
    }
    lv_label_set_text(name, nm);
    lv_label_set_text(detail, b);
}

static void refresh_slots() {
    static const char *const TXT[3] = {"Guardar", "Cargar", "Borrar"};
    for (int i = 0; i < SAVE_SLOTS; i++) {
        const SlotInfo &s = snap.slots[i];
        if (s.used) {
            describe_slot(s, slot_av[i], slot_name[i], slot_detail[i]);
        } else {
            lv_obj_clean(slot_av[i]);
            char b[24];
            snprintf(b, sizeof b, "Hueco %d", i + 1);
            lv_label_set_text(slot_name[i], b);
            lv_label_set_text(slot_detail[i], "Vacío");
        }
        for (int k = 0; k < 3; k++) {
            bool armed = armed_slot == i && armed_kind == k;
            set_btn_text(slot_btn[i][k], armed ? "¿Seguro?" : TXT[k]);
            static const uint32_t COL[3] = {0x2FB67C, 0x3F8CE6, 0xD9534F};
            lv_obj_set_style_bg_color(slot_btn[i][k], C(armed ? 0xE8641B : COL[k]), 0);
            lv_obj_set_style_bg_grad_color(slot_btn[i][k], lv_color_darken(C(armed ? 0xE8641B : COL[k]), 35), 0);
            bool enabled = k == K_SAVE ? snap.plies > 0 && !snap.resigned : s.used;   // una partida con rendición no se puede guardar
            if (enabled) lv_obj_remove_state(slot_btn[i][k], LV_STATE_DISABLED); else lv_obj_add_state(slot_btn[i][k], LV_STATE_DISABLED);
        }
    }
}

static void disarm() {
    armed_slot = armed_kind = -1;
    if (armed_timer) { lv_timer_delete(armed_timer); armed_timer = nullptr; }
}
static void disarm_cb(lv_timer_t *) { armed_timer = nullptr; armed_slot = armed_kind = -1; refresh_slots(); }

static void toast_cb(lv_timer_t *) { toast_timer = nullptr; lv_label_set_text(slot_toast, ""); }
static void show_toast(const char *txt, uint32_t col) {
    lv_label_set_text(slot_toast, txt);
    lv_obj_set_style_text_color(slot_toast, C(col), 0);
    if (toast_timer) lv_timer_delete(toast_timer);
    toast_timer = lv_timer_create(toast_cb, 2800, nullptr);
    lv_timer_set_repeat_count(toast_timer, 1);
}

static void slot_action(int kind, int slot) {
    if (slot < 0 || slot >= SAVE_SLOTS) return;
    if (needs_confirm(kind, slot) && !(armed_slot == slot && armed_kind == kind)) {  // primer toque: pedir confirmación
        disarm();
        armed_slot = slot;
        armed_kind = kind;
        armed_timer = lv_timer_create(disarm_cb, 3000, nullptr);
        lv_timer_set_repeat_count(armed_timer, 1);
        refresh_slots();
        return;
    }
    disarm();
    if (kind == K_SAVE) host->post_save(slot);
    else if (kind == K_LOAD) host->post_load(slot);
    else host->post_delete(slot);
    host->stop_search();   // que la orden no espere a que la CPU acabe de pensar
    refresh_slots();
}

static void on_slot_btn(lv_event_t *e) {
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    slot_action(v & 3, v >> 2);
}

static void on_slots_open(lv_event_t *) {
    disarm();
    refresh_slots();
    lv_label_set_text(slot_toast, "");
    lv_obj_remove_flag(dlg_slots, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(dlg_slots);
    update_buttons();
}
static void on_slots_close(lv_event_t *) { disarm(); lv_obj_add_flag(dlg_slots, LV_OBJ_FLAG_HIDDEN); update_buttons(); }

static void build_slots_dialog() {
    dlg_slots = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_slots, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p = mk(dlg_slots, 24, 8, 976, 584, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(0x4A4780), 0);
    lv_obj_t *t = label(p, "Mis partidas", &lv_font_montserrat_42, 0xFFFFFF, 0, 12);
    lv_obj_set_width(t, 976);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    for (int i = 0; i < SAVE_SLOTS; i++) {
        lv_obj_t *c = mk(p, 38, 76 + i * 136, 900, 124, 0x221F47, 26);
        lv_obj_set_style_border_width(c, 2, 0);
        lv_obj_set_style_border_color(c, C(0x4A4780), 0);
        slot_av[i] = mk(c, 14, 18, 88, 88, 0x000000, 0, 0);
        slot_name[i] = label(c, "", &lv_font_montserrat_32, 0xFFFFFF, 116, 20);
        lv_obj_set_width(slot_name[i], 284);
        lv_label_set_long_mode(slot_name[i], LV_LABEL_LONG_CLIP);
        slot_detail[i] = label(c, "", &lv_font_montserrat_28, 0xB8B4DD, 116, 70);
        lv_obj_set_width(slot_detail[i], 284);
        lv_label_set_long_mode(slot_detail[i], LV_LABEL_LONG_CLIP);
        static const char *const TXT[3] = {"Guardar", "Cargar", "Borrar"};
        static const int X[3] = {404, 580, 744}, W[3] = {160, 150, 140};
        for (int k = 0; k < 3; k++)
            slot_btn[i][k] = button(c, TXT[k], 0x2FB67C, X[k], 26, W[k], 72, on_slot_btn, (void *)(intptr_t)(i * 4 + k));
    }
    slot_toast = label(p, "", &lv_font_montserrat_28, 0xFFD23F, 0, 488);
    lv_obj_set_width(slot_toast, 976);
    lv_obj_set_style_text_align(slot_toast, LV_TEXT_ALIGN_CENTER, 0);
    button(p, "Cerrar", 0x4A4780, 338, 520, 300, 56, on_slots_close);
    lv_obj_add_flag(dlg_slots, LV_OBJ_FLAG_HIDDEN);
}

// ── Al encender: ¿seguir la partida que se quedó a medias? ────────────────
static void on_resume(lv_event_t *) {
    lv_obj_add_flag(dlg_resume, LV_OBJ_FLAG_HIDDEN);
    resume_offer = false;
    host->post_resume();
}
static void on_resume_other(lv_event_t *) {   // la interrumpida no se pierde hasta que se juegue en la nueva
    lv_obj_add_flag(dlg_resume, LV_OBJ_FLAG_HIDDEN);
    open_new_dialog();
}

static void build_resume_dialog() {
    dlg_resume = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_resume, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p = mk(dlg_resume, 162, 90, 700, 420, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(0x4A4780), 0);
    lv_obj_t *t = label(p, "¿Seguir la partida?", &lv_font_montserrat_48, 0xFFFFFF, 0, 30);
    lv_obj_set_width(t, 700);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *c = mk(p, 38, 120, 624, 130, 0x221F47, 26);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, C(0x4A4780), 0);
    res_av = mk(c, 20, 21, 88, 88, 0x000000, 0, 0);
    res_name = label(c, "", &lv_font_montserrat_32, 0xFFFFFF, 130, 24);
    res_detail = label(c, "", &lv_font_montserrat_28, 0xB8B4DD, 130, 72);
    for (lv_obj_t *l : {res_name, res_detail}) {
        lv_obj_set_width(l, 480);
        lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    }
    button(p, "Empezar otra", 0x4A4780, 38, 290, 300, 90, on_resume_other);
    button(p, "¡Seguir!", 0x2FB67C, 362, 290, 300, 90, on_resume);
    lv_obj_add_flag(dlg_resume, LV_OBJ_FLAG_HIDDEN);
}

static void offer_resume() {
    static bool asked;   // una vez por arranque
    if (asked) return;
    asked = true;
    if (!snap.resume.used) return;
    resume_offer = true;
    describe_slot(snap.resume, res_av, res_name, res_detail);
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(dlg_resume, LV_OBJ_FLAG_HIDDEN);
    update_buttons();
}

static void build_promo_dialog() {
    dlg_promo = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_promo, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *t = label(dlg_promo, "¡Tu peón llegó! ¿En qué lo conviertes?", &lv_font_montserrat_42, 0xFFFFFF, 0, 130);
    lv_obj_set_width(t, 1024);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *row = mk(dlg_promo, 112, 230, 800, 190, 0x000000, 0, 0);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *c = mk(row, i * 204, 0, 188, 190, 0xF0D9B5, 28);
        lv_obj_set_style_border_width(c, 4, 0);
        lv_obj_set_style_border_color(c, C(0xB58863), 0);
        lv_obj_set_style_bg_color(c, C(0xD9DE72), LV_STATE_PRESSED);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(c, on_promo, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *im = lv_image_create(c);
        lv_image_set_src(im, &piece_sprites[4]);
        lv_image_set_pivot(im, 32, 32);
        lv_image_set_scale(im, 512);
        lv_obj_set_pos(im, 62, 62);
        lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE);
    }
    button(dlg_promo, "Volver", 0x4A4780, 402, 470, 220, 64, [](lv_event_t *) {   // sin coronar: el peón sigue donde estaba
        lv_obj_add_flag(dlg_promo, LV_OBJ_FLAG_HIDDEN);
        select_square(-1);
        update_buttons();
    });
    lv_obj_add_flag(dlg_promo, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *make_banner(bool rotated) {
    const int W = 8 * SQ - 80;
    lv_obj_t *b = mk(scr, BX + 40, BY + 205, W, 150, 0x14123A, 30, 235);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_border_color(b, C(0xFFB300), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, banner_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *t = label(b, "", &lv_font_montserrat_48, 0xFFD23F, 0, 14);
    lv_obj_set_width(t, W);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *s = label(b, "", &lv_font_montserrat_28, 0xFFFFFF, 12, 88);
    lv_obj_set_width(s, W - 24);
    lv_label_set_long_mode(s, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    if (rotated) {  // para quien juega desde el lado de arriba
        lv_obj_set_style_transform_pivot_x(b, W / 2, 0);
        lv_obj_set_style_transform_pivot_y(b, 75, 0);
        lv_obj_set_style_transform_rotation(b, 1800, 0);
    }
    lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
    return b;
}

static void build_banner() {
    banner = make_banner(false);
    banner2 = make_banner(true);
}

// ── Partida en red: buscar a alguien y las preguntas entre los dos ────────
static lv_obj_t *wait_title, *wait_msg, *wait_url, *wait_ip, *wait_qr, *wait_btn, *ask_title, *ask_sub;
static enum { ASK_JOIN, ASK_UNDO, ASK_DRAW } ask_what;   // lo que se pregunta: si puede entrar, si se le deja deshacer o si se aceptan tablas
static lv_obj_t *net_web_btn;
static void online_closed() { open_new_dialog(); }
static void open_online(lv_event_t *) {
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    ui_online_open(dlg_n1, online_closed);
    update_buttons();
}

static void open_find();
static void paint_find();
static void set_text(lv_obj_t *l, const char *t);
static void build_net_group(lv_obj_t *p) {
    group_box(&grp_net, p);
    lv_obj_t *c = mk(grp_net, 38, 96, 900, 148, 0x221F47, 26);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, C(0x4A4780), 0);
    label(c, "¿Cómo te llamas?", &lv_font_montserrat_28, 0xB8B4DD, 24, 14);
    net_name_btn = button(c, "", 0x3F8CE6, 24, 60, 850, 72, on_name_btn, (void *)0, &lv_font_montserrat_42);
    label(grp_net, "Juego con:", &lv_font_montserrat_28, 0xB8B4DD, 38, 278);
    net_col_btn[0] = button(grp_net, "Blancas", 0xFFB300, 224, 262, 200, 64, on_color, (void *)0);
    net_col_btn[1] = button(grp_net, "Negras", 0x4A4780, 436, 262, 200, 64, on_color, (void *)1);
    net_clock_btn = button(grp_net, "", 0xFFB300, 648, 262, 290, 64, on_clock);
    net_hint = label(grp_net, "", &lv_font_montserrat_28, 0xB8B4DD, 38, 354);
    lv_obj_set_width(net_hint, 900);
    lv_label_set_long_mode(net_hint, LV_LABEL_LONG_WRAP);
    net_cfg_btn = button(grp_net, "Configuración", 0x3F8CE6, 38, 470, 296, 64, on_config);
    net_find_btn = button(grp_net, "Buscar partidas", 0x3F8CE6, 38, 470, 330, 64, [](lv_event_t *) { open_find(); });
    net_web_btn = button(grp_net, "Por Internet", 0x8E6CD8, 380, 470, 270, 64, open_online);
    lv_obj_add_flag(grp_net, LV_OBJ_FLAG_HIDDEN);
}

static void paint_net_group() {
    set_btn_text(net_name_btn, dlg_n1[0] ? dlg_n1 : "Toca para escribirlo");
    for (int i = 0; i < 2; i++) toggle_style(net_col_btn[i], (i == 0) == dlg_white);
    char t[24];
    if (dlg_clock) snprintf(t, sizeof t, "Reloj: %d min", dlg_clock); else snprintf(t, sizeof t, "Reloj: No");
    toggle_style(net_clock_btn, dlg_clock > 0);
    set_btn_text(net_clock_btn, t);
    NetAccess a = ui_config_net_access();
    lv_label_set_text(net_hint, a.ready ? "Crea una partida para que entre alguien desde un móvil, un ordenador u otro ajedrez como este. O busca la que haya creado otro ajedrez." : a.why);
    lv_obj_set_style_text_color(net_hint, C(a.ready ? 0xB8B4DD : 0xFFD23F), 0);
    show(net_cfg_btn, !a.ready);
    show(net_find_btn, a.ready);
    set_btn_text(play_btn, dlg_net ? "Crear partida" : "¡A jugar!");
    set_enabled(play_btn, !dlg_net || a.ready);
}

static void start_net() {
    if (!ui_config_net_access().ready) { paint_dialog(); return; }
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    NewGameOpts o;
    o.twoPlayer = true;
    o.humanWhite = dlg_white;
    o.clockMin = (uint8_t)dlg_clock;
    name_sanitize(o.name1, dlg_n1);
    host->net_open(o);
    update_buttons();
}

static void net_invite() {
    if (nv.phase == NetPhase::OFF) host->net_wait();
    wait_show = true;
    net_paint();
}

static void on_wait_btn(lv_event_t *) {
    wait_show = false;
    if (nv.phase == NetPhase::OPEN) {
        bool fresh = nv.fresh;
        host->net_close();
        if (fresh) open_new_dialog();
    }
    net_paint();
}

static void on_ask(lv_event_t *e) {
    bool yes = lv_event_get_user_data(e) != nullptr;
    if (ask_what == ASK_JOIN) { host->net_answer(yes); if (yes) { banner_cb(nullptr); resume_offer = false; } }
    else if (ask_what == ASK_DRAW) host->net_order(yes ? NetOrder::DRAW_YES : NetOrder::DRAW_NO);
    else host->net_order(yes ? NetOrder::UNDO_YES : NetOrder::UNDO_NO);
}

static void set_text(lv_obj_t *l, const char *t) { if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t); }   // sin repintar en balde

// Pone las dos ventanas como toque según `nv`. Se llama cuando cambia, y de vez en cuando por si cambia el WiFi.
static void net_paint() {
    char t[64], b[96];
    bool wait = wait_show && !cfg_open && !nv.linked && nv.phase != NetPhase::OFF;
    if (wait) {
        static char shown[16];
        NetAccess a = ui_config_net_access();
        if (nv.guest[0]) snprintf(t, sizeof t, nv.phase == NetPhase::OPEN ? "%s se ha ido" : "Se ha cortado con %s", nv.guest);
        else strcpy(t, nv.fresh ? "Buscando rival" : "¿Quién sigue la partida?");
        set_text(wait_title, t);
        if (a.ready) snprintf(b, sizeof b, "Con el WiFi\n%s,\nescanea el código o escribe en el navegador:", a.ssid);
        set_text(wait_msg, a.ready ? b : a.why);
        set_text(wait_url, a.host);
        snprintf(t, sizeof t, "o bien  %s", a.ip);
        set_text(wait_ip, a.ready ? t : "");
        show(wait_qr, a.ready);
        if (a.ready && strcmp(shown, a.ip)) {   // con la IP: hay móviles que no entienden los nombres .local
            strcpy(shown, a.ip);
            snprintf(t, sizeof t, "http://%s/", a.ip);
            lv_qrcode_update(wait_qr, t, strlen(t));
        }
        if (strcmp(lv_label_get_text(lv_obj_get_child(wait_btn, 0)), nv.phase == NetPhase::OPEN ? "Cancelar" : "Cerrar")) set_btn_text(wait_btn, nv.phase == NetPhase::OPEN ? "Cancelar" : "Cerrar");
        if (lv_obj_has_flag(dlg_wait, LV_OBJ_FLAG_HIDDEN)) lv_obj_move_foreground(dlg_wait);
    }
    bool undo = nv.undoAsker == NetSide::GUEST;
    bool draw = nv.drawAsker == NetSide::GUEST;
    bool ask = !cfg_open && (nv.asking || undo || draw);
    if (ask) {
        ask_what = nv.asking ? ASK_JOIN : undo ? ASK_UNDO : ASK_DRAW;
        snprintf(t, sizeof t, nv.asking ? "%s quiere jugar" : undo ? "%s quiere deshacer" : "%s ofrece tablas", nv.asking ? nv.ask : nv.guest);
        if (ask_what == ASK_UNDO) strcpy(b, "¿Le dejas retirar su última jugada?");
        else if (ask_what == ASK_DRAW) strcpy(b, "¿La dejáis en empate?");
        else if (nv.phase == NetPhase::PLAYING && strcmp(nv.ask, nv.guest)) snprintf(b, sizeof b, "¿Le dejas seguir la partida de %s?", nv.guest);
        else strcpy(b, nv.fresh ? "¿Empezamos?" : "¿Seguimos la partida?");
        set_text(ask_title, t);
        set_text(ask_sub, b);
        if (lv_obj_has_flag(dlg_ask, LV_OBJ_FLAG_HIDDEN)) lv_obj_move_foreground(dlg_ask);
    }
    show(dlg_wait, wait);
    show(dlg_ask, ask);
    update_buttons();
}

// ── Jugar en otra pantalla ────────────────────────────────────────────────
static lv_obj_t *find_list, *addr_lbl, *addr_msg, *call_title, *call_sub, *call_btn;
static char addr_txt[16];
static uint32_t find_sig;                   // huella de lo que hay en la lista, para no rehacerla en balde
static FoundGame found[FOUND_MAX];

static void open_find() {
    find_show = true;
    find_sig = 0;
    lv_obj_add_flag(dlg_new, LV_OBJ_FLAG_HIDDEN);
    host->find_games(true);
    paint_find();
    show(dlg_find, true);
    lv_obj_move_foreground(dlg_find);
    update_buttons();
}
static void close_find() {
    find_show = false;
    host->find_games(false);
    show(dlg_find, false);
    show(dlg_addr, false);
}

static void on_found(lv_event_t *e) {
    const FoundGame &f = found[(intptr_t)lv_event_get_user_data(e)];
    host->guest_join(f.ip, f.port, dlg_n1);
}

// Qué decir de cada una; true si se puede entrar
static bool describe_found(const FoundGame &f, char *who, size_t nw, char *what, size_t n) {
    const HelloMsg &h = f.hello;
    ip_text(f.ip, who);
    if (!f.answered) { snprintf(what, n, f.misses ? "No contesta" : "Llamando..."); return false; }
    if (h.api != NET_API_VERSION) { snprintf(what, n, h.api > NET_API_VERSION ? "Actualiza este aparato para jugar" : "Hay que actualizar el otro aparato"); return false; }
    if (h.host[0]) snprintf(who, nw, "%s", h.host);
    if (h.net == 2) { snprintf(what, n, "Ya está jugando"); return false; }
    if (!h.play || h.net == 0) { snprintf(what, n, "Ahora no busca rival"); return false; }
    int k = snprintf(what, n, h.fresh ? "Tú con %s" : "Seguir una partida, tú con %s", h.hostWhite ? "negras" : "blancas");
    if (h.minutes) snprintf(what + k, n - k, ", %d min", h.minutes);
    return true;
}

static void paint_find() {
    int n = host->found_games(found, FOUND_MAX);
    uint32_t sig = 2166136261u;
    char who[NAME_LEN], what[64];
    for (int i = 0; i < n; i++) {
        bool can = describe_found(found[i], who, sizeof who, what, sizeof what);
        for (const char *t : {(const char *)who, (const char *)what}) for (; *t; t++) sig = (sig ^ (uint8_t)*t) * 16777619u;
        sig = (sig ^ can) * 16777619u;
    }
    if (sig == find_sig) return;
    find_sig = sig;
    lv_obj_clean(find_list);
    if (!n) {
        lv_obj_t *l = label(find_list, "Buscando...\n\nEn el otro ajedrez hay que tocar En red y Crear partida.", &lv_font_montserrat_28, 0xB8B4DD, 0, 70);
        lv_obj_set_width(l, 820);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        return;
    }
    int y = 0;
    for (int pass = 0; pass < 2; pass++)   // primero, en las que se puede entrar
        for (int i = 0; i < n; i++) {
            bool can = describe_found(found[i], who, sizeof who, what, sizeof what);
            if (can != (pass == 0)) continue;
            lv_obj_t *r = mk(find_list, 0, y, 820, 82, can ? 0x3A3680 : 0x221F47, 24);
            label(r, who, &lv_font_montserrat_32, can ? 0xFFFFFF : 0xB8B4DD, 24, 22);
            lv_obj_t *l = label(r, what, &lv_font_montserrat_28, can ? 0xFFD23F : 0xB8B4DD, 290, 25);
            lv_obj_set_width(l, 510);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
            if (can) {
                lv_obj_set_style_border_width(r, 3, 0);
                lv_obj_set_style_border_color(r, C(0x2FB67C), 0);
                lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_set_style_bg_color(r, C(0x4A4780), LV_STATE_PRESSED);
                lv_obj_add_event_cb(r, on_found, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            }
            y += 92;
        }
}

static void addr_key(const char *k) {
    if (!k) return;
    size_t n = strlen(addr_txt);
    uint32_t ip;
    if (!strcmp(k, LV_SYMBOL_BACKSPACE)) { if (n) addr_txt[n - 1] = 0; }
    else if (!strcmp(k, "Aceptar")) {
        if (!ip_parse(addr_txt, ip) || !ip_is_unicast(ip)) { lv_label_set_text(addr_msg, "Son cuatro números con puntos, como 192.168.1.50"); return; }
        host->find_add(ip);
        show(dlg_addr, false);
        return;
    } else if (n + 1 < sizeof addr_txt) { addr_txt[n] = k[0]; addr_txt[n + 1] = 0; }
    lv_label_set_text(addr_lbl, addr_txt);
    lv_label_set_text(addr_msg, "Sale en el otro ajedrez, debajo de su nombre");
}
static void open_addr(lv_event_t *) {
    NetAccess a = ui_config_net_access();   // casi siempre solo cambia el último número
    lv_strlcpy(addr_txt, a.ip, sizeof addr_txt);
    if (char *dot = strrchr(addr_txt, '.')) dot[1] = 0;
    addr_key("");
    show(dlg_addr, true);
    lv_obj_move_foreground(dlg_addr);
}

static void on_call_btn(lv_event_t *) { host->guest_leave(); }

// Llamando, esperando a que contesten, o por qué no ha podido ser
static void paint_call() {
    bool on = gv.state != GuestState::OFF && !gv.board;
    if (on) {
        char t[64], b[96] = "";
        const char *who = gv.host[0] ? gv.host : "Tu rival";
        const bool end = gv.state == GuestState::ENDED;
        snprintf(t, sizeof t, gv.state == GuestState::ASKING ? "Esperando a %s" : end ? "No ha podido ser" : "Llamando a %s", who);
        if (gv.state == GuestState::ASKING) strcpy(b, "En su pantalla ha salido tu nombre.");
        if (gv.state == GuestState::LOST) strcpy(b, "Se ha cortado. Vuelvo a intentarlo...");
        switch (gv.end) {
            case GuestEnd::NO_ANSWER: strcpy(b, "El otro aparato no contesta."); break;
            case GuestEnd::REFUSED: snprintf(b, sizeof b, "%s ha dicho que no.", who); break;
            case GuestEnd::REFUSED_BEFORE: snprintf(b, sizeof b, "%s ha dicho que no hace poco. Prueba dentro de un minuto.", who); break;
            case GuestEnd::BUSY: strcpy(b, "Otra persona ha llegado antes."); break;
            case GuestEnd::CLOSED: strcpy(b, "La partida ya no está abierta."); break;
            case GuestEnd::API: strcpy(b, gv.api > NET_API_VERSION ? "Actualiza este aparato para poder jugar." : "Hay que actualizar el otro aparato."); break;
            default: break;
        }
        set_text(call_title, t);
        set_text(call_sub, b);
        set_btn_text(call_btn, end ? "Vale" : "Cancelar");
        if (lv_obj_has_flag(dlg_call, LV_OBJ_FLAG_HIDDEN)) lv_obj_move_foreground(dlg_call);
    }
    show(dlg_call, on);
}

static void guest_changed(const GuestView &g) {
    const bool in = g.board && !gv.board;
    if (gv.board && !g.board && nv.online && !ui_online_visible()) ui_online_back_to_list();   // el servidor la ha dado por terminada
    gv = g;
    if (in) {   // ya ha empezado: fuera ventanas
        ui_online_hide();
        close_find();
        show(dlg_new, false);
        show(dlg_slots, false);
        banner_cb(nullptr);
    }
    paint_call();
    update_buttons();
}

static void build_find_dialogs() {
    dlg_find = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_find, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p = mk(dlg_find, 62, 30, 900, 540, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(0x4A4780), 0);
    lv_obj_t *t = label(p, "Partidas de otros ajedreces", &lv_font_montserrat_42, 0xFFFFFF, 0, 22);
    lv_obj_set_width(t, 900);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    find_list = mk(p, 40, 88, 820, 350, 0x000000, 0, 0);
    lv_obj_add_flag(find_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(find_list, LV_DIR_VER);
    button(p, "Volver", 0x4A4780, 40, 454, 260, 66, [](lv_event_t *) { close_find(); open_new_dialog(); });
    button(p, "Escribir la dirección", 0x3F8CE6, 440, 454, 420, 66, open_addr);

    dlg_addr = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 245);
    lv_obj_add_flag(dlg_addr, LV_OBJ_FLAG_CLICKABLE);
    t = label(dlg_addr, "Dirección del otro ajedrez", &lv_font_montserrat_42, 0xFFFFFF, 0, 20);
    addr_lbl = label(dlg_addr, "", &lv_font_montserrat_48, 0xFFD23F, 0, 86);
    addr_msg = label(dlg_addr, "", &lv_font_montserrat_28, 0xB8B4DD, 0, 152);
    for (lv_obj_t *l : {t, addr_lbl, addr_msg}) {
        lv_obj_set_width(l, 1024);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    button(dlg_addr, "Cancelar", 0x4A4780, 24, 20, 180, 60, [](lv_event_t *) { show(dlg_addr, false); }, nullptr, &lv_font_montserrat_28);
    static const char *const KEYS[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", ".", "0", LV_SYMBOL_BACKSPACE, "\n", "Aceptar", ""};
    lv_obj_t *kb = lv_buttonmatrix_create(dlg_addr);
    lv_buttonmatrix_set_map(kb, KEYS);
    lv_obj_set_pos(kb, 252, 196);
    lv_obj_set_size(kb, 520, 396);
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_32, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_bg_color(kb, C(0x3A3680), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, C(0xFFFFFF), LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 16, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(0xFFB300), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(kb, [](lv_event_t *e) {
        lv_obj_t *k = (lv_obj_t *)lv_event_get_target(e);
        uint32_t id = lv_buttonmatrix_get_selected_button(k);
        if (id != LV_BUTTONMATRIX_BUTTON_NONE) addr_key(lv_buttonmatrix_get_button_text(k, id));
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    dlg_call = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_call, LV_OBJ_FLAG_CLICKABLE);
    p = mk(dlg_call, 162, 140, 700, 320, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(0x4A4780), 0);
    call_title = label(p, "", &lv_font_montserrat_42, 0xFFFFFF, 0, 40);
    call_sub = label(p, "", &lv_font_montserrat_28, 0xB8B4DD, 30, 106);
    lv_obj_set_width(call_title, 700);
    lv_obj_set_width(call_sub, 640);
    lv_label_set_long_mode(call_sub, LV_LABEL_LONG_WRAP);
    for (lv_obj_t *l : {call_title, call_sub}) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    call_btn = button(p, "Cancelar", 0x4A4780, 200, 200, 300, 86, on_call_btn);
    for (lv_obj_t *d : {dlg_find, dlg_addr, dlg_call}) lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
}

static void build_net_dialogs() {
    build_find_dialogs();
    dlg_wait = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 215);
    lv_obj_add_flag(dlg_wait, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p = mk(dlg_wait, 62, 50, 900, 500, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(0x4A4780), 0);
    wait_title = label(p, "", &lv_font_montserrat_42, 0xFFFFFF, 0, 26);
    lv_obj_set_width(wait_title, 900);
    lv_obj_set_style_text_align(wait_title, LV_TEXT_ALIGN_CENTER, 0);
    wait_qr = lv_qrcode_create(p);
    lv_qrcode_set_size(wait_qr, 270);
    lv_qrcode_set_quiet_zone(wait_qr, true);
    lv_obj_set_pos(wait_qr, 50, 106);
    wait_msg = label(p, "", &lv_font_montserrat_28, 0xB8B4DD, 360, 104);
    lv_obj_set_width(wait_msg, 510);
    lv_label_set_long_mode(wait_msg, LV_LABEL_LONG_WRAP);
    wait_url = label(p, "", &lv_font_montserrat_42, 0xFFFFFF, 360, 262);
    lv_obj_set_size(wait_url, 510, lv_font_get_line_height(&lv_font_montserrat_42));
    lv_label_set_long_mode(wait_url, LV_LABEL_LONG_DOT);
    wait_ip = label(p, "", &lv_font_montserrat_28, 0xB8B4DD, 360, 324);
    wait_btn = button(p, "Cancelar", 0x4A4780, 300, 404, 300, 70, on_wait_btn);
    lv_obj_add_flag(dlg_wait, LV_OBJ_FLAG_HIDDEN);

    dlg_ask = mk(lv_layer_top(), 0, 0, 1024, 600, 0x0A0820, 0, 160);
    lv_obj_add_flag(dlg_ask, LV_OBJ_FLAG_CLICKABLE);
    p = mk(dlg_ask, 162, 140, 700, 320, 0x2D2A5A, 36);
    lv_obj_set_style_border_width(p, 4, 0);
    lv_obj_set_style_border_color(p, C(0xFFB300), 0);
    ask_title = label(p, "", &lv_font_montserrat_42, 0xFFFFFF, 0, 40);
    ask_sub = label(p, "", &lv_font_montserrat_28, 0xB8B4DD, 0, 112);
    for (lv_obj_t *l : {ask_title, ask_sub}) {
        lv_obj_set_width(l, 700);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    button(p, "No", 0x4A4780, 38, 190, 300, 90, on_ask, nullptr);
    button(p, "¡Vale!", 0x2FB67C, 362, 190, 300, 90, on_ask, (void *)1);
    lv_obj_add_flag(dlg_ask, LV_OBJ_FLAG_HIDDEN);
}

// ── Actualización desde el snapshot ───────────────────────────────────────
static bool is_capture(const Snapshot &before, const Snapshot &after) {
    if (!after.hasLast || after.plies != before.plies + 1) return false;
    int cnt_b = 0, cnt_a = 0;
    for (int i = 0; i < 64; i++) { cnt_b += before.board[i] != 0; cnt_a += after.board[i] != 0; }
    return cnt_a < cnt_b;
}

static void handle_op() {
    switch (snap.lastOp) {
        case 1: show_toast("¡Partida guardada!", 0x7CE0A0); break;
        case 2:
        case 4:  // cargada o reanudada: cerrar el diálogo y no repetir el confeti de una partida ya terminada
            disarm();
            lv_obj_add_flag(dlg_slots, LV_OBJ_FLAG_HIDDEN);
            banner_cb(nullptr);
            banner_shown = game_over();
            update_buttons();
            break;
        case 3: show_toast("Partida borrada", 0xFFD23F); break;
        case -1: show_toast("No se pudo guardar", 0xFF8F8F); break;
        case -2: show_toast("No se pudo cargar", 0xFF8F8F); break;
        case -4: open_new_dialog(); break;   // la interrumpida no era válida: se empieza otra
        case -3: show_toast("No se pudo borrar", 0xFF8F8F); break;
        default: break;
    }
}

static void apply_snapshot() {
    bool first = !have_snap;
    have_snap = true;   // ya: human_turn() y game_over() lo miran (si no, Pista salía desactivada en la primera jugada)
    if (first) {  // recordar la última elección del diálogo (modo, nivel, color, avisos y nombres)
        dlg_level = snap.prefs.level;
        dlg_white = snap.prefs.humanWhite;
        dlg_coach = snap.prefs.coach;
        dlg_adapt = snap.prefs.adaptive;
        dlg_two = snap.prefs.twoPlayer;
        dlg_face = game_face = snap.prefs.faceToFace;
        dlg_clock = snap.prefs.clockMin;
        memcpy(dlg_n1, snap.prefs.name1, NAME_LEN);
        memcpy(dlg_n2, snap.prefs.name2, NAME_LEN);
        paint_dialog();
    }
    const bool loaded = snap.lastOp == 2 || snap.lastOp == 4;
    if (loaded) game_face = dlg_face;
    bool rot_new = snap.twoPlayer && game_face && !snap.net;
    bool mode_changed = first || snap.twoPlayer != s_two || rot_new != s_rot || snap.net != s_net || (snap.net && snap.humanWhite != prev.humanWhite);
    if (mode_changed) {  // las piezas negras cambian de sprite (giradas cara a cara): se recrean
        s_two = snap.twoPlayer;
        s_rot = rot_new;
        s_net = snap.net;
        apply_mode();
        for (int i = 0; i < 64; i++) drop_piece(i, false);
    }
    bool structural_prev = !first && !mode_changed;
    bool animate = structural_prev && snap.plies == prev.plies + 1 && !loaded;
    bool cap = structural_prev && is_capture(prev, snap);
    bool mover_is_human = snap.whiteToMove != snap.humanWhite;  // quien acaba de mover es el contrario del que tiene turno
    bool new_flip = !snap.humanWhite && (!snap.twoPlayer || snap.net);
    if (!s_two) build_avatar(snap.level);
    if (new_flip != flipped || mode_changed) { flipped = new_flip; relayout(); }
    bool same_pos = structural_prev && snap.plies == prev.plies && memcmp(snap.board, prev.board, 64) == 0 &&
                    snap.awaiting == prev.awaiting && snap.level == prev.level && snap.humanWhite == prev.humanWhite &&
                    snap.effLevel == prev.effLevel && snap.status == prev.status && snap.adaptEvent == 0 && !loaded &&
                    snap.resigned == prev.resigned && !strcmp(snap.name1, prev.name1) && !strcmp(snap.name2, prev.name2);
    if (!same_pos) {
        if (s_net) lv_obj_add_flag(dlg_promo, LV_OBJ_FLAG_HIDDEN);   // con la coronación a medias se ha deshecho una jugada
        if (sel >= 0) { unlift(sel); sel = -1; memset(target, 0, sizeof target); }
        sync_pieces(animate);
        if (s_two) {
            rebuild_tray_two();
            update_two_player();
        } else {
            rebuild_tray();
            update_dots();
            update_status(cap && !mover_is_human, cap && mover_is_human);
        }
    }
    if (hint_wait) {
        hint_wait = false;
        if (same_pos && !s_two) show_hint_status();
    }
    paint_squares();
    update_buttons();
    handle_op();
    update_clock_ui();
    if (!lv_obj_has_flag(dlg_slots, LV_OBJ_FLAG_HIDDEN)) refresh_slots();
    if (snap.over) end_effects();
    else {
        if (banner_shown) banner_cb(nullptr);   // se deshizo el final: fuera el cartel
        banner_shown = false;
    }
    offer_resume();
    prev = snap;
    prev.hasHint = false;
}

static void poll_cb(lv_timer_t *) {
    const GuestView g = host->guest();
    const bool guest_moved = !(g == gv);
    if (guest_moved) guest_changed(g);
    const NetView n = host->net();
    bool net_changed = !(n == nv);
    if (net_changed) {
        const NetPhase was = nv.phase;
        nv = n;
        if (nv.phase == NetPhase::OPEN && was != NetPhase::OPEN) wait_show = !(have_snap && snap.net && snap.over);   // con la partida acabada, basta con «Invitar»
        if (nv.linked || nv.phase == NetPhase::OFF) wait_show = false;
    }
    Snapshot s;
    bool fresh = host->poll(s);
    if (fresh && wait_new && s.game == wait_game) fresh = false;   // aún es la partida anterior (la CPU acabó de mover)
    if (fresh) {
        wait_new = false;
        if (nv.online) {   // puede haber llegado entre las dos preguntas, y el cartel del final necesita saber cómo ha acabado
            const NetView m = host->net();
            if (!(m == nv)) { nv = m; net_changed = true; }
        }
        if (!have_snap)
            for (int i = 0; i < 64; i++) drop_piece(i, false);  // partida nueva: vaciar el tablero mostrado
        snap = s;
        apply_snapshot();
    }
    if ((net_changed || guest_moved) && s_net && have_snap) update_two_player();
    if (net_changed) net_paint();
}

void ui_game_create(lv_obj_t *screen, GameHost *h) {
    host = h;
    scr = screen;
    lv_obj_set_style_bg_color(scr, C(0x3A2F78), 0);
    lv_obj_set_style_bg_grad_color(scr, C(0x15122E), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    build_board();
    build_panel();
    build_two_panels();
    build_banner();
    build_new_dialog();
    build_name_dialog();
    build_slots_dialog();
    build_promo_dialog();
    build_resume_dialog();
    build_net_dialogs();
    // Hasta el primer snapshot: Tortuga, blancas, un jugador
    memset(&snap, 0, sizeof snap);
    snap.level = dlg_level;
    snap.humanWhite = true;
    s_two = false;
    apply_mode();
    build_avatar(dlg_level);
    open_new_dialog();
    poll_cb(nullptr);   // ya: si hay partida interrumpida, que no asome antes el diálogo de nueva
    lv_timer_create(poll_cb, 33, nullptr);
    lv_timer_create(clock_tick, 200, nullptr);
}

// ── API de pruebas ────────────────────────────────────────────────────────
void ui_game_debug_tap_square(int s) {
    if (!interactive()) return;
    int8_t pc = snap.board[s];
    bool own = pc != 0 && (pc > 0) == (s_two && !s_net ? snap.whiteToMove : snap.humanWhite);   // en dos jugadores, las del que tiene el turno
    if (sel >= 0 && target[s]) {
        int from = sel;
        bool promo = false;
        for (int i = 0; i < snap.nLegal; i++)
            if (snap.legal[i].from == from && snap.legal[i].to == s && snap.legal[i].promo) promo = true;
        if (promo) { open_promo(from, s); return; }
        send_move(from, s, 0);
        return;
    }
    bool has = false;
    for (int i = 0; i < snap.nLegal; i++) if (snap.legal[i].from == s) has = true;
    if (own && !has && !s_two)
        set_speech(snap.status == ce::ST_CHECK ? "¡Primero salva a tu rey!" : "Esa no se puede mover", Mood::Surprised);
    if (own && has && s != sel) select_square(s); else select_square(-1);
}

void ui_game_debug_open_new_dialog() { open_new_dialog(); }

void ui_game_debug_tap(const char *w) {
    if (!strcmp(w, "undo")) on_undo(nullptr);
    else if (!strcmp(w, "hint")) on_hint(nullptr);
    else if (!strcmp(w, "new")) on_new(nullptr);
    else if (!strcmp(w, "play")) start_game();
    else if (!strcmp(w, "white")) { dlg_white = true; refresh_dialog(); }
    else if (!strcmp(w, "black")) { dlg_white = false; refresh_dialog(); }
    else if (!strncmp(w, "lvl:", 4)) { dlg_level = atoi(w + 4); refresh_dialog(); }
    else if (!strncmp(w, "promo:", 6)) promo_choose(w[6]);
    else if (!strcmp(w, "coach")) { dlg_coach = !dlg_coach; refresh_dialog(); }
    else if (!strcmp(w, "adapt")) { dlg_adapt = !dlg_adapt; refresh_dialog(); }
    else if (!strcmp(w, "confirm")) on_hint(nullptr);
    else if (!strcmp(w, "face")) { dlg_face = !dlg_face; refresh_dialog(); }
    else if (!strcmp(w, "clock")) { on_clock(nullptr); refresh_dialog(); }
    else if (!strcmp(w, "slots")) on_slots_open(nullptr);
    else if (!strncmp(w, "save:", 5)) slot_action(K_SAVE, atoi(w + 5));
    else if (!strncmp(w, "load:", 5)) slot_action(K_LOAD, atoi(w + 5));
    else if (!strncmp(w, "del:", 4)) slot_action(K_DEL, atoi(w + 4));
    else if (!strncmp(w, "mode:", 5)) set_mode(w[5] - '1');
    else if (!strncmp(w, "name:", 5)) { name_sanitize(w[5] == '0' ? dlg_n1 : dlg_n2, w + 7); paint_dialog(); }
    else if (!strncmp(w, "edit:", 5)) open_name_editor(atoi(w + 5));
    else if (!strncmp(w, "key:", 4)) kb_press(w + 4);
    else if (!strncmp(w, "resign:", 7)) resign_action(atoi(w + 7));
    else if (!strcmp(w, "banner")) banner_cb(nullptr);
    else if (!strcmp(w, "back")) on_back(nullptr);
    else if (!strcmp(w, "config")) on_config(nullptr);
    else if (!strcmp(w, "vale") || !strcmp(w, "no")) {
        if (ask_what == ASK_JOIN) host->net_answer(w[0] == 'v'); else host->net_order(w[0] == 'v' ? NetOrder::UNDO_YES : NetOrder::UNDO_NO);
    }
    else if (!strcmp(w, "find")) open_find();
    else if (!strcmp(w, "addr")) open_addr(nullptr);
    else if (!strcmp(w, "invite")) net_invite();
    else if (!strcmp(w, "waitbtn")) on_wait_btn(nullptr);
    else if (!strcmp(w, "resume")) on_resume(nullptr);
    else if (!strcmp(w, "other")) on_resume_other(nullptr);
}
