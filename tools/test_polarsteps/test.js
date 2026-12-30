// Test van de Polarsteps-analyse (tools/app_polarsteps.js) met een nagebootste reis:
// Harlingen -> Terschelling gevaren (±6 kn), Terschelling -> Vlieland gevaren, Vlieland -> Amsterdam (veerboot+auto, snel),
// en een stap die nauwelijks verplaatst. Gebruik: node tools/test_polarsteps/test.js
const path = require('path');
globalThis.BKOS_HAVENS = [['Harlingen', 53.17, 5.41], ['Terschelling', 53.36, 5.22], ['Vlieland', 53.30, 5.09]];
require(path.join(__dirname, '..', 'app_polarsteps.js'));
const PS = globalThis.BKOS_PS;
let fout = 0;
function ok(c, t){ console.log((c ? 'OK   ' : 'FOUT ') + t); if (!c) fout++; }
const T0 = 1751360400;   // 1 jul 2025 09:00 UTC
function lijn(a, b, t0, t1, n){ const u = []; for (let i = 0; i <= n; i++) { const f = i / n; u.push({ lat: a[0] + (b[0] - a[0]) * f, lon: a[1] + (b[1] - a[1]) * f, time: t0 + (t1 - t0) * f }); } return u; }
const H = [53.175, 5.415], TS = [53.362, 5.218], VL = [53.296, 5.088], AMS = [52.37, 4.90], AMS2 = [52.372, 4.905];
const stap = (id, naam, ll, t, desc) => ({ id, display_name: naam, description: desc || '', start_time: t, end_time: null, is_deleted: false,
  location: { name: naam, detail: 'Nederland', country_code: 'NL', lat: ll[0], lon: ll[1] } });
const trip = { id: 777, name: 'Wadden 2025', start_date: T0, end_date: T0 + 5 * 86400, total_km: 200,
  all_steps: [ stap(1, 'Harlingen', H, T0), stap(2, 'Terschelling', TS, T0 + 6 * 3600, 'Mooi gezeild, 4 bft'),
               stap(3, 'Vlieland', VL, T0 + 86400 + 5 * 3600), stap(4, 'Amsterdam', AMS, T0 + 3 * 86400 + 4 * 3600, 'Met de auto naar huis'),
               stap(5, 'Amsterdam centrum', AMS2, T0 + 3 * 86400 + 8 * 3600) ] };
// Harlingen->Terschelling: ±27 km in 5 u (±5,5 km/u); Terschelling->Vlieland ±10 km in 3 u; Vlieland->Amsterdam ±110 km in 1,5 u
const pts = [].concat(lijn(H, TS, T0 + 600, T0 + 5 * 3600, 150), lijn(TS, VL, T0 + 86400 + 3600, T0 + 86400 + 4 * 3600, 90),
                      lijn(VL, AMS, T0 + 3 * 86400, T0 + 3 * 86400 + 5400, 90), lijn(AMS, AMS2, T0 + 3 * 86400 + 6 * 3600, T0 + 3 * 86400 + 7 * 3600, 20));
const r = PS.analyseer(trip, pts);
ok(r.etappes.length === 4, '4 etappes uit 5 stappen (' + r.etappes.length + ')');
const [e1, e2, e3, e4] = r.etappes;
ok(e1.vaar, 'Harlingen -> Terschelling als vaaretappe (' + e1.redenen.join('; ') + ')');
ok(e1.haven_van === 'Harlingen' && e1.haven_naar === 'Terschelling', 'havens herkend bij begin en eind');
ok(Math.abs(e1.mediaan_kmu - 5.5) < 1, 'snelheid ±5,5 km/u (' + e1.mediaan_kmu.toFixed(1) + ')');
ok(e2.vaar, 'Terschelling -> Vlieland als vaaretappe');
ok(!e3.vaar, 'Vlieland -> Amsterdam (snel) geen vaaretappe (' + e3.redenen.join('; ') + ')');
ok(!e4.vaar, 'Amsterdam -> centrum (nauwelijks verplaatst) geen vaaretappe');
const t = PS.naarTocht(r, e1, 'GLORY');
ok(t.uid === 'ps777_1_2' && t.bron === 'polarsteps', 'tocht met vaste uid en bron polarsteps');
ok(t.track.length > 100 && t.track.length <= 600, 'track meegenomen (' + t.track.length + ' punten)');
ok(t.vertrek === T0 + 600 && t.aankomst === T0 + 5 * 3600, 'vertrek/aankomst uit de track');
ok(t.track_nauwk === null, 'nauwkeurigheid eerlijk onbekend');
ok(Math.abs(t.afstand_km - 23) < 3, 'afstand volgens track ±23 km (' + t.afstand_km + ')');
ok(/<trkpt lat="53.175" lon="5.415"><time>2025-07-01T09:10:00.000Z<\/time>/.test(PS.gpx(t)), 'GPX met tijden');
// Lange track wordt uitgedund tot 600 punten, begin en eind blijven
const r2 = PS.analyseer(trip, lijn(H, TS, T0 + 600, T0 + 5 * 3600, 5000));
const t2 = PS.naarTocht(r2, r2.etappes[0], '');
ok(t2.track.length === 600 && t2.track[0][2] === T0 + 600 && t2.track[599][2] === T0 + 5 * 3600, 'uitdunnen naar 600 punten');
// Zonder GPS-punten: alleen op havens/tekst
const r3 = PS.analyseer(trip, []);
ok(r3.etappes[0].vaar && r3.etappes[0].redenen.some(x => /geen GPS/.test(x)), 'zonder track: haven + tekst beslissen');
console.log(fout ? fout + ' fout(en)' : 'alles groen');
process.exit(fout ? 1 : 0);
