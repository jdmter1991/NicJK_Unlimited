/*
===========================================================================
World of Warcraft particle emitters, played as they are in WoW.

A model exported by wow.export may come with a text file next to it,
<model>.m2fx, that holds the full data of its M2 particle emitters (the stock
.efx made from the same emitters can only approximate them: two keys per
value, no particles that stay with their bone). This module simulates those
emitters with the rules of the M2 format - fixed 60 Hz steps, three-key
colour / alpha / size curves, plane and sphere emitters, world-space or
bone-space particles, flipbook cells, spin, drag, gravity - and draws them as
camera-facing quads.

It is optional and separate from the game's own effect system:
  cg_m2fx 0            off: the stock .efx of the model is played instead
  cg_m2fxColorScale    brightness of the sprites (the renderer draws poly
                       colours brighter than their value)
  cg_m2fxAttach 1      particles of world-space emitters stay on their bolt too (0: left behind, as in WoW)
  cg_m2fxDebug 1       draws the model axes at each attached emitter set

Models without an .m2fx file are not affected in any way.
===========================================================================
*/

#include "cg_local.h"
#include "ghoul2/G2.h"

#define M2FX_MAX_FILES		256
#define M2FX_MAX_PARTS		16		// per file
#define M2FX_MAX_EMITTERS	32		// per file
#define M2FX_MAX_KEYS		32
#define M2FX_MAX_CURVE		8
#define M2FX_MAX_LOOPS		64
#define M2FX_MAX_BILLBOARDS	8		// per file
#define M2FX_MAX_BB_VERTS	16
#define M2FX_MAX_RIBBONS	8		// per file
#define M2FX_MAX_EDGES		64		// per ribbon
#define M2FX_MAX_PARTICLES	256		// per emitter
#define M2FX_MAX_INSTANCES	512
#define M2FX_TICK			( 1.0f / 60.0f )
#define M2FX_MAX_CATCHUP	0.25f	// seconds simulated at most per frame

// particle emitter flags of the M2 format
#define M2F_VELOCITY_ORIENT		0x4
#define M2F_WORLD_SPACE			0x10
#define M2F_HEMISPHERE_UP		0x100
#define M2F_NEGATE_SPIN_RANDOM	0x200
#define M2F_CLAMP_TAIL_TO_AGE	0x400
#define M2F_XY_QUAD				0x1000
#define M2F_RANDOM_TEXTURE		0x10000
#define M2F_HEAD_STYLE			0x20000
#define M2F_TAIL_STYLE			0x40000
#define M2F_UNSCALED_SIZE_VAR	0x80000
#define M2F_RANDOM_FLIPBOOK		0x200000

enum {
	M2TR_SPEED, M2TR_SPEEDVAR, M2TR_VERTICAL, M2TR_HORIZONTAL, M2TR_GRAVITY, M2TR_LIFE, M2TR_RATE,
	M2TR_LENGTH, M2TR_WIDTH, M2TR_ZSOURCE, M2TR_ENABLED, M2TR_COUNT
};

static const char *s_trackNames[M2TR_COUNT] = {
	"emissionSpeed", "speedVariation", "verticalRange", "horizontalRange", "gravity", "lifespan", "emissionRate",
	"emissionAreaLength", "emissionAreaWidth", "zSource", "enabled"
};

typedef struct m2fxTrack_s {
	int		globalSeq;		// -1: plays on the model's own time
	int		interpolation;
	int		numKeys;
	float	times[M2FX_MAX_KEYS];	// milliseconds
	float	values[M2FX_MAX_KEYS];
} m2fxTrack_t;

typedef struct m2fxCurve_s {
	int		numKeys;
	float	times[M2FX_MAX_CURVE];		// 0..1 of the particle's life
	float	values[M2FX_MAX_CURVE][3];
} m2fxCurve_t;

typedef struct m2fxEmitter_s {
	int			part;
	qhandle_t	shader;
	qhandle_t	layerShaders[8];		// multi-texture emitters: variants of the three-layer shader, one per particle
	int			numLayerShaders;
	unsigned	flags;
	int			blend, type, headTail, rows, cols;
	vec3_t		pos;					// WoW axes, yards
	qboolean	hasFrame;				// the emitter has its own place and axes in the game model (a posed bone)
	vec3_t		mpos;					// game units
	vec3_t		eaxis[3];				// the emitter's x, y, z as directions in the game model
	float		lifeVary, rateVary, scaleVary[2];
	float		baseSpin, baseSpinVary, spin, spinVary;
	float		drag, tailLength, colorMult, alphaMult, zSourceOverride;
	qboolean	compressedGravity;
	m2fxCurve_t	color, alpha, size, headCell, tailCell;
	m2fxTrack_t	tracks[M2TR_COUNT];
} m2fxEmitter_t;

typedef struct m2fxPart_s {
	char	bolt[MAX_QPATH];
	vec3_t	origin;			// the bolt point in the game model, game units
	float	scale;			// game units per WoW yard
	vec3_t	axis[3];		// WoW x, y, z as directions in the game model
	int		numLoops;
	float	loops[M2FX_MAX_LOOPS];
} m2fxPart_t;

// a section of the model WoW turns to face the camera (billboard bone)
typedef struct m2fxBillboard_s {
	int			part;
	qhandle_t	shader;
	vec3_t		center;							// game model units
	int			numVerts, numIndexes;
	float		verts[M2FX_MAX_BB_VERTS][4];	// left, up (game units), u, v
	int			indexes[M2FX_MAX_BB_VERTS * 3];
	m2fxTrack_t	scale;
	m2fxTrack_t	spin;							// degrees, in the plane of the screen
} m2fxBillboard_t;

// a ribbon emitter: a strip of edges its emitter leaves behind; the emitter follows the model's loop
// along a sampled path (game model units, with its up axis)
typedef struct m2fxRibbon_s {
	int			part;
	qhandle_t	shader;
	int			blend, rows, cols;
	float		rate, life;			// edges a second, seconds an edge lasts
	vec3_t		color;				// 0..1
	m2fxTrack_t	alpha, above, below, visible;	// heights in yards
	float		loopMs, stepMs;
	int			numSamples;
	float		*samples;			// x y z ux uy uz per sample
} m2fxRibbon_t;

typedef struct m2fxRibbonState_s {
	int		count;
	float	spawnAcc;
	vec3_t	pos[M2FX_MAX_EDGES];	// newest first; the part's model space (attached) or the world
	vec3_t	up[M2FX_MAX_EDGES];
	float	age[M2FX_MAX_EDGES];
} m2fxRibbonState_t;

typedef struct m2fxFile_s {
	char			name[MAX_QPATH];
	qboolean		valid;
	int				numBillboards;
	m2fxBillboard_t	billboards[M2FX_MAX_BILLBOARDS];
	int				numRibbons;
	m2fxRibbon_t	ribbons[M2FX_MAX_RIBBONS];
	int				animFrames, animFps;	// the model's own loop (a weapon with moving parts)
	int				numParts, numEmitters;
	m2fxPart_t		parts[M2FX_MAX_PARTS];
	m2fxEmitter_t	emitters[M2FX_MAX_EMITTERS];
} m2fxFile_t;

typedef struct m2fxParticle_s {
	vec3_t	pos, vel;		// world space, or the part's model space for bone-space emitters
	float	age, life;
	float	sx, sy;
	float	spin0, spinRate;
	int		cell;
	int		variant;		// which layer shader (start and speed of the scrolling layers)
} m2fxParticle_t;

typedef struct m2fxEmitterState_s {
	int				count;
	float			spawnAcc;
	m2fxParticle_t	p[M2FX_MAX_PARTICLES];
} m2fxEmitterState_t;

typedef struct m2fxInstance_s {
	qboolean			inUse;
	int					file, key, part;
	int					lastTime;		// cg.time of the last update
	float				timeAcc;
	unsigned			tick;
	float				clockMs;
	m2fxEmitterState_t	*emitters;		// one per emitter of the file (only those of this part are used)
	m2fxRibbonState_t	*ribbons;		// one per ribbon of the file
	qboolean			ribbonsAttached;
} m2fxInstance_t;

static m2fxFile_t		*s_files[M2FX_MAX_FILES];
static int				s_numFiles;
static m2fxInstance_t	s_instances[M2FX_MAX_INSTANCES];
static vmCvar_t			cg_m2fx, cg_m2fxColorScale, cg_m2fxGamma, cg_m2fxAttach, cg_m2fxDebug;
static qboolean			s_attachAll;	// this run: world-space emitters are kept on their bolt too
static qboolean			s_registered;

// ---- deterministic random numbers (the same generator as the model viewer) ------------------------------------------

static unsigned M2FX_Hash3( unsigned a, unsigned b, unsigned c ) {
	unsigned h = 0x811C9DC5u;
	h = ( h ^ a ) * 0x01000193u;
	h = ( h ^ b ) * 0x01000193u;
	h = ( h ^ c ) * 0x01000193u;
	h ^= h >> 15;
	return h;
}

static float M2FX_Rand( unsigned *state ) {
	unsigned t;
	*state += 0x6D2B79F5u;
	t = *state;
	t = ( t ^ ( t >> 15 ) ) * ( t | 1u );
	t ^= t + ( t ^ ( t >> 7 ) ) * ( t | 61u );
	return (float)( ( t ^ ( t >> 14 ) ) / 4294967296.0 );
}

#define R11( s ) ( M2FX_Rand( s ) * 2.0f - 1.0f )

// ---- reading the file -----------------------------------------------------------------------------------------------

static float M2FX_Float( const char **p ) {
	return (float)atof( COM_ParseExt( p, qtrue ) );
}

static int M2FX_Int( const char **p ) {
	return atoi( COM_ParseExt( p, qtrue ) );
}

static void M2FX_ReadCurve( const char **p, m2fxCurve_t *c, int width ) {
	int i, k, n = M2FX_Int( p );

	c->numKeys = 0;
	for ( i = 0; i < n; i++ ) {
		float t = M2FX_Float( p );
		float v[3] = { 0, 0, 0 };
		for ( k = 0; k < width; k++ ) {
			v[k] = M2FX_Float( p );
		}
		if ( c->numKeys < M2FX_MAX_CURVE ) {
			c->times[c->numKeys] = t;
			VectorCopy( v, c->values[c->numKeys] );
			c->numKeys++;
		}
	}
}

static qboolean M2FX_ParseEmitter( const char **p, m2fxFile_t *f, int part ) {
	m2fxEmitter_t	*e;
	const char		*token;
	m2fxEmitter_t	scratch;

	e = ( f->numEmitters < M2FX_MAX_EMITTERS ) ? &f->emitters[f->numEmitters] : &scratch;
	memset( e, 0, sizeof( *e ) );
	e->part = part;
	e->rows = e->cols = 1;
	e->colorMult = e->alphaMult = 1.0f;
	e->zSourceOverride = -1.0f;

	token = COM_ParseExt( p, qtrue );
	if ( token[0] != '{' ) {
		return qfalse;
	}
	while ( 1 ) {
		token = COM_ParseExt( p, qtrue );
		if ( !token[0] ) {
			return qfalse;
		}
		if ( token[0] == '}' ) {
			break;
		}
		if ( !Q_stricmp( token, "shader" ) ) {
			e->shader = trap->R_RegisterShader( COM_ParseExt( p, qfalse ) );
		} else if ( !Q_stricmp( token, "flags" ) ) {
			e->flags = (unsigned)strtoul( COM_ParseExt( p, qfalse ), NULL, 10 );
		} else if ( !Q_stricmp( token, "blend" ) ) {
			e->blend = M2FX_Int( p );
		} else if ( !Q_stricmp( token, "emitter" ) ) {
			e->type = M2FX_Int( p );
		} else if ( !Q_stricmp( token, "layers" ) ) {
			char	base[MAX_QPATH];
			int		i, n;

			Q_strncpyz( base, COM_ParseExt( p, qfalse ), sizeof( base ) );
			n = M2FX_Int( p );
			e->numLayerShaders = 0;
			for ( i = 0; i < n && i < 8; i++ ) {
				qhandle_t h = trap->R_RegisterShader( va( "%s%d", base, i ) );
				if ( !h ) {
					// a renderer without layered stages: the plain shader is used
					e->numLayerShaders = 0;
					break;
				}
				e->layerShaders[e->numLayerShaders++] = h;
			}
		} else if ( !Q_stricmp( token, "headtail" ) ) {
			e->headTail = M2FX_Int( p );
		} else if ( !Q_stricmp( token, "rows" ) ) {
			e->rows = M2FX_Int( p );
			if ( e->rows < 1 ) e->rows = 1;
		} else if ( !Q_stricmp( token, "cols" ) ) {
			e->cols = M2FX_Int( p );
			if ( e->cols < 1 ) e->cols = 1;
		} else if ( !Q_stricmp( token, "pos" ) ) {
			e->pos[0] = M2FX_Float( p ); e->pos[1] = M2FX_Float( p ); e->pos[2] = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "frame" ) ) {
			int a, k;
			for ( k = 0; k < 3; k++ ) {
				e->mpos[k] = M2FX_Float( p );
			}
			for ( a = 0; a < 3; a++ ) {
				for ( k = 0; k < 3; k++ ) {
					e->eaxis[a][k] = M2FX_Float( p );
				}
			}
			e->hasFrame = qtrue;
		} else if ( !Q_stricmp( token, "vary" ) ) {
			e->lifeVary = M2FX_Float( p ); e->rateVary = M2FX_Float( p );
			e->scaleVary[0] = M2FX_Float( p ); e->scaleVary[1] = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "spin" ) ) {
			e->baseSpin = M2FX_Float( p ); e->baseSpinVary = M2FX_Float( p );
			e->spin = M2FX_Float( p ); e->spinVary = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "misc" ) ) {
			e->drag = M2FX_Float( p ); e->tailLength = M2FX_Float( p );
			e->colorMult = M2FX_Float( p ); e->alphaMult = M2FX_Float( p );
			e->compressedGravity = M2FX_Int( p ) ? qtrue : qfalse;
			e->zSourceOverride = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "color" ) ) {
			M2FX_ReadCurve( p, &e->color, 3 );
		} else if ( !Q_stricmp( token, "alpha" ) ) {
			M2FX_ReadCurve( p, &e->alpha, 1 );
		} else if ( !Q_stricmp( token, "size" ) ) {
			M2FX_ReadCurve( p, &e->size, 2 );
		} else if ( !Q_stricmp( token, "headcell" ) ) {
			M2FX_ReadCurve( p, &e->headCell, 1 );
		} else if ( !Q_stricmp( token, "tailcell" ) ) {
			M2FX_ReadCurve( p, &e->tailCell, 1 );
		} else if ( !Q_stricmp( token, "track" ) ) {
			char		name[64];
			int			i, n, which = -1;
			m2fxTrack_t	skip, *t;

			Q_strncpyz( name, COM_ParseExt( p, qfalse ), sizeof( name ) );
			for ( i = 0; i < M2TR_COUNT; i++ ) {
				if ( !Q_stricmp( name, s_trackNames[i] ) ) {
					which = i;
				}
			}
			t = ( which >= 0 ) ? &e->tracks[which] : &skip;
			t->globalSeq = M2FX_Int( p );
			t->interpolation = M2FX_Int( p );
			n = M2FX_Int( p );
			t->numKeys = 0;
			for ( i = 0; i < n; i++ ) {
				float tm = M2FX_Float( p ), v = M2FX_Float( p );
				if ( t->numKeys < M2FX_MAX_KEYS ) {
					t->times[t->numKeys] = tm;
					t->values[t->numKeys] = v;
					t->numKeys++;
				}
			}
		} else {
			SkipRestOfLine( p );
		}
	}
	if ( e != &scratch ) {
		f->numEmitters++;
	}
	return qtrue;
}

static qboolean M2FX_ParseBillboard( const char **p, m2fxFile_t *f, int part ) {
	static m2fxBillboard_t	scratch;
	m2fxBillboard_t			*b;
	const char				*token;
	int						i, n;

	b = ( f->numBillboards < M2FX_MAX_BILLBOARDS ) ? &f->billboards[f->numBillboards] : &scratch;
	memset( b, 0, sizeof( *b ) );
	b->part = part;
	b->scale.globalSeq = -1;
	b->spin.globalSeq = -1;

	token = COM_ParseExt( p, qtrue );
	if ( token[0] != '{' ) {
		return qfalse;
	}
	while ( 1 ) {
		token = COM_ParseExt( p, qtrue );
		if ( !token[0] ) {
			return qfalse;
		}
		if ( token[0] == '}' ) {
			break;
		}
		if ( !Q_stricmp( token, "shader" ) ) {
			b->shader = trap->R_RegisterShader( COM_ParseExt( p, qfalse ) );
		} else if ( !Q_stricmp( token, "center" ) ) {
			b->center[0] = M2FX_Float( p ); b->center[1] = M2FX_Float( p ); b->center[2] = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "verts" ) ) {
			n = M2FX_Int( p );
			for ( i = 0; i < n; i++ ) {
				float v[4];
				v[0] = M2FX_Float( p ); v[1] = M2FX_Float( p ); v[2] = M2FX_Float( p ); v[3] = M2FX_Float( p );
				if ( i < M2FX_MAX_BB_VERTS ) {
					memcpy( b->verts[i], v, sizeof( v ) );
				}
			}
			b->numVerts = Q_min( n, M2FX_MAX_BB_VERTS );
		} else if ( !Q_stricmp( token, "tris" ) ) {
			n = M2FX_Int( p ) * 3;
			for ( i = 0; i < n; i++ ) {
				int v = M2FX_Int( p );
				if ( i < M2FX_MAX_BB_VERTS * 3 ) {
					b->indexes[i] = v;
				}
			}
			b->numIndexes = Q_min( n, M2FX_MAX_BB_VERTS * 3 );
		} else if ( !Q_stricmp( token, "scale" ) || !Q_stricmp( token, "spin" ) ) {
			m2fxTrack_t *tr = !Q_stricmp( token, "scale" ) ? &b->scale : &b->spin;
			tr->globalSeq = M2FX_Int( p );
			tr->interpolation = M2FX_Int( p );
			n = M2FX_Int( p );
			for ( i = 0; i < n; i++ ) {
				float t = M2FX_Float( p ), v = M2FX_Float( p );
				if ( i < M2FX_MAX_KEYS ) {
					tr->times[i] = t;
					tr->values[i] = v;
				}
			}
			tr->numKeys = Q_min( n, M2FX_MAX_KEYS );
		} else {
			SkipRestOfLine( p );
		}
	}
	for ( i = 0; i < b->numIndexes; i++ ) {
		if ( b->indexes[i] < 0 || b->indexes[i] >= b->numVerts ) {
			b->numIndexes = 0;
			break;
		}
	}
	if ( b != &scratch ) {
		f->numBillboards++;
	}
	return qtrue;
}

// "<globalSeq> <interpolation> <n> (<ms> <value>)..."
static void M2FX_ReadTrack( const char **p, m2fxTrack_t *tr ) {
	int i, n;

	tr->globalSeq = M2FX_Int( p );
	tr->interpolation = M2FX_Int( p );
	n = M2FX_Int( p );
	for ( i = 0; i < n; i++ ) {
		float t = M2FX_Float( p ), v = M2FX_Float( p );
		if ( i < M2FX_MAX_KEYS ) {
			tr->times[i] = t;
			tr->values[i] = v;
		}
	}
	tr->numKeys = Q_min( n, M2FX_MAX_KEYS );
}

static qboolean M2FX_ParseRibbon( const char **p, m2fxFile_t *f, int part ) {
	static m2fxRibbon_t	scratch;
	m2fxRibbon_t		*r;
	const char			*token;
	int					i, n;

	r = ( f->numRibbons < M2FX_MAX_RIBBONS ) ? &f->ribbons[f->numRibbons] : &scratch;
	if ( r == &scratch && scratch.samples ) {
		free( scratch.samples );
	}
	memset( r, 0, sizeof( *r ) );
	r->part = part;
	r->rows = r->cols = 1;
	r->rate = 30.0f;
	r->life = 0.5f;
	VectorSet( r->color, 1, 1, 1 );
	r->alpha.globalSeq = r->above.globalSeq = r->below.globalSeq = r->visible.globalSeq = -1;

	token = COM_ParseExt( p, qtrue );
	if ( token[0] != '{' ) {
		return qfalse;
	}
	while ( 1 ) {
		token = COM_ParseExt( p, qtrue );
		if ( !token[0] ) {
			return qfalse;
		}
		if ( token[0] == '}' ) {
			break;
		}
		if ( !Q_stricmp( token, "shader" ) ) {
			r->shader = trap->R_RegisterShader( COM_ParseExt( p, qfalse ) );
		} else if ( !Q_stricmp( token, "blend" ) ) {
			r->blend = M2FX_Int( p );
		} else if ( !Q_stricmp( token, "rate" ) ) {
			r->rate = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "life" ) ) {
			r->life = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "rows" ) ) {
			r->rows = Q_max( 1, M2FX_Int( p ) );
		} else if ( !Q_stricmp( token, "cols" ) ) {
			r->cols = Q_max( 1, M2FX_Int( p ) );
		} else if ( !Q_stricmp( token, "color" ) ) {
			r->color[0] = M2FX_Float( p ); r->color[1] = M2FX_Float( p ); r->color[2] = M2FX_Float( p );
		} else if ( !Q_stricmp( token, "track" ) ) {
			const char *name = COM_ParseExt( p, qfalse );
			m2fxTrack_t *tr = !Q_stricmp( name, "alpha" ) ? &r->alpha : !Q_stricmp( name, "heightAbove" ) ? &r->above :
				!Q_stricmp( name, "heightBelow" ) ? &r->below : !Q_stricmp( name, "visibility" ) ? &r->visible : NULL;
			if ( tr ) {
				M2FX_ReadTrack( p, tr );
			} else {
				SkipRestOfLine( p );
			}
		} else if ( !Q_stricmp( token, "path" ) ) {
			r->loopMs = M2FX_Float( p );
			r->stepMs = M2FX_Float( p );
			n = M2FX_Int( p );
			if ( n > 0 && n <= 100000 ) {
				r->samples = (float *)malloc( n * 6 * sizeof( float ) );
			}
			for ( i = 0; i < n * 6; i++ ) {
				float v = M2FX_Float( p );
				if ( r->samples ) {
					r->samples[i] = v;
				}
			}
			r->numSamples = r->samples ? n : 0;
		} else {
			SkipRestOfLine( p );
		}
	}
	if ( r->rate <= 0.0f ) {
		r->rate = 30.0f;
	}
	if ( r->life <= 0.0f ) {
		r->life = 0.5f;
	}
	if ( r != &scratch ) {
		f->numRibbons++;
	}
	return qtrue;
}

static qboolean M2FX_Parse( const char *text, m2fxFile_t *f ) {
	const char	*p = text;
	const char	*token;

	token = COM_ParseExt( &p, qtrue );
	if ( Q_stricmp( token, "m2fx" ) ) {
		return qfalse;
	}
	if ( M2FX_Int( &p ) != 1 ) {
		return qfalse;
	}
	while ( 1 ) {
		m2fxPart_t	*part;
		int			index;

		token = COM_ParseExt( &p, qtrue );
		if ( !token[0] ) {
			break;
		}
		if ( !Q_stricmp( token, "anim" ) ) {
			f->animFrames = M2FX_Int( &p );
			f->animFps = M2FX_Int( &p );
			continue;
		}
		if ( Q_stricmp( token, "part" ) || f->numParts >= M2FX_MAX_PARTS ) {
			return qfalse;
		}
		index = f->numParts++;
		part = &f->parts[index];
		memset( part, 0, sizeof( *part ) );
		part->scale = 1.0f;
		VectorSet( part->axis[0], 1, 0, 0 );
		VectorSet( part->axis[1], 0, 1, 0 );
		VectorSet( part->axis[2], 0, 0, 1 );

		token = COM_ParseExt( &p, qtrue );
		if ( token[0] != '{' ) {
			return qfalse;
		}
		while ( 1 ) {
			token = COM_ParseExt( &p, qtrue );
			if ( !token[0] ) {
				return qfalse;
			}
			if ( token[0] == '}' ) {
				break;
			}
			if ( !Q_stricmp( token, "bolt" ) ) {
				Q_strncpyz( part->bolt, COM_ParseExt( &p, qfalse ), sizeof( part->bolt ) );
			} else if ( !Q_stricmp( token, "origin" ) ) {
				part->origin[0] = M2FX_Float( &p ); part->origin[1] = M2FX_Float( &p ); part->origin[2] = M2FX_Float( &p );
			} else if ( !Q_stricmp( token, "scale" ) ) {
				part->scale = M2FX_Float( &p );
			} else if ( !Q_stricmp( token, "axisx" ) || !Q_stricmp( token, "axisy" ) || !Q_stricmp( token, "axisz" ) ) {
				float *a = part->axis[tolower( token[4] ) - 'x'];
				a[0] = M2FX_Float( &p ); a[1] = M2FX_Float( &p ); a[2] = M2FX_Float( &p );
			} else if ( !Q_stricmp( token, "loops" ) ) {
				int i, n = M2FX_Int( &p );
				part->numLoops = 0;
				for ( i = 0; i < n; i++ ) {
					float v = M2FX_Float( &p );
					if ( part->numLoops < M2FX_MAX_LOOPS ) {
						part->loops[part->numLoops++] = v;
					}
				}
			} else if ( !Q_stricmp( token, "billboard" ) ) {
				if ( !M2FX_ParseBillboard( &p, f, index ) ) {
					return qfalse;
				}
			} else if ( !Q_stricmp( token, "ribbon" ) ) {
				if ( !M2FX_ParseRibbon( &p, f, index ) ) {
					return qfalse;
				}
			} else if ( !Q_stricmp( token, "particle" ) ) {
				if ( !M2FX_ParseEmitter( &p, f, index ) ) {
					return qfalse;
				}
			} else {
				SkipRestOfLine( &p );
			}
		}
	}
	return ( f->numParts > 0 || f->animFrames > 1 ) ? qtrue : qfalse;
}

static float M2FX_Track( const m2fxTrack_t *t, const m2fxPart_t *part, float clockMs, float fallback );
static void M2FX_ToWorld( vec3_t modelAxis[3], const vec3_t v, vec3_t out );

// the sections that face the camera, on the bolt of their part
static void M2FX_DrawBillboards( const m2fxFile_t *f, const m2fxInstance_t *in, const vec3_t boltOrigin, vec3_t modelAxis[3] ) {
	int b, i, j, k;

	for ( b = 0; b < f->numBillboards; b++ ) {
		const m2fxBillboard_t	*bb = &f->billboards[b];
		const m2fxPart_t		*part;
		vec3_t					d, c;
		float					s, a, ca, sa;

		if ( bb->part != in->part || !bb->shader || bb->numIndexes < 3 ) {
			continue;
		}
		part = &f->parts[bb->part];
		s = M2FX_Track( &bb->scale, part, in->clockMs, 1.0f );
		a = DEG2RAD( M2FX_Track( &bb->spin, part, in->clockMs, 0.0f ) );
		ca = cosf( a );
		sa = sinf( a );
		VectorSubtract( bb->center, part->origin, d );
		M2FX_ToWorld( modelAxis, d, c );
		VectorAdd( c, boltOrigin, c );

		for ( i = 0; i + 2 < bb->numIndexes; i += 3 ) {
			polyVert_t v[3];
			for ( j = 0; j < 3; j++ ) {
				const float *src = bb->verts[bb->indexes[i + j]];
				// spin about the bone's x (towards the camera): y' = y cos - z sin, z' = y sin + z cos (z left, y up)
				const float upv = src[1] * ca - src[0] * sa, leftv = src[1] * sa + src[0] * ca;
				for ( k = 0; k < 3; k++ ) {
					v[j].xyz[k] = c[k] + ( cg.refdef.viewaxis[1][k] * leftv + cg.refdef.viewaxis[2][k] * upv ) * s;
				}
				v[j].st[0] = src[2];
				v[j].st[1] = src[3];
				v[j].modulate[0] = v[j].modulate[1] = v[j].modulate[2] = v[j].modulate[3] = 255;
			}
			trap->R_AddPolysToScene( bb->shader, 3, v, 1 );
		}
	}
}

// where a ribbon's emitter is at a time of the model's loop (game model units) and its up axis
static void M2FX_RibbonAt( const m2fxRibbon_t *r, float ms, float *out ) {
	const float	*a, *b;
	float		x, fr;
	int			i, k;

	if ( r->numSamples <= 0 ) {
		VectorClear( out );
		VectorSet( out + 3, 0, 0, 1 );
		return;
	}
	if ( r->numSamples == 1 || r->loopMs <= 0.0f || r->stepMs <= 0.0f ) {
		memcpy( out, r->samples, 6 * sizeof( float ) );
		return;
	}
	ms = fmodf( ms, r->loopMs );
	if ( ms < 0.0f ) {
		ms += r->loopMs;
	}
	x = ms / r->stepMs;
	i = (int)x;
	fr = x - i;
	a = r->samples + ( i % r->numSamples ) * 6;
	b = r->samples + ( ( i + 1 ) % r->numSamples ) * 6;
	for ( k = 0; k < 6; k++ ) {
		out[k] = a[k] + ( b[k] - a[k] ) * fr;
	}
}

// one 60 Hz step of the ribbons of an instance's part; timeMs: the game time of the step (the model's loop runs on it)
static void M2FX_StepRibbons( const m2fxFile_t *f, m2fxInstance_t *in, const vec3_t boltOrigin, vec3_t modelAxis[3], float timeMs ) {
	int ri;

	for ( ri = 0; ri < f->numRibbons; ri++ ) {
		const m2fxRibbon_t	*r = &f->ribbons[ri];
		const m2fxPart_t	*part;
		m2fxRibbonState_t	*st = &in->ribbons[ri];
		float				s[6];
		vec3_t				c, up, d;
		int					i, capacity;

		if ( r->part != in->part || !r->shader ) {
			continue;
		}
		part = &f->parts[r->part];
		capacity = Q_min( M2FX_MAX_EDGES, (int)ceilf( r->rate * r->life ) + 3 );

		M2FX_RibbonAt( r, timeMs, s );
		VectorSubtract( s, part->origin, d );
		if ( in->ribbonsAttached ) {
			VectorCopy( d, c );
			VectorCopy( s + 3, up );
		} else {
			M2FX_ToWorld( modelAxis, d, c );
			VectorAdd( c, boltOrigin, c );
			M2FX_ToWorld( modelAxis, s + 3, up );
		}
		VectorNormalize( up );

		// age the edges (0 is the newest) and drop the expired ones from the end
		for ( i = 0; i < st->count; i++ ) {
			st->age[i] += M2FX_TICK;
		}
		while ( st->count > 0 && st->age[st->count - 1] > r->life ) {
			st->count--;
		}
		if ( M2FX_Track( &r->visible, part, in->clockMs, 1.0f ) == 0.0f ) {
			st->spawnAcc = 0.0f;
			continue;
		}

#define M2FX_PUSH_EDGE() do { \
			if ( st->count >= capacity ) st->count = capacity - 1; \
			memmove( st->pos + 1, st->pos, st->count * sizeof( vec3_t ) ); \
			memmove( st->up + 1, st->up, st->count * sizeof( vec3_t ) ); \
			memmove( st->age + 1, st->age, st->count * sizeof( float ) ); \
			VectorCopy( c, st->pos[0] ); VectorCopy( up, st->up[0] ); st->age[0] = 0.0f; \
			st->count++; \
		} while ( 0 )

		if ( st->count == 0 ) {
			M2FX_PUSH_EDGE();
			M2FX_PUSH_EDGE();
			st->spawnAcc = 0.0f;
			continue;
		}
		// the newest edge rides on the emitter until the next one is due
		VectorCopy( c, st->pos[0] );
		VectorCopy( up, st->up[0] );
		st->age[0] = 0.0f;
		st->spawnAcc += r->rate * M2FX_TICK;
		while ( st->spawnAcc >= 1.0f ) {
			st->spawnAcc -= 1.0f;
			M2FX_PUSH_EDGE();
		}
#undef M2FX_PUSH_EDGE
	}
}

static void M2FX_DrawRibbons( const m2fxFile_t *f, const m2fxInstance_t *in, const vec3_t boltOrigin, vec3_t modelAxis[3] ) {
	int ri;

	for ( ri = 0; ri < f->numRibbons; ri++ ) {
		const m2fxRibbon_t		*r = &f->ribbons[ri];
		const m2fxPart_t		*part;
		const m2fxRibbonState_t	*st = &in->ribbons[ri];
		float					above, below, alpha, uSpan, v1;
		qboolean				additive;
		byte					rgba[4];
		vec3_t					top[M2FX_MAX_EDGES], bottom[M2FX_MAX_EDGES];
		int						i, k;

		if ( r->part != in->part || !r->shader || st->count < 2 ) {
			continue;
		}
		part = &f->parts[r->part];
		above = M2FX_Track( &r->above, part, in->clockMs, 0.0f ) * part->scale;
		below = M2FX_Track( &r->below, part, in->clockMs, 0.0f ) * part->scale;
		alpha = M2FX_Track( &r->alpha, part, in->clockMs, 1.0f );
		additive = ( r->blend == 3 || r->blend == 4 ) ? qtrue : qfalse;
		for ( k = 0; k < 3; k++ ) {
			float c = r->color[k] * cg_m2fxColorScale.value;
			if ( additive ) {
				c *= alpha;		// added light: the alpha weighs the colour
			}
			c = Com_Clamp( 0.0f, 1.0f, c );
			if ( cg_m2fxGamma.value != 1.0f && cg_m2fxGamma.value > 0.0f ) {
				c = powf( c, cg_m2fxGamma.value );
			}
			rgba[k] = (byte)( c * 255.0f + 0.5f );
		}
		rgba[3] = additive ? 255 : (byte)( Com_Clamp( 0.0f, 1.0f, alpha ) * 255.0f + 0.5f );
		uSpan = 1.0f / r->cols;
		v1 = 1.0f / r->rows;

		for ( i = 0; i < st->count; i++ ) {
			vec3_t p, u;
			if ( in->ribbonsAttached ) {
				M2FX_ToWorld( modelAxis, st->pos[i], p );
				VectorAdd( p, boltOrigin, p );
				M2FX_ToWorld( modelAxis, st->up[i], u );
			} else {
				VectorCopy( st->pos[i], p );
				VectorCopy( st->up[i], u );
			}
			VectorMA( p, above, u, top[i] );
			VectorMA( p, -below, u, bottom[i] );
		}
		for ( i = 0; i + 1 < st->count; i++ ) {
			polyVert_t	v[4];
			float		u0 = Q_min( 1.0f, st->age[i] / r->life ) * uSpan, u1 = Q_min( 1.0f, st->age[i + 1] / r->life ) * uSpan;

			VectorCopy( bottom[i], v[0].xyz );		v[0].st[0] = u0; v[0].st[1] = v1;
			VectorCopy( bottom[i + 1], v[1].xyz );	v[1].st[0] = u1; v[1].st[1] = v1;
			VectorCopy( top[i + 1], v[2].xyz );		v[2].st[0] = u1; v[2].st[1] = 0.0f;
			VectorCopy( top[i], v[3].xyz );			v[3].st[0] = u0; v[3].st[1] = 0.0f;
			for ( k = 0; k < 4; k++ ) {
				memcpy( v[k].modulate, rgba, 4 );
			}
			trap->R_AddPolysToScene( r->shader, 4, v, 1 );
		}
	}
}

/*
The emitter file of a model (its path with the extension replaced by .m2fx): a handle, or -1 when the
model has none. Looked up once per model path.
*/
int CG_M2FX_ForModel( const char *modelPath ) {
	char			name[MAX_QPATH];
	fileHandle_t	fh;
	int				i, len;
	char			*buf;
	m2fxFile_t		*f;

	if ( !s_registered ) {
		trap->Cvar_Register( &cg_m2fx, "cg_m2fx", "1", CVAR_ARCHIVE );
		trap->Cvar_Register( &cg_m2fxColorScale, "cg_m2fxColorScale", "0.875", CVAR_ARCHIVE );
		trap->Cvar_Register( &cg_m2fxGamma, "cg_m2fxGamma", "1", CVAR_ARCHIVE );
		trap->Cvar_Register( &cg_m2fxAttach, "cg_m2fxAttach", "1", CVAR_ARCHIVE );
		trap->Cvar_Register( &cg_m2fxDebug, "cg_m2fxDebug", "0", 0 );
		s_registered = qtrue;
	}
	if ( !modelPath || !modelPath[0] ) {
		return -1;
	}
	COM_StripExtension( modelPath, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".m2fx" );

	for ( i = 0; i < s_numFiles; i++ ) {
		if ( !Q_stricmp( s_files[i]->name, name ) ) {
			return s_files[i]->valid ? i : -1;
		}
	}
	if ( s_numFiles >= M2FX_MAX_FILES ) {
		return -1;
	}
	f = (m2fxFile_t *)malloc( sizeof( m2fxFile_t ) );
	if ( !f ) {
		return -1;
	}
	memset( f, 0, sizeof( *f ) );
	Q_strncpyz( f->name, name, sizeof( f->name ) );
	s_files[s_numFiles++] = f;

	len = trap->FS_Open( name, &fh, FS_READ );
	if ( len <= 0 || !fh ) {
		if ( fh ) {
			trap->FS_Close( fh );
		}
		return -1;		// most models have none: remembered, not asked again
	}
	buf = (char *)malloc( len + 1 );
	if ( !buf ) {
		trap->FS_Close( fh );
		return -1;
	}
	trap->FS_Read( buf, len, fh );
	trap->FS_Close( fh );
	buf[len] = 0;

	f->valid = M2FX_Parse( buf, f );
	free( buf );
	if ( !f->valid ) {
		Com_Printf( S_COLOR_YELLOW "CG_M2FX: %s is not an emitter file this build reads - not used\n", name );
		return -1;
	}
	Com_Printf( "CG_M2FX: %s: %d part(s), %d emitter(s), %d ribbon(s), %d billboard(s)\n", name, f->numParts, f->numEmitters, f->numRibbons, f->numBillboards );
	return s_numFiles - 1;
}

/*
Whether a model has emitters that are played by this module (then its stock effect is not played).
*/
qboolean CG_M2FX_Active( int file ) {
	if ( file < 0 || file >= s_numFiles || !s_registered ) {
		return qfalse;
	}
	trap->Cvar_Update( &cg_m2fx );
	return ( cg_m2fx.integer && s_files[file]->valid ) ? qtrue : qfalse;
}

/*
The index of the part of a file that is attached to a bolt of that name (-1: none).
*/
int CG_M2FX_PartForBolt( int file, const char *bolt ) {
	int i;

	if ( file < 0 || file >= s_numFiles ) {
		return -1;
	}
	for ( i = 0; i < s_files[file]->numParts; i++ ) {
		if ( !Q_stricmp( s_files[file]->parts[i].bolt, bolt ) ) {
			return i;
		}
	}
	return -1;
}

// ---- sampling -------------------------------------------------------------------------------------------------------

static float M2FX_Track( const m2fxTrack_t *t, const m2fxPart_t *part, float clockMs, float fallback ) {
	float	tm = 0.0f;		// attached models play no sequence: their own tracks rest at their first key
	int		lo, hi;

	if ( t->numKeys <= 0 ) {
		return fallback;
	}
	if ( t->globalSeq >= 0 && t->globalSeq < part->numLoops ) {
		float loop = part->loops[t->globalSeq];
		tm = loop > 0.0f ? fmodf( clockMs, loop ) : 0.0f;
	}
	if ( t->numKeys == 1 || tm <= t->times[0] ) {
		return t->values[0];
	}
	if ( tm >= t->times[t->numKeys - 1] ) {
		return t->values[t->numKeys - 1];
	}
	lo = 0;
	hi = t->numKeys - 1;
	while ( hi - lo > 1 ) {
		int mid = ( lo + hi ) >> 1;
		if ( t->times[mid] <= tm ) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	if ( t->interpolation == 0 || t->times[hi] <= t->times[lo] ) {
		return t->values[lo];
	}
	return t->values[lo] + ( t->values[hi] - t->values[lo] ) * ( tm - t->times[lo] ) / ( t->times[hi] - t->times[lo] );
}

static void M2FX_Curve( const m2fxCurve_t *c, float t, float *out, int width, float fallback ) {
	int i, k;

	if ( c->numKeys <= 0 ) {
		for ( k = 0; k < width; k++ ) {
			out[k] = fallback;
		}
		return;
	}
	if ( c->numKeys == 1 || t <= c->times[0] ) {
		for ( k = 0; k < width; k++ ) {
			out[k] = c->values[0][k];
		}
		return;
	}
	for ( i = 0; i < c->numKeys - 1; i++ ) {
		if ( t < c->times[i + 1] ) {
			float span = c->times[i + 1] - c->times[i];
			float f = span > 0.0f ? ( t - c->times[i] ) / span : 0.0f;
			for ( k = 0; k < width; k++ ) {
				out[k] = c->values[i][k] + ( c->values[i + 1][k] - c->values[i][k] ) * f;
			}
			return;
		}
	}
	for ( k = 0; k < width; k++ ) {
		out[k] = c->values[c->numKeys - 1][k];
	}
}

static int M2FX_CurveStep( const m2fxCurve_t *c, float t ) {
	int i, v = 0;

	for ( i = 0; i < c->numKeys; i++ ) {
		if ( t >= c->times[i] ) {
			v = (int)c->values[i][0];
		}
	}
	return v;
}

// ---- simulation -----------------------------------------------------------------------------------------------------

// a vector given in WoW axes (yards) as a vector of the game model (game units)
static void M2FX_ToModel( const m2fxPart_t *part, float x, float y, float z, vec3_t out ) {
	int k;
	for ( k = 0; k < 3; k++ ) {
		out[k] = ( part->axis[0][k] * x + part->axis[1][k] * y + part->axis[2][k] * z ) * part->scale;
	}
}

// a vector of the game model as a world vector (modelAxis: the model's x, y, z in the world)
static void M2FX_ToWorld( vec3_t modelAxis[3], const vec3_t v, vec3_t out ) {
	int k;
	for ( k = 0; k < 3; k++ ) {
		out[k] = modelAxis[0][k] * v[0] + modelAxis[1][k] * v[1] + modelAxis[2][k] * v[2];
	}
}

static void M2FX_Step( const m2fxFile_t *f, m2fxInstance_t *in, const vec3_t boltOrigin, vec3_t modelAxis[3] ) {
	int e;

	for ( e = 0; e < f->numEmitters; e++ ) {
		const m2fxEmitter_t	*def = &f->emitters[e];
		const m2fxPart_t	*part;
		m2fxEmitterState_t	*st;
		vec3_t				grav;
		float				gravity, lifeBase, rate, enabled;
		qboolean			boneSpace;
		int					i, n, spawn, s;

		if ( def->part != in->part ) {
			continue;
		}
		part = &f->parts[def->part];
		st = &in->emitters[e];
		boneSpace = ( ( def->flags & M2F_WORLD_SPACE ) && !s_attachAll ) ? qfalse : qtrue;

		// gravity pulls down WoW's z axis: the model's for bone-space particles, the world's otherwise
		gravity = M2FX_Track( &def->tracks[M2TR_GRAVITY], part, in->clockMs, 0.0f );
		VectorClear( grav );
		if ( def->compressedGravity ) {
			unsigned	raw = (unsigned)(int)gravity;
			float		dx = (float)(signed char)( raw & 0xFF ) / 128.0f;
			float		dy = (float)(signed char)( ( raw >> 8 ) & 0xFF ) / 128.0f;
			float		dz = sqrtf( Q_max( 0.0f, 1.0f - ( dx * dx + dy * dy ) ) );
			float		mag = (float)(short)( raw >> 16 ) * 0.04238648f;
			vec3_t		g;

			if ( mag < 0.0f ) {
				dz = -dz;
				mag = -mag;
			}
			M2FX_ToModel( part, dx * mag, dy * mag, dz * mag, g );
			if ( boneSpace ) {
				VectorCopy( g, grav );
			} else {
				M2FX_ToWorld( modelAxis, g, grav );
			}
		} else if ( gravity != 0.0f ) {
			if ( boneSpace ) {
				M2FX_ToModel( part, 0, 0, -gravity, grav );
			} else {
				grav[2] = -gravity * part->scale;
			}
		}

		// age and move
		n = st->count;
		for ( i = 0; i < n; ) {
			m2fxParticle_t	*p = &st->p[i];
			float			age = p->age + M2FX_TICK;
			float			k;

			if ( age >= p->life ) {
				n--;
				if ( i != n ) {
					st->p[i] = st->p[n];
				}
				continue;
			}
			p->age = age;
			VectorMA( p->vel, M2FX_TICK, grav, p->vel );
			k = def->drag != 0.0f ? expf( -def->drag * age ) * M2FX_TICK : M2FX_TICK;
			VectorMA( p->pos, k, p->vel, p->pos );
			i++;
		}
		st->count = n;

		// emit
		enabled = def->tracks[M2TR_ENABLED].numKeys > 0 ? M2FX_Track( &def->tracks[M2TR_ENABLED], part, in->clockMs, 1.0f ) : 1.0f;
		lifeBase = M2FX_Track( &def->tracks[M2TR_LIFE], part, in->clockMs, 0.0f );
		if ( enabled == 0.0f || lifeBase <= 0.0f || def->type < 1 || def->type > 3 ) {
			st->spawnAcc = 0.0f;
			continue;
		}
		rate = M2FX_Track( &def->tracks[M2TR_RATE], part, in->clockMs, 0.0f );
		if ( def->rateVary != 0.0f ) {
			unsigned seed = M2FX_Hash3( e + 1, in->tick, 0x7FFF );
			rate += def->rateVary * R11( &seed );
		}
		if ( rate <= 0.0f ) {
			continue;
		}
		st->spawnAcc += rate * M2FX_TICK;
		spawn = (int)floorf( st->spawnAcc );
		if ( spawn <= 0 ) {
			continue;
		}
		st->spawnAcc -= spawn;

		{
			float speedBase = M2FX_Track( &def->tracks[M2TR_SPEED], part, in->clockMs, 0.0f );
			float speedVar = M2FX_Track( &def->tracks[M2TR_SPEEDVAR], part, in->clockMs, 0.0f );
			float vertical = M2FX_Track( &def->tracks[M2TR_VERTICAL], part, in->clockMs, 0.0f );
			float horizontal = M2FX_Track( &def->tracks[M2TR_HORIZONTAL], part, in->clockMs, 0.0f );
			float length = M2FX_Track( &def->tracks[M2TR_LENGTH], part, in->clockMs, 0.0f );
			float width = M2FX_Track( &def->tracks[M2TR_WIDTH], part, in->clockMs, 0.0f );
			float zSource = def->zSourceOverride >= 0.0f ? def->zSourceOverride : M2FX_Track( &def->tracks[M2TR_ZSOURCE], part, in->clockMs, 0.0f );
			int cells = def->rows * def->cols;

			for ( s = 0; s < spawn; s++ ) {
				m2fxParticle_t	*p;
				unsigned		seed = M2FX_Hash3( e + 1, in->tick, s );
				float			lx = 0, ly = 0, lz = 0, dx = 0, dy = 0, dz = 1, speed, sv;
				vec3_t			mpos, mvel;

				if ( st->count >= M2FX_MAX_PARTICLES ) {
					break;
				}
				if ( def->type == 2 ) {
					float radius = length + ( width - length ) * M2FX_Rand( &seed );
					float polar = vertical * R11( &seed );
					float azimuth = horizontal * R11( &seed );
					float cp = cosf( polar );

					dx = cp * cosf( azimuth );
					dy = cp * sinf( azimuth );
					dz = sinf( polar );
					lx = dx * radius; ly = dy * radius; lz = dz * radius;
					if ( zSource > 0.001f ) {
						float ox = lx, oy = ly, oz = lz - zSource;
						float len = sqrtf( ox * ox + oy * oy + oz * oz );
						if ( len <= 0.0f ) len = 1.0f;
						dx = ox / len; dy = oy / len; dz = oz / len;
					} else if ( def->flags & M2F_HEMISPHERE_UP ) {
						dx = 0; dy = 0; dz = 1;
					}
				} else {
					lx = R11( &seed ) * length * 0.5f;
					ly = R11( &seed ) * width * 0.5f;
					if ( zSource > 0.001f ) {
						float ox = lx, oy = ly, oz = lz - zSource;
						float len = sqrtf( ox * ox + oy * oy + oz * oz );
						if ( len <= 0.0f ) len = 1.0f;
						dx = ox / len; dy = oy / len; dz = oz / len;
					} else {
						float polar = vertical * R11( &seed );
						float azimuth = horizontal * R11( &seed );
						float sp = sinf( polar );
						dx = cosf( azimuth ) * sp;
						dy = sinf( azimuth ) * sp;
						dz = cosf( polar );
					}
				}
				speed = speedBase * ( 1.0f + speedVar * R11( &seed ) );

				// in the game model, relative to the bolt point
				if ( def->hasFrame ) {
					int k;
					for ( k = 0; k < 3; k++ ) {
						mpos[k] = def->mpos[k] + ( def->eaxis[0][k] * lx + def->eaxis[1][k] * ly + def->eaxis[2][k] * lz ) * part->scale;
						mvel[k] = ( def->eaxis[0][k] * dx + def->eaxis[1][k] * dy + def->eaxis[2][k] * dz ) * speed * part->scale;
					}
				} else {
					M2FX_ToModel( part, def->pos[0] + lx, def->pos[1] + ly, def->pos[2] + lz, mpos );
					M2FX_ToModel( part, dx * speed, dy * speed, dz * speed, mvel );
				}
				VectorSubtract( mpos, part->origin, mpos );

				p = &st->p[st->count++];
				if ( boneSpace ) {
					VectorCopy( mpos, p->pos );
					VectorCopy( mvel, p->vel );
				} else {
					M2FX_ToWorld( modelAxis, mpos, p->pos );
					VectorAdd( p->pos, boltOrigin, p->pos );
					M2FX_ToWorld( modelAxis, mvel, p->vel );
				}
				p->age = ( M2FX_TICK * s ) / spawn;
				p->life = Q_max( M2FX_TICK, lifeBase + def->lifeVary * R11( &seed ) );
				sv = R11( &seed );
				p->sx = Q_max( 0.0f, 1.0f + def->scaleVary[0] * sv );
				p->sy = ( def->flags & M2F_UNSCALED_SIZE_VAR ) ? Q_max( 0.0f, 1.0f + def->scaleVary[1] * R11( &seed ) ) : p->sx;
				p->spin0 = def->baseSpin + def->baseSpinVary * R11( &seed );
				p->spinRate = def->spin + def->spinVary * R11( &seed );
				if ( ( def->flags & M2F_NEGATE_SPIN_RANDOM ) && M2FX_Rand( &seed ) < 0.5f ) {
					p->spinRate = -p->spinRate;
				}
				p->cell = ( def->flags & ( M2F_RANDOM_TEXTURE | M2F_RANDOM_FLIPBOOK ) ) ? (int)( M2FX_Rand( &seed ) * cells ) : 0;
				p->variant = (int)( M2FX_Hash3( e + 101, in->tick, s ) & 7 );
			}
		}
	}
}

// ---- drawing --------------------------------------------------------------------------------------------------------

static void M2FX_Quad( qhandle_t shader, const vec3_t c, const vec3_t h, const vec3_t k, float u0, float v0, float u1, float v1, const byte *rgba ) {
	polyVert_t	v[4];
	int			i, j;

	for ( j = 0; j < 3; j++ ) {
		v[0].xyz[j] = c[j] - h[j] - k[j];
		v[1].xyz[j] = c[j] + h[j] - k[j];
		v[2].xyz[j] = c[j] + h[j] + k[j];
		v[3].xyz[j] = c[j] - h[j] + k[j];
	}
	v[0].st[0] = u0; v[0].st[1] = v1;
	v[1].st[0] = u1; v[1].st[1] = v1;
	v[2].st[0] = u1; v[2].st[1] = v0;
	v[3].st[0] = u0; v[3].st[1] = v0;
	for ( i = 0; i < 4; i++ ) {
		memcpy( v[i].modulate, rgba, 4 );
	}
	trap->R_AddPolysToScene( shader, 4, v, 1 );
}

static void M2FX_Draw( const m2fxFile_t *f, m2fxInstance_t *in, const vec3_t boltOrigin, vec3_t modelAxis[3] ) {
	vec3_t	right, up, fwd;
	float	colorScale;
	int		e, i;

	// camera axes: forward, left, up
	VectorCopy( cg.refdef.viewaxis[0], fwd );
	VectorScale( cg.refdef.viewaxis[1], -1.0f, right );
	VectorCopy( cg.refdef.viewaxis[2], up );
	trap->Cvar_Update( &cg_m2fxColorScale );
	colorScale = cg_m2fxColorScale.value;
	trap->Cvar_Update( &cg_m2fxGamma );

	for ( e = 0; e < f->numEmitters; e++ ) {
		const m2fxEmitter_t	*def = &f->emitters[e];
		const m2fxPart_t	*part;
		m2fxEmitterState_t	*st;
		qboolean			boneSpace, drawTail, drawHead, additive;
		int					cells;

		if ( def->part != in->part || !def->shader ) {
			continue;
		}
		part = &f->parts[def->part];
		st = &in->emitters[e];
		boneSpace = ( ( def->flags & M2F_WORLD_SPACE ) && !s_attachAll ) ? qfalse : qtrue;
		drawTail = ( ( def->flags & M2F_TAIL_STYLE ) || def->headTail == 1 || def->headTail == 2 ) ? qtrue : qfalse;
		drawHead = ( ( def->flags & M2F_HEAD_STYLE ) || def->headTail == 2 || !drawTail ) ? qtrue : qfalse;
		additive = ( def->blend == 3 || def->blend == 4 ) ? qtrue : qfalse;
		cells = def->rows * def->cols;

		for ( i = 0; i < st->count; i++ ) {
			const m2fxParticle_t	*p = &st->p[i];
			float					t = p->life > 0.0f ? Q_min( 1.0f, p->age / p->life ) : 0.0f;
			float					color[3], alpha[1], size[2], sx, sy;
			vec3_t					pos, vel, h, k;
			byte					rgba[4];
			int						j;

			M2FX_Curve( &def->color, t, color, 3, 255.0f );
			M2FX_Curve( &def->alpha, t, alpha, 1, 1.0f );
			M2FX_Curve( &def->size, t, size, 2, 1.0f );
			alpha[0] *= def->alphaMult;

			// the size curve is the half-extent of the quad, in yards
			sx = size[0] * p->sx * part->scale;
			sy = size[1] * p->sy * part->scale;

			if ( boneSpace ) {
				M2FX_ToWorld( modelAxis, p->pos, pos );
				VectorAdd( pos, boltOrigin, pos );
				M2FX_ToWorld( modelAxis, p->vel, vel );
			} else {
				VectorCopy( p->pos, pos );
				VectorCopy( p->vel, vel );
			}

			for ( j = 0; j < 3; j++ ) {
				float c = color[j] / 255.0f * def->colorMult * colorScale;
				if ( additive ) {
					c *= alpha[0];		// added light: the alpha weighs the colour
				}
				c = Com_Clamp( 0.0f, 1.0f, c );
				if ( cg_m2fxGamma.value != 1.0f && cg_m2fxGamma.value > 0.0f ) {
					c = powf( c, cg_m2fxGamma.value );		// faint light is added too strongly by the renderer otherwise
				}
				rgba[j] = (byte)( c * 255.0f + 0.5f );
			}
			rgba[3] = additive ? 255 : (byte)( Com_Clamp( 0.0f, 1.0f, alpha[0] ) * 255.0f + 0.5f );

			if ( drawHead ) {
				int		cell = ( M2FX_CurveStep( &def->headCell, t ) + p->cell ) % cells;
				float	u0 = (float)( cell % def->cols ) / def->cols, v0 = (float)( cell / def->cols ) / def->rows;
				float	u1 = u0 + 1.0f / def->cols, v1 = v0 + 1.0f / def->rows;
				vec3_t	a, b;
				float	angle = p->spin0 + p->spinRate * p->age;
				float	ca = cosf( angle ), sa = sinf( angle );

				VectorCopy( right, a );
				VectorCopy( up, b );
				if ( def->flags & M2F_XY_QUAD ) {
					// lies in the emitter's own xy plane
					vec3_t m;
					M2FX_ToModel( part, 1, 0, 0, m ); M2FX_ToWorld( modelAxis, m, a ); VectorNormalize( a );
					M2FX_ToModel( part, 0, 1, 0, m ); M2FX_ToWorld( modelAxis, m, b ); VectorNormalize( b );
				}
				if ( def->flags & M2F_VELOCITY_ORIENT ) {
					// long axis along the velocity as seen on screen
					float	d = DotProduct( vel, fwd );
					vec3_t	q;
					VectorMA( vel, -d, fwd, q );
					if ( VectorNormalize( q ) > 0.00001f ) {
						VectorCopy( q, a );
						CrossProduct( fwd, q, b );
						ca = 1.0f; sa = 0.0f;
					}
				}
				for ( j = 0; j < 3; j++ ) {
					h[j] = ( a[j] * ca + b[j] * sa ) * sx;
					k[j] = ( b[j] * ca - a[j] * sa ) * sy;
				}
				// (the image runs right to left across the quad, as in WoW)
				M2FX_Quad( def->numLayerShaders ? def->layerShaders[p->variant % def->numLayerShaders] : def->shader, pos, h, k, u1, v0, u0, v1, rgba );
			}

			if ( drawTail ) {
				int		cell = ( M2FX_CurveStep( &def->tailCell, t ) + p->cell ) % cells;
				float	u0 = (float)( cell % def->cols ) / def->cols, v0 = (float)( cell / def->cols ) / def->rows;
				float	u1 = u0 + 1.0f / def->cols, v1 = v0 + 1.0f / def->rows;
				float	fall = def->drag != 0.0f ? expf( -def->drag * p->age ) : 1.0f;
				float	reach = ( ( def->flags & M2F_CLAMP_TAIL_TO_AGE ) ? Q_min( p->age, def->tailLength ) : def->tailLength ) * fall;
				vec3_t	tail, w, mid;

				VectorScale( vel, -reach, tail );
				CrossProduct( tail, fwd, w );
				if ( VectorNormalize( w ) > 0.000001f ) {
					polyVert_t v[4];
					int n;
					VectorScale( w, sx, w );
					for ( n = 0; n < 3; n++ ) {
						v[0].xyz[n] = pos[n] - w[n];
						v[1].xyz[n] = pos[n] + w[n];
						v[2].xyz[n] = pos[n] + tail[n] + w[n];
						v[3].xyz[n] = pos[n] + tail[n] - w[n];
					}
					v[0].st[0] = u0; v[0].st[1] = v0;
					v[1].st[0] = u1; v[1].st[1] = v0;
					v[2].st[0] = u1; v[2].st[1] = v1;
					v[3].st[0] = u0; v[3].st[1] = v1;
					for ( n = 0; n < 4; n++ ) {
						memcpy( v[n].modulate, rgba, 4 );
					}
					trap->R_AddPolysToScene( def->numLayerShaders ? def->layerShaders[p->variant % def->numLayerShaders] : def->shader, 4, v, 1 );
				}
				(void)mid;
			}
		}
	}
}

/*
Run and draw the emitters of one part of a model for this frame.
  file, part   from CG_M2FX_ForModel / CG_M2FX_PartForBolt
  key          tells the instances of the same model apart (entity number and so on)
  boltOrigin   where the part's bolt point is in the world
  modelAxis    the game model's x, y and z axes in the world
*/
void CG_M2FX_Run( int file, int part, int key, const vec3_t boltOrigin, vec3_t modelAxis[3] ) {
	const m2fxFile_t	*f;
	m2fxInstance_t		*in = NULL;
	int					i, steps;
	float				dt;

	if ( !CG_M2FX_Active( file ) || part < 0 ) {
		return;
	}
	f = s_files[file];

	// WoW leaves the particles of "world space" emitters behind when their bone moves. On a model
	// that is carried around all the time that pulls an orb out of its place, so by default
	// (cg_m2fxAttach 1) every emitter stays on its bolt, as it looks on a model standing still.
	trap->Cvar_Update( &cg_m2fxAttach );
	s_attachAll = cg_m2fxAttach.integer ? qtrue : qfalse;

	for ( i = 0; i < M2FX_MAX_INSTANCES; i++ ) {
		m2fxInstance_t *c = &s_instances[i];
		if ( c->inUse && cg.time - c->lastTime > 2000 ) {
			// not asked for in a while: its model is gone
			free( c->emitters );
			free( c->ribbons );
			memset( c, 0, sizeof( *c ) );
		}
		if ( c->inUse && c->file == file && c->key == key && c->part == part ) {
			in = c;
		}
	}
	if ( !in ) {
		for ( i = 0; i < M2FX_MAX_INSTANCES && !in; i++ ) {
			if ( !s_instances[i].inUse ) {
				in = &s_instances[i];
			}
		}
		if ( !in ) {
			return;
		}
		memset( in, 0, sizeof( *in ) );
		in->emitters = (m2fxEmitterState_t *)calloc( f->numEmitters ? f->numEmitters : 1, sizeof( m2fxEmitterState_t ) );
		in->ribbons = (m2fxRibbonState_t *)calloc( f->numRibbons ? f->numRibbons : 1, sizeof( m2fxRibbonState_t ) );
		if ( !in->emitters || !in->ribbons ) {
			free( in->emitters );
			free( in->ribbons );
			memset( in, 0, sizeof( *in ) );
			return;
		}
		in->ribbonsAttached = s_attachAll;
		in->inUse = qtrue;
		in->file = file;
		in->key = key;
		in->part = part;
		in->lastTime = cg.time;
	}

	dt = ( cg.time - in->lastTime ) * 0.001f;
	in->lastTime = cg.time;
	if ( dt < 0.0f ) {
		dt = 0.0f;
	}
	if ( dt > M2FX_MAX_CATCHUP ) {
		dt = M2FX_MAX_CATCHUP;
	}
	if ( in->ribbonsAttached != s_attachAll ) {
		// the ribbons' edges were kept in the other space: start them again
		memset( in->ribbons, 0, ( f->numRibbons ? f->numRibbons : 1 ) * sizeof( m2fxRibbonState_t ) );
		in->ribbonsAttached = s_attachAll;
	}
	in->timeAcc += dt;
	steps = (int)( in->timeAcc / M2FX_TICK );
	in->timeAcc -= steps * M2FX_TICK;
	for ( i = 0; i < steps; i++ ) {
		in->tick++;
		in->clockMs += M2FX_TICK * 1000.0f;
		M2FX_Step( f, in, boltOrigin, modelAxis );
		if ( f->numRibbons ) {
			// the game time of this step: the model's loop is started on it (CG_M2FX_ModelAnim)
			M2FX_StepRibbons( f, in, boltOrigin, modelAxis, (float)cg.time - ( in->timeAcc + ( steps - 1 - i ) * M2FX_TICK ) * 1000.0f );
		}
	}
	M2FX_Draw( f, in, boltOrigin, modelAxis );
	M2FX_DrawBillboards( f, in, boltOrigin, modelAxis );
	M2FX_DrawRibbons( f, in, boltOrigin, modelAxis );

	trap->Cvar_Update( &cg_m2fxDebug );
	if ( cg_m2fxDebug.integer ) {
		// the model's axes at the bolt point: x red, y green, z blue
		static const byte	colors[3][4] = { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 } };
		vec3_t				right, up, c, h, k;
		int					a;

		VectorScale( cg.refdef.viewaxis[1], -1.5f, right );
		VectorScale( cg.refdef.viewaxis[2], 1.5f, up );
		for ( a = 0; a < 3; a++ ) {
			VectorMA( boltOrigin, 10.0f, modelAxis[a], c );
			VectorCopy( right, h );
			VectorCopy( up, k );
			M2FX_Quad( f->numEmitters ? f->emitters[f->numEmitters - 1].shader : cgs.media.whiteShader, c, h, k, 0, 0, 1, 1, colors[a] );
		}
	}
}

/*
The emitters of a player or NPC model (models/players/<name>/model.m2fx): each part rides on the bolt it names
(the attachment points wow.export writes as *att_<id> tags).
*/
void CG_M2FX_Player( centity_t *cent, clientInfo_t *ci ) {
	char				path[MAX_QPATH];
	int					file, i;
	const m2fxFile_t	*f;

	if ( !cent || !cent->ghoul2 ) {
		return;
	}
	char	skin[MAX_QPATH];

	skin[0] = 0;
	if ( cent->currentState.eType == ET_NPC ) {
		// an NPC's model is named by the server: "models/players/<name>/model.glm*<skin>"
		const char	*cs = CG_ConfigString( CS_MODELS + cent->currentState.modelindex );
		char		*star;

		if ( !cs || !cs[0] ) {
			return;
		}
		Q_strncpyz( path, cs, sizeof( path ) );
		star = strchr( path, '*' );
		if ( star ) {
			*star = 0;
			Q_strncpyz( skin, star + 1, sizeof( skin ) );
		}
	} else {
		if ( !ci || !ci->modelName[0] ) {
			return;
		}
		Com_sprintf( path, sizeof( path ), "models/players/%s/model.glm", ci->modelName );
		Q_strncpyz( skin, ci->skinName, sizeof( skin ) );
	}
	file = -1;
	if ( skin[0] && Q_stricmp( skin, "default" ) && !strchr( skin, '/' ) && !strchr( skin, '|' ) ) {
		// a skin may have its own effects: model_<skin>.m2fx next to model.m2fx (wow.export: a helmet's fire
		// is not drawn on the skin without the helmet)
		char	dir[MAX_QPATH], skinPath[MAX_QPATH];
		char	*slash;

		Q_strncpyz( dir, path, sizeof( dir ) );
		slash = strrchr( dir, '/' );
		if ( slash ) {
			*slash = 0;
			Com_sprintf( skinPath, sizeof( skinPath ), "%s/model_%s.glm", dir, skin );
			file = CG_M2FX_ForModel( skinPath );
		}
	}
	if ( !CG_M2FX_Active( file ) ) {
		file = CG_M2FX_ForModel( path );
	}
	if ( !CG_M2FX_Active( file ) ) {
		return;
	}
	f = s_files[file];
	for ( i = 0; i < f->numParts; i++ ) {
		mdxaBone_t	m;
		vec3_t		origin, axis[3];
		int			bolt, r;

		if ( f->parts[i].bolt[0] != '*' ) {
			continue;
		}
		bolt = trap->G2API_AddBolt( cent->ghoul2, 0, f->parts[i].bolt );
		if ( bolt < 0 ) {
			continue;
		}
		if ( !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt, &m, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) ) {
			continue;
		}
		// a tag made by wow.export with the model's x and y axes: its matrix columns are (-y, x, z) of the model
		for ( r = 0; r < 3; r++ ) {
			origin[r] = m.matrix[r][3];
			axis[0][r] = m.matrix[r][1];
			axis[1][r] = -m.matrix[r][0];
			axis[2][r] = m.matrix[r][2];
		}
		CG_M2FX_Run( file, i, ( cent->currentState.number << 6 ) | 0x20 | i, origin, axis );
	}
}

/*
A weapon model with moving parts comes with its own skeleton and one looped animation (the .m2fx file
says how long). The game never animates a held saber model, so it is started here, once per model instance.
*/
void CG_M2FX_ModelAnim( int file, void *ghoul2, int modelIndex, int key ) {
	static struct { int key; void *ghoul2; int time; } started[32];
	const m2fxFile_t	*f;
	int					i, slot = 0, oldest = 0x7FFFFFFF;

	if ( !CG_M2FX_Active( file ) || !ghoul2 ) {
		return;
	}
	f = s_files[file];
	if ( f->animFrames < 2 ) {
		return;
	}
	for ( i = 0; i < 32; i++ ) {
		if ( started[i].key == key && started[i].ghoul2 == ghoul2 && started[i].time ) {
			started[i].time = cg.time;
			return;
		}
		if ( started[i].time < oldest ) {
			oldest = started[i].time;
			slot = i;
		}
	}
	{
		// started on a whole number of loops of the game time, so ribbons that follow the loop (M2FX_StepRibbons)
		// can tell where it is from the time alone
		int fps = f->animFps > 0 ? f->animFps : 20;
		int loopMs = f->animFrames * 1000 / fps;
		int start = loopMs > 0 ? cg.time - cg.time % loopMs : cg.time;

		trap->G2API_SetBoneAnim( ghoul2, modelIndex, "model_root", 0, f->animFrames, BONE_ANIM_OVERRIDE_LOOP,
			fps / 20.0f, start, -1, 0 );
	}
	started[slot].key = key;
	started[slot].ghoul2 = ghoul2;
	started[slot].time = cg.time ? cg.time : 1;
}


/*
===========================================================================
The map's particle effects: maps/<map>.twpfx (wow.export's JATWorldBuilder.write_particles) places WoW models with
emitters - torches, braziers, the smoke around Sargeras' sword - each with its exact emitter data (.m2fx), played
here like a carried model's, and its stock effect (.efx) for cg_m2fx 0:
  twpfx 1
  pfx <m2fx> <efx|-> <origin x y z> <forward x y z> <left x y z> <up x y z> <scale>
Only those within cg_m2fxMapDistance of the view run (their particles start again when the view comes back).
===========================================================================
*/

#define M2FX_MAX_MAPFX		4096
#define M2FX_MAPFX_KEY		0x40000000	// instance keys of map effects (players use their entity number << 6)

typedef struct m2fxMapFx_s {
	int		file;			// -1: no .m2fx this build reads
	int		efx;			// the stock effect (0: none)
	vec3_t	origin;
	vec3_t	axis[3];		// the model's x, y, z in the world, times its scale
	int		nextEfx;		// cg.time the stock effect is played again
	float	radius;			// how far its emitters reach from its origin (world units): Sargeras' sword smoke rings the
							// sword hundreds of yards out, so the distance test takes the reach off
} m2fxMapFx_t;

static m2fxMapFx_t	*s_mapFx;
static int			s_numMapFx;
static char			s_mapFxFor[MAX_QPATH];
static vmCvar_t		cg_m2fxMapDistance, cg_m2fxMap;

static void M2FX_LoadMap( const char *mapname ) {
	char			name[MAX_QPATH], m2fx[MAX_QPATH], efx[MAX_QPATH];
	fileHandle_t	fh;
	int				len, k, models = 0;
	char			*buf, *line, *next;

	Q_strncpyz( s_mapFxFor, mapname, sizeof( s_mapFxFor ) );
	s_numMapFx = 0;
	COM_StripExtension( mapname, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".twpfx" );
	len = trap->FS_Open( name, &fh, FS_READ );
	if ( len <= 0 || !fh ) {
		if ( fh ) {
			trap->FS_Close( fh );
		}
		return;
	}
	buf = (char *)malloc( len + 1 );
	if ( !s_mapFx ) {
		s_mapFx = (m2fxMapFx_t *)malloc( sizeof( m2fxMapFx_t ) * M2FX_MAX_MAPFX );
	}
	if ( !buf || !s_mapFx ) {
		free( buf );
		trap->FS_Close( fh );
		return;
	}
	trap->FS_Read( buf, len, fh );
	trap->FS_Close( fh );
	buf[len] = 0;
	for ( line = buf; line && *line && s_numMapFx < M2FX_MAX_MAPFX; line = next ) {
		m2fxMapFx_t	*m = &s_mapFx[s_numMapFx];
		float		v[13];
		next = strchr( line, '\n' );
		if ( next ) {
			*next++ = 0;
		}
		if ( sscanf( line, "pfx %63s %63s %f %f %f %f %f %f %f %f %f %f %f %f %f", m2fx, efx,
			&v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &v[12] ) != 15 ) {
			continue;
		}
		VectorCopy( v, m->origin );
		for ( k = 0; k < 3; k++ ) {
			VectorScale( &v[3 + k * 3], v[12], m->axis[k] );
		}
		m->file = CG_M2FX_ForModel( m2fx );
		m->efx = Q_stricmp( efx, "-" ) ? trap->FX_RegisterEffect( efx ) : 0;
		m->nextEfx = 0;
		m->radius = 0.0f;
		if ( m->file >= 0 ) {
			const m2fxFile_t *f = s_files[m->file];
			int e;
			for ( e = 0; e < f->numEmitters; e++ ) {
				const m2fxEmitter_t *em = &f->emitters[e];
				const m2fxPart_t *pt = &f->parts[em->part];
				vec3_t at;
				if ( em->hasFrame )
					VectorCopy( em->mpos, at );
				else
					M2FX_ToModel( pt, em->pos[0], em->pos[1], em->pos[2], at );
				VectorAdd( at, pt->origin, at );
				m->radius = Q_max( m->radius, VectorLength( at ) * v[12] );
			}
		}
		if ( m->file >= 0 || m->efx ) {
			s_numMapFx++;
		}
	}
	free( buf );
	for ( k = 0; k < s_numFiles; k++ ) {
		models += s_files[k]->valid ? 1 : 0;
	}
	Com_Printf( "CG_M2FX: %s: %d map effects (%d emitter files loaded)\n", name, s_numMapFx, models );
}

/*
Plays the map's particle effects near the view (from CG_DrawActiveFrame, every frame).
*/
void CG_M2FX_MapFrame( void ) {
	static qboolean	reg;
	int				i, p;
	float			maxDist;

	if ( !reg ) {
		trap->Cvar_Register( &cg_m2fxMap, "cg_m2fxMap", "1", CVAR_ARCHIVE );
		trap->Cvar_Register( &cg_m2fxMapDistance, "cg_m2fxMapDistance", "4096", CVAR_ARCHIVE );
		reg = qtrue;
	}
	CG_M2FX_ForModel( NULL );		// (registers this module's cvars)
	if ( Q_stricmp( s_mapFxFor, cgs.mapname ) ) {
		M2FX_LoadMap( cgs.mapname );
	}
	trap->Cvar_Update( &cg_m2fxMap );
	trap->Cvar_Update( &cg_m2fxMapDistance );
	if ( !s_numMapFx || !cg_m2fxMap.integer || cl_paused.integer ) {
		return;
	}
	maxDist = cg_m2fxMapDistance.value > 256.0f ? cg_m2fxMapDistance.value : 256.0f;
	trap->Cvar_Update( &cg_m2fxDebug );
	if ( cg_m2fxDebug.integer ) {
		static int lastPrint;
		if ( cg.time - lastPrint > 2000 || cg.time < lastPrint ) {
			int near = -1, running = 0;
			float best = 1e30f;
			for ( i = 0; i < s_numMapFx; i++ ) {
				const float d = DistanceSquared( s_mapFx[i].origin, cg.refdef.vieworg );
				if ( d < best ) { best = d; near = i; }
				running += ( d <= maxDist * maxDist ) ? 1 : 0;
			}
			{
				int k, e2, live = 0, insts = 0, sword = 0;
				for ( k = 0; k < M2FX_MAX_INSTANCES; k++ ) {
					const m2fxInstance_t *c = &s_instances[k];
					if ( !c->inUse || !( c->key & M2FX_MAPFX_KEY ) ) continue;
					insts++;
					for ( e2 = 0; e2 < s_files[c->file]->numEmitters; e2++ ) {
						live += c->emitters[e2].count;
						if ( strstr( s_files[c->file]->name, "sargeras" ) ) sword += c->emitters[e2].count;
					}
				}
				Com_Printf( "CG_M2FX map: %d instances running, %d live particles (%d of the sword smoke)\n", insts, live, sword );
			}
			if ( near >= 0 )
				Com_Printf( "CG_M2FX map: view %.0f %.0f %.0f, %d within %.0f, nearest #%d (%s) at %.0f %.0f %.0f, %.0f away\n", cg.refdef.vieworg[0], cg.refdef.vieworg[1], cg.refdef.vieworg[2], running, maxDist, near,
					s_mapFx[near].file >= 0 ? s_files[s_mapFx[near].file]->name : "-", s_mapFx[near].origin[0], s_mapFx[near].origin[1], s_mapFx[near].origin[2], sqrtf( best ) );
			lastPrint = cg.time;
		}
	}
	for ( i = 0; i < s_numMapFx; i++ ) {
		m2fxMapFx_t	*m = &s_mapFx[i];
		if ( DistanceSquared( m->origin, cg.refdef.vieworg ) > ( maxDist + m->radius ) * ( maxDist + m->radius ) ) {
			continue;
		}
		if ( m->file >= 0 && CG_M2FX_Active( m->file ) ) {
			const m2fxFile_t *f = s_files[m->file];
			for ( p = 0; p < f->numParts; p++ ) {
				vec3_t	bolt, o;
				// the part's bolt point in the world: the placement's origin + the point turned with the model
				M2FX_ToWorld( m->axis, f->parts[p].origin, o );
				VectorAdd( m->origin, o, bolt );
				CG_M2FX_Run( m->file, p, M2FX_MAPFX_KEY | i, bolt, m->axis );
			}
		} else if ( m->efx && cg.time >= m->nextEfx ) {
			// the stock effect, played again every 50 ms as wow.export makes it for a looping runner. Its origins are
			// in the model's x, y, z, so it gets the placement's whole axis (one forward vector made up the other two,
			// putting the puffs beside the model or in the sky)
			matrix3_t ax;
			int k;
			for ( k = 0; k < 3; k++ ) {
				VectorNormalize2( m->axis[k], ax[k] );
			}
			trap->FX_PlayEntityEffectID( m->efx, m->origin, ax, -1, -1, -1, -1 );
			m->nextEfx = cg.time + 50;
		}
	}
}
