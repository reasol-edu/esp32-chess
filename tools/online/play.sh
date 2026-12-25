#!/bin/bash
# Prueba el cliente de Internet contra un servidor edu-chess de verdad, arrancado aquí mismo: tools/online/play.sh [carpeta de edu-chess]
# Necesita Go. Compila el servidor, crea un administrador, admite invitados y lo tira a media partida.
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd); S=$(cd "${1:-$P/../edu-chess}" && pwd); PORT=8195
T=$(mktemp -d); trap '[ -f "$T/pid" ] && kill "$(cat "$T/pid")" 2>/dev/null; rm -rf "$T"' EXIT
(cd "$S" && go build -o "$T/server" ./cmd/edu-chess)
cat > "$T/up" <<EOF
#!/bin/bash
"$T/server" -addr 127.0.0.1:$PORT -data "$T/datos" >> "$T/log" 2>&1 < /dev/null &
echo \$! > "$T/pid"
for i in \$(seq 50); do curl -fs http://127.0.0.1:$PORT/api/v1/me > /dev/null && exit 0; sleep .1; done
exit 1
EOF
cat > "$T/cut" <<EOF
#!/bin/bash
kill -9 \$(cat "$T/pid"); sleep 2; "$T/up"
EOF
chmod +x "$T/up" "$T/cut"
"$T/up"
CODE=$(sed -n 's/.*Código: //p' "$T/log")
curl -fs -H 'X-Edu-Chess: 1' "http://127.0.0.1:$PORT/api/v1/setup" -d "{\"code\":\"$CODE\",\"login\":\"marta\",\"name\":\"Marta\",\"password\":\"contraseña1\",\"guests\":true}" > /dev/null
cd "$P"; mkdir -p .pio
c++ -std=gnu++17 -O1 -g -w -pthread ${CXXFLAGS:-} -Isrc/engine -Isrc/game -Isrc/config -Isrc/web -Isrc/netplay -Isrc/online -Iinclude -Itest/native_shim -I.pio/libdeps/jc1060p470/ArduinoJson/src \
  tools/online/play.cpp src/engine/*.cpp src/game/*.cpp src/config/*.cpp src/web/*.cpp src/netplay/*.cpp src/online/*.cpp -o .pio/online-play
.pio/online-play "127.0.0.1:$PORT" "$T/cut"
