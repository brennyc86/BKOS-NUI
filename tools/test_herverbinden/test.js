// Headless test: BKOS Online connect verbindt opnieuw via de relay na een verlopen Google-token, een dode verbinding
// en een hangende token-aanvraag (Tijdkompas-taak 2aol0o8vnmfy, 28 dec 2026). Firebase, relay en WebSocket nagebootst.
// Gebruik: cd app && python3 -m http.server 8899 --bind 127.0.0.1   (andere terminal)
//          PLAYWRIGHT=/pad/naar/playwright-core CHROME=/pad/naar/chrome-headless-shell node tools/test_herverbinden/test.js
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright-core');
const FB=`window.firebase={initializeApp(){},auth(){ if(window.__auth) return __auth;
  var u={email:'t@x',verlopen:false,hang:false,tok:1,getIdToken(force){
    if(u.hang) return new Promise(function(){});
    if(!u.verlopen && !force) return Promise.resolve('tok'+u.tok);
    return self.fetch('https://securetoken.googleapis.com/v1/token?key=x',{method:'POST'}).then(function(r){return r.json();}).then(function(j){u.verlopen=false;u.tok++;return 'tok'+u.tok;},function(){var e=new Error('net');e.code='auth/network-request-failed';throw e;});
  }};
  window.__u=u; return (window.__auth={currentUser:u,onAuthStateChanged(cb){setTimeout(function(){cb(u)},50)},signOut(){}}); }};
  window.GoogleAuthProvider=function(){};`;
const WS=`(function(){ var Echt=window.WebSocket; window.__ws=[];
  window.WebSocket=function(url){ if(url.indexOf('wss://bkos-relay')!==0) return new Echt(url);
    var s={url:url,readyState:0,send:function(m){ if(s.dood) return; if(m.indexOf('ping')>=0) setTimeout(function(){ s.onmessage&&s.onmessage({data:'{"t":"pong"}'}) },10); },
      close:function(){ if(s.dood) return; s.readyState=3; setTimeout(function(){ s.onclose&&s.onclose({}) },10); }};
    __ws.push(s);
    setTimeout(function(){ s.readyState=1; s.onopen&&s.onopen({});
      setTimeout(function(){ s.onmessage&&s.onmessage({data:'{"t":"relay","status":"online"}'});
        setTimeout(function(){ s.onmessage&&s.onmessage({data:'{"t":"auth_ok","niveau":4}'}); },50); },50); },50);
    return s; }; })();`;
let fout=0; const ok=(c,t)=>{console.log((c?'OK   ':'FOUT ')+t); if(!c) fout++;};
(async()=>{
  const b=await chromium.launch({executablePath:process.env.CHROME||undefined,args:['--no-sandbox']});
  const ctx=await b.newContext({viewport:{width:400,height:800}});
  let tokenAanvragen=0;
  await ctx.route(/gstatic\.com/, r=>r.fulfill({status:200,contentType:'text/javascript',body:r.request().url().includes('auth-compat')?FB:''}));
  await ctx.route(/securetoken/, r=>{tokenAanvragen++; r.fulfill({status:200,contentType:'application/json',headers:{'access-control-allow-origin':'*'},body:'{"id_token":"x"}'});});
  await ctx.route(/bkos-relay/, r=>{ const u=r.request().url(); const body=u.includes('/boten')?{ok:true,boten:[{id:'b1',naam:'Testboot',online:true}]}:{ok:true};
    r.fulfill({status:200,contentType:'application/json',headers:{'access-control-allow-origin':'*'},body:JSON.stringify(body)}); });
  await ctx.route(/127\.0\.0\.1:8899\/(?!fonts|fotos|index|favicon|manifest|icon|apple|logo).*/, r=>r.fulfill({status:404,body:''}));
  await ctx.addInitScript(WS);
  const p=await ctx.newPage(); const fouten=[]; p.on('pageerror',e=>fouten.push(e.message));
  await p.goto('http://127.0.0.1:8899/index.html');
  await p.waitForTimeout(1500);
  await p.waitForTimeout(1500);
  const n0=await p.evaluate(()=>__ws.length);
  ok(n0===1 && await p.evaluate(()=>__ws[0].readyState===1),'eerste verbinding');
  // A: token verlopen + relay-verbinding valt weg (zoals na de achtergrond)
  await p.evaluate(()=>{ __u.verlopen=true; var s=__ws[__ws.length-1]; s.readyState=3; s.onclose({}); });
  await p.waitForTimeout(9000);
  ok(tokenAanvragen>=1,'token verversen bereikt Google ('+tokenAanvragen+'x)');
  ok(await p.evaluate(()=>__ws.length>=2 && __ws[__ws.length-1].readyState===1),'A: na verlopen token weer verbonden (ws='+await p.evaluate(()=>__ws.length)+')');
  // B: dode verbinding (close() geeft nooit onclose), terug in beeld
  await p.evaluate(()=>{ var s=__ws[__ws.length-1]; s.dood=true; window.wsLaatste=Date.now()-11000; window.__nB=__ws.length; window.dispatchEvent(new Event('online')); });
  await p.waitForTimeout(6000);
  ok(await p.evaluate(()=>__ws.length>__nB && __ws[__ws.length-1].readyState===1),'B: dode verbinding vervangen');
  // C: getIdToken blijft hangen
  await p.evaluate(()=>{ __u.hang=true; window.__nC=__ws.length; var s=__ws[__ws.length-1]; s.readyState=3; s.onclose({}); setTimeout(function(){__u.hang=false;},5000); });
  await p.waitForTimeout(25000);
  ok(await p.evaluate(()=>__ws.length>__nC && __ws[__ws.length-1].readyState===1),'C: hangende Google-inlog -> na tijdslimiet opnieuw en verbonden');
  ok(fouten.length===0,'geen JS-fouten '+fouten.join(' | '));
  await b.close(); console.log(fout?'MISLUKT '+fout:'ALLES GOED'); process.exit(fout?1:0);
})();
