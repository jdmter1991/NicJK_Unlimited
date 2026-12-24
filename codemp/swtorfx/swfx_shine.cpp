// What a projector throws onto a surface, worked out at the corners of small pieces of it.
#include "swfx.h"
#include <algorithm>
#include <math.h>
#include <string.h>

namespace swfx {

static float Dot( const Vec3 &a, const Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static Vec3 Less( const Vec3 &a, const Vec3 &b ) { return Vec3( a.x - b.x, a.y - b.y, a.z - b.z ); }
static float Clamp( float x ) { return x > 0 ? x < 1 ? x : 1 : 0; }

// A picture of GRID * GRID colours, repeated without end.
void SmallAt( const unsigned char *grid, float u, float v, float rgba[4] ) {
	enum { N = Model::GRID };
	u = ( u - floorf( u ) ) * N - 0.5f;
	v = ( v - floorf( v ) ) * N - 0.5f;
	const int	x = (int)floorf( u ), y = (int)floorf( v );
	const float	fx = u - x, fy = v - y;
	const int	x0 = x & ( N - 1 ), x1 = ( x + 1 ) & ( N - 1 ), y0 = ( y & ( N - 1 ) ) * N, y1 = ( ( y + 1 ) & ( N - 1 ) ) * N;
	const unsigned char *a = &grid[( y0 + x0 ) * 4], *b = &grid[( y0 + x1 ) * 4], *c = &grid[( y1 + x0 ) * 4], *d = &grid[( y1 + x1 ) * 4];
	for ( int k = 0; k < 4; k++ ) rgba[k] = ( ( a[k] * ( 1 - fx ) + b[k] * fx ) * ( 1 - fy ) + ( c[k] * ( 1 - fx ) + d[k] * fx ) * fy ) / 255;
}

bool Small::Read( const std::string &data ) {
	if ( data.size() != 8 + sizeof( grid ) || memcmp( data.data(), "SWG1", 4 ) ) return false;
	memcpy( &detail, data.data() + 4, 4 );
	memcpy( grid, data.data() + 8, sizeof( grid ) );
	return detail >= 0 && detail <= 1;
}

/*
Colour and strength of one layer here, and the place on its picture. A picture that lies on from three sides is drawn once for each of them:
plane 0 is seen along x, 1 along y, 2 along z. The shader weights them by the squares of the normal. Of a figure at rest it takes the normal as it is
stored, 0 to 1 with a half for nothing, so that what looks up, left or forward gets nearly one picture alone and what looks the other way a mixture.
*/
void Shine::Layer::At( const Spot &x, int plane, bool twoSided, float uv[2], float rgba[4] ) const {
	const Vec3	d = Less( x.p, at.pos );
	const float	h[3] = { half.x, half.y, half.z };
	float		q[3] = { Dot( d, at.ax ), Dot( d, at.ay ), Dot( d, at.az ) };
	float		s = 1;

	for ( int k = 0; k < 3; k++ ) {
		q[k] = h[k] > 0 ? q[k] / h[k] : 2;
		s *= Clamp( 4 - 4 * fabsf( q[k] ) );
	}
	if ( shape == 'u' ) {
		for ( int k = 0; k < 2; k++ ) uv[k] = tile[k] * x.st[k] + scroll[k];
	} else if ( shape == 'c' || shape == 's' ) {
		float n[3], sum = 0;
		if ( shape == 's' ) {
			const float r[3] = { x.rest.x, x.rest.y, x.rest.z }, m[3] = { x.restNormal.x, x.restNormal.y, x.restNormal.z };
			for ( int k = 0; k < 3; k++ ) {
				q[k] = h[k] > 0 ? r[k] / h[k] : 0;
				n[k] = h[k] > 0 ? ( m[k] + 1 ) * 0.5f / h[k] : 0;
			}
			uv[0] = ( plane == 0 ? tile[1] * q[1] + scroll[1] : tile[0] * q[0] + scroll[0] );
			uv[1] = ( plane == 2 ? tile[1] * q[1] + scroll[1] : tile[0] * q[2] + scroll[0] );
		} else {
			n[0] = Dot( x.normal, at.ax );
			n[1] = Dot( x.normal, at.ay );
			n[2] = Dot( x.normal, at.az );
			uv[0] = ( tile[0] * q[plane == 0 ? 1 : 0] + 1 ) * 0.5f + scroll[0];
			uv[1] = plane == 2 ? ( tile[0] * q[1] + 1 ) * 0.5f + scroll[0] : ( tile[1] * q[2] + 1 ) * 0.5f + scroll[1];
			const float	far = sqrtf( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] );
			float		slope = far > 0 ? ( n[0] * q[0] + n[1] * q[1] + n[2] * q[2] ) / far : 0;
			if ( twoSided ) slope = fabsf( slope );
			s *= start - stop > 1e-4f ? Clamp( ( slope - stop ) / ( start - stop ) ) : slope > stop ? 1.0f : 0.0f;
		}
		for ( int k = 0; k < 3; k++ ) sum += n[k] * n[k];
		s *= sum > 0 ? n[plane] * n[plane] / sum : 0;
	} else {
		float slope = Dot( x.normal, at.az );
		uv[0] = ( tile[0] * q[0] + 1 ) * 0.5f + scroll[0];
		uv[1] = ( tile[1] * q[1] + 1 ) * 0.5f + scroll[1];
		if ( twoSided ) slope = fabsf( slope );
		s *= start - stop > 1e-4f ? Clamp( ( slope - stop ) / ( start - stop ) ) : slope > stop ? 1.0f : 0.0f;
	}
	if ( shape != 'u' ) s *= Clamp( Dot( x.normal, x.toEye ) * ( facing - edge ) + edge );
	for ( int k = 0; k < 3; k++ ) rgba[k] = color[k];
	rgba[3] = color[3] * s;
}

// The whole layer here, picture and all.
void Shine::Layer::Look( const Small &small, const Spot &x, bool twoSided, float rgba[4] ) const {
	const int	planes = Planes();
	float		uv[2], c[4], g[4], w = 0, rgb[3] = { 0, 0, 0 }, a = 0;

	for ( int i = 0; i < planes; i++ ) {
		At( x, i, twoSided, uv, c );
		if ( c[3] <= 0 ) continue;
		SmallAt( small.grid, uv[0], uv[1], g );
		for ( int k = 0; k < 3; k++ ) rgb[k] += c[k] * g[k] * c[3];
		a += c[3] * g[3];
		w += c[3];
	}
	for ( int k = 0; k < 3; k++ ) rgba[k] = w > 0 ? rgb[k] / w : 0;
	rgba[3] = a;
}

int Shine::Passes( const Small *const small[2] ) const {
	if ( layers < 2 ) return layer[0].Planes();
	if ( join == 'm' && small[0] && small[1] ) return layer[Drawn( 0, small )].Planes();
	return layer[0].Planes() + layer[1].Planes();
}

// Which layer's own picture is drawn: of two that are multiplied the finer one, the other one is taken from its small picture.
int Shine::Drawn( int pass, const Small *const small[2], int *plane ) const {
	int own = 0;

	if ( layers == 2 && join == 'm' && small[0] && small[1] ) {
		own = small[1]->detail * std::max( layer[1].tile[0], layer[1].tile[1] ) > small[0]->detail * std::max( layer[0].tile[0], layer[0].tile[1] );
	} else if ( layers == 2 && pass >= layer[0].Planes() ) {
		own = 1;
		pass -= layer[0].Planes();
	}
	if ( plane ) *plane = pass;
	return own;
}

// rgb may go beyond 1. False when nothing is to be seen here.
bool Shine::At( int pass, const Small *const small[2], const Spot &x, float uv[2], float rgba[4], float other[4] ) const {
	int			plane;
	const int	own = Drawn( pass, small, &plane );
	float		space[4], *c = other ? other : space;

	layer[own].At( x, plane, two, uv, rgba );
	if ( layers == 2 && small[!own] && ( join == 'm' || ( join == 'b' && additive && own == 0 ) ) ) {
		if ( !other || other[0] < 0 ) layer[!own].Look( *small[!own], x, two, c );
		if ( join == 'm' ) for ( int k = 0; k < 4; k++ ) rgba[k] *= c[k];
		else rgba[3] *= 1 - Clamp( c[3] );
	}
	return rgba[3] > 0.002f;
}

// Every layer fades to nothing at the sides of its own box. A little more than that, for the rounding.
bool Shine::Holds( const Vec3 &p ) const {
	for ( int i = 0; i < layers; i++ ) {
		const Layer	&l = layer[i];
		const Vec3	d = Less( p, l.at.pos );
		if ( fabsf( Dot( d, l.at.ax ) ) <= l.half.x * 1.001f && fabsf( Dot( d, l.at.ay ) ) <= l.half.y * 1.001f && fabsf( Dot( d, l.at.az ) ) <= l.half.z * 1.001f ) return true;
	}
	return false;
}

// What of it lies where dot( p, axis ) >= at, or <= at with a sign of -1.
void Chop( const Poly &in, const Vec3 &axis, float at, float sign, Poly &out ) {
	out.clear();
	for ( size_t i = 0; i < in.size(); i++ ) {
		const Vec3	&a = in[i], &b = in[( i + 1 ) % in.size()];
		const float	x = ( Dot( a, axis ) - at ) * sign, y = ( Dot( b, axis ) - at ) * sign;
		if ( x >= 0 ) out.push_back( a );
		if ( ( x > 0 && y < 0 ) || ( x < 0 && y > 0 ) ) {
			const float k = x / ( x - y );
			out.push_back( Vec3( a.x + ( b.x - a.x ) * k, a.y + ( b.y - a.y ) * k, a.z + ( b.z - a.z ) * k ) );
		}
	}
}

// Cuts a flat convex piece of a surface into the cells of the projector's box, so that what is worked out at the corners holds in between.
void Shine::Cut( const Vec3 *points, int count, std::vector<Vec3> &out, std::vector<int> &counts ) const {
	Poly		all( points, points + count ), column, cell, spare;
	const float	half[2] = { reach.x, reach.y };
	const Vec3	*axis[2] = { &at.ax, &at.ay };
	float		from[2], step[2];
	int			lo[2], hi[2];

	for ( int k = 0; k < 2; k++ ) {
		from[k] = Dot( at.pos, *axis[k] ) - half[k];
		step[k] = half[k] * 2 / CELLS;
	}
	if ( !( step[0] > 0 && step[1] > 0 ) || count < 3 ) return;
	for ( int k = 0; k < 2; k++ ) {
		float least = 1e30f, most = -1e30f;
		for ( size_t i = 0; i < all.size(); i++ ) {
			const float d = Dot( all[i], *axis[k] );
			least = std::min( least, d );
			most = std::max( most, d );
		}
		lo[k] = std::max( 0, (int)floorf( ( least - from[k] ) / step[k] ) );
		hi[k] = std::min( (int)CELLS - 1, (int)floorf( ( most - from[k] ) / step[k] ) );
	}
	for ( int x = lo[0]; x <= hi[0]; x++ ) {
		Chop( all, at.ax, from[0] + step[0] * x, 1, spare );
		Chop( spare, at.ax, from[0] + step[0] * ( x + 1 ), -1, column );
		if ( column.size() < 3 ) continue;
		for ( int y = lo[1]; y <= hi[1]; y++ ) {
			Chop( column, at.ay, from[1] + step[1] * y, 1, spare );
			Chop( spare, at.ay, from[1] + step[1] * ( y + 1 ), -1, cell );
			if ( cell.size() < 3 ) continue;
			out.insert( out.end(), cell.begin(), cell.end() );
			counts.push_back( (int)cell.size() );
		}
	}
}

} // namespace swfx
