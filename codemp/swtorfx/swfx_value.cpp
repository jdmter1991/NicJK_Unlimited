// The value language of .prt and .fxspec files, and the .prt definitions themselves. See swfx.h.
#include "swfx.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace swfx {

static const int	MAX_KEYS = 256;
static const int	MAX_NEST = 6;
static const size_t	MAX_PRT_BYTES = 1024 * 1024;

// ---------------------------------------------------------------- random numbers
float Random::Gauss() {
	float a = Unit(), b = Unit();
	if ( a < 1e-7f ) a = 1e-7f;
	return sqrtf( -2 * logf( a ) ) * cosf( 6.28318530718f * b );
}

// <low,high,spread,centre>: a bell around a centre (-1 low end, 1 high end), cut off at the ends. With a spread as wide as
// the range it is nearly even. Inferred from 5,496 different values.
float Range::Pick( Random &r ) const {
	if ( !random ) {
		return v[0];
	}
	const float lo = v[0] < v[1] ? v[0] : v[1], hi = v[0] < v[1] ? v[1] : v[0], mid = ( lo + hi ) * 0.5f + v[3] * ( hi - lo ) * 0.5f;
	if ( v[2] <= 0 ) {
		return mid;
	}
	if ( v[2] >= 2 * ( hi - lo ) ) {
		return lo + ( hi - lo ) * r.Unit();
	}
	for ( int i = 0; i < 16; i++ ) {
		float x = mid + v[2] * r.Gauss();
		if ( x >= lo && x <= hi ) return x;
	}
	return mid < lo ? lo : mid > hi ? hi : mid;
}

// ---------------------------------------------------------------- reading
struct Value::Reader {
	const char *s;
	const char *why;
	void Space() { while ( *s == ' ' || *s == '\t' ) s++; }
	bool Take( char c ) { Space(); if ( *s != c ) { why = "unexpected character"; return false; } s++; return true; }
	bool More() { Space(); if ( *s == ',' ) { s++; return true; } return false; }
	bool Number( float &x ) {
		Space();
		const char *t = s;
		if ( *t == '+' || *t == '-' ) t++;
		if ( !( ( *t >= '0' && *t <= '9' ) || ( *t == '.' && t[1] >= '0' && t[1] <= '9' ) ) ) { why = "expected a number"; return false; }
		char *rest;
		double d = strtod( s, &rest );
		s = rest;
		x = d > 1e30 ? 1e30f : d < -1e30 ? -1e30f : (float)d;
		return d == d;
	}
	bool One( Range &r ) {
		Space();
		if ( *s != '<' ) return Number( r.v[0] );
		s++;
		int n = 0;
		do {
			float x;
			if ( n == 4 ) { why = "a random value has four numbers"; return false; }
			if ( !Number( x ) ) return false;
			r.v[n++] = x;
		} while ( More() );
		r.random = true;
		if ( n < 4 ) r.v[3] = 0;
		if ( n < 3 ) r.v[2] = 1e30f;
		if ( n < 2 ) r.v[1] = r.v[0];
		return Take( '>' );
	}
};

bool Value::ReadPart( Reader &r, int depth ) {
	r.Space();
	std::vector<Range> got;
	bool close = false;
	int want = 1;
	if ( *r.s == '(' ) { while ( *r.s == '(' ) r.s++; close = true; want = 3; }
	else if ( *r.s == '#' ) { r.s++; want = 4; }
	do {
		Range x;
		if ( got.size() == 4 || !r.One( x ) ) { if ( !r.why ) r.why = "too many numbers"; return false; }
		random = random || x.random;
		got.push_back( x );
	} while ( want > 1 && r.More() );
	if ( close ) {
		if ( !r.Take( ')' ) ) return false;
		while ( *r.s == ')' ) r.s++;
	}
	if ( want == 4 && got.size() == 3 ) { Range one; one.v[0] = 1; got.push_back( one ); }
	if ( (int)got.size() != want ) { r.why = "wrong number of parts"; return false; }
	if ( count && count != want ) { r.why = "keys of different kinds"; return false; }
	(void)depth;
	count = want;
	parts.insert( parts.end(), got.begin(), got.end() );
	return true;
}

bool Value::ReadCurve( Reader &r, int depth ) {
	curve = true;
	if ( depth > MAX_NEST ) { r.why = "nested too deep"; return false; }
	while ( *r.s == '[' ) {
		Key k;
		r.s++;
		if ( !r.Number( k.t ) || !r.Take( ':' ) ) return false;
		r.Space();
		if ( *r.s == '[' ) {
			nested = true;
			k.at = (int)inner.size();
			inner.push_back( Value() );
			if ( !inner.back().ReadCurve( r, depth + 1 ) ) return false;
			random = true;
		} else {
			k.at = count ? (int)parts.size() / count : 0;
			if ( nested || !ReadPart( r, depth ) ) { if ( !r.why ) r.why = "mixed keys"; return false; }
		}
		if ( !r.Take( ':' ) ) return false;
		r.Space();
		k.mode = *r.s;
		if ( !strchr( "LISOHT", k.mode ) || !k.mode ) { r.why = "unknown curve mode"; return false; }
		r.s++;
		if ( !r.Take( ']' ) ) return false;
		keys.push_back( k );
		if ( keys.size() > (size_t)MAX_KEYS ) { r.why = "too many keys"; return false; }
	}
	if ( nested && inner.size() != keys.size() ) { r.why = "mixed keys"; return false; }
	if ( *r.s == 'O' || *r.s == 'L' || *r.s == 'P' ) end = *r.s++;
	if ( *r.s == ';' ) {
		r.s++;
		if ( !r.Number( seconds ) ) return false;
	}
	return true;
}

bool Value::Parse( const char *raw, std::string *error ) {
	Reader r;
	*this = Value();
	r.s = raw ? raw : "";
	r.why = NULL;
	while ( *r.s == ' ' || *r.s == '\t' || *r.s == '\r' || *r.s == '\n' ) r.s++;
	if ( !*r.s ) {
		return true;
	}
	bool ok;
	if ( *r.s == '2' && r.s[1] == '[' ) r.s++;			// "2[": a curve whose keys are curves
	if ( *r.s == '[' ) ok = ReadCurve( r, 0 );
	else ok = ReadPart( r, 0 );
	while ( ok && ( *r.s == ' ' || *r.s == '\t' || *r.s == '\r' || *r.s == '\n' ) ) r.s++;
	if ( ok && *r.s ) { ok = false; r.why = "unread text"; }
	if ( !ok ) {
		if ( error ) *error = std::string( r.why ? r.why : "bad value" ) + ": " + ( raw ? std::string( raw ).substr( 0, 80 ) : "" );
		*this = Value();
	}
	return ok;
}

// ---------------------------------------------------------------- evaluating
void Value::PartAt( int at, uint32_t seed, float *out, int n ) const {
	for ( int i = 0; i < n; i++ ) {
		const int from = count == 1 ? 0 : i;			// one number stands for all parts
		if ( from >= count ) {
			out[i] = i == 3 ? 1.0f : 0.0f;
			continue;
		}
		const Range &r = parts[at * count + from];
		if ( !r.random ) {
			out[i] = r.v[0];
		} else {
			Random rnd( seed + from * 7919u );			// the same pick for every key, so a curve stays smooth
			out[i] = r.Pick( rnd );
		}
	}
}

float Value::Time( float age, float life ) const {
	const float len = seconds > 0 ? seconds : life > 0 ? life : 1.0f;
	float t = age / len;
	if ( end == 'L' ) return t - floorf( t );
	if ( end == 'P' ) {
		t = fmodf( t, 2.0f );
		return t > 1 ? 2 - t : t;
	}
	return t < 0 ? 0 : t > 1 ? 1 : t;
}

bool Value::At( float x, uint32_t seed, float *out, int n ) const {
	size_t i = 0;
	while ( i + 1 < keys.size() && x >= keys[i + 1].t ) i++;
	const Key &a = keys[i];
	float f = 0;
	if ( i + 1 < keys.size() && x > a.t ) {
		const float d = keys[i + 1].t - a.t;
		f = d > 0 ? ( x - a.t ) / d : 0;
		switch ( a.mode ) {								// the names are the editor's; the formulas are the usual ones (inferred)
		case 'I': f = f * f; break;
		case 'O': f = 1 - ( 1 - f ) * ( 1 - f ); break;
		case 'S': case 'T': f = f * f * ( 3 - 2 * f ); break;
		case 'H': f = 0; break;
		}
	}
	float b[4] = { 0, 0, 0, 0 };
	if ( n > 4 ) n = 4;
	if ( nested ) {										// the inner curve is a choice between looks, one per particle
		Random rnd( seed ^ 0x5bd1e995u );
		const float u = rnd.Unit();
		if ( !inner[a.at].At( u, seed, out, n ) ) return false;
		if ( f > 0 && !inner[keys[i + 1].at].At( u, seed, b, n ) ) return false;
	} else {
		PartAt( a.at, seed, out, n );
		if ( f > 0 ) PartAt( keys[i + 1].at, seed, b, n );
	}
	for ( int k = 0; f > 0 && k < n; k++ ) out[k] += ( b[k] - out[k] ) * f;
	return true;
}

bool Value::Eval( float age, float life, uint32_t seed, float *out, int n ) const {
	if ( !Set() ) {
		return false;
	}
	if ( curve ) {
		return At( Time( age, life ), seed, out, n );
	}
	PartAt( 0, seed, out, n );
	return true;
}

float Value::Num( float age, float life, uint32_t seed, float otherwise ) const {
	float x;
	return Eval( age, life, seed, &x, 1 ) ? x : otherwise;
}

float Value::Most() const {
	float	most = 0;
	bool	any = false;
	for ( size_t i = 0; count > 0 && i < parts.size(); i += count ) {
		const float x = parts[i].random && parts[i].v[1] > parts[i].v[0] ? parts[i].v[1] : parts[i].v[0];
		if ( !any || x > most ) most = x;
		any = true;
	}
	for ( size_t i = 0; i < inner.size(); i++ ) {
		const float x = inner[i].Most();
		if ( !any || x > most ) most = x;
		any = true;
	}
	return most;
}

bool Value::Dark() const {
	bool any = false;
	for ( size_t i = 0; i < parts.size(); i++ ) {
		if ( count < 3 || (int)( i % count ) > 2 ) continue;	// (the fourth is alpha)
		if ( parts[i].v[0] > 0.02f || ( parts[i].random && parts[i].v[1] > 0.02f ) ) return false;
		any = true;
	}
	for ( size_t i = 0; i < inner.size(); i++ ) {
		if ( !inner[i].Dark() ) return false;
		any = true;
	}
	return any;
}

// ---------------------------------------------------------------- paths
std::string CanonicalPath( const std::string &raw ) {
	std::string out;
	size_t a = raw.find_first_not_of( " \t\r\n" ), b = raw.find_last_not_of( " \t\r\n" );
	if ( a == std::string::npos || raw.size() > 512 ) {
		return "";
	}
	std::string part;
	for ( size_t i = a; i <= b + 1; i++ ) {
		char c = i <= b ? raw[i] : '/';
		if ( c == '\\' ) c = '/';
		if ( c >= 'A' && c <= 'Z' ) c += 32;
		if ( c == ':' || !c ) return "";
		if ( c != '/' ) { part += c; continue; }
		if ( part.empty() ) {
			if ( i == a + 1 ) return "";					// "//server"
			continue;
		}
		if ( part == "." || part == ".." ) return "";
		if ( !( out.empty() && part == "resources" ) ) out += "/" + part;
		part.clear();
	}
	return out;
}

static bool EndsWith( const std::string &s, const char *e ) {
	const size_t n = strlen( e );
	return s.size() >= n && !s.compare( s.size() - n, n, e );
}

std::string ParticlePath( const std::string &raw ) {
	std::string p = CanonicalPath( raw );
	if ( p.empty() ) return p;
	if ( !EndsWith( p, ".prt" ) ) p += ".prt";
	return p.find( '/', 1 ) == std::string::npos ? "/art/fx/particles" + p : p;
}

std::string EffectPath( const std::string &raw ) {
	std::string p = CanonicalPath( raw );
	if ( p.empty() ) return p;
	if ( !EndsWith( p, ".fxspec" ) ) p += ".fxspec";
	return p.compare( 0, 15, "/art/fx/fxspec/" ) ? "/art/fx/fxspec" + p : p;
}

std::string TexturePath( const std::string &raw ) {
	std::string p = CanonicalPath( raw );
	if ( p.empty() || EndsWith( p, ".dds" ) ) return p;
	if ( EndsWith( p, ".psd" ) || EndsWith( p, ".tga" ) || EndsWith( p, ".tex" ) ) p.erase( p.size() - 4 );
	return p + ".dds";
}

static uint32_t Rot( uint32_t x, int k ) { return ( x << k ) | ( x >> ( 32 - k ) ); }

static uint64_t Lookup3( const std::string &s ) {
	uint32_t a = 0xDEADBEEFu + (uint32_t)s.size(), b = a, c = a, w[3];
	size_t at = 0;
	for ( ;; at += 12 ) {
		const size_t left = s.size() - at;
		memset( w, 0, sizeof( w ) );
		for ( size_t i = 0; i < 12 && i < left; i++ ) w[i >> 2] |= (uint32_t)(unsigned char)s[at + i] << ( 8 * ( i & 3 ) );
		a += w[0]; b += w[1]; c += w[2];
		if ( left <= 12 ) break;
		a -= c; a ^= Rot( c, 4 ); c += b;
		b -= a; b ^= Rot( a, 6 ); a += c;
		c -= b; c ^= Rot( b, 8 ); b += a;
		a -= c; a ^= Rot( c, 16 ); c += b;
		b -= a; b ^= Rot( a, 19 ); a += c;
		c -= b; c ^= Rot( b, 4 ); b += a;
	}
	if ( !s.empty() ) {
		c ^= b; c -= Rot( b, 14 );
		a ^= c; a -= Rot( c, 11 );
		b ^= a; b -= Rot( a, 25 );
		c ^= b; c -= Rot( b, 16 );
		a ^= c; a -= Rot( c, 4 );
		b ^= a; b -= Rot( a, 14 );
		c ^= b; c -= Rot( b, 24 );
	}
	return ( (uint64_t)b << 32 ) | c;
}

uint64_t PathKey( const std::string &canonical ) {
	return Lookup3( "/resources" + canonical );
}

std::string KeyText( uint64_t key ) {
	std::string s( 16, '0' );
	for ( int i = 15; i >= 0; i--, key >>= 4 ) s[i] = "0123456789abcdef"[key & 15];
	return s;
}

std::string MaterialKey( const std::string &texture, const std::string &hue, Blend src, Blend dst, bool glow, bool twoSided ) {
	const char tail[] = { '|', (char)( 'a' + src ), (char)( 'a' + dst ), glow ? 'g' : '-', twoSided ? '2' : '1', 0 };
	return KeyText( Lookup3( texture + "|" + hue + tail ) );
}

std::string ImageKey( const std::string &texture, const std::string &hue ) { return KeyText( Lookup3( texture + "|" + hue ) ); }

// ---------------------------------------------------------------- .prt
Prt::Prt() : type( PT_DUMMY ), number( 1 ), maxActive( 1000 ), perMeter( 0 ), updates( 30 ), shape( SH_POINT ), linked( false ), subFrame( false ),
	runUp( false ), momentum( false ), alignNormal( false ), resize( false ), rescale( false ), useHue( false ), twoSided( true ), ignoreFog( false ),
	sort( false ), trail( false ), soft( false ), facing( FA_CAMERA ), src( BL_SRCALPHA ), dst( BL_ONE ), bloom( BM_NONE ), across( 1 ), down( 1 ),
	startFrame( 0 ), direction( 1 ), frameSeconds( 0 ), depthBias( 1 ), blur( 0 ), nearDist( 0 ), farDist( 0 ), nearFade( 0 ), farFade( 0 ),
	softDepth( 0 ), softSharp( 0 ), id( -1 ) {
	localSpin = childEmitter = untinted = adds = ahead = false;
	trailSeconds = trailStep = 0;
	trailMost = 1;
	trails = sheet = 0;
}

static const char *const WEAPONS[WEAPON_COLORS] = { "Red", "Orange", "Yellow", "Green", "Blue", "Purple", "White" };

int WeaponColor( const char *name ) {
	for ( int i = 0; name && i < WEAPON_COLORS; i++ ) {
		const char *a = WEAPONS[i], *b = name;
		while ( *a && ( *a | 32 ) == ( *b | 32 ) ) a++, b++;
		if ( !*a && !*b ) return i;
	}
	return -1;
}

typedef std::map<std::string, std::string> Table;

static const std::string &Get( const Table &t, const char *key ) {
	static const std::string none;
	Table::const_iterator it = t.find( key );
	return it == t.end() ? none : it->second;
}
static bool Bool( const Table &t, const char *key, bool otherwise ) {
	const std::string &v = Get( t, key );
	return v.empty() ? otherwise : v[0] == 't' || v[0] == 'T';
}
static float Float( const Table &t, const char *key, float otherwise ) {
	const std::string &v = Get( t, key );
	char *end;
	double x = strtod( v.c_str(), &end );
	return end == v.c_str() || x != x ? otherwise : x > 1e30 ? 1e30f : x < -1e30 ? -1e30f : (float)x;
}
static int Int( const Table &t, const char *key, int otherwise ) {
	float x = Float( t, key, (float)otherwise );
	return x > 1e6f ? 1000000 : x < -1e6f ? -1000000 : (int)x;
}
// Whether a ribbon with this TrailDecay can be there at all. tools/swtorfx/pack.py has the same rule, or a material would be missing.
static bool Lasts( const std::string &decay ) {
	char *end;
	return decay.find_first_of( "<[" ) != std::string::npos || ( strtod( decay.c_str(), &end ) > 0 && !*end );
}
struct Word { const char *name; int value; };
static int Find( const Word *w, const std::string &s, int otherwise, const char *key, std::vector<std::string> &problems ) {
	for ( ; w->name; w++ ) {
		if ( s == w->name ) return w->value;
	}
	if ( !s.empty() ) problems.push_back( std::string( "unknown " ) + key + " " + s );
	return otherwise;
}

// Smoke, dust and the like by the name of the picture. Our own addition: such a puff gets a short soft edge where its file has none, else
// the floor cuts it off in a straight line (docs/swtorfx.md). tools/swtorfx/pack.py has the same rule.
static bool Haze( const std::string &texture ) {
	static const char *const words[] = { "smoke", "dust", "fog", "steam", "cloud", "mist", "dirt_blast" };
	const size_t slash = texture.rfind( '/' );
	for ( size_t i = 0; i < sizeof( words ) / sizeof( words[0] ); i++ ) {
		if ( texture.find( words[i], slash == std::string::npos ? 0 : slash ) != std::string::npos ) return true;
	}
	return false;
}

bool Prt::Parse( const char *text, size_t len, std::string &error ) {
	Table		t;
	std::string	lines;

	if ( len > MAX_PRT_BYTES ) {
		error = "file too large";
		return false;
	}
	for ( const char *s = text, *end = text + len; s < end; ) {
		const char *e = (const char *)memchr( s, '\n', end - s );
		if ( !e ) e = end;
		const char *a = s, *b = e;
		while ( a < b && ( *a == ' ' || *a == '\t' ) ) a++;
		while ( b > a && ( b[-1] == '\r' || b[-1] == ' ' || b[-1] == '\t' ) ) b--;
		const char *eq = a < b ? (const char *)memchr( a, '=', b - a ) : NULL;
		if ( a < b && *a == '.' && eq ) {
			t[std::string( a + 1, eq )] = std::string( eq + 1, b );
		}
		s = e + 1;
	}
	static const Word types[] = { { "BASIC_EMITTER", PT_EMITTER }, { "BILLBOARD_POINT", PT_BILLBOARD }, { "GRANNY", PT_MODEL }, { "FXSPEC", PT_EFFECT },
		{ "DUMMY_EMITTER", PT_DUMMY }, { NULL, 0 } };
	static const Word shapes[] = { { "Point", SH_POINT }, { "Box", SH_BOX }, { "Cylinder", SH_CYLINDER }, { "Ellipsoid", SH_ELLIPSOID }, { "Spray", SH_SPRAY },
		{ "Capsule", SH_CAPSULE }, { NULL, 0 } };
	static const Word blends[] = { { "D3DBLEND_ZERO", BL_ZERO }, { "D3DBLEND_ONE", BL_ONE }, { "D3DBLEND_SRCCOLOR", BL_SRCCOLOR },
		{ "D3DBLEND_INVSRCCOLOR", BL_INVSRCCOLOR }, { "D3DBLEND_SRCALPHA", BL_SRCALPHA }, { "D3DBLEND_INVSRCALPHA", BL_INVSRCALPHA },
		{ "D3DBLEND_BOTHSRCALPHA", BL_SRCALPHA }, { "D3DBLEND_DESTALPHA", BL_DESTALPHA }, { "D3DBLEND_INVDESTALPHA", BL_INVDESTALPHA },
		{ "D3DBLEND_DESTCOLOR", BL_DESTCOLOR }, { "D3DBLEND_INVDESTCOLOR", BL_INVDESTCOLOR }, { NULL, 0 } };
	static const Word blooms[] = { { "NONE", BM_NONE }, { "LOW", BM_LOW }, { "MEDIUM", BM_MEDIUM }, { "HIGH", BM_HIGH },
		{ "FULLBASE_MEDIUM", BM_FULLBASE_MEDIUM }, { "GLOWONLY", BM_GLOWONLY }, { NULL, 0 } };
	static const Word axes[] = { { "XYZ", FA_CAMERA }, { "NONE", FA_FIXED }, { "X", FA_X }, { "Y", FA_Y }, { "Z", FA_Z }, { NULL, 0 } };
	static const Word rates[] = { { "NORMAL", 30 }, { "HIGH", 60 }, { "LOWNORMAL", 20 }, { "LOW", 10 }, { NULL, 0 } };		// inferred

	const std::string &kind = Get( t, "ParticleType" );
	int k = Find( types, kind, -1, "ParticleType", problems );
	if ( k < 0 ) {
		error = "not a particle file";
		return false;
	}
	type = (PrtType)k;
	if ( !Get( t, "EmitSpec" ).empty() ) emit = ParticlePath( Get( t, "EmitSpec" ) );
	if ( !Get( t, "EmitFXSpec" ).empty() ) effect = EffectPath( Get( t, "EmitFXSpec" ) );
	if ( !Get( t, "TextureName" ).empty() ) texture = TexturePath( Get( t, "TextureName" ) );
	if ( !Get( t, "GrannyFileName" ).empty() ) model = CanonicalPath( Get( t, "GrannyFileName" ) );

	const struct { const char *key; Value *v; } values[] = {
		{ "LifeSpan", &life }, { "EmitFrequency", &frequency }, { "InitialParticleVelocity", &velocity }, { "EmitterRadius", &radius }, { "BoxSize", &box },
		{ "EllipsoidRadii", &ellipsoid }, { "CapsuleRadius", &capsule }, { "Height", &height }, { "PosZRadius", &posRadius }, { "NegZRadius", &negRadius },
		{ "ShellThickness", &shell }, { "SprayAngle", &spray }, { "InitialRotation2D", &rotation2d }, { "InitialRotation3D", &rotation3d },
		{ "Trajectory", &trajectory }, { "Motion", &motion }, { "Drag", &drag }, { "Buoyancy", &buoyancy }, { "DeltaRotation2D", &spin2d },
		{ "DeltaRotation3D", &spin3d }, { "Size2D", &size }, { "XScale2D", &scaleX }, { "YScale2D", &scaleY }, { "UPivotOffset", &pivotU },
		{ "VPivotOffset", &pivotV }, { "Scale3D", &scale3d }, { "UniformScale3D", &uniform3d }, { "DiffuseColor", &color }, { "ParticleHueColors", &hue },
		{ "AlphaTestReference", &erode }
	};
	for ( size_t i = 0; i < sizeof( values ) / sizeof( values[0] ); i++ ) {
		std::string why;
		if ( !values[i].v->Parse( Get( t, values[i].key ).c_str(), &why ) ) problems.push_back( std::string( values[i].key ) + ": " + why );
	}
	number = Int( t, "NumberToEmit", 1 );
	maxActive = Int( t, "MaxActiveEmissions", 1000 );
	perMeter = Float( t, "MinParticlesPerMeter", 0 );
	updates = (float)Find( rates, Get( t, "UpdateRate" ), 30, "UpdateRate", problems );
	shape = (Shape)Find( shapes, Get( t, "EmitterShape" ), SH_POINT, "EmitterShape", problems );
	linked = Bool( t, "LinkChildren", false );
	subFrame = Bool( t, "SubFrameParticleDistribution", false );
	runUp = Bool( t, "RunUp", false );
	momentum = Bool( t, "ChildrenInheritMomentum", false );
	alignNormal = Bool( t, "AlignToNormal", false );
	childEmitter = ( type == PT_BILLBOARD || type == PT_MODEL ) && !emit.empty() && Bool( t, "DoChildEmitter", false );
	localSpin = Bool( t, "DeltaRotationUseLocalSpace", false );
	resize = Bool( t, "ResizeEachUpdate", true );
	rescale = Bool( t, "ScaleEachUpdate", true );
	useHue = Bool( t, "UseParticleHueing", false ) && hue.Set();
	twoSided = Bool( t, "BackFace", true );
	ignoreFog = Bool( t, "IgnoreFog", false ) || !Bool( t, "RespectFog", true );
	sort = Bool( t, "Sort", false );
	trail = Bool( t, "DoTrail", false );
	soft = Bool( t, "UseSoftParticles", false );
	facing = (Facing)Find( axes, Get( t, "OrientationAxis" ), FA_CAMERA, "OrientationAxis", problems );
	if ( facing == FA_FIXED && Bool( t, "LieFlat", false ) ) facing = FA_FLAT;
	ahead = Bool( t, "AlignToTrajectory", false );
	if ( facing == FA_CAMERA && ahead && type == PT_BILLBOARD ) {			// it turns towards the camera around the way that it flies
		facing = FA_FLIGHT;
		ahead = false;
	}
	src = (Blend)Find( blends, Get( t, "SourceBlend" ), BL_SRCALPHA, "SourceBlend", problems );
	dst = (Blend)Find( blends, Get( t, "DestBlend" ), BL_ONE, "DestBlend", problems );
	if ( type == PT_MODEL ) {
		untinted = color.Dark();
		adds = !Get( t, "DestBlend" ).empty() && dst == BL_ONE && ( src == BL_SRCALPHA || src == BL_ONE );
	}
	bloom = (Bloom)Find( blooms, Get( t, "BloomMode" ), BM_NONE, "BloomMode", problems );
	across = Int( t, "RowSize", 1 );
	down = Int( t, "ColumnSize", 1 );
	if ( across < 1 || across > 64 ) across = 1;
	if ( down < 1 || down > 64 ) down = 1;
	sheet = Int( t, "TextureNumber", 0 ) & 15;
	startFrame = Int( t, "StartFrame", 0 );
	direction = Int( t, "FrameMoveDirection", 0 );
	frameSeconds = Float( t, "AnimationSpeed", 0 );
	if ( sheet && across * down == 1 ) across = down = 2;
	else if ( across != 2 || down != 2 || frameSeconds > 0 ) sheet = 0;			// a flipbook of its own
	depthBias = Float( t, "DepthBias", 1 );
	blur = Float( t, "BlurFactor", 0 );
	nearDist = Float( t, "MinDistanceFromCamera", 0 );
	farDist = Float( t, "MaxDistanceFromCamera", 0 );
	nearFade = Float( t, "AlphaFalloff", 0 );
	farFade = Float( t, "FarAlphaFalloff", 0 );
	softDepth = Float( t, "SoftParticle_MaxDepth", 0.03f );				// (what the client's own shader begins with)
	softSharp = Float( t, "SoftParticle_Sharpness", 2 );
	for ( int i = 0; i < WEAPON_COLORS && Bool( t, "UseWeaponColor", false ); i++ ) {
		weapon[i].Parse( Get( t, ( std::string( "WeaponColor_" ) + WEAPONS[i] ).c_str() ).c_str(), NULL );
	}
	std::string ramp;
	if ( type == PT_BILLBOARD && !texture.empty() && ( src != BL_ZERO || dst != BL_ZERO ) ) {	// (zero and zero: it is there for its ribbon only)
		ramp = useHue ? Get( t, "ParticleHueColors" ) : "";
		while ( !ramp.empty() && strchr( " \t\r", ramp[ramp.size() - 1] ) ) ramp.erase( ramp.size() - 1 );
		ramp.erase( 0, ramp.find_first_not_of( " \t" ) == std::string::npos ? 0 : ramp.find_first_not_of( " \t" ) );
		material = MaterialKey( texture, ramp, src, dst, bloom != BM_NONE, twoSided );
		const double depth = floor( softDepth * 100000.0 + 0.5 ), sharp = floor( softSharp * 1000.0 + 0.5 );
		if ( soft && depth > 0 && sharp > 0 && depth < 1e7 && sharp < 1e6 ) softMaterial = material + "_s" + std::to_string( (int)depth ) + "_" + std::to_string( (int)sharp );
	}
	// The second picture lies over the whole of the sprite, not over a cell. A range that changes counts as at birth; without one the edge is hard.
	if ( !material.empty() && erode.Set() && softMaterial.empty() && !Get( t, "TextureName2" ).empty() ) {
		Value range;
		range.Parse( Get( t, "AlphaThresholdRange" ).c_str(), NULL );
		const double r = floor( range.Num( 0, 1, 0, 0 ) * 1000.0 + 0.5 );
		erodeMaterial = material + "_e" + ImageKey( TexturePath( Get( t, "TextureName2" ) ), "" ) + "_" + std::to_string( r > 0 && r < 1e6 ? (int)r : 0 );
	}
	if ( !material.empty() && !soft && erodeMaterial.empty() && facing == FA_CAMERA && src == BL_SRCALPHA && dst == BL_INVSRCALPHA && Haze( texture ) ) {
		softMaterial = material + "_s400_1000";
	} else if ( !material.empty() && !soft && erodeMaterial.empty() && facing == FA_CAMERA && src == BL_SRCALPHA && dst == BL_ONE && size.Most() >= 0.4f ) {
		softMaterial = material + "_s800_1000";		// (a glow that is wider than a man: the same line)
	}
	if ( trail && type == PT_BILLBOARD ) {
		static const char *const edges[2][2] = { { "TrailVertex1", "TrailVertex2" }, { "SecondaryTrailVertex1", "SecondaryTrailVertex2" } };
		static const char *const colors[4] = { "TrailColor1", "TrailColor2", "TrailColor3", "TrailColor4" };
		trails = Bool( t, "DoSecondaryTrail", false ) ? 2 : 1;
		for ( int i = 0; i < 4; i++ ) {
			trailEdge[i / 2][i & 1].Parse( Get( t, edges[i / 2][i & 1] ).c_str(), NULL );
			trailColor[i].Parse( Get( t, colors[i] ).c_str(), NULL );
		}
		trailDecay.Parse( Get( t, "TrailDecay" ).c_str(), NULL );
		trailSeconds = std::max( 0.0f, std::min( trailDecay.Most(), MAX_TRAIL ) );
		trailStep = Float( t, "TrailAddRate", 0 );
		trailTint.Parse( Get( t, "AnimatedTintColor" ).c_str(), NULL );
		if ( trailLength.Parse( Get( t, "TrailLengthModifier" ).c_str(), NULL ) && trailLength.Set() ) {
			trailMost = std::max( 0.0f, std::min( trailLength.Most(), 8.0f ) );
		}
		if ( trailStep < trailSeconds * trailMost / 48 ) trailStep = trailSeconds * trailMost / 48;
		const std::string picture = Get( t, "TrailTexture" ).empty() ? texture : TexturePath( Get( t, "TrailTexture" ) );
		// always added and without a ramp, whatever its particle does (inferred from all 845 of them: docs/swtorfx.md)
		if ( Lasts( Get( t, "TrailDecay" ) ) && !picture.empty() ) trailMaterial = MaterialKey( picture, "", BL_SRCALPHA, BL_ONE, bloom != BM_NONE, true );
		else trails = 0;
	}
	return true;
}

// ---------------------------------------------------------------- library
struct Library::Names {
	std::map<std::string, Prt *>	prt;
	std::map<std::string, Graph *>	graph;
};

Library::Library( Files &f ) : files( f ), names( new Names ) {}

Library::~Library() {
	for ( size_t i = 0; i < prts.size(); i++ ) delete prts[i];
	for ( size_t i = 0; i < graphs.size(); i++ ) delete graphs[i];
	delete names;
}

const Prt *Library::Particle( const std::string &raw ) {
	const std::string path = ParticlePath( raw );
	std::map<std::string, Prt *>::iterator it = names->prt.find( path );
	if ( it != names->prt.end() ) {
		return it->second;
	}
	std::string data, error;
	Prt *p = NULL;
	if ( path.empty() || !files.Read( path, data ) ) {
		problems.push_back( "missing " + ( path.empty() ? raw : path ) );
	} else {
		p = new Prt;
		p->path = path;
		if ( !p->Parse( data.data(), data.size(), error ) ) {
			problems.push_back( path + ": " + error );
			delete p;
			p = NULL;
		} else {
			p->id = (int)prts.size();
			prts.push_back( p );
			for ( size_t i = 0; i < p->problems.size(); i++ ) problems.push_back( path + ": " + p->problems[i] );
		}
	}
	names->prt[path] = p;
	return p;
}

const Graph *Library::Spec( const std::string &raw ) {
	const std::string path = EffectPath( raw );
	std::map<std::string, Graph *>::iterator it = names->graph.find( path );
	if ( it != names->graph.end() ) {
		return it->second;
	}
	std::string data, error;
	Graph *g = NULL;
	if ( path.empty() || !files.Read( path, data ) ) {
		problems.push_back( "missing " + ( path.empty() ? raw : path ) );
	} else {
		g = new Graph;
		bool ok = !data.compare( 0, 5, "swfx " ) ? GraphFromText( data.data(), data.size(), *g, error ) : GraphFromSource( path.c_str(), data.data(), data.size(), *g, error );
		if ( !ok ) {
			problems.push_back( path + ": " + error );
			delete g;
			g = NULL;
		} else {
			graphs.push_back( g );
		}
	}
	names->graph[path] = g;
	return g;
}

} // namespace swfx
