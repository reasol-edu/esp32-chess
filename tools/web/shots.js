// Capturas de la página web para el manual: make screenshots-web. Necesita Node.js, puppeteer (npm i -g puppeteer; si no lo
// encuentra, NODE_PATH=<carpeta node_modules>) y Chrome.
// Usa tools/web/dev.py, así que lo que sale es la página de verdad con los mensajes de verdad.
const { execSync, spawn } = require('child_process'), path = require('path');
const load = m => { try { return require(m); } catch { return require(path.join(execSync('npm root -g').toString().trim(), m)); } };
const pp = load('puppeteer'), ROOT = path.resolve(__dirname, '../..'), OUT = process.argv[2] || path.join(ROOT, 'docs/manual/img');
const zz = ms => new Promise(r => setTimeout(r, ms));
const DESK = { width: 1100, height: 720 }, PHONE = { width: 390, height: 780, deviceScaleFactor: 2, isMobile: true, hasTouch: true };
const servers = [];

async function serve(port, ...extra) {
  const p = spawn('python3', [path.join(ROOT, 'tools/web/dev.py'), '--quiet', '--port', port, ...extra], { stdio: 'ignore' });
  servers.push(p);
  const url = `http://127.0.0.1:${port}/`;
  for (let i = 0; i < 120; i++) { try { if ((await fetch(url)).ok) break; } catch {} await zz(250); }
  return { url, dev: c => fetch(url + 'dev?' + c.replace(/ /g, '+')) };
}

(async () => {
  const [a, b, c] = await Promise.all([serve(8093), serve(8094), serve(8095, '--code', '1234')]);
  const br = await pp.launch({ headless: true, executablePath: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
  const open = async (url, vp) => { const p = await (await br.createBrowserContext()).newPage(); await p.setViewport(vp); await p.goto(url); await zz(900); return p; };
  const shown = (p, id) => p.waitForFunction(i => { const e = document.getElementById(i); return e && !e.hidden; }, { timeout: 5000 }, id);
  // Varias pantallas de móvil en una sola imagen
  const strip = async (name, shots) => {
    const p = await br.newPage();
    await p.setViewport({ width: shots.length * 310 + 20, height: 620, deviceScaleFactor: 2 });
    await p.setContent(`<body style="margin:0;display:flex;gap:20px;padding:10px 20px;background:transparent">${shots.map(s => `<img src="data:image/png;base64,${s}" style="width:290px;height:580px;border-radius:26px;border:5px solid #6b6b7b;box-sizing:border-box">`).join('')}</body>`);
    await zz(300);
    await p.screenshot({ path: path.join(OUT, name + '.png'), omitBackground: true });
    await p.close();
  };
  const snap = p => p.screenshot({ encoding: 'base64' });

  // Mirar
  await a.dev('new 2 10 Ana Luis');
  for (const u of 'e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 e1g1 g8f6 d2d3 d7d6 c1g5 c8g4 c2c3 h7h6 g5f6 d8f6 b1d2 g4f3'.split(' ')) await a.dev('m ' + u);
  await a.dev('clock 512000 487000 1');
  await c.dev('new 2 10 Ana Luis');
  const [desk, phone, code] = [await open(a.url, DESK), await open(a.url, PHONE), await open(c.url, PHONE)];
  await shown(code, 'gate');
  await desk.screenshot({ path: path.join(OUT, 'web.png') });
  const watching = await snap(phone);
  await phone.click('.nav button:nth-child(2)'); await zz(500);
  await shown(phone, 'live');
  await strip('web_movil', [await snap(code), watching, await snap(phone)]);

  // Jugar: la misma partida por un móvil y, después, por un ordenador
  const moves = [['e2e4', 'e7e5'], ['g1f3', 'b8c6'], ['f1c4', 'f8c5'], ['e1g1', 'g8f6'], ['d2d3', 'd7d6'], ['c2c3']];
  for (const vp of [PHONE, DESK]) {
    await b.dev('close'); await b.dev('open w 10 Ana');
    const p = await open(b.url, vp), s = [];
    await shown(p, 'lobby');
    await p.type('#name', 'Luis'); await zz(200); s.push(await snap(p));
    await p.click('#enter'); await zz(600); s.push(await snap(p));
    await b.dev('yes'); await zz(600);
    for (const [h, g] of moves) { await b.dev('hm ' + h); await zz(300); if (g) { await p.evaluate(u => play(u), g); await zz(300); } }
    await b.dev('clock 512000 487000 1'); await zz(300);
    await p.evaluate(() => pick(sq('c8'))); await zz(500);
    if (vp === DESK) await p.screenshot({ path: path.join(OUT, 'web_play.png') });
    else { s.push(await snap(p)); await strip('web_play_movil', s); }
  }
  await br.close();
})().then(() => 0, e => { console.error(e); return 1; }).then(r => { servers.forEach(p => p.kill()); process.exit(r); });
