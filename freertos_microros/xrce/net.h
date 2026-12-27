#ifndef XRCE_NET_H
#define XRCE_NET_H
#include <uxr/client/client.h>
/* lwIP + ENC424J600 as an XRCE custom transport. lwIP has no locking (NO_SYS), so everything
 * here must be called from one task: the one that runs the XRCE session. */
void vNetInit( void );                              /* returns when the ENC424J600 answers */
int xNetLinkUp( void );
void vNetTransportInit( uxrCustomTransport * t );
/* the callbacks themselves, for rmw_uros_set_custom_transport() */
bool xNetOpen( struct uxrCustomTransport * t );
bool xNetClose( struct uxrCustomTransport * t );
size_t xNetWrite( struct uxrCustomTransport * t, const uint8_t * buf, size_t len, uint8_t * err );
size_t xNetRead( struct uxrCustomTransport * t, uint8_t * buf, size_t len, int timeout, uint8_t * err );
extern uint32_t ulNetRx, ulNetTx, ulNetTxErr, ulNetDrop;
#endif
