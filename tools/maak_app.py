#!/usr/bin/env python3
"""Genereert app/index.html (GitHub Pages) uit BKOS_NUI/webapp_html.h.

De pagina van de boordcomputer blijft de enige bron van de UI; dit script hangt er een
transportlaag onder (Web Bluetooth) en een startscherm voor. Opnieuw draaien na elke wijziging
in webapp_html.h:   python3 tools/maak_app.py
Ontwerp: docs/BKOS_APP_ONTWERP.md
"""
import re, sys, pathlib

root = pathlib.Path(__file__).resolve().parent.parent
bron = (root / "BKOS_NUI" / "webapp_html.h").read_text(encoding="utf-8")
m = re.search(r'R"HTMLPAGE\((.*)\)HTMLPAGE"', bron, re.S)
if not m:
    sys.exit("webapp_html.h: HTMLPAGE-blok niet gevonden")
html = m.group(1)

# 1. connect(): transport kiesbaar, en niets doen zolang er (nog) geen is gekozen
oud = "  try{ ws = new WebSocket(wsUrl()); }catch(e){ setTimeout(connect, 2000); return; }\n"
nieuw = ("  try{\n"
         "    if (window.BKOS_TRANSPORT) { ws = window.BKOS_TRANSPORT.maak(); if (!ws) return; }\n"
         "    else ws = new WebSocket(wsUrl());\n"
         "  }catch(e){ setTimeout(connect, 2000); return; }\n")
if oud not in html:
    sys.exit("connect() in webapp_html.h is gewijzigd: pas tools/maak_app.py aan")
html = html.replace(oud, nieuw, 1)

html = html.replace("<title>BKOS Afstandsbediening</title>", "<title>BKOS Brug</title>", 1)
STARTPAGINA = pathlib.Path("/mnt/claude-data/projecten/startpagina")   # repo brennyc86.github.io → /bkos

# 2. BKOS-weergave zit in de app zelf (geen /bkos_scherm.js van de boordcomputer): via internet gaat er
#    alleen functionele data over de lijn, de hele GUI staat op github.io. Lettertypen: app/fonts/<nr>.bin
#    (tools/maak_app_lettertypen.py). Foto: niet van de boordcomputer; optioneel een eigen foto per apparaat.
def vervang(oud, nieuw, tel=1):
    global html
    if html.count(oud) != tel:
        sys.exit("webapp_html.h gewijzigd, niet gevonden: " + oud[:60])
    html = html.replace(oud, nieuw)
sdata = (root / "BKOS_NUI" / "webapp_scherm_data.js").read_text(encoding="utf-8")
sjs   = (root / "BKOS_NUI" / "webapp_scherm.js").read_text(encoding="utf-8")
oudf = "if (S.ui && S.ui.hf) laadFoto(S.ui.hf, function () {"
if sjs.count(oudf) != 1: sys.exit("webapp_scherm.js: laadFoto-aanroep niet gevonden")
sjs = sjs.replace(oudf, "var _hf = window.BKOS_FOTO ? window.BKOS_FOTO() : (S.ui && S.ui.hf); if (_hf) laadFoto(_hf, function () {")
vervang('<script src="/bkos_scherm.js"></script>', "<script>\n" + sdata + "\n" + sjs + "\n</script>")
vervang("fetch('/bkos_font.bin?f=' + nr + '&t=' + Date.now(), {cache: 'no-store'})", "fetch('fonts/' + nr + '.bin')")
n = html.count("_bkLs('bkos_weergave','klassiek')")
if n < 1: sys.exit("bkos_weergave-standaard niet gevonden")
html = html.replace("_bkLs('bkos_weergave','klassiek')", "_bkLs('bkos_weergave','bkos')")

css = r"""
<style>
#bkosStart{position:fixed;inset:0;z-index:9999;background:#06131f;color:#e6f1f7;display:flex;align-items:center;justify-content:center;padding:16px;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
#bkosStart .kaart{width:100%;max-width:420px}
#bkosStart h1{margin:0 0 4px;font-size:28px;letter-spacing:.5px}
#bkosStart p{margin:0 0 18px;color:#8fb3c7;font-size:14px;line-height:1.4}
#bkosStart button,#bkosStart a.knop{display:block;width:100%;box-sizing:border-box;margin:0 0 10px;padding:16px;border:0;border-radius:12px;background:#0e3a55;color:#7fe3ff;font-size:17px;font-weight:600;text-align:center;text-decoration:none;cursor:pointer}
#bkosStart button.sec,#bkosStart a.sec{background:#0b2233;color:#9ec3d6}
#bkosStart .melding{margin:10px 0 0;padding:10px 12px;border-radius:10px;background:#2a1a12;color:#ffb27a;font-size:13px;display:none}
#bkosStart .hint{margin-top:16px;font-size:12px;color:#5f8399}
#bkosTegels,#bkosOnlineTegels{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:10px;margin:0 0 12px}
#bkosTegels .tegel,#bkosOnlineTegels .tegel{background:#0e3a55;color:#7fe3ff;border-radius:12px;padding:14px;text-align:left;min-height:110px;display:flex;flex-direction:column;justify-content:space-between;cursor:pointer;border:0;font:inherit;margin:0;width:auto}
#bkosTegels .tegel.uit,#bkosOnlineTegels .tegel.uit{background:#0b2233;color:#6f93a8}
#bkosTegels .tegel .ico,#bkosOnlineTegels .tegel .ico{font-size:26px}
#bkosTegels .tegel b,#bkosOnlineTegels .tegel b{display:block;font-size:16px}
#bkosTegels .tegel small,#bkosOnlineTegels .tegel small{display:block;font-size:11px;color:#8fb3c7;margin-top:2px}
#bkosTegels .tegel .dot,#bkosOnlineTegels .tegel .dot{display:inline-block;width:8px;height:8px;border-radius:50%;background:#555;margin-right:5px}
#bkosTegels .tegel.in .dot,#bkosOnlineTegels .tegel.in .dot{background:#00dc64}
#bkosTegels a.wifi{font-size:11px;color:#7fe3ff;margin-top:6px;display:inline-block}
#bkosBanner{display:none;position:sticky;top:0;z-index:50;background:#1b2a35;color:#ffd58a;font-size:12px;padding:6px 10px;text-align:center}
#bkosBanner a{color:#7fe3ff}
body.bkos #bkosBanner,body.bkos #botenBalk{display:none!important}  /* BKOS-weergave: beeldvullend; verlaten/foto zitten onder CONFIG (tandwiel) */
#bkosOnline{margin:0 0 16px;padding:12px;border-radius:12px;background:#0a1c2a}
#bkosOnline h2{margin:0 0 8px;font-size:15px;color:#7fe3ff}
#bkosOnline .wie{font-size:12px;color:#8fb3c7;margin:0 0 10px}
#bkosOnline .rij{display:flex;gap:8px}
#bkosOnline .rij input{flex:1;min-width:0;padding:12px;border-radius:10px;border:1px solid #1d4660;background:#06131f;color:#e6f1f7;font-size:17px;letter-spacing:3px;text-transform:uppercase}
#bkosOnline .rij button{width:auto;margin:0;padding:12px 16px}
#bkosStart button.klein{display:inline-block;width:auto;padding:6px 10px;font-size:12px;margin:0;background:transparent;color:#8fb3c7}
</style>
<script src="https://www.gstatic.com/firebasejs/10.14.1/firebase-app-compat.js"></script>
<script src="https://www.gstatic.com/firebasejs/10.14.1/firebase-auth-compat.js"></script>
"""

overlay = r"""
<div id="bkosBanner"></div>
<div id="bkosStart"><div class="kaart">
  <h1>BKOS Brug</h1>
  <p id="bkosSub">Je boordcomputers. Tik op een tegel om te verbinden.</p>
  <div id="bkosOnline">
    <h2>&#127760; Via internet</h2>
    <div id="bkosUit"><button onclick="BKOS_UI.inloggen()">Inloggen met Google</button>
      <div class="wie">Daarna kun je je boot overal ter wereld bedienen. Zet op de boordcomputer CONFIG &rarr; TOEGANG &rarr; ONLINE TOEGANG aan.</div></div>
    <div id="bkosIn" style="display:none">
      <div class="wie"><span id="bkosWie"></span> <button class="klein" onclick="BKOS_UI.uitloggen()">uitloggen</button></div>
      <div id="bkosOnlineTegels" class="bkosRaster"></div>
      <div class="wie">Boot toevoegen: op de boordcomputer CONFIG &rarr; TOEGANG &rarr; KOPPELEN, en die code hier invullen.</div>
      <div class="rij"><input id="bkosCode" maxlength="6" placeholder="CODE" autocomplete="off"><button onclick="BKOS_UI.koppel()">Koppelen</button></div>
    </div>
  </div>
  <h2 style="margin:0 0 8px;font-size:15px;color:#7fe3ff">&#128246; Via Bluetooth</h2>
  <div id="bkosTegels"></div>
  <button class="sec" id="bkosBtnZoek" onclick="BKOS_UI.zoek()">+ Boordcomputer zoeken</button>
  <div class="melding" id="bkosMelding"></div>
  <div class="hint" id="bkosHint"></div>
</div></div>
"""

js = r"""
<script>
(function(){
  var SVC='b4b05a01-5d3e-4c6b-9a77-0c4b05000001',
      RX ='b4b05a01-5d3e-4c6b-9a77-0c4b05000002',
      TX ='b4b05a01-5d3e-4c6b-9a77-0c4b05000003',
      INF='b4b05a01-5d3e-4c6b-9a77-0c4b05000004';
  var LS='bkos_app_boten';
  var device=null, info=null, huidigId=null, huidigSocket=null;
  var RELAY='https://bkos-relay.brennycc86.workers.dev', online=null, onlineBoten=[], fbAuth=null;
  var FB={apiKey:"AIzaSyAaA8n67JaBUmjMJfOJsxBGBOUS7foOfJA",authDomain:"brennycc86-apps.firebaseapp.com",projectId:"brennycc86-apps",
          appId:"1:144197829489:web:7ded3fe52355e9f9f92cd0"};
  var bekend={};   // id -> {id,naam,boot,ip,ap,dev,gezien}
  function $(i){return document.getElementById(i);}
  function esc(t){return String(t==null?'':t).replace(/[&<>"]/g,function(c){return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c];});}
  function melding(t){var e=$('bkosMelding'); e.textContent=t; e.style.display=t?'block':'none';}
  function lsLees(){try{return JSON.parse(localStorage.getItem(LS)||'{}')||{};}catch(e){return {};}}
  function lsBewaar(){
    var o={}; Object.keys(bekend).forEach(function(k){ var b=bekend[k]; o[k]={id:b.id,naam:b.naam,boot:b.boot,ip:b.ip,ap:b.ap}; });
    try{localStorage.setItem(LS,JSON.stringify(o));}catch(e){}
  }

  // WebSocket-achtig object zodat de bestaande pagina ongewijzigd werkt.
  function BleSocket(dev){
    window.BKOS_VIA_INTERNET=false;
    var s=this; s.readyState=0; s.onopen=s.onclose=s.onmessage=s.onerror=null;
    var rx=null, txc=null, buf=[], schrijfKetting=Promise.resolve(), dec=new TextDecoder('utf-8');
    function sluit(){ if(s.readyState===3) return; s.readyState=3; if(s.onclose) s.onclose({}); }
    s.close=function(){ try{ if(dev.gatt.connected) dev.gatt.disconnect(); }catch(e){} sluit(); };
    s.send=function(tekst){
      var b=new TextEncoder().encode(tekst), delen=[], N=19;       // 19+1 byte past in elke MTU
      for(var i=0;i<b.length;i+=N){ var d=new Uint8Array(Math.min(N,b.length-i)+1); d[0]=(i+N<b.length)?1:0; d.set(b.subarray(i,i+N),1); delen.push(d); }
      delen.forEach(function(d){ schrijfKetting=schrijfKetting.then(function(){ return rx.writeValueWithResponse(d); }).catch(function(){}); });
    };
    function ontvang(ev){
      var v=new Uint8Array(ev.target.value.buffer); if(!v.length) return;
      for(var i=1;i<v.length;i++) buf.push(v[i]);
      if(v[0]===0){ var tekst=dec.decode(new Uint8Array(buf)); buf=[]; if(s.onmessage) s.onmessage({data:tekst}); }
    }
    dev.addEventListener('gattserverdisconnected', sluit);
    dev.gatt.connect().then(function(srv){ return srv.getPrimaryService(SVC); }).then(function(svc){
      return Promise.all([svc.getCharacteristic(RX), svc.getCharacteristic(TX), svc.getCharacteristic(INF)]);
    }).then(function(c){
      rx=c[0]; txc=c[1];
      c[2].readValue().then(function(v){ try{
        info=JSON.parse(new TextDecoder().decode(v));
        var b=bekend[huidigId]; if(b){ b.naam=info.naam||b.naam; b.boot=info.boot; b.ip=info.ip; b.ap=info.ap; lsBewaar(); }
        banner();
      }catch(e){} }).catch(function(){});
      txc.addEventListener('characteristicvaluechanged', ontvang);
      return txc.startNotifications();
    }).then(function(){
      s.readyState=1; $('bkosStart').style.display='none'; if(s.onopen) s.onopen({});
    }).catch(function(e){ if(s.onerror) s.onerror(e); sluit(); });
  }

  // Via internet: echte WebSocket naar de relay, die de berichten met de boordcomputer uitwisselt.
  // Zelfde gedrag als een WebSocket naar de boordcomputer zelf; relay-statusberichten worden hier afgevangen.
  function RelaySocket(boot){
    window.BKOS_VIA_INTERNET=true;   // webapp: geen pincode, geen BERICHT (ingelogd met Google)
    var s=this; s.readyState=0; s.onopen=s.onclose=s.onmessage=s.onerror=null;
    var w=null, dicht=false, geopend=false, gegevens=false;
    s.send=function(t){ if(w&&w.readyState===1) w.send(t); };
    s.close=function(){ dicht=true; if(w) try{w.close();}catch(e){} };
    melding('Verbinden met '+(boot.naam||'de boot')+' via internet…');
    var token=null;
    fbAuth.currentUser.getIdToken().then(function(tok){
      token=tok;
      // Eerst controleren (gewone https-aanvraag): bij een weigering zie je de echte reden
      return fetchEcht(RELAY+'/check?boot='+encodeURIComponent(boot.id),{headers:{'Authorization':'Bearer '+tok}}).then(function(r){ return r.json(); });
    }).then(function(c){
      if(dicht) return;
      if(!c||!c.ok){ throw new Error((c&&c.fout)||'controle mislukt'); }
      var tok=token;
      w=new WebSocket(RELAY.replace('https','wss')+'/verbind?boot='+encodeURIComponent(boot.id)+'&token='+encodeURIComponent(tok));
      w.onopen=function(){ geopend=true; };
      // Komt er na "online" binnen 15 s niets van de boordcomputer, dan hangt zijn verbinding (bv. net van netwerk gewisseld)
      setTimeout(function(){ if(!dicht && geopend && !gegevens){
        BKOS_UI.terug();
        melding((boot.naam||'De boot')+' reageert niet via internet. Staat ONLINE TOEGANG op de boordcomputer op VERBONDEN? Na een netwerkwissel kan dat tot 2 minuten duren.');
      } }, 15000);
      w.onmessage=function(ev){
        if(typeof ev.data==='string' && ev.data.indexOf('{"t":"relay"')===0){
          try{ var r=JSON.parse(ev.data);
            if(r.status==='online'){ melding(''); if(s.readyState!==1){ s.readyState=1; $('bkosStart').style.display='none'; banner(); if(s.onopen) s.onopen({}); } }
            else if(r.status==='offline'){ melding(esc(boot.naam||'De boot')+' is nu niet online (geen internet aan boord, of ONLINE TOEGANG staat uit).'); }
          }catch(e){}
          return;
        }
        if(!gegevens){ gegevens=true; melding(''); }
        if(s.onmessage) s.onmessage(ev);
      };
      w.onclose=function(ev){
        if(!geopend && !dicht) melding('Geen verbinding met de BKOS-server: '+(navigator.onLine?'geen toegang tot deze boot of inloggen verlopen (log opnieuw in).':'geen internet.'));
        s.readyState=3; if(s.onclose) s.onclose({});
      };
      w.onerror=function(e){ if(s.onerror) s.onerror(e); };
    }).catch(function(e){
      dicht=true; s.readyState=3;
      BKOS_UI.terug();
      melding('Verbinden lukt niet: '+((e&&e.message)||e));
    });
  }
  function relayVraag(pad,body){
    return fbAuth.currentUser.getIdToken().then(function(tok){
      return fetchEcht(RELAY+pad,{method:body?'POST':'GET',headers:{'Authorization':'Bearer '+tok,'Content-Type':'application/json'},body:body?JSON.stringify(body):undefined});
    }).then(function(r){ return r.json(); });
  }
  function onlineTeken(){
    var h='';
    onlineBoten.forEach(function(b){
      h+='<div><button class="tegel '+(b.online?'in':'uit')+'" onclick="BKOS_UI.openOnline(\''+esc(b.id)+'\')">'
        +'<span class="ico">&#127760;</span><span><b>'+esc(b.naam||'Boot')+'</b>'
        +'<small><span class="dot"></span>'+(b.online?'online':'offline')+'</small></span></button></div>';
    });
    $('bkosOnlineTegels').innerHTML=h;
  }
  var autoGeprobeerd=false;
  function onlineLaad(){
    relayVraag('/boten').then(function(d){
      if(d&&d.ok){
        onlineBoten=d.boten||[]; onlineTeken();
        // Eenmaal gekoppeld: bij het openen van de app meteen naar de (laatst gebruikte) boot
        if(!autoGeprobeerd && !online && !device){
          autoGeprobeerd=true;
          var laatste=''; try{ laatste=localStorage.getItem('bkos_app_laatste')||''; }catch(e){}
          var kies=null; onlineBoten.forEach(function(b){ if(b.online && (b.id===laatste || onlineBoten.length===1)) kies=b; });
          if(kies) BKOS_UI.openOnline(kies.id);
        }
      } else if(d&&d.fout) melding('Server: '+d.fout);
    }).catch(function(){});
  }
  var fetchEcht=window.fetch.bind(window);

  function banner(){
    var b=$('botenBalk'); if(!b) return;
    $('botenNaam').textContent=(info&&(info.boot||info.naam))||'BKOS';
    $('botenBtn').style.display=''; $('botenBtn').onclick=function(){ BKOS_UI.terug(); };
    b.style.display='flex';
    var t=(online?'Via internet':'Bluetooth')+': berichten, bestanden en foto’s werken alleen via WiFi aan boord.', adr=info&&(info.ip||info.ap), x=$('bkosBanner');
    if(online) $('botenNaam').textContent=online.naam||'Boot';
    if(adr) t+=' <a href="http://'+adr+'/">Open via WiFi ('+adr+')</a>';
    t+=' &middot; <a href="#" onclick="BKOS_UI.foto();return false;">'+(window.BKOS_FOTO()?'andere foto':'eigen foto')+'</a>';
    if(window.BKOS_FOTO()) t+=' &middot; <a href="#" onclick="BKOS_UI.fotoWeg();return false;">geen foto</a>';
    x.innerHTML=t; x.style.display='block';
  }

  // Zonder netwerk-endpoints (alleen WiFi): netjes falen i.p.v. 404's van github.io
  function fetchUit(){ window.fetch=function(u,o){
    if(typeof u==='string' && u.indexOf('fonts/')===0) return fetchEcht(u,o);   // lettertypen staan in de app zelf
    return Promise.reject(new Error('Alleen via WiFi'));
  }; }
  // Eigen achtergrondfoto (HAVEN-scherm) per apparaat, alleen in deze browser; de boordcomputer stuurt geen foto's.
  var FOTO_LS='bkos_app_foto';
  window.BKOS_FOTO=function(){
    var eigen=''; try{ eigen=localStorage.getItem(FOTO_LS)||''; }catch(e){}
    if(eigen) return eigen;
    // Geen eigen foto: dezelfde standaardfoto als op de boordcomputer (fotos/N.jpg in de app zelf);
    // toont de boot een eigen (geüploade) foto, dan de eerste standaardfoto.
    var hf=(window.BKS&&BKS.S&&BKS.S.ui&&BKS.S.ui.hf)||'', m=/ingebakken\?i=(\d+)/.exec(hf);
    return 'fotos/'+(m?(parseInt(m[1],10)+1):1)+'.jpg';
  };
  function fotoKiezen(){
    var inp=document.createElement('input'); inp.type='file'; inp.accept='image/*';
    inp.onchange=function(){
      var f=inp.files&&inp.files[0]; if(!f) return;
      var img=new Image(), url=URL.createObjectURL(f);
      img.onload=function(){
        var c=document.createElement('canvas'); c.width=800; c.height=480; var x=c.getContext('2d');
        var sc=Math.max(800/img.width,480/img.height), w=img.width*sc, h=img.height*sc;
        x.drawImage(img,(800-w)/2,(480-h)/2,w,h); URL.revokeObjectURL(url);
        try{ localStorage.setItem(FOTO_LS,c.toDataURL('image/jpeg',0.82)); }catch(e){ alert('Foto te groot om te bewaren.'); return; }
        if(window.bkosTeken) try{ bkosTeken(); }catch(e){}
      };
      img.src=url;
    };
    inp.click();
  }

  window.BKOS_TRANSPORT={ maak:function(){
    if(online) return (huidigSocket=new RelaySocket(online));
    return device? (huidigSocket=new BleSocket(device)) : null;
  } };

  // ── Tegels ──
  function registreer(dev){
    var b=bekend[dev.id]; if(!b) b=bekend[dev.id]={id:dev.id,naam:dev.name||'Boordcomputer'};
    if(dev.name) b.naam=dev.name;
    if(b.dev===dev) return b;
    b.dev=dev;
    if(dev.watchAdvertisements){
      dev.addEventListener('advertisementreceived',function(){ b.gezien=Date.now(); teken(); });
      try{ dev.watchAdvertisements().catch(function(){}); }catch(e){}
    }
    return b;
  }
  function teken(){
    var ids=Object.keys(bekend), h='', nu=Date.now();
    ids.forEach(function(id){
      var b=bekend[id], in_=b.gezien&&nu-b.gezien<20000, kan=!!b.dev;
      h+='<div><button class="tegel '+(in_?'in ':'')+(kan?'':'uit')+'" onclick="BKOS_UI.open(\''+esc(id)+'\')">'
        +'<span class="ico">&#9875;</span><span><b>'+esc(b.boot||b.naam)+'</b>'
        +'<small><span class="dot"></span>'+(in_?'in bereik':kan?'Bluetooth':'opnieuw koppelen')+'</small></span></button>'
        +((b.ip||b.ap)?'<a class="wifi" href="http://'+esc(b.ip||b.ap)+'/">via WiFi</a>':'')+'</div>';
    });
    $('bkosTegels').innerHTML=h;
    $('bkosSub').textContent=ids.length?'Je boordcomputers. Tik op een tegel om te verbinden.':'Nog geen boordcomputer gekoppeld. Tik hieronder op zoeken; dat hoeft per boordcomputer maar één keer.';
  }
  function scanStart(){
    if(!navigator.bluetooth) return;
    if(navigator.bluetooth.getDevices){
      navigator.bluetooth.getDevices().then(function(devs){ devs.forEach(registreer); teken(); }).catch(function(){});
    }
  }
  function verbind(b){
    if(!b||!b.dev){ melding('Deze boordcomputer moet opnieuw gekoppeld worden: tik op "Boordcomputer zoeken".'); return; }
    melding(''); device=b.dev; huidigId=b.id; fetchUit(); connect();
  }

  window.BKOS_UI={
    zoek:function(){
      melding('');
      if(!navigator.bluetooth){ melding(uitleg()); return; }
      navigator.bluetooth.requestDevice({filters:[{services:[SVC]}]}).then(function(d){
        var b=registreer(d); b.gezien=Date.now(); lsBewaar(); teken(); verbind(b);
      }).catch(function(e){ if(e&&e.name!=='NotFoundError') melding('Bluetooth: '+(e.message||e)); else melding('Geen boordcomputer (master) gevonden. Staat Bluetooth-app aan in CONFIG → VERBINDINGEN?'); });
    },
    open:function(id){ online=null; verbind(bekend[id]); },
    openOnline:function(id){
      var b=null; onlineBoten.forEach(function(x){ if(x.id===id) b=x; });
      if(!b) return;
      melding(''); device=null; info=null; online=b; fetchUit(); connect();
      try{ localStorage.setItem('bkos_app_laatste',b.id); }catch(e){}
    },
    inloggen:function(){
      melding('');
      fbAuth.signInWithPopup(new firebase.auth.GoogleAuthProvider()).catch(function(e){
        if(e&&e.code==='auth/popup-blocked') return fbAuth.signInWithRedirect(new firebase.auth.GoogleAuthProvider());
        if(e&&e.code!=='auth/popup-closed-by-user') melding('Inloggen mislukt: '+(e.message||e));
      });
    },
    uitloggen:function(){ fbAuth.signOut(); },
    foto:function(){ fotoKiezen(); },
    fotoWeg:function(){ try{ localStorage.removeItem(FOTO_LS); }catch(e){} location.reload(); },
    koppel:function(){
      var c=($('bkosCode').value||'').trim().toUpperCase();
      if(c.length<6){ melding('Vul de 6 tekens van het scherm van de boordcomputer in.'); return; }
      relayVraag('/koppel',{code:c}).then(function(d){
        if(d&&d.ok){ $('bkosCode').value=''; melding(''); onlineLaad(); }
        else melding('Koppelen lukt niet: '+((d&&d.fout)||'onbekende fout'));
      }).catch(function(){ melding('Koppelen lukt niet: geen verbinding met de server.'); });
    },
    terug:function(){
      var s=huidigSocket; device=null; huidigSocket=null; online=null;
      if(s) s.close();
      $('bkosStart').style.display='flex'; $('bkosBanner').style.display='none'; $('botenBalk').style.display='none';
      teken();
    }
  };

  function uitleg(){
    var ua=navigator.userAgent;
    if(/iPhone|iPad|iPod/.test(ua)) return 'Safari ondersteunt geen Bluetooth. Open deze pagina in de browser Bluefy.';
    if(/Firefox/.test(ua)) return 'Firefox ondersteunt geen Bluetooth. Gebruik Chrome of Edge.';
    if(/Safari/.test(ua)&&!/Chrome|Chromium|Edg/.test(ua)) return 'Safari ondersteunt geen Bluetooth. Gebruik Chrome op je Mac.';
    return 'Deze browser ondersteunt geen Web Bluetooth. Gebruik Chrome of Edge (of Bluefy op iPhone).';
  }

  document.addEventListener('DOMContentLoaded',function(){
    var o=lsLees(); Object.keys(o).forEach(function(k){ bekend[k]=o[k]; });
    teken(); scanStart();
    setInterval(teken,5000);
    // Link vanaf de boordcomputer: ...app/?code=XXXXXX → na inloggen met Google vanzelf koppelen
    var linkCode=(new URLSearchParams(location.search).get('code')||'').toUpperCase().replace(/[^A-Z0-9]/g,'').slice(0,6);
    if(linkCode){ try{ history.replaceState(null,'',location.pathname); }catch(e){} }
    if(window.firebase){
      firebase.initializeApp(FB); fbAuth=firebase.auth();
      if(linkCode && $('bkosCode')){ $('bkosCode').value=linkCode; melding('Log in met Google om deze boot aan je account te koppelen.'); }
      fbAuth.onAuthStateChanged(function(u){
        $('bkosUit').style.display=u?'none':''; $('bkosIn').style.display=u?'':'none';
        if(u && linkCode){ var c=linkCode; linkCode=''; $('bkosCode').value=c; BKOS_UI.koppel(); }
        if(u){ $('bkosWie').textContent='Ingelogd als '+(u.email||u.displayName||''); onlineLaad(); }
        else { onlineBoten=[]; onlineTeken(); }
      });
      setInterval(function(){ if(fbAuth.currentUser && $('bkosStart').style.display!=='none') onlineLaad(); },20000);
    } else $('bkosOnline').style.display='none';
    $('bkosHint').textContent = navigator.bluetooth ? 'Bluetooth vindt alleen boordcomputers in master-modus.' : uitleg();
  });
})();
</script>
"""

html = html.replace("</head>", css + js + "</head>", 1)
html = re.sub(r"(<body[^>]*>)", lambda mo: mo.group(1) + overlay, html, count=1)

(root / "app").mkdir(exist_ok=True)
# Standaardfoto's (haven_fotos.h, de ingebakken voorbeelden van de boordcomputer) als app/fotos/N.jpg
fh = (root / "BKOS_NUI" / "haven_fotos.h").read_text()
(root / "app" / "fotos").mkdir(exist_ok=True)
for nr, blok in enumerate(re.findall(r'static const uint8_t haven_foto_\d+\[\] PROGMEM = \{(.*?)\};', fh, re.S), start=1):
    (root / "app" / "fotos" / f"{nr}.jpg").write_bytes(bytes(int(x, 16) for x in re.findall(r'0x[0-9A-Fa-f]{2}', blok)))
(root / "app" / "index.html").write_text(html, encoding="utf-8")
print("app/index.html geschreven,", len(html), "bytes")

# Zelfde app op brennyc86.github.io/bkos (map in de repo brennyc86.github.io), met de lettertypen erbij.
# Committen en pushen gebeurt in die repo zelf.
if STARTPAGINA.is_dir():
    import shutil
    doel = STARTPAGINA / "bkos"
    (doel / "fonts").mkdir(parents=True, exist_ok=True)
    (doel / "index.html").write_text(html, encoding="utf-8")
    for f in (root / "app" / "fonts").glob("*.bin"):
        shutil.copyfile(f, doel / "fonts" / f.name)
    (doel / "fotos").mkdir(exist_ok=True)
    for f in (root / "app" / "fotos").glob("*.jpg"):
        shutil.copyfile(f, doel / "fotos" / f.name)
    print("ook naar", doel)
