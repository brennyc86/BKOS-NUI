// Browsertest: autolog + korte ritjes + telefoonpositie via Bluetooth + Polarsteps-import (zip) in app/index.html.
// Gebruik: cd app && python3 -m http.server 8813 --bind 127.0.0.1 ; python3 tools/test_polarsteps/maak_zip.py /tmp/ps.zip
//          PLAYWRIGHT=... CHROME=... ZIP=/tmp/ps.zip [ZIP2=voorbeeld.zip] node tools/test_polarsteps/browser.js
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright-core');
const fs = require('fs'), path = require('path');
const MOCK = fs.readFileSync(path.join(__dirname, '..', 'test_logboek', 'mock_drive.js'), 'utf8');
const UIT = process.env.UIT || '/tmp';
let fout = 0;
function ok(c, t){ console.log((c ? 'OK   ' : 'FOUT ') + t); if (!c) fout++; }
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME || undefined, args: ['--no-sandbox'] });
  const ctx = await browser.newContext({ viewport: { width: 400, height: 860 }, permissions: ['geolocation'], geolocation: { latitude: 53.17512, longitude: 5.41567, accuracy: 14 } });
  await ctx.route(/gstatic\.com|googleapis\.com|firebase/, r => r.fulfill({ status: 200, contentType: 'text/javascript', body: '' }));
  await ctx.addInitScript(MOCK);
  const page = await ctx.newPage();
  const fouten = []; page.on('pageerror', e => fouten.push(e.message));
  await page.goto((process.env.URL || 'http://127.0.0.1:8813/index.html') + '#logboek');
  await page.waitForFunction(() => window.BKOS_LB && BKOS_LB._klaar);
  await page.evaluate(() => BKOS_LB._klaar);
  ok(await page.evaluate(() => !!window.BKOS_PS && (window.BKOS_HAVENS || []).length > 40), 'Polarsteps-module en havenlijst geladen');

  // Bluetooth-socket als eigenaar: autolog_get + telefoonpositie
  await page.evaluate(() => { window.__ble = { readyState: 1, ble: true, sent: [], send(m){ this.sent.push(m); } }; BKOS_LB.bericht('{"t":"auth_ok","niveau":4}', __ble); });
  await page.waitForTimeout(5000);
  const sent = await page.evaluate(() => __ble.sent);
  ok(sent.includes('{"t":"autolog_get"}'), 'app vraagt autolog_get');
  const pos = sent.map(m => { try { return JSON.parse(m); } catch(e){ return {}; } }).find(m => m.t === 'lb_pos');
  ok(pos && pos.la === 5317512 && pos.lo === 541567 && pos.n === 14, 'telefoonpositie via Bluetooth verstuurd (' + JSON.stringify(pos) + ')');
  await page.evaluate(() => { window.__rel = { readyState: 1, sent: [], send(m){ this.sent.push(m); } }; BKOS_LB.bericht('{"t":"auth_ok","niveau":4}', __rel); });
  await page.waitForTimeout(5000);
  ok(await page.evaluate(() => !__rel.sent.some(m => m.indexOf('lb_pos') >= 0)), 'geen positie via internet (relay)');

  const v = 1765270800;
  await page.evaluate(v => BKOS_LB.bericht(JSON.stringify({ t: 'tochten', l: [
      { id: 2, v: v, a: v + 5 * 3600, mm: 60, vs: 'Jachthaven Harlingen', vp: 'Harlingen', ns: 'Haven-Terschelling', np: 'West-Terschelling' },
      { id: 1, v: v - 86400, a: v - 86400 + 2400, mm: 12, vs: 'Jachthaven Harlingen', vp: 'Harlingen', ns: 'Jachthaven Harlingen', np: 'Harlingen', k: 1 } ], ev: [] }), __rel), v);
  await page.evaluate(v => BKOS_LB.bericht(JSON.stringify({ t: 'autolog', w: [
      { b: v + 5 * 3600 + 300, d: 5400, s: 'Haven-Terschelling', m: 'a0b1c2d3e4f5', p: 'West-Terschelling', la: 5336210, lo: 521801, n: 14, q: 2, v: 0, nu: 1 },
      { b: v - 7200, d: 3600, s: 'Jachthaven Harlingen', m: '001122334455', p: 'Harlingen', la: 5317000, lo: 541000, n: 25000, q: 1, v: 0 },
      { b: 0, d: 60, s: 'zonder klok', m: '', p: '', la: 0, lo: 0, n: 0, q: 0, v: 0 } ],
      g: [ { t: v + 5 * 3600, la: 5336210, lo: 521801, n: 14, q: 2 } ] }), __rel), v);
  await page.waitForTimeout(800);
  ok(await page.evaluate(() => Object.keys(BKOS_LB._lb().autolog).length === 2), 'twee WiFi-sessies in het autolog (zonder klok overgeslagen)');
  ok(await page.evaluate(() => Object.keys(BKOS_LB._lb().posities).length === 1), 'positie bewaard');
  ok(await page.evaluate(() => document.querySelectorAll('#lbInhoud .lbKaart').length === 1), 'tochtenlijst toont alleen de echte tocht (ritje verborgen)');
  ok(await page.evaluate(() => /1 kort ritje/.test(document.getElementById('lbInhoud').textContent)), 'knop "1 kort ritje tonen"');
  await page.evaluate(() => BKOS_LB.ritjes());
  ok(await page.evaluate(() => document.querySelectorAll('#lbInhoud .lbKaart').length === 2 && !!document.querySelector('#lbInhoud .lbKaart.kort')), 'ritje zichtbaar na tonen (gedimd)');
  await page.evaluate(() => BKOS_LB.ritjes());
  await page.evaluate(() => BKOS_LB.tab('autolog'));
  const al = await page.evaluate(() => document.getElementById('lbInhoud').textContent);
  ok(/Haven-Terschelling/.test(al) && /± 14 m/.test(al) && /± 25 km/.test(al) && /telefoon/.test(al), 'autolog toont netwerk, nauwkeurigheid en bron');
  await page.screenshot({ path: path.join(UIT, 'ps_autolog.png') });
  await page.waitForTimeout(800);
  const remote = await page.evaluate(() => JSON.parse(Object.values(__drive.files).find(f => f.name === 'logboek.json').data));
  ok(Object.keys(remote.autolog || {}).length === 2, 'autolog ook in logboek.json op Drive');

  // Polarsteps
  await page.evaluate(() => BKOS_LB.tab('tochten'));
  await page.evaluate(() => BKOS_LB.ps());
  await page.screenshot({ path: path.join(UIT, 'ps_start.png') });
  await page.setInputFiles('#lbInhoud input[type=file]', process.env.ZIP);
  await page.waitForFunction(() => document.querySelectorAll('#lbInhoud .lbPsEt').length > 0, null, { timeout: 15000 }).catch(() => {});
  const nEt = await page.evaluate(() => document.querySelectorAll('#lbInhoud .lbPsEt').length);
  ok(nEt === 6, 'zip gelezen: 2 reizen, 6 etappes (' + nEt + ')');
  const reizen = await page.evaluate(() => [...document.querySelectorAll('#lbInhoud .lbPsReis b')].map(b => b.textContent));
  ok(reizen[0] === 'Wadden zomer 2025' && reizen[1] === 'Zomer 2024', 'beide reizen, nieuwste eerst (' + reizen.join(', ') + ')');
  const aan = await page.evaluate(() => [...document.querySelectorAll('#lbInhoud .lbPsEt input')].map(i => i.checked));
  ok(JSON.stringify(aan) === JSON.stringify([true, true, false, true, true, false]), 'vaaretappes voorgekozen, autorit niet (' + aan + ')');
  await page.screenshot({ path: path.join(UIT, 'ps_keuze.png'), fullPage: true });
  await page.evaluate(() => BKOS_LB.psAlles('24', 0));   // reis 2024 toch niet
  await page.evaluate(() => [...document.querySelectorAll('#lbInhoud button')].find(b => /toevoegen aan het logboek/.test(b.textContent)).click());
  await page.waitForTimeout(800);
  const ps = await page.evaluate(() => Object.values(BKOS_LB._lb().tochten).filter(t => t.bron === 'polarsteps'));
  ok(ps.length === 2, 'twee vaaretappes uit Polarsteps toegevoegd (' + ps.length + ')');
  ok(ps.every(t => t.track.length > 50 && t.track_bron === 'Polarsteps' && t.track_nauwk === null), 'met track, bron Polarsteps, nauwkeurigheid onbekend');
  const uid = ps.find(t => /Terschelling/.test(t.naar.plaats)).uid;
  await page.evaluate(u => { BKOS_LB.open(u); BKOS_LB.veld('notitie', 'Eigen verhaal'); }, uid);
  await page.waitForTimeout(300);
  ok(await page.evaluate(() => !!document.getElementById('lbSpoor') && /Uit Polarsteps/.test(document.getElementById('lbInhoud').textContent)), 'detail met track-tekening en Polarsteps-tekst');
  await page.screenshot({ path: path.join(UIT, 'ps_detail.png'), fullPage: true });
  // Opnieuw importeren: geen dubbele, eigen verhaal blijft
  await page.evaluate(() => BKOS_LB.ps());
  await page.setInputFiles('#lbInhoud input[type=file]', process.env.ZIP);
  await page.waitForFunction(() => document.querySelectorAll('#lbInhoud .lbPsEt').length > 0, null, { timeout: 15000 }).catch(() => {});
  ok(await page.evaluate(() => /al in het logboek/.test(document.getElementById('lbInhoud').textContent)), 'al geïmporteerde etappes gemarkeerd');
  await page.evaluate(() => BKOS_LB.psAlles('24', 0));
  await page.evaluate(() => [...document.querySelectorAll('#lbInhoud button')].find(b => /toevoegen aan het logboek/.test(b.textContent)).click());
  await page.waitForTimeout(500);
  ok(await page.evaluate(u => Object.values(BKOS_LB._lb().tochten).filter(t => t.bron === 'polarsteps').length === 2 && BKOS_LB._lb().tochten[u].notitie === 'Eigen verhaal', uid), 'herimport: geen dubbele, eigen verhaal blijft');
  if (process.env.ZIP2) {   // echt voorbeeldbestand uit een open-source project (formaatcontrole)
    await page.evaluate(() => { BKOS_LB.ps(); BKOS_LB.psOpnieuw(); });
    await page.setInputFiles('#lbInhoud input[type=file]', process.env.ZIP2);
    await page.waitForFunction(() => /Trip name|Geen etappes|Geen Polarsteps/.test(document.getElementById('lbInhoud').textContent), null, { timeout: 15000 }).catch(() => {});
    ok(await page.evaluate(() => /Trip name/.test(document.getElementById('lbInhoud').textContent)), 'voorbeeld-export (Agroqirax/polarsteps-to-gpx) gelezen');
  }
  ok(!fouten.length, 'geen JS-fouten' + (fouten.length ? ': ' + fouten.join(' | ') : ''));
  await browser.close();
  console.log(fout ? fout + ' fout(en)' : 'ALLES OK');
  process.exit(fout ? 1 : 0);
})();
