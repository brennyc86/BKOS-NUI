#pragma once
#include <Arduino.h>
#include "hw_io.h"   // MAX_IO_KANALEN, IO_NAAM_LEN hier gedefinieerd
#include "boot_modellen.h"  // BootModel/BootCategorie vroeg zichtbaar (prototype-hoisting)
#include "paneel.h"      // PANEEL_KNOP_MAX (dev_lokaal[] moet daarmee meeschalen)
#include "huispaneel.h"  // HUISPANEEL_KNOP_MAX (dev_lokaal_huis[] moet daarmee meeschalen)

// Actief scherm
#define SCREEN_MAIN    0
#define SCREEN_IO      1
#define SCREEN_METEO   2
#define SCREEN_CONFIG  3
#define SCREEN_WIFI    4  // via CONFIG scherm (niet in nav bar)
#define SCREEN_INFO    5
#define SCREEN_OTA     6  // niet in nav bar, via CONFIG → UPDATEN
#define SCREEN_IO_CFG  7  // niet in nav bar, toegankelijk via config scherm
#define SCREEN_APPS       8  // app beheer + winkel
#define SCREEN_LUA_APP    9  // standalone Lua app (lua_forceer_app bepaalt welke)
#define SCREEN_CALIBRATIE 10 // touch kalibratie (alleen XPT2046 resistief)
#define SCREEN_VICTRON    11 // Victron BLE monitor
#define SCREEN_NETWERK    12 // Netwerk instellingen (multi-device)
#define SCREEN_BRUG       13 // WiFi brug (Pi Zero 2W via BLE)
#define SCREEN_MELDING    14 // Meldingen (CallMeBot Signal/WhatsApp)
#define SCREEN_PANEEL     15 // Configureerbare PANEEL-knoppen
#define SCREEN_BERICHT    16 // Bericht aan eigenaar (vaste keuzeknoppen)
#define SCREEN_TIJD       17 // Tijd instellen (klok in statusbalk aantikken)
#define SCREEN_LAMPEN     18 // Genummerde IL-lampgroepen: naam + opstartstand (via CONFIG → BOOT)
#define SCREEN_KLEUR      19 // Eigen kleurpatroon bewerken (via CONFIG → WEERGAVE & ENERGIE)
#define SCREEN_HAVEN      20 // Haven-dashboard (tegel-overzicht): lang indrukken op HAVEN/ANKER-knop
#define SCREEN_BESTANDEN  21 // Bestandsbeheer: SPIFFS/SD inzien + verwijderen, via CONFIG
#define SCREEN_GAST       22 // Gasten-pincodes voor de webapp (HUIS/BOOT-toegang), via CONFIG → BOOT
#define SCREEN_APPSTORE   23 // Installeren/bijwerken/verwijderen (het oude 2-panelen APPS-scherm) — via knop op SCREEN_APPS (bureaublad)
#define SCREEN_POST       25 // Post van de ontwikkelaar (belletje in de statusbalk)
#define SCREEN_HUISNAAM   26 // Naam in huispaneel: kleur/achtergrond/lettertype, via CONFIG → BOOT
#define SCREEN_HUISPANEEL 24 // Configureerbare HUISPANEEL-knoppen (HAVEN-dashboard), via CONFIG → BOOT
#define SCREEN_SLOT       27 // Sloten: overzicht per slot + toegang voor anderen (hangslot lang indrukken, CONFIG → BOOT → SLOTEN)
#define SCREEN_LOGBOEK    28 // Logboek: tochten + automatisch WiFi-logboek (vaste knop tussen APPS en CONFIG, 0.2.261230.1)
#define SCREEN_KAMERPANEEL 29 // Kamerpaneel van dit scherm instellen: lampen + apparaten (HAVEN → KAMER → + KAMER INSTELLEN, 0.2.261230.6)

// Vaarmodi
#define MODE_HAVEN   0
#define MODE_ZEILEN  1
#define MODE_MOTOR   2
#define MODE_ANKER   3

// Verlichting instelling
#define LICHT_UIT   0
#define LICHT_AAN   1
#define LICHT_AUTO  2

// Interieurverlichting — onafhankelijk van de buitenverlichting (LICHT_*)
// instelbaar vanaf het hoofdscherm (interieur_status_teken(), aantikbaar)
#define INTERIEUR_UIT   0
#define INTERIEUR_WIT   1
#define INTERIEUR_ROOD  2
#define INTERIEUR_AUTO  3

// IO output stadia (per kanaal)
#define IO_UIT         0
#define IO_AAN         1
#define IO_INV_UIT     2
#define IO_INV_AAN     3
#define IO_GEBLOKKEERD 4
#define IO_INV_GEBLOKKEERD 5

// Lichtstaat (visueel, gecombineerd output+input)
#define LSTATE_ECHT_UIT      0
#define LSTATE_KOELT_AF      1
#define LSTATE_GEEN_SIGNAAL  2
#define LSTATE_ECHT_AAN      3

extern int    actief_scherm;
extern int    laatste_hoofdscherm;  // SCREEN_MAIN of SCREEN_HAVEN — laatst bezocht "thuis"-scherm (nav bar PANEEL-knop)
extern bool   scherm_bouwen;

extern byte   vaar_modus;
extern bool   vaarmodus_auto;   // automatisch wisselen o.b.v. ingangskanalen (bv. **motor) toegestaan
extern byte   licht_instelling;
extern byte   interieur_modus;  // INTERIEUR_UIT/WIT/ROOD/AUTO — los van licht_instelling (buitenverlichting)
extern bool   ota_push_actief;

// IO state
extern int    io_kanalen_cnt;
extern byte   io_output[];
extern bool   io_input[];
extern bool   io_gewijzigd[];
extern char   io_namen[][IO_NAAM_LEN];

// OTA
extern bool   ota_wifi_actief;
extern bool   updaten;
extern bool   update_zonder_pin;      // true = firmware-update (en "naar update" uit Post) zonder pincode toegestaan
extern bool   ota_auto_update;       // automatisch updaten als nieuwe versie beschikbaar is
extern int    ota_check_interval_min; // check-interval in minuten (5/10/15/30/45/60/120/1440)
extern int    ota_check_tijd_uur;     // uur voor dagelijkse check (0–23)

// Klok
extern String klok_tijd;
extern volatile bool wifi_verbonden;  // geschreven door Core 0, gelezen door Core 1
extern bool wifi_open_auto;           // auto-verbinden met open netwerken (tracking)
extern bool wifi_locatie_aan;         // OPEN WIFI ZOEKEN zonder verbinding + logboek (wifi_locatie.cpp), standaard AAN
extern uint8_t wifi_zoek_min;         // zoekinterval 1/5/10 min (standaard 5)
extern bool wifi_diefstal_melding;    // bericht bij open WiFi / andere plaats (standaard UIT)

// Apparaat lokale staat (fallback als geen IO module) — één per VAARPANEEL-
// resp. HUISPANEEL-knop. Twee losse arrays sinds huis/vaarpaneel onafhankelijke
// lijsten werden (voorheen deelde screen_haven.ino toevallig dezelfde indices
// als screen_main.ino, omdat de HAVEN-apparaten-tegels tot dan toe letterlijk
// uit paneel_knop[] kwamen) — anders zou index i in het ene paneel per ongeluk
// de testtoggle-staat van een heel andere knop in het andere paneel tonen.
extern bool dev_lokaal[PANEEL_KNOP_MAX];
extern bool dev_lokaal_huis[HUISPANEEL_KNOP_MAX];

// Weergave-instellingen
#define ZEILNR_LEN 16
extern byte kleurenschema;   // 0=donker, 1=licht, 2=nacht
extern byte boot_cat;        // categorie: 0=zeil 1=motor 2=klein-zeil 3=klein-motor
extern byte boot_model;      // model-index binnen de categorie (zie boot_modellen)
extern char zeilnummer[];

// Privacy
extern bool fout_rapportage;  // automatisch foutrapportage naar GitHub (standaard UIT)

// Verlichting offset instellingen (minuten t.o.v. zonsondergang, negatief = voor ZO)
extern int  licht_nav_offset_min;   // nav verlichting offset
extern int  licht_int_offset_min;   // interieur rood offset
extern bool onthoud_licht_modus;    // bewaar licht_instelling + vaar_modus na herstart

// Opstartinstellingen — alleen van toepassing zolang onthoud_licht_modus UIT staat
// (staat die AAN, dan wint de laatst gebruikte stand altijd van deze standaardwaarden)
extern byte boot_vaar_modus;       // vaar_modus bij opstarten
extern byte boot_licht_instelling; // licht_instelling bij opstarten
extern bool boot_vaarmodus_auto;   // vaarmodus_auto bij opstarten
extern bool boot_haven_naar_dashboard;  // opstarten in HAVEN/ANKER opent gelijk het HAVEN-dashboard i.p.v. het vaardashboard
// Leeg = normale opstart; anders start direct in deze Lua-app (id, zie
// app_manager.h). 24 = APP_ID_LEN daar — hier los gehouden i.p.v. dat include
// om een cirkel te voorkomen (app_manager.h include zelf al app_state.h).
extern char boot_app_id[24];

// Lua app geforceerd open (ongeacht vervangt-veld); -1 = geen
extern int lua_forceer_app;

// Naar een scherm gaan op verzoek van buiten de touch (webapp, synchrone weergave) — hardware.ino
void hw_scherm_ga(int scherm);

// Sluit de actieve standalone Lua-app (lua_forceer_app >= 0) -- dezelfde weg
// als lang indrukken op een fullscreen-app (hardware.ino): direct, of pas na
// de boordcomputer-pincode als de gebruiker de app zelf vergrendeld heeft.
// Geen effect als er geen standalone-app actief is. Gebruikt door zowel de
// lang-druk-detectie zelf als bkos.app.sluiten() (lua_runtime.cpp), zodat een
// app maar één, al beveiligde uitgang heeft in plaats van een tweede eigen pad.
void fs_app_sluiten_aanvragen();

void state_save();
void state_load();
