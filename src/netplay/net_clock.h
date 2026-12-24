// El reloj de una partida en red cuando el otro deja de dar señales (las da cada 4 s): un móvil que pierde el WiFi no se despide, así
// que el corte se nota tarde. Nadie debe perder tiempo, ni la partida, por eso.
#pragma once
#include "game_core.h"

constexpr uint32_t NET_MUTE_MS = 6000;   // con este silencio se le para el reloj

class NetClock {
public:
    // Antes de cada clockTick. `heard`: cuándo dio señales por última vez.
    void before(GameCore &g, bool linked, uint32_t heard, uint32_t now) {
        const Snapshot &s = g.snap();
        const bool his = s.net && s.whiteToMove != s.humanWhite;
        const uint32_t quiet = (int32_t)(now - heard) > 0 ? now - heard : 0;
        const bool off = !linked || (his && quiet > NET_MUTE_MS);
        if (off && !off_ && his) g.clockRefund(quiet);          // lo que se le ha contado sin estar
        off_ = off;
        const bool zero = his && g.clock().minutes && g.clock().left[s.whiteToMove ? 0 : 1] <= 0;
        if (zero && !zero_) zeroAt_ = now;
        zero_ = zero;
        g.clockHold(his && !(zero && (int32_t)(heard - zeroAt_) > 0));   // a cero, solo pierde si después se sabe que sigue ahí
        g.clockPause(off);
    }

private:
    bool off_ = false, zero_ = false;
    uint32_t zeroAt_ = 0;
};
