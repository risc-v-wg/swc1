#ifndef SWC1IF_H
#define SWC1IF_H
#include "lwip/netif.h"
err_t xSwc1ifInit( struct netif * n );      /* for netif_add() */
void vSwc1ifPoll( struct netif * n );       /* handles at most one received frame */
#endif
