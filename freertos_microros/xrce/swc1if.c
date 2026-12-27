/* lwIP netif for the ENC424J600 driver. Does the same as lwip_port/netif/enc424j600if.c, but
 * without a 1518 byte frame buffer on the stack and without the extra copy, so that the stack
 * of the calling task is small enough for the scratch RAM. */
#include "FreeRTOS.h"
#include "task.h"
#include "lwip/etharp.h"
#include "lwip/pbuf.h"
#include "netif/ethernet.h"
#include "enc424j600.h"
#include "swc1if.h"
#include <string.h>

#define LINK_TICKS    pdMS_TO_TICKS( 200 )
#define TX_MAX        ENC424J600_MAX_FRAME

static uint8_t ucTx[ TX_MAX ] __attribute__( ( aligned( 4 ) ) );
static struct pbuf * pxRx;              /* waits for the next frame */
static TickType_t xLinkChecked;

static err_t prvOutput( struct netif * n, struct pbuf * p )
{
    const void * frame = p->payload;

    ( void ) n;
    if( p->next != NULL )               /* the chip takes the frame in one transfer */
    {
        if( p->tot_len > sizeof( ucTx ) ) return ERR_BUF;
        pbuf_copy_partial( p, ucTx, p->tot_len, 0 );
        frame = ucTx;
    }
    return enc424j600_send( frame, p->tot_len ) == 0 ? ERR_OK : ERR_IF;
}

err_t xSwc1ifInit( struct netif * n )
{
    n->linkoutput = prvOutput;
    n->output = etharp_output;
    n->mtu = 1500;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    n->name[ 0 ] = 'e';
    n->name[ 1 ] = 'n';
    n->hwaddr_len = ETH_HWADDR_LEN;
    if( enc424j600_init() != 0 ) return ERR_IF;
    enc424j600_get_hwaddr( n->hwaddr );
    return ERR_OK;
}

void vSwc1ifPoll( struct netif * n )
{
    TickType_t now = xTaskGetTickCount();
    int len;

    if( !netif_is_link_up( n ) || now - xLinkChecked >= LINK_TICKS )
    {
        xLinkChecked = now;
        if( enc424j600_link_up() ) netif_set_link_up( n );
        else netif_set_link_down( n );
    }
    if( pxRx == NULL ) pxRx = pbuf_alloc( PBUF_RAW, ENC424J600_MAX_FRAME, PBUF_RAM );
    if( pxRx == NULL ) return;          /* out of memory: the frame waits in the chip */

    /* One frame per call. The payload is 4 byte aligned, as the driver requires. */
    len = enc424j600_recv( pxRx->payload, ENC424J600_MAX_FRAME );
    if( len > 0 )
    {
        struct pbuf * p = pxRx;
        pxRx = NULL;
        pbuf_realloc( p, ( u16_t ) len );   /* gives the rest back to the heap */
        if( n->input( p, n ) != ERR_OK ) pbuf_free( p );
    }
}
