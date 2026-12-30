#include "chip_temp.h"
#include "io_deel.h"   // io_totaal(): ook kanalen van andere computers
// bkos_client.ino — WebSocket server (poort 8080) + mDNS: live status/besturing
// Gebruikt door de lokale webapp (poort 80, webapp.h/.ino) — hetzelfde protocol
// staat open voor een latere telefoon-app of BKOS-Brug.
// Geen standalone functies met externe library-types in de signature,
// zodat Arduino's prototype-generator geen ongeldige prototypes maakt.
#ifdef ESP32

#include "bkos_client.h"
#include "app_state.h"
#include "io.h"
#include "bkos_net.h"
#include "ota.h"
#include "screen_info.h"
#include "screen_config.h"  // pin_eigenaar_ok() (via pin_eigenaar.h)
#include "paneel.h"
#include "huispaneel.h"
#include "kamerpaneel.h"   // KAMER | HUIS (0.2.261230.6)
#include "screen_main.h"     // paneel_naam_is_exterieur() — licht/apparaat-indeling huispaneel
#include "lamp.h"            // genummerde lampgroepen — Huis-tab in de webapp
#include "slot.h"            // elektrische sloten: bediening met eigen 6-cijferige codes
#include "pin_bewaking.h"   // vertraging + zwarte lijst bij foute pincodes
#include "gast.h"            // pin_niveau() — eigenaar vs. gastcode
#include "wifi.h"            // ntp_synced() — gasten-vervaldatum, zie gast.h
#include "melding.h"         // CallMeBot Signal/WhatsApp — INSTELLINGEN → VERBINDINGEN in de webapp
#include "mac_record.h"      // MAC-adres-onthouden-login + berichtlimiet-instellingen
#include "nav_bar.h"         // nav_midden[] — BKOS-weergave in de webapp (zelfde navigatiebalk)
#include "post.h"            // post_ongelezen_aantal() — belletje in de statusbalk
#include "meteo.h"           // weerstrook op het hoofdscherm
#include "tocht.h"          // tocht_get / tocht_prive / tocht_nieuw (0.2.261209.3)
#include "autolog.h"        // autolog_get / lb_pos (0.2.261230.1)
#include "logboek.h"        // logboek_log() — trage webapp-klant gesloten
#include "getijdata.h"       // GETIJ-tab in de webapp (getijdata_get/naam/lat_offset)
#include "victron_ble.h"     // mini-widget interieurbalk
#include "lettertype.h"     // lettertype_keuze in het ui-bericht
#include "instellingen_sync.h"   // WEERGAVE & ENERGIE in de webapp (weergave / weergave_set)
#include "screen_meteo.h"    // METEO-tab + STROOM-weergave in de webapp
#include "screen_victron.h"  // VICTRON-tab in de webapp
#include "data_store.h"
#include "haven_achtergrond.h"  // haven_achtergrond_url() — foto op het HAVEN-scherm
#include "slaap.h"            // slaap_laatste_onverwachte_reset() — INFO-scherm in de webapp
#include "hw_io.h"           // bkoss_versie, io_aparaten_cnt — INFO-scherm in de webapp

#include "ble_app.h"          // BLE-tunnel naar de GitHub-Pages-webapp
#include "bkos_online.h"      // app-klanten via internet (relay)
#include "screen_huisnaam.h"  // scheepsnaam-stijl in de ui-gegevens
#include "nav_bar.h"          // sb_waarschuwing_actief
#include "io.h"               // motor/walstroom/dagfase
#include <WebSocketsServer.h>
#include <ESPmDNS.h>
#include <time.h>

// 0.2.261113.6: de herstart met de webapp open. WiFiClient::write() (core 2.0.17) wacht tot 10x 1 s
// op een volle TCP-zendbuffer; een telefoon die de verbinding open laat maar niets meer leest
// (scherm op slot, tabblad op de achtergrond) hield de hoofdlus zo per bericht ~10 s vast. Een
// kleurwissel stuurt meerdere berichten na elkaar -> >60 s -> taak-waakhond (spoor ws:interieur_kleur).
// Daarom: vóór elk bericht zonder wachten kijken of er ruimte is; zo niet, dan overslaan, en na 3x
// overslaan de verbinding hard sluiten (zonder close-frame, dat zou zelf weer moeten schrijven).
// De webapp verbindt vanzelf opnieuw en krijgt dan de volledige stand.
class BkosWsServer : public WebSocketsServer {
public:
    BkosWsServer(uint16_t poort) : WebSocketsServer(poort) {}
    bool kan_schrijven(uint8_t num) {
        if (num >= WEBSOCKETS_SERVER_CLIENT_MAX) return false;
        WSclient_t* c = &_clients[num];
        if (!c->tcp || c->status != WSC_CONNECTED) return false;
        int fd = c->tcp->fd();
        if (fd < 0) return false;
        fd_set set; FD_ZERO(&set); FD_SET(fd, &set);
        struct timeval tv; tv.tv_sec = 0; tv.tv_usec = 0;
        return select(fd + 1, NULL, &set, NULL, &tv) > 0 && FD_ISSET(fd, &set);
    }
    void hard_sluiten(uint8_t num) {
        if (num >= WEBSOCKETS_SERVER_CLIENT_MAX) return;
        WSclient_t* c = &_clients[num];
        if (c->tcp) c->tcp->stop();   // de library ziet dit in loop() en meldt WStype_DISCONNECTED
    }
};
static BkosWsServer _ws(BKOS_WS_POORT);
// Array-grootte moet WEBSOCKETS_SERVER_CLIENT_MAX volgen (library-default 5),
// niet een losse aanname — anders schrijft een 5e gelijktijdige klant (num=4)
// buiten deze arrays, met corruptie van aangrenzend geheugen als gevolg.
// Extra slot achteraan = de (enige) BLE-client, zie ble_app.cpp.
#define BKOS_BLE_NUM WEBSOCKETS_SERVER_CLIENT_MAX
// Daarna de app-klanten via internet (bkos_online), BKOS_ONLINE_NUM0 .. BKOS_KLANT_N-1.
#define BKOS_ONLINE_NUM0 (WEBSOCKETS_SERVER_CLIENT_MAX + 1)
#define BKOS_KLANT_N     (BKOS_ONLINE_NUM0 + ONLINE_KLANTEN)
static bool _ws_klanten[BKOS_KLANT_N]     = {false};
// Nieuwe client: de beginberichten (io/state/net/info/paneel/lampen/huispaneel/scherm/ui) worden
// NIET in de event-callback opgebouwd (diep in WebSocketsServer::loop(), op de 8KB loopTask-stack)
// maar in de volgende ronde van bkos_client_loop() — zie _ws_init_sturen().
static bool _ws_init_nodig[BKOS_KLANT_N] = {false};
// Schrijfcommando's vereisen minimaal een geldige code (gast of eigenaar) —
// status blijft voor iedereen op het lokale netwerk zichtbaar zonder in te
// loggen, zo blijft "kijken" laagdrempelig en "schakelen" veilig. Een gastcode
// mag alleen de HUIS/BOOT-achtige commando's (paneel/modus/licht/lamp/
// interieur); IO-kanalen los blijven eigenaar-only — zie _verwerk_cmd().
static uint8_t _ws_niveau[BKOS_KLANT_N] = {NIVEAU_GEEN};
static byte _ws_prev_output[MAX_IO_KANALEN];
static bool _ws_prev_input[MAX_IO_KANALEN];
static byte _ws_prev_modus = 255;
static byte _ws_prev_licht = 255;
static byte _ws_prev_paneel[PANEEL_KNOP_MAX];
static byte _ws_prev_huispaneel[HUISPANEEL_KNOP_MAX];
static bool _mdns_gestart = false;
static bool _ws_gestart = false;
// onEvent() hoeft maar één keer geregistreerd — bkos_client_setup()/_stop()
// schakelen verder alleen begin()/close(), zelfde patroon als webapp.ino.
static bool _ws_handler_klaar = false;

// Eén verzendpunt voor WebSocket én BLE. num == BKOS_BLE_NUM = de BLE-client.
static uint8_t _ws_overgeslagen[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
static void _ws_stuur(uint8_t num, const String& s) {
    if (num >= WEBSOCKETS_SERVER_CLIENT_MAX) return;
    if (!_ws.kan_schrijven(num)) {
        if (++_ws_overgeslagen[num] >= 3) {
            _ws_overgeslagen[num] = 0;
            logboek_log("ws: klant %u leest niet meer (zendbuffer vol), verbinding gesloten", (unsigned)num);
            _ws.hard_sluiten(num);
        }
        return;
    }
    _ws_overgeslagen[num] = 0;
    _ws.sendTXT(num, s.c_str(), s.length());
}
static bool _online_klanten() {
    for (int i = 0; i < ONLINE_KLANTEN; i++) if (_ws_klanten[BKOS_ONLINE_NUM0 + i]) return true;
    return false;
}
static void _tx(uint8_t num, const String& s) {
    if (num >= BKOS_ONLINE_NUM0) online_stuur(num - BKOS_ONLINE_NUM0, s);
    else if (num == BKOS_BLE_NUM) ble_app_stuur(s);
    else _ws_stuur(num, s);
}
static void _bc(const String& s) {
    if (_ws_gestart)
        for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++)
            if (_ws.clientIsConnected(i)) _ws_stuur(i, s);
    if (ble_app_verbonden()) ble_app_stuur(s);
    if (_online_klanten()) online_stuur(-1, s);   // één keer naar de relay, die geeft het aan alle app-klanten
}

// ─── JSON builders (String in handtekening: String = Arduino-type, geen probleem) ──

static String _io_full_json() {
    int n = io_totaal();   // ook kanalen op andere computers (gedeelde IO)
    String s; s.reserve(64 + n * 40);
    s = F("{\"t\":\"io_full\",\"cnt\":");
    s += n;
    s += F(",\"o\":[");
    for (int i = 0; i < n; i++) { if (i) s += ','; s += io_output[i]; }
    s += F("],\"i\":[");
    for (int i = 0; i < n; i++) { if (i) s += ','; s += (io_kanaal_input_effectief(i) ? 1 : 0); }
    s += F("],\"r\":[");
    for (int i = 0; i < n; i++) { if (i) s += ','; s += io_richting[i]; }
    s += F("],\"n\":[");
    for (int i = 0; i < n; i++) {
        if (i) s += ',';
        s += '"'; s += io_namen[i]; s += '"';
    }
    s += F("],\"lbl\":[");
    for (int i = 0; i < n; i++) {
        if (i) s += ',';
        char lbl[10]; io_kanaal_label(i, lbl, sizeof(lbl));
        s += '"'; s += lbl; s += '"';
    }
    s += F("]}");
    return s;
}

static String _state_json() {
    String s = F("{\"t\":\"state\",\"m\":");
    s += vaar_modus; s += F(",\"l\":"); s += licht_instelling;
    // "h": welk "thuis"-scherm het laatst actief was op het apparaat zelf
    // (SCREEN_MAIN=0/SCREEN_HAVEN=20) — de webapp gebruikt dit om bij het
    // inloggen meteen het bijpassende tabblad (BOOT resp. HUIS) te openen
    // i.p.v. altijd op INFO te blijven staan.
    s += F(",\"h\":"); s += (laatste_hoofdscherm == SCREEN_HAVEN) ? 1 : 0;
    s += '}';
    return s;
}

static String _net_json() {
    String s = F("{\"t\":\"net\",\"peers\":[");
    bool first = true;
    for (int i = 0; i < NET_MAX_PEERS; i++) {
        if (net_peers[i].mac[0] == 0) continue;
        if (!first) s += ','; first = false;
        s += F("{\"naam\":\""); s += net_peers[i].naam;
        s += F("\",\"mode\":"); s += net_peers[i].modus;
        s += F(",\"online\":"); s += net_peers[i].actief ? F("true") : F("false");
        s += F(",\"io\":"); s += net_peers[i].io_kanalen;
        s += '}';
    }
    s += F("]}");
    return s;
}

static String _info_json() {
    String s = F("{\"t\":\"info\",\"naam\":\"");
    s += net_eigen_naam;
    s += F("\",\"boot\":\""); s += info_boot_naam();
    s += F("\",\"ver\":\"");  s += BKOS_NUI_VERSIE;
    s += F("\",\"mac\":\"");  s += WiFi.macAddress();
    s += F("\",\"net_modus\":"); s += net_modus; s += '}';
    return s;
}

static String _paneel_json() {
    String s = F("{\"t\":\"paneel\",\"items\":[");
    int n = paneel_zichtbaar_aantal();   // alleen knoppen met een bestaande uitgang (zelfde als het scherm)
    for (int i = 0; i < n && i < PANEEL_KNOP_MAX; i++) {
        if (i) s += ',';
        const char* naam = paneel_zichtbaar_naam(i);
        char lbl[IO_NAAM_LEN]; paneel_label(naam, lbl, sizeof(lbl));
        // "lb" = precies het label dat het scherm zelf toont (lampgroep → lampnaam of nummer);
        // "ic" = icoon-id (I_* uit screen_main.h, -1 = geen icoon) voor de BKOS-weergave.
        char lb2[IO_NAAM_LEN]; strncpy(lb2, lbl, sizeof(lb2)); lb2[sizeof(lb2)-1] = 0;
        int lnr = io_il_lamp_nr(naam);
        if (lnr > 0) { if (lamp_naam[lnr][0]) { strncpy(lb2, lamp_naam[lnr], sizeof(lb2)-1); lb2[sizeof(lb2)-1] = 0; } else snprintf(lb2, sizeof(lb2), "%d", lnr); }
        s += F("{\"naam\":\""); s += lbl;
        s += F("\",\"lb\":\""); s += lb2;
        s += F("\",\"ic\":"); s += paneel_icoon(naam);
        if (lnr > 0) { s += F(",\"ln\":"); s += lnr; }   // lampgroep: kleur staat in het lampen-bericht
        s += F(",\"staat\":"); s += io_apparaat_staat3(naam);
        s += F(",\"minNiveau\":"); s += io_min_niveau_voor_naam(naam); s += '}';
    }
    s += F("]}");
    return s;
}

// Huispaneel: analoog aan _paneel_json() hierboven, maar over huispaneel_knop[]
// (onafhankelijk van het vaarpaneel sinds de huis/vaarpaneel-herbouw, zie
// io_paneel_vinkje_toepassen() in io.h/.ino). Extra "licht"-veld (via de
// gedeelde paneel_naam_is_exterieur(), screen_main.h — dezelfde herkenning
// als het HAVEN-dashboard gebruikt om VERLICHTING/APPARATEN te scheiden) zodat
// de webapp exact dezelfde indeling kan tonen zonder die classificatie zelf
// te dupliceren.
static String _huispaneel_json() {
    String s = F("{\"t\":\"huispaneel\",\"items\":[");
    int n = huispaneel_zichtbaar_aantal();
    for (int i = 0; i < n && i < HUISPANEEL_KNOP_MAX; i++) {
        if (i) s += ',';
        const char* naam = huispaneel_zichtbaar_naam(i);
        char lbl[IO_NAAM_LEN]; paneel_label(naam, lbl, sizeof(lbl));
        s += F("{\"naam\":\""); s += lbl;
        s += F("\",\"ic\":"); s += paneel_icoon(naam);   // icoon-id voor de BKOS-weergave (I_* in screen_main.h)
        s += F(",\"staat\":"); s += io_apparaat_staat3(naam);
        s += F(",\"licht\":"); s += paneel_naam_is_exterieur(naam) ? F("true") : F("false");
        s += F(",\"minNiveau\":"); s += io_min_niveau_voor_naam(naam); s += '}';
    }
    s += F("]}");
    return s;
}

// ─── Lampgroepen (Huis-tab in de webapp) — zelfde auto-scan als het HAVEN-
// dashboard op het scherm zelf (screen_haven.ino): elk kanaal met naam
// "**IL_wit<N>"/"**IL_rood<N>" hoort bij lampgroep N. WS_LAMP_MAX is een
// praktische grens voor de webapp-lijst (LAMP_MAX zelf is 99).
#define WS_LAMP_MAX 32
// Heap-gealloceerd i.p.v. static arrays — samen met gast.h's nieuwe GastPin-
// buffer paste dit net niet meer in het krappe DRAM-BSS-segment van de
// classic ESP32 (WROOM/CYD, "region dram0_0_seg overflowed"); zelfde patroon
// als eerder de HAVEN-fotobuffers en screen_bestanden.ino's bf_thumbs.
static int*  _ws_lamp_nrs = nullptr;
static int   _ws_lamp_cnt = 0;
// Wijzigingsdetectie voor de periodieke broadcast in bkos_client_loop() —
// zelfde soort "alleen sturen als er iets veranderd is"-patroon als
// _ws_prev_output/_ws_prev_paneel hierboven.
static bool _ws_prev_hoofd_aan = false;
static int8_t _ws_prev_kleur    = -1;
static int8_t _ws_prev_overrule = -2;
static bool* _ws_prev_lamp_aan = nullptr;
static uint32_t _ws_prev_lamp_kleur = 0;   // som over de kleur per groep (kleur per lampgroep)
static uint32_t _ws_lamp_kleur_som() {
    uint32_t h = 0;
    for (int i = 0; i < _ws_lamp_cnt; i++) h = h * 31u + (uint32_t)(io_lamp_rood(_ws_lamp_nrs[i]) ? 2 : 1) + (io_lamp_kleur_afwijking(_ws_lamp_nrs[i]) >= 0 ? 4u : 0u);
    return h;
}
static unsigned long _ws_lamp_scan_ms = 0;

static bool _ws_lamp_buf_klaar() {
    if (_ws_lamp_nrs && _ws_prev_lamp_aan) return true;
    if (!_ws_lamp_nrs)      _ws_lamp_nrs      = (int*)calloc(WS_LAMP_MAX, sizeof(int));
    if (!_ws_prev_lamp_aan) _ws_prev_lamp_aan = (bool*)calloc(WS_LAMP_MAX, sizeof(bool));
    return _ws_lamp_nrs && _ws_prev_lamp_aan;
}

static void _ws_lamp_scan() {
    _ws_lamp_cnt = 0;
    if (!_ws_lamp_buf_klaar()) return;  // heap-tekort: gracieus "geen lampen" i.p.v. crashen
    int n = io_totaal();
    for (int i = 0; i < n && _ws_lamp_cnt < WS_LAMP_MAX; i++) {
        int nr = io_il_kanaal_lamp_nr(i);
        if (nr < 1) continue;
        bool al = false;
        for (int j = 0; j < _ws_lamp_cnt; j++) if (_ws_lamp_nrs[j] == nr) { al = true; break; }
        if (!al) _ws_lamp_nrs[_ws_lamp_cnt++] = nr;
    }
    for (int a = 0; a < _ws_lamp_cnt; a++)
        for (int b = a + 1; b < _ws_lamp_cnt; b++)
            if (_ws_lamp_nrs[b] < _ws_lamp_nrs[a]) { int t = _ws_lamp_nrs[a]; _ws_lamp_nrs[a] = _ws_lamp_nrs[b]; _ws_lamp_nrs[b] = t; }
}

static String _lamp_json() {
    String s = F("{\"t\":\"lampen\",\"hoofdAanwezig\":");
    s += io_hoofdverlichting_aanwezig() ? F("true") : F("false");
    s += F(",\"hoofdAan\":"); s += io_hoofdverlichting_aan() ? F("true") : F("false");
    s += F(",\"kleur\":"); s += interieur_kleur_rood ? 1 : 0;
    s += F(",\"overrule\":"); s += interieur_overrule_kleur();
    s += F(",\"items\":[");
    for (int i = 0; i < _ws_lamp_cnt; i++) {
        if (i) s += ',';
        int nr = _ws_lamp_nrs[i];
        char naam[IO_NAAM_LEN]; lamp_label(nr, naam, sizeof(naam));
        s += F("{\"nr\":"); s += nr;
        s += F(",\"naam\":\""); s += naam;
        s += F("\",\"aan\":"); s += io_lamp_effectief_aan(nr) ? F("true") : F("false");
        s += F(",\"rood\":"); s += io_lamp_rood(nr) ? 1 : 0;                  // effectieve kleur van deze groep
        s += F(",\"eigen\":"); s += io_lamp_kleur_afwijking(nr) >= 0 ? 1 : 0;  // eigen kleur (afwijkend van de rest)
        s += F(",\"minNiveau\":"); s += io_min_niveau_voor_lamp(nr);
        s += '}';
    }
    s += F("]}");
    return s;
}

// Kleine, generieke JSON-veldextractie (zelfde grove maar consistente aanpak
// als de rest van dit bestand — geen ArduinoJson hier, dit is een hete pad
// zonder allocatie). Werkt voor elke waarde die tussen aanhalingstekens staat
// zolang de waarde zelf geen losse "-teken bevat (net als elders in dit
// bestand, bv. de bestaande "pin"-extractie in de auth-case).
static String _veld_uit(const String& t, const char* sleutel) {
    String zoek = String('"') + sleutel + "\":\"";
    int idx = t.indexOf(zoek);
    if (idx < 0) return String();
    int start = idx + zoek.length();
    int eind = t.indexOf('"', start);
    if (eind < 0) return String();
    return t.substring(start, eind);
}
static bool _veld_aanwezig(const String& t, const char* sleutel) {
    return t.indexOf(String('"') + sleutel + "\":\"") >= 0;
}
static long _getal_uit(const String& t, const char* sleutel) {
    String zoek = String('"') + sleutel + "\":";
    int idx = t.indexOf(zoek);
    if (idx < 0) return -1;
    return t.substring(idx + zoek.length()).toInt();
}

// ─── Sloten (0.2.261229.2) ───────────────────────────────────────────────────
// Bewust vóór de gastencheck. Eigenaar (ook BKOS Online connect via Google): alles.
// Gebruikers (0.2.261230.10): de 4-cijferige pincodes van BKOS Offline (gast.h). Ingelogd als gebruiker: diens
// slottoegang. Anders draagt elk bericht een pincode ("p"), stateless; per apparaat + over alles samen geremd
// (slot_pin_controle). De pincode van de eigenaar als "p" = alles. Een slave beheert geen gebruikers: de master.
static void _slot_antw(uint8_t num, const char* t, const char* tekst) {
    String r = F("{\"t\":\""); r += t; r += F("\",\"m\":\""); r += tekst; r += F("\"}");
    _tx(num, r);
}
#if SLOT_CODES
static char _ws_pin[BKOS_KLANT_N][5];   // ingelogd als gebruiker: diens pincode (voor de sloten)
#endif
static void _slot_cmd(uint8_t num, const String& t) {
    bool eig = _ws_niveau[num] >= NIVEAU_EIGENAAR;
    const char* via = (num >= BKOS_ONLINE_NUM0) ? "online" : (num == BKOS_BLE_NUM ? "bluetooth" : "webapp");
    if (slot_volgt_master() && !eig) { _slot_antw(num, "slot_fout", "Sloten met een code bedien je via de hoofdcomputer (master)."); return; }

    bool beheer = t.indexOf(F("\"t\":\"slot_toegang")) >= 0 || t.indexOf(F("\"t\":\"slot_gebr")) >= 0 || t.indexOf(F("\"t\":\"slot_naam\"")) >= 0 ||
                  t.indexOf(F("\"t\":\"slot_zone_naam\"")) >= 0 || t.indexOf(F("\"t\":\"slot_comp\"")) >= 0 ||
                  t.indexOf(F("\"t\":\"slot_modus\"")) >= 0;
    if (beheer) {
        if (!eig) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        if (slot_volgt_master()) { _slot_antw(num, "slot_fout", "Codes, namen en modus beheer je op de hoofdcomputer (master)."); return; }
        char bron[40]; snprintf(bron, sizeof(bron), "eigenaar (%s)", via);
        if (t.indexOf(F("\"t\":\"slot_naam\"")) >= 0) {
            slot_deur_naam_zet((int)_getal_uit(t, "nr"), _veld_uit(t, "naam").c_str());
#if SLOT_CODES
        } else if (t.indexOf(F("\"t\":\"slot_zone_naam\"")) >= 0) {
            slot_zone_naam_zet((int)_getal_uit(t, "z"), _veld_uit(t, "naam").c_str());
        } else if (t.indexOf(F("\"t\":\"slot_comp\"")) >= 0) {
            slot_comp_zones_zet((int)_getal_uit(t, "c"), (uint32_t)_getal_uit(t, "zones"));
        } else if (t.indexOf(F("\"t\":\"slot_modus\"")) >= 0) {
            long pr = _getal_uit(t, "prof");
            if (slot_modus_zet((int)_getal_uit(t, "m"), (int)pr, bron)) _slot_antw(num, "slot_fout", "Kies een profiel (een code of de eigenaar).");
            String r; slot_json(r, -1); _tx(num, r);
        } else if (t.indexOf(F("\"t\":\"slot_gebr_zet\"")) >= 0) {   // toegang van één gebruiker
            long v;
            uint8_t soort = (uint8_t)constrain(_getal_uit(t, "soort"), 0, SLOT_T_SOORTEN - 1);
            v = _getal_uit(t, "aan");    uint8_t aan = (v == 0) ? 0 : 1;
            uint32_t zones  = (uint32_t)_getal_uit(t, "zones"), deuren = (uint32_t)_getal_uit(t, "deuren");
            v = _getal_uit(t, "van");    uint32_t van = v > 0 ? (uint32_t)v : 0;
            v = _getal_uit(t, "tot");    uint32_t tot = v > 0 ? (uint32_t)v : 0;
            v = _getal_uit(t, "aantal"); uint16_t aantal = (uint16_t)constrain(v, 0, 999);
            bool ok = slot_gebr_zet((int)_getal_uit(t, "i"), soort, aan, zones, deuren, van, tot, aantal);
            _slot_antw(num, "slot_res", ok ? "Opgeslagen" : (soort == SLOT_T_PERIODE ? slot_toegang_fout_tekst(7) : slot_toegang_fout_tekst(5)));
        } else if (t.indexOf(F("\"t\":\"slot_gebr_bit\"")) >= 0) {   // vinkje: gebruiker bij een zone of deur
            slot_gebr_bit((int)_getal_uit(t, "i"), _getal_uit(t, "zone") == 1, (int)_getal_uit(t, "nr"), _getal_uit(t, "aan") == 1);
#endif
        }
        String r; slot_toegang_json(r); _tx(num, r);
        return;
    }

    int idx = -1;
    if (!eig) {
        String p = _veld_uit(t, "p");
#if SLOT_CODES
        if (!p.length() && _ws_pin[num][0]) p = _ws_pin[num];   // ingelogd als gebruiker
#endif
        if (!p.length()) {   // nog geen code: alleen laten weten of er sloten zijn (knop tonen), telt niet als poging
            String r = F("{\"t\":\"sloten_info\",\"n\":"); r += slot_aantal(); r += F(",\"st\":"); r += slot_staat_alle(); r += '}';
            _tx(num, r); return;
        }
        uint8_t pid[6];
        if (num >= BKOS_BLE_NUM) pin_bewaking_id_ble(pid); else pin_bewaking_id_voor_ip(_ws.remoteIP(num), pid);
        uint32_t wacht = 0;
        idx = slot_pin_controle(pid, p.c_str(), &wacht);
        if (idx == SLOT_PIN_EIG) { eig = true; idx = -1; }   // pincode van de eigenaar: alles
        else if (idx < 0) {
            String r = F("{\"t\":\"slot_code_fout\",\"sec\":"); r += wacht; r += '}';
            _tx(num, r); return;
        }
    }
    if (t.indexOf(F("\"t\":\"slot_zet\"")) >= 0) {
        long nr = _getal_uit(t, "nr");
        bool dicht = _getal_uit(t, "d") == 1;
        if (nr < 0 || nr > SLOT_DEUR_MAX) nr = 0;
        if (eig) {
            char bron[40]; snprintf(bron, sizeof(bron), "eigenaar (%s)", via);
            slot_zet((int)nr, dicht, bron);
        } else {
            int rd = slot_toegang_actie(idx, (int)nr, dicht, via);
            if (rd) { _slot_antw(num, "slot_fout", slot_reden_tekst(rd)); }
        }
    }
    String r; slot_json(r, eig ? -1 : idx); _tx(num, r);
}

// ─── Instellingen-tab in de webapp (eigenaar-only) — boot/eigenaar-info,
// zeilnummer en apparaatnaam in één keer op-/afhalen. eig_vals bevat privé
// gegevens (adres/telefoon/e-mail), vandaar dat dit uitsluitend op expliciet
// verzoek van een reeds-eigenaar-geverifieerde klant verstuurd wordt (zie
// de niveau-check in _verwerk_cmd()), nooit automatisch bij het verbinden.
static String _instellingen_json() {
    String s = F("{\"t\":\"instellingen\",\"zeilnr\":\"");
    s += zeilnummer;
    s += F("\",\"naam\":\""); s += net_eigen_naam;
    s += F("\",\"boot\":[");
    for (int i = 0; i < INFO_BOOT_VELDEN; i++) {
        if (i) s += ',';
        s += F("{\"label\":\""); s += info_boot_label(i);
        s += F("\",\"waarde\":\""); s += info_boot_veld(i);
        s += F("\",\"num\":"); s += info_boot_numeriek(i) ? 1 : 0;
        s += '}';
    }
    s += F("],\"eig\":[");
    for (int i = 0; i < INFO_EIG_VELDEN; i++) {
        if (i) s += ',';
        s += F("{\"label\":\""); s += info_eig_label(i);
        s += F("\",\"waarde\":\""); s += info_eig_veld(i);
        s += F("\"}");
    }
    s += F("]}");
    return s;
}

static String _gast_json() {
    String s = F("{\"t\":\"gastlijst\",\"items\":[");
    for (int i = 0; i < gast_pin_cnt; i++) {
        if (i) s += ',';
        char rest[24]; gast_resterend_tekst(i, rest, sizeof(rest));
        s += F("{\"code\":\""); s += gast_pin[i].code;
        s += F("\",\"naam\":\""); s += gast_pin[i].naam;
        s += F("\",\"resterend\":\""); s += rest;
        s += F("\",\"niveau\":"); s += gast_pin[i].niveau;
        s += F(",\"niveauNaam\":\""); s += niveau_naam(gast_pin[i].niveau);
        s += F("\"}");
    }
    s += F("]}");
    return s;
}

// ─── INSTELLINGEN → TOEGANG (webapp) — berichtlimiet per MAC-adres (zie
// mac_record.h). 0 = geen limiet.
static String _berichtlimiet_json() {
    String s = F("{\"t\":\"berichtlimiet\",\"ingelogd\":"); s += bericht_limiet_ingelogd;
    s += F(",\"gast\":"); s += bericht_limiet_gast;
    s += F(",\"resetUren\":"); s += bericht_limiet_reset_uren;
    s += F("}");
    return s;
}

// ─── INSTELLINGEN → VERBINDINGEN (webapp) — Meldingen (CallMeBot). Eigenaar-
// only; de lange Signal-/WhatsApp-code is nu vanaf een computer/telefoon te
// plakken i.p.v. op het scherm van de boordcomputer te moeten intypen.
static String _melding_json() {
    String s = F("{\"t\":\"melding\",\"aan\":");
    s += melding_aan ? F("true") : F("false");
    s += F(",\"bijOpstart\":"); s += melding_bij_opstart ? F("true") : F("false");
    s += F(",\"hartslag\":"); s += melding_hartslag;
    s += F(",\"hartslagUur\":"); s += melding_hartslag_uur;
    s += F(",\"hartslagDag\":"); s += melding_hartslag_dag;
    s += F(",\"eigSignalKey\":\""); s += melding_eigenaar_signal_key;
    s += F("\",\"eigWhatsappKey\":\""); s += melding_eigenaar_whatsapp_key;
    s += F("\",\"eigSignalTel\":\""); s += melding_eigenaar_signal_tel;
    s += F("\",\"eigWhatsappTel\":\""); s += melding_eigenaar_whatsapp_tel;
    s += F("\",\"extra\":[");
    for (int i = 0; i < MELDING_MAX_EXTRA; i++) {
        if (i) s += ',';
        MeldingOntvanger& m = melding_extra[i];
        s += F("{\"naam\":\""); s += m.naam;
        s += F("\",\"tel\":\""); s += m.tel;
        s += F("\",\"signalKey\":\""); s += m.signal_key;
        s += F("\",\"whatsappKey\":\""); s += m.whatsapp_key;
        s += F("\",\"signalTel\":\""); s += m.signal_tel;
        s += F("\",\"whatsappTel\":\""); s += m.whatsapp_tel;
        s += F("\",\"cat\":[");
        for (int c = 0; c < MELDING_CAT_N; c++) { if (c) s += ','; s += m.cat[c] ? "true" : "false"; }
        s += F("]}");
    }
    s += F("]}");
    return s;
}

// ─── Scherm-synchronisatie (BKOS-weergave in de webapp) ───────────────────────
// De webapp kan het scherm van de boordcomputer volgen ("synchroon") en sturen.
// Minimaal niveau om naar een scherm te navigeren; wie dat niveau niet heeft ziet het
// scherm in de webapp geblurd met een toegangsmelding.
static int _scherm_min_niveau(int s) {
    switch (s) {
        case SCREEN_INFO: case SCREEN_POST: case SCREEN_BERICHT:         return NIVEAU_GEEN;
        case SCREEN_MAIN: case SCREEN_HAVEN: case SCREEN_PANEEL:
        case SCREEN_HUISPANEEL: case SCREEN_METEO: case SCREEN_VICTRON:  return NIVEAU_GAST;
        default:                                                         return NIVEAU_EIGENAAR;
    }
}
// Schermen waar de webapp naartoe mag sturen (geen kalibratie, OTA of losse Lua-app)
static bool _scherm_toegestaan(int s) {
    return (s >= 0 && s <= SCREEN_POST && s != SCREEN_LUA_APP && s != SCREEN_CALIBRATIE && s != SCREEN_OTA) || s == SCREEN_LOGBOEK;
}

// ─── BKOS-weergave: alles wat de webapp nodig heeft om het boordcomputerscherm
// pixel-voor-pixel na te tekenen (palet in RGB565, klok, statusbalk-iconen,
// bootmodel, lichtstanden, weerstrook, interieurbalk). De webapp tekent zelf —
// hier staat uitsluitend STAAT, geen opmaak.
static void _ui_esc(String& s, const char* t) {
    for (; *t; t++) { char c = *t; if (c == '"' || c == '\\') s += '\\'; if ((uint8_t)c >= 0x20) s += c; }
}
static String _ui_json() {
    String s; s.reserve(1100);
    s = F("{\"t\":\"ui\",\"pal\":[");
    s += C_BG; s += ','; s += C_SURFACE; s += ','; s += C_SURFACE2; s += ','; s += C_SURFACE3; s += ',';
    s += C_STATUSBAR; s += ','; s += C_NAVBAR; s += ','; s += C_TEXT; s += ','; s += C_TEXT_DIM; s += ',';
    s += C_TEXT_DARK; s += ','; s += C_DARK_GRAY; s += ','; s += C_CYAN;
    s += F("],\"tijd\":\""); _ui_esc(s, klok_tijd.c_str());
    s += F("\",\"wifi\":"); s += wifi_verbonden ? 2 : ((meteo_laatste_update > 0 && (unsigned long)(millis() - meteo_laatste_update) < 1800000UL) ? 1 : 0);
    s += F(",\"hot\":"); s += wifi_hotspot_actief() ? 1 : 0;
    s += F(",\"bel\":"); s += (post_ongelezen_aantal() > 0 || io_deel_ergens_post()) ? 1 : 0;
    // 0.2.261130.10: statusbalk zoals op het toestel (nav_bar.ino) + scheepsnaam-stijl (screen_huisnaam)
    s += F(",\"ng\":"); s += net_gezondheid(nullptr, 0);
    s += F(",\"mo\":"); s += io_motor_draait_ergens() ? 1 : 0;
    s += F(",\"wal\":"); s += io_walstroom_ergens() ? 1 : 0;
    s += F(",\"al\":"); s += (sb_waarschuwing_actief || io_deel_ergens_alert()) ? 1 : 0;
    // Sloten + kamerpaneel (0.2.261230.6): kleur hangslot (staat 0-3, LET OP), wat dit scherm nu toont
    s += F(",\"sl\":"); s += slot_staat_alle(); s += F(",\"slw\":"); s += slot_ergens_waarschuwing() ? 1 : 0;
    s += F(",\"slk\":"); s += slot_staat_zones(kamer_slot_zones(-1));
    s += F(",\"km\":"); s += kamer_modus ? 1 : 0;
    s += F(",\"vm\":"); s += vaar_modus;
    s += F(",\"df\":"); s += licht_dagfase();
    s += F(",\"hn\":["); s += huisnaam_aan ? 1 : 0; s += ','; s += huisnaam_kleur; s += ',';
    s += huisnaam_achter_aan ? 1 : 0; s += ','; s += huisnaam_achter; s += ','; s += huisnaam_fnt; s += ','; s += huisnaam_grootte; s += ']';
    {   // ESP-NOW: master en slave moeten op hetzelfde wifi-kanaal zitten (zelfde netwerk)
        char t[96]; int g = net_gezondheid(t, sizeof(t));
        s += F(",\"nt\":\""); if (g >= 1) _ui_esc(s, t); s += '"';
    }
    s += F(",\"alt\":\""); _ui_esc(s, sb_waarschuwing_actief ? sb_waarschuwing_tekst : ""); s += '"';
    s += F(",\"upd\":"); s += ota_nieuwer_beschikbaar ? 1 : 0;
    s += F(",\"cat\":"); s += boot_cat; s += F(",\"mod\":"); s += boot_model;
    s += F(",\"auto\":"); s += vaarmodus_auto ? 1 : 0;
    s += F(",\"im\":"); s += interieur_modus;
    s += F(",\"ik\":"); s += interieur_kleur_rood ? 1 : 0;
    // lichtstanden masttop(anker) / stoom / 3kl / hek / navi  (LSTATE_*)
    int k_a=-1,k_s=-1,k_3=-1,k_n=-1,k_h=-1; bool wit=false, rood=false;
    for (int i = 0; i < io_kanalen_cnt && i < MAX_IO_KANALEN; i++) {
        if      (io_naam_is(i, "**L_anker")) k_a = i;
        else if (io_naam_is(i, "**L_stoom")) k_s = i;
        else if (io_naam_is(i, "**L_3kl"))   k_3 = i;
        else if (io_naam_is(i, "**L_navi"))  k_n = i;
        else if (io_naam_is(i, "**L_hek"))   k_h = i;
        if (io_naam_is(i, "**IL_wit")  && io_output[i] == IO_AAN) wit  = true;
        if (io_naam_is(i, "**IL_rood") && io_output[i] == IO_AAN) rood = true;
    }
    s += F(",\"lt\":[");
    s += (k_a>=0)?io_licht_staat(k_a):0; s += ','; s += (k_s>=0)?io_licht_staat(k_s):0; s += ',';
    s += (k_3>=0)?io_licht_staat(k_3):0; s += ','; s += (k_h>=0)?io_licht_staat(k_h):0; s += ',';
    s += (k_n>=0)?io_licht_staat(k_n):0;
    s += F("],\"iw\":"); s += wit ? 1 : 0; s += F(",\"ir\":"); s += rood ? 1 : 0;
    // nav-midden (Bericht + apps in de balk): alleen labels, rest is vast
    s += F(",\"nav\":[");
    for (int i = 0; i < nav_midden_cnt; i++) {
        if (i) s += ',';
        s += F("{\"l\":\""); _ui_esc(s, nav_midden[i].label); s += F("\",\"s\":"); s += nav_midden[i].scherm; s += '}';
    }
    { char hf[64]; haven_achtergrond_url(hf, sizeof(hf)); s += F("],\"hf\":\""); _ui_esc(s, hf); s += '"'; }
    s += F(",\"fnt\":"); s += lettertype_keuze;   // gekozen lettertype (webapp laadt /bkos_font.bin?f=N)
    s += F(",\"mg\":"); s += meteo_geladen ? 1 : 0;
    s += F(",\"mc\":"); s += meteo_weer_code; s += F(",\"md\":"); s += meteo_is_dag ? 1 : 0;
    // weerstrook
    char b[40];
    s += F(",\"w\":{\"o\":\""); _ui_esc(s, meteo_geladen ? meteo_weer_omschrijving(meteo_weer_code) : "");
    snprintf(b, sizeof(b), "%.1f", meteo_temp);      s += F("\",\"t\":\""); s += b;
    snprintf(b, sizeof(b), "%.0f", meteo_temp_max);  s += F("\",\"tm\":\""); s += b;
    snprintf(b, sizeof(b), "%s B%d", meteo_wind_richting(meteo_wind_dir), meteo_beaufort(meteo_wind_ms)); s += F("\",\"wr\":\""); _ui_esc(s, b);
    snprintf(b, sizeof(b), "stoot B%d", meteo_beaufort(meteo_wind_max)); s += F("\",\"ws\":\""); s += b;
    snprintf(b, sizeof(b), "%.1fm/s", meteo_wind_ms); s += F("\",\"wm\":\""); s += b;
    snprintf(b, sizeof(b), "%.2fm", meteo_waterstand_nu()); s += F("\",\"nu\":\""); s += b;
    s += F("\",\"ri\":"); s += meteo_getij_richting();
    s += F(",\"st\":\""); _ui_esc(s, getij_stations[meteo_station_idx].naam);
    float md = meteo_maan_dag(); if (isnan(md)) md = 0;   // NaN zou ongeldige JSON geven
    char mb[12]; meteo_maan_nautisc(md, mb, sizeof(mb));
    s += F("\",\"mn\":\""); _ui_esc(s, mb);
    snprintf(b, sizeof(b), "%.3f", md / 29.53f); s += F("\",\"mf\":"); s += b;
    s += F(",\"gt\":[");
    {
        time_t nu = time(nullptr); int hw=-1, lw=-1;
        for (int i = 0; i < getij_ext_cnt && (hw < 0 || lw < 0); i++)
            if (getij_ext[i].tijd > nu) { if (hw<0 && getij_ext[i].hoog_water) hw=i; if (lw<0 && !getij_ext[i].hoog_water) lw=i; }
        int ix[2]; int c = 0;
        if (hw>=0 && lw>=0) { bool he = getij_ext[hw].tijd <= getij_ext[lw].tijd; ix[0]=he?hw:lw; ix[1]=he?lw:hw; c=2; }
        else if (hw>=0) { ix[0]=hw; c=1; } else if (lw>=0) { ix[0]=lw; c=1; }
        for (int k = 0; k < c; k++) {
            const GetijHarmExt& e = getij_ext[ix[k]]; struct tm* lt = localtime(&e.tijd);
            snprintf(b, sizeof(b), "%s %02d:%02d %.2fm", e.hoog_water ? "HW" : "LW", lt->tm_hour, lt->tm_min, e.hoogte);
            if (k) s += ','; s += '"'; s += b; s += '"';
        }
    }
    s += F("]}");
    // Victron mini-widget
    s += F(",\"vic\":");
    if (victron_apparaten_cnt > 0) {
        char k[VICTRON_SLEUTEL_LEN];
        victron_sleutel(0, "batt_v",  k); float bv = data_lees_f(k, -1.0f);
        victron_sleutel(0, "solar_w", k); int   sw = data_lees_i(k, -1);
        victron_sleutel(0, "yield_wh",k); float yw = data_lees_f(k, -1.0f); long oud = data_leeftijd(k);
        bool vers = (oud >= 0 && oud < 60);
        char a1[14], a2[14], a3[14];
        if (bv >= 0) snprintf(a1, 14, "%.1fV", bv); else snprintf(a1, 14, "--.-V");
        if (sw >= 0) snprintf(a2, 14, "%dW", sw);   else snprintf(a2, 14, "--W");
        if (yw >= 0 && vers) { if (yw >= 1000.0f) snprintf(a3, 14, "%.1fkWh", yw/1000.0f); else snprintf(a3, 14, "%.0fWh", yw); } else snprintf(a3, 14, "--Wh");
        s += F("{\"v\":"); s += vers ? 1 : 0; s += F(",\"a\":[\""); s += a1; s += F("\",\""); s += a2; s += F("\",\""); s += a3; s += F("\"]}");
    } else s += F("null");
    s += '}';
    return s;
}
static String _ui_prev;
static unsigned long _herteken_na_ms = 0;   // tweede hertekening na een webapp-opdracht (zie _verwerk_cmd)

// INFO-scherm van de BKOS-weergave: zelfde velden als screen_info.ino. Wat je ziet hangt af
// van je niveau: bootgegevens en de naam van de eigenaar zijn openbaar (net als vroeger op de
// webapp), telefoon/stad/adres/e-mail en de SYSTEEM-tab alleen voor de eigenaar.
// Kleurcodes systeemregels: 0=tekst 1=cyaan 2=groen 3=amber 4=rood 5=gedimd
static void _inf_rij(String& s, bool& eerste, const char* label, const char* waarde, int kleur) {
    if (!eerste) s += ','; eerste = false;
    s += F("[\""); _ui_esc(s, label); s += F("\",\""); _ui_esc(s, waarde); s += F("\","); s += kleur; s += ']';
}
static const char* _inf_modus(uint8_t m) {
    switch (m) { case NET_MASTER: return "master"; case NET_SLAVE: return "slave"; case NET_EXTRA: return "extra"; case NET_HEADLESS: return "headless"; default: return "standalone"; }
}
static String _info_scherm_json(int niveau) {
    bool eig = niveau >= NIVEAU_EIGENAAR;
    String s; s.reserve(900);
    s = F("{\"t\":\"info_scherm\",\"niv\":"); s += niveau;
    s += F(",\"boot\":[");
    for (int i = 0; i < INFO_BOOT_VELDEN; i++) {
        if (i) s += ',';
        s += F("[\""); _ui_esc(s, info_boot_label(i)); s += F("\",\""); _ui_esc(s, info_boot_veld(i));
        s += F("\","); s += info_boot_numeriek(i) ? 1 : 0; s += ']';
    }
    s += F("],\"eig\":[");
    for (int i = 0; i < INFO_EIG_VELDEN; i++) {
        if (i) s += ',';
        s += F("[\""); _ui_esc(s, info_eig_label(i)); s += F("\",");
        if (i == 0 || eig) { s += '"'; _ui_esc(s, info_eig_veld(i)); s += '"'; } else s += F("null");
        s += ']';
    }
    s += F("],\"sys\":");
    if (!eig) { s += F("null}"); return s; }
    char b[48];
    s += F("{\"naam\":\""); _ui_esc(s, net_eigen_naam); s += F("\",\"l\":[");
    bool e = true;
    if (net_eigen_naam[0] && strcmp(net_eigen_naam, "BKOS-NUI") != 0) snprintf(b, sizeof(b), "%s (%s)", net_eigen_naam, _inf_modus(net_modus));
    else snprintf(b, sizeof(b), "%s", _inf_modus(net_modus));
    _inf_rij(s, e, "", b, 1);
    _inf_rij(s, e, "Versie:", BKOS_NUI_VERSIE, 1);
    const char* rr = slaap_laatste_onverwachte_reset();
    _inf_rij(s, e, "Reset:", rr, strcmp(rr, "geen bekend") == 0 ? 5 : 3);
    if (bkoss_actief) { snprintf(b, sizeof(b), "%s  OK", bkoss_versie); _inf_rij(s, e, "BKOSS:", b, 2); }
    else _inf_rij(s, e, "BKOSS:", "niet gevonden", 4);
    _inf_rij(s, e, "WiFi:", wifi_verbonden ? "verbonden" : "geen verbinding", wifi_verbonden ? 2 : 3);
    {   // chiptemperatuur: groen < 65, oranje < 75, rood daarboven (kleurcodes als SYS_KLEUR in de webapp)
        float ct = chip_temp_nu(); chip_temp_tekst(b, sizeof(b), "\xC2\xB0");
        _inf_rij(s, e, "Chip:", b, isnan(ct) ? 5 : ct >= 75 ? 4 : ct >= 65 ? 3 : 2);
    }
    snprintf(b, sizeof(b), "%d mod / %d kn", io_aparaten_cnt, io_kanalen_cnt); _inf_rij(s, e, "IO:", b, 0);
    for (int m = 0; m < io_aparaten_cnt && m < 4; m++) {
        int ch = (io_aparaten[m] == MODULE_LOGICA16 || io_aparaten[m] == MODULE_SCHAKEL16) ? 16 : 8;
        char ml[8]; snprintf(ml, sizeof(ml), "  m%d:", m + 1);
        snprintf(b, sizeof(b), "%s (%d kn)", io_module_naam(io_aparaten[m]), ch); _inf_rij(s, e, ml, b, 1);
    }
    s += F("],\"r\":[");
    e = true;
    if (net_modus == NET_STANDALONE) _inf_rij(s, e, "", "Geen netwerk actief", 5);
    else if (net_modus == NET_MASTER) {
        snprintf(b, sizeof(b), "NETWERK  (%d)", net_peers_cnt); _inf_rij(s, e, "", b, 1);
        int tm = io_aparaten_cnt, tk = io_kanalen_cnt;
        for (int i = 0; i < net_peers_cnt; i++) if (net_peers[i].bevestigd) { tm += net_peers[i].io_modules; tk += net_peers[i].io_kanalen; }
        snprintf(b, sizeof(b), "%d mod / %d kn", tm, tk); _inf_rij(s, e, "Totaal IO:", b, 0);
        for (int i = 0; i < net_peers_cnt; i++) {
            if (!net_peers[i].bevestigd) continue;
            const char* pn = net_peers[i].naam[0] ? net_peers[i].naam : "?";
            snprintf(b, sizeof(b), "%s (%s)", pn, _inf_modus(net_peers[i].modus)); _inf_rij(s, e, "", b, net_peers[i].actief ? 0 : 5);
        }
    } else {
        _inf_rij(s, e, "", info_master_synced ? (net_master_bekend() ? "MASTER" : "MASTER (niet verbonden)") : "Wacht op master info...", info_master_synced ? 1 : 5);
        if (info_master_synced) {
            _inf_rij(s, e, "Versie:", info_master_versie, 1);
            _inf_rij(s, e, "Netwerk:", net_gepaard ? "verbonden" : "geen verbinding", net_gepaard ? 2 : 3);
        }
    }
    s += F("]}}");
    return s;
}

// METEO → WEER in de BKOS-weergave: dezelfde gegevens als meteo_weer_teken() (screen_meteo.ino)
static String _meteo_scherm_json() {
    String s; s.reserve(900); char b[48];
    s = F("{\"t\":\"meteo_scherm\",\"geladen\":"); s += meteo_geladen ? 1 : 0;
    s += F(",\"wifi\":"); s += wifi_verbonden ? 1 : 0;
    s += F(",\"stad\":\""); _ui_esc(s, meteo_weer_stad[0] ? meteo_weer_stad : meteo_stad);
    s += F("\",\"station\":\""); _ui_esc(s, getij_stations[meteo_station_idx].naam);
    s += F("\",\"upd\":\"");
    if (meteo_update_tijd > 0) { struct tm lt; localtime_r(&meteo_update_tijd, &lt); snprintf(b, sizeof(b), "%02d:%02d", lt.tm_hour, lt.tm_min); s += b; }
    s += F("\",\"code\":"); s += meteo_weer_code; s += F(",\"dag\":"); s += meteo_is_dag ? 1 : 0;
    snprintf(b, sizeof(b), "%.1f", isnan(meteo_temp) ? 0.0f : meteo_temp); s += F(",\"temp\":\""); s += b;
    s += F("\",\"oms\":\""); _ui_esc(s, meteo_weer_omschrijving(meteo_weer_code));
    s += F("\",\"wr\":\""); _ui_esc(s, meteo_wind_richting(meteo_wind_dir));
    s += F("\",\"wdir\":"); s += meteo_wind_dir;
    s += F(",\"bft\":"); s += meteo_beaufort(meteo_wind_ms); s += F(",\"bftmax\":"); s += meteo_beaufort(meteo_wind_max);
    snprintf(b, sizeof(b), "%.1f", isnan(meteo_wind_ms) ? 0.0f : meteo_wind_ms); s += F(",\"ms\":\""); s += b; s += '"';
    if (meteo_zonsopgang > 0 && meteo_zonsondergang > meteo_zonsopgang) {
        struct tm a, o; localtime_r(&meteo_zonsopgang, &a); localtime_r(&meteo_zonsondergang, &o);
        snprintf(b, sizeof(b), "%02d:%02d", a.tm_hour, a.tm_min); s += F(",\"zop\":\""); s += b;
        snprintf(b, sizeof(b), "%02d:%02d", o.tm_hour, o.tm_min); s += F("\",\"zon\":\""); s += b;
        long duur = meteo_zonsondergang - meteo_zonsopgang;
        snprintf(b, sizeof(b), "%ldh%02ldm daglicht", duur / 3600, (duur % 3600) / 60); s += F("\",\"duur\":\""); s += b;
        time_t nu = time(nullptr); float fr = 0.5f;
        if (nu >= meteo_zonsopgang && nu <= meteo_zonsondergang) fr = (float)(nu - meteo_zonsopgang) / (float)(meteo_zonsondergang - meteo_zonsopgang);
        else fr = (nu > meteo_zonsondergang) ? 1.0f : 0.0f;
        snprintf(b, sizeof(b), "%.3f", fr); s += F("\",\"frac\":"); s += b;
    }
    { time_t nu = time(nullptr); struct tm lt; localtime_r(&nu, &lt); s += F(",\"wday\":"); s += lt.tm_wday; }
    s += F(",\"dagen\":[");
    for (int i = 0; i < 7; i++) {
        if (i) s += ',';
        s += '['; s += meteo_dag_code[i];
        snprintf(b, sizeof(b), ",%.0f,%.0f,\"", isnan(meteo_dag_temp_max[i]) ? 0.0f : meteo_dag_temp_max[i], isnan(meteo_dag_temp_min[i]) ? 0.0f : meteo_dag_temp_min[i]); s += b;
        _ui_esc(s, meteo_wind_richting(meteo_dag_wind_dir[i])); s += F("\","); s += meteo_beaufort(meteo_dag_wind[i]); s += ']';
    }
    s += F("]}");
    return s;
}

// METEO-dagdetail (meteo_detail_teken): 24 uur [bewolking%, regenkans%, temp, weercode] + koptekst
static String _meteo_dag_json(int d) {
    if (d < 0 || d > 6) d = 0;
    String s; s.reserve(1200); char b[64];
    s = F("{\"t\":\"meteo_dag\",\"d\":"); s += d;
    time_t dt = time(nullptr) + (time_t)d * 86400L; struct tm tm; localtime_r(&dt, &tm);
    static const char* dn[] = {"Zondag","Maandag","Dinsdag","Woensdag","Donderdag","Vrijdag","Zaterdag"};
    static const char* mn[] = {"jan","feb","mrt","apr","mei","jun","jul","aug","sep","okt","nov","dec"};
    snprintf(b, sizeof(b), "%s %d %s", dn[tm.tm_wday], tm.tm_mday, mn[tm.tm_mon]); s += F(",\"label\":\""); s += b;
    s += F("\",\"code\":"); s += meteo_dag_code[d];
    s += F(",\"oms\":\""); _ui_esc(s, meteo_weer_omschrijving(meteo_dag_code[d]));
    s += F("\",\"wr\":\""); _ui_esc(s, meteo_wind_richting(meteo_dag_wind_dir[d]));
    s += F("\",\"bft\":"); s += meteo_beaufort(meteo_dag_wind[d]);
    snprintf(b, sizeof(b), "%.0f", meteo_dag_temp_min[d]); s += F(",\"tmin\":"); s += b;   // (graden-teken bouwt de webapp: \xF7 is geen geldige UTF-8)
    snprintf(b, sizeof(b), "%.0f", meteo_dag_temp_max[d]); s += F(",\"tmax\":"); s += b;
    if (meteo_dag_zonsopgang[d] > 0) {
        struct tm a, o; localtime_r(&meteo_dag_zonsopgang[d], &a); localtime_r(&meteo_dag_zonsondergang[d], &o);
        snprintf(b, sizeof(b), "%02d:%02d", a.tm_hour, a.tm_min); s += F(",\"zop\":\""); s += b;
        snprintf(b, sizeof(b), "%02d:%02d", o.tm_hour, o.tm_min); s += F("\",\"zon\":\""); s += b; s += '"';
    }
    s += F(",\"uur\":");
    if (!meteo_uur_geladen) { s += F("null}"); return s; }
    s += '[';
    for (int h = 0; h < 24; h++) {
        int i = d * 24 + h; if (h) s += ',';
        s += '['; s += meteo_uur_cloud[i]; s += ','; s += meteo_uur_neerslag_kans[i]; s += ',';
        snprintf(b, sizeof(b), "%.1f", isnan(meteo_uur_temp[i]) ? 0.0f : meteo_uur_temp[i]); s += b; s += ','; s += meteo_uur_wcode[i]; s += ']';
    }
    s += F("]}");
    return s;
}

// METEO → GETIJ: hoog-/laagwater rond nu (max 60) + nu-balk (maan, station, LAT-correctie)
static String _meteo_getij_json() {
    String s; s.reserve(2600); char b[48];
    const int MAXN = 300;
    GetijExtreme* buf = (GetijExtreme*)malloc(sizeof(GetijExtreme) * MAXN);   // groot: niet op de stack
    int n = 0;
    if (buf) getijdata_get(getijdata_station_idx, buf, MAXN, &n);
    time_t nu = time(nullptr);
    int prev = -1; for (int i = 0; i < n; i++) { if (buf[i].tijdstip < nu) prev = i; else break; }
    int start = prev > 4 ? prev - 4 : 0, eind = start + 60 < n ? start + 60 : n;
    s = F("{\"t\":\"meteo_getij\",\"nu\":"); s += (uint32_t)nu;
    s += F(",\"station\":\""); _ui_esc(s, getijdata_naam(getijdata_station_idx));
    s += F("\",\"latoff\":"); s += getijdata_lat_offset(getijdata_station_idx);
    float md = meteo_maan_dag(); if (isnan(md)) md = 0;
    snprintf(b, sizeof(b), "%.2f", md); s += F(",\"maand\":"); s += b;
    char mb[12]; meteo_maan_nautisc(md, mb, sizeof(mb)); s += F(",\"maan\":\""); _ui_esc(s, mb);
    s += F("\",\"wifi\":"); s += wifi_verbonden ? 1 : 0;
    s += F(",\"ext\":[");
    for (int i = start; i < eind; i++) {
        if (i > start) s += ',';
        struct tm lt; localtime_r(&buf[i].tijdstip, &lt);
        // [unix, hw, nap_cm, lat_cm, weekdag, dag, maand, uur, minuut] — lokale tijd al uitgerekend
        snprintf(b, sizeof(b), "[%lu,%d,%.0f,%.0f,%d,%d,%d,%d,%d]", (unsigned long)buf[i].tijdstip, buf[i].is_hoogwater ? 1 : 0,
                 buf[i].waterstand_nap_cm, buf[i].waterstand_lat_cm, lt.tm_wday, lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
        s += b;
    }
    s += F("]}");
    if (buf) free(buf);
    return s;
}

static String _scherm_json() {
    String s = F("{\"t\":\"scherm\",\"s\":"); s += actief_scherm;
    if (actief_scherm == SCREEN_CONFIG) { s += F(",\"c\":"); s += cfg_sectie_huidig(); }   // open CONFIG-onderdeel
    if (actief_scherm == SCREEN_METEO)  {                                                   // open METEO-tabblad (+ WEER: dagdetail/offset)
        s += F(",\"m\":"); s += meteo_tab;
        s += F(",\"md\":"); s += meteo_detail_huidig(); s += F(",\"mo\":"); s += meteo_offset_huidig();
    }
    if (actief_scherm == SCREEN_VICTRON){ s += F(",\"v\":"); s += victron_tab; }           // open VICTRON-tabblad
    s += '}';
    return s;
}
// Subtoestand van het actieve scherm (CONFIG-onderdeel / METEO-tab / VICTRON-tab): wijziging = scherm opnieuw melden
static int _scherm_sub() {
    if (actief_scherm == SCREEN_CONFIG)  return cfg_sectie_huidig();
    if (actief_scherm == SCREEN_METEO)   return meteo_sub_huidig();
    if (actief_scherm == SCREEN_VICTRON) return victron_tab;
    return -1;
}
// VICTRON-scherm in de webapp: per apparaat dezelfde waarden als de DATA-kaart (screen_victron.ino)
static String _victron_json() {
    String s; s.reserve(900);
    char b[40], k[VICTRON_SLEUTEL_LEN];
    s = F("{\"t\":\"victron\",\"a\":[");
    for (int i = 0; i < victron_apparaten_cnt; i++) {
        const VictronApparaat& a = victron_apparaten[i];
        victron_sleutel(i, "batt_v",   k); float bv = data_lees_f(k, -1.0f);
        victron_sleutel(i, "solar_w",  k); int   sw = data_lees_i(k, -1);
        victron_sleutel(i, "yield_wh", k); float yw = data_lees_f(k, -1.0f);
        victron_sleutel(i, "staat",    k); int   st = data_lees_i(k, -1); long lft = data_leeftijd(k);
        int rssi = 0;
        for (int j = 0; j < victron_ontdekt_cnt; j++) if (strcmp(victron_ontdekt[j].mac, a.mac) == 0) { rssi = victron_ontdekt[j].rssi; break; }
        if (i) s += ',';
        s += F("{\"n\":\""); _ui_esc(s, a.naam[0] ? a.naam : a.mac);
        s += F("\",\"mac\":\""); _ui_esc(s, a.mac);
        s += F("\",\"ty\":\""); _ui_esc(s, victron_type_naam(a.type));
        s += F("\",\"st\":\""); if (st >= 0) _ui_esc(s, victron_staat_naam(st));
        snprintf(b, sizeof(b), "\",\"v\":%.2f,\"w\":%d,\"y\":%.0f", bv, sw, yw); s += b;
        s += F(",\"l\":"); s += lft; s += F(",\"k\":"); s += a.heeft_sleutel ? 1 : 0;
        s += F(",\"r\":"); s += rssi; s += '}';
    }
    s += F("],\"o\":[");
    bool eerste = true;
    for (int j = 0; j < victron_ontdekt_cnt; j++) {
        const VictronOntdekt& o = victron_ontdekt[j];
        bool cfg = false;
        for (int i = 0; i < victron_apparaten_cnt; i++) if (strcmp(victron_apparaten[i].mac, o.mac) == 0) cfg = true;
        if (cfg) continue;
        if (!eerste) s += ','; eerste = false;
        s += F("{\"n\":\""); _ui_esc(s, o.naam[0] ? o.naam : o.mac);
        s += F("\",\"mac\":\""); _ui_esc(s, o.mac);
        s += F("\",\"ty\":\""); _ui_esc(s, victron_type_naam(o.type));
        s += F("\",\"r\":"); s += o.rssi; s += '}';
    }
    s += F("],\"scan\":"); s += victron_scan_actief ? 1 : 0; s += '}';
    return s;
}
static int _ws_prev_scherm = -1, _ws_prev_cfg = -1;

// ONLINE TOEGANG voor de webapp (alleen eigenaar): status + koppelcode
static String _online_json() {
    String s = F("{\"t\":\"online\",\"aan\":"); s += online_aan ? 1 : 0;
    s += F(",\"st\":\""); s += online_status();
    s += F("\",\"code\":\""); s += online_koppelcode();
    s += F("\",\"s\":"); s += online_code_rest_s();
    s += F(",\"leden\":"); s += online_leden(); s += '}';
    return s;
}
static void _online_naar_eigenaren() {
    String m = _online_json();
    for (uint8_t i = 0; i < BKOS_KLANT_N; i++)
        if (_ws_klanten[i] && _ws_niveau[i] >= NIVEAU_EIGENAAR && (i >= BKOS_BLE_NUM || _ws.clientIsConnected(i))) _tx(i, m);
}

// _verwerk_cmd: alleen Arduino-types in handtekening → prototype OK
static void _verwerk_cmd(uint8_t num, const String& t) {
    {   // spoor: "ws:<type>"
        char sp[24]; int a = t.indexOf(F("\"t\":\""));
        String typ = (a >= 0) ? t.substring(a + 5, a + 5 + 18) : String("?");
        int q = typ.indexOf('"'); if (q >= 0) typ = typ.substring(0, q);
        snprintf(sp, sizeof(sp), "ws:%s", typ.c_str()); bkos_spoor(sp);
    }
    if (t.indexOf(F("\"auth\"")) >= 0) {
        int idx = t.indexOf(F("\"pin\":\""));
        if (idx >= 0) {
            int s2 = idx + 7, e2 = t.indexOf('"', s2);
            char buf[8] = {0};
            t.substring(s2, e2).toCharArray(buf, sizeof(buf));
            uint8_t pid[6];
            if (num >= BKOS_BLE_NUM) pin_bewaking_id_ble(pid); else pin_bewaking_id_voor_ip(_ws.remoteIP(num), pid);   // BLE + internet: geen IP
            PinBewStatus pst; uint32_t psec;
            int niveau = pin_niveau_bewaakt(pid, buf, &pst, &psec);
            // Alleen bij een geldige pincode wisselen: een foute poging ("inloggen met een andere
            // pincode") laat een bestaande login staan in plaats van je uit te loggen.
            if (niveau > NIVEAU_GEEN) _ws_niveau[num] = niveau;
#if SLOT_CODES
            if (niveau > NIVEAU_GEEN) snprintf(_ws_pin[num], 5, "%s", niveau < NIVEAU_EIGENAAR ? buf : "");
#endif
            String r;
            if (niveau > NIVEAU_GEEN) {
                r = F("{\"t\":\"auth_ok\",\"niveau\":"); r += niveau; r += '}';
                // Onthoud deze geslaagde pincode op het MAC-adres van deze client,
                // zodat een volgende reconnect (ander apparaat/browser, of dezelfde
                // browser na gewiste opslag) automatisch weer inlogt — zie
                // mac_record.h. Alleen zinvol/betrouwbaar via de eigen hotspot.
                uint8_t mac[6];
                if (num < BKOS_BLE_NUM && wifi_mac_voor_ip(_ws.remoteIP(num), mac)) mac_record_login_onthoud(mac, buf);
            } else if (pst == PINSTAT_ZWART) {
                r = F("{\"t\":\"auth_geblokkeerd\",\"zwart\":true}");
            } else if (pst == PINSTAT_WACHT) {
                r = F("{\"t\":\"auth_geblokkeerd\",\"sec\":"); r += psec; r += '}';
            } else {
                r = F("{\"t\":\"auth_fout\"}");
            }
            _tx(num, r);
        }
        return;
    }
    if (t.indexOf(F("\"t\":\"slot_")) >= 0) { _slot_cmd(num, t); return; }   // sloten: eigen codes, vóór de gastencheck
    if (t.indexOf(F("\"online_")) >= 0) {   // online_get / online_zet / online_koppel
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        if (t.indexOf(F("\"online_zet\"")) >= 0) online_zet(t.indexOf(F("\"aan\":1")) >= 0);
        else if (t.indexOf(F("\"online_koppel\"")) >= 0) online_koppelcode_vragen();
        String r = _online_json(); _tx(num, r);
        return;
    }
    if (t.indexOf(F("\"meteo_dag\"")) >= 0) {
        int a = t.indexOf(F("\"d\":")); String r = _meteo_dag_json(a >= 0 ? (int)t.substring(a + 4).toInt() : 0);
        _tx(num, r); return;
    }
    if (t.indexOf(F("\"meteo_getij\"")) >= 0) { String r = _meteo_getij_json(); _tx(num, r); return; }
    if (t.indexOf(F("\"getij_stations\"")) >= 0) {   // lijst RWS-stations, dichtstbij (weerlocatie) eerst
        String r; r.reserve(1200);
        r = F("{\"t\":\"getij_stations\",\"sel\":"); r += getijdata_station_idx; r += F(",\"l\":[");
        int n = getijdata_aantal_locaties(); if (n > 32) n = 32;
        int vol[32]; float km[32];
        float clat = cosf(meteo_lat * 0.01745329f);
        for (int i = 0; i < n; i++) {
            float la, lo; getijdata_latlon(i, &la, &lo);
            float dx = (lo - meteo_lon) * clat * 111.3f, dy = (la - meteo_lat) * 111.3f;
            km[i] = sqrtf(dx * dx + dy * dy); vol[i] = i;
        }
        for (int i = 1; i < n; i++) { int v = vol[i], j = i - 1; while (j >= 0 && km[vol[j]] > km[v]) { vol[j + 1] = vol[j]; j--; } vol[j + 1] = v; }
        for (int k = 0; k < n; k++) {
            if (k) r += ',';
            r += F("{\"i\":"); r += vol[k]; r += F(",\"n\":\""); _ui_esc(r, getijdata_naam(vol[k]));
            r += F("\",\"km\":"); r += (int)(km[vol[k]] + 0.5f); r += '}';
        }
        r += F("]}");
        _tx(num, r); return;
    }
    if (t.indexOf(F("\"getij_station_zet\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_GAST) { String r = F("{\"t\":\"auth_vereist\"}"); _tx(num, r); return; }
        int ii = t.indexOf(F("\"i\":"));
        if (ii >= 0) meteo_getij_station_kies((int)t.substring(ii + 4).toInt());
        String r = _meteo_getij_json(); _tx(num, r); return;
    }
    if (t.indexOf(F("\"meteo_stroom\"")) >= 0) {   // STROOM-weergave (vaartijd vs. getij): ook voor gasten, net als METEO
        if (_ws_niveau[num] < NIVEAU_GAST) { String r = F("{\"t\":\"auth_vereist\"}"); _tx(num, r); return; }
        int ai = t.indexOf(F("\"a\":\""));
        char a = (ai >= 0) ? t.charAt(ai + 5) : '?';
        int vi = t.indexOf(F("\"v\":"));
        meteo_web_stroom(a ? a : '?', vi >= 0 ? (int)t.substring(vi + 4).toInt() : 0);
        return;   // antwoord volgt via bkos_client_loop zodra de GUI-taak de weergave heeft opgebouwd
    }
    if (t.indexOf(F("\"victron_vraag\"")) >= 0) {
        if (_ws_niveau[num] < _scherm_min_niveau(SCREEN_VICTRON)) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String r = _victron_json(); _tx(num, r); return;
    }
    if (t.indexOf(F("\"meteo_scherm\"")) >= 0) {   // weer is voor iedereen zichtbaar (ook op /info/publiek-niveau)
        String r = _meteo_scherm_json();
        _tx(num, r);
        return;
    }
    if (t.indexOf(F("\"info_scherm\"")) >= 0) {   // openbaar: de inhoud hangt zelf af van het niveau
        String r = _info_scherm_json(_ws_niveau[num]);
        _tx(num, r);
        return;
    }
    if (t.indexOf(F("\"ping\"")) >= 0) {
        String pong = F("{\"t\":\"pong\"}");
        _tx(num, pong);
        return;
    }

    // Alles hieronder wijzigt iets fysieks aan boord — vereist minimaal een
    // geldige gastcode. Losse IO-kanalen blijven daarbovenop eigenaar-only
    // (zie de aparte check in "io_toggle" hieronder) — een gastcode geeft
    // bewust alleen toegang tot de HUIS/BOOT-achtige commando's.
    if (_ws_niveau[num] < NIVEAU_GAST) {
        String r = F("{\"t\":\"auth_vereist\"}");
        _tx(num, r);
        return;
    }

    if (t.indexOf(F("\"set_scherm\"")) >= 0) {
        int idx = t.indexOf(F("\"s\":"));
        int sc = (idx >= 0) ? (int)t.substring(idx + 4).toInt() : -1;
        if (!_scherm_toegestaan(sc)) return;
        if (_ws_niveau[num] < _scherm_min_niveau(sc)) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        cfg_sectie_reset();   // CONFIG opent (of later: heropent) altijd bij de categorieën, net als in de webapp
        if (sc == actief_scherm) scherm_bouwen = true;
        hw_scherm_ga(sc);
        _ws_prev_scherm = -1;   // loop meldt de wijziging aan alle clients

    } else if (t.indexOf(F("\"set_cfg\"")) >= 0) {   // CONFIG-onderdeel openen (synchroon met de webapp)
        if (_ws_niveau[num] < _scherm_min_niveau(SCREEN_CONFIG)) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        int idx = t.indexOf(F("\"c\":"));
        cfg_sectie_zet(idx >= 0 ? (int)t.substring(idx + 4).toInt() : 0);
        _ws_prev_scherm = -1;

    } else if (t.indexOf(F("\"ota_start\"")) >= 0) {   // firmware-update starten vanuit de webapp
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        ota_web_start();
        String r = F("{\"t\":\"ota_web\",\"r\":\"gestart\"}"); _tx(num, r);

    } else if (t.indexOf(F("\"set_meteo\"")) >= 0) {   // METEO-tabblad (synchroon met de webapp)
        if (_ws_niveau[num] < _scherm_min_niveau(SCREEN_METEO)) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        int idx = t.indexOf(F("\"m\":")), di = t.indexOf(F("\"d\":")), oi = t.indexOf(F("\"o\":"));
        if (idx >= 0) meteo_web_tab((int)t.substring(idx + 4).toInt(),
                                    di >= 0 ? (int)t.substring(di + 4).toInt() : -2,
                                    oi >= 0 ? (int)t.substring(oi + 4).toInt() : -1);

    } else if (t.indexOf(F("\"set_vic\"")) >= 0) {     // VICTRON-tabblad (synchroon met de webapp)
        if (_ws_niveau[num] < _scherm_min_niveau(SCREEN_VICTRON)) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        int idx = t.indexOf(F("\"v\":"));
        int v = (idx >= 0) ? (int)t.substring(idx + 4).toInt() : 0;
        if ((v == VICTRON_TAB_DATA || v == VICTRON_TAB_CONFIG) && v != victron_tab) {
            victron_tab = v;
            if (actief_scherm == SCREEN_VICTRON) scherm_bouwen = true;
        }

    } else if (t.indexOf(F("\"io_toggle\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        int idx = t.indexOf(F("\"i\":"));
        if (idx >= 0) net_io_kanaal_toggle(t.substring(idx + 4).toInt());

    } else if (t.indexOf(F("\"paneel_toggle\"")) >= 0) {
        int idx = t.indexOf(F("\"i\":"));
        if (idx >= 0) {
            int i = t.substring(idx + 4).toInt();
            if (i >= 0 && i < paneel_zichtbaar_aantal()) {   // i = plaats in de getoonde lijst
                const char* naam = paneel_zichtbaar_naam(i);
                if (_ws_niveau[num] >= io_min_niveau_voor_naam(naam)) net_io_apparaat_toggle(naam);
                else { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); }
            }
        }

    } else if (t.indexOf(F("\"kamer_toggle\"")) >= 0) {   // {"t":"kamer_toggle","c":1,"i":0}: apparaat van een kamerpaneel
        int c = (int)_getal_uit(t, "c"), i = (int)_getal_uit(t, "i");
        if (!kamer_web_toggle(c, i, _ws_niveau[num])) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); }

    } else if (t.indexOf(F("\"kamer_modus\"")) >= 0) {   // BKOS-weergave: wisselknop KAMER | HUIS op het HAVEN-scherm
        kamer_modus_zet(_getal_uit(t, "k") == 1);
        scherm_bouwen = true;

    } else if (t.indexOf(F("\"slot_wissel\"")) >= 0) {   // BKOS-weergave: slottegel (k=1: sloten van de kamer), alleen eigenaar
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); }
        else {
            slot_zones_zet_eigenaar(_getal_uit(t, "k") == 1 ? kamer_slot_zones(-1) : SLOT_ZONES_ALLE, -1, "eigenaar (webapp)");
            scherm_bouwen = true;
        }

    } else if (t.indexOf(F("\"huispaneel_toggle\"")) >= 0) {
        int idx = t.indexOf(F("\"i\":"));
        if (idx >= 0) {
            int i = t.substring(idx + 4).toInt();
            if (i >= 0 && i < huispaneel_zichtbaar_aantal()) {
                const char* naam = huispaneel_zichtbaar_naam(i);
                if (_ws_niveau[num] >= io_min_niveau_voor_naam(naam)) net_io_apparaat_toggle(naam);
                else { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); }
            }
        }

    } else if (t.indexOf(F("\"set_modus\"")) >= 0) {
        int idx = t.indexOf(F("\"m\":"));
        if (idx >= 0) {
            byte nieuw = (byte)t.substring(idx + 4).toInt();
            if (nieuw == vaar_modus) licht_cfg_idx++;    // tweede tik: alternatieve configuratie (io_verlichting_update wikkelt rond)
            else licht_cfg_idx = 0;
            vaar_modus = nieuw;
            io_verlichting_update();
            net_app_staat_sturen();
        }

    } else if (t.indexOf(F("\"set_licht\"")) >= 0) {
        int idx = t.indexOf(F("\"l\":"));
        if (idx >= 0) {
            licht_instelling = t.substring(idx + 4).toInt();
            io_verlichting_update();
            net_app_staat_sturen();
        }

    } else if (t.indexOf(F("\"set_auto\"")) >= 0) {
        // Ronde AUTO-knop op het hoofdscherm (vaarmodus automatisch laten wisselen)
        vaarmodus_auto = t.indexOf(F("\"a\":1")) >= 0;
        state_save();

    } else if (t.indexOf(F("\"interieur_cyclus\"")) >= 0) {
        // Statusbalk op het hoofdscherm: UIT -> WIT -> ROOD -> AUTO -> UIT
        interieur_modus = (interieur_modus + 1) % 4;
        io_lamp_kleur_wis();   // hoofdkleur gekozen: losse groepskleuren weer gelijk
        io_verlichting_update();
        net_app_staat_sturen();
        state_save();

    } else if (t.indexOf(F("\"lamp_toggle\"")) >= 0) {
        int idx = t.indexOf(F("\"nr\":"));
        if (idx >= 0) {
            int nr = t.substring(idx + 5).toInt();
            if (_ws_niveau[num] >= io_min_niveau_voor_lamp(nr)) {
                char naam[16]; snprintf(naam, sizeof(naam), "**IL_%d", nr);
                net_io_apparaat_toggle(naam);
            } else {
                String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r);
            }
        }

    } else if (t.indexOf(F("\"lamp_kleur\"")) >= 0) {
        // Lang indrukken op een lampgroep in de webapp: kleur voor alleen die groep (en die groep aan)
        int idx = t.indexOf(F("\"nr\":"));
        if (idx >= 0) {
            int nr = t.substring(idx + 5).toInt();
            if (nr >= 1 && nr <= LAMP_MAX && _ws_niveau[num] >= io_min_niveau_voor_lamp(nr)) {
                io_lamp_kleur_zet(nr, t.indexOf(F("\"rood\":1")) >= 0);
                if (!lamp_aan[nr]) { char naam[16]; snprintf(naam, sizeof(naam), "**IL_%d", nr); net_io_apparaat_toggle(naam); }
                io_verlichting_update();
                net_app_staat_sturen();
                scherm_bouwen = true;
            } else {
                String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r);
            }
        }

    } else if (t.indexOf(F("\"lamp_alles\"")) >= 0) {
        // Lampen die een hoger niveau vereisen dan de aanroeper heeft, slaan
        // we bewust stilzwijgend over i.p.v. de hele actie af te wijzen — een
        // gast die ALLES AAN drukt mag gewoon alles krijgen waar die recht op
        // heeft, zonder dat één verheven lamp de rest blokkeert.
        bool aan = t.indexOf(F("\"aan\":1")) >= 0;
        for (int i = 0; i < _ws_lamp_cnt; i++) {
            int nr = _ws_lamp_nrs[i];
            if (_ws_niveau[num] < io_min_niveau_voor_lamp(nr)) continue;
            if (io_lamp_effectief_aan(nr) != aan) {
                char naam[16]; snprintf(naam, sizeof(naam), "**IL_%d", nr);
                net_io_apparaat_toggle(naam);
            }
        }
        // Basisverlichting (de ongenummerde hoofdlamp) meenemen — voorheen
        // bleef die als enige buiten ALLES AAN/UIT, wat "ALLES" niet klopte.
        if (io_hoofdverlichting_aanwezig() && io_hoofdverlichting_aan() != aan) {
            io_hoofdverlichting_toggle();
            io_verlichting_update();
            net_app_staat_sturen();
        }

    } else if (t.indexOf(F("\"interieur_kleur\"")) >= 0) {
        bool rood = t.indexOf(F("\"rood\":1")) >= 0;
        interieur_kleur_overrulen(rood);
        io_verlichting_update();
        net_app_staat_sturen();

    } else if (t.indexOf(F("\"interieur_toggle\"")) >= 0) {
        io_hoofdverlichting_toggle();
        io_verlichting_update();
        net_app_staat_sturen();

    // ─── INSTELLINGEN-tab (webapp) — allemaal eigenaar-only: een gastcode
    // komt hier nooit voorbij de niveau-check hierboven (NIVEAU_GAST),
    // dus deze extra check is strikt genomen dubbel op, maar maakt elke case
    // hier zelfstandig leesbaar/veilig ook als de volgorde ooit verandert.
    } else if (t.indexOf(F("\"instellingen_get\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s = _instellingen_json(); _tx(num, s);

    } else if (t.indexOf(F("\"instellingen_set\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        for (int i = 0; i < INFO_BOOT_VELDEN; i++) {
            char sleutel[6]; snprintf(sleutel, sizeof(sleutel), "b%d", i);
            if (_veld_aanwezig(t, sleutel)) info_boot_veld_zet(i, _veld_uit(t, sleutel).c_str());
        }
        for (int i = 0; i < INFO_EIG_VELDEN; i++) {
            char sleutel[6]; snprintf(sleutel, sizeof(sleutel), "e%d", i);
            if (_veld_aanwezig(t, sleutel)) info_eig_veld_zet(i, _veld_uit(t, sleutel).c_str());
        }
        if (_veld_aanwezig(t, "zeilnr")) {
            String zn = _veld_uit(t, "zeilnr");
            strncpy(zeilnummer, zn.c_str(), ZEILNR_LEN - 1); zeilnummer[ZEILNR_LEN - 1] = '\0';
        }
        if (_veld_aanwezig(t, "naam")) {
            String nm = _veld_uit(t, "naam");
            strncpy(net_eigen_naam, nm.c_str(), NET_NAAM_LEN - 1); net_eigen_naam[NET_NAAM_LEN - 1] = '\0';
        }
        info_opslaan();
        state_save();
        String s = _instellingen_json(); _tx(num, s);

    } else if (t.indexOf(F("\"pin_wijzig\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        String oud = _veld_uit(t, "oud");
        String nieuw = _veld_uit(t, "nieuw");
        // 0.2.261231.1: hoofdpincode als hash; nieuw moet 4 cijfers zijn en mag geen gastcode zijn
        bool ok = pin_eigenaar_ok(oud.c_str()) && pin_vorm4(nieuw.c_str()) && !gast_code_bestaat(nieuw.c_str());
        if (ok) ok = pin_eigenaar_zet(nieuw.c_str());
        String r = String(F("{\"t\":\"pin_wijzig_res\",\"ok\":")) + (ok ? "true" : "false") + "}";
        _tx(num, r);

    } else if (t.indexOf(F("\"gast_get\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s = _gast_json(); _tx(num, s);

    } else if (t.indexOf(F("\"gast_toevoegen\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        String naam = _veld_uit(t, "naam");
        String gewenste_code = _veld_uit(t, "code");  // "" = automatisch genereren
        long dagen = _getal_uit(t, "dagen");   // 0 = onbeperkt
        long niveau = _getal_uit(t, "niveau"); // NIVEAU_GAST/LOGE/DELER
        if (niveau < NIVEAU_GAST || niveau > NIVEAU_DELER) niveau = NIVEAU_GAST;
        if (gewenste_code.length() && !gast_code_beschikbaar(gewenste_code.c_str(), -1)) {
            String r = F("{\"t\":\"gast_nieuw\",\"ok\":false,\"reden\":\"bezet\"}");
            _tx(num, r);
        } else if (dagen > 0 && !ntp_synced()) {
            String r = F("{\"t\":\"gast_nieuw\",\"ok\":false,\"reden\":\"tijd\"}");
            _tx(num, r);
        } else {
            uint32_t verloopt = (dagen > 0) ? (uint32_t)time(nullptr) + (uint32_t)dagen * 86400UL : 0;
            char code[GAST_CODE_LEN];
            bool ok = gast_toevoegen(verloopt, naam.c_str(), (uint8_t)niveau,
                                     gewenste_code.length() ? gewenste_code.c_str() : nullptr,
                                     code, sizeof(code));
            String r = ok ? (String(F("{\"t\":\"gast_nieuw\",\"ok\":true,\"code\":\"")) + code + "\"}")
                          : String(F("{\"t\":\"gast_nieuw\",\"ok\":false,\"reden\":\"vol\"}"));
            _tx(num, r);
            if (ok) { String lijst = _gast_json(); _tx(num, lijst); }
        }

    } else if (t.indexOf(F("\"gast_bewerken\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        long idx = _getal_uit(t, "idx");
        String naam = _veld_uit(t, "naam");
        String nieuwe_code = _veld_uit(t, "code");  // "" = code ongewijzigd laten
        long dagen = _getal_uit(t, "dagen");
        long niveau = _getal_uit(t, "niveau");
        if (niveau < NIVEAU_GAST || niveau > NIVEAU_DELER) niveau = NIVEAU_GAST;
        if (nieuwe_code.length() && !gast_code_beschikbaar(nieuwe_code.c_str(), (int)idx)) {
            String r = F("{\"t\":\"gast_bewerkt\",\"ok\":false,\"reden\":\"bezet\"}");
            _tx(num, r);
        } else if (dagen > 0 && !ntp_synced()) {
            String r = F("{\"t\":\"gast_bewerkt\",\"ok\":false,\"reden\":\"tijd\"}");
            _tx(num, r);
        } else {
            uint32_t verloopt = (dagen > 0) ? (uint32_t)time(nullptr) + (uint32_t)dagen * 86400UL : 0;
            bool ok = (idx >= 0) && gast_bewerken((int)idx, naam.c_str(), verloopt, (uint8_t)niveau,
                                                  nieuwe_code.length() ? nieuwe_code.c_str() : nullptr);
            String r = String(F("{\"t\":\"gast_bewerkt\",\"ok\":")) + (ok ? "true" : "false") + "}";
            _tx(num, r);
            if (ok) { String lijst = _gast_json(); _tx(num, lijst); }
        }

    } else if (t.indexOf(F("\"gast_verwijderen\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        long idx = _getal_uit(t, "idx");
        if (idx >= 0) gast_verwijderen((int)idx);
        String lijst = _gast_json(); _tx(num, lijst);

    } else if (t.indexOf(F("\"weergave_get\"")) >= 0) {
        String r = inst_json(); _tx(num, r);

    } else if (t.indexOf(F("\"weergave_set\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        inst_uit_json(t);   // wijziging gaat via bkos_client_loop naar alle webapps en via ESP-NOW naar de andere boordcomputers
        String r = inst_json(); _tx(num, r);

    } else if (t.indexOf(F("\"tocht_get\"")) >= 0) {   // 0.2.261209.3: havens/tochten/netwerkgebeurtenissen (logboek BKOS Online)
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s; tocht_json(s); _tx(num, s);

    } else if (t.indexOf(F("\"autolog_get\"")) >= 0) {   // 0.2.261230.1: WiFi-sessies + posities (logboek)
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s; autolog_json(s); _tx(num, s);

    } else if (t.indexOf(F("\"lb_pos\"")) >= 0) {   // {"t":"lb_pos","la":5212345,"lo":412345,"n":12}: graden x 1e5, n = meter
        // Alleen van de eigenaar via Bluetooth: dan is de telefoon echt bij de boot. Via internet kan hij overal zijn.
        if (_ws_niveau[num] < NIVEAU_EIGENAAR || num != BKOS_BLE_NUM) return;
        if (t.indexOf(F("\"la\":")) < 0 || t.indexOf(F("\"lo\":")) < 0) return;
        long n = _getal_uit(t, "n");
        autolog_positie(_getal_uit(t, "la") / 1e5f, _getal_uit(t, "lo") / 1e5f, n > 0 ? (uint32_t)n : 0, AL_BRON_TELEFOON);

    } else if (t.indexOf(F("\"tocht_prive\"")) >= 0) {   // {"t":"tocht_prive","ssid":"..."}: privé-hotspot aan/uit
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String ss = _veld_uit(t, "ssid");
        if (ss.length()) tocht_prive_wissel(ss.c_str());
        String s; tocht_json(s); _tx(num, s);

    } else if (t.indexOf(F("\"melding_get\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s = _melding_json(); _tx(num, s);

    } else if (t.indexOf(F("\"melding_set\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        melding_aan         = (_getal_uit(t, "aan") == 1);
        melding_bij_opstart = (_getal_uit(t, "bijOpstart") == 1);
        long hb  = _getal_uit(t, "hartslag");    if (hb  >= 0 && hb  <= 2)  melding_hartslag     = (uint8_t)hb;
        long hbu = _getal_uit(t, "hartslagUur"); if (hbu >= 0 && hbu <= 23) melding_hartslag_uur = (uint8_t)hbu;
        long hbd = _getal_uit(t, "hartslagDag"); if (hbd >= 0 && hbd <= 6)  melding_hartslag_dag = (uint8_t)hbd;
        strncpy(melding_eigenaar_signal_key, _veld_uit(t, "eigSignalKey").c_str(), MELDING_KEY_LEN - 1);
        melding_eigenaar_signal_key[MELDING_KEY_LEN - 1] = '\0';
        strncpy(melding_eigenaar_whatsapp_key, _veld_uit(t, "eigWhatsappKey").c_str(), MELDING_KEY_LEN - 1);
        melding_eigenaar_whatsapp_key[MELDING_KEY_LEN - 1] = '\0';
        strncpy(melding_eigenaar_signal_tel, _veld_uit(t, "eigSignalTel").c_str(), MELDING_TEL2_LEN - 1);
        melding_eigenaar_signal_tel[MELDING_TEL2_LEN - 1] = '\0';
        strncpy(melding_eigenaar_whatsapp_tel, _veld_uit(t, "eigWhatsappTel").c_str(), MELDING_TEL2_LEN - 1);
        melding_eigenaar_whatsapp_tel[MELDING_TEL2_LEN - 1] = '\0';
        for (int i = 0; i < MELDING_MAX_EXTRA; i++) {
            char k[8];
            MeldingOntvanger& m = melding_extra[i];
            snprintf(k, sizeof(k), "e%dnaam", i); strncpy(m.naam, _veld_uit(t, k).c_str(), MELDING_NAAM_LEN - 1); m.naam[MELDING_NAAM_LEN - 1] = '\0';
            snprintf(k, sizeof(k), "e%dtel", i);  strncpy(m.tel, _veld_uit(t, k).c_str(), MELDING_TEL_LEN - 1);   m.tel[MELDING_TEL_LEN - 1] = '\0';
            snprintf(k, sizeof(k), "e%dsk", i);   strncpy(m.signal_key, _veld_uit(t, k).c_str(), MELDING_KEY_LEN - 1);   m.signal_key[MELDING_KEY_LEN - 1] = '\0';
            snprintf(k, sizeof(k), "e%dwk", i);   strncpy(m.whatsapp_key, _veld_uit(t, k).c_str(), MELDING_KEY_LEN - 1); m.whatsapp_key[MELDING_KEY_LEN - 1] = '\0';
            snprintf(k, sizeof(k), "e%dst", i);   strncpy(m.signal_tel, _veld_uit(t, k).c_str(), MELDING_TEL2_LEN - 1);   m.signal_tel[MELDING_TEL2_LEN - 1] = '\0';
            snprintf(k, sizeof(k), "e%dwt", i);   strncpy(m.whatsapp_tel, _veld_uit(t, k).c_str(), MELDING_TEL2_LEN - 1); m.whatsapp_tel[MELDING_TEL2_LEN - 1] = '\0';
            for (int c = 0; c < MELDING_CAT_N; c++) {
                snprintf(k, sizeof(k), "e%dc%d", i, c);
                m.cat[c] = (_getal_uit(t, k) == 1);
            }
        }
        melding_opslaan();
        String s = _melding_json(); _tx(num, s);

    } else if (t.indexOf(F("\"melding_test\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        melding_test();
        String r = F("{\"t\":\"melding_test_res\"}");
        _tx(num, r);

    } else if (t.indexOf(F("\"blok_get\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s; pin_bewaking_lijst_json(s); _tx(num, s);

    } else if (t.indexOf(F("\"blok_wis\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        if (t.indexOf(F("\"alles\"")) >= 0) pin_bewaking_wis_alles();
        else pin_bewaking_wis((int)_getal_uit(t, "i"));
        String s; pin_bewaking_lijst_json(s); _tx(num, s);

    } else if (t.indexOf(F("\"berichtlimiet_get\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) { String r = F("{\"t\":\"geen_recht\"}"); _tx(num, r); return; }
        String s = _berichtlimiet_json(); _tx(num, s);

    } else if (t.indexOf(F("\"berichtlimiet_set\"")) >= 0) {
        if (_ws_niveau[num] < NIVEAU_EIGENAAR) return;
        long li = _getal_uit(t, "ingelogd"); if (li >= 0 && li <= 65535) bericht_limiet_ingelogd   = (uint16_t)li;
        long lg = _getal_uit(t, "gast");     if (lg >= 0 && lg <= 65535) bericht_limiet_gast       = (uint16_t)lg;
        long lr = _getal_uit(t, "resetUren"); if (lr >= 0 && lr <= 65535) bericht_limiet_reset_uren = (uint16_t)lr;
        mac_record_limiet_opslaan();
        String s = _berichtlimiet_json(); _tx(num, s);
    }

    // Iets geschakeld vanuit de webapp (vaarmodus, licht, knop, lamp, interieur, auto): het scherm
    // van de boordcomputer moet dat ook laten zien. Nu meteen hertekenen, en over 600 ms nog eens
    // (dan is de IO-terugkoppeling binnen). Wekt het display niet — een zwart scherm tekent stil mee.
    if (t.indexOf(F("_toggle\"")) >= 0 || t.indexOf(F("\"set_modus\"")) >= 0 || t.indexOf(F("\"set_licht\"")) >= 0 ||
        t.indexOf(F("\"set_auto\"")) >= 0 || t.indexOf(F("\"lamp_")) >= 0 || t.indexOf(F("\"interieur_")) >= 0) {
        scherm_bouwen = true;
        _herteken_na_ms = millis() + 600;
    }
}

// ─── mDNS: bkos.local + <scheepsnaam>.local (0.2.261129.2) ────────────────────────────────────
// Elke boordcomputer heeft een eigen, unieke hostnaam (bkos-<laatste 4 hex van het MAC>) en
// adverteert _bkos._tcp met TXT: comp, boot, bid (genormaliseerde scheepsnaam), modus, id (MAC).
// Alle computers (ook slaves) zoeken elke 30 s naar elkaar en passen DEZELFDE regel toe, zonder
// onderling berichten uit te wisselen:
//   rang = master/standalone vóór slave, daarna laagste id.
//   - de beste computer van het hele netwerk publiceert "bkos.local" (extra, gedelegeerde hostnaam
//     naar zijn eigen IP) en toont daar de keuze uit alle computers;
//   - per scheepsnaam publiceert de beste computer van die boot "<scheepsnaam>.local" (kleine
//     letters, alleen a-z/0-9) en toont daar de keuze uit de computers van die boot.
// Opnemen van een naam pas als deze computer twee scans op rij de beste is (behalve bij de eerste
// scan na het starten), loslaten meteen als er een betere te zien is: zo vechten twee computers die
// elkaar één scan missen niet om de naam.
#define BOTEN_MAX 12
struct BkosComp { char boot[28]; char comp[NET_NAAM_LEN]; char bid[32]; char id[13]; uint8_t modus; uint32_t ip; };
static BkosComp _boten[BOTEN_MAX];
static BkosComp _mdns_scan[BOTEN_MAX];   // werklijst van de boten-taak (geen struct in een functiesignatuur: Arduino-prototypes)
static int _mdns_scan_n = 0;
static volatile int _boten_n = 0;
static volatile bool _boten_bezig = false;
static unsigned long _boten_ms = 0;
static int _mdns_modus = -1;
static uint32_t _mdns_ip = 0;   // STA-IP waarmee mDNS is gestart
static char _mdns_host[48] = "";
static char _mdns_comp[NET_NAAM_LEN] = "";   // computernaam waarmee mDNS is gestart
static char _mdns_bid[32] = "";    // scheepsnaam (genormaliseerd) waarmee mDNS is gestart
static char _eigen_id[13] = "";
static char _claim_bid[32] = "";    // scheepsnaam waarvoor nu <bid>.local gepubliceerd is ("" = geen)
static bool _claim_bkos = false;
static bool _beste_bkos_vorig = false, _beste_boot_vorig = false;
static int  _scans_sinds_start = 0;
static int  _niet_beste_bkos = 0, _niet_beste_boot = 0;   // opeenvolgende scans waarin een ander beter is

// 0.2.261130.9: mDNS veilig stoppen. Crashes in de mdns-taak (LoadProhibited, adres 0/3) bij MDNS.end()
// terwijl er nog gedelegeerde namen (bkos/<boot>.local) actief waren of de bootzoektaak nog liep.
// Eerst de zoektaak laten afronden (max 3 s), dan de gedelegeerde namen netjes weghalen, dan pas end().
//
// 0.2.261208.1: dát was nog niet genoeg. mdns_delegate_hostname_remove() zet alleen een opdracht in de
// wachtrij van de mdns-taak; MDNS.end() (mdns_free) gooit daarna METEEN zelf alle gedelegeerde namen weg,
// zonder op die taak te wachten. Draaide de mdns-taak de verwijderopdracht net op dat moment, dan werd
// hetzelfde geheugen twee keer vrijgegeven: crash in de mdns-taak (assert multi_heap_free, head != NULL),
// 2x op 7 dec (coredump: loopTask in mdns_free <- _mdns_stop_veilig, mdns-taak in free_address_list).
// Nu: verwijderen, wachten tot de mdns-taak de namen echt kwijt is (mdns_hostname_exists), en pas dan end().
static void _mdns_stop_veilig() {
    for (int i = 0; i < 30 && _boten_bezig; i++) delay(100);
    char bid_weg[sizeof(_claim_bid)]; strncpy(bid_weg, _claim_bid, sizeof(bid_weg)); bid_weg[sizeof(bid_weg) - 1] = 0;
    bool bkos_weg = _claim_bkos;
    if (_claim_bkos) { mdns_delegate_hostname_remove("bkos"); _claim_bkos = false; }
    if (_claim_bid[0]) { mdns_delegate_hostname_remove(_claim_bid); _claim_bid[0] = 0; }
    // Ook een toevoeg-opdracht van de bootzoektaak die nog in de wachtrij stond eerst laten afhandelen.
    // Eerst even wachten: het opvragen leest de namenlijst zonder slot, dus liefst pas als de taak klaar is.
    delay(100);
    int ms = 0;
    for (; ms < 2000; ms += 20) {
        bool nog = (bkos_weg && mdns_hostname_exists("bkos")) || (bid_weg[0] && mdns_hostname_exists(bid_weg));
        if (!nog) break;
        delay(20);
    }
    if (ms >= 2000) logboek_log("mDNS: gedelegeerde naam na 2 s nog niet weg, toch stoppen");
    delay(50);   // de mdns-taak de opdracht helemaal laten afronden (bye-pakket, vrijgeven)
    MDNS.end();
    _mdns_gestart = false;
}

// Scheepsnaam → mDNS-naam: kleine letters, alleen a-z en 0-9 (geen spaties/leestekens/accenten).
static void _bkos_norm(const char* in, char* uit, size_t n) {
    size_t o = 0;
    for (; in && *in && o + 1 < n; in++) {
        char c = *in;
        if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) uit[o++] = c;
    }
    uit[o] = 0;
    if (!strcmp(uit, "bkos")) uit[0] = 0;   // nooit bkos.local inpikken (bkos-xxxx kan niet: geen '-')
}

static void _eigen_id_maken() {
    if (_eigen_id[0]) return;
    uint64_t mac = ESP.getEfuseMac();
    snprintf(_eigen_id, sizeof(_eigen_id), "%012llx", (unsigned long long)mac);
}

static bool _is_master(int modus) { return modus == NET_MASTER || modus == NET_STANDALONE; }
// true als (ma, ida) beter is dan (mb, idb)
static bool _beter(int ma, const char* ida, int mb, const char* idb) {
    bool a = _is_master(ma), b = _is_master(mb);
    if (a != b) return a;
    return strcmp(ida, idb) < 0;
}

static bool _delegeer(const char* naam) {
    mdns_ip_addr_t a; memset(&a, 0, sizeof(a));
    a.addr.type = ESP_IPADDR_TYPE_V4;
    a.addr.u_addr.ip4.addr = (uint32_t)WiFi.localIP();
    a.next = nullptr;
    return mdns_delegate_hostname_add(naam, &a) == ESP_OK;
}

static void _txt_rol() {
    String r = _claim_bkos ? "bkos" : "";
    if (_claim_bid[0]) { if (r.length()) r += ","; r += _claim_bid; }
    MDNS.addServiceTxt("bkos", "tcp", "rol", r.length() ? r.c_str() : "-");
}

static void _mdns_start() {
    if (_mdns_gestart) _mdns_stop_veilig();
    _claim_bkos = false; _claim_bid[0] = 0; _beste_bkos_vorig = _beste_boot_vorig = false; _scans_sinds_start = 0;
    _niet_beste_bkos = _niet_beste_boot = 0;
    _boten_ms = 0;   // meteen na het (her)starten een scan, zodat de namen snel beschikbaar zijn
    _eigen_id_maken();
    // Eigen naam: <boot>-<plek> (glory-salon.local) zodra beide bekend zijn, anders bkos-<MAC>
    char bid[32]; _bkos_norm(info_boot_naam(), bid, sizeof(bid));
    char plek[NET_NAAM_LEN + 1]; _bkos_norm(net_eigen_naam, plek, sizeof(plek));
    if (bid[0] && plek[0]) snprintf(_mdns_host, sizeof(_mdns_host), "%s-%s", bid, plek);
    else                   snprintf(_mdns_host, sizeof(_mdns_host), "bkos-%s", _eigen_id + 8);
    strncpy(_mdns_comp, net_eigen_naam, sizeof(_mdns_comp) - 1); _mdns_comp[sizeof(_mdns_comp) - 1] = 0;
    if (!MDNS.begin(_mdns_host)) return;
    strncpy(_mdns_bid, bid, sizeof(_mdns_bid) - 1); _mdns_bid[sizeof(_mdns_bid) - 1] = 0;
    MDNS.addService("bkos", "tcp", BKOS_WS_POORT);
    MDNS.addServiceTxt("bkos", "tcp", "comp", net_eigen_naam[0] ? net_eigen_naam : "-");   // nooit leeg: zie _boten_taak
    MDNS.addServiceTxt("bkos", "tcp", "boot", info_boot_naam()[0] ? info_boot_naam() : "-");
    MDNS.addServiceTxt("bkos", "tcp", "bid", bid[0] ? (const char*)bid : "-");
    MDNS.addServiceTxt("bkos", "tcp", "modus", String(net_modus).c_str());
    MDNS.addServiceTxt("bkos", "tcp", "id", (const char*)_eigen_id);
    MDNS.addServiceTxt("bkos", "tcp", "rol", "-");
    MDNS.addService("http", "tcp", 80);   // webapp
    _mdns_gestart = true;
    _mdns_modus = net_modus;
    _mdns_ip = (uint32_t)WiFi.localIP();
}

// Draait in de "boten"-taak (na de scan): bepaalt of deze computer bkos.local / <bid>.local host.
static void _verkiezing() {
    const BkosComp* lijst = _mdns_scan; int n = _mdns_scan_n;
    char bid[32]; _bkos_norm(info_boot_naam(), bid, sizeof(bid));
    bool beste_bkos = true, beste_boot = bid[0] != 0;
    for (int i = 0; i < n; i++) {
        if (_beter(lijst[i].modus, lijst[i].id, net_modus, _eigen_id)) {
            beste_bkos = false;
            if (bid[0] && !strcmp(lijst[i].bid, bid)) beste_boot = false;
        }
    }
    bool eerste = (++_scans_sinds_start == 1);
    bool gewijzigd = false;
    // .9: één gemiste scan (de master even niet gezien) liet de slave de namen pakken en daarna weer
    // loslaten — elk toevoegen/verwijderen is een risicomoment voor de mdns-taak. Loslaten pas na 2 scans.
    _niet_beste_bkos = beste_bkos ? 0 : _niet_beste_bkos + 1;
    _niet_beste_boot = beste_boot ? 0 : _niet_beste_boot + 1;
    if (!beste_bkos && _claim_bkos && _niet_beste_bkos < 2) beste_bkos = true;
    if (!beste_boot && _claim_bid[0] && _niet_beste_boot < 2 && bid[0]) beste_boot = true;

    bool wil_bkos = beste_bkos && (eerste || _beste_bkos_vorig || _claim_bkos);
    if (wil_bkos && !_claim_bkos) { if (_delegeer("bkos")) { _claim_bkos = true; gewijzigd = true; logboek_log("mDNS: host nu bkos.local"); } }
    else if (!beste_bkos && _claim_bkos) { mdns_delegate_hostname_remove("bkos"); _claim_bkos = false; gewijzigd = true; logboek_log("mDNS: bkos.local losgelaten (betere computer gezien)"); }

    bool claim_klopt = _claim_bid[0] && !strcmp(_claim_bid, bid);
    if (_claim_bid[0] && (!beste_boot || !claim_klopt)) {   // losgelaten of scheepsnaam gewijzigd
        mdns_delegate_hostname_remove(_claim_bid); logboek_log("mDNS: %s.local losgelaten", _claim_bid);
        _claim_bid[0] = 0; claim_klopt = false; gewijzigd = true;
    }
    bool wil_boot = beste_boot && (eerste || _beste_boot_vorig || claim_klopt);
    if (wil_boot && !claim_klopt) {
        if (_delegeer(bid)) { strncpy(_claim_bid, bid, sizeof(_claim_bid) - 1); _claim_bid[sizeof(_claim_bid) - 1] = 0; gewijzigd = true; logboek_log("mDNS: host nu %s.local", bid); }
    }
    _beste_bkos_vorig = beste_bkos; _beste_boot_vorig = beste_boot;
    if (gewijzigd) _txt_rol();
}

static void _boten_taak(void*) {
    BkosComp* lijst = _mdns_scan;
    int t = 0;
    int n = MDNS.queryService("bkos", "tcp");
    uint32_t eigen = (uint32_t)WiFi.localIP();
    uint32_t eigen_ap = (uint32_t)WiFi.softAPIP();
    for (int i = 0; i < n && t < BOTEN_MAX; i++) {
        uint32_t a = (uint32_t)MDNS.IP(i);
        String id = MDNS.txt(i, "id");
        if (a == 0 || a == eigen || a == eigen_ap || id == _eigen_id) continue;
        bool dubbel = false; for (int j = 0; j < t; j++) if (lijst[j].ip == a) dubbel = true;
        if (dubbel) continue;
        BkosComp& c = lijst[t];
        memset(&c, 0, sizeof(c));
        String b = MDNS.txt(i, "boot");
        String comp = MDNS.txt(i, "comp");
        if (b == "-") b = "";          // "-" = leeg (lege TXT-waarden worden niet meer verstuurd)
        if (comp == "-") comp = "";
        strncpy(c.boot, b.length() ? b.c_str() : "BKOS", sizeof(c.boot) - 1);
        // 0.2.261129.6: een lege TXT-waarde (computer zonder naam) geeft een String waarvan c_str()
        // NULL is — strncpy las dan adres 0 (crash in "boten", beide computers, 0.2.261129.5).
        if (comp.length()) strncpy(c.comp, comp.c_str(), sizeof(c.comp) - 1);
        String bid = MDNS.txt(i, "bid");
        if (bid == "-") bid = "";
        if (bid.length()) strncpy(c.bid, bid.c_str(), sizeof(c.bid) - 1);
        else if (b.length()) _bkos_norm(b.c_str(), c.bid, sizeof(c.bid));   // oudere firmware zonder "bid"
        // Oudere firmware zonder "id": rangschik achteraan binnen zijn rol (geen MAC bekend) —
        // "~" sorteert na elk hex-cijfer, IP erachter maakt hem uniek.
        if (id.length()) strncpy(c.id, id.c_str(), sizeof(c.id) - 1);
        else snprintf(c.id, sizeof(c.id), "~%08lx", (unsigned long)a);
        c.modus = (uint8_t)MDNS.txt(i, "modus").toInt();
        c.ip = a;
        t++;
    }
    _mdns_scan_n = t;
    _verkiezing();
    for (int i = 0; i < t; i++) _boten[i] = lijst[i];
    _boten_n = t;
    _boten_bezig = false;
    vTaskDelete(nullptr);
}

static void _boten_ververs() {
    if (_boten_bezig || !_mdns_gestart || WiFi.status() != WL_CONNECTED) return;
    if (_boten_ms && millis() - _boten_ms < 30000UL) return;
    _boten_ms = millis();
    _boten_bezig = true;
    if (xTaskCreate(_boten_taak, "boten", 4096, nullptr, 1, nullptr) != pdPASS) _boten_bezig = false;
}

void bkos_diag_tekst(String& uit) {
    uit += "mDNS: "; uit += _mdns_gestart ? "aan" : "UIT";
    uit += ", eigen naam "; uit += _mdns_host; uit += ".local";
    uit += ", host ook: "; uit += _claim_bkos ? "bkos.local " : "";
    if (_claim_bid[0]) { uit += _claim_bid; uit += ".local"; }
    if (!_claim_bkos && !_claim_bid[0]) uit += "(niets, een andere computer gaat voor)";
    IPAddress mi(_mdns_ip); uit += ", gestart op IP "; uit += mi.toString(); uit += "\n";
    int n = 0; for (int i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) if (_ws_klanten[i]) n++;
    uit += "websocket: "; uit += _ws_gestart ? "draait" : "UIT"; uit += ", clients "; uit += n; uit += "\n";
    uit += "andere computers gevonden: "; uit += _boten_n; uit += "\n";
    for (int i = 0; i < _boten_n; i++) {
        IPAddress a(_boten[i].ip);
        uit += "  - "; uit += _boten[i].boot; uit += " / "; uit += _boten[i].comp;
        uit += _is_master(_boten[i].modus) ? " (master) " : " (slave) "; uit += a.toString(); uit += "\n";
    }
}

int bkos_client_klanten() {
    int n = 0; for (int i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) if (_ws_klanten[i]) n++;
    return n;
}

int bkos_boten_aantal() { return WiFi.status() == WL_CONNECTED ? _boten_n : 0; }
void bkos_comp_info(int i, char* boot, size_t boot_len, char* comp, size_t comp_len, char* bid, size_t bid_len,
                    bool* master, char* ip, size_t ip_len) {
    if (i < 0 || i >= _boten_n) { if (boot_len) boot[0] = 0; if (comp_len) comp[0] = 0; if (bid_len) bid[0] = 0; if (ip_len) ip[0] = 0; *master = false; return; }
    const BkosComp& c = _boten[i];
    strncpy(boot, c.boot, boot_len - 1); boot[boot_len - 1] = 0;
    strncpy(comp, c.comp, comp_len - 1); comp[comp_len - 1] = 0;
    strncpy(bid, c.bid, bid_len - 1); bid[bid_len - 1] = 0;
    *master = _is_master(c.modus);
    IPAddress a(c.ip);
    snprintf(ip, ip_len, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
}
void bkos_eigen_bid(char* uit, size_t n) { _bkos_norm(info_boot_naam(), uit, n); }

// ─── Setup: gebruik lambda zodat WStype_t NIET in standalone functie-handtekening staat ──

static void _prev_reset() {
    memset(_ws_prev_output, 255, sizeof(_ws_prev_output));
    memset(_ws_prev_paneel, 255, sizeof(_ws_prev_paneel));
    memset(_ws_prev_huispaneel, 255, sizeof(_ws_prev_huispaneel));
}

// ─── BLE-client (ble_app.cpp roept deze drie aan, vanuit de hoofdlus) ──────────

void bkos_ble_verbonden() {
    _prev_reset();
    _ws_klanten[BKOS_BLE_NUM] = true;
    _ws_niveau[BKOS_BLE_NUM]  = NIVEAU_GEEN;
    String m1 = _io_full_json();    _tx(BKOS_BLE_NUM, m1);
    String m2 = _state_json();      _tx(BKOS_BLE_NUM, m2);
    String m3 = _net_json();        _tx(BKOS_BLE_NUM, m3);
    String m4 = _info_json();       _tx(BKOS_BLE_NUM, m4);
    String m5 = _paneel_json();     _tx(BKOS_BLE_NUM, m5);
    String m6 = _lamp_json();       _tx(BKOS_BLE_NUM, m6);
    String m7 = _huispaneel_json(); _tx(BKOS_BLE_NUM, m7);
    String m8 = _scherm_json();     _tx(BKOS_BLE_NUM, m8);
    String m9 = _ui_json();         _tx(BKOS_BLE_NUM, m9);
    String m10; kamer_json(m10);    _tx(BKOS_BLE_NUM, m10);
}
void bkos_ble_los() {
    _ws_klanten[BKOS_BLE_NUM] = false;
    _ws_niveau[BKOS_BLE_NUM]  = NIVEAU_GEEN;
}
void bkos_ble_rx(const String& json) { _verwerk_cmd(BKOS_BLE_NUM, json); }

// ─── App-klanten via internet (bkos_online.ino, vanuit de hoofdlus) ──────────────
// Het niveau komt van de relay (Google-account gekoppeld aan deze boot), niet van een pincode.
void bkos_online_open(int slot, uint8_t niveau) {
    if (slot < 0 || slot >= ONLINE_KLANTEN) return;
    uint8_t num = BKOS_ONLINE_NUM0 + slot;
    _prev_reset();
    _ws_klanten[num] = true;
    _ws_niveau[num]  = niveau;
    _ws_init_nodig[num] = true;   // beginberichten volgen in _ws_init_sturen()
}
void bkos_online_dicht(int slot) {
    if (slot < 0 || slot >= ONLINE_KLANTEN) return;
    uint8_t num = BKOS_ONLINE_NUM0 + slot;
    _ws_klanten[num] = false; _ws_init_nodig[num] = false; _ws_niveau[num] = NIVEAU_GEEN;
#if SLOT_CODES
    _ws_pin[num][0] = 0;
#endif
}
void bkos_online_rx(int slot, const String& json) {
    if (slot < 0 || slot >= ONLINE_KLANTEN || !_ws_klanten[BKOS_ONLINE_NUM0 + slot]) return;
    _verwerk_cmd(BKOS_ONLINE_NUM0 + slot, json);
}

void bkos_client_setup() {
    if (_ws_gestart) return;
    _prev_reset();
    // .261207.1: alleen de eigen WebSocket-plekken wissen. Dit wiste ook de BLE- en internetklanten (BKOS Brug):
    // de server start pas met de hotspot (±2 min na opstarten, en opnieuw bij elke hotspot-start), dus een app
    // die net via internet was aangemeld verloor zijn Google-niveau → "log in met een pincode", geen bediening.
    for (int i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) { _ws_klanten[i] = false; _ws_init_nodig[i] = false; _ws_niveau[i] = NIVEAU_GEEN; }
    _ws_lamp_scan();
    _ws.begin();
    if (!_ws_handler_klaar) {
        // Lambda vermijdt auto-prototype met WStype_t in de handtekening
        _ws.onEvent([](uint8_t num, WStype_t type, uint8_t* payload, unsigned int length) {
            switch (type) {
                case WStype_CONNECTED: {
                    _ws_klanten[num] = true;
                    _ws_niveau[num]  = NIVEAU_GEEN;
                    // Automatische her-login op MAC-adres (zie mac_record.h) — de
                    // client hoeft geen "auth" te sturen; een eerder onthouden,
                    // nog geldige pincode logt hier meteen in. Zelfde auth_ok-
                    // bericht als een handmatige login, dus geen client-wijziging
                    // nodig (handleMsg()'s "auth_ok"-tak reageert hier al op).
                    uint8_t _auto_mac[6]; int _auto_niveau;
                    uint8_t _auto_id[6]; pin_bewaking_id_voor_ip(_ws.remoteIP(num), _auto_id);
                    if (pin_bewaking_status(_auto_id) == PINSTAT_OK &&   // geblokkeerd/zwart = ook geen auto-login
                        wifi_mac_voor_ip(_ws.remoteIP(num), _auto_mac) &&
                        mac_record_login_probeer(_auto_mac, &_auto_niveau)) {
                        _ws_niveau[num] = _auto_niveau;
                        String ra = F("{\"t\":\"auth_ok\",\"niveau\":"); ra += _auto_niveau; ra += '}';
                        _tx(num, ra);
                    }
                    bkos_spoor("ws:verbonden");
                    _ws_init_nodig[num] = true;   // beginberichten volgen in bkos_client_loop()
                    break;
                }
                case WStype_DISCONNECTED:
                    _ws_klanten[num] = false;
                    _ws_init_nodig[num] = false;
                    _ws_niveau[num]  = NIVEAU_GEEN;
#if SLOT_CODES
                    _ws_pin[num][0] = 0;
#endif
                    break;
                case WStype_TEXT:
                    _verwerk_cmd(num, String((char*)payload));
                    break;
                default: break;
            }
        });
        _ws_handler_klaar = true;
    }
    _ws_gestart = true;
}

void bkos_client_stop() {
    if (!_ws_gestart) return;
    _ws.close();
    if (_mdns_gestart) _mdns_stop_veilig();
    _ws_gestart = false;
}

// Beginberichten voor een net verbonden client, één client per ronde (houdt elke ronde kort)
static void _ws_init_sturen() {
    for (uint8_t num = 0; num < BKOS_KLANT_N; num++) {
        if (!_ws_init_nodig[num]) continue;
        _ws_init_nodig[num] = false;
        if (!_ws_klanten[num]) continue;
        bkos_spoor("ws:init io");     { String m = _io_full_json();    _tx(num, m); }
        bkos_spoor("ws:init state");  { String m = _state_json();      _tx(num, m); }
        bkos_spoor("ws:init net");    { String m = _net_json();        _tx(num, m); }
        bkos_spoor("ws:init info");   { String m = _info_json();       _tx(num, m); }
        bkos_spoor("ws:init paneel"); { String m = _paneel_json();     _tx(num, m); }
        bkos_spoor("ws:init lampen"); { String m = _lamp_json();       _tx(num, m); }
        bkos_spoor("ws:init huis");   { String m = _huispaneel_json(); _tx(num, m); }
        bkos_spoor("ws:init scherm"); { String m = _scherm_json();     _tx(num, m); }
        bkos_spoor("ws:init ui");     { String m = _ui_json();         _tx(num, m); }
        bkos_spoor("ws:init kamers"); { String m; kamer_json(m);       _tx(num, m); }
        if (num >= BKOS_ONLINE_NUM0 && _ws_niveau[num] > NIVEAU_GEEN) {   // internet: niveau komt van het Google-account
            String m = F("{\"t\":\"auth_ok\",\"niveau\":"); m += _ws_niveau[num]; m += '}'; _tx(num, m);
        }
        bkos_spoor("ws:init klaar");
        return;
    }
}

void bkos_client_loop() {
    ble_app_loop();
    online_verwerk();
    if (!_ws_gestart) _ws_init_sturen();   // internetklanten krijgen hun beginberichten ook zonder lokale server
    if (_ws_gestart) {
        _ws.loop();
        _ws_init_sturen();
        {   // WEERGAVE & ENERGIE gewijzigd (op het scherm, door de master of een andere webapp): alle webapps bijwerken
            static InstSet w_laatst; static bool w_geldig = false; static unsigned long w_ms = 0;
            if (millis() - w_ms >= 500UL) {
                w_ms = millis();
                InstSet h; inst_huidig(h);
                if (!w_geldig || memcmp(&h, &w_laatst, sizeof(h)) != 0) {
                    bool eerste = !w_geldig;
                    w_laatst = h; w_geldig = true;
                    if (!eerste) { String m = inst_json(); _bc(m); }
                }
            }
        }
        if (_herteken_na_ms && (long)(millis() - _herteken_na_ms) >= 0) { _herteken_na_ms = 0; scherm_bouwen = true; }
        // Opnieuw starten zodra het IP-adres verandert: mDNS dat al draaide vóór de WiFi-verbinding
        // (opstart) of tijdens een herverbinding blijft anders op het netwerk onzichtbaar.
        // Hoogstens eens per 3 s en nooit terwijl de bootzoektaak mDNS gebruikt (anders wordt mDNS
        // onder die taak vandaan weggehaald), en een mislukte start wordt niet in elke ronde herhaald.
        static unsigned long mdns_poging_ms = 0;
        char bid_nu[32]; _bkos_norm(info_boot_naam(), bid_nu, sizeof(bid_nu));   // scheepsnaam gewijzigd -> TXT + <naam>.local opnieuw
        bool mdns_nodig = !_mdns_gestart || _mdns_modus != net_modus || strcmp(bid_nu, _mdns_bid) != 0 ||
                          strcmp(net_eigen_naam, _mdns_comp) != 0 ||
                          (WiFi.status() == WL_CONNECTED && _mdns_ip != (uint32_t)WiFi.localIP());
        if (mdns_nodig && !_boten_bezig && millis() - mdns_poging_ms > 3000UL) {
            mdns_poging_ms = millis();
            _mdns_start();
        }
        _boten_ververs();
    }
    if (!_ws_gestart && !ble_app_verbonden() && !_online_klanten()) return;

    {   // 0.2.261209.3: nieuwe tocht vastgelegd → verbonden eigenaar-apps (lokaal, BLE, internet) krijgen hem meteen
        static uint32_t vorig_id = 0xFFFFFFFFu;
        uint32_t id = tocht_laatste_id();
        if (vorig_id == 0xFFFFFFFFu) vorig_id = id;
        else if (id != vorig_id) {
            vorig_id = id;
            String m; tocht_laatste_json(m);
            for (uint8_t i = 0; i < BKOS_KLANT_N; i++)
                if (_ws_klanten[i] && _ws_niveau[i] >= NIVEAU_EIGENAAR && (i >= BKOS_BLE_NUM || _ws.clientIsConnected(i))) _tx(i, m);
        }
    }
    {   // ONLINE TOEGANG: nieuwe koppelcode of andere status → eigenaren in de webapp
        static String vorig;
        static unsigned long o_ms = 0;
        if (millis() - o_ms >= 1000UL) {
            o_ms = millis();
            String nu = String(online_aan ? 1 : 0) + online_status() + online_koppelcode();
            if (nu != vorig) { vorig = nu; _online_naar_eigenaren(); }
        }
    }

    int n = io_totaal();
    for (int i = 0; i < n && i < MAX_IO_KANALEN; i++) {
        bool in_nu = io_kanaal_input_effectief(i);
        if (io_output[i] != _ws_prev_output[i] || in_nu != _ws_prev_input[i]) {
            String d = F("{\"t\":\"io_delta\",\"ch\":");
            d += i; d += F(",\"o\":"); d += io_output[i];
            d += F(",\"i\":"); d += (in_nu ? 1 : 0); d += '}';
            _bc(d);
            _ws_prev_output[i] = io_output[i];
            _ws_prev_input[i] = in_nu;
        }
    }

    {   // downloadvoortgang van een firmware-update (ook als die op het toestel zelf gestart is)
        static int vorig_pct = -1;
        int p = ota_web_pct;
        if (p != vorig_pct) {
            vorig_pct = p;
            if (p >= 0) { String o = F("{\"t\":\"ota_st\",\"p\":"); o += p; o += '}'; _bc(o); }
        }
    }
    {   // STROOM-weergave die de GUI-taak klaarzette (na een webapp-actie of een tik op het toestel)
        String sj;
        if (meteo_web_stroom_json(sj)) _bc(sj);
    }
    int cfg_nu = _scherm_sub();
    if (actief_scherm != _ws_prev_scherm || cfg_nu != _ws_prev_cfg) {
        String sc = _scherm_json(); _bc(sc);
        _ws_prev_scherm = actief_scherm; _ws_prev_cfg = cfg_nu;
    }

    {   // BKOS-weergave: hooguit 1x/s, alleen als er een client is, en alleen sturen als er iets veranderd is
        static unsigned long ui_ms = 0;
        bool klant = ble_app_verbonden() || _online_klanten();
        for (int i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX && !klant; i++) if (_ws_klanten[i]) klant = true;
        if (!klant) _ui_prev = String();   // geheugen vrijgeven; een nieuwe client krijgt het bij het verbinden
        else if (millis() - ui_ms > 1000UL) {
            ui_ms = millis();
            bkos_spoor("ws:ui");
            String u = _ui_json();
            if (u != _ui_prev) { bkos_spoor("ws:ui stuur"); _bc(u); _ui_prev = u; }
            static uint32_t km_som = 0;   // kamerpanelen: alleen bij een wijziging (stand, indeling, zones)
            String k; kamer_json(k);
            uint32_t h = 5381; for (unsigned i = 0; i < k.length(); i++) h = h * 33 + (uint8_t)k[i];
            if (h != km_som) { km_som = h; _bc(k); }
        }
    }

    if (vaar_modus != _ws_prev_modus || licht_instelling != _ws_prev_licht) {
        String st = _state_json(); _bc(st);
        _ws_prev_modus = vaar_modus;
        _ws_prev_licht = licht_instelling;
    }

    {
        static int pn_vorig = -1;
        int pn = paneel_zichtbaar_aantal();
        bool gewijzigd = (pn != pn_vorig);   // knop erbij/eraf (bv. koppeling weg): lijst opnieuw sturen
        pn_vorig = pn;
        for (int i = 0; i < pn && i < PANEEL_KNOP_MAX; i++) {
            byte st = io_apparaat_staat3(paneel_zichtbaar_naam(i));
            if (st != _ws_prev_paneel[i]) { _ws_prev_paneel[i] = st; gewijzigd = true; }
        }
        if (gewijzigd) { String p = _paneel_json(); _bc(p); }
    }

    {
        static int hn_vorig = -1;
        int hn = huispaneel_zichtbaar_aantal();
        bool gewijzigd = (hn != hn_vorig);
        hn_vorig = hn;
        for (int i = 0; i < hn && i < HUISPANEEL_KNOP_MAX; i++) {
            byte st = io_apparaat_staat3(huispaneel_zichtbaar_naam(i));
            if (st != _ws_prev_huispaneel[i]) { _ws_prev_huispaneel[i] = st; gewijzigd = true; }
        }
        if (gewijzigd) { String hp = _huispaneel_json(); _bc(hp); }
    }

    {
        // Herscan elke 5s (net als de LAMPEN/HAVEN-schermen zelf, die ook geen
        // losse "opnieuw scannen"-trigger hebben) zodat een net aangemaakt
        // **IL_wit<N>-kanaal vanzelf in de Huis-tab verschijnt.
        unsigned long nu = millis();
        if (nu - _ws_lamp_scan_ms >= 5000) { _ws_lamp_scan_ms = nu; _ws_lamp_scan(); }

        bool hoofd_aan = io_hoofdverlichting_aan();
        int  kleur     = interieur_kleur_rood ? 1 : 0;
        int  overrule  = interieur_overrule_kleur();
        bool gewijzigd = (hoofd_aan != _ws_prev_hoofd_aan) || (kleur != _ws_prev_kleur) ||
                         (overrule != _ws_prev_overrule) || (_ws_lamp_kleur_som() != _ws_prev_lamp_kleur);
        for (int i = 0; i < _ws_lamp_cnt && !gewijzigd; i++)
            if (io_lamp_effectief_aan(_ws_lamp_nrs[i]) != _ws_prev_lamp_aan[i]) gewijzigd = true;
        if (gewijzigd) {
            _ws_prev_hoofd_aan = hoofd_aan;
            _ws_prev_kleur     = kleur;
            _ws_prev_overrule  = overrule;
            _ws_prev_lamp_kleur = _ws_lamp_kleur_som();
            for (int i = 0; i < _ws_lamp_cnt; i++) _ws_prev_lamp_aan[i] = io_lamp_effectief_aan(_ws_lamp_nrs[i]);
            String l = _lamp_json(); _bc(l);
        }
    }
}

void bkos_client_io_full_sturen() { String s = _io_full_json(); _bc(s); }
void bkos_client_io_delta(int k) {
    String d = F("{\"t\":\"io_delta\",\"ch\":"); d += k;
    d += F(",\"o\":"); d += io_output[k];
    d += F(",\"i\":"); d += (io_kanaal_input_effectief(k) ? 1 : 0); d += '}';
    _bc(d);
}
void bkos_client_state_sturen() { String s = _state_json(); _bc(s); }
void bkos_client_net_sturen()   { String s = _net_json();   _bc(s); }
void bkos_client_paneel_sturen(){ String s = _paneel_json(); _bc(s); }

#endif // ESP32
