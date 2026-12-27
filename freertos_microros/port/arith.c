/* 32 bit multiply / divide for RV32I, replacing the libgcc versions. Same results, but fast for
 * the usual cases: small factors, power of two divisors, quotients of few bits. */
#include <stdint.h>
#ifndef FN
#define FN( x ) x
#endif

uint32_t FN( __mulsi3 )( uint32_t a, uint32_t b )
{
    uint32_t r = 0;

    if( b > a ) { uint32_t t = a; a = b; b = t; }
    while( b != 0 )
    {
        if( b & 1 ) r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}

static inline __attribute__( ( always_inline ) ) uint32_t prvDiv( uint32_t n, uint32_t d, uint32_t * rem )
{
    uint32_t q = 0, bit = 1;

    if( d == 0 ) { *rem = n; return UINT32_MAX; }  /* as the div instruction */
    if( ( d & ( d - 1 ) ) == 0 )
    {
        *rem = n & ( d - 1 );
        while( ( d >>= 1 ) != 0 ) n >>= 1;
        return n;
    }
    while( d < n && ( int32_t ) d >= 0 ) { d <<= 1; bit <<= 1; }
    while( bit != 0 )
    {
        if( n >= d ) { n -= d; q |= bit; }
        d >>= 1;
        bit >>= 1;
    }
    *rem = n;
    return q;
}

uint32_t FN( __udivsi3 )( uint32_t n, uint32_t d )
{
    uint32_t r;
    return prvDiv( n, d, &r );
}

uint32_t FN( __umodsi3 )( uint32_t n, uint32_t d )
{
    uint32_t r;

    if( ( d & ( d - 1 ) ) == 0 ) return d == 0 ? n : n & ( d - 1 );
    ( void ) prvDiv( n, d, &r );
    return r;
}

int32_t FN( __divsi3 )( int32_t n, int32_t d )
{
    uint32_t q = FN( __udivsi3 )( n < 0 ? 0u - ( uint32_t ) n : ( uint32_t ) n, d < 0 ? 0u - ( uint32_t ) d : ( uint32_t ) d );
    return ( int32_t ) ( d != 0 && ( n ^ d ) < 0 ? 0u - q : q );
}

int32_t FN( __modsi3 )( int32_t n, int32_t d )
{
    uint32_t r = FN( __umodsi3 )( n < 0 ? 0u - ( uint32_t ) n : ( uint32_t ) n, d < 0 ? 0u - ( uint32_t ) d : ( uint32_t ) d );
    return ( int32_t ) ( n < 0 ? 0u - r : r );
}
