#!/usr/bin/env python3
"""Genereert de BKOS-demo: het echte hoofdscherm (webapp_scherm.js, pixel voor pixel) naast een boot van binnen en
buiten die meedoet met wat je op het scherm aanzet. Geen verbinding met een boordcomputer: alles wordt nagespeeld.

Schrijft app/demo.html en (als de repo er staat) startpagina/bkos/demo/index.html — voor brendan.koster.cc (iframe).
Opnieuw draaien na wijzigingen in webapp_scherm.js:   python3 tools/maak_demo.py
"""
import pathlib

root = pathlib.Path(__file__).resolve().parent.parent
sdata = (root / "BKOS_NUI" / "webapp_scherm_data.js").read_text(encoding="utf-8")
sjs = (root / "BKOS_NUI" / "webapp_scherm.js").read_text(encoding="utf-8")

HTML = r"""<!doctype html>
<html lang="nl"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BKOS demo — de boordcomputer om uit te proberen</title>
<meta name="description" content="Probeer het scherm van de boordcomputer uit: vaarmodus, verlichting en apparaten, en zie wat er aan boord gebeurt.">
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
.balk{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:10px}
.knop{appearance:none;border:1px solid var(--rand);background:#132542;color:var(--tekst);border-radius:999px;padding:7px 14px;font:inherit;cursor:pointer;text-decoration:none}
.knop.prim{background:var(--acc);color:#1b1405;border-color:var(--acc);font-weight:700}
.knop[aria-pressed="true"]{border-color:var(--acc);color:var(--acc)}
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
  <div class="kop"><h1 data-t="titel">De boordcomputer om uit te proberen</h1><p data-t="sub">Tik op het scherm: vaarmodus, verlichting en apparaten. Op de tekening zie je wat er aan boord gebeurt.</p></div>
  <div class="raster">
    <div class="paneel"><canvas id="bkos" width="800" height="480" aria-label="Scherm van de boordcomputer (demo)"></canvas>
      <div class="log" id="log" aria-live="polite"></div></div>
    <div class="paneel">
      <svg id="boot" viewBox="0 0 600 360" role="img" aria-label="De boot, van buiten en van binnen"></svg>
      <div class="balk">
        <button type="button" class="knop" id="dagnacht" aria-pressed="false">🌙 <span data-t="nacht">Maak het nacht</span></button>
        <a class="knop prim" href="https://brennyc86.github.io/bkos/" target="_blank" rel="noopener" data-t="brug">BKOS Brug openen</a>
        <a class="knop" href="https://brendan.koster.cc/boordcomputer/" target="_top" data-t="meer">Meer over de boordcomputer</a>
      </div>
      <p class="uitleg" data-t="uitleg">Dit is een nagespeelde boordcomputer: hetzelfde scherm als aan boord, maar zonder echte boot eraan. <b>Verlichting op AUTO</b> zet de lichten pas aan als het donker is — probeer het met de nachtknop.</p>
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
  var T = EN ? { titel: 'Try the onboard computer', sub: 'Tap the screen: sailing mode, lights and devices. The drawing shows what happens on board.',
    nacht: 'Make it night', dag: 'Make it day', brug: 'Open BKOS Brug', meer: 'More about the onboard computer',
    uitleg: 'This is a simulated onboard computer: the same screen as on board, but without a real boat attached. <b>Lights on AUTO</b> only switch on when it gets dark — try it with the night button.',
    alleenHoofd: 'In this demo the main screen works; the other screens need a real onboard computer.' }
  : { nacht: 'Maak het nacht', dag: 'Maak het dag', alleenHoofd: 'In deze demo werkt het hoofdscherm; de andere schermen hebben een echte boordcomputer nodig.' };
  if (/(^|[?&])embed=1\b/.test(location.search)) {   // ingebed op de website: geen eigen kop en geen link terug naar dezelfde pagina
    document.querySelector('.kop').style.display = 'none'; var m = document.querySelector('[data-t="meer"]'); if (m) m.style.display = 'none';
  }
  if (EN) { document.documentElement.lang = 'en'; document.querySelectorAll('[data-t]').forEach(function (e) { var k = e.dataset.t; if (T[k]) e.innerHTML = T[k]; }); }
  var MODI = EN ? ['HARBOUR', 'SAILING', 'MOTOR', 'ANCHOR'] : ['HAVEN', 'ZEILEN', 'MOTOR', 'ANKER'];
  var LICHT = EN ? ['OFF', 'ON', 'AUTO'] : ['UIT', 'AAN', 'AUTO'];

  // ── nagespeelde boordcomputer ──
  var st = { modus: 0, licht: 2, nacht: false, im: 3,
    paneel: [{ naam: 'USB', lb: 'USB', ic: 7, staat: 2 }, { naam: '230V', lb: '230V', ic: 8, staat: 0 }, { naam: 'TV', lb: 'TV', ic: 9, staat: 0 },
             { naam: 'WATER', lb: 'WATER', ic: 10, staat: 0 }, { naam: 'DEK', lb: 'DEK', ic: 11, staat: 0 }] };
  var PAL = [[4,8,22],[10,20,44],[18,34,68],[28,50,96],[3,6,16],[3,6,16],[230,195,118],[155,128,72],[6,12,28],[36,52,82],[255,192,72]]
    .map(function (c) { return ((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | ((c[2] & 0xF8) >> 3); });
  function buitenAan() { return st.licht === 1 || (st.licht === 2 && st.nacht); }
  function lantaarns() {   // [anker, stoom, driekleur, hek, navi] — 3 = aan
    if (!buitenAan()) return [0, 0, 0, 0, 0];
    return [[0,0,0,0,0], [0,0,0,3,3], [0,3,0,3,3], [3,0,0,0,0]][st.modus];
  }
  function interieur() {   // 'uit' | 'wit' | 'rood'
    if (st.im === 1) return 'wit'; if (st.im === 2) return 'rood'; if (st.im === 0) return 'uit';
    return st.nacht ? (st.modus === 1 || st.modus === 2 ? 'rood' : 'wit') : 'uit';
  }
  var cv = document.getElementById('bkos'), logEl = document.getElementById('log');
  function nu() { var d = new Date(); return ('0' + d.getHours()).slice(-2) + ':' + ('0' + d.getMinutes()).slice(-2); }
  function stuurScherm() {
    var i = interieur();
    BKS.zet({ t: 'ui', pal: PAL, tijd: nu(), wifi: 2, hot: 0, bel: 0, upd: 0, cat: 0, mod: 0, auto: 0, im: st.im, ik: i === 'rood' ? 1 : 0, iw: i === 'wit' ? 1 : 0, ir: i === 'rood' ? 1 : 0,
      lt: lantaarns(), nav: [], mg: 1, mc: st.nacht ? 0 : 2, md: st.nacht ? 0 : 1,
      w: { o: EN ? 'Partly cloudy' : 'Halfbewolkt', t: '14.3', tm: '17', wr: 'ZW B4', ws: 'stoot B6', wm: '7.2m/s', nu: '1.20m', ri: 1, st: 'Vlieland', mn: 'EK +3', mf: 0.22, gt: ['HW 16:20 1.85m', 'LW 22:31 -0.40m'] },
      vic: { v: 1, a: ['12.8V', st.paneel[1].staat ? '310W' : '45W', '312Wh'] } });
    BKS.zet({ t: 'state', m: st.modus, l: st.licht, h: 0 });
    BKS.zet({ t: 'info', boot: 'DEMO', ver: 'demo' });
    BKS.zet({ t: 'paneel', items: st.paneel });
    BKS.teken(0, 'DEMO');
    tekenBoot();
  }
  function meld(t) { logEl.textContent = '› ' + t; }
  function actie(a) {
    var s = a && a.stuur;
    if (!s) { if (a && a.gaNaar != null) meld(T.alleenHoofd); return; }
    if (s.t === 'set_modus') { st.modus = s.m; meld((EN ? 'Sailing mode: ' : 'Vaarmodus: ') + MODI[s.m]); }
    else if (s.t === 'set_licht') { st.licht = s.l; meld((EN ? 'Lights: ' : 'Verlichting: ') + LICHT[s.l] + (s.l === 2 && !st.nacht ? (EN ? ' — on once it gets dark' : ' — gaat aan als het donker wordt') : '')); }
    else if (s.t === 'paneel_toggle') { var p = st.paneel[s.i]; if (p) { p.staat = p.staat === 2 ? 0 : 2; meld(p.naam + (p.staat ? (EN ? ' on' : ' aan') : (EN ? ' off' : ' uit'))); } }
    else if (s.t === 'interieur_cyclus') { st.im = (st.im + 1) % 4; meld((EN ? 'Interior: ' : 'Interieur: ') + ['UIT', 'WIT', 'ROOD', 'AUTO'][st.im]); }
    else if (s.t === 'interieur_kleur') { st.im = s.rood ? 2 : 1; meld((EN ? 'Interior: ' : 'Interieur: ') + (s.rood ? 'ROOD' : 'WIT')); }
    else if (s.t === 'interieur_toggle') { st.im = st.im === 0 ? 1 : 0; }
    else return;
    stuurScherm();
  }
  BKS.init(cv, { actie: actie, opnieuw: stuurScherm });
  document.getElementById('dagnacht').addEventListener('click', function () {
    st.nacht = !st.nacht; this.setAttribute('aria-pressed', st.nacht);
    this.innerHTML = (st.nacht ? '☀️ ' : '🌙 ') + '<span>' + (st.nacht ? T.dag : T.nacht) + '</span>';
    meld(st.nacht ? (EN ? 'Night falls…' : 'Het wordt donker…') : (EN ? 'Day again' : 'Het is weer dag')); stuurScherm();
  });

  // ── de boot, van buiten en van binnen ──
  var svg = document.getElementById('boot');
  function tekenBoot() {
    var lt = lantaarns(), i = interieur(), p = {}, n = st.nacht; st.paneel.forEach(function (x) { p[x.naam] = x.staat === 2; });
    var licht = function (x, y, r, kl) { return '<circle cx="' + x + '" cy="' + y + '" r="' + (r * 3.2) + '" fill="' + kl + '" opacity=".28" filter="url(#gl)"/><circle cx="' + x + '" cy="' + y + '" r="' + r + '" fill="' + kl + '"/>'; };
    var uitL = function (x, y, r) { return '<circle cx="' + x + '" cy="' + y + '" r="' + r + '" fill="#3a4658" stroke="#59687c" stroke-width="1"/>'; };
    var lucht = n ? '#0a1228' : '#7fb6e6', zee = n ? '#0b2238' : '#2f6f9e', romp = n ? '#c9d3df' : '#f3f6fa', lijn = '#1d2a3c';
    var o = '<defs><filter id="gl" x="-1" y="-1" width="3" height="3"><feGaussianBlur stdDeviation="6"/></filter>'
      + '<clipPath id="kajuit"><path d="M150 214 H430 L414 262 H170 Z"/></clipPath></defs>';
    o += '<rect width="600" height="360" fill="' + lucht + '"/>';
    if (n) for (var s = 0; s < 26; s++) o += '<circle cx="' + ((s * 97) % 600) + '" cy="' + ((s * 53) % 150 + 8) + '" r="' + (s % 3 ? 1 : 1.6) + '" fill="#fff" opacity=".8"/>';
    else o += '<circle cx="520" cy="52" r="22" fill="#ffe27a"/>';
    // haven: kade met meerpaal en lijn
    if (st.modus === 0) o += '<rect x="0" y="250" width="70" height="110" fill="#5b6470"/><rect x="0" y="246" width="70" height="6" fill="#7b8592"/><rect x="40" y="232" width="12" height="16" rx="2" fill="#2b3340"/><rect x="36" y="228" width="20" height="6" rx="2" fill="#2b3340"/><path d="M50 236 Q90 250 124 236" stroke="#d9c39a" stroke-width="2.5" fill="none"/>';
    // zee
    o += '<rect y="262" width="600" height="98" fill="' + zee + '"/><path d="M0 266 q15 -6 30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0" stroke="#ffffff" stroke-opacity=".35" fill="none"/>';
    // anker: ketting naar de bodem
    if (st.modus === 3) o += '<path d="M470 246 L520 340" stroke="#9aa6b6" stroke-width="2" stroke-dasharray="4 3"/><g transform="translate(520 340)" stroke="#9aa6b6" stroke-width="2.5" fill="none"><path d="M0 -12 V8"/><path d="M-8 2 Q0 12 8 2"/></g>';
    // motor: schroefwater achter
    if (st.modus === 2) for (var b = 0; b < 5; b++) o += '<circle class="anim" cx="' + (112 - b * 4) + '" cy="' + (270 + (b % 2) * 6) + '" r="' + (3 + b % 3) + '" fill="#fff" opacity=".7" style="animation:bel 1.2s ' + (b * .22) + 's infinite linear"/>';
    // mast + zeilen
    o += '<path d="M300 40 V214" stroke="' + lijn + '" stroke-width="4"/>';
    if (st.modus === 1) o += '<path d="M296 52 V206 L176 206 Z" fill="#fbfbf7" stroke="' + lijn + '" stroke-width="1.5"/><path d="M304 64 V204 L398 204 Z" fill="#fbfbf7" stroke="' + lijn + '" stroke-width="1.5"/>';
    else o += '<path d="M296 206 H186" stroke="' + lijn + '" stroke-width="5"/>';
    // romp + kajuit (opengewerkt)
    o += '<path d="M96 214 H498 Q480 262 430 268 H150 Q112 262 96 214 Z" fill="' + romp + '" stroke="' + lijn + '" stroke-width="2"/>';
    o += '<path d="M190 214 V184 Q192 176 202 176 H372 Q384 176 388 186 L396 214" fill="' + romp + '" stroke="' + lijn + '" stroke-width="2"/>';
    var binnenKl = i === 'wit' ? '#fff3c4' : i === 'rood' ? '#ff6b5a' : (n ? '#1a2436' : '#3b4a5e');
    o += '<path d="M150 214 H430 L414 262 H170 Z" fill="#1b2433" stroke="' + lijn + '" stroke-width="2"/>';
    o += '<g clip-path="url(#kajuit)">' + (i !== 'uit' ? '<rect x="150" y="214" width="280" height="48" fill="' + binnenKl + '" opacity="' + (i === 'rood' ? .35 : .45) + '"/>' : '')
      + '<rect x="150" y="256" width="280" height="6" fill="#6b4a2f"/>';
    // lamp aan het plafond
    o += (i === 'uit' ? uitL(290, 220, 4) : licht(290, 220, 4, i === 'rood' ? '#ff5a4a' : '#fff6d0'));
    // TV
    o += '<rect x="180" y="226" width="40" height="24" rx="2" fill="#0a0f18" stroke="#56657a"/>' + (p.TV ? '<rect x="183" y="229" width="34" height="18" fill="#3a8ee6"/><path d="M188 243 l8 -8 l6 5 l6 -7 l7 10 z" fill="#bfe3ff"/>' : '');
    // kraan + water
    o += '<path d="M340 226 h12 v6" stroke="#b7c2d0" stroke-width="3" fill="none"/><rect x="334" y="246" width="34" height="8" rx="2" fill="#8d9aab"/>';
    if (p.WATER) for (var w = 0; w < 3; w++) o += '<circle class="anim" cx="352" cy="234" r="2" fill="#7cc8ff" style="animation:druppel .9s ' + (w * .3) + 's infinite linear"/>';
    // USB: telefoon die laadt
    o += '<rect x="246" y="236" width="12" height="20" rx="2" fill="#111" stroke="#56657a"/>' + (p.USB ? '<rect class="anim" x="249" y="240" width="6" height="10" fill="#3fd07c" style="animation:laad 1.4s infinite"/>' : '');
    // 230V: waterkoker met stoom
    o += '<path d="M392 254 V238 Q392 232 398 232 H410 Q416 232 416 238 V254 Z" fill="#c7cfda" stroke="#56657a"/><rect x="398" y="252" width="16" height="3" fill="' + (p['230V'] ? '#ff9b3d' : '#56657a') + '"/>';
    if (p['230V']) for (var k = 0; k < 3; k++) o += '<circle class="anim" cx="' + (400 + k * 5) + '" cy="228" r="3" fill="#fff" opacity=".7" style="animation:stoom 1.6s ' + (k * .4) + 's infinite"/>';
    o += '</g>';
    // patrijspoorten
    [230, 290, 350].forEach(function (x) { o += '<circle cx="' + x + '" cy="196" r="8" fill="' + (i !== 'uit' ? binnenKl : (n ? '#26344a' : '#9cc4e8')) + '" stroke="' + lijn + '" stroke-width="2"/>'; });
    // buitenlichten: anker (masttop), stoom, boordlichten (boeg), hek
    o += lt[0] === 3 ? licht(300, 38, 5, '#ffffff') : uitL(300, 38, 4);
    o += lt[1] === 3 ? licht(300, 120, 4.5, '#ffffff') : uitL(300, 120, 3.5);
    o += lt[4] === 3 ? licht(484, 222, 4, '#ff4a3d') + licht(470, 222, 4, '#3fd07c') : uitL(484, 222, 3) + uitL(470, 222, 3);
    o += lt[3] === 3 ? licht(102, 214, 4, '#ffffff') : uitL(102, 214, 3);
    // dekverlichting: lichtbundel vanaf de mast
    if (p.DEK) o += '<path d="M300 150 L230 214 H370 Z" fill="#fff6d0" opacity="' + (n ? .35 : .18) + '"/>' + licht(300, 150, 3.5, '#fff6d0');
    else o += uitL(300, 150, 3);
    svg.innerHTML = o;
  }
  stuurScherm();
  setInterval(function () { BKS.zet({ t: 'ui', tijd: nu() }); }, 30000);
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
