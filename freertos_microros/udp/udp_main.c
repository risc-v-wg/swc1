/*
 * UDP echo on FreeRTOS / swc1: lwIP + ENC424J600 (PmodNIC100).
 * The drivers and lwIP are used unmodified from demo/udp_loop_demo.
 * 192.168.0.221, UDP port 7777. ICMP echo (ping) is answered as well.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "netif/ethernet.h"
#include "enc424j600.h"
#include "enc424j600if.h"
#include "swc1_time.h"
#include "diag.h"

#ifndef STAT_PERIOD
#define STAT_PERIOD    ( 5 * configTICK_RATE_HZ )
#endif
#define ECHO_PORT      7777
#define NET_STACK      2048     /* words: two 1518 byte frame buffers can be nested */

extern void vRegTest( volatile uint32_t * counter, uint32_t seed, uint32_t yield );

static struct netif xNetif;
static TaskHandle_t xNetTask;
static volatile uint32_t ulEcho, ulEchoBytes, ulEchoErr, ulMaxClk, ulReg;

void vLwipAssert( const char * msg )
{
    prvDie( "lwIP: ", msg );
}

/* From the tick, not from the 32 bit FRC value: dividing that to ms makes the time jump
 * back to 0 every 86 s, which stalls the lwIP timers. */
u32_t sys_now( void )
{
    return xTaskGetTickCount() * portTICK_PERIOD_MS;
}

static void prvEcho( void * arg, struct udp_pcb * pcb, struct pbuf * p, const ip_addr_t * addr, u16_t port )
{
    u16_t len = p->tot_len;     /* udp_sendto() adds the headers to p */

    ( void ) arg;
    /* The received pbuf is sent back; its former headers leave room for the new ones. */
    if( udp_sendto( pcb, p, addr, port ) == ERR_OK )
    {
        ulEcho++;
        ulEchoBytes += len;
    }
    else
    {
        ulEchoErr++;
    }
    pbuf_free( p );
}

#define NET_BUDGET     pdMS_TO_TICKS( 50 )

static uint32_t ulFrameStart;
static TickType_t xLastBlock;

/* Called by enc424j600if_poll() for every frame. That function only returns when no frame is
 * left, so under continuous traffic the lwIP timers and the lower priority tasks get their
 * turn here. */
static err_t prvInput( struct pbuf * p, struct netif * n )
{
    err_t e = ethernet_input( p, n );
    uint32_t c = swc1_cycles() - ulFrameStart;

    if( c > ulMaxClk ) ulMaxClk = c;
    sys_check_timeouts();
    if( xTaskGetTickCount() - xLastBlock >= NET_BUDGET )
    {
        vTaskDelay( 2 );        /* 1 would only last until the next tick, which can be at once */
        xLastBlock = xTaskGetTickCount();
    }
    ulFrameStart = swc1_cycles();
    return e;
}

static void prvNet( void * pv )
{
    ip4_addr_t ip, mask, gw;
    struct udp_pcb * pcb;

    ( void ) pv;
    IP4_ADDR( &ip, 192, 168, 0, 221 );
    IP4_ADDR( &mask, 255, 255, 255, 0 );
    IP4_ADDR( &gw, 0, 0, 0, 0 );
    lwip_init();

    while( netif_add( &xNetif, &ip, &mask, &gw, NULL, enc424j600if_init, prvInput ) == NULL )
    {
        printf( "ENC424J600 does not answer: check the PmodNIC100 on JB\r\n" );
        vTaskDelay( pdMS_TO_TICKS( 2000 ) );
    }
    netif_set_default( &xNetif );
    netif_set_up( &xNetif );
    pcb = udp_new();
    configASSERT( pcb != NULL );
    configASSERT( udp_bind( pcb, IP_ADDR_ANY, ECHO_PORT ) == ERR_OK );
    udp_recv( pcb, prvEcho, NULL );
    printf( "mac %02x:%02x:%02x:%02x:%02x:%02x  ip 192.168.0.221  udp echo port %d\r\n",
            xNetif.hwaddr[ 0 ], xNetif.hwaddr[ 1 ], xNetif.hwaddr[ 2 ],
            xNetif.hwaddr[ 3 ], xNetif.hwaddr[ 4 ], xNetif.hwaddr[ 5 ], ECHO_PORT );

    for( ; ; )
    {
        xLastBlock = xTaskGetTickCount();
        ulFrameStart = swc1_cycles();
        enc424j600if_poll( &xNetif );
        sys_check_timeouts();
        vTaskDelay( 1 );    /* polled once per tick */
    }
}

static void prvReg( void * pv )
{
    ( void ) pv;
    vRegTest( &ulReg, 0x5a5a0000UL, 1 );
}

static void prvStat( void * pv )
{
    uint32_t r = 0, v;
    ( void ) pv;
    for( ; ; )
    {
        vTaskDelay( STAT_PERIOD );
        v = ulReg;
        printf( "tick=%u link=%d rx=%u tx=%u/%u echo=%u/%u bytes=%u maxpoll_us=%u stk=%u heap=%u reg=%s\r\n",
                ( unsigned ) xTaskGetTickCount(), netif_is_link_up( &xNetif ) ? 1 : 0,
                ( unsigned ) enc424j600_rx_cnt, ( unsigned ) enc424j600_tx_ok, ( unsigned ) enc424j600_tx_err,
                ( unsigned ) ulEcho, ( unsigned ) ulEchoErr, ( unsigned ) ulEchoBytes,
                ( unsigned ) ( ulMaxClk / ( SWC1_CLK_HZ / 1000000UL ) ),
                ( unsigned ) uxTaskGetStackHighWaterMark( xNetTask ), ( unsigned ) xPortGetFreeHeapSize(),
                v == ~0UL ? "CORRUPT" : v == r ? "starved" : "OK" );
        r = v;
    }
}

/* demo/udp_loop_demo reports that this board's PSRAM loses byte writes at offset 0x3fd of a
 * 1KB page. The kernel and lwIP use byte writes everywhere, so check it once at boot. */
static void prvPsramProbe( void )
{
    static uint8_t b[ 9 * 1024 ] __attribute__( ( aligned( 1024 ), section( ".noinit" ) ) );
    uint32_t bad = 0, first = 0;

    for( uint32_t pat = 0; pat < 4; pat++ )
    {
        for( uint32_t a = 0x3f8; a < sizeof( b ) - 8; a += 0x400 )
        {
            for( uint32_t i = 0; i < 16; i++ ) ( ( volatile uint8_t * ) b )[ a + i ] = ( uint8_t ) ( 0x5a * pat + 0x11 * i );
            for( uint32_t i = 0; i < 16; i++ )
            {
                if( ( ( volatile uint8_t * ) b )[ a + i ] != ( uint8_t ) ( 0x5a * pat + 0x11 * i ) )
                {
                    if( bad++ == 0 ) first = ( uint32_t ) &b[ a + i ];
                }
            }
        }
    }
    printf( "PSRAM byte write check: bad=%u first=0x%08x %s\r\n", ( unsigned ) bad, ( unsigned ) first, bad ? "NG" : "OK" );
}

int main( void )
{
    prvPuts( "\r\nFreeRTOS " tskKERNEL_VERSION_NUMBER " on swc1, UDP echo\r\n" );
    prvProbe();
    prvPsramProbe();
    configASSERT( xTaskCreate( prvNet, "net", NET_STACK, NULL, 3, &xNetTask ) == pdPASS );
    configASSERT( xTaskCreate( prvStat, "stat", 384, NULL, 2, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvReg, "reg", 256, NULL, 0, NULL ) == pdPASS );
    vTaskStartScheduler();
    prvDie( "scheduler returned", "" );
}
