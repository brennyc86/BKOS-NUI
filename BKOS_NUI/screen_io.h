#pragma once
#include "ui_draw.h"
#include "app_state.h"
#include "io.h"

// Precies 8 rijen per pagina = één module (0A1..0A8, 0B1..0B8, ...): pagina's lopen gelijk met de
// modules en computers (0.2.261129.12; was 9 rijen van 44 px).
#if SCREEN_SMALL
  #define IO_RIJ_H             UI_SCY(44)                  // 29px @ CYD40H
  #define IO_RIJEN_PER_PAGINA  (CONTENT_H / IO_RIJ_H)
#else
  #define IO_RIJEN_PER_PAGINA  8
  #define IO_RIJ_H             (CONTENT_H / IO_RIJEN_PER_PAGINA)   // 49px @ 800x480
#endif

extern int io_pagina;

void screen_io_teken();
void screen_io_run(int x, int y, bool aanraking);
void screen_io_teken_rijen();
