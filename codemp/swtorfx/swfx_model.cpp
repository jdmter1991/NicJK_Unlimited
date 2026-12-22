// Models of effects, as tools/swtorfx/model.py writes them: triangles with up to three moving texture layers and a colour that depends
// on the angle of view. What the layers mean was read from the client's own AnimatedUV shader; see docs/swtorfx.md.
#include "swfx.h"

#include <math.h>
#include <string.h>

namespace swfx {

static const uint32_t MAX_SURFACES = 256, MAX_VERTICES = 65536, MAX_TRIANGLES = 200000, MAX_LAYERS = 4;

struct Reader {
	const char	*p, *end;
	bool		ok;
	Reader( const std::string &d ) : p( d.data() ), end( d.data() + d.size() ), ok( true ) {}
	bool Take( void *to, size_t n ) {
		if ( !ok || (size_t)( end - p ) < n ) return ok = false;
		if ( n ) memcpy( to, p, n );
		p += n;
		return true;
	}
	uint32_t Count( uint32_t most ) {
		uint32_t v = 0;
		if ( Take( &v, 4 ) && v > most ) ok = false;
		return ok ? v : 0;
	}
	void Floats( float *to, size_t n ) {
		Take( to, n * 4 );
		for ( size_t i = 0; i < n && ok; i++ ) if ( !( fabsf( to[i] ) < 1e6f ) ) ok = false;
	}
	void Floats( std::vector<float> &to, size_t n ) {
		if ( !ok || (size_t)( end - p ) / 4 < n ) { ok = false; return; }
		to.resize( n );
		if ( n ) Floats( &to[0], n );
	}
};

bool Model::Read( const std::string &data, Model &out, std::string &error ) {
	Reader	r( data );
	char	id[4] = { 0 };
	out.surfaces.clear();
	r.Take( id, 4 );
	if ( !r.ok || memcmp( id, "SWM1", 4 ) ) {
		error = "not a model of this version";
		return false;
	}
	const uint32_t count = r.Count( MAX_SURFACES );
	for ( uint32_t i = 0; i < count && r.ok; i++ ) {
		out.surfaces.push_back( Surface() );
		Surface &s = out.surfaces.back();
		const uint32_t flags = r.Count( 7 );
		s.lit = ( flags & 1 ) != 0;
		s.two = ( flags & 2 ) != 0;
		s.light = ( flags & 4 ) != 0;
		r.Floats( s.hue[0], 8 );
		r.Floats( s.ramp, RAMP );
		const uint32_t verts = r.Count( MAX_VERTICES ), tris = r.Count( MAX_TRIANGLES ), sets = r.Count( 3 ), layers = r.Count( MAX_LAYERS );
		r.Floats( s.pos, verts * 3 );
		r.Floats( s.normal, verts * 3 );
		for ( uint32_t k = 0; k < sets; k++ ) r.Floats( s.uv[k], verts * 2 );
		if ( !r.ok || !sets || !layers || (size_t)( r.end - r.p ) < tris * 6 ) { r.ok = false; break; }
		s.tris.resize( tris * 3 );
		if ( tris ) r.Take( &s.tris[0], tris * 6 );
		for ( size_t k = 0; k < s.tris.size(); k++ ) if ( s.tris[k] >= verts ) r.ok = false;
		for ( uint32_t k = 0; k < layers && r.ok; k++ ) {
			char name[17] = { 0 };
			s.layers.push_back( Layer() );
			Layer &l = s.layers.back();
			r.Take( name, 16 );
			l.material = name;									// empty: only its grid is used
			l.uv = (int)r.Count( sets - 1 );
			l.mask = (int)r.Count( layers ) - 1;
			l.keep = r.Count( 1 ) != 0;
			r.Floats( l.tile, 10 );
			if ( r.Count( 1 ) ) {
				l.grid.resize( GRID * GRID );
				r.Take( &l.grid[0], l.grid.size() );
			}
		}
		for ( size_t k = 0; k < s.layers.size(); k++ ) {
			if ( s.layers[k].mask >= 0 && s.layers[s.layers[k].mask].grid.empty() ) r.ok = false;
		}
	}
	if ( r.ok && r.p == r.end ) return true;
	error = "a damaged model";
	out.surfaces.clear();
	return false;
}

// uv' = turn( uv * tile + offset - pivot ) + pivot + seconds * scroll
Model::Motion::Motion( const Layer &l, double seconds ) {
	const double a = fmod( l.angle + (double)l.turn * seconds, 6.283185307179586 );
	const float c = (float)cos( a ), s = (float)sin( a ), ox = l.offset[0] - l.pivot[0], oy = l.offset[1] - l.pivot[1];
	m[0] = c * l.tile[0];
	m[1] = -s * l.tile[1];
	m[2] = c * ox - s * oy + l.pivot[0] + (float)fmod( l.scroll[0] * seconds, 1.0 );
	m[3] = s * l.tile[0];
	m[4] = c * l.tile[1];
	m[5] = s * ox + c * oy + l.pivot[1] + (float)fmod( l.scroll[1] * seconds, 1.0 );
}

// A small picture of the layer's alpha, repeated without end.
float Model::Layer::At( float u, float v ) const {
	if ( grid.empty() ) return 1;
	u = ( u - floorf( u ) ) * GRID - 0.5f;
	v = ( v - floorf( v ) ) * GRID - 0.5f;
	const int	x = (int)floorf( u ), y = (int)floorf( v );
	const float	fx = u - x, fy = v - y;
	const int	x0 = x & ( GRID - 1 ), x1 = ( x + 1 ) & ( GRID - 1 ), y0 = ( y & ( GRID - 1 ) ) * GRID, y1 = ( ( y + 1 ) & ( GRID - 1 ) ) * GRID;
	return ( ( grid[y0 + x0] * ( 1 - fx ) + grid[y0 + x1] * fx ) * ( 1 - fy ) + ( grid[y1 + x0] * ( 1 - fx ) + grid[y1 + x1] * fx ) * fy ) / 255;
}

// The colour for an angle of view: facing = the cosine between the normal and the way to the eye.
void Model::Surface::Color( float facing, float rgba[4] ) const {
	float x = facing * facing * ( RAMP - 1 );
	x = !( x > 0 ) ? 0 : x > RAMP - 1 ? (float)( RAMP - 1 ) : x;
	const int	i = x >= RAMP - 1 ? RAMP - 2 : (int)x;
	const float	g = ramp[i] + ( ramp[i + 1] - ramp[i] ) * ( x - i );
	for ( int k = 0; k < 4; k++ ) rgba[k] = hue[0][k] + ( hue[1][k] - hue[0][k] ) * g;
}

} // namespace swfx
