// Native SWTOR effects: loads the installed definitions, runs what the cgame starts and draws it.
//
// The work of an effect (events, movers, particles, lightning) is in ../swtorfx and knows nothing of this engine. Here are its files, its
// clock, the change from SWTOR's units and axes to JA's, and the drawing. Files are named by the key that the SWTOR archives use:
//   swtorfx/<key>.swfx     a compiled effect; <key>.fxspec is the same effect as the game has it
//   swtorfx/<key>.prt      a particle definition
//   swtorfx/m/<material>   shaders: a texture with the hue ramp of its particle baked in
//   swtorfx/<key>.swmdl    a model: triangles and the moving layers of their materials
//   swtorfx/<key>.snd      a sound event (the key of /sound/<event>): how it goes on, and its files
//   swtorfx/<name>.index   "<key> <path>" for each effect of a package, so that they can be listed
// tools/swtorfx/pack.py writes them from the user's own SWTOR installation.
#include "client.h"
#include "FxScheduler.h"
#include "cl_swtorfx.h"
#include "../swtorfx/swfx.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>

static const float	UNITS = 310.0f;					// JA units in one SWTOR unit
static const int	MAX_INSTANCES = 128;
static const int	MAX_QUADS = 12000;				// per view: a third of what the renderers keep for polygons
static const int	CATCH_UP = 10000;				// ms: an effect that began longer ago than this starts here
static const int	STEP = 100;						// ms at most in one step
static const size_t	MAX_FILE = 1 << 20, MAX_MODEL = 8 << 20;

static cvar_t	*cg_swtorFX, *cg_swtorFXQuality, *cl_swtorfxStrict, *cl_swtorfxSource;

// SWTOR has y up and characters that look along z; x, y, z there are x, z, -y here.
static swfx::Vec3 In( const vec3_t v, float k ) { return swfx::Vec3( v[0] * k, v[2] * k, -v[1] * k ); }
static void Out( const swfx::Vec3 &v, float k, vec3_t o ) { VectorSet( o, v.x * k, -v.z * k, v.y * k ); }

// ---------------------------------------------------------------- files
class GameFiles : public swfx::Files {
public:
	bool Load( const std::string &name, std::string &out, size_t most = MAX_FILE ) {
		void *buf = NULL;
		const long len = FS_ReadFile( name.c_str(), &buf );
		if ( !buf ) return false;
		const bool ok = len > 0 && (size_t)len <= most;
		if ( ok ) out.assign( (const char *)buf, len );
		FS_FreeFile( buf );
		return ok;
	}
	bool Read( const std::string &path, std::string &out ) {
		const std::string base = "swtorfx/" + swfx::KeyText( swfx::PathKey( path ) );
		if ( path.size() > 7 && !path.compare( path.size() - 7, 7, ".fxspec" ) ) {
			const bool source = cl_swtorfxSource->integer != 0;
			return Load( base + ( source ? ".fxspec" : ".swfx" ), out ) || Load( base + ( source ? ".swfx" : ".fxspec" ), out );
		}
		return Load( base + ".prt", out );
	}
};

struct Fx {
	std::string			path;
	const swfx::Graph	*graph;
};

struct Anchor {
	bool				known;
	swfx::Frame			ground;
	struct Bone { std::string name; bool known; swfx::Frame at; };
	std::vector<Bone>	bones;
	Anchor() : known( false ) {}
};

struct Event {
	bool				loop;
	float				limit;
	struct File { sfxHandle_t sfx; float seconds; };
	std::vector<File>	files;
	Event() : loop( false ), limit( 0 ) {}
};

struct Voice {								// a sound that goes on, or that is cut when its part stops
	uint32_t			id;
	sfxHandle_t			sfx;
	bool				loop, seen;
	float				end;				// its age in seconds; 0 = none
	vec3_t				at;
};

struct Playing : public swfx::Host {
	~Playing() { for ( size_t i = 0; i < voices.size(); i++ ) if ( !voices[i].loop ) S_MoveSound( voices[i].sfx, voices[i].at, NULL ); }
	std::vector<Voice>	voices;
	int					fx, serial, time;			// time: the moment it has reached, in ms
	bool				begun, stopped, stopSent;
	Anchor				anchor[2];
	std::unique_ptr<swfx::Instance> run;
	std::vector<std::pair<std::string, std::string> > params;

	bool Place( bool target, const char *names, swfx::Frame &out ) {
		Anchor &a = anchor[target];
		if ( !a.known ) return false;
		for ( const char *s = names; *s; ) {						// "RightHand,vfx_hand_right": the first that there is
			const char *e = strchr( s, ',' );
			std::string one( s, e ? e - s : strlen( s ) );
			while ( !one.empty() && one[0] == ' ' ) one.erase( 0, 1 );
			while ( !one.empty() && one[one.size() - 1] == ' ' ) one.erase( one.size() - 1 );
			if ( const swfx::Frame *f = Find( a, one ) ) {
				out = *f;
				return true;
			}
			if ( !e ) break;
			s = e + 1;
		}
		out = a.ground;
		return true;
	}
	void Ask( const char *names ) {								// makes sure that the cgame is asked for these bones before the first frame
		swfx::Frame f;
		const bool known[2] = { anchor[0].known, anchor[1].known };
		anchor[0].known = anchor[1].known = true;
		Place( false, names, f );
		Place( true, names, f );
		anchor[0].known = known[0];
		anchor[1].known = known[1];
	}
private:
	static const swfx::Frame *Find( Anchor &a, const std::string &name ) {
		if ( name.empty() ) return NULL;
		for ( size_t i = 0; i < a.bones.size(); i++ ) {
			if ( !Q_stricmp( a.bones[i].name.c_str(), name.c_str() ) ) return a.bones[i].known ? &a.bones[i].at : NULL;
		}
		Anchor::Bone b;
		b.name = name;
		b.known = false;
		if ( a.bones.size() < 64 ) a.bones.push_back( b );
		return NULL;
	}
};

struct Shape {
	swfx::Model			model;
	std::vector<std::vector<qhandle_t> > shaders;		// of each layer of each surface
};

struct World {
	GameFiles			files;
	swfx::Library		lib;
	std::vector<Fx>		fx;									// handle - 1
	std::map<std::string, int> names;
	std::unique_ptr<Playing> playing[MAX_INSTANCES];
	std::map<std::string, qhandle_t> materials;
	std::vector<qhandle_t> ofPrt;							// by Prt::id; -1 = not asked yet
	std::map<uint64_t, Shape> shapes;						// by the key of the model
	std::map<std::string, Event> events;					// by "Play_x"
	std::vector<swfx::Noise> noises;
	int					heard;								// the client frame in which the sounds were last looked after
	std::set<std::string> told;
	size_t				problems;							// of the library, already told
	int					serial;
	swfx::DrawList		list;
	int					quads, dropped, particles, most, triangles;
	World() : lib( files ), heard( -1 ), problems( 0 ), serial( 0 ), quads( 0 ), dropped( 0 ), particles( 0 ), most( 0 ), triangles( 0 ) {}
};
static World	*world;
static bool S_Started( void ) { return Cvar_VariableIntegerValue( "s_initsound" ) != 0; }

static void Tell( const std::string &what ) {
	if ( world->told.insert( what ).second ) {
		Com_Printf( cl_swtorfxStrict->integer ? S_COLOR_RED "SWTORFX: %s\n" : S_COLOR_YELLOW "SWTORFX: %s\n", what.c_str() );
	}
}

static void TellProblems( void ) {
	for ( ; world->problems < world->lib.problems.size(); world->problems++ ) Tell( world->lib.problems[world->problems] );
}

static qhandle_t Material( const std::string &key ) {
	std::map<std::string, qhandle_t>::iterator it = world->materials.find( key );
	if ( it != world->materials.end() ) return it->second;
	const qhandle_t h = re->RegisterShader( ( "swtorfx/m/" + key ).c_str() );
	if ( !h ) Tell( "no material swtorfx/m/" + key );
	return world->materials[key] = h;
}

static qhandle_t MaterialOf( const swfx::Prt *p ) {
	if ( p->id >= (int)world->ofPrt.size() ) world->ofPrt.resize( p->id + 64, -1 );
	qhandle_t &h = world->ofPrt[p->id];
	if ( h < 0 ) h = p->material.empty() ? 0 : Material( p->material );
	return h;
}

static const Shape &ShapeOf( const char *name ) {
	const uint64_t key = swfx::PathKey( name );
	std::map<uint64_t, Shape>::iterator it = world->shapes.find( key );
	if ( it != world->shapes.end() ) return it->second;
	Shape		&s = world->shapes[key];
	std::string	data, error;
	if ( !world->files.Load( "swtorfx/" + swfx::KeyText( key ) + ".swmdl", data, MAX_MODEL ) ) Tell( std::string( "no model " ) + name );
	else if ( !swfx::Model::Read( data, s.model, error ) ) Tell( std::string( name ) + ": " + error );
	for ( size_t i = 0; i < s.model.surfaces.size(); i++ ) {
		s.shaders.push_back( std::vector<qhandle_t>() );
		const std::vector<swfx::Model::Layer> &l = s.model.surfaces[i].layers;
		for ( size_t k = 0; k < l.size(); k++ ) s.shaders.back().push_back( l[k].material.empty() ? 0 : Material( l[k].material ) );
	}
	return s;
}

static const Event &SoundEvent( const char *events ) {
	std::string name( events, strcspn( events, "," ) );
	while ( !name.empty() && name[name.size() - 1] == ' ' ) name.erase( name.size() - 1 );
	std::map<std::string, Event>::iterator it = world->events.find( name );
	if ( it != world->events.end() ) return it->second;
	Event		&e = world->events[name];
	std::string	key = "/sound/" + name, text;
	for ( size_t i = 0; i < key.size(); i++ ) key[i] = (char)tolower( (byte)key[i] );
	if ( !world->files.Load( "swtorfx/" + swfx::KeyText( swfx::PathKey( key ) ) + ".snd", text ) ) {
		Tell( "no sound for " + name );
		return e;
	}
	for ( size_t a = 0; a < text.size(); ) {
		size_t end = text.find( '\n', a );
		if ( end == std::string::npos ) end = text.size();
		const std::string line = text.substr( a, end - a );
		char file[MAX_QPATH];
		Event::File f;
		int loop;
		if ( sscanf( line.c_str(), "file %63s %f", file, &f.seconds ) == 2 ) {
			f.sfx = S_RegisterSound( file );
			if ( f.sfx > 0 ) e.files.push_back( f );
			else if ( S_Started() ) Tell( std::string( "cannot load " ) + file );
		} else if ( sscanf( line.c_str(), "loop %d", &loop ) == 1 ) e.loop = loop != 0;
		else sscanf( line.c_str(), "limit %f", &e.limit );
		a = end + 1;
	}
	return e;
}

// Loads what an effect can show, so that nothing is read from the disk while it plays.
static void Precache( const swfx::Graph &g, int depth ) {
	for ( size_t i = 0; i < g.nodes.size(); i++ ) {
		const swfx::Node	&n = g.nodes[i];
		const char			*res = n.Value( "_fxResourceName" );
		if ( n.kind == swfx::K_EMITTER && res && *res && !strstr( res, "fxtemplate_dummy_point" ) ) {
			const swfx::Prt *p = world->lib.Particle( res );
			for ( int level = 0; p && level < 4; level++ ) {
				MaterialOf( p );
				if ( p->trails ) Material( p->trailMaterial );
				if ( p->type == swfx::PT_MODEL && !p->model.empty() ) ShapeOf( p->model.c_str() );
				if ( p->type == swfx::PT_EFFECT && depth < 4 ) {
					const swfx::Graph *inner = world->lib.Spec( p->effect );
					if ( inner ) Precache( *inner, depth + 1 );
				}
				p = p->type == swfx::PT_EMITTER && !p->emit.empty() ? world->lib.Particle( p->emit ) : NULL;
			}
		} else if ( n.kind == swfx::K_ZAP ) {
			Material( swfx::ZapMaterial( n ) );
		} else if ( n.kind == swfx::K_SOUND3D || n.kind == swfx::K_SOUND ) {
			if ( res && *res ) SoundEvent( res );
		} else if ( n.kind == swfx::K_MODEL ) {
			if ( res && *res ) ShapeOf( swfx::CanonicalPath( res ).c_str() );
		} else if ( n.kind == swfx::K_PROJECTOR || n.kind == swfx::K_FOLLOWER ) {
			Tell( va( "%s: %s parts are not drawn yet", g.path.c_str(), swfx::KindName( n.kind ) ) );
		}
	}
	TellProblems();
}

// ---------------------------------------------------------------- called by the cgame
int CL_SwtorFx_Register( const char *name ) {
	if ( !cg_swtorFX->integer || !name || !*name ) {
		return 0;
	}
	if ( !world ) world = new World;
	const std::string path = swfx::EffectPath( name );
	std::map<std::string, int>::iterator it = world->names.find( path );
	if ( it != world->names.end() ) return it->second;
	int &handle = world->names[path];
	Fx fx;
	fx.path = path;
	fx.graph = path.empty() ? NULL : world->lib.Spec( path );
	TellProblems();
	if ( !fx.graph ) return handle = 0;
	Precache( *fx.graph, 0 );
	if ( cl_swtorfxStrict->integer && !world->told.empty() ) {
		Com_Printf( S_COLOR_RED "SWTORFX: %s is not started in strict mode\n", path.c_str() );
		return handle = 0;
	}
	world->fx.push_back( fx );
	return handle = (int)world->fx.size();
}

static Playing *Get( int inst ) {
	if ( !world || inst <= 0 ) return NULL;
	Playing *p = world->playing[( inst - 1 ) % MAX_INSTANCES].get();
	return p && p->serial == inst ? p : NULL;
}

int CL_SwtorFx_Play( int fx, int startTime, int seed ) {
	if ( !world || fx <= 0 || fx > (int)world->fx.size() ) return 0;
	for ( int i = 0; i < MAX_INSTANCES; i++ ) {
		if ( world->playing[i] ) continue;
		Playing *p = new Playing;
		world->playing[i].reset( p );
		world->serial = ( world->serial + 1 ) & 0xFFFFF;
		p->serial = world->serial * MAX_INSTANCES + i + 1;
		p->fx = fx;
		p->time = startTime;
		p->begun = p->stopped = p->stopSent = false;
		const swfx::Graph &g = *world->fx[fx - 1].graph;
		static const char *const fields[] = { "_fxAttachBone", "_fxStartLocBone", "_fxTargetBoneName", "_fxTargetLocBone" };
		for ( size_t n = 0; n < g.nodes.size(); n++ ) {
			for ( size_t f = 0; f < ARRAY_LEN( fields ); f++ ) {
				const char *b = g.nodes[n].Value( fields[f] );
				if ( b && *b ) p->Ask( b );
			}
		}
		p->run.reset( new swfx::Instance( g, world->lib, *p, (uint32_t)seed ) );
		if ( cg_swtorFXQuality->integer <= 0 ) {
			p->run->limits.particles = 512;
		}
		return p->serial;
	}
	Tell( "too many effects at once" );
	return 0;
}

void CL_SwtorFx_Stop( int inst, qboolean now ) {
	Playing *p = Get( inst );
	if ( !p ) return;
	if ( now ) world->playing[( inst - 1 ) % MAX_INSTANCES].reset();
	else p->stopped = true;
}

qboolean CL_SwtorFx_Alive( int inst ) {
	return Get( inst ) ? qtrue : qfalse;
}

const char *CL_SwtorFx_Bone( int inst, qboolean target, int index ) {
	Playing *p = Get( inst );
	if ( !p || index < 0 || index >= (int)p->anchor[target != qfalse].bones.size() ) return NULL;
	return p->anchor[target != qfalse].bones[index].name.c_str();
}

void CL_SwtorFx_Place( int inst, qboolean target, int index, const vec3_t origin, const matrix3_t axis ) {
	Playing *p = Get( inst );
	if ( !p ) return;
	Anchor &a = p->anchor[target != qfalse];
	swfx::Frame f;
	f.pos = In( origin, 1 / UNITS );
	f.ax = In( axis[0], 1 );
	f.ay = In( axis[1], 1 );
	f.az = In( axis[2], 1 );
	if ( index < 0 ) {
		a.ground = f;
		a.known = true;
	} else if ( index < (int)a.bones.size() ) {
		a.bones[index].at = f;
		a.bones[index].known = true;
	}
}

void CL_SwtorFx_Param( int inst, const char *name, const char *value ) {
	Playing *p = Get( inst );
	if ( p && name && value ) p->params.push_back( std::make_pair( std::string( name ), std::string( value ) ) );
}

// ---------------------------------------------------------------- drawing
struct Quad {
	qhandle_t	material;
	int			order;
	float		depth;
	polyVert_t	v[4];
	bool operator<( const Quad &o ) const {
		return order != o.order ? order < o.order : material != o.material ? material < o.material : depth > o.depth;	// far ones first
	}
};
static std::vector<Quad>		quads;
static std::vector<polyVert_t>	verts;

static byte Byte( float x ) { return (byte)( x <= 0 ? 0 : x >= 1 ? 255 : x * 255 + 0.5f ); }

static void Corner( polyVert_t &v, const vec3_t at, const vec3_t right, const vec3_t up, float x, float y, float s, float t, const float *rgba, float fade ) {
	for ( int i = 0; i < 3; i++ ) v.xyz[i] = at[i] + right[i] * x + up[i] * y;
	v.st[0] = s;
	v.st[1] = t;
	for ( int i = 0; i < 3; i++ ) v.modulate[i] = Byte( rgba[i] );
	v.modulate[3] = Byte( rgba[3] * fade );
}

static bool Room( void ) {
	if ( (int)quads.size() < MAX_QUADS ) return true;
	world->dropped++;
	return false;
}

static void DrawSprite( const swfx::Sprite &s, const refdef_t *rd ) {
	const qhandle_t h = MaterialOf( s.def );
	if ( !h || !Room() ) return;
	vec3_t at, right, up, view;
	Out( s.pos, UNITS, at );
	VectorSubtract( at, rd->vieworg, view );

	if ( s.facing == swfx::FA_CAMERA ) {
		VectorScale( rd->viewaxis[1], -1, right );
		VectorCopy( rd->viewaxis[2], up );
	} else if ( s.facing == swfx::FA_FIXED || s.facing == swfx::FA_FLAT ) {
		Out( s.right, 1, right );
		Out( s.up, 1, up );
	} else {											// turns about one axis towards the camera
		Out( s.axis, 1, up );
		CrossProduct( view, up, right );
		if ( VectorNormalize( right ) < 0.001f ) return;	// seen exactly from its end
	}
	if ( s.roll != 0 ) {
		const float c = cosf( s.roll ), n = sinf( s.roll );
		vec3_t r;
		for ( int i = 0; i < 3; i++ ) r[i] = right[i] * c + up[i] * n;
		for ( int i = 0; i < 3; i++ ) up[i] = up[i] * c - right[i] * n;
		VectorCopy( r, right );
	}
	const float w = s.width * UNITS, l = -w * ( 0.5f + s.pivotU ), t = s.height * UNITS, b = -t * ( 0.5f + s.pivotV );
	const float depth = DotProduct( view, rd->viewaxis[0] );
	const bool byAlpha = s.def->src == swfx::BL_SRCALPHA, byColor = s.def->src == swfx::BL_ONE && s.def->dst != swfx::BL_ZERO;
	const bool fades = s.blend > 0 && s.cell1 != s.cell0 && cg_swtorFXQuality->integer > 0 && ( byAlpha || byColor );

	for ( int pass = 0; pass < ( fades ? 2 : 1 ) && Room(); pass++ ) {	// neighbouring cells fade into each other
		const int cell = pass ? s.cell1 : s.cell0, cx = cell % s.def->across, cy = cell / s.def->across;
		const float s0 = (float)cx / s.def->across, s1 = (float)( cx + 1 ) / s.def->across, t0 = (float)cy / s.def->down, t1 = (float)( cy + 1 ) / s.def->down;
		const float part = !fades ? 1 : pass ? s.blend : 1 - s.blend, dim = byColor ? part : 1;
		const float color[4] = { s.color[0] * dim, s.color[1] * dim, s.color[2] * dim, s.color[3] };
		Quad q;
		q.material = h;
		q.order = s.order;
		q.depth = depth;
		Corner( q.v[0], at, right, up, l, b, s0, t1, color, part );
		Corner( q.v[1], at, right, up, l, b + t, s0, t0, color, part );
		Corner( q.v[2], at, right, up, l + w, b + t, s1, t0, color, part );
		Corner( q.v[3], at, right, up, l + w, b, s1, t1, color, part );
		quads.push_back( q );
	}
}

static void DrawStrip( const swfx::Strip &s, const refdef_t *rd ) {
	const qhandle_t h = Material( s.material );
	const size_t n = s.points.size();
	if ( !h || n < 2 ) return;
	const float s0 = (float)s.cell / s.cells, s1 = (float)( s.cell + 1 ) / s.cells;
	vec3_t at, next, along, view, side;
	polyVert_t a[2], b[2];
	static const vec3_t none = { 0, 0, 0 };

	for ( size_t i = 0; i < n; i++ ) {
		const swfx::Strip::Point &p = s.points[i];
		Out( p.pos, UNITS, at );
		Out( s.points[i + 1 < n ? i + 1 : i - 1].pos, UNITS, next );
		VectorSubtract( next, at, along );
		if ( i + 1 == n ) VectorScale( along, -1, along );
		VectorSubtract( at, rd->vieworg, view );
		CrossProduct( along, view, side );
		VectorNormalize( side );
		float c[4], ramp = p.rampStart + p.rampRange;		// the ramp is baked in, so a moving start can only darken
		ramp = ramp < 0 ? 0 : ramp > 1 ? 1 : ramp;
		for ( int k = 0; k < 4; k++ ) c[k] = p.color[k] * ( k < 3 ? ramp : 1 );
		Corner( b[0], at, side, none, -p.width * UNITS * 0.5f, 0, s0, p.along, c, 1 );
		Corner( b[1], at, side, none, p.width * UNITS * 0.5f, 0, s1, p.along, c, 1 );
		if ( i && Room() ) {
			Quad q;
			q.material = h;
			q.order = 0;
			q.depth = DotProduct( view, rd->viewaxis[0] );
			q.v[0] = a[0];
			q.v[1] = b[0];
			q.v[2] = b[1];
			q.v[3] = a[1];
			quads.push_back( q );
		}
		a[0] = b[0];
		a[1] = b[1];
	}
}

static void DrawRibbon( const swfx::Ribbon &r, const refdef_t *rd ) {
	const qhandle_t h = Material( r.def->trailMaterial );
	vec3_t a, b, middle;
	static const vec3_t none = { 0, 0, 0 };
	polyVert_t last[2], now[2];
	if ( !h ) return;
	for ( size_t i = 0; i < r.points.size(); i++ ) {
		const swfx::Ribbon::Point &p = r.points[i];
		Out( p.a, UNITS, a );
		Out( p.b, UNITS, b );
		Corner( now[0], a, none, none, 0, 0, p.s, 0, p.colorA, 1 );
		Corner( now[1], b, none, none, 0, 0, p.s, 1, p.colorB, 1 );
		if ( i && Room() ) {
			Quad q;
			VectorSubtract( a, rd->vieworg, middle );
			q.material = h;
			q.order = r.order;
			q.depth = DotProduct( middle, rd->viewaxis[0] );
			q.v[0] = last[0];
			q.v[1] = now[0];
			q.v[2] = now[1];
			q.v[3] = last[1];
			quads.push_back( q );
		}
		last[0] = now[0];
		last[1] = now[1];
	}
}

static inline swfx::Vec3 operator+( const swfx::Vec3 &a, const swfx::Vec3 &b ) { return swfx::Vec3( a.x + b.x, a.y + b.y, a.z + b.z ); }
static inline swfx::Vec3 operator-( const swfx::Vec3 &a, const swfx::Vec3 &b ) { return swfx::Vec3( a.x - b.x, a.y - b.y, a.z - b.z ); }
static inline swfx::Vec3 operator*( const swfx::Vec3 &a, float k ) { return swfx::Vec3( a.x * k, a.y * k, a.z * k ); }
static inline float Dot( const swfx::Vec3 &a, const swfx::Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }

static std::vector<swfx::Vec3>	points;
static std::vector<float>		slopes, facing, shades;		// for each vertex of a surface; shades: the map's light, three each
static std::vector<polyVert_t>	triangles;

// The game's shader does this for each pixel; here it is done at the vertices, so that every renderer can show it.
static void DrawMesh( const swfx::Mesh &m, const refdef_t *rd ) {
	const Shape &shape = ShapeOf( m.model );
	if ( shape.model.surfaces.empty() || m.color[3] <= 0 ) return;
	const swfx::Vec3 eye = In( rd->vieworg, 1 / UNITS );
	const double seconds = rd->time * 0.001;
	vec3_t	ambient = { 255, 255, 255 }, directed = { 0, 0, 0 }, lightDir = { 0, 0, 1 };
	bool	lit = false;

	for ( size_t i = 0; i < shape.model.surfaces.size(); i++ ) {
		const swfx::Model::Surface &s = shape.model.surfaces[i];
		const size_t n = s.pos.size() / 3;
		if ( s.lit && !lit ) {
			vec3_t at;
			Out( m.at.pos, UNITS, at );
			re->LightForPoint( at, ambient, directed, lightDir );
			lit = true;
		}
		const swfx::Vec3 sun = In( lightDir, 1 );
		points.resize( n );
		facing.resize( n );
		slopes.resize( n );
		if ( s.lit ) shades.resize( n * 3 );
		for ( size_t v = 0; v < n; v++ ) {
			const float *p = &s.pos[v * 3], *q = &s.normal[v * 3];
			points[v] = m.at.pos + m.at.ax * ( p[0] * m.scale[0] ) + m.at.ay * ( p[1] * m.scale[1] ) + m.at.az * ( p[2] * m.scale[2] );
			swfx::Vec3	normal = m.at.ax * q[0] + m.at.ay * q[1] + m.at.az * q[2], view = eye - points[v];
			const float	far2 = Dot( view, view ), size = Dot( normal, normal );
			facing[v] = far2 > 0 && size > 0 ? Dot( normal, view ) / sqrtf( far2 * size ) : 1;
			slopes[v] = s.Slope( facing[v] );
			if ( !s.lit ) continue;
			const float shine = size > 0 ? Q_max( 0.0f, Dot( normal, sun ) / sqrtf( size ) ) : 0;
			for ( int k = 0; k < 3; k++ ) shades[v * 3 + k] = Q_min( 1.0f, ( ambient[k] + directed[k] * shine ) / 255 );
		}
		for ( size_t k = 0; k < s.layers.size(); k++ ) {
			const swfx::Model::Layer &l = s.layers[k];
			if ( !shape.shaders[i][k] ) continue;
			const swfx::Model::Motion move( l, seconds );
			std::vector<swfx::Model::Motion> others;
			for ( size_t q = 0; q < l.masks.size(); q++ ) others.push_back( swfx::Model::Motion( s.layers[l.masks[q].layer], seconds ) );
			verts.resize( n );
			for ( size_t v = 0; v < n; v++ ) {
				polyVert_t &o = verts[v];
				Out( points[v], UNITS, o.xyz );
				move.Of( &s.uv[l.uv][v * 2], o.st );
				float c[4], uv[2], g[4];
				for ( int a = 0; a < 4; a++ ) c[a] = ( l.hue[0][a] + ( l.hue[1][a] - l.hue[0][a] ) * slopes[v] ) * m.color[a];
				if ( s.lit ) for ( int a = 0; a < 3; a++ ) c[a] *= shades[v * 3 + a];
				for ( size_t q = 0; q < l.masks.size(); q++ ) {
					const swfx::Model::Layer &other = s.layers[l.masks[q].layer];
					const int how = l.masks[q].how;
					others[q].Of( &s.uv[other.uv][v * 2], uv );
					other.At( uv[0], uv[1], g );
					for ( int a = 0; a < 3; a++ ) {
						if ( how & swfx::Model::M_HIDE ) c[a] *= 1 - g[3];
						if ( how & swfx::Model::M_SHOW ) c[a] *= g[3];
						if ( how & swfx::Model::M_TINT ) c[a] *= g[a];
					}
					if ( how & swfx::Model::M_ALPHA ) c[3] *= g[3];
				}
				for ( int a = 0; a < 3; a++ ) o.modulate[a] = Byte( s.light ? c[a] * c[3] : c[a] );
				o.modulate[3] = Byte( c[3] );
			}
			triangles.clear();
			for ( size_t t = 0; t + 2 < s.tris.size(); t += 3 ) {
				const unsigned short *a = &s.tris[t];
				if ( !s.two && facing[a[0]] < 0 && facing[a[1]] < 0 && facing[a[2]] < 0 ) continue;		// seen from behind
				if ( world->triangles >= MAX_QUADS ) {
					world->dropped++;
					break;
				}
				world->triangles++;
				for ( int c = 0; c < 3; c++ ) triangles.push_back( verts[a[c]] );
			}
			if ( !triangles.empty() ) re->AddPolyToScene( shape.shaders[i][k], 3, &triangles[0], (int)( triangles.size() / 3 ) );
		}
	}
}

// Loops have to be named in every frame; other sounds are started once, moved along, and cut when their part stops if the event says so.
static void Hear( Playing &p ) {
	static const vec3_t still = { 0, 0, 0 };
	world->noises.clear();
	p.run->Sounds( world->noises );
	for ( size_t i = 0; i < p.voices.size(); i++ ) p.voices[i].seen = false;

	for ( size_t i = 0; i < world->noises.size(); i++ ) {
		const swfx::Noise &n = world->noises[i];
		const Event &e = SoundEvent( n.events );
		if ( e.files.empty() ) continue;
		const Event::File &f = e.files[n.id % e.files.size()];
		vec3_t at;
		Out( n.pos, UNITS, at );
		if ( n.fresh ) {
			if ( !e.loop && ( n.age < 0.5f ) ) S_StartSound( at, ENTITYNUM_WORLD, CHAN_AUTO, f.sfx );
			if ( n.on && ( e.loop || ( n.age < 0.5f && strchr( n.events, ',' ) ) ) ) {
				Voice v;
				v.id = n.id;
				v.sfx = f.sfx;
				v.loop = e.loop;
				v.end = e.loop ? e.limit : f.seconds;
				VectorCopy( at, v.at );
				p.voices.push_back( v );
			}
		}
		for ( size_t k = 0; k < p.voices.size(); k++ ) {
			Voice &v = p.voices[k];
			if ( v.id != n.id ) continue;
			v.seen = n.on && ( v.end <= 0 || n.age < v.end );
			if ( v.loop && v.seen ) S_AddLoopingSound( ENTITYNUM_WORLD, at, still, v.sfx );
			else if ( !v.loop && v.seen ) S_MoveSound( v.sfx, v.at, at );
			if ( v.seen ) VectorCopy( at, v.at );
		}
	}
	for ( size_t i = 0; i < p.voices.size(); ) {
		if ( p.voices[i].seen ) {
			i++;
			continue;
		}
		if ( !p.voices[i].loop ) S_MoveSound( p.voices[i].sfx, p.voices[i].at, NULL );
		p.voices.erase( p.voices.begin() + i );
	}
}

// Called for every view that shows effects. The time only moves on for the first of a frame.
void CL_SwtorFx_Render( void ) {
	const refdef_t *rd = theFxHelper.refdef;
	if ( !world || !rd ) return;
	const int now = theFxHelper.GetTime();
	world->list.Clear();
	world->particles = 0;

	for ( int i = 0; i < MAX_INSTANCES; i++ ) {
		Playing *p = world->playing[i].get();
		if ( !p ) continue;
		if ( !cg_swtorFX->integer || now < p->time - 1000 ) {	// switched off, or the clock went back: a restart
			world->playing[i].reset();
			continue;
		}
		if ( !p->anchor[0].known ) continue;
		if ( now - p->time > CATCH_UP ) p->time = now - CATCH_UP;
		if ( !p->begun ) {
			for ( size_t k = 0; k < p->params.size(); k++ ) p->run->Run().SetParam( p->params[k].first, p->params[k].second );
			p->run->Start();
			p->begun = true;
		}
		while ( p->time < now ) {
			const int dt = now - p->time < STEP ? now - p->time : STEP;
			p->run->Advance( (swfx::ticks_t)dt * ( swfx::TICKS_PER_SECOND / 1000 ) );
			p->time += dt;
		}
		if ( p->stopped && !p->stopSent ) {
			p->run->Stop();
			p->stopSent = true;
		}
		if ( p->run->Done() ) {
			world->playing[i].reset();
			continue;
		}
		world->particles += p->run->Particles();
		if ( world->heard != cls.framecount ) Hear( *p );
		p->run->Draw( world->list );
	}
	world->heard = cls.framecount;
	TellProblems();

	const swfx::DrawList &d = world->list;
	quads.clear();
	world->triangles = 0;
	for ( size_t i = 0; i < d.meshes.size(); i++ ) DrawMesh( d.meshes[i], rd );
	for ( size_t i = 0; i < d.sprites.size(); i++ ) DrawSprite( d.sprites[i], rd );
	for ( size_t i = 0; i < d.strips.size(); i++ ) DrawStrip( d.strips[i], rd );
	for ( size_t i = 0; i < d.ribbons.size(); i++ ) DrawRibbon( d.ribbons[i], rd );
	std::sort( quads.begin(), quads.end() );
	for ( size_t i = 0, e; i < quads.size(); i = e ) {
		verts.clear();
		for ( e = i; e < quads.size() && quads[e].material == quads[i].material && quads[e].order == quads[i].order; e++ ) {
			verts.insert( verts.end(), quads[e].v, quads[e].v + 4 );
		}
		re->AddPolyToScene( quads[i].material, 4, &verts[0], (int)( e - i ) );
	}
	for ( size_t i = 0; i < d.lamps.size() && i < 8; i++ ) {
		vec3_t at;
		const float *c = d.lamps[i].color, top = Q_max( 1.0f, Q_max( c[0], Q_max( c[1], c[2] ) ) );
		Out( d.lamps[i].pos, UNITS, at );
		re->AddLightToScene( at, d.lamps[i].range * UNITS, c[0] / top, c[1] / top, c[2] / top );
	}
	world->quads = (int)quads.size();
	if ( world->quads > world->most ) world->most = world->quads;
}

// ---------------------------------------------------------------- commands
static void List_f( void ) {
	const char	*want = Cmd_Argc() > 1 ? Cmd_Argv( 1 ) : "";
	std::string	text;
	GameFiles	files;
	int			n = 0, shown = 0;
	char		**list = FS_ListFiles( "swtorfx", ".index", &n );
	for ( int i = 0; i < n; i++ ) {						// every package has its own list
		if ( !files.Load( std::string( "swtorfx/" ) + list[i], text ) ) continue;
		for ( size_t a = 0; a < text.size(); ) {
			size_t e = text.find( '\n', a );
			if ( e == std::string::npos ) e = text.size();
			const std::string line = text.substr( a, e - a );
			a = e + 1;
			if ( line.size() > 17 && Q_stristr( line.c_str() + 17, want ) ) {
				Com_Printf( "%s\n", line.c_str() );
				if ( ++shown == 200 ) { Com_Printf( "...\n" ); a = text.size(); i = n; }
			}
		}
	}
	FS_FreeFileList( list );
	Com_Printf( "%d effects\n", shown );
}

static void Info_f( void ) {
	if ( Cmd_Argc() < 2 ) {
		if ( !world ) { Com_Printf( "No SWTOR effect has been used on this map.\n" ); return; }
		int active = 0;
		for ( int i = 0; i < MAX_INSTANCES; i++ ) {
			const Playing *p = world->playing[i].get();
			if ( !p ) continue;
			active++;
			Com_Printf( "%d: %s, %d particles%s\n", p->serial, world->fx[p->fx - 1].path.c_str(), p->run->Particles(), p->stopped ? ", stopping" : "" );
		}
		Com_Printf( "%d effects playing, %d particles, %d quads (most %d), %d triangles of models, %d left out; %d effects and %d particle files loaded, %d materials\n", active, world->particles,
			world->quads, world->most, world->triangles, world->dropped, (int)world->fx.size(), (int)world->lib.Particles().size(), (int)world->materials.size() );
		return;
	}
	if ( !world ) world = new World;
	const swfx::Graph *g = world->lib.Spec( Cmd_Argv( 1 ) );
	TellProblems();
	if ( !g ) return;
	Com_Printf( "%s\n", g->path.c_str() );
	for ( size_t i = 0; i < g->nodes.size(); i++ ) {
		const char *res = g->nodes[i].Value( "_fxResourceName" );
		Com_Printf( "  %s %s %s\n", swfx::KindName( g->nodes[i].kind ), g->nodes[i].name.c_str(), res ? res : "" );
	}
}

static void Reload_f( void ) {
	delete world;
	world = NULL;
	Com_Printf( "SWTOR effects are read again when they are next used; a new map or cg_restart asks for them again.\n" );
}

void CL_SwtorFx_Init( void ) {
	cg_swtorFX = Cvar_Get( "cg_swtorFX", "1", CVAR_ARCHIVE, "Native SWTOR effects" );
	cg_swtorFXQuality = Cvar_Get( "cg_swtorFXQuality", "2", CVAR_ARCHIVE, "0 = fewer particles, 1 = normal, 2 = full" );
	cl_swtorfxStrict = Cvar_Get( "cl_swtorfxStrict", "0", CVAR_TEMP, "Refuse SWTOR effects with missing or unsupported parts" );
	cl_swtorfxSource = Cvar_Get( "cl_swtorfxSource", "0", CVAR_TEMP, "Use .fxspec files where there is a compiled one too" );
	Cmd_AddCommand( "swtorfx_list", List_f, "Lists the installed SWTOR effects: swtorfx_list [part of the name]" );
	Cmd_AddCommand( "swtorfx_info", Info_f, "Shows what plays, or the parts of one effect: swtorfx_info [effect]" );
	Cmd_AddCommand( "swtorfx_reload", Reload_f, "Forgets all loaded SWTOR effects" );
}

void CL_SwtorFx_Shutdown( void ) {						// with the cgame: its handles and the renderer's end then
	delete world;
	world = NULL;
}
