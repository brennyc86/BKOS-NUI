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
               6:'open WiFi gebruikt', 7:'IP-plaats gewijzigd', 8:'nieuw netwerk gezien', 9:'langsgevaren (vervallen)'};
  var ROOT = window.BKOS_LB_TEST || null;   // alleen in de headless test (token zonder Google-popup)
  // De app vervangt window.fetch zodra er een boot verbonden is (fetchUit); Drive gebruikt de echte.
  var fetchD = function(u, o){ return ((ROOT && ROOT.fetch) || window.BKOS_FETCH_ECHT || window.fetch)(u, o); };

  var LB = { tochten: {}, gebeurtenissen: {}, gewijzigd: 0 }, vuil = false, bezig = false, uploads = [];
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
      vertrek: r.v || 0, aankomst: r.a || 0, motor_min: r.mm || 0,
      van: { ssid: r.vs || '', plaats: r.vp || '', open: !!r.vo }, naar: { ssid: r.ns || '', plaats: r.np || '', open: !!r.no },
      tussen: tussenstops(evs, r), titel: '', notitie: '', media: [], gewijzigd: nu() };
  }
  function ontvangTochten(d, boot){
    var nieuw = 0, veranderd = false;
    (d.l || []).forEach(function(r){
      var t = vanBoot(r, d.ev, boot), o = LB.tochten[t.uid];
      if (!o) { LB.tochten[t.uid] = t; nieuw++; veranderd = true; return; }
      if (o.bron === 'boot' && !o.aangepast && o.motor_min !== t.motor_min) { o.motor_min = t.motor_min; o.gewijzigd = nu(); veranderd = true; }
    });
    (d.ev || []).forEach(function(e){
      var k = e.t + '_' + e.s + '_' + e.ssid;
      if (!LB.gebeurtenissen[k]) { LB.gebeurtenissen[k] = { t: e.t, s: e.s, ssid: e.ssid, p: e.p || '', boot: boot.naam || '' }; veranderd = true; }
    });
    if (veranderd) { gewijzigd(); teken(); }
    if (nieuw) melding(nieuw === 1 ? '1 nieuwe tocht in het logboek' : nieuw + ' nieuwe tochten in het logboek');
    return nieuw;
  }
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
      try { var m = JSON.parse(data); if ((m.niveau || 0) >= 4 && s) { socket = s; setTimeout(function(){ vraag(); }, 1500); } } catch(e){}
    } else if (data.indexOf('{"t":"tochten"') === 0) {
      try { ontvangTochten(JSON.parse(data), bootNu()); } catch(e){}
    } else if (data.indexOf('{"t":"tocht_nieuw"') === 0) {
      try { var n = JSON.parse(data); if (n.r) ontvangTochten({ l: [n.r], ev: [] }, bootNu()); vraag(); } catch(e){}
    }
  }
  function vraag(){ if (socket && socket.readyState === 1) try { socket.send('{"t":"tocht_get"}'); } catch(e){} }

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
  var toastT = null;
  function melding(t){ var e = $('lbToast'); if (!e) return; e.textContent = t; e.style.display = 'block'; clearTimeout(toastT); toastT = setTimeout(function(){ e.style.display = 'none'; }, 4000); }
  function lijstTochten(){
    return Object.keys(LB.tochten).map(function(k){ return LB.tochten[k]; }).filter(function(t){ return !t.verwijderd; })
      .sort(function(a, b){ return (b.vertrek || b.aankomst || 0) - (a.vertrek || a.aankomst || 0); });
  }

  function teken(){
    if (!$('bkosLogboek') || $('bkosLogboek').style.display === 'none') return;
    if (huidig) { tekenDetail(); return; }
    var h = '';
    document.querySelectorAll('#bkosLogboek .lbTab').forEach(function(b){ b.classList.toggle('akt', b.getAttribute('data-tab') === tab); });
    if (tab === 'tochten') {
      var l = lijstTochten();
      if (!l.length) h = '<p class="leeg">Nog geen tochten. Ze komen vanzelf binnen als je verbinding maakt met de boot (via internet of Bluetooth), of tik op <b>+ Tocht</b> om er zelf een toe te voegen.</p>';
      l.forEach(function(t){
        var n = (t.media || []).length;
        h += '<button class="lbKaart" onclick="BKOS_LB.open(\'' + esc(t.uid) + '\')">' +
          '<span class="d">' + esc(datum(t.vertrek || t.aankomst)) + (t.boot ? ' &middot; ' + esc(t.boot) : '') + '</span>' +
          '<b>' + esc(t.titel || (haven(t.van) + ' → ' + haven(t.naar))) + '</b>' +
          '<span class="r">' + esc(tijd(t.vertrek)) + ' – ' + esc(tijd(t.aankomst)) + (duur(t) ? ' (' + duur(t) + ')' : '') +
          ' &middot; motor ' + (t.motor_min || 0) + ' min' + ((t.tussen || []).length ? ' &middot; ' + t.tussen.length + ' onderweg' : '') +
          (n ? ' &middot; &#128247; ' + n : '') + (t.notitie ? ' &middot; &#9998;' : '') + '</span></button>';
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
      '<tr><th>Motor</th><td>' + (t.motor_min || 0) + ' min</td></tr>' +
      ((t.tussen || []).length ? '<tr><th>Onderweg</th><td>' + t.tussen.map(function(x){ return esc(tijd(x.t) + ' ' + (x.plaats || x.ssid)); }).join('<br>') + '</td></tr>' : '') +
      '<tr><th>Bron</th><td>' + (t.bron === 'boot' ? 'boordcomputer' + (t.boot ? ' ' + esc(t.boot) : '') + (t.aangepast ? ' (aangepast)' : '') : 'zelf toegevoegd') + '</td></tr></table>';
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
    (t.media || []).forEach(function(f){
      if ((f.type || '').indexOf('image/') !== 0) return;
      mediaUrl(f).then(function(u){ var i = document.querySelector('#lbInhoud img[data-media="' + f.id + '"]'); if (i) i.src = u; }).catch(function(){});
    });
    tekenUploads();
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
