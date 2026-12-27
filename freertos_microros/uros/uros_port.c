/* What libmicroros needs from the system: memory, time, atomics, transport */
#include "FreeRTOS.h"
#include "task.h"
#include <errno.h>
#include <string.h>
#include <time.h>
#include <uxr/client/client.h>
#include <rcutils/allocator.h>
#include <rmw_microros/rmw_microros.h>
#include "../xrce/net.h"
#include "uros_port.h"

/*------------------------------------------------- memory: the FreeRTOS heap */
#define HDR    8u           /* the size, for realloc(); keeps the 8 byte alignment */

static void * prvAlloc( size_t n, void * st )
{
    uint8_t * p = pvPortMalloc( n + HDR );

    ( void ) st;
    if( p == NULL ) return NULL;
    *( size_t * ) p = n;
    return p + HDR;
}

static void prvFree( void * p, void * st )
{
    ( void ) st;
    if( p != NULL ) vPortFree( ( uint8_t * ) p - HDR );
}

static void * prvRealloc( void * p, size_t n, void * st )
{
    void * q;
    size_t old;

    if( p == NULL ) return prvAlloc( n, st );
    old = *( size_t * ) ( ( uint8_t * ) p - HDR );
    if( n <= old ) return p;
    q = prvAlloc( n, st );
    if( q == NULL ) return NULL;
    memcpy( q, p, old );
    prvFree( p, st );
    return q;
}

static void * prvZalloc( size_t n, size_t size, void * st )
{
    void * p;

    if( size != 0 && n > SIZE_MAX / size ) return NULL;
    p = prvAlloc( n * size, st );
    if( p != NULL ) memset( p, 0, n * size );
    return p;
}

/* For the few direct users in the library */
void * malloc( size_t n )              { return prvAlloc( n, NULL ); }
void free( void * p )                  { prvFree( p, NULL ); }
void * calloc( size_t n, size_t s )    { return prvZalloc( n, s, NULL ); }
void * realloc( void * p, size_t n )   { return prvRealloc( p, n, NULL ); }

/*------------------------------------------------- time since boot (no wall clock on the board) */
int clock_gettime( clockid_t id, struct timespec * ts )
{
    uint32_t ms = ( uint32_t ) uxr_millis();        /* wraps after 49 days */
    uint32_t s = ms / 1000u;

    ( void ) id;
    ts->tv_sec = s;
    ts->tv_nsec = ( long ) ( ( ms - s * 1000u ) * 1000000u );
    return 0;
}

/*------------------------------------------------- atomics: RV32I has none */
#define ATOMIC( name )    __asm__( "__atomic_" #name )
uint64_t ullLoad8( const volatile void * p, int m ) ATOMIC( load_8 );
void vStore8( volatile void * p, uint64_t v, int m ) ATOMIC( store_8 );
uint64_t ullExchange8( volatile void * p, uint64_t v, int m ) ATOMIC( exchange_8 );
uint64_t ullFetchAdd8( volatile void * p, uint64_t v, int m ) ATOMIC( fetch_add_8 );
bool xCas8( volatile void * p, void * e, uint64_t d, bool w, int s, int f ) ATOMIC( compare_exchange_8 );
uint32_t ulExchange4( volatile void * p, uint32_t v, int m ) ATOMIC( exchange_4 );
bool xTestAndSet( volatile void * p, int m ) ATOMIC( test_and_set );

uint64_t ullLoad8( const volatile void * p, int m )
{
    uint64_t v;
    ( void ) m;
    taskENTER_CRITICAL(); v = *( const volatile uint64_t * ) p; taskEXIT_CRITICAL();
    return v;
}
void vStore8( volatile void * p, uint64_t v, int m )
{
    ( void ) m;
    taskENTER_CRITICAL(); *( volatile uint64_t * ) p = v; taskEXIT_CRITICAL();
}
uint64_t ullExchange8( volatile void * p, uint64_t v, int m )
{
    uint64_t o;
    ( void ) m;
    taskENTER_CRITICAL(); o = *( volatile uint64_t * ) p; *( volatile uint64_t * ) p = v; taskEXIT_CRITICAL();
    return o;
}
uint64_t ullFetchAdd8( volatile void * p, uint64_t v, int m )
{
    uint64_t o;
    ( void ) m;
    taskENTER_CRITICAL(); o = *( volatile uint64_t * ) p; *( volatile uint64_t * ) p = o + v; taskEXIT_CRITICAL();
    return o;
}
bool xCas8( volatile void * p, void * e, uint64_t d, bool w, int s, int f )
{
    uint64_t o;
    bool ok;
    ( void ) w; ( void ) s; ( void ) f;
    taskENTER_CRITICAL();
    o = *( volatile uint64_t * ) p;
    ok = o == *( uint64_t * ) e;
    if( ok ) *( volatile uint64_t * ) p = d; else *( uint64_t * ) e = o;
    taskEXIT_CRITICAL();
    return ok;
}
uint32_t ulExchange4( volatile void * p, uint32_t v, int m )
{
    uint32_t o;
    ( void ) m;
    taskENTER_CRITICAL(); o = *( volatile uint32_t * ) p; *( volatile uint32_t * ) p = v; taskEXIT_CRITICAL();
    return o;
}
bool xTestAndSet( volatile void * p, int m )
{
    bool o;
    ( void ) m;
    taskENTER_CRITICAL(); o = *( volatile uint8_t * ) p; *( volatile uint8_t * ) p = 1; taskEXIT_CRITICAL();
    return o;
}

/*------------------------------------------------- transport */
void vUrosPortInit( void )
{
    rcutils_allocator_t a = rcutils_get_zero_initialized_allocator();

    a.allocate = prvAlloc;
    a.deallocate = prvFree;
    a.reallocate = prvRealloc;
    a.zero_allocate = prvZalloc;
    configASSERT( rcutils_set_default_allocator( &a ) );
    configASSERT( rmw_uros_set_custom_transport( false, NULL, xNetOpen, xNetClose, xNetWrite, xNetRead ) == RMW_RET_OK );
}

/* After a reset of the board only, the agent still has the session of this key, with all its
 * entities, and goes on sending: delete it before micro-ROS opens a new one. */
bool xUrosDropOldSession( uint32_t key )
{
    static uxrCustomTransport t;
    static uxrSession s;

    vNetTransportInit( &t );
    uxr_init_session( &s, &t.comm, key );
    if( !uxr_create_session_retries( &s, 2 ) ) return false;
    ( void ) uxr_delete_session_retries( &s, 2 );
    return true;
}
