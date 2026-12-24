// Ajustes del aparato (red y PIN) y su formato binario. Lógica pura, probada en el PC (test/test_config).
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr int SSID_LEN = 33, WPASS_LEN = 65, HOST_LEN = 33;   // con el NUL
#define DEFAULT_HOST "ajedrez"

struct Settings {
    bool wifiOn = false;
    bool ipManual = false;                        // false = DHCP; los valores se conservan aunque no se usen
    char ssid[SSID_LEN] = "", pass[WPASS_LEN] = "";
    char host[HOST_LEN] = DEFAULT_HOST;           // nombre mDNS, sin ".local"
    uint32_t ip = 0, mask = 0, gw = 0, dns = 0;   // primer octeto en el byte alto (ver ip_logic.h)
    char pin[5] = "";                             // "" = sin PIN
    bool webOn = false;                           // página para seguir la partida desde un navegador
    bool playOn = false;                          // se puede jugar contra alguien del mismo WiFi (independiente de webOn)
    bool updNotify = false;                       // mirar una vez al día si hay una versión nueva (instalar es siempre a mano)
    char webCode[5] = "";                         // código de 4 cifras para verla; "" = sin código
};

constexpr size_t SETTINGS_BYTES = 3 + SSID_LEN + WPASS_LEN + HOST_LEN + 16 + 5 + 5 + 2;
constexpr size_t SETTINGS_BYTES_V1 = SETTINGS_BYTES - 5;                // sin el código de la web; se sigue leyendo
size_t settings_encode(const Settings &s, uint8_t *buf, size_t cap);    // longitud o 0
bool settings_decode(const uint8_t *buf, size_t len, Settings &out);    // si no es válido, no toca out

// Nombre mDNS válido: minúsculas, cifras y guiones interiores. Las tildes y la ñ se simplifican; si no queda nada, el de fábrica.
void host_sanitize(char out[HOST_LEN], const char *in);
// 0 = vale; si no, por qué no: 1 corta, 2 larga, 3 caracteres que no admite WPA
int wifi_pass_check(const char *pass);
void ip_text(uint32_t ip, char out[16]);
