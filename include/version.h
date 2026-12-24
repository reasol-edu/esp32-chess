#pragma once
// Versión del firmware. Al publicar, la etiqueta de la release tiene que ser "v" + esta (lo comprueba la Action).
#define APP_VERSION "0.3.0-dev"
// Súbelo solo si las versiones anteriores no sabrían leer lo que guarda esta (partidas, preferencias o ajustes): impide volver a ellas.
#define DATA_MODEL_VERSION 1
// Lo que hablan entre sí los aparatos y los navegadores al jugar en red. Súbelo si cambia cualquier mensaje (test/test_proto avisa):
// dos pantallas solo juegan juntas si coincide.
#define NET_API_VERSION 1
// Primera versión con actualizador: a las anteriores no se puede volver desde el aparato, porque de ahí no se sale sin cable.
#define FW_MIN_VERSION "0.2.0"
#define FW_REPO "reasol-edu/esp32-chess"
