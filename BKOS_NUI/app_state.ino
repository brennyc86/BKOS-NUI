#include "lettertype.h"   // lettertype_keuze (fnt=)
#include "screen_huisnaam.h"   // hn_*=
#include "app_state.h"
#include "hw_io.h"
#include "io.h"
#include "platform_fs.h"
#include "slaap.h"
#include "wifi.h"
#include "hw_scherm.h"
#include "ui_colors.h"   // custom_palette (PALETTE_CUSTOM, zie screen_kleur)

// Forward declarations voor OTA state (gedeclareerd in ota.ino)
extern bool ota_beta_kanal;
extern bool ota_beta_kanal_geladen;

int   actief_scherm    = SCREEN_MAIN;
int   laatste_hoofdscherm = SCREEN_MAIN;
bool  scherm_bouwen    = true;
byte  vaar_modus       = MODE_HAVEN;
bool  vaarmodus_auto   = false;
byte  licht_instelling = LICHT_UIT;
byte  interieur_modus  = INTERIEUR_AUTO;
bool  ota_push_actief       = false;
bool  updaten               = false;
bool  ota_auto_update       = false;
bool  update_zonder_pin     = false;
int   ota_check_interval_min = 30;  // standaard 30 minuten
int   ota_check_tijd_uur     = 3;   // standaard 03:00 voor dagelijkse check
String klok_tijd       = "--:--";
volatile bool  wifi_verbonden   = false;
bool  dev_lokaal[PANEEL_KNOP_MAX] = {false};
bool  dev_lokaal_huis[HUISPANEEL_KNOP_MAX] = {false};
byte  kleurenschema    = 0;
byte  boot_cat         = 0;
byte  boot_model       = 0;
char  zeilnummer[ZEILNR_LEN] = "";
bool  fout_rapportage       = true;   // standaard aan (sinds frapv=2); uitzetten kan in CONFIG
int   lua_forceer_app       = -1;
int   licht_nav_offset_min  = 0;
int   licht_int_offset_min  = 15;
bool  onthoud_licht_modus   = false;
byte  boot_vaar_modus       = MODE_HAVEN;
byte  boot_licht_instelling = LICHT_AUTO;
bool  boot_vaarmodus_auto   = true;   // standaard alles automatisch (verlichting + modus-wissel)
bool  boot_haven_naar_dashboard = true;  // opstarten in HAVEN/ANKER opent gelijk het HAVEN-dashboard
char  boot_app_id[24]           = "";    // leeg = normale opstart

#define CONFIG_BESTAND "/bkos_config.csv"

// 0.2.261230.7: state_save() wordt bij elke modus-/verlichtingsknop aangeroepen (HAVEN: ALLES AAN/UIT,
// WIT/ROOD). Eerst in het geheugen opbouwen en alleen schrijven als het bestand echt anders wordt: een knop die
// niets aan de bewaarde instellingen verandert, slijt de flash dan niet meer.
struct _StateBuf : public Print {
    char* b = nullptr; size_t n = 0, cap = 0; bool vol = false;
    size_t write(uint8_t c) override { if (n < cap) { b[n++] = (char)c; return 1; } vol = true; return 0; }
};
static void _state_regels(Print& f);
void state_save() {
    static char* buf = nullptr;
    const size_t CAP = 4096;
    if (!buf) buf = (char*)malloc(CAP);   // heap: DRAM-BSS is krap op de classic ESP32
    if (buf) {
        _StateBuf sb; sb.b = buf; sb.cap = CAP;
        _state_regels(sb);
        if (!sb.vol) {
            File oud = SPIFFS.open(CONFIG_BESTAND, "r");
            if (oud) {
                bool gelijk = ((size_t)oud.size() == sb.n);
                char blok[64];
                for (size_t i = 0; gelijk && i < sb.n; ) {
                    size_t m = sb.n - i < sizeof(blok) ? sb.n - i : sizeof(blok);
                    if (oud.read((uint8_t*)blok, m) != m || memcmp(blok, buf + i, m) != 0) gelijk = false;
                    i += m;
                }
                oud.close();
                if (gelijk) return;   // niets veranderd: niet schrijven
            }
            File f = SPIFFS.open(CONFIG_BESTAND, "w");
            if (!f) return;
            f.write((const uint8_t*)buf, sb.n);
            f.close();
            return;
        }
    }
    File f = SPIFFS.open(CONFIG_BESTAND, "w");   // geen buffer: zoals vroeger rechtstreeks
    if (!f) return;
    _state_regels(f);
    f.close();
}

static void _state_regels(Print& f) {
    f.printf("modus=%d\n",   (int)vaar_modus);
    f.printf("modus_auto=%d\n", (int)vaarmodus_auto);
    f.printf("licht=%d\n",   (int)licht_instelling);
    f.printf("intmodus=%d\n",(int)interieur_modus);
    f.printf("helderh=%d\n", tft_helderheid);
    f.printf("draai=%d\n",   tft_gedraaid ? 1 : 0);
    f.printf("fnt=%d\n",     (int)lettertype_keuze);
    f.printf("timer=%ld\n",  scherm_timer);
    f.printf("schema=%d\n",  (int)kleurenschema);
    f.printf("cpbg=%u\n",  custom_palette.bg);
    f.printf("cps1=%u\n",  custom_palette.surface);
    f.printf("cps2=%u\n",  custom_palette.surface2);
    f.printf("cps3=%u\n",  custom_palette.surface3);
    f.printf("cpsb=%u\n",  custom_palette.statusbar);
    f.printf("cptx=%u\n",  custom_palette.text);
    f.printf("cptd=%u\n",  custom_palette.text_dim);
    f.printf("cptk=%u\n",  custom_palette.text_dark);
    f.printf("cpdg=%u\n",  custom_palette.dark_gray);
    f.printf("cpac=%u\n",  custom_palette.accent);
    f.printf("bcat=%d\n",    (int)boot_cat);
    f.printf("bmodel=%d\n",  (int)boot_model);
    f.printf("zeilnr=%s\n",  zeilnummer);
    f.printf("foutrap=%d\n",  (int)fout_rapportage);
    f.printf("frapv=2\n");   // markeert dat foutrap een bewuste keuze is (oudere bestanden: standaard aan)
    f.printf("navoff=%d\n",   licht_nav_offset_min);
    f.printf("intoff=%d\n",   licht_int_offset_min);
    f.printf("onthlicht=%d\n",(int)onthoud_licht_modus);
    f.printf("bootvm=%d\n",  (int)boot_vaar_modus);
    f.printf("bootlt=%d\n",  (int)boot_licht_instelling);
    f.printf("bootam=%d\n",  (int)boot_vaarmodus_auto);
    f.printf("boothvd=%d\n", (int)boot_haven_naar_dashboard);
    f.printf("hn_aan=%d\n", (int)huisnaam_aan);
    f.printf("hn_kl=%u\n",  (unsigned)huisnaam_kleur);
    f.printf("hn_ba=%d\n",  (int)huisnaam_achter_aan);
    f.printf("hn_bg=%u\n",  (unsigned)huisnaam_achter);
    f.printf("hn_fnt=%d\n", (int)huisnaam_fnt);
    f.printf("hn_gr=%d\n",  (int)huisnaam_grootte);
    f.printf("bootapp=%s\n", boot_app_id);
    f.printf("ota_auto=%d\n", (int)ota_auto_update);
    f.printf("updpin=%d\n",   (int)update_zonder_pin);
    f.printf("ota_beta=%d\n", (int)ota_beta_kanal);
    f.printf("ota_int=%d\n",  ota_check_interval_min);
    f.printf("ota_tijd=%d\n", ota_check_tijd_uur);
    f.printf("wifi_open=%d\n", (int)wifi_open_auto);
    f.printf("wifi_loc=%d\n",  (int)wifi_locatie_aan);
    f.printf("wifi_zmin=%d\n", (int)wifi_zoek_min);
    f.printf("wifi_dief=%d\n", (int)wifi_diefstal_melding);
    f.printf("slaap_m=%d\n",  (int)slaap_modus);
    f.printf("slaap_t=%lu\n", (unsigned long)slaap_tijd);
    f.printf("slaap_i=%lu\n", (unsigned long)slaap_interval);
    f.printf("slaap_a=%d\n",  (int)slaap_attiny);
    f.printf("dynpuls=%d\n",  (int)dynamo_puls_min);
    f.printf("tzidx=%d\n",    (int)tijdzone_idx);
    f.printf("tzuur=%d\n",    tijdzone_vast_uur);
    f.printf("held_auto=%d\n", (int)helderheid_auto);
    f.printf("held_dag=%d\n",  held_dag);
    f.printf("held_na=%d\n",   held_nacht_anker);
    f.printf("held_nv=%d\n",   held_nacht_varend);
}

void state_load() {
    vaar_modus            = MODE_HAVEN;
    vaarmodus_auto        = false;
    licht_instelling      = LICHT_AUTO;
    interieur_modus       = INTERIEUR_AUTO;
    tft_helderheid        = 75;
    tft_gedraaid          = false;
    lettertype_keuze      = 0;
    scherm_timer          = 30;
    kleurenschema         = 0;
    custom_palette_reset_default();  // overschreven hieronder als er een opgeslagen eigen kleurpatroon is
    boot_cat              = 0;
    boot_model            = 0;
    zeilnummer[0]         = '\0';
    fout_rapportage       = true;
    update_zonder_pin     = false;
    licht_nav_offset_min  = 0;
    licht_int_offset_min  = 15;
    onthoud_licht_modus   = false;
    boot_vaar_modus       = MODE_HAVEN;
    boot_licht_instelling = LICHT_AUTO;
    boot_vaarmodus_auto   = true;   // standaard alles automatisch (verlichting + modus-wissel)
    boot_haven_naar_dashboard = true;
    boot_app_id[0]        = '\0';
    wifi_open_auto        = false;
    wifi_locatie_aan      = true;
    wifi_zoek_min         = 5;
    wifi_diefstal_melding = false;
    dynamo_puls_min       = 0;
    tijdzone_idx          = 0;   // Midden-Europa (CET/CEST)
    tijdzone_vast_uur     = 0;
    helderheid_auto       = true;
    held_dag              = 100;
    held_nacht_anker      = 50;
    held_nacht_varend     = 25;
    for (int i = 0; i < PANEEL_KNOP_MAX; i++) dev_lokaal[i] = false;
    for (int i = 0; i < HUISPANEEL_KNOP_MAX; i++) dev_lokaal_huis[i] = false;

    if (!SPIFFS.exists(CONFIG_BESTAND)) return;
    File f = SPIFFS.open(CONFIG_BESTAND, "r");
    if (!f) return;

    bool frap_v2 = false, frap_opgeslagen = true;
    while (f.available()) {
        String lijn = f.readStringUntil('\n');
        lijn.trim();
        if (lijn.length() == 0) continue;
        int sep = lijn.indexOf('=');
        if (sep < 1) continue;
        String key = lijn.substring(0, sep);
        String val = lijn.substring(sep + 1);

        if (key == "modus")      vaar_modus       = (byte)val.toInt();
        if (key == "modus_auto") vaarmodus_auto   = (val.toInt() != 0);
        if (key == "licht")   licht_instelling  = (byte)val.toInt();
        if (key == "intmodus") interieur_modus  = (byte)constrain(val.toInt(), 0, 3);
        if (key == "helderh") tft_helderheid    = (int)val.toInt();
        if (key == "draai")   tft_gedraaid      = (val.toInt() != 0);
        if (key == "fnt")     lettertype_zet(val.toInt());
        if (key == "timer")   scherm_timer      = val.toInt();
        if (key == "schema")  kleurenschema     = (byte)val.toInt();
        if (key == "cpbg") custom_palette.bg        = (uint16_t)val.toInt();
        if (key == "cps1") custom_palette.surface    = (uint16_t)val.toInt();
        if (key == "cps2") custom_palette.surface2   = (uint16_t)val.toInt();
        if (key == "cps3") custom_palette.surface3   = (uint16_t)val.toInt();
        if (key == "cpsb") custom_palette.statusbar  = (uint16_t)val.toInt();
        if (key == "cptx") custom_palette.text       = (uint16_t)val.toInt();
        if (key == "cptd") custom_palette.text_dim   = (uint16_t)val.toInt();
        if (key == "cptk") custom_palette.text_dark  = (uint16_t)val.toInt();
        if (key == "cpdg") custom_palette.dark_gray  = (uint16_t)val.toInt();
        if (key == "cpac") custom_palette.accent     = (uint16_t)val.toInt();
        if (key == "bcat")    boot_cat          = (byte)val.toInt();
        if (key == "bmodel")  boot_model        = (byte)val.toInt();
        if (key == "btype") {   // migratie oude 1-staps keuze → categorie+model
            switch (val.toInt()) {
                case 1:  boot_cat = 1; boot_model = 0; break;  // kruizer → motor
                case 2:  boot_cat = 3; boot_model = 1; break;  // strijkijzer → klein-motor/speedboat
                case 3:  boot_cat = 0; boot_model = 2; break;  // catamaran → zeil
                default: boot_cat = 0; boot_model = 0; break;  // zeilboot → zeil/Westerly
            }
        }
        if (key == "zeilnr")  {
            strncpy(zeilnummer, val.c_str(), ZEILNR_LEN - 1);
            zeilnummer[ZEILNR_LEN - 1] = '\0';
        }
        if (key == "foutrap")   frap_opgeslagen      = (val.toInt() != 0);
        if (key == "frapv")     frap_v2              = true;
        if (key == "navoff")    licht_nav_offset_min  = val.toInt();
        if (key == "intoff")    licht_int_offset_min  = val.toInt();
        if (key == "onthlicht") onthoud_licht_modus   = (val.toInt() != 0);
        if (key == "bootvm")    boot_vaar_modus       = (byte)constrain(val.toInt(), 0, 3);
        if (key == "bootlt")    boot_licht_instelling = (byte)constrain(val.toInt(), 0, 2);
        if (key == "bootam")    boot_vaarmodus_auto   = (val.toInt() != 0);
        if (key == "boothvd")   boot_haven_naar_dashboard = (val.toInt() != 0);
        if (key == "hn_aan")    huisnaam_aan        = (val.toInt() != 0);
        if (key == "hn_kl")     huisnaam_kleur      = (uint16_t)val.toInt();
        if (key == "hn_ba")     huisnaam_achter_aan = (val.toInt() != 0);
        if (key == "hn_bg")     huisnaam_achter     = (uint16_t)val.toInt();
        if (key == "hn_fnt")    huisnaam_fnt        = (int8_t)constrain(val.toInt(), -1, 60);
        if (key == "hn_gr")     huisnaam_grootte    = (uint8_t)constrain(val.toInt(), 0, 4);
        if (key == "bootapp")   { strncpy(boot_app_id, val.c_str(), sizeof(boot_app_id) - 1); boot_app_id[sizeof(boot_app_id) - 1] = '\0'; }
        if (key == "ota_auto")  ota_auto_update        = (val.toInt() != 0);
        if (key == "updpin")    update_zonder_pin      = (val.toInt() != 0);
        if (key == "ota_beta")  { ota_beta_kanal = (val.toInt() != 0); ota_beta_kanal_geladen = true; }
        if (key == "ota_int")   ota_check_interval_min = val.toInt();
        if (key == "ota_tijd")  ota_check_tijd_uur     = val.toInt();
        if (key == "wifi_open") wifi_open_auto         = (val.toInt() != 0);
        if (key == "wifi_loc")  wifi_locatie_aan       = (val.toInt() != 0);
        if (key == "wifi_zmin") { int z = val.toInt(); wifi_zoek_min = (z == 1 || z == 10) ? (uint8_t)z : 5; }
        if (key == "wifi_dief") wifi_diefstal_melding  = (val.toInt() != 0);
        // Bereik 0-1 (SLAAP_GEEN/SLAAP_LIGHT) — DEEP(2)/HIBERN(3) uit een oudere
        // firmwareversie vallen hiermee automatisch terug op LIGHT, zie slaap.h
        if (key == "slaap_m")  slaap_modus    = (uint8_t)constrain(val.toInt(), 0, 1);
        if (key == "slaap_t")  slaap_tijd     = (uint32_t)val.toInt();
        if (key == "slaap_i")  slaap_interval = max((uint32_t)10, (uint32_t)val.toInt());
        if (key == "slaap_a")  slaap_attiny   = (val.toInt() != 0);
        if (key == "dynpuls")  dynamo_puls_min = (byte)constrain(val.toInt(), 0, 30);
        if (key == "tzidx")    tijdzone_idx      = (byte)constrain(val.toInt(), 0, TIJDZONE_PRESET_CNT - 1);
        if (key == "tzuur")    tijdzone_vast_uur = constrain(val.toInt(), -12, 14);
        if (key == "held_auto") helderheid_auto   = (val.toInt() != 0);
        if (key == "held_dag")  held_dag          = constrain(val.toInt(), 5, 100);
        if (key == "held_na")   held_nacht_anker  = constrain(val.toInt(), 5, 100);
        if (key == "held_nv")   held_nacht_varend = constrain(val.toInt(), 5, 100);
    }
    f.close();
    // Oudere config (zonder frapv=2) bewaarde foutrap=0 als onbedoeld standaard: die telt niet mee.
    if (frap_v2) fout_rapportage = frap_opgeslagen;

    tijdzone_toepassen();

    // Voorkom volledig donker scherm door verouderde config-waarde (b.v. opgeslagen terwijl scherm uit was)
    if (tft_helderheid < 10) tft_helderheid = 10;

    // Als vaarmodus niet onthouden wordt: de ingestelde opstartwaarden gebruiken
    // i.p.v. de laatst gebruikte stand — "MODUS ONTHOUDEN" bepaalt dus of de
    // laatst gekozen modus/verlichting/AUTO-stand wint, of deze standaardwaarden.
    if (!onthoud_licht_modus) {
        vaar_modus       = boot_vaar_modus;
        licht_instelling = boot_licht_instelling;
        vaarmodus_auto   = boot_vaarmodus_auto;
    }
}
