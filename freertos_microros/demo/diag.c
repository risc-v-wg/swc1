/* UART output, FreeRTOS hooks, FATAL dump and hardware probe shared by the demos */
#include "FreeRTOS.h"
#include "task.h"
#include "swc1.h"
#include "diag.h"

/* Not zero initialised: clearing 64KB over QSPI would cost about 0.2 s at boot */
uint8_t ucHeap[ configTOTAL_HEAP_SIZE ] __attribute__( ( section( ".noinit" ), aligned( 16 ) ) );

/*---------------------------------------------------------------- UART */
void prvPutc( char c )
{
    while( SWC1_UART_TXFULL & 1 ) { }
    SWC1_UART_TX = ( uint32_t ) c;
}
void prvPuts( const char * s )
{
    while( *s ) prvPutc( *s++ );
}
void prvPutDec( uint32_t v )
{
    char b[ 10 ];
    int n = 0;
    do { b[ n++ ] = '0' + v % 10; v /= 10; } while( v );
    while( n ) prvPutc( b[ --n ] );
}
void prvField( const char * s, uint32_t v )
{
    prvPuts( s );
    prvPutDec( v );
}

/*---------------------------------------------------------------- hooks */
static void prvPutHex( uint32_t v )
{
    for( int i = 28; i >= 0; i -= 4 ) prvPutc( "0123456789abcdef"[ ( v >> i ) & 15 ] );
    prvPutc( ' ' );
}

/* Last context switches: cause and mepc of the trap, task switched out, its saved sp */
#define DIAG_N    16
static struct { uint32_t cause, epc, tcb, sp; } xDiag[ DIAG_N ];
static uint32_t ulDiag;
void vDiagSwitch( void * pvTCB )
{
    uint32_t i = ulDiag++ % DIAG_N, v;
    __asm volatile ( "csrr %0, mcause" : "=r" ( v ) );
    xDiag[ i ].cause = v;
    __asm volatile ( "csrr %0, mepc" : "=r" ( v ) );
    xDiag[ i ].epc = v;
    xDiag[ i ].tcb = ( uint32_t ) pvTCB;
    xDiag[ i ].sp = *( uint32_t * ) pvTCB;
}
extern uint8_t __ram_start[], __ram_end[];     /* linker script */
static void prvDump( void )
{
    static uint8_t ucBusy;
    uint32_t * p;
    if( ucBusy++ ) return;
    prvField( "\r\nswitches=", ulDiag );
    prvField( " tick=", xTaskGetTickCount() );
    prvPuts( "\r\ncause    mepc     tcb      sp   (oldest first)\r\n" );
    for( uint32_t n = 0; n < DIAG_N; n++ )
    {
        uint32_t i = ( ulDiag + n ) % DIAG_N;
        prvPutHex( xDiag[ i ].cause ); prvPutHex( xDiag[ i ].epc );
        prvPutHex( xDiag[ i ].tcb );   prvPutHex( xDiag[ i ].sp );
        prvPuts( "\r\n" );
    }
    p = ( uint32_t * ) xTaskGetCurrentTaskHandle();
    prvPuts( "current tcb " ); prvPutHex( ( uint32_t ) p );
    if( ( ( uint32_t ) p & 3 ) == 0 && ( uint32_t ) p >= ( uint32_t ) __ram_start && ( uint32_t ) p < ( uint32_t ) __ram_end )
    {
        for( int i = 0; i < 20; i++ )
        {
            if( ( i & 7 ) == 0 ) prvPuts( "\r\n" );
            prvPutHex( p[ i ] );
        }
    }
}
void prvDie( const char * a, const char * b )
{
    portDISABLE_INTERRUPTS();
    prvDump();
    prvPuts( "\r\nFATAL " ); prvPuts( a ); prvPuts( b );
    prvPutc( 4 );
    for( ; ; ) { }
}
void vAssertFailed( const char * pcFile, int iLine )
{
    portDISABLE_INTERRUPTS();
    prvField( "\r\nassert line ", iLine );
    prvDie( " ", pcFile );
}
void vApplicationStackOverflowHook( TaskHandle_t t, char * pcName )
{
    ( void ) t;
    prvDie( "stack overflow: ", pcName );
}
void vApplicationMallocFailedHook( void )
{
    prvDie( "malloc failed", "" );
}
void freertos_risc_v_application_exception_handler( uint32_t ulCause )
{
    uint32_t ulEpc;
    __asm volatile ( "csrr %0, mepc" : "=r" ( ulEpc ) );
    portDISABLE_INTERRUPTS();
    prvField( "\r\nmcause ", ulCause );
    prvField( " mepc(dec) ", ulEpc );
    prvDie( " exception", "" );
}

/* Does this hardware handle an interrupt that coincides with an ecall? (swc1 39085ba) */
extern uint32_t ulProbe( uint32_t delay );
void prvProbe( void )
{
    uint32_t e, bad = 0, mask = 0;
    for( uint32_t d = 100; d < 900; d += 7 )
    {
        e = ulProbe( d );
        if( e ) { bad++; mask |= e; }
    }
    prvField( "RTL ecall/interrupt check: bad=", bad );
    prvField( " mask=", mask );
    prvPuts( bad ? " NG (old bitstream?)\r\n" : " OK\r\n" );
}

