// Página «¿Qué placa tengo?»: lee el chip por USB (Web Serial), dice qué placa es e instala el ajedrez.
// Identificar solo lee. Solo se graba tras elegir el modo y confirmar el modelo. No envía nada a ningún servidor.
// Adaptada de la de deye-monitor.
import { PLACAS, OTADATA, placaDelChip, buscarMarca, ranuraActiva, trozos, tablaCorrecta, impedimento, ficherosAGrabar } from "./placas.mjs";

const $ = (id) => document.getElementById(id);
const BAUDIOS_ROM = 115200;
const BAUDIOS = 460800;   // si el adaptador no los admite, esptool-js vuelve a 115200
let ocupado = false;
let puerto = null;        // el último elegido: no se vuelve a pedir para instalar
let placa = null;         // entorno propuesto o elegido
let indice = null;        // firmware/indice.json

function estado(texto, tipo = "info") {
  $("estado").textContent = texto;
  $("estado").dataset.tipo = tipo;
}
function anotar(texto) {
  $("registro").textContent += texto + "\n";
}
function mostrar(id, si) { $(id).hidden = !si; }
function avance(valor, max = 1) {
  mostrar("avance", true);
  if (valor === null) $("avance").removeAttribute("value");
  else { $("avance").max = max; $("avance").value = valor; }
}
function ocupar(si) {
  ocupado = si;
  for (const e of document.querySelectorAll("#conectar, #i-modo, #i-confirmo, [data-env]")) e.disabled = si;
  if (!si) mostrar("avance", false);
  revisarBoton();
}

// ── Resultado ───────────────────────────────────────────────────────────

const modo = () => document.querySelector("[name=modo]:checked")?.value;

function revisarBoton() {
  const b = $("instalar"), cero = modo() === "cero";
  b.disabled = ocupado || !("serial" in navigator) || !modo() || !$("i-confirmo").checked;
  b.textContent = cero ? "Borrar e instalar" : "Instalar";
  b.classList.toggle("peligro", cero);
}

function resultado(env, porque) {
  const p = PLACAS[env];
  placa = env;
  $("r-nombre").textContent = $("i-placa").textContent = p.nombre;
  $("r-detalle").textContent = p.detalle;
  $("r-porque").textContent = porque;
  $("r-comprobar").textContent = p.comprobar;
  $("r-entorno").textContent = env;
  $("r-fichero").textContent = `esp32-chess-${indice?.version ?? "<versión>"}${p.sufijo}-completo.bin`;
  const disponible = !!ficherosAGrabar(indice, env, "cero");
  $("i-version").textContent = disponible ? indice.version : "";
  $("i-confirmo").checked = false;
  for (const r of document.querySelectorAll("[name=modo]")) r.checked = false;
  mostrar("instalacion", disponible);
  mostrar("sin-instalacion", !disponible);
  mostrar("resultado", true);
  revisarBoton();
  $("resultado").focus();
}

// ── Placa ───────────────────────────────────────────────────────────────

async function pedirPuerto() {
  try {
    puerto = await navigator.serial.requestPort();
    return true;
  } catch (e) {
    if (e.name === "NotFoundError") estado("No has elegido ningún puerto. Si la lista salía vacía, prueba con otro cable: algunos solo cargan.", "aviso");
    else estado(`El navegador no ha dejado abrir el puerto: ${e.message}`, "error");
    return false;
  }
}

// Conecta, identifica el chip, ejecuta `tarea` y deja siempre la placa reiniciada y el puerto cerrado
async function conPlaca(tarea) {
  let transporte, cargador;
  try {
    const { ESPLoader, Transport } = await import("./vendor/esptool-js-0.8.1.js");
    transporte = new Transport(puerto);
    cargador = new ESPLoader({
      transport: transporte, baudrate: BAUDIOS, romBaudrate: BAUDIOS_ROM,
      terminal: { clean() {}, write(t) { anotar(t); }, writeLine(t) { anotar(t); } },
    });
    cargador.FLASH_READ_TIMEOUT = 5000;   // por defecto, 100 s sin respuesta
    await cargador.detectChip();
    if (!cargador.chip) throw new Error("no se reconoce el chip");
    const chip = cargador.chip.CHIP_NAME;
    const revision = chip === "ESP32-P4" ? await cargador.chip.getChipRevision(cargador) : 0;
    const visible = chip === "ESP32-P4" ? `${chip} revisión ${Math.floor(revision / 100)}.${revision % 100}` : chip;
    anotar(`Chip: ${visible}`);
    return await tarea(cargador, visible, placaDelChip(chip, revision));
  } finally {
    try { if (cargador?.chip) await cargador.after("hard_reset"); } catch (e) { anotar(`Reinicio: ${e.message}`); }
    try { await transporte?.disconnect(); } catch (e) { anotar(`Cierre: ${e.message}`); }
  }
}

// Leer y grabar la flash necesita el programa auxiliar de Espressif, que se carga en RAM
async function cargarAuxiliar(cargador) {
  // Como hace esptool: por el USB del propio chip, el vigilante reiniciaría la placa a mitad del trabajo
  await cargador.chip.postConnect?.(cargador);
  await cargador.runStub();
  if (!cargador.IS_STUB) throw new Error("la placa no admite el programa auxiliar");
  await cargador.changeBaud();
}

// ── Identificar ─────────────────────────────────────────────────────────

async function identificar() {
  if (!await pedirPuerto()) return;
  $("registro").textContent = "";
  mostrar("resultado", false);
  ocupar(true);
  let env = null, chip = "";
  try {
    estado("Conectando con la placa…");
    await conPlaca(async (_, visible, encontrada) => { chip = visible; env = encontrada; });
    if (env) estado("Placa identificada.", "bien");
    else estado(`Es un ${chip}: no corresponde a ninguna de las placas compatibles.`, "aviso");
  } catch (e) {
    env = null;
    anotar(`Error: ${e.message}`);
    estado("No he podido hablar con la placa. Cierra cualquier otro programa que use el puerto y reintenta. "
      + "Si sigue igual, mantén pulsado el botón BOOT mientras conectas.", "error");
  } finally {
    ocupar(false);
  }
  if (env) resultado(env, `Lleva un chip ${chip}. De las placas compatibles, solo esta lo usa.`);   // con el puerto ya libre
}

// ── Instalar ────────────────────────────────────────────────────────────

class Aviso extends Error {}   // no se ha grabado nada: el texto se enseña tal cual

async function descargar(lista) {
  const datos = [];
  for (const f of lista) {
    const r = await fetch(new URL(`firmware/${f.fichero}`, import.meta.url), { cache: "no-cache" });
    if (!r.ok) throw new Aviso(`No se ha podido descargar el programa (error ${r.status}). No se ha grabado nada.`);
    const b = new Uint8Array(await r.arrayBuffer());
    const huella = [...new Uint8Array(await crypto.subtle.digest("SHA-256", b))].map((x) => x.toString(16).padStart(2, "0")).join("");
    if (huella !== f.sha256) throw new Aviso("El programa descargado está dañado. Recarga la página y reintenta. No se ha grabado nada.");
    datos.push({ address: f.dir, data: b });
  }
  return datos;
}

async function marcaInstalada(cargador) {
  if (!tablaCorrecta(await cargador.readFlash(0x8000, 0x1000))) return null;
  const inicio = ranuraActiva(await cargador.readFlash(OTADATA, 0x2000));
  if ((await cargador.readFlash(inicio, 0x1000))[0] !== 0xe9) return null;   // sin programa en esa zona
  const lista = trozos(inicio);
  for (let i = 0; i < lista.length; i++) {
    avance(i, lista.length);
    const marca = buscarMarca(await cargador.readFlash(lista[i].dir, lista[i].tam));
    if (marca) return marca;
  }
  return null;
}

const avisarAlSalir = (e) => e.preventDefault();

async function instalar() {
  const env = placa, cero = modo() === "cero";
  if (!puerto && !await pedirPuerto()) return;
  $("registro").textContent = "";
  ocupar(true);
  avance(null);
  $("estado").scrollIntoView({ block: "center" });
  let grabando = false;
  addEventListener("beforeunload", avisarAlSalir);
  try {
    estado("Descargando el programa…");
    const ficheros = await descargar(ficherosAGrabar(indice, env, cero ? "cero" : "actualizar"));
    estado("Conectando con la placa…");
    await conPlaca(async (cargador, visible, encontrada) => {
      if (encontrada !== env) throw new Aviso(`La placa conectada lleva un ${visible} y no es una ${PLACAS[env].nombre}. No se ha grabado nada.`);
      await cargarAuxiliar(cargador);
      const tam = await cargador.detectFlashSize();
      if (tam !== "16MB") throw new Aviso(`La placa tiene ${tam || "un tamaño desconocido"} de memoria flash y el ajedrez necesita 16 MB. No se ha grabado nada.`);
      if (!cero) {
        estado("Comprobando el programa que lleva la placa: puede tardar un minuto…");
        const marca = await marcaInstalada(cargador);
        anotar(marca ? `Programa instalado: ${marca.placa}, datos ${marca.modelo}` : "Programa instalado: no es el ajedrez");
        const motivo = impedimento(marca, env, indice.placas[env].modelo);
        if (motivo) throw new Aviso(`${motivo} No se ha grabado nada.`);
      }
      grabando = true;
      avance(null);
      if (cero) {
        estado("Borrando la placa. No la desconectes…");
        await cargador.eraseFlash();
      }
      estado("Instalando. No desconectes la placa ni cierres esta página…");
      const total = ficheros.reduce((n, f) => n + f.data.length, 0);
      const previos = ficheros.map((_, i) => ficheros.slice(0, i).reduce((n, f) => n + f.data.length, 0));
      // Comprueba cada fichero con su MD5 y falla si lo grabado no coincide
      await cargador.writeFlash({
        fileArray: ficheros, flashMode: "keep", flashFreq: "keep", flashSize: "keep", eraseAll: false, compress: true,
        reportProgress: (i, hecho, deTotal) => avance(previos[i] + ficheros[i].data.length * hecho / deTotal, total),
      });
    });
    estado(`Instalado el ajedrez ${indice.version} y comprobado. La placa se está reiniciando.`
      + (cero ? "" : " Se han conservado las partidas y los ajustes.")
      + " Si la pantalla sigue apagada, desconecta el cable y vuelve a conectarlo.", "bien");
  } catch (e) {
    anotar(`Error: ${e.message}`);
    if (e instanceof Aviso) estado(e.message, "aviso");
    else if (grabando) estado("La instalación se ha interrumpido y la placa puede no arrancar. No está estropeada: desconéctala, vuelve a conectarla y repite la instalación. "
      + "Si no responde, mantén pulsado el botón BOOT mientras la conectas.", "error");
    else estado("No he podido preparar la placa y no se ha grabado nada. Cierra cualquier otro programa que use el puerto y reintenta. "
      + "Si sigue igual, mantén pulsado el botón BOOT mientras conectas.", "error");
    puerto = null;   // tras un fallo puede haber que elegir otro
  } finally {
    removeEventListener("beforeunload", avisarAlSalir);
    ocupar(false);
  }
}

// ── Inicio ──────────────────────────────────────────────────────────────

try {
  const r = await fetch(new URL("firmware/indice.json", import.meta.url), { cache: "no-cache", signal: AbortSignal.timeout(8000) });
  if (r.ok) indice = await r.json();
} catch (e) { anotar(`Sin programa publicado: ${e.message}`); }

if ("serial" in navigator) {
  $("conectar").addEventListener("click", identificar);
  $("instalar").addEventListener("click", instalar);
  $("i-modo").addEventListener("change", revisarBoton);
  $("i-confirmo").addEventListener("change", revisarBoton);
} else {
  $("conectar").disabled = true;
  estado("Este navegador no puede acceder al USB. Usa Chrome, Edge o Firefox 151 o posterior en un ordenador, o elige tu placa en la tabla de abajo.", "aviso");
}
for (const b of document.querySelectorAll("[data-env]")) {
  b.addEventListener("click", () => resultado(b.dataset.env, "La has elegido tú."));
}
