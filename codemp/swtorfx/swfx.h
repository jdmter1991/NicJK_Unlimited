/*
===========================================================================
SWTORFX: the native runtime for SWTOR effects (.fxspec, .prt).

This folder is the core. It reads the source formats and their compiled form, runs the effect graph and the particles,
and hands out what to draw. It includes nothing of the engine, so the tests run it without a game.

The same file must give the same graph here and in tools/swtorfx (Python): GraphToText is compared byte for byte.
===========================================================================
*/
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace swfx {

typedef int64_t ticks_t;					// 100 ns steps, the source's own resolution
static const ticks_t TICKS_PER_SECOND = 10000000;

enum Kind {
	K_MASTER, K_GROUP, K_EMITTER, K_ZAP, K_MODEL, K_PROJECTOR, K_LIGHT, K_SOUND3D, K_SOUND, K_TRANSFORMER, K_ARC,
	K_ATTACHER, K_FOLLOWER, K_FADER, K_COUNT
};

enum Event {
	EV_NEVER, EV_START, EV_STOP, EV_TIMEOUT, EV_TICK, EV_TARGET_ACHIEVED, EV_TARGETING_COMPLETE, EV_ARC_APEX, EV_ANIM_NOTE,
	EV_COUNT
};

struct When {
	Event				event;
	ticks_t				delay;
	std::vector<int>	nodes;				// whose event it is
	When() : event( EV_NEVER ), delay( 0 ) {}
};

struct Ref {								// a field that names a place or another part
	std::string			field;
	std::string			word;				// "CASTER", "TARGET", ..., "-" when empty, "?" when unknown; "" when nodes are given
	std::vector<int>	nodes;
};

typedef std::vector< std::pair<std::string, std::string> > Pairs;

struct Node {
	Kind				kind;
	std::string			name;
	std::vector<int>	owner;
	When				start, stop;
	ticks_t				timeout;
	bool				timeoutGiven;		// by a caller, not by the file
	std::string			timer;
	ticks_t				rate;
	std::vector<Ref>	refs;
	Pairs				params;				// "@name" -> the field it overrides; a plain name -> the value it must have
	bool				paramsOff;			// the source switches the parameters off
	Pairs				fields;				// fields that differ from the dictionary
	std::vector<std::string> absent;
	Pairs				unresolved;
	Node() : kind( K_MASTER ), timeout( 0 ), timeoutGiven( false ), timer( "NEVERFIRE" ), rate( 0 ), paramsOff( false ) {}

	const char	*Value( const char *field ) const;		// as the source wrote it, NULL when it has no such field
	const Ref	*FindRef( const char *field ) const;
};

struct Problem {
	const char	*code;
	int			node;
	std::string	field, value;
};

struct Graph {
	std::string	path, sha256;
	size_t		size;
	std::string	display, specKey, specName, nodeId;
	std::string	doc;						// the artist's notes, mostly the parameters the effect takes
	std::vector<Node> nodes;				// 0 is the master group
	std::vector<Problem> problems;			// found while building; not part of the text
	Graph() : size( 0 ) {}
};

const char *KindName( Kind k );
const char *EventName( Event e );

// The source .fxspec. False with a reason when it is not one, is damaged or is beyond the limits.
bool GraphFromSource( const char *path, const void *data, size_t len, Graph &g, std::string &error );
// The compiled .swfx text.
void GraphToText( const Graph &g, std::string &out );
bool GraphFromText( const char *data, size_t len, Graph &g, std::string &error );

/*
Who plays an effect can give values for "@name" (Node::params). to: a copy of the graph with each of them in the fields that its name leads to, so
that they act in every place where a field is read. False when none of them does, then to is left alone. A name with an empty field leads nowhere,
a time that is none is left out, and names that differ in their letters' case are not the same. No name in the archive leads to another part, to an
event or to an owner; such ones do nothing.
*/
bool ApplyParams( const Graph &from, const Pairs &given, Graph &to );

// h:mm:ss.fffffff. False when it is not a time.
bool ParseTicks( const std::string &raw, ticks_t &out );

std::string Sha256Hex( const void *data, size_t len );

// ---------------------------------------------------------------- running an effect
// Space: SWTOR's own units and axes (x, y up, z). The host converts at its border.
struct Vec3 {
	float x, y, z;
	Vec3() : x( 0 ), y( 0 ), z( 0 ) {}
	Vec3( float a, float b, float c ) : x( a ), y( b ), z( c ) {}
};
struct Frame {								// a place with a direction: p' = pos + p.x*ax + p.y*ay + p.z*az
	Vec3 pos, ax, ay, az;
	Frame() : ax( 1, 0, 0 ), ay( 0, 1, 0 ), az( 0, 0, 1 ) {}
	Vec3 Point( const Vec3 &p ) const;
	Frame Child( const Vec3 &offset, const Vec3 &degrees ) const;
	Frame Turned( const Frame &turn ) const;		// at the same place, with the directions of turn inside it
};
bool ParseVec3( const char *raw, Vec3 &out );	// "(1,2,3)" and the sloppy forms the files have
char CurveOf( const char *name );				// "SMOOTH" and so on, as Ease wants it
float Ease( char curve, float x );
Vec3 TurnedSize( const Vec3 &size, const Vec3 &degrees );	// a scale along the axes of something that is turned inside it

class Host {								// what an effect asks its surroundings
public:
	virtual ~Host() {}
	// The caster's or the target's bone; an empty name means the entity itself. False when there is no such entity.
	virtual bool Place( bool target, const char *bone, Frame &out ) = 0;
	virtual void PartStarted( int /*node*/ ) {}
	virtual void PartStopped( int /*node*/ ) {}
	virtual void PartPlaced( int /*node*/ ) {}			// after PartStarted, when all events of that moment are done: its place and size are final
	// How an emitter's own definition has turned it so long after its start. False for one that it never turns.
	virtual bool Turned( int /*node*/, ticks_t /*age*/, Frame &/*turn*/ ) { return false; }
};

enum TraceWhat { TR_START, TR_STOP, TR_EVENT, TR_REFUSED };
struct TraceEntry {
	ticks_t		at;
	int			node;
	TraceWhat	what;
	Event		event;
};

/*
One running effect. Rules, with what they rest on (counts over all 23,158 effects are in docs/swtorfx.md):
- An event reaches every part that names its sender, whatever the state of the part's own group.
- A stop does nothing to a part that is not running; it does not cancel a start that is still waiting.
- At the same moment stops come before starts.
- _fxTimeOut raises ONFXTIMEOUT and ends the master group. It ends another group when nothing listens to it and it is not the
  editor's default of 10 s, which scenery that stays for good also has (inferred). One that a caller gives is never that default.
- A ONESHOT group stops after its _fxFireRate when that is not 0; a TICKER group raises ONFXTICK every _fxFireRate.
- A mover raises ONTARGETACHIEVED and then ONTARGETINGCOMPLETE when it is within its tolerance of the target.
- A transformer changes the place, turn or scale of another part in that part's own space, or moves it between two places of the world.
  With _trReverse every second pass runs back. What it has done stays when it ends.
- A part takes over the scale of what it hangs on.
- What hangs on an emitter that its own definition turns, turns along with it.
Time inside Advance is exact, so the events do not depend on the frame rate while the places stand still.
*/
class Effect {
public:
	Effect( const Graph &graph, Host &host );

	// Before Start. Two names are NicJK's own: NICJK_AIM (a number of units) lets what a cutscene sends to fixed places far ahead of the caster go
	// to the target, that far around it at most, and turns bolts that stand out from him that way too; NICJK_BACK lets the arcs from the caster to
	// the target run back to him.
	void SetParam( const std::string &name, const std::string &value );
	const char *Param( const char *name ) const;		// NULL when it was not given
	void Start();
	void Stop();
	void Advance( ticks_t dt );

	bool Done() const { return done; }
	bool Overrun() const { return overrun; }			// the effect sent itself more events than allowed and was ended
	ticks_t Now() const { return now; }
	bool Running( int node ) const { return parts[node].running; }
	const Frame &Where( int node ) const { return parts[node].frame; }
	const Vec3 &Size( int node ) const { return parts[node].size; }			// its scale, with that of what it hangs on
	float Fade( int node ) const { return parts[node].fade; }				// what the faders have done to it
	bool Spans() const;									// something goes from the caster to the target or back
	bool Target( int node, Frame &out ) const { return Resolve( node, g.nodes[node].FindRef( "_fxTargetName" ), "_fxTargetBoneName", out ); }
	ticks_t Since( int node ) const { return parts[node].started; }
	const Graph &GetGraph() const { return g; }

	std::vector<TraceEntry> *trace;

private:
	enum What { W_STOP, W_START, W_TIMEOUT, W_TICK, W_SPENT, W_APEX, W_ARRIVED };
	struct Pending {
		ticks_t		at;
		uint64_t	order;
		int			node;
		What		what;
		uint32_t	run;					// timers belong to one run of a part
	};
	struct Later { bool operator()( const Pending &a, const Pending &b ) const; };
	struct Part {
		bool		running, moving, flown;	// flown: it has reached its target and stays with it
		uint32_t	placed;					// the round in which its place was last worked out
		uint32_t	run;
		ticks_t		started;
		Frame		frame;
		float		speed, tolerance;
		Vec3		legFrom, legTo;			// a straight piece of a mover's way; positions are taken from its start, not added up
		ticks_t		legStart;
		bool		leg, carried;			// carried: it hangs on the side that it flies to, and goes along with it
		std::vector<int> onStart, onStop;	// who listens, for starting and for stopping
		Vec3		offset, turn, scale;	// its own, in the space of what it hangs on; transformers change them
		Frame		base;					// what it hangs on, or where it began
		Frame		unturned;				// its frame before its own definition turns it
		Vec3		size, baseSize;
		float		fade;
		int			hang;					// the attacher that holds it now instead of its own field, or -1
		const Ref	*attach, *from, *target;	// its own fields, looked up once
		float		influence;				// how much the scale of what it hangs on moves it
		bool		facing, fresh;			// fresh: started at this very moment, its place may still be put right
		bool		pinned;					// a transformer or an arc gives its place in the world
		Vec3		pin;
		bool		along;					// an arc turns it: its z axis has the direction way
		Vec3		way;
		Part() : running( false ), moving( false ), flown( false ), placed( 0 ), run( 0 ), started( 0 ), speed( 0 ), tolerance( 0 ), legStart( 0 ), leg( false ), carried( false ),
			scale( 1, 1, 1 ), size( 1, 1, 1 ), baseSize( 1, 1, 1 ), fade( 1 ), hang( -1 ), attach( NULL ), from( NULL ), target( NULL ), influence( 1 ), facing( false ), fresh( false ), pinned( false ),
			along( false ) {}
	};
	struct Change {							// a transformer, an arc or a fader at work
		int			node, asset;
		ticks_t		length;
		int			passes;
		bool		back;					// every second pass runs backwards
		struct Channel {
			char	mode;					// 0: none, 'o': adds an offset, 'a': goes from one value to another
			Vec3	from, to, added;
			char	there[3], home[3];		// the curves of the three axes, forwards and backwards
		} channel[4];						// place, turn, scale, fade
		bool		world, tangent;			// between two places of the world; turned along the way
		Vec3		start;
		float		arc;
	};

	const Graph			&g;
	Host				&host;
	std::vector<Part>	parts;
	std::vector<Pending> queue;				// a heap
	std::vector< std::pair<std::string, std::string> > params;
	std::vector<int>	movers;
	std::vector<Change>	changes;
	ticks_t				now;
	uint64_t			order;
	bool				done, overrun, ending, unsettled, turning;		// turning: a part is turned by its own definition
	uint32_t			round;

	void Push( ticks_t at, int node, What what );
	void Fire( int node, Event e );
	void StartPart( int node );
	void StopPart( int node );
	void End();
	bool Allowed( const Node &n ) const;
	bool Resolve( int node, const Ref *r, const char *boneField, Frame &out, Vec3 *size = NULL ) const;
	bool MoverTarget( int node, Vec3 &out ) const;
	bool Leg( int node );
	void Place( int node, bool first );
	void Aim( int node );
	void Locate( int node, bool first );
	void Hang( int node, bool keep );
	void Begin( int node );
	bool Apply( Change &c );
	void Update();
	void PlaceAll();
	void Settle();
	void PlaceTree( int node, int depth );
	int Pick( int node, const Ref &r ) const;
	int Root( int node, const Ref *r ) const;
	bool Oneself( int node ) const;
	void Move();
	void Note( int node, TraceWhat what, Event e );

	Effect( const Effect & );
	Effect &operator=( const Effect & );
};

// ---------------------------------------------------------------- values and particle definitions
class Random {								// small and repeatable; every particle and every field has its own number
public:
	explicit Random( uint32_t seed ) : s( seed * 2654435761u + 0x9E3779B9u ) {}
	uint32_t Next() {
		s += 0x9E3779B9u;
		uint32_t z = s;
		z = ( z ^ z >> 16 ) * 0x85EBCA6Bu;
		z = ( z ^ z >> 13 ) * 0xC2B2AE35u;
		return z ^ z >> 16;
	}
	float Unit() { return ( Next() >> 8 ) * ( 1.0f / 16777216.0f ); }		// 0 <= x < 1
	float Gauss();
private:
	uint32_t s;
};

struct Range {								// a number, or <low,high,spread,centre>
	float	v[4];
	bool	random;
	Range() : random( false ) { v[0] = v[1] = v[2] = v[3] = 0; }
	float Pick( Random &r ) const;
};

class Value {								// a number, vector, colour or curve of a .prt or .fxspec
public:
	Value() : count( 0 ), end( 'O' ), seconds( 0 ), curve( false ), nested( false ), random( false ) {}
	bool Parse( const char *raw, std::string *error );		// an empty text is allowed and leaves the value unset
	bool Set() const { return curve ? !keys.empty() : count > 0; }
	bool Moves() const { return curve; }
	bool HasRandom() const { return random; }
	float Seconds() const { return curve ? seconds : 0; }	// how long a curve with a length of its own runs
	bool Repeats() const { return curve && end != 'O'; }	// begins again, or runs back, after its end
	void Stretch() { seconds = 0; }							// for a curve over a length: a duration in it counts for nothing
	// n numbers at this age. The same seed gives the same random picks at every age. False when the value is not set.
	bool Eval( float age, float life, uint32_t seed, float *out, int n ) const;
	float Num( float age, float life, uint32_t seed, float otherwise ) const;
	float Most() const;										// the largest first number it can give; 0 when it is not set
	bool Dark() const;										// a colour that is black at every age

private:
	struct Key {
		float	t;
		char	mode;						// how to get from this key to the next: L I S O H T
		int		at;							// index into parts or, for a curve of curves, into inner
	};
	int					count;				// how many numbers a part has: 1, 3 or 4
	std::vector<Range>	parts;
	std::vector<Key>	keys;
	std::vector<Value>	inner;
	char				end;				// O once, L loop, P back and forth
	float				seconds;			// the curve's own length; 0 = the life of the particle
	bool				curve, nested, random;

	struct Reader;
	bool ReadPart( Reader &r, int depth );
	bool ReadCurve( Reader &r, int depth );
	bool At( float x, uint32_t seed, float *out, int n ) const;
	float Time( float age, float life ) const;
	void PartAt( int at, uint32_t seed, float *out, int n ) const;
};

enum PrtType { PT_EMITTER, PT_BILLBOARD, PT_MODEL, PT_EFFECT, PT_DUMMY };
enum Shape { SH_POINT, SH_BOX, SH_CYLINDER, SH_ELLIPSOID, SH_SPRAY, SH_CAPSULE };
enum Facing { FA_CAMERA, FA_FIXED, FA_FLAT, FA_X, FA_Y, FA_Z, FA_FLIGHT };
enum Blend { BL_ZERO, BL_ONE, BL_SRCCOLOR, BL_INVSRCCOLOR, BL_SRCALPHA, BL_INVSRCALPHA, BL_DESTALPHA, BL_INVDESTALPHA, BL_DESTCOLOR, BL_INVDESTCOLOR };
enum Bloom { BM_NONE, BM_LOW, BM_MEDIUM, BM_HIGH, BM_FULLBASE_MEDIUM, BM_GLOWONLY };

static const float MAX_TRAIL = 10;			// seconds that a piece of a ribbon can last

enum { WEAPON_COLORS = 7 };
int WeaponColor( const char *name );		// "RED" and so on, the values of the parameter WEAPONCOLOR; -1 when it is none of them

struct Prt {								// one .prt file
	std::string	path;
	PrtType		type;
	std::string	emit, texture, model, effect;		// canonical paths
	// emitter
	Value		life, frequency, velocity, radius, box, ellipsoid, capsule, height, posRadius, negRadius, shell, spray;
	int			number, maxActive;
	float		perMeter, updates;			// updates: how often per second at most
	Shape		shape;
	bool		linked, subFrame, runUp, momentum, alignNormal;
	Value		rotation2d, rotation3d;		// degrees at birth: of its particles, or of the part when it emits nothing
	// particle
	Value		trajectory, motion, drag, buoyancy, spin2d, spin3d;		// spin: radians per second; an emitter turns itself with it
	bool		localSpin;					// an emitter turns about its own axes as they were turned at its start
	Value		size, scaleX, scaleY, pivotU, pivotV, scale3d, uniform3d, color, hue;
	bool		untinted;					// its colour is black at every age: only the alpha counts (93 of the 896 mesh particles, rings, swirls and rocks among them)
	bool		adds;						// a model that is added to what is behind it, whatever its material says when that has no AlphaMode
	bool		resize, rescale, useHue, twoSided, ignoreFog, sort, trail, soft;
	bool		childEmitter;				// each of its particles carries the emitter that emit names
	Value		weapon[WEAPON_COLORS];		// its colour by that of the caster's weapon; none is set when it does not take part
	Facing		facing;
	bool		ahead;						// its y axis points where it flies (a model, or a picture that does not turn to the camera)
	Blend		src, dst;
	Bloom		bloom;
	int			across, down, startFrame, direction;
	int			sheet;						// which quarters of a 2x2 sheet it may show, or 0: bits count down the left column, then the right one
	Value		trailEdge[2][2];			// two edge points of the ribbon and of a second one, in the particle's own directions
	Value		trailColor[4];				// the old end at both edges, then the new end
	Value		trailDecay;					// how long a piece of it lasts
	float		trailSeconds, trailStep;	// the most that this can be; the least time between two pieces
	Value		trailTint, trailLength;		// over the life of the particle: a colour for all of it, a factor for its length
	float		trailMost;					// the largest factor
	int			trails;						// 0, 1 or 2 ribbons
	std::string	trailMaterial;
	float		frameSeconds, depthBias, blur, nearDist, farDist, nearFade, farFade, softDepth, softSharp;
	std::string	material;					// see MaterialKey; empty when it draws nothing itself
	std::string	softMaterial;				// the same for a renderer that fades it where it meets a surface; empty when it is not soft
	std::string	erodeMaterial;				// the same for a renderer that can dissolve it with a second picture; empty when it is not dissolved
	Value		erode;						// over its life: up to which brightness of the second picture it is gone
	int			id;							// its place in the library; free for the host to hang its material on
	std::vector<std::string> problems;
	Prt();
	bool Parse( const char *text, size_t len, std::string &error );
};

// The archives' spelling of a path: lower case, one leading slash, no "/resources". Empty when it could leave them.
std::string CanonicalPath( const std::string &raw );
std::string ParticlePath( const std::string &raw );
std::string EffectPath( const std::string &raw );
std::string TexturePath( const std::string &raw );

// The archives know a file only by this hash of its path (Bob Jenkins' lookup3), so installed files are named by it as well.
uint64_t PathKey( const std::string &canonical );
std::string KeyText( uint64_t key );						// 16 hexadecimal digits

// The name of the texture that has its hue ramp baked in: 16 digits. tools/swtorfx/pack.py makes the same names.
std::string MaterialKey( const std::string &texture, const std::string &hue, Blend src, Blend dst, bool glow, bool twoSided );
struct Node;
std::string ImageKey( const std::string &texture, const std::string &hue );
bool ProjectorLayers( const Node &n, std::string texture[2], std::string hue[2] );	// "" for a layer it does not have
std::string ZapMaterial( const Node &n );					// of a lightning part

class Files {
public:
	virtual ~Files() {}
	virtual bool Read( const std::string &path, std::string &out ) = 0;		// a canonical path
};

class Library {								// every definition is read once; missing ones are remembered
public:
	explicit Library( Files &f );
	~Library();
	const Prt *Particle( const std::string &raw );			// NULL when missing or damaged
	const Graph *Spec( const std::string &raw );
	const std::vector<Prt *> &Particles() const { return prts; }
	std::vector<std::string> problems;
private:
	Files					&files;
	std::vector<Prt *>		prts;
	std::vector<Graph *>	graphs;
	struct Names;
	Names					*names;
	Library( const Library & );
	Library &operator=( const Library & );
};

// ---------------------------------------------------------------- what to draw
enum { FEW = 4 };

struct Sprite {
	const Prt	*def;
	Vec3		pos;
	Vec3		right, up;					// unit directions, for sprites that do not face the camera
	Vec3		axis;						// the axis it turns about, or its flight direction
	Facing		facing;
	float		width, height, roll;		// whole width and height; roll in radians
	float		pivotU, pivotV;				// how far the middle is moved, in whole widths and heights
	float		color[4];
	int			cell0, cell1;				// flipbook cells, row by row, and how far cell1 has faded in
	float		blend;
	float		erode;						// how far the second picture has dissolved it, below 0 = it has none
	int			order;
	bool		few;						// its emitter has at most FEW at once: a flash, a glow, an icon. These are never left out
	int			node;						// the part of the effect that was started: also for what its particles carry
};

struct Mesh {								// a model: a part of the effect or a particle
	const Prt	*def;						// NULL for a part
	const char	*model;						// as the source names it
	Frame		at;
	float		scale[3], color[4];
	int			order;
	bool		adds;						// is light: its particle adds itself to what is behind it
	int			node;						// the part of the effect that was started: also for what its particles carry
};

// What a model looks like (swfx_model.cpp).
struct Model {
	enum { RAMP = 33, GRID = 32 };
	enum { M_HIDE = 1, M_SHOW = 2, M_TINT = 4, M_ALPHA = 8 };	// colour * (1 - a), colour * a, colour * colour, alpha * a
	struct Mask { int layer, how; };
	struct Layer {							// one texture, drawn over the ones before it
		std::string	material;				// its shader; empty = it only changes others
		bool		warped;					// there is a second one, material + "_w", whose texture is bent at each pixel (q3map_nicWarp)
		bool		solid;					// and one that is added, material + "_a"
		int			uv;						// which coordinates it uses
		std::vector<Mask> masks;			// what other layers do to this one
		float		tile[2], offset[2], pivot[2], angle, turn, scroll[2];		// radians and seconds
		float		hue[2][4];				// its colour from the front and from the side, by the ramp
		std::vector<unsigned char> grid;	// a small picture of it, for the masks of others
		void At( float u, float v, float rgba[4] ) const;
	};
	struct Motion {							// where a layer's texture is at a moment
		float m[6];
		Motion( const Layer &l, double seconds );
		void Of( const float *uv, float *out ) const { out[0] = uv[0] * m[0] + uv[1] * m[1] + m[2]; out[1] = uv[0] * m[3] + uv[1] * m[4] + m[5]; }
	};
	struct Surface {
		bool	lit, two, light;			// takes the map's light; seen from behind; is light itself, so it fades by its colour
		float	ramp[RAMP];				// by the cosine between the normal and the way to the eye
		std::vector<float>			pos, normal, uv[3];		// SWTOR's axes and units
		std::vector<unsigned short>	tris;
		std::vector<Layer>			layers;
		float Slope( float facing ) const;
	};
	std::vector<Surface> surfaces;
	static bool Read( const std::string &data, Model &out, std::string &error );
};

struct Strip {								// a lightning arc
	int			node;
	std::string	material;
	Bloom		bloom;
	bool		alphaBlend;
	int			cell, cells;				// the column of an animated texture; the arc runs along the picture's height
	struct Point {
		Vec3	pos;
		float	width, along, color[4];		// along: the place on the picture's height, repeating
	};
	std::vector<Point> points;
};

struct Ribbon {								// what a particle leaves behind; the picture's left side is its old end
	const Prt	*def;
	struct Point {
		Vec3	a, b;						// the two edges: top and bottom of the picture
		float	s, colorA[4], colorB[4];
	};
	std::vector<Point> points;				// from the particle backwards
	int			order;
	bool		few;						// as in Sprite
	int			node;						// the part of the effect that was started: also for what its particles carry
};
struct Lamp {
	Vec3	pos;
	float	color[3], range;
	int		node;
};

void SmallAt( const unsigned char *grid, float u, float v, float rgba[4] );

typedef std::vector<Vec3> Poly;
void Chop( const Poly &in, const Vec3 &axis, float at, float sign, Poly &out );

struct Small {								// a picture made small, to be looked up at the corners of what is drawn
	float			detail;					// 0 to 1: how much was lost by that
	unsigned char	grid[Model::GRID * Model::GRID * 4];
	bool Read( const std::string &data );
};

/*
A projector at a moment: one or two pictures thrown along the z axis of a box onto what is inside it.
The way the layers are worked out is that of the client's shader; what is not known is whether its blending uses the strength once
or twice, here it is once.
*/
struct Spot {								// a point of a surface
	Vec3	p, normal, toEye;
	Vec3	rest, restNormal;				// on a figure in the pose its model is kept in; elsewhere the same as p and normal
	float	st[2];							// where it is on the figure's own pictures
	Spot() { st[0] = st[1] = 0; }
	Spot( const Vec3 &at, const Vec3 &n, const Vec3 &eye ) : p( at ), normal( n ), toEye( eye ), rest( at ), restNormal( n ) { st[0] = st[1] = 0; }
};

struct Shine {
	enum { CELLS = 16 };
	enum { WORLD = 1, CASTER = 2, TARGET = 4, OTHERS = 8, MODELS = 16 };
	struct Layer {
		std::string	material, image;			// its shader; the name of its small picture
		Frame		at;
		Vec3		half;						// half the widths of its box
		float		color[4], tile[2], scroll[2];
		float		start, stop;				// cosines between which it fades on slopes
		float		facing, edge;				// how strong it is seen from the front and from the side
		// How the picture lies: 'p' along the z axis; 'c' from three sides at once, weighted by the normal; 's' the same on the figure at rest, so that
		// it moves with the skin; 'u' as the figure's own pictures
		char		shape;
		int Planes() const { return shape == 'c' || shape == 's' ? 3 : 1; }
		void At( const Spot &x, int plane, bool twoSided, float uv[2], float rgba[4] ) const;
		void Look( const Small &small, const Spot &x, bool twoSided, float rgba[4] ) const;
	} layer[2];
	int		id, layers, onto, order;			// id: the same for one projector as long as it shines
	char	join;								// how the second layer comes to the first: 'a' added, 'm' multiplied, 'b' over it
	bool	additive, two;
	Frame	at;									// a box that holds both layers however they turn inside it
	Vec3	reach;
	int		node;

	int Passes( const Small *const small[2] ) const;
	int Drawn( int pass, const Small *const small[2], int *plane = NULL ) const;
	// other: what the layer that is not drawn itself gives here. It is the same in all passes: other[0] < 0 before the first one that asks for it
	bool At( int pass, const Small *const small[2], const Spot &x, float uv[2], float rgba[4], float other[4] = NULL ) const;
	bool Holds( const Vec3 &p ) const;			// false: nothing of it can be seen here
	void Cut( const Vec3 *points, int count, std::vector<Vec3> &out, std::vector<int> &counts ) const;
};

struct DrawList {
	std::vector<Sprite>	sprites;
	std::vector<Strip>	strips;
	std::vector<Mesh>	meshes;
	std::vector<Ribbon>	ribbons;
	std::vector<Lamp>	lamps;
	std::vector<Shine>	shines;
	void Clear() { shines.clear(); sprites.clear(); strips.clear(); ribbons.clear(); meshes.clear(); lamps.clear(); }
};

/*
Numbers the files do not give. None is measured in the game yet; they are here so that a test can change them.
gravity: 9.8 m/s2 at 10 m per unit. dragRate: speed is lost as exp( -drag * dragRate * t ).
*/
struct Tuning {
	float	gravity, dragRate, metersPerUnit;
	Tuning() : gravity( 0.98f ), dragRate( 10 ), metersPerUnit( 10 ) {}
};

struct Limits {
	int		particles, emitters, effects;	// particles: for billboards; what is a cue or carries something always has the default
	float	share;							// of the births of billboards that are kept, with the same exceptions
	Limits() : particles( 4096 ), emitters( 512 ), effects( 32 ), share( 1 ) {}
};

// An effect with everything it shows: particles, lightning, lights and the effects that it starts itself.
struct Noise {								// a sound part: what the packages call an event, not a file
	uint32_t	id;
	const char	*events;					// "Play_x" or "Play_x,Stop_x": with a second one it is cut when the part stops
	Vec3		pos;
	float		age;						// seconds since it began
	bool		fresh, on;					// fresh: not reported before; on: not stopped yet
	int			node;
	ticks_t		begin;
};

class Instance : private Host {
public:
	Instance( const Graph &graph, Library &lib, Host &outer, uint32_t seed, int depth = 0 );
	~Instance();
	Effect &Run() { return effect; }
	void Start();
	void Stop() { effect.Stop(); }
	void Kill();							// at once, with all its particles
	void Advance( ticks_t dt );
	void Draw( DrawList &out ) const;
	void Sounds( std::vector<Noise> &out );	// those that play and those that began since the last call; adds to out
	bool Done() const;						// ended, and nothing of it is left to see
	int Particles() const;
	int Dropped() const { return dropped; }
	Tuning		tuning;
	Limits		limits;

private:
	struct Bit;
	struct Child;
	struct Source;
	struct Arc;
	struct Shown;
	struct Thrower;
	Library				&lib;
	Host				&outer;
	uint32_t			seed, births;
	int					depth, dropped, weapon;		// weapon: the colour of the caster's weapon, or -1
	Effect				effect;
	std::vector<Source *> sources;
	std::vector<Arc *>	arcs;
	std::vector<Shown *> models;
	std::vector<Thrower *> throwers;
	std::vector<Child *> children;
	std::vector<Noise>	noises;
	uint32_t			noiseCount;
	ticks_t				last;
	struct Turner {							// an emitter or a dummy that its .prt turns
		const Prt	*def;					// NULL when it does not
		bool		known;
		uint32_t	id;						// the choice among random values
		int			steps;					// of a spin that changes: so many steps are summed up in degrees
		Vec3		degrees;
		Turner() : def( NULL ), known( false ), id( 0 ), steps( 0 ) {}
		void Set( const Prt *p );
		Frame At( uint32_t choice, ticks_t age );
	};
	std::vector<Turner>	turners;				// by node

	bool Place( bool target, const char *bone, Frame &out ) { return outer.Place( target, bone, out ); }
	void PartStarted( int node );
	void PartStopped( int node );
	void PartPlaced( int node );
	bool Turned( int node, ticks_t age, Frame &turn );
	Source *AddSource( int node, const Prt *def, const Frame &at, ticks_t when, int level );
	Source *FindSource( uint32_t id ) const;
	void Carry( Source &s, ticks_t when );
	void Follow( Child &c, ticks_t to ) const;
	void Begin( Source &s );
	float Gap( const Source &s ) const;
	void SizeUp( Source &s ) const;
	bool Birth( Source &s, ticks_t when, const Frame &at, const Vec3 &speed );
	void Step( Source &s, ticks_t from, ticks_t to );
	void Fly( Source &s, Bit &b, ticks_t to );
	void Live( Source &s, ticks_t to );
	void DrawRibbon( const Source &s, const Bit &b, bool alive, DrawList &out ) const;
	bool Over( const Source &s ) const;
	void Rebuild( Arc &a );
	void DrawArc( const Arc &a, DrawList &out ) const;
	Thrower *NewThrower( int node );
	void DrawThrower( const Thrower &t, DrawList &out ) const;
	Instance( const Instance & );
	Instance &operator=( const Instance & );
};

} // namespace swfx
