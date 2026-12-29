// Simulador de la UI en el PC: LVGL + UI real + motor real, volcado a PPM. uso: preview <escena> <salida.ppm>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "version.h"
#include "ui_game.h"
#include "ui_config.h"
#include "ui_online.h"
#include "ppa_fx.h"
#include "ui_avatar.h"

// ── Stubs del PPA (el simulador escala por software) ──
void ppa_fx_init() {}
bool ppa_fx_active() { return false; }
const lv_image_dsc_t *ppa_fx_lifted(int) { return nullptr; }
const lv_image_dsc_t *ppa_fx_mini(int) { return nullptr; }
const lv_image_dsc_t *ppa_fx_rot180(int) { return nullptr; }

static uint32_t g_now = 0;
static uint16_t *fb;
static uint32_t tick_cb() { return g_now; }
static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    const uint16_t *src = (const uint16_t *)px;
    int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; y++) memcpy(&fb[y * 1024 + a->x1], src + (y - a->y1) * w, w * 2);
    lv_display_flush_ready(d);
}
// Puntero táctil simulado: comprueba que LVGL acierta los toques sobre objetos girados 180°
static int tx = -1, ty = -1;
static void touch_read(lv_indev_t *, lv_indev_data_t *d) {
    if (tx >= 0) { d->state = LV_INDEV_STATE_PRESSED; d->point.x = tx; d->point.y = ty; }
    else d->state = LV_INDEV_STATE_RELEASED;
}
static void run(int ms) { for (int i = 0; i < ms / 16; i++) { g_now += 16; lv_timer_handler(); } }

// Host síncrono: la respuesta de la CPU se calcula en el poll siguiente (da un fotograma de "pensando").
static MemSaveStore sim_store;
struct SimHost : GameHost {
    GameCore core;
    SimHost() { core.setStore(&sim_store); }
    bool dirty = false, cpu_pending = false;
    void post_new(const NewGameOpts &o) override { core.newGame(o); loaded(); dirty = true; cpu_pending = core.cpuMayMove(); }
    void post_resign(bool w) override { if (core.snap().net) { order(gv.board ? NetSide::GUEST : NetSide::HOST, NetOrder::RESIGN); return; } core.resign(w); dirty = true; }
    void load(const char *fen, bool w, int l) { core.loadFen(fen, w, l); dirty = true; cpu_pending = core.cpuMayMove(); }
    void post_human_move(const ce::Move &m) override { if (core.snap().net) { order(gv.board ? NetSide::GUEST : NetSide::HOST, NetOrder::MOVE, m); return; } if (core.humanMove(m)) { dirty = true; cpu_pending = core.cpuMayMove(); } }
    void post_undo() override { if (core.snap().net) { order(gv.board ? NetSide::GUEST : NetSide::HOST, NetOrder::UNDO_ASK); return; } if (core.undo()) { dirty = true; cpu_pending = core.cpuMayMove(); } }
    void post_hint() override { if (core.hint()) dirty = true; }
    void post_confirm() override { if (core.confirm()) { dirty = true; cpu_pending = core.cpuMayMove(); } }
    void post_save(int s) override { core.saveSlot(s); dirty = true; }
    void post_load(int s) override { if (core.loadSlot(s)) loaded(); cpu_pending = core.cpuMayMove(); dirty = true; }
    void post_delete(int s) override { core.deleteSlot(s); dirty = true; }
    void post_resume() override { if (core.resumeAuto()) loaded(); dirty = true; }
    // Partida en red: aquí el otro es la propia escena, con guest()
    NetSession net_s{[](void *o, size_t n) { memset(o, 7 + (g_now & 63), n); }};
    NewGameOpts offer;
    char key[NET_KEY_LEN] = "";
    void loaded() { if (core.snap().net) net_s.reopen(); else net_s.close(); }
    void step(const NetStep &st) { net_apply(core, st, offer, net_s.guest_name()); dirty = true; }
    void order(NetSide side, NetOrder o, const ce::Move &m = {0, 0, 0}) { NetCmd c; c.order = o; c.match = core.snap().match; c.ply = core.snap().plies; c.move = m; step(net_s.command(side, c, core.snap())); }
    void net_open(const NewGameOpts &o) override { offer = o; net_s.open(o.humanWhite); dirty = true; }
    void net_wait() override { loaded(); dirty = true; }
    void net_close() override { net_s.close(); dirty = true; }
    void net_answer(bool yes) override { step(net_s.answer(yes, g_now)); }
    void net_order(NetOrder o) override { order(gv.board ? NetSide::GUEST : NetSide::HOST, o); }
    NetView net() override {
        static Snapshot s; NetView v;
        if (gv.board && remote(s, v)) {
            v.linked = gv.state == GuestState::PLAYING;
            if (gv.state == GuestState::ENDED) v.phase = NetPhase::OFF;
            if (web.online) {   // la misma partida, como si viniera del servidor
                v.online = true; v.watching = web.watching; v.rivalHere = web.rivalHere; v.held = web.held; v.canClaim = web.canClaim;
                v.canDraw = web.canDraw; v.drawAsker = web.drawAsker; v.drawRefused = web.drawRefused; v.ending = web.ending;
            }
            return v;
        }
        return net_view(net_s, offer, core.snap()); }
    // Jugar en otra pantalla: la partida la lleva `core` como si fuera la del otro, y la UI ve lo que llegaría por la red
    GuestView gv;
    NetView web;                            // lo que añade el servidor de Internet
    std::vector<FoundGame> games;
    void find_games(bool) override {}
    int found_games(FoundGame *o, int max) override { int n = 0; for (auto &g : games) if (n < max) o[n++] = g; return n; }
    void find_add(uint32_t ip) override { FoundGame f; f.ip = ip; games.push_back(f); }
    void guest_join(uint32_t, uint16_t, const char *) override { gv.state = GuestState::ASKING; strcpy(gv.host, "Marta"); }
    void guest_leave() override { gv = GuestView(); dirty = true; }
    GuestView guest() override { return gv; }
    bool remote(Snapshot &s, NetView &v) {
        static GameView w; char j[PLAYER_MAX]; bool run;
        view_from(w, core.snap()); w.net = net_view(net_s, offer, core.snap()); w.clock = core.clock(); w.clockRunning = core.clockRunning();
        for (int i = 0; i < w.plies; i++) ce::historyMove(i, w.moves[i]);
        return parse_player(j, player_json(w, j, sizeof j), s, v, run);
    }
    void ask(const char *name) { net_s.join(name, 1, g_now, key); net_s.link(key, true, g_now); }
    void clock(ClockState &c, bool &running) override { c = core.clock(); running = core.clockRunning(); }
    void pause_clock(bool on) override { if (!core.snap().net) core.clockPause(on); }
    void left(int side, int ms) { ClockState c = core.clock(); c.left[side] = ms; core.setClock(c); }
    void stop_search() override {}
    bool poll(Snapshot &out) override {
        if (core.snap().net) core.clockPause(!net_s.linked());
        if (core.clockTick(g_now)) dirty = true;
        if (dirty && gv.board) { NetView v; dirty = false; return remote(out, v); }
        if (dirty) { dirty = false; out = core.snap(); return true; }
        if (cpu_pending) { cpu_pending = false; core.cpuMove(); out = core.snap(); return true; }
        return false;
    }
};
static SimHost host;

// Servidor de Internet de mentira: la escena pone lo que contesta
struct SimOnline : OnlineHost {
    std::string addr;
    SrvView v;
    SrvList l;
    uint32_t seq = 1;
    std::string did;                        // lo último que se ha pedido
    void address(char out[SRV_ADDR_LEN]) override { snprintf(out, SRV_ADDR_LEN, "%s", addr.c_str()); }
    AddrError set_address(const char *t) override {
        SrvAddr a; char b[SRV_ADDR_LEN] = "";
        AddrError e = srv_addr_parse(t, a);
        if (e == AddrError::OK) srv_addr_text(a, b); else if (e != AddrError::EMPTY) return e;
        addr = b; v.addr = a;
        return AddrError::OK;
    }
    void online(bool on) override { did = on ? "online" : "offline"; }
    SrvView online_view() override { return v; }
    bool online_list(uint32_t &seen, SrvList &out) override { if (seen == seq) return false; seen = seq; out = l; return true; }
    void enter_guest(const char *n) override { did = std::string("guest ") + n; }
    void pair() override { did = "pair"; }
    void back() override { did = "back"; v.state = SrvState::LOBBY; }
    void logout() override { did = "logout"; }
    void create(const SrvNew &o) override { char b[100]; srv_new_json(o, b, sizeof b); did = std::string("create ") + b; }
    void join(const char *id) override { did = std::string("join ") + id; }
    void join_code(const char *c) override { did = std::string("code ") + c; }
    void open_game(const char *id) override { did = std::string("open ") + id; }
    void fill() {
        const char *t = R"({"mine":[{"id":"m1","ph":1,"rival":"Hugo","color":0,"min":0,"n":14,"turn":true,"here":false}],
          "open":[{"id":"o1","ph":0,"rival":"Marta","color":1,"min":10},{"id":"o2","ph":0,"rival":"Leo","guest":true,"color":-1,"min":0}],
          "live":[{"id":"l1","ph":1,"names":["Nora","Iker"],"see":true,"min":5,"n":23},{"id":"l2","ph":1,"names":["Vega","Unai"],"see":false,"min":0,"n":8}],
          "held":[{"id":"h1","ph":1,"names":["Sara","Dani"],"see":true,"min":0,"n":31}]})";
        srv_parse_list(t, strlen(t), l); seq++;
    }
};
static SimOnline web;

// Red de mentira: buscar tarda 1 s, conectar 1,5 s y la contraseña buena es «ajedrez123»
struct SimConfig : ConfigHost {
    Settings s;
    NetStatus n;
    int resets = 0;
    uint32_t scanAt = 0, connAt = 0;
    void go() { n.state = !s.wifiOn ? NetState::OFF : s.ssid[0] ? NetState::CONNECTING : NetState::IDLE; n.ip = 0; connAt = g_now; }
    Settings settings() override { return s; }
    void apply(const Settings &x) override {
        bool net = strcmp(x.ssid, s.ssid) || strcmp(x.pass, s.pass) || x.wifiOn != s.wifiOn || x.ipManual != s.ipManual;
        s = x;
        saves++;
        if (net) go();
    }
    int saves = 0, preview = 0;
    void preview_bright(int pct) override { preview = pct; }
    NetStatus net_status() override {
        strcpy(n.mac, "7C:0C:5F:00:00:01");
        if (n.scanning && g_now - scanAt > 1000) { n.scanning = false; n.scanSeq++; }
        if (n.state == NetState::CONNECTING && g_now - connAt > 1500) {
            bool ok = !strcmp(s.pass, "ajedrez123");
            n.state = ok ? NetState::CONNECTED : NetState::FAILED;
            n.fail = ok ? NetFail::NONE : NetFail::PASSWORD;
            n.ip = s.ipManual ? s.ip : 0xC0A80132; n.mask = 0xFFFFFF00; n.gw = n.dns = 0xC0A80101; n.rssi = -58;
        }
        return n;
    }
    void net_scan() override { n.scanning = true; scanAt = g_now; }
    int net_aps(NetAp *o, int max) override {
        static const struct { const char *s; int r; bool sec; } V[] = {{"CASA-ANA", -52, true}, {"COLEGIO-AULAS", -63, true}, {"Biblioteca municipal de la villa", -70, false}, {"MOVISTAR_1234", -74, true}, {"vecinos", -86, true}, {"TALLER", -88, true}};
        int k = 0;
        for (auto &v : V) if (k < max) net_ap_add(o, k, v.s, v.r, v.sec);
        return k;
    }
    void factory_reset(bool all) override { resets += all ? 100 : 1; s = Settings(); go(); }
    WebStatus web_status() override { WebStatus w; w.up = s.webOn && n.state == NetState::CONNECTED; w.viewers = w.up ? 2 : 0; return w; }
    UpdStatus u;                      // buscar tarda 1 s; instalar, 4 s entre descargar y guardar
    uint32_t updAt = 0;
    void upd_check() override { u.state = UpdState::CHECKING; u.error[0] = 0; updAt = g_now; }
    void upd_install(const char *tag) override { strcpy(u.target, tag); u.state = UpdState::DOWNLOADING; u.size = 1900000; updAt = g_now; }
    void upd_list() {
        // Números a partir de la versión de verdad, para que las capturas no envejezcan
        int a = 0, b = 0; sscanf(APP_VERSION, "%d.%d", &a, &b);
        char next[16], beta[16]; snprintf(next, sizeof next, "v%d.%d.0", a, b + 1); snprintf(beta, sizeof beta, "v%d.%d.0-rc1", a, b + 2);
        UpdRelease V[] = {{"", true, 1, false}, {"", false, 1, false}, {"v" APP_VERSION, false, 0, false}, {"v0.3.0", false, -1, false}, {"v0.1.0", false, -1, true}};
        strcpy(V[0].tag, beta); strcpy(V[1].tag, next);
        u.n = 5;
        memcpy(u.rel, V, sizeof V);
        strcpy(u.newest, next);
    }
    UpdStatus upd_status() override {
        uint32_t t = g_now - updAt;
        if (u.state == UpdState::CHECKING && t > 1000) { u.state = UpdState::READY; upd_list(); }
        if (u.state == UpdState::DOWNLOADING || u.state == UpdState::WRITING) { u.done = t % 2000 * 950; u.state = t < 2000 ? UpdState::DOWNLOADING : t < 4000 ? UpdState::WRITING : UpdState::DONE; }
        return u;
    }
    SysInfo sys_info() override { SysInfo i; strcpy(i.radio, "2.3.2"); strcpy(i.chip, "ESP32-P4 v3.2"); i.ramFree = 231960; i.psramFree = 29241960; i.uptime = 5000; return i; }
};
static SimConfig cfg;

static void click(int x, int y) { tx = x; ty = y; run(120); tx = -1; ty = -1; run(120); }
static int sq(const char *s) { return (8 - (s[1] - '0')) * 8 + (s[0] - 'a'); }
// Deja una partida a medias en el almacén y «reinicia» el aparato
static void interrupted(bool two) {
    GameCore g;
    g.setStore(&sim_store);
    NewGameOpts o;
    o.twoPlayer = two; o.level = 3; o.clockMin = two ? 5 : 0; o.coach = false;
    strcpy(o.name1, "Ana"); if (two) strcpy(o.name2, "Luis");
    g.newGame(o);
    static const char *const mv[][2] = {{"e2", "e4"}, {"e7", "e5"}, {"g1", "f3"}};
    for (int i = 0; i < 3; i++) {
        if (!two && i == 1) { g.cpuMove(); continue; }
        g.humanMove(ce::Move{(int8_t)sq(mv[i][0]), (int8_t)sq(mv[i][1]), 0});
    }
    if (!two) g.cpuMove();
    ClockState c; c.minutes = o.clockMin; c.left[0] = 203000; c.left[1] = 95000;
    g.setClock(c);
    g.autosave();
    host.core.setStore(&sim_store);
    host.core.newGameFromPrefs();
    host.dirty = true;
}
static void tap(const char *s) { ui_game_debug_tap_square(sq(s)); run(100); }
static void play(const char *a, const char *b) { tap(a); tap(b); run(1500); }

static void save(const char *path) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n1024 600\n255\n");
    for (int i = 0; i < 1024 * 600; i++) {
        uint16_t c = fb[i];
        uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

// Lámina del manual: los seis animales con sus cinco caras
static void faces() {
    static const char *const A[6] = {"Pollito", "Tortuga", "Conejo", "Zorro", "Búho", "Dragón"}, *const F[5] = {"Normal", "Pensando", "Contento", "Triste", "Sorprendido"};
    lv_obj_t *s = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s, lv_color_hex(0x28285A), 0);
    auto text = [&](const char *t, int x, int y, int w, const lv_font_t *f, lv_text_align_t al) {
        lv_obj_t *l = lv_label_create(s);
        lv_label_set_text(l, t);
        lv_obj_set_pos(l, x, y); lv_obj_set_width(l, w);
        lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_white(), 0); lv_obj_set_style_text_align(l, al, 0);
    };
    for (int m = 0; m < 5; m++) text(F[m], 165 + m * 164, 8, 194, &lv_font_montserrat_28, LV_TEXT_ALIGN_CENTER);
    for (int l = 0; l < 6; l++) {
        text(A[l], 28, 72 + l * 92, 150, &lv_font_montserrat_28, LV_TEXT_ALIGN_LEFT);
        for (int m = 0; m < 5; m++) {
            static const Mood M[5] = {Mood::Normal, Mood::Thinking, Mood::Happy, Mood::Sad, Mood::Surprised};
            Avatar a = avatar_create(s, l, 86);
            lv_obj_set_pos(a.root, 219 + m * 164, 47 + l * 92);
            avatar_set_mood(a, M[m]);
        }
    }
    lv_screen_load(s);
}

int main(int argc, char **argv) {
    std::string scene = argc > 1 ? argv[1] : "start";
    const char *out = argc > 2 ? argv[2] : "out/shot.ppm";
    lv_init();
    lv_tick_set_cb(tick_cb);
    fb = (uint16_t *)calloc(1024 * 600, 2);
    lv_display_t *d = lv_display_create(1024, 600);
    static uint16_t *buf = (uint16_t *)malloc(1024 * 600 * 2);
    lv_display_set_buffers(d, buf, nullptr, 1024 * 600 * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t *ind = lv_indev_create();
    lv_indev_set_type(ind, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(ind, touch_read);
    lv_obj_t *scr = lv_obj_create(nullptr);
    lv_screen_load(scr);
    if (scene == "animales") { faces(); run(300); save(out); return 0; }
    if (scene.rfind("resume", 0) == 0) interrupted(scene.find("two") != std::string::npos);
    ui_config_create(&cfg);
    if (scene.rfind("cfg_net", 0) == 0) { cfg.s.wifiOn = true; strcpy(cfg.s.ssid, "CASA-ANA"); strcpy(cfg.s.pass, "ajedrez123"); cfg.go(); }
    if (scene == "news") { cfg.s.updNotify = true; cfg.upd_list(); }
    if (scene.rfind("cfg_lock", 0) == 0) strcpy(cfg.s.pin, "1234");
    if (scene.rfind("hold", 0) == 0) { tx = 674; ty = 425; }   // dedo puesto al encender
    ui_game_create(scr, &host);
    ui_online_create(&web);
    ui_config_watch_boot_hold();
    run(300);

    auto page = [](const char *p) { ui_game_debug_tap("config"); run(300); ui_config_debug_open(p); run(700); };
    auto pin = [](const char *p) { for (; *p; p++) { int d = *p == '0' ? 10 : *p - '1'; click(262 + 60 + (d % 3) * 166 - 40, 236 + (d / 3) * 98); } };
    if (scene == "hold") run(5000);
    else if (scene == "hold_ask") { run(11000); tx = ty = -1; run(300); }
    else if (scene == "hold_all") { run(11000); tx = ty = -1; run(300); click(700, 365); run(200); printf("borrados=%d\n", cfg.resets); }
    else if (scene == "hold_no") { run(3000); tx = ty = -1; run(500); printf("borrados=%d\n", cfg.resets); }
    else if (scene == "cfg" || scene == "cfg_net") { click(932, 50); run(2200); }              // con el botón de verdad
    else if (scene == "cfg_back") { click(932, 50); run(500); click(70, 47); run(400); }
    else if (scene == "cfg_wifi_off") page("wifi");
    else if (scene == "cfg_wifi_on") { page("wifi"); click(360, 153); run(2500); }
    else if (scene == "cfg_net_wifi") { page("wifi"); run(2500); }
    else if (scene == "cfg_wifi_pass" || scene == "cfg_wifi_bad") {
        page("wifi"); click(360, 153); run(2500); click(600, 290); run(400);
        for (int i = 0; i < (scene == "cfg_wifi_bad" ? 8 : 5); i++) click(50 + i * 102, 250);
        if (scene == "cfg_wifi_bad") { click(900, 565); run(2600); }
    }
    else if (scene == "cfg_net_host") { page("wifi"); click(220, 430); run(300); }
    else if (scene == "cfg_net_forget") { page("wifi"); click(330, 520); run(300); }
    else if (scene == "cfg_net_ip") { page("wifi"); run(1500); ui_config_debug_open("ip"); run(200); click(750, 160); run(300); }
    else if (scene == "cfg_net_ipedit") { page("wifi"); run(1500); ui_config_debug_open("ip"); run(200); click(750, 160); run(300); click(750, 240); run(300); }
    else if (scene == "cfg_pin") page("pin");
    else if (scene == "cfg_pin_new") { page("pin"); click(512, 470); run(200); pin("12"); }
    else if (scene == "cfg_pin_set") { page("pin"); click(512, 470); run(200); pin("1234"); run(100); pin("1234"); run(300); printf("pin=%s\n", cfg.s.pin); }
    else if (scene == "cfg_lock") { click(932, 50); run(300); }
    else if (scene == "cfg_lock_ok") { click(932, 50); run(300); pin("1234"); run(600); }
    else if (scene == "cfg_lock_wait") { click(932, 50); run(300); for (int i = 0; i < 5; i++) pin("9999"); run(2000); }
    else if (scene == "cfg_lock_idle") { click(932, 50); run(300); pin("1234"); run(125000); }
    else if (scene == "news") {}
    else if (scene == "cfg_reset") page("reset");
    else if (scene == "cfg_reset_ask") { page("reset"); click(830, 460); run(300); }
    else if (scene == "cfg_lock_reset") { click(932, 50); run(300); pin("1234"); run(300); ui_config_debug_open("reset"); run(300); click(830, 220); run(300); click(700, 440); run(300); pin("1234"); run(600); printf("borrados=%d pin='%s'\n", cfg.resets, cfg.s.pin); }
    else if (scene == "cfg_about") page("about");
    else if (scene == "cfg_screen") page("screen");
    else if (scene == "cfg_screen_drag") {   // arrastrar el brillo: se ve en cada paso y se guarda una vez, al soltar
        page("screen");
        tx = 940; ty = 262;
        for (; tx > 300; tx -= 20) run(32);
        printf("arrastrando: prueba=%d guardado=%d veces=%d\n", cfg.preview, cfg.s.bright, cfg.saves);
        tx = ty = -1; run(200);
        click(916, 466); run(400);
        printf("soltado: guardado=%d veces=%d girada=%d\n", cfg.s.bright, cfg.saves, cfg.s.flip);
    }
    else if (scene == "cfg_tuning") page("tuning");
    else if (scene == "cfg_tuning_set") {   // Dragón: más tiempo hasta el tope y menos profundidad; Zorro, más despistes
        page("tuning");
        for (int i = 0; i < 12; i++) click(956, 218);
        for (int i = 0; i < 3; i++) click(776, 316);
        click(452, 414); run(400);
        const LevelTune &d = cfg.s.tuning.t[2], &z = cfg.s.tuning.t[0];
        printf("dragon=%d,%d,%d zorro=%d,%d,%d\n", d.time100, d.depth, d.randomPct, z.time100, z.depth, z.randomPct);
    }
    else if (scene == "cfg_tuning_reset") { cfg.s.tuning.t[2].time100 = 300; page("tuning"); click(848, 528); run(300); printf("de fabrica=%d\n", cfg.s.tuning == Tuning()); }
    else if (scene == "cfg_net_upd") { page("update"); run(2000); }
    else if (scene == "cfg_net_upd_list") { page("update"); run(2000); click(220, 420); run(1500); }
    else if (scene == "cfg_net_upd_ask") { page("update"); run(2000); click(220, 420); run(1500); click(900, 230); run(300); }
    else if (scene == "cfg_net_upd_go") { page("update"); run(2000); click(220, 420); run(1500); click(900, 230); run(300); click(680, 440); run(1000); click(70, 47); run(300); }
    else if (scene == "cfg_net_upd_fail") { page("update"); run(2000); cfg.u.state = UpdState::FAILED; strcpy(cfg.u.error, "No se ha podido poner en hora. ¿Hay conexión a internet?"); run(700); }
    else if (scene == "cfg_net_upd_home") { cfg.upd_list(); page("home"); run(2000); }
    else if (scene == "cfg_live" || scene == "cfg_net_live_off") page("live");
    else if (scene == "cfg_live_nowifi") { page("live"); click(370, 156); run(400); }
    else if (scene == "cfg_net_live" || scene == "cfg_net_live_code") { cfg.s.webOn = true; if (scene != "cfg_net_live") strcpy(cfg.s.webCode, "4821"); page("live"); run(2500); }
    else if (scene == "cfg_net_live_set") { page("live"); run(200); click(220, 520); run(200); pin("77"); run(100); pin("31"); run(100); pin("7"); }
    else if (scene == "cfg_net_live_home") { cfg.s.webOn = true; page("home"); run(2500); }
    else if (scene.rfind("cfg_net_web", 0) == 0) {
        auto has = [&](const char *x) { return scene.find(x) != std::string::npos; };
        run(2000);
        ui_game_debug_tap("mode:3"); ui_game_debug_tap("name:0:Ana"); run(200);
        if (!has("_noaddr")) web.set_address("ajedrez.example.org");
        strcpy(web.v.server, "Ajedrez del cole"); web.v.guests = true; web.v.state = SrvState::GATE;
        if (has("_dlg")) { save(out); return 0; }
        click(500, 500); run(400);                                          // «Por Internet»
        if (has("_noaddr")) { if (has("_noaddr2")) { click(512, 430); run(400); click(230, 510); run(400); } save(out); return 0; }
        if (has("_gate")) { if (has("_gate2")) { click(750, 460); run(100); printf("%s\n", web.did.c_str()); } save(out); return 0; }
        if (has("_pair")) { web.v.state = SrvState::PAIRING; strcpy(web.v.code, "k7m4xq"); run(400); save(out); return 0; }
        if (has("_fail")) { web.v.state = SrvState::FAILED; web.v.fail = SrvFail::CERT; run(400); save(out); return 0; }
        web.v.state = SrvState::LOBBY; strcpy(web.v.name, "Ana"); if (!has("_none")) web.fill(); run(400);
        if (has("_lobby")) {
            if (has("_toast")) { web.v.fail = SrvFail::TAKEN; web.v.failSeq++; run(400); }
            if (has("_join")) { click(890, 330); run(100); printf("%s\n", web.did.c_str()); }
            if (has("_held")) { tx = 600; ty = 560; run(100); for (int i = 0; i < 12; i++) { ty -= 40; run(32); } tx = ty = -1; run(1500); }
            save(out); return 0;
        }
        if (has("_server")) { click(170, 458); run(600); save(out); return 0; }
        if (has("_new")) { click(170, 150); run(400); if (has("_new2")) { click(840, 143); run(100); click(560, 400); run(100); click(840, 525); run(100); printf("%s\n", web.did.c_str()); } save(out); return 0; }
        if (has("_code")) { click(170, 250); run(400); for (const char *k = has("_code2") ? "k7m4xq" : "k7m"; *k; k++) { char b[8] = "key:"; b[4] = *k; b[5] = 0; ui_online_debug(b); } if (has("_code2")) { click(512, 565); run(100); printf("%s\n", web.did.c_str()); } run(300); save(out); return 0; }
        if (has("_wait")) { web.v.state = SrvState::WAITING; web.v.minutes = 10; if (has("_wait2")) strcpy(web.v.code, "k7m4xq"); run(400); save(out); return 0; }
        // La partida
        web.v.state = SrvState::GAME;
        host.web.online = host.web.canDraw = true;
        strcpy(host.offer.name1, "Marta"); host.offer.clockMin = 10; host.net_s.open(true); host.ask("Ana"); host.step(host.net_s.answer(true, g_now));
        host.gv.state = GuestState::PLAYING; host.gv.board = true; strcpy(host.gv.host, "Marta"); run(500);
        auto far = [&](const char *a, const char *b) { host.order(NetSide::HOST, NetOrder::MOVE, ce::Move{(int8_t)sq(a), (int8_t)sq(b), 0}); run(900); };
        far("e2", "e4"); play("e7", "e5"); far("g1", "f3");
        if (has("_draw")) { host.web.drawAsker = NetSide::GUEST; run(300); }
        else if (has("_gone")) { host.web.rivalHere = false; run(300); }
        else if (has("_claim")) { host.web.rivalHere = false; host.web.held = host.web.canClaim = true; run(300); if (has("_claim2")) { click(800, 200); run(200); } }
        else if (has("_lost")) { host.gv.state = GuestState::LOST; run(300); }
        else if (has("_watch")) { host.web.watching = true; host.web.canDraw = false; run(300); }
        else if (has("_agreed")) { host.web.ending = NetEnding::AGREED; host.order(NetSide::HOST, NetOrder::RESIGN); run(600); }
        else if (has("_leave")) { web.v.state = SrvState::LOBBY; click(952, 298); run(500); if (has("_leave2")) { click(70, 47); run(400); } }
    }
    else if (scene == "newgame_net") ui_game_debug_tap("mode:3");
    else if (scene == "newgame_net_wifi") ui_game_debug_tap("mode:3");
    else if (scene.rfind("cfg_net_play", 0) == 0) {
        // Partidas en red: el invitado lo hace la escena. _black: el anfitrión lleva negras
        auto has = [&](const char *x) { return scene.find(x) != std::string::npos; };
        cfg.s.playOn = true; run(2000);
        const bool black = has("_black");
        ui_game_debug_tap("mode:3"); ui_game_debug_tap("name:0:Ana"); if (black) ui_game_debug_tap("black");
        ui_game_debug_tap("clock"); ui_game_debug_tap("clock"); run(200);
        if (has("_dlg")) { run(500); save(out); return 0; }
        ui_game_debug_tap("play"); run(500);
        if (has("_wait")) { save(out); return 0; }
        host.ask("Luis"); run(400);
        if (has("_join")) { save(out); return 0; }
        click(674, 375); run(600);                                          // «¡Vale!», con el dedo
        auto guest = [&](const char *a, const char *b) { host.order(NetSide::GUEST, NetOrder::MOVE, ce::Move{(int8_t)sq(a), (int8_t)sq(b), 0}); run(900); };
        auto cut = [&] { host.net_s.link(host.key, false, g_now); run(500); };
        if (black) { guest("e2", "e4"); play("e7", "e5"); guest("g1", "f3"); }
        else { play("e2", "e4"); guest("e7", "e5"); play("g1", "f3"); }
        if (has("_sel")) { if (!black) guest("b8", "c6"); tap(black ? "g8" : "f1"); }
        else if (has("_theirs")) { tap("b8"); }                             // no es suya: no se selecciona
        else if (has("_undoask")) { host.order(NetSide::GUEST, NetOrder::UNDO_ASK); run(300); }
        else if (has("_undowait")) { ui_game_debug_tap("undo"); run(300); }
        else if (has("_undono")) { ui_game_debug_tap("undo"); run(200); host.order(NetSide::GUEST, NetOrder::UNDO_NO); run(300); }
        else if (has("_cutask")) { cut(); host.ask("Marta"); run(300); }
        else if (has("_cutqr")) { cut(); ui_game_debug_tap("invite"); run(300); }
        else if (has("_cut")) cut();
        else if (has("_left")) { host.order(NetSide::GUEST, NetOrder::LEAVE); run(400); }
        else if (has("_gone")) { host.order(NetSide::GUEST, NetOrder::LEAVE); run(400); ui_game_debug_tap("waitbtn"); run(400); }
        else if (has("_win")) { host.order(NetSide::GUEST, NetOrder::RESIGN); run(600); }
        else if (has("_lose")) { click(808, 542); run(150); click(808, 542); run(600); host.order(NetSide::GUEST, NetOrder::REMATCH); run(300); }
        else if (has("_rematch")) { host.order(NetSide::GUEST, NetOrder::RESIGN); run(600); ui_game_debug_tap("banner"); ui_game_debug_tap(black ? "resign:1" : "resign:0"); run(300); host.order(NetSide::GUEST, NetOrder::REMATCH); run(800); }
        else if (has("_slot")) { ui_game_debug_tap("slots"); run(100); ui_game_debug_tap("save:0"); run(300); }
        else if (has("_load")) { ui_game_debug_tap("slots"); ui_game_debug_tap("save:0"); run(300); ui_game_debug_tap("load:0"); ui_game_debug_tap("load:0"); run(600); }
        else if (has("_other")) { ui_game_debug_tap("mode:1"); ui_game_debug_tap("play"); run(600); }   // empezar otra cierra la de red
    }
    else if (scene.rfind("cfg_net_guest", 0) == 0) {
        auto has = [&](const char *x) { return scene.find(x) != std::string::npos; };
        cfg.s.playOn = true; run(2000);
        ui_game_debug_tap("mode:3"); ui_game_debug_tap("name:0:Ana"); run(200);
        click(200, 510); run(400);                                          // «Buscar partidas»
        if (has("_empty")) { save(out); return 0; }
        auto add = [&](uint32_t ip, const char *who, int api, int net, bool white, int min, bool fresh) { FoundGame f; f.ip = ip; f.answered = true; f.hello.api = api; f.hello.play = true; f.hello.net = net; f.hello.hostWhite = white; f.hello.minutes = min; f.hello.fresh = fresh; strcpy(f.hello.host, who); host.games.push_back(f); };
        add(0xC0A80133, "Marta", 1, 1, true, 5, true); add(0xC0A80134, "Hugo", 1, 2, true, 0, true); add(0xC0A80135, "", 2, 0, true, 0, true); add(0xC0A80136, "Biblioteca", 1, 1, false, 0, false);
        run(400);
        if (has("_list")) { save(out); return 0; }
        if (has("_addr")) { click(700, 517); run(200); for (const char *k = "77"; *k; k++) click(340, 445); run(200); save(out); return 0; }
        click(500, 160); run(300);
        if (has("_ask")) { save(out); return 0; }
        if (has("_no")) { host.gv.state = GuestState::ENDED; host.gv.end = GuestEnd::REFUSED; run(300); save(out); return 0; }
        strcpy(host.offer.name1, "Marta"); host.offer.clockMin = 5; host.net_s.open(true); host.ask("Ana"); host.step(host.net_s.answer(true, g_now));
        host.gv.state = GuestState::PLAYING; host.gv.board = true; run(500);
        auto far = [&](const char *a, const char *b) { host.order(NetSide::HOST, NetOrder::MOVE, ce::Move{(int8_t)sq(a), (int8_t)sq(b), 0}); run(900); };
        far("e2", "e4"); play("e7", "e5"); far("g1", "f3");
        if (has("_sel")) tap("b8");
        else if (has("_undo")) { host.order(NetSide::HOST, NetOrder::UNDO_ASK); run(300); }
        else if (has("_lost")) { host.gv.state = GuestState::LOST; run(400); }
        else if (has("_end")) { host.gv.state = GuestState::ENDED; host.gv.end = GuestEnd::CLOSED; run(400); }
        else if (has("_leave")) { click(952, 298); run(100); if (has("_leave2")) { click(952, 298); run(500); } }
        else if (has("_win")) { host.order(NetSide::HOST, NetOrder::RESIGN); run(600); }
    }
    else if (scene == "resume" || scene == "resume_two") {          // pregunta al encender
    } else if (scene == "resume_go" || scene == "resume_two_go") { click(674, 425); run(1500);
    } else if (scene == "resume_other") { click(350, 425); run(300);
    } else if (scene == "resume_back") { click(350, 425); run(300); click(884, 50); run(300);
    } else if (scene == "newgame_two") {
        ui_game_debug_tap("mode:2"); ui_game_debug_tap("name:0:Ana"); ui_game_debug_tap("name:1:Luis");
    } else if (scene == "newgame_clock") {
        ui_game_debug_tap("mode:2"); ui_game_debug_tap("name:0:Ana"); ui_game_debug_tap("name:1:Luis"); ui_game_debug_tap("clock"); ui_game_debug_tap("clock");
    } else if (scene == "newgame_pass") {
        ui_game_debug_tap("mode:2"); ui_game_debug_tap("name:0:Ana"); ui_game_debug_tap("name:1:Luis"); ui_game_debug_tap("face");
    } else if (scene == "names") {
        ui_game_debug_tap("mode:2"); ui_game_debug_tap("edit:0");
        ui_game_debug_tap("key:A"); ui_game_debug_tap("key:n"); ui_game_debug_tap("key:a");
    } else if (scene == "names_accents") {
        ui_game_debug_tap("mode:2"); ui_game_debug_tap("edit:1"); ui_game_debug_tap("key:Acentos");
    } else if (scene == "newgame") {
        ui_game_debug_tap("lvl:3"); ui_game_debug_tap("adapt");
    } else if (scene == "newgame_black") {
        ui_game_debug_tap("lvl:5"); ui_game_debug_tap("black");
    } else {
        ui_game_debug_tap(scene == "zorro" ? "lvl:3" : "lvl:1");
        ui_game_debug_tap("play");
        run(600);
        if (scene == "click_dot") {   // toques reales (indev) sobre una casilla con punto de destino: e2 -> e4
            click(335, 475); run(400); click(335, 335); run(1500);
        } else if (scene == "select") { tap("e2"); }
        else if (scene == "mid") {
            play("e2", "e4"); play("g1", "f3"); play("f1", "c4"); tap("f3");
        } else if (scene == "capture") {
            host.load("rnbqkbnr/ppp2ppp/8/3pp3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq -", true, 0);
            run(300); play("e4", "d5"); play("d8", "d5");
        } else if (scene == "check") {
            host.load("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq -", true, 0);
            run(300);
        } else if (scene == "hint") { ui_game_debug_tap("hint"); run(300); }
        else if (scene == "promo") {
            host.load("8/P6k/8/8/8/8/8/K7 w - -", true, 1);
            run(300); tap("a7"); tap("a8");
        } else if (scene == "danger") {
            host.load("rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq -", true, 1);
            run(300); tap("d1"); tap("g4"); run(400);
        } else if (scene == "danger_undo") {
            host.load("rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq -", true, 1);
            run(300); tap("d1"); tap("g4"); run(400); ui_game_debug_tap("undo"); run(600);
        } else if (scene == "adapt") {
            host.load("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNB1KBNR w KQkq -", true, 2);
            run(300); play("e2", "e4");
        } else if (scene == "slots" || scene == "slots_confirm" || scene == "slots_loaded") {
            play("e2", "e4"); play("g1", "f3");
            ui_game_debug_tap("slots"); run(200);
            ui_game_debug_tap("save:0"); run(300);                 // hueco vacío: guarda directo
            if (scene == "slots") { /* captura con el hueco 1 ocupado */ }
            if (scene == "slots_confirm") ui_game_debug_tap("save:0");   // sobrescribir pide confirmación
            if (scene == "slots_loaded") {
                ui_game_debug_tap("lvl:4"); ui_game_debug_tap("black"); ui_game_debug_tap("play"); run(800);
                ui_game_debug_tap("slots"); run(200);
                ui_game_debug_tap("save:1"); run(300);             // otra partida (negras, Búho) en el hueco 2
                ui_game_debug_tap("load:0"); run(200); ui_game_debug_tap("load:0"); run(1800);   // cargar pide confirmación
            }
        } else if (scene.rfind("two", 0) == 0) {
            // (la partida de 1 jugador ya empezó arriba; aquí se abre una de 2 jugadores)
            ui_game_debug_tap("new"); ui_game_debug_tap("mode:2");
            ui_game_debug_tap("name:0:Ana"); ui_game_debug_tap("name:1:Luis");
            if (scene == "two_clock" || scene.find("two_flag") == 0) { ui_game_debug_tap("clock"); ui_game_debug_tap("clock"); }  // 5 min
            if (scene.find("_pass") != std::string::npos) ui_game_debug_tap("face");
            ui_game_debug_tap("play"); run(500);
            if (scene == "two") { play("e2", "e4"); play("e7", "e5"); play("g1", "f3"); }
            else if (scene == "two_black") { play("e2", "e4"); play("e7", "e5"); play("g1", "f3"); tap("g8"); }
            else if (scene == "two_white_sel") { play("e2", "e4"); play("e7", "e5"); tap("g1"); }
            else if (scene == "two_slots") {
                play("e2", "e4"); play("e7", "e5"); ui_game_debug_tap("slots"); run(200); ui_game_debug_tap("save:1"); run(400);
            }
            else if (scene == "two_touch") {
                // Toques reales (indev): botón Rendirse girado del jugador de arriba y una pieza negra
                play("e2", "e4");
                click(808, 59);          // centro del botón Rendirse girado: debe pasar a "¿Seguro?"
                click(475, 55);          // casilla g8 (caballo negro): debe seleccionarse
            }
            else if (scene == "two_win") { play("f2", "f3"); play("e7", "e5"); play("g2", "g4"); play("d8", "h4"); run(600); }
            else if (scene == "two_clock") { play("e2", "e4"); run(3000); host.left(1, 15000); run(300); }
            else if (scene == "two_flag") { play("e2", "e4"); host.left(1, 1000); run(2500); }
            else if (scene == "two_flag_undo") { play("e2", "e4"); host.left(1, 1000); run(6500); ui_game_debug_tap("undo"); run(600); play("d2", "d4"); run(2000); }
            else if (scene == "two_pass") { play("e2", "e4"); play("e7", "e5"); tap("g8"); }
            else if (scene == "two_pass_promo") { host.load("7k/8/8/8/8/8/p7/6K1 b - -", true, 1); run(300); tap("a2"); tap("a1"); }
            else if (scene == "two_pass_win") { play("f2", "f3"); play("e7", "e5"); play("g2", "g4"); play("d8", "h4"); run(600); }
            else if (scene == "two_resign") { play("e2", "e4"); ui_game_debug_tap("resign:1"); run(100); ui_game_debug_tap("resign:1"); run(600); }
            else if (scene == "two_promo") { host.load("7k/8/8/8/8/8/p7/6K1 b - -", true, 1); run(300); tap("a2"); tap("a1"); }
            else if (scene == "two_capture") { host.load("rnbqkbnr/ppp2ppp/8/3pp3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq -", true, 1); run(300); play("e4", "d5"); play("d8", "d5"); }
        } else if (scene == "back") {          // diálogo con partida en curso: aparece "Volver"
            play("e2", "e4"); ui_game_debug_tap("new"); run(300);
        } else if (scene == "back_click") {    // y al pulsarlo se vuelve a la misma partida
            play("e2", "e4"); ui_game_debug_tap("new"); run(300); click(884, 50);
        } else if (scene == "stuck") { tap("a1"); run(300);
        } else if (scene == "hint_wait") {
            ui_game_debug_tap("hint"); lv_timer_handler();
            lv_obj_update_layout(scr); lv_refr_now(d); save(out); return 0;
        } else if (scene == "win_undo") {      // deshacer después del mate: sin cartel y con la jugada retirada
            host.load("6k1/5ppp/8/8/8/8/8/R5K1 w - -", true, 1);
            run(300); play("a1", "a8"); run(4500); ui_game_debug_tap("undo"); run(600);
        } else if (scene == "win") {
            host.load("6k1/5ppp/8/8/8/8/8/R5K1 w - -", true, 1);
            run(300); play("a1", "a8"); run(400);
        } else if (scene == "lose") {
            host.load("6k1/5ppp/8/8/8/8/5PPP/R5K1 b - -", false, 5);
            run(300);
        } else if (scene == "black") {
            ui_game_debug_tap("new"); ui_game_debug_tap("black"); ui_game_debug_tap("play"); run(2500);
        }
    }
    run(500);
    save(out);
    return 0;
}
