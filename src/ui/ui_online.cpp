#include "ui_online.h"
#include <stdio.h>
#include <string.h>
#include "ui_config.h"

LV_FONT_DECLARE(lv_font_montserrat_28);
LV_FONT_DECLARE(lv_font_montserrat_32);
LV_FONT_DECLARE(lv_font_montserrat_42);
LV_FONT_DECLARE(lv_font_montserrat_48);

static const lv_font_t *const F28 = &lv_font_montserrat_28, *const F32 = &lv_font_montserrat_32, *const F42 = &lv_font_montserrat_42, *const F48 = &lv_font_montserrat_48;
static const uint32_t BG = 0x15122E, CARD = 0x2D2A5A, CARD2 = 0x221F47, LINE = 0x4A4780, TXT = 0xFFFFFF, MUTED = 0xB8B4DD;
static const uint32_t BLUE = 0x3F8CE6, GREEN = 0x2FB67C, AMBER = 0xFFB300, RED = 0xD9534F, YELLOW = 0xFFD23F;

enum class Page : uint8_t { AUTO, NEW, CODE };   // AUTO: lo que toque según el estado de la conexión
static OnlineHost *host;
static lv_obj_t *root, *body, *title, *who, *toast;
static void (*closed_cb)();
static char guest_name[NAME_LEN];
static Page page;
static uint32_t sig, list_seen, fail_seen, toast_at;
static bool shown_wifi;
static SrvView v;
static SrvList *list;
static char ids[SRV_ROWS][SRV_ID_LEN];   // los de las filas que se ven, para cuando se toquen
static lv_obj_t *rows_box;
static bool show_held;
static SrvNew opt;
static char code_txt[7];
static lv_obj_t *code_lbl;

static lv_color_t C(uint32_t h) { return lv_color_hex(h); }
static lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, uint32_t col, int radius = 26) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, C(col), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
static lv_obj_t *text(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t col, int x, int y, int w = 0, bool center = false) {
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, C(col), 0);
    lv_obj_set_pos(l, x, y);
    if (w) { lv_obj_set_width(l, w); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); }
    if (center) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}
static lv_obj_t *line(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t col, int x, int y, int w) {
    lv_obj_t *l = text(p, t, f, col, x, y, w);
    lv_obj_set_height(l, lv_font_get_line_height(f));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    return l;
}
static lv_obj_t *button(lv_obj_t *p, const char *t, uint32_t col, int x, int y, int w, int h, lv_event_cb_t cb, void *ud = nullptr, const lv_font_t *f = F32) {
    lv_obj_t *b = box(p, x, y, w, h, col, 22);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_translate_y(b, 4, LV_STATE_PRESSED);
    lv_obj_set_style_opa(b, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_center(text(b, t, f, TXT, 0, 0));
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}
static void set_text(lv_obj_t *l, const char *t) { if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t); }
static void show(lv_obj_t *o, bool on) { if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
static void paint();
static char addr[SRV_ADDR_LEN];   // leerla es ir a la flash: solo al rehacer la página
static void redo() { sig = 0; host->address(addr); paint(); }

// ── Textos ────────────────────────────────────────────────────────────────
static const char *why(SrvFail f) {
    switch (f) {
        case SrvFail::NO_ANSWER: return "El servidor no contesta. Mira que la dirección esté bien y que esté encendido.";
        case SrvFail::CERT: return "El servidor contesta, pero no se puede comprobar que sea de fiar: su certificado no es válido.";
        case SrvFail::NOT_OURS: return "En esa dirección hay otra cosa, no un servidor de ajedrez.";
        case SrvFail::OLDER: return "Hay que actualizar este aparato para jugar en ese servidor.";
        case SrvFail::NEWER: return "Ese servidor es de una versión antigua. Hay que actualizarlo.";
        case SrvFail::SETUP: return "El servidor está sin estrenar. Primero hay que entrar en él desde un navegador.";
        case SrvFail::PASSWORD: return "Antes hay que entrar desde un navegador y cambiar la contraseña provisional.";
        case SrvFail::NO_GUESTS: return "Ahora no se admiten invitados";
        case SrvFail::NAME: return "Ese nombre no vale. Cámbialo antes de entrar";
        case SrvFail::EXPIRED: return "El código ha caducado. Pide otro";
        case SrvFail::TAKEN: return "Otra persona ha entrado antes";
        case SrvFail::BUSY: return "Tienes otra partida a medias";
        case SrvFail::MANY: return "Tienes demasiadas partidas a medias";
        case SrvFail::GONE: return "Esa partida ya no está";
        case SrvFail::NO_CODE: return "Ninguna partida espera con ese código";
        case SrvFail::USERS: return "Solo pueden entrar usuarios";
        case SrvFail::SLOW: return "Demasiados intentos. Espera un poco";
        default: return "No ha podido ser. Prueba otra vez";
    }
}
static void say(const char *t) { set_text(toast, t); toast_at = lv_tick_get(); show(lv_obj_get_parent(toast), true); lv_obj_move_foreground(lv_obj_get_parent(toast)); }

// ── Páginas ───────────────────────────────────────────────────────────────
static void go(Page p) { page = p; redo(); }

static bool in_config;   // se ha ido a la configuración desde aquí, y va a volver
static void config_closed() { in_config = false; show(root, true); shown_wifi = ui_config_connected(); host->online(shown_wifi); redo(); }
static void to_config() { in_config = true; show(root, false); host->online(false); }
static void open_server(lv_event_t *) { to_config(); ui_config_open_server(host, config_closed); }
static void open_wifi(lv_event_t *) { to_config(); ui_config_open(config_closed); }

static lv_obj_t *message(const char *t, const char *sub) {
    lv_obj_t *c = box(body, 112, 40, 800, 400, CARD, 36);
    text(c, t, F42, TXT, 40, 44, 720, true);
    text(c, sub, F28, MUTED, 40, 118, 720, true);
    return c;
}

static void paint_gate() {
    lv_obj_t *c = box(body, 40, 20, 460, 440, CARD, 36);
    text(c, "Con mi cuenta", F42, TXT, 20, 30, 420, true);
    text(c, "Este aparato te dará un código. Lo escribes en la web, desde un móvil o un ordenador en el que hayas entrado con tu usuario.", F28, MUTED, 30, 100, 400, true);
    button(c, "Entrar", BLUE, 60, 336, 340, 76, [](lv_event_t *) { host->pair(); });
    c = box(body, 524, 20, 460, 440, CARD, 36);
    text(c, "Como invitado", F42, TXT, 20, 30, 420, true);
    if (!v.guests) { text(c, "Este servidor no admite invitados.", F28, MUTED, 30, 100, 400, true); return; }
    char t[160];
    snprintf(t, sizeof t, "Sin cuenta, solo con un nombre.\n\nLos demás te verán como\n%s", guest_name[0] ? guest_name : "Invitado");
    text(c, t, F28, MUTED, 30, 100, 400, true);
    button(c, "Jugar", GREEN, 60, 336, 340, 76, [](lv_event_t *) { host->enter_guest(guest_name[0] ? guest_name : "Invitado"); });
}

static void url_of(char *out, size_t cap, const char *hash) {
    const SrvAddr &a = v.addr;
    if (a.port == (a.tls ? 443 : 80)) snprintf(out, cap, "http%s://%s/%s", a.tls ? "s" : "", a.host, hash);
    else snprintf(out, cap, "http%s://%s:%u/%s", a.tls ? "s" : "", a.host, a.port, hash);
}

static void paint_pairing() {
    lv_obj_t *c = box(body, 40, 20, 944, 440, CARD, 36);
    char t[160], h[32];
    text(c, "Tu código", F42, TXT, 40, 30);
    text(c, v.code, F48, YELLOW, 40, 92);
    snprintf(t, sizeof t, "Escanea el QR con el móvil, o entra en\n%s\ncon tu usuario y ve a Mi cuenta.\nAquí no se escribe la contraseña.", v.addr.host);
    text(c, t, F28, MUTED, 40, 166, 560);
    button(c, "Cancelar", LINE, 40, 346, 240, 70, [](lv_event_t *) { host->back(); });
    snprintf(h, sizeof h, "#/vincular/%s", v.code);
    url_of(t, sizeof t, h);
    lv_obj_t *q = lv_qrcode_create(c);
    lv_qrcode_set_size(q, 260);
    lv_qrcode_set_quiet_zone(q, true);
    lv_qrcode_update(q, t, strlen(t));
    lv_obj_set_pos(q, 640, 90);
}

static void paint_waiting() {
    char t[64];
    if (v.minutes) snprintf(t, sizeof t, "Con %d minutos cada uno.", v.minutes); else strcpy(t, "Sin reloj.");
    lv_obj_t *c = message("Esperando rival...", "");
    if (v.code[0]) {
        text(c, "Dile este código a tu rival:", F28, MUTED, 40, 118, 720, true);
        text(c, v.code, F48, YELLOW, 40, 168, 720, true);
    } else text(c, "Tu partida ya sale en la lista. En cuanto entre alguien, empezáis.", F28, MUTED, 40, 118, 720, true);
    text(c, t, F28, MUTED, 40, 236, 720, true);
    button(c, "Cancelar", LINE, 250, 296, 300, 76, [](lv_event_t *) { host->back(); });
}

// Dos toques para salir de la cuenta
static bool leaving;
static void on_logout(lv_event_t *e) {
    if (leaving) { leaving = false; host->logout(); return; }
    leaving = true;
    lv_label_set_text(lv_obj_get_child((lv_obj_t *)lv_event_get_current_target(e), 0), "¿Seguro?");
}

static void on_row(lv_event_t *e) {
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    const SrvRow *r = nullptr;
    for (int k = 0; k < list->n; k++) if (!strcmp(list->row[k].id, ids[i])) r = &list->row[k];   // la lista puede haber cambiado
    if (!r) { say(why(SrvFail::GONE)); return; }
    if (r->kind == RowKind::OPEN) host->join(r->id); else if (r->kind == RowKind::MINE || r->see) host->open_game(r->id);
}

static void clock_text(char *out, size_t cap, int min) { if (min) snprintf(out, cap, "%d min", min); else snprintf(out, cap, "sin reloj"); }

// Una fila: quién, qué y qué hacer. Devuelve si se puede tocar
static bool describe(const SrvRow &r, char *a, size_t na, char *b, size_t nb, const char *&act) {
    char ck[16];
    clock_text(ck, sizeof ck, r.min);
    act = "";
    if (r.kind == RowKind::OPEN) {
        snprintf(a, na, "%s", r.a);
        snprintf(b, nb, "%s, %s", r.color == 0 ? "Tú con blancas" : r.color == 1 ? "Tú con negras" : "Color al azar", ck);
        act = "Jugar";
        return true;
    }
    if (r.kind == RowKind::MINE) {
        if (r.waiting) { snprintf(a, na, "Esperando rival"); snprintf(b, nb, "%s%s", r.code ? "Con código, " : "", ck); act = "Abrir"; return true; }
        snprintf(a, na, "Contra %s", r.a);
        if (r.here && r.hold) snprintf(b, nb, "¡Te está esperando!");
        else snprintf(b, nb, "%s, %s", !r.here ? "No está ahora" : r.turn ? "¡Te toca!" : "Le toca", ck);
        act = "Seguir";
        return true;
    }
    snprintf(a, na, "%s - %s", r.a, r.b);
    snprintf(b, nb, "%d jugadas, %s", r.n, ck);
    if (r.see) act = "Mirar";
    return r.see;
}

static void paint_rows() {
    const int32_t at = lv_obj_get_scroll_y(rows_box);
    lv_obj_clean(rows_box);
    static const char *const HEAD[] = {"Mis partidas", "Buscan rival", "En curso", "Suspendidas"};
    int y = 0, held = 0;
    for (int i = 0; i < list->n; i++) held += list->row[i].kind == RowKind::HELD;
    for (int k = 0; k < 4; k++) {
        int n = 0;
        for (int i = 0; i < list->n; i++) n += list->row[i].kind == (RowKind)k;
        if (!n && k != (int)RowKind::OPEN) continue;
        if (k == (int)RowKind::HELD) {   // escondidas hasta que se piden
            char t[40];
            snprintf(t, sizeof t, "%s suspendidas (%d)", show_held ? "Ocultar" : "Mostrar", held);
            button(rows_box, t, CARD2, 0, y, 640, 60, [](lv_event_t *) { show_held = !show_held; paint_rows(); }, nullptr, F28);
            y += 72;
            if (!show_held) continue;
        } else { text(rows_box, HEAD[k], F28, MUTED, 8, y); y += 42; }
        if (!n) {
            lv_obj_t *e = box(rows_box, 0, y, 640, 104, CARD2, 24);
            text(e, "Ahora nadie busca rival.\n¡Crea tú una partida!", F28, MUTED, 10, 18, 620, true);
            y += 116;
            continue;
        }
        for (int i = 0; i < list->n; i++) {
            const SrvRow &r = list->row[i];
            if (r.kind != (RowKind)k) continue;
            char a[64], b[64];
            const char *act;
            const bool can = describe(r, a, sizeof a, b, sizeof b, act);
            lv_obj_t *c = box(rows_box, 0, y, 640, 92, can ? CARD : CARD2, 24);
            line(c, a, F32, TXT, 22, 10, act[0] ? 430 : 590);
            line(c, b, F28, r.kind == RowKind::MINE && r.here && (r.turn || r.hold) ? YELLOW : MUTED, 22, 50, act[0] ? 430 : 590);
            if (can) {
                memcpy(ids[i], r.id, SRV_ID_LEN);
                button(c, act, r.kind == RowKind::OPEN || (r.kind == RowKind::MINE && !r.waiting) ? GREEN : BLUE, 470, 14, 156, 64, on_row, (void *)(intptr_t)i, F28);
            }
            y += 102;
        }
        y += 10;
    }
    lv_obj_scroll_to_y(rows_box, at, LV_ANIM_OFF);
}

static void paint_lobby() {
    leaving = false;
    button(body, "Crear partida", GREEN, 20, 16, 300, 84, [](lv_event_t *) { opt.code = false; go(Page::NEW); });
    button(body, "Con un código", BLUE, 20, 116, 300, 84, [](lv_event_t *) { code_txt[0] = 0; go(Page::CODE); });
    button(body, "Servidor", LINE, 20, 332, 300, 64, open_server, nullptr, F28);
    button(body, "Salir de la cuenta", LINE, 20, 412, 300, 64, on_logout, nullptr, F28);
    rows_box = box(body, 344, 16, 660, 480, BG, 0);
    lv_obj_add_flag(rows_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(rows_box, LV_DIR_VER);
    paint_rows();
}

// ── Crear una ──
struct Choice { const char *t; int v; };
static const Choice COLORS[] = {{"Al azar", 0}, {"Blancas", 1}, {"Negras", 2}}, CLOCKS[] = {{"Sin", 0}, {"3 min", 3}, {"5 min", 5}, {"10 min", 10}, {"15 min", 15}},
                    WATCH[] = {{"Nadie", 0}, {"Usuarios", 1}, {"Todos", 2}}, WHO[] = {{"Todos", 0}, {"Con código", 2}, {"Usuarios", 1}};
static int chosen(int row) { return row == 0 ? opt.color : row == 1 ? opt.minutes : row == 2 ? opt.watch : opt.code ? 2 : opt.users ? 1 : 0; }
static void choose(lv_event_t *e) {
    const int k = (int)(intptr_t)lv_event_get_user_data(e), row = k >> 8, val = k & 255;
    if (row == 0) opt.color = val; else if (row == 1) opt.minutes = val; else if (row == 2) opt.watch = val; else { opt.code = val == 2; opt.users = val == 1; }
    redo();
}
static void choices(int row, int y, const char *label, const Choice *c, int n) {
    text(body, label, F28, MUTED, 40, y + 18);
    const int w = (680 - (n - 1) * 12) / n;
    for (int i = 0; i < n; i++) button(body, c[i].t, chosen(row) == c[i].v ? AMBER : LINE, 304 + i * (w + 12), y, w, 66, choose, (void *)(intptr_t)(row << 8 | c[i].v), F28);
}
static void paint_new() {
    if (v.guest) opt.users = false;
    choices(0, 16, "Juego con", COLORS, 3);
    choices(1, 102, "Reloj", CLOCKS, 5);
    choices(2, 188, "Puede mirar", WATCH, 3);
    choices(3, 274, "Puede jugar", WHO, v.guest ? 2 : 3);
    button(body, "Volver", LINE, 40, 390, 300, 80, [](lv_event_t *) { go(Page::AUTO); });
    button(body, "Crear", GREEN, 684, 390, 300, 80, [](lv_event_t *) { host->create(opt); go(Page::AUTO); });
}

// ── Entrar con un código ──
static void code_key(const char *k) {
    size_t n = strlen(code_txt);
    if (!strcmp(k, LV_SYMBOL_BACKSPACE)) { if (n) code_txt[n - 1] = 0; }
    else if (!strcmp(k, "Jugar")) { if (n == 6) { host->join_code(code_txt); go(Page::AUTO); } return; }
    else if (n < 6) { code_txt[n] = k[0]; code_txt[n + 1] = 0; }
    lv_label_set_text(code_lbl, code_txt);
}
static void paint_code() {
    // Sin las letras y cifras que se confunden: los códigos no las usan
    static const char *const K[] = {"2", "3", "4", "5", "6", "7", "8", "9", "\n", "a", "b", "c", "d", "e", "f", "g", "h", "\n", "j", "k", "m", "n", "p", "q", "r", "s", "\n",
                                    "t", "u", "v", "w", "x", "y", "z", LV_SYMBOL_BACKSPACE, "\n", "Jugar", ""};
    lv_obj_t *f = box(body, 312, 6, 400, 78, 0xF4EFFF, 22);
    code_lbl = text(f, code_txt, F48, CARD, 0, 12, 400, true);
    lv_obj_t *kb = lv_buttonmatrix_create(body);
    lv_buttonmatrix_set_map(kb, K);
    lv_obj_set_pos(kb, 20, 90);
    lv_obj_set_size(kb, 984, 410);
    lv_obj_set_style_text_font(kb, F32, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 14, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(0x3A3680), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, C(TXT), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(AMBER), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(kb, [](lv_event_t *e) {
        lv_obj_t *b = (lv_obj_t *)lv_event_get_target(e);
        const uint32_t id = lv_buttonmatrix_get_selected_button(b);
        if (id != LV_BUTTONMATRIX_BUTTON_NONE) code_key(lv_buttonmatrix_get_button_text(b, id));
    }, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ── Pintar lo que toque ───────────────────────────────────────────────────
static uint32_t mix(uint32_t h, const char *t) { for (; *t; t++) h = (h ^ (uint8_t)*t) * 16777619u; return (h ^ 255) * 16777619u; }

static void paint() {
    if (lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) return;
    v = host->online_view();
    const bool wifi = ui_config_connected();
    if (wifi != shown_wifi) { shown_wifi = wifi; host->online(wifi); v = host->online_view(); }   // al volver el WiFi, se llama otra vez
    if (v.state != SrvState::LOBBY) page = Page::AUTO;
    if (v.failSeq != fail_seen) { fail_seen = v.failSeq; if (v.state != SrvState::FAILED) say(why(v.fail)); }
    if (toast_at && lv_tick_elaps(toast_at) > 4000) { toast_at = 0; show(lv_obj_get_parent(toast), false); }
    const bool news = host->online_list(list_seen, *list);

    set_text(title, page == Page::NEW ? "Partida nueva" : page == Page::CODE ? "Escribe el código" : v.server[0] ? v.server : "Jugar por Internet");
    char t[48] = "";
    if (v.lost) strcpy(t, "Reconectando...");
    else if (v.busy) strcpy(t, "Un momento...");
    else if (v.name[0] && page == Page::AUTO) snprintf(t, sizeof t, v.guest ? "%s (invitado)" : "%s", v.name);
    set_text(who, t);

    uint32_t s = 2166136261u;
    for (int x : {(int)v.state, (int)page, (int)wifi, (int)v.guests, (int)v.guest, v.state == SrvState::FAILED ? (int)v.fail : 0, (int)v.minutes}) s = (s ^ (uint32_t)x) * 16777619u;
    s = mix(mix(s, v.code), addr);
    if (s == sig) {   // sigue la misma página: solo puede cambiar la lista
        if (news && v.state == SrvState::LOBBY && page == Page::AUTO) paint_rows();
        return;
    }
    sig = s;
    lv_obj_clean(body);
    if (!wifi) { button(message("Hace falta el WiFi", "Para jugar por Internet, este aparato tiene que estar conectado."), "Configuración", BLUE, 250, 296, 300, 76, open_wifi); return; }
    if (!addr[0]) { button(message("¿En qué servidor?", "Pide la dirección a quien lo lleva: tu profesor, tu centro o un amigo que haya instalado edu-chess."), "Poner la dirección", BLUE, 200, 296, 400, 76, open_server); return; }
    switch (v.state) {
        case SrvState::OFF:
        case SrvState::CALLING: { lv_obj_t *c = message("Llamando...", addr); button(c, "Servidor", LINE, 250, 296, 300, 76, open_server); break; }
        case SrvState::FAILED: {
            lv_obj_t *c = message("No ha podido ser", why(v.fail));
            button(c, "Servidor", LINE, 60, 296, 320, 76, open_server);
            button(c, "Reintentar", BLUE, 420, 296, 320, 76, [](lv_event_t *) { host->online(true); });
            break;
        }
        case SrvState::GATE: paint_gate(); break;
        case SrvState::PAIRING: paint_pairing(); break;
        case SrvState::WAITING: paint_waiting(); break;
        case SrvState::GAME: break;   // lo enseña ui_game
        case SrvState::LOBBY: if (page == Page::NEW) paint_new(); else if (page == Page::CODE) paint_code(); else paint_lobby(); break;
    }
}

// ── Desde fuera ───────────────────────────────────────────────────────────
static void on_back(lv_event_t *) {
    if (page != Page::AUTO) { go(Page::AUTO); return; }
    if (v.state == SrvState::PAIRING) { host->back(); return; }
    host->online(false);   // si esperaba rival, el servidor la retira al rato
    show(root, false);
    if (closed_cb) closed_cb();
}

void ui_online_create(OnlineHost *h) {
    host = h;
    list = (SrvList *)lv_malloc(sizeof(SrvList));
    list->n = 0;
    root = box(lv_layer_top(), 0, 0, 1024, 600, BG, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    button(root, LV_SYMBOL_LEFT, BLUE, 20, 14, 100, 66, on_back);
    title = line(root, "", F42, TXT, 144, 22, 520);
    who = line(root, "", F28, YELLOW, 680, 32, 324);
    lv_obj_set_style_text_align(who, LV_TEXT_ALIGN_RIGHT, 0);
    body = box(root, 0, 94, 1024, 506, BG, 0);
    lv_obj_t *t = box(root, 112, 516, 800, 70, RED, 22);
    toast = text(t, "", F28, TXT, 10, 19, 780, true);
    show(t, false);
    show(root, false);
    lv_timer_create([](lv_timer_t *) { paint(); }, 200, nullptr);
}

void ui_online_open(const char *name, void (*closed)()) {
    name_sanitize(guest_name, name);
    closed_cb = closed;
    page = Page::AUTO;
    fail_seen = host->online_view().failSeq;
    shown_wifi = ui_config_connected();
    list->n = 0;
    host->online(shown_wifi);
    show(root, true);
    lv_obj_move_foreground(root);
    redo();
}
void ui_online_back_to_list() { page = Page::AUTO; fail_seen = host->online_view().failSeq; show(root, true); lv_obj_move_foreground(root); redo(); }
void ui_online_hide() { show(root, false); }
bool ui_online_visible() { return root && (in_config || !lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)); }

void ui_online_debug(const char *w) {
    if (!strcmp(w, "new")) go(Page::NEW);
    else if (!strcmp(w, "code")) { code_txt[0] = 0; go(Page::CODE); }
    else if (!strncmp(w, "key:", 4)) code_key(w + 4);
}
