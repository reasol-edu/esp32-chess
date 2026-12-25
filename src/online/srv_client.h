// Esta pantalla como cliente de un servidor edu-chess: entra (como invitada o vinculada a un usuario), sigue la lista de partidas, crea, se
// une, juega o mira. step() hace todo el trabajo de red y puede tardar unos segundos: va en su propia tarea. Lo demás no espera nunca y se
// puede llamar desde cualquiera. Corre igual en la placa y en el PC (tools/online).
#pragma once
#include <mutex>
#include "net_guest.h"
#include "srv_proto.h"
#include "srv_link.h"

enum class SrvState : uint8_t { OFF, CALLING, GATE, PAIRING, LOBBY, WAITING, GAME, FAILED };
// GATE: hay que entrar. WAITING: he creado una y espero rival. GAME: hay un tablero que enseñar
enum class SrvFail : uint8_t { NONE, ADDRESS, NO_ANSWER, CERT, NOT_OURS, OLDER, NEWER, SETUP, NO_GUESTS, NAME, EXPIRED, TAKEN, BUSY, MANY, GONE, NO_CODE, USERS, SLOW, PASSWORD, OTHER };

struct SrvView {
    SrvState state = SrvState::OFF;
    SrvFail fail = SrvFail::NONE;      // con FAILED, por qué; en los demás, lo último que no ha podido ser
    uint32_t failSeq = 0;              // cambia con cada fallo, para enseñarlo una vez
    bool lost = false;                 // se ha cortado y se reintenta
    bool busy = false;                 // hay algo pedido y sin contestar
    bool guests = false, guest = false;
    char name[NAME_LEN] = "", server[SRV_TITLE_LEN] = "";
    char code[8] = "";                 // el de vincular, o el de la partida privada que espera rival
    SrvAddr addr;
    uint8_t minutes = 0;               // de la que espera rival
};

// Lo que usa la interfaz. En el simulador, uno de mentira.
struct OnlineHost {
    virtual ~OnlineHost() {}
    virtual void address(char out[SRV_ADDR_LEN]) = 0;               // la del servidor; "" si no se ha puesto
    virtual AddrError set_address(const char *text) = 0;            // la guarda; "" la quita
    virtual void online(bool on) = 0;                               // conectarse o dejarlo
    virtual SrvView online_view() = 0;
    virtual bool online_list(uint32_t &seen, SrvList &out) = 0;     // true si ha cambiado
    virtual void enter_guest(const char *name) = 0;
    virtual void pair() = 0;
    virtual void back() = 0;                                        // dejar de vincular, o retirar la que espera rival
    virtual void logout() = 0;
    virtual void create(const SrvNew &o) = 0;
    virtual void join(const char *id) = 0;
    virtual void join_code(const char *code) = 0;
    virtual void open_game(const char *id) = 0;                     // seguir una mía o mirar la de otros
};

class SrvClient {
public:
    explicit SrvClient(uint32_t (*now)()) : now_(now), sse_(buf_, sizeof buf_) {}
    void start(const SrvAddr &a, const char *token);
    void stop();
    SrvView view();
    bool list(uint32_t &seen, SrvList &out);
    void enter_guest(const char *name) { ask(Ask::GUEST, name); }
    void pair() { ask(Ask::PAIR); }
    void back() { ask(Ask::BACK); }
    void logout() { ask(Ask::LOGOUT); }
    void create(const SrvNew &o);
    void join(const char *id) { ask(Ask::JOIN, id); }
    void join_code(const char *code) { ask(Ask::CODE, code); }
    void open_game(const char *id) { ask(Ask::OPEN, id); }
    bool take_token(char out[SRV_TOKEN_LEN]);   // la clave ha cambiado y hay que guardarla ("" = ya no hay)
    // La partida: lo mismo que NetGuest
    bool board();
    GuestView guest();
    bool poll(uint32_t &seen, Snapshot &out);
    NetView net();
    void clock(ClockState &c, bool &running);
    void order(NetOrder o, const ce::Move &m = {0, 0, 0});
    void leave() { ask(Ask::LEAVE); }

    bool step();                                // false si no hay prisa: quien la llama descansa

private:
    enum class Ask : uint8_t { NONE, GUEST, PAIR, BACK, LOGOUT, CREATE, JOIN, CODE, OPEN, LEAVE };
    struct Order { NetOrder what; int v; ce::Move move; };
    void ask(Ask a, const char *arg = "");
    void fail(SrvFail f, bool fatal = false);
    void go(SrvState s);
    int call(const char *method, const char *path, const char *body);   // estado HTTP, o -1; el cuerpo queda en ans_
    SrvFail why(int status);
    void hello();
    void do_ask(Ask a, const char *arg, const SrvNew &n);
    void sit(const char *id);                   // seguir una partida
    void lobby();
    void dial();
    void listen();
    void gone();
    void event(const char *name, char *data, size_t n);
    static void on_event(void *self, const char *name, char *data, size_t n) { ((SrvClient *)self)->event(name, data, n); }
    void set_token(const char *t);
    bool out_of_time();

    uint32_t (*now_)();
    std::mutex mu_;                             // protege lo compartido; nunca se tiene cogido mientras se usa la red
    // Compartido
    bool on_ = false, restart_ = false;
    SrvAddr newAddr_;
    char newToken_[SRV_TOKEN_LEN] = "";
    Ask ask_ = Ask::NONE;
    char arg_[NAME_LEN] = "";
    SrvNew new_;
    Order orders_[4];
    int nOrders_ = 0;
    SrvView view_;
    SrvList list_;
    uint32_t listSeq_ = 1, seq_ = 0, clockAt_ = 0;
    Snapshot snap_;
    NetView net_;
    SrvGame game_;
    bool ended_ = false;                        // la partida ya no está en el servidor
    bool saveToken_ = false;
    char token_[SRV_TOKEN_LEN] = "";
    // Solo de la tarea
    SrvAddr addr_;
    SrvLink cmd_, live_;
    HttpReader head_;
    char id_[SRV_ID_LEN] = "";                  // la partida que se sigue; "" = la lista
    char poll_[SRV_TOKEN_LEN] = "";
    uint32_t retry_ = 0, heard_ = 0, pinged_ = 0, polled_ = 0;
    int tries_ = 0;
    char in_[1024], body_[1024], ans_[1200], buf_[12 * 1024];
    SseReader sse_;
    SrvList tmpList_;
    Snapshot tmp_;
};
