/*
 * FreeRTOS self test / demo for swc1.
 * Every CHECK_PERIOD ticks the check task prints one status line. Nothing in
 * here ever stops on success, so it can be left running on the board.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"
#include "swc1.h"
#include "diag.h"

#ifndef CHECK_PERIOD
#define CHECK_PERIOD    configTICK_RATE_HZ      /* 1 s */
#endif
#define QUEUE_PERIOD    2
#define TIMER_PERIOD    3

extern void vRegTest( volatile uint32_t * counter, uint32_t seed, uint32_t yield );

static volatile uint32_t ulReg[ 2 ], ulQueue, ulTimer, ulMutex, ulPin, ulRx, ulLastRx;
static volatile uint32_t ulShared, ulError;
static QueueHandle_t xQueue;
static SemaphoreHandle_t xMutex, xPinSem;

/*---------------------------------------------------------------- interrupts */
long lSwc1ExternalInterruptHandler( uint32_t ulStatus )
{
    BaseType_t xWoken = pdFALSE;

    if( ulStatus & SWC1_INT_RX )
    {
        ulLastRx = SWC1_UART_RX & 0xff;
        ulRx++;
    }
    if( ulStatus & SWC1_INT_PIN0 )
    {
        xSemaphoreGiveFromISR( xPinSem, &xWoken );
    }
    return xWoken;
}

/*---------------------------------------------------------------- tasks */
static void prvReg( void * p )
{
    uint32_t i = ( uint32_t ) p;
    vRegTest( &ulReg[ i ], 0x5a5a0000UL + ( i << 12 ), i );
}

static void prvSender( void * p )
{
    TickType_t xWake = xTaskGetTickCount();
    uint32_t n = 0;
    ( void ) p;
    for( ; ; )
    {
        xTaskDelayUntil( &xWake, QUEUE_PERIOD );
        n++;
        if( xQueueSend( xQueue, &n, 0 ) != pdPASS ) ulError |= 1;
    }
}

/* Higher priority than the sender: runs from inside xQueueSend(), i.e. this also
 * covers the yield that the kernel does in a critical section (ecall, MIE=0). */
static void prvReceiver( void * p )
{
    uint32_t n, e = 0;
    ( void ) p;
    for( ; ; )
    {
        xQueueReceive( xQueue, &n, portMAX_DELAY );
        if( n != ++e ) ulError |= 2;
        ulQueue = n;
    }
}

/* Two instances do a non atomic read-modify-write under a mutex. */
static void prvMutex( void * p )
{
    uint32_t v;
    ( void ) p;
    for( ; ; )
    {
        xSemaphoreTake( xMutex, portMAX_DELAY );
        v = ulShared;
        vTaskDelay( 1 );
        if( ulShared != v ) ulError |= 4;
        ulShared = v + 1;
        ulMutex++;
        xSemaphoreGive( xMutex );
        taskYIELD();
    }
}

static void prvPinTask( void * p )
{
    ( void ) p;
    for( ; ; )
    {
        xSemaphoreTake( xPinSem, portMAX_DELAY );
        ulPin++;
    }
}

static void prvTimer( TimerHandle_t t )
{
    ( void ) t;
    ulTimer++;
}

static void prvCheck( void * p )
{
    TickType_t xWake = xTaskGetTickCount();
    uint32_t r0 = 0, r1 = 0, q = 0, t = 0, m = 0, loops = 0, c0 = 0, c1, d;
    ( void ) p;

    for( ; ; )
    {
        xTaskDelayUntil( &xWake, CHECK_PERIOD );
        c1 = SWC1_FRC_LO;
        d = c1 - c0;     /* wake up to wake up */
        c0 = c1;

        if( ulReg[ 0 ] == r0 ) ulError |= 0x10;         /* no progress: hang or CPU overload */
        if( ulReg[ 0 ] == ~0UL ) ulError |= 0x1000;      /* register corrupted */
        if( ulReg[ 1 ] == r1 ) ulError |= 0x20;         /* no progress: hang or CPU overload */
        if( ulReg[ 1 ] == ~0UL ) ulError |= 0x2000;      /* register corrupted */
        if( ulQueue - q + 1 < CHECK_PERIOD / QUEUE_PERIOD ) ulError |= 0x40;
        if( ulTimer - t + 1 < CHECK_PERIOD / TIMER_PERIOD ) ulError |= 0x80;
        if( ulMutex == m ) ulError |= 0x100;
        if( ulShared + 1 < ulMutex ) ulError |= 0x200;
        /* after the first round, the period measured by the FRC must be right */
        if( loops && ( ( d / ( configCPU_CLOCK_HZ / configTICK_RATE_HZ ) + 1 < CHECK_PERIOD ) ||
                       ( d / ( configCPU_CLOCK_HZ / configTICK_RATE_HZ ) > CHECK_PERIOD ) ) ) ulError |= 0x400;
        r0 = ulReg[ 0 ]; r1 = ulReg[ 1 ]; q = ulQueue; t = ulTimer; m = ulMutex;

        loops++;
        SWC1_LED = loops & 7;
        prvField( "tick=", xTaskGetTickCount() );
        prvField( " reg=", r0 );
        prvField( "/", r1 );
        prvField( " q=", q );
        prvField( " tmr=", t );
        prvField( " mtx=", m );
        prvField( " pin=", ulPin );
        prvField( " rx=", ulRx );
        prvField( " clk=", d );
        prvField( ulError ? " FAIL err=" : " OK err=", ulError );
        prvPuts( "\r\n" );
#ifdef SIM_LOOPS
        if( loops == SIM_LOOPS || ulError )
        {
            SWC1_INT_EN = 0;
            vTaskDelay( 3 );    /* let the lower priority pin task catch up */
            prvField( "final pin=", ulPin );
            prvField( " rx=", ulRx );
            prvField( " lastrx=", ulLastRx );
            prvField( " heapfree=", xPortGetFreeHeapSize() );
            prvField( " stk=", uxTaskGetStackHighWaterMark( NULL ) );
            prvPuts( ulError ? "\r\nTEST FAILED\r\n" : "\r\nTEST PASSED\r\n" );
            prvPutc( 4 );
            vTaskSuspendAll();
            for( ; ; ) { }
        }
#endif
    }
}

/* port/arith.c and port/muldi3.S on the real CPU, against plain shift and add / the definition */
static void prvArithTest( void )
{
    volatile uint32_t one = 1;      /* keeps gcc from making a multiplication of the reference */
    uint32_t x = 0x12345678UL;

    for( int i = 0; i < 60; i++ )
    {
        uint64_t a, b, r = 0;
        uint32_t n, d;
        uint32_t w[ 4 ];

        for( int k = 0; k < 4; k++ ) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; w[ k ] = x >> ( ( i & 3 ) * 8 ); }
        a = ( uint64_t ) ( i & 4 ? w[ 0 ] : 0 ) << 32 | w[ 1 ];
        b = ( uint64_t ) ( i & 8 ? w[ 2 ] : 0 ) << 32 | w[ 3 ];
        for( int k = 0; k < 64; k++ ) if( ( uint32_t ) ( b >> k ) & one ) r += a << k;
        if( a * b != r ) prvDie( "64 bit multiply", "" );
        n = w[ 1 ]; d = w[ 3 ] >> ( i & 15 );
        if( n * d != ( uint32_t ) ( ( uint64_t ) n * d ) ) prvDie( "32 bit multiply", "" );
        if( d != 0 && ( ( n / d ) * d + n % d != n || n % d >= d ) ) prvDie( "divide", "" );
    }
    prvPuts( "arithmetic OK\r\n" );
}

int main( void )
{
    TimerHandle_t xTimer;

    prvPuts( "\r\nFreeRTOS " tskKERNEL_VERSION_NUMBER " on swc1 (diag)\r\n" );
    prvProbe();
    prvArithTest();

    xQueue = xQueueCreate( 4, sizeof( uint32_t ) );
    xMutex = xSemaphoreCreateMutex();
    xPinSem = xSemaphoreCreateCounting( 100, 0 );
    xTimer = xTimerCreate( "t", TIMER_PERIOD, pdTRUE, NULL, prvTimer );

    configASSERT( xTimerStart( xTimer, 0 ) == pdPASS );
    configASSERT( xTaskCreate( prvReg, "reg0", 256, ( void * ) 0, 0, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvReg, "reg1", 256, ( void * ) 1, 0, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvMutex, "mtxA", 256, NULL, 1, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvMutex, "mtxB", 256, NULL, 2, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvSender, "send", 256, NULL, 3, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvReceiver, "recv", 256, NULL, 4, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvPinTask, "pin", 256, NULL, 5, NULL ) == pdPASS );
    configASSERT( xTaskCreate( prvCheck, "check", 256, NULL, 6, NULL ) == pdPASS );

    SWC1_INT_ST = 0;
    SWC1_INT_EN = SWC1_INT_RX | SWC1_INT_PIN0;

    vTaskStartScheduler();
    prvDie( "scheduler returned", "" );
}
