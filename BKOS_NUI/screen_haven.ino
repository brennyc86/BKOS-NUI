#include "io_deel.h"   // io_totaal(): ook kanalen van andere computers
#include "screen_haven.h"
#include "screen_main.h"   // teken_icoon/teken_icoon_lamp/paneel_icoon (gedeelde tegel-primitieven)
#include "app_state.h"
#include "io.h"
#include "lamp.h"
#include "lamp_menu.h"   // lang indrukken op een lamptegel: kleur voor alleen die groep
#include "paneel.h"
#include "huispaneel.h"
#include "bkos_net.h"      // net_io_apparaat_toggle/net_app_staat_sturen
#include "nav_bar.h"        // sb_scherm_teken, SB_KLOK_X
#include "screen_huisnaam.h" // scheepsnaam midden in de statusbalk
#include "haven_achtergrond.h"
#include "kamerpaneel.h"     // KAMER | HUIS (0.2.261230.6)
#include "slot.h"
#include "screen_slot.h"     // slotknop: tik = wissel, lang = overzicht
#include "screen_config.h"   // config_ontgrendeld, pin_vereist_tonen()

// Bijzondere tegels in hv_paneel_idx[] (naast huispaneel-indices 0..29 en kamerapparaten 1000+i)
#define HV_IDX_INST   (-3)    // KAMER: kamerpaneel instellen
#define HV_IDX_KAMER  1000

extern int hw_touch_drag_dy;  // y-delta van swipe, ingesteld door hardware.ino vóór screen_X_run

#define HV_GAP        8
#if SCREEN_SMALL
  #define HV_TILE_H   UI_SCY(44)   // staand: één kolom die scrolt, lagere lamptegels (2 naast elkaar)
#else
  #define HV_TILE_H   UI_SCY(72)
#endif
#define HV_SECTIE_H   18   // hoogte van een kolomtitel ("VERLICHTING"/"APPARATEN")

// ALGEMEEN-rij: 4 vierkante symboolknoppen (WIT, ROOD, ALLES AAN, ALLES UIT)
// op één rij — WIT/ROOD vormen een paartje (kleine kloof), ALLES AAN/UIT ook,
// met een grotere kloof tussen de twee paartjes zodat ze als 2 groepjes ogen.
#define HV_ALG_GAP_KL  8
#define HV_ALG_GAP_GR  24

// Terugknopje in de statusbalk (net als WIFI/INFO/TIJD) i.p.v. eigen ruimte
// in het content-gebied — kost dus geen extra hoogte. HV_BACK_GAP is zowel de
// marge vanaf de bovenkant van het scherm tot de knop, als de tussenruimte
// tussen de knop en het (nu volledig-hoog getekende) zwarte klokvenster —
// bewust dezelfde waarde voor een rustig, symmetrisch geheel.
#define HV_BACK_GAP 8
#if SCREEN_SMALL
  #define HV_BACK_W  52
  #define HV_BACK_H  18
  #define HV_BACK_X  (SB_KLOK_ZWART_X - HV_BACK_W - 4)   // naast het klokvenster, niet eroverheen
  #define HV_BACK_LBL "<TERUG"
#else
  #define HV_BACK_W  112
  #define HV_BACK_H  26
  #define HV_BACK_X  (SB_KLOK_ZWART_X - HV_BACK_W - HV_BACK_GAP)
  #define HV_BACK_LBL "< TERUG"
#endif
#if SCREEN_SMALL
  #define HV_BACK_Y  ((SB_H - HV_BACK_H) / 2)   // statusbalk is hier maar 24 px hoog
#else
  #define HV_BACK_Y  HV_BACK_GAP
#endif

// Wisselknop KAMER | HUIS in de statusbalk, links van < TERUG (Brendan, .6)
#if SCREEN_SMALL
  #define HV_SW_SEG   36
  #define HV_SW_H     18
  #define HV_SW_TS    1
#else
  #define HV_SW_SEG   ((TFT_W >= 600) ? 76 : 46)
  #define HV_SW_H     HV_BACK_H
  #define HV_SW_TS    ((TFT_W >= 600) ? 2 : 1)
#endif
#define HV_SW_W   (2 * HV_SW_SEG)
#define HV_SW_X   (HV_BACK_X - HV_SW_W - 8)
#define HV_SW_Y   HV_BACK_Y
void haven_wissel_teken() {
    ui_rrect_gevuld_rand(HV_SW_X, HV_SW_Y, HV_SW_W, HV_SW_H, C_SURFACE2, C_CYAN, 1);
    const char* lbl[2] = {"KAMER", "HUIS"};
    for (int i = 0; i < 2; i++) {
        bool act = (i == 0) == kamer_modus;
        int sx = HV_SW_X + i * HV_SW_SEG;
        if (act) tft.fillRoundRect(sx + 2, HV_SW_Y + 2, HV_SW_SEG - 4, HV_SW_H - 4, 4, C_CYAN);
        tft.setTextSize(HV_SW_TS); tft.setTextColor(act ? C_BLACK : C_TEXT_DIM);
        int tw = strlen(lbl[i]) * 6 * HV_SW_TS;
        tft.setCursor(sx + (HV_SW_SEG - tw) / 2, HV_SW_Y + (HV_SW_H - 8 * HV_SW_TS) / 2);
        tft.print(lbl[i]);
    }
}

#define HV_START_Y   CONTENT_Y
#define HV_LIST_BOT  (NAV_Y - 8)

// APPARATEN-kolom: vast, niet-scrollend 3x3-raster van vierkante tegels
// (i.p.v. de rechthoekige, meescrollende N-rijen-indeling van vroeger).
// Paginering bij >9 komt later — HV_APP_NAV_RESERVE reserveert nu al de
// ruimte rechts in de kolom voor die toekomstige knop, ook al doet 'ie nog
// niets. hv_paneel_idx[] zelf is niet beperkt tot 9 (het datamodel staat al
// klaar), alleen het RENDEREN hieronder toont voorlopig alleen de eerste 9.
#define HV_APP_COLS         3
#define HV_APP_ROWS         3
#define HV_APP_MAX_ZICHTBAAR (HV_APP_COLS * HV_APP_ROWS)
// Brendan vond de tegels eerst te klein (was UI_SCX(44)+extra gap, toen
// UI_SCX(24)), daarna nog "een fractie groter" gevraagd — verder verkleind
// tot precies één HV_GAP breed: net genoeg lucht om later een klein vierkant
// "volgende"-knopje neer te zetten, zonder de 3x3-tegels zelf af te remmen.
#define HV_APP_NAV_RESERVE  UI_SCX(8)

// Vaste offsets binnen de VERLICHTING-kolom — teken() en run() delen deze
// macro's/helper zodat ze nooit uit de pas kunnen lopen.
#define HV_ALG_SQ(w)                (((w) - 2 * HV_ALG_GAP_KL - HV_ALG_GAP_GR) / 4)
#define HV_ALG_ROW_Y(y_top)         ((y_top) + HV_SECTIE_H)
#define HV_VERLICHT_GRID_TOP(y_top, w) (HV_ALG_ROW_Y(y_top) + HV_ALG_SQ(w) + 10)

// Positie van de 4 ALGEMEEN-knoppen (WIT, ROOD, ALLES AAN, ALLES UIT).
static void _hv_alg_layout(int x0, int w, int y_top, int* sq, int* row_y, int bx[4]) {
    *sq    = HV_ALG_SQ(w);
    *row_y = HV_ALG_ROW_Y(y_top);
    bx[0]  = x0;
    bx[1]  = bx[0] + *sq + HV_ALG_GAP_KL;
    bx[2]  = bx[1] + *sq + HV_ALG_GAP_GR;
    bx[3]  = bx[2] + *sq + HV_ALG_GAP_KL;
}

static int hv_lamp_nrs[LAMP_MAX];
static int hv_lamp_cnt = 0;
// Heap-gealloceerd (i.p.v. static int[HUISPANEEL_KNOP_MAX], 2x120 bytes) —
// zelfde reden/patroon als io_min_niveau (hw_io.ino): duwde eerdere, veel
// kleinere toevoegingen al over het krappe DRAM-BSS-segment op classic ESP32.
static int* hv_paneel_idx = nullptr;       // gewone apparaten (index in huispaneel_knop[])
static int  hv_paneel_cnt = 0;
static int* hv_licht_paneel_idx = nullptr; // HUISPANEEL-knoppen die zelf een licht zijn (bv. deklicht), geen IL-nummer
static int  hv_licht_paneel_cnt = 0;
static void _hv_buf_klaar() {
    if (!hv_paneel_idx)       hv_paneel_idx       = (int*)malloc((HUISPANEEL_KNOP_MAX + 2) * sizeof(int));
    if (!hv_licht_paneel_idx) hv_licht_paneel_idx = (int*)malloc(HUISPANEEL_KNOP_MAX * sizeof(int));
}
static bool hv_overig_aanwezig = false;  // ongenummerd **IL_wit/**IL_rood ("hoofdverlichting") aanwezig?
static int hv_scroll_y   = 0;
static int hv_max_scroll = 0;

// Totaal aantal tegels in het VERLICHTING-grid (genummerde lampen + dek-achtige
// PANEEL-lichten + evt. de "OVERIGE LAMPEN"-tegel) — gedeeld tussen tekenen,
// hertekenen en tik-hittest zodat ze nooit uit de pas lopen.
static uint32_t _hv_slot_zones() { return kamer_modus ? kamer_slot_zones(-1) : SLOT_ZONES_ALLE; }
static int _hv_verlicht_totaal() {
    return hv_lamp_cnt + hv_licht_paneel_cnt + (hv_overig_aanwezig ? 1 : 0);
}

// ─── SLOTEN (0.2.261230.10, wens Brendan) ───────────────────────────────────
// Breed scherm: een kolom helemaal rechts over de volle hoogte, licht in de themakleur over de foto.
// Bovenin de groepsknop (HUIS = ALLES, KAMER = de sloten van deze kamer) en per slot een knop,
// daaronder ZONES: per zone een knop die de sloten van die zone wisselt. Verlichting en apparaten
// schuiven naar links. Staand/klein bord: een vak bovenaan met een rij sloten en een rij zones.
// Past niet alles, dan als laatste slotknop "+N MEER" (overzicht). Tik = wissel, lang = overzicht.
// Items (hv_sl_it): 0 = groepsknop, 1..24 = deur, 0x40|z = zone z, 0xFF = MEER.
#define HV_SL_PAD   (SCREEN_SMALL ? 4 : 6)
#define HV_SL_MEER  0xFF
#define HV_SL_ZONE  0x40
// 0.2.261231.1 (Brendan: "te klein"): elke slotknop is weer een VIERKANT (HV_SL_Q x HV_SL_Q) met een groot
// hangslot, ook de groepsknop en de zoneknoppen, in een raster van HV_SL_K naast elkaar.
#if SCREEN_SMALL
  #define HV_SL_VAK_W ((TFT_W) - UI_SB_W - 12)          // = HVS_W (breedte van het vak)
  #define HV_SL_K   ((HV_SL_VAK_W / 64) < 3 ? 3 : (HV_SL_VAK_W / 64) > 5 ? 5 : (HV_SL_VAK_W / 64))
  #define HV_SL_Q   ((HV_SL_VAK_W - (HV_SL_K + 1) * HV_SL_PAD) / HV_SL_K)   // 240: 59 px, 320: 63 px
#else
  #define HV_KOL_W  ((TFT_W >= 700) ? 180 : 96)
  #define HV_SL_K   ((HV_KOL_W >= 130) ? 2 : 1)   // knoppen naast elkaar in de kolom
  #define HV_SL_Q   ((HV_KOL_W - (HV_SL_K + 1) * HV_SL_PAD) / HV_SL_K)   // S3: 81 px, CYD 4" liggend: 84 px
#endif
#define HV_SL_N     20
static uint8_t hv_sl_it[HV_SL_N];
static int hv_sl_cnt = 0, hv_sl_meer = 0, hv_sl_nd = 0;   // nd = groep + sloten + MEER (de rest zijn zones)
static int _hv_vak_x = -1, _hv_vak_y = 0, _hv_vak_w = 0;
static uint32_t _hv_vak_som = 0;
#if SCREEN_SMALL
static int _hv_vak_hoogte() { return HV_SECTIE_H + HV_SL_Q + HV_SL_PAD + (hv_sl_cnt > hv_sl_nd ? HV_SL_Q + HV_SL_PAD : 0) + 2; }
static int _hv_vak_h() { return hv_sl_cnt ? _hv_vak_hoogte() + HV_GAP : 0; }
static int _hv_kol_w() { return 0; }
#else
static int _hv_vak_h() { return 0; }                                    // geen vak boven de kolommen
static int _hv_kol_w() { return hv_sl_cnt ? HV_KOL_W + HV_GAP : 0; }    // ruimte die de slotkolom rechts inneemt
#endif
static void _hv_sl_scan() {
    uint32_t z = _hv_slot_zones(), zm = 0;
    int ids[SLOT_DEUR_MAX], n = 0;
    for (int i = 0; i < slot_aantal() && n < SLOT_DEUR_MAX; i++) {
        int id = slot_id_op(i);
        if (id && ((z >> slot_zone(id)) & 1)) { ids[n++] = id; zm |= 1ul << slot_zone(id); }
    }
    hv_sl_cnt = 0; hv_sl_meer = 0; hv_sl_nd = 0;
    if (!n) return;
    int zl[32], nz = 0;
    for (int b = 0; b < 32; b++) if ((zm >> b) & 1) zl[nz++] = b;
    if (nz < 2) nz = 0;   // één zone: dezelfde knop als ALLES
#if SCREEN_SMALL
    int plek_d = HV_SL_K, plek_z = HV_SL_K;
#else
    // Rijen vierkanten in de kolom; zones krijgen hoogstens de helft (de deuren gaan voor), en pas vanaf 3 rijen.
    int beschikbaar = (NAV_Y - 6) - (HV_START_Y + 6 + 14), rij = HV_SL_Q + HV_SL_PAD;
    int tot = max(1, beschikbaar / rij), rz = 0;
    if (nz) {
        int tot_z = max(1, (beschikbaar - 14) / rij);   // met de kop ZONES erbij
        rz = (nz + HV_SL_K - 1) / HV_SL_K;
        if (tot_z < 3) rz = 0;
        else { if (rz > tot_z / 2) rz = max(1, tot_z / 2); tot = tot_z; }
    }
    int plek_z = rz * HV_SL_K;
    int plek_d = max(n > 1 ? 2 : 1, (tot - rz) * HV_SL_K);
#endif
    plek_d = min(plek_d, HV_SL_N - min(nz, plek_z));
    if (n == 1) hv_sl_it[hv_sl_cnt++] = (uint8_t)ids[0];   // één slot: de groepsknop is dat slot
    else {
        hv_sl_it[hv_sl_cnt++] = 0;
        int toon = (n <= plek_d - 1) ? n : max(0, plek_d - 2);
        for (int i = 0; i < toon; i++) hv_sl_it[hv_sl_cnt++] = (uint8_t)ids[i];
        if (toon < n) { hv_sl_it[hv_sl_cnt++] = HV_SL_MEER; hv_sl_meer = n - toon; }
    }
    hv_sl_nd = hv_sl_cnt;
    for (int i = 0; i < nz && i < plek_z && hv_sl_cnt < HV_SL_N; i++) hv_sl_it[hv_sl_cnt++] = (uint8_t)(HV_SL_ZONE | zl[i]);
}
static uint32_t _hv_sl_zones_van(int it) { return it == 0 ? _hv_slot_zones() : (it & HV_SL_ZONE) && it != HV_SL_MEER ? (1ul << (it & 0x3F)) : SLOT_ZONES_ALLE; }
static uint32_t _hv_vak_som_nu() {
    uint32_t z = _hv_slot_zones(), s = slot_status_som() * 31u + (uint32_t)slot_staat_zones(z);
    for (int i = 0; i < hv_sl_cnt; i++) {
        int it = hv_sl_it[i];
        if (it == HV_SL_MEER) { s = s * 7u; continue; }
        bool zn = (it & HV_SL_ZONE) != 0;
        s = s * 7u + (uint32_t)(slot_knop_direct(_hv_sl_zones_van(it), zn ? 0 : it) ? 1 : 2) + (zn ? 3u * (uint32_t)slot_staat_zones(_hv_sl_zones_van(it)) : 0);
    }
    return s;
}

// ─── Fototegels op volle resolutie ──────────────────────────────────────────
// haven_achtergrond.ino houdt een persistente kopie van de laatst gedecodeerde
// foto op display-resolutie bij (haven_achtergrond_pixel()) — elke tegel vraagt
// zijn eigen pixels daar gewoon rechtstreeks op, zonder eigen cache/mozaïek.
// Dat betekent: exact dezelfde resolutie als de zichtbare foto zelf, ook bij
// een losse tegel-hertekening na een tik (geen herdecodering nodig).
//
// Herbruikbare heap-buffer om een hele tegel in één keer te tekenen (i.p.v.
// per pixel of per rij) — groeit vanzelf mee naar de grootste ooit gevraagde
// tegel. Heap i.p.v. stack-lokaal: een volle tegel (tot ~150x72px) zou als
// stack-array al snel richting de 20KB gaan, ruim boven een taakstack (zie
// de stack-overflow-crash die dit veroorzaakte toen sx/sy nog stack-lokaal
// waren).
static uint16_t* hv_tegel_buf     = nullptr;
static size_t    hv_tegel_buf_cap = 0;

static bool _hv_tegel_buf_klaar(size_t nodig) {
    if (hv_tegel_buf && hv_tegel_buf_cap >= nodig) return true;
    free(hv_tegel_buf);
    hv_tegel_buf = (uint16_t*)malloc(nodig * sizeof(uint16_t));
    hv_tegel_buf_cap = hv_tegel_buf ? nodig : 0;
    return hv_tegel_buf != nullptr;
}

#define HV_TILE_LICHT        128  // 0-255: basis-oplichting v.e. INactieve tegel bij een rustig fotostukje
#define HV_TILE_LICHT_MAX    225  // 0-255: oplichting bij een druk/contrastrijk fotostukje (minder doorschijnend)
#define HV_TILE_GROEN_LICHT     150  // idem, ACTIEVE tegel (richting lichtgroen), rustig fotostukje
#define HV_TILE_GROEN_LICHT_MAX 235  // idem, druk fotostukje

// Standaardkleur (niet-actieve tegel) voor icoon/tekst — bewust zwart i.p.v.
// het gebruikelijke C_TEXT_DIM: op een (soms drukke) foto geeft dat meer
// contrast dan een thema-afhankelijk grijstintje. Alleen voor HAVEN-tegels
// (bovenop een foto); het hoofdscherm gebruikt nog gewoon C_TEXT_DIM.
#define HV_CONTENT_UIT RGB565(0, 0, 0)

// Inactieve tegel: richting wit — de foto blijft herkenbaar, maar licht genoeg
// om icoon/tekst erboven leesbaar te houden. Blend-kern (haven_kleur_meng) zit
// in haven_achtergrond.ino — ook gebruikt door nav_bar.ino voor de getinte
// header/footer-achtergrond.
static uint16_t _hv_licht(uint16_t foto, uint8_t sterkte)       { return haven_kleur_meng(foto, 31, 63, 31, sterkte); }
// Actieve tegel: richting een lichte groentint — duidelijk kleurverschil met
// een inactieve tegel op het eerste gezicht, zonder de foto te verbergen.
static uint16_t _hv_licht_groen(uint16_t foto, uint8_t sterkte) { return haven_kleur_meng(foto, 10, 63, 10, sterkte); }

// Hoe "druk" (contrastrijk) is de foto rond deze tegel? Grof gesampled grid
// (niet elke pixel) — ruw gemiddeld verschil in helderheid tussen opeenvolgende
// samples. Doel is alleen "rustig" vs "druk" onderscheiden, geen exacte maat:
// een drukke plek (bv. want, golven, bebouwing) krijgt zo een sterkere
// oplichting dan een rustige plek (bv. vlakke lucht/water), zodat de
// tegelinhoud er ook op een drukke foto goed op afsteekt.
#define HV_BUSY_GRID_X 6
#define HV_BUSY_GRID_Y 4
#define HV_BUSY_MAX    40  // vanaf dit gemiddelde verschil behandelen we de plek als "maximaal druk"
static int _hv_busyheid(int x, int y, int w, int h) {
    int vorige = -1;
    long verschil_som = 0;
    int n = 0;
    for (int gy = 0; gy < HV_BUSY_GRID_Y; gy++) {
        int sy = y + (gy * h) / HV_BUSY_GRID_Y + h / (HV_BUSY_GRID_Y * 2);
        for (int gx = 0; gx < HV_BUSY_GRID_X; gx++) {
            int sx = x + (gx * w) / HV_BUSY_GRID_X + w / (HV_BUSY_GRID_X * 2);
            uint16_t p = haven_achtergrond_pixel(sx, sy);
            int r5 = (p >> 11) & 0x1F, g6 = (p >> 5) & 0x3F, b5 = p & 0x1F;
            int helderheid = (r5 * 8 + g6 * 4 + b5 * 8) / 3;  // ruwe helderheid, geen exacte YUV nodig
            if (vorige >= 0) { verschil_som += abs(helderheid - vorige); n++; }
            vorige = helderheid;
        }
    }
    return n > 0 ? (int)(verschil_som / n) : 0;
}

// Zet de busyheid om in een oplicht-sterkte tussen de basis- en max-waarde.
static uint8_t _hv_sterkte(int x, int y, int w, int h, uint8_t basis, uint8_t max_sterkte) {
    int busy = constrain(_hv_busyheid(x, y, w, h), 0, HV_BUSY_MAX);
    return (uint8_t)(basis + ((long)(max_sterkte - basis) * busy) / HV_BUSY_MAX);
}

// Vult hv_tegel_buf met de (opgelichte/getinte) fotopixels achter (x,y,w,h) en
// tekent die in één keer — dit IS de tegelachtergrond, er komt verder nergens
// nog een vlakke vulkleur overheen.
static void _hv_foto_achtergrond_teken(int x, int y, int w, int h, bool aan) {
    size_t nodig = (size_t)w * (size_t)h;
    if (!_hv_tegel_buf_klaar(nodig)) {
        tft.fillRect(x, y, w, h, aan ? RGB565(2, 10, 2) : C_SURFACE);  // heap-tekort: nette vlakke terugval
        return;
    }
    uint8_t sterkte = aan ? _hv_sterkte(x, y, w, h, HV_TILE_GROEN_LICHT, HV_TILE_GROEN_LICHT_MAX)
                          : _hv_sterkte(x, y, w, h, HV_TILE_LICHT, HV_TILE_LICHT_MAX);
    for (int ry = 0; ry < h; ry++) {
        int sy = y + ry;
        for (int rx = 0; rx < w; rx++) {
            uint16_t p = haven_achtergrond_pixel(x + rx, sy);
            hv_tegel_buf[ry * w + rx] = aan ? _hv_licht_groen(p, sterkte) : _hv_licht(p, sterkte);
        }
    }
    tft.draw16bitRGBBitmap(x, y, hv_tegel_buf, w, h);
}

// De fotovulling hierboven is een rechthoek (één bitmap-call, sneller dan per
// afgeronde hoek tekenen); de 4 hoekjes buiten de KNOP_R-afronding steken er
// daardoor vierkant doorheen. Die hoekpixels terugzetten naar de ORIGINELE
// (ongetinte) fotokleur — exact wat er al stond vóórdat deze tegel getekend
// werd, dus sluit naadloos aan op de foto in de kloof ernaast — i.p.v. een
// vlakke kleur, die tegen de kleurrijke foto als een lelijke hap zou ogen.
static uint16_t _hv_hoek_pix(int x, int y);
static void _hv_hoeken_afronden(int x, int y, int w, int h, int r) {
    for (int dy = 0; dy < r; dy++) {
        int cdy = r - dy;
        for (int dx = 0; dx < r; dx++) {
            int cdx = r - dx;
            if (cdx * cdx + cdy * cdy <= r * r) continue;  // binnen de afronding: niet aankomen
            tft.drawPixel(x + dx,         y + dy,         _hv_hoek_pix(x + dx,         y + dy));
            tft.drawPixel(x + w - 1 - dx, y + dy,         _hv_hoek_pix(x + w - 1 - dx, y + dy));
            tft.drawPixel(x + dx,         y + h - 1 - dy, _hv_hoek_pix(x + dx,         y + h - 1 - dy));
            tft.drawPixel(x + w - 1 - dx, y + h - 1 - dy, _hv_hoek_pix(x + w - 1 - dx, y + h - 1 - dy));
        }
    }
}

// PANEEL-knoppen waarvan de naam op een exterieur-lichtfunctie duidt maar die
// geen genummerde IL-lampgroep zijn (bv. "**E_dek", "**E_navigatie") horen
// qua gebruik bij VERLICHTING, niet bij de losse APPARATEN — gedeelde
// herkenning met paneel_icoon()'s I_DEKLICHT-detectie (screen_main.ino), zodat
// tegel-groepering en icoon nooit uit de pas kunnen lopen.
static bool _hv_is_licht_naam(const char* naam) {
    return paneel_naam_is_exterieur(naam);
}

// Aantal kolommen + tegelbreedte binnen een kolom van breedte 'w' — 1 op de
// smalste helften (kleine SCREEN_SMALL-schermen, naast elkaar gedeeld), tot
// 2 op de 800px S3-referentie.
static void _hv_layout(int w, int* cols, int* tile_w) {
    *cols = constrain(w / 150, 1, 2);
    *tile_w = (w - (*cols - 1) * HV_GAP) / *cols;
}

// Zelfde scan+sortering als screen_lampen.ino's _lp_scan() — elke keer bij
// een volledige hertekening opnieuw, zodat een net aangemaakte lampgroep of
// PANEEL-knop meteen verschijnt.
static void _hv_scan() {
    _hv_buf_klaar();

    hv_lamp_cnt = 0;
    int n = io_totaal();   // ook lampen op andere computers (gedeelde IO)
    for (int i = 0; i < n && hv_lamp_cnt < LAMP_MAX; i++) {
        int nr = io_il_kanaal_lamp_nr(i);
        if (nr < 1) continue;
        bool al = false;
        for (int j = 0; j < hv_lamp_cnt; j++) if (hv_lamp_nrs[j] == nr) { al = true; break; }
        if (!al && (!kamer_modus || kamer_lamp(&kamer_eigen, nr))) hv_lamp_nrs[hv_lamp_cnt++] = nr;
    }
    for (int a = 0; a < hv_lamp_cnt; a++)
        for (int b = a + 1; b < hv_lamp_cnt; b++)
            if (hv_lamp_nrs[b] < hv_lamp_nrs[a]) { int t = hv_lamp_nrs[a]; hv_lamp_nrs[a] = hv_lamp_nrs[b]; hv_lamp_nrs[b] = t; }

    hv_paneel_cnt = 0;
    hv_licht_paneel_cnt = 0;
    int pn = kamer_modus ? KP_APP_MAX : huispaneel_aantal();
    for (int i = 0; i < pn; i++) {
        if (kamer_modus && !kamer_eigen.app[i][0]) continue;
        const char* naam = kamer_modus ? kamer_eigen.app[i] : huispaneel_knop_naam(i);
        int idx = kamer_modus ? HV_IDX_KAMER + i : i;
        if (io_il_lamp_nr(naam) > 0) continue;  // al gedekt door de LAMPEN-sectie
        if (!io_paneel_knop_aanwezig(naam)) continue;  // geen uitgang (ook niet op een andere computer): niet tonen
        if (_hv_is_licht_naam(naam) && hv_licht_paneel_idx && hv_licht_paneel_cnt < HUISPANEEL_KNOP_MAX) {
            hv_licht_paneel_idx[hv_licht_paneel_cnt++] = idx;
        } else if (hv_paneel_idx && hv_paneel_cnt < HUISPANEEL_KNOP_MAX + 1) {
            hv_paneel_idx[hv_paneel_cnt++] = idx;
        }
    }
    if (kamer_modus && hv_paneel_idx) hv_paneel_idx[hv_paneel_cnt++] = HV_IDX_INST;   // altijd als laatste

    hv_overig_aanwezig = io_hoofdverlichting_aanwezig() && (!kamer_modus || kamer_eigen.ov);
    _hv_sl_scan();
}

// Tegelrand: fotovulling + afgeronde hoeken + rand/accent-balk (aan-status).
static void _hv_tile_frame(int x, int y, int w, int h, bool aan) {
    _hv_foto_achtergrond_teken(x, y, w, h, aan);
    _hv_hoeken_afronden(x, y, w, h, KNOP_R);
    if (aan) { tft.drawRoundRect(x, y, w, h, KNOP_R, C_CYAN); tft.fillRoundRect(x, y, 5, h, 3, C_CYAN); }
    else       tft.drawRoundRect(x, y, w, h, KNOP_R, C_SURFACE2);
}

// Schaalbaar peertje-symbool voor de WIT/ROOD-knoppen — anders dan
// teken_icoon_lamp() (die alleen "aan" een kleur toont, "uit" altijd grijs)
// blijft de OMTREK hier altijd in de eigen kleur staan, ook uit, zodat WIT en
// ROOD ook zonder tekstlabel meteen herkenbaar zijn.
static void _hv_peertje(int cx, int cy, int r, uint16_t kleur, bool aan) {
    int by = cy - 2;
    if (aan) { tft.fillCircle(cx, by, r, kleur); ui_glow(cx, by, r, kleur, 2); }
    else       tft.drawCircle(cx, by, r, kleur);
    tft.drawFastVLine(cx, by + r - 1, r / 2, kleur);
    tft.drawFastHLine(cx - r / 2, by + r + r / 2 - 2, r, kleur);
    if (aan) {
        int e = r + r / 2;
        tft.drawLine(cx,     by - r - 2, cx,     by - e - 2, kleur);
        tft.drawLine(cx - r, by - r / 2, cx - e, by - r,     kleur);
        tft.drawLine(cx + r, by - r / 2, cx + e, by - r,     kleur);
        tft.drawLine(cx - e, by,         cx - r - 2, by,     kleur);
        tft.drawLine(cx + e, by,         cx + r + 2, by,     kleur);
    }
}

// Schaalbare versies van I_LICHT_AAN (zonnetje)/I_LICHT_UIT (cirkel+kruis).
static void _hv_aan_symbool(int cx, int cy, int r, uint16_t kleur) {
    int core = r * 4 / 7;
    tft.fillCircle(cx, cy, core, kleur);
    tft.drawFastHLine(cx - r,     cy, r - core, kleur);
    tft.drawFastHLine(cx + core,  cy, r - core, kleur);
    tft.drawFastVLine(cx, cy - r,     r - core, kleur);
    tft.drawFastVLine(cx, cy + core,  r - core, kleur);
    int d1 = (int)(core * 0.9f), d2 = (int)(r * 0.9f);
    tft.drawLine(cx - d2, cy - d2, cx - d1, cy - d1, kleur);
    tft.drawLine(cx + d1, cy - d1, cx + d2, cy - d2, kleur);
    tft.drawLine(cx - d2, cy + d2, cx - d1, cy + d1, kleur);
    tft.drawLine(cx + d1, cy + d1, cx + d2, cy + d2, kleur);
}
static void _hv_uit_symbool(int cx, int cy, int r, uint16_t kleur) {
    tft.drawCircle(cx, cy, r, kleur);
    int d = (int)(r * 0.7f);
    tft.drawLine(cx - d, cy - d, cx + d, cy + d, kleur);
    tft.drawLine(cx - d, cy + d, cx + d, cy - d, kleur);
}

// ─── Tegels: genummerde lampgroepen ────────────────────────────────────────
// "aan" is de EFFECTIEVE stand (io_lamp_effectief_aan): een lamp die alleen
// een **IL_wit<N> heeft toont UIT zodra de kleur op rood staat, ook als de
// gebruiker 'm met lamp_aan[N] heeft "aangezet" — precies zoals de fysieke
// uitgang zich gedraagt (zie io_verlichting_update()).
static void _hv_lamp_teken(int nr, int x, int y, int w, int h) {
    bool aan = io_lamp_effectief_aan(nr);
    _hv_tile_frame(x, y, w, h, aan);
    teken_icoon_lamp(x + w / 2, y + h * 3 / 8, aan, io_lamp_rood(nr), HV_CONTENT_UIT);

    char lbl[IO_NAAM_LEN]; lamp_label(nr, lbl, sizeof(lbl));
    tft.setTextSize(1); tft.setTextColor(aan ? C_CYAN : HV_CONTENT_UIT);
    int maxch = (w - 8) / 6;
    if ((int)strlen(lbl) > maxch && maxch > 0) lbl[maxch] = '\0';
    int tw = strlen(lbl) * 6;
    tft.setCursor(x + (w - tw) / 2, y + h * 6 / 8 - 2);
    tft.print(lbl);
}

static void _hv_lamp_toggle(int nr) {
    char naam[8]; snprintf(naam, sizeof(naam), "**IL_%d", nr);
    net_io_apparaat_toggle(naam);
}

// Uitgestelde tik op een lamptegel (lamp_menu.h): na het schakelen alleen die tegel opnieuw.
static int _hv_tik_nr = 0, _hv_tik_x = 0, _hv_tik_y = 0, _hv_tik_w = 0;
static void _hv_na_lamp_tik() {
    if (actief_scherm != SCREEN_HAVEN || _hv_tik_nr <= 0) return;
    _hv_lamp_teken(_hv_tik_nr, _hv_tik_x, _hv_tik_y, _hv_tik_w, HV_TILE_H);
}

// ─── Tegel: "OVERIGE LAMPEN" — de ongenummerde **IL_wit/**IL_rood-kanalen
// ("hoofdverlichting"), die anders nergens een eigen aan/uit-knop hebben (geen
// lampnummer dus geen PANEEL-knop mogelijk). Alleen getekend/getikt als
// hv_overig_aanwezig (zie _hv_scan()).
static void _hv_overig_teken(int x, int y, int w, int h) {
    bool aan = io_hoofdverlichting_aan();
    _hv_tile_frame(x, y, w, h, aan);
    teken_icoon_lamp(x + w / 2, y + h * 3 / 8, aan, interieur_kleur_rood, HV_CONTENT_UIT);

    const char* lbl = "OVERIGE LAMPEN";
    char buf[20]; strncpy(buf, lbl, sizeof(buf) - 1); buf[sizeof(buf) - 1] = '\0';
    tft.setTextSize(1); tft.setTextColor(aan ? C_CYAN : HV_CONTENT_UIT);
    int maxch = (w - 8) / 6;
    if ((int)strlen(buf) > maxch && maxch > 0) buf[maxch] = '\0';
    int tw = strlen(buf) * 6;
    tft.setCursor(x + (w - tw) / 2, y + h * 6 / 8 - 2);
    tft.print(buf);
}

// ALLES AAN/UIT is uitsluitend bedoeld voor de BINNENverlichting (**IL_...) —
// genummerde lampgroepen + de ongenummerde hoofdverlichting. Exterieur-lichten
// (hv_licht_paneel_idx, "**E_..."/"dek") doen NIET mee: die blijven los per
// tegel schakelbaar, zodat bv. het deklicht niet per ongeluk meeschakelt met
// een "alles uit" voor binnen.
static void _hv_alles_aan() {
    for (int j = 0; j < hv_lamp_cnt; j++) if (!lamp_aan[hv_lamp_nrs[j]]) _hv_lamp_toggle(hv_lamp_nrs[j]);
    if (hv_overig_aanwezig && !io_hoofdverlichting_aan()) io_hoofdverlichting_toggle();
    io_verlichting_update(); net_app_staat_sturen(); state_save();
}
static void _hv_alles_uit() {
    for (int j = 0; j < hv_lamp_cnt; j++) if (lamp_aan[hv_lamp_nrs[j]]) _hv_lamp_toggle(hv_lamp_nrs[j]);
    if (hv_overig_aanwezig && io_hoofdverlichting_aan()) io_hoofdverlichting_toggle();
    io_verlichting_update(); net_app_staat_sturen(); state_save();
}

// Kleur voor het icoon zelf, los van de aan/uit-status (die al zichtbaar is
// via de tegelrand/accentbalk, zie _hv_tile_frame) — Brendan wil dat het
// SYMBOOL het type apparaat verraadt: water blauw, 230V een geel bliksempje.
// Alleen de twee expliciet genoemde types krijgen nu een eigen kleur; de rest
// valt terug op 'standaard' (de bestaande aan/uit-kleur) tot er meer voorbeelden
// gevraagd worden.
static uint16_t _hv_app_icoon_kleur(int icoon, uint16_t standaard) {
    switch (icoon) {
        case I_WATER: return RGB565(70, 165, 255);
        case I_230V:  return RGB565(255, 205, 40);
        default:      return standaard;
    }
}

static int _hv_app_ic_o(int v, float s) { return (int)(v * s + (v >= 0 ? 0.5f : -0.5f)); }

// Grotere variant van teken_icoon()'s USB/230V/TV/WATER/DEKLICHT, specifiek
// voor huispaneel-tegels — Brendan vond de symbolen te weinig dominant.
// Zelfde relatieve vormen als de kleine 16px-canvas-iconen (herkenbaar
// dezelfde tekening), alleen geschaald met 's' — teken_icoon() zelf blijft
// ongemoeid voor al zijn andere (kleinformaat) aanroepers elders in de app
// (nav bar, vaarmodus-knoppen, apps-bureaublad).
static void _hv_app_icoon_teken(int icoon, int cx, int cy, float s, uint16_t kleur) {
    switch (icoon) {
        case I_USB: {
            // USB-drietand: balletje ONDERIN, stam naar het vertakpunt. De
            // 3 symbolen staan op verschillende hoogte (middentak hoogste
            // met driehoek, rechtertak middelste hoogte met vierkant,
            // linkertak laagste met cirkel). Beide zij-takken nu eerst een
            // stukje schuin vanaf het vertakpunt en dan recht omhoog naar
            // het symbool, zodat de lijn er precies op aansluit (geen
            // gaatje meer); driehoek een fractie kleiner dan de vorige ronde
            // en meer hoogteverschil tussen de 3 takken. Vierkant (rechts)
            // nu een fractie lager, en cirkel (links) heeft er zijn eigen
            // korte rechte stukje bij gekregen (schuin naar het vertakpunt,
            // dan recht omhoog naar de cirkel) — zo ziet het echte logo er
            // ook uit — en komt daardoor lager uit dan het vierkant.
            int o2 = max(2, _hv_app_ic_o(2, s)), o3 = _hv_app_ic_o(3, s),
                o4 = _hv_app_ic_o(4, s), o5 = _hv_app_ic_o(5, s),
                o7 = _hv_app_ic_o(7, s), o9 = _hv_app_ic_o(9, s);
            int o_tri = _hv_app_ic_o(5, s) / 2;   // driehoek: tussen o2 en o3 in, kleiner dan de vorige ronde (was o3)
            int r_zij = max(1, o2 - 1);           // cirkel/vierkant: iets kleiner dan de driehoek
            tft.fillCircle(cx, cy + o7, o2, kleur);                        // balletje onderin
            tft.drawFastVLine(cx, cy + o2, o7 - o2, kleur);                // stam naar het vertakpunt

            tft.drawLine(cx, cy + o2, cx - o4, cy - o2, kleur);            // linkertak (laagste): schuin...
            tft.drawFastVLine(cx - o4, cy - o3, o3 - o2, kleur);           // ...dan een kort stukje recht omhoog naar de cirkel
            tft.fillCircle(cx - o4, cy - o3 - r_zij, r_zij, kleur);        // ...die er precies op aansluit

            tft.drawFastVLine(cx, cy - o9, o9 + o2, kleur);                // middentak (hoogste): recht omhoog
            tft.fillTriangle(cx - o_tri, cy - o9, cx + o_tri, cy - o9, cx, cy - o9 - o_tri, kleur);  // driehoek, sluit aan op de lijn

            tft.drawLine(cx, cy + o2, cx + o4, cy - o2, kleur);            // rechtertak (middelste hoogte, iets lager): schuin...
            tft.drawFastVLine(cx + o4, cy - o5, o5 - o2, kleur);           // ...dan recht omhoog naar het vierkant
            tft.fillRect(cx + o4 - r_zij, cy - o5 - 2 * r_zij, 2 * r_zij, 2 * r_zij, kleur);  // ...die er precies op aansluit
            break;
        }
        case I_230V: {
            // Echte "Z"-bliksemschicht — vorige poging (met "nette", ronde
            // eigen coördinaten) brak de zigzag en oogde als een ruit. Deze
            // punten zijn rechtstreeks herleid uit een bestaand, beproefd
            // bliksem-icoon-pad (Bootstrap Icons "lightning", herschaald),
            // niet zelfbedacht — platte top, 2 asymmetrische kepen, spitse
            // punt onderaan. Fan-triangulatie (5 driehoeken) vanaf de
            // bovenste keep (p3).
            int o1 = _hv_app_ic_o(1, s), o2 = _hv_app_ic_o(2, s), o3 = _hv_app_ic_o(3, s),
                o4 = _hv_app_ic_o(4, s), o9 = _hv_app_ic_o(9, s);
            int top_half = o3;      // vorige ronde halveerde dit per ongeluk — top moet juist ~150% van o2 zijn (o3/o2 = 1.5)
            int p1x = cx - top_half, p1y = cy - o9 + 5;   // platte top, links — 5px lager: echte bovenkant loopt nu een beetje schuin
            int p2x = cx + top_half, p2y = cy - o9;       // platte top, rechts
            int p3x = cx + o1, p3y = cy - o2;   // keep 1 (bovenste)
            int p4x = cx + o4, p4y = cy - o2;   // sprong bij keep 1
            int p5x = cx - o2, p5y = cy + o9;   // spitse punt onderaan
            int p6x = cx - o1, p6y = cy + o2;   // keep 2 (onderste)
            int p7x = cx - o4, p7y = cy + o2;   // sprong bij keep 2
            uint16_t licht  = RGB565(255, 240, 150);
            uint16_t donker = RGB565(200, 130, 10);
            tft.fillTriangle(p3x, p3y, p4x, p4y, p5x, p5y, kleur);
            tft.fillTriangle(p3x, p3y, p5x, p5y, p6x, p6y, kleur);
            tft.fillTriangle(p3x, p3y, p6x, p6y, p7x, p7y, kleur);
            tft.fillTriangle(p3x, p3y, p7x, p7y, p1x, p1y, kleur);
            tft.fillTriangle(p3x, p3y, p1x, p1y, p2x, p2y, kleur);
            tft.drawLine(p2x, p2y, p3x, p3y, licht);   // rechterflank boven = glans
            tft.drawLine(p5x, p5y, p6x, p6y, donker);  // linkerflank onder = schaduw
            break;
        }
        case I_TV: {
            // Kast als 2 dikke (~5pt) lagen exact over elkaar — één afgerond,
            // één scherp — plus dikkere (2-3px) konijnenoren-antenne, met wat
            // luchtruimte tussen de sprieten en de bovenkant van de tegel
            // (was: te strak tegen de rand). Voet nu een trapezium (~9px
            // onder, ~6px boven — vaste pixelbreedtes, niet schalend met s)
            // i.p.v. een rechte balk, en een fractie hoger/korter.
            int dik = max(2, _hv_app_ic_o(2, s));    // ~5pt kaderdikte
            int o3 = _hv_app_ic_o(3, s),
                o4 = _hv_app_ic_o(4, s), o5 = _hv_app_ic_o(5, s),
                o7 = _hv_app_ic_o(7, s), o8 = _hv_app_ic_o(8, s), o11 = _hv_app_ic_o(11, s),
                o16 = _hv_app_ic_o(16, s);
            int bx = cx - o8, by = cy - o5;
            // Antenne-tip nu op o10 (was o12/o13) — nog wat korter, de vorige
            // marge tot de bovenkant van de tegel was nog niet genoeg (leek
            // afgesneden/weg).
            int o10 = _hv_app_ic_o(10, s);
            for (int d = -1; d <= 1; d++) {                                // antenne, 3x geteken (±1px) voor meer dikte
                tft.drawLine(cx - o3 + d, by, cx - o7 + d, cy - o10, kleur);
                tft.drawLine(cx + o3 + d, by, cx + o7 + d, cy - o10, kleur);
            }
            // Laag 1: scherpe, dikke rand
            for (int i = 0; i < dik; i++)
                tft.drawRect(bx + i, by + i, o16 - 2 * i, o11 - 2 * i, kleur);
            // Laag 2: afgeronde, dikke rand — exact dezelfde plek erover
            for (int i = 0; i < dik; i++)
                tft.drawRoundRect(bx + i, by + i, o16 - 2 * i, o11 - 2 * i, o3, kleur);
            // Bug: voet_top_y stond hierboven op cy+o5, wat BOVEN de werkelijke
            // onderkant van de kast (by+o11) ligt — de voet begon dus binnen
            // de kastrand zelf en verdween daar bijna helemaal in. Nu expliciet
            // vanaf de echte onderkant, en een stuk langer (was maar o2 hoog).
            int tv_onder = by + o11;
            // Voet nu gekoppeld aan de kastbreedte (o16) i.p.v. vaste
            // pixelbreedtes — bijna zo breed als de binnenkant van de kast
            // (gevraagd), taps naar een smallere hals bovenaan.
            int bot_w = max(6, o16 - 2 * dik - 2);
            int top_w = max(4, bot_w * 3 / 5);
            int voet_top_y = tv_onder, voet_bot_y = tv_onder + o4;
            tft.fillTriangle(cx - top_w / 2, voet_top_y, cx + top_w / 2, voet_top_y, cx - bot_w / 2, voet_bot_y, kleur);
            tft.fillTriangle(cx + top_w / 2, voet_top_y, cx + bot_w / 2, voet_bot_y, cx - bot_w / 2, voet_bot_y, kleur);
            // Horizontale voet — een liggende balk net onder het pootje,
            // iets breder dan de onderkant ervan.
            int voet_w = bot_w + o3;
            for (int i = 0; i < dik; i++)
                tft.drawFastHLine(cx - voet_w / 2, voet_bot_y + i, voet_w, kleur);
            break;
        }
        case I_WATER: {
            // Maan-accenten nu als ring-segment (tft.fillArc(), zelfde
            // primitief als de AUTO-knop in screen_main.ino) tussen een
            // binnen- en buitenstraal die allebei BINNEN de druppelrand
            // blijven. Dat geeft automatisch, van buiten naar binnen: een
            // randje druppelkleur, dan het maantje, dan weer druppelkleur in
            // het gat — precies gevraagd, en betrouwbaarder dan de vorige
            // "hap uit 2 cirkels"-techniek (die de sikkel bijna tot de
            // druppelrand liet doorlopen).
            int o1 = _hv_app_ic_o(1, s), o2 = _hv_app_ic_o(2, s),
                o5 = _hv_app_ic_o(5, s), o9 = _hv_app_ic_o(9, s);
            int dcx = cx, dcy = cy + o2;   // druppel(bol)centrum
            uint16_t licht  = RGB565(195, 228, 255);
            uint16_t donker = RGB565(15, 85, 170);
            int buiten_r = max(o2 + 1, o5 - o1);   // randje druppelkleur vóór het maantje
            int binnen_r = max(1, buiten_r - o2);  // en weer druppelkleur ná het maantje (het gat)
            int mid_r = binnen_r + (buiten_r - binnen_r) / 2;
            int tip = 12;   // graden dunner gemaakt aan elk uiteinde, voor een puntiger maantje
            // Driehoek-basis op o5+o1 sloot mooi aan, maar bleek een fractie
            // te breed (~3px, vast getal) — stak net iets uit voorbij de bol.
            int driehoek_breedte = max(o2 + 1, o5 + o1 - 3);
            tft.fillTriangle(cx, cy - o9, cx - driehoek_breedte, cy + o2, cx + driehoek_breedte, cy + o2, kleur);
            tft.fillCircle(dcx, dcy, o5, kleur);
            tft.fillArc(dcx, dcy, buiten_r, binnen_r, 195 + tip, 255 - tip, licht);  // glans: volle band in het midden...
            tft.fillArc(dcx, dcy, buiten_r, mid_r, 195, 195 + tip, licht);           // ...dunner uiteinde 1
            tft.fillArc(dcx, dcy, mid_r, binnen_r, 255 - tip, 255, licht);          // ...dunner uiteinde 2
            tft.fillArc(dcx, dcy, buiten_r, binnen_r, 15 + tip, 75 - tip, donker);   // schaduw: volle band in het midden...
            tft.fillArc(dcx, dcy, buiten_r, mid_r, 15, 15 + tip, donker);           // ...dunner uiteinde 1
            tft.fillArc(dcx, dcy, mid_r, binnen_r, 75 - tip, 75, donker);          // ...dunner uiteinde 2
            break;
        }
        case I_DEKLICHT: {
            int o7 = _hv_app_ic_o(7, s), o4 = _hv_app_ic_o(4, s), o10 = _hv_app_ic_o(10, s),
                o3 = _hv_app_ic_o(3, s), o2 = _hv_app_ic_o(2, s), o1 = _hv_app_ic_o(1, s),
                o9 = _hv_app_ic_o(9, s), o8 = _hv_app_ic_o(8, s);
            tft.fillTriangle(cx - o7, cy - o4, cx + o7, cy - o4, cx, cy - o10, kleur);
            tft.fillCircle(cx, cy - o2, o3, kleur);
            tft.drawLine(cx,      cy + o1, cx,      cy + o9, kleur);
            tft.drawLine(cx - o2, cy + o1, cx - o7, cy + o8, kleur);
            tft.drawLine(cx + o2, cy + o1, cx + o7, cy + o8, kleur);
            break;
        }
        default:
            teken_icoon(icoon, cx, cy, kleur);
    }
}

// ─── Tegels: PANEEL-apparaten (ook de 'dek'-achtige lichten) ──────────────
// Eigen (niet-opake) variant van screen_main.ino's paneel_knop_teken() — die
// gedeelde functie tekent zelf een opake achtergrond en wordt ook door het
// hoofdscherm gebruikt, dus daar knoop ik de fotovulling niet aan vast.
static void _hv_paneel_tegel_teken(int x, int y, int w, int h, const char* label,
                                    int icoon, bool aan, bool mix) {
    _hv_tile_frame(x, y, w, h, aan);
    uint16_t fg = aan ? C_CYAN : HV_CONTENT_UIT;
    if (icoon == I_LAMP) {
        teken_icoon_lamp(x + w / 2, y + h * 3 / 8, aan, interieur_kleur_rood, HV_CONTENT_UIT);
        tft.setTextSize(1); tft.setTextColor(fg);
        int tw = strlen(label) * 6;
        tft.setCursor(x + (w - tw) / 2, y + h - 16);
        tft.print(label);
    } else if (icoon >= 0) {
        // Symbool dominant en groot; de naam eronder mag kleiner — het symbool
        // moet het al verklaren (Brendans expliciete wens). Schaal t.o.v.
        // teken_icoon()'s ~16-18px-canvas-referentie, geclamped zodat een heel
        // kleine of heel grote tegel geen absurd symbool krijgt.
        float s = constrain(min(w, h) / 32.0f, 1.2f, 4.5f);
        uint16_t ic_kleur = _hv_app_icoon_kleur(icoon, fg);
        _hv_app_icoon_teken(icoon, x + w / 2, y + h * 2 / 5, s, ic_kleur);
        tft.setTextSize(1); tft.setTextColor(fg);
        int tw = strlen(label) * 6;
        tft.setCursor(x + (w - tw) / 2, y + h - 16);
        tft.print(label);
    } else {
        // Geen symbool bekend voor deze naam: tekst blijft op de oude, grote
        // schaal (uitzondering op Brendans verzoek).
        tft.setTextSize(2); tft.setTextColor(fg);
        int tw = strlen(label) * 12;
        tft.setCursor(x + (w - tw) / 2, y + h / 2 - 8);
        tft.print(label);
    }
    if (mix) tft.fillRoundRect(x + 4, y + h - 6, w - 8, 4, 2, C_ORANGE);
}

static const char* _hv_naam(int idx) {
    if (idx >= HV_IDX_KAMER) return (idx - HV_IDX_KAMER < KP_APP_MAX) ? kamer_eigen.app[idx - HV_IDX_KAMER] : "";
    return idx >= 0 ? huispaneel_knop_naam(idx) : "";
}

static bool _hv_pin_wacht = false;   // pincode voor KAMER INSTELLEN
// Plek van knop i (zelfde rekensom voor tekenen en tikken)
static void _hv_sl_rect(int i, int* x, int* y, int* w, int* h) {
    const int q = HV_SL_Q;
    *w = q; *h = q;
#if SCREEN_SMALL
    bool zn = i >= hv_sl_nd;
    int k = zn ? i - hv_sl_nd : i;
    *x = _hv_vak_x + HV_SL_PAD + k * (q + HV_SL_PAD);
    *y = _hv_vak_y + HV_SECTIE_H + 2 + (zn ? q + HV_SL_PAD : 0);
#else
    int rw = HV_SL_K * q + (HV_SL_K - 1) * HV_SL_PAD;                  // breedte van het raster, gecentreerd
    int x0 = _hv_vak_x + (_hv_vak_w - rw) / 2, y0 = _hv_vak_y + 6 + 14;
    int k = i;
    if (i >= hv_sl_nd) {                                                 // zones: onder de deuren, met kop ZONES
        y0 += ((hv_sl_nd + HV_SL_K - 1) / HV_SL_K) * (q + HV_SL_PAD) + 14;
        k = i - hv_sl_nd;
    }
    *x = x0 + (k % HV_SL_K) * (q + HV_SL_PAD);
    *y = y0 + (k / HV_SL_K) * (q + HV_SL_PAD);
#endif
}
#if !SCREEN_SMALL
// Kolomachtergrond: de foto, licht getint in de themakleur (C_CYAN half naar wit)
static uint16_t _hv_kol_pix(int x, int y) {
    uint16_t c = C_CYAN;
    uint8_t r5 = (uint8_t)((((c >> 11) & 31) + 31) / 2), g6 = (uint8_t)((((c >> 5) & 63) + 63) / 2), b5 = (uint8_t)(((c & 31) + 31) / 2);
    return haven_kleur_meng(haven_achtergrond_pixel(x, y), r5, g6, b5, 120);
}
static void _hv_kol_achtergrond(int x, int y, int w, int h) {
    const int strook = 8;
    if (!_hv_tegel_buf_klaar((size_t)w * strook)) { tft.fillRect(x, y, w, h, C_SURFACE2); return; }
    for (int sy = 0; sy < h; sy += strook) {
        int sh = min(strook, h - sy);
        for (int ry = 0; ry < sh; ry++) for (int rx = 0; rx < w; rx++) hv_tegel_buf[ry * w + rx] = _hv_kol_pix(x + rx, y + sy + ry);
        tft.draw16bitRGBBitmap(x, y + sy, hv_tegel_buf, w, sh);
    }
}
#endif
static bool _hv_hoek_kol = false;   // hoekjes van een slotknop: kolomtint i.p.v. de kale foto terugzetten
static uint16_t _hv_hoek_pix(int x, int y) {
#if !SCREEN_SMALL
    if (_hv_hoek_kol) return _hv_kol_pix(x, y);
#endif
    return haven_achtergrond_pixel(x, y);
}
static void _hv_sl_tegel(int i) {
    int x, y, w, h; _hv_sl_rect(i, &x, &y, &w, &h);
    int it = hv_sl_it[i];
#if !SCREEN_SMALL
    _hv_hoek_kol = true;
#endif
    _hv_tile_frame(x, y, w, h, false);
    _hv_hoek_kol = false;
    if (it == HV_SL_MEER) {   // MEER: naar het overzicht
        char t[8]; snprintf(t, sizeof(t), "+%d", hv_sl_meer);
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(x + (w - (int)strlen(t) * 12) / 2, y + h / 2 - 14); tft.print(t);
        tft.setTextSize(1); tft.setTextColor(HV_CONTENT_UIT);
        tft.setCursor(x + (w - 24) / 2, y + h / 2 + 8); tft.print("MEER");
        return;
    }
    uint32_t z = _hv_sl_zones_van(it);
    char naam[SLOT_NAAM_LEN + 8];
    int st; bool let, direct;
    if (it == 0 || (it & HV_SL_ZONE)) {
        st = slot_staat_zones(z); let = slot_waarschuwing_zones(z); direct = slot_knop_direct(z, 0);
        if (it == 0) snprintf(naam, sizeof(naam), kamer_modus ? "KAMER" : "ALLES");
        else slot_zone_label(it & 0x3F, naam, sizeof(naam));
    } else { st = slot_is_dicht(it) ? 3 : 1; let = slot_waarschuwing(it); direct = slot_knop_direct(SLOT_ZONES_ALLE, it); slot_label(it, naam, sizeof(naam)); }
    slot_knop_inhoud(x, y, w, h, st, let, direct, naam, HV_CONTENT_UIT);
}
static void _hv_sl_tegels() {
    for (int i = 0; i < hv_sl_cnt; i++) _hv_sl_tegel(i);
    _hv_vak_som = _hv_vak_som_nu();
}
static void _hv_sl_kop(int x, int y, const char* t) {
    tft.setTextSize(1); tft.setTextColor(HV_CONTENT_UIT); tft.setCursor(x, y); tft.print(t);
}
static void _hv_slotvak_teken(int x0, int y, int w) {
    _hv_vak_x = -1;
    if (!hv_sl_cnt) return;
#if SCREEN_SMALL
    int vh = _hv_vak_hoogte();
    if (y + vh <= HV_START_Y || y >= HV_LIST_BOT) return;
    _hv_vak_x = x0; _hv_vak_y = y; _hv_vak_w = w;
    tft.drawRoundRect(x0, y, w, vh, 10, C_TEXT_DIM);
    tft.drawRoundRect(x0 + 1, y + 1, w - 2, vh - 2, 9, C_TEXT_DIM);
    tft.setTextSize(1); tft.setTextColor(C_TEXT);
    tft.setCursor(x0 + 10, y + 6); tft.print(kamer_modus ? "SLOTEN - KAMER" : (hv_sl_cnt > hv_sl_nd ? "SLOTEN / ZONES" : "SLOTEN"));
#else
    (void)x0; (void)y; (void)w;
    _hv_vak_x = TFT_W - HV_KOL_W; _hv_vak_y = HV_START_Y; _hv_vak_w = HV_KOL_W;
    _hv_kol_achtergrond(_hv_vak_x, HV_START_Y, HV_KOL_W, NAV_Y - HV_START_Y);
    tft.drawFastVLine(_hv_vak_x, HV_START_Y, NAV_Y - HV_START_Y, C_CYAN);
    _hv_sl_kop(_hv_vak_x + HV_SL_PAD + 2, HV_START_Y + 8, kamer_modus ? "SLOTEN - KAMER" : "SLOTEN");
    if (hv_sl_cnt > hv_sl_nd) {
        int x, yz, w2, h2; _hv_sl_rect(hv_sl_nd, &x, &yz, &w2, &h2);
        _hv_sl_kop(_hv_vak_x + HV_SL_PAD + 2, yz - 12, "ZONES");
    }
#endif
    _hv_sl_tegels();
}
static bool _hv_vak_zichtbaar() {
#if SCREEN_SMALL
    return _hv_vak_y >= HV_START_Y && _hv_vak_y + _hv_vak_hoogte() <= HV_LIST_BOT;
#else
    return true;
#endif
}
// Tik in het vak/de kolom: slotknop (pas bij loslaten wisselen; lang = overzicht). true = afgehandeld.
static bool _hv_slotvak_tik(int x, int y) {
    if (_hv_vak_x < 0) return false;
#if SCREEN_SMALL
    int vh = _hv_vak_hoogte();
#else
    int vh = NAV_Y - HV_START_Y;
#endif
    if (y < _hv_vak_y || y >= _hv_vak_y + vh || x < _hv_vak_x || x >= _hv_vak_x + _hv_vak_w) return false;
    for (int i = 0; i < hv_sl_cnt; i++) {
        int bx, by, bw, bh; _hv_sl_rect(i, &bx, &by, &bw, &bh);
        if (x < bx || x >= bx + bw || y < by || y >= by + bh) continue;
        int it = hv_sl_it[i];
        if (it == HV_SL_MEER) screen_slot_open(false);
        else slot_tik_uitstellen(_hv_sl_zones_van(it), (it == 0 || (it & HV_SL_ZONE)) ? 0 : it);
        return true;
    }
    return true;   // rand/kop: niets
}
static void _hv_inst_tegel_teken(int x, int y, int w, int h) {
    _hv_tile_frame(x, y, w, h, false);
    tft.setTextSize(w >= 90 ? 3 : 2); tft.setTextColor(HV_CONTENT_UIT);
    int t = w >= 90 ? 3 : 2;
    tft.setCursor(x + (w - 6 * t) / 2, y + h / 2 - 8 * t + 2); tft.print("+");
    tft.setTextSize(1);
    const char* l1 = "KAMER";
    const char* l2 = "INSTELLEN";
    tft.setCursor(x + (w - (int)strlen(l1) * 6) / 2, y + h - 26); tft.print(l1);
    tft.setCursor(x + (w - (int)strlen(l2) * 6) / 2, y + h - 15); tft.print(l2);
}

static void _hv_paneel_teken(int paneel_idx, int x, int y, int w, int h) {
    if (_hv_pin_wacht && pin_overlay_actief) return;   // niet over de pincode-invoer heen tekenen
    if (paneel_idx == HV_IDX_INST) { _hv_inst_tegel_teken(x, y, w, h); return; }
    const char* naam = _hv_naam(paneel_idx);
    byte s3 = (io_totaal() > 0 || paneel_idx >= HUISPANEEL_KNOP_MAX) ? io_apparaat_staat3(naam) : (dev_lokaal_huis[paneel_idx] ? 2 : 0);
    char lab[16]; paneel_label(naam, lab, sizeof(lab));
    _hv_paneel_tegel_teken(x, y, w, h, lab, paneel_icoon(naam), (s3 == 2), (s3 == 1));
}

static void _hv_paneel_toggle(int paneel_idx) {
    if (paneel_idx == HV_IDX_INST) {
        if (!config_ontgrendeld) { _hv_pin_wacht = true; pin_vereist_tonen(); return; }
        actief_scherm = SCREEN_KAMERPANEEL; scherm_bouwen = true; return;
    }
    net_io_apparaat_toggle(_hv_naam(paneel_idx));
    if (paneel_idx < HUISPANEEL_KNOP_MAX) dev_lokaal_huis[paneel_idx] = !dev_lokaal_huis[paneel_idx];
}

// Positie van tegel-index i (0-based) binnen een grid dat bij (x0, grid_top)
// begint — gedeeld door alle drie de tekenplekken (volledige hertekening,
// losse-tegel-hertekening, tik-hittest) zodat ze nooit uit de pas lopen.
static void _hv_tegel_rect(int x0, int grid_top, int i, int cols, int tile_w, int* tx, int* ty) {
    int col = i % cols, row = i / cols;
    *tx = x0 + col * (tile_w + HV_GAP);
    *ty = grid_top + row * (HV_TILE_H + HV_GAP);
}

// Tekent alleen de 4 ALGEMEEN-knoppen (WIT/ROOD/ALLES AAN/ALLES UIT) — los
// aanroepbaar voor een gerichte hertekening na een tik, zonder de rest van
// het scherm (en zeker niet de achtergrondfoto) opnieuw te tekenen.
static void _hv_redraw_algemeen(int x0, int w, int y_top) {
    int sq, row_y, bx[4];
    _hv_alg_layout(x0, w, y_top, &sq, &row_y, bx);
    if (row_y + sq <= HV_START_Y || row_y >= HV_LIST_BOT) return;  // buiten kijkvenster

    // Het peertje zelf toont de EFFECTIEVE kleur (interieur_kleur_rood) — ook
    // puur op AUTO, zonder handmatige overrule, zodat altijd zichtbaar is welke
    // kleur er nu geldt. Het kader (cyaan rand, zie _hv_tile_frame) blijft
    // gereserveerd voor "is dit een BEWUSTE handmatige keuze" (overrule) —
    // beide zijn los van elkaar afleesbaar.
    int overrule  = interieur_overrule_kleur();
    bool wit_act  = (overrule == 0);
    bool rood_act = (overrule == 1);
    int r = max(4, sq / 5);

    _hv_tile_frame(bx[0], row_y, sq, sq, wit_act);
    _hv_peertje(bx[0] + sq / 2, row_y + sq / 2, r, C_WHITE, !interieur_kleur_rood);

    _hv_tile_frame(bx[1], row_y, sq, sq, rood_act);
    _hv_peertje(bx[1] + sq / 2, row_y + sq / 2, r, C_LIGHT_ON_RED, interieur_kleur_rood);

    _hv_tile_frame(bx[2], row_y, sq, sq, false);
    _hv_aan_symbool(bx[2] + sq / 2, row_y + sq / 2, max(4, sq / 4), C_GREEN);

    _hv_tile_frame(bx[3], row_y, sq, sq, false);
    _hv_uit_symbool(bx[3] + sq / 2, row_y + sq / 2, max(4, sq / 4), HV_CONTENT_UIT);
}

// Tekent alleen het lampgroep-grid (+ 'dek'-achtige lichten) binnen
// VERLICHTING — los aanroepbaar zodat een WIT/ROOD- of ALLES AAN/UIT-tik niet
// de foto en de rest van het scherm hoeft te herbouwen (elke lamptegel z'n
// kleur/aan-status hangt af van de globale kleurmodus, dus bij zo'n tik moet
// wél het hele grid opnieuw — maar de foto/kolomtitels/APPARATEN niet).
static void _hv_redraw_verlicht_grid(int x0, int w, int y_top, int cols, int tile_w) {
    int grid_top = HV_VERLICHT_GRID_TOP(y_top, w);
    int totaal   = _hv_verlicht_totaal();
    for (int i = 0; i < totaal; i++) {
        int tx, ty; _hv_tegel_rect(x0, grid_top, i, cols, tile_w, &tx, &ty);
        if (ty + HV_TILE_H <= HV_START_Y || ty >= HV_LIST_BOT) continue;
        if (i < hv_lamp_cnt) _hv_lamp_teken(hv_lamp_nrs[i], tx, ty, tile_w, HV_TILE_H);
        else if (i < hv_lamp_cnt + hv_licht_paneel_cnt) _hv_paneel_teken(hv_licht_paneel_idx[i - hv_lamp_cnt], tx, ty, tile_w, HV_TILE_H);
        else _hv_overig_teken(tx, ty, tile_w, HV_TILE_H);
    }
}

// ─── VERLICHTING-kolom: ALGEMEEN (wit/rood + alles aan/uit) + lampgroepen ──
static int _hv_verlichting_teken(int x0, int w, int y_top, int cols, int tile_w) {
    if (y_top + HV_SECTIE_H > HV_START_Y && y_top < HV_LIST_BOT) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(x0, y_top + 4); tft.print("VERLICHTING - ALGEMEEN");   // geen "—": het font kent alleen ASCII
    }

    _hv_redraw_algemeen(x0, w, y_top);
    _hv_redraw_verlicht_grid(x0, w, y_top, cols, tile_w);

    int grid_top = HV_VERLICHT_GRID_TOP(y_top, w);
    int totaal   = _hv_verlicht_totaal();
    int rijen    = (totaal + cols - 1) / cols;
    return (grid_top - y_top) + rijen * (HV_TILE_H + HV_GAP);
}

// ─── APPARATEN-kolom: vast 3x3-raster van vierkante tegels ─────────────────
// Vast (geen scroll — HV_START_Y i.p.v. het gescrolde y0), begrensd tot
// HV_APP_MAX_ZICHTBAAR (9) tegels; de rest van hv_paneel_idx[] bestaat al in
// de data voor een latere paginering. Gedeeld door teken() en de tik-hittest
// zodat de vierkantgrootte/positie nooit uit de pas kan lopen.
// Onder het SLOTEN-vak (als er sloten zijn); zoveel rijen als nodig (max 3), zo groot als past.
static int _hv_app_rijen() { return constrain((hv_paneel_cnt + HV_APP_COLS - 1) / HV_APP_COLS, 1, HV_APP_ROWS); }
static void _hv_app_layout(int x0, int w, int* sq, int* grid_top) {
    (void)x0;
    *grid_top = HV_START_Y + _hv_vak_h() + HV_SECTIE_H;
    int beschikbaar_w = w - HV_APP_NAV_RESERVE;
    int sq_w = (beschikbaar_w - (HV_APP_COLS - 1) * HV_GAP) / HV_APP_COLS;
    int r = _hv_app_rijen();
    int beschikbaar_h = HV_LIST_BOT - *grid_top;
    int sq_h = (beschikbaar_h - (r - 1) * HV_GAP) / r;
    *sq = min(sq_w, sq_h);
}

static void _hv_app_tegel_rect(int x0, int grid_top, int sq, int i, int* tx, int* ty) {
    int col = i % HV_APP_COLS, row = i / HV_APP_COLS;
    *tx = x0 + col * (sq + HV_GAP);
    *ty = grid_top + row * (sq + HV_GAP);
}

static void _hv_apparaten_teken(int x0, int w) {
    int sq, grid_top;
    _hv_app_layout(x0, w, &sq, &grid_top);
    if (hv_paneel_cnt > 0) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(x0, grid_top - HV_SECTIE_H + 4); tft.print("APPARATEN");
    }
    int zichtbaar = min(hv_paneel_cnt, _hv_app_rijen() * HV_APP_COLS);
    for (int i = 0; i < zichtbaar; i++) {
        int tx, ty; _hv_app_tegel_rect(x0, grid_top, sq, i, &tx, &ty);
        _hv_paneel_teken(hv_paneel_idx[i], tx, ty, sq, sq);
    }
}

// Ook voor het voorbeeld in NAAM IN HUISPANEEL (screen_huisnaam.ino)
int  haven_terug_x() { return HV_BACK_X; }
void haven_terug_knop_teken(int y0) {
    ui_knop(HV_BACK_X, y0 + HV_BACK_Y, HV_BACK_W, HV_BACK_H, HV_BACK_LBL, C_SURFACE2, C_TEXT_DIM);
}

// Breed scherm: kolombreedtes links (verlichting) en midden (apparaten); rechts de slotkolom.
// Verlichting minstens 300 px (2 lamptegels naast elkaar) als dat past.
static void _hv_kolommen(int* col_l, int* right_x, int* col_r) {
    int vrij = TFT_W - UI_SB_W - 24 - _hv_kol_w();
    int l = vrij / 2;
    if (_hv_kol_w() && l < 300 && vrij - 300 >= 3 * 70) l = 300;
    *col_l = l; *right_x = 8 + l + HV_GAP; *col_r = vrij - l;
}
static int _hv_sb_x() { return TFT_W - UI_SB_W - _hv_kol_w(); }

#if SCREEN_SMALL
// ─── Staand (320×480 / 240×320): één kolom die als geheel scrolt ────────────
// VERLICHTING (algemeen-rij + lamptegels, 2 naast elkaar) en daaronder APPARATEN (3 naast elkaar, vierkant).
// Zelfde indeling in de webapp (webapp_scherm.js, schermHavenStaand).
#define HVS_X0  6
#define HVS_W   (TFT_W - UI_SB_W - 12)
// Lidfuncties i.p.v. vrije functies met _HvsLay in de signatuur: die laatste zet de Arduino-
// prototypegenerator bovenaan het sketch, vóór deze struct (brak WROOM/CYD sinds november).
struct _HvsLay {
    int l_top, grid_top, lamp_w, apps_lbl_y, app_grid_top, app_sq, hoogte;
    void maak(int y0) {
        l_top    = y0 + _hv_vak_h();   // SLOTEN-vak bovenaan
        grid_top = HV_VERLICHT_GRID_TOP(l_top, HVS_W);
        lamp_w   = (HVS_W - HV_GAP) / 2;
        int rijen  = (_hv_verlicht_totaal() + 1) / 2;
        int na     = grid_top + rijen * (HV_TILE_H + HV_GAP);
        apps_lbl_y   = na + 4;
        app_grid_top = apps_lbl_y + HV_SECTIE_H;
        app_sq       = (HVS_W - 2 * HV_GAP) / 3;
        int ra = (hv_paneel_cnt + 2) / 3;
        hoogte = (hv_paneel_cnt > 0 ? app_grid_top + ra * (app_sq + HV_GAP) : na) - y0;
    }
    void app_rect(int i, int* tx, int* ty) const {
        *tx = HVS_X0 + (i % 3) * (app_sq + HV_GAP);
        *ty = app_grid_top + (i / 3) * (app_sq + HV_GAP);
    }
};
#endif

// ─── Tegels bijwerken zonder alles te hertekenen (0.2.261231.1, wens Brendan) ─────────────────────────
// Elke 250 ms: per tegel een klein "standgetal"; alleen tegels waarvan dat veranderde worden opnieuw getekend
// (lamp aan/uit of kleur, apparaat aan/uit, WIT/ROOD-keuze). Zo hoeft een lampwissel van een andere computer
// (of de echo van je eigen tik via de master) niet meer het hele scherm incl. foto opnieuw te tekenen.
#define HV_ST_N 64
static uint8_t _hv_st_alg = 0, _hv_st_l[HV_ST_N], _hv_st_a[HV_ST_N];
static uint8_t _hv_st_paneel(int idx) {
    if (idx == HV_IDX_INST) return 1;
    const char* naam = _hv_naam(idx);
    byte s3 = (io_totaal() > 0 || idx >= HUISPANEEL_KNOP_MAX) ? io_apparaat_staat3(naam) : (dev_lokaal_huis[idx] ? 2 : 0);
    return (uint8_t)(1 | ((s3 & 3) << 1) | (interieur_kleur_rood ? 8 : 0));
}
static uint8_t _hv_st_verlicht(int i) {
    if (i < hv_lamp_cnt) { int nr = hv_lamp_nrs[i]; return (uint8_t)(1 | (io_lamp_effectief_aan(nr) ? 2 : 0) | (io_lamp_rood(nr) ? 4 : 0)); }
    if (i < hv_lamp_cnt + hv_licht_paneel_cnt) return _hv_st_paneel(hv_licht_paneel_idx[i - hv_lamp_cnt]);
    return (uint8_t)(1 | (io_hoofdverlichting_aan() ? 2 : 0) | (interieur_kleur_rood ? 4 : 0));
}
static uint8_t _hv_st_algemeen() { return (uint8_t)((interieur_overrule_kleur() + 2) | (interieur_kleur_rood ? 8 : 0)); }
static bool _hv_half(int y, int h) { return y < HV_START_Y || y + h > HV_LIST_BOT; }   // deels onder een balk
// tekenen = false: alleen de standen onthouden (na een volledige hertekening)
static void _hv_tegels_bijwerken(bool tekenen) {
#if SCREEN_SMALL
    const int x0 = HVS_X0, col_w = HVS_W, cols = 2;
    _HvsLay L; L.maak(HV_START_Y - hv_scroll_y);
    const int y_top = L.l_top, tw = L.lamp_w;
#else
    const int x0 = 8;
    int col_w, right_x, col_r; _hv_kolommen(&col_w, &right_x, &col_r);
    int cols, tw; _hv_layout(col_w, &cols, &tw);
    const int y_top = HV_START_Y - hv_scroll_y;
#endif
    bool balken = false;   // iets deels onder de status-/navigatiebalk getekend: die daarna opnieuw
    uint8_t a = _hv_st_algemeen();
    if (a != _hv_st_alg) {
        _hv_st_alg = a;
        if (tekenen) {
            int sq, row_y, bx[4]; _hv_alg_layout(x0, col_w, y_top, &sq, &row_y, bx);
            _hv_redraw_algemeen(x0, col_w, y_top);
            if (row_y + sq > HV_START_Y && row_y < HV_LIST_BOT && _hv_half(row_y, sq)) balken = true;
        }
    }
    int grid_top = HV_VERLICHT_GRID_TOP(y_top, col_w);
    int totaal = _hv_verlicht_totaal();
    for (int i = 0; i < totaal && i < HV_ST_N; i++) {
        uint8_t st = _hv_st_verlicht(i);
        if (st == _hv_st_l[i]) continue;
        _hv_st_l[i] = st;
        if (!tekenen) continue;
        int tx, ty; _hv_tegel_rect(x0, grid_top, i, cols, tw, &tx, &ty);
        if (ty + HV_TILE_H <= HV_START_Y || ty >= HV_LIST_BOT) continue;
        if (i < hv_lamp_cnt) _hv_lamp_teken(hv_lamp_nrs[i], tx, ty, tw, HV_TILE_H);
        else if (i < hv_lamp_cnt + hv_licht_paneel_cnt) _hv_paneel_teken(hv_licht_paneel_idx[i - hv_lamp_cnt], tx, ty, tw, HV_TILE_H);
        else _hv_overig_teken(tx, ty, tw, HV_TILE_H);
        if (_hv_half(ty, HV_TILE_H)) balken = true;
    }
#if SCREEN_SMALL
    for (int i = 0; i < hv_paneel_cnt && i < HV_ST_N; i++) {
        uint8_t st = _hv_st_paneel(hv_paneel_idx[i]);
        if (st == _hv_st_a[i]) continue;
        _hv_st_a[i] = st;
        if (!tekenen) continue;
        int tx, ty; L.app_rect(i, &tx, &ty);
        if (ty + L.app_sq <= HV_START_Y || ty >= HV_LIST_BOT) continue;
        _hv_paneel_teken(hv_paneel_idx[i], tx, ty, L.app_sq, L.app_sq);
        if (_hv_half(ty, L.app_sq)) balken = true;
    }
#else
    {
        int sq, gt; _hv_app_layout(right_x, col_r, &sq, &gt);
        int zichtbaar = min(hv_paneel_cnt, _hv_app_rijen() * HV_APP_COLS);
        for (int i = 0; i < zichtbaar && i < HV_ST_N; i++) {
            uint8_t st = _hv_st_paneel(hv_paneel_idx[i]);
            if (st == _hv_st_a[i]) continue;
            _hv_st_a[i] = st;
            if (!tekenen) continue;
            int tx, ty; _hv_app_tegel_rect(right_x, gt, sq, i, &tx, &ty);
            _hv_paneel_teken(hv_paneel_idx[i], tx, ty, sq, sq);
        }
    }
#endif
    if (balken) {   // de balken (zelfde volgorde als screen_haven_teken) over de half zichtbare tegels heen
        sb_teken_basis();
        huisnaam_teken(0, HV_SW_X);
        haven_terug_knop_teken(0);
        haven_wissel_teken();
        nav_bar_teken();
    }
}

void screen_haven_teken() {
    _hv_vak_x = -1;
    _hv_scan();
#if SCREEN_SMALL
    {
        haven_achtergrond_teken();
        int y0 = HV_START_Y - hv_scroll_y;
        _HvsLay L; L.maak(y0);
        hv_max_scroll = max(0, (HV_START_Y + L.hoogte + 8) - HV_LIST_BOT);
        if (hv_scroll_y > hv_max_scroll) { hv_scroll_y = hv_max_scroll; y0 = HV_START_Y - hv_scroll_y; L.maak(y0); }
        _hv_slotvak_teken(HVS_X0, y0, HVS_W);
        _hv_verlichting_teken(HVS_X0, HVS_W, L.l_top, 2, L.lamp_w);
        if (hv_paneel_cnt > 0) {
            if (L.apps_lbl_y + HV_SECTIE_H > HV_START_Y && L.apps_lbl_y < HV_LIST_BOT) {
                tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
                tft.setCursor(HVS_X0, L.apps_lbl_y + 4); tft.print("APPARATEN");
            }
            for (int i = 0; i < hv_paneel_cnt; i++) {
                int tx, ty; L.app_rect(i, &tx, &ty);
                if (ty + L.app_sq <= HV_START_Y || ty >= HV_LIST_BOT) continue;
                _hv_paneel_teken(hv_paneel_idx[i], tx, ty, L.app_sq, L.app_sq);
            }
        }
        ui_scrollbar(TFT_W - UI_SB_W, HV_START_Y, HV_LIST_BOT - HV_START_Y, hv_scroll_y, hv_max_scroll);
        // Balken als laatste: tegels die half buiten beeld vallen lopen er niet overheen
        sb_teken_basis();
        huisnaam_teken(0, HV_SW_X);
        haven_terug_knop_teken(0);
        haven_wissel_teken();
        nav_bar_teken();
        if (lamp_menu_open()) lamp_menu_teken();
        _hv_tegels_bijwerken(false);   // standen onthouden: vanaf nu alleen nog tegels die veranderen
        return;
    }
#endif

    int col_w, right_x, col_r;
    _hv_kolommen(&col_w, &right_x, &col_r);
    int cols_l, tw_l;
    _hv_layout(col_w, &cols_l, &tw_l);
    int y0 = HV_START_Y - hv_scroll_y;

    haven_achtergrond_teken();   // achtergrondfoto (incl. letterbox-fill) — tegels komen er overheen

    sb_teken_basis();               // geen titel meer: de scheepsnaam zegt genoeg (Brendan)
    huisnaam_teken(0, HV_SW_X);
    haven_terug_knop_teken(0);
    haven_wissel_teken();
    // "Scan nog bezig"-melding zit nu in het lichtere hoekje rechtsonder van
    // de achtergrondfoto zelf (haven_achtergrond.ino: _hab_hoek_teken()) —
    // geen los tekstlabel hier meer nodig. Paneel/tegels blijven gewoon
    // bedienbaar; alleen de foto verspringt straks nog één keer.

    int h_links  = _hv_verlichting_teken(8, col_w, y0, cols_l, tw_l);
    // APPARATEN is vast (geen scroll, geen bijdrage aan hv_max_scroll) — zie
    // _hv_apparaten_teken()/_hv_app_layout(). Alleen VERLICHTING scrolt nog.
    _hv_apparaten_teken(right_x, col_r);
    _hv_slotvak_teken(0, 0, 0);   // slotkolom rechts

    hv_max_scroll = max(0, (HV_START_Y + h_links) - HV_LIST_BOT);
    hv_scroll_y   = constrain(hv_scroll_y, 0, hv_max_scroll);
    ui_scrollbar(_hv_sb_x(), HV_START_Y, HV_LIST_BOT - HV_START_Y, hv_scroll_y, hv_max_scroll);

    nav_bar_teken();
    if (lamp_menu_open()) lamp_menu_teken();   // blijft open bij een volledige hertekening
    _hv_tegels_bijwerken(false);   // standen onthouden: vanaf nu alleen nog tegels die veranderen
}

// Test of (x,y) een tegel in een sectie-grid raakt die bij (x0,y_top) begint;
// geeft de tegel-index (0-based binnen die sectie) of -1.
static int _hv_grid_hit(int x, int y, int x0, int y_top, int aantal, int cols, int tile_w) {
    if (y < y_top || x < x0) return -1;
    int row  = (y - y_top) / (HV_TILE_H + HV_GAP);
    int rely = (y - y_top) % (HV_TILE_H + HV_GAP);
    if (rely >= HV_TILE_H) return -1;
    int col = (x - x0) / (tile_w + HV_GAP);
    int relx = (x - x0) % (tile_w + HV_GAP);
    if (relx >= tile_w || col >= cols) return -1;
    int i = row * cols + col;
    return (i >= 0 && i < aantal) ? i : -1;
}

void screen_haven_run(int x, int y, bool aanraking) {
    if (lamp_menu_open()) {   // kleurmenu van een lampgroep heeft voorrang (en niets eroverheen tekenen)
        if (aanraking && lamp_menu_run(x, y)) scherm_bouwen = true;
        return;
    }
    if (slot_pin_wacht) return;   // pincodescherm van een slot (hardware.ino stuurt de tikken daarheen)
    if (_hv_pin_wacht && pin_overlay_actief) {   // pincode voor KAMER INSTELLEN
        if (aanraking && pin_overlay_run(x, y)) {
            _hv_pin_wacht = false;
            if (config_ontgrendeld) actief_scherm = SCREEN_KAMERPANEEL;
            scherm_bouwen = true;
        }
        return;
    }
    if (!aanraking) {
        haven_achtergrond_tick();
        {   // 0.2.261231.1: alleen de tegels die veranderd zijn opnieuw (lampen, apparaten, WIT/ROOD)
            static unsigned long st_ms = 0;
            if (millis() - st_ms >= 250 && !lamp_menu_open() && !pin_overlay_actief && !sb_paneel_open && !_hv_pin_wacht) {
                st_ms = millis();
                _hv_tegels_bijwerken(true);
            }
        }
        // SLOTEN-vak bijwerken als een slot open/dicht ging (hier, andere computer, webapp) of de toegang wijzigde
        static unsigned long vak_ms = 0;
        if (_hv_vak_x >= 0 && millis() - vak_ms >= 250 && !lamp_menu_open() && !pin_overlay_actief && !sb_paneel_open) {
            vak_ms = millis();
            if (_hv_vak_som_nu() != _hv_vak_som) {
                uint8_t oud[HV_SL_N]; int on = hv_sl_cnt; memcpy(oud, hv_sl_it, sizeof(oud));
                _hv_sl_scan();
                if (on != hv_sl_cnt || memcmp(oud, hv_sl_it, on)) scherm_bouwen = true;   // andere knoppen
                else if (_hv_vak_zichtbaar()) _hv_sl_tegels();
                else _hv_vak_som = _hv_vak_som_nu();   // (deels) buiten beeld: komt bij de volgende hertekening goed
            }
        }
        return;
    }

    // Swipe scrollen (vóór klik-detectie)
    if (hv_max_scroll > 0 && abs(hw_touch_drag_dy) >= 25) {
        hv_scroll_y = constrain(hv_scroll_y - hw_touch_drag_dy, 0, hv_max_scroll);
        screen_haven_teken();
        return;
    }
    // Scrollbar pijlen (rechts)
    if (x >= _hv_sb_x() && x < _hv_sb_x() + UI_SB_W && y < HV_LIST_BOT) {
        int dir = ui_scrollbar_klik(x, y, _hv_sb_x(), HV_START_Y, HV_LIST_BOT - HV_START_Y);
        if (dir == -1 && hv_scroll_y > 0) {
            hv_scroll_y = max(0, hv_scroll_y - 30);
            screen_haven_teken();
        } else if (dir == 1 && hv_scroll_y < hv_max_scroll) {
            hv_scroll_y = min(hv_max_scroll, hv_scroll_y + 30);
            screen_haven_teken();
        }
        return;
    }

    // Wisselknop KAMER | HUIS
    if (y < SB_H && x >= HV_SW_X - 4 && x < HV_SW_X + HV_SW_W + 4) {
        bool kamer = x < HV_SW_X + HV_SW_SEG;
        if (kamer != kamer_modus) { kamer_modus_zet(kamer); hv_scroll_y = 0; screen_haven_teken(); }
        return;
    }
    // Terugknopje in de statusbalk
    if (y < SB_H && x >= HV_BACK_X && x < HV_BACK_X + HV_BACK_W + HV_BACK_GAP) {
        actief_scherm = SCREEN_MAIN;
        scherm_bouwen = true;
        return;
    }

    if (y < HV_START_Y || y >= HV_LIST_BOT) return;

#if SCREEN_SMALL
    const int x0 = HVS_X0, col_w = HVS_W, cols_l = 2, tw_l = (HVS_W - HV_GAP) / 2;
#else
    const int x0 = 8;
    int col_w, right_x, col_r;
    _hv_kolommen(&col_w, &right_x, &col_r);
    int cols_l, tw_l;
    _hv_layout(col_w, &cols_l, &tw_l);
#endif

    if (_hv_slotvak_tik(x, y)) return;   // SLOTEN-vak

    int y0 = HV_START_Y - hv_scroll_y;
#if SCREEN_SMALL
    const int yv = y0;          // begin van de kolom (APPARATEN-indeling)
    y0 += _hv_vak_h();          // VERLICHTING staat onder het SLOTEN-vak
#endif

    // ── VERLICHTING: ALGEMEEN-rij (WIT, ROOD, ALLES AAN, ALLES UIT) ──
    // Gerichte hertekening i.p.v. screen_haven_teken(): de achtergrondfoto
    // (JPEG-decode) is duur en hoeft bij een tik niet opnieuw — de fototegels
    // vragen hun pixels rechtstreeks op uit de al gedecodeerde foto (zie
    // haven_achtergrond_pixel()), dus alleen wat daadwerkelijk kan zijn
    // veranderd wordt opnieuw getekend.
    int sq, row_y, bx[4];
    _hv_alg_layout(x0, col_w, y0, &sq, &row_y, bx);
    if (y >= row_y && y < row_y + sq) {
        if (x >= bx[0] && x < bx[0] + sq) {
            // Blijft altijd INTERIEUR_AUTO (zie interieur_kleur_overrulen) — het
            // vaardashboard toont dus nooit "WIT"/"ROOD" door een HAVEN-tik, enkel
            // een tijdelijke kleuroverrule die vervalt zodra vaar_modus wijzigt.
            interieur_kleur_overrulen(false);
            io_verlichting_update(); net_app_staat_sturen(); state_save();
            // Kleurmodus beïnvloedt ook de tint van elke "aan" lamptegel — dus
            // ALGEMEEN + het hele lampgrid opnieuw, niet alleen deze knop.
            _hv_redraw_algemeen(x0, col_w, y0);
            _hv_redraw_verlicht_grid(x0, col_w, y0, cols_l, tw_l);
            return;
        }
        if (x >= bx[1] && x < bx[1] + sq) {
            interieur_kleur_overrulen(true);
            io_verlichting_update(); net_app_staat_sturen(); state_save();
            _hv_redraw_algemeen(x0, col_w, y0);
            _hv_redraw_verlicht_grid(x0, col_w, y0, cols_l, tw_l);
            return;
        }
        if (x >= bx[2] && x < bx[2] + sq) {
            _hv_alles_aan();
            _hv_redraw_verlicht_grid(x0, col_w, y0, cols_l, tw_l);
            return;
        }
        if (x >= bx[3] && x < bx[3] + sq) {
            _hv_alles_uit();
            _hv_redraw_verlicht_grid(x0, col_w, y0, cols_l, tw_l);
            return;
        }
    }

    // ── VERLICHTING: lampgroep-tegels + 'dek'-achtige lichten + OVERIGE LAMPEN ──
    int verlicht_grid_top = HV_VERLICHT_GRID_TOP(y0, col_w);
    int vi = _hv_grid_hit(x, y, x0, verlicht_grid_top, _hv_verlicht_totaal(), cols_l, tw_l);
    if (vi >= 0) {
        int tx, ty; _hv_tegel_rect(x0, verlicht_grid_top, vi, cols_l, tw_l, &tx, &ty);
        if (vi < hv_lamp_cnt) {
            // Pas bij loslaten schakelen: lang indrukken opent het kleurmenu voor alleen deze groep
            _hv_tik_nr = hv_lamp_nrs[vi]; _hv_tik_x = tx; _hv_tik_y = ty; _hv_tik_w = tw_l;
            lamp_tik_uitstellen(hv_lamp_nrs[vi], _hv_na_lamp_tik);
        } else if (vi < hv_lamp_cnt + hv_licht_paneel_cnt) {
            int pidx = hv_licht_paneel_idx[vi - hv_lamp_cnt];
            _hv_paneel_toggle(pidx);
            _hv_paneel_teken(pidx, tx, ty, tw_l, HV_TILE_H);
        } else {
            io_hoofdverlichting_toggle();
            io_verlichting_update(); net_app_staat_sturen(); state_save();
            _hv_overig_teken(tx, ty, tw_l, HV_TILE_H);
        }
        return;
    }

#if SCREEN_SMALL
    // ── APPARATEN (staand: scrollt mee, 3 naast elkaar) ──
    {
        _HvsLay L; L.maak(yv);
        for (int i = 0; i < hv_paneel_cnt; i++) {
            int tx, ty; L.app_rect(i, &tx, &ty);
            if (x >= tx && x < tx + L.app_sq && y >= ty && y < ty + L.app_sq) {
                int pidx = hv_paneel_idx[i];
                _hv_paneel_toggle(pidx);
                _hv_paneel_teken(pidx, tx, ty, L.app_sq, L.app_sq);
                return;
            }
        }
    }
#else
    // ── APPARATEN (vast 3x3-raster, geen scroll-offset in de y-berekening) ──
    int app_sq, app_grid_top;
    _hv_app_layout(right_x, col_r, &app_sq, &app_grid_top);
    int app_zichtbaar = min(hv_paneel_cnt, _hv_app_rijen() * HV_APP_COLS);
    if (y >= app_grid_top && x >= right_x) {
        int row  = (y - app_grid_top) / (app_sq + HV_GAP);
        int rely = (y - app_grid_top) % (app_sq + HV_GAP);
        int col  = (x - right_x) / (app_sq + HV_GAP);
        int relx = (x - right_x) % (app_sq + HV_GAP);
        if (rely < app_sq && relx < app_sq && col < HV_APP_COLS) {
            int ai = row * HV_APP_COLS + col;
            if (ai >= 0 && ai < app_zichtbaar) {
                int tx, ty; _hv_app_tegel_rect(right_x, app_grid_top, app_sq, ai, &tx, &ty);
                int pidx = hv_paneel_idx[ai];
                _hv_paneel_toggle(pidx);
                _hv_paneel_teken(pidx, tx, ty, app_sq, app_sq);
                return;
            }
        }
    }
#endif
}
