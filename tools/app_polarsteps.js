// Polarsteps-import voor het logboek van BKOS Online connect (Tijdkompas-taak "BKOS - Logboek", fase 4).
// Leest de officiële data-export van Polarsteps (user_data.zip, of losse trip.json + locations.json) helemaal in
// de browser: er gaat niets naar een server en we loggen nergens in. Formaat: docs/POLARSTEPS.md.
// Per reis: etappes = van de ene stap naar de volgende. Slim voorgekozen als VAARETAPPE op snelheid uit de
// GPS-track (boot: rustig en gelijkmatig, geen auto- of vliegsnelheden), havens in de buurt van begin/eind en
// woorden in de staptekst. Daarna zelf aan- of uitvinken; de gekozen etappes komen als tocht in het logboek met
// de GPS-track (bron Polarsteps). Nauwkeurigheid: Polarsteps zet die niet in de export, dus "onbekend".
(function(){
  'use strict';
  var ROOT = (typeof window !== 'undefined') ? window : globalThis;

  // ── Zip lezen (alleen de .json-bestanden; foto's blijven onaangeroerd) ─────────────────────
  // Centrale directory lezen met File.slice, dus ook een export van een paar GB laadt niet in het geheugen.
  function u16(d, o){ return d.getUint16(o, true); }
  function u32(d, o){ return d.getUint32(o, true); }
  function leesBlok(f, van, tot){ return f.slice(van, tot).arrayBuffer().then(function(b){ return new DataView(b); }); }
  function zipJsonBestanden(f, filter){
    var lengte = f.size, staart = Math.min(lengte, 65536 + 22);
    return leesBlok(f, lengte - staart, lengte).then(function(d){
      var eocd = -1;
      for (var i = d.byteLength - 22; i >= 0; i--) if (u32(d, i) === 0x06054b50) { eocd = i; break; }
      if (eocd < 0) throw new Error('Dit is geen geldig zip-bestand.');
      var n = u16(d, eocd + 10), cdGrootte = u32(d, eocd + 12), cdStart = u32(d, eocd + 16);
      if (cdStart === 0xffffffff || n === 0xffff) return zip64(f, d, eocd).then(function(z){ return cd(f, z.start, z.grootte, z.n, filter); });
      return cd(f, cdStart, cdGrootte, n, filter);
    });
  }
  function zip64(f, d, eocd){   // grote export (> 4 GB): ZIP64-locator vlak voor de EOCD
    var loc = eocd - 20;
    if (loc < 0 || u32(d, loc) !== 0x07064b50) throw new Error('Zip64 zonder locator');
    var off = Number(d.getBigUint64(loc + 8, true));
    return leesBlok(f, off, off + 56).then(function(e){
      if (u32(e, 0) !== 0x06064b50) throw new Error('Zip64-kop niet gevonden');
      return { n: Number(e.getBigUint64(32, true)), grootte: Number(e.getBigUint64(40, true)), start: Number(e.getBigUint64(48, true)) };
    });
  }
  function cd(f, start, grootte, n, filter){
    return leesBlok(f, start, start + grootte).then(function(d){
      var lijst = [], o = 0, dec = new TextDecoder('utf-8');
      for (var i = 0; i < n && o + 46 <= d.byteLength; i++) {
        if (u32(d, o) !== 0x02014b50) break;
        var methode = u16(d, o + 10), comp = u32(d, o + 20), ruw = u32(d, o + 24);
        var nl = u16(d, o + 28), el = u16(d, o + 30), cl = u16(d, o + 32), lokaal = u32(d, o + 42);
        var naam = dec.decode(new Uint8Array(d.buffer, d.byteOffset + o + 46, nl));
        if (comp === 0xffffffff || ruw === 0xffffffff || lokaal === 0xffffffff) {   // zip64-extra veld
          var x = o + 46 + nl, xe = x + el;
          while (x + 4 <= xe) {
            var id = u16(d, x), sz = u16(d, x + 2), p = x + 4;
            if (id === 1) {
              if (ruw === 0xffffffff) { ruw = Number(d.getBigUint64(p, true)); p += 8; }
              if (comp === 0xffffffff) { comp = Number(d.getBigUint64(p, true)); p += 8; }
              if (lokaal === 0xffffffff) { lokaal = Number(d.getBigUint64(p, true)); }
            }
            x += 4 + sz;
          }
        }
        if (filter(naam)) lijst.push({ naam: naam, methode: methode, comp: comp, lokaal: lokaal });
        o += 46 + nl + el + cl;
      }
      return lijst;
    });
  }
  function zipLees(f, e){
    return leesBlok(f, e.lokaal, e.lokaal + 30).then(function(h){
      var begin = e.lokaal + 30 + u16(h, 26) + u16(h, 28);
      var blob = f.slice(begin, begin + e.comp);
      if (e.methode === 0) return blob.text();
      if (e.methode !== 8) throw new Error('Onbekende zip-compressie in ' + e.naam);
      if (typeof DecompressionStream === 'undefined') throw new Error('Deze browser kan geen zip uitpakken. Pak de zip zelf uit en kies de trip.json- en locations.json-bestanden.');
      return new Response(blob.stream().pipeThrough(new DecompressionStream('deflate-raw'))).text();
    });
  }

  // ── Bestanden → reizen ─────────────────────────────────────────────────────────────────────
  // Sleutel per reis = de map waar trip.json in staat (trip/<naam>_<id>/).
  function mapVan(pad){ var i = pad.lastIndexOf('/'); return i < 0 ? '' : pad.slice(0, i); }
  function leesBestanden(files){
    var per = {}, taken = [];
    Array.prototype.forEach.call(files, function(f){
      var nm = (f.webkitRelativePath || f.name || '').toLowerCase();
      if (/\.zip$/.test(nm)) {
        taken.push(zipJsonBestanden(f, function(n){ return /(^|\/)(trip|locations)\.json$/i.test(n); }).then(function(lijst){
          return Promise.all(lijst.map(function(e){
            return zipLees(f, e).then(function(t){ var k = mapVan(e.naam), b = e.naam.split('/').pop().toLowerCase(); (per[k] = per[k] || {})[b] = t; });
          }));
        }));
      } else if (/(trip|locations)\.json$/.test(nm)) {
        // Losse bestanden: map uit webkitRelativePath, anders per paar op volgorde van kiezen
        var k = f.webkitRelativePath ? mapVan(f.webkitRelativePath) : 'los';
        taken.push(f.text().then(function(t){ (per[k] = per[k] || {})[/trip\.json$/.test(nm) ? 'trip.json' : 'locations.json'] = t; }));
      }
    });
    return Promise.all(taken).then(function(){
      var reizen = [];
      Object.keys(per).forEach(function(k){
        var p = per[k]; if (!p['trip.json']) return;
        try {
          var trip = JSON.parse(p['trip.json']), loc = p['locations.json'] ? JSON.parse(p['locations.json']) : { locations: [] };
          reizen.push(analyseer(trip, loc.locations || []));
        } catch(e){ /* kapot bestand: overslaan */ }
      });
      if (!reizen.length) throw new Error('Geen Polarsteps-reis gevonden. Kies de user_data.zip uit de export van Polarsteps (of trip.json + locations.json uit een map trip/...).');
      return reizen.sort(function(a, b){ return (b.start || 0) - (a.start || 0); });
    });
  }

  // ── Analyse: etappes en de vaarkans ────────────────────────────────────────────────────────
  function afstand(a, b){   // meter
    var r = Math.PI / 180, f1 = a.lat * r, f2 = b.lat * r, dl = (b.lon - a.lon) * r * Math.cos((f1 + f2) / 2);
    return 6371000 * Math.sqrt(dl * dl + (f2 - f1) * (f2 - f1));
  }
  var VAAR_WOORDEN = /(jacht)?haven|marina|zeil|gezeild|vaar|varen|gevaren|boot|sluis|anker|geankerd|kotter|sloep|wad|zee|meer|motor(en|de)|getij|stroming|knopen|mijl|bft|beaufort|harbou?r|sail|boat|anchor|lock|port\b/i;
  var LAND_WOORDEN = /auto|trein|bus\b|vlieg|vlucht|fiets|gefietst|wandel|gelopen|lopen|hike|drive|train|flight|plane|bike/i;
  function havenBij(p, havens){
    var best = null, bd = 1e12;
    (havens || []).forEach(function(h){ var d = afstand(p, { lat: h[1], lon: h[2] }); if (d < bd) { bd = d; best = h[0]; } });
    return bd < 3000 ? best : null;   // haven-coördinaten zijn grof (2 decimalen)
  }
  function analyseer(trip, punten){
    var stappen = (trip.all_steps || trip.steps || []).filter(function(s){ return !s.is_deleted && s.location && s.start_time; })
      .sort(function(a, b){ return a.start_time - b.start_time; });
    var pts = punten.filter(function(p){ return p && isFinite(p.lat) && isFinite(p.lon) && p.time; })
      .sort(function(a, b){ return a.time - b.time; });
    var havens = ROOT.BKOS_HAVENS || [];
    var etappes = [];
    for (var i = 0; i + 1 < stappen.length; i++) {
      var a = stappen[i], b = stappen[i + 1];
      var t0 = a.end_time || a.start_time, t1 = b.start_time;
      var seg = pts.filter(function(p){ return p.time >= t0 - 60 && p.time <= t1 + 60; });
      var la = { lat: a.location.lat, lon: a.location.lon }, lb = { lat: b.location.lat, lon: b.location.lon };
      var e = { id: String(a.id) + '_' + String(b.id), van: stap(a), naar: stap(b), t0: t0, t1: t1, punten: seg.length,
                rechtlijn_km: afstand(la, lb) / 1000 };
      // Snelheden tussen opeenvolgende punten (alleen waar hij echt beweegt)
      var weg = 0, rijdend = 0, snel = [];
      for (var j = 1; j < seg.length; j++) {
        var d = afstand(seg[j - 1], seg[j]), dt = seg[j].time - seg[j - 1].time;
        weg += d;
        if (dt > 0 && dt < 3 * 3600 && d > 30) { var v = d / dt * 3.6; snel.push(v); rijdend += dt; }
      }
      snel.sort(function(x, y){ return x - y; });
      e.track_km = weg / 1000;
      e.mediaan_kmu = snel.length ? snel[Math.floor(snel.length / 2)] : null;
      e.p90_kmu = snel.length ? snel[Math.floor(snel.length * 0.9)] : null;
      e.gem_kmu = rijdend > 0 ? (weg / 1000) / (rijdend / 3600) : null;
      e.haven_van = havenBij(la, havens); e.haven_naar = havenBij(lb, havens);
      var tekst = [b.display_name, b.name, b.description, a.description].join(' ');
      e.vaarwoord = (tekst.match(VAAR_WOORDEN) || [null])[0];
      e.landwoord = (tekst.match(LAND_WOORDEN) || [null])[0];
      oordeel(e);
      etappes.push(e);
    }
    return { id: String(trip.id || trip.uuid || trip.slug || trip.name), naam: trip.name || trip.slug || 'Reis',
             start: trip.start_date || (stappen[0] && stappen[0].start_time) || 0, eind: trip.end_date || 0,
             km: trip.total_km || 0, stappen: stappen.length, punten: pts.length, etappes: etappes, track: pts };
  }
  function stap(s){ return { id: s.id, naam: s.display_name || s.name || (s.location && s.location.name) || '', plaats: (s.location && s.location.name) || '',
                             land: (s.location && (s.location.country_code || s.location.detail)) || '', lat: s.location.lat, lon: s.location.lon,
                             tijd: s.start_time, tekst: s.description || '' }; }
  // Score: > 0 = vaaretappe voorkiezen. Elke reden komt in e.redenen (zichtbaar in de lijst).
  function oordeel(e){
    var s = 0, r = [];
    var p90 = e.p90_kmu, med = e.mediaan_kmu;
    if (p90 != null) {
      if (p90 > 60) { s -= 4; r.push('snel (' + Math.round(p90) + ' km/u): auto, trein of vliegtuig'); }
      else if (p90 > 35) { s -= 2; r.push('te snel voor een boot (' + Math.round(p90) + ' km/u)'); }
      else if (med != null && med >= 3 && p90 <= 30) { s += 2; r.push('bootsnelheid (± ' + Math.round(med) + ' km/u, ' + (med / 1.852).toFixed(1) + ' kn)'); }
      else if (med != null && med < 3) { s -= 1; r.push('heel langzaam (lopen of stil)'); }
    } else r.push('geen GPS-punten in deze etappe');
    if (e.rechtlijn_km < 2) { s -= 2; r.push('nauwelijks verplaatst'); }
    if (e.haven_van || e.haven_naar) { s += (e.haven_van && e.haven_naar) ? 2 : 1; r.push('haven: ' + [e.haven_van, e.haven_naar].filter(Boolean).join(' → ')); }
    if (e.vaarwoord) { s += 1; r.push('"' + e.vaarwoord + '" in de tekst'); }
    if (e.landwoord) { s -= 1; r.push('"' + e.landwoord + '" in de tekst'); }
    if (e.rechtlijn_km > 250) { s -= 2; r.push('meer dan 250 km in één etappe'); }
    e.score = s; e.redenen = r; e.vaar = s > 0;
  }

  // Track van een etappe terugbrengen tot hooguit max punten (gelijk verdeeld, begin en eind blijven)
  function dun(pts, max){
    if (pts.length <= max) return pts.slice();
    var u = [], stap = (pts.length - 1) / (max - 1);
    for (var i = 0; i < max; i++) u.push(pts[Math.round(i * stap)]);
    return u;
  }
  // Etappe → tocht in het logboek (zelfde vorm als vanBoot in app_logboek.js, bron 'polarsteps')
  function naarTocht(reis, e, boot){
    var seg = reis.track.filter(function(p){ return p.time >= e.t0 - 60 && p.time <= e.t1 + 60; });
    var spoor = dun(seg, 600).map(function(p){ return [Math.round(p.lat * 1e5) / 1e5, Math.round(p.lon * 1e5) / 1e5, Math.round(p.time)]; });
    var vertrek = seg.length ? Math.round(seg[0].time) : Math.round(e.t0), aankomst = seg.length ? Math.round(seg[seg.length - 1].time) : Math.round(e.t1);
    return { uid: 'ps' + reis.id + '_' + e.id, boot: boot || '', bron: 'polarsteps', vertrek: vertrek, aankomst: aankomst, motor_min: 0,
      van: { ssid: '', plaats: e.van.plaats || e.van.naam, lat: e.van.lat, lon: e.van.lon }, naar: { ssid: '', plaats: e.naar.plaats || e.naar.naam, lat: e.naar.lat, lon: e.naar.lon },
      tussen: [], titel: e.naar.naam && e.naar.naam !== e.naar.plaats ? e.naar.naam : '', notitie: '', media: [],
      track: spoor, track_bron: 'Polarsteps', track_nauwk: null, afstand_km: Math.round(e.track_km * 10) / 10,
      polarsteps: { reis: reis.naam, reis_id: reis.id, van_stap: e.van.id, naar_stap: e.naar.id, tekst: e.naar.tekst || '' },
      gewijzigd: Date.now() };
  }
  function gpx(t){   // GPX 1.1 van een tocht met track
    var x = function(s){ return String(s).replace(/[<>&"]/g, function(c){ return { '<': '&lt;', '>': '&gt;', '&': '&amp;', '"': '&quot;' }[c]; }); };
    var h = '<?xml version="1.0" encoding="UTF-8"?>\n<gpx version="1.1" creator="BKOS logboek" xmlns="http://www.topografix.com/GPX/1/1">\n<trk><name>' +
      x(t.titel || ((t.van.plaats || '') + ' - ' + (t.naar.plaats || ''))) + '</name><trkseg>\n';
    (t.track || []).forEach(function(p){ h += '<trkpt lat="' + p[0] + '" lon="' + p[1] + '">' + (p[2] ? '<time>' + new Date(p[2] * 1000).toISOString() + '</time>' : '') + '</trkpt>\n'; });
    return h + '</trkseg></trk>\n</gpx>\n';
  }

  ROOT.BKOS_PS = { leesBestanden: leesBestanden, analyseer: analyseer, naarTocht: naarTocht, gpx: gpx, _afstand: afstand };
})();
