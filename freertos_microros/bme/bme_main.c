/*
 * Thermometer: BME280 (bit-banged I2C) -> micro-ROS topic, on FreeRTOS / swc1. Node /swc1:
 *   /swc1/temperature  sensor_msgs/msg/Temperature, every PERIOD_MS
 *
 * The I2C driver is ../drivers/sensor. One reading takes about 0.25 s
 * of busy waiting, so it has its own task below the micro-ROS task; a queue connects the two.
 * SCL = GPIO[1], SDA = GPIO[2]; only the sensor task uses the GPIO registers.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <rcl/rcl.h>
#include <rcl/error_handling.h>
#include <rclc/rclc.h>
#include <rclc/executor.h>
#include <rmw_microros/rmw_microros.h>
#include <sensor_msgs/msg/temperature.h>
#include "../xrce/net.h"
#include "../uros/uros_port.h"
#include "diag.h"
#include "gpio_ctrl.h"
#include "i2c_ctrl.h"
#include "sensor.h"

#ifndef PERIOD_MS
#define PERIOD_MS      1000                 /* the BME280 measures once a second */
#endif
#ifndef STAT_PERIOD
#define STAT_PERIOD    ( 5 * configTICK_RATE_HZ )
#endif
#ifndef ROS_DOMAIN
#define ROS_DOMAIN     0
#endif
#ifndef UROS_STACK
#define UROS_STACK     768                  /* words; in scratch RAM with FAST=1 */
#endif
#define POLL_MS        50                   /* look for a new reading this often */
#ifndef CHECK_MS
#define CHECK_MS       5000                 /* nothing sent for this long: ask whether the agent is there */
#endif
#define SYNC_MS        30000                /* take over the time of the agent this often */
#ifndef MAX_FAILS
#define MAX_FAILS      3
#endif
#define CLIENT_KEY     0x5C100001u
#define BME280_ADDR    0x76u

typedef struct { int32_t temp; TickType_t at; } Reading_t;      /* 0.01 degC */

int printf( const char * fmt, ... );

static TaskHandle_t xTask, xSensorTask;
static StackType_t xStack[ UROS_STACK ] __attribute__( ( aligned( 16 ), section( ".noinit.fast" ) ) );
static StaticTask_t xTcb;
static QueueHandle_t xReadings;             /* length 1: always the latest */
static volatile uint32_t ulRead, ulReadErr, ulPub, ulFail, ulConn;
static volatile int32_t lLast;
static uint32_t ulFailsInRow;
static TickType_t xLastOk;

/*------------------------------------------------- sensor task */
/* Chip id: tells a missing sensor, or an SDA stuck at 0, from a working one */
static int prvChipId( void )
{
    uint8_t reg = 0xd0, id = 0;

    gpio_init();
    i2c_init();
    if( i2c_write( BME280_ADDR, &reg, 1 ) != 1 || i2c_read( BME280_ADDR, &id, 1 ) != 1 ) return -1;
    return id;
}

static void prvSensor( void * pv )
{
    TickType_t t = xTaskGetTickCount();
    bool ready = false;

    ( void ) pv;
    for( ; ; )
    {
        Reading_t r;
        int32_t hum, press;

        if( !ready )
        {
            int id = prvChipId();

            if( id != 0x60 && id != 0x58 )      /* BME280, BMP280 */
                printf( "no BME280 at 0x76 (id=%d), check SCL=GPIO1 SDA=GPIO2 3.3V GND\r\n", id );
            else ready = sensor_init();
            if( ready ) printf( "BME280 ready\r\n" );
            else ulReadErr++;
        }
        if( ready )
        {
            r.at = xTaskGetTickCount();
            if( sensor_read( &r.temp, &hum, &press ) && r.temp >= -4000 && r.temp <= 8500 )
            {
                ulRead++;
                lLast = r.temp;
                ( void ) xQueueOverwrite( xReadings, &r );
            }
            else
            {
                ulReadErr++;
                ready = false;
            }
        }
        /* always lets the tasks below run, even if a period is too short for the reading */
        if( xTaskDelayUntil( &t, pdMS_TO_TICKS( PERIOD_MS ) ) == pdFALSE )
        {
            vTaskDelay( 2 );
            t = xTaskGetTickCount();
        }
    }
}

/*------------------------------------------------- micro-ROS task */
static rclc_support_t xSupport;
static rcl_node_t xNode;
static rcl_publisher_t xPub;
static rcl_timer_t xTimer;
static rclc_executor_t xExec;

static void prvOnTimer( rcl_timer_t * t, int64_t last )
{
    static char frame[] = "bme280";
    sensor_msgs__msg__Temperature m = { 0 };
    Reading_t r;
    int64_t ms;

    ( void ) last;
    if( t == NULL || xQueueReceive( xReadings, &r, 0 ) != pdTRUE ) return;
    if( rmw_uros_epoch_synchronized() )
    {
        ms = rmw_uros_epoch_millis() - ( int64_t ) ( ( xTaskGetTickCount() - r.at ) * portTICK_PERIOD_MS );
        m.header.stamp.sec = ( int32_t ) ( ms / 1000 );
        m.header.stamp.nanosec = ( uint32_t ) ( ms - ( int64_t ) m.header.stamp.sec * 1000 ) * 1000000u;
    }
    m.header.frame_id.data = frame;
    m.header.frame_id.size = sizeof frame - 1;
    m.header.frame_id.capacity = sizeof frame;
    m.temperature = r.temp / 100.0;
    if( rcl_publish( &xPub, &m, NULL ) == RCL_RET_OK )
    {
        ulPub++;
        ulFailsInRow = 0;
        xLastOk = xTaskGetTickCount();
    }
    else
    {
        rcl_reset_error();
        ulFail++;
        ulFailsInRow++;
    }
}

#define TRY( x )    do { rcl_ret_t r_ = ( x ); if( r_ != RCL_RET_OK ) { \
        printf( "line %d: error %d\r\n", __LINE__, ( int ) r_ ); rcl_reset_error(); return false; } } while( 0 )
/* clean up: nothing to do about an error */
#define DONE( x )   do { if( ( x ) != RCL_RET_OK ) rcl_reset_error(); } while( 0 )

static bool prvCreate( rcl_allocator_t * a )
{
    rcl_init_options_t opt = rcl_get_zero_initialized_init_options();
    rcl_ret_t r;

    TRY( rcl_init_options_init( &opt, *a ) );
    TRY( rcl_init_options_set_domain_id( &opt, ROS_DOMAIN ) );
    TRY( rmw_uros_options_set_client_key( CLIENT_KEY, rcl_init_options_get_rmw_init_options( &opt ) ) );
    r = rclc_support_init_with_options( &xSupport, 0, NULL, &opt, a );
    DONE( rcl_init_options_fini( &opt ) );
    TRY( r );
    TRY( rclc_node_init_default( &xNode, "swc1", "", &xSupport ) );
    TRY( rclc_publisher_init_default( &xPub, &xNode, ROSIDL_GET_MSG_TYPE_SUPPORT( sensor_msgs, msg, Temperature ), "swc1/temperature" ) );
    TRY( rclc_timer_init_default2( &xTimer, &xSupport, RCL_MS_TO_NS( POLL_MS ), prvOnTimer, true ) );
    TRY( rclc_executor_init( &xExec, &xSupport.context, 1, a ) );
    TRY( rclc_executor_add_timer( &xExec, &xTimer ) );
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
    DONE( rcl_publisher_fini( &xPub, &xNode ) );
    DONE( rcl_node_fini( &xNode ) );
    DONE( rclc_support_fini( &xSupport ) );
}

static void prvZero( void )
{
    xSupport = ( rclc_support_t ) { 0 };
    xSupport.context = rcl_get_zero_initialized_context();
    xNode = rcl_get_zero_initialized_node();
    xPub = rcl_get_zero_initialized_publisher();
    xTimer = rcl_get_zero_initialized_timer();
    xExec = rclc_executor_get_zero_initialized_executor();
}

static void prvRun( void )
{
    TickType_t sync = xTaskGetTickCount();

    ( void ) rmw_uros_sync_session( 500 );
    xLastOk = xTaskGetTickCount();
    ulFailsInRow = 0;
    while( ulFailsInRow < MAX_FAILS )
    {
        ( void ) rclc_executor_spin_some( &xExec, RCL_MS_TO_NS( 100 ) );
        if( xTaskGetTickCount() - xLastOk >= pdMS_TO_TICKS( CHECK_MS ) )    /* no readings to send */
        {
            if( rmw_uros_ping_agent( 500, 2 ) != RMW_RET_OK ) return;
            xLastOk = xTaskGetTickCount();
        }
        if( xTaskGetTickCount() - sync >= pdMS_TO_TICKS( SYNC_MS ) )
        {
            ( void ) rmw_uros_sync_session( 500 );
            sync = xTaskGetTickCount();
        }
    }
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
            printf( "connected, tick=%u heap=%u\r\n", ( unsigned ) xTaskGetTickCount(), ( unsigned ) xPortGetFreeHeapSize() );
            prvRun();
            printf( "agent lost\r\n" );
        }
        prvDestroy();
    }
}

static void prvStat( void * pv )
{
    ( void ) pv;
    for( ; ; )
    {
        int32_t v;
        unsigned a;

        vTaskDelay( STAT_PERIOD );
        v = lLast;
        a = ( unsigned ) ( v < 0 ? -v : v );        /* this printf has no %02d */
        printf( "tick=%u temp=%s%d.%d%d read=%u/%u conn=%u pub=%u fail=%u tx=%u/%u drop=%u stk=%u/%u heap=%u\r\n",
                ( unsigned ) xTaskGetTickCount(), v < 0 ? "-" : "", ( int ) ( a / 100 ), ( int ) ( a / 10 % 10 ), ( int ) ( a % 10 ),
                ( unsigned ) ulRead, ( unsigned ) ulReadErr, ( unsigned ) ulConn, ( unsigned ) ulPub, ( unsigned ) ulFail,
                ( unsigned ) ulNetTx, ( unsigned ) ulNetTxErr, ( unsigned ) ulNetDrop,
                ( unsigned ) uxTaskGetStackHighWaterMark( xTask ), ( unsigned ) uxTaskGetStackHighWaterMark( xSensorTask ),
                ( unsigned ) xPortGetFreeHeapSize() );
    }
}

int main( void )
{
    prvPuts( "\r\nFreeRTOS " tskKERNEL_VERSION_NUMBER " on swc1, BME280 -> micro-ROS Jazzy\r\n" );
    prvProbe();
    xReadings = xQueueCreate( 1, sizeof( Reading_t ) );
    configASSERT( xReadings != NULL );
    xTask = xTaskCreateStatic( prvUros, "uros", UROS_STACK, NULL, 3, xStack, &xTcb );
    configASSERT( xTaskCreate( prvSensor, "sensor", 384, NULL, 2, &xSensorTask ) == pdPASS );
    configASSERT( xTaskCreate( prvStat, "stat", 384, NULL, 1, NULL ) == pdPASS );
    vTaskStartScheduler();
    prvDie( "scheduler returned", "" );
}
