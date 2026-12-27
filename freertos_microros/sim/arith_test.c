/* Host check of port/arith.c against the native operators (RISC-V results for /0 and overflow) */
#include <stdio.h>
#include <stdlib.h>
#define FN( x ) t##x
#include "../port/arith.c"
static uint32_t rnd( void ) { uint32_t v = ( uint32_t ) random() << 16 ^ ( uint32_t ) random(); switch( random() & 7 ) { case 0: return v >> ( random() & 31 ); case 1: return 1u << ( random() & 31 ); case 2: return ( 1u << ( random() & 31 ) ) - 1; case 3: return 0u - ( v >> ( random() & 31 ) ); case 4: return random() & 3; default: return v; } }
int main( void )
{
    for( long i = 0; i < 20000000; i++ )
    {
        uint32_t a = rnd(), b = rnd(); int32_t sa = ( int32_t ) a, sb = ( int32_t ) b;
        int ovf = a == 0x80000000u && b == ~0u;
        uint32_t q = b ? a / b : ~0u, r = b ? a % b : a;
        int32_t sq = b == 0 ? -1 : ovf ? sa : sa / sb, sr = b == 0 ? sa : ovf ? 0 : sa % sb;
        if( t__mulsi3( a, b ) != a * b || t__udivsi3( a, b ) != q || t__umodsi3( a, b ) != r || t__divsi3( sa, sb ) != sq || t__modsi3( sa, sb ) != sr )
        { printf( "NG %08x %08x\n", a, b ); return 1; }
    }
    puts( "arith OK" );
    return 0;
}
