#!/usr/bin/env python3
"""PELIGROSO. Actualiza el firmware del ESP32-C6, el chip que pone el WiFi de la placa.

Es opcional, y si el C6 no arranca después, la placa se queda sin WiFi. Lee antes «Actualizar el C6» en docs/manual/08-montaje.md.

  <venv>/bin/python tools/c6/update.py [--puerto /dev/...]     actualiza y vuelve al ajedrez
  <venv>/bin/python tools/c6/update.py --restaurar             solo vuelve al ajedrez, si algo se quedó a medias

El venv necesita esptool==5.3.dev3. La placa tiene que llevar ya el ajedrez.
El programa temporal se graba en la partición que el ajedrez no está usando; el ajedrez, las partidas y los ajustes no se tocan.
"""
import argparse, glob, hashlib, os, signal, struct, subprocess, sys, time, urllib.request, zlib

import serial

AQUI = os.path.dirname(os.path.abspath(__file__))
VERSION = "2.12.3"   # la que espera la plataforma de tools/c6/platformio.ini: si cambia una, cambia la otra (y el SHA-256)
URL = f"https://espressif.github.io/arduino-esp32/hosted/esp32c6-v{VERSION}.bin"
SHA256 = "12ea6b5e774863cd6c577b57879fff60a1580916db756f29e0d365d71f0cfa0b"
IMAGEN = os.path.join(AQUI, "c6.bin")
PROGRAMA = os.path.join(AQUI, ".pio/build/c6/firmware.bin")
TABLA = os.path.join(AQUI, ".pio/build/c6/partitions.bin")
COPIA = os.path.join(AQUI, "copia.bin")         # 0x8000-0xFFFF: tabla de particiones, ajustes y registro de arranque
OTADATA, APPS = 0xE000, (0x10000, 0x400000)


def fuera(msg):
    sys.exit(f"\nERROR: {msg}")


def esptool(puerto, *args):
    r = subprocess.run([sys.executable, "-m", "esptool", "--chip", "esp32p4", "-p", puerto, "-b", "460800", *args],
                       capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError((r.stdout + r.stderr)[-800:])


def imagen():
    if not os.path.exists(IMAGEN):
        print(f"Descargando {URL}")
        with urllib.request.urlopen(URL, timeout=60) as r:
            datos = r.read()
        with open(IMAGEN, "wb") as f:
            f.write(datos)
    with open(IMAGEN, "rb") as f:
        if hashlib.sha256(f.read()).hexdigest() != SHA256:
            fuera(f"{IMAGEN} no es la imagen esperada. Bórrala y prueba otra vez.")


def leer(puerto):
    """Lee dos veces y compara: hay versiones de esptool que en este chip devuelven basura sin avisar."""
    v = []
    for i in range(2):
        tmp = f"{COPIA}.{i}"
        esptool(puerto, "read-flash", "0x8000", "0x8000", tmp)
        with open(tmp, "rb") as f:
            v.append(f.read())
        os.remove(tmp)
    if v[0] != v[1] or len(v[0]) != 0x8000:
        fuera("las dos lecturas de la placa no coinciden. No se ha cambiado nada.")
    return v[0]


def crc(seq):
    return zlib.crc32(struct.pack("<I", seq), 0xFFFFFFFF) & 0xFFFFFFFF


def particion_activa(datos):
    """La partición (0 o 1) que arranca, según el registro de arranque de ESP-IDF."""
    mejor = None
    for o in (OTADATA - 0x8000, OTADATA - 0x8000 + 0x1000):
        seq, = struct.unpack_from("<I", datos, o)
        estado, c = struct.unpack_from("<II", datos, o + 24)
        if seq in (0, 0xFFFFFFFF) or c != crc(seq) or estado in (3, 4):   # vacío, roto o descartado
            continue
        if mejor is None or seq > mejor[0]:
            mejor = (seq, estado)
    if mejor is None:
        fuera("no se sabe qué partición arranca. Graba antes el ajedrez con tools/flash.sh.")
    if mejor[1] not in (2, 0xFFFFFFFF):
        fuera("el ajedrez se acaba de actualizar. Enciéndelo, espera un minuto y prueba otra vez.")
    return (mejor[0] - 1) % 2


def arranque(particion):
    seq = particion + 1
    return (struct.pack("<I", seq) + b"\xff" * 24 + struct.pack("<I", crc(seq))).ljust(0x2000, b"\xff")


def escribir_arranque(puerto, datos):
    tmp = COPIA + ".arranque"
    with open(tmp, "wb") as f:
        f.write(datos)
    esptool(puerto, "write-flash", hex(OTADATA), tmp)
    os.remove(tmp)


def restaurar(puerto):
    with open(COPIA, "rb") as f:
        datos = f.read()
    for _ in range(3):
        try:
            escribir_arranque(puerto, datos[OTADATA - 0x8000:])
            os.remove(COPIA)
            print("La placa vuelve a arrancar el ajedrez.")
            return
        except (RuntimeError, OSError) as e:
            error = e
            time.sleep(3)
    fuera(f"no se ha podido volver al ajedrez: {error}\nDesenchufa la placa, enchúfala y ejecuta: update.py --restaurar")


class Placa:
    """Lee el puerto serie línea a línea. Se abre una sola vez: abrirlo de nuevo puede reiniciar la placa en mitad del envío."""

    def __init__(self, puerto):
        self.s, self.puerto, self.resto = None, puerto, ""

    def abrir(self, segundos=20):
        fin = time.time() + segundos
        while True:
            try:
                s = serial.Serial()
                s.port, s.baudrate, s.timeout, s.write_timeout, s.dtr, s.rts = self.puerto, 115200, 0.3, 2, False, False
                s.open()
                self.s, self.resto = s, ""
                return
            except (serial.SerialException, OSError):
                if time.time() > fin:
                    raise
                time.sleep(0.5)

    def cerrar(self):
        try:
            self.s.close()
        except (serial.SerialException, OSError):
            pass

    def lineas(self):
        self.resto += self.s.read(4096).decode("utf8", "replace")
        *v, self.resto = self.resto.split("\n")
        return [l.strip() for l in v if l.startswith("[c6]")]

    def version(self, segundos=40):
        """La versión del C6, o None si no contesta."""
        fin, pedir = time.time() + segundos, time.time() + 6   # al arrancar ya la dice; si no, se pide
        while time.time() < fin:
            try:
                if time.time() > pedir:
                    self.s.write(b"V")
                    pedir = time.time() + 5
                for l in self.lineas():
                    if "version=" in l:
                        v = l.split("version=")[1].split()[0]
                        return v if "radio=1" in l and v != "0.0.0" else None
            except (serial.SerialException, OSError):   # se está reiniciando
                self.cerrar()
                self.abrir()
        return None

    def actualizar(self, silencio=90):
        """Manda la imagen y espera al reinicio. Devuelve None si ha ido bien, o lo que ha pasado."""
        self.s.write(b"U")
        ultima = time.time()
        while time.time() - ultima < silencio:
            try:
                for l in self.lineas():
                    ultima = time.time()
                    print("  " + l[5:], flush=True)
                    if "FALLO" in l or "NADA" in l:
                        return l[5:]
                    if "REINICIO" in l:
                        return None
            except (serial.SerialException, OSError):
                # Se ha perdido el puerto a medias: la placa puede seguir enviando, así que se le deja tiempo antes de tocarla
                print("  Se ha perdido la conexión. No desenchufes la placa: espero dos minutos.", flush=True)
                time.sleep(120)
                return "se ha perdido la conexión"
        return "la placa no contesta"


def main():
    p = argparse.ArgumentParser(description="PELIGROSO: actualiza el ESP32-C6, el chip del WiFi. Lee antes el manual (08-montaje.md).")
    p.add_argument("--puerto", help="puerto serie de la placa")
    p.add_argument("--restaurar", action="store_true", help="solo vuelve al ajedrez, si algo se quedó a medias")
    a = p.parse_args()
    puertos = [a.puerto] if a.puerto else glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*")
    if len(puertos) != 1:
        fuera(f"indica el puerto con --puerto (encontrados: {', '.join(puertos) or 'ninguno'}).")
    puerto = puertos[0]

    if a.restaurar:
        if not os.path.exists(COPIA):
            fuera("no hay nada que restaurar.")
        return restaurar(puerto)
    if os.path.exists(COPIA):
        fuera("la vez anterior se quedó a medias. Ejecuta antes: update.py --restaurar")

    imagen()
    print("Compilando el programa temporal...")
    pio = os.path.expanduser("~/.platformio/penv/bin/pio")
    r = subprocess.run([pio if os.path.exists(pio) else "pio", "run", "-d", AQUI], capture_output=True, text=True)
    if r.returncode:
        fuera("no compila:\n" + (r.stdout + r.stderr)[-2000:])

    print("Leyendo la placa...")
    try:
        datos = leer(puerto)
    except RuntimeError as e:
        fuera(f"no se puede leer la placa: {e}\n¿Tiene el venv esptool 5.3.dev3?")
    with open(TABLA, "rb") as f:
        tabla = f.read()
    if datos[:len(tabla)] != tabla:
        fuera("la placa no lleva el ajedrez (sus particiones son otras). Grábalo antes con tools/flash.sh.")
    libre = 1 - particion_activa(datos)

    print(f"""
*** PELIGRO ***
Vas a cambiar el firmware del chip del WiFi por la versión {VERSION}.
  - No hace falta para jugar, y el WiFi funciona también con la versión que trae.
  - Si el chip no arranca después, la placa se queda SIN WIFI, y no hay una forma probada de recuperarla.
  - No desenchufes la placa ni dejes que el ordenador se duerma. La pantalla estará apagada: es normal.
""")
    if input("Escribe ACTUALIZAR para seguir: ").strip() != "ACTUALIZAR":
        sys.exit("No se ha cambiado nada.")

    with open(COPIA, "wb") as f:
        f.write(datos)
    signal.signal(signal.SIGINT, signal.SIG_IGN)   # un Ctrl-C a medias es justo lo que no debe pasar
    problema = despues = None
    placa = Placa(puerto)
    try:
        print("Grabando el programa temporal...")
        esptool(puerto, "write-flash", hex(APPS[libre]), PROGRAMA)
        escribir_arranque(puerto, arranque(libre))
        placa.abrir()
        antes = placa.version()
        print(f"Versión del C6: {antes or 'no contesta'}")
        if antes is None:
            problema = "el C6 no contesta, así que no se ha tocado"
        elif tuple(map(int, antes.split("."))) >= tuple(map(int, VERSION.split("."))):
            print("Ya está al día: no se toca.")
            despues = antes
        else:
            problema = placa.actualizar()
            time.sleep(2)
            placa.cerrar()
            placa.abrir()
            despues = placa.version()
            print(f"Versión del C6: {despues or 'no contesta'}")
            if despues == VERSION:
                problema = None
            elif problema is None:
                problema = "el C6 no ha arrancado con la versión nueva"
    except (RuntimeError, serial.SerialException, OSError) as e:
        problema = str(e)
    placa.cerrar()
    restaurar(puerto)
    if problema:
        fuera(f"{problema}. Versión del C6: {despues or 'desconocida'}. Mira en Configuración > WiFi si aún funciona.")
    print("Listo.")


if __name__ == "__main__":
    main()
