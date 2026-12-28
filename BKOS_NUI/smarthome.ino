// smarthome.ino — spraakbediening, fase 1 (zie smarthome.h). Alleen vaste opdrachten; de boordcomputer beslist.
// Bewust geen library-types in functiesignaturen (prototype-hoisting).
#include "smarthome.h"
#include "app_state.h"   // interieur_modus, INTERIEUR_*, state_save
#include "io.h"          // io_verlichting_update, io_apparaat_staat3, io_apparaat_gevonden
#include "bkos_net.h"    // net_app_staat_sturen, net_io_apparaat_toggle
#include "logboek.h"
#include <Preferences.h>

#ifdef ESP32

#define SH_TEKENS "abcdefghjkmnpqrstuvwxyz23456789"   // geen 0/o/1/i/l: makkelijk overtikken
#define SH_LEN    16

static bool _sh_geladen = false, _sh_aan = false;
static char _sh_sleutel[SH_LEN + 1] = "";
static uint8_t  _sh_fout_n = 0;      // foute sleutels in het lopende venster
static uint32_t _sh_fout_ms = 0;

static void _sh_laad() {
    if (_sh_geladen) return;
    _sh_geladen = true;
    Preferences p; p.begin("bkos_sh", true);
    _sh_aan = p.getBool("aan", false);
    String k = p.getString("k", "");
    p.end();
    if (k.length() == SH_LEN) strncpy(_sh_sleutel, k.c_str(), sizeof(_sh_sleutel));
}

static void _sh_bewaar() {
    Preferences p; p.begin("bkos_sh", false);
    p.putBool("aan", _sh_aan); p.putString("k", _sh_sleutel);
    p.end();
}

bool smarthome_is_aan() { _sh_laad(); return _sh_aan; }

void smarthome_nieuwe_sleutel() {
    _sh_laad();
    const int n = sizeof(SH_TEKENS) - 1;
    for (int i = 0; i < SH_LEN; i++) _sh_sleutel[i] = SH_TEKENS[esp_random() % n];
    _sh_sleutel[SH_LEN] = 0;
    _sh_bewaar();
    logboek_log("smarthome: nieuwe sleutel");
}

void smarthome_zet(bool aan) {
    _sh_laad();
    _sh_aan = aan;
    if (aan && !_sh_sleutel[0]) smarthome_nieuwe_sleutel();
    _sh_bewaar();
    logboek_log("smarthome: %s", aan ? "aan" : "uit");
}

const char* smarthome_sleutel() { _sh_laad(); return _sh_sleutel; }

bool smarthome_sleutel_ok(const char* k) {
    _sh_laad();
    if (!_sh_aan || !_sh_sleutel[0] || !k) return false;
    if (_sh_fout_n >= 5 && millis() - _sh_fout_ms < 60000UL) return false;   // na 5 fouten een minuut dicht
    if (millis() - _sh_fout_ms >= 60000UL) _sh_fout_n = 0;
    char s[SH_LEN + 2]; int j = 0;
    for (; *k; k++) {
        if (*k == '-' || *k == ' ') continue;
        if (j > SH_LEN) break;                           // te lang: telt als fout
        s[j++] = (char)tolower((unsigned char)*k);
    }
    uint8_t verschil = (j == SH_LEN) ? 0 : 1;
    for (int i = 0; i < SH_LEN; i++) verschil |= (uint8_t)((i < j ? s[i] : 0) ^ _sh_sleutel[i]);
    if (verschil) {
        if (!_sh_fout_n) _sh_fout_ms = millis();
        if (_sh_fout_n < 255) _sh_fout_n++;
        logboek_log("smarthome: foute sleutel (%u)", (unsigned)_sh_fout_n);
        return false;
    }
    return true;
}

int smarthome_opdracht(const char* c, const char* bron, char* uit, size_t n) {
    _sh_laad();
    if (!c) c = "";
    if (!_sh_aan) { snprintf(uit, n, "Smarthome staat uit op de boordcomputer."); return 403; }

    byte modus = 0xFF;
    if      (!strcmp(c, "licht-wit"))  modus = INTERIEUR_WIT;
    else if (!strcmp(c, "licht-rood")) modus = INTERIEUR_ROOD;
    else if (!strcmp(c, "licht-uit"))  modus = INTERIEUR_UIT;
    if (modus != 0xFF) {
        interieur_modus = modus;          // zelfde als de statusbalk op het hoofdscherm (interieur_cyclus)
        io_verlichting_update();
        net_app_staat_sturen();
        state_save();
        snprintf(uit, n, modus == INTERIEUR_UIT ? "Binnenlicht is uit." :
                         modus == INTERIEUR_WIT ? "Binnenlicht is wit." : "Binnenlicht is rood.");
        logboek_log("smarthome: %s (%s)", c, bron);
        return 200;
    }

    bool tv_aan = !strcmp(c, "tv-aan"), tv_uit = !strcmp(c, "tv-uit");
    if (tv_aan || tv_uit) {
        if (!io_apparaat_gevonden("**tv")) { snprintf(uit, n, "Er is geen tv aangesloten."); return 404; }
        byte s = io_apparaat_staat3("**tv");   // 0 uit, 1 deels, 2 aan (alleen uitgangen)
        // Alleen via de gewone wisselfunctie (slaat ingangen over, ook kanalen van andere computers).
        // Wisselen bij s>0 zet alles UIT, bij s==0 alles AAN: dus "aan" alleen vanuit helemaal uit.
        if (tv_uit && s > 0) net_io_apparaat_toggle("**tv");
        else if (tv_aan && s == 0) net_io_apparaat_toggle("**tv");
        else if (tv_aan && s == 1) { snprintf(uit, n, "De tv staat al deels aan."); return 409; }
        snprintf(uit, n, tv_aan ? "De tv is aan." : "De tv is uit.");
        logboek_log("smarthome: %s (%s)", c, bron);
        return 200;
    }
    snprintf(uit, n, "Onbekende opdracht.");
    return 400;
}

#else   // Pico: geen netwerkbediening
bool smarthome_is_aan() { return false; }
void smarthome_zet(bool) {}
void smarthome_nieuwe_sleutel() {}
const char* smarthome_sleutel() { return ""; }
bool smarthome_sleutel_ok(const char*) { return false; }
int smarthome_opdracht(const char*, const char*, char* uit, size_t n) { snprintf(uit, n, "Niet beschikbaar."); return 403; }
#endif
