#pragma once
// slot.h — elektrische sloten (0.2.261229.2). Zie slot_regels.h voor de naamgeving en de toegangsregels.
//
// Veiligheid:
//  - De fysieke uitgang van een slot volgt UITSLUITEND slot_dicht[] (io_drijf_hoog() vraagt slot_drijf()).
//    Welke andere code io_output[] van zo'n kanaal ook beschrijft (IO-tab van de webapp, paneelknop, Lua,
//    ESP-NOW-opdracht, IO-actie): het slot gaat er niet van open of dicht. Alleen slot_zet() en de
//    toegangscontrole hieronder veranderen een slot.
//  - Op de boordcomputer zelf (scherm, ook van een slave) werkt een slot altijd, zonder pincode.
//  - Een gekoppelde slave beslist niet zelf: hij vraagt het de master (ESP-NOW), de master stuurt de stand terug.
//  - Uitgang UIT = open: zonder stroom (lege accu, storing, firmware hangt in een herstart) is de toegang open.
#include <Arduino.h>
#include "slot_regels.h"
#include "platform.h"

// Slotcodes voor anderen (hash, toegangsregels, relay) alleen op de S3: de 4MB-platforms (WROOM/CYD) zitten
// qua flash aan hun grens. Daar werken de sloten zelf wel (scherm, hangslot, eigenaar in de webapp).
#define SLOT_CODES (PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD)

#define SLOT_NAAM_LEN     16
#define SLOT_TOEGANG_MAX  20
#define SLOT_PERSOON_LEN  16

extern bool slot_dicht[SLOT_MAX + 1];                  // 1..SLOT_MAX, gewenste stand (true = dicht)
extern char slot_naam[SLOT_MAX + 1][SLOT_NAAM_LEN];    // "" = "Slot N" (of "Slot" als er maar één is)

void slot_laden();                 // vroeg in hw_setup (na hw_io_setup + io_warm_herstel): stand + namen + toegang
bool slot_opslaan();               // stand + namen
void slot_loop();                  // GUI-kant, vaak: uitgangen bijwerken, voeler bewaken
int  slot_drijf(int kanaal);       // io_drijf_hoog(): -1 = geen slot-uitgang, anders 0/1 (fysiek niveau)
int  slot_uitgang_nr(int kanaal);  // slotnummer als dit kanaal een slot-UITGANG is, anders 0
int  slot_voeler_kanaal_nr(int kanaal);  // slotnummer als dit kanaal een voeler (INGANG) is, anders 0

bool slot_bestaat(int nr);         // er is (ergens in het netwerk) een uitgang voor dit slot
int  slot_aantal();
int  slot_nr_op(int i);            // i-de bestaande slot (oplopend)
void slot_label(int nr, char* buf, int len);
int  slot_voeler(int nr);          // -1 = geen voeler, 0 = meldt niet dicht, 1 = meldt dicht
bool slot_waarschuwing(int nr);    // moet dicht, voeler bevestigt al > 5 s niet
bool slot_ergens_waarschuwing();
int  slot_staat_alle();            // 0 = geen sloten, 1 = alles open, 2 = deels dicht, 3 = alles dicht
uint32_t slot_status_som();        // verandert als het hangslot in de statusbalk anders getekend moet worden

// Zonder toegangscontrole (boordcomputer zelf, eigenaar). nr 0 = alle sloten. `bron` komt in het logboek.
void slot_zet(int nr, bool dicht, const char* bron);
void slot_alle_wissel(const char* bron);   // kort tikken op het hangslot: iets open → alles dicht, anders alles open
bool slot_volgt_master();          // gekoppelde slave: de master beslist (en bewaart de pincodes)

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
// 5 = opslaan mislukt, 6 = ongeldige index, 7 = periode ongeldig.
int  slot_toegang_zet(int idx, const char* naam, const char* pin, const SlotRegel* r, char* pin_uit, size_t pin_uit_n);
bool slot_toegang_wis(int idx);
const char* slot_toegang_fout_tekst(int fout);
void slot_toegang_omschrijving(int idx, char* buf, size_t n);   // "ALTIJD, alle sloten" / "PERIODE tot 3 jan 18:00" ...

// Pincode controleren met blokkade bij foute pogingen. id = apparaat (pin_bewaking.h).
// Geeft de index in slot_toegang[] terug, of -1 (fout, *wacht_s > 0 = geblokkeerd, nog zoveel seconden).
int  slot_pin_controle(const uint8_t id[6], const char* pin, uint32_t* wacht_s);
// Actie met een (al gecontroleerde) toegang: nr 0 = alle sloten waar deze code bij mag.
// Geeft 0 (gelukt) of een SLOT_R_*-reden terug (bij nr 0: OK als er minstens één slot geschakeld is).
int  slot_toegang_actie(int idx, int nr, bool dicht, const char* via);

// JSON voor de webapp. idx = -1: eigenaar (alle sloten), anders alleen de sloten van die toegang.
void slot_json(String& s, int idx);
void slot_toegang_json(String& s);   // beheerlijst (eigenaar)

// Datum/tijd op het toestel: "DDMMUUMM" → unix-tijd (0 = ongeldig of klok onbekend); en terug als tekst.
uint32_t slot_tijd_invoer(const char* ddmmuumm);
void     slot_tijd_tekst(uint32_t t, char* buf, size_t n);   // "31-12 14:30"

// Relay-route /slot (BKOS Online, zonder Google-account): l-frame uit bkos_online.ino.
// actie 'o' = open, 'd' = dicht, anders alleen opvragen. Geeft een HTTP-achtige code (200/403/409/429/503)
// en in `uit` de JSON voor de gast (zelfde vorm als slot_json, of {"t":"slot_fout","m":...}).
int  slot_online_opdracht(const char* pin, int nr, char actie, String& uit);

// ─── Synchronisatie met de andere boordcomputers (io_deel.ino → hier) ───────
void slot_deel_ontvang(int peer_idx, const uint8_t* data, int len);
void slot_deel_loop(bool master, bool slave_ok);
