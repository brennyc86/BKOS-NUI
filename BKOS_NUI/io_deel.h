#pragma once
// io_deel — gedeelde IO tussen master en slaves (0.2.261129.3)
//
// Elke computer stuurt UITSLUITEND zijn eigen modules aan (io_cyclus, indices 0..io_zichtbaar()-1),
// met zijn eigen namen en instellingen. De kanalen van de andere computers staan als kopie in
// dezelfde io_output/io_input/io_namen/io_richting-arrays, direct ACHTER de eigen kanalen
// (indices io_ext_basis .. io_ext_basis+io_ext_cnt-1). io_zichtbaar() reikt nooit tot in dat
// gebied (zie de begrenzing daar), dus io_cyclus drijft nooit een kanaal van een andere computer.
//
// Schakelen van zo'n kopie gaat als opdracht naar de computer waar het kanaal fysiek zit (via de
// master), en die past zijn eigen veiligheidsregels toe (ingang nooit als uitgang).
//
// Computernummer: 0 = master (of standalone), 1 = eerste slave, 2 = tweede, ... Toegekend door de
// master bij het koppelen en onthouden. Labels krijgen dat nummer ervoor (0A1, 1A1) zodra er een
// netwerk actief is.
#include "platform.h"
#include "hw_io.h"

#define IO_DEEL_MAX_COMP   9      // 0 = master, 1..8 slaves (NET_MAX_PEERS)
#define IO_DEEL_ONBEKEND   0xFF   // slave die (nog) geen nummer van de master heeft

extern volatile int     io_ext_cnt;     // aantal kanalen van andere computers
extern volatile int     io_ext_basis;   // index van het eerste kanaal van een andere computer
extern volatile bool    io_ext_begrensd;// io_zichtbaar() begrensd op io_ext_basis
extern uint8_t          io_eigen_comp;  // computernummer van dit apparaat

int  io_totaal();                 // eigen + andere computers (voor schermen/panelen/webapp)
bool io_is_lokaal(int k);         // k is een kanaal van dit apparaat zelf
int  io_comp_van(int k);          // computernummer van kanaal k
int  io_deel_idx_van(int k);      // index van kanaal k op zijn eigen computer (-1 = onbekend)
bool io_deel_comp_bekend(int c);  // computer c is dit apparaat, of zijn kanalen zijn hier bekend
bool io_deel_actief();            // netwerk met gedeelde IO actief (labels met computernummer)
int  io_weergave_kanaal(int p);   // p-de kanaal in weergavevolgorde (computers oplopend)
void io_deel_label(int k, char* buf, size_t n);   // label van een kanaal van een andere computer
void io_deel_zet(int k, uint8_t staat);           // kanaal van een andere computer schakelen (IO_AAN/IO_UIT/0xFF=toggle)
void io_deel_loop();              // vanuit net_loop(): sturen, ontvangen verwerken, opruimen
void io_deel_ontvang(const uint8_t* mac, int peer_idx, uint8_t type, const uint8_t* data, int len);
void io_deel_wis();               // alle kopieën weghalen (ontkoppeld / modus gewijzigd)
bool io_deel_lamp_volgt_master(); // slave die de lampstand van de master volgt (die beslist over kleur per groep)

// Opslag (hw_io_namen_opslaan/hw_io_cfg_opslaan): de EIGEN waarde, ook voor indices waar nu een
// kopie van een andere computer staat — anders zou een kopie als eigen instelling bewaard worden.
const char* io_deel_opslag_naam(int i);
uint8_t     io_deel_opslag_richting(int i);

// Panelen (master leidend): aangeroepen aan het begin van paneel_opslaan() (soort 0) en
// huispaneel_opslaan() (soort 1). -1 = gewoon opslaan; 0/1 = afgehandeld (mislukt/gelukt): een
// gekoppelde slave stuurt de wijziging als wens naar de master en bewaart zijn eigen lijst apart.
int io_deel_paneel_opslaan(int soort);

// Statusbalk: netwerksymbool + gedeelde meldingen (0.2.261129.8)
int      net_gezondheid(char* tekst, size_t n);   // 0 = geen netwerk, 1 = in orde, 2 = haperend (oranje), 3 = verbroken (rood)
void     io_deel_comp_label(int comp, char* buf, size_t n);   // "Vooronder (slave 1)" / "Salon (master)"
int      io_deel_meld_aantal();                    // andere computers met een waarschuwing of post
int      io_deel_meld_comp(int i);                 // i-de daarvan → computernummer
bool     io_deel_meld_alert(int comp, char* tekst, size_t n);
int      io_deel_meld_post(int comp, char* titel, size_t n);   // aantal ongelezen
bool     io_deel_ergens_alert();
bool     io_deel_ergens_post();
uint32_t io_deel_status_som();                     // verandert als de statusbalk iets anders moet tonen

// Alle computers in het netwerk updaten (0.2.261129.15): stuurt de opdracht (met kanaal) naar alle andere
// computers en start daarna de eigen update. Elke computer neemt het kanaal (beta/stabiel) van de afzender over.
void io_deel_update_alle(bool beta);
bool io_deel_netwerk_met_anderen();               // er is minstens één andere computer gekoppeld
