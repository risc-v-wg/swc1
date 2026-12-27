#ifndef DIAG_H
#define DIAG_H
#include <stdint.h>
void prvPutc( char c );
void prvPuts( const char * s );
void prvPutDec( uint32_t v );
void prvField( const char * s, uint32_t v );
void prvDie( const char * a, const char * b );
void prvProbe( void );      /* call before the scheduler is started */
#endif
