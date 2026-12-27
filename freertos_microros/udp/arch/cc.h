/* lwIP compiler/platform settings for FreeRTOS on swc1 */
#ifndef LWIP_ARCH_CC_H
#define LWIP_ARCH_CC_H
#include "swc1_time.h"
int printf( const char * fmt, ... );        /* ether_printf.c */
void vLwipAssert( const char * msg );
#define LWIP_PLATFORM_DIAG( x )      do { printf x; } while( 0 )
#define LWIP_PLATFORM_ASSERT( x )    vLwipAssert( x )
#define LWIP_RAND()                  ( ( u32_t ) swc1_cycles() )
#endif
