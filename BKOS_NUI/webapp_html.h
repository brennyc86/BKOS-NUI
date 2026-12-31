// webapp_html.h — statische pagina voor de lokale afstandsbediening.
// Puur HTML/CSS/JS, geen externe dependencies (moet werken zonder internet).
// Praat met de firmware uitsluitend via de WebSocket op poort 8080
// (protocol: bkos_client.ino). PROGMEM: leeft in flash, niet in RAM.
#pragma once

const char WEBAPP_HTML[] PROGMEM = R"HTMLPAGE(<!DOCTYPE html>
<html lang="nl">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="theme-color" content="#000000">
<title>BKOS Afstandsbediening</title>
<style>
:root{
  --bg:#0c1a26; --surface:#152535; --surface2:#1e3347; --surface3:#243d55;
  --cyan:#00d4ff; --text:#cce4f0; --text-dim:#7a99b0;
  --green:#00dc64; --amber:#ffb400; --red:#ff3246; --border:#2a4560;
  --haven:#3c64ff; --zeilen:#00c8aa; --motor:#ff7800; --anker:#8c6428;
}
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent;}
html,body{height:100%;}
body{
  background:var(--bg);color:var(--text);
  font-family:var(--fnt-gekozen,-apple-system),-apple-system,BlinkMacSystemFont,'Segoe UI',system-ui,sans-serif;
  -webkit-user-select:none;user-select:none;
  padding-bottom:env(safe-area-inset-bottom);
}
/* Eigen vaste laag i.p.v. body{background-attachment:fixed} — die CSS-optie
   wordt door mobiele browsers (vooral iOS Safari) onbetrouwbaar/helemaal niet
   toegepast op een scrollende pagina. Een los element op position:fixed werkt
   overal wél: de foto blijft op zijn plek staan, de inhoud scrollt erover
   heen. background-size:cover + center = zo groot mogelijk en gecentreerd. */
#bgFixed{
  position:fixed;inset:0;z-index:-1;
  background-size:cover;background-position:center;background-repeat:no-repeat;
}
.wrap{max-width:640px;margin:0 auto;padding:0 14px 40px;}
a{color:var(--cyan);}

header{
  position:sticky;top:0;z-index:20;background:var(--bg);
  padding:calc(env(safe-area-inset-top) + 12px) 14px 10px;
  border-bottom:1px solid var(--border);
  display:flex;align-items:center;gap:10px;
}
header .dot{width:11px;height:11px;border-radius:50%;background:var(--red);flex:none;transition:background .2s;}
header .dot.on{background:var(--green);}
header .titel{flex:1;min-width:0;}
header .titel b{display:block;font-size:1.02rem;color:var(--cyan);letter-spacing:.5px;}
header .titel span{display:block;font-size:.72rem;color:var(--text-dim);white-space:nowrap;overflow:hidden;text-overflow:ellipsis;}
header button.lock{
  background:var(--surface2);border:1px solid var(--border);color:var(--text);
  border-radius:8px;padding:8px 12px;font-size:1.1rem;line-height:1;flex:none;
}
header button.lock.open{color:var(--green);border-color:var(--green);}
header button.lock.sdicht{color:var(--red);border-color:var(--red);}
header button.lock.sopen{color:var(--green);border-color:var(--green);}
header button.lock.smix{color:#ffe100;border-color:#ffe100;}
header button.lock.swaarsch{color:#a050ff;border-color:#a050ff;}
.kpwissel{display:flex;border:1px solid var(--cyan);border-radius:12px;overflow:hidden;margin:0 0 8px;}
.kpwissel button{flex:1;background:var(--surface2);color:var(--text-dim);border:0;padding:12px 6px;font-weight:700;font-size:1rem;letter-spacing:1px;}
.kpwissel button.act{background:var(--cyan);color:#000;}
#kamerKeuze{width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:10px;color:var(--text);font-size:.95rem;padding:10px;margin:0 0 4px;}
.slotvak{border:2px solid var(--text-dim);border-radius:14px;padding:8px 10px 10px;}
.slotvak .kop{display:flex;align-items:center;justify-content:space-between;margin:0 0 8px;font-weight:700;letter-spacing:1px;font-size:.85rem;}
.slotvak .kop button{background:none;border:1px solid var(--border);color:var(--text-dim);border-radius:8px;padding:5px 10px;font-size:.72rem;}
.slk-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(76px,1fr));gap:6px;}
.slk{position:relative;background:var(--surface2);border:2px solid var(--border);border-radius:14px;padding:12px 6px 8px;color:var(--text-dim);display:flex;flex-direction:column;align-items:center;justify-content:center;gap:6px;font-weight:700;font-size:.74rem;min-height:70px;-webkit-user-select:none;user-select:none;-webkit-touch-callout:none;touch-action:manipulation;}
.slk svg{width:26px;height:26px;}
.slk-grid.zones .slk{min-height:56px;}
/* Breed scherm (0.2.261230.10): SLOTEN als kolom rechts, licht in de themakleur; bovenin de sloten, daaronder de zones */
@media (min-width:900px){
  #tabHuis{display:grid;grid-template-columns:minmax(0,1fr) 250px;column-gap:14px;align-items:start;}
  #tabHuis > section{grid-column:1;}
  #tabHuis > #huisSlotSectie{grid-column:2;grid-row:1 / span 12;position:sticky;top:8px;}
  #huisSlotSectie .slotvak{background:rgba(0,200,255,.10);background:color-mix(in srgb, var(--cyan) 16%, transparent);border-color:var(--cyan);}
  #huisSlotSectie .slk-grid{grid-template-columns:1fr 1fr;}
}
.slk.o{color:var(--green);border-color:var(--green);}.slk.d{color:var(--red);border-color:var(--red);}.slk.m{color:#ffe100;border-color:#ffe100;}.slk.w{color:#a050ff;border-color:#a050ff;}
.slk .n{color:var(--text);text-align:center;word-break:break-word;}
.slk i{position:absolute;top:7px;right:7px;width:11px;height:11px;border-radius:50%;background:var(--red);box-shadow:0 0 0 2px #000;}
.slk i.g{background:var(--green);}
#slotOverlay .slk-grid{grid-template-columns:repeat(auto-fill,minmax(128px,1fr));}
#slotOverlay .slk{min-height:124px;font-size:.9rem;}#slotOverlay .slk svg{width:52px;height:52px;}
#slotPinOv{display:none;position:fixed;inset:0;z-index:330;background:rgba(5,10,20,.93);align-items:center;justify-content:center;padding:16px;}
#slotPinOv .kaart{background:var(--surface);border:2px solid var(--cyan);border-radius:16px;padding:16px;width:100%;max-width:360px;text-align:center;}
#slotPinOv h3{color:var(--cyan);margin:0 0 4px;letter-spacing:1px;}
#spStip{display:flex;justify-content:center;gap:8px;margin:12px 0 6px;}
#spStip b{width:34px;height:42px;border-radius:6px;background:var(--surface2);border:2px solid var(--surface3);display:flex;align-items:center;justify-content:center;}
#spStip b.v{border-color:var(--cyan);}#spStip b.v:after{content:'';width:12px;height:12px;border-radius:50%;background:var(--cyan);}
#spMeld{min-height:1.3em;font-size:.85rem;margin-bottom:8px;}
.sp-pad{display:grid;grid-template-columns:repeat(6,1fr);gap:6px;}
.sp-pad button{grid-column:span 2;background:var(--surface2);border:1px solid var(--surface3);border-radius:8px;color:var(--text);font-size:1.4rem;padding:12px 0;}
.sp-pad .nul{grid-column:span 4;}.sp-pad .del{color:var(--red);border-color:var(--red);font-size:1rem;}
.sp-pad .an,.sp-pad .ok{grid-column:span 3;font-size:1rem;}.sp-pad .an{color:var(--text-dim);}.sp-pad .ok{background:var(--green);color:#04121c;border-color:var(--green);}
.slrij button:disabled{opacity:.35;}
#slotOverlay{display:none;position:fixed;inset:0;z-index:310;background:rgba(6,19,31,.95);align-items:flex-start;justify-content:center;padding:16px;overflow:auto;}
#slotOverlay .kaart{width:100%;max-width:460px;}
#slotOverlay h2{margin:0 0 6px;color:var(--cyan);}
.slrij{display:flex;align-items:center;gap:10px;background:var(--surface2);border-radius:12px;padding:12px;margin:0 0 10px;}
.slrij b{flex:1;min-width:0;}.slrij small{display:block;font-weight:400;font-size:.72rem;color:var(--text-dim);}
.slrij .st{font-weight:700;font-size:.8rem;}.st.d{color:var(--red);}.st.o{color:var(--green);}.st.w{color:#a050ff;}
.slrij button{flex:none;min-width:84px;}
#slotPin{width:100%;font-size:1.6rem;letter-spacing:.4em;text-align:center;padding:10px;background:var(--surface2);border:1px solid var(--border);border-radius:10px;color:var(--text);margin-bottom:8px;box-sizing:border-box;}
.slin{width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;box-sizing:border-box;}
/* Schuifknop BKOS-weergave: aan (groen) = nagebouwd boordcomputerscherm, uit = klassieke webapp */
header button.schuif{background:none;border:0;color:var(--text-dim);display:flex;align-items:center;gap:7px;padding:4px 6px 4px 0;
  font-size:.74rem;font-weight:700;letter-spacing:.5px;flex:none;cursor:pointer;margin-right:4px;}
header button.schuif i{position:relative;width:40px;height:22px;border-radius:11px;background:var(--surface2);border:1px solid var(--border);transition:background .2s,border-color .2s;}
header button.schuif b{position:absolute;top:2px;left:2px;width:16px;height:16px;border-radius:50%;background:var(--text-dim);transition:left .2s,background .2s;}
header button.schuif.aan{color:var(--green);}
header button.schuif.aan i{background:var(--green);border-color:var(--green);}
header button.schuif.aan b{left:20px;background:#fff;}
header button.schuif.laden{opacity:.5;}

section{margin-top:18px;}
section h2{
  font-size:.68rem;letter-spacing:2px;text-transform:uppercase;color:var(--text-dim);
  margin-bottom:8px;padding-left:2px;
}
.grid2{display:grid;grid-template-columns:repeat(2,1fr);gap:8px;}
.grid3{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;}
.grid4{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;}
@media (max-width:400px){ .grid4{grid-template-columns:repeat(2,1fr);} }

button,input,select,textarea{font-family:inherit;}
/* Basislettertype (ORBITRON) voor veldnamen, kopjes en toelichtingen in de instellingen; wat je kunt
   veranderen (knoppen, invoer) blijft het gekozen lettertype — zelfde regels als TFT_BASIS op het toestel */
#tabInstellingen h2,#tabInstellingen label,#tabInstellingen p{font-family:var(--fnt-basis,inherit),-apple-system,system-ui,sans-serif;}
button.mbtn{
  background:var(--surface);border:1px solid var(--border);color:var(--text-dim);
  border-radius:10px;padding:14px 6px;font-size:.82rem;font-weight:600;letter-spacing:.5px;
  transition:background .15s,color .15s,border-color .15s;
}
button.mbtn.active{background:var(--acc,var(--cyan));color:#04121c;border-color:var(--acc,var(--cyan));}
button.mbtn.nood{border-color:var(--red);color:var(--red);}
button.mbtn.nood:active{background:var(--red);color:#fff;}
.taalRij{display:flex;flex-wrap:wrap;gap:6px;justify-content:center;margin-bottom:14px;}
.taalRij button{background:var(--surface2);border:1px solid var(--border);border-radius:8px;padding:6px 10px;font-size:1.15rem;line-height:1;}
.taalRij button.actief{border-color:var(--cyan);background:var(--surface3);}

button.pbtn{
  background:var(--surface);border:1px solid var(--border);color:var(--text-dim);
  border-radius:10px;padding:14px 8px;font-size:.85rem;font-weight:600;
}
button.pbtn.mix{background:#3a2a06;color:var(--amber);border-color:var(--amber);}
button.pbtn.aan{background:#063a1c;color:var(--green);border-color:var(--green);}
button.pbtn.locked, button.sw:disabled{opacity:.5;}
/* Vierkante tegels (HUIS-tab: buitenverlichting/apparaten) — mirrort de
   vierkante 3x3-tegels van het huispaneel op de boordcomputer zelf. Symbool
   dominant, naam er klein onder; een knop zonder symbool (nog) toont de naam
   op leesbare grootte in het midden (.tlabelGroot). */
.tilegrid button.pbtn{
  aspect-ratio:1;display:flex;flex-direction:column;align-items:center;justify-content:center;
  text-align:center;padding:8px;gap:4px;
}
.tilegrid .ticon{font-size:1.9rem;line-height:1;}
.tilegrid .ticon svg{width:1.9rem;height:1.9rem;}
.tilegrid .tlabel{font-size:.68rem;line-height:1.15;font-weight:600;}
.tilegrid .tlabelGroot{font-size:.85rem;line-height:1.2;font-weight:600;}

.iorow{
  display:flex;align-items:center;gap:10px;
  background:var(--surface);border:1px solid var(--border);border-radius:8px;
  padding:10px 12px;margin-bottom:6px;
}
.iorow .lbl{font-size:.68rem;color:var(--text-dim);width:34px;flex:none;font-weight:700;}
.iorow .naam{flex:1;font-size:.92rem;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;}
.iorow .badge{
  flex:none;width:12px;height:12px;border-radius:50%;background:#324a63;
}
.iorow .badge.aan{background:var(--green);}
.iorow button.sw{
  flex:none;border-radius:20px;padding:7px 16px;font-size:.78rem;font-weight:700;
  background:var(--surface2);color:var(--text-dim);border:1px solid var(--border);
}
.iorow button.sw.aan{background:var(--green);color:#04120a;border-color:var(--green);}
.iorow.ingang .naam{color:var(--text-dim);}

#netInfo{font-size:.78rem;color:var(--text-dim);line-height:1.6;padding:4px 2px;}

.tabbar{
  display:flex;gap:6px;margin-top:16px;border-bottom:1px solid var(--border);
  padding-bottom:0;overflow-x:auto;
}
.tabbtn{
  flex:1;min-width:0;background:transparent;color:var(--text-dim);border:none;
  border-bottom:2px solid transparent;padding:10px 4px;font-size:.78rem;
  font-weight:700;letter-spacing:.5px;white-space:nowrap;
}
.tabbtn.active{color:var(--cyan);border-bottom-color:var(--cyan);}
.tabpane section:first-child{margin-top:14px;}
/* Smalle telefoon (staand): 4-6 gelijk-verdeelde tabs (flex:1) knijpen dan
   dicht en lopen in elkaar over (bv. "VERBINDINGEN" past niet meer). Onder
   deze breedte krijgen de knoppen hun natuurlijke breedte terug (flex:0 0
   auto) — .tabbar's al aanwezige overflow-x:auto zorgt dan vanzelf voor
   zijwaarts scrollen i.p.v. knijpen. Breder scherm behoudt de gevulde,
   gelijk-verdeelde balk (ziet er daar juist netter uit). */
@media (max-width: 480px) {
  .tabbtn{ flex:0 0 auto; padding-left:12px; padding-right:12px; }
}

#bfInfo{font-size:.78rem;color:var(--text-dim);line-height:1.6;}
.filerow{
  display:flex;align-items:center;gap:10px;
  background:var(--surface);border:1px solid var(--border);border-radius:8px;
  padding:9px 12px;margin-bottom:6px;font-size:.85rem;
}
.filerow .naam{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;}
.filerow .naam.map{color:var(--cyan);font-weight:700;}
.filerow .grootte{font-size:.72rem;color:var(--text-dim);flex:none;}
.filerow button.del{padding:6px 12px;font-size:.78rem;color:var(--red);border-color:var(--red);flex:none;border-radius:8px;background:var(--surface2);border-width:1px;border-style:solid;}
.pbtn.hoofd{grid-column:1/-1;}
#netInfo b{color:var(--text);}

#overlay{
  position:fixed;inset:0;background:rgba(4,10,16,.82);z-index:50;
  display:flex;align-items:center;justify-content:center;padding:20px;
}
#overlay.hidden{display:none;}
#pinCard{
  background:var(--surface);border:1px solid var(--border);border-radius:14px;
  padding:26px 22px;width:100%;max-width:320px;text-align:center;
}
#pinCard h3{color:var(--cyan);font-size:1rem;margin-bottom:6px;}
#pinCard p{color:var(--text-dim);font-size:.8rem;margin-bottom:18px;}
#pinInput{
  width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:10px;
  color:var(--text);font-size:1.6rem;letter-spacing:.6em;text-align:center;padding:12px 0 12px 0.6em;
  margin-bottom:14px;
}
#pinErr{color:var(--red);font-size:.78rem;min-height:1.1em;margin-bottom:10px;}
#pinCard .row{display:flex;gap:8px;}
#pinCard button{
  flex:1;border-radius:10px;padding:12px;font-size:.9rem;font-weight:600;border:1px solid var(--border);
}
#pinCard button.ok{background:var(--cyan);color:#04121c;border-color:var(--cyan);}
#pinCard button.cancel{background:var(--surface2);color:var(--text-dim);}

#cropModal{
  position:fixed;inset:0;background:rgba(4,10,16,.94);z-index:60;
  display:flex;flex-direction:column;align-items:center;justify-content:center;
  padding:20px;
}
#cropModal.hidden{display:none;}
#cropViewport{
  width:min(88vw,420px);position:relative;overflow:hidden;
  border-radius:8px;border:2px solid var(--cyan);background:#000;touch-action:none;
}
#cropImg{position:absolute;left:0;top:0;transform-origin:0 0;user-select:none;-webkit-user-drag:none;max-width:none;}
#cropZoom{width:min(88vw,420px);margin-top:16px;accent-color:var(--cyan);}
#cropModal .row{display:flex;gap:8px;width:min(88vw,420px);}
#cropModal .row button{
  flex:1;border-radius:10px;padding:12px;font-size:.9rem;font-weight:600;border:1px solid var(--border);
}
#cropModal .row button.ok{background:var(--cyan);color:#04121c;border-color:var(--cyan);}
#cropModal .row button.cancel{background:var(--surface2);color:var(--text-dim);}
#botenBalk{display:none;background:var(--surface);border-bottom:1px solid var(--surface3);padding:6px 12px;font-size:.82rem;align-items:center;gap:8px;}
#botenBalk b{color:var(--cyan);}
#botenBalk button{margin-left:auto;background:var(--surface2);color:var(--cyan);border:1px solid var(--surface3);border-radius:8px;padding:5px 10px;font-size:.75rem;cursor:pointer;}
#botenOverlay{display:none;position:fixed;inset:0;z-index:300;background:rgba(6,19,31,.94);align-items:center;justify-content:center;padding:16px;}
#botenOverlay .kaart{width:100%;max-width:420px;}
#botenOverlay h2{margin:0 0 6px;color:var(--cyan);}
#botenOverlay p{margin:0 0 14px;font-size:.82rem;color:var(--text-dim);}
#botenOverlay button.boot{display:block;width:100%;margin:0 0 10px;padding:16px;border:0;border-radius:12px;background:var(--surface2);color:var(--text);font-size:1rem;font-weight:600;text-align:left;cursor:pointer;}
#botenOverlay button.boot.hier{background:#0e3a55;color:#7fe3ff;}
#botenOverlay button.boot small{display:block;font-weight:400;color:var(--text-dim);font-size:.72rem;margin-top:2px;}

/* ─── BKOS-weergave: het scherm van de boordcomputer, pixel voor pixel (canvas 800x480) ── */
#lkOverlay{position:fixed;inset:0;background:rgba(4,10,16,.82);z-index:56;display:flex;align-items:center;justify-content:center;padding:20px;}
#lkOverlay.hidden{display:none;}
#lkCard{background:var(--surface);border:1px solid var(--border);border-radius:14px;padding:22px 20px;width:100%;max-width:340px;}
#lkCard h3{color:var(--cyan);font-size:1rem;margin-bottom:6px;}
#lkCard p{color:var(--text-dim);font-size:.8rem;margin-bottom:14px;}
#lkCard .row{display:flex;gap:8px;margin-bottom:8px;}
#lkCard button{flex:1;border-radius:10px;padding:14px 10px;font-size:.95rem;font-weight:600;border:1px solid var(--border);background:var(--surface2);color:var(--text);}
#lkCard button.gekozen{border-color:var(--cyan);color:var(--cyan);}
#lkCard button .dot{display:inline-block;width:12px;height:12px;border-radius:50%;margin-right:8px;vertical-align:-1px;}
#lkCard button.cancel{color:var(--text-dim);}
#berOverlay{position:fixed;inset:0;background:rgba(4,10,16,.82);z-index:55;display:flex;align-items:center;justify-content:center;padding:20px;}
#berOverlay.hidden{display:none;}
#berCard{background:var(--surface);border:1px solid var(--border);border-radius:14px;padding:22px 20px;width:100%;max-width:360px;}
#berCard h3{color:var(--cyan);font-size:1rem;margin-bottom:6px;}
#berCard h3.nood{color:var(--amber);}
#berCard p{color:var(--text-dim);font-size:.8rem;margin-bottom:14px;}
#berCard input{width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:10px;color:var(--text);font-size:1rem;padding:11px 12px;margin-bottom:10px;-webkit-user-select:text;user-select:text;}
#berErr{color:var(--red);font-size:.78rem;min-height:1.1em;margin-bottom:10px;}
#berCard .row{display:flex;gap:8px;}
#berCard button{flex:1;border-radius:10px;padding:12px;font-size:.9rem;font-weight:600;border:1px solid var(--border);}
#berCard button.ok{background:var(--cyan);color:#04121c;border-color:var(--cyan);}
#berCard button.cancel{background:var(--surface2);color:var(--text-dim);}
#bkosCv,#bkosToegang{display:none;}
body.bkos #bgFixed{display:none;}
/* Eén header, daaronder het scherm zo groot als past (5:3) — de pagina zelf scrolt nooit.
   --bkTop = hoogte van header (+ eventuele bootbalk), gemeten door bkosMaat(). */
body.bkos{height:100vh;height:100dvh;overflow:hidden;display:flex;flex-direction:column;}
body.bkos header{display:none;}
/* Schermvullend (knop, F11 of als app op het beginscherm): zwart, geen rand, scherm zo groot mogelijk en gecentreerd */
body.bkos.volscherm{background:#000;justify-content:center;}
body.bkos.volscherm .wrap{margin:0 auto;border:0;border-radius:0;
  width:min(100vw,calc((100vh - var(--bkTop,0px)) * 5 / 3));width:min(100vw,calc((100dvh - var(--bkTop,0px)) * 5 / 3));}
#volToast{display:none;position:fixed;left:50%;bottom:24px;transform:translateX(-50%);z-index:70;background:var(--surface2);color:var(--text);
  border:1px solid var(--border);border-radius:10px;padding:10px 14px;font-size:.82rem;max-width:90vw;text-align:center;}   /* BKOS-weergave: geen eigen header, slotje + sync zitten in de statusbalk van het scherm */
body.bkos .wrap{
  position:relative;flex:none;max-width:none;padding:0;margin:8px auto;overflow:hidden;background:#000;
  border:2px solid var(--border);border-radius:12px;aspect-ratio:5/3;
  width:min(calc(100vw - 16px),calc((100vh - var(--bkTop,70px) - 20px - env(safe-area-inset-bottom)) * 5 / 3));
  width:min(calc(100vw - 16px),calc((100dvh - var(--bkTop,70px) - 20px - env(safe-area-inset-bottom)) * 5 / 3));
}
/* Staand venster (hoger dan breed): staande BKOS-weergave 320x480 (2:3) voor schermen die er een hebben */
/* 320 x --bkH (480..720, gezet door de canvas): de hoogte volgt het venster, de breedte blijft passen */
body.bkos .wrap.staand{aspect-ratio:320/var(--bkH,480);
  width:min(calc(100vw - 16px),calc((100vh - var(--bkTop,70px) - 20px - env(safe-area-inset-bottom)) * 320 / var(--bkH,480)));
  width:min(calc(100vw - 16px),calc((100dvh - var(--bkTop,70px) - 20px - env(safe-area-inset-bottom)) * 320 / var(--bkH,480)));}
body.bkos.volscherm .wrap.staand{width:min(100vw,calc((100vh - var(--bkTop,0px)) * 320 / var(--bkH,480)));width:min(100vw,calc((100dvh - var(--bkTop,0px)) * 320 / var(--bkH,480)));}
body.bkos .wrap.staand .tabpane,body.bkos .wrap.staand #bkosNiet,body.bkos .wrap.staand #bkosToegang{top:calc(100% * 24 / var(--bkH,480));bottom:calc(100% * 36 / var(--bkH,480));}   /* balken 24 + 36 px */
body.bkos #bkosCv{display:block;position:absolute;left:0;top:0;width:100%;height:100%;z-index:1;cursor:pointer;touch-action:none;}
body.bkos .wrap > .tabbar{display:none;}
body.bkos #tabInstellingen > .tabbar{display:none;}   /* in de BKOS-weergave kies je het onderdeel via de CONFIG-categorieën */
/* schermen die nog niet nagebouwd zijn: de gewone inhoud staat tussen de echte statusbalk (42px) en navigatiebalk (42px) */
body.bkos .wrap .tabpane{position:absolute;left:0;right:0;top:8.75%;bottom:8.75%;z-index:2;overflow-y:auto;padding:0 12px 12px;background:var(--bg);}
body.bkos .wrap.bkVolledig .tabpane{display:none !important;}
/* onderdelen BINNEN Instellingen (instSub*) gewoon in de stroom van hun ouder, niet nogmaals los over het scherm */
body.bkos #tabInstellingen .tabpane{position:static;padding:0;background:transparent;overflow:visible;}
body.bkos .wrap.geblurd .tabpane{filter:blur(8px);pointer-events:none;overflow:hidden;}
body.bkos .wrap.geblurd #bkosToegang{display:flex;}
#bkosNiet{display:none;position:absolute;left:0;right:0;top:8.75%;bottom:8.75%;align-items:center;justify-content:center;padding:16px;z-index:4;background:var(--bg);}
body.bkos .wrap.nietWeb #bkosNiet{display:flex;}
#bkosNiet .kaart{background:rgba(21,37,53,.96);border:1px solid var(--border);border-radius:12px;padding:18px 20px;max-width:380px;text-align:center;}
#bkosNiet b{display:block;color:var(--cyan);font-size:1rem;margin-bottom:6px;}
#bkosNiet p{font-size:.82rem;color:var(--text);}
#bkosToegang{position:absolute;left:0;right:0;top:8.75%;bottom:8.75%;align-items:center;justify-content:center;padding:16px;z-index:5;-webkit-backdrop-filter:blur(8px);backdrop-filter:blur(8px);}
#bkosToegang .kaart{background:rgba(21,37,53,.96);border:1px solid var(--amber);border-radius:12px;padding:18px 20px;max-width:340px;text-align:center;}
#bkosToegang b{display:block;color:var(--amber);font-size:1rem;margin-bottom:6px;}
#bkosToegang p{font-size:.82rem;color:var(--text);margin-bottom:12px;}
#bkosToegang button{background:var(--cyan);color:#04121c;border:0;border-radius:8px;padding:9px 16px;font-weight:700;cursor:pointer;}
/* tegelkeuze: boordcomputers als tegels */
#botenLijst{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:10px;}
#botenOverlay .kaart{max-width:560px;}
#botenOverlay button.boot{margin:0;min-height:96px;display:flex;flex-direction:column;justify-content:center;}
#botenOverlay button.boot .ico{font-size:1.6rem;margin-bottom:4px;}
</style>
</head>
<body>

<script src="/bkos_scherm.js"></script>
<div id="bgFixed"></div>

<header>
  <div class="dot" id="connDot"></div>
  <div class="titel">
    <b>BKOS</b>
    <span id="hdrSub">verbinden…</span>
  </div>
  <button class="schuif" id="weergBtn" onclick="bkosWissel()" title="BKOS-weergave laden"><span>BKOS</span><i><b></b></i></button>
  <button class="lock" id="slotBtn" onclick="slotOpen()" style="display:none;margin-right:6px;" title="Sloten">&#128274;</button>
  <button class="lock" id="lockBtn" onclick="lockClick()">&#128274;</button>
</header>

<div id="botenBalk"><span>&#9875; <b id="botenNaam"></b></span><button id="botenBtn" onclick="botenKies(false)" style="display:none;">ANDERE BOOT &#9662;</button></div>
<div id="botenOverlay"><div class="kaart"><h2 id="botenTitel">Kies je boot</h2><p id="botenUitleg">Boordcomputers in dit netwerk.</p><div id="botenLijst"></div><button class="boot" id="botenSluit" onclick="botenSluit()" style="background:transparent;text-align:center;color:var(--text-dim);font-weight:400;">Sluiten</button></div></div>

<div id="slotPinOv"><div class="kaart">
  <h3>CODE VOOR SLOT</h3>
  <div style="font-size:.75rem;color:var(--text-dim);">jouw pincode (4 cijfers)</div>
  <div id="spStip"></div><div id="spMeld"></div><div class="sp-pad" id="spPad"></div>
</div></div>
<div id="slotOverlay"><div class="kaart">
  <h2>&#128274; Sloten</h2>
  <p id="slotUitleg" style="margin:0 0 12px;font-size:.82rem;color:var(--text-dim);"></p>
  <div id="slotCodeVak" style="display:none;"><button class="mbtn" onclick="slotActieWacht = null; slotPinOpen('')">CODE INVOEREN</button></div>
  <div id="slotMelding" style="font-size:.82rem;min-height:1.2em;margin:8px 0;"></div>
  <div id="slotModus" style="display:none;margin-bottom:10px;"></div>
  <div id="slotLijst"></div>
  <button class="mbtn" onclick="slotSluit()" style="background:transparent;color:var(--text-dim);">Sluiten</button>
</div></div>

<div class="wrap">
  <div class="tabbar">
    <button class="tabbtn active" data-tab="info" onclick="setTab('info')">INFO</button>
    <button class="tabbtn" id="tabBtnHuis" data-tab="huis" onclick="setTab('huis')" style="display:none;">HUIS</button>
    <button class="tabbtn" id="tabBtnBoot" data-tab="boot" onclick="setTab('boot')" style="display:none;">BOOT</button>
    <button class="tabbtn" id="tabBtnIo" data-tab="io" onclick="setTab('io')" style="display:none;">IO</button>
    <button class="tabbtn" id="tabBtnFotos" data-tab="fotos" onclick="setTab('fotos')" style="display:none;">FOTOS</button>
    <button class="tabbtn" id="tabBtnLogboek" data-tab="logboek" onclick="lbOpen()" style="display:none;">LOGBOEK</button>
    <button class="tabbtn" id="tabBtnInstellingen" data-tab="instellingen" onclick="setTab('instellingen')" style="display:none;">INSTELL.</button>
  </div>

  <div id="tabInfo" class="tabpane">
    <div class="taalRij">
      <button onclick="taalZet('nl')" data-taal="nl" title="Nederlands">🇳🇱</button>
      <button onclick="taalZet('en')" data-taal="en" title="English">🇬🇧</button>
      <button onclick="taalZet('de')" data-taal="de" title="Deutsch">🇩🇪</button>
      <button onclick="taalZet('fr')" data-taal="fr" title="Français">🇫🇷</button>
      <button onclick="taalZet('es')" data-taal="es" title="Español">🇪🇸</button>
      <button onclick="taalZet('uk')" data-taal="uk" title="Українська">🇺🇦</button>
      <button onclick="taalZet('pl')" data-taal="pl" title="Polski">🇵🇱</button>
      <button onclick="taalZet('cs')" data-taal="cs" title="Čeština">🇨🇿</button>
      <button onclick="taalZet('da')" data-taal="da" title="Dansk">🇩🇰</button>
      <button onclick="taalZet('pt')" data-taal="pt" title="Português">🇵🇹</button>
      <button onclick="taalZet('it')" data-taal="it" title="Italiano">🇮🇹</button>
    </div>

    <section>
      <h2 style="display:flex;align-items:center;justify-content:space-between;">
        <span data-i18n="kopBoot">Boot &amp; eigenaar</span>
        <span id="infoEditBtn" onclick="setTab('instellingen');setSubTab('boot');" style="display:none;cursor:pointer;font-size:1rem;" title="Bewerken">&#9998;</span>
      </h2>
      <div id="pubInfo">—</div>
    </section>

    <section id="berichtSectie">
      <h2 id="berichtKop" onclick="berichtToggle()" style="cursor:pointer;display:flex;align-items:center;justify-content:space-between;">
        <span data-i18n="kopBericht">Berichten</span>
        <span id="berichtChevron">&#9660;</span>
      </h2>
      <div id="berichtBody">
        <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;" data-i18n="berichtUitleg">Stuur een bericht aan de eigenaar van deze boot — geen pincode nodig.</p>
        <input id="berichtAfzNaam" type="text" placeholder="jouw naam" data-i18n-ph="phNaam" autocomplete="off" maxlength="19" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
        <input id="berichtAfzTel" type="tel" placeholder="jouw telefoonnummer" data-i18n-ph="phTel" autocomplete="off" maxlength="15" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:10px;">

        <div style="font-size:.72rem;color:var(--red);text-transform:uppercase;letter-spacing:1px;margin-bottom:6px;" data-i18n="labelNood">Noodgeval</div>
        <div class="grid2" id="noodGrid"></div>
        <div id="noodOk" style="font-size:.78rem;min-height:1.1em;margin:6px 0 10px;"></div>

        <div class="grid2" id="berichtGrid"></div>
        <div style="display:flex;gap:8px;margin-top:8px;">
          <input id="berichtVrijeTekst" type="text" placeholder="of typ zelf een bericht…" data-i18n-ph="phVrij" maxlength="70" style="flex:1;min-width:0;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;">
          <button class="mbtn" style="flex:none;" data-i18n="btnStuur" onclick="stuurBerichtVrij()">STUUR</button>
        </div>
        <div id="berichtOk" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
      </div>
    </section>

    <section id="lockedHint">
      <p style="font-size:.78rem;color:var(--text-dim);text-align:center;padding:10px 0;"><span data-i18n="lockedHint">Bediening vereist de eigenaars- of een gastpincode.</span> <a href="#" onclick="openPin();return false;" data-i18n="ontgrendelen">Ontgrendelen &#8594;</a></p>
    </section>
  </div>

  <div>
    <div id="tabHuis" class="tabpane" style="display:none">
      <section id="kpWisselSectie">
        <div class="kpwissel"><button id="kwKamer" onclick="kamerKies(1)">KAMER</button><button id="kwHuis" onclick="kamerKies(0)">HUIS</button></div>
        <select id="kamerKeuze" style="display:none" onchange="kamerSel = +this.value; kamerKies(1)"></select>
        <div id="kamerUitleg" style="font-size:.75rem;color:var(--text-dim);"></div>
      </section>
      <section id="huisSlotSectie" style="display:none">
        <div class="slotvak"><div class="kop"><span id="huisSlotKop">SLOTEN</span><button onclick="slotOpen()">OVERZICHT</button></div>
          <div id="huisSloten" class="slk-grid"></div>
          <div class="kop" id="huisZoneKop" style="display:none;margin-top:10px;"><span>ZONES</span></div>
          <div id="huisZones" class="slk-grid zones"></div></div>
      </section>
      <section>
        <h2>Interieurverlichting</h2>
        <div class="grid3" id="huisAlgemeen"></div>
      </section>
      <section>
        <h2>Lampen</h2>
        <div id="huisLampen"></div>
      </section>
      <section id="huisBuitenSection" style="display:none">
        <h2>Buitenverlichting</h2>
        <div class="grid3 tilegrid" id="huisBuiten"></div>
      </section>
      <section id="huisApparatenSection" style="display:none">
        <h2>Apparaten</h2>
        <div class="grid3 tilegrid" id="huisApparaten"></div>
      </section>
    </div>

    <div id="tabBoot" class="tabpane" style="display:none">
      <section>
        <h2>Vaarmodus</h2>
        <div class="grid4" id="modusGrid"></div>
      </section>

      <section>
        <h2>Verlichting</h2>
        <div class="grid3" id="lichtGrid"></div>
      </section>

      <section id="paneelSection" style="display:none">
        <h2>Vaarpaneel</h2>
        <div class="grid3" id="paneelGrid"></div>
      </section>
    </div>

    <div id="tabIo" class="tabpane" style="display:none">
      <section>
        <h2>IO kanalen</h2>
        <div id="ioList"></div>
      </section>

      <section>
        <h2>Verbonden modules</h2>
        <div id="netInfo">—</div>
      </section>
    </div>

    <div id="tabFotos" class="tabpane" style="display:none">
      <section>
        <h2>Foto HAVEN-dashboard</h2>
        <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Achtergrondfoto van het HAVEN-scherm op de boordcomputer zelf. Elke upload voegt een nieuwe foto toe aan de diashow.</p>
        <div id="fotosStatus" style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">—</div>
        <input type="file" id="fotoInputHaven" accept="image/*" style="display:none">
        <button class="mbtn" id="fotoBtnHaven" onclick="document.getElementById('fotoInputHaven').click()">FOTO KIEZEN &amp; BIJSNIJDEN</button>
        <div id="fotosMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        <div id="fotosLijst" style="margin-top:8px;"></div>
      </section>

      <section>
        <h2>Foto huispaneel in de webapp</h2>
        <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Eigen foto achter het huispaneel in deze webapp — apart voor liggend en staand (telefoon rechtop). Zonder eigen foto toont de webapp de HAVEN-foto van de boordcomputer; staand is dat alleen het middelste stuk, dus een eigen staande foto is daar scherper. Een nieuwe upload vervangt de oude.</p>
        <input type="file" id="agInputLiggend" accept="image/*" style="display:none">
        <input type="file" id="agInputStaand"  accept="image/*" style="display:none">
        <div class="grid2">
          <button class="mbtn" id="agBtnLiggend" onclick="document.getElementById('agInputLiggend').click()">LIGGEND</button>
          <button class="mbtn" id="agBtnStaand"  onclick="document.getElementById('agInputStaand').click()">STAAND</button>
        </div>
        <div class="grid2" style="margin-top:8px;">
          <button class="mbtn" id="agWegLiggend" onclick="achtergrondWeg('liggend')" style="display:none;">LIGGEND WEGHALEN</button>
          <button class="mbtn" id="agWegStaand"  onclick="achtergrondWeg('staand')"  style="display:none;">STAAND WEGHALEN</button>
        </div>
        <div id="agMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
      </section>

      <section>
        <h2>Opslag &amp; bestanden</h2>
        <div id="bfInfo">—</div>
        <div class="grid2" id="bfFsKeuze" style="margin-top:8px;display:none;"></div>
        <div id="bfPad" style="font-size:.75rem;color:var(--text-dim);margin:8px 0 6px;">/</div>
        <div id="bfLijst"><div style="color:var(--text-dim);font-size:.85rem;">Laden…</div></div>
      </section>
    </div>

    <div id="tabInstellingen" class="tabpane" style="display:none">
      <div class="tabbar" style="margin-top:0;">
        <button class="tabbtn active" data-subtab="boot" onclick="setSubTab('boot')">BOOT</button>
        <button class="tabbtn" data-subtab="weergave" onclick="setSubTab('weergave')">WEERGAVE</button>
        <button class="tabbtn" data-subtab="verbindingen" onclick="setSubTab('verbindingen')">VERBINDINGEN</button>
        <button class="tabbtn" data-subtab="toegang" onclick="setSubTab('toegang')">TOEGANG</button>
        <button class="tabbtn" data-subtab="backup" onclick="setSubTab('backup')">BACKUP</button>
      </div>

      <div id="instSubBoot" class="tabpane">
        <section>
          <h2>Boot</h2>
          <div id="instBoot"></div>
        </section>
        <section>
          <h2>Eigenaar</h2>
          <div id="instEig"></div>
          <button class="mbtn" style="margin-top:8px;" onclick="instellingenOpslaan()">OPSLAAN</button>
          <div id="instMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>
      </div>

      <div id="instSubWeergave" class="tabpane" style="display:none">
        <section>
          <h2>Weergave &amp; energie</h2>
          <p id="weergSyncInfo" style="font-size:.78rem;color:var(--text-dim);margin-bottom:10px;"></p>
          <div id="weergVelden"><p style="font-size:.85rem;color:var(--text-dim);">Laden&hellip;</p></div>
          <div id="weergMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
          <p style="font-size:.72rem;color:var(--text-dim);margin-top:10px;">Niet gedeeld (hangt van dit ene scherm af): scherm 180&deg; draaien, SCHERM PCLK en dubbele buffering. Die stel je in op de boordcomputer zelf.</p>
        </section>
      </div>

      <div id="instSubVerbindingen" class="tabpane" style="display:none">
        <section>
          <h2>Meldingen (Signal / WhatsApp)</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Berichten via CallMeBot bij opstart/alarm/hartslag. De lange Signal-/WhatsApp-code van CallMeBot kun je hier makkelijker plakken dan intypen op het scherm van de boordcomputer.</p>
          <div id="meldingVelden"></div>
          <div class="grid2" style="margin-top:8px;">
            <button class="mbtn" onclick="meldingOpslaan()">OPSLAAN</button>
            <button class="mbtn" onclick="meldingTest()">TESTBERICHT STUREN</button>
          </div>
          <div id="meldingMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>
      </div>

      <div id="instSubToegang" class="tabpane" style="display:none">
        <section>
          <h2>Inloggen met Google (via internet)</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Koppel je Google-account aan deze boot. Daarna bedien je hem overal ter wereld via de BKOS-app (brennyc86.github.io/bkos). Alleen op de master.</p>
          <div id="onlineStatus" style="font-size:.85rem;margin-bottom:8px;">&hellip;</div>
          <div class="grid2">
            <button class="mbtn" id="onlineAanBtn" onclick="onlineZet()">ONLINE TOEGANG</button>
            <button class="mbtn" id="onlineKoppelBtn" onclick="send({t:'online_koppel'})">KOPPELEN MET GOOGLE</button>
          </div>
          <div id="onlineCode" style="display:none;margin-top:10px;padding:12px;border-radius:10px;background:var(--surface2);text-align:center;">
            <div style="font-size:.75rem;color:var(--text-dim);">Koppelcode</div>
            <div id="onlineCodeTxt" style="font-size:2rem;font-weight:700;letter-spacing:6px;color:var(--cyan);margin:4px 0 10px;"></div>
            <a id="onlineCodeLink" class="mbtn" target="_blank" rel="noopener" style="display:block;text-decoration:none;">OPEN DE APP EN LOG IN MET GOOGLE</a>
            <div id="onlineCodeGeldig" style="font-size:.72rem;color:var(--text-dim);margin-top:6px;"></div>
          </div>
        </section>

        <section>
          <h2>Pincode wijzigen</h2>
          <input id="pinOud" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="4" placeholder="huidige pincode" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:1rem;padding:10px;margin-bottom:8px;">
          <input id="pinNieuw" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="4" placeholder="nieuwe pincode" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:1rem;padding:10px;margin-bottom:8px;">
          <button class="mbtn" onclick="pinWijzigen()">PINCODE WIJZIGEN</button>
          <div id="pinWijzMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>

        <section>
          <h2>Gasten pincodes</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">GAST = HUIS+BOOT. LOGE = ook kanalen die minimaal LOGE vereisen (bv. een slot). DELER = ook kanalen die minimaal DELER vereisen. Nooit IO/FOTOS/INSTELLINGEN — dat blijft de eigenaar.</p>
          <input id="gastNaam" type="text" placeholder="naam (optioneel)" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
          <input id="gastCode" type="text" inputmode="numeric" pattern="[0-9]*" maxlength="4" placeholder="code (optioneel — leeg = automatisch)" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
          <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Niveau</label>
          <div class="grid3" id="gastNiveauKeuze" style="margin-bottom:8px;"></div>
          <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Geldigheid</label>
          <div class="grid3" id="gastDuurKeuze" style="margin-bottom:8px;"></div>
          <div class="grid2">
            <button class="mbtn" id="gastActieBtn" onclick="gastActie()">CODE AANMAKEN</button>
            <button class="mbtn" id="gastAnnuleerBtn" onclick="gastFormReset()" style="display:none;">ANNULEER</button>
          </div>
          <div id="gastMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
          <div id="gastLijst" style="margin-top:8px;"></div>
        </section>

        <section id="slotBeheer" style="display:none;">
          <h2>Sloten: deuren, zones en toegang</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Elke slot-uitgang is een eigen deur of luik. Het nummer in de naam is de zone: **SLOT = algemene toegang, **SLOT_2 = zone 2 (bv. slaapkamer, bakskist). Een boordcomputer opent zonder pincode de algemene zone en de zones die je hem hieronder geeft; voor de rest is de pincode van een gebruiker met toegang nodig (of die van de eigenaar). Afsluiten kan altijd.</p>
          <div id="slotNamen" style="margin-bottom:10px;"></div>
          <div id="slotZones" style="margin-bottom:10px;"></div>
          <div id="slotComps" style="margin-bottom:10px;"></div>
          <h2 style="font-size:1rem;">Toegang per gebruiker</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">De gebruikers zijn de pincodes van 4 cijfers (Gasten pincodes hierboven, ook voor BKOS Offline). Vink per gebruiker zones en/of losse sloten aan, of hierboven per deur of zone wie er mag. De pincode van de eigenaar opent altijd alles. Op- en afsluiten doe je met de slotknoppen, niet hier.</p>
          <div id="stLijst" style="margin-top:8px;"></div>
          <div id="stEdit" style="display:none;border:1px solid var(--border);border-radius:10px;padding:10px;margin-top:8px;">
            <div id="stWie" style="font-weight:700;color:var(--cyan);margin-bottom:6px;"></div>
            <select id="stSoort" class="slin" onchange="slotFormSoort()">
              <option value="0">Altijd</option><option value="1">Periode (van - tot)</option><option value="2">Aantal keer openen</option><option value="3">Alleen afsluiten</option>
            </select>
            <div id="stPeriode" style="display:none;"><label style="font-size:.72rem;color:var(--text-dim);">Van</label><input id="stVan" class="slin" type="datetime-local"><label style="font-size:.72rem;color:var(--text-dim);">Tot</label><input id="stTot" class="slin" type="datetime-local"></div>
            <div id="stAantalVak" style="display:none;"><label style="font-size:.72rem;color:var(--text-dim);">Aantal keer openen</label><input id="stAantal" class="slin" type="number" min="1" max="999" value="1"></div>
            <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Zones</label>
            <div id="stZoneVink" style="margin-bottom:8px;font-size:.9rem;"></div>
            <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Losse sloten (naast de zones)</label>
            <div id="stDeurVink" style="margin-bottom:8px;font-size:.9rem;"></div>
            <label style="display:block;margin-bottom:8px;font-size:.9rem;"><input type="checkbox" id="stAan"> toegang actief (uit = gepauzeerd)</label>
            <div class="grid2">
              <button class="mbtn" id="stActieBtn" onclick="slotGebrOpslaan()">OPSLAAN</button>
              <button class="mbtn" onclick="slotFormReset()">SLUITEN</button>
            </div>
          </div>
          <div id="stMelding" style="font-size:.82rem;min-height:1.1em;margin-top:8px;"></div>
          <div id="stLink" style="font-size:.76rem;color:var(--text-dim);margin-top:8px;word-break:break-all;"></div>
        </section>

        <section>
          <h2>Geblokkeerde apparaten</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Na 3 foute pincodes mag een apparaat 5 minuten niet opnieuw proberen; elke volgende 3 foute pogingen verdubbelt dat. Bij de 30e foute poging komt het apparaat op de zwarte lijst tot je het hier vrijgeeft. Een juiste pincode zet de teller terug op nul.</p>
          <div id="blokLijst"></div>
          <button class="mbtn" onclick="blokWisAlles()" style="margin-top:8px;">ALLES VRIJGEVEN</button>
        </section>

        <section>
          <h2>Berichtlimiet</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Maximum aantal berichten per apparaat (MAC-adres) via het "bericht aan eigenaar"-formulier, voordat er gewacht moet worden — voorkomt spam. 0 = geen limiet.</p>
          <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Max. berichten — ingelogd (gast-/eigenaarscode)</label>
          <input id="blimIngelogd" type="number" min="0" max="65535" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
          <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Max. berichten — niet ingelogd</label>
          <input id="blimGast" type="number" min="0" max="65535" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
          <label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Reset-periode (uren zonder bericht voordat de teller weer op nul mag)</label>
          <input id="blimResetUren" type="number" min="0" max="65535" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
          <button class="mbtn" onclick="berichtlimietOpslaan()">OPSLAAN</button>
          <div id="blimMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>
      </div>

      <div id="instSubBackup" class="tabpane" style="display:none">
        <section>
          <h2>Instellingen exporteren/importeren</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Download alle instellingen (boot &amp; eigenaar, IO-namen/configuratie, PANEEL/LAMPEN, meldingen, gasten pincodes, WiFi, pincode — geen foto's) als één bestand. Handig bij het wisselen van bestandssysteem (SPIFFS/FATFS) of het overzetten naar een nieuwe boordcomputer.</p>
          <button class="mbtn" onclick="instellingenExport()">EXPORTEREN (DOWNLOAD)</button>
          <button class="mbtn" style="margin-top:8px;" onclick="instellingenExport('io')">ALLEEN IO EXPORTEREN (namen + configuratie)</button>
          <input type="file" id="instImportInput" accept="application/json" style="display:none" onchange="instellingenImportUpload(this)">
          <button class="mbtn" style="margin-top:8px;" onclick="document.getElementById('instImportInput').click()">IMPORTEREN (BESTAND KIEZEN)</button>
          <p style="font-size:.72rem;color:var(--text-dim);margin-top:8px;">Importeren overschrijft alleen de instellingen die in het gekozen bestand staan (een IO-bestand raakt dus alleen de IO) en herstart het apparaat automatisch.</p>
          <div id="instBackupMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>
        <section>
          <h2>Firmware bijwerken</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Start de update op de boordcomputer: die zoekt de nieuwste versie in het ingestelde kanaal (beta of stabiel), downloadt hem en herstart. De voortgang zie je hier en op het scherm. De webapp verbindt na de herstart vanzelf opnieuw.</p>
          <button class="mbtn" onclick="otaWebStart()">FIRMWARE NU BIJWERKEN</button>
          <div id="otaWebMelding" style="font-size:.85rem;min-height:1.1em;margin-top:8px;"></div>
          <div id="otaWebBalk" style="display:none;height:10px;border-radius:5px;background:var(--surface2);margin-top:6px;overflow:hidden;"><div id="otaWebVul" style="height:100%;width:0;background:var(--green);"></div></div>
        </section>
        <section>
          <h2>Firmware-updates zonder pincode</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Staat dit <b>uit</b> (standaard), dan vraagt de boordcomputer de pincode voordat een update uit de Post of via CONFIG wordt gestart. Zet dit <b>aan</b> als iedereen aan boord een update mag starten. Voorgestelde <i>instellingen</i> vragen altijd de pincode.</p>
          <div id="updpinStatus" style="font-size:.85rem;margin-bottom:8px;"></div>
          <button class="mbtn" onclick="updpinZet(true)">UPDATES ZONDER PINCODE: AAN</button>
          <button class="mbtn" style="margin-top:8px;" onclick="updpinZet(false)">UPDATES ZONDER PINCODE: UIT</button>
          <div id="updpinMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>
        <section>
          <h2>Foutrapportage (GitHub-token)</h2>
          <p style="font-size:.78rem;color:var(--text-dim);margin-bottom:8px;">Plak hier het GitHub-token (fine-grained, alleen <i>issues: write</i> op BKOS-NUI-logs). Het token wordt nooit teruggestuurd naar de browser.</p>
          <div id="frapStatus" style="font-size:.85rem;margin-bottom:8px;"></div>
          <input id="frapToken" type="password" autocomplete="off" placeholder="github_pat_..." style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:8px;">
          <button class="mbtn" onclick="frapOpslaan()">TOKEN OPSLAAN + RAPPORTAGE AAN</button>
          <button class="mbtn" style="margin-top:8px;" onclick="frapAan(false)">RAPPORTAGE UIT</button>
          <div id="frapMelding" style="font-size:.78rem;min-height:1.1em;margin-top:8px;"></div>
        </section>
      </div>
    </div>
  </div>

  <div id="tabLogboek" class="tabpane" style="display:none">
    <section><h2>Logboek</h2>
      <div class="grid2" style="margin-bottom:8px;"><button class="mbtn" id="lbTabT" onclick="lbTab(0)">TOCHTEN</button><button class="mbtn" id="lbTabW" onclick="lbTab(1)">WIFI</button></div>
      <div id="lbVolledig" style="display:none;margin-bottom:8px;"><button class="mbtn" onclick="if(window.BKOS_LB)BKOS_LB.toon()">VERHALEN EN FOTO'S</button></div>
      <p id="lbOnline" style="font-size:.78rem;color:var(--text-dim);margin:0 0 8px;">Verhalen en foto's bij een tocht: in BKOS Online connect (<a href="https://online.bkos.nl/#logboek" target="_blank" rel="noopener" style="color:var(--accent,#7fe3ff)">online.bkos.nl</a>).</p>
      <div id="lbLijst" style="font-size:.86rem;">Laden&hellip;</div>
    </section>
  </div>
  <div id="tabOnbekend" class="tabpane" style="display:none">
    <section><h2 id="bkOnbekendKop">SCHERM</h2>
      <p style="font-size:.9rem;color:var(--text);">Dit scherm is op de boordcomputer geopend, maar nog niet nagebouwd in de app. Zodra het op het scherm van de boordcomputer wisselt, volgt de app dat.</p>
    </section>
  </div>
  <div id="bkosToegang"><div class="kaart"><b id="bkToegKop">Geen toegang</b><p id="bkToegTekst"></p><button id="bkToegKnop" onclick="openPin()">INLOGGEN</button></div></div>
  <div id="bkosNiet"><div class="kaart"><b id="bkNietKop"></b><p id="bkNietTekst"></p></div></div>
  <canvas id="bkosCv" width="800" height="480"></canvas>
</div>

<div id="overlay" class="hidden">
  <div id="pinCard">
    <h3>Pincode vereist</h3>
    <p>De eigenaars-pincode (zelfde als op het scherm van de boordcomputer) geeft volledige toegang. Een tijdelijke gastcode geeft alleen HUIS+BOOT.</p>
    <input id="pinInput" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="4" autocomplete="off">
    <div id="pinErr"></div>
    <div class="row">
      <button class="cancel" onclick="closePin(false)">ANNULEER</button>
      <button class="ok" onclick="submitPin()">ONTGRENDEL</button>
    </div>
  </div>
</div>

<div id="volToast"></div>
<div id="lkOverlay" class="hidden" onclick="if(event.target===this)lkSluit()">
  <div id="lkCard">
    <h3 id="lkKop">Lampgroep</h3>
    <p>Kleur voor alleen deze groep. Kies je daarna de hoofdkleur (WIT of ROOD) of wisselt die vanzelf, dan zijn alle lampen weer gelijk.</p>
    <div class="row">
      <button id="lkWit" onclick="lkKies(false)"><span class="dot" style="background:#fff"></span>WIT</button>
      <button id="lkRood" onclick="lkKies(true)"><span class="dot" style="background:#ff1e32"></span>ROOD</button>
    </div>
    <div class="row"><button class="cancel" onclick="lkSluit()">ANNULEER</button></div>
  </div>
</div>
<div id="berOverlay" class="hidden">
  <div id="berCard">
    <h3 id="berKop">Wie stuurt dit bericht?</h3>
    <p id="berTekst">De eigenaar ziet je naam en telefoonnummer, zodat hij contact met je kan opnemen.</p>
    <input id="berNaam" type="text" maxlength="19" placeholder="Je naam" autocomplete="name">
    <input id="berTel" type="tel" maxlength="15" placeholder="Je telefoonnummer" autocomplete="tel">
    <div id="berErr"></div>
    <div class="row">
      <button class="cancel" id="berAnnuleer" onclick="berSluit()">ANNULEER</button>
      <button class="ok" id="berOk" onclick="berVerstuur()">VERSTUUR</button>
    </div>
  </div>
</div>

<div id="cropModal" class="hidden">
  <p style="font-size:.78rem;color:var(--text-dim);text-align:center;margin-bottom:10px;">Sleep om te schuiven, gebruik de schuif om in/uit te zoomen. Alleen het deel in het kader wordt opgeslagen.</p>
  <div id="cropViewport"><img id="cropImg" draggable="false" alt=""></div>
  <input type="range" id="cropZoom" min="100" max="400" value="100">
  <div class="row" style="margin-top:14px;">
    <button class="cancel" onclick="cropAnnuleer()">ANNULEER</button>
    <button class="ok" onclick="cropBevestig()">GEBRUIK DIT DEEL</button>
  </div>
</div>

<script>
'use strict';
var ws = null;
var unlocked = false;
var ioData = {cnt:0,o:[],i:[],r:[],n:[],lbl:[]};
var paneelData = [];
var huispaneelData = [];
var stateData = {m:0,l:0};
var infoData = {};
var netData = {peers:[]};
var lampData = {hoofdAanwezig:false,hoofdAan:false,kleur:0,overrule:-1,items:[]};
// 0 = uitgelogd, 1 = gastcode (alleen HUIS+BOOT), 2 = eigenaar (alles) — de
// server bepaalt dit (pin_niveau() in gast.h), de client verbergt alleen de
// tabbladen die toch niets zouden mogen doen; échte afdwinging gebeurt altijd
// serverkant (WebSocket-commando's en HTTP-routes checken zelf opnieuw).
// Zelfde 4 rechtenniveaus als gast.h (server bepaalt/handhaaft dit altijd
// opnieuw — deze constanten zijn puur voor leesbare UI-vergelijkingen).
var NIVEAU_GEEN = 0, NIVEAU_GAST = 1, NIVEAU_LOGE = 2, NIVEAU_DELER = 3, NIVEAU_EIGENAAR = 4;
var NIVEAU_NAMEN = ['GEEN', 'GAST', 'LOGE', 'DELER', 'EIGENAAR'];
var niveau = 0;
var actieveTab = 'info';
var berichtOpen = true;
var instellingenData = {zeilnr:'',naam:'',boot:[],eig:[]};
var gastData = [];
var meldingData = null;

// Eén PIN, gedeeld met /haven (localStorage is per host, dus zelfde apparaat) —
// eenmaal invoeren ontgrendelt zowel bediening hier als uploaden/verwijderen
// op de HAVEN-pagina, zonder daar opnieuw te hoeven inloggen.
var PIN_KEY = 'bkos_pin';
var pendingPin = '';       // welke pin het laatste auth-verzoek gebruikte
var autoPinSilent = false; // true = automatische poging met opgeslagen pin (geen foutmelding tonen als hij niet meer klopt)

var MODI = [
  {id:0,naam:'HAVEN',kleur:'var(--haven)'},
  {id:1,naam:'ZEILEN',kleur:'var(--zeilen)'},
  {id:2,naam:'MOTOR',kleur:'var(--motor)'},
  {id:3,naam:'ANKER',kleur:'var(--anker)'}
];
var LICHT = ['UIT','AAN','AUTO'];

function esc(s){
  var d=document.createElement('div'); d.textContent=String(s); return d.innerHTML;
}

function wsUrl(){
  return 'ws://' + location.hostname + ':8080/';
}

// Hartslag: elke 5 s een ping; komt er 15 s niets terug (toestel slaapt, WiFi weg), dan is de
// verbinding dood — meteen opnieuw verbinden in plaats van te blijven doen alsof alles werkt.
var wsLaatste = 0;
setInterval(function(){
  if (!ws || ws.readyState !== 1) return;
  if (Date.now() - wsLaatste > 15000) {
    try { ws.onclose = null; ws.onmessage = null; ws.close(); } catch(e){}
    ws = null; setConn(false); unlocked = false; setLock(false, 0); connect(); return;
  }
  send({t:'ping'});
}, 5000);
function connect(){
  try{ ws = new WebSocket(wsUrl()); }catch(e){ setTimeout(connect, 2000); return; }
  ws.onopen = function(){
    wsLaatste = Date.now();
    setConn(true);
    bkosGeland = false;   // na (her)verbinden opnieuw landen op het scherm van de boordcomputer
    var saved = viaInternet() ? null : localStorage.getItem(PIN_KEY);   // BKOS Brug: Google-account, nooit een pincode
    if (saved && !unlocked) { pendingPin = saved; autoPinSilent = true; send({t:'auth', pin:saved}); }
    send({t:'slot_lijst'});   // sloten: hangslot in de kop tonen als er sloten zijn
    if (bkosAan && bkosScherm === 5) send({t:'info_scherm'});   // INFO stond al open vóór de verbinding er was
    if (bkosAan && bkosScherm === 2) send({t:'meteo_scherm'});
  };
  ws.onclose = function(){ setConn(false); unlocked=false; setLock(false, 0); setTimeout(connect, 2000); };
  ws.onerror = function(){ try{ ws.close(); }catch(e){} };
  ws.onmessage = function(ev){
    var msg;
    wsLaatste = Date.now();
    try{ msg = JSON.parse(ev.data); }catch(e){ return; }
    handleMsg(msg);
  };
}

// Brendan wil "uitgelogd" ook als expliciete, zichtbare status i.p.v. alleen
// het kleine slotje — hdrSub toont daarom voortaan verbinding + inlogstatus
// samen (bv. "verbonden · Eigenaar" / "verbonden · Uitgelogd").
var connected = false;
function _hdrSubRender(){
  var loginTekst = (typeof unlocked !== 'undefined' && unlocked) ? (NIVEAU_NAMEN[niveau] || 'Ingelogd') : (viaInternet() ? 'aanmelden…' : 'Uitgelogd');
  document.getElementById('hdrSub').textContent = (connected ? 'verbonden' : 'verbinden…') + ' · ' + loginTekst;
}
function setConn(on){
  var was = connected;
  connected = on;
  document.getElementById('connDot').className = 'dot' + (on ? ' on' : '');
  _hdrSubRender();
  bkosWebStaat();
  if (was !== on && typeof bkosAan !== 'undefined' && bkosAan && typeof bkosToon === 'function') bkosToon(bkosScherm);   // "verbinden" ↔ scherm
}

function berichtSetOpen(open){
  berichtOpen = open;
  document.getElementById('berichtBody').style.display = open ? '' : 'none';
  document.getElementById('berichtChevron').innerHTML = open ? '&#9660;' : '&#9654;';
}
function berichtToggle(){ berichtSetOpen(!berichtOpen); }

function setLock(on, niv){
  unlocked = on;
  niveau = on ? (niv || 0) : 0;
  if (!on) bkosGeland = false;   // volgende inlog (pincode) landt weer op het scherm van de boordcomputer
  _hdrSubRender();
  var b = document.getElementById('lockBtn');
  b.className = 'lock' + (on ? ' open' : '');
  b.innerHTML = on ? '&#128275;' : '&#128274;';
  document.getElementById('lockedHint').style.display = (on || viaInternet()) ? 'none' : '';
  // Ingelogd: het berichtje-blok is dan niet meer de enige manier om iets
  // te melden, dus mag ingeklapt — uitgelogd blijft het vanzelf open (de
  // enige publieke functie op deze pagina).
  berichtSetOpen(!on);
  // Bericht aan de eigenaar is voor wie (nog) niet ingelogd is en bij de boot staat; via internet nooit
  document.getElementById('berichtSectie').style.display = viaInternet() ? 'none' : '';
  // INFO is altijd zichtbaar (ook uitgelogd). Een gastcode (niveau 1-3) mag
  // HUIS+BOOT; IO/FOTOS/INSTELLINGEN blijven voorbehouden aan de eigenaar
  // (niveau 4). Server dwingt dit sowieso zelf af; dit is puur zodat iemand
  // geen tabblad ziet dat toch niets zou doen.
  var magHuisBoot = (niveau >= NIVEAU_GAST);
  var eigenaar    = (niveau >= NIVEAU_EIGENAAR);
  document.getElementById('tabBtnHuis').style.display = magHuisBoot ? '' : 'none';
  document.getElementById('tabBtnBoot').style.display = magHuisBoot ? '' : 'none';
  document.getElementById('tabBtnIo').style.display = eigenaar ? '' : 'none';
  document.getElementById('tabBtnFotos').style.display = eigenaar ? '' : 'none';
  document.getElementById('tabBtnInstellingen').style.display = eigenaar ? '' : 'none';
  document.getElementById('tabBtnLogboek').style.display = eigenaar ? '' : 'none';
  document.getElementById('infoEditBtn').style.display = eigenaar ? '' : 'none';
  var verbergTabs = eigenaar ? [] : magHuisBoot ? ['io','fotos','instellingen'] : ['huis','boot','io','fotos','instellingen'];
  // Net ingelogd (dit is de enige plek waar setLock(true, ...) aangeroepen
  // wordt): meteen naar HUIS of BOOT springen, welke van de twee ook op de
  // boordcomputer zelf het laatst actieve "thuis"-scherm was (stateData.h,
  // altijd al binnen vóórdat inloggen kan voltooien — zie bkos_client.ino),
  // i.p.v. altijd op INFO te blijven staan.
  if (on && magHuisBoot && !slotPinWacht) setTab(stateData.h ? 'huis' : 'boot');   // inloggen via het pincodevenster van een slot: blijven waar je was
  else if (verbergTabs.indexOf(actieveTab) >= 0) setTab('info');
  else setTab(actieveTab);
  // Her-render meteen met de nieuwe niveau-waarde. Zonder dit bleven
  // PANEEL/lampen-knoppen op slot staan zoals vóór het inloggen berekend was
  // (met niveau=0, want de server pusht paneel/lampen/state al vóór de
  // authenticatie) — tot toevallig een latere broadcast een her-render
  // triggerde. Vandaar "staat soms alles op slot, dan ineens niet".
  renderPaneel(); renderHuispaneel(); renderHuis(); renderState();
  bkosWebStaat();
  if (bkosAan) {
    // Net ingelogd en synchroon: meteen naar het scherm waar de boordcomputer op staat
    // Net ingelogd: altijd landen op het scherm waar de boordcomputer zelf op staat (ook bij asynchroon)
    if (on && !bkosGeland && bkosBoardScherm >= 0 && niveau >= NIVEAU_GAST) bkosLand();
    else if (bkosSyncEff() && bkosBoardScherm >= 0) bkosToon(bkosBoardScherm); else bkosToon(bkosScherm);
  }
  if (bkosScherm === 5) send({t:'info_scherm'});   // wat je op INFO mag zien hangt af van je niveau
}

function setTab(naam){
  actieveTab = naam;
  var tabs = ['info','huis','boot','io','fotos','instellingen','logboek','onbekend'];
  tabs.forEach(function(t){
    var pane = document.getElementById('tab' + t.charAt(0).toUpperCase() + t.slice(1));
    if (pane) pane.style.display = (t === naam) ? '' : 'none';
  });
  if (naam === 'fotos') { fotosInfo(); fotosLijst(); bfInfo(); bfLijst(); }
  if (naam === 'logboek') lbVraag();
  if (naam === 'instellingen') { instellingenLaden(); gastLaden(); slotToegangLaden(); meldingLaden(); weergaveLaden(); berichtlimietLaden(); blokLaden(); setSubTab(subTab); }
  document.querySelectorAll('.tabbar')[0].querySelectorAll('.tabbtn').forEach(function(btn){
    btn.classList.toggle('active', btn.getAttribute('data-tab') === naam);
  });
}

// ─── Logboek (0.2.261230.1) ──────────────────────────────────────────────────
// Vaste knop in de navigatiebalk (tussen APPS en CONFIG) en tabblad LOGBOEK. In BKOS Online connect
// (window.BKOS_LB) opent de knop het volledige logboek met verhalen en foto's (Google Drive); op de
// boordcomputer zelf (http, geen Drive) toont dit tabblad de tochten en WiFi-sessies van het toestel.
var lbData = {t: null, w: null}, lbWelk = 0;
function lbOpen(){
  if (window.BKOS_LB) { BKOS_LB.toon(); return; }
  if (bkosAan && typeof BKS !== 'undefined') bkosGa(28); else setTab('logboek');
}
function lbVraag(){ send({t:'tocht_get'}); send({t:'autolog_get'}); }
function lbTab(i){ lbWelk = i; lbTeken(); }
function _lbDt(s){ if (!s) return '?'; var d = new Date(s * 1000); return d.toLocaleDateString('nl-NL', {day:'numeric', month:'short'}) + ' ' + d.toLocaleTimeString('nl-NL', {hour:'2-digit', minute:'2-digit'}); }
function _lbDuur(s){ s = s | 0; return s >= 3600 ? Math.floor(s / 3600) + ' u ' + Math.floor(s / 60 % 60) + ' min' : Math.floor(s / 60) + ' min'; }
var LB_BRON = ['', 'IP-locatie', 'telefoon', 'eerder gemeten', 'GPS'];
function lbTeken(){
  var el = document.getElementById('lbLijst'); if (!el) return;
  document.getElementById('lbTabT').style.opacity = lbWelk === 0 ? 1 : .55;
  document.getElementById('lbTabW').style.opacity = lbWelk === 1 ? 1 : .55;
  document.getElementById('lbVolledig').style.display = window.BKOS_LB ? '' : 'none';
  document.getElementById('lbOnline').style.display = window.BKOS_LB ? 'none' : '';
  var h = '';
  if (lbWelk === 0) {
    var l = (lbData.t && lbData.t.l) || [];
    if (!l.length) h = '<p style="color:var(--text-dim)">Nog geen tochten herkend.</p>';
    l.forEach(function(r){
      var van = r.vp || r.vs || '?', naar = r.np || r.ns || '?', d = (r.v && r.a > r.v) ? _lbDuur(r.a - r.v) : '';
      h += '<div style="padding:7px 0;border-bottom:1px solid var(--surface2,#1d4660);' + (r.k ? 'opacity:.55' : '') + '">' +
        '<b>' + esc(van) + ' &rarr; ' + esc(naar) + '</b><br><small>' + esc(_lbDt(r.v)) + ' &ndash; ' + esc(_lbDt(r.a)) +
        (d ? ' (' + d + ')' : '') + ', motor ' + (r.mm | 0) + ' min' + (r.k ? ' &middot; kort ritje, telt niet als tocht' : '') + '</small></div>';
    });
  } else {
    var w = (lbData.w && lbData.w.w) || [];
    if (!w.length) h = '<p style="color:var(--text-dim)">Nog geen WiFi-sessies.</p>';
    w.forEach(function(s){
      var plek = (s.la || s.lo) ? ((s.p ? esc(s.p) + ' ' : '') + (s.la / 1e5).toFixed(s.n >= 1000 ? 2 : 5) + ', ' + (s.lo / 1e5).toFixed(s.n >= 1000 ? 2 : 5) +
        ' &plusmn;' + (s.n >= 1000 ? Math.round(s.n / 1000) + ' km' : s.n + ' m') + ' (' + LB_BRON[s.q | 0] + ')') : (s.p ? esc(s.p) : 'plek onbekend');
      h += '<div style="padding:7px 0;border-bottom:1px solid var(--surface2,#1d4660)">' +
        '<b>' + esc(s.s) + '</b>' + ((s.v & 1) ? ' <small>(open)</small>' : '') + ((s.v & 2) ? ' <small>(priv&eacute;)</small>' : '') +
        (s.nu ? ' <small style="color:var(--accent,#7fe3ff)">nu verbonden</small>' : '') +
        '<br><small>' + esc(_lbDt(s.b)) + ', ' + _lbDuur(s.d) + ' &middot; ' + plek + '</small></div>';
    });
  }
  el.innerHTML = h;
}

// ─── Lettertype van de HTML-delen = lettertype van de boordcomputer ──────────────────────────
// Het toestel heeft alleen bitmapletters (geen TTF: past niet in flash); de HTML-delen halen hetzelfde
// lettertype bij Google Fonts zodra er internet is (anders blijft het systeemlettertype).
// Volgorde = LETTERTYPEN in tools/genereer_lettertypen.py (index 1..18; 0 = klassiek).
var CSS_LETTERTYPEN = [null, ['Lexend Exa',550], ['Russo One',400], ['Texturina',600], ['Atkinson Hyperlegible',400],
  ['Lexend',600], ['Quicksand',700], ['Comfortaa',700], ['Michroma',400], ['Orbitron',600], ['Zilla Slab',400],
  ['Dancing Script',700], ['Pacifico',400], ['Great Vibes',400], ['Allura',400], ['Grenze Gotisch',650],
  ['UnifrakturMaguntia',400], ['Germania One',400], ['Oswald',500]];
var _cssFnt = -1, _cssGeladen = {};
function _cssLaad(i){
  var f = CSS_LETTERTYPEN[i]; if (!f || _cssGeladen[i]) return;
  _cssGeladen[i] = 1;
  var l = document.createElement('link'); l.rel = 'stylesheet';
  l.href = 'https://fonts.googleapis.com/css2?family=' + f[0].replace(/ /g, '+') + ':wght@' + f[1] + '&display=swap';
  document.head.appendChild(l);
}
function zetCssLettertype(i){
  i = i | 0; if (i === _cssFnt) return; _cssFnt = i;
  _cssLaad(9); _cssLaad(i);   // 9 = ORBITRON: basislettertype
  var r = document.documentElement.style;
  r.setProperty('--fnt-basis', "'Orbitron'");
  if (CSS_LETTERTYPEN[i]) r.setProperty('--fnt-gekozen', "'" + CSS_LETTERTYPEN[i][0] + "'");
  else r.setProperty('--fnt-gekozen', "monospace");   // KLASSIEK
}

var subTab = 'boot';
function setSubTab(naam){
  subTab = naam;
  ['boot','weergave','verbindingen','toegang','backup'].forEach(function(t){
    var pane = document.getElementById('instSub' + t.charAt(0).toUpperCase() + t.slice(1));
    if (pane) pane.style.display = (t === naam) ? '' : 'none';
  });
  document.getElementById('tabInstellingen').querySelector('.tabbar').querySelectorAll('.tabbtn').forEach(function(btn){
    btn.classList.toggle('active', btn.getAttribute('data-subtab') === naam);
  });
}

// Klik op het hangslot: ontgrendeld → uitloggen (opgeslagen pin vergeten),
// vergrendeld → pincode vragen.
function lockClick(){
  if (viaInternet()) { openPin(); return; }   // uitloggen kan hier niet: de toegang hoort bij je Google-account
  if (unlocked) { localStorage.removeItem(PIN_KEY); setLock(false, 0); }
  else openPin();
}

function handleMsg(msg){
  if (typeof BKS !== 'undefined') {
    BKS.zet(msg);
    if (msg.t === 'ui' && msg.fnt != null) zetCssLettertype(msg.fnt);
    if (bkosAan && (msg.t === 'ui' || msg.t === 'state' || msg.t === 'paneel' || msg.t === 'huispaneel' || msg.t === 'lampen' || msg.t === 'info' || msg.t === 'info_scherm' || msg.t === 'meteo_scherm' || msg.t === 'meteo_dag' || msg.t === 'meteo_getij' || msg.t === 'getij_stations' || msg.t === 'meteo_stroom' || msg.t === 'victron' || msg.t === 'io_full' || msg.t === 'io_delta' || msg.t === 'sloten' || msg.t === 'kamers')) bkosTeken();
  }
  switch(msg.t){
    case 'io_full':
      ioData = msg; renderIO(); break;
    case 'io_delta':
      if (msg.ch < ioData.o.length) { ioData.o[msg.ch]=msg.o; ioData.i[msg.ch]=msg.i; renderIO(); }
      break;
    case 'ota_web':
      document.getElementById('otaWebMelding').textContent = 'Update gestart: de boordcomputer zoekt de nieuwste versie...';
      break;
    case 'ota_st':
      document.getElementById('otaWebBalk').style.display = 'block';
      document.getElementById('otaWebVul').style.width = msg.p + '%';
      document.getElementById('otaWebMelding').textContent = 'Downloaden: ' + msg.p + '%' + (msg.p >= 100 ? ' — klaar, de boordcomputer herstart.' : '');
      break;
    case 'scherm':
      bkosBoardScherm = msg.s;
      if (bkosAan && !bkosGeland && unlocked && niveau >= NIVEAU_GAST) { bkosLand(); break; }   // inlog kwam vóór het scherm binnen
      if (bkosAan && bkosSyncEff()) {
        // FOTO'S & BESTANDEN is op de boordcomputer een eigen scherm (21); in de app blijft het een CONFIG-onderdeel
        if (msg.s === 21 && bkosScherm === 3 && BKS.S.cfgSectie === 'fotos') break;
        if (msg.s === 6) { BKS.S.cfgSectie = 'backup'; bkosToon(3); break; }   // UPDATE-scherm: in de app = BACKUP & UPDATES (met voortgang)
        if (msg.s === 3 && msg.c != null) BKS.S.cfgSectie = CFG_IDS[msg.c - 1] || null;
        if (msg.s === 2 && msg.m != null) {   // METEO-tabblad (+ WEER: dagdetail/dagen) volgt de boordcomputer
          var _mtVoor = BKS.meteoTabNu(), _md = BKS.zetMeteoTab(msg.m, msg.md, msg.mo);
          if (_md >= 0) send({t:'meteo_dag', d:_md});
          if (msg.m === 1 && _mtVoor !== 1) send({t:'meteo_getij'});
        }
        if (msg.s === 11 && msg.v != null) BKS.zetVicTab(msg.v);         // VICTRON-tabblad idem
        bkosToon(msg.s);
      }
      break;
    case 'tochten':
      lbData.t = msg; lbTeken(); break;
    case 'autolog':
      lbData.w = msg; lbTeken(); break;
    case 'tocht_nieuw':
      if (actieveTab === 'logboek') lbVraag(); break;
    case 'state':
      stateData = msg; renderState(); break;
    case 'net':
      netData = msg; renderNet(); break;
    case 'info':
      infoData = msg; renderInfo(); break;
    case 'paneel':
      paneelData = msg.items || []; renderPaneel(); break;
    case 'huispaneel':
      huispaneelData = msg.items || []; renderHuispaneel(); break;
    case 'lampen':
      lampData = msg; renderHuis(); break;
    case 'kamers':
      kamerData = msg; renderKamerWissel(); renderHuis(); renderHuispaneel(); renderHuisSloten(); break;
    case 'instellingen':
      instellingenData = msg; renderInstellingen(); break;
    case 'gastlijst':
      gastData = msg.items || []; renderGast(); if (slotEig() && (slotAantal || slotToegangData)) send({t:'slot_toegang_lijst'}); break;
    case 'gast_nieuw':
      renderGastNieuw(msg); break;
    case 'gast_bewerkt':
      renderGastBewerkt(msg); break;
    case 'melding':
      meldingData = msg; renderMelding(); break;
    case 'weergave':
      weergData = msg; renderWeergave(); break;
    case 'berichtlimiet':
      renderBerichtlimiet(msg); break;
    case 'blok_lijst':
      renderBlokLijst(msg); break;
    case 'online':
      renderOnline(msg); break;
    case 'sloten_info': slotInfo(msg); break;
    case 'sloten': slotRender(msg); break;
    case 'slot_toegang': slotToegangRender(msg); break;
    case 'slot_res': slotRes(msg); break;
    case 'slot_fout': slotMeld(msg.m, true); break;
    case 'slot_code_fout': slotCodeFout(msg); break;
    case 'auth_geblokkeerd':
      slotPinFout('Te vaak een onjuiste pincode.');
      if (!autoPinSilent) {
        document.getElementById('pinErr').textContent = msg.zwart
          ? 'Dit apparaat is geblokkeerd. De eigenaar kan het vrijgeven.'
          : 'Te vaak een onjuiste pincode. Probeer het over ' + Math.max(1, Math.ceil((msg.sec || 60) / 60)) + ' min opnieuw.';
      }
      autoPinSilent = false; break;
    case 'melding_test_res':
      { var mm = document.getElementById('meldingMelding'); if (mm) { mm.style.color = 'var(--green)'; mm.textContent = 'Testbericht verstuurd.'; } }
      break;
    case 'pin_wijzig_res':
      renderPinRes(msg.ok); break;
    case 'auth_ok':
      if (pendingPin) localStorage.setItem(PIN_KEY, pendingPin);
      setLock(true, msg.niveau || 0); closePin(true); send({t:'slot_lijst'}); break;
    case 'auth_fout':
      localStorage.removeItem(PIN_KEY); if (slotPinWacht) sessionStorage.removeItem('bkos_slotpin'); slotPinFout('Onjuiste pincode');
      if (!autoPinSilent) document.getElementById('pinErr').textContent = 'Onjuiste pincode';
      autoPinSilent = false; break;
    case 'auth_vereist':
      setLock(false, 0); break;
    case 'geen_recht':   // ingelogd, maar deze pincode mag dit niet (bv. losse IO-kanalen alleen voor de eigenaar)
      volToast('Dit mag je niet met deze pincode' + (unlocked ? ' (' + (NIVEAU_NAMEN[niveau] || 'gast') + ')' : '') + '. Log in met de eigenaarspincode om dit te schakelen.');
      break;
    default: break;
  }
}

// ─── Sloten (0.2.261229.2) ─────────────────────────────────────────────────────
// Eigenaar: alles zonder code. Anderen: hun eigen pincode van 4 cijfers (gebruiker van BKOS Offline); 0.2.261230.10.
var slotData = null, slotOpenNu = false, slotTimer = null, slotToegangData = null, slotBewerkIdx = -1;
function slotEig(){ return unlocked && niveau >= NIVEAU_EIGENAAR; }
// ── KAMER | HUIS (0.2.261230.6): kamerpaneel van een gekozen kamer (computer) of het huispaneel ──
var kamerData = null, kamerAan = localStorage.getItem('bkos_kp') === '1', kamerSel = +(localStorage.getItem('bkos_kpc') || -1), slotAantal = 0;
function kamerNu(){
  if (!kamerAan || !kamerData || !kamerData.k) return null;
  var k = null; kamerData.k.forEach(function(x){ if (x.c === kamerSel) k = x; });
  if (!k) kamerData.k.forEach(function(x){ if (x.c === kamerData.eigen) k = x; });
  return k || kamerData.k[0] || null;
}
function kamerKies(aan){
  kamerAan = !!aan; localStorage.setItem('bkos_kp', kamerAan ? '1' : '0'); localStorage.setItem('bkos_kpc', String(kamerSel));
  renderKamerWissel(); renderHuis(); renderHuispaneel(); renderHuisSloten();
}
function renderKamerWissel(){
  var k = kamerNu(), sel = document.getElementById('kamerKeuze'); if (!sel) return;
  document.getElementById('kwKamer').className = kamerAan ? 'act' : '';
  document.getElementById('kwHuis').className = kamerAan ? '' : 'act';
  var lijst = (kamerData && kamerData.k) || [];
  sel.style.display = (kamerAan && lijst.length > 1) ? '' : 'none';
  sel.innerHTML = lijst.map(function(x){ return '<option value="' + x.c + '"' + (k && x.c === k.c ? ' selected' : '') + '>' + esc(x.naam) + '</option>'; }).join('');
  var u = document.getElementById('kamerUitleg');
  u.textContent = !kamerAan ? 'Alles in de boot.' : (!k ? 'Nog geen kamers bekend.' : (k.ing ? 'Lampen, apparaten en sloten van deze kamer.' : 'Deze kamer is nog niet ingesteld (op dat scherm: HAVEN → KAMER → + KAMER INSTELLEN). Alleen de sloten van de kamer.'));
}
function kamerToggle(c, i){ if (needAuth()) return; send({t:'kamer_toggle', c:c, i:i}); }
function kamerLampAlles(aan){
  if (needAuth()) return; var k = kamerNu(); if (!k) return;
  (lampData.items || []).forEach(function(l){ if (k.l.indexOf(l.nr) >= 0 && !!l.aan !== aan) send({t:'lamp_toggle', nr:l.nr}); });
  if (k.ov && lampData.hoofdAanwezig && !!lampData.hoofdAan !== aan) send({t:'interieur_toggle'});
}
// ── Slotknoppen (0.2.261230.9, wens Brendan): eigen vak SLOTEN. Tik = wissel (iets open → alles dicht, alles dicht →
// openen); zonder toegang meteen het pincodevenster (pincode eigenaar = alles, pincode gebruiker = zijn zones/sloten).
// Lang drukken of OVERZICHT = alle sloten als grote knoppen. Lampje: groen = deze login opent zonder code, rood = code nodig.
var slotActieWacht = null, slotPinWacht = false, slotInfoSt = 0, _slkT = null, _slkLang = false;
function slotSvg(d){ return '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.6" stroke-linecap="round"><path d="' + (d ? 'M7.5 11V7.5a4.5 4.5 0 0 1 9 0V11' : 'M7.5 11V7.5a4.5 4.5 0 0 1 8.8-1.4') + '"/><rect x="4" y="11" width="16" height="11" rx="2.5" fill="currentColor" stroke="none"/><rect x="11" y="14" width="2" height="4.5" fill="#000"/></svg>'; }
function slotKls(st, w){ return w ? 'w' : st === 3 ? 'd' : st === 1 ? 'o' : st === 2 ? 'm' : ''; }
function slkKnop(st, w, direct, naam, k, nr, eig){
  return '<button class="slk ' + slotKls(st, w) + '" onpointerdown="slkDruk()" onpointerup="slkLos()" onpointerleave="slkLos()" oncontextmenu="return false" onclick="slkKlik(' + k + ',' + nr + ',' + (eig ? 1 : 0) + ')">' +
    '<i class="' + (direct ? 'g' : '') + '"></i>' + slotSvg(st === 3) + '<span class="n">' + esc(naam) + '</span></button>';
}
function slkDruk(){ _slkLang = false; clearTimeout(_slkT); _slkT = setTimeout(function(){ _slkLang = true; slotOpen(); }, 700); }
function slkLos(){ clearTimeout(_slkT); }
function slkKlik(k, nr, eig){ if (_slkLang) { _slkLang = false; return; } huisSlotTik(k, nr, eig); }
function slotKamer(eig){
  if (!eig) return kamerNu();
  var r = null; ((kamerData && kamerData.k) || []).forEach(function(x){ if (x.c === kamerData.eigen) r = x; }); return r;
}
// Deuren van een knop. k: 1 = kamer (eig: de kamer van de boordcomputer zelf, anders de gekozen kamer), nr > 0 = één deur.
function slotDeurenVoor(k, nr, eig){
  if (!slotData || !slotData.s) return null;
  if (nr > 0) return slotData.s.filter(function(x){ return x.nr === nr; });
  var km = k ? slotKamer(eig) : null, z = km ? (km.z >>> 0) : -1;
  if (k && !km) return [];
  var zn = nr < 0 ? -nr - 1 : -1;   // nr < 0: één zone (-1 = zone 0)
  return slotData.s.filter(function(x){ return (z === -1 || ((z >>> x.z) & 1)) && (zn < 0 || x.z === zn); });
}
function huisSlotTik(k, nr, eig, naCode){
  var d = slotDeurenVoor(k, nr, eig);
  if (!d || !d.length) {
    if (naCode) { volToast('Deze pincode geeft geen toegang tot dit slot.'); return; }
    slotActieWacht = {k:k, nr:nr, eig:eig}; slotPinOpen(''); return;
  }
  var naarDicht = d.some(function(x){ return !x.d; }), niet = 0;
  slotActieWacht = null;
  if (naarDicht) { d.forEach(function(x){ if (!x.d && x.dm) slotZet(x.nr, 1); }); return; }   // afsluiten: nooit een code
  d.forEach(function(x){ if (x.om) slotZet(x.nr, 0); else niet++; });
  if (!niet) return;
  if (naCode) { volToast(niet === d.length ? 'Deze pincode geeft geen toegang tot dit slot.' : niet + ' slot(en) niet met deze pincode.'); return; }
  slotActieWacht = {k:k, nr:nr, eig:eig}; slotPinOpen(niet < d.length ? 'Nog ' + niet + ' met pincode' : '');
}
function renderHuisSloten(){
  var sec = document.getElementById('huisSlotSectie'), box = document.getElementById('huisSloten'); if (!sec) return;
  var k = kamerNu(), kk = kamerAan ? 1 : 0;
  if (!slotAantal && !(slotData && slotData.s && slotData.s.length)) { sec.style.display = 'none'; return; }
  if (kamerAan && (!k || !k.z)) { sec.style.display = 'none'; return; }
  sec.style.display = '';
  document.getElementById('huisSlotKop').textContent = kamerAan ? 'SLOTEN - KAMER' : 'SLOTEN';
  var d = slotDeurenVoor(kk, 0, 0), eig = !!(slotData && slotData.eig);
  if (!d || !d.length) { box.innerHTML = slkKnop(kamerAan ? 0 : slotInfoSt, false, false, kamerAan ? 'KAMER' : 'ALLES', kk, 0, 0); return; }
  var dicht = d.filter(function(x){ return x.d; }).length, w = d.some(function(x){ return x.w; });
  var st = dicht === d.length ? 3 : (dicht === 0 ? 1 : 2), h = '';
  if (d.length > 1) h += slkKnop(st, w, eig || d.every(function(x){ return x.om; }), kamerAan ? 'KAMER' : 'ALLES', kk, 0, 0);
  d.forEach(function(x){ h += slkKnop(x.d ? 3 : 1, x.w, eig || x.om, x.naam, kk, x.nr, 0); });
  box.innerHTML = h;
  // ZONES (0.2.261230.10): per zone een knop die de sloten van die zone wisselt — alleen bij twee of meer zones
  var zs = [], zh = '';
  d.forEach(function(x){ if (zs.indexOf(x.z) < 0) zs.push(x.z); });
  zs.sort(function(a, b){ return a - b; });
  if (zs.length > 1) zs.forEach(function(z){
    var dz = d.filter(function(x){ return x.z === z; }), dc = dz.filter(function(x){ return x.d; }).length;
    zh += slkKnop(dc === dz.length ? 3 : (dc ? 2 : 1), dz.some(function(x){ return x.w; }), eig || dz.every(function(x){ return x.om; }), dz[0].zn || (z ? 'zone ' + z : 'algemeen'), kk, -z - 1, 0);
  });
  var zb = document.getElementById('huisZones'); if (zb) zb.innerHTML = zh;
  var zk = document.getElementById('huisZoneKop'); if (zk) zk.style.display = zh ? '' : 'none';
}
// Pincodevenster voor een slot (zelfde opbouw als op de boordcomputer: 789/456/123, 0, DEL, ANNUL, OK)
var spInvoer = '';
function slotPinOpen(mld){
  spInvoer = ''; slotPinWacht = false;
  var p = document.getElementById('spPad');
  if (!p.innerHTML) {
    var h = '';
    ['7','8','9','4','5','6','1','2','3'].forEach(function(c){ h += '<button onclick="spToets(\'' + c + '\')">' + c + '</button>'; });
    h += '<button class="nul" onclick="spToets(\'0\')">0</button><button class="del" onclick="spDel()">&lt; DEL</button>';
    h += '<button class="an" onclick="slotPinSluit()">ANNUL</button><button class="ok" onclick="spOk()">OK</button>';
    p.innerHTML = h;
  }
  document.getElementById('slotPinOv').style.display = 'flex';
  spStip(); slotPinMeld(mld || '', false);
}
function slotPinSluit(){ document.getElementById('slotPinOv').style.display = 'none'; spInvoer = ''; slotPinWacht = false; }
function slotPinOpenNu(){ var o = document.getElementById('slotPinOv'); return o && o.style.display === 'flex'; }
function slotPinMeld(t, fout){ var e = document.getElementById('spMeld'); if (!e) return; e.textContent = t; e.style.color = fout ? 'var(--red)' : '#ffc040'; }
function spStip(){ var h = ''; for (var i = 0; i < 4; i++) h += '<b class="' + (i < spInvoer.length ? 'v' : '') + '"></b>'; document.getElementById('spStip').innerHTML = h; }
function spToets(c){ if (spInvoer.length < 4) { spInvoer += c; spStip(); } }
function spDel(){ spInvoer = spInvoer.slice(0, -1); spStip(); }
function spOk(){   // 4 cijfers: jouw pincode (gebruiker of eigenaar). Lokaal = inloggen; via internet = alleen voor de sloten.
  var p = spInvoer;
  if (!/^[0-9]{4}$/.test(p)) { slotPinMeld('Typ je pincode van 4 cijfers.', true); return; }
  sessionStorage.setItem('bkos_slotpin', p); slotPinWacht = true; slotPinMeld('Even wachten...', false); spInvoer = ''; spStip();
  if (viaInternet() || unlocked) { send({t:'slot_lijst', p:p}); return; }
  pendingPin = p; autoPinSilent = false; send({t:'auth', pin:p});
}
function slotPinGelukt(){   // code of pincode klopt: venster dicht en de knop die erom vroeg alsnog uitvoeren
  if (!slotPinWacht) return;
  slotPinSluit();
  var a = slotActieWacht; slotActieWacht = null;
  if (a) huisSlotTik(a.k, a.nr, a.eig, true);
}
function slotPinFout(t){ if (!slotPinWacht) return false; slotPinWacht = false; slotPinMeld(t, true); return true; }
setInterval(function(){   // HUIS-tab open: slotstand bijhouden (zelfde verzoek als het slotvenster)
  var t = document.getElementById('tabHuis');
  if (((t && t.style.display !== 'none') || bkosAan) && !slotOpenNu && (slotAantal || slotData) && (slotEig() || slotPinNu())) slotVraag();
}, 4000);
function slotPinNu(){ return sessionStorage.getItem('bkos_slotpin') || ''; }
function slotKnop(staat, w){
  var b = document.getElementById('slotBtn'); if (!b) return;
  b.style.display = '';
  b.className = 'lock ' + (w ? 'swaarsch' : (staat === 3 ? 'sdicht' : (staat === 2 ? 'smix' : (staat > 0 ? 'sopen' : ''))));
  b.innerHTML = (staat === 3 ? '&#128274;' : '&#128275;');
}
function slotInfo(m){
  var b = document.getElementById('slotBtn'); if (!b) return;
  slotAantal = m.n | 0; slotInfoSt = m.st | 0; renderHuisSloten();
  if (slotPinFout('Deze pincode geeft geen toegang tot de sloten.')) return;
  if (!m.n) { b.style.display = 'none'; return; }
  if (!slotData) { b.style.display = ''; b.className = 'lock'; b.innerHTML = '&#128274;'; }
  if (slotOpenNu && !slotEig()) slotVraag();
}
function slotVraag(){
  if (slotEig()) send({t:'slot_lijst'});
  else if (slotPinNu()) send({t:'slot_lijst', p:slotPinNu()});
}
function slotOpen(){
  slotOpenNu = true; document.getElementById('slotOverlay').style.display = 'flex';
  slotMeld('', false);
  var eig = slotEig();
  document.getElementById('slotCodeVak').style.display = (eig || slotPinNu()) ? 'none' : '';
  document.getElementById('slotUitleg').textContent = eig ? 'Je bent ingelogd als eigenaar: alle sloten.' : 'Vul je pincode in (4 cijfers).';
  if (!eig && !slotPinNu()) document.getElementById('slotLijst').innerHTML = '';
  slotVraag(); if (eig) send({t:'slot_toegang_lijst'});
  clearInterval(slotTimer); slotTimer = setInterval(slotVraag, 3000);
}
function slotSluit(){ slotOpenNu = false; clearInterval(slotTimer); document.getElementById('slotOverlay').style.display = 'none'; }
function slotCodeFout(m){
  sessionStorage.removeItem('bkos_slotpin'); slotData = null; renderHuisSloten();
  var t = m.sec ? ('Te vaak een foute code. Probeer het over ' + Math.max(1, Math.ceil(m.sec / 60)) + ' min opnieuw.') : 'Deze pincode klopt niet of geeft geen toegang tot de sloten.';
  if (slotPinFout(t) || !slotOpenNu) return;
  document.getElementById('slotCodeVak').style.display = '';
  document.getElementById('slotLijst').innerHTML = '';
  slotMeld(t, true);
}
function slotMeld(t, fout){ var e = document.getElementById('slotMelding'); if (!e) return; e.textContent = t || ''; e.style.color = fout ? 'var(--red)' : 'var(--text-dim)'; }
function slotZet(nr, d){
  var o = {t:'slot_zet', nr:nr, d:d};
  if (!slotEig()) { if (!slotPinNu()) { slotOpen(); return; } o.p = slotPinNu(); }
  slotMeld(d ? 'Afsluiten...' : 'Openen...', false); send(o);
}
function slotEsc(t){ return String(t == null ? '' : t).replace(/[&<>"]/g, function(c){ return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]; }); }
var SLOT_ALLE = 4294967295, SLOT_MODI = ['STANDAARD', 'PROFIEL', 'ALLE TOEGANG'];
function slotAlle(z){ return z == null || z === SLOT_ALLE || z < 0; }
function slotRender(m){
  slotData = m;
  var alle = m.s || [], w = false; alle.forEach(function(x){ if (x.w) w = true; });
  if (m.eig) slotKnop(m.alle, w); else if (alle.length) slotKnop(alle.every(function(x){ return x.d; }) ? 3 : (alle.some(function(x){ return x.d; }) ? 2 : 1), w);
  renderHuisSloten(); slotPinGelukt();
  if (!slotOpenNu) return;
  document.getElementById('slotCodeVak').style.display = 'none';
  if (!m.eig) slotMeld((m.wie ? m.wie + ': ' : '') + (m.oms || ''), false);
  else if (/^(Afsluiten|Openen)/.test(document.getElementById('slotMelding').textContent)) slotMeld('', false);
  var mv = document.getElementById('slotModus');
  if (m.eig && m.zones) {   // eigenaar: modus van de boordcomputers wisselen
    var hm = '<div style="font-size:.72rem;color:var(--text-dim);margin-bottom:4px;">Modus boordcomputers' + (m.modus === 1 ? ' (profiel: ' + slotEsc(m.profn) + ')' : '') + '</div><div class="grid2" style="grid-template-columns:1fr 1fr 1fr;">';
    SLOT_MODI.forEach(function(n, i){ hm += '<button class="mbtn" style="' + (m.modus === i ? 'background:var(--cyan);color:#000;' : '') + '" onclick="slotModusKies(' + i + ')">' + n + '</button>'; });
    mv.innerHTML = hm + '</div>'; mv.style.display = '';
  } else mv.style.display = 'none';
  var h = '';   // overzicht: alleen grote knoppen, één per slot (tik = wissel, met het pincodevenster als het moet)
  alle.forEach(function(x){ h += slkKnop(x.d ? 3 : 1, x.w, !!m.eig || x.om, x.naam, 0, x.nr, 0); });
  document.getElementById('slotLijst').innerHTML = h ? '<div class="slk-grid">' + h + '</div>' : '<p style="color:var(--text-dim);">Geen sloten voor deze code.</p>';
}
function slotModusKies(i){
  if (i !== 1) { send({t:'slot_modus', m:i, prof:-1}); return; }
  var it = (slotToegangData && slotToegangData.items) || [], keuze = 'Profiel kiezen: 0 = eigenaar (alles)';
  it.forEach(function(x, n){ keuze += '\n' + (n + 1) + ' = ' + (x.naam || '(geen naam)'); });
  if (!it.length) send({t:'slot_toegang_lijst'});
  var a = prompt(keuze, '1'); if (a == null) return;
  var n = parseInt(a, 10); if (isNaN(n) || n < 0 || n > it.length) return;
  send({t:'slot_modus', m:1, prof: n === 0 ? -2 : it[n - 1].i});
}
// Beheer (INSTELLINGEN > TOEGANG, alleen eigenaar)
function slotToegangLaden(){ if (slotEig()) send({t:'slot_toegang_lijst'}); }
function slotZoneNaam(z){ var l = (slotToegangData && slotToegangData.zl) || []; for (var i = 0; i < l.length; i++) if (l[i].z === z && l[i].naam) return l[i].naam; return z ? 'zone ' + z : 'algemeen'; }
function slotGebrNaam(x){ return x.naam || ('gebruiker ' + (x.i + 1)); }
// Vinkjes "wie mag": gebruikers bij een deur (zone 0) of zone (zone 1) — zelfde gegevens als de editor per gebruiker
function slotWieVink(m, zone, nr){
  var it = m.items || [], h = '';
  if (!it.length) return '<div style="font-size:.72rem;color:var(--text-dim);margin:0 0 8px 102px;">Nog geen gebruikers (maak ze bij Gasten pincodes).</div>';
  h = '<div style="font-size:.8rem;margin:0 0 10px 102px;"><span style="color:var(--text-dim);">mag openen: </span>';
  it.forEach(function(x){
    var aan = zone ? ((x.zones >>> nr) & 1) : ((x.deuren >>> (nr - 1)) & 1), via = '';
    if (!zone && !aan) { var d = (m.s || []).filter(function(y){ return y.nr === nr; })[0]; if (d && ((x.zones >>> d.z) & 1)) via = ' <small style="color:var(--green);">(via zone)</small>'; }
    h += '<label style="display:inline-block;margin:0 10px 4px 0;"><input type="checkbox" ' + (aan ? 'checked ' : '') + 'onchange="slotGebrBit(' + x.i + ',' + (zone ? 1 : 0) + ',' + nr + ',this.checked)"> ' + slotEsc(slotGebrNaam(x)) + via + '</label>';
  });
  return h + '</div>';
}
function slotToegangRender(m){
  slotToegangData = m;
  var sec = document.getElementById('slotBeheer'); if (!sec) return;
  var sl = m.s || [];
  sec.style.display = sl.length || (m.items || []).length ? '' : 'none';
  var hn = '<div style="font-size:.72rem;color:var(--text-dim);margin-bottom:4px;">Deuren (naam' + (m.geen ? '' : ' en wie mag') + ')</div>';
  sl.forEach(function(x){
    hn += '<div style="display:flex;gap:6px;align-items:center;margin-bottom:6px;"><span style="flex:none;width:96px;font-size:.72rem;color:var(--text-dim);">Deur ' + x.nr + '<br>' + slotEsc(x.zn) + '</span>' +
      '<input class="slin" style="margin:0;" id="slNaam' + x.nr + '" maxlength="15" value="' + slotEsc(x.eigen) + '" placeholder="naam (bv. Voordeur)">' +
      '<button class="mbtn" style="flex:none;width:auto;padding:8px 12px;" onclick="slotNaamOpslaan(' + x.nr + ')">OK</button></div>';
    if (!m.geen) hn += slotWieVink(m, 0, x.nr);
  });
  document.getElementById('slotNamen').innerHTML = hn + (m.geen ? '<p style="font-size:.78rem;color:var(--text-dim);">Zones, modi en toegang per gebruiker zijn er alleen op de 7-inch boordcomputer.</p>' : '');
  var zl = m.zl || [], hz = '', hc = '';
  if (!m.geen && zl.length) {
    hz = '<div style="font-size:.72rem;color:var(--text-dim);margin-bottom:4px;">Zones (naam en wie mag)</div>';
    zl.forEach(function(x){
      hz += '<div style="display:flex;gap:6px;align-items:center;margin-bottom:6px;"><span style="flex:none;width:96px;font-size:.72rem;color:var(--text-dim);">' + (x.z ? 'Zone ' + x.z : 'Algemeen') + ' (' + x.n + ')</span>' +
        '<input class="slin" style="margin:0;" id="slZone' + x.z + '" maxlength="15" value="' + slotEsc(x.naam) + '" placeholder="' + (x.z ? 'bv. Slaapkamer' : 'algemeen') + '">' +
        '<button class="mbtn" style="flex:none;width:auto;padding:8px 12px;" onclick="slotZoneOpslaan(' + x.z + ')">OK</button></div>';
      hz += slotWieVink(m, 1, x.z);
    });
    var zz = zl.filter(function(x){ return x.z > 0; });
    if (zz.length && (m.comps || []).length) {
      hc = '<div style="font-size:.72rem;color:var(--text-dim);margin-bottom:4px;">Welke boordcomputer opent welke zone zonder pincode (de algemene zone: altijd)</div>';
      m.comps.forEach(function(c){
        hc += '<div style="margin-bottom:6px;font-size:.85rem;"><b>' + slotEsc(c.naam) + '</b><br>';
        zz.forEach(function(x){ hc += '<label style="display:inline-block;margin:0 12px 4px 0;"><input type="checkbox" ' + ((c.zones >>> x.z) & 1 ? 'checked ' : '') + 'onchange="slotCompZet(' + c.c + ',' + x.z + ',this.checked)"> ' + slotEsc(x.naam || ('zone ' + x.z)) + '</label>'; });
        hc += '</div>';
      });
    }
  }
  document.getElementById('slotZones').innerHTML = hz;
  document.getElementById('slotComps').innerHTML = hc;
  var hl = '';
  (m.items || []).forEach(function(x){
    var laatst = x.laatst ? new Date(x.laatst * 1000).toLocaleString('nl-NL', {day:'2-digit', month:'2-digit', hour:'2-digit', minute:'2-digit'}) : 'nooit';
    var prof = m.modus === 1 && m.prof === x.i, heeft = x.zones || x.deuren;
    hl += '<div class="slrij"><b>' + slotEsc(slotGebrNaam(x)) + (prof ? ' (profiel)' : '') + (x.geldig ? '' : ' (verlopen)') + '<small>' + slotEsc(x.oms) + (heeft ? ' - laatst: ' + laatst : '') + '</small></b>' +
      '<button class="mbtn" style="min-width:0;padding:8px;" onclick="slotBewerk(' + x.i + ')">WIJZIG</button>' +
      (heeft ? '<button class="mbtn" style="min-width:0;padding:8px;" onclick="slotToegangAan(' + x.i + ')">' + (x.aan ? 'PAUZE' : 'AAN') + '</button>' : '') + '</div>';
  });
  var lijst = document.getElementById('stLijst');
  lijst.style.display = m.geen ? 'none' : '';
  lijst.innerHTML = hl || '<p style="font-size:.78rem;color:var(--text-dim);">Nog geen gebruikers. Maak ze bij Gasten pincodes (4 cijfers).</p>';
  if (slotBewerkIdx >= 0) { if ((m.items || []).some(function(y){ return y.i === slotBewerkIdx; })) slotEditVinken(); else slotFormReset(); }
  if (slotNaarGebr >= 0) { var g = slotNaarGebr; slotNaarGebr = -1; slotBewerk(g); var e = document.getElementById('stEdit'); if (e && e.scrollIntoView) e.scrollIntoView({block:'center'}); }
  document.getElementById('stLink').innerHTML = m.link ? 'Via internet (zonder app): stuur de gebruiker deze link; hij logt daar in met zijn eigen pincode: <b>' + slotEsc(m.link) + '</b>' : '';
}
var slotNaarGebr = -1, slotEditZones = 0, slotEditDeuren = 0;
function slotFormSoort(){ var s = +document.getElementById('stSoort').value; document.getElementById('stPeriode').style.display = s === 1 ? '' : 'none'; document.getElementById('stAantalVak').style.display = s === 2 ? '' : 'none'; }
function slotDtNaar(v){ return v ? Math.floor(new Date(v).getTime() / 1000) : 0; }
function slotDtVan(t){ if (!t) return ''; var d = new Date(t * 1000); d.setMinutes(d.getMinutes() - d.getTimezoneOffset()); return d.toISOString().slice(0, 16); }
function slotFormReset(){ slotBewerkIdx = -1; var e = document.getElementById('stEdit'); if (e) e.style.display = 'none'; }
function slotEditVinken(){   // zone- en deurvinkjes van de editor (bij elke nieuwe lijst opnieuw, de keuze blijft staan)
  var m = slotToegangData || {}, hz = '', hd = '';
  (m.zl || []).forEach(function(x){ hz += '<label style="display:inline-block;margin:0 12px 6px 0;"><input type="checkbox" ' + ((slotEditZones >>> x.z) & 1 ? 'checked ' : '') + 'onchange="slotEditZones = (this.checked ? (slotEditZones | (1 << ' + x.z + ')) : (slotEditZones & ~(1 << ' + x.z + '))) >>> 0; slotEditVinken()"> ' + slotEsc(x.naam || (x.z ? 'zone ' + x.z : 'algemeen')) + '</label>'; });
  (m.s || []).forEach(function(x){
    var aan = (slotEditDeuren >>> (x.nr - 1)) & 1, via = !aan && ((slotEditZones >>> x.z) & 1);
    hd += '<label style="display:inline-block;margin:0 12px 6px 0;"><input type="checkbox" ' + (aan ? 'checked ' : '') + 'onchange="slotEditDeuren = (this.checked ? (slotEditDeuren | (1 << ' + (x.nr - 1) + ')) : (slotEditDeuren & ~(1 << ' + (x.nr - 1) + '))) >>> 0; slotEditVinken()"> ' + slotEsc(x.naam) + (via ? ' <small style="color:var(--green);">(via zone)</small>' : '') + '</label>';
  });
  document.getElementById('stZoneVink').innerHTML = hz || '<span style="color:var(--text-dim);">-</span>';
  document.getElementById('stDeurVink').innerHTML = hd || '<span style="color:var(--text-dim);">-</span>';
}
function slotBewerk(i){
  var x = ((slotToegangData && slotToegangData.items) || []).filter(function(y){ return y.i === i; })[0]; if (!x) return;
  slotBewerkIdx = i; slotEditZones = x.zones >>> 0; slotEditDeuren = x.deuren >>> 0;
  document.getElementById('stWie').textContent = 'Slottoegang van ' + slotGebrNaam(x);
  document.getElementById('stSoort').value = String(x.soort); slotFormSoort();
  var nu = Math.floor(Date.now() / 1000);
  document.getElementById('stVan').value = slotDtVan(x.van || nu); document.getElementById('stTot').value = slotDtVan(x.tot || nu + 2 * 86400);
  document.getElementById('stAantal').value = x.aantal || 1;
  document.getElementById('stAan').checked = !!x.aan;
  slotEditVinken();
  document.getElementById('stEdit').style.display = '';
}
function slotGebrOpslaan(){
  if (slotBewerkIdx < 0) return;
  var soort = +document.getElementById('stSoort').value;
  var o = {t:'slot_gebr_zet', i:slotBewerkIdx, soort:soort, aan:document.getElementById('stAan').checked ? 1 : 0, zones:slotEditZones >>> 0, deuren:slotEditDeuren >>> 0,
    van:slotDtNaar(document.getElementById('stVan').value), tot:slotDtNaar(document.getElementById('stTot').value), aantal:+document.getElementById('stAantal').value || 1};
  if (soort === 1 && (!o.van || !o.tot || o.tot <= o.van)) { slotStMeld('Kies een begin en een eind (eind na begin).', true); return; }
  slotStMeld('Opslaan...', false);
  send(o);
}
function slotGebrBit(i, zone, nr, aan){ send({t:'slot_gebr_bit', i:i, zone:zone, nr:nr, aan:aan ? 1 : 0}); }
function slotNaarGebruiker(i){   // vanuit Gasten pincodes: meteen de slottoegang van deze gebruiker
  slotNaarGebr = i; send({t:'slot_toegang_lijst'});
}
function slotStMeld(t, fout){ var e = document.getElementById('stMelding'); e.textContent = t; e.style.color = fout ? 'var(--red)' : 'var(--green)'; }
function slotRes(m){ slotStMeld(m.m || 'Opgeslagen', m.m && m.m !== 'Opgeslagen'); }
function slotToegangAan(i){
  var x = (slotToegangData.items || []).filter(function(y){ return y.i === i; })[0]; if (!x) return;
  send({t:'slot_gebr_zet', i:i, soort:x.soort, zones:x.zones >>> 0, deuren:x.deuren >>> 0, van:x.van, tot:x.tot, aantal:x.aantal, aan:x.aan ? 0 : 1});
}
function slotNaamOpslaan(nr){ var v = document.getElementById('slNaam' + nr).value.replace(/["\\|:]/g, '').trim(); send({t:'slot_naam', nr:nr, naam:v}); slotStMeld('Naam opgeslagen.', false); }
function slotZoneOpslaan(z){ var v = document.getElementById('slZone' + z).value.replace(/["\\|:]/g, '').trim(); send({t:'slot_zone_naam', z:z, naam:v}); slotStMeld('Zonenaam opgeslagen.', false); }
function slotCompZet(c, z, aan){
  var cp = ((slotToegangData && slotToegangData.comps) || []).filter(function(x){ return x.c === c; })[0]; if (!cp) return;
  var m = cp.zones >>> 0; m = aan ? (m | (1 << z)) : (m & ~(1 << z)); cp.zones = m >>> 0;
  send({t:'slot_comp', c:c, zones:cp.zones});
}

function send(obj){
  if (ws && ws.readyState === 1) ws.send(JSON.stringify(obj));
}

// BKOS Brug (internet): ingelogd via het Google-account; een pincode is daar nooit nodig of mogelijk.
function viaInternet(){ return !!window.BKOS_VIA_INTERNET; }
function needAuth(){
  if (!unlocked){ openPin(); return true; }
  return false;
}

function setModus(m){ if (needAuth()) return; send({t:'set_modus', m:m}); }
function setLicht(l){ if (needAuth()) return; send({t:'set_licht', l:l}); }
function toggleIO(i){ if (needAuth()) return; send({t:'io_toggle', i:i}); }
function togglePaneel(i){ if (needAuth()) return; send({t:'paneel_toggle', i:i}); }
function toggleHuispaneel(i){ if (needAuth()) return; send({t:'huispaneel_toggle', i:i}); }
function hoofdToggle(){ if (needAuth()) return; send({t:'interieur_toggle'}); }
function kleurKiezen(rood){ if (needAuth()) return; send({t:'interieur_kleur', rood:(rood?1:0)}); }
function lampToggle(nr){ if (needAuth()) return; send({t:'lamp_toggle', nr:nr}); }
// Kleur per lampgroep: lang indrukken op een lampgroep (Huis-tab of BKOS-weergave) opent deze keuze
var _lkNr = 0, _lkT = null, _lkLang = false;
function lampKleurKies(nr, naam){
  if (needAuth()) return;
  var l = null; ((lampData && lampData.items) || []).forEach(function(x){ if (x.nr === nr) l = x; });
  if (l && l.rood == null) { volToast('Kleur per lampgroep kan vanaf firmware 0.2.261228.1. Werk de boordcomputer bij.'); return; }
  _lkNr = nr;
  document.getElementById('lkKop').textContent = naam || (l && l.naam) || ('Lamp ' + nr);
  var rood = l ? !!l.rood : !!(lampData && lampData.kleur);
  document.getElementById('lkWit').className = rood ? '' : 'gekozen';
  document.getElementById('lkRood').className = rood ? 'gekozen' : '';
  document.getElementById('lkOverlay').classList.remove('hidden');
}
function lkSluit(){ _lkNr = 0; document.getElementById('lkOverlay').classList.add('hidden'); }
function lkKies(rood){ if (_lkNr) send({t:'lamp_kleur', nr:_lkNr, rood:(rood?1:0)}); lkSluit(); }
function lkDruk(nr){ _lkLang = false; clearTimeout(_lkT); _lkT = setTimeout(function(){ _lkLang = true; lampKleurKies(nr); }, 700); }
function lkLos(){ clearTimeout(_lkT); }
function lampKlik(nr){ if (_lkLang) { _lkLang = false; return; } lampToggle(nr); }
function lampAlles(aan){ if (needAuth()) return; send({t:'lamp_alles', aan:(aan?1:0)}); }

function openPin(){
  if (viaInternet()) { volToast(connected ? 'Je bent via internet ingelogd met je Google-account; een pincode is niet nodig.' : 'Even geduld, de verbinding wordt opgebouwd.'); return; }
  document.getElementById('pinErr').textContent = '';
  document.getElementById('pinInput').value = '';
  document.getElementById('overlay').classList.remove('hidden');
  setTimeout(function(){ document.getElementById('pinInput').focus(); }, 50);
}
function closePin(){
  document.getElementById('overlay').classList.add('hidden');
}
function submitPin(){
  var v = document.getElementById('pinInput').value;
  if (v.length !== 4){ document.getElementById('pinErr').textContent = '4 cijfers invoeren'; return; }
  pendingPin = v; autoPinSilent = false;
  document.getElementById('pinErr').textContent = '';
  if (!ws || ws.readyState !== 1) { document.getElementById('pinErr').textContent = 'Geen verbinding met de boordcomputer \u2014 even wachten of de pagina vernieuwen.'; return; }
  send({t:'auth', pin:v});
  var poging = v;
  setTimeout(function(){
    if (!unlocked && pendingPin === poging && !document.getElementById('overlay').classList.contains('hidden') && !document.getElementById('pinErr').textContent)
      document.getElementById('pinErr').textContent = 'Geen antwoord van de boordcomputer.';
  }, 5000);
}
document.getElementById('pinInput').addEventListener('keydown', function(e){
  if (e.key === 'Enter') submitPin();
});

function renderState(){
  document.getElementById('modusGrid').innerHTML = MODI.map(function(m){
    return '<button class="mbtn' + (stateData.m===m.id?' active':'') + '" style="--acc:' + m.kleur + '" onclick="setModus(' + m.id + ')">' + m.naam + '</button>';
  }).join('');
  document.getElementById('lichtGrid').innerHTML = LICHT.map(function(l,i){
    return '<button class="mbtn' + (stateData.l===i?' active':'') + '" onclick="setLicht(' + i + ')">' + l + '</button>';
  }).join('');
}

function renderHuis(){
  var alg = [], km = kamerNu(), items = (lampData.items || []).filter(function(l){ return !km || km.l.indexOf(l.nr) >= 0; });
  var LA = km ? 'kamerLampAlles' : 'lampAlles';
  if (lampData.hoofdAanwezig && (!km || km.ov)) {
    alg.push('<button class="pbtn hoofd ' + (lampData.hoofdAan?'aan':'') + '" onclick="hoofdToggle()">' +
              (lampData.hoofdAan ? 'VERLICHTING: AAN' : 'VERLICHTING: UIT') + '</button>');
  }
  alg.push('<button class="pbtn ' + (lampData.overrule===0?'aan':'') + '" onclick="kleurKiezen(false)">WIT</button>');
  alg.push('<button class="pbtn ' + (lampData.overrule===1?'aan':'') + '" onclick="kleurKiezen(true)">ROOD</button>');
  if (items.length){
    alg.push('<button class="pbtn" onclick="' + LA + '(true)">ALLES AAN</button>');
    alg.push('<button class="pbtn" onclick="' + LA + '(false)">ALLES UIT</button>');
  }
  document.getElementById('huisAlgemeen').innerHTML = alg.join('');

  var box = document.getElementById('huisLampen');
  if (!items.length){
    box.innerHTML = '<div style="color:var(--text-dim);font-size:.85rem;padding:8px 2px;">' + (km ? 'Geen lampgroepen in deze kamer.' : 'Geen genummerde lampgroepen gevonden.') + '</div>';
    return;
  }
  box.innerHTML = items.map(function(l){
    var minNiveau = l.minNiveau || NIVEAU_GAST;
    if (niveau < minNiveau) {
      return '<div class="iorow"><div class="naam">&#128274; ' + esc(l.naam) + '</div>' +
             '<button class="sw" disabled title="Vereist niveau ' + esc(NIVEAU_NAMEN[minNiveau]) + '">' + esc(NIVEAU_NAMEN[minNiveau]) + '</button></div>';
    }
    return '<div class="iorow"><div class="naam">' + esc(l.naam) + '</div>' +
           '<button class="sw' + (l.aan?' aan':'') + '" onclick="lampKlik(' + l.nr + ')" onpointerdown="lkDruk(' + l.nr + ')" onpointerup="lkLos()" onpointerleave="lkLos()" oncontextmenu="return false" title="Lang indrukken: kleur voor alleen deze groep">' +
           (l.aan ? ((l.eigen ? (l.rood ? 'ROOD' : 'WIT') : 'AAN')) : 'UIT') + '</button></div>';
  }).join('');
}

// BOOT-tab (vaarpaneel) — de server stuurt hier alleen knoppen mee die
// daadwerkelijk aan een IO-kanaal gekoppeld zijn (zie io_paneel_vinkje_
// toepassen(), io.ino), dus niets te verbergen op basis van ontbrekende IO.
function renderPaneel(){
  var html = paneelData.length ? paneelData.map(function(p, i){
    var minNiveau = p.minNiveau || NIVEAU_GAST;
    if (niveau < minNiveau) {
      return '<button class="pbtn locked" disabled title="Vereist niveau ' + esc(NIVEAU_NAMEN[minNiveau]) + '">&#128274; ' + esc(p.naam) + '</button>';
    }
    var cls = p.staat === 2 ? 'aan' : (p.staat === 1 ? 'mix' : '');
    return '<button class="pbtn ' + cls + '" onclick="togglePaneel(' + i + ')">' + esc(p.naam) + '</button>';
  }).join('') : '';
  document.getElementById('paneelSection').style.display = paneelData.length ? '' : 'none';
  document.getElementById('paneelGrid').innerHTML = html;
}

// HUIS-tab (huispaneel) — losstaand van het vaarpaneel hierboven sinds de
// huis/vaarpaneel-herbouw (voorheen hergebruikte deze sectie letterlijk de
// BOOT-data, wat HUIS en BOOT bijna identiek liet aanvoelen). Gesplitst in
// buitenverlichting/apparaten via het server-berekende "licht"-veld (dezelfde
// herkenning als het HAVEN-dashboard op het scherm zelf gebruikt), zodat de
// indeling hier de boordcomputer volgt: basisverlichting → lampen →
// buitenverlichting → apparaten.
// Symbool per tegel — zelfde herkenning/volgorde als paneel_icoon() op de
// boordcomputer zelf (screen_main.ino): buitenverlichting altijd hetzelfde
// icoon, anders op naam-substring. Onbekende namen krijgen null (geen
// symbool) — die tonen dan de naam op leesbare grootte, zie renderHuispaneel().
// Het officiële USB-drietand-logo: balletje onderin, stam naar een
// vertakpunt, dan 3 takken elk met een eigen eindsymbool (vierkant/cirkel/
// driehoek) — als kleine inline SVG, geen Unicode-emoji hiervoor bruikbaar
// genoeg (Brendans feedback op de eerste 🔌-versie). Meteen consistent met
// hetzelfde symbool op de boordcomputer (_hv_app_icoon_teken(),
// screen_haven.ino). Vast lichtgrijs (i.p.v. currentColor) zodat 'm net als
// de emoji-iconen zijn eigen kleur houdt, los van de knop-status.
// Buitenste 2 takken lopen eerst diagonaal, dan recht omhoog naar hun
// symbool (i.p.v. één rechte diagonale lijn) — middentak blijft recht
// omhoog. Alle 3 eindsymbolen GEVULD (was: cirkel/vierkant omlijnd, alleen
// de driehoek gevuld) — Brendan wilde alle vormen consequent óf gekleurd óf
// omlijnd, nooit een mix.
// Iets minder hoog dan de vorige ronde (Brendans "nog echt te hoog") — ball
// en topsymbolen dichter naar het midden toe getrokken.
var USB_SVG = '<svg viewBox="0 0 24 24" width="1em" height="1em" style="vertical-align:-.2em">'
  + '<circle cx="12" cy="18" r="2" fill="#c9d3db"/>'
  + '<path d="M12 16V13" fill="none" stroke="#c9d3db" stroke-width="1.6"/>'
  + '<path d="M12 13L8 9" fill="none" stroke="#c9d3db" stroke-width="1.6"/>'
  + '<circle cx="8" cy="9" r="2" fill="#c9d3db"/>'
  + '<path d="M12 13V4" fill="none" stroke="#c9d3db" stroke-width="1.6"/>'
  + '<path d="M10 4L14 4 12 1Z" fill="#c9d3db"/>'
  + '<path d="M12 13L16 9" fill="none" stroke="#c9d3db" stroke-width="1.6"/>'
  + '<path d="M16 9V6" fill="none" stroke="#c9d3db" stroke-width="1.6"/>'
  + '<rect x="14" y="5" width="4" height="4" fill="#c9d3db"/>'
  + '</svg>';

function tileIcoon(p){
  if (p.licht) return '\u{1F526}';           // buitenverlichting (dek e.d.)
  var b = p.naam.toLowerCase();
  if (b.indexOf('usb') >= 0)   return USB_SVG;
  if (b.indexOf('230') >= 0)   return '⚡';
  if (b.indexOf('tv') >= 0)    return '\u{1F4FA}';
  if (b.indexOf('water') >= 0) return '\u{1F6B0}';
  return null;
}

function renderHuispaneel(){
  function knop(p, i){
    var minNiveau = p.minNiveau || NIVEAU_GAST;
    if (niveau < minNiveau) {
      return '<button class="pbtn locked" disabled title="Vereist niveau ' + esc(NIVEAU_NAMEN[minNiveau]) + '">&#128274; ' + esc(p.naam) + '</button>';
    }
    var cls = p.staat === 2 ? 'aan' : (p.staat === 1 ? 'mix' : '');
    var ic = tileIcoon(p);
    var inner = ic
      ? '<span class="ticon">' + ic + '</span><span class="tlabel">' + esc(p.naam) + '</span>'
      : '<span class="tlabelGroot">' + esc(p.naam) + '</span>';
    return '<button class="pbtn ' + cls + '" onclick="' + (km ? 'kamerToggle(' + km.c + ',' + i + ')' : 'toggleHuispaneel(' + i + ')') + '">' + inner + '</button>';
  }
  var buiten = [], apparaten = [], km = kamerNu();
  (km ? km.a : huispaneelData).forEach(function(p, i){ (p.licht ? buiten : apparaten).push(knop(p, i)); });
  document.getElementById('huisBuitenSection').style.display = buiten.length ? '' : 'none';
  document.getElementById('huisBuiten').innerHTML = buiten.join('');
  document.getElementById('huisApparatenSection').style.display = apparaten.length ? '' : 'none';
  document.getElementById('huisApparaten').innerHTML = apparaten.join('');
}

function renderIO(){
  var box = document.getElementById('ioList');
  var html = '';
  for (var i = 0; i < ioData.cnt; i++){
    var isIn = ioData.r[i] === 1;
    var aan  = ioData.o[i] === 1 || ioData.o[i] === 3;
    var lbl  = (ioData.lbl && ioData.lbl[i]) ? ioData.lbl[i] : i;
    var naam = (ioData.n && ioData.n[i]) ? ioData.n[i] : ('kanaal ' + i);
    if (isIn){
      var actief = !!ioData.i[i];
      html += '<div class="iorow ingang"><div class="lbl">' + esc(lbl) + '</div>' +
              '<div class="naam">' + esc(naam) + '</div>' +
              '<div class="badge' + (actief?' aan':'') + '"></div></div>';
    } else {
      html += '<div class="iorow"><div class="lbl">' + esc(lbl) + '</div>' +
              '<div class="naam">' + esc(naam) + '</div>' +
              '<button class="sw' + (aan?' aan':'') + '" onclick="toggleIO(' + i + ')">' + (aan?'AAN':'UIT') + '</button></div>';
    }
  }
  box.innerHTML = html || '<div style="color:var(--text-dim);font-size:.85rem;padding:8px 2px;">Geen IO-kanalen gevonden</div>';
}

function renderInfo(){
  document.getElementById('hdrSub').textContent =
    (infoData.boot || infoData.naam || 'BKOS') + ' · v' + (infoData.ver || '?');
}

function renderNet(){
  var el = document.getElementById('netInfo');
  var peers = (netData.peers || []);
  if (!peers.length){ el.innerHTML = 'Geen extra modules gekoppeld (standalone of master zonder slaves).'; return; }
  el.innerHTML = peers.map(function(p){
    return '<div><b>' + esc(p.naam) + '</b> — ' + (p.online ? 'online' : 'offline') + ', ' + p.io + ' IO</div>';
  }).join('');
}

// ─── Bestanden-tab: simpele SPIFFS/SD-lijst+verwijderen, mirror van CONFIG →
// BESTANDEN op het scherm zelf. Eigenaar-only (server checkt dit zelf ook bij
// verwijderen) — vandaar dat dit tabblad al bij het inloggen verborgen wordt
// voor een gastcode (zie setLock()).
var bfFs = 'spiffs';
var bfPad = '/';

function fmtBytes(n){
  if (n < 1024) return n + ' B';
  if (n < 1024*1024) return (n/1024).toFixed(1) + ' KB';
  return (n/1024/1024).toFixed(1) + ' MB';
}

function bfInfo(){
  fetch('/bestanden/info').then(function(r){ return r.json(); }).then(function(d){
    var s = 'SPIFFS: ' + fmtBytes(d.spiffsTotaal - d.spiffsVrij) + ' / ' + fmtBytes(d.spiffsTotaal) + ' gebruikt';
    if (d.sdBeschikbaar) s += '<br>SD: ' + fmtBytes(d.sdTotaal - d.sdVrij) + ' / ' + fmtBytes(d.sdTotaal) + ' gebruikt';
    document.getElementById('bfInfo').innerHTML = s;
    var keuze = document.getElementById('bfFsKeuze');
    if (d.sdBeschikbaar) {
      keuze.style.display = '';
      keuze.innerHTML =
        '<button class="mbtn' + (bfFs==='spiffs'?' active':'') + '" onclick="bfWisselFs(\'spiffs\')">SPIFFS</button>' +
        '<button class="mbtn' + (bfFs==='sd'?' active':'') + '" onclick="bfWisselFs(\'sd\')">SD</button>';
    } else {
      keuze.style.display = 'none';
    }
  }).catch(function(){});
}

function bfWisselFs(fs){ bfFs = fs; bfPad = '/'; bfLijst(); }

function bfLijst(){
  document.getElementById('bfPad').textContent = bfPad;
  fetch('/bestanden/lijst?fs=' + bfFs + '&pad=' + encodeURIComponent(bfPad))
    .then(function(r){ return r.json(); })
    .then(function(d){
      var items = d.items || [];
      var html = '';
      if (bfPad !== '/') {
        html += '<div class="filerow" onclick="bfOmhoog()" style="cursor:pointer;"><div class="naam map">.. (omhoog)</div></div>';
      }
      if (!items.length && bfPad === '/') {
        html += '<div style="color:var(--text-dim);font-size:.85rem;padding:8px 2px;">Geen bestanden gevonden.</div>';
      }
      items.forEach(function(it){
        if (it.map) {
          html += '<div class="filerow" onclick="bfNaarMap(\'' + esc(it.naam) + '\')" style="cursor:pointer;">' +
                  '<div class="naam map">' + esc(it.naam) + '/</div></div>';
        } else {
          html += '<div class="filerow"><div class="naam">' + esc(it.naam) + '</div>' +
                  '<div class="grootte">' + fmtBytes(it.bytes) + '</div>' +
                  '<button class="del" onclick="bfVerwijder(\'' + esc(it.naam) + '\')">WISSEN</button></div>';
        }
      });
      document.getElementById('bfLijst').innerHTML = html;
    }).catch(function(){});
}

function bfNaarMap(naam){
  bfPad = (bfPad === '/' ? '/' : bfPad + '/') + naam;
  bfLijst();
}
function bfOmhoog(){
  var i = bfPad.lastIndexOf('/');
  bfPad = (i <= 0) ? '/' : bfPad.substring(0, i);
  bfLijst();
}
function bfVerwijder(naam){
  if (needAuth()) return;
  var pad = (bfPad === '/' ? '/' : bfPad + '/') + naam;
  var fd = new URLSearchParams();
  fd.set('fs', bfFs); fd.set('pad', pad); fd.set('pin', localStorage.getItem(PIN_KEY) || '');
  fetch('/bestanden/verwijder', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){ bfLijst(); })
    .catch(function(){});
}

// ─── Taalkeuze (INFO-tab) — vertaalt de vaste UI-teksten, de vaste
// noodgeval-knoppen en de standaard-berichtpresets. Een door de eigenaar zelf
// aangepaste presettekst kan niet automatisch vertaald worden (geen
// internetvertaaldienst aan boord) en verschijnt dan gewoon in het
// Nederlands, zoals ingevoerd. Berichten gaan altijd in het Nederlands naar
// de eigenaar (zie bericht.ino) — alleen de webpagina zelf wordt vertaald.
var TAAL_KEY = 'bkos_taal';
function huidigeTaal(){ return localStorage.getItem(TAAL_KEY) || 'nl'; }
function huidigDict(){ return I18N[huidigeTaal()] || I18N.nl; }
function taalZet(taal){ localStorage.setItem(TAAL_KEY, taal); taalToepassen(); }
function taalToepassen(){
  var taal = huidigeTaal(), dict = huidigDict();
  Array.prototype.forEach.call(document.querySelectorAll('[data-i18n]'), function(el){
    if (dict[el.getAttribute('data-i18n')]) el.textContent = dict[el.getAttribute('data-i18n')];
  });
  Array.prototype.forEach.call(document.querySelectorAll('[data-i18n-ph]'), function(el){
    if (dict[el.getAttribute('data-i18n-ph')]) el.placeholder = dict[el.getAttribute('data-i18n-ph')];
  });
  Array.prototype.forEach.call(document.querySelectorAll('.taalRij button'), function(b){
    b.classList.toggle('actief', b.getAttribute('data-taal') === taal);
  });
  ladenPubliek(); ladenBericht(); laadNood();
}

var PRESET_NL = ['Aangekomen','Onderweg naar huis','Alles in orde','Bel me even','Probleem aan boord','Later dan gepland'];
var PRESET_VERTAAL = {
  en: ['Arrived','On the way home',"Everything's fine",'Call me','Problem on board','Running late'],
  de: ['Angekommen','Auf dem Weg nach Hause','Alles in Ordnung','Ruf mich an','Problem an Bord','Später als geplant'],
  fr: ['Arrivé','En route vers la maison','Tout va bien','Appelle-moi','Problème à bord','Plus tard que prévu'],
  es: ['Llegado','De camino a casa','Todo bien','Llámame','Problema a bordo','Más tarde de lo previsto'],
  uk: ["Прибув(-ла)",'Їду додому','Все гаразд','Зателефонуй мені','Проблема на борту','Пізніше, ніж планувалось'],
  pl: ['Dotarłem/dotarłam','W drodze do domu','Wszystko w porządku','Zadzwoń do mnie','Problem na pokładzie','Później niż planowano'],
  cs: ['Dorazil/a jsem','Cestou domů','Vše v pořádku','Zavolej mi','Problém na palubě','Později, než bylo plánováno'],
  da: ['Ankommet','På vej hjem','Alt er i orden','Ring til mig','Problem om bord','Senere end planlagt'],
  pt: ['Chegou','A caminho de casa','Está tudo bem','Ligue-me','Problema a bordo','Mais tarde do que planeado'],
  it: ['Arrivato','In viaggio verso casa','Tutto a posto','Chiamami','Problema a bordo','Più tardi del previsto']
};
var NOOD_VERTAAL = {
  nl: ['Je bent op drift','De boot ligt niet (meer) goed vast','Het regent in','Je boot zinkt of dreigt te zinken','Je bent aangevaren'],
  en: ['You are adrift','The boat is no longer moored properly',"It's leaking rain inside",'Your boat is sinking or about to sink',"You've been in a collision"],
  de: ['Du treibst ab','Das Boot liegt nicht (mehr) richtig fest','Es regnet hinein','Dein Boot sinkt oder droht zu sinken','Du hattest eine Kollision'],
  fr: ['Vous êtes à la dérive',"Le bateau n'est plus bien amarré","Il y a une fuite d'eau de pluie à l'intérieur","Votre bateau coule ou risque de couler","Vous avez été heurté par un autre bateau"],
  es: ['Estás a la deriva','El barco ya no está bien amarrado','Está entrando agua de lluvia','Tu barco se está hundiendo o corre riesgo de hundirse','Has tenido una colisión'],
  uk: ['Вас зносить за течією','Човен більше не пришвартований належним чином','Всередину затікає дощова вода','Ваш човен тоне або може затонути','Стався зіткнення'],
  pl: ['Dryfujesz','Łódź nie jest już dobrze przycumowana','Wlewa się deszcz do środka','Twoja łódź tonie lub grozi jej zatonięcie','Doszło do kolizji'],
  cs: ['Unášíte se (jste na driftu)','Loď už není pořádně uvázaná','Zatéká dovnitř déšť','Vaše loď se potápí nebo jí hrozí potopení','Došlo ke srážce'],
  da: ['Du driver til søs','Båden ligger ikke (længere) ordentligt fortøjet','Der trænger regnvand ind','Din båd synker eller er ved at synke','Du har været involveret i en kollision'],
  pt: ['Está à deriva','O barco já não está bem amarrado','Está a entrar água da chuva','O seu barco está a afundar ou em risco de afundar','Sofreu uma colisão'],
  it: ['Stai andando alla deriva','La barca non è (più) ormeggiata bene','Sta entrando acqua piovana','La tua barca sta affondando o rischia di affondare','Sei stato coinvolto in una collisione']
};
var I18N = {
  nl: { ehLabel:'Eigenaar:', kopBoot:'Boot & eigenaar', labelNood:'Noodgeval',
    kopBericht:'Berichten',
    berichtUitleg:'Stuur een bericht aan de eigenaar van deze boot.',
    phNaam:'jouw naam', phTel:'jouw telefoonnummer', phVrij:'of typ zelf een bericht…', btnStuur:'STUUR',
    okBericht:'Bericht verzonden.', okNood:'Noodmelding verzonden.', foutVerzenden:'Versturen mislukt.',
    foutNaamTel:'Vul eerst je naam en telefoonnummer in.', foutTypEerst:'Typ eerst een bericht.',
    foutLimiet:'Je hebt het maximum aantal berichten bereikt. Probeer het over {wacht} opnieuw.',
    lockedHint:'Bediening vereist de eigenaars- of een gastpincode.', ontgrendelen:'Ontgrendelen →' },
  en: { ehLabel:'Owner:', kopBoot:'Boat & owner', labelNood:'Emergency',
    kopBericht:'Messages',
    berichtUitleg:'Send a message to the owner of this boat.',
    phNaam:'your name', phTel:'your phone number', phVrij:'or type your own message…', btnStuur:'SEND',
    okBericht:'Message sent.', okNood:'Emergency message sent.', foutVerzenden:'Sending failed.',
    foutNaamTel:'Please fill in your name and phone number first.', foutTypEerst:'Please type a message first.',
    foutLimiet:'You have reached the maximum number of messages. Try again in {wacht}.',
    lockedHint:"Control requires the owner's or a guest PIN.", ontgrendelen:'Unlock →' },
  de: { ehLabel:'Eigentümer:', kopBoot:'Boot & Eigentümer', labelNood:'Notfall',
    kopBericht:'Nachrichten',
    berichtUitleg:'Schick eine Nachricht an den Eigentümer dieses Boots.',
    phNaam:'dein Name', phTel:'deine Telefonnummer', phVrij:'oder schreib selbst eine Nachricht…', btnStuur:'SENDEN',
    okBericht:'Nachricht gesendet.', okNood:'Notfallmeldung gesendet.', foutVerzenden:'Senden fehlgeschlagen.',
    foutNaamTel:'Bitte zuerst Name und Telefonnummer ausfüllen.', foutTypEerst:'Bitte zuerst eine Nachricht eingeben.',
    lockedHint:'Bedienung erfordert den Eigentümer- oder einen Gast-PIN.', ontgrendelen:'Entsperren →' },
  fr: { ehLabel:'Propriétaire :', kopBoot:'Bateau & propriétaire', labelNood:'Urgence',
    kopBericht:'Messages',
    berichtUitleg:'Envoyez un message au propriétaire de ce bateau.',
    phNaam:'votre nom', phTel:'votre numéro de téléphone', phVrij:'ou écrivez votre propre message…', btnStuur:'ENVOYER',
    okBericht:'Message envoyé.', okNood:"Message d'urgence envoyé.", foutVerzenden:"Échec de l'envoi.",
    foutNaamTel:'Veuillez d\'abord indiquer votre nom et votre numéro de téléphone.', foutTypEerst:'Veuillez d\'abord écrire un message.',
    lockedHint:"La commande nécessite le code PIN du propriétaire ou d'un invité.", ontgrendelen:'Déverrouiller →' },
  es: { ehLabel:'Propietario:', kopBoot:'Barco y propietario', labelNood:'Emergencia',
    kopBericht:'Mensajes',
    berichtUitleg:'Envía un mensaje al propietario de este barco.',
    phNaam:'tu nombre', phTel:'tu número de teléfono', phVrij:'o escribe tu propio mensaje…', btnStuur:'ENVIAR',
    okBericht:'Mensaje enviado.', okNood:'Mensaje de emergencia enviado.', foutVerzenden:'Error al enviar.',
    foutNaamTel:'Primero rellena tu nombre y número de teléfono.', foutTypEerst:'Primero escribe un mensaje.',
    lockedHint:'El control requiere el PIN del propietario o de un invitado.', ontgrendelen:'Desbloquear →' },
  uk: { ehLabel:"Власник:", kopBoot:"Човен і власник", labelNood:'Надзвичайна ситуація',
    kopBericht:'Повідомлення',
    berichtUitleg:"Надішліть повідомлення власнику цього човна.",
    phNaam:"ваше ім'я", phTel:'ваш номер телефону', phVrij:'або напишіть своє повідомлення…', btnStuur:'НАДІСЛАТИ',
    okBericht:'Повідомлення надіслано.', okNood:'Повідомлення про надзвичайну ситуацію надіслано.', foutVerzenden:'Не вдалося надіслати.',
    foutNaamTel:"Спочатку вкажіть ім'я та номер телефону.", foutTypEerst:'Спочатку напишіть повідомлення.',
    lockedHint:'Для керування потрібен PIN-код власника або гостя.', ontgrendelen:'Розблокувати →' },
  pl: { ehLabel:'Właściciel:', kopBoot:'Łódź i właściciel', labelNood:'Nagły wypadek',
    kopBericht:'Wiadomości',
    berichtUitleg:'Wyślij wiadomość do właściciela tej łodzi.',
    phNaam:'twoje imię', phTel:'twój numer telefonu', phVrij:'lub napisz własną wiadomość…', btnStuur:'WYŚLIJ',
    okBericht:'Wiadomość wysłana.', okNood:'Wiadomość alarmowa wysłana.', foutVerzenden:'Wysyłanie nie powiodło się.',
    foutNaamTel:'Najpierw podaj imię i numer telefonu.', foutTypEerst:'Najpierw napisz wiadomość.',
    lockedHint:'Sterowanie wymaga kodu PIN właściciela lub gościa.', ontgrendelen:'Odblokuj →' },
  cs: { ehLabel:'Majitel:', kopBoot:'Loď a majitel', labelNood:'Nouzová situace',
    kopBericht:'Zprávy',
    berichtUitleg:'Pošlete zprávu majiteli této lodi.',
    phNaam:'vaše jméno', phTel:'vaše telefonní číslo', phVrij:'nebo napište vlastní zprávu…', btnStuur:'ODESLAT',
    okBericht:'Zpráva odeslána.', okNood:'Nouzová zpráva odeslána.', foutVerzenden:'Odeslání se nezdařilo.',
    foutNaamTel:'Nejprve vyplňte jméno a telefonní číslo.', foutTypEerst:'Nejprve napište zprávu.',
    lockedHint:'Ovládání vyžaduje PIN majitele nebo hosta.', ontgrendelen:'Odemknout →' },
  da: { ehLabel:'Ejer:', kopBoot:'Båd & ejer', labelNood:'Nødsituation',
    kopBericht:'Beskeder',
    berichtUitleg:'Send en besked til ejeren af denne båd.',
    phNaam:'dit navn', phTel:'dit telefonnummer', phVrij:'eller skriv selv en besked…', btnStuur:'SEND',
    okBericht:'Besked sendt.', okNood:'Nødbesked sendt.', foutVerzenden:'Afsendelse mislykkedes.',
    foutNaamTel:'Udfyld først navn og telefonnummer.', foutTypEerst:'Skriv først en besked.',
    lockedHint:'Betjening kræver ejerens eller en gæstepinkode.', ontgrendelen:'Lås op →' },
  pt: { ehLabel:'Proprietário:', kopBoot:'Barco e proprietário', labelNood:'Emergência',
    kopBericht:'Mensagens',
    berichtUitleg:'Envie uma mensagem ao proprietário deste barco.',
    phNaam:'o seu nome', phTel:'o seu número de telefone', phVrij:'ou escreva a sua própria mensagem…', btnStuur:'ENVIAR',
    okBericht:'Mensagem enviada.', okNood:'Mensagem de emergência enviada.', foutVerzenden:'Falha ao enviar.',
    foutNaamTel:'Preencha primeiro o seu nome e número de telefone.', foutTypEerst:'Escreva primeiro uma mensagem.',
    lockedHint:'O controlo requer o PIN do proprietário ou de um convidado.', ontgrendelen:'Desbloquear →' },
  it: { ehLabel:'Proprietario:', kopBoot:'Barca e proprietario', labelNood:'Emergenza',
    kopBericht:'Messaggi',
    berichtUitleg:'Invia un messaggio al proprietario di questa barca.',
    phNaam:'il tuo nome', phTel:'il tuo numero di telefono', phVrij:'oppure scrivi tu stesso un messaggio…', btnStuur:'INVIA',
    okBericht:'Messaggio inviato.', okNood:'Messaggio di emergenza inviato.', foutVerzenden:'Invio non riuscito.',
    foutNaamTel:'Inserisci prima nome e numero di telefono.', foutTypEerst:'Scrivi prima un messaggio.',
    lockedHint:'Il comando richiede il PIN del proprietario o di un ospite.', ontgrendelen:'Sblocca →' }
};

// ─── Openbaar (geen PIN): boot/eigenaar-info + "iets is los"-berichtje ─────
function ladenPubliek(){
  fetch('/info/publiek').then(function(r){ return r.json(); }).then(function(d){
    var dict = huidigDict();
    document.getElementById('pubInfo').innerHTML =
      '<div style="font-size:.9rem;"><b>' + esc(d.boot || '?') + '</b>' +
      (d.type ? ' — ' + esc(d.type) : '') + '</div>' +
      (d.eigenaar ? '<div style="color:var(--text-dim);font-size:.8rem;margin-top:2px;">' + esc(dict.ehLabel) + ' ' + esc(d.eigenaar) + '</div>' : '');
  }).catch(function(){});
}

var BERICHT_NAAM_KEY = 'bkos_bericht_naam';
var BERICHT_TEL_KEY  = 'bkos_bericht_tel';

// ─── Noodgeval-knoppen: vaste set, naam/telefoon optioneel — zie bericht.h.
function laadNood(){
  var taal = huidigeTaal();
  fetch('/bericht/nood/lijst').then(function(r){ return r.json(); }).then(function(d){
    var presets = d.presets || [], anker = !!d.anker;
    document.getElementById('noodGrid').innerHTML = presets.map(function(p, i){
      if (p.alleenAnker && !anker) return '';
      var label = (NOOD_VERTAAL[taal] && NOOD_VERTAAL[taal][i]) ? NOOD_VERTAAL[taal][i] : p.tekst;
      return '<button class="mbtn nood" onclick="stuurNood(' + i + ')">' + esc(label) + '</button>';
    }).join('');
  }).catch(function(){});
}

function noodMelding(tekst, isFout){
  var el = document.getElementById('noodOk');
  el.style.color = isFout ? 'var(--red)' : 'var(--green)';
  el.textContent = tekst;
  setTimeout(function(){ if (el.textContent === tekst) el.textContent = ''; }, 4000);
}

function stuurNood(i){
  // Naam/telefoon zijn hier optioneel — wél meesturen (en onthouden) als ze
  // al ingevuld staan, maar nooit blokkeren als ze leeg zijn.
  var dict = huidigDict();
  var naam = document.getElementById('berichtAfzNaam').value.trim();
  var tel  = document.getElementById('berichtAfzTel').value.trim();
  if (naam) localStorage.setItem(BERICHT_NAAM_KEY, naam);
  if (tel)  localStorage.setItem(BERICHT_TEL_KEY, tel);
  var fd = new URLSearchParams(); fd.set('idx', i); fd.set('naam', naam); fd.set('tel', tel);
  fetch('/bericht/nood/verzend', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){ noodMelding(d.ok ? dict.okNood : dict.foutVerzenden, !d.ok); })
    .catch(function(){ noodMelding(dict.foutVerzenden, true); });
}

function ladenBericht(){
  var naamEl = document.getElementById('berichtAfzNaam');
  var telEl  = document.getElementById('berichtAfzTel');
  naamEl.value = localStorage.getItem(BERICHT_NAAM_KEY) || '';
  telEl.value  = localStorage.getItem(BERICHT_TEL_KEY)  || '';
  // Server-kant (MAC-adres, zie mac_record.h) vult aan waar localStorage
  // niets weet — bv. een ander apparaat/browser dan de vorige keer.
  if (!naamEl.value || !telEl.value) {
    fetch('/bericht/afzender').then(function(r){ return r.json(); }).then(function(d){
      if (!naamEl.value && d.naam) naamEl.value = d.naam;
      if (!telEl.value  && d.tel)  telEl.value  = d.tel;
    }).catch(function(){});
  }
  var taal = huidigeTaal();
  fetch('/bericht/lijst').then(function(r){ return r.json(); }).then(function(d){
    var presets = d.presets || [];
    document.getElementById('berichtGrid').innerHTML = presets.map(function(t, i){
      var idxNl = PRESET_NL.indexOf(t);
      var label = (idxNl >= 0 && PRESET_VERTAAL[taal]) ? PRESET_VERTAAL[taal][idxNl] : t;
      return '<button class="mbtn" onclick="stuurBericht(' + i + ')">' + esc(label) + '</button>';
    }).join('');
  }).catch(function(){});
}

function berichtMelding(tekst, isFout){
  var el = document.getElementById('berichtOk');
  el.style.color = isFout ? 'var(--red)' : 'var(--green)';
  el.textContent = tekst;
  setTimeout(function(){ if (el.textContent === tekst) el.textContent = ''; }, 4000);
}

// Naam/telefoon worden bewaard in localStorage — hoeft maar één keer per
// toestel ingevuld, ook al kunnen daarna meerdere berichten (presets én vrije
// tekst) verstuurd worden.
function berichtAfzGegevens(){
  var naam = document.getElementById('berichtAfzNaam').value.trim();
  var tel  = document.getElementById('berichtAfzTel').value.trim();
  if (!naam || !tel) { berichtMelding(huidigDict().foutNaamTel, true); return null; }
  localStorage.setItem(BERICHT_NAAM_KEY, naam);
  localStorage.setItem(BERICHT_TEL_KEY, tel);
  return { naam: naam, tel: tel };
}

// Ratelimiet (mac_record.h) geeft de resterende wachttijd in seconden mee —
// leesbaar maken i.p.v. kaal "3600 seconden".
function _berichtLeesbareTijd(sec){
  if (sec < 90) return sec + 's';
  var min = Math.ceil(sec / 60);
  if (min < 90) return min + 'min';
  return Math.ceil(min / 60) + 'u';
}
function _berichtFoutmelding(d, dict){
  if (d.reden === 'limiet') return (dict.foutLimiet || dict.foutVerzenden).replace('{wacht}', _berichtLeesbareTijd(d.wachtSec || 0));
  return dict.foutVerzenden;
}

function stuurBericht(i){
  var dict = huidigDict();
  var afz = berichtAfzGegevens(); if (!afz) return;
  var fd = new URLSearchParams(); fd.set('idx', i); fd.set('naam', afz.naam); fd.set('tel', afz.tel);
  fd.set('pin', localStorage.getItem(PIN_KEY) || '');
  fetch('/bericht/verzend', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){ berichtMelding(d.ok ? dict.okBericht : _berichtFoutmelding(d, dict), !d.ok); })
    .catch(function(){ berichtMelding(dict.foutVerzenden, true); });
}

function stuurBerichtVrij(){
  var dict = huidigDict();
  var afz = berichtAfzGegevens(); if (!afz) return;
  var veld = document.getElementById('berichtVrijeTekst');
  var tekst = veld.value.trim();
  if (!tekst) { berichtMelding(dict.foutTypEerst, true); return; }
  var fd = new URLSearchParams(); fd.set('tekst', tekst); fd.set('naam', afz.naam); fd.set('tel', afz.tel);
  fd.set('pin', localStorage.getItem(PIN_KEY) || '');
  fetch('/bericht/verzend', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){
      berichtMelding(d.ok ? dict.okBericht : _berichtFoutmelding(d, dict), !d.ok);
      if (d.ok) veld.value = '';
    })
    .catch(function(){ berichtMelding(dict.foutVerzenden, true); });
}

// ─── Eigen achtergrondfoto (staand/liggend, apart slot per oriëntatie) ─────
// Puur cosmetisch, dus altijd toegepast (ook zonder pincode) — het UPLOADEN
// van een nieuwe foto blijft wel achter de pincode (zie de #gated-sectie).
// Sinds 0.2.261231.2 de foto achter het huispaneel in de BKOS-weergave (BKS.S.fotoLiggend / fotoStaand);
// zonder eigen foto de HAVEN-foto van de boordcomputer. Alleen bij het laden en na uploaden/weghalen opvragen
// (vroeger bij elke resize, met elke keer een nieuwe URL = de foto steeds opnieuw downloaden).
var _agVersie = Date.now();
function achtergrondToepassen(){
  fetch('/achtergrond/info').then(function(r){ return r.json(); }).then(function(d){
    var url = function(slot){ return '/achtergrond/foto?slot=' + slot + '&v=' + _agVersie; };
    if (typeof BKS !== 'undefined') {
      BKS.S.fotoLiggend = d.liggend ? url('liggend') : null;
      BKS.S.fotoStaand = d.staand ? url('staand') : null;
      bkosTeken();
    } else window._agWacht = d;
    var wl = document.getElementById('agWegLiggend'), ws_ = document.getElementById('agWegStaand');
    if (wl) wl.style.display = d.liggend ? '' : 'none';
    if (ws_) ws_.style.display = d.staand ? '' : 'none';
    bkosAchtergrond();
  }).catch(function(){});
}
function achtergrondWeg(slot){
  if (needAuth()) return;
  var fd = new URLSearchParams(); fd.append('slot', slot); fd.append('pin', localStorage.getItem(PIN_KEY) || '');
  fetch('/achtergrond/verwijder', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){ document.getElementById('agMelding').textContent = d.ok ? 'Eigen foto weggehaald.' : 'Weghalen mislukt.'; _agVersie = Date.now(); achtergrondToepassen(); })
    .catch(function(){ document.getElementById('agMelding').textContent = 'Weghalen mislukt.'; });
}

// ─── Eén gedeelde interactieve pan/zoom/crop-modal voor alle 3 foto-uploads
// (HAVEN-dashboardfoto, achtergrond liggend, achtergrond staand) — elk met
// zijn eigen doelresolutie/kwaliteitsladder/servergrens, cropTarget bepaalt
// welke bij bevestigen wordt gebruikt en waarheen geüpload wordt.
// liggend/staand waren 1280x720/1536KB — veel te groot voor de daadwerkelijk
// geflashte SPIFFS-partitie (~2MB, gedeeld met alle andere opgeslagen data);
// dat was de reden dat die upload steevast mislukte. Puur een CSS-achtergrond
// achter een donkere overlay (nooit door het apparaat zelf gedecodeerd), dus
// fors kleiner scheelt nauwelijks zichtbaar maar past nu daadwerkelijk.
var CROP_TARGETS = {
  liggend: { doelW: 960, doelH: 540, maxBytes: 400 * 1024, stappen: [0.8, 0.65, 0.5, 0.35, 0.22, 0.12] },
  staand:  { doelW: 540, doelH: 960, maxBytes: 400 * 1024, stappen: [0.8, 0.65, 0.5, 0.35, 0.22, 0.12] },
  haven:   { doelW: 800, doelH: 480, maxBytes: 300 * 1024, stappen: [0.75, 0.6, 0.45, 0.32, 0.22, 0.14, 0.08, 0.04] }
};

// ─── Foutcodes bij mislukte foto-uploads — eerste cijfer = WELKE foto
// (1=HAVEN-dashboard, 2=achtergrond liggend, 3=achtergrond staand), tweede
// cijfer = WAT er misging. Zo kan Brendan "fout 2.4" doorgeven i.p.v. de hele
// melding te moeten overtypen. `redenSleutel` is dezelfde string als de
// server in het "reden"-veld van de JSON-respons stuurt (zie webapp.ino/
// haven_achtergrond.ino) — geen aparte vertaaltabel nodig.
var FOUTCODE_GROEP = { haven: 1, liggend: 2, staand: 3 };
var FOUTCODE_REDEN = { pin: 1, groot: 2, ruimte: 3, schrijffout: 4, vol: 5, leeg: 6, verbinding: 6, bijsnijden: 7, laden: 8, onbekend: 0 };
var FOUTTEKST_REDEN = {
  pin: 'geen toegang',
  groot: 'bestand nog te groot, ook na compressie',
  ruimte: 'te weinig vrije opslag over',
  schrijffout: 'het bestandssysteem weigerde te schrijven — verwijder een oude foto en probeer opnieuw',
  vol: 'alle foto-plekken zijn bezet — verwijder er eerst één hieronder',
  leeg: 'lege upload',
  verbinding: 'verbindingsfout',
  laden: 'kon de foto niet laden',
  onbekend: 'onbekende fout'
};
function foutCode(doel, redenSleutel){
  var groep = FOUTCODE_GROEP[doel] || 0;
  var reden = FOUTCODE_REDEN[redenSleutel]; if (reden == null) reden = 0;
  return groep + '.' + reden;
}
function uploadFoutTekst(doel, redenSleutel){
  var tekst = FOUTTEKST_REDEN[redenSleutel] || FOUTTEKST_REDEN.onbekend;
  return 'Upload mislukt (fout ' + foutCode(doel, redenSleutel) + '): ' + tekst + '.';
}

var cropTarget = null;
var cropImgEl, cropVp;
var cropNatW = 0, cropNatH = 0;
var cropBaseScale = 1, cropScale = 1;
var cropPanX = 0, cropPanY = 0;
var cropSlepen = false, cropStartX = 0, cropStartY = 0, cropStartPanX = 0, cropStartPanY = 0;
// Twee-vinger pinch-to-zoom naast de schuif — cropPointers houdt actieve
// aanrakingen bij (pointerId -> {x,y}); zodra er 2 zijn, bepaalt de
// afstandsverandering tussen die twee de zoom (i.p.v. slepen).
var cropPointers = {};
var cropPinchStartDist = 0, cropPinchStartScale = 1;
// Blob-URL van de momenteel geladen foto — expliciet vrijgegeven zodra we
// 'm niet meer nodig hebben (nieuwe foto, annuleren, of na het bijsnijden).
// Zonder dit stapelen herhaalde uploads in dezelfde sessie op (elke
// createObjectURL() blijft anders het volledige origineel — soms 10+MB van
// een telefooncamera — vasthouden tot de pagina ververst wordt), wat op een
// telefoon uiteindelijk geheugendruk kan geven.
var cropObjectUrl = null;

function cropMelding(target, tekst, isFout){
  var el = document.getElementById(target === 'haven' ? 'fotosMelding' : 'agMelding');
  if (!el) return;
  el.style.color = isFout ? 'var(--red)' : 'var(--green)';
  el.textContent = tekst;
}

function openCrop(file, target){
  cropTarget = target;
  cropImgEl = document.getElementById('cropImg');
  cropVp = document.getElementById('cropViewport');
  cropPointers = {}; cropSlepen = false; cropPinchStartDist = 0;
  var cfg = CROP_TARGETS[target];
  cropVp.style.aspectRatio = cfg.doelW + '/' + cfg.doelH;
  if (cropObjectUrl) { URL.revokeObjectURL(cropObjectUrl); cropObjectUrl = null; }
  // Eerder kon dit hier stil blijven hangen (geen melding, geen crop-scherm)
  // als de foto om wat voor reden dan ook nooit klaar met laden was — deze
  // time-out garandeert nu altijd een zichtbare (en doorgeefbare) foutcode
  // i.p.v. een oorzaakloze stilte.
  var afgehandeld = false;
  var timeoutId = setTimeout(function(){
    if (afgehandeld) return;
    afgehandeld = true;
    cropMelding(target, uploadFoutTekst(target, 'laden') + ' (time-out)', true);
  }, 8000);
  var img = new Image();
  img.onload = function(){
    if (afgehandeld) return;
    afgehandeld = true; clearTimeout(timeoutId);
    cropNatW = img.naturalWidth; cropNatH = img.naturalHeight;
    cropImgEl.src = img.src;
    document.getElementById('cropZoom').value = 100;
    document.getElementById('cropModal').classList.remove('hidden');
    requestAnimationFrame(cropHerbereken);
  };
  img.onerror = function(){
    if (afgehandeld) return;
    afgehandeld = true; clearTimeout(timeoutId);
    cropMelding(target, uploadFoutTekst(target, 'laden'), true);
  };
  cropObjectUrl = URL.createObjectURL(file);
  img.src = cropObjectUrl;
}

function cropHerbereken(){
  var vpW = cropVp.clientWidth, vpH = cropVp.clientHeight;
  cropBaseScale = Math.max(vpW / cropNatW, vpH / cropNatH);
  var zoom = document.getElementById('cropZoom').value / 100;
  cropScale = cropBaseScale * zoom;
  var dispW = cropNatW * cropScale, dispH = cropNatH * cropScale;
  cropPanX = Math.min(0, Math.max(vpW - dispW, (vpW - dispW) / 2));
  cropPanY = Math.min(0, Math.max(vpH - dispH, (vpH - dispH) / 2));
  cropToon();
}
function cropToon(){
  cropImgEl.style.width  = (cropNatW * cropScale) + 'px';
  cropImgEl.style.height = (cropNatH * cropScale) + 'px';
  cropImgEl.style.transform = 'translate(' + cropPanX + 'px,' + cropPanY + 'px)';
}
function cropKlem(){
  var vpW = cropVp.clientWidth, vpH = cropVp.clientHeight;
  var dispW = cropNatW * cropScale, dispH = cropNatH * cropScale;
  cropPanX = Math.min(0, Math.max(vpW - dispW, cropPanX));
  cropPanY = Math.min(0, Math.max(vpH - dispH, cropPanY));
}
document.getElementById('cropZoom').addEventListener('input', function(e){
  if (!cropVp) return;
  var vpW = cropVp.clientWidth, vpH = cropVp.clientHeight;
  var midXvoor = (vpW / 2 - cropPanX) / cropScale;
  var midYvoor = (vpH / 2 - cropPanY) / cropScale;
  cropScale = cropBaseScale * (e.target.value / 100);
  cropPanX = vpW / 2 - midXvoor * cropScale;
  cropPanY = vpH / 2 - midYvoor * cropScale;
  cropKlem();
  cropToon();
});
function _cropPinchDist(){
  var ids = Object.keys(cropPointers);
  var a = cropPointers[ids[0]], b = cropPointers[ids[1]];
  return Math.hypot(a.x - b.x, a.y - b.y);
}
document.getElementById('cropViewport').addEventListener('pointerdown', function(e){
  cropVp.setPointerCapture(e.pointerId);
  cropPointers[e.pointerId] = { x: e.clientX, y: e.clientY };
  var ids = Object.keys(cropPointers);
  if (ids.length >= 2) {
    cropSlepen = false;
    cropPinchStartDist = _cropPinchDist();
    cropPinchStartScale = cropScale;
  } else {
    cropSlepen = true;
    cropStartX = e.clientX; cropStartY = e.clientY;
    cropStartPanX = cropPanX; cropStartPanY = cropPanY;
  }
});
document.getElementById('cropViewport').addEventListener('pointermove', function(e){
  if (!(e.pointerId in cropPointers)) return;
  cropPointers[e.pointerId] = { x: e.clientX, y: e.clientY };
  var ids = Object.keys(cropPointers);
  if (ids.length >= 2) {
    if (cropPinchStartDist <= 0) return;
    var vpW = cropVp.clientWidth, vpH = cropVp.clientHeight;
    var midXvoor = (vpW / 2 - cropPanX) / cropScale;
    var midYvoor = (vpH / 2 - cropPanY) / cropScale;
    var nieuweScale = cropPinchStartScale * (_cropPinchDist() / cropPinchStartDist);
    var nieuwZoom = Math.min(400, Math.max(100, (nieuweScale / cropBaseScale) * 100));
    document.getElementById('cropZoom').value = nieuwZoom;
    cropScale = cropBaseScale * (nieuwZoom / 100);
    cropPanX = vpW / 2 - midXvoor * cropScale;
    cropPanY = vpH / 2 - midYvoor * cropScale;
    cropKlem();
    cropToon();
  } else if (cropSlepen) {
    cropPanX = cropStartPanX + (e.clientX - cropStartX);
    cropPanY = cropStartPanY + (e.clientY - cropStartY);
    cropKlem();
    cropToon();
  }
});
function _cropPointerWeg(e){
  delete cropPointers[e.pointerId];
  var ids = Object.keys(cropPointers);
  if (ids.length === 1) {
    // Nog één vinger over: gewoon verder slepen vanaf de huidige positie
    // i.p.v. een sprong te geven t.o.v. de oude pinch-startpositie.
    var p = cropPointers[ids[0]];
    cropSlepen = true;
    cropStartX = p.x; cropStartY = p.y;
    cropStartPanX = cropPanX; cropStartPanY = cropPanY;
  } else {
    cropSlepen = false;
  }
}
document.getElementById('cropViewport').addEventListener('pointerup', _cropPointerWeg);
document.getElementById('cropViewport').addEventListener('pointercancel', _cropPointerWeg);

function cropAnnuleer(){
  document.getElementById('cropModal').classList.add('hidden');
  if (cropImgEl) cropImgEl.src = '';
  if (cropObjectUrl) { URL.revokeObjectURL(cropObjectUrl); cropObjectUrl = null; }
  cropTarget = null;
}

function cropEncodeerBinnenBudget(canvas, stapIdx, cfg, callback){
  canvas.toBlob(function(blob){
    var laatsteStap = stapIdx >= cfg.stappen.length - 1;
    if (blob && blob.size <= cfg.maxBytes) callback(blob, true);
    else if (laatsteStap) callback(blob, false);
    else cropEncodeerBinnenBudget(canvas, stapIdx + 1, cfg, callback);
  }, 'image/jpeg', cfg.stappen[stapIdx]);
}

function cropBevestig(){
  var target = cropTarget;
  if (!target) return;
  var cfg = CROP_TARGETS[target];
  // Meten VÓÓR verbergen — een verborgen element geeft clientWidth/Height 0
  // terug, waardoor drawImage() niets tekent en canvas.toBlob() dat exporteert
  // als een volledig ZWARTE JPEG (geen alphakanaal in dat formaat). Dit was de
  // daadwerkelijke oorzaak van eerder gemelde zwarte-foto's/mislukte uploads.
  // De try/catch eromheen zorgt dat een onverwachte fout hier voortaan altijd
  // een zichtbare melding geeft i.p.v. een stille, oneindige "wordt verwerkt…".
  var vpW = cropVp.clientWidth, vpH = cropVp.clientHeight;
  var sx = -cropPanX / cropScale, sy = -cropPanY / cropScale;
  var sw = vpW / cropScale, sh = vpH / cropScale;
  document.getElementById('cropModal').classList.add('hidden');
  cropMelding(target, 'Foto wordt verwerkt…', false);
  try {
    if (!(sw > 0) || !(sh > 0)) throw new Error('leeg kader');
    var canvas = document.createElement('canvas');
    canvas.width = cfg.doelW; canvas.height = cfg.doelH;
    var ctx = canvas.getContext('2d');
    ctx.drawImage(cropImgEl, sx, sy, sw, sh, 0, 0, cfg.doelW, cfg.doelH);
    // Het volledige (mogelijk 10+MB) origineel is nu niet meer nodig — de
    // canvas hierboven heeft het al op de kleine doelresolutie vastgelegd.
    if (cropObjectUrl) { URL.revokeObjectURL(cropObjectUrl); cropObjectUrl = null; }
    cropEncodeerBinnenBudget(canvas, 0, cfg, function(blob, gelukt){
      if (!gelukt) { cropMelding(target, uploadFoutTekst(target, 'groot'), true); return; }
      if (target === 'haven') uploadHavenFoto(blob);
      else uploadAchtergrondFoto(blob, target === 'liggend');
    });
  } catch (e) {
    cropMelding(target, 'Bijsnijden mislukt (' + e.message + ') — fout ' + foutCode(target, 'bijsnijden') + '. Probeer het opnieuw.', true);
  }
  cropTarget = null;
}

function uploadAchtergrondFoto(blob, liggend){
  var doel = liggend ? 'liggend' : 'staand';
  var fd = new FormData(); fd.append('foto', blob, 'bg.jpg');
  var xhr = new XMLHttpRequest();
  xhr.open('POST', '/achtergrond/upload?slot=' + doel + '&pin=' + encodeURIComponent(localStorage.getItem(PIN_KEY) || ''));
  xhr.onload = function(){
    if (xhr.status === 200){ cropMelding(doel, 'Opgeslagen.', false); _agVersie = Date.now(); achtergrondToepassen(); return; }
    var d = {}; try { d = JSON.parse(xhr.responseText); } catch(e){}
    cropMelding(doel, uploadFoutTekst(doel, d.reden || 'onbekend'), true);
  };
  xhr.onerror = function(){ cropMelding(doel, uploadFoutTekst(doel, 'verbinding'), true); };
  xhr.send(fd);
}

function uploadHavenFoto(blob){
  var fd = new FormData(); fd.append('foto', blob, 'foto.jpg');
  var xhr = new XMLHttpRequest();
  xhr.open('POST', '/fotos/upload?pin=' + encodeURIComponent(localStorage.getItem(PIN_KEY) || ''));
  xhr.onload = function(){
    var d = {}; try { d = JSON.parse(xhr.responseText); } catch(e){}
    if (xhr.status === 200 && d.ok) { cropMelding('haven', 'Foto opgeslagen als ' + d.naam + '.', false); fotosLijst(); fotosInfo(); }
    else {
      cropMelding('haven', uploadFoutTekst('haven', d.reden || 'onbekend'), true);
      fotosInfo();
    }
  };
  xhr.onerror = function(){ cropMelding('haven', uploadFoutTekst('haven', 'verbinding'), true); };
  xhr.send(fd);
}

document.getElementById('agInputLiggend').addEventListener('change', function(e){
  var f = e.target.files[0]; e.target.value = ''; if (f) openCrop(f, 'liggend');
});
document.getElementById('agInputStaand').addEventListener('change', function(e){
  var f = e.target.files[0]; e.target.value = ''; if (f) openCrop(f, 'staand');
});
document.getElementById('fotoInputHaven').addEventListener('change', function(e){
  var f = e.target.files[0]; e.target.value = ''; if (f) openCrop(f, 'haven');
});

// ─── FOTOS-tab: HAVEN-dashboardfoto's uploaden/lijst/verwijderen ───────────
function fotosInfo(){
  fetch('/fotos/info').then(function(r){ return r.json(); }).then(function(d){
    if (d.w && d.h) { CROP_TARGETS.haven.doelW = d.w; CROP_TARGETS.haven.doelH = d.h; }
    if (d.maxBytes) CROP_TARGETS.haven.maxBytes = d.maxBytes;
    var st = document.getElementById('fotosStatus');
    if (!st) return;
    var vol = (d.aantal >= d.maxAantal) || (d.vrij < 20000);
    st.style.color = vol ? 'var(--red)' : 'var(--text-dim)';
    st.textContent = d.aantal + '/' + d.maxAantal + ' foto\'s · ' + fmtBytes(d.vrij) + ' vrij op het apparaat'
      + (vol ? ' — verwijder een oude foto of maak ruimte vrij vóór het uploaden' : '');
  }).catch(function(){});
}
function fotosLijst(){
  fetch('/fotos/lijst').then(function(r){ return r.json(); }).then(function(d){
    var fotos = d.fotos || [];
    var box = document.getElementById('fotosLijst');
    if (!fotos.length){ box.innerHTML = '<div style="color:var(--text-dim);font-size:.85rem;">Nog geen eigen foto\'s.</div>'; return; }
    box.innerHTML = fotos.map(function(f){
      return '<div class="filerow"><img src="/fotos/foto?naam=' + encodeURIComponent(f.naam) + '" style="width:44px;height:28px;object-fit:cover;border-radius:4px;flex:none;">' +
             '<div class="naam">' + esc(f.naam) + '</div>' +
             '<div class="grootte">' + fmtBytes(f.bytes) + '</div>' +
             '<button class="del" onclick="fotoVerwijderen(\'' + esc(f.naam) + '\')">WISSEN</button></div>';
    }).join('');
  }).catch(function(){});
}
function fotoVerwijderen(naam){
  if (needAuth()) return;
  var fd = new URLSearchParams(); fd.set('pin', localStorage.getItem(PIN_KEY) || ''); fd.set('naam', naam);
  fetch('/fotos/verwijder', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(){ fotosLijst(); })
    .catch(function(){});
}

// ─── INSTELLINGEN-tab: boot/eigenaar-info, pincode wijzigen, gastcodes ─────
function escAttr(s){
  return String(s == null ? '' : s).replace(/&/g,'&amp;').replace(/"/g,'&quot;').replace(/</g,'&lt;').replace(/>/g,'&gt;');
}
function veldRij(label, attr, idx, waarde, numeriek){
  return '<label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">' + esc(label) + '</label>' +
         '<input data-' + attr + '="' + idx + '" class="inst' + attr + 'Veld" type="' + (numeriek?'number':'text') +
         '" value="' + escAttr(waarde) + '" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:10px;">';
}
function frapStatus(){
  var pin = localStorage.getItem(PIN_KEY) || '';
  fetch('/foutlog/status?pin=' + encodeURIComponent(pin)).then(function(r){ return r.json(); }).then(function(d){
    var el = document.getElementById('frapStatus'); if (!el) return;
    el.textContent = 'Rapportage: ' + (d.aan ? 'AAN' : 'UIT') + '  |  Token: ' + (d.token ? 'aanwezig' : 'niet ingesteld');
  }).catch(function(){});
}
function frapPost(body, okTekst){
  var pin = localStorage.getItem(PIN_KEY) || '';
  var el = document.getElementById('frapMelding');
  fetch('/foutlog/instellen?pin=' + encodeURIComponent(pin), {
    method: 'POST', headers: {'Content-Type':'application/x-www-form-urlencoded'}, body: body
  }).then(function(r){ return r.json().then(function(d){ return {s:r.status, d:d}; }); })
    .then(function(res){
      if (res.s === 200 && res.d.ok) { el.style.color = 'var(--green)'; el.textContent = okTekst; frapStatus(); }
      else { el.style.color = 'var(--red)'; el.textContent = 'Mislukt' + (res.d.reden ? ' (' + res.d.reden + ')' : '') + '.'; }
    }).catch(function(){ el.style.color = 'var(--red)'; el.textContent = 'Mislukt (verbinding).'; });
}
function frapOpslaan(){
  if (needAuth()) return;
  var t = document.getElementById('frapToken').value.trim();
  if (!t) { var el = document.getElementById('frapMelding'); el.style.color = 'var(--red)'; el.textContent = 'Plak eerst een token.'; return; }
  frapPost('token=' + encodeURIComponent(t) + '&aan=1', 'Token opgeslagen, rapportage staat AAN.');
  document.getElementById('frapToken').value = '';
}
function frapAan(aan){
  if (needAuth()) return;
  frapPost('aan=' + (aan ? '1' : '0'), aan ? 'Rapportage AAN.' : 'Rapportage UIT.');
}
function updpinStatus(){
  var pin = localStorage.getItem(PIN_KEY) || '';
  fetch('/updpin/status?pin=' + encodeURIComponent(pin)).then(function(r){ return r.json(); }).then(function(d){
    var el = document.getElementById('updpinStatus'); if (!el) return;
    el.textContent = 'Updates zonder pincode: ' + (d.aan ? 'AAN' : 'UIT');
  }).catch(function(){});
}
function updpinZet(aan){
  if (needAuth()) return;
  var pin = localStorage.getItem(PIN_KEY) || '';
  var el = document.getElementById('updpinMelding');
  fetch('/updpin/zet?pin=' + encodeURIComponent(pin), {
    method: 'POST', headers: {'Content-Type':'application/x-www-form-urlencoded'}, body: 'aan=' + (aan ? '1' : '0')
  }).then(function(r){ return r.json(); }).then(function(d){
    if (d.ok) { el.style.color = 'var(--green)'; el.textContent = 'Opgeslagen.'; updpinStatus(); }
    else { el.style.color = 'var(--red)'; el.textContent = 'Mislukt (pincode).'; }
  }).catch(function(){ el.style.color = 'var(--red)'; el.textContent = 'Mislukt (verbinding).'; });
}
function instellingenLaden(){ send({t:'instellingen_get'}); frapStatus(); updpinStatus(); }
function renderInstellingen(){
  var d = instellingenData;
  document.getElementById('instBoot').innerHTML =
    veldRij('Zeilnummer', 'zn', 0, d.zeilnr, false) +
    veldRij('Apparaatnaam', 'nm', 0, d.naam, false) +
    (d.boot || []).map(function(v, i){ return veldRij(v.label, 'bi', i, v.waarde, v.num); }).join('');
  document.getElementById('instEig').innerHTML =
    (d.eig || []).map(function(v, i){ return veldRij(v.label, 'ei', i, v.waarde, false); }).join('');
}
function instellingenOpslaan(){
  if (needAuth()) return;
  var obj = {t:'instellingen_set'};
  var zn = document.querySelector('[data-zn]'); if (zn) obj.zeilnr = zn.value;
  var nm = document.querySelector('[data-nm]'); if (nm) obj.naam = nm.value;
  document.querySelectorAll('.instbiVeld').forEach(function(el){ obj['b' + el.getAttribute('data-bi')] = el.value; });
  document.querySelectorAll('.insteiVeld').forEach(function(el){ obj['e' + el.getAttribute('data-ei')] = el.value; });
  send(obj);
  var el = document.getElementById('instMelding');
  el.style.color = 'var(--green)'; el.textContent = 'Opgeslagen.';
  setTimeout(function(){ el.textContent = ''; }, 3000);
}

function instellingenExport(soort){
  if (needAuth()) return;
  var pin = localStorage.getItem(PIN_KEY) || '';
  var io = soort === 'io';
  var el = document.getElementById('instBackupMelding');
  el.style.color = 'var(--text-dim)'; el.textContent = 'Bezig met voorbereiden...';
  fetch('/instellingen/export?pin=' + encodeURIComponent(pin) + (io ? '&alleen=io' : ''))
    .then(function(r){ if (!r.ok) throw new Error('status ' + r.status); return r.blob(); })
    .then(function(blob){
      var url = URL.createObjectURL(blob);
      var a = document.createElement('a');
      a.href = url; a.download = io ? 'bkos_io.json' : 'bkos_backup.json';
      document.body.appendChild(a);
      a.click();
      // Direct verwijderen kan in sommige browsers de download afbreken —
      // pas ná een korte vertraging opruimen.
      setTimeout(function(){ document.body.removeChild(a); URL.revokeObjectURL(url); }, 1000);
      el.textContent = '';
    })
    .catch(function(){
      el.style.color = 'var(--red)'; el.textContent = 'Exporteren mislukt (onjuiste pincode of verbinding).';
    });
}
function instellingenImportUpload(input){
  if (needAuth()) return;
  var f = input.files[0]; if (!f) return;
  var el = document.getElementById('instBackupMelding');
  var reader = new FileReader();
  reader.onload = function(){
    el.style.color = 'var(--text-dim)'; el.textContent = 'Bezig met importeren…';
    var pin = localStorage.getItem(PIN_KEY) || '';
    fetch('/instellingen/import?pin=' + encodeURIComponent(pin), {
      method: 'POST', headers: {'Content-Type':'application/json'}, body: reader.result
    }).then(function(r){ return r.json().then(function(d){ return {status:r.status, d:d}; }); })
      .then(function(res){
        if (res.status === 200 && res.d.ok) {
          el.style.color = 'var(--green)';
          el.textContent = 'Geïmporteerd (' + res.d.aantal + ' bestanden). Apparaat herstart nu…';
        } else {
          el.style.color = 'var(--red)';
          el.textContent = 'Importeren mislukt' + (res.d.reden ? ' (' + res.d.reden + ')' : '') + '.';
        }
      }).catch(function(){
        el.style.color = 'var(--red)'; el.textContent = 'Importeren mislukt (verbinding).';
      });
  };
  reader.readAsText(f);
  input.value = '';
}
function pinWijzigen(){
  if (needAuth()) return;
  var oud = document.getElementById('pinOud').value;
  var nieuw = document.getElementById('pinNieuw').value;
  var el = document.getElementById('pinWijzMelding');
  if (oud.length !== 4 || nieuw.length !== 4){
    el.style.color = 'var(--red)'; el.textContent = 'Beide velden vereisen 4 cijfers.';
    return;
  }
  send({t:'pin_wijzig', oud:oud, nieuw:nieuw});
}
function renderPinRes(ok){
  var el = document.getElementById('pinWijzMelding');
  if (ok) {
    el.style.color = 'var(--green)'; el.textContent = 'Pincode gewijzigd.';
    document.getElementById('pinOud').value = ''; document.getElementById('pinNieuw').value = '';
  } else {
    el.style.color = 'var(--red)'; el.textContent = 'Wijzigen mislukt (huidige pincode onjuist?).';
  }
}

var GAST_DUUR_OPTIES = [
  {lbl:'ONBEPERKT', dagen:0}, {lbl:'1 DAG', dagen:1}, {lbl:'3 DAGEN', dagen:3},
  {lbl:'7 DAGEN', dagen:7}, {lbl:'30 DAGEN', dagen:30}
];
var GAST_NIVEAU_OPTIES = [NIVEAU_GAST, NIVEAU_LOGE, NIVEAU_DELER];
var gastDuurIdx = 0;
var gastNiveau = NIVEAU_GAST;
var gastBewerkIdx = -1;  // -1 = nieuwe code aanmaken, anders index in gastData die bewerkt wordt

function renderGastDuur(){
  document.getElementById('gastDuurKeuze').innerHTML = GAST_DUUR_OPTIES.map(function(o, i){
    return '<button class="mbtn' + (gastDuurIdx===i?' active':'') + '" onclick="gastDuurKiezen(' + i + ')">' + o.lbl + '</button>';
  }).join('');
}
function gastDuurKiezen(i){ gastDuurIdx = i; renderGastDuur(); }
function renderGastNiveau(){
  document.getElementById('gastNiveauKeuze').innerHTML = GAST_NIVEAU_OPTIES.map(function(n){
    return '<button class="mbtn' + (gastNiveau===n?' active':'') + '" onclick="gastNiveauKiezen(' + n + ')">' + NIVEAU_NAMEN[n] + '</button>';
  }).join('');
}
function gastNiveauKiezen(n){ gastNiveau = n; renderGastNiveau(); }
renderGastDuur();
renderGastNiveau();

function gastLaden(){ send({t:'gast_get'}); }
function renderGast(){
  var box = document.getElementById('gastLijst');
  if (!gastData.length){ box.innerHTML = '<div style="color:var(--text-dim);font-size:.85rem;">Nog geen gastcodes.</div>'; return; }
  box.innerHTML = gastData.map(function(g, i){
    return '<div class="filerow" onclick="gastBewerken(' + i + ')" style="cursor:pointer;">' +
           '<div class="naam">' + esc(g.code) + (g.naam ? (' — ' + esc(g.naam)) : '') + ' &middot; ' + esc(g.niveauNaam) + '</div>' +
           '<div class="grootte">' + esc(g.resterend) + '</div>' +
           (slotAantal || (slotToegangData && (slotToegangData.s || []).length) ? '<button class="del" style="background:var(--surface2);color:var(--cyan);margin-right:6px;" onclick="event.stopPropagation();slotNaarGebruiker(' + i + ')">SLOTEN</button>' : '') +
           '<button class="del" onclick="event.stopPropagation();gastVerwijderen(' + i + ')">WISSEN</button></div>';
  }).join('');
}
function gastFormReset(){
  gastBewerkIdx = -1;
  document.getElementById('gastNaam').value = '';
  document.getElementById('gastCode').value = '';
  gastDuurIdx = 0; gastNiveau = NIVEAU_GAST;
  renderGastDuur(); renderGastNiveau();
  document.getElementById('gastActieBtn').textContent = 'CODE AANMAKEN';
  document.getElementById('gastAnnuleerBtn').style.display = 'none';
  document.getElementById('gastMelding').textContent = '';
}
function gastBewerken(i){
  var g = gastData[i];
  if (!g) return;
  gastBewerkIdx = i;
  document.getElementById('gastNaam').value = g.naam || '';
  document.getElementById('gastCode').value = g.code || '';
  gastNiveau = g.niveau || NIVEAU_GAST;
  // De precieze resterende duur laat zich niet 1-op-1 terugvertalen naar een
  // van de vaste duur-knoppen — standaard op ONBEPERKT laten staan, tenzij de
  // code al verlopen/tijdelijk is; de gebruiker kiest bij bewerken gewoon
  // opnieuw een duur (telt vanaf nu, niet vanaf de oorspronkelijke aanmaak).
  gastDuurIdx = 0;
  renderGastDuur(); renderGastNiveau();
  document.getElementById('gastActieBtn').textContent = 'WIJZIGEN OPSLAAN';
  document.getElementById('gastAnnuleerBtn').style.display = '';
  var el = document.getElementById('gastMelding');
  el.style.color = ''; el.textContent = 'Code ' + g.code + ' bewerken — pas evt. de code zelf of de geldigheid aan (telt vanaf nu).';
}
function gastActie(){
  if (needAuth()) return;
  var naam = document.getElementById('gastNaam').value;
  var code = document.getElementById('gastCode').value.trim();
  if (code && (code.length !== 4 || !/^[0-9]{4}$/.test(code))) {
    var el = document.getElementById('gastMelding');
    el.style.color = 'var(--red)'; el.textContent = 'Code moet leeg zijn (automatisch) of precies 4 cijfers.';
    return;
  }
  var dagen = GAST_DUUR_OPTIES[gastDuurIdx].dagen;
  if (gastBewerkIdx < 0) send({t:'gast_toevoegen', naam:naam, code:code, dagen:dagen, niveau:gastNiveau});
  else send({t:'gast_bewerken', idx:gastBewerkIdx, naam:naam, code:code, dagen:dagen, niveau:gastNiveau});
}
function renderGastNieuw(msg){
  var el = document.getElementById('gastMelding');
  if (msg.ok) {
    el.style.color = 'var(--green)'; el.textContent = 'Nieuwe code: ' + msg.code + ' — geef door aan de gast.';
    gastFormReset();
    gastLaden();
  } else {
    var reden = msg.reden === 'tijd'  ? 'tijd nog onbekend, kies ONBEPERKT'
              : msg.reden === 'bezet' ? 'die code is al in gebruik'
              : msg.reden === 'vol'   ? 'maximum (20) bereikt' : 'onbekende fout';
    el.style.color = 'var(--red)'; el.textContent = 'Aanmaken mislukt (' + reden + ').';
  }
}
function renderGastBewerkt(msg){
  var el = document.getElementById('gastMelding');
  if (msg.ok) {
    el.style.color = 'var(--green)'; el.textContent = 'Gewijzigd.';
    gastFormReset();
    gastLaden();
  } else {
    var reden = msg.reden === 'tijd'  ? 'tijd nog onbekend, kies ONBEPERKT'
              : msg.reden === 'bezet' ? 'die code is al in gebruik' : 'onbekende fout';
    el.style.color = 'var(--red)'; el.textContent = 'Wijzigen mislukt (' + reden + ').';
  }
}
function gastVerwijderen(i){
  if (needAuth()) return;
  if (gastBewerkIdx === i) gastFormReset();
  send({t:'gast_verwijderen', idx:i});
}

// ─── INSTELLINGEN → VERBINDINGEN: Meldingen (CallMeBot Signal/WhatsApp) ────
// De lange Signal-/WhatsApp-code is vervelend intypen op het scherm van de
// boordcomputer — vanaf hier gewoon te plakken.
// ─── WEERGAVE & ENERGIE (instellingen_sync.h op het toestel) ─────────────────
// Altijd synchroon met de boordcomputer waarmee de webapp verbonden is; die geeft het via
// ESP-NOW door aan de andere boordcomputers (als daar WEERGAVE SYNCHROON aan staat).
var weergData = null;
function weergaveLaden(){ send({t:'weergave_get'}); }
function weergaveSet(veld, waarde){
  if (needAuth()) { renderWeergave(); return; }
  var o = {t:'weergave_set'}; o[veld] = waarde; send(o);
  var m = document.getElementById('weergMelding'); if (m) { m.style.color = 'var(--text-dim)'; m.textContent = 'Opgeslagen op de boordcomputer'; }
}
function _wKeuze(label, veld, opties, huidig){
  var h = '<label style="font-size:.72rem;color:var(--text-dim);display:block;margin:10px 0 4px;">' + label + '</label>';
  h += '<div style="display:grid;grid-template-columns:repeat(' + Math.min(opties.length, 4) + ',1fr);gap:6px;">';
  opties.forEach(function(o){
    h += '<button class="mbtn' + (o[0] === huidig ? ' active' : '') + '" style="padding:10px 4px;" onclick="weergaveSet(\'' + veld + '\',' + o[0] + ')">' + o[1] + '</button>';
  });
  return h + '</div>';
}
function _wVink(label, veld, aan){
  return '<label style="display:flex;align-items:center;gap:8px;margin:10px 0;"><input type="checkbox"' + (aan ? ' checked' : '') +
         ' onchange="weergaveSet(\'' + veld + '\', this.checked ? 1 : 0)"> ' + label + '</label>';
}
function _wSchuif(label, veld, w){
  return '<label style="font-size:.72rem;color:var(--text-dim);display:flex;justify-content:space-between;margin:10px 0 4px;"><span>' + label +
         '</span><b id="wv_' + veld + '" style="color:var(--text);">' + w + '%</b></label>' +
         '<input type="range" min="5" max="100" step="5" value="' + w + '" style="width:100%;" oninput="document.getElementById(\'wv_' + veld +
         '\').textContent=this.value+\'%\'" onchange="weergaveSet(\'' + veld + '\', parseInt(this.value,10))">';
}
function renderWeergave(){
  var d = weergData, el = document.getElementById('weergVelden'); if (!el || !d) return;
  var info = document.getElementById('weergSyncInfo');
  if (info) info.textContent = d.rol === 2
      ? (d.instSync ? 'Deze boordcomputer volgt de master: een wijziging hier geldt voor alle gekoppelde boordcomputers.' : 'WEERGAVE SYNCHROON staat uit op deze boordcomputer: wijzigingen gelden alleen hier.')
      : d.rol === 1 ? 'Wijzigingen gelden voor deze master en alle gekoppelde boordcomputers met WEERGAVE SYNCHROON aan.'
      : 'Wijzigingen gelden voor deze boordcomputer.';
  var h = '';
  h += _wKeuze('Lettertype', 'fnt', (d.fntNamen || []).map(function(n, i){ return [i, n]; }), d.fnt);
  h += _wKeuze('Kleurenschema', 'schema', (d.schemaNamen || []).map(function(n, i){ return [i, n]; }), d.schema);
  h += _wKeuze('Scherm dimmen na', 'timer', [[15,'15 s'],[30,'30 s'],[60,'1 min'],[120,'2 min'],[0,'NOOIT']], d.timer);
  h += _wVink('Helderheid automatisch (dag/nacht + varen)', 'heldAuto', d.heldAuto);
  h += _wSchuif('Overdag', 'heldDag', d.heldDag);
  h += _wSchuif('Nacht (haven / anker)', 'heldNa', d.heldNa);
  h += _wSchuif('Nacht (varend)', 'heldNv', d.heldNv);
  h += _wKeuze('Opstart vaarmodus', 'bootVm', [[0,'HAVEN'],[1,'ZEILEN'],[2,'MOTOR'],[3,'ANKER']], d.bootVm);
  h += _wVink('Ook automatisch wisselen (automodus)', 'bootAuto', d.bootAuto);
  h += _wVink('Opstarten in HAVEN/ANKER opent het HAVEN-dashboard', 'bootHaven', d.bootHaven);
  h += _wKeuze('Opstart verlichting', 'bootLt', [[0,'UIT'],[1,'AAN'],[2,'AUTO']], d.bootLt);
  h += _wVink('Vaarmodus + verlichting onthouden na herstart', 'onthoud', d.onthoud);
  h += _wKeuze('Slaap', 'slaapM', [[0,'GEEN'],[1,'LICHT']], d.slaapM);
  h += _wKeuze('Slaap na', 'slaapT', [[0,'NOOIT'],[30,'30 s'],[60,'1 min'],[300,'5 min'],[600,'10 min']], d.slaapT);
  h += _wKeuze('IO + netwerk interval', 'slaapI', [[10,'10 s'],[30,'30 s'],[60,'1 min'],[300,'5 min']], d.slaapI);
  h += _wVink('Automatisch verbinden met open netwerken', 'wifiOpen', d.wifiOpen);
  h += _wVink('Foutrapportage naar de ontwikkelaar', 'foutrap', d.foutrap);
  el.innerHTML = h;
}
function meldingLaden(){ send({t:'melding_get'}); }
var MEL_HARTSLAG_LBL = ['UIT', 'DAGELIJKS', 'WEKELIJKS'];
function renderMelHartslag(){
  if (!meldingData) return;
  document.getElementById('melHartslagKeuze').innerHTML = MEL_HARTSLAG_LBL.map(function(l, i){
    return '<button class="mbtn' + (meldingData.hartslag===i?' active':'') + '" onclick="melHartslagKiezen(' + i + ')">' + l + '</button>';
  }).join('');
}
function melHartslagKiezen(i){ meldingData.hartslag = i; renderMelHartslag(); }
function melVeldRij(label, id, waarde, numeriek){
  return '<label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">' + esc(label) + '</label>' +
         '<input id="' + id + '" type="' + (numeriek?'number':'text') +
         '" value="' + escAttr(waarde) + '" style="width:100%;background:var(--surface2);border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.9rem;padding:10px;margin-bottom:10px;">';
}
function renderMelding(){
  var d = meldingData;
  if (!d) return;
  var h = '';
  h += '<label style="display:flex;align-items:center;gap:8px;margin-bottom:10px;"><input type="checkbox" id="melAan"' + (d.aan?' checked':'') + '> Meldingen aan</label>';
  h += '<label style="display:flex;align-items:center;gap:8px;margin-bottom:10px;"><input type="checkbox" id="melBijOpstart"' + (d.bijOpstart?' checked':'') + '> Bericht bij opstart</label>';
  h += '<label style="font-size:.72rem;color:var(--text-dim);display:block;margin-bottom:4px;">Hartslag</label>';
  h += '<div class="grid3" id="melHartslagKeuze" style="margin-bottom:10px;"></div>';
  h += melVeldRij('Hartslag-uur (0-23)', 'melHartslagUur', d.hartslagUur, true);
  h += melVeldRij('Hartslag-dag (0=ma .. 6=zo, alleen wekelijks)', 'melHartslagDag', d.hartslagDag, true);
  h += melVeldRij('Eigenaar — Signal-code', 'melEigSignalKey', d.eigSignalKey, false);
  h += melVeldRij('Eigenaar — WhatsApp-code', 'melEigWhatsappKey', d.eigWhatsappKey, false);
  h += melVeldRij('Eigenaar — Signal alt.nr (optioneel)', 'melEigSignalTel', d.eigSignalTel, false);
  h += melVeldRij('Eigenaar — WhatsApp alt.nr (optioneel)', 'melEigWhatsappTel', d.eigWhatsappTel, false);
  for (var i = 0; i < 4; i++){
    var e = (d.extra && d.extra[i]) || {};
    h += '<h2 style="margin-top:16px;">Extra ontvanger ' + (i+1) + '</h2>';
    h += melVeldRij('Naam', 'mel' + i + 'naam', e.naam, false);
    h += melVeldRij('Telefoon', 'mel' + i + 'tel', e.tel, false);
    h += melVeldRij('Signal-code', 'mel' + i + 'sk', e.signalKey, false);
    h += melVeldRij('WhatsApp-code', 'mel' + i + 'wk', e.whatsappKey, false);
    h += melVeldRij('Signal alt.nr (optioneel)', 'mel' + i + 'st', e.signalTel, false);
    h += melVeldRij('WhatsApp alt.nr (optioneel)', 'mel' + i + 'wt', e.whatsappTel, false);
    h += '<div class="grid3" style="margin-bottom:10px;">' +
         '<label style="font-size:.78rem;"><input type="checkbox" id="mel' + i + 'c0"' + (e.cat&&e.cat[0]?' checked':'') + '> Status</label>' +
         '<label style="font-size:.78rem;"><input type="checkbox" id="mel' + i + 'c1"' + (e.cat&&e.cat[1]?' checked':'') + '> Alarm</label>' +
         '<label style="font-size:.78rem;"><input type="checkbox" id="mel' + i + 'c2"' + (e.cat&&e.cat[2]?' checked':'') + '> Eigenaar</label></div>';
  }
  document.getElementById('meldingVelden').innerHTML = h;
  renderMelHartslag();
}
function meldingOpslaan(){
  if (needAuth()) return;
  var obj = {t:'melding_set'};
  obj.aan = document.getElementById('melAan').checked ? 1 : 0;
  obj.bijOpstart = document.getElementById('melBijOpstart').checked ? 1 : 0;
  obj.hartslag = (meldingData && meldingData.hartslag) || 0;
  obj.hartslagUur = parseInt(document.getElementById('melHartslagUur').value, 10) || 0;
  obj.hartslagDag = parseInt(document.getElementById('melHartslagDag').value, 10) || 0;
  obj.eigSignalKey = document.getElementById('melEigSignalKey').value;
  obj.eigWhatsappKey = document.getElementById('melEigWhatsappKey').value;
  obj.eigSignalTel = document.getElementById('melEigSignalTel').value;
  obj.eigWhatsappTel = document.getElementById('melEigWhatsappTel').value;
  for (var i = 0; i < 4; i++){
    obj['e'+i+'naam'] = document.getElementById('mel'+i+'naam').value;
    obj['e'+i+'tel']  = document.getElementById('mel'+i+'tel').value;
    obj['e'+i+'sk']   = document.getElementById('mel'+i+'sk').value;
    obj['e'+i+'wk']   = document.getElementById('mel'+i+'wk').value;
    obj['e'+i+'st']   = document.getElementById('mel'+i+'st').value;
    obj['e'+i+'wt']   = document.getElementById('mel'+i+'wt').value;
    obj['e'+i+'c0']   = document.getElementById('mel'+i+'c0').checked ? 1 : 0;
    obj['e'+i+'c1']   = document.getElementById('mel'+i+'c1').checked ? 1 : 0;
    obj['e'+i+'c2']   = document.getElementById('mel'+i+'c2').checked ? 1 : 0;
  }
  send(obj);
  var el = document.getElementById('meldingMelding');
  el.style.color = 'var(--green)'; el.textContent = 'Opgeslagen.';
}
function meldingTest(){
  if (needAuth()) return;
  send({t:'melding_test'});
  var el = document.getElementById('meldingMelding');
  el.style.color = ''; el.textContent = 'Testbericht versturen…';
}

// Berichtlimiet (mac_record.h) — max. aantal berichten per MAC-adres,
// apart voor ingelogd/niet-ingelogd, plus een reset-periode. Zelfde
// get/render/opslaan-patroon als de meldingen-instellingen hierboven.
function berichtlimietLaden(){ send({t:'berichtlimiet_get'}); }
function renderBerichtlimiet(d){
  document.getElementById('blimIngelogd').value  = d.ingelogd;
  document.getElementById('blimGast').value      = d.gast;
  document.getElementById('blimResetUren').value = d.resetUren;
}
function berichtlimietOpslaan(){
  if (needAuth()) return;
  send({
    t: 'berichtlimiet_set',
    ingelogd:  document.getElementById('blimIngelogd').value,
    gast:      document.getElementById('blimGast').value,
    resetUren: document.getElementById('blimResetUren').value
  });
  var el = document.getElementById('blimMelding');
  el.style.color = 'var(--green)'; el.textContent = 'Opgeslagen.';
  setTimeout(function(){ if (el.textContent === 'Opgeslagen.') el.textContent = ''; }, 3000);
}

// ─── Bootkeuze (bkos.local) ─────────────────────────────────────────────────────────────────
// Alleen als de pagina van een boordcomputer zelf komt (http); in de app (https/Bluetooth) niet.
// Via bkos.local komt de gebruiker bij een willekeurige master uit; die kent de andere masters in
// het netwerk (mDNS) en laat kiezen. De pincode is per boot apart (andere host = andere opslag).
var botenData = null;
function botenSluit(){ document.getElementById('botenOverlay').style.display = 'none'; try{ sessionStorage.setItem('bkos_gekozen','1'); }catch(e){} }
function botenRol(m){ return m ? 'master' : 'slave'; }
function botenKies(auto){
  if (!botenData) return;
  var d = botenData, perBoot = d.via === 'boot';
  document.getElementById('botenTitel').textContent = perBoot ? 'Kies een computer' : 'Kies je boot';
  document.getElementById('botenUitleg').textContent = perBoot ? ('Boordcomputers van ' + d.eigen + ' in dit netwerk.') : 'Boordcomputers in dit netwerk.';
  function label(boot, comp){ return perBoot ? (comp || boot) : (comp && comp !== boot ? boot + ' \u00b7 ' + comp : boot); }
  var h = '<button class="boot hier" onclick="botenSluit()"><span class="ico">&#9875;</span>' + esc(label(d.eigen, d.comp)) + '<small>verbonden &middot; ' + botenRol(d.master) + ' &middot; WiFi</small></button>';
  (d.boten || []).forEach(function(b){
    h += '<button class="boot" onclick="botenGa(\'' + esc(b.ip) + '\')"><span class="ico">&#9875;</span>' + esc(label(b.naam, b.comp)) + '<small>' + botenRol(b.master) + ' &middot; ' + esc(b.ip) + '</small></button>';
  });
  document.getElementById('botenLijst').innerHTML = h;
  document.getElementById('botenSluit').style.display = auto ? 'none' : '';
  document.getElementById('botenOverlay').style.display = 'flex';
}
function botenGa(ip){ location.href = 'http://' + ip + '/?k=1'; }
function botenRender(autoOpen){
  if (!botenData) return;
  var bar = document.getElementById('botenBalk');
  bar.style.display = 'flex';
  document.getElementById('botenNaam').textContent = botenData.eigen;
  var meer = (botenData.boten || []).length > 0;
  var btn = document.getElementById('botenBtn');
  btn.style.display = meer ? '' : 'none';
  btn.innerHTML = (botenData.via === 'boot' ? 'ANDERE COMPUTER' : 'ANDERE BOOT') + ' &#9662;';
  var gekozen = false; try{ gekozen = !!sessionStorage.getItem('bkos_gekozen'); }catch(e){}
  // Automatisch kiezen alleen via bkos.local of <scheepsnaam>.local; wie het IP-adres intypt wil al hierheen.
  if (!(autoOpen && meer && !gekozen && botenData.via !== 'ip')) return;
  // Eén boot met precies één master: geen keuze nodig, meteen naar die master. Het keuzescherm
  // alleen bij meerdere boten in het netwerk (bkos.local) of meerdere masters op één boot.
  var d = botenData, eigenBid = d.bid || '', alle = [{bid: eigenBid, master: d.master, ip: ''}];
  (d.boten || []).forEach(function(b){ alle.push({bid: b.bid || '', master: b.master, ip: b.ip}); });
  var boten = {}; alle.forEach(function(c){ boten[c.bid] = 1; });
  if (Object.keys(boten).length === 1) {
    var masters = alle.filter(function(c){ return c.master; });
    if (masters.length === 1) {
      try{ sessionStorage.setItem('bkos_gekozen','1'); }catch(e){}
      if (masters[0].ip) botenGa(masters[0].ip);   // anders zijn we al op de master
      return;
    }
    if (masters.length === 0) return;   // alleen slaves: blijf hier
  }
  botenKies(true);
}
function botenLaad(eerste){
  fetch('/boten').then(function(r){ return r.json(); }).then(function(d){ botenData = d; botenRender(eerste); }).catch(function(){});
}
if (location.protocol === 'http:' && !window.BKOS_TRANSPORT) {
  if (/[?&]k=1/.test(location.search)) { try{ sessionStorage.setItem('bkos_gekozen','1'); history.replaceState(null,'',location.pathname); }catch(e){} }
  botenLaad(true);
  setInterval(function(){ botenLaad(false); }, 30000);
}

// Zwarte lijst / geblokkeerde apparaten (eigenaar): foute pincodes, zie pin_bewaking.h
function blokLaden(){ send({t:'blok_get'}); send({t:'online_get'}); }
var onlineAan = 0;
function onlineZet(){ send({t:'online_zet', aan:(onlineAan ? 0 : 1)}); }
function renderOnline(d){
  onlineAan = d.aan ? 1 : 0;
  var st = document.getElementById('onlineStatus'); if (!st) return;
  var ok = d.st === 'VERBONDEN';
  st.innerHTML = 'Status: <b style="color:' + (ok ? 'var(--green)' : (d.aan ? 'var(--amber)' : 'var(--text-dim)')) + '">' + esc(d.st || '') + '</b>'
               + (d.leden ? ' &middot; ' + d.leden + ' account(s) gekoppeld' : '');
  document.getElementById('onlineAanBtn').textContent = 'ONLINE TOEGANG: ' + (d.aan ? 'AAN' : 'UIT');
  var kb = document.getElementById('onlineKoppelBtn'); kb.disabled = !ok; kb.style.opacity = ok ? 1 : .45;
  var c = document.getElementById('onlineCode');
  if (d.code) {
    c.style.display = 'block';
    document.getElementById('onlineCodeTxt').textContent = d.code;
    document.getElementById('onlineCodeLink').href = 'https://brennyc86.github.io/bkos/?code=' + encodeURIComponent(d.code);
    document.getElementById('onlineCodeGeldig').textContent = 'Nog ' + Math.max(1, Math.ceil((d.s || 0) / 60)) + ' min geldig. Je kunt de code ook zelf invullen in de app.';
  } else c.style.display = 'none';
}
function renderBlokLijst(d){
  var el = document.getElementById('blokLijst'); if (!el) return;
  var items = d.items || [];
  if (!items.length){ el.innerHTML = '<p style="font-size:.78rem;color:var(--text-dim);">Geen geblokkeerde apparaten.</p>'; return; }
  var h = '';
  items.forEach(function(it){
    var st = it.zwart ? '<b style="color:var(--red)">ZWARTE LIJST</b>' : (it.wacht ? 'wacht nog ' + Math.ceil(it.wacht/60) + ' min' : 'tellend');
    h += '<div style="display:flex;gap:8px;align-items:center;padding:6px 0;border-bottom:1px solid var(--surface3);font-size:.8rem;">'
       + '<span style="flex:1">' + esc(it.id) + '<br><small style="color:var(--text-dim)">' + it.f + ' foute pogingen &middot; ' + st + '</small></span>'
       + '<button class="mbtn" style="width:auto;padding:6px 10px;" onclick="blokWis(' + it.i + ')">VRIJGEVEN</button></div>';
  });
  el.innerHTML = h;
}
function blokWis(i){ if (needAuth()) return; send({t:'blok_wis', i:i}); }
function blokWisAlles(){ if (needAuth()) return; send({t:'blok_wis', alles:1}); }


// ─── BKOS-weergave ───────────────────────────────────────────────────────────
// Het scherm van de boordcomputer, pixel voor pixel: de canvas wordt getekend door BKS (webapp_scherm.js),
// een port van de teken-code in de firmware (zelfde 800x480 raster, font, iconen en live palet).
// HOME en HAVEN zijn volledig nagebouwd; de overige schermen tonen de echte statusbalk en navigatiebalk
// met de gewone inhoud ertussen. SYNCHROON: webapp en boordcomputer staan altijd op hetzelfde scherm
// (wissel je op de een, dan volgt de ander). ASYNCHROON: elk apparaat kiest zelf. Schermen waar je geen
// toegang toe hebt (zie min-niveau, gelijk aan _scherm_min_niveau() in bkos_client.ino) worden geblurd met
// een melding getoond; de server dwingt de toegang sowieso zelf af.
var BK_SCHERMEN = {
  0:  {n:'PANEEL',    tab:'boot',         min:NIVEAU_GAST},   // vaarpaneel
  20: {n:'PANEEL',    tab:'huis',         min:NIVEAU_GAST},   // huispaneel (was "HAVEN")
  15: {n:'VAARPANEEL-KNOPPEN', tab:'boot', min:NIVEAU_GAST},
  24: {n:'HUISPANEEL-KNOPPEN', tab:'huis', min:NIVEAU_GAST},
  1:  {n:'IO',        tab:'io',           min:NIVEAU_EIGENAAR},
  2:  {n:'METEO',     tab:'onbekend',     min:NIVEAU_GAST},
  3:  {n:'CONFIG',    tab:'instellingen', min:NIVEAU_EIGENAAR},
  21: {n:'BESTANDEN', tab:'fotos',        min:NIVEAU_EIGENAAR},
  28: {n:'LOGBOEK',   tab:'logboek',      min:NIVEAU_EIGENAAR},
  11: {n:'VICTRON',   tab:'onbekend',     min:NIVEAU_GAST},
  5:  {n:'INFO',      tab:'info',         min:NIVEAU_GEEN},
  16: {n:'BERICHT',   tab:'info',         min:NIVEAU_GEEN}
};
var CFG_IDS = ['boot','weergave','verbindingen','toegang','fotos','backup'];   // = CFG_CATS / tegels op de boordcomputer
var BK_NAAM = {4:'WIFI',6:'UPDATE',7:'IO CFG',8:'APPS',11:'VICTRON',12:'NETWERK',13:'BRUG',14:'MELDINGEN',16:'BERICHT',17:'TIJD',18:'LAMPEN',19:'KLEUR',22:'GASTEN',23:'APPSTORE',25:'POST'};
function _bkLs(k,d){ try{ var v=localStorage.getItem(k); return v===null?d:v; }catch(e){ return d; } }
function _bkLsSet(k,v){ try{ localStorage.setItem(k,v); }catch(e){} }
// Alleen nog de BKOS-weergave (0.2.261231.2): de klassieke webapp is weg. Zolang /bkos_scherm.js niet binnen is
// toont de pagina de gewone inhoud als noodweergave (met de knop om het laden opnieuw te proberen).
var bkosAan = typeof BKS !== 'undefined';
var bkosSync = _bkLs('bkos_sync','1') !== '0';
var bkosScherm = 5, bkosBoardScherm = -1, bkosTekenOpen = false, bkosGeland = false;
// Eenmalig na het inloggen: naar het scherm van de boordcomputer. BERICHT is voor wie niet ingelogd is → dan het paneel.
function bkosLand(){
  if (!bkosAan || typeof BKS === 'undefined' || bkosBoardScherm < 0) return;
  bkosGeland = true;
  var s = bkosBoardScherm;
  if (s === 16) s = (stateData && stateData.h) ? 20 : 0;
  if (s === 6) { BKS.S.cfgSectie = 'backup'; s = 3; }
  if (s === 21) { BKS.S.cfgSectie = 'fotos'; s = 3; }
  bkosToon(s);
}
function bkosInfoVoor(s){
  var d = BK_SCHERMEN[s];
  if (d) return d;
  return {n: BK_NAAM[s] || ('SCHERM ' + s), tab:'onbekend', min:NIVEAU_EIGENAAR};
}
// De canvas hertekenen (hooguit 1x per beeld, ook als er veel berichten achter elkaar komen)
function bkosTeken(){
  if (!bkosAan || typeof BKS === 'undefined' || bkosTekenOpen) return;
  bkosTekenOpen = true;
  requestAnimationFrame(function(){
    bkosTekenOpen = false;
    BKS.S.appTegels = bkosAppTegels();
    BKS.teken(bkosScherm, bkosInfoVoor(bkosScherm).n);
  });
}
// In de app (BKOS Brug): extra tegels onder CONFIG (tandwiel) — eigen foto en de boordcomputer verlaten
function bkosAppTegels(){
  if (!window.BKOS_UI) return [];
  var t = [{id:'foto', t:'EIGEN FOTO', s:'Achtergrond van het huispaneel in deze app'}];
  if (window.BKOS_FOTO && localStorage.getItem('bkos_app_foto')) t.push({id:'fotoWeg', t:'STANDAARDFOTO', s:'Eigen foto weghalen'});
  t.push({id:'verlaten', t:'VERLATEN', s:'Terug naar het kiezen van een boordcomputer'});
  return t;
}
// Staand of liggend: volgt het venster (computer: venster smaller maken; telefoon/tablet: draaien)
function bkosRichting(){
  if (typeof BKS === 'undefined' || !BKS.zetStaand) return;
  var st = window.innerHeight > window.innerWidth;
  // Staand: 320 breed en zo hoog als de ruimte toelaat (480..720), dan blijft er geen zwarte band onder het scherm
  var vol = document.body.classList.contains('volscherm'), top = vol ? 0 : (parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--bkTop')) || 0);
  var bw = window.innerWidth - (vol ? 0 : 16), bh = window.innerHeight - top - (vol ? 0 : 20);
  BKS.zetStaand(st, bw > 0 ? 320 * bh / bw : 480);
  if (bkosAan) bkosToon(bkosScherm);
}
window.addEventListener('resize', function(){ clearTimeout(bkosRichting._t); bkosRichting._t = setTimeout(bkosRichting, 120); });
window.addEventListener('orientationchange', function(){ setTimeout(bkosRichting, 200); });
function bkosToon(s){
  if (s !== 3) BKS.S.cfgSectie = null;   // CONFIG verlaten: volgende keer weer bij de categorieën
  bkosScherm = s;
  var d = bkosInfoVoor(s), wrap = document.querySelector('.wrap');
  var volledig = BKS.volledig(s);
  wrap.classList.toggle('bkVolledig', volledig);
  if (!volledig) {
    if (s === 3 && BKS.S.cfgSectie) {
      if (BKS.S.cfgSectie === 'fotos') setTab('fotos');
      else { setTab('instellingen'); setSubTab(BKS.S.cfgSectie); }
    } else setTab(d.tab);
    if (d.tab === 'onbekend') document.getElementById('bkOnbekendKop').textContent = d.n;
    if (s === 15) { var el = document.getElementById('paneelSection'); if (el && el.scrollIntoView) el.scrollIntoView(); }
  }
  if (s === 5) send({t:'info_scherm'});
  if (s === 16) berLaden();
  if (s === 2) { send({t:'meteo_scherm'}); if (BKS.meteoTabNu() === 3 && niveau >= NIVEAU_GAST) send({t:'meteo_stroom', a:'?'}); }
  if (s === 11 && niveau >= NIVEAU_GAST) send({t:'victron_vraag'});
  if (s === 28 && niveau >= NIVEAU_EIGENAAR) lbVraag();
  // Nog geen (of even geen) verbinding: dat is geen kwestie van toegang — zeg dan "verbinden" (via internet
  // kan een herverbinding even duren, en de inlog komt pas na de begingegevens binnen).
  var dmin = (s === 3 && !BKS.S.cfgSectie && window.BKOS_UI) ? NIVEAU_GAST : d.min;
  var geen = !connected || niveau < dmin;
  wrap.classList.toggle('geblurd', geen);
  if (geen && !connected) {
    document.getElementById('bkToegKop').textContent = 'Verbinden\u2026';
    document.getElementById('bkToegTekst').textContent = 'De verbinding met de boordcomputer wordt opgebouwd. Even geduld.';
    document.getElementById('bkToegKnop').style.display = 'none';
  } else if (geen && viaInternet() && !unlocked) {
    // BKOS Brug: je bent met je Google-account aangemeld; een pincode bestaat hier niet. Zolang de
    // boordcomputer de verbinding nog niet heeft bevestigd (bv. net herstart) is het wachten, geen inloggen.
    document.getElementById('bkToegKop').textContent = 'Aanmelden\u2026';
    document.getElementById('bkToegTekst').textContent = 'Je bent aangemeld met je Google-account. Wachten tot de boordcomputer de verbinding bevestigt (na een herstart kan dat even duren); dit gaat vanzelf.';
    document.getElementById('bkToegKnop').style.display = 'none';
  } else if (geen) {
    var metPin = unlocked && niveau >= NIVEAU_GAST;   // ingelogd, maar deze pincode geeft geen toegang
    document.getElementById('bkToegKop').textContent = metPin ? 'Geen toegang met deze pincode' : 'Geen toegang tot ' + d.n;
    document.getElementById('bkToegTekst').textContent = metPin
      ? 'Je bent ingelogd als ' + (NIVEAU_NAMEN[niveau] || 'gast') + '. ' + d.n + ' is alleen voor de eigenaar. Log in met een andere pincode om dit scherm te zien.'
      : d.min >= NIVEAU_EIGENAAR
        ? 'Dit scherm is alleen voor de eigenaar. Log in met de eigenaarspincode om het te bekijken.'
        : 'Log in met een pincode om dit scherm te bekijken.';
    document.getElementById('bkToegKnop').textContent = metPin ? 'ANDERE PINCODE' : 'INLOGGEN';
    document.getElementById('bkToegKnop').style.display = '';
  }
  // Schermen die (nog) niet in de webapp bestaan: duidelijke melding i.p.v. een lege of halve weergave
  var komt = false, niet = !volledig && d.tab === 'onbekend';
  wrap.classList.toggle('nietWeb', !geen && niet);
  if (!geen && niet) {
    document.getElementById('bkNietKop').textContent = d.n;
    document.getElementById('bkNietTekst').textContent = komt
      ? 'Dit scherm wordt nog gemaakt voor de webapp. Bekijk het voorlopig op de boordcomputer zelf.'
      : 'Dit scherm is niet gemaakt voor de webapp en kan alleen op de boordcomputer zelf worden weergegeven.';
  }
  bkosWebStaat();
  bkosTeken();
}
// Gebruiker kiest een scherm in de app (navigatiebalk of knop op de canvas)
function bkosGa(s){
  bkosToon(s);
  var d = bkosInfoVoor(s);
  if (bkosSyncEff() && niveau >= d.min) send({t:'set_scherm', s:s});
}
// Synchroon werkt alleen als je ingelogd bent; daarvoor kiest de webapp altijd zelf zijn scherm
setInterval(function(){ if (bkosAan && bkosScherm === 2) send({t:'meteo_scherm'}); }, 60000);
setInterval(function(){ if (bkosAan && bkosScherm === 5 && niveau >= NIVEAU_EIGENAAR) send({t:'info_scherm'}); }, 10000);   // INFO → SYSTEEM: chiptemperatuur live
setInterval(function(){ if (bkosAan && bkosScherm === 11 && niveau >= NIVEAU_GAST) send({t:'victron_vraag'}); }, 5000);   // VICTRON: verse meetwaarden
function bkosSyncEff(){ return bkosSync && unlocked && niveau >= NIVEAU_GAST; }
// Verbindings-/inlogstatus en de sync-keuze doorgeven aan de canvas (slotje + sync-icoon in de statusbalk)
function bkosWebStaat(){
  if (typeof BKS === 'undefined') return;
  var d = (typeof bkosInfoVoor === 'function' && typeof bkosScherm !== 'undefined') ? bkosInfoVoor(bkosScherm) : {min: 0};
  BKS.S.web = {ing: !!unlocked, verb: !!connected, sync: !!bkosSync, geel: !!unlocked && niveau < d.min, vol: volschermActief()};
  if (bkosAan) bkosTeken();
}
// Aanrakingen op de canvas: schermwissel of een commando naar de boordcomputer
function bkosActie(a){
  if (a.vraag) { send(a.vraag); return; }   // gegevens opvragen voor een canvas-scherm (meteo_dag, meteo_getij)
  if (a.slot) { if (BKS.S.web && BKS.S.web.geel) openPin(); else lockClick(); return; }
  if (a.slotTik) { huisSlotTik(a.slotTik.k, a.slotTik.nr, 1); return; }   // slotknop op het nagebouwde scherm
  if (a.slotLang) { slotOpen(); return; }
  if (a.sync) { bkosSyncWissel(); return; }
  if (a.volscherm) { volschermWissel(); return; }
  if (a.meteoTabSync != null) {
    if (bkosSyncEff()) { var _sm = {t:'set_meteo', m:a.meteoTabSync}; if (a.d != null) { _sm.d = a.d; _sm.o = a.o; } send(_sm); }
    return;
  }
  if (a.vicTabSync != null) { if (bkosSyncEff()) send({t:'set_vic', v:a.vicTabSync}); return; }
  if (a.app) {   // tegels van de app zelf (CONFIG in BKOS Brug)
    if (a.app === 'verlaten' && window.BKOS_UI) BKOS_UI.terug();
    else if (a.app === 'foto' && window.BKOS_UI) BKOS_UI.foto();
    else if (a.app === 'fotoWeg' && window.BKOS_UI) BKOS_UI.fotoWeg();
    return;
  }
  if (a.cfgSectie != null) {   // CONFIG-onderdeel openen/sluiten — synchroon: de boordcomputer opent hetzelfde onderdeel
    BKS.S.cfgSectie = a.cfgSectie || null; bkosToon(3);
    if (bkosSyncEff() && niveau >= NIVEAU_EIGENAAR) send({t:'set_cfg', c: CFG_IDS.indexOf(a.cfgSectie) + 1});
    return;
  }
  if (a.bericht != null) { berKies(a.bericht); return; }
  if (a.nood != null) { noodKies(a.nood); return; }
  if (a.logboek) { lbOpen(); return; }
  if (a.gaNaar != null) { bkosGa(a.gaNaar); return; }
  if (a.lampKleur) { lampKleurKies(a.lampKleur.nr, a.lampKleur.naam); return; }
  if (a.stuur) { if (needAuth()) return; send(a.stuur); }
}
function bkosAchtergrond(){}
// Firmware-update starten op de boordcomputer (vanuit BACKUP & UPDATES)
function otaWebStart(){
  if (needAuth()) return;
  if (niveau < NIVEAU_EIGENAAR) { document.getElementById('otaWebMelding').textContent = 'Alleen de eigenaar kan een update starten.'; return; }
  if (!confirm('Firmware nu bijwerken? De boordcomputer downloadt de nieuwste versie en herstart.')) return;
  document.getElementById('otaWebMelding').textContent = 'Opdracht verstuurd...';
  send({t:'ota_start'});
}

// ─── Schermvullend ───────────────────────────────────────────────────────────
// Via de knop (Fullscreen-API), via F11 (browser-volledig scherm: geen API-event, dus herkend aan de
// venstergrootte) of als app vanaf het beginscherm (display-mode). Alle drie krijgen dezelfde weergave.
function volschermActief(){
  if (document.fullscreenElement || document.webkitFullscreenElement) return true;
  if (window.matchMedia && (matchMedia('(display-mode: fullscreen)').matches || matchMedia('(display-mode: standalone)').matches)) return true;
  return window.innerHeight >= screen.height - 1 && window.innerWidth >= screen.width - 1;   // F11
}
function volschermPas(){
  document.body.classList.toggle('volscherm', volschermActief());
  bkosMaat(); bkosWebStaat();
}
function volToast(t, ms){
  var el = document.getElementById('volToast'); el.textContent = t; el.style.display = 'block';
  el.onclick = function(){ el.style.display = 'none'; };   // tik = sluiten (lange uitleg op de iPhone)
  clearTimeout(volToast._t); volToast._t = setTimeout(function(){ el.style.display = 'none'; }, ms || 5000);
}
function volschermWissel(){
  var d = document, el = d.documentElement;
  if (d.fullscreenElement || d.webkitFullscreenElement) { (d.exitFullscreen || d.webkitExitFullscreen).call(d); return; }
  if (volschermActief()) { volToast('Schermvullend via de browser: verlaat het met F11 (of Esc).'); return; }
  var req = el.requestFullscreen || el.webkitRequestFullscreen;
  if (!req) {
    // iPhone: Apple staat schermvullend alleen toe voor video (daarom kan YouTube het wel), in ELKE browser —
    // ook Chrome draait op iOS op Apple's WebKit. Een webpagina kan het alleen als app vanaf het beginscherm.
    var ua = navigator.userAgent || '';
    if (/CriOS/.test(ua)) volToast('Op een iPhone laat Apple een webpagina niet schermvullend gaan, ook niet in Chrome (alleen video, zoals bij YouTube). Wel zo: tik in Chrome op het deel-icoon (vierkant met pijl, rechts in de adresbalk) \u2192 "Zet op beginscherm" en open BKOS daarna vanaf je beginscherm: dan zonder adresbalk, schermvullend.', 15000);
    else if (/iPhone|iPod/.test(ua)) volToast('Op een iPhone laat Apple een webpagina niet schermvullend gaan (alleen video). Wel zo: tik op de deel-knop (vierkant met pijl) \u2192 "Zet op beginscherm" en open BKOS daarna vanaf je beginscherm: dan zonder adresbalk, schermvullend.', 15000);
    else volToast('Deze browser kan niet schermvullend vanuit de pagina. Zet BKOS op je beginscherm en open het vanaf daar.');
    return;
  }
  try { var p = req.call(el, {navigationUI: 'hide'}); if (p && p.catch) p.catch(function(){ volToast('Schermvullend werd geweigerd door de browser.'); }); } catch(e){}
}
document.addEventListener('fullscreenchange', volschermPas);
document.addEventListener('webkitfullscreenchange', volschermPas);
window.addEventListener('resize', volschermPas);

// ─── BERICHT-scherm in de BKOS-weergave ──────────────────────────────────────
// Gewoon bericht: eerst naam + telefoon (verplicht, de eigenaar moet je kunnen terugbellen), dan versturen.
// Noodbericht: gaat METEEN weg (met je naam/telefoon als die al bekend zijn); daarna vragen we ze
// alsnog en sturen ze na (/bericht/nood/afzender).
var berModus = null, berIdx = -1, berNoodVerstuurd = null;
function berLaden(){
  Promise.all([
    fetch('/bericht/lijst').then(function(r){ return r.json(); }),
    fetch('/bericht/nood/lijst').then(function(r){ return r.json(); })
  ]).then(function(res){
    BKS.zet({t:'ber', presets: res[0].presets || [], aan: res[0].aan !== false, nood: res[1].presets || [], anker: !!res[1].anker});
    bkosTeken();
  }).catch(function(){});
}
function berFlits(txt, kl){
  BKS.S.berFlits = {txt: txt, kl: kl, tot: Date.now() + 2500};
  bkosTeken(); setTimeout(bkosTeken, 2600);
}
function berAfz(){ return {naam: localStorage.getItem(BERICHT_NAAM_KEY) || '', tel: localStorage.getItem(BERICHT_TEL_KEY) || ''}; }
function berOpen(modus, kop, tekst, knop){
  berModus = modus;
  var a = berAfz();
  document.getElementById('berNaam').value = a.naam;
  document.getElementById('berTel').value = a.tel;
  if (!a.naam || !a.tel) {
    fetch('/bericht/afzender').then(function(r){ return r.json(); }).then(function(d){
      var n = document.getElementById('berNaam'), t = document.getElementById('berTel');
      if (!n.value && d.naam) n.value = d.naam;
      if (!t.value && d.tel) t.value = d.tel;
    }).catch(function(){});
  }
  var k = document.getElementById('berKop'); k.textContent = kop; k.className = modus === 'nood' ? 'nood' : '';
  document.getElementById('berTekst').textContent = tekst;
  document.getElementById('berOk').textContent = knop;
  document.getElementById('berAnnuleer').textContent = modus === 'nood' ? 'SLUITEN' : 'ANNULEER';
  document.getElementById('berErr').textContent = '';
  document.getElementById('berOverlay').classList.remove('hidden');
  setTimeout(function(){ document.getElementById(a.naam ? 'berTel' : 'berNaam').focus(); }, 50);
}
function berSluit(){ document.getElementById('berOverlay').classList.add('hidden'); berModus = null; }
function berKies(i){
  var b = BKS.S.ber || {}, t = (b.presets || [])[i] || '';
  berIdx = i;
  berOpen('preset', 'Bericht: \u201c' + t + '\u201d', 'Laat even weten wie je bent: de eigenaar ziet je naam en telefoonnummer, zodat hij contact met je kan opnemen.', 'VERSTUUR');
}
function noodKies(idx){
  var a = berAfz(), fd = new URLSearchParams();
  fd.set('idx', idx); fd.set('naam', a.naam); fd.set('tel', a.tel);
  fetch('/bericht/nood/verzend', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){
      if (!d.ok) { berFlits(d.reden === 'modus' ? 'Dit noodbericht kan alleen in ankermodus' : 'Versturen mislukt', 'fout'); return; }
      berFlits('Noodbericht verstuurd', 'nood');
      berIdx = idx; berNoodVerstuurd = a;
      berOpen('nood', 'Noodbericht is verstuurd',
        a.naam ? 'De eigenaar heeft je bericht ontvangen, met deze gegevens. Klopt er iets niet? Pas het aan en stuur het na.'
               : 'De eigenaar heeft je bericht al ontvangen. Laat nu weten wie je bent, dan sturen we dat na zodat hij je kan bellen.',
        'STUUR NA');
    })
    .catch(function(){ berFlits('Versturen mislukt', 'fout'); });
}
function berVerstuur(){
  var naam = document.getElementById('berNaam').value.trim(), tel = document.getElementById('berTel').value.trim();
  if (!naam || !tel) { document.getElementById('berErr').textContent = 'Vul je naam en telefoonnummer in.'; return; }
  localStorage.setItem(BERICHT_NAAM_KEY, naam); localStorage.setItem(BERICHT_TEL_KEY, tel);
  var fd = new URLSearchParams(); fd.set('idx', berIdx); fd.set('naam', naam); fd.set('tel', tel);
  if (berModus === 'nood') {
    // Al met precies deze gegevens verstuurd: niets na te sturen
    if (berNoodVerstuurd && berNoodVerstuurd.naam === naam && berNoodVerstuurd.tel === tel) { berSluit(); return; }
    fetch('/bericht/nood/afzender', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
      .then(function(r){ return r.json(); })
      .then(function(d){
        if (d.ok) { berSluit(); berFlits('Je gegevens zijn nagestuurd', 'ok'); }
        else document.getElementById('berErr').textContent = d.reden === 'verlopen' ? 'Nasturen kan niet meer (te lang geleden).' : 'Nasturen mislukt.';
      })
      .catch(function(){ document.getElementById('berErr').textContent = 'Nasturen mislukt.'; });
    return;
  }
  fd.set('pin', localStorage.getItem(PIN_KEY) || '');
  fetch('/bericht/verzend', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:fd.toString()})
    .then(function(r){ return r.json(); })
    .then(function(d){
      if (d.ok) { berSluit(); berFlits('Verstuurd naar eigenaar', 'ok'); return; }
      document.getElementById('berErr').textContent = d.reden === 'limiet'
        ? 'Je hebt al veel berichten gestuurd. Probeer het over ' + _berichtLeesbareTijd(d.wachtSec || 0) + ' opnieuw.'
        : d.reden === 'afzender' ? 'Vul je naam en telefoonnummer in.' : 'Versturen mislukt.';
    })
    .catch(function(){ document.getElementById('berErr').textContent = 'Versturen mislukt.'; });
}
// Hoogte boven het scherm meten (header + bootbalk), zodat het scherm precies in het venster past
function bkosMaat(){
  var h = document.querySelector('header').offsetHeight + document.getElementById('botenBalk').offsetHeight;
  document.documentElement.style.setProperty('--bkTop', h + 'px');
}
window.addEventListener('resize', bkosMaat);
if (window.ResizeObserver) { var _bkRo = new ResizeObserver(bkosMaat); _bkRo.observe(document.querySelector('header')); _bkRo.observe(document.getElementById('botenBalk')); }   // (oude weergave tekende de pagina-achtergrond zelf; de canvas heeft zijn eigen foto)
function bkosPas(){
  document.body.classList.toggle('bkos', bkosAan);
  document.getElementById('weergBtn').classList.toggle('aan', bkosAan);
  bkosWebStaat();
  bkosMaat();
  if (!bkosAan) { var w = document.querySelector('.wrap'); w.classList.remove('geblurd'); w.classList.remove('bkVolledig'); w.classList.remove('staand'); setTab(actieveTab === 'onbekend' ? 'info' : actieveTab); }
}
function bkosWissel(){
  if (typeof BKS === 'undefined') { bkosScriptLaden(true); return; }   // alleen nog: laden opnieuw proberen
  if (bkosAan) return;
  bkosAan = true; bkosPas();
  bkosToon(bkosSyncEff() && bkosBoardScherm >= 0 ? bkosBoardScherm : bkosScherm);
}
function bkosSyncWissel(){
  bkosSync = !bkosSync; _bkLsSet('bkos_sync', bkosSync ? '1' : '0'); bkosPas();
  if (bkosSyncEff() && bkosBoardScherm >= 0) bkosToon(bkosBoardScherm);   // de boordcomputer leidt
}
// De BKOS-weergave (/bkos_scherm.js) is groot; komt hij niet (heel) aan, dan opnieuw proberen i.p.v. de weergave
// stil te laten verdwijnen. Zolang hij ontbreekt staat de schuifknop half doorzichtig; erop tikken probeert het opnieuw.
var _bkLaadPog = 0;
function bkosInit(){
  BKS.init(document.getElementById('bkosCv'), {actie: bkosActie, opnieuw: bkosTeken,
    formaat: function(st, w, h){ var wr = document.querySelector('.wrap'); wr.classList.toggle('staand', st); wr.style.setProperty('--bkH', h || 480); bkosMaat(); },
    lettertype: function(nr){
    // letterdata van een lettertype (gekozen of basis)
    // binaire letterdata (/bkos_font.bin, ±35 KB); onvolledig of mislukt → na 4 s opnieuw
    fetch('/bkos_font.bin?f=' + nr + '&t=' + Date.now(), {cache: 'no-store'})
      .then(function(r){ if (!r.ok) throw r.status; return r.arrayBuffer(); })
      .then(function(buf){ if (!BKS.laadBin(nr, buf)) throw 'onvolledig'; })
      .catch(function(){ setTimeout(function(){ BKS.fontOpnieuw(nr); }, 4000); });
  }});
  document.getElementById('weergBtn').classList.remove('laden');
  if (window._agWacht) { window._agWacht = null; achtergrondToepassen(); }   // eigen webapp-foto's waren er al vóór de canvas
  bkosRichting();
}
function bkosScriptLaden(enAanzetten){
  if (typeof BKS !== 'undefined') return;
  document.getElementById('weergBtn').classList.add('laden');
  var sc = document.createElement('script');
  sc.src = '/bkos_scherm.js?p=' + (++_bkLaadPog) + '_' + Date.now();
  sc.onload = function(){
    if (typeof BKS === 'undefined') return;
    bkosInit();
    bkosAan = true;
    bkosPas(); if (bkosAan) bkosToon(bkosSyncEff() && bkosBoardScherm >= 0 ? bkosBoardScherm : bkosScherm);
  };
  sc.onerror = function(){ if (_bkLaadPog < 4) setTimeout(function(){ bkosScriptLaden(enAanzetten); }, 3000); };
  document.body.appendChild(sc);
}
if (typeof BKS !== 'undefined') bkosInit();
else bkosScriptLaden(false);
bkosPas();
volschermPas();
if (bkosAan) bkosToon(5);

achtergrondToepassen();
taalToepassen();  // roept ladenPubliek()/ladenBericht()/laadNood() ook meteen aan
connect();

// Sommige mobiele browsers scrollen bij het openen vanzelf naar het eerste
// tekstveld (hier: de naam-invoer bij "Berichten") zodra de dynamisch
// opgebouwde inhoud hierboven de pagina langer maakt dan het scherm — met als
// gevolg dat de taalvlaggetjes en het pincode-slotje bovenaan niet meer in
// beeld staan. Forceer daarom de bovenkant, ná de layout (dubbele
// requestAnimationFrame: één om de browser zijn eigen scrollgedrag te laten
// uitvoeren, één om daar hierna overheen te gaan).
requestAnimationFrame(function(){ requestAnimationFrame(function(){ window.scrollTo(0, 0); }); });
</script>
</body>
</html>
)HTMLPAGE";
