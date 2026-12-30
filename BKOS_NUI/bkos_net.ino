#include "bkos_net.h"
#include "wifi.h"
#include "logboek.h"
#include "platform_fs.h"
#include "pin_eigenaar.h"   // koppelen: zout + hash-begin i.p.v. de pincode (0.2.261231.1)
#include "screen_info.h"  // info_boot_naam(), info_sync_verwerken(), net_info_sync_sturen()
#include "io.h"           // io_zichtbaar, io_naam_is, io_apparaat_toggle
#include "slot.h"         // slot-uitgangen via slot_zet()
#include "hw_io.h"        // io_aparaten_cnt, io_kanalen_cnt
#include "io_deel.h"      // gedeelde IO tussen master en slaves
#if PLATFORM_ESP32
#include "esp_heap_caps.h"   // ontvangstwachtrij in PSRAM
#include <Preferences.h>     // rol (master/slave) ook in NVS
#endif
#include "lamp.h"         // lamp_aan[] — virtuele "**IL_<N>"-lampgroepen (zie io_il_lamp_nr)
#include "app_manager.h"  // apps[], apps_cnt, app_master_lijst_verwerken
#include "wifi.h"         // ntp_vanaf_net()
#include "hw_scherm.h"    // tft_actief — voor NET_MSG_SCHERM_STATUS
#include "screen_config.h"   // cfg_sectie_huidig/zet — synchrone weergave
#include "screen_meteo.h"    // meteo_tab/_web_tab — synchrone weergave
#include "screen_victron.h"  // victron_tab — synchrone weergave
#include "instellingen_sync.h"  // net_inst_sync, InstSet — gedeelde WEERGAVE & ENERGIE

#if PLATFORM_ESP32
#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#endif

// ─── Variabelen ───────────────────────────────────────────────────────────────
LuaNetMsg lua_net_q[LUA_NET_Q_SIZE];
uint8_t   lua_net_q_cnt = 0;

uint8_t  net_modus        = NET_SLAVE;
NetPeer  net_peers[NET_MAX_PEERS];
int      net_peers_cnt    = 0;
char     net_eigen_naam[NET_NAAM_LEN] = "";   // plek aan boord (salon, vooronder, ...); "" = nog niet ingesteld
uint8_t  net_master_mac[6] = {0};
bool     net_gepaard      = false;
bool     net_pair_wacht   = false;
int      net_pair_pending = -1;
String   net_status       = "Niet actief";
bool     net_klaar        = false;
bool     net_staat_gesync = false;
bool     net_auto_verbinden = true;
bool     net_scherm_sync    = true;

#define NET_BESTAND      "/net_config.csv"
#define NET_PEERS_BESTAND "/net_peers.csv"

#if PLATFORM_ESP32
static unsigned long _last_hb          = 0;
static unsigned long _last_pair_req    = 0;
static unsigned long _last_io_sync     = 0;
static unsigned long _last_master_hb   = 0;   // slave: laatste heartbeat ontvangen van master
static bool          _espnow_ok        = false;
static bool          _io_sync_reset    = false;  // forceer volgende net_io_sturen() ongeacht snapshot

// Boot-sync: master neemt staat over van peer met langste uptime na herstart
#define BOOT_SYNC_MS  6000UL
static bool          _boot_sync_actief    = false;
static unsigned long _boot_sync_start     = 0;
static uint32_t      _boot_sync_beste_ms  = 0;
static uint8_t       _boot_sync_vaar      = 0;
static uint8_t       _boot_sync_licht     = 0;
static uint8_t       _boot_sync_cfg       = 0;

// SPSC ontvangst-queue (callback = Core 0, net_loop = Core 1)
// 0.2.261129.4: 32 plekken (was 8), in PSRAM. net_loop draait in loopTask (prio 1) onder de
// GUI-taak; tijdens een schermhertekening liep de wachtrij met 8 plekken vol en vielen berichten
// weg (gedeelde IO: schakelopdrachten/toestand kwamen pas na een herhaling aan = traag).
#define NET_RX_Q 32
static volatile uint8_t _rx_head = 0;  // consumer schrijft
static volatile uint8_t _rx_tail = 0;  // producer schrijft
static uint8_t          _rx_q_mac[NET_RX_Q][6];
static NetPaket*        _rx_q_buf = nullptr;   // [NET_RX_Q], zie _rx_q_klaar()
static int              _rx_q_len[NET_RX_Q];
static bool _rx_q_klaar() {
    if (_rx_q_buf) return true;
    _rx_q_buf = (NetPaket*)heap_caps_malloc(sizeof(NetPaket) * NET_RX_Q, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!_rx_q_buf) _rx_q_buf = (NetPaket*)malloc(sizeof(NetPaket) * NET_RX_Q);
    return _rx_q_buf != nullptr;
}
static int              _rx_len_huidig = 0;   // ontvangen lengte van het pakket dat _verwerk nu behandelt
NetDiag netd = {};
volatile uint32_t net_tx_stil = 0;   // 0.2.261205.1: niet verzonden omdat wifi aan het verbinden was

// Uitgaande commando-retry (slave → master): IO_TOGGLE/IO_NAAM zijn losse,
// onbevestigde esp_now_send()-oproepen — als de master op dat moment sliep
// (light sleep, radio uit) komt zo'n pakket domweg nooit aan. Elke via
// _stuur_io_toggle()/_stuur_io_naam() verstuurde opdracht krijgt daarom een
// oplopend req_id mee en wordt hier ook gebufferd; zolang er geen NET_MSG_CMD_ACK
// met datzelfde id terugkomt, wordt hij periodiek herhaald (tot een maximum).
// 0.2.261205.1: eerste 8 herhalingen al na 300 ms (was elke 4 s: één verloren pakket = 4 s wachten op de
// slave, precies de trage kleur/lampen die Brendan zag), daarna elke 4 s.
#define NET_TX_Q            8
#define NET_TX_RETRY_SNEL_MS 300UL
#define NET_TX_SNEL_N       8
#define NET_TX_RETRY_MS     4000UL
#define NET_TX_MAX_POGINGEN 24   // ~2,4 s snel + ~64 s traag, daarna opgeven
struct _NetTxItem {
    bool     actief;
    uint8_t  req;        // req_id waarop de CMD_ACK wacht
    uint32_t volgende_ms;
    uint8_t  pogingen;
    int      data_len;
    NetPaket pkt;   // data[2] = req_id (IO_TOGGLE en IO_NAAM, zie _stuur_io_*)
};
static _NetTxItem _tx_q[NET_TX_Q];
static uint8_t    _tx_req_id_teller = 0;
static uint8_t _tx_req_nieuw() { if (++_tx_req_id_teller == 0) _tx_req_id_teller = 1; return _tx_req_id_teller; }

static unsigned long _last_scherm_status = 0;  // slave: laatste NET_MSG_SCHERM_STATUS-broadcast
#endif

// ─── Hulpfuncties ─────────────────────────────────────────────────────────────
String net_mac_str(const uint8_t* mac) {
    char buf[18];
    snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return String(buf);
}

const char* net_modus_naam(uint8_t m) {
    switch (m) {
        case NET_STANDALONE: return "STANDALONE";
        case NET_MASTER:     return "MASTER";
        case NET_SLAVE:      return "SLAVE";
        case NET_EXTRA:      return "EXTRA SCHERM";
        case NET_HEADLESS:   return "HEADLESS";
        default:             return "ONBEKEND";
    }
}

bool net_master_bekend() {
    for (int i = 0; i < 6; i++) if (net_master_mac[i]) return true;
    return false;
}

// Zie NET_MSG_SCHERM_STATUS: "actief" telt alleen als de laatste melding van die
// peer nog vers is (peer herhaalt de melding elke NET_SCHERM_STATUS_MS zolang zijn
// scherm aan staat) — zo valt dit vanzelf en veilig terug op "niet actief" als de
// peer zwijgt, ongeacht de reden (scherm uit, buiten bereik, uitgevallen).
bool net_slave_scherm_actief() {
#if PLATFORM_ESP32
    if (net_modus != NET_MASTER) return false;
    unsigned long nu = millis();
    for (int i = 0; i < net_peers_cnt; i++) {
        if (!net_peers[i].bevestigd || !net_peers[i].scherm_actief) continue;
        if (nu - net_peers[i].scherm_actief_ms < NET_SCHERM_STATUS_TIMEOUT_MS) return true;
    }
#endif
    return false;
}

void net_get_eigen_mac(uint8_t* mac) {
#if PLATFORM_ESP32
    WiFi.macAddress(mac);
#else
    memset(mac, 0, 6);
#endif
}

#if PLATFORM_ESP32
static bool _mac_gelijk(const uint8_t* a, const uint8_t* b) {
    return memcmp(a, b, 6) == 0;
}

static int _zoek_peer(const uint8_t* mac) {
    for (int i = 0; i < net_peers_cnt; i++)
        if (_mac_gelijk(net_peers[i].mac, mac)) return i;
    return -1;
}
#endif

static void _mac_van_str(const char* str, uint8_t* mac) {
    unsigned int v[6] = {0};
    sscanf(str, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]);
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)v[i];
}

// ─── SPIFFS opslaan / laden ───────────────────────────────────────────────────
// 0.2.261129.5: de rol (master/slave) staat ook in NVS. Een ontbrekend of half geschreven
// netwerkbestand (herstart tijdens schrijven, volle opslag, herinstallatie van de opslag) zette een
// master vroeger stilletjes terug naar slave. STANDALONE bestaat niet meer: dat is gewoon master.
static uint8_t _modus_nvs_lezen() {
#if PLATFORM_ESP32
    Preferences p; p.begin("bkos_net", true);
    uint8_t m = p.getUChar("modus", 0xFF);
    p.end();
    return m;
#else
    return 0xFF;
#endif
}
static void _modus_nvs_schrijven(uint8_t m) {
#if PLATFORM_ESP32
    if (_modus_nvs_lezen() == m) return;   // flash sparen
    Preferences p; p.begin("bkos_net", false);
    p.putUChar("modus", m);
    p.end();
#endif
}

// Bewuste rolwissel (NETWERK-scherm, na pincode): de enige plek die de opgeslagen rol verandert.
void net_rol_wijzigen(uint8_t m) {
    m = _modus_geldig(m);
    if (m == 0xFF) return;
    net_modus = m;
    _modus_nvs_schrijven(m);
    net_opslaan();
}
static uint8_t _modus_geldig(uint8_t m) {
    if (m == NET_STANDALONE) return NET_MASTER;
    return (m == NET_MASTER || m == NET_SLAVE) ? m : 0xFF;
}

// Oude standaardnamen ("BKOS-NUI" of de scheepsnaam zelf) zijn geen plek aan boord
static void _naam_opschonen() {
    const char* bn = info_boot_naam();
    if (!strcmp(net_eigen_naam, "BKOS-NUI") || (bn && bn[0] && !strcasecmp(net_eigen_naam, bn))) net_eigen_naam[0] = 0;
}

static bool _peers_pin_oud = false;   // peers-bestand had nog leesbare pincodes → opnieuw opslaan
void net_laden() {
    uint8_t nvs = _modus_geldig(_modus_nvs_lezen());
    net_modus = (nvs != 0xFF) ? nvs : NET_SLAVE;   // nieuwe unit: slave
    net_auto_verbinden = true;
    net_scherm_sync    = true;
    net_eigen_naam[0] = 0;
    memset(net_master_mac, 0, 6);
    net_peers_cnt = 0;

    if (!SPIFFS.exists(NET_BESTAND)) return;
    File f = SPIFFS.open(NET_BESTAND, "r");
    if (!f) return;
    bool modus_in_bestand = false;
    while (f.available()) {
        String lijn = f.readStringUntil('\n'); lijn.trim();
        if (lijn.startsWith("modus:")) {
            uint8_t m = _modus_geldig((uint8_t)lijn.substring(6).toInt());
            // NVS is leidend als die er is (wordt alleen bij een bewuste rolwissel geschreven)
            if (m != 0xFF && nvs == 0xFF) { net_modus = m; modus_in_bestand = true; }
        }
        if (lijn.startsWith("naam:"))          strncpy(net_eigen_naam, lijn.substring(5).c_str(), NET_NAAM_LEN - 1);
        if (lijn.startsWith("master:"))        _mac_van_str(lijn.substring(7).c_str(), net_master_mac);
        if (lijn.startsWith("auto_verbinden:")) net_auto_verbinden = (lijn.substring(15).toInt() != 0);
        if (lijn.startsWith("scherm_sync:"))   net_scherm_sync    = (lijn.substring(12).toInt() != 0);
        if (lijn.startsWith("inst_sync:"))     net_inst_sync      = (lijn.substring(10).toInt() != 0);
    }
    f.close();
    if (modus_in_bestand) _modus_nvs_schrijven(net_modus);   // eenmalige overname naar NVS
    _naam_opschonen();

    if (!SPIFFS.exists(NET_PEERS_BESTAND)) return;
    File fp = SPIFFS.open(NET_PEERS_BESTAND, "r");
    if (!fp) return;
    while (fp.available() && net_peers_cnt < NET_MAX_PEERS) {
        String lijn = fp.readStringUntil('\n'); lijn.trim();
        if (lijn.length() < 17) continue;
        // formaat: AA:BB:CC:DD:EE:FF:modus:naam:pin
        if (lijn[17] != ':') continue;
        _mac_van_str(lijn.c_str(), net_peers[net_peers_cnt].mac);
        int p2 = lijn.indexOf(':', 18);
        net_peers[net_peers_cnt].modus = lijn.substring(18, p2 >= 18 ? p2 : lijn.length()).toInt();
        int p3 = (p2 > 18) ? lijn.indexOf(':', p2 + 1) : -1;
        if (p2 > 18) {
            String naam = (p3 > p2) ? lijn.substring(p2 + 1, p3) : lijn.substring(p2 + 1);
            strncpy(net_peers[net_peers_cnt].naam, naam.c_str(), NET_NAAM_LEN - 1);
        }
        int p4 = (p3 > 0) ? lijn.indexOf(':', p3 + 1) : -1;   // 0.2.261129.3: computernummer (gedeelde IO)
        if (p3 > 0) strncpy(net_peers[net_peers_cnt].pin, (p4 > 0 ? lijn.substring(p3 + 1, p4) : lijn.substring(p3 + 1)).c_str(), 4);
        net_peers[net_peers_cnt].comp_nr = (p4 > 0) ? (uint8_t)lijn.substring(p4 + 1).toInt() : 0;
        net_peers[net_peers_cnt].pin_h_ok = false;
        // 0.2.261231.1: hier stond de pincode van de slave leesbaar (vaak die van de master); niet meer bewaren
        if (net_peers[net_peers_cnt].pin[0] >= '0' && net_peers[net_peers_cnt].pin[0] <= '9') { strcpy(net_peers[net_peers_cnt].pin, "#"); _peers_pin_oud = true; }
        net_peers[net_peers_cnt].bevestigd = true;
        net_peers[net_peers_cnt].actief    = false;
        net_peers_cnt++;
    }
    fp.close();
    if (_peers_pin_oud) { _peers_pin_oud = false; net_opslaan(); }
}

void net_opslaan() {
    SPIFFS_BEGIN();
    // Eerst naar een tijdelijk bestand, dan pas het echte vervangen: een herstart tijdens het
    // schrijven laat zo nooit een leeg/half netwerkbestand achter.
    File f = SPIFFS.open(NET_BESTAND ".tmp", "w");
    if (!f) return;
    f.printf("modus:%d\n",          net_modus);
    f.printf("naam:%s\n",           net_eigen_naam);
    f.printf("auto_verbinden:%d\n", (int)net_auto_verbinden);
    f.printf("scherm_sync:%d\n",    (int)net_scherm_sync);
    f.printf("inst_sync:%d\n",      (int)net_inst_sync);
    if (net_master_bekend()) f.printf("master:%s\n", net_mac_str(net_master_mac).c_str());
    size_t grootte = f.size();
    f.close();
    if (grootte > 0) {
        SPIFFS.remove(NET_BESTAND);
        SPIFFS.rename(NET_BESTAND ".tmp", NET_BESTAND);
    }

    if (net_modus == NET_MASTER && net_peers_cnt > 0) {
        File fp = SPIFFS.open(NET_PEERS_BESTAND ".tmp", "w");
        if (!fp) return;
        for (int i = 0; i < net_peers_cnt; i++) {
            if (!net_peers[i].bevestigd) continue;
            fp.printf("%s:%d:%s:%s:%u\n",
                net_mac_str(net_peers[i].mac).c_str(),
                net_peers[i].modus,
                net_peers[i].naam,
                net_peers[i].pin,
                (unsigned)net_peers[i].comp_nr);
        }
        size_t pg = fp.size();
        fp.close();
        if (pg > 0) { SPIFFS.remove(NET_PEERS_BESTAND); SPIFFS.rename(NET_PEERS_BESTAND ".tmp", NET_PEERS_BESTAND); }
    }
}

static volatile uint32_t _hop_hit_ms = 0;   // laatste HEARTBEAT/PAIR_ACK van een master (kanaal-zoeken)
static volatile uint8_t  _hop_k = 0;        // >0 = bezig kanalen af te zoeken, huidig kanaal
static volatile uint8_t  _mz_k = 0;        // master: >0 = bezig slaves op andere kanalen te zoeken (0.2.261227.4)
static uint8_t           _mz_eigen = 0;    // master: eigen kanaal tijdens dat zoeken
bool net_kanaal_zoeken_bezig() { return _hop_k != 0 || _mz_k != 0; }
static unsigned long _espnow_start_ms = 0;  // moment van geslaagde esp_now_init
static unsigned long _master_stabiel_sinds = 0;   // slave: master onafgebroken gehoord sinds (0 = niet)
// Slave: pas na 10 s stabiel contact scherm/instellingen van de master volgen. Een wankele verbinding (verkeerd
// of naburig kanaal: pakketjes komen af en toe door) liet het scherm bij elke herkoppeling naar het scherm van
// de master springen en de instellingen opnieuw toepassen.
static bool _master_stabiel() {
    return _master_stabiel_sinds && millis() - _master_stabiel_sinds >= 10000UL;
}
#define NET_KANAAL_MAGIC 0xC7
// ─── ESP-NOW ──────────────────────────────────────────────────────────────────
#if PLATFORM_ESP32

static void _peer_registreren(const uint8_t* mac) {
    if (esp_now_is_peer_exist(mac)) return;
    esp_now_peer_info_t p = {};
    memcpy(p.peer_addr, mac, 6);
    p.channel = 0;   // 0 = gebruik huidig kanaal
    p.encrypt = false;
    esp_now_add_peer(&p);
}

static void _stuur(const uint8_t* mac, const NetPaket& pkt, int data_len = 0) {
    // Test/oplossing: de slave vond open netwerken nooit (reden 201, ook gericht op een sterk AP) terwijl hij
    // ondertussen ESP-NOW verstuurde — elk verzonden pakket trekt de radio terug naar het eigen kanaal, midden
    // in de zoektocht van de verbindingspoging. Tijdens een poging (max 30 s) daarom niets versturen.
    if (wifi_verbinden_bezig()) { net_tx_stil++; return; }
    _peer_registreren(mac);
    int len = (int)(sizeof(NetPaket) - sizeof(pkt.data)) + data_len;
    netd.tx++;
    if (esp_now_send(mac, (const uint8_t*)&pkt, (size_t)len) != ESP_OK) netd.tx_fout++;
}


static uint8_t _eigen_kanaal() {
    uint8_t p = 0; wifi_second_chan_t sc;
    if (esp_wifi_get_channel(&p, &sc) != ESP_OK) return 0;
    return p;
}
// Lengte van het data-deel van het pakket dat _verwerk nu behandelt
static int _rx_dlen() { return _rx_len_huidig - (int)(sizeof(NetPaket) - sizeof(((NetPaket*)0)->data)); }

// 0.2.261227.4: slave kreeg het kanaal van de master zelf door (HEARTBEAT/PAIR_ACK/KANAAL). Zonder wifi-verbinding
// meteen de radio daarop zetten (ook als hij op een naburig kanaal zat en de master maar af en toe hoorde);
// met wifi op een ander kanaal de netwerktaak laten overstappen (bekend netwerk op dat kanaal, anders offline).
static void _slave_kanaal_volgen(uint8_t k, const char* bron) {
    if (net_modus == NET_MASTER || k < 1 || k > 13) return;
    if (WiFi.status() == WL_CONNECTED) {
        if (WiFi.channel() == k) return;
        static unsigned long ms = 0;
        if (ms && millis() - ms < 120000UL) return;
        ms = millis(); if (!ms) ms = 1;
        logboek_log("ESP-NOW: master meldt kanaal %u (%s), hier wifi op kanaal %d: overstappen", (unsigned)k, bron, (int)WiFi.channel());
        wifi_master_kanaal_hint(k);
        return;
    }
    if (wifi_verbinden_bezig()) return;
    _hop_hit_ms = millis();
    uint8_t hier = _eigen_kanaal();
    if (_hop_k) { _hop_k = 0; net_status = String("Master gevonden op kanaal ") + String((int)k); }
    if (hier != k) {
        esp_wifi_set_channel(k, WIFI_SECOND_CHAN_NONE);
        logboek_log("ESP-NOW: master meldt kanaal %u (%s), radio van kanaal %u naar %u", (unsigned)k, bron, (unsigned)hier, (unsigned)k);
    }
    if (wifi_master_kanaal_vast() != k) wifi_master_kanaal_zet(k);
}
static void _slave_kanaal_uit_pakket(const uint8_t* mac, const NetPaket& pkt, const char* bron) {
    if (net_modus == NET_MASTER || pkt.modus != NET_MASTER || _rx_dlen() < 2 || pkt.data[0] != NET_KANAAL_MAGIC) return;
    if (net_master_bekend() && !_mac_gelijk(mac, net_master_mac)) return;   // alleen onze eigen master
    _slave_kanaal_volgen(pkt.data[1], bron);
}

// Bewaar een kopie van een net verstuurd commando voor retry (zie NET_TX_Q hierboven).
static void _tx_q_toevoegen(const NetPaket& pkt, int data_len, uint8_t req) {
    // Een nieuwere vaarmodus/verlichtingsstand vervangt een oudere die nog herhaald wordt
    // (anders kan een late herhaling de nieuwe keuze op de master terugzetten).
    if (pkt.type == NET_MSG_APP_STATE)
        for (int i = 0; i < NET_TX_Q; i++) if (_tx_q[i].actief && _tx_q[i].pkt.type == NET_MSG_APP_STATE) _tx_q[i].actief = false;
    for (int i = 0; i < NET_TX_Q; i++) {
        if (_tx_q[i].actief) continue;
        _tx_q[i].actief      = true;
        _tx_q[i].req         = req;
        _tx_q[i].pogingen    = 0;
        _tx_q[i].data_len    = data_len;
        _tx_q[i].pkt         = pkt;
        _tx_q[i].volgende_ms = millis() + NET_TX_RETRY_SNEL_MS;
        return;
    }
    // Queue vol (4 tegelijk onbevestigd, zeldzaam) — dit commando wordt niet herhaald
    // als het eerste verzendpoging faalt; de al lopende retries blijven ongemoeid.
}

// Periodiek (net_loop) onbevestigde commando's herhalen totdat een NET_MSG_CMD_ACK
// binnenkomt of het maximum aantal pogingen bereikt is.
static void _tx_retry_verwerk() {
    if (!_espnow_ok || !net_gepaard) return;
    unsigned long nu = millis();
    for (int i = 0; i < NET_TX_Q; i++) {
        if (!_tx_q[i].actief || nu < _tx_q[i].volgende_ms) continue;
        if (_tx_q[i].pogingen >= NET_TX_MAX_POGINGEN) { _tx_q[i].actief = false; continue; }
        _tx_q[i].pogingen++;
        _tx_q[i].volgende_ms = nu + (_tx_q[i].pogingen < NET_TX_SNEL_N ? NET_TX_RETRY_SNEL_MS : NET_TX_RETRY_MS);
        _stuur(net_master_mac, _tx_q[i].pkt, _tx_q[i].data_len);
    }
}

// Wis een retry-entry zodra de master 'm bevestigd heeft (NET_MSG_CMD_ACK).
static void _tx_q_ack_verwerk(uint8_t req_id) {
    for (int i = 0; i < NET_TX_Q; i++)
        if (_tx_q[i].actief && _tx_q[i].req == req_id) _tx_q[i].actief = false;
}

// Master → slave: bevestig ontvangst/verwerking van een IO_TOGGLE/IO_NAAM-commando.
static void _stuur_cmd_ack(const uint8_t* mac, uint8_t req_id) {
    if (!_espnow_ok) return;
    NetPaket ack = {};
    ack.versie  = NET_PROTOCOL_VERSIE;
    ack.type    = NET_MSG_CMD_ACK;
    ack.modus   = net_modus;
    strncpy(ack.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    ack.data[0] = req_id;
    _stuur(mac, ack, 1);
}

// ─── Gedeelde IO: computernummers en verzenden (io_deel.ino) ─────────────────
// Kleinste vrije nummer (1..NET_MAX_PEERS) voor een bevestigde peer; blijft daarna vast (net_opslaan).
static void _comp_toekennen(int idx) {
    if (idx < 0 || idx >= net_peers_cnt || net_peers[idx].comp_nr != 0) return;
    for (uint8_t nr = 1; nr <= NET_MAX_PEERS; nr++) {
        bool bezet = false;
        for (int i = 0; i < net_peers_cnt; i++)
            if (i != idx && net_peers[i].bevestigd && net_peers[i].comp_nr == nr) { bezet = true; break; }
        if (!bezet) { net_peers[idx].comp_nr = nr; return; }
    }
}

// Slave: ms sinds de laatste heartbeat van de master (0xFFFFFFFF = nog nooit)
uint32_t net_master_stil_ms() {
    if (_last_master_hb == 0) return 0xFFFFFFFFUL;
    return (uint32_t)(millis() - _last_master_hb);
}

int net_peer_van_comp(uint8_t comp) {
    if (comp == 0) return -1;
    for (int i = 0; i < net_peers_cnt; i++)
        if (net_peers[i].bevestigd && net_peers[i].comp_nr == comp) return i;
    return -1;
}

uint8_t net_peer_comp(int peer_idx) {
    if (peer_idx < 0 || peer_idx >= net_peers_cnt || net_peers[peer_idx].comp_nr == 0) return 0xFF;
    return net_peers[peer_idx].comp_nr;
}

#if PLATFORM_ESP32
static void _deel_pkt(NetPaket& pkt, uint8_t type, const uint8_t* data, int len) {
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = type;
    pkt.modus  = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    if (len > (int)sizeof(pkt.data)) len = sizeof(pkt.data);
    if (len > 0) memcpy(pkt.data, data, len);
}
#endif

void net_deel_naar_master(uint8_t type, const uint8_t* data, int len, bool betrouwbaar) {
#if PLATFORM_ESP32
    if (!_espnow_ok || !net_gepaard || !net_master_bekend() || len < 0) return;
    NetPaket pkt = {};
    _deel_pkt(pkt, type, data, len);
    if (len > (int)sizeof(pkt.data)) len = sizeof(pkt.data);
    if (betrouwbaar && len >= 3) pkt.data[2] = _tx_req_nieuw();   // zie _tx_q_ack_verwerk (data[2])
    _stuur(net_master_mac, pkt, len);
    if (betrouwbaar && len >= 3) _tx_q_toevoegen(pkt, len, pkt.data[2]);
#endif
}

void net_deel_naar_peer(int peer_idx, uint8_t type, const uint8_t* data, int len) {
#if PLATFORM_ESP32
    if (!_espnow_ok || peer_idx < 0 || peer_idx >= net_peers_cnt || !net_peers[peer_idx].bevestigd) return;
    NetPaket pkt = {};
    _deel_pkt(pkt, type, data, len);
    if (len > (int)sizeof(pkt.data)) len = sizeof(pkt.data);
    _stuur(net_peers[peer_idx].mac, pkt, len);
#endif
}

// Rechtstreeks naar één MAC (antwoord op een opstartvraag; ook als de koppeling nog niet "gepaard" heet)
void net_deel_naar_mac(const uint8_t* mac, uint8_t type, const uint8_t* data, int len) {
#if PLATFORM_ESP32
    if (!_espnow_ok || !mac || len < 0) return;
    NetPaket pkt = {};
    _deel_pkt(pkt, type, data, len);
    if (len > (int)sizeof(pkt.data)) len = sizeof(pkt.data);
    _stuur(mac, pkt, len);
#endif
}

// ─── Opstartvraag: kent een andere boordcomputer onze laatste IO-stand? (0.2.261230.7) ──────────────
// Vóór de eerste IO-cyclus, dus vóór net_setup()/WiFi: radio kort zelf aanzetten, ESP-NOW starten, op de
// gangbare kanalen een vraag uitzenden, alleen een antwoord van een vertrouwde computer aannemen (master:
// een bevestigde slave; slave: zijn master), en alles weer netjes afsluiten zodat net_loop() later gewoon
// zijn eigen ESP-NOW-start doet. Antwoord: NET_MSG_DEEL_BOOTSTAND (io_deel.ino bouwt het).
#if PLATFORM_ESP32
static volatile int _bv_len = 0;
static uint8_t*     _bv_buf = nullptr;   // heap (sizeof(NetPaket)): DRAM-BSS op de classic ESP32 is krap
static uint8_t      _bv_mac[6];
static bool _bv_vertrouwd(const uint8_t* mac) {
    if (net_modus == NET_MASTER) { int i = _zoek_peer(mac); return i >= 0 && net_peers[i].bevestigd; }
    return net_master_bekend() && _mac_gelijk(mac, net_master_mac);
}
#endif
int net_boot_stand_vragen(uint8_t* uit, int maxlen) {
#if PLATFORM_ESP32
    net_laden();
    bool iemand = false;
    if (net_modus == NET_MASTER) { for (int i = 0; i < net_peers_cnt; i++) if (net_peers[i].bevestigd) iemand = true; }
    else if (net_modus == NET_SLAVE || net_modus == NET_EXTRA) iemand = net_master_bekend();
    if (!iemand) return 0;
    if (!_bv_buf) _bv_buf = (uint8_t*)malloc(sizeof(NetPaket));
    if (!_bv_buf) return 0;
    unsigned long t0 = millis();
    wifi_mode_t oud = WiFi.getMode();
    if (!(oud & WIFI_MODE_STA)) WiFi.mode((oud & WIFI_MODE_AP) ? WIFI_AP_STA : WIFI_STA);
    if (esp_now_init() != ESP_OK) { if (WiFi.getMode() != oud) WiFi.mode(oud); return 0; }
    _bv_len = 0;
#if ESP_IDF_VERSION_MAJOR >= 5
    esp_now_register_recv_cb([](const struct esp_now_recv_info* info, const uint8_t* d, int len) {
        const uint8_t* mac = info->src_addr;
#else
    esp_now_register_recv_cb([](const uint8_t* mac, const uint8_t* d, int len) {
#endif
        if (_bv_len || len < 3 || len > (int)sizeof(NetPaket) || d[1] != NET_MSG_DEEL_BOOTSTAND) return;
        memcpy(_bv_mac, mac, 6); memcpy(_bv_buf, d, len); _bv_len = len;
    });
    static const uint8_t bc[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    _peer_registreren(bc);
    uint32_t nonce = esp_random();
    NetPaket q = {};
    q.versie = NET_PROTOCOL_VERSIE; q.type = NET_MSG_DEEL_BOOTVRAAG; q.modus = net_modus;
    strncpy(q.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    q.data[0] = NET_BOOTSTAND_MAGIC; memcpy(&q.data[1], &nonce, 4);
    const int qlen = (int)(sizeof(NetPaket) - sizeof(q.data)) + 5;
    static const uint8_t kanalen[] = {1, 6, 11, 2, 3, 4, 5, 7, 8, 9, 10, 12, 13};
    bool vast = (WiFi.status() == WL_CONNECTED);   // verbonden: het access point bepaalt het kanaal
    int n = 0, hop = 0;
    for (int ki = 0; ki < (int)sizeof(kanalen) && !n; ki++) {
        if (!vast) esp_wifi_set_channel(kanalen[ki], WIFI_SECOND_CHAN_NONE);
        hop++;
        for (int herh = 0; herh < 2 && !n; herh++) {
            esp_now_send(bc, (const uint8_t*)&q, qlen);
            unsigned long t = millis();
            while (!n && millis() - t < 60) {
                if (_bv_len) {
                    int len = _bv_len;
                    int kop = (int)(sizeof(NetPaket) - sizeof(q.data));
                    const uint8_t* d = _bv_buf + kop;
                    if (_bv_buf[0] == NET_PROTOCOL_VERSIE && len >= kop + 27 && _bv_vertrouwd(_bv_mac) &&
                        d[0] == NET_BOOTSTAND_MAGIC && memcmp(&d[1], &nonce, 4) == 0) {
                        n = len - kop; if (n > maxlen) n = maxlen;
                        memcpy(uit, d, n);
                    } else _bv_len = 0;   // niet voor ons of niet vertrouwd: verder luisteren
                }
                vTaskDelay(pdMS_TO_TICKS(2));
            }
        }
        if (vast) break;
    }
    esp_now_unregister_recv_cb();
    esp_now_deinit();
    if (WiFi.getMode() != oud) WiFi.mode(oud);
    logboek_log("ESP-NOW: opstartvraag IO-stand: %s (%d kanalen geprobeerd, %lu ms)",
                n ? "antwoord" : "geen antwoord", hop, (unsigned long)(millis() - t0));
    return n;
#else
    (void)uit; (void)maxlen;
    return 0;
#endif
}

void net_deel_naar_alle(uint8_t type, const uint8_t* data, int len, int behalve_peer) {
#if PLATFORM_ESP32
    if (!_espnow_ok || net_modus != NET_MASTER) return;
    NetPaket pkt = {};
    _deel_pkt(pkt, type, data, len);
    if (len > (int)sizeof(pkt.data)) len = sizeof(pkt.data);
    for (int i = 0; i < net_peers_cnt; i++)
        if (i != behalve_peer && net_peers[i].bevestigd) _stuur(net_peers[i].mac, pkt, len);
#endif
}

// ─── Synchrone weergave tussen boordcomputers (NET_MSG_SCHERM_SYNC) ────────────
// Zelfde idee als de webapp-sync: master en (gekoppelde) slaves met net_scherm_sync tonen hetzelfde
// scherm, CONFIG-onderdeel, METEO-tab (+ WEER-dagdetail) en VICTRON-tab. Wijzigt het scherm op een
// slave, dan stuurt die het naar de master; de master past het toe en stuurt het naar alle slaves.
// Schermen die bij dit ene toestel horen (WiFi, update, IO-config, netwerk, tijd, kalibratie, apps)
// worden nooit gedeeld, en een slave die zo'n scherm open heeft volgt even niet.
#define NET_SYNC_LEN 6
static uint8_t       _sync_laatst[NET_SYNC_LEN] = {0xFF, 0, 0, 0, 0, 0};
static unsigned long _sync_rust_tot = 0;      // na ontvangen: even niet terugsturen (toepassen loopt via de GUI-taak)
static unsigned long _sync_periodiek = 0;

static bool _sync_lokaal_scherm(int s) {
    return s == SCREEN_WIFI || s == SCREEN_OTA || s == SCREEN_IO_CFG || s == SCREEN_APPS || s == SCREEN_LUA_APP ||
           s == SCREEN_CALIBRATIE || s == SCREEN_NETWERK || s == SCREEN_BRUG || s == SCREEN_TIJD || s == SCREEN_APPSTORE ||
           s < 0 || s > SCREEN_POST;
}
static void _sync_huidig(uint8_t* b) {
    b[0] = (uint8_t)actief_scherm;
    b[1] = (actief_scherm == SCREEN_CONFIG) ? (uint8_t)cfg_sectie_huidig() : 0;
    b[2] = (uint8_t)meteo_tab;
    b[3] = (uint8_t)(meteo_detail_huidig() + 1);
    b[4] = (uint8_t)meteo_offset_huidig();
    b[5] = (uint8_t)victron_tab;
}
static bool _sync_doet_mee() {
    if (net_modus == NET_MASTER) return true;
    return net_modus == NET_SLAVE && net_gepaard && net_scherm_sync && net_master_bekend() && _master_stabiel();
}
static void _sync_stuur(const uint8_t* b, const uint8_t* behalve) {
    NetPaket p = {};
    p.versie = NET_PROTOCOL_VERSIE; p.type = NET_MSG_SCHERM_SYNC; p.modus = net_modus;
    strncpy(p.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    memcpy(p.data, b, NET_SYNC_LEN);
    if (net_modus == NET_MASTER) {
        for (int i = 0; i < net_peers_cnt; i++)
            if (net_peers[i].bevestigd && (!behalve || !_mac_gelijk(net_peers[i].mac, behalve))) _stuur(net_peers[i].mac, p, NET_SYNC_LEN);
    } else {
        _stuur(net_master_mac, p, NET_SYNC_LEN);
    }
}
// Toepassen (vanuit net_loop; de echte schermwissel gebeurt in de GUI-taak via scherm_bouwen/meteo_web_tab)
static void _sync_toepassen(const uint8_t* b) {
    int s = b[0];
    if (_sync_lokaal_scherm(s)) return;
    if (_sync_lokaal_scherm(actief_scherm) && actief_scherm != s) return;   // iemand zit hier in een eigen scherm
    memcpy(_sync_laatst, b, NET_SYNC_LEN);
    _sync_rust_tot = millis() + 800;
    if (s == SCREEN_CONFIG) {
        if (actief_scherm != SCREEN_CONFIG || cfg_sectie_huidig() != b[1]) cfg_sectie_zet(b[1]);
    } else if (s == SCREEN_BESTANDEN) {
        if (actief_scherm != SCREEN_BESTANDEN) cfg_sectie_zet(5);   // FOTO'S & BESTANDEN (reset + openen)
    } else if (s != actief_scherm) {
        hw_scherm_ga(s);
    }
    if (s == SCREEN_METEO) meteo_web_tab(b[2], (int)b[3] - 1, b[4]);
    if (s == SCREEN_VICTRON && b[5] != victron_tab && b[5] <= 1) { victron_tab = b[5]; scherm_bouwen = true; }
}
static void _sync_ontvangen(const uint8_t* mac, const NetPaket& pkt) {
    if (!_sync_doet_mee()) return;
    if (net_modus == NET_MASTER) {
        int idx = -1;
        for (int i = 0; i < net_peers_cnt; i++) if (_mac_gelijk(net_peers[i].mac, mac)) { idx = i; break; }
        if (idx < 0 || !net_peers[idx].bevestigd) return;
        _sync_toepassen(pkt.data);
        _sync_stuur(pkt.data, mac);   // doorgeven aan de andere slaves
    } else {
        if (!_mac_gelijk(mac, net_master_mac)) return;
        _sync_toepassen(pkt.data);
    }
}
// Elke ronde van net_loop: eigen wijziging melden + (master) elke 5 s de huidige stand herhalen
static void _sync_loop() {
    // .4: niet meedoen = huidige stand onthouden, zodat een slave na (her)koppelen niet zijn oude scherm naar
    // de master duwt; de master is leidend (stuurt binnen 5 s zijn stand)
    if (!_sync_doet_mee()) { if (net_modus != NET_MASTER) _sync_huidig(_sync_laatst); return; }
    unsigned long nu = millis();
    uint8_t b[NET_SYNC_LEN]; _sync_huidig(b);
    bool lokaal = _sync_lokaal_scherm(b[0]);
    if (memcmp(b, _sync_laatst, NET_SYNC_LEN) != 0) {
        if ((long)(nu - _sync_rust_tot) < 0) return;          // ontvangen stand wordt nog toegepast
        if (lokaal) return;                                    // eigen scherm: niet delen
        memcpy(_sync_laatst, b, NET_SYNC_LEN);
        _sync_stuur(b, nullptr);
        _sync_periodiek = nu;
        return;
    }
    if (net_modus == NET_MASTER && !lokaal && nu - _sync_periodiek >= 5000UL) {   // nieuwe/gemiste slaves bijwerken
        _sync_periodiek = nu;
        _sync_stuur(b, nullptr);
    }
}


// ─── Gedeelde instellingen (NET_MSG_INST_SYNC) ─────────────────────────────────
// WEERGAVE & ENERGIE + lettertype (InstSet, zie instellingen_sync.h). De master is de bron: hij stuurt
// zijn set bij elke wijziging en elke 10 s naar alle slaves. Een slave met net_inst_sync vraagt na het
// koppelen eerst de set van de master op (v = 0) en neemt die over; pas daarna stuurt hij eigen
// wijzigingen naar de master, die ze toepast en weer aan álle slaves doorgeeft (ook de afzender, zodat
// een kruisend periodiek bericht met oude waarden nooit blijft hangen).
static InstSet       _inst_laatst;
static bool          _inst_laatst_geldig = false;
static bool          _inst_van_master = false;   // slave: set van de master al ontvangen
static unsigned long _inst_periodiek = 0, _inst_verzoek = 0, _inst_rust_tot = 0;

static bool _inst_doet_mee() {
    if (net_modus == NET_MASTER) return true;
    return net_modus == NET_SLAVE && net_gepaard && net_inst_sync && net_master_bekend() && _master_stabiel();
}
static void _inst_stuur(const void* s, const uint8_t* naar) {   // s = InstSet* (geen InstSet in de signatuur: Arduino-prototypes)
    NetPaket p = {};
    p.versie = NET_PROTOCOL_VERSIE; p.type = NET_MSG_INST_SYNC; p.modus = net_modus;
    strncpy(p.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    memcpy(p.data, s, sizeof(InstSet));
    if (naar) { _stuur(naar, p, sizeof(InstSet)); return; }
    if (net_modus == NET_MASTER) {
        for (int i = 0; i < net_peers_cnt; i++) if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, p, sizeof(InstSet));
    } else {
        _stuur(net_master_mac, p, sizeof(InstSet));
    }
}
static void _inst_ontvangen(const uint8_t* mac, const NetPaket& pkt) {
    if (!_inst_doet_mee()) return;
    InstSet s; memcpy(&s, pkt.data, sizeof(InstSet));
    if (net_modus == NET_MASTER) {
        int idx = -1;
        for (int i = 0; i < net_peers_cnt; i++) if (_mac_gelijk(net_peers[i].mac, mac)) { idx = i; break; }
        if (idx < 0 || !net_peers[idx].bevestigd) return;
        if (s.v == 0) { InstSet h; inst_huidig(h); _inst_stuur(&h, mac); return; }   // verzoek van een slave
        if (s.v != INST_VERSIE) return;
        inst_toepassen(s);
        inst_huidig(_inst_laatst); _inst_laatst_geldig = true;
        _inst_stuur(&_inst_laatst, nullptr);
        _inst_periodiek = millis();
    } else {
        if (!_mac_gelijk(mac, net_master_mac) || s.v != INST_VERSIE) return;
        if (_inst_van_master && (long)(millis() - _inst_rust_tot) < 0) return;   // eigen wijziging onderweg naar de master
        inst_toepassen(s);
        _inst_van_master = true;
        inst_huidig(_inst_laatst); _inst_laatst_geldig = true;   // na toepassen: alleen échte lokale wijzigingen tellen
    }
}
static void _inst_loop() {
    if (!_inst_doet_mee()) { _inst_van_master = false; _inst_laatst_geldig = false; return; }
    unsigned long nu = millis();
    InstSet h; inst_huidig(h);
    if (net_modus == NET_SLAVE && !_inst_van_master) {
        if (nu - _inst_verzoek >= 3000UL) {
            _inst_verzoek = nu;
            InstSet vraag; memset(&vraag, 0, sizeof(vraag));   // v = 0: verzoek
            _inst_stuur(&vraag, nullptr);
        }
        return;
    }
    if (!_inst_laatst_geldig) { _inst_laatst = h; _inst_laatst_geldig = true; _inst_periodiek = nu; return; }
    if (memcmp(&h, &_inst_laatst, sizeof(InstSet)) != 0) {
        _inst_laatst = h;
        _inst_stuur(&h, nullptr);
        _inst_periodiek = nu;
        _inst_rust_tot = nu + 1500UL;
        return;
    }
    if (net_modus == NET_MASTER && nu - _inst_periodiek >= 10000UL) { _inst_periodiek = nu; _inst_stuur(&h, nullptr); }
}

#if ESP_IDF_VERSION_MAJOR >= 5
// IDF 5.x: typedef esp_now_recv_info_t bestaat niet altijd — gebruik struct direct
static void _net_ontvangen_cb(const struct esp_now_recv_info* info, const uint8_t* data, int len) {
    const uint8_t* mac = info->src_addr;
#else
static void _net_ontvangen_cb(const uint8_t* mac, const uint8_t* data, int len) {
#endif
    if (len < 3 || len > (int)sizeof(NetPaket) || !_rx_q_buf) return;
    uint8_t tail = _rx_tail;
    uint8_t next = (tail + 1) % NET_RX_Q;
    netd.rx++;
    if (next == _rx_head) { netd.rx_vol++; return; }  // queue vol, pakket weggooien
    { uint8_t diepte = (uint8_t)((tail - _rx_head + NET_RX_Q) % NET_RX_Q) + 1; if (diepte > netd.q_max) netd.q_max = diepte; }
    memcpy(_rx_q_mac[tail], mac, 6);
    memcpy(&_rx_q_buf[tail], data, min(len, (int)sizeof(NetPaket)));
    _rx_q_len[tail] = len;
    _rx_tail = next;  // publiceer NADAT data geschreven is
}

#endif  // PLATFORM_ESP32

// ─── Verzend-functies ─────────────────────────────────────────────────────────
void net_pair_sturen() {
#if PLATFORM_ESP32
    if (!_espnow_ok) return;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_PAIR_REQ;
    pkt.modus  = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    // 0.2.261231.1: niet meer de pincode zelf, maar '#' + zout (8) + eerste 8 bytes van de hash. De master
    // rekent de daar ingetikte pincode zelf na. (Een oudere master herkent dit niet als pincode: koppelen
    // lukt dan pas als de master ook bijgewerkt is.)
    pkt.data[0] = '#';
    pin_eigenaar_koppel_info(&pkt.data[1], &pkt.data[9]);
    static const uint8_t broadcast[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    _stuur(broadcast, pkt, 17);
    net_pair_wacht = true;
    net_status = "Pairing verzoek verstuurd...";
    _last_pair_req = millis();
#endif
}

void net_pair_bevestigen(int idx) {
    if (idx < 0 || idx >= net_peers_cnt) return;
#if PLATFORM_ESP32
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_PAIR_ACK;
    pkt.modus  = NET_MASTER;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    pkt.data[0] = NET_KANAAL_MAGIC; pkt.data[1] = _mz_k ? _mz_eigen : _eigen_kanaal();   // .4: eigen kanaal meegeven
    _stuur(net_peers[idx].mac, pkt, 2);
#endif
    net_peers[idx].bevestigd = true;
#if PLATFORM_ESP32
    _comp_toekennen(idx);   // computernummer voor gedeelde IO
#endif
    if (net_pair_pending == idx) net_pair_pending = -1;
    // Volgende openstaande request tonen
    for (int i = 0; i < net_peers_cnt; i++) {
        if (!net_peers[i].bevestigd) { net_pair_pending = i; break; }
    }
    net_opslaan();
    net_status = String("Gepaard: ") + net_peers[idx].naam;
#if PLATFORM_ESP32
    net_io_namen_sturen();   // stuur kanaalnamen direct
    _io_sync_reset = true;   // forceer volledige IO_STATE (snapshot overslaan)
    net_io_sturen();         // stuur huidige IO staat
    net_app_staat_sturen();  // stuur huidige vaarmodus + verlichting
    net_info_sync_sturen();  // stuur boot/eigenaar info + PIN
    net_app_lijst_sturen();  // stuur geïnstalleerde app-lijst
    net_staat_aanvragen(idx); // verzoek slave-staat (herstel na herstart)
    net_tijd_sturen();        // stuur eigen tijd als slave geen NTP heeft
#endif
    scherm_bouwen = true;
}

void net_pair_weigeren(int idx) {
    if (idx < 0 || idx >= net_peers_cnt) return;
#if PLATFORM_ESP32
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_PAIR_REJ;
    pkt.modus  = NET_MASTER;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    _stuur(net_peers[idx].mac, pkt, 0);
#endif
    for (int i = idx; i < net_peers_cnt - 1; i++) net_peers[i] = net_peers[i + 1];
    net_peers_cnt--;
    net_pair_pending = -1;
    for (int i = 0; i < net_peers_cnt; i++)
        if (!net_peers[i].bevestigd) { net_pair_pending = i; break; }
    scherm_bouwen = true;
}

void net_peer_verwijder(int idx) {
    if (idx < 0 || idx >= net_peers_cnt) return;
#if PLATFORM_ESP32
    // Stuur ONTKOPPEL aan bevestigde peers zodat zij weten dat ze verwijderd zijn
    if (_espnow_ok && net_peers[idx].bevestigd) {
        NetPaket pkt = {};
        pkt.versie = NET_PROTOCOL_VERSIE;
        pkt.type   = NET_MSG_ONTKOPPEL;
        pkt.modus  = NET_MASTER;
        strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
        _stuur(net_peers[idx].mac, pkt, 0);
    }
#endif
    for (int i = idx; i < net_peers_cnt - 1; i++) net_peers[i] = net_peers[i + 1];
    net_peers_cnt--;
    if (net_pair_pending == idx) net_pair_pending = -1;
    else if (net_pair_pending > idx) net_pair_pending--;
    net_opslaan();
    scherm_bouwen = true;
}

void net_staat_aanvragen(int peer_idx) {
#if PLATFORM_ESP32
    if (!_espnow_ok || peer_idx < 0 || peer_idx >= net_peers_cnt) return;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_STATE_REQ;
    pkt.modus  = NET_MASTER;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    _stuur(net_peers[peer_idx].mac, pkt, 0);
#endif
}

void net_tijd_sturen() {
#if PLATFORM_ESP32
    if (!_espnow_ok || net_modus == NET_STANDALONE) return;
    time_t nu = time(nullptr);
    if (nu < 1700000000UL) return;  // geen geldige NTP-tijd
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_TIJD;
    pkt.modus  = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    memcpy(pkt.data, &nu, sizeof(time_t));
    static const uint8_t broadcast[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    _stuur(broadcast, pkt, sizeof(time_t));
#endif
}

// ─── App-bericht achtergrond-router (Core 0) — forward declaraties ───────────
#if PLATFORM_ESP32
struct _NetAppFwdMsg {
    uint8_t van_mac[6];
    uint8_t data[LUA_NET_ID_LEN + LUA_NET_KEY_LEN + LUA_NET_VAL_LEN];
    int     dlen;
};
static QueueHandle_t _app_fwd_q = nullptr;
#endif

// ─── Bericht verwerking ───────────────────────────────────────────────────────
#if PLATFORM_ESP32
static void _verwerk(const uint8_t* mac, const NetPaket& pkt) {
    if (pkt.versie != NET_PROTOCOL_VERSIE) return;

    int idx = _zoek_peer(mac);
    if (idx >= 0) { net_peers[idx].laast_gezien = millis(); net_peers[idx].actief = true; }

    switch (pkt.type) {

    case NET_MSG_PAIR_REQ: {
        if (net_modus != NET_MASTER) return;
        // Extraheer PIN uit data[0..3]
        // Oudere slave: 4 cijfers (de pincode zelf). Nieuwere (0.2.261231.1): '#' + zout + hash-begin.
        char req_pin[5] = "0000";
        bool req_hash = (pkt.data[0] == '#');
        if (req_hash) strcpy(req_pin, "#");
        else if (pkt.data[0] >= '0' && pkt.data[0] <= '9') {
            memcpy(req_pin, pkt.data, 4); req_pin[4] = '\0';
        }
        if (idx < 0) {
            if (net_peers_cnt >= NET_MAX_PEERS) return;
            idx = net_peers_cnt++;
            memcpy(net_peers[idx].mac, mac, 6);
            net_peers[idx].bevestigd    = false;
            net_peers[idx].actief       = true;
            net_peers[idx].laast_gezien = millis();
            net_peers[idx].io_modules   = 0;
            net_peers[idx].io_kanalen   = 0;
            net_peers[idx].pin[0]       = '\0';
            net_peers[idx].pin_h_ok     = false;
            net_peers[idx].comp_nr      = 0;
            net_peers[idx].scherm_actief    = false;
            net_peers[idx].scherm_actief_ms = 0;
        }
        net_peers[idx].modus = pkt.modus;
        strncpy(net_peers[idx].naam, pkt.naam, NET_NAAM_LEN - 1);
        memcpy(net_peers[idx].pin, req_pin, 5);
        net_peers[idx].pin_h_ok = req_hash;
        if (req_hash) { memcpy(net_peers[idx].pin_zout, &pkt.data[1], 8); memcpy(net_peers[idx].pin_h8, &pkt.data[9], 8); }
        net_peers[idx].laast_gezien = millis();

        if (pkt.modus == NET_HEADLESS) {
            // Headless: direct accepteren zonder PIN-controle
            net_pair_bevestigen(idx);
        } else if (net_peers[idx].bevestigd) {
            // Al gepaard + zelfde PIN → auto-accepteren (herverbinding na herstart)
            if (req_hash || (strlen(req_pin) == 4 && memcmp(req_pin, net_peers[idx].pin, 4) == 0)) {
                net_pair_bevestigen(idx);
            } else {
                // PIN gewijzigd: verwijder bevestiging en toon in beschikbare lijst
                net_peers[idx].bevestigd = false;
                scherm_bouwen = true;
            }
        } else {
            // Nieuw apparaat of eerder geweigerd: toon in "BESCHIKBAAR" lijst.
            // net_pair_pending wordt NIET automatisch gezet — gebruiker klikt KOPPELEN.
            scherm_bouwen = true;
        }
        break;
    }

    case NET_MSG_PAIR_ACK:
        if (net_modus == NET_MASTER) return;
        _hop_hit_ms = millis();
        memcpy(net_master_mac, mac, 6);
        net_gepaard    = true;
        net_pair_wacht = false;
        net_status     = String("Gepaard met: ") + pkt.naam;
        net_opslaan();
        net_peer_info_sturen();  // rapporteer lokale IO aan master
        _slave_kanaal_uit_pakket(mac, pkt, "koppelen");
        break;

    case NET_MSG_KANAAL:   // master zoekt ons op een ander kanaal en vertelt waar hij zit (.4)
        if (net_modus == NET_MASTER) return;
        logboek_log("ESP-NOW: master zocht ons op kanaal %u, hij zit op kanaal %u", (unsigned)_eigen_kanaal(), (unsigned)pkt.data[1]);
        _slave_kanaal_uit_pakket(mac, pkt, "kanaal-zoeken");
        break;

    case NET_MSG_PAIR_REJ:
        net_pair_wacht = false;
        net_gepaard    = false;
        net_status     = "Pairing geweigerd";
        break;

    case NET_MSG_ONTKOPPEL:
        // Slave: master heeft ons actief verwijderd
        if (net_modus == NET_MASTER) return;
        if (!_mac_gelijk(mac, net_master_mac)) return;  // alleen van onze eigen master
        net_gepaard    = false;
        net_pair_wacht = false;
        _last_master_hb = 0;
        memset(net_master_mac, 0, 6);
        net_opslaan();
        net_status = "Ontkoppeld door master";
        scherm_bouwen  = true;
        break;

    case NET_MSG_HEARTBEAT:
        if (net_modus != NET_MASTER) _hop_hit_ms = millis();
        // Slave: registreer ontvangst voor heartbeat-timeout detectie
        if (net_modus != NET_MASTER) _last_master_hb = millis();
        // Heartbeat van de eigen master = nog gekoppeld (deed vroeger IO_STATE, zie gedeelde IO)
        if (net_modus != NET_MASTER && net_master_bekend() && _mac_gelijk(mac, net_master_mac)) net_gepaard = true;
        _slave_kanaal_uit_pakket(mac, pkt, "heartbeat");
        if (idx >= 0 && _espnow_ok) {
            NetPaket ack = {};
            ack.versie = NET_PROTOCOL_VERSIE;
            ack.type   = NET_MSG_HB_ACK;
            ack.modus  = net_modus;
            strncpy(ack.naam, net_eigen_naam, NET_NAAM_LEN - 1);
            _stuur(mac, ack, 0);
            // Vernieuw module-telling op master elke 60s
            static unsigned long _last_peer_info = 0;
            if (millis() - _last_peer_info >= 60000UL) {
                _last_peer_info = millis();
                net_peer_info_sturen();
            }
        }
        break;

    case NET_MSG_HB_ACK:
        if (idx >= 0) net_peers[idx].actief = true;
        break;

    case NET_MSG_IO_STATE:
    case NET_MSG_IO_NAMEN:
        // 0.2.261129.3: niet meer gebruikt. Een slave neemt de kanalen van de master niet meer over
        // in zijn eigen arrays (dan stopte hij met zijn eigen modules aansturen); zie io_deel.h.
        break;

    case NET_MSG_DEEL_STATE:
    case NET_MSG_DEEL_NAMEN:
    case NET_MSG_DEEL_ZET:
    case NET_MSG_DEEL_LAMP:
    case NET_MSG_DEEL_NR:
    case NET_MSG_DEEL_PANEEL:
    case NET_MSG_DEEL_MELD:
    case NET_MSG_DEEL_UPDATE:
    case NET_MSG_DEEL_WIFI:
    case NET_MSG_DEEL_CRASH:
    case NET_MSG_DEEL_SLOT:
    case NET_MSG_DEEL_KAMER:
    case NET_MSG_DEEL_BOOTVRAAG:
    case NET_MSG_DEEL_WENS: {
        int dlen = _rx_len_huidig - (int)(sizeof(NetPaket) - sizeof(pkt.data));
        if (dlen < 0) dlen = 0;
        if (dlen > (int)sizeof(pkt.data)) dlen = sizeof(pkt.data);
        // Betrouwbare berichten van een slave (data[2] = req_id) bevestigen
        if (net_modus == NET_MASTER && idx >= 0 && net_peers[idx].bevestigd &&
            (pkt.type == NET_MSG_DEEL_LAMP || pkt.type == NET_MSG_DEEL_WENS || pkt.type == NET_MSG_DEEL_UPDATE || pkt.type == NET_MSG_DEEL_CRASH ||
             (pkt.type == NET_MSG_DEEL_SLOT && pkt.data[0] == 2)) && dlen >= 3)
            _stuur_cmd_ack(mac, pkt.data[2]);
        io_deel_ontvang(mac, idx, pkt.type, pkt.data, dlen);
        break;
    }

    case NET_MSG_IO_TOGGLE: {
        if (net_modus != NET_MASTER) break;
        if (idx < 0 || !net_peers[idx].bevestigd) break;  // alleen bevestigde slaves
        uint8_t kanaal = pkt.data[0];
        uint8_t staat  = pkt.data[1];   // IO_AAN / IO_UIT / 0xFF=toggle
        uint8_t req_id = pkt.data[2];
        int n = io_zichtbaar();
        if (kanaal >= (uint8_t)n || kanaal >= MAX_IO_KANALEN) break;
        if (staat == NET_IO_TOGGLE) {
            bool aan = (io_output[kanaal] == IO_AAN || io_output[kanaal] == IO_INV_AAN);
            io_output[kanaal] = aan ? IO_UIT : IO_AAN;
        } else {
            io_output[kanaal] = staat;
        }
        io_gewijzigd[kanaal] = true;
        io_direct_aanvraag   = true;
        _stuur_cmd_ack(mac, req_id);
        break;
    }

    case NET_MSG_IO_NAAM: {
        if (net_modus != NET_MASTER) break;
        if (idx < 0 || !net_peers[idx].bevestigd) break;  // alleen bevestigde slaves
        uint8_t     staat      = pkt.data[0];
        uint8_t     match_type = pkt.data[1];  // 0=exact, 1=prefix
        uint8_t     req_id     = pkt.data[2];
        const char* naam       = (const char*)&pkt.data[3];

        // Virtuele lampgroep-schakelnaam ("**IL_<N>") — geen fysiek kanaal,
        // zie io_apparaat_toggle()/io_apparaat_staat3() in io.ino.
        int lamp_nr = io_il_lamp_nr(naam);
        if (lamp_nr > 0) {
            if (staat == NET_IO_TOGGLE) lamp_aan[lamp_nr] = !lamp_aan[lamp_nr];
            else                        lamp_aan[lamp_nr] = (staat == IO_AAN);
            io_verlichting_update();
            _stuur_cmd_ack(mac, req_id);
            break;
        }

        int n = io_zichtbaar();
        for (int k = 0; k < n && k < MAX_IO_KANALEN; k++) {
            bool match = (match_type == 1)
                ? io_naam_match(k, naam)
                : (strncmp(io_namen[k], naam, IO_NAAM_LEN) == 0);
            if (!match) continue;
            if (staat == NET_IO_TOGGLE) {
                bool aan = (io_output[k] == IO_AAN || io_output[k] == IO_INV_AAN);
                io_output[k] = aan ? IO_UIT : IO_AAN;
            } else {
                io_output[k] = staat;
            }
            io_gewijzigd[k] = true;
        }
        io_direct_aanvraag = true;
        _stuur_cmd_ack(mac, req_id);
        break;
    }

    case NET_MSG_SCHERM_STATUS:
        if (net_modus != NET_MASTER) break;
        if (idx >= 0 && net_peers[idx].bevestigd) {
            net_peers[idx].scherm_actief    = (pkt.data[0] != 0);
            net_peers[idx].scherm_actief_ms = millis();
        }
        break;

    case NET_MSG_SCHERM_SYNC:
        _sync_ontvangen(mac, pkt);
        break;

    case NET_MSG_INST_SYNC:
        _inst_ontvangen(mac, pkt);
        break;

    case NET_MSG_CMD_ACK:
        if (net_modus == NET_MASTER) break;
        if (!net_master_bekend() || !_mac_gelijk(mac, net_master_mac)) break;
        _tx_q_ack_verwerk(pkt.data[0]);
        break;

    case NET_MSG_APP_STATE: {
        if (pkt.modus == NET_MASTER && net_modus != NET_MASTER &&
            net_master_bekend() && _mac_gelijk(mac, net_master_mac)) {
            // Van master → slave: de master beslist over vaarmodus en verlichting. Sinds de gedeelde IO drijft
            // de slave zijn eigen modules, dus bij een ECHTE wijziging ook zijn eigen verlichting herberekenen
            // (een herhaald bericht met dezelfde stand is geen gebeurtenis: handmatige schakelingen blijven staan).
            bool anders = vaar_modus != (byte)pkt.data[0] || licht_instelling != (byte)pkt.data[1] ||
                          licht_cfg_idx != (byte)pkt.data[2];
            vaar_modus       = (byte)pkt.data[0];
            licht_instelling = (byte)pkt.data[1];
            licht_cfg_idx    = (byte)pkt.data[2];
            if (anders) io_verlichting_update();
            // 0.2.261231.1: alleen bij een echte wijziging hertekenen (de master herhaalt dit bericht)
            if (anders && actief_scherm == SCREEN_MAIN) scherm_bouwen = true;
        } else if (pkt.modus != NET_MASTER && net_modus == NET_MASTER &&
                   idx >= 0 && net_peers[idx].bevestigd) {
            uint8_t req = (_rx_len_huidig >= (int)(sizeof(NetPaket) - sizeof(pkt.data)) + 8) ? pkt.data[7] : 0;
            if (req) _stuur_cmd_ack(mac, req);   // 0.2.261205.1: slave herhaalt tot deze bevestiging
            if (_boot_sync_actief) {
                // Boot-sync venster: neem staat over van peer met hoogste uptime
                uint32_t peer_uptime = 0;
                memcpy(&peer_uptime, &pkt.data[3], sizeof(uint32_t));
                if (peer_uptime > _boot_sync_beste_ms) {
                    _boot_sync_beste_ms  = peer_uptime;
                    _boot_sync_vaar      = pkt.data[0];
                    _boot_sync_licht     = pkt.data[1];
                    _boot_sync_cfg       = pkt.data[2];
                }
            } else {
                // Normale werking: verwerk slave-staat en broadcast naar alle slaves
                if (vaar_modus == (byte)pkt.data[0] && licht_instelling == (byte)pkt.data[1] && licht_cfg_idx == (byte)pkt.data[2]) break;
                vaar_modus       = (byte)pkt.data[0];
                licht_instelling = (byte)pkt.data[1];
                licht_cfg_idx    = (byte)pkt.data[2];
                io_verlichting_update();
                io_direct_aanvraag = true;
                net_app_staat_sturen();
            }
        }
        break;
    }

    case NET_MSG_INFO_SYNC:
        if (net_modus == NET_MASTER) break;
        // Alleen van de eigen master (hierin zit o.a. de hoofdpincode; vóór 0.2.261231.1 nam elke afzender mee)
        if (!net_master_bekend() || !_mac_gelijk(mac, net_master_mac)) break;
        info_sync_verwerken(pkt.data[0], pkt.data);
        break;

    case NET_MSG_INFO_UPDATE:
        if (net_modus != NET_MASTER) break;
        if (idx < 0 || !net_peers[idx].bevestigd) break;
        info_update_verwerken(pkt.data[0], pkt.data);
        net_info_sync_sturen();  // herbroadcast bijgewerkte info
        if (actief_scherm == SCREEN_INFO) scherm_bouwen = true;
        break;

    case NET_MSG_PEER_INFO:
        if (net_modus != NET_MASTER || idx < 0) break;
        net_peers[idx].io_modules = pkt.data[0];
        net_peers[idx].io_kanalen = pkt.data[1];
        break;

    case NET_MSG_APP_LIST:
        if (net_modus == NET_MASTER) break;
        app_master_lijst_verwerken(pkt.data, sizeof(pkt.data));
        if (actief_scherm == SCREEN_APPS) scherm_bouwen = true;
        break;

    case NET_MSG_APP_DATA: {
        // Lokaal enqueueren voor Lua runtime (Core 1)
        if (lua_net_q_cnt < LUA_NET_Q_SIZE) {
            memcpy(lua_net_q[lua_net_q_cnt].id,  pkt.data,                                    LUA_NET_ID_LEN);
            memcpy(lua_net_q[lua_net_q_cnt].key, pkt.data + LUA_NET_ID_LEN,                   LUA_NET_KEY_LEN);
            memcpy(lua_net_q[lua_net_q_cnt].val, pkt.data + LUA_NET_ID_LEN + LUA_NET_KEY_LEN, LUA_NET_VAL_LEN);
            lua_net_q[lua_net_q_cnt].id [LUA_NET_ID_LEN  - 1] = '\0';
            lua_net_q[lua_net_q_cnt].key[LUA_NET_KEY_LEN - 1] = '\0';
            lua_net_q[lua_net_q_cnt].val[LUA_NET_VAL_LEN - 1] = '\0';
            lua_net_q_cnt++;
        }
        // Master: doorsturen via achtergrond-taak op Core 0 (niet-blokkerend)
        if (net_modus == NET_MASTER && _app_fwd_q) {
            _NetAppFwdMsg fwd;
            memcpy(fwd.van_mac, mac, 6);
            fwd.dlen = LUA_NET_ID_LEN + LUA_NET_KEY_LEN + LUA_NET_VAL_LEN;
            memcpy(fwd.data, pkt.data, fwd.dlen);
            xQueueSend(_app_fwd_q, &fwd, 0);  // laat vallen als queue vol
        }
        break;
    }

    case NET_MSG_TIJD: {
        // Tijdstip ontvangen van een peer — accepteren als eigen klok niet gesynchroniseerd is
        if (sizeof(time_t) <= sizeof(pkt.data)) {
            time_t epoch;
            memcpy(&epoch, pkt.data, sizeof(time_t));
            ntp_vanaf_net(epoch);
        }
        break;
    }

    case NET_MSG_STATE_REQ: {
        if (net_modus != NET_MASTER) {
            // Leer master-MAC uit het pakket als die nog niet bekend is
            if (!net_master_bekend()) memcpy(net_master_mac, mac, 6);
            net_app_staat_sturen();
        }
        break;
    }

    }
}
#endif  // PLATFORM_ESP32 (_verwerk)

// ─── IO synchronisatie ────────────────────────────────────────────────────────
// Maximaal aantal kanalen per IO_STATE pakket: 1 + 3*cnt ≤ 220 → cnt ≤ 73, gebruik 72
#define NET_IO_MAX_PER_PKT 72
// Namen per IO_NAMEN pakket: (220-2) / IO_NAAM_LEN = 18
#define NET_IO_NAMEN_PER_PKT 18

// IO_STATE — alleen sturen bij wijziging of na 30s (betrouwbaarheid).
// Intern snapshot voorkomt onnodige pakketten wanneer niets veranderd is.
void net_io_sturen() {
#if PLATFORM_ESP32
    return;   // 0.2.261129.3: vervangen door gedeelde IO (io_deel_loop)
    if (net_modus != NET_MASTER || !_espnow_ok) return;
    int cnt = io_zichtbaar();
    if (cnt > NET_IO_MAX_PER_PKT) cnt = NET_IO_MAX_PER_PKT;

    // Snapshot vergelijking — sla over als niets veranderd en timer niet verlopen
    static uint8_t _snap_output[NET_IO_MAX_PER_PKT];
    static uint8_t _snap_input [NET_IO_MAX_PER_PKT];
    static int     _snap_cnt = -1;

    bool gewijzigd = (_io_sync_reset || _snap_cnt != cnt);
    if (!gewijzigd) {
        for (int i = 0; i < cnt; i++) {
            uint8_t in_nu = io_input[i] ? 1 : 0;
            if (_snap_output[i] != io_output[i] || _snap_input[i] != in_nu) {
                gewijzigd = true; break;
            }
        }
    }
    unsigned long nu = millis();
    bool tijd_verlopen = (nu - _last_io_sync >= 30000UL);
    if (!gewijzigd && !tijd_verlopen) return;

    _io_sync_reset = false;
    _last_io_sync  = nu;
    _snap_cnt = cnt;
    for (int i = 0; i < cnt; i++) {
        _snap_output[i] = io_output[i];
        _snap_input [i] = io_input[i] ? 1 : 0;
    }

    if (cnt <= 0) return;
    uint8_t ucnt = (uint8_t)cnt;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_IO_STATE;
    pkt.modus  = NET_MASTER;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    pkt.data[0] = ucnt;
    for (int i = 0; i < ucnt; i++) pkt.data[1 + i]          = io_output[i];
    for (int i = 0; i < ucnt; i++) pkt.data[1 + ucnt + i]   = io_input[i] ? 1 : 0;
    for (int i = 0; i < ucnt; i++) pkt.data[1 + 2*ucnt + i] = io_richting[i];
    int state_len = 1 + 3 * ucnt;
    for (int i = 0; i < net_peers_cnt; i++)
        if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, pkt, state_len);
#endif
}

// IO_NAMEN — traag (elke 5s) of direct na pairing
void net_io_namen_sturen() {
#if PLATFORM_ESP32
    return;   // 0.2.261129.3: vervangen door gedeelde IO (io_deel_loop)
    if (net_modus != NET_MASTER || !_espnow_ok) return;
    int cnt = io_zichtbaar();
    if (cnt <= 0) return;
    if (cnt > NET_IO_MAX_PER_PKT) cnt = NET_IO_MAX_PER_PKT;
    uint8_t ucnt = (uint8_t)cnt;

    int offset = 0;
    while (offset < ucnt) {
        int chunk = min(NET_IO_NAMEN_PER_PKT, (int)ucnt - offset);
        NetPaket np = {};
        np.versie = NET_PROTOCOL_VERSIE;
        np.type   = NET_MSG_IO_NAMEN;
        np.modus  = NET_MASTER;
        strncpy(np.naam, net_eigen_naam, NET_NAAM_LEN - 1);
        np.data[0] = (uint8_t)offset;
        np.data[1] = (uint8_t)chunk;
        for (int j = 0; j < chunk; j++)
            memcpy(&np.data[2 + j * IO_NAAM_LEN], io_namen[offset + j], IO_NAAM_LEN);
        int nlen = 2 + chunk * IO_NAAM_LEN;
        for (int i = 0; i < net_peers_cnt; i++)
            if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, np, nlen);
        offset += chunk;
    }
#endif
}

// ─── Bedient dit apparaat de IO zelf? ────────────────────────────────────────
// Master en standalone sturen altijd zelf aan. Een slave/extra doet dat óók
// zolang hij niet daadwerkelijk aan een master gekoppeld is: een verse unit
// staat standaard op NET_SLAVE (zie net_laden), en zonder deze fallback
// verdwenen alle schakelopdrachten in _stuur_io_*() — die keren namelijk
// direct terug als !net_gepaard. Gevolg was: PANEEL-knoppen en de AAN/UIT
// in het IO-scherm deden niets, terwijl de vaarmodus- en verlichtingsknoppen
// wél werkten (io_verlichting_update schrijft io_output[] altijd lokaal).
// Zelfde voorwaarde als _io_achtergrond_taak() en io_verlichting_update().
bool net_io_lokaal() {
#if PLATFORM_ESP32
    return (net_modus == NET_MASTER || net_modus == NET_STANDALONE || !net_gepaard);
#else
    return true;
#endif
}

// ─── Interne helper: stuur IO-staat (index) naar master ──────────────────────
#if PLATFORM_ESP32
static void _stuur_io_toggle(int kanaal, uint8_t staat) {
    if (!_espnow_ok || !net_gepaard) return;
    NetPaket pkt = {};
    pkt.versie  = NET_PROTOCOL_VERSIE;
    pkt.type    = NET_MSG_IO_TOGGLE;
    pkt.modus   = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    pkt.data[0] = (uint8_t)kanaal;
    pkt.data[1] = staat;
    pkt.data[2] = _tx_req_nieuw();   // voor NET_MSG_CMD_ACK-correlatie, zie _tx_q_*
    _stuur(net_master_mac, pkt, 3);
    _tx_q_toevoegen(pkt, 3, pkt.data[2]);
}

static void _stuur_io_naam(const char* naam, uint8_t staat, uint8_t match_type) {
    if (!_espnow_ok || !net_gepaard) return;
    NetPaket pkt = {};
    pkt.versie  = NET_PROTOCOL_VERSIE;
    pkt.type    = NET_MSG_IO_NAAM;
    pkt.modus   = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    pkt.data[0] = staat;
    pkt.data[1] = match_type;
    pkt.data[2] = _tx_req_nieuw();
    strncpy((char*)&pkt.data[3], naam, IO_NAAM_LEN - 1);
    int len = 3 + IO_NAAM_LEN;
    _stuur(net_master_mac, pkt, len);
    _tx_q_toevoegen(pkt, len, pkt.data[2]);
}
#endif

// ─── Kanaalbediening ──────────────────────────────────────────────────────────
// 0.2.261129.3: per kanaal beslissen. Een eigen kanaal (io_is_lokaal) schakelt dit apparaat zelf;
// een kanaal van een andere computer gaat als opdracht naar die computer (io_deel_zet), die zijn
// eigen veiligheidsregels toepast. Dus ook een gekoppelde slave stuurt zijn eigen modules gewoon aan.
static void _kanaal_zet(int k, uint8_t staat) {   // staat = IO_AAN / IO_UIT / NET_IO_TOGGLE
    if (k < 0 || k >= io_totaal()) return;
    {   // Slot-uitgang: via de slotlogica (master beslist, logboek). Aanroepers zijn het toestel zelf (IO-scherm, ook
        // van een slave) of de eigenaar (IO-tab webapp). Veilig gekozen: de regels van een boordcomputer (afsluiten
        // altijd, openen volgens modus + zones van dit apparaat; zonder pincode, dus anders niet).
        if (slot_is_uitgang(k)) {
            int id = slot_deur_van_kanaal(k);
            if (id) {
                bool dicht = (staat == NET_IO_TOGGLE) ? !slot_is_dicht(id) : (staat == IO_AAN || staat == IO_INV_AAN);
                slot_scherm_zet(id, dicht, "", "IO-bediening", nullptr, nullptr, nullptr);
            }
            return;
        }
    }
    if (!io_is_lokaal(k)) { io_deel_zet(k, staat); return; }
    if (staat == NET_IO_TOGGLE) {
        bool aan = (io_output[k] == IO_AAN || io_output[k] == IO_INV_AAN);
        io_output[k] = aan ? IO_UIT : IO_AAN;
    } else {
        io_output[k] = staat;
    }
    io_gewijzigd[k]    = true;
    io_direct_aanvraag = true;
    io_handmatig_gezet(k);   // BKOS-gestuurde uitgang (L_/IL_/vaarmodus-relais): handmatige stand respecteren
}

void net_io_kanaal_zet(int kanaal, uint8_t staat) { _kanaal_zet(kanaal, staat); }
void net_io_kanaal_toggle(int kanaal)             { _kanaal_zet(kanaal, NET_IO_TOGGLE); }

void net_io_naam_zet(const char* naam, uint8_t staat) {
    int n = io_totaal();
    for (int k = 0; k < n; k++)
        if (strncmp(io_namen[k], naam, IO_NAAM_LEN) == 0) _kanaal_zet(k, staat);
}

void net_io_naam_toggle(const char* naam) {
    int n = io_totaal();
    for (int k = 0; k < n; k++)
        if (strncmp(io_namen[k], naam, IO_NAAM_LEN) == 0) _kanaal_zet(k, NET_IO_TOGGLE);
}

void net_io_apparaat_zet(const char* prefix, uint8_t staat) {
    int n = io_totaal();
    for (int k = 0; k < n; k++)
        if (io_naam_match(k, prefix)) _kanaal_zet(k, staat);
}

// Bidirectioneel: slave → master (gebruiker wijzigt iets op slave),
//                 master → alle slaves (master wil slaves in sync houden).
void net_app_staat_sturen() {
#if PLATFORM_ESP32
    if (!_espnow_ok) return;
    NetPaket pkt = {};
    pkt.versie  = NET_PROTOCOL_VERSIE;
    pkt.type    = NET_MSG_APP_STATE;
    pkt.modus   = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    pkt.data[0] = (uint8_t)vaar_modus;
    pkt.data[1] = (uint8_t)licht_instelling;
    pkt.data[2] = (uint8_t)licht_cfg_idx;
    uint32_t uptime = (uint32_t)millis();
    memcpy(&pkt.data[3], &uptime, sizeof(uint32_t));
    if (net_modus == NET_MASTER) {
        for (int i = 0; i < net_peers_cnt; i++)
            if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, pkt, 7);
    } else if (net_master_bekend()) {
        // Altijd sturen als master-MAC bekend is — ook tijdens boot-sync vóór PAIR_ACK.
        // 0.2.261205.1: met req_id in data[7] + snelle herhaling tot de master bevestigt. Was één los pakket:
        // ging dat verloren, dan veranderde de vaarmodus op de master (en dus de lampen) nooit.
        pkt.data[7] = _tx_req_nieuw();
        _stuur(net_master_mac, pkt, 8);
        if (net_gepaard) _tx_q_toevoegen(pkt, 8, pkt.data[7]);
    }
#endif
}

void net_io_apparaat_toggle(const char* prefix) {
    io_apparaat_toggle(prefix);   // eigen kanalen lokaal, kanalen van andere computers via io_deel_zet
    io_direct_aanvraag = true;
}

// ─── Info sync verzend-functies ───────────────────────────────────────────────
void net_data_broadcast(uint8_t type, const uint8_t* data, int len) {
#if PLATFORM_ESP32
    if (!_espnow_ok || net_modus != NET_MASTER) return;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = type;
    pkt.modus  = NET_MASTER;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    if (len > 0) memcpy(pkt.data, data, min(len, (int)sizeof(pkt.data)));
    for (int i = 0; i < net_peers_cnt; i++)
        if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, pkt, len);
#endif
}

void net_data_naar_master(uint8_t type, const uint8_t* data, int len) {
#if PLATFORM_ESP32
    if (!_espnow_ok || !net_gepaard) return;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = type;
    pkt.modus  = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    if (len > 0) memcpy(pkt.data, data, min(len, (int)sizeof(pkt.data)));
    _stuur(net_master_mac, pkt, len);
#endif
}

void net_peer_info_sturen() {
#if PLATFORM_ESP32
    if (!_espnow_ok || !net_gepaard || net_modus == NET_MASTER) return;
    uint8_t buf[2] = {(uint8_t)min(io_aparaten_cnt, 255), (uint8_t)min(io_kanalen_cnt, 255)};
    net_data_naar_master(NET_MSG_PEER_INFO, buf, 2);
#endif
}

// ─── App netwerk-communicatie ────────────────────────────────────────────────
void net_app_data_sturen(const char* app_id, const char* key, const char* val) {
#if PLATFORM_ESP32
    if (!_espnow_ok) return;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_APP_DATA;
    pkt.modus  = net_modus;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    strncpy((char*)pkt.data,                                app_id, LUA_NET_ID_LEN  - 1);
    strncpy((char*)pkt.data + LUA_NET_ID_LEN,              key,    LUA_NET_KEY_LEN - 1);
    strncpy((char*)pkt.data + LUA_NET_ID_LEN + LUA_NET_KEY_LEN, val, LUA_NET_VAL_LEN - 1);
    int dlen = LUA_NET_ID_LEN + LUA_NET_KEY_LEN + LUA_NET_VAL_LEN;
    if (net_modus == NET_MASTER) {
        for (int i = 0; i < net_peers_cnt; i++)
            if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, pkt, dlen);
    } else if (net_gepaard) {
        _stuur(net_master_mac, pkt, dlen);
    }
#endif
}

// ─── App-bericht achtergrond-router (Core 0) ──────────────────────────────────
#if PLATFORM_ESP32
static void _app_router_taak(void*) {
    _NetAppFwdMsg msg;
    for (;;) {
        if (xQueueReceive(_app_fwd_q, &msg, portMAX_DELAY) != pdTRUE) continue;
        if (net_modus != NET_MASTER || !_espnow_ok) continue;
        NetPaket pkt = {};
        pkt.versie = NET_PROTOCOL_VERSIE;
        pkt.type   = NET_MSG_APP_DATA;
        pkt.modus  = net_modus;
        strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
        memcpy(pkt.data, msg.data, msg.dlen);
        for (int i = 0; i < net_peers_cnt; i++) {
            if (net_peers[i].bevestigd && !_mac_gelijk(net_peers[i].mac, msg.van_mac))
                _stuur(net_peers[i].mac, pkt, msg.dlen);
        }
    }
}
#endif

void net_app_router_start() {
#if PLATFORM_ESP32
    if (_app_fwd_q) return;
    _app_fwd_q = xQueueCreate(8, sizeof(_NetAppFwdMsg));
    if (_app_fwd_q)
        xTaskCreatePinnedToCore(_app_router_taak, "app_router", 3072, nullptr, 1, nullptr, 0);
#endif
}

void net_app_lijst_sturen() {
#if PLATFORM_ESP32
    if (!_espnow_ok || net_modus != NET_MASTER || net_peers_cnt == 0) return;
    // Formaat: data[0]=count, dan per app: APP_ID_LEN + APP_NAAM_LEN bytes
    int cnt = min(apps_cnt, APP_MASTER_MAX);
    int stride = LUA_NET_ID_LEN + APP_NAAM_LEN;
    NetPaket pkt = {};
    pkt.versie = NET_PROTOCOL_VERSIE;
    pkt.type   = NET_MSG_APP_LIST;
    pkt.modus  = NET_MASTER;
    strncpy(pkt.naam, net_eigen_naam, NET_NAAM_LEN - 1);
    pkt.data[0] = (uint8_t)cnt;
    for (int i = 0; i < cnt; i++) {
        strncpy((char*)pkt.data + 1 + i * stride,                  apps[i].id,   LUA_NET_ID_LEN  - 1);
        strncpy((char*)pkt.data + 1 + i * stride + LUA_NET_ID_LEN, apps[i].naam, APP_NAAM_LEN - 1);
    }
    int dlen = 1 + cnt * stride;
    for (int i = 0; i < net_peers_cnt; i++)
        if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, pkt, dlen);
#endif
}

// ─── Setup / loop ─────────────────────────────────────────────────────────────
#if PLATFORM_ESP32
static TaskHandle_t _net_taak_h = nullptr;
#endif
void net_setup() {
    SPIFFS_BEGIN();
    net_laden();
    if (net_modus == NET_STANDALONE) {
        net_status = "Standalone modus";
        net_klaar  = true;
    }
    if (net_modus == NET_MASTER) net_app_router_start();
    // ESP-NOW init volgt bij eerste net_loop() aanroep (WiFi radio moet al actief zijn)
#if PLATFORM_ESP32
    // 0.2.261129.14: eigen netwerktaak. NETDIAG (slave, .11) liet zien dat de hoofdlus (loopTask, prio 1)
    // elke minuut 530-690 ms stilstond: de GUI-taak (prio 4, zelfde kern) tekent het hele scherm opnieuw
    // en verdringt hem zolang — juist na een lampwijziging (scherm_bouwen). ESP-NOW-berichten bleven zo
    // lang liggen. Deze taak zit op DEZELFDE kern 1 (dus nooit echt gelijktijdig met de GUI, zoals
    // voorheen) maar net boven de GUI-prioriteit, en geeft na elke ronde 4 ms terug.
    if (!_net_taak_h)
        xTaskCreatePinnedToCore([](void*) {
            for (;;) { net_loop(); vTaskDelay(pdMS_TO_TICKS(4)); }
        }, "net", 8192, nullptr, 5, &_net_taak_h, 1);
#endif
}

void net_loop() {
#if PLATFORM_ESP32
    // Alleen vanuit de netwerktaak (hw_loop en het slaapvenster roepen hem ook nog aan: dan niets doen)
    if (_net_taak_h && xTaskGetCurrentTaskHandle() != _net_taak_h) return;
#endif
    if (net_modus == NET_STANDALONE) return;

#if PLATFORM_ESP32
    // Herstel als WiFi radio ondertussen uitgeschakeld werd
    if (_espnow_ok && WiFi.getMode() == WIFI_OFF) {
        esp_now_deinit();
        _espnow_ok = false;
    }

    // Lazy ESP-NOW initialisatie (wacht tot WiFi radio actief is)
    if (!_espnow_ok) {
        // 0.2.261202.1: niet meer hard WiFi.mode(WIFI_STA) — dat zette een draaiende hotspot uit (logboek: "hotspot
        // start" meteen gevolgd door "hotspot stop"). Alleen STA erbij als die nog niet aan staat.
        if (!(WiFi.getMode() & WIFI_MODE_STA)) WiFi.mode(wifi_hotspot_actief() ? WIFI_AP_STA : WIFI_STA);
        if (esp_now_init() != ESP_OK) return;  // probeer volgende loop
        _rx_q_klaar();   // buffer vóór de callback, anders gooit die alles weg
        esp_now_register_recv_cb(_net_ontvangen_cb);
        // Aflevering (ESP-NOW-ack van de ontvanger): mislukt = radio/kanaal/bereik-probleem.
        // Lambda i.p.v. losse functie: esp_now_send_status_t in een signatuur breekt Arduino's prototypes.
        esp_now_register_send_cb([](const uint8_t* mac, esp_now_send_status_t st) {
            if (st == ESP_NOW_SEND_SUCCESS) netd.lev_ok++; else netd.lev_fout++;
        });
        // Zet vaste channel als geen WiFi verbinding (beide apparaten op ch.1)
        // Niet op een slave/master die (nog) aan het verbinden is: kanaalwissel midden in een poging = reden 201
        if (WiFi.status() != WL_CONNECTED && net_modus == NET_STANDALONE)
            esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
        static const uint8_t broadcast[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
        _peer_registreren(broadcast);
        for (int i = 0; i < net_peers_cnt; i++) _peer_registreren(net_peers[i].mac);
        if (net_master_bekend()) _peer_registreren(net_master_mac);
        _espnow_ok = true;
        net_klaar  = true;
        _espnow_start_ms = millis();

        if (net_modus == NET_MASTER) {
            net_gepaard = true;
            net_status  = "Master actief";
            // Boot-sync: vraag staat op bij alle bekende peers (langste uptime wint)
            if (net_peers_cnt > 0) {
                _boot_sync_actief   = true;
                _boot_sync_start    = millis();
                _boot_sync_beste_ms = 0;
                for (int i = 0; i < net_peers_cnt; i++)
                    net_staat_aanvragen(i);
            }
        } else if (net_master_bekend()) {
            // Veronderstel nog gepaard zodat slave direct kan sturen;
            // PAIR_ACK herbevestigt dit na de PAIR_REQ handshake
            net_gepaard = true;
            net_pair_sturen();   // herverbinden met bekende master
        } else {
            net_status = "Pairing verzoek verstuurd...";
            net_pair_sturen();
        }
    }

    {   // diagnose: tijd tussen twee rondes (loopTask wordt door de GUI-taak verdrongen)
        static uint32_t vorig = 0; uint32_t nu0 = millis();
        if (vorig && nu0 - vorig > netd.lus_max_ms) netd.lus_max_ms = nu0 - vorig;
        vorig = nu0;
    }
    uint32_t _verwerk_t0 = millis();
    // Verwerk alle ontvangen berichten uit de queue
    while (_rx_head != _rx_tail) {
        uint8_t h = _rx_head;
        _rx_len_huidig = _rx_q_len[h];
        {
            uint8_t ty = _rx_q_buf[h].type; int k = NETD_T_OVERIG;
            if (ty == NET_MSG_HEARTBEAT || ty == NET_MSG_HB_ACK) k = NETD_T_HB;
            else if (ty == NET_MSG_DEEL_STATE) k = NETD_T_ST;
            else if (ty == NET_MSG_DEEL_NAMEN) k = NETD_T_NM;
            else if (ty == NET_MSG_DEEL_ZET || ty == NET_MSG_CMD_ACK) k = NETD_T_ZET;
            else if (ty == NET_MSG_DEEL_LAMP) k = NETD_T_LAMP;
            else if (ty == NET_MSG_DEEL_PANEEL || ty == NET_MSG_DEEL_WENS) k = NETD_T_PN;
            else if (ty == NET_MSG_DEEL_MELD) k = NETD_T_MELD;
            netd.rx_type[k]++;
        }
        _verwerk(_rx_q_mac[h], _rx_q_buf[h]);
        _rx_head = (h + 1) % NET_RX_Q;
    }
    if (millis() - _verwerk_t0 > netd.verwerk_max_ms) netd.verwerk_max_ms = millis() - _verwerk_t0;

    // Gedeelde IO: eigen kanalen versturen, kopieën van andere computers bijhouden
    io_deel_loop();

    unsigned long nu = millis();

    // Boot-sync timeout: pas staat toe van peer met hoogste uptime
    if (_boot_sync_actief && net_modus == NET_MASTER && nu - _boot_sync_start >= BOOT_SYNC_MS) {
        _boot_sync_actief = false;
        if (_boot_sync_beste_ms > 0) {
            vaar_modus       = _boot_sync_vaar;
            licht_instelling = _boot_sync_licht;
            licht_cfg_idx    = _boot_sync_cfg;
            io_verlichting_update();
            net_app_staat_sturen();
            if (actief_scherm == SCREEN_MAIN) scherm_bouwen = true;
        }
    }

    // Master: heartbeat naar gepairde apparaten
    if (net_modus == NET_MASTER && nu - _last_hb >= NET_HEARTBEAT_MS) {
        _last_hb = nu;
        NetPaket hb = {};
        hb.versie = NET_PROTOCOL_VERSIE;
        hb.type   = NET_MSG_HEARTBEAT;
        hb.modus  = NET_MASTER;
        strncpy(hb.naam, net_eigen_naam, NET_NAAM_LEN - 1);
        hb.data[0] = NET_KANAAL_MAGIC; hb.data[1] = _eigen_kanaal();   // .4: slave zet zich exact op ons kanaal
        if (!_mz_k)   // tijdens kanaal-zoeken staat de radio op een ander kanaal
        for (int i = 0; i < net_peers_cnt; i++)
            if (net_peers[i].bevestigd) _stuur(net_peers[i].mac, hb, 2);
        // Gedeelde IO: elke slave hoort hier zijn computernummer (1, 2, ...)
        for (int i = 0; i < net_peers_cnt; i++) {
            if (!net_peers[i].bevestigd) continue;
            if (net_peers[i].comp_nr == 0) { _comp_toekennen(i); net_opslaan(); }
            uint8_t nr = net_peers[i].comp_nr;
            net_deel_naar_peer(i, NET_MSG_DEEL_NR, &nr, 1);
        }
        // Markeer inactieve peers
        for (int i = 0; i < net_peers_cnt; i++)
            if (net_peers[i].actief && nu - net_peers[i].laast_gezien > NET_TIMEOUT_MS)
                net_peers[i].actief = false;
    }

    // Master: IO_STATE bij wijziging (via achtergrondtaak) of 30s betrouwbaarheids-fallback.
    // IO_NAMEN alleen direct na pairing (net_pair_bevestigen).
    // De snapshot in net_io_sturen() bepaalt of er echt iets verstuurd wordt.
    if (net_modus == NET_MASTER) {
        net_io_sturen();  // no-op als niets veranderd en <30s geleden verstuurd
    }

    // Slave: heartbeat-timeout — als master te lang zwijgt, beschouw als ontkoppeld
    if (net_modus != NET_MASTER && net_gepaard && _last_master_hb > 0 &&
        nu - _last_master_hb > NET_TIMEOUT_MS) {
        net_gepaard     = false;
        _last_master_hb = 0;
        net_status      = "Verbinding verbroken (timeout)";
        scherm_bouwen   = true;
    }

#if PLATFORM_ESP32
    // Slave: hoe lang de master al onafgebroken te horen is (scherm/instellingen pas volgen als het stabiel is)
    if (net_modus != NET_MASTER && net_gepaard && net_master_stil_ms() < 12000UL) {
        if (!_master_stabiel_sinds) { _master_stabiel_sinds = nu; if (!_master_stabiel_sinds) _master_stabiel_sinds = 1; }
    } else _master_stabiel_sinds = 0;

    // 0.2.261227.3/.4: slave zonder STA-verbinding zoekt de master op kanaal 1-13 (per kanaal een PAIR_REQ, 600 ms).
    // .4: na een herstart meteen (4 s na de ESP-NOW-start, niet pas na 60 s), daarna als de master 20 s stil is.
    // De master geeft in HEARTBEAT/PAIR_ACK zijn eigen kanaal mee; hoort de slave hem (ook op een naburig kanaal,
    // waar pakketjes maar af en toe doorkomen), dan zet _slave_kanaal_volgen() de radio exact op dat kanaal.
    if (net_modus != NET_MASTER && _espnow_ok && nu - _espnow_start_ms > 4000UL && WiFi.status() != WL_CONNECTED &&
        !wifi_verbinden_bezig()) {
        static unsigned long hop_ms = 0, rust_ms = 0;
        bool nooit = (net_master_stil_ms() == 0xFFFFFFFFUL && !_hop_hit_ms);   // sinds de start niet gehoord
        bool stil = nooit || (net_master_stil_ms() > 20000UL && (!_hop_hit_ms || nu - _hop_hit_ms > 20000UL));
        if (!stil) {
            if (_hop_k) {   // oude master (zonder kanaal in het pakket) gehoord: dan op dit kanaal blijven
                logboek_log("ESP-NOW: master gevonden op kanaal %u", (unsigned)_hop_k);
                net_status = String("Master gevonden op kanaal ") + String((int)_hop_k);
                wifi_master_kanaal_zet(_hop_k);
                _hop_k = 0;
            }
        } else if (!_hop_k) {
            if (!rust_ms || nu - rust_ms > 30000UL) {
                _hop_k = 1; hop_ms = 0;
                logboek_log("ESP-NOW: master %s (hier kanaal %u), kanalen 1-13 afzoeken",
                            nooit ? "sinds de start niet gehoord" : "20 s niet gehoord", (unsigned)_eigen_kanaal());
            }
        } else if (!hop_ms || nu - hop_ms > 600UL) {
            if (hop_ms && _hop_k >= 13) {
                _hop_k = 0; rust_ms = nu;
                int v = wifi_master_kanaal_vast();
                if (v > 0) esp_wifi_set_channel((uint8_t)v, WIFI_SECOND_CHAN_NONE);
                logboek_log("ESP-NOW: master op geen enkel kanaal gehoord, over 30 s opnieuw");
            } else {
                if (hop_ms) _hop_k++;
                hop_ms = nu;
                esp_wifi_set_channel(_hop_k, WIFI_SECOND_CHAN_NONE);
                net_pair_sturen();
            }
        }
    } else if (_hop_k) _hop_k = 0;

    // 0.2.261227.4: master zoekt zijn slaves. Eerst internet (opstart-downloads klaar), dan 15 s op het eigen kanaal
    // luisteren; is een gekoppelde slave dan niet gehoord, de andere kanalen 1-13 aflopen (250 ms per kanaal, ±3 s
    // weg) en elke ontbrekende slave een KANAAL-bericht sturen met ons kanaal. Daarna terug naar het eigen kanaal.
    // Opnieuw zolang er een slave ontbreekt: elke 3 min, na 3 vergeefse rondes elke 15 min.
    if (net_modus == NET_MASTER && _espnow_ok) {
        static unsigned long mz_ms = 0, mz_laatst = 0, mz_klaar = 0; static uint8_t mz_rondes = 0;
        if (!_mz_k) {
            if (!wifi_opstart_downloads_klaar() && nu < 120000UL) { /* eerst internet */ }
            else if (!mz_klaar) { mz_klaar = nu; if (!mz_klaar) mz_klaar = 1; }
            else if (nu - mz_klaar > 15000UL && !wifi_verbinden_bezig() && (!mz_laatst || nu - mz_laatst > (mz_rondes < 3 ? 180000UL : 900000UL))) {
                int mist = 0;
                for (int i = 0; i < net_peers_cnt; i++)
                    if (net_peers[i].bevestigd && (!net_peers[i].laast_gezien || nu - net_peers[i].laast_gezien > 30000UL)) mist++;
                uint8_t ek = _eigen_kanaal();
                mz_laatst = nu;
                if (!mist) mz_rondes = 0;
                if (mist && ek >= 1 && ek <= 13) {
                    if (mz_rondes < 255) mz_rondes++;
                    _mz_eigen = ek; _mz_k = 1; mz_ms = 0;
                    logboek_log("ESP-NOW: %d slave(s) niet gehoord op kanaal %u, andere kanalen afzoeken", mist, (unsigned)ek);
                }
            }
        } else if (!mz_ms || nu - mz_ms > 250UL) {
            if (mz_ms) _mz_k++;
            if (_mz_k == _mz_eigen) _mz_k++;
            if (_mz_k > 13 || wifi_verbinden_bezig()) {
                esp_wifi_set_channel(_mz_eigen, WIFI_SECOND_CHAN_NONE);
                logboek_log("ESP-NOW: slaves gezocht, master terug op kanaal %u", (unsigned)_mz_eigen);
                _mz_k = 0;
            } else {
                esp_err_t e = esp_wifi_set_channel(_mz_k, WIFI_SECOND_CHAN_NONE);
                if (e != ESP_OK) {
                    logboek_log("ESP-NOW: kanaalwissel naar %u geweigerd (fout %d), zoeken gestopt", (unsigned)_mz_k, (int)e);
                    esp_wifi_set_channel(_mz_eigen, WIFI_SECOND_CHAN_NONE);
                    _mz_k = 0;
                } else {
                    mz_ms = nu;
                    NetPaket kp = {};
                    kp.versie = NET_PROTOCOL_VERSIE; kp.type = NET_MSG_KANAAL; kp.modus = NET_MASTER;
                    strncpy(kp.naam, net_eigen_naam, NET_NAAM_LEN - 1);
                    kp.data[0] = NET_KANAAL_MAGIC; kp.data[1] = _mz_eigen;
                    for (int i = 0; i < net_peers_cnt; i++)
                        if (net_peers[i].bevestigd && (!net_peers[i].laast_gezien || nu - net_peers[i].laast_gezien > 30000UL))
                            _stuur(net_peers[i].mac, kp, 2);
                }
            }
        }
    }
#endif

    // Slave/extra/headless: herverbinden als niet gepaard én auto-verbinden aan
    if (net_modus != NET_MASTER && net_auto_verbinden && !net_gepaard && nu - _last_pair_req >= NET_PAIR_INTERVAL) {
        net_pair_sturen();
    }

    // Slave: eigen scherm-status periodiek melden aan master (zie NET_MSG_SCHERM_STATUS
    // en net_slave_scherm_actief()) — alleen zolang tft_actief; stopt vanzelf zodra het
    // scherm weer uitgaat, de master beschouwt de melding dan na een paar seconden als
    // verlopen. Zo hoeft er geen apart "uit"-bericht verstuurd/verwerkt te worden.
    if (net_modus != NET_MASTER && net_gepaard && tft_actief &&
        nu - _last_scherm_status >= NET_SCHERM_STATUS_MS) {
        _last_scherm_status = nu;
        NetPaket sp = {};
        sp.versie  = NET_PROTOCOL_VERSIE;
        sp.type    = NET_MSG_SCHERM_STATUS;
        sp.modus   = net_modus;
        strncpy(sp.naam, net_eigen_naam, NET_NAAM_LEN - 1);
        sp.data[0] = 1;
        _stuur(net_master_mac, sp, 1);
    }

    // Synchrone weergave (zie _sync_loop)
    _sync_loop();
    _inst_loop();   // gedeelde WEERGAVE & ENERGIE + lettertype

    // Uitgaande IO-commando's die nog niet bevestigd zijn opnieuw proberen — dekt
    // het geval dat de master aan het slapen was toen we voor het eerst stuurden.
    _tx_retry_verwerk();

#endif  // PLATFORM_ESP32
}
