#include "app_manager.h"
#include "lua_runtime.h"
#include "wifi.h"
#include "platform_fs.h"
#include "fout_log.h"   // fout_log_tls_bezig()
#include "post.h"        // post_tls_bezig()
#if PLATFORM_ESP32
  #include <esp_heap_caps.h>
#endif
// ESP32-S3 8048S070: SD via SPI op GPIO 10-13 (vrij van RGB-display)
// CYD/WROOM platforms: geen SD-ondersteuning in deze build
#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD28 && !PLATFORM_CYD40H && !PLATFORM_CYD40V
  #include <SD.h>
  #include <SPI.h>
  #define SD_S3_SCK  12
  #define SD_S3_MISO 13
  #define SD_S3_MOSI 11
  #define SD_S3_CS   10
#endif
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD28 && !PLATFORM_CYD40H && !PLATFORM_CYD40V
static bool     _sd_spi_gestart  = false;   // SPI bus één keer starten
static bool     _sd_aanwezig     = false;
static SPIClass _spi_sd(FSPI);
#endif

// Mappenstructuur (virtueel op SPIFFS, echt op Pico's LittleFS):
//   /apps/index.json          ← lijst van geïnstalleerde app-IDs
//   /apps/<id>/manifest.json
//   /apps/<id>/main.lua
// Oudere platte bestanden (/app_<id>_m.json, /app_<id>_main.lua,
// /bkos_apps.json) worden bij het inlezen automatisch gemigreerd —
// zie _app_migreer_indien_nodig().

static void _wacht_op_achtergrond_tls();   // gedefinieerd verderop

AppManifest apps[APP_MAX];
int         apps_cnt = 0;

AppManifest winkel[WINKEL_MAX];
int         winkel_cnt    = 0;
bool        winkel_geladen = false;

char app_master_ids  [APP_MASTER_MAX][APP_ID_LEN]   = {};
char app_master_namen[APP_MASTER_MAX][APP_NAAM_LEN] = {};
int  app_master_cnt  = 0;

// ─── Bestandspaden ───────────────────────────────────────────────────────────
static String _app_map(const char* id)      { return String("/apps/") + id; }
static String _manifest_pad(const char* id) { return _app_map(id) + "/manifest.json"; }
static String _lua_pad(const char* id)      { return _app_map(id) + "/main.lua"; }
static String _index_pad()                  { return "/apps/index.json"; }

// Zorgt dat de map voor deze app bestaat (mkdir is op SPIFFS een no-op/virtueel,
// op Pico's LittleFS echt nodig) en migreert oude platte bestandsnamen ernaartoe
// als ze nog bestaan. Idempotent — mag bij elke laad/opslaan-actie aangeroepen.
static void _app_migreer_indien_nodig(const char* id) {
    if (!SPIFFS.exists("/apps")) SPIFFS.mkdir("/apps");
    String map = _app_map(id);
    if (!SPIFFS.exists(map)) SPIFFS.mkdir(map);

    String nieuwM = _manifest_pad(id);
    if (!SPIFFS.exists(nieuwM)) {
        String oud1 = String("/app_") + id + "_m.json";
        String oud2 = String("/app_") + id + "_manifest.json";
        if (SPIFFS.exists(oud1))      SPIFFS.rename(oud1, nieuwM);
        else if (SPIFFS.exists(oud2)) SPIFFS.rename(oud2, nieuwM);
    }
    String nieuwL = _lua_pad(id);
    if (!SPIFFS.exists(nieuwL)) {
        String oudL = String("/app_") + id + "_main.lua";
        if (SPIFFS.exists(oudL)) SPIFFS.rename(oudL, nieuwL);
    }
}

// ─── JSON ↔ manifest ─────────────────────────────────────────────────────────
static void _json_naar_manifest(JsonObject obj, AppManifest& m) {
    strncpy(m.id,           obj["id"]          | "", APP_ID_LEN    - 1);
    strncpy(m.naam,         obj["naam"]        | "", APP_NAAM_LEN  - 1);
    strncpy(m.versie,       obj["versie"]      | "", APP_VERSIE_LEN- 1);
    strncpy(m.auteur,       obj["auteur"]      | "", APP_AUTEUR_LEN- 1);
    strncpy(m.beschrijving, obj["beschrijving"]| "", APP_DESC_LEN  - 1);
    m.id[APP_ID_LEN-1] = m.naam[APP_NAAM_LEN-1] = m.versie[APP_VERSIE_LEN-1] = '\0';
    m.auteur[APP_AUTEUR_LEN-1] = m.beschrijving[APP_DESC_LEN-1] = '\0';
    m.scherm_b   = obj["scherm_b"]   | 800;
    m.scherm_h   = obj["scherm_h"]   | 480;
    strncpy(m.schaal, obj["schaal"] | "geen", APP_SCHAAL_LEN - 1);
    m.schaal[APP_SCHAAL_LEN - 1] = '\0';
    m.vervangt   = obj["vervangt"]   | APP_VERVANGT_GEEN;
    m.api_versie = obj["api_versie"] | 1;
    m.grootte_kb = obj["grootte_kb"] | 0;
    m.actief     = obj["actief"]     | true;
    m.in_balk    = obj["in_balk"]    | false;
    m.volledig_scherm = obj["volledig_scherm"] | false;
    m.toon_header     = obj["toon_header"]     | true;
    strncpy(m.icoon, obj["icoon"] | "", APP_ICOON_LEN - 1);
    m.icoon[APP_ICOON_LEN - 1] = '\0';
}

static void _manifest_naar_json(AppManifest& m, JsonObject obj) {
    obj["id"]          = m.id;
    obj["naam"]        = m.naam;
    obj["versie"]      = m.versie;
    obj["auteur"]      = m.auteur;
    obj["beschrijving"]= m.beschrijving;
    obj["scherm_b"]    = m.scherm_b;
    obj["scherm_h"]    = m.scherm_h;
    if (strcmp(m.schaal, "geen") != 0) obj["schaal"] = m.schaal;  // weglaten als standaard
    obj["vervangt"]    = m.vervangt;
    obj["api_versie"]  = m.api_versie;
    obj["grootte_kb"]  = m.grootte_kb;
    obj["actief"]      = m.actief;
    obj["in_balk"]     = m.in_balk;
    if (m.volledig_scherm) obj["volledig_scherm"] = true;  // weglaten als standaard (false)
    if (!m.toon_header)    obj["toon_header"]     = false; // idem (standaard true)
    if (m.icoon[0])        obj["icoon"]           = m.icoon;
}

// ─── Index opslaan/laden ──────────────────────────────────────────────────────
static void _index_opslaan() {
    if (!SPIFFS.exists("/apps")) SPIFFS.mkdir("/apps");
    JsonDocument doc;
    JsonArray arr = doc["ids"].to<JsonArray>();
    for (int i = 0; i < apps_cnt; i++) arr.add(apps[i].id);
    File f = SPIFFS.open(_index_pad(), "w");
    if (f) { serializeJson(doc, f); f.close(); }
}

// ─── Setup ───────────────────────────────────────────────────────────────────
void app_setup() {
    app_manifesten_laden();
    lua_setup();
}

// ─── Manifesten laden ─────────────────────────────────────────────────────────
void app_manifesten_laden() {
    apps_cnt = 0;

    if (!SPIFFS.exists("/apps")) SPIFFS.mkdir("/apps");

    // Migratie: oude platte index-naam nog aanwezig, nieuwe nog niet
    if (!SPIFFS.exists(_index_pad()) && SPIFFS.exists("/bkos_apps.json"))
        SPIFFS.rename("/bkos_apps.json", _index_pad());

    // Lees de index van geïnstalleerde app-IDs
    if (!SPIFFS.exists(_index_pad())) return;
    File idx = SPIFFS.open(_index_pad(), "r");
    if (!idx) return;

    JsonDocument idoc;
    if (deserializeJson(idoc, idx) != DeserializationError::Ok) { idx.close(); return; }
    idx.close();

    JsonArray ids = idoc["ids"].as<JsonArray>();
    for (const char* id : ids) {
        if (!id || apps_cnt >= APP_MAX) break;
        _app_migreer_indien_nodig(id);
        String pad = _manifest_pad(id);
        if (!SPIFFS.exists(pad)) continue;
        File mf = SPIFFS.open(pad, "r");
        if (!mf) continue;
        JsonDocument doc;
        if (deserializeJson(doc, mf) == DeserializationError::Ok)
            _json_naar_manifest(doc.as<JsonObject>(), apps[apps_cnt++]);
        mf.close();
    }
}

void app_manifest_opslaan(int idx) {
    if (idx < 0 || idx >= apps_cnt) return;
    _app_migreer_indien_nodig(apps[idx].id);
    File f = SPIFFS.open(_manifest_pad(apps[idx].id), "w");
    if (!f) return;
    JsonDocument doc;
    _manifest_naar_json(apps[idx], doc.to<JsonObject>());
    serializeJson(doc, f);
    f.close();
}

// ─── Zoekfuncties ────────────────────────────────────────────────────────────
int app_vindt(const char* id) {
    for (int i = 0; i < apps_cnt; i++)
        if (strcmp(apps[i].id, id) == 0) return i;
    return -1;
}

int app_voor_scherm(int scherm_id) {
    for (int i = 0; i < apps_cnt; i++)
        if (apps[i].actief && apps[i].vervangt == scherm_id) return i;
    return -1;
}

// ─── App beheer ──────────────────────────────────────────────────────────────
void app_zet_actief(int idx, bool actief) {
    if (idx < 0 || idx >= apps_cnt) return;
    apps[idx].actief = actief;
    app_manifest_opslaan(idx);
}

// "Vergrendeld openhouden" — bewust een apart bestand (niet manifest.json,
// niet ergens dat de installatie-/update-flow schrijft), zodat een app dit
// nooit zelf kan zetten door 'm mee te sturen in zijn eigen manifest.json op
// de store. Simpel aanwezig/afwezig-bestand, geen inhoud nodig.
static String _lock_pad(const char* id) { return String("/apps/") + id + "/bkos_lock.txt"; }

bool app_vergrendeld(int idx) {
    if (idx < 0 || idx >= apps_cnt) return false;
    return SPIFFS.exists(_lock_pad(apps[idx].id));
}

void app_zet_vergrendeld(int idx, bool aan) {
    if (idx < 0 || idx >= apps_cnt) return;
    String pad = _lock_pad(apps[idx].id);
    if (aan) { File f = SPIFFS.open(pad, "w"); if (f) f.close(); }
    else       SPIFFS.remove(pad);
}

void app_verwijder(int idx) {
    if (idx < 0 || idx >= apps_cnt) return;
    SPIFFS.remove(_manifest_pad(apps[idx].id));
    SPIFFS.remove(_lua_pad(apps[idx].id));
    SPIFFS.remove(_lock_pad(apps[idx].id));
    SPIFFS.rmdir(_app_map(apps[idx].id));  // no-op/virtueel op SPIFFS, echt op Pico
    for (int i = idx; i < apps_cnt - 1; i++) apps[i] = apps[i + 1];
    apps_cnt--;
    _index_opslaan();
}

// ─── Winkel: laden vanuit GitHub ─────────────────────────────────────────────
bool app_op_master(const char* id) {
    for (int i = 0; i < app_master_cnt; i++)
        if (strcmp(app_master_ids[i], id) == 0) return true;
    return false;
}

// Verwerk NET_MSG_APP_LIST pakket van master
// Formaat: data[0]=count, data[1..] = count × (APP_ID_LEN + APP_NAAM_LEN) bytes
void app_master_lijst_verwerken(const uint8_t* data, int len) {
    if (len < 1) return;
    int cnt = min((int)data[0], APP_MASTER_MAX);
    // Stride: 24 (LUA_NET_ID_LEN) + 32 (APP_NAAM_LEN) — zelfde als in net_app_lijst_sturen
    const int ID_LEN  = 24;  // LUA_NET_ID_LEN
    const int NM_LEN  = 32;  // APP_NAAM_LEN
    int stride = ID_LEN + NM_LEN;
    app_master_cnt = 0;
    for (int i = 0; i < cnt; i++) {
        int off = 1 + i * stride;
        if (off + stride > len) break;
        strncpy(app_master_ids  [app_master_cnt], (const char*)&data[off],          APP_ID_LEN   - 1);
        strncpy(app_master_namen[app_master_cnt], (const char*)&data[off + ID_LEN], APP_NAAM_LEN - 1);
        app_master_ids  [app_master_cnt][APP_ID_LEN   - 1] = '\0';
        app_master_namen[app_master_cnt][APP_NAAM_LEN - 1] = '\0';
        app_master_cnt++;
    }
}

// Zelfde reden als ota.ino's _ota_hotspot_pauzeren(): de hotspot (standaard AAN
// sinds opstarten) zet de ESP32 in gecombineerde AP_STA-modus — een bekende
// bron van verstoorde TLS-handshakes richting GitHub (taak 243, "GitHub fout
// -1"). Die fix ging destijds alleen naar ota.ino; de appstore's eigen HTTPS-
// aanroepen hieronder (winkelindex ophalen + main.lua downloaden) gebruiken
// exact hetzelfde WiFiClientSecure+setInsecure()-patroon en liepen er nooit
// mee. Verklaart apps die met een HTTP-fout halverwege het installatie-
// voortgangsscherm bleven hangen — willekeurig welke, afhankelijk van of de
// hotspot's radio net op dat moment de handshake verstoorde.
static bool _app_hotspot_gepauzeerd = false;
// Had de hotspot op het moment van pauzeren een verbonden station (telefoon/
// laptop op de webapp)? Brendan bevestigde dit tijdens een mislukte update
// (fout -1) — het afbreken van een ACTIEVE verbinding (deauth + de client die
// zelf nog reassociatiepogingen doet) kost de radio aanzienlijk meer tijd om
// tot rust te komen dan een kale AP zonder stations, waardoor de vaste 250ms-
// wachttijd dan structureel te kort was. Zie _app_hotspot_settle().
static bool _app_hotspot_had_client = false;
static void _app_hotspot_pauzeren() {
    if (wifi_hotspot_actief()) {
        _app_hotspot_had_client = (WiFi.softAPgetStationNum() > 0);
        _app_hotspot_gepauzeerd = true;
        wifi_hotspot_stoppen();
    } else {
        _app_hotspot_had_client = false;
    }
}
static void _app_hotspot_hervatten() {
    if (_app_hotspot_gepauzeerd) { _app_hotspot_gepauzeerd = false; wifi_hotspot_starten(); }
}
// Settle-tijd ná het pauzeren, vóór de eerste HTTPS-poging — langer als er
// een station verbonden was (zie toelichting bij _app_hotspot_had_client).
static void _app_hotspot_settle() {
    delay(_app_hotspot_had_client ? 900 : 250);
}

// Brendan bleef "HTTP fout -1" krijgen bij zowel het laden van de winkelindex
// als het downloaden van main.lua, ook na een herstart en met een bevestigd
// werkend netwerk (een telefoon op hetzelfde netwerk kon raw.githubusercontent.com
// gewoon openen; andere HTTPS vanaf dit apparaat, zoals meteo, werkte ook
// prima) — wijst op iets specifiek tussen DIT apparaat se (oudere, bewust
// vastgezette) mbedTLS en GitHub/Fastly se huidige TLS-configuratie, niet op
// het netwerk of een timing-/geheugenprobleem. jsdelivr spiegelt elke
// publieke GitHub-repo via een ANDERE CDN (vaak andere TLS-afhandeling) onder
// exact hetzelfde pad — een kosteloze fallback-poging als de directe GitHub-
// aanroep blijft falen. Kanttekening: jsdelivr cachet een branch-ref
// (`@main`) enige tijd, dus een zojuist gepushte wijziging kan hier een paar
// uur vertraagd doorkomen — alleen relevant als fallback, nooit de eerste poging.
static String _naar_jsdelivr(const String& raw_url) {
    const char* prefix = "https://raw.githubusercontent.com/brennyc86/BKOS-NUI/";
    if (!raw_url.startsWith(prefix)) return "";
    String rest = raw_url.substring(strlen(prefix));  // "<ref>/<pad...>"
    int slash = rest.indexOf('/');
    if (slash < 0) return "";
    String ref = rest.substring(0, slash);
    String pad = rest.substring(slash);               // begint met '/'
    return String("https://cdn.jsdelivr.net/gh/brennyc86/BKOS-NUI@") + ref + pad;
}

void app_winkel_laden() {
    winkel_cnt    = 0;
    winkel_geladen = false;

    // Zet ota_modus VOOR verbinding aanvragen, anders slaat netwerk_taak de verbinding over
    wifi_ota_modus = true;
    if (WiFi.status() != WL_CONNECTED) {
        wifi_verbind_aanvragen();
        unsigned long t = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t < 10000)
            vTaskDelay(100 / portTICK_PERIOD_MS);
    }
    if (WiFi.status() != WL_CONNECTED) { wifi_ota_modus = false; return; }
    wifi_verbonden = true;

    _app_hotspot_pauzeren();
    // Settle-tijd: WiFi.mode() (in wifi_hotspot_stoppen()) schakelt de radio
    // van AP_STA naar STA, en die overgang is niet gegarandeerd al voltooid
    // op het moment dat de aanroep terugkeert. Zonder deze pauze faalde de
    // allereerste HTTPS-poging na een hotspot-pauze soms nog steeds — en nog
    // vaker/langer als er net een station verbonden was (_app_hotspot_settle()).
    _app_hotspot_settle();
    _wacht_op_achtergrond_tls();

    // Retry-patroon als ota_git_check(): 2 herkansingen (3 pogingen totaal)
    // bij een verbindingsfout (code<=0) -- en bij een blijvende
    // verbindingsfout nog eens 3 pogingen via jsdelivr (zie _naar_jsdelivr()).
    int code = 0;
    JsonDocument doc;
    bool json_ok = false;
    bool geef_op = false;
    String bronnen[2] = { APPSTORE_INDEX_URL, _naar_jsdelivr(APPSTORE_INDEX_URL) };
    for (int bron = 0; bron < 2 && !json_ok && !geef_op; bron++) {
        if (bronnen[bron].length() == 0) continue;
        for (int poging = 0; poging < 3; poging++) {
            WiFiClientSecure sc;
            sc.setInsecure();
            HTTPClient http;
            http.begin(sc, bronnen[bron]);
            http.useHTTP10(true);
            http.setTimeout(15000);
            code = http.GET();
            if (code == 200) {
                json_ok = (deserializeJson(doc, http.getStream()) == DeserializationError::Ok);
                http.end();
                break;
            }
            http.end();
            if (code > 0) { geef_op = true; break; }  // echte HTTP-fout (bv. 404): niet opnieuw proberen
            delay(300);             // verbindingsfout (<0): nog een poging
        }
    }
    wifi_ota_modus = false;
    _app_hotspot_hervatten();
    if (!json_ok) return;

    JsonArray arr = doc.as<JsonArray>();
    for (JsonObject obj : arr) {
        if (winkel_cnt >= WINKEL_MAX) break;
        _json_naar_manifest(obj, winkel[winkel_cnt]);
        winkel[winkel_cnt].actief = true;
        winkel_cnt++;
    }
    winkel_geladen = true;
}

// ─── Asynchrone installatie (FreeRTOS Core 0) ────────────────────────────────
volatile AppInstallatieStatus app_ins_status = APP_INS_IDLE;
char app_ins_bericht[80] = "";

// Achtergrondverbindingen (meldingen, post) mogen niet tegelijk met een appstore-download een TLS-sessie
// hebben: het interne geheugen is daarvoor te krap en dat gaf "HTTP fout -1". Hier max 25 s wachten.
static void _wacht_op_achtergrond_tls() {
    unsigned long t = millis();
    while ((fout_log_tls_bezig() || post_tls_bezig()) && millis() - t < 25000)
        vTaskDelay(200 / portTICK_PERIOD_MS);
}
static char _laatste_tls[40] = "";
volatile bool app_ins_annuleren = false;

void app_installeer_annuleren() { app_ins_annuleren = true; }

static int _ins_winkel_idx = -1;

// Geannuleerd? Ruimt WiFi-vergrendeling/hotspot-pauze op en zet MISLUKT met
// een duidelijk bericht. Aanroeper moet direct daarna vTaskDelete(NULL) doen.
static bool _ins_geannuleerd_afhandelen(bool hotspot_gepauzeerd) {
    if (!app_ins_annuleren) return false;
    app_ins_annuleren = false;
    if (hotspot_gepauzeerd) _app_hotspot_hervatten();
    wifi_ota_modus = false;
    strncpy(app_ins_bericht, "Geannuleerd", sizeof(app_ins_bericht) - 1);
    app_ins_status = APP_INS_MISLUKT;
    return true;
}

// Gedownloade main.lua, doorgegeven van fase 1 (download) aan fase 2 (opslaan-taak).
static String _ins_inhoud;

// FASE 1: WiFi + download. Draait in de AANROEPENDE (GUI-)context en NIET in een eigen taak, net als
// app_winkel_laden() (de winkelindex laden werkt wel). Reden: de opslaan-taak reserveert 16 KB stack uit
// het intern geheugen, en dat nam het grootste vrije blok weg waar TLS zijn twee buffers van ruim 16 KB
// nodig heeft ("SSL - Memory allocation failed [73k/24k]"). Pas NA de download start de taak.
static bool _ins_download(int idx) {
    app_ins_annuleren = false;
    // Vergrendel WiFi meteen — race met netwerk_taak voorkomen
    wifi_ota_modus = true;

    if (idx < 0 || idx >= winkel_cnt) {
        snprintf(app_ins_bericht, sizeof(app_ins_bericht),
                 "Ongeldig index %d (winkel: %d)", idx, winkel_cnt);
        app_ins_status = APP_INS_MISLUKT;
        wifi_ota_modus = false;
        return false;
    }
    // Maak een lokale kopie zodat de winkel-array veilig is
    AppManifest wm = winkel[idx];

    // Stap 1: WiFi — check hardware-status direct, niet de bool (kan achter lopen)
    app_ins_status = APP_INS_VERBINDEN;
    if (WiFi.status() != WL_CONNECTED) {
        strncpy(app_ins_bericht, "WiFi verbinden...", sizeof(app_ins_bericht) - 1);
        wifi_verbind_aanvragen();
        unsigned long t = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t < 12000) {
            if (_ins_geannuleerd_afhandelen(false)) { return false; }
            vTaskDelay(200 / portTICK_PERIOD_MS);
        }
    }
    if (_ins_geannuleerd_afhandelen(false)) { return false; }
    if (WiFi.status() != WL_CONNECTED) {
        strncpy(app_ins_bericht, "Geen WiFi verbinding", sizeof(app_ins_bericht) - 1);
        app_ins_status = APP_INS_MISLUKT;
        wifi_ota_modus = false;
        return false;
    }
    wifi_verbonden = true;
    if (_ins_geannuleerd_afhandelen(false)) { return false; }

    // Stap 2: Download main.lua
    app_ins_status = APP_INS_DOWNLOADEN;
    snprintf(app_ins_bericht, sizeof(app_ins_bericht), "Downloaden: %s...", wm.naam);

    String lua_url = String("https://raw.githubusercontent.com/brennyc86/BKOS-NUI/main/appstore/apps/")
                     + wm.id + "/main.lua";
    _app_hotspot_pauzeren();
    _app_hotspot_settle();  // zie app_winkel_laden() / _app_hotspot_had_client
    _wacht_op_achtergrond_tls();

    // Zelfde retry-patroon als ota_git_check()/app_winkel_laden(): 2
    // herkansingen (3 pogingen totaal) bij een verbindingsfout (code<=0) --
    // en bij een blijvende verbindingsfout nog eens 3 pogingen via jsdelivr.
    int code = 0;
    String inhoud;
    bool geef_op = false;
    String bronnen[2] = { lua_url, _naar_jsdelivr(lua_url) };
    for (int bron = 0; bron < 2 && inhoud.length() == 0 && !geef_op; bron++) {
        if (bronnen[bron].length() == 0) continue;
        for (int poging = 0; poging < 3; poging++) {
            WiFiClientSecure sc;
            sc.setInsecure();
            HTTPClient http;
            http.begin(sc, bronnen[bron]);
            http.useHTTP10(true);
            http.setTimeout(20000);
            code = http.GET();
            _laatste_tls[0] = '\0';
#if PLATFORM_ESP32
            if (code <= 0) sc.lastError(_laatste_tls, sizeof(_laatste_tls));   // reden van de TLS-fout (bv. geheugen)
#endif
            if (code == 200) {
                // getSize() (Content-Length) vóór getString() opvragen -- een
                // verbinding die halverwege wegvalt (precies het soort hik dat
                // deze retry-lus zelf al bestrijdt) kan getString() een
                // ONVOLLEDIGE string laten teruggeven terwijl code toch 200
                // bleef; zonder deze check werd zo'n afgekapt bestand alsnog
                // als "geïnstalleerd" wegschreven -- een main.lua die letterlijk
                // middenin stopt faalt vervolgens met een cryptische Lua-
                // syntaxfout bij het OPSTARTEN van de app, lang na deze download.
                int verwacht_len = http.getSize();  // -1 = onbekend/chunked
                inhoud = http.getString();
                http.end();
                if (verwacht_len > 0 && inhoud.length() != (size_t)verwacht_len) {
                    inhoud = "";  // onvolledig -- telt als mislukte poging, niet als "leeg"
                    code = -1;
                } else {
                    break;
                }
            } else {
                http.end();
                if (code > 0) { geef_op = true; break; }  // echte HTTP-fout (bv. 404): niet opnieuw proberen
            }
            if (_ins_geannuleerd_afhandelen(true)) { return false; }
            delay(300);             // verbindingsfout of onvolledige download: nog één poging
        }
    }
    wifi_ota_modus = false;  // download klaar, netwerk_taak mag weer beheren
    _app_hotspot_hervatten();
    if (_ins_geannuleerd_afhandelen(false)) { return false; }

    if (code != 200) {
#if PLATFORM_ESP32
        snprintf(app_ins_bericht, sizeof(app_ins_bericht), "HTTP fout %d %.30s [%uk/%uk]", code, _laatste_tls,
                 (unsigned)(ESP.getFreeHeap() / 1024),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));   // vrij totaal / vrij intern (geen heap-wandeling, zie fout_log.cpp)
#else
        snprintf(app_ins_bericht, sizeof(app_ins_bericht), "HTTP fout %d", code);
#endif
        app_ins_status = APP_INS_MISLUKT;
        return false;
    }

    if (inhoud.length() == 0) {
        strncpy(app_ins_bericht, "Leeg antwoord van server", sizeof(app_ins_bericht) - 1);
        app_ins_status = APP_INS_MISLUKT;
        return false;
    }
    _ins_inhoud = inhoud;
    return true;
}

// FASE 2 (eigen taak, 16 KB stack): Lua-controle, opslaan en manifest. Geen netwerk meer.
static void _installeer_taak(void* param) {
    int idx = _ins_winkel_idx;
    AppManifest wm = winkel[idx];
    String inhoud = _ins_inhoud;
    _ins_inhoud = "";

    // Lua-syntax-check vóórdat we 'm als "geïnstalleerd" wegschrijven -- de
    // Content-Length-check hierboven vangt een afgekapte download alleen als
    // de server een lengte opgaf (jsdelivr doet dat NIET, zie _naar_jsdelivr()-
    // toelichting); dit vangt ELKE vorm van corruptie, ongeacht de bron, vóórdat
    // 'm pas bij het OPSTARTEN van de app als een cryptische Lua-fout opduikt.
    {
        char lua_fout[96];
        if (!lua_syntax_check(inhoud.c_str(), lua_fout, sizeof(lua_fout))) {
            snprintf(app_ins_bericht, sizeof(app_ins_bericht), "Ongeldig script: %s", lua_fout);
            app_ins_status = APP_INS_MISLUKT;
            vTaskDelete(NULL); return;
        }
    }

    // Stap 3: Schrijven naar SPIFFS
    app_ins_status = APP_INS_SCHRIJVEN;
    strncpy(app_ins_bericht, "Opslaan op SPIFFS...", sizeof(app_ins_bericht) - 1);

    _app_migreer_indien_nodig(wm.id);
    String lua_pad = _lua_pad(wm.id);

    // Schrijf + direct terugleesverificatie, met één herkansing bij een
    // mismatch. Dit project heeft al vaker gezien dat een SPIFFS-schrijving
    // "slaagt" (geen fout van de API) maar de data op flash toch niet klopt
    // (zie paneel_opslaan()/lamp_opslaan(), taak 213, hetzelfde patroon) --
    // de lengte- en Lua-syntaxcontroles hiervoor valideren alleen de
    // DOWNLOAD (het in-memory antwoord), niet of het wegschrijven naar flash
    // zelf foutloos verloopt.
    //
    // De terugleescontrole zelf gebruikt BEWUST GEEN File::readString() --
    // die leest byte voor byte en herallokeert de stringbuffer met exact 1
    // byte per keer (zie dezelfde toelichting bij lua_app_laden() in
    // lua_runtime.cpp), wat bij deze ~75KB-app (de grootste in de store) op
    // een gefragmenteerde heap een byte kan laten vallen en zo een GOEDE
    // schrijving als "mismatch" zou afkeuren. Eén bulk f.read() heeft dat
    // probleem niet.
    bool schrijf_ok = false;
    for (int poging = 0; poging < 2 && !schrijf_ok; poging++) {
        File lf = SPIFFS.open(lua_pad, "w");
        if (!lf) continue;
        lf.print(inhoud);
        lf.close();

        File controle = SPIFFS.open(lua_pad, "r");
        if (controle) {
            size_t grootte = controle.size();
            if (grootte == inhoud.length()) {
                char* buf = (char*)PLATFORM_MALLOC(grootte);
                size_t gelezen = buf ? controle.read((uint8_t*)buf, grootte) : 0;
                if (buf && gelezen == grootte)
                    schrijf_ok = (memcmp(buf, inhoud.c_str(), grootte) == 0);
                if (buf) PLATFORM_FREE(buf);
            }
            controle.close();
        }
    }
    if (!schrijf_ok) {
        SPIFFS.remove(lua_pad);  // halfbakken/corrupt bestand niet laten staan
        strncpy(app_ins_bericht, "SPIFFS: schrijffout (terugleescontrole kwam niet overeen)", sizeof(app_ins_bericht) - 1);
        app_ins_status = APP_INS_MISLUKT;
        vTaskDelete(NULL); return;
    }

    // Stap 4: Manifest opslaan
    int bestaand = app_vindt(wm.id);
    int nieuw_idx = (bestaand >= 0) ? bestaand : apps_cnt;
    if (nieuw_idx >= APP_MAX) {
        strncpy(app_ins_bericht, "Maximum aantal apps bereikt", sizeof(app_ins_bericht) - 1);
        app_ins_status = APP_INS_MISLUKT;
        vTaskDelete(NULL); return;
    }
    if (bestaand < 0) apps_cnt++;
    apps[nieuw_idx] = wm;
    apps[nieuw_idx].actief = true;
    app_manifest_opslaan(nieuw_idx);
    _index_opslaan();

    snprintf(app_ins_bericht, sizeof(app_ins_bericht),
             "%s geinstalleerd (%d bytes)", wm.naam, (int)inhoud.length());
    app_ins_status = APP_INS_KLAAR;
    vTaskDelete(NULL);
}

void app_installeer_start(int winkel_idx) {
    _ins_winkel_idx = winkel_idx;
    app_ins_status  = APP_INS_VERBINDEN;
    strncpy(app_ins_bericht, "Starten...", sizeof(app_ins_bericht) - 1);
    if (!_ins_download(winkel_idx)) return;   // fase 1 in deze context; status/bericht staan dan al op MISLUKT
    PLATFORM_TASK_CREATE(_installeer_taak, "app_ins", 16384, NULL, 1, NULL);
}

bool app_installeer_uit_winkel(int winkel_idx) {
    // Synchroon pad (voor interne aanroepen)
    app_installeer_start(winkel_idx);
    while (app_ins_status != APP_INS_KLAAR && app_ins_status != APP_INS_MISLUKT)
        delay(100);
    return (app_ins_status == APP_INS_KLAAR);
}

// ─── Pad helper ───────────────────────────────────────────────────────────────
String app_pad(const char* id) {
    return _lua_pad(id);
}

// ─── Storage info ─────────────────────────────────────────────────────────────
size_t app_spiffs_vrij() {
#if PLATFORM_ESP32
    return bkos_fs_totaal() - bkos_fs_gebruikt();
#else
    return 0;  // LittleFS op RP2040 heeft geen totalBytes/usedBytes
#endif
}

size_t app_spiffs_totaal() {
#if PLATFORM_ESP32
    return bkos_fs_totaal();
#else
    return 0;
#endif
}

bool app_sd_aanwezig() {
#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD28 && !PLATFORM_CYD40H && !PLATFORM_CYD40V
    if (!_sd_spi_gestart) {
        _sd_spi_gestart = true;
        _spi_sd.begin(SD_S3_SCK, SD_S3_MISO, SD_S3_MOSI, -1);
    }
    // Herdetectie: SD.begin() opnieuw als kaart nog niet aanwezig was
    if (!_sd_aanwezig) {
        _sd_aanwezig = SD.begin(SD_S3_CS, _spi_sd, 4000000);
    }
    return _sd_aanwezig;
#else
    return false;
#endif
}

size_t app_sd_vrij() {
#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD28 && !PLATFORM_CYD40H && !PLATFORM_CYD40V
    if (!app_sd_aanwezig()) return 0;
    size_t totaal = SD.totalBytes();
    if (totaal == 0) {
        // Kaart verwijderd: reset zodat volgende check opnieuw probeert
        SD.end();
        _sd_aanwezig = false;
        return 0;
    }
    return (size_t)(totaal - SD.usedBytes());
#else
    return 0;
#endif
}
