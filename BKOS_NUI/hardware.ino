#include "io_deel.h"   // io_deel_status_som() — statusbalk bijwerken
#include "instellingen_sync.h"   // inst_gui_loop()
#include "lettertype.h"          // lettertype_actief
#include "hardware.h"
#include "post.h"
#include "screen_post.h"
#include "boot_log.h"
#include "slaap.h"
#include "logboek.h"
#if PLATFORM_ESP32
#include "esp_task_wdt.h"   // hardware-waakhond op de hoofdlus
#include "esp_heap_caps.h"   // heap_caps_malloc_extmem_enable (hw_setup)
#endif
#include "getijdata.h"
#include "screen_main.h"
#include "screen_io.h"
#include "screen_meteo.h"
#include "screen_config.h"
#include "screen_kleur.h"
#include "screen_huisnaam.h"
#include "bkos_online.h"
#include "screen_haven.h"
#include "screen_slot.h"         // slotknop: tik/lang, pincodescherm
#include "lamp_menu.h"          // lang indrukken op een lampgroep: kleur per groep
#include "haven_achtergrond.h"
#include "screen_bestanden.h"
#include "screen_gast.h"
#include "screen_ota.h"
#include "screen_info.h"
#include "screen_apps.h"
#include "screen_calibratie.h"
#include "screen_victron.h"
#include "screen_netwerk.h"
#include "bkos_net.h"
#include "meteo.h"
#include "nav_bar.h"
#include "data_store.h"
#include "app_manager.h"
#include "lua_runtime.h"
#include "fout_log.h"
#include "provider.h"
#include "victron_ble.h"

static bool          vorige_touch        = false;
static bool          touch_verwerkt      = false;
static unsigned long laatste_touch_ms    = 0;
#if SCREEN_SMALL
#define TOUCH_DEBOUNCE_MS  600   // resistive touch: langere debounce
#else
#define TOUCH_DEBOUNCE_MS  320   // minimale tijd tussen twee aparte aanrakingen
#endif
#define LANG_DRUK_MS       700   // minimale tijd voor lang indrukken

static unsigned long touch_start_ms      = 0;
static int           touch_start_x       = -1;
static int           touch_start_y       = -1;
static bool          lang_druk_verwerkt  = false;
static bool          _fs_app_pin_wacht   = false;  // wacht op pincode om een vergrendelde fullscreen-app te sluiten

// Lang indrukken op een fullscreen-app (apps[].volledig_scherm) sluit 'm —
// direct, of pas na de boordcomputer-pincode als de gebruiker de app zelf
// vergrendeld heeft (screen_apps.ino, app_vergrendeld() — de app kan dit
// nooit zelf aanzetten). Dit is de ENIGE uitgang voor zo'n app: alle overige
// navigatie is in de touch-dispatch hierboven uitgeschakeld zolang 'm actief is.
// Niet meer static (app_state.h) — bkos.app.sluiten() (lua_runtime.cpp) roept
// exact dezelfde functie aan, zodat een app-eigen sluitknop géén tweede,
// los beveiligd uitgangspad wordt.
void fs_app_sluiten_aanvragen() {
    if (lua_forceer_app < 0) return;  // geen actieve standalone-app om te sluiten
    if (app_vergrendeld(lua_forceer_app)) {
        _fs_app_pin_wacht = true;
        pin_vereist_tonen();
    } else {
        lua_app_sluiten();
        lua_forceer_app = -1;
        actief_scherm   = laatste_hoofdscherm;
        scherm_bouwen   = true;
    }
}

// Flicker-tolerante aanraking-status: sommige touch-drivers (o.a. GT911) rapporteren
// tijdens een langere, stilliggende aanraking af en toe heel even 'false' (sensor-
// ruis) zonder dat de vinger echt loskomt. Zonder deze marge resetten touch_verwerkt/
// lang_druk_verwerkt/vorige_touch zichzelf bij zo'n dropout, met als zichtbaar gevolg
// dat een ingedrukt gehouden knop herhaaldelijk als nieuwe, losse tik gezien wordt
// (bv. de AUTO-knop die blijft aan/uit klikken) en een lang-indruk de 700ms nooit haalt.
// Alleen de sessie-boekhouding (reset-condities) gebruikt aanraking_vast; de eigenlijke
// tik-afhandeling blijft op de ruwe 'aanraking' gebaseerd.
#define TOUCH_FLICKER_MS 80
static unsigned long touch_los_sinds_ms = 0;  // 0 = nu aangeraakt, of geen dropout bezig

int hw_touch_drag_dy = 0;  // y-delta (touch_start → huidig) vóór elke screen_X_run call

// ─── Dedicated GUI taak (Core 1, hoge prioriteit) ─────────────────────────────
// Verwerkt altijd touch en schermtekenen — ongeacht wat de achtergrondlus doet.
// Background taken (net_loop, data_opslaan) draaien in hw_loop() op lagere prioriteit
// en worden door deze taak gepreempt zodra er een aanraking is of het scherm hertekend
// moet worden.
#if PLATFORM_ESP32
static void _gui_taak(void*) {
    for (;;) {
        bkos_gui_tik();   // waakhond (slaap_diag_loop)
        // Touch en scherm-wake altijd EERST lezen — vóór blokkerende achtergrond-calls
        bkos_gui_spoor("gui:touch");
        ts_gezondheid();   // GT911 elke 5 s pingen, na ±15 s zonder antwoord opnieuw starten (scherm wekt anders niet meer)
        bool aanraking = ts_touched();
        if (aanraking) touch_los_sinds_ms = 0;
        else if (touch_los_sinds_ms == 0) touch_los_sinds_ms = millis();
        bool aanraking_vast = aanraking || (millis() - touch_los_sinds_ms < TOUCH_FLICKER_MS);
        bkos_gui_spoor("gui:tft_loop");
        tft_loop();

        bkos_gui_spoor("gui:io");
        io_loop();
        slot_loop();       // sloten: uitgangen + voeler bewaken (slot.cpp)
        slot_ui_loop();    // slotknop: antwoord van de master op een code (screen_slot.ino)
        bkos_gui_spoor("gui:ntp/ota/post");
        ntp_loop();
        ota_loop();
        post_loop();

        inst_gui_loop();   // instellingen van master/webapp: opslaan + palet + hertekenen (instellingen_sync.h)

        // Scherm (her)bouwen
        if (scherm_bouwen) {
            scherm_bouwen = false;
            sb_basis_geldig = false;   // wordt weer true als dit scherm de gewone statusbalk tekent
            { char gs[24]; snprintf(gs, sizeof(gs), "gui:teken %d", actief_scherm); bkos_gui_spoor(gs); }
            // Onthoud welk van de twee "thuis"-schermen het laatst actief was —
            // de nav bar PANEEL-knop keert daarnaar terug (zie nav_bar_klik()).
            if (actief_scherm == SCREEN_MAIN || actief_scherm == SCREEN_HAVEN) laatste_hoofdscherm = actief_scherm;
            // Alleen resetten als er geen aanraking is — anders vuurt de touch opnieuw
            // zodra de (trage SPI-)redraw klaar is terwijl de vinger nog op het scherm ligt
            if (!aanraking_vast) touch_verwerkt = false;
            // lua_forceer_app heeft voorrang boven scherm-toewijzing
            int app_idx = (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt)
                          ? lua_forceer_app
                          : app_voor_scherm(actief_scherm);
            if (app_idx >= 0) {
                bool is_standalone = (lua_forceer_app >= 0 && app_idx == lua_forceer_app);
                // Volledig scherm: door de app zelf aangevraagd (manifest.json,
                // legitiem app-content — zie app_manager.h). Geen koptekst/
                // navigatiebalk, tenzij de app toon_header expliciet aanzet.
                // sandbox_arg (i.p.v. is_standalone) stuurt lua_app_laden()'s
                // coördinatenruimte: bij fullscreen krijgt de app het VOLLEDIGE
                // scherm (0..TFT_H) i.p.v. alleen het content-gebied.
                bool fs = is_standalone && apps[app_idx].volledig_scherm;
                bool sandbox_arg = is_standalone && !fs;
                static int  lua_geladen_voor    = -1;
                static int  lua_geladen_app     = -1;
                static bool lua_geladen_sandbox = false;
                bool nieuwe_app_geladen = (actief_scherm != lua_geladen_voor || app_idx != lua_geladen_app
                                            || lua_geladen_sandbox != sandbox_arg);
                if (nieuwe_app_geladen) {
                    lua_app_laden(app_idx, sandbox_arg);
                    lua_geladen_voor    = actief_scherm;
                    lua_geladen_app     = app_idx;
                    lua_geladen_sandbox = sandbox_arg;
                }
                if (is_standalone) {
                    if (!fs || apps[app_idx].toon_header) sb_app_teken(apps[app_idx].naam);
                    lua_app_teken(app_idx);
                    if (!fs) nav_bar_teken();
                } else {
                    lua_app_teken(app_idx);
                }
                if (nieuwe_app_geladen) {
                    // Nieuw geopende app: de lang-druk-klok resetten PAS NA het
                    // (mogelijk trage, bv. JPEG-decoderende) eerste tekenen
                    // hierboven — resetten ervóór is niet genoeg, want die
                    // tekentijd loopt binnen dezelfde loop-iteratie gewoon door
                    // vóórdat de lang-druk-check verderop draait, en telt dan al
                    // mee. Zonder deze volgorde kan touch_start_ms bij het
                    // zichtbaar worden van dit scherm de 700ms-drempel al
                    // gepasseerd zijn en sluit een fullscreen-app zichzelf
                    // meteen weer (zag Brendan bij de fotolijst-test).
                    touch_start_ms     = millis();
                    lang_druk_verwerkt = false;
                }
            } else {
                switch (actief_scherm) {
                    case SCREEN_MAIN:    screen_main_teken();   break;
                    case SCREEN_IO:      screen_io_teken();     break;
                    case SCREEN_METEO:   screen_meteo_teken();  break;
                    case SCREEN_CONFIG:  screen_config_teken(); break;
                    case SCREEN_OTA:     screen_ota_teken();    break;
                    case SCREEN_INFO:    screen_info_teken();   break;
                    case SCREEN_WIFI:    screen_wifi_teken();   break;
                    case SCREEN_IO_CFG:  screen_io_cfg_teken(); break;
                    case SCREEN_APPS:       screen_apps_teken();        break;
                    case SCREEN_APPSTORE:   screen_appstore_teken();    break;
                    case SCREEN_CALIBRATIE: screen_calibratie_teken();  break;
                    case SCREEN_VICTRON:    screen_victron_teken();     break;
                    case SCREEN_NETWERK:    screen_netwerk_teken();     break;
                    case SCREEN_MELDING:    screen_melding_teken();     break;
                    case SCREEN_PANEEL:     screen_paneel_teken();      break;
                    case SCREEN_HUISPANEEL: screen_huispaneel_teken();  break;
                    case SCREEN_LAMPEN:     screen_lampen_teken();      break;
                    case SCREEN_KLEUR:      screen_kleur_teken();       break;
                    case SCREEN_HUISNAAM:   screen_huisnaam_teken();    break;
                    case SCREEN_HAVEN:      screen_haven_teken();       break;
                    case SCREEN_BESTANDEN:  screen_bestanden_teken();   break;
                    case SCREEN_GAST:       screen_gast_teken();        break;
                    case SCREEN_BERICHT:    screen_bericht_teken();     break;
                    case SCREEN_BRUG:       screen_brug_teken();        break;
                    case SCREEN_TIJD:       screen_tijd_teken();        break;
                    case SCREEN_POST:       screen_post_teken();        break;
                    case SCREEN_SLOT:       screen_slot_teken();        break;
                    case SCREEN_KAMERPANEEL: screen_kamerpaneel_teken(); break;
                    case SCREEN_LOGBOEK:    screen_logboek_teken();     break;
                    case SCREEN_LUA_APP:
                        lua_forceer_app = -1;
                        actief_scherm   = SCREEN_APPS;
                        screen_apps_teken();
                        break;
                }
            }
            if (slot_pin_wacht) pin_overlay_herteken();   // pincodescherm van een slot blijft bovenop
            tft_flush(true);   // dubbele buffering (indien actief): volledige hertekening direct tonen
        } else if (sb_ververs_nodig) {
            // 0.2.261231.1: alleen statusbalk-iconen/klok veranderd → die op hun plek, niet het hele scherm
            sb_ververs_nodig = false;
            if (sb_ververs()) tft_flush(false); else scherm_bouwen = true;
        } else {
            sb_klok_tik();   // nieuwe minuut: alleen het klokvenster
        }

        // Nieuwe aanraking: reset verwerkt-vlag + begin lang-druk tracking
        if (aanraking_vast && !vorige_touch) {
            touch_verwerkt      = false;
            touch_start_ms      = millis();
            touch_start_x       = ts_x;
            touch_start_y       = ts_y;
            lang_druk_verwerkt  = false;
        }
        if (!aanraking_vast) lang_druk_verwerkt = false;
        // Uitgestelde tik op een lampgroep (lamp_menu.h): pas bij loslaten schakelen
        if (!aanraking_vast && vorige_touch) lamp_tik_los(ts_x - touch_start_x, ts_y - touch_start_y);
        if (!aanraking_vast && vorige_touch) slot_tik_los(ts_x - touch_start_x, ts_y - touch_start_y);   // slotknop

        // Lang indrukken detectie (vóór debounce verwerking)
        if (aanraking_vast && !lang_druk_verwerkt &&
            millis() - touch_start_ms >= LANG_DRUK_MS) {
            if (slot_lang_indruk()) {   // slotknop lang ingedrukt: overzicht van alle sloten
                lang_druk_verwerkt = true;
                touch_verwerkt     = true;
            } else if (actief_scherm == SCREEN_HAVEN) {
                lang_druk_verwerkt = true;
                touch_verwerkt     = true;
                lamp_lang_indruk();   // lampgroep-tegel: kleur voor alleen die groep
            } else if (actief_scherm == SCREEN_MAIN) {
                lang_druk_verwerkt = true;
                touch_verwerkt     = true;
                screen_main_lang_indruk(touch_start_x, touch_start_y);
            } else if (actief_scherm == SCREEN_APPSTORE) {
                lang_druk_verwerkt = true;
                touch_verwerkt     = true;
                screen_appstore_lang_indruk(touch_start_x, touch_start_y);
            } else if (actief_scherm == SCREEN_LUA_APP && lua_forceer_app >= 0 &&
                       lua_forceer_app < apps_cnt && apps[lua_forceer_app].volledig_scherm) {
                lang_druk_verwerkt = true;
                touch_verwerkt     = true;
                fs_app_sluiten_aanvragen();
            }
        }

        // Wake-touch consumeren (eerste touch na donker scherm)
        if (scherm_net_gewekt && aanraking) {
            scherm_net_gewekt = false;
            touch_verwerkt = true;
            laatste_touch_ms = millis();
        } else if (aanraking && !touch_verwerkt) {
            if (millis() - laatste_touch_ms >= TOUCH_DEBOUNCE_MS) {
                touch_verwerkt = true;
                laatste_touch_ms = millis();
                // Fullscreen-app: ALLE aanrakingen gaan rechtstreeks naar de app
                // zelf — geen enkele navigatie-kortweg (nav bar/hoek-sluitknop)
                // werkt dan nog. De enige uitgang is de lang-druk verderop (evt.
                // met de boordcomputer-pincode als de app vergrendeld is) — zolang
                // die pincode-overlay op het scherm staat, gaan tikken daar juist
                // wél naartoe (en NIET naar de app eronder).
                if (slot_pin_wacht && pin_overlay_actief) {   // pincodescherm van een slot: gaat voor alles
                    slot_pin_run(ts_x, ts_y);
                } else if (_fs_app_pin_wacht && pin_overlay_actief) {
                    if (pin_overlay_run(ts_x, ts_y)) {
                        _fs_app_pin_wacht = false;
                        if (config_ontgrendeld) {
                            config_ontgrendeld = false;
                            lua_app_sluiten();
                            lua_forceer_app = -1;
                            actief_scherm   = laatste_hoofdscherm;
                        }
                        scherm_bouwen = true;
                    }
                } else if (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt &&
                    actief_scherm == SCREEN_LUA_APP && apps[lua_forceer_app].volledig_scherm) {
                    lua_app_run(lua_forceer_app, ts_x, ts_y, true);
                    // Zelfde reden als bij het laden van een nieuwe app
                    // (hierboven): deze aanroep kan zelf traag zijn (een app
                    // die op een tik reageert met een volledige hertekening,
                    // bv. een JPEG-decode) — de lang-druk-klok telt anders
                    // die tekentijd al mee vóórdat de check verderop draait.
                    // Vuurt maar één keer per fysieke touch-down (touch_verwerkt
                    // voorkomt herhaalde dispatch tijdens een ingedrukt gehouden
                    // vinger), dus een bewuste lang-druk blijft gewoon werken.
                    touch_start_ms     = millis();
                    lang_druk_verwerkt = false;
                } else
                {
                    // Universele navigatiebalk: ELKE tik in de balk-zone navigeert,
                    // ongeacht het actieve scherm/app. Geen scherm kan dit blokkeren.
                    if (ts_y >= NAV_Y - 8) {
                        int nav = nav_bar_klik(ts_x, ts_y);
                        if (nav >= 0 && (nav != actief_scherm || lua_forceer_app >= 0)) {
                            lua_app_sluiten();
                            lua_forceer_app = -1;
                            actief_scherm   = (nav == SCREEN_LUA_APP) ? SCREEN_APPS : nav;
                            scherm_bouwen   = true;
                        }
                    } else {
                    int app_idx = (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt)
                                  ? lua_forceer_app
                                  : app_voor_scherm(actief_scherm);
                    if (app_idx >= 0) {
                        bool is_standalone = (lua_forceer_app >= 0 && app_idx == lua_forceer_app);
                        if (is_standalone && ts_y < SB_H && ts_x >= TFT_W - SB_H) {
                            lua_app_sluiten();
                            lua_forceer_app = -1;
                            actief_scherm   = SCREEN_APPS;
                            scherm_bouwen   = true;
                        } else {
                            int nav = nav_bar_klik(ts_x, ts_y);
                            if (nav >= 0 && (nav != actief_scherm || lua_forceer_app >= 0)) {
                                lua_app_sluiten();
                                lua_forceer_app = -1;
                                actief_scherm   = (nav == SCREEN_LUA_APP) ? SCREEN_APPS : nav;
                                scherm_bouwen   = true;
                            } else {
                                lua_app_run(app_idx, ts_x, ts_y, true);
                            }
                        }
                    } else if (sb_paneel_open) {
                        // Uitklap-paneel is open: raak-tik op een rij navigeert,
                        // elders (incl. de nu lege iconenstrook zelf) sluit 'm alleen.
                        int nav = sb_paneel_klik(ts_x, ts_y);
                        sb_paneel_open = false;
                        if (nav >= 0) { actief_scherm = nav; scherm_bouwen = true; }
                        else scherm_bouwen = true;
                    } else if (ts_y < SB_H && ts_x >= SB_ICON_X0 - 4 && ts_x < sb_iconen_eind_x + 4) {
                        // Tik op de statusbalk-iconen (wifi/hotspot/update/alert) -> paneel openen
                        sb_paneel_open = true;
                        sb_paneel_teken();
                    } else if (SB_STATUS_W > 0 && ts_y < SB_H && ts_x >= SB_KLOK_ZWART_X && ts_x < SB_KLOK_X - 6 &&
                               actief_scherm != SCREEN_LUA_APP && actief_scherm != SCREEN_WIFI &&
                               actief_scherm != SCREEN_INFO && actief_scherm != SCREEN_BESTANDEN) {
                        // Vaarmodus / dagfase in de statusbalk aantikken → vaarpaneel
                        actief_scherm = SCREEN_MAIN; scherm_bouwen = true;
                    } else if (ts_y < SB_H && ts_x >= SB_KLOK_X &&
                               actief_scherm != SCREEN_WIFI && actief_scherm != SCREEN_INFO &&
                               actief_scherm != SCREEN_TIJD && actief_scherm != SCREEN_HAVEN &&
                               actief_scherm != SCREEN_BESTANDEN) {
                        // Klok in de statusbalk aantikken → tijd-instelmenu (elk scherm, behalve
                        // WIFI/INFO/HAVEN die deze hoek al voor hun eigen "< TERUG"-knop gebruiken)
                        tijd_scherm_openen();
                    } else {
                        hw_touch_drag_dy = ts_y - touch_start_y;
                    { char gs[24]; snprintf(gs, sizeof(gs), "gui:tik %d", actief_scherm); bkos_gui_spoor(gs); }
                    switch (actief_scherm) {
                            case SCREEN_MAIN:   screen_main_run(ts_x, ts_y, true);   break;
                            case SCREEN_IO:     screen_io_run(ts_x, ts_y, true);     break;
                            case SCREEN_METEO:  screen_meteo_run(ts_x, ts_y, true);  break;
                            case SCREEN_CONFIG: screen_config_run(ts_x, ts_y, true); break;
                            case SCREEN_OTA:    screen_ota_run(ts_x, ts_y, true);    break;
                            case SCREEN_INFO:   screen_info_run(ts_x, ts_y, true);   break;
                            case SCREEN_WIFI:   screen_wifi_run(ts_x, ts_y, true);   break;
                            case SCREEN_IO_CFG:     screen_io_cfg_run(ts_x, ts_y, true);     break;
                            case SCREEN_APPS:       screen_apps_run(ts_x, ts_y, true);       break;
                            case SCREEN_APPSTORE:   screen_appstore_run(ts_x, ts_y, true);   break;
                            case SCREEN_CALIBRATIE: screen_calibratie_run(ts_x, ts_y, true); break;
                            case SCREEN_VICTRON:    screen_victron_run(ts_x, ts_y, true);   break;
                            case SCREEN_NETWERK:    screen_netwerk_run(ts_x, ts_y, true);   break;
                            case SCREEN_MELDING:    screen_melding_run(ts_x, ts_y, true);   break;
                            case SCREEN_PANEEL:     screen_paneel_run(ts_x, ts_y, true);    break;
                            case SCREEN_HUISPANEEL: screen_huispaneel_run(ts_x, ts_y, true); break;
                            case SCREEN_LAMPEN:     screen_lampen_run(ts_x, ts_y, true);    break;
                            case SCREEN_KLEUR:      screen_kleur_run(ts_x, ts_y, true);     break;
                            case SCREEN_HUISNAAM:   screen_huisnaam_run(ts_x, ts_y, true);  break;
                            case SCREEN_HAVEN:      screen_haven_run(ts_x, ts_y, true);     break;
                            case SCREEN_BESTANDEN:  screen_bestanden_run(ts_x, ts_y, true); break;
                            case SCREEN_GAST:       screen_gast_run(ts_x, ts_y, true);      break;
                            case SCREEN_BERICHT:    screen_bericht_run(ts_x, ts_y, true);   break;
                                    case SCREEN_BRUG:       screen_brug_run(ts_x, ts_y, true);      break;
                            case SCREEN_TIJD:       screen_tijd_run(ts_x, ts_y, true);      break;
                            case SCREEN_POST:       screen_post_run(ts_x, ts_y, true);      break;
                            case SCREEN_SLOT:       screen_slot_run(ts_x, ts_y, true);      break;
                            case SCREEN_KAMERPANEEL: screen_kamerpaneel_run(ts_x, ts_y, true); break;
                            case SCREEN_LOGBOEK:    screen_logboek_run(ts_x, ts_y, true);   break;
                        }
                    }
                    }
                }
                bkos_gui_spoor("gui:flush tik");
                tft_flush(false);   // dubbele buffering (indien actief): tik-updates snelheidsbegrensd doorzetten
            } else {
                touch_verwerkt = true;
            }
        }

        // Geen aanraking: periodieke scherm-updates
        if (!aanraking_vast) {
            touch_verwerkt = false;
            bkos_gui_spoor("gui:webtick");   // 0.2.261113.5: anders bleef bij een hang hier het spoor van de vorige ronde staan
            meteo_web_tick();   // webapp: METEO-tab/STROOM-actie uitvoeren in deze (GUI-)taak
            ota_web_tick();     // webapp: firmware-update starten (in deze taak: tekent + flasht)
            int app_upd = (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt)
                          ? lua_forceer_app
                          : app_voor_scherm(actief_scherm);
            if (app_upd >= 0) {
                lua_app_run(app_upd, 0, 0, false);
            } else {
                { char gs[24]; snprintf(gs, sizeof(gs), "gui:periodiek %d", actief_scherm); bkos_gui_spoor(gs); }
                switch (actief_scherm) {
                    case SCREEN_MAIN:       screen_main_run(0, 0, false);       break;
                    case SCREEN_IO:         screen_io_run(0, 0, false);         break;
                    case SCREEN_OTA:        screen_ota_run(0, 0, false);        break;
                    case SCREEN_CALIBRATIE: screen_calibratie_run(0, 0, false); break;
                    case SCREEN_VICTRON:    screen_victron_run(0, 0, false);    break;
                    case SCREEN_BRUG:       screen_brug_run(0, 0, false);       break;
                    case SCREEN_HAVEN:      screen_haven_run(0, 0, false);      break;
                    case SCREEN_BESTANDEN:  screen_bestanden_run(0, 0, false);  break;
                    case SCREEN_APPSTORE:   screen_appstore_run(0, 0, false);   break;
                    case SCREEN_SLOT:       screen_slot_run(0, 0, false);       break;
                    case SCREEN_LOGBOEK:    screen_logboek_run(0, 0, false);    break;
                    default: break;
                }
            }
            bkos_gui_spoor("gui:flush");
            tft_flush(false);   // dubbele buffering (indien actief): periodieke updates snelheidsbegrensd doorzetten
        }

        vorige_touch = aanraking_vast;

        // Yield 5ms zodat de achtergrondlus (hw_loop) kans krijgt te draaien.
        // Bij aanraking of hertekenen wordt de taak daarna meteen hervat.
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
#endif  // PLATFORM_ESP32

static void _splash_teken() {
    tft.fillScreen(C_BG);
    tft_logo(TFT_W / 2 - 100, TFT_H / 2 - 50, 1, C_CYAN);
    tft.setTextSize(2);
    tft.setTextColor(C_TEXT);
    tft.setCursor(TFT_W / 2 - 100, TFT_H / 2 + 40);
    tft.print("BKOS-NUI  ");
    tft.print(BKOS_NUI_VERSIE);
    tft.setTextSize(1);
    tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(TFT_W / 2 - 80, TFT_H / 2 + 62);
    tft.print("Opstarten...");
    // Draait hier nog vóór de GUI-taak bestaat (die normaal flusht) — zonder
    // dit blijft de splash (en alles wat recovery_check()/recovery_menu()
    // daarna tekenen) onzichtbaar in de schaduw-buffer als dubbele buffering
    // aan staat, tot de GUI-taak 'm straks met het hoofdscherm overschrijft.
    tft_flush(true);
}

// ─── Opstart-tijdmeting op de splash ────────────────────────────────────────
// Brendan meldde 75s opstarttijd op de echte boordcomputer (met ATtiny/IO-
// modules) — de bekende, snelle stappen (SPIFFS/scherm/state_load/losse
// config-bestanden) verklaren dat totaal niet. In plaats van te blijven
// gissen: dit overschrijft steeds dezelfde regel op de splash met de
// naam+duur van de zojuist afgeronde stap, zodat een volgende poging zonder
// laptop/kabel meteen laat zien welke stap de 75s daadwerkelijk kost.
// Bewust GEEN BKOS_LOGF/Serial-gebruik hiervoor — Serial ís de IO-bus naar
// de ATtiny (zie platform.h), dus alles wat hier gemeten wordt (mogelijk
// io_boot() zelf) mag die lijn niet aanraken.
// Logt ALTIJD naar boot_log.h (ook zonder splash, bv. bij deep-sleep wake) —
// zie INFO > SYSTEEM > OPSTARTLOG. De op-scherm regel (steeds dezelfde regel
// overschreven, dus alleen de laatst afgeronde stap zichtbaar tijdens het
// opstarten zelf) blijft een extra, optionele live-indicator; de knop in
// SYSTEEM is de betrouwbare manier om alle stappen achteraf te bekijken,
// want een korte stap kan al overschreven zijn vóór iemand 'm afleest.
static unsigned long _boot_stap_vorige_ms = 0;
static void _boot_stap(const char* stap_naam, bool teken_op_scherm) {
    unsigned long nu = millis();
    unsigned long duur = _boot_stap_vorige_ms ? (nu - _boot_stap_vorige_ms) : 0;
    _boot_stap_vorige_ms = nu;
#if PLATFORM_ESP32
    esp_task_wdt_reset();   // 0.2.261209.2: waakhond loopt al tijdens het opstarten (zie hw_setup)
#endif
    boot_log_stap(stap_naam, duur);
    if (!teken_op_scherm) return;
    tft.fillRect(TFT_W / 2 - 100, TFT_H / 2 + 70, 200, 10, C_BG);
    tft.setTextSize(1);
    tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(TFT_W / 2 - 100, TFT_H / 2 + 70);
    tft.print(stap_naam);
    tft.print(": ");
    tft.print(duur);
    tft.print("ms");
    tft_flush(true);
}

// ─── Achtergrond-initialisatie (eenmalig, ná de eerste schermtekening) ─────
// Alles hier is bewust NIET nodig om het hoofdscherm te tonen/bedienen —
// zie de toelichting in hw_setup(). Op ESP32 draait dit op de lage-
// prioriteit achtergrondtaak (hw_loop, Core 1) terwijl de aparte, hogere-
// prioriteit GUI-taak (_gui_taak) het scherm al bedienbaar houdt; op de
// (single-core) Pico gebeurt dit bij de eerste hw_loop()-aanroep, ná de
// eerste schermtekening, dus iets later dan voorheen maar niet trager in
// totaal. `scherm_bouwen = true` aan het einde forceert één herteken-cyclus
// van wat er op dat moment toevallig actief is, voor het geval de gebruiker
// al is doorgetikt naar een scherm dat van hier-geladen data afhangt (bv.
// APPS-iconen, HAVEN-foto's, GAST/BERICHT-schermen).
static void _hw_achtergrond_init_eenmalig() {
    // 0.2.261129.1: elke stap telt als levensteken voor de hoofdlus-bewaker (40 s). Op een grote
    // SPIFFS-partitie (9,5 MB na volledige herinstallatie) duurde deze init 38 s i.p.v. 10 s en
    // herstartte de bewaker het toestel elke minuut — met IO-detectie (lampen knipperen) bij elke start.
    bkos_lus_tik(); logboek_log("init: haven_gebruikersfotos_scannen");
    haven_gebruikersfotos_scannen();  // eigen HAVEN-foto's uit SPIFFS (indien geüpload) — niet nodig voor het paneel zelf
    bkos_lus_tik(); logboek_log("init: data_setup");
    data_setup();       // gestructureerde data-opslag laden
    bkos_lus_tik(); logboek_log("init: meteo_setup");
    meteo_setup();      // laadt NVS-instellingen (snel, geen netwerk)
    bkos_lus_tik(); logboek_log("init: getijdata_init");
    getijdata_init();   // getijdata module klarmaken (SPIFFS al actief)
    bkos_lus_tik(); logboek_log("init: ota_setup");
    ota_setup();        // init OTA (snel)
    bkos_lus_tik(); logboek_log("init: fout_log_setup");
    fout_log_setup();   // laad foutrapportage token uit Preferences
    bkos_lus_tik(); logboek_log("init: post_setup");
    post_setup();       // berichten van de ontwikkelaar (belletje in de statusbalk)
    bkos_lus_tik(); logboek_log("init: slaap_reset_reden_verwerken");
    slaap_reset_reden_verwerken();  // onthoud/meld een eventuele onverwachte herstart
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    bkos_lus_tik(); logboek_log("init: victron_setup");
    victron_setup();        // laad geconfigureerde Victron apparaten, initialiseert BLE, start evt. scan
#endif                      // op core 2.x: BLE-init bij boot overslaan (hangt op Bluedroid) — zie Route A
    bkos_lus_tik(); logboek_log("init: brug_setup");
    brug_setup();           // laad WiFi-brug instellingen (alleen Preferences, geen BLE)
    bkos_lus_tik(); logboek_log("init: app_setup");
    app_setup();            // app-manifesten laden + Lua runtime initialiseren
    bkos_lus_tik(); logboek_log("init: net_setup");
    net_setup();     // laad netwerk config; ESP-NOW init volgt in net_loop()
    bkos_lus_tik(); logboek_log("init: online_setup");
    online_setup();  // bediening via internet (eigen taak; verbindt alleen als ONLINE TOEGANG aan staat)
    bkos_lus_tik(); logboek_log("init: melding_setup");
    melding_setup(); // laad meldingen-config; plant opstartbericht (volgt zodra WiFi op is)
    bkos_lus_tik(); logboek_log("init: pin_eigenaar_migreer");
    pin_eigenaar_migreer();   // oude leesbare hoofdpincode → gezouten hash (vóór gast_laden: die vergelijkt ermee)
    bkos_lus_tik(); logboek_log("init: gast_laden");
    gast_laden();    // laad gasten-pincodes voor de webapp (HUIS/BOOT-toegang)
    bkos_lus_tik(); logboek_log("init: bericht_laden");
    bericht_laden(); // laad preset-berichten aan eigenaar (default = 6 standaardteksten)
    bkos_lus_tik(); logboek_log("init: pin_bewaking_laden");
    pin_bewaking_laden();      // tellers/zwarte lijst foute pincodes
    bkos_lus_tik(); logboek_log("init: mac_record_laden");
    mac_record_laden();        // laad MAC-adres-onthouden-login + afzendergegevens
    bkos_lus_tik(); logboek_log("init: mac_record_limiet_laden");
    mac_record_limiet_laden(); // laad instelbare berichtlimieten (default 20/5/24u)
    bkos_lus_tik(); logboek_log("init: ble_app_setup");
    ble_app_setup();           // BLE-app: instelling + startgarantie lezen (geen BLE-init hier, die start later in een eigen taak)
#if BKOS_REMOTE_ENABLED
    bkos_lus_tik(); logboek_log("init: bkos_client_setup");
    bkos_client_setup(); // WebSocket server (status/besturing, poort 8080) + mDNS
    bkos_lus_tik(); logboek_log("init: webapp_setup");
    webapp_setup();      // HTTP server (afstandsbediening-pagina, poort 80)
#endif
    scherm_bouwen = true;
    boot_log_stap("achtergrond-init klaar", millis() - _boot_stap_vorige_ms);
}

void hw_setup() {
#if PLATFORM_ESP32 && CONFIG_IDF_TARGET_ESP32S3
    // 0.2.261113.1: gewone malloc() vanaf 256 bytes naar het PSRAM (was: pas vanaf 4 KB). Strings, JSON,
    // WebSocket-frames, HTTP-/bestandsbuffers e.d. vraagt de code allemaal met malloc/new aan; dat at het
    // schaarse interne RAM op (logboeken: ±75 KB vrij met webapp, minimum 2-15 KB). WiFi, lwIP, TLS en
    // taakstacks vragen zelf expliciet intern geheugen en houden nu ruimte. Alle vastlopers van 12-13 nov
    // gebeurden met de webapp verbonden, rond een schermwissel/fotowissel.
    // 0.2.261113.2: TERUGGEDRAAID. Met de drempel op 256 B "deed .1 helemaal mis" (Brendan) — vermoedelijk
    // gebruikt code (driver/ISR/DMA) gewone malloc() en heeft die intern geheugen nodig. Niet opnieuw zo
    // breed aanzetten; als het RAM-tekort terugkomt: gericht grote buffers met ps_malloc() verplaatsen.
    bool _extmem = false;
    // 0.2.261130.5: TLS-geheugen (mbedTLS) naar PSRAM, als ALLEREERSTE — vóór de opstart-downloads (weer,
    // getij, update) die tegelijk een TLS-verbinding openen en het interne RAM rond 35-45 s tot 4 KB leegtrokken
    // (mDNS-crash → glory.local/bkos.local weg, waakhond). Alleen mbedTLS, niet malloc in het algemeen.
    online_tls_psram();
#endif
    logboek_begin();       // RTC-staart van de vorige start veiligstellen (zie logboek.h)
    bkos_reset_historie_bij();   // 0.2.261209.2: herstartreden (o.a. spanningsdip) + duur vorige start → NVS, mee in elk rapport
#if PLATFORM_ESP32 && CONFIG_IDF_TARGET_ESP32S3
    logboek_log("geheugen: malloc >= 256 B naar PSRAM: %s | intern vrij %u", _extmem ? "ja" : "NEE",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    {   // 0.2.261208.2: controle geheugen_wrap.cpp — kleine MALLOC_CAP_DEFAULT-aanvragen (GDMA-slot) horen intern
        void* t = heap_caps_calloc(1, 44, MALLOC_CAP_DEFAULT);
        uint32_t a = (uint32_t)(uintptr_t)t;
        logboek_log("geheugen: kleine DEFAULT-aanvraag op 0x%08lx (%s)", (unsigned long)a,
                    (a >= 0x3FC80000UL && a < 0x3FD00000UL) ? "intern" : "PSRAM");
        free(t);
    }
#endif
    test_opties_laden();
    boot_log_reset();
    _boot_stap_vorige_ms = millis();  // startpunt voor de splash-tijdmeting hierboven
    SPIFFS_BEGIN();   // vroeg mounten: tft_setup() leest de scherm-PCLK uit SPIFFS
    tft_setup();
    ts_setup();
    hw_io_setup();
    state_load();
    io_warm_herstel();   // 0.2.261209.2: na een herstart uitgangen + verlichtingsstand van vóór de herstart (RTC) terug
    slot_laden();        // sloten: stand van vóór de herstart (ook na stroomuitval) + namen + toegang — vóór de eerste IO-cyclus
    tft_rotatie_toepassen();  // 180°-instelling toepassen (nu geladen)
    slaap_setup();  // deep sleep wake detectie (na state_load)
    palette_toepassen(kleurenschema);
    tft_helderheid_zet(tft_helderheid);

    // Opstartlogo + herstelmenu in het basislettertype (ORBITRON), tenzij de vorige 2 opstarts niet volledig waren (lettertype.h)
    lettertype_opstart_begin();
    // Splash scherm (overgeslagen bij deep sleep wake voor snellere herstart)
    bool splash = !slaap_was_deep_wake();
    if (splash) {
        _splash_teken();
        _boot_stap("boot tot scherm", true);  // SPIFFS+tft_setup+ts_setup+hw_io_setup+state_load e.d.

        // Herstelmenu: het opstartlogo blijft nu 2s zichtbaar (RC_VENSTER_MS);
        // tikt de gebruiker er in die tijd ergens op, dan volgt een keuzemenu
        // (gewoon opstarten / BKOS verwijderen / update zoeken) met UITSLUITEND
        // scherm+touch+WiFi actief — vóór io_boot(), app_setup(), net_setup()
        // en de rest, zodat een bug daar dit pad niet kan blokkeren. Alleen op
        // een echte boot, niet bij deep-sleep wake.
        if (recovery_check()) {
            recovery_menu();   // blokkerend; keert alleen terug bij "gewoon opstarten"
            _splash_teken();   // herstelmenu overschreef het scherm
        }
#if PLATFORM_ESP32
        // 0.2.261209.2: taak-waakhond al VANAF HIER (na het herstelmenu, dat op de gebruiker wacht). Tot nu toe pas
        // aan het eind van hw_setup: bleef het opstarten hangen (crashrapport versturen, IO, SPIFFS), dan stond
        // het opstartscherm voor altijd stil zonder herstart. _boot_stap() en het rapport voeden hem.
        esp_task_wdt_init(120, true);
        esp_task_wdt_add(NULL);
#endif
        recovery_crashrapport_auto();   // alleen na een waakhond-/crashherstart (zie recovery.ino)
        _splash_teken();
        // Klok resetten: het herstelvenster (2s, of langer bij een bezoek aan
        // het menu) mag niet meetellen bij de hierna gemeten IO-detectieduur.
        _boot_stap_vorige_ms = millis();
    }
    // Pas NU (herstelmenu-venster voorbij) het logboek van de vorige start archiveren — in het herstelmenu
    // was de vorige start dus nog in te zien.
    logboek_roteer();

    // Brendan wil het schakelpaneel zo snel mogelijk bruikbaar hebben (dit IS
    // zijn paneel om alles aan/uit te zetten) — alleen wat daar strikt voor
    // nodig is blijft hier synchroon: IO-detectie (de ATtiny-status/rode
    // melding hoort hierbij), de vaarmodus/verlichting die daaruit volgt, en
    // de kleine, snelle SPIFFS-config die het hoofdscherm meteen goed moet
    // tonen (bootnaam, PANEEL/LAMPEN-namen). Alles wat niet nodig is om het
    // hoofdscherm te tonen en te bedienen (meteo, getij, OTA-check, Victron/
    // BLE, WiFi-brug, Lua-apps, netwerk, webapp/websocket-servers, gasten-
    // pincodes, berichtpresets) schuift naar _hw_achtergrond_init_eenmalig()
    // hieronder, die pas ná de eerste schermtekening draait (via hw_loop()) —
    // op ESP32 letterlijk gelijktijdig met een al bedienbaar scherm, dankzij
    // de aparte GUI-taak op hogere prioriteit (zie _gui_taak hierboven).
    //
    // Elke stap hieronder krijgt zijn EIGEN checkpoint (i.p.v. één lump-som
    // "config geladen") — Brendan meldde dat IO-detectie zelf snel is
    // (~1s) maar dat er daarna nog lang gewacht wordt vóór het paneel
    // bruikbaar is; dit splitst uit welk van deze op zichzelf kleine,
    // lokale SPIFFS-stappen daar verantwoordelijk voor is. Loggen gebeurt
    // altijd (ook zonder splash); op het scherm tonen alleen als splash.
    io_boot();              // BKOSS check + UART IO discovery
    _boot_stap("IO-detectie", splash);
    // Stille eerste inlezing: zet io_input[] op de echte hardwarestand zonder
    // io_actie_uitvoeren/meldingen te vuren (net/scherm zijn hier nog niet
    // klaar) — nodig om io_boot_vaarmodus_bepalen() een betrouwbare actuele
    // ingangsstand te geven vóór de rest van hw_setup() verdergaat.
    io_cyclus(true);
    _boot_stap("IO stil ingelezen", splash);
    if (!io_warm_hersteld())    // warme herstart: de vaarmodus van vóór de herstart is al terug (niet opnieuw afleiden)
    io_boot_vaarmodus_bepalen(); // opstart-vaarmodus evt. overrulen a.d.h.v. actieve ingangen (prioriteit motor>zeilen>anker>haven)
    io_verlichting_update(); // verlichting instellen op basis van opgestart modus
    _boot_stap("vaarmodus+verlichting", splash);
    info_laden();       // boot naam en eigenaar uit SPIFFS (voor status bar)
    _boot_stap("info geladen", splash);
    // HAVEN-fotoscan is verplaatst naar _hw_achtergrond_init_eenmalig(): niet
    // nodig om het PANEEL/hoofdscherm te tonen/bedienen, alleen voor de
    // achtergrondfoto op het HAVEN-dashboard. Brendans eigen voorstel: liever
    // het paneel meteen zonder foto tonen dan wachten op het laden ervan.
    paneel_laden();      // laad configureerbare VAARPANEEL-knoppen (default = oorspronkelijke 5) — vaardashboard toont deze
    huispaneel_laden();  // laad configureerbare HUISPANEEL-knoppen — HAVEN-dashboard toont deze
    kamer_laden();       // kamerpaneel van dit scherm (kamerpaneel.h, 0.2.261230.6)
    lamp_laden();        // laad genummerde IL-lampgroepen (naam + opstartstand) — idem
    // Eenmalige migratie van de oude, handmatig-getypte PANEEL-lijst naar de
    // nieuwe per-kanaal huispaneel/vaarpaneel-vinkjes — moet ná io_boot()
    // (io_zichtbaar() betrouwbaar) en ná paneel_laden()/huispaneel_laden()
    // draaien. Zie io_paneel_migratie_indien_nodig() (io.ino) voor de
    // zelf-gatende logica (draait hooguit één keer, ooit).
    io_paneel_migratie_indien_nodig();
    _boot_stap("paneel+lamp geladen", splash);

    // Splash: BKOSS status tonen
    if (splash) {
        tft.setTextSize(1);
        if (bkoss_actief) {
            tft.setTextColor(C_GREEN);
            tft.setCursor(TFT_W / 2 - 80, TFT_H / 2 + 80);
            tft.print("BKOSS ");
            tft.print(bkoss_versie);
            tft.print(" — ");
            tft.print(io_aparaten_cnt);
            tft.print(" module(s), ");
            tft.print(io_kanalen_cnt);
            tft.print(" kanalen");
        } else {
            tft.setTextColor(C_RED_BRIGHT);
            tft.setCursor(TFT_W / 2 - 100, TFT_H / 2 + 80);
            tft.print("! BKOSS module niet gevonden");
        }
    }

    // Start netwerk taak op Core 0 (niet-blokkerend)
    wifi_taak_start();
    io_boot_stand_vasthouden();   // 0.2.261230.7: handmatige standen van vóór de herstart weer overnemen (geen flash)
    io_setup_taak(); // IO cyclus op Core 0 — UI loop niet meer geblokkeerd door UART
    // Vanaf hier het gekozen lettertype (+ het basislettertype voor veldnamen in de instellingen). Opstartlogo en
    // herstelmenu hierboven bleven bewust klassiek: daar mag niets geladen zijn (lettertype.h).
    lettertype_actief = true;
    _boot_stap("hw_setup klaar", false);

    // Geen losse `delay(1000)` meer om de splash te tonen: het herstelmenu-
    // venster hierboven (RC_VENSTER_MS, 2s) laat 'm toch al minstens zo lang
    // zien — een extra vaste seconde wachten voordat het paneel bruikbaar
    // wordt, voegde daar niets aan toe.

    // Opstarten direct in een app (nieuwe "opstart-app"-instelling, zie
    // screen_apps.ino): apps[]/Lua moeten daarvoor al klaar zijn — normaal
    // gebeurt dat pas in _hw_achtergrond_init_eenmalig() (niet nodig om het
    // PANEEL te tonen), maar wie bewust in een app wil opstarten (bv. een
    // fotolijstje/kiosk-toepassing) accepteert daarvoor deze iets langere
    // synchrone stap i.p.v. heel even het paneel te zien flitsen vóór de
    // overstap. Dubbel init in _hw_achtergrond_init_eenmalig() hierna is
    // onschadelijk (app_setup()/lua_setup() zijn beide idempotent).
    if (boot_app_id[0]) app_setup();

    scherm_bouwen = true;
    actief_scherm = SCREEN_MAIN;
    // Opstarten in HAVEN of ANKER: gelijk het HAVEN-dashboard tonen i.p.v.
    // het vaardashboard, als die optie aanstaat (standaard AAN). vaar_modus
    // staat hier al vast (state_load() + evt. io_boot_vaarmodus_bepalen()
    // hierboven), dus dit is een zuivere schermkeuze, geen modus-logica.
    if (boot_haven_naar_dashboard && (vaar_modus == MODE_HAVEN || vaar_modus == MODE_ANKER))
        actief_scherm = SCREEN_HAVEN;

#if PLATFORM_XPT2046
    // Eerste boot zonder kalibratie: toon kalibratiescherm vóór hoofdscherm
    if (ts_kalibratie_vereist && net_modus != NET_HEADLESS)
        actief_scherm = SCREEN_CALIBRATIE;
#endif

    // Opstart-app heeft voorrang op MAIN/HAVEN, maar niet op een vereiste
    // kalibratie hierboven.
    if (actief_scherm != SCREEN_CALIBRATIE && boot_app_id[0]) {
        int bidx = app_vindt(boot_app_id);
        if (bidx >= 0 && apps[bidx].actief) {
            lua_forceer_app = bidx;
            actief_scherm   = SCREEN_LUA_APP;
        }
    }

#if PLATFORM_ESP32
    // Dedicated GUI taak op Core 1 met hogere prioriteit dan de achtergrondlus (loopTask=1).
    // Touch + schermtekenen worden altijd meteen verwerkt, ongeacht wat hw_loop() doet.
    static TaskHandle_t gui_handle = nullptr;
    xTaskCreatePinnedToCore(
        _gui_taak,
        "gui_taak",
        24576,   // 24KB stack — original ESP32 (CYD) heeft geen PSRAM, meer stack nodig
        nullptr,
        4,       // prioriteit 4 > loopTask prioriteit 1 → GUI preempt achtergrond
        &gui_handle,
        1        // Core 1 — zelfde core als loopTask, maar hogere prioriteit
    );
    // Hardware-waakhond op de hoofdlus (loopTask): staat die 60 s stil — bv. omdat hij samen met de
    // GUI-taak vastloopt, waardoor de software-waakhond in slaap_diag_loop() zelf niet meer draait —
    // dan herstart de chip (reset-reden TASK_WDT) en gaan beide sporen mee in de crashmelding.
    esp_task_wdt_init(120, true);   // 0.2.261113.11: 120 s vangnet; de bewaker (slaap.ino) grijpt eerder in en legt vast waarom
    esp_task_wdt_add(NULL);
    bkos_bewaker_start(xTaskGetCurrentTaskHandle(), gui_handle);   // 0.2.261113.9: hoofdlus-bewaker (slaap.ino)
#endif
}

void hw_loop() {
    bkos_lus_tik();   // hoofdlus-bewaker (slaap.ino)
    // Eenmalig, ná de allereerste keer dat deze lus draait (dus ná de eerste
    // schermtekening) — zie _hw_achtergrond_init_eenmalig() hierboven.
    static bool _opstart_geslaagd = false;   // na 30 s in bedrijf telt de opstart als volledig (lettertype.h)
    if (!_opstart_geslaagd && millis() > 30000UL) { _opstart_geslaagd = true; lettertype_opstart_geslaagd(); }
    static bool _achtergrond_init_klaar = false;
    if (!_achtergrond_init_klaar) {
        _achtergrond_init_klaar = true;
        _hw_achtergrond_init_eenmalig();
    }
#if PLATFORM_ESP32
    esp_task_wdt_reset();   // hardware-waakhond (zie hw_setup)
    // ─── Achtergrondlus (Core 1, lage prioriteit) ─────────────────────────────
    // De GUI taak (_gui_taak) beheert alle touch en schermtekening op hogere
    // prioriteit. Deze lus verwerkt alleen netwerk-gerelateerde en opslag-taken
    // die geen directe schermtoegang nodig hebben.

    bkos_spoor("lus:net");
    net_loop();          // ESP-NOW queue verwerken + heartbeat
    wifi_hotspot_tick();  // sluit de tijdelijke bestandsdeel-hotspot na afloop vanzelf af
    // Geen BKOS_REMOTE_ENABLED-guard meer op de loop-aanroepen zelf: beide
    // functies doen niets zolang ze niet gestart zijn (_gestart-vlag). Starten
    // gebeurt nu uitsluitend vanuit wifi_hotspot_starten()/_stoppen() (wifi.ino),
    // NIET meer automatisch bij opstarten — zie bkos_client.h voor de reden.
    bkos_spoor("lus:ws");
    bkos_client_loop();  // WebSocket server tick + mDNS (status/besturing)
    bkos_spoor("lus:http");
    webapp_loop();       // HTTP server tick (afstandsbediening-pagina)
    bkos_spoor("lus:overig");
    bkos_stack_meten();
    slaap_diag_loop();   // uitgestelde crashmelding (met spoor) zodra er WiFi is
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    brug_loop();       // WiFi-brug BLE verbindingscheck (core 3.x only)
#endif
    provider_loop();   // data-provider scheduler

    // OTA-modus aan/uit o.b.v. actief scherm (geen TFT-toegang)
    static int vorig_scherm = -1;
    if (actief_scherm != vorig_scherm) {
        vorig_scherm = actief_scherm;
        bool ota_scherm = (actief_scherm == SCREEN_OTA);
        wifi_ota_zet(ota_scherm || ota_push_actief);
        sb_paneel_open = false;   // schermwissel via een andere weg (nav-bar, TERUG) sluit het uitklap-paneel ook mee
        // Vers binnengekomen op HAVEN: de wisselklok resetten zodat een allang
        // verstreken klok niet meteen bij aankomst een zichtbare foto-wissel
        // afdwingt ("bij het opstarten of naar dit scherm gaan is er geen
        // keuze", Brendan) — het echte wisselmoment is nu het onzichtbare
        // moment als het scherm zwart wordt (hw_scherm.ino).
        if (actief_scherm == SCREEN_HAVEN) haven_achtergrond_tijd_reset();
    }

    // ota_nieuwer_beschikbaar wordt asynchroon gezet door de netwerktaak
    // (Core 0) — o.a. de opstartcheck vlak na de eerste WiFi-verbinding.
    // Zonder deze check bleef het statusbalk-icoon onzichtbaar totdat er
    // toevallig een andere reden voor een volledige herteken kwam; nu
    // forceert de eerste false->true-overgang meteen een herteken.
    static bool vorige_ota_nieuwer = false;
    static int  vorige_post_ongelezen = 0;
    if (ota_nieuwer_beschikbaar != vorige_ota_nieuwer) {
        vorige_ota_nieuwer = ota_nieuwer_beschikbaar;
        scherm_bouwen = true;
    }
    if (post_ongelezen_aantal() != vorige_post_ongelezen) {   // belletje verschijnt/verdwijnt
        vorige_post_ongelezen = post_ongelezen_aantal();
        scherm_bouwen = true;
    }
    {   // netwerksymbool / meldingen van andere computers / sloten veranderd → statusbalk opnieuw (max 1x/s)
        // 0.2.261231.1: alleen een volledige hertekening als de INDELING van de statusbalk verandert (een icoon
        // erbij of eraf). Kleurt er alleen iets anders (net-symbool, hangslot, dagfase, wifi-stipje), dan op
        // MAIN/HAVEN alleen de statusbalk-iconen op hun plek (sb_ververs). Dit hertekende voorheen bij elke
        // slotwissel en elke wisseling "verbonden"/"reageert traag" het hele scherm, ook op de kleine borden
        // waar die iconen niet eens in de statusbalk staan.
        static uint32_t som_vorig = 0, vorm_vorig = 0; static unsigned long som_ms = 0;
        if (millis() - som_ms >= 1000UL) {
            som_ms = millis();
            uint32_t vorm = sb_vorm_som();
            uint32_t som = io_deel_status_som() ^ (sb_status_som() * 2654435761UL) ^ (wifi_verbonden ? 0x5A5A0000UL : 0);
            if (vorm != vorm_vorig || som != som_vorig) {
                bool thuis = (actief_scherm == SCREEN_MAIN || actief_scherm == SCREEN_HAVEN);
                if (vorm == vorm_vorig && thuis) sb_ververs_nodig = true;
                else scherm_bouwen = true;
                vorm_vorig = vorm; som_vorig = som;
            }
        }
    }

    // Periodieke data-opslag (elke 60s als er wijzigingen zijn)
    // SPIFFS-schrijven hier (niet in GUI taak) zodat de GUI nooit blokkeert
    static unsigned long data_opgeslagen_ms = 0;
    if (millis() - data_opgeslagen_ms >= 60000) {
        data_opgeslagen_ms = millis();
        data_opslaan();  // no-op als data_vuil == false
    }

    // Periodieke verlichting update voor LICHT_AUTO
    static unsigned long licht_auto_ms = 0;
    if (millis() - licht_auto_ms >= 60000) {
        licht_auto_ms = millis();
        if (licht_instelling == LICHT_AUTO) io_verlichting_update();
    }

    // Periodieke helderheid-update voor dag/nacht + vaarmodus (no-op als uit)
    static unsigned long held_auto_ms = 0;
    if (millis() - held_auto_ms >= 5000) {
        held_auto_ms = millis();
        tft_helderheid_auto_loop();
    }

    // Energie-besparende slaapstand (alleen als scherm volledig uit)
    slaap_loop();

    // Yield zodat _gui_taak (prioriteit 4) kans krijgt te preempten
    delay(10);

#else
    // ─── Niet-ESP32 (Pico): originele lus zonder aparte GUI taak ──────────────
    bool aanraking = ts_touched();
    if (aanraking) touch_los_sinds_ms = 0;
    else if (touch_los_sinds_ms == 0) touch_los_sinds_ms = millis();
    bool aanraking_vast = aanraking || (millis() - touch_los_sinds_ms < TOUCH_FLICKER_MS);
    tft_loop();

    io_loop();
    slot_loop();
    slot_ui_loop();
    ntp_loop();
    ota_loop();
    post_loop();
    net_loop();
    // bkos_client (WebSocket server + mDNS) is ESP32-only; niet beschikbaar op Pico
    provider_loop();

    if (scherm_bouwen) {
        scherm_bouwen = false;
        sb_basis_geldig = false;
        if (actief_scherm == SCREEN_MAIN || actief_scherm == SCREEN_HAVEN) laatste_hoofdscherm = actief_scherm;
        if (!aanraking_vast) touch_verwerkt = false;
        if (tft_actief) tft_helderheid_zet(0);
        int app_idx = (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt)
                      ? lua_forceer_app
                      : app_voor_scherm(actief_scherm);
        if (app_idx >= 0) {
            bool is_standalone = (lua_forceer_app >= 0 && app_idx == lua_forceer_app);
            bool fs = is_standalone && apps[app_idx].volledig_scherm;
            bool sandbox_arg = is_standalone && !fs;
            static int  lua_geladen_voor    = -1;
            static int  lua_geladen_app     = -1;
            static bool lua_geladen_sandbox = false;
            bool nieuwe_app_geladen = (actief_scherm != lua_geladen_voor || app_idx != lua_geladen_app
                                        || lua_geladen_sandbox != sandbox_arg);
            if (nieuwe_app_geladen) {
                lua_app_laden(app_idx, sandbox_arg);
                lua_geladen_voor    = actief_scherm;
                lua_geladen_app     = app_idx;
                lua_geladen_sandbox = sandbox_arg;
            }
            if (is_standalone) {
                if (!fs || apps[app_idx].toon_header) sb_app_teken(apps[app_idx].naam);
                lua_app_teken(app_idx);
                if (!fs) nav_bar_teken();
            } else {
                lua_app_teken(app_idx);
            }
            if (nieuwe_app_geladen) {
                // Zie de ESP32 GUI-taak hierboven voor waarom dit PAS NA het
                // (mogelijk trage) eerste tekenen moet gebeuren, niet ervóór.
                touch_start_ms     = millis();
                lang_druk_verwerkt = false;
            }
        } else {
            switch (actief_scherm) {
                case SCREEN_MAIN:    screen_main_teken();   break;
                case SCREEN_IO:      screen_io_teken();     break;
                case SCREEN_METEO:   screen_meteo_teken();  break;
                case SCREEN_CONFIG:  screen_config_teken(); break;
                case SCREEN_OTA:     screen_ota_teken();    break;
                case SCREEN_INFO:    screen_info_teken();   break;
                case SCREEN_WIFI:    screen_wifi_teken();   break;
                case SCREEN_IO_CFG:  screen_io_cfg_teken(); break;
                case SCREEN_APPS:       screen_apps_teken();        break;
                case SCREEN_APPSTORE:   screen_appstore_teken();    break;
                case SCREEN_CALIBRATIE: screen_calibratie_teken();  break;
                case SCREEN_VICTRON:    screen_victron_teken();     break;
                case SCREEN_NETWERK:    screen_netwerk_teken();     break;
                case SCREEN_MELDING:    screen_melding_teken();     break;
                case SCREEN_PANEEL:     screen_paneel_teken();      break;
                case SCREEN_HUISPANEEL: screen_huispaneel_teken();  break;
                case SCREEN_LAMPEN:     screen_lampen_teken();      break;
                case SCREEN_KLEUR:      screen_kleur_teken();       break;
                    case SCREEN_HUISNAAM:   screen_huisnaam_teken();    break;
                case SCREEN_HAVEN:      screen_haven_teken();       break;
                case SCREEN_BESTANDEN:  screen_bestanden_teken();   break;
                case SCREEN_GAST:       screen_gast_teken();        break;
                case SCREEN_BERICHT:    screen_bericht_teken();     break;
                case SCREEN_BRUG:       screen_brug_teken();        break;
                case SCREEN_TIJD:       screen_tijd_teken();        break;
                case SCREEN_POST:       screen_post_teken();        break;
                case SCREEN_SLOT:       screen_slot_teken();        break;
                case SCREEN_KAMERPANEEL: screen_kamerpaneel_teken(); break;
                case SCREEN_LOGBOEK:    screen_logboek_teken();     break;
                case SCREEN_LUA_APP:
                    lua_forceer_app = -1;
                    actief_scherm   = SCREEN_APPS;
                    screen_apps_teken();
                    break;
            }
        }
        if (slot_pin_wacht) pin_overlay_herteken();
        if (tft_actief) tft_helderheid_zet(tft_helderheid);
    } else {
        // 0.2.261231.1: klok en wifi-stipje op hun plek bijwerken (Pico heeft geen statusbalk-som-lus)
        static bool wifi_vorig = false;
        if (wifi_verbonden != wifi_vorig) { wifi_vorig = wifi_verbonden; sb_ververs(); }
        sb_klok_tik();
    }

    if (aanraking_vast && !vorige_touch) {
        touch_verwerkt      = false;
        touch_start_ms      = millis();
        touch_start_x       = ts_x;
        touch_start_y       = ts_y;
        lang_druk_verwerkt  = false;
    }
    if (!aanraking_vast) lang_druk_verwerkt = false;
    if (!aanraking_vast && vorige_touch) lamp_tik_los(ts_x - touch_start_x, ts_y - touch_start_y);
    if (!aanraking_vast && vorige_touch) slot_tik_los(ts_x - touch_start_x, ts_y - touch_start_y);   // slotknop

    if (aanraking_vast && !lang_druk_verwerkt &&
        millis() - touch_start_ms >= LANG_DRUK_MS) {
        if (slot_lang_indruk()) {   // slotknop lang ingedrukt: overzicht van alle sloten
            lang_druk_verwerkt = true;
            touch_verwerkt     = true;
        } else if (actief_scherm == SCREEN_HAVEN) {
            lang_druk_verwerkt = true;
            touch_verwerkt     = true;
            lamp_lang_indruk();
        } else if (actief_scherm == SCREEN_MAIN) {
            lang_druk_verwerkt = true;
            touch_verwerkt     = true;
            screen_main_lang_indruk(touch_start_x, touch_start_y);
        } else if (actief_scherm == SCREEN_APPSTORE) {
            lang_druk_verwerkt = true;
            touch_verwerkt     = true;
            screen_appstore_lang_indruk(touch_start_x, touch_start_y);
        } else if (actief_scherm == SCREEN_LUA_APP && lua_forceer_app >= 0 &&
                   lua_forceer_app < apps_cnt && apps[lua_forceer_app].volledig_scherm) {
            lang_druk_verwerkt = true;
            touch_verwerkt     = true;
            fs_app_sluiten_aanvragen();
        }
    }

    if (scherm_net_gewekt && aanraking) {
        scherm_net_gewekt = false;
        touch_verwerkt = true;
        laatste_touch_ms = millis();
    } else if (aanraking && !touch_verwerkt) {
        if (millis() - laatste_touch_ms >= TOUCH_DEBOUNCE_MS) {
            touch_verwerkt = true;
            laatste_touch_ms = millis();
            // Fullscreen-app: ALLE aanrakingen gaan rechtstreeks naar de app
            // zelf — geen enkele navigatie-kortweg werkt dan nog. De enige
            // uitgang is de lang-druk verderop (evt. met de pincode als de
            // app vergrendeld is) — zolang die pincode-overlay op het scherm
            // staat, gaan tikken daar juist wél naartoe.
            if (slot_pin_wacht && pin_overlay_actief) {   // pincodescherm van een slot: gaat voor alles
                slot_pin_run(ts_x, ts_y);
            } else if (_fs_app_pin_wacht && pin_overlay_actief) {
                if (pin_overlay_run(ts_x, ts_y)) {
                    _fs_app_pin_wacht = false;
                    if (config_ontgrendeld) {
                        config_ontgrendeld = false;
                        lua_app_sluiten();
                        lua_forceer_app = -1;
                        actief_scherm   = laatste_hoofdscherm;
                    }
                    scherm_bouwen = true;
                }
            } else if (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt &&
                actief_scherm == SCREEN_LUA_APP && apps[lua_forceer_app].volledig_scherm) {
                lua_app_run(lua_forceer_app, ts_x, ts_y, true);
                // Zie de ESP32 GUI-taak hierboven voor waarom.
                touch_start_ms     = millis();
                lang_druk_verwerkt = false;
            } else
            {
                // Universele navigatiebalk (zie landscape): nav werkt op elk scherm/app
                if (ts_y >= NAV_Y - 8) {
                    int nav = nav_bar_klik(ts_x, ts_y);
                    if (nav >= 0 && (nav != actief_scherm || lua_forceer_app >= 0)) {
                        lua_app_sluiten();
                        lua_forceer_app = -1;
                        actief_scherm   = (nav == SCREEN_LUA_APP) ? SCREEN_APPS : nav;
                        scherm_bouwen   = true;
                    }
                } else {
                int app_idx = (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt)
                              ? lua_forceer_app
                              : app_voor_scherm(actief_scherm);
                if (app_idx >= 0) {
                    bool is_standalone = (lua_forceer_app >= 0 && app_idx == lua_forceer_app);
                    if (is_standalone && ts_y < SB_H && ts_x >= TFT_W - SB_H) {
                        lua_app_sluiten();
                        lua_forceer_app = -1;
                        actief_scherm   = SCREEN_APPS;
                        scherm_bouwen   = true;
                    } else {
                        int nav = nav_bar_klik(ts_x, ts_y);
                        if (nav >= 0 && (nav != actief_scherm || lua_forceer_app >= 0)) {
                            lua_app_sluiten();
                            lua_forceer_app = -1;
                            actief_scherm   = (nav == SCREEN_LUA_APP) ? SCREEN_APPS : nav;
                            scherm_bouwen   = true;
                        } else {
                            lua_app_run(app_idx, ts_x, ts_y, true);
                        }
                    }
                } else if (sb_paneel_open) {
                    int nav = sb_paneel_klik(ts_x, ts_y);
                    sb_paneel_open = false;
                    if (nav >= 0) { actief_scherm = nav; scherm_bouwen = true; }
                    else scherm_bouwen = true;
                } else if (ts_y < SB_H && ts_x >= SB_ICON_X0 - 4 && ts_x < sb_iconen_eind_x + 4) {
                    sb_paneel_open = true;
                    sb_paneel_teken();
                } else if (SB_STATUS_W > 0 && ts_y < SB_H && ts_x >= SB_KLOK_ZWART_X && ts_x < SB_KLOK_X - 6 &&
                           actief_scherm != SCREEN_LUA_APP && actief_scherm != SCREEN_WIFI &&
                           actief_scherm != SCREEN_INFO && actief_scherm != SCREEN_BESTANDEN) {
                    actief_scherm = SCREEN_MAIN; scherm_bouwen = true;
                } else if (ts_y < SB_H && ts_x >= SB_KLOK_X &&
                           actief_scherm != SCREEN_WIFI && actief_scherm != SCREEN_INFO &&
                           actief_scherm != SCREEN_TIJD && actief_scherm != SCREEN_HAVEN &&
                               actief_scherm != SCREEN_BESTANDEN) {
                    tijd_scherm_openen();
                } else {
                    hw_touch_drag_dy = ts_y - touch_start_y;
                switch (actief_scherm) {
                        case SCREEN_MAIN:   screen_main_run(ts_x, ts_y, true);   break;
                        case SCREEN_IO:     screen_io_run(ts_x, ts_y, true);     break;
                        case SCREEN_METEO:  screen_meteo_run(ts_x, ts_y, true);  break;
                        case SCREEN_CONFIG: screen_config_run(ts_x, ts_y, true); break;
                        case SCREEN_OTA:    screen_ota_run(ts_x, ts_y, true);    break;
                        case SCREEN_INFO:   screen_info_run(ts_x, ts_y, true);   break;
                        case SCREEN_WIFI:   screen_wifi_run(ts_x, ts_y, true);   break;
                        case SCREEN_IO_CFG:     screen_io_cfg_run(ts_x, ts_y, true);     break;
                        case SCREEN_APPS:       screen_apps_run(ts_x, ts_y, true);       break;
                        case SCREEN_APPSTORE:   screen_appstore_run(ts_x, ts_y, true);   break;
                        case SCREEN_CALIBRATIE: screen_calibratie_run(ts_x, ts_y, true); break;
                        case SCREEN_VICTRON:    screen_victron_run(ts_x, ts_y, true);   break;
                        case SCREEN_NETWERK:    screen_netwerk_run(ts_x, ts_y, true);   break;
                        case SCREEN_MELDING:    screen_melding_run(ts_x, ts_y, true);   break;
                        case SCREEN_PANEEL:     screen_paneel_run(ts_x, ts_y, true);    break;
                        case SCREEN_HUISPANEEL: screen_huispaneel_run(ts_x, ts_y, true); break;
                        case SCREEN_LAMPEN:     screen_lampen_run(ts_x, ts_y, true);    break;
                        case SCREEN_KLEUR:      screen_kleur_run(ts_x, ts_y, true);     break;
                            case SCREEN_HUISNAAM:   screen_huisnaam_run(ts_x, ts_y, true);  break;
                        case SCREEN_HAVEN:      screen_haven_run(ts_x, ts_y, true);     break;
                        case SCREEN_BESTANDEN:  screen_bestanden_run(ts_x, ts_y, true); break;
                        case SCREEN_GAST:       screen_gast_run(ts_x, ts_y, true);      break;
                        case SCREEN_BERICHT:    screen_bericht_run(ts_x, ts_y, true);   break;
                            case SCREEN_BRUG:       screen_brug_run(ts_x, ts_y, true);      break;
                        case SCREEN_TIJD:       screen_tijd_run(ts_x, ts_y, true);      break;
                        case SCREEN_POST:       screen_post_run(ts_x, ts_y, true);      break;
                        case SCREEN_SLOT:       screen_slot_run(ts_x, ts_y, true);      break;
                        case SCREEN_KAMERPANEEL: screen_kamerpaneel_run(ts_x, ts_y, true); break;
                        case SCREEN_LOGBOEK:    screen_logboek_run(ts_x, ts_y, true);   break;
                    }
                }
                }
            }
        } else {
            touch_verwerkt = true;
        }
    }

    if (!aanraking_vast) {
        touch_verwerkt = false;
        int app_upd = (lua_forceer_app >= 0 && lua_forceer_app < apps_cnt)
                      ? lua_forceer_app
                      : app_voor_scherm(actief_scherm);
        if (app_upd >= 0) {
            lua_app_run(app_upd, 0, 0, false);
        } else {
            switch (actief_scherm) {
                case SCREEN_MAIN:       screen_main_run(0, 0, false);       break;
                case SCREEN_IO:         screen_io_run(0, 0, false);         break;
                case SCREEN_OTA:        screen_ota_run(0, 0, false);        break;
                case SCREEN_CALIBRATIE: screen_calibratie_run(0, 0, false); break;
                case SCREEN_VICTRON:    screen_victron_run(0, 0, false);    break;
                case SCREEN_BRUG:       screen_brug_run(0, 0, false);       break;
                case SCREEN_APPSTORE:   screen_appstore_run(0, 0, false);   break;
                case SCREEN_SLOT:       screen_slot_run(0, 0, false);       break;
                case SCREEN_LOGBOEK:    screen_logboek_run(0, 0, false);    break;
                default: break;
            }
        }
    }

    static unsigned long data_opgeslagen_ms = 0;
    if (millis() - data_opgeslagen_ms >= 60000) {
        data_opgeslagen_ms = millis();
        data_opslaan();
    }

    static unsigned long licht_auto_ms = 0;
    if (millis() - licht_auto_ms >= 60000) {
        licht_auto_ms = millis();
        if (licht_instelling == LICHT_AUTO) io_verlichting_update();
    }

    static unsigned long held_auto_ms = 0;
    if (millis() - held_auto_ms >= 5000) {
        held_auto_ms = millis();
        tft_helderheid_auto_loop();
    }

    static int vorig_scherm = -1;
    if (actief_scherm != vorig_scherm) {
        vorig_scherm = actief_scherm;
        bool ota_scherm = (actief_scherm == SCREEN_OTA);
        wifi_ota_zet(ota_scherm || ota_push_actief);
        sb_paneel_open = false;   // schermwissel via een andere weg (nav-bar, TERUG) sluit het uitklap-paneel ook mee
        // Vers binnengekomen op HAVEN: de wisselklok resetten zodat een allang
        // verstreken klok niet meteen bij aankomst een zichtbare foto-wissel
        // afdwingt ("bij het opstarten of naar dit scherm gaan is er geen
        // keuze", Brendan) — het echte wisselmoment is nu het onzichtbare
        // moment als het scherm zwart wordt (hw_scherm.ino).
        if (actief_scherm == SCREEN_HAVEN) haven_achtergrond_tijd_reset();
    }

    // Zie de identieke check in de ESP32-GUI-taak hierboven in dit bestand.
    static bool vorige_ota_nieuwer = false;
    static int  vorige_post_ongelezen = 0;
    if (ota_nieuwer_beschikbaar != vorige_ota_nieuwer) {
        vorige_ota_nieuwer = ota_nieuwer_beschikbaar;
        scherm_bouwen = true;
    }
    if (post_ongelezen_aantal() != vorige_post_ongelezen) {   // belletje verschijnt/verdwijnt
        vorige_post_ongelezen = post_ongelezen_aantal();
        scherm_bouwen = true;
    }

    vorige_touch = aanraking_vast;
#endif  // PLATFORM_ESP32
}

// Naar een scherm gaan op verzoek van buiten de touch (webapp, synchrone weergave).
// Zelfde afhandeling als een tik in de navigatiebalk, maar bewust ZONDER te wekken:
// scherm_touched/tft_actief blijven onaangeroerd. Welk scherm je ziet loopt synchroon, of het
// display wakker of gedimd is niet — een gedimd display wisselt dus stil van scherm.
void hw_scherm_ga(int scherm) {
    if (scherm == actief_scherm && lua_forceer_app < 0) return;
    lua_app_sluiten();
    lua_forceer_app = -1;
    sb_paneel_open  = false;
    actief_scherm   = scherm;
    scherm_bouwen   = true;
}
