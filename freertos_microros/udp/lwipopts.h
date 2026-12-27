/* lwIP runs completely inside one FreeRTOS task (NO_SYS): no other task or
 * interrupt may call it. */
#ifndef LWIPOPTS_H
#define LWIPOPTS_H
#define NO_SYS                      1
#define SYS_LIGHTWEIGHT_PROT        0
#define LWIP_NETCONN                0
#define LWIP_SOCKET                 0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    ( 16 * 1024 )
#define LWIP_ARP                    1
#define LWIP_ICMP                   1
#define LWIP_UDP                    1
#define LWIP_TCP                    0
#define LWIP_RAW                    0
#define LWIP_DHCP                   0
#define LWIP_NETIF_LINK_CALLBACK    0
#define LWIP_STATS                  0
#define LWIP_CHKSUM_ALGORITHM       3
#endif
