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
#include "ghoul2/G2.h"
#include "qcommon/cm_public.h"
#include "qcommon/MiniHeap.h"
#include "rd-common/mdx_format.h"

#include <chrono>
#include <algorithm>
#include <map>
#include <memory>
#include <set>

static const float	UNITS = 310.0f;					// JA units in one SWTOR unit
static const int	MAX_INSTANCES = 256;				// as SWFX_MAX_ACTIVE of the cgame
static const int	MAX_POLYS = 14000;				// quads and triangles for one view; the renderers keep 32000 for all views of a frame,
static const int	MAX_FRAME = 28000;				// and other effects want some of them
static const int	CATCH_UP = 10000;				// ms: an effect that began longer ago than this starts here
static const int	STEP = 100;						// ms at most in one step
static const size_t	MAX_FILE = 1 << 20, MAX_MODEL = 8 << 20;

static cvar_t	*cg_swtorFX, *cg_swtorFXQuality, *cl_swtorfxStrict, *cl_swtorfxSource, *cl_swtorfxReadAhead;

// What each step of cg_swtorFXQuality gives. Projectors, arcs, models, sounds and emitters with few particles are the cues that an attack is read by:
// they only end with the room for polygons.
struct Quality {
	int		particles;									// of one effect, at which sprites are no longer born
	float	share;										// of the births of sprites that are kept
	int		quads;										// in a view, at which other sprites and ribbons end
	float	reach;										// JA units, for these too and for lamps; 0 = without an end
	int		lamps;
	bool	ribbons, fade;								// fade: from one cell of a flipbook to the next
	int		body;										// triangles of a figure that a projector shines on
	int		layers;										// how often light may be laid on when it is brighter than one can be
	bool	soft, warp;									// where the renderer can do it (what dissolves does so at each of them)
};
static const Quality qualities[] = {
	{ 512, 0.5f, 3000, 3000, 0, false, false, 1500, 1, false, false },
	{ 1500, 0.75f, 6000, 5000, 4, true, true, 3000, 2, false, false },
	{ 4096, 1, 12000, 0, 8, true, true, 6000, 4, false, false },
	{ 4096, 1, 12000, 0, 8, true, true, 6000, 4, true, true },
	{ 4096, 1, MAX_POLYS, 0, 12, true, true, 6000, 4, true, true }
};
static const Quality &Level( void ) { return qualities[Com_Clampi( 0, (int)ARRAY_LEN( qualities ) - 1, cg_swtorFXQuality->integer )]; }

// SWTOR has y up and characters that look along z; x, y, z there are x, z, -y here.
static swfx::Vec3 In( const vec3_t v, float k ) { return swfx::Vec3( v[0] * k, v[2] * k, -v[1] * k ); }
static void Out( const swfx::Vec3 &v, float k, vec3_t o ) { VectorSet( o, v.x * k, -v.z * k, v.y * k ); }

// ---------------------------------------------------------------- files
class GameFiles : public swfx::Files {
	typedef std::chrono::steady_clock Timer;
	static constexpr int sampleCount = 64;
	int samples = 0;
	Timer::duration elapsed = Timer::duration::zero();
public:
	bool Load( const std::string &name, std::string &out, size_t most = MAX_FILE ) {
		const bool sample = samples < sampleCount && cls.state == CA_LOADING &&
			cl_swtorfxReadAhead->integer && !name.compare( 0, 8, "swtorfx/" );
		const auto start = sample ? Timer::now() : Timer::time_point();
		void *buf = NULL;
		const long len = FS_ReadFile( name.c_str(), &buf );
		if ( !buf ) return false;
		const bool ok = len > 0 && (size_t)len <= most;
		if ( ok ) out.assign( (const char *)buf, len );
		FS_FreeFile( buf );
		// Avoid scanning a warm archive or a small effect set. Try at most
		// once per world, never during a cast or a live rules change.
		if ( sample && ok ) {
			elapsed += Timer::now() - start;
			if ( ++samples == sampleCount && elapsed >= std::chrono::milliseconds( 8 ) ) {
				const auto before = Timer::now();
				const int bytes = FS_ReadAheadPak( name.c_str(), "swtorfx/" );
				if ( bytes ) {
					const double ms = std::chrono::duration<double, std::milli>( Timer::now() - before ).count();
					Com_DPrintf( "SWTORFX: read ahead %d KiB in %.1f ms\n", bytes / 1024, ms );
				}
			}
		}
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

struct Figure;
struct Playing : public swfx::Host {
	~Playing() { for ( size_t i = 0; i < voices.size(); i++ ) if ( !voices[i].loop ) S_MoveSound( voices[i].sfx, voices[i].at, NULL ); }
	std::vector<Voice>	voices;
	int					fx, serial, time;			// time: the moment it has reached, in ms
	uint32_t			seed;
	bool				begun, stopped, stopSent, quiet;
	Anchor				anchor[2];
	size_t				meshBegin = 0, meshEnd = 0;		// this effect appends one contiguous range per view
	int					figureTime[2] = { -1, -1 };	// last placement of this anchor, independent of other effects
	Figure				*figure[2];							// valid when its time is that of the frame
	bool				bodies[2];							// in the last frame it shone on the caster's or the target's body
	Playing() : fx( 0 ), serial( 0 ), time( 0 ), seed( 0 ), begun( false ), stopped( false ), stopSent( false ), quiet( false ) { figure[0] = figure[1] = NULL; bodies[0] = bodies[1] = false; }
	std::unique_ptr<swfx::Graph> own;					// with the values that it was given, when it has any for its fields
	std::unique_ptr<swfx::Instance> run;				// (refers to it, so it stands behind it)
	swfx::Pairs			params;

	bool Place( bool target, const char *names, swfx::Frame &out ) {
		Anchor &a = anchor[target];
		if ( !a.known ) return false;
		for ( const char *s = names; *s; ) {						// "RightHand,vfx_hand_right": the first that there is
			const char *e = strchr( s, ',' );
			std::string one( s, e ? e - s : strlen( s ) );
			while ( !one.empty() && isspace( (byte)one[0] ) ) one.erase( 0, 1 );
			while ( !one.empty() && isspace( (byte)one[one.size() - 1] ) ) one.erase( one.size() - 1 );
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
	std::vector<std::vector<qhandle_t> > shaders, light;	// of each layer of each surface, and for particles that add themselves
	bool				adds;							// one of these uses it
};

struct Cutting {											// the pieces of the map inside a projector's box
	swfx::Frame			at;
	swfx::Vec3			reach;
	bool				two;
	int					used;								// the client frame that needed it last
	std::vector<swfx::Spot> spots;
	std::vector<int>	counts;
};

/*
A figure's body, for effects that shine on it. The renderer has no call that hands out a posed body, but the one that looks for hits poses it
into memory of the caller: so it is asked for a hit far outside with a heap that remembers what was written where. Which surface is which is
found again by its texture coordinates, which are written along; the triangles come from the model's file.
*/
struct Body {
	struct Surface { int verts, first; float st[4]; };		// first: of its vertices among all
	int					lod;
	std::vector<Surface> surfaces;							// in the order in which they are posed
	std::vector<int>	tris, owner, weld;					// three vertices each; the surface of a triangle; vertices in one place share a number
	int					places;
	std::vector<swfx::Spot> rest;							// of every vertex: where it is in the pose of the file, in SWTOR's axes but the file's size
	Body() : lod( 0 ), places( 0 ) {}
};

class PoseHeap : public IHeapAllocator {					// its blocks stay where they are: the figure keeps pointers to them
public:
	struct Piece { const float *data; int size; };
	std::vector<Piece>	pieces;
	size_t bytes = 0, empty = 0;
	PoseHeap() : next( 0 ) {}
	void ResetHeap() { pieces.clear(); next = bytes = empty = 0; }
	char *MiniHeapAlloc( int size ) {
		// A valid GLM may have an empty surface at a coarser LOD.
		// G2 treats NULL as exhaustion even with no vertices to write.
		if ( size < 0 ) return NULL;
		if ( !size ) { ++empty; return (char *)&sentinel; }
		bytes += size;
		if ( next == blocks.size() ) blocks.push_back( std::vector<size_t>() );
		std::vector<size_t> &b = blocks[next++];
		if ( b.size() * sizeof( size_t ) < (size_t)size ) std::vector<size_t>( size / sizeof( size_t ) + 1 ).swap( b );
		Piece p = { (const float *)&b[0], size };
		pieces.push_back( p );
		return (char *)&b[0];
	}
private:
	std::vector< std::vector<size_t> > blocks;
	size_t sentinel = 0;
	size_t				next;
};

struct Figure {
	PoseHeap			heap;
	int					time, lod;							// when it stood like this
	std::vector<swfx::Spot> spots;
	std::vector<int>	tris;
	Figure() : time( -1 ), lod( 0 ) {}
};

// Keep the original submission order: body and ground projections, then
// rigid meshes, then their own projections. Only visible mesh faces with
// a valid shader need a reservation. Scratch never exceeds the view budget.
struct MeshBatch {
	qhandle_t shader;
	int first, count;
};

struct World {
	GameFiles			files;
	swfx::Library		lib;
	std::vector<Fx>		fx;									// handle - 1
	std::map<std::string, int> names;
	std::unique_ptr<Playing> playing[MAX_INSTANCES];
	std::map<std::string, qhandle_t> materials;
	std::vector<qhandle_t> ofPrt;							// by Prt::id; -1 = not asked yet
	std::map<std::string, std::unique_ptr<swfx::Small> > smalls;	// by the name of the picture; NULL when there is none
	std::map<std::string, Body> bodies;						// by the most triangles that were allowed and the file of the model
	std::map<const void *, std::unique_ptr<Figure> > figures;	// by their ghoul2
	std::map<int, Cutting> cuts;							// by Shine::id
	std::map<uint64_t, Shape> shapes;						// by the key of the model
	std::map<std::string, Event> events;					// by "Play_x"
	std::vector<swfx::Noise> noises;
	int					heard;								// the client frame in which the sounds were last looked after
	std::set<std::string> told;
	unsigned missingSpecs = 0;
	size_t				problems;							// of the library, already told
	int					serial;
	swfx::DrawList		list;
	std::vector<Playing *> owners;						// of its shines
	std::vector<polyVert_t> meshTriangles;
	std::vector<MeshBatch> meshBatches;
	size_t meshEstimate = 0;
	uint64_t releasedSlots = 0, usedSlots = 0;
	unsigned views = 0, limitedViews = 0, recoveredViews = 0;
	int					quads, triangles, lamps, particles;		// of the last view
	int					ground;									// pieces of the map under its projections
	int					full, away;								// left out of it: no room for them, too far away
	int					most;									// quads and triangles in any view
	int					room, frame, spent;						// what this view may still have; the frame, and what its views have had
	const Quality		*level;									// for which the materials were chosen
	size_t poses = 0, emptySurfaces = 0, peakBytes = 0, peakBlocks = 0;
	std::string peakModel, peakEffect;
	unsigned created = 0, retired = 0, skippedLayers = 0;
	unsigned peakActive = 0;
	int peakParticles = 0, poseFrame = -1;
	size_t peakMeshes = 0, peakFigures = 0, frameBytes = 0, frameBlocks = 0, framePoses = 0;
	size_t maxFrameBytes = 0, maxFrameBlocks = 0, maxFramePoses = 0;
	World() : lib( files ), heard( -1 ), problems( 0 ), serial( 0 ), quads( 0 ), triangles( 0 ), lamps( 0 ), particles( 0 ), ground( 0 ), full( 0 ), away( 0 ), most( 0 ), room( MAX_POLYS ),
		frame( -1 ), spent( 0 ), level( NULL ) {}
};
static World	*world;

// What the effects cost the processor since swtorfx_info was asked last: drawing them, and posing the bodies that light is thrown on.
struct Clock {
	double	&sum;
	std::chrono::steady_clock::time_point since;
	Clock( double &to ) : sum( to ), since( std::chrono::steady_clock::now() ) {}
	~Clock() { sum += std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - since ).count(); }
};
static double	costDraw, costPose;
static int		costFrame;
static bool S_Started( void ) { return Cvar_VariableIntegerValue( "s_initsound" ) != 0; }

static bool MissingSpec( const std::string &what ) {
	return what.size() >= 15 && !what.compare( 0, 8, "missing " ) && !what.compare( what.size() - 7, 7, ".fxspec" );
}

static void Tell( const std::string &what ) {
	if ( world->told.insert( what ).second ) {
		// An optional pack may be absent. Keep the complete list for diagnosis and strict mode.
		if ( MissingSpec( what ) && ++world->missingSpecs > 3 && !cl_swtorfxStrict->integer && !com_developer->integer ) {
			if ( world->missingSpecs == 4 )
				Com_Printf( S_COLOR_YELLOW "SWTORFX: More effect files are missing. Check the effect pack or run swtorfx_info --missing for the list.\n" );
			return;
		}
		Com_Printf( cl_swtorfxStrict->integer ? S_COLOR_RED "SWTORFX: %s\n" : S_COLOR_YELLOW "SWTORFX: %s\n", what.c_str() );
	}
}

static void ListMissingSpecs( void ) {
	if ( world ) {
		for ( const std::string &problem : world->told ) {
			if ( MissingSpec( problem ) ) Com_Printf( "SWTORFX: %s\n", problem.c_str() );
		}
	}
	Com_Printf( "SWTORFX: %u missing FXSpec files on this map.\n", world ? world->missingSpecs : 0u );
}

static void TellProblems( void ) {
	for ( ; world->problems < world->lib.problems.size(); world->problems++ ) Tell( world->lib.problems[world->problems] );
}

// kind: m for what stands in the air, d for what lies on a surface
static qhandle_t Material( const std::string &key, char kind = 'm', bool extra = false ) {
	static std::string name;										// asked for many times in a frame: keeps its memory
	name = "swtorfx/";
	name += kind;
	name += '/';
	name += key;
	std::map<std::string, qhandle_t>::iterator it = world->materials.find( name );
	if ( it != world->materials.end() ) return it->second;
	const qhandle_t h = re->RegisterShader( name.c_str() );
	if ( !h && !extra ) Tell( "no material " + name );
	return world->materials[name] = h;
}

enum { CAN_SOFT = 1, CAN_WARP = 2, CAN_ERODE = 4 };							// r_nicFxCaps: the renderer sets it when it starts

// The material with a word that only some renderers know, or the plain one: packages of before have no other.
static qhandle_t Better( bool wanted, int can, const std::string &better, const std::string &plain ) {
	const qhandle_t h = wanted && ( Cvar_VariableIntegerValue( "r_nicFxCaps" ) & can ) ? Material( better, 'm', true ) : 0;
	return h ? h : Material( plain );
}

static void ChooseShaders( Shape &s ) {
	s.shaders.assign( s.model.surfaces.size(), std::vector<qhandle_t>() );
	s.light = s.shaders;
	for ( size_t i = 0; i < s.shaders.size(); i++ ) {
		const std::vector<swfx::Model::Layer> &l = s.model.surfaces[i].layers;
		for ( size_t k = 0; k < l.size(); k++ ) {
			s.shaders[i].push_back( l[k].material.empty() ? 0 : Better( l[k].warped && Level().warp, CAN_WARP, l[k].material + "_w", l[k].material ) );
			s.light[i].push_back( l[k].solid && s.adds ? Material( l[k].material + "_a" ) : 0 );
		}
	}
}

// Another quality has other materials.
static void Adapt( void ) {
	if ( world->level == &Level() ) return;
	world->level = &Level();
	world->ofPrt.clear();
	for ( std::map<uint64_t, Shape>::iterator it = world->shapes.begin(); it != world->shapes.end(); ++it ) ChooseShaders( it->second );
}

static const swfx::Small *SmallOf( const std::string &image ) {
	std::map<std::string, std::unique_ptr<swfx::Small> >::iterator it = world->smalls.find( image );
	if ( it != world->smalls.end() ) return it->second.get();
	std::unique_ptr<swfx::Small> &s = world->smalls[image];
	std::string data;
	s.reset( new swfx::Small );
	if ( !world->files.Load( "swtorfx/g/" + image + ".grid", data ) || !s->Read( data ) ) {
		Tell( "no small picture swtorfx/g/" + image );
		s.reset();
	}
	return s.get();
}

static qhandle_t MaterialOf( const swfx::Prt *p ) {
	if ( p->id >= (int)world->ofPrt.size() ) world->ofPrt.resize( p->id + 64, -1 );
	qhandle_t &h = world->ofPrt[p->id];
	if ( h < 0 && !p->erodeMaterial.empty() ) h = Better( true, CAN_ERODE, p->erodeMaterial, p->material );
	if ( h < 0 ) h = p->material.empty() ? 0 : Better( Level().soft && !p->softMaterial.empty(), CAN_SOFT, p->softMaterial, p->material );
	return h;
}

static const Shape &ShapeOf( const char *name, bool adds = false ) {
	const uint64_t key = swfx::PathKey( name );
	std::map<uint64_t, Shape>::iterator it = world->shapes.find( key );
	if ( it != world->shapes.end() ) {
		if ( adds && !it->second.adds ) {
			it->second.adds = true;
			ChooseShaders( it->second );
		}
		return it->second;
	}
	Shape		&s = world->shapes[key];
	s.adds = adds;
	std::string	data, error;
	if ( !world->files.Load( "swtorfx/" + swfx::KeyText( key ) + ".swmdl", data, MAX_MODEL ) ) Tell( std::string( "no model " ) + name );
	else if ( !swfx::Model::Read( data, s.model, error ) ) Tell( std::string( name ) + ": " + error );
	ChooseShaders( s );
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
			for ( int level = 0; p && level < 6; level++ ) {			// (the longest chain of the archive)
				MaterialOf( p );
				if ( p->trails ) Material( p->trailMaterial );
				if ( p->type == swfx::PT_MODEL && !p->model.empty() ) ShapeOf( p->model.c_str(), p->adds );
				if ( p->type == swfx::PT_EFFECT && depth < 4 ) {
					const swfx::Graph *inner = world->lib.Spec( p->effect );
					if ( inner ) Precache( *inner, depth + 1 );
				}
				p = p->childEmitter || ( p->type == swfx::PT_EMITTER && !p->emit.empty() ) ? world->lib.Particle( p->emit ) : NULL;
			}
		} else if ( n.kind == swfx::K_ZAP ) {
			Material( swfx::ZapMaterial( n ) );
		} else if ( n.kind == swfx::K_SOUND3D || n.kind == swfx::K_SOUND ) {
			if ( res && *res ) SoundEvent( res );
		} else if ( n.kind == swfx::K_MODEL ) {
			if ( res && *res ) ShapeOf( swfx::CanonicalPath( res ).c_str() );
		} else if ( n.kind == swfx::K_PROJECTOR ) {
			std::string texture[2], hue[2];
			const char *type = n.Value( "_fxProjectionType" );
			swfx::ProjectorLayers( n, texture, hue );
			for ( int k = 0; k < 2; k++ ) {
				if ( texture[k].empty() ) continue;
				Material( swfx::MaterialKey( texture[k], hue[k], swfx::BL_SRCALPHA, type && !strcmp( type, "ALPHABLEND" ) ? swfx::BL_INVSRCALPHA : swfx::BL_ONE, false, true ), 'd' );
				if ( !texture[!k].empty() ) SmallOf( swfx::ImageKey( texture[k], hue[k] ) );
			}
		} else if ( n.kind == swfx::K_FOLLOWER ) {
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
	Adapt();
	if ( !strncmp( name, "event:", 6 ) ) {					// a sound event that is played later: only its files are read. No handle
		SoundEvent( name + 6 );
		return 0;
	}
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

static const char *const boneFields[] = { "_fxAttachBone", "_fxStartLocBone", "_fxTargetBoneName", "_fxTargetLocBone" };

static void NewRun( Playing &p, const swfx::Graph &g ) {
	p.run.reset( new swfx::Instance( g, world->lib, p, p.seed ) );
	p.run->limits.particles = Level().particles;
	p.run->limits.share = Level().share;
}

int CL_SwtorFx_Play( int fx, int startTime, int seed ) {
	if ( !world || fx <= 0 || fx > (int)world->fx.size() ) return 0;
	for ( int i = 0; i < MAX_INSTANCES; i++ ) {
		if ( world->playing[i] ) continue;
		Playing *p = new Playing;
		world->playing[i].reset( p );
		world->serial = ( world->serial + 1 ) & 0xFFFFF;
		p->serial = world->serial * MAX_INSTANCES + i + 1;
		++world->created;
		world->peakActive = Q_max( world->peakActive, world->created - world->retired );
		p->fx = fx;
		p->time = startTime;
		p->seed = (uint32_t)seed;
		const swfx::Graph &g = *world->fx[fx - 1].graph;
		for ( size_t n = 0; n < g.nodes.size(); n++ ) {
			for ( size_t f = 0; f < ARRAY_LEN( boneFields ); f++ ) {
				const char *b = g.nodes[n].Value( boneFields[f] );
				if ( b && *b ) p->Ask( b );
			}
		}
		NewRun( *p, g );
		return p->serial;
	}
	Tell( "too many effects at once" );
	return 0;
}

void CL_SwtorFx_Stop( int inst, qboolean now ) {
	Playing *p = Get( inst );
	if ( !p ) return;
	if ( now || !p->anchor[0].known ) { // an unplaced effect cannot advance to process a soft stop
		world->playing[( inst - 1 ) % MAX_INSTANCES].reset();
		++world->retired;
	}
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
	if ( !p || p->begun || !name || !value ) return;
	if ( !strcmp( name, "@quiet" ) ) {						// our own: it plays without its sounds
		p->quiet = true;
		return;
	}
	p->params.push_back( std::make_pair( std::string( name ), std::string( value ) ) );
	if ( name[0] != '@' ) return;
	const swfx::Graph &g = *world->fx[p->fx - 1].graph;		// bones have to be asked for now, so that they are known in the first frame
	for ( size_t i = 0; i < g.nodes.size(); i++ ) {
		const swfx::Node &n = g.nodes[i];
		for ( size_t k = 0; k < n.params.size() && !n.paramsOff; k++ ) {
			if ( n.params[k].first != name ) continue;
			for ( size_t f = 0; f < ARRAY_LEN( boneFields ); f++ ) if ( n.params[k].second == boneFields[f] ) p->Ask( value );
		}
	}
}

// The first moment, once all of its values are there.
static void Begin( Playing &p ) {
	std::unique_ptr<swfx::Graph> own( new swfx::Graph );
	if ( swfx::ApplyParams( *world->fx[p.fx - 1].graph, p.params, *own ) ) {
		p.own.swap( own );
		NewRun( p, *p.own );
	}
	for ( size_t i = 0; i < p.params.size(); i++ ) p.run->Run().SetParam( p.params[i].first, p.params[i].second );
	p.run->Start();
	p.begun = true;
}

static inline swfx::Vec3 operator+( const swfx::Vec3 &a, const swfx::Vec3 &b ) { return swfx::Vec3( a.x + b.x, a.y + b.y, a.z + b.z ); }
static inline swfx::Vec3 operator-( const swfx::Vec3 &a, const swfx::Vec3 &b ) { return swfx::Vec3( a.x - b.x, a.y - b.y, a.z - b.z ); }
static inline swfx::Vec3 operator*( const swfx::Vec3 &a, float k ) { return swfx::Vec3( a.x * k, a.y * k, a.z * k ); }
static inline float Dot( const swfx::Vec3 &a, const swfx::Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }

static const Body &BodyOf( const char *name ) {
	const std::string	key = va( "%d %s", Level().body, name );
	std::map<std::string, Body>::iterator it = world->bodies.find( key );
	if ( it != world->bodies.end() ) return it->second;
	Body				&b = world->bodies[key];
	std::string			data;
	if ( !world->files.Load( name, data, 64 << 20 ) || data.size() < sizeof( mdxmHeader_t ) ) {
		Tell( std::string( "cannot read the body of " ) + name );
		return b;
	}
	const char			*base = data.data();
	const size_t		len = data.size();
	const mdxmHeader_t	*h = (const mdxmHeader_t *)base;
	const int			*names = (const int *)( base + sizeof( mdxmHeader_t ) );
	size_t				lodAt = h->ofsLODs;
	std::vector<const mdxmSurface_t *> all;

	if ( h->numSurfaces < 1 || h->numSurfaces > 1024 || h->numLODs < 1 ) return b;
	for ( int lod = 0; lod < h->numLODs; lod++ ) {
		int count = 0;
		if ( lodAt + sizeof( mdxmLOD_t ) + h->numSurfaces * sizeof( int ) > len ) return b;
		const int *offsets = (const int *)( base + lodAt + sizeof( mdxmLOD_t ) );
		all.assign( h->numSurfaces, (const mdxmSurface_t *)NULL );
		for ( int i = 0; i < h->numSurfaces; i++ ) {
			const size_t at = (const char *)offsets - base + offsets[i];
			if ( at + sizeof( mdxmSurface_t ) > len ) return b;
			const mdxmSurface_t *s = (const mdxmSurface_t *)( base + at );
			if ( s->numVerts < 0 || s->numTriangles < 0 || at + s->ofsVerts + (size_t)s->numVerts * ( sizeof( mdxmVertex_t ) + sizeof( mdxmVertexTexCoord_t ) ) > len ||
				at + s->ofsTriangles + (size_t)s->numTriangles * sizeof( mdxmTriangle_t ) > len ) return b;
			all[i] = s;
			count += s->numTriangles;
		}
		b.lod = lod;
		if ( count <= Level().body ) break;
		lodAt += ( (const mdxmLOD_t *)( base + lodAt ) )->ofsEnd;
	}

	std::vector<int>	waiting( 1, 0 );
	std::vector<bool>	met( h->numSurfaces, false );
	std::map<std::pair<float, std::pair<float, float> >, int> places;
	int					first = 0;
	while ( !waiting.empty() ) {									// from the root down, as the renderer walks
		const int i = waiting.back();
		waiting.pop_back();
		if ( i < 0 || i >= h->numSurfaces || met[i] || (size_t)names[i] + sizeof( mdxmHeader_t ) + sizeof( mdxmSurfHierarchy_t ) > len ) continue;
		met[i] = true;
		const mdxmSurfHierarchy_t	*info = (const mdxmSurfHierarchy_t *)( (const char *)names + names[i] );
		const mdxmSurface_t			*s = all[i];
		const mdxmVertex_t			*v = (const mdxmVertex_t *)( (const char *)s + s->ofsVerts );
		const mdxmVertexTexCoord_t	*uv = (const mdxmVertexTexCoord_t *)( v + s->numVerts );
		const mdxmTriangle_t		*t = (const mdxmTriangle_t *)( (const char *)s + s->ofsTriangles );
		if ( s->numVerts > 0 && !( info->flags & G2SURFACEFLAG_ISBOLT ) ) {
			Body::Surface f = { s->numVerts, first, { uv[0].texCoords[0], uv[0].texCoords[1], uv[s->numVerts - 1].texCoords[0], uv[s->numVerts - 1].texCoords[1] } };
			for ( int k = 0; k < s->numVerts; k++ ) {
				const float *p = v[k].vertCoords;
				b.weld.push_back( places.insert( std::make_pair( std::make_pair( p[0], std::make_pair( p[1], p[2] ) ), (int)places.size() ) ).first->second );
				swfx::Spot x;									// a figure in its file has its left along x, z up, and looks against y
				x.rest = swfx::Vec3( p[0], p[2], -p[1] );
				x.restNormal = swfx::Vec3( v[k].normal[0], v[k].normal[2], -v[k].normal[1] );
				x.st[0] = uv[k].texCoords[0];
				x.st[1] = uv[k].texCoords[1];
				b.rest.push_back( x );
			}
			for ( int k = 0; k < s->numTriangles; k++ ) {
				const int *q = t[k].indexes;
				if ( q[0] < 0 || q[1] < 0 || q[2] < 0 || q[0] >= s->numVerts || q[1] >= s->numVerts || q[2] >= s->numVerts ) continue;
				for ( int c = 0; c < 3; c++ ) b.tris.push_back( first + q[c] );
				b.owner.push_back( (int)b.surfaces.size() );
			}
			b.surfaces.push_back( f );
			first += s->numVerts;
		}
		for ( int k = info->numChildren - 1; k >= 0; k-- ) {
			if ( (const char *)&info->childIndexes[k + 1] <= base + len ) waiting.push_back( info->childIndexes[k] );
		}
	}
	b.places = (int)places.size();
	return b;
}

void CL_SwtorFx_Figure( int inst, qboolean target, void *ghoul2, const vec3_t angles, const vec3_t origin, const vec3_t scale, int time ) {
	Playing *p = Get( inst );
	if ( !p || !ghoul2 || !p->bodies[target != qfalse] || !cg_swtorFX->integer ) return;
	CGhoul2Info_v		&g2 = *(CGhoul2Info_v *)ghoul2;
	std::unique_ptr<Figure> &slot = world->figures[ghoul2];
	if ( !slot ) slot.reset( new Figure );
	Figure &f = *slot;
	p->figure[target != qfalse] = &f;
	p->figureTime[target != qfalse] = time;
	if ( f.time == time ) return;								// another effect has it posed already
	const Clock clock( costPose );
	f.time = time;
	f.spots.clear();
	f.tris.clear();
	const char *name = re->G2API_GetModelName( g2, 0 );
	if ( !name || !*name ) return;
	const Body &b = BodyOf( name );
	if ( b.surfaces.empty() ) return;
	f.lod = b.lod;
	f.heap.ResetHeap(); // setup failure can return before the renderer resets it

	static G2Trace_t	hits;
	vec3_t				from, to, size, axis[3];
	for ( int i = 0; i < MAX_G2_COLLISIONS; i++ ) hits[i].mEntityNum = -1;
	VectorCopy( origin, from );
	from[2] += 16384;
	VectorCopy( from, to );
	to[2] += 1;
	VectorCopy( scale, size );
	re->G2API_CollisionDetect( hits, g2, angles, origin, time, ENTITYNUM_NONE, from, to, size, &f.heap, 0, b.lod, 0 );

	++world->poses;
	// These are requested bytes, not a second copy of the scratch allocations.
	if ( world->poseFrame != cls.framecount ) {
		world->poseFrame = cls.framecount;
		world->frameBytes = world->frameBlocks = world->framePoses = 0;
	}
	++world->framePoses;
	world->frameBytes += f.heap.bytes;
	world->frameBlocks += f.heap.pieces.size();
	world->maxFrameBytes = Q_max( world->maxFrameBytes, world->frameBytes );
	world->maxFrameBlocks = Q_max( world->maxFrameBlocks, world->frameBlocks );
	world->maxFramePoses = Q_max( world->maxFramePoses, world->framePoses );
	world->peakFigures = Q_max( world->peakFigures, world->figures.size() );
	// Print only the first empty surface encounter per map, on request.
	if ( f.heap.empty && !world->emptySurfaces && com_developer->integer )
		Com_Printf( "SWTORFX empty surface: %s lod %d, %s, %d bytes in %d blocks\n", name, b.lod,
			world->fx[p->fx-1].path.c_str(), (int)f.heap.bytes, (int)f.heap.pieces.size() );
	world->emptySurfaces += f.heap.empty;
	if ( f.heap.bytes > world->peakBytes ) {
		world->peakBytes = f.heap.bytes;
		world->peakBlocks = f.heap.pieces.size();
		world->peakModel = name;
		world->peakEffect = world->fx[p->fx-1].path;
	}
	std::vector<bool> shown( b.surfaces.size(), false );
	AnglesToAxis( angles, axis );
	f.spots = b.rest;
	for ( size_t i = 0, k = 0; i < f.heap.pieces.size() && k < b.surfaces.size(); i++ ) {
		const PoseHeap::Piece &q = f.heap.pieces[i];
		size_t m = k;
		for ( ; m < b.surfaces.size(); m++ ) {
			const Body::Surface &s = b.surfaces[m];
			const int last = ( s.verts - 1 ) * 5 + 3;
			if ( q.size == s.verts * 20 && q.data[3] == s.st[0] && q.data[4] == s.st[1] && q.data[last] == s.st[2] && q.data[last + 1] == s.st[3] ) break;
		}
		if ( m == b.surfaces.size() ) continue;					// something else, or a surface that is only a bolt
		for ( int v = 0; v < b.surfaces[m].verts; v++ ) {
			const float *x = q.data + v * 5;
			vec3_t at;
			for ( int c = 0; c < 3; c++ ) at[c] = origin[c] + axis[0][c] * x[0] + axis[1][c] * x[1] + axis[2][c] * x[2];
			f.spots[b.surfaces[m].first + v].p = In( at, 1 / UNITS );
		}
		shown[m] = true;
		k = m + 1;
	}
	static std::vector<swfx::Vec3> sums;
	sums.assign( b.places, swfx::Vec3() );
	float edges = 0, kept = 0;									// how much larger it is than in its file
	for ( size_t t = 0; t < b.owner.size(); t++ ) {
		if ( !shown[b.owner[t]] ) continue;
		const int			*q = &b.tris[t * 3];
		const swfx::Vec3	&o = f.spots[q[0]].p, &u = f.spots[q[1]].p, &w = f.spots[q[2]].p;
		const float			e[3] = { u.x - o.x, u.y - o.y, u.z - o.z }, g[3] = { w.x - o.x, w.y - o.y, w.z - o.z };
		const swfx::Vec3	n( g[1] * e[2] - g[2] * e[1], g[2] * e[0] - g[0] * e[2], g[0] * e[1] - g[1] * e[0] );	// JA's triangles run clockwise
		f.tris.insert( f.tris.end(), q, q + 3 );
		if ( t % 16 == 0 ) {
			const swfx::Vec3 r = b.rest[q[1]].rest - b.rest[q[0]].rest;
			edges += sqrtf( e[0] * e[0] + e[1] * e[1] + e[2] * e[2] );
			kept += sqrtf( Dot( r, r ) );
		}
		for ( int c = 0; c < 3; c++ ) {
			swfx::Vec3 &a = sums[b.weld[q[c]]];
			a = swfx::Vec3( a.x + n.x, a.y + n.y, a.z + n.z );
		}
	}
	const float larger = kept > 0 ? edges / kept : 1 / UNITS;
	for ( size_t v = 0; v < f.spots.size(); v++ ) {
		const swfx::Vec3	&a = sums[b.weld[v]];
		const float			l = sqrtf( a.x * a.x + a.y * a.y + a.z * a.z );
		f.spots[v].normal = l > 0 ? swfx::Vec3( a.x / l, a.y / l, a.z / l ) : swfx::Vec3( 0, 1, 0 );
		f.spots[v].rest = b.rest[v].rest * larger;
	}
	if ( f.tris.empty() ) Tell( std::string( "no body found for " ) + name );
}

// ---------------------------------------------------------------- drawing
struct Quad {
	qhandle_t	material;
	int			order;
	float		depth;
	polyVert_t	v[4];
};
struct Turn {														// what the quads are sorted by; they are large and stay where they are
	const Quad	*q;
	bool operator<( const Turn &o ) const {
		return q->order != o.q->order ? q->order < o.q->order : q->material != o.q->material ? q->material < o.q->material
			: q->depth != o.q->depth ? q->depth > o.q->depth : q < o.q;	// far ones first
	}
};
static std::vector<Quad>		quads;
static std::vector<Turn>		turns;
static std::vector<polyVert_t>	verts;

static byte Byte( float x ) { return (byte)( x <= 0 ? 0 : x >= 1 ? 255 : x * 255 + 0.5f ); }

static void Corner( polyVert_t &v, const vec3_t at, const vec3_t right, const vec3_t up, float x, float y, float s, float t, const float *rgba, float fade ) {
	for ( int i = 0; i < 3; i++ ) v.xyz[i] = at[i] + right[i] * x + up[i] * y;
	v.st[0] = s;
	v.st[1] = t;
	for ( int i = 0; i < 3; i++ ) v.modulate[i] = Byte( rgba[i] );
	v.modulate[3] = Byte( rgba[3] * fade );
}

static int Left( void ) { return world->room - (int)quads.size() - world->triangles; }

static bool Room( bool cue ) {
	if ( Left() > 0 && ( cue || (int)quads.size() < Level().quads ) ) return true;
	world->full++;
	return false;
}

static float Away( const swfx::Vec3 &p, const refdef_t *rd ) {
	vec3_t at;
	Out( p, UNITS, at );
	return Distance( at, rd->vieworg );
}

// 1, and in the last 500 units of this level's reach down to 0
static float Near( float away ) {
	const float reach = Level().reach;
	return reach > 0 ? Com_Clamp( 0, 1, ( reach - away ) / 500 ) : 1;
}

// The file's DepthBias moves a picture along the line of sight and keeps its size on the screen: above 1 nearer to the viewer, so that the hand or the body
// it starts in does not hide it, below 1 further off. Returns how near the viewer it comes, 1 = unmoved. Not more than two metres, or it shows through walls.
static float Lift( const swfx::Prt *def, float depth ) {
	static const float	MOST = 62, NEAREST = 8;
	if ( def->depthBias == 1 || def->depthBias <= 0 || depth <= NEAREST ) return 1;
	const float	to = Com_Clamp( depth - MOST, depth + MOST, depth / def->depthBias );
	return ( to < NEAREST ? NEAREST : to ) / depth;
}

static void DrawSprite( const swfx::Sprite &s, const refdef_t *rd, float seen ) {
	const qhandle_t h = MaterialOf( s.def );
	if ( !h ) return;
	vec3_t at, right, up, view;
	Out( s.pos, UNITS, at );
	VectorSubtract( at, rd->vieworg, view );
	const float lift = Lift( s.def, DotProduct( view, rd->viewaxis[0] ) );
	VectorScale( view, lift, view );
	VectorAdd( rd->vieworg, view, at );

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
	const float w = s.width * UNITS * lift, l = -w * ( 0.5f + s.pivotU ), t = s.height * UNITS * lift, b = -t * ( 0.5f + s.pivotV );
	const float depth = DotProduct( view, rd->viewaxis[0] );
	const bool byAlpha = s.def->src == swfx::BL_SRCALPHA, byColor = s.def->src == swfx::BL_ONE && s.def->dst != swfx::BL_ZERO;
	const bool fades = s.blend > 0 && s.cell1 != s.cell0 && Level().fade && ( byAlpha || byColor );

	// How far it has dissolved goes along with the texture coordinates, in pairs of whole pictures; without a renderer for it all of it gets weaker.
	const bool dissolves = s.erode >= 0 && ( Cvar_VariableIntegerValue( "r_nicFxCaps" ) & CAN_ERODE ) && h != Material( s.def->material );
	const float gone = dissolves ? 2 * floorf( s.erode * 255 + 0.5f ) : 0;
	if ( s.erode > 0 && !dissolves ) seen *= Com_Clamp( 0, 1, 1 - s.erode );

	for ( int pass = 0; pass < ( fades ? 2 : 1 ) && Room( s.few ); pass++ ) {	// neighbouring cells fade into each other
		const int cell = pass ? s.cell1 : s.cell0, cx = cell % s.def->across, cy = cell / s.def->across;
		const float s0 = gone + (float)cx / s.def->across, s1 = gone + (float)( cx + 1 ) / s.def->across, t0 = (float)cy / s.def->down, t1 = (float)( cy + 1 ) / s.def->down;
		const float part = seen * ( !fades ? 1 : pass ? s.blend : 1 - s.blend ), dim = byColor ? part : 1;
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
		Corner( b[0], at, side, none, -p.width * UNITS * 0.5f, 0, s0, p.along, p.color, 1 );
		Corner( b[1], at, side, none, p.width * UNITS * 0.5f, 0, s1, p.along, p.color, 1 );
		if ( i && Room( true ) ) {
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

static void DrawRibbon( const swfx::Ribbon &r, const refdef_t *rd, float seen ) {
	const qhandle_t h = Material( r.def->trailMaterial );
	vec3_t a, b, middle;
	static const vec3_t none = { 0, 0, 0 };
	polyVert_t last[2], now[2];
	if ( !h ) return;
	for ( size_t i = 0; i < r.points.size(); i++ ) {
		const swfx::Ribbon::Point &p = r.points[i];
		Out( p.a, UNITS, a );
		Out( p.b, UNITS, b );
		VectorSubtract( a, rd->vieworg, middle );
		VectorSubtract( b, rd->vieworg, a );
		const float lift = Lift( r.def, DotProduct( middle, rd->viewaxis[0] ) );	// both edges alike
		VectorMA( rd->vieworg, lift, a, b );
		VectorScale( middle, lift, middle );
		VectorAdd( rd->vieworg, middle, a );
		Corner( now[0], a, none, none, 0, 0, p.s, 0, p.colorA, seen );
		Corner( now[1], b, none, none, 0, 0, p.s, 1, p.colorB, seen );
		if ( i && Room( r.few ) ) {
			Quad q;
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


static std::vector<swfx::Vec3>	points;
static std::vector<float>		slopes, facing, shades;		// for each vertex of a surface; shades: the map's light, three each

// The game's shader does this for each pixel; here it is done at the vertices, so that every renderer can show it.
static void PrepareMesh( const swfx::Mesh &m, const refdef_t *rd ) {
	const Shape &shape = ShapeOf( m.model, m.adds );
	std::vector<polyVert_t> &triangles = world->meshTriangles;
	const size_t limit = (size_t)world->room * 3;
	// Record the former worst-case reservation for swtorfx_info.
	if ( !world->list.shines.empty() ) for ( const auto &s : shape.model.surfaces )
		world->meshEstimate += s.tris.size() / 3 * s.layers.size();
	if ( shape.model.surfaces.empty() || m.color[3] <= 0 ) return;
	const swfx::Vec3 eye = In( rd->vieworg, 1 / UNITS );
	const double seconds = theFxHelper.GetTime() * 0.001;				// not rd->time: the game fills that in after its effects have been drawn
	vec3_t	ambient = { 255, 255, 255 }, directed = { 0, 0, 0 }, lightDir = { 0, 0, 1 };
	bool	lit = false;

	for ( size_t i = 0; i < shape.model.surfaces.size(); i++ ) {
		const swfx::Model::Surface &s = shape.model.surfaces[i];
		if ( triangles.size() >= limit ) { ++world->full; return; }
		if ( s.layers.empty() || s.tris.empty() ) continue;
		const size_t n = s.pos.size() / 3;
		const bool shaded = s.lit && !m.adds;
		if ( shaded && !lit ) {
			vec3_t at;
			Out( m.at.pos, UNITS, at );
			re->LightForPoint( at, ambient, directed, lightDir );
			lit = true;
		}
		const swfx::Vec3 sun = In( lightDir, 1 );
		points.resize( n );
		facing.resize( n );
		slopes.resize( n );
		if ( shaded ) shades.resize( n * 3 );
		for ( size_t v = 0; v < n; v++ ) {
			const float *p = &s.pos[v * 3], *q = &s.normal[v * 3];
			points[v] = m.at.pos + m.at.ax * ( p[0] * m.scale[0] ) + m.at.ay * ( p[1] * m.scale[1] ) + m.at.az * ( p[2] * m.scale[2] );
			swfx::Vec3	normal = m.at.ax * q[0] + m.at.ay * q[1] + m.at.az * q[2], view = eye - points[v];
			const float	far2 = Dot( view, view ), size = Dot( normal, normal );
			facing[v] = far2 > 0 && size > 0 ? Dot( normal, view ) / sqrtf( far2 * size ) : 1;
			slopes[v] = s.Slope( facing[v] );
			if ( !shaded ) continue;
			const float shine = size > 0 ? Q_max( 0.0f, Dot( normal, sun ) / sqrtf( size ) ) : 0;
			for ( int k = 0; k < 3; k++ ) shades[v * 3 + k] = Q_min( 1.0f, ( ambient[k] + directed[k] * shine ) / 255 );
		}
		for ( size_t k = 0; k < s.layers.size(); k++ ) {
			const swfx::Model::Layer &l = s.layers[k];
			if ( !shape.shaders[i][k] ) continue;
			if ( triangles.size() >= limit ) { ++world->full; return; }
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
				if ( shaded ) for ( int a = 0; a < 3; a++ ) c[a] *= shades[v * 3 + a];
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
			const size_t first = triangles.size();
			for ( size_t t = 0; t + 2 < s.tris.size(); t += 3 ) {
				const unsigned short *a = &s.tris[t];
				if ( !s.two && facing[a[0]] < 0 && facing[a[1]] < 0 && facing[a[2]] < 0 ) continue;		// seen from behind
				if ( triangles.size() >= limit ) {
					world->full++;
					break;
				}
				for ( int c = 0; c < 3; c++ ) triangles.push_back( verts[a[c]] );
			}
			if ( triangles.size() > first ) {
				const qhandle_t shader = m.adds && shape.light[i][k] ? shape.light[i][k] : shape.shaders[i][k];
				world->meshBatches.push_back( { shader, (int)first, (int)( ( triangles.size() - first ) / 3 ) } );
			}
		}
	}
}

static void SubmitMeshes( void ) {
	for ( const MeshBatch &b : world->meshBatches ) {
		const int count = Q_min( Left(), b.count );
		if ( count < b.count ) ++world->full;
		if ( count <= 0 ) break;
		re->AddPolyToScene( b.shader, 3, &world->meshTriangles[b.first], count );
		world->triangles += count;
	}
}

// One flat piece of a surface into the cells of the box, with its normal on the side of up.
static void CutPiece( const swfx::Shine &s, const swfx::Vec3 &up, const swfx::Poly &in, Cutting &c ) {
	static swfx::Poly	cells;
	swfx::Vec3			normal( 0, 0, 0 );

	for ( size_t q = 2; q < in.size(); q++ ) {
		const swfx::Vec3 e = in[q - 1] - in[0], f = in[q] - in[0];
		normal = normal + swfx::Vec3( e.y * f.z - e.z * f.y, e.z * f.x - e.x * f.z, e.x * f.y - e.y * f.x );
	}
	const float size = sqrtf( Dot( normal, normal ) );
	if ( !( size > 1e-9f ) ) return;
	normal = normal * ( ( Dot( normal, up ) < 0 ? -1 : 1 ) / size );
	cells.clear();
	s.Cut( &in[0], (int)in.size(), cells, c.counts );
	for ( size_t q = 0; q < cells.size(); q++ ) c.spots.push_back( swfx::Spot( cells[q], normal, normal ) );
}

// A map with a cooked world has no surfaces in its .bsp: there it is laid on the triangles that the map collides with.
static void CutSolid( const swfx::Shine &s, const swfx::Vec3 &up, Cutting &c ) {
	static vec3_t		points[3 * 4096];
	static swfx::Poly	in, part;
	vec3_t				middle, reach, mins, maxs, dir, e, f, n;
	const float			at = Dot( s.at.pos, s.at.az );

	Out( s.at.pos, UNITS, middle );
	Out( swfx::Vec3( fabsf( s.at.ax.x ) * s.reach.x + fabsf( s.at.ay.x ) * s.reach.y + fabsf( s.at.az.x ) * s.reach.z,
		fabsf( s.at.ax.y ) * s.reach.x + fabsf( s.at.ay.y ) * s.reach.y + fabsf( s.at.az.y ) * s.reach.z,
		-( fabsf( s.at.ax.z ) * s.reach.x + fabsf( s.at.ay.z ) * s.reach.y + fabsf( s.at.az.z ) * s.reach.z ) ), UNITS, reach );
	VectorSubtract( middle, reach, mins );
	VectorAdd( middle, reach, maxs );
	Out( up, 1, dir );
	const int count = CM_SharedTriangles( mins, maxs, points, ARRAY_LEN( points ) );
	for ( int i = 0; i + 2 < count; i += 3 ) {
		VectorSubtract( points[i + 1], points[i], e );
		VectorSubtract( points[i + 2], points[i], f );
		CrossProduct( e, f, n );
		if ( DotProduct( n, dir ) < 0.5f * VectorLength( n ) ) continue;	// as steep as the renderer has it
		in.clear();
		for ( int q = 0; q < 3; q++ ) in.push_back( In( points[i + q], 1 / UNITS ) );
		swfx::Chop( in, s.at.az, at - s.reach.z, 1, part );
		swfx::Chop( part, s.at.az, at + s.reach.z, -1, in );
		if ( in.size() > 2 ) CutPiece( s, up, in, c );
	}
}

// Finds what of the map lies in the box. The renderer only looks at a thin layer at a time and at a limited number of surfaces, so the box
// is taken in tiles and slabs; faces steeper than 60 degrees are left out by it. It sees 20 units to both sides of the corners, but drops what
// lies less than half a unit within its edges: it is asked for a little more than is wanted, or a floor on such an edge would be lost.
static void CutMap( const swfx::Shine &s, Cutting &c ) {
	static const float	SEES = 20, SLAB = 18, TILE = 256, MORE = 1;
	static const int	MAX_POINTS = 4096, MAX_PIECES = 1024;
	static vec3_t		points[MAX_POINTS];
	static markFragment_t pieces[MAX_PIECES];
	static swfx::Poly	in, part;
	vec3_t				middle, a, b, corner[4], dir, step;

	c.at = s.at;
	c.reach = s.reach;
	c.two = s.two;
	c.spots.clear();
	c.counts.clear();
	Out( s.at.pos, UNITS, middle );
	for ( int side = 0; side < ( s.two ? 2 : 1 ); side++ ) {
		const swfx::Vec3	up = side ? s.at.az * -1.0f : s.at.az;			// where the surfaces look that are wanted
		const swfx::Vec3	down = up * -1.0f, right = s.at.ax, on( up.y * right.z - up.z * right.y, up.z * right.x - up.x * right.z, up.x * right.y - up.y * right.x );
		const float			deep = Q_min( s.reach.z * UNITS, SLAB * 24 ), wide[2] = { s.reach.x * UNITS, s.reach.y * UNITS };
		const int			slabs = (int)ceilf( deep / SLAB + 0.02f ), tiles[2] = { Com_Clampi( 1, 8, (int)ceilf( wide[0] * 2 / TILE ) ), Com_Clampi( 1, 8, (int)ceilf( wide[1] * 2 / TILE ) ) };
		Out( s.at.ax, 1, a );
		Out( up, -1, dir );
		CrossProduct( a, dir, b );									// up x a is -( dir x a )
		VectorScale( dir, SEES, step );
		for ( int k = 0; k < slabs; k++ ) {
			const float level = ( 2 * k + 1 - slabs ) * SLAB + 0.37f;		// not on a round number, where floors are
			for ( int t = 0; t < tiles[0] * tiles[1]; t++ ) {
				const float x = wide[0] * ( ( t % tiles[0] ) * 2.0f / tiles[0] - 1 ), y = wide[1] * ( ( t / tiles[0] ) * 2.0f / tiles[1] - 1 );
				const float x2 = x + wide[0] * 2 / tiles[0], y2 = y + wide[1] * 2 / tiles[1];
				for ( int q = 0; q < 4; q++ ) {						// clockwise seen along dir: the other way round MarkFragments cuts everything away
					VectorMA( middle, q > 1 ? x2 + MORE : x - MORE, a, corner[q] );
					VectorMA( corner[q], q == 1 || q == 2 ? y2 + MORE : y - MORE, b, corner[q] );
					VectorMA( corner[q], level, dir, corner[q] );
				}
				const int n = re->MarkFragments( 4, corner, step, MAX_POINTS, points[0], MAX_PIECES, pieces );
				const float at = Dot( s.at.pos, down ), ax = Dot( s.at.pos, right ), ay = Dot( s.at.pos, on );
				for ( int i = 0; i < n; i++ ) {
					in.clear();
					for ( int q = 0; q < pieces[i].numPoints; q++ ) in.push_back( In( points[pieces[i].firstPoint + q], 1 / UNITS ) );
					swfx::Chop( in, down, at + ( level - SLAB ) / UNITS, 1, part );
					swfx::Chop( part, down, at + ( level + SLAB ) / UNITS, -1, in );
					swfx::Chop( in, right, ax + x / UNITS, 1, part );
					swfx::Chop( part, right, ax + x2 / UNITS, -1, in );
					swfx::Chop( in, on, ay + y / UNITS, 1, part );
					swfx::Chop( part, on, ay + y2 / UNITS, -1, in );
					if ( in.size() > 2 ) CutPiece( s, up, in, c );
				}
			}
		}
	}
	if ( c.counts.empty() ) for ( int side = 0; side < ( s.two ? 2 : 1 ); side++ ) CutSolid( s, side ? s.at.az * -1.0f : s.at.az, c );
}

static bool Same( const swfx::Vec3 &a, const swfx::Vec3 &b, float most ) { return fabsf( a.x - b.x ) < most && fabsf( a.y - b.y ) < most && fabsf( a.z - b.z ) < most; }

// Lays the pictures over pieces of a surface. corners: which points a piece has, or NULL when they follow each other. lift: in JA units.
static void Lay( const swfx::Shine &s, const refdef_t *rd, std::vector<swfx::Spot> &spots, const int *counts, const int *corners, size_t pieces, float lift, bool bothSides ) {
	// Earlier projections may have consumed the entire unreserved budget.
	// Keep simulation, attachment requests and reserved mesh/particle draws intact.
	// Do not shade geometry that cannot be submitted in this view.
	if ( Left() <= 0 ) { ++world->skippedLayers; return; }
	enum { MOST = 12, INSIDE = 1, FRONT = 2, PLACED = 4 };
	static std::vector<polyVert_t> lit, piles[MOST + 1];
	static std::vector<float>	colors;								// may be brighter than a vertex can be
	static std::vector<signed char> seen;								// -1: not worked out yet in this pass
	static std::vector<byte>	flags;
	static std::vector<float>	others;								// the layer that is not drawn itself, for all passes
	static std::vector<size_t>	facing;								// the first corner of each piece that can be seen, with its number
	static std::vector<std::pair<size_t, int> > shown;				// the first point and the points of the pieces that are drawn
	const swfx::Vec3			eye = In( rd->vieworg, 1 / UNITS );
	const swfx::Small			*small[2] = { NULL, NULL };

	if ( s.layers == 2 && s.join != 'a' ) for ( int k = 0; k < 2; k++ ) small[k] = SmallOf( s.layer[k].image );
	// Adjacent triangles share corners. Test each vertex once and reuse its lifted position across passes.
	flags.resize( spots.size() );
	for ( size_t i = 0; i < spots.size(); i++ ) {
		const swfx::Spot &x = spots[i];
		flags[i] = s.Holds( x.p ) ? INSIDE : 0;
		if ( !bothSides && Dot( x.normal, eye - x.p ) > 0 ) flags[i] |= FRONT;
	}
	facing.clear();
	for ( size_t i = 0, first = 0; i < pieces; i++ ) {
		const int		n = counts ? counts[i] : 3;
		const size_t	at = first;
		int				mask = bothSides ? FRONT : 0;
		first += n;
		if ( n > MOST ) continue;
		// Different vertices can establish the two conditions.
		for ( int q = 0; q < n; q++ ) mask |= flags[corners ? corners[at + q] : at + q];
		if ( mask == ( INSIDE | FRONT ) ) facing.push_back( at * ( MOST + 1 ) + n );
	}
	if ( facing.empty() ) return;
	lit.resize( spots.size() );
	const bool blend = small[0] || small[1];
	if ( blend ) others.assign( spots.size() * 4, -1 );
	const int passes = s.Passes( small );
	for ( int pass = 0; pass < passes; pass++ ) {
		if ( Left() <= 0 ) { world->skippedLayers += passes - pass; break; }
		const qhandle_t	shader = Material( s.layer[s.Drawn( pass, small )].material, 'd' );
		float			bright = 0;
		if ( !shader ) continue;
		seen.assign( spots.size(), -1 );
		colors.resize( spots.size() * 3 );
		shown.clear();
		for ( size_t f = 0; f < facing.size(); f++ ) {
			const int		n = (int)( facing[f] % ( MOST + 1 ) );
			const size_t	at = facing[f] / ( MOST + 1 );
			bool			any = false;
			for ( int q = 0; q < n; q++ ) {
				const size_t i = corners ? corners[at + q] : at + q;
				if ( seen[i] < 0 ) {
					float rgba[4];
					if ( !( flags[i] & PLACED ) ) {
						const swfx::Vec3	view = eye - spots[i].p;
						const float			size = sqrtf( Dot( view, view ) );
						spots[i].toEye = size > 0 ? view * ( 1 / size ) : swfx::Vec3( 0, 1, 0 );
						Out( spots[i].p + spots[i].normal * ( lift / UNITS ), UNITS, lit[i].xyz );
						flags[i] |= PLACED;
					}
					seen[i] = s.At( pass, small, spots[i], lit[i].st, rgba, blend ? &others[i * 4] : NULL );
					lit[i].modulate[3] = Byte( rgba[3] );
					for ( int k = 0; k < 3; k++ ) colors[i * 3 + k] = rgba[k];
					if ( seen[i] ) bright = Q_max( bright, Q_max( rgba[0], Q_max( rgba[1], rgba[2] ) ) );
				}
				any |= seen[i] != 0;
			}
			if ( any ) shown.push_back( std::make_pair( at, n ) );
		}
		if ( shown.empty() ) continue;
		// a figure as a whole with less light before a part of it with all: each layer takes all its triangles again
		const int most = Com_Clampi( 1, Level().layers, Left() / (int)shown.size() );
		const int times = s.additive ? Com_Clampi( 1, most, (int)ceilf( bright - 0.01f ) ) : 1;
		for ( size_t i = 0; i < spots.size(); i++ ) if ( seen[i] >= 0 ) for ( int k = 0; k < 3; k++ ) lit[i].modulate[k] = Byte( colors[i * 3 + k] / times );
		for ( int k = 3; k <= MOST; k++ ) piles[k].clear();
		for ( size_t i = 0; i < shown.size(); i++ ) {
			const size_t	at = shown[i].first;
			const int		n = shown[i].second;
			if ( Left() < times ) {
				world->full += (int)(shown.size() - i);
				break;
			}
			world->triangles += times;
			for ( int q = 0; q < n; q++ ) piles[n].push_back( lit[corners ? corners[at + q] : at + q] );
		}
		for ( int t = 0; t < times; t++ ) {
			for ( int k = 3; k <= MOST; k++ ) if ( !piles[k].empty() ) re->AddPolyToScene( shader, k, &piles[k][0], (int)( piles[k].size() / k ) );
		}
	}
}

// On the models of its own effect: some of these cannot be seen by themselves and are there only to be shone on.
static void DrawShineOnModels( const swfx::Shine &s, const Playing &p, const refdef_t *rd ) {
	static std::vector<swfx::Spot>	spots;
	static std::vector<int>			corners;

	for ( size_t i = p.meshBegin; i < p.meshEnd; i++ ) {
		const swfx::Mesh &m = world->list.meshes[i];
		const Shape &shape = ShapeOf( m.model );
		for ( size_t k = 0; k < shape.model.surfaces.size(); k++ ) {
			if ( Left() <= 0 ) { ++world->skippedLayers; return; }
			const swfx::Model::Surface &f = shape.model.surfaces[k];
			spots.resize( f.pos.size() / 3 );
			for ( size_t v = 0; v < spots.size(); v++ ) {
				const float			*q = &f.pos[v * 3], *n = &f.normal[v * 3];
				swfx::Spot			&x = spots[v];
				const swfx::Vec3	normal = m.at.ax * n[0] + m.at.ay * n[1] + m.at.az * n[2];
				const float			size = sqrtf( Dot( normal, normal ) );
				x.p = m.at.pos + m.at.ax * ( q[0] * m.scale[0] ) + m.at.ay * ( q[1] * m.scale[1] ) + m.at.az * ( q[2] * m.scale[2] );
				x.normal = size > 0 ? normal * ( 1 / size ) : swfx::Vec3( 0, 1, 0 );
				x.rest = swfx::Vec3( q[0], q[1], q[2] );
				x.restNormal = swfx::Vec3( n[0], n[1], n[2] );
				if ( f.uv[0].size() > v * 2 + 1 ) for ( int a = 0; a < 2; a++ ) x.st[a] = f.uv[0][v * 2 + a];
			}
			corners.assign( f.tris.begin(), f.tris.end() );
			if ( !corners.empty() ) Lay( s, rd, spots, NULL, &corners[0], corners.size() / 3, 0, f.two );
		}
	}
}

static void DrawShine( const swfx::Shine &s, Playing &p, const refdef_t *rd ) {
	const int now = theFxHelper.GetTime();
	if ( rd->rdflags & RDF_NOWORLDMODEL ) return;
	for ( int k = 0; k < 2; k++ ) {							// characters around them are not looked for: only these two are known
		if ( !( s.onto & ( k ? swfx::Shine::TARGET | swfx::Shine::OTHERS : swfx::Shine::CASTER | swfx::Shine::OTHERS ) ) ) continue;
		p.bodies[k] = true;
		Figure *f = p.figure[k];
		if ( !f || p.figureTime[k] != now || f->time != now || f->tris.empty() ) continue;
		if ( k && f == p.figure[0] && p.figureTime[0] == now && ( s.onto & ( swfx::Shine::CASTER | swfx::Shine::OTHERS ) ) ) continue;
		Lay( s, rd, f->spots, NULL, &f->tris[0], f->tris.size() / 3, f->lod ? 1.0f : 0.4f, false );	// a coarser body than the one that is seen dips into it
	}
	if ( !( s.onto & swfx::Shine::WORLD ) ) return;
	if ( Left() <= 0 ) {
		// A stationary projector can reuse its previous cut when there is room again.
		auto it = world->cuts.find( s.id );
		if ( it != world->cuts.end() ) it->second.used = cls.framecount;
		++world->skippedLayers;
		return;
	}

	Cutting &c = world->cuts[s.id];
	if ( !c.used || c.two != s.two || !Same( c.at.pos, s.at.pos, 0.0005f ) || !Same( c.at.ax, s.at.ax, 0.002f ) || !Same( c.at.az, s.at.az, 0.002f ) || !Same( c.reach, s.reach, 0.0005f ) ) {
		CutMap( s, c );
	}
	c.used = cls.framecount;
	world->ground += (int)c.counts.size();
	if ( !c.counts.empty() ) Lay( s, rd, c.spots, &c.counts[0], NULL, c.counts.size(), 0, true );
}

// Loops have to be named in every frame; other sounds are started once, moved along, and cut when their part stops if the event says so.
static void Hear( Playing &p ) {
	static const vec3_t still = { 0, 0, 0 };
	world->noises.clear();
	p.run->Sounds( world->noises );
	if ( p.quiet ) return;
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

// The cues first, then all others; the nearest of them when there is no room for all.
static void DrawParticles( const swfx::DrawList &d, const refdef_t *rd ) {
	struct Rest {
		float				away;
		const swfx::Sprite	*sprite;
		const swfx::Ribbon	*ribbon;
		bool operator<( const Rest &o ) const { return away < o.away; }
	};
	static std::vector<Rest> rest;
	int wanted = 0;

	rest.clear();
	for ( size_t i = 0; i < d.sprites.size(); i++ ) {
		const swfx::Sprite &s = d.sprites[i];
		if ( s.few ) {
			DrawSprite( s, rd, 1 );
			continue;
		}
		const Rest r = { Away( s.pos, rd ), &s, NULL };
		rest.push_back( r );
		wanted += s.blend > 0 ? 2 : 1;
	}
	for ( size_t i = 0; i < d.ribbons.size(); i++ ) {
		const swfx::Ribbon &b = d.ribbons[i];
		if ( b.few ) {
			DrawRibbon( b, rd, 1 );
		} else if ( Level().ribbons ) {
			const Rest r = { Away( b.points[0].a, rd ), NULL, &b };
			rest.push_back( r );
			wanted += (int)b.points.size() - 1;
		}
	}
	if ( wanted > Left() || wanted > Level().quads - (int)quads.size() ) std::stable_sort( rest.begin(), rest.end() );
	for ( size_t i = 0; i < rest.size(); i++ ) {
		const float seen = Near( rest[i].away );
		if ( !( seen > 0 ) ) world->away++;
		else if ( rest[i].sprite ) DrawSprite( *rest[i].sprite, rd, seen );
		else DrawRibbon( *rest[i].ribbon, rd, seen );
	}
}

// The renderers take few lights for a surface: the nearest ones.
static void DrawLamps( const swfx::DrawList &d, const refdef_t *rd ) {
	static std::vector<std::pair<float, size_t> > near;
	near.clear();
	for ( size_t i = 0; i < d.lamps.size(); i++ ) near.push_back( std::make_pair( Away( d.lamps[i].pos, rd ), i ) );
	std::sort( near.begin(), near.end() );
	world->lamps = 0;
	for ( size_t i = 0; i < near.size() && world->lamps < Level().lamps; i++ ) {
		vec3_t at;
		const swfx::Lamp &l = d.lamps[near[i].second];
		const float seen = Near( near[i].first ), *c = l.color, bright = seen / Q_max( 1.0f, Q_max( c[0], Q_max( c[1], c[2] ) ) );
		if ( !( seen > 0 ) ) break;
		Out( l.pos, UNITS, at );
		re->AddLightToScene( at, l.range * UNITS, c[0] * bright, c[1] * bright, c[2] * bright );
		world->lamps++;
	}
}

// Room for all that is drawn after the pictures laid on figures: these are the largest and would leave none.
static int Kept( const swfx::DrawList &d, int &previous ) {
	size_t rest = 0, cues = 0;
	for ( size_t i = 0; i < d.sprites.size(); i++ ) rest += d.sprites[i].blend > 0 ? 2 : 1;
	if ( Level().ribbons ) for ( size_t i = 0; i < d.ribbons.size(); i++ ) rest += d.ribbons[i].points.size();
	for ( size_t i = 0; i < d.strips.size(); i++ ) cues += d.strips[i].points.size();
	const size_t other = Q_min( rest, (size_t)Level().quads ) + cues;
	const size_t half = (size_t)( world->room / 2 );
	previous = (int)Q_min( other + world->meshEstimate, half );
	return (int)Q_min( other + world->meshTriangles.size() / 3, half );
}

// Called for every view that shows effects. The time only moves on for the first of a frame. The view of a sky portal shows none: it comes before
// the figures have their poses, so everything would take its step in the places of the frame before.
void CL_SwtorFx_Render( void ) {
	const refdef_t *rd = theFxHelper.refdef;
	if ( !world || !rd || ( rd->rdflags & RDF_SKYBOXPORTAL ) ) return;
	const Clock clock( costDraw );
	const int now = theFxHelper.GetTime();
	Adapt();
	world->list.Clear();
	world->owners.clear();
	world->meshBatches.clear();
	world->meshTriangles.clear();
	world->meshEstimate = 0;
	world->particles = 0;

	for ( int i = 0; i < MAX_INSTANCES; i++ ) {
		Playing *p = world->playing[i].get();
		if ( !p ) continue;
		if ( !cg_swtorFX->integer || now < p->time - 1000 ) {	// switched off, or the clock went back: a restart
			++world->retired;
			world->playing[i].reset();
			continue;
		}
		if ( !p->anchor[0].known ) continue;
		if ( now - p->time > CATCH_UP ) p->time = now - CATCH_UP;
		if ( !p->begun ) Begin( *p );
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
			++world->retired;
			world->playing[i].reset();
			continue;
		}
		world->particles += p->run->Particles();
		if ( world->heard != cls.framecount ) Hear( *p );
		p->meshBegin = world->list.meshes.size();
		p->run->Draw( world->list );
		p->meshEnd = world->list.meshes.size();
		world->owners.resize( world->list.shines.size(), p );
		p->bodies[0] = p->bodies[1] = false;
	}
	world->heard = cls.framecount;
	TellProblems();

	const swfx::DrawList &d = world->list;
	world->peakParticles = Q_max( world->peakParticles, world->particles );
	world->peakMeshes = Q_max( world->peakMeshes, d.meshes.size() );
	quads.clear();
	if ( world->frame != cls.framecount ) {
		world->frame = cls.framecount;
		world->spent = 0;
	}
	world->room = Q_min( MAX_POLYS, MAX_FRAME - world->spent );
	world->triangles = world->ground = world->full = world->away = 0;
	const unsigned skipped = world->skippedLayers;
	for ( const swfx::Mesh &m : d.meshes ) PrepareMesh( m, rd );
	int previous = 0;
	const int kept = d.shines.empty() ? 0 : Kept( d, previous );
	world->room -= kept;
	for ( size_t i = 0; i < d.shines.size(); i++ ) DrawShine( d.shines[i], *world->owners[i], rd );
	world->room += kept;
	world->releasedSlots += previous - kept;
	if ( world->triangles > world->room - previous ) {
		++world->recoveredViews;
		world->usedSlots += world->triangles - ( world->room - previous );
	}
	for ( std::map<const void *, std::unique_ptr<Figure> >::iterator it = world->figures.begin(); it != world->figures.end(); ) {
		if ( abs( now - it->second->time ) < 2000 ) {
			++it;
			continue;
		}
		for ( int i = 0; i < MAX_INSTANCES; i++ ) for ( int k = 0; k < 2; k++ ) {
			if ( world->playing[i] && world->playing[i]->figure[k] == it->second.get() ) world->playing[i]->figure[k] = NULL;
		}
		world->figures.erase( it++ );
	}
	for ( std::map<int, Cutting>::iterator it = world->cuts.begin(); it != world->cuts.end(); ) {
		if ( cls.framecount - it->second.used > 2 ) world->cuts.erase( it++ );
		else ++it;
	}
	SubmitMeshes();
	for ( size_t i = 0; i < d.shines.size(); i++ ) if ( d.shines[i].onto & swfx::Shine::MODELS ) DrawShineOnModels( d.shines[i], *world->owners[i], rd );
	for ( size_t i = 0; i < d.strips.size(); i++ ) DrawStrip( d.strips[i], rd );
	DrawParticles( d, rd );
	turns.resize( quads.size() );
	for ( size_t i = 0; i < quads.size(); i++ ) turns[i].q = &quads[i];
	std::sort( turns.begin(), turns.end() );
	for ( size_t i = 0, e; i < turns.size(); i = e ) {
		const Quad &first = *turns[i].q;
		verts.clear();
		for ( e = i; e < turns.size() && turns[e].q->material == first.material && turns[e].q->order == first.order; e++ ) {
			verts.insert( verts.end(), turns[e].q->v, turns[e].q->v + 4 );
		}
		re->AddPolyToScene( first.material, 4, &verts[0], (int)( e - i ) );
	}
	DrawLamps( d, rd );
	world->quads = (int)quads.size();
	++world->views;
	if ( world->full || world->skippedLayers != skipped ) ++world->limitedViews;
	world->spent += world->quads + world->triangles;
	world->most = Q_max( world->most, world->quads + world->triangles );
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
	if ( Cmd_Argc() == 2 && !Q_stricmp( Cmd_Argv( 1 ), "--missing" ) ) {
		ListMissingSpecs();
		return;
	}
	if ( Cmd_Argc() < 2 ) {
		if ( !world ) { Com_Printf( "No SWTOR effect has been used on this map.\n" ); return; }
		if ( world->missingSpecs ) Com_Printf( "SWTORFX: %u missing FXSpec files. Use swtorfx_info --missing for details.\n", world->missingSpecs );
		Com_Printf( "SWTORFX created %u retired %u meshes %d figures %d poses %d empty %d peak pose %d bytes/%d blocks %s %s\n",
			world->created, world->retired, (int)world->list.meshes.size(), (int)world->figures.size(), (int)world->poses,
			(int)world->emptySurfaces, (int)world->peakBytes, (int)world->peakBlocks, world->peakModel.c_str(), world->peakEffect.c_str() );
		Com_Printf( "SWTORFX peaks: %u active, %d particles, %d meshes, %d cached figures, per frame %d poses, %d bytes, %d blocks\n",
			world->peakActive, world->peakParticles, (int)world->peakMeshes, (int)world->peakFigures,
			(int)world->maxFramePoses, (int)world->maxFrameBytes, (int)world->maxFrameBlocks );
		Com_Printf( "SWTORFX skipped projection batches or passes at zero room since map start: %u\n", world->skippedLayers );
		Com_Printf( "SWTORFX mesh reservation since map start: %llu slots released, %llu used for projections in %u of %u views, %u hitting a draw limit\n",
			(unsigned long long)world->releasedSlots, (unsigned long long)world->usedSlots, world->recoveredViews, world->views, world->limitedViews );
		int active = 0;
		for ( int i = 0; i < MAX_INSTANCES; i++ ) {
			const Playing *p = world->playing[i].get();
			if ( !p ) continue;
			active++;
			Com_Printf( "%d: %s, %d particles%s\n", p->serial, world->fx[p->fx - 1].path.c_str(), p->run->Particles(), p->stopped ? ", stopping" : "" );
		}
		static const char *const able[] = { "neither", "soft ones", "warped ones", "both" };		// (4: what dissolves)
		int better[2] = { 0, 0 };								// those with a word for the renderer: "<key>_s<depth>_<sharpness>", "<key>_w"
		for ( std::map<std::string, qhandle_t>::iterator it = world->materials.begin(); it != world->materials.end(); ++it ) {
			const size_t tail = it->first.find( '_' );
			if ( it->second && tail != std::string::npos ) better[it->first[tail + 1] == 'w']++;
		}
		Com_Printf( "%d of %d effects playing, %d particles\n", active, MAX_INSTANCES, world->particles );
		Com_Printf( "last view: %d quads and %d triangles (room for %d, most so far %d), %d of %d lamps, %d projections (on %d pieces of the map); left out %d for want of room, %d too far away\n",
			world->quads, world->triangles, MAX_POLYS, world->most, world->lamps, (int)world->list.lamps.size(), (int)world->list.shines.size(), world->ground, world->full, world->away );
		Com_Printf( "cg_swtorFXQuality %d; loaded: %d effects, %d particle files, %d materials, %d of them soft and %d warped (the renderer can do %s)\n", (int)( &Level() - qualities ),
			(int)world->fx.size(), (int)world->lib.Particles().size(), (int)world->materials.size(), better[0], better[1], able[Cvar_VariableIntegerValue( "r_nicFxCaps" ) & 3] );
		const int frames = Q_max( 1, cls.framecount - costFrame );
		Com_Printf( "processor, a frame in the last %d: %.3f ms to draw, %.3f ms for the bodies under projections\n", frames, costDraw / frames, costPose / frames );
		costDraw = costPose = 0;
		costFrame = cls.framecount;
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
	cg_swtorFXQuality = Cvar_Get( "cg_swtorFXQuality", "3", CVAR_ARCHIVE, "0 = only what is needed to read an attack, 1 = low, 2 = normal, 3 = high: soft particles and warped textures, 4 = highest" );
	cl_swtorfxStrict = Cvar_Get( "cl_swtorfxStrict", "0", CVAR_TEMP, "Refuse SWTOR effects with missing or unsupported parts" );
	cl_swtorfxSource = Cvar_Get( "cl_swtorfxSource", "0", CVAR_TEMP, "Use .fxspec files where there is a compiled one too" );
	cl_swtorfxReadAhead = Cvar_Get( "cl_swtorfxReadAhead", "1", CVAR_ARCHIVE, "Read packed SWTOR effects sequentially on slow map loads" );
	Cmd_AddCommand( "swtorfx_list", List_f, "Lists the installed SWTOR effects: swtorfx_list [part of the name]" );
	Cmd_AddCommand( "swtorfx_info", Info_f, "Shows what plays, or the parts of one effect: swtorfx_info [effect | --missing]" );
	Cmd_AddCommand( "swtorfx_reload", Reload_f, "Forgets all loaded SWTOR effects" );
}

void CL_SwtorFx_Shutdown( void ) {						// with the cgame: its handles and the renderer's end then
	delete world;
	world = NULL;
}
