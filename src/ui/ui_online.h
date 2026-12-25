// Jugar por Internet: entrar en el servidor, la lista de partidas, crear una y esperar rival. La partida en sí la enseña ui_game.
#pragma once
#include <lvgl.h>
#include "srv_client.h"

void ui_online_create(OnlineHost *host);
// Se pone por encima de todo. `name`: con el que se juega si se entra como invitado. `closed`: al volver.
void ui_online_open(const char *name, void (*closed)());
void ui_online_back_to_list();      // al salir de una partida del servidor
void ui_online_hide();              // ha empezado una partida: fuera
bool ui_online_visible();
void ui_online_debug(const char *what);   // solo simulador: "new" | "code" | "key:x"
