#include "FreeRTOS.h"
#include "task.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "netif/ethernet.h"
#include "swc1if.h"
#include "swc1_time.h"
#include "diag.h"
#include "net.h"
#include <string.h>

#ifndef BOARD_IP
#define BOARD_IP      192, 168, 0, 221
#endif
#ifndef AGENT_IP
#define AGENT_IP      192, 168, 0, 10
#endif
#ifndef AGENT_PORT
#define AGENT_PORT    8888
#endif
#define SET_IP( p, ... )    IP4_ADDR( p, __VA_ARGS__ )
#define RXQ           8u                    /* power of two */
#define HOT_POLL      ( 2 * 50000u )        /* clocks: an answer usually comes within 2 ms */
#define NET_BUDGET    pdMS_TO_TICKS( 50 )

static struct netif xNetif;
static struct udp_pcb * pxPcb;
static struct pbuf * pxRxq[ RXQ ];
static uint32_t ulHead, ulTail;
static TickType_t xLastBlock;
static uint32_t ulLastTx;
uint32_t ulNetRx, ulNetTx, ulNetTxErr, ulNetDrop;

void vLwipAssert( const char * msg )
{
    prvDie( "lwIP: ", msg );
}

u32_t sys_now( void )
{
    return xTaskGetTickCount() * portTICK_PERIOD_MS;
}

/* util/time.c of the client divides a 64 bit nanosecond count for every time stamp, about
 * 100k clocks without a divide instruction. These replace it. */
int64_t uxr_millis( void )
{
    static uint32_t high;
    static TickType_t last;
    TickType_t now = xTaskGetTickCount();

    if( now < last ) high++;
    last = now;
    return ( int64_t ) ( ( ( uint64_t ) high << 32 ) | now ) * portTICK_PERIOD_MS;
}

int64_t uxr_nanos( void )
{
    return uxr_millis() * 1000000;
}

static void prvRecv( void * arg, struct udp_pcb * pcb, struct pbuf * p, const ip_addr_t * addr, u16_t port )
{
    ( void ) arg; ( void ) pcb; ( void ) addr; ( void ) port;
    if( ulHead - ulTail == RXQ )
    {
        ulNetDrop++;                        /* the XRCE reliable stream asks for it again */
        pbuf_free( p );
        return;
    }
    pxRxq[ ulHead++ % RXQ ] = p;
}

/* Lower priority tasks get at least one tick after every NET_BUDGET of continuous work */
static void prvYield( void )
{
    if( xTaskGetTickCount() - xLastBlock >= NET_BUDGET )
    {
        vTaskDelay( 2 );
        xLastBlock = xTaskGetTickCount();
    }
}

void vNetInit( void )
{
    ip4_addr_t ip, mask, gw;
    ip_addr_t agent;

    SET_IP( &ip, BOARD_IP );
    IP4_ADDR( &mask, 255, 255, 255, 0 );
    IP4_ADDR( &gw, 0, 0, 0, 0 );
    SET_IP( &agent, AGENT_IP );
    lwip_init();
    while( netif_add( &xNetif, &ip, &mask, &gw, NULL, xSwc1ifInit, ethernet_input ) == NULL )
    {
        printf( "ENC424J600 does not answer: check the PmodNIC100 on JB\r\n" );
        vTaskDelay( pdMS_TO_TICKS( 2000 ) );
    }
    netif_set_default( &xNetif );
    netif_set_up( &xNetif );
    pxPcb = udp_new();
    configASSERT( pxPcb != NULL );
    configASSERT( udp_bind( pxPcb, IP_ADDR_ANY, AGENT_PORT ) == ERR_OK );
    configASSERT( udp_connect( pxPcb, &agent, AGENT_PORT ) == ERR_OK );
    udp_recv( pxPcb, prvRecv, NULL );
    printf( "ip %u.%u.%u.%u  agent %u.%u.%u.%u:%u\r\n",
            ip4_addr1( &ip ), ip4_addr2( &ip ), ip4_addr3( &ip ), ip4_addr4( &ip ),
            ip4_addr1( &agent ), ip4_addr2( &agent ), ip4_addr3( &agent ), ip4_addr4( &agent ), AGENT_PORT );
}

int xNetLinkUp( void )
{
    vSwc1ifPoll( &xNetif );
    return netif_is_link_up( &xNetif );
}

bool xNetOpen( struct uxrCustomTransport * t )  { ( void ) t; return true; }
bool xNetClose( struct uxrCustomTransport * t ) { ( void ) t; return true; }

size_t xNetWrite( struct uxrCustomTransport * t, const uint8_t * buf, size_t len, uint8_t * err )
{
    /* refers to the stream buffer: the driver sends it before udp_send() returns */
    struct pbuf * p = pbuf_alloc( PBUF_RAW, ( u16_t ) len, PBUF_REF );
    err_t e = ERR_MEM;

    ( void ) t;
    if( p != NULL )
    {
        p->payload = ( void * ) buf;
        e = udp_send( pxPcb, p );
        pbuf_free( p );
    }
    if( e != ERR_OK )
    {
        ulNetTxErr++;
        *err = 1;
        return 0;
    }
    ulNetTx++;
    ulLastTx = swc1_cycles();
    return len;
}

size_t xNetRead( struct uxrCustomTransport * t, uint8_t * buf, size_t len, int timeout, uint8_t * err )
{
    TickType_t start = xTaskGetTickCount();
    TickType_t wait = timeout > 0 ? ( TickType_t ) ( timeout + portTICK_PERIOD_MS - 1 ) / portTICK_PERIOD_MS : 0;

    ( void ) t;
    prvYield();
    for( ; ; )
    {
        if( ulHead == ulTail )
        {
            vSwc1ifPoll( &xNetif );
            sys_check_timeouts();
        }
        if( ulHead != ulTail )
        {
            struct pbuf * p = pxRxq[ ulTail++ % RXQ ];
            len = pbuf_copy_partial( p, buf, ( u16_t ) len, 0 );
            pbuf_free( p );
            ulNetRx++;
            return len;
        }
        if( xTaskGetTickCount() - start >= wait )
        {
            *err = 1;
            return 0;
        }
        if( swc1_cycles() - ulLastTx < HOT_POLL ) continue;     /* do not sleep yet */
        vTaskDelay( 1 );
        xLastBlock = xTaskGetTickCount();
    }
}

void vNetTransportInit( uxrCustomTransport * t )
{
    uxr_set_custom_transport_callbacks( t, false, xNetOpen, xNetClose, xNetWrite, xNetRead );
    configASSERT( uxr_init_custom_transport( t, NULL ) );
}
