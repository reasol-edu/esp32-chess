#include "srv_link.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_tls.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static const int DIAL_MS = 6000, WRITE_MS = 5000;

bool SrvLink::wait(bool write, int ms) {
    fd_set s;
    FD_ZERO(&s);
    FD_SET(fd_, &s);
    timeval t = {ms / 1000, (ms % 1000) * 1000};
    return select(fd_ + 1, write ? nullptr : &s, write ? &s : nullptr, nullptr, &t) > 0;
}

static void tune(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);   // las órdenes son cortas y tienen prisa
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

#ifdef ESP_PLATFORM
// Las bibliotecas de Arduino reservan la memoria del cifrado en la interna, la misma que necesita el WiFi: con dos conexiones abiertas se
// queda sin sitio y la placa se reinicia (sdio_push_data_to_queue). En la PSRAM sobra. Se enlaza con -Wl,--wrap (platformio.ini).
extern "C" void *__wrap_esp_mbedtls_mem_calloc(size_t n, size_t z) {
    void *p = heap_caps_calloc(n, z, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(n, z, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static bool dial_tls(const SrvAddr &a, esp_tls_t *&t, int &fd, LinkFail &fail) {
    esp_tls_cfg_t c = {};
    c.timeout_ms = DIAL_MS;
#ifdef SRV_TEST_CA   // solo para las pruebas de tools/online
    static const char CA[] = SRV_TEST_CA;
    c.cacert_buf = (const unsigned char *)CA;
    c.cacert_bytes = sizeof CA;
    c.common_name = SRV_TEST_NAME;
#else
    c.crt_bundle_attach = esp_crt_bundle_attach;
#endif
    t = esp_tls_init();
    if (!t) { fail = LinkFail::CONNECT; return false; }
    if (esp_tls_conn_new_sync(a.host, strlen(a.host), a.port, &c, t) == 1) return esp_tls_get_conn_sockfd(t, &fd) == ESP_OK;
    esp_tls_error_handle_t e;
    int code = 0, flags = 0;
    fail = LinkFail::CONNECT;
    if (esp_tls_get_error_handle(t, &e) == ESP_OK) {
        const esp_err_t last = esp_tls_get_and_clear_last_error(e, &code, &flags);
        if (last == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) fail = LinkFail::DNS;
        else if (last == ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED) fail = LinkFail::CERT;
    }
    esp_tls_conn_destroy(t);
    t = nullptr;
    return false;
}
static bool again(int k) { return k == ESP_TLS_ERR_SSL_WANT_READ || k == ESP_TLS_ERR_SSL_WANT_WRITE; }
#endif

bool SrvLink::open(const SrvAddr &a) {
    close();
    fail_ = LinkFail::NONE;
#ifdef ESP_PLATFORM
    if (!esp_netif_get_default_netif()) { fail_ = LinkFail::CONNECT; return false; }   // sin red, lwIP puede no haber arrancado, y preguntarle reinicia la placa
    if (a.tls) {
        esp_tls_t *t = nullptr;
        if (!dial_tls(a, t, fd_, fail_)) { fd_ = -1; return false; }
        tls_ = t;
        tune(fd_);
        return true;
    }
#else
    if (a.tls) { fail_ = LinkFail::CERT; return false; }   // en el PC no se cifra
#endif
    addrinfo hint = {}, *r = nullptr;
    hint.ai_family = AF_INET;
    hint.ai_socktype = SOCK_STREAM;
    char port[8];
    snprintf(port, sizeof port, "%u", a.port);
    if (getaddrinfo(a.host, port, &hint, &r) || !r) { fail_ = LinkFail::DNS; return false; }
    fd_ = socket(r->ai_family, r->ai_socktype, r->ai_protocol);
    if (fd_ >= 0) {
        tune(fd_);
        int e = 0;
        socklen_t n = sizeof e;
        if (connect(fd_, r->ai_addr, r->ai_addrlen) && (errno != EINPROGRESS || !wait(true, DIAL_MS) || getsockopt(fd_, SOL_SOCKET, SO_ERROR, &e, &n) || e)) { ::close(fd_); fd_ = -1; }
    }
    freeaddrinfo(r);
    if (fd_ < 0) fail_ = LinkFail::CONNECT;
    return fd_ >= 0;
}

void SrvLink::close() {
#ifdef ESP_PLATFORM
    if (tls_) { esp_tls_conn_destroy((esp_tls_t *)tls_); tls_ = nullptr; fd_ = -1; }
#endif
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

bool SrvLink::write(const char *b, size_t n) {
    while (n && fd_ >= 0) {
        int k;
#ifdef ESP_PLATFORM
        if (tls_) { k = esp_tls_conn_write((esp_tls_t *)tls_, b, n); if (again(k)) k = 0; else if (k <= 0) return false; }
        else
#endif
        { k = send(fd_, b, n, MSG_NOSIGNAL); if (k < 0) { if (errno != EAGAIN && errno != EWOULDBLOCK) return false; k = 0; } }
        if (!k && !wait(true, WRITE_MS)) return false;
        b += k;
        n -= k;
    }
    return !n;
}

int SrvLink::read(char *b, size_t cap, int ms) {
    if (fd_ < 0) return -1;
    for (int turn = 0; turn < 2; turn++) {   // antes de esperar se mira: puede haber algo ya descifrado
        int k;
#ifdef ESP_PLATFORM
        if (tls_) { k = esp_tls_conn_read((esp_tls_t *)tls_, b, cap); if (k > 0) return k; if (!again(k)) return -1; }
        else
#endif
        { k = recv(fd_, b, cap, 0); if (k > 0) return k; if (!k || (errno != EAGAIN && errno != EWOULDBLOCK)) return -1; }
        if (turn || !wait(false, ms)) return 0;
    }
    return 0;
}
