#pragma once
#define NET_STANDALONE 0
#define NET_MASTER 1
#define NET_SLAVE 2
#define NET_MSG_DEEL_SLOT 0x6C
extern uint8_t net_modus; extern bool net_gepaard; extern char net_eigen_naam[20];
uint32_t net_master_stil_ms();
void net_deel_naar_master(uint8_t t, const uint8_t* d, int n, bool b);
void net_deel_naar_alle(uint8_t t, const uint8_t* d, int n, int x);
