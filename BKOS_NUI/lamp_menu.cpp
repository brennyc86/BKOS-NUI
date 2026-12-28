// lamp_menu.cpp — zie lamp_menu.h. Een .cpp (geen .ino): de Arduino-prototypegenerator kent het
// functiepointertype lamp_na_fn niet als hij de prototypes bovenaan het sketch zet.
#include <Arduino.h>
#include "lamp_menu.h"
#include "app_state.h"   // actief_scherm, scherm_bouwen, state_save
#include "hw_scherm.h"   // tft, TFT_W/TFT_H
#include "ui_colors.h"
#include "io.h"          // io_lamp_kleur_zet/io_lamp_rood, io_verlichting_update
#include "lamp.h"        // lamp_aan, lamp_label
#include "bkos_net.h"    // net_io_apparaat_toggle, net_app_staat_sturen

static int        _lt_nr = 0;          // uitgestelde tik op lampgroep (0 = geen)
static lamp_na_fn _lt_na = nullptr;

void lamp_tik_uitstellen(int nr, lamp_na_fn na) { _lt_nr = nr; _lt_na = na; }
bool lamp_tik_bezig() { return _lt_nr > 0; }
void lamp_tik_vergeet() { _lt_nr = 0; _lt_na = nullptr; }

void lamp_tik_los(int dx, int dy) {
    if (_lt_nr <= 0) return;
    int nr = _lt_nr; lamp_na_fn na = _lt_na;
    lamp_tik_vergeet();
    if (dx > 25 || dx < -25 || dy > 25 || dy < -25) return;   // geveegd: geen tik
    char naam[8]; snprintf(naam, sizeof(naam), "**IL_%d", nr);
    net_io_apparaat_toggle(naam);
    state_save();
    if (na) na();
}

// ─── Kleurmenu ────────────────────────────────────────────────────────────────
static int _lm_nr = 0;
static int _lm_scherm = -1;

#define LM_W  ((TFT_W - 40) < 420 ? (TFT_W - 40) : 420)
#define LM_H  210
#define LM_X  ((TFT_W - LM_W) / 2)
#define LM_Y  ((TFT_H - LM_H) / 2)
#define LM_KW ((LM_W - 3 * 14) / 2)        // breedte WIT/ROOD-knop
#define LM_KH 64
#define LM_KY (LM_Y + 74)
#define LM_SY (LM_Y + LM_H - 44)           // SLUITEN

bool lamp_menu_open() {
    if (_lm_nr > 0 && actief_scherm != _lm_scherm) _lm_nr = 0;   // ander scherm: menu vervalt
    return _lm_nr > 0;
}

void lamp_menu_open_voor(int nr) {
    if (nr < 1 || nr > LAMP_MAX) return;
    _lm_nr = nr; _lm_scherm = actief_scherm;
    lamp_menu_teken();
}

bool lamp_lang_indruk() {
    if (_lt_nr <= 0) return false;
    int nr = _lt_nr;
    lamp_tik_vergeet();
    lamp_menu_open_voor(nr);
    return true;
}

static void _lm_knop(int x, int y, int w, int h, const char* tekst, uint16_t kleur, bool gekozen) {
    tft.fillRoundRect(x, y, w, h, 8, gekozen ? C_SURFACE3 : C_SURFACE);
    tft.drawRoundRect(x, y, w, h, 8, gekozen ? C_CYAN : C_SURFACE3);
    if (gekozen) tft.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 7, C_CYAN);
    int r = h / 5;
    tft.fillCircle(x + 14 + r, y + h / 2, r, kleur);
    tft.setTextSize(2); tft.setTextColor(gekozen ? C_CYAN : C_TEXT);
    int tw = (int)strlen(tekst) * 12;
    int tx = x + 14 + 2 * r + ((w - 14 - 2 * r) - tw) / 2;
    tft.setCursor(tx, y + h / 2 - 7); tft.print(tekst);
}

void lamp_menu_teken() {
    if (!lamp_menu_open()) return;
    int nr = _lm_nr;
    tft.fillRoundRect(LM_X, LM_Y, LM_W, LM_H, 10, C_SURFACE2);
    tft.drawRoundRect(LM_X, LM_Y, LM_W, LM_H, 10, C_CYAN);
    char lbl[IO_NAAM_LEN + 8]; lamp_label(nr, lbl, sizeof(lbl));
    int maxch = (LM_W - 20) / 12;
    if ((int)strlen(lbl) > maxch && maxch > 0) lbl[maxch] = 0;
    tft.setTextSize(2); tft.setTextColor(C_CYAN);
    tft.setCursor(LM_X + 12, LM_Y + 12); tft.print(lbl);
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(LM_X + 12, LM_Y + 36); tft.print("Kleur voor alleen deze groep.");
    tft.setCursor(LM_X + 12, LM_Y + 50); tft.print("Andere hoofdkleur: alles weer gelijk.");
    bool rood = io_lamp_rood(nr);
    _lm_knop(LM_X + 14, LM_KY, LM_KW, LM_KH, "WIT", C_WHITE, !rood);
    _lm_knop(LM_X + 28 + LM_KW, LM_KY, LM_KW, LM_KH, "ROOD", C_LIGHT_ON_RED, rood);
    int bw = 120, bx = LM_X + (LM_W - bw) / 2;
    tft.fillRoundRect(bx, LM_SY, bw, 32, 6, C_SURFACE3);
    tft.drawRoundRect(bx, LM_SY, bw, 32, 6, C_CYAN);
    tft.setTextSize(1); tft.setTextColor(C_CYAN);
    tft.setCursor(bx + (bw - 7 * 6) / 2, LM_SY + 12); tft.print("SLUITEN");
}

bool lamp_menu_run(int x, int y) {
    if (!lamp_menu_open()) return true;
    int nr = _lm_nr;
    bool binnen = x >= LM_X && x < LM_X + LM_W && y >= LM_Y && y < LM_Y + LM_H;
    if (!binnen) { _lm_nr = 0; return true; }                       // naast het menu tikken = sluiten
    int bw = 120, bx = LM_X + (LM_W - bw) / 2;
    if (x >= bx && x < bx + bw && y >= LM_SY && y < LM_SY + 32) { _lm_nr = 0; return true; }
    if (y >= LM_KY && y < LM_KY + LM_KH) {
        int keuze = -1;
        if (x >= LM_X + 14 && x < LM_X + 14 + LM_KW) keuze = 0;
        else if (x >= LM_X + 28 + LM_KW && x < LM_X + 28 + 2 * LM_KW) keuze = 1;
        if (keuze >= 0) {
            io_lamp_kleur_zet(nr, keuze == 1);
            if (!lamp_aan[nr]) {   // een kleur kiezen = die groep ook aan
                char naam[8]; snprintf(naam, sizeof(naam), "**IL_%d", nr);
                net_io_apparaat_toggle(naam);
            }
            io_verlichting_update();
            net_app_staat_sturen();
            state_save();
            _lm_nr = 0;
            return true;
        }
    }
    return false;
}
