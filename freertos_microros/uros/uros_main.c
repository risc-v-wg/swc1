/*
 * micro-ROS (Jazzy, rclc) on FreeRTOS / swc1. Node /swc1 with the topics of the XRCE demo:
 *   /swc1_count  std_msgs/msg/Int32  published by a timer every PUB_MS
 *   /swc1_cmd    std_msgs/msg/Int32  every value is sent back on /swc1_reply
 */
#include "FreeRTOS.h"
#include "task.h"
#include <rcl/rcl.h>
#include <rcl/error_handling.h>
#include <rclc/rclc.h>
#include <rclc/executor.h>
#include <rmw_microros/rmw_microros.h>
#include <std_msgs/msg/int32.h>
#include "../xrce/net.h"
#include "diag.h"
#include "uros_port.h"

#ifndef PUB_MS
#define PUB_MS         100
#endif
#ifndef STAT_PERIOD
#define STAT_PERIOD    ( 5 * configTICK_RATE_HZ )
#endif
#ifndef PUB_BEST_EFFORT
#define PUB_BEST_EFFORT    0                /* 1: /swc1_count without acknowledgement */
#endif
#ifndef ROS_DOMAIN
#define ROS_DOMAIN     0
#endif
#ifndef UROS_STACK
#define UROS_STACK     768                  /* words; in scratch RAM with FAST=1 */
#endif
#define CLIENT_KEY     0x5C100001u
#ifndef MAX_FAILS
#define MAX_FAILS      3                    /* publishing (1 s each) failed this often in a row: connect again */
#endif
#ifndef PING_MS
#define PING_MS        5000                 /* PUB_BEST_EFFORT: sending never fails, so ask the agent */
#endif

extern void vRegTest( volatile uint32_t * counter, uint32_t seed, uint32_t yield );

static TaskHandle_t xTask;
static StackType_t xStack[ UROS_STACK ] __attribute__( ( aligned( 16 ), section( ".noinit.fast" ) ) );
static StaticTask_t xTcb;
static volatile uint32_t ulReg, ulPub, ulCmd, ulFail, ulConn;
static uint32_t ulFailsInRow;

static rclc_support_t xSupport;
static rcl_node_t xNode;
static rcl_publisher_t xCount, xReply;
static rcl_subscription_t xCmd;
static rcl_timer_t xTimer;
static rclc_executor_t xExec;
static std_msgs__msg__Int32 xCmdMsg;
static int32_t lCount;

static void prvSend( rcl_publisher_t * p, int32_t v )
{
    std_msgs__msg__Int32 m = { .data = v };

    if( rcl_publish( p, &m, NULL ) == RCL_RET_OK )
    {
        ulPub++;
        ulFailsInRow = 0;
    }
    else
    {
        rcl_reset_error();
        ulFail++;
        ulFailsInRow++;
    }
}

static void prvOnTimer( rcl_timer_t * t, int64_t last )
{
    ( void ) last;
    if( t != NULL ) prvSend( &xCount, lCount++ );
}

static void prvOnCmd( const void * msg )
{
    ulCmd++;
    prvSend( &xReply, ( ( const std_msgs__msg__Int32 * ) msg )->data );
}

#define TRY( x )    do { rcl_ret_t r_ = ( x ); if( r_ != RCL_RET_OK ) { \
        printf( "line %d: error %d\r\n", __LINE__, ( int ) r_ ); rcl_reset_error(); return false; } } while( 0 )
/* clean up: nothing to do about an error */
#define DONE( x )   do { if( ( x ) != RCL_RET_OK ) rcl_reset_error(); } while( 0 )
int printf( const char * fmt, ... );

static bool prvCreate( rcl_allocator_t * a )
{
    const rosidl_message_type_support_t * type = ROSIDL_GET_MSG_TYPE_SUPPORT( std_msgs, msg, Int32 );
    rcl_init_options_t opt = rcl_get_zero_initialized_init_options();
    rcl_ret_t r;

    TRY( rcl_init_options_init( &opt, *a ) );
    TRY( rcl_init_options_set_domain_id( &opt, ROS_DOMAIN ) );
    TRY( rmw_uros_options_set_client_key( CLIENT_KEY, rcl_init_options_get_rmw_init_options( &opt ) ) );
    r = rclc_support_init_with_options( &xSupport, 0, NULL, &opt, a );
    DONE( rcl_init_options_fini( &opt ) );
    TRY( r );
    TRY( rclc_node_init_default( &xNode, "swc1", "", &xSupport ) );
#if PUB_BEST_EFFORT
    TRY( rclc_publisher_init_best_effort( &xCount, &xNode, type, "swc1_count" ) );
#else
    TRY( rclc_publisher_init_default( &xCount, &xNode, type, "swc1_count" ) );
#endif
    TRY( rclc_publisher_init_default( &xReply, &xNode, type, "swc1_reply" ) );
    TRY( rclc_subscription_init_default( &xCmd, &xNode, type, "swc1_cmd" ) );
    TRY( rclc_timer_init_default2( &xTimer, &xSupport, RCL_MS_TO_NS( PUB_MS ), prvOnTimer, true ) );
    TRY( rclc_executor_init( &xExec, &xSupport.context, 2, a ) );
    TRY( rclc_executor_add_timer( &xExec, &xTimer ) );
    TRY( rclc_executor_add_subscription( &xExec, &xCmd, &xCmdMsg, prvOnCmd, ON_NEW_DATA ) );
    return true;
}

/* Also cleans up after a prvCreate() that stopped half way: the rest is zero initialised. The
 * agent is gone, so do not wait for it. */
static void prvDestroy( void )
{
    rmw_context_t * c = rcl_context_get_rmw_context( &xSupport.context );

    if( c != NULL ) ( void ) rmw_uros_set_context_entity_destroy_session_timeout( c, 0 );
    DONE( rclc_executor_fini( &xExec ) );
    DONE( rcl_timer_fini( &xTimer ) );
    DONE( rcl_subscription_fini( &xCmd, &xNode ) );
    DONE( rcl_publisher_fini( &xReply, &xNode ) );
    DONE( rcl_publisher_fini( &xCount, &xNode ) );
    DONE( rcl_node_fini( &xNode ) );
    DONE( rclc_support_fini( &xSupport ) );
    rcl_reset_error();
}

static void prvPing( void )
{
#if PUB_BEST_EFFORT
    static TickType_t last;

    if( xTaskGetTickCount() - last < pdMS_TO_TICKS( PING_MS ) ) return;
    if( rmw_uros_ping_agent( 500, 2 ) == RMW_RET_OK ) ulFailsInRow = 0;
    else ulFailsInRow = MAX_FAILS;
    last = xTaskGetTickCount();
#endif
}

static void prvZero( void )
{
    xSupport = ( rclc_support_t ) { 0 };
    xSupport.context = rcl_get_zero_initialized_context();
    xNode = rcl_get_zero_initialized_node();
    xCount = xReply = rcl_get_zero_initialized_publisher();
    xCmd = rcl_get_zero_initialized_subscription();
    xTimer = rcl_get_zero_initialized_timer();
    xExec = rclc_executor_get_zero_initialized_executor();
}

static void prvUros( void * pv )
{
    rcl_allocator_t a;

    ( void ) pv;
    vNetInit();
    while( !xNetLinkUp() ) vTaskDelay( 10 );
    vUrosPortInit();
    a = rcl_get_default_allocator();
    for( ; ; )
    {
        printf( "connecting to the agent\r\n" );
        if( !xUrosDropOldSession( CLIENT_KEY ) ) continue;
        prvZero();
        if( prvCreate( &a ) )
        {
            ulConn++;
            ulFailsInRow = 0;
            printf( "connected, tick=%u heap=%u\r\n", ( unsigned ) xTaskGetTickCount(), ( unsigned ) xPortGetFreeHeapSize() );
            while( ulFailsInRow < MAX_FAILS )
            {
                ( void ) rclc_executor_spin_some( &xExec, RCL_MS_TO_NS( 100 ) );
                prvPing();
            }
            printf( "agent lost\r\n" );
        }
        prvDestroy();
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
        printf( "tick=%u conn=%u pub=%u cmd=%u fail=%u rx=%u tx=%u/%u drop=%u stk=%u heap=%u reg=%s\r\n",
                ( unsigned ) xTaskGetTickCount(), ( unsigned ) ulConn, ( unsigned ) ulPub, ( unsigned ) ulCmd,
                ( unsigned ) ulFail, ( unsigned ) ulNetRx, ( unsigned ) ulNetTx, ( unsigned ) ulNetTxErr,
                ( unsigned ) ulNetDrop, ( unsigned ) uxTaskGetStackHighWaterMark( xTask ),
                ( unsigned ) xPortGetFreeHeapSize(), v == ~0UL ? "CORRUPT" : v == r ? "starved" : "OK" );
        r = v;
    }
}

int main( void )
{
    prvPuts( "\r\nFreeRTOS " tskKERNEL_VERSION_NUMBER " on swc1, micro-ROS Jazzy\r\n" );
    prvProbe();
    xTask = xTaskCreateStatic( prvUros, "uros", UROS_STACK, NULL, 3, xStack, &xTcb );
    configASSERT( xTaskCreate( prvStat, "stat", 384, NULL, 2, NULL ) == pdPASS );
#ifndef NO_REG
    configASSERT( xTaskCreate( prvReg, "reg", 256, NULL, 0, NULL ) == pdPASS );
#endif
    vTaskStartScheduler();
    prvDie( "scheduler returned", "" );
}
