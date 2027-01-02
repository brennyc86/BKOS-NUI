#!/usr/bin/env python3
"""Genereert app/index.html (GitHub Pages) uit BKOS_NUI/webapp_html.h.

De pagina van de boordcomputer blijft de enige bron van de UI; dit script hangt er een
transportlaag onder (Web Bluetooth) en een startscherm voor. Opnieuw draaien na elke wijziging
in webapp_html.h:   python3 tools/maak_app.py
Ontwerp: docs/BKOS_APP_ONTWERP.md
"""
import json, re, sys, pathlib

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

html = html.replace("<title>BKOS Afstandsbediening</title>", "<title>BKOS Online connect</title>", 1)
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
oudf = "var url = (STAAND ? S.fotoStaand : S.fotoLiggend) || (S.ui && S.ui.hf);"
if sjs.count(oudf) != 1: sys.exit("webapp_scherm.js: keuze van de huispaneelfoto niet gevonden")
sjs = sjs.replace(oudf, "var url = window.BKOS_FOTO ? window.BKOS_FOTO() : ((STAAND ? S.fotoStaand : S.fotoLiggend) || (S.ui && S.ui.hf));")
vervang('<script src="/bkos_scherm.js"></script>', "<script>\n" + sdata + "\n" + sjs + "\n</script>")
vervang("fetch('/bkos_font.bin?f=' + nr + '&t=' + Date.now(), {cache: 'no-store'})", "fetch('fonts/' + nr + '.bin')")
# (sinds 0.2.261231.2 kent de pagina geen klassieke weergave meer; niets om om te zetten)

# Iconen (tools/maak_app_iconen.py): Brendans BK-logo, donkergroene ovaal met beige letters
ICONEN = ["favicon.svg", "favicon-16.png", "favicon-32.png", "apple-touch-icon.png", "icon-192.png", "icon-512.png",
          "icon-maskable-512.png", "logo.svg", "manifest.webmanifest"]
for _f in ICONEN:
    if not (root / "app" / _f).is_file():
        sys.exit("app/" + _f + " ontbreekt: draai eerst tools/maak_app_iconen.py")
css = r"""
<link rel="icon" href="favicon.svg" type="image/svg+xml">
<link rel="icon" href="favicon-32.png" type="image/png" sizes="32x32">
<link rel="icon" href="favicon-16.png" type="image/png" sizes="16x16">
<link rel="apple-touch-icon" href="apple-touch-icon.png">
<link rel="manifest" href="manifest.webmanifest">
<meta name="apple-mobile-web-app-title" content="BKOS Online">
<style>
#bkosStart{position:fixed;inset:0;z-index:9999;background:#06131f;color:#e6f1f7;display:flex;align-items:center;justify-content:center;padding:16px;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
#bkosStart .kaart{width:100%;max-width:420px}
#bkosStart h1{margin:0 0 4px;font-size:28px;letter-spacing:.5px;display:flex;align-items:center;gap:12px}
#bkosStart h1 img{height:34px;width:auto}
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
#bkosTegels a.wifi,#bkosOnlineTegels a.wifi{font-size:11px;color:#7fe3ff;margin-top:6px;display:inline-block}
#bkosSpraak{margin:0 0 12px;padding:10px;border-radius:10px;background:#06131f}
#bkosSpraak b{color:#7fe3ff}
#bkosSpraak input{width:100%;box-sizing:border-box;padding:8px;border-radius:8px;border:1px solid #1d4660;background:#0a1c2a;color:#e6f1f7;font:12px monospace;margin:6px 0}
#bkosSpraak button{display:inline-block;width:auto;margin:4px 6px 0 0;padding:8px 12px;font-size:13px}
#bkosBanner{display:none;position:sticky;top:0;z-index:50;background:#1b2a35;color:#ffd58a;font-size:12px;padding:6px 10px;text-align:center}
#bkosBanner a{color:#7fe3ff}
body.bkos #bkosBanner,body.bkos #botenBalk{display:none!important}  /* BKOS-weergave: beeldvullend; verlaten/foto zitten onder CONFIG (tandwiel) */
#bkosOnline{margin:0 0 16px;padding:12px;border-radius:12px;background:#0a1c2a}
#bkosOnline h2{margin:0 0 8px;font-size:15px;color:#7fe3ff}
#bkosOnline .wie{font-size:12px;color:#8fb3c7;margin:0 0 10px}
#bkosOnline .rij{display:flex;gap:8px}
#bkosOnline .rij input{flex:1;min-width:0;padding:12px;border-radius:10px;border:1px solid #1d4660;background:#06131f;color:#e6f1f7;font-size:17px;letter-spacing:3px;text-transform:uppercase}
#bkosOnline .rij button{width:auto;margin:0;padding:12px 16px}
#bkosStatus{display:none;position:fixed;left:8px;right:8px;bottom:calc(8px + env(safe-area-inset-bottom));z-index:9998;background:rgba(15,36,25,.96);color:#efe6cf;border:1px solid #d8c48e;border-radius:12px;padding:10px 12px;font:13px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;text-align:center;box-shadow:0 4px 18px rgba(0,0,0,.5)}
#bkosStatus a{color:#d8c48e;margin-left:8px;white-space:nowrap}
#bkosStart button.klein{display:inline-block;width:auto;padding:6px 10px;font-size:12px;margin:0;background:transparent;color:#8fb3c7}
</style>
<script src="https://www.gstatic.com/firebasejs/10.14.1/firebase-app-compat.js"></script>
<script src="https://www.gstatic.com/firebasejs/10.14.1/firebase-auth-compat.js"></script>
"""

overlay = r"""
<div id="bkosBanner"></div>
<div id="bkosStatus" role="status"></div>
<div id="bkosStart"><div class="kaart">
  <h1><img src="logo.svg" alt="">BKOS Online connect</h1>
  <p id="bkosSub">Je Bootcomputers. Tik op een tegel om te verbinden.</p>
  <button class="lbStart" onclick="BKOS_LB.toon()">&#128214; Logboek</button>
  <div id="bkosOnline">
    <h2>&#127760; Via internet</h2>
    <div id="bkosUit"><button onclick="BKOS_UI.inloggen()">Inloggen met Google</button>
      <div class="wie">Daarna kun je je boot overal ter wereld bedienen. Zet op de Bootcomputer CONFIG &rarr; TOEGANG &rarr; ONLINE TOEGANG aan.</div></div>
    <div id="bkosIn" style="display:none">
      <div class="wie"><span id="bkosWie"></span> <button class="klein" onclick="BKOS_UI.uitloggen()">uitloggen</button></div>
      <div id="bkosOnlineTegels" class="bkosRaster"></div>
      <div id="bkosSpraak" style="display:none"></div>
      <div class="wie">Boot toevoegen: op de Bootcomputer CONFIG &rarr; TOEGANG &rarr; KOPPELEN, en die code hier invullen.</div>
      <div class="rij"><input id="bkosCode" maxlength="6" placeholder="CODE" autocomplete="off"><button onclick="BKOS_UI.koppel()">Koppelen</button></div>
    </div>
  </div>
  <h2 style="margin:0 0 8px;font-size:15px;color:#7fe3ff">&#128246; Via Bluetooth</h2>
  <div id="bkosTegels"></div>
  <button class="sec" id="bkosBtnZoek" onclick="BKOS_UI.zoek()">+ Bootcomputer zoeken</button>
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
  var RELAY='https://bkos-relay.brennycc86.workers.dev', online=null, onlineBoten=[], fbAuth=null, relaySpraak=false;   // relaySpraak: de relay kent /spraakinstelling (meldt hij zelf in /boten)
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
    var s=this; s.readyState=0; s.onopen=s.onclose=s.onmessage=s.onerror=null; s.ble=true;   // logboek: telefoonpositie alleen via Bluetooth (= aan boord)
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
      if(v[0]===0){ var tekst=dec.decode(new Uint8Array(buf)); buf=[]; if(window.BKOS_LB) BKOS_LB.bericht(tekst,s); if(s.onmessage) s.onmessage({data:tekst}); }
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
  //
  // Zelfherstellend (6 dec 2026): na lang openstaan, slaapstand of een netwerkwissel viel de app vroeger terug
  // naar het startscherm ("inlog kwijt"): één mislukte poging (token verversen zonder netwerk, /check,
  // boot even offline, 15 s geen gegevens) = terug() zonder nieuwe poging. Nu blijft de app bij de boot en
  // probeert hij stil opnieuw (oplopende wachttijd tot 30 s, meteen bij terugkomen in beeld of weer internet),
  // met een balk onderin die zegt wat er aan de hand is. Alleen als het echt niet kan (account niet gekoppeld,
  // uitgelogd bij Google, of de allereerste verbinding lukt 3x niet) terug naar het startscherm.
  var relay={reden:'', fouten:0, tokenVers:false, wekker:null, wekTimer:null, ooitVerbonden:false, authKlaar:false, parkTimer:null, sinds:0};
  function startZichtbaar(){ return $('bkosStart').style.display!=='none'; }
  function relayStatus(t, klaar){
    var b=$('bkosStatus'); if(!b) return;
    if(!t || !online){ b.style.display='none'; return; }
    if(startZichtbaar()){ b.style.display='none'; melding(t); return; }
    melding('');
    b.innerHTML='<span>'+esc(t)+'</span>'
      +(klaar?'':' <a href="#" onclick="BKOS_UI.nuProberen();return false;">nu proberen</a>')
      +' <a href="#" onclick="BKOS_UI.terug();return false;">overzicht</a>';
    b.style.display='block';
  }
  relay.wek=function(){   // wachtende poging meteen doen (terug in beeld, weer internet, "nu proberen")
    var f=relay.wekker; if(!f) return;
    relay.wekker=null; clearTimeout(relay.wekTimer); f();
  };
  function metLimiet(p, ms, fout, bijTijd){
    return new Promise(function(ok, nee){
      var t=setTimeout(function(){ if(bijTijd) bijTijd(); nee(fout); }, ms);
      p.then(function(v){ clearTimeout(t); ok(v); }, function(e){ clearTimeout(t); nee(e); });
    });
  }
  function RelaySocket(boot){
    relay.sinds=Date.now();
    window.BKOS_VIA_INTERNET=true;   // webapp: geen pincode, geen BERICHT (ingelogd met Google)
    var s=this; s.readyState=0; s.onopen=s.onclose=s.onmessage=s.onerror=null;
    var w=null, dicht=false, gemeld=false, geopend=false, gegevens=false, authOk=false, wasOffline=false, timers=[];
    var naam=boot.naam||'De boot';
    function na(ms,f){ timers.push(setTimeout(f,ms)); }
    function stopTimers(){ timers.forEach(clearTimeout); timers=[]; }
    s.send=function(t){ if(w&&w.readyState===1) w.send(t); };
    function meldDicht(){ if(gemeld) return; gemeld=true; s.readyState=3; if(s.onclose) s.onclose({}); }   // precies één keer
    s.close=function(){
      dicht=true; stopTimers(); if(relay.wekker===start) relay.wekker=null;
      if(w && w.onclose){
        try{w.close();}catch(e){ meldDicht(); }   // w.onclose meldt het ...
        var ww=w; setTimeout(function(){ if(!gemeld){ ww.onclose=null; meldDicht(); } }, 2500);   // ... maar een dode verbinding (telefoon sliep) doet dat soms pas na minuten
      }
      else setTimeout(meldDicht,0);                                     // nog geen WebSocket (wachten/token/check)
    };
    // Poging mislukt: definitief = terug naar het startscherm, anders sluiten → de webapp verbindt opnieuw
    // (connect() na 2 s) en de volgende RelaySocket wacht de oplopende tijd af.
    function mislukt(tekst, definitief){
      if(dicht) return;
      dicht=true; stopTimers();
      if(w){ w.onclose=null; try{w.close();}catch(e){} }
      relay.fouten++; relay.reden=tekst;
      if(definitief || (!relay.ooitVerbonden && relay.fouten>=3)){
        gemeld=true; s.readyState=3; BKOS_UI.terug(); melding(tekst); return;
      }
      relayStatus(tekst+' Opnieuw proberen…');
      meldDicht();
    }
    function start(){
      if(dicht) return;
      // In de achtergrond of zonder internet niet proberen: wachten tot het weer kan (scheelt accu en foute meldingen)
      if(document.hidden){ relay.wekker=start; return; }
      if(!navigator.onLine){ relay.wekker=start; relayStatus('Geen internet op dit apparaat. Wacht tot het terug is…', true); return; }
      if(!fbAuth || !relay.authKlaar){ relay.wekker=start; return; }   // Google-inlog wordt nog ingelezen
      if(!fbAuth.currentUser){ mislukt('Je bent niet (meer) ingelogd met Google. Log opnieuw in.', true); return; }
      relayStatus(relay.fouten?(relay.reden+' Opnieuw verbinden…'):'Verbinden met '+naam+' via internet…', true);
      var token=null, vers=relay.tokenVers;
      // Niets mag eeuwig blijven hangen (na de achtergrond kan een netwerkaanvraag stil blijven staan): tijdslimieten
      metLimiet(fbAuth.currentUser.getIdToken(vers), 15000, {code:'auth/timeout'}).then(function(tok){
        token=tok;
        // Eerst controleren (gewone https-aanvraag): bij een weigering zie je de echte reden
        var ac=window.AbortController?new AbortController():null;
        return metLimiet(fetchEcht(RELAY+'/check?boot='+encodeURIComponent(boot.id),{headers:{'Authorization':'Bearer '+tok},signal:ac?ac.signal:undefined}), 12000, 'limiet', function(){ if(ac) try{ac.abort();}catch(e){} }).catch(function(){
          throw new Error('Geen verbinding met de BKOS-server'+(navigator.onLine?' (internet hapert?).':' (geen internet).'));
        }).then(function(r){
          return r.json().catch(function(){ return {ok:false, fout:'server antwoordt niet goed ('+r.status+')'}; }).then(function(c){ c=c||{}; c._status=r.status; return c; });
        });
      }, function(e){
        var code=(e&&e.code)||'';
        // Verversen van de Google-inlog mislukt. Netwerk = gewoon later opnieuw; verlopen/ingetrokken = echt uitgelogd.
        if(/network|internal|timeout/.test(code) || !navigator.onLine) throw new Error('Google-inlog verversen lukt nu niet (geen internet?).');
        var fout=new Error('Je Google-inlog is verlopen ('+(code||(e&&e.message)||e)+'). Log opnieuw in.'); fout.definitief=true; throw fout;
      }).then(function(c){
        if(dicht) return;
        if(c._status===401){
          // Token geweigerd: eerst één keer een vers token halen; lukt dat ook niet, dan blijven proberen met de reden erbij
          var eerder=relay.tokenVers; relay.tokenVers=true;
          var f4=new Error('Aanmelding bij de BKOS-server geweigerd: '+(c.fout||'onbekend')+'.'); f4.snel=!eerder; throw f4;
        }
        if(c._status===403){ var f=new Error(c.fout||'Geen toegang tot deze boot.'); f.definitief=true; throw f; }
        if(!c.ok) throw new Error('BKOS-server: '+(c.fout||'controle mislukt')+'.');
        relay.tokenVers=false;
        w=new WebSocket(RELAY.replace('https','wss')+'/verbind?boot='+encodeURIComponent(boot.id)+'&token='+encodeURIComponent(token));
        w.onopen=function(){ geopend=true; };
        na(12000,function(){ if(!geopend && !dicht) mislukt('De BKOS-server antwoordt niet (internet hapert?).'); });
        w.onmessage=function(ev){
          if(dicht) return;
          if(typeof ev.data==='string' && ev.data.indexOf('{"t":"relay"')===0){
            try{ var r=JSON.parse(ev.data);
              if(r.status==='online'){
                if(s.readyState===1 && wasOffline){
                  // De boot was weg (herstart, internet aan boord weg) en is terug: hij meldt deze verbinding opnieuw
                  // aan. Komt er geen auth_ok, dan na 12-15 s zelf opnieuw verbinden (zie hieronder).
                  wasOffline=false; gegevens=false; authOk=false; stopTimers();   // oude controles van vóór de herstart weg
                  relayStatus(naam+' is weer online, aanmelden…', true);
                  na(15000,function(){ if(!gegevens && !document.hidden) mislukt(naam+' reageert niet via internet.'); });
                }
                if(s.readyState!==1){
                  s.readyState=1; relay.ooitVerbonden=true;
                  $('bkosStart').style.display='none'; banner(); if(s.onopen) s.onopen({});
                  relayStatus(naam+' is online, gegevens ophalen…', true);
                  // Komt er daarna niets van de boordcomputer, dan hangt zijn kant (bv. net van netwerk gewisseld)
                  na(15000,function(){ if(!gegevens && !document.hidden) mislukt(naam+' reageert niet via internet. Na een herstart of netwerkwissel aan boord kan dat een paar minuten duren; de app blijft het proberen.'); });
                }
              } else if(r.status==='offline'){
                // Niet opnieuw verbinden: de relay meldt vanzelf "online" zodra de boot terug is.
                // Wel de inlog loslaten: na een herstart kent de boordcomputer deze verbinding pas weer na zijn
                // eigen aanmelding (auth_ok). Tot dan "aanmelden…" in plaats van knoppen die niets doen.
                if(s.readyState===1 && !wasOffline){ wasOffline=true; if(typeof setLock==='function') try{ setLock(false,0); }catch(e){} }
                relayStatus(naam+' is nu niet online (geen internet aan boord, of ONLINE TOEGANG staat uit). Wachten tot hij terugkomt…', true);
              }
            }catch(e){}
            return;
          }
          if(!gegevens){
            gegevens=true;
            // Gegevens maar geen auth_ok = de boordcomputer kent deze verbinding niet (bericht kwijt of al zijn
            // plekken bezet door oude verbindingen): je ziet alles maar bedienen kan niet. Opnieuw aanmelden.
            na(12000,function(){ if(!authOk && !document.hidden) mislukt('De Bootcomputer heeft deze verbinding niet aangemeld.'); });
          }
          if(typeof ev.data==='string' && ev.data.indexOf('{"t":"opnieuw_aanmelden"')===0){
            // Boordcomputer kent deze verbinding niet (meer), bv. na een herstart: meteen opnieuw verbinden
            relay.fouten=0; mislukt('De Bootcomputer kende deze verbinding niet meer.'); relay.fouten=0; return;
          }
          if(!authOk && typeof ev.data==='string' && ev.data.indexOf('{"t":"auth_ok"')===0){
            authOk=true; relay.fouten=0; relayStatus('');
          }
          if(window.BKOS_LB) BKOS_LB.bericht(ev.data,s);
          if(s.onmessage) s.onmessage(ev);
        };
        w.onclose=function(){
          if(dicht){ meldDicht(); return; }   // zelf gesloten (terug, hartslag, parkeren, nu proberen)
          if(!geopend){ mislukt('Geen verbinding met de BKOS-server'+(navigator.onLine?'.':' (geen internet).')); return; }
          dicht=true; stopTimers();
          relayStatus('Verbinding met '+naam+' weggevallen. Opnieuw verbinden…', true);
          meldDicht();
        };
        w.onerror=function(e){ if(s.onerror) s.onerror(e); };
      }).catch(function(e){
        mislukt((e&&e.message)||String(e), !!(e&&e.definitief));
        if(e&&e.snel) relay.fouten=Math.max(0, relay.fouten-1);   // vers token: meteen herkansen
      });
    }
    // Oplopende wachttijd na mislukte pogingen (bovenop de 2 s van de webapp): 0, 2, 4, 8, 16, 30 s
    var wacht=relay.fouten ? Math.min(30000, 1000*Math.pow(2, relay.fouten)) : 0;
    if(wacht && !document.hidden){
      relayStatus(relay.reden+' Nieuwe poging over '+Math.round(wacht/1000)+' s.');
      relay.wekker=start; relay.wekTimer=setTimeout(function(){ if(relay.wekker===start){ relay.wekker=null; start(); } }, wacht);
    } else start();
  }
  // Terug in beeld / weer internet: wachtende poging meteen, en een verbinding die tijdens de slaap stil is
  // gevallen meteen vervangen (de hartslag van de webapp zou er anders tot 15 s over doen).
  function relayWakker(){
    if(!online) return;
    clearTimeout(relay.parkTimer); relay.parkTimer=null;
    if(document.hidden) return;
    relay.fouten=Math.min(relay.fouten,1);
    if(relay.wekker){ relay.wek(); return; }
    var stil=Date.now()-(window.wsLaatste||0);
    if(huidigSocket && huidigSocket.readyState===1 && stil>10000){ relay.fouten=0; huidigSocket.close(); }
    // Poging die al lang 'bezig' is (bv. een aanvraag die tijdens de slaap is blijven hangen): opnieuw beginnen
    else if(huidigSocket && huidigSocket.readyState===0 && Date.now()-(relay.sinds||0)>30000){ relay.fouten=0; huidigSocket.close(); }
  }
  document.addEventListener('visibilitychange',function(){
    if(!document.hidden){ relayWakker(); if(fbAuth&&fbAuth.currentUser&&startZichtbaar()) onlineLaad(); return; }
    // Lang op de achtergrond: verbinding netjes sluiten (anders blijft er bij de relay een dode verbinding
    // hangen die bij de boordcomputer een plek bezet); bij terugkomen verbindt de app vanzelf opnieuw.
    clearTimeout(relay.parkTimer);
    relay.parkTimer=setTimeout(function(){ if(document.hidden && online && huidigSocket && huidigSocket.readyState===1) huidigSocket.close(); }, 60000);
  });
  window.addEventListener('online', relayWakker);
  window.addEventListener('pageshow', function(ev){ if(ev.persisted) relayWakker(); });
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
        +'<small><span class="dot"></span>'+(b.online?'online':'offline')+'</small></span></button>'
        +(b.niveau==='eigenaar'&&relaySpraak?'<a class="wifi" href="#" onclick="BKOS_UI.spraak(\''+esc(b.id)+'\');return false;">spraakbediening</a>':'')+'</div>';
    });
    $('bkosOnlineTegels').innerHTML=h;
  }
  // Spraakbediening (Siri, later Google Home): aan/uit en sleutel per boot, bewaard in de relay (smarthome fase 1)
  function spraakToon(id,d){
    var e=$('bkosSpraak'), b=null; onlineBoten.forEach(function(x){ if(x.id===id) b=x; });
    if(!d||!d.ok){ e.innerHTML=esc((d&&d.fout)||'Lukt niet.'); e.style.display='block'; return; }
    var dt=function(ms){ return ms?new Date(ms).toLocaleString('nl-NL'):'nog nooit'; }, q='\''+esc(id)+'\'';
    var h='<b>Spraakbediening '+esc(b?b.naam:'')+'</b><br>Staat <b>'+(d.aan?'AAN':'UIT')+'</b>. '
      +'<button onclick="BKOS_UI.spraakZet('+q+',{aan:'+(d.aan?0:1)+'})">'+(d.aan?'Uitzetten':'Aanzetten')+'</button><br>';
    if(d.nieuwe_sleutel){
      h+='<div style="margin-top:8px">Je nieuwe sleutel. Bewaar hem nu: hij wordt hierna niet meer getoond.</div>'
        +'<input readonly id="bkosSpraakSl" value="'+esc(d.nieuwe_sleutel)+'" onclick="this.select()">'
        +'<button onclick="BKOS_UI.spraakKopieer()">Kopiëren</button>';
    } else h+='<div style="margin-top:8px">'+(d.sleutel?'Er is een sleutel (gemaakt '+esc(dt(d.gemaakt))+', laatst gebruikt '+esc(dt(d.gebruikt))+').':'Nog geen sleutel.')+'</div>';
    h+='<button onclick="BKOS_UI.spraakZet('+q+',{nieuw:1})">Nieuwe sleutel</button>';
    if(d.sleutel) h+='<button onclick="BKOS_UI.spraakZet('+q+',{intrekken:1})">Sleutel intrekken</button>';
    h+='<div style="margin-top:8px">Zet op de Bootcomputer ook CONFIG &rarr; TOEGANG &rarr; SMARTHOME aan. '
      +'<a href="https://github.com/brennyc86/BKOS-NUI/blob/main/docs/SMARTHOME_SIRI.md" target="_blank">Handleiding Siri</a></div>';
    e.innerHTML=h; e.style.display='block';
  }
  var autoGeprobeerd=false;
  function onlineLaad(){
    relayVraag('/boten').then(function(d){
      if(d&&d.ok){
        onlineBoten=d.boten||[]; relaySpraak=!!d.spraak; onlineTeken();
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
  window.BKOS_FETCH_ECHT=fetchEcht;   // logboek (Google Drive) ook als fetchUit actief is
  window.BKOS_BOOT=function(){ return (online&&online.naam)||(info&&(info.boot||info.naam))||''; };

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
    t+=' &middot; <a href="#" onclick="BKOS_LB.toon();return false;">logboek</a>';
    x.innerHTML=t; x.style.display='block';
  }

  // Zonder netwerk-endpoints (alleen WiFi): netjes falen i.p.v. 404's van github.io
  // Alleen de eigen paden van de boordcomputer ('/bestanden', '/bericht', ...) blokkeren. Al het andere gaat gewoon
  // door: Firebase ververst de Google-inlog via self.fetch (securetoken.googleapis.com). Tot 28 dec 2026 blokkeerde
  // dit dat ook: na een uur (token verlopen, bv. app op de achtergrond) lukte opnieuw verbinden nooit meer, alleen
  // de app helemaal sluiten en opnieuw openen hielp.
  function fetchUit(){ window.fetch=function(u,o){
    var a=(typeof u==='string')?u:((u&&u.url)||'');
    if(a.indexOf('fonts/')===0) return fetchEcht(u,o);   // lettertypen staan in de app zelf
    var eigen=true; try{ eigen=new URL(a,location.href).origin===location.origin; }catch(e){}
    if(!eigen) return fetchEcht(u,o);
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
        // Hele foto bewaren (langste zijde max 1600 px, niet bijgesneden): de canvas snijdt zelf bij per richting
        // (liggend 5:3, staand smal) — zo blijft hij op een telefoon scherp, ook rechtop.
        var sc=Math.min(1,1600/Math.max(img.width,img.height)), w=Math.round(img.width*sc), h=Math.round(img.height*sc);
        var c=document.createElement('canvas'); c.width=w; c.height=h; var x=c.getContext('2d');
        x.drawImage(img,0,0,w,h); URL.revokeObjectURL(url);
        var ok=false; [0.85,0.75,0.6].some(function(q){ try{ localStorage.setItem(FOTO_LS,c.toDataURL('image/jpeg',q)); ok=true; }catch(e){} return ok; });
        if(!ok){ alert('Foto te groot om te bewaren.'); return; }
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
    var b=bekend[dev.id]; if(!b) b=bekend[dev.id]={id:dev.id,naam:dev.name||'Bootcomputer'};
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
    $('bkosSub').textContent=ids.length?'Je Bootcomputers. Tik op een tegel om te verbinden.':'Nog geen Bootcomputer gekoppeld. Tik hieronder op zoeken; dat hoeft per Bootcomputer maar één keer.';
  }
  function scanStart(){
    if(!navigator.bluetooth) return;
    if(navigator.bluetooth.getDevices){
      navigator.bluetooth.getDevices().then(function(devs){ devs.forEach(registreer); teken(); }).catch(function(){});
    }
  }
  function verbind(b){
    if(!b||!b.dev){ melding('Deze Bootcomputer moet opnieuw gekoppeld worden: tik op "Bootcomputer zoeken".'); return; }
    melding(''); device=b.dev; huidigId=b.id; fetchUit(); connect();
  }

  window.BKOS_UI={
    zoek:function(){
      melding('');
      if(!navigator.bluetooth){ melding(uitleg()); return; }
      navigator.bluetooth.requestDevice({filters:[{services:[SVC]}]}).then(function(d){
        var b=registreer(d); b.gezien=Date.now(); lsBewaar(); teken(); verbind(b);
      }).catch(function(e){ if(e&&e.name!=='NotFoundError') melding('Bluetooth: '+(e.message||e)); else melding('Geen Bootcomputer (master) gevonden. Staat Bluetooth-app aan in CONFIG → VERBINDINGEN?'); });
    },
    open:function(id){ online=null; verbind(bekend[id]); },
    openOnline:function(id){
      var b=null; onlineBoten.forEach(function(x){ if(x.id===id) b=x; });
      if(!b) return;
      var oud=huidigSocket; huidigSocket=null;
      if(oud){ oud.onclose=null; oud.close(); }   // anders draait een oude poging (bv. andere boot) stil door
      relay.fouten=0; relay.tokenVers=false; relay.ooitVerbonden=false; relay.wekker=null;
      melding(''); device=null; info=null; online=b; fetchUit(); connect();
      try{ localStorage.setItem('bkos_app_laatste',b.id); }catch(e){}
    },
    spraak:function(id){
      relayVraag('/spraakinstelling?boot='+encodeURIComponent(id)).then(function(d){ spraakToon(id,d); })
        .catch(function(){ spraakToon(id,{fout:'Geen verbinding met de server.'}); });
    },
    spraakZet:function(id,body){
      if(body.nieuw && !confirm('Nieuwe sleutel maken? Een oude sleutel werkt dan meteen niet meer.')) return;
      if(body.intrekken && !confirm('Sleutel intrekken? Spraakopdrachten werken dan niet meer.')) return;
      body.boot=id;
      relayVraag('/spraakinstelling',body).then(function(d){ spraakToon(id,d); })
        .catch(function(){ spraakToon(id,{fout:'Geen verbinding met de server.'}); });
    },
    spraakKopieer:function(){
      var i=$('bkosSpraakSl'); if(!i) return; i.select();
      if(navigator.clipboard) navigator.clipboard.writeText(i.value).catch(function(){ try{document.execCommand('copy');}catch(e){} });
      else try{document.execCommand('copy');}catch(e){}
    },
    nuProberen:function(){ relay.fouten=0; if(relay.wekker) relay.wek(); else if(huidigSocket) huidigSocket.close(); },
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
      if(c.length<6){ melding('Vul de 6 tekens van het scherm van de Bootcomputer in.'); return; }
      relayVraag('/koppel',{code:c}).then(function(d){
        if(d&&d.ok){ $('bkosCode').value=''; melding(''); onlineLaad(); }
        else melding('Koppelen lukt niet: '+((d&&d.fout)||'onbekende fout'));
      }).catch(function(){ melding('Koppelen lukt niet: geen verbinding met de server.'); });
    },
    terug:function(){
      var s=huidigSocket; device=null; huidigSocket=null; online=null;
      relay.wekker=null; clearTimeout(relay.wekTimer); relay.fouten=0; relayStatus(''); melding('');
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
        relay.authKlaar=true;
        if(online){
          if(u) relay.wek();   // verbinding wachtte op het inlezen van de Google-inlog
          else { BKOS_UI.terug(); melding('Je bent uitgelogd bij Google. Log opnieuw in om via internet te verbinden.'); }
        }
        $('bkosUit').style.display=u?'none':''; $('bkosIn').style.display=u?'':'none';
        if(u && linkCode){ var c=linkCode; linkCode=''; $('bkosCode').value=c; BKOS_UI.koppel(); }
        if(u){ $('bkosWie').textContent='Ingelogd als '+(u.email||u.displayName||''); onlineLaad(); }
        else { onlineBoten=[]; onlineTeken(); }
      });
      setInterval(function(){ if(fbAuth.currentUser && $('bkosStart').style.display!=='none') onlineLaad(); },20000);
    } else $('bkosOnline').style.display='none';
    $('bkosHint').textContent = navigator.bluetooth ? 'Bluetooth vindt alleen Bootcomputers in master-modus.' : uitleg();
  });
})();
</script>
"""

lb_css = (root / "tools" / "app_logboek.css").read_text(encoding="utf-8")
lb_js  = (root / "tools" / "app_logboek.js").read_text(encoding="utf-8")
# Polarsteps-import (fase 4) + havens met coördinaten uit de STROMING-module (voor het herkennen van vaaretappes)
ps_js  = (root / "tools" / "app_polarsteps.js").read_text(encoding="utf-8")
_havens = re.findall(r'\{\s*"([^"]+)",\s*"[^"]*",\s*N_\w+,\s*STROM_LAND_\w+,[^}]*?(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f\s*\}',
                     (root / "BKOS_NUI" / "stroming.cpp").read_text(encoding="utf-8"))
ps_js = "window.BKOS_HAVENS=" + json.dumps([[n, float(a), float(b)] for n, a, b in _havens], separators=(",", ":")) + ";\n" + ps_js
lb_html = """
<div id="bkosLogboek">
  <div class="lbKop"><button onclick="BKOS_LB.sluit()" aria-label="terug">&larr;</button><b>Logboek</b><button onclick="BKOS_LB.nieuw()">+ Tocht</button></div>
  <div class="lbTabs"><button class="lbTab akt" data-tab="tochten" onclick="BKOS_LB.tab('tochten')">Tochten</button><button class="lbTab" data-tab="autolog" onclick="BKOS_LB.tab('autolog')">Autolog</button><button class="lbTab" data-tab="gebeurtenissen" onclick="BKOS_LB.tab('gebeurtenissen')">Gebeurtenissen</button></div>
  <div class="lbStatusRij"><span id="lbStatus"></span><button id="lbKoppel" onclick="BKOS_LB.koppel()" style="display:none">Google Drive koppelen</button></div>
  <div id="lbInhoud"></div>
  <div id="lbToast"></div>
</div>
"""
html = html.replace("</head>", css + "<style>\n" + lb_css + "</style>\n" + js + "<script>\n" + lb_js + "</script>\n<script>\n" + ps_js + "</script>\n</head>", 1)
html = re.sub(r"(<body[^>]*>)", lambda mo: mo.group(1) + overlay + lb_html, html, count=1)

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
import os
if STARTPAGINA.is_dir() and not os.environ.get("BKOS_ALLEEN_APP"):
    import shutil
    doel = STARTPAGINA / "bkos"
    (doel / "fonts").mkdir(parents=True, exist_ok=True)
    (doel / "index.html").write_text(html, encoding="utf-8")
    for f in (root / "app" / "fonts").glob("*.bin"):
        shutil.copyfile(f, doel / "fonts" / f.name)
    (doel / "fotos").mkdir(exist_ok=True)
    for f in (root / "app" / "fotos").glob("*.jpg"):
        shutil.copyfile(f, doel / "fotos" / f.name)
    for f in ICONEN:
        shutil.copyfile(root / "app" / f, doel / f)
    print("ook naar", doel)
