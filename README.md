<p align="center">
  <img src="docs/manual/assets/logo.svg" alt="Ajedrez de los animales" width="96">
</p>

<h1 align="center">Ajedrez de los animales</h1>

<p align="center">
  Ajedrez táctil para niños en la <strong>Guition JC1060P470</strong> (ESP32-P4, pantalla de 1024×600)
</p>

<p align="center">
  <strong>v0.8.0</strong> &nbsp;·&nbsp;
  <a href="https://reasol-edu.github.io/esp32-chess/">Manual</a> &nbsp;·&nbsp;
  <a href="CHANGELOG.md">Cambios</a> &nbsp;·&nbsp;
  <a href="LICENSE-engine-GPLv3">GPL v3</a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/licencia-GPL--3.0-blue" alt="Licencia GPL-3.0">
  <img src="https://img.shields.io/badge/ESP32--P4-LVGL%209.6-orange" alt="ESP32-P4, LVGL 9.6">
</p>

---

Un ajedrez que se juega **con el dedo**, pensado para que lo pasen bien los más peques. Funciona solo, sin móvil, sin cuenta y sin
conexión a internet. Usa **LVGL 9.6** con la unidad de dibujo **PPA** del ESP32-P4 y el motor de
[hpsaturn/esp32-chess-engine](https://github.com/hpsaturn/esp32-chess-engine).

<p align="center">
  <img src="docs/manual/img/mid.png" alt="Una partida contra la Tortuga" width="48%">
  <img src="docs/manual/img/newgame.png" alt="Elección del animal rival" width="48%">
</p>

<p align="center">
  <img src="docs/manual/img/web_play_movil.png" alt="Jugar desde un móvil: poner el nombre, esperar y jugar" width="70%">
</p>

## Qué incluye

- **Seis animales como rivales**, de Pollito (casi al azar) a Dragón (el maestro). Los bajos «se despistan» a propósito.
- **Ayudas:** puntos en las casillas legales, *Pista*, *Deshacer* ilimitado, aviso de pieza en peligro y modo adaptable.
- **Dos jugadores** cara a cara (con la parte de las negras girada) o pasándose el aparato, con **reloj** opcional.
- **Nombres** opcionales con teclado en pantalla (con ñ y tildes), que solo se guardan en el propio aparato.
- **Configuración** con PIN opcional, WiFi y nombre en la red (`ajedrez.local`), brillo, imagen girada 180°, límites de los niveles difíciles y vuelta a los valores de fábrica.
- **En red**: jugar contra alguien que usa otro ajedrez como este, o el navegador de su móvil u ordenador, en el mismo WiFi, o dejar que otros miren la partida, con código opcional.
- **Por Internet**: jugar a distancia, crear partidas, mirar otras y seguirlas otro día, en un servidor [edu-chess](https://github.com/reasol-edu/edu-chess).
- **Actualizaciones** desde GitHub sin cables, comprobadas antes de instalar y siempre a petición.
- **Guardar y cargar** partidas en 3 huecos, y **guardado automático**: al volver a encender se puede seguir la partida a medias.
- Muy visual: tablero de madera, piezas animadas, mascota que reacciona y confeti al ganar.

## Documentación

| Para… | Enlace |
|---|---|
| Niñas y niños: cómo se juega | [Manual](https://reasol-edu.github.io/esp32-chess/) |
| Familias y docentes: niveles, datos, uso en el aula | [Para familias y docentes](https://reasol-edu.github.io/esp32-chess/07-familias-y-docentes.html) |
| Quien monte o programe el aparato | [Anexo técnico](https://reasol-edu.github.io/esp32-chess/08-montaje.html) |
| Saber qué placa tienes e instalar el ajedrez por USB, desde el navegador | [¿Qué placa tengo?](https://reasol-edu.github.io/esp32-chess/instalar/) |
| Descargar el manual en PDF | [esp32-chess-manual.pdf](https://reasol-edu.github.io/esp32-chess/esp32-chess-manual.pdf) |

El manual está escrito en Markdown en [`docs/manual/`](docs/manual/). Una GitHub Action
([`docs.yml`](.github/workflows/docs.yml)) genera la web con MkDocs Material y el PDF con pandoc + Paged.js,
y publica la web en GitHub Pages. En local:

```bash
pip install -r docs/manual/requirements.txt
make docs          # PDF + web (necesita pandoc, Node.js y Chrome)
make docs-serve    # previsualización en http://127.0.0.1:8000
make screenshots   # regenera las capturas con el simulador del PC
make screenshots-web   # las de la página web (Node.js con puppeteer, y Chrome)
```

## Compilar y grabar

PlatformIO no suele estar en el `PATH`: `~/.platformio/penv/bin/pio`.

```bash
pio run -e jc1060p470                         # compila (con PPA)
ESPTOOL=<venv>/bin/esptool tools/flash.sh     # graba la placa (hace falta esptool 5.3.dev3)
pio run -e jc1060p470_v1                      # placa original (chip ES y panel antiguo); sin probar
pio test -e native                            # 133 tests del motor y de la lógica de partida, en el PC
tools/online/play.sh ../edu-chess             # juego por Internet contra un servidor edu-chess de verdad (necesita Go)
tools/sim/shot.sh mid                         # captura de la interfaz sin placa
```

Cada cambio en `main` compila el firmware en una GitHub Action ([`firmware.yml`](.github/workflows/firmware.yml)) tras pasar los tests;
los binarios (`app`, imagen `completo` y piezas sueltas) salen como artefacto y, con una etiqueta `v*`, se adjuntan a la release.
La imagen `completo` se graba en 0x0 con `esptool --chip esp32p4 write-flash 0x0 <fichero>` (con esptool 5.3 o posterior) y borra las
partidas guardadas; el fichero `app` se graba en 0x10000 y las conserva.

Los detalles de la placa (rev v3.2, panel V2, por qué `pio upload` falla), la estructura del código y el motor
están en el [anexo técnico](docs/manual/08-montaje.md).

## Estado

Probado en la placa JC1060P470 (ESP32-P4 rev v3.2, panel V2): arranca, el PPA funciona (24 sprites con SRM en ~19 ms) y el táctil
responde. Los niveles se han ajustado con medidas reales. Jugar en red está probado entre la placa y un ordenador, como navegador y como
pantalla invitada, y jugar por Internet, entre la placa y un servidor edu-chess con HTTPS; ninguna de las dos cosas, todavía, entre dos
placas. Pendiente: comparar rendimiento con y sin PPA y sonido.
Ver el [registro de cambios](CHANGELOG.md).

## Licencia y créditos

El motor de ajedrez es obra de **Sergey Urusov**, en la versión de [hpsaturn/esp32-chess-engine](https://github.com/hpsaturn/esp32-chess-engine)
(**GPL v3**, ver [`LICENSE-engine-GPLv3`](LICENSE-engine-GPLv3)), adaptado aquí como librería. Por eso el firmware completo se distribuye
también bajo GPL v3. Las piezas son el set *cburnett* de Colin M. L. Burnett (GPLv2+). Lista completa de créditos y licencias de
terceros en [`NOTICE.md`](NOTICE.md).
