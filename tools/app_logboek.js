// BKOS logboek (BKOS Online connect) — tochten van de boordcomputer + eigen tekst, foto's, filmpjes en bestanden.
// Wordt door tools/maak_app.py in app/index.html gezet (alleen in de app op github.io: Google Drive kan niet
// vanaf de http-pagina op de boordcomputer). Opslag: Google Drive van de ingelogde gebruiker, scope drive.file
// (de app ziet alleen wat hij zelf maakte): map "BKOS Logboek" met logboek.json + per tocht een submap met media.
// Offline: IndexedDB-cache (lezen) + wachtrij (wijzigingen en uploads gaan zodra er internet en Drive-toegang is).
// Gegevens van de boot: {"t":"tocht_get"} → {"t":"tochten",...}, push {"t":"tocht_nieuw",...} (firmware tocht.cpp).
(function(){
  'use strict';
  var SCOPE = 'https://www.googleapis.com/auth/drive.file';
  var API = 'https://www.googleapis.com/drive/v3', UPL = 'https://www.googleapis.com/upload/drive/v3';
  var MAP_NAAM = 'BKOS Logboek', BESTAND = 'logboek.json';
  var GROOT_WAARSCHUW = 300 * 1024 * 1024, GROOT_MAX = 5 * 1024 * 1024 * 1024, CHUNK = 8 * 1024 * 1024;
  var WACHTRIJ_MAX = 200 * 1024 * 1024;   // grotere bestanden niet in de offline-wachtrij (opslag browser)
  var SOORT = {1:'haven vastgelegd', 2:'vertrokken', 3:'aangekomen (tocht)', 4:'terug zonder tocht', 5:'privé-hotspot',
               6:'open WiFi gebruikt', 7:'IP-plaats gewijzigd', 8:'nieuw netwerk gezien', 9:'langsgevaren (vervallen)',
               10:'grote verplaatsing'};
  var BRON = ['', 'IP-locatie', 'telefoon', 'eerder gemeten', 'GPS'];
  var AUTOLOG_MAX = 1500;   // WiFi-sessies/posities in logboek.json (nieuwste blijven)
  var ROOT = window.BKOS_LB_TEST || null;   // alleen in de headless test (token zonder Google-popup)
  // De app vervangt window.fetch zodra er een boot verbonden is (fetchUit); Drive gebruikt de echte.
  var fetchD = function(u, o){ return ((ROOT && ROOT.fetch) || window.BKOS_FETCH_ECHT || window.fetch)(u, o); };

  var LB = { tochten: {}, gebeurtenissen: {}, autolog: {}, posities: {}, gewijzigd: 0 }, vuil = false, bezig = false, uploads = [];
  var toonRitjes = false, posTimer = null;
  var huidig = null, tab = 'tochten', socket = null, laatsteBoot = { naam: '', id: '' };
  function $(i){ return document.getElementById(i); }
  function esc(t){ return String(t == null ? '' : t).replace(/[&<>"']/g, function(c){ return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]; }); }
  function nu(){ return Date.now(); }

  // ── IndexedDB ────────────────────────────────────────────────────────────
  var dbP = null;
  function db(){
    if (dbP) return dbP;
    dbP = new Promise(function(ok, nee){
      if (!window.indexedDB) { nee(new Error('geen IndexedDB')); return; }
      var r = indexedDB.open('bkos_logboek', 1);
      r.onupgradeneeded = function(){
        var d = r.result;
        if (!d.objectStoreNames.contains('kv')) d.createObjectStore('kv');
        if (!d.objectStoreNames.contains('wachtrij')) d.createObjectStore('wachtrij', { keyPath: 'id', autoIncrement: true });
        if (!d.objectStoreNames.contains('cache')) d.createObjectStore('cache');
      };
      r.onsuccess = function(){ ok(r.result); };
      r.onerror = function(){ nee(r.error); };
    });
    return dbP;
  }
  function idb(store, modus, f){
    return db().then(function(d){ return new Promise(function(ok, nee){
      var tx = d.transaction(store, modus), st = tx.objectStore(store), res;
      var r = f(st); if (r) r.onsuccess = function(){ res = r.result; };
      tx.oncomplete = function(){ ok(res); }; tx.onerror = function(){ nee(tx.error); }; tx.onabort = function(){ nee(tx.error); };
    }); });
  }
  function kvLees(k){ return idb('kv', 'readonly', function(s){ return s.get(k); }).catch(function(){ return null; }); }
  function kvZet(k, v){ return idb('kv', 'readwrite', function(s){ return s.put(v, k); }).catch(function(){}); }

  // ── Google Drive-toegang (Firebase Google-login met extra scope drive.file) ──
  var TOK_LS = 'bkos_lb_drive';
  function tokLees(){ try { var t = JSON.parse(localStorage.getItem(TOK_LS) || 'null'); return (t && t.exp > nu() + 60000) ? t.tok : null; } catch(e){ return null; } }
  function tokZet(tok, sec){ try { localStorage.setItem(TOK_LS, JSON.stringify({ tok: tok, exp: nu() + (sec || 3300) * 1000 })); } catch(e){} }
  function tokWeg(){ try { localStorage.removeItem(TOK_LS); } catch(e){} }
  function auth(){ return (window.firebase && firebase.apps && firebase.apps.length) ? firebase.auth() : null; }
  function provider(){
    var p = new firebase.auth.GoogleAuthProvider(); p.addScope(SCOPE);
    var a = auth(), u = a && a.currentUser; if (u && u.email) p.setCustomParameters({ login_hint: u.email });
    return p;
  }
  function vanCredential(r){
    var c = r && r.credential, t = c && c.accessToken;
    if (t) { tokZet(t, 3300); return t; }
    throw new Error('Google gaf geen toegang tot Drive (toestemming geweigerd?)');
  }
  // Interactief = na een tik (popup mag). Zonder geldige toegang en niet interactief: fout 'koppelen'.
  function driveKoppel(){
    if (ROOT && ROOT.token) { tokZet(ROOT.token, 3300); return Promise.resolve(ROOT.token); }
    var a = auth(); if (!a) return Promise.reject(new Error('Google-inlog is niet beschikbaar'));
    var p = provider();
    var pr = a.currentUser ? a.currentUser.reauthenticateWithPopup(p) : a.signInWithPopup(p);
    return pr.then(vanCredential, function(e){
      if (e && e.code === 'auth/popup-blocked') {
        try { sessionStorage.setItem('bkos_lb_redirect', '1'); } catch(x){}
        return a.currentUser ? a.currentUser.reauthenticateWithRedirect(p) : a.signInWithRedirect(p);
      }
      if (e && e.code === 'auth/user-mismatch') throw new Error('Kies hetzelfde Google-account als waarmee je bent ingelogd.');
      throw e;
    });
  }
  function token(){
    var t = tokLees(); if (t) return Promise.resolve(t);
    if (ROOT && ROOT.token) { tokZet(ROOT.token, 3300); return Promise.resolve(ROOT.token); }
    var e = new Error('Google Drive koppelen nodig'); e.koppelen = true; return Promise.reject(e);
  }
  function dfetch(url, opt){
    opt = opt || {};
    return token().then(function(t){
      var h = opt.headers || {}; h.Authorization = 'Bearer ' + t; opt.headers = h;
      return fetchD(url, opt);
    }).then(function(r){
      if (r.status === 401) { tokWeg(); var e = new Error('Drive-toegang verlopen'); e.koppelen = true; throw e; }
      if (r.status === 403) return r.text().then(function(x){
        var e = new Error(/accessNotConfigured|SERVICE_DISABLED|has not been used/.test(x)
          ? 'De Google Drive API staat nog niet aan in het Google-project (zie de uitleg van Brendan-taak).'
          : (/insufficient|scope/i.test(x) ? 'Geen Drive-toestemming: koppel Drive opnieuw en zet het vinkje aan.' : 'Drive weigert (' + r.status + ')'));
        if (/insufficient|scope/i.test(x)) { tokWeg(); e.koppelen = true; }
        throw e;
      });
      return r;
    });
  }
  function djson(url, opt){ return dfetch(url, opt).then(function(r){ if (!r.ok) throw new Error('Drive ' + r.status); return r.json(); }); }

  var mapId = null, bestandId = null;
  function zoek(q){ return djson(API + '/files?spaces=drive&fields=files(id,name,modifiedTime)&q=' + encodeURIComponent(q)); }
  function maakMap(naam, ouder){
    return djson(API + '/files?fields=id', { method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ name: naam, mimeType: 'application/vnd.google-apps.folder', parents: ouder ? [ouder] : undefined }) }).then(function(f){ return f.id; });
  }
  function hoofdmap(){
    if (mapId) return Promise.resolve(mapId);
    try { mapId = localStorage.getItem('bkos_lb_map') || null; } catch(e){}
    if (mapId) return Promise.resolve(mapId);
    return zoek("name='" + MAP_NAAM + "' and mimeType='application/vnd.google-apps.folder' and trashed=false").then(function(r){
      if (r.files && r.files.length) return r.files[0].id;
      return maakMap(MAP_NAAM, null);
    }).then(function(id){ mapId = id; try { localStorage.setItem('bkos_lb_map', id); } catch(e){} return id; });
  }
  function logboekBestand(){
    if (bestandId) return Promise.resolve(bestandId);
    return hoofdmap().then(function(m){
      return zoek("name='" + BESTAND + "' and '" + m + "' in parents and trashed=false");
    }).then(function(r){ bestandId = (r.files && r.files.length) ? r.files[0].id : null; return bestandId; });
  }
  function driveLees(){
    return logboekBestand().then(function(id){
      if (!id) return null;
      return dfetch(API + '/files/' + id + '?alt=media').then(function(r){
        if (r.status === 404) { bestandId = null; return null; }
        if (!r.ok) throw new Error('Drive ' + r.status); return r.json();
      });
    });
  }
  function driveSchrijf(obj){
    var body = JSON.stringify(obj);
    return logboekBestand().then(function(id){
      if (id) return djson(UPL + '/files/' + id + '?uploadType=media&fields=id', { method: 'PATCH', headers: { 'Content-Type': 'application/json' }, body: body });
      var grens = 'bkoslb' + Math.random().toString(36).slice(2);
      var meta = JSON.stringify({ name: BESTAND, parents: [mapId], mimeType: 'application/json' });
      var multi = '--' + grens + '\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n' + meta + '\r\n--' + grens +
                  '\r\nContent-Type: application/json\r\n\r\n' + body + '\r\n--' + grens + '--';
      return djson(UPL + '/files?uploadType=multipart&fields=id', { method: 'POST', headers: { 'Content-Type': 'multipart/related; boundary=' + grens }, body: multi })
        .then(function(f){ bestandId = f.id; return f; });
    });
  }

  // ── Samenvoegen (meerdere apparaten / offline gewerkt) ────────────────────
  function samenvoeg(a, b){   // b in a; per tocht wint de nieuwste wijziging, media en gebeurtenissen worden opgeteld
    a = a || { tochten: {}, gebeurtenissen: {} }; b = b || { tochten: {}, gebeurtenissen: {} };
    var u = { versie: 1, tochten: {}, gebeurtenissen: {}, gewijzigd: Math.max(a.gewijzigd || 0, b.gewijzigd || 0) };
    var ids = {}; Object.keys(a.tochten || {}).concat(Object.keys(b.tochten || {})).forEach(function(k){ ids[k] = 1; });
    Object.keys(ids).forEach(function(k){
      var x = (a.tochten || {})[k], y = (b.tochten || {})[k];
      if (!x || !y) { u.tochten[k] = JSON.parse(JSON.stringify(x || y)); return; }
      var w = (y.gewijzigd || 0) > (x.gewijzigd || 0) ? y : x, o = w === x ? y : x;
      var t = JSON.parse(JSON.stringify(w)), m = {};
      (t.media || []).forEach(function(f){ m[f.id] = 1; });
      (o.media || []).forEach(function(f){ if (!m[f.id] && !(t.mediaWeg || []).includes(f.id)) t.media.push(f); });
      if (!t.map && o.map) t.map = o.map;
      u.tochten[k] = t;
    });
    [a.gebeurtenissen || {}, b.gebeurtenissen || {}].forEach(function(g){ Object.keys(g).forEach(function(k){ u.gebeurtenissen[k] = g[k]; }); });
    // Autolog (0.2.261230.1): WiFi-sessies en posities, per sleutel; bij dezelfde sessie wint de langste duur
    u.autolog = {}; u.posities = {};
    [a.autolog || {}, b.autolog || {}].forEach(function(g){ Object.keys(g).forEach(function(k){
      var o = u.autolog[k]; if (!o || (g[k].d || 0) >= (o.d || 0)) u.autolog[k] = g[k]; }); });
    [a.posities || {}, b.posities || {}].forEach(function(g){ Object.keys(g).forEach(function(k){ u.posities[k] = g[k]; }); });
    [['autolog', 'b'], ['posities', 't']].forEach(function(x){
      var m = u[x[0]], ks = Object.keys(m); if (ks.length <= AUTOLOG_MAX) return;
      ks.sort(function(p, q){ return (m[q][x[1]] || 0) - (m[p][x[1]] || 0); });
      ks.slice(AUTOLOG_MAX).forEach(function(k){ delete m[k]; });
    });
    var gk = Object.keys(u.gebeurtenissen);
    if (gk.length > 600) {   // alleen de nieuwste 600 bewaren
      gk.sort(function(p, q){ return (u.gebeurtenissen[q].t || 0) - (u.gebeurtenissen[p].t || 0); });
      gk.slice(600).forEach(function(k){ delete u.gebeurtenissen[k]; });
    }
    return u;
  }

  // ── Status + opslaan ──────────────────────────────────────────────────────
  var status = '', statusFout = false;
  function zetStatus(t, fout){ status = t; statusFout = !!fout; var e = $('lbStatus'); if (e) { e.textContent = t; e.className = fout ? 'fout' : ''; } koppelKnop(); }
  function koppelKnop(){
    var k = $('lbKoppel'); if (!k) return;
    k.style.display = (!tokLees() && !(ROOT && ROOT.token)) ? '' : 'none';
  }
  function bewaarLokaal(){ return kvZet('logboek', LB).then(function(){ return kvZet('vuil', vuil); }); }
  function gewijzigd(){ LB.gewijzigd = nu(); vuil = true; bewaarLokaal(); sync(); }
  var syncWacht = null;
  function sync(){
    if (bezig) { syncWacht = true; return Promise.resolve(); }
    if (!navigator.onLine && !ROOT) { zetStatus(vuil ? 'Offline: wijzigingen gaan mee zodra er internet is.' : 'Offline (opgeslagen kopie).'); return Promise.resolve(); }
    bezig = true; zetStatus('Synchroniseren met Google Drive…');
    return driveLees().then(function(ver){
      var oudJson = JSON.stringify(ver || {});
      LB = samenvoeg(ver, LB);
      if (vuil || JSON.stringify(LB) !== oudJson) return driveSchrijf(LB);
    }).then(function(){
      vuil = false; bewaarLokaal();
      zetStatus('Opgeslagen in Google Drive (' + new Date().toLocaleTimeString('nl-NL', { hour: '2-digit', minute: '2-digit' }) + ').');
      teken(); return wachtrijVerwerk();
    }).catch(function(e){
      zetStatus(e.koppelen ? 'Koppel Google Drive om het logboek op te slaan (staat nu alleen op dit apparaat).' : ('Drive: ' + (e.message || e)), !e.koppelen);
    }).then(function(){ bezig = false; if (syncWacht) { syncWacht = null; return sync(); } });
  }

  // ── Gegevens van de boordcomputer ─────────────────────────────────────────
  function slug(t){ return String(t || 'boot').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'boot'; }
  function tochtUid(r, boot){ return (r.v || r.a) ? ('t' + (r.v || 0) + '_' + (r.a || 0)) : ('n' + slug(boot) + '_' + r.id); }
  function tussenstops(evs, r){
    var u = [], gezien = {};
    if (!r.v || !r.a) return u;
    (evs || []).forEach(function(e){
      if (!(e.t > r.v && e.t < r.a) || !(e.s === 6 || e.s === 8 || e.s === 1)) return;
      if (e.ssid === r.ns || e.ssid === r.vs) return;
      var k = (e.p || e.ssid); if (gezien[k]) return; gezien[k] = 1;
      u.push({ t: e.t, ssid: e.ssid, plaats: e.p || '' });
    });
    return u.sort(function(a, b){ return a.t - b.t; });
  }
  function vanBoot(r, evs, boot){
    return { uid: tochtUid(r, boot.naam), boot: boot.naam || '', bootId: boot.id || '', bron: 'boot', fwId: r.id,
      vertrek: r.v || 0, aankomst: r.a || 0, motor_min: r.mm || 0, kort: !!r.k,
      van: { ssid: r.vs || '', plaats: r.vp || '', open: !!r.vo }, naar: { ssid: r.ns || '', plaats: r.np || '', open: !!r.no },
      tussen: tussenstops(evs, r), titel: '', notitie: '', media: [], gewijzigd: nu() };
  }
  function ontvangTochten(d, boot){
    var nieuw = 0, veranderd = false;
    (d.l || []).forEach(function(r){
      var t = vanBoot(r, d.ev, boot), o = LB.tochten[t.uid];
      if (!o) { LB.tochten[t.uid] = t; if (!t.kort) nieuw++; veranderd = true; return; }
      if (o.bron === 'boot' && !o.aangepast && (o.motor_min !== t.motor_min || !!o.kort !== t.kort)) { o.motor_min = t.motor_min; o.kort = t.kort; o.gewijzigd = nu(); veranderd = true; }
    });
    (d.ev || []).forEach(function(e){
      var k = e.t + '_' + e.s + '_' + e.ssid;
      if (!LB.gebeurtenissen[k]) { LB.gebeurtenissen[k] = { t: e.t, s: e.s, ssid: e.ssid, p: e.p || '', boot: boot.naam || '' }; veranderd = true; }
    });
    if (veranderd) { gewijzigd(); teken(); }
    if (nieuw) melding(nieuw === 1 ? '1 nieuwe tocht in het logboek' : nieuw + ' nieuwe tochten in het logboek');
    return nieuw;
  }
  function ontvangAutolog(d, boot){
    var veranderd = false;
    (d.w || []).forEach(function(s){
      var k = 'w' + (s.b || 0) + '_' + (s.m || '') + '_' + (s.s || '');
      if (!s.b) return;   // zonder klok geen vaste sleutel: niet in het blijvende logboek
      var o = LB.autolog[k], n = { b: s.b, d: s.d || 0, ssid: s.s || '', bssid: s.m || '', plaats: s.p || '',
        lat: (s.la || s.lo) ? s.la / 1e5 : null, lon: (s.la || s.lo) ? s.lo / 1e5 : null, nauwk: s.n || 0, bron: s.q || 0,
        open: !!(s.v & 1), prive: !!(s.v & 2), boot: boot.naam || '' };
      if (!o || o.d !== n.d || o.nauwk !== n.nauwk || o.plaats !== n.plaats) { LB.autolog[k] = n; veranderd = true; }
    });
    (d.g || []).forEach(function(g){
      if (!g.t) return;
      var k = 'p' + g.t + '_' + g.la + '_' + g.lo;
      if (!LB.posities[k]) { LB.posities[k] = { t: g.t, lat: g.la / 1e5, lon: g.lo / 1e5, nauwk: g.n || 0, bron: g.q || 0, boot: boot.naam || '' }; veranderd = true; }
    });
    if (veranderd) { gewijzigd(); teken(); }
  }
  // Positie van de telefoon naar de boot, alleen via Bluetooth (dan is de telefoon echt aan boord).
  // De boot koppelt hem aan de lopende WiFi-sessie (nauwkeurige plek per toegangspunt) en ziet grote verplaatsingen.
  function posStart(s){
    posStop();
    if (!s || !s.ble || !navigator.geolocation) return;
    var stuur = function(){
      if (!socket || socket !== s || s.readyState !== 1) { posStop(); return; }
      navigator.geolocation.getCurrentPosition(function(p){
        var c = p.coords; if (!c || socket !== s || s.readyState !== 1) return;
        try { s.send(JSON.stringify({ t: 'lb_pos', la: Math.round(c.latitude * 1e5), lo: Math.round(c.longitude * 1e5), n: Math.max(1, Math.round(c.accuracy || 0)) })); } catch(e){}
      }, function(){}, { enableHighAccuracy: true, maximumAge: 60000, timeout: 30000 });
    };
    stuur(); posTimer = setInterval(stuur, 3 * 60000);
  }
  function posStop(){ if (posTimer) { clearInterval(posTimer); posTimer = null; } }
  function bootNu(){
    var nm = '', id = '';
    try { nm = (window.BKOS_BOOT && window.BKOS_BOOT()) || ''; } catch(e){}
    var bn = $('botenNaam'); if (!nm && bn) nm = bn.textContent || '';
    return { naam: nm || laatsteBoot.naam, id: laatsteBoot.id };
  }
  // Elk bericht van de boordcomputer komt hier eerst langs (BleSocket / RelaySocket in maak_app.py)
  function bericht(data, s){
    if (typeof data !== 'string' || data.charAt(0) !== '{') return;
    if (data.indexOf('{"t":"auth_ok"') === 0) {
      try { var m = JSON.parse(data); if ((m.niveau || 0) >= 4 && s) { socket = s; setTimeout(function(){ vraag(); }, 1500); setTimeout(function(){ posStart(s); }, 4000); } } catch(e){}
    } else if (data.indexOf('{"t":"tochten"') === 0) {
      try { ontvangTochten(JSON.parse(data), bootNu()); } catch(e){}
    } else if (data.indexOf('{"t":"autolog"') === 0) {
      try { ontvangAutolog(JSON.parse(data), bootNu()); } catch(e){}
    } else if (data.indexOf('{"t":"tocht_nieuw"') === 0) {
      try { var n = JSON.parse(data); if (n.r) ontvangTochten({ l: [n.r], ev: [] }, bootNu()); vraag(); } catch(e){}
    }
  }
  function vraag(){ if (socket && socket.readyState === 1) try { socket.send('{"t":"tocht_get"}'); socket.send('{"t":"autolog_get"}'); } catch(e){} }

  // ── Media: uploaden (resumable, met voortgang) ────────────────────────────
  // Let op: LB wordt bij elke sync vervangen door een samengevoegde kopie — altijd LB.tochten[uid] opnieuw opzoeken.
  var mapBezig = {};
  function tochtMap(uid){
    var t = LB.tochten[uid]; if (!t) return Promise.reject(new Error('tocht bestaat niet meer'));
    if (t.map) return Promise.resolve(t.map);
    if (mapBezig[uid]) return mapBezig[uid];   // twee uploads tegelijk: één map
    return (mapBezig[uid] = hoofdmap().then(function(m){ return maakMap('tocht ' + (t.vertrek ? datum(t.vertrek) : '') + ' ' + uid, m); })
      .then(function(id){ delete mapBezig[uid]; var x = LB.tochten[uid]; if (x) { x.map = id; x.gewijzigd = nu(); gewijzigd(); } return id; },
            function(e){ delete mapBezig[uid]; throw e; }));
  }
  function uploadBestand(uid, bestand, item){
    return tochtMap(uid).then(function(map){
      var type = bestand.type || 'application/octet-stream';
      return dfetch(UPL + '/files?uploadType=resumable&fields=id,name,mimeType,size,thumbnailLink,webViewLink', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json; charset=UTF-8', 'X-Upload-Content-Type': type, 'X-Upload-Content-Length': String(bestand.size) },
        body: JSON.stringify({ name: bestand.name || item.naam, parents: [map], mimeType: type })
      }).then(function(r){
        if (!r.ok) throw new Error('Drive ' + r.status);
        var loc = r.headers.get('Location') || r.headers.get('location');
        if (!loc) throw new Error('Drive gaf geen uploadadres');
        item.sessie = loc;
        return stukken(loc, bestand, type, 0, item);
      });
    });
  }
  function stukken(loc, bestand, type, van, item){
    var tot = Math.min(van + CHUNK, bestand.size);
    var stuk = bestand.slice(van, tot);
    return fetchD(loc, { method: 'PUT', headers: { 'Content-Range': 'bytes ' + van + '-' + (tot - 1) + '/' + bestand.size }, body: stuk }).then(function(r){
      if (r.status === 308) {
        var rg = r.headers.get('Range'), volgende = tot;
        if (rg) { var m = /bytes=0-(\d+)/.exec(rg); if (m) volgende = parseInt(m[1], 10) + 1; }
        item.pct = Math.round(100 * volgende / bestand.size); tekenUploads();
        return stukken(loc, bestand, type, volgende, item);
      }
      if (r.ok) return r.json();
      throw new Error('upload ' + r.status);
    });
  }
  function voegToe(t, lijst){
    Array.prototype.forEach.call(lijst, function(f){
      if (f.size > GROOT_MAX) { alert(f.name + ' is groter dan 5 GB; dat kan niet.'); return; }
      if (f.size > GROOT_WAARSCHUW && !confirm(f.name + ' is ' + mb(f.size) + '. Uploaden kan lang duren en gebruikt veel data. Doorgaan? (Gebruik liefst WiFi.)')) return;
      var item = { tocht: t.uid, naam: f.name, type: f.type, grootte: f.size, pct: 0, fout: '' };
      uploads.push(item); tekenUploads();
      start(t.uid, f, item);
    });
  }
  function start(uid, f, item){
    item.fout = ''; item.pct = item.pct || 0; tekenUploads();
    uploadBestand(uid, f, item).then(function(res){
      var t = LB.tochten[uid]; if (!t) throw new Error('tocht bestaat niet meer');
      t.media = t.media || [];
      t.media.push({ id: res.id, naam: res.name, type: res.mimeType, grootte: +res.size || f.size, thumb: res.thumbnailLink || '', link: res.webViewLink || '' });
      t.gewijzigd = nu(); item.klaar = true; item.pct = 100;
      if (item.wachtId) idb('wachtrij', 'readwrite', function(s){ return s.delete(item.wachtId); });
      if (f.type && f.type.indexOf('image/') === 0 && f.size < 15 * 1024 * 1024) idb('cache', 'readwrite', function(s){ return s.put(f, res.id); }).catch(function(){});
      gewijzigd(); tekenUploads(); if (huidig === uid) tekenDetail();
      setTimeout(function(){ uploads = uploads.filter(function(x){ return x !== item; }); tekenUploads(); }, 4000);
    }).catch(function(e){
      item.fout = (e && e.message) || String(e);
      if (!item.wachtId && f.size <= WACHTRIJ_MAX) {   // in de wachtrij: gaat vanzelf als er weer internet/toegang is
        idb('wachtrij', 'readwrite', function(s){ return s.add({ tocht: uid, naam: f.name, type: f.type, blob: f }); })
          .then(function(id){ item.wachtId = id; }).catch(function(){});
        item.fout += ' — staat in de wachtrij';
      } else if (!item.wachtId) item.fout += ' — te groot voor de wachtrij, probeer later opnieuw';
      if (e && e.koppelen) zetStatus('Koppel Google Drive om de uploads te versturen.', false);
      tekenUploads();
    });
  }
  function wachtrijVerwerk(){
    return idb('wachtrij', 'readonly', function(s){ return s.getAll(); }).then(function(lijst){
      (lijst || []).forEach(function(w){
        if (uploads.some(function(x){ return x.wachtId === w.id && !x.fout; })) return;
        if (!LB.tochten[w.tocht]) return;
        var item = uploads.filter(function(x){ return x.wachtId === w.id; })[0];
        if (!item) { item = { tocht: w.tocht, naam: w.naam, type: w.type, grootte: w.blob.size, pct: 0, wachtId: w.id }; uploads.push(item); }
        var f = w.blob; try { f = new File([w.blob], w.naam, { type: w.type }); } catch(e){}
        start(w.tocht, f, item);
      });
    }).catch(function(){});
  }

  // ── Media tonen ───────────────────────────────────────────────────────────
  var urls = {};
  function mediaUrl(f){
    if (urls[f.id]) return Promise.resolve(urls[f.id]);
    return idb('cache', 'readonly', function(s){ return s.get(f.id); }).catch(function(){ return null; }).then(function(b){
      if (b) return b;
      return dfetch(API + '/files/' + f.id + '?alt=media').then(function(r){ if (!r.ok) throw new Error('Drive ' + r.status); return r.blob(); }).then(function(b){
        if (b.size < 15 * 1024 * 1024 && (f.type || '').indexOf('image/') === 0) idb('cache', 'readwrite', function(s){ return s.put(b, f.id); }).catch(function(){});
        return b;
      });
    }).then(function(b){ return (urls[f.id] = URL.createObjectURL(b)); });
  }

  // ── Opmaak ────────────────────────────────────────────────────────────────
  function datum(s){ return s ? new Date(s * 1000).toLocaleDateString('nl-NL', { day: 'numeric', month: 'short', year: 'numeric' }) : '?'; }
  function tijd(s){ return s ? new Date(s * 1000).toLocaleTimeString('nl-NL', { hour: '2-digit', minute: '2-digit' }) : '?'; }
  function dt(s){ return s ? datum(s) + ' ' + tijd(s) : 'onbekend'; }
  function mb(n){ return n > 1048576 ? (n / 1048576).toFixed(n > 104857600 ? 0 : 1) + ' MB' : Math.max(1, Math.round(n / 1024)) + ' KB'; }
  function haven(h){ return h ? (h.plaats || h.ssid || '?') : '?'; }
  function havenLang(h){ return h ? ((h.plaats || '?') + (h.ssid && h.ssid !== h.plaats ? ' (' + h.ssid + ')' : '')) : '?'; }
  function duur(t){
    if (!t.vertrek || !t.aankomst || t.aankomst < t.vertrek) return '';
    var m = Math.round((t.aankomst - t.vertrek) / 60); return Math.floor(m / 60) + ' u ' + (m % 60) + ' min';
  }
  function duurS(s){ s = s | 0; return s >= 3600 ? Math.floor(s / 3600) + ' u ' + Math.floor(s / 60 % 60) + ' min' : Math.max(0, Math.floor(s / 60)) + ' min'; }
  var toastT = null;
  function melding(t){ var e = $('lbToast'); if (!e) return; e.textContent = t; e.style.display = 'block'; clearTimeout(toastT); toastT = setTimeout(function(){ e.style.display = 'none'; }, 4000); }
  function lijstTochten(metRitjes){
    return Object.keys(LB.tochten).map(function(k){ return LB.tochten[k]; }).filter(function(t){ return !t.verwijderd && (metRitjes || !t.kort); })
      .sort(function(a, b){ return (b.vertrek || b.aankomst || 0) - (a.vertrek || a.aankomst || 0); });
  }

  function teken(){
    if (!$('bkosLogboek') || $('bkosLogboek').style.display === 'none') return;
    if (huidig) { tekenDetail(); return; }
    var h = '';
    document.querySelectorAll('#bkosLogboek .lbTab').forEach(function(b){ b.classList.toggle('akt', b.getAttribute('data-tab') === tab); });
    if (tab === 'tochten') {
      var l = lijstTochten(toonRitjes), nr = lijstTochten(true).length - lijstTochten(false).length;
      h += '<button class="lbKnop sec" onclick="BKOS_LB.ps()">&#129517; Reis uit Polarsteps importeren</button>';
      if (nr) h += '<button class="lbTerug" onclick="BKOS_LB.ritjes()">' + (toonRitjes ? 'Korte ritjes verbergen' : nr + (nr === 1 ? ' kort ritje' : ' korte ritjes') + ' (telt niet als tocht) tonen') + '</button>';
      if (!l.length) h += '<p class="leeg">Nog geen tochten. Ze komen vanzelf binnen als je verbinding maakt met de boot (via internet of Bluetooth), of tik op <b>+ Tocht</b> om er zelf een toe te voegen.</p>';
      l.forEach(function(t){
        var n = (t.media || []).length;
        h += '<button class="lbKaart' + (t.kort ? ' kort' : '') + '" onclick="BKOS_LB.open(\'' + esc(t.uid) + '\')">' +
          '<span class="d">' + esc(datum(t.vertrek || t.aankomst)) + (t.boot ? ' &middot; ' + esc(t.boot) : '') + '</span>' +
          '<b>' + esc(t.titel || (haven(t.van) + ' → ' + haven(t.naar))) + '</b>' +
          '<span class="r">' + esc(tijd(t.vertrek)) + ' – ' + esc(tijd(t.aankomst)) + (duur(t) ? ' (' + duur(t) + ')' : '') +
          ' &middot; motor ' + (t.motor_min || 0) + ' min' + ((t.tussen || []).length ? ' &middot; ' + t.tussen.length + ' onderweg' : '') +
          (n ? ' &middot; &#128247; ' + n : '') + (t.notitie ? ' &middot; &#9998;' : '') + (t.kort ? ' &middot; kort ritje' : '') + '</span></button>';
      });
    } else if (tab === 'autolog') {
      var w = Object.keys(LB.autolog || {}).map(function(k){ return LB.autolog[k]; }).sort(function(a, b){ return (b.b || 0) - (a.b || 0); });
      var np = Object.keys(LB.posities || {}).length;
      h += '<p class="leeg">Automatisch bijgehouden: met welk WiFi-netwerk de boot verbonden was, hoe lang, en waar ongeveer. ' +
           'Nauwkeurig (meters) als deze app via Bluetooth verbonden is: dan geeft je telefoon de plek door' + (np ? ' (' + np + ' posities)' : '') + '. Anders alleen de IP-plaats (± 25 km).</p>';
      if (!w.length) h += '<p class="leeg">Nog geen WiFi-sessies ontvangen.</p>';
      w.slice(0, 400).forEach(function(s){
        var plek = s.lat != null ? (s.plaats ? esc(s.plaats) + ' ' : '') + '<a href="https://www.openstreetmap.org/?mlat=' + s.lat + '&mlon=' + s.lon + '#map=' + (s.nauwk >= 1000 ? 11 : 16) + '/' + s.lat + '/' + s.lon + '" target="_blank" rel="noopener">' +
                   s.lat.toFixed(s.nauwk >= 1000 ? 2 : 5) + ', ' + s.lon.toFixed(s.nauwk >= 1000 ? 2 : 5) + '</a> ± ' + (s.nauwk >= 1000 ? Math.round(s.nauwk / 1000) + ' km' : s.nauwk + ' m') + ' <small>(' + esc(BRON[s.bron] || '') + ')</small>'
                 : (s.plaats ? esc(s.plaats) : 'plek onbekend');
        h += '<div class="lbEv"><span class="d">' + esc(dt(s.b)) + ' &middot; ' + esc(duurS(s.d)) + '</span> <b>' + esc(s.ssid) + '</b>' +
             (s.open ? ' <small>(open)</small>' : '') + (s.prive ? ' <small>(privé)</small>' : '') + '<br>' + plek + '</div>';
      });
    } else {
      var g = Object.keys(LB.gebeurtenissen).map(function(k){ return LB.gebeurtenissen[k]; }).sort(function(a, b){ return (b.t || 0) - (a.t || 0); });
      if (!g.length) h = '<p class="leeg">Nog geen gebeurtenissen (aanmelden op netwerken, vertrek, aankomst, open WiFi).</p>';
      h += '<div class="lbEvs">';
      g.slice(0, 300).forEach(function(e){
        h += '<div class="lbEv"><span class="d">' + esc(dt(e.t)) + '</span> ' + esc(SOORT[e.s] || ('soort ' + e.s)) +
             ': <b>' + esc(e.p || e.ssid) + '</b>' + (e.p && e.ssid ? ' <small>(' + esc(e.ssid) + ')</small>' : '') + '</div>';
      });
      h += '</div>';
    }
    $('lbInhoud').innerHTML = h;
    zetStatus(status, statusFout);
  }

  function tekenDetail(){
    var t = LB.tochten[huidig]; if (!t) { huidig = null; teken(); return; }
    var h = '<button class="lbTerug" onclick="BKOS_LB.lijst()">&larr; Alle tochten</button>';
    h += '<input id="lbTitel" class="lbTitel" placeholder="' + esc(haven(t.van) + ' → ' + haven(t.naar)) + '" value="' + esc(t.titel || '') + '" onchange="BKOS_LB.veld(\'titel\',this.value)">';
    h += '<table class="lbTabel">' +
      '<tr><th>Vertrek</th><td>' + esc(dt(t.vertrek)) + '<br><small>' + esc(havenLang(t.van)) + '</small></td></tr>' +
      '<tr><th>Aankomst</th><td>' + esc(dt(t.aankomst)) + '<br><small>' + esc(havenLang(t.naar)) + '</small></td></tr>' +
      (duur(t) ? '<tr><th>Duur</th><td>' + esc(duur(t)) + '</td></tr>' : '') +
      (t.bron === 'polarsteps' && !t.motor_min ? '' : '<tr><th>Motor</th><td>' + (t.motor_min || 0) + ' min</td></tr>') +
      ((t.tussen || []).length ? '<tr><th>Onderweg</th><td>' + t.tussen.map(function(x){ return esc(tijd(x.t) + ' ' + (x.plaats || x.ssid)); }).join('<br>') + '</td></tr>' : '') +
      (t.afstand_km ? '<tr><th>Afstand</th><td>' + t.afstand_km + ' km (' + (t.afstand_km / 1.852).toFixed(1) + ' NM) volgens de track</td></tr>' : '') +
      '<tr><th>Bron</th><td>' + (t.bron === 'boot' ? 'Bootcomputer' + (t.boot ? ' ' + esc(t.boot) : '') : t.bron === 'polarsteps' ? 'Polarsteps' + (t.polarsteps ? ' (' + esc(t.polarsteps.reis) + ')' : '') : 'zelf toegevoegd') +
      (t.aangepast ? ' (aangepast)' : '') + '</td></tr></table>';
    if ((t.track || []).length > 1) {
      h += '<canvas id="lbSpoor" class="lbSpoor" width="600" height="300"></canvas><small class="lbSpoorUitleg">GPS-track: ' + t.track.length + ' punten, bron ' + esc(t.track_bron || '?') +
           ', nauwkeurigheid ' + (t.track_nauwk ? '± ' + t.track_nauwk + ' m' : 'onbekend (Polarsteps geeft die niet mee)') +
           ' &middot; <a href="#" onclick="BKOS_LB.gpx();return false;">GPX downloaden</a></small>';
    }
    if (t.polarsteps && t.polarsteps.tekst) h += '<h3>Uit Polarsteps</h3><p class="lbPsTekst">' + esc(t.polarsteps.tekst).replace(/\n/g, '<br>') + '</p>';
    h += '<button class="lbKnop sec" onclick="BKOS_LB.bewerk()">Gegevens aanpassen</button>';
    h += '<h3>Verhaal</h3><textarea id="lbNotitie" class="lbNotitie" placeholder="Schrijf hier over de tocht: wind, wie er mee waren, wat er gebeurde…" onchange="BKOS_LB.veld(\'notitie\',this.value)">' + esc(t.notitie || '') + '</textarea>';
    h += '<h3>Foto\'s, filmpjes en bestanden</h3><div class="lbMedia">';
    (t.media || []).forEach(function(f){
      var beeld = (f.type || '').indexOf('image/') === 0, film = (f.type || '').indexOf('video/') === 0;
      h += '<div class="lbM" data-id="' + esc(f.id) + '">' +
        (beeld ? '<img alt="" data-media="' + esc(f.id) + '">' : '<div class="ico">' + (film ? '&#127909;' : '&#128196;') + '</div>') +
        '<small>' + esc(f.naam) + ' · ' + mb(f.grootte || 0) + '</small>' +
        '<span class="acties"><a href="#" onclick="BKOS_LB.bekijk(\'' + esc(f.id) + '\');return false;">open</a>' +
        (f.link ? ' · <a href="' + esc(f.link) + '" target="_blank" rel="noopener">Drive</a>' : '') +
        ' · <a href="#" onclick="BKOS_LB.mediaWeg(\'' + esc(f.id) + '\');return false;">weg</a></span></div>';
    });
    h += '</div><div id="lbUploads"></div>';
    h += '<label class="lbKnop">&#128247; Foto of filmpje toevoegen<input type="file" accept="image/*,video/*" multiple onchange="BKOS_LB.toevoegen(this.files);this.value=\'\'"></label>';
    h += '<label class="lbKnop sec">&#128206; Ander bestand toevoegen<input type="file" multiple onchange="BKOS_LB.toevoegen(this.files);this.value=\'\'"></label>';
    h += '<button class="lbKnop gevaar" onclick="BKOS_LB.verwijder()">Tocht verwijderen</button>';
    $('lbInhoud').innerHTML = h;
    tekenSpoor(t);
    (t.media || []).forEach(function(f){
      if ((f.type || '').indexOf('image/') !== 0) return;
      mediaUrl(f).then(function(u){ var i = document.querySelector('#lbInhoud img[data-media="' + f.id + '"]'); if (i) i.src = u; }).catch(function(){});
    });
    tekenUploads();
  }
  // Track als lijn op een leeg vlak (geen kaarttegels: werkt offline en lekt geen locaties naar een kaartdienst)
  function tekenSpoor(t){
    var c = $('lbSpoor'); if (!c || !c.getContext) return;
    var x = c.getContext('2d'), p = t.track, mi = [1e9, 1e9], ma = [-1e9, -1e9];
    p.forEach(function(q){ mi[0] = Math.min(mi[0], q[0]); mi[1] = Math.min(mi[1], q[1]); ma[0] = Math.max(ma[0], q[0]); ma[1] = Math.max(ma[1], q[1]); });
    var k = Math.cos((mi[0] + ma[0]) / 2 * Math.PI / 180), w = Math.max((ma[1] - mi[1]) * k, 1e-5), hh = Math.max(ma[0] - mi[0], 1e-5);
    var sc = Math.min((c.width - 30) / w, (c.height - 30) / hh), ox = (c.width - w * sc) / 2, oy = (c.height - hh * sc) / 2;
    var px = function(q){ return [ox + (q[1] - mi[1]) * k * sc, c.height - oy - (q[0] - mi[0]) * sc]; };
    x.fillStyle = '#0b2233'; x.fillRect(0, 0, c.width, c.height);
    x.strokeStyle = '#7fe3ff'; x.lineWidth = 2; x.beginPath();
    p.forEach(function(q, i){ var a = px(q); if (i) x.lineTo(a[0], a[1]); else x.moveTo(a[0], a[1]); }); x.stroke();
    var a = px(p[0]), b = px(p[p.length - 1]);
    x.fillStyle = '#00dc64'; x.beginPath(); x.arc(a[0], a[1], 5, 0, 7); x.fill();
    x.fillStyle = '#ff6b6b'; x.beginPath(); x.arc(b[0], b[1], 5, 0, 7); x.fill();
    x.fillStyle = '#8fb3c7'; x.font = '12px system-ui'; x.fillText(Math.round(w * 111.32) + ' km breed', 8, c.height - 8);
  }

  // ── Polarsteps importeren (tools/app_polarsteps.js) ────────────────────────
  var psReizen = null, psKeus = {}, psFout = '', psBezig = false;
  function psScherm(){
    var h = '<button class="lbTerug" onclick="BKOS_LB.lijst()">&larr; Terug naar tochten</button><h3>Reis uit Polarsteps importeren</h3>';
    if (!psReizen) {
      h += '<p class="leeg">Vraag in de Polarsteps-app je gegevens op (Profiel &rarr; tandwiel &rarr; Account/Privacy &rarr; <b>Je gegevens downloaden</b>). ' +
           'Je krijgt een e-mail met een link naar <b>user_data.zip</b>. Kies dat bestand hieronder. Alles wordt alleen op dit apparaat gelezen; ' +
           'foto\'s uit de export worden niet meegenomen (die voeg je zelf toe bij een tocht).</p>' +
           '<label class="lbKnop">&#128193; user_data.zip kiezen<input type="file" accept=".zip,.json,application/zip,application/json" multiple onchange="BKOS_LB.psBestand(this.files);this.value=\'\'"></label>' +
           '<small class="leeg">Al uitgepakt? Kies dan trip.json en locations.json uit de map <code>trip/&lt;reis&gt;_&lt;nummer&gt;/</code> (samen).</small>';
      if (psBezig) h += '<p class="leeg">Bezig met lezen…</p>';
      if (psFout) h += '<p class="leeg fout">' + esc(psFout) + '</p>';
      $('lbInhoud').innerHTML = h; return;
    }
    var n = 0;
    psReizen.forEach(function(r){
      h += '<div class="lbPsReis"><b>' + esc(r.naam) + '</b> <small>' + esc(datum(r.start)) + (r.eind ? ' – ' + esc(datum(r.eind)) : '') + ' &middot; ' + r.stappen + ' stappen &middot; ' + r.punten + ' GPS-punten</small>' +
           ' <a href="#" onclick="BKOS_LB.psAlles(\'' + esc(r.id) + '\',1);return false;">alles</a> · <a href="#" onclick="BKOS_LB.psAlles(\'' + esc(r.id) + '\',0);return false;">niets</a></div>';
      if (!r.etappes.length) h += '<p class="leeg">Geen etappes (minder dan twee stappen).</p>';
      r.etappes.forEach(function(e){
        var k = r.id + '|' + e.id, aan = !!psKeus[k], bestaat = !!LB.tochten['ps' + r.id + '_' + e.id];
        if (aan) n++;
        h += '<label class="lbPsEt' + (aan ? ' aan' : '') + '"><input type="checkbox"' + (aan ? ' checked' : '') + ' onchange="BKOS_LB.psKies(\'' + esc(k) + '\',this.checked)"> ' +
             '<span><b>' + esc(e.van.naam || e.van.plaats) + ' → ' + esc(e.naar.naam || e.naar.plaats) + '</b>' + (bestaat ? ' <small>(al in het logboek)</small>' : '') +
             '<br><small>' + esc(dt(e.t0)) + ' – ' + esc(datum(e.t0) === datum(e.t1) ? tijd(e.t1) : dt(e.t1)) + ' &middot; ' + (e.track_km ? e.track_km.toFixed(1) + ' km' : Math.round(e.rechtlijn_km) + ' km hemelsbreed') +
             (e.vaar ? ' &middot; <i>lijkt gevaren</i>' : '') + '<br>' + esc(e.redenen.join('; ')) + '</small></span></label>';
      });
    });
    h += '<button class="lbKnop" onclick="BKOS_LB.psToevoegen()"' + (n ? '' : ' disabled') + '>' + n + (n === 1 ? ' vaaretappe' : ' vaaretappes') + ' toevoegen aan het logboek</button>' +
         '<button class="lbKnop sec" onclick="BKOS_LB.psOpnieuw()">Ander bestand kiezen</button>';
    $('lbInhoud').innerHTML = h;
  }
  function tekenUploads(){
    var e = $('lbUploads'); if (!e) return;
    e.innerHTML = uploads.filter(function(u){ return u.tocht === huidig; }).map(function(u){
      return '<div class="lbUp"><span>' + esc(u.naam) + ' (' + mb(u.grootte) + ')</span><div class="balk"><i style="width:' + (u.pct || 0) + '%"></i></div>' +
        (u.fout ? '<small class="fout">' + esc(u.fout) + '</small>' : '<small>' + (u.klaar ? 'klaar' : (u.pct || 0) + '%') + '</small>') + '</div>';
    }).join('');
  }

  // ── Bewerken / handmatig toevoegen ────────────────────────────────────────
  function invoerTijd(s){ if (!s) return ''; var d = new Date(s * 1000); d.setMinutes(d.getMinutes() - d.getTimezoneOffset()); return d.toISOString().slice(0, 16); }
  function leesTijd(v){ if (!v) return 0; var d = new Date(v); return isNaN(d) ? 0 : Math.round(d.getTime() / 1000); }
  function formulier(t, nieuw){
    var h = '<button class="lbTerug" onclick="' + (nieuw ? 'BKOS_LB.lijst()' : 'BKOS_LB.open(\'' + esc(t.uid) + '\')') + '">&larr; Annuleren</button>' +
      '<h3>' + (nieuw ? 'Tocht toevoegen' : 'Gegevens aanpassen') + '</h3><div class="lbForm">' +
      '<label>Vertrek<input id="lbFv" type="datetime-local" value="' + invoerTijd(t.vertrek) + '"></label>' +
      '<label>Vertrekhaven<input id="lbFvh" value="' + esc(t.van.plaats || t.van.ssid || '') + '" placeholder="bv. Harlingen"></label>' +
      '<label>Aankomst<input id="lbFa" type="datetime-local" value="' + invoerTijd(t.aankomst) + '"></label>' +
      '<label>Aankomsthaven<input id="lbFah" value="' + esc(t.naar.plaats || t.naar.ssid || '') + '" placeholder="bv. Terschelling"></label>' +
      '<label>Tussenstops (komma ertussen)<input id="lbFt" value="' + esc((t.tussen || []).map(function(x){ return x.plaats || x.ssid; }).join(', ')) + '"></label>' +
      '<label>Motorminuten<input id="lbFm" type="number" min="0" value="' + (t.motor_min || 0) + '"></label>' +
      '</div><button class="lbKnop" onclick="BKOS_LB.bewaarForm(' + (nieuw ? 'true' : 'false') + ')">Opslaan</button>';
    $('lbInhoud').innerHTML = h;
  }
  var concept = null;

  window.BKOS_LB = {
    bericht: bericht,
    vraag: vraag,
    open: function(uid){ huidig = uid; concept = null; tekenDetail(); var b = $('lbInhoud'); if (b) b.scrollTop = 0; },
    lijst: function(){ huidig = null; concept = null; teken(); },
    tab: function(t){ tab = t; huidig = null; teken(); },
    ritjes: function(){ toonRitjes = !toonRitjes; teken(); },
    ps: function(){ huidig = null; psScherm(); var b = $('lbInhoud'); if (b) b.scrollTop = 0; },
    psBestand: function(files){
      if (!window.BKOS_PS || !files || !files.length) return;
      psBezig = true; psFout = ''; psScherm();
      BKOS_PS.leesBestanden(files).then(function(r){
        psReizen = r; psKeus = {};
        r.forEach(function(x){ x.etappes.forEach(function(e){ if (e.vaar) psKeus[x.id + '|' + e.id] = 1; }); });
        psBezig = false; psScherm();
      }, function(e){ psBezig = false; psFout = (e && e.message) || String(e); psScherm(); });
    },
    psKies: function(k, aan){ if (aan) psKeus[k] = 1; else delete psKeus[k]; psScherm(); },
    psAlles: function(id, aan){ (psReizen || []).forEach(function(r){ if (r.id === id) r.etappes.forEach(function(e){ if (aan) psKeus[r.id + '|' + e.id] = 1; else delete psKeus[r.id + '|' + e.id]; }); }); psScherm(); },
    psOpnieuw: function(){ psReizen = null; psKeus = {}; psScherm(); },
    psToevoegen: function(){
      var n = 0, boot = bootNu().naam;
      (psReizen || []).forEach(function(r){ r.etappes.forEach(function(e){
        if (!psKeus[r.id + '|' + e.id]) return;
        var t = BKOS_PS.naarTocht(r, e, boot), o = LB.tochten[t.uid];
        if (o && !o.verwijderd) {   // opnieuw geïmporteerd: eigen titel/verhaal/foto's houden, alleen de track bijwerken
          o.track = t.track; o.afstand_km = t.afstand_km; o.polarsteps = t.polarsteps; o.gewijzigd = nu();
        } else LB.tochten[t.uid] = t;
        n++;
      }); });
      psReizen = null; psKeus = {};
      gewijzigd(); tab = 'tochten'; huidig = null; teken();
      melding(n === 1 ? '1 vaaretappe uit Polarsteps toegevoegd' : n + ' vaaretappes uit Polarsteps toegevoegd');
    },
    gpx: function(){
      var t = LB.tochten[huidig]; if (!t || !window.BKOS_PS) return;
      var b = new Blob([BKOS_PS.gpx(t)], { type: 'application/gpx+xml' }), a = document.createElement('a');
      a.href = URL.createObjectURL(b); a.download = 'tocht-' + (t.vertrek ? new Date(t.vertrek * 1000).toISOString().slice(0, 10) : 'onbekend') + '.gpx';
      document.body.appendChild(a); a.click(); setTimeout(function(){ URL.revokeObjectURL(a.href); a.remove(); }, 1000);
    },
    toon: function(){
      $('bkosLogboek').style.display = 'flex'; huidig = null; teken(); koppelKnop();
      try { if (location.hash !== '#logboek') history.pushState(null, '', '#logboek'); } catch(e){}
      vraag(); sync();
    },
    sluit: function(){ $('bkosLogboek').style.display = 'none'; huidig = null; try { if (location.hash === '#logboek') history.back(); } catch(e){} },
    koppel: function(){
      zetStatus('Google Drive koppelen…');
      driveKoppel().then(function(){ zetStatus('Drive gekoppeld.'); sync(); }, function(e){ zetStatus('Koppelen mislukt: ' + ((e && e.message) || e), true); });
    },
    veld: function(k, v){ var t = LB.tochten[huidig]; if (!t) return; t[k] = v; t.gewijzigd = nu(); gewijzigd(); },
    toevoegen: function(files){ var t = LB.tochten[huidig]; if (t && files && files.length) voegToe(t, files); },
    bekijk: function(id){
      var t = LB.tochten[huidig], f = t && (t.media || []).filter(function(x){ return x.id === id; })[0]; if (!f) return;
      var w = window.open('', '_blank');
      mediaUrl(f).then(function(u){ if (w) w.location = u; else location.href = u; }).catch(function(e){ if (w) w.close(); alert('Openen lukt niet: ' + ((e && e.message) || e)); });
    },
    mediaWeg: function(id){
      var t = LB.tochten[huidig]; if (!t || !confirm('Dit bestand uit het logboek halen? (Het blijft in je Drive-map staan.)')) return;
      t.media = (t.media || []).filter(function(x){ return x.id !== id; });
      t.mediaWeg = (t.mediaWeg || []).concat([id]); t.gewijzigd = nu(); gewijzigd(); tekenDetail();
    },
    verwijder: function(){
      var t = LB.tochten[huidig]; if (!t || !confirm('Deze tocht uit het logboek verwijderen? (Foto\'s blijven in je Drive-map.)')) return;
      t.verwijderd = true; t.gewijzigd = nu(); gewijzigd(); huidig = null; teken();
    },
    bewerk: function(){ var t = LB.tochten[huidig]; if (t) formulier(t, false); },
    nieuw: function(){
      var n = Math.round(nu() / 1000);
      concept = { uid: 'h' + n + '_' + Math.random().toString(36).slice(2, 6), bron: 'hand', boot: bootNu().naam, vertrek: n - 3 * 3600, aankomst: n,
                  motor_min: 0, van: { ssid: '', plaats: '' }, naar: { ssid: '', plaats: '' }, tussen: [], titel: '', notitie: '', media: [] };
      huidig = null; formulier(concept, true);
    },
    bewaarForm: function(nieuw){
      var t = nieuw ? concept : LB.tochten[huidig]; if (!t) return;
      t.vertrek = leesTijd($('lbFv').value); t.aankomst = leesTijd($('lbFa').value);
      var vh = $('lbFvh').value.trim(), ah = $('lbFah').value.trim();
      if (vh !== (t.van.plaats || t.van.ssid || '')) t.van = { ssid: t.van.ssid || '', plaats: vh };
      if (ah !== (t.naar.plaats || t.naar.ssid || '')) t.naar = { ssid: t.naar.ssid || '', plaats: ah };
      var ts = $('lbFt').value.split(',').map(function(x){ return x.trim(); }).filter(Boolean), oud = t.tussen || [];
      if (ts.join('|') !== oud.map(function(x){ return x.plaats || x.ssid; }).join('|'))
        t.tussen = ts.map(function(p){ var o = oud.filter(function(x){ return (x.plaats || x.ssid) === p; })[0]; return o || { t: 0, ssid: '', plaats: p }; });
      t.motor_min = Math.max(0, parseInt($('lbFm').value, 10) || 0);
      if (t.bron === 'boot') t.aangepast = true;
      t.gewijzigd = nu();
      if (nieuw) { LB.tochten[t.uid] = t; concept = null; }
      gewijzigd(); BKOS_LB.open(t.uid);
    },
    // voor tests
    _lb: function(){ return LB; }, _sync: function(){ return sync(); }, _uploads: function(){ return uploads; },
    _klaar: null
  };

  // ── Opstarten ─────────────────────────────────────────────────────────────
  window.addEventListener('online', function(){ sync(); });
  window.addEventListener('popstate', function(){ if (location.hash !== '#logboek' && $('bkosLogboek') && $('bkosLogboek').style.display !== 'none') { $('bkosLogboek').style.display = 'none'; huidig = null; } });
  document.addEventListener('DOMContentLoaded', function(){
    BKOS_LB._klaar = Promise.all([kvLees('logboek'), kvLees('vuil')]).then(function(r){
      if (r[0]) LB = samenvoeg(r[0], LB);
      vuil = !!r[1];
      var a = auth();
      if (a && a.getRedirectResult) {   // terug van de Google-pagina (popup was geblokkeerd)
        a.getRedirectResult().then(function(res){ if (res && res.credential && res.credential.accessToken) { tokZet(res.credential.accessToken, 3300); sync(); } }).catch(function(){});
      }
      if (location.hash === '#logboek') BKOS_LB.toon();
      if (tokLees() || (ROOT && ROOT.token)) sync(); else zetStatus(vuil ? 'Niet opgeslagen in Drive: koppel Google Drive.' : '');
    });
  });
})();
