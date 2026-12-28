// webapp.ino — HTTP server (poort 80) die de statische afstandsbediening-pagina
// én de HAVEN-fotobeheerpagina serveert. Geen standalone functies met externe
// library-types in de handtekening (WebServer-lambda's i.p.v. losse handlers),
// zelfde patroon als bkos_client.ino — voorkomt ongeldige auto-prototypes van
// de Arduino build.
#ifdef ESP32

#include "webapp.h"
#include "bkos_client.h"   // bkos_boten_aantal() — bootkeuze
#include "bkos_net.h"      // net_modus, net_eigen_naam, NET_NAAM_LEN — bootkeuze
// Pagina's gzip-gecomprimeerd (tools/genereer_webapp_gz.py, de CI draait dat vóór het compileren): ±150 KB
// minder flash. Zonder de _gz.h (oude checkout) de platte versie.
#if __has_include("webapp_html_gz.h") && __has_include("webapp_haven_html_gz.h")
  #include "webapp_html_gz.h"
  #include "webapp_haven_html_gz.h"
  #define WEBAPP_GZIP 1
#else
  #include "webapp_html.h"
  #include "webapp_haven_html.h"
  #define WEBAPP_GZIP 0
#endif
#include "webapp_scherm_js.h"   // BKOS-weergave: renderer van het boordcomputerscherm (gegenereerd)
#include "lettertype.h"   // BK_LETTERTYPEN: /bkos_font.bin stuurt deze data aan de webapp
#include "haven_achtergrond.h"
#include "screen_config.h"  // pin_lezen_pub()
#include "screen_info.h"    // info_boot_naam/type, info_eigenaar_naam — openbaar tonen
#include "dns_veilig.h"     // /status: DNS via de lwIP-taak
#include "bericht.h"        // bericht_preset/bericht_verzend — "iets is los"-berichtje, openbaar
#include "melding.h"        // melding_aan — BERICHT-scherm in de webapp toont of berichten aan staan
#include "hw_scherm.h"      // helderheid (per apparaat behouden bij import)
#include "app_state.h"      // vaar_modus, MODE_ANKER — noodgeval "op drift" alleen tonen/sturen in ankermodus
#include "platform_fs.h"    // SPIFFS-macro (SPIFFS-óf-FATFS) — /fotos/foto, webapp-achtergrond
#include "gast.h"           // pin_niveau() — eigenaar vs. gastcode (HUIS/BOOT-toegang)
#include "app_manager.h"    // app_spiffs_vrij/totaal, app_sd_aanwezig/vrij — Bestanden-tab
#include "pin_bewaking.h"   // vertraging + zwarte lijst bij foute pincodes
#include "mac_record.h"     // MAC-adres-onthouden afzendergegevens + berichtlimiet
#include "wifi.h"           // wifi_mac_voor_ip()
#include "slaap.h"          // crash-spoor (bkos_spoor) + /status
#include "fout_log.h"      // fout_log_token_zet/_aanwezig — token plakken via webapp
#include "smarthome_zin.h" // shz_json_veld
#include "smarthome.h"     // /smarthome: Siri-opdrachten aan boord (CONFIG → TOEGANG → SMARTHOME)
#include <WebServer.h>
#include "esp_heap_caps.h"   // heap_caps_get_free_size() — diagnose intern RAM

// SD-kaart is alleen aangesloten op de S3 (zie app_manager.cpp) — zelfde
// platformcheck als screen_bestanden.ino, dus de webapp-Bestanden-tab biedt
// SD alleen daar aan.
#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD
  #include <SD.h>
  #define WEBAPP_SD_MOGELIJK 1
#else
  #define WEBAPP_SD_MOGELIJK 0
#endif

// f.name() geeft afhankelijk van FS-implementatie soms het volledige pad en
// soms alleen de bestandsnaam terug — zelfde aanpak als screen_bestanden.ino
// om daar niet van af te hangen.
static const char* _wa_basisnaam(const char* volledig) {
    const char* laatste = strrchr(volledig, '/');
    return laatste ? laatste + 1 : volledig;
}

// ─── Instellingen exporteren/importeren: vaste whitelist van bekende
// configuratiebestanden (geen foto's/achtergronden — die blijven apart via
// /fotos en /achtergrond). Bewust letterlijke padstrings i.p.v. de losse
// *_BESTAND-macro's uit elk apart .ino-bestand, zodat dit niet van hun
// interne includes afhangt. Import schrijft UITSLUITEND naar paden uit deze
// lijst (nooit een pad rechtstreeks van de client) — voorkomt willekeurig
// overschrijven van andere bestanden.
static const char* const BACKUP_BESTANDEN[] = {
    "/bkos_config.csv", "/bkos_pclk.txt", "/bkos_dbuf.txt", "/bkos_info.csv",
    "/bkos_paneel.csv", "/bkos_lampen.csv", "/bkos_melding.csv", "/bkos_gast.csv",
    "/bkos_bericht.csv", "/bkos_pin.txt", "/io_cfg.csv", "/io_namen.csv",
    "/net_config.csv", "/bkos_nui.json", "/bkos_data.json",
};
#define BACKUP_BESTANDEN_N (sizeof(BACKUP_BESTANDEN) / sizeof(BACKUP_BESTANDEN[0]))

// Verwijdert de helderheidsregels uit een geïmporteerde bkos_config.csv en voegt de huidige
// (eigen) waarden van dit apparaat toe.
static const char* const _WA_HELD_SLEUTELS[] = {"helderh=", "timer=", "held_auto=", "held_dag=", "held_na=", "held_nv="};
static String _wa_config_eigen_helderheid(const String& in) {
    String uit; uit.reserve(in.length() + 96);
    int start = 0;
    while (start < (int)in.length()) {
        int eind = in.indexOf('\n', start); if (eind < 0) eind = in.length();
        String regel = in.substring(start, eind);
        bool weg = false;
        for (const char* k : _WA_HELD_SLEUTELS) if (regel.startsWith(k)) { weg = true; break; }
        if (!weg && regel.length()) { uit += regel; uit += '\n'; }
        start = eind + 1;
    }
    char b[160];
    snprintf(b, sizeof(b), "helderh=%d\ntimer=%ld\nheld_auto=%d\nheld_dag=%d\nheld_na=%d\nheld_nv=%d\n",
             tft_helderheid, (long)scherm_timer, (int)helderheid_auto, held_dag, held_nacht_anker, held_nacht_varend);
    uit += b;
    return uit;
}

static String _wa_json_escape(const String& in) {
    String out; out.reserve(in.length() + 8);
    for (size_t i = 0; i < in.length(); i++) {
        char c = in[i];
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ((uint8_t)c < 0x20) { char buf[8]; snprintf(buf, sizeof(buf), "\\u%04x", (uint8_t)c); out += buf; }
                else out += c;
        }
    }
    return out;
}

// Leest vanaf 'start' tot een niet-geëscapete '"', decodeert \" \\ \n \r \t \/
// \uXXXX — gebruikt alleen om onze EIGEN _wa_json_escape()-uitvoer weer terug
// te lezen, dus geen volledige JSON-parser nodig.
static String _wa_json_unescape(const String& body, int start) {
    String out;
    int n = body.length();
    for (int i = start; i < n; i++) {
        char c = body[i];
        if (c == '"') break;
        if (c == '\\' && i + 1 < n) {
            char e = body[++i];
            switch (e) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'u':
                    if (i + 4 < n) {
                        char hex[5] = { body[i+1], body[i+2], body[i+3], body[i+4], 0 };
                        out += (char)strtol(hex, nullptr, 16);
                        i += 4;
                    }
                    break;
                default: out += e; break;
            }
        } else {
            out += c;
        }
    }
    return out;
}

static bool     _wa_herstart_gepland = false;
static unsigned long _wa_herstart_ms = 0;

static WebServer _http(80);
static bool _http_gestart = false;
// Handlers hoeven maar één keer geregistreerd — webapp_setup()/_stop() schakelen
// verder alleen de listening-socket (begin/close), zodat een hotspot-sessie
// meerdere keren aan/uit kan zonder de .on()-lijst telkens te laten aangroeien.
static bool _http_handlers_klaar = false;

// _pin_ok() = minimaal gast-niveau (bediening); _pin_eigenaar() = uitsluitend
// de echte eigenaars-pincode — foto's/achtergrond/bestanden blijven daarmee
// buiten bereik van een gastcode, ook al kent die de juiste 4 cijfers.
// Alle pincode-controles van de webpagina lopen via pin_bewaking (vertraging na foute pogingen,
// zwarte lijst). _pin_status/_pin_wacht bevatten de uitkomst van de laatste controle, zodat
// /verify de client kan vertellen dat hij geblokkeerd is.
static PinBewStatus _pin_status = PINSTAT_OK;
static uint32_t  _pin_wacht  = 0;
static int _pin_niveau_van(const String& ingevoerd) {
    uint8_t id[6];
    pin_bewaking_id_voor_ip(_http.client().remoteIP(), id);
    return pin_niveau_bewaakt(id, ingevoerd.c_str(), &_pin_status, &_pin_wacht);
}
// Laatste noodbericht (voor de nazending van naam/telefoon, zie /bericht/nood/afzender)
static IPAddress     _nood_ip;
static unsigned long _nood_ms  = 0;
static int           _nood_idx = -1;

static bool _pin_ok(const String& ingevoerd) {
    return _pin_niveau_van(ingevoerd) >= NIVEAU_GAST;
}
static bool _pin_eigenaar(const String& ingevoerd) {
    return _pin_niveau_van(ingevoerd) >= NIVEAU_EIGENAAR;
}

// ─── Foto-upload: opgebouwd in een groeiende heap-buffer tijdens het
// streamen, pas als geheel naar SPIFFS geschreven ná UPLOAD_FILE_END (zie
// haven_gebruikersfoto_opslaan()) — simpeler dan een open File-handle door de
// hele upload heen bijhouden, en de bestandjes zijn klein genoeg (hooguit een
// paar honderd KB) om dat probleemloos in RAM te bufferen.
#define HAV_UPLOAD_MAX_BYTES (300UL * 1024UL)  // ruime veiligheidsgrens tegen een kapotte/kwaadwillige client
static uint8_t* _hav_upload_buf = nullptr;
static size_t   _hav_upload_cap = 0;
static size_t   _hav_upload_len = 0;
// Los van elkaar bijgehouden i.p.v. één "ok"-vlag — anders krijgt een client
// bij een te grote foto dezelfde HTTP 403 als bij een foute pincode, en toont
// de webpagina dus ten onrechte "onjuiste pincode" i.p.v. "te groot".
static bool     _hav_pin_ok    = false;
static bool     _hav_te_groot  = false;

// ─── Webapp-achtergrondfoto's: 2 vaste sloten (staand/liggend), HD, geen
// RGB565-beperking (puur voor CSS-achtergrond in de browser, niet gedecodeerd
// door het apparaat zelf). Vaste bestandsnaam per slot — een nieuwe upload
// overschrijft gewoon het bestand van hetzelfde slot, dus de oude vervalt
// vanzelf zonder aparte verwijderstap. Zelfde upload-patroon als /fotos/upload
// hierboven, met een eigen (ruimere) groottegrens.
// Was 1536KB/foto (2 sloten = tot 3MB) — veel te groot voor de daadwerkelijk
// geflashte SPIFFS-partitie (~2MB, ook nog gedeeld met de HAVEN-foto's en
// andere .csv-bestanden); dat verklaarde waarom een staande/liggende
// achtergrond bijna altijd mislukte terwijl kleinere HAVEN-foto's meestal wel
// lukten. Puur een CSS-achtergrond achter een donkere overlay in de browser
// (nooit door het apparaat zelf gedecodeerd), dus fors kleiner levert visueel
// nauwelijks verschil op.
#define ACHTERGROND_MAX_BYTES (400UL * 1024UL)
static uint8_t* _ag_upload_buf     = nullptr;
static size_t   _ag_upload_cap     = 0;
static size_t   _ag_upload_len     = 0;
static bool     _ag_pin_ok         = false;
static bool     _ag_te_groot       = false;
static bool     _ag_slot_liggend   = true;  // welk slot de lopende upload betreft

static const char* _ag_pad(bool liggend) {
    return liggend ? "/webappbg_liggend.jpg" : "/webappbg_staand.jpg";
}

// Eén poging om de lopende upload naar het juiste slot te schrijven — SPIFFS
// kan een schrijving soms momentaan weigeren (bv. tijdens interne
// wear-levelling/garbage collection) terwijl een meteen daaropvolgende
// poging wel lukt, vandaar dat de aanroeper dit twee keer probeert.
static bool _ag_schrijf_probeer() {
    File f = SPIFFS.open(_ag_pad(_ag_slot_liggend), "w");
    if (!f) return false;
    bool ok = f.write(_ag_upload_buf, _ag_upload_len) == _ag_upload_len;
    f.close();
    if (!ok) SPIFFS.remove(_ag_pad(_ag_slot_liggend));
    return ok;
}

void webapp_setup() {
    if (_http_gestart) return;
    if (_http_handlers_klaar) { _http.begin(); _http_gestart = true; return; }
    _http.on("/", HTTP_GET, []() {
        bkos_spoor("http:/");
#if WEBAPP_GZIP
        _http.sendHeader("Content-Encoding", "gzip");
        _http.send_P(200, "text/html; charset=utf-8", (PGM_P)WEBAPP_HTML_GZ, WEBAPP_HTML_GZ_LEN);
#else
        _http.send_P(200, "text/html; charset=utf-8", WEBAPP_HTML);
#endif
    });
    // Ingebakken HAVEN-voorbeeldfoto's (voor de BKOS-weergave: de webapp tekent de foto zelf op haar canvas)
    _http.on("/haven/ingebakken", HTTP_GET, []() {
        bkos_spoor("http:/haven/ingebakken");
        const uint8_t* d; uint32_t n;
        if (!haven_ingebakken_foto(_http.arg("i").toInt(), &d, &n)) { _http.send(404, "text/plain", "niet gevonden"); return; }
        _http.setContentLength(n);
        _http.send(200, "image/jpeg", "");
        _http.sendContent_P((const char*)d, n);
    });
    // BKOS-weergave: het boordcomputerscherm pixel voor pixel in de browser (canvas)
    _http.on("/bkos_scherm.js", HTTP_GET, []() {
        bkos_spoor("http:/bkos_scherm.js");
        _http.sendHeader("Cache-Control", "no-cache");
        // gzip (±5x kleiner): het platte script (>120 KB) kwam over de hotspot niet altijd heel aan -> BKOS-weergave weg
        _http.sendHeader("Content-Encoding", "gzip");
        _http.send_P(200, "application/javascript; charset=utf-8", (PGM_P)WEBAPP_SCHERM_JS_GZ, WEBAPP_SCHERM_JS_GZ_LEN);
    });

    // Letterdata van één lettertype (?f=1..N) voor de BKOS-weergave, BINAIR uit BK_LETTERTYPEN (dezelfde
    // flash-data als het scherm; geen aparte kopie: met 18 lettertypen paste dat niet). 0.2.261112.11/.12
    // stuurden hier 50-75 KB platte JS via sendContent(): de ESP32-WebServer laat bij een volle TCP-buffer
    // stilletjes bytes vallen → half script → webapp bleef klassiek. Nu half zo groot, vaste Content-Length
    // en zelf schrijven met controle op elke write(). Formaat (little-endian), gelezen door BKS.laadBin():
    //   "BKF1", u8 nr, u8 aantal_glyphs, dan per tekstgrootte 1..4: u32 dlen, glyphs x {u8 adv,xo,yo,w,h, u32 off}, dlen bytes
    _http.on("/bkos_font.bin", HTTP_GET, []() {
        bkos_spoor("http:/bkos_font.bin");
#if BKOS_LETTERTYPEN
        int f = _http.hasArg("f") ? _http.arg("f").toInt() : 0;
        if (f < 1 || f > BK_LETTERTYPEN_N) { _http.send(404, "text/plain", "onbekend lettertype"); return; }
        const BkLettertype& L = BK_LETTERTYPEN[f - 1];
        uint32_t dlen[4], totaal = 6;
        for (int s = 0; s < 4; s++) {
            uint32_t mx = 0;
            for (int i = 0; i < BK_GLYPH_N; i++) {
                const BkGlyph& g = L.m[s].g[i];
                uint32_t eind = g.off + (uint32_t)g.w * g.h;
                if (eind > mx) mx = eind;
            }
            dlen[s] = (mx + 1) / 2;
            totaal += 4 + BK_GLYPH_N * 9 + dlen[s];
        }
        _http.sendHeader("Cache-Control", "no-cache");
        _http.setContentLength(totaal);
        _http.send(200, "application/octet-stream", "");
        WiFiClient cl = _http.client();
        bool ok = true;
        auto schrijf = [&](const uint8_t* p, size_t n) {
            unsigned long t0 = millis();
            while (ok && n) {
                size_t w = cl.write(p, n > 1024 ? 1024 : n);
                if (w == 0) {
                    if (!cl.connected() || millis() - t0 > 8000UL) { ok = false; break; }
                    delay(2); continue;
                }
                p += w; n -= w; t0 = millis();
            }
        };
        uint8_t kop[6] = {'B', 'K', 'F', '1', (uint8_t)f, (uint8_t)BK_GLYPH_N};
        schrijf(kop, 6);
        for (int s = 0; s < 4 && ok; s++) {
            uint8_t b4[4] = {(uint8_t)dlen[s], (uint8_t)(dlen[s] >> 8), (uint8_t)(dlen[s] >> 16), (uint8_t)(dlen[s] >> 24)};
            schrijf(b4, 4);
            uint8_t gb[BK_GLYPH_N * 9];
            for (int i = 0; i < BK_GLYPH_N; i++) {
                const BkGlyph& g = L.m[s].g[i];
                uint8_t* q = gb + i * 9;
                q[0] = g.adv; q[1] = g.xo; q[2] = g.yo; q[3] = g.w; q[4] = g.h;
                q[5] = (uint8_t)g.off; q[6] = (uint8_t)(g.off >> 8); q[7] = (uint8_t)(g.off >> 16); q[8] = (uint8_t)(g.off >> 24);
            }
            schrijf(gb, sizeof(gb));
            uint8_t tmp[512];   // flash → RAM in stukjes (veilig voor de WiFi-stack)
            for (uint32_t o = 0; o < dlen[s] && ok; o += sizeof(tmp)) {
                uint32_t k = min((uint32_t)sizeof(tmp), dlen[s] - o);
                memcpy_P(tmp, L.m[s].d + o, k);
                schrijf(tmp, k);
            }
        }
#else
        _http.send(404, "text/plain", "geen lettertypen op dit platform");
#endif
    });

    // Diagnose (platte tekst): toestand van netwerk, mDNS, Bluetooth en de laatste herstart
    _http.on("/status", HTTP_GET, []() {
        bkos_spoor("http:/status");
        String s = "BKOS status\nversie: "; s += BKOS_NUI_VERSIE;
        s += "\nin bedrijf: "; s += (unsigned long)(millis() / 1000UL); s += " s\n";
        s += "laatste reset: "; s += (int)esp_reset_reason(); s += " ("; s += slaap_laatste_onverwachte_reset(); s += ")\n";
        s += "heap vrij: "; s += ESP.getFreeHeap(); s += " (laagste "; s += ESP.getMinFreeHeap(); s += ")\n";
        s += "wifi: status "; s += (int)WiFi.status();
        s += ", ssid "; s += WiFi.SSID(); s += ", ip "; s += WiFi.localIP().toString();
        s += ", rssi "; s += WiFi.RSSI(); s += "\n";
        s += "hotspot: "; s += wifi_hotspot_actief() ? "aan" : "uit";
        s += ", ap-ip "; s += WiFi.softAPIP().toString(); s += ", clients "; s += WiFi.softAPgetStationNum(); s += "\n";
        s += "bluetooth-app: "; s += ble_app_status(); s += "\n";
        s += "pinbewaking: zwart "; s += pin_bewaking_zwart_aantal(); s += ", wachtend "; s += pin_bewaking_geblokkeerd_aantal(); s += "\n";
        s += "spoor voor laatste herstart: "; s += bkos_spoor_vorig()[0] ? bkos_spoor_vorig() : "(onbekend)";
        s += ", min. vrije loopstack toen: "; s += (unsigned long)bkos_stack_min_vorig(); s += " B\n";
        s += "vrije loopstack nu: "; s += (unsigned long)uxTaskGetStackHighWaterMark(NULL); s += " B, vrij intern RAM: ";
        s += (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL); s += " B (min "; s += (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL); s += ")\n";
        s += "dns: "; s += (unsigned long)dns_veilig_vragen(); s += " opvragingen via lwIP-taak, "; s += (unsigned long)dns_veilig_te_laat(); s += " te late antwoorden weggegooid\n";
        bkos_diag_tekst(s);
        _http.send(200, "text/plain; charset=utf-8", s);
    });

    // Spraakbediening aan boord (Siri "URL-inhoud ophalen"): /smarthome?zin=lampen%20salon%20rood&k=<sleutel>,
    // of POST met JSON {"zin":"…","k":"…"}. c= (fase 1) mag ook. Uit zolang CONFIG → TOEGANG → SMARTHOME uit staat.
    _http.on("/smarthome", HTTP_ANY, []() {
        bkos_spoor("http:/smarthome");
        char zin[121], k[40], t[128];
        String a = _http.hasArg("zin") ? _http.arg("zin") : _http.arg("c");
        strncpy(zin, a.c_str(), sizeof(zin)); zin[sizeof(zin) - 1] = 0;
        a = _http.arg("k");
        strncpy(k, a.c_str(), sizeof(k)); k[sizeof(k) - 1] = 0;
        if (_http.hasArg("plain")) {   // JSON-body
            a = _http.arg("plain");
            if (!zin[0]) shz_json_veld(a.c_str(), "zin", zin, sizeof(zin));
            if (!k[0])   shz_json_veld(a.c_str(), "k", k, sizeof(k));
        }
        int code = 403;
        if (!smarthome_is_aan()) snprintf(t, sizeof(t), "Smarthome staat uit op de boordcomputer.");
        else if (!smarthome_sleutel_ok(k)) snprintf(t, sizeof(t), "Sleutel klopt niet.");
        else code = smarthome_opdracht(zin, "lokaal", t, sizeof(t));
        _http.send(code, "text/plain; charset=utf-8", t);
    });

    // Bootkeuze: via bkos.local alle computers in het netwerk, via <scheepsnaam>.local alleen de
    // computers van die boot, via het IP-adres alle (zonder automatisch keuzevenster).
    _http.on("/boten", HTTP_GET, []() {
        bkos_spoor("http:/boten");
        String eigen = info_boot_naam();
        if (eigen.length() == 0) eigen = "BKOS";
        String host = _http.hostHeader(); host.toLowerCase();
        int dp = host.indexOf(':'); if (dp >= 0) host = host.substring(0, dp);
        char eigen_bid[32]; bkos_eigen_bid(eigen_bid, sizeof(eigen_bid));
        String via = "ip";
        if (host == "bkos.local") via = "bkos";
        else if (eigen_bid[0] && host == String(eigen_bid) + ".local") via = "boot";
        String s = "{\"eigen\":\""; s += _wa_json_escape(eigen);
        s += "\",\"comp\":\""; s += _wa_json_escape(String(net_eigen_naam));
        s += "\",\"bid\":\""; s += _wa_json_escape(String(eigen_bid));
        s += "\",\"master\":"; s += (net_modus == NET_MASTER || net_modus == NET_STANDALONE) ? "true" : "false";
        s += ",\"via\":\""; s += via; s += "\",\"boten\":[";
        int n = bkos_boten_aantal(), k = 0;
        for (int i = 0; i < n; i++) {
            char boot[28], comp[NET_NAAM_LEN], bid[32], ip[20]; bool master;
            bkos_comp_info(i, boot, sizeof(boot), comp, sizeof(comp), bid, sizeof(bid), &master, ip, sizeof(ip));
            if (via == "boot" && strcmp(bid, eigen_bid) != 0) continue;   // alleen computers van deze boot
            if (k++) s += ',';
            s += "{\"naam\":\""; s += _wa_json_escape(String(boot));
            s += "\",\"comp\":\""; s += _wa_json_escape(String(comp));
            s += "\",\"bid\":\""; s += _wa_json_escape(String(bid));
            s += "\",\"master\":"; s += master ? "true" : "false";
            s += ",\"ip\":\""; s += ip; s += "\"}";
        }
        s += "]}";
        _http.send(200, "application/json", s);
    });

    // ─── Openbaar (geen PIN): boot/eigenaar-info + "iets is los"-berichtje ───
    // Bewust een zeer beperkte publieke set — verder vereist alles dezelfde
    // PIN als het CONFIG-scherm (zie _pin_ok/pin_lezen_pub hierboven).
    _http.on("/info/publiek", HTTP_GET, []() {
        bkos_spoor("http:/info/publiek");
        String s = "{\"boot\":\"";     s += info_boot_naam();
        s += "\",\"type\":\"";         s += info_boot_type();
        s += "\",\"eigenaar\":\"";     s += info_eigenaar_naam();
        s += "\"}";
        _http.send(200, "application/json", s);
    });

    _http.on("/bericht/lijst", HTTP_GET, []() {
        bkos_spoor("http:/bericht/lijst");
        String s = "{\"presets\":[";
        for (int i = 0; i < BERICHT_AANTAL; i++) {
            if (i) s += ',';
            s += "\""; s += bericht_preset[i]; s += "\"";
        }
        s += "],\"aan\":"; s += melding_aan ? "true" : "false";
        s += '}';
        _http.send(200, "application/json", s);
    });

    // Naam + telefoonnummer van de afzender zijn verplicht (server-side
    // afgedwongen, niet alleen client-side) — zie bericht.h. Ratelimiet en
    // afzender-onthouden zijn MAC-gebonden (mac_record.h) — een client-side/
    // localStorage-teller is triviaal te omzeilen door de opslag te wissen,
    // dat beschermt niet tegen een "grapjas" die wil spammen.
    _http.on("/bericht/verzend", HTTP_POST, []() {
        bkos_spoor("http:/bericht/verzend");
        String naam = _http.arg("naam"); naam.trim();
        String tel  = _http.arg("tel");  tel.trim();
        if (naam.length() == 0 || tel.length() == 0) {
            _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"afzender\"}"); return;
        }
        if ((int)naam.length() > BERICHT_AFZ_NAAM_LEN - 1) naam = naam.substring(0, BERICHT_AFZ_NAAM_LEN - 1);
        if ((int)tel.length()  > BERICHT_AFZ_TEL_LEN - 1)  tel  = tel.substring(0, BERICHT_AFZ_TEL_LEN - 1);

        uint8_t mac[6];
        bool heeft_mac = wifi_mac_voor_ip(_http.client().remoteIP(), mac);
        if (heeft_mac) {
            bool ingelogd = _pin_ok(_http.arg("pin"));
            uint32_t wacht_sec = 0;
            if (!mac_record_bericht_toegestaan(mac, ingelogd, &wacht_sec)) {
                String r = "{\"ok\":false,\"reden\":\"limiet\",\"wachtSec\":"; r += wacht_sec; r += "}";
                _http.send(429, "application/json", r); return;
            }
        }

        String vrij = _http.arg("tekst"); vrij.trim();
        if (vrij.length() > 0) {
            bericht_verzend_vrij(vrij.c_str(), naam.c_str(), tel.c_str());
        } else {
            int idx = _http.arg("idx").toInt();
            if (idx < 0 || idx >= BERICHT_AANTAL) { _http.send(400, "application/json", "{\"ok\":false}"); return; }
            bericht_verzend(idx, naam.c_str(), tel.c_str());
        }
        if (heeft_mac) mac_record_bericht_registreer(mac, naam.c_str(), tel.c_str());
        _http.send(200, "application/json", "{\"ok\":true}");
    });

    // Eerder onthouden naam/telefoon voor dit MAC-adres (indien bekend) —
    // vult het formulier alvast in zodat iemand die eerder al eens een
    // bericht stuurde dit niet opnieuw hoeft te typen, ook op een ander
    // apparaat/browser dan de vorige keer (localStorage dekt alleen "zelfde
    // browser").
    _http.on("/bericht/afzender", HTTP_GET, []() {
        bkos_spoor("http:/bericht/afzender");
        uint8_t mac[6];
        char naam[BERICHT_AFZ_NAAM_LEN] = "", tel[BERICHT_AFZ_TEL_LEN] = "";
        if (wifi_mac_voor_ip(_http.client().remoteIP(), mac))
            mac_record_afzender_ophalen(mac, naam, sizeof(naam), tel, sizeof(tel));
        String s = "{\"naam\":\""; s += naam; s += "\",\"tel\":\""; s += tel; s += "\"}";
        _http.send(200, "application/json", s);
    });

    // ─── Noodgevallen: aparte, vaste knoppenset — naam/telefoon hier BEWUST
    // optioneel (zie bericht.h). "alleenAnker" laat de webapp zelf al de knop
    // verbergen die buiten die modus niet van toepassing is; de server
    // controleert dat bovendien zelf nogmaals bij het versturen.
    _http.on("/bericht/nood/lijst", HTTP_GET, []() {
        bkos_spoor("http:/bericht/nood/lijst");
        String s = "{\"presets\":[";
        for (int i = 0; i < BERICHT_NOOD_AANTAL; i++) {
            if (i) s += ',';
            s += "{\"tekst\":\""; s += bericht_nood_preset[i];
            s += "\",\"alleenAnker\":"; s += bericht_nood_alleen_anker[i] ? "true" : "false";
            s += '}';
        }
        s += "],\"anker\":"; s += (vaar_modus == MODE_ANKER) ? "true" : "false";
        s += '}';
        _http.send(200, "application/json", s);
    });

    _http.on("/bericht/nood/verzend", HTTP_POST, []() {
        bkos_spoor("http:/bericht/nood/verzend");
        int idx = _http.arg("idx").toInt();
        if (idx < 0 || idx >= BERICHT_NOOD_AANTAL) { _http.send(400, "application/json", "{\"ok\":false}"); return; }
        if (bericht_nood_alleen_anker[idx] && vaar_modus != MODE_ANKER) {
            _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"modus\"}"); return;
        }
        String naam = _http.arg("naam"); naam.trim();
        String tel  = _http.arg("tel");  tel.trim();
        if ((int)naam.length() > BERICHT_AFZ_NAAM_LEN - 1) naam = naam.substring(0, BERICHT_AFZ_NAAM_LEN - 1);
        if ((int)tel.length()  > BERICHT_AFZ_TEL_LEN - 1)  tel  = tel.substring(0, BERICHT_AFZ_TEL_LEN - 1);
        bericht_verzend_nood(idx, naam.c_str(), tel.c_str());
        _nood_ip = _http.client().remoteIP(); _nood_ms = millis(); _nood_idx = idx;
        _http.send(200, "application/json", "{\"ok\":true}");
    });

    // Nazending: het noodbericht ging direct weg; daarna vraagt de webapp alsnog naam/telefoon.
    // Alleen voor hetzelfde toestel dat het noodbericht stuurde, binnen 15 minuten en maar één
    // keer — zo kan deze route niet misbruikt worden om los alarmberichten te versturen.
    _http.on("/bericht/nood/afzender", HTTP_POST, []() {
        bkos_spoor("http:/bericht/nood/afzender");
        int idx = _http.arg("idx").toInt();
        String naam = _http.arg("naam"); naam.trim();
        String tel  = _http.arg("tel");  tel.trim();
        if (naam.length() == 0 || tel.length() == 0) { _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"afzender\"}"); return; }
        if (_nood_idx < 0 || idx != _nood_idx || !(_http.client().remoteIP() == _nood_ip) || millis() - _nood_ms > 15UL * 60UL * 1000UL) {
            _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"verlopen\"}"); return;
        }
        if ((int)naam.length() > BERICHT_AFZ_NAAM_LEN - 1) naam = naam.substring(0, BERICHT_AFZ_NAAM_LEN - 1);
        if ((int)tel.length()  > BERICHT_AFZ_TEL_LEN - 1)  tel  = tel.substring(0, BERICHT_AFZ_TEL_LEN - 1);
        bericht_nood_afzender_na(idx, naam.c_str(), tel.c_str());
        _nood_idx = -1;
        uint8_t mac[6];
        if (wifi_mac_voor_ip(_http.client().remoteIP(), mac)) mac_record_bericht_registreer(mac, naam.c_str(), tel.c_str());
        _http.send(200, "application/json", "{\"ok\":true}");
    });

    // Losse PIN-verificatie (geen websocket nodig) — gebruikt door beide
    // webpagina's om een uit localStorage teruggehaalde PIN in de achtergrond
    // te bevestigen (of net zo stil weer te vergeten als 'm niet meer klopt).
    _http.on("/verify", HTTP_POST, []() {
        bkos_spoor("http:/verify");
        int niveau = _pin_niveau_van(_http.arg("pin"));
        String s = "{\"ok\":"; s += (niveau > NIVEAU_GEEN) ? "true" : "false";
        s += ",\"niveau\":"; s += niveau;
        if (_pin_status == PINSTAT_ZWART) s += ",\"zwart\":true";
        else if (_pin_status == PINSTAT_WACHT) { s += ",\"wacht\":"; s += _pin_wacht; }
        s += '}';
        _http.send(200, "application/json", s);
    });

    // ─── HAVEN-fotobeheer ───────────────────────────────────────────────────
    _http.on("/fotos", HTTP_GET, []() {
        bkos_spoor("http:/fotos");
#if WEBAPP_GZIP
        _http.sendHeader("Content-Encoding", "gzip");
        _http.send_P(200, "text/html; charset=utf-8", (PGM_P)WEBAPP_HAVEN_HTML_GZ, WEBAPP_HAVEN_HTML_GZ_LEN);
#else
        _http.send_P(200, "text/html; charset=utf-8", WEBAPP_HAVEN_HTML);
#endif
    });

    _http.on("/fotos/info", HTTP_GET, []() {
        bkos_spoor("http:/fotos/info");
        int w, h; haven_doel_afmeting(&w, &h);
        String s = "{\"w\":"; s += w;
        s += ",\"h\":"; s += h;
        s += ",\"vrij\":"; s += (uint32_t)haven_spiffs_vrij();
        s += ",\"aantal\":"; s += haven_gebruikersfoto_aantal();
        s += ",\"maxAantal\":"; s += HAVEN_USER_FOTO_MAX;
        s += ",\"maxBytes\":"; s += (uint32_t)HAV_UPLOAD_MAX_BYTES;
        s += '}';
        _http.send(200, "application/json", s);
    });

    _http.on("/fotos/lijst", HTTP_GET, []() {
        bkos_spoor("http:/fotos/lijst");
        int n = haven_gebruikersfoto_aantal();
        String s = "{\"fotos\":[";
        for (int i = 0; i < n; i++) {
            char naam[24];
            if (!haven_gebruikersfoto_naam(i, naam, sizeof(naam))) continue;
            if (i) s += ',';
            s += "{\"naam\":\""; s += naam;
            s += "\",\"bytes\":"; s += (uint32_t)haven_gebruikersfoto_grootte(i);
            s += '}';
        }
        s += "]}";
        _http.send(200, "application/json", s);
    });

    // Ruwe fotobytes — gebruikt door de webpagina om een thumbnail te tonen
    // (<img src="/fotos/foto?naam=...">). `naam` wordt tegen de bekende lijst
    // gevalideerd i.p.v. blind geopend, zodat dit geen willekeurig SPIFFS-
    // bestand kan lekken.
    _http.on("/fotos/foto", HTTP_GET, []() {
        bkos_spoor("http:/fotos/foto");
        String naam = _http.arg("naam");
        int n = haven_gebruikersfoto_aantal();
        bool geldig = false;
        for (int i = 0; i < n; i++) {
            char bekend[24];
            if (haven_gebruikersfoto_naam(i, bekend, sizeof(bekend)) && naam.equals(bekend)) { geldig = true; break; }
        }
        if (!geldig) { _http.send(404, "text/plain", "niet gevonden"); return; }
        File f = SPIFFS.open(naam, "r");
        if (!f) { _http.send(404, "text/plain", "niet gevonden"); return; }
        _http.streamFile(f, "image/jpeg");
        f.close();
    });

    _http.on("/fotos/verwijder", HTTP_POST, []() {
        bkos_spoor("http:/fotos/verwijder");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false}"); return; }
        bool ok = haven_gebruikersfoto_verwijderen(_http.arg("naam").c_str());
        _http.send(200, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
    });

    // Upload: PIN via de query-string (dus al bekend vóórdat de multipart-body
    // begint te streamen) — het bestand zelf komt binnen via de losse
    // upload-handler hieronder, in kleine binaire stukjes (HTTPUpload.buf).
    // BELANGRIJK: niet via _http.arg("plain") lezen voor binaire data — die
    // pakt de body op als null-getermineerde String, en JPEG-bytes bevatten
    // vrijwel altijd losse 0x00-bytes, wat de foto stilletjes zou afkappen.
    _http.on("/fotos/upload", HTTP_POST,
        []() {  // aangeroepen zodra de volledige body binnen is
            if (!_hav_pin_ok)      { _http.send(403, "application/json", "{\"ok\":false,\"reden\":\"pin\"}");    return; }
            if (_hav_te_groot)     { _http.send(413, "application/json", "{\"ok\":false,\"reden\":\"groot\"}");  return; }
            char naam[24] = "";
            char reden[16] = "";
            bool opgeslagen = _hav_upload_len > 0 &&
                haven_gebruikersfoto_opslaan(_hav_upload_buf, _hav_upload_len, naam, sizeof(naam), reden, sizeof(reden));
            if (opgeslagen) {
                _http.send(200, "application/json", String("{\"ok\":true,\"naam\":\"") + naam + "\"}");
            } else {
                if (!reden[0]) strncpy(reden, "leeg", sizeof(reden) - 1);
                _http.send(400, "application/json", String("{\"ok\":false,\"reden\":\"") + reden + "\"}");
            }
        },
        []() {  // upload-handler: meerdere keren aangeroepen tijdens het streamen
            HTTPUpload& up = _http.upload();
            if (up.status == UPLOAD_FILE_START) {
                _hav_upload_len = 0;
                _hav_te_groot   = false;
                _hav_pin_ok     = _pin_eigenaar(_http.arg("pin"));
            } else if (up.status == UPLOAD_FILE_WRITE) {
                if (!_hav_pin_ok || _hav_te_groot) return;  // al afgekeurd: chunks negeren, geen zinloos werk
                if (_hav_upload_len + up.currentSize > HAV_UPLOAD_MAX_BYTES) {
                    _hav_te_groot = true;  // rest van de stream negeren
                    return;
                }
                if (_hav_upload_len + up.currentSize > _hav_upload_cap) {
                    size_t nieuwe_cap = _hav_upload_cap ? _hav_upload_cap * 2 : 16384;
                    if (nieuwe_cap < _hav_upload_len + up.currentSize) nieuwe_cap = _hav_upload_len + up.currentSize;
                    uint8_t* nieuw = (uint8_t*)realloc(_hav_upload_buf, nieuwe_cap);
                    if (!nieuw) { _hav_te_groot = true; return; }  // heap-tekort: als "te groot" behandelen
                    _hav_upload_buf = nieuw;
                    _hav_upload_cap = nieuwe_cap;
                }
                memcpy(_hav_upload_buf + _hav_upload_len, up.buf, up.currentSize);
                _hav_upload_len += up.currentSize;
            }
            // UPLOAD_FILE_END/UPLOAD_FILE_ABORTED: niets te doen, de bovenste
            // handler rondt af zodra de body helemaal binnen is.
        });

    // ─── Webapp-achtergrondfoto's ────────────────────────────────────────────
    _http.on("/achtergrond/info", HTTP_GET, []() {
        bkos_spoor("http:/achtergrond/info");
        String s = "{\"liggend\":"; s += SPIFFS.exists(_ag_pad(true))  ? "true" : "false";
        s += ",\"staand\":";        s += SPIFFS.exists(_ag_pad(false)) ? "true" : "false";
        s += ",\"maxBytes\":"; s += (uint32_t)ACHTERGROND_MAX_BYTES;
        s += '}';
        _http.send(200, "application/json", s);
    });

    _http.on("/achtergrond/foto", HTTP_GET, []() {
        bkos_spoor("http:/achtergrond/foto");
        bool liggend = !_http.arg("slot").equals("staand");
        const char* pad = _ag_pad(liggend);
        if (!SPIFFS.exists(pad)) { _http.send(404, "text/plain", "niet gevonden"); return; }
        File f = SPIFFS.open(pad, "r");
        if (!f) { _http.send(404, "text/plain", "niet gevonden"); return; }
        _http.streamFile(f, "image/jpeg");
        f.close();
    });

    _http.on("/achtergrond/verwijder", HTTP_POST, []() {
        bkos_spoor("http:/achtergrond/verwijder");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false}"); return; }
        bool liggend = !_http.arg("slot").equals("staand");
        SPIFFS.remove(_ag_pad(liggend));
        _http.send(200, "application/json", "{\"ok\":true}");
    });

    _http.on("/achtergrond/upload", HTTP_POST,
        []() {  // aangeroepen zodra de volledige body binnen is
            if (!_ag_pin_ok)  { _http.send(403, "application/json", "{\"ok\":false,\"reden\":\"pin\"}");   return; }
            if (_ag_te_groot) { _http.send(413, "application/json", "{\"ok\":false,\"reden\":\"groot\"}"); return; }
            if (_ag_upload_len == 0) { _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"leeg\"}"); return; }
            // Vrije-ruimte precheck vóórdat er geschreven wordt — ontbrak
            // hiervoor, waardoor een te-krappe SPIFFS-partitie een stille
            // schrijffout gaf i.p.v. een duidelijke reden (zie ook
            // haven_gebruikersfoto_opslaan() voor hetzelfde patroon).
            if (haven_spiffs_vrij() < _ag_upload_len + 8192) {
                _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"ruimte\"}"); return;
            }
            // Vaste bestandsnaam per slot: openen in "w" overschrijft de oude
            // foto van datzelfde slot vanzelf, geen aparte verwijderstap nodig.
            // Eenmalige directe herkansing bij een schrijffout — zelfde
            // redenering als _hav_schrijf_probeer() in haven_achtergrond.ino.
            bool ok = _ag_schrijf_probeer() || _ag_schrijf_probeer();
            _http.send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false,\"reden\":\"schrijffout\"}");
        },
        []() {  // upload-handler: meerdere keren aangeroepen tijdens het streamen
            HTTPUpload& up = _http.upload();
            if (up.status == UPLOAD_FILE_START) {
                _ag_upload_len   = 0;
                _ag_te_groot     = false;
                _ag_pin_ok       = _pin_eigenaar(_http.arg("pin"));
                _ag_slot_liggend = !_http.arg("slot").equals("staand");
            } else if (up.status == UPLOAD_FILE_WRITE) {
                if (!_ag_pin_ok || _ag_te_groot) return;
                if (_ag_upload_len + up.currentSize > ACHTERGROND_MAX_BYTES) {
                    _ag_te_groot = true;
                    return;
                }
                if (_ag_upload_len + up.currentSize > _ag_upload_cap) {
                    size_t nieuwe_cap = _ag_upload_cap ? _ag_upload_cap * 2 : 65536;
                    if (nieuwe_cap < _ag_upload_len + up.currentSize) nieuwe_cap = _ag_upload_len + up.currentSize;
                    uint8_t* nieuw = (uint8_t*)realloc(_ag_upload_buf, nieuwe_cap);
                    if (!nieuw) { _ag_te_groot = true; return; }
                    _ag_upload_buf = nieuw;
                    _ag_upload_cap = nieuwe_cap;
                }
                memcpy(_ag_upload_buf + _ag_upload_len, up.buf, up.currentSize);
                _ag_upload_len += up.currentSize;
            }
        });

    // ─── Bestanden-tab (Huis/Boot/IO/Bestanden in de webapp) — eigenaar-only:
    // simpele lijst+verwijderen, mirror van CONFIG → BESTANDEN op het scherm
    // zelf (screen_bestanden.ino), zonder de thumbnails daar (die vereisen een
    // decodeerpas op het apparaat zelf per opgevraagde foto — voor een eerste
    // webversie bewust achterwege gelaten, gewoon naam+grootte).
    _http.on("/bestanden/info", HTTP_GET, []() {
        bkos_spoor("http:/bestanden/info");
        String s = "{\"spiffsVrij\":"; s += (uint32_t)app_spiffs_vrij();
        s += ",\"spiffsTotaal\":"; s += (uint32_t)app_spiffs_totaal();
#if WEBAPP_SD_MOGELIJK
        bool sd = app_sd_aanwezig();
        s += ",\"sdBeschikbaar\":"; s += sd ? F("true") : F("false");
        s += ",\"sdVrij\":"; s += sd ? (uint32_t)app_sd_vrij() : 0;
        s += ",\"sdTotaal\":"; s += sd ? (uint32_t)SD.totalBytes() : 0;
#else
        s += ",\"sdBeschikbaar\":false,\"sdVrij\":0,\"sdTotaal\":0";
#endif
        s += '}';
        _http.send(200, "application/json", s);
    });

    _http.on("/bestanden/lijst", HTTP_GET, []() {
        bkos_spoor("http:/bestanden/lijst");
        bool sd = _http.arg("fs").equals("sd");
        String pad = _http.arg("pad"); if (pad.length() == 0) pad = "/";
#if WEBAPP_SD_MOGELIJK
        if (sd && !app_sd_aanwezig()) { _http.send(200, "application/json", "{\"pad\":\"/\",\"items\":[]}"); return; }
        fs::FS* fsp = sd ? (fs::FS*)&SD : (fs::FS*)&SPIFFS;
#else
        fs::FS* fsp = &SPIFFS;
#endif
        File root = fsp->open(pad, "r");
        String s = "{\"pad\":\""; s += pad; s += "\",\"items\":[";
        bool first = true;
        if (root && root.isDirectory()) {
            File f = root.openNextFile();
            while (f) {
                if (!first) s += ','; first = false;
                s += "{\"naam\":\""; s += _wa_basisnaam(f.name());
                s += "\",\"map\":"; s += f.isDirectory() ? F("true") : F("false");
                s += ",\"bytes\":"; s += (uint32_t)f.size();
                s += '}';
                f = root.openNextFile();
            }
        }
        s += "]}";
        _http.send(200, "application/json", s);
    });

    _http.on("/bestanden/verwijder", HTTP_POST, []() {
        bkos_spoor("http:/bestanden/verwijder");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false}"); return; }
        String pad = _http.arg("pad");
        // Alleen een absoluut pad zonder ".."-segmenten toestaan — geen vrije
        // padtraversal vanaf een door de client opgegeven string.
        if (pad.length() == 0 || pad[0] != '/' || pad.indexOf("..") >= 0) {
            _http.send(400, "application/json", "{\"ok\":false}"); return;
        }
        bool sd = _http.arg("fs").equals("sd");
#if WEBAPP_SD_MOGELIJK
        fs::FS* fsp = sd ? (fs::FS*)&SD : (fs::FS*)&SPIFFS;
#else
        fs::FS* fsp = &SPIFFS;
#endif
        bool ok = fsp->remove(pad);
        _http.send(200, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
    });

    // ─── Instellingen backup: export (download) / import (upload+herstart) ──
    _http.on("/instellingen/export", HTTP_GET, []() {
        bkos_spoor("http:/instellingen/export");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false}"); return; }
        // ?alleen=io -> alleen IO-namen + IO-configuratie (import schrijft alleen de bestanden die in het bestand staan)
        bool alleen_io = _http.arg("alleen") == "io";
        String s = "{\"bkosBackup\":1,"; if (alleen_io) s += "\"alleen\":\"io\",";
        s += "\"boot\":\""; s += _wa_json_escape(info_boot_naam()); s += "\",\"files\":{";
        bool first = true;
        for (size_t i = 0; i < BACKUP_BESTANDEN_N; i++) {
            if (alleen_io && strcmp(BACKUP_BESTANDEN[i], "/io_cfg.csv") != 0 && strcmp(BACKUP_BESTANDEN[i], "/io_namen.csv") != 0) continue;
            if (!SPIFFS.exists(BACKUP_BESTANDEN[i])) continue;
            File f = SPIFFS.open(BACKUP_BESTANDEN[i], "r");
            if (!f) continue;
            String inhoud = f.readString();
            f.close();
            if (!first) s += ','; first = false;
            s += '"'; s += BACKUP_BESTANDEN[i]; s += "\":\"";
            s += _wa_json_escape(inhoud);
            s += '"';
        }
        s += "}}";
        _http.sendHeader("Content-Disposition", alleen_io ? "attachment; filename=\"bkos_io.json\"" : "attachment; filename=\"bkos_backup.json\"");
        _http.send(200, "application/json", s);
    });

    _http.on("/instellingen/import", HTTP_POST, []() {
        bkos_spoor("http:/instellingen/import");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false,\"reden\":\"pin\"}"); return; }
        if (!_http.hasArg("plain")) { _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"leeg\"}"); return; }
        const String& body = _http.arg("plain");
        int filesPos = body.indexOf("\"files\"");
        if (filesPos < 0) { _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"formaat\"}"); return; }
        int geschreven = 0;
        for (size_t i = 0; i < BACKUP_BESTANDEN_N; i++) {
            String zoek = String("\"") + BACKUP_BESTANDEN[i] + "\":\"";
            int p = body.indexOf(zoek, filesPos);
            if (p < 0) continue;
            p += zoek.length();
            String inhoud = _wa_json_unescape(body, p);
            // Helderheid + dimtijd zijn per boordcomputer (elk scherm hangt anders): bij een import uit een
            // ander apparaat de eigen waarden behouden i.p.v. die uit het bestand over te nemen.
            if (strcmp(BACKUP_BESTANDEN[i], "/bkos_config.csv") == 0) inhoud = _wa_config_eigen_helderheid(inhoud);
            File f = SPIFFS.open(BACKUP_BESTANDEN[i], "w");
            if (!f) continue;
            f.print(inhoud);
            f.close();
            geschreven++;
        }
        String s = "{\"ok\":true,\"aantal\":"; s += geschreven; s += "}";
        _http.send(200, "application/json", s);
        // Bijna alle geïmporteerde bestanden worden maar één keer bij opstarten
        // in RAM geladen (state_load/info_laden/paneel_laden/hw_io_cfg_laden/
        // enz.) — een schone herstart is simpeler en betrouwbaarder dan elke
        // module apart opnieuw te laten inlezen. Uitgesteld zodat de HTTP-
        // response de client nog bereikt vóór de herstart.
        _wa_herstart_ms = millis() + 1200;
        _wa_herstart_gepland = true;
    });

    // ─── Foutrapportage: token plakken + aan/uit via de webapp (alleen eigenaar) ──
    // Het token zelf wordt nooit teruggestuurd; status geeft alleen aan/aanwezig.
    _http.on("/foutlog/status", HTTP_GET, []() {
        bkos_spoor("http:/foutlog/status");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false}"); return; }
        String s = "{\"ok\":true,\"aan\":"; s += fout_rapportage ? "true" : "false";
        s += ",\"token\":"; s += fout_log_token_aanwezig() ? "true" : "false"; s += "}";
        _http.send(200, "application/json", s);
    });
    // ─── Updates zonder pincode (alleen eigenaar) ─────────────────────────────────
    _http.on("/updpin/status", HTTP_GET, []() {
        bkos_spoor("http:/updpin/status");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false}"); return; }
        _http.send(200, "application/json", update_zonder_pin ? "{\"ok\":true,\"aan\":true}" : "{\"ok\":true,\"aan\":false}");
    });
    _http.on("/updpin/zet", HTTP_POST, []() {
        bkos_spoor("http:/updpin/zet");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false,\"reden\":\"pin\"}"); return; }
        update_zonder_pin = (_http.arg("aan") == "1");
        state_save();
        _http.send(200, "application/json", "{\"ok\":true}");
    });
    _http.on("/foutlog/instellen", HTTP_POST, []() {
        bkos_spoor("http:/foutlog/instellen");
        if (!_pin_eigenaar(_http.arg("pin"))) { _http.send(403, "application/json", "{\"ok\":false,\"reden\":\"pin\"}"); return; }
        if (_http.hasArg("token")) {
            String t = _http.arg("token"); t.trim();
            if (t.length() < 20 || t.length() > 119) { _http.send(400, "application/json", "{\"ok\":false,\"reden\":\"token-lengte\"}"); return; }
            fout_log_token_zet(t.c_str());
        }
        if (_http.hasArg("aan")) {
            fout_rapportage = (_http.arg("aan") == "1");
            state_save();
        }
        _http.send(200, "application/json", "{\"ok\":true}");
    });

    _http.onNotFound([]() {
        bkos_spoor("http:404");
        _http.sendHeader("Location", "/", true);
        _http.send(302, "text/plain", "");
    });
    _http_handlers_klaar = true;
    _http.begin();
    _http_gestart = true;
}

void webapp_stop() {
    if (!_http_gestart) return;
    _http.close();
    _http_gestart = false;
}

void webapp_loop() {
    if (!_http_gestart) return;
    _http.handleClient();
    if (_wa_herstart_gepland && (long)(millis() - _wa_herstart_ms) >= 0) {
        _wa_herstart_gepland = false;
        ESP.restart();
    }
}

#endif // ESP32
