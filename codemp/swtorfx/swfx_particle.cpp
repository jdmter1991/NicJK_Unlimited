// What a running effect shows: emitters and their particles, lightning arcs, lights and inner effects. See swfx.h.
#include "swfx.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace swfx {

static const int	MAX_DEPTH = 4;				// effects that start effects
static const int	MAX_LEVEL = 4;				// emitters that emit emitters
static const int	MAX_BIRTHS_PER_STEP = 512;
static const float	RUN_UP_LIMIT = 10;
static const float	ONCE = 900;					// an emission interval this long means "once"
static const int	MAX_CONTROL = 64;
static const int	MIN_ARC_POINTS = 17, MAX_ARC_POINTS = 128;
static const int	MAX_PIECES = 96;			// of a ribbon that a part makes longer; 48 are enough for its own length
static const float	RAD = 3.14159265358979f / 180.0f;

static Vec3 Add( const Vec3 &a, const Vec3 &b ) { return Vec3( a.x + b.x, a.y + b.y, a.z + b.z ); }
static Vec3 Sub( const Vec3 &a, const Vec3 &b ) { return Vec3( a.x - b.x, a.y - b.y, a.z - b.z ); }
static Vec3 Mul( const Vec3 &a, float k ) { return Vec3( a.x * k, a.y * k, a.z * k ); }
static Vec3 Each( const Vec3 &a, const Vec3 &b ) { return Vec3( a.x * b.x, a.y * b.y, a.z * b.z ); }
static float Dot( const Vec3 &a, const Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float Len( const Vec3 &a ) { return sqrtf( Dot( a, a ) ); }
static Vec3 Cross( const Vec3 &a, const Vec3 &b ) { return Vec3( a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x ); }
static Vec3 Unit( const Vec3 &a, const Vec3 &otherwise ) { float l = Len( a ); return l > 1e-9f ? Mul( a, 1 / l ) : otherwise; }
static Vec3 Turn( const Frame &f, const Vec3 &v ) { return Add( Add( Mul( f.ax, v.x ), Mul( f.ay, v.y ) ), Mul( f.az, v.z ) ); }
static Vec3 Lerp( const Vec3 &a, const Vec3 &b, float k ) { return Add( a, Mul( Sub( b, a ), k ) ); }
static float Sec( ticks_t t ) { return (float)( (double)t / TICKS_PER_SECOND ); }
static uint32_t Mix( uint32_t a, uint32_t b ) { Random r( a ^ ( b * 0x9E3779B1u ) ); return r.Next(); }

static bool Vec( const Value &v, float age, float life, uint32_t seed, Vec3 &out ) {
	float f[3];
	if ( !v.Eval( age, life, seed, f, 3 ) ) {
		return false;
	}
	out = Vec3( f[0], f[1], f[2] );
	return true;
}

static Vec3 InBall( Random &r ) {
	for ( int i = 0; i < 16; i++ ) {
		Vec3 v( r.Unit() * 2 - 1, r.Unit() * 2 - 1, r.Unit() * 2 - 1 );
		if ( Dot( v, v ) <= 1 ) return v;
	}
	return Vec3();
}

// Every field has its own number, so that a particle's size and speed are not tied to each other.
enum Field { F_LIFE = 1, F_SPEED, F_ROLL, F_SPIN, F_TURN, F_SIZE, F_SX, F_SY, F_PU, F_PV, F_COLOR, F_TRAJ, F_MOTION, F_DRAG, F_BUOY, F_FRAME, F_PLACE,
	F_FREQ, F_SHAPE, F_SCALE, F_UNIFORM, F_SPIN3,
	F_TRAIL,									// the first of nine: a ribbon's length, four edges, four colours
	F_WEAPON = F_TRAIL + 9,
	F_ERODE = F_WEAPON + 16, F_AIM };

// The speed that its file adds at an age, which drag does not take: a Trajectory that changes, and Motion. In the directions it was born with.
static bool Driven( const Prt *w, float age, float life, uint32_t seed, Vec3 &v ) {
	Vec3		m;
	const bool	drives = w->trajectory.Moves() && Vec( w->trajectory, age, life, Mix( seed, F_TRAJ ), v );
	if ( !Vec( w->motion, age, life, Mix( seed, F_MOTION ), m ) ) return drives;
	v = drives ? Add( v, m ) : m;
	return true;
}

struct Instance::Bit {
	Vec3		pos, vel;						// in the emitter's space when it is linked, else in the world
	Frame		at;								// where it was born: for sprites and models that keep their direction
	Vec3		space, size;					// the emitter's scale at that time; a linked particle has its present one
	ticks_t		born, last;
	float		life;
	uint32_t	seed;
	float		roll, spin;
	Vec3		turn, spin3;
	Vec3		way;							// where it flew last, in the space of vel: vel and what Driven adds
	uint32_t	child;							// the emitter that it carries, or 0
	struct Piece { ticks_t at; Vec3 pos; Frame f; };
	std::vector<Piece> path;					// oldest first, for the ribbon
	Vec3 Where( const Source &s, const Frame &on ) const;
	Piece Here( const Source &s ) const;
	bool Shorten( ticks_t now, float seconds );
};

// An effect that a particle starts: the particle's place is its caster, and its target too unless something in it goes from one to the other
// (inferred: docs/swtorfx.md).
struct Instance::Child {
	struct Anchor : public Host {
		Host	&outer;
		Frame	f;
		bool	spans;
		Anchor( Host &h, const Frame &at ) : outer( h ), f( at ), spans( false ) {}
		bool Place( bool target, const char *bone, Frame &o ) {
			if ( target && spans ) return outer.Place( true, bone, o );
			o = f;
			return true;
		}
	private:
		Anchor &operator=( const Anchor & );
	};
	Anchor		anchor;
	Instance	run;
	uint32_t	from;							// the emitter that its particle goes along with, or 0
	Vec3		pos, vel;						// of the particle at its birth, as in Bit
	ticks_t		born, end;						// end: when the particle dies; 0 = it lives as long as its effect
	int			node;							// the part that its particle belongs to
	Child( const Graph &g, Library &l, Host &h, const Frame &at, uint32_t seed, int depth ) : anchor( h, at ), run( g, l, anchor, seed, depth ), from( 0 ), born( 0 ), end( 0 ), node( -1 ) {
		anchor.spans = run.Run().Spans();
	}
};

struct Instance::Source {
	uint32_t	id, on;							// its number; on: the one among whose particles it began, when they carry emitters
	bool		carried;						// a particle takes it along
	Frame		aim;							// where that particle is now, or where the emitter began that an emitter emitted
	Turner		turner;							// of these two; a part is turned as a part
	int			node;							// the part it belongs to, or -1 for one that began with a particle
	int			part;							// the same, or that of the particle
	int			order;							// fixed when the source starts, shared by its particles and trails
	const Prt	*def, *what;					// the emitter and what it emits; def is NULL when the part names a particle itself
	Frame		at;								// at the end of the last step
	ticks_t		start, begin, last, end;		// begin: before its start when it runs up; end: when it stopped emitting
	double		next;							// seconds since begin of the next emission
	// Where its own clock begins, for its curves: a run-up lies before its LifeSpan and has the values of its beginning; one without a LifeSpan has been running all the time.
	ticks_t Zero() const { return life > 0 ? start : begin; }
	float		life, travel;
	bool		stopped, once, begun, uniform;
	uint32_t	seed, emissions;
	int			level;
	Vec3		space, size;					// the scale of its part: for the ways of its particles and for the particles themselves
	float		influence, lifeScale;
	float		trailScale, trailKeep, trailStep;	// of the ribbons: what the part makes of their length, the most seconds, the time between two pieces
	void Trail( float scale );
	void HandOn( Source &to ) const;
	bool Linked() const { return def ? def->linked : true; }
	bool Few() const {							// never more than FEW particles at once
		return !def || def->maxActive <= FEW || ( def->number <= FEW && def->perMeter <= 0 && !def->frequency.Moves() && !def->frequency.HasRandom() && def->frequency.Num( 0, 1, 0, 0 ) >= ONCE );
	}
	Value		tint;
	std::vector<Bit> bits, gone;				// gone: dead, but their ribbons are still fading
};

struct Instance::Shown {						// a model that is a part of the effect
	int			node, order;
	bool		stopped;
	ticks_t		begin, end;
	std::string	model;
	Value		color;
	float		in, out;						// seconds of fading
	char		inCurve, outCurve;
};

struct Instance::Thrower {						// a projector
	int			node;
	bool		stopped;
	ticks_t		begin, end;
	Value		in, out;						// its fading, 0 to 1
	Shine		shine;							// what does not change
	Frame		box;							// where it came to rest: the map is cut for this
	bool		round;							// it has turned about its own axis since
	struct Layer { Value color, power, turn, degrees, scale, place, facing, edge; float rate[2]; bool turns; } layer[2];
};

struct Instance::Arc {
	int			node;
	bool		stopped;
	float		age, sinceBuild, rebuild;
	uint32_t	seed, builds;
	float		minWidth, maxWidth, uv, tension;
	float		gap;							// between two control points
	Value		shape, widthAmt, heightAmt, depthAmt, spacing, recreate, rise, spin, travel, profile, randomWidth, scroll, lengthColor, rampStart, rampRange, dynamicColor;
	float		minRadius, maxRadius, period, tessellation, tile, frameSeconds;
	bool		animated, randomUV, alphaBlend;
	bool		recolor;						// its colour begins anew with every new set of control points
	std::string	material;
	Bloom		bloom;
	// Where on a curve over its length a point is. One that runs once is stretched over all of it, one that repeats has a length of its own.
	float Place( const Value &v, float t, float len ) const { return v.Repeats() && period > 0 ? t * len / period : t; }
};

static float FieldNum( const Node &n, const char *field, float otherwise ) {
	const char *s = n.Value( field );
	Value v;
	if ( !s || !v.Parse( s, NULL ) ) {
		return otherwise;
	}
	return v.Num( 0, 1, 0, otherwise );
}
static float FieldSeconds( const Node &n, const char *field ) {
	const char *s = n.Value( field );
	ticks_t t = 0;
	return s && ParseTicks( s, t ) && t > 0 ? Sec( t ) : 0;
}
static bool FieldTrue( const Node &n, const char *field ) {
	const char *s = n.Value( field );
	return s && ( *s == 't' || *s == 'T' );
}

// ---------------------------------------------------------------- life of an instance
Instance::Instance( const Graph &graph, Library &l, Host &host, uint32_t s, int d ) : lib( l ), outer( host ), seed( s ), births( 0 ), depth( d ), dropped( 0 ), weapon( -1 ),
	effect( graph, *this ), noiseCount( 0 ), last( 0 ), turners( graph.nodes.size() ) {}

Instance::~Instance() {
	Kill();
}

void Instance::Kill() {
	for ( size_t i = 0; i < sources.size(); i++ ) delete sources[i];
	for ( size_t i = 0; i < arcs.size(); i++ ) delete arcs[i];
	for ( size_t i = 0; i < children.size(); i++ ) delete children[i];
	for ( size_t i = 0; i < models.size(); i++ ) delete models[i];
	models.clear();
	for ( size_t i = 0; i < throwers.size(); i++ ) delete throwers[i];
	throwers.clear();
	sources.clear();
	arcs.clear();
	children.clear();
	noises.clear();
}

void Instance::Start() {
	Kill();
	last = 0;
	births = 0;
	turners.assign( turners.size(), Turner() );
	weapon = WeaponColor( effect.Param( "WEAPONCOLOR" ) );
	effect.Start();
}

int Instance::Particles() const {
	int n = 0;
	for ( size_t i = 0; i < sources.size(); i++ ) n += (int)sources[i]->bits.size();
	for ( size_t i = 0; i < children.size(); i++ ) n += children[i]->run.Particles();
	return n;
}

bool Instance::Done() const {
	return effect.Done() && sources.empty() && arcs.empty() && models.empty() && throwers.empty() && children.empty();
}

Instance::Source *Instance::AddSource( int node, const Prt *def, const Frame &at, ticks_t when, int level ) {
	if ( (int)sources.size() >= limits.emitters ) {
		dropped++;
		return NULL;
	}
	const Prt *what = def;
	if ( def->type == PT_EMITTER ) {
		what = def->emit.empty() ? NULL : lib.Particle( def->emit );
		if ( !what ) return NULL;
	} else if ( def->type == PT_DUMMY ) {
		return NULL;
	}
	Source *s = new Source;
	s->on = 0;
	s->carried = false;
	s->node = node;
	s->order = node >= 0 ? (int)FieldNum( effect.GetGraph().nodes[node], "_fxDrawOrder", 0 ) : 0;
	s->def = def->type == PT_EMITTER ? def : NULL;
	s->what = what;
	s->at = s->aim = at;
	if ( node < 0 ) s->turner.Set( s->def );
	s->start = s->begin = s->last = when;
	s->end = 0;
	s->next = 0;
	s->travel = 0;
	s->stopped = s->begun = s->uniform = false;
	s->seed = Mix( seed, ++births );
	s->id = births;
	s->emissions = 0;
	s->level = level;
	s->part = node;
	s->space = s->size = Vec3( 1, 1, 1 );
	s->influence = s->lifeScale = 1;
	s->Trail( 1 );
	s->life = s->def ? s->def->life.Num( 0, 1, Mix( s->seed, F_LIFE ), 0 ) : 0;
	s->once = !s->def;
	if ( node >= 0 ) {
		const Node &n = effect.GetGraph().nodes[node];
		s->influence = FieldNum( n, "_fxParticleScaleInfluence", 1 );
		s->uniform = FieldTrue( n, "_fxUniformParticleScale" );
		s->lifeScale = FieldNum( n, "_fxParticleLifeSpanModifier", 1 );
		if ( s->lifeScale <= 0 ) s->lifeScale = 1;
		s->Trail( FieldNum( n, "_fxTrailDecayModifier", 1 ) );
		s->tint.Parse( n.Value( "_fxTintColor" ), NULL );
	}
	sources.push_back( s );
	return s;
}

// A part can make ribbons longer or shorter, up to the longest that there are.
void Instance::Source::Trail( float scale ) {
	trailScale = std::max( 0.0f, scale );
	if ( trailScale > 1 && what->trailSeconds * trailScale > MAX_TRAIL ) trailScale = std::max( 1.0f, MAX_TRAIL / what->trailSeconds );
	trailKeep = what->trailSeconds * what->trailMost * trailScale;
	trailStep = std::max( what->trailStep, trailKeep / MAX_PIECES );
}

// What an emitter that begins with one of its particles takes over.
void Instance::Source::HandOn( Source &to ) const {
	to.part = part;
	to.space = space;
	to.size = size;
	to.lifeScale = lifeScale;
	to.Trail( trailScale );
	to.tint = tint;
}

// They stand in the order of their numbers.
Instance::Source *Instance::FindSource( uint32_t id ) const {
	size_t a = 0, b = sources.size();
	while ( a < b ) {
		const size_t middle = ( a + b ) / 2;
		if ( sources[middle]->id < id ) a = middle + 1;
		else b = middle;
	}
	return a < sources.size() && sources[a]->id == id ? sources[a] : NULL;
}

// The first moment of an emitter, once its place is known.
void Instance::Begin( Source &s ) {
	s.begun = true;
	SizeUp( s );
	if ( s.def && s.def->runUp ) {
		// As if it had been running for as long as one particle lives. This comes before its own life, and in step with its first emission
		// (both inferred: docs/swtorfx.md).
		const float	back = std::min( s.what->life.Num( 0, 1, s.seed, 0 ) * s.lifeScale, RUN_UP_LIMIT ), gap = Gap( s );
		const int	earlier = gap < ONCE ? (int)( back / gap + 0.001f ) : 0;
		if ( earlier > 0 ) {
			s.begin = s.last = s.start - (ticks_t)( (double)gap * earlier * TICKS_PER_SECOND );
			Step( s, s.begin, s.start );
		}
	}
}

// Seconds to the next emission.
float Instance::Gap( const Source &s ) const {
	const float gap = s.def->frequency.Num( std::max( 0.0f, (float)( s.next - Sec( s.Zero() - s.begin ) ) ), s.life, Mix( s.seed, F_FREQ + s.emissions * 31u ), 0 );
	return std::max( gap, 1.0f / s.def->updates );				// once at each update at most, see docs/swtorfx.md
}

void Instance::SizeUp( Source &s ) const {
	if ( s.node < 0 ) return;						// a carried one keeps what it was born with
	Vec3 k = s.space = effect.Size( s.node );
	if ( s.uniform ) k.x = k.y = k.z = ( k.x + k.y + k.z ) / 3;
	s.size = Vec3( 1 + ( k.x - 1 ) * s.influence, 1 + ( k.y - 1 ) * s.influence, 1 + ( k.z - 1 ) * s.influence );
}

static bool Turns( const Value &v ) {
	Vec3 a;
	return v.Moves() || v.HasRandom() || ( Vec( v, 0, 1, 0, a ) && ( a.x || a.y || a.z ) );
}

// Emitters and dummies turn themselves (inferred: docs/swtorfx.md). What an emitter turns at birth are its particles, so there only the spin counts.
void Instance::Turner::Set( const Prt *p ) {
	known = true;
	def = p && ( p->type == PT_DUMMY || p->type == PT_EMITTER ) &&
		( Turns( p->spin3d ) || ( ( p->type == PT_DUMMY || p->emit.empty() ) && Turns( p->rotation3d ) ) ) ? p : NULL;
}

Frame Instance::Turner::At( uint32_t choice, ticks_t age ) {
	const float		life = def->life.Num( 0, 1, Mix( choice, F_LIFE ), 0 );
	Vec3			first, gone, v;

	if ( def->type == PT_DUMMY || def->emit.empty() ) Vec( def->rotation3d, 0, life, Mix( choice, F_TURN ), first );
	if ( def->spin3d.Moves() ) {
		const ticks_t	step = TICKS_PER_SECOND / 30;
		const int		goal = (int)( age / step );
		if ( id != choice || steps > goal ) {
			id = choice;
			steps = 0;
			degrees = Vec3();
		}
		for ( ; steps < goal; steps++ ) {
			if ( Vec( def->spin3d, Sec( steps * step + step / 2 ), life, Mix( choice, F_SPIN3 ), v ) ) degrees = Add( degrees, Mul( v, Sec( step ) / RAD ) );
		}
		const ticks_t	rest = age - goal * step;
		if ( Vec( def->spin3d, Sec( goal * step + rest / 2 ), life, Mix( choice, F_SPIN3 ), v ) ) gone = Add( degrees, Mul( v, Sec( rest ) / RAD ) );
	} else if ( Vec( def->spin3d, 0, 1, Mix( choice, F_SPIN3 ), v ) ) {
		const double k = (double)age / TICKS_PER_SECOND / RAD;
		gone = Vec3( (float)fmod( v.x * k, 360.0 ), (float)fmod( v.y * k, 360.0 ), (float)fmod( v.z * k, 360.0 ) );
	}
	return def->localSpin ? Frame().Child( Vec3(), first ).Child( Vec3(), gone ) : Frame().Child( Vec3(), gone ).Child( Vec3(), first );
}

bool Instance::Turned( int node, ticks_t age, Frame &turn ) {
	Turner &t = turners[node];
	if ( !t.known ) {
		const char *res = effect.GetGraph().nodes[node].Value( "_fxResourceName" );
		t.Set( res && *res && !strstr( res, "fxtemplate_dummy_point" ) ? lib.Particle( res ) : NULL );
	}
	if ( !t.def ) {
		return false;
	}
	turn = t.At( Mix( Mix( seed, 0x60000000u + node ), (uint32_t)effect.Since( node ) ), age );		// another choice each time it starts
	return true;
}

void Instance::PartPlaced( int node ) {
	for ( size_t i = 0; i < sources.size(); i++ ) {
		if ( sources[i]->node == node && !sources[i]->begun ) {
			sources[i]->at = effect.Where( node );
			Begin( *sources[i] );
		}
	}
	for ( size_t i = 0; i < arcs.size(); i++ ) {
		if ( arcs[i]->node == node && !arcs[i]->builds ) Rebuild( *arcs[i] );
	}
}

void Instance::PartStarted( int node ) {
	const Node	&n = effect.GetGraph().nodes[node];
	const char	*res = n.Value( "_fxResourceName" );

	if ( n.kind == K_EMITTER && res && *res && !strstr( res, "fxtemplate_dummy_point" ) ) {
		const Prt *def = lib.Particle( res );
		if ( def ) AddSource( node, def, effect.Where( node ), effect.Now(), 0 );
	} else if ( n.kind == K_ZAP ) {
		if ( (int)arcs.size() >= limits.emitters ) {
			dropped++;
			return;
		}
		Arc *a = new Arc;
		a->node = node;
		a->stopped = false;
		a->age = a->sinceBuild = a->rebuild = 0;
		a->seed = Mix( seed, ++births );
		a->builds = 0;
		const struct { const char *field; Value *v; } values[] = {
			{ "_fxEnvelopeShape", &a->shape }, { "_fxEnvelopeWidthAmt", &a->widthAmt }, { "_fxEnvelopeHeightAmt", &a->heightAmt },
			{ "_fxEnvelopeDepthAmt", &a->depthAmt }, { "_fxCPointSpacing", &a->spacing }, { "_fxCPointRecreateTime", &a->recreate },
			{ "_fxCPointRisePerSec", &a->rise }, { "_fxCPointRotateDegPerSec", &a->spin }, { "_fxCPointTravelDistPerSec", &a->travel },
			{ "_fxLightningShape", &a->profile },
			{ "_fxLightningRandomWidthPercent", &a->randomWidth }, { "_fxUVScrollRate", &a->scroll }, { "_fxLightningLengthColor", &a->lengthColor },
			{ "_fxLightningLengthColorRampStart", &a->rampStart }, { "_fxLightningLengthColorRange", &a->rampRange },
			{ "_fxLightningDynamicColor", &a->dynamicColor }
		};
		for ( size_t i = 0; i < sizeof( values ) / sizeof( values[0] ); i++ ) values[i].v->Parse( n.Value( values[i].field ), NULL );
		a->shape.Stretch();									// these three run along the arc
		a->profile.Stretch();
		a->lengthColor.Stretch();
		a->minRadius = FieldNum( n, "_fxEnvelopeMinRadius", 0 );
		a->maxRadius = FieldNum( n, "_fxEnvelopeMaxRadius", 0 );
		a->period = FieldNum( n, "_fxEnvelopeLength", 2 );
		a->minWidth = FieldNum( n, "_fxLightningMinWidth", 0.05f );
		a->maxWidth = FieldNum( n, "_fxLightningMaxWidth", 0.05f );
		a->tessellation = FieldNum( n, "_fxTessellationDist", 0.1f );
		a->tile = FieldNum( n, "_fxTextureTileDist", 1 );
		a->tension = FieldNum( n, "_fxCPointTension", 1 );
		a->recolor = FieldTrue( n, "_fxResetDynamicColorAtCPointRegenerate" );
		a->frameSeconds = FieldNum( n, "_fxTextureAnimationTimer", 0 );
		a->animated = FieldTrue( n, "_fxAnimateTexture" );
		a->randomUV = FieldTrue( n, "_fxRandomInitialUV" );
		a->alphaBlend = FieldTrue( n, "_fxUseAlphaBlend" );
		const char *b = n.Value( "_fxBloomMode" );
		a->bloom = !b ? BM_MEDIUM : !strcmp( b, "NONE" ) ? BM_NONE : !strcmp( b, "LOW" ) ? BM_LOW : !strcmp( b, "HIGH" ) ? BM_HIGH :
			!strcmp( b, "GLOWONLY" ) ? BM_GLOWONLY : BM_MEDIUM;
		a->material = ZapMaterial( n );
		Random r( Mix( a->seed, F_PLACE ) );
		a->uv = a->randomUV ? r.Unit() : 0;
		arcs.push_back( a );
	} else if ( n.kind == K_MODEL && res && *res && !strstr( res, "fx_dummy" ) ) {
		if ( (int)models.size() >= limits.emitters ) {
			dropped++;
			return;
		}
		Shown *m = new Shown;
		const char *in = n.Value( "_fxHowToStartModel" ), *out = n.Value( "_fxHowToStopModel" );
		m->node = node;
		m->order = (int)FieldNum( n, "_fxDrawOrder", 0 );
		m->stopped = false;
		m->begin = m->end = effect.Now();
		m->model = CanonicalPath( res );
		m->color.Parse( n.Value( "_fxDiffuseColor" ), NULL );
		m->in = in && !strcmp( in, "FADE_IN" ) ? FieldSeconds( n, "_fxFadeInTime" ) : 0;
		m->out = out && !strcmp( out, "FADE_OUT" ) ? FieldSeconds( n, "_fxFadeOutTime" ) : 0;
		m->inCurve = CurveOf( n.Value( "_fxFadeInCurve" ) );
		m->outCurve = CurveOf( n.Value( "_fxFadeOutCurve" ) );
		models.push_back( m );
	} else if ( n.kind == K_PROJECTOR ) {
		if ( (int)throwers.size() >= limits.emitters ) {
			dropped++;
			return;
		}
		throwers.push_back( NewThrower( node ) );
	} else if ( ( n.kind == K_SOUND3D || n.kind == K_SOUND ) && res && *res ) {
		Noise s;
		s.id = Mix( seed, 0x50000000u + ++noiseCount );
		s.events = res;
		s.age = 0;
		s.fresh = s.on = true;
		s.node = node;
		s.begin = effect.Now();
		noises.push_back( s );
	}
}

// The angles are those between the surface and the direction of the projector; 90 and more takes in all that faces it.
static float Slope( const Node &n, const std::string &field, float otherwise ) {
	const float a = FieldNum( n, field.c_str(), otherwise );
	return cosf( std::max( 0.0f, std::min( a, 180.0f ) ) * 0.01745329252f );
}

bool ProjectorLayers( const Node &n, std::string texture[2], std::string hue[2] ) {
	const char *shape = n.Value( "_fxProjectionShape" );
	const bool two = shape && ( !strcmp( shape, "DUAL_PLANAR" ) || !strcmp( shape, "STATICCUBE_PLANAR" ) );
	for ( int i = 0; i < 2; i++ ) {
		const std::string tail = i ? "_layer1" : "";
		const char *t = n.Value( ( "_fxProjectionTexture" + tail ).c_str() ), *h = n.Value( ( "_fxProjectorHueRamp" + tail ).c_str() );
		texture[i] = i && !two ? "" : TexturePath( t ? t : "" );
		hue[i] = h && FieldTrue( n, ( "_fxProjectorUseHueing" + tail ).c_str() ) ? h : "";
	}
	return !texture[0].empty() || !texture[1].empty();
}

Instance::Thrower *Instance::NewThrower( int node ) {
	const Node	&n = effect.GetGraph().nodes[node];
	Thrower		*t = new Thrower;
	Shine		&s = t->shine;
	std::string	texture[2], hue[2];
	const char	*in = n.Value( "_fxHowToStart" ), *out = n.Value( "_fxHowToStop" ), *type = n.Value( "_fxProjectionType" ), *join = n.Value( "_fxBlendMode_layer1" ),
				*two = n.Value( "_fxProjectTwoSided" ), *shape = n.Value( "_fxProjectionShape" ), *objects = n.Value( "_fxProjectOnObjects" );

	t->node = node;
	t->stopped = t->round = false;
	t->begin = t->end = effect.Now();
	t->box.az = Vec3();								// nowhere yet: its place is not final at this moment
	if ( in && !strcmp( in, "FADEIN" ) ) t->in.Parse( n.Value( "_fxFadeIn" ), NULL );
	if ( out && !strcmp( out, "FADEOUT" ) ) t->out.Parse( n.Value( "_fxFadeOut" ), NULL );
	s.id = (int)( Mix( seed, 0x70000000u + node ) & 0x7FFFFFFF );
	s.additive = !type || strcmp( type, "ALPHABLEND" );
	s.join = join && !strcmp( join, "MULT" ) ? 'm' : join && !strcmp( join, "ALPHABLEND" ) ? 'b' : 'a';
	s.two = !two || ( *two != 'f' && *two != 'F' );
	s.order = (int)FieldNum( n, "_fxDrawOrder", 0 );
	s.onto = 0;
	if ( FieldTrue( n, "_fxProjectOnModelsInFxOnly" ) ) s.onto = Shine::MODELS;
	else if ( !objects || ( *objects != 'f' && *objects != 'F' ) || FieldTrue( n, "_fxProjectOnHeightmaps" ) ) s.onto = Shine::WORLD;
	if ( FieldTrue( n, "_fxProjectOnCaster" ) ) s.onto |= Shine::CASTER;
	if ( FieldTrue( n, "_fxProjectOnTarget" ) ) s.onto |= Shine::TARGET;
	if ( FieldTrue( n, "_fxProjectOnCharacters" ) ) s.onto |= Shine::OTHERS;
	ProjectorLayers( n, texture, hue );
	s.layers = 0;
	for ( int i = 0; i < 2; i++ ) {
		const std::string	tail = i ? "_layer1" : "";
		if ( texture[i].empty() ) continue;
		Shine::Layer	&l = s.layer[s.layers];
		Thrower::Layer	&v = t->layer[s.layers++];
		l.material = MaterialKey( texture[i], hue[i], BL_SRCALPHA, s.additive ? BL_ONE : BL_INVSRCALPHA, false, true );
		l.image = ImageKey( texture[i], hue[i] );
		l.shape = i || !shape ? 'p' : !strncmp( shape, "STATICCUBE", 10 ) ? 's' : !strcmp( shape, "CUBE" ) ? 'c' : !strcmp( shape, "UVSPACE" ) ? 'u' : 'p';
		l.start = Slope( n, "_fxFalloffAngleStart" + tail, 20 );
		l.stop = Slope( n, "_fxFalloffAngleStop" + tail, 60 );
		v.facing.Parse( n.Value( ( "_fxFresnelFacing" + tail ).c_str() ), NULL );
		v.edge.Parse( n.Value( ( "_fxFresnelEdge" + tail ).c_str() ), NULL );
		l.tile[0] = FieldNum( n, ( "_fxUTileRate" + tail ).c_str(), 1 );
		l.tile[1] = FieldNum( n, ( "_fxVTileRate" + tail ).c_str(), 1 );
		v.rate[0] = FieldNum( n, ( "_fxUScrollRate" + tail ).c_str(), 0 );
		v.rate[1] = FieldNum( n, ( "_fxVScrollRate" + tail ).c_str(), 0 );
		v.color.Parse( n.Value( ( "_fxProjectionColor" + tail ).c_str() ), NULL );
		v.power.Parse( n.Value( ( "_fxProjectionColorIntensity" + tail ).c_str() ), NULL );
		v.turn.Parse( n.Value( ( "_fxAnimatedRotation" + tail ).c_str() ), NULL );
		v.degrees.Parse( n.Value( ( "_fxAnimatedFullRotationDeg" + tail ).c_str() ), NULL );
		v.scale.Parse( n.Value( ( "_fxAnimatedScale" + tail ).c_str() ), NULL );
		v.place.Parse( n.Value( ( "_fxAnimatedPosition" + tail ).c_str() ), NULL );
		v.turns = v.turn.Set() || v.degrees.Set();
	}
	return t;
}

void Instance::DrawThrower( const Thrower &t, DrawList &out ) const {
	const Vec3	size = Mul( effect.Size( t.node ), 0.5f );
	const float	age = Sec( last - t.begin );
	float		fade = effect.Fade( t.node ), most[3] = { 0, 0, 0 };
	bool		seen = false;
	Shine		s = t.shine;
	const bool	round = t.round && ( s.onto & Shine::WORLD );	// a box that holds it at every angle stands still, so the map is not cut anew all the time

	if ( !s.layers ) return;
	fade *= t.in.Num( age, 1, seed, 1 );
	if ( t.stopped ) fade *= t.out.Num( Sec( last - t.end ), 1, seed, 1 );
	s.at = effect.Where( t.node );
	s.node = t.node;
	for ( int i = 0; i < s.layers; i++ ) {
		Shine::Layer			&l = s.layer[i];
		const Thrower::Layer	&v = t.layer[i];
		Vec3	turn, k( 1, 1, 1 ), move;
		float	f[3];
		Vec( v.degrees, age, 1, seed, turn );
		turn.z += v.turn.Num( age, 1, seed, 0 ) * 57.29577951f;
		if ( v.scale.Eval( age, 1, seed, f, 3 ) ) k = Vec3( f[0], f[1], f[2] );
		Vec( v.place, age, 1, seed, move );
		l.at = s.at.Child( Each( move, size ), turn );
		l.half = Each( size, k );
		l.half = Vec3( fabsf( l.half.x ), fabsf( l.half.y ), fabsf( l.half.z ) );
		l.color[0] = l.color[1] = l.color[2] = l.color[3] = 1;
		v.color.Eval( age, 1, seed, l.color, 4 );
		const float power = v.power.Num( age, 1, seed, 1 );
		l.facing = v.facing.Num( age, 1, seed, 1 );
		l.edge = v.edge.Num( age, 1, seed, 1 );
		for ( int c = 0; c < 3; c++ ) l.color[c] *= power;
		if ( i == 0 || s.join != 'm' ) l.color[3] *= fade;
		for ( int c = 0; c < 2; c++ ) l.scroll[c] = (float)fmod( (double)v.rate[c] * age, 1.0 );
		const bool shows = l.color[3] > 0.002f && l.half.x > 0 && l.half.y > 0 && l.half.z > 0 && ( !s.additive || l.color[0] + l.color[1] + l.color[2] > 0.002f );
		seen = i && s.join == 'm' ? seen && shows : seen || shows;
		const float	across = v.turns || round ? sqrtf( l.half.x * l.half.x + l.half.y * l.half.y ) : 0, all = v.degrees.Set() ? Len( l.half ) : 0;
		const Vec3	d = Sub( l.at.pos, s.at.pos );
		float		aside[2] = { fabsf( Dot( d, s.at.ax ) ), fabsf( Dot( d, s.at.ay ) ) };
		if ( round ) aside[0] = aside[1] = sqrtf( aside[0] * aside[0] + aside[1] * aside[1] );
		most[0] = std::max( most[0], std::max( all, std::max( across, l.half.x ) ) + aside[0] );
		most[1] = std::max( most[1], std::max( all, std::max( across, l.half.y ) ) + aside[1] );
		most[2] = std::max( most[2], std::max( all, l.half.z ) + fabsf( Dot( d, s.at.az ) ) );
	}
	if ( round ) s.at = t.box;
	s.reach = Vec3( most[0], most[1], most[2] );
	if ( seen && fade > 0 ) out.shines.push_back( std::move( s ) );
}

void Instance::PartStopped( int node ) {
	const Node &n = effect.GetGraph().nodes[node];
	const char *how = n.Value( "_fxHowToStop" );
	const bool hide = how && !strcmp( how, "HIDE" );
	std::vector<uint32_t> hidden;

	for ( size_t i = 0; i < sources.size(); i++ ) {
		Source &s = *sources[i];
		const bool rides = s.on && std::find( hidden.begin(), hidden.end(), s.on ) != hidden.end();		// (it stands behind the one it began on)
		if ( !rides && ( s.node != node || s.stopped ) ) continue;
		if ( !s.stopped ) s.end = effect.Now();
		s.stopped = true;
		if ( hide ) {
			s.bits.clear();
			s.gone.clear();
			hidden.push_back( s.id );
		}
	}
	for ( size_t i = 0; i < arcs.size(); i++ ) {
		if ( arcs[i]->node == node ) arcs[i]->stopped = true;
	}
	for ( size_t i = 0; i < models.size(); i++ ) {
		if ( models[i]->node != node || models[i]->stopped ) continue;
		models[i]->stopped = true;
		models[i]->end = effect.Now();
	}
	for ( size_t i = 0; i < throwers.size(); i++ ) {
		if ( throwers[i]->node != node || throwers[i]->stopped ) continue;
		throwers[i]->stopped = true;
		throwers[i]->end = effect.Now();
	}
	for ( size_t i = 0; i < noises.size(); i++ ) {
		if ( noises[i].node == node ) noises[i].on = false;
	}
}

void Instance::Sounds( std::vector<Noise> &out ) {
	for ( size_t i = 0; i < noises.size(); ) {
		Noise &s = noises[i];
		if ( s.node >= 0 ) {
			s.pos = effect.Where( s.node ).pos;
			s.age = Sec( effect.Now() - s.begin );
		}
		if ( s.on || s.fresh ) out.push_back( s );
		s.fresh = false;
		if ( s.on ) i++;
		else noises.erase( noises.begin() + i );
	}
	for ( size_t i = 0; i < children.size(); i++ ) children[i]->run.Sounds( out );
}

// ---------------------------------------------------------------- emitters
bool Instance::Birth( Source &s, ticks_t when, const Frame &at, const Vec3 &speed ) {
	const Prt		*def = s.def, *what = s.what;
	const uint32_t	id = Mix( s.seed, ++s.emissions * 16777619u );
	const float		age = Sec( std::max( when - s.Zero(), (ticks_t)0 ) );
	Random			r( Mix( id, F_SHAPE ) );
	Vec3			off, out( 0, 1, 0 );

	if ( !def ? !s.bits.empty() : (int)s.bits.size() >= def->maxActive ) {
		int alive = 0;									// Live has not yet taken away those that died since the last step (a tick counts as nothing)
		for ( size_t i = 0; def && i < s.bits.size(); i++ ) alive += Sec( when - s.bits[i].born ) + 0.0001f < s.bits[i].life;
		if ( !def || alive >= def->maxActive ) return false;
	}
	// a lower quality takes sprites and ribbons away, but no cues, and nothing that carries something: Force Storm's strikes hang on sprites that are not seen.
	// One that is left out is still counted, so the others look and move as they would with it
	const bool		spare = what->type == PT_BILLBOARD && !what->childEmitter && !s.Few();
	if ( spare && limits.share < 1 && ceilf( s.emissions * limits.share ) == ceilf( ( s.emissions - 1 ) * limits.share ) ) {
		return true;
	}
	if ( Particles() >= ( spare ? limits.particles : Limits().particles ) ) {
		dropped++;
		return false;
	}
	if ( def ) {
		const uint32_t sh = Mix( id, F_PLACE );
		Vec3 size;
		switch ( def->shape ) {
		case SH_BOX:
			if ( Vec( def->box, age, s.life, sh, size ) ) {
				off = Vec3( ( r.Unit() - 0.5f ) * size.x, ( r.Unit() - 0.5f ) * size.y, ( r.Unit() - 0.5f ) * size.z );
			}
			break;
		case SH_ELLIPSOID: {
			Vec( def->ellipsoid, age, s.life, sh, size );
			const Vec3 b = InBall( r );
			const float shell = def->shell.Num( age, s.life, sh, 0 );
			const float k = shell > 0 && shell < 1 ? ( 1 - shell * r.Unit() ) / ( Len( b ) > 1e-6f ? Len( b ) : 1 ) : 1;
			off = Vec3( b.x * k * size.x, b.y * k * size.y, b.z * k * size.z );
			out = Unit( off, Unit( b, out ) );
			break;
		}
		case SH_CYLINDER:
		case SH_CAPSULE: {
			const float h = def->height.Num( age, s.life, sh, 0 ), z = r.Unit() - 0.5f, a = r.Unit() * 6.28318530718f;
			const float cap = def->capsule.Num( age, s.life, sh, 0 );
			const float r1 = def->shape == SH_CAPSULE ? cap : def->posRadius.Num( age, s.life, sh, 0 ),
						r0 = def->shape == SH_CAPSULE ? cap : def->negRadius.Num( age, s.life, sh, r1 );
			const float shell = def->shell.Num( age, s.life, sh, 0 ), rad = r0 + ( r1 - r0 ) * ( z + 0.5f );
			const float d = shell > 0 && shell < rad ? rad - shell * r.Unit() : rad * sqrtf( r.Unit() );
			off = Vec3( cosf( a ) * d, sinf( a ) * d, z * h );
			out = Vec3( cosf( a ), sinf( a ), 0 );
			break;
		}
		case SH_SPRAY: {
			float angle = def->spray.Num( age, s.life, sh, 0 );
			if ( angle > 6.3f ) angle *= RAD;					// both units occur
			const float c = 1 - r.Unit() * ( 1 - cosf( angle * 0.5f ) ), t = sqrtf( c < 1 ? 1 - c * c : 0 ), a = r.Unit() * 6.28318530718f;
			out = Vec3( cosf( a ) * t, sinf( a ) * t, c );
			break;
		}
		default: {
			const Vec3 b = InBall( r );
			if ( Vec( def->radius, age, s.life, sh, size ) ) off = Vec3( b.x * size.x, b.y * size.y, b.z * size.z );
			out = Unit( off, Unit( b, out ) );				// inferred: on from the middle, so a flat radius keeps a wave on the ground and lets a ring close
			break;
		}
		}
	}
	Vec3 vel, t;
	float v3[3];
	if ( def && def->velocity.Eval( age, s.life, Mix( id, F_SPEED ), v3, 3 ) ) vel = Vec3( out.x * v3[0], out.y * v3[1], out.z * v3[2] );
	if ( !what->trajectory.Moves() && Vec( what->trajectory, 0, 1, Mix( id, F_TRAJ ), t ) ) vel = Add( vel, t );

	if ( what->type == PT_EMITTER || what->type == PT_EFFECT ) {		// a particle that emits or is an effect itself
		Frame f = at;
		f.pos = at.Point( Each( off, s.space ) );
		if ( what->type == PT_EMITTER ) {
			if ( s.level < MAX_LEVEL ) {
				Source *n = AddSource( -1, what, f, when, s.level + 1 );
				if ( n ) {
					if ( n->life <= 0 ) n->life = 1;					// nobody would stop it
					s.HandOn( *n );
					if ( s.on ) n->on = s.id;
					Begin( *n );
				}
			} else dropped++;
			return true;
		}
		const Graph *g = lib.Spec( what->effect );
		if ( !g ) return false;
		if ( depth >= MAX_DEPTH || (int)children.size() >= limits.effects ) {
			dropped++;
			return false;
		}
		children.push_back( new Child( *g, lib, outer, f, Mix( id, 77 ), depth + 1 ) );
		Child &c = *children.back();
		c.run.tuning = tuning;
		c.run.limits = limits;
		if ( effect.Param( "NICJK_AIM" ) ) c.run.effect.SetParam( "NICJK_AIM", effect.Param( "NICJK_AIM" ) );
		if ( weapon >= 0 ) c.run.effect.SetParam( "WEAPONCOLOR", effect.Param( "WEAPONCOLOR" ) );
		c.node = s.part;
		c.from = s.Linked() ? s.id : 0;
		c.pos = c.from ? off : f.pos;
		c.vel = c.from ? vel : Turn( at, Each( vel, s.space ) );
		if ( def && def->momentum && !c.from ) c.vel = Add( c.vel, speed );
		c.born = when;
		c.end = when + (ticks_t)( (double)what->life.Num( 0, 1, Mix( id, F_LIFE ), 0 ) * TICKS_PER_SECOND );
		if ( c.end == when ) c.end = 0;
		c.run.Start();
		return true;
	}

	Bit b;
	b.seed = id;
	b.born = b.last = when;
	b.life = what->life.Num( 0, 1, Mix( id, F_LIFE ), 1 ) * s.lifeScale;
	if ( !( b.life > 0 ) ) b.life = 0.0001f;
	b.at = at;
	b.space = s.space;
	b.size = s.size;
	b.roll = ( def ? def->rotation2d.Num( age, s.life, Mix( id, F_ROLL ), 0 ) : what->rotation2d.Num( 0, 1, Mix( id, F_ROLL ), 0 ) ) * RAD;
	b.spin = what->spin2d.Moves() ? 0 : what->spin2d.Num( 0, 1, Mix( id, F_SPIN ), 0 );
	if ( !( def && Vec( def->rotation3d, age, s.life, Mix( id, F_TURN ), b.turn ) ) ) Vec( what->rotation3d, 0, 1, Mix( id, F_TURN ), b.turn );
	if ( !what->spin3d.Moves() ) Vec( what->spin3d, 0, 1, Mix( id, F_SPIN3 ), b.spin3 );
	if ( def && def->linked ) {
		b.pos = off;
		b.vel = vel;
	} else {
		b.pos = at.Point( Each( off, s.space ) );
		b.vel = Turn( at, Each( vel, s.space ) );				// inferred: what is twice as large also flies twice as far
		if ( def && def->momentum ) b.vel = Add( b.vel, speed );
	}
	b.way = b.vel;
	if ( Driven( what, 0, b.life, id, t ) ) b.way = Add( b.way, def && def->linked ? t : Turn( at, Each( t, s.space ) ) );
	b.child = 0;
	s.bits.push_back( b );
	if ( what->childEmitter ) Carry( s, when );
	return true;
}

// An effect goes with the particle that started it, until that dies.
void Instance::Follow( Child &c, ticks_t to ) const {
	if ( c.end && to > c.end ) to = c.end;
	const Vec3	pos = Add( c.pos, Mul( c.vel, Sec( to - c.born ) ) );
	if ( !c.from ) {
		c.anchor.f.pos = pos;
	} else if ( const Source *s = FindSource( c.from ) ) {
		c.anchor.f = s->at;
		c.anchor.f.pos = s->at.Point( Each( pos, s->space ) );
	}
}

// The newest particle takes an emitter along (DoChildEmitter). That it begins and ends with the particle is inferred.
void Instance::Carry( Source &s, ticks_t when ) {
	const Prt *def = lib.Particle( s.what->emit );
	if ( !def ) {
		return;
	}
	if ( s.level >= MAX_LEVEL ) {
		dropped++;
		return;
	}
	Bit		&b = s.bits.back();
	Frame	f = b.at.Child( Vec3(), b.turn );
	f.pos = b.Where( s, b.at );
	Source	*n = AddSource( -1, def, f, when, s.level + 1 );
	if ( !n ) {
		return;
	}
	n->carried = true;
	n->on = s.id;
	s.HandOn( *n );
	b.child = n->id;
	Begin( *n );
}

// On the way from one place to another. Directions that differ are mixed and made square again.
static Frame Between( const Frame &a, const Frame &b, float k ) {
	Frame f = b;
	f.pos = Lerp( a.pos, b.pos, k );
	if ( Dot( a.ax, b.ax ) + Dot( a.ay, b.ay ) + Dot( a.az, b.az ) < 2.99999f ) {			// (a fifth of a degree)
		const Vec3 y = Lerp( a.ay, b.ay, k ), z = Lerp( a.az, b.az, k );
		f.ax = Unit( Lerp( a.ax, b.ax, k ), b.ax );
		f.ay = Unit( Sub( y, Mul( f.ax, Dot( y, f.ax ) ) ), b.ay );
		f.az = Unit( Sub( Sub( z, Mul( f.ax, Dot( z, f.ax ) ) ), Mul( f.ay, Dot( z, f.ay ) ) ), b.az );
	}
	return f;
}

// Emission from one moment to another while the emitter moves from s.at to where its part is now.
void Instance::Step( Source &s, ticks_t from, ticks_t to ) {
	const Prt	*def = s.def;
	const Frame	a = s.at;
	Frame		b = s.node >= 0 ? effect.Where( s.node ) : s.aim;
	ticks_t		until = s.stopped && s.end < to ? s.end : to;
	if ( s.turner.def ) b = b.Turned( s.turner.At( s.seed, to - s.Zero() ) );
	SizeUp( s );
	const float	span = Sec( until - from );

	if ( s.life > 0 && Sec( until - s.start ) > s.life ) {
		until = s.start + (ticks_t)( (double)s.life * TICKS_PER_SECOND );
	}
	if ( !def ) {											// the part names a particle: it shows one for as long as it runs
		if ( !s.stopped && s.bits.empty() && s.emissions == 0 ) Birth( s, from, b, Vec3() );
	} else if ( until >= from ) {
		const Vec3	way = Sub( b.pos, a.pos ), speed = span > 0 ? Mul( way, 1 / span ) : Vec3();
		int			made = 0;
		while ( def->number > 0 && !s.once ) {
			ticks_t at = s.begin + (ticks_t)( s.next * TICKS_PER_SECOND );
			if ( at > until || ( at == until && s.life > 0 && at > s.start ) || made >= MAX_BIRTHS_PER_STEP ) break;
			if ( at < from ) at = from;							// one that the last step had no room for
			const Frame f = span > 0 ? Between( a, b, Sec( at - from ) / span ) : b;
			for ( int i = 0; i < def->number && made < MAX_BIRTHS_PER_STEP; i++, made++ ) {
				if ( !Birth( s, at, f, speed ) ) break;
			}
			const float gap = Gap( s );
			if ( gap >= ONCE ) s.once = true;
			s.next += gap;
		}
		if ( def->perMeter > 0 ) {							// at least this many along the way
			s.travel += Len( way ) * tuning.metersPerUnit * def->perMeter;
			int more = (int)s.travel;
			s.travel -= more;
			more -= made;
			if ( more > MAX_BIRTHS_PER_STEP ) more = MAX_BIRTHS_PER_STEP;
			for ( int i = 0; i < more; i++ ) {
				const float k = ( i + 0.5f ) / more;
				if ( !Birth( s, from + (ticks_t)( ( until - from ) * (double)k ), Between( a, b, k ), speed ) ) break;
			}
		}
	}
	s.at = b;
	s.last = to;
}

// ---------------------------------------------------------------- particles
// Where a particle is in the world. on: where its emitter is, for one that goes along.
Vec3 Instance::Bit::Where( const Source &s, const Frame &on ) const {
	return s.Linked() ? on.Point( Each( pos, s.space ) ) : pos;
}

// The same with its own directions.
Instance::Bit::Piece Instance::Bit::Here( const Source &s ) const {
	Piece p;
	p.at = last;
	p.f = ( s.Linked() ? s.at : at ).Child( Vec3(), turn );
	p.pos = Where( s, s.at );
	return p;
}

// Forgets the pieces of a ribbon that have faded; the last of them stays as its end. False when nothing is left.
bool Instance::Bit::Shorten( ticks_t now, float seconds ) {
	size_t n = 0;
	while ( n + 1 < path.size() && Sec( now - path[n + 1].at ) >= seconds ) n++;
	path.erase( path.begin(), path.begin() + n );
	return !path.empty() && Sec( now - path.back().at ) < seconds;
}

// The weapon's colour, as bright as the own one was. Our own rule: whether the client replaces or multiplies is not known (docs/swtorfx.md).
static void Dye( const float weapon[3], float color[4] ) {
	const float bright = std::max( color[0], std::max( color[1], color[2] ) );
	for ( int c = 0; c < 3; c++ ) color[c] = weapon[c] * bright;
}

void Instance::DrawRibbon( const Source &s, const Bit &b, bool alive, DrawList &out ) const {
	const Prt	*w = s.what;
	const size_t count = b.path.size() + ( alive ? 1 : 0 );
	const float	life = alive ? Sec( b.last - b.born ) : b.life;
	const float	decay = std::min( w->trailDecay.Num( life, b.life, Mix( b.seed, F_TRAIL ), 0 ), w->trailSeconds );
	const float	seconds = decay * std::min( w->trailLength.Num( life, b.life, Mix( b.seed, F_LIFE + 40 ), 1 ), w->trailMost ) * s.trailScale;
	if ( count < 2 || !( seconds > 0.001f ) ) return;
	// Only the live tip is new. Read the history in place, including the last
	// segment that straddles the end of the fade.
	const Bit::Piece tip = alive ? b.Here( s ) : Bit::Piece{};
	const auto piece = [&]( size_t i ) -> const Bit::Piece & { return i < b.path.size() ? b.path[i] : tip; };
	float		tint[4] = { 1, 1, 1, 1 }, part4[4], ends[4][4];
	static const float white[3] = { 1, 1, 1 };
	float		dye[3];
	const bool	dyed = weapon >= 0 && w->weapon[weapon].Eval( life, b.life, Mix( b.seed, F_WEAPON ), dye, 3 );
	w->trailTint.Eval( life, b.life, Mix( b.seed, F_COLOR + 40 ), tint, 4 );
	if ( dyed ) Dye( white, tint );
	if ( s.tint.Eval( life, b.life, b.seed, part4, 4 ) ) {
		for ( int c = 0; c < 4; c++ ) tint[c] *= part4[c];
	}
	const Vec3	k = TurnedSize( s.Linked() ? s.size : b.size, b.turn );
	for ( int i = 0; i < 4; i++ ) {
		for ( int c = 0; c < 4; c++ ) ends[i][c] = i < 2 && c == 3 ? 0.0f : 1.0f;		// left empty: white, gone at the old end
		w->trailColor[i].Eval( life, b.life, Mix( b.seed, F_TRAIL + 5 + i ), ends[i], 4 );
		if ( dyed ) Dye( dye, ends[i] );
	}
	for ( int r = 0; r < w->trails; r++ ) {
		const Value	*const edge = w->trailEdge[r];
		Vec3		e[2];
		Ribbon		rb;
		for ( int i = 0; i < 2; i++ ) Vec( edge[i], 0, b.life, Mix( b.seed, F_TRAIL + 1 + 2 * r + i ), e[i] );
		rb.def = w;
		rb.few = s.Few();
		rb.node = s.part;
		rb.order = s.order;
		rb.points.reserve( count );
		for ( size_t i = count; i-- > 0; ) {
			const Bit::Piece &p = piece( i );
			float age = Sec( last - p.at ) / seconds, part = 1;
			Vec3 at = p.pos;
			if ( age > 1 && i + 1 < count ) {						// the end lies between two pieces
				const Bit::Piece &newer = piece( i + 1 );
				const float next = Sec( last - newer.at ) / seconds;
				if ( next >= 1 ) continue;
				part = age > next ? ( 1 - next ) / ( age - next ) : 1;
				at = Add( newer.pos, Mul( Sub( p.pos, newer.pos ), part ) );
				age = 1;
			}
			if ( age < 0 ) age = 0;
			// a piece keeps the width that it was laid with (that these curves run over the particle's life is not certain)
			for ( int q = 0; q < 2; q++ ) {
				if ( edge[q].Moves() ) Vec( edge[q], std::max( 0.0f, Sec( last - b.born ) - age * seconds ), b.life, Mix( b.seed, F_TRAIL + 1 + 2 * r + q ), e[q] );
			}
			Ribbon::Point q;
			q.a = Add( at, Turn( p.f, Each( e[0], k ) ) );
			q.b = Add( at, Turn( p.f, Each( e[1], k ) ) );
			q.s = 1 - age;
			for ( int c = 0; c < 4; c++ ) {
				q.colorA[c] = ( ends[2][c] + ( ends[0][c] - ends[2][c] ) * age ) * tint[c];
				q.colorB[c] = ( ends[3][c] + ( ends[1][c] - ends[3][c] ) * age ) * tint[c];
			}
			rb.points.push_back( q );
		}
		if ( rb.points.size() > 1 ) out.ribbons.push_back( std::move( rb ) );
	}
}

// A particle's way up to this moment, and where that takes what it carries.
void Instance::Fly( Source &s, Bit &b, ticks_t to ) {
	const Prt	*w = s.what;
	const bool	linked = s.Linked();

	while ( b.last < to ) {
		ticks_t next = b.last + TICKS_PER_SECOND / 30;
		if ( next > to ) next = to;
		const float dt = Sec( next - b.last ), age = Sec( next - b.born );
		const float buoy = w->buoyancy.Num( age, b.life, Mix( b.seed, F_BUOY ), 1 ), drag = w->drag.Num( age, b.life, Mix( b.seed, F_DRAG ), 0 );
		const float pull = ( buoy - 1 ) * tuning.gravity * dt;
		if ( pull ) b.vel = linked ? Add( b.vel, Vec3( s.at.ax.y * pull, s.at.ay.y * pull, s.at.az.y * pull ) ) : Add( b.vel, Vec3( 0, pull, 0 ) );
		if ( drag > 0 ) b.vel = Mul( b.vel, expf( -drag * tuning.dragRate * dt ) );
		Vec3 v = b.vel, t;
		if ( Driven( w, age, b.life, b.seed, t ) ) v = Add( v, linked ? t : Turn( b.at, Each( t, b.space ) ) );
		b.pos = Add( b.pos, Mul( v, dt ) );
		if ( Dot( v, v ) > 1e-12f ) b.way = v;
		b.roll += ( w->spin2d.Moves() ? w->spin2d.Num( age, b.life, Mix( b.seed, F_SPIN ), 0 ) : b.spin ) * dt;
		if ( w->spin3d.Moves() ) Vec( w->spin3d, age, b.life, Mix( b.seed, F_SPIN3 ), b.spin3 );
		b.turn = Add( b.turn, Mul( b.spin3, dt / RAD ) );
		b.last = next;
		if ( w->trails && ( b.path.empty() || Sec( next - b.path.back().at ) >= s.trailStep ) ) {
			b.path.push_back( b.Here( s ) );
		}
	}
	if ( Source *n = b.child ? FindSource( b.child ) : NULL ) {
		const Bit::Piece here = b.Here( s );
		n->aim = here.f;
		n->aim.pos = here.pos;
	}
}

void Instance::Live( Source &s, ticks_t to ) {
	const Prt	*w = s.what;
	size_t		keep = 0;

	for ( size_t i = 0; i < s.bits.size(); i++ ) {
		Bit &b = s.bits[i];
		const float end = Sec( to - b.born );
		if ( end >= b.life && ( s.def || s.stopped ) ) {
			Source *n = b.child ? FindSource( b.child ) : NULL;
			if ( n && !n->stopped ) {
				ticks_t dies = b.born + (ticks_t)( (double)b.life * TICKS_PER_SECOND );
				if ( !s.def && dies < s.end ) dies = s.end;					// it stayed for as long as its part ran
				Fly( s, b, dies );
				n->stopped = true;
				n->end = dies;
			}
			if ( w->trails && b.path.size() > 1 ) s.gone.push_back( std::move( b ) );
			continue;
		}
		Fly( s, b, to );
		if ( w->trails ) b.Shorten( to, s.trailKeep );
		if ( keep != i ) s.bits[keep] = std::move( b );
		keep++;
	}
	s.bits.resize( keep );
	for ( size_t i = 0; i < s.gone.size(); ) {
		if ( s.gone[i].Shorten( to, s.trailKeep ) ) i++;
		else s.gone.erase( s.gone.begin() + i );
	}
}

bool Instance::Over( const Source &s ) const {
	if ( !s.bits.empty() || !s.gone.empty() ) return false;
	for ( size_t i = 0; s.what->type == PT_EFFECT && i < children.size(); i++ ) {
		if ( children[i]->from == s.id ) return false;			// an effect goes along with it
	}
	if ( s.stopped || ( !s.def && s.emissions ) ) return true;
	return s.life > 0 && Sec( s.last - s.start ) >= s.life;
}

void Instance::Advance( ticks_t dt ) {
	if ( dt < 0 ) dt = 0;
	const ticks_t to = last + dt;
	effect.Advance( dt );								// after its end only its places are kept up to date
	for ( size_t i = 0; i < sources.size(); i++ ) {		// a birth can add sources
		Source *s = sources[i];
		Step( *s, s->last, to );						// one that began in the run-up of another has a longer way behind it
		Live( *sources[i], to );
	}
	for ( size_t i = 0; i < sources.size(); ) {
		if ( Over( *sources[i] ) ) {
			delete sources[i];
			sources.erase( sources.begin() + i );
		} else i++;
	}
	for ( size_t i = 0; i < arcs.size(); ) {
		Arc &a = *arcs[i];
		if ( a.stopped ) {
			delete arcs[i];
			arcs.erase( arcs.begin() + i );
			continue;
		}
		const float d = Sec( dt );
		a.age += d;
		a.sinceBuild += d;
		a.uv += a.scroll.Num( a.age, 1, Mix( a.seed, 5 ), 0 ) * d;
		if ( a.rebuild > 0 && a.sinceBuild >= a.rebuild ) Rebuild( a );
		i++;
	}
	for ( size_t i = 0; i < models.size(); ) {
		if ( models[i]->stopped && Sec( to - models[i]->end ) >= models[i]->out ) {
			delete models[i];
			models.erase( models.begin() + i );
		} else i++;
	}
	for ( size_t i = 0; i < throwers.size(); ) {
		Thrower &t = *throwers[i];
		if ( t.stopped && Sec( to - t.end ) >= t.out.Seconds() ) {
			delete throwers[i];
			throwers.erase( throwers.begin() + i );
			continue;
		}
		const Frame &at = effect.Where( t.node );
		if ( Len( Sub( at.pos, t.box.pos ) ) > 0.0005f || Len( Sub( at.az, t.box.az ) ) > 0.002f ) {
			t.box = at;
			t.round = false;
		} else if ( Len( Sub( at.ax, t.box.ax ) ) > 0.002f ) {
			t.round = true;
		}
		i++;
	}
	for ( size_t i = 0; i < children.size(); ) {
		if ( !children[i]->end || children[i]->end > last ) Follow( *children[i], to );
		if ( children[i]->end && children[i]->end <= to ) children[i]->run.Stop();
		children[i]->run.Advance( dt );
		if ( children[i]->run.Done() ) {
			const size_t had = noises.size();				// what it began and nobody asked for yet
			children[i]->run.Sounds( noises );
			for ( size_t k = had; k < noises.size(); k++ ) {
				noises[k].node = -1;
				noises[k].on = false;
			}
			delete children[i];
			children.erase( children.begin() + i );
		} else i++;
	}
	last = to;
}

// ---------------------------------------------------------------- lightning
std::string ZapMaterial( const Node &n ) {
	const char *tex = n.Value( "_fxTextureName" ), *hue = FieldTrue( n, "_fxUseTextureHueing" ) ? n.Value( "_fxTextureHueRamp" ) : NULL, *bloom = n.Value( "_fxBloomMode" );
	return MaterialKey( TexturePath( tex ? tex : "" ), hue ? hue : "", BL_SRCALPHA, FieldTrue( n, "_fxUseAlphaBlend" ) ? BL_INVSRCALPHA : BL_ONE,
		!bloom || strcmp( bloom, "NONE" ), true );
}

// New control points: every _fxCPointSpacing along the arc, thrown aside inside the envelope.
void Instance::Rebuild( Arc &a ) {
	Random r( Mix( a.seed, ++a.builds ) );
	a.gap = a.spacing.Num( 0, 1, r.Next(), 0.5f );
	if ( a.gap < 0.01f ) a.gap = 0.01f;
	a.sinceBuild = 0;
	a.rebuild = a.recreate.Num( 0, 1, r.Next(), 0 );
}

// An arc bends at control points that stand at fixed distances from its beginning and may travel towards the target. Each has its own chance
// by its number, so an arc that grows, because its target flies away, gets more of them and keeps those it has.
void Instance::DrawArc( const Arc &a, DrawList &out ) const {
	const Node	&n = effect.GetGraph().nodes[a.node];
	Frame		from = effect.Where( a.node ), to;
	if ( !effect.Target( a.node, to ) || !a.builds ) {
		return;
	}
	const Vec3	way = Sub( to.pos, from.pos ), dir = Unit( way, Vec3( 0, 0, 1 ) );
	const float	len = Len( way );
	if ( len < 1e-5f ) {
		return;
	}
	const Vec3	side = Unit( Cross( fabsf( dir.y ) > 0.99f ? Vec3( 1, 0, 0 ) : Vec3( 0, 1, 0 ), dir ), Vec3( 1, 0, 0 ) ), up = Cross( dir, side );
	const float	turn = a.spin.Num( a.sinceBuild, 1, Mix( a.seed, a.builds + 9 ), 0 ) * RAD * a.sinceBuild, c = cosf( turn ), s = sinf( turn );
	const float	rise = a.rise.Num( a.sinceBuild, 1, Mix( a.seed, a.builds + 11 ), 0 ) * a.sinceBuild;
	const float	gone = a.travel.Num( a.sinceBuild, 1, Mix( a.seed, a.builds + 13 ), 0 ) * a.sinceBuild;
	const float	wide = a.widthAmt.Num( a.age, 1, a.seed, 1 ), high = a.heightAmt.Num( a.age, 1, a.seed, 1 ), deep = a.depthAmt.Num( a.age, 1, a.seed, 1 );
	const float	gap = std::max( a.gap, len / MAX_CONTROL );
	std::vector<Vec3>	cp;
	std::vector<float>	ds, ws;
	const float			near = effect.Param( "NICJK_AIM" ) ? (float)atof( effect.Param( "NICJK_AIM" ) ) : 1e9f;	// the scene's bolts spread as far as its set
	cp.reserve( (size_t)( len / gap ) + 4 );
	ds.reserve( (size_t)( len / gap ) + 4 );
	ws.reserve( (size_t)( len / gap ) + 4 );

	for ( int i = (int)floorf( -gone / gap ), done = 0; !done; i++ ) {
		float	d = i * gap + gone, ends = 1;
		int		number = i;
		if ( ds.empty() ) {
			if ( ( i + 1 ) * gap + gone <= 0 ) continue;
			d = ends = 0;
			number = -1000001;
		} else if ( d <= ds.back() + gap * 0.1f && d < len ) {
			continue;									// too near to the beginning
		} else if ( d >= len - gap * 0.1f ) {
			d = len;
			ends = 0;
			number = -1000002;
			done = 1;
		}
		Random		r( Mix( a.seed, a.builds * 7919u + (uint32_t)number ) );
		const float	ang = r.Unit() * 6.28318530718f, far = a.minRadius + ( a.maxRadius - a.minRadius ) * r.Unit(), along = r.Unit() * 2 - 1;
		const float	k = a.shape.Num( a.Place( a.shape, d / len, len ), 1, a.seed, 0 ) * std::min( far, near );
		const Vec3	o( cosf( ang ) * k * wide, sinf( ang ) * k * high, along * k * deep * ends );
		Vec3		p = Add( Add( from.pos, Mul( dir, d + o.z ) ), Add( Mul( side, o.x * c - o.y * s ), Mul( up, o.x * s + o.y * c ) ) );
		p.y += rise * ends;
		cp.push_back( p );
		ds.push_back( d );
		ws.push_back( 1 + a.randomWidth.Num( 0, 1, Mix( a.seed, a.builds * 131u + (uint32_t)number ), 0 ) * ( r.Unit() * 2 - 1 ) );
	}

	Strip st;
	st.node = a.node;
	st.material = a.material;
	const char *texture = n.Value( "_fxTextureName" );
	st.bloom = a.bloom;
	st.alphaBlend = a.alphaBlend;
	st.cell = 0;
	st.cells = 1;
	if ( a.animated && texture ) {					// the file name tells the columns: "4x1_tiling_arcs"
		const char *f = texture;
		for ( const char *q = f; *q; q++ ) if ( *q == '/' || *q == '\\' ) f = q + 1;
		const int cells = atoi( f );
		if ( cells > 1 && cells <= 16 && strstr( f, "x1" ) ) {
			st.cells = cells;
			st.cell = a.frameSeconds > 0 ? (int)( a.age / a.frameSeconds ) % cells : 0;
		}
	}
	Frame host[2];
	const bool back = effect.Param( "NICJK_BACK" ) && outer.Place( false, "", host[0] ) && outer.Place( true, "", host[1] )
		&& Dot( dir, Sub( host[1].pos, host[0].pos ) ) > 0.5f * Len( Sub( host[1].pos, host[0].pos ) ) && len > 0.5f * Len( Sub( host[1].pos, host[0].pos ) );
	int points = (int)( len / ( a.tessellation > 0.005f ? a.tessellation : 0.005f ) ) + 2;
	if ( points > MAX_ARC_POINTS ) points = MAX_ARC_POINTS;
	points = std::max( points, std::max( (int)cp.size(), MIN_ARC_POINTS ) );		// its colour and width run along it, however short it is
	st.points.reserve( points );
	Random	r( Mix( a.seed, a.builds + 21 ) );
	const float thick = a.maxWidth > near ? near / a.maxWidth : 1;				// and are as thick as it is far: here they are short
	const float tile = std::max( a.tile * thick, 0.001f );
	const float base = ( a.minWidth + ( a.maxWidth - a.minWidth ) * r.Unit() ) * thick;
	float	dyn[4] = { 1, 1, 1, 1 };
	a.dynamicColor.Eval( a.recolor ? a.sinceBuild : a.age, 1, a.seed, dyn, 4 );
	// Where the colour over the length begins and how much of the arc it takes. Both are curves over time: so the light runs out along the arc, or comes in.
	const float start = a.rampStart.Num( a.age, 1, a.seed, 0 ), range = a.rampRange.Num( a.age, 1, a.seed, 1 );

	for ( int i = 0, k = 0; i < points; i++ ) {
		const float t = (float)i / ( points - 1 );
		while ( k + 2 < (int)cp.size() && t * len > ds[k + 1] ) k++;
		const float h = ds[k + 1] - ds[k], f = std::min( ( t * len - ds[k] ) / h, 1.0f ), f2 = f * f, f3 = f2 * f;
		const int	before = k ? k - 1 : 0, after = k + 2 < (int)cp.size() ? k + 2 : k + 1;
		const Vec3	&p1 = cp[k], &p2 = cp[k + 1];
		const Vec3	m1 = Mul( Sub( p2, cp[before] ), a.tension * ( k ? h / ( ds[k + 1] - ds[before] ) : 0.5f ) );
		const Vec3	m2 = Mul( Sub( cp[after], p1 ), a.tension * ( after > k + 1 ? h / ( ds[after] - ds[k] ) : 0.5f ) );
		Strip::Point p;
		p.pos = Add( Add( Mul( p1, 2 * f3 - 3 * f2 + 1 ), Mul( m1, f3 - 2 * f2 + f ) ), Add( Mul( p2, -2 * f3 + 3 * f2 ), Mul( m2, f3 - f2 ) ) );
		p.width = base * a.profile.Num( a.Place( a.profile, t, len ), 1, a.seed, 1 ) * ( ws[k] + ( ws[k + 1] - ws[k] ) * ( 3 * f2 - 2 * f3 ) );
		p.along = ( back ? 1 - t : t ) * len / tile - a.uv;		// a positive scroll runs from the beginning to the end
		p.color[0] = p.color[1] = p.color[2] = p.color[3] = 1;
		const float place = fabsf( range ) > 0.001f ? ( ( back ? 1 - t : t ) - start ) / range : ( back ? 1 - t : t ) < start ? 0.0f : 1.0f;
		a.lengthColor.Eval( place < 0 ? 0 : place > 1 ? 1 : place, 1, a.seed, p.color, 4 );
		for ( int q = 0; q < 4; q++ ) p.color[q] *= dyn[q];
		st.points.push_back( p );
	}
	out.strips.push_back( std::move( st ) );
}

// ---------------------------------------------------------------- drawing
// AlignToTrajectory: y points where it flies and -z away from the ground. So lie the bolts and ships that are drawn as particles (long along y), the pieces
// of the shields that break (each stands 0.065 out on its y axis) and the waves and wisps whose height is along -z (docs/swtorfx.md).
static Frame Ahead( const Vec3 &way ) {
	Frame		f;
	const Vec3	d = Unit( way, f.ay );
	const Vec3	side = Vec3( d.z, 0, -d.x );									// up x d
	f.ax = Len( side ) > 0.001f ? Unit( side, f.ax ) : f.ax;					// straight up or down there is no such side: x stays
	f.ay = d;
	f.az = Cross( f.ax, f.ay );
	return f;
}

// How far a scale along the axes of space stretches something along the axes of f.
static Vec3 SizeAlong( const Vec3 &k, const Frame &space, const Frame &f ) {
	const Vec3	*axis[3] = { &f.ax, &f.ay, &f.az };
	float		r[3];
	for ( int i = 0; i < 3; i++ ) r[i] = Len( Vec3( Dot( *axis[i], space.ax ) * k.x, Dot( *axis[i], space.ay ) * k.y, Dot( *axis[i], space.az ) * k.z ) );
	return Vec3( r[0], r[1], r[2] );
}

// What an effect that a particle started has drawn counts for the part of that particle.
template<class T> static void Mark( std::vector<T> &all, size_t from, int node ) {
	for ( ; from < all.size(); from++ ) all[from].node = node;
}

void Instance::Draw( DrawList &out ) const {
	for ( size_t i = 0; i < sources.size(); i++ ) {
		const Source	&s = *sources[i];
		const Prt		*w = s.what;
		const bool		linked = s.def ? s.def->linked : true;

		for ( size_t k = 0; k < s.bits.size(); k++ ) {
			const Bit	&b = s.bits[k];
			const float	age = Sec( b.last - b.born );
			if ( w->trails ) DrawRibbon( s, b, true, out );
			const Frame	&base = linked ? s.at : b.at;
			const Vec3	&whole = linked ? s.size : b.size;
			Vec3		along = w->type == PT_BILLBOARD && w->facing == FA_CAMERA ? whole : TurnedSize( whole, b.turn );
			Frame		f = base.Child( Vec3(), b.turn );							// the particle's own directions
			if ( w->ahead && Dot( b.way, b.way ) > 0 ) {
				f = Ahead( linked ? Each( b.way, s.space ) : b.way );
				if ( linked ) f = s.at.Turned( f );
				f = f.Child( Vec3(), b.turn );
				along = SizeAlong( whole, base, f );
			}
			const Vec3	pos = b.Where( s, s.at );
			float		color[4] = { 1, 1, 1, 1 }, tint[4];

			w->color.Eval( age, b.life, Mix( b.seed, F_COLOR ), color, 4 );
			if ( w->untinted ) color[0] = color[1] = color[2] = 1;
			float		dye[3];
			if ( weapon >= 0 && w->weapon[weapon].Eval( age, b.life, Mix( b.seed, F_WEAPON ), dye, 3 ) ) Dye( dye, color );
			if ( s.tint.Eval( age, b.life, b.seed, tint, 4 ) ) {
				for ( int q = 0; q < 4; q++ ) color[q] *= tint[q];
			}
			if ( w->type == PT_MODEL ) {
				Mesh g;
				g.def = w;
				g.model = w->model.c_str();
				g.order = s.order;
				g.at = f;
				g.at.pos = pos;
				const float u = w->uniform3d.Num( age, b.life, Mix( b.seed, F_UNIFORM ), 1 );
				Vec3 z( 1, 1, 1 );
				Vec( w->scale3d, age, b.life, Mix( b.seed, F_SCALE ), z );
				g.scale[0] = z.x * u * along.x; g.scale[1] = z.y * u * along.y; g.scale[2] = z.z * u * along.z;
				memcpy( g.color, color, sizeof( color ) );
				g.adds = w->adds;
				g.node = s.part;
				out.meshes.push_back( g );
				continue;
			}
			Sprite p;
			const float sizeAge = w->resize ? age : 0, scaleAge = w->rescale ? age : 0;
			const float size = 2 * w->size.Num( sizeAge, b.life, Mix( b.seed, F_SIZE ), 1 );	// the file counts from the middle to the edge
			float wide = along.x, high = along.y;						// one that turns about an axis has its height along it
			if ( w->facing == FA_FLAT ) high = along.z;
			else if ( w->facing == FA_X ) { high = along.x; wide = ( along.y + along.z ) / 2; }
			else if ( w->facing == FA_Y ) wide = ( along.x + along.z ) / 2;
			else if ( w->facing == FA_Z ) { high = along.z; wide = ( along.x + along.y ) / 2; }
			else if ( w->facing == FA_FLIGHT ) wide = high = ( along.x + along.y + along.z ) / 3;
			p.width = size * wide * w->scaleX.Num( scaleAge, b.life, Mix( b.seed, F_SX ), 1 );
			p.height = size * high * w->scaleY.Num( scaleAge, b.life, Mix( b.seed, F_SY ), 1 );
			if ( ( p.width == 0 || p.height == 0 ) || color[3] <= 0 ) continue;
			p.def = w;
			p.few = s.Few();
			p.node = s.part;
			p.pos = pos;
			p.facing = w->facing;
			p.roll = b.roll;
			p.pivotU = 0.5f * w->pivotU.Num( age, b.life, Mix( b.seed, F_PU ), 0 );		// also from the middle to the edge
			p.pivotV = 0.5f * w->pivotV.Num( age, b.life, Mix( b.seed, F_PV ), 0 );
			memcpy( p.color, color, sizeof( color ) );
			p.right = f.ax;
			p.up = w->facing == FA_FLAT ? f.az : f.ay;
			p.axis = w->facing == FA_X ? f.ax : w->facing == FA_Z ? f.az : f.ay;
			if ( w->facing == FA_FLIGHT ) p.axis = Unit( linked ? Turn( s.at, Each( b.way, s.space ) ) : b.way, f.ay );
			const int cells = w->across * w->down;
			p.cell0 = p.cell1 = 0;
			p.blend = 0;
			if ( w->sheet ) {												// one of the allowed quarters
				Random r( Mix( b.seed, F_FRAME ) );
				int some[4], n = 0;
				for ( int q = 0; q < 4; q++ ) if ( w->sheet >> q & 1 ) some[n++] = ( q & 1 ) * 2 + ( q >> 1 );
				p.cell0 = p.cell1 = some[(int)( r.Unit() * n )];
			} else if ( cells > 1 ) {
				Random r( Mix( b.seed, F_FRAME ) );
				const int first = w->startFrame < 0 ? (int)( r.Unit() * cells ) : w->startFrame;
				int step = 0;
				if ( w->frameSeconds > 0 ) {
					const float t = age / w->frameSeconds;
					step = (int)t;
					p.blend = t - step;
				}
				const int d = w->direction < 0 ? -1 : 1;
				p.cell0 = ( ( first + d * step ) % cells + cells ) % cells;
				p.cell1 = w->frameSeconds > 0 ? ( ( first + d * ( step + 1 ) ) % cells + cells ) % cells : p.cell0;
			}
			p.erode = w->erodeMaterial.empty() ? -1 : std::max( 0.0f, std::min( w->erode.Num( age, b.life, Mix( b.seed, F_ERODE ), 0 ), 2.0f ) );
			Frame to;
			if ( w->facing == FA_CAMERA && fabsf( p.pivotV ) > 0.45f && effect.Param( "NICJK_AIM" ) && outer.Place( true, "vfx_aim01", to ) ) {
				const Vec3 way = Sub( to.pos, pos );						// a bolt that stands out from the caster: within 35 degrees of the target
				if ( Len( way ) > 0.12f ) {
					Random		r( Mix( b.seed, F_AIM ) );
					const Vec3	d = Unit( way, f.az ), side = Unit( Cross( fabsf( d.y ) > 0.99f ? Vec3( 1, 0, 0 ) : Vec3( 0, 1, 0 ), d ), Vec3( 1, 0, 0 ) ), over = Cross( d, side );
					const float	a = r.Unit() * 6.28318530718f, o = r.Unit() * 35 * RAD, sign = p.pivotV < 0 ? 1.0f : -1.0f;
					const float	most = Len( way ) * 1.1f / ( 0.5f + fabsf( p.pivotV ) );	// and it ends there
					if ( p.height > most ) {
						p.width *= most / p.height;
						p.height = most;
					}
					p.facing = FA_FLIGHT;
					p.roll = 0;
					p.axis = Mul( Add( Mul( d, cosf( o ) ), Mul( Add( Mul( side, cosf( a ) ), Mul( over, sinf( a ) ) ), sinf( o ) ) ), sign );
				}
			}
			p.order = s.order;
			out.sprites.push_back( p );
		}
		for ( size_t k = 0; k < s.gone.size(); k++ ) DrawRibbon( s, s.gone[k], false, out );
	}
	for ( size_t i = 0; i < arcs.size(); i++ ) DrawArc( *arcs[i], out );
	for ( size_t i = 0; i < models.size(); i++ ) {
		const Shown &m = *models[i];
		const float age = Sec( last - m.begin );
		const Vec3	&k = effect.Size( m.node );
		Mesh g;
		g.def = NULL;
		g.adds = false;
		g.node = m.node;
		g.model = m.model.c_str();
		g.at = effect.Where( m.node );
		g.order = m.order;
		g.scale[0] = k.x; g.scale[1] = k.y; g.scale[2] = k.z;
		g.color[0] = g.color[1] = g.color[2] = g.color[3] = 1;
		m.color.Eval( age, 1, seed, g.color, 4 );
		g.color[3] *= effect.Fade( m.node );
		if ( m.in > 0 && age < m.in ) g.color[3] *= Ease( m.inCurve, age > 0 ? age / m.in : 0 );
		if ( m.stopped && m.out > 0 ) g.color[3] *= 1 - Ease( m.outCurve, std::min( Sec( last - m.end ) / m.out, 1.0f ) );
		if ( g.color[3] > 0 ) out.meshes.push_back( g );
	}
	for ( size_t i = 0; i < effect.GetGraph().nodes.size(); i++ ) {
		const Node &n = effect.GetGraph().nodes[i];
		if ( n.kind != K_LIGHT || !effect.Running( (int)i ) ) continue;
		Value v;
		float c[4] = { 1, 1, 1, 1 };
		const float age = Sec( effect.Now() - effect.Since( (int)i ) );
		Lamp l;
		if ( v.Parse( n.Value( "_fxColor" ), NULL ) ) v.Eval( age, 1, seed, c, 4 );
		const float power = v.Parse( n.Value( "_fxIntensity" ), NULL ) ? v.Num( age, 1, Mix( seed, (uint32_t)( age * 20 ) ), 1 ) : 1;
		l.range = v.Parse( n.Value( "_fxRange" ), NULL ) ? v.Num( age, 1, seed, 1 ) : 1;
		l.pos = effect.Where( (int)i ).pos;
		for ( int q = 0; q < 3; q++ ) l.color[q] = c[q] * power;
		l.node = (int)i;
		if ( power > 0 && l.range > 0 ) out.lamps.push_back( l );
	}
	for ( size_t i = 0; i < throwers.size(); i++ ) DrawThrower( *throwers[i], out );
	for ( size_t i = 0; i < children.size(); i++ ) {
		const size_t from[6] = { out.sprites.size(), out.strips.size(), out.meshes.size(), out.ribbons.size(), out.lamps.size(), out.shines.size() };
		children[i]->run.Draw( out );
		Mark( out.sprites, from[0], children[i]->node );
		Mark( out.strips, from[1], children[i]->node );
		Mark( out.meshes, from[2], children[i]->node );
		Mark( out.ribbons, from[3], children[i]->node );
		Mark( out.lamps, from[4], children[i]->node );
		Mark( out.shines, from[5], children[i]->node );
	}
}

} // namespace swfx
