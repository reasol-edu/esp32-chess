# Registro de cambios

Todos los cambios relevantes del proyecto. El formato sigue [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/)
y las versiones, [SemVer](https://semver.org/lang/es/).

## [0.8.0] - 2027-01-01

Probada en una placa actual (chip v3.2). Quedan tres cosas sin probar: la placa original, para la que solo se ha comprobado que compila; una partida *Por Internet* con HTTPS sobre la plataforma nueva, y el arreglo del parpadeo junto con el último cambio de la memoria del WiFi.

### Añadido

- Página [¿Qué placa tengo?](https://reasol-edu.github.io/esp32-chess/instalar/) en el manual: identifica la placa por USB desde el navegador e instala la última versión publicada, desde cero o conservando las partidas. Aún sin probar con una placa de verdad.

### Cambiado

- Plataforma de Espressif 55.03.311 (Arduino 3.3.11, ESP-IDF 5.5.5), con correcciones de seguridad de mDNS, Mbed TLS y ESP-IDF. La de mDNS evita que alguien de la misma red pueda reiniciar el aparato.
- La actualización reconoce también las raíces nuevas de Let's Encrypt (Root YE, Root YR e ISRG Root X2), la entidad que usa ahora GitHub.

### Corregido

- La pantalla ya no parpadea en gris al escribir en la flash, sobre todo al instalar una versión. La primera actualización desde la 0.7.0 o una anterior todavía puede parpadear, porque la instala el programa antiguo.
- Con la conexión lenta o parada, buscar o descargar una versión podía reiniciar el aparato. Ahora espera y, si pasan 20 s sin recibir nada, avisa de que la descarga se ha cortado.
- La descarga de versiones ya no agota la memoria interna con la plataforma nueva.
- Los búferes del WiFi van a la PSRAM: quedan libres unos 88 KB más de memoria interna, los que gastaba de más la plataforma nueva.

## [0.7.0] - 2026-12-29

### Añadido

- `tools/c6/update.py`, para quien programa la placa: actualiza el firmware del ESP32-C6, el chip del WiFi. Es opcional y **peligroso**: el manual explica los riesgos.

### Cambiado

- Los seis animales tienen un dibujo nuevo: el Pollito y el Búho con pico, el Búho y el Zorro con las orejas en punta, la Tortuga con caparazón, el Conejo con hocico y dientes, y el Dragón con cuernos, cresta y colmillos. Las expresiones se distinguen mejor.
- El manual explica qué significa cada cara, y sus capturas están al día.

## [0.6.0] - 2026-12-25

### Añadido

- *Configuración › Pantalla*: brillo del 10 al 100 % y girar la imagen 180°, para poner el aparato del revés.
- *Configuración › Dificultad*: tiempo para pensar (hasta 60 s), jugadas que mira y despistes del Zorro, el Búho y el Dragón.

### Cambiado

- El menú de configuración tiene ocho tarjetas, más pequeñas.
- La pantalla se enciende con la primera imagen ya puesta.

## [0.5.0] - 2026-12-25

### Añadido

- *Por Internet*: jugar con alguien que está en otra ciudad, a través de un servidor [edu-chess](https://github.com/reasol-edu/edu-chess). El rival puede usar otro ajedrez como este o un navegador. Se puede crear una partida, entrar en la de otro, usar un código para jugar con alguien concreto, mirar las que lo permitan y seguir otro día las que se queden a medias.
- Se entra como invitado, con solo un nombre, o con una cuenta del servidor, que se vincula con un QR sin escribir la contraseña en el aparato.
- La conexión va cifrada y se comprueba el certificado del servidor. Sin cifrar solo se permite dentro de la red de casa o de clase.

## [0.4.1] - 2026-12-24

### Corregido

- *Buscar partidas* reiniciaba el aparato a los pocos segundos si no había ninguna otra pantalla en la red.
- *Acerca de* enseñaba la dirección MAC a ceros.

## [0.4.0] - 2026-12-24

### Añadido

- Jugar entre dos pantallas: *Buscar partidas* enseña las que ofrecen otros ajedreces del mismo WiFi, y se entra tocando una. Si no aparece, se puede escribir su dirección. Los dos aparatos tienen que hablar la misma versión de la API; si no, dice cuál hay que actualizar.
- Mientras se juega en otra pantalla, las partidas, los nombres y la partida a medias de esta no se tocan.

### Corregido

- En las partidas en red, un corte ya no quita tiempo: si el otro deja de dar señales mientras le toca, su reloj se para a los 6 segundos y recupera los que se le habían contado. Antes podía perder la partida por tiempo.
- Apagar *Jugar* con *Mirar* encendido no cortaba a quien estaba jugando.

## [0.3.0] - 2026-12-24

### Añadido

- *En red*: jugar contra alguien que está en otro sitio de la casa o de la clase, desde el navegador de su móvil, tableta u ordenador y por el mismo WiFi. Quien está ante la pantalla busca rival con un QR y acepta a quien pide sitio. Apagado de fábrica.
- En las partidas en red, deshacer necesita el permiso del otro, la revancha tienen que quererla los dos y cambia los colores, y un corte para el reloj hasta que se vuelve. Se guardan y se reanudan como las demás.

### Cambiado

- La tarjeta *En directo* de la configuración pasa a llamarse *En red*, con un interruptor para mirar y otro para jugar.
- El reloj lo lleva la partida y no la pantalla. En la mesa sigue parándose al abrir una ventana; en red, no.

## [0.2.0] - 2026-12-24

### Añadido

- Configuración con tarjetas (botón del engranaje en la ventana de nueva partida): WiFi, PIN, restablecer y acerca de.
- Conexión WiFi opcional, apagada de fábrica, a través del ESP32-C6 de la placa: búsqueda de redes, IP automática o a mano y nombre mDNS (`ajedrez.local`).
- *En directo*: página web de solo lectura para seguir la partida desde el mismo WiFi, con tablero animado, reloj, piezas comidas, lista de jugadas en español y repaso. Apagada de fábrica, con código opcional y hasta 6 espectadores.
- *Versiones*: actualización desde las releases de GitHub, a petición o con un aviso diario opcional. Comprueba certificado, SHA-256, placa y versión de los datos antes de escribir, no deja volver a una versión que no sabría leer lo guardado, y recupera la anterior si la nueva no arranca. Quien tenga la 0.1.0 debe grabar esta por USB una vez.
- PIN opcional de 4 cifras para entrar en la configuración, con espera tras 5 fallos. Encender con el dedo puesto 10 s permite borrarlo todo si se olvida.
- Restablecer los valores de fábrica: solo los ajustes, o también partidas y nombres.
- Guardado automático de la partida en curso tras cada turno, con el reloj incluido. Al encender se ofrece seguirla. No ocupa ninguno de los tres huecos y solo escribe en la flash si la partida ha cambiado.
- Botón *Volver* en la ventana de nueva partida (si hay una en curso) y en la de coronación: tocar *Nueva* sin querer ya no obliga a perder la partida.
- *Deshacer* funciona también después del mate o de las tablas, y revierte el ajuste del modo adaptable de esa partida.
- Mensajes mientras se busca una pista y al tocar una pieza que no se puede mover.

### Cambiado

- Unos 32 KB menos de RAM interna estática, y sin memoria dinámica por jugada: las listas de jugadas de la búsqueda comparten una pila, la repetición se comprueba con huellas de 64 bits en vez de textos FEN y deshacer ya no vuelve a jugar la partida entera.
- La interfaz corre en el núcleo 0 y el motor en el 1; antes compartían el núcleo 1.
- Abrir *Nueva* o *Partidas* ya no interrumpe a la CPU (jugaba peor); solo la interrumpe la acción que se elija.
- Zorro, Búho y Dragón esperan al menos 0,5 s antes de responder, para que se vea la jugada propia.
- El reloj solo repinta la pantalla cuando cambia lo que muestra.

### Corregido

- La animación de «Piensa...» seguía detrás de las ventanas y el táctil respondía peor mientras tanto.
- Con muchas piezas coronadas la lista de jugadas se desbordaba y el juego podía declarar un ahogado falso.
- Al agotarse el tiempo, el motor podía elegir una jugada analizada a medias.
- Se permitía enrocar con una torre distinta de la original si esta había sido capturada.
- El aviso de pieza en peligro saltaba en cambios igualados.
- Un toque mantenido se podía leer como varios (y confirmar un «¿Seguro?»): el táctil ahora filtra las lecturas sin muestra nueva.
- *Pista* aparecía desactivada en la primera jugada, y tocarla varias veces encolaba búsquedas que retrasaban la jugada siguiente.
- El cartel de fin se quedaba en pantalla al deshacer, y el girado también al cargar otra partida.
- Tras deshacer una derrota por tiempo el reloj quedaba parado: ahora ese jugador recibe un minuto.
- Empezar una partida mientras la CPU pensaba podía recuperar las opciones de la anterior.
- *Deshacer* con negras retiraba la apertura de la CPU; ahora está desactivado hasta tu primera jugada.
- Los peones coronados ya no aparecen como comidos.

## [0.1.0] - 2026-11-11

Primera versión probada en la placa Guition JC1060P470 (ESP32-P4 rev v3.2, panel V2).

### Añadido

- Ajedrez táctil con LVGL 9.6 y la unidad PPA del ESP32-P4: tablero de madera, piezas animadas, mascotas que reaccionan y confeti al ganar.
- Motor de ajedrez GPL v3 ([hpsaturn/esp32-chess-engine](https://github.com/hpsaturn/esp32-chess-engine)) como librería, ejecutado en el núcleo 1.
- Seis niveles de dificultad con animales (Pollito, Tortuga, Conejo, Zorro, Búho y Dragón), con despistes aleatorios en los bajos.
- Ayudas: puntos de movimientos legales, *Pista*, *Deshacer* ilimitado, aviso de pieza en peligro y modo adaptable (±2 niveles).
- Guardado de partidas en 3 huecos de la memoria NVS (con CRC) y recuerdo de las últimas preferencias.
- Modo de dos jugadores: *Cara a cara* (paneles, carteles, coronación y piezas negras girados 180°) y *Pasar el aparato*.
- Reloj de ajedrez opcional (3, 5, 10 o 15 minutos) para dos jugadores.
- Nombres opcionales (hasta 10 caracteres) con teclado en pantalla con ñ y vocales con tilde.
- Simulador de la interfaz en el PC (`tools/sim/shot.sh`) para capturas sin hardware.
- 54 tests nativos del motor y de la lógica de partida (`pio test -e native`).
- Documentación para niños, familias y docentes (`docs/manual/`), publicada como web en GitHub Pages y como PDF.
- `tools/flash.sh` para grabar la placa con esptool 5.3.
- GitHub Action que pasa los tests nativos, compila el firmware y publica los binarios (`.github/workflows/firmware.yml`).
- `NOTICE.md` con los créditos y licencias de terceros: motor (Sergey Urusov / hpsaturn, GPL v3), piezas cburnett y bibliotecas.

- Entorno `jc1060p470_v1` para la placa original (chip ES pre rev.300 y panel antiguo): compila y la Action publica su firmware con el sufijo `-placa-original`. Sin probar en hardware.

### Cambiado

- Los niveles Pollito, Tortuga y Conejo esperan un mínimo de 0,8 s antes de mover, para que parezca que piensan (en la placa contestan en milisegundos).
- El Dragón piensa como máximo 5 s (antes 8 s), medido en la placa.

### Corregido

- La placa con chip ESP32-P4 rev v3 no arrancaba con `esp32-p4-evboard`: ahora se usa `esp32-p4_r3-evboard`.
- Panel «V2» (lote 2026) con otros tiempos, secuencia de inicio y reset (`src/jd9165_v2.h`); el panel antiguo se elige con `-DPANEL_JC1060P470_V1`.
- Un comentario dentro de `build_flags` en `platformio.ini` cortaba la lista y los flags del PPA no se aplicaban.
- Tocar una casilla de destino no movía la pieza: los puntos y aros absorbían el toque. Ahora no son pulsables. La lectura del táctil va en su propia tarea.
- `pio run -t upload` falla con el esptool 5.2 que trae PlatformIO en chips v3.2; se documenta el uso de esptool 5.3.

[0.4.1]: https://github.com/reasol-edu/esp32-chess/releases/tag/v0.4.1
[0.4.0]: https://github.com/reasol-edu/esp32-chess/releases/tag/v0.4.0
[0.3.0]: https://github.com/reasol-edu/esp32-chess/releases/tag/v0.3.0
[0.2.0]: https://github.com/reasol-edu/esp32-chess/releases/tag/v0.2.0
[0.1.0]: https://github.com/reasol-edu/esp32-chess/releases/tag/v0.1.0
