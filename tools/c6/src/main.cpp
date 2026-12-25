// Pasa al ESP32-C6 el firmware que lleva dentro (c6.bin). No hace nada por su cuenta: espera órdenes de tools/c6/update.py.
//   V  dice la versión del C6      U  actualiza el C6 y reinicia
#include <Arduino.h>
#include <WiFi.h>
#include "esp32-hal-hosted.h"

extern const uint8_t img0[] asm("_binary_c6_bin_start");
extern const uint8_t img1[] asm("_binary_c6_bin_end");
static bool ok = false;

static void estado() {
    uint32_t a = 0, b = 0, c = 0;
    if (ok) hostedHasUpdate();   // pregunta la versión al C6
    hostedGetSlaveVersion(&a, &b, &c);
    Serial.printf("[c6] radio=%d version=%u.%u.%u imagen=%u\n", ok, (unsigned)a, (unsigned)b, (unsigned)c, (unsigned)(img1 - img0));
}

static void actualizar() {
    if (!ok || !hostedHasUpdate()) { Serial.println("[c6] NADA QUE HACER"); return; }
    size_t n = img1 - img0;
    if (img0[0] != 0xE9 || img0[12] != 13) { Serial.println("[c6] FALLO: la imagen no es de un ESP32-C6"); return; }
    uint32_t t = millis();
    if (!hostedBeginUpdate()) { Serial.println("[c6] FALLO al empezar"); return; }
    Serial.println("[c6] enviando");
    static uint8_t buf[1400];
    size_t next = 0;
    for (size_t i = 0; i < n;) {
        size_t k = min(sizeof buf, n - i);
        memcpy(buf, img0 + i, k);
        if (!hostedWriteUpdate(buf, k)) { Serial.printf("[c6] FALLO al escribir en %u\n", (unsigned)i); return; }
        i += k;
        if (i >= next) { Serial.printf("[c6] %u%%\n", (unsigned)(i * 100 / n)); next += n / 10; }
    }
    if (!hostedEndUpdate()) { Serial.println("[c6] FALLO al comprobar la imagen"); return; }
    if (!hostedActivateUpdate()) { Serial.println("[c6] FALLO al activar"); return; }
    Serial.printf("[c6] enviado en %u ms\n", (unsigned)(millis() - t));
    delay(5000);   // el C6 arranca con lo nuevo
    Serial.println("[c6] REINICIO");
    delay(200);
    ESP.restart();
}

void setup() {
    Serial.begin(115200);
    delay(1500);
    WiFi.persistent(false);
    ok = WiFi.mode(WIFI_STA);
    estado();
}

void loop() {
    int ch = Serial.read();
    if (ch == 'V') estado();
    if (ch == 'U') actualizar();
    delay(20);
}
