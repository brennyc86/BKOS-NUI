#!/usr/bin/env python3
"""Genereert de BKOS-demo: de echte schermen van de boordcomputer (webapp_scherm.js, pixel voor pixel) naast een boot
van binnen en buiten die meedoet met wat je op het scherm aanzet. Geen verbinding met een boordcomputer: alles wordt
nagespeeld — hoofdscherm, huispaneel (HAVEN), IO, meteo met getij, Victron, info en de configuratie-tegels.

Schrijft app/demo.html en (als de repo er staat) startpagina/bkos/demo/index.html — voor brendan.koster.cc (iframe,
?embed=1 zonder eigen kop; ?lang=en voor Engels).
Opnieuw draaien na wijzigingen in webapp_scherm.js:   python3 tools/maak_demo.py
"""
import pathlib

root = pathlib.Path(__file__).resolve().parent.parent
sdata = (root / "BKOS_NUI" / "webapp_scherm_data.js").read_text(encoding="utf-8")
sjs = (root / "BKOS_NUI" / "webapp_scherm.js").read_text(encoding="utf-8")

HTML = r"""<!doctype html>
<html lang="nl"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BKOS demo — de boordcomputer om uit te proberen</title>
<meta name="description" content="Probeer de boordcomputer uit: vaarmodus, verlichting, huispaneel, IO, weer en getij — en zie wat er aan boord gebeurt.">
<style>
:root{color-scheme:dark;--bg:#07101f;--kaart:#0e1b30;--rand:#1e3354;--tekst:#e8eef7;--meta:#9fb2cc;--acc:#ffc048}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--tekst);font:15px/1.45 system-ui,-apple-system,"Segoe UI",sans-serif}
.wrap{max-width:1400px;margin:0 auto;padding:14px}
.kop{display:flex;flex-wrap:wrap;align-items:baseline;gap:6px 14px;margin-bottom:10px}
.kop h1{font-size:20px;margin:0}.kop p{margin:0;color:var(--meta)}
.raster{display:grid;grid-template-columns:minmax(0,1.15fr) minmax(0,1fr);gap:14px;align-items:start}
@media (max-width:900px){.raster{grid-template-columns:1fr}}
.paneel{background:var(--kaart);border:1px solid var(--rand);border-radius:12px;padding:10px}
canvas{display:block;width:100%;height:auto;image-rendering:pixelated;border-radius:6px;cursor:pointer;touch-action:manipulation}
svg{display:block;width:100%;height:auto;border-radius:8px}
#zonmaan{cursor:pointer}
.balk{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:10px}
.knop{appearance:none;border:1px solid var(--rand);background:#132542;color:var(--tekst);border-radius:999px;padding:7px 14px;font:inherit;cursor:pointer;text-decoration:none}
.knop.prim{background:var(--acc);color:#1b1405;border-color:var(--acc);font-weight:700}
.knop[aria-pressed="true"]{border-color:var(--acc);color:var(--acc)}
.knop:focus-visible{outline:2px solid var(--acc);outline-offset:2px}
.keuze{display:flex;flex-wrap:wrap;gap:6px;align-items:center;margin-top:10px;font-size:14px;color:var(--meta)}
.keuze .knop{padding:5px 11px;font-size:13px}
.log{min-height:1.4em;color:var(--meta);font-size:14px;margin-top:8px}
.uitleg{color:var(--meta);font-size:14px;margin:8px 0 0}
.uitleg b{color:var(--tekst)}
@media (prefers-reduced-motion:reduce){.anim{animation:none!important}}
@keyframes druppel{0%{transform:translateY(0);opacity:1}100%{transform:translateY(16px);opacity:0}}
@keyframes bel{0%{transform:translate(0,0);opacity:.9}100%{transform:translate(-26px,-6px);opacity:0}}
@keyframes stoom{0%{transform:translateY(0);opacity:.7}100%{transform:translateY(-14px);opacity:0}}
@keyframes laad{0%,100%{opacity:.35}50%{opacity:1}}
</style></head><body>
<div class="wrap">
  <div class="kop"><h1 data-t="titel">De boordcomputer om uit te proberen</h1><p data-t="sub">Tik op het scherm: vaarmodus, verlichting, huispaneel, IO, weer en getij. Op de tekening zie je wat er aan boord gebeurt.</p></div>
  <div class="raster">
    <div class="paneel"><canvas id="bkos" width="800" height="480" aria-label="Scherm van de boordcomputer (demo)"></canvas>
      <div class="log" id="log" aria-live="polite"></div></div>
    <div class="paneel">
      <svg id="boot" viewBox="0 0 600 360" role="img" aria-label="De boot, van buiten en van binnen"></svg>
      <div class="keuze" role="group" aria-labelledby="zlab"><span id="zlab" data-t="zlab">Lichten bij zeilen:</span>
        <button type="button" class="knop" data-zeil="driekleur" aria-pressed="true" data-t="z3">Driekleurenlicht in de top</button>
        <button type="button" class="knop" data-zeil="boord" aria-pressed="false" data-t="zb">Boordlichten + heklicht</button></div>
      <div class="balk">
        <button type="button" class="knop" id="dagnacht" aria-pressed="false"></button>
        <a class="knop prim" href="https://brennyc86.github.io/bkos/" target="_blank" rel="noopener" data-t="brug">BKOS Brug openen</a>
        <a class="knop" href="https://brendan.koster.cc/boordcomputer/" target="_top" data-t="meer">Meer over de boordcomputer</a>
      </div>
      <p class="uitleg" data-t="uitleg">Dit is een nagespeelde boordcomputer: dezelfde schermen als aan boord, maar zonder echte boot eraan. <b>Tik op de zon of de maan</b> om het dag of nacht te maken; de klok springt mee. Met de verlichting op <b>AUTO</b> gaan de lichten pas aan als het donker is. Onderin het scherm open je de andere schermen, zoals het huispaneel, IO en het weer.</p>
    </div>
  </div>
</div>
<script>
/*__BKS__*/
</script>
<script>
(function () {
  'use strict';
  var EN = /(^|[?&])lang=en\b/.test(location.search);
  var T = EN ? { titel: 'Try the onboard computer', sub: 'Tap the screen: sailing mode, lights, house panel, IO, weather and tides. The drawing shows what happens on board.',
    nacht: 'Make it night', dag: 'Make it day', brug: 'Open BKOS Brug', meer: 'More about the onboard computer', zlab: 'Lights when sailing:', z3: 'Tricolour at the masthead', zb: 'Sidelights + stern light',
    uitleg: 'This is a simulated onboard computer: the same screens as on board, but without a real boat attached. <b>Tap the sun or the moon</b> to make it day or night; the clock jumps along. With the lights on <b>AUTO</b> they only switch on when it gets dark. The bar at the bottom of the screen opens the other screens, such as the house panel, IO and the weather.',
    cfg: 'Settings are made on the onboard computer itself (or in BKOS Brug when signed in).', stroom: 'The current map is calculated by the onboard computer itself; not available in the demo.', ber: 'Messages to the owner are sent from the real onboard computer.', geen: 'Not available in the demo.' }
  : { nacht: 'Maak het nacht', dag: 'Maak het dag', cfg: 'Instellen doe je op de boordcomputer zelf (of in BKOS Brug als je bent ingelogd).', stroom: 'De stromingskaart rekent de boordcomputer zelf uit; in de demo niet beschikbaar.', ber: 'Berichten aan de eigenaar gaan via de echte boordcomputer.', geen: 'In de demo niet beschikbaar.' };
  if (/(^|[?&])embed=1\b/.test(location.search)) { document.querySelector('.kop').style.display = 'none'; var mm = document.querySelector('[data-t="meer"]'); if (mm) mm.style.display = 'none'; }
  if (EN) { document.documentElement.lang = 'en'; document.querySelectorAll('[data-t]').forEach(function (e) { var k = e.dataset.t; if (T[k]) e.innerHTML = T[k]; }); }
  var MODI = EN ? ['HARBOUR', 'SAILING', 'MOTOR', 'ANCHOR'] : ['HAVEN', 'ZEILEN', 'MOTOR', 'ANKER'];
  var LICHT = EN ? ['OFF', 'ON', 'AUTO'] : ['UIT', 'AAN', 'AUTO'];
  var SC = { MAIN: 0, IO: 1, METEO: 2, CONFIG: 3, INFO: 5, VICTRON: 11, BERICHT: 16, HAVEN: 20 };
  var FOTO = /\/demo\/?$/.test(location.pathname) || /\/demo\/index\.html$/.test(location.pathname) ? '../fotos/1.jpg' : 'fotos/1.jpg';

  // ── zon (Vlieland), om dag en nacht net als aan boord uit de klok te halen ──
  var LAT = 53.3, LON = 5.07, RAD = Math.PI / 180;
  function zon(d) {
    var J = Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate()) / 864e5 + 2440587.5, n = Math.round(J - 2451545 + 0.0008), Js = n - LON / 360;
    var M = (357.5291 + 0.98560028 * Js) % 360, C = 1.9148 * Math.sin(M * RAD) + 0.02 * Math.sin(2 * M * RAD) + 0.0003 * Math.sin(3 * M * RAD);
    var L = (M + C + 180 + 102.9372) % 360, Jt = 2451545 + Js + 0.0053 * Math.sin(M * RAD) - 0.0069 * Math.sin(2 * L * RAD);
    var dec = Math.asin(Math.sin(L * RAD) * Math.sin(23.44 * RAD));
    var w = Math.acos((Math.sin(-0.83 * RAD) - Math.sin(LAT * RAD) * Math.sin(dec)) / (Math.cos(LAT * RAD) * Math.cos(dec))) / RAD;
    var dt = function (j) { return new Date((j - 2440587.5) * 864e5); };
    return { op: dt(Jt - w / 360), onder: dt(Jt + w / 360) };
  }
  function isNacht(t) { var z = zon(t); return t < z.op || t > z.onder; }
  var hhmm = function (t) { return ('0' + t.getHours()).slice(-2) + ':' + ('0' + t.getMinutes()).slice(-2); };

  // ── nagespeelde boordcomputer ──
  var st = { modus: 0, licht: 2, im: 3, zeil: 'driekleur', offset: 0, scherm: SC.MAIN, station: 0,
    paneel: [{ naam: 'USB', lb: 'USB', ic: 7, staat: 2 }, { naam: '230V', lb: '230V', ic: 8, staat: 0 }, { naam: 'TV', lb: 'TV', ic: 9, staat: 0 },
             { naam: 'WATER', lb: 'WATER', ic: 10, staat: 0 }, { naam: 'E_DEK', lb: 'DEK', ic: 11, staat: 0 }],
    lampen: [{ nr: 1, naam: 'SALON', aan: true }, { nr: 2, naam: 'KOMBUIS', aan: false }, { nr: 3, naam: 'VOORPIEK', aan: false }],
    bilge: 0, koelkast: 1 };
  var STATIONS = ['Vlieland haven', 'Terschelling West', 'Harlingen', 'Den Helder', 'Den Oever', 'IJmuiden', 'Hoek van Holland', 'Vlissingen'], KM = [0, 22, 30, 38, 47, 98, 150, 210];
  function nuT() { return new Date(Date.now() + st.offset); }
  function nacht() { return isNacht(nuT()); }
  var PAL = [[4,8,22],[10,20,44],[18,34,68],[28,50,96],[3,6,16],[3,6,16],[230,195,118],[155,128,72],[6,12,28],[36,52,82],[255,192,72]]
    .map(function (c) { return ((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | ((c[2] & 0xF8) >> 3); });
  function buitenAan() { return st.licht === 1 || (st.licht === 2 && nacht()); }
  function lantaarns() {   // [anker, stoom, driekleur, hek, navi] — 3 = aan
    if (!buitenAan()) return [0, 0, 0, 0, 0];
    if (st.modus === 1) return st.zeil === 'driekleur' ? [0, 0, 3, 0, 0] : [0, 0, 0, 3, 3];
    return [[0,0,0,0,0], null, [0,3,0,3,3], [3,0,0,0,0]][st.modus];
  }
  function interieur() {   // 'uit' | 'wit' | 'rood' — op AUTO wit, 's nachts varend rood
    if (st.im === 1) return 'wit'; if (st.im === 2) return 'rood'; if (st.im === 0) return 'uit';
    return nacht() && (st.modus === 1 || st.modus === 2) ? 'rood' : 'wit';
  }
  // getij: halfdaags (12u25), springtij/doodtij over 14,8 dagen, rond een vaste fase
  var M2 = 12.4206 * 36e5, SP = 14.765 * 864e5, BASIS = Date.UTC(2026, 11, 1, 3, 10);
  function getij(st0) {
    var t0 = nuT().getTime(), schuif = st0 * 18 * 6e4, k0 = Math.floor((t0 - BASIS - schuif) / (M2 / 2)) - 6, uit = [];
    for (var k = k0; k < k0 + 60; k++) {
      var t = BASIS + schuif + k * M2 / 2, hw = ((k % 2) + 2) % 2 === 0, amp = 1 + 0.25 * Math.cos(2 * Math.PI * (t - BASIS) / SP);
      var nap = Math.round(hw ? 95 * amp + 10 : -85 * amp - 5), d = new Date(t);
      uit.push([Math.round(t / 1000), hw ? 1 : 0, nap, nap + 165, d.getDay(), d.getDate(), d.getMonth() + 1, d.getHours(), d.getMinutes()]);
    }
    return uit;
  }
  function maan() {   // dagen sinds nieuwe maan + nautische naam (NM, EK, VM, LK + dagen)
    var dg = ((nuT() - Date.UTC(2000, 0, 6, 18, 14)) / 864e5) % 29.5306, q = Math.floor(dg / 7.38), n = ['NM', 'EK', 'VM', 'LK'][q % 4];
    return { d: dg, s: n + ' +' + Math.floor(dg - q * 7.38) };
  }
  function meteo() {
    var t = nuT(), z = zon(t), n = nacht(), wd = t.getDay(), frac = Math.max(0, Math.min(1, (t - z.op) / (z.onder - z.op)));
    var duur = Math.round((z.onder - z.op) / 6e4);
    return { t: 'meteo_scherm', geladen: 1, wifi: 1, stad: 'Vlieland', station: STATIONS[st.station], upd: hhmm(new Date(t - 9e5)), code: 2, dag: n ? 0 : 1, temp: n ? '5.8' : '7.5',
      oms: EN ? 'Partly cloudy' : 'Half bewolkt', wr: 'ZW', wdir: 225, bft: 4, bftmax: 6, ms: '6.8', zop: hhmm(z.op), zon: hhmm(z.onder), duur: Math.floor(duur / 60) + 'h' + ('0' + duur % 60).slice(-2) + 'm daglicht',
      frac: Number(frac.toFixed(3)), wday: wd, dagen: [[2, 8, 4, 'ZW', 4], [61, 9, 6, 'W', 5], [3, 7, 3, 'NW', 4], [1, 6, 1, 'N', 3], [0, 5, -1, 'O', 2], [2, 7, 2, 'ZO', 3], [63, 9, 5, 'Z', 5]] };
  }
  function meteoDag(d) {
    var t = new Date(nuT().getTime() + d * 864e5), z = zon(t), DN = EN ? ['Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday'] : ['Zondag','Maandag','Dinsdag','Woensdag','Donderdag','Vrijdag','Zaterdag'];
    var MN = ['jan','feb','mrt','apr','mei','jun','jul','aug','sep','okt','nov','dec'], m = meteo().dagen[d] || [2, 8, 4, 'ZW', 4], uur = [];
    for (var h = 0; h < 24; h++) { var c = Math.round(55 + 35 * Math.sin((h + d * 3) / 3)), r = Math.max(0, Math.round(25 * Math.sin((h + d * 5) / 4))); uur.push([c, r, Number((m[2] + (m[1] - m[2]) * Math.max(0, Math.sin((h - 6) / 24 * 2 * Math.PI))).toFixed(1)), r > 15 ? 61 : c > 70 ? 3 : 2]); }
    return { t: 'meteo_dag', d: d, label: DN[t.getDay()] + ' ' + t.getDate() + ' ' + MN[t.getMonth()], code: m[0], oms: EN ? 'Partly cloudy' : 'Half bewolkt', wr: m[3], bft: m[4], tmin: m[2], tmax: m[1], zop: hhmm(z.op), zon: hhmm(z.onder), uur: uur };
  }
  function ioFull() {
    var lt = lantaarns(), i = interieur(), p = st.paneel, a = function (b) { return b ? 1 : 0; };
    var n = ['**L_anker', '**L_stoom', '**L_3kl', '**L_navi', '**L_hek', '**IL_wit', '**IL_rood', 'USB', '230V', 'TV', 'WATER', '**E_dek', 'Bilgepomp', 'Koelkast', '**motor', '**walstroom'];
    var o = [a(lt[0]), a(lt[1]), a(lt[2]), a(lt[4]), a(lt[3]), a(i === 'wit'), a(i === 'rood'), a(p[0].staat), a(p[1].staat), a(p[2].staat), a(p[3].staat), a(p[4].staat), st.bilge, st.koelkast, 0, 0];
    var r = n.map(function (x) { return x === '**motor' || x === '**walstroom' ? 1 : 0; });
    var inn = n.map(function (x, k) { return x === '**motor' ? a(st.modus === 2) : x === '**walstroom' ? a(st.modus === 0) : o[k]; });   // uitgangen: terugkoppeling = aan
    return { t: 'io_full', cnt: n.length, o: o, i: inn, r: r, n: n, lbl: n.map(function (x, k) { return (k < 8 ? 'A' : 'B') + (k % 8 + 1); }) };
  }
  function info() {
    return { t: 'info_scherm', niv: 2, boot: [['Naam', 'DEMO', 0], ['Type', 'Zeilboot', 0], ['Lengte', '8.5', 1], ['Breedte', '2.9', 1], ['Diepgang', '1.4', 1], ['Hoogte', '12.5', 1]],
      eig: [['Naam', 'Demo'], ['Telefoon', '-'], ['Stad', 'Vlieland'], ['Adres', '-'], ['E-mail', '-']],
      sys: { naam: 'BKOS-NUI', l: [['', 'Standalone', 1], ['Versie:', 'demo', 1], ['Reset:', 'geen bekend', 5], ['BKOSS:', 'demo  OK', 2], ['WiFi:', 'verbonden', 2], ['IO:', '2 mod / 16 kn', 0], ['  m1:', 'SCHAKEL8 (8 kn)', 1], ['  m2:', 'LOGICA8 (8 kn)', 1]],
             r: [['', 'Geen netwerk actief', 5]] } };
  }
  function victron() {
    var n = nacht(), w = n ? 0 : 45 + (st.paneel[1].staat ? 0 : 0);
    return { t: 'victron', a: [{ n: 'SmartSolar 100/30', mac: 'd1:a2:00:de:00:01', ty: 'Zonneregelaar', st: n ? 'Uit' : 'Bulk', v: 12.8, w: w, y: 312, l: 4, k: 1, r: -61 },
                               { n: 'SmartShunt', mac: 'd1:a2:00:de:00:02', ty: 'Accumonitor', st: '', v: st.paneel[1].staat ? 12.62 : 12.78, w: -1, y: -1, l: 3, k: 1, r: -70 }], o: [], scan: 0 };
  }
  function getijVolgend() {
    var nu = nuT() / 1000, ex = getij(st.station).filter(function (e) { return e[0] > nu; }).slice(0, 2);
    return ex.map(function (e) { return (e[1] ? 'HW ' : 'LW ') + ('0' + e[7]).slice(-2) + ':' + ('0' + e[8]).slice(-2) + ' ' + (e[2] / 100).toFixed(2) + 'm'; });
  }
  var cv = document.getElementById('bkos'), logEl = document.getElementById('log');
  function stuurScherm() {
    var i = interieur(), n = nacht(), mn = maan(), vic = victron();
    BKS.zet({ t: 'ui', pal: PAL, tijd: hhmm(nuT()), wifi: 2, hot: 0, bel: 0, upd: 0, cat: 0, mod: 0, auto: 0, im: st.im, ik: i === 'rood' ? 1 : 0, iw: i === 'wit' ? 1 : 0, ir: i === 'rood' ? 1 : 0,
      lt: lantaarns(), nav: [{ l: EN ? 'HOUSE PANEL' : 'HUISPANEEL', s: SC.HAVEN }], hf: FOTO, mg: 1, mc: 2, md: n ? 0 : 1,
      w: { o: EN ? 'Partly cloudy' : 'Halfbewolkt', t: n ? '5.8' : '7.5', tm: '8', wr: 'ZW B4', ws: 'stoot B6', wm: '6.8m/s', nu: '1.20m', ri: 1, st: 'Vlieland', mn: mn.s, mf: mn.d / 29.53, gt: getijVolgend() },
      vic: { v: 1, a: ['12.8V', n ? '0W' : '45W', '312Wh'] } });
    BKS.zet({ t: 'state', m: st.modus, l: st.licht, h: 0 });
    BKS.zet({ t: 'info', boot: 'DEMO', ver: 'demo' });
    BKS.zet({ t: 'paneel', items: st.paneel });
    BKS.zet({ t: 'lampen', hoofdAanwezig: true, hoofdAan: i !== 'uit', kleur: i === 'rood' ? 1 : 0, overrule: st.im === 1 ? 0 : st.im === 2 ? 1 : -1, items: st.lampen });
    BKS.zet({ t: 'huispaneel', items: st.paneel.map(function (p) { return { naam: p.naam, lb: p.lb, ic: p.ic, staat: p.staat, licht: p.naam === 'E_DEK' }; }) });
    BKS.zet(ioFull()); BKS.zet(info()); BKS.zet(meteo()); BKS.zet(vic);
    BKS.zet({ t: 'meteo_getij', nu: Math.round(nuT() / 1000), station: STATIONS[st.station], latoff: -165, maand: Number(mn.d.toFixed(2)), maan: mn.s, wifi: 1, ext: getij(st.station) });
    BKS.teken(st.scherm, 'DEMO');
    tekenBoot();
    var b = document.getElementById('dagnacht'); b.setAttribute('aria-pressed', n); b.innerHTML = (n ? '☀️ ' : '🌙 ') + '<span>' + (n ? T.dag : T.nacht) + '</span>';
  }
  function meld(t) { logEl.textContent = '› ' + t; }
  function aanUit(b) { return b ? (EN ? ' on' : ' aan') : (EN ? ' off' : ' uit'); }
  function zetInterieur(im) { st.im = im; meld((EN ? 'Interior: ' : 'Interieur: ') + ['UIT', 'WIT', 'ROOD', 'AUTO'][im]); }
  function actie(a) {
    if (!a) return;
    if (a.gaNaar != null) {
      if (a.gaNaar === SC.BERICHT) { meld(T.ber); return; }
      if ([SC.MAIN, SC.IO, SC.METEO, SC.CONFIG, SC.INFO, SC.VICTRON, SC.HAVEN].indexOf(a.gaNaar) < 0) { meld(T.geen); return; }
      st.scherm = a.gaNaar; meld(''); stuurScherm(); return;
    }
    if (a.cfgSectie != null) { if (a.cfgSectie) meld(T.cfg); return; }
    var v = a.vraag;
    if (v) {
      if (v.t === 'meteo_dag') BKS.zet(meteoDag(v.d | 0));
      else if (v.t === 'getij_stations') BKS.zet({ t: 'getij_stations', sel: st.station, l: STATIONS.map(function (s, i) { return { i: i, n: s, km: KM[i] }; }) });
      else if (v.t === 'getij_station_zet') { st.station = v.i | 0; meld((EN ? 'Tide station: ' : 'Getijstation: ') + STATIONS[st.station]); }
      else if (v.t === 'meteo_stroom') meld(T.stroom);
      stuurScherm(); return;
    }
    var s = a.stuur; if (!s) return;
    if (s.t === 'set_modus') { st.modus = s.m; meld((EN ? 'Sailing mode: ' : 'Vaarmodus: ') + MODI[s.m]); }
    else if (s.t === 'set_licht') { st.licht = s.l; meld((EN ? 'Lights: ' : 'Verlichting: ') + LICHT[s.l] + (s.l === 2 && !nacht() ? (EN ? ' — on once it gets dark' : ' — gaat aan als het donker wordt') : '')); }
    else if (s.t === 'set_auto') meld(EN ? 'Automatic sailing mode: on the boat the computer then follows the engine and other inputs.' : 'Automatische vaarmodus: aan boord volgt de computer dan de motor en andere ingangen.');
    else if (s.t === 'paneel_toggle' || s.t === 'huispaneel_toggle') { var p = st.paneel[s.i]; if (p) { p.staat = p.staat === 2 ? 0 : 2; meld(p.lb + aanUit(p.staat)); } }
    else if (s.t === 'interieur_cyclus') zetInterieur((st.im + 1) % 4);
    else if (s.t === 'interieur_kleur') zetInterieur(s.rood ? 2 : 1);
    else if (s.t === 'interieur_toggle') zetInterieur(st.im === 0 ? 3 : 0);
    else if (s.t === 'lamp_toggle') { var l = st.lampen.filter(function (x) { return x.nr === s.nr; })[0]; if (l) { l.aan = !l.aan; meld(l.naam + aanUit(l.aan)); } }
    else if (s.t === 'lamp_alles') { st.lampen.forEach(function (x) { x.aan = !!s.aan; }); st.im = s.aan ? (st.im === 0 ? 3 : st.im) : 0; meld((EN ? 'All lights' : 'Alle lampen') + aanUit(s.aan)); }
    else if (s.t === 'io_toggle') {
      var nm = ioFull().n[s.i], dev = { 'USB': 0, '230V': 1, 'TV': 2, 'WATER': 3, '**E_dek': 4 }[nm];
      if (dev != null) { var q = st.paneel[dev]; q.staat = q.staat === 2 ? 0 : 2; meld(nm.replace('**', '') + aanUit(q.staat)); }
      else if (nm === 'Bilgepomp') { st.bilge = st.bilge ? 0 : 1; meld(nm + aanUit(st.bilge)); }
      else if (nm === 'Koelkast') { st.koelkast = st.koelkast ? 0 : 1; meld(nm + aanUit(st.koelkast)); }
      else if (nm === '**motor' || nm === '**walstroom') meld(EN ? 'This is an input: the computer reads it.' : 'Dit is een ingang: de computer leest hem uit.');
      else meld(EN ? 'This light follows the sailing mode and the lights setting.' : 'Dit licht volgt de vaarmodus en de verlichting.');
    }
    else return;
    stuurScherm();
  }
  BKS.init(cv, { actie: actie, opnieuw: stuurScherm });
  // dag ↔ nacht: klok 12 uur verder als het dan het andere is, anders naar het eerstvolgende moment dat het andere is (+ ruim een uur)
  function wissel() {
    var t = nuT(), wil = !isNacht(t), doel = new Date(t.getTime() + 12 * 36e5);
    if (isNacht(doel) !== wil) {
      for (var m = 15; m <= 36 * 60; m += 15) { var x = new Date(t.getTime() + m * 6e4); if (isNacht(x) === wil) { doel = new Date(x.getTime() + 75 * 6e4); if (isNacht(doel) !== wil) doel = x; break; } }
    }
    st.offset = doel.getTime() - Date.now();
    meld((wil ? (EN ? 'Night: ' : 'Nacht: ') : (EN ? 'Day: ' : 'Dag: ')) + hhmm(doel));
    stuurScherm();
  }
  document.getElementById('dagnacht').addEventListener('click', wissel);
  document.querySelectorAll('[data-zeil]').forEach(function (b) {
    b.addEventListener('click', function () { st.zeil = b.dataset.zeil; document.querySelectorAll('[data-zeil]').forEach(function (x) { x.setAttribute('aria-pressed', x === b); }); stuurScherm(); });
  });

  // ── de boot, van buiten en van binnen ──
  var svg = document.getElementById('boot');
  svg.addEventListener('click', function (e) { if (e.target.closest('#zonmaan')) wissel(); });
  svg.addEventListener('keydown', function (e) { if ((e.key === 'Enter' || e.key === ' ') && e.target.closest && e.target.closest('#zonmaan')) { e.preventDefault(); wissel(); } });
  function tekenBoot() {
    var lt = lantaarns(), i = interieur(), p = {}, n = nacht(); st.paneel.forEach(function (x) { p[x.lb] = x.staat === 2; });
    var lamp = {}; st.lampen.forEach(function (x) { lamp[x.naam] = x.aan; });
    var kl = i === 'rood' ? '#ff5a4a' : '#fff6d0', binnenAan = i !== 'uit';
    var licht = function (x, y, r, k) { return '<circle cx="' + x + '" cy="' + y + '" r="' + (r * 3.2) + '" fill="' + k + '" opacity=".28" filter="url(#gl)"/><circle cx="' + x + '" cy="' + y + '" r="' + r + '" fill="' + k + '"/>'; };
    var uitL = function (x, y, r) { return '<circle cx="' + x + '" cy="' + y + '" r="' + r + '" fill="#3a4658" stroke="#59687c" stroke-width="1"/>'; };
    var lucht = n ? '#0a1228' : '#7fb6e6', zee = n ? '#0b2238' : '#2f6f9e', romp = n ? '#c9d3df' : '#f3f6fa', lijn = '#1d2a3c';
    var o = '<defs><filter id="gl" x="-1" y="-1" width="3" height="3"><feGaussianBlur stdDeviation="6"/></filter><clipPath id="kajuit"><path d="M150 214 H430 L414 262 H170 Z"/></clipPath></defs>';
    o += '<rect width="600" height="360" fill="' + lucht + '"/>';
    if (n) for (var s = 0; s < 26; s++) o += '<circle cx="' + ((s * 97) % 600) + '" cy="' + ((s * 53) % 150 + 8) + '" r="' + (s % 3 ? 1 : 1.6) + '" fill="#fff" opacity=".8"/>';
    o += '<g id="zonmaan" role="button" tabindex="0" aria-label="' + (n ? (EN ? 'Make it day' : 'Maak het dag') : (EN ? 'Make it night' : 'Maak het nacht')) + '"><title>' + (EN ? 'Tap: day/night' : 'Tik: dag/nacht') + '</title>'
      + '<circle cx="520" cy="52" r="34" fill="transparent"/>' + (n ? '<circle cx="520" cy="52" r="20" fill="#e6ecf8"/><circle cx="530" cy="45" r="18" fill="' + lucht + '"/>' : '<circle cx="520" cy="52" r="22" fill="#ffe27a"/>') + '</g>';
    o += '<text x="14" y="26" fill="' + (n ? '#cfe0ff' : '#0b2238') + '" font-size="16" font-family="ui-monospace,monospace">' + hhmm(nuT()) + '</text>';
    if (st.modus === 0) o += '<rect x="0" y="250" width="70" height="110" fill="#5b6470"/><rect x="0" y="246" width="70" height="6" fill="#7b8592"/><rect x="40" y="232" width="12" height="16" rx="2" fill="#2b3340"/><rect x="36" y="228" width="20" height="6" rx="2" fill="#2b3340"/><path d="M50 236 Q90 250 124 236" stroke="#d9c39a" stroke-width="2.5" fill="none"/>';
    o += '<rect y="262" width="600" height="98" fill="' + zee + '"/><path d="M0 266 q15 -6 30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0" stroke="#ffffff" stroke-opacity=".35" fill="none"/>';
    if (st.modus === 3) o += '<path d="M470 246 L520 340" stroke="#9aa6b6" stroke-width="2" stroke-dasharray="4 3"/><g transform="translate(520 340)" stroke="#9aa6b6" stroke-width="2.5" fill="none"><path d="M0 -12 V8"/><path d="M-8 2 Q0 12 8 2"/></g>';
    if (st.modus === 2) for (var b = 0; b < 5; b++) o += '<circle class="anim" cx="' + (112 - b * 4) + '" cy="' + (270 + (b % 2) * 6) + '" r="' + (3 + b % 3) + '" fill="#fff" opacity=".7" style="animation:bel 1.2s ' + (b * .22) + 's infinite linear"/>';
    o += '<path d="M300 40 V214" stroke="' + lijn + '" stroke-width="4"/>';
    if (st.modus === 1) o += '<path d="M296 52 V206 L176 206 Z" fill="#fbfbf7" stroke="' + lijn + '" stroke-width="1.5"/><path d="M304 64 V204 L398 204 Z" fill="#fbfbf7" stroke="' + lijn + '" stroke-width="1.5"/>';
    else o += '<path d="M296 206 H186" stroke="' + lijn + '" stroke-width="5"/>';
    o += '<path d="M96 214 H498 Q480 262 430 268 H150 Q112 262 96 214 Z" fill="' + romp + '" stroke="' + lijn + '" stroke-width="2"/>';
    o += '<path d="M190 214 V184 Q192 176 202 176 H372 Q384 176 388 186 L396 214" fill="' + romp + '" stroke="' + lijn + '" stroke-width="2"/>';
    // kajuit van binnen: hoofdverlichting kleurt de ruimte, de losse lampgroepen geven elk een eigen lichtpunt
    o += '<path d="M150 214 H430 L414 262 H170 Z" fill="#1b2433" stroke="' + lijn + '" stroke-width="2"/>';
    o += '<g clip-path="url(#kajuit)">' + (binnenAan ? '<rect x="150" y="214" width="280" height="48" fill="' + kl + '" opacity="' + (i === 'rood' ? .3 : .38) + '"/>' : '') + '<rect x="150" y="256" width="280" height="6" fill="#6b4a2f"/>';
    var lampPunt = function (x, aan) { return aan ? licht(x, 220, 3.5, kl) : uitL(x, 220, 3); };
    o += lampPunt(290, binnenAan && lamp.SALON) + lampPunt(390, binnenAan && lamp.KOMBUIS) + lampPunt(190, binnenAan && lamp.VOORPIEK);
    o += '<rect x="180" y="226" width="40" height="24" rx="2" fill="#0a0f18" stroke="#56657a"/>' + (p.TV ? '<rect x="183" y="229" width="34" height="18" fill="#3a8ee6"/><path d="M188 243 l8 -8 l6 5 l6 -7 l7 10 z" fill="#bfe3ff"/>' : '');
    o += '<path d="M340 226 h12 v6" stroke="#b7c2d0" stroke-width="3" fill="none"/><rect x="334" y="246" width="34" height="8" rx="2" fill="#8d9aab"/>';
    if (p.WATER) for (var w = 0; w < 3; w++) o += '<circle class="anim" cx="352" cy="234" r="2" fill="#7cc8ff" style="animation:druppel .9s ' + (w * .3) + 's infinite linear"/>';
    o += '<rect x="246" y="236" width="12" height="20" rx="2" fill="#111" stroke="#56657a"/>' + (p.USB ? '<rect class="anim" x="249" y="240" width="6" height="10" fill="#3fd07c" style="animation:laad 1.4s infinite"/>' : '');
    o += '<path d="M392 254 V238 Q392 232 398 232 H410 Q416 232 416 238 V254 Z" fill="#c7cfda" stroke="#56657a"/><rect x="398" y="252" width="16" height="3" fill="' + (p['230V'] ? '#ff9b3d' : '#56657a') + '"/>';
    if (p['230V']) for (var k = 0; k < 3; k++) o += '<circle class="anim" cx="' + (400 + k * 5) + '" cy="228" r="3" fill="#fff" opacity=".7" style="animation:stoom 1.6s ' + (k * .4) + 's infinite"/>';
    o += '</g>';
    [230, 290, 350].forEach(function (x) { o += '<circle cx="' + x + '" cy="196" r="8" fill="' + (binnenAan ? kl : (n ? '#26344a' : '#9cc4e8')) + '" opacity="' + (binnenAan ? .9 : 1) + '" stroke="' + lijn + '" stroke-width="2"/>'; });
    // buitenlichten
    if (lt[2] === 3) o += licht(300, 38, 5, '#ffffff') + '<path d="M300 38 l-9 -6" stroke="#ff4a3d" stroke-width="3"/><path d="M300 38 l9 -6" stroke="#3fd07c" stroke-width="3"/>';
    else o += lt[0] === 3 ? licht(300, 38, 5, '#ffffff') : uitL(300, 38, 4);
    o += lt[1] === 3 ? licht(300, 120, 4.5, '#ffffff') : uitL(300, 120, 3.5);
    o += lt[4] === 3 ? licht(484, 222, 4, '#ff4a3d') + licht(470, 222, 4, '#3fd07c') : uitL(484, 222, 3) + uitL(470, 222, 3);
    o += lt[3] === 3 ? licht(102, 214, 4, '#ffffff') : uitL(102, 214, 3);
    if (p.DEK) o += '<path d="M300 150 L230 214 H370 Z" fill="#fff6d0" opacity="' + (n ? .35 : .18) + '"/>' + licht(300, 150, 3.5, '#fff6d0');
    else o += uitL(300, 150, 3);
    svg.innerHTML = o;
  }
  stuurScherm();
  setInterval(stuurScherm, 30000);
})();
</script>
</body></html>
"""

html = HTML.replace("/*__BKS__*/", sdata + "\n" + sjs)
(root / "app" / "demo.html").write_text(html, encoding="utf-8")
print("app/demo.html geschreven,", len(html), "bytes")
STARTPAGINA = pathlib.Path("/mnt/claude-data/projecten/startpagina")
if STARTPAGINA.is_dir():
    doel = STARTPAGINA / "bkos" / "demo"
    doel.mkdir(parents=True, exist_ok=True)
    (doel / "index.html").write_text(html, encoding="utf-8")
    print("ook naar", doel)
