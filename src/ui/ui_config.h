// Configuración: menú de tarjetas (WiFi, PIN, restablecer, acerca de) en una pantalla propia, protegida por un PIN opcional.
#pragma once
#include <lvgl.h>
#include "config_host.h"

void ui_config_create(ConfigHost *host);
void ui_config_open(void (*closed)());   // pide el PIN si lo hay; `closed` se llama al volver al juego
// Al encender con el dedo puesto 10 s se ofrece borrarlo todo: es la salida si se olvida el PIN.
void ui_config_watch_boot_hold();
void ui_config_debug_open(const char *page);   // solo simulador: "home" | "wifi" | "ip" | "pin" | "reset" | "about"
bool ui_config_has_news();   // hay una versión nueva y se pidió avisar
