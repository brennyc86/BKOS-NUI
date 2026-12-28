import { DatabaseSync } from 'node:sqlite';
import { generateKeyPairSync, createSign } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
// Lokale test van de spraakbediening (geen Cloudflare nodig): node --experimental-sqlite spraak_test.mjs
const hier = path.dirname(fileURLToPath(import.meta.url));
const kopie = path.join(os.tmpdir(), 'bkos_relay_worker_test.mjs');
fs.copyFileSync(path.join(hier, '..', 'worker.js'), kopie);
globalThis.WebSocketRequestResponsePair = class { constructor(a,b){} };
const { privateKey, publicKey } = generateKeyPairSync('rsa', { modulusLength: 2048 });
const jwk = { ...publicKey.export({ format: 'jwk' }), kid: 'test1', alg: 'RS256', use: 'sig' };
globalThis.fetch = async (u) => { if (String(u).includes('securetoken')) return new Response(JSON.stringify({ keys: [jwk] }), { headers: { 'cache-control': 'max-age=3600' } }); throw new Error('net ' + u); };
const b64u = (b) => Buffer.from(b).toString('base64url');
function token(sub, email) {
  const nu = Math.floor(Date.now() / 1000);
  const kop = b64u(JSON.stringify({ alg: 'RS256', kid: 'test1' })), inh = b64u(JSON.stringify({ aud: 'brennycc86-apps', iss: 'https://securetoken.google.com/brennycc86-apps', exp: nu + 3600, iat: nu, sub, email }));
  const s = createSign('RSA-SHA256'); s.update(kop + '.' + inh); return kop + '.' + inh + '.' + b64u(s.sign(privateKey));
}
const db = new DatabaseSync(':memory:'); db.exec(fs.readFileSync(path.join(hier, '..', 'schema.sql'), 'utf8'));
const DB = { prepare(q) { const st = db.prepare(q); let a = []; const o = { bind(...x) { a = x; return o; }, async first() { return st.get(...a) || null; }, async run() { st.run(...a); return {}; }, async all() { return { results: st.all(...a) }; } }; return o; } };
const { default: W, Boot } = await import(pathToFileURL(kopie).href);
const objs = {};
let firmwareSmarthomeAan = true;
const env = { DB, BOOT: { idFromName: (n) => n, get: (id) => objs[id] || (objs[id] = maakBoot(id)) } };
function maakBoot(id) {
  const ws = []; let b;
  const state = { setWebSocketAutoResponse() {}, getWebSockets: (t) => ws.filter(w => w.tags.includes(t)), getTags: (w) => w.tags, acceptWebSocket(w, t) { w.tags = t; ws.push(w); }, storage: { async get() {}, async put() {} } };
  b = new Boot(state, env);
  b._voegApparaatToe = (antwoordt = true) => { const w = { tags: ['apparaat'], deserializeAttachment: () => ({ boot: id }), send(m) { if (!antwoordt || m[0] !== 's') return; const i = m.indexOf('|'), n = m.slice(1, i), c = m.slice(i + 1); setTimeout(() => b.webSocketMessage(w, 's' + n + '|' + (firmwareSmarthomeAan ? 200 : 403) + '|' + (firmwareSmarthomeAan ? 'ok ' + c : 'Smarthome staat uit op de boordcomputer.')), 20); } }; ws.push(w); };
  return b;
}
const BOOT = 'a'.repeat(32), EIG = token('u1', 'eig@x'), GAST = token('u2', 'gast@x');
db.prepare("INSERT INTO boten (id, geheim_hash, naam) VALUES (?, 'h', 'TEST')").run(BOOT);
db.prepare("INSERT INTO leden (boot, uid, email, niveau) VALUES (?, 'u1', 'eig@x', 'eigenaar')").run(BOOT);
db.prepare("INSERT INTO leden (boot, uid, email, niveau) VALUES (?, 'u2', 'gast@x', 'gast')").run(BOOT);
const R = 'https://relay.test';
const vraag = async (pad, opt = {}) => { const r = await W.fetch(new Request(R + pad, opt), env); const t = await r.text(); return [r.status, t]; };
const post = (tok, body) => ({ method: 'POST', headers: { Authorization: 'Bearer ' + tok, 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
let ok = 0, fout = 0; const ver = (naam, cond, info) => { if (cond) ok++; else { fout++; console.log('FOUT', naam, info); } };
let [s, t] = await vraag('/spraakinstelling?boot=' + BOOT, { headers: { Authorization: 'Bearer ' + GAST } }); ver('gast geweigerd', s === 403, t);
[s, t] = await vraag('/spraakinstelling?boot=' + BOOT, { headers: { Authorization: 'Bearer ' + EIG } }); ver('status leeg', s === 200 && JSON.parse(t).aan === 0, t);
[s, t] = await vraag('/spraakinstelling', post(EIG, { boot: BOOT, nieuw: 1, aan: 1 })); const k1 = JSON.parse(t).nieuwe_sleutel; ver('nieuwe sleutel', /^bks_[0-9a-f]{40}$/.test(k1) && JSON.parse(t).aan === 1, t);
[s, t] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k1 } }); ver('boot offline', s === 503, s + t);
env.BOOT.get(BOOT)._voegApparaatToe();
[s, t] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k1 } }); ver('licht wit', s === 200 && t === 'ok licht-wit', s + t);
[s, t] = await vraag('/spraak?c=tv-aan&k=' + k1); ver('tv aan via k=', s === 200 && t === 'ok tv-aan', s + t);
[s, t] = await vraag('/spraak?zin=' + encodeURIComponent('lampen salon rood'), { headers: { Authorization: 'Bearer ' + k1 } }); ver('zin via GET', s === 200 && t === 'ok lampen salon rood', s + t);
[s, t] = await vraag('/spraak', { method: 'POST', headers: { Authorization: 'Bearer ' + k1, 'Content-Type': 'application/json' }, body: JSON.stringify({ zin: 'Lampen vóóronder aan' }) }); ver('zin via POST JSON (met accent)', s === 200 && t === 'ok Lampen vóóronder aan', s + t);
[s, t] = await vraag('/spraak', { method: 'POST', headers: { Authorization: 'Bearer ' + k1, 'Content-Type': 'text/plain' }, body: 'usb uit' }); ver('zin als platte tekst', s === 200 && t === 'ok usb uit', s + t);
[s, t] = await vraag('/spraak?zin=' + encodeURIComponent('tv|aan\n x'), { headers: { Authorization: 'Bearer ' + k1 } }); ver('| en regeleinde weg', s === 200 && t === 'ok tv aan x', s + t);
[s, t] = await vraag('/spraak?zin=' + 'a'.repeat(300), { headers: { Authorization: 'Bearer ' + k1 } }); ver('max 120 tekens', s === 200 && t === ('ok ' + 'a'.repeat(120)).slice(0, 120), s + t.length);   // antwoord zelf ook max 120
[s, t] = await vraag('/spraak?zin=%20', { headers: { Authorization: 'Bearer ' + k1 } }); ver('lege zin', s === 400, s + t);
[s, t] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer bks_' + '0'.repeat(40) } }); ver('foute sleutel', s === 401, s + t);
firmwareSmarthomeAan = false;
[s, t] = await vraag('/spraak?c=licht-uit', { headers: { Authorization: 'Bearer ' + k1 } }); ver('firmware beslist', s === 403 && t.includes('boordcomputer'), s + t);
firmwareSmarthomeAan = true;
[s, t] = await vraag('/spraakinstelling', post(EIG, { boot: BOOT, aan: 0 }));
[s, t] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k1 } }); ver('uitzetknop', s === 403 && t.includes('uit'), s + t);
[s, t] = await vraag('/spraakinstelling', post(EIG, { boot: BOOT, aan: 1, nieuw: 1 })); const k2 = JSON.parse(t).nieuwe_sleutel;
[s, t] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k1 } }); ver('oude sleutel ingetrokken', s === 401, s + t);
[s, t] = await vraag('/spraak?c=licht-rood', { headers: { Authorization: 'Bearer ' + k2 } }); ver('nieuwe sleutel werkt', s === 200, s + t);
[s, t] = await vraag('/spraakinstelling', post(EIG, { boot: BOOT, intrekken: 1 }));
[s, t] = await vraag('/spraak?c=licht-rood', { headers: { Authorization: 'Bearer ' + k2 } }); ver('intrekken', s === 401, s + t);
// timeout: boot zonder antwoord (oude firmware)
const B2 = 'b'.repeat(32); db.prepare("INSERT INTO leden (boot, uid, email, niveau) VALUES (?, 'u1', 'eig@x', 'eigenaar')").run(B2);
[s, t] = await vraag('/spraakinstelling', post(EIG, { boot: B2, nieuw: 1, aan: 1 })); const k3 = JSON.parse(t).nieuwe_sleutel;
env.BOOT.get(B2)._voegApparaatToe(false);
const t0 = Date.now(); [s, t] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k3 } }); ver('oude firmware → 504', s === 504 && Date.now() - t0 >= 7900, s + t);
// rate limit
let laatste = 0; for (let i = 0; i < 25; i++) { [s] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k2 } }); }
[s, t] = await vraag('/spraakinstelling', post(EIG, { boot: BOOT, nieuw: 1 })); const k4 = JSON.parse(t).nieuwe_sleutel;
for (let i = 0; i < 25; i++) { [s] = await vraag('/spraak?c=licht-wit', { headers: { Authorization: 'Bearer ' + k4 } }); laatste = s; }
ver('max per minuut', laatste === 429, laatste);
console.log('geslaagd', ok, 'mislukt', fout);
process.exit(fout ? 1 : 0);
