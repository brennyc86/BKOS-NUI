// webapp_scherm.js — BKOS-weergave: het scherm van de boordcomputer pixel-voor-pixel in de browser.
//
// Dit is een 1-op-1 port van de teken-code in de firmware (Arduino_GFX-primitieven, het 5x7-font,
// nav_bar.ino, screen_main.ino). Dezelfde 800x480 coordinaten, dezelfde RGB565-kleuren (het palet
// komt live van het apparaat), dezelfde iconen. Wijzig je het echte scherm, pas dan dit bestand
// mee aan. Data (bootmodellen, font, paletten) wordt gegenereerd door
// tools/genereer_bkos_scherm_data.py — niet met de hand wijzigen.
//
// Gebruik: BKS.init(canvas, opties); BKS.zet(bericht) bij elk WebSocket-bericht; BKS.teken().
var BKS = (function () {
  'use strict';
  var W = 800, H = 480, SB_H = 42, NAV_H = 42, NAV_Y = H - NAV_H, CONTENT_Y = SB_H, CONTENT_H = H - SB_H - NAV_H;
  var KNOP_R = 8;
  // Staand (0.2.261201.3): 320x480 zoals BKOS op een staand scherm (CYD40V, SCREEN_SMALL). wensStaand = venster is hoger
  // dan breed; STAAND = de canvas staat nu staand (alleen voor schermen die een staande versie hebben).
  // 0.2.261231.2: staand is 320 breed en zo hoog als het venster toelaat (480..720), zodat een telefoon
  // rechtop geen zwarte banden boven en onder het scherm houdt; alle staande schermen rekenen met H/NAV_Y.
  var STAAND = false, wensStaand = false, wensH = 480;

  // ── Schermnummers (app_state.h) ────────────────────────────────────────────
  var SC = { MAIN: 0, IO: 1, METEO: 2, CONFIG: 3, WIFI: 4, INFO: 5, APPS: 8, LUA: 9, VICTRON: 11, NETWERK: 12, BRUG: 13,
             MELDING: 14, PANEEL: 15, BERICHT: 16, HAVEN: 20, LOGBOEK: 28 };

  // ── RGB565 ─────────────────────────────────────────────────────────────────
  function RGB(r, g, b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3); }
  var LUT = new Uint32Array(65536);
  (function () {
    for (var c = 0; c < 65536; c++) {
      var r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
      LUT[c] = (0xFF000000 | (((b << 3) | (b >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((r << 3) | (r >> 2))) >>> 0;
    }
  })();

  // Vaste kleuren (ui_colors.h)
  var C_BLUE = RGB(80, 140, 255), C_GREEN = RGB(0, 220, 100), C_RED_BRIGHT = RGB(255, 50, 70), C_ORANGE = RGB(255, 150, 0),
      C_AMBER = RGB(255, 180, 0), C_WHITE = 0xFFFF, C_GRAY = RGB(80, 100, 130), C_BLACK = 0,
      C_HAVEN = RGB(60, 100, 255), C_ZEILEN = RGB(0, 200, 170), C_MOTOR = RGB(255, 120, 0), C_ANKER = RGB(140, 100, 40),
      C_LIGHT_COOLING = RGB(160, 80, 0), C_LIGHT_PENDING = RGB(180, 160, 50), C_LIGHT_ON = RGB(255, 250, 180),
      C_LIGHT_ON_RED = RGB(255, 30, 50), C_LIGHT_ON_GRN = RGB(20, 255, 80);
  // Thema-kleuren (komen van het apparaat)
  var C_BG, C_SURFACE, C_SURFACE2, C_SURFACE3, C_STATUSBAR, C_NAVBAR, C_TEXT, C_TEXT_DIM, C_TEXT_DARK, C_DARK_GRAY, C_CYAN;
  function zetPalet(p) {
    C_BG = p[0]; C_SURFACE = p[1]; C_SURFACE2 = p[2]; C_SURFACE3 = p[3]; C_STATUSBAR = p[4]; C_NAVBAR = p[5];
    C_TEXT = p[6]; C_TEXT_DIM = p[7]; C_TEXT_DARK = p[8]; C_DARK_GRAY = p[9]; C_CYAN = p[10];
  }
  // Standaardpalet tot het apparaat het zijne stuurt: RAN
  zetPalet([RGB(4, 8, 22), RGB(10, 20, 44), RGB(18, 34, 68), RGB(28, 50, 96), RGB(3, 6, 16), RGB(3, 6, 16),
            RGB(230, 195, 118), RGB(155, 128, 72), RGB(6, 12, 28), RGB(36, 52, 82), RGB(255, 192, 72)]);

  // ── Software-framebuffer + Arduino_GFX-primitieven ─────────────────────────
  var fb = new Uint32Array(W * H);
  // c > 0xFFFF: "tint over de foto" (fotolaag, zie meng()): kleur c & 0xFFFF met dekking (c >>> 16) - 1 (0..255).
  // De foto zelf ligt dan als losse laag in volle resolutie onder de canvas (presenteer()).
  function px(x, y, c) {
    if (x >= 0 && y >= 0 && x < W && y < H) fb[y * W + x] = c > 0xFFFF ? ((LUT[c & 0xFFFF] & 0xFFFFFF) | (((c >>> 16) - 1) << 24)) >>> 0 : LUT[c & 0xFFFF];
  }
  function hl(x, y, w, c) {
    if (w < 0) { x += w + 1; w = -w; }
    if (y < 0 || y >= H || w <= 0) return;
    var x1 = Math.min(W, x + w); x = Math.max(0, x); var v = LUT[c & 0xFFFF], o = y * W;
    for (var i = x; i < x1; i++) fb[o + i] = v;
  }
  function vl(x, y, h, c) {
    if (h < 0) { y += h + 1; h = -h; }
    if (x < 0 || x >= W || h <= 0) return;
    var y1 = Math.min(H, y + h); y = Math.max(0, y); var v = LUT[c & 0xFFFF];
    for (var j = y; j < y1; j++) fb[j * W + x] = v;
  }
  function fillRect(x, y, w, h, c) {
    if (w < 0) { x += w + 1; w = -w; }
    if (h < 0) { y += h + 1; h = -h; }
    var x1 = Math.min(W, x + w), y1 = Math.min(H, y + h), v = LUT[c & 0xFFFF];
    x = Math.max(0, x); y = Math.max(0, y);
    for (var j = y; j < y1; j++) { var o = j * W; for (var i = x; i < x1; i++) fb[o + i] = v; }
  }
  function drawRect(x, y, w, h, c) { hl(x, y, w, c); hl(x, y + h - 1, w, c); vl(x, y, h, c); vl(x + w - 1, y, h, c); }
  function drawLine(x0, y0, x1, y1, c) {
    if (x0 === x1) { if (y0 > y1) { var t = y0; y0 = y1; y1 = t; } vl(x0, y0, y1 - y0 + 1, c); return; }
    if (y0 === y1) { if (x0 > x1) { var t2 = x0; x0 = x1; x1 = t2; } hl(x0, y0, x1 - x0 + 1, c); return; }
    var steep = Math.abs(y1 - y0) > Math.abs(x1 - x0), t3;
    if (steep) { t3 = x0; x0 = y0; y0 = t3; t3 = x1; x1 = y1; y1 = t3; }
    if (x0 > x1) { t3 = x0; x0 = x1; x1 = t3; t3 = y0; y0 = y1; y1 = t3; }
    var dx = x1 - x0, dy = Math.abs(y1 - y0), err = dx >> 1, step = y0 < y1 ? 1 : -1;
    for (; x0 <= x1; x0++) {
      if (steep) px(y0, x0, c); else px(x0, y0, c);
      err -= dy; if (err < 0) { err += dx; y0 += step; }
    }
  }
  function ellipseDraw(x, y, rx, ry, corner, c) {
    if (rx < 0 || ry < 0 || (rx === 0 && ry === 0)) return;
    if (ry === 0) { hl(x - rx, y, (ry << 2) + 1, c); return; }
    if (rx === 0) { vl(x, y - ry, (rx << 2) + 1, c); return; }
    var xt, yt, s, i, rx2 = rx * rx, ry2 = ry * ry;
    i = -1; xt = 0; yt = ry; s = (ry2 << 1) + rx2 * (1 - (ry << 1));
    do {
      while (s < 0) s += ry2 * ((++xt << 2) + 2);
      if (corner & 1) hl(x - xt, y - yt, xt - i, c);
      if (corner & 2) hl(x + i + 1, y - yt, xt - i, c);
      if (corner & 4) hl(x + i + 1, y + yt, xt - i, c);
      if (corner & 8) hl(x - xt, y + yt, xt - i, c);
      i = xt; s -= (--yt) * rx2 << 2;
    } while (ry2 * xt <= rx2 * yt);
    i = -1; yt = 0; xt = rx; s = (rx2 << 1) + ry2 * (1 - (rx << 1));
    do {
      while (s < 0) s += rx2 * ((++yt << 2) + 2);
      if (corner & 1) vl(x - xt, y - yt, yt - i, c);
      if (corner & 2) vl(x + xt, y - yt, yt - i, c);
      if (corner & 4) vl(x + xt, y + i + 1, yt - i, c);
      if (corner & 8) vl(x - xt, y + i + 1, yt - i, c);
      i = yt; s -= (--xt) * ry2 << 2;
    } while (rx2 * yt <= ry2 * xt);
  }
  function ellipseFill(x, y, rx, ry, corners, delta, c) {
    if (rx < 0 || ry < 0 || (rx === 0 && ry === 0)) return;
    if (ry === 0) { hl(x - rx, y, (ry << 2) + 1, c); return; }
    if (rx === 0) { vl(x, y - ry, (rx << 2) + 1, c); return; }
    var xt, yt, i, rx2 = rx * rx, ry2 = ry * ry, s;
    hl(x - rx, y, (rx << 1) + 1, c);
    i = 0; yt = 0; xt = rx; s = (rx2 << 1) + ry2 * (1 - (rx << 1));
    do {
      while (s < 0) s += rx2 * ((++yt << 2) + 2);
      if (corners & 1) fillRect(x - xt, y - yt, (xt << 1) + 1 + delta, yt - i, c);
      if (corners & 2) fillRect(x - xt, y + i + 1, (xt << 1) + 1 + delta, yt - i, c);
      i = yt; s -= (--xt) * ry2 << 2;
    } while (rx2 * yt <= ry2 * xt);
    xt = 0; yt = ry; s = (ry2 << 1) + rx2 * (1 - (ry << 1));
    do {
      while (s < 0) s += ry2 * ((++xt << 2) + 2);
      if (corners & 1) hl(x - xt, y - yt, (xt << 1) + 1 + delta, c);
      if (corners & 2) hl(x - xt, y + yt, (xt << 1) + 1 + delta, c);
      s -= (--yt) * rx2 << 2;
    } while (ry2 * xt <= rx2 * yt);
  }
  function drawCircle(x, y, r, c) { ellipseDraw(x, y, r, r, 0xF, c); }
  function fillCircle(x, y, r, c) { ellipseFill(x, y, r, r, 3, 0, c); }
  function drawRoundRect(x, y, w, h, r, c) {
    var mr = (Math.min(w, h) / 2) | 0; if (r > mr) r = mr;
    hl(x + r, y, w - 2 * r, c); hl(x + r, y + h - 1, w - 2 * r, c); vl(x, y + r, h - 2 * r, c); vl(x + w - 1, y + r, h - 2 * r, c);
    ellipseDraw(x + r, y + r, r, r, 1, c); ellipseDraw(x + w - r - 1, y + r, r, r, 2, c);
    ellipseDraw(x + w - r - 1, y + h - r - 1, r, r, 4, c); ellipseDraw(x + r, y + h - r - 1, r, r, 8, c);
  }
  function fillRoundRect(x, y, w, h, r, c) {
    var mr = (Math.min(w, h) / 2) | 0; if (r > mr) r = mr;
    fillRect(x, y + r, w, h - (r << 1), c);
    ellipseFill(x + r, y + r, r, r, 1, w - 2 * r - 1, c);
    ellipseFill(x + r, y + h - r - 1, r, r, 2, w - 2 * r - 1, c);
  }
  function fillTriangle(x0, y0, x1, y1, x2, y2, c) {
    var a, b, y, last, t;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y1 > y2) { t = y2; y2 = y1; y1 = t; t = x2; x2 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y0 === y2) {
      a = b = x0;
      if (x1 < a) a = x1; else if (x1 > b) b = x1;
      if (x2 < a) a = x2; else if (x2 > b) b = x2;
      hl(a, y0, b - a + 1, c); return;
    }
    last = (y1 === y2) ? y1 : y1 - 1;
    for (y = y0; y <= last; y++) {
      a = x0 + Math.trunc((x1 - x0) * (y - y0) / (y1 - y0));
      b = x0 + Math.trunc((x2 - x0) * (y - y0) / (y2 - y0));
      if (a > b) { t = a; a = b; b = t; }
      hl(a, y, b - a + 1, c);
    }
    for (; y <= y2; y++) {
      a = x1 + Math.trunc((x2 - x1) * (y - y1) / (y2 - y1));
      b = x0 + Math.trunc((x2 - x0) * (y - y0) / (y2 - y0));
      if (a > b) { t = a; a = b; b = t; }
      hl(a, y, b - a + 1, c);
    }
  }
  // fillArc (Arduino_GFX::fillArcHelper) — alleen gebruikt voor het AUTO-icoon
  function fillArcHelper(cx, cy, oradius, iradius, start, end, color) {
    var DEG = Math.PI / 180;
    if (start === 90 || start === 180 || start === 270 || start === 360) start -= 0.1;
    if (end === 90 || end === 180 || end === 270 || end === 360) end -= 0.1;
    var s_cos = Math.cos(start * DEG), e_cos = Math.cos(end * DEG);
    var sslope = s_cos / Math.sin(start * DEG), eslope = e_cos / Math.sin(end * DEG);
    var swidth = 0.5 / s_cos, ewidth = -0.5 / e_cos;
    --iradius;
    var ir2 = iradius * iradius + iradius, or2 = oradius * oradius + oradius;
    var start180 = !(start < 180), end180 = end < 180;
    var reversed = start + 180 < end || (end < start && start < end + 180);
    var xs = -oradius, y = -oradius, ye = oradius, xe = oradius + 1;
    if (!reversed) {
      if ((end >= 270 || end < 90) && (start >= 270 || start < 90)) xs = 0;
      else if (end < 270 && end >= 90 && start < 270 && start >= 90) xe = 1;
      if (end >= 180 && start >= 180) ye = 0; else if (end < 180 && start < 180) y = 0;
    }
    do {
      var y2 = y * y, x = xs;
      if (x < 0) { while (x * x + y2 >= or2) ++x; if (xe !== 1) xe = 1 - x; }
      var ysslope = (y + swidth) * sslope, yeslope = (y + ewidth) * eslope, len = 0;
      do {
        var flg1 = start180 !== (x <= ysslope), flg2 = end180 !== (x <= yeslope), distance = x * x + y2;
        if (distance >= ir2 && ((flg1 && flg2) || (reversed && (flg1 || flg2))) && x !== xe && distance < or2) ++len;
        else {
          if (len) { hl(cx + x - len, cy + y, len, color); len = 0; }
          if (distance >= or2) break;
          if (x < 0 && distance < ir2) x = -x;
        }
      } while (++x <= xe);
    } while (++y <= ye);
  }
  function fillArc(x, y, r1, r2, start, end, color) {
    // Arduino_GFX::fillArc — zie Arduino_GFX.cpp
    var t;
    if (r1 < r2) { t = r1; r1 = r2; r2 = t; }
    if (r1 < 1) r1 = 1; if (r2 < 1) r2 = 1;
    var equal = Math.abs(start - end) < 1.19e-7;
    start = start % 360; end = end % 360; if (start < 0) start += 360; if (end < 0) end += 360;
    fillArcHelper(x, y, r1, r2, start, end, color);
    if (!equal && Math.abs(start - end) <= 0.0001) { fillArcHelper(x, y, r1, r2, 0, 360, color); }
  }

  // ── Tekst (Adafruit-5x7-font, zoals Arduino_GFX::drawChar) ─────────────────
  var T = { size: 1, color: 0xFFFF, cx: 0, cy: 0 };
  function setTextSize(s) { T.size = s; }
  function setTextColor(c) { T.color = c; }
  function setCursor(x, y) { T.cx = x; T.cy = y; }
  function drawChar(x, y, ch, color, size) {
    if (ch >= 176) ch++;   // Arduino_GFX zonder cp437(true): klassieke tekenset schuift vanaf 176 één op (\xF7 = graden)
    var f = BK_FONT, base = ch * 5;
    for (var i = 0; i < 5; i++) {
      var line = f[base + i];
      for (var j = 0; j < 8; j++, line >>= 1) {
        if (line & 1) { if (size === 1) px(x + i, y + j, color); else fillRect(x + i * size, y + j * size, size, size, color); }
      }
    }
  }
  // Kiesbaar lettertype (lettertype.h op het toestel): tekstgrootte 1..4 met 4-bit dekking, gecentreerd in het
  // vak van het klassieke lettertype (6*s per teken) — zelfde regels als BkosTekst::_tekst(), pixel voor pixel.
  // Welk lettertype: zelfde regels als lettertype_voor() (lettertype.ino). Twee lettertypen: het BASISlettertype
  // (ORBITRON, vast) voor veldnamen/toelichtingen in de instellingen (tekstBasis(), = TFT_BASIS op het toestel)
  // en het GEKOZEN lettertype voor al het andere, ook de navigatiebalk.
  var altNr = 0, altCache = {}, altGevraagd = {}, ALT_SYSTEEM = 9, altBasis = 0;   // 9 = ORBITRON (BK_LETTERTYPE_SYSTEEM)
  var altForceer = -1;   // >= 0: tijdelijk dit lettertype (lettertype_forceer op het toestel; 0 = klassiek)
  function altLaad(nr) { if (nr && !altCache[nr] && !altGevraagd[nr] && opties.lettertype) { altGevraagd[nr] = 1; opties.lettertype(nr); } }
  // Laden mislukt of onvolledig aangekomen (hotspot): na een pauze opnieuw (anders bleef het klassiek)
  function fontOpnieuw(nr) { if (!altCache[nr]) { altGevraagd[nr] = 0; altLaad(nr); } }
  function altVoor(size) {
    var nr = altForceer >= 0 ? altForceer : (altBasis ? ALT_SYSTEEM : altNr);
    if (!nr || size < 1 || size > 4) return null;
    if (!altCache[nr]) { altLaad(nr); return null; }
    return altCache[nr][size] || null;
  }
  function altPx(x, y, c, a) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    if (a >= 15) { px(x, y, c); return; }
    var i = y * W + x, o = fb[i], n = LUT[c & 0xFFFF];
    // zelfde rekenwijze als het toestel: mengen in RGB565-stappen
    var o565 = ((o & 0xF8) << 8) | (((o >> 8) & 0xFC) << 3) | (((o >> 16) & 0xF8) >> 3);
    var r = Math.trunc((((o565 >> 11) & 31) * (15 - a) + ((c >> 11) & 31) * a) / 15),
        g = Math.trunc((((o565 >> 5) & 63) * (15 - a) + ((c >> 5) & 63) * a) / 15),
        b = Math.trunc(((o565 & 31) * (15 - a) + (c & 31) * a) / 15);
    fb[i] = LUT[(r << 11) | (g << 5) | b];
  }
  function altGlyph(A, ch) { var i = (ch >= 32 && ch <= 126) ? ch - 32 : (ch === 247 ? 95 : -1); return i < 0 ? null : A[i]; }
  function print(s) {
    var A = altVoor(T.size);
    if (A && s.indexOf('\n') < 0 && s.length) {
      var tot = 0, i, ch, gl;
      for (i = 0; i < s.length; i++) { gl = altGlyph(A, s.charCodeAt(i) & 0xFF); tot += gl ? gl[0] : 6 * T.size; }
      var x = T.cx + Math.trunc((6 * T.size * s.length - tot) / 2);
      for (i = 0; i < s.length; i++) {
        ch = s.charCodeAt(i) & 0xFF; gl = altGlyph(A, ch);
        if (!gl) { drawChar(x, T.cy, ch, T.color, T.size); x += 6 * T.size; continue; }
        var gw = gl[3], gh = gl[4], d = gl[5], k = 0;
        for (var yy = 0; yy < gh; yy++) for (var xx = 0; xx < gw; xx++, k++) {
          var a = parseInt(d.charAt(k), 16); if (a) altPx(x + gl[1] + xx, T.cy + gl[2] + yy, T.color, a);
        }
        x += gl[0];
      }
      T.cx += 6 * T.size * s.length; return;
    }
    for (var i = 0; i < s.length; i++) {
      var ch = s.charCodeAt(i) & 0xFF;
      if (ch === 10) { T.cx = 0; T.cy += 8 * T.size; continue; }
      if (ch === 13) continue;
      drawChar(T.cx, T.cy, ch, T.color, T.size);
      T.cx += 6 * T.size;
    }
  }
  function tekst(s, x, y, size, color) { setTextSize(size); setTextColor(color); setCursor(x, y); print(s); }
  function tekstBasis(s, x, y, size, color) { altBasis++; tekst(s, x, y, size, color); altBasis--; }
  var DEG = '\xF7';

  // ── Toestand (komt van het apparaat) ───────────────────────────────────────
  var S = {
    ui: null, modus: 0, licht: 0, h: 0, scherm: 0, paneel: [], bootnaam: '', versie: '', klok: '--:--',
    toegang: 0,
    web: { ing: false, verb: false, sync: true },   // alleen webapp: ingelogd / verbonden / synchroon (gezet door de pagina)
    info: null,                                     // INFO-scherm (bericht 'info_scherm' van de boordcomputer)
    ber: null, berFlits: null,                      // BERICHT-scherm: {presets, aan, nood, anker} + bevestigingsbalk
    io: null,                                       // IO-scherm: {o,i,r,n,lbl} uit io_full / io_delta
    meteo: null,                                    // METEO → WEER (bericht 'meteo_scherm')
    meteoDag: null, getij: null,                    // METEO dagdetail ('meteo_dag') en GETIJ ('meteo_getij')
    cfgSectie: null                                 // CONFIG: open onderdeel (gezet door de pagina), null = categorieën
  };

  // ── Statusbalk (nav_bar.ino) ───────────────────────────────────────────────
  function ico(v, s) { return Math.trunc(v * s + (v >= 0 ? 0.5 : -0.5)); }
  function wifiIcon(x, cy, s) {
    var ui = S.ui || {}, y = cy + ico(9, s), staat = ui.wifi || 0;
    var bw = Math.max(1, ico(4, s)), bg = Math.max(1, ico(2, s)), bh0 = [6, 10, 14, 18];
    var kleur = staat === 2 ? C_GREEN : staat === 1 ? C_AMBER : RGB(80, 90, 100), dimkl = RGB(38, 48, 60);
    for (var b = 0; b < 4; b++) {
      var lit = staat === 2 || (staat === 1 && b < 2), bh = ico(bh0[b], s);
      fillRect(x + b * (bw + bg), y - bh, bw, bh, lit ? kleur : dimkl);
    }
    if (staat === 0) {
      var ccx = x + ico(11, s), ccy = y - ico(10, s), o3 = ico(3, s), o4 = ico(4, s), o5 = ico(5, s);
      drawLine(ccx - o4, ccy - o4, ccx + o4, ccy + o4, C_RED_BRIGHT); drawLine(ccx + o4, ccy - o4, ccx - o4, ccy + o4, C_RED_BRIGHT);
      drawLine(ccx - o3, ccy - o4, ccx + o5, ccy + o4, C_RED_BRIGHT); drawLine(ccx + o5, ccy - o4, ccx - o3, ccy + o4, C_RED_BRIGHT);
    }
  }
  function hotspotIcon(x, cy, s) {
    var c = (S.ui && S.ui.hot) ? C_GREEN : RGB(55, 70, 90), cx = x + ico(7, s);
    fillCircle(cx, cy, ico(2, s), c); drawCircle(cx, cy, ico(5, s), c); drawCircle(cx, cy, ico(8, s), c);
  }
  function belIcon(x, cy, s, c) {
    var cx = x + ico(7, s), o2 = Math.max(1, ico(2, s)), o4 = ico(4, s), o5 = ico(5, s), o6 = ico(6, s), o7 = ico(7, s);
    fillCircle(cx, cy - o2, o5, c); fillRect(cx - o5, cy - o2, 2 * o5 + 1, o5 + o2, c);
    fillRect(cx - o7, cy + o4 - (o2 >> 1), 2 * o7 + 1, o2, c); fillCircle(cx, cy + o6 + (o2 >> 1), o2, c);
    fillRect(cx, cy - o2 - o5 - o2, 1, o2, c);
  }
  function updateIcon(x, cy, s, c) {
    var cx = x + ico(7, s), o2 = Math.max(1, ico(2, s)), o5 = ico(5, s), o7 = ico(7, s), o8 = ico(8, s);
    fillTriangle(cx - o5, cy - o2, cx + o5, cy - o2, cx, cy - o8, c);
    fillRect(cx - Math.max(1, o2 >> 1), cy - o2, Math.max(1, o2), o7 + o2, c);
  }
  var SB_ICON_X0 = 10, SB_ICON_CY = SB_H / 2, SB_ICON_GAP = 12, SB_WIFI_W = 22, SB_HOTSPOT_W = 16,
      SB_HOTSPOT_X = SB_ICON_X0 + SB_WIFI_W + SB_ICON_GAP + 1, SB_UPDATE_W = 18, SB_BEL_W = 16, SB_TITEL_GAP = 18,
      SB_KLOK_X = W - 68, SB_STATUS_W = 52, SB_KLOK_ZWART_X = SB_KLOK_X - 14 - SB_STATUS_W,
      SB_NET_W = 18, SB_MOTOR_W = 14, SB_WAL_W = 16, SB_ALERT_W = 14;
  // Webapp: het zwarte klokvenster loopt door over twee iconen (synchroon/asynchroon + slotje)
  var WEB_ICON_W = 30, WEB_ZWART_X = SB_KLOK_ZWART_X - 3 * WEB_ICON_W;
  // Schermvullend: vier hoekjes naar buiten (aanzetten) of naar binnen (staat aan → verlaten)
  function volschermIcoon(cx, cy) {
    var w = S.web || {}, k = w.vol ? C_CYAN : C_TEXT_DIM, A = 8, L = 5;
    [[-1, -1], [1, -1], [-1, 1], [1, 1]].forEach(function (h) {
      var sx = h[0], sy = h[1], px0, py0, dx, dy;
      if (!w.vol) { px0 = cx + sx * A; py0 = cy + sy * A; dx = -sx; dy = -sy; }            // hoekjes naar buiten
      else { px0 = cx + sx * (A - L); py0 = cy + sy * (A - L); dx = sx; dy = sy; }        // hoekjes naar binnen
      for (var t = 0; t < 2; t++) {
        drawLine(px0, py0 - sy * t, px0 + dx * L, py0 - sy * t, k);   // horizontaal pootje
        drawLine(px0 - sx * t, py0, px0 - sx * t, py0 + dy * L, k);   // verticaal pootje
      }
    });
  }

  function miniPijl(cx, cy, r, graden, k) {
    var rad = graden * Math.PI / 180, trad = rad + Math.PI / 2, pX = cx + Math.trunc(r * Math.cos(rad)), pY = cy + Math.trunc(r * Math.sin(rad));
    var tx = Math.round(Math.cos(trad) * 4), ty = Math.round(Math.sin(trad) * 4), rx = Math.round(Math.cos(rad) * 3), ry = Math.round(Math.sin(rad) * 3);
    fillTriangle(pX + tx, pY + ty, pX - tx + rx, pY - ty + ry, pX - tx - rx, pY - ty - ry, k);
  }
  // Synchroon = twee ronddraaiende pijlen (cyaan; grijs zolang je niet ingelogd bent, dan staat sync stil).
  // Asynchroon = twee losse pijlen die elk hun eigen kant op gaan.
  function syncIcoon(cx, cy) {
    var w = S.web || {}, k;
    if (!w.sync) {
      k = C_TEXT_DIM;
      hl(cx - 8, cy - 4, 12, k); hl(cx - 8, cy - 3, 12, k); fillTriangle(cx + 4, cy - 8, cx + 4, cy + 1, cx + 9, cy - 4, k);
      hl(cx - 3, cy + 4, 12, k); hl(cx - 3, cy + 5, 12, k); fillTriangle(cx - 4, cy, cx - 4, cy + 9, cx - 9, cy + 4, k);
      return;
    }
    k = w.ing ? C_CYAN : C_DARK_GRAY;
    fillArc(cx, cy, 9, 7, 25, 155, k); fillArc(cx, cy, 9, 7, 205, 335, k);
    miniPijl(cx, cy, 8, 155, k); miniPijl(cx, cy, 8, 335, k);
  }
  // Slotje: groen en open = ingelogd, grijs en dicht = niet ingelogd, rood = geen verbinding met de boordcomputer
  // Geel = ingelogd, maar met een pincode die geen toegang geeft tot het scherm dat nu getoond wordt
  function slotIcoon(cx, cy) {
    var w = S.web || {}, k = !w.verb ? C_RED_BRIGHT : (w.ing && w.geel) ? C_AMBER : w.ing ? C_GREEN : C_TEXT_DIM, o = w.ing ? 4 : 0;
    var by = cy - 1;
    vl(cx - 5, by - 6 - o, 6 + o, k); vl(cx - 4, by - 6 - o, 6 + o, k);
    if (w.ing) { vl(cx + 4, by - 6 - o, 3, k); vl(cx + 5, by - 6 - o, 3, k); }
    else { vl(cx + 4, by - 6, 6, k); vl(cx + 5, by - 6, 6, k); }
    hl(cx - 3, by - 9 - o, 7, k); hl(cx - 3, by - 8 - o, 7, k); px(cx - 4, by - 7 - o, k); px(cx + 4, by - 7 - o, k);
    fillRoundRect(cx - 7, by, 15, 11, 2, k);
    fillRect(cx, by + 3, 1, 5, C_BLACK); fillRect(cx - 1, by + 3, 3, 2, C_BLACK);
  }
  // Netwerk aan boord (drie knooppunten), groen/oranje/rood — nav_bar.ino _net_icon
  function netIcon(x, cy, s, c) {
    var r = Math.max(2, ico(3, s)), x1 = x + ico(3, s), y1 = cy + ico(5, s), x2 = x + ico(15, s), y2 = y1, x3 = x + ico(9, s), y3 = cy - ico(6, s);
    drawLine(x1, y1, x2, y2, c); drawLine(x1, y1, x3, y3, c); drawLine(x2, y2, x3, y3, c);
    fillCircle(x1, y1, r, c); fillCircle(x2, y2, r, c); fillCircle(x3, y3, r, c);
  }
  function alertIcon(x, cy, s, c) {
    var cx = x + ico(7, s), o8 = ico(8, s), o7 = ico(7, s), o5 = ico(5, s), o15 = ico(15, s), o3 = ico(3, s), o6 = ico(6, s), o4 = ico(4, s), o2 = Math.max(1, ico(2, s));
    drawLine(cx, cy - o8, cx - o7, cy + o5, c); drawLine(cx, cy - o8, cx + o7, cy + o5, c); hl(cx - o7, cy + o5, o15, c);
    vl(cx, cy - o3, o6, c); fillRect(cx, cy + o4, o2, o2, c);
  }
  // Hangslot van de boordcomputer (nav_bar.ino slot_icoon) + kleurcode sloten (.6): groen open, rood dicht,
  // geel deels, paars = voeler bevestigt niet
  var C_SLOT_DEELS = RGB(255, 225, 0), C_SLOT_LETOP = RGB(160, 80, 255), SB_SLOT_W = 16;
  function slotKleur(st, w) { return w ? C_SLOT_LETOP : st === 3 ? C_RED_BRIGHT : st === 2 ? C_SLOT_DEELS : st === 1 ? C_GREEN : C_TEXT_DIM; }
  function dikLijn(x0, y0, x1, y1, d, k) { for (var i = 0; i < d; i++) drawLine(x0 + i, y0, x1 + i, y1, k); }
  function hangslot(x, cy, dicht, k, s) {
    s = Math.max(1, s | 0);
    var bw = 16 * s, bh = 10 * s, by = cy - 2 * s, d = 2 * s, lx = x + 3 * s, rx = x + bw - 3 * s - d, top = by - 7 * s, t = top - (dicht ? 0 : 4 * s);
    dikLijn(lx, t + 2 * s, lx, by - 1, d, k); dikLijn(lx, t + 2 * s, lx + 2 * s, t, d, k);
    fillRect(lx + 2 * s, t, (rx - lx) - 4 * s + d, d, k);
    dikLijn(rx - 2 * s, t, rx, t + 2 * s, d, k); dikLijn(rx, t + 2 * s, rx, dicht ? by - 1 : t + 4 * s, d, k);
    fillRoundRect(x, by, bw, bh, 2 * s, k);
    fillRect(x + (bw >> 1) - s, by + 3 * s, 2 * s, 4 * s, C_BLACK);
  }
  function walIcon(x, cy, k) {   // stekker
    fillRect(x + 3, cy - 8, 2, 4, k); fillRect(x + 9, cy - 8, 2, 4, k); fillRoundRect(x + 1, cy - 4, 12, 7, 2, k);
    fillRect(x + 6, cy + 3, 2, 3, k); drawLine(x + 7, cy + 6, x + 12, cy + 8, k); drawLine(x + 12, cy + 8, x + 15, cy + 8, k);
  }
  function dagfaseIcon(cx, cy, f) {
    if (f === 0) { icoon(I.LICHT_AAN, cx, cy, RGB(255, 210, 40)); return; }
    if (f === 1) {
      var k = RGB(255, 140, 40);
      fillCircle(cx, cy + 3, 5, k); fillRect(cx - 6, cy + 4, 13, 6, C_BLACK); hl(cx - 9, cy + 4, 19, k);
      drawLine(cx, cy - 7, cx, cy - 4, k); drawLine(cx - 7, cy - 3, cx - 5, cy - 1, k); drawLine(cx + 7, cy - 3, cx + 5, cy - 1, k); return;
    }
    fillCircle(cx, cy, 7, RGB(200, 215, 255)); fillCircle(cx + 4, cy - 3, 6, C_BLACK);
  }
  var sbIconenEindX = SB_HOTSPOT_X + SB_HOTSPOT_W;
  var tintFn = null;   // optioneel: HAVEN tint achtergrond (foto) — zie nbFill
  function nbFill(x, y, w, h, kleur, sterkte) { if (tintFn) tintFn(x, y, w, h, kleur, sterkte == null ? 165 : sterkte); else fillRect(x, y, w, h, kleur); }
  function nbFillActief(x, y, w, h, kleurNormaal) { if (tintFn) tintFn(x, y, w, h, C_CYAN, 215); else fillRect(x, y, w, h, kleurNormaal); }
  function sbBasis() {
    var ui = S.ui || {};
    nbFill(0, 0, W, SB_H, C_STATUSBAR, 165);
    hl(0, SB_H - 1, W, C_SURFACE2);
    fillRect(WEB_ZWART_X, 0, W - WEB_ZWART_X, SB_H, C_BLACK);
    volschermIcoon(WEB_ZWART_X + (WEB_ICON_W >> 1), SB_ICON_CY);
    syncIcoon(WEB_ZWART_X + WEB_ICON_W + (WEB_ICON_W >> 1), SB_ICON_CY);
    slotIcoon(WEB_ZWART_X + 2 * WEB_ICON_W + (WEB_ICON_W >> 1), SB_ICON_CY);
    zone(WEB_ZWART_X, 0, WEB_ICON_W, SB_H, function () { return { volscherm: true }; });
    zone(WEB_ZWART_X + WEB_ICON_W, 0, WEB_ICON_W, SB_H, function () { return { sync: true }; });
    zone(WEB_ZWART_X + 2 * WEB_ICON_W, 0, WEB_ICON_W, SB_H, function () { return { slot: true }; });
    wifiIcon(SB_ICON_X0, SB_ICON_CY, 1);
    hotspotIcon(SB_HOTSPOT_X, SB_ICON_CY, 1);
    var x = SB_HOTSPOT_X + SB_HOTSPOT_W;
    if (ui.ng > 0) { x += SB_ICON_GAP; netIcon(x, SB_ICON_CY, 1, ui.ng >= 3 ? C_RED_BRIGHT : ui.ng === 2 ? C_AMBER : C_GREEN); x += SB_NET_W; }
    if (ui.mo) { x += SB_ICON_GAP; icoon(I.MOTOR, x + 6, SB_ICON_CY, C_MOTOR); x += SB_MOTOR_W; }
    if (ui.wal) { x += SB_ICON_GAP; walIcon(x, SB_ICON_CY, RGB(255, 205, 40)); x += SB_WAL_W; }
    if (ui.bel) { x += SB_ICON_GAP; belIcon(x, SB_ICON_CY, 1, C_AMBER); x += SB_BEL_W; }
    if (ui.upd) { x += SB_ICON_GAP; updateIcon(x, SB_ICON_CY, 1, C_AMBER); x += SB_UPDATE_W; }
    if (ui.al) { x += SB_ICON_GAP; alertIcon(x, SB_ICON_CY, 1, C_RED_BRIGHT); x += SB_ALERT_W; }
    if ((ui.sl | 0) > 0) { x += SB_ICON_GAP + 2; hangslot(x, SB_ICON_CY, ui.sl === 3, slotKleur(ui.sl, ui.slw), 1); x += SB_SLOT_W; }
    sbIconenEindX = x;
    zone(SB_ICON_X0 - 4, 0, x - SB_ICON_X0 + 8, SB_H, function () { return { sbPaneel: true }; });   // uitklappaneel (sb_paneel)
    if (ui.vm != null) {   // vaarmodus + zon/schemer/nacht naast de klok (tik → vaarpaneel)
      var MI = [I.HAVEN, I.ZEILEN, I.MOTOR, I.ANKER], MK = [C_HAVEN, C_ZEILEN, C_MOTOR, C_ANKER], m = (ui.vm | 0) <= 3 ? (ui.vm | 0) : 0;
      icoon(MI[m], SB_KLOK_ZWART_X + 14, SB_ICON_CY, MK[m]);
      dagfaseIcon(SB_KLOK_ZWART_X + 38, SB_ICON_CY, ui.df | 0);
      zone(SB_KLOK_ZWART_X, 0, SB_STATUS_W, SB_H, function () { return { gaNaar: SC.MAIN }; });
    }
    tekst(ui.tijd || S.klok, SB_KLOK_X, (SB_H - 16) / 2, 2, C_TEXT);
  }
  function huisnaam(tekstRechts, bgL0, bgR0) {
    var hn = (S.ui && S.ui.hn) || [1, 0xFFFF, 0, 0, -1, 0];
    var nm = (S.bootnaam || '').trim();
    if (!hn[0] || !nm) return false;
    var bgL = bgL0 != null ? bgL0 : sbIconenEindX + 12, bgR = bgR0 != null ? bgR0 : WEB_ZWART_X, L = bgL + 10, R = Math.min(tekstRechts, bgR) - 10, maxw = R - L;
    if (maxw < 12) return true;
    if (hn[2]) fillRect(bgL, 0, bgR - bgL, SB_H, hn[3]);
    var len = nm.length, sz = (hn[5] >= 1 && hn[5] <= 4) ? hn[5] : 4;
    while (sz > 1 && (len * 6 * sz > maxw || 8 * sz > SB_H - 8)) sz--;
    if (len * 6 * sz > maxw) { len = Math.max(1, Math.trunc(maxw / (6 * sz))); nm = nm.substr(0, len); }
    var tw = len * 6 * sz, th = 8 * sz, x = (W - tw) >> 1;
    if (x < L || x + tw > R) x = L + ((maxw - tw) >> 1);
    altForceer = hn[4] >= 0 ? hn[4] : -1;
    if (altForceer > 0 && !altCache[altForceer]) altLaad(altForceer);
    tekst(nm, x, (SB_H - th) >> 1, sz, hn[1]);
    altForceer = -1;
    return true;
  }
  // ── Uitklappaneel onder de statusiconen (nav_bar.ino sb_paneel_teken): per icoon een regel ──
  var sbPaneelOpen = false;
  function sbPaneelRijen() {
    var ui = S.ui || {}, r = [];
    var wf = ui.wifi | 0;
    r.push({ ic: function (x, cy) { wifiIcon(x, cy, 1); }, t: 'WIFI', d: wf === 2 ? 'verbonden' : wf === 1 ? 'verbonden, geen recente gegevens' : 'geen verbinding', k: wf === 2 ? C_GREEN : C_AMBER });
    r.push({ ic: function (x, cy) { hotspotIcon(x, cy, 1); }, t: 'HOTSPOT', d: ui.hot ? 'aan (webapp aan boord)' : 'uit', k: ui.hot ? C_GREEN : C_TEXT_DIM });
    if (ui.ng > 0) {
      var nk = ui.ng >= 3 ? C_RED_BRIGHT : ui.ng === 2 ? C_AMBER : C_GREEN;
      r.push({ ic: function (x, cy) { netIcon(x, cy, 1, nk); }, t: 'NETWERK AAN BOORD', d: ui.nt || (ui.ng === 1 ? 'in orde' : 'probleem'), k: nk, ga: 12 });
    }
    if (ui.mo) r.push({ ic: function (x, cy) { icoon(I.MOTOR, x + 6, cy, C_MOTOR); }, t: 'MOTOR', d: 'draait (dynamo levert spanning)', k: C_MOTOR });
    if (ui.wal) r.push({ ic: function (x, cy) { walIcon(x, cy, RGB(255, 205, 40)); }, t: 'WALSTROOM', d: 'aangesloten', k: RGB(255, 205, 40) });
    if (ui.bel) r.push({ ic: function (x, cy) { belIcon(x, cy, 1, C_AMBER); }, t: 'POST', d: 'ongelezen bericht (lees het op de boordcomputer)', k: C_AMBER });
    if (ui.upd) r.push({ ic: function (x, cy) { updateIcon(x, cy, 1, C_AMBER); }, t: 'UPDATE', d: 'nieuwe firmware beschikbaar', k: C_AMBER });
    if (ui.al) r.push({ ic: function (x, cy) { alertIcon(x, cy, 1, C_RED_BRIGHT); }, t: 'WAARSCHUWING', d: ui.alt || 'zie de boordcomputer', k: C_RED_BRIGHT });
    if ((ui.sl | 0) > 0) {
      var sk = slotKleur(ui.sl, ui.slw);
      r.push({ ic: function (x, cy) { hangslot(x - 4, cy + 2, ui.sl === 3, sk, 2); }, t: 'SLOTEN', d: ui.slw ? 'LET OP: voeler' : ui.sl === 3 ? 'alles dicht' : ui.sl === 1 ? 'alles open' : 'deels dicht', k: sk, sl: ui.sl });
    }
    return r;
  }
  function sbPaneelTeken() {
    if (!sbPaneelOpen) return;
    var rijen = sbPaneelRijen(), RH = 46, PW = 470, px0 = SB_ICON_X0 - 4, py0 = SB_H, ph = rijen.length * RH + 12;
    fillRoundRect(px0, py0, PW, ph, 8, C_SURFACE); drawRoundRect(px0, py0, PW, ph, 8, C_CYAN); drawRoundRect(px0 + 1, py0 + 1, PW - 2, ph - 2, 7, C_CYAN);
    var nieuw = [];
    rijen.forEach(function (rij, i) {
      var y = py0 + 6 + i * RH, cy = y + RH / 2;
      if (i) hl(px0 + 10, y, PW - 20, C_SURFACE2);
      rij.ic(px0 + 12, cy);
      tekst(rij.t, px0 + 52, y + 6, 2, rij.k);
      var d = String(rij.d || ''); if (d.length > 66) d = d.substr(0, 65) + '…';
      tekst(d, px0 + 52, y + 28, 1, C_TEXT_DIM);
      if (rij.sl) {   // de hele rij is een slotknop (nav_bar.ino _sb_slot_rij_teken): tik = wissel, lang = overzicht
        var KW = 110, KH = 34, kx = px0 + PW - 8 - KW, ky = y + ((RH - KH) >> 1), oa = rij.sl === 3, kk = oa ? C_GREEN : C_RED_BRIGHT, at = oa ? 'OPENEN' : 'SLUITEN';
        var sv = slotVakKnoppen(null, 4), dir = sv.length && sv[0].direct;
        fillRoundRect(kx, ky, KW, KH, 6, C_SURFACE2); drawRoundRect(kx, ky, KW, KH, 6, kk); drawRoundRect(kx + 1, ky + 1, KW - 2, KH - 2, 5, kk);
        tekst(at, kx + ((KW - at.length * 12) >> 1), ky + 9, 2, kk);
        fillCircle(kx - 12, y + (RH >> 1), 5, dir ? C_GREEN : C_RED_BRIGHT);
        nieuw.push({ x: px0, y: y, w: PW, h: RH, fn: function () { return { sbPaneelDicht: true, slotTik: { k: 0, nr: 0 } }; }, lang: function () { return { sbPaneelDicht: true, slotLang: true }; } });
      } else if (rij.ga != null) tekst('>', px0 + PW - 24, y + 14, 2, C_TEXT_DIM);
      var ga = rij.ga;
      nieuw.push({ x: px0, y: y, w: PW, h: RH, fn: function () { return { sbPaneelDicht: true, ga: ga }; } });
    });
    nieuw.push({ x: 0, y: 0, w: W, h: H, fn: function () { return { sbPaneelDicht: true }; } });   // ernaast tikken = sluiten
    zones = nieuw.concat(zones);
  }
  function sbSchermTeken(titel, kleur) { sbBasis(); tekst(titel, sbIconenEindX + SB_TITEL_GAP, (SB_H - 16) / 2, 2, kleur); }
  function statusBarMain() {
    sbBasis();
    var naam = S.bootnaam || '';
    if (naam.length > 0) {
      huisnaam(WEB_ZWART_X);
    } else {
      var v = S.versie || ''; tekst(v, (W / 2 - v.length * 3) | 0, (SB_H - 8) / 2, 1, C_TEXT_DIM);
    }
  }

  // ── Navigatiebalk-iconen ───────────────────────────────────────────────────
  function icWolk(cx, cy, c) {
    fillCircle(cx - 7, cy + 2, 6, c); fillCircle(cx + 5, cy + 2, 5, c); fillCircle(cx - 1, cy - 3, 8, c); fillRect(cx - 13, cy + 2, 23, 7, c);
  }
  function icZon(cx, cy, c, r) {
    if (r == null) r = 6;
    fillCircle(cx, cy, r, c);
    for (var i = 0; i < 8; i++) {
      var a = i * Math.PI / 4;
      drawLine(cx + Math.trunc((r + 2) * Math.cos(a)), cy + Math.trunc((r + 2) * Math.sin(a)),
               cx + Math.trunc((r + 6) * Math.cos(a)), cy + Math.trunc((r + 6) * Math.sin(a)), c);
    }
  }
  function navIO(cx, cy, c) {
    var bw = 12, bh = 14, bx = cx - 6, by = cy - 7; drawRect(bx, by, bw, bh, c);
    for (var i = 0; i < 3; i++) { var py = by + 2 + i * 4; hl(bx - 4, py, 4, c); hl(bx + bw, py, 4, c); }
  }
  function navPaneel(cx, cy, c) {
    var sz = 7, gap = 3, ox = cx - sz - (gap >> 1), oy = cy - sz - (gap >> 1);
    fillRoundRect(ox, oy, sz, sz, 2, c); fillRoundRect(ox + sz + gap, oy, sz, sz, 2, c);
    fillRoundRect(ox, oy + sz + gap, sz, sz, 2, c); fillRoundRect(ox + sz + gap, oy + sz + gap, sz, sz, 2, c);
  }
  function navStore(cx, cy, c) { for (var r = 0; r < 2; r++) for (var k = 0; k < 3; k++) fillCircle(cx - 9 + k * 9, cy - 4 + r * 9, 3, c); }
  function navConfig(cx, cy, c, bg) {
    fillCircle(cx, cy, 6, c); fillCircle(cx, cy, 3, bg);
    for (var i = 0; i < 6; i++) { var a = i * Math.PI / 3; fillCircle(cx + Math.trunc(9.5 * Math.cos(a)), cy + Math.trunc(9.5 * Math.sin(a)), 3, c); }
  }
  // Logboek: open boekje (nav_bar.ino _nav_icon_logboek)
  function navLogboek(cx, cy, c) {
    drawRect(cx - 8, cy - 7, 8, 14, c); drawRect(cx, cy - 7, 8, 14, c); vl(cx, cy - 8, 16, c);
    for (var i = 0; i < 3; i++) { hl(cx - 6, cy - 3 + i * 3, 4, c); hl(cx + 2, cy - 3 + i * 3, 4, c); }
  }
  function navInfo(cx, cy, c) { drawCircle(cx, cy, 12, c); drawCircle(cx, cy, 11, c); fillRect(cx - 1, cy - 6, 3, 3, c); fillRect(cx - 1, cy - 1, 3, 8, c); }
  function navSolar(cx, cy, c) {
    var pw = 20, ph = 12, px0 = cx - 10, py0 = cy - 6 + 3;
    drawRect(px0, py0, pw, ph, c); vl(px0 + Math.trunc(pw / 3), py0, ph, c); vl(px0 + Math.trunc(2 * pw / 3), py0, ph, c); hl(px0, py0 + 6, pw, c);
    icZon(cx + 7, cy - 6, c, 4);
  }
  function navNetwerk(cx, cy, c) {
    var x1 = cx - 9, y1 = cy - 7, x2 = cx + 9, y2 = cy - 7, x3 = cx, y3 = cy + 8;
    drawLine(x1, y1, x2, y2, c); drawLine(x1, y1, x3, y3, c); drawLine(x2, y2, x3, y3, c);
    fillCircle(x1, y1, 3, c); fillCircle(x2, y2, 3, c); fillCircle(x3, y3, 3, c);
  }
  function icRegen(cx, cy) {
    icWolk(cx, cy - 4, RGB(90, 110, 140)); var r = RGB(80, 140, 220);
    drawLine(cx - 7, cy + 5, cx - 9, cy + 12, r); drawLine(cx, cy + 5, cx - 2, cy + 12, r); drawLine(cx + 7, cy + 5, cx + 5, cy + 12, r);
  }
  function icSneeuw(cx, cy) {
    icWolk(cx, cy - 5, RGB(115, 135, 165)); var s = RGB(190, 215, 255);
    for (var i = -1; i <= 1; i++) {
      var pX = cx + i * 7, pY = cy + 9;
      hl(pX - 4, pY, 8, s); vl(pX, pY - 4, 8, s); drawLine(pX - 3, pY - 3, pX + 3, pY + 3, s); drawLine(pX + 3, pY - 3, pX - 3, pY + 3, s);
    }
  }
  function icOnweer(cx, cy) {
    icWolk(cx, cy - 5, RGB(65, 80, 100)); var b = C_AMBER;
    drawLine(cx + 2, cy + 4, cx - 3, cy + 11, b); drawLine(cx + 3, cy + 4, cx - 2, cy + 11, b);
    drawLine(cx - 3, cy + 11, cx + 4, cy + 11, b); drawLine(cx - 2, cy + 11, cx + 5, cy + 11, b);
    drawLine(cx + 4, cy + 11, cx - 1, cy + 17, b); drawLine(cx + 5, cy + 11, cx, cy + 17, b);
  }
  function navMeteo(cx, cy) {
    var ui = S.ui || {};
    if (!ui.mg) { var c = RGB(80, 100, 120); fillRect(cx - 9, cy - 3, 18, 3, c); fillRect(cx - 6, cy + 3, 12, 3, c); return; }
    var code = ui.mc, dag = !!ui.md;
    if (code === 0 || code === 1) icZon(cx, cy, dag ? C_AMBER : RGB(170, 180, 220));
    else if (code === 2) { icZon(cx + 6, cy - 5, C_AMBER, 4); icWolk(cx - 3, cy + 3, RGB(110, 135, 165)); }
    else if (code === 3 || code === 45 || code === 48) icWolk(cx, cy, RGB(115, 135, 165));
    else if ((code >= 71 && code <= 77) || code === 85 || code === 86) icSneeuw(cx, cy);
    else if (code >= 95) icOnweer(cx, cy);
    else icRegen(cx, cy);
  }

  // ── Navigatiebalk ──────────────────────────────────────────────────────────
  // 0.2.261230.1: smalle vaste LOGBOEK-knop tussen APPS en CONFIG (nav_bar.h NB_LBW/NB_LBX)
  var NB_SQ = NAV_H, NB_LBW = W >= 800 ? 28 : 24, NB_MX = 4 * NB_SQ, NB_MW = W - 8 * NB_SQ - NB_LBW, NB_AW = 22, NB_KW = W >= 800 ? 96 : 76,
      NB_R0X = W - 4 * NB_SQ - NB_LBW, NB_R1X = W - 3 * NB_SQ - NB_LBW, NB_LBX = W - 2 * NB_SQ - NB_LBW, NB_R2X = W - 2 * NB_SQ, NB_R3X = W - NB_SQ;
  var navScroll = 0;
  var navMidden = [];   // [{l,s}]
  var zones = [];       // klikzones, gevuld tijdens het tekenen
  function zone(x, y, w, h, fn, lang) { zones.push({ x: x, y: y, w: w, h: h, fn: fn, lang: lang }); }
  function homeScherm() { return S.h ? SC.HAVEN : SC.MAIN; }
  function navBar(actief) {
    var y = NAV_Y, cy = y + NAV_H / 2;
    nbFill(0, y, W, NAV_H, C_NAVBAR, 165); hl(0, y, W, C_SURFACE2);
    navMidden = ((S.ui && S.ui.nav) ? S.ui.nav : []).slice();
    // BERICHT (aan de eigenaar) is voor wie niet ingelogd is; ingelogd (pincode of BKOS Brug) niet in de balk
    navMidden = navMidden.filter(function (it) { return it.s !== SC.LOGBOEK; });   // vaste knop (staand toestel stuurt hem mee)
    if ((S.web || {}).ing) navMidden = navMidden.filter(function (it) { return it.s !== SC.BERICHT; });
    else if (!navMidden.some(function (it) { return it.s === SC.BERICHT; })) navMidden.unshift({ l: 'BERICHT', s: SC.BERICHT });
    function sysKnop(x, act, scherm, uit) {
      if (act) nbFillActief(x + 1, y + 1, NB_SQ - 2, NAV_H - 2, C_SURFACE2); else nbFill(x + 1, y + 1, NB_SQ - 2, NAV_H - 2, uit ? C_NAVBAR : C_SURFACE);
      if (act) { hl(x + 4, y, NB_SQ - 8, C_CYAN); hl(x + 4, y + 1, NB_SQ - 8, C_CYAN); }
      else if (!uit) { hl(x + 1, y + 1, NB_SQ - 2, C_SURFACE3); vl(x + 1, y + 1, NAV_H - 2, C_SURFACE3); hl(x + 1, y + NAV_H - 2, NB_SQ - 2, C_NAVBAR); vl(x + NB_SQ - 2, y + 1, NAV_H - 2, C_NAVBAR); }
      if (!uit) zone(x, y, NB_SQ, NAV_H, function () { return { gaNaar: scherm === 'home' ? homeScherm() : scherm }; });
      return act;
    }
    // Alleen op de boordcomputer (niet in de webapp): gedimd, doorgestreept en niet aanklikbaar
    function uitStreep(x, w) { drawLine(x + 8, y + NAV_H - 8, x + w - 8, y + 8, C_DARK_GRAY); drawLine(x + 9, y + NAV_H - 8, x + w - 7, y + 8, C_DARK_GRAY); }
    var a;
    a = sysKnop(0, actief === SC.MAIN || actief === SC.HAVEN, 'home'); navPaneel(NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM); vl(NB_SQ - 1, y + 4, NAV_H - 8, C_SURFACE2);
    a = sysKnop(NB_SQ, actief === SC.IO, SC.IO); navIO(NB_SQ + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM); vl(2 * NB_SQ - 1, y + 4, NAV_H - 8, C_SURFACE2);
    sysKnop(2 * NB_SQ, actief === SC.METEO, SC.METEO); navMeteo(2 * NB_SQ + NB_SQ / 2, cy); vl(3 * NB_SQ - 1, y + 4, NAV_H - 8, C_SURFACE2);
    a = sysKnop(3 * NB_SQ, actief === SC.VICTRON, SC.VICTRON); navSolar(3 * NB_SQ + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM); vl(NB_MX - 1, y + 4, NAV_H - 8, C_SURFACE2);

    var n = navMidden.length, toonPijlen = n > Math.trunc((NB_MW - 2 * NB_AW) / NB_KW), appX0, zichtbaar;
    var NB_MAX_V = Math.trunc((NB_MW - 2 * NB_AW) / NB_KW);
    if (navScroll > Math.max(0, n - NB_MAX_V)) navScroll = Math.max(0, n - NB_MAX_V);
    if (toonPijlen) {
      appX0 = NB_MX + NB_AW; zichtbaar = NB_MAX_V;
      nbFill(NB_MX, y, NB_AW, NAV_H, C_SURFACE);
      tekst('<', NB_MX + 3, y + (NAV_H - 16) / 2, 2, navScroll > 0 ? C_TEXT : C_TEXT_DARK);
      var rpx = NB_MX + NB_AW + zichtbaar * NB_KW;
      nbFill(rpx, y, NB_AW, NAV_H, C_SURFACE);
      tekst('>', rpx + 3, y + (NAV_H - 16) / 2, 2, (navScroll + zichtbaar < n) ? C_TEXT : C_TEXT_DARK);
      zone(NB_MX, y, NB_AW, NAV_H, function () { return { navScroll: -1 }; });
      zone(rpx, y, NB_AW, NAV_H, function () { return { navScroll: 1 }; });
    } else { appX0 = NB_MX + ((NB_MW - n * NB_KW) / 2 | 0); zichtbaar = n; }
    nbFill(NB_MX, y + 1, NB_MW, NAV_H - 2, C_SURFACE); hl(NB_MX, y, NB_MW, C_SURFACE2);
    for (var vi = 0; vi < zichtbaar; vi++) {
      var ai = navScroll + vi; if (ai >= n) break;
      var it = navMidden[ai], bx = appX0 + vi * NB_KW, act = (it.s === actief && it.s !== SC.LUA), itUit = it.s === SC.LUA;
      if (act) { nbFillActief(bx + 1, y + 1, NB_KW - 2, NAV_H - 2, C_SURFACE2); hl(bx + 4, y, NB_KW - 8, C_CYAN); hl(bx + 4, y + 1, NB_KW - 8, C_CYAN); }
      else { hl(bx + 1, y + 1, NB_KW - 2, C_SURFACE3); vl(bx + 1, y + 1, NAV_H - 2, C_SURFACE3); hl(bx + 1, y + NAV_H - 2, NB_KW - 2, C_NAVBAR); vl(bx + NB_KW - 2, y + 1, NAV_H - 2, C_NAVBAR); }
      var lbl = (it.l || '').substr(0, 16), tw = lbl.length * 6;
      if (tw > NB_KW - 8) { var mc = Math.trunc((NB_KW - 8) / 6); lbl = lbl.substr(0, mc - 1) + '.'; tw = lbl.length * 6; }
      tekst(lbl, bx + ((NB_KW - tw) / 2 | 0), y + (NAV_H - 8) / 2, 1, act ? C_CYAN : itUit ? C_TEXT_DARK : C_TEXT_DIM);
      if (itUit) uitStreep(bx, NB_KW);
      if (vi < zichtbaar - 1) vl(bx + NB_KW - 1, y + 4, NAV_H - 8, C_SURFACE2);
      if (!itUit) zone(bx, y, NB_KW, NAV_H, (function (s) { return function () { return { gaNaar: s }; }; })(it.s));
    }
    vl(NB_R0X - 1, y + 4, NAV_H - 8, C_SURFACE2); vl(NB_R1X - 1, y + 4, NAV_H - 8, C_SURFACE2);
    vl(NB_R2X - 1, y + 4, NAV_H - 8, C_SURFACE2); vl(NB_R3X - 1, y + 4, NAV_H - 8, C_SURFACE2);
    a = sysKnop(NB_R0X, actief === SC.NETWERK, SC.NETWERK, true); navNetwerk(NB_R0X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DARK); uitStreep(NB_R0X, NB_SQ);
    a = sysKnop(NB_R1X, actief === SC.APPS, SC.APPS, true); navStore(NB_R1X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DARK); uitStreep(NB_R1X, NB_SQ);
    a = actief === SC.LOGBOEK;   // LOGBOEK: in de app het volledige logboek (verhalen/foto's), anders het logboekscherm
    if (a) { nbFillActief(NB_LBX + 1, y + 1, NB_LBW - 2, NAV_H - 2, C_SURFACE2); hl(NB_LBX + 3, y, NB_LBW - 6, C_CYAN); hl(NB_LBX + 3, y + 1, NB_LBW - 6, C_CYAN); }
    else nbFill(NB_LBX + 1, y + 1, NB_LBW - 2, NAV_H - 2, C_SURFACE);
    vl(NB_LBX - 1, y + 4, NAV_H - 8, C_SURFACE2); navLogboek(NB_LBX + (NB_LBW >> 1), cy, a ? C_CYAN : C_TEXT_DIM);
    zone(NB_LBX, y, NB_LBW, NAV_H, function () { return { logboek: true }; });
    a = sysKnop(NB_R2X, actief === SC.CONFIG, SC.CONFIG); navConfig(NB_R2X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM, a ? C_SURFACE2 : C_SURFACE);
    a = sysKnop(NB_R3X, actief === SC.INFO, SC.INFO); navInfo(NB_R3X + NB_SQ / 2, cy, a ? C_CYAN : C_TEXT_DIM);
  }

  // ── Iconen op knoppen (screen_main.ino teken_icoon) ────────────────────────
  var I = { HAVEN: 0, ZEILEN: 1, MOTOR: 2, ANKER: 3, LICHT_UIT: 4, LICHT_AAN: 5, LICHT_AUTO: 6, USB: 7, V230: 8, TV: 9, WATER: 10, DEKLICHT: 11, LAMP: 12 };
  function icoon(type, cx, cy, k) {
    switch (type) {
      case I.HAVEN:   // meerpaal op de kade met meertros
        fillRoundRect(cx - 5, cy - 7, 11, 4, 1, k); fillRect(cx - 1, cy - 3, 3, 2, k); fillRect(cx - 3, cy - 1, 7, 7, k); fillRect(cx - 9, cy + 6, 19, 3, k); drawLine(cx - 10, cy + 1, cx - 2, cy - 2, k); break;
      case I.ANKER:   // ring, dwarsstok, schacht, gebogen armen met ankerbladen
        drawCircle(cx, cy - 7, 2, k); hl(cx - 4, cy - 4, 9, k); vl(cx, cy - 5, 14, k); ellipseDraw(cx, cy + 1, 7, 7, 4 | 8, k);
        fillTriangle(cx - 7, cy - 1, cx - 9, cy + 3, cx - 5, cy + 3, k); fillTriangle(cx + 7, cy - 1, cx + 9, cy + 3, cx + 5, cy + 3, k); break;
      case I.ZEILEN:  // mast, grootzeil (achter), kleinere lagere fok (voor), romp
        vl(cx - 1, cy - 9, 15, k); fillTriangle(cx - 2, cy - 8, cx - 2, cy + 3, cx - 9, cy + 3, k); fillTriangle(cx + 1, cy - 5, cx + 1, cy + 3, cx + 7, cy + 3, k);
        hl(cx - 9, cy + 5, 19, k); drawLine(cx - 9, cy + 5, cx - 6, cy + 8, k); drawLine(cx + 9, cy + 5, cx + 6, cy + 8, k); hl(cx - 6, cy + 8, 13, k); break;
      case I.MOTOR:   // driebladige scheepsschroef (zelfde vaste punten als screen_main.ino)
        [[4, -5, 0, -6, 2, -6], [3, 6, 6, 3, 4, 4], [-6, -1, -5, 3, -6, 1]].forEach(function (b) {
          fillTriangle(cx, cy, cx + b[0], cy + b[1], cx + b[2], cy + b[3], k); fillCircle(cx + b[4], cy + b[5], 2, k); });
        fillCircle(cx, cy, 2, k); break;
      case I.LICHT_UIT:
        drawCircle(cx, cy, 7, k); drawLine(cx - 5, cy - 5, cx + 5, cy + 5, k); drawLine(cx - 5, cy + 5, cx + 5, cy - 5, k); break;
      case I.LICHT_AAN:
        fillCircle(cx, cy, 4, k); hl(cx - 8, cy, 4, k); hl(cx + 4, cy, 4, k); vl(cx, cy - 8, 4, k); vl(cx, cy + 4, 4, k);
        drawLine(cx - 5, cy - 5, cx - 3, cy - 3, k); drawLine(cx + 3, cy - 3, cx + 5, cy - 5, k);
        drawLine(cx - 5, cy + 5, cx - 3, cy + 3, k); drawLine(cx + 3, cy + 3, cx + 5, cy + 5, k); break;
      case I.LICHT_AUTO:
        drawCircle(cx, cy, 7, k); drawLine(cx, cy, cx, cy - 5, k); drawLine(cx, cy, cx + 4, cy + 2, k); break;
      case I.USB:
        drawRect(cx - 4, cy - 7, 8, 7, k); vl(cx, cy, 6, k); drawLine(cx, cy + 6, cx - 5, cy + 3, k); drawLine(cx, cy + 6, cx + 5, cy + 3, k);
        fillCircle(cx - 5, cy + 3, 2, k); fillCircle(cx + 5, cy + 3, 2, k); break;
      case I.V230:
        drawLine(cx + 3, cy - 8, cx - 2, cy, k); drawLine(cx - 2, cy, cx + 3, cy, k); drawLine(cx + 3, cy, cx - 4, cy + 8, k); break;
      case I.TV:
        drawRect(cx - 8, cy - 5, 16, 11, k); vl(cx, cy + 6, 3, k); hl(cx - 4, cy + 9, 8, k); break;
      case I.WATER:
        drawLine(cx, cy - 9, cx - 5, cy, k); drawLine(cx, cy - 9, cx + 5, cy, k); drawCircle(cx, cy + 3, 5, k); break;
      case I.DEKLICHT:
        fillTriangle(cx - 7, cy - 4, cx + 7, cy - 4, cx, cy - 10, k); fillCircle(cx, cy - 2, 3, k);
        drawLine(cx, cy + 1, cx, cy + 9, k); drawLine(cx - 2, cy + 1, cx - 7, cy + 8, k); drawLine(cx + 2, cy + 1, cx + 7, cy + 8, k); break;
    }
  }
  function glow(cx, cy, r, kleur, lagen) {
    for (var i = lagen; i > 0; i--) {
      var r_ = (kleur >> 11) & 0x1F, g_ = (kleur >> 5) & 0x3F, b_ = kleur & 0x1F;
      r_ = Math.trunc(r_ * i / (lagen + 1)); g_ = Math.trunc(g_ * i / (lagen + 1)); b_ = Math.trunc(b_ * i / (lagen + 1));
      drawCircle(cx, cy, r + lagen - i + 1, (r_ << 11) | (g_ << 5) | b_);
    }
  }
  function iconLamp(cx, cy, aan, rood, uitKleur) {
    var kleur = aan ? (rood ? C_LIGHT_ON_RED : C_WHITE) : uitKleur, by = cy - 2;
    if (aan) { fillCircle(cx, by, 6, kleur); glow(cx, by, 6, kleur, 2); } else drawCircle(cx, by, 6, kleur);
    vl(cx, by + 5, 3, kleur); hl(cx - 3, by + 8, 6, kleur); hl(cx - 3, by + 10, 6, kleur);
    if (aan) {
      drawLine(cx, by - 8, cx, by - 12, kleur); drawLine(cx - 6, by - 6, cx - 9, by - 9, kleur); drawLine(cx + 6, by - 6, cx + 9, by - 9, kleur);
      drawLine(cx - 8, by, cx - 12, by, kleur); drawLine(cx + 8, by, cx + 12, by, kleur);
    }
  }

  // ── Hoofdscherm (screen_main.ino) ──────────────────────────────────────────
  var BDX = 5, BDY = CONTENT_Y + 5, BDW = 380, BDH = CONTENT_H - 10;
  var CTRL_X = 400, CTRL_W = 400;
  var BOOT_N = 7, BOOT_D = 4, BOOT_BX_OFF = BDX + ((BDW - Math.trunc(120 * BOOT_N / BOOT_D)) >> 1), BOOT_BY_OFF = BDY + 20, BLICHT_R = 12;
  function bootBX(x) { return BOOT_BX_OFF + Math.trunc(x * BOOT_N / BOOT_D); }
  function bootBY(y) { return BOOT_BY_OFF + Math.trunc(y * BOOT_N / BOOT_D); }
  var MKNOP_W = Math.trunc((CTRL_W - 10 - 8) / 2), MKNOP_H = 68, MKNOP_GAP = 8, MKNOP_X1 = CTRL_X + 10, MKNOP_X2 = MKNOP_X1 + MKNOP_W + 8,
      MKNOP_Y1 = CONTENT_Y + 8, MKNOP_Y2 = MKNOP_Y1 + MKNOP_H + MKNOP_GAP;
  var AUTO_CX = MKNOP_X2 - 4, AUTO_CY = MKNOP_Y2 - (MKNOP_GAP >> 1), AUTO_R = 55, AUTO_HALO = AUTO_R + 4;
  var LKNOP_W = Math.trunc((CTRL_W - 11 - 12) / 3), LKNOP_H = 52, LKNOP_X1 = CTRL_X + 11, LKNOP_X2 = LKNOP_X1 + LKNOP_W + 6, LKNOP_X3 = LKNOP_X2 + LKNOP_W + 6,
      LKNOP_Y = MKNOP_Y2 + MKNOP_H + 14;
  var DKNOP_W = LKNOP_W, DKNOP_H = 52, DKNOP_X1 = CTRL_X + 11, DKNOP_Y1 = LKNOP_Y + LKNOP_H + 16, DKNOP_Y2 = DKNOP_Y1 + DKNOP_H + 6, DKNOP_Y3 = DKNOP_Y2 + DKNOP_H + 6;
  var INT_Y = DKNOP_Y2 + DKNOP_H + 8, INT_Y3 = DKNOP_Y3 + DKNOP_H + 8, INT_KNOP_W = 156;

  function catNu() { var u = S.ui || {}; return BK_CATS[(u.cat < BK_CATS.length) ? u.cat : 0] || BK_CATS[0]; }
  function modelNu() { var c = catNu(), u = S.ui || {}; return c.modellen[(u.mod < c.modellen.length) ? u.mod : 0]; }
  function segKleur(id) { return id === 1 ? RGB(120, 140, 170) : id === 2 ? RGB(160, 170, 190) : id === 3 ? C_CYAN : C_TEXT_DIM; }
  function bootPad(seg, kleur) {
    var d = seg, toggle = d.length >= 2 && d[0][0] === d[1][0] && d[0][1] === d[1][1];
    function X(x) { return bootBX(x); } function Y(y) { return bootBY(y); }
    if (toggle) {
      var pen = false, lx = -30000, ly = -30000;
      for (var i = 0; i < d.length; i++) {
        var x = d[i][0], y = d[i][1];
        if (x === lx && y === ly) pen = !pen; else if (pen) drawLine(X(lx), Y(ly), X(x), Y(y), kleur);
        lx = x; ly = y;
      }
    } else for (var j = 0; j + 1 < d.length; j++) drawLine(X(d[j][0]), Y(d[j][1]), X(d[j + 1][0]), Y(d[j + 1][1]), kleur);
  }
  function bootTeken() {
    fillRect(BDX, BDY, BDW, BDH, C_BG);
    var m = modelNu();
    m.segs.forEach(function (s) { bootPad(s[0], segKleur(s[1])); });
    var rk = segKleur(m.raamKleur);
    m.ramen.forEach(function (r) { var rr = Math.trunc(r[2] * BOOT_N / BOOT_D); if (rr < 1) rr = 1; drawCircle(bootBX(r[0]), bootBY(r[1]), rr, rk); });
  }
  function bootSector(cx, cy, r, a0, a1, c) {
    var n = Math.max(3, Math.trunc((a1 - a0) / 12)), da = (a1 - a0) / n;
    for (var i = 0; i < n; i++) {
      var f0 = (a0 + i * da) * (Math.PI / 180), f1 = (a0 + (i + 1) * da) * (Math.PI / 180);
      fillTriangle(cx, cy, cx + Math.trunc(r * Math.cos(f0)), cy + Math.trunc(r * Math.sin(f0)), cx + Math.trunc(r * Math.cos(f1)), cy + Math.trunc(r * Math.sin(f1)), c);
    }
  }
  function lichtIndicator(cx, cy, r, staat, sec, a0, a1) {
    var dr = Math.max(2, Math.trunc(r / 3));
    if (staat === 3) bootSector(cx, cy, r, a0, a1, sec);
    else if (staat === 1) fillCircle(cx, cy, dr, C_LIGHT_COOLING);
    else if (staat === 2) fillCircle(cx, cy, dr, C_LIGHT_PENDING);
    else fillCircle(cx, cy, dr, C_DARK_GRAY);
  }
  function bootLichten() {
    var u = S.ui || {}, lt = u.lt || [0, 0, 0, 0, 0], sa = lt[0], ss = lt[1], s3 = lt[2], sh = lt[3], sn = lt[4];
    var m = modelNu(), L = m.licht, prof = catNu().lp, r = BLICHT_R;
    var mast = (s3 === 3 || sa === 3) ? 3 : (s3 > sa ? s3 : sa);
    var cx = bootBX(L.anker[0]), cy = bootBY(L.anker[1]), dr = Math.max(2, Math.trunc(r / 3));
    if ((prof & 4) && s3 === 3) {
      bootSector(cx, cy, r, 120, 240, C_LIGHT_ON); bootSector(cx, cy, r, 240, 360, C_LIGHT_ON_RED); bootSector(cx, cy, r, 0, 120, C_LIGHT_ON_GRN);
    } else if (sa === 3) fillCircle(cx, cy, r, C_LIGHT_ON);
    else if (mast === 1) fillCircle(cx, cy, dr, C_LIGHT_COOLING);
    else if (mast === 2) fillCircle(cx, cy, dr, C_LIGHT_PENDING);
    else fillCircle(cx, cy, dr, C_DARK_GRAY);
    if (prof & 2) lichtIndicator(bootBX(L.stoom[0]), bootBY(L.stoom[1]), r, ss, C_LIGHT_ON, 240, 480);
    if (prof & 16) lichtIndicator(bootBX(L.hek[0]), bootBY(L.hek[1]), r, sh, C_LIGHT_ON, 120, 240);
    if (prof & 8) {
      var rcx = bootBX(L.naviR[0]), rcy = bootBY(L.naviR[1]), gcx = bootBX(L.naviG[0]), gcy = bootBY(L.naviG[1]);
      if (sn === 3) { bootSector(rcx, rcy, r, 240, 360, C_LIGHT_ON_RED); bootSector(gcx, gcy, r, 0, 120, C_LIGHT_ON_GRN); }
      else { var k = sn === 1 ? C_LIGHT_COOLING : sn === 2 ? C_LIGHT_PENDING : C_DARK_GRAY; fillCircle(rcx, rcy, dr, k); fillCircle(gcx, gcy, dr, k); }
    }
  }
  function maanSymbool(cx, cy, r, fase) {
    var cl = RGB(230, 210, 110), cd = RGB(20, 28, 50), cr = RGB(70, 70, 100);
    fillCircle(cx, cy, r, cd); drawCircle(cx, cy, r, cr);
    if (fase < 0.02 || fase > 0.98) return;
    var fi = (1 - Math.cos(2 * Math.PI * fase)) / 2, wassend = fase < 0.5;
    for (var dy = -r; dy <= r; dy++) {
      var xr = Math.trunc(Math.sqrt(r * r - dy * dy) + 0.5); if (xr === 0) continue;
      var term = xr * (1 - 2 * fi);
      if (wassend) { var sx = Math.trunc(term), len2 = cx + xr - (cx + sx) + 1; if (len2 > 0) hl(cx + sx, cy + dy, len2, cl); }
      else { var ex = Math.trunc(-term), len3 = (cx + ex) - (cx - xr) + 1; if (len3 > 0) hl(cx - xr, cy + dy, len3, cl); }
    }
  }
  function meteoStrip() {
    var u = S.ui || {}, w = u.w || {}, sx = BDX, sh = 56, sy = BDY + BDH - sh, sw = BDW;
    fillRect(sx, sy, sw, sh, C_SURFACE); drawRect(sx, sy, sw, sh, C_SURFACE2);
    var lx = sx + 4, ly = sy + 4;
    if (u.mg) {
      tekst(w.o || '', lx, ly, 1, C_TEXT_DIM);
      tekst(w.t || '', lx, ly + 12, 2, C_TEXT); tekst(DEG + 'C', lx + (w.t || '').length * 12, ly + 12, 1, C_TEXT_DIM);
      tekst('max ', lx, ly + 32, 1, C_TEXT_DIM); tekst((w.tm || '') + DEG, lx + 24, ly + 32, 1, C_TEXT);
      var mx = sx + 100;
      tekst('Wind', mx, ly, 1, C_TEXT_DIM); tekst(w.wr || '', mx, ly + 12, 1, C_TEXT);
      tekst(w.ws || '', mx, ly + 26, 1, C_TEXT_DIM); tekst(w.wm || '', mx, ly + 38, 1, C_TEXT_DIM);
    } else {
      tekst('Waterstand nu', lx, ly, 1, C_TEXT_DIM);
      tekst(w.nu || '', lx, ly + 10, 2, C_CYAN);
      var ax = lx + (w.nu || '').length * 12 + 6, ay = ly + 10 + 8;
      if (w.ri > 0) fillTriangle(ax + 5, ay - 8, ax, ay + 2, ax + 10, ay + 2, C_GREEN);
      else if (w.ri < 0) fillTriangle(ax + 5, ay + 2, ax, ay - 8, ax + 10, ay - 8, RGB(80, 150, 255));
      tekst(w.ri > 0 ? 'opkomend' : (w.ri < 0 ? 'afgaand' : ''), lx, ly + 30, 1, C_TEXT_DIM);
      if (!u.wifi || u.wifi < 2) tekst('geen WiFi', lx, ly + 40, 1, RGB(60, 70, 90));
    }
    var rx = sx + 200;
    tekst('Getij ', rx, ly, 1, C_TEXT_DIM); tekst(w.st || '', rx + 36, ly, 1, C_CYAN);
    maanSymbool(rx + 6, ly + 18, 5, w.mf || 0);
    tekst(w.mn || '', rx + 14, ly + 14, 1, RGB(200, 210, 150));
    var gt = w.gt || [];
    gt.forEach(function (t, i) { tekst(t, rx, ly + 28 + i * 13, 1, t.charAt(0) === 'H' ? C_BLUE : RGB(80, 150, 255)); });
    if (!gt.length) tekst('Geen getijdata', rx, ly + 28, 1, C_TEXT_DIM);
  }
  var VM_ALLE = [
    { naam: 'HAVEN', ic: I.HAVEN, kl: C_HAVEN, modus: 0, bit: 1 }, { naam: 'ZEILEN', ic: I.ZEILEN, kl: C_ZEILEN, modus: 1, bit: 2 },
    { naam: 'MOTOR', ic: I.MOTOR, kl: C_MOTOR, modus: 2, bit: 4 }, { naam: 'ANKER', ic: I.ANKER, kl: C_ANKER, modus: 3, bit: 8 }];
  function modusKnop(x, y, w, h, naam, ic, accent, actief) {
    fillRoundRect(x, y, w, h, KNOP_R, actief ? C_SURFACE2 : C_SURFACE);
    if (actief) { drawRoundRect(x, y, w, h, KNOP_R, accent); drawRoundRect(x + 1, y + 1, w - 2, h - 2, KNOP_R, accent); fillRoundRect(x, y, 5, h, KNOP_R, accent); }
    else drawRoundRect(x, y, w, h, KNOP_R, C_SURFACE2);
    var fg = actief ? accent : C_TEXT_DIM, cx = x + (w >> 1);
    icoon(ic, cx, y + Math.trunc(h * 3 / 8), fg);
    tekst(naam, cx - ((naam.length * 12) >> 1), y + Math.trunc(h * 6 / 8) - 8, 2, fg);
  }
  function pijlpunt(cx, cy, r, graden, kleur) {
    var rad = graden * Math.PI / 180, trad = rad + Math.PI / 2, pX = cx + Math.trunc(r * Math.cos(rad)), pY = cy + Math.trunc(r * Math.sin(rad));
    var tx = Math.trunc(Math.cos(trad) * 9), ty = Math.trunc(Math.sin(trad) * 9), rx = Math.trunc(Math.cos(rad) * 6), ry = Math.trunc(Math.sin(rad) * 6);
    fillTriangle(pX + tx, pY + ty, pX - tx + rx, pY - ty + ry, pX - tx - rx, pY - ty - ry, kleur);
  }
  function autoKnop() {
    var u = S.ui || {}, aan = !!u.auto;
    fillCircle(AUTO_CX, AUTO_CY, AUTO_HALO, C_BG);
    var bg = aan ? C_CYAN : C_SURFACE2, fg = aan ? C_TEXT_DARK : C_TEXT_DIM;
    fillCircle(AUTO_CX, AUTO_CY, AUTO_R, bg);
    drawCircle(AUTO_CX, AUTO_CY, AUTO_R, aan ? C_CYAN : C_SURFACE3); drawCircle(AUTO_CX, AUTO_CY, AUTO_R - 1, aan ? C_CYAN : C_SURFACE3);
    var lx = AUTO_CX - 4 * 6, ly = AUTO_CY - 8;
    tekst('AUTO', lx, ly, 2, fg);
    if (aan) {
      var rr = AUTO_R - 8;
      fillArc(AUTO_CX, AUTO_CY, rr, rr - 3, 25, 155, fg); fillArc(AUTO_CX, AUTO_CY, rr, rr - 3, 205, 335, fg);
      pijlpunt(AUTO_CX, AUTO_CY, rr - 1, 155, fg); pijlpunt(AUTO_CX, AUTO_CY, rr - 1, 335, fg);
    } else {
      var x0 = lx - 6, x1 = lx + 4 * 12 + 6, y0 = ly - 4, y1 = ly + 16 + 4;
      for (var d = -1; d <= 1; d++) { drawLine(x0, y0 + d, x1, y1 + d, C_RED_BRIGHT); drawLine(x0, y1 + d, x1, y0 + d, C_RED_BRIGHT); }
    }
    zones.unshift({ cirkel: true, x: AUTO_CX, y: AUTO_CY, r: AUTO_HALO, fn: function () { return { stuur: { t: 'set_auto', a: aan ? 0 : 1 } }; } });
  }
  function modusKnoppen() {
    tekst('VAARMODUS', MKNOP_X1, CONTENT_Y + 2, 1, C_TEXT_DIM);
    var cxs = [MKNOP_X1, MKNOP_X2, MKNOP_X1, MKNOP_X2], cys = [MKNOP_Y1, MKNOP_Y1, MKNOP_Y2, MKNOP_Y2], mask = catNu().vm, n = 0;
    VM_ALLE.forEach(function (m) {
      if (!(mask & m.bit)) return;
      modusKnop(cxs[n], cys[n], MKNOP_W, MKNOP_H, m.naam, m.ic, m.kl, S.modus === m.modus);
      // Kort: vaarmodus (nogmaals op de actieve = alternatieve verlichting). Lang (HAVEN/ANKER): HAVEN-dashboard,
      // zoals screen_main_lang_indruk() op het toestel.
      zone(cxs[n], cys[n], MKNOP_W, MKNOP_H, function () { return { stuur: { t: 'set_modus', m: m.modus } }; },
           (m.modus === 0 || m.modus === 3) ? function () { return { gaNaar: SC.HAVEN }; } : null);
      n++;
    });
    autoKnop();
  }
  function schakelaarsKnop(x, y, w, h, label, ic, accent, actief) {
    fillRoundRect(x, y, w, h, KNOP_R, actief ? C_SURFACE2 : C_SURFACE);
    if (actief) { drawRoundRect(x, y, w, h, KNOP_R, accent); fillRoundRect(x, y, 5, h, 3, accent); } else drawRoundRect(x, y, w, h, KNOP_R, C_SURFACE2);
    var fg = actief ? accent : C_TEXT_DIM, cy = y + (h >> 1);
    icoon(ic, x + 18, cy, fg); tekst(label, x + 36, cy - 8, 2, fg);
  }
  function lichtKnoppen() {
    tekst('VERLICHTING', LKNOP_X1, LKNOP_Y - 12, 1, C_TEXT_DIM);
    [['UIT', I.LICHT_UIT, C_GRAY, 0, LKNOP_X1], ['AAN', I.LICHT_AAN, C_GREEN, 1, LKNOP_X2], ['AUTO', I.LICHT_AUTO, C_CYAN, 2, LKNOP_X3]].forEach(function (k) {
      schakelaarsKnop(k[4], LKNOP_Y, LKNOP_W, LKNOP_H, k[0], k[1], k[2], S.licht === k[3]);
      zone(k[4], LKNOP_Y, LKNOP_W, LKNOP_H, function () { return { stuur: { t: 'set_licht', l: k[3] } }; });
    });
  }
  function paneelRect(idx, totaal) {
    if (totaal < 1) totaal = 1; if (totaal > 9) totaal = 9;
    var rijen = Math.trunc((totaal + 2) / 3), basis = Math.trunc(totaal / rijen), extra = totaal % rijen, rij = 0, k = 0, pos = 0, cum = 0;
    for (var r = 0; r < rijen; r++) { var rk = basis + (r < extra ? 1 : 0); if (idx < cum + rk) { rij = r; k = rk; pos = idx - cum; break; } cum += rk; }
    var rowW = k * DKNOP_W + (k - 1) * 6, startX = CTRL_X + ((CTRL_W - rowW) >> 1);
    return { x: startX + pos * (DKNOP_W + 6), y: [DKNOP_Y1, DKNOP_Y2, DKNOP_Y3][rij], w: DKNOP_W, h: DKNOP_H };
  }
  function paneelKnop(x, y, w, h, label, ic, aan, mix, kleurRood) {
    fillRoundRect(x, y, w, h, KNOP_R, aan ? C_SURFACE2 : C_SURFACE);
    if (aan) { drawRoundRect(x, y, w, h, KNOP_R, C_CYAN); fillRoundRect(x, y, 5, h, 3, C_CYAN); } else drawRoundRect(x, y, w, h, KNOP_R, C_SURFACE2);
    var fg = aan ? C_CYAN : C_TEXT_DIM, tw = label.length * 12;
    if (ic === I.LAMP) { iconLamp(x + (w >> 1), y + Math.trunc(h * 3 / 8), aan, kleurRood != null ? kleurRood : !!(S.ui && S.ui.ik), fg); tekst(label, x + ((w - tw) >> 1), y + Math.trunc(h * 6 / 8) - 8, 2, fg); }
    else if (ic >= 0) { icoon(ic, x + (w >> 1), y + Math.trunc(h * 3 / 8), fg); tekst(label, x + ((w - tw) >> 1), y + Math.trunc(h * 6 / 8) - 8, 2, fg); }
    else tekst(label, x + ((w - tw) >> 1), y + (h >> 1) - 8, 2, fg);
    if (mix) fillRoundRect(x + 4, y + h - 6, w - 8, 4, 2, C_ORANGE);
  }
  function apparaatKnoppen() {
    tekst('APPARATEN', DKNOP_X1, DKNOP_Y1 - 12, 1, C_TEXT_DIM);
    var lijst = S.paneel || [], totaal = Math.min(9, lijst.length);
    for (var i = 0; i < totaal; i++) {
      var p = lijst[i], r = paneelRect(i, totaal);
      var li = p.ln ? lampItem(p.ln) : null;
      paneelKnop(r.x, r.y, r.w, r.h, (p.lb != null ? p.lb : p.naam) || '', p.ic == null ? -1 : p.ic, p.staat === 2, p.staat === 1, li && li.rood != null ? !!li.rood : null);
      zone(r.x, r.y, r.w, r.h, (function (idx) { return function () { return { stuur: { t: 'paneel_toggle', i: idx } }; }; })(i),
           p.ln ? lampLang(li || { nr: p.ln, naam: p.lb }) : null);
    }
  }
  function interieurStatus() {
    var u = S.ui || {}, y = ((S.paneel || []).length > 6) ? INT_Y3 : INT_Y;
    if (y + 30 > NAV_Y) return;
    var x = CTRL_X + 10, w = CTRL_W - 20, h = 38;
    fillRoundRect(x, y, w, h, 6, C_SURFACE); drawRoundRect(x, y, INT_KNOP_W, h, 6, C_SURFACE3);
    var wit = !!u.iw, rood = !!u.ir, cy = y + (h >> 1);
    fillCircle(x + 18, cy, 10, wit ? C_WHITE : C_DARK_GRAY); fillCircle(x + 46, cy, 10, rood ? C_LIGHT_ON_RED : C_DARK_GRAY);
    if (wit) glow(x + 18, cy, 10, C_WHITE, 2); if (rood) glow(x + 46, cy, 10, C_LIGHT_ON_RED, 2);
    tekst('W', x + 11, cy - 3, 1, wit ? C_TEXT_DARK : C_TEXT_DIM); tekst('R', x + 40, cy - 3, 1, rood ? C_TEXT_DARK : C_TEXT_DIM);
    var im = u.im, txt = im === 1 ? 'INT: WIT' : im === 2 ? 'INT: ROOD' : im === 3 ? 'INT: AUTO' : 'INT: UIT';
    var kl = im === 1 ? C_WHITE : im === 2 ? C_LIGHT_ON_RED : im === 3 ? C_CYAN : C_TEXT_DIM;
    tekst(txt, x + 68, cy - 3, 1, kl);
    zone(x, y, INT_KNOP_W, 38, function () { return { stuur: { t: 'interieur_cyclus' } }; });
    if (u.vic) {
      var vx = x + 156; vl(vx - 4, y + 4, h - 8, C_SURFACE2);
      tekst('ACCU', vx, y + 4, 1, C_TEXT_DIM); tekst('ZON', vx + 72, y + 4, 1, C_TEXT_DIM); tekst('DAG', vx + 140, y + 4, 1, C_TEXT_DIM);
      var vk = u.vic.v ? C_TEXT : C_TEXT_DIM;
      tekst(u.vic.a[0], vx, y + 16, 1, vk); tekst(u.vic.a[1], vx + 72, y + 16, 1, vk); tekst(u.vic.a[2], vx + 140, y + 16, 1, vk);
    }
  }
  function schermMain() {
    fillRect(0, 0, W, H, C_BG);
    statusBarMain();
    for (var i = 0; i < 3; i++) vl(CTRL_X - 2 + i, CONTENT_Y, CONTENT_H, C_SURFACE2);
    bootTeken(); bootLichten(); meteoStrip();
    modusKnoppen(); lichtKnoppen(); apparaatKnoppen(); interieurStatus();
    navBar(SC.MAIN);
  }
  // Schermen die (nog) niet nagebouwd zijn: echte statusbalk + navigatiebalk, het midden is voor de HTML-inhoud
  function schermLeeg(titel, actief) {
    fillRect(0, 0, W, H, C_BG);
    sbSchermTeken(titel, C_CYAN);
    navBar(actief);
  }


  // ── HAVEN-dashboard (screen_haven.ino + haven_achtergrond.ino) ─────────────
  // De achtergrondfoto staat op het apparaat als RGB565-framebuffer; hier is dat een offscreen
  // canvas van 800x480 dat naar RGB565 wordt teruggebracht (zelfde afronding als de JPEG-decoder).
  // foto565 = de foto als RGB565 op precies het formaat van de canvas (W x H): liggend 800x480, staand 320x480
  // (zonder eigen staande foto het middelste stuk, zoals de letterbox op het toestel). Die kopie is alleen nog
  // nodig voor busyheid() en voor de test zonder browser; in de browser ligt de foto zelf in volle resolutie
  // onder de canvas (fotoLaag) en geven de balken/tegels alleen hun tint met dekking door.
  var foto565 = null, fotoLaag = false, FOTO_DOOR = 0x10000;
  function fotoEcht(x, y) {
    if (!foto565 || foto565.length !== W * H) return C_BG;
    if (x < 0) x = 0; else if (x >= W) x = W - 1; if (y < 0) y = 0; else if (y >= H) y = H - 1;
    return foto565[y * W + x];
  }
  function fotoPx(x, y) { return fotoLaag ? FOTO_DOOR : fotoEcht(x, y); }
  function meng(foto, r5d, g6d, b5d, sterkte) {
    if (fotoLaag) return (sterkte + 1) * 0x10000 + ((r5d << 11) | (g6d << 5) | b5d);   // tint met dekking (zie px)
    var fr = (foto >> 11) & 31, fg = (foto >> 5) & 63, fb_ = foto & 31;
    var r = fr + Math.trunc((r5d - fr) * sterkte / 255), g = fg + Math.trunc((g6d - fg) * sterkte / 255), b = fb_ + Math.trunc((b5d - fb_) * sterkte / 255);
    return ((r << 11) | (g << 5) | b) & 0xFFFF;
  }
  function tintHaven(x, y, w, h, kleur, sterkte) {
    var r5 = (kleur >> 11) & 31, g6 = (kleur >> 5) & 63, b5 = kleur & 31;
    for (var ry = 0; ry < h; ry++) for (var rx = 0; rx < w; rx++) px(x + rx, y + ry, meng(fotoPx(x + rx, y + ry), r5, g6, b5, sterkte));
  }
  var HV_GAP = 8, HV_TILE_H = 72, HV_SECTIE_H = 18, HV_START_Y = CONTENT_Y, HV_LIST_BOT = NAV_Y - 8, UI_SB_W = 34, UI_SB_BTN = 40;
  var HV_ALG_GAP_KL = 8, HV_ALG_GAP_GR = 24, HV_BACK_W = 112, HV_BACK_H = 26, HV_BACK_GAP = 8, HV_BACK_X = WEB_ZWART_X - HV_BACK_W - HV_BACK_GAP, HV_BACK_Y = HV_BACK_GAP;
  var HV_CONTENT_UIT = 0, hvScroll = 0, hvMaxScroll = 0;
  S.lampen = { hoofdAanwezig: false, hoofdAan: false, kleur: 0, overrule: -1, items: [] };
  S.huis = [];

  function busyheid(x, y, w, h) {
    var vorige = -1, som = 0, n = 0;
    for (var gy = 0; gy < 4; gy++) {
      var sy = y + Math.trunc(gy * h / 4) + Math.trunc(h / 8);
      for (var gx = 0; gx < 6; gx++) {
        var sx = x + Math.trunc(gx * w / 6) + Math.trunc(w / 12), p = fotoEcht(sx, sy);
        var r5 = (p >> 11) & 31, g6 = (p >> 5) & 63, b5 = p & 31, hd = Math.trunc((r5 * 8 + g6 * 4 + b5 * 8) / 3);
        if (vorige >= 0) { som += Math.abs(hd - vorige); n++; }
        vorige = hd;
      }
    }
    return n > 0 ? Math.trunc(som / n) : 0;
  }
  function sterkteVoor(x, y, w, h, basis, max) {
    var busy = Math.max(0, Math.min(40, busyheid(x, y, w, h)));
    return basis + Math.trunc((max - basis) * busy / 40);
  }
  var hoekFn = null;
  function tegelFrame(x, y, w, h, aan) {
    var st = aan ? sterkteVoor(x, y, w, h, 150, 235) : sterkteVoor(x, y, w, h, 128, 225);
    for (var ry = 0; ry < h; ry++) for (var rx = 0; rx < w; rx++) {
      var p = fotoPx(x + rx, y + ry);
      px(x + rx, y + ry, aan ? meng(p, 10, 63, 10, st) : meng(p, 31, 63, 31, st));
    }
    var r = KNOP_R, hp = hoekFn || fotoPx;   // hoekjes buiten de afronding: weer de originele fotokleur (in de slotkolom: de kolomtint)
    for (var dy = 0; dy < r; dy++) { var cdy = r - dy; for (var dx = 0; dx < r; dx++) { var cdx = r - dx; if (cdx * cdx + cdy * cdy <= r * r) continue;
      px(x + dx, y + dy, hp(x + dx, y + dy)); px(x + w - 1 - dx, y + dy, hp(x + w - 1 - dx, y + dy));
      px(x + dx, y + h - 1 - dy, hp(x + dx, y + h - 1 - dy)); px(x + w - 1 - dx, y + h - 1 - dy, hp(x + w - 1 - dx, y + h - 1 - dy)); } }
    if (aan) { drawRoundRect(x, y, w, h, KNOP_R, C_CYAN); fillRoundRect(x, y, 5, h, 3, C_CYAN); } else drawRoundRect(x, y, w, h, KNOP_R, C_SURFACE2);
  }
  function hvPeertje(cx, cy, r, kleur, aan) {
    var by = cy - 2, h2 = Math.trunc(r / 2);
    if (aan) { fillCircle(cx, by, r, kleur); glow(cx, by, r, kleur, 2); } else drawCircle(cx, by, r, kleur);
    vl(cx, by + r - 1, h2, kleur); hl(cx - h2, by + r + h2 - 2, r, kleur);
    if (aan) {
      var e = r + h2;
      drawLine(cx, by - r - 2, cx, by - e - 2, kleur); drawLine(cx - r, by - h2, cx - e, by - r, kleur); drawLine(cx + r, by - h2, cx + e, by - r, kleur);
      drawLine(cx - e, by, cx - r - 2, by, kleur); drawLine(cx + e, by, cx + r + 2, by, kleur);
    }
  }
  function hvAanSymbool(cx, cy, r, k) {
    var core = Math.trunc(r * 4 / 7);
    fillCircle(cx, cy, core, k); hl(cx - r, cy, r - core, k); hl(cx + core, cy, r - core, k); vl(cx, cy - r, r - core, k); vl(cx, cy + core, r - core, k);
    var d1 = Math.trunc(core * 0.9), d2 = Math.trunc(r * 0.9);
    drawLine(cx - d2, cy - d2, cx - d1, cy - d1, k); drawLine(cx + d1, cy - d1, cx + d2, cy - d2, k);
    drawLine(cx - d2, cy + d2, cx - d1, cy + d1, k); drawLine(cx + d1, cy + d1, cx + d2, cy + d2, k);
  }
  function hvUitSymbool(cx, cy, r, k) {
    drawCircle(cx, cy, r, k); var d = Math.trunc(r * 0.7);
    drawLine(cx - d, cy - d, cx + d, cy + d, k); drawLine(cx - d, cy + d, cx + d, cy - d, k);
  }
  function io_(v, s) { return Math.trunc(v * s + (v >= 0 ? 0.5 : -0.5)); }
  function hvAppIcoon(ic, cx, cy, s, k) {
    var i, d;
    switch (ic) {
      case I.USB: {
        var o2 = Math.max(2, io_(2, s)), o3 = io_(3, s), o4 = io_(4, s), o5 = io_(5, s), o7 = io_(7, s), o9 = io_(9, s);
        var oTri = Math.trunc(io_(5, s) / 2), rZij = Math.max(1, o2 - 1);
        fillCircle(cx, cy + o7, o2, k); vl(cx, cy + o2, o7 - o2, k);
        drawLine(cx, cy + o2, cx - o4, cy - o2, k); vl(cx - o4, cy - o3, o3 - o2, k); fillCircle(cx - o4, cy - o3 - rZij, rZij, k);
        vl(cx, cy - o9, o9 + o2, k); fillTriangle(cx - oTri, cy - o9, cx + oTri, cy - o9, cx, cy - o9 - oTri, k);
        drawLine(cx, cy + o2, cx + o4, cy - o2, k); vl(cx + o4, cy - o5, o5 - o2, k); fillRect(cx + o4 - rZij, cy - o5 - 2 * rZij, 2 * rZij, 2 * rZij, k);
        break;
      }
      case I.V230: {
        var a1 = io_(1, s), a2 = io_(2, s), a3 = io_(3, s), a4 = io_(4, s), a9 = io_(9, s), th = a3;
        var p1x = cx - th, p1y = cy - a9 + 5, p2x = cx + th, p2y = cy - a9, p3x = cx + a1, p3y = cy - a2, p4x = cx + a4, p4y = cy - a2,
            p5x = cx - a2, p5y = cy + a9, p6x = cx - a1, p6y = cy + a2, p7x = cx - a4, p7y = cy + a2;
        var licht = RGB(255, 240, 150), donker = RGB(200, 130, 10);
        fillTriangle(p3x, p3y, p4x, p4y, p5x, p5y, k); fillTriangle(p3x, p3y, p5x, p5y, p6x, p6y, k); fillTriangle(p3x, p3y, p6x, p6y, p7x, p7y, k);
        fillTriangle(p3x, p3y, p7x, p7y, p1x, p1y, k); fillTriangle(p3x, p3y, p1x, p1y, p2x, p2y, k);
        drawLine(p2x, p2y, p3x, p3y, licht); drawLine(p5x, p5y, p6x, p6y, donker);
        break;
      }
      case I.TV: {
        var dik = Math.max(2, io_(2, s)), t3 = io_(3, s), t4 = io_(4, s), t5 = io_(5, s), t7 = io_(7, s), t8 = io_(8, s), t11 = io_(11, s), t16 = io_(16, s), t10 = io_(10, s);
        var bx = cx - t8, by = cy - t5;
        for (d = -1; d <= 1; d++) { drawLine(cx - t3 + d, by, cx - t7 + d, cy - t10, k); drawLine(cx + t3 + d, by, cx + t7 + d, cy - t10, k); }
        for (i = 0; i < dik; i++) drawRect(bx + i, by + i, t16 - 2 * i, t11 - 2 * i, k);
        for (i = 0; i < dik; i++) drawRoundRect(bx + i, by + i, t16 - 2 * i, t11 - 2 * i, t3, k);
        var tvOnder = by + t11, botW = Math.max(6, t16 - 2 * dik - 2), topW = Math.max(4, Math.trunc(botW * 3 / 5)), vTop = tvOnder, vBot = tvOnder + t4;
        fillTriangle(cx - Math.trunc(topW / 2), vTop, cx + Math.trunc(topW / 2), vTop, cx - Math.trunc(botW / 2), vBot, k);
        fillTriangle(cx + Math.trunc(topW / 2), vTop, cx + Math.trunc(botW / 2), vBot, cx - Math.trunc(botW / 2), vBot, k);
        var voetW = botW + t3; for (i = 0; i < dik; i++) hl(cx - Math.trunc(voetW / 2), vBot + i, voetW, k);
        break;
      }
      case I.WATER: {
        var w1 = io_(1, s), w2 = io_(2, s), w5 = io_(5, s), w9 = io_(9, s), dcx = cx, dcy = cy + w2;
        var licht2 = RGB(195, 228, 255), donker2 = RGB(15, 85, 170);
        var buiten = Math.max(w2 + 1, w5 - w1), binnen = Math.max(1, buiten - w2), mid = binnen + Math.trunc((buiten - binnen) / 2), tip = 12;
        var dbr = Math.max(w2 + 1, w5 + w1 - 3);
        fillTriangle(cx, cy - w9, cx - dbr, cy + w2, cx + dbr, cy + w2, k); fillCircle(dcx, dcy, w5, k);
        fillArc(dcx, dcy, buiten, binnen, 195 + tip, 255 - tip, licht2); fillArc(dcx, dcy, buiten, mid, 195, 195 + tip, licht2); fillArc(dcx, dcy, mid, binnen, 255 - tip, 255, licht2);
        fillArc(dcx, dcy, buiten, binnen, 15 + tip, 75 - tip, donker2); fillArc(dcx, dcy, buiten, mid, 15, 15 + tip, donker2); fillArc(dcx, dcy, mid, binnen, 75 - tip, 75, donker2);
        break;
      }
      case I.DEKLICHT: {
        var e7 = io_(7, s), e4 = io_(4, s), e10 = io_(10, s), e3 = io_(3, s), e2 = io_(2, s), e1 = io_(1, s), e9 = io_(9, s), e8 = io_(8, s);
        fillTriangle(cx - e7, cy - e4, cx + e7, cy - e4, cx, cy - e10, k); fillCircle(cx, cy - e2, e3, k);
        drawLine(cx, cy + e1, cx, cy + e9, k); drawLine(cx - e2, cy + e1, cx - e7, cy + e8, k); drawLine(cx + e2, cy + e1, cx + e7, cy + e8, k);
        break;
      }
      default: icoon(ic, cx, cy, k);
    }
  }
  function hvIcoonKleur(ic, std) { return ic === I.WATER ? RGB(70, 165, 255) : ic === I.V230 ? RGB(255, 205, 40) : std; }
  function hvLabel(label, x, y, w, aan) {
    var maxch = Math.trunc((w - 8) / 6); if (label.length > maxch && maxch > 0) label = label.substr(0, maxch);
    tekst(label, x + ((w - label.length * 6) >> 1), y, 1, aan ? C_CYAN : HV_CONTENT_UIT);
  }
  // Lang indrukken op een lampgroep: kleur voor alleen die groep (de webapp toont de keuze, zie lampKleurKies)
  function lampLang(it) { var nr = it.nr, naam = it.naam || ('Lamp ' + it.nr); return function () { return { lampKleur: { nr: nr, naam: naam } }; }; }
  function lampItem(nr) { var l = (S.lampen && S.lampen.items) || []; for (var i = 0; i < l.length; i++) if (l[i].nr === nr) return l[i]; return null; }
  function hvLampTegel(it, x, y, w, h) {
    var aan = !!it.aan; tegelFrame(x, y, w, h, aan);
    iconLamp(x + (w >> 1), y + Math.trunc(h * 3 / 8), aan, it.rood != null ? !!it.rood : !!S.lampen.kleur, HV_CONTENT_UIT);   // eigen kleur per groep
    hvLabel(it.naam || '', x, y + Math.trunc(h * 6 / 8) - 2, w, aan);
  }
  function hvOverigTegel(x, y, w, h) {
    var aan = !!S.lampen.hoofdAan; tegelFrame(x, y, w, h, aan);
    iconLamp(x + (w >> 1), y + Math.trunc(h * 3 / 8), aan, !!S.lampen.kleur, HV_CONTENT_UIT);
    hvLabel('OVERIGE LAMPEN', x, y + Math.trunc(h * 6 / 8) - 2, w, aan);
  }
  function hvToggle(i, km) { return function () { return { stuur: km ? { t: 'kamer_toggle', c: km.c, i: i } : { t: 'huispaneel_toggle', i: i } }; }; }
  // ── SLOTEN-vak (screen_haven.ino _hv_slotvak_teken, .9) + knopinhoud (screen_slot.ino slot_knop_inhoud) ──
  // Lampje: groen = deze login opent zonder code, rood = code nodig. Zonder slotgegevens: alleen de groepsknop.
  function slotKnopInhoud(x, y, w, h, st, let_, direct, naam, tk) {
    var k = slotKleur(st, let_), ts = (naam.length * 12 + 8 <= w && h >= 100) ? 2 : 1, th = 8 * ts;
    var sc = Math.max(1, Math.min(5, Math.trunc((h - th - 17) / 21)));   // 0.2.261231.1: zo groot als past
    while (sc > 1 && 16 * sc > w - 12) sc--;
    var cy = y + 2 + Math.trunc((h - th - 9 - 21 * sc) / 2) + 13 * sc;
    hangslot(x + ((w - 16 * sc) >> 1), cy, st === 3, k, sc);
    var maxc = Math.max(1, Math.trunc((w - 6) / (6 * ts))), t = String(naam).substr(0, maxc);
    tekst(t, x + ((w - t.length * 6 * ts) >> 1), y + h - th - 5, ts, let_ ? k : (tk == null ? C_TEXT : tk));
    var r = w >= 100 ? 6 : 4, lx = x + w - r - 6, ly = y + r + 6;
    fillCircle(lx, ly, r, direct ? C_GREEN : C_RED_BRIGHT); drawCircle(lx, ly, r, C_BLACK);
  }
  // ── SLOTEN (0.2.261230.10): breed = kolom rechts (licht in de themakleur), staand = vak met een rij sloten + een rij zones.
  // Zelfde regels en maten als screen_haven.ino _hv_sl_scan()/_hv_sl_rect(). Items: {id:0 groep | nr | -1 meer | z:zone}.
  // 0.2.261231.1: elke slotknop een vierkant (ook groep en zones). Breed: kolom KOL_W, K naast elkaar; staand: vak w.
  var SL_PAD = 6, SL_PAD_S = 4, KOL_W = W >= 700 ? 180 : 96, SL_K_BREED = KOL_W >= 130 ? 2 : 1;
  var SL_Q_BREED = Math.trunc((KOL_W - (SL_K_BREED + 1) * SL_PAD) / SL_K_BREED);
  function slKStaand(w) { var k = Math.trunc(w / 64); return k < 3 ? 3 : k > 5 ? 5 : k; }
  function slQStaand(w) { var k = slKStaand(w); return Math.trunc((w - (k + 1) * SL_PAD_S) / k); }
  function slotItems(km, breed, staandW) {
    var ui = S.ui || {}, z = km ? (km.z >>> 0) : 0xFFFFFFFF, sl = S.sloten, d = [];
    if (sl && sl.s) d = sl.s.filter(function (x) { return !km || ((z >>> x.z) & 1); });
    var st = km ? (ui.slk | 0) : (ui.sl | 0);
    if (!d.length && !st) return null;
    function groepVan(dd, naam, zid) {
      var g = { id: 0, st: st, w: !!ui.slw, direct: false, naam: naam };
      if (zid != null) g.z = zid;
      if (dd.length) {
        var dicht = dd.filter(function (x) { return x.d; }).length;
        g.st = dicht === 0 ? 1 : dicht === dd.length ? 3 : 2; g.w = dd.some(function (x) { return x.w; });
        g.direct = !!sl.eig || dd.every(function (x) { return x.om; });
      }
      return g;
    }
    var groep = groepVan(d, km ? 'KAMER' : 'ALLES');
    if (!d.length) return { it: [groep], nd: 1 };
    function deur(x) { return { id: x.nr, st: x.d ? 3 : 1, w: !!x.w, direct: !!sl.eig || !!x.om, naam: x.naam || ('slot ' + x.nr) }; }
    var zl = []; d.forEach(function (x) { if (zl.indexOf(x.z) < 0) zl.push(x.z); }); zl.sort(function (a, b) { return a - b; });
    if (zl.length < 2) zl = [];
    var n = d.length, nz = zl.length, plekD, plekZ, K = breed ? SL_K_BREED : slKStaand(staandW || 274);
    if (breed) {
      var besch = (NAV_Y - 6) - (HV_START_Y + 6 + 14), rij = SL_Q_BREED + SL_PAD;
      var tot = Math.max(1, Math.trunc(besch / rij)), rz = 0;
      if (nz) {
        var totZ = Math.max(1, Math.trunc((besch - 14) / rij));
        rz = Math.trunc((nz + K - 1) / K);
        if (totZ < 3) rz = 0; else { if (rz > Math.trunc(totZ / 2)) rz = Math.max(1, Math.trunc(totZ / 2)); tot = totZ; }
      }
      plekZ = rz * K;
      plekD = Math.max(n > 1 ? 2 : 1, (tot - rz) * K);
    } else { plekD = K; plekZ = K; }
    plekD = Math.min(plekD, 20 - Math.min(nz, plekZ));
    var it = [];
    if (n === 1) it.push(deur(d[0]));
    else {
      it.push(groep);
      var toon = n <= plekD - 1 ? n : Math.max(0, plekD - 2);
      for (var i = 0; i < toon; i++) it.push(deur(d[i]));
      if (toon < n) it.push({ id: -1, meer: n - toon });
    }
    var nd = it.length;
    for (var j = 0; j < nz && j < plekZ && it.length < 20; j++) {
      var zz = zl[j], dz = d.filter(function (x) { return x.z === zz; });
      it.push(groepVan(dz, dz[0].zn || (zz ? 'zone ' + zz : 'algemeen'), zz));
    }
    return { it: it, nd: nd };
  }
  // Knoppen van het SLOTEN-vak in de statusbalk (sb-paneel): groep + sloten, zoals vroeger
  function slotVakKnoppen(km, K) { var r = slotItems(km, false); return r ? r.it.slice(0, r.nd) : []; }
  function slotRect(L, i) {
    var nd = L.nd, zn = i >= nd, k = zn ? i - nd : i;
    if (!L.breed) {
      var q = slQStaand(L.w);
      return { x: L.x + SL_PAD_S + k * (q + SL_PAD_S), y: L.y + HV_SECTIE_H + 2 + (zn ? q + SL_PAD_S : 0), w: q, h: q };
    }
    var Q = SL_Q_BREED, K = SL_K_BREED, rw = K * Q + (K - 1) * SL_PAD;
    var x0 = L.x + ((L.w - rw) >> 1), y0 = L.y + 6 + 14;
    if (zn) y0 += Math.trunc((nd + K - 1) / K) * (Q + SL_PAD) + 14;
    return { x: x0 + (k % K) * (Q + SL_PAD), y: y0 + Math.trunc(k / K) * (Q + SL_PAD), w: Q, h: Q };
  }
  function kolPx(x, y) {
    var c = C_CYAN, r5 = (((c >> 11) & 31) + 31) >> 1, g6 = (((c >> 5) & 63) + 63) >> 1, b5 = ((c & 31) + 31) >> 1;
    return meng(fotoPx(x, y), r5, g6, b5, 120);
  }
  function slotKnoppenTeken(L, km, zoneFn) {
    var lang = function () { return { slotLang: true }; };
    if (L.breed) hoekFn = kolPx;
    L.it.forEach(function (b, i) {
      var r = slotRect(L, i);
      tegelFrame(r.x, r.y, r.w, r.h, false);
      if (b.id < 0) {
        var t = '+' + b.meer; tekst(t, r.x + ((r.w - t.length * 12) >> 1), r.y + (r.h >> 1) - 14, 2, C_TEXT);
        tekst('MEER', r.x + ((r.w - 24) >> 1), r.y + (r.h >> 1) + 8, 1, HV_CONTENT_UIT);
        zoneFn(r.x, r.y, r.w, r.h, lang, lang);
        return;
      }
      slotKnopInhoud(r.x, r.y, r.w, r.h, b.st, b.w, b.direct, b.naam, HV_CONTENT_UIT);
      var nr = b.z != null ? -b.z - 1 : b.id;
      zoneFn(r.x, r.y, r.w, r.h, function () { return { slotTik: { k: km ? 1 : 0, nr: nr } }; }, lang);
    });
    hoekFn = null;
  }
  // Breed: de kolom helemaal rechts over de volle hoogte. Geeft de breedte die hij inneemt (0 = geen sloten).
  function slotKolomBreedte(km) { return slotItems(km, true) ? KOL_W + HV_GAP : 0; }
  function slotKolom(km, zoneFn) {
    var r = slotItems(km, true); if (!r) return;
    var L = { breed: true, x: W - KOL_W, y: HV_START_Y, w: KOL_W, it: r.it, nd: r.nd };
    for (var yy = HV_START_Y; yy < NAV_Y; yy++) for (var xx = L.x; xx < W; xx++) px(xx, yy, kolPx(xx, yy));
    for (var y2 = HV_START_Y; y2 < NAV_Y; y2++) px(L.x, y2, C_CYAN);
    tekst(km ? 'SLOTEN - KAMER' : 'SLOTEN', L.x + SL_PAD + 2, HV_START_Y + 8, 1, HV_CONTENT_UIT);
    if (r.it.length > r.nd) tekst('ZONES', L.x + SL_PAD + 2, slotRect(L, r.nd).y - 12, 1, HV_CONTENT_UIT);
    slotKnoppenTeken(L, km, zoneFn);
  }
  // Staand: vak bovenaan (rij sloten + rij zones). Geeft de hoogte incl. tussenruimte.
  function slotVakHoogte(km, w) { var r = slotItems(km, false, w), q = slQStaand(w); return r ? HV_SECTIE_H + q + SL_PAD_S + (r.it.length > r.nd ? q + SL_PAD_S : 0) + 2 + HV_GAP : 0; }
  function slotVak(x0, y, w, km, zoneFn) {
    var r = slotItems(km, false, w); if (!r) return 0;
    var q = slQStaand(w), L = { breed: false, x: x0, y: y, w: w, it: r.it, nd: r.nd };
    var VH = HV_SECTIE_H + q + SL_PAD_S + (r.it.length > r.nd ? q + SL_PAD_S : 0) + 2;
    drawRoundRect(x0, y, w, VH, 10, C_TEXT_DIM); drawRoundRect(x0 + 1, y + 1, w - 2, VH - 2, 9, C_TEXT_DIM);
    tekst(km ? 'SLOTEN - KAMER' : (r.it.length > r.nd ? 'SLOTEN / ZONES' : 'SLOTEN'), x0 + 10, y + 6, 1, C_TEXT);
    slotKnoppenTeken(L, km, zoneFn);
    return VH + HV_GAP;
  }
  function hvInstTegel(x, y, w, h) {
    tegelFrame(x, y, w, h, false);
    var g = w >= 90 ? 3 : 2; tekst('+', x + ((w - 6 * g) >> 1), y + (h >> 1) - 8 * g + 2, g, HV_CONTENT_UIT);
    tekst('KAMER', x + ((w - 30) >> 1), y + h - 26, 1, HV_CONTENT_UIT); tekst('INSTELLEN', x + ((w - 54) >> 1), y + h - 15, 1, HV_CONTENT_UIT);
  }
  function hvPaneelTegel(p, x, y, w, h) {
    var aan = p.staat === 2, mix = p.staat === 1; tegelFrame(x, y, w, h, aan);
    var fg = aan ? C_CYAN : HV_CONTENT_UIT, lbl = p.lb != null ? p.lb : (p.naam || ''), ic = p.ic == null ? -1 : p.ic;
    if (ic >= 0) {
      var sc = Math.max(1.2, Math.min(4.5, Math.min(w, h) / 32));
      hvAppIcoon(ic, x + (w >> 1), y + Math.trunc(h * 2 / 5), sc, hvIcoonKleur(ic, fg));
      tekst(lbl, x + ((w - lbl.length * 6) >> 1), y + h - 16, 1, fg);
    } else tekst(lbl, x + ((w - lbl.length * 12) >> 1), y + (h >> 1) - 8, 2, fg);
    if (mix) fillRoundRect(x + 4, y + h - 6, w - 8, 4, 2, C_ORANGE);
  }
  function scrollbarTeken(x, y, h, scroll, maxScroll) {
    if (maxScroll <= 0) return;
    var btn = Math.min(UI_SB_BTN, h >> 1);
    fillRect(x, y, UI_SB_W, h, C_SURFACE2);
    fillRoundRect(x + 2, y + 2, UI_SB_W - 4, btn - 4, 4, C_SURFACE3); fillRoundRect(x + 2, y + h - btn + 2, UI_SB_W - 4, btn - 4, 4, C_SURFACE3);
    tekst('^', x + ((UI_SB_W - 12) >> 1), y + ((btn - 16) >> 1), 2, C_TEXT); tekst('v', x + ((UI_SB_W - 12) >> 1), y + h - btn + ((btn - 16) >> 1), 2, C_TEXT);
    var track = h - 2 * btn;
    if (track > 0) {
      var th = Math.max(14, Math.trunc(track * track / (track + maxScroll))), ty = y + btn + Math.trunc((track - th) * scroll / maxScroll);
      fillRoundRect(x + 5, ty, UI_SB_W - 10, th, 4, C_CYAN);
    }
  }
  // Welke foto: de eigen webapp-foto voor deze richting (S.fotoStaand / S.fotoLiggend, gezet door de pagina) of
  // anders de HAVEN-foto van de boordcomputer. fotoLaag = de foto in volle resolutie onder de canvas.
  function havenFotoLaden() {
      var url = (STAAND ? S.fotoStaand : S.fotoLiggend) || (S.ui && S.ui.hf);
      if (url) laadFoto(url, function () { if (opties.opnieuw) opties.opnieuw(); });
      foto565Klaar();
      fotoLaag = !!(hoogRes && fotoNu && fotoNu.img);
  }
  function schermHaven() {
    havenFotoLaden();
    fillRect(0, 0, W, H, C_BG);
    // achtergrondfoto over het hele scherm (de balken tinten er straks overheen)
    for (var i = 0; i < W * H; i++) fb[i] = fotoLaag ? 0 : LUT[fotoEcht(i % W, (i / W) | 0)];
    tintFn = tintHaven;
    var ui = S.ui || {}, km = null;
    if (ui.km && S.kamers && S.kamers.k) S.kamers.k.forEach(function (k) { if (k.c === S.kamers.eigen) km = k; });
    var SWS = 76, swX = HV_BACK_X - 2 * SWS - 8;
    sbBasis(); huisnaam(swX);   // geen titel "HAVEN": de scheepsnaam (0.2.261129.17)
    // "< TERUG"-knop (ui_knop)
    fillRoundRect(HV_BACK_X, HV_BACK_Y, HV_BACK_W, HV_BACK_H, KNOP_R, C_SURFACE2);
    tekst('< TERUG', HV_BACK_X + ((HV_BACK_W - 7 * 12) >> 1), HV_BACK_Y + ((HV_BACK_H - 16) >> 1), 2, C_TEXT_DIM);
    zone(HV_BACK_X, 0, HV_BACK_W + HV_BACK_GAP, SB_H, function () { return { gaNaar: SC.MAIN }; });
    // Wisselknop KAMER | HUIS (screen_haven.ino haven_wissel_teken)
    fillRoundRect(swX, HV_BACK_Y, 2 * SWS, HV_BACK_H, 6, C_SURFACE2); drawRoundRect(swX, HV_BACK_Y, 2 * SWS, HV_BACK_H, 6, C_CYAN);
    ['KAMER', 'HUIS'].forEach(function (l, i) {
      var act = (i === 0) === !!ui.km, sx = swX + i * SWS;
      if (act) fillRoundRect(sx + 2, HV_BACK_Y + 2, SWS - 4, HV_BACK_H - 4, 4, C_CYAN);
      tekst(l, sx + ((SWS - l.length * 12) >> 1), HV_BACK_Y + ((HV_BACK_H - 16) >> 1), 2, act ? C_BLACK : C_TEXT_DIM);
      zone(sx, 0, SWS, SB_H, function () { return { stuur: { t: 'kamer_modus', k: i === 0 ? 1 : 0 } }; });
    });

    // screen_haven.ino _hv_kolommen(): verlichting links (minstens 300 als het past), apparaten midden, sloten rechts
    var kolW = slotKolomBreedte(ui.km ? km : null), vrij = W - UI_SB_W - 24 - kolW, colW = Math.trunc(vrij / 2);
    if (kolW && colW < 300 && vrij - 300 >= 3 * 70) colW = 300;
    var colR = vrij - colW, rightX = 8 + colW + HV_GAP, sbX = W - UI_SB_W - kolW;
    var cols = Math.max(1, Math.min(2, Math.trunc(colW / 150))), tileW = Math.trunc((colW - (cols - 1) * HV_GAP) / cols);
    var y0 = HV_START_Y - hvScroll;
    var lampen = (S.lampen.items || []).filter(function (l) { return !ui.km || (km && km.l.indexOf(l.nr) >= 0); }), huis = ui.km ? (km ? km.a : []) : (S.huis || []);
    var licht = [], apps = [];
    huis.forEach(function (p, i) { if (p.ic === I.LAMP) return; if (p.licht) licht.push({ p: p, i: i }); else apps.push({ p: p, i: i }); });
    if (ui.km) apps.push({ inst: true });
    var hoofd = S.lampen.hoofdAanwezig && (!ui.km || (km && km.ov));
    var totaal = lampen.length + licht.length + (hoofd ? 1 : 0);

    // VERLICHTING — ALGEMEEN
    if (y0 + HV_SECTIE_H > HV_START_Y && y0 < HV_LIST_BOT) tekst('VERLICHTING - ALGEMEEN', 8, y0 + 4, 1, C_TEXT_DIM);
    var sq = Math.trunc((colW - 2 * HV_ALG_GAP_KL - HV_ALG_GAP_GR) / 4), rowY = y0 + HV_SECTIE_H;
    var bx = [8, 0, 0, 0]; bx[1] = bx[0] + sq + HV_ALG_GAP_KL; bx[2] = bx[1] + sq + HV_ALG_GAP_GR; bx[3] = bx[2] + sq + HV_ALG_GAP_KL;
    if (!(rowY + sq <= HV_START_Y || rowY >= HV_LIST_BOT)) {
      var ov = S.lampen.overrule, kl = !!S.lampen.kleur, r = Math.max(4, Math.trunc(sq / 5));
      tegelFrame(bx[0], rowY, sq, sq, ov === 0); hvPeertje(bx[0] + (sq >> 1), rowY + (sq >> 1), r, C_WHITE, !kl);
      tegelFrame(bx[1], rowY, sq, sq, ov === 1); hvPeertje(bx[1] + (sq >> 1), rowY + (sq >> 1), r, C_LIGHT_ON_RED, kl);
      tegelFrame(bx[2], rowY, sq, sq, false); hvAanSymbool(bx[2] + (sq >> 1), rowY + (sq >> 1), Math.max(4, Math.trunc(sq / 4)), C_GREEN);
      tegelFrame(bx[3], rowY, sq, sq, false); hvUitSymbool(bx[3] + (sq >> 1), rowY + (sq >> 1), Math.max(4, Math.trunc(sq / 4)), HV_CONTENT_UIT);
      zone(bx[0], rowY, sq, sq, function () { return { stuur: { t: 'interieur_kleur', rood: 0 } }; });
      zone(bx[1], rowY, sq, sq, function () { return { stuur: { t: 'interieur_kleur', rood: 1 } }; });
      zone(bx[2], rowY, sq, sq, function () { return { stuur: { t: 'lamp_alles', aan: 1 } }; });
      zone(bx[3], rowY, sq, sq, function () { return { stuur: { t: 'lamp_alles', aan: 0 } }; });
    }
    var gridTop = rowY + sq + 10;
    for (var t = 0; t < totaal; t++) {
      var tx = 8 + (t % cols) * (tileW + HV_GAP), ty = gridTop + Math.trunc(t / cols) * (HV_TILE_H + HV_GAP);
      if (ty + HV_TILE_H <= HV_START_Y || ty >= HV_LIST_BOT) continue;
      if (t < lampen.length) { hvLampTegel(lampen[t], tx, ty, tileW, HV_TILE_H); zone(tx, ty, tileW, HV_TILE_H, (function (nr) { return function () { return { stuur: { t: 'lamp_toggle', nr: nr } }; }; })(lampen[t].nr), lampLang(lampen[t])); }
      else if (t < lampen.length + licht.length) { var lp = licht[t - lampen.length]; hvPaneelTegel(lp.p, tx, ty, tileW, HV_TILE_H); zone(tx, ty, tileW, HV_TILE_H, hvToggle(lp.i, km)); }
      else { hvOverigTegel(tx, ty, tileW, HV_TILE_H); zone(tx, ty, tileW, HV_TILE_H, function () { return { stuur: { t: 'interieur_toggle' } }; }); }
    }
    var rijen = Math.trunc((totaal + cols - 1) / cols), hLinks = (gridTop - y0) + rijen * (HV_TILE_H + HV_GAP);

    // APPARATEN in het midden (zoveel rijen als nodig, max 3); SLOTEN-kolom rechts
    var aRij = Math.max(1, Math.min(3, Math.trunc((apps.length + 2) / 3)));
    var aGrid = HV_START_Y + HV_SECTIE_H, aSqW = Math.trunc((colR - 8 - 2 * HV_GAP) / 3), aSqH = Math.trunc(((HV_LIST_BOT - aGrid) - (aRij - 1) * HV_GAP) / aRij), aSq = Math.min(aSqW, aSqH);
    if (apps.length) tekst('APPARATEN', rightX, aGrid - HV_SECTIE_H + 4, 1, C_TEXT_DIM);
    for (var a = 0; a < Math.min(apps.length, aRij * 3); a++) {
      var ax = rightX + (a % 3) * (aSq + HV_GAP), ay = aGrid + Math.trunc(a / 3) * (aSq + HV_GAP);
      if (apps[a].inst) { hvInstTegel(ax, ay, aSq, aSq); continue; }
      hvPaneelTegel(apps[a].p, ax, ay, aSq, aSq);
      zone(ax, ay, aSq, aSq, hvToggle(apps[a].i, km));
    }
    slotKolom(ui.km ? km : null, zone);
    hvMaxScroll = Math.max(0, (HV_START_Y + hLinks) - HV_LIST_BOT);
    hvScroll = Math.max(0, Math.min(hvScroll, hvMaxScroll));
    scrollbarTeken(sbX, HV_START_Y, HV_LIST_BOT - HV_START_Y, hvScroll, hvMaxScroll);
    if (hvMaxScroll > 0) {
      zones.unshift({ x: sbX, y: HV_START_Y, w: UI_SB_W, h: HV_LIST_BOT - HV_START_Y, fn: function () { return null; } });
      zones.unshift({ x: sbX, y: HV_START_Y, w: UI_SB_W, h: UI_SB_BTN, fn: function () { return { hvScroll: -30 }; } });
      zones.unshift({ x: sbX, y: HV_LIST_BOT - UI_SB_BTN, w: UI_SB_W, h: UI_SB_BTN, fn: function () { return { hvScroll: 30 }; } });
    }
    navBar(SC.HAVEN);
    tintFn = null;
  }
  // ── STAAND (SCREEN_SMALL in de firmware: nav_bar.ino, screen_main.ino pico_*, screen_haven.ino _hvs_*) ──
  function SCY(v) { return Math.trunc(v * H / 320); }   // UI_SCY: referentie 240x320
  var ST_WEB_W = 24;
  function stKlokX() { return W - 34; }
  function stWebX() { return stKlokX() - 4 - 3 * ST_WEB_W; }   // zwart vlak: 3 webapp-iconen + klok
  function sbStaand(titel, kleur) {
    var ui = S.ui || {}, kx = stKlokX(), wx = stWebX(), cy = SB_H >> 1;
    nbFill(0, 0, W, SB_H, C_STATUSBAR, 165); hl(0, SB_H - 1, W, C_SURFACE2);
    fillRect(wx, 0, W - wx, SB_H, C_BLACK);
    volschermIcoon(wx + 12, cy); syncIcoon(wx + 36, cy); slotIcoon(wx + 60, cy + 1);
    zone(wx, 0, ST_WEB_W, SB_H, function () { return { volscherm: true }; });
    zone(wx + ST_WEB_W, 0, ST_WEB_W, SB_H, function () { return { sync: true }; });
    zone(wx + 2 * ST_WEB_W, 0, ST_WEB_W, SB_H, function () { return { slot: true }; });
    fillCircle(8, cy, 3, (ui.wifi | 0) === 2 ? C_GREEN : RGB(80, 90, 100));
    tekst(ui.tijd || S.klok || '', kx, (SB_H - 8) >> 1, 1, C_TEXT);
    if (titel) tekst(titel, 16, (SB_H - 8) >> 1, 1, kleur);
    return wx;
  }
  function navStaand(actief) {
    var y = NAV_Y, cy = y + (NAV_H >> 1), SQ = NAV_H, AW = 14, MX = 2 * SQ, MW = W - 4 * SQ, IW = Math.trunc((MW - 2 * AW) / 2), MAXV = 2;
    nbFill(0, y, W, NAV_H, C_NAVBAR, 165); hl(0, y, W, C_SURFACE2);
    function knop(x, act, doel) {
      fillRect(x + 1, y + 1, SQ - 2, NAV_H - 2, act ? C_SURFACE2 : C_SURFACE);
      if (act) { hl(x + 3, y, SQ - 6, C_CYAN); hl(x + 3, y + 1, SQ - 6, C_CYAN); }
      zone(x, y, SQ, NAV_H, function () { return { gaNaar: doel === 'home' ? homeScherm() : doel }; });
      return act;
    }
    var a;
    a = knop(0, actief === SC.MAIN || actief === SC.HAVEN, 'home'); navPaneel(SQ >> 1, cy, a ? C_CYAN : C_TEXT_DIM); vl(SQ - 1, y + 2, NAV_H - 4, C_SURFACE2);
    a = knop(SQ, actief === SC.IO, SC.IO); navIO(SQ + (SQ >> 1), cy, a ? C_CYAN : C_TEXT_DIM); vl(2 * SQ - 1, y + 2, NAV_H - 4, C_SURFACE2);
    var rx = W - 2 * SQ;
    a = knop(rx, actief === SC.CONFIG, SC.CONFIG); navConfig(rx + (SQ >> 1), cy, a ? C_CYAN : C_TEXT_DIM, a ? C_SURFACE2 : C_SURFACE); vl(rx - 1, y + 2, NAV_H - 4, C_SURFACE2);
    rx = W - SQ;
    a = knop(rx, actief === SC.INFO, SC.INFO); navInfo(rx + (SQ >> 1), cy, a ? C_CYAN : C_TEXT_DIM); vl(rx - 1, y + 2, NAV_H - 4, C_SURFACE2);
    // Midden: METEO, VICTRON, (BERICHT), apps, NETWERK, APPS — volgorde van nav_midden_bouwen() op een staand scherm
    var ing = !!(S.web || {}).ing, mid = [{ s: SC.METEO }, { s: SC.VICTRON }];
    ((S.ui && S.ui.nav) || []).forEach(function (it) { if (it.s !== SC.BERICHT && it.s !== SC.LOGBOEK) mid.push(it); });
    if (!ing) mid.splice(2, 0, { s: SC.BERICHT });
    mid.push({ s: SC.NETWERK }); mid.push({ s: SC.APPS }); mid.push({ s: SC.LOGBOEK });   // LOGBOEK tussen APPS en CONFIG
    var n = mid.length;
    if (navScroll > Math.max(0, n - MAXV)) navScroll = Math.max(0, n - MAXV);
    fillRect(MX, y + 1, MW, NAV_H - 2, C_SURFACE); hl(MX, y, MW, C_SURFACE2);
    tekst('<', MX + 3, y + ((NAV_H - 8) >> 1), 1, navScroll > 0 ? C_TEXT : C_TEXT_DARK); vl(MX + AW - 1, y + 2, NAV_H - 4, C_SURFACE2);
    var rp = MX + MW - AW;
    tekst('>', rp + 3, y + ((NAV_H - 8) >> 1), 1, navScroll + MAXV < n ? C_TEXT : C_TEXT_DARK); vl(rp - 1, y + 2, NAV_H - 4, C_SURFACE2);
    zone(MX, y, AW, NAV_H, function () { return { navScroll: -1 }; });
    zone(rp, y, AW, NAV_H, function () { return { navScroll: 1 }; });
    for (var vi = 0; vi < MAXV; vi++) {
      var ai = navScroll + vi; if (ai >= n) break;
      var it = mid[ai], bx = MX + AW + vi * IW, icx = bx + (IW >> 1);
      var uit = it.s === SC.NETWERK || it.s === SC.APPS || it.s === SC.LUA;   // alleen op de boordcomputer zelf
      var act = !uit && it.s === actief, bg = act ? C_SURFACE2 : C_SURFACE, k = act ? C_CYAN : uit ? C_TEXT_DARK : C_TEXT_DIM;
      if (act) { fillRect(bx + 1, y + 1, IW - 2, NAV_H - 2, C_SURFACE2); hl(bx + 2, y, IW - 4, C_CYAN); hl(bx + 2, y + 1, IW - 4, C_CYAN); }
      if (it.s === SC.METEO) navMeteo(icx, cy);
      else if (it.s === SC.VICTRON) navSolar(icx, cy, k);
      else if (it.s === SC.NETWERK) navNetwerk(icx, cy, k);
      else if (it.s === SC.APPS) navStore(icx, cy, k);
      else if (it.s === SC.LOGBOEK) navLogboek(icx, cy, k);
      else if (it.s === SC.BERICHT) tekst('BERICHT', icx - 18, cy - 4, 1, k);
      else { var lb = (it.l || '').substr(0, 8); tekst(lb, icx - lb.length * 3, cy - 4, 1, k); }
      if (uit) { drawLine(bx + 8, y + NAV_H - 8, bx + IW - 8, y + 8, C_DARK_GRAY); drawLine(bx + 9, y + NAV_H - 8, bx + IW - 7, y + 8, C_DARK_GRAY); }
      else zone(bx, y, IW, NAV_H, (function (sc) { return function () { return sc === SC.LOGBOEK ? { logboek: true } : { gaNaar: sc }; }; })(it.s));
      if (vi < MAXV - 1 && ai + 1 < n) vl(bx + IW - 1, y + 2, NAV_H - 4, C_SURFACE2);
    }
  }
  function schermLeegStaand(titel, actief) {
    fillRect(0, 0, W, H, C_BG);
    sbStaand(titel, C_CYAN);
    navStaand(actief);
  }
  // Statusbalk met de scheepsnaam (pico_status_bar_teken)
  function sbStaandNaam(rechts) {
    var wx = sbStaand(null), naam = S.bootnaam || '';
    if (rechts == null) rechts = wx;
    if (naam && huisnaam(rechts, 16, wx)) return wx;
    var t = naam || S.versie || '';
    tekst(t, (W - t.length * 6) >> 1, (SB_H - 8) >> 1, 1, naam ? C_TEXT : C_TEXT_DIM);
    return wx;
  }
  // ── Vaarpaneel staand (screen_main.ino pico_*: links de boot, rechts vaarmodus/AUTO/licht, onderaan de apparaten) ──
  function schermMainStaand() {
    var u = S.ui || {}, LW = Math.trunc(W * 3 / 4), RX = LW, RW = W - LW;
    var MX = RX + 4, MW = RW - 8, MH = SCY(38), AH = SCY(18), LH = SCY(22), DH = SCY(34), DY = NAV_Y - 4 - DH;
    function MY(i) { return CONTENT_Y + 4 + i * (MH + 4); }
    var AY = MY(4) + 4, LY = AY + AH + 4;
    fillRect(0, 0, W, H, C_BG);
    sbStaandNaam();
    vl(RX - 1, CONTENT_Y, DY - CONTENT_Y, C_SURFACE2);
    hl(0, DY - 2, W, C_SURFACE2);
    // Boot: schaal LW/120 (2:1 op 320 px breed), zelfde tekencode als liggend
    var bewaar = [BOOT_N, BOOT_D, BOOT_BX_OFF, BOOT_BY_OFF, BLICHT_R], sc = Math.max(1, Math.trunc(LW / 120));
    BOOT_N = sc; BOOT_D = 1; BOOT_BX_OFF = (LW - 120 * sc) >> 1; BOOT_BY_OFF = CONTENT_Y + 10; BLICHT_R = Math.max(4, sc * 4);
    var m = modelNu();
    m.segs.forEach(function (sg) { bootPad(sg[0], segKleur(sg[1])); });
    var rk = segKleur(m.raamKleur);
    m.ramen.forEach(function (r) { var rr = Math.max(1, r[2] * sc); drawCircle(bootBX(r[0]), bootBY(r[1]), rr, rk); });
    bootLichten();
    BOOT_N = bewaar[0]; BOOT_D = bewaar[1]; BOOT_BX_OFF = bewaar[2]; BOOT_BY_OFF = bewaar[3]; BLICHT_R = bewaar[4];
    // Vaarmodus (alleen de modi van dit boottype), gestapeld
    var mask = catNu().vm, c = 0;
    VM_ALLE.forEach(function (vm) {
      if (!(mask & vm.bit)) return;
      var y = MY(c++), act = S.modus === vm.modus, fg = act ? vm.kl : C_TEXT_DIM, mx = MX + (MW >> 1);
      fillRoundRect(MX, y, MW, MH, 3, act ? C_SURFACE2 : C_SURFACE);
      if (act) { drawRoundRect(MX, y, MW, MH, 3, vm.kl); fillRect(MX, y, 3, MH, vm.kl); } else drawRoundRect(MX, y, MW, MH, 3, C_SURFACE2);
      icoon(vm.ic, mx, y + 13, fg);
      tekst(vm.naam, mx - vm.naam.length * 3, y + 26, 1, fg);
      zone(MX, y, MW, MH, function () { return { stuur: { t: 'set_modus', m: vm.modus } }; },
           (vm.modus === 0 || vm.modus === 3) ? function () { return { gaNaar: SC.HAVEN }; } : null);
    });
    // AUTO
    var au = !!u.auto;
    fillRoundRect(MX, AY, MW, AH, 3, au ? C_CYAN : C_SURFACE); drawRoundRect(MX, AY, MW, AH, 3, au ? C_CYAN : C_SURFACE2);
    tekst('AUTO', MX + ((MW - 24) >> 1), AY + ((AH - 8) >> 1), 1, au ? C_TEXT_DARK : C_TEXT_DIM);
    zone(MX, AY, MW, AH, function () { return { stuur: { t: 'set_auto', a: au ? 0 : 1 } }; });
    // Verlichting: één knop die rondgaat UIT → AAN → AUTO
    var L = S.licht === 1 ? ['AAN', I.LICHT_AAN, C_GREEN] : S.licht === 2 ? ['AUTO', I.LICHT_AUTO, C_CYAN] : ['UIT', I.LICHT_UIT, C_GRAY];
    fillRoundRect(MX, LY, MW, LH, 3, C_SURFACE); drawRoundRect(MX, LY, MW, LH, 3, L[2]);
    icoon(L[1], MX + 12, LY + (LH >> 1), L[2]); tekst(L[0], MX + 23, LY + (LH >> 1) - 4, 1, L[2]);
    zone(MX, LY, MW, LH, function () { return { stuur: { t: 'set_licht', l: S.licht === 0 ? 1 : S.licht === 1 ? 2 : 0 } }; });
    // Apparaten: één rij over de hele breedte
    var lijst = S.paneel || [], tot = lijst.length;
    if (tot > 0) {
      var bw = Math.trunc((W - 8 - (tot - 1) * 4) / tot);
      lijst.forEach(function (p, i) {
        var bx = 4 + i * (bw + 4), aan = p.staat === 2, mix = p.staat === 1, fg = aan ? C_CYAN : C_TEXT_DIM;
        var lab = ((p.lb != null ? p.lb : p.naam) || '').substr(0, 15), tw = lab.length * 6, ic = p.ic == null ? -1 : p.ic;
        fillRoundRect(bx, DY, bw, DH, 4, aan ? C_SURFACE2 : C_SURFACE); drawRoundRect(bx, DY, bw, DH, 4, aan ? C_CYAN : C_SURFACE2);
        var li = p.ln ? lampItem(p.ln) : null;
        if (ic === I.LAMP) { iconLamp(bx + (bw >> 1), DY + 11, aan, li && li.rood != null ? !!li.rood : !!u.ik, fg); tekst(lab, bx + ((bw - tw) >> 1), DY + DH - 9, 1, fg); }
        else if (ic >= 0) { icoon(ic, bx + (bw >> 1), DY + 11, fg); tekst(lab, bx + ((bw - tw) >> 1), DY + DH - 9, 1, fg); }
        else tekst(lab, bx + ((bw - tw) >> 1), DY + (DH >> 1) - 4, 1, fg);
        if (mix) fillRect(bx + 2, DY + DH - 4, bw - 4, 3, C_ORANGE);
        zone(bx, DY, bw, DH, function () { return { stuur: { t: 'paneel_toggle', i: i } }; }, p.ln ? lampLang(li || { nr: p.ln, naam: p.lb }) : null);
      });
    }
    navStaand(SC.MAIN);
  }
  // ── Huispaneel staand (screen_haven.ino, SCREEN_SMALL): één kolom die scrolt ──
  function schermHavenStaand() {
    havenFotoLaden();
    for (var yy = 0; yy < H; yy++) for (var xx = 0; xx < W; xx++) fb[yy * W + xx] = fotoLaag ? 0 : LUT[fotoEcht(xx, yy)];
    tintFn = tintHaven;
    var X0 = 6, CW = W - UI_SB_W - 12, TH = SCY(44), BOT = NAV_Y - 8, y0 = CONTENT_Y - hvScroll;
    function zoneIn(x, y, w, h, fn, lang) {   // alleen het zichtbare deel is aanraakbaar (niet onder de balken)
      var y1 = Math.max(y, CONTENT_Y), y2 = Math.min(y + h, BOT);
      if (y2 > y1) zone(x, y1, w, y2 - y1, fn, lang);
    }
    function zicht(y, h) { return y + h > CONTENT_Y && y < BOT; }
    var lampen = S.lampen.items || [], huis = S.huis || [], licht = [], apps = [];
    huis.forEach(function (p, i) { if (p.ic === I.LAMP) return; if (p.licht) licht.push({ p: p, i: i }); else apps.push({ p: p, i: i }); });
    var totaal = lampen.length + licht.length + (S.lampen.hoofdAanwezig ? 1 : 0);
    var vakY = y0, kmS = null, uiS = S.ui || {};
    if (uiS.km && S.kamers && S.kamers.k) S.kamers.k.forEach(function (k) { if (k.c === S.kamers.eigen) kmS = k; });
    var vakH = slotVakHoogte(uiS.km ? kmS : null, CW);
    y0 += vakH;   // VERLICHTING onder het SLOTEN-vak (screen_haven.ino _HvsLay)
    var sq = Math.trunc((CW - 2 * HV_ALG_GAP_KL - HV_ALG_GAP_GR) / 4), rowY = y0 + HV_SECTIE_H;
    var gridTop = rowY + sq + 10, tileW = Math.trunc((CW - HV_GAP) / 2), rijen = Math.trunc((totaal + 1) / 2);
    var na = gridTop + rijen * (TH + HV_GAP), lblY = na + 4, aTop = lblY + HV_SECTIE_H, aSq = Math.trunc((CW - 2 * HV_GAP) / 3);
    var hoogte = (apps.length ? aTop + Math.trunc((apps.length + 2) / 3) * (aSq + HV_GAP) : na) - vakY;
    hvMaxScroll = Math.max(0, CONTENT_Y + hoogte + 8 - BOT);
    if (hvScroll > hvMaxScroll) { hvScroll = hvMaxScroll; tintFn = null; return schermHavenStaand(); }
    if (vakH && zicht(vakY, vakH)) slotVak(X0, vakY, CW, uiS.km ? kmS : null, zoneIn);
    // VERLICHTING
    if (zicht(y0, HV_SECTIE_H)) tekst('VERLICHTING - ALGEMEEN', X0, y0 + 4, 1, C_TEXT_DIM);
    var bx = [X0, 0, 0, 0]; bx[1] = bx[0] + sq + HV_ALG_GAP_KL; bx[2] = bx[1] + sq + HV_ALG_GAP_GR; bx[3] = bx[2] + sq + HV_ALG_GAP_KL;
    if (zicht(rowY, sq)) {
      var ov = S.lampen.overrule, kl = !!S.lampen.kleur, r = Math.max(4, Math.trunc(sq / 5));
      tegelFrame(bx[0], rowY, sq, sq, ov === 0); hvPeertje(bx[0] + (sq >> 1), rowY + (sq >> 1), r, C_WHITE, !kl);
      tegelFrame(bx[1], rowY, sq, sq, ov === 1); hvPeertje(bx[1] + (sq >> 1), rowY + (sq >> 1), r, C_LIGHT_ON_RED, kl);
      tegelFrame(bx[2], rowY, sq, sq, false); hvAanSymbool(bx[2] + (sq >> 1), rowY + (sq >> 1), Math.max(4, Math.trunc(sq / 4)), C_GREEN);
      tegelFrame(bx[3], rowY, sq, sq, false); hvUitSymbool(bx[3] + (sq >> 1), rowY + (sq >> 1), Math.max(4, Math.trunc(sq / 4)), HV_CONTENT_UIT);
      zoneIn(bx[0], rowY, sq, sq, function () { return { stuur: { t: 'interieur_kleur', rood: 0 } }; });
      zoneIn(bx[1], rowY, sq, sq, function () { return { stuur: { t: 'interieur_kleur', rood: 1 } }; });
      zoneIn(bx[2], rowY, sq, sq, function () { return { stuur: { t: 'lamp_alles', aan: 1 } }; });
      zoneIn(bx[3], rowY, sq, sq, function () { return { stuur: { t: 'lamp_alles', aan: 0 } }; });
    }
    for (var t = 0; t < totaal; t++) {
      var tx = X0 + (t % 2) * (tileW + HV_GAP), ty = gridTop + Math.trunc(t / 2) * (TH + HV_GAP);
      if (!zicht(ty, TH)) continue;
      if (t < lampen.length) { hvLampTegel(lampen[t], tx, ty, tileW, TH); zoneIn(tx, ty, tileW, TH, (function (nr) { return function () { return { stuur: { t: 'lamp_toggle', nr: nr } }; }; })(lampen[t].nr), lampLang(lampen[t])); }
      else if (t < lampen.length + licht.length) { var lp = licht[t - lampen.length]; hvPaneelTegel(lp.p, tx, ty, tileW, TH); zoneIn(tx, ty, tileW, TH, (function (i) { return function () { return { stuur: { t: 'huispaneel_toggle', i: i } }; }; })(lp.i)); }
      else { hvOverigTegel(tx, ty, tileW, TH); zoneIn(tx, ty, tileW, TH, function () { return { stuur: { t: 'interieur_toggle' } }; }); }
    }
    // APPARATEN
    if (apps.length && zicht(lblY, HV_SECTIE_H)) tekst('APPARATEN', X0, lblY + 4, 1, C_TEXT_DIM);
    apps.forEach(function (ap, a) {
      var ax = X0 + (a % 3) * (aSq + HV_GAP), ay = aTop + Math.trunc(a / 3) * (aSq + HV_GAP);
      if (!zicht(ay, aSq)) return;
      hvPaneelTegel(ap.p, ax, ay, aSq, aSq);
      zoneIn(ax, ay, aSq, aSq, function () { return { stuur: { t: 'huispaneel_toggle', i: ap.i } }; });
    });
    scrollbarTeken(W - UI_SB_W, CONTENT_Y, BOT - CONTENT_Y, hvScroll, hvMaxScroll);
    if (hvMaxScroll > 0) {
      zones.unshift({ x: W - UI_SB_W, y: CONTENT_Y, w: UI_SB_W, h: BOT - CONTENT_Y, fn: function () { return null; } });
      zones.unshift({ x: W - UI_SB_W, y: CONTENT_Y, w: UI_SB_W, h: UI_SB_BTN, fn: function () { return { hvScroll: -30 }; } });
      zones.unshift({ x: W - UI_SB_W, y: BOT - UI_SB_BTN, w: UI_SB_W, h: UI_SB_BTN, fn: function () { return { hvScroll: 30 }; } });
    }
    // Balken als laatste (tegels die half buiten beeld vallen lopen er niet overheen)
    var BW = 52, BH = 18, wx = stWebX(), BX = wx - BW - 4, BY = (SB_H - BH) >> 1;
    sbStaandNaam(BX);
    fillRoundRect(BX, BY, BW, BH, KNOP_R, C_SURFACE2);
    tekst('<TERUG', BX + ((BW - 36) >> 1), BY + ((BH - 8) >> 1), 1, C_TEXT_DIM);
    zones.unshift({ x: BX, y: 0, w: BW + 4, h: SB_H, fn: function () { return { gaNaar: SC.MAIN }; } });
    navStaand(SC.HAVEN);
    tintFn = null;
  }
  // Elk scherm heeft een staande versie (0.2.261231.2: ook IO, METEO, VICTRON, INFO en BERICHT)
  function staandVersie(s) { return true; }
  function zetFormaat(st, h) {
    if (st === STAAND && h === H) return false;
    STAAND = st;
    W = st ? 320 : 800; H = h; SB_H = st ? 24 : 42; NAV_H = st ? 36 : 42; NAV_Y = H - NAV_H; CONTENT_Y = SB_H; CONTENT_H = H - SB_H - NAV_H;
    fb = new Uint32Array(W * H);
    if (cv) bufferMaken();
    hvScroll = 0; navScroll = 0; sbPaneelOpen = false;
    // maten die van de breedte afhangen (METEO-tabbladen, STROOM-rasters)
    M_TAB_H = st ? 28 : 38; M_TAB_W = W / 4; M_PANEL_Y = CONTENT_Y + M_TAB_H + 2; M_PANEL_H = H - NAV_H - M_PANEL_Y;
    STR_TBL_W = W - 8 - UI_SB_W; HG_COLS = st ? 2 : 4; UUR_COLS = st ? 2 : 4;
    return true;
  }

  // ── INFO (screen_info.ino) ─────────────────────────────────────────────────
  var INFO_TAB_H = 36, INFO_TAB_W = (W / 3) | 0, VELD_START_Y = CONTENT_Y + INFO_TAB_H + 4, VELD_H = 50, VELD_LABEL_W = 120;
  var infoTab = 0;
  function meterNaarFt(v) {
    var m = parseFloat(String(v).replace(',', '.')); if (isNaN(m)) return '';
    var t = m * 3.28084, ft = Math.trunc(t), inch = Math.trunc((t - ft) * 12 + 0.5);
    return '(' + ft + "'" + inch + '")';
  }
  function infoVeld(idx, y, label, waarde, numeriek, verborgen) {
    fillRect(10, y, W - 20, VELD_H - 2, (idx % 2 === 0) ? C_SURFACE : C_BG);
    tekst(label, 18, y + ((VELD_H - 8) >> 1), 1, C_TEXT_DIM);
    if (verborgen) { tekst('(alleen voor de eigenaar)', VELD_LABEL_W + 18, y + ((VELD_H - 8) >> 1), 1, C_DARK_GRAY); return; }
    if (numeriek && waarde) {
      tekst(waarde + ' m', VELD_LABEL_W + 18, y + 6, 2, C_TEXT);
      tekst(meterNaarFt(waarde), VELD_LABEL_W + 18, y + 28, 1, C_TEXT_DIM);
    } else {
      tekst(waarde ? waarde : '(niet ingevuld)', VELD_LABEL_W + 18, y + ((VELD_H - 16) >> 1), 2, waarde ? C_TEXT : C_DARK_GRAY);
    }
  }
  var SYS_KLEUR = function (c) { return [C_TEXT, C_CYAN, C_GREEN, C_AMBER, C_RED_BRIGHT, C_TEXT_DIM][c] || C_TEXT; };
  function sysRijen(rijen, x, w, y0) {
    var y = y0, RH = 32;
    for (var i = 0; i < rijen.length && y + RH < NAV_Y; i++) {
      var r = rijen[i].slice(); r[1] = String(r[1] || '').replace(/\u00B0/g, DEG);   // graden (chiptemperatuur) → font-teken
      fillRect(x, y, w, RH, (i % 2 === 0) ? C_SURFACE : C_BG);
      if (r[0]) { tekst(r[0], x + 8, y + 12, 1, C_TEXT_DIM); tekst(r[1], x + 8 + r[0].length * 6 + 6, y + 12, 1, SYS_KLEUR(r[2])); }
      else tekst(r[1], x + 8, y + 12, 1, SYS_KLEUR(r[2]));
      y += RH + 2;
    }
  }
  function schermInfo() {
    fillRect(0, 0, W, H, C_BG);
    sbSchermTeken('BOOT & EIGENAAR', C_CYAN);
    var labels = ['BOOT', 'EIGENAAR', 'SYSTEEM'];
    for (var i = 0; i < 3; i++) {
      var act = infoTab === i, x = i * INFO_TAB_W;
      fillRect(x, CONTENT_Y, INFO_TAB_W, INFO_TAB_H, act ? C_SURFACE2 : C_SURFACE);
      if (act) { hl(x + 10, CONTENT_Y, INFO_TAB_W - 20, C_CYAN); hl(x + 10, CONTENT_Y + 1, INFO_TAB_W - 20, C_CYAN); }
      tekst(labels[i], x + ((INFO_TAB_W - labels[i].length * 12) >> 1), CONTENT_Y + ((INFO_TAB_H - 16) >> 1), 2, act ? C_CYAN : C_TEXT_DIM);
      zone(x, CONTENT_Y, INFO_TAB_W, INFO_TAB_H, (function (t) { return function () { return { infoTab: t }; }; })(i));
    }
    hl(0, CONTENT_Y + INFO_TAB_H, W, C_SURFACE2);
    var d = S.info, fy = VELD_START_Y;
    if (!d) { tekst('Gegevens worden geladen...', 18, fy + 16, 2, C_TEXT_DIM); navBar(SC.INFO); return; }
    if (infoTab === 0) {
      (d.boot || []).forEach(function (v, k) { infoVeld(k, fy, v[0], v[1], !!v[2], false); fy += VELD_H; });
    } else if (infoTab === 1) {
      (d.eig || []).forEach(function (v, k) { infoVeld(k, fy, v[0], v[1] || '', false, v[1] === null); fy += VELD_H; });
    } else if (!d.sys) {
      fillRect(10, fy, W - 20, VELD_H - 2, C_SURFACE);
      tekst('Alleen zichtbaar voor de eigenaar', 18, fy + ((VELD_H - 16) >> 1), 2, C_TEXT_DIM);
      var bx = W - 10 - 150, by = fy + ((VELD_H - 2 - 30) >> 1);
      fillRoundRect(bx, by, 140, 30, KNOP_R, C_CYAN); tekst('INLOGGEN', bx + ((140 - 96) >> 1), by + 7, 2, C_TEXT_DARK);
      zone(bx, by, 140, 30, function () { return { slot: true }; });
    } else {
      var sy = d.sys, ny = VELD_START_Y;
      fillRect(10, ny, W - 20, VELD_H - 2, C_SURFACE2);
      tekst('Apparaatnaam', 18, ny + ((VELD_H - 8) >> 1) - 5, 1, C_TEXT_DIM);
      var nm = sy.naam && sy.naam !== 'BKOS-NUI' ? sy.naam : '';
      tekst(nm || '(niet ingesteld)', 18 + VELD_LABEL_W, ny + ((VELD_H - 16) >> 1) + 2, 2, nm ? C_CYAN : C_DARK_GRAY);
      var ry = ny + VELD_H + 4;
      for (var j = 0; j < 3; j++) vl(398 + j - 1, ry, NAV_Y - ry, j === 1 ? C_SURFACE2 : C_BG);
      sysRijen(sy.l || [], 10, 370, ry);
      sysRijen(sy.r || [], 402, 388, ry);
    }
    navBar(SC.INFO);
  }

  // ── IO OVERZICHT (screen_io.ino) ───────────────────────────────────────────
  var IO_RIJEN = 8, IO_RIJ_H = Math.trunc(CONTENT_H / IO_RIJEN), ioPagina = 0;   // 8 = één module per pagina, zoals de firmware
  var C_LIGHT_OFF = RGB(18, 22, 38), C_LIGHT_COOLING = RGB(160, 80, 0), C_LIGHT_PENDING = RGB(180, 160, 50);
  function ioStaat(k) {   // io_licht_staat(): ingang = AAN/UIT; uitgang = UIT / KOELT / WACHT / AAN
    var d = S.io, aan = d.o[k] === 1 || d.o[k] === 3, inn = !!d.i[k];
    if (d.r[k] === 1) return inn ? 3 : 0;
    return aan ? (inn ? 3 : 2) : (inn ? 1 : 0);
  }
  function schermIO() {
    fillRect(0, 0, W, H, C_BG);
    var d = S.io, n = d ? (d.n || []).length : 0, nPag = Math.max(1, Math.ceil(n / IO_RIJEN));
    if (ioPagina > nPag - 1) ioPagina = nPag - 1;
    sbBasis();
    tekst('IO OVERZICHT', 86, (SB_H - 16) >> 1, 2, C_CYAN);
    // Bladeren (op het toestel op TFT_W-340; hier links van het webapp-klokvenster)
    var px = WEB_ZWART_X - 8 - 216, voor = ioPagina > 0, achter = ioPagina < nPag - 1;
    fillRoundRect(px, 4, 80, SB_H - 8, KNOP_R, voor ? C_SURFACE2 : C_SURFACE); tekst('< VORIG', px + ((80 - 84) >> 1), (SB_H - 16) >> 1, 2, voor ? C_TEXT : C_TEXT_DIM);
    var pag = (ioPagina + 1) + '/' + nPag; tekst(pag, px + 86 + ((44 - pag.length * 12) >> 1), (SB_H - 16) >> 1, 2, C_TEXT_DIM);
    fillRoundRect(px + 136, 4, 80, SB_H - 8, KNOP_R, achter ? C_SURFACE2 : C_SURFACE); tekst('VOLG >', px + 136 + ((80 - 72) >> 1), (SB_H - 16) >> 1, 2, achter ? C_TEXT : C_TEXT_DIM);
    if (voor) zone(px, 0, 80, SB_H, function () { return { ioPagina: -1 }; });
    if (achter) zone(px + 136, 0, 80, SB_H, function () { return { ioPagina: 1 }; });
    if (!d) { tekst('IO wordt geladen...', 18, CONTENT_Y + 16, 2, C_TEXT_DIM); navBar(SC.IO); return; }
    var kleuren = [C_LIGHT_OFF, C_LIGHT_COOLING, C_LIGHT_PENDING, C_GREEN], txt = ['UIT', 'KOELT', 'WACHT', 'AAN'];
    for (var r = 0; r < IO_RIJEN; r++) {
      var k = ioPagina * IO_RIJEN + r, y = CONTENT_Y + r * IO_RIJ_H;
      fillRect(0, y, W, IO_RIJ_H, (k % 2 === 0) ? C_SURFACE : C_BG); hl(0, y + IO_RIJ_H - 1, W, C_SURFACE2);
      if (k >= n) continue;
      var isIn = d.r[k] === 1, st = ioStaat(k);
      tekst((d.lbl || [])[k] || String(k), 8, y + ((IO_RIJ_H - 8) >> 1), 1, C_TEXT_DIM);
      tekst(d.n[k] || '', 42, y + ((IO_RIJ_H - 16) >> 1), 2, C_TEXT);
      if (isIn) { fillRoundRect(440, y + 8, 62, IO_RIJ_H - 16, 4, C_BLUE); tekst('INGANG', 449, y + ((IO_RIJ_H - 8) >> 1), 1, C_WHITE); }
      fillRoundRect(512, y + 8, 70, IO_RIJ_H - 16, 4, kleuren[st]);
      tekst(txt[st], 512 + ((70 - txt[st].length * 6) >> 1), y + ((IO_RIJ_H - 8) >> 1), 1, st === 3 ? C_TEXT_DARK : C_TEXT_DIM);
      if (!isIn) {
        var aan = d.o[k] === 1 || d.o[k] === 3, sl = aan ? 'AAN' : 'UIT';
        fillRoundRect(592, y + 6, 90, IO_RIJ_H - 12, 6, aan ? RGB(0, 140, 60) : C_SURFACE2);
        tekst(sl, 592 + ((90 - sl.length * 12) >> 1), y + ((IO_RIJ_H - 16) >> 1), 2, aan ? C_WHITE : C_TEXT_DIM);
        zone(592, y, 90, IO_RIJ_H, (function (kk) { return function () { return { stuur: { t: 'io_toggle', i: kk } }; }; })(k));
      }
      fillCircle(W - 14, y + (IO_RIJ_H >> 1), 6, d.i[k] ? C_GREEN : C_DARK_GRAY);
    }
    navBar(SC.IO);
  }

  // ── METEO → WEER (screen_meteo.ino meteo_weer_teken) ───────────────────────
  var M_TAB_H = 38, M_TAB_W = W / 4, M_PANEL_Y = CONTENT_Y + M_TAB_H + 2, M_PANEL_H = H - NAV_H - M_PANEL_Y, meteoTab = 0, meteoDag = 0, meteoDetail = -1, getijScroll = -1;
  function tekstMidden(x, y, w, t, k, g) {   // ui_tekst_midden(): tekst met C_BG-achtergrond, zoals op het toestel
    var tw = t.length * 6 * g; fillRect(x + ((w - tw) >> 1), y, tw, 8 * g, C_BG); tekst(t, x + ((w - tw) >> 1), y, g, k);
  }
  function wZon(cx, cy, r, c) {
    fillCircle(cx, cy, r, c);
    for (var a = 0; a < 360; a += 45) { var rd = a * Math.PI / 180; drawLine(Math.trunc(cx + (r + 3) * Math.cos(rd)), Math.trunc(cy + (r + 3) * Math.sin(rd)), Math.trunc(cx + (r + 8) * Math.cos(rd)), Math.trunc(cy + (r + 8) * Math.sin(rd)), c); }
  }
  function wWolk(cx, cy, w, h, c) {
    fillRoundRect(cx - (w >> 1), cy - (h >> 2), w, h >> 1, h >> 2, c);
    fillCircle(cx - Math.trunc(w / 5), cy - (h >> 2) + 1, Math.trunc(h / 3), c); fillCircle(cx + Math.trunc(w / 6), cy - (h >> 2) - 1, h >> 2, c);
  }
  function wRegen(cx, cy, w, h, cc, cr) { wWolk(cx, cy - 4, w, h >> 1, cc); for (var i = -1; i <= 1; i++) drawLine(cx + i * 8, cy + (h >> 2), cx + i * 8 - 3, cy + (h >> 1) + 2, cr); }
  function wSneeuw(cx, cy, w, h, cc, cs) { wWolk(cx, cy - 4, w, h >> 1, cc); for (var i = -1; i <= 1; i++) { px(cx + i * 8, cy + Math.trunc(h / 3), cs); px(cx + i * 8 + 1, cy + Math.trunc(h / 3), cs); fillCircle(cx + i * 8, cy + (h >> 1), 2, cs); } }
  function wOnweer(cx, cy, w, h, cc, cl) { wWolk(cx, cy - 4, w, h >> 1, cc); drawLine(cx + 2, cy + (h >> 2), cx - 3, cy + (h >> 2) + 8, cl); drawLine(cx - 3, cy + (h >> 2) + 8, cx + 3, cy + (h >> 2) + 8, cl); drawLine(cx + 3, cy + (h >> 2) + 8, cx - 2, cy + (h >> 1) + 4, cl); }
  function weerIcoon(code, cx, cy, maat, dag) {
    var czon = RGB(255, 220, 40), cwolk = RGB(130, 145, 165), cregen = RGB(80, 160, 255), csneeuw = RGB(200, 220, 255), cbl = RGB(255, 230, 50), cmaan = RGB(210, 210, 160), r = maat >> 1;
    if (code === 0) { if (dag) wZon(cx, cy, r, czon); else { drawCircle(cx, cy, r, cmaan); fillCircle(cx + Math.trunc(r / 3), cy - (r >> 2), Math.trunc(r * 3 / 4), C_BG); } }
    else if (code <= 2) { if (dag) wZon(cx - (r >> 1), cy, Math.trunc(r * 2 / 3), czon); else fillCircle(cx - (r >> 1), cy, Math.trunc(r * 2 / 3), cmaan); wWolk(cx + Math.trunc(r / 3), cy + (r >> 2), Math.trunc(maat * 2 / 3), maat >> 1, cwolk); }
    else if (code === 3) wWolk(cx, cy, Math.trunc(maat * 3 / 4), maat >> 1, cwolk);
    else if (code <= 48) { for (var i = 0; i < 3; i++) hl(cx - r, cy - 4 + i * 8, maat, cwolk); }
    else if (code <= 67 || (code >= 80 && code <= 82)) wRegen(cx, cy, Math.trunc(maat * 3 / 4), maat >> 1, cwolk, cregen);
    else if (code <= 77) wSneeuw(cx, cy, Math.trunc(maat * 3 / 4), maat >> 1, cwolk, csneeuw);
    else wOnweer(cx, cy, Math.trunc(maat * 3 / 4), maat >> 1, cwolk, cbl);
  }
  function windKompas(cx, cy, r, graden, bft) {
    drawCircle(cx, cy, r, C_SURFACE3); drawCircle(cx, cy, r + 1, C_SURFACE2);
    var rd = (graden - 90) * Math.PI / 180, ax = Math.trunc(cx + (r - 4) * Math.cos(rd)), ay = Math.trunc(cy + (r - 4) * Math.sin(rd));
    drawLine(Math.trunc(cx - 8 * Math.cos(rd)), Math.trunc(cy - 8 * Math.sin(rd)), ax, ay, C_CYAN); fillCircle(ax, ay, 3, C_CYAN);
    var b = 'B' + bft; tekst(b, cx - ((b.length * 12) >> 1), cy - 8, 2, C_TEXT);
  }
  function zonBoog(cx, cy, r, frac, dag) {
    for (var a = 0; a <= 180; a += 3) { var rd = a * Math.PI / 180; fillRect(Math.trunc(cx + r * Math.cos(rd)) - 1, Math.trunc(cy - r * Math.sin(rd)) - 1, 3, 3, C_SURFACE3); }
    var sa = (1 - frac) * Math.PI, sx = Math.trunc(cx + r * Math.cos(sa)), sy = Math.trunc(cy - r * Math.sin(sa)), sc = dag ? RGB(255, 220, 40) : RGB(180, 180, 140);
    fillCircle(sx, sy, 7, sc);
    if (dag) for (var b = 0; b < 360; b += 45) { var ra = b * Math.PI / 180; drawLine(sx + Math.trunc(9 * Math.cos(ra)), sy + Math.trunc(9 * Math.sin(ra)), sx + Math.trunc(13 * Math.cos(ra)), sy + Math.trunc(13 * Math.sin(ra)), sc); }
  }
  function knopKlein(x, y, w, h, t, bg, fg) { fillRoundRect(x, y, w, h, KNOP_R, bg); tekst(t, x + ((w - t.length * 12) >> 1), y + ((h - 16) >> 1), 2, fg); }
  function schermMeteo() {
    fillRect(0, 0, W, H, C_BG);
    var m = S.meteo;
    sbBasis();
    tekst('METEO', 86, (SB_H - 16) >> 1, 2, C_CYAN);
    setTextSize(1);
    tekst(m ? (m.geladen ? m.station + (m.upd ? '  ' + m.upd : '') : (m.wifi ? 'Ophalen...' : 'Geen WiFi')) : '', 180, (SB_H - 8) >> 1, 1, C_TEXT_DIM);
    var tabs = ['WEER', 'GETIJ', 'LOCATIE', 'STROOM'];
    fillRect(0, CONTENT_Y, W, M_TAB_H + 2, C_BG);
    for (var i = 0; i < 4; i++) {
      var x = i * M_TAB_W, act = i === meteoTab;
      fillRect(x, CONTENT_Y, M_TAB_W, M_TAB_H, act ? C_SURFACE2 : C_SURFACE);
      if (act) hl(x, CONTENT_Y + M_TAB_H - 2, M_TAB_W, C_CYAN);
      vl(x + M_TAB_W - 1, CONTENT_Y, M_TAB_H, C_SURFACE3);
      tekstMidden(x, CONTENT_Y + 6, M_TAB_W, tabs[i], act ? C_CYAN : C_TEXT_DIM, 1);
      zone(x, CONTENT_Y, M_TAB_W, M_TAB_H, (function (t) { return function () { return { meteoTab: t }; }; })(i));
    }
    hl(0, CONTENT_Y + M_TAB_H, W, C_SURFACE3);
    var PY = M_PANEL_Y, PH = M_PANEL_H;
    if (meteoTab === 0 && meteoDetail >= 0) { meteoDetailTeken(meteoDetail); navBar(SC.METEO); return; }
    if (meteoTab === 1) { getijTeken(); navBar(SC.METEO); return; }
    if (meteoTab === 3) { stroomTeken(); navBar(SC.METEO); return; }
    if (meteoTab !== 0) {
      fillRoundRect(6, PY + 4, W - 12, 80, 8, C_SURFACE);
      tekstMidden(6, PY + 22, W - 12, tabs[meteoTab], C_CYAN, 2);
      tekstMidden(6, PY + 52, W - 12, 'Dit tabblad is (nog) alleen op de boordcomputer zelf te zien', C_TEXT_DIM, 1);
      navBar(SC.METEO); return;
    }
    if (!m || !m.geladen) {
      fillRoundRect(6, PY + 4, W - 12, 80, 8, C_SURFACE);
      tekst(m ? m.stad : '', 16, PY + 10, 2, C_CYAN);
      tekstMidden(6, PY + 44, W - 12, !m ? 'Weerdata laden...' : m.wifi ? 'Weerdata ophalen...' : 'Geen WiFi - kan geen weerdata laden', C_TEXT_DIM, 2);
      navBar(SC.METEO); return;
    }
    var lx = 6, ly = PY + 4, lw = 476, lh = 166;
    fillRoundRect(lx, ly, lw, lh, 8, C_SURFACE);
    tekst(m.stad, lx + 96, ly + 6, 2, C_CYAN);
    weerIcoon(m.code, lx + 44, ly + (lh >> 1), 52, !!m.dag);
    tekst(m.temp, lx + 96, ly + 30, 4, C_TEXT); tekst(' ' + DEG + 'C', lx + 96 + m.temp.length * 24, ly + 30, 2, C_TEXT_DIM);
    var d0 = (m.dagen || [])[0] || [0, 0, 0, '', 0];
    tekst('max ' + Number(d0[1]).toFixed(1) + DEG + '   min ' + Number(d0[2]).toFixed(1) + DEG, lx + 96, ly + 62, 1, C_TEXT_DIM);
    tekst(m.oms, lx + 96, ly + 78, 2, C_TEXT);
    tekst('Wind: ' + m.wr + '  B' + m.bft + '  (' + m.ms + ' m/s)   stoten: B' + m.bftmax, lx + 96, ly + 108, 1, C_TEXT_DIM);
    windKompas(lx + lw - 52, ly + (lh >> 1), 36, m.wdir, m.bft);
    var rx = lx + lw + 8, ry = ly, rw = W - rx - 6, rh = lh;
    fillRoundRect(rx, ry, rw, rh, 8, C_SURFACE);
    tekstMidden(rx, ry + 6, rw, 'DAGLICHT', C_CYAN, 1);
    if (m.zop) {
      var cx = rx + (rw >> 1), cy = ry + rh - 32, r = Math.min((rw >> 1) - 18, rh - 56);
      hl(rx + 10, cy, rw - 20, C_SURFACE2);
      zonBoog(cx, cy, r, m.frac, !!m.dag);
      tekst(m.zop, rx + 8, cy + 6, 1, RGB(255, 200, 80)); tekst(m.zon, rx + rw - m.zon.length * 6 - 8, cy + 6, 1, RGB(255, 200, 80));
      tekstMidden(rx, ry + rh - 14, rw, m.duur, C_TEXT_DIM, 1);
    } else tekstMidden(rx, ry + (rh >> 1) - 4, rw, 'Geen zondata', C_TEXT_DIM, 1);
    var navY = ly + lh + 6, navH = 20, dy = navY + navH + 2, dh = PH - lh - 14 - navH - 2, dw = Math.trunc((W - 12) / 4) - 4;
    fillRect(6, navY, W - 12, navH, C_SURFACE);
    var kl = meteoDag > 0, kr = meteoDag + 4 < 7;
    knopKlein(6, navY, 36, navH, '<', kl ? C_SURFACE2 : C_SURFACE, kl ? C_TEXT : C_TEXT_DIM);
    knopKlein(W - 42, navY, 36, navH, '>', kr ? C_SURFACE2 : C_SURFACE, kr ? C_TEXT : C_TEXT_DIM);
    if (kl) zone(6, navY, 36, navH, function () { return { meteoDag: -1 }; });
    if (kr) zone(W - 42, navY, 36, navH, function () { return { meteoDag: 1 }; });
    tekstMidden(42, navY + 2, W - 84, 'Dag ' + (meteoDag + 1) + '-' + Math.min(meteoDag + 4, 7) + ' van 7', C_TEXT_DIM, 1);
    var afk = ['Zo', 'Ma', 'Di', 'Wo', 'Do', 'Vr', 'Za'];
    for (var j = 0; j < 4; j++) {
      var di = meteoDag + j; if (di >= 7) break;
      var dd = (m.dagen || [])[di]; if (!dd) continue;
      var bx = 6 + j * (dw + 4), vndg = di === 0;
      fillRoundRect(bx, dy, dw, dh, 6, vndg ? C_SURFACE2 : C_SURFACE);
      if (vndg) drawRoundRect(bx, dy, dw, dh, 6, C_SURFACE3);
      var nm = di === 0 ? 'Vndg' : di === 1 ? 'Mrgn' : afk[(m.wday + di) % 7];
      tekstMidden(bx, dy + 5, dw, nm, vndg ? C_CYAN : C_TEXT_DIM, 1);
      weerIcoon(dd[0], bx + (dw >> 1), dy + (dh >> 1) - 8, 28, true);
      tekstMidden(bx, dy + dh - 26, dw, dd[1] + '/' + dd[2] + DEG, C_TEXT, 1);
      tekstMidden(bx, dy + dh - 14, dw, dd[3] + ' B' + dd[4], C_TEXT_DIM, 1);
      drawRoundRect(bx, dy, dw, dh, 6, C_SURFACE3);
      zone(bx, dy, dw, dh, (function (dag) { return function () { return { meteoDetail: dag }; }; })(di));
    }
    navBar(SC.METEO);
  }

  // ── METEO → STROOM (screen_meteo.ino meteo_stroming_teken) ─────────────────
  // De berekening (havengraaf + getijstroom) gebeurt op de boordcomputer; die stuurt per fase
  // een weergave ('meteo_stroom'). Een tik hier wordt een actie op het toestel, zodat beide
  // schermen dezelfde keuze tonen. Alleen scrollen is lokaal.
  var STR_TOP_H = 30, STR_SUB_H = 20, STR_HDR_H = 16, HG_COLS = 4, STR_ROW_H = 34, STR_CELL_H = 42, STR_CELL1_H = 48, UUR_COLS = 4,
      STR_TBL_W = W - 8 - UI_SB_W, STR_SUBBG = RGB(8, 18, 36), strScroll = 0, strSleutel = '';
  function sHm(m) { if (m == null || m < 0) return '--'; return Math.floor(m / 60) + 'u' + ('0' + (m % 60)).slice(-2); }
  function sHeat(f) { f = Math.max(0, Math.min(1, f)); return RGB(20 + Math.trunc(f * 95), 95 - Math.trunc(f * 75), 30); }
  function sVlag(x, y, land) {
    var w = 18, h = 12, d = Math.trunc(w / 3), e = Math.trunc(h / 3);
    if (land === 1) { fillRect(x, y, d, h, 0); fillRect(x + d, y, d, h, RGB(250, 220, 0)); fillRect(x + 2 * d, y, w - 2 * d, h, RGB(230, 40, 40)); }
    else if (land === 3) { fillRect(x, y, w, e, 0); fillRect(x, y + e, w, e, RGB(210, 30, 30)); fillRect(x, y + 2 * e, w, h - 2 * e, RGB(250, 200, 0)); }
    else { fillRect(x, y, w, e, RGB(200, 30, 40)); fillRect(x, y + e, w, e, RGB(240, 240, 240)); fillRect(x, y + 2 * e, w, h - 2 * e, RGB(30, 60, 150)); }
    drawRect(x, y, w, h, C_SURFACE3);
  }
  function sRegenCode(c) { return c === 66 || (c >= 51 && c <= 67) || (c >= 71 && c <= 77) || (c >= 80 && c <= 86); }
  function sWeerSym(cx, cy, r, code) {
    if (code < 0) return;
    if (code >= 95) { var cl = RGB(255, 230, 50); drawLine(cx + Math.trunc(r / 3), cy - r, cx - Math.trunc(r / 3), cy, cl); drawLine(cx - Math.trunc(r / 3), cy, cx + (r >> 2), cy, cl); drawLine(cx + (r >> 2), cy, cx - Math.trunc(r / 3), cy + r, cl); return; }
    if (sRegenCode(code)) {
      var cc = RGB(150, 160, 175), cr = RGB(70, 150, 255);
      fillRoundRect(cx - r, cy - (r >> 1), 2 * r, r, r >> 1, cc); fillCircle(cx - (r >> 1), cy - (r >> 1), r >> 1, cc); fillCircle(cx + Math.trunc(r / 3), cy - (r >> 1) - 1, r >> 1, cc);
      var amt = (code === 65 || code === 67 || code === 82 || code === 75 || code === 86) ? 3 : (code === 63 || code === 81 || code === 73 || code === 85) ? 2 : 1;
      for (var i = 0; i <= amt; i++) { var dx = cx - r + Math.trunc((i + 1) * (2 * r) / (amt + 2)); drawLine(dx, cy + (r >> 1), dx - 1, cy + r, cr); }
      return;
    }
    if (code <= 1) {
      var cz = RGB(255, 210, 40); fillCircle(cx, cy, (r >> 1) + 1, cz);
      for (var a = 0; a < 360; a += 45) { var ra = a * Math.PI / 180; drawLine(cx + Math.trunc(((r >> 1) + 2) * Math.cos(ra)), cy + Math.trunc(((r >> 1) + 2) * Math.sin(ra)), cx + Math.trunc((r + 1) * Math.cos(ra)), cy + Math.trunc((r + 1) * Math.sin(ra)), cz); }
    }
  }
  function sZonInd(cx, cy, r, type, bg) {
    if (type === 1) { fillCircle(cx, cy, r, RGB(225, 225, 175)); fillCircle(cx + (r >> 1), cy - Math.trunc(r / 3), r, bg); return; }
    var c = type === 2 ? RGB(255, 200, 80) : RGB(255, 130, 40), hy = cy + (r >> 1);
    fillCircle(cx, hy, r >> 1, c); fillRect(cx - r, hy + 1, 2 * r, (r >> 1) + 2, bg); hl(cx - r, hy, 2 * r, c);
    drawLine(cx, cy - r, cx, cy - 1, c);
    if (type === 2) { drawLine(cx, cy - r, cx - 2, cy - r + 3, c); drawLine(cx, cy - r, cx + 2, cy - r + 3, c); }
    else { drawLine(cx, cy - 1, cx - 2, cy - 4, c); drawLine(cx, cy - 1, cx + 2, cy - 4, c); }
  }
  function sCluster(xr, cy, wc, dnB, dnA, bg) {
    var r = 8, slot = 2 * r + 4, ax = xr - r - 2, wx = ax - slot, bx = wx - slot, maan = false;
    if (wc >= 95 || sRegenCode(wc)) sWeerSym(wx, cy, r, wc);
    else if (dnB === 1 && dnA === 1) { sZonInd(wx, cy, r, 1, bg); maan = true; }
    else if (wc >= 0 && wc <= 1) sWeerSym(wx, cy, r, wc);
    if (dnA && !(maan && dnA === 1)) sZonInd(ax, cy, r, dnA, bg);
    if (dnB && !(maan && dnB === 1)) sZonInd(bx, cy, r, dnB, bg);
  }
  function sAct(a, v) { return function () { return { stroom: { a: a, v: v || 0 } }; }; }
  function sTop(titel, terug) {
    var PY = M_PANEL_Y, topy = PY + 2, toph = STR_TOP_H - 4, sbw = 30, plusx = W - 4 - sbw, valw = 56, valx = plusx - valw, minx = valx - sbw, st = S.stroom;
    fillRect(0, PY, W, STR_TOP_H, C_BG);
    knopKlein(minx, topy, sbw, toph, '-', C_SURFACE2, C_TEXT); zone(minx, topy, sbw, toph, sAct('s', -1));
    tekstMidden(valx, topy + ((toph - 16) >> 1), valw, st.stw + 'kn', C_CYAN, 2);
    knopKlein(plusx, topy, sbw, toph, '+', C_SURFACE2, C_TEXT); zone(plusx, topy, sbw, toph, sAct('s', 1));
    var tx = 4;
    if (terug) { knopKlein(4, topy, 40, toph, '<', C_SURFACE2, C_CYAN); zone(4, topy, 40, toph, sAct('t')); tx = 50; }
    tekst(titel, tx, topy + ((toph - 16) >> 1), 2, C_TEXT);
    return tx;
  }
  function sSub(y, t, kleur) { fillRect(0, y, W, STR_SUB_H, STR_SUBBG); tekst(t, 6, y + ((STR_SUB_H - 8) >> 1), 1, kleur || C_TEXT_DIM); }
  function sOphalen(gy, t) {
    tekstMidden(0, gy + 20, W, t, C_TEXT_DIM, 2);
    var bw = 140, bx = (W - bw) >> 1; knopKlein(bx, gy + 54, bw, 30, 'Ophalen', C_SURFACE2, C_CYAN); zone(bx, gy + 54, bw, 30, sAct('g'));
  }
  function sGrid(gy, n, ch, cols, tekenCel, klikCel) {   // scrollbaar raster met scrollbalk rechts (zoals op het toestel)
    var garea = M_PANEL_Y + M_PANEL_H - gy, cw = Math.trunc((W - UI_SB_W - (cols + 1) * 4) / cols), rowsVis = Math.max(1, Math.trunc(garea / (ch + 4))),
        rowsTot = Math.ceil(n / cols), maxSc = Math.max(0, rowsTot - rowsVis);
    if (strScroll > maxSc) strScroll = maxSc;
    for (var r = 0; r < rowsVis; r++) for (var c = 0; c < cols; c++) {
      var k = (strScroll + r) * cols + c; if (k >= n) continue;
      var x = 4 + c * (cw + 4), y = gy + r * (ch + 4);
      tekenCel(k, x, y, cw, ch);
      if (klikCel) zone(x, y, cw, ch, (function (kk) { return function () { return klikCel(kk); }; })(k));
    }
    scrollbarTeken(W - UI_SB_W, gy, garea, strScroll, maxSc);
    if (maxSc > 0) {
      var btn = Math.min(UI_SB_BTN, garea >> 1);
      zone(W - UI_SB_W, gy, UI_SB_W, btn, function () { return { strScroll: Math.max(0, strScroll - rowsVis) }; });
      zone(W - UI_SB_W, gy + garea - btn, UI_SB_W, btn, function () { return { strScroll: Math.min(maxSc, strScroll + rowsVis) }; });
    }
  }
  function sCel(x, y, w, h, naam, land, prov, mn, mx, fase, intl) {
    var bg, fg, sub;
    if (fase === 0) { bg = C_SURFACE2; fg = C_TEXT; sub = C_TEXT_DIM; }
    else if (mn < 480) { bg = C_SURFACE2; fg = C_TEXT; sub = C_CYAN; }
    else if (mn < 720) { bg = C_SURFACE; fg = C_TEXT_DIM; sub = C_TEXT_DIM; }
    else { bg = RGB(12, 18, 30); fg = C_DARK_GRAY; sub = C_DARK_GRAY; }
    fillRoundRect(x, y, w, h, 5, bg);
    var tx = x + 6;
    if (land !== 0 || intl) { sVlag(x + 6, y + 6, land); tx = x + 28; }
    if (fase === 0 && prov) { tekst(prov, tx, y + 8, 1, C_AMBER); tx += prov.length * 6 + 6; }
    tekst(naam, tx, y + 8, 1, fg);
    if (fase === 1) tekst(sHm(mn) + '-' + sHm(mx), x + 6, y + h - 12, 1, sub);
  }
  function stroomTeken() {
    var PY = M_PANEL_Y, PH = M_PANEL_H, st = S.stroom;
    fillRect(0, PY, W, PH, C_BG);
    if (!st) { tekstMidden(0, PY + 60, W, 'Stroomberekening laden...', C_TEXT_DIM, 2); return; }
    var sl = st.f + '|' + (st.van || '') + '|' + (st.naar || '') + '|' + (st.ud == null ? '' : st.ud) + '|' + (st.dg || 0);
    if (sl !== strSleutel) { strSleutel = sl; strScroll = 0; }
    var h = st.h || [];
    if (st.f === 0) {
      sTop('VERTREKHAVEN', false);
      sGrid(PY + STR_TOP_H, h.length, STR_CELL_H, HG_COLS, function (k, x, y, w, ch) { var e = h[k]; sCel(x, y, w, ch, e[1], e[3], e[2], 0, 0, 0, false); },
        function (k) { return { stroom: { a: 'v', v: h[k][0] } }; });
      return;
    }
    if (st.f === 1) {
      sTop(STAAND ? 'NAAR' : 'NAAR...', true);
      var sy = PY + STR_TOP_H;
      sSub(sy, ('Vanaf ' + st.van + '  -  bij ' + st.stw + ' kn (dichtstbij eerst)').substr(0, Math.trunc((W - 12) / 6)));
      var gy = sy + STR_SUB_H;
      if (!st.hw) { sOphalen(gy, 'Getijdata nodig voor ijkstation'); return; }
      sGrid(gy, h.length, STR_CELL1_H, HG_COLS, function (k, x, y, w, ch) { var e = h[k]; sCel(x, y, w, ch, e[1], e[2], '', e[3], e[4], 1, st.vl !== 0 || e[2] !== 0); },
        function (k) { return { stroom: { a: 'n', v: h[k][0] } }; });
      return;
    }
    if (st.f === 2) {
      sTop('ROUTE', true);
      var sy2 = PY + STR_TOP_H; sSub(sy2, (st.van + ' > ' + st.naar + '  -  kies route').substr(0, Math.trunc((W - 12) / 6)));
      var gy2 = sy2 + STR_SUB_H + 2, rh = 46, rr = st.r || [];
      for (var k = 0; k < rr.length; k++) {
        var y = gy2 + k * (rh + 4), r = rr[k], sel = k === st.sel;
        fillRoundRect(4, y, W - 8, rh, 6, sel ? C_SURFACE3 : C_SURFACE2);
        if (sel) drawRoundRect(4, y, W - 8, rh, 6, C_CYAN);
        tekstPas(r[0], 12, y + 10, W - 28, 1, sel ? C_CYAN : C_TEXT);
        tekst(r[1] + ' NM   ' + sHm(r[2]) + '-' + sHm(r[3]) + (r[4] ? '   +sluis' : '') + (r[5] ? '   indicatief' : ''), 12, y + rh - 12, 1, r[5] ? C_AMBER : C_TEXT_DIM);
        zone(4, y, W - 8, rh, sAct('r', k));
      }
      return;
    }
    // Fase 3: OMKEER + dagkeuze + uur-overzicht / uur-detail
    var topy = PY + 2, toph = STR_TOP_H - 4, tx3 = sTop('', true);
    var intl = st.vl !== 0 || st.nl !== 0;
    if (intl) { sVlag(tx3, topy + 2, st.vl); tx3 += 21; }
    tekstPas(st.van + ' > ' + st.naar, tx3, topy + (toph >> 1), W - 4 - 30 - 56 - 30 - 4 - tx3, 2, C_TEXT);
    var sy3 = PY + STR_TOP_H;
    fillRect(0, sy3, W, STR_SUB_H, STR_SUBBG);
    knopKlein(4, sy3 + 1, 80, STR_SUB_H - 2, 'OMKEER', C_SURFACE2, C_TEXT); zone(4, sy3 + 1, 80, STR_SUB_H - 2, sAct('o'));
    tekstPas(st.nm != null ? st.nm + ' NM  ' + st.via + (st.ind ? '  indic.' : '') : '-', 92, sy3 + (STR_SUB_H >> 1), W - 96, 1, st.ind ? C_AMBER : C_TEXT_DIM);
    var dy = sy3 + STR_SUB_H;
    fillRect(0, dy, W, STR_SUB_H, C_BG);
    knopKlein(4, dy + 1, 34, STR_SUB_H - 2, '<', C_SURFACE2, C_CYAN); zone(4, dy + 1, 34, STR_SUB_H - 2, sAct('d', -1));
    tekstMidden(38, dy, 150, st.dag, C_TEXT, 2);
    knopKlein(188, dy + 1, 34, STR_SUB_H - 2, '>', C_SURFACE2, C_CYAN); zone(188, dy + 1, 34, STR_SUB_H - 2, sAct('d', 1));
    if (st.ud < 0 && W - 230 >= 114) tekst('tik uur voor detail', 230, dy + ((STR_SUB_H - 8) >> 1), 1, C_TEXT_DIM);
    var cy = dy + STR_SUB_H;
    if (!st.hw) { sOphalen(cy, 'Getijdata nodig'); return; }
    if (st.ud < 0) {
      var u = st.u || [], dmin = 0, dmax = 0;
      for (var i = 0; i < u.length; i++) { if (u[i][0] === st.best) dmin = u[i][1]; if (u[i][0] === st.worst) dmax = u[i][1]; }
      sGrid(cy, u.length, 40, UUR_COLS, function (k, x, y, w, ch) {
        var e = u[k], fr = dmax > dmin ? (e[1] - dmin) / (dmax - dmin) : 0, bg = sHeat(fr);
        fillRoundRect(x, y, w, ch, 5, bg);
        if (e[0] === st.best) drawRoundRect(x, y, w, ch, 5, C_GREEN); else if (e[0] === st.worst) drawRoundRect(x, y, w, ch, 5, C_RED_BRIGHT);
        tekst(('0' + e[0]).slice(-2) + '-' + ('0' + (e[0] + 1)).slice(-2), x + 6, y + 4, 2, C_TEXT);
        tekst(sHm(e[1]) + '-' + sHm(e[2]), x + 6, y + ch - 12, 1, C_TEXT);
        if (e[3] >= 0 || e[4] || e[5]) sCluster(x + w - 2, y + (ch >> 1), e[3], e[4], e[5], bg);
      }, function (k) { return { stroom: { a: 'u', v: u[k][0] } }; });
      return;
    }
    var H = st.ud, nbh = 24;
    fillRect(0, cy, W, nbh, C_SURFACE);
    knopKlein(4, cy + 1, 70, nbh - 2, '< uur', C_SURFACE2, C_CYAN); zone(4, cy + 1, 70, nbh - 2, sAct('h', -1));
    knopKlein(W - 74, cy + 1, 70, nbh - 2, 'uur >', C_SURFACE2, C_CYAN); zone(W - 74, cy + 1, 70, nbh - 2, sAct('h', 1));
    tekstMidden(76, cy + ((nbh - 16) >> 1), W - 150, ('0' + H).slice(-2) + ':00' + (STAAND ? '-' : ' - ') + ('0' + (H + 1)).slice(-2) + ':00', C_TEXT, 2);
    var chy = cy + nbh;
    fillRect(0, chy, W, STR_HDR_H, C_SURFACE2);
    var KV = Math.trunc(STR_TBL_W * (STAAND ? 34 : 45) / 100), KA = Math.trunc(STR_TBL_W * (STAAND ? 58 : 75) / 100), TS = STAAND ? 1 : 2;
    tekst('Vertrek', 8, chy + 4, 1, C_TEXT_DIM); tekst('Vaartijd', KV, chy + 4, 1, C_TEXT_DIM); tekst('Aankomst', KA, chy + 4, 1, C_TEXT_DIM);
    var ry = chy + STR_HDR_H, d = st.d || [], best = 1e9, bestM = -1;
    for (var j = 0; j < d.length; j++) if (!d[j][3] && d[j][1] >= 0 && d[j][1] < best) { best = d[j][1]; bestM = d[j][0]; }
    for (var q = 0; q < d.length; q++) {
      var e2 = d[q], ey = ry + q * STR_ROW_H; if (ey + STR_ROW_H > PY + PH) break;
      var ideaal = e2[0] === bestM, bg2 = ideaal ? RGB(0, 60, 40) : (q % 2 ? C_SURFACE : C_SURFACE2), verl = !!e2[3];
      fillRect(2, ey, STR_TBL_W - 2, STR_ROW_H - 1, bg2);
      if (ideaal) drawRect(2, ey, STR_TBL_W - 2, STR_ROW_H - 1, C_GREEN);
      var fg = verl ? C_TEXT_DIM : (ideaal ? C_GREEN : C_TEXT), ty = ey + ((STR_ROW_H - 8 * TS) >> 1);
      tekst(('0' + H).slice(-2) + ':' + ('0' + e2[0]).slice(-2), 8, ty, TS, fg);
      if (e2[1] < 0) continue;
      tekst(sHm(e2[1]), KV, ty, TS, fg);
      tekst(('0' + Math.floor(e2[2] / 60)).slice(-2) + ':' + ('0' + (e2[2] % 60)).slice(-2), KA, ty, TS, verl ? C_TEXT_DIM : (ideaal ? C_GREEN : C_TEXT_DIM));
      sCluster(STR_TBL_W - 2, ey + (STR_ROW_H >> 1), e2[4], e2[5], e2[6], bg2);
    }
  }

  // ── VICTRON (screen_victron.ino) ───────────────────────────────────────────
  var VIC_TAB_H = 38, VIC_TAB_W = W / 2, VIC_PANEL_Y = CONTENT_Y + VIC_TAB_H + 2, vicTab = 0;
  function vicLeeftijd(l) { return l < 60 ? l + 's geleden' : l < 3600 ? Math.floor(l / 60) + 'm geleden' : '>1u geleden'; }
  function vicKaart(a, y) {
    var X = 10, KW = W - 20, KH = 80, vers = a.l >= 0 && a.l < 60, cy = y + ((KH - 4) >> 1), lx = X + 12;
    fillRoundRect(X, y, KW, KH - 4, 6, C_SURFACE); drawRoundRect(X, y, KW, KH - 4, 6, vers ? C_CYAN : C_SURFACE2);
    fillCircle(lx, cy, 6, vers ? C_GREEN : RGB(60, 80, 100));
    tekst(a.n, lx + 14, cy - 12, 2, vers ? C_TEXT : C_TEXT_DIM);
    tekst(a.ty, lx + 14, cy + 4, 1, C_TEXT_DIM);
    if (a.st && vers) tekst(a.st, lx + 14 + (a.ty.length + 2) * 6, cy + 4, 1, C_CYAN);
    var rx = X + 340; vl(rx - 10, y + 8, KH - 20, C_SURFACE2);
    tekst('ACCU', rx, y + 10, 1, C_TEXT_DIM);
    if (a.v >= 0) tekst(a.v.toFixed(2) + 'V', rx, y + 20, 2, vers ? C_TEXT : C_TEXT_DIM); else tekst('--.-V', rx, y + 22, 1, C_TEXT_DIM);
    var mx = rx + 130; tekst('ZON', mx, y + 10, 1, C_TEXT_DIM);
    if (a.w >= 0) tekst(a.w + 'W', mx, y + 20, 2, vers ? C_GREEN : C_TEXT_DIM); else tekst('--W', mx, y + 22, 1, C_TEXT_DIM);
    tekst(a.y >= 0 && vers ? (a.y >= 1000 ? 'Dag: ' + (a.y / 1000).toFixed(2) + ' kWh' : 'Dag: ' + Math.round(a.y) + ' Wh') : 'Dag: geen data', rx, y + 50, 1, C_TEXT_DIM);
    if (a.l >= 0) { var t = vicLeeftijd(a.l); tekst(t, X + KW - t.length * 6 - 12, y + 50, 1, vers ? C_TEXT_DIM : RGB(60, 70, 90)); }
    if (!a.k) tekst('! Sleutel niet ingesteld', lx + 14, cy + 18, 1, C_AMBER);
    else if (a.v > 60) tekst('! Sleutel fout?', lx + 14, cy + 18, 1, C_RED_BRIGHT);
  }
  function schermVictron() {
    fillRect(0, 0, W, H, C_BG);
    sbSchermTeken('VICTRON', C_CYAN);
    var labels = ['DATA', 'CONFIG'], v = S.vic;
    for (var i = 0; i < 2; i++) {
      var x = i * VIC_TAB_W, act = vicTab === i;
      fillRect(x, CONTENT_Y, VIC_TAB_W, VIC_TAB_H, act ? C_SURFACE2 : C_NAVBAR);
      if (act) { hl(x + 4, CONTENT_Y, VIC_TAB_W - 8, C_CYAN); hl(x + 4, CONTENT_Y + 1, VIC_TAB_W - 8, C_CYAN); }
      vl(x + VIC_TAB_W - 1, CONTENT_Y + 4, VIC_TAB_H - 8, C_SURFACE2);
      tekst(labels[i], x + ((VIC_TAB_W - labels[i].length * 12) >> 1), CONTENT_Y + ((VIC_TAB_H - 16) >> 1), 2, act ? C_CYAN : C_TEXT_DIM);
      zone(x, CONTENT_Y, VIC_TAB_W, VIC_TAB_H, (function (t) { return function () { return { vicTab: t }; }; })(i));
    }
    var PY = VIC_PANEL_Y;
    if (!v) { tekstMidden(0, PY + 80, W, 'Gegevens laden...', C_TEXT_DIM, 2); navBar(SC.VICTRON); return; }
    if (vicTab === 0) {
      if (!v.a.length) { var m = 'Geen apparaten. Ga naar CONFIG om in te stellen.'; tekst(m, (W - m.length * 6) >> 1, PY + 140, 1, C_TEXT_DIM); }
      for (var k = 0; k < v.a.length; k++) vicKaart(v.a[k], PY + 4 + k * 80);
    } else {
      var y = PY + 6;
      tekst('GEKOPPELDE APPARATEN', 12, y, 1, C_CYAN); y += 14;
      if (!v.a.length) { tekst('Nog geen apparaten gekoppeld.', 16, y + 4, 1, C_TEXT_DIM); y += 20; }
      for (var j = 0; j < v.a.length; j++) {
        var a = v.a[j]; fillRoundRect(10, y, W - 20, 40, 6, C_SURFACE);
        fillCircle(26, y + 20, 6, a.k ? C_GREEN : C_AMBER);
        tekst(a.n, 42, y + 6, 2, C_TEXT); tekst(a.ty + '   ' + a.mac + (a.r ? '   ' + a.r + ' dBm' : ''), 42, y + 26, 1, C_TEXT_DIM);
        var ks = a.k ? 'sleutel ingesteld' : 'sleutel ontbreekt'; tekst(ks, W - 20 - ks.length * 6 - 10, y + 16, 1, a.k ? C_GREEN : C_AMBER);
        y += 46;
      }
      y += 6; tekst('ONTDEKT IN DE BUURT' + (v.scan ? '  (scan actief)' : ''), 12, y, 1, C_CYAN); y += 14;
      if (!v.o.length) { tekst('Geen andere Victron-apparaten gevonden.', 16, y + 4, 1, C_TEXT_DIM); y += 20; }
      for (var q = 0; q < v.o.length && y + 40 < NAV_Y - 30; q++) {
        var o = v.o[q]; fillRoundRect(10, y, W - 20, 36, 6, C_SURFACE2);
        tekst(o.n, 22, y + 5, 2, C_TEXT_DIM); tekst(o.ty + '   ' + o.mac + '   ' + o.r + ' dBm', 22, y + 24, 1, C_TEXT_DIM);
        y += 42;
      }
      var info = 'Koppelen en sleutels invoeren doe je op de boordcomputer zelf (VICTRON > CONFIG).';
      tekst(info, (W - info.length * 6) >> 1, NAV_Y - 20, 1, C_TEXT_DIM);
    }
    navBar(SC.VICTRON);
  }

  // ── METEO dagdetail (meteo_detail_teken) ──────────────────────────────────
  function wolkKleur(p) { return RGB(20 + Math.trunc(p * 60 / 100), 50 + Math.trunc(p * 50 / 100), 100 - Math.trunc(p * 40 / 100)); }
  function meteoDetailTeken(di) {
    var PY = M_PANEL_Y, m = S.meteoDag;
    fillRect(0, PY, W, M_PANEL_H, C_BG);
    var nbY = PY + 2, nbH = 30;
    fillRect(0, nbY, W, nbH, C_SURFACE);
    knopKlein(6, nbY + 2, 70, nbH - 4, '< Terug', C_SURFACE2, C_CYAN);
    zone(6, nbY, 70, nbH, function () { return { meteoDetail: -1 }; });
    var vg = di > 0, vl2 = di < 6;
    knopKlein(W - 120, nbY + 2, 52, nbH - 4, '<', vg ? C_SURFACE2 : C_SURFACE, vg ? C_TEXT : C_TEXT_DIM);
    knopKlein(W - 64, nbY + 2, 52, nbH - 4, '>', vl2 ? C_SURFACE2 : C_SURFACE, vl2 ? C_TEXT : C_TEXT_DIM);
    if (vg) zone(W - 120, nbY, 52, nbH, function () { return { meteoDetail: di - 1 }; });
    if (vl2) zone(W - 64, nbY, 52, nbH, function () { return { meteoDetail: di + 1 }; });
    if (!m || m.d !== di) { tekstMidden(0, PY + 120, W, 'Laden...', C_TEXT_DIM, 2); return; }
    tekstMidden(80, nbY + 4, W - 210, m.label, C_TEXT, 2);
    var hY = nbY + nbH + 2, hH = 44;
    fillRect(0, hY, W, hH, C_SURFACE);
    weerIcoon(m.code, 30, hY + (hH >> 1), 32, true);
    tekst(m.oms, 68, hY + 4, 2, C_TEXT);
    tekst('Max ' + m.tmax + DEG + 'C   Min ' + m.tmin + DEG + 'C   Wind: ' + m.wr + ' B' + m.bft, 68, hY + 26, 1, C_TEXT_DIM);
    if (m.zop) tekst(String.fromCharCode(30) + m.zop + '  ' + String.fromCharCode(31) + m.zon, W - 150, hY + 16, 1, RGB(255, 200, 80));
    var gY = hY + hH + 2, gH = 106, u = m.uur;
    if (!u) { fillRect(0, gY, W, gH, C_SURFACE); tekstMidden(0, gY + (gH >> 1) - 4, W, 'Uurdata nog niet geladen', C_TEXT_DIM, 1); }
    else {
      var tmin = m.tmin - 3, tmax = m.tmax + 3; if (tmax <= tmin) tmax = tmin + 10;
      var cw = Math.trunc(W / 24);
      for (var h = 0; h < 24; h++) {
        var x = h * cw; fillRect(x, gY, cw, gH - 14, wolkKleur(u[h][0]));
        var pr = u[h][1]; if (pr > 5) { var bh = Math.trunc(pr * (gH - 18) / 100); fillRect(x + 2, gY + gH - 14 - bh, cw - 4, bh, RGB(30, 90, 220)); }
        if (h % 3 === 0) tekst((h < 10 ? '0' : '') + h, x + 2, gY + gH - 12, 1, C_TEXT_DIM);
      }
      function ty(t) { var y = gY + gH - 14 - 4 - Math.trunc((t - tmin) / (tmax - tmin) * (gH - 22)); return Math.max(gY + 2, Math.min(gY + gH - 16, y)); }
      var pxv = -1, pyv = -1;
      for (var h2 = 0; h2 < 24; h2++) {
        var x2 = h2 * cw + (cw >> 1), y2 = ty(u[h2][2]);
        if (pxv >= 0) { drawLine(pxv, pyv, x2, y2, RGB(255, 130, 20)); drawLine(pxv, pyv + 1, x2, y2 + 1, RGB(200, 90, 10)); }
        fillCircle(x2, y2, 2, RGB(255, 200, 60)); pxv = x2; pyv = y2;
      }
      for (var h3 = 0; h3 < 24; h3 += 6) { var x3 = h3 * cw + (cw >> 1), y3 = ty(u[h3][2]); tekst(Math.round(u[h3][2]) + DEG, x3 - 8, Math.max(gY + 2, y3 - 10), 1, RGB(255, 200, 60)); }
    }
    var tY = gY + gH + 2, tH = NAV_Y - tY - 2, ch = Math.trunc(tH / 6), cwt = W / 4;
    if (!u) { tekstMidden(0, tY + 20, W, 'WiFi vereist voor uurdata', C_TEXT_DIM, 1); return; }
    for (var i = 0; i < 24; i++) {
      var col = Math.trunc(i / 6), rij = i % 6, cx = col * cwt, cy = tY + rij * ch;
      fillRect(cx, cy, cwt, ch - 1, (rij % 2 === 0) ? C_SURFACE : C_SURFACE2);
      tekst((i < 10 ? '0' : '') + i + ':00', cx + 4, cy + ((ch - 8) >> 1), 1, C_TEXT_DIM);
      weerIcoon(u[i][3], cx + 48, cy + (ch >> 1), 16, i >= 6 && i < 21);
      tekst(Math.round(u[i][2]) + DEG, cx + 66, cy + ((ch - 8) >> 1), 1, C_TEXT);
      var p2 = u[i][1];
      if (p2 > 0) { tekst(p2 + '%', cx + 100, cy + ((ch - 8) >> 1), 1, RGB(80, 150, 255)); fillRect(cx + 128, cy + ch - 4, Math.trunc(p2 * (cwt - 130) / 100), 3, RGB(30, 90, 220)); }
    }
  }

  // ── METEO → GETIJ (_getij_hdr_teken + _getij_tabel_teken) ─────────────────
  var GTJ_HDR_H = 26, GTJ_NOW_H = 56, GTJ_ROW_H = 50, GTJ_STRIP_W = 56, GTJ_COLS = 2;
  var getijKies = false;
  // Keuzelijst getijstations (RWS), dichtstbij de weerlocatie eerst — zelfde als het LOCATIE-tabblad op het toestel.
  function getijKiesTeken() {
    var PY = M_PANEL_Y;
    fillRect(0, PY, W, NAV_Y - PY, C_BG);
    var KB = STAAND ? 96 : 118;
    tekstPas(STAAND ? 'KIES STATION' : 'KIES GETIJSTATION', 12, PY + 19, W - KB - 30, 2, C_CYAN);
    knopKlein(W - KB - 12, PY + 4, KB, 30, 'SLUITEN', C_SURFACE2, C_TEXT);
    zone(W - KB - 12, PY, KB, 38, function () { return { getijKies: false }; });
    var st = S.getijSt;
    if (!st || !st.l) { tekstMidden(0, PY + 120, W, 'Stations laden...', C_TEXT_DIM, 2); return; }
    var cols = STAAND ? 2 : 4, gw = Math.trunc((W - 24 - (cols - 1) * 6) / cols), gh = STAAND ? 40 : 46, y0 = PY + 46;
    for (var k = 0; k < st.l.length; k++) {
      var e = st.l[k], c = k % cols, rr = Math.floor(k / cols);
      var bx = 12 + c * (gw + 6), by = y0 + rr * (gh + 6);
      if (by + gh > NAV_Y - 4) break;
      var sel = e.i === st.sel;
      fillRoundRect(bx, by, gw, gh, 6, sel ? C_SURFACE3 : C_SURFACE);
      if (sel) drawRoundRect(bx, by, gw, gh, 6, C_CYAN);
      tekstPas(e.n, bx + 8, by + 12, gw - 12, 1, sel ? C_CYAN : C_TEXT);
      tekst(e.km + ' km', bx + 8, by + gh - 16, 1, C_TEXT_DIM);
      (function (idx) { zone(bx, by, gw, gh, function () { return { getijZet: idx }; }); })(e.i);
    }
  }
  function getijTeken() {
    if (getijKies) { getijKiesTeken(); return; }
    if (STAAND) { getijStaand(); return; }
    var PY = M_PANEL_Y, PH = M_PANEL_H, g = S.getij;
    fillRect(0, PY, W, PH, C_BG);
    var tabelY = PY + GTJ_HDR_H + GTJ_NOW_H + 4, colW = Math.trunc((W - 20) / GTJ_COLS), rowsN = Math.trunc((PH - GTJ_HDR_H - GTJ_NOW_H - 4) / GTJ_ROW_H);
    var ext = g ? g.ext : [], n = ext.length, nu = g ? g.nu : 0;
    var prev = -1, next = -1;
    for (var i = 0; i < n; i++) { if (ext[i][0] < nu) prev = i; else if (next < 0) { next = i; break; } }
    var maxSc = Math.max(0, n - rowsN * GTJ_COLS);
    if (getijScroll < 0) getijScroll = Math.min(Math.max(prev, 0), maxSc);
    getijScroll = Math.min(getijScroll, maxSc);
    var voor = getijScroll > 0, achter = getijScroll < maxSc;
    knopKlein(W - 286, PY + 2, 70, GTJ_HDR_H - 4, '< VOOR', voor ? C_SURFACE2 : C_SURFACE, voor ? C_TEXT : C_TEXT_DIM);
    knopKlein(W - 210, PY + 2, 60, GTJ_HDR_H - 4, 'NU', C_SURFACE2, C_AMBER);
    knopKlein(W - 144, PY + 2, 68, GTJ_HDR_H - 4, 'VOLG >', achter ? C_SURFACE2 : C_SURFACE, achter ? C_TEXT : C_TEXT_DIM);
    if (voor) zone(W - 286, PY, 70, GTJ_HDR_H, function () { return { getijScroll: Math.max(0, getijScroll - rowsN) }; });
    zone(W - 210, PY, 60, GTJ_HDR_H, function () { return { getijScroll: Math.min(Math.max(prev, 0), maxSc) }; });
    if (achter) zone(W - 144, PY, 68, GTJ_HDR_H, function () { return { getijScroll: Math.min(maxSc, getijScroll + rowsN) }; });
    var nowY = PY + GTJ_HDR_H;
    fillRect(0, nowY, W, GTJ_NOW_H, RGB(8, 18, 36)); hl(0, nowY, W, C_SURFACE2); hl(0, nowY + GTJ_NOW_H - 1, W, C_SURFACE2);
    if (!g) { tekstMidden(0, tabelY + 30, W, 'Getijdata laden...', C_TEXT_DIM, 2); return; }
    var md = g.maand, spring = (Math.cos(2 * Math.PI * md / 29.53) + 1) / 2;
    maanSymbool(22, nowY + 28, 11, md / 29.53);
    tekst(g.maan, 38, nowY + 18, 1, RGB(200, 210, 150));
    if (spring > 0.7) tekst('springtij', 38, nowY + 30, 1, C_RED_BRIGHT); else tekst(spring < 0.3 ? 'doodtij' : 'gemidd.', 38, nowY + 30, 1, C_TEXT_DIM);
    vl(175, nowY + 4, GTJ_NOW_H - 8, C_SURFACE2);
    tekst('Station  (tik om te wijzigen)', 185, nowY + 16, 1, C_TEXT_DIM); tekst(g.station, 185, nowY + 28, 2, C_CYAN);
    zone(176, nowY, 254, GTJ_NOW_H, function () { return { getijKies: true }; });
    if (n) tekst(' RWS', 185 + g.station.length * 12, nowY + 32, 1, C_GREEN);
    vl(430, nowY + 4, GTJ_NOW_H - 8, C_SURFACE2);
    if (n && prev >= 0 && next >= 0) {
      var a = ext[prev], b = ext[next], fr = (nu - a[0]) / (b[0] - a[0]), wsNap = (a[2] + fr * (b[2] - a[2])) / 100, wsLat = wsNap - g.latoff / 100, rich = b[2] > a[2] ? 1 : -1;
      var wx = 440, blauw = RGB(80, 150, 255);
      if (rich > 0) fillTriangle(wx + 6, nowY + 19, wx, nowY + 31, wx + 12, nowY + 31, C_GREEN); else fillTriangle(wx + 6, nowY + 37, wx, nowY + 25, wx + 12, nowY + 25, blauw);
      tekst((wsLat >= 0 ? '+' : '') + wsLat.toFixed(2) + 'm LAT', wx + 18, nowY + 20, 2, C_CYAN);
      tekst(rich > 0 ? 'opkomend' : 'afgaand', wx + 18, nowY + 38, 1, rich > 0 ? C_GREEN : blauw);
    } else tekst(n ? 'Waterstand onbekend' : 'Geen getijdata', 448, nowY + 24, 1, C_TEXT_DIM);
    if (!n) {
      tekstMidden(0, tabelY + 30, W, 'Geen getijdata beschikbaar', C_TEXT_DIM, 2);
      tekstMidden(0, tabelY + 60, W, g.wifi ? 'Data wordt opgehaald...' : 'Verbind met WiFi om data op te halen', C_TEXT_DIM, 1);
      return;
    }
    var afk = ['Zo', 'Ma', 'Di', 'Wo', 'Do', 'Vr', 'Za'];
    var dPrev = prev >= 0 && nu - ext[prev][0] < 1800, dNext = next >= 0 && ext[next][0] - nu < 1800;
    for (var c = 0; c < GTJ_COLS; c++) {
      var bx = 10 + c * colW;
      for (var r = 0; r < rowsN; r++) {
        var idx = getijScroll + c * rowsN + r, ey = tabelY + r * GTJ_ROW_H;
        if (idx >= n) { fillRect(bx, ey, colW - 4, GTJ_ROW_H - 1, C_BG); continue; }
        var e = ext[idx], hw = !!e[1], verl = e[0] < nu, weekend = e[4] === 0 || e[4] === 6;
        var mk = (dPrev && !dNext) ? idx === prev : (dNext && !dPrev) ? idx === next : (idx === prev || idx === next);
        var bc, bs;
        if (mk) { bc = hw ? RGB(0, 60, 130) : RGB(20, 40, 80); bs = hw ? RGB(0, 80, 160) : RGB(25, 55, 110); }
        else if (verl) { bc = RGB(12, 18, 35); bs = RGB(8, 13, 26); }
        else if (weekend) { bc = hw ? RGB(0, 45, 110) : RGB(15, 28, 55); bs = hw ? RGB(50, 30, 0) : RGB(35, 20, 5); }
        else if (hw) { bc = RGB(0, 45, 110); bs = RGB(0, 60, 135); }
        else { bc = RGB(15, 28, 55); bs = RGB(10, 35, 70); }
        fillRoundRect(bx, ey, colW - 4, GTJ_ROW_H - 1, 3, bc);
        fillRect(bx + 1, ey + 1, GTJ_STRIP_W - 1, GTJ_ROW_H - 3, bs);
        if (mk) drawRoundRect(bx, ey, colW - 4, GTJ_ROW_H - 1, 3, C_AMBER);
        var dk = verl ? C_TEXT_DIM : mk ? C_AMBER : weekend ? C_AMBER : hw ? C_CYAN : RGB(100, 160, 255);
        var dn = afk[e[4]]; tekst(dn, bx + ((GTJ_STRIP_W - dn.length * 18) >> 1), ey + 3, 3, dk);
        tekst((e[5] < 10 ? '0' : '') + e[5] + '-' + (e[6] < 10 ? '0' : '') + e[6], bx + 3, ey + 30, 1, dk);
        var rx = bx + GTJ_STRIP_W + 5, hk = verl ? C_TEXT_DIM : mk ? C_AMBER : hw ? C_CYAN : RGB(80, 150, 255), tk = verl ? C_TEXT_DIM : mk ? C_AMBER : C_TEXT;
        var my = ey + ((GTJ_ROW_H - 26) >> 1), tijd = (e[7] < 10 ? '0' : '') + e[7] + ':' + (e[8] < 10 ? '0' : '') + e[8];
        var lat = e[3] / 100, nap = e[2] / 100;
        tekst(tijd, rx, my, 2, tk);
        tekst((hw ? '  HW  ' : '  LW  ') + (lat >= 0 ? '+' : '') + lat.toFixed(2) + 'm LAT', rx + 60, my, 2, hk);
        tekst('(' + (nap >= 0 ? '+' : '') + nap.toFixed(2) + 'm NAP)', rx, my + 18, 1, verl ? C_DARK_GRAY : C_TEXT_DIM);
      }
    }
  }

  // ── CONFIG: categorieën in de stijl van het toestel; een categorie opent het bijbehorende
  //    onderdeel (HTML) binnen het scherm, met < TERUG in de statusbalk ────────────────────
  // Zelfde volgorde + namen als de tegels op de boordcomputer (CFG_TEGEL_TITEL in screen_config.ino);
  // positie i+1 is het sectienummer dat beide kanten elkaar sturen ({t:'set_cfg',c} / scherm.c).
  var CFG_CATS = [
    { id: 'boot', t: 'BOOT & EIGENAAR', s: 'Bootgegevens, eigenaar' },
    { id: 'weergave', t: 'WEERGAVE & ENERGIE', s: 'Helderheid, dimtijd, kleuren (op het scherm)' },
    { id: 'verbindingen', t: 'VERBINDINGEN', s: 'Meldingen via Signal / WhatsApp' },
    { id: 'toegang', t: 'TOEGANG', s: 'Pincode, gasten, geblokkeerde apparaten' },
    { id: 'fotos', t: "FOTO'S & BESTANDEN", s: "Foto's uploaden, achtergrond, opslag" },
    { id: 'backup', t: 'BACKUP & UPDATES', s: 'Exporteren/importeren, updates, foutrapportage' }
  ];
  function schermConfig() {
    fillRect(0, 0, W, H, C_BG);
    if (STAAND) {   // staand: alleen de categorieën (één kolom); een onderdeel zelf is HTML tussen de balken
      var swx = sbStaand('CONFIG', C_CYAN);
      if (S.cfgSectie) {
        var tBW = 52, tBH = 18, tBX = swx - tBW - 4, tBY = (SB_H - tBH) >> 1;
        fillRoundRect(tBX, tBY, tBW, tBH, KNOP_R, C_SURFACE2);
        tekst('<TERUG', tBX + ((tBW - 36) >> 1), tBY + ((tBH - 8) >> 1), 1, C_TEXT_DIM);
        zone(tBX, 0, tBW + 4, SB_H, function () { return { cfgSectie: '' }; });
        navStaand(SC.CONFIG); return;
      }
      cfgTegels(1);
      navStaand(SC.CONFIG); return;
    }
    sbSchermTeken('CONFIG', C_CYAN);
    if (S.cfgSectie) {
      var c = CFG_CATS.filter(function (x) { return x.id === S.cfgSectie; })[0];
      if (c) tekst(c.t, sbIconenEindX + SB_TITEL_GAP + 7 * 12 + 12, (SB_H - 8) >> 1, 1, C_TEXT_DIM);
      fillRoundRect(HV_BACK_X, HV_BACK_Y, HV_BACK_W, HV_BACK_H, KNOP_R, C_SURFACE2);
      tekst('< TERUG', HV_BACK_X + ((HV_BACK_W - 7 * 12) >> 1), HV_BACK_Y + ((HV_BACK_H - 16) >> 1), 2, C_TEXT_DIM);
      zone(HV_BACK_X, 0, HV_BACK_W + HV_BACK_GAP, SB_H, function () { return { cfgSectie: '' }; });
      navBar(SC.CONFIG); return;
    }
    cfgTegels(2);
    navBar(SC.CONFIG);
  }
  // Categorietegels; in de app (BKOS Brug) erbij: eigen foto en de boordcomputer verlaten (S.appTegels, gezet door de pagina)
  function cfgTegels(kol) {
    tekstBasis('Kies een onderdeel', 12, CONTENT_Y + (STAAND ? 6 : 10), 1, C_TEXT_DIM);
    var lijst = CFG_CATS.map(function (c) { return { t: c.t, s: c.s, fn: function () { return { cfgSectie: c.id }; } }; });
    (S.appTegels || []).forEach(function (a) { lijst.push({ t: a.t, s: a.s, app: true, fn: function () { return { app: a.id }; } }); });
    var gap = STAAND ? 6 : 10, top = CONTENT_Y + (STAAND ? 20 : 28), bot = NAV_Y - gap, rijen = Math.ceil(lijst.length / kol);
    var kw = Math.trunc((W - gap * (kol + 1)) / kol), kh = Math.trunc((bot - top - gap * (rijen - 1)) / rijen), groot = kh >= 40;
    lijst.forEach(function (c, i) {
      var x = gap + (i % kol) * (kw + gap), y = top + Math.trunc(i / kol) * (kh + gap);
      fillRoundRect(x, y, kw, kh, KNOP_R, c.app ? C_SURFACE : C_SURFACE2); drawRoundRect(x, y, kw, kh, KNOP_R, c.app ? C_CYAN : C_SURFACE3);
      if (groot) { tekst(c.t, x + 16, y + (kh >> 1) - 14, 2, C_CYAN); tekstBasis(c.s, x + 16, y + (kh >> 1) + 8, 1, C_TEXT_DIM); }
      else tekst(c.t, x + 12, y + (kh >> 1) - 8, 2, C_CYAN);
      tekst('>', x + kw - 24, y + (kh >> 1) - 8, 2, C_TEXT_DIM);
      zone(x, y, kw, kh, c.fn);
    });
  }

  // ── BERICHT (screen_bericht.ino) ───────────────────────────────────────────
  var BER_HDR_H = 28, BER_KOL = 2, BER_GAP = 8, BER_NOOD_LBL_H = 18;
  function berNood() {
    var b = S.ber || {}, uit = [];
    (b.nood || []).forEach(function (n, i) { if (!n.alleenAnker || S.modus === 3) uit.push(i); });
    return uit;
  }
  function berRect(i, nP, nN) {
    var top = CONTENT_Y + BER_HDR_H + 22, rijenP = Math.ceil(nP / BER_KOL), rijen = rijenP + Math.ceil(nN / BER_KOL);
    var gh = Math.trunc((NAV_Y - 6 - top - BER_NOOD_LBL_H - BER_GAP * (rijen - 1)) / rijen), gw = Math.trunc((W - BER_GAP * (BER_KOL + 1)) / BER_KOL);
    var y0 = top, k = i;
    if (i >= nP) { k = i - nP; y0 += rijenP * (gh + BER_GAP) + BER_NOOD_LBL_H; }
    return { x: BER_GAP + (k % BER_KOL) * (gw + BER_GAP), y: y0 + Math.trunc(k / BER_KOL) * (gh + BER_GAP), w: gw, h: gh };
  }
  function berKnop(r, t, rand, aan) {
    fillRoundRect(r.x, r.y, r.w, r.h, 6, C_SURFACE); drawRoundRect(r.x, r.y, r.w, r.h, 6, rand);
    var size = 2, tw = t.length * 12;
    if (tw > r.w - 12) { size = 1; tw = t.length * 6; }
    if (tw > r.w - 8) { var mx = Math.trunc((r.w - 8) / 6); t = t.substr(0, mx - 1) + '.'; tw = t.length * 6; }
    tekst(t, r.x + ((r.w - tw) >> 1), r.y + (r.h >> 1) - (size === 2 ? 8 : 4), size, aan ? C_TEXT : C_DARK_GRAY);
  }
  function schermBericht() {
    fillRect(0, 0, W, H, C_BG);
    sbSchermTeken('BERICHT', C_CYAN);
    fillRect(0, CONTENT_Y, W, BER_HDR_H, C_SURFACE2);
    tekst('BERICHT AAN EIGENAAR', 10, CONTENT_Y + ((BER_HDR_H - 16) >> 1), 2, C_CYAN);
    var b = S.ber;
    if (!b) { tekst('Berichten worden geladen...', 10, CONTENT_Y + BER_HDR_H + 5, 1, C_TEXT_DIM); navBar(SC.BERICHT); return; }
    var aan = !!b.aan, presets = b.presets || [], nood = berNood(), nP = presets.length;
    if (!aan) tekst('Berichten staan UIT op deze boordcomputer - de eigenaar kan ze aanzetten via CONFIG', 10, CONTENT_Y + BER_HDR_H + 5, 1, C_AMBER);
    else tekst('Tik een bericht om het naar de eigenaar te sturen (je vult daarna je naam en telefoon in)', 10, CONTENT_Y + BER_HDR_H + 5, 1, C_TEXT_DIM);
    presets.forEach(function (t, i) {
      var r = berRect(i, nP, nood.length); berKnop(r, t, aan ? C_CYAN : C_SURFACE3, aan);
      if (aan) zone(r.x, r.y, r.w, r.h, function () { return { bericht: i }; });
    });
    if (nood.length) {
      var r0 = berRect(nP, nP, nood.length);
      tekst('NOODGEVAL - gaat meteen als alarm naar de eigenaar', BER_GAP + 2, r0.y - BER_NOOD_LBL_H + ((BER_NOOD_LBL_H - 8) >> 1), 1, C_RED_BRIGHT);
      nood.forEach(function (ni, k) {
        var r = berRect(nP + k, nP, nood.length); berKnop(r, b.nood[ni].tekst, aan ? C_RED_BRIGHT : C_SURFACE3, aan);
        if (aan) zone(r.x, r.y, r.w, r.h, function () { return { nood: ni }; });
      });
    }
    var f = S.berFlits;
    if (f && Date.now() < f.tot) { fillRect(0, NAV_Y - 20, W, 20, f.kl === 'fout' ? C_RED_BRIGHT : f.kl === 'nood' ? C_AMBER : C_GREEN); tekst(f.txt, 12, NAV_Y - 19, 2, C_BG); }
    navBar(SC.BERICHT);
  }

  // ── STAAND: IO, METEO, VICTRON, INFO, BERICHT (0.2.261231.2) ───────────────
  // Zoals BKOS op een staand scherm (CYD40V 320x480, SCREEN_SMALL: screen_info.ino pico_info_*,
  // screen_io.ino pico_io_*, screen_meteo.ino GTJ_COLS_VIS 1): één kolom, statusbalk 24 + navigatie 36.
  // Tekst in de maat die past; anders een maat kleiner of afgekapt — nooit buiten het scherm.
  function tekstPas(t, x, ym, maxw, size, kleur) {
    t = String(t == null ? '' : t);
    while (size > 1 && t.length * 6 * size > maxw) size--;
    if (t.length * 6 * size > maxw) { var n = Math.max(1, Math.trunc(maxw / (6 * size))); if (n < t.length) t = t.substr(0, Math.max(1, n - 1)) + '.'; }
    tekst(t, x, ym - 4 * size, size, kleur);
    return size;
  }
  function tekstMiddenPas(x, ym, w, t, size, kleur) {
    t = String(t == null ? '' : t);
    while (size > 1 && t.length * 6 * size > w - 8) size--;
    if (t.length * 6 * size > w - 4) t = t.substr(0, Math.max(1, Math.trunc((w - 4) / (6 * size)) - 1)) + '.';
    tekst(t, x + ((w - t.length * 6 * size) >> 1), ym - 4 * size, size, kleur);
  }
  function regelsKnip(t, max) {   // tekst in regels van max tekens, op spaties
    var w = String(t || '').split(' '), uit = [], r = '';
    w.forEach(function (x) { if (r && (r + ' ' + x).length > max) { uit.push(r); r = x; } else r = r ? r + ' ' + x : x; });
    if (r) uit.push(r);
    return uit;
  }
  function tabsStaand(y, h, labels, act, actie) {
    var n = labels.length, tw = Math.trunc(W / n);
    for (var i = 0; i < n; i++) {
      var x = i * tw, w = i === n - 1 ? W - x : tw, a = i === act;
      fillRect(x, y, w, h, a ? C_SURFACE2 : C_SURFACE);
      if (a) { hl(x + 4, y, w - 8, C_CYAN); hl(x + 4, y + 1, w - 8, C_CYAN); }
      if (i < n - 1) vl(x + w - 1, y + 4, h - 8, C_SURFACE3);
      tekstMiddenPas(x, y + (h >> 1), w, labels[i], 2, a ? C_CYAN : C_TEXT_DIM);
      zone(x, y, w, h, actie(i));
    }
    hl(0, y + h, W, C_SURFACE3);
  }
  function knopS(x, y, w, h, t, bg, fg) { fillRoundRect(x, y, w, h, KNOP_R, bg); tekstMiddenPas(x, y + (h >> 1), w, t, 2, fg); }

  // INFO (pico_info_*): tabbladen + één kolom velden (label boven, waarde eronder)
  function schermInfoStaand() {
    fillRect(0, 0, W, H, C_BG);
    sbStaand('BOOT & EIGENAAR', C_CYAN);
    var TH = 30, RH = 44;
    tabsStaand(CONTENT_Y, TH, ['BOOT', 'EIGENAAR', 'SYSTEEM'], infoTab, function (t) { return function () { return { infoTab: t }; }; });
    var d = S.info, y = CONTENT_Y + TH + 4;
    if (!d) { tekst('Gegevens worden geladen...', 10, y + 12, 1, C_TEXT_DIM); navStaand(SC.INFO); return; }
    function rij(k, label, waarde, num, verb) {
      fillRect(4, y, W - 8, RH - 2, k % 2 === 0 ? C_SURFACE : C_BG);
      tekst(label, 10, y + 6, 1, C_TEXT_DIM);
      if (verb) tekst('(alleen voor de eigenaar)', 10, y + 24, 1, C_DARK_GRAY);
      else if (num && waarde) { var t = waarde + ' m'; tekst(t, 10, y + 18, 2, C_TEXT); tekst(meterNaarFt(waarde), 10 + t.length * 12 + 8, y + 24, 1, C_TEXT_DIM); }
      else tekstPas(waarde || '(niet ingevuld)', 10, y + 26, W - 24, 2, waarde ? C_TEXT : C_DARK_GRAY);
      y += RH;
    }
    if (infoTab === 0) (d.boot || []).forEach(function (v, k) { rij(k, v[0], v[1], !!v[2], false); });
    else if (infoTab === 1) (d.eig || []).forEach(function (v, k) { rij(k, v[0], v[1] || '', false, v[1] === null); });
    else if (!d.sys) {
      fillRoundRect(6, y, W - 12, 96, 8, C_SURFACE);
      tekstMiddenPas(6, y + 24, W - 12, 'Alleen voor de eigenaar', 2, C_TEXT_DIM);
      var bw = 150, bx = (W - bw) >> 1, by = y + 48;
      fillRoundRect(bx, by, bw, 34, KNOP_R, C_CYAN); tekst('INLOGGEN', bx + ((bw - 96) >> 1), by + 9, 2, C_TEXT_DARK);
      zone(bx, by, bw, 34, function () { return { slot: true }; });
    } else {
      var sy = d.sys, nm = sy.naam && sy.naam !== 'BKOS-NUI' ? sy.naam : '';
      fillRect(4, y, W - 8, RH - 2, C_SURFACE2);
      tekst('Apparaatnaam', 10, y + 6, 1, C_TEXT_DIM);
      tekstPas(nm || '(niet ingesteld)', 10, y + 26, W - 24, 2, nm ? C_CYAN : C_DARK_GRAY);
      y += RH + 2;
      var rijen = (sy.l || []).concat(sy.r || []), R = 22;
      for (var i = 0; i < rijen.length && y + R <= NAV_Y - 2; i++) {
        var r = rijen[i].slice(); r[1] = String(r[1] || '').replace(/\u00B0/g, DEG);
        fillRect(4, y, W - 8, R, i % 2 === 0 ? C_SURFACE : C_BG);
        var lx = 10;
        if (r[0]) { tekst(r[0], 10, y + 7, 1, C_TEXT_DIM); lx = 10 + Math.max(r[0].length * 6 + 8, 72); }
        tekstPas(r[1], lx, y + 11, W - 14 - lx, 1, SYS_KLEUR(r[2]));
        y += R + 1;
      }
    }
    navStaand(SC.INFO);
  }

  // IO OVERZICHT (pico_io_*): rijen met label, naam, stand en AAN/UIT; bladeren onderaan
  function schermIOStaand() {
    fillRect(0, 0, W, H, C_BG);
    sbStaand('IO OVERZICHT', C_CYAN);
    var PH = 40, PY = NAV_Y - PH, RN = Math.max(8, Math.trunc((PY - CONTENT_Y) / 31)), RH = Math.trunc((PY - CONTENT_Y) / RN);
    var d = S.io, n = d ? (d.n || []).length : 0, nPag = Math.max(1, Math.ceil(n / RN));
    if (ioPagina > nPag - 1) ioPagina = nPag - 1;
    if (!d) tekst('IO wordt geladen...', 10, CONTENT_Y + 16, 1, C_TEXT_DIM);
    else {
      var kleuren = [C_LIGHT_OFF, C_LIGHT_COOLING, C_LIGHT_PENDING, C_GREEN], txt = ['UIT', 'KOELT', 'WACHT', 'AAN'];
      var SX = 160, SW = 46, TX = 212, TW = 70;
      for (var r = 0; r < RN; r++) {
        var k = ioPagina * RN + r, y = CONTENT_Y + r * RH, cy = y + (RH >> 1);
        fillRect(0, y, W, RH, (k % 2 === 0) ? C_SURFACE : C_BG); hl(0, y + RH - 1, W, C_SURFACE2);
        if (k >= n) continue;
        var isIn = d.r[k] === 1, st = ioStaat(k);
        tekst((d.lbl || [])[k] || String(k), 4, cy - 4, 1, C_TEXT_DIM);
        tekstPas(d.n[k] || '', 30, cy, SX - 34, 2, C_TEXT);
        fillRoundRect(SX, y + 6, SW, RH - 12, 4, kleuren[st]);
        tekst(txt[st], SX + ((SW - txt[st].length * 6) >> 1), cy - 4, 1, st === 3 ? C_TEXT_DARK : C_TEXT_DIM);
        if (isIn) { fillRoundRect(TX, y + 6, TW, RH - 12, 4, C_BLUE); tekst('INGANG', TX + ((TW - 36) >> 1), cy - 4, 1, C_WHITE); }
        else {
          var aan = d.o[k] === 1 || d.o[k] === 3, sl = aan ? 'AAN' : 'UIT';
          fillRoundRect(TX, y + 3, TW, RH - 6, 6, aan ? RGB(0, 140, 60) : C_SURFACE2);
          tekst(sl, TX + ((TW - sl.length * 12) >> 1), cy - 8, 2, aan ? C_WHITE : C_TEXT_DIM);
          zone(TX, y, TW, RH, (function (kk) { return function () { return { stuur: { t: 'io_toggle', i: kk } }; }; })(k));
        }
        fillCircle(W - 14, cy, 5, d.i[k] ? C_GREEN : C_DARK_GRAY);
      }
    }
    fillRect(0, PY, W, PH, C_SURFACE); hl(0, PY, W, C_SURFACE2);
    var voor = ioPagina > 0, achter = ioPagina < nPag - 1, BW = 104;
    knopS(4, PY + 5, BW, PH - 10, '< VORIG', voor ? C_SURFACE2 : C_SURFACE, voor ? C_TEXT : C_TEXT_DIM);
    knopS(W - 4 - BW, PY + 5, BW, PH - 10, 'VOLG >', achter ? C_SURFACE2 : C_SURFACE, achter ? C_TEXT : C_TEXT_DIM);
    tekstMiddenPas(BW + 8, PY + (PH >> 1), W - 2 * BW - 16, (ioPagina + 1) + '/' + nPag, 2, C_TEXT_DIM);
    if (voor) zone(0, PY, BW + 8, PH, function () { return { ioPagina: -1 }; });
    if (achter) zone(W - BW - 8, PY, BW + 8, PH, function () { return { ioPagina: 1 }; });
    navStaand(SC.IO);
  }

  // METEO: tabbladen over de hele breedte; WEER als blokken onder elkaar, GETIJ één kolom (GTJ_COLS_VIS 1)
  function schermMeteoStaand() {
    fillRect(0, 0, W, H, C_BG);
    var m = S.meteo, wx = sbStaand('METEO', C_CYAN);
    var info = m ? (m.geladen ? m.station + (m.upd ? ' ' + m.upd : '') : (m.wifi ? 'Ophalen...' : 'Geen WiFi')) : '';
    if (info) tekstPas(info, 56, SB_H >> 1, wx - 60, 1, C_TEXT_DIM);
    var tabs = ['WEER', 'GETIJ', 'LOCATIE', 'STROOM'];
    tabsStaand(CONTENT_Y, M_TAB_H, tabs, meteoTab, function (t) { return function () { return { meteoTab: t }; }; });
    var PY = M_PANEL_Y;
    if (meteoTab === 0 && meteoDetail >= 0) meteoDetailStaand(meteoDetail);
    else if (meteoTab === 1) getijTeken();
    else if (meteoTab === 3) stroomTeken();
    else if (meteoTab !== 0) {
      fillRoundRect(6, PY + 6, W - 12, 90, 8, C_SURFACE);
      tekstMidden(6, PY + 22, W - 12, tabs[meteoTab], C_CYAN, 2);
      regelsKnip('Dit tabblad is (nog) alleen op de boordcomputer zelf te zien', 46).forEach(function (r, i) { tekstMidden(6, PY + 52 + i * 12, W - 12, r, C_TEXT_DIM, 1); });
    } else if (!m || !m.geladen) {
      fillRoundRect(6, PY + 6, W - 12, 90, 8, C_SURFACE);
      tekstPas(m ? m.stad : '', 16, PY + 22, W - 32, 2, C_CYAN);
      regelsKnip(!m ? 'Weerdata laden...' : m.wifi ? 'Weerdata ophalen...' : 'Geen WiFi - kan geen weerdata laden', 24).forEach(function (r, i) { tekstMidden(6, PY + 44 + i * 18, W - 12, r, C_TEXT_DIM, 2); });
    } else weerStaand(m, PY);
    navStaand(SC.METEO);
  }
  function weerStaand(m, PY) {
    var extra = Math.max(0, H - 480), x = 6, w = W - 12, y = PY + 4, h = 118 + Math.min(24, extra >> 3);
    fillRoundRect(x, y, w, h, 8, C_SURFACE);
    weerIcoon(m.code, x + 40, y + 50, 48, !!m.dag);
    var TX = x + 84, TW = w - 84 - 78;
    tekstPas(m.stad, TX, y + 13, TW, 2, C_CYAN);
    tekst(m.temp, TX, y + 26, 3, C_TEXT); tekst(' ' + DEG + 'C', TX + String(m.temp).length * 18, y + 30, 1, C_TEXT_DIM);
    var d0 = (m.dagen || [])[0] || [0, 0, 0, '', 0];
    tekstPas('max ' + Number(d0[1]).toFixed(1) + DEG + ' min ' + Number(d0[2]).toFixed(1) + DEG, TX, y + 58, TW, 1, C_TEXT_DIM);
    tekstPas(m.oms, TX, y + 76, TW, 2, C_TEXT);
    windKompas(x + w - 40, y + 48, 28, m.wdir, m.bft);
    tekstPas('Wind: ' + m.wr + ' B' + m.bft + ' (' + m.ms + ' m/s)  stoten: B' + m.bftmax, x + 10, y + h - 12, w - 20, 1, C_TEXT_DIM);
    var y2 = y + h + 6, h2 = 74 + Math.min(36, extra >> 2);
    fillRoundRect(x, y2, w, h2, 8, C_SURFACE);
    tekst('DAGLICHT', x + 10, y2 + 7, 1, C_CYAN);
    if (m.zop) {
      var cx = x + (w >> 1), cy = y2 + h2 - 18;
      hl(x + 10, cy, w - 20, C_SURFACE2);
      zonBoog(cx, cy, Math.min(70, h2 - 32), m.frac, !!m.dag);
      tekst(m.zop, x + 10, cy + 5, 1, RGB(255, 200, 80)); tekst(m.zon, x + w - m.zon.length * 6 - 10, cy + 5, 1, RGB(255, 200, 80));
      tekstMidden(x, cy + 5, w, m.duur, C_TEXT_DIM, 1);
    } else tekstMidden(x, y2 + (h2 >> 1) - 4, w, 'Geen zondata', C_TEXT_DIM, 1);
    var navY = y2 + h2 + 6, navH = 24, dy = navY + navH + 4, dh = Math.min(230, NAV_Y - 4 - dy), dw = Math.trunc((W - 12) / 4) - 4;
    fillRect(6, navY, W - 12, navH, C_SURFACE);
    var kl = meteoDag > 0, kr = meteoDag + 4 < 7;
    knopKlein(6, navY, 40, navH, '<', kl ? C_SURFACE2 : C_SURFACE, kl ? C_TEXT : C_TEXT_DIM);
    knopKlein(W - 46, navY, 40, navH, '>', kr ? C_SURFACE2 : C_SURFACE, kr ? C_TEXT : C_TEXT_DIM);
    if (kl) zone(0, navY, 50, navH, function () { return { meteoDag: -1 }; });
    if (kr) zone(W - 50, navY, 50, navH, function () { return { meteoDag: 1 }; });
    tekstMidden(46, navY + 8, W - 92, 'Dag ' + (meteoDag + 1) + '-' + Math.min(meteoDag + 4, 7) + ' van 7', C_TEXT_DIM, 1);
    var afk = ['Zo', 'Ma', 'Di', 'Wo', 'Do', 'Vr', 'Za'];
    for (var j = 0; j < 4; j++) {
      var di = meteoDag + j; if (di >= 7) break;
      var dd = (m.dagen || [])[di]; if (!dd) continue;
      var bx = 6 + j * (dw + 4), vndg = di === 0;
      fillRoundRect(bx, dy, dw, dh, 6, vndg ? C_SURFACE2 : C_SURFACE);
      var nm = di === 0 ? 'Vndg' : di === 1 ? 'Mrgn' : afk[(m.wday + di) % 7];
      tekstMidden(bx, dy + 8, dw, nm, vndg ? C_CYAN : C_TEXT_DIM, 1);
      weerIcoon(dd[0], bx + (dw >> 1), dy + (dh >> 1) - 10, 30, true);
      tekstMiddenPas(bx, dy + dh - 30, dw, Math.round(dd[1]) + '/' + Math.round(dd[2]) + DEG, 2, C_TEXT);
      tekstMidden(bx, dy + dh - 14, dw, dd[3] + ' B' + dd[4], C_TEXT_DIM, 1);
      drawRoundRect(bx, dy, dw, dh, 6, vndg ? C_CYAN : C_SURFACE3);
      zone(bx, dy, dw, dh, (function (dag) { return function () { return { meteoDetail: dag }; }; })(di));
    }
  }
  function meteoDetailStaand(di) {
    var PY = M_PANEL_Y, m = S.meteoDag;
    fillRect(0, PY, W, NAV_Y - PY, C_BG);
    var nbY = PY + 2, nbH = 28;
    fillRect(0, nbY, W, nbH, C_SURFACE);
    fillRoundRect(4, nbY + 2, 62, nbH - 4, KNOP_R, C_SURFACE2); tekst('< TERUG', 4 + ((62 - 42) >> 1), nbY + ((nbH - 8) >> 1), 1, C_CYAN);
    zone(0, nbY, 70, nbH, function () { return { meteoDetail: -1 }; });
    var vg = di > 0, vl2 = di < 6;
    knopKlein(W - 84, nbY + 2, 38, nbH - 4, '<', vg ? C_SURFACE2 : C_SURFACE, vg ? C_TEXT : C_TEXT_DIM);
    knopKlein(W - 42, nbY + 2, 38, nbH - 4, '>', vl2 ? C_SURFACE2 : C_SURFACE, vl2 ? C_TEXT : C_TEXT_DIM);
    if (vg) zone(W - 86, nbY, 42, nbH, function () { return { meteoDetail: di - 1 }; });
    if (vl2) zone(W - 44, nbY, 44, nbH, function () { return { meteoDetail: di + 1 }; });
    if (!m || m.d !== di) { tekstMidden(0, PY + 120, W, 'Laden...', C_TEXT_DIM, 2); return; }
    tekstMiddenPas(70, nbY + (nbH >> 1), W - 70 - 88, m.label, 2, C_TEXT);
    var hY = nbY + nbH + 2, hH = 52;
    fillRect(0, hY, W, hH, C_SURFACE);
    weerIcoon(m.code, 26, hY + (hH >> 1), 30, true);
    tekstPas(m.oms, 52, hY + 12, W - 58, 2, C_TEXT);
    tekst('Max ' + m.tmax + DEG + 'C  Min ' + m.tmin + DEG + 'C  ' + m.wr + ' B' + m.bft, 52, hY + 26, 1, C_TEXT_DIM);
    if (m.zop) tekst(String.fromCharCode(30) + m.zop + '  ' + String.fromCharCode(31) + m.zon, 52, hY + 38, 1, RGB(255, 200, 80));
    var gY = hY + hH + 2, gH = 92 + Math.min(60, Math.max(0, H - 480) >> 2), u = m.uur, cw = Math.trunc(W / 24), x0 = (W - 24 * cw) >> 1;
    if (!u) { fillRect(0, gY, W, gH, C_SURFACE); tekstMidden(0, gY + (gH >> 1) - 4, W, 'Uurdata nog niet geladen', C_TEXT_DIM, 1); }
    else {
      var tmin = m.tmin - 3, tmax = m.tmax + 3; if (tmax <= tmin) tmax = tmin + 10;
      for (var h = 0; h < 24; h++) {
        var x = x0 + h * cw; fillRect(x, gY, cw, gH - 14, wolkKleur(u[h][0]));
        var pr = u[h][1]; if (pr > 5) { var bh = Math.trunc(pr * (gH - 18) / 100); fillRect(x + 2, gY + gH - 14 - bh, cw - 4, bh, RGB(30, 90, 220)); }
        if (h % 3 === 0) tekst((h < 10 ? '0' : '') + h, x, gY + gH - 12, 1, C_TEXT_DIM);
      }
      var ty = function (t) { var yy = gY + gH - 14 - 4 - Math.trunc((t - tmin) / (tmax - tmin) * (gH - 22)); return Math.max(gY + 2, Math.min(gY + gH - 16, yy)); };
      var pxv = -1, pyv = -1;
      for (var h2 = 0; h2 < 24; h2++) {
        var x2 = x0 + h2 * cw + (cw >> 1), y2 = ty(u[h2][2]);
        if (pxv >= 0) { drawLine(pxv, pyv, x2, y2, RGB(255, 130, 20)); drawLine(pxv, pyv + 1, x2, y2 + 1, RGB(200, 90, 10)); }
        fillCircle(x2, y2, 2, RGB(255, 200, 60)); pxv = x2; pyv = y2;
      }
      for (var h3 = 0; h3 < 24; h3 += 6) { var x3 = x0 + h3 * cw + (cw >> 1), y3 = ty(u[h3][2]); tekst(Math.round(u[h3][2]) + DEG, x3 - 6, Math.max(gY + 2, y3 - 10), 1, RGB(255, 200, 60)); }
    }
    var tY = gY + gH + 2, ch = Math.trunc((NAV_Y - 2 - tY) / 12), cwt = W >> 1;
    if (!u) { tekstMidden(0, tY + 20, W, 'WiFi vereist voor uurdata', C_TEXT_DIM, 1); return; }
    for (var i = 0; i < 24; i++) {
      var col = Math.trunc(i / 12), rij = i % 12, cx = col * cwt, cy = tY + rij * ch;
      fillRect(cx, cy, cwt - (col ? 0 : 1), ch - 1, (rij % 2 === 0) ? C_SURFACE : C_SURFACE2);
      tekst((i < 10 ? '0' : '') + i + ':00', cx + 4, cy + ((ch - 8) >> 1), 1, C_TEXT_DIM);
      weerIcoon(u[i][3], cx + 50, cy + (ch >> 1), 10, i >= 6 && i < 21);
      tekst(Math.round(u[i][2]) + DEG, cx + 66, cy + ((ch - 8) >> 1), 1, C_TEXT);
      var p2 = u[i][1];
      if (p2 > 0) { tekst(p2 + '%', cx + 92, cy + ((ch - 8) >> 1), 1, RGB(80, 150, 255)); fillRect(cx + 118, cy + ch - 4, Math.trunc(p2 * (cwt - 122) / 100), 3, RGB(30, 90, 220)); }
    }
  }
  function getijStaand() {
    var PY = M_PANEL_Y, g = S.getij, HDR = 30, NOW = 44, RH = 50, STRIP = 56;
    fillRect(0, PY, W, NAV_Y - PY, C_BG);
    var tabelY = PY + HDR + NOW + 4, rowsN = Math.max(1, Math.trunc((NAV_Y - 2 - tabelY) / RH));
    var ext = g ? g.ext : [], n = ext.length, nu = g ? g.nu : 0, prev = -1, next = -1;
    for (var i = 0; i < n; i++) { if (ext[i][0] < nu) prev = i; else if (next < 0) { next = i; break; } }
    var maxSc = Math.max(0, n - rowsN);
    if (getijScroll < 0) getijScroll = Math.min(Math.max(prev, 0), maxSc);
    getijScroll = Math.min(getijScroll, maxSc);
    var voor = getijScroll > 0, achter = getijScroll < maxSc, bw = Math.trunc((W - 16) / 3);
    knopS(4, PY + 3, bw, HDR - 6, '< VOOR', voor ? C_SURFACE2 : C_SURFACE, voor ? C_TEXT : C_TEXT_DIM);
    knopS(8 + bw, PY + 3, bw, HDR - 6, 'NU', C_SURFACE2, C_AMBER);
    knopS(12 + 2 * bw, PY + 3, bw, HDR - 6, 'VOLG >', achter ? C_SURFACE2 : C_SURFACE, achter ? C_TEXT : C_TEXT_DIM);
    if (voor) zone(4, PY, bw, HDR, function () { return { getijScroll: Math.max(0, getijScroll - rowsN) }; });
    zone(8 + bw, PY, bw, HDR, function () { return { getijScroll: Math.min(Math.max(prev, 0), maxSc) }; });
    if (achter) zone(12 + 2 * bw, PY, bw, HDR, function () { return { getijScroll: Math.min(maxSc, getijScroll + rowsN) }; });
    var nowY = PY + HDR;
    fillRect(0, nowY, W, NOW, RGB(8, 18, 36)); hl(0, nowY, W, C_SURFACE2); hl(0, nowY + NOW - 1, W, C_SURFACE2);
    if (!g) { tekstMidden(0, tabelY + 30, W, 'Getijdata laden...', C_TEXT_DIM, 2); return; }
    var md = g.maand, spring = (Math.cos(2 * Math.PI * md / 29.53) + 1) / 2;
    maanSymbool(W - 20, nowY + 22, 11, md / 29.53);
    var sp = spring > 0.7 ? 'springtij' : spring < 0.3 ? 'doodtij' : 'gemidd.';
    tekst(sp, W - 36 - sp.length * 6, nowY + 8, 1, spring > 0.7 ? C_RED_BRIGHT : C_TEXT_DIM);
    tekst(g.maan, W - 36 - String(g.maan).length * 6, nowY + 28, 1, RGB(200, 210, 150));
    tekst('Station', 8, nowY + 6, 1, C_TEXT_DIM);
    tekstPas(g.station + (n ? ' RWS' : ''), 56, nowY + 10, W - 56 - 100, 1, C_CYAN);
    zone(0, nowY, W - 40, NOW, function () { return { getijKies: true }; });
    if (n && prev >= 0 && next >= 0) {
      var a = ext[prev], b = ext[next], fr = (nu - a[0]) / (b[0] - a[0]), wsLat = (a[2] + fr * (b[2] - a[2])) / 100 - g.latoff / 100, rich = b[2] > a[2] ? 1 : -1, blauw = RGB(80, 150, 255);
      var wy = nowY + 22;
      if (rich > 0) fillTriangle(14, wy, 8, wy + 12, 20, wy + 12, C_GREEN); else fillTriangle(14, wy + 12, 8, wy, 20, wy, blauw);
      var wt = (wsLat >= 0 ? '+' : '') + wsLat.toFixed(2) + 'm LAT';
      tekst(wt, 26, wy - 1, 2, C_CYAN);
      tekst(rich > 0 ? 'opkomend' : 'afgaand', 30 + wt.length * 12, wy + 5, 1, rich > 0 ? C_GREEN : blauw);
    } else tekst(n ? 'Waterstand onbekend' : 'Geen getijdata', 8, nowY + 26, 1, C_TEXT_DIM);
    if (!n) {
      tekstMidden(0, tabelY + 30, W, 'Geen getijdata', C_TEXT_DIM, 2);
      tekstMidden(0, tabelY + 60, W, g.wifi ? 'Data wordt opgehaald...' : 'Verbind met WiFi om data op te halen', C_TEXT_DIM, 1);
      return;
    }
    var afk = ['Zo', 'Ma', 'Di', 'Wo', 'Do', 'Vr', 'Za'], bx = 6, colW = W - 12;
    var dPrev = prev >= 0 && nu - ext[prev][0] < 1800, dNext = next >= 0 && ext[next][0] - nu < 1800;
    for (var r = 0; r < rowsN; r++) {
      var idx = getijScroll + r, ey = tabelY + r * RH;
      if (idx >= n) break;
      var e = ext[idx], hw = !!e[1], verl = e[0] < nu, weekend = e[4] === 0 || e[4] === 6;
      var mk = (dPrev && !dNext) ? idx === prev : (dNext && !dPrev) ? idx === next : (idx === prev || idx === next);
      var bc, bs;
      if (mk) { bc = hw ? RGB(0, 60, 130) : RGB(20, 40, 80); bs = hw ? RGB(0, 80, 160) : RGB(25, 55, 110); }
      else if (verl) { bc = RGB(12, 18, 35); bs = RGB(8, 13, 26); }
      else if (weekend) { bc = hw ? RGB(0, 45, 110) : RGB(15, 28, 55); bs = hw ? RGB(50, 30, 0) : RGB(35, 20, 5); }
      else if (hw) { bc = RGB(0, 45, 110); bs = RGB(0, 60, 135); }
      else { bc = RGB(15, 28, 55); bs = RGB(10, 35, 70); }
      fillRoundRect(bx, ey, colW, RH - 2, 3, bc);
      fillRect(bx + 1, ey + 1, STRIP - 1, RH - 4, bs);
      if (mk) drawRoundRect(bx, ey, colW, RH - 2, 3, C_AMBER);
      var dk = verl ? C_TEXT_DIM : mk ? C_AMBER : weekend ? C_AMBER : hw ? C_CYAN : RGB(100, 160, 255);
      var dn = afk[e[4]]; tekst(dn, bx + ((STRIP - dn.length * 18) >> 1), ey + 4, 3, dk);
      tekst((e[5] < 10 ? '0' : '') + e[5] + '-' + (e[6] < 10 ? '0' : '') + e[6], bx + 5, ey + 32, 1, dk);
      var rx = bx + STRIP + 8, hk = verl ? C_TEXT_DIM : mk ? C_AMBER : hw ? C_CYAN : RGB(80, 150, 255), tk = verl ? C_TEXT_DIM : mk ? C_AMBER : C_TEXT;
      var my = ey + 7, tijd = (e[7] < 10 ? '0' : '') + e[7] + ':' + (e[8] < 10 ? '0' : '') + e[8], lat = e[3] / 100, nap = e[2] / 100;
      tekst(tijd, rx, my, 2, tk);
      tekst(hw ? 'HW' : 'LW', rx + 70, my, 2, hk);
      var lt = (lat >= 0 ? '+' : '') + lat.toFixed(2) + 'm';
      tekst(lt, rx + 106, my, 2, hk); tekst('LAT', rx + 106 + lt.length * 12 + 4, my + 6, 1, hk);
      tekst('(' + (nap >= 0 ? '+' : '') + nap.toFixed(2) + 'm NAP)', rx, my + 22, 1, verl ? C_DARK_GRAY : C_TEXT_DIM);
    }
  }

  // VICTRON: tabbladen DATA/CONFIG; kaarten over de hele breedte met de meetwaarden onder de naam
  function vicKaartStaand(a, y) {
    var X = 6, KW = W - 12, KH = 100, vers = a.l >= 0 && a.l < 60, lx = X + 14;
    fillRoundRect(X, y, KW, KH - 4, 6, C_SURFACE); drawRoundRect(X, y, KW, KH - 4, 6, vers ? C_CYAN : C_SURFACE2);
    fillCircle(lx, y + 16, 6, vers ? C_GREEN : RGB(60, 80, 100));
    var lf = a.l >= 0 ? vicLeeftijd(a.l) : '';
    if (lf) tekst(lf, X + KW - lf.length * 6 - 10, y + 6, 1, vers ? C_TEXT_DIM : RGB(60, 70, 90));
    tekstPas(a.n, lx + 14, y + 16, KW - 44 - (lf ? lf.length * 6 + 8 : 0), 2, vers ? C_TEXT : C_TEXT_DIM);
    tekstPas(a.ty + (a.st && vers ? '  ' + a.st : ''), lx + 14, y + 33, KW - 36, 1, C_TEXT_DIM);
    hl(X + 8, y + 42, KW - 16, C_SURFACE2);
    var mx = X + (KW >> 1) + 6;
    tekst('ACCU', X + 12, y + 48, 1, C_TEXT_DIM); tekst('ZON', mx, y + 48, 1, C_TEXT_DIM);
    if (a.v >= 0) tekst(a.v.toFixed(2) + 'V', X + 12, y + 59, 2, vers ? C_TEXT : C_TEXT_DIM); else tekst('--.-V', X + 12, y + 63, 1, C_TEXT_DIM);
    if (a.w >= 0) tekst(a.w + 'W', mx, y + 59, 2, vers ? C_GREEN : C_TEXT_DIM); else tekst('--W', mx, y + 63, 1, C_TEXT_DIM);
    tekst(a.y >= 0 && vers ? (a.y >= 1000 ? 'Dag: ' + (a.y / 1000).toFixed(2) + ' kWh' : 'Dag: ' + Math.round(a.y) + ' Wh') : 'Dag: geen data', X + 12, y + 81, 1, C_TEXT_DIM);
    if (!a.k) tekst('! Sleutel niet ingesteld', mx, y + 81, 1, C_AMBER);
    else if (a.v > 60) tekst('! Sleutel fout?', mx, y + 81, 1, C_RED_BRIGHT);
  }
  function schermVictronStaand() {
    fillRect(0, 0, W, H, C_BG);
    sbStaand('VICTRON', C_CYAN);
    var TH = 30, v = S.vic, PY = CONTENT_Y + TH + 2;
    tabsStaand(CONTENT_Y, TH, ['DATA', 'CONFIG'], vicTab, function (t) { return function () { return { vicTab: t }; }; });
    if (!v) { tekstMidden(0, PY + 80, W, 'Gegevens laden...', C_TEXT_DIM, 2); navStaand(SC.VICTRON); return; }
    if (vicTab === 0) {
      if (!v.a.length) regelsKnip('Geen apparaten. Ga naar CONFIG om in te stellen.', 48).forEach(function (r, i) { tekstMidden(0, PY + 120 + i * 12, W, r, C_TEXT_DIM, 1); });
      for (var k = 0; k < v.a.length && PY + 4 + (k + 1) * 100 <= NAV_Y; k++) vicKaartStaand(v.a[k], PY + 4 + k * 100);
    } else {
      var y = PY + 8;
      tekst('GEKOPPELDE APPARATEN', 10, y, 1, C_CYAN); y += 14;
      if (!v.a.length) { tekst('Nog geen apparaten gekoppeld.', 14, y + 4, 1, C_TEXT_DIM); y += 20; }
      for (var j = 0; j < v.a.length && y + 54 < NAV_Y - 40; j++) {
        var a = v.a[j]; fillRoundRect(6, y, W - 12, 52, 6, C_SURFACE);
        fillCircle(20, y + 14, 6, a.k ? C_GREEN : C_AMBER);
        tekstPas(a.n, 34, y + 14, W - 44, 2, C_TEXT);
        tekstPas(a.ty + '  ' + a.mac, 14, y + 32, W - 28, 1, C_TEXT_DIM);
        tekst(a.k ? 'sleutel ingesteld' : 'sleutel ontbreekt', 14, y + 40, 1, a.k ? C_GREEN : C_AMBER);
        if (a.r) tekst(a.r + ' dBm', W - 14 - (String(a.r).length + 4) * 6, y + 40, 1, C_TEXT_DIM);
        y += 58;
      }
      y += 4; tekst('ONTDEKT IN DE BUURT' + (v.scan ? ' (scan)' : ''), 10, y, 1, C_CYAN); y += 14;
      if (!v.o.length) { tekst('Geen andere Victron-apparaten.', 14, y + 4, 1, C_TEXT_DIM); y += 20; }
      for (var q = 0; q < v.o.length && y + 40 < NAV_Y - 40; q++) {
        var o = v.o[q]; fillRoundRect(6, y, W - 12, 38, 6, C_SURFACE2);
        tekstPas(o.n, 14, y + 12, W - 28, 2, C_TEXT_DIM);
        tekstPas(o.ty + '  ' + o.mac + '  ' + o.r + ' dBm', 14, y + 30, W - 28, 1, C_TEXT_DIM);
        y += 44;
      }
      regelsKnip('Koppelen en sleutels invoeren doe je op de boordcomputer zelf (VICTRON > CONFIG).', 50).forEach(function (r, i, l) {
        tekstMidden(0, NAV_Y - 8 - (l.length - i) * 12, W, r, C_TEXT_DIM, 1);
      });
    }
    navStaand(SC.VICTRON);
  }

  // BERICHT: twee kolommen knoppen, uitleg over twee regels
  function schermBerichtStaand() {
    fillRect(0, 0, W, H, C_BG);
    sbStaand('BERICHT', C_CYAN);
    var HH = 28, GAP = 6, KOL = 2, LBL = 18;
    fillRect(0, CONTENT_Y, W, HH, C_SURFACE2);
    tekstPas('BERICHT AAN EIGENAAR', 8, CONTENT_Y + (HH >> 1), W - 16, 2, C_CYAN);
    var b = S.ber, y = CONTENT_Y + HH + 6;
    if (!b) { tekst('Berichten worden geladen...', 8, y, 1, C_TEXT_DIM); navStaand(SC.BERICHT); return; }
    var aan = !!b.aan, presets = b.presets || [], nood = berNood(), nP = presets.length, nN = nood.length;
    var uitleg = aan ? 'Tik een bericht om het naar de eigenaar te sturen (je vult daarna je naam en telefoon in)'
                     : 'Berichten staan UIT op deze boordcomputer - de eigenaar kan ze aanzetten via CONFIG';
    var rg = regelsKnip(uitleg, Math.trunc((W - 16) / 6));
    rg.forEach(function (r, i) { tekst(r, 8, y + i * 11, 1, aan ? C_TEXT_DIM : C_AMBER); });
    var top = y + rg.length * 11 + 6, rijenP = Math.ceil(nP / KOL), rijen = rijenP + Math.ceil(nN / KOL);
    var gh = Math.min(64, Math.trunc((NAV_Y - 6 - top - (nN ? LBL : 0) - GAP * Math.max(0, rijen - 1)) / Math.max(1, rijen))), gw = Math.trunc((W - GAP * (KOL + 1)) / KOL);
    function rect(i) {
      var k = i, y0 = top;
      if (i >= nP) { k = i - nP; y0 += rijenP * (gh + GAP) + LBL; }
      return { x: GAP + (k % KOL) * (gw + GAP), y: y0 + Math.trunc(k / KOL) * (gh + GAP), w: gw, h: gh };
    }
    presets.forEach(function (t, i) {
      var r = rect(i); berKnop(r, t, aan ? C_CYAN : C_SURFACE3, aan);
      if (aan) zone(r.x, r.y, r.w, r.h, function () { return { bericht: i }; });
    });
    if (nN) {
      var r0 = rect(nP);
      tekstPas('NOODGEVAL - gaat meteen als alarm naar de eigenaar', GAP + 2, r0.y - (LBL >> 1), W - 2 * GAP, 1, C_RED_BRIGHT);
      nood.forEach(function (ni, k) {
        var r = rect(nP + k); berKnop(r, b.nood[ni].tekst, aan ? C_RED_BRIGHT : C_SURFACE3, aan);
        if (aan) zone(r.x, r.y, r.w, r.h, function () { return { nood: ni }; });
      });
    }
    var f = S.berFlits;
    if (f && Date.now() < f.tot) { fillRect(0, NAV_Y - 22, W, 22, f.kl === 'fout' ? C_RED_BRIGHT : f.kl === 'nood' ? C_AMBER : C_GREEN); tekstPas(f.txt, 8, NAV_Y - 11, W - 16, 2, C_BG); }
    navStaand(SC.BERICHT);
  }

  // Foto laden uit een URL. fotoNu = { url, img }; de uitsnede (cover, gecentreerd) hangt af van de richting:
  // liggend 5:3, staand 2:3 — bij een 800x480-foto is dat het middelste stuk van 320 breed, zoals op het toestel.
  // Vroeger werd de foto op het formaat van dat moment (W x H) gemaakt maar altijd als 800 breed gelezen: wie
  // de pagina staand opende kreeg een foto in strepen, en na draaien naar liggend een half zwart scherm.
  var fotoNu = null, fotoBezig = null, f565Sleutel = '';
  function fotoUitsnede(img, w, h) {
    var iw = img.naturalWidth || img.width, ih = img.naturalHeight || img.height, sc = Math.max(w / iw, h / ih);
    var sw = w / sc, sh = h / sc;
    return { sx: (iw - sw) / 2, sy: (ih - sh) / 2, sw: sw, sh: sh };
  }
  function foto565Klaar() {
    if (!fotoNu || !fotoNu.img || typeof document === 'undefined') return;
    var sl = fotoNu.url + '|' + W + 'x' + H;
    if (sl === f565Sleutel && foto565) return;
    var c = document.createElement('canvas'); c.width = W; c.height = H; var x = c.getContext('2d'), u = fotoUitsnede(fotoNu.img, W, H);
    x.drawImage(fotoNu.img, u.sx, u.sy, u.sw, u.sh, 0, 0, W, H);
    var d = x.getImageData(0, 0, W, H).data, o = new Uint16Array(W * H);
    for (var i = 0; i < W * H; i++) o[i] = ((d[i * 4] >> 3) << 11) | ((d[i * 4 + 1] >> 2) << 5) | (d[i * 4 + 2] >> 3);   // zoals de JPEG-decoder in de firmware
    foto565 = o; f565Sleutel = sl;
  }
  function laadFoto(url, klaar) {
    if (!url || (fotoNu && fotoNu.url === url) || fotoBezig === url) return;
    fotoBezig = url;
    var img = new Image();
    img.onload = function () {
      if (fotoBezig !== url) return;
      fotoBezig = null; fotoNu = { url: url, img: img }; f565Sleutel = '';
      if (klaar) klaar();
    };
    img.onerror = function () { if (fotoBezig === url) fotoBezig = null; };
    img.src = url;
  }

  // ── Publieke API ───────────────────────────────────────────────────────────
  // Tekenen gebeurt in fb (W x H, zoals het toestel). In de browser komt dat in een losse buffer-canvas (oc) en
  // wordt de zichtbare canvas op de echte schermresolutie gezet (CSS-maat x devicePixelRatio): eerst de foto
  // (volle resolutie, vloeiend geschaald), daarover het scherm — eerst met naaste-pixel naar een geheel veelvoud
  // vergroot (up) en dan vloeiend naar de eindmaat, zodat letters scherp blijven zonder trapjes of waas.
  // Zonder browser (node-test) blijft het oude pad: putImageData op de canvas zelf.
  var cv, ctx, imgData, u32, opties = {}, hoogRes = false, oc = null, octx = null, up = null, uctx = null;
  function bufferMaken() {
    if (hoogRes) { oc.width = W; oc.height = H; imgData = octx.createImageData(W, H); }
    else { cv.width = W; cv.height = H; imgData = ctx.createImageData(W, H); }
    u32 = new Uint32Array(imgData.data.buffer);
  }
  function presenteer() {
    if (!hoogRes) { ctx.putImageData(imgData, 0, 0); return; }
    octx.putImageData(imgData, 0, 0);
    var r = cv.getBoundingClientRect(), dpr = (typeof window !== 'undefined' && window.devicePixelRatio) || 1;
    var bw = Math.round(r.width * dpr), bh = Math.round(r.height * dpr);
    if (!(bw > 0 && bh > 0)) { bw = W; bh = H; }
    var sc = Math.min(1, 4096 / bw, 4096 / bh); bw = Math.max(1, Math.round(bw * sc)); bh = Math.max(1, Math.round(bh * sc));
    if (cv.width !== bw || cv.height !== bh) { cv.width = bw; cv.height = bh; }
    var k = Math.max(1, Math.min(4, Math.ceil(Math.max(bw / W, bh / H)))), bron = oc;
    if (k > 1) {
      if (up.width !== W * k || up.height !== H * k) { up.width = W * k; up.height = H * k; }
      uctx.imageSmoothingEnabled = false; uctx.clearRect(0, 0, up.width, up.height); uctx.drawImage(oc, 0, 0, W * k, H * k); bron = up;
    }
    ctx.clearRect(0, 0, bw, bh);
    ctx.imageSmoothingEnabled = true; ctx.imageSmoothingQuality = 'high';
    if (fotoLaag && fotoNu && fotoNu.img) { var u = fotoUitsnede(fotoNu.img, W, H); ctx.drawImage(fotoNu.img, u.sx, u.sy, u.sw, u.sh, 0, 0, bw, bh); }
    ctx.drawImage(bron, 0, 0, W * k, H * k, 0, 0, bw, bh);
  }
  function init(canvas, opt) {
    cv = canvas; opties = opt || {}; ctx = cv.getContext('2d');
    hoogRes = typeof document !== 'undefined' && !!cv.getBoundingClientRect && !!document.createElement;
    if (hoogRes) {
      oc = document.createElement('canvas'); octx = oc.getContext('2d');
      up = document.createElement('canvas'); uctx = up.getContext('2d');
      if (typeof ResizeObserver !== 'undefined') new ResizeObserver(function () { if (opties.opnieuw) opties.opnieuw(); }).observe(cv);
    }
    bufferMaken();
    function pos(e) { var r = cv.getBoundingClientRect(); return { x: Math.floor((e.clientX - r.left) * W / r.width), y: Math.floor((e.clientY - r.top) * H / r.height) }; }
    var langTimer = null, langGedaan = false, sleep = null;
    // Vegen om te scrollen (huispaneel), zoals hw_touch_drag_dy op het toestel
    cv.addEventListener('pointermove', function (e) {
      if (!sleep || S.scherm !== SC.HAVEN || hvMaxScroll <= 0) return;
      var p = pos(e), dy = p.y - sleep.y;
      if (!sleep.actief && Math.abs(dy) < 12) return;
      sleep.actief = true; clearTimeout(langTimer); langGedaan = true;   // geen klik/lang-druk meer na vegen
      var nieuw = Math.max(0, Math.min(hvMaxScroll, hvScroll - dy));
      sleep.y = p.y;
      if (nieuw !== hvScroll) { hvScroll = nieuw; teken(); }
    });
    cv.addEventListener('pointerdown', function (e) {
      var p = pos(e); langGedaan = false; clearTimeout(langTimer); sleep = { y: p.y, actief: false };
      langTimer = setTimeout(function () { if (langKlik(p.x, p.y)) langGedaan = true; }, 700);   // LANG_DRUK_MS op het toestel
    });
    ['pointerup', 'pointercancel', 'pointerleave'].forEach(function (ev) { cv.addEventListener(ev, function () { clearTimeout(langTimer); sleep = null; }); });
    cv.addEventListener('contextmenu', function (e) { e.preventDefault(); });   // lang drukken op touch opent anders een menu
    cv.addEventListener('click', function (e) {
      if (langGedaan) { langGedaan = false; return; }   // lang ingedrukt: de korte actie niet ook nog uitvoeren
      var p = pos(e); klik(p.x, p.y);
    });
  }
  function treffer(z, x, y) { return z.cirkel ? ((x - z.x) * (x - z.x) + (y - z.y) * (y - z.y) <= z.r * z.r) : (x >= z.x && x < z.x + z.w && y >= z.y && y < z.y + z.h); }
  function langKlik(x, y) {
    for (var i = 0; i < zones.length; i++) {
      var z = zones[i]; if (!treffer(z, x, y)) continue;
      if (!z.lang) return false;
      var a = z.lang();
      if (a && a.sbPaneelDicht) { sbPaneelOpen = false; delete a.sbPaneelDicht; teken(); }
      if (a && opties.actie) opties.actie(a);
      return true;
    }
    return false;
  }
  function klik(x, y) {
    for (var i = 0; i < zones.length; i++) {
      var z = zones[i], hit = z.cirkel ? ((x - z.x) * (x - z.x) + (y - z.y) * (y - z.y) <= z.r * z.r) : (x >= z.x && x < z.x + z.w && y >= z.y && y < z.y + z.h);
      if (!hit) continue;
      var a = z.fn(); if (!a) return;
      if (a.sbPaneel) { sbPaneelOpen = !sbPaneelOpen; teken(); return; }
      if (a.sbPaneelDicht) {
        sbPaneelOpen = false;
        if (a.stuur) { a = { stuur: a.stuur }; }
        else if (a.slotTik || a.slotLang) { a = { slotTik: a.slotTik, slotLang: a.slotLang }; }
        else if (a.ga != null) { a = { gaNaar: a.ga }; } else { teken(); return; }
      }
      if (a.navScroll) { navScroll = Math.max(0, navScroll + a.navScroll); teken(); return; }
      if (a.hvScroll) { hvScroll = Math.max(0, Math.min(hvMaxScroll, hvScroll + a.hvScroll)); teken(); return; }
      if (a.infoTab != null) { infoTab = a.infoTab; teken(); return; }
      if (a.getijKies != null) { getijKies = a.getijKies; if (getijKies && opties.actie) opties.actie({ vraag: { t: 'getij_stations' } }); teken(); return; }
      if (a.getijZet != null) { getijKies = false; getijScroll = -1; if (opties.actie) opties.actie({ vraag: { t: 'getij_station_zet', i: a.getijZet } }); teken(); return; }
      if (a.ioPagina) { ioPagina = Math.max(0, ioPagina + a.ioPagina); teken(); return; }
      if (a.meteoTab != null) {
        meteoTab = a.meteoTab; meteoDetail = -1; teken();
        if (opties.actie) {
          opties.actie({ meteoTabSync: meteoTab });   // synchroon: de boordcomputer opent hetzelfde tabblad
          if (meteoTab === 1) opties.actie({ vraag: { t: 'meteo_getij' } });
          if (meteoTab === 3) opties.actie({ vraag: { t: 'meteo_stroom', a: '?' } });
        }
        return;
      }
      if (a.strScroll != null) { strScroll = a.strScroll; teken(); return; }
      if (a.stroom) { if (opties.actie) opties.actie({ vraag: { t: 'meteo_stroom', a: a.stroom.a, v: a.stroom.v } }); return; }
      if (a.vicTab != null) { vicTab = a.vicTab; teken(); if (opties.actie) opties.actie({ vicTabSync: vicTab }); return; }
      if (a.meteoDag) {
        meteoDag = Math.max(0, Math.min(3, meteoDag + a.meteoDag)); teken();
        if (opties.actie) opties.actie({ meteoTabSync: meteoTab, d: meteoDetail, o: meteoDag });   // synchroon: zelfde dagen op het toestel
        return;
      }
      if (a.meteoDetail != null) {
        meteoDetail = a.meteoDetail; S.meteoDag = null; teken();
        if (opties.actie) {
          if (meteoDetail >= 0) opties.actie({ vraag: { t: 'meteo_dag', d: meteoDetail } });
          opties.actie({ meteoTabSync: meteoTab, d: meteoDetail, o: meteoDag });                   // synchroon: zelfde dagdetail
        }
        return;
      }
      if (a.getijScroll != null) { getijScroll = a.getijScroll; teken(); return; }

      if (opties.actie) opties.actie(a);
      return;
    }
  }
  function zet(m) {
    if (!m || !m.t) return;
    if (m.t === 'ui') {
      S.ui = m; if (m.pal) zetPalet(m.pal);
      var nf = m.fnt | 0;
      if (nf !== altNr) { altNr = nf; altLaad(nf); }   // letterdata ophalen (/bkos_font.bin?f=N)
    }   // foto: pas bij het HAVEN-scherm (schermHaven)
    else if (m.t === 'lampen') S.lampen = m;
    else if (m.t === 'huispaneel') S.huis = m.items || [];
    else if (m.t === 'kamers') S.kamers = m;
    else if (m.t === 'sloten') S.sloten = m;
    else if (m.t === 'state') { S.modus = m.m; S.licht = m.l; S.h = m.h; }
    else if (m.t === 'paneel') S.paneel = m.items || [];
    else if (m.t === 'info') { S.bootnaam = m.boot || ''; S.versie = m.ver || ''; }
    else if (m.t === 'info_scherm') S.info = m;
    else if (m.t === 'meteo_scherm') S.meteo = m;
    else if (m.t === 'meteo_dag') S.meteoDag = m;
    else if (m.t === 'meteo_getij') { S.getij = m; }
    else if (m.t === 'getij_stations') S.getijSt = m;
    else if (m.t === 'meteo_stroom') S.stroom = m;
    else if (m.t === 'victron') S.vic = m;
    else if (m.t === 'io_full') S.io = { o: m.o || [], i: m.i || [], r: m.r || [], n: m.n || [], lbl: m.lbl || [] };
    else if (m.t === 'io_delta' && S.io && m.ch < S.io.o.length) { S.io.o[m.ch] = m.o; S.io.i[m.ch] = m.i; }
    else if (m.t === 'ber') S.ber = m;
  }
  // Geeft true terug als dit scherm volledig door de canvas getekend wordt
  function volledig(scherm) { return scherm === SC.MAIN || scherm === SC.HAVEN || scherm === SC.INFO || scherm === SC.BERICHT || scherm === SC.IO || scherm === SC.METEO || scherm === SC.VICTRON || (scherm === SC.CONFIG && !S.cfgSectie); }
  function teken(scherm, titel) {
    if (scherm == null) scherm = S.scherm; S.scherm = scherm; zones = [];
    tintFn = null; fotoLaag = false;
    var st = wensStaand && staandVersie(scherm);
    if (zetFormaat(st, st ? wensH : 480) && opties.formaat) opties.formaat(st, W, H);
    if (STAAND) {
      if (scherm === SC.MAIN) schermMainStaand(); else if (scherm === SC.HAVEN) schermHavenStaand();
      else if (scherm === SC.CONFIG) schermConfig();
      else if (scherm === SC.INFO) schermInfoStaand(); else if (scherm === SC.BERICHT) schermBerichtStaand();
      else if (scherm === SC.IO) schermIOStaand(); else if (scherm === SC.METEO) schermMeteoStaand();
      else if (scherm === SC.VICTRON) schermVictronStaand();
      else schermLeegStaand(titel || 'BKOS', scherm);
    } else if (scherm === SC.MAIN) schermMain(); else if (scherm === SC.HAVEN) schermHaven();
    else if (scherm === SC.INFO) schermInfo(); else if (scherm === SC.BERICHT) schermBericht();
    else if (scherm === SC.IO) schermIO(); else if (scherm === SC.METEO) schermMeteo();
    else if (scherm === SC.VICTRON) schermVictron();
    else if (scherm === SC.CONFIG) schermConfig();
    else schermLeeg(titel || 'BKOS', scherm);
    sbPaneelTeken();
    u32.set(fb); presenteer();
  }
  // Tabblad van de boordcomputer overnemen (synchroon): geeft true als er iets veranderde
  // detail/offset (WEER) optioneel; geeft het dagdetail terug dat nieuw opgevraagd moet worden (>= 0), of -1
  function zetMeteoTab(t, det, off) {
    if (t == null || t < 0 || t > 3) return -1;
    if (t !== meteoTab) { meteoTab = t; meteoDetail = -1; }
    if (t === 0 && off != null && off >= 0 && off <= 3) meteoDag = off;
    if (t === 0 && det != null && det >= -1 && det <= 6 && det !== meteoDetail) { meteoDetail = det; S.meteoDag = null; return det; }
    return -1;
  }
  function zetVicTab(t) { if (t == null || t === vicTab || t < 0 || t > 1) return false; vicTab = t; return true; }
  function zetLettertype(nr, data) { altCache[nr] = data; if ((nr === altNr || nr === ALT_SYSTEEM) && opties.opnieuw) opties.opnieuw(); }
  function heeftLettertype(nr) { return !!altCache[nr]; }
  // Binaire letterdata van /bkos_font.bin (webapp.ino) → zelfde vorm als zetLettertype verwacht.
  // Geeft false bij een onvolledig/ongeldig bestand (dan probeert de pagina het opnieuw).
  function laadBin(nr, buf) {
    var b = new Uint8Array(buf), p = 6;
    if (b.length < 6 || b[0] !== 66 || b[1] !== 75 || b[2] !== 70 || b[3] !== 49 || b[4] !== nr) return false;
    var ng = b[5], data = {};
    for (var s = 1; s <= 4; s++) {
      if (p + 4 > b.length) return false;
      var dlen = b[p] | (b[p + 1] << 8) | (b[p + 2] << 16) | (b[p + 3] << 24); p += 4;
      var gp = p, dp = p + ng * 9; p = dp + dlen;
      if (p > b.length) return false;
      var lijst = [];
      for (var i = 0; i < ng; i++) {
        var q = gp + i * 9, w = b[q + 3], h = b[q + 4];
        var off = b[q + 5] | (b[q + 6] << 8) | (b[q + 7] << 16) | (b[q + 8] << 24), hex = '';
        for (var k = 0; k < w * h; k++) {
          var o = off + k, byte = b[dp + (o >> 1)];
          hex += ((o & 1) ? (byte & 15) : (byte >> 4)).toString(16);
        }
        lijst.push([b[q], b[q + 1], b[q + 2], w, h, hex]);
      }
      data[s] = lijst;
    }
    if (p !== b.length) return false;
    zetLettertype(nr, data);
    return true;
  }
  return { zetStaand: function (b, h) { wensStaand = !!b; wensH = Math.max(480, Math.min(720, Math.round((h || 480) / 2) * 2)); }, staand: function () { return STAAND; }, staandVoor: function (s) { return wensStaand && staandVersie(s); },
           zetLettertype: zetLettertype, fontOpnieuw: fontOpnieuw, heeftLettertype: heeftLettertype, laadBin: laadBin, zetMeteoTab: zetMeteoTab, zetVicTab: zetVicTab, meteoTabNu: function () { return meteoTab; }, _zetFoto: function (a) { foto565 = a; }, _test: { infoTab: function (t) { infoTab = t; } }, init: init, zet: zet, teken: teken, volledig: volledig, S: S, SC: SC, W: W, H: H, SB_H: SB_H, NAV_Y: NAV_Y, _fb: fb, _lut: LUT };
})();
