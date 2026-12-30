#include "io_deel.h"   // netwerksymbool + gedeelde meldingen in de statusbalk
#include "nav_bar.h"
#include "post.h"
#include "screen_info.h"
#include "app_manager.h"
#include "haven_achtergrond.h"  // haven_achtergrond_pixel_klem/haven_kleur_meng — getinte HAVEN-achtergrond
#include "wifi.h"               // wifi_hotspot_actief() — statusbalk-icoon
#include "ota.h"                // ota_nieuwer_beschikbaar/ota_versie_github — update-icoon
#include "screen_main.h"        // teken_icoon (vaarmodus), I_*
#include "io.h"                 // motor/walstroom/dagfase
#include "slot.h"               // hangslot in de statusbalk
#include "kamerpaneel.h"        // sloten van de eigen kamer in het uitklappaneel
#include "screen_slot.h"        // slotknop: tik = wissel, lang = overzicht
#include <math.h>

// ─── Getinte achtergrond i.p.v. vlakke kleur op het HAVEN-dashboard ─────────
// Elders (elk ander scherm) is dit exact een gewone fillRect — nul gedrags-
// verandering. Alleen op SCREEN_HAVEN wordt de achtergrondfoto (die daar toch
// al gedecodeerd/gecachet is, zie haven_achtergrond.ino) doorgetrokken achter
// header/navigatiebalk, geblend richting `kleur` met `sterkte` (0-255, hoger =
// dominanter de themakleur/minder foto zichtbaar) — zo blijft de foto zichtbaar
// maar duidelijk "van het thema", en kan een geselecteerde knop met een hogere
// sterkte richting de accentkleur juist wél opvallend afsteken.
static uint16_t* nb_bar_buf     = nullptr;
static size_t    nb_bar_buf_cap = 0;
static bool _nb_buf_klaar(size_t nodig) {
    if (nb_bar_buf && nb_bar_buf_cap >= nodig) return true;
    free(nb_bar_buf);
    nb_bar_buf = (uint16_t*)malloc(nodig * sizeof(uint16_t));
    nb_bar_buf_cap = nb_bar_buf ? nodig : 0;
    return nb_bar_buf != nullptr;
}
static void _nb_fill_getint(int x, int y, int w, int h, uint16_t doel, uint8_t sterkte) {
    size_t nodig = (size_t)w * (size_t)h;
    if (!_nb_buf_klaar(nodig)) { tft.fillRect(x, y, w, h, doel); return; }  // heap-tekort: nette terugval
    uint8_t r5 = (doel >> 11) & 0x1F, g6 = (doel >> 5) & 0x3F, b5 = doel & 0x1F;
    for (int ry = 0; ry < h; ry++) {
        int sy = y + ry;
        for (int rx = 0; rx < w; rx++) {
            uint16_t foto = haven_achtergrond_pixel_klem(x + rx, sy);
            nb_bar_buf[ry * w + rx] = haven_kleur_meng(foto, r5, g6, b5, sterkte);
        }
    }
    tft.draw16bitRGBBitmap(x, y, nb_bar_buf, w, h);
}
// Sterktes: mild voor gewone achtergrond (foto blijft dominant, net genoeg
// getint om "van het thema" te ogen), fors hoger voor een geselecteerde/actieve
// knop (moet als een herkenbaar effen accentvlak afsteken tegen de foto).
// Brendan vond de eerste versie (70/175) nauwelijks leesbaar tegen de foto —
// fors opgehoogd zodat de themakleur duidelijk domineert, met nog net genoeg
// foto zichtbaar om "erdoorheen" te ogen i.p.v. een vlakke kleur.
#define NB_TINT_NORMAAL 165
#define NB_TINT_ACTIEF  215

// Gewone achtergrond: elders (niet-HAVEN) exact een vlakke fillRect met
// `kleur` — nul gedragsverandering; op HAVEN wordt de foto geblend richting
// diezelfde `kleur`.
static void nb_fill(int x, int y, int w, int h, uint16_t kleur, uint8_t sterkte = NB_TINT_NORMAAL) {
    if (actief_scherm != SCREEN_HAVEN || w <= 0 || h <= 0) { tft.fillRect(x, y, w, h, kleur); return; }
    _nb_fill_getint(x, y, w, h, kleur, sterkte);
}

// Achtergrond van een geselecteerde/actieve knop: elders (niet-HAVEN) exact de
// bestaande vlakke `kleur_normaal` (bv. C_SURFACE2) — nul gedragsverandering
// op alle andere schermen; op HAVEN wordt i.p.v. daarvan fors richting C_CYAN
// (de themakleur) geblend, zodat de selectie ook tegen een drukke foto opvalt.
static void nb_fill_actief(int x, int y, int w, int h, uint16_t kleur_normaal) {
    if (actief_scherm != SCREEN_HAVEN || w <= 0 || h <= 0) { tft.fillRect(x, y, w, h, kleur_normaal); return; }
    _nb_fill_getint(x, y, w, h, C_CYAN, NB_TINT_ACTIEF);
}

// ─── Navigatiebalk midden-items ───────────────────────────────────────────────
NavMiddenItem nav_midden[NAV_MIDDEN_MAX];
int           nav_midden_cnt    = 0;
int           nav_midden_scroll = 0;

void nav_midden_bouwen() {
    nav_midden_cnt = 0;

    auto _voeg = [](const char* lbl, int scherm, int app_idx = -1) {
        if (nav_midden_cnt >= NAV_MIDDEN_MAX) return;
        strncpy(nav_midden[nav_midden_cnt].label, lbl, 19);
        nav_midden[nav_midden_cnt].label[19] = '\0';
        nav_midden[nav_midden_cnt].scherm    = scherm;
        nav_midden[nav_midden_cnt].app_idx   = app_idx;
        nav_midden_cnt++;
    };

#if SCREEN_SMALL
    // Systeem-schermen links van de apps (in horizontale volgorde)
  #if TFT_W == 240
    _voeg("IO",      SCREEN_IO);
    _voeg("METEO",   SCREEN_METEO);
   #if BKOS_VICTRON
    _voeg("VICTRON", SCREEN_VICTRON);
   #endif
  #else
    _voeg("METEO",   SCREEN_METEO);
   #if BKOS_VICTRON
    _voeg("VICTRON", SCREEN_VICTRON);
   #endif
  #endif
#else
    // Landscape 800px: geen vaste systeem-schermen in het scrollbare midden
    // (BRUG/BERICHTEN/PANEEL/SCHERM staan nu in CONFIG)
#endif

    // Bericht aan eigenaar — gebruikersfunctie, dus in de balk (niet in CONFIG)
    _voeg("BERICHT", SCREEN_BERICHT);

    // Geïnstalleerde apps met in_balk == true
    for (int i = 0; i < apps_cnt; i++) {
        if (apps[i].actief && apps[i].in_balk)
            _voeg(apps[i].naam, SCREEN_LUA_APP, i);
    }

#if SCREEN_SMALL
    // Systeem-schermen rechts van de apps (in horizontale volgorde)
  #if TFT_W == 240
    _voeg("NETWERK", SCREEN_NETWERK);
    _voeg("APPS",    SCREEN_APPS);
#if BKOS_LOGBOEK
    _voeg("LOGBOEK", SCREEN_LOGBOEK);   // tussen APPS en CONFIG (0.2.261230.1)
#endif
    _voeg("CONFIG",  SCREEN_CONFIG);
  #else
    _voeg("NETWERK", SCREEN_NETWERK);
    _voeg("APPS",    SCREEN_APPS);
#if BKOS_LOGBOEK
    _voeg("LOGBOEK", SCREEN_LOGBOEK);   // direct links van de vaste CONFIG-knop (0.2.261230.1)
#endif
  #endif
#endif

    // Scroll terugzetten als buiten bereik
#if SCREEN_SMALL
    int max_scroll = nav_midden_cnt - PNB_MAX_V;
#else
    int max_scroll = nav_midden_cnt - NB_MAX_V;
#endif
    if (nav_midden_scroll > max_scroll) nav_midden_scroll = max(0, max_scroll);
}

// ─── Schaalbare statusbalk-iconen ──────────────────────────────────────────────
// Zelfde techniek als _hv_app_ic_o() in screen_haven.ino: elke functie neemt
// nu (x, cy, s) i.p.v. een vast x/SB_ICON_CY, zodat 'm zowel op de normale
// kleine strook (s=1.0, pixel-identiek aan voorheen) als vergroot in het
// uitklap-paneel (s>1) getekend kan worden zonder duplicatie.
static int _sb_ic_o(int v, float s) { return (int)(v * s + (v >= 0 ? 0.5f : -0.5f)); }

// y = onderkant van de balkjes (bar-groep is bottom-aligned zoals een gewoon
// signaalicoon); cy + halve hoogte van de langste balk legt het verticale
// MIDDEN van de hele icoongroep op cy, gelijk aan de andere iconen.
static void _wifi_icon(int x, int cy, float s) {
    int y = cy + _sb_ic_o(9, s);
    int staat;
    if (wifi_verbonden) {
        staat = 2;
    } else if (meteo_laatste_update > 0 &&
               (unsigned long)(millis() - meteo_laatste_update) < 1800000UL) {
        staat = 1;
    } else {
        staat = 0;
    }
    int bw = max(1, _sb_ic_o(4, s)), bg = max(1, _sb_ic_o(2, s));
    const int bh0[] = {6, 10, 14, 18};
    uint16_t kleur = (staat == 2) ? C_GREEN : (staat == 1) ? C_AMBER : RGB565(80, 90, 100);
    uint16_t dimkl = RGB565(38, 48, 60);
    for (int b = 0; b < 4; b++) {
        bool lit = (staat == 2) || (staat == 1 && b < 2);
        int bh = _sb_ic_o(bh0[b], s);
        tft.fillRect(x + b * (bw + bg), y - bh, bw, bh, lit ? kleur : dimkl);
    }
    if (staat == 0) {
        int ccx = x + _sb_ic_o(11, s), ccy = y - _sb_ic_o(10, s);
        int o3 = _sb_ic_o(3, s), o4 = _sb_ic_o(4, s), o5 = _sb_ic_o(5, s);
        tft.drawLine(ccx - o4, ccy - o4, ccx + o4, ccy + o4, C_RED_BRIGHT);
        tft.drawLine(ccx + o4, ccy - o4, ccx - o4, ccy + o4, C_RED_BRIGHT);
        tft.drawLine(ccx - o3, ccy - o4, ccx + o5, ccy + o4, C_RED_BRIGHT);
        tft.drawLine(ccx + o5, ccy - o4, ccx - o3, ccy + o4, C_RED_BRIGHT);
    }
}

// Hotspot-icoon — "broadcast"-stippenbogen, groen zodra de telefoon-hotspot
// (wifi.ino) actief is, anders gedimd.
static void _hotspot_icon(int x, int cy, float s) {
    uint16_t c = wifi_hotspot_actief() ? C_GREEN : RGB565(55, 70, 90);
    int cx = x + _sb_ic_o(7, s);
    tft.fillCircle(cx, cy, _sb_ic_o(2, s), c);
    tft.drawCircle(cx, cy, _sb_ic_o(5, s), c);
    tft.drawCircle(cx, cy, _sb_ic_o(8, s), c);
}

// Netwerk aan boord (master/slaves): drie verbonden knooppunten. Groen = in orde,
// oranje = haperend, rood = verbroken (zie net_gezondheid() in io_deel.ino).
static void _net_icon(int x, int cy, float s, uint16_t c) {
    int r  = max(2, _sb_ic_o(3, s));
    int x1 = x + _sb_ic_o(3, s),  y1 = cy + _sb_ic_o(5, s);
    int x2 = x + _sb_ic_o(15, s), y2 = cy + _sb_ic_o(5, s);
    int x3 = x + _sb_ic_o(9, s),  y3 = cy - _sb_ic_o(6, s);
    tft.drawLine(x1, y1, x2, y2, c); tft.drawLine(x1, y1, x3, y3, c); tft.drawLine(x2, y2, x3, y3, c);
    tft.fillCircle(x1, y1, r, c); tft.fillCircle(x2, y2, r, c); tft.fillCircle(x3, y3, r, c);
}
static uint16_t _net_kleur(int g) { return g >= 3 ? C_RED_BRIGHT : (g == 2 ? C_AMBER : C_GREEN); }

// Waarschuwing-icoon — nu alleen getekend als er echt iets actief is (zie
// sb_teken_basis()), dus geen vaste gedimde kleur meer: kleur komt van de
// aanroeper.
static void _alert_icon(int x, int cy, float s, uint16_t c) {
    int cx = x + _sb_ic_o(7, s);
    int o8 = _sb_ic_o(8, s), o7 = _sb_ic_o(7, s), o5 = _sb_ic_o(5, s),
        o15 = _sb_ic_o(15, s), o3 = _sb_ic_o(3, s), o6 = _sb_ic_o(6, s),
        o4 = _sb_ic_o(4, s), o2 = max(1, _sb_ic_o(2, s));
    tft.drawLine(cx, cy - o8, cx - o7, cy + o5, c);
    tft.drawLine(cx, cy - o8, cx + o7, cy + o5, c);
    tft.drawFastHLine(cx - o7, cy + o5, o15, c);
    tft.drawFastVLine(cx, cy - o3, o6, c);
    tft.fillRect(cx, cy + o4, o2, o2, c);
}

// Update-beschikbaar-icoon — pijl OMHOOG (was naar beneden in een bakje; een
// update is een verbetering, geen download, dus de pijl moet omhoog wijzen).
static void _update_icon(int x, int cy, float s, uint16_t c) {
    int cx = x + _sb_ic_o(7, s);
    int o2 = max(1, _sb_ic_o(2, s)), o5 = _sb_ic_o(5, s),
        o7 = _sb_ic_o(7, s), o8 = _sb_ic_o(8, s);
    tft.fillTriangle(cx - o5, cy - o2, cx + o5, cy - o2, cx, cy - o8, c);       // pijlpunt omhoog
    tft.fillRect(cx - max(1, o2 / 2), cy - o2, max(1, o2), o7 + o2, c);         // stam naar beneden
}

// Belletje — ongelezen post van de ontwikkelaar (post.h). Koepel + rand + klepel.
static void _bel_icon(int x, int cy, float s, uint16_t c) {
    int cx = x + _sb_ic_o(7, s);
    int o2 = max(1, _sb_ic_o(2, s)), o4 = _sb_ic_o(4, s), o5 = _sb_ic_o(5, s),
        o6 = _sb_ic_o(6, s), o7 = _sb_ic_o(7, s);
    tft.fillCircle(cx, cy - o2, o5, c);                              // koepel
    tft.fillRect(cx - o5, cy - o2, 2 * o5 + 1, o5 + o2, c);          // romp
    tft.fillRect(cx - o7, cy + o4 - o2 / 2, 2 * o7 + 1, o2, c);      // onderrand
    tft.fillCircle(cx, cy + o6 + o2 / 2, o2, c);                     // klepel
    tft.fillRect(cx, cy - o2 - o5 - o2, 1, o2, c);                   // knopje bovenop
}

// ─── Waarschuwing-infrastructuur (nog door niets aangeroepen) ─────────────────
bool sb_waarschuwing_actief = false;
char sb_waarschuwing_tekst[SB_WAARSCHUWING_LEN] = "";

void sb_waarschuwing_zet(const char* tekst) {
    strncpy(sb_waarschuwing_tekst, tekst, SB_WAARSCHUWING_LEN - 1);
    sb_waarschuwing_tekst[SB_WAARSCHUWING_LEN - 1] = '\0';
    sb_waarschuwing_actief = true;
}
void sb_waarschuwing_wis() {
    sb_waarschuwing_actief   = false;
    sb_waarschuwing_tekst[0] = '\0';
}

// ─── Status bar ───────────────────────────────────────────────────────────────
int  sb_iconen_eind_x = SB_HOTSPOT_X + SB_HOTSPOT_W;   // bijgewerkt door sb_teken_basis()
int  sb_slot_x = -1;

// ─── Hangslot (0.2.261229.2) ─────────────────────────────────────────────────
static void _dikke_lijn(int x0, int y0, int x1, int y1, int d, uint16_t k) {
    for (int i = 0; i < d; i++) { tft.drawLine(x0 + i, y0, x1 + i, y1, k); }
}
void slot_icoon(int x, int cy, bool dicht, uint16_t k, int s) {
    if (s < 1) s = 1;
    int bw = 16 * s, bh = 10 * s, by = cy - 2 * s;          // body
    int d  = 2 * s;                                          // beugeldikte
    int lx = x + 3 * s, rx = x + bw - 3 * s - d;             // poten van de beugel
    int top = by - 7 * s;
    int lift = dicht ? 0 : 4 * s;                            // open: beugel omhoog, rechterpoot los
    int t = top - lift;
    _dikke_lijn(lx, t + 2 * s, lx, by - 1, d, k);                           // linkerpoot (altijd in de body)
    _dikke_lijn(lx, t + 2 * s, lx + 2 * s, t, d, k);                        // bocht links
    tft.fillRect(lx + 2 * s, t, (rx - lx) - 4 * s + d, d, k);               // bovenkant
    _dikke_lijn(rx - 2 * s, t, rx, t + 2 * s, d, k);                        // bocht rechts
    _dikke_lijn(rx, t + 2 * s, rx, dicht ? by - 1 : t + 4 * s, d, k);       // rechterpoot
    tft.fillRoundRect(x, by, bw, bh, 2 * s, k);
    tft.fillRect(x + bw / 2 - s, by + 3 * s, 2 * s, 4 * s, C_BLACK);         // sleutelgat
}
uint16_t slot_staat_kleur(int staat, bool w) {
    if (w) return C_SLOT_LETOP;
    return staat == 3 ? C_SLOT_DICHT : (staat == 2 ? C_SLOT_DEELS : (staat == 1 ? C_SLOT_OPEN : C_TEXT_DIM));
}
uint16_t slot_icoon_kleur() { return slot_staat_kleur(slot_staat_alle(), slot_ergens_waarschuwing()); }
bool sb_paneel_open   = false;

// ─── Motor, walstroom, vaarmodus en dagfase (0.2.261129.19) ────────────────
static void _wal_icon(int x, int cy, uint16_t k) {   // stekker: twee pennen, behuizing, snoer
    tft.fillRect(x + 3, cy - 8, 2, 4, k);
    tft.fillRect(x + 9, cy - 8, 2, 4, k);
    tft.fillRoundRect(x + 1, cy - 4, 12, 7, 2, k);
    tft.fillRect(x + 6, cy + 3, 2, 3, k);
    tft.drawLine(x + 7, cy + 6, x + 12, cy + 8, k);
    tft.drawLine(x + 12, cy + 8, x + 15, cy + 8, k);
}
static void _dagfase_icon(int cx, int cy, int fase) {
    if (fase == 0) {          // zon
        teken_icoon(I_LICHT_AAN, cx, cy, RGB565(255, 210, 40));
    } else if (fase == 1) {   // schemer: halve zon op de horizon
        uint16_t k = RGB565(255, 140, 40);
        tft.fillCircle(cx, cy + 3, 5, k);
        tft.fillRect(cx - 6, cy + 4, 13, 6, C_BLACK);
        tft.drawFastHLine(cx - 9, cy + 4, 19, k);
        tft.drawLine(cx, cy - 7, cx, cy - 4, k);
        tft.drawLine(cx - 7, cy - 3, cx - 5, cy - 1, k);
        tft.drawLine(cx + 7, cy - 3, cx + 5, cy - 1, k);
    } else {                  // nacht: maansikkel
        tft.fillCircle(cx, cy, 7, RGB565(200, 215, 255));
        tft.fillCircle(cx + 4, cy - 3, 6, C_BLACK);
    }
}
static void _sb_status_teken() {
#if !SCREEN_SMALL
    int x0 = SB_KLOK_ZWART_X;
    static const int MI[4] = {I_HAVEN, I_ZEILEN, I_MOTOR, I_ANKER};
    static const uint16_t MK[4] = {C_HAVEN, C_ZEILEN, C_MOTOR, C_ANKER};
    int m = vaar_modus <= 3 ? vaar_modus : 0;
    teken_icoon(MI[m], x0 + 14, SB_ICON_CY, MK[m]);
    _dagfase_icon(x0 + 38, SB_ICON_CY, licht_dagfase());
#endif
}
uint32_t sb_status_som() {
    return (slot_status_som() << 12) | (uint32_t)vaar_modus | ((uint32_t)licht_dagfase() << 4) |
           (io_motor_draait_ergens() ? 0x100 : 0) | (io_walstroom_ergens() ? 0x200 : 0);
}
// 0.2.261231.1: wat de INDELING van de statusbalk verandert (welke iconen er staan; de titel/scheepsnaam schuift
// dan op) of andere schermdelen raakt (vaarmodusknoppen). Alleen dan is een volledige hertekening nodig; voor de
// rest (kleur van wifi/net/slot, dagfase, klok) volstaat sb_ververs().
uint32_t sb_vorm_som() {
#if SCREEN_SMALL
    return (uint32_t)vaar_modus;   // de kleine statusbalk heeft alleen het wifi-stipje en de klok
#else
    return (uint32_t)vaar_modus | (net_gezondheid(nullptr, 0) > 0 ? 0x10 : 0) | (io_motor_draait_ergens() ? 0x20 : 0) |
           (io_walstroom_ergens() ? 0x40 : 0) | ((post_ongelezen_aantal() > 0 || io_deel_ergens_post()) ? 0x80 : 0) |
           (ota_nieuwer_beschikbaar ? 0x100 : 0) | ((sb_waarschuwing_actief || io_deel_ergens_alert()) ? 0x200 : 0) |
           (slot_staat_alle() > 0 ? 0x400 : 0) | (sb_paneel_open ? 0x800 : 0);
#endif
}

bool sb_basis_geldig = false;          // de laatste volledige hertekening tekende de gewone statusbalk (sb_teken_basis)
volatile bool sb_ververs_nodig = false;   // achtergrondlus → GUI-taak: iconen/klok opnieuw (zie hardware.ino)
static char _sb_klok_getekend[8] = "";

#if !SCREEN_SMALL
// Iconenstrook links (zelfde volgorde als altijd); x begint bij SB_ICON_X0, eindigt in sb_iconen_eind_x.
static void _sb_iconen_teken() {
    _wifi_icon(SB_ICON_X0, SB_ICON_CY, 1.0f);
    _hotspot_icon(SB_HOTSPOT_X, SB_ICON_CY, 1.0f);
    int x = SB_HOTSPOT_X + SB_HOTSPOT_W;
    int ng = net_gezondheid(nullptr, 0);
    if (ng > 0) {   // alleen zolang er een netwerk aan boord is ingericht
        x += SB_ICON_GAP;
        _net_icon(x, SB_ICON_CY, 1.0f, _net_kleur(ng));
        x += SB_NET_W;
    }
    if (io_motor_draait_ergens()) {
        x += SB_ICON_GAP;
        teken_icoon(I_MOTOR, x + 6, SB_ICON_CY, C_MOTOR);
        x += SB_MOTOR_W;
    }
    if (io_walstroom_ergens()) {
        x += SB_ICON_GAP;
        _wal_icon(x, SB_ICON_CY, RGB565(255, 205, 40));
        x += SB_WAL_W;
    }
    if (post_ongelezen_aantal() > 0 || io_deel_ergens_post()) {
        x += SB_ICON_GAP;
        _bel_icon(x, SB_ICON_CY, 1.0f, C_AMBER);
        x += SB_BEL_W;
    }
    if (ota_nieuwer_beschikbaar) {
        x += SB_ICON_GAP;
        _update_icon(x, SB_ICON_CY, 1.0f, C_AMBER);
        x += SB_UPDATE_W;
    }
    if (sb_waarschuwing_actief || io_deel_ergens_alert()) {
        x += SB_ICON_GAP;
        _alert_icon(x, SB_ICON_CY, 1.0f, C_RED_BRIGHT);
        x += SB_ALERT_W;
    }
    {   // sloten: hangslot (alleen als er een **SLOT-uitgang is)
        int ss = slot_staat_alle();
        if (ss > 0) {
            x += SB_ICON_GAP + 2;
            sb_slot_x = x;
            slot_icoon(x, SB_ICON_CY, ss == 3, slot_icoon_kleur(), 1);
            x += SB_SLOT_W;
        } else sb_slot_x = -1;
    }
    sb_iconen_eind_x = x;
}
#endif

// Klokvenster rechts (puur zwart, volle hoogte) met vaarmodus/dagfase (groot scherm) en de tijd.
static void _sb_klok_teken() {
    tft.fillRect(SB_KLOK_ZWART_X, 0, TFT_W - SB_KLOK_ZWART_X, SB_H, C_BLACK);
#if SCREEN_SMALL
    tft.setTextSize(1); tft.setTextColor(C_TEXT);
    tft.setCursor(SB_KLOK_X, (SB_H - 8) / 2);
#else
    _sb_status_teken();
    tft.setTextSize(2); tft.setTextColor(C_TEXT);
    tft.setCursor(SB_KLOK_X, (SB_H - 16) / 2);
#endif
    tft.print(klok_tijd.c_str());
    snprintf(_sb_klok_getekend, sizeof(_sb_klok_getekend), "%s", klok_tijd.c_str());
}

void sb_teken_basis() {
    nb_fill(0, 0, TFT_W, SB_H, C_STATUSBAR, NB_TINT_NORMAAL);
    tft.drawFastHLine(0, SB_H - 1, TFT_W, C_SURFACE2);
#if SCREEN_SMALL
    // Klokvenster altijd puur zwart (uitzondering op de fototint hierboven) —
    // leest op elke foto/thema meteen af, i.p.v. mee te vervagen met de tint.
    // Volle hoogte + tot de rechterrand, zie SB_KLOK_ZWART_X (nav_bar.h).
    uint16_t wkl = wifi_verbonden ? C_GREEN : RGB565(80, 90, 100);
    tft.fillCircle(8, SB_H / 2, 3, wkl);
    sb_iconen_eind_x = 4;   // huisnaam_teken(): de naam (en zijn achtergrond) begint na het wifi-stipje
#else
    if (sb_paneel_open) {
        // Iconenstrook leeg -> dit is de "tik hier om het paneel te sluiten"-
        // zone die Brendan vroeg. sb_iconen_eind_x blijft ongewijzigd (laatst
        // bekende waarde) zodat de tikzone in hardware.ino consistent blijft.
        int breedte = (sb_iconen_eind_x + 4) - (SB_ICON_X0 - 4);
        tft.fillRect(SB_ICON_X0 - 4, 0, breedte, SB_H, C_STATUSBAR);
    } else {
        _sb_iconen_teken();
    }
#endif
    _sb_klok_teken();
    sb_basis_geldig = true;
}

// Alleen de statusbalk-iconen en de klok opnieuw (op dezelfde plek), zonder de rest van het scherm.
// Mag alleen vanuit de GUI-taak. Geeft false als dat nu niet kan (dan hertekent de aanroeper alles).
bool sb_ververs() {
    if (!sb_basis_geldig) return false;
#if SCREEN_SMALL
    uint16_t wkl = wifi_verbonden ? C_GREEN : RGB565(80, 90, 100);
    tft.fillCircle(8, SB_H / 2, 3, wkl);
#else
    if (sb_paneel_open) return false;
    int x0 = SB_ICON_X0 - 4, x1 = sb_iconen_eind_x + 4;
    nb_fill(x0, 0, x1 - x0, SB_H - 1, C_STATUSBAR, NB_TINT_NORMAAL);
    _sb_iconen_teken();
#endif
    _sb_klok_teken();
    return true;
}
// Klok veranderd (elke minuut)? Dan alleen het klokvenster opnieuw. Elke GUI-ronde aanroepen.
void sb_klok_tik() {
    if (!sb_basis_geldig || strcmp(_sb_klok_getekend, klok_tijd.c_str()) == 0) return;
    _sb_klok_teken();
}

void sb_scherm_teken(const char* titel, uint16_t kleur) {
    sb_teken_basis();
#if SCREEN_SMALL
    tft.setTextSize(1); tft.setTextColor(kleur);
    tft.setCursor(16, (SB_H - 8) / 2);
    tft.print(titel);
#else
    tft.setTextSize(2); tft.setTextColor(kleur);
    tft.setCursor(sb_iconen_eind_x + SB_TITEL_GAP, (SB_H - 16) / 2);
    tft.print(titel);
#endif
}

void sb_app_teken(const char* app_naam) {
    sb_teken_basis();
    sb_basis_geldig = false;   // eigen klok/knop rechts: niet de gewone statusbalk (sb_ververs/sb_klok_tik slaan over)
    tft.setTextSize(2); tft.setTextColor(C_CYAN);
    tft.setCursor(sb_iconen_eind_x + SB_TITEL_GAP, (SB_H - 16) / 2);
    tft.print(app_naam);
    int bx = TFT_W - SB_H;
    tft.fillRect(bx, 0, SB_H, SB_H, C_RED_BRIGHT);
    tft.drawFastVLine(bx, 0, SB_H, C_SURFACE3);
    tft.setTextSize(2); tft.setTextColor(C_TEXT);
    tft.setCursor(bx + (SB_H - 12) / 2, (SB_H - 16) / 2);
    tft.print("X");
    int klok_breedte = 60;
    int klok_x = bx - klok_breedte - 4;
    tft.fillRect(SB_KLOK_ZWART_X, 0, TFT_W - SB_KLOK_ZWART_X, SB_H, C_STATUSBAR);
    tft.setTextSize(2); tft.setTextColor(C_TEXT);
    tft.setCursor(klok_x, (SB_H - 16) / 2);
    tft.print(klok_tijd.c_str());
}

// ─── Uitklap-paneel (grotere, klikbare versie van de statusbalk-iconen) ───────
// Rij-volgorde is vast (WIFI, HOTSPOT, UPDATE, ALERT); WIFI/HOTSPOT staan er
// altijd, UPDATE/ALERT alleen als ze actief zijn. Zelfde array wordt door
// zowel het tekenen als de hit-test gebruikt, zodat ze nooit uit de pas
// kunnen lopen (zie WiFi-terugknop-les eerder deze sessie).
// Eerst alles van deze computer, daarna per andere computer (op nummer) zijn waarschuwing/post.
// Rijtype >= 100: andere computer, (type-100)/2 = computernummer, oneven = post, even = waarschuwing.
#define SB_PANEEL_MAX_RIJEN 16
// Slotrij (6 = hele boot, 7 = deze kamer): de hele rij is een slotknop (.9): tik = wissel (iets open → alles dicht,
// alles dicht → openen, zonder toegang het pincodescherm), lang = overzicht. Rechts één grote knop met wat een tik
// doet, en een lampje: groen = gaat zonder code open, rood = code nodig.
#define SB_SL_KNOP_W  ((SB_PANEEL_W >= 360) ? 110 : 70)
#define SB_SL_KNOP_H  34
#define SB_SL_KNOP_X  (SB_PANEEL_X + SB_PANEEL_W - 8 - SB_SL_KNOP_W)
static bool _sb_kamer_anders(uint32_t kz) {   // kamer heeft niet precies dezelfde sloten als de hele boot
    for (int i = 0; i < slot_aantal(); i++) {
        int id = slot_id_op(i);
        if (id && !((kz >> slot_zone(id)) & 1)) return true;
    }
    return false;
}
static void _sb_slot_rij_teken(int y, bool kamer) {
    uint32_t z = kamer ? kamer_slot_zones(-1) : SLOT_ZONES_ALLE;
    int st = slot_staat_zones(z);
    bool w = slot_waarschuwing_zones(z);
    uint16_t k = slot_staat_kleur(st, w);
    int cy = y + SB_PANEEL_RIJ_H / 2;
    slot_icoon(SB_PANEEL_X + 4, cy + 2, st == 3, k, 2);
    int tot = 0, dicht = 0;
    for (int i = 0; i < slot_aantal(); i++) {
        int id = slot_id_op(i);
        if (!id || !((z >> slot_zone(id)) & 1)) continue;
        tot++; if (slot_is_dicht(id)) dicht++;
    }
    char sub[40];
    if (w) snprintf(sub, sizeof(sub), "LET OP: voeler");
    else if (st == 3) snprintf(sub, sizeof(sub), tot > 1 ? "alle %d dicht" : "dicht", tot);
    else if (st == 1) snprintf(sub, sizeof(sub), tot > 1 ? "alle %d open" : "open", tot);
    else snprintf(sub, sizeof(sub), "%d dicht, %d open", dicht, tot - dicht);
    tft.setTextSize(1); tft.setTextColor(k);
    tft.setCursor(SB_PANEEL_X + 54, y + 11); tft.print(kamer ? "SLOTEN KAMER" : "SLOTEN");
    tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(SB_PANEEL_X + 54, y + 27); tft.print(sub);
    int ky = y + (SB_PANEEL_RIJ_H - SB_SL_KNOP_H) / 2;
    bool open_actie = (st == 3);   // tik opent alleen als alles dicht is
    uint16_t kk = open_actie ? C_SLOT_OPEN : C_SLOT_DICHT;
    ui_rrect_gevuld_rand(SB_SL_KNOP_X, ky, SB_SL_KNOP_W, SB_SL_KNOP_H, C_SURFACE2, kk, 2);
    const char* a = open_actie ? "OPENEN" : "SLUITEN";
    int ts = SB_SL_KNOP_W >= 100 ? 2 : 1;
    tft.setTextSize(ts); tft.setTextColor(kk);
    tft.setCursor(SB_SL_KNOP_X + (SB_SL_KNOP_W - (int)strlen(a) * 6 * ts) / 2, ky + (SB_SL_KNOP_H - 8 * ts) / 2); tft.print(a);
    tft.fillCircle(SB_SL_KNOP_X - 12, y + SB_PANEEL_RIJ_H / 2, 5, slot_knop_direct(z, 0) ? C_GREEN : C_RED_BRIGHT);
}
static int _sb_paneel_rijen(int* types) {
    int n = 0;
    types[n++] = 0;   // wifi
    types[n++] = 1;   // hotspot
    if (net_gezondheid(nullptr, 0) > 0) types[n++] = 5;   // netwerk aan boord
    if (slot_staat_alle() > 0) {   // sloten: hele boot, en de eigen kamer als die andere sloten heeft (kamerpaneel.h)
        types[n++] = 6;
        uint32_t kz = kamer_slot_zones(-1);
        if (kz && slot_staat_zones(kz) > 0 && _sb_kamer_anders(kz)) types[n++] = 7;
    }
    if (post_ongelezen_aantal() > 0) types[n++] = 4;   // post (belletje)
    if (ota_nieuwer_beschikbaar) types[n++] = 2;   // update
    if (sb_waarschuwing_actief)  types[n++] = 3;   // alert
    for (int i = 0; i < io_deel_meld_aantal() && n < SB_PANEEL_MAX_RIJEN - 1; i++) {
        int c = io_deel_meld_comp(i);
        if (c < 0) break;
        char d[4];
        if (io_deel_meld_alert(c, d, sizeof(d)))      types[n++] = 100 + c * 2;
        if (io_deel_meld_post(c, d, sizeof(d)) > 0 && n < SB_PANEEL_MAX_RIJEN) types[n++] = 100 + c * 2 + 1;
    }
    return n;
}

static void _sb_paneel_rij_teken(int y, int type) {
    int cy  = y + SB_PANEEL_RIJ_H / 2;
    int icx = SB_PANEEL_X + 14;
    const char* label;
    String sub;
    uint16_t kleur;
    char lbl_buf[72];
    if (type >= 100) {   // melding van een andere computer
        int c = (type - 100) / 2; bool post = (type - 100) & 1;
        char naam[40]; io_deel_comp_label(c, naam, sizeof(naam));
        char tekst[64] = "";
        if (post) {
            int pn = io_deel_meld_post(c, tekst, sizeof(tekst));
            snprintf(lbl_buf, sizeof(lbl_buf), "%s: POST (%d)", naam, pn);
            kleur = C_AMBER;
            _bel_icon(icx, cy, 1.8f, C_AMBER);
        } else {
            io_deel_meld_alert(c, tekst, sizeof(tekst));
            snprintf(lbl_buf, sizeof(lbl_buf), "%s: WAARSCHUWING", naam);
            kleur = C_RED_BRIGHT;
            _alert_icon(icx, cy, 1.8f, C_RED_BRIGHT);
        }
        for (char* q = lbl_buf; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
        tft.setTextSize(1); tft.setTextColor(kleur);
        tft.setCursor(SB_PANEEL_X + 54, y + 11); tft.print(lbl_buf);
        tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(SB_PANEEL_X + 54, y + 27); tft.print(tekst);
        return;
    }
    if (type == 6 || type == 7) { _sb_slot_rij_teken(y, type == 7); return; }
    switch (type) {
        case 5: {
            char t[80]; int g = net_gezondheid(t, sizeof(t));
            label = "NETWERK AAN BOORD";
            sub   = String(t);
            kleur = _net_kleur(g);
            _net_icon(icx, cy, 1.8f, kleur);
            break;
        }
        case 0:
            label = "WIFI";
            sub   = wifi_verbonden ? WiFi.SSID() : String("Niet verbonden");
            kleur = wifi_verbonden ? C_GREEN : C_TEXT_DIM;
            _wifi_icon(icx, cy, 1.8f);
            break;
        case 1:
            label = "HOTSPOT";
            sub   = wifi_hotspot_actief() ? String("Actief") : String("Uit");
            kleur = wifi_hotspot_actief() ? C_GREEN : C_TEXT_DIM;
            _hotspot_icon(icx, cy, 1.8f);
            break;
        case 2:
            label = "UPDATE BESCHIKBAAR";
            sub   = ota_versie_github;
            kleur = C_AMBER;
            _update_icon(icx, cy, 1.8f, C_AMBER);
            break;
        case 4:
            label = "POST VAN DE ONTWIKKELAAR";
            sub   = String(post_bericht[0].titel);
            kleur = C_AMBER;
            _bel_icon(icx, cy, 1.8f, C_AMBER);
            break;
        default:
            label = "WAARSCHUWING";
            sub   = String(sb_waarschuwing_tekst);
            kleur = C_RED_BRIGHT;
            _alert_icon(icx, cy, 1.8f, C_RED_BRIGHT);
            break;
    }
    tft.setTextSize(1); tft.setTextColor(kleur);
    tft.setCursor(SB_PANEEL_X + 54, y + 11);
    tft.print(label);
    tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(SB_PANEEL_X + 54, y + 27);
    tft.print(sub);
}

void sb_paneel_teken() {
    // Iconenstrook leegmaken (niet de hele statusbalk — titel/klok blijven
    // staan) — dat lege stuk is de "tik hier om te sluiten"-zone.
    int breedte = (sb_iconen_eind_x + 4) - (SB_ICON_X0 - 4);
    tft.fillRect(SB_ICON_X0 - 4, 0, breedte, SB_H, C_STATUSBAR);

    int types[SB_PANEEL_MAX_RIJEN];
    int n = _sb_paneel_rijen(types);
    int h = 2 * SB_PANEEL_PAD + n * SB_PANEEL_RIJ_H;
    ui_rrect_gevuld_rand(SB_PANEEL_X, SB_PANEEL_Y0, SB_PANEEL_W, h, C_SURFACE, C_CYAN, 2);
    for (int i = 0; i < n; i++)
        _sb_paneel_rij_teken(SB_PANEEL_Y0 + SB_PANEEL_PAD + i * SB_PANEEL_RIJ_H, types[i]);
}

int sb_paneel_klik(int x, int y) {
    int types[SB_PANEEL_MAX_RIJEN];
    int n = _sb_paneel_rijen(types);
    int h = 2 * SB_PANEEL_PAD + n * SB_PANEEL_RIJ_H;
    if (x < SB_PANEEL_X || x >= SB_PANEEL_X + SB_PANEEL_W ||
        y < SB_PANEEL_Y0 || y >= SB_PANEEL_Y0 + h)
        return -1;   // buiten het paneel -> alleen sluiten
    int rij = (y - SB_PANEEL_Y0 - SB_PANEEL_PAD) / SB_PANEEL_RIJ_H;
    if (rij < 0 || rij >= n) return -1;
    if (types[rij] == 6 || types[rij] == 7) {   // slotknop: bij loslaten wisselen, lang ingedrukt = overzicht
        slot_tik_uitstellen(types[rij] == 7 ? kamer_slot_zones(-1) : SLOT_ZONES_ALLE, 0);
        return -1;
    }
    switch (types[rij]) {
        case 0: return SCREEN_WIFI;
        case 1: return SCREEN_BESTANDEN;
        case 2: return SCREEN_OTA;
        case 4: return SCREEN_POST;
        case 5: return SCREEN_NETWERK;
        default: return -1;   // ALERT: toont alleen tekst, navigeert niet
    }
}

// ─── Icoon-hulpfuncties ───────────────────────────────────────────────────────

static void _ic_wolk(int cx, int cy, uint16_t c) {
    tft.fillCircle(cx - 7, cy + 2, 6, c);
    tft.fillCircle(cx + 5, cy + 2, 5, c);
    tft.fillCircle(cx - 1, cy - 3, 8, c);
    tft.fillRect(cx - 13, cy + 2, 23, 7, c);
}

static void _ic_zon(int cx, int cy, uint16_t c, int r = 6) {
    tft.fillCircle(cx, cy, r, c);
    for (int i = 0; i < 8; i++) {
        float a = i * M_PI / 4;
        tft.drawLine(cx + (int)((r + 2) * cos(a)), cy + (int)((r + 2) * sin(a)),
                     cx + (int)((r + 6) * cos(a)), cy + (int)((r + 6) * sin(a)), c);
    }
}

// ─── Iconen voor knoppen ──────────────────────────────────────────────────────

static void _nav_icon_io(int cx, int cy, uint16_t c) {
    int bw = 12, bh = 14;
    int bx = cx - bw / 2, by = cy - bh / 2;
    tft.drawRect(bx, by, bw, bh, c);
    for (int i = 0; i < 3; i++) {
        int py = by + 2 + i * 4;
        tft.drawFastHLine(bx - 4, py, 4, c);
        tft.drawFastHLine(bx + bw, py, 4, c);
    }
}

static void _nav_icon_paneel(int cx, int cy, uint16_t c) {
    const int sz = 7, gap = 3;
    int ox = cx - sz - gap / 2, oy = cy - sz - gap / 2;
    tft.fillRoundRect(ox,            oy,            sz, sz, 2, c);
    tft.fillRoundRect(ox + sz + gap, oy,            sz, sz, 2, c);
    tft.fillRoundRect(ox,            oy + sz + gap, sz, sz, 2, c);
    tft.fillRoundRect(ox + sz + gap, oy + sz + gap, sz, sz, 2, c);
}

static void _nav_icon_store(int cx, int cy, uint16_t c) {
    for (int r = 0; r < 2; r++)
        for (int k = 0; k < 3; k++)
            tft.fillCircle(cx - 9 + k * 9, cy - 4 + r * 9, 3, c);
}

static void _nav_icon_config(int cx, int cy, uint16_t c, uint16_t bg = C_NAVBAR) {
    tft.fillCircle(cx, cy, 6, c);
    tft.fillCircle(cx, cy, 3, bg);
    for (int i = 0; i < 6; i++) {
        float a = i * M_PI / 3;
        tft.fillCircle(cx + (int)(9.5f * cos(a)), cy + (int)(9.5f * sin(a)), 3, c);
    }
}

// Logboek: open boekje (twee bladzijden met regels), past in een smalle knop (±16 px)
static void _nav_icon_logboek(int cx, int cy, uint16_t c) {
    tft.drawRect(cx - 8, cy - 7, 8, 14, c);
    tft.drawRect(cx, cy - 7, 8, 14, c);
    tft.drawFastVLine(cx, cy - 8, 16, c);
    for (int i = 0; i < 3; i++) {
        tft.drawFastHLine(cx - 6, cy - 3 + i * 3, 4, c);
        tft.drawFastHLine(cx + 2, cy - 3 + i * 3, 4, c);
    }
}

static void _nav_icon_info(int cx, int cy, uint16_t c) {
    tft.drawCircle(cx, cy, 12, c);
    tft.drawCircle(cx, cy, 11, c);
    tft.fillRect(cx - 1, cy - 6, 3, 3, c);
    tft.fillRect(cx - 1, cy - 1, 3, 8, c);
}

static void _nav_icon_solar(int cx, int cy, uint16_t c) {
    int pw = 20, ph = 12;
    int px = cx - pw / 2, py = cy - ph / 2 + 3;
    tft.drawRect(px, py, pw, ph, c);
    tft.drawFastVLine(px + pw / 3,   py, ph, c);
    tft.drawFastVLine(px + 2*pw/3,   py, ph, c);
    tft.drawFastHLine(px, py + ph/2, pw,     c);
    _ic_zon(cx + 7, cy - ph / 2, c, 4);
}

static void _nav_icon_brug(int cx, int cy, uint16_t c) {
    // WiFi-golf boven + schakel-pijl naar beneden = brug-icoon
    for (int r = 1; r <= 3; r++) {
        int rad = r * 4;
        tft.drawCircle(cx, cy - 2, rad, (r == 3) ? c : RGB565(50,70,90));
    }
    tft.fillCircle(cx, cy - 2, 2, c);
    // Naar-beneden pijl (Pi)
    tft.drawFastVLine(cx, cy + 4, 6, c);
    tft.drawLine(cx - 3, cy + 7, cx, cy + 10, c);
    tft.drawLine(cx + 3, cy + 7, cx, cy + 10, c);
}

static void _nav_icon_netwerk(int cx, int cy, uint16_t c) {
    int x1 = cx - 9, y1 = cy - 7;
    int x2 = cx + 9, y2 = cy - 7;
    int x3 = cx,     y3 = cy + 8;
    tft.drawLine(x1, y1, x2, y2, c);
    tft.drawLine(x1, y1, x3, y3, c);
    tft.drawLine(x2, y2, x3, y3, c);
    tft.fillCircle(x1, y1, 3, c);
    tft.fillCircle(x2, y2, 3, c);
    tft.fillCircle(x3, y3, 3, c);
}

// ─── Weer-icoon voor METEO knop ───────────────────────────────────────────────

static void _ic_regen(int cx, int cy) {
    _ic_wolk(cx, cy - 4, RGB565(90, 110, 140));
    uint16_t r = RGB565(80, 140, 220);
    tft.drawLine(cx - 7, cy + 5, cx - 9, cy + 12, r);
    tft.drawLine(cx,     cy + 5, cx - 2, cy + 12, r);
    tft.drawLine(cx + 7, cy + 5, cx + 5, cy + 12, r);
}

static void _ic_sneeuw(int cx, int cy) {
    _ic_wolk(cx, cy - 5, RGB565(115, 135, 165));
    uint16_t s = RGB565(190, 215, 255);
    for (int i = -1; i <= 1; i++) {
        int px = cx + i * 7, py = cy + 9;
        tft.drawFastHLine(px - 4, py, 8, s);
        tft.drawFastVLine(px, py - 4, 8, s);
        tft.drawLine(px - 3, py - 3, px + 3, py + 3, s);
        tft.drawLine(px + 3, py - 3, px - 3, py + 3, s);
    }
}

static void _ic_onweer(int cx, int cy) {
    _ic_wolk(cx, cy - 5, RGB565(65, 80, 100));
    uint16_t b = C_AMBER;
    tft.drawLine(cx + 2, cy + 4,  cx - 3, cy + 11, b);
    tft.drawLine(cx + 3, cy + 4,  cx - 2, cy + 11, b);
    tft.drawLine(cx - 3, cy + 11, cx + 4, cy + 11, b);
    tft.drawLine(cx - 2, cy + 11, cx + 5, cy + 11, b);
    tft.drawLine(cx + 4, cy + 11, cx - 1, cy + 17, b);
    tft.drawLine(cx + 5, cy + 11, cx,     cy + 17, b);
}

static void _nav_icon_meteo(int cx, int cy) {
    if (!meteo_geladen) {
        uint16_t c = RGB565(80, 100, 120);
        tft.fillRect(cx - 9, cy - 3, 18, 3, c);
        tft.fillRect(cx - 6, cy + 3, 12, 3, c);
        return;
    }
    int code = meteo_weer_code;
    bool dag = meteo_is_dag;

    if (code == 0 || code == 1) {
        _ic_zon(cx, cy, dag ? C_AMBER : RGB565(170, 180, 220));
    } else if (code == 2) {
        _ic_zon(cx + 6, cy - 5, C_AMBER, 4);
        _ic_wolk(cx - 3, cy + 3, RGB565(110, 135, 165));
    } else if (code == 3 || code == 45 || code == 48) {
        _ic_wolk(cx, cy, RGB565(115, 135, 165));
    } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
        _ic_sneeuw(cx, cy);
    } else if (code >= 95) {
        _ic_onweer(cx, cy);
    } else {
        _ic_regen(cx, cy);
    }
}

// ─── Scrollitem icoon tekenen (portret) ──────────────────────────────────────
// Neemt een index ipv NavMiddenItem& zodat de auto-forward-declaratie alleen
// primitieve types bevat (NavMiddenItem& is nog niet beschikbaar vóór nav_bar.h).
static void _pnb_item_render(int ai, int cx, int cy, uint16_t kleur, uint16_t bg) {
    bool        is_app = (nav_midden[ai].app_idx >= 0);
    int         scherm = nav_midden[ai].scherm;
    const char* lbl    = nav_midden[ai].label;
    if (is_app) {
        tft.setTextSize(1); tft.setTextColor(kleur);
        char buf[9]; strncpy(buf, lbl, 8); buf[8] = '\0';
        int tw = strlen(buf) * 6;
        tft.setCursor(cx - tw / 2, cy - 4);
        tft.print(buf);
    } else {
        switch (scherm) {
            case SCREEN_IO:      _nav_icon_io(cx, cy, kleur);        break;
            case SCREEN_METEO:   _nav_icon_meteo(cx, cy);             break;
            case SCREEN_VICTRON: _nav_icon_solar(cx, cy, kleur);      break;
            case SCREEN_NETWERK: _nav_icon_netwerk(cx, cy, kleur);    break;
            case SCREEN_BRUG:    _nav_icon_brug(cx, cy, kleur);       break;
            case SCREEN_APPS:    _nav_icon_store(cx, cy, kleur);      break;
            case SCREEN_CONFIG:  _nav_icon_config(cx, cy, kleur, bg); break;
            case SCREEN_LOGBOEK: _nav_icon_logboek(cx, cy, kleur);    break;
            case SCREEN_MELDING: {
                tft.setTextSize(1); tft.setTextColor(kleur);
                tft.setCursor(cx - 12, cy - 4); tft.print("MELD");
                break;
            }
            case SCREEN_PANEEL: {
                tft.setTextSize(1); tft.setTextColor(kleur);
                tft.setCursor(cx - 15, cy - 4); tft.print("PANEEL");
                break;
            }
            case SCREEN_BERICHT: {
                tft.setTextSize(1); tft.setTextColor(kleur);
                tft.setCursor(cx - 18, cy - 4); tft.print("BERICHT");
                break;
            }
        }
    }
}

// ─── Navigatiebalk tekenen ────────────────────────────────────────────────────
void nav_bar_teken() {
    int y = NAV_Y;
    nb_fill(0, y, TFT_W, NAV_H, C_NAVBAR, NB_TINT_NORMAAL);
    tft.drawFastHLine(0, y, TFT_W, C_SURFACE2);

#if SCREEN_SMALL
    nav_midden_bouwen();
    int cy = y + NAV_H / 2;

    // Helper: vierkante vaste knop — 'act' wordt door de aanroeper bepaald
    // (de PANEEL-knop is ook actief op SCREEN_HAVEN, zie laatste_hoofdscherm)
    auto _pnb_knop = [&](int x, bool act) -> bool {
        tft.fillRect(x + 1, y + 1, PNB_SQ - 2, NAV_H - 2, act ? C_SURFACE2 : C_SURFACE);
        if (act) {
            tft.drawFastHLine(x + 3, y,     PNB_SQ - 6, C_CYAN);
            tft.drawFastHLine(x + 3, y + 1, PNB_SQ - 6, C_CYAN);
        }
        return act;
    };

    // ── Vaste knoppen links ──────────────────────────────────────────────────
    {
        bool act = _pnb_knop(0, actief_scherm == SCREEN_MAIN || actief_scherm == SCREEN_HAVEN);
        _nav_icon_paneel(PNB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
        tft.drawFastVLine(PNB_SQ - 1, y + 2, NAV_H - 4, C_SURFACE2);
    }
  #if TFT_W != 240
    {
        bool act = _pnb_knop(PNB_SQ, actief_scherm == SCREEN_IO);
        _nav_icon_io(PNB_SQ + PNB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
        tft.drawFastVLine(2 * PNB_SQ - 1, y + 2, NAV_H - 4, C_SURFACE2);
    }
  #endif

    // ── Vaste knoppen rechts ─────────────────────────────────────────────────
  #if TFT_W != 240
    {
        int rx = TFT_W - 2 * PNB_SQ;
        bool act = _pnb_knop(rx, actief_scherm == SCREEN_CONFIG);
        uint16_t bg = act ? C_SURFACE2 : C_SURFACE;
        _nav_icon_config(rx + PNB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM, bg);
        tft.drawFastVLine(rx - 1, y + 2, NAV_H - 4, C_SURFACE2);
    }
  #endif
    {
        int rx = TFT_W - PNB_SQ;
        bool act = _pnb_knop(rx, actief_scherm == SCREEN_INFO);
        _nav_icon_info(rx + PNB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
        tft.drawFastVLine(rx - 1, y + 2, NAV_H - 4, C_SURFACE2);
    }

    // ── Scrollbaar midden ────────────────────────────────────────────────────
    tft.fillRect(PNB_MID_X, y + 1, PNB_MID_W, NAV_H - 2, C_SURFACE);
    tft.drawFastHLine(PNB_MID_X, y, PNB_MID_W, C_SURFACE2);

    bool kan_links  = (nav_midden_scroll > 0);
    bool kan_rechts = (nav_midden_scroll + PNB_MAX_V < nav_midden_cnt);

    // Linker pijl
    tft.setTextSize(1);
    tft.setTextColor(kan_links ? C_TEXT : C_TEXT_DARK);
    tft.setCursor(PNB_MID_X + 3, y + (NAV_H - 8) / 2);
    tft.print("<");
    tft.drawFastVLine(PNB_MID_X + PNB_ARROW_W - 1, y + 2, NAV_H - 4, C_SURFACE2);

    // Rechter pijl
    int rp_x = PNB_MID_X + PNB_MID_W - PNB_ARROW_W;
    tft.setTextColor(kan_rechts ? C_TEXT : C_TEXT_DARK);
    tft.setCursor(rp_x + 3, y + (NAV_H - 8) / 2);
    tft.print(">");
    tft.drawFastVLine(rp_x - 1, y + 2, NAV_H - 4, C_SURFACE2);

    // Items
    int items_x = PNB_MID_X + PNB_ARROW_W;
    for (int vi = 0; vi < PNB_MAX_V; vi++) {
        int ai = nav_midden_scroll + vi;
        if (ai >= nav_midden_cnt) break;
        NavMiddenItem& item = nav_midden[ai];
        int bx = items_x + vi * PNB_ITEM_W;

        bool act = false;
        if (item.scherm == SCREEN_LUA_APP) {
            act = (actief_scherm == SCREEN_LUA_APP && lua_forceer_app == item.app_idx);
        } else {
            act = (actief_scherm == item.scherm);
        }

        uint16_t bg = act ? C_SURFACE2 : C_SURFACE;
        if (act) {
            tft.fillRect(bx + 1, y + 1, PNB_ITEM_W - 2, NAV_H - 2, C_SURFACE2);
            tft.drawFastHLine(bx + 2, y,     PNB_ITEM_W - 4, C_CYAN);
            tft.drawFastHLine(bx + 2, y + 1, PNB_ITEM_W - 4, C_CYAN);
        }

        uint16_t kleur = act ? C_CYAN : C_TEXT_DIM;
        _pnb_item_render(ai, bx + PNB_ITEM_W / 2, cy, kleur, bg);

        if (vi < PNB_MAX_V - 1 && ai + 1 < nav_midden_cnt)
            tft.drawFastVLine(bx + PNB_ITEM_W - 1, y + 2, NAV_H - 4, C_SURFACE2);
    }

#else
    // ── 800×480 landscape: navigatiebalk ─────────────────────────────────────
    nav_midden_bouwen();

    int cy = y + NAV_H / 2;

    auto _sys_knop = [&](int x, bool act) -> bool {
        if (act) nb_fill_actief(x + 1, y + 1, NB_SQ - 2, NAV_H - 2, C_SURFACE2);
        else     nb_fill(x + 1, y + 1, NB_SQ - 2, NAV_H - 2, C_SURFACE);
        if (act) {
            tft.drawFastHLine(x + 4, y,     NB_SQ - 8, C_CYAN);
            tft.drawFastHLine(x + 4, y + 1, NB_SQ - 8, C_CYAN);
        } else {
            tft.drawFastHLine(x + 1, y + 1,           NB_SQ - 2, C_SURFACE3);
            tft.drawFastVLine(x + 1, y + 1,           NAV_H - 2, C_SURFACE3);
            tft.drawFastHLine(x + 1, y + NAV_H - 2,   NB_SQ - 2, C_NAVBAR);
            tft.drawFastVLine(x + NB_SQ - 2, y + 1,   NAV_H - 2, C_NAVBAR);
        }
        return act;
    };

    // ── PANEEL ──────────────────────────────────────────────────────────────
    {
        bool act = _sys_knop(0, actief_scherm == SCREEN_MAIN || actief_scherm == SCREEN_HAVEN);
        _nav_icon_paneel(NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
        tft.drawFastVLine(NB_SQ - 1, y + 4, NAV_H - 8, C_SURFACE2);
    }
    // ── IO ───────────────────────────────────────────────────────────────────
    {
        bool act = _sys_knop(NB_SQ, actief_scherm == SCREEN_IO);
        _nav_icon_io(NB_SQ + NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
        tft.drawFastVLine(2 * NB_SQ - 1, y + 4, NAV_H - 8, C_SURFACE2);
    }
    // ── METEO ────────────────────────────────────────────────────────────────
    {
        _sys_knop(2 * NB_SQ, actief_scherm == SCREEN_METEO);
        _nav_icon_meteo(2 * NB_SQ + NB_SQ / 2, cy);
        tft.drawFastVLine(3 * NB_SQ - 1, y + 4, NAV_H - 8, C_SURFACE2);
    }
    // ── VICTRON ──────────────────────────────────────────────────────────────
    {
        bool act = _sys_knop(3 * NB_SQ, actief_scherm == SCREEN_VICTRON);
        _nav_icon_solar(3 * NB_SQ + NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
        tft.drawFastVLine(NB_MX - 1, y + 4, NAV_H - 8, C_SURFACE2);
    }

    // ── Midden: scrollbare app-knoppen ─────────────────────────────────────
    bool toon_pijlen = (nav_midden_cnt > NB_MAX_V);
    int  app_x0, app_zichtbaar;

    if (toon_pijlen) {
        app_x0        = NB_MX + NB_AW;
        app_zichtbaar = NB_MAX_V;

        uint16_t lp_c = (nav_midden_scroll > 0) ? C_TEXT : C_TEXT_DARK;
        nb_fill(NB_MX, y, NB_AW, NAV_H, C_SURFACE);
        tft.setTextSize(2); tft.setTextColor(lp_c);
        tft.setCursor(NB_MX + 3, y + (NAV_H - 16) / 2);
        tft.print("<");

        int rp_x = NB_MX + NB_AW + app_zichtbaar * NB_KW;
        bool kan_rechts = (nav_midden_scroll + app_zichtbaar < nav_midden_cnt);
        uint16_t rp_c = kan_rechts ? C_TEXT : C_TEXT_DARK;
        nb_fill(rp_x, y, NB_AW, NAV_H, C_SURFACE);
        tft.setTextSize(2); tft.setTextColor(rp_c);
        tft.setCursor(rp_x + 3, y + (NAV_H - 16) / 2);
        tft.print(">");
    } else {
        int totaal_breed = nav_midden_cnt * NB_KW;
        app_x0        = NB_MX + (NB_MW - totaal_breed) / 2;
        app_zichtbaar = nav_midden_cnt;
    }

    nb_fill(NB_MX, y + 1, NB_MW, NAV_H - 2, C_SURFACE);
    tft.drawFastHLine(NB_MX, y, NB_MW, C_SURFACE2);

    for (int vi = 0; vi < app_zichtbaar; vi++) {
        int ai = nav_midden_scroll + vi;
        if (ai >= nav_midden_cnt) break;
        NavMiddenItem& item = nav_midden[ai];
        int bx = app_x0 + vi * NB_KW;

        bool act = false;
        if (item.scherm == SCREEN_LUA_APP) {
            act = (actief_scherm == SCREEN_LUA_APP && lua_forceer_app == item.app_idx);
        } else {
            act = (actief_scherm == item.scherm);
        }

        if (act) {
            nb_fill_actief(bx + 1, y + 1, NB_KW - 2, NAV_H - 2, C_SURFACE2);
            tft.drawFastHLine(bx + 4, y,     NB_KW - 8, C_CYAN);
            tft.drawFastHLine(bx + 4, y + 1, NB_KW - 8, C_CYAN);
        } else {
            tft.drawFastHLine(bx + 1, y + 1,           NB_KW - 2, C_SURFACE3);
            tft.drawFastVLine(bx + 1, y + 1,           NAV_H - 2, C_SURFACE3);
            tft.drawFastHLine(bx + 1, y + NAV_H - 2,   NB_KW - 2, C_NAVBAR);
            tft.drawFastVLine(bx + NB_KW - 2, y + 1,   NAV_H - 2, C_NAVBAR);
        }

        char buf[17];
        strncpy(buf, item.label, 16); buf[16] = '\0';
        int tw = strlen(buf) * 6;
        if (tw > NB_KW - 8) {
            int max_chars = (NB_KW - 8) / 6;
            buf[max_chars - 1] = '.';
            buf[max_chars]     = '\0';
            tw = strlen(buf) * 6;
        }
        tft.setTextSize(1);
        tft.setTextColor(act ? C_CYAN : C_TEXT_DIM);
        tft.setCursor(bx + (NB_KW - tw) / 2, y + (NAV_H - 8) / 2);
        tft.print(buf);

        if (vi < app_zichtbaar - 1)
            tft.drawFastVLine(bx + NB_KW - 1, y + 4, NAV_H - 8, C_SURFACE2);
    }

    // ── Rechter vaste knoppen: NETWERK | APPSTORE | CONFIG | INFO ───────────
    tft.drawFastVLine(NB_R0X - 1, y + 4, NAV_H - 8, C_SURFACE2);
    tft.drawFastVLine(NB_R1X - 1, y + 4, NAV_H - 8, C_SURFACE2);
    tft.drawFastVLine(NB_R2X - 1, y + 4, NAV_H - 8, C_SURFACE2);
    tft.drawFastVLine(NB_R3X - 1, y + 4, NAV_H - 8, C_SURFACE2);
    {
        bool act = _sys_knop(NB_R0X, actief_scherm == SCREEN_NETWERK);
        _nav_icon_netwerk(NB_R0X + NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
    }
    {
        bool act = _sys_knop(NB_R1X, actief_scherm == SCREEN_APPS);
        _nav_icon_store(NB_R1X + NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
    }
#if BKOS_LOGBOEK
    {   // LOGBOEK: smalle vaste knop tussen APPSTORE en CONFIG
        bool act = actief_scherm == SCREEN_LOGBOEK;
        if (act) nb_fill_actief(NB_LBX + 1, y + 1, NB_LBW - 2, NAV_H - 2, C_SURFACE2);
        else     nb_fill(NB_LBX + 1, y + 1, NB_LBW - 2, NAV_H - 2, C_SURFACE);
        if (act) { tft.drawFastHLine(NB_LBX + 3, y, NB_LBW - 6, C_CYAN); tft.drawFastHLine(NB_LBX + 3, y + 1, NB_LBW - 6, C_CYAN); }
        tft.drawFastVLine(NB_LBX - 1, y + 4, NAV_H - 8, C_SURFACE2);
        _nav_icon_logboek(NB_LBX + NB_LBW / 2, cy, act ? C_CYAN : C_TEXT_DIM);
    }
#endif
    {
        bool act = _sys_knop(NB_R2X, actief_scherm == SCREEN_CONFIG);
        _nav_icon_config(NB_R2X + NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
    }
    {
        bool act = _sys_knop(NB_R3X, actief_scherm == SCREEN_INFO);
        _nav_icon_info(NB_R3X + NB_SQ / 2, cy, act ? C_CYAN : C_TEXT_DIM);
    }
#endif
}

// ─── Touch verwerking ─────────────────────────────────────────────────────────
int nav_bar_klik(int x, int y) {
    if (y < NAV_Y - 8 || y >= TFT_H) return -1;

#if SCREEN_SMALL
    // ── Vaste knoppen links ──────────────────────────────────────────────────
    // Ook actief op SCREEN_HAVEN: die knop brengt je terug naar welk van de
    // twee "thuis"-schermen je het laatst had (zie laatste_hoofdscherm).
    if (x < PNB_SQ) return laatste_hoofdscherm;
  #if TFT_W != 240
    if (x < 2 * PNB_SQ) return SCREEN_IO;
  #endif

    // ── Vaste knoppen rechts ─────────────────────────────────────────────────
    if (x >= TFT_W - PNB_SQ) return SCREEN_INFO;
  #if TFT_W != 240
    if (x >= TFT_W - 2 * PNB_SQ) return SCREEN_CONFIG;
  #endif

    // ── Linker scroll-pijl ───────────────────────────────────────────────────
    if (x < PNB_MID_X + PNB_ARROW_W) {
        if (nav_midden_scroll > 0) { nav_midden_scroll--; nav_bar_teken(); }
        return -1;
    }

    // ── Rechter scroll-pijl ──────────────────────────────────────────────────
    int rp_x = PNB_MID_X + PNB_MID_W - PNB_ARROW_W;
    if (x >= rp_x) {
        if (nav_midden_scroll + PNB_MAX_V < nav_midden_cnt) { nav_midden_scroll++; nav_bar_teken(); }
        return -1;
    }

    // ── Scroll-items ─────────────────────────────────────────────────────────
    int vi = (x - (PNB_MID_X + PNB_ARROW_W)) / PNB_ITEM_W;
    int ai = nav_midden_scroll + vi;
    if (vi >= 0 && vi < PNB_MAX_V && ai < nav_midden_cnt) {
        NavMiddenItem& item = nav_midden[ai];
        if (item.scherm == SCREEN_LUA_APP) lua_forceer_app = item.app_idx;
        return item.scherm;
    }
    return -1;

#else
    // ── Links: PANEEL, IO, METEO, VICTRON ────────────────────────────────────
    if (x < NB_SQ)      return laatste_hoofdscherm;
    if (x < 2 * NB_SQ)  return SCREEN_IO;
    if (x < 3 * NB_SQ)  return SCREEN_METEO;
    if (x < NB_MX)      return SCREEN_VICTRON;

    // ── Rechts ──────────────────────────────────────────────────────────────
    if (x >= NB_R3X)    return SCREEN_INFO;
    if (x >= NB_R2X)    return SCREEN_CONFIG;
#if BKOS_LOGBOEK
    if (x >= NB_LBX)    return SCREEN_LOGBOEK;
#endif
    if (x >= NB_R1X)    return SCREEN_APPS;
    if (x >= NB_R0X)    return SCREEN_NETWERK;

    // ── Midden ──────────────────────────────────────────────────────────────
    bool toon_pijlen = (nav_midden_cnt > NB_MAX_V);

    if (toon_pijlen) {
        if (x < NB_MX + NB_AW) {
            if (nav_midden_scroll > 0) { nav_midden_scroll--; nav_bar_teken(); }
            return -1;
        }
        int rp_x = NB_MX + NB_AW + NB_MAX_V * NB_KW;
        if (x >= rp_x && x < rp_x + NB_AW) {
            if (nav_midden_scroll + NB_MAX_V < nav_midden_cnt) { nav_midden_scroll++; nav_bar_teken(); }
            return -1;
        }
        int vi = (x - (NB_MX + NB_AW)) / NB_KW;
        int ai = nav_midden_scroll + vi;
        if (vi >= 0 && vi < NB_MAX_V && ai < nav_midden_cnt) {
            NavMiddenItem& item = nav_midden[ai];
            if (item.scherm == SCREEN_LUA_APP) lua_forceer_app = item.app_idx;
            return item.scherm;
        }
    } else if (nav_midden_cnt > 0) {
        int totaal_breed = nav_midden_cnt * NB_KW;
        int app_x0 = NB_MX + (NB_MW - totaal_breed) / 2;
        if (x >= app_x0) {
            int vi = (x - app_x0) / NB_KW;
            if (vi >= 0 && vi < nav_midden_cnt) {
                NavMiddenItem& item = nav_midden[vi];
                if (item.scherm == SCREEN_LUA_APP) lua_forceer_app = item.app_idx;
                return item.scherm;
            }
        }
    }
    return -1;
#endif
}
