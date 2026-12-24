// Versiones y lista de releases de GitHub. Lógica pura, probada en el PC; adaptada de edubell (fw_update_logic.h).
#pragma once
#include <stddef.h>
#include <stdint.h>

struct FwVersion { int major = 0, minor = 0, patch = 0; bool valid = false, prerelease = false; };
FwVersion fw_version(const char *s);                          // "v1.2.3", "1.2", "0.2.0-dev"
int fw_compare(const FwVersion &a, const FwVersion &b);       // una versión de prueba va antes que la definitiva
bool fw_is_newer(const char *current, const char *candidate); // si alguna no se entiende, false

constexpr int FW_MAX_RELEASES = 6;
struct FwRelease {
    char tag[24] = "";
    bool prerelease = false;
    char url[256] = "";
    uint32_t size = 0;
    int model = 0;                         // versión de los datos que usa; 0 = la release no lo dice
    uint8_t sha256[32] = {0};
};
struct FwReleaseList {
    FwRelease rel[FW_MAX_RELEASES];        // de la más nueva a la más antigua
    int n = 0;
    bool readable = false;                 // GitHub contestó algo con sentido, aunque no haya ninguna que sirva
};

// Nombre del binario de una placa: "esp32-chess-<etiqueta><sufijo>-app.bin" (.github/workflows/firmware.yml)
bool fw_asset_is(const char *asset, const char *tag, const char *suffix);

// La versión de los datos va en el nombre de otro fichero de la release, "esp32-chess-<etiqueta>-datos-<n>.txt": así se sabe antes de
// descargar nada si se puede volver a ella. La que manda es la marca del binario (fw_marker.h).
int fw_model_asset(const char *asset, const char *tag);       // 0 si no es ese fichero

// Respuesta de /repos/…/releases. Se descartan borradores, versiones anteriores a `minVersion` (sin actualizador) y las que no
// traen un binario para esta placa por HTTPS y con su SHA-256.
bool fw_parse_releases(const char *json, const char *suffix, const char *minVersion, uint32_t maxSize, FwReleaseList &out);
int fw_latest(const FwReleaseList &l);                        // la estable más nueva; -1 si no hay
int fw_find(const FwReleaseList &l, const char *tag);
