// Headless test van het logboek in BKOS Online connect (app/index.html) met een nagebootste boot en Google Drive.
// Gebruik: cd app && python3 -m http.server 8813 --bind 127.0.0.1   (andere terminal)
//          PLAYWRIGHT=/pad/naar/node_modules/playwright-core CHROME=/pad/naar/chrome-headless-shell node tools/test_logboek/test.js
// Schrijft lijst.png / detail.png / form.png / start.png naar $UIT (standaard /tmp).
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright-core');
const fs = require('fs'), path = require('path');
const MOCK = fs.readFileSync(path.join(__dirname, 'mock_drive.js'), 'utf8');
const UIT = process.env.UIT || '/tmp';
const URL0 = process.env.URL || 'http://127.0.0.1:8813/index.html';
let fout = 0;
function ok(c, t){ console.log((c ? 'OK   ' : 'FOUT ') + t); if (!c) fout++; }
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME || undefined, args: ['--no-sandbox'] });
  const ctx = await browser.newContext({ viewport: { width: 400, height: 820 } });
  await ctx.route(/gstatic\.com|googleapis\.com|firebase/, r => r.fulfill({ status: 200, contentType: 'text/javascript', body: '' }));
  await ctx.addInitScript(MOCK);
  const page = await ctx.newPage();
  const fouten = []; page.on('pageerror', e => fouten.push(e.message)); page.on('console', m => { if (m.type() === 'error' && !/Failed to load resource/.test(m.text())) fouten.push('console: ' + m.text()); });
  await page.goto(URL0 + '#logboek');
  await page.waitForFunction(() => window.BKOS_LB && BKOS_LB._klaar);
  await page.evaluate(() => BKOS_LB._klaar);
  await page.waitForTimeout(800);
  ok(await page.isVisible('#bkosLogboek'), 'logboek opent via #logboek');
  ok(await page.evaluate(() => Object.values(__drive.files).some(f => f.name === 'BKOS Logboek')), 'map BKOS Logboek aangemaakt in Drive');
  ok(await page.evaluate(() => Object.values(__drive.files).some(f => f.name === 'logboek.json')), 'logboek.json aangemaakt');

  // Boot: auth_ok eigenaar → tocht_get
  await page.evaluate(() => { window.__sock = { readyState: 1, sent: [], send(m){ this.sent.push(m); } }; BKOS_LB.bericht('{"t":"auth_ok","niveau":4}', __sock); });
  await page.waitForTimeout(1800);
  ok(await page.evaluate(() => __sock.sent.includes('{"t":"tocht_get"}')), 'na auth_ok (eigenaar) vraagt de app tocht_get');
  await page.evaluate(() => { var s2 = { readyState: 1, sent: [], send(m){ this.sent.push(m); } }; BKOS_LB.bericht('{"t":"auth_ok","niveau":2}', s2); window.__s2 = s2; });
  await page.waitForTimeout(1700);
  ok(await page.evaluate(() => __s2.sent.length === 0), 'geen tocht_get bij lager niveau');

  const v = 1765270800; // 9 dec 2025 10:00 UTC
  const tochten = { t: 'tochten', haven: { ssid: 'Haven-Terschelling', plaats: 'West-Terschelling', open: 0, in: 1 }, motor_s: 0, prive: ['iPhone Brendan'],
    l: [ { id: 2, v: v, a: v + 4 * 3600 + 1800, mm: 45, vs: 'Jachthaven Harlingen', vp: 'Harlingen', ns: 'Haven-Terschelling', np: 'West-Terschelling', vo: 0, no: 1 },
         { id: 1, v: v - 86400 * 3, a: v - 86400 * 3 + 3600, mm: 0, vs: 'Jachthaven Harlingen', vp: 'Harlingen', ns: 'Gast Vlieland', np: 'Vlieland', vo: 0, no: 0 } ],
    ev: [ { t: v + 4 * 3600 + 1800, s: 3, ssid: 'Haven-Terschelling', p: 'West-Terschelling' }, { t: v + 3600, s: 8, ssid: 'Gast Vlieland', p: 'Vlieland' },
          { t: v, s: 2, ssid: 'Jachthaven Harlingen', p: 'Harlingen' } ] };
  await page.evaluate(t => BKOS_LB.bericht(JSON.stringify(t), __sock), tochten);
  await page.waitForTimeout(1200);
  const n1 = await page.evaluate(() => Object.keys(BKOS_LB._lb().tochten).length);
  ok(n1 === 2, 'twee tochten van de boot in het logboek (' + n1 + ')');
  ok(await page.evaluate(() => { var t = Object.values(BKOS_LB._lb().tochten).find(x => x.motor_min === 45); return t && t.tussen.length === 1 && t.tussen[0].plaats === 'Vlieland'; }), 'tussenstop Vlieland bij tocht Harlingen → Terschelling');
  await page.evaluate(t => BKOS_LB.bericht(JSON.stringify(t), __sock), tochten);   // nogmaals: geen dubbele
  await page.waitForTimeout(500);
  ok(await page.evaluate(() => Object.keys(BKOS_LB._lb().tochten).length === 2), 'zelfde tochten nogmaals = geen dubbele');
  const remote1 = await page.evaluate(() => JSON.parse(Object.values(__drive.files).find(f => f.name === 'logboek.json').data));
  ok(Object.keys(remote1.tochten).length === 2 && Object.keys(remote1.gebeurtenissen).length === 3, 'Drive-bestand bevat 2 tochten en 3 gebeurtenissen');
  await page.screenshot({ path: path.join(UIT, 'lijst.png') });

  // push tocht_nieuw
  await page.evaluate(v => BKOS_LB.bericht(JSON.stringify({ t: 'tocht_nieuw', r: { id: 3, v: v + 86400, a: v + 86400 + 7200, mm: 80, vs: 'Haven-Terschelling', vp: 'West-Terschelling', ns: 'Jachthaven Harlingen', np: 'Harlingen' } }), __sock), v);
  await page.waitForTimeout(800);
  ok(await page.evaluate(() => Object.keys(BKOS_LB._lb().tochten).length === 3), 'tocht_nieuw komt erbij');
  ok(await page.evaluate(() => __sock.sent.filter(m => m === '{"t":"tocht_get"}').length >= 2), 'na tocht_nieuw opnieuw tocht_get (gebeurtenissen)');

  // Detail + notitie + upload (20 MB → 3 stukken)
  const uid = await page.evaluate(() => Object.values(BKOS_LB._lb().tochten).find(x => x.motor_min === 45).uid);
  await page.evaluate(u => BKOS_LB.open(u), uid);
  await page.fill('#lbNotitie', 'Mooie tocht, windkracht 4 uit het zuidwesten.');
  await page.dispatchEvent('#lbNotitie', 'change');
  const groot = path.join(UIT, 'film.mp4'); fs.writeFileSync(groot, Buffer.alloc(20 * 1024 * 1024, 7));
  const foto = path.join(UIT, 'foto.png'); fs.copyFileSync(path.join(UIT, 'lijst.png'), foto);
  const inputs = await page.$$('#lbInhoud input[type=file]');
  await inputs[0].setInputFiles([groot, foto]);
  await page.waitForFunction(() => (BKOS_LB._lb().tochten[Object.keys(BKOS_LB._lb().tochten).find(k => BKOS_LB._lb().tochten[k].motor_min === 45)].media || []).length === 2, null, { timeout: 30000 });
  ok(true, 'film (20 MB) en foto geüpload');
  ok(await page.evaluate(() => __drive.stukken >= 4), 'film in stukken van 8 MB (resumable): ' + await page.evaluate(() => __drive.stukken) + ' PUT-aanvragen');
  ok(await page.evaluate(() => Object.values(__drive.files).some(f => f.name === 'film.mp4' && f.size === 20 * 1024 * 1024)), 'film compleet in Drive (20 MB)');
  ok(await page.evaluate(() => Object.values(__drive.files).filter(f => f.mimeType === 'application/vnd.google-apps.folder').length === 2), 'submap voor de tocht aangemaakt');
  await page.waitForTimeout(1500);
  const remote2 = await page.evaluate(() => JSON.parse(Object.values(__drive.files).find(f => f.name === 'logboek.json').data));
  ok(remote2.tochten[uid].notitie.indexOf('windkracht 4') > 0 && remote2.tochten[uid].media.length === 2, 'notitie + 2 media in Drive-logboek');
  await page.waitForTimeout(700);
  await page.screenshot({ path: path.join(UIT, 'detail.png'), fullPage: false });

  // Handmatig toevoegen
  await page.evaluate(() => BKOS_LB.nieuw());
  await page.fill('#lbFvh', 'Den Helder'); await page.fill('#lbFah', 'Texel'); await page.fill('#lbFt', 'Oudeschild'); await page.fill('#lbFm', '30');
  await page.screenshot({ path: path.join(UIT, 'form.png') });
  await page.evaluate(() => BKOS_LB.bewaarForm(true));
  await page.waitForTimeout(1200);
  ok(await page.evaluate(() => Object.values(BKOS_LB._lb().tochten).some(t => t.bron === 'hand' && t.naar.plaats === 'Texel' && t.motor_min === 30 && t.tussen[0].plaats === 'Oudeschild')), 'handmatige tocht Den Helder → Texel');
  // Bewerken van een boottocht: havens corrigeren
  await page.evaluate(u => { BKOS_LB.open(u); BKOS_LB.bewerk(); }, uid);
  await page.fill('#lbFah', 'Terschelling (West)');
  await page.evaluate(() => BKOS_LB.bewaarForm(false));
  await page.waitForTimeout(800);
  ok(await page.evaluate(u => { var t = BKOS_LB._lb().tochten[u]; return t.naar.plaats === 'Terschelling (West)' && t.aangepast; }, uid), 'aankomsthaven gecorrigeerd (aangepast)');
  // Een latere tochten-lijst van de boot overschrijft de correctie niet
  await page.evaluate(t => BKOS_LB.bericht(JSON.stringify(t), __sock), tochten);
  await page.waitForTimeout(500);
  ok(await page.evaluate(u => BKOS_LB._lb().tochten[u].naar.plaats === 'Terschelling (West)', uid), 'correctie blijft na nieuwe sync met de boot');

  // Ander apparaat wijzigt Drive → samenvoegen
  await page.evaluate(() => { var f = Object.values(__drive.files).find(f => f.name === 'logboek.json'); var d = JSON.parse(f.data);
    d.tochten['hander'] = { uid: 'hander', bron: 'hand', vertrek: 1700000000, aankomst: 1700003600, van: { plaats: 'Makkum' }, naar: { plaats: 'Stavoren' }, motor_min: 10, media: [], gewijzigd: Date.now() + 5000 };
    f.data = JSON.stringify(d); });
  await page.evaluate(() => BKOS_LB._sync());
  ok(await page.evaluate(() => !!BKOS_LB._lb().tochten.hander && Object.keys(BKOS_LB._lb().tochten).length === 5), 'tocht van ander apparaat samengevoegd (5 tochten)');

  // Offline: wijziging + upload in wachtrij, daarna weer online
  await page.evaluate(() => { __drive.offline = true; });
  await page.evaluate(u => { BKOS_LB.open(u); BKOS_LB.veld('notitie', 'offline geschreven'); }, uid);
  const klein = path.join(UIT, 'notities.txt'); fs.writeFileSync(klein, 'hallo');
  const inp2 = await page.$$('#lbInhoud input[type=file]'); await inp2[1].setInputFiles(klein);
  await page.waitForTimeout(1500);
  ok(await page.evaluate(() => BKOS_LB._uploads().some(u => /wachtrij/.test(u.fout))), 'upload zonder internet → wachtrij');
  await page.evaluate(() => { __drive.offline = false; });
  await page.evaluate(() => BKOS_LB._sync());
  await page.waitForFunction(u => (BKOS_LB._lb().tochten[u].media || []).length === 3, uid, { timeout: 15000 });
  await page.waitForTimeout(1500);
  const remote3 = await page.evaluate(() => JSON.parse(Object.values(__drive.files).find(f => f.name === 'logboek.json').data));
  ok(remote3.tochten[uid].notitie === 'offline geschreven', 'offline wijziging na herstel in Drive');
  ok(remote3.tochten[uid].media.length === 3, 'wachtrij-upload alsnog in Drive');

  // Herladen zonder internet: logboek uit IndexedDB
  await page.evaluate(() => localStorage.setItem('mock_offline', '1'));
  await page.reload(); await page.waitForFunction(() => window.BKOS_LB && BKOS_LB._klaar); await page.evaluate(() => BKOS_LB._klaar);
  await page.waitForTimeout(500);
  ok(await page.evaluate(() => Object.keys(BKOS_LB._lb().tochten).length === 5), 'na herladen zonder internet: 5 tochten uit de cache');
  ok(await page.evaluate(() => document.querySelectorAll('#lbInhoud .lbKaart').length === 5), 'lijst toont 5 tochten');
  await page.evaluate(() => localStorage.removeItem('mock_offline'));

  // Gewone app-start (startscherm) heeft de Logboek-knop en de nieuwe naam
  await page.goto(URL0); await page.waitForTimeout(600);
  ok(await page.isVisible('#bkosStart .lbStart'), 'Logboek-knop op het startscherm');
  ok((await page.textContent('#bkosStart h1')).includes('BKOS Online connect'), 'kop: BKOS Online connect');
  ok((await page.title()) === 'BKOS Online connect', 'titel: BKOS Online connect');
  await page.screenshot({ path: path.join(UIT, 'start.png') });
  ok(fouten.length === 0, 'geen JS-fouten' + (fouten.length ? ': ' + fouten.slice(0, 5).join(' | ') : ''));
  await browser.close();
  console.log(fout ? fout + ' FOUT(EN)' : 'ALLES OK');
  process.exit(fout ? 1 : 0);
})().catch(e => { console.error(e); process.exit(2); });
