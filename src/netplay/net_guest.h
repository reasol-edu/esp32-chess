// Esta pantalla como invitada de otra: mira qué partidas ofrecen los aparatos encontrados, pide sitio, sigue la partida y manda las
// órdenes. Solo usa sockets y la hora que le den, así que corre igual en la placa y en el PC (tools/net/guest.cpp).
// step() hace todo el trabajo de red y puede tardar unos segundos si el otro no contesta: va en su propia tarea. Lo demás no espera
// nunca y se puede llamar desde cualquiera.
#pragma once
#include <mutex>
#include "net_proto.h"

constexpr int FOUND_MAX = 8;
struct FoundGame {
    uint32_t ip = 0;                 // primer octeto en el byte alto, como en ip_logic.h
    uint16_t port = 80;
    bool answered = false;           // ya ha contestado; si no, aún se le pregunta (o no hay nadie)
    HelloMsg hello;
    uint32_t next = 0;
    uint8_t misses = 0;
    bool keep = false;               // escrita a mano: no se quita aunque no conteste
};

enum class GuestState : uint8_t { OFF, CALLING, ASKING, PLAYING, LOST, ENDED };   // LOST: se ha cortado y se reintenta
enum class GuestEnd : uint8_t { NONE, NO_ANSWER, REFUSED, REFUSED_BEFORE, BUSY, CLOSED, API };
struct GuestView {
    GuestState state = GuestState::OFF;
    GuestEnd end = GuestEnd::NONE;   // con ENDED: por qué
    int api = 0;                     // con GuestEnd::API: la del otro
    char host[NAME_LEN] = "";        // quién ofrecía la partida
    bool board = false;              // hay una partida que enseñar (también tras acabar, hasta leave())
    bool operator==(const GuestView &o) const { return state == o.state && end == o.end && api == o.api && board == o.board && !strcmp(host, o.host); }
};

class NetGuest {
public:
    explicit NetGuest(uint32_t (*now)()) : now_(now) {}
    // Búsqueda
    void find(bool on);
    bool finding() const { return finding_; }
    void add(uint32_t ip, bool byHand = false, uint16_t port = 80);
    int games(FoundGame *out, int max);
    // Partida
    void join(uint32_t ip, const char *name, uint16_t port = 80);
    void order(NetOrder o, const ce::Move &m = {0, 0, 0});   // sobre la posición que se ve ahora
    void leave();
    GuestView view();
    bool board() { return view().board; }
    bool poll(uint32_t &seen, Snapshot &out);
    NetView net();
    void clock(ClockState &c, bool &running);

    bool step();                         // false si no hay nada que hacer: quien la llama descansa

private:
    struct Order { NetCmd cmd; };
    struct Addr { uint32_t ip = 0; uint16_t port = 80; };
    void set(GuestState s, GuestEnd e = GuestEnd::NONE);
    void finish(GuestEnd e);
    void hang_up();
    void do_join(const Addr &a, const char *name);
    bool send_cmd(NetVerb v, const NetCmd &c, ReplyMsg &r);
    void reopen();
    void listen();
    void event(char *name, char *data, size_t n);
    bool look();
    bool out_of_time();

    uint32_t (*now_)();
    std::mutex mu_;                      // protege lo compartido; nunca se tiene cogido mientras se usa la red
    // Compartido
    volatile bool finding_ = false;
    FoundGame found_[FOUND_MAX];
    int nFound_ = 0;
    bool wantJoin_ = false, wantLeave_ = false;
    Addr joinTo_;
    char joinName_[NAME_LEN] = "";
    Order orders_[4];
    int nOrders_ = 0;
    GuestView view_;
    Snapshot snap_;
    NetView net_;
    bool running_ = false;
    uint32_t seq_ = 0, clockAt_ = 0;
    // Solo de la tarea
    Addr at_;
    char key_[NET_KEY_LEN] = "";
    int fd_ = -1;
    bool headed_ = false;                // ya ha pasado la cabecera de la respuesta
    uint32_t heard_ = 0, pinged_ = 0, retry_ = 0;
    char buf_[PLAYER_MAX + 64];
    size_t len_ = 0;
    Snapshot tmp_;
};
