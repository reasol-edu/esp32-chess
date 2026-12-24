#include "game_service.h"
#include <esp_random.h>

void GameService::begin() {
    q_ = xQueueCreate(8, sizeof(Cmd));
    mu_ = xSemaphoreCreateMutex();
    moves_ = (ce::Move *)heap_caps_malloc(VIEW_MAX_PLIES * sizeof(ce::Move), MALLOC_CAP_SPIRAM);
    core_.seed(esp_random());
    core_.setStore(&nvs_);
    core_.newGameFromPrefs();  // la última elección (modo, nivel, nombres…) sobrevive al reinicio
    publish();
    // Núcleo 1: LVGL y la E/S corren en el 0 (loop() va ahí por -DARDUINO_RUNNING_CORE=0 en platformio.ini). Pila generosa: la búsqueda es recursiva.
    xTaskCreatePinnedToCore(taskEntry, "chess", 24 * 1024, this, 1, nullptr, 1);
}

void GameService::post(const Cmd &c) { xQueueSend(q_, &c, pdMS_TO_TICKS(20)); }
void GameService::post_new(const NewGameOpts &o) { Cmd c{}; c.type = NEW; c.opts = o; post(c); }
void GameService::post_human_move(const ce::Move &m) { Cmd c{}; c.type = MOVE; c.move = m; post(c); }
void GameService::post_undo() { Cmd c{}; c.type = UNDO; post(c); }
void GameService::post_hint() { Cmd c{}; c.type = HINT; post(c); }
void GameService::post_confirm() { Cmd c{}; c.type = CONFIRM; post(c); }
void GameService::post_resign(bool white) { Cmd c{}; c.type = RESIGN; c.white = white; post(c); }
void GameService::post_save(int s) { Cmd c{}; c.type = SAVE; c.slot = s; post(c); }
void GameService::post_load(int s) { Cmd c{}; c.type = LOAD; c.slot = s; post(c); }
void GameService::post_delete(int s) { Cmd c{}; c.type = DELETE_; c.slot = s; post(c); }

void GameService::post_resume() { Cmd c{}; c.type = RESUME; post(c); }

// Pone el reloj al día; si a alguien se le acaba el tiempo, publica el final
bool GameService::tick() {
    core_.clockPause(pause_);
    bool fell = core_.clockTick(millis());
    if (fell) publish();
    else share_clock();
    return fell;
}

void GameService::share_clock() {
    xSemaphoreTake(mu_, portMAX_DELAY);
    clock_ = core_.clock();
    clockRunning_ = core_.clockRunning();
    xSemaphoreGive(mu_);
}

void GameService::autosave() {
    uint32_t t0 = millis();
    if (core_.autosave()) Serial.printf("[chess] guardado automático: %lu ms\n", (unsigned long)(millis() - t0));
}

void GameService::publish() {
    xSemaphoreTake(mu_, portMAX_DELAY);
    // Si la UI aún no ha visto el anterior, sus avisos de un solo uso no se pueden perder al sobrescribirlo
    bool unseen = pubSeq_ != seenSeq_;
    int op = unseen ? pub_.lastOp : 0, ev = unseen ? pub_.adaptEvent : 0;
    pub_ = core_.snap();
    core_.clearEvents();
    if (!pub_.lastOp) pub_.lastOp = op;
    if (!pub_.adaptEvent) pub_.adaptEvent = ev;
    if (moves_) for (int i = 0; i < pub_.plies && i < VIEW_MAX_PLIES; i++) ce::historyMove(i, moves_[i]);
    clock_ = core_.clock();
    clockRunning_ = core_.clockRunning();
    pub_.seq = ++pubSeq_;
    xSemaphoreGive(mu_);
}

bool GameService::poll(Snapshot &out) {
    bool changed = false;
    xSemaphoreTake(mu_, portMAX_DELAY);
    if (pubSeq_ != seenSeq_) {
        out = pub_;
        seenSeq_ = pubSeq_;
        changed = true;
    }
    xSemaphoreGive(mu_);
    return changed;
}

// Para la página web: cada quien lleva su `seen`, así que no interfiere con poll()
bool GameService::view(uint32_t &seen, GameView &out) {
    xSemaphoreTake(mu_, portMAX_DELAY);
    bool changed = moves_ && seen != pubSeq_;
    if (changed) {
        seen = pubSeq_;
        view_from(out, pub_);
        memcpy(out.moves, moves_, out.plies * sizeof *moves_);
    }
    xSemaphoreGive(mu_);
    return changed;
}

void GameService::clock(ClockState &c, bool &running) {
    xSemaphoreTake(mu_, portMAX_DELAY);
    c = clock_;
    running = clockRunning_;
    xSemaphoreGive(mu_);
}

// Si le toca a la CPU: el snapshot anterior ya mostró "piensa..."; ahora busca y publica la jugada.
void GameService::thinkIfNeeded() {
    if (!core_.cpuMayMove()) return;  // sin aviso de peligro pendiente
    uint32_t t0 = millis();
    core_.cpuMove();
    uint32_t dt = millis() - t0;
    Serial.printf("[chess] CPU nivel %d: %lu ms\n", core_.snap().level, (unsigned long)dt);
    // Pausa mínima: los niveles bajos contestan en milisegundos y así parece que piensan; en los demás, da tiempo a ver
    // la jugada propia antes de una respuesta inmediata (forzada). Una orden nueva de la UI la interrumpe.
    const uint32_t minMs = core_.snap().level <= 2 ? 800 : 500;
    Cmd c;
    if (dt < minMs) xQueuePeek(q_, &c, pdMS_TO_TICKS(minMs - dt));
    publish();
}

void GameService::run() {
    // Escribir en la flash detiene los dos núcleos un momento: se espera a que la partida lleve un rato quieta, con la
    // animación de la última jugada (280 ms) ya terminada.
    const uint32_t QUIET_MS = 800, CLOCK_MS = 100;
    bool unsaved = false;
    uint32_t changed = 0;
    Cmd c;
    for (;;) {
        uint32_t idle = millis() - changed;
        uint32_t wait = !unsaved ? UINT32_MAX : idle < QUIET_MS ? QUIET_MS - idle : 0;
        if (core_.clockOn() && wait > CLOCK_MS) wait = CLOCK_MS;
        bool got = xQueueReceive(q_, &c, wait == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(wait)) == pdTRUE;
        if (tick()) { unsaved = true; changed = millis(); }
        if (!got) {
            if (unsaved && millis() - changed >= QUIET_MS) { autosave(); unsaved = false; }
            continue;
        }
        unsaved = true;
        switch (c.type) {
            case NEW: core_.newGame(c.opts); break;
            case MOVE: core_.humanMove(c.move); break;
            case UNDO: core_.undo(); break;
            case HINT:  // si ya hay otra orden esperando (jugó sin esperar a la pista), la pista sobra
                if (!uxQueueMessagesWaiting(q_)) core_.hint();
                if (uxQueueMessagesWaiting(q_)) continue;
                break;
            case CONFIRM: core_.confirm(); break;
            case RESIGN: core_.resign(c.white); break;
            case SAVE: core_.saveSlot(c.slot); break;
            case LOAD: core_.loadSlot(c.slot); break;
            case RESUME: core_.resumeAuto(); break;
            case DELETE_: core_.deleteSlot(c.slot); break;
        }
        publish();
        if (!uxQueueMessagesWaiting(q_)) thinkIfNeeded();  // con órdenes pendientes, primero se atienden
        changed = millis();
    }
}
