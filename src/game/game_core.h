// Lógica de una partida humano–CPU sobre el motor (namespace ce). No usa LVGL ni FreeRTOS: en el
// dispositivo la envuelve GameService (una tarea), en el simulador y en los tests se llama directo.
// No es reentrante.
#pragma once
#include "chess_api.h"
#include "difficulty.h"
#include "adaptive.h"
#include "danger.h"
#include "save_format.h"
#include "save_store.h"

// Opciones de una partida nueva.
struct NewGameOpts {
    bool humanWhite = true;
    int level = 1;
    bool coach = true, adaptive = true;
    bool faceToFace = true;                        // solo UI (dos jugadores): se recuerda entre arranques
    uint8_t clockMin = 0;                          // solo UI (dos jugadores): minutos de reloj, 0 = sin reloj
    bool twoPlayer = false;                        // dos personas, sin CPU
    bool net = false;                              // y una de ellas por red (implica twoPlayer): humanWhite es el color de este aparato
    uint32_t match = 0;                            // identificador de la partida en red (aleatorio, distinto de 0)
    char name1[NAME_LEN] = {0}, name2[NAME_LEN] = {0};  // jugador 1 (blancas en 2 jugadores) y jugador 2
};

struct Snapshot {
    uint32_t game;   // número de partida: cambia con cada partida nueva o cargada
    int8_t board[64];
    bool whiteToMove;
    ce::Status status;
    int plies;
    bool hasLast;
    ce::Move last;
    int nLegal;
    ce::Move legal[256];
    uint8_t missingWhite[6];  // piezas blancas capturadas por tipo (P N B R Q K=0)
    uint8_t missingBlack[6];
    bool humanWhite;
    int level;       // nivel elegido
    int effLevel;    // nivel efectivo (distinto si el modo adaptable ha ajustado)
    bool coach, adaptive;
    bool awaiting;   // aviso de peligro pendiente: la CPU espera la decisión del humano
    int dangerSq, dangerLoss;
    int adaptEvent;  // −1 afloja, +1 aprieta (solo en el snapshot que lo provoca)
    SlotInfo slots[SAVE_SLOTS];  // resumen de las partidas guardadas
    bool twoPlayer;
    bool net;        // un color lo juega alguien por red; el de este aparato es humanWhite
    uint32_t match;  // identificador de la partida en red; 0 = no hay nadie al otro lado (p. ej. recién cargada)
    bool canUndo;    // hay alguna jugada de una persona que retirar
    bool over;       // fin de partida (mate, tablas o rendición)
    int resigned;    // 0 nadie, 1 se rindieron las blancas, 2 las negras
    char name1[NAME_LEN], name2[NAME_LEN];
    GamePrefs prefs; // últimas opciones elegidas (para precargar el diálogo)
    int lastOp;      // última operación de guardado: 1 guardada, 2 cargada, 3 borrada, 4 reanudada; en negativo, fallo de cada una
    SlotInfo resume;     // partida interrumpida que había al arrancar (guardado automático)
    ClockState clock;    // reloj al publicar este snapshot; el que corre se consulta aparte
    int flagFell;        // a quién se le acabó el tiempo: 0 nadie, 1 blancas, 2 negras (y entonces `resigned` vale lo mismo)
    bool hasHint;
    ce::Move hint;
    uint32_t seq;  // se incrementa con cada cambio
};

void missing_pieces(const int8_t *board, uint8_t white[6], uint8_t black[6]);   // las comidas, por tipo

class GameCore {
public:
    GameCore();
    void seed(uint32_t s) { rng_ = s ? s : 1; }
    void newGame(const NewGameOpts &o);
    void newGame(bool humanWhite, int level, bool coach = true, bool adaptive = true);
    bool resign(bool white);            // rendición de un bando
    void newGameFromPrefs();            // arranque: empieza con lo elegido la última vez
    bool loadFen(const char *fen, bool humanWhite, int level);  // posición arbitraria (tests, problemas)
    bool humanToMove() const { return !over() && (twoPlayer_ || snap_.whiteToMove == snap_.humanWhite); }  // en 2 jugadores siempre le toca a una persona
    bool cpuToMove() const { return !twoPlayer_ && snap_.whiteToMove != snap_.humanWhite && !over(); }
    bool cpuMayMove() const { return cpuToMove() && !awaiting_; }  // turno de la CPU y sin aviso pendiente
    bool confirm();
    // Partidas guardadas (3 huecos). Sin almacén asignado, todo falla sin efecto.
    void setStore(SaveStore *s) { store_ = s; loadPrefs(); refreshSlots(); readAuto(); }
    void refreshSlotsForTest() { refreshSlots(); }  // si el almacén se modifica por fuera
    bool saveSlot(int slot);    // guarda la partida actual
    bool loadSlot(int slot);    // sustituye la actual; si el hueco es inválido, la actual no cambia
    bool deleteSlot(int slot);                     // el humano sigue adelante pese al aviso
    // Guardado automático: llamar cuando la partida lleva un momento quieta. Escribe solo si le toca a una persona y la
    // partida ha cambiado; borra el registro si ha terminado. Devuelve true si ha tocado el almacén.
    bool autosave();
    bool resumeAuto();          // recupera la partida interrumpida
    bool over() const { return snap_.status >= ce::ST_MATE || resigned_ != 0; }
    bool humanMove(const ce::Move &m);  // jugada hecha en este aparato (debe ser legal y de su color)
    // Partida en red. `ply` son las jugadas que había al dar la orden: si ya no cuadra, llega tarde o repetida y no se hace nada.
    bool remoteMove(const ce::Move &m, int ply);
    bool undoFor(bool white, int ply);  // deshace hasta devolver el turno a ese bando (acordado entre los dos)
    bool attach(uint32_t match);        // vuelve a haber alguien al otro lado de una partida en red cargada o interrumpida
    bool cpuMove(ce::Move *played = nullptr);  // calcula y juega la respuesta de la CPU
    bool undo();                        // deshace hasta devolver el turno al humano (en red, solo con undoFor)
    bool hint();                        // calcula una pista para el humano
    void tune(const Tuning &t) { tuning_ = t; }   // vale desde la siguiente jugada de la CPU
    void stopSearch() { ce::stop(); }
    const Snapshot &snap() const { return snap_; }
    // Reloj de dos jugadores: corre para quien tiene el turno desde la primera jugada. Hay que llamar a clockTick a menudo y
    // justo antes de cada orden, para que el tiempo se cargue a quien le tocaba. Devuelve true si a alguien se le ha acabado
    // (pierde: queda como una rendición).
    bool clockTick(uint32_t nowMs);
    void clockPause(bool on) { paused_ = on; }
    void clockHold(bool on) { hold_ = on; }     // a cero, esperar en vez de dar la partida por perdida
    void clockRefund(uint32_t ms);              // devuelve a quien le toca hasta `ms` de lo gastado en este turno
    bool clockOn() const { return twoPlayer_ && clock_.minutes && !over() && snap_.plies > 0; }   // en juego, aunque esté en pausa
    bool clockRunning() const { return clockOn() && !paused_; }
    const ClockState &clock() const { return clock_; }
    void setClock(const ClockState &c) { clock_ = snap_.clock = c; turnPly_ = -1; }
    void clearEvents() { snap_.lastOp = snap_.adaptEvent = 0; }  // avisos de un solo uso, ya entregados

private:
    uint32_t next();
    void refresh();
    Snapshot snap_;
    uint32_t rng_;
    bool coach_ = true, adaptive_ = true, awaiting_ = false, ended_ = false;
    int event_ = 0;
    int endDelta_ = 0;  // lo que cambió el ajuste al acabar la partida (se revierte si se deshace)
    bool canUndo() const;
    void applyResult(bool humanWon, bool humanLost);
    Danger danger_;
    Adaptive ad_;
    Tuning tuning_;
    void checkEnd();
    void refreshSlots();
    size_t encodeGame(uint8_t *buf);                  // partida actual; longitud o 0 si no se puede guardar
    bool decodeGame(const uint8_t *buf, size_t len);  // la sustituye; si no es válida, la actual no cambia
    void readAuto();
    bool eraseAuto();
    uint32_t autoSig_ = 0;   // huella (longitud y CRC) de lo que hay en el registro automático; 0 = vacío
    bool autoMine_ = false;  // ese registro es de la partida en curso, no de una anterior
    SaveStore *store_ = nullptr;
    SlotInfo slots_[SAVE_SLOTS];
    bool fromFen_ = false, twoPlayer_ = false, net_ = false;
    uint32_t match_ = 0;
    bool personMove(const ce::Move &m);
    void takeBack(int n);
    bool localTurn() const { return snap_.whiteToMove == snap_.humanWhite; }
    int resigned_ = 0;
    char name1_[NAME_LEN] = {0}, name2_[NAME_LEN] = {0};
    GamePrefs prefs_;
    void loadPrefs();  // posición inicial no estándar: no se puede guardar
    int op_ = 0;
    void clockStart(int minutes);
    ClockState clock_;
    uint32_t clockLast_ = 0;
    bool paused_ = false, hold_ = false;
    int turnPly_ = -1;
    uint32_t turnMs_ = 0;    // lo que se le ha contado a quien le toca en este turno
    int fell_ = 0;           // como Snapshot::flagFell
    static constexpr int32_t CLOCK_GRACE_MS = 60000;   // lo que recibe quien se quedó sin tiempo si se deshace
};
