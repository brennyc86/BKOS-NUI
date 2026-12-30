#pragma once
// Kamerpaneel (0.2.261230.6): het HAVEN-dashboard heeft twee standen, te wisselen met de knop
// KAMER | HUIS in de statusbalk.
//   HUIS  = alles in de boot: alle lampgroepen + de huispaneel-knoppen + alle sloten. Gelijk op alle
//           schermen (de master is leidend voor de huispaneel-lijst, zie io_deel.ino).
//   KAMER = de ruimte waar DIT scherm staat. Per scherm apart in te stellen (bewaard op het scherm zelf):
//           welke lampgroepen en apparaten erbij horen. De sloten van de kamer volgen uit de zones die de
//           eigenaar aan deze computer gaf (docs/SLOT.md): deuren in die zones, zone 0 (algemeen) niet.
// Elke computer stuurt zijn kamerpaneel via de master rond, zodat de webapp (BKOS Offline) en de app
// (BKOS Online) het kamerpaneel van elke kamer kunnen tonen.
// Bewust een .cpp (geen Arduino-prototypegenerator): eigen types in functiesignaturen zijn hier veilig.
#include <Arduino.h>
#include "platform.h"
#include "hw_io.h"   // IO_NAAM_LEN

#define KP_APP_MAX     12
#define KP_LAMP_BYTES  13   // lampgroep nr 1..99 → bit nr-1

struct KamerPaneel {
    uint8_t ingesteld;              // 0 = nog niet ingesteld (dan alleen de sloten van de kamer)
    uint8_t ov;                     // OVERIGE LAMPEN (ongenummerde **IL_wit/**IL_rood) hoort bij deze kamer
    uint8_t lamp[KP_LAMP_BYTES];
    char    app[KP_APP_MAX][IO_NAAM_LEN];   // "" = leeg
};

extern KamerPaneel kamer_eigen;     // het kamerpaneel van dit scherm
extern bool        kamer_modus;     // dit scherm toont nu het kamerpaneel (anders het huispaneel)

void kamer_laden();
bool kamer_opslaan();
void kamer_modus_zet(bool kamer);   // wisselknop; onthouden per scherm

const KamerPaneel* kamer_van(int comp);   // -1 of eigen nummer = eigen; nullptr = (nog) onbekend
bool kamer_lamp(const KamerPaneel* k, int nr);
void kamer_lamp_zet(KamerPaneel* k, int nr, bool aan);
int  kamer_app_aantal(const KamerPaneel* k);
const char* kamer_app_naam(const KamerPaneel* k, int i);   // i-de gevulde knop
bool kamer_app_heeft(const KamerPaneel* k, const char* naam);
bool kamer_app_zet(KamerPaneel* k, const char* naam, bool aan);   // false = vol
uint32_t kamer_slot_zones(int comp);   // -1 = eigen: zones (bit z) waarvan de sloten bij deze kamer horen

// Kandidaten voor het instelscherm: apparaten (uitgangen met een **-naam, geen lamp of slot), uniek op naam
int  kamer_kandidaat_aantal();
const char* kamer_kandidaat_naam(int i);

// Netwerk (io_deel.ino roept dit aan)
void kamer_deel_loop(bool master);
void kamer_deel_ontvang(int peer_idx, const uint8_t* d, int len);
void kamer_deel_wis();

// Webapp: {"t":"kamers",...} met per bekende computer zijn kamer (lampen, apparaten met stand, slotzones)
void kamer_json(String& s);
// Webapp: apparaat i van het kamerpaneel van computer c schakelen; niveau = webapp-niveau van de aanvrager.
// Geeft false als het niveau te laag is.
bool kamer_web_toggle(int comp, int i, int niveau);
