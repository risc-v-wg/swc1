#ifndef UROS_PORT_H
#define UROS_PORT_H
#include <stdbool.h>
#include <stdint.h>
void vUrosPortInit( void );                     /* allocator and transport; after vNetInit() */
bool xUrosDropOldSession( uint32_t key );       /* false: no agent */
#endif
