#pragma once
#include "hw_io.h"

extern byte licht_cfg_idx;
extern bool interieur_kleur_rood;  // laatst berekende interieurkleur (true=rood); voor UI (lampje-icoon)

// Tijdelijke handmatige kleuroverrule op INTERIEUR_AUTO (HAVEN-dashboard):
// verlaat AUTO nooit, overrult alleen tijdelijk welke kleur auto nu geeft.
// Vervalt vanzelf zodra vaar_modus wijzigt. Zie io_verlichting_update().
void interieur_kleur_overrulen(bool rood);
int  interieur_overrule_kleur();  // -1 = geen overrule actief, 0 = wit, 1 = rood
byte interieur_overrule_vaarmodus();                      // vaar_modus waarbij de kleurkeuze gemaakt is (gedeelde IO)
void interieur_overrule_zet(int kleur, byte vaarmodus);   // kleurkeuze van een andere computer overnemen (-1/0/1)

// ─── Kleur per lampgroep (0.2.261228) ─────────────────────────────────────────
// Eén genummerde lampgroep mag een andere kleur hebben dan de rest (bv. vooronder wit terwijl de salon
// rood blijft). Een afwijking is altijd "de andere kleur dan de hoofdkleur op het moment van kiezen".
// Wisselt de hoofdkleur van de binnenverlichting (WIT/ROOD-knop, AUTO bij zonsondergang, vaarmodus,
// spraak "alle lampen rood"), dan vervallen alle afwijkingen: alles weer gelijk. Niet bewaard over een
// herstart. Gedeeld met de andere boordcomputers via het lamppakket (io_deel.ino).
bool io_lamp_rood(int nr);                 // effectieve kleur van lampgroep nr (true = rood)
int  io_lamp_kleur_afwijking(int nr);      // -1 = volgt de hoofdkleur, 0 = los op wit, 1 = los op rood
void io_lamp_kleur_zet(int nr, bool rood); // kies de kleur voor één groep (gelijk aan de hoofdkleur = afwijking weg)
void io_lamp_kleur_wis();                  // alle afwijkingen weg
int  io_lamp_kleur_afwijkingen();          // aantal groepen met een eigen kleur
// Voor het lamppakket: 13 bytes bitmap (groep 0..103) + basis (0 = geen, 1 = basis wit, 2 = basis rood)
void io_lamp_kleur_export(uint8_t* bits13, uint8_t* basis);
void io_lamp_kleur_import(const uint8_t* bits13, uint8_t basis);

// Cross-core signalering (Core 0 = io_taak, Core 1 = UI loop)
extern volatile bool io_direct_aanvraag;  // Core 1 → Core 0: voer io_cyclus direct uit
extern volatile bool io_handmatig_aanvraag; // idem, maar vanuit de Flikkerlog-app: draait ook als de reguliere cycli gepauzeerd zijn

// ─── Handmatige stappen (Flikkerlog-app) ──────────────────────────────────────
// De ATtiny kent geen losse PCK-opdracht: de eerste PCK-puls zit in "IO\n", daarna wacht hij op bits en
// pas bij '\n' volgt de laatste PCK-puls. Zo zijn de fasen van één cyclus los te starten:
const char* io_stap_start();          // 1) "IO\n"  -> eerste PCK-puls
const char* io_stap_bits(int aantal); // 2) volgende `aantal` bits van het huidige uitgangspatroon sturen, nog GEEN PCK (0 = alle resterende)
void        io_stap_voortgang(int* verstuurd, int* totaal);   // bits verstuurd / in totaal in de lopende sessie
const char* io_stap_latch();          // 3) '\n'     -> laatste PCK-puls
const char* io_stap_abort();          // sessie afbreken (stuurt '\n' zodat de ATtiny weer vrijkomt)
bool        io_stap_actief();
const char* io_stap_auto_tekst();   // "" of de melding dat de watchdog de sessie zelf afsloot (eenmalig)
extern volatile bool io_staat_gewijzigd;  // Core 0 → Core 1: IO uitkomst beschikbaar

// Dynamo-bekrachtiging op **motor: zet periodiek kort spanning op het
// ingangskanaal, zodat een dynamo zonder laadlampdraad zichzelf bekrachtigt.
extern byte          dynamo_puls_min;  // 0=uit, anders interval in minuten (1/2/5/10/15/30)
extern volatile bool motor_draait;     // laatste detectie: dynamo levert spanning
void io_dynamo_loop();
int  io_dynamo_kanaal();               // index van **motor als ingang, anders -1
bool io_kanaal_input_effectief(int kanaal);  // ruwe io_input[], of motor_draait bij **motor
// Statusbalk (0.2.261129.19): over alle computers (gedeelde IO)
bool io_motor_draait_ergens();   // een **motor-INGANG (dynamo/D+) meldt dat de motor draait
bool io_walstroom_ergens();      // een **walstroom-ingang is actief
int  licht_dagfase();            // 0 = dag, 1 = schemer (navigatielicht aan, interieur nog wit), 2 = nacht

void io_boot();
// Warme herstart (0.2.261209.2): na een onverwachte/software-herstart de uitgangs- en verlichtingsstand van vóór
// de herstart uit RTC-geheugen terugzetten. Aanroepen ná hw_io_setup() en state_load(), vóór io_boot().
void io_warm_herstel();
bool io_warm_hersteld();        // deze start is de stand van vóór de herstart teruggezet
bool io_warm_lamp_behouden();   // lamp_laden(): eenmalig true = lamp_aan[] niet op de opstartstand zetten
// Herstart zonder te schakelen (0.2.261230.7, io_herstart.h): na hw_setup's laden van vaarmodus/lampen, vlak
// vóór io_setup_taak(). Neemt uitgangen die anders staan dan de automatische stand weer als handmatig over.
void io_boot_stand_vasthouden();
const char* io_herstart_verslag();   // uitkomst bij het opstarten (bron, kanalen, duur)
uint8_t io_donker_vlaggen();         // voor een andere computer die opstart: bit0 bekend, bit1 nav aan, bit2 interieur rood
void io_setup_taak();
void io_bkoss_check();
void io_detect();
// Handmatige herscan tijdens bedrijf (bv. vanuit de Lua-sandbox, zie
// bkos.io.rescan()) -- claimt io_actief net als io_cyclus() zelf, zodat de
// gedeelde IO_SERIAL-bus niet tegelijk door de achtergrond-IO-taak gebruikt
// wordt. Geeft false als de bus niet binnen 1s vrijkomt (dan is niets
// aangepast). Zie io.ino voor de volledige toelichting.
bool io_handmatige_herscan();
// stil=true: input-array bijwerken zonder io_actie_uitvoeren/meldingen te
// vuren — gebruikt voor de allereerste, "stille" inlezing vlak na opstarten
// (zie io_boot_vaarmodus_bepalen()), zodat niets al netwerk/scherm aanraakt
// vóórdat de rest van hw_setup() klaar is.
void io_cyclus(bool stil = false);
void io_loop();
// Bepaalt de opstart-vaarmodus a.d.h.v. actief ingangskanalen met een
// IO_ACTIE_MODUS_*-actie (dezelfde config als de live automatische wissel,
// zie io_actie_uitvoeren()) — bij meerdere gelijktijdig actieve kanalen wint
// de vaste prioriteit MOTOR > ZEILEN > ANKER > HAVEN. Laat vaar_modus
// ongewijzigd (dus de normale boot_vaar_modus/onthouden-stand blijft staan)
// als geen enkel zo geconfigureerd kanaal actief is. Alleen relevant als
// vaarmodus_auto aanstaat — dezelfde schakelaar als de live wissel.
void io_boot_vaarmodus_bepalen();
bool io_naam_is(int kanaal, const char* prefix);     // exacte prefix (systeemnamen)
bool io_naam_match(int kanaal, const char* naam);    // tolerant: "**" optioneel (apparaatnamen)
String io_naam_clean(int kanaal);
byte  io_licht_staat(int kanaal);
void  io_verlichting_update();
// Handmatige schakeling (IO-scherm/webapp IO-tab, ook op verzoek van een andere computer) van een EIGEN uitgang
// die BKOS zelf stuurt (vaarmodus-relais, **L_, **IL_): blijft staan tot een gebeurtenis voor dat kanaal
// (andere vaarmodus/verlichtingsmodus, AUTO donker/licht, die lampgroep geschakeld). Zie io_handmatig.h.
void  io_handmatig_gezet(int kanaal);    // aanroepen NA het zetten van io_output[kanaal]
bool  io_handmatig_lokaal(int kanaal);   // eigen kanaal staat handmatig
bool  io_handmatig(int kanaal);          // idem, ook voor kanalen van andere computers (gedeelde IO)
void  io_zekering_check();
byte  io_apparaat_staat3(const char* prefix);  // 0=all off, 1=mix, 2=all on
void  io_apparaat_toggle(const char* prefix);
// Bestaat er minstens één zichtbare, niet-ingangs-kanaal dat qua naam bij
// 'prefix' hoort? Voor het verbergen van een paneelknop zonder (meer)
// gekoppelde IO (bv. na een hernoeming/verwijdering van het kanaal ná
// toevoeging aan het paneel) — zie apparaat_knoppen_teken() (screen_main.ino)
// en het huispaneel-equivalent (screen_haven.ino).
bool  io_apparaat_gevonden(const char* prefix);

// Huispaneel/vaarpaneel-vinkjes (hw_io.h: io_huispaneel[]/io_vaarpaneel[]).
// Exacte naamgelijkheid (in tegenstelling tot de tolerante prefix-match
// hierboven, io_naam_match) — "**tv" en "**tv2" zijn NIET gelijknamig,
// bewust strenger dan het schakelgedrag om onbedoelde koppelingen tussen
// kanalen die toevallig met dezelfde tekst beginnen te voorkomen.
bool  io_naam_gelijk(int kanaal_a, int kanaal_b);
// Zet huispaneel/vaarpaneel op 'kanaal' én op elk ander kanaal met
// io_naam_gelijk()==true, en werkt huispaneel_knop[]/paneel_knop[] bij
// (naam toevoegen als de vlag nu aan staat en er nog geen entry was, naam
// verwijderen als de vlag nu uit staat). Retourneert false als het
// vaarpaneel al vol is (9) en dit een nieuwe naam zou zijn — de aanroeper
// (screen_io_cfg.ino) toont dan een foutmelding i.p.v. de vlag te zetten.
bool  io_paneel_vinkje_toepassen(int kanaal, bool huis, bool vaar);
// Eenmalige, zelf-gatende migratie: als nog geen enkel kanaal vaarpaneel==
// true heeft maar paneel_knop[] (de oude, handmatig getypte lijst) wel
// gevulde slots heeft, worden de bijbehorende kanalen op huis+vaarpaneel
// gezet en huispaneel_knop[] gevuld in dezelfde volgorde — reproduceert het
// bestaande zichtbare gedrag (HAVEN toonde toch al dezelfde namen als
// PANEEL) zonder dat Brendan iets opnieuw hoeft in te stellen. Roept zelf
// hw_io_cfg_opslaan()/huispaneel_opslaan() aan zodat de trigger-conditie de
// volgende boot niet meer waar is.
void  io_paneel_migratie_indien_nodig();
// Herkent de virtuele lampgroep-schakelnaam "**IL_<N>" (N=1..99, geen kleur);
// 0 = geen match. Gebruikt door io_apparaat_toggle/staat3 en (voor gepaarde
// slaves) de master-kant van NET_MSG_IO_NAAM in bkos_net.ino.
int   io_il_lamp_nr(const char* naam);
// Geeft het lampnummer terug als dit kanaal een genummerde **IL_wit<N>/
// **IL_rood<N>-uitgang is (welke kleur maakt niet uit), anders 0. Voor het
// LAMPEN-instellingenscherm (bestaande genummerde kanalen opsporen).
int   io_il_kanaal_lamp_nr(int kanaal);
// Is lamp/lampgroep 'nr' op dit moment daadwerkelijk aangedreven? Houdt
// rekening met de actuele kleurmodus (bv. lamp_aan[1]==true maar toch UIT als
// alleen **IL_wit1 bestaat en de kleur op rood staat) — voor het HAVEN-
// dashboard, dat de écht-actuele stand wil tonen, niet enkel lamp_aan[].
bool  io_lamp_effectief_aan(int nr);

// "Hoofdverlichting" — de ongenummerde **IL_wit/**IL_rood-kanalen (géén
// lampnummer, dus geen PANEEL-knop en geen eigen lamp_aan[]-status). Volgt tot
// nu toe alleen interieur_modus/int_aan zonder eigen aan/uit-knop ergens in de
// UI; het HAVEN-dashboard toont 'm als "OVERIGE LAMPEN"-tegel zodra zo'n
// kanaal bestaat, zodat ook dit niet langer "ongedefinieerd" blijft.
bool io_hoofdverlichting_aanwezig();       // bestaat er zo'n kanaal? (tegel alleen tonen als ja)
bool io_hoofdverlichting_aan();            // effectieve aan-stand, zelfde aanpak als io_lamp_effectief_aan()
void io_hoofdverlichting_toggle();         // wisselt interieur_modus tussen UIT en AUTO

// Minimaal rechtenniveau (NIVEAU_GAST/LOGE/DELER/EIGENAAR, gast.h) om een
// apparaat/lampgroep via naam te mogen schakelen — het maximum (strengste)
// van alle fysieke kanalen die bij die naam/dat lampnummer horen, of
// NIVEAU_GAST als er geen match is of geen enkel kanaal een hoger niveau
// vereist. Gebruikt door bkos_client.ino vóór paneel_toggle/lamp_toggle.
int io_min_niveau_voor_naam(const char* naam);
int io_min_niveau_voor_lamp(int nr);

void  io_actie_uitvoeren(uint8_t actie, uint8_t param);
void  io_attiny_slaap(bool aan);   // ATtiny slaap/wake commando via UART
bool  io_attiny_slaap_ondersteund();   // true als de gedetecteerde ATtiny-firmware AT SLAAP echt uitvoert (>= v0.5)
int         io_zichtbaar();
const char* io_module_naam(byte id);
void        io_kanaal_label(int kanaal, char* buf, size_t buflen);  // "A1", "B16", ...
int         io_kanaal_module(int kanaal);  // 0-gebaseerde module-index, of -1

// Zichtbare paneelknoppen: in de paneelinstellingen EN er bestaat (ergens in het netwerk) een uitgang
bool        io_paneel_knop_aanwezig(const char* naam);
int         paneel_zichtbaar_aantal();
const char* paneel_zichtbaar_naam(int idx);
int         huispaneel_zichtbaar_aantal();
const char* huispaneel_zichtbaar_naam(int idx);
