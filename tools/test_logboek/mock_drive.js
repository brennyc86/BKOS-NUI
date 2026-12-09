// In-page nagebootste Google Drive (alleen wat het logboek gebruikt)
(function(){
  var files = {}, nr = 0, sessies = {};
  window.__drive = { files: files, offline: localStorage.getItem('mock_offline') === '1', calls: [] };
  function id(){ return 'f' + (++nr); }
  function json(o, st){ return new Response(JSON.stringify(o), { status: st || 200, headers: { 'Content-Type': 'application/json' } }); }
  function qMatch(q, f){
    var m;
    if ((m = /name='([^']+)'/.exec(q)) && f.name !== m[1]) return false;
    if ((m = /'([^']+)' in parents/.exec(q)) && (f.parents || []).indexOf(m[1]) < 0) return false;
    if (/mimeType='application\/vnd.google-apps.folder'/.test(q) && f.mimeType !== 'application/vnd.google-apps.folder') return false;
    return !f.trashed;
  }
  async function bodyTekst(b){ if (b == null) return ''; if (typeof b === 'string') return b; return await new Response(b).text(); }
  async function fetchMock(url, o){
    o = o || {}; var meth = (o.method || 'GET').toUpperCase(), h = o.headers || {};
    __drive.calls.push(meth + ' ' + url.replace('https://www.googleapis.com', ''));
    if (__drive.offline) throw new TypeError('Failed to fetch');
    var u = new URL(url), p = u.pathname;
    if (!/upload_id=/.test(url) && h.Authorization !== 'Bearer tok123') return json({ error: { code: 401 } }, 401);
    if (meth === 'GET' && p === '/drive/v3/files') {
      var q = u.searchParams.get('q') || '';
      return json({ files: Object.keys(files).map(function(k){ return files[k]; }).filter(function(f){ return qMatch(q, f); }).map(function(f){ return { id: f.id, name: f.name }; }) });
    }
    if (meth === 'POST' && p === '/drive/v3/files') {
      var m = JSON.parse(o.body), i = id(); files[i] = { id: i, name: m.name, mimeType: m.mimeType, parents: m.parents || [], data: '' };
      return json({ id: i });
    }
    var mm = /^\/drive\/v3\/files\/([^/]+)$/.exec(p);
    if (meth === 'GET' && mm && u.searchParams.get('alt') === 'media') {
      var f = files[mm[1]]; if (!f) return json({ error: { code: 404 } }, 404);
      return new Response(f.blob || f.data, { status: 200 });
    }
    var um = /^\/upload\/drive\/v3\/files\/([^/]+)$/.exec(p);
    if (meth === 'PATCH' && um) { files[um[1]].data = await bodyTekst(o.body); return json({ id: um[1] }); }
    if (meth === 'POST' && p === '/upload/drive/v3/files' && u.searchParams.get('uploadType') === 'multipart') {
      var t = await bodyTekst(o.body), delen = t.split(/--bkoslb[a-z0-9]+/);
      var meta = JSON.parse(delen[1].split('\r\n\r\n')[1].trim()), data = delen[2].split('\r\n\r\n').slice(1).join('\r\n\r\n').replace(/\r\n$/, '');
      var i2 = id(); files[i2] = { id: i2, name: meta.name, mimeType: meta.mimeType, parents: meta.parents, data: data };
      return json({ id: i2 });
    }
    if (meth === 'POST' && p === '/upload/drive/v3/files' && u.searchParams.get('uploadType') === 'resumable') {
      var md = JSON.parse(o.body), s = 'up' + (++nr);
      sessies[s] = { meta: md, total: +h['X-Upload-Content-Length'], delen: [], ontvangen: 0 };
      return new Response(null, { status: 200, headers: { Location: 'https://www.googleapis.com/upload/drive/v3/files?uploadType=resumable&upload_id=' + s } });
    }
    if (meth === 'PUT' && u.searchParams.get('upload_id')) {
      var se = sessies[u.searchParams.get('upload_id')], cr = /bytes (\d+)-(\d+)\/(\d+)/.exec(h['Content-Range']);
      var ab = await new Response(o.body).arrayBuffer();
      if (+cr[1] !== se.ontvangen || ab.byteLength !== +cr[2] - +cr[1] + 1) return json({ error: 'range' }, 400);
      se.delen.push(ab); se.ontvangen += ab.byteLength; __drive.stukken = (__drive.stukken || 0) + 1;
      if (se.ontvangen < se.total) return new Response(null, { status: 308, headers: { Range: 'bytes=0-' + (se.ontvangen - 1) } });
      var i3 = id(); files[i3] = { id: i3, name: se.meta.name, mimeType: se.meta.mimeType, parents: se.meta.parents, blob: new Blob(se.delen, { type: se.meta.mimeType }), size: se.total };
      return json({ id: i3, name: se.meta.name, mimeType: se.meta.mimeType, size: String(se.total), webViewLink: 'https://drive.google.com/file/d/' + i3 });
    }
    return json({ error: 'onbekend ' + meth + ' ' + p }, 500);
  }
  window.BKOS_LB_TEST = { token: 'tok123', fetch: fetchMock };
})();
