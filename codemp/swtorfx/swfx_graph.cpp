// The effect graph: read from the source .fxspec, or from its compiled text. See swfx.h.
#include "swfx.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace swfx {

// ---------------------------------------------------------------- limits (the same as in tools/swtorfx/nodexml.py)
static const size_t	MAX_SOURCE_BYTES = 16 * 1024 * 1024;
static const int	MAX_XML_NODES = 400000;
static const int	MAX_XML_DEPTH = 32;

static const int	TEXT_VERSION = 2;

// ---------------------------------------------------------------- names
static const struct { const char *list, *name; } kinds[K_COUNT] = {
	{ "_fxMasterGroup", "master" }, { "_fxList", "group" }, { "_fxEmitterList", "emitter" }, { "_fxLightningList", "zap" },
	{ "_fxModelList", "model" }, { "_fxProjectorList", "projector" }, { "_fxLightList", "light" },
	{ "_fx3DSoundList", "sound3d" }, { "_fxSoundList", "sound" }, { "_fxTransformerList", "transformer" },
	{ "_fxTransformArcList", "arc" }, { "_fxAttacherList", "attacher" }, { "_fxFollowerList", "follower" },
	{ "_fxModelFaderList", "fader" }
};

static const char *events[EV_COUNT] = {
	"NEVER", "ONFXSTART", "ONFXSTOP", "ONFXTIMEOUT", "ONFXTICK", "ONTARGETACHIEVED", "ONTARGETINGCOMPLETE",
	"ONTRANSFORMARCAPEX", "ONANIMATIONNOTE"
};

static const char *refFields[] = {
	"_fxAttachTo", "_fxStartLoc", "_fxTargetLoc", "_fxTargetName", "_fxAssetName", "_fxAttachThis", "Follow_Target", "_fxLightName"
};
static const char *places[] = { "", "DEFAULT", "CASTER", "TARGET", "NOTHING", "NOTARGET" };

static const char *typedFields[] = {
	"_fxName", "_fxOwnerName", "_fxStartFxName", "_fxStopFxName", "_fxWhenToStart", "_fxWhenToStop", "_fxStartDelay", "_fxStopDelay",
	"_fxTimeOut", "_fxTimerType", "_fxFireRate", "_fxStartIF", "_fxCheckDynData"
};
// What a running effect wrote into the file when it was saved, and editor leftovers. Never the state of an instance.
static const char *runState[] = {
	"_fxState", "_fxRunState", "_fxStartTick", "_fxStopTick", "_fxTickCounter", "_fxTimer", "_fxTimeoutTimer", "_fxStartDelayTimer",
	"_fxStopDelayTimer", "_fxAttachDelayTimer", "_fxLoadTimer", "_fxCollidedTrajectory", "_fxCollidedMaterial", "_fxCollidedPosition",
	"_fxCollidedNormal", "_fxCollidedRoom", "_fxCollidedTime", "_fxExpiredPosition", "_fxCurrentlyAttachedTo", "_fxDebug",
	"_fxPreloading", "_fxCaster", "_fxTarget", "_fxDynData", "_mfCounter", "_mfReversing", "_mfTimer", "_mfTotalFrameTime",
	"_mfLastDiffuseColor", "_DEPRECATED_fxSoundHandle"
};

static const struct { Kind kind; const char *field, *value; } dictionary[] = {
#define SWFX_DICT( kind, field, value ) { kind, field, value },
#include "swfx_fields.inc"
#undef SWFX_DICT
};
static const int DICT_COUNT = sizeof( dictionary ) / sizeof( dictionary[0] );

template<int N> static bool In( const char *( &list )[N], const std::string &s ) {
	for ( int i = 0; i < N; i++ ) {
		if ( s == list[i] ) {
			return true;
		}
	}
	return false;
}

const char *KindName( Kind k ) { return k >= 0 && k < K_COUNT ? kinds[k].name : "?"; }
const char *EventName( Event e ) { return e >= 0 && e < EV_COUNT ? events[e] : "?"; }

static bool FindEvent( const std::string &s, Event &out ) {
	for ( int i = 0; i < EV_COUNT; i++ ) {
		if ( s == events[i] ) {
			out = (Event)i;
			return true;
		}
	}
	return false;
}

static const char *DictValue( Kind kind, const std::string &field ) {
	for ( int i = 0; i < DICT_COUNT; i++ ) {
		if ( dictionary[i].kind == kind && field == dictionary[i].field ) {
			return dictionary[i].value;
		}
	}
	return NULL;
}

const char *Node::Value( const char *field ) const {
	for ( size_t i = 0; i < fields.size(); i++ ) {
		if ( fields[i].first == field ) {
			return fields[i].second.c_str();
		}
	}
	for ( size_t i = 0; i < absent.size(); i++ ) {
		if ( absent[i] == field ) {
			return NULL;
		}
	}
	return DictValue( kind, field );
}

const Ref *Node::FindRef( const char *field ) const {
	for ( size_t i = 0; i < refs.size(); i++ ) {
		if ( refs[i].field == field ) {
			return &refs[i];
		}
	}
	return NULL;
}

bool ParseTicks( const std::string &raw, ticks_t &out ) {
	const char	*s = raw.c_str();
	bool		neg = false;
	int			part[3], digits;
	static const int maxDigits[3] = { 8, 4, 4 };

	while ( *s == ' ' || ( *s >= '\t' && *s <= '\r' ) ) s++;
	if ( *s == '-' ) { neg = true; s++; }
	for ( int i = 0; i < 3; i++ ) {
		part[i] = 0;
		for ( digits = 0; *s >= '0' && *s <= '9' && digits < maxDigits[i]; digits++ ) {
			part[i] = part[i] * 10 + ( *s++ - '0' );
		}
		if ( !digits || ( i < 2 && *s++ != ':' ) ) {
			return false;
		}
	}
	ticks_t v = ( (ticks_t)part[0] * 3600 + part[1] * 60 + part[2] ) * TICKS_PER_SECOND;
	if ( *s == '.' ) {
		ticks_t unit = TICKS_PER_SECOND / 10;
		for ( s++; *s >= '0' && *s <= '9'; unit /= 10 ) {
			v += ( *s++ - '0' ) * unit;
		}
	}
	while ( *s == ' ' || ( *s >= '\t' && *s <= '\r' ) ) s++;
	if ( *s ) {
		return false;
	}
	out = neg ? -v : v;
	return true;
}

// ---------------------------------------------------------------- the nodeWClasses XML
struct Xml {
	std::string			tag, name, id, text;		// name and id: the attributes the format uses
	std::vector<Xml *>	kids;
};

static void PutUtf8( std::string &out, uint32_t c ) {
	if ( c < 0x80 ) {
		out += (char)c;
	} else if ( c < 0x800 ) {
		out += (char)( 0xC0 | ( c >> 6 ) );
		out += (char)( 0x80 | ( c & 63 ) );
	} else if ( c < 0x10000 ) {
		out += (char)( 0xE0 | ( c >> 12 ) );
		out += (char)( 0x80 | ( ( c >> 6 ) & 63 ) );
		out += (char)( 0x80 | ( c & 63 ) );
	} else {
		out += (char)( 0xF0 | ( c >> 18 ) );
		out += (char)( 0x80 | ( ( c >> 12 ) & 63 ) );
		out += (char)( 0x80 | ( ( c >> 6 ) & 63 ) );
		out += (char)( 0x80 | ( c & 63 ) );
	}
}

static bool Utf16ToUtf8( const unsigned char *d, size_t len, bool big, std::string &out ) {
	if ( len & 1 ) {
		return false;
	}
	out.reserve( len / 2 + 16 );
	for ( size_t i = 0; i + 1 < len; i += 2 ) {
		uint32_t c = big ? ( d[i] << 8 | d[i + 1] ) : ( d[i] | d[i + 1] << 8 );
		if ( c >= 0xD800 && c < 0xDC00 ) {
			if ( i + 3 >= len ) {
				return false;
			}
			uint32_t e = big ? ( d[i + 2] << 8 | d[i + 3] ) : ( d[i + 2] | d[i + 3] << 8 );
			if ( e < 0xDC00 || e > 0xDFFF ) {
				return false;
			}
			c = 0x10000 + ( ( c - 0xD800 ) << 10 ) + ( e - 0xDC00 );
			i += 2;
		} else if ( c >= 0xDC00 && c < 0xE000 ) {
			return false;
		}
		if ( !c ) {
			return false;
		}
		PutUtf8( out, c );
	}
	return true;
}

class XmlReader {
public:
	XmlReader( const std::string &t ) : s( t ), i( 0 ), root( NULL ) {}
	~XmlReader() { for ( size_t k = 0; k < all.size(); k++ ) delete all[k]; }

	bool Read( std::string &error ) {
		std::vector<Xml *> stack;
		while ( i < s.size() ) {
			if ( s[i] != '<' ) {
				size_t e = s.find( '<', i );
				if ( e == std::string::npos ) e = s.size();
				std::string t;
				if ( !Text( i, e, t ) ) return Fail( error, "bad character reference" );
				if ( stack.empty() ) {
					if ( t.find_first_not_of( " \t\r\n" ) != std::string::npos ) return Fail( error, "text outside the root element" );
				} else if ( stack.back()->kids.empty() ) {
					stack.back()->text += t;			// text after a child means nothing in this format
				}
				i = e;
			} else if ( !s.compare( i, 4, "<!--" ) ) {
				size_t e = s.find( "-->", i + 4 );
				if ( e == std::string::npos ) return Fail( error, "open comment" );
				i = e + 3;
			} else if ( !s.compare( i, 2, "<?" ) ) {
				size_t e = s.find( "?>", i + 2 );
				if ( e == std::string::npos ) return Fail( error, "open instruction" );
				i = e + 2;
			} else if ( !s.compare( i, 2, "<!" ) ) {
				return Fail( error, "document types and entities are not allowed" );
			} else if ( !s.compare( i, 2, "</" ) ) {
				size_t e = s.find( '>', i );
				if ( e == std::string::npos || stack.empty() ) return Fail( error, "stray end tag" );
				std::string t = s.substr( i + 2, e - i - 2 );
				while ( !t.empty() && Space( t[t.size() - 1] ) ) t.erase( t.size() - 1 );
				if ( t != stack.back()->tag ) return Fail( error, "end tag does not match" );
				stack.pop_back();
				i = e + 1;
			} else {
				bool closed;
				if ( (int)all.size() >= MAX_XML_NODES || (int)stack.size() >= MAX_XML_DEPTH ) return Fail( error, "document too large or too deep" );
				Xml *n = new Xml;
				all.push_back( n );
				if ( !Tag( *n, closed ) ) return Fail( error, "bad tag" );
				if ( !stack.empty() ) {
					stack.back()->kids.push_back( n );
				} else if ( root ) {
					return Fail( error, "more than one root element" );
				} else {
					root = n;
				}
				if ( !closed ) stack.push_back( n );
			}
		}
		if ( !root || !stack.empty() ) return Fail( error, "document ends too early" );
		return true;
	}
	const Xml *Root() const { return root; }

private:
	const std::string	&s;
	size_t				i;
	Xml					*root;
	std::vector<Xml *>	all;

	static bool Space( char c ) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
	bool Fail( std::string &error, const char *why ) {
		char at[48];
		snprintf( at, sizeof( at ), " at %u", (unsigned)i );
		error = std::string( "bad XML: " ) + why + at;
		return false;
	}
	bool Text( size_t a, size_t b, std::string &out ) {
		for ( ; a < b; a++ ) {
			if ( s[a] != '&' ) {
				out += s[a];
				continue;
			}
			size_t e = s.find( ';', a );
			if ( e == std::string::npos || e >= b || e - a > 10 ) return false;
			std::string n = s.substr( a + 1, e - a - 1 );
			if ( n == "amp" ) out += '&';
			else if ( n == "lt" ) out += '<';
			else if ( n == "gt" ) out += '>';
			else if ( n == "quot" ) out += '"';
			else if ( n == "apos" ) out += '\'';
			else if ( n.size() > 1 && n[0] == '#' ) {
				char *end;
				bool hex = n[1] == 'x';
				unsigned long c = strtoul( n.c_str() + ( hex ? 2 : 1 ), &end, hex ? 16 : 10 );
				if ( *end || !c || c > 0x10FFFF || ( c >= 0xD800 && c < 0xE000 ) ) return false;
				PutUtf8( out, (uint32_t)c );
			} else {
				return false;
			}
			a = e;
		}
		return true;
	}
	bool Tag( Xml &n, bool &closed ) {
		size_t a = ++i;
		while ( i < s.size() && !Space( s[i] ) && s[i] != '>' && s[i] != '/' ) i++;
		n.tag = s.substr( a, i - a );
		if ( n.tag.empty() ) return false;
		for ( ;; ) {
			while ( i < s.size() && Space( s[i] ) ) i++;
			if ( i >= s.size() ) return false;
			if ( s[i] == '>' ) { i++; closed = false; return true; }
			if ( s[i] == '/' ) { closed = true; i += 2; return i <= s.size() && s[i - 1] == '>'; }
			a = i;
			while ( i < s.size() && s[i] != '=' && !Space( s[i] ) && s[i] != '>' ) i++;
			std::string key = s.substr( a, i - a );
			while ( i < s.size() && Space( s[i] ) ) i++;
			if ( i >= s.size() || s[i] != '=' ) return false;
			i++;
			while ( i < s.size() && Space( s[i] ) ) i++;
			if ( i >= s.size() || ( s[i] != '\'' && s[i] != '"' ) ) return false;
			char q = s[i++];
			size_t e = s.find( q, i );
			if ( e == std::string::npos ) return false;
			std::string v;
			if ( !Text( i, e, v ) ) return false;
			i = e + 1;
			if ( key == "name" ) n.name = v;
			else if ( key == "id" ) n.id = v;
		}
	}
};

static const Xml *Field( const Xml *n, const char *name ) {
	for ( size_t i = 0; i < n->kids.size(); i++ ) {
		if ( n->kids[i]->tag == "f" && n->kids[i]->name == name ) {
			return n->kids[i];
		}
	}
	return NULL;
}
static std::string Raw( const Xml *n, const char *name ) {
	const Xml *f = Field( n, name );
	return f ? f->text : std::string();
}
static const Xml *Child( const Xml *n, const char *tag ) {
	for ( size_t i = 0; i < n->kids.size(); i++ ) {
		if ( n->kids[i]->tag == tag ) {
			return n->kids[i];
		}
	}
	return NULL;
}

// ---------------------------------------------------------------- source -> graph
static std::string Low( std::string s ) {		// ASCII only, as in tools/swtorfx
	for ( size_t i = 0; i < s.size(); i++ ) {
		if ( s[i] >= 'A' && s[i] <= 'Z' ) s[i] += 32;
	}
	return s;
}

class Builder {
public:
	Builder( Graph &gr ) : g( gr ) {}

	void Add( Kind kind, const Xml *x ) {
		items.push_back( std::make_pair( kind, x ) );
		by[Raw( x, "_fxName" )].push_back( (int)items.size() - 1 );
		loose[Low( Raw( x, "_fxName" ) )].push_back( (int)items.size() - 1 );
	}

	void Build() {
		g.nodes.resize( items.size() );
		for ( size_t i = 0; i < items.size(); i++ ) {
			One( (int)i );
		}
	}

private:
	Graph	&g;
	std::vector< std::pair<Kind, const Xml *> > items;
	std::map< std::string, std::vector<int> > by, loose;

	void Bad( const char *code, int node, const std::string &field, const std::string &value ) {
		Problem p;
		p.code = code; p.node = node; p.field = field; p.value = value;
		g.problems.push_back( p );
	}
	std::vector<int> Find( Node &n, const char *field, const std::string &name ) {
		std::map< std::string, std::vector<int> >::const_iterator it = by.find( name );
		if ( it != by.end() ) {
			return it->second;
		}
		if ( !name.empty() ) {				// about 25 references differ from the name in letter case only
			it = loose.find( Low( name ) );
			if ( it != loose.end() ) {
				Bad( "letter-case", (int)( &n - &g.nodes[0] ), field, name );
				return it->second;
			}
			n.unresolved.push_back( std::make_pair( std::string( field ), name ) );
		}
		return std::vector<int>();
	}
	ticks_t Time( int node, const Xml *x, const char *field ) {
		std::string raw = Raw( x, field );
		ticks_t t = 0;
		if ( raw.find_first_not_of( " \t\r\n\v\f" ) == std::string::npos ) {
			return 0;
		}
		if ( !ParseTicks( raw, t ) ) {
			Bad( "bad-time", node, field, raw );
			g.nodes[node].fields.push_back( std::make_pair( std::string( field ), raw ) );
			return 0;
		}
		return t;
	}
	void ReadWhen( int node, const Xml *x, const char *ev, const char *ref, const char *delay, When &w ) {
		std::string e = Raw( x, ev );
		if ( e.empty() ) {
			e = "NEVER";
		}
		if ( !FindEvent( e, w.event ) ) {
			Bad( "unknown-event", node, ev, e );
			g.nodes[node].fields.push_back( std::make_pair( std::string( ev ), e ) );
			w.event = EV_NEVER;
		}
		w.delay = Time( node, x, delay );
		w.nodes = Find( g.nodes[node], ref, Raw( x, ref ) );
	}
	void One( int i ) {
		const Xml	*x = items[i].second;
		Node		&n = g.nodes[i];

		n.kind = items[i].first;
		n.name = Raw( x, "_fxName" );
		n.owner = Find( n, "_fxOwnerName", Raw( x, "_fxOwnerName" ) );
		ReadWhen( i, x, "_fxWhenToStart", "_fxStartFxName", "_fxStartDelay", n.start );
		ReadWhen( i, x, "_fxWhenToStop", "_fxStopFxName", "_fxStopDelay", n.stop );
		n.timeout = Time( i, x, "_fxTimeOut" );
		n.rate = Time( i, x, "_fxFireRate" );
		n.timer = Raw( x, "_fxTimerType" );
		if ( n.timer.empty() ) {
			n.timer = "NEVERFIRE";
		}

		const Xml *f = Field( x, "_fxStartIF" );
		if ( f && !f->kids.empty() ) {
			std::vector<std::string> keys, vals;
			for ( size_t k = 0; k < f->kids.size(); k++ ) {
				if ( f->kids[k]->tag == "k" ) keys.push_back( f->kids[k]->text );
				else if ( f->kids[k]->tag == "e" ) vals.push_back( f->kids[k]->text );
			}
			if ( keys.size() != vals.size() || keys.size() + vals.size() != f->kids.size() ) {
				Bad( "bad-parameter-table", i, "_fxStartIF", "" );
			}
			for ( size_t k = 0; k < keys.size() && k < vals.size(); k++ ) {
				n.params.push_back( std::make_pair( keys[k], vals[k] ) );
			}
			std::string on = Low( Raw( x, "_fxCheckDynData" ) );
			size_t a = on.find_first_not_of( " \t\r\n\v\f" ), b = on.find_last_not_of( " \t\r\n\v\f" );
			n.paramsOff = !n.params.empty() && ( a == std::string::npos || on.substr( a, b - a + 1 ) != "true" );
		}

		std::set<std::string> seen;
		for ( size_t k = 0; k < x->kids.size(); k++ ) {
			const Xml *y = x->kids[k];
			if ( y->tag != "f" || In( typedFields, y->name ) || In( runState, y->name ) ) {
				continue;
			}
			if ( !seen.insert( y->name ).second ) {
				Bad( "repeated-field", i, y->name, y->text );
				continue;
			}
			if ( !y->kids.empty() ) {
				Bad( "nested-field", i, y->name, "" );
				continue;
			}
			if ( In( refFields, y->name ) ) {
				Ref r;
				r.field = y->name;
				if ( In( places, y->text ) ) {
					r.word = y->text.empty() ? "-" : y->text;
				} else {
					r.nodes = Find( n, r.field.c_str(), y->text );
					if ( r.nodes.empty() ) {
						r.word = "?";
					}
				}
				n.refs.push_back( r );
			} else {
				const char *d = DictValue( n.kind, y->name );
				if ( !d || y->text != d ) {
					n.fields.push_back( std::make_pair( y->name, y->text ) );
				}
			}
		}
		for ( int k = 0; k < DICT_COUNT; k++ ) {
			if ( dictionary[k].kind == n.kind && !seen.count( dictionary[k].field ) ) {
				n.absent.push_back( dictionary[k].field );
			}
		}
	}
};

bool GraphFromSource( const char *path, const void *data, size_t len, Graph &g, std::string &error ) {
	const unsigned char	*d = (const unsigned char *)data;
	std::string			text;

	g = Graph();
	if ( len > MAX_SOURCE_BYTES ) {
		error = "file too large";
		return false;
	}
	bool ok = true;
	if ( len >= 2 && d[0] == 0xFF && d[1] == 0xFE ) ok = Utf16ToUtf8( d + 2, len - 2, false, text );
	else if ( len >= 2 && d[0] == 0xFE && d[1] == 0xFF ) ok = Utf16ToUtf8( d + 2, len - 2, true, text );
	else if ( len >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF ) text.assign( (const char *)d + 3, len - 3 );
	else if ( len >= 2 && d[0] == '<' && !d[1] ) ok = Utf16ToUtf8( d, len, false, text );
	else if ( len >= 2 && !d[0] && d[1] == '<' ) ok = Utf16ToUtf8( d, len, true, text );
	else text.assign( (const char *)d, len );
	if ( !ok ) {
		error = "bad UTF-16 text";
		return false;
	}

	XmlReader r( text );
	if ( !r.Read( error ) ) {
		return false;
	}
	const Xml *root = r.Root(), *classes = Child( root, "classes" ), *marshal = Child( root, "marshalData" ), *node = NULL;
	bool isSpec = false;
	if ( root->tag != "nodeWClasses" ) {
		error = "root element is not nodeWClasses";
		return false;
	}
	for ( size_t i = 0; classes && i < classes->kids.size(); i++ ) {
		isSpec = isSpec || classes->kids[i]->text == "_FxSpec";
	}
	if ( !isSpec ) {
		error = "not an _FxSpec";
		return false;
	}
	int count = 0;
	for ( size_t i = 0; marshal && i < marshal->kids.size(); i++ ) {
		if ( marshal->kids[i]->tag == "node" ) {
			node = marshal->kids[i];
			count++;
		}
	}
	if ( count != 1 ) {
		error = "expected one node in marshalData";
		return false;
	}

	g.path = path ? path : "";
	g.sha256 = Sha256Hex( data, len );
	g.size = len;
	g.nodeId = node->id;
	g.display = Raw( node, "displayName" );
	g.specKey = Raw( node, "SpecKey" );
	g.specName = Raw( node, "SpecName" );
	g.doc = Raw( node, "DisplayDescription" );

	Builder b( g );
	const Xml *master = Field( node, "_fxMasterGroup" );
	if ( !master ) {
		error = "no master group";
		return false;
	}
	b.Add( K_MASTER, master );
	for ( int k = K_GROUP; k < K_COUNT; k++ ) {
		for ( size_t i = 0; i < node->kids.size(); i++ ) {
			const Xml *f = node->kids[i];
			for ( size_t j = 0; f->tag == "f" && f->name == kinds[k].list && j < f->kids.size(); j++ ) {
				if ( f->kids[j]->tag == "e" ) {
					b.Add( (Kind)k, f->kids[j] );
				}
			}
		}
	}
	for ( size_t i = 0; i < node->kids.size(); i++ ) {
		const Xml *f = node->kids[i];
		size_t l = f->name.size();
		bool known = false;
		for ( int k = 0; k < K_COUNT; k++ ) {
			known = known || f->name == kinds[k].list;
		}
		if ( f->tag == "f" && !known && l > 4 && !f->name.compare( l - 4, 4, "List" ) && !f->kids.empty() ) {
			Problem p;
			p.code = "unknown-list"; p.node = -1; p.field = f->name;
			g.problems.push_back( p );
		}
	}
	b.Build();
	return true;
}

// ---------------------------------------------------------------- values that a caller gives
// The records' own values are written by hand: "0:00:00.400\r\n", "#.5,.75,1.0,0.3,\r\n".
static std::string Clean( const std::string &s ) {
	const size_t a = s.find_first_not_of( " \t\r\n\v\f" ), b = s.find_last_not_of( " \t\r\n\v\f," );
	return a == std::string::npos || b == std::string::npos || b < a ? std::string() : s.substr( a, b - a + 1 );
}

static void SetField( Node &n, const std::string &field, const std::string &value ) {
	for ( size_t i = 0; i < n.fields.size(); i++ ) {
		if ( n.fields[i].first == field ) {
			n.fields[i].second = value;
			return;
		}
	}
	n.fields.push_back( std::make_pair( field, value ) );
}

bool ApplyParams( const Graph &from, const Pairs &given, Graph &to ) {
	bool changed = false;
	for ( size_t i = 0; i < from.nodes.size(); i++ ) {
		const Node &n = from.nodes[i];
		for ( size_t k = 0; k < n.params.size() && !n.paramsOff; k++ ) {
			const std::string &name = n.params[k].first, &field = n.params[k].second;
			std::string value;
			if ( name.empty() || name[0] != '@' || field.empty() || In( refFields, field ) ) {
				continue;
			}
			for ( size_t q = 0; q < given.size(); q++ ) {			// the last one counts, as with Effect::SetParam
				if ( given[q].first == name ) value = Clean( given[q].second );
			}
			ticks_t		time = 0;
			const bool	timed = field == "_fxStartDelay" || field == "_fxStopDelay" || field == "_fxTimeOut" || field == "_fxFireRate";
			if ( value.empty() || ( timed && !ParseTicks( value, time ) ) || ( !timed && field != "_fxTimerType" && In( typedFields, field ) ) ) {
				continue;
			}
			if ( !changed ) {
				to = from;
				changed = true;
			}
			Node &m = to.nodes[i];
			if ( field == "_fxStartDelay" ) m.start.delay = time;
			else if ( field == "_fxStopDelay" ) m.stop.delay = time;
			else if ( field == "_fxTimeOut" ) {
				m.timeout = time;
				m.timeoutGiven = true;
			}
			else if ( field == "_fxFireRate" ) m.rate = time;
			else if ( field == "_fxTimerType" ) m.timer = value;
			else SetField( m, field, value );
		}
	}
	return changed;
}

// ---------------------------------------------------------------- the .swfx text
static void Quote( std::string &out, const std::string &s ) {
	out += '"';
	for ( size_t i = 0; i < s.size(); i++ ) {
		switch ( s[i] ) {
		case '\\': out += "\\\\"; break;
		case '"': out += "\\\""; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default: out += s[i];
		}
	}
	out += '"';
}

static void Number( std::string &out, long long v ) {
	char b[32];
	snprintf( b, sizeof( b ), "%lld", v );
	out += b;
}

static void Ids( std::string &out, const std::vector<int> &v ) {
	for ( size_t i = 0; i < v.size(); i++ ) {
		out += ' ';
		Number( out, v[i] );
	}
}

static void PutWhen( std::string &out, const char *op, const When &w ) {
	out += op;
	out += events[w.event];
	out += ' ';
	Number( out, w.delay );
	Ids( out, w.nodes );
	out += '\n';
}

void GraphToText( const Graph &g, std::string &o ) {
	o.clear();
	o += "swfx ";
	Number( o, TEXT_VERSION );
	o += ' ';
	Number( o, SWFX_DICTIONARY );
	o += "\nsrc ";
	Quote( o, g.path );
	o += ' ' + g.sha256 + ' ';
	Number( o, (long long)g.size );
	o += "\nid ";
	Quote( o, g.display ); o += ' ';
	Quote( o, g.specKey ); o += ' ';
	Quote( o, g.specName ); o += ' ';
	Quote( o, g.nodeId ); o += '\n';
	if ( !g.doc.empty() ) {
		o += "doc ";
		Quote( o, g.doc );
		o += '\n';
	}
	for ( size_t i = 0; i < g.nodes.size(); i++ ) {
		const Node &n = g.nodes[i];
		o += "n ";
		o += kinds[n.kind].name;
		o += ' ';
		Quote( o, n.name );
		o += '\n';
		if ( !n.owner.empty() ) {
			o += 'o';
			Ids( o, n.owner );
			o += '\n';
		}
		PutWhen( o, "s ", n.start );
		PutWhen( o, "x ", n.stop );
		if ( n.timeout || n.rate || n.timer != "NEVERFIRE" ) {
			o += "t ";
			Number( o, n.timeout );
			o += ' ' + n.timer + ' ';
			Number( o, n.rate );
			o += '\n';
		}
		for ( size_t k = 0; k < n.refs.size(); k++ ) {
			o += "r " + n.refs[k].field;
			if ( !n.refs[k].nodes.empty() ) {
				Ids( o, n.refs[k].nodes );
			} else {
				o += ' ' + n.refs[k].word;
			}
			o += '\n';
		}
		for ( size_t k = 0; k < n.params.size(); k++ ) {
			o += "d ";
			Quote( o, n.params[k].first );
			o += ' ';
			Quote( o, n.params[k].second );
			o += '\n';
		}
		if ( n.paramsOff ) {
			o += "c\n";
		}
		for ( size_t k = 0; k < n.fields.size(); k++ ) {
			o += "f " + n.fields[k].first + ' ';
			Quote( o, n.fields[k].second );
			o += '\n';
		}
		for ( size_t k = 0; k < n.absent.size(); k++ ) {
			o += "- " + n.absent[k] + '\n';
		}
		for ( size_t k = 0; k < n.unresolved.size(); k++ ) {
			o += "u " + n.unresolved[k].first + ' ';
			Quote( o, n.unresolved[k].second );
			o += '\n';
		}
	}
}

static bool SplitLine( const char *s, const char *end, std::vector<std::string> &w ) {
	w.clear();
	while ( s < end ) {
		if ( *s == ' ' ) {
			s++;
			continue;
		}
		w.push_back( std::string() );
		std::string &t = w.back();
		if ( *s != '"' ) {
			while ( s < end && *s != ' ' ) t += *s++;
			continue;
		}
		for ( s++; s < end && *s != '"'; s++ ) {
			if ( *s != '\\' ) {
				t += *s;
				continue;
			}
			if ( ++s >= end ) return false;
			switch ( *s ) {
			case 'n': t += '\n'; break;
			case 'r': t += '\r'; break;
			case 't': t += '\t'; break;
			case '\\': case '"': t += *s; break;
			default: return false;
			}
		}
		if ( s >= end ) return false;
		s++;
	}
	return true;
}

static bool ToInt( const std::string &s, long long &v ) {
	char *end;
	v = strtoll( s.c_str(), &end, 10 );
	return !s.empty() && !*end;
}

static bool ToIds( const std::vector<std::string> &w, size_t from, std::vector<int> &out ) {
	for ( ; from < w.size(); from++ ) {
		long long v;
		if ( !ToInt( w[from], v ) || v < 0 || v > MAX_XML_NODES ) return false;
		out.push_back( (int)v );
	}
	return true;
}

static bool IdsInRange( const std::vector<int> &v, size_t n ) {
	for ( size_t i = 0; i < v.size(); i++ ) {
		if ( (size_t)v[i] >= n ) return false;
	}
	return true;
}

bool GraphFromText( const char *data, size_t len, Graph &g, std::string &error ) {
	std::vector<std::string> w;
	const char	*s = data, *end = data + len;
	int			line = 0;
	char		why[64];

	g = Graph();
	while ( s < end ) {
		const char *e = (const char *)memchr( s, '\n', end - s );
		if ( !e ) e = end;
		line++;
		bool ok = SplitLine( s, e, w );
		s = e + 1;
		long long a = 0, b = 0;
		if ( ok && line == 1 ) {
			ok = w.size() == 3 && w[0] == "swfx" && ToInt( w[1], a ) && ToInt( w[2], b ) && a == TEXT_VERSION && b == SWFX_DICTIONARY;
			if ( !ok ) {
				error = "not a .swfx of this version";
				return false;
			}
			continue;
		}
		if ( ok && w.empty() ) {
			continue;
		}
		Node *n = g.nodes.empty() ? NULL : &g.nodes.back();
		const std::string op = ok ? w[0] : "";
		if ( op == "src" ) {
			ok = w.size() == 4 && ToInt( w[3], a );
			if ( ok ) { g.path = w[1]; g.sha256 = w[2]; g.size = (size_t)a; }
		} else if ( op == "id" ) {
			ok = w.size() == 5;
			if ( ok ) { g.display = w[1]; g.specKey = w[2]; g.specName = w[3]; g.nodeId = w[4]; }
		} else if ( op == "doc" ) {
			ok = w.size() == 2;
			if ( ok ) g.doc = w[1];
		} else if ( op == "n" ) {
			ok = w.size() == 3 && g.nodes.size() < (size_t)MAX_XML_NODES;
			int k = 0;
			while ( ok && k < K_COUNT && w[1] != kinds[k].name ) k++;
			ok = ok && k < K_COUNT;
			if ( ok ) {
				g.nodes.push_back( Node() );
				g.nodes.back().kind = (Kind)k;
				g.nodes.back().name = w[2];
			}
		} else if ( !n ) {
			ok = false;
		} else if ( op == "o" ) {
			ok = ToIds( w, 1, n->owner );
		} else if ( op == "s" || op == "x" ) {
			When &t = op == "s" ? n->start : n->stop;
			ok = w.size() >= 3 && FindEvent( w[1], t.event ) && ToInt( w[2], a ) && ToIds( w, 3, t.nodes );
			t.delay = a;
		} else if ( op == "t" ) {
			ok = w.size() == 4 && ToInt( w[1], a ) && ToInt( w[3], b );
			if ( ok ) { n->timeout = a; n->timer = w[2]; n->rate = b; }
		} else if ( op == "r" ) {
			Ref r;
			ok = w.size() >= 3;
			if ( ok ) {
				r.field = w[1];
				if ( w[2][0] >= '0' && w[2][0] <= '9' ) ok = ToIds( w, 2, r.nodes );
				else r.word = w[2];
				n->refs.push_back( r );
			}
		} else if ( op == "d" || op == "f" || op == "u" ) {
			ok = w.size() == 3;
			if ( ok ) ( op == "d" ? n->params : op == "f" ? n->fields : n->unresolved ).push_back( std::make_pair( w[1], w[2] ) );
		} else if ( op == "c" ) {
			ok = w.size() == 1;
			n->paramsOff = true;
		} else if ( op == "-" ) {
			ok = w.size() == 2;
			if ( ok ) n->absent.push_back( w[1] );
		} else {
			ok = false;
		}
		if ( !ok ) {
			snprintf( why, sizeof( why ), "bad line %d", line );
			error = why;
			return false;
		}
	}
	for ( size_t i = 0; i < g.nodes.size(); i++ ) {
		const Node &n = g.nodes[i];
		bool ok = IdsInRange( n.owner, g.nodes.size() ) && IdsInRange( n.start.nodes, g.nodes.size() ) && IdsInRange( n.stop.nodes, g.nodes.size() );
		for ( size_t k = 0; k < n.refs.size(); k++ ) ok = ok && IdsInRange( n.refs[k].nodes, g.nodes.size() );
		if ( !ok ) {
			error = "a node number is out of range";
			return false;
		}
	}
	if ( g.nodes.empty() || g.nodes[0].kind != K_MASTER ) {
		error = "no master group";
		return false;
	}
	return true;
}

// ---------------------------------------------------------------- SHA-256 (FIPS 180-4)
std::string Sha256Hex( const void *data, size_t len ) {
	static const uint32_t K[64] = {
		0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
		0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
		0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
		0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
		0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
		0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
	uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
	const unsigned char *d = (const unsigned char *)data;
	size_t blocks = ( len + 9 + 63 ) / 64;
#define ROR( x, n ) ( ( x ) >> ( n ) | ( x ) << ( 32 - ( n ) ) )
	for ( size_t b = 0; b < blocks; b++ ) {
		uint32_t w[64], v[8];
		for ( int i = 0; i < 64; i++ ) {
			size_t p = b * 64 + i;
			uint32_t c = p < len ? d[p] : p == len ? 0x80 : 0;
			if ( b == blocks - 1 && i >= 56 ) c = (uint32_t)( ( (uint64_t)len * 8 >> ( 8 * ( 63 - i ) ) ) & 255 );
			if ( !( i & 3 ) ) w[i >> 2] = 0;
			w[i >> 2] |= c << ( 24 - 8 * ( i & 3 ) );
		}
		for ( int i = 16; i < 64; i++ ) {
			w[i] = w[i - 16] + ( ROR( w[i - 15], 7 ) ^ ROR( w[i - 15], 18 ) ^ w[i - 15] >> 3 ) + w[i - 7] +
				( ROR( w[i - 2], 17 ) ^ ROR( w[i - 2], 19 ) ^ w[i - 2] >> 10 );
		}
		memcpy( v, h, sizeof( v ) );
		for ( int i = 0; i < 64; i++ ) {
			uint32_t t1 = v[7] + ( ROR( v[4], 6 ) ^ ROR( v[4], 11 ) ^ ROR( v[4], 25 ) ) + ( ( v[4] & v[5] ) ^ ( ~v[4] & v[6] ) ) + K[i] + w[i];
			uint32_t t2 = ( ROR( v[0], 2 ) ^ ROR( v[0], 13 ) ^ ROR( v[0], 22 ) ) + ( ( v[0] & v[1] ) ^ ( v[0] & v[2] ) ^ ( v[1] & v[2] ) );
			memmove( v + 1, v, 7 * sizeof( v[0] ) );
			v[4] += t1;
			v[0] = t1 + t2;
		}
		for ( int i = 0; i < 8; i++ ) h[i] += v[i];
	}
#undef ROR
	char out[65];
	for ( int i = 0; i < 8; i++ ) snprintf( out + i * 8, 9, "%08x", h[i] );
	return out;
}

} // namespace swfx
