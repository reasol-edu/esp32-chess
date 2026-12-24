// Aviso de pieza en peligro: tras la jugada del humano, ¿puede la CPU ganar material neto?
// Usa solo la API del motor (jugadas, capturas y deshacer) con una búsqueda de capturas acotada.
#pragma once
#include "chess_api.h"

struct Danger {
    bool found = false;
    int square = -1;  // casilla de la pieza del humano que se puede capturar con ganancia
    int loss = 0;     // material que se perdería (centipeones), ya descontadas las recapturas
};

constexpr int DANGER_MIN_LOSS = 220;  // un caballo a cambio de un peón; un peón suelto o un cambio igualado no avisan

// Material (centipeones) de un bando menos el del otro en la posición actual del motor.
int material_balance(bool white);

// Precondición: le toca mover a la CPU. Deja el motor en la misma posición.
// materialBefore: balance del humano ANTES de su jugada; así lo que acaba de comer cuenta y un cambio igualado no avisa.
Danger analyze_danger(bool humanWhite, int materialBefore = 1000000);
