import { DatabaseSync } from 'node:sqlite';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
// Lokale test (geen Cloudflare nodig): na een herstart aan boord blijft de oude, dode verbinding van de
// boordcomputer nog even bij de relay staan. De app moet dan bij de NIEUWE verbinding uitkomen, en een
// boordcomputer die helemaal weg is moet binnen ±2 min offline staan (Tijdkompas-taak 7mvg1ydc1n5y).
// Gebruik: node --experimental-sqlite herverbind_test.mjs   (optioneel: WORKER=/pad/naar/oude/worker.js)
const hier = path.dirname(fileURLToPath(import.meta.url));
const kopie = path.join(os.tmpdir(), 'bkos_relay_worker_herverbind_test.mjs');
fs.copyFileSync(process.env.WORKER || path.join(hier, '..', 'worker.js'), kopie);
globalThis.WebSocketRequestResponsePair = class { constructor(a, b) {} };
const db = new DatabaseSync(':memory:'); db.exec(fs.readFileSync(path.join(hier, '..', 'schema.sql'), 'utf8'));
const DB = { prepare(q) { const st = db.prepare(q); let a = []; const o = { bind(...x) { a = x; return o; }, async first() { return st.get(...a) || null; }, async run() { st.run(...a); return {}; }, async all() { return { results: st.all(...a) }; } }; return o; } };
const { Boot } = await import(pathToFileURL(kopie).href);
const BOOT = 'c'.repeat(32);
db.prepare("INSERT INTO boten (id, geheim_hash, naam, online) VALUES (?, 'h', 'TEST', 1)").run(BOOT);

const lijst = [], pings = new Map(), opslag = new Map(); let alarm = null;
const state = {
  setWebSocketAutoResponse() {},
  getWebSockets: (t) => lijst.filter(w => w.tags.includes(t)),
  getTags: (w) => w.tags,
  acceptWebSocket(w, t) { w.tags = t; lijst.push(w); },
  getWebSocketAutoResponseTimestamp: (w) => pings.has(w) ? new Date(pings.get(w)) : null,
  storage: { async get(k) { return opslag.get(k); }, async put(k, v) { opslag.set(k, v); }, async setAlarm(t) { alarm = t; } },
};
const b = new Boot(state, { DB });
function sok(tags, at) {
  const w = { tags, readyState: 1, ontvangen: [], _at: at,
    deserializeAttachment() { return this._at; }, serializeAttachment(a) { this._at = a; },
    send(m) { if (this.readyState !== 1) throw new Error('dicht'); this.ontvangen.push(m); }, close() { this.gesloten = true; } };
  lijst.push(w); return w;
}
let ok = 0, fout = 0; const ver = (naam, c, info) => { if (c) ok++; else { fout++; console.log('FOUT', naam, info ?? ''); } };
const nu = Date.now();

// 1. Oude verbinding: 5 min geleden voor het laatst gepingd (boordcomputer herstart zonder af te sluiten)
const oud = sok(['apparaat'], { boot: BOOT, sinds: nu - 3600000 }); pings.set(oud, nu - 300000);
// 2. Nieuwe verbinding na de herstart (staat achteraan in de lijst)
const nieuw = sok(['apparaat'], { boot: BOOT, sinds: nu - 5000 });
ver('nieuwe verbinding gekozen', b.apparaatWs() === nieuw);
// 3. App stuurt een opdracht: moet bij de nieuwe boordcomputer-verbinding aankomen
const app = sok(['app'], { c: 7, boot: BOOT, niveau: 'eigenaar', naam: 'x' });
await b.webSocketMessage(app, '{"t":"ping"}');
ver('opdracht bij nieuwe verbinding', nieuw.ontvangen.includes('m7|{"t":"ping"}'), JSON.stringify(nieuw.ontvangen));
ver('niet bij de dode', !oud.ontvangen.length, JSON.stringify(oud.ontvangen));
ver('app kreeg geen "offline"', !app.ontvangen.some(m => m.includes('offline')));
// 4. Oude verbinding wordt eindelijk gesloten: niet offline melden (er is een levende)
await b.webSocketClose(oud); lijst.splice(lijst.indexOf(oud), 1);
ver('blijft online na sluiten oude', db.prepare('SELECT online FROM boten WHERE id=?').get(BOOT).online === 1);
// 5. Verbinding die nog niet gepingd heeft maar net open is: levend
ver('verse verbinding levend', b.levend(nieuw));
// 6. Nieuwe verbinding valt stil (stroom weg): na 100 s zonder ping dood → app krijgt offline, alarm zet D1 op 0
nieuw._at.sinds = nu - 200000; pings.set(nieuw, nu - 150000);
await b.webSocketMessage(app, '{"t":"x"}');
ver('app hoort offline bij stille boot', app.ontvangen.some(m => m.includes('offline')), JSON.stringify(app.ontvangen));
opslag.set('boot', BOOT);
await b.alarm();
ver('alarm zet boot offline', db.prepare('SELECT online FROM boten WHERE id=?').get(BOOT).online === 0);
ver('dode verbinding opgeruimd', nieuw.gesloten === true);
// 7. Boordcomputer die regelmatig pingt blijft levend, alarm plant zich opnieuw in
const levend = sok(['apparaat'], { boot: BOOT, sinds: nu - 600000 }); pings.set(levend, Date.now() - 20000);
alarm = null; await b.alarm();
ver('levende boot: alarm opnieuw', alarm && alarm > Date.now(), alarm);
// 8. Versturen naar een verbinding die net dicht is mag geen fout geven
levend.readyState = 3;
let gooit = false; try { await b.webSocketMessage(app, '{"t":"y"}'); } catch { gooit = true; }
ver('geen fout bij dichte verbinding', !gooit);
console.log('geslaagd', ok, 'mislukt', fout);
process.exit(fout ? 1 : 0);
