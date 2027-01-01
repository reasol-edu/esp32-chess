// Qué placa es y qué se le graba, a partir de lo que se lee por USB. Sin DOM ni puerto serie: se prueba con
// `node --test tools/instalar/placas.test.mjs`. Las claves son los entornos de platformio.ini.

export const PLACAS = {
  jc1060p470: {
    nombre: "Guition JC1060P470, placa actual",
    detalle: "7 pulgadas, 1024 × 600, panel «V2».",
    comprobar: "Comprueba que mide unos 18 cm de diagonal y que la etiqueta de la trasera dice «V2».",
    sufijo: "",
  },
  jc1060p470_v1: {
    nombre: "Guition JC1060P470, placa original",
    detalle: "7 pulgadas, 1024 × 600, panel antiguo. El programa para esta placa compila, pero no lo hemos probado en ninguna.",
    comprobar: "Comprueba que mide unos 18 cm de diagonal y que la etiqueta de la trasera no dice «V2».",
    sufijo: "-placa-original",
  },
};

// chip: nombre que da esptool-js. revision: mayor × 100 + menor (301 = v3.1). Devuelve el entorno, o null si no es compatible.
export function placaDelChip(chip, revision) {
  if (chip !== "ESP32-P4") return null;
  return revision >= 300 ? "jc1060p470" : "jc1060p470_v1";
}

// Cada programa lleva «#ajedrez-fw:<placa>:<modelo de datos>\0» (src/update/fw_marker.h) desde la 0.2.0. El prefijo aparece
// también suelto, seguido de \0: esa copia no cuenta. Devuelve { placa, modelo } o null.
const PREFIJO = [..."#ajedrez-fw:"].map((c) => c.charCodeAt(0));
export function buscarMarca(bytes) {
  for (let i = bytes.indexOf(PREFIJO[0]); i >= 0; i = bytes.indexOf(PREFIJO[0], i + 1)) {
    if (!PREFIJO.every((c, k) => bytes[i + k] === c)) continue;
    let s = "", j = i + PREFIJO.length;
    while (j < bytes.length && bytes[j] !== 0 && s.length < 40) s += String.fromCharCode(bytes[j++]);
    const m = bytes[j] === 0 && /^([a-z0-9_]+):(\d+)$/.exec(s);
    if (m) return { placa: m[1], modelo: Number(m[2]) };
  }
  return null;
}

// Partición activa según otadata (dos sectores de 4 KiB): gana la secuencia válida más alta. Con otadata vacía arranca app0.
export const OTADATA = 0xe000, APP0 = 0x10000, APP1 = 0x400000;
export function ranuraActiva(otadata) {
  const v = new DataView(otadata.buffer, otadata.byteOffset, otadata.byteLength);
  let mejor = 0;
  for (const base of [0, 0x1000]) {
    const sec = v.getUint32(base, true), estado = v.getUint32(base + 24, true);
    const valida = sec !== 0xffffffff && sec > 0 && v.getUint32(base + 28, true) === crc32(otadata.subarray(base, base + 4));
    if (valida && estado !== 3 && estado !== 4) mejor = Math.max(mejor, sec);   // 3 y 4: descartada
  }
  return mejor && (mejor - 1) % 2 ? APP1 : APP0;
}

// CRC de otadata: el de esp_rom_crc32_le(UINT32_MAX, …)
export function crc32(bytes) {
  let c = 0;
  for (const b of bytes) {
    c ^= b;
    for (let k = 0; k < 8; k++) c = c & 1 ? (c >>> 1) ^ 0xedb88320 : c >>> 1;
  }
  return (c ^ 0xffffffff) >>> 0;
}

// Trozos en los que buscar la marca, empezando por donde suele estar (0xB2B5C en la 0.7.0). Se solapan para no partirla.
export function trozos(inicio, tam = 0x300000, paso = 0x10000, solape = 0x40) {
  const t = [];
  for (let o = 0; o < tam; o += paso) t.push({ dir: inicio + o, tam: paso + solape });
  const cerca = (x) => (x.dir - inicio >= 0x90000 && x.dir - inicio < 0xf0000 ? 0 : 1);
  return t.sort((a, b) => cerca(a) - cerca(b) || a.dir - b.dir);
}

// La tabla de particiones (0x8000) es la de partitions.csv. Si no lo es, la placa lleva otro programa, o ninguno.
export function tablaCorrecta(b) {
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength), hay = {};
  for (let p = 0; p + 32 <= b.length && v.getUint16(p, true) === 0x50aa; p += 32) {
    const nombre = String.fromCharCode(...b.subarray(p + 12, p + 28)).split("\0")[0];
    hay[nombre] = [v.getUint32(p + 4, true), v.getUint32(p + 8, true)].join();
  }
  const esperada = { nvs: [0x9000, 0x5000], otadata: [OTADATA, 0x2000], app0: [APP0, 0x3f0000], app1: [APP1, 0x3f0000] };
  return Object.entries(esperada).every(([n, x]) => hay[n] === x.join());
}

// Por qué no se puede actualizar conservando los datos, o null si se puede. Las mismas reglas que el propio aparato
// (fw_mark_check). La tabla de particiones no basta: la de otros programas, como Deye Monitor, es idéntica.
export function impedimento(marca, env, modeloNuevo) {
  if (!marca) return "No encuentro el ajedrez en esta placa, o es anterior a la 0.2.0. Para instalarlo, elige «Instalar desde cero»: borra todo lo que haya en ella.";
  if (marca.placa !== env) return "El ajedrez que lleva esta placa es el de la otra revisión. Elige «Instalar desde cero».";
  if (marca.modelo > modeloNuevo) return "La placa lleva una versión más nueva que la publicada, y esta no sabría leer sus partidas y ajustes.";
  return null;
}

// Ficheros que se graban, en orden. `indice` es firmware/indice.json (lo crea tools/instalar/publicar.py).
// Al actualizar, el programa va antes que otadata: si se corta con app1 en uso, la placa sigue arrancando la versión anterior.
// Las partidas y los ajustes (nvs) no se tocan.
export function ficherosAGrabar(indice, env, modo) {
  const todos = indice?.placas?.[env]?.ficheros;
  if (!todos) return null;
  const orden = modo === "actualizar" ? [APP0, OTADATA] : todos.map((f) => f.dir);
  const lista = orden.map((dir) => todos.find((f) => f.dir === dir));
  return lista.includes(undefined) ? null : lista;
}
