// Run through check.py. The included sections come straight from the checked-out game.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include "swfx.h"
#include <climits>
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#define CHECK(condition) do { if ( !(condition) ) { \
	std::fprintf( stderr, "%d: %s\n", __LINE__, #condition ); std::exit( 1 ); \
} } while ( 0 )

class IHeapAllocator {
public:
	virtual ~IHeapAllocator() = default;
	virtual char *MiniHeapAlloc( int ) = 0;
	virtual void ResetHeap() = 0;
};
#include <pose.inc>

static void TestPose() {
	PoseHeap heap;
	CHECK( heap.MiniHeapAlloc( 0 ) && heap.pieces.empty() && heap.empty == 1 );
	for ( int i = 0; i < 10000; ++i ) {
		heap.ResetHeap();
		CHECK( heap.pieces.empty() && !heap.bytes && !heap.empty );
		char *first = heap.MiniHeapAlloc( 320 );
		CHECK( first );
		*first = 7;
		size_t bytes = 320;
		for ( int j = 0; j < 40; ++j ) {
			const int size = j == 33 || j % 9 == 0 ? 0 : 20 * ( 1 + ( i + j ) % 101 );
			char *block = heap.MiniHeapAlloc( size );
			CHECK( block );
			if ( size ) {
				CHECK( heap.pieces.back().size == size );
				CHECK( heap.pieces.back().data == reinterpret_cast<const float *>( block ) );
				block[size - 1] = 1;
				bytes += size;
			}
		}
		CHECK( !heap.MiniHeapAlloc( -1 ) );
		CHECK( *first == 7 && heap.bytes == bytes && heap.pieces.size() == 35 && heap.empty == 6 );
	}
}

// Exercise the real load path with a deterministic file clock. The filesystem
// below reports each request. No game pack or physical disk timing is needed.
namespace Loading {
constexpr size_t MAX_FILE = 1 << 20;
enum { CA_LOADING, CA_ACTIVE };
struct { int state; } cls;
struct Setting { int integer; } enabled, sourceSetting, *cl_swtorfxReadAhead = &enabled, *cl_swtorfxSource = &sourceSetting;
namespace swfx {
	struct Files {};
	static const std::string &PathKey( const std::string &path ) { return path; }
	static const std::string &KeyText( const std::string &key ) { return key; }
}

int delay, requests, releases, attempts;
struct TestClock {
	using duration = std::chrono::microseconds;
	using time_point = std::chrono::time_point<TestClock>;
	static time_point now() { return time_point( duration( requests * delay ) ); }
};
static long FS_ReadFile( const char *path, void **out ) {
	static char data[] = "abc";
	++requests;
	*out = std::strstr( path, "missing" ) ? nullptr : data;
	return *out ? 3 : -1;
}
static void FS_FreeFile( void *p ) { CHECK( p ); ++releases; }
static int FS_ReadAheadPak( const char *member, const char *folder ) {
	CHECK( enabled.integer && cls.state == CA_LOADING );
	CHECK( !std::strcmp( folder, "swtorfx/" ) && !std::strncmp( member, folder, 8 ) );
	++attempts;
	return 0; // A loose file or small pack. There must be no second attempt.
}
static void Com_DPrintf( const char *, ... ) {}

#include <files.inc>

static void Test() {
	for ( int elapsed : { 124, 125, 5000 } ) {
		GameFiles files;
		std::string text;
		requests = releases = attempts = 0;
		delay = elapsed;
		for ( int i = 0; i < 80; ++i ) {
			cls.state = CA_ACTIVE;
			enabled.integer = 1;
			CHECK( files.Read( "live", text ) );
			cls.state = CA_LOADING;
			enabled.integer = 0;
			CHECK( files.Read( "disabled", text ) );
			enabled.integer = 1;
			CHECK( !files.Read( "missing", text ) && !files.Load( "swtorfx/too-large", text, 2 ) );
			CHECK( files.Load( "unrelated/file", text ) && !attempts );
		}
		for ( int i = 1; i <= 192; ++i ) {
			CHECK( files.Read( "effect", text ) && text == "abc" );
			CHECK( attempts == ( elapsed >= 125 && i >= 64 ? 1 : 0 ) );
		}
		CHECK( requests == 592 && releases == 512 );
	}
}
} // namespace Loading

#include <cast.inc>
static void TestCastNames() {
	CHECK( !std::strcmp( CastStateName( ECS_FREE ), "free" ) );
	CHECK( !std::strcmp( CastStateName( ECS_CAST ), "cast" ) );
	CHECK( !std::strcmp( CastStateName( ECS_CHANNEL ), "channel" ) );
	CHECK( !std::strcmp( CastStateName( ECS_TRAVEL ), "travel" ) );
	CHECK( !std::strcmp( CastStateName( ECS_ACTIVE ), "active" ) );
	CHECK( !std::strcmp( CastStateName( ECS_DONE ), "done" ) );
	CHECK( !std::strcmp( CastStateName( ECS_RELEASE ), "release" ) );
	CHECK( !std::strcmp( CastStateName( ECS_STRIKE ), "strike" ) );
}

#include <slots.inc>
using qboolean = bool;
constexpr bool qtrue = true, qfalse = false;
constexpr int MAX_CLIENTS = 2, MAX_STRING_CHARS = 1024;
constexpr int SVF_BOT = 1, CON_CONNECTED = 2, TEAM_SPECTATOR = 3;
struct Client {
	struct { int connected; } pers;
	struct { int sessionTeam; } sess;
} client;
struct gentity_t {
	Client *client;
	int health;
	struct { int svFlags; } r;
} g_entities[MAX_CLIENTS];
struct expStatus_t { int net, start, end, left, serial; };
struct expCast_t { int net, state, stateStart, stateEnd, held; } cast;
struct expForceDef_t { int hold, damageOver; };
struct { expStatus_t status[EST_NUM]; } ents[MAX_CLIENTS];
struct { int time; } level;
struct Snapshot { struct { int clientNum, persistant[1]; } ps; } snapshot;
struct { int clientNum, time; Snapshot *snap; } cg;
static bool dirty, on, canSee[MAX_CLIENTS];
static std::string args, cache;
static int sends;
static void Load() { CHECK( false ); }
static const char *ThisMap( unsigned *hash ) { *hash = 17; return "test"; }
static int BG_ExpForce_Count() { return 154; }
static const expForceDef_t *BG_ExpForce_Net( int net ) {
	static const expForceDef_t held = { 1, 0 }, normal = { 0, 0 };
	return net == 4 ? &held : &normal;
}
static const expCast_t *Posed( const gentity_t * ) { return &cast; }
static const expStatus_t *Has( const gentity_t *ent, expStatusKind_t kind ) {
	const auto &s = ents[ent - g_entities].status[kind];
	return s.net && s.end > level.time ? &s : nullptr;
}
static const char *va( const char *format, ... ) {
	static char ring[8][2048];
	static unsigned next;
	char *result = ring[next++ % 8];
	va_list ap;
	va_start( ap, format );
	const int length = std::vsnprintf( result, sizeof( ring[0] ), format, ap );
	va_end( ap );
	CHECK( length >= 0 && static_cast<size_t>( length ) < sizeof( ring[0] ) );
	return result;
}
static void Q_strcat( char *dest, size_t size, const char *text ) {
	const size_t pos = std::strlen( dest ), length = std::strlen( text );
	CHECK( pos + length < size );
	std::memcpy( dest + pos, text, length + 1 );
}

struct Host {
	void SendServerCommand( int owner, const char *command ) {
		CHECK( owner == cg.clientNum );
		CHECK( std::strncmp( command, "xfstatus", 8 ) == 0 );
		CHECK( command[8] == 0 || command[8] == ' ' );
		args = command + ( command[8] ? 9 : 8 );
		++sends;
	}
	int Cmd_Argc() { return args.empty() ? 1 : 2 + static_cast<int>( std::count( args.begin(), args.end(), ' ' ) ); }
	void Cmd_Args( char *dest, size_t bytes ) {
		CHECK( args.size() < bytes );
		std::memcpy( dest, args.c_str(), args.size() + 1 );
	}
	void Cvar_Set( const char *key, const char *value ) {
		CHECK( !std::strcmp( key, "cg_expforceStatusCache" ) );
		cache = value;
	}
} host, *trap = &host;
#include <send.inc>
#include <parse.inc>

// Measure the actual layout before the icon artwork is submitted.
constexpr int SCREEN_WIDTH = 640, SCREEN_HEIGHT = 480, PERS_TEAM = 0;
struct { float widthRatioCoef; } cgs;
struct Cvar { int integer; float value; };
static Cvar cg_swtorStatus, cg_swtorStatusLayout, cg_swtorStatusWrap, cg_swtorStatusGap,
	cg_swtorStatusSize, cg_swtorStatusX, cg_swtorStatusY, cg_swtorStatusAlpha;
static int Com_Clampi( int lo, int hi, int x ) { return std::clamp( x, lo, hi ); }
static float Com_Clamp( float lo, float hi, float x ) { return std::clamp( x, lo, hi ); }
#define Q_max std::max
#define Q_min std::min
static int drawn;
static void DrawStatusIcon( int, float x, float y, float side, float, qboolean ) {
	const float ratio = cgs.widthRatioCoef;
	CHECK( x >= ratio - .001f && x + ( side + 1 ) * ratio <= 640.001f );
	CHECK( y >= .999f && y + side + 1 <= 480.001f );
	if ( cg_swtorStatusLayout.integer == 2 && !cg_swtorStatusX.integer && !cg_swtorStatusY.integer ) {
		CHECK( x / ratio >= 106.66f && ( SCREEN_WIDTH - x ) / ratio - side >= 106.66f );
		CHECK( y + side <= 420.001f );
	}
	if ( !drawn && cg_swtorStatusLayout.integer == 0 && !cg_swtorStatusX.integer
		&& !cg_swtorStatusY.integer && side == 22 && cg_swtorStatusWrap.integer == 6 ) {
		CHECK( x == 12 && y == 202 );
	}
	++drawn;
}
#include <layout.inc>

static void TestLayout() {
	cg.snap = &snapshot;
	snapshot.ps.clientNum = cg.clientNum;
	cg.time = 100;
	cg_swtorStatus.integer = 3;
	cg_swtorStatusAlpha.value = 1;
	args.clear();
	for ( int i = 0; i <= EST_NUM; ++i ) {
		if ( i ) args += ' ';
		args += va( "%d 1 50 200 0", i );
	}
	CG_ExpForceStatus_f();
	CHECK( numStatus == EST_NUM + 1 );
	for ( float ratio : { 1.f, .75f, 4.f / 7, 16.f / 15 } ) {
		cgs.widthRatioCoef = ratio;
		for ( int layout = 0; layout <= 2; ++layout ) {
			cg_swtorStatusLayout.integer = layout;
			for ( int wrap = 1; wrap <= EST_NUM + 1; ++wrap ) {
				cg_swtorStatusWrap.integer = wrap;
				for ( int size : { 14, 22, 42 } ) {
					cg_swtorStatusSize.integer = size;
					cg_swtorStatusGap.integer = size == 14 ? 2 : size == 22 ? 4 : 14;
					for ( int offset : { 0, -1500, 1500 } ) {
						cg_swtorStatusX.integer = offset;
						cg_swtorStatusY.integer = -offset;
						drawn = 0;
						DrawSelfStatus();
						CHECK( drawn == EST_NUM + 1 );
					}
				}
			}
		}
	}
	cg.time = 200;
	drawn = 0;
	DrawSelfStatus();
	CHECK( !drawn );
}

static void Receive( int time, int count ) {
	level.time = time;
	const int before = sends;
	SendStatus( cg.clientNum );
	CHECK( sends == before + 1 );
	CG_ExpForceStatus_f();
	CHECK( numStatus == count );
}

static void TestStatus() {
	const int n = cg.clientNum = 1;
	on = true;
	auto &player = g_entities[n];
	player.client = &client;
	player.health = 100;
	client.pers.connected = CON_CONNECTED;
	canSee[n] = true;
	SendStatus( n );                         // legacy client
	hudCapable[n] = true;
	player.r.svFlags = SVF_BOT;
	SendStatus( n );
	CHECK( !sends );
	player.r.svFlags = 0;
	Receive( 100, 0 );                       // initial baseline
	auto &s = ents[n].status;
	s[EST_RESIST] = { 1, 150, 5000, 10, 1 };
	level.time = 199;
	SendStatus( n );
	CHECK( sends == 1 );
	Receive( 200, 1 );
	CHECK( selfStatus[EST_RESIST].hits == 10 );
	level.time = 300;
	SendStatus( n );
	CHECK( sends == 2 );                     // same state
	s[EST_RESIST].left = 9;
	Receive( 301, 1 );
	CHECK( selfStatus[EST_RESIST].hits == 9 );
	s[EST_RESIST] = { 1, 400, 9000, 10, 2 };
	Receive( 401, 1 );
	CHECK( selfStatus[EST_RESIST].end == 9000 && selfStatus[EST_RESIST].hits == 10 );
	s[EST_SPEED] = s[EST_CLOAK] = { 2, 500, 3000, 0, 3 };
	Receive( 501, 2 );                       // one cast with matching benefits
	s[EST_CLOAK].serial = 4;
	Receive( 601, 3 );                       // independent casts
	s[EST_STUN] = { 2, 500, 3000, 0, 3 };
	Receive( 701, 4 );                       // matching timer but harmful
	cast = { 4, ECS_CHANNEL, 800, 2800, 1 };
	Receive( 801, 5 );
	CHECK( selfStatus[EST_NUM].net == 4 && !selfStatus[EST_NUM].end );
	const auto valid = cache;
	for ( const char *bad : { "0 1 4", "0 1 5 5 0", "0 0 1 2 0", "0 1 -1 10 0",
		"0 1 0 2 0 0 2 0 3 0", "0 1 3 2147483648 0", "1 1 0 4 2x", "15 1 0 4 0" } ) {
		args = bad;
		CG_ExpForceStatus_f();
		CHECK( numStatus == 5 && cache == valid && selfStatus[EST_RESIST].hits == 10 );
	}
	cast = {};
	Receive( 901, 4 );
	Receive( 3000, 1 );
	player.health = 0;
	Receive( 3100, 0 );
	CHECK( cache.empty() );
	player.health = 100;
	Receive( 3200, 1 );
	client.sess.sessionTeam = TEAM_SPECTATOR;
	Receive( 3300, 0 );
	client.sess.sessionTeam = 0;
	Receive( 3400, 1 );
	Receive( 9000, 0 );
	CHECK( cache.empty() );
}

namespace Notices {
struct Map { std::set<std::string> told; unsigned missingSpecs = 0; } map, *world = nullptr;
struct Setting { int integer; } strict, developer, *cl_swtorfxStrict = &strict, *com_developer = &developer;
static std::vector<std::string> output;
static void Com_Printf( const char *format, ... ) {
	char buffer[256];
	va_list ap;
	va_start( ap, format );
	std::vsnprintf( buffer, sizeof( buffer ), format, ap );
	va_end( ap );
	output.emplace_back( buffer );
}
#define S_COLOR_RED "^1"
#define S_COLOR_YELLOW "^3"
#include <notices.inc>
#undef S_COLOR_RED
#undef S_COLOR_YELLOW

static void Test() {
	ListMissingSpecs();
	CHECK( output.size() == 1 && output[0].find( " 0 missing" ) != std::string::npos );
	world = &map;
	for ( int i = 0; i < 4; ++i ) {
		map = {};
		output.clear();
		strict.integer = i & 1;
		developer.integer = i & 2;
		for ( int j = 0; j < 20; ++j ) {
			const auto path = "missing " + std::to_string( j ) + ".fxspec";
			Tell( path );
			Tell( path );
		}
		CHECK( map.missingSpecs == 20 && output.size() == ( i ? 20u : 4u ) );
		CHECK( i || output.back().find( "swtorfx_info --missing" ) != std::string::npos );
		Tell( "missing sound.wav" );
		CHECK( map.missingSpecs == 20 && output.back().find( "sound.wav" ) != std::string::npos );
		output.clear();
		ListMissingSpecs();
		CHECK( output.size() == 21 && output.back().find( " 20 missing" ) != std::string::npos );
		CHECK( std::set<std::string>( output.begin(), output.end() ).size() == 21 );
	}
}
} // namespace Notices

namespace Projection {
using byte = unsigned char;
using vec3_t = float[3];
using qhandle_t = int;
struct refdef_t { vec3_t vieworg; };
struct polyVert_t { vec3_t xyz; float st[2]; byte modulate[4]; };
struct { int room, triangles, full, skippedLayers; } stats, *world = &stats;
struct Quality { int layers; };
static Quality Level() { return { 2 }; }
static int Left() { return stats.room - stats.triangles; }
static int Material( const std::string &name, char mode ) {
	CHECK( mode == 'd' );
	return name == "base" ? 1 : 2;
}
static const swfx::Small *SmallOf( const std::string & ) { return nullptr; }
struct Renderer {
	std::vector<int> shaders;
	std::vector<polyVert_t> vertices;
	void AddPolyToScene( int shader, int n, const polyVert_t *p, int count ) {
		CHECK( n == 3 && count == 1 );
		shaders.push_back( shader );
		vertices.insert( vertices.end(), p, p + n );
	}
} renderer, *re = &renderer;

#define VectorSet(v,x,y,z) do { (v)[0] = (x); (v)[1] = (y); (v)[2] = (z); } while ( 0 )
#include <project.inc>
#undef VectorSet

static void Test() {
	using swfx::Vec3;
	swfx::Shine s{};
	s.layers = 2;
	s.join = 'a';
	s.additive = true;
	for ( int i = 0; i < 2; ++i ) {
		auto &layer = s.layer[i];
		layer.material = i ? "detail" : "base";
		layer.shape = 'u';
		layer.half = Vec3( 1, 1, 1 );
		layer.tile[0] = layer.tile[1] = 1;
		layer.scroll[0] = i ? 0.25f : 0;
		layer.color[0] = i ? 0.5f : 1.5f;
		layer.color[3] = 1;
	}
	// The first two corners are inside. Only the third faces the viewer.
	const Vec3 back( 0, 0, -1 );
	std::vector<swfx::Spot> spots = {
		{ Vec3(), back, Vec3() }, { Vec3( 0.5f, 0, 0 ), back, Vec3() },
		{ Vec3( 0, 2, 0 ), Vec3( 0, 0, 1 ), Vec3() }
	};
	spots[0].st[0] = 0.125f;
	const int corners[] = { 0, 1, 2 };
	refdef_t rd = { { 0, -620, 0 } };
	stats = { 3, 0, 0, 0 };
	Lay( s, &rd, spots, nullptr, corners, 1, 1, false );
	CHECK( renderer.shaders == std::vector<int>( { 1, 1, 2 } ) && stats.triangles == 3 );
	const auto &v = renderer.vertices;
	CHECK( v[0].st[0] == 0.125f && v[6].st[0] == 0.375f );
	CHECK( v[0].modulate[0] == 191 && v[6].modulate[0] == 128 );
	CHECK( v[0].modulate[3] == 255 && !v[2].modulate[3] );
	CHECK( v[1].xyz[0] == 155 && v[7].xyz[0] == 155 && std::abs( v[7].xyz[1] - 1 ) < 0.0001f );
	// A new projection must re-evaluate both facing and the lifted positions.
	renderer = {};
	stats = { 1, 0, 0, 0 };
	spots[2].normal = back;
	Lay( s, &rd, spots, nullptr, corners, 1, 0, false );
	CHECK( renderer.shaders.empty() );
	const int count = 3;
	Lay( s, &rd, spots, &count, nullptr, 1, 0, true );
	CHECK( stats.triangles == 1 && stats.skippedLayers == 1 && v[1].xyz[1] == 0 );
	CHECK( v[0].modulate[0] == 255 );
}
} // namespace Projection

int main() {
	TestPose();
	Projection::Test();
	Notices::Test();
	TestCastNames();
	Loading::Test();
	TestStatus();
	TestLayout();
	std::puts( "SWTOR pose, projection, loading, cast and private status checks passed." );
}
