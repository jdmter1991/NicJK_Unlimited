// Command line for the SWTORFX core, for tests and for checking files without the game.
#include "swfx.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static bool ReadBlock( std::string &out ) {
	unsigned char n[4];
	if ( fread( n, 1, 4, stdin ) != 4 ) return false;
	size_t len = n[0] | n[1] << 8 | n[2] << 16 | (size_t)n[3] << 24;
	out.resize( len );
	return !len || fread( &out[0], 1, len, stdin ) == len;
}
static void WriteBlock( const std::string &s ) {
	unsigned char n[4] = { (unsigned char)s.size(), (unsigned char)( s.size() >> 8 ), (unsigned char)( s.size() >> 16 ), (unsigned char)( s.size() >> 24 ) };
	fwrite( n, 1, 4, stdout );
	fwrite( s.data(), 1, s.size(), stdout );
}
static bool ReadFile( const char *path, std::string &out ) {
	FILE *f = fopen( path, "rb" );
	if ( !f ) return false;
	char b[65536];
	size_t n;
	while ( ( n = fread( b, 1, sizeof( b ), f ) ) > 0 ) out.append( b, n );
	fclose( f );
	return true;
}

static bool Alike( const std::string &a, const std::string &b ) {		// without regard to capitals
	if ( a.size() != b.size() ) return false;
	for ( size_t i = 0; i < a.size(); i++ ) if ( tolower( (unsigned char)a[i] ) != tolower( (unsigned char)b[i] ) ) return false;
	return true;
}

struct Bone {
	std::string	name;
	swfx::Vec3	at;
};

// A caster at the origin and a target straight ahead. A bone is the entity itself, unless "bone=<name>:x,y,z" puts it somewhere on both of them.
class TestHost : public swfx::Host {
public:
	bool	stage, flying;											// the target looks at the caster, and what is asked for is remembered
	float	height, speed, now;								// of the target; speed > 0: all of the caster flies from one bone of his to one of the target
	std::string from, to, sides;							// sides: "ct" as usual; who stands in for the caster and for the target of the effect, c or t
	std::vector<std::string> asked;
	float distance, gone;									// gone: how far all of it has moved along z by now
	const std::vector<Bone> &bones;
	TestHost( float d, const std::vector<Bone> &b ) : stage( false ), flying( false ), height( 0 ), speed( 0 ), now( 0 ), distance( d ), gone( 0 ), bones( b ) {}
	bool Place( bool target, const char *names, swfx::Frame &out ) {
		out = swfx::Frame();
		if ( stage && !flying && sides.size() == 2 ) target = sides[target] == 't';
		if ( stage && speed > 0 && !target && !flying ) {					// (its directions stay those of the caster)
			swfx::Frame a, b;
			flying = true;
			Place( false, from.c_str(), a );
			Place( true, to.c_str(), b );
			flying = false;
			const float x = b.pos.x - a.pos.x, y = b.pos.y - a.pos.y, z = b.pos.z - a.pos.z, way = sqrtf( x * x + y * y + z * z );
			const float k = way > 0 && now * speed < way ? now * speed / way : 1;
			out.pos = swfx::Vec3( a.pos.x + x * k, a.pos.y + y * k, a.pos.z + z * k );
			return true;
		}
		bool known = !names[0];
		for ( std::string rest = names; !rest.empty(); ) {		// "RightHand,vfx_hand_right": the first that there is
			const std::string one = rest.substr( 0, rest.find( ',' ) );
			rest.erase( 0, one.size() + 1 );
			for ( size_t i = 0; i < bones.size(); i++ ) {
				if ( bones[i].name != one && !( stage && Alike( bones[i].name, one ) ) ) continue;
				out.pos = bones[i].at;
				known = true;
				rest.clear();
				break;
			}
		}
		if ( stage ) {
			const std::string q = std::string( target ? "target" : "caster" ) + ( known ? "+" : "-" ) + names;
			if ( asked.size() < 200 && std::find( asked.begin(), asked.end(), q ) == asked.end() ) asked.push_back( q );
			if ( target ) {
				out.pos = swfx::Vec3( -out.pos.x, out.pos.y + height, -out.pos.z );
				out.ax = swfx::Vec3( -1, 0, 0 );
				out.az = swfx::Vec3( 0, 0, -1 );
			}
		}
		out.pos.z += gone + ( target ? distance : 0 );
		return true;
	}
private:
	TestHost &operator=( const TestHost & );
};

static bool Load( const std::string &name, const std::string &data, swfx::Graph &g, std::string &error ) {
	if ( !data.compare( 0, 5, "swfx " ) ) return swfx::GraphFromText( data.data(), data.size(), g, error );
	return swfx::GraphFromSource( name.c_str(), data.data(), data.size(), g, error );
}

struct Run {
	float		distance, seconds, stopAt, step, share, drift, height, speed;
	int			most, seed;
	std::string	from, to, sides;
	swfx::Pairs	params;
	std::vector<Bone> bones;
	Run() : distance( 0.7f ), seconds( 10 ), stopAt( 5 ), step( 0.05f ), share( 1 ), drift( 0 ), height( 0 ), speed( 0 ), most( swfx::Limits().particles ), seed( 1 ) {}
};

// The values for "@name" among the parameters.
static void Give( const Run &r, swfx::Graph &g ) {
	swfx::Graph own;
	if ( swfx::ApplyParams( g, r.params, own ) ) std::swap( g, own );
}

static bool Trace( const swfx::Graph &g, const Run &r, std::string &out ) {
	static const char *what[] = { "start", "stop", "", "not started" };
	const swfx::ticks_t S = swfx::TICKS_PER_SECOND;
	TestHost host( r.distance, r.bones );
	swfx::Effect e( g, host );
	std::vector<swfx::TraceEntry> t;
	bool stopped = false;
	swfx::ticks_t end = (swfx::ticks_t)( r.seconds * S ), stop = (swfx::ticks_t)( r.stopAt * S ), step = (swfx::ticks_t)( r.step * S );
	e.trace = &t;
	for ( size_t i = 0; i < r.params.size(); i++ ) e.SetParam( r.params[i].first, r.params[i].second );
	e.Start();
	while ( !e.Done() && e.Now() < end ) {
		if ( !stopped && e.Now() >= stop ) { e.Stop(); stopped = true; continue; }
		swfx::ticks_t d = step;
		if ( !stopped && e.Now() + d > stop ) d = stop - e.Now();
		e.Advance( d );
	}
	char b[64];
	out.clear();
	for ( size_t i = 0; i < t.size(); i++ ) {
		const swfx::Node &n = g.nodes[t[i].node];
		snprintf( b, sizeof( b ), "%11.7f %4d ", (double)t[i].at / S, t[i].node );
		out += b;
		out += std::string( swfx::KindName( n.kind ) ) + " \"" + n.name + "\" " + ( t[i].what == swfx::TR_EVENT ? swfx::EventName( t[i].event ) : what[t[i].what] ) + "\n";
	}
	out += e.Overrun() ? "overrun\n" : e.Done() ? "done\n" : "still running\n";
	return !e.Overrun();
}

// Files of one folder; "/art/fx/x.prt" is kept there as "art__fx__x.prt", or as tools/swtorfx/pack.py writes it.
class FolderFiles : public swfx::Files {
public:
	std::string dir;
	bool Read( const std::string &path, std::string &out ) {
		std::string n;
		for ( size_t i = 1; i < path.size(); i++ ) {
			if ( path[i] == '/' ) n += "__";
			else n += path[i];
		}
		if ( ReadFile( ( dir + "/" + n ).c_str(), out ) ) return true;
		const std::string base = dir + "/swtorfx/" + swfx::KeyText( swfx::PathKey( path ) );			// or an unpacked package
		const bool effect = path.size() > 7 && !path.compare( path.size() - 7, 7, ".fxspec" );
		return ReadFile( ( base + ( effect ? ".swfx" : ".prt" ) ).c_str(), out );
	}
};

static std::string Quoted( const std::string &s ) {
	std::string out = "\"";
	char b[8];
	for ( size_t i = 0; i < s.size(); i++ ) {
		const unsigned char c = (unsigned char)s[i];
		if ( c >= 32 && c < 127 && c != '"' && c != '\\' ) { out += (char)c; continue; }
		snprintf( b, sizeof( b ), "\\u%04x", c );
		out += b;
	}
	return out + "\"";
}

// One frame as a line of JSON, for tools/swtorfx/preview.py. parts: with the number of the part at the end of each, and all of a projector's layers, for the workspace.
static void Json( const swfx::DrawList &d, double t, bool parts ) {
	char node[16] = "";
#define NODE( n ) ( parts ? ( snprintf( node, sizeof( node ), ",%d", n ), node ) : "" )
	printf( "{\"t\":%.4f,\"sprites\":[", t );
	for ( size_t i = 0; i < d.sprites.size(); i++ ) {
		const swfx::Sprite &s = d.sprites[i];
		printf( "%s[\"%s\",%d,%d,%d,%d,[%g,%g,%g],[%g,%g,%g],[%g,%g,%g],[%g,%g,%g],%g,%g,%g,%g,%g,[%g,%g,%g,%g],%d,%d,%g%s]", i ? "," : "", s.def->material.c_str(), (int)s.facing, s.order,
			s.def->across, s.def->down, s.pos.x, s.pos.y, s.pos.z, s.right.x, s.right.y, s.right.z, s.up.x, s.up.y, s.up.z, s.axis.x, s.axis.y, s.axis.z,
			s.width, s.height, s.roll, s.pivotU, s.pivotV, s.color[0], s.color[1], s.color[2], parts && s.erode > 0 ? s.color[3] * std::max( 0.0f, 1 - s.erode ) : s.color[3], s.cell0, s.cell1, s.blend, NODE( s.node ) );
	}
	printf( "],\"strips\":[" );
	for ( size_t i = 0; i < d.strips.size(); i++ ) {
		printf( "%s[\"%s\",%d,%d,[", i ? "," : "", d.strips[i].material.c_str(), d.strips[i].cell, d.strips[i].cells );
		for ( size_t k = 0; k < d.strips[i].points.size(); k++ ) {
			const swfx::Strip::Point &q = d.strips[i].points[k];
			printf( "%s[%g,%g,%g,%g,%g,%g,%g,%g,%g]", k ? "," : "", q.pos.x, q.pos.y, q.pos.z, q.width, q.along, q.color[0], q.color[1], q.color[2], q.color[3] );
		}
		printf( "]%s]", NODE( d.strips[i].node ) );
	}
	printf( "],\"ribbons\":[" );
	for ( size_t i = 0; i < d.ribbons.size(); i++ ) {
		const swfx::Ribbon &r = d.ribbons[i];
		printf( "%s[\"%s\",%d,[", i ? "," : "", r.def->trailMaterial.c_str(), r.order );
		for ( size_t k = 0; k < r.points.size(); k++ ) {
			const swfx::Ribbon::Point &q = r.points[k];
			printf( "%s[%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g]", k ? "," : "", q.a.x, q.a.y, q.a.z, q.b.x, q.b.y, q.b.z, q.s,
				q.colorA[0], q.colorA[1], q.colorA[2], q.colorA[3], q.colorB[0], q.colorB[1], q.colorB[2], q.colorB[3] );
		}
		printf( "]%s]", NODE( r.node ) );
	}
	printf( "],\"meshes\":[" );
	for ( size_t i = 0; i < d.meshes.size(); i++ ) {
		const swfx::Mesh &m = d.meshes[i];
		printf( "%s[\"%s\",%d,[%g,%g,%g],[%g,%g,%g],[%g,%g,%g],[%g,%g,%g],[%g,%g,%g],[%g,%g,%g,%g],%d%s]", i ? "," : "", swfx::KeyText( swfx::PathKey( m.model ) ).c_str(), m.order,
			m.at.pos.x, m.at.pos.y, m.at.pos.z, m.at.ax.x, m.at.ax.y, m.at.ax.z, m.at.ay.x, m.at.ay.y, m.at.ay.z, m.at.az.x, m.at.az.y, m.at.az.z,
			m.scale[0], m.scale[1], m.scale[2], m.color[0], m.color[1], m.color[2], m.color[3], m.adds, NODE( m.node ) );
	}
	printf( "],\"lamps\":[" );
	for ( size_t i = 0; i < d.lamps.size(); i++ ) {
		const swfx::Lamp &l = d.lamps[i];
		printf( "%s[%g,%g,%g,%g,%g,%g,%g%s]", i ? "," : "", l.pos.x, l.pos.y, l.pos.z, l.range, l.color[0], l.color[1], l.color[2], NODE( l.node ) );
	}
	printf( "],\"shines\":[" );
	for ( size_t i = 0; i < d.shines.size(); i++ ) {
		const swfx::Shine &s = d.shines[i];
		printf( "%s{\"onto\":%d,\"join\":\"%c\",\"additive\":%d,\"two\":%d,\"reach\":[%g,%g,%g],\"pos\":[%g,%g,%g],\"x\":[%g,%g,%g],\"z\":[%g,%g,%g],\"layers\":[", i ? "," : "", s.onto, s.join,
			s.additive, s.two, s.reach.x, s.reach.y, s.reach.z, s.at.pos.x, s.at.pos.y, s.at.pos.z, s.at.ax.x, s.at.ax.y, s.at.ax.z,
			s.at.az.x, s.at.az.y, s.at.az.z );
		for ( int k = 0; k < s.layers; k++ ) {
			const swfx::Shine::Layer &l = s.layer[k];
			const swfx::Vec3 up( 0, 1, 0 );
			float uv[2], c[4];
			l.At( swfx::Spot( l.at.pos, up, up ), 0, s.two, uv, c );				// in its middle, on level ground, seen from above
			printf( "%s{\"shape\":\"%c\",\"image\":\"%s\",\"half\":[%g,%g,%g],\"x\":[%g,%g,%g],\"color\":[%g,%g,%g,%g],\"uv\":[%g,%g],\"middle\":%g}", k ? "," : "", l.shape, l.image.c_str(), l.half.x, l.half.y,
				l.half.z, l.at.ax.x, l.at.ax.y, l.at.ax.z, l.color[0], l.color[1], l.color[2], l.color[3], uv[0], uv[1], c[3] );
		}
		if ( parts ) {
			printf( "],\"node\":%d,\"order\":%d,\"full\":[", s.node, s.order );
			for ( int k = 0; k < s.layers; k++ ) {
				const swfx::Shine::Layer &l = s.layer[k];
				printf( "%s[\"%s\",[%g,%g,%g],[%g,%g,%g],[%g,%g,%g],[%g,%g],[%g,%g],%g,%g,%g,%g]", k ? "," : "", l.material.c_str(), l.at.pos.x, l.at.pos.y, l.at.pos.z, l.at.ay.x, l.at.ay.y, l.at.ay.z,
					l.at.az.x, l.at.az.y, l.at.az.z, l.tile[0], l.tile[1], l.scroll[0], l.scroll[1], l.start, l.stop, l.facing, l.edge );
			}
		}
		printf( "]}" );
	}
	printf( "]}\n" );
#undef NODE
}

// What an effect draws, frame by frame.
static int Show( const std::string &name, const Run &r, const std::string &dir, int all ) {
	const swfx::ticks_t S = swfx::TICKS_PER_SECOND;
	std::string src, error;
	swfx::Graph g;
	FolderFiles files;
	files.dir = dir;
	if ( !ReadFile( name.c_str(), src ) || !Load( name, src, g, error ) ) { fprintf( stderr, "%s: %s\n", name.c_str(), error.c_str() ); return 1; }
	Give( r, g );
	swfx::Library lib( files );
	TestHost host( r.distance, r.bones );
	swfx::Instance e( g, lib, host, (uint32_t)r.seed );
	std::vector<swfx::TraceEntry> trace;
	std::string sounds;
	host.stage = all == 3;
	host.height = r.height;
	host.speed = r.speed;
	host.from = r.from;
	host.to = r.to;
	host.sides = r.sides;
	if ( all == 3 ) {
		e.Run().trace = &trace;
		printf( "{\"scene\":1,\"step\":%g,\"nodes\":[", r.step );
		for ( size_t i = 0; i < g.nodes.size(); i++ ) printf( "%s[%u,\"%s\",%s]", i ? "," : "", (unsigned)i, swfx::KindName( g.nodes[i].kind ), Quoted( g.nodes[i].name ).c_str() );
		printf( "]}\n" );
	}
	for ( size_t i = 0; i < r.params.size(); i++ ) e.Run().SetParam( r.params[i].first, r.params[i].second );
	e.limits.share = r.share;
	e.limits.particles = r.most;
	e.Start();
	swfx::DrawList d;
	std::vector<swfx::Noise> heard;
	bool stopped = false;
	int most = 0;
	for ( double t = 0; t < r.seconds && !e.Done(); t += r.step ) {
		if ( !stopped && t >= r.stopAt ) { e.Stop(); stopped = true; }
		host.gone = (float)( r.drift * ( t + r.step ) );
		host.now = (float)( t + r.step );
		e.Advance( (swfx::ticks_t)( r.step * S + 0.5 ) );
		d.Clear();
		e.Draw( d );
		if ( e.Particles() > most ) most = e.Particles();
		if ( all == 3 ) {
			heard.clear();
			e.Sounds( heard );
			for ( size_t i = 0; i < heard.size(); i++ ) {
				char b[48];
				if ( !heard[i].fresh ) continue;
				snprintf( b, sizeof( b ), "%s[%g,%d,", sounds.empty() ? "" : ",", t + r.step - heard[i].age, heard[i].node );
				sounds += b + Quoted( heard[i].events ) + "]";
			}
		}
		if ( all >= 2 ) { Json( d, t + r.step, all == 3 ); continue; }
		printf( "%7.3f sprites %u strips %u meshes %u lamps %u ribbons %u\n", t + r.step, (unsigned)d.sprites.size(), (unsigned)d.strips.size(), (unsigned)d.meshes.size(), (unsigned)d.lamps.size(), (unsigned)d.ribbons.size() );
		for ( size_t i = 0; all && i < d.sprites.size(); i++ ) {
			const swfx::Sprite &s = d.sprites[i];
			printf( "   %-52s %8.4f %8.4f %8.4f size %.4f %.4f roll %.2f rgba %.2f %.2f %.2f %.2f cell %d>%d %.2f", s.def->path.substr( s.def->path.rfind( '/' ) + 1 ).c_str(),
				s.pos.x, s.pos.y, s.pos.z, s.width, s.height, s.roll, s.color[0], s.color[1], s.color[2], s.color[3], s.cell0, s.cell1, s.blend );
			if ( s.erode >= 0 ) printf( " gone %.3f", s.erode );
			printf( "\n" );
		}
		for ( size_t i = 0; all && i < d.strips.size(); i++ ) {
			printf( "   strip of node %d: %u points, column %d of %d\n", d.strips[i].node, (unsigned)d.strips[i].points.size(), d.strips[i].cell, d.strips[i].cells );
		}
		heard.clear();
		e.Sounds( heard );
		for ( size_t i = 0; i < heard.size(); i++ ) {
			printf( "   sound %s %.3f %s%s\n", heard[i].events, heard[i].age, heard[i].fresh ? "begins" : "plays", heard[i].on ? "" : ", ended" );
		}
	}
	if ( all == 2 ) return 0;
	if ( all == 3 ) {
		static const char *what[] = { "start", "stop", "", "refused" };
		printf( "{\"end\":1,\"done\":%d,\"dropped\":%d,\"most\":%d,\"sounds\":[%s],\"trace\":[", e.Done(), e.Dropped(), most, sounds.c_str() );
		for ( size_t i = 0; i < trace.size() && i < 5000; i++ ) {
			printf( "%s[%g,%d,\"%s\"]", i ? "," : "", (double)trace[i].at / S, trace[i].node, trace[i].what == swfx::TR_EVENT ? swfx::EventName( trace[i].event ) : what[trace[i].what] );
		}
		printf( "],\"asked\":[" );
		for ( size_t i = 0; i < host.asked.size(); i++ ) printf( "%s%s", i ? "," : "", Quoted( host.asked[i] ).c_str() );
		printf( "],\"problems\":[" );
		for ( size_t i = 0; i < lib.problems.size(); i++ ) printf( "%s%s", i ? "," : "", Quoted( lib.problems[i] ).c_str() );
		printf( "]}\n" );
		return 0;
	}
	printf( "%s, most particles %d, dropped %d\n", e.Done() ? "done" : "still running", most, e.Dropped() );
	for ( size_t i = 0; i < lib.problems.size(); i++ ) printf( "problem: %s\n", lib.problems[i].c_str() );
	return 0;
}

// Files that the other side of the pipe has: ask with "?path", get a block, empty when there is no such file.
class PipeFiles : public swfx::Files {
public:
	bool Read( const std::string &path, std::string &out ) {
		WriteBlock( "?" + path );
		fflush( stdout );
		return ReadBlock( out ) && !out.empty();
	}
};

static bool Fine( float x ) { return x > -1e7f && x < 1e7f; }		// false for NaN as well

// One effect at 30 frames per second, stopped after 2 of 4 seconds: what it shows at most, and whether every number is usable.
static std::string DrawOne( const swfx::Graph &g, swfx::Library &lib ) {
	const swfx::ticks_t step = swfx::TICKS_PER_SECOND / 30;
	const std::vector<Bone> none;
	TestHost host( 1, none );
	swfx::Instance e( g, lib, host, 1 );
	swfx::DrawList d;
	size_t most[4] = { 0, 0, 0, 0 }, points = 0, wild = 0;
	float size = 0;
	e.Start();
	const clock_t t0 = clock();
	int frame = 0;
	for ( ; frame < 120 && !e.Done(); frame++ ) {
		if ( frame == 60 ) e.Stop();
		e.Advance( step );
		d.Clear();
		e.Draw( d );
		const size_t now[4] = { d.sprites.size(), d.strips.size() + d.ribbons.size(), d.meshes.size(), d.lamps.size() };
		for ( int i = 0; i < 4; i++ ) if ( now[i] > most[i] ) most[i] = now[i];
		for ( size_t i = 0; i < d.sprites.size(); i++ ) {
			const swfx::Sprite &s = d.sprites[i];
			const float v[] = { s.pos.x, s.pos.y, s.pos.z, s.width, s.height, s.roll, s.color[0], s.color[1], s.color[2], s.color[3], s.right.x, s.up.y, s.axis.z, s.pivotU, s.pivotV };
			for ( size_t k = 0; k < sizeof( v ) / sizeof( v[0] ); k++ ) wild += !Fine( v[k] );
			wild += s.cell0 < 0 || s.cell1 < 0 || s.cell0 >= s.def->across * s.def->down || s.cell1 >= s.def->across * s.def->down;
			if ( s.width > size ) size = s.width;
		}
		for ( size_t i = 0; i < d.strips.size(); i++ ) {
			if ( d.strips[i].points.size() > points ) points = d.strips[i].points.size();
			for ( size_t k = 0; k < d.strips[i].points.size(); k++ ) {
				const swfx::Strip::Point &q = d.strips[i].points[k];
				wild += !Fine( q.pos.x ) || !Fine( q.pos.y ) || !Fine( q.pos.z ) || !Fine( q.width ) || !Fine( q.along ) || !Fine( q.color[0] ) || !Fine( q.color[3] );
			}
		}
		for ( size_t i = 0; i < d.ribbons.size(); i++ ) {
			if ( d.ribbons[i].points.size() > points ) points = d.ribbons[i].points.size();
			for ( size_t k = 0; k < d.ribbons[i].points.size(); k++ ) {
				const swfx::Ribbon::Point &q = d.ribbons[i].points[k];
				wild += !Fine( q.a.x ) || !Fine( q.a.y ) || !Fine( q.a.z ) || !Fine( q.b.x ) || !Fine( q.b.y ) || !Fine( q.b.z ) || !( q.s >= 0 && q.s <= 1 ) || !Fine( q.colorA[3] ) || !Fine( q.colorB[0] );
			}
		}
		for ( size_t i = 0; i < d.meshes.size(); i++ ) {
			const swfx::Mesh &m = d.meshes[i];
			const float v[] = { m.at.pos.x, m.at.pos.y, m.at.pos.z, m.at.ax.x, m.at.ay.y, m.at.az.z, m.scale[0], m.scale[1], m.scale[2], m.color[0], m.color[1], m.color[2], m.color[3] };
			for ( size_t k = 0; k < sizeof( v ) / sizeof( v[0] ); k++ ) wild += !Fine( v[k] );
		}
		for ( size_t i = 0; i < d.shines.size(); i++ ) {
			const swfx::Shine &s = d.shines[i];
			wild += !Fine( s.reach.x ) || !Fine( s.reach.y ) || !Fine( s.reach.z ) || !Fine( s.layer[0].color[0] ) || !Fine( s.layer[0].at.pos.x ) || !Fine( s.layer[0].start );
		}
		for ( size_t i = 0; i < d.lamps.size(); i++ ) wild += !Fine( d.lamps[i].pos.x ) || !Fine( d.lamps[i].range ) || !Fine( d.lamps[i].color[0] );
	}
	char line[256];
	snprintf( line, sizeof( line ), "=%u %u %u %u %u %u %d %d %d %.3f %.1f", (unsigned)most[0], (unsigned)most[1], (unsigned)most[2], (unsigned)most[3], (unsigned)points,
		(unsigned)wild, e.Dropped(), frame, e.Done() ? 1 : 0, size, ( clock() - t0 ) * 1000.0 / CLOCKS_PER_SEC );
	return line;
}

int main( int argc, char **argv ) {
	std::string error, text, again;
	swfx::Graph g, h;
#ifdef _WIN32
	_setmode( _fileno( stdin ), _O_BINARY );
	_setmode( _fileno( stdout ), _O_BINARY );
#endif
	if ( argc == 2 && !strcmp( argv[1], "bulk" ) ) {			// blocks on stdin: path, source. Out: the text, or "!reason"
		std::string path, src;
		while ( ReadBlock( path ) && ReadBlock( src ) ) {
			if ( !swfx::GraphFromSource( path.c_str(), src.data(), src.size(), g, error ) ) {
				WriteBlock( "!" + error );
				continue;
			}
			swfx::GraphToText( g, text );
			if ( !swfx::GraphFromText( text.data(), text.size(), h, error ) ) {
				WriteBlock( "!text: " + error );
				continue;
			}
			swfx::GraphToText( h, again );
			WriteBlock( again == text ? text : std::string( "!text differs after reading it back" ) );
		}
		return 0;
	}
	if ( argc >= 3 && !strcmp( argv[1], "compile" ) ) {
		std::string src;
		if ( !ReadFile( argv[2], src ) ) { fprintf( stderr, "cannot read %s\n", argv[2] ); return 2; }
		if ( !swfx::GraphFromSource( argc > 3 ? argv[3] : "", src.data(), src.size(), g, error ) ) { fprintf( stderr, "%s\n", error.c_str() ); return 1; }
		swfx::GraphToText( g, text );
		fwrite( text.data(), 1, text.size(), stdout );
		for ( size_t i = 0; i < g.problems.size(); i++ ) {
			fprintf( stderr, "%s: node %d %s \"%s\"\n", g.problems[i].code, g.problems[i].node, g.problems[i].field.c_str(), g.problems[i].value.c_str() );
		}
		return 0;
	}
	if ( argc == 2 && !strcmp( argv[1], "keys" ) ) {			// in: path, source of a .prt or .fxspec. Out: its path key and the materials it draws with
		std::string path, src;
		while ( ReadBlock( path ) && ReadBlock( src ) ) {
			std::string out = swfx::KeyText( swfx::PathKey( path ) );
			swfx::Prt prt;
			swfx::Graph one;
			if ( path.size() > 4 && !path.compare( path.size() - 4, 4, ".prt" ) ) {
				if ( prt.Parse( src.data(), src.size(), error ) ) {
					out += " " + prt.material;
					if ( !prt.softMaterial.empty() ) out += " " + prt.softMaterial;
					if ( !prt.erodeMaterial.empty() ) out += " " + prt.erodeMaterial;
					if ( prt.trails ) out += " " + prt.trailMaterial;
				}
			} else if ( swfx::GraphFromSource( path.c_str(), src.data(), src.size(), one, error ) ) {
				for ( size_t i = 0; i < one.nodes.size(); i++ ) if ( one.nodes[i].kind == swfx::K_ZAP ) out += " " + swfx::ZapMaterial( one.nodes[i] );
			}
			WriteBlock( out );
		}
		return 0;
	}
	if ( argc >= 3 && !strcmp( argv[1], "model" ) ) {			// reads models; with "damage" as the last word also a few thousand damaged copies of each
		const bool damage = !strcmp( argv[argc - 1], "damage" );
		int bad = 0;
		for ( int a = 2; a < argc - damage; a++ ) {
			std::string data;
			swfx::Model m;
			if ( !ReadFile( argv[a], data ) || !swfx::Model::Read( data, m, error ) ) {
				printf( "%s: %s\n", argv[a], error.c_str() );
				bad++;
				continue;
			}
			printf( "%s\n", argv[a] );
			for ( size_t i = 0; i < m.surfaces.size(); i++ ) {
				const swfx::Model::Surface &s = m.surfaces[i];
				printf( "  %d vertices %d triangles%s%s%s", (int)s.pos.size() / 3, (int)s.tris.size() / 3, s.lit ? " lit" : "", s.two ? " two-sided" : "", s.light ? " light" : "" );
				for ( size_t k = 0; k < s.layers.size(); k++ ) {
					const swfx::Model::Layer &l = s.layers[k];
					float at[2], c[4], x = s.Slope( 0.5f );
					swfx::Model::Motion( l, 0.25 ).Of( &s.uv[l.uv][0], at );
					l.At( at[0], at[1], c );
					printf( " | %s uv%d%s", l.material.empty() ? "-" : l.material.c_str(), l.uv, l.warped ? " warped" : l.solid ? " solid" : "" );
					for ( size_t n = 0; n < l.masks.size(); n++ ) printf( " mask%d/%d", l.masks[n].layer, l.masks[n].how );
					printf( " at %g,%g grid %g,%g,%g,%g hue", at[0], at[1], c[0], c[1], c[2], c[3] );
					for ( int n = 0; n < 4; n++ ) printf( "%c%g", n ? ',' : ' ', l.hue[0][n] + ( l.hue[1][n] - l.hue[0][n] ) * x );
				}
				printf( "\n" );
			}
			unsigned int seed = 1;
			int taken = 0;
			for ( int k = 0; damage && k < 3000; k++ ) {
				std::string copy = data;
				seed = seed * 1103515245u + 12345u;
				if ( k % 3 == 0 ) copy.resize( seed % data.size() );
				else copy[( seed >> 8 ) % ( k % 3 == 1 ? 200 < data.size() ? 200 : data.size() : data.size() )] ^= (char)( 1 << ( seed & 7 ) );
				taken += swfx::Model::Read( copy, m, error );
			}
			if ( damage ) printf( "  %d of 3000 damaged copies were still readable\n", taken );
		}
		return bad ? 1 : 0;
	}
	if ( argc == 15 && !strcmp( argv[1], "spot" ) ) {			// spot <shape> <tile u v> <half x y z> <point x y z> <normal x y z> <falloff>: its places on the picture and their weights
		float a[12];
		for ( int i = 0; i < 12; i++ ) a[i] = (float)atof( argv[3 + i] );
		swfx::Shine::Layer l;
		l.shape = argv[2][0];
		l.tile[0] = a[0];
		l.tile[1] = a[1];
		l.scroll[0] = l.scroll[1] = 0;
		l.half = swfx::Vec3( a[2], a[3], a[4] );
		for ( int i = 0; i < 4; i++ ) l.color[i] = 1;
		l.start = a[11] > 0 ? 1.0f : -2.0f;
		l.stop = a[11] > 0 ? 0.0f : -3.0f;
		l.facing = l.edge = 1;
		const swfx::Spot x( swfx::Vec3( a[5], a[6], a[7] ), swfx::Vec3( a[8], a[9], a[10] ), swfx::Vec3( 0, 1, 0 ) );
		printf( "[" );
		for ( int i = 0; i < l.Planes(); i++ ) {
			float uv[2], c[4];
			l.At( x, i, false, uv, c );
			printf( "%s[%g,%g,%g]", i ? "," : "", uv[0], uv[1], c[3] );
		}
		printf( "]\n" );
		return 0;
	}
	if ( argc >= 13 && !strcmp( argv[1], "cut" ) ) {			// cut <reach x> <reach y> <points>: a surface in the cells of a projector that looks down
		swfx::Shine s;
		std::vector<swfx::Vec3> in, out;
		std::vector<int> counts;
		s.at = swfx::Frame().Child( swfx::Vec3(), swfx::Vec3( -90, 0, 0 ) );
		s.reach = swfx::Vec3( (float)atof( argv[2] ), (float)atof( argv[3] ), 1 );
		for ( int i = 4; i + 2 < argc; i += 3 ) in.push_back( swfx::Vec3( (float)atof( argv[i] ), (float)atof( argv[i + 1] ), (float)atof( argv[i + 2] ) ) );
		s.Cut( &in[0], (int)in.size(), out, counts );
		printf( "[" );
		for ( size_t i = 0, k = 0; i < counts.size(); i++ ) {
			printf( "%s[", i ? "," : "" );
			for ( int c = 0; c < counts[i]; c++, k++ ) printf( "%s[%g,%g,%g]", c ? "," : "", out[k].x, out[k].y, out[k].z );
			printf( "]" );
		}
		printf( "]\n" );
		return 0;
	}
	if ( argc == 2 && !strcmp( argv[1], "drawbulk" ) ) {		// in: path, source. Out: "=sprites strips meshes lamps points wild dropped frames done size ms", or "!error"
		PipeFiles files;
		swfx::Library *lib = new swfx::Library( files );
		std::string name, src;
		while ( ReadBlock( name ) && ReadBlock( src ) ) {
			swfx::Graph one;
			WriteBlock( Load( name, src, one, error ) ? DrawOne( one, *lib ) : "!" + error );
			fflush( stdout );
		}
		for ( size_t i = 0; i < lib->problems.size(); i++ ) WriteBlock( "#" + lib->problems[i] );
		delete lib;
		return 0;
	}
	if ( argc == 2 && !strcmp( argv[1], "tracebulk" ) ) {		// as bulk. Out: "same|DIFFERENT events frames overrun done", from source and compiled
		std::string path, src, a, b, c;
		while ( ReadBlock( path ) && ReadBlock( src ) ) {
			if ( !Load( path, src, g, error ) ) { WriteBlock( "!" + error ); continue; }
			swfx::GraphToText( g, text );
			if ( !swfx::GraphFromText( text.data(), text.size(), h, error ) ) { WriteBlock( "!" + error ); continue; }
			Run r, fine;
			fine.step = 0.0081f;
			bool ok = Trace( g, r, a );
			Trace( h, r, b );
			Trace( g, fine, c );
			size_t lines = 0;
			for ( size_t i = 0; i < a.size(); i++ ) lines += a[i] == '\n';
			char o[96];
			snprintf( o, sizeof( o ), "%s %s %u %s %s", a == b ? "same" : "DIFFERENT", a == c ? "same" : "DIFFERENT", (unsigned)lines, ok ? "ok" : "overrun",
				a.size() > 5 && !a.compare( a.size() - 5, 5, "done\n" ) ? "done" : "running" );
			WriteBlock( o );
		}
		return 0;
	}
	if ( argc >= 3 && ( !strcmp( argv[1], "trace" ) || !strcmp( argv[1], "draw" ) ) ) {
		std::string dir;
		int full = 0;
		std::string src;
		Run r;
		for ( int i = 3; i < argc; i++ ) {
			const char *eq = strchr( argv[i], '=' );
			if ( !eq ) continue;
			std::string k( argv[i], eq - argv[i] );
			if ( k == "distance" ) r.distance = (float)atof( eq + 1 );
			else if ( k == "seconds" ) r.seconds = (float)atof( eq + 1 );
			else if ( k == "stop" ) r.stopAt = (float)atof( eq + 1 );
			else if ( k == "step" ) r.step = (float)atof( eq + 1 );
			else if ( k == "share" ) r.share = (float)atof( eq + 1 );
			else if ( k == "drift" ) r.drift = (float)atof( eq + 1 );		// units per second
			else if ( k == "height" ) r.height = (float)atof( eq + 1 );
			else if ( k == "seed" ) r.seed = atoi( eq + 1 );
			else if ( k == "sides" ) r.sides = eq + 1;
			else if ( k == "carry" ) {								// a power whose projectile has no way of its own: carry=<bone>:<bone of the target>:<units per second>
				const std::string v( eq + 1 );
				const size_t a = v.find( ':' ), b = v.rfind( ':' );
				if ( a == std::string::npos || a == b ) { fprintf( stderr, "carry=<bone>:<bone of the target>:<speed>\n" ); return 2; }
				r.from = v.substr( 0, a );
				r.to = v.substr( a + 1, b - a - 1 );
				r.speed = (float)atof( v.c_str() + b + 1 );
			}
			else if ( k == "most" ) r.most = atoi( eq + 1 );
			else if ( k == "files" ) dir = eq + 1;
			else if ( k == "all" ) full = atoi( eq + 1 );
			else if ( k == "bone" ) {
				const char *at = strchr( eq, ':' );
				Bone b;
				if ( !at || !swfx::ParseVec3( at + 1, b.at ) ) { fprintf( stderr, "bone=<name>:x,y,z\n" ); return 2; }
				b.name.assign( eq + 1, at - eq - 1 );
				r.bones.push_back( b );
			}
			else r.params.push_back( std::make_pair( k, std::string( eq + 1 ) ) );
		}
		if ( !strcmp( argv[1], "draw" ) ) return Show( argv[2], r, dir, full );
		if ( !ReadFile( argv[2], src ) || !Load( "", src, g, error ) ) { fprintf( stderr, "%s: %s\n", argv[2], error.c_str() ); return 1; }
		Give( r, g );
		bool ok = Trace( g, r, text );
		fwrite( text.data(), 1, text.size(), stdout );
		return ok ? 0 : 1;
	}
	fprintf( stderr, "swfx_tool trace <file> [distance= seconds= stop= step= bone=name:x,y,z NAME=value @name=value]\nswfx_tool draw <file> files=<folder> [all=1|2|3 share=0..1 most=<particles> height= seed= sides=ct|cc|tt|tc carry=<bone>:<bone>:<speed> ...]\nswfx_tool compile <file.fxspec> [virtual path] | bulk\n" );
	return 2;
}
