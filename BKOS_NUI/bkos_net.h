#pragma once
#include "platform.h"
#include "app_state.h"

// ─── Netwerk modi ─────────────────────────────────────────────────────────────
#define NET_STANDALONE  0   // geen netwerk, lokale bediening
#define NET_MASTER      1   // hoofd module — beheert alle IO en schermen
#define NET_SLAVE       2   // extra module met scherm én IO modules
#define NET_EXTRA       3   // extra scherm, geen IO modules
#define NET_HEADLESS    4   // geen scherm, auto-pair, enkel IO

// ─── Berichttypen ─────────────────────────────────────────────────────────────
#define NET_MSG_PAIR_REQ    0x01  // slave/headless → broadcast: wil pairen
#define NET_MSG_PAIR_ACK    0x02  // master → slave: geaccepteerd
#define NET_MSG_PAIR_REJ    0x03  // master → slave: geweigerd
#define NET_MSG_ONTKOPPEL   0x04  // master → slave: pairing verbroken (peer verwijderd)
#define NET_MSG_HEARTBEAT   0x10  // master → gepairde apparaten: leef-signaal
#define NET_MSG_HB_ACK      0x11  // slave → master: ontvangen
#define NET_MSG_IO_TOGGLE   0x20  // slave → master: kanaal op index, data[0]=kanaal data[1]=staat(IO_AAN/IO_UIT/0xFF=toggle)
#define NET_MSG_IO_NAAM     0x24  // slave → master: kanaal op naam/prefix, data[0]=staat data[1]=match(0=exact/1=prefix) data[2..]=naam
#define NET_MSG_IO_STATE    0x22  // master → slaves: IO staat (output/input/richting)
#define NET_MSG_IO_NAMEN    0x23  // master → slaves: kanaalnamen chunk
#define NET_MSG_APP_STATE   0x30  // slave → master: vaarmodus + verlichting instelling
#define NET_MSG_INFO_SYNC   0x31  // master → slaves: info velden + PIN
#define NET_MSG_INFO_UPDATE 0x32  // slave → master: gewijzigde info velden
#define NET_MSG_PEER_INFO   0x33  // slave → master: lokale IO telling
#define NET_MSG_SCHERM_STATUS 0x25 // slave → master: eigen scherm actief (data[0]=1/0), herhaald zolang actief
#define NET_MSG_CMD_ACK     0x26  // master → slave: bevestiging van IO_TOGGLE/IO_NAAM (data[0]=req_id)
#define NET_MSG_INST_SYNC   0x28  // beide kanten: WEERGAVE & ENERGIE + lettertype (InstSet, instellingen_sync.h)
#define NET_MSG_SCHERM_SYNC 0x27  // beide kanten: actief scherm + subtoestand (synchrone weergave), zie net_scherm_sync_*

// App-gerelateerde berichten
#define NET_MSG_APP_LIST    0x40  // master → slaves: geïnst. app IDs + namen
#define NET_MSG_APP_DATA    0x41  // bidirectioneel: Lua app bericht (sleutel + waarde)

// Tijdsynchronisatie en staat-verzoek
#define NET_MSG_TIJD        0x50  // broadcast: epoch tijd (time_t, 4 bytes in data[0..3])
#define NET_MSG_STATE_REQ   0x51  // master → slave: verzoek om huidige app-staat

// Gedeelde IO (io_deel.h, 0.2.261129.3): elke computer stuurt alleen zijn eigen modules aan
#define NET_MSG_DEEL_STATE  0x60  // computer → master → rest: eigen kanalen (uit/in/richting + modules)
#define NET_MSG_DEEL_NAMEN  0x61  // computer → master → rest: eigen kanaalnamen
#define NET_MSG_DEEL_ZET    0x62  // schakelopdracht voor een kanaal van een andere computer: [comp, idx, req, staat]
#define NET_MSG_DEEL_LAMP   0x63  // lampgroepen + interieur: [comp, interieur, req, bitmap 13 B, kleurkeuze+1, vaarmodus]
#define NET_MSG_DEEL_NR     0x64  // master → slave: jouw computernummer (data[0])
#define NET_MSG_DEEL_PANEEL 0x65  // master → slaves: vaar-/huispaneel [soort, offset, chunk, totaal, namen]
#define NET_MSG_DEEL_MELD   0x67  // computer → master → rest: naam/rol + waarschuwing + post (statusbalk)
#define NET_MSG_DEEL_WIFI   0x69  // master → slaves: SSID waarop de master zit (zelfde netwerk = zelfde kanaal voor ESP-NOW)
#define NET_MSG_DEEL_UPDATE 0x68  // alle computers updaten: [0 afzender, 1 kanaal (0 stabiel/1 beta), 2 req, 3..4 opdracht-id]
#define NET_MSG_DEEL_CRASH  0x6A  // slave → master: crashsamenvatting [comp, 0, req, tekst] (slave zonder internet, .17)
#define NET_MSG_KANAAL      0x6B  // master → slave (tijdens kanaal-zoeken op een ander kanaal): [0xC7, kanaal van de master]
#define NET_MSG_DEEL_SLOT   0x6C  // sloten (slot.cpp): master → slaves stand [1,comp,req,start-ID,versie,bitmap], slave → master wens [2,comp,req,nr,dicht,bron]
#define NET_MSG_DEEL_KAMER  0x6D  // kamerpaneel (kamerpaneel.cpp): computer → master → rest [comp, vlaggen, n, 0, lampen 13 B, n x naam]
#define NET_MSG_DEEL_BOOTVRAAG 0x6E  // opstartende computer → broadcast: wie kent mijn IO-stand? [0xB5, nonce 4]
#define NET_MSG_DEEL_BOOTSTAND 0x6F  // antwoord (io_deel.ino): [0xB5, nonce 4, comp, cnt, vaar, licht, cfg, interieur, donker, leeftijd 2, lampen 13, uit 4 bits/kanaal]
#define NET_BOOTSTAND_MAGIC    0xB5
#define NET_MSG_DEEL_WENS   0x66  // slave → master: knop op paneel aan/uit [soort, aan, req, naam]

// Speciale staat-waarde voor toggle (gebruik samen met NET_MSG_IO_TOGGLE / NET_MSG_IO_NAAM)
#define NET_IO_TOGGLE       0xFF

// ─── Lua app-bericht wachtrij ─────────────────────────────────────────────────
#define LUA_NET_Q_SIZE   4
#define LUA_NET_ID_LEN   24   // matches APP_ID_LEN
#define LUA_NET_KEY_LEN  32
#define LUA_NET_VAL_LEN  164  // 24+32+164 = 220 = sizeof(NetPaket.data)
struct LuaNetMsg {
    char id [LUA_NET_ID_LEN];
    char key[LUA_NET_KEY_LEN];
    char val[LUA_NET_VAL_LEN];
};
extern LuaNetMsg lua_net_q[LUA_NET_Q_SIZE];
extern uint8_t   lua_net_q_cnt;

// ─── Constanten ───────────────────────────────────────────────────────────────
#define NET_MAX_PEERS       8
#define NET_NAAM_LEN        16
#define NET_PROTOCOL_VERSIE 1
#define NET_HEARTBEAT_MS    5000UL
#define NET_TIMEOUT_MS      15000UL
#define NET_PAIR_INTERVAL   30000UL  // herverbinding na verbroken pairing
#define NET_SCHERM_STATUS_MS         3000UL   // slave: herhaalinterval "scherm actief"-melding
#define NET_SCHERM_STATUS_TIMEOUT_MS 10000UL  // master: hoelang zo'n melding als geldig telt (>2x NET_SCHERM_STATUS_MS)

// ─── Data structuren ──────────────────────────────────────────────────────────
struct NetPeer {
    uint8_t  mac[6];
    uint8_t  modus;
    char     naam[NET_NAAM_LEN];
    bool     bevestigd;      // pairing bevestigd door master
    bool     actief;         // recent heartbeat ontvangen
    uint32_t laast_gezien;
    uint8_t  io_modules;    // gerapporteerd door peer (0 = onbekend)
    uint8_t  io_kanalen;
    char     pin[5];         // vóór 0.2.261231.1 de PIN van de slave; nu "#" (alleen hash bekend, zie pin_h8)
    uint8_t  pin_zout[8];    // koppelen (0.2.261231.1): zout + eerste 8 bytes van de pincode-hash van de slave
    uint8_t  pin_h8[8];
    bool     pin_h_ok;       // pin_zout/pin_h8 zijn ingevuld (uit het laatste koppelverzoek, alleen in het geheugen)
    bool     scherm_actief;    // laatst gemelde scherm-status (master-kant, zie NET_MSG_SCHERM_STATUS)
    uint32_t scherm_actief_ms; // millis() van die melding — voor staleness (net_slave_scherm_actief)
    uint8_t  comp_nr;          // computernummer voor gedeelde IO (1 = eerste slave, ...), 0 = nog niet toegekend
};

// ESP-NOW pakket (max 250 bytes)
struct __attribute__((packed)) NetPaket {
    uint8_t versie;
    uint8_t type;
    uint8_t modus;
    char    naam[NET_NAAM_LEN];
    uint8_t data[220];
};

// ─── Globals ──────────────────────────────────────────────────────────────────
extern uint8_t  net_modus;
extern NetPeer  net_peers[NET_MAX_PEERS];
extern int      net_peers_cnt;
extern char     net_eigen_naam[NET_NAAM_LEN];
extern uint8_t  net_master_mac[6];
extern bool     net_gepaard;
extern bool     net_pair_wacht;
extern int      net_pair_pending;  // peer-idx met openstaand pairing-verzoek (-1 = geen)
extern String   net_status;
extern bool     net_klaar;
extern bool     net_staat_gesync;   // master: true zodra staat gesynchroniseerd van een slave
extern bool     net_auto_verbinden; // slave: automatisch zoeken naar master
extern bool     net_scherm_sync;    // slave: scherm synchroon met de master (zelfde scherm/tab/onderdeel)

// ─── Netwerkdiagnose (0.2.261129.9): tellers per minuut, zie io_deel.ino _diag_loop ──
#define NETD_T_HB 0
#define NETD_T_ST 1
#define NETD_T_NM 2
#define NETD_T_ZET 3
#define NETD_T_LAMP 4
#define NETD_T_PN 5
#define NETD_T_MELD 6
#define NETD_T_OVERIG 7
struct NetDiag {
    volatile uint32_t rx, rx_vol, tx, tx_fout, lev_ok, lev_fout;
    volatile uint32_t rx_type[8];
    volatile uint8_t  q_max;
    uint32_t lus_max_ms;      // grootste tijd tussen twee net_loop()-aanroepen
    uint32_t verwerk_max_ms;  // langste verwerking van de ontvangstwachtrij in één ronde
};
extern NetDiag netd;
extern volatile uint32_t net_tx_stil;   // ESP-NOW-pakketten niet verzonden tijdens een wifi-verbindingspoging

// ─── Functies ─────────────────────────────────────────────────────────────────
void        net_setup();
void        net_loop();
void        net_laden();
void        net_opslaan();
void        net_rol_wijzigen(uint8_t modus);   // bewuste rolwissel master/slave (schrijft ook NVS)
void        net_pair_sturen();
void        net_pair_bevestigen(int peer_idx);
void        net_pair_weigeren(int peer_idx);
void        net_peer_verwijder(int idx);
String      net_mac_str(const uint8_t* mac);
const char* net_modus_naam(uint8_t m);
bool        net_master_bekend();
void        net_get_eigen_mac(uint8_t* mac);

// Slaapstand-ondersteuning: is er een gepaarde slave met scherm actief (recent
// gemeld, zie NET_MSG_SCHERM_STATUS)? Gebruikt door slaap.ino om de master niet
// te laten slapen terwijl iemand op een slave-scherm zit te kijken.
bool        net_slave_scherm_actief();

// IO synchronisatie
void        net_io_sturen();                        // master → slaves: IO staat (snel, 500ms)
void        net_io_namen_sturen();                  // master → slaves: kanaalnamen (traag, 5s)

// Kanaal-bediening (werkt lokaal op master/standalone/ongekoppeld, op een
// gekoppelde slave via ESP-NOW naar de master)
bool        net_io_lokaal();                                      // true = dit apparaat stuurt de IO zelf aan
void        net_io_kanaal_toggle(int kanaal);                     // toggle op kanaalnummer
void        net_io_kanaal_zet(int kanaal, uint8_t staat);         // staat = IO_AAN of IO_UIT
void        net_io_naam_toggle(const char* naam);                 // toggle op exacte kanaalnaam
void        net_io_naam_zet(const char* naam, uint8_t staat);     // zet op exacte kanaalnaam
void        net_io_apparaat_toggle(const char* prefix);           // toggle alle kanalen met prefix
void        net_io_apparaat_zet(const char* prefix, uint8_t staat); // zet alle kanalen met prefix

// Gedeelde IO (io_deel.ino): verzenden via ESP-NOW
void        net_deel_naar_master(uint8_t type, const uint8_t* data, int len, bool betrouwbaar);  // betrouwbaar: data[2] = req_id
void        net_deel_naar_peer(int peer_idx, uint8_t type, const uint8_t* data, int len);
void        net_deel_naar_alle(uint8_t type, const uint8_t* data, int len, int behalve_peer);    // alle bevestigde peers
void        net_deel_naar_mac(const uint8_t* mac, uint8_t type, const uint8_t* data, int len);  // ook ongepaard
// Opstart (0.2.261230.7): vraag een andere boordcomputer om onze laatste IO-stand. Geeft de lengte van het
// antwoord (data-deel van NET_MSG_DEEL_BOOTSTAND) of 0. Zet de radio zelf even aan en weer uit.
int         net_boot_stand_vragen(uint8_t* uit, int maxlen);
int         net_peer_van_comp(uint8_t comp);   // peer-index met dit computernummer, -1 = geen
uint8_t     net_peer_comp(int peer_idx);       // computernummer van een peer (0xFF = onbekend)
uint32_t    net_master_stil_ms();              // slave: ms sinds laatste heartbeat van de master (0xFFFFFFFF = nooit)

// App-staat (vaarmodus, verlichting, enz.)
void        net_app_staat_sturen();                 // slave → master: vaarmodus + verlichting
void        net_staat_aanvragen(int peer_idx);      // master → slave: verzoek om huidige staat

// Tijdsynchronisatie
void        net_tijd_sturen();                      // broadcast eigen NTP-tijd naar alle peers

// Info synchronisatie
void net_data_broadcast(uint8_t type, const uint8_t* data, int len);
void net_data_naar_master(uint8_t type, const uint8_t* data, int len);
void net_peer_info_sturen();  // slave → master: rapporteer lokale IO telling

// App netwerk-communicatie
void net_app_data_sturen(const char* app_id, const char* key, const char* val);
void net_app_lijst_sturen();    // master → slaves: geïnst. app IDs + namen
void net_app_router_start();    // master: start Core-0 achtergrond-taak voor app-bericht routing
