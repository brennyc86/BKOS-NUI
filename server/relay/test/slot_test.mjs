import { DatabaseSync } from 'node:sqlite';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
// Lokale test van de slot-route (geen Cloudflare nodig): node --experimental-sqlite slot_test.mjs
const hier = path.dirname(fileURLToPath(import.meta.url));
const kopie = path.join(os.tmpdir(), 'bkos_relay_worker_slot_test.mjs');
fs.copyFileSync(path.join(hier, '..', 'worker.js'), kopie);
globalThis.WebSocketRequestResponsePair = class { constructor(a, b) {} };
const db = new DatabaseSync(':memory:'); db.exec(fs.readFileSync(path.join(hier, '..', 'schema.sql'), 'utf8'));
const DB = { prepare(q) { const st = db.prepare(q); let a = []; const o = { bind(...x) { a = x; return o; }, async first() { return st.get(...a) || null; }, async run() { st.run(...a); return {}; }, async all() { return { results: st.all(...a) }; } }; return o; } };
const { default: W, Boot } = await import(pathToFileURL(kopie).href);
const objs = {};
const env = { DB, BOOT: { idFromName: (n) => n, get: (id) => objs[id] || (objs[id] = maakBoot(id)) } };
const ontvangen = [];
function maakBoot(id) {
  const ws = []; let b;
  const state = { setWebSocketAutoResponse() {}, getWebSockets: (t) => ws.filter(w => w.tags.includes(t)), getTags: (w) => w.tags, acceptWebSocket(w, t) { w.tags = t; ws.push(w); }, storage: { async get() {}, async put() {} } };
  b = new Boot(state, env);
  // nagebootste firmware: code 123987 mag, de rest niet
  b._voegApparaatToe = (antwoordt = true) => { const w = { tags: ['apparaat'], deserializeAttachment: () => ({ boot: id }), send(m) {
    if (m[0] !== 'l') return; ontvangen.push(m); if (!antwoordt) return;
    const [n, pin, nr, actie] = m.slice(1).split('|');
    const ant = pin === '123987' ? '200|{"t":"sloten","s":[{"nr":1,"naam":"Deur","d":' + (actie === 'd' ? 1 : 0) + '}]}' : '403|{"t":"slot_code_fout","sec":0}';
    setTimeout(() => b.webSocketMessage(w, 'l' + n + '|' + ant), 10); } }; ws.push(w); };
  return b;
}
const BOOT = 'a'.repeat(32);
db.prepare("INSERT INTO boten (id, geheim_hash, naam) VALUES (?, 'h', 'TEST')").run(BOOT);
const R = 'https://relay.test';
const vraag = async (pad, opt = {}, ip = '1.1.1.1') => { const h = new Headers(opt.headers || {}); h.set('cf-connecting-ip', ip); const r = await W.fetch(new Request(R + pad, { ...opt, headers: h }), env); const t = await r.text(); return [r.status, t]; };
const post = (b, ip) => vraag('/slot', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(b) }, ip);
let ok = 0, fout = 0; const ver = (naam, cond, info) => { if (cond) ok++; else { fout++; console.log('FOUT', naam, info); } };
let [s, t] = await vraag('/slot?boot=' + BOOT); ver('gastenpagina', s === 200 && t.includes('<html') && t.includes('slotcode'), s);
[s, t] = await post({ boot: BOOT, pin: '123987', nr: 1, actie: 'o' }); ver('boot offline', s === 503, s + t);
env.BOOT.get(BOOT)._voegApparaatToe();
[s, t] = await post({ boot: BOOT, pin: '123987', nr: 1, actie: 'o' }); ver('open', s === 200 && JSON.parse(t).s[0].d === 0, s + t);
ver('frame naar boot', ontvangen.at(-1).endsWith('|123987|1|o'), ontvangen.at(-1));
[s, t] = await post({ boot: BOOT, pin: '123987', nr: 1, actie: 'd' }, '2.2.2.2'); ver('dicht', s === 200 && JSON.parse(t).s[0].d === 1, s + t);
[s, t] = await post({ boot: BOOT, pin: '123987', nr: 99, actie: 'x|y' }, '2.2.2.2'); ver('nr en actie begrensd', s === 200 && ontvangen.at(-1).endsWith('|123987|32|q'), ontvangen.at(-1));
[s, t] = await post({ boot: BOOT, pin: '123987', nr: 24, actie: 'd' }, '6.6.6.6'); ver('deur 24 doorgegeven', s === 200 && ontvangen.at(-1).endsWith('|123987|24|d'), ontvangen.at(-1));
[s, t] = await post({ boot: BOOT, pin: '000001', nr: 1, actie: 'o' }, '3.3.3.3'); ver('foute code (boot beslist)', s === 403 && JSON.parse(t).t === 'slot_code_fout', s + t);
const voor = ontvangen.length;
[s, t] = await post({ boot: BOOT, pin: '12|45', nr: 1, actie: 'o' }, '3.3.3.3'); ver('geen 6 cijfers: niet doorgestuurd', s === 403 && ontvangen.length === voor, s + t);
[s, t] = await post({ boot: 'b'.repeat(32), pin: '123987', nr: 1, actie: 'o' }, '3.3.3.3'); ver('onbekende boot', s === 404, s + t);
[s, t] = await post({ boot: 'xyz', pin: '123987' }, '3.3.3.3'); ver('ongeldige boot', s === 400, s + t);
[s, t] = await vraag('/slot', { method: 'POST', body: 'geen json' }, '3.3.3.3'); ver('geen json', s === 400, s + t);
// rem per IP
let laatste = 0; for (let i = 0; i < 12; i++) { [laatste] = await post({ boot: BOOT, pin: '000002', nr: 1, actie: 'o' }, '4.4.4.4'); }
ver('rem per IP', laatste === 429, laatste);
[s] = await post({ boot: BOOT, pin: '123987', nr: 1, actie: 'q' }, '5.5.5.5'); ver('ander IP werkt nog', s === 200, s);
// oude firmware: geen antwoord → 504
const B2 = 'c'.repeat(32); db.prepare("INSERT INTO boten (id, geheim_hash, naam) VALUES (?, 'h', 'OUD')").run(B2);
env.BOOT.get(B2)._voegApparaatToe(false);
[s, t] = await post({ boot: B2, pin: '123987', nr: 1, actie: 'o' }, '6.6.6.6'); ver('oude firmware → 504', s === 504, s + t);
console.log('geslaagd', ok, 'mislukt', fout);
process.exit(fout ? 1 : 0);
