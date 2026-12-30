#pragma once
#include <stddef.h>
#define IO_DEEL_MAX_COMP 9
#define IO_DEEL_ONBEKEND 0xFF
extern uint8_t io_eigen_comp;
int io_totaal(); bool io_is_lokaal(int k); int io_comp_van(int k); int io_deel_idx_van(int k);
bool io_deel_comp_bekend(int c); void io_deel_comp_label(int c, char* b, size_t n);
