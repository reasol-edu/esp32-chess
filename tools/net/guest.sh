#!/bin/sh
# Compila y arranca la pantalla invitada de terminal. uso: tools/net/guest.sh <ip[:puerto]> [nombre]
set -e
P=$(cd "$(dirname "$0")/../.." && pwd); cd "$P"; mkdir -p .pio
c++ -std=gnu++17 -O1 -w -pthread -Isrc/engine -Isrc/game -Isrc/config -Isrc/web -Isrc/netplay -Iinclude -Itest/native_shim -I.pio/libdeps/jc1060p470/ArduinoJson/src \
  $CXXFLAGS tools/net/guest.cpp src/engine/*.cpp src/game/*.cpp src/config/*.cpp src/web/*.cpp src/netplay/*.cpp -o .pio/netguest
[ "$1" = build ] || exec .pio/netguest "$@"
