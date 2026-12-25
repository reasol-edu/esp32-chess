#include "ui_config.h"
#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include "ip_logic.h"
#include "pin_lock.h"
#include "srv_client.h"
#include "version.h"

LV_FONT_DECLARE(lv_font_montserrat_28);
LV_FONT_DECLARE(lv_font_montserrat_32);
LV_FONT_DECLARE(lv_font_montserrat_42);
LV_FONT_DECLARE(lv_font_montserrat_48);
static const lv_font_t *const F28 = &lv_font_montserrat_28, *const F32 = &lv_font_montserrat_32, *const F42 = &lv_font_montserrat_42, *const F48 = &lv_font_montserrat_48;

static const uint32_t BG = 0x15122E, CARD = 0x2D2A5A, CARD2 = 0x221F47, LINE = 0x4A4780, TXT = 0xFFFFFF, MUTED = 0xB8B4DD;
static const uint32_t BLUE = 0x3F8CE6, GREEN = 0x2FB67C, AMBER = 0xFFB300, RED = 0xD9534F, GOOD = 0x7CE0A0, BAD = 0xFF8F8F;
static const uint32_t PIN_UNLOCK_MS = 3600000, PIN_LOCK_MS = 60000, IDLE_MS = 120000;
static const uint8_t PIN_FAILS = 5;

static ConfigHost *host;
static lv_obj_t *scr, *content, *title_lbl, *modal, *toast_lbl, *game_scr;
static void (*closed_cb)();
static void (*tick_fn)();            // refresco periódico de la página visible
static void (*back_fn)();
static void (*page_fn)();            // página pendiente de mostrar
static PinLock lock_state;

// ── Piezas comunes ────────────────────────────────────────────────────────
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

static lv_obj_t *text(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t col, int x, int y, int w = 0) {
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, C(col), 0);
    lv_obj_set_pos(l, x, y);
    if (w) lv_obj_set_width(l, w);
    return l;
}
static lv_obj_t *line(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t col, int x, int y, int w) {   // una sola línea, con puntos si no cabe
    lv_obj_t *l = text(p, t, f, col, x, y, w);
    lv_obj_set_height(l, lv_font_get_line_height(f));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    return l;
}

static lv_obj_t *button(lv_obj_t *p, const char *t, uint32_t col, int x, int y, int w, int h, lv_event_cb_t cb, void *ud = nullptr) {
    lv_obj_t *b = box(p, x, y, w, h, col, 22);
    lv_obj_set_style_translate_y(b, 4, LV_STATE_PRESSED);
    lv_obj_set_style_opa(b, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = text(b, t, F28, TXT, 0, 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}
static void set_btn(lv_obj_t *b, const char *t) { lv_label_set_text(lv_obj_get_child(b, 0), t); }
static void set_label(lv_obj_t *l, const char *t) { if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t); }   // sin repintar en balde

static void show_modal(int w, int h, const char *title) {
    if (modal) lv_obj_delete_async(modal);
    modal = box(scr, 0, 0, 1024, 600, BG, 0);
    lv_obj_add_flag(modal, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p = box(modal, (1024 - w) / 2, (600 - h) / 2, w, h, CARD, 36);
    lv_obj_set_style_border_width(p, 3, 0);
    lv_obj_set_style_border_color(p, C(LINE), 0);
    lv_obj_t *t = text(p, title, F42, TXT, 20, 24, w - 40);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
}
static lv_obj_t *modal_panel() { return lv_obj_get_child(modal, 0); }
static void close_modal() { if (modal) lv_obj_delete_async(modal); modal = nullptr; }

static lv_timer_t *toast_timer;
static void toast(const char *t, uint32_t col = AMBER) {
    lv_label_set_text(toast_lbl, t);
    lv_obj_set_style_text_color(toast_lbl, C(col), 0);
    if (toast_timer) lv_timer_delete(toast_timer);
    toast_timer = lv_timer_create([](lv_timer_t *) { toast_timer = nullptr; lv_label_set_text(toast_lbl, ""); }, 3500, nullptr);
    lv_timer_set_repeat_count(toast_timer, 1);
}

static void (*confirm_yes)();
static void ask(const char *title, const char *msg, const char *yes, void (*fn)(), uint32_t col = RED) {
    show_modal(760, 400, title);
    lv_obj_t *p = modal_panel();
    lv_obj_t *m = text(p, msg, F28, MUTED, 50, 110, 660);
    lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0);
    confirm_yes = fn;
    button(p, "Cancelar", LINE, 50, 300, 320, 76, [](lv_event_t *) { close_modal(); });
    button(p, yes, col, 390, 300, 320, 76, [](lv_event_t *) { close_modal(); confirm_yes(); });
}

// Cambia de página fuera del evento en curso: el botón que lo pide se borra con la página vieja
static void go(void (*page)()) {
    page_fn = page;
    lv_async_call([](void *) {
        if (!page_fn) return;
        void (*f)() = page_fn;
        page_fn = nullptr;
        tick_fn = nullptr;
        back_fn = nullptr;
        lv_obj_clean(content);
        f();
        if (tick_fn) tick_fn();
    }, nullptr);
}
static void header(const char *title, void (*back)()) { lv_label_set_text(title_lbl, title); back_fn = back; }

static void page_home();
static void page_wifi();
static void page_ip();
static void page_live();
static void page_screen();
static void page_tuning();
static void page_pin();
static void page_reset();
static void page_update();
static void page_about();
static void go_home() { go(page_home); }
static void go_wifi() { go(page_wifi); }

static void leave() {
    pin_relock(lock_state);
    tick_fn = nullptr;
    close_modal();
    lv_screen_load(game_scr);
    closed_cb();
}

// ── Editor de texto con teclado ───────────────────────────────────────────
static const char *const K_LOW[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
                                    "a", "s", "d", "f", "g", "h", "j", "k", "l", "-", "\n", "Mayús", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
                                    "Símbolos", "Espacio", "Aceptar", ""};
static const char *const K_UP[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
                                   "A", "S", "D", "F", "G", "H", "J", "K", "L", "_", "\n", "Mayús", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
                                   "Símbolos", "Espacio", "Aceptar", ""};
static const char *const K_SYM[] = {"!", "\"", "#", "$", "%", "&", "'", "(", ")", "*", "\n", "+", ",", "-", ".", "/", ":", ";", "<", "=", ">", "\n",
                                    "?", "@", "[", "\\", "]", "^", "_", "`", "{", "|", "\n", "}", "~", LV_SYMBOL_BACKSPACE, "\n",
                                    "Letras", "Espacio", "Aceptar", ""};
static const char *const K_NUM[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", ".", "0", LV_SYMBOL_BACKSPACE, "\n", "Aceptar", ""};
static lv_obj_t *ed_ta, *ed_kb, *ed_msg, *ed_eye;
static bool (*ed_accept)(const char *);       // devuelve false para seguir editando (y explica por qué con ed_error)
static void ed_error(const char *t) { lv_label_set_text(ed_msg, t); lv_obj_set_style_text_color(ed_msg, C(BAD), 0); }

static void kb_map(const char *const *m) {
    static lv_buttonmatrix_ctrl_t ctrl[48];
    int n = 0;
    for (int i = 0; m[i][0]; i++) {
        if (m[i][0] == '\n') continue;
        int w = 2;
        if (!strcmp(m[i], "Mayús") || !strcmp(m[i], LV_SYMBOL_BACKSPACE)) w = m == K_NUM ? 2 : 3;
        if (!strcmp(m[i], "Símbolos") || !strcmp(m[i], "Letras")) w = 5;
        if (!strcmp(m[i], "Espacio")) w = 9;
        if (!strcmp(m[i], "Aceptar")) w = 6;
        ctrl[n++] = (lv_buttonmatrix_ctrl_t)(w | (strcmp(m[i], "Aceptar") ? 0 : LV_BUTTONMATRIX_CTRL_CHECKED));
    }
    lv_buttonmatrix_set_map(ed_kb, m);
    lv_buttonmatrix_set_ctrl_map(ed_kb, ctrl);
}

static void kb_key(const char *k) {
    static bool upper;
    if (!k) return;
    if (!strcmp(k, "Mayús")) { upper = lv_buttonmatrix_get_map(ed_kb) != K_UP; kb_map(upper ? K_UP : K_LOW); }
    else if (!strcmp(k, "Símbolos")) kb_map(K_SYM);
    else if (!strcmp(k, "Letras")) kb_map(K_LOW);
    else if (!strcmp(k, LV_SYMBOL_BACKSPACE)) lv_textarea_delete_char(ed_ta);
    else if (!strcmp(k, "Aceptar")) {
        char v[WPASS_LEN];
        lv_strlcpy(v, lv_textarea_get_text(ed_ta), sizeof v);
        if (ed_accept(v)) close_modal();
    } else {
        lv_textarea_add_text(ed_ta, !strcmp(k, "Espacio") ? " " : k);
        if (upper && lv_buttonmatrix_get_map(ed_kb) == K_UP) { upper = false; kb_map(K_LOW); }   // mayúscula para una sola letra
    }
}

static void style_keys(lv_obj_t *kb) {
    lv_obj_set_style_text_font(kb, F32, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(BG), 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_bg_color(kb, C(0x3A3680), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, C(TXT), LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 14, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(GREEN), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(kb, C(AMBER), LV_PART_ITEMS | LV_STATE_PRESSED);
}

static void edit(const char *title, const char *init, const char *help, int maxlen, bool password, bool numeric, bool (*accept)(const char *)) {
    if (modal) lv_obj_delete_async(modal);
    modal = box(scr, 0, 0, 1024, 600, BG, 0);
    lv_obj_add_flag(modal, LV_OBJ_FLAG_CLICKABLE);
    ed_accept = accept;
    button(modal, "Cancelar", LINE, 20, 14, 180, 60, [](lv_event_t *) { close_modal(); });
    line(modal, title, F32, TXT, 224, 26, 780);
    ed_ta = lv_textarea_create(modal);
    lv_obj_set_pos(ed_ta, 112, 90);
    lv_obj_set_size(ed_ta, password ? 700 : 800, 74);
    lv_textarea_set_one_line(ed_ta, true);
    lv_textarea_set_max_length(ed_ta, maxlen);
    lv_textarea_set_password_mode(ed_ta, false);
    lv_textarea_set_password_bullet(ed_ta, "*");
    if (numeric) lv_textarea_set_accepted_chars(ed_ta, "0123456789.");
    lv_textarea_set_text(ed_ta, init);
    lv_textarea_set_password_show_time(ed_ta, 1000);
    if (password) lv_textarea_set_password_mode(ed_ta, true);
    lv_obj_set_style_text_font(ed_ta, F32, 0);
    lv_obj_set_style_bg_color(ed_ta, C(0xF4EFFF), 0);
    lv_obj_set_style_text_color(ed_ta, C(CARD), 0);
    lv_obj_set_style_radius(ed_ta, 20, 0);
    lv_obj_set_style_border_width(ed_ta, 4, 0);
    lv_obj_set_style_border_color(ed_ta, C(AMBER), 0);
    if (password)
        ed_eye = button(modal, LV_SYMBOL_EYE_OPEN, BLUE, 826, 90, 86, 74, [](lv_event_t *) {
            bool hidden = !lv_textarea_get_password_mode(ed_ta);
            lv_textarea_set_password_mode(ed_ta, hidden);
            set_btn(ed_eye, hidden ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
        });
    ed_msg = line(modal, help, F28, MUTED, 112, 172, 800);
    ed_kb = lv_buttonmatrix_create(modal);
    if (numeric) { lv_obj_set_pos(ed_kb, 312, 214); lv_obj_set_size(ed_kb, 400, 380); }
    else { lv_obj_set_pos(ed_kb, 0, 214); lv_obj_set_size(ed_kb, 1024, 386); }
    style_keys(ed_kb);
    kb_map(numeric ? K_NUM : K_LOW);
    lv_obj_add_event_cb(ed_kb, [](lv_event_t *) {
        uint32_t id = lv_buttonmatrix_get_selected_button(ed_kb);
        if (id != LV_BUTTONMATRIX_BUTTON_NONE) kb_key(lv_buttonmatrix_get_button_text(ed_kb, id));
    }, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ── Teclado del PIN ───────────────────────────────────────────────────────
static const char *const K_PIN[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", "Salir", "0", LV_SYMBOL_BACKSPACE, ""};
static char pin_buf[5], pin_new[5];
static lv_obj_t *pin_title, *pin_msg, *pin_dot[4];
static void (*pin_ok)(), (*pin_cancel)();
enum { PIN_CHECK, PIN_FIRST, PIN_REPEAT };
static int pin_mode;
static const char *pin_what;         // "PIN", o "código" para el de la página web, que se elige con el mismo teclado
static char (Settings::*pin_field)[5];

static void pin_paint() {
    for (int i = 0; i < 4; i++) lv_obj_set_style_bg_color(pin_dot[i], C(pin_buf[i] ? AMBER : LINE), 0);
}
static void pin_say(const char *t, uint32_t col = MUTED) { set_label(pin_msg, t); lv_obj_set_style_text_color(pin_msg, C(col), 0); }
static void pin_clear() { memset(pin_buf, 0, sizeof pin_buf); pin_paint(); }
static bool pin_wait_msg() {
    uint32_t ms = pin_lock_left_ms(lock_state, lv_tick_get());
    if (!ms) return false;
    char b[64];
    unsigned s = (ms + 999) / 1000;
    snprintf(b, sizeof b, s > 90 ? "Demasiados fallos. Espera %u min" : "Demasiados fallos. Espera %u s", s > 90 ? (s + 59) / 60 : s);
    pin_say(b, BAD);
    return true;
}

static void pin_done() {
    if (pin_mode == PIN_CHECK) {
        Settings s = host->settings();
        PinResult r = pin_try(lock_state, pin_buf, s.pin, lv_tick_get(), PIN_UNLOCK_MS, PIN_FAILS, PIN_LOCK_MS);
        pin_clear();
        if (r == PIN_OK) { close_modal(); pin_ok(); }
        else if (r == PIN_BAD) pin_say("Ese no es. Inténtalo otra vez", BAD);
        else pin_wait_msg();
    } else if (pin_mode == PIN_FIRST) {
        strcpy(pin_new, pin_buf);
        pin_mode = PIN_REPEAT;
        pin_clear();
        lv_label_set_text_fmt(pin_title, "Repite el %s", pin_what);
        pin_say("Para comprobar que está bien");
    } else if (strcmp(pin_new, pin_buf)) {
        pin_mode = PIN_FIRST;
        pin_clear();
        lv_label_set_text_fmt(pin_title, "%s nuevo", pin_what);
        pin_say("No coincidían. Empieza otra vez", BAD);
    } else {
        Settings s = host->settings();
        strcpy(s.*pin_field, pin_new);
        host->apply(s);
        pin_clear();
        close_modal();
        pin_ok();
    }
}

static void pin_key(const char *k) {
    if (!strcmp(k, "Salir")) { pin_clear(); close_modal(); if (pin_cancel) pin_cancel(); return; }
    size_t n = strlen(pin_buf);
    if (!strcmp(k, LV_SYMBOL_BACKSPACE)) { if (n) pin_buf[n - 1] = 0; pin_paint(); return; }
    if (pin_mode == PIN_CHECK && pin_wait_msg()) return;
    if (n < 4) { pin_buf[n] = k[0]; pin_paint(); }
    if (n == 3) pin_done();
}

static void pin_pad(int mode, const char *title, const char *msg, void (*ok)(), void (*cancel)()) {
    pin_what = "PIN";
    pin_field = &Settings::pin;
    show_modal(620, 590, title);
    lv_obj_t *p = modal_panel();
    pin_title = lv_obj_get_child(p, 0);
    pin_mode = mode;
    pin_ok = ok;
    pin_cancel = cancel;
    for (int i = 0; i < 4; i++) pin_dot[i] = box(p, 214 + i * 54, 92, 30, 30, LINE, LV_RADIUS_CIRCLE);
    pin_msg = text(p, msg, F28, MUTED, 20, 136, 580);
    lv_obj_set_style_text_align(pin_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *kb = lv_buttonmatrix_create(p);
    lv_buttonmatrix_set_map(kb, K_PIN);
    lv_obj_set_pos(kb, 60, 180);
    lv_obj_set_size(kb, 500, 392);
    style_keys(kb);
    lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(kb, [](lv_event_t *e) {
        lv_obj_t *k = (lv_obj_t *)lv_event_get_target(e);
        uint32_t id = lv_buttonmatrix_get_selected_button(k);
        if (id != LV_BUTTONMATRIX_BUTTON_NONE) pin_key(lv_buttonmatrix_get_button_text(k, id));
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    pin_clear();
    if (mode == PIN_CHECK) pin_wait_msg();
}
static void with_pin(const char *why, void (*ok)()) {   // pide el PIN aunque ya se haya entrado (si no hay, sigue)
    if (pin_required(host->settings().pin)) pin_pad(PIN_CHECK, "Escribe el PIN", why, ok, nullptr);
    else ok();
}

// ── Inicio: tarjetas ──────────────────────────────────────────────────────
static const char *net_text(const NetStatus &n, const Settings &s) {
    switch (n.state) {
        case NetState::OFF: return s.wifiOn ? "Encendiendo..." : "Apagado";
        case NetState::STARTING: return "Encendiendo...";
        case NetState::IDLE: return "Sin red elegida";
        case NetState::CONNECTING: return "Conectando...";
        case NetState::CONNECTED: return s.ssid;
        case NetState::NO_RADIO: return "El WiFi no responde";
        default: return n.fail == NetFail::PASSWORD ? "Contraseña incorrecta" : n.fail == NetFail::NOT_FOUND ? "No se encuentra la red" : "Sin conexión";
    }
}

static const char *live_text(const Settings &s, const NetStatus &n, const WebStatus &w) {
    static char b[32];
    if (!s.webOn && !s.playOn) return "Apagado";
    if (n.state != NetState::CONNECTED) return "Necesita el WiFi";
    if (!s.webOn) return "Se puede jugar";
    if (!w.viewers) return "Nadie mirando";
    snprintf(b, sizeof b, w.viewers == 1 ? "1 mirando" : "%d mirando", w.viewers);
    return b;
}

static const char *upd_text(const UpdStatus &u) {
    static char b[40];
    switch (u.state) {
        case UpdState::CHECKING: return "Buscando...";
        case UpdState::DOWNLOADING: case UpdState::WRITING: case UpdState::DONE: return "Instalando...";
        default: break;
    }
    if (!u.newest[0]) return u.state == UpdState::READY ? "Al día" : "Buscar versiones";
    snprintf(b, sizeof b, "Nueva: %s", u.newest);
    return b;
}

static lv_obj_t *home_wifi, *home_live, *home_upd;
static lv_obj_t *home_card(int i, const char *icon, uint32_t col, const char *title, const char *sub, void (*page)()) {
    lv_obj_t *c = box(content, 20 + (i % 3) * 332, 10 + (i / 3) * 164, 320, 152, CARD, 30);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, C(LINE), 0);
    lv_obj_set_style_bg_color(c, C(0x3A3680), LV_STATE_PRESSED);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *ic = text(c, icon, F48, col, 14, 22, 64);
    lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);
    text(c, title, F32, TXT, 92, 28);
    lv_obj_t *s = line(c, sub, F28, MUTED, 24, 98, 280);
    lv_obj_add_event_cb(c, [](lv_event_t *e) { go((void (*)())lv_event_get_user_data(e)); }, LV_EVENT_CLICKED, (void *)page);
    return s;
}

static void page_home() {
    header("Configuración", leave);
    Settings s = host->settings();
    home_wifi = home_card(0, LV_SYMBOL_WIFI, BLUE, "WiFi", "", page_wifi);
    home_live = home_card(1, LV_SYMBOL_EYE_OPEN, GREEN, "En red", "", page_live);
    char b[40];
    snprintf(b, sizeof b, s.flip ? "Al %d %%, girada" : "Brillo al %d %%", s.bright);
    home_card(2, LV_SYMBOL_IMAGE, 0xFF8F5E, "Pantalla", b, page_screen);
    home_card(3, LV_SYMBOL_CHARGE, AMBER, "Dificultad", s.tuning == Tuning() ? "La de fábrica" : "Ajustada", page_tuning);
    home_card(4, LV_SYMBOL_EYE_CLOSE, 0xF27FB2, "PIN", s.pin[0] ? "Activado" : "Desactivado", page_pin);
    home_upd = home_card(5, LV_SYMBOL_DOWNLOAD, 0x3CC8C8, "Versiones", "", page_update);
    home_card(6, LV_SYMBOL_TRASH, RED, "Restablecer", "Valores de fábrica", page_reset);
    home_card(7, LV_SYMBOL_LIST, 0xB07CE0, "Acerca de", "Versión " APP_VERSION, page_about);
    tick_fn = [] {
        Settings c = host->settings();
        NetStatus n = host->net_status();
        set_label(home_wifi, net_text(n, c));
        set_label(home_live, live_text(c, n, host->web_status()));
        UpdStatus u = host->upd_status();
        set_label(home_upd, upd_text(u));
        lv_obj_set_style_text_color(home_upd, C(u.newest[0] ? AMBER : MUTED), 0);
    };
}

// ── WiFi ──────────────────────────────────────────────────────────────────
static lv_obj_t *w_state, *w_info, *w_list, *w_scan, *w_sw, *w_host, *w_ip, *w_forget;
static NetAp aps[NET_MAX_APS];
static int n_aps;
static uint32_t scan_seq;
static bool scan_wait;               // se pidió buscar y aún no ha terminado
static char pend_ssid[SSID_LEN];

static void join(const char *ssid, const char *pass) {
    Settings s = host->settings();
    if (strcmp(s.ssid, ssid)) s.ipManual = false;   // la IP a mano era de la otra red
    lv_strlcpy(s.ssid, ssid, sizeof s.ssid);
    lv_strlcpy(s.pass, pass, sizeof s.pass);
    host->apply(s);
}
static bool accept_pass(const char *v) {
    static const char *const WHY[] = {"", "Son al menos 8 caracteres", "Son como mucho 63 caracteres", "Tiene caracteres que no valen"};
    int e = wifi_pass_check(v);
    if (e) { ed_error(WHY[e]); return false; }
    join(pend_ssid, v);
    return true;
}
static void on_ap(lv_event_t *e) {
    const NetAp &a = aps[(intptr_t)lv_event_get_user_data(e)];
    Settings s = host->settings();
    bool same = !strcmp(a.ssid, s.ssid);
    if (same && host->net_status().state == NetState::CONNECTED) { toast("Ya estás en esa red", GOOD); return; }
    lv_strlcpy(pend_ssid, a.ssid, sizeof pend_ssid);
    if (!a.secure) { join(a.ssid, ""); return; }
    char t[64];
    snprintf(t, sizeof t, "Contraseña de %s", a.ssid);
    edit(t, same ? s.pass : "", "La del WiFi de casa o del cole", 63, true, false, accept_pass);
}

static void list_msg(const char *t) {
    lv_obj_clean(w_list);
    lv_obj_t *l = text(w_list, t, F28, MUTED, 0, 20, 540);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}
static void fill_list() {
    if (!n_aps) { list_msg("No se ha encontrado ninguna red"); return; }
    lv_obj_clean(w_list);
    Settings s = host->settings();
    for (int i = 0; i < n_aps; i++) {
        bool mine = !strcmp(aps[i].ssid, s.ssid);
        lv_obj_t *r = box(w_list, 0, i * 74, 540, 66, CARD, 18);
        lv_obj_set_style_bg_color(r, C(0x3A3680), LV_STATE_PRESSED);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        line(r, aps[i].ssid, F28, mine ? GOOD : TXT, 18, 16, aps[i].secure ? 400 : 280);
        if (!aps[i].secure) text(r, "Abierta", F28, AMBER, 312, 16);
        int bars = aps[i].rssi >= -55 ? 4 : aps[i].rssi >= -67 ? 3 : aps[i].rssi >= -75 ? 2 : 1;
        for (int b = 0; b < 4; b++) box(r, 440 + b * 20, 44 - b * 8, 13, 8 + b * 8, b < bars ? (bars > 1 ? GREEN : AMBER) : LINE, 3);
        lv_obj_add_event_cb(r, on_ap, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}
static void start_scan() {
    scan_wait = true;
    scan_seq = host->net_status().scanSeq;
    host->net_scan();
    list_msg("Buscando redes...");
}

static bool accept_host(const char *v) {
    Settings s = host->settings();
    host_sanitize(s.host, v);
    host->apply(s);
    char b[64];
    snprintf(b, sizeof b, "Ahora se llama %s.local", s.host);
    toast(b, GOOD);
    return true;
}

static void enable(lv_obj_t *o, bool on) { if (on == lv_obj_has_state(o, LV_STATE_DISABLED)) { if (on) lv_obj_remove_state(o, LV_STATE_DISABLED); else lv_obj_add_state(o, LV_STATE_DISABLED); } }

static void tick_wifi() {
    Settings s = host->settings();
    NetStatus n = host->net_status();
    set_label(w_state, net_text(n, s));
    lv_obj_set_style_text_color(w_state, C(n.state == NetState::CONNECTED ? GOOD : n.state == NetState::FAILED || n.state == NetState::NO_RADIO ? BAD : TXT), 0);
    char b[160], ip[16];
    if (n.state == NetState::CONNECTED) {
        ip_text(n.ip, ip);
        snprintf(b, sizeof b, "%s.local\nIP: %s\nSeñal %s", s.host, ip, n.rssi >= -55 ? "excelente" : n.rssi >= -67 ? "buena" : n.rssi >= -75 ? "justa" : "débil");
    } else if (n.state == NetState::CONNECTING || n.state == NetState::FAILED) {
        snprintf(b, sizeof b, "Red: %s\n%s", s.ssid, n.state == NetState::FAILED ? (n.fail == NetFail::PASSWORD ? "Toca la red para escribirla otra vez" : "Se probará de nuevo sola") : "Puede tardar unos segundos");
    } else snprintf(b, sizeof b, "%s", s.wifiOn ? "Toca una red de la lista para conectarte" : "El juego funciona igual sin WiFi");
    set_label(w_info, b);
    set_btn(w_host, s.host);
    enable(w_ip, s.wifiOn && s.ssid[0]);
    enable(w_forget, s.ssid[0]);
    bool can = s.wifiOn && n.state != NetState::STARTING && n.state != NetState::OFF && n.state != NetState::NO_RADIO;
    enable(w_scan, can && !scan_wait);
    static bool was_ready;
    if (can && !was_ready && !scan_wait && n.state == NetState::IDLE) start_scan();   // recién encendido y sin red: lo que toca es buscar
    was_ready = can;
    if (!s.wifiOn) scan_wait = false;
    if (scan_wait && n.scanSeq != scan_seq) {
        scan_wait = false;
        n_aps = host->net_aps(aps, NET_MAX_APS);
        fill_list();
    }
}

static bool draft_new = true;        // al volver a entrar en Dirección IP se parte de lo guardado
static void page_wifi() {
    header("WiFi", go_home);
    draft_new = true;
    Settings s = host->settings();
    lv_obj_t *l = box(content, 20, 16, 412, 470, CARD, 30);
    text(l, "Usar WiFi", F32, TXT, 24, 24);
    w_sw = lv_switch_create(l);
    lv_obj_set_pos(w_sw, 292, 18);
    lv_obj_set_size(w_sw, 96, 50);
    lv_obj_set_style_bg_color(w_sw, C(LINE), 0);
    lv_obj_set_style_bg_color(w_sw, C(GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (s.wifiOn) lv_obj_add_state(w_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(w_sw, [](lv_event_t *) {
        Settings c = host->settings();
        c.wifiOn = lv_obj_has_state(w_sw, LV_STATE_CHECKED);
        host->apply(c);
        list_msg(c.wifiOn ? "Encendiendo el WiFi..." : "El WiFi está apagado");
        tick_wifi();
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    w_state = line(l, "", F32, TXT, 24, 88, 364);
    w_info = text(l, "", F28, MUTED, 24, 132, 372);
    text(l, "Nombre en la red", F28, MUTED, 24, 250);
    w_host = button(l, "", BLUE, 24, 290, 364, 62, [](lv_event_t *) {
        edit("Nombre en la red", host->settings().host, "Letras, cifras y guiones, sin espacios", HOST_LEN - 1, false, false, accept_host);
    });
    lv_obj_t *hl = lv_obj_get_child(w_host, 0);   // un nombre largo se recorta con puntos
    lv_obj_set_size(hl, 340, lv_font_get_line_height(F28));
    lv_label_set_long_mode(hl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(hl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(hl);
    w_ip = button(l, "Dirección IP", LINE, 24, 384, 190, 62, [](lv_event_t *) { go(page_ip); });
    w_forget = button(l, "Olvidar", LINE, 226, 384, 162, 62, [](lv_event_t *) {
        ask("¿Olvidar la red?", "Se desconectará y habrá que volver a escribir la contraseña.", "Olvidar", [] {
            Settings c = host->settings();
            c.ssid[0] = c.pass[0] = 0;
            c.ipManual = false;
            host->apply(c);
        });
    });
    w_scan = button(content, "Buscar redes", BLUE, 452, 16, 552, 62, [](lv_event_t *) { start_scan(); });
    w_list = box(content, 452, 90, 552, 396, BG, 0);
    lv_obj_add_flag(w_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(w_list, LV_DIR_VER);
    NetStatus n = host->net_status();
    scan_wait = false;
    if (!s.wifiOn) list_msg("El WiFi está apagado");
    else if (n.state != NetState::STARTING && n.state != NetState::OFF && n.state != NetState::NO_RADIO) start_scan();
    else list_msg("Encendiendo el WiFi...");
    tick_fn = tick_wifi;
}

// ── Dirección IP: se edita un borrador y nada cambia hasta «Aplicar» ──────
static Settings draft;
static int ip_field;
static uint32_t *ip_ptr(int i) { return i == 0 ? &draft.ip : i == 1 ? &draft.mask : i == 2 ? &draft.gw : &draft.dns; }
static bool accept_ip(const char *v) {
    uint32_t x;
    if (!ip_parse(v, x)) { ed_error("Son cuatro números de 0 a 255 con puntos"); return false; }
    *ip_ptr(ip_field) = x;
    go(page_ip);
    return true;
}
static void apply_ip(lv_event_t *) {
    if (draft.ipManual) {
        char t[4][16];
        for (int i = 0; i < 4; i++) ip_text(*ip_ptr(i), t[i]);
        const char *why = nullptr;
        switch (ip_check(t[0], t[1], t[2], t[3])) {
            case IpError::IP: why = "Esa IP no vale para esa máscara"; break;
            case IpError::MASK: why = "La máscara no es válida"; break;
            case IpError::GATEWAY: why = "La puerta de enlace no es válida"; break;
            case IpError::GATEWAY_SUBNET: why = "La puerta de enlace es de otra red"; break;
            case IpError::DNS: why = "El DNS no es válido"; break;
            default: break;
        }
        if (why) { toast(why, BAD); return; }
    }
    Settings s = host->settings();
    s.ipManual = draft.ipManual; s.ip = draft.ip; s.mask = draft.mask; s.gw = draft.gw; s.dns = draft.dns;
    host->apply(s);
    go_wifi();
}
static void page_ip() {
    header("Dirección IP", go_wifi);
    if (draft_new) { draft = host->settings(); draft_new = false; }
    lv_obj_t *c = box(content, 20, 16, 984, 470, CARD, 30);
    button(c, "Automática", draft.ipManual ? LINE : AMBER, 24, 20, 456, 66, [](lv_event_t *) { draft.ipManual = false; go(page_ip); });
    button(c, "A mano", draft.ipManual ? AMBER : LINE, 504, 20, 456, 66, [](lv_event_t *) {
        draft.ipManual = true;
        NetStatus n = host->net_status();   // la primera vez se parte de lo que ha dado la red
        if (!draft.ip && n.state == NetState::CONNECTED) { draft.ip = n.ip; draft.mask = n.mask; draft.gw = n.gw; draft.dns = n.dns; }
        go(page_ip);
    });
    if (draft.ipManual) {
        static const char *const NAME[] = {"Dirección IP", "Máscara de red", "Puerta de enlace", "DNS"};
        for (int i = 0; i < 4; i++) {
            char b[16];
            ip_text(*ip_ptr(i), b);
            text(c, NAME[i], F28, TXT, 40, 118 + i * 66);
            button(c, *ip_ptr(i) ? b : "Tocar para escribir", BLUE, 504, 104 + i * 66, 456, 58, [](lv_event_t *e) {
                ip_field = (int)(intptr_t)lv_event_get_user_data(e);
                char v[16] = "";
                if (*ip_ptr(ip_field)) ip_text(*ip_ptr(ip_field), v);
                edit(NAME[ip_field], v, "Por ejemplo: 192.168.1.50", 15, false, true, accept_ip);
            }, (void *)(intptr_t)i);
        }
    } else text(c, "La red asigna la dirección sola. Es lo normal: cámbialo solo si quien lleva la red te da los datos.", F28, MUTED, 40, 130, 900);
    button(c, "Aplicar", GREEN, 504, 380, 456, 70, [](lv_event_t *e) { apply_ip(e); });
}

// ── En red: seguir la partida desde un navegador, o jugarla ──────────────────────
static lv_obj_t *l_sw, *l_play, *l_state, *l_url, *l_ip, *l_qr, *l_hint, *l_wifi;
static uint32_t qr_ip;

static void tick_live() {
    Settings s = host->settings();
    NetStatus n = host->net_status();
    WebStatus w = host->web_status();
    bool want = s.webOn || s.playOn, on = want && n.state == NetState::CONNECTED;
    set_label(l_state, live_text(s, n, w));
    lv_obj_set_style_text_color(l_state, C(on && w.viewers ? GOOD : want && !on ? AMBER : MUTED), 0);
    if (on) {
        char ip[16], b[64];
        ip_text(n.ip, ip);
        snprintf(b, sizeof b, "%s.local", s.host);
        set_label(l_url, b);
        snprintf(b, sizeof b, "o bien  %s", ip);
        set_label(l_ip, b);
        if (qr_ip != n.ip) {   // con la IP: hay móviles que no entienden los nombres .local
            qr_ip = n.ip;
            snprintf(b, sizeof b, "http://%s/", ip);
            lv_qrcode_update(l_qr, b, strlen(b));
        }
    }
    lv_obj_t *const SHOW[] = {l_url, l_ip, l_qr};
    for (lv_obj_t *o : SHOW) if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    bool need = want && !on;
    if (need) lv_obj_remove_flag(l_wifi, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(l_wifi, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_y(l_hint, on ? 336 : need ? 280 : 170);
    set_label(l_hint, on ? (s.webOn ? "Escanea el QR con un móvil que esté en el mismo WiFi, o escribe la dirección en su navegador."
                                      : "Para jugar, empieza una partida En red. Tu rival entra por esta dirección.")
                         : need ? net_text(n, s) : "Para un móvil, una tableta o un ordenador del mismo WiFi.\n\nMirar: seguir la partida.\nJugar: que alguien juegue contra quien está aquí.");
}

static void page_live() {
    header("En red", go_home);
    Settings s = host->settings();
    lv_obj_t *l = box(content, 20, 16, 412, 470, CARD, 30);
    text(l, "Mirar", F32, TXT, 24, 24);
    text(l, "Jugar", F32, TXT, 24, 84);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *w = lv_switch_create(l);
        (i ? l_play : l_sw) = w;
        lv_obj_set_pos(w, 304, 20 + i * 60);
        lv_obj_set_size(w, 90, 48);
        lv_obj_set_style_bg_color(w, C(LINE), 0);
        lv_obj_set_style_bg_color(w, C(GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (i ? s.playOn : s.webOn) lv_obj_add_state(w, LV_STATE_CHECKED);
        lv_obj_add_event_cb(w, [](lv_event_t *) {
            Settings c = host->settings();
            c.webOn = lv_obj_has_state(l_sw, LV_STATE_CHECKED);
            c.playOn = lv_obj_has_state(l_play, LV_STATE_CHECKED);
            host->apply(c);
            tick_live();
        }, LV_EVENT_VALUE_CHANGED, nullptr);
    }
    l_state = line(l, "", F28, MUTED, 24, 140, 364);
    bool code = s.webCode[0];
    text(l, code ? "Código para mirar" : "Sin código", F28, TXT, 24, 200);
    if (code) text(l, s.webCode, F48, AMBER, 24, 242);
    else text(l, "Puede mirar cualquiera que esté en el mismo WiFi", F28, MUTED, 24, 238, 364);
    lv_event_cb_t set = [](lv_event_t *) {
        pin_pad(PIN_FIRST, "Código nuevo", "Elige 4 cifras", [] { toast("Código guardado", GOOD); go(page_live); }, nullptr);
        pin_what = "código";
        pin_field = &Settings::webCode;
    };
    if (code) {
        button(l, "Cambiar", BLUE, 24, 376, 176, 70, set);
        button(l, "Quitar", LINE, 212, 376, 176, 70, [](lv_event_t *) {
            Settings c = host->settings();
            c.webCode[0] = 0;
            host->apply(c);
            go(page_live);
        });
    } else button(l, "Poner un código", BLUE, 24, 376, 364, 70, set);

    lv_obj_t *r = box(content, 452, 16, 552, 470, CARD, 30);
    l_qr = lv_qrcode_create(r);
    lv_qrcode_set_size(l_qr, 190);
    lv_qrcode_set_quiet_zone(l_qr, true);
    lv_obj_set_pos(l_qr, 181, 24);
    qr_ip = 0;
    l_url = text(r, "", F42, TXT, 16, 226, 520);
    lv_obj_set_height(l_url, lv_font_get_line_height(F42));
    lv_label_set_long_mode(l_url, LV_LABEL_LONG_DOT);
    l_ip = text(r, "", F28, MUTED, 16, 284, 520);
    l_hint = text(r, "", F28, MUTED, 30, 336, 492);
    for (lv_obj_t *o : {l_url, l_ip, l_hint}) lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    l_wifi = button(r, "Ir a WiFi", BLUE, 146, 180, 260, 76, [](lv_event_t *) { go_wifi(); });
    tick_fn = tick_live;
}

// ── Pantalla: brillo y giro ───────────────────────────────────────────────
static lv_obj_t *s_bar, *s_pct, *s_flip;
static void page_screen() {
    header("Pantalla", go_home);
    Settings s = host->settings();
    lv_obj_t *c = box(content, 20, 16, 984, 226, CARD, 30);
    text(c, "Brillo", F42, TXT, 30, 28);
    s_pct = text(c, "", F42, AMBER, 754, 28, 200);
    lv_label_set_text_fmt(s_pct, "%d %%", s.bright);
    lv_obj_set_style_text_align(s_pct, LV_TEXT_ALIGN_RIGHT, 0);
    s_bar = lv_slider_create(c);
    lv_obj_set_pos(s_bar, 60, 136);
    lv_obj_set_size(s_bar, 864, 32);
    lv_obj_set_ext_click_area(s_bar, 24);
    lv_slider_set_range(s_bar, BRIGHT_MIN, 100);
    lv_slider_set_value(s_bar, s.bright, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_bar, C(LINE), 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_bar, C(AMBER), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_bar, C(TXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_bar, 14, LV_PART_KNOB);
    lv_obj_add_event_cb(s_bar, [](lv_event_t *) {   // se ve al momento, pero se guarda al soltar: la flash no está para cada paso
        const int v = lv_slider_get_value(s_bar);
        host->preview_bright(v);
        lv_label_set_text_fmt(s_pct, "%d %%", v);
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_event_cb_t keep = [](lv_event_t *) {
        Settings x = host->settings();
        x.bright = (uint8_t)lv_slider_get_value(s_bar);
        host->apply(x);
    };
    lv_obj_add_event_cb(s_bar, keep, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(s_bar, keep, LV_EVENT_PRESS_LOST, nullptr);

    c = box(content, 20, 258, 984, 228, CARD, 30);
    text(c, "Girar la imagen", F42, TXT, 30, 28);
    text(c, "Le da media vuelta. Sirve para poner el aparato del revés, por ejemplo si el cable estorba.", F28, MUTED, 30, 96, 740);
    s_flip = lv_switch_create(c);
    lv_obj_set_pos(s_flip, 838, 84);
    lv_obj_set_size(s_flip, 116, 60);
    lv_obj_set_style_bg_color(s_flip, C(LINE), 0);
    lv_obj_set_style_bg_color(s_flip, C(GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (s.flip) lv_obj_add_state(s_flip, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_flip, [](lv_event_t *) {
        Settings x = host->settings();
        x.flip = lv_obj_has_state(s_flip, LV_STATE_CHECKED);
        host->apply(x);
    }, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ── Dificultad: límites de los niveles altos ──────────────────────────────
enum { T_TIME, T_DEPTH, T_RANDOM, T_ROWS };
static const uint16_t STEP_TIME[] = {3, 5, 8, 10, 20, 30, 50, 80, 100, 150, 200, 300, 450, TUNE_MAX_TIME};
static const uint16_t STEP_DEPTH[] = {1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 15, TUNE_MAX_DEPTH};
static const uint16_t STEP_RANDOM[] = {0, 3, 5, 10, 15, 20, 30, TUNE_MAX_RANDOM};
static const struct { const uint16_t *v; int n; } STEPS[T_ROWS] = {{STEP_TIME, sizeof STEP_TIME / 2}, {STEP_DEPTH, sizeof STEP_DEPTH / 2}, {STEP_RANDOM, sizeof STEP_RANDOM / 2}};
static lv_obj_t *t_val[T_ROWS][TUNE_COUNT], *t_btn[T_ROWS][TUNE_COUNT][2], *t_reset;

static int tune_get(const LevelTune &t, int row) { return row == T_TIME ? t.time100 : row == T_DEPTH ? t.depth : t.randomPct; }
// El valor siguiente de la lista, o el mismo si no hay más
static int tune_step(int row, int v, bool up) {
    const auto &s = STEPS[row];
    if (up) { for (int i = 0; i < s.n; i++) if (s.v[i] > v) return s.v[i]; }
    else for (int i = s.n - 1; i >= 0; i--) if (s.v[i] < v) return s.v[i];
    return v;
}
static void tune_paint() {
    const Tuning t = host->settings().tuning, factory;
    for (int r = 0; r < T_ROWS; r++) for (int i = 0; i < TUNE_COUNT; i++) {
        const int v = tune_get(t.t[i], r);
        char b[24];
        if (r == T_TIME) { if (v % 10) snprintf(b, sizeof b, "%d,%d s", v / 10, v % 10); else snprintf(b, sizeof b, "%d s", v / 10); }
        else snprintf(b, sizeof b, r == T_DEPTH ? "%d" : "%d %%", v);
        set_label(t_val[r][i], b);
        lv_obj_set_style_text_color(t_val[r][i], C(v == tune_get(factory.t[i], r) ? TXT : AMBER), 0);
        for (int up = 0; up < 2; up++) enable(t_btn[r][i][up], tune_step(r, v, up) != v);
    }
    enable(t_reset, !(t == factory));
}
static void on_tune(lv_event_t *e) {
    const int id = (int)(intptr_t)lv_event_get_user_data(e), row = id / 10 % 10, i = id / 100;
    Settings s = host->settings();
    LevelTune &t = s.tuning.t[i];
    const int v = tune_step(row, tune_get(t, row), id % 10);
    if (row == T_TIME) t.time100 = (uint16_t)v; else if (row == T_DEPTH) t.depth = (uint8_t)v; else t.randomPct = (uint8_t)v;
    host->apply(s);
    tune_paint();
}
static void page_tuning() {
    header("Dificultad", go_home);
    lv_obj_t *c = box(content, 20, 10, 984, 486, CARD, 30);
    static const char *const NAME[T_ROWS] = {"Tiempo", "Jugadas", "Despistes"}, *const SUB[T_ROWS] = {"para pensar", "que mira", "a propósito"};
    for (int i = 0; i < TUNE_COUNT; i++) {
        lv_obj_t *l = text(c, level_info(TUNE_FIRST + i).name, F32, TXT, 232 + i * 252, 20, 220);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    for (int r = 0; r < T_ROWS; r++) {
        const int y = 74 + r * 98;
        text(c, NAME[r], F32, TXT, 28, y + 4);
        text(c, SUB[r], F28, MUTED, 28, y + 42);
        for (int i = 0; i < TUNE_COUNT; i++) {
            const int x = 232 + i * 252;
            for (int up = 0; up < 2; up++)
                t_btn[r][i][up] = button(c, up ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, BLUE, x + up * 158, y + 4, 62, 72, on_tune, (void *)(intptr_t)(i * 100 + r * 10 + up));
            t_val[r][i] = text(c, "", F28, TXT, x + 62, y + 23, 96);
            lv_obj_set_style_text_align(t_val[r][i], LV_TEXT_ALIGN_CENTER, 0);
        }
    }
    text(c, "Manda lo que se acabe antes: el tiempo o las jugadas. Vale desde la siguiente jugada.", F28, MUTED, 28, 384, 620);
    t_reset = button(c, "Los de fábrica", LINE, 700, 388, 256, 72, [](lv_event_t *) {
        Settings s = host->settings();
        s.tuning = Tuning();
        host->apply(s);
        tune_paint();
    });
    tune_paint();
}

// ── PIN ───────────────────────────────────────────────────────────────────
static void page_pin() {
    header("PIN", go_home);
    bool on = pin_required(host->settings().pin);
    lv_obj_t *c = box(content, 112, 40, 800, 420, CARD, 30);
    lv_obj_t *t = text(c, on ? "El PIN está activado" : "El PIN está desactivado", F42, on ? GOOD : TXT, 30, 36, 740);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    t = text(c, on ? "Se pide para entrar en la configuración. Para jugar no hace falta." : "Con un PIN de 4 cifras solo tú podrás entrar en la configuración. Para jugar no hace falta.", F28, MUTED, 60, 120, 680);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_event_cb_t set = [](lv_event_t *) { with_pin("El de ahora", [] { pin_pad(PIN_FIRST, "PIN nuevo", "Elige 4 cifras", [] { toast("PIN guardado", GOOD); go(page_pin); }, nullptr); }); };
    if (on) {
        button(c, "Cambiar", BLUE, 40, 300, 350, 80, set);
        button(c, "Quitar", RED, 410, 300, 350, 80, [](lv_event_t *) {
            with_pin("Para quitarlo", [] {
                Settings s = host->settings();
                s.pin[0] = 0;
                host->apply(s);
                toast("PIN quitado");
                go(page_pin);
            });
        });
    } else button(c, "Poner un PIN", GREEN, 225, 300, 350, 80, set);
}

// ── Restablecer ───────────────────────────────────────────────────────────
static void do_reset_settings() { host->factory_reset(false); toast("Ajustes borrados", GOOD); go_home(); }
static void do_reset_all() {
    show_modal(700, 220, "Borrando...");
    lv_obj_t *t = text(modal_panel(), "El aparato se reinicia solo", F28, MUTED, 20, 120, 660);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    host->factory_reset(true);
}
static void page_reset() {
    header("Restablecer", go_home);
    static const struct { const char *t, *d, *b; uint32_t col; } R[] = {
        {"Borrar los ajustes", "Quita la red WiFi, su nombre, el código, el PIN y lo de Pantalla y Dificultad. Las partidas no se tocan.", "Borrar", 0xE8641B},
        {"Borrar todo", "Deja el aparato como nuevo: también borra las partidas guardadas y los nombres.", "Borrar todo", RED}};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *c = box(content, 20, 16 + i * 240, 984, 220, CARD, 30);
        text(c, R[i].t, F42, TXT, 30, 28);
        text(c, R[i].d, F28, MUTED, 30, 96, 620);
        button(c, R[i].b, R[i].col, 700, 66, 250, 88, i == 0 ? (lv_event_cb_t)[](lv_event_t *) {
            ask("¿Borrar los ajustes?", "Habrá que volver a conectar el WiFi.", "Borrar", [] { with_pin("Para borrar los ajustes", do_reset_settings); });
        } : (lv_event_cb_t)[](lv_event_t *) {
            ask("¿Borrar todo?", "Se perderán las partidas guardadas, los nombres y los ajustes. No se puede deshacer.", "Borrar todo", [] { with_pin("Para borrarlo todo", do_reset_all); });
        });
    }
}

// ── Versiones: actualizar el programa ─────────────────────────────────────
static lv_obj_t *u_now, *u_state, *u_btn, *u_sw, *u_list, *u_bar, *u_pct;
static int u_shown;                  // qué hay pintado a la derecha, para no rehacerlo en cada refresco
static char u_tag[24];
static UpdStatus u_st;
static bool upd_busy(const UpdStatus &u) { return u.state == UpdState::DOWNLOADING || u.state == UpdState::WRITING || u.state == UpdState::DONE; }

static void do_install() {   // instalar apaga el WiFi: dejaría colgado al otro jugador
    if (host->web_status().playing) toast("Hay una partida en red: acábala antes", BAD);
    else host->upd_install(u_tag);
}
static void on_version(lv_event_t *e) {
    const UpdRelease &r = u_st.rel[(intptr_t)lv_event_get_user_data(e)];
    lv_strlcpy(u_tag, r.tag, sizeof u_tag);
    char t[48];
    snprintf(t, sizeof t, "¿Instalar la %s?", r.tag);
    ask(t, r.cmp < 0 ? "Es anterior a la que tienes. Tarda menos de un minuto y las partidas se conservan. No lo apagues mientras."
                     : "Tarda menos de un minuto y las partidas se conservan. No lo apagues mientras.", "Instalar", [] { with_pin("Para instalar", do_install); }, GREEN);
}

static void fill_versions() {
    lv_obj_clean(u_list);
    if (!u_st.n) {
        lv_obj_t *l = text(u_list, u_st.state == UpdState::READY ? "Aún no hay ninguna versión que se pueda instalar desde aquí." : "Toca Buscar para ver las versiones publicadas. Hace falta internet.", F28, MUTED, 20, 40, 512);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        return;
    }
    for (int i = 0; i < u_st.n; i++) {
        const UpdRelease &r = u_st.rel[i];
        lv_obj_t *c = box(u_list, 0, i * 84, 540, 76, CARD, 18);
        line(c, r.tag, F28, TXT, 20, 22, 190);
        const char *what = r.cmp == 0 ? "Instalada" : r.blocked ? "No compatible" : r.prerelease ? "De prueba" : r.cmp > 0 ? "Nueva" : "Anterior";
        text(c, what, F28, r.cmp == 0 ? GOOD : r.cmp > 0 && !r.prerelease ? AMBER : MUTED, 210, 22);
        if (r.cmp && !r.blocked) button(c, "Instalar", r.cmp > 0 && !r.prerelease ? GREEN : LINE, 370, 9, 158, 58, on_version, (void *)(intptr_t)i);
    }
}
static void fill_progress() {
    lv_obj_clean(u_list);
    char b[64];
    snprintf(b, sizeof b, "Instalando %s", u_st.target);
    lv_obj_t *t = text(u_list, b, F32, TXT, 0, 70, 540);
    u_bar = lv_bar_create(u_list);
    lv_obj_set_pos(u_bar, 40, 150);
    lv_obj_set_size(u_bar, 460, 34);
    lv_bar_set_range(u_bar, 0, 100);
    lv_obj_set_style_bg_color(u_bar, C(LINE), 0);
    lv_obj_set_style_bg_opa(u_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(u_bar, C(GREEN), LV_PART_INDICATOR);
    u_pct = text(u_list, "", F28, MUTED, 0, 210, 540);
    lv_obj_t *w = text(u_list, "No apagues el aparato", F28, AMBER, 0, 290, 540);
    for (lv_obj_t *l : {t, u_pct, w}) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}

static void tick_update() {
    u_st = host->upd_status();
    bool online = host->net_status().state == NetState::CONNECTED, busy = upd_busy(u_st);
    const char *s = u_st.state == UpdState::FAILED ? u_st.error : u_st.newest[0] ? "Hay una versión nueva" : u_st.state == UpdState::READY ? "Tienes la última versión" :
                    u_st.state == UpdState::CHECKING ? "Buscando..." : online ? "" : "Para buscar hace falta conectar el WiFi";
    if (u_st.state == UpdState::CHECKING) s = "Buscando...";
    if (busy) s = "";
    set_label(u_state, s);
    lv_obj_set_style_text_color(u_state, C(u_st.state == UpdState::FAILED ? BAD : u_st.newest[0] ? AMBER : u_st.state == UpdState::READY ? GOOD : MUTED), 0);
    enable(u_btn, online && !busy && u_st.state != UpdState::CHECKING);
    enable(u_sw, !busy);
    int want = busy ? 1000 : (u_st.state == UpdState::READY) * 100 + u_st.n;
    if (want != u_shown) { u_shown = want; if (busy) fill_progress(); else fill_versions(); }
    if (!busy) return;
    lv_display_trigger_activity(nullptr);   // que no se cierre sola a mitad
    int pct = u_st.size ? (int)((uint64_t)u_st.done * 100 / u_st.size) : 0;
    char b[40];
    if (u_st.state == UpdState::DONE) { pct = 100; snprintf(b, sizeof b, "Hecho. Reiniciando..."); }
    else snprintf(b, sizeof b, u_st.state == UpdState::WRITING ? "Paso 2 de 2: guardar, %d %%" : "Paso 1 de 2: descargar, %d %%", pct);
    set_label(u_pct, b);
    if (lv_bar_get_value(u_bar) != pct) lv_bar_set_value(u_bar, pct, LV_ANIM_OFF);
}

static void page_update() {
    header("Versiones", [] { if (!upd_busy(host->upd_status())) go_home(); });   // instalando no se sale: se apagaría pensando que ha acabado
    lv_obj_t *l = box(content, 20, 16, 412, 470, CARD, 30);
    text(l, "Tienes la versión", F28, MUTED, 24, 24);
    u_now = line(l, APP_VERSION, F42, TXT, 24, 60, 364);
    u_state = text(l, "", F28, MUTED, 24, 124, 368);
    u_btn = button(l, "Buscar", BLUE, 24, 276, 364, 70, [](lv_event_t *) { host->upd_check(); tick_update(); });
    text(l, "Avisarme", F28, TXT, 24, 388);
    text(l, "Una vez al día", F28, MUTED, 24, 418);
    u_sw = lv_switch_create(l);
    lv_obj_set_pos(u_sw, 292, 394);
    lv_obj_set_size(u_sw, 96, 50);
    lv_obj_set_style_bg_color(u_sw, C(LINE), 0);
    lv_obj_set_style_bg_color(u_sw, C(GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (host->settings().updNotify) lv_obj_add_state(u_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(u_sw, [](lv_event_t *) {
        Settings c = host->settings();
        c.updNotify = lv_obj_has_state(u_sw, LV_STATE_CHECKED);
        host->apply(c);
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    u_list = box(content, 452, 16, 552, 470, BG, 0);
    lv_obj_add_flag(u_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(u_list, LV_DIR_VER);
    u_shown = -1;
    tick_fn = tick_update;
}

// ── Acerca de ─────────────────────────────────────────────────────────────
static lv_obj_t *about_lbl;
static void page_about() {
    header("Acerca de", go_home);
    lv_obj_t *c = box(content, 20, 16, 984, 470, CARD, 30);
    text(c, "Ajedrez táctil", F42, TXT, 30, 24);
    text(c, "Versión\nPlaca\nWiFi (C6)\nDirección MAC\nMemoria libre\nEncendido desde hace", F28, MUTED, 30, 96);
    about_lbl = text(c, "", F28, TXT, 400, 96);
    text(c, "Programa libre (GPL v3). Motor de Sergey Urusov y hpsaturn; piezas cburnett.", F28, MUTED, 30, 370, 920);
    tick_fn = [] {
        SysInfo i = host->sys_info();
        NetStatus n = host->net_status();
        char b[220];
        snprintf(b, sizeof b, APP_VERSION "\n%s\n%s%s\n%s\n%u KB y %u MB\n%u h %02u min", i.chip, i.radio[0] ? "v" : "Apagado", i.radio, n.mac[0] ? n.mac : "Se ve con el WiFi encendido",
                 (unsigned)(i.ramFree / 1024), (unsigned)(i.psramFree >> 20), (unsigned)(i.uptime / 3600), (unsigned)(i.uptime / 60 % 60));
        set_label(about_lbl, b);
    };
}

// ── Servidor para jugar por Internet ──────────────────────────────────────
static OnlineHost *online;
static void page_server();
static bool accept_server(const char *t) {
    switch (online->set_address(t)) {
        case AddrError::OK: go(page_server); return true;
        case AddrError::PLAIN: ed_error("Por Internet tiene que ir cifrado: quita el http://"); return false;
        default: ed_error("No es una dirección. Por ejemplo: ajedrez.example.org"); return false;
    }
}
static void page_server() {
    header("Servidor", leave);
    char a[SRV_ADDR_LEN];
    online->address(a);
    lv_obj_t *c = box(content, 20, 16, 984, 470, CARD, 30);
    text(c, "Jugar por Internet", F42, TXT, 30, 24);
    text(c, "Hace falta un servidor edu-chess. Pide su dirección a quien lo lleva: tu profesor, tu centro o un amigo que lo haya instalado.", F28, MUTED, 30, 88, 920);
    line(c, a[0] ? a : "Sin poner", F42, a[0] ? AMBER : MUTED, 30, 210, 920);
    if (a[0]) text(c, "Si lo cambias, habrá que volver a entrar.", F28, MUTED, 30, 280);
    button(c, a[0] ? "Cambiar" : "Poner la dirección", BLUE, 30, 366, 400, 76, [](lv_event_t *) {
        char t[SRV_ADDR_LEN];
        online->address(t);
        edit("Dirección del servidor", t, "El punto y los dos puntos están en Símbolos", WPASS_LEN - 1, false, false, accept_server);
    });
    if (a[0]) button(c, "Quitar", LINE, 450, 366, 220, 76, [](lv_event_t *) { online->set_address(""); go(page_server); });
}

// ── Entrada ───────────────────────────────────────────────────────────────
void ui_config_create(ConfigHost *h) {
    host = h;
    scr = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(scr, C(BG), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    button(scr, LV_SYMBOL_LEFT, BLUE, 20, 14, 100, 66, [](lv_event_t *) { if (back_fn) back_fn(); });
    title_lbl = text(scr, "", F42, TXT, 144, 22);
    toast_lbl = line(scr, "", F28, AMBER, 480, 34, 524);
    lv_obj_set_style_text_align(toast_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    content = box(scr, 0, 94, 1024, 506, BG, 0);
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() != scr) return;
        if (tick_fn) tick_fn();
        if (modal && pin_msg && pin_mode == PIN_CHECK && lock_state.locks && lv_obj_is_valid(pin_msg)) {   // cuenta atrás del bloqueo
            static bool waiting;
            bool w = pin_wait_msg();
            if (waiting && !w) pin_say("Ya puedes probar otra vez");
            waiting = w;
        }
        if (closed_cb && lv_display_get_inactive_time(nullptr) > IDLE_MS) leave();   // que no se quede abierta a mano de cualquiera
    }, 500, nullptr);
}

static void enter(void (*closed)(), void (*first)()) {
    closed_cb = closed;
    game_scr = lv_screen_active();
    lv_obj_clean(content);
    header("Configuración", leave);
    lv_screen_load(scr);
    if (pin_required(host->settings().pin)) pin_pad(PIN_CHECK, "Escribe el PIN", "Para entrar en la configuración", first, leave);
    else first();
}
void ui_config_open(void (*closed)()) { enter(closed, go_home); }
void ui_config_open_server(OnlineHost *o, void (*closed)()) { online = o; enter(closed, [] { go(page_server); }); }

bool ui_config_connected() { return host->net_status().state == NetState::CONNECTED; }

NetAccess ui_config_net_access() {
    NetAccess a;
    Settings s = host->settings();
    NetStatus n = host->net_status();
    if (n.state != NetState::CONNECTED) { a.why = "Hace falta el WiFi. Se pone en Configuración, WiFi."; return a; }
    if (!s.playOn) { a.why = "Jugar en red está apagado. Se enciende en Configuración, En red."; return a; }
    a.ready = true;
    snprintf(a.host, sizeof a.host, "%s.local", s.host);
    ip_text(n.ip, a.ip);
    lv_strlcpy(a.ssid, s.ssid, sizeof a.ssid);
    return a;
}

bool ui_config_has_news() { return host->settings().updNotify && host->upd_status().newest[0]; }

void ui_config_debug_open(const char *p) {
    static const struct { const char *n; void (*f)(); } P[] = {{"home", page_home}, {"wifi", page_wifi}, {"ip", page_ip}, {"live", page_live}, {"screen", page_screen}, {"tuning", page_tuning}, {"pin", page_pin}, {"reset", page_reset}, {"update", page_update}, {"about", page_about}};
    for (auto &x : P) if (!strcmp(x.n, p)) go(x.f);
}

// ── Dedo puesto al encender ───────────────────────────────────────────────
static const uint32_t HOLD_MS = 10000, HOLD_SHOW_MS = 2000;
static lv_obj_t *hold_box, *hold_lbl;
static uint32_t hold_since;
static bool touching() {
    lv_indev_t *i = lv_indev_get_next(nullptr);
    return i && lv_indev_get_state(i) == LV_INDEV_STATE_PRESSED;
}
static void hold_end() { if (hold_box) lv_obj_delete_async(hold_box); hold_box = nullptr; }

static void hold_tick(lv_timer_t *t) {
    static uint32_t started = lv_tick_get();
    uint32_t now = lv_tick_get();
    if (!touching()) {
        if (hold_since || now - started > 1500) { hold_end(); lv_timer_delete(t); }   // solo cuenta el dedo puesto desde el principio
        return;
    }
    if (!hold_since) hold_since = now;
    uint32_t ms = now - hold_since;
    if (ms < HOLD_SHOW_MS) return;
    if (!hold_box) {
        lv_indev_wait_release(lv_indev_get_next(nullptr));   // que al soltar no se pulse lo que haya debajo
        hold_box = box(lv_layer_sys(), 0, 0, 1024, 600, BG, 0);
        lv_obj_add_flag(hold_box, LV_OBJ_FLAG_CLICKABLE);
        hold_lbl = text(hold_box, "", F42, TXT, 60, 220, 904);
        lv_obj_set_style_text_align(hold_lbl, LV_TEXT_ALIGN_CENTER, 0);
    }
    if (ms < HOLD_MS) {
        char b[96];
        snprintf(b, sizeof b, "Sigue tocando %u s para borrarlo todo.\nSuelta para jugar.", (unsigned)((HOLD_MS - ms + 999) / 1000));
        set_label(hold_lbl, b);
        return;
    }
    lv_timer_delete(t);
    lv_label_set_text(hold_lbl, "¿Borrar partidas, nombres, WiFi y PIN?");
    lv_obj_set_y(hold_lbl, 170);
    button(hold_box, "Cancelar", LINE, 152, 320, 340, 90, [](lv_event_t *) { hold_end(); });
    button(hold_box, "Borrar todo", RED, 532, 320, 340, 90, [](lv_event_t *) {
        lv_obj_clean(hold_box);
        lv_obj_t *l = text(hold_box, "Borrando...", F42, TXT, 60, 260, 904);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        host->factory_reset(true);
    });
}
void ui_config_watch_boot_hold() { lv_timer_create(hold_tick, 100, nullptr); }
