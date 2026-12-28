#include "screen_huisnaam.h"
#include "ui_colors.h"
#include "screen_config.h"   // config-toetsenbord voor HEX/RGB-invoer
#include "screen_kleur.h"    // kleur_tekst_lezen()
#include "app_state.h"
#include "nav_bar.h"
#include "lettertype.h"
#include "screen_info.h"   // info_boot_naam()

bool     huisnaam_aan        = true;
uint16_t huisnaam_kleur      = RGB565(255, 255, 255);
bool     huisnaam_achter_aan = false;
uint16_t huisnaam_achter     = RGB565(10, 30, 70);
int8_t   huisnaam_fnt        = -1;
uint8_t  huisnaam_grootte    = 0;    // 0 = automatisch (zo groot als past), anders 1..4

// ─── De naam zelf ─────────────────────────────────────────────────────────────
// Midden op het scherm, zo groot als past tussen de schermtitel links en de klok rechts.
void huisnaam_teken(int y0, int tekst_rechts) {
    if (!huisnaam_aan) return;
    const char* bn = info_boot_naam();
    String nm = bn ? bn : ""; nm.trim();
    if (!nm.length()) return;
    char t[32]; strncpy(t, nm.c_str(), sizeof(t) - 1); t[sizeof(t) - 1] = '\0';
    int len = strlen(t);
    int bg_l = sb_iconen_eind_x + 12;            // marge na het laatste icoon (aantal iconen wisselt)
    int bg_r = SB_KLOK_ZWART_X;                  // klok houdt zijn zwarte vlak
    int L = bg_l + 10, R = min(tekst_rechts, bg_r) - 10;
    int maxw = R - L;
    if (maxw < 12) return;
    if (huisnaam_achter_aan) tft.fillRect(bg_l, y0, bg_r - bg_l, SB_H, huisnaam_achter);
    int s = (huisnaam_grootte >= 1 && huisnaam_grootte <= 4) ? huisnaam_grootte : 4;   // gekozen grootte, of zo groot als past
    while (s > 1 && (len * 6 * s > maxw || 8 * s > SB_H - 8)) s--;
    if (len * 6 * s > maxw) { len = max(1, maxw / (6 * s)); t[len] = '\0'; }
    int tw = len * 6 * s, th = 8 * s;
    int x = (TFT_W - tw) / 2;                    // liefst midden op het scherm,
    if (x < L || x + tw > R) x = L + (maxw - tw) / 2;   // anders midden in de vrije ruimte
    if (huisnaam_fnt >= 0 && huisnaam_fnt < lettertype_aantal()) lettertype_forceer = huisnaam_fnt;
    tft.setTextSize(s); tft.setTextColor(huisnaam_kleur);
    tft.setCursor(x, y0 + (SB_H - th) / 2); tft.print(t);
    lettertype_forceer = -1;
}

// ─── Instelscherm ─────────────────────────────────────────────────────────────
#define HN_HDR_Y   (CONTENT_Y + 4)
#define HN_HDR_H   34
#define HN_VB_Y    (HN_HDR_Y + HN_HDR_H + 6)       // voorbeeld-statusbalk
#define HN_R1_Y    (HN_VB_Y + SB_H + 8)            // TONEN | ACHTERGROND | LETTERTYPE
#define HN_R2_Y    (HN_R1_Y + 44)                  // LETTERKLEUR | ACHTERGRONDKLEUR
#define HN_TINT_Y  (HN_R2_Y + 42)                  // tintbalk
#define HN_BAL_H   34
#define HN_LICHT_Y (HN_TINT_Y + HN_BAL_H + 6)      // donker → kleur → licht
#define HN_SNEL_Y  (HN_LICHT_Y + HN_BAL_H + 6)     // snelkleuren
#define HN_SNEL_H  30
#define HN_R3_Y    (HN_SNEL_Y + HN_SNEL_H + 6)     // HEX/RGB | STANDAARD
#define HN_X0      8
#define HN_W       (TFT_W - 16)
#define HN_TERUG_W 120

static bool    _hn_doel_achter = false;   // welke kleur bewerkt wordt
static int     _hn_tint  = 210;           // 0..359
static int     _hn_licht = 500;           // 0..1000 (0 zwart, 500 volle kleur, 1000 wit)
static bool    _hn_kb    = false;         // HEX/RGB-toetsenbord open
static bool    _hn_vuil  = false;         // nog niet opgeslagen

static const uint16_t HN_SNEL[12] = {
    RGB565(255,255,255), RGB565(0,0,0),      RGB565(240,230,200), RGB565(212,175,55),
    RGB565(184,115,51),  RGB565(10,30,70),   RGB565(0,90,160),    RGB565(120,200,240),
    RGB565(200,20,30),   RGB565(0,110,60),   RGB565(150,150,150), RGB565(90,50,20),
};

static void _hn_tint_rgb(int h, int& r, int& g, int& b) {
    h %= 360; int f = (h % 60) * 255 / 60, q = 255 - f;
    switch (h / 60) {
        case 0: r = 255; g = f;   b = 0;   break;
        case 1: r = q;   g = 255; b = 0;   break;
        case 2: r = 0;   g = 255; b = f;   break;
        case 3: r = 0;   g = q;   b = 255; break;
        case 4: r = f;   g = 0;   b = 255; break;
        default: r = 255; g = 0;  b = q;   break;
    }
}
static uint16_t _hn_kleur(int h, int l) {
    int r, g, b; _hn_tint_rgb(h, r, g, b);
    if (l <= 500) { r = r * l / 500; g = g * l / 500; b = b * l / 500; }
    else { int w = l - 500; r += (255 - r) * w / 500; g += (255 - g) * w / 500; b += (255 - b) * w / 500; }
    return RGB565(r, g, b);
}
static uint16_t* _hn_doel() { return _hn_doel_achter ? &huisnaam_achter : &huisnaam_kleur; }

static void _hn_voorbeeld_teken() {
    // Nabootsing van sb_teken_basis() op een andere hoogte: balk, (lege) iconenstrook, zwart klokvenster
    tft.fillRect(0, HN_VB_Y, TFT_W, SB_H, C_STATUSBAR);
    tft.drawFastHLine(0, HN_VB_Y + SB_H - 1, TFT_W, C_SURFACE2);
    tft.fillRect(SB_KLOK_ZWART_X, HN_VB_Y, TFT_W - SB_KLOK_ZWART_X, SB_H, C_BLACK);
    tft.setTextSize(2); tft.setTextColor(C_TEXT);
    tft.setCursor(SB_KLOK_X, HN_VB_Y + (SB_H - 16) / 2); tft.print(klok_tijd.c_str());
    bool was = huisnaam_aan; huisnaam_aan = true;   // voorbeeld ook als hij (nog) uit staat
    huisnaam_teken(HN_VB_Y, haven_terug_x());
    huisnaam_aan = was;
    haven_terug_knop_teken(HN_VB_Y);
    { const char* bn = info_boot_naam(); if (!bn || !bn[0]) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(TFT_W / 2 - 90, HN_VB_Y + (SB_H - 8) / 2); tft.print("(geen bootnaam ingesteld)");
    } }
}

static void _hn_balken_teken() {
    for (int i = 0; i < HN_W; i++) {
        tft.drawFastVLine(HN_X0 + i, HN_TINT_Y,  HN_BAL_H, _hn_kleur(i * 360 / HN_W, 500));
        tft.drawFastVLine(HN_X0 + i, HN_LICHT_Y, HN_BAL_H, _hn_kleur(_hn_tint, i * 1000 / (HN_W - 1)));
    }
    int mx = HN_X0 + _hn_tint * HN_W / 360, lx = HN_X0 + _hn_licht * (HN_W - 1) / 1000;
    tft.drawRect(mx - 3, HN_TINT_Y - 2, 7, HN_BAL_H + 4, C_WHITE);   tft.drawRect(mx - 2, HN_TINT_Y - 1, 5, HN_BAL_H + 2, C_BLACK);
    tft.drawRect(lx - 3, HN_LICHT_Y - 2, 7, HN_BAL_H + 4, C_WHITE);  tft.drawRect(lx - 2, HN_LICHT_Y - 1, 5, HN_BAL_H + 2, C_BLACK);
}

static void _hn_knoppen_teken() {
    // Rij 1
    int w1 = 200, w2 = 250, w3 = HN_W - w1 - w2 - 12;
    ui_knop(HN_X0, HN_R1_Y, w1, 38, huisnaam_aan ? "TONEN: AAN" : "TONEN: UIT",
            huisnaam_aan ? C_SURFACE2 : C_SURFACE, huisnaam_aan ? C_GREEN : C_TEXT_DIM);
    ui_knop(HN_X0 + w1 + 6, HN_R1_Y, w2, 38, huisnaam_achter_aan ? "ACHTERGROND: AAN" : "ACHTERGROND: UIT",
            huisnaam_achter_aan ? C_SURFACE2 : C_SURFACE, huisnaam_achter_aan ? C_GREEN : C_TEXT_DIM);
    {   // LETTERTYPE  <  naam  >
        int x3 = HN_X0 + w1 + w2 + 12;
        tft.fillRoundRect(x3, HN_R1_Y, w3, 38, 6, C_SURFACE2);
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(x3 + 10, HN_R1_Y + 11); tft.print("<");
        tft.setCursor(x3 + w3 - 22, HN_R1_Y + 11); tft.print(">");
        const char* ln = huisnaam_fnt < 0 ? "ZOALS OVERAL" : lettertype_naam(huisnaam_fnt);
        int maxc = (w3 - 60) / 12; char b[24]; strncpy(b, ln, sizeof(b) - 1); b[sizeof(b) - 1] = 0;
        if (maxc < 0) maxc = 0;   // smal scherm (240 px): w3 wordt negatief, anders schrijven vóór b[]
        if ((int)strlen(b) > maxc) b[maxc] = 0;
        if (huisnaam_fnt >= 0) lettertype_forceer = huisnaam_fnt;
        tft.setTextColor(C_CYAN);
        tft.setCursor(x3 + (w3 - (int)strlen(b) * 12) / 2, HN_R1_Y + 11); tft.print(b);
        lettertype_forceer = -1;
    }
    // Rij 2: welke kleur bewerken
    int hw = (HN_W - 6) / 2;
    for (int i = 0; i < 2; i++) {
        bool act = (i == 1) == _hn_doel_achter;
        int x = HN_X0 + i * (hw + 6);
        tft.fillRoundRect(x, HN_R2_Y, hw, 36, 6, act ? C_SURFACE3 : C_SURFACE);
        tft.drawRoundRect(x, HN_R2_Y, hw, 36, 6, act ? C_CYAN : C_SURFACE3);
        tft.setTextSize(2); tft.setTextColor(act ? C_CYAN : C_TEXT_DIM);
        tft.setCursor(x + 12, HN_R2_Y + 10); tft.print(i ? "ACHTERGRONDKLEUR" : "LETTERKLEUR");
        uint16_t k = i ? huisnaam_achter : huisnaam_kleur;
        tft.fillRoundRect(x + hw - 58, HN_R2_Y + 5, 48, 26, 4, k);
        tft.drawRoundRect(x + hw - 58, HN_R2_Y + 5, 48, 26, 4, C_TEXT_DIM);
    }
    // Snelkleuren
    int sw = (HN_W - 11 * 6) / 12;
    for (int i = 0; i < 12; i++) {
        int x = HN_X0 + i * (sw + 6);
        tft.fillRoundRect(x, HN_SNEL_Y, sw, HN_SNEL_H, 4, HN_SNEL[i]);
        tft.drawRoundRect(x, HN_SNEL_Y, sw, HN_SNEL_H, 4, HN_SNEL[i] == *_hn_doel() ? C_CYAN : C_SURFACE3);
    }
    // Rij 3
    {   // HEX/RGB | GROOTTE < x > | STANDAARD
        int w = (HN_W - 12) / 3;
        ui_knop(HN_X0, HN_R3_Y, w, 36, "HEX / RGB", C_SURFACE2, C_AMBER);
        int gx = HN_X0 + w + 6;
        tft.fillRoundRect(gx, HN_R3_Y, w, 36, 6, C_SURFACE2);
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(gx + 10, HN_R3_Y + 10); tft.print("<");
        tft.setCursor(gx + w - 22, HN_R3_Y + 10); tft.print(">");
        char g[20];
        if (huisnaam_grootte) snprintf(g, sizeof(g), "GROOTTE %u", (unsigned)huisnaam_grootte);
        else snprintf(g, sizeof(g), "GROOTTE AUTO");
        tft.setTextColor(C_CYAN);
        tft.setCursor(gx + (w - (int)strlen(g) * 12) / 2, HN_R3_Y + 10); tft.print(g);
        ui_knop(gx + w + 6, HN_R3_Y, w, 36, "STANDAARD", C_SURFACE, C_TEXT_DIM);
    }
}

static void _hn_alles_teken() {
    tft.fillRect(0, CONTENT_Y, TFT_W, NAV_Y - CONTENT_Y, C_BG);
    tft.setTextSize(2); tft.setTextColor(C_CYAN);
    tft.setCursor(HN_X0 + 4, HN_HDR_Y + (HN_HDR_H - 16) / 2); tft.print("NAAM IN HUISPANEEL");
    ui_knop(TFT_W - 8 - HN_TERUG_W, HN_HDR_Y, HN_TERUG_W, HN_HDR_H, "< TERUG", C_SURFACE2, C_TEXT);
    _hn_voorbeeld_teken();
    _hn_knoppen_teken();
    _hn_balken_teken();
}

void screen_huisnaam_teken() {
    tft.fillScreen(C_BG);
    sb_scherm_teken("CONFIG", C_CYAN);
    if (_hn_kb) { screen_config_toetsenbord_teken(); nav_bar_teken(); return; }
    _hn_alles_teken();
    nav_bar_teken();
}

static void _hn_opslaan() { if (_hn_vuil) { _hn_vuil = false; state_save(); } }

static void _hn_gewijzigd(bool balken) {
    _hn_vuil = true;
    _hn_voorbeeld_teken();
    _hn_knoppen_teken();
    if (balken) _hn_balken_teken();
}

void screen_huisnaam_run(int x, int y, bool aanraking) {
    if (!aanraking) return;
    if (_hn_kb) {
        if (screen_config_toetsenbord_run(x, y)) {
            uint16_t k;
            if (cfg_kb_opgeslagen && kleur_tekst_lezen(cfg_invoer, &k)) { *_hn_doel() = k; _hn_vuil = true; }
            _hn_kb = false; cfg_kb_info_mode = false;
            scherm_bouwen = true;
        }
        return;
    }
    int nav = nav_bar_klik(x, y);
    if (nav >= 0 && nav != actief_scherm) { _hn_opslaan(); actief_scherm = nav; scherm_bouwen = true; return; }

    if (y >= HN_HDR_Y && y < HN_HDR_Y + HN_HDR_H && x >= TFT_W - 8 - HN_TERUG_W) {
        _hn_opslaan(); actief_scherm = SCREEN_CONFIG; scherm_bouwen = true; return;
    }
    if (y >= HN_R1_Y && y < HN_R1_Y + 40) {
        int w1 = 200, w2 = 250, x3 = HN_X0 + w1 + w2 + 12, w3 = HN_W - w1 - w2 - 12;
        if (x < HN_X0 + w1) huisnaam_aan = !huisnaam_aan;
        else if (x < x3) huisnaam_achter_aan = !huisnaam_achter_aan;
        else {
            int n = lettertype_aantal();   // -1 (zoals overal), 0 .. n-1
            if (x < x3 + w3 / 2) huisnaam_fnt = (huisnaam_fnt <= -1) ? n - 1 : huisnaam_fnt - 1;
            else                 huisnaam_fnt = (huisnaam_fnt >= n - 1) ? -1 : huisnaam_fnt + 1;
        }
        _hn_gewijzigd(false); return;
    }
    if (y >= HN_R2_Y && y < HN_R2_Y + 38) {
        _hn_doel_achter = (x >= HN_X0 + (HN_W - 6) / 2 + 6);
        _hn_knoppen_teken(); return;
    }
    if (y >= HN_TINT_Y - 4 && y < HN_TINT_Y + HN_BAL_H + 3) {
        _hn_tint = constrain((x - HN_X0) * 360 / HN_W, 0, 359);
        *_hn_doel() = _hn_kleur(_hn_tint, _hn_licht);
        _hn_gewijzigd(true); return;
    }
    if (y >= HN_LICHT_Y - 3 && y < HN_LICHT_Y + HN_BAL_H + 3) {
        _hn_licht = constrain((x - HN_X0) * 1000 / (HN_W - 1), 0, 1000);
        *_hn_doel() = _hn_kleur(_hn_tint, _hn_licht);
        _hn_gewijzigd(true); return;
    }
    if (y >= HN_SNEL_Y && y < HN_SNEL_Y + HN_SNEL_H) {
        int sw = (HN_W - 11 * 6) / 12, i = (x - HN_X0) / (sw + 6);
        if (i >= 0 && i < 12) { *_hn_doel() = HN_SNEL[i]; _hn_gewijzigd(false); }
        return;
    }
    if (y >= HN_R3_Y && y < HN_R3_Y + 38) {
        int w = (HN_W - 12) / 3, gx = HN_X0 + w + 6;
        if (x >= gx && x < gx + w) {   // GROOTTE: AUTO, 1, 2, 3, 4
            if (x < gx + w / 2) huisnaam_grootte = huisnaam_grootte == 0 ? 4 : huisnaam_grootte - 1;
            else                huisnaam_grootte = huisnaam_grootte >= 4 ? 0 : huisnaam_grootte + 1;
            _hn_gewijzigd(false);
            return;
        }
        if (x < gx) {
            uint16_t v = *_hn_doel();
            snprintf(cfg_invoer, CFG_INVOER_LEN, "#%02X%02X%02X",
                     ((v >> 11) & 0x1F) * 255 / 31, ((v >> 5) & 0x3F) * 255 / 63, (v & 0x1F) * 255 / 31);
            snprintf(cfg_kb_label, 24, "HEX (#RRGGBB) of R,G,B:");
            cfg_kb_numeriek = false; cfg_kb_wachtwoord = false; cfg_bewerk_zeilnr = false; cfg_geselecteerd = -1;
            cfg_kb_info_mode = true; cfg_kb_chips = false; cfg_kb_opgeslagen = false; kb_sym = false;
            _hn_kb = true;
            screen_config_toetsenbord_teken();
        } else {
            huisnaam_aan = true; huisnaam_kleur = RGB565(255, 255, 255);
            huisnaam_achter_aan = false; huisnaam_achter = RGB565(10, 30, 70); huisnaam_fnt = -1; huisnaam_grootte = 0;
            _hn_gewijzigd(false);
        }
        return;
    }
}
