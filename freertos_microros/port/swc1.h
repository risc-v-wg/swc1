/* swc1 I/O register map (see swc1/README.md) */
#ifndef SWC1_H
#define SWC1_H
#include <stdint.h>

#define SWC1_REG( a )       ( *( volatile uint32_t * ) ( a ) )

/* Free run counter (64 bit, counts CPU clocks) */
#define SWC1_FRC_LO         SWC1_REG( 0xC000F800UL )
#define SWC1_FRC_HI         SWC1_REG( 0xC000F804UL )
#define SWC1_FRC_CMP_LO     SWC1_REG( 0xC000F808UL )
#define SWC1_FRC_CMP_HI     SWC1_REG( 0xC000F80CUL )
#define SWC1_FRC_CTL        SWC1_REG( 0xC000F810UL )
#define SWC1_FRC_CTL_EN     ( 1UL << 0 )
#define SWC1_FRC_CTL_RST    ( 1UL << 1 )
#define SWC1_FRC_CTL_INT    ( 1UL << 2 )    /* write 0 to clear */

/* External interrupts. Status: writing 0 to a bit clears it, 1 keeps it. */
#define SWC1_INT_EN         SWC1_REG( 0xC000FA00UL )
#define SWC1_INT_ST         SWC1_REG( 0xC000FA04UL )
#define SWC1_INT_RX         ( 1UL << 0 )
#define SWC1_INT_PIN0       ( 1UL << 1 )
#define SWC1_INT_RX2        ( 1UL << 2 )
#define SWC1_INT_ALL        ( SWC1_INT_RX | SWC1_INT_PIN0 | SWC1_INT_RX2 )

/* UART */
#define SWC1_UART_TX        SWC1_REG( 0xC000FC00UL )
#define SWC1_UART_TXFULL    SWC1_REG( 0xC000FC04UL )
#define SWC1_UART_RX        SWC1_REG( 0xC000FC0CUL )

/* LED (3 bit) */
#define SWC1_LED            SWC1_REG( 0xC000FE00UL )

/* Called from the trap handler, interrupts disabled, on the ISR stack, with the
 * already acknowledged status bits. Return non-zero to request a context switch
 * (i.e. return xHigherPriorityTaskWoken). Weak default: ignore. */
long lSwc1ExternalInterruptHandler( uint32_t ulStatus );

#endif
