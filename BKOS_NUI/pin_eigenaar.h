#pragma once
// pin_eigenaar.h — de hoofdpincode (eigenaar) als gezouten hash (0.2.261231.1, wens Brendan).
// Vervangt pin_lezen_pub()/pin_schrijven_pub(): de pincode zelf staat nergens meer leesbaar opgeslagen.
// Gastcodes/gebruikerscodes (gast.h) blijven bewust leesbaar (de eigenaar ziet ze in GASTEN na inloggen).
// Opslagformaat en de kanttekening over 4 cijfers: zie pin_hash.h.
#include <stdint.h>
#include "pin_hash.h"

// Eenmalig bij het opstarten (hw_setup, na het mounten): een oude, leesbare pincode omzetten naar de hash.
// Mislukt het schrijven, dan blijft het oude bestand staan (niemand buitengesloten) en wordt het later opnieuw geprobeerd.
void pin_eigenaar_migreer();
// Klopt deze invoer (4 cijfers) met de hoofdpincode? Zonder bestand geldt de standaardpincode 0000 (zoals altijd).
bool pin_eigenaar_ok(const char* invoer);
// Nieuwe hoofdpincode (4 cijfers) instellen: nieuw zout, alleen de hash opslaan. false = niet gelukt.
bool pin_eigenaar_zet(const char* pin);
// Het record ("h1:zout:hash") van de huidige hoofdpincode (zonder bestand: dat van 0000, alleen in het geheugen).
// uit moet minstens PIN_REC_LEN + 1 groot zijn.
void pin_eigenaar_record(char* uit);
// Record van de master overnemen (slave, ESP-NOW). Alleen schrijven als het anders is. false = ongeldig record.
bool pin_eigenaar_record_zet(const char* rec);
// Zout + eerste 8 bytes van de hash (koppelen via ESP-NOW: de master controleert de ingetikte pincode zelf).
void pin_eigenaar_koppel_info(uint8_t zout[PIN_ZOUT_LEN], uint8_t h8[8]);
// "Onthouden login" van de eigenaar (mac_record): een teken van 4 letters i.p.v. de pincode zelf.
// Hoort bij dit MAC-adres en de huidige hoofdpincode; na het wijzigen van de pincode klopt het niet meer.
void pin_eigenaar_teken(const uint8_t mac[6], char uit[5]);
