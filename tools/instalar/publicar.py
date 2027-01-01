#!/usr/bin/env python3
"""Prepara los ficheros que instala la página «¿Qué placa tengo?» (docs/manual/instalar).

    python3 tools/instalar/publicar.py <versión> <carpeta> <destino>

<carpeta> tiene los «…-completo.bin» de una release y sus SHA256SUMS. De cada imagen se sacan el cargador, las particiones, la marca
de arranque y el programa. <destino> es la carpeta instalar/firmware de la web ya generada: recibe los trozos y el indice.json con
direcciones y SHA-256. Falla si una imagen no es de su placa, para no publicar una instalación que no arrancaría.
"""
import hashlib
import json
import pathlib
import re
import sys

PLACAS = {"jc1060p470": "", "jc1060p470_v1": "-placa-original"}   # entorno y sufijo de sus ficheros (firmware.yml)
ESP32P4 = 18   # identificador del chip en la cabecera de la imagen (bytes 12-13)
# Nombre, dirección y fin. Entre las particiones y la marca de arranque está la NVS, que no se graba
TROZOS = (("bootloader", 0x2000, 0x8000), ("partitions", 0x8000, 0x9000), ("boot_app0", 0xE000, 0x10000), ("firmware", 0x10000, None))


def exigir(condicion, mensaje):
    if not condicion:
        sys.exit(f"publicar.py: {mensaje}")


def main(version, origen, destino):
    origen, destino = pathlib.Path(origen), pathlib.Path(destino)
    sumas = {}
    for f in origen.glob("SHA256SUMS*"):
        for linea in f.read_text().splitlines():
            suma, nombre = linea.split()
            sumas[nombre.lstrip("*")] = suma
    indice = {"version": version, "placas": {}}
    for env, sufijo in PLACAS.items():
        nombre = f"esp32-chess-{version}{sufijo}-completo.bin"
        imagen = (origen / nombre).read_bytes()
        exigir(hashlib.sha256(imagen).hexdigest() == sumas.get(nombre), f"{nombre} no coincide con SHA256SUMS")
        datos = {n: imagen[a:b] for n, a, b in TROZOS}
        for n in ("bootloader", "firmware"):
            exigir(datos[n][:1] == b"\xe9" and int.from_bytes(datos[n][12:14], "little") == ESP32P4, f"{nombre}: {n} no es una imagen de ESP32-P4")
        exigir(datos["bootloader"][3] >> 4 == 4, f"{nombre}: el cargador no está preparado para 16 MB de flash")
        exigir(datos["partitions"][:2] == b"\xaa\x50", f"{nombre}: no hay tabla de particiones en 0x8000")
        exigir(datos["boot_app0"][:4] == b"\x01\0\0\0", f"{nombre}: la marca de arranque no elige la primera partición")
        exigir(len(datos["firmware"]) <= 0x3F0000, f"{nombre}: el programa no cabe en su partición")
        marca = re.search(rb"#ajedrez-fw:([a-z0-9_]+):(\d+)\0", datos["firmware"])
        exigir(marca and marca[1].decode() == env, f"{nombre}: no lleva la marca de su placa")
        ficheros = []
        for n, direccion, _ in TROZOS:
            salida = destino / env / f"{n}.bin"
            salida.parent.mkdir(parents=True, exist_ok=True)
            salida.write_bytes(datos[n])
            ficheros.append({"dir": direccion, "fichero": f"{env}/{n}.bin", "sha256": hashlib.sha256(datos[n]).hexdigest()})
        indice["placas"][env] = {"modelo": int(marca[2]), "ficheros": ficheros}
    (destino / "indice.json").write_text(json.dumps(indice, indent=1))   # lo último: sin él, la página solo identifica
    print(f"{version}: {', '.join(indice['placas'])}")


if __name__ == "__main__":
    exigir(len(sys.argv) == 4, "uso: publicar.py <versión> <carpeta> <destino>")
    main(*sys.argv[1:])
