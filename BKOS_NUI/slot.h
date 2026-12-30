#pragma once
// slot.h — elektrische sloten (0.2.261229.2; deuren + zones + modi vanaf 0.2.261230.2).
// Zie slot_regels.h voor de naamgeving en de regels, docs/SLOT.md voor het model.
//
// Model in het kort:
//  - Elke uitgang met een slotnaam (**SLOT, **SLOT_<n>) is een eigen DEUR (of luik): eigen naam, eigen stand.
//    Het nummer is de ZONE: zonder nummer = zone 0 = algemene toegang, met nummer = een ruimte (slaapkamer, bakskist).
//  - Boordcomputers (scherm, ook van een slave) openen zonder pincode: zone 0, de zones van die computer, en
//    afhankelijk van de modus (STANDAARD / PROFIEL / ALLE TOEGANG) meer. Buiten die zones: pincode
//    (6-cijferige gebruikerscode, of de 4-cijferige pincode van de eigenaar = alle zones). Afsluiten mag altijd.
//  - Eigenaar (pincode, BKOS Online als eigenaar, webapp als eigenaar): alles.
//
// Veiligheid:
//  - De fysieke uitgang van een slot volgt UITSLUITEND de slotstand van dit apparaat (io_drijf_hoog() vraagt
//    slot_drijf()). Welke andere code io_output[] van zo'n kanaal ook beschrijft (IO-tab van de webapp,
//    paneelknop, Lua, ESP-NOW-opdracht, IO-actie): het slot gaat er niet van open of dicht.
//  - De master beslist (en bewaart codes, modus en zones). Een slave vraagt het de master en beslist zelf
//    alleen als de master 30 s niets van zich laat horen (dan: alleen zijn eigen deuren, met de laatst bekende
//    zones/modus of de pincode van de eigenaar).
//  - Uitgang UIT = open: zonder stroom (lege accu, storing, firmware hangt in een herstart) is de toegang open.
#include <Arduino.h>
#include "slot_regels.h"
#include "platform.h"

// SLOT_ZONES (alle ESP32, ook WROOM/CYD): zones per computer, modi volgen en wisselen, zonenamen, code of pincode
// intikken op het scherm. Een klein scherm in een kamer opent zo zonder code de zones die de eigenaar aan zijn
// computer toewees (koppelen op de master of in de webapp). Als master/zelfstandig gedraagt een klein bord zich als ALLE TOEGANG.
// SLOT_CODES (alleen de S3): codes (6 cijfers) bewaren en controleren, profielen, beheerschermen ZONES/CODES,
// relay-gastenpagina. Een klein bord stuurt een ingetikte code door naar de master.
#define SLOT_ZONES (PLATFORM_ESP32)
#define SLOT_CODES (PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD)
#define SLOT_CZ_AUTO 0x80000000ul   // slot_comp_zones[c]: nog niet ingesteld (= geen eigen zones, alleen zone 0)

#define SLOT_DEUR_MAX     24
#define SLOT_NAAM_LEN     16
#define SLOT_TOEGANG_MAX  20
#define SLOT_PERSOON_LEN  16
#define SLOT_COMP_MAX     9      // = IO_DEEL_MAX_COMP
#define SLOT_PROF_GEEN     -1
#define SLOT_PROF_EIGENAAR -2

// Uitkomst van een actie vanaf het scherm (slot_scherm_zet / slot_modus_scherm)
#define SLOT_U_OK        0
#define SLOT_U_PIN       1   // (een deel) mag deze computer niet openen zonder pincode
#define SLOT_U_CODE_FOUT 2
#define SLOT_U_WACHT     3   // te veel foute codes: even wachten
#define SLOT_U_REDEN     4   // code klopt, maar geldt niet (reden = SLOT_R_*)
#define SLOT_U_BEZIG     5   // aan de master gevraagd: antwoord volgt (slot_antwoord)
#define SLOT_U_NIET      6   // kan hier niet (bv. modus wijzigen op een toestel zonder zones)

struct SlotDeur {
    uint8_t comp;    // computernummer waar de uitgang zit (0xFF = vrije plek)
    uint8_t idx;     // kanaalindex op die computer
    uint8_t zone;    // 0..SLOT_ZONE_MAX
    uint8_t dicht;   // gewenste stand
    uint8_t aanw;    // nu in het netwerk aanwezig (niet bewaard)
    char    naam[SLOT_NAAM_LEN];
};
extern SlotDeur* slot_deur;          // [SLOT_DEUR_MAX], deur-id = index + 1

void slot_laden();                 // vroeg in hw_setup (na hw_io_setup + io_warm_herstel)
bool slot_opslaan();
void slot_loop();                  // GUI-kant, vaak: tabel bijwerken, uitgangen, voeler bewaken
int  slot_drijf(int kanaal);       // io_drijf_hoog(): -1 = geen slot-uitgang, anders 0/1 (fysiek niveau)
bool slot_is_uitgang(int kanaal);  // kanaal is een slot-UITGANG (generieke bediening overslaan)
int  slot_deur_van_kanaal(int kanaal);   // deur-id van een slot-uitgang (0 = (nog) niet in de tabel)

int  slot_aantal();                // aanwezige deuren
int  slot_id_op(int i);            // i-de aanwezige deur (oplopend id), 0 = geen
bool slot_bestaat(int id);
bool slot_is_dicht(int id);
int  slot_zone(int id);
void slot_label(int id, char* buf, int len);
void slot_zone_label(int zone, char* buf, int len);   // "algemeen" / eigen naam / "zone 2"
int  slot_voeler(int id);          // -1 = geen voeler, 0 = meldt niet dicht, 1 = meldt dicht
bool slot_waarschuwing(int id);    // moet dicht, voeler bevestigt al > 5 s niet
bool slot_ergens_waarschuwing();
int  slot_staat_alle();            // 0 = geen sloten, 1 = alles open, 2 = deels dicht, 3 = alles dicht
uint32_t slot_status_som();        // verandert als het hangslot of het overzicht anders getekend moet worden
bool slot_volgt_master();          // gekoppelde slave: de master beslist (en bewaart de pincodes)

// Zonder toegangscontrole (eigenaar, spraak = alleen dicht). id 0 = alle deuren. `bron` komt in het logboek.
void slot_zet(int id, bool dicht, const char* bron);

// Vanaf het scherm van dit apparaat (een boordcomputer): volgens modus + zones. pin "" = zonder code.
// overgeslagen (mag null): deuren die zonder code niet open mochten. Geeft SLOT_U_* terug.
int  slot_scherm_zet(int id, bool dicht, const char* pin, const char* bron, int* overgeslagen, int* reden, uint32_t* wacht);
int  slot_alle_wissel(const char* bron, int* overgeslagen);   // kort tikken op het hangslot
int  slot_staat_zones(uint32_t zones);   // als slot_staat_alle, alleen deuren in deze zones (bit z = zone z)
bool slot_waarschuwing_zones(uint32_t zones);
int  slot_zones_zet(uint32_t zones, int dicht, const char* bron, int* overgeslagen);   // 1 dicht, 0 open, -1 wissel (slotknoppen)
// Slotknop (0.2.261230.9): één deur (id > 0) of alle deuren in `zones` (id 0), met of zonder code. Openen met een
// code opent alles van de knop waar de code (of de pincode van de eigenaar) toegang toe geeft. Zelfde uitkomsten
// als slot_scherm_zet; een slave stuurt de zones mee naar de master.
int  slot_knop_zet(uint32_t zones, int id, bool dicht, const char* pin, const char* bron, int* overgeslagen, int* reden, uint32_t* wacht);
bool slot_knop_direct(uint32_t zones, int id);   // alles van deze knop gaat zonder code open (lampje groen)
void slot_zones_zet_eigenaar(uint32_t zones, int dicht, const char* bron);   // idem, eigenaar (webapp): geen zone-/codecontrole
#define SLOT_ZONES_ALLE 0xFFFFFFFFul   // alle zones = hele boot
int  slot_eigen_comp();               // computernummer zoals het slot het gebruikt (ook als de koppeling even weg is)
bool slot_scherm_mag_open(int id);   // mag deze computer deze deur nu zonder code openen?
// Antwoord van de master op een vraag van dit (slave-)scherm. true = nieuw antwoord (eenmalig).
bool slot_antwoord(int* uitkomst, int* reden, uint32_t* wacht, int* overgeslagen);

// ─── Modi, zones en profiel (master; op WROOM/CYD vast ALLE TOEGANG) ────────
extern uint8_t  slot_modus;                      // SLOT_M_*
extern int      slot_profiel;                    // SLOT_PROF_* of index in slot_toegang[]
extern uint32_t slot_comp_zones[SLOT_COMP_MAX];  // zones per boordcomputer (zone 0 telt altijd); SLOT_CZ_AUTO = niet ingesteld
uint32_t slot_comp_zones_eff(int comp);          // zones die die computer zonder code opent (niet ingesteld: geen)
bool     slot_comp_zones_auto(int comp);         // nog niet ingesteld door de eigenaar
int      slot_modus_eff();                       // modus zoals dit toestel hem toepast (klein bord als master: ALLES)
uint32_t slot_profiel_zones();                   // zones die het profiel nu mag openen
void     slot_profiel_naam(char* buf, size_t n);
int      slot_modus_zet(int modus, int profiel, const char* bron);     // eigenaar (webapp/online/beheer), master
int      slot_modus_scherm(int modus, const char* eig_pin, const char* prof_pin);   // scherm: SLOT_U_*
bool     slot_comp_zones_zet(int comp, uint32_t zones);
bool     slot_deur_naam_zet(int id, const char* naam);
bool     slot_zone_naam_zet(int zone, const char* naam);
uint32_t slot_zones_in_gebruik();                // zones met minstens één deur (+ zone 0 als er een deur is)

// ─── Toegang voor anderen (pincode van 6 cijfers) ───────────────────────────
struct SlotToegang {
    char      naam[SLOT_PERSOON_LEN];
    uint8_t   zout[8];
    uint8_t   hash[32];
    SlotRegel r;
    uint32_t  laatst;    // laatst gebruikt (unix-tijd, 0 = nooit / tijd onbekend)
};
extern SlotToegang* slot_toegang;
extern int          slot_toegang_cnt;

// Nieuwe toegang (idx < 0) of wijzigen. pin "" = bij nieuw een willekeurige code maken, bij wijzigen de oude houden.
// pin_uit krijgt de (nieuwe) code terug, alleen nu: daarna is hij alleen nog als hash bewaard.
// Geeft 0 terug of een foutcode: 1 = vol, 2 = pin geen 6 cijfers, 3 = pin te makkelijk, 4 = pin al in gebruik,
// 5 = opslaan mislukt, 6 = ongeldige index, 7 = periode ongeldig, 8 = niet op dit toestel.
int  slot_toegang_zet(int idx, const char* naam, const char* pin, const SlotRegel* r, char* pin_uit, size_t pin_uit_n);
bool slot_toegang_wis(int idx);
const char* slot_toegang_fout_tekst(int fout);
void slot_toegang_omschrijving(int idx, char* buf, size_t n);   // "altijd, alle zones" / "31-12 14:00 t/m ..., zone 2"

// Pincode controleren met blokkade bij foute pogingen. id = apparaat (pin_bewaking.h).
// Geeft de index in slot_toegang[] terug, of -1 (fout, *wacht_s > 0 = geblokkeerd, nog zoveel seconden).
int  slot_pin_controle(const uint8_t id[6], const char* pin, uint32_t* wacht_s);
// Actie met een (al gecontroleerde) toegang: id 0 = alle deuren in de zones van deze code.
// Geeft 0 (gelukt) of een SLOT_R_*-reden terug (bij id 0: OK als er minstens één deur geschakeld is).
int  slot_toegang_actie(int idx, int id, bool dicht, const char* via);

// JSON voor de webapp. idx = -1: eigenaar (alle deuren + modus), anders alleen de deuren in de zones van die toegang.
void slot_json(String& s, int idx);
void slot_toegang_json(String& s);   // beheer (eigenaar): codes, zones, computers, modus

// Datum/tijd op het toestel: "DDMMUUMM" → unix-tijd (0 = ongeldig of klok onbekend); en terug als tekst.
uint32_t slot_tijd_invoer(const char* ddmmuumm);
void     slot_tijd_tekst(uint32_t t, char* buf, size_t n);   // "31-12 14:30"

// Relay-route /slot (BKOS Online, zonder Google-account): l-frame uit bkos_online.ino. nr = deur-id (0 = alle).
// actie 'o' = open, 'd' = dicht, anders alleen opvragen. Geeft een HTTP-achtige code (200/403/409/429/503)
// en in `uit` de JSON voor de gast (zelfde vorm als slot_json, of {"t":"slot_fout","m":...}).
int  slot_online_opdracht(const char* pin, int nr, char actie, String& uit);

// ─── Synchronisatie met de andere boordcomputers (io_deel.ino → hier) ───────
void slot_deel_ontvang(int peer_idx, const uint8_t* data, int len);
void slot_deel_loop(bool master, bool slave_ok);
