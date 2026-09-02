#ifndef RADAR_TCP_H
#define RADAR_TCP_H

#include "lwip/err.h"

err_t radar_tcp_start(void);

int radar_tcp_connected(void);
int radar_mode4_ready(void);

#endif
