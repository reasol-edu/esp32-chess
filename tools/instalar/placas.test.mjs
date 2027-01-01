// node --test tools/instalar/placas.test.mjs
import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { PLACAS, APP0, APP1, OTADATA, placaDelChip, buscarMarca, crc32, ranuraActiva, trozos, ficherosAGrabar, tablaCorrecta, impedimento } from "../../docs/manual/instalar/placas.mjs";

const leer = (ruta) => readFile(new URL(`../../${ruta}`, import.meta.url), "utf8");
const bytes = (s) => new TextEncoder().encode(s);
const otadata = (a, b) => {
  const d = new Uint8Array(0x2000).fill(0xff), v = new DataView(d.buffer);
  [a, b].forEach((s, i) => {
    if (!s) return;
    v.setUint32(i * 0x1000, s.sec, true);
    v.setUint32(i * 0x1000 + 24, s.estado ?? 0xffffffff, true);
    v.setUint32(i * 0x1000 + 28, s.crc ?? crc32(d.subarray(i * 0x1000, i * 0x1000 + 4)), true);
  });
  return d;
};

test("el chip decide la placa", () => {
  assert.equal(placaDelChip("ESP32-P4", 302), "jc1060p470");
  assert.equal(placaDelChip("ESP32-P4", 300), "jc1060p470");
  assert.equal(placaDelChip("ESP32-P4", 103), "jc1060p470_v1");
  assert.equal(placaDelChip("ESP32-S3", 300), null);
});

test("las placas son entornos de platformio.ini y sus sufijos, los de firmware.yml", async () => {
  const ini = await leer("platformio.ini"), yml = await leer(".github/workflows/firmware.yml");
  for (const [env, p] of Object.entries(PLACAS)) {
    assert.ok(ini.includes(`[env:${env}]`));
    assert.match(yml, new RegExp(`- env: ${env}\\n\\s+suffix: "${p.sufijo}"`));
  }
});

test("la marca se encuentra completa y se ignora el prefijo suelto", async () => {
  assert.deepEqual(buscarMarca(bytes("xx#ajedrez-fw:\0\0#ajedrez-fw:jc1060p470_v1:12\0yy")), { placa: "jc1060p470_v1", modelo: 12 });
  assert.equal(buscarMarca(bytes("#ajedrez-fw:jc1060p4")), null);   // cortada al final del trozo
  assert.equal(buscarMarca(bytes("#ajedrez-fw:jc1060p470\0")), null);
  assert.equal(buscarMarca(bytes("nada")), null);
  assert.ok((await leer("src/update/fw_marker.h")).includes('#define FW_MARK_PREFIX "#ajedrez-fw:"'));
});

test("partición activa", () => {
  assert.equal(crc32(Uint8Array.of(1, 0, 0, 0)), 0x4743989a);           // valor de boot_app0.bin
  assert.equal(ranuraActiva(otadata()), APP0);
  assert.equal(ranuraActiva(otadata({ sec: 1 })), APP0);
  assert.equal(ranuraActiva(otadata({ sec: 1 }, { sec: 2 })), APP1);
  assert.equal(ranuraActiva(otadata({ sec: 3 }, { sec: 2 })), APP0);
  assert.equal(ranuraActiva(otadata({ sec: 1 }, { sec: 2, estado: 4 })), APP0);
  assert.equal(ranuraActiva(otadata({ sec: 1 }, { sec: 2, crc: 0 })), APP0);
});

test("los trozos cubren la zona y empiezan donde suele estar la marca", () => {
  const t = trozos(APP1);
  assert.equal(t[0].dir, APP1 + 0x90000);
  assert.equal(new Set(t.map((x) => x.dir)).size, 0x30);
  assert.ok(t.every((x) => x.tam > 0x10000 && x.dir + x.tam <= APP1 + 0x3f0000));
});

test("solo se actualiza sobre el ajedrez de la misma placa y con datos que se sepan leer", () => {
  const marca = (placa, modelo) => ({ placa, modelo });
  assert.equal(impedimento(marca("jc1060p470", 1), "jc1060p470", 1), null);
  assert.equal(impedimento(marca("jc1060p470", 1), "jc1060p470", 2), null);
  assert.match(impedimento(marca("jc1060p470", 2), "jc1060p470", 1), /más nueva/);
  assert.match(impedimento(marca("jc1060p470_v1", 1), "jc1060p470", 1), /otra revisión/);
  assert.match(impedimento(null, "jc1060p470", 1), /No encuentro/);
});

test("al actualizar solo se graban el programa y, al final, otadata", () => {
  const placas = { x: { ficheros: [0x2000, 0x8000, OTADATA, APP0].map((dir) => ({ dir })) } };
  const dirs = (modo) => ficherosAGrabar({ placas }, "x", modo).map((f) => f.dir);
  assert.deepEqual(dirs("actualizar"), [APP0, OTADATA]);
  assert.deepEqual(dirs("cero"), [0x2000, 0x8000, OTADATA, APP0]);
  assert.equal(ficherosAGrabar({ placas }, "otra", "cero"), null);
  assert.equal(ficherosAGrabar(null, "x", "cero"), null);
});

test("tablaCorrecta coincide con partitions.csv", async () => {
  const filas = (await leer("partitions.csv")).split("\n").filter((l) => l && !l.startsWith("#")).map((l) => l.split(",").map((x) => x.trim()));
  const b = new Uint8Array(0x1000).fill(0xff), v = new DataView(b.buffer);
  filas.forEach(([nombre, , , dir, tam], i) => {
    b.fill(0, i * 32, i * 32 + 32);
    v.setUint16(i * 32, 0x50aa, true);
    v.setUint32(i * 32 + 4, Number(dir), true);
    v.setUint32(i * 32 + 8, Number(tam), true);
    b.set(bytes(nombre), i * 32 + 12);
  });
  assert.ok(tablaCorrecta(b));
  v.setUint32(2 * 32 + 8, 0x100000, true);   // app0 de otro tamaño
  assert.ok(!tablaCorrecta(b));
  assert.ok(!tablaCorrecta(new Uint8Array(0x1000).fill(0xff)));
});
