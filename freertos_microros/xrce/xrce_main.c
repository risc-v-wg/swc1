/*
 * Micro XRCE-DDS client on FreeRTOS / swc1. Topics use the ROS 2 naming, so ROS 2 sees them:
 *   /swc1_count  std_msgs/msg/Int32  published every PUB_MS
 *   /swc1_cmd    std_msgs/msg/Int32  subscribed; every value is sent back on /swc1_reply
 */
#include "FreeRTOS.h"
#include "task.h"
#include "diag.h"
#include "net.h"
#include "swc1_time.h"
#include <ucdr/microcdr.h>
#include <uxr/client/util/ping.h>

int printf( const char * fmt, ... );

#ifndef PUB_MS
#define PUB_MS         100
#endif
#ifndef STAT_PERIOD
#define STAT_PERIOD    ( 5 * configTICK_RATE_HZ )
#endif
/* 1: /swc1_count is sent to the agent without acknowledgement: about half the work, but a lost
 * datagram is not repeated. Suits periodic sensor values. */
#ifndef PUB_BEST_EFFORT
#define PUB_BEST_EFFORT    0
#endif
#define HISTORY        4                    /* power of two */
#define STREAM_SIZE    ( XRCE_MTU * HISTORY )
#define XRCE_STACK     576                  /* words; in scratch RAM with FAST=1 */
#ifndef LOST_MS
#define LOST_MS        5000                 /* agent silent for this long: connect again */
#endif
#define LOST_TICKS     pdMS_TO_TICKS( LOST_MS )
#ifndef ROS_DOMAIN
#define ROS_DOMAIN     0                    /* ROS_DOMAIN_ID */
#endif

extern void vRegTest( volatile uint32_t * counter, uint32_t seed, uint32_t yield );

static uxrCustomTransport xTransport;
static uxrSession xSession;
static uint8_t ucOut[ STREAM_SIZE ] __attribute__( ( aligned( 4 ) ) );
static uint8_t ucIn[ STREAM_SIZE ] __attribute__( ( aligned( 4 ) ) );
static uint8_t ucBest[ XRCE_MTU ] __attribute__( ( aligned( 4 ) ) );
static uxrStreamId xOut, xInp, xPubStream;
static uxrObjectId xWrCount, xWrReply;
static TaskHandle_t xTask;
/* In scratch RAM with FAST=1 (port/fast1_xrce_bss.ld) */
static StackType_t xStack[ XRCE_STACK ] __attribute__( ( aligned( 16 ), section( ".noinit.fast" ) ) );
static StaticTask_t xTcb;
static volatile uint32_t ulReg, ulPub, ulCmd, ulLate, ulFull, ulConn, ulBusy;
static int32_t lReply;
static volatile uint32_t ulReplyPending;

static bool prvPublish( uxrStreamId stream, uxrObjectId writer, int32_t v )
{
    ucdrBuffer ub;
    if( uxr_prepare_output_stream( &xSession, stream, writer, &ub, 4 ) == UXR_INVALID_REQUEST_ID ) return false;
    return ucdr_serialize_int32_t( &ub, v );
}

static void prvOnTopic( uxrSession * s, uxrObjectId id, uint16_t req, uxrStreamId st, ucdrBuffer * ub, uint16_t len, void * arg )
{
    ( void ) s; ( void ) id; ( void ) req; ( void ) st; ( void ) len; ( void ) arg;
    if( ucdr_deserialize_int32_t( ub, &lReply ) )
    {
        ulCmd++;
        if( !prvPublish( xOut, xWrReply, lReply ) ) ulFull++;
        ulReplyPending = 1;
    }
}

/* One request at a time: a burst of all of them does not fit in the history */
static bool prvWait( const char * what, uint16_t req )
{
    uint8_t status = UXR_STATUS_NONE;
    bool ok = req != UXR_INVALID_REQUEST_ID && uxr_run_session_until_all_status( &xSession, 3000, &req, &status, 1 );
    if( !ok ) printf( "create %s failed, status 0x%02x\r\n", what, status );
    return ok;
}

static bool prvConnect( void )
{
    static const uxrQoS_t qos = { UXR_DURABILITY_VOLATILE, UXR_RELIABILITY_RELIABLE, UXR_HISTORY_KEEP_LAST, 10 };
    static const uxrDeliveryControl dc = { UXR_MAX_SAMPLES_UNLIMITED, 0, 0, 0 };
    static const struct { const char * topic; uint8_t reader; } t[] =
    {
        { "rt/swc1_count", 0 }, { "rt/swc1_reply", 0 }, { "rt/swc1_cmd", 1 }
    };
    uxrObjectId part = uxr_object_id( 1, UXR_PARTICIPANT_ID ), pub = uxr_object_id( 1, UXR_PUBLISHER_ID );
    uxrObjectId sub = uxr_object_id( 1, UXR_SUBSCRIBER_ID ), rd = uxr_object_id( 1, UXR_DATAREADER_ID );

    uxr_init_session( &xSession, &xTransport.comm, 0x5C100001 );
    uxr_set_topic_callback( &xSession, prvOnTopic, NULL );
    if( !uxr_create_session_retries( &xSession, 3 ) ) return false;
    /* After a reset of the board only, the agent still has the previous session with this key
     * and goes on sending its data: remove it and start with a clean one. */
    uxr_delete_session_retries( &xSession, 3 );
    if( !uxr_create_session_retries( &xSession, 3 ) ) return false;
    xOut = uxr_create_output_reliable_stream( &xSession, ucOut, sizeof( ucOut ), HISTORY );
#if PUB_BEST_EFFORT
    xPubStream = uxr_create_output_best_effort_stream( &xSession, ucBest, sizeof( ucBest ) );
#else
    xPubStream = xOut;
#endif
    xInp = uxr_create_input_reliable_stream( &xSession, ucIn, sizeof( ucIn ), HISTORY );
    xWrCount = uxr_object_id( 1, UXR_DATAWRITER_ID );
    xWrReply = uxr_object_id( 2, UXR_DATAWRITER_ID );

    if( !prvWait( "participant", uxr_buffer_create_participant_bin( &xSession, xOut, part, ROS_DOMAIN, "swc1", UXR_REPLACE ) ) ||
        !prvWait( "publisher", uxr_buffer_create_publisher_bin( &xSession, xOut, pub, part, UXR_REPLACE ) ) ||
        !prvWait( "subscriber", uxr_buffer_create_subscriber_bin( &xSession, xOut, sub, part, UXR_REPLACE ) ) ) return false;
    for( uint16_t i = 0; i < 3; i++ )
    {
        uxrObjectId topic = uxr_object_id( i + 1, UXR_TOPIC_ID );
        if( !prvWait( t[ i ].topic, uxr_buffer_create_topic_bin( &xSession, xOut, topic, part, t[ i ].topic,
                                                               "std_msgs::msg::dds_::Int32_", UXR_REPLACE ) ) ) return false;
        if( !prvWait( "reader/writer", t[ i ].reader ?
                uxr_buffer_create_datareader_bin( &xSession, xOut, rd, sub, topic, qos, UXR_REPLACE ) :
                uxr_buffer_create_datawriter_bin( &xSession, xOut, uxr_object_id( i + 1, UXR_DATAWRITER_ID ), pub, topic, qos, UXR_REPLACE ) ) )
            return false;
    }
    return uxr_buffer_request_data( &xSession, xOut, rd, xInp, &dc ) != UXR_INVALID_REQUEST_ID;
}

static void prvXrce( void * pv )
{
    TickType_t next, ok, ping;
    int32_t n = 0, wait;

    ( void ) pv;
    ( void ) ping;
    vNetInit();
    while( !xNetLinkUp() ) vTaskDelay( 10 );
    vNetTransportInit( &xTransport );
    for( ; ; )
    {
        printf( "connecting to the agent\r\n" );
        if( !prvConnect() ) continue;
        ulConn++;
        printf( "connected, tick=%u\r\n", ( unsigned ) xTaskGetTickCount() );
        next = ok = xTaskGetTickCount();
        ping = next;
        for( ; ; )
        {
            if( ( int32_t ) ( xTaskGetTickCount() - next ) >= 0 )
            {
                if( xTaskGetTickCount() - next > 1 ) ulLate++;
                next += pdMS_TO_TICKS( PUB_MS );
                if( ( int32_t ) ( xTaskGetTickCount() - next ) > 0 ) next = xTaskGetTickCount();
                if( prvPublish( xPubStream, xWrCount, n ) )
                {
                    n++;
                    ulPub++;
                    ok = xTaskGetTickCount();
                }
                else
                {
                    ulFull++;               /* history full: no acknowledgement for a while */
                    if( xTaskGetTickCount() - ok > LOST_TICKS ) break;
                }
            }
#if PUB_BEST_EFFORT
            /* sending never fails here, so ask the agent */
            if( xTaskGetTickCount() - ping >= LOST_TICKS )
            {
                if( !uxr_ping_agent_session( &xSession, 500, 2 ) ) break;
                ping = xTaskGetTickCount();
            }
#endif
            wait = ( int32_t ) ( next - xTaskGetTickCount() );
            if( ulReplyPending ) { ulReplyPending = 0; wait = 0; }
            /* sends what is buffered, then waits for one message */
            uxr_run_session_until_timeout( &xSession, wait > 0 ? wait * ( int32_t ) portTICK_PERIOD_MS : 0 );
        }
        printf( "agent lost\r\n" );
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
        printf( "tick=%u conn=%u pub=%u cmd=%u late=%u full=%u rx=%u tx=%u/%u drop=%u stk=%u reg=%s\r\n",
                ( unsigned ) xTaskGetTickCount(), ( unsigned ) ulConn, ( unsigned ) ulPub, ( unsigned ) ulCmd,
                ( unsigned ) ulLate, ( unsigned ) ulFull, ( unsigned ) ulNetRx, ( unsigned ) ulNetTx,
                ( unsigned ) ulNetTxErr, ( unsigned ) ulNetDrop, ( unsigned ) uxTaskGetStackHighWaterMark( xTask ),
                v == ~0UL ? "CORRUPT" : v == r ? "starved" : "OK" );
        r = v;
    }
}

int main( void )
{
    prvPuts( "\r\nFreeRTOS " tskKERNEL_VERSION_NUMBER " on swc1, Micro XRCE-DDS client " UXR_CLIENT_VERSION_STR "\r\n" );
    prvProbe();
    xTask = xTaskCreateStatic( prvXrce, "xrce", XRCE_STACK, NULL, 3, xStack, &xTcb );
    configASSERT( xTaskCreate( prvStat, "stat", 384, NULL, 2, NULL ) == pdPASS );
#ifndef NO_REG
    configASSERT( xTaskCreate( prvReg, "reg", 256, NULL, 0, NULL ) == pdPASS );
#endif
    vTaskStartScheduler();
    prvDie( "scheduler returned", "" );
}
