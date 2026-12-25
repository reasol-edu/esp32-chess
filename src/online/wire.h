// Una conexión con el servidor, cifrada o no. En la placa usa esp-tls; en el PC, sockets sin cifrar, para probar contra un servidor local.
#pragma once
#include "srv_proto.h"

enum class WireFail : uint8_t { NONE, DNS, CONNECT, CERT };   // CERT: ha contestado, pero no es de fiar

class Wire {
public:
    ~Wire() { close(); }
    bool open(const SrvAddr &a);                  // puede tardar unos segundos
    void close();
    bool up() const { return fd_ >= 0; }
    bool write(const char *b, size_t n);
    int read(char *b, size_t cap, int wait_ms);   // >0 bytes; 0 aún nada; -1 se ha cerrado
    WireFail fail() const { return fail_; }

private:
    bool wait(bool write, int ms);
    int fd_ = -1;
    void *tls_ = nullptr;
    WireFail fail_ = WireFail::NONE;
};
