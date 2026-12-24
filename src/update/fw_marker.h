// Marca dentro del binario: «#ajedrez-fw:<placa>:<modelo de datos>\0». Antes de instalar una imagen se busca esta cadena en sus bytes:
//  - la placa tiene que ser la misma. El chip no lo impide: la imagen de la otra placa se graba igual, pero no arranca;
//  - el modelo de datos (DATA_MODEL_VERSION) no puede ser menor, porque esa versión no sabría leer lo que ya hay guardado.
// Sin marca no se instala: todas las versiones con actualizador la llevan. Lógica pura; idea de edubell.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FW_MARK_PREFIX "#ajedrez-fw:"

struct FwMark { char board[24]; int model; };

inline bool fw_mark_parse(const char *v, FwMark &out) {   // "<placa>:<n>"
    const char *c = strrchr(v, ':');
    if (!c || c == v || (size_t)(c - v) >= sizeof out.board || !c[1]) return false;
    for (const char *d = c + 1; *d; d++) if (*d < '0' || *d > '9') return false;
    memcpy(out.board, v, c - v);
    out.board[c - v] = 0;
    out.model = atoi(c + 1);
    return true;
}

// Byte a byte, así que da igual cómo vengan partidos los trozos de la descarga
class FwMarkScanner {
public:
    void feed(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) step((char)b[i]); }
    bool found() const { return found_; }
    const FwMark &mark() const { return mark_; }      // la primera

private:
    static constexpr size_t PRE = sizeof FW_MARK_PREFIX - 1;
    size_t pos_ = 0, len_ = 0;
    char val_[40];
    bool found_ = false;
    FwMark mark_ = {"", 0};
    void step(char c) {
        if (pos_ < PRE) { pos_ = c == FW_MARK_PREFIX[pos_] ? pos_ + 1 : c == FW_MARK_PREFIX[0]; len_ = 0; return; }
        if (c && len_ < sizeof val_ - 1) { val_[len_++] = c; return; }
        pos_ = 0;
        val_[len_] = 0;
        if (!c && !found_) found_ = fw_mark_parse(val_, mark_);
    }
};

enum class FwMarkCheck : uint8_t { OK, MISSING, OTHER_BOARD, OLD_MODEL };
inline FwMarkCheck fw_mark_check(const FwMarkScanner &s, const FwMark &mine) {
    if (!s.found()) return FwMarkCheck::MISSING;
    if (strcmp(s.mark().board, mine.board)) return FwMarkCheck::OTHER_BOARD;
    return s.mark().model < mine.model ? FwMarkCheck::OLD_MODEL : FwMarkCheck::OK;
}
