#include "game_core.h"
#include <string.h>
#include <vector>

static uint8_t save_buf[SAVE_MAX_BYTES + CLOCK_BYTES];  // compartido: GameCore se usa desde una sola tarea

GameCore::GameCore() : rng_(2463534242u) { memset(&snap_, 0, sizeof snap_); snap_.humanWhite = true; }

uint32_t GameCore::next() {  // xorshift32
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

// Piezas que faltan de cada bando, por tipo
void missing_pieces(const int8_t *b, uint8_t white[6], uint8_t black[6]) {
    static const uint8_t init[6] = {8, 2, 2, 2, 1, 1};
    int cw[6] = {0}, cb[6] = {0};
    for (int i = 0; i < 64; i++) {
        if (b[i] > 0) cw[b[i] - 1]++;
        else if (b[i] < 0) cb[-b[i] - 1]++;
    }
    for (int t = 1; t < 5; t++) {  // las piezas de más vienen de peones coronados: esos peones no se han comido
        if (cw[t] > init[t]) cw[0] += cw[t] - init[t];
        if (cb[t] > init[t]) cb[0] += cb[t] - init[t];
    }
    for (int t = 0; t < 6; t++) {
        white[t] = cw[t] < init[t] ? init[t] - cw[t] : 0;  // las promociones pueden dar más de las iniciales
        black[t] = cb[t] < init[t] ? init[t] - cb[t] : 0;
    }
}

void GameCore::refresh() {
    const int8_t *b = ce::board();
    memcpy(snap_.board, b, 64);
    snap_.whiteToMove = ce::whiteToMove();
    snap_.status = ce::status();
    snap_.plies = ce::plies();
    snap_.hasLast = ce::lastMove(snap_.last);
    snap_.over = snap_.status >= ce::ST_MATE || resigned_ != 0;
    snap_.resigned = resigned_;
    snap_.flagFell = fell_;
    snap_.clock = clock_;
    snap_.canUndo = canUndo();
    snap_.twoPlayer = twoPlayer_;
    snap_.net = net_;
    snap_.match = match_;
    memcpy(snap_.name1, name1_, NAME_LEN);
    memcpy(snap_.name2, name2_, NAME_LEN);
    snap_.prefs = prefs_;
    snap_.nLegal = snap_.over ? 0 : ce::legalMoves(snap_.legal, 256);
    missing_pieces(b, snap_.missingWhite, snap_.missingBlack);
    snap_.coach = coach_;
    snap_.adaptive = adaptive_;
    snap_.effLevel = adaptive_ ? ad_.effective(snap_.level) : snap_.level;
    snap_.awaiting = awaiting_;
    snap_.dangerSq = awaiting_ ? danger_.square : -1;
    snap_.dangerLoss = awaiting_ ? danger_.loss : 0;
    snap_.adaptEvent = event_;
    event_ = 0;
    for (int i = 0; i < SAVE_SLOTS; i++) snap_.slots[i] = slots_[i];
    snap_.lastOp = op_;
    op_ = 0;
    snap_.hasHint = false;
    snap_.seq++;
}

void GameCore::newGame(bool humanWhite, int level, bool coach, bool adaptive) {
    NewGameOpts o;
    o.humanWhite = humanWhite;
    o.level = level;
    o.coach = coach;
    o.adaptive = adaptive;
    memcpy(o.name1, name1_, NAME_LEN);  // se conservan los nombres de la partida anterior
    memcpy(o.name2, name2_, NAME_LEN);
    o.twoPlayer = false;
    newGame(o);
}

void GameCore::newGame(const NewGameOpts &o) {
    ce::newGame();
    snap_.game++;
    autoMine_ = false;  // el registro automático sigue siendo el de la partida anterior hasta que en esta se juegue algo
    endDelta_ = 0;
    twoPlayer_ = o.twoPlayer || o.net;
    net_ = o.net;
    match_ = net_ ? o.match : 0;
    snap_.humanWhite = twoPlayer_ && !net_ ? true : o.humanWhite;
    snap_.level = o.level < 0 ? 0 : (o.level >= LEVEL_COUNT ? LEVEL_COUNT - 1 : o.level);
    coach_ = twoPlayer_ ? false : o.coach;      // sin avisos ni adaptación entre dos personas
    adaptive_ = twoPlayer_ ? false : o.adaptive;
    name_sanitize(name1_, o.name1);
    name_sanitize(name2_, o.name2);
    awaiting_ = false;
    ended_ = false;
    fromFen_ = false;
    resigned_ = 0;
    event_ = 0;
    ad_.cooldown = 0;  // el ajuste (adj) se conserva entre partidas
    clockStart(twoPlayer_ ? o.clockMin : 0);
    if (net_) { refresh(); return; }   // al arrancar no habría con quién jugarla: se recuerda la elección anterior
    // Recordar lo elegido para el próximo arranque
    prefs_.humanWhite = o.humanWhite;
    prefs_.level = (uint8_t)snap_.level;
    prefs_.coach = o.coach;
    prefs_.adaptive = o.adaptive;
    prefs_.twoPlayer = o.twoPlayer;
    prefs_.faceToFace = o.faceToFace;
    prefs_.clockMin = o.clockMin;
    memcpy(prefs_.name1, name1_, NAME_LEN);
    memcpy(prefs_.name2, name2_, NAME_LEN);
    uint8_t buf[4 + 2 * NAME_LEN + 2];
    size_t n = prefs_encode(prefs_, buf, sizeof buf);
    if (store_ && n) store_->write(PREFS_SLOT, buf, n);
    refresh();
}

void GameCore::newGameFromPrefs() {
    NewGameOpts o;
    o.humanWhite = prefs_.humanWhite;
    o.level = prefs_.level;
    o.coach = prefs_.coach;
    o.adaptive = prefs_.adaptive;
    o.twoPlayer = prefs_.twoPlayer;
    o.faceToFace = prefs_.faceToFace;
    o.clockMin = prefs_.clockMin;
    memcpy(o.name1, prefs_.name1, NAME_LEN);
    memcpy(o.name2, prefs_.name2, NAME_LEN);
    newGame(o);
}

void GameCore::loadPrefs() {
    uint8_t buf[4 + 2 * NAME_LEN + 2];
    GamePrefs p;
    int n = store_ ? store_->read(PREFS_SLOT, buf, sizeof buf) : -1;
    if (n > 0 && prefs_decode(buf, n, p)) {
        prefs_ = p;
        memcpy(name1_, p.name1, NAME_LEN);   // los nombres vuelven a estar disponibles tras reiniciar
        memcpy(name2_, p.name2, NAME_LEN);
    }
}

bool GameCore::resign(bool white) {
    if (over() || ce::plies() == 0) return false;
    resigned_ = white ? 1 : 2;
    awaiting_ = false;
    if (!ended_ && !twoPlayer_) applyResult(white != snap_.humanWhite, white == snap_.humanWhite);
    ended_ = true;
    refresh();
    return true;
}

void GameCore::clockStart(int minutes) {
    clock_.minutes = (uint8_t)minutes;
    clock_.left[0] = clock_.left[1] = minutes * 60000;
    turnPly_ = -1;
    fell_ = 0;
}

bool GameCore::clockTick(uint32_t now) {
    int32_t dt = (int32_t)(now - clockLast_);
    clockLast_ = now;
    if (!clockRunning() || dt <= 0) return false;
    int side = snap_.whiteToMove ? 0 : 1;
    if (turnPly_ != snap_.plies) { turnPly_ = snap_.plies; turnMs_ = 0; }
    if (dt > clock_.left[side]) dt = clock_.left[side];
    turnMs_ += dt;
    clock_.left[side] -= dt;
    if (clock_.left[side] > 0 || hold_) return false;
    fell_ = side + 1;
    return resign(side == 0);
}

void GameCore::clockRefund(uint32_t ms) {
    if (!clockOn() || turnPly_ != snap_.plies) return;
    if (ms > turnMs_) ms = turnMs_;
    turnMs_ -= ms;
    clock_.left[snap_.whiteToMove ? 0 : 1] += ms;
}

void GameCore::applyResult(bool humanWon, bool humanLost) {
    if (!adaptive_) return;
    int before = ad_.adj;
    ad_.onGameEnd(humanWon, humanLost);
    endDelta_ = ad_.adj - before;
}

void GameCore::checkEnd() {
    if (ended_ || !over()) return;
    ended_ = true;
    if (snap_.status != ce::ST_MATE || twoPlayer_) return;
    bool humanMated = snap_.whiteToMove == snap_.humanWhite;
    applyResult(!humanMated, humanMated);
}

bool GameCore::confirm() {
    if (!awaiting_) return false;
    awaiting_ = false;
    refresh();
    return true;
}

bool GameCore::loadFen(const char *fen, bool humanWhite, int level) {
    if (!ce::setFen(fen)) return false;
    snap_.humanWhite = humanWhite;
    snap_.level = level;
    awaiting_ = false;
    ended_ = false;
    fromFen_ = true;
    resigned_ = fell_ = 0;
    endDelta_ = 0;
    event_ = 0;
    snap_.game++;
    refresh();
    return true;
}

bool GameCore::humanMove(const ce::Move &m) { return !(net_ && !localTurn()) && personMove(m); }
bool GameCore::remoteMove(const ce::Move &m, int ply) { return match_ && ply == ce::plies() && !localTurn() && personMove(m); }

bool GameCore::attach(uint32_t match) {
    if (!net_ || !match) return false;
    match_ = match;
    refresh();
    return true;
}

bool GameCore::personMove(const ce::Move &m) {
    int before = material_balance(snap_.humanWhite);
    if (!humanToMove() || !ce::play(m)) return false;
    awaiting_ = false;
    refresh();
    checkEnd();
    if (coach_ && !twoPlayer_ && !over()) {
        danger_ = analyze_danger(snap_.humanWhite, before);
        if (danger_.found) { awaiting_ = true; refresh(); }
    }
    return true;
}

bool GameCore::cpuMove(ce::Move *played) {
    if (!cpuMayMove()) return false;
    const Level lv = tuning_.level(adaptive_ ? ad_.effective(snap_.level) : snap_.level);
    ce::Move mv;
    if ((int)(next() % 100) < lv.randomPct && snap_.nLegal > 0) {
        mv = snap_.legal[next() % snap_.nLegal];
    } else {
        int score;
        if (!ce::search({lv.depth, lv.timeMs}, mv, score)) return false;
    }
    if (!ce::play(mv)) return false;
    if (played) *played = mv;
    if (adaptive_) event_ = ad_.onMaterial(material_balance(snap_.humanWhite));  // tras la jugada de la CPU
    refresh();
    checkEnd();
    return true;
}

// Contra la máquina, si le toca al humano y solo hay una jugada, es la apertura de la CPU: no hay nada suyo que retirar.
bool GameCore::canUndo() const {
    return ce::plies() >= ((twoPlayer_ || ce::whiteToMove() != snap_.humanWhite) ? 1 : 2);
}

bool GameCore::undo() {
    if (net_ || !canUndo()) return false;
    // Con el aviso pendiente (o si ya le toca a la CPU) solo se retira la jugada del humano;
    // en su turno se retiran la respuesta de la CPU y su jugada anterior.
    // También vale con la partida terminada: si el mate lo dio el humano, basta con retirar esa jugada.
    takeBack((twoPlayer_ || snap_.whiteToMove != snap_.humanWhite) ? 1 : 2);
    return true;
}

bool GameCore::undoFor(bool white, int ply) {
    int n = snap_.whiteToMove == white ? 2 : 1;   // si ya le toca, también la respuesta del otro
    if (!match_ || ply != ce::plies() || ply < n) return false;
    takeBack(n);
    return true;
}

void GameCore::takeBack(int n) {
    ad_.adj -= endDelta_;
    endDelta_ = 0;
    resigned_ = 0;
    if (fell_) clock_.left[fell_ - 1] = CLOCK_GRACE_MS;   // si no, volvería a perder al instante
    fell_ = 0;
    turnPly_ = -1;
    while (n-- > 0 && ce::plies() > 0) ce::undoPly();
    awaiting_ = false;
    ended_ = false;
    refresh();
}

bool GameCore::hint() {
    if (!humanToMove() || twoPlayer_) return false;
    ce::Move mv;
    int score;
    if (!ce::search({4, 1500}, mv, score)) return false;
    clearEvents();
    snap_.hint = mv;
    snap_.hasHint = true;
    snap_.seq++;
    return true;
}

// ── Partidas guardadas ──────────────────────────────────────────────────
static SlotInfo slot_info(const uint8_t *buf, size_t len) {
    SlotInfo s;
    SaveReader r;
    if (!r.parse(buf, len)) return s;
    const SaveHeader &h = r.header();
    s.used = true;
    s.humanWhite = h.humanWhite;
    s.twoPlayer = h.twoPlayer;
    s.net = h.net;
    memcpy(s.name1, h.name1, NAME_LEN);
    memcpy(s.name2, h.name2, NAME_LEN);
    s.level = h.level;
    s.plies = h.plies;
    return s;
}

void GameCore::refreshSlots() {
    uint8_t *buf = save_buf;
    for (int i = 0; i < SAVE_SLOTS; i++) {
        int n = store_ ? store_->read(i, buf, SAVE_MAX_BYTES) : -1;
        slots_[i] = n > 0 ? slot_info(buf, n) : SlotInfo();
    }
    snap_.seq++;
    snap_.prefs = prefs_;  // al asignar el almacén ya están leídas las preferencias
    for (int i = 0; i < SAVE_SLOTS; i++) snap_.slots[i] = slots_[i];
}

size_t GameCore::encodeGame(uint8_t *buf) {
    if (fromFen_ || ce::plies() == 0 || resigned_) return 0;
    SaveHeader h;
    h.humanWhite = snap_.humanWhite;
    h.coach = coach_;
    h.adaptive = adaptive_;
    h.level = (uint8_t)snap_.level;
    h.adj = (int8_t)ad_.adj;
    h.twoPlayer = twoPlayer_;
    h.net = net_;
    memcpy(h.name1, name1_, NAME_LEN);
    memcpy(h.name2, name2_, NAME_LEN);
    SaveWriter w(buf, SAVE_MAX_BYTES);
    bool ok = w.begin(h);
    for (int i = 0; ok && i < ce::plies(); i++) {
        ce::Move m;
        ok = ce::historyMove(i, m) && w.add(m);
    }
    return ok ? w.finish() : 0;
}

bool GameCore::saveSlot(int slot) {
    size_t n = store_ && slot >= 0 && slot < SAVE_SLOTS ? encodeGame(save_buf) : 0;
    bool ok = n > 0 && store_->write(slot, save_buf, n);
    if (ok) refreshSlots();
    op_ = ok ? 1 : -1;
    refresh();
    return ok;
}

bool GameCore::decodeGame(const uint8_t *buf, size_t len) {
    SaveReader r;
    if (!r.parse(buf, len)) return false;
    // Guardar la partida actual para restaurarla si el hueco no se puede rejugar (jugada ilegal)
    std::vector<ce::Move> old;
    for (int i = 0; i < ce::plies(); i++) { ce::Move m; if (ce::historyMove(i, m)) old.push_back(m); }
    ce::newGame();
    bool ok = true;
    for (int i = 0; ok && i < r.header().plies; i++) ok = ce::play(r.move(i));
    if (ok) {
        const SaveHeader &h = r.header();
        snap_.humanWhite = h.humanWhite;
        snap_.level = h.level < LEVEL_COUNT ? h.level : LEVEL_COUNT - 1;
        twoPlayer_ = h.twoPlayer;
        net_ = h.net;
        match_ = 0;
        coach_ = h.coach && !twoPlayer_;
        adaptive_ = h.adaptive && !twoPlayer_;
        memcpy(name1_, h.name1, NAME_LEN);
        memcpy(name2_, h.name2, NAME_LEN);
        resigned_ = 0;
        ad_.adj = h.adj < -Adaptive::MAX_ADJ ? -Adaptive::MAX_ADJ : (h.adj > Adaptive::MAX_ADJ ? Adaptive::MAX_ADJ : h.adj);
        ad_.cooldown = 0;
        endDelta_ = 0;
        clockStart(twoPlayer_ ? prefs_.clockMin : 0);   // los huecos no guardan el reloj: vuelve a empezar lleno
        snap_.game++;
        awaiting_ = false;
        fromFen_ = false;
        event_ = 0;
    } else {
        ce::newGame();
        for (const ce::Move &m : old) ce::play(m);
    }
    return ok;
}

bool GameCore::loadSlot(int slot) {
    int n = (store_ && slot >= 0 && slot < SAVE_SLOTS) ? store_->read(slot, save_buf, SAVE_MAX_BYTES) : -1;
    bool ok = n > 0 && decodeGame(save_buf, n);
    op_ = ok ? 2 : -2;
    refresh();
    if (ok) ended_ = over();  // una partida terminada cargada no vuelve a ajustar el nivel
    return ok;
}

bool GameCore::deleteSlot(int slot) {
    bool ok = store_ && slot >= 0 && slot < SAVE_SLOTS && store_->erase(slot);
    if (ok) refreshSlots();
    op_ = ok ? 3 : -3;
    refresh();
    return ok;
}

// ── Guardado automático ─────────────────────────────────────────────────
// Registro = partida (mismo formato que los huecos) + reloj.
static uint32_t auto_sig(const uint8_t *buf, size_t n) { return (uint32_t)n << 16 | buf[n - 2] | buf[n - 1] << 8; }

void GameCore::readAuto() {
    int n = store_ ? store_->read(AUTO_SLOT, save_buf, sizeof save_buf) : -1;
    snap_.resume = n > (int)CLOCK_BYTES ? slot_info(save_buf, n - CLOCK_BYTES) : SlotInfo();
    autoSig_ = snap_.resume.used ? auto_sig(save_buf, n - CLOCK_BYTES) : 0;
}

bool GameCore::eraseAuto() {
    if (!autoSig_ || !store_->erase(AUTO_SLOT)) return false;
    autoSig_ = 0;
    return true;
}

bool GameCore::autosave() {
    if (!store_ || fromFen_) return false;
    if (over()) return eraseAuto();
    if (!humanToMove()) return false;                    // con la CPU por contestar vale el turno anterior
    if (!canUndo()) return autoMine_ && eraseAuto();     // se deshizo todo: no queda nada que recuperar
    size_t n = encodeGame(save_buf);
    if (!n) return false;
    uint32_t sig = auto_sig(save_buf, n);
    if (sig == autoSig_) { autoMine_ = true; return false; }                  // ya está guardada tal cual: no se gasta flash
    clock_encode(clock_, save_buf + n);
    if (!store_->write(AUTO_SLOT, save_buf, n + CLOCK_BYTES)) return false;
    autoSig_ = sig;
    autoMine_ = true;
    return true;
}

bool GameCore::resumeAuto() {
    int n = store_ ? store_->read(AUTO_SLOT, save_buf, sizeof save_buf) : -1;
    bool ok = n > (int)CLOCK_BYTES && decodeGame(save_buf, n - CLOCK_BYTES);
    if (ok) {
        ClockState c;
        clock_decode(save_buf + n - CLOCK_BYTES, c);   // si el reloj no es válido, se sigue sin él
        clock_ = twoPlayer_ ? c : ClockState();
        autoMine_ = true;
    } else {
        eraseAuto();   // no se puede rejugar: que no se vuelva a ofrecer
    }
    op_ = ok ? 4 : -4;
    refresh();
    if (ok) ended_ = over();
    return ok;
}
