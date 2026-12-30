#pragma once
#include "hw_scherm.h"
#include "hw_touch.h"
#include "hw_io.h"
#include "wifi.h"
#include "ota.h"
#include "io.h"
#include "app_state.h"
#include "screen_info.h"
#include "screen_wifi.h"
#include "screen_io_cfg.h"
#include "provider.h"
#include "bkos_net.h"
#include "bkos_client.h"
#include "ble_app.h"
#include "webapp.h"
#include "bkos_brug.h"
#include "screen_brug.h"
#include "melding.h"
#include "screen_melding.h"
#include "paneel.h"
#include "huispaneel.h"
#include "kamerpaneel.h"
#include "screen_paneel.h"
#include "screen_huispaneel.h"
#include "bericht.h"
#include "screen_bericht.h"
#include "screen_tijd.h"
#include "recovery.h"
// screen_bestanden.h vroeg zichtbaar nodig (niet alleen via screen_bestanden.ino) —
// de BfThumb-struct daarin wordt door een functie geretourneerd; zonder dit hier
// te includen plaatst Arduino's auto-prototype-generator die forward declaration
// vóór de struct-definitie ("BfThumb does not name a type"), zie
// [[project_arduino_prototype_hoisting]].
#include "screen_bestanden.h"
#include "screen_kamerpaneel.h"   // kamerpaneel instellen (0.2.261230.6)
#include "screen_slot.h"   // sloten: overzicht + toegang, hangslot in de statusbalk
#include "screen_logboek.h"   // logboek: tochten + WiFi-sessies (0.2.261230.1)
#include "slot.h"
#include "gast.h"  // GastPin vroeg zichtbaar (prototype-hoisting, zie project-geheugen)
#include "pin_bewaking.h"  // vertraging + zwarte lijst bij foute pincodes
#include "pin_eigenaar.h"  // hoofdpincode als gezouten hash (0.2.261231.1)
#include "mac_record.h"  // MAC-adres-gebaseerd webapp-inloggen + afzender-tracking

void hw_setup();
void hw_loop();

// y-drag delta van touch_start tot huidig punt (positief = vinger omlaag bewogen)
// Ingesteld net vóór elke screen_X_run(true) aanroep; screens lezen dit voor drag-scroll
extern int hw_touch_drag_dy;
