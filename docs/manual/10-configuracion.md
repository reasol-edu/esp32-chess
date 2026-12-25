# Anexo: Configuración y WiFi

Este anexo es para **personas adultas**. Para jugar no hace falta configurar nada, y el aparato funciona igual sin WiFi.

Toca el botón del **engranaje**, arriba a la derecha en la pantalla de nueva partida:

![Menú de configuración con las tarjetas WiFi, En red, Pantalla, Dificultad, PIN, Versiones, Restablecer y Acerca de](img/cfg.png)

| Tarjeta | Para qué sirve |
|---|---|
| **WiFi** | Conectar el aparato a la red y ponerle nombre. |
| **En red** | Seguir la partida, o jugarla, desde un móvil, una tableta, un ordenador u otro ajedrez como este. |
| **Pantalla** | Cambiar el brillo y girar la imagen. |
| **Dificultad** | Hacer más fuertes o más flojos los animales difíciles. |
| **PIN** | Que solo tú puedas entrar en la configuración. |
| **Versiones** | Actualizar el programa. |
| **Restablecer** | Borrar los ajustes, o dejar el aparato como nuevo. |
| **Acerca de** | Versión, placa, dirección MAC y memoria. |

Los cambios se guardan al momento. Si te la dejas abierta, se cierra sola a los 2 minutos sin tocar la pantalla.

## WiFi

El WiFi viene **apagado**. Al encenderlo, el aparato busca las redes que hay cerca:

![Pantalla de WiFi con la red conectada a la izquierda y la lista de redes a la derecha](img/cfg_net_wifi.png)

1. Activa **Usar WiFi**.
2. Toca tu red. Si no pone «Abierta», escribe la contraseña y toca **Aceptar**. El botón del ojo la muestra.
3. En unos segundos aparece el nombre de la red en verde.

El aparato recuerda la red y se vuelve a conectar solo.

- **Nombre en la red:** con `ajedrez`, el aparato se llama `ajedrez.local`. Si tienes varios, pon a cada uno un nombre distinto.
- **Dirección IP:** lo normal es dejarla en **Automática**. Elige **A mano** solo si quien lleva la red te da los datos.
- **Olvidar:** borra la red y su contraseña.

!!! note "Solo redes de 2,4 GHz"
    El aparato no ve las redes de 5 GHz. Tampoco sirve para redes que piden usuario además de contraseña, como las de algunos centros.

!!! warning "La contraseña se guarda sin cifrar"
    Quien tenga el aparato y sepa cómo podría leerla. Si te preocupa, usa una red de invitados.

## En red

Con el WiFi conectado, el navegador de un móvil, una tableta o un ordenador de la casa o de la clase sirve para dos cosas. No hay que instalar nada. Las dos vienen **apagadas** y se activan por separado:

- **Mirar:** ver la partida en directo, sin poder tocar nada.
- **Jugar:** que alguien juegue contra quien está ante la pantalla. También hace falta para jugar entre dos ajedreces, en los dos. Se explica en [Jugar en red](05-dos-jugadores.md#jugar-en-red).

![Pantalla En red con los dos interruptores, el código, el QR y la dirección](img/cfg_net_live.png)

### Mirar la partida

1. Entra en **En red** y activa **Mirar**.
2. En el otro aparato, conectado **al mismo WiFi**, escanea el QR o escribe la dirección, por ejemplo `http://ajedrez.local`.

![La página en un ordenador: el tablero, los jugadores y la lista de jugadas](img/web.png)

En el móvil todo queda debajo del tablero:

![Tres pantallas del móvil: pedir el código, la partida en directo y el repaso de una jugada anterior con el botón Volver al directo](img/web_movil.png)

- El tablero se actualiza solo con cada jugada, y también se ven las piezas comidas y el reloj.
- Las flechas repasan las jugadas anteriores sin molestar a quien juega. **Volver al directo** lleva a la posición actual.
- El último botón gira el tablero.
- Pueden mirar hasta **6 personas** a la vez.

**Código para mirar:** sin él, puede mirar cualquiera que esté en tu WiFi. Con **Poner un código** eliges 4 cifras y la página las pide la primera vez. Tras 5 fallos hay que esperar 1 minuto. Es distinto del PIN de la configuración.

### Dejar jugar

Activa **Jugar**. Desde entonces se puede elegir **En red** al empezar una partida. Quien quiera jugar escribe su nombre y espera: **nadie entra si no le dicen que sí en el aparato**. No necesita el código, que es solo para mirar.

Para jugar entre dos ajedreces, activa **Jugar** en los dos. Si apagas **Jugar** durante una partida en red, se corta a quien estaba jugando, aunque **Mirar** siga encendido.

!!! warning "Piensa en quién está en la red"
    La página enseña los nombres de los jugadores y viaja sin cifrar por tu WiFi. En una red compartida, pon un código y usa apodos. No abras el aparato a internet desde el router.

!!! tip "Si `ajedrez.local` no abre"
    Algunos móviles no entienden esos nombres: usa el QR o los números que aparecen debajo. Si tampoco va, comprueba que el móvil está en el mismo WiFi y no en una red de invitados.

## Jugar por Internet

El aparato puede jugar en un servidor [edu-chess](https://reasol-edu.github.io/edu-chess/), un programa libre que se instala en un ordenador del centro, en casa o en un alojamiento. No hay ninguno puesto de fábrica, y sin él el aparato no se conecta a ningún sitio para jugar. No hace falta activar **Jugar** en *En red*.

1. Con el WiFi conectado, toca **En red** en la pantalla de nueva partida y luego **Por Internet**.
2. Toca **Poner la dirección** y escríbela, por ejemplo `ajedrez.example.org`. Si hay PIN, lo pide.
3. Vuelve atrás. Si todo va bien, sale la pantalla para entrar.

![Pantalla Servidor con la dirección puesta y los botones Cambiar y Quitar](img/cfg_net_web_server.png)

Para cambiarla después, toca **Servidor** en la lista de partidas.

- **Con dominio**, la conexión va siempre cifrada y se comprueba el certificado.
- **Con números**, como `192.168.1.20`, se conecta sin cifrar al puerto 8080. Solo se permite dentro de tu red.

**Vincular una cuenta:** en *Con mi cuenta* sale un código que caduca a los pocos minutos. Escanea el QR, o entra en la web del servidor con tu usuario y escríbelo en **Mi cuenta**. Desde ahí también se desvincula el aparato, por ejemplo si se pierde.

!!! warning "Un aparato compartido"
    Quien coja el aparato jugará con la cuenta vinculada. En clase es mejor entrar como invitado, o tocar **Salir de la cuenta** al terminar.

| Si pone… | Qué hacer |
|---|---|
| El servidor no contesta | Revisar la dirección, y que el servidor esté encendido. |
| Su certificado no es válido | No es de fiar, o quien lo lleva tiene que [renovar el certificado](https://reasol-edu.github.io/edu-chess/07-internet.html). |
| Hay otra cosa, no un servidor de ajedrez | La dirección es de otra web. |
| Hay que actualizar este aparato | Hacerlo en [Versiones](#versiones). |

## Pantalla

![Pantalla de ajustes con la barra de brillo y el interruptor para girar la imagen](img/cfg_screen.png)

- **Brillo:** arrastra la barra. El cambio se ve mientras la mueves. El mínimo es el 10 %, para que siempre se pueda volver a subir.
- **Girar la imagen:** le da media vuelta a todo, para poner el aparato del revés. El tacto gira también. No tiene que ver con el modo [Cara a cara](05-dos-jugadores.md), que solo gira la parte de las negras.

## Dificultad

El Zorro, el Búho y el Dragón tienen tres límites que se pueden cambiar. Los animales más sencillos son fijos.

![Pantalla Dificultad con el tiempo, las jugadas y los despistes del Zorro, el Búho y el Dragón](img/cfg_tuning.png)

| Límite | Qué hace | Entre |
|---|---|:---:|
| **Tiempo** para pensar | Con más tiempo juega mejor, pero hay que esperarle más. | 0,3 s y 60 s |
| **Jugadas** que mira | Hasta dónde mira por delante. | 1 y 20 |
| **Despistes** a propósito | De cada cien jugadas, cuántas hace al azar. | 0 % y 50 % |

La búsqueda acaba con lo primero que se agote, el tiempo o las jugadas:

- **Para un Dragón más fuerte**, súbele el tiempo. Ya mira hasta 20 jugadas, así que casi siempre es el tiempo lo que lo frena.
- **Para un Búho más fuerte**, sube las dos cosas.
- **Para que sean más fáciles**, baja las jugadas o pon algún despiste.

Lo que has cambiado sale en amarillo, y **Los de fábrica** lo deja todo como venía. Vale desde la siguiente jugada, también en la partida que esté a medias.

!!! note "Con el modo adaptable"
    El [modo adaptable](04-ayudas.md) puede subir hasta dos niveles. Si le pones 60 segundos al Dragón, quien juegue contra el Zorro o el Búho también puede acabar esperándolos.

## PIN

Viene **desactivado**. Toca **Poner un PIN** y escribe 4 cifras dos veces. Desde entonces se pide para entrar en la configuración, no para jugar.

Tras 5 fallos seguidos hay que esperar 1 minuto, y el doble cada vez que se repite.

!!! tip "¿Has olvidado el PIN?"
    Enciende el aparato **con un dedo puesto en la pantalla** y mantenlo 10 segundos. Podrás borrarlo todo, también las partidas guardadas y la red WiFi. El PIN evita las travesuras, pero no protege de un adulto con el aparato en la mano.

## Versiones

Para poner al día el programa sin cables. Hace falta el WiFi con internet.

![Pantalla Versiones con la lista de versiones y los botones para instalarlas](img/cfg_net_upd_list.png)

1. Toca **Buscar**. Aparecen las últimas versiones publicadas.
2. Toca **Instalar** en la que quieras y confirma. Si hay PIN, lo pide.
3. Espera sin apagar el aparato. Tarda menos de un minuto y se reinicia solo.

Las partidas, los nombres y los ajustes se conservan.

- **Avisarme:** viene apagado. Si lo activas, el aparato mira una vez al día si hay una versión nueva y, si la hay, pone un punto amarillo en el engranaje. **Nunca instala nada por su cuenta.**
- **Volver a una versión anterior:** se puede, salvo que ponga «No compatible». Eso significa que no sabría leer tus partidas y ajustes de ahora.
- **Si algo va mal:** si la descarga se corta o no es la publicada, no se instala. Si la versión nueva no llega a arrancar, el aparato vuelve solo a la que tenía.

!!! note "Qué se envía"
    Al buscar se consulta la página del proyecto en GitHub y un servidor de hora. No se envían nombres, partidas ni ajustes, pero esos servidores ven la dirección de internet de tu casa o centro, como con cualquier página web.

!!! note "Si tienes la versión 0.1.0"
    Esa versión no sabe actualizarse sola: hay que [grabar la siguiente por USB](08-montaje.md#grabar-el-firmware-ya-compilado) una vez.

## Restablecer

- **Borrar los ajustes:** quita la red WiFi, el nombre en la red, los permisos de En red con su código, el servidor de Internet con la cuenta vinculada, el PIN y lo que hayas cambiado en Pantalla y en Dificultad. Las partidas siguen ahí.
- **Borrar todo:** borra además las partidas guardadas, la que esté a medias y los nombres, y reinicia el aparato.

Los dos piden confirmación, y el PIN si lo hay.

## Acerca de

La versión del programa y los datos del aparato. Ten a mano la **versión** si vas a contar un problema, y la **dirección MAC** si la red de tu centro solo admite aparatos apuntados. La MAC se ve con el WiFi encendido.

![Pantalla Acerca de con la versión, la placa, el WiFi, la dirección MAC y la memoria](img/cfg_about.png)
