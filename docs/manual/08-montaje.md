# Montar y programar el aparato

Este anexo es para **personas adultas** que quieran fabricar el aparato o modificar el programa. Para jugar no hace falta nada de esto.

## Qué necesitas

- Una placa **Guition JC1060P470** (ESP32-P4, pantalla táctil de 7" a 1024×600).
- Un cable USB-C **de datos** para conectarla al ordenador: algunos solo cargan.

Con eso basta para [instalar el ajedrez desde el navegador](#opcion-a-desde-el-navegador-sin-instalar-nada). Para compilarlo hacen falta también:

- [PlatformIO](https://platformio.org) (en macOS suele estar en `~/.platformio/penv/bin/pio`).
- Un entorno de Python para instalar una versión concreta de `esptool` (ver más abajo).

## Compilar y probar

PlatformIO no suele estar en el `PATH`: `~/.platformio/penv/bin/pio`.

```bash
pio run -e jc1060p470                         # compila (con PPA)
ESPTOOL=<venv>/bin/esptool tools/flash.sh     # sube a la placa (ver «La placa: revisiones»)
pio run -e jc1060p470_noppa                   # misma app sin PPA, para comparar
pio test -e native                            # tests del motor y de la lógica de partida en el PC
tools/sim/shot.sh mid                         # captura de la UI en el PC (sin placa): ver tools/sim/shot.sh
```

Al arrancar, el monitor serie debe mostrar `[PPA] 24 sprites generados con SRM en … us` y `LVGL 9.6.0 PPA=1 sprites_ppa=1 nucleo_ui=0 …`, seguido de la RAM y la PSRAM libres.
Si el PPA falla, la UI escala por software y lo indica (`sprites_ppa=0`). Cada jugada de la CPU registra su tiempo (`[chess] CPU nivel N: X ms`).

## La placa: revisiones

Si no sabes cuál tienes, conéctala por USB y abre [¿Qué placa tengo?](https://reasol-edu.github.io/esp32-chess/instalar/): lo dice por el chip, sin grabar nada.

| | Placa actual (lote 2026) | Placa original |
|---|---|---|
| Chip | ESP32-P4 rev v3.x | ESP32-P4 «ES pre rev.300» |
| Panel | «V2» (etiqueta en la trasera) | Antiguo |
| Entorno de PlatformIO | `jc1060p470` | `jc1060p470_v1` |
| Estado | Probado | **Sin probar en hardware** (compila) |

Para grabar la placa original: `pio run -e jc1060p470_v1` y `PIO_ENV=jc1060p470_v1 ESPTOOL=... tools/flash.sh`. Las releases incluyen su firmware con el sufijo `-placa-original`. Chip y panel son independientes: si tu combinación es otra (por ejemplo chip v3 con panel antiguo), añade `-DPANEL_JC1060P470_V1` al entorno que corresponda.

- **Chip ESP32-P4 rev v3.x** (el de los lotes nuevos): hay que compilar con `board = esp32-p4_r3-evboard`. La variante
  `esp32-p4-evboard` ("ES pre rev.300") es para el silicio antiguo y en un v3 no arranca (pantalla negra, sin puerto USB).
- **Subir el firmware:** `pio run -t upload` fallaba con el esptool 5.2 que traía PlatformIO (el stub se cuelga con
  "Guru Meditation Error"; [FAQ de Espressif](https://github.com/espressif/esp-faq/blob/master/docs/en/development-environment/firmware-update.rst)).
  Instala `esptool==5.3.dev3` en un venv y usa `ESPTOOL=.../esptool tools/flash.sh`. La plataforma actual trae el 5.3.0, con el que no lo hemos probado.
- **Panel "V2"** (lote 2026, etiqueta V2 en la trasera): otros tiempos, otra secuencia de inicio (`src/jd9165_v2.h`) y reset del
  panel en GPIO0. Es el predeterminado; para el panel antiguo compila con `-DPANEL_JC1060P470_V1`.
  Ajustes que quedan: 52 MHz de reloj de píxel, 750 Mbps por carril y RGB565 (COLMOD 0x55 en la secuencia de inicio).
  Durante la puesta a punto se vieron rayas verticales tenues en grises medios que desaparecieron sin que se aislara la causa
  (se probó carril 600/900, reloj 40/48 MHz y `disable_lp`, sin efecto o peor); si reaparecen, empezar por ahí.

## El WiFi

El ESP32-P4 no tiene WiFi: lo pone un **ESP32-C6** de la placa por SDIO (ESP-Hosted). La placa probada vino con el firmware 2.3.2 en el C6, más
antiguo que el que espera Arduino 3.3.11 (2.12.11), y aun así funciona. Lo que hay que saber:

- Con la 2.3.2, el C6 descarta a menudo el primer intento de conexión (`ASSOC_LEAVE`). `NetService` lo repite.
- No se puede buscar redes y conectar a la vez: una orden cancela la otra.
- No se llama a `WiFi.disconnect()` antes de la primera conexión, porque puede colgar el driver.

### Actualizar el C6 (peligroso)

!!! danger "Puedes dejar la placa sin WiFi para siempre"
    **No hace falta para jugar**, ni siquiera en red: el ajedrez funciona con el firmware que trae la placa. Si tu WiFi va bien, no lo hagas.

    Si el C6 no arranca con el firmware nuevo, el aparato se queda **sin WiFi**: ni página web, ni partidas en red, ni actualizaciones sin cable. Para arreglarlo habría que abrirlo y grabar el C6 por sus propios contactos, y **eso no lo hemos probado**. Se podría seguir jugando sin red.

**Lo que se gana.** En la placa probada, conectar al WiFi pasó de unos 7 s, con el primer intento rechazado, a menos de 2 s.

**Lo que puede salir mal:**

- **Un corte de luz o del cable a medias.** El firmware nuevo se escribe aparte del que está funcionando, así que el C6 debería seguir con el viejo. No lo hemos comprobado cortándolo a propósito.
- **Que la versión nueva no arranque en tu placa.** Es el riesgo serio: no sabemos si el C6 volvería solo a la anterior. Solo se ha hecho **una vez y en una placa**, de la 2.3.2 a la 2.12.3.
- **Usar otro fichero.** Uno de otro chip, de otra conexión o de otra versión puede dejar el C6 incomunicado. El programa solo acepta la imagen 2.12.3 que publica Espressif. No la cambies por otra, aunque se llame parecido.
- **La placa original** (la del chip antiguo): sin probar. El programa no es para ella.

**Antes de empezar:**

- Mira en *Configuración › Acerca de* qué versión tiene el C6. Si ya es la 2.12.3, no hay nada que hacer: el programa se queda en ella, que es la probada, aunque la plataforma actual venga preparada para la 2.12.11.
- La placa tiene que llevar ya el ajedrez. Termina la partida que tengas a medias.
- Conéctala con un cable bueno, directo al ordenador, y enchufa el ordenador a la corriente para que no se duerma.
- Necesitas PlatformIO y el entorno de Python con `esptool==5.3.dev3` (ver «La placa: revisiones»). Con el `esptool` 5.2 no funciona.

**Cómo se hace:**

```bash
<venv>/bin/python tools/c6/update.py      # pide confirmación antes de tocar la placa
```

El C6 no se puede grabar por el USB, que es el del P4. Por eso el programa graba en el P4 otro temporal que le pasa el firmware, comprueba la
versión y vuelve al ajedrez. Las partidas y los ajustes no se tocan. Tarda unos minutos, con la **pantalla apagada**: es normal. No desenchufes
nada hasta que diga `Listo`.

Si se interrumpe y la pantalla no vuelve, ejecuta `tools/c6/update.py --restaurar`, que devuelve la placa al ajedrez sin tocar el C6.

## La página web

`esp_http_server` en el núcleo 0, para mirar y para jugar. La página (`web/index.html`, con las piezas dentro) ocupa 14 KB comprimida y se
sirve en una petición con ETag. El estado llega por **SSE**: un mensaje de unos 250 bytes cuando algo cambia y un latido cada 10 s; el reloj
avanza en el navegador. La lista de jugadas se pide una vez: cada mensaje lleva la última jugada y una huella (FNV-1a) de todas, y solo si no
encaja se vuelve a pedir. Los envíos nunca esperan: a quien no le cabe un mensaje se le corta, y vuelve a conectarse solo.

Medido en la placa: página en 17 ms, de la jugada al navegador 56 ms de mediana, unos 20 KB de RAM interna encendida y otros 10-15 KB con 6
espectadores. El Dragón sigue pensando sus 5 s.

Para tocar la página sin la placa: `make web-dev` y abre <http://127.0.0.1:8080>. Juega una partida sola con el mismo código que genera los
mensajes en el aparato (`tools/web/dev.py` explica cómo manejarla a mano, también para jugar en red).

Los mensajes para jugar en red llevan versión: si cambia alguno, sube `NET_API_VERSION` en `include/version.h` y la constante `API` de
`web/index.html`. `test/test_proto` falla si un mensaje cambia y la compilación se para si las dos no coinciden.

## Jugar en red

Manda siempre el aparato que crea la partida: el otro, sea navegador o pantalla, pide, y el anfitrión comprueba cada orden y contesta. Lo que
pasa llega por SSE y las órdenes van por POST. Quien entra recibe una clave que le guarda el sitio si se corta.

- **Encontrarse:** cada aparato con *Jugar* activado se anuncia por mDNS como `_ajedrez._tcp`. Quien busca pregunta a cada uno por
  `/api/hello`, que dice si hay partida y qué versión de la API habla. Si no es la misma, no se puede jugar.
- **El reloj:** quien juega da señales cada 4 s. Si le toca y pasa 6 s callado, `net_clock.h` para su reloj y le devuelve ese tiempo. A cero,
  solo pierde si después da señales de vida.
- **La pantalla invitada** (`NetGuest`) usa solo sockets y corre igual en el PC. `step()` devuelve `false` cuando no tiene nada que hacer: quien
  la llama tiene que descansar entonces, o el perro guardián reinicia la placa.

Para probar con una sola placa, `tools/net/guest.sh` hace de pantalla invitada en la terminal, y `tools/web/dev.py --host 0.0.0.0` hace de
anfitrión para otros aparatos de la red.

## Jugar por Internet

`SrvClient` (`src/online/`) habla con un servidor [edu-chess](https://github.com/reasol-edu/edu-chess), que es quien manda en la partida. Usa la
misma interfaz que `NetGuest`, así que la pantalla de juego apenas distingue una de otra.

- **Dos conexiones:** una se queda abierta y trae los cambios (SSE); la otra se reutiliza para las órdenes, porque abrir una cifrada cuesta más
  de medio segundo. Cada orden dice sobre qué posición actúa, y repetirla no hace daño.
- **Versión:** `SRV_API` tiene que coincidir con la del servidor. No tiene relación con `NET_API_VERSION`.
- **Certificados:** se comprueban con las raíces de Mozilla que trae ESP-IDF. Sin cifrar solo se admiten direcciones de red local.
- **La memoria del cifrado va a la PSRAM**, con `-Wl,--wrap=esp_mbedtls_mem_calloc`. En la interna no caben dos conexiones y el WiFi: la placa se
  reinicia.
- **La tarea va en el núcleo 1.** En el 0, abrir una conexión congela la pantalla casi 2 s.
- **La dirección y la clave** se guardan en su propio espacio de la NVS (`srv`), que las versiones anteriores no miran: por eso no sube
  `DATA_MODEL_VERSION`.

Medido en la placa, con HTTPS en la red local: 0,15 s de media por jugada, unos 35 KB de memoria interna (16 son la pila de la tarea), y menos de 3 s para volver tras
reiniciarse el servidor.

Para probarlo sin placa, `tools/online/play.sh <carpeta de edu-chess>` arranca un servidor y juega contra él con este mismo cliente.

## Las actualizaciones

`Updater` consulta las releases de GitHub solo cuando se le pide (o una vez al día con *Avisarme*). Antes de tocar la flash descarga la imagen
entera a PSRAM y comprueba:

- el certificado TLS contra las raíces de `src/update/fw_ca.h` (para eso pone el reloj en hora por NTP);
- el tamaño y el SHA-256 que publica GitHub;
- la marca `#ajedrez-fw:<placa>:<datos>` que lleva cada binario: tiene que ser de la misma placa y su versión de los datos no puede ser menor que
  la de los datos guardados.

Escribe en la otra partición con el WiFi apagado, porque escribir en la flash mientras llega tráfico puede colgar el SDIO del C6. La versión nueva
se da por buena a los 15 s; si se cuelga o se reinicia antes, el cargador vuelve a la anterior. Medido en la placa: 2 s para descargar 1,3 MB y
14-17 s para escribir 2,2 MB.

La descarga se pide con una ventana TCP de 16 KB (`__wrap_tcp_connect`, en `src/updater.cpp`): con la de fábrica (64 KB), las ráfagas agotaban la
RAM interna con la plataforma 55.03.311, y la descarga se cortaba o el C6 dejaba de responder. La imagen tarda unos 4 s.

Esa plataforma trae un controlador del C6 que reserva al arrancar unos 88 KB de RAM interna para sus búferes, aunque no haya WiFi.
`src/wifi_pool.cpp` los lleva a la PSRAM. Medido en una placa v3.2: con el WiFi conectado quedan libres 221 KB en vez de 133, y en doce descargas
seguidas jugando a la vez en un servidor quedaron al menos 83 KB para el DMA, en vez de 20. Mídelo otra vez si cambias de plataforma o añades algo
que gaste RAM interna.

Mientras se escribe en la flash, el panel sigue recibiendo fotogramas gracias a `src/dsi_refresh.cpp`: el SDK registra la interrupción que los
lanza de forma que espera a la flash, y la pantalla parpadeaba en gris. Medido en una placa v3.2 al escribir 1 MB con `Update`: de 27 a 61 fotogramas por
segundo, y la pausa más larga entre dos, de 171 a 16,4 ms. Depende de cómo es ESP-IDF por dentro, así que al cambiar de plataforma
hay que mirar en el puerto serie que al arrancar ponga «refresco protegido al escribir en la flash». Si pone «SIN proteger», dice el motivo.

**La versión de los datos** (`DATA_MODEL_VERSION`, en `include/version.h`) se sube cuando la versión publicada anterior no sabría leer lo que
guarda la nueva: partidas, preferencias o ajustes. `test_update` falla si cambia alguno de esos formatos, para no olvidarlo. El número se guarda
también junto a las partidas, y cuenta el mayor de los dos. Si hace falta convertir datos, hazlo al guardarlos y no al arrancar: así, si el
cargador vuelve atrás, la versión anterior aún los entiende.

**Para publicar una versión:** pon el número en `include/version.h` y en `README.md`, y la fecha en `CHANGELOG.md`; regenera las capturas con
`make screenshots` (algunas enseñan la versión) y, si ha cambiado la página, `make screenshots-web`, y sube la etiqueta `v<versión>`. La Action
comprueba que coinciden y adjunta los binarios y el fichero `…-datos-<n>.txt`. No cambies esos nombres: los aparatos los buscan.

## La página de instalación

`docs/manual/instalar/` es una página aparte de MkDocs, que la copia tal cual a la web. Habla con la placa por *Web Serial* con esptool-js, incluido
en `vendor/`. La lógica está en `placas.mjs` y se prueba con `node --test tools/instalar/placas.test.mjs`.

El firmware no está en el repositorio: `docs.yml` descarga la última versión publicada y `tools/instalar/publicar.py` la comprueba, la trocea y la deja
en `instalar/firmware/`. Al publicar una versión, `firmware.yml` vuelve a lanzar `docs.yml` para renovarla. Sin esos ficheros, como en
`make docs-serve`, la página solo identifica la placa.

Para actualizar sin borrar exige lo mismo que el propio aparato: la marca `#ajedrez-fw` de la misma placa y una versión de los datos que no sea
mayor que la publicada. No puede mirar el número que se guarda junto a las partidas.

## Estructura

```
src/main.cpp               Arranque: pantalla DSI, táctil, LVGL, PPA y UI
src/dsi_refresh.*          El panel no parpadea al escribir en la flash
src/wifi_pool.cpp          Los búferes fijos del WiFi, en la PSRAM
src/game_service.*         Tarea del motor (núcleo 1) y cola de órdenes
src/game/                  Lógica de partida (GameCore), niveles, aviso de peligro, modo adaptable y formato de guardado; sin LVGL ni FreeRTOS
src/net_service.*          Tarea de red (núcleo 0): WiFi por el ESP32-C6, mDNS y ajustes en NVS
src/updater.*              Actualización desde GitHub
src/update/                Versiones, lista de releases, marca del binario y certificados
src/web_server.*           Página web para mirar o jugar: rutas, eventos y código
src/web/                   Notación en español y mensajes JSON (net_proto.h, los de jugar en red): lógica pura
src/netplay/               Partida en red: reglas entre los dos jugadores, y cliente para jugar en otra pantalla (net_guest)
src/online/                Cliente para jugar por Internet: direcciones, HTTP y mensajes (srv_proto), conexión (srv_link) y estado (srv_client)
src/ui/ui_online.cpp       Pantallas de Internet: entrar, lista de partidas, crear, código
tools/net/guest.sh         El cliente net_guest en la terminal, para probar con una sola placa
tools/c6/                  Actualización del firmware del ESP32-C6 (peligroso: ver «El WiFi»)
tools/instalar/            Firmware y tests de la página de instalación (docs/manual/instalar/)
web/index.html             La página (scripts/embed_web.py la comprime al compilar)
src/config/                Ajustes, PIN, IP y lista de redes: lógica pura, sin LVGL ni WiFi
src/ui/ui_config.cpp       Pantallas de configuración
src/save_store_nvs.*       Almacén de partidas guardadas en NVS
src/engine/                Motor de ajedrez adaptado como librería (namespace ce)
src/ui/ui_game.cpp         Pantalla de juego: tablero, paneles (1 y 2 jugadores), diálogos, teclado de nombres, confeti
src/ui/ui_avatar.cpp       Mascotas: cada una, un solo objeto que dibuja triángulos, óvalos y arcos en una cuadrícula de 100x100
src/ui/ppa_fx.cpp          Sprites levantados y miniaturas escalados con el PPA
src/ui/pieces_data.c       Sprites cburnett 64x64 (generado por tools/gen_pieces.py)
src/psram_alloc.cpp        Montón de LVGL en PSRAM
src/ppa_cache_shim.cpp     Adaptador de caché que necesita el PPA de LVGL
include/                   lv_conf.h, touch.h, ppa_cache_shim.h
tools/sim/                 Simulador de la UI en el PC (capturas sin hardware)
test/                      Tests nativos del motor y de la lógica de partida
assets/pieces/             SVG de las piezas y su licencia
```

La inicialización de pantalla, táctil y PPA procede del proyecto
[deye-monitor](https://github.com/lrlopez/deye-monitor) (rama `exp/ppa-bench`).

## El motor

Port del motor de Sergey Urusov a través de `hpsaturn/esp32-chess-engine`. Cambios respecto al original:

- Es una librería: envuelta en `namespace ce`, sin `Serial`, `setup`, `loop` ni pruebas ELO/WAC.
- La tarea auxiliar, que giraba al 100 % de CPU esperando trabajo, es ahora una llamada síncrona.
- Tiene un tope de profundidad configurable, además del límite de tiempo.
- Las listas de jugadas de todos los niveles comparten una pila de 16 KB, y una búsqueda interrumpida descarta la rama a medias.

API (`src/engine/chess_api.h`): `newGame`, `setFen`, `legalMoves`, `play`, `undoPly`, `status`
(mate, ahogado, material insuficiente, repetición triple, 50 jugadas) y `search`, que devuelve la mejor jugada sin jugarla.
No es reentrante: debe usarse siempre desde una sola tarea.

Los 18 tests cubren perft (20/400/8902 desde el inicio, 48/2039 en Kiwipete y otras dos posiciones), enroque, captura al paso,
coronación, mate, ahogado, repetición, deshacer y tiempos por profundidad.


## Licencia y créditos

El motor de ajedrez es obra de **Sergey Urusov**, en la versión de [hpsaturn/esp32-chess-engine](https://github.com/hpsaturn/esp32-chess-engine), con licencia **GPL v3**. Por eso el firmware completo se distribuye también bajo GPL v3. Las piezas son el set *cburnett* de Colin M. L. Burnett (GPLv2+). La lista completa de créditos y licencias de terceros está en [`NOTICE.md`](https://github.com/reasol-edu/esp32-chess/blob/main/NOTICE.md).

## Grabar el firmware ya compilado

No hace falta instalar PlatformIO ni compilar nada: cada versión publicada incluye en [Releases](https://github.com/reasol-edu/esp32-chess/releases) el firmware compilado por una GitHub Action (para la placa original, con el sufijo `-placa-original`):

| Fichero | Qué es | Dirección | Partidas guardadas |
|---|---|---|---|
| `esp32-chess-<versión>-completo.bin` | Imagen única: cargador, particiones y programa | `0x0` | **Se borran** |
| `esp32-chess-<versión>-app.bin` | Solo el programa | `0x10000` | Se conservan |

El fichero `…-datos-<n>.txt` no se graba: lo usan los aparatos para saber si pueden volver a esa versión.

**La primera vez** (o si la placa no arranca) usa el fichero `completo`. El `app` solo sirve para **actualizar** una placa que ya lo tenía. Desde la 0.2.0 es más fácil [desde el propio aparato](10-configuracion.md#versiones).

Hay dos formas de grabarlo, con la placa conectada por USB al conector que sirve para programar. Comprueba antes la versión de tu placa en [La placa: revisiones](#la-placa-revisiones).

### Opción A: desde el navegador (sin instalar nada)

No hay que descargar ningún fichero. Hace falta un ordenador con **Chrome, Edge o Firefox 151 o posterior** (Safari no sirve).

1. Conecta la placa y abre [¿Qué placa tengo?](https://reasol-edu.github.io/esp32-chess/instalar/).
2. Pulsa **Identificar mi placa** y elige el puerto. Este paso solo lee.
3. Elige qué quieres hacer:
    - **Actualizar** conserva las partidas y los ajustes. La placa ya debe tener el ajedrez, en la versión 0.2.0 o posterior.
    - **Instalar desde cero** borra **todo** lo que haya en la placa. Es la opción para una placa nueva.
4. Comprueba que el modelo coincide con tu placa, confírmalo y pulsa el botón. No desconectes la placa ni cierres la página hasta que termine.

La página instala la última versión publicada y comprueba lo que ha grabado. Si se interrumpe, desconecta la placa, vuelve a conectarla y repite.

!!! warning "Sin probar con esta placa"
    Aún **no hemos grabado el ajedrez** con esta página: la grabación que sí está verificada es la de la opción B. Si la web falla, usa la B.

### Opción B: desde la línea de comandos (Windows, macOS y Linux)

Funciona igual en los tres sistemas con **esptool**. Con un chip ESP32-P4 rev v3.2 hace falta **esptool 5.3 o posterior** (la 5.2 se cuelga al grabar; ver «La placa: revisiones»). Necesitas Python 3.10 o superior.

#### Windows

En *PowerShell*:

```powershell
py -m venv esp
esp\Scripts\activate
pip install --pre "esptool==5.3.dev3"
```

Mira el puerto en el *Administrador de dispositivos › Puertos (COM y LPT)*: será algo como `COM5`. Windows 10 y 11 no necesitan controlador. Después:

```powershell
esptool --chip esp32p4 --port COM5 --baud 921600 write-flash 0x0 esp32-chess-<versión>-completo.bin
```

#### macOS

En *Terminal*:

```bash
python3 -m venv esp
source esp/bin/activate
pip install --pre "esptool==5.3.dev3"
ls /dev/cu.usbmodem*          # el puerto de la placa
esptool --chip esp32p4 --port /dev/cu.usbmodemXXXX --baud 921600 write-flash 0x0 esp32-chess-<versión>-completo.bin
```

#### Linux

```bash
python3 -m venv esp
source esp/bin/activate
pip install --pre "esptool==5.3.dev3"
ls /dev/ttyACM*               # el puerto de la placa, normalmente /dev/ttyACM0
esptool --chip esp32p4 --port /dev/ttyACM0 --baud 921600 write-flash 0x0 esp32-chess-<versión>-completo.bin
```

Si da «Permission denied», añade tu usuario al grupo que controla los puertos y vuelve a iniciar sesión: `sudo usermod -aG dialout $USER` (en Arch, el grupo es `uucp`).

Para **solo actualizar** conservando las partidas, cambia `0x0` por `0x10000` y usa el fichero `…-app.bin`. Si el aparato ya se ha actualizado
alguna vez por WiFi, puede estar arrancando desde la otra partición; para que use la que acabas de grabar, borra antes la marca de arranque:

```bash
esptool --chip esp32p4 --port <puerto> erase-region 0xe000 0x2000
```

!!! tip "Si no conecta"
    - Cierra cualquier programa que tenga abierto el puerto (monitor serie de PlatformIO o del IDE de Arduino): el puerto no se puede compartir, y esptool dirá que está ocupado.
    - Prueba otro cable: algunos USB-C son solo de carga.
    - Si sigue sin conectar, entra a mano en modo de grabación: mantén pulsado el botón **BOOT** de la placa (si la tiene), pulsa y suelta **RESET**, y suelta BOOT.
    - Al abrir el puerto la placa se reinicia: es normal. El nombre del puerto puede cambiar entre conexiones; vuelve a mirarlo si falla.
