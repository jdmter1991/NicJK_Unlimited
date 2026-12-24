// A running effect: its events, timers and movers. See swfx.h for the rules.
#include "swfx.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace swfx {

static const int	MAX_EVENTS_PER_ADVANCE = 20000;
static const size_t	MAX_PENDING = 20000;
static const ticks_t CHASE_STEP = TICKS_PER_SECOND / 60;			// how often a mover looks where its moving target is, at least
static const ticks_t EDITOR_TIMEOUT = 10 * TICKS_PER_SECOND;		// what a new group has until somebody changes it

// ---------------------------------------------------------------- places
Vec3 Frame::Point( const Vec3 &p ) const {
	return Vec3( pos.x + p.x * ax.x + p.y * ay.x + p.z * az.x,
				 pos.y + p.x * ax.y + p.y * ay.y + p.z * az.y,
				 pos.z + p.x * ax.z + p.y * ay.z + p.z * az.z );
}

static Vec3 Turn( const Frame &f, const Vec3 &v ) {
	return Vec3( v.x * f.ax.x + v.y * f.ay.x + v.z * f.az.x,
				 v.x * f.ax.y + v.y * f.ay.y + v.z * f.az.y,
				 v.x * f.ax.z + v.y * f.ay.z + v.z * f.az.z );
}

Frame Frame::Turned( const Frame &turn ) const {
	Frame r;
	r.pos = pos;
	r.ax = Turn( *this, turn.ax );
	r.ay = Turn( *this, turn.ay );
	r.az = Turn( *this, turn.az );
	return r;
}

Frame Frame::Child( const Vec3 &offset, const Vec3 &degrees ) const {
	Frame r;
	r.pos = Point( offset );
	if ( !degrees.x && !degrees.y && !degrees.z ) {
		r.ax = ax; r.ay = ay; r.az = az;
		return r;
	}
	// Ry * Rx * Rz, the order SWTOR's rooms use
	const float d = 3.14159265358979f / 180.0f;
	const float sx = sinf( degrees.x * d ), cx = cosf( degrees.x * d ), sy = sinf( degrees.y * d ), cy = cosf( degrees.y * d ),
				sz = sinf( degrees.z * d ), cz = cosf( degrees.z * d );
	r.ax = Turn( *this, Vec3( cy * cz + sy * sx * sz, cx * sz, -sy * cz + cy * sx * sz ) );
	r.ay = Turn( *this, Vec3( -cy * sz + sy * sx * cz, cx * cz, sy * sz + cy * sx * cz ) );
	r.az = Turn( *this, Vec3( sy * cx, -sx, cy * cx ) );
	return r;
}

static Vec3 Plus( const Vec3 &a, const Vec3 &b ) { return Vec3( a.x + b.x, a.y + b.y, a.z + b.z ); }
static Vec3 Minus( const Vec3 &a, const Vec3 &b ) { return Vec3( a.x - b.x, a.y - b.y, a.z - b.z ); }
static Vec3 Times( const Vec3 &a, float k ) { return Vec3( a.x * k, a.y * k, a.z * k ); }
static Vec3 Cross( const Vec3 &a, const Vec3 &b ) { return Vec3( a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x ); }
static float Length( const Vec3 &a ) { return sqrtf( a.x * a.x + a.y * a.y + a.z * a.z ); }

// Turns a frame so that its z axis has this direction and its y axis points up as far as it can.
static void Look( Frame &f, const Vec3 &way ) {
	const float len = Length( way );
	if ( !( len > 1e-6f ) ) {
		return;
	}
	f.az = Times( way, 1 / len );
	f.ax = Cross( fabsf( f.az.y ) > 0.9999f ? Vec3( 0, 0, 1 ) : Vec3( 0, 1, 0 ), f.az );
	f.ax = Times( f.ax, 1 / Length( f.ax ) );
	f.ay = Cross( f.az, f.ax );
}

bool ParseVec3( const char *s, Vec3 &out ) {
	float	v[3];
	int		n = 0;
	if ( !s ) {
		return false;
	}
	while ( *s ) {
		if ( *s == ' ' || *s == '\t' || *s == ',' || *s == '(' || *s == ')' ) {
			s++;
			continue;
		}
		char *end;
		float x = strtof( s, &end );
		if ( end == s || n == 3 || x != x || x > 1e9f || x < -1e9f ) {
			return false;
		}
		v[n++] = x;
		s = end;
	}
	if ( n != 3 ) {
		return false;
	}
	out = Vec3( v[0], v[1], v[2] );
	return true;
}

static float Num( const Node &n, const char *field, float otherwise ) {
	const char *s = n.Value( field );
	char *end;
	if ( !s ) {
		return otherwise;
	}
	float x = strtof( s, &end );
	return end == s || x != x || x > 1e9f || x < -1e9f ? otherwise : x;
}

static bool True( const Node &n, const char *field ) {
	const char *s = n.Value( field );
	return s && ( *s == 't' || *s == 'T' );
}

// ---------------------------------------------------------------- setting up
bool Effect::Later::operator()( const Pending &a, const Pending &b ) const {
	if ( a.at != b.at ) {
		return a.at > b.at;
	}
	return a.order > b.order;
}

Effect::Effect( const Graph &graph, Host &h ) : trace( NULL ), g( graph ), host( h ), parts( graph.nodes.size() ), now( 0 ), order( 0 ),
		done( true ), overrun( false ), ending( false ), unsettled( false ), turning( false ), round( 0 ) {
	for ( size_t i = 0; i < g.nodes.size(); i++ ) {
		const Node &n = g.nodes[i];
		Part &p = parts[i];
		if ( n.start.event != EV_NEVER ) {
			for ( size_t k = 0; k < n.start.nodes.size(); k++ ) parts[n.start.nodes[k]].onStart.push_back( (int)i );
		}
		if ( n.stop.event != EV_NEVER ) {
			for ( size_t k = 0; k < n.stop.nodes.size(); k++ ) parts[n.stop.nodes[k]].onStop.push_back( (int)i );
		}
		p.speed = n.kind == K_EMITTER ? Num( n, "_fxSpeed", 0 ) : 0;
		p.tolerance = Num( n, "_fxTolerance", 0 );
		if ( p.tolerance < 0 ) p.tolerance = 0;
		p.facing = True( n, "_fxFacing" );
		p.attach = n.FindRef( "_fxAttachTo" );
		p.from = n.FindRef( "_fxStartLoc" );
		p.target = n.FindRef( "_fxTargetName" );
		p.influence = Num( n, "_fxOffsetScaleInfluence", 1 );
	}
}

void Effect::SetParam( const std::string &name, const std::string &value ) {
	for ( size_t i = 0; i < params.size(); i++ ) {
		if ( params[i].first == name ) {
			params[i].second = value;
			return;
		}
	}
	params.push_back( std::make_pair( name, value ) );
}

const char *Effect::Param( const char *name ) const {
	for ( size_t i = 0; i < params.size(); i++ ) {
		if ( params[i].first == name ) return params[i].second.c_str();
	}
	return NULL;
}

void Effect::Note( int node, TraceWhat what, Event e ) {
	if ( trace ) {
		TraceEntry t;
		t.at = now; t.node = node; t.what = what; t.event = e;
		trace->push_back( t );
	}
}

// ---------------------------------------------------------------- events
void Effect::Push( ticks_t at, int node, What what ) {
	if ( queue.size() >= MAX_PENDING ) {
		overrun = true;
		return;
	}
	Pending p;
	p.at = at < now ? now : at;
	p.order = order++;
	p.node = node;
	p.what = what;
	p.run = parts[node].run;
	queue.push_back( p );
	std::push_heap( queue.begin(), queue.end(), Later() );
}

void Effect::Fire( int node, Event e ) {
	const Part &p = parts[node];
	Note( node, TR_EVENT, e );
	for ( size_t i = 0; i < p.onStop.size(); i++ ) {
		const When &w = g.nodes[p.onStop[i]].stop;
		if ( w.event == e ) Push( now + w.delay, p.onStop[i], W_STOP );
	}
	for ( size_t i = 0; i < p.onStart.size(); i++ ) {
		const When &w = g.nodes[p.onStart[i]].start;
		if ( w.event == e ) Push( now + w.delay, p.onStart[i], W_START );
	}
}

// A plain entry of the parameter table is a condition: the caller must have given that value.
bool Effect::Allowed( const Node &n ) const {
	for ( size_t i = 0; i < n.params.size() && !n.paramsOff; i++ ) {
		if ( n.params[i].first.empty() || n.params[i].first[0] == '@' ) {
			continue;
		}
		bool ok = false;
		for ( size_t k = 0; k < params.size() && !ok; k++ ) {
			ok = params[k].first == n.params[i].first && params[k].second == n.params[i].second;
		}
		if ( !ok ) {
			return false;
		}
	}
	return true;
}

void Effect::StartPart( int node ) {
	const Node	&n = g.nodes[node];
	Part		&p = parts[node];

	if ( p.running && p.started == now ) {
		return;								// some parts start each other
	}
	if ( !Allowed( n ) ) {
		Note( node, TR_REFUSED, EV_START );
		return;
	}
	p.running = true;
	p.run++;
	p.started = now;
	p.fresh = unsettled = true;
	Begin( node );
	Place( node, true );
	Note( node, TR_START, EV_START );
	host.PartStarted( node );
	if ( n.timeout > 0 ) {
		Push( now + n.timeout, node, W_TIMEOUT );
	}
	if ( n.timer == "TICKER" && n.rate > 0 ) {
		Push( now + n.rate, node, W_TICK );
	} else if ( n.timer == "ONESHOT" && n.rate > 0 && n.kind == K_GROUP ) {
		Push( now + n.rate, node, W_SPENT );
	}
	Fire( node, EV_START );
}

void Effect::StopPart( int node ) {
	Part &p = parts[node];
	if ( !p.running ) {
		return;
	}
	p.running = false;
	p.moving = false;
	movers.erase( std::remove( movers.begin(), movers.end(), node ), movers.end() );
	for ( size_t i = 0; i < changes.size(); i++ ) {		// what it has done so far stays
		if ( changes[i].node == node ) {
			Apply( changes[i] );
			changes.erase( changes.begin() + i-- );
		}
	}
	Note( node, TR_STOP, EV_STOP );
	host.PartStopped( node );
	if ( node == 0 ) {						// what still waits to start belongs to a life that is over
		ending = true;
		std::vector<Pending> keep;
		for ( size_t i = 0; i < queue.size(); i++ ) {
			if ( queue[i].what == W_STOP ) keep.push_back( queue[i] );
		}
		queue.swap( keep );
		std::make_heap( queue.begin(), queue.end(), Later() );
	}
	Fire( node, EV_STOP );
}

void Effect::Start() {
	queue.clear();
	movers.clear();
	changes.clear();
	unsettled = turning = false;
	for ( size_t i = 0; i < parts.size(); i++ ) {
		parts[i].running = parts[i].moving = parts[i].flown = parts[i].fresh = parts[i].pinned = parts[i].along = false;
		parts[i].hang = -1;
		parts[i].run = 0;
	}
	now = 0;
	order = 0;
	done = overrun = ending = false;
	Push( 0, 0, W_START );
	Advance( 0 );
}

// What listens to the main part's stop hears it at once. A delay of the main part itself (ONFXSTOP and a time) keeps the effect in being for that long: for the
// parts that listen to nothing, and for those that begin with the stop, like the sound of something that is switched off.
void Effect::Stop() {
	if ( !done ) {
		const When	&w = g.nodes[0].stop;
		const bool	own = w.event == EV_STOP && ( w.nodes.empty() || ( w.nodes.size() == 1 && !w.nodes[0] ) );
		Push( now, 0, W_STOP );
		if ( own && w.delay > 0 && parts[0].running ) Push( now + w.delay, 0, W_STOP );		// stops nothing any more, but the effect is not over before it
		Advance( 0 );
	}
}

void Effect::End() {
	for ( size_t i = 0; i < parts.size(); i++ ) {
		if ( parts[i].running ) {
			parts[i].running = parts[i].moving = false;
			Note( (int)i, TR_STOP, EV_STOP );
			host.PartStopped( (int)i );
		}
	}
	queue.clear();
	movers.clear();
	changes.clear();
	done = true;
}

// ---------------------------------------------------------------- places and movement
// Several parts can have the name: the one in the same group is meant.
int Effect::Pick( int node, const Ref &r ) const {
	int pick = r.nodes[0];
	for ( size_t i = 0; i < r.nodes.size(); i++ ) {
		if ( g.nodes[r.nodes[i]].owner == g.nodes[node].owner ) {
			pick = r.nodes[i];
			break;
		}
	}
	return pick == node ? -1 : pick;
}

bool Effect::Resolve( int node, const Ref *r, const char *boneField, Frame &out, Vec3 *size ) const {
	if ( size ) *size = Vec3( 1, 1, 1 );
	if ( !r ) {
		return false;
	}
	if ( !r->nodes.empty() ) {
		int pick = Pick( node, *r );
		if ( pick < 0 ) {
			return false;
		}
		out = parts[pick].frame;
		if ( size ) *size = parts[pick].size;
		return true;
	}
	const char *bone = boneField ? g.nodes[node].Value( boneField ) : NULL;
	if ( r->word == "CASTER" || r->word == "TARGET" ) {
		return host.Place( r->word == "TARGET", bone ? bone : "", out );
	}
	return false;
}

bool Effect::MoverTarget( int node, Vec3 &out ) const {
	Frame f;
	if ( !Resolve( node, parts[node].target, "_fxTargetBoneName", f ) ) {
		return false;
	}
	out = f.pos;
	return true;
}

static bool Held( const Ref *r ) { return r && ( !r->nodes.empty() || r->word == "CASTER" || r->word == "TARGET" ); }

// Where one gets by following what parts hang on: 1 is the caster, 2 the target, 0 neither.
int Effect::Root( int node, const Ref *r ) const {
	for ( int depth = 0; r && !r->nodes.empty() && depth < 64; depth++ ) {
		node = Pick( node, *r );
		if ( node < 0 ) return 0;
		r = Held( parts[node].attach ) ? parts[node].attach : parts[node].from;
		if ( !Held( r ) ) return 1;							// a part without a place begins at the caster
	}
	return !r ? 0 : r->word == "CASTER" ? 1 : r->word == "TARGET" ? 2 : 0;
}

bool Effect::Spans() const {
	for ( size_t i = 0; i < parts.size(); i++ ) {
		const Node	&n = g.nodes[i];
		const Part	&p = parts[i];
		const Ref	*from = Held( p.attach ) ? p.attach : p.from, *to = p.target;
		if ( n.kind == K_ARC || ( n.kind == K_TRANSFORMER && !True( n, "_trIgnorePosition" ) && !True( n, "_trUseOffsetPosition" ) ) ) {
			from = Held( p.from ) ? p.from : n.FindRef( "_fxAssetName" );
			to = n.FindRef( "_fxTargetLoc" );
		} else if ( p.speed > 0 ) {
			if ( Held( p.from ) ) from = p.from;
		} else if ( n.kind != K_ZAP && !p.facing ) {
			continue;
		}
		const int a = Held( from ) ? Root( (int)i, from ) : 1, b = Root( (int)i, to );
		if ( a && b && a != b ) return true;
	}
	return false;
}

// A part on one figure that names the other one, while both are the same: a power that somebody uses on himself.
bool Effect::Oneself( int node ) const {
	const Part	&p = parts[node];
	Frame		a, b;
	return Root( node, Held( p.attach ) ? p.attach : p.from ) + Root( node, p.target ) == 3 && host.Place( false, "", a ) && host.Place( true, "", b ) &&
		Length( Minus( a.pos, b.pos ) ) < 0.001f;
}

// From what it hangs on, or where it began, to its own place. A scale there makes its offset and its own size grow.
void Effect::Hang( int node, bool keep ) {
	Part		&p = parts[node];
	const Vec3	&k = p.baseSize, pos = p.frame.pos;
	const float	influence = p.influence;
	const Vec3	z = TurnedSize( k, p.turn );

	p.frame = p.base;
	if ( keep ) {											// a mover's place is worked out elsewhere
		if ( p.facing ) Look( p.frame, Minus( p.legTo, p.legFrom ) );
		p.frame.pos = pos;
		p.frame = p.frame.Child( Vec3(), p.turn );
	} else {
		p.frame = p.frame.Child( Vec3( p.offset.x * ( 1 + ( k.x - 1 ) * influence ), p.offset.y * ( 1 + ( k.y - 1 ) * influence ),
			p.offset.z * ( 1 + ( k.z - 1 ) * influence ) ), p.turn );
	}
	p.size = Vec3( p.scale.x * z.x, p.scale.y * z.y, p.scale.z * z.z );
}

void Effect::Place( int node, bool first ) {
	Part	&p = parts[node];
	Frame	f;

	Locate( node, first );
	if ( Param( "NICJK_AIM" ) ) Aim( node );
	p.unturned = p.frame;
	if ( g.nodes[node].kind == K_EMITTER && host.Turned( node, now - p.started, f ) ) {
		p.frame = p.unturned.Turned( f );
		turning = true;
	}
}

// A cutscene knows where its victim stands, so its bolts end at places so many units ahead of the caster. In a fight they go to the target.
void Effect::Aim( int node ) {
	Part	&p = parts[node];
	Frame	f;

	if ( p.offset.z < 0.5f || p.moving || p.flown || p.pinned || Root( node, p.attach ) != 1 || !host.Place( true, "vfx_aim01", f ) ) return;
	const float	spread = (float)atof( Param( "NICJK_AIM" ) ), off = sqrtf( p.offset.x * p.offset.x + p.offset.y * p.offset.y ), k = off > spread ? spread / off : 1;
	p.frame.pos = Plus( f.pos, Plus( Times( p.base.ax, p.offset.x * k ), Times( p.base.ay, p.offset.y * k ) ) );
}

// The same without the turns of its own definition.
void Effect::Locate( int node, bool first ) {
	Part		&p = parts[node];
	Frame		f;
	Vec3		k, to;

	if ( first ) {
		p.moving = p.flown = false;
		if ( p.speed > 0 && p.hang < 0 ) {
			if ( Resolve( node, p.from, "_fxStartLocBone", f, &k ) || Resolve( node, p.attach, "_fxAttachBone", f, &k ) ) {
				p.base = f;
				p.baseSize = k;
			}
			if ( MoverTarget( node, to ) ) {
				Hang( node, false );
				const int side = Held( p.attach ) ? Root( node, p.attach ) : 0;
				p.carried = side && side == Root( node, p.target );
				p.moving = true;
				p.leg = false;
				p.legFrom = p.frame.pos;
				p.legTo = to;
				if ( std::find( movers.begin(), movers.end(), node ) == movers.end() ) movers.push_back( node );
				Hang( node, true );
				return;
			}
		}
	}
	if ( p.moving || p.flown ) {
		if ( p.flown && MoverTarget( node, to ) ) p.frame.pos = to;
		Hang( node, true );
		return;
	}
	const int by = p.hang >= 0 ? p.hang : node;				// an attacher has its own field of this name
	if ( Resolve( by, parts[by].attach, "_fxAttachBone", f, &k ) ||
			( first && p.hang < 0 && ( Resolve( node, p.from, "_fxStartLocBone", f, &k ) || host.Place( false, "", f ) ) ) ) {
		p.base = f;											// attached to nothing: it stays where it began
		p.baseSize = k;
	}
	Hang( node, false );
	if ( p.pinned ) p.frame.pos = p.pin;
	const bool target = !p.along && p.facing && !Oneself( node ) && MoverTarget( node, to );
	if ( p.along || target ) {
		p.frame.ax = p.base.ax;
		p.frame.ay = p.base.ay;
		p.frame.az = p.base.az;
		Look( p.frame, target ? Minus( to, p.frame.pos ) : p.way );
		p.frame = p.frame.Child( Vec3(), p.turn );
	}
}

// ---------------------------------------------------------------- transformers, arcs, faders, attachers
char CurveOf( const char *name ) {
	return !name ? 'L' : !strcmp( name, "SMOOTH" ) || !strcmp( name, "TWIST" ) ? 'S' : !strcmp( name, "EASE_IN" ) || !strcmp( name, "SQUARE" ) ? 'I' :
		!strcmp( name, "EASE_OUT" ) || !strcmp( name, "INV_SQUARE" ) ? 'O' : !strcmp( name, "HOLD" ) ? 'H' : 'L';
}
float Ease( char curve, float x ) {
	switch ( curve ) {
	case 'I': return x * x;
	case 'O': return 1 - ( 1 - x ) * ( 1 - x );
	case 'S': return x * x * ( 3 - 2 * x );
	case 'H': return x < 1 ? 0.0f : 1.0f;
	default: return x;
	}
}
Vec3 TurnedSize( const Vec3 &k, const Vec3 &degrees ) {
	if ( ( k.x == k.y && k.y == k.z ) || ( !degrees.x && !degrees.y && !degrees.z ) ) return k;
	const Frame r = Frame().Child( Vec3(), degrees );
	return Vec3( Length( Vec3( r.ax.x * k.x, r.ax.y * k.y, r.ax.z * k.z ) ), Length( Vec3( r.ay.x * k.x, r.ay.y * k.y, r.ay.z * k.z ) ),
		Length( Vec3( r.az.x * k.x, r.az.y * k.y, r.az.z * k.z ) ) );
}
static ticks_t Ticks( const Node &n, const char *field ) {
	const char *s = n.Value( field );
	ticks_t t = 0;
	return s && ParseTicks( s, t ) && t > 0 ? t : 0;
}

// What a part does to others when it starts, and its own values as the source gives them.
void Effect::Begin( int node ) {
	const Node	&n = g.nodes[node];
	Part		&p = parts[node];

	if ( n.kind != K_TRANSFORMER && n.kind != K_ARC && n.kind != K_FADER && n.kind != K_ATTACHER ) {
		p.offset = p.turn = Vec3();
		p.scale = Vec3( 1, 1, 1 );
		// a part that is not attached begins at _fxStartLoc with an offset of its own; the other one is often a leftover
		const bool fly = p.speed > 0 && Held( n.FindRef( "_fxStartLoc" ) );
		if ( Held( n.FindRef( "_fxAttachTo" ) ) && !fly ) ParseVec3( n.Value( "_fxAttachPosition" ), p.offset );
		else if ( ParseVec3( n.Value( "_fxStartLocOffset" ), p.offset ) && !fly && !p.offset.x && !p.offset.y && !p.offset.z ) ParseVec3( n.Value( "_fxAttachPosition" ), p.offset );
		// the same with its turn, only that a projector always takes the one of the attachment
		Vec3 own;
		ParseVec3( n.Value( "_fxAttachRotation" ), p.turn );
		if ( !Held( n.FindRef( "_fxAttachTo" ) ) && n.kind != K_PROJECTOR && ParseVec3( n.Value( "_fxRotation" ), own ) && ( own.x || own.y || own.z ) ) p.turn = own;
		ParseVec3( n.Value( "_fxScale" ), p.scale );
		p.fade = 1;
		p.pinned = p.along = false;
		p.hang = -1;
		for ( size_t i = 0; i < changes.size(); i++ ) {		// one that began just before it acts on the new life of the part
			if ( changes[i].asset == node ) {
				for ( int c = 0; c < 4; c++ ) changes[i].channel[c].added = Vec3();
			}
		}
		return;
	}
	const Ref *r = n.FindRef( n.kind == K_ATTACHER ? "_fxAttachThis" : "_fxAssetName" );
	const int asset = r && !r->nodes.empty() ? Pick( node, *r ) : -1;
	if ( asset < 0 ) {
		return;
	}
	Part &a = parts[asset];
	if ( n.kind == K_ATTACHER || n.kind == K_ARC ) Update();			// where the other part is at this very moment, not in the last frame
	if ( n.kind == K_ATTACHER ) {
		a.hang = node;
		a.offset = a.turn = Vec3();
		if ( Held( n.FindRef( "_fxAttachTo" ) ) ) {
			ParseVec3( n.Value( "_fxAttachPosition" ), a.offset );
			ParseVec3( n.Value( "_fxAttachRotation" ), a.turn );
		} else {											// let go: it stays where it is
			a.base = a.unturned;
			for ( int k = 0; k < 3; k++ ) (&a.baseSize.x)[k] = (&a.scale.x)[k] ? (&a.size.x)[k] / (&a.scale.x)[k] : 1;
		}
		a.moving = a.flown = a.pinned = a.along = false;
		movers.erase( std::remove( movers.begin(), movers.end(), asset ), movers.end() );
		return;
	}

	for ( size_t i = 0; i < changes.size(); i++ ) {
		if ( changes[i].node == node ) changes.erase( changes.begin() + i-- );
	}
	Change c;
	c.node = node;
	c.asset = asset;
	c.passes = 1;
	c.back = c.world = c.tangent = false;
	c.arc = 0;
	c.start = a.frame.pos;
	for ( int i = 0; i < 4; i++ ) {
		c.channel[i].mode = 0;
		for ( int k = 0; k < 3; k++ ) c.channel[i].there[k] = c.channel[i].home[k] = 'L';
	}
	if ( n.kind == K_ARC ) {
		c.length = Ticks( n, "_fxDuration" );
		c.arc = Num( n, "_fxArcSize", 0 );
		c.world = true;
		c.tangent = True( n, "_fxRotateWithArc" );
		Push( now + c.length / 2, node, W_APEX );
		Push( now + c.length, node, W_ARRIVED );
	} else if ( n.kind == K_FADER ) {
		c.length = Ticks( n, "_mfDuration" );
		c.passes = (int)Num( n, "_mfRepeatCount", 1 );
		c.back = True( n, "_mfReverse" );
		c.channel[3].mode = 'a';
		c.channel[3].from.x = Num( n, "_mfStart", 1 );
		c.channel[3].to.x = Num( n, "_mfTarget", 0 );
		c.channel[3].there[0] = CurveOf( n.Value( "_mfCurveType" ) );
		c.channel[3].home[0] = CurveOf( n.Value( "_mfReverseCurve" ) );
	} else {
		static const char *const what[3] = { "Position", "Rotation", "Scale" };
		static const char *const axis[3] = { "_X", "_Y", "_Z" };
		const bool one = !n.Value( "_trUseOneCurveType" ) || True( n, "_trUseOneCurveType" ), oneBack = True( n, "_trUseOneReverseCurve" );
		const Ref *places[2] = { n.FindRef( "_fxStartLoc" ), n.FindRef( "_fxTargetLoc" ) };
		Frame f;
		c.length = Ticks( n, "_trDuration" );
		c.passes = (int)Num( n, "_trRepeatCount", 1 );
		c.back = True( n, "_trReverse" );
		c.world = Resolve( node, places[0], "_fxStartLocBone", f ) || Resolve( node, places[1], "_fxTargetLocBone", f );
		for ( int i = 0; i < 3; i++ ) {
			const std::string w = what[i];
			Change::Channel &h = c.channel[i];
			if ( True( n, ( "_trIgnore" + w ).c_str() ) ) {
				if ( i == 0 ) c.world = false;
				continue;
			}
			h.mode = True( n, ( "_trUseOffset" + w ).c_str() ) ? 'o' : 'a';
			if ( h.mode == 'o' ) {
				ParseVec3( n.Value( ( "_trOffset" + w ).c_str() ), h.to );
				if ( i == 0 ) c.world = false;
			} else {
				ParseVec3( n.Value( ( "_trStart" + w ).c_str() ), h.from );
				ParseVec3( n.Value( ( "_trTarget" + w ).c_str() ), h.to );
			}
			for ( int k = 0; k < 3; k++ ) {
				h.there[k] = CurveOf( n.Value( one ? "_trCurveType" : ( "_trCurve" + w + axis[k] ).c_str() ) );
				h.home[k] = CurveOf( n.Value( oneBack ? "_trReverseCurveType" : ( "_trReverseCurve" + w + axis[k] ).c_str() ) );
			}
		}
	}
	if ( c.passes < 1 ) c.passes = 1;
	changes.push_back( c );
	Apply( changes.back() );						// it stays in the list for this moment: the other part may start after it
}

// Brings the other part to where it should be now. False when the change is complete.
bool Effect::Apply( Change &c ) {
	const Node	&n = g.nodes[c.node];
	Part		&a = parts[c.asset];
	const ticks_t t = now - parts[c.node].started;
	const bool	over = c.length <= 0 || t / c.length >= c.passes;
	const bool	home = c.back && ( over ? c.passes - 1 : t / c.length ) % 2 == 1;
	const float	part = over ? 1.0f : (float)( (double)( t % c.length ) / c.length );

	for ( int i = 0; i < 4; i++ ) {
		Change::Channel &h = c.channel[i];
		float x[3];
		if ( !h.mode ) continue;
		for ( int k = 0; k < 3; k++ ) x[k] = home ? 1 - Ease( h.home[k], part ) : Ease( h.there[k], part );
		if ( i == 3 ) {
			a.fade = h.from.x + ( h.to.x - h.from.x ) * x[0];
			continue;
		}
		if ( i == 0 && c.world ) continue;
		Vec3 &own = i == 0 ? a.offset : i == 1 ? a.turn : a.scale;
		if ( h.mode == 'a' ) {
			own = Vec3( h.from.x + ( h.to.x - h.from.x ) * x[0], h.from.y + ( h.to.y - h.from.y ) * x[1], h.from.z + ( h.to.z - h.from.z ) * x[2] );
		} else {
			const Vec3 add( h.to.x * x[0], h.to.y * x[1], h.to.z * x[2] );
			own = Plus( own, Minus( add, h.added ) );
			h.added = add;
		}
	}
	if ( c.world ) {
		const bool	arc = n.kind == K_ARC;
		Vec3		from = c.start, to = c.start, off;
		Frame		f;
		if ( Resolve( c.node, n.FindRef( "_fxStartLoc" ), "_fxStartLocBone", f ) ) {
			if ( arc ) ParseVec3( n.Value( "_fxOffset" ), off );
			else off = c.channel[0].from;
			from = f.Point( off );
		}
		off = Vec3();
		if ( Resolve( c.node, n.FindRef( "_fxTargetLoc" ), "_fxTargetLocBone", f ) ) {
			if ( arc ) ParseVec3( n.Value( "_fxTargetOffset" ), off );
			else off = c.channel[0].to;
			to = f.Point( off );
		}
		const float x = home ? 1 - Ease( c.channel[0].home[0], part ) : Ease( c.channel[0].there[0], part );
		const Vec3 way = Minus( to, from );
		a.pin = Plus( from, Times( way, x ) );
		a.pin.y += c.arc * 4 * x * ( 1 - x );
		a.pinned = true;
		if ( a.moving ) {
			a.moving = false;
			movers.erase( std::remove( movers.begin(), movers.end(), c.asset ), movers.end() );
		}
		a.along = c.tangent;
		if ( c.tangent ) a.way = Vec3( way.x, way.y + c.arc * 4 * ( 1 - 2 * x ), way.z );
	}
	return !over;
}

// The places of all parts at this moment.
void Effect::Update() {
	for ( size_t i = 0; i < changes.size(); i++ ) Apply( changes[i] );
	PlaceAll();
}

void Effect::PlaceAll() {
	round++;
	for ( size_t i = 0; i < parts.size(); i++ ) PlaceTree( (int)i, 0 );
}

// The same once nothing more happens at this moment.
void Effect::Settle() {
	for ( size_t i = 0; i < changes.size(); i++ ) {
		if ( !Apply( changes[i] ) ) changes.erase( changes.begin() + i-- );
	}
	PlaceAll();
	for ( size_t i = 0; i < parts.size() && unsettled; i++ ) {
		if ( parts[i].fresh ) {
			parts[i].fresh = false;
			host.PartPlaced( (int)i );
		}
	}
	unsettled = false;
}

// A part's place after the place of what it hangs on. Some parts hang on each other.
void Effect::PlaceTree( int node, int depth ) {
	Part &p = parts[node];
	if ( p.placed == round || depth > 64 ) {
		return;
	}
	p.placed = round;
	if ( !p.run ) {
		return;
	}
	const int	by = p.hang >= 0 ? p.hang : node;
	const Ref	*const needs[] = { parts[by].attach, p.fresh ? p.from : NULL, p.facing ? p.target : NULL };
	for ( int i = 0; i < 3; i++ ) {
		if ( !needs[i] || needs[i]->nodes.empty() ) continue;
		const int on = Pick( i ? node : by, *needs[i] );
		if ( on >= 0 ) PlaceTree( on, depth + 1 );
	}
	Place( node, p.fresh );						// also after its stop: particles may still hang on it
}

static double Distance( const Vec3 &a, const Vec3 &b ) {
	const double x = (double)b.x - a.x, y = (double)b.y - a.y, z = (double)b.z - a.z;
	return sqrt( x * x + y * y + z * z );
}

// Keeps the mover's straight piece up to date. False when it has nothing to go to.
bool Effect::Leg( int node ) {
	Part &p = parts[node];
	Vec3 to;
	if ( !p.moving || !MoverTarget( node, to ) ) {
		return false;
	}
	if ( !p.leg || to.x != p.legTo.x || to.y != p.legTo.y || to.z != p.legTo.z ) {
		p.legFrom = p.carried ? Plus( p.frame.pos, Minus( to, p.legTo ) ) : p.frame.pos;
		p.legTo = to;
		p.legStart = now;
		p.leg = true;
	}
	return true;
}

void Effect::Move() {
	for ( size_t i = 0; i < movers.size(); i++ ) {
		Part &p = parts[movers[i]];
		if ( !p.moving || !p.leg ) {
			continue;
		}
		const double len = Distance( p.legFrom, p.legTo ), gone = p.speed * ( (double)( now - p.legStart ) / TICKS_PER_SECOND );
		const float k = gone >= len ? 1.0f : (float)( gone / len );
		p.frame.pos = Plus( p.legFrom, Times( Minus( p.legTo, p.legFrom ), k ) );
	}
}

void Effect::Advance( ticks_t dt ) {
	const ticks_t	end = now + ( dt < 0 ? 0 : dt );
	int				events = 0;

	while ( !done ) {
		// the next thing that happens: a waiting event or a mover that arrives
		ticks_t at = end;
		int		arrives = -1;
		bool	look = false;
		if ( !movers.empty() && ( turning || !changes.empty() ) && ( now / CHASE_STEP + 1 ) * CHASE_STEP < end ) {
			at = ( now / CHASE_STEP + 1 ) * CHASE_STEP;
			look = true;
		}
		for ( size_t i = 0; i < movers.size(); i++ ) {
			if ( !Leg( movers[i] ) ) {
				continue;
			}
			const Part &p = parts[movers[i]];
			const double way = Distance( p.legFrom, p.legTo ) - p.tolerance;
			ticks_t t = p.legStart + ( way <= 0 ? 0 : (ticks_t)( way / p.speed * TICKS_PER_SECOND + 0.5 ) );
			if ( t < now ) {
				t = now;
			}
			if ( t <= at && ( arrives < 0 || t < at ) ) {
				at = t;
				arrives = movers[i];
			}
		}
		bool queued = !queue.empty() && queue.front().at <= at;
		if ( queued ) {
			at = queue.front().at;
		}
		if ( at > now ) {
			if ( unsettled ) Settle();
			now = at;
			Move();
		}
		if ( ++events > MAX_EVENTS_PER_ADVANCE || overrun ) {
			overrun = true;
			End();
			return;
		}
		if ( queued ) {
			Pending p = queue.front();
			std::pop_heap( queue.begin(), queue.end(), Later() );
			queue.pop_back();
			Part &q = parts[p.node];
			switch ( p.what ) {
			case W_START: StartPart( p.node ); break;
			case W_STOP: StopPart( p.node ); break;
			case W_TIMEOUT:
				if ( q.running && q.run == p.run ) {
					const Node &n = g.nodes[p.node];
					const size_t before = queue.size();
					Fire( p.node, EV_TIMEOUT );
					if ( p.node == 0 || ( queue.size() == before && ( n.timeoutGiven || n.timeout != EDITOR_TIMEOUT ) ) ) Push( now, p.node, W_STOP );
				}
				break;
			case W_SPENT:
				if ( q.running && q.run == p.run ) {
					StopPart( p.node );
				}
				break;
			case W_APEX:
				if ( q.running && q.run == p.run ) Fire( p.node, EV_ARC_APEX );
				break;
			case W_ARRIVED:
				if ( q.running && q.run == p.run ) {
					Fire( p.node, EV_TARGET_ACHIEVED );
					Fire( p.node, EV_TARGETING_COMPLETE );
				}
				break;
			case W_TICK:
				if ( q.running && q.run == p.run ) {
					Fire( p.node, EV_TICK );
					Push( now + g.nodes[p.node].rate, p.node, W_TICK );
				}
				break;
			}
		} else if ( arrives >= 0 ) {
			parts[arrives].moving = false;
			parts[arrives].flown = true;
			movers.erase( std::remove( movers.begin(), movers.end(), arrives ), movers.end() );
			Fire( arrives, EV_TARGET_ACHIEVED );
			Fire( arrives, EV_TARGETING_COMPLETE );
		} else if ( look ) {						// nothing happened, but the targets have moved
			Settle();
			events--;
		} else {
			break;
		}
		if ( ending && queue.empty() ) {
			End();
		}
	}
	now = end;
	Settle();
}

} // namespace swfx
