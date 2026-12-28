#pragma once
// lamp_menu — kleur voor één lampgroep kiezen door lang indrukken (hoofdscherm en HAVEN-dashboard).
//
// Een tik op een lampgroep-knop schakelt pas bij LOSLATEN (lamp_tik_uitstellen/lamp_tik_los): zo kan
// lang indrukken het kleurmenu openen zonder dat de lamp eerst even omschakelt. Vegen (scrollen) of
// lang indrukken laat de uitgestelde tik vervallen. De kleur zelf staat in io.ino (io_lamp_kleur_zet).

typedef void (*lamp_na_fn)();

void lamp_tik_uitstellen(int nr, lamp_na_fn na);   // na = hertekenen na het schakelen (mag nullptr)
bool lamp_tik_bezig();
void lamp_tik_los(int dx, int dy);                 // vinger los; dx/dy = verplaatsing sinds de aanraking
void lamp_tik_vergeet();
bool lamp_lang_indruk();                           // true = er lag een lamptik: menu is open

bool lamp_menu_open();                             // open op het huidige scherm
void lamp_menu_open_voor(int nr);
void lamp_menu_teken();
bool lamp_menu_run(int x, int y);                  // true = menu gesloten (scherm opnieuw bouwen)
