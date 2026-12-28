// Shared by the native runtime and the MapForge placement reader.
#pragma once
#include <stdint.h>
#include <string.h>

static uint32_t SWFX_Rot( uint32_t x, int k ) { return ( x << k ) | ( x >> ( 32 - k ) ); }

static uint64_t SWFX_Lookup3( const char *s, size_t length ) {
	uint32_t a = 0xDEADBEEFu + (uint32_t)length, b = a, c = a, w[3];
	size_t at = 0;
	for ( ;; at += 12 ) {
		const size_t left = length - at;
		memset( w, 0, sizeof( w ) );
		for ( size_t i = 0; i < 12 && i < left; i++ ) w[i >> 2] |= (uint32_t)(unsigned char)s[at + i] << ( 8 * ( i & 3 ) );
		a += w[0]; b += w[1]; c += w[2];
		if ( left <= 12 ) break;
		a -= c; a ^= SWFX_Rot( c, 4 ); c += b;
		b -= a; b ^= SWFX_Rot( a, 6 ); a += c;
		c -= b; c ^= SWFX_Rot( b, 8 ); b += a;
		a -= c; a ^= SWFX_Rot( c, 16 ); c += b;
		b -= a; b ^= SWFX_Rot( a, 19 ); a += c;
		c -= b; c ^= SWFX_Rot( b, 4 ); b += a;
	}
	if ( length ) {
		c ^= b; c -= SWFX_Rot( b, 14 );
		a ^= c; a -= SWFX_Rot( c, 11 );
		b ^= a; b -= SWFX_Rot( a, 25 );
		c ^= b; c -= SWFX_Rot( b, 16 );
		a ^= c; a -= SWFX_Rot( c, 4 );
		b ^= a; b -= SWFX_Rot( a, 14 );
		c ^= b; c -= SWFX_Rot( b, 24 );
	}
	return ( (uint64_t)b << 32 ) | c;
}
