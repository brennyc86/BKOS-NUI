#pragma once
#define MAX_IO_KANALEN 240
#define IO_NAAM_LEN 12
#define IO_RICHTING_IN 1
#define IO_RICHTING_UIT 0
enum { IO_UIT = 0, IO_AAN = 1, IO_INV_UIT = 2, IO_INV_AAN = 3, IO_INV_GEBLOKKEERD = 4 };
extern char io_namen[MAX_IO_KANALEN][IO_NAAM_LEN];
extern uint8_t io_richting[MAX_IO_KANALEN], io_output[MAX_IO_KANALEN], io_input[MAX_IO_KANALEN];
extern bool io_gewijzigd[MAX_IO_KANALEN];
