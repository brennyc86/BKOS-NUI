// smarthome.ino — spraakbediening (zie smarthome.h). Gesproken zinnen; de boordcomputer beslist.
// Bewust geen library-types in functiesignaturen (prototype-hoisting).
#include "smarthome.h"
#include "app_state.h"   // interieur_modus, INTERIEUR_*, state_save
#include "io.h"          // io_verlichting_update, io_apparaat_staat3, io_apparaat_gevonden
#include "bkos_net.h"    // net_app_staat_sturen, net_io_apparaat_toggle
#include "logboek.h"
#include "lamp.h"        // lamp_aan, lamp_label, LAMP_MAX
#include "io_deel.h"     // io_totaal
#include "smarthome_zin.h"
#include "slot.h"        // sloten: via spraak alleen afsluiten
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

// ─── Welke uitgangen mogen via spraak ────────────────────────────────────────
// Systeemuitgangen (vaarmodus-relais, navigatie- en binnenverlichting) stuurt de boordcomputer zelf; die
// nooit los (ingangen sowieso nooit). Elke andere uitgang mag standaard; per uitgang uit te zetten in
// IO CONFIG → VIA SPRAAK. De uitgangen die NEE staan, staan per naam in "lst" (";naam=0;").
// (Tot 0.2.261228 was er ook een lijst "kritieke" namen die standaard NEE stond; die is weg. Een oude
// ";naam=1;" uit die tijd telt gewoon als JA.)
static String _sh_lst;   // ";naam=0;" (namen zonder **, klein, zonder spaties)
static bool   _sh_lst_geladen = false;

static void _sh_naam_vorm(const char* naam, char* uit, size_t n) {   // zonder ** en E_, klein, zonder spaties
    while (*naam == ' ') naam++;
    if (naam[0] == '*' && naam[1] == '*') naam += 2;
    char b[48]; shz_normaal(naam, b, sizeof(b));
    size_t j = 0;
    for (const char* p = b; *p && j + 1 < n; p++) if (*p != ' ') uit[j++] = *p;
    uit[j] = 0;
}

bool smarthome_uitgang_systeem(const char* naam) {
    if (!naam) return true;
    while (*naam == ' ') naam++;
    static const char* const SYS[] = { "**L_", "**IL_", "**haven", "**zeilen", "**motor", "**anker", "**SLOT", 0 };
    for (const char* const* s = SYS; *s; s++) if (!strncasecmp(naam, *s, strlen(*s))) return true;
    return false;
}

static void _sh_lst_laad() {
    if (_sh_lst_geladen) return;
    _sh_lst_geladen = true;
    Preferences p; p.begin("bkos_sh", true); _sh_lst = p.getString("lst", ""); p.end();
}

bool smarthome_uitgang_mag(const char* naam) {
    if (smarthome_uitgang_systeem(naam)) return false;
    _sh_lst_laad();
    char v[24]; _sh_naam_vorm(naam, v, sizeof(v));
    if (!v[0]) return false;
    String k = String(";") + v + "=";
    int i = _sh_lst.indexOf(k);
    if (i >= 0) return _sh_lst.charAt(i + k.length()) != '0';
    return true;
}

void smarthome_uitgang_zet(const char* naam, bool mag) {
    if (smarthome_uitgang_systeem(naam)) return;
    _sh_lst_laad();
    char v[24]; _sh_naam_vorm(naam, v, sizeof(v));
    if (!v[0]) return;
    String k = String(";") + v + "=";
    int i = _sh_lst.indexOf(k);
    if (i >= 0) _sh_lst.remove(i, k.length() + 1);            // ";naam=x" weg (de ; erna blijft staan)
    if (_sh_lst == ";") _sh_lst = "";
    if (!mag) {                                                // alleen de uitgangen die NEE staan bewaren
        if (!_sh_lst.length()) _sh_lst = ";";
        _sh_lst += String(v) + "=0;";
    }
    if (_sh_lst.length() > 900) return;                         // NVS-waarde begrensd houden
    Preferences p; p.begin("bkos_sh", false); p.putString("lst", _sh_lst); p.end();
}

// ─── Opdrachten uitvoeren ─────────────────────────────────────────────────────
static const char* const SH_ACTIE_WOORD[] = { "", "aan", "uit", "wit", "rood" };

static void _sh_label(const char* naam, char* uit, size_t n) {   // "**E_dek" → "Dek", "**tv" → "Tv"
    while (*naam == ' ') naam++;
    if (naam[0] == '*' && naam[1] == '*') naam += 2;
    if ((naam[0] == 'E' || naam[0] == 'e') && naam[1] == '_') naam += 2;
    size_t j = 0;
    for (; *naam && j + 1 < n; naam++) uit[j++] = (*naam == '_') ? ' ' : *naam;
    while (j && uit[j - 1] == ' ') j--;
    uit[j] = 0;
    if (uit[0] >= 'a' && uit[0] <= 'z') uit[0] -= 32;
}

// Bestaande lampgroepen 1..99 (ergens in het netwerk een **IL_wit<N>/**IL_rood<N>), als bits.
static void _sh_lampen(uint8_t* bits) {
    memset(bits, 0, 13);
    int n = io_totaal();
    for (int k = 0; k < n; k++) { int nr = io_il_kanaal_lamp_nr(k); if (nr > 0 && nr <= LAMP_MAX) bits[nr >> 3] |= 1 << (nr & 7); }
}
static bool _sh_bit(const uint8_t* b, int nr) { return (b[nr >> 3] >> (nr & 7)) & 1; }

static void _sh_lamp_zet(int nr, bool aan) {
    char nm[12]; snprintf(nm, sizeof(nm), "**IL_%d", nr);
    if ((io_apparaat_staat3(nm) > 0) != aan) net_io_apparaat_toggle(nm);
}

static void _sh_klaar(const char* zin, const char* bron) {
    io_verlichting_update();
    net_app_staat_sturen();
    state_save();
    scherm_bouwen = true;
    logboek_log("smarthome: %.60s (%s)", zin, bron);
}

int smarthome_opdracht(const char* c, const char* bron, char* uit, size_t n) {
    _sh_laad();
    if (!c) c = "";
    if (!_sh_aan) { snprintf(uit, n, "Smarthome staat uit op de boordcomputer."); return 403; }
    ShZin z; shz_ontleed(c, &z);   // vaste opdrachten van fase 1 ("licht-wit", "tv-aan") zijn gewoon zinnen
    const char* aw = SH_ACTIE_WOORD[z.actie];

    // 0) Sloten (0.2.261229.2): spraak mag een slot alleen AFSLUITEN, nooit openen. Een spraakopdracht is
    //    niet aan een persoon gebonden (wie de telefoon/speaker hoort of de spraaksleutel heeft, praat mee)
    //    en wordt niet bevestigd; openen kan met een slotcode in de webapp of op de boordcomputer zelf.
    if (z.slot && slot_aantal() > 0) {
        if (z.slot_open || z.actie == SHZ_UIT) {
            snprintf(uit, n, "Een slot openen kan niet met spraak. Gebruik de webapp met je slotcode, of de boordcomputer.");
            return 403;
        }
        int nr = 0;
        if (z.rest[0]) {   // "voordeur afsluiten": deur met die naam (of een zone met die naam: alle deuren daarvan)
            int zone = -1;
            for (int i = 0; i < SLOT_DEUR_MAX && !nr; i++) {
                int k = slot_id_op(i); if (!k) break;
                char lbl[SLOT_NAAM_LEN + 8]; slot_label(k, lbl, sizeof(lbl));
                if (shz_naam_gelijk(z.rest, lbl)) nr = k;
            }
#if SLOT_CODES
            for (int zz = 0; zz <= SLOT_ZONE_MAX && !nr && zone < 0; zz++) {
                char zl[SLOT_NAAM_LEN]; slot_zone_label(zz, zl, sizeof(zl));
                if (((slot_zones_in_gebruik() >> zz) & 1) && shz_naam_gelijk(z.rest, zl)) zone = zz;
            }
#endif
            if (!nr && zone < 0) { snprintf(uit, n, "Ik ken geen slot dat %s heet.", z.rest); return 404; }
            if (zone >= 0) {
                char bron2[32]; snprintf(bron2, sizeof(bron2), "spraak (%s)", bron ? bron : "?");
                for (int i = 0; i < SLOT_DEUR_MAX; i++) { int k = slot_id_op(i); if (!k) break; if (slot_zone(k) == zone) slot_zet(k, true, bron2); }
                _sh_klaar(c, bron);
                char zl[SLOT_NAAM_LEN]; slot_zone_label(zone, zl, sizeof(zl));
                snprintf(uit, n, "%s gaat op slot.", zl);
                return 200;
            }
        }
        char bron2[32]; snprintf(bron2, sizeof(bron2), "spraak (%s)", bron ? bron : "?");
        slot_zet(nr, true, bron2);
        _sh_klaar(c, bron);
        if (nr) { char lbl[SLOT_NAAM_LEN + 8]; slot_label(nr, lbl, sizeof(lbl)); snprintf(uit, n, "%s gaat op slot.", lbl); }
        else snprintf(uit, n, "Alle sloten gaan op slot.");
        return 200;
    }

    // 1) Vaarmodus: "vaarmodus zeilen", "haven", "op de motor varen", "vaarmodus automatisch"
    if (z.modus >= 0 && (z.modus_woord || z.actie == SHZ_GEEN)) {
        if (z.modus == SHZ_MODUS_AUTO) {
            vaarmodus_auto = true;
            _sh_klaar(c, bron);
            snprintf(uit, n, "De vaarmodus wisselt weer automatisch.");
            return 200;
        }
        static const char* const MN[] = { "haven", "zeilen", "motor", "anker" };
        if (!(boot_actieve_cat()->vaarmodi & (1 << z.modus))) {
            snprintf(uit, n, "Deze boot heeft geen vaarmodus %s.", MN[z.modus]);
            return 404;
        }
        if (vaar_modus != (byte)z.modus) { vaar_modus = (byte)z.modus; licht_cfg_idx = 0; }
        _sh_klaar(c, bron);
        snprintf(uit, n, "Vaarmodus is nu %s.", MN[z.modus]);
        return 200;
    }
    if (z.actie == SHZ_GEEN) {
        if (!z.rest[0] && !z.licht) snprintf(uit, n, "Dat heb ik niet verstaan.");
        else snprintf(uit, n, "Zeg erbij: aan, uit, wit of rood.");
        return 400;
    }

    uint8_t lampen[13]; _sh_lampen(lampen);
    bool hoofd = io_hoofdverlichting_aanwezig();
    bool kleur = (z.actie == SHZ_WIT || z.actie == SHZ_ROOD);

    // 2) Alle binnenlampen: "lampen uit", "alle verlichting rood", "licht wit"
    if (!z.rest[0] && (z.licht || z.alles)) {
        bool iets = hoofd;
        for (int nr = 1; nr <= LAMP_MAX && !iets; nr++) iets = _sh_bit(lampen, nr);
        if (!iets) { snprintf(uit, n, "Er zijn geen binnenlampen ingesteld."); return 404; }
        bool aan = z.actie != SHZ_UIT;
        if (kleur) { interieur_modus = (z.actie == SHZ_ROOD) ? INTERIEUR_ROOD : INTERIEUR_WIT; io_lamp_kleur_wis(); }
        else if (!aan) interieur_modus = INTERIEUR_UIT;
        else if (interieur_modus == INTERIEUR_UIT) interieur_modus = INTERIEUR_AUTO;
        io_verlichting_update();   // eerst de kleur, dan pas de groepen aan
        for (int nr = 1; nr <= LAMP_MAX; nr++) if (_sh_bit(lampen, nr)) _sh_lamp_zet(nr, aan);
        _sh_klaar(c, bron);
        snprintf(uit, n, "Alle binnenlampen zijn %s.", aw);
        return 200;
    }
    if (!z.rest[0]) { snprintf(uit, n, "Wat moet er %s? Zeg bijvoorbeeld: lampen salon %s.", aw, aw); return 400; }

    // 3) Eén lampgroep bij naam: "lampen salon rood", "vooronder aan", "lamp 3 uit"
    for (int nr = 1; nr <= LAMP_MAX; nr++) {
        if (!_sh_bit(lampen, nr)) continue;
        char lbl[IO_NAAM_LEN + 8], getal[4];
        lamp_label(nr, lbl, sizeof(lbl));
        snprintf(getal, sizeof(getal), "%d", nr);
        if (!shz_naam_gelijk(z.rest, lbl) && strcmp(z.rest, getal)) continue;
        // Kleur per lampgroep: alleen deze groep (de rest blijft zoals hij is). Wisselt later de hoofdkleur,
        // dan is alles weer gelijk (io.ino).
        if (kleur) io_lamp_kleur_zet(nr, z.actie == SHZ_ROOD);
        _sh_lamp_zet(nr, z.actie != SHZ_UIT);
        _sh_klaar(c, bron);
        snprintf(uit, n, "%s is %s.", lbl, aw);
        return 200;
    }

    // 4) Een uitgang bij naam: "tv aan", "usb uit", "omvormer aan", "deklicht uit"
    int nk = io_totaal();
    const char* naam = nullptr;
    for (int k = 0; k < nk && !naam; k++) {
        if (io_richting[k] == IO_RICHTING_IN) continue;   // ingangen nooit
        if (smarthome_uitgang_systeem(io_namen[k])) continue;
        if (shz_naam_gelijk(z.rest, io_namen[k])) naam = io_namen[k];
    }
    if (!naam) {
        for (int k = 0; k < nk; k++) {   // wel bekend, maar een ingang of door BKOS zelf gestuurd
            if (!shz_naam_gelijk(z.rest, io_namen[k])) continue;
            char l2[IO_NAAM_LEN + 2]; _sh_label(io_namen[k], l2, sizeof(l2));
            if (io_richting[k] == IO_RICHTING_IN) snprintf(uit, n, "%s is een ingang. Die kan ik alleen aflezen, niet schakelen.", l2);
            else snprintf(uit, n, "%s regelt de boordcomputer zelf. Zeg bijvoorbeeld: lampen aan, of vaarmodus haven.", l2);
            return 403;
        }
        snprintf(uit, n, z.licht ? "Ik ken geen lampen %s." : "Ik ken geen %s op deze boot.", z.rest);
        return 404;
    }
    char lbl[IO_NAAM_LEN + 2]; _sh_label(naam, lbl, sizeof(lbl));
    if (kleur) { snprintf(uit, n, "%s kan alleen aan of uit.", lbl); return 400; }
    // Schakelen gaat op naam-begin (zoals de paneelknoppen): elke uitgang die meeschakelt moet mogen.
    for (int k = 0; k < nk; k++) {
        if (io_richting[k] == IO_RICHTING_IN || !io_naam_match(k, naam)) continue;
        if (!smarthome_uitgang_mag(io_namen[k])) {   // ook een systeemuitgang die toevallig meeschakelt: nooit
            char l2[IO_NAAM_LEN + 2]; _sh_label(io_namen[k], l2, sizeof(l2));
            snprintf(uit, n, "%s staat uit voor spraak. Dat kun je aanzetten bij de uitgang in IO CONFIG (VIA SPRAAK).", l2);
            logboek_log("smarthome: geweigerd %s (%s)", io_namen[k], bron);
            return 403;
        }
    }
    byte s = io_apparaat_staat3(naam);   // 0 uit, 1 deels, 2 aan
    if (z.actie == SHZ_UIT && s > 0) net_io_apparaat_toggle(naam);
    if (z.actie == SHZ_AAN && s < 2) {
        if (s == 1) net_io_apparaat_toggle(naam);   // deels aan: eerst alles uit, dan alles aan
        net_io_apparaat_toggle(naam);
    }
    _sh_klaar(c, bron);
    snprintf(uit, n, "%s is %s.", lbl, aw);
    return 200;
}

#else   // Pico: geen netwerkbediening
bool smarthome_is_aan() { return false; }
void smarthome_zet(bool) {}
void smarthome_nieuwe_sleutel() {}
const char* smarthome_sleutel() { return ""; }
bool smarthome_sleutel_ok(const char*) { return false; }
int smarthome_opdracht(const char*, const char*, char* uit, size_t n) { snprintf(uit, n, "Niet beschikbaar."); return 403; }
bool smarthome_uitgang_systeem(const char*) { return true; }
bool smarthome_uitgang_mag(const char*) { return false; }
void smarthome_uitgang_zet(const char*, bool) {}
#endif
