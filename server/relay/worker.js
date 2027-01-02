// bkos-relay — bediening van een BKOS-boordcomputer via internet (docs/BKOS_APP_ONTWERP.md, fase 3)
//
// Boordcomputer:  GET  /apparaat/verbind  (WebSocket; headers x-boot-id, x-boot-geheim, x-boot-naam).
//                 Onbekend id = eerste keer: wordt meteen aangemeld (alleen één TLS-verbinding op de S3).
//                 (POST /apparaat/registreer en /apparaat/koppelcode bestaan ook, voor tests.)
// App (Google):   POST /koppel   {code}      (Authorization: Bearer <Firebase-ID-token>)
//                 GET  /boten                 → [{id, naam, online, niveau}]
//                 GET  /verbind?boot=<id>&token=<ID-token>   (WebSocket)
//                 GET  /spraakinstelling?boot=<id>            → {aan, sleutel (bool), gemaakt, gebruikt}
//                 POST /spraakinstelling {boot, aan?, nieuw?, intrekken?}   (alleen eigenaar; nieuw → sleutel één keer)
// Spraak (Siri/Google, fase 1 smarthome):
//                 GET|POST /spraak?zin=<gesproken zin>   (Authorization: Bearer <spraaksleutel>, of &k=<sleutel>)
//                 of POST JSON {"zin": "..."} / platte tekst; c= (fase 1) werkt ook. → text/plain om uit te spreken.
//                 De relay begrijpt de zin niet zelf: de boordcomputer ontleedt hem en beslist (smarthome_zin.h).
// Slot (gebruiker met zijn pincode van 4 cijfers, zonder Google-account; firmware 0.2.261230.10+):
//                 GET  /slot?boot=<id>                     → gastenpagina (HTML)
//                 POST /slot {boot, pin, nr, actie}        nr = deur (0 = alle in de zones van de code); actie 'o' open,
//                                                          'd' dicht, 'q' opvragen → JSON van de boot
//                 De pincode gaat alleen in de POST-body (nooit in de URL/logs). De boordcomputer controleert hem
//                 en remt zelf; de relay remt daarnaast per IP en per boot.
//
// Tekstframes boordcomputer ↔ relay (plat, zodat de S3 geen JSON-in-JSON hoeft te maken):
//   relay → boot:  o<c>|<niveau>|<naam>   nieuwe app-klant c        d<c>  klant weg
//                  m<c>|<bericht>          bericht van klant c       k<code>|<seconden>|<leden>  koppelcode
//                  s<n>|<zin>              spraakopdracht n (gesproken zin, max 120 tekens, zonder |)
//                  l<n>|<pin>|<nr>|<actie> slotopdracht n
//   boot → relay:  m<c>|<bericht>          aan klant c (0 = iedereen)   k  vraag koppelcode   ping → pong
//                  s<n>|<code>|<tekst>     antwoord op spraakopdracht n (de boordcomputer beslist zelf)
//                  l<n>|<code>|<json>      antwoord op slotopdracht n
// App ↔ relay: precies de berichten van de lokale webapp, plus {"t":"relay","status":"online|offline"}.

const FIREBASE_PROJECT = 'brennycc86-apps';
const CODE_TEKENS = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';   // geen 0/O/1/I
const CODE_MS = 10 * 60 * 1000;
const SPRAAK_MAX_TEKENS = 120;     // langer dan een gesproken opdracht hoeft niet
const SPRAAK_WACHT_MS = 8000;      // zo lang wachten op het antwoord van de boordcomputer
const SPRAAK_PER_MIN = 20;         // max opdrachten per boot per minuut
const SLOT_PER_MIN_BOOT = 30;      // max slotopdrachten per boot per minuut
const SLOT_PER_MIN_IP = 8;         // max slotopdrachten per IP per minuut (raden afremmen; de boot remt ook zelf)
const SLOT_WACHT_MS = 8000;
const APPARAAT_STIL_MS = 100000;   // boordcomputer zo lang zonder ping = verbinding dood (firmware pingt elke 20-30 s)
const CONTROLE_MS = 60000;         // zo vaak controleren (alarm) of de boordcomputer nog leeft

// Gastenpagina voor /slot (zonder externe bestanden; de code blijft alleen in sessionStorage van deze tab).
const SLOT_PAGINA = `<!doctype html><html lang="nl"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BKOS slot</title><style>
body{margin:0;font-family:system-ui,sans-serif;background:#0b1a2b;color:#e6f0fa;display:flex;justify-content:center}
main{width:100%;max-width:420px;padding:18px}h1{font-size:20px;color:#3cc8f0}
input{width:100%;box-sizing:border-box;font-size:28px;letter-spacing:8px;text-align:center;padding:10px;border-radius:10px;border:1px solid #2a4560;background:#10263c;color:#fff}
button{font-size:17px;padding:12px;border:0;border-radius:10px;background:#1d3b58;color:#fff;cursor:pointer}
.rij{display:flex;align-items:center;gap:10px;background:#10263c;border-radius:12px;padding:12px;margin:10px 0}
.rij b{flex:1}.dicht{color:#3cdc78}.open{color:#ffb400}.w{color:#ff4a5a}#m{min-height:22px;margin:10px 0}
.g{display:flex;gap:8px;margin-top:10px}.g button{flex:1}</style></head><body><main>
<h1>&#128274; Slot</h1><div id="in"><p>Vul je pincode in (4 cijfers).</p>
<input id="pin" inputmode="numeric" maxlength="4" autocomplete="off"><div class="g"><button onclick="vraag('q',0)">OK</button></div></div>
<div id="m"></div><div id="lijst"></div><div class="g" id="alle" hidden><button onclick="vraag('d',0)">ALLES DICHT</button><button onclick="vraag('o',0)">ALLES OPEN</button></div>
<p style="font-size:12px;opacity:.6">Na een paar foute pincodes moet je even wachten.</p></main><script>
const boot=new URLSearchParams(location.search).get('boot')||'';const $=i=>document.getElementById(i);
$('pin').value=sessionStorage.getItem('slotpin')||'';
async function vraag(a,nr){const pin=$('pin').value.trim();$('m').textContent='Bezig...';
 try{const r=await fetch(location.pathname,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({boot,pin,nr,actie:a})});
 const j=await r.json();toon(j);}catch(e){$('m').textContent='Geen verbinding.';}}
function toon(j){if(j.t==='slot_code_fout'){sessionStorage.removeItem('slotpin');$('lijst').innerHTML='';$('alle').hidden=true;$('in').hidden=false;
 $('m').textContent=j.sec?('Even wachten: nog '+Math.ceil(j.sec/60)+' min.'):'Pincode klopt niet.';return;}
 if(j.t==='slot_fout'){$('m').textContent=j.m;return;}
 sessionStorage.setItem('slotpin',$('pin').value.trim());$('in').hidden=true;$('m').textContent=(j.wie?j.wie+': ':'')+(j.oms||'');
 let h='';for(const s of j.s){const k=s.w?'w':(s.d?'dicht':'open');
  h+='<div class="rij"><b>'+esc(s.naam)+(s.zn?'<br><small style="opacity:.6">'+esc(s.zn)+'</small>':'')+'</b><span class="'+k+'">'+(s.w?'LET OP':(s.d?'DICHT':'OPEN'))+'</span>';
  if(s.d&&s.om)h+='<button onclick="vraag(\\'o\\','+s.nr+')">OPEN</button>';if(!s.d&&s.dm)h+='<button onclick="vraag(\\'d\\','+s.nr+')">DICHT</button>';h+='</div>';}
 $('lijst').innerHTML=h||'<p>Geen sloten voor deze pincode.</p>';$('alle').hidden=j.s.length<2;}
function esc(t){return String(t).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));}
if(!boot)$('m').textContent='Deze link is niet compleet (boot ontbreekt).';else if($('pin').value)vraag('q',0);
</script></body></html>`;

const CORS = {
  'Access-Control-Allow-Origin': '*',
  'Access-Control-Allow-Methods': 'GET, POST, OPTIONS',
  'Access-Control-Allow-Headers': 'Authorization, Content-Type',
};
const tekst = (t, status = 200) => new Response(t, { status, headers: { 'Content-Type': 'text/plain; charset=utf-8', ...CORS } });
const json = (o, status = 200) => new Response(JSON.stringify(o), { status, headers: { 'Content-Type': 'application/json', ...CORS } });
const hex = (buf) => [...new Uint8Array(buf)].map(b => b.toString(16).padStart(2, '0')).join('');
const sha256 = async (t) => hex(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(t)));

// ─── Google/Firebase-ID-token controleren (RS256) ───────────────────────────────
let _jwk = null, _jwkTot = 0;
async function sleutels() {
  if (_jwk && Date.now() < _jwkTot) return _jwk;
  const r = await fetch('https://www.googleapis.com/service_accounts/v1/jwk/securetoken@system.gserviceaccount.com');
  const d = await r.json();
  const m = /max-age=(\d+)/.exec(r.headers.get('cache-control') || '');
  _jwk = d.keys; _jwkTot = Date.now() + (m ? +m[1] * 1000 : 3600000);
  return _jwk;
}
const b64url = (s) => Uint8Array.from(atob(s.replace(/-/g, '+').replace(/_/g, '/') + '==='.slice((s.length + 3) % 4)), c => c.charCodeAt(0));
let laatsteReden = '';
async function gebruiker(token) {
  laatsteReden = '';
  const weg = (r) => { laatsteReden = r; return null; };
  if (!token) return weg('geen token');
  const delen = token.split('.');
  if (delen.length !== 3) return weg('token heeft ' + delen.length + ' delen');
  let kop, inh;
  try { kop = JSON.parse(new TextDecoder().decode(b64url(delen[0]))); inh = JSON.parse(new TextDecoder().decode(b64url(delen[1]))); }
  catch (e) { return weg('token onleesbaar: ' + e.message); }
  if (kop.alg !== 'RS256') return weg('alg ' + kop.alg);
  let jwk = (await sleutels()).find(k => k.kid === kop.kid);
  if (!jwk) { _jwkTot = 0; jwk = (await sleutels()).find(k => k.kid === kop.kid); }   // sleutelwissel bij Google
  if (!jwk) return weg('onbekende sleutel ' + kop.kid);
  const sleutel = await crypto.subtle.importKey('jwk', jwk, { name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256' }, false, ['verify']);
  const ok = await crypto.subtle.verify('RSASSA-PKCS1-v1_5', sleutel, b64url(delen[2]), new TextEncoder().encode(delen[0] + '.' + delen[1]));
  const nu = Date.now() / 1000;
  if (!ok) return weg('handtekening ongeldig');
  if (inh.aud !== FIREBASE_PROJECT) return weg('aud ' + inh.aud);
  if (inh.iss !== 'https://securetoken.google.com/' + FIREBASE_PROJECT) return weg('iss ' + inh.iss);
  if (!(inh.exp > nu)) return weg('verlopen sinds ' + Math.round(nu - inh.exp) + ' s');
  if (!(inh.iat <= nu + 300)) return weg('iat in de toekomst');
  if (!inh.sub) return weg('geen sub');
  return { uid: inh.sub, email: inh.email || '', naam: inh.name || inh.email || '' };
}
async function logFout(env, pad, reden, info) {
  try { await env.DB.prepare('INSERT INTO fouten (t, pad, reden, info) VALUES (?,?,?,?)').bind(Date.now(), pad, String(reden).slice(0, 200), String(info || '').slice(0, 200)).run(); } catch {}
}
const bearer = (req) => (req.headers.get('Authorization') || '').replace(/^Bearer\s+/i, '');

async function apparaat(req, env, aanmelden = false) {
  const id = (req.headers.get('x-boot-id') || '').toLowerCase(), geheim = req.headers.get('x-boot-geheim') || '';
  if (!/^[0-9a-f]{32}$/.test(id) || geheim.length < 32) return null;
  const naam = decodeURIComponent(req.headers.get('x-boot-naam') || '').slice(0, 40);
  const h = await sha256(geheim);
  const rij = await env.DB.prepare('SELECT geheim_hash, naam FROM boten WHERE id = ?').bind(id).first();
  if (!rij) {
    if (!aanmelden) return null;
    await env.DB.prepare('INSERT INTO boten (id, geheim_hash, naam, aangemaakt) VALUES (?,?,?,?)').bind(id, h, naam, Date.now()).run();
    return { id, naam };
  }
  if (rij.geheim_hash !== h) return null;
  if (naam && naam !== rij.naam) await env.DB.prepare('UPDATE boten SET naam = ? WHERE id = ?').bind(naam, id).run();
  return { id, naam: naam || rij.naam };
}
async function nieuweCode(env, boot) {
  await env.DB.prepare('DELETE FROM codes WHERE boot = ? OR tot < ?').bind(boot, Date.now()).run();
  const r = crypto.getRandomValues(new Uint8Array(6));
  const code = [...r].map(x => CODE_TEKENS[x % CODE_TEKENS.length]).join('');
  await env.DB.prepare('INSERT INTO codes (code, boot, tot) VALUES (?,?,?)').bind(code, boot, Date.now() + CODE_MS).run();
  const n = await env.DB.prepare('SELECT COUNT(*) AS n FROM leden WHERE boot = ?').bind(boot).first();
  return { code, geldig_s: CODE_MS / 1000, leden: n ? n.n : 0 };
}

export default {
  async fetch(req, env) {
    const url = new URL(req.url), pad = url.pathname;
    if (req.method === 'OPTIONS') return new Response(null, { headers: CORS });

    // ── Boordcomputer ──
    if (pad === '/apparaat/registreer' && req.method === 'POST') {
      const b = await req.json().catch(() => ({}));
      const id = String(b.id || '').toLowerCase(), geheim = String(b.geheim || ''), naam = String(b.naam || '').slice(0, 40);
      if (!/^[0-9a-f]{32}$/.test(id) || geheim.length < 32) return json({ ok: false, fout: 'ongeldig' }, 400);
      const h = await sha256(geheim);
      const rij = await env.DB.prepare('SELECT geheim_hash FROM boten WHERE id = ?').bind(id).first();
      if (rij && rij.geheim_hash !== h) return json({ ok: false, fout: 'bestaat' }, 403);
      if (!rij) await env.DB.prepare('INSERT INTO boten (id, geheim_hash, naam, aangemaakt) VALUES (?,?,?,?)').bind(id, h, naam, Date.now()).run();
      else if (naam) await env.DB.prepare('UPDATE boten SET naam = ? WHERE id = ?').bind(naam, id).run();
      return json({ ok: true });
    }
    if (pad === '/apparaat/koppelcode' && req.method === 'POST') {
      const a = await apparaat(req, env);
      if (!a) return json({ ok: false, fout: 'onbekend' }, 403);
      return json({ ok: true, ...(await nieuweCode(env, a.id)) });
    }
    if (pad === '/apparaat/verbind') {
      if (req.headers.get('Upgrade') !== 'websocket') return json({ fout: 'websocket verwacht' }, 426);
      const a = await apparaat(req, env, true);
      if (!a) return new Response('onbekend', { status: 403 });
      const stub = env.BOOT.get(env.BOOT.idFromName(a.id));
      const h = new Headers(req.headers); h.set('x-rol', 'apparaat'); h.set('x-boot', a.id);
      return stub.fetch(new Request(req.url, { headers: h }));
    }

    // ── App (Google) ──
    if (pad === '/koppel' && req.method === 'POST') {
      const g = await gebruiker(bearer(req));
      if (!g) { await logFout(env, '/koppel', laatsteReden); return json({ ok: false, fout: 'niet ingelogd (' + laatsteReden + ')' }, 401); }
      const uur = Date.now() - 3600000;
      await env.DB.prepare('DELETE FROM pogingen WHERE t < ?').bind(uur).run();
      const p = await env.DB.prepare('SELECT COUNT(*) AS n FROM pogingen WHERE uid = ?').bind(g.uid).first();
      if (p && p.n >= 10) return json({ ok: false, fout: 'te veel foute codes, probeer het over een uur opnieuw' }, 429);
      const b = await req.json().catch(() => ({}));
      const code = String(b.code || '').toUpperCase().replace(/[^A-Z0-9]/g, '');
      const rij = await env.DB.prepare('SELECT boot FROM codes WHERE code = ? AND tot > ?').bind(code, Date.now()).first();
      if (!rij) {
        // Al gekoppeld aan een boot en code verlopen (bv. de QR-code nog eens gescand): geen fout, gewoon doorgaan
        await env.DB.prepare('INSERT INTO pogingen (uid, t) VALUES (?,?)').bind(g.uid, Date.now()).run();   // alleen foute codes tellen
        return json({ ok: false, fout: 'code onbekend of verlopen' }, 404);
      }
      await env.DB.prepare('DELETE FROM codes WHERE code = ?').bind(code).run();
      // Eerste koppeling = eigenaar. Later toegevoegde accounts (zelfde boot, nieuwe code) ook eigenaar:
      // alleen wie fysiek aan boord de code op het scherm ziet, kan koppelen.
      await env.DB.prepare('INSERT OR REPLACE INTO leden (boot, uid, email, niveau, sinds) VALUES (?,?,?,?,?)')
        .bind(rij.boot, g.uid, g.email, 'eigenaar', Date.now()).run();
      const boot = await env.DB.prepare('SELECT id, naam, online FROM boten WHERE id = ?').bind(rij.boot).first();
      return json({ ok: true, boot });
    }
    if (pad === '/boten') {
      const g = await gebruiker(bearer(req));
      if (!g) { await logFout(env, '/boten', laatsteReden); return json({ ok: false, fout: 'niet ingelogd (' + laatsteReden + ')' }, 401); }
      const r = await env.DB.prepare('SELECT b.id, b.naam, b.online, b.gezien, l.niveau FROM leden l JOIN boten b ON b.id = l.boot WHERE l.uid = ? ORDER BY b.naam')
        .bind(g.uid).all();
      // spraak: deze relay kent /spraakinstelling (de app toont de link 'spraakbediening' pas dan)
      return json({ ok: true, gebruiker: { email: g.email, naam: g.naam }, boten: r.results || [], spraak: true });
    }
    if (pad === '/ontkoppel' && req.method === 'POST') {
      const g = await gebruiker(bearer(req));
      if (!g) return json({ ok: false, fout: 'niet ingelogd' }, 401);
      const b = await req.json().catch(() => ({}));
      await env.DB.prepare('DELETE FROM leden WHERE boot = ? AND uid = ?').bind(String(b.boot || ''), g.uid).run();
      return json({ ok: true });
    }
    if (pad === '/check') {   // app: vóór de WebSocket controleren, met een leesbare reden
      const g = await gebruiker(bearer(req));
      if (!g) { await logFout(env, '/check', laatsteReden); return json({ ok: false, fout: 'niet ingelogd (' + laatsteReden + ')' }, 401); }
      const boot = String(url.searchParams.get('boot') || '').toLowerCase();
      const lid = await env.DB.prepare('SELECT niveau FROM leden WHERE boot = ? AND uid = ?').bind(boot, g.uid).first();
      if (!lid) { await logFout(env, '/check', 'geen lid', g.email + ' ' + boot); return json({ ok: false, fout: 'dit Google-account (' + g.email + ') is niet aan deze boot gekoppeld' }, 403); }
      const b = await env.DB.prepare('SELECT online FROM boten WHERE id = ?').bind(boot).first();
      return json({ ok: true, niveau: lid.niveau, online: b ? b.online : 0 });
    }
    if (pad === '/verbind') {
      if ((req.headers.get('Upgrade') || '').toLowerCase() !== 'websocket') { await logFout(env, '/verbind', 'geen upgrade', req.headers.get('Upgrade')); return json({ fout: 'websocket verwacht' }, 426); }
      const g = await gebruiker(url.searchParams.get('token'));
      if (!g) { await logFout(env, '/verbind', laatsteReden, (url.searchParams.get('token') || '').length + ' tekens'); return new Response('niet ingelogd', { status: 401 }); }
      const boot = String(url.searchParams.get('boot') || '').toLowerCase();
      const lid = await env.DB.prepare('SELECT niveau FROM leden WHERE boot = ? AND uid = ?').bind(boot, g.uid).first();
      if (!lid) { await logFout(env, '/verbind', 'geen lid', g.email + ' ' + boot); return new Response('geen toegang', { status: 403 }); }
      const stub = env.BOOT.get(env.BOOT.idFromName(boot));
      const h = new Headers(req.headers);
      h.set('x-rol', 'app'); h.set('x-boot', boot); h.set('x-niveau', lid.niveau); h.set('x-naam', encodeURIComponent(g.naam));
      return stub.fetch(new Request(req.url, { headers: h }));
    }
    // ── Spraakbediening (smarthome fase 1) ──
    if (pad === '/spraakinstelling') {   // app: aan/uit + sleutel per boot, alleen voor de eigenaar
      const g = await gebruiker(bearer(req));
      if (!g) { await logFout(env, pad, laatsteReden); return json({ ok: false, fout: 'niet ingelogd (' + laatsteReden + ')' }, 401); }
      const b = req.method === 'POST' ? await req.json().catch(() => ({})) : {};
      const boot = String(b.boot || url.searchParams.get('boot') || '').toLowerCase();
      const lid = await env.DB.prepare('SELECT niveau FROM leden WHERE boot = ? AND uid = ?').bind(boot, g.uid).first();
      if (!lid || lid.niveau !== 'eigenaar') { await logFout(env, pad, 'geen eigenaar', g.email + ' ' + boot); return json({ ok: false, fout: 'alleen de eigenaar van de boot' }, 403); }
      let rij = await env.DB.prepare('SELECT aan, sleutel_hash, gemaakt, gebruikt FROM spraak WHERE boot = ?').bind(boot).first();
      let nieuweSleutel = '';
      if (req.method === 'POST') {
        if (!rij) { await env.DB.prepare('INSERT INTO spraak (boot, aan, sleutel_hash, gemaakt, gebruikt) VALUES (?,0,NULL,0,0)').bind(boot).run(); rij = { aan: 0, sleutel_hash: null, gemaakt: 0, gebruikt: 0 }; }
        if (b.intrekken) {
          await env.DB.prepare('UPDATE spraak SET sleutel_hash = NULL, gemaakt = 0 WHERE boot = ?').bind(boot).run();
          rij.sleutel_hash = null; rij.gemaakt = 0;
        }
        if (b.nieuw) {   // oude sleutel werkt meteen niet meer
          nieuweSleutel = 'bks_' + hex(crypto.getRandomValues(new Uint8Array(20)));
          rij.gemaakt = Date.now();
          await env.DB.prepare('UPDATE spraak SET sleutel_hash = ?, gemaakt = ? WHERE boot = ?').bind(await sha256(nieuweSleutel), rij.gemaakt, boot).run();
          rij.sleutel_hash = 'x';
        }
        if (b.aan !== undefined) {
          rij.aan = b.aan ? 1 : 0;
          await env.DB.prepare('UPDATE spraak SET aan = ? WHERE boot = ?').bind(rij.aan, boot).run();
        }
      }
      const uit = { ok: true, aan: rij ? rij.aan : 0, sleutel: !!(rij && rij.sleutel_hash), gemaakt: rij ? rij.gemaakt : 0, gebruikt: rij ? rij.gebruikt : 0 };
      if (nieuweSleutel) uit.nieuwe_sleutel = nieuweSleutel;   // alleen nu zichtbaar, daarna alleen nog de hash
      return json(uit);
    }
    if (pad === '/spraak') {   // Siri "URL-inhoud ophalen" / later Google Home
      const k = bearer(req) || url.searchParams.get('k') || '';
      if (!/^bks_[0-9a-f]{40}$/.test(k)) { await logFout(env, pad, 'sleutel ongeldig'); return tekst('Sleutel klopt niet.', 401); }
      const rij = await env.DB.prepare('SELECT boot, aan FROM spraak WHERE sleutel_hash = ?').bind(await sha256(k)).first();
      if (!rij) { await logFout(env, pad, 'sleutel onbekend'); return tekst('Sleutel klopt niet.', 401); }
      if (!rij.aan) return tekst('Spraakbediening staat uit in BKOS Online connect.', 403);
      let zin = url.searchParams.get('zin') || url.searchParams.get('c') || '';
      if (!zin && req.method === 'POST') {   // Opdrachten-app: JSON {"zin": ...}, formulier of platte tekst
        const ct = req.headers.get('content-type') || '', body = await req.text().catch(() => '');
        if (ct.includes('json')) { try { zin = String(JSON.parse(body).zin || ''); } catch {} }
        else if (ct.includes('form')) zin = new URLSearchParams(body).get('zin') || '';
        else zin = body;
      }
      zin = String(zin).replace(/[|\u0000-\u001f\u007f]+/g, ' ').replace(/\s+/g, ' ').trim().slice(0, SPRAAK_MAX_TEKENS);
      if (!zin) return tekst('Ik hoorde geen opdracht.', 400);
      const c = zin;
      await env.DB.prepare('UPDATE spraak SET gebruikt = ? WHERE boot = ?').bind(Date.now(), rij.boot).run();
      const stub = env.BOOT.get(env.BOOT.idFromName(rij.boot));
      const h = new Headers(); h.set('x-rol', 'spraak'); h.set('x-boot', rij.boot); h.set('x-opdracht', encodeURIComponent(c));   // headers alleen ASCII
      return stub.fetch(new Request(req.url, { headers: h }));
    }
    if (pad === '/slot') {   // gebruiker met zijn pincode (geen Google-account nodig)
      if (req.method !== 'POST') return new Response(SLOT_PAGINA, { headers: { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store', ...CORS } });
      let b = {};
      try { b = await req.json(); } catch { return json({ t: 'slot_fout', m: 'Ongeldig verzoek.' }, 400); }
      const id = String(b.boot || '').toLowerCase(), pin = String(b.pin || ''), nr = Math.max(0, Math.min(32, parseInt(b.nr, 10) || 0));   // deur-id (0.2.261230.2: tot 24 deuren)
      const actie = ['o', 'd'].includes(b.actie) ? b.actie : 'q';
      if (!/^[0-9a-f]{32}$/.test(id)) return json({ t: 'slot_fout', m: 'Onbekende boot.' }, 400);
      if (!/^[0-9]{4}$/.test(pin)) return json({ t: 'slot_code_fout', sec: 0 }, 403);
      const rij = await env.DB.prepare('SELECT id FROM boten WHERE id = ?').bind(id).first();
      if (!rij) return json({ t: 'slot_fout', m: 'Onbekende boot.' }, 404);
      const stub = env.BOOT.get(env.BOOT.idFromName(id));
      const h = new Headers(); h.set('x-rol', 'slot'); h.set('x-boot', id);
      h.set('x-slot', pin + '|' + nr + '|' + actie); h.set('x-ip', req.headers.get('cf-connecting-ip') || '?');
      return stub.fetch(new Request(req.url, { headers: h }));
    }
    if (pad === '/') return json({ ok: true, dienst: 'bkos-relay' });
    return json({ ok: false, fout: 'onbekend pad' }, 404);
  },
};

// ─── Eén Durable Object per boot: geeft berichten door ──────────────────────────
export class Boot {
  constructor(state, env) {
    this.state = state; this.env = env;
    // "ping" van de boordcomputer beantwoorden zonder het object wakker te maken (gratis, houdt NAT open)
    state.setWebSocketAutoResponse(new WebSocketRequestResponsePair('ping', 'pong'));
  }
  // Welke verbinding van de boordcomputer is echt in leven? (Tijdkompas-taak 7mvg1ydc1n5y, 1 jan 2027)
  // Na een herstart aan boord (stroom, waakhond) of een haperend netwerk blijft de OUDE verbinding hier soms
  // minutenlang bestaan: de boordcomputer heeft hem nooit netjes gesloten en TCP merkt dat pas veel later.
  // Vroeger nam apparaatWs() gewoon de eerste uit de lijst = die oude, dode verbinding. Gevolg: de app kreeg
  // "online", maar zijn aanmelding (o) en opdrachten (m) gingen de leegte in; pas als Cloudflare de oude
  // verbinding eindelijk opruimde lukte het "ineens". Nu: alleen open verbindingen die recent pingden
  // (de firmware pingt elke 20-30 s; het automatische pong-antwoord legt het tijdstip vast) en daarvan de nieuwste.
  levend(ws) {
    if (ws.readyState !== undefined && ws.readyState !== 1) return false;   // 2 = sluiten, 3 = dicht
    if (typeof this.state.getWebSocketAutoResponseTimestamp !== 'function') return true;   // kan niet meten: niet gokken
    const at = ws.deserializeAttachment() || {};
    let t = at.sinds || 0;
    try {
      const p = this.state.getWebSocketAutoResponseTimestamp(ws);
      if (p && p.getTime() > t) t = p.getTime();
    } catch {}
    if (at.laatst && at.laatst > t) t = at.laatst;
    return !t || Date.now() - t < APPARAAT_STIL_MS;   // onbekend (verbinding van vóór deze versie) = in twijfel levend
  }
  apparaatWs() {
    let beste = null, bt = -1;
    for (const w of this.state.getWebSockets('apparaat')) {
      if (!this.levend(w)) {   // dood: opruimen (doet er niet toe als dat zelf blijft hangen, hij telt niet meer mee)
        if (w.readyState === undefined || w.readyState === 1) { try { w.close(4001, 'stil'); } catch {} }
        continue;
      }
      const s = (w.deserializeAttachment() || {}).sinds || 0;
      if (s >= bt) { beste = w; bt = s; }   // de nieuwste wint
    }
    return beste;
  }
  apps() { return this.state.getWebSockets('app'); }
  // Naar de boordcomputer sturen; lukt dat niet (verbinding net dicht) dan false i.p.v. een fout die de hele
  // aanvraag laat mislukken (vroeger: een app die net op dat moment verbond kreeg een kapotte WebSocket).
  naarApparaat(ap, m) { if (!ap) return false; try { ap.send(m); return true; } catch { return false; } }

  // Elke minuut zolang de boordcomputer verbonden is: is hij nog in leven? Zo niet, dan offline melden
  // (anders bleef hij in /boten "online" staan tot TCP het merkte, soms vele minuten).
  async alarm() {
    if (this.apparaatWs()) { await this.state.storage.setAlarm(Date.now() + CONTROLE_MS); return; }
    const boot = await this.state.storage.get('boot');
    if (boot) await this.env.DB.prepare('UPDATE boten SET online = 0, gezien = ? WHERE id = ? AND online = 1').bind(Date.now(), boot).run();
    for (const a of this.apps()) { try { a.send(JSON.stringify({ t: 'relay', status: 'offline' })); } catch {} }
  }

  async fetch(req) {
    const rol = req.headers.get('x-rol'), boot = req.headers.get('x-boot');
    if (rol === 'spraak') return this.spraak(decodeURIComponent(req.headers.get('x-opdracht') || ''));
    if (rol === 'slot') return this.slot(req.headers.get('x-slot') || '', req.headers.get('x-ip') || '?');
    const [klant, server] = Object.values(new WebSocketPair());
    if (rol === 'apparaat') {
      for (const oud of this.state.getWebSockets('apparaat')) { try { oud.close(4000, 'vervangen'); } catch {} }
      this.state.acceptWebSocket(server, ['apparaat']);
      server.serializeAttachment({ boot, sinds: Date.now() });   // sinds: de nieuwste verbinding wint (apparaatWs)
      await this.env.DB.prepare('UPDATE boten SET online = 1, gezien = ? WHERE id = ?').bind(Date.now(), boot).run();
      try { await this.state.storage.put('boot', boot); await this.state.storage.setAlarm(Date.now() + CONTROLE_MS); } catch {}
      // Apps die al wachtten opnieuw aanmelden bij de boordcomputer
      for (const a of this.apps()) {
        const at = a.deserializeAttachment();
        server.send('o' + at.c + '|' + at.niveau + '|' + at.naam);
        try { a.send(JSON.stringify({ t: 'relay', status: 'online' })); } catch {}
      }
    } else {
      const c = ((await this.state.storage.get('teller')) || 0) % 250 + 1;
      await this.state.storage.put('teller', c);
      const at = { c, boot, niveau: req.headers.get('x-niveau') || 'gast', naam: decodeURIComponent(req.headers.get('x-naam') || '') };
      this.state.acceptWebSocket(server, ['app']);
      server.serializeAttachment(at);
      const ap = this.apparaatWs();
      const aan = this.naarApparaat(ap, 'o' + c + '|' + at.niveau + '|' + at.naam);
      server.send(JSON.stringify({ t: 'relay', status: aan ? 'online' : 'offline' }));
    }
    return new Response(null, { status: 101, webSocket: klant });
  }

  // Spraakopdracht doorgeven en op het antwoord van de boordcomputer wachten (die beslist zelf).
  async spraak(opdracht) {
    const nu = Date.now();
    this.spraakTijden = (this.spraakTijden || []).filter(t => nu - t < 60000);
    if (this.spraakTijden.length >= SPRAAK_PER_MIN) return tekst('Te veel opdrachten, wacht even.', 429);
    this.spraakTijden.push(nu);
    const ap = this.apparaatWs();
    if (!ap) return tekst('De boot is nu niet online.', 503);
    this.spraakNr = ((this.spraakNr || 0) % 9999) + 1;
    const nr = this.spraakNr;
    this.spraakWacht = this.spraakWacht || new Map();
    const antwoord = new Promise(klaar => {
      this.spraakWacht.set(nr, klaar);
      setTimeout(() => { if (this.spraakWacht.delete(nr)) klaar(null); }, SPRAAK_WACHT_MS);
    });
    try { ap.send('s' + nr + '|' + opdracht); } catch { this.spraakWacht.delete(nr); return tekst('De boot is nu niet online.', 503); }
    const a = await antwoord;
    if (!a) return tekst('De boot antwoordt niet. Staat SMARTHOME aan en is de software bijgewerkt?', 504);
    return tekst(a.tekst || 'Klaar.', a.code >= 200 && a.code < 600 ? a.code : 502);
  }

  // Slotopdracht van een gast doorgeven; de boordcomputer controleert de code en beslist.
  async slot(opdracht, ip) {
    const nu = Date.now();
    this.slotTijden = (this.slotTijden || []).filter(t => nu - t < 60000);
    this.slotIp = this.slotIp || new Map();
    const perIp = (this.slotIp.get(ip) || []).filter(t => nu - t < 60000);
    if (this.slotTijden.length >= SLOT_PER_MIN_BOOT || perIp.length >= SLOT_PER_MIN_IP) return json({ t: 'slot_code_fout', sec: 60 }, 429);
    this.slotTijden.push(nu); perIp.push(nu); this.slotIp.set(ip, perIp);
    if (this.slotIp.size > 500) this.slotIp.clear();
    const ap = this.apparaatWs();
    if (!ap) return json({ t: 'slot_fout', m: 'De boot is nu niet online.' }, 503);
    this.slotNr = ((this.slotNr || 0) % 9999) + 1;
    const nr = this.slotNr;
    this.slotWacht = this.slotWacht || new Map();
    const antwoord = new Promise(klaar => {
      this.slotWacht.set(nr, klaar);
      setTimeout(() => { if (this.slotWacht.delete(nr)) klaar(null); }, SLOT_WACHT_MS);
    });
    try { ap.send('l' + nr + '|' + opdracht); } catch { this.slotWacht.delete(nr); return json({ t: 'slot_fout', m: 'De boot is nu niet online.' }, 503); }
    const a = await antwoord;
    if (!a) return json({ t: 'slot_fout', m: 'De boot antwoordt niet. Is de software bijgewerkt?' }, 504);
    return new Response(a.json, { status: a.code >= 200 && a.code < 600 ? a.code : 502, headers: { 'Content-Type': 'application/json', ...CORS } });
  }

  async webSocketMessage(ws, bericht) {
    if (typeof bericht !== 'string') return;
    const at = ws.deserializeAttachment() || {};
    if (this.state.getTags(ws).includes('apparaat')) {
      if (!at.laatst || Date.now() - at.laatst > 20000) { at.laatst = Date.now(); try { ws.serializeAttachment(at); } catch {} }   // ook verkeer telt als teken van leven
      if (bericht[0] === 's') {   // s<n>|<code>|<tekst>: antwoord op een spraakopdracht
        const d = bericht.slice(1).split('|'), nr = parseInt(d[0], 10);
        const klaar = this.spraakWacht && this.spraakWacht.get(nr);
        if (klaar) { this.spraakWacht.delete(nr); klaar({ code: parseInt(d[1], 10) || 502, tekst: d.slice(2).join('|').slice(0, 120) }); }
        return;
      }
      if (bericht[0] === 'l') {   // l<n>|<code>|<json>: antwoord op een slotopdracht
        const a = bericht.indexOf('|'), b = bericht.indexOf('|', a + 1);
        const nr = parseInt(bericht.slice(1, a), 10);
        const klaar = this.slotWacht && this.slotWacht.get(nr);
        if (klaar && b > a) { this.slotWacht.delete(nr); klaar({ code: parseInt(bericht.slice(a + 1, b), 10) || 502, json: bericht.slice(b + 1) }); }
        return;
      }
      if (bericht === 'k') {   // koppelcode voor op het scherm
        const k = await nieuweCode(this.env, at.boot);
        ws.send('k' + k.code + '|' + k.geldig_s + '|' + k.leden);
        return;
      }
      if (bericht[0] !== 'm') return;
      const sep = bericht.indexOf('|');
      if (sep < 2) return;
      const c = parseInt(bericht.slice(1, sep), 10), m = bericht.slice(sep + 1);
      for (const a of this.apps()) {
        if (c && a.deserializeAttachment().c !== c) continue;
        try { a.send(m); } catch {}
      }
    } else {
      if (!this.naarApparaat(this.apparaatWs(), 'm' + at.c + '|' + bericht)) ws.send(JSON.stringify({ t: 'relay', status: 'offline' }));
    }
  }

  async webSocketClose(ws) { await this._weg(ws); }
  async webSocketError(ws) { await this._weg(ws); }
  async _weg(ws) {
    const at = ws.deserializeAttachment() || {};
    if (this.state.getTags(ws).includes('apparaat')) {
      if (this.state.getWebSockets('apparaat').some(x => x !== ws && this.levend(x))) return;   // al vervangen door een levende
      await this.env.DB.prepare('UPDATE boten SET online = 0, gezien = ? WHERE id = ?').bind(Date.now(), at.boot).run();
      for (const a of this.apps()) { try { a.send(JSON.stringify({ t: 'relay', status: 'offline' })); } catch {} }
    } else {
      const ap = this.apparaatWs();
      if (ap) try { ap.send('d' + at.c); } catch {}
    }
  }
}
