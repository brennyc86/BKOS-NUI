#!/usr/bin/env python3
"""Genereert de BKOS-demo: de echte schermen van de boordcomputer (webapp_scherm.js, pixel voor pixel) naast een boot
van binnen en buiten die meedoet met wat je op het scherm aanzet. Geen verbinding met een Bootcomputer: alles wordt
nagespeeld — hoofdscherm, huispaneel (HAVEN), IO, meteo met getij, Victron, info en de configuratie-tegels.

Schrijft app/demo.html en (als de repo er staat) startpagina/bkos/demo/index.html — voor brendan.koster.cc (iframe,
?embed=1 zonder eigen kop; ?lang=en voor Engels).
Opnieuw draaien na wijzigingen in webapp_scherm.js:   python3 tools/maak_demo.py
"""
import pathlib

root = pathlib.Path(__file__).resolve().parent.parent
sdata = (root / "BKOS_NUI" / "webapp_scherm_data.js").read_text(encoding="utf-8")
sjs = (root / "BKOS_NUI" / "webapp_scherm.js").read_text(encoding="utf-8")
import sys
def _pas(oud, nieuw):
    global sjs
    if sjs.count(oud) != 1: sys.exit("webapp_scherm.js gewijzigd, niet gevonden: " + oud[:70])
    sjs = sjs.replace(oud, nieuw)
# NETWERK en APPS zijn in de webapp doorgestreept (alleen op het toestel); in de demo tekent de demo ze zelf na
_pas("a = sysKnop(NB_R0X, actief === SC.NETWERK, SC.NETWERK, true); navNetwerk(NB_R0X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DARK); uitStreep(NB_R0X, NB_SQ);",
     "a = sysKnop(NB_R0X, actief === SC.NETWERK, SC.NETWERK); navNetwerk(NB_R0X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM);")
_pas("a = sysKnop(NB_R1X, actief === SC.APPS, SC.APPS, true); navStore(NB_R1X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DARK); uitStreep(NB_R1X, NB_SQ);",
     "a = sysKnop(NB_R1X, actief === SC.APPS, SC.APPS); navStore(NB_R1X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM);")
_pas("""    else if (scherm === SC.CONFIG) schermConfig();
    else schermLeeg(titel || 'BKOS', scherm);""", """    else if (scherm === SC.CONFIG) schermConfig();
    else if (window.BKOS_EXTRA && window.BKOS_EXTRA[scherm]) window.BKOS_EXTRA[scherm]();
    else schermLeeg(titel || 'BKOS', scherm);""")
_pas("  return { zetStaand: function (b) { wensStaand = !!b; },", """  var _p = { fillRect: fillRect, fillRoundRect: fillRoundRect, drawRoundRect: drawRoundRect, tekst: tekst, zone: zone, navBar: navBar, sbSchermTeken: sbSchermTeken,
    hl: hl, vl: vl, fillCircle: fillCircle, drawCircle: drawCircle, drawLine: drawLine, fillTriangle: fillTriangle, icoon: icoon, I: I,
    kl: function () { return { BG: C_BG, SURFACE: C_SURFACE, SURFACE2: C_SURFACE2, SURFACE3: C_SURFACE3, TEXT: C_TEXT, DIM: C_TEXT_DIM, DARK: C_TEXT_DARK, CYAN: C_CYAN, GREEN: C_GREEN, AMBER: C_AMBER, RED: C_RED_BRIGHT, WHITE: C_WHITE }; },
    fotoAchtergrond: function () { havenFotoLaden(); for (var i = 0; i < W * H; i++) fb[i] = LUT[foto565 ? foto565[i] : C_BG]; tintFn = tintHaven; },
    CONTENT_Y: CONTENT_Y, NAV_Y: NAV_Y, KNOP_R: KNOP_R };
  return { _p: _p, zetStaand: function (b) { wensStaand = !!b; },""")

HTML = r"""<!doctype html>
<html lang="nl"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BKOS demo — de Bootcomputer om uit te proberen</title>
<meta name="description" content="Probeer de Bootcomputer uit: vaarmodus, verlichting, huispaneel, IO, weer en getij — en zie wat er aan boord gebeurt.">
<style>
:root{color-scheme:dark;--bg:#07101f;--kaart:#0e1b30;--rand:#1e3354;--tekst:#e8eef7;--meta:#9fb2cc;--acc:#ffc048}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--tekst);font:15px/1.45 system-ui,-apple-system,"Segoe UI",sans-serif}
.wrap{max-width:1400px;margin:0 auto;padding:14px}
.kop{display:flex;flex-wrap:wrap;align-items:baseline;gap:6px 14px;margin-bottom:10px}
.kop h1{font-size:20px;margin:0}.kop p{margin:0;color:var(--meta)}
.raster{display:grid;grid-template-columns:822px minmax(0,1fr);gap:14px;align-items:start}
@media (max-width:1099px){.raster{grid-template-columns:minmax(0,822px);justify-content:center}}
body.embed .wrap{padding:0}
.paneel{background:var(--kaart);border:1px solid var(--rand);border-radius:12px;padding:10px}
canvas{display:block;width:100%;max-width:800px;height:auto;border-radius:6px;cursor:pointer;touch-action:manipulation}
svg{display:block;width:100%;height:auto;border-radius:8px}
#zonmaan{cursor:pointer}
.bootvak{position:relative}
.telefoon{position:absolute;top:6%;right:3%;height:88%;aspect-ratio:9/17;background:#0b1220;border:3px solid #33415c;border-radius:22px;padding:16px 7px 12px;box-shadow:0 8px 24px rgba(0,0,0,.45);display:flex;flex-direction:column;transition:transform .35s,opacity .35s}
.telefoon[hidden]{display:flex;transform:translateX(30px);opacity:0;pointer-events:none}
.telefoon::before{content:"";position:absolute;top:6px;left:50%;width:34px;height:4px;margin-left:-17px;border-radius:2px;background:#33415c}
.tscherm{flex:1;background:#eef2f7;color:#14202e;border-radius:12px;padding:6px;overflow:hidden;display:flex;flex-direction:column;gap:5px;font-size:clamp(9px,1.05vw,12px);line-height:1.3}
.tkop{font-weight:700;font-size:1.05em;padding:2px 2px 4px;border-bottom:1px solid #cfd8e3;display:flex;justify-content:space-between}
.tkop small{font-weight:400;color:#5b6b80}
.tber{background:#fff;border-radius:9px;padding:5px 7px;box-shadow:0 1px 2px rgba(0,0,0,.12);animation:tin .4s ease-out}
.tber b{display:block;font-size:.92em;color:#2f6fb2}.tber small{color:#6b7a8d;float:right;margin-left:6px}
.tber.nood{background:#ffe3e0;border:1px solid #ff6a5a}.tber.nood b{color:#c42a1a}
.tvan{color:#6b7a8d;font-size:.85em;font-style:normal}
.tleeg{color:#6b7a8d;margin:auto 4px;text-align:center}
@keyframes tin{from{transform:translateY(8px);opacity:0}to{transform:none;opacity:1}}
.balk{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:10px}
.knop{appearance:none;border:1px solid var(--rand);background:#132542;color:var(--tekst);border-radius:999px;padding:7px 14px;font:inherit;cursor:pointer;text-decoration:none}
.knop.prim{background:var(--acc);color:#1b1405;border-color:var(--acc);font-weight:700}
.knop[aria-pressed="true"]{border-color:var(--acc);color:var(--acc)}
.knop:focus-visible{outline:2px solid var(--acc);outline-offset:2px}
.keuze{margin-top:10px;font-size:14px;color:var(--meta)}.keuze b{color:var(--tekst);font-weight:600}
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
  <div class="kop"><h1 data-t="titel">De Bootcomputer om uit te proberen</h1><p data-t="sub">Tik op het scherm: vaarmodus, verlichting, huispaneel, IO, weer en getij. Op de tekening zie je wat er aan boord gebeurt.</p></div>
  <div class="raster">
    <div class="paneel"><canvas id="bkos" width="800" height="480" aria-label="Scherm van de Bootcomputer (demo)"></canvas>
      <div class="log" id="log" aria-live="polite"></div></div>
    <div class="paneel">
      <div class="bootvak"><svg id="boot" viewBox="0 0 600 360" role="img" aria-label="De boot, van buiten en van binnen"></svg>
        <div class="telefoon" id="telefoon" hidden aria-live="polite"><div class="tscherm" id="tscherm"></div></div></div>
      <div class="keuze" id="lcfg" aria-live="polite"></div>
      <div class="balk">
        <button type="button" class="knop" id="dagnacht" aria-pressed="false"></button>
        <a class="knop prim" href="https://brennyc86.github.io/bkos/" target="_blank" rel="noopener" data-t="brug">BKOS Online connect openen</a>
        <a class="knop" href="https://brennyc86.github.io/bootcomputer-site/" target="_top" data-t="meer">Meer over de Bootcomputer</a>
      </div>

    </div>
  </div>
  <p class="uitleg" style="max-width:1100px" data-t="uitleg">Dit is een nagespeelde Bootcomputer: dezelfde schermen als aan boord, maar zonder echte boot eraan. <b>Tik op de zon of de maan</b> om het dag of nacht te maken; de klok springt mee. Met de verlichting op <b>AUTO</b> gaan de lichten pas aan als het donker is. Onderin het scherm open je de andere schermen, zoals IO en het weer. Je begint in het <b>huispaneel</b>, want daar ben je in de haven; met <b>&lt; TERUG</b> ga je naar het hoofdscherm, en daar open je het huispaneel weer door HAVEN of ANKER ingedrukt te houden.</p>
</div>
<script>
/*__BKS__*/
</script>
<script>
(function () {
  'use strict';
  var EN = /(^|[?&])lang=en\b/.test(location.search);
  var T = EN ? { titel: 'Try the onboard computer', sub: 'Tap the screen: sailing mode, lights, house panel, IO, weather and tides. The drawing shows what happens on board.',
    nacht: 'Make it night', dag: 'Make it day', brug: 'Open BKOS Online connect', meer: 'More about the Bootcomputer', 
    uitleg: 'This is a simulated onboard computer: the same screens as on board, but without a real boat attached. <b>Tap the sun or the moon</b> to make it day or night; the clock jumps along. With the lights on <b>AUTO</b> they only switch on when it gets dark. The bar at the bottom of the screen opens the other screens, such as IO and the weather. You start in the <b>house panel</b>, because that is where you are in the harbour; <b>&lt; TERUG</b> takes you to the main screen, where you open the house panel again by pressing and holding HARBOUR or ANCHOR.',
    cfg: 'Settings are made on the onboard computer itself (or in BKOS Online connect when signed in).',
    netwerk: 'NETWORK: several onboard computers pair wirelessly. Put a control panel at the helm, in the cabin and in the forepeak — they all show and control the same boat, while one computer (the master) drives the IO.',
    apps: 'APPS: install loose Lua apps from the app store — games, a clock, tools — and make the onboard computer your own. Tap the clock to open it.',
    klok: 'A Lua app runs full screen; the bar at the bottom stays, so you can always go back.', winkel: 'In the app store you choose apps to install; each app runs in a protected environment and only gets what you allow.', appAlleen: 'This app runs on the real onboard computer; in the demo the clock opens.', stroom: 'The current map is calculated by the onboard computer itself; not available in the demo.', telLeeg: 'Messages from your boat arrive here.', telKop: 'Owner\'s phone', bezoeker: 'Passer-by', verstuurd: 'Sent to the owner', noodVerstuurd: 'EMERGENCY sent to the owner', geen: 'Not available in the demo.' }
  : { nacht: 'Maak het nacht', dag: 'Maak het dag', cfg: 'Instellen doe je op de Bootcomputer zelf (of in BKOS Online connect als je bent ingelogd).',
    netwerk: 'NETWERK: meerdere Bootcomputers koppel je draadloos. Zet een bedieningspaneel bij het stuur, in de kajuit en in de voorpiek: ze tonen en bedienen allemaal dezelfde boot, terwijl één Bootcomputer (de master) de IO aanstuurt.',
    apps: 'APPS: installeer losse Lua-apps uit de appstore — spelletjes, een klok, hulpmiddelen — en maak de Bootcomputer helemaal van jezelf. Tik op de klok om hem te openen.',
    klok: 'Een Lua-app draait op het hele scherm; de balk onderin blijft, zodat je altijd terug kunt.', winkel: 'In de appstore kies je apps om te installeren; elke app draait afgeschermd en krijgt alleen wat jij toestaat.', appAlleen: 'Deze app draait op de echte Bootcomputer; in de demo opent de klok.', stroom: 'De stromingskaart rekent de Bootcomputer zelf uit; in de demo niet beschikbaar.', telLeeg: 'Hier komen de berichten van je boot binnen.', telKop: 'Telefoon eigenaar', bezoeker: 'Voorbijganger', verstuurd: 'Verstuurd naar de eigenaar', noodVerstuurd: 'NOODGEVAL verstuurd naar de eigenaar', geen: 'In de demo niet beschikbaar.' };
  if (/(^|[?&])embed=1\b/.test(location.search)) { document.body.classList.add('embed'); document.querySelector('.kop').style.display = 'none'; var mm = document.querySelector('[data-t="meer"]'); if (mm) mm.style.display = 'none'; }
  if (EN) { document.documentElement.lang = 'en'; document.querySelectorAll('[data-t]').forEach(function (e) { var k = e.dataset.t; if (T[k]) e.innerHTML = T[k]; }); }
  var MODI = EN ? ['HARBOUR', 'SAILING', 'MOTOR', 'ANCHOR'] : ['HAVEN', 'ZEILEN', 'MOTOR', 'ANKER'];
  var LICHT = EN ? ['OFF', 'ON', 'AUTO'] : ['UIT', 'AAN', 'AUTO'];
  var SC = { MAIN: 0, IO: 1, METEO: 2, CONFIG: 3, INFO: 5, APPS: 8, VICTRON: 11, NETWERK: 12, BERICHT: 16, HAVEN: 20 };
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
  var st = { modus: 0, licht: 2, im: 3, huis: true, cfg: 0, tel: [], telTot: 0, nwTab: 1, app: '', offset: 0, scherm: SC.HAVEN, station: 0,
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
  // Lichtconfiguraties per vaarmodus, zoals io_verlichting_update() op het toestel; nogmaals op de actieve modus = de volgende
  // (bijv. als er een lamp kapot is). Volgorde lantaarns: [anker, stoom, driekleur, hek, navi] — 3 = aan
  var CFG = [[{ l: [0,0,0,0,0], nl: 'geen lantaarns', en: 'no navigation lights' }],
    [{ l: [0,0,3,0,0], nl: 'driekleurenlicht in de top', en: 'tricolour at the masthead' }, { l: [0,0,0,3,3], nl: 'boordlichten + heklicht', en: 'sidelights + stern light' }],
    [{ l: [0,3,0,3,3], nl: 'stoomlicht + boordlichten + heklicht', en: 'steaming light + sidelights + stern light' }, { l: [3,0,0,0,3], nl: 'boordlichten + rondom wit in de top', en: 'sidelights + all-round white at the masthead' }, { l: [0,3,3,0,0], nl: 'driekleur + stoomlicht', en: 'tricolour + steaming light' }],
    [{ l: [3,0,0,0,0], nl: 'ankerlicht in de top', en: 'anchor light at the masthead' }, { l: [0,3,0,3,0], nl: 'stoomlicht + heklicht', en: 'steaming light + stern light' }]];
  function cfgNu() { var c = CFG[st.modus]; return c[st.cfg % c.length]; }
  function lantaarns() { return buitenAan() ? cfgNu().l : [0, 0, 0, 0, 0]; }
  // Kleur van het binnenlicht (hoofdverlichting én lampen met een eigen knop), zoals io_verlichting_update(): op AUTO rood
  // zodra je vaart (ZEILEN/MOTOR) en de buitenverlichting aan is — ook overdag met verlichting op AAN — anders wit
  function kleur() {
    if (st.im === 1) return 'wit'; if (st.im === 2) return 'rood';
    return (st.modus === 1 || st.modus === 2) && buitenAan() ? 'rood' : 'wit';
  }
  function interieur() { return st.im === 0 ? 'uit' : kleur(); }   // de hoofdverlichting ('OVERIGE LAMPEN'): 'uit' | 'wit' | 'rood'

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
  var BER = EN ? ['Please call me', 'Your mooring line is loose', 'Your fender has come loose', 'A light is on aboard', 'You are in my berth', 'All is well']
               : ['Bel me even', 'Je lijn hangt los', 'Je fender is los', 'Er brandt een lamp aan boord', 'Je ligt op mijn plek', 'Alles in orde'];
  var NOOD = (EN ? ['You are adrift', 'The boat is not (properly) moored', 'It is raining in', 'Your boat is sinking or about to sink', 'You have been hit']
                 : ['Je bent op drift', 'De boot ligt niet (meer) goed vast', 'Het regent in', 'Je boot zinkt of dreigt te zinken', 'Je bent aangevaren']).map(function (t, i) { return { tekst: t, alleenAnker: i === 0 }; });
  function telefoon() {
    var el = document.getElementById('telefoon'), toon = st.scherm === SC.BERICHT || Date.now() < st.telTot;
    el.hidden = !toon;
    document.getElementById('tscherm').innerHTML = '<div class="tkop">' + T.telKop + '<small>' + hhmm(nuT()) + '</small></div>'
      + (st.tel.length ? st.tel.slice(-3).reverse().map(function (m) { return '<div class="tber' + (m.nood ? ' nood' : '') + '"><small>' + m.t + '</small><b>' + (m.nood ? '🚨 DEMO' : '⛵ DEMO') + '</b>' + m.tekst + '<br><i class="tvan">' + m.van + '</i></div>'; }).join('') : '<div class="tleeg">' + T.telLeeg + '</div>');
  }
  // ── NETWERK en APPS: in de webapp alleen op het toestel; hier nagetekend zoals screen_netwerk.ino / screen_apps.ino ──
  var P = BKS._p;
  var PEERS = [{ n: 'STUURSTAND', r: EN ? 'SLAVE (panel)' : 'SLAVE (paneel)', io: 0, on: true }, { n: 'KAJUIT', r: EN ? 'SLAVE (panel)' : 'SLAVE (paneel)', io: 8, on: true }, { n: 'VOORPIEK', r: 'SLAVE (IO)', io: 16, on: st.modus !== 3 }];
  function nwRij(y, label, waarde, kl, K) { P.tekst(label, 12, y + 10, 1, K.DIM); P.tekst(waarde, 250, y + 6, 2, kl || K.TEXT); }
  function schermNetwerk() {
    var K = P.kl(), Y = P.CONTENT_Y, TH = 36, TW = Math.floor(800 / 3), fy = Y + TH + 4;
    P.fillRect(0, 0, 800, 480, K.BG); P.sbSchermTeken('NETWERK', K.CYAN);
    ['MODUS', EN ? 'DEVICES' : 'APPARATEN', 'STATUS'].forEach(function (l, i) {
      var act = st.nwTab === i; P.fillRect(i * TW, Y, TW, TH, act ? K.SURFACE2 : K.SURFACE);
      if (act) { P.hl(i * TW + 10, Y, TW - 20, K.CYAN); P.hl(i * TW + 10, Y + 1, TW - 20, K.CYAN); }
      P.tekst(l, i * TW + ((TW - l.length * 12) >> 1), Y + 10, 2, act ? K.CYAN : K.DIM);
      P.zone(i * TW, Y, TW, TH, function () { return { nwTab: i }; });
    });
    if (st.nwTab === 1) {
      P.fillRect(0, fy, 800, 22, K.SURFACE2); P.tekst(EN ? 'PAIRED' : 'GEKOPPELD', 10, fy + 7, 1, K.DIM); fy += 22;
      PEERS.forEach(function (p, i) {
        P.fillRect(0, fy, 800, 52, i % 2 ? K.BG : K.SURFACE);
        P.tekst(p.n, 12, fy + 10, 2, K.TEXT); P.tekst(p.r, 250, fy + 22, 1, K.DIM); P.tekst(p.io + (EN ? ' ch.' : ' kan.'), 390, fy + 22, 1, K.DIM);
        P.tekst(p.on ? 'online' : 'offline', 480, fy + 22, 1, p.on ? K.GREEN : K.DIM);
        P.fillRoundRect(700, fy + 10, 42, 28, P.KNOP_R, K.SURFACE2); P.tekst('...', 712, fy + 16, 2, K.DIM);
        P.fillRoundRect(750, fy + 10, 38, 28, P.KNOP_R, K.RED); P.tekst('X', 763, fy + 16, 2, K.TEXT);
        P.zone(0, fy, 800, 52, function () { return { nwPeer: i }; }); fy += 52;
      });
      fy += 6; P.fillRect(0, fy, 800, 22, K.SURFACE2); P.tekst(EN ? 'AVAILABLE' : 'BESCHIKBAAR', 10, fy + 7, 1, K.AMBER); fy += 22;
      P.fillRect(0, fy, 800, 52, K.SURFACE); P.tekst('BKOS-7F21', 12, fy + 10, 2, K.TEXT); P.tekst(EN ? 'new onboard computer nearby' : 'nieuwe Bootcomputer in de buurt', 250, fy + 22, 1, K.DIM);
      P.fillRoundRect(640, fy + 10, 148, 30, P.KNOP_R, K.AMBER); P.tekst(EN ? 'PAIR' : 'KOPPELEN', 652, fy + 17, 2, K.BG);
      P.zone(0, fy, 800, 52, function () { return { nwKoppel: 1 }; });
    } else if (st.nwTab === 0) {
      [['MASTER', EN ? 'This computer drives the IO; panels follow it' : 'Deze Bootcomputer stuurt de IO; panelen volgen hem'], ['SLAVE', EN ? 'Control panel that follows a master' : 'Bedieningspaneel dat een master volgt']].forEach(function (m, i) {
        var act = i === 0; P.fillRect(0, fy, 800, 60, act ? K.SURFACE2 : K.SURFACE);
        if (act) P.fillRect(0, fy, 4, 60, K.CYAN);
        P.tekst(m[0], 16, fy + 12, 2, act ? K.CYAN : K.TEXT); P.tekst(m[1], 16, fy + 38, 1, K.DIM); fy += 60;
      });
      fy += 4;
      [[EN ? 'Name' : 'Naam', 'DEMO'], [EN ? 'Connect automatically' : 'Automatisch verbinden', EN ? 'ON' : 'AAN'], [EN ? 'Share screen' : 'Scherm meenemen', EN ? 'ON' : 'AAN'], [EN ? 'Share settings' : 'Instellingen meenemen', EN ? 'ON' : 'AAN']].forEach(function (r, i) {
        P.fillRect(0, fy, 800, 30, i % 2 ? K.BG : K.SURFACE); P.tekst(r[0], 16, fy + 11, 1, K.DIM); P.tekst(r[1], 300, fy + 7, 2, i ? K.GREEN : K.TEXT); fy += 34;
      });
    } else {
      [[EN ? 'Role' : 'Rol', 'MASTER'], [EN ? 'Connected' : 'Verbonden', (PEERS.filter(function (p) { return p.on; }).length) + (EN ? ' of ' : ' van ') + PEERS.length], [EN ? 'Wireless' : 'Draadloos', 'ESP-NOW, kanaal 6'],
       [EN ? 'IO source' : 'IO-bron', EN ? 'this computer + VOORPIEK (24 ch.)' : 'deze + VOORPIEK (24 kan.)'], [EN ? 'Last sync' : 'Laatste sync', EN ? '2 s ago' : '2 s geleden']].forEach(function (r, i) {
        P.fillRect(0, fy, 800, 44, i % 2 ? K.BG : K.SURFACE); nwRij(fy + 6, r[0], r[1], i === 1 ? K.GREEN : null, K); fy += 44;
      });
    }
    P.navBar(SC.NETWERK);
  }
  var APPS = [{ n: EN ? 'Clock' : 'Klok', ic: 'klok' }, { n: EN ? 'Chess' : 'Schaakspel', ic: 'schaak' }, { n: EN ? 'Battleship' : 'Zeeslag', ic: 'zeeslag' }];
  function appIcoon(ic, cx, cy, k) {
    if (ic === 'klok') { P.drawCircle(cx, cy, 15, k); P.drawCircle(cx, cy, 14, k); P.drawLine(cx, cy, cx, cy - 10, k); P.drawLine(cx, cy, cx + 7, cy + 3, k); P.fillCircle(cx, cy, 2, k); }
    else if (ic === 'schaak') { P.fillCircle(cx, cy - 10, 5, k); P.fillTriangle(cx - 6, cy + 8, cx + 6, cy + 8, cx, cy - 6, k); P.fillRoundRect(cx - 10, cy + 8, 21, 6, 2, k); }
    else if (ic === 'zeeslag') { P.fillTriangle(cx - 16, cy + 2, cx + 16, cy + 2, cx + 10, cy + 10, k); P.fillTriangle(cx - 16, cy + 2, cx - 10, cy + 10, cx + 10, cy + 10, k); P.fillRect(cx - 6, cy - 6, 12, 8, k); P.fillRect(cx - 1, cy - 14, 3, 8, k); for (var i = -14; i <= 14; i += 7) P.hl(cx + i - 2, cy + 15, 5, k); }
    else { P.fillRoundRect(cx - 13, cy - 8, 27, 22, 3, k); P.fillRect(cx - 7, cy - 14, 15, 6, k); P.fillRoundRect(cx - 9, cy - 4, 19, 3, 1, P.kl().SURFACE); }   // winkeltas
  }
  function schermApps() {
    var K = P.kl(), Y = P.CONTENT_Y;
    if (st.app === 'klok') {   // een Lua-app op volledig scherm
      var t = nuT(), DN = EN ? ['Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday'] : ['zondag','maandag','dinsdag','woensdag','donderdag','vrijdag','zaterdag'];
      P.fillRect(0, 0, 800, 480, K.BG); P.sbSchermTeken(EN ? 'CLOCK' : 'KLOK', K.CYAN);
      P.fillRoundRect(680, 6, 112, 30, P.KNOP_R, K.SURFACE2); P.tekst(EN ? '< BACK' : '< TERUG', 692, 13, 2, K.DIM); P.zone(670, 0, 130, 42, function () { return { app: '' }; });
      var cx = 400, cy = 230;
      for (var u = 0; u < 12; u++) { var a = u * Math.PI / 6; P.drawLine(cx + Math.round(Math.sin(a) * 120), cy - Math.round(Math.cos(a) * 120), cx + Math.round(Math.sin(a) * 135), cy - Math.round(Math.cos(a) * 135), K.CYAN); }
      P.drawCircle(cx, cy, 145, K.SURFACE3); P.drawCircle(cx, cy, 146, K.SURFACE3);
      var h = (t.getHours() % 12 + t.getMinutes() / 60) * Math.PI / 6, m = t.getMinutes() * Math.PI / 30;
      for (var d = -1; d <= 1; d++) { P.drawLine(cx + d, cy, cx + d + Math.round(Math.sin(h) * 70), cy - Math.round(Math.cos(h) * 70), K.TEXT); P.drawLine(cx, cy + d, cx + Math.round(Math.sin(m) * 110), cy + d - Math.round(Math.cos(m) * 110), K.CYAN); }
      P.fillCircle(cx, cy, 6, K.AMBER);
      P.tekst(hhmm(t), 40, 200, 4, K.TEXT); P.tekst(DN[t.getDay()], 40, 250, 2, K.DIM);
      P.tekst(EN ? 'Lua app' : 'Lua-app', 620, 420, 1, K.DIM);
      P.navBar(SC.APPS); return;
    }
    P.fotoAchtergrond(); P.sbSchermTeken('APPS', K.CYAN);
    APPS.concat([{ n: 'APPSTORE', ic: 'winkel' }]).forEach(function (ap, i) {
      var x = 4 + (i % 6) * 130, y = Y + 4 + Math.floor(i / 6) * 96, w = 122, h = 88;
      P.fillRoundRect(x, y, w, h, 8, K.SURFACE); appIcoon(ap.ic, x + w / 2, y + h / 2 - 10, K.CYAN);
      var l = ap.n.toUpperCase().slice(0, 13); P.tekst(l, x + ((w - l.length * 6) >> 1), y + h - 16, 1, K.TEXT);
      P.zone(x, y, w, h, function () { return { app: ap.ic }; });
    });
    P.navBar(SC.APPS);
  }
  window.BKOS_EXTRA = {}; window.BKOS_EXTRA[SC.NETWERK] = schermNetwerk; window.BKOS_EXTRA[SC.APPS] = schermApps;
  var cv = document.getElementById('bkos'), logEl = document.getElementById('log');
  function stuurScherm() {
    var i = interieur(), n = nacht(), mn = maan(), vic = victron();
    BKS.zet({ t: 'ui', pal: PAL, tijd: hhmm(nuT()), wifi: 2, hot: 0, bel: 0, upd: 0, cat: 0, mod: 0, auto: 0, im: st.im, ik: i === 'rood' ? 1 : 0, iw: i === 'wit' ? 1 : 0, ir: i === 'rood' ? 1 : 0,
      lt: lantaarns(), nav: [], hf: FOTO, fnt: 9, mg: 1, mc: 2, md: n ? 0 : 1,
      w: { o: EN ? 'Partly cloudy' : 'Halfbewolkt', t: n ? '5.8' : '7.5', tm: '8', wr: 'ZW B4', ws: 'stoot B6', wm: '6.8m/s', nu: '1.20m', ri: 1, st: 'Vlieland', mn: mn.s, mf: mn.d / 29.53, gt: getijVolgend() },
      vic: { v: 1, a: ['12.8V', n ? '0W' : '45W', '312Wh'] } });
    BKS.zet({ t: 'state', m: st.modus, l: st.licht, h: st.huis && (st.modus === 0 || st.modus === 3) ? 1 : 0 });
    BKS.zet({ t: 'info', boot: 'DEMO', ver: 'demo' });
    BKS.zet({ t: 'paneel', items: st.paneel });
    BKS.zet({ t: 'lampen', hoofdAanwezig: true, hoofdAan: i !== 'uit', kleur: kleur() === 'rood' ? 1 : 0, overrule: st.im === 1 ? 0 : st.im === 2 ? 1 : -1, items: st.lampen });
    BKS.zet({ t: 'huispaneel', items: st.paneel.map(function (p) { return { naam: p.naam, lb: p.lb, ic: p.ic, staat: p.staat, licht: p.naam === 'E_DEK' }; }) });
    BKS.zet(ioFull()); BKS.zet(info()); BKS.zet(meteo()); BKS.zet(vic);
    BKS.zet({ t: 'meteo_getij', nu: Math.round(nuT() / 1000), station: STATIONS[st.station], latoff: -165, maand: Number(mn.d.toFixed(2)), maan: mn.s, wifi: 1, ext: getij(st.station) });
    BKS.zet({ t: 'ber', presets: BER, aan: true, nood: NOOD, anker: st.modus === 3 });
    BKS.teken(st.scherm, 'DEMO');
    tekenBoot(); telefoon();
    var c = cfgNu(), aantal = CFG[st.modus].length;
    document.getElementById('lcfg').innerHTML = (EN ? 'Navigation lights: <b>' : 'Lantaarns: <b>') + (EN ? c.en : c.nl) + '</b>' + (aantal > 1 ? ' (' + (st.cfg % aantal + 1) + '/' + aantal + ') — ' + (EN ? 'tap ' + MODI[st.modus] + ' again for the next configuration, e.g. when a lamp is broken' : 'tik nogmaals op ' + MODI[st.modus] + ' voor de volgende configuratie, bijv. als er een lamp kapot is') : '') + (buitenAan() ? '' : (EN ? ' · off now (daytime)' : ' · nu uit (het is dag)'));
    var b = document.getElementById('dagnacht'); b.setAttribute('aria-pressed', n); b.innerHTML = (n ? '☀️ ' : '🌙 ') + '<span>' + (n ? T.dag : T.nacht) + '</span>';
  }
  function meld(t) { logEl.textContent = '› ' + t; }
  function aanUit(b) { return b ? (EN ? ' on' : ' aan') : (EN ? ' off' : ' uit'); }
  function zetInterieur(im) { st.im = im; meld((EN ? 'Interior: ' : 'Interieur: ') + ['UIT', 'WIT', 'ROOD', 'AUTO'][im]); }
  function actie(a) {
    if (!a) return;
    if (a.gaNaar != null) {
      if ([SC.MAIN, SC.IO, SC.METEO, SC.CONFIG, SC.INFO, SC.VICTRON, SC.HAVEN, SC.BERICHT, SC.NETWERK, SC.APPS].indexOf(a.gaNaar) < 0) { meld(T.geen); return; }
      if (a.gaNaar === SC.APPS) st.app = '';
      if (a.gaNaar === SC.NETWERK || a.gaNaar === SC.APPS) { if (a.gaNaar === SC.APPS) st.app = ''; st.scherm = a.gaNaar; meld(a.gaNaar === SC.NETWERK ? T.netwerk : T.apps); stuurScherm(); return; }
      if (a.gaNaar === SC.HAVEN) st.huis = true; else if (a.gaNaar === SC.MAIN) st.huis = false;
      st.scherm = a.gaNaar; meld(''); stuurScherm(); return;
    }
    if (a.cfgSectie != null) { if (a.cfgSectie) meld(T.cfg); return; }
    if (a.nwTab != null) { st.nwTab = a.nwTab; stuurScherm(); return; }
    if (a.nwPeer != null) { meld(EN ? 'With "..." you rename a panel or choose what it may do; X unpairs it.' : 'Met "..." geef je een paneel een naam of kies je wat het mag; X ontkoppelt het.'); return; }
    if (a.nwKoppel) { meld(EN ? 'Pairing: the new computer shows a code that you enter here — so nobody can pair with your boat unnoticed.' : 'Koppelen: de nieuwe Bootcomputer toont een code die je hier intikt — zo kan niemand ongemerkt met je boot koppelen.'); return; }
    if (a.app != null) {
      if (a.app === 'winkel') { meld(T.winkel); return; }
      if (a.app && a.app !== 'klok') { meld(T.appAlleen); return; }
      st.app = a.app; meld(a.app ? T.klok : T.apps); stuurScherm(); return;
    }
    if (a.bericht != null || a.nood != null) {   // aan boord vul je daarna je naam en telefoon in; in de demo: een voorbijganger
      var nood = a.nood != null, tekst = nood ? NOOD[a.nood].tekst : BER[a.bericht];
      st.tel.push({ t: hhmm(nuT()), nood: nood, tekst: (nood ? (EN ? 'EMERGENCY: ' : 'NOODGEVAL: ') : '') + tekst, van: T.bezoeker + ' · 06-12345678' });
      st.telTot = Date.now() + 8000; setTimeout(telefoon, 8100);
      BKS.S.berFlits = { txt: nood ? T.noodVerstuurd : T.verstuurd, kl: nood ? 'nood' : 'ok', tot: Date.now() + 2500 }; setTimeout(stuurScherm, 2600);
      meld((nood ? T.noodVerstuurd : T.verstuurd) + ': „' + tekst + '”'); stuurScherm(); return;
    }
    var v = a.vraag;
    if (v) {
      if (v.t === 'meteo_dag') BKS.zet(meteoDag(v.d | 0));
      else if (v.t === 'getij_stations') BKS.zet({ t: 'getij_stations', sel: st.station, l: STATIONS.map(function (s, i) { return { i: i, n: s, km: KM[i] }; }) });
      else if (v.t === 'getij_station_zet') { st.station = v.i | 0; meld((EN ? 'Tide station: ' : 'Getijstation: ') + STATIONS[st.station]); }
      else if (v.t === 'meteo_stroom') meld(T.stroom);
      stuurScherm(); return;
    }
    var s = a.stuur; if (!s) return;
    if (s.t === 'set_modus') {
      var nogmaals = s.m === st.modus; st.cfg = nogmaals ? (st.cfg + 1) % CFG[s.m].length : 0; st.modus = s.m;
      if (s.m === 1 || s.m === 2) { st.huis = false; if (st.scherm === SC.HAVEN) st.scherm = SC.MAIN; }
      var c = cfgNu(), aantal = CFG[s.m].length;
      meld((EN ? 'Sailing mode: ' : 'Vaarmodus: ') + MODI[s.m] + (aantal > 1 ? (EN ? ' — lights ' : ' — verlichting ') + (st.cfg + 1) + '/' + aantal + ': ' + (EN ? c.en : c.nl) + (nogmaals ? '' : (EN ? ' (tap ' + MODI[s.m] + ' again for the next)' : ' (tik nogmaals op ' + MODI[s.m] + ' voor de volgende)')) : ''));
    }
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
  var FONTS = FOTO.replace('fotos/1.jpg', 'fonts/');
  BKS.init(cv, { actie: actie, opnieuw: stuurScherm, lettertype: function (nr) {
    fetch(FONTS + nr + '.bin').then(function (r) { if (!r.ok) throw r.status; return r.arrayBuffer(); })
      .then(function (b) { if (!BKS.laadBin(nr, b)) throw 'onvolledig'; stuurScherm(); })
      .catch(function () { setTimeout(function () { BKS.fontOpnieuw(nr); }, 4000); });
  } });
  // scherp op ware grootte (of een veelvoud), anders vloeiend schalen i.p.v. blokkerig
  function scherpte() { var w = cv.getBoundingClientRect().width, f = w / 800; cv.style.imageRendering = f >= 1 && Math.abs(f - Math.round(f)) < .02 ? 'pixelated' : 'auto'; }
  if (window.ResizeObserver) new ResizeObserver(scherpte).observe(cv); scherpte();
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

  // ── de boot, van buiten en van binnen ──
  var svg = document.getElementById('boot');
  svg.addEventListener('click', function (e) { if (e.target.closest('#zonmaan')) wissel(); });
  svg.addEventListener('keydown', function (e) { if ((e.key === 'Enter' || e.key === ' ') && e.target.closest && e.target.closest('#zonmaan')) { e.preventDefault(); wissel(); } });
  function tekenBoot() {
    var lt = lantaarns(), i = interieur(), p = {}, n = nacht(); st.paneel.forEach(function (x) { p[x.lb] = x.staat === 2; });
    var lamp = {}; st.lampen.forEach(function (x) { lamp[x.naam] = x.aan; });
    var kl = kleur() === 'rood' ? '#ff4b3a' : '#fff3c4', binnenAan = i !== 'uit', ietsAan = binnenAan || st.lampen.some(function (x) { return x.aan; }), lijn = n ? '#0d1626' : '#1d2a3c';
    var refl = [];   // lichtreflecties op het water ('s nachts)
    var licht = function (x, y, r, k, sterk) { if (n) refl.push([x, k]); return '<circle cx="' + x + '" cy="' + y + '" r="' + (r * (n ? 4.2 : 2.6)) + '" fill="' + k + '" opacity="' + (n ? .45 : .3) + '" filter="url(#gl)"/>' + (sterk && n ? '<circle cx="' + x + '" cy="' + y + '" r="' + (r * 9) + '" fill="' + k + '" opacity=".12" filter="url(#gl2)"/>' : '') + '<circle cx="' + x + '" cy="' + y + '" r="' + r + '" fill="' + k + '"/>'; };
    var uitL = function (x, y, r) { return '<circle cx="' + x + '" cy="' + y + '" r="' + r + '" fill="#4a5568" stroke="#2a3342" stroke-width="1"/>'; };
    var o = '<defs>'
      + '<linearGradient id="lucht" x1="0" y1="0" x2="0" y2="1">' + (n ? '<stop offset="0" stop-color="#050b1c"/><stop offset=".7" stop-color="#11204a"/><stop offset="1" stop-color="#1c2d5c"/>' : '<stop offset="0" stop-color="#5d9fd8"/><stop offset=".75" stop-color="#a9d2f0"/><stop offset="1" stop-color="#dcecf6"/>') + '</linearGradient>'
      + '<linearGradient id="zee" x1="0" y1="0" x2="0" y2="1">' + (n ? '<stop offset="0" stop-color="#0f2342"/><stop offset="1" stop-color="#040b18"/>' : '<stop offset="0" stop-color="#3a86b8"/><stop offset="1" stop-color="#174a72"/>') + '</linearGradient>'
      + '<linearGradient id="romp" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="' + (n ? '#c4ccd8' : '#ffffff') + '"/><stop offset="1" stop-color="' + (n ? '#7d8796' : '#cfd8e3') + '"/></linearGradient>'
      + '<linearGradient id="zeil" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="' + (n ? '#aeb6c4' : '#e9ecef') + '"/><stop offset="1" stop-color="' + (n ? '#d6dbe4' : '#ffffff') + '"/></linearGradient>'
      + '<linearGradient id="hout" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#9a6a3e"/><stop offset="1" stop-color="#6b4527"/></linearGradient>'
      + '<radialGradient id="zongloed"><stop offset="0" stop-color="#fff2a8" stop-opacity=".9"/><stop offset="1" stop-color="#fff2a8" stop-opacity="0"/></radialGradient>'
      + '<filter id="gl" x="-2" y="-2" width="5" height="5"><feGaussianBlur stdDeviation="4"/></filter><filter id="gl2" x="-2" y="-2" width="5" height="5"><feGaussianBlur stdDeviation="12"/></filter>'
      + '<filter id="vaag" x="-1" y="-1" width="3" height="3"><feGaussianBlur stdDeviation="3 8"/></filter>'
      + '<clipPath id="rompclip"><path d="M80 200 C220 210 420 208 530 188 C512 222 494 248 470 262 L130 264 C106 256 90 236 84 218 Z"/></clipPath>'
      + '<clipPath id="kajuit"><rect x="168" y="207" width="276" height="50" rx="10"/></clipPath>'
      + '</defs>';
    o += '<rect width="600" height="360" fill="url(#lucht)"/>';
    if (n) for (var s = 0; s < 40; s++) o += '<circle cx="' + ((s * 97 + 13) % 600) + '" cy="' + ((s * 53) % 200 + 6) + '" r="' + (s % 4 ? .9 : 1.5) + '" fill="#fff" opacity="' + (.45 + (s % 5) * .1) + '"/>';
    else o += '<g fill="#fff" opacity=".85"><ellipse cx="120" cy="70" rx="38" ry="11"/><ellipse cx="148" cy="62" rx="26" ry="12"/><ellipse cx="430" cy="110" rx="30" ry="8"/><ellipse cx="452" cy="104" rx="20" ry="9"/></g>';
    o += '<g id="zonmaan" role="button" tabindex="0" aria-label="' + (n ? (EN ? 'Make it day' : 'Maak het dag') : (EN ? 'Make it night' : 'Maak het nacht')) + '"><title>' + (EN ? 'Tap: day/night' : 'Tik: dag/nacht') + '</title><circle cx="520" cy="56" r="40" fill="transparent"/>'
      + (n ? '<circle cx="520" cy="56" r="34" fill="#cfd9ff" opacity=".12" filter="url(#gl)"/><circle cx="520" cy="56" r="20" fill="#eef2fb"/><circle cx="530" cy="49" r="18" fill="#0a1530"/>'
           : '<circle cx="520" cy="56" r="44" fill="url(#zongloed)"/><circle cx="520" cy="56" r="22" fill="#ffd84a"/><circle cx="520" cy="56" r="22" fill="none" stroke="#ffef9a" stroke-width="2"/>') + '</g>';
    o += '<text x="14" y="26" fill="' + (n ? '#cfe0ff' : '#0b2238') + '" font-size="16" font-family="ui-monospace,monospace">' + hhmm(nuT()) + '</text>';
    // horizon: eilandje in de verte
    o += '<path d="M0 252 Q40 240 90 246 T180 248 L180 258 L0 258 Z" fill="' + (n ? '#0b1630' : '#6f9a7a') + '" opacity=".8"/>';
    if (st.modus === 0) o += '<rect x="0" y="236" width="62" height="124" fill="' + (n ? '#2a313c' : '#7b8592') + '"/><rect x="0" y="232" width="62" height="6" fill="' + (n ? '#3a4350' : '#9aa4b0') + '"/><path d="M30 232 v-12 h10 v12" fill="#2b3340"/><rect x="27" y="216" width="16" height="6" rx="2" fill="#2b3340"/><path d="M38 222 Q66 236 90 204" stroke="#d9c39a" stroke-width="2.2" fill="none"/>';
    // verstaging + mast
    o += '<path d="M340 30 L526 190 M340 30 L86 198 M326 96 L340 30 L354 96 M326 96 L334 172 M354 96 L346 172" stroke="' + (n ? '#56637a' : '#4a5566') + '" stroke-width="1" fill="none"/>';
    o += '<rect x="337" y="28" width="6" height="146" rx="2" fill="' + (n ? '#8792a6' : '#c3cad4') + '" stroke="' + lijn + '" stroke-width="1"/><path d="M324 96 H356" stroke="' + lijn + '" stroke-width="2"/>';
    if (st.modus === 1) {
      o += '<path d="M336 40 Q262 104 158 156 L336 160 Z" fill="url(#zeil)" stroke="' + lijn + '" stroke-width="1.2"/><path d="M336 70 L222 128 M336 100 L190 142" stroke="' + lijn + '" stroke-opacity=".18" stroke-width="1"/>';
      o += '<path d="M344 46 L510 186 Q458 183 404 180 Q382 112 344 46 Z" fill="url(#zeil)" stroke="' + lijn + '" stroke-width="1.2"/>';
    } else o += '<rect x="160" y="156" width="176" height="9" rx="4" fill="' + (n ? '#3c4a66' : '#2f4a7a') + '"/>';
    o += '<path d="M158 162 H340" stroke="' + lijn + '" stroke-width="3"/>';
    // opbouw met ramen (die gloeien als het binnenlicht aan is)
    o += '<path d="M196 204 L212 178 Q216 172 226 172 H382 Q392 172 398 178 L418 204 Z" fill="url(#romp)" stroke="' + lijn + '" stroke-width="1.6"/>';
    [[232, 252], [272, 292], [322, 342], [362, 384]].forEach(function (w) { o += '<rect x="' + w[0] + '" y="182" width="' + (w[1] - w[0]) + '" height="9" rx="4.5" fill="' + (ietsAan ? kl : (n ? '#1a2538' : '#3b5f80')) + '" opacity="' + (ietsAan ? .92 : 1) + '" stroke="' + lijn + '" stroke-width="1"/>'; if (ietsAan && n) o += '<rect x="' + (w[0] - 6) + '" y="176" width="' + (w[1] - w[0] + 12) + '" height="21" rx="10" fill="' + kl + '" opacity=".25" filter="url(#gl)"/>'; });
    // romp
    o += '<path d="M80 200 C220 210 420 208 530 188 C512 222 494 248 470 262 L130 264 C106 256 90 236 84 218 Z" fill="url(#romp)" stroke="' + lijn + '" stroke-width="2"/>';
    o += '<g clip-path="url(#rompclip)"><path d="M70 246 C200 252 420 250 540 230 L540 240 C420 260 200 262 70 256 Z" fill="' + (n ? '#18243f' : '#1f3d6e') + '"/></g>';
    o += '<path d="M84 206 C220 216 420 214 528 194" stroke="' + (n ? '#3a5a8c' : '#2f6fb2') + '" stroke-width="2.4" fill="none"/>';
    o += '<path d="M86 198 L88 186 M86 186 H112" stroke="' + lijn + '" stroke-width="1.6" fill="none"/><path d="M526 190 L512 180 H496" stroke="' + lijn + '" stroke-width="1.6" fill="none"/>';
    // doorkijk in de kajuit
    o += '<rect x="168" y="207" width="276" height="50" rx="10" fill="' + (n ? '#151d2b' : '#26303f') + '" stroke="' + lijn + '" stroke-width="2"/>';
    o += '<g clip-path="url(#kajuit)">' + (binnenAan ? '<rect x="168" y="207" width="276" height="50" fill="' + kl + '" opacity="' + (i === 'rood' ? .26 : .34) + '"/>' : '');
    o += '<rect x="168" y="249" width="276" height="8" fill="url(#hout)"/><path d="M236 207 V249 M392 207 V249" stroke="#0d1420" stroke-width="3" opacity=".7"/>';
    var lampPunt = function (x, aan) { return '<rect x="' + (x - 5) + '" y="207" width="10" height="3" fill="#8b95a5"/>' + (aan ? '<path d="M' + x + ' 210 L' + (x - 26) + ' 249 H' + (x + 26) + ' Z" fill="' + kl + '" opacity=".22"/>' + '<circle cx="' + x + '" cy="212" r="7" fill="' + kl + '" opacity=".5" filter="url(#gl)"/><circle cx="' + x + '" cy="212" r="3.2" fill="' + kl + '"/>' : uitL(x, 212, 2.6)); };
    o += lampPunt(202, lamp.KOMBUIS) + lampPunt(314, lamp.SALON) + lampPunt(418, lamp.VOORPIEK);   // eigen knop: los van OVERIGE LAMPEN
    // kombuis: aanrecht, kraan (water) en waterkoker (230V)
    o += '<rect x="176" y="234" width="56" height="15" fill="#c9ced6"/><rect x="176" y="232" width="56" height="3" fill="#8d97a6"/><path d="M190 222 h10 v6" stroke="#aeb7c4" stroke-width="2.6" fill="none"/>';
    if (p.WATER) for (var w = 0; w < 3; w++) o += '<circle class="anim" cx="200" cy="229" r="1.7" fill="#7cc8ff" style="animation:druppel .9s ' + (w * .3) + 's infinite linear"/>';
    o += '<path d="M212 232 V221 Q212 217 216 217 H224 Q228 217 228 221 V232 Z" fill="#dfe4ea" stroke="#56657a"/><rect x="215" y="229" width="10" height="2" fill="' + (p['230V'] ? '#ff9b3d' : '#56657a') + '"/>';
    if (p['230V']) for (var k = 0; k < 3; k++) o += '<circle class="anim" cx="' + (216 + k * 4) + '" cy="214" r="2.6" fill="#fff" opacity=".7" style="animation:stoom 1.6s ' + (k * .4) + 's infinite"/>';
    // salon: bank, tafel met telefoon (USB), tv
    o += '<rect x="246" y="236" width="40" height="13" rx="3" fill="#3f5f8f"/><rect x="246" y="228" width="8" height="21" rx="3" fill="#3f5f8f"/><rect x="292" y="232" width="34" height="4" fill="url(#hout)"/><rect x="306" y="236" width="5" height="13" fill="#6b4527"/>';
    o += '<rect x="298" y="226" width="7" height="6" rx="1" fill="#111" stroke="#56657a" stroke-width=".8"/>' + (p.USB ? '<rect class="anim" x="299.5" y="227.5" width="4" height="3" fill="#3fd07c" style="animation:laad 1.4s infinite"/>' : '');
    o += '<rect x="340" y="216" width="38" height="24" rx="2" fill="#0a0f18" stroke="#56657a"/>' + (p.TV ? '<rect x="343" y="219" width="32" height="18" fill="#3a8ee6"/><path d="M347 233 l8 -8 l6 5 l6 -7 l7 10 z" fill="#bfe3ff"/>' : '');
    // voorpiek: kooi
    o += '<path d="M396 249 V236 H440 V249" fill="#3f5f8f"/><rect x="400" y="232" width="34" height="5" rx="2" fill="#e8e2d4"/>';
    o += '</g>';
    // buitenlichten
    if (lt[2] === 3) o += licht(340, 26, 3.8, '#ffffff', true) + '<path d="M340 26 l-8 -4" stroke="#ff4a3d" stroke-width="2.6"/><path d="M340 26 l8 -4" stroke="#3fd07c" stroke-width="2.6"/>';
    else o += lt[0] === 3 ? licht(340, 26, 4, '#ffffff', true) : uitL(340, 26, 3.2);
    o += lt[1] === 3 ? licht(344, 118, 3.6, '#ffffff', true) : uitL(344, 118, 2.8);
    o += lt[4] === 3 ? licht(506, 192, 3.4, '#3fd07c') + licht(516, 190, 3.4, '#ff4a3d') : uitL(506, 192, 2.6) + uitL(516, 190, 2.6);
    o += lt[3] === 3 ? licht(90, 192, 3.4, '#ffffff') : uitL(90, 192, 2.6);
    if (p.DEK) o += '<path d="M345 98 L272 202 H432 Z" fill="#fff6d0" opacity="' + (n ? .3 : .14) + '"/>' + licht(345, 98, 3, '#fff6d0');
    else o += uitL(345, 98, 2.4);
    // zee (over de onderkant van de romp), golfjes, reflecties
    o += '<rect y="258" width="600" height="102" fill="url(#zee)" opacity=".97"/>';
    o += '<path d="M120 264 C220 270 400 270 480 262" stroke="' + (n ? '#1d3558' : '#9fd0ee') + '" stroke-width="3" fill="none" opacity=".6"/>';
    for (var g = 0; g < 7; g++) o += '<path d="M' + ((g * 113) % 560) + ' ' + (280 + g * 11) + ' q12 -4 24 0 t24 0" stroke="#fff" stroke-opacity="' + (n ? .1 : .3) + '" fill="none"/>';
    refl.forEach(function (r) { o += '<ellipse cx="' + r[0] + '" cy="300" rx="5" ry="34" fill="' + r[1] + '" opacity=".35" filter="url(#vaag)"/>'; });
    if (ietsAan && n) o += '<ellipse cx="308" cy="290" rx="90" ry="10" fill="' + kl + '" opacity=".12" filter="url(#vaag)"/>';
    if (st.modus === 3) o += '<path d="M524 194 Q540 240 556 300 L570 340" stroke="#9aa6b6" stroke-width="2" stroke-dasharray="3 3" fill="none"/><g transform="translate(570 340)" stroke="#9aa6b6" stroke-width="2.5" fill="none"><path d="M0 -12 V8"/><path d="M-8 2 Q0 12 8 2"/></g>';
    if (st.modus === 2) for (var b = 0; b < 6; b++) o += '<circle class="anim" cx="' + (118 - b * 5) + '" cy="' + (266 + (b % 2) * 5) + '" r="' + (2.5 + b % 3) + '" fill="#fff" opacity=".7" style="animation:bel 1.2s ' + (b * .2) + 's infinite linear"/>';
    if (st.modus === 1 || st.modus === 2) o += '<path d="M470 262 q30 4 70 -2 M130 266 q-40 6 -100 2" stroke="#fff" stroke-opacity=".5" stroke-width="1.5" fill="none"/>';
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
