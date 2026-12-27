/*
 * swc1 specific part of the FreeRTOS RISC-V port.
 *
 * The generic portASM.S / port.c are used unmodified with
 *   - chip_specific_extensions/RISCV_no_extensions  (portasmHAS_MTIME == 0)
 *   - configMTIME_BASE_ADDRESS == configMTIMECMP_BASE_ADDRESS == 0
 * so every interrupt, including the tick, arrives in
 * freertos_risc_v_application_interrupt_handler() below.
 *
 * The generic MTIME tick code cannot be used: the swc1 FRC latches its interrupt
 * status, so moving the compare value does not drop the request. It must be
 * cleared by writing 0 to bit 2 of the FRC control register.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "swc1.h"

#define MCAUSE_M_TIMER       0x80000007UL
#define MCAUSE_M_EXTERNAL    0x8000000BUL
#define MIE_MTIE             ( 1UL << 7 )
#define MIE_MEIE             ( 1UL << 11 )

#define TICK_CLOCKS          ( ( uint32_t ) ( configCPU_CLOCK_HZ / configTICK_RATE_HZ ) )

/* Initial value of the low word of the counter. Only changed by the simulation, to
 * test the 32 bit wrap (every 86 s at 50 MHz) without waiting for it. */
#ifndef configSWC1_FRC_START
    #define configSWC1_FRC_START    0UL
#endif

extern void freertos_risc_v_trap_handler( void );

/* RAM copy of the compare value */
static uint32_t ulCompareLow, ulCompareHigh;

static inline void prvAdvanceCompare( void )
{
    uint32_t ulOld = ulCompareLow;

    /* Relative to the previous compare value, not to "now": no drift, and a
     * late tick is caught up because the FRC compares with >=. */
    ulCompareLow = ulOld + TICK_CLOCKS;

    if( ulCompareLow < ulOld )
    {
        ulCompareHigh++;
        SWC1_FRC_CMP_HI = ulCompareHigh;
    }

    SWC1_FRC_CMP_LO = ulCompareLow;

    /* Clear the latched status last, after the compare value is in the future. */
    SWC1_FRC_CTL = SWC1_FRC_CTL_EN;
}

/* Overrides the weak version in port.c. Called with interrupts disabled. */
void vPortSetupTimerInterrupt( void )
{
    __asm volatile ( "csrw mtvec, %0" :: "r" ( freertos_risc_v_trap_handler ) );

    SWC1_FRC_CTL = SWC1_FRC_CTL_RST;    /* stop, zero the counter, clear status */
    SWC1_FRC_LO = configSWC1_FRC_START;
    ulCompareLow = configSWC1_FRC_START + TICK_CLOCKS;
    ulCompareHigh = 0;
    SWC1_FRC_CMP_HI = ulCompareHigh;
    SWC1_FRC_CMP_LO = ulCompareLow;
    SWC1_FRC_CTL = SWC1_FRC_CTL_EN;

    __asm volatile ( "csrs mie, %0" :: "r" ( MIE_MTIE | MIE_MEIE ) );
}

__attribute__( ( weak ) ) long lSwc1ExternalInterruptHandler( uint32_t ulStatus )
{
    ( void ) ulStatus;
    return 0;
}

/* Overrides the weak version in portASM.S, which passes mcause in a0. */
void freertos_risc_v_application_interrupt_handler( uint32_t ulCause )
{
    if( ulCause == MCAUSE_M_TIMER )
    {
        prvAdvanceCompare();

        if( xTaskIncrementTick() != pdFALSE )
        {
            vTaskSwitchContext();
        }
    }
    else if( ulCause == MCAUSE_M_EXTERNAL )
    {
        uint32_t ulStatus = SWC1_INT_ST & SWC1_INT_ALL;

        /* Acknowledge first: an event arriving during the handler is latched
         * again and taken after mret. */
        SWC1_INT_ST = ~ulStatus;

        if( lSwc1ExternalInterruptHandler( ulStatus ) != 0 )
        {
            vTaskSwitchContext();
        }
    }
}
