/*
bg_expforce.c - NicJK: the expanded Force powers (g_expandedforcepowers): the registry (ext_data/forceabilities/*.ability), the
server's numbers for its powers, and the timing, cooldown and cost rules. The rules themselves run in g_expforce.c.

A file holds any number of these blocks:
	ability <id> { ... }		what a power does
	visual <name> { ... }		what a client shows for it; a power names its visual, two powers never have to share one
	profile <name> { ... }		which powers a server offers
	cosmetic <name> { ... }		other visuals for powers of the game itself (cg_swtorForceVisuals)
A number that counts for the rules is followed by where it comes from: src (as in the named source record), calc (worked out from it)
or nicjk (ours). docs/features/EXPANDED_FORCE_POWERS.md lists the keys.
*/
#include "bg_expforce.h"
#if defined(_GAME) || defined(_CGAME)
	#include "bg_public.h"
	#include "bg_local.h"
	#ifdef _GAME
		#include "g_local.h"
	#else
		#include "cgame/cg_local.h"
	#endif
#elif defined(UI_BUILD)
	#include "ui/ui_local.h"
#endif
#include <stddef.h>

expForceDef_t		bgExpForce[MAX_EXPFORCE];
int					bgNumExpForce;
expForceVisual_t	bgExpForceVisuals[MAX_EXPFORCE_VISUALS];
int					bgNumExpForceVisuals;
expForceParam_t		bgExpForceParams[MAX_EXPFORCE_PARAMS];
int					bgNumExpForceParams;
expForceExtra_t		bgExpForceExtras[MAX_EXPFORCE_EXTRAS];
int					bgNumExpForceExtras;
expForceSound_t		bgExpForceSounds[MAX_EXPFORCE_SOUNDS];
int					bgNumExpForceSounds;
expForceProfile_t	bgExpForceProfiles[MAX_EXPFORCE_PROFILES];
int					bgNumExpForceProfiles;
int					bgExpForceErrors, bgExpForceWarnings;

typedef struct expForceSet_s {
	char	ability[EXPFORCE_ID], key[24], value[EXPFORCE_ID];
	int		mode, profile;			// one of them, the other is -1
	int		line;
	char	file[32];
} expForceSet_t;

typedef struct expForceCosmeticSet_s {
	char	name[EXPFORCE_ID], visual[EFC_NUM][EXPFORCE_ID];
	char	file[32];
	int		line;
} expForceCosmeticSet_t;

static expForceSet_t			sets[MAX_EXPFORCE_SETS];
static int						numSets;
static expForceCosmeticSet_t	cosmetics[8];
static int						numCosmetics;
static int						netIndex[MAX_EXPFORCE + 1];		// number -> definition, -1 unknown here
static int						netKey[MAX_EXPFORCE + 1];		// number -> the one that keeps its cooldown
static char						netNames[MAX_EXPFORCE + 1][EXPFORCE_ID];
static int						numNet;

const char *const bgExpForceKindNames[] = { "instant", "cast", "channel", "projectile", "cinematic", NULL };
const char *const bgExpForceTargetNames[] = { "enemy", "aim", "self", "ally", "ground", NULL };
static const char *const resistNames[] = { "all", "force", "weapon", NULL };
const char *const bgExpForceMoveNames[] = { "free", "stop", "still", NULL };
static const char *const saberNames[] = { "none", "held", "strike", "throw", NULL };
const char *const bgExpForceWheelNames[] = { "damage", "control", "defense", "movement", "support", "special", NULL };
const char *const bgExpForceSlotNames[] = { "caster", "projectile", "impact", "target", "end", "release", "arc", "mark", NULL };
const char *const bgExpForceClassNames[] = { "knight", "consular", "trooper", "smuggler", "warrior", "inquisitor", "hunter", "agent", NULL };
const char *const bgExpForceUserNames[] = { "player", "bot", "npc", NULL };
const char *const bgExpForcePermissionNames[] = { "", "is not for players", "was taken from you", "is switched off for bots or NPCs", "has to be granted",
	"belongs to a boss", "is of the dark side", "is of the light side", "is not of your class", "is switched off on this server", NULL };
const char *const bgExpForceHandNames[] = { "none", "left", "right", "both", NULL };
static const char *const sideNames[] = { "neutral", "light", "dark", NULL };	// FORCE_LIGHTSIDE, FORCE_DARKSIDE
static const char *const beamNames[] = { "none", "lightning", "drain", NULL };
static const char *const cosmeticNames[] = { "lightning", "drain", NULL };
static const char *const powerNames[] = { "heal", "jump", "speed", "push", "pull", "telepathy", "grip", "lightning", "rage", "protect",
	"absorb", "teamheal", "teamforce", "drain", "seeing", NULL };		// FP_HEAL to FP_SEE

typedef enum { FT_INT, FT_FLOAT, FT_STRING, FT_NAME, FT_BITS } fieldType_t;
#define FF_RULE		1			// a number of the rules: says where it comes from
#define FF_FIXED	2			// what the power is; modes and profiles cannot change it
#define FF_COUNTS	4			// a text that changes the rules

typedef struct field_s {
	const char			*key;
	fieldType_t			type;
	size_t				ofs;
	float				min, max;		// a string: max = its size
	const char *const	*names;
	int					flags;
} field_t;

#define OFS( x )	offsetof( expForceDef_t, x )
#define STR( x )	0, (float)sizeof( ( (expForceDef_t *)0 )->x ), NULL
static const field_t fields[] = {
	{ "name",				FT_STRING,	OFS( name ),		STR( name ),		FF_FIXED },
	{ "provenance",			FT_STRING,	OFS( provenance ),	STR( provenance ),	FF_FIXED },
	{ "visual",				FT_STRING,	OFS( visual ),		STR( visual ),		0 },
	{ "icon",				FT_STRING,	OFS( icon ),		STR( icon ),		0 },
	{ "kind",				FT_NAME,	OFS( kind ),		0, 0, bgExpForceKindNames,		FF_FIXED },
	{ "target",				FT_NAME,	OFS( target ),		0, 0, bgExpForceTargetNames,	0 },
	{ "power",				FT_NAME,	OFS( power ),		0, 0, powerNames,				FF_FIXED },
	{ "side",				FT_NAME,	OFS( side ),		0, 0, sideNames,				0 },
	{ "class",				FT_BITS,	OFS( classes ),		0, 0, bgExpForceClassNames,		0 },
	{ "users",				FT_BITS,	OFS( users ),		0, 0, bgExpForceUserNames,		0 },
	{ "wheel",				FT_NAME,	OFS( wheel ),		0, 0, bgExpForceWheelNames,		0 },
	{ "boss",				FT_INT,		OFS( boss ),		0, 1, NULL,			0 },
	{ "needs_grant",		FT_INT,		OFS( needsGrant ),	0, 1, NULL,			0 },
	{ "move",				FT_NAME,	OFS( move ),		0, 0, bgExpForceMoveNames,		FF_RULE },
	{ "homing",				FT_INT,		OFS( homing ),		0, 1, NULL,			FF_RULE },
	{ "saber_block",		FT_INT,		OFS( saberBlock ),	0, 1, NULL,			FF_RULE },
	{ "max_targets",		FT_INT,		OFS( maxTargets ),	1, 32, NULL,		FF_RULE },
	{ "break_hit",			FT_INT,		OFS( breakHit ),	0, 1000, NULL,		FF_RULE },
	{ "cast_ms",			FT_INT,		OFS( castMs ),		0, 60000, NULL,		FF_RULE },
	{ "channel_ms",			FT_INT,		OFS( channelMs ),	0, 60000, NULL,		FF_RULE },
	{ "tick_ms",			FT_INT,		OFS( tickMs ),		100, 60000, NULL,	FF_RULE },
	{ "first_tick_ms",		FT_INT,		OFS( firstTickMs ),	0, 60000, NULL,		FF_RULE },
	{ "recovery_ms",		FT_INT,		OFS( recoveryMs ),	0, 10000, NULL,		FF_RULE },
	{ "release_ms",			FT_INT,		OFS( releaseMs ),	0, 5000, NULL,		FF_RULE },	// from the end of the cast to the strike
	{ "release_speed",		FT_FLOAT,	OFS( releaseSpeed ),	0, 20000, NULL,	FF_RULE },	// and the way to the target with it
	{ "cooldown_ms",		FT_INT,		OFS( cooldownMs ),	0, 3600000, NULL,	FF_RULE },
	{ "global_ms",			FT_INT,		OFS( globalMs ),	0, 60000, NULL,		FF_RULE },
	{ "charges",			FT_INT,		OFS( charges ),		1, 8, NULL,			FF_RULE },
	{ "group",				FT_STRING,	OFS( group ),		STR( group ),		FF_COUNTS },
	{ "resets",				FT_STRING,	OFS( resets ),		STR( resets ),		FF_COUNTS },
	{ "combo",				FT_STRING,	OFS( combo ),		STR( combo ),		FF_COUNTS },	// powers of the same caster that run on the victim
	{ "combo_scale",		FT_INT,		OFS( comboScale ),	0, 1000, NULL,		FF_RULE },	// percent of the damage that it does then
	{ "cost",				FT_INT,		OFS( costStart ),	0, 1000, NULL,		FF_RULE },
	{ "cost_tick",			FT_INT,		OFS( costTick ),	0, 1000, NULL,		FF_RULE },
	{ "damage",				FT_INT,		OFS( damage ),		0, 10000, NULL,		FF_RULE },
	{ "damage_tick",		FT_INT,		OFS( damageTick ),	0, 10000, NULL,		FF_RULE },
	{ "heal",				FT_INT,		OFS( heal ),		0, 10000, NULL,		FF_RULE },
	{ "heal_tick",			FT_INT,		OFS( healTick ),	0, 10000, NULL,		FF_RULE },
	{ "gain",				FT_INT,		OFS( gain ),		0, 1000, NULL,		FF_RULE },	// Force that comes back when it hits
	{ "interrupt_ms",		FT_INT,		OFS( interruptMs ),	0, 60000, NULL,		FF_RULE },	// ends what he casts, that power is locked so long
	{ "stun_ms",			FT_INT,		OFS( stunMs ),		0, 15000, NULL,		FF_RULE },
	{ "root_ms",			FT_INT,		OFS( rootMs ),		0, 15000, NULL,		FF_RULE },
	{ "slow",				FT_INT,		OFS( slow ),		0, 99, NULL,		FF_RULE },	// percent of his speed that is left
	{ "slow_ms",			FT_INT,		OFS( slowMs ),		0, 60000, NULL,		FF_RULE },
	{ "status_break_ms",	FT_INT,		OFS( statusBreakMs ),	0, 60000, NULL,	FF_RULE },	// damage ends stun and root after this long, 0 = never
	{ "over_ms",			FT_INT,		OFS( overMs ),		0, 60000, NULL,		FF_RULE },
	{ "over_tick_ms",		FT_INT,		OFS( overTickMs ),	0, 60000, NULL,		FF_RULE },
	{ "damage_over",		FT_INT,		OFS( damageOver ),	0, 10000, NULL,		FF_RULE },	// each tick
	{ "heal_over",			FT_INT,		OFS( healOver ),	0, 10000, NULL,		FF_RULE },
	{ "leech",				FT_INT,		OFS( leech ),		0, 100, NULL,		FF_RULE },	// percent of the health that it takes, for the caster
	{ "repel_ms",			FT_INT,		OFS( repelMs ),		0, 600000, NULL,	FF_RULE },	// so long every lightsaber bounces off
	{ "repel_radius",		FT_INT,		OFS( repelRadius ),	0, 200, NULL,	FF_RULE },	// and so far around him
	{ "resist",				FT_INT,		OFS( resist ),		0, 100, NULL,		FF_RULE },	// percent of the damage that is kept off
	{ "resist_hits",		FT_INT,		OFS( resistHits ),	0, 100, NULL,		FF_RULE },	// over after so many, 0 = by its time alone
	{ "resist_ms",			FT_INT,		OFS( resistMs ),	0, 600000, NULL,	FF_RULE },
	{ "resist_what",		FT_NAME,	OFS( resistWhat ),	0, 0, resistNames,				FF_RULE },
	{ "self_below",			FT_INT,		OFS( selfBelow ),	0, 100, NULL,		FF_RULE },	// percent of his own health
	{ "saber",				FT_NAME,	OFS( saber ),		0, 0, saberNames,				FF_FIXED },
	{ "hits",				FT_STRING,	OFS( hits ),		STR( hits ),		FF_RULE | FF_COUNTS },
	{ "after_block_ms",		FT_INT,		OFS( afterBlockMs ),	0, 60000, NULL,	FF_RULE },
	{ "leap",				FT_INT,		OFS( leap ),		0, 1, NULL,			FF_RULE },
	{ "jump_ms",			FT_INT,		OFS( jumpMs ),		0, 5000, NULL,		FF_RULE },
	{ "air_ms",				FT_INT,		OFS( airMs ),		0, 1500, NULL,		FF_RULE },
	{ "air_height",			FT_INT,		OFS( airHeight ),	0, 200, NULL,		FF_RULE },
	{ "step",				FT_INT,		OFS( step ),		0, 128, NULL,		FF_RULE },
	{ "slow_end",			FT_INT,		OFS( slowEnd ),		0, 100, NULL,		FF_RULE },
	{ "damage_end",			FT_INT,		OFS( damageEnd ),	0, 10000, NULL,		FF_RULE },
	{ "thorns",				FT_INT,		OFS( thorns ),		0, 10000, NULL,		FF_RULE },	// damage for who hits him
	{ "shield",				FT_INT,		OFS( shield ),		0, 10000, NULL,		FF_RULE },	// the damage that it takes
	{ "shield_ms",			FT_INT,		OFS( shieldMs ),	0, 600000, NULL,	FF_RULE },
	{ "shield_lock_ms",		FT_INT,		OFS( shieldLockMs ),	0, 600000, NULL,	FF_RULE },	// so long nobody gives him the next
	{ "range",				FT_FLOAT,	OFS( range ),		0, 16384, NULL,		FF_RULE },
	{ "range_min",			FT_FLOAT,	OFS( rangeMin ),	0, 16384, NULL,		FF_RULE },	// nobody nearer can be chosen
	{ "cone",				FT_FLOAT,	OFS( cone ),		0, 360, NULL,		FF_RULE },
	{ "knockback",			FT_INT,		OFS( knockback ),	0, 2000, NULL,		FF_RULE },
	{ "hold",				FT_INT,		OFS( hold ),		0, 1, NULL,			FF_RULE },
	{ "knock_last",			FT_INT,		OFS( knockLast ),	0, 1, NULL,			FF_RULE },
	{ "saber_off",			FT_INT,		OFS( saberOff ),	0, 1, NULL,			FF_RULE },
	{ "renew_ms",			FT_INT,		OFS( renewMs ),		0, 600000, NULL,	FF_RULE },	// resist_ms begins anew with each hit, no longer than this in all
	{ "speed_scale",		FT_INT,		OFS( speedScale ),	0, 300, NULL,		FF_RULE },
	{ "speed_ms",			FT_INT,		OFS( speedMs ),		0, 60000, NULL,		FF_RULE },
	{ "cloak_ms",			FT_INT,		OFS( cloakMs ),		0, 60000, NULL,		FF_RULE },
	{ "reflect",			FT_INT,		OFS( reflect ),		0, 100, NULL,		FF_RULE },
	{ "reflect_ms",			FT_INT,		OFS( reflectMs ),	0, 60000, NULL,		FF_RULE },
	{ "mend",				FT_INT,		OFS( mend ),		0, 10000, NULL,		FF_RULE },	// each time he is hit
	{ "mend_ms",			FT_INT,		OFS( mendMs ),		0, 600000, NULL,	FF_RULE },
	{ "mend_wait_ms",		FT_INT,		OFS( mendWaitMs ),	0, 60000, NULL,		FF_RULE },
	{ "mend_hits",			FT_INT,		OFS( mendHits ),	0, 100, NULL,		FF_RULE },
	{ "mend_jump",			FT_FLOAT,	OFS( mendJump ),	0, 16384, NULL,		FF_RULE },	// 0 = it stays
	{ "cleanse",			FT_INT,		OFS( cleanse ),		0, 4, NULL,			FF_RULE },
	{ "pull",				FT_INT,		OFS( pull ),		0, 1, NULL,			FF_RULE },
	{ "stride",				FT_INT,		OFS( stride ),		0, 1, NULL,			FF_RULE },
	{ "empower",			FT_INT,		OFS( empower ),		0, 300, NULL,		FF_RULE },	// percent more damage from his own powers
	{ "empower_ms",			FT_INT,		OFS( empowerMs ),	0, 60000, NULL,		FF_RULE },
	{ "area_ms",			FT_INT,		OFS( areaMs ),		0, 60000, NULL,		FF_RULE },
	{ "blink",				FT_INT,		OFS( blink ),		0, 4096, NULL,		FF_RULE },
	{ "knockdown",			FT_INT,		OFS( knockdown ),	0, 1, NULL,			FF_RULE },
	{ "knockup",			FT_INT,		OFS( knockup ),		0, 1000, NULL,		FF_RULE },
	{ "arc",				FT_FLOAT,	OFS( arc ),			1, 360, NULL,		FF_RULE },
	{ "aim",				FT_FLOAT,	OFS( aim ),			1, 360, NULL,		FF_RULE },
	{ "radius",				FT_FLOAT,	OFS( radius ),		0, 4096, NULL,		FF_RULE },
	{ "speed",				FT_FLOAT,	OFS( speed ),		0, 20000, NULL,		FF_RULE },
	{ "flight_ms",			FT_INT,		OFS( flightMs ),	0, 10000, NULL,		FF_RULE },	// in place of speed
	{ "return_ms",			FT_INT,		OFS( returnMs ),	0, 10000, NULL,		FF_RULE },
	{ "anim_cast",			FT_STRING,	OFS( animCast ),	STR( animCast ),	0 },
	{ "anim_cast_ms",		FT_INT,		OFS( animCastMs ),	0, 60000, NULL,		0 },
	{ "anim_hold_ms",		FT_INT,		OFS( animHoldMs ),	0, 10000, NULL,		0 },
	{ "anim_loop",			FT_STRING,	OFS( animLoop ),	STR( animLoop ),	0 },
	{ "anim_release",		FT_STRING,	OFS( animRelease ),	STR( animRelease ),	0 },
	{ "anim_release_ms",	FT_INT,		OFS( animReleaseMs ),	0, 2000, NULL,	0 },
	{ "anim_cast_from",		FT_INT,		OFS( animFrom[0] ),	0, 20000, NULL,		0 },	// only what a client shows, as the five below
	{ "anim_cast_speed",	FT_INT,		OFS( animSpeed[0] ),	0, 400, NULL,	0 },
	{ "anim_loop_from",		FT_INT,		OFS( animFrom[1] ),	0, 20000, NULL,		0 },
	{ "anim_loop_speed",	FT_INT,		OFS( animSpeed[1] ),	0, 400, NULL,	0 },
	{ "anim_release_from",	FT_INT,		OFS( animFrom[2] ),	0, 20000, NULL,		0 },
	{ "anim_release_speed",	FT_INT,		OFS( animSpeed[2] ),	0, 400, NULL,	0 },
	{ "anim_hand",			FT_NAME,	OFS( animHand ),	0, 0, bgExpForceHandNames,	0 },
	{ "sound_start",		FT_STRING,	OFS( soundStart ),	STR( soundStart ),	0 },
	{ "sound_hit",			FT_STRING,	OFS( soundHit ),	STR( soundHit ),	0 },
	{ "bot_weight",			FT_INT,		OFS( botWeight ),	0, 100, NULL,		0 },
	{ "bot_min",			FT_INT,		OFS( botMin ),		0, 16384, NULL,		0 },
};
#define NUM_FIELDS	( (int)ARRAY_LEN( fields ) )

/*
	reading
*/
typedef struct parser_s {
	const char	*file, *p;
	int			line, tokLine;		// where the reader is, where the last token began
	int			errors;
	qboolean	quoted, eof;
	qboolean	quiet;				// only counts the errors
	char		tok[256];
} parser_t;

static void ParseMsg( parser_t *ps, qboolean error, const char *fmt, ... )
{
	char	text[512];
	va_list	args;

	if ( error )
	{
		ps->errors++;
	}
	if ( ps->quiet )
	{
		return;
	}
	va_start( args, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, args );
	va_end( args );
	text[sizeof( text ) - 1] = 0;
	if ( error )
	{
		bgExpForceErrors++;
	}
	else
	{
		bgExpForceWarnings++;
	}
	Com_Printf( S_COLOR_YELLOW "%s:%d: %s%s\n", ps->file, ps->tokLine, error ? "" : "warning: ", text );
}

/* the next token; on the same line only, if wanted (then "" at its end or before a brace) */
static const char *Token( parser_t *ps, qboolean cross )
{
	int len = 0;

	ps->tok[0] = 0;
	ps->quoted = qfalse;
	while ( 1 )
	{
		if ( *ps->p == '\n' )
		{
			if ( !cross )
			{
				ps->tokLine = ps->line;
				return ps->tok;
			}
			ps->line++;
			ps->p++;
		}
		else if ( ps->p[0] == '/' && ps->p[1] == '/' )
		{
			while ( *ps->p && *ps->p != '\n' )
			{
				ps->p++;
			}
		}
		else if ( ps->p[0] == '/' && ps->p[1] == '*' )
		{
			ps->tokLine = ps->line;
			for ( ps->p += 2; *ps->p && !( ps->p[0] == '*' && ps->p[1] == '/' ); ps->p++ )
			{
				if ( *ps->p == '\n' )
				{
					ps->line++;
				}
			}
			if ( !*ps->p )
			{
				ParseMsg( ps, qtrue, "a comment does not end" );
				ps->eof = qtrue;
				return ps->tok;
			}
			ps->p += 2;
		}
		else if ( *ps->p && (unsigned char)*ps->p <= ' ' )
		{
			ps->p++;
		}
		else
		{
			break;
		}
	}
	ps->tokLine = ps->line;
	if ( !*ps->p )
	{
		ps->eof = qtrue;
		return ps->tok;
	}
	if ( *ps->p == '{' || *ps->p == '}' )
	{
		if ( !cross )
		{
			return ps->tok;
		}
		ps->tok[0] = *ps->p++;
		ps->tok[1] = 0;
		return ps->tok;
	}
	if ( *ps->p == '"' )
	{
		ps->quoted = qtrue;
		ps->p++;
	}
	while ( *ps->p && *ps->p != '\n' )
	{
		if ( ps->quoted ? *ps->p == '"' : ( (unsigned char)*ps->p <= ' ' || *ps->p == '{' || *ps->p == '}' || *ps->p == '"'
			|| ( ps->p[0] == '/' && ( ps->p[1] == '/' || ps->p[1] == '*' ) ) ) )
		{
			break;
		}
		if ( len < (int)sizeof( ps->tok ) - 1 && *ps->p != '\r' )
		{
			ps->tok[len] = *ps->p;
		}
		len++;
		ps->p++;
	}
	ps->tok[len < (int)sizeof( ps->tok ) ? len : (int)sizeof( ps->tok ) - 1] = 0;
	if ( len >= (int)sizeof( ps->tok ) )
	{
		ParseMsg( ps, qtrue, "a word of %d characters, %d is the most", len, (int)sizeof( ps->tok ) - 1 );
	}
	if ( ps->quoted )
	{
		if ( *ps->p == '"' )
		{
			ps->p++;
		}
		else
		{
			ParseMsg( ps, qtrue, "a quote does not end on its line" );
		}
	}
	return ps->tok;
}

/* over the rest of a line, up to a brace */
static void SkipLine( parser_t *ps )
{
	const int errors = ps->errors, all = bgExpForceErrors;

	do
	{
		Token( ps, qfalse );
	} while ( ps->tok[0] || ps->quoted );
	ps->errors = errors;
	bgExpForceErrors = all;
}

/* the rest of a line must be empty */
static void EndLine( parser_t *ps )
{
	const char *tok = Token( ps, qfalse );

	if ( tok[0] )
	{
		ParseMsg( ps, qtrue, "'%s' is too much on this line", tok );
		SkipLine( ps );
	}
}

/* to the end of the open block */
static void SkipBlock( parser_t *ps )
{
	int depth = 1;

	while ( !ps->eof )
	{
		const char *tok = Token( ps, qtrue );
		if ( ps->quoted )
		{
			continue;
		}
		if ( tok[0] == '{' )
		{
			depth++;
		}
		else if ( tok[0] == '}' && --depth <= 0 )
		{
			return;
		}
	}
}

/* the rest of a wrong line, and the block that belongs to it */
static void SkipHead( parser_t *ps )
{
	parser_t	before;
	int			errors;

	SkipLine( ps );
	before = *ps;
	if ( Token( ps, qtrue )[0] == '{' && !ps->quoted )
	{
		SkipBlock( ps );
		return;
	}
	errors = ps->errors;
	*ps = before;
	ps->errors = errors;
}

static qboolean ParseNumber( const char *text, double *out )
{
	char		*end;
	const char	*c;
	int			digits = 0;

	for ( c = text; *c; c++ )
	{	// (strtod also takes "nan", "inf" and hexadecimal)
		if ( *c >= '0' && *c <= '9' )
		{
			digits++;
		}
		else if ( *c != '.' && !( c == text && ( *c == '-' || *c == '+' ) ) )
		{
			return qfalse;
		}
	}
	if ( !digits || digits > 15 )
	{
		return qfalse;
	}
	*out = strtod( text, &end );
	return *end ? qfalse : qtrue;
}

static int NameIndex( const char *const *names, const char *name )
{
	int i;

	for ( i = 0; names[i]; i++ )
	{
		if ( !Q_stricmp( names[i], name ) )
		{
			return i;
		}
	}
	return -1;
}

/* words separated by spaces */
static const char *NextWord( const char **list, char *word, int size )
{
	const char	*p = *list;
	int			len = 0;

	while ( *p && (unsigned char)*p <= ' ' )
	{
		p++;
	}
	while ( *p && (unsigned char)*p > ' ' )
	{
		if ( len < size - 1 )
		{
			word[len++] = *p;
		}
		p++;
	}
	word[len] = 0;
	*list = p;
	return word;
}

const char *BG_ExpForce_OneOf( const char *words, int seed )
{
	static char	word[EXPFORCE_FX];
	const char	*list = words;
	int			n, count = 0;

	while ( *NextWord( &list, word, sizeof( word ) ) )
	{
		count++;
	}
	list = words;
	for ( n = count ? (int)( (unsigned int)seed % count ) : -1; n >= 0; n-- )
	{
		NextWord( &list, word, sizeof( word ) );
	}
	return word;
}

static int NameBits( const char *const *names, const char *list, char *bad, int badSize )
{
	int		bits = 0;
	char	word[EXPFORCE_ID];

	while ( *NextWord( &list, word, sizeof( word ) ) )
	{
		const int i = NameIndex( names, word );
		if ( !Q_stricmp( word, "all" ) || !Q_stricmp( word, "any" ) || !Q_stricmp( word, "none" ) )
		{	// (no class at all: open to everybody)
			bits = !Q_stricmp( word, "all" ) ? 0x7fffffff : 0;
			continue;
		}
		if ( i < 0 )
		{
			Q_strncpyz( bad, word, badSize );
			return -1;
		}
		bits |= 1 << i;
	}
	return bits;
}

int BG_ExpForce_Classes( const char *names )
{
	char bad[EXPFORCE_ID];

	return NameBits( bgExpForceClassNames, names, bad, sizeof( bad ) );
}

qboolean BG_ExpForce_GoodId( const char *id )
{
	const char *c;

	for ( c = id; *c; c++ )
	{
		if ( !( ( *c >= 'a' && *c <= 'z' ) || ( *c >= '0' && *c <= '9' ) || *c == '_' ) )
		{
			return qfalse;
		}
	}
	return ( c != id && c - id < EXPFORCE_ID ) ? qtrue : qfalse;
}

static const field_t *FindField( const char *key )
{
	int i;

	for ( i = 0; i < NUM_FIELDS; i++ )
	{
		if ( !Q_stricmp( fields[i].key, key ) )
		{
			return &fields[i];
		}
	}
	return NULL;
}

/* a value as text into a definition; what is wrong with it, or NULL */
static const char *SetField( expForceDef_t *def, const field_t *f, const char *value )
{
	static char	err[160];
	byte		*at = (byte *)def + f->ofs;
	double		n;
	int			i;
	char		bad[EXPFORCE_ID];

	if ( !value[0] )
	{
		Com_sprintf( err, sizeof( err ), "%s has no value", f->key );
		return err;
	}
	switch ( f->type )
	{
	case FT_STRING:
		if ( strlen( value ) >= (size_t)f->max )
		{
			Com_sprintf( err, sizeof( err ), "%s has %d characters, %d is the most", f->key, (int)strlen( value ), (int)f->max - 1 );
			return err;
		}
		Q_strncpyz( (char *)at, value, (int)f->max );
		return NULL;
	case FT_NAME:
		i = NameIndex( f->names, value );
		if ( i < 0 )
		{
			Com_sprintf( err, sizeof( err ), "%s cannot be '%s'", f->key, value );
			return err;
		}
		*(int *)at = i;
		return NULL;
	case FT_BITS:
		i = NameBits( f->names, value, bad, sizeof( bad ) );
		if ( i < 0 )
		{
			Com_sprintf( err, sizeof( err ), "%s cannot be '%s'", f->key, bad );
			return err;
		}
		*(int *)at = i;
		return NULL;
	default:
		if ( !ParseNumber( value, &n ) || ( f->type == FT_INT && n != floor( n ) ) )
		{
			Com_sprintf( err, sizeof( err ), "%s needs %s number, not '%s'", f->key, f->type == FT_INT ? "a whole" : "a", value );
			return err;
		}
		if ( n < f->min || n > f->max )
		{
			Com_sprintf( err, sizeof( err ), "%s is %s, it must be from %g to %g", f->key, value, f->min, f->max );
			return err;
		}
		if ( f->type == FT_INT )
		{
			*(int *)at = (int)n;
		}
		else
		{
			*(float *)at = (float)n;
		}
		return NULL;
	}
}

/* do its values fit together */
/* the blows of a strike, from "8@0 8@334 14@1167". Without that list there is one, of "damage". hitCount 0: it is no such list */
static void ReadHits( expForceDef_t *d )
{
	const char	*p = d->hits;
	int			sum = 0;

	d->hitCount = 0;
	if ( !*p )
	{
		d->hitCount = 1;
		d->hitAt[0] = 0;
		d->hitDamage[0] = d->damage;
		return;
	}
	while ( *p )
	{
		const int	n = d->hitCount;
		int			used = 0;

		if ( n == MAX_EXPFORCE_HITS || sscanf( p, "%5d@%5d%n", &d->hitDamage[n], &d->hitAt[n], &used ) != 2 || !used || ( p[used] && p[used] != ' ' )
			|| d->hitDamage[n] < 1 || d->hitDamage[n] > 10000 || d->hitAt[n] > 10000 || ( n ? d->hitAt[n] < d->hitAt[n - 1] + 50 : d->hitAt[n] != 0 ) )
		{
			d->hitCount = 0;
			return;
		}
		sum += d->hitDamage[n];
		d->hitCount++;
		for ( p += used; *p == ' '; p++ ) {}
	}
	d->damage = sum;
}

static void CheckAbility( parser_t *ps, const expForceDef_t *d )
{
	const qboolean	hostile = d->damage || d->damageTick || d->damageOver || d->stunMs || d->rootMs || d->slowMs || d->interruptMs
		|| d->knockback || d->knockup || d->knockdown || d->saberOff || d->stride ? qtrue : qfalse;
	const qboolean	kindly = d->heal || d->healTick || d->healOver || d->shield || d->resist || d->repelMs || d->empower || d->blink
		|| ( d->speedMs && !d->stride ) || d->cloakMs || d->reflect || d->mend || d->cleanse || d->pull ? qtrue : qfalse;

	if ( !d->name[0] )
	{
		ParseMsg( ps, qtrue, "%s has no name", d->id );
	}
	if ( d->kind < 0 )
	{
		ParseMsg( ps, qtrue, "%s has no kind", d->id );
		return;
	}
	if ( d->kind == EFK_CINEMATIC )
	{
		if ( d->costStart || d->costTick || hostile || kindly || d->cooldownMs || d->saber || d->afterBlockMs || d->leap )
		{
			ParseMsg( ps, qtrue, "%s is cinematic: it cannot have a cost, a cooldown, damage or healing", d->id );
		}
		if ( d->speed <= 0 )
		{
			ParseMsg( ps, qtrue, "%s has no speed", d->id );
		}
		return;
	}
	if ( !d->users )
	{
		ParseMsg( ps, qtrue, "%s has no users", d->id );
	}
	if ( d->power < 0 )
	{
		ParseMsg( ps, qtrue, "%s has no power: whose rules does it follow (duels, absorb, forbidden powers)", d->id );
	}
	if ( d->target != EFT_SELF && d->range <= 0 )
	{
		ParseMsg( ps, qtrue, "%s has no range", d->id );
	}
	if ( d->kind == EFK_CHANNEL )
	{
		if ( d->channelMs <= 0 || d->tickMs <= 0 || d->firstTickMs > d->channelMs )
		{
			ParseMsg( ps, qtrue, "%s is a channel: it needs channel_ms and tick_ms, and its first tick inside them", d->id );
		}
		else if ( BG_ExpForce_NumTicks( d ) > MAX_EXPFORCE_TICKS )
		{
			ParseMsg( ps, qtrue, "%s has %d ticks, %d is the most", d->id, BG_ExpForce_NumTicks( d ), MAX_EXPFORCE_TICKS );
		}
		if ( d->damage || d->heal )
		{
			ParseMsg( ps, qtrue, "%s is a channel: it needs damage_tick and heal_tick", d->id );
		}
		if ( d->target == EFT_AIM )
		{	// (its ticks need somebody: with nobody at the crosshair it would only take its cost)
			ParseMsg( ps, qtrue, "%s is a channel: its target cannot be aim", d->id );
		}
	}
	else if ( d->channelMs || d->damageTick || d->healTick || d->costTick )
	{
		ParseMsg( ps, qtrue, "%s is no channel, it cannot have channel_ms, damage_tick, heal_tick or cost_tick", d->id );
	}
	if ( d->kind == EFK_PROJECTILE && ( d->speed <= 0 ) == !d->flightMs )
	{
		ParseMsg( ps, qtrue, d->flightMs ? "%s has speed and flight_ms, one is enough" : "%s has no speed", d->id );
	}
	if ( d->kind != EFK_PROJECTILE && d->flightMs )
	{
		ParseMsg( ps, qtrue, "%s does not fly, it cannot have flight_ms", d->id );
	}
	if ( d->kind == EFK_CHANNEL && ( d->releaseMs || d->releaseSpeed > 0 ) )
	{
		ParseMsg( ps, qtrue, "%s is a channel, it cannot have release_ms or release_speed", d->id );
	}
	if ( d->kind == EFK_CAST && !d->castMs )
	{
		ParseMsg( ps, qtrue, "%s has no cast_ms", d->id );
	}
	if ( BG_ExpForce_Helps( d ) ? hostile : kindly )
	{
		ParseMsg( ps, qtrue, "%s would hurt a friend or heal an enemy", d->id );
	}
	else if ( !hostile && !kindly )
	{
		ParseMsg( ps, qfalse, "%s neither hurts nor helps anybody", d->id );
	}
	if ( d->overMs ? ( d->overTickMs < 100 || d->overTickMs > d->overMs || !( d->damageOver || d->healOver ) || d->overMs / d->overTickMs > MAX_EXPFORCE_TICKS )
		: ( d->overTickMs || d->damageOver || d->healOver ) )
	{
		ParseMsg( ps, qtrue, "%s: over_ms, over_tick_ms (100 or more) and damage_over or heal_over belong together, with %d ticks at most", d->id, MAX_EXPFORCE_TICKS );
	}
	if ( !d->hitCount )
	{
		ParseMsg( ps, qtrue, "%s: hits is a list like \"8@0 14@1167\": 1 to %d blows, the first at 0, each 50 ms or more after the last, none after 10 s", d->id, MAX_EXPFORCE_HITS );
	}
	if ( d->saber == EFR_STRIKE && ( d->kind != EFK_INSTANT || d->target != EFT_ENEMY || d->radius > 0 || !d->damage ) )
	{
		ParseMsg( ps, qtrue, "%s strikes with the saber: it has to be instant, on one enemy, with damage or hits", d->id );
	}
	if ( d->saber == EFR_THROW ? ( d->kind != EFK_PROJECTILE || d->target != EFT_AIM || d->flightMs < 100 || d->returnMs < 100 || d->radius <= 0 || !d->damage || d->homing
		|| d->releaseMs || d->releaseSpeed > 0 || d->recoveryMs < d->flightMs + d->returnMs ) : d->returnMs != 0 )
	{
		ParseMsg( ps, qtrue, "%s: saber throw is for kind projectile and target aim, with damage, radius, flight_ms and return_ms (100 or more) and a recovery_ms that is no shorter than both; return_ms needs it", d->id );
	}
	if ( d->hits[0] && ( d->saber != EFR_STRIKE || d->leap || d->stride || d->releaseMs || d->releaseSpeed > 0 || d->overMs ) )
	{
		ParseMsg( ps, qtrue, "%s: hits needs saber strike, without leap, stride, release_ms, release_speed and over_ms", d->id );
	}
	if ( d->leap && ( d->target != EFT_ENEMY || ( d->kind != EFK_INSTANT && d->kind != EFK_CAST ) || d->stride || d->releaseMs < 200 || d->jumpMs || d->airMs || d->releaseSpeed > 0 ) )
	{
		ParseMsg( ps, qtrue, "%s: leap is for target enemy, kind instant or cast, with release_ms of 200 or more, without jump_ms, air_ms, release_speed and stride", d->id );
	}
	if ( d->step && ( d->target != EFT_ENEMY || !d->saber || d->castMs < 100 || d->leap || d->stride ) )
	{
		ParseMsg( ps, qtrue, "%s: step is for a power with the saber on target enemy, with cast_ms of 100 or more, without leap and stride", d->id );
	}
	if ( !d->leap && ( !d->jumpMs != !d->airMs || ( d->jumpMs && ( d->saber == EFR_NONE || d->jumpMs >= d->castMs + ( d->hitCount > 1 ? d->hitAt[d->hitCount - 1] : 0 ) || d->airMs < 200 ) ) ) )
	{
		ParseMsg( ps, qtrue, "%s: jump_ms (before the last blow) and air_ms (200 or more) belong together, for a power with the saber", d->id );
	}
	if ( d->airHeight && !d->leap && !d->jumpMs )
	{
		ParseMsg( ps, qtrue, "%s: air_height needs leap or jump_ms", d->id );
	}
	if ( d->move == EFM_STILL && d->kind != EFK_CHANNEL && !d->saber )
	{
		ParseMsg( ps, qtrue, "%s: move still is for a channel or a power with the saber", d->id );
	}
	if ( ( d->slowEnd && !d->slow ) || ( d->damageEnd && !d->damageOver ) )
	{
		ParseMsg( ps, qtrue, "%s: slow_end needs slow, damage_end needs damage_over", d->id );
	}
	if ( d->leech && !d->damage && !d->damageTick )
	{
		ParseMsg( ps, qtrue, "%s: leech needs damage or damage_tick", d->id );
	}
	if ( !d->combo[0] != !d->comboScale || ( d->comboScale && !d->damage && !d->damageTick ) )
	{
		ParseMsg( ps, qtrue, "%s: combo and combo_scale belong together, and they need damage or damage_tick", d->id );
	}
	if ( !d->slow != !d->slowMs )
	{
		ParseMsg( ps, qtrue, "%s: slow and slow_ms belong together", d->id );
	}
	if ( !d->shield != !d->shieldMs || ( d->shieldLockMs && !d->shield ) )
	{
		ParseMsg( ps, qtrue, "%s: shield and shield_ms belong together, shield_lock_ms needs them", d->id );
	}
	if ( d->cone > 0 && ( d->target != EFT_AIM || d->kind == EFK_PROJECTILE || d->kind == EFK_CHANNEL || d->radius > 0 ) )
	{
		ParseMsg( ps, qtrue, "%s: cone needs target aim and kind instant or cast, and no radius: its size is the range", d->id );
	}
	if ( d->target == EFT_GROUND && ( d->radius <= 0 || d->kind == EFK_PROJECTILE || d->knockLast ) )
	{
		ParseMsg( ps, qtrue, "%s: target ground needs a radius and kind instant, cast or channel, without knock_last", d->id );
	}
	if ( d->areaMs && ( d->target != EFT_GROUND || d->kind == EFK_CHANNEL || d->tickMs < 100 || d->areaMs < d->tickMs || BG_ExpForce_NumTicks( d ) > MAX_EXPFORCE_TICKS ) )
	{
		ParseMsg( ps, qtrue, "%s: area_ms needs target ground, kind instant or cast and tick_ms (100 or more), with %d ticks at most", d->id, MAX_EXPFORCE_TICKS );
	}
	if ( d->hold && ( d->kind != EFK_CHANNEL || !d->costTick ) )
	{
		ParseMsg( ps, qtrue, "%s: hold is for a channel with cost_tick", d->id );
	}
	if ( d->knockLast && ( d->kind != EFK_CHANNEL || !( d->knockback || d->knockup || d->knockdown ) ) )
	{
		ParseMsg( ps, qtrue, "%s: knock_last is for a channel with knockback, knockup or knockdown", d->id );
	}
	if ( !d->empower != !d->empowerMs )
	{
		ParseMsg( ps, qtrue, "%s: empower and empower_ms belong together", d->id );
	}
	if ( !d->speedScale != !d->speedMs || !d->reflect != !d->reflectMs || !d->mend != !d->mendMs || !d->mend != !d->mendHits || ( !d->mend && ( d->mendWaitMs || d->mendJump > 0 ) ) )
	{
		ParseMsg( ps, qtrue, "%s: speed_scale and speed_ms, reflect and reflect_ms, mend and mend_ms and mend_hits belong together, mend_wait_ms and mend_jump need mend", d->id );
	}
	if ( ( d->speedMs || d->cloakMs || d->reflect ) && ( ( d->target != EFT_SELF && !d->stride ) || d->kind == EFK_CHANNEL || ( d->stride && ( d->cloakMs || d->reflect ) ) ) )
	{
		ParseMsg( ps, qtrue, "%s: speed_scale, cloak_ms and reflect are for a power on oneself that is no channel, speed_scale also for stride", d->id );
	}
	if ( d->renewMs && d->renewMs <= d->resistMs )
	{
		ParseMsg( ps, qtrue, "%s: renew_ms must be longer than resist_ms", d->id );
	}
	if ( d->pull && ( d->target != EFT_ALLY || d->kind == EFK_CHANNEL || d->kind == EFK_PROJECTILE || d->speed < 300 ) )
	{
		ParseMsg( ps, qtrue, "%s: pull is for target ally, kind instant or cast, with speed of 300 or more", d->id );
	}
	if ( d->stride && ( d->target != EFT_ENEMY || d->kind == EFK_CHANNEL || d->kind == EFK_PROJECTILE ) )
	{
		ParseMsg( ps, qtrue, "%s: stride is for target enemy, kind instant or cast", d->id );
	}
	if ( d->blink && ( d->target != EFT_SELF || d->kind == EFK_CHANNEL ) )
	{
		ParseMsg( ps, qtrue, "%s: blink is for a power on oneself that is no channel", d->id );
	}
	if ( !d->resist != !d->resistMs || ( !d->resist && ( d->resistWhat || d->resistHits || d->thorns ) ) )
	{
		ParseMsg( ps, qtrue, "%s: resist and resist_ms belong together, resist_what, resist_hits and thorns need them", d->id );
	}
	if ( d->kind == EFK_CHANNEL && ( ( d->resistMs && d->resistMs <= d->tickMs ) || ( d->repelMs && d->repelMs <= d->tickMs ) ) )
	{
		ParseMsg( ps, qtrue, "%s is a channel: each tick gives its ward anew, so resist_ms and repel_ms must be longer than tick_ms", d->id );
	}
	if ( d->repelRadius && !d->repelMs )
	{
		ParseMsg( ps, qtrue, "%s: repel_radius needs repel_ms", d->id );
	}
	if ( d->statusBreakMs && !d->stunMs && !d->rootMs )
	{
		ParseMsg( ps, qtrue, "%s: status_break_ms needs stun_ms or root_ms", d->id );
	}
	if ( d->rangeMin > 0 && ( d->rangeMin >= d->range || ( d->target != EFT_ENEMY && d->target != EFT_AIM ) ) )
	{
		ParseMsg( ps, qtrue, "%s: range_min must be below range, and it is only for enemy and aim", d->id );
	}
	if ( d->charges > 1 && ( !d->cooldownMs || d->group[0] || d->charges * (double)d->cooldownMs > 3600000 ) )
	{
		ParseMsg( ps, qtrue, "%s: charges need cooldown_ms, together an hour at most, and no group", d->id );
	}
	if ( ( d->animLoop[0] && !Q_stricmp( d->animLoop, d->animCast ) )
		|| ( d->animRelease[0] && !Q_stricmp( d->animRelease, d->animLoop[0] ? d->animLoop : d->animCast ) ) )
	{
		ParseMsg( ps, qfalse, "%s: the same animation twice in a row does not begin anew, it goes on", d->id );
	}
}

static qboolean IsMark( const char *tok )
{
	return ( !Q_stricmp( tok, "src" ) || !Q_stricmpn( tok, "src:", 4 ) || !Q_stricmp( tok, "calc" ) || !Q_stricmp( tok, "nicjk" ) )
		? qtrue : qfalse;
}

/* a value of a mode or a profile, for later. Whether it is one is asked now: this server may never use that mode or profile */
static void AddSet( parser_t *ps, const char *ability, const char *key, const char *value, int mode, int profile )
{
	static expForceDef_t	test;
	expForceSet_t			*s;
	const field_t			*f = FindField( key );
	const char				*err;

	if ( !f || ( f->flags & FF_FIXED ) )
	{
		ParseMsg( ps, qtrue, f ? "%s cannot be changed" : "unknown key '%s'", key );
		return;
	}
	err = SetField( &test, f, value );
	if ( err )
	{
		ParseMsg( ps, qtrue, "%s", err );
		return;
	}
	if ( strlen( value ) >= sizeof( s->value ) )
	{
		ParseMsg( ps, qtrue, "the value of %s is too long", key );
		return;
	}
	if ( numSets >= MAX_EXPFORCE_SETS )
	{
		ParseMsg( ps, qtrue, "more than %d changed values", MAX_EXPFORCE_SETS );
		return;
	}
	s = &sets[numSets++];
	Q_strncpyz( s->ability, ability, sizeof( s->ability ) );
	Q_strncpyz( s->key, key, sizeof( s->key ) );
	Q_strncpyz( s->value, value, sizeof( s->value ) );
	Q_strncpyz( s->file, ps->file, sizeof( s->file ) );
	s->line = ps->tokLine;
	s->mode = mode;
	s->profile = profile;
}

/* key value [mark], the key is read already */
static void ParseField( parser_t *ps, expForceDef_t *def, const char *key, int mode )
{
	const field_t	*f = FindField( key );
	const int		errors = ps->errors;
	char			value[256];
	const char		*err = NULL, *tok;

	if ( !f )
	{
		ParseMsg( ps, qtrue, "unknown key '%s'", key );
		SkipLine( ps );
		return;
	}
	Q_strncpyz( value, Token( ps, qfalse ), sizeof( value ) );
	if ( mode >= 0 )
	{
		AddSet( ps, def->id, key, value, mode, -1 );
	}
	else if ( ( err = SetField( def, f, value ) ) != NULL )
	{
		ParseMsg( ps, qtrue, "%s", err );
	}
	if ( ps->errors != errors )
	{
		SkipLine( ps );
		return;
	}
	if ( f->flags & FF_RULE )
	{
		tok = Token( ps, qfalse );
		if ( !IsMark( tok ) )
		{
			ParseMsg( ps, qtrue, "%s does not say where it comes from (src, src:<record>, calc or nicjk)", key );
			SkipLine( ps );
			return;
		}
		if ( mode < 0 )
		{
			def->marks[!Q_stricmpn( tok, "src", 3 ) ? 0 : !Q_stricmp( tok, "calc" ) ? 1 : 2]++;
		}
	}
	EndLine( ps );
}

static void ParseAbility( parser_t *ps, const char *id )
{
	static expForceDef_t	d;
	const int				firstSet = numSets, line = ps->tokLine;
	const int				errors = ps->errors;

	memset( &d, 0, sizeof( d ) );
	Q_strncpyz( d.id, id, sizeof( d.id ) );
	Q_strncpyz( d.file, ps->file, sizeof( d.file ) );
	d.line = line;
	d.kind = -1;
	d.power = -1;
	d.arc = 360;
	d.aim = 30;
	d.maxTargets = d.charges = 1;
	d.anims[0] = d.anims[1] = d.anims[2] = -1;
	d.wheel = EFW_DAMAGE;
	if ( BG_ExpForce_Find( id ) >= 0 )
	{
		ParseMsg( ps, qtrue, "a second ability %s (the first: %s:%d)", id, bgExpForce[BG_ExpForce_Find( id )].file,
			bgExpForce[BG_ExpForce_Find( id )].line );
	}
	while ( 1 )
	{
		char key[256];

		Q_strncpyz( key, Token( ps, qtrue ), sizeof( key ) );
		if ( ps->eof )
		{
			ParseMsg( ps, qtrue, "the file ends inside the ability %s of line %d", id, line );
			break;
		}
		if ( key[0] == '}' )
		{
			break;
		}
		if ( !Q_stricmp( key, "source" ) )
		{
			const char *tok = Token( ps, qfalse );
			if ( !tok[0] || strlen( tok ) >= sizeof( d.source ) )
			{
				ParseMsg( ps, qtrue, "source needs a record name of up to %d characters, and its number", (int)sizeof( d.source ) - 1 );
				SkipLine( ps );
				continue;
			}
			Q_strncpyz( d.source, tok, sizeof( d.source ) );
			tok = Token( ps, qfalse );
			if ( strlen( tok ) >= sizeof( d.sourceId ) || strspn( tok, "0123456789" ) != strlen( tok ) )
			{
				ParseMsg( ps, qtrue, "'%s' is no record number", tok );
				SkipLine( ps );
				continue;
			}
			Q_strncpyz( d.sourceId, tok, sizeof( d.sourceId ) );
			EndLine( ps );
		}
		else if ( !Q_stricmp( key, "mode" ) )
		{
			const int mode = atoi( Token( ps, qfalse ) );
			if ( mode != 1 && mode != 2 )
			{
				ParseMsg( ps, qtrue, "mode is followed by 1 or 2 and its values in { }" );
				SkipLine( ps );
				continue;
			}
			if ( Token( ps, qtrue )[0] != '{' )
			{
				ParseMsg( ps, qtrue, "'{' expected after mode %d", mode );
				continue;
			}
			while ( 1 )
			{
				Q_strncpyz( key, Token( ps, qtrue ), sizeof( key ) );
				if ( ps->eof || key[0] == '}' )
				{
					break;		// (at the end of the file the loop outside says so)
				}
				ParseField( ps, &d, key, mode );
			}
		}
		else if ( key[0] == '{' )
		{
			ParseMsg( ps, qtrue, "'{' is not expected here" );
			SkipBlock( ps );
		}
		else
		{
			ParseField( ps, &d, key, -1 );
		}
	}
	if ( ps->errors == errors )
	{
		ps->tokLine = line;
		ReadHits( &d );
		CheckAbility( ps, &d );
	}
	if ( ps->errors == errors && bgNumExpForce >= MAX_EXPFORCE )
	{
		ParseMsg( ps, qtrue, "more than %d abilities", MAX_EXPFORCE );
	}
	if ( ps->errors != errors )
	{
		numSets = firstSet;
		Com_Printf( S_COLOR_YELLOW "%s:%d: ability %s is left out\n", ps->file, line, id );
		return;
	}
	bgExpForce[bgNumExpForce++] = d;
}

/* again <caster | projectile | target> <ms>, stop <slot> <ms> */
static void ParseSlotTime( parser_t *ps, const char *key, qboolean again, int *times )
{
	const int	slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );
	double		n = 0;

	if ( again ? slot != EFV_CASTER && slot != EFV_PROJECTILE && slot != EFV_TARGET : slot < 0 )
	{
		ParseMsg( ps, qtrue, again ? "%s is followed by caster, projectile or target, not by '%s'" : "%s is followed by a place, '%s' is none", key, ps->tok );
		SkipLine( ps );
		return;
	}
	if ( !ParseNumber( Token( ps, qfalse ), &n ) || n < 100 || n > 60000 )
	{
		ParseMsg( ps, qtrue, "%s %s needs a number from 100 to 60000", key, bgExpForceSlotNames[slot] );
		SkipLine( ps );
		return;
	}
	times[slot] = (int)n;
	EndLine( ps );
}

/* from caster|arc target, from impact first, from projectile "<bone>" */
static void ParseFrom( parser_t *ps, expForceVisual_t *v )
{
	const int slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );

	if ( slot == EFV_PROJECTILE )
	{
		Token( ps, qfalse );
		if ( !ps->tok[0] || strlen( ps->tok ) >= sizeof( v->startBone ) )
		{
			ParseMsg( ps, qtrue, "from projectile needs a bone of up to %d characters", (int)sizeof( v->startBone ) - 1 );
			SkipLine( ps );
			return;
		}
		Q_strncpyz( v->startBone, ps->tok, sizeof( v->startBone ) );
		EndLine( ps );
		return;
	}
	if ( slot == EFV_IMPACT )
	{
		if ( Q_stricmp( Token( ps, qfalse ), "first" ) )
		{
			ParseMsg( ps, qtrue, "from impact can only be 'first'" );
			SkipLine( ps );
			return;
		}
		v->fromFirst = 1;
		EndLine( ps );
		return;
	}
	if ( slot == EFV_RELEASE || slot == EFV_CASTER )
	{
		const char *at = ps->p;
		const int	line = ps->line;
		if ( !Q_stricmp( Token( ps, qfalse ), "self" ) )
		{
			v->swap[slot] = 2;
			EndLine( ps );
			return;
		}
		ps->p = at;
		ps->line = line;
	}
	if ( slot != EFV_CASTER && slot != EFV_ARC )
	{	// the others lie on one of the two
		ParseMsg( ps, qtrue, "from is followed by caster, arc, impact or projectile, or by release self, not by '%s'", ps->tok );
		SkipLine( ps );
		return;
	}
	if ( Q_stricmp( Token( ps, qfalse ), "target" ) )
	{
		ParseMsg( ps, qtrue, "from %s can only be 'target'", bgExpForceSlotNames[slot] );
		SkipLine( ps );
		return;
	}
	v->swap[slot] = 1;
	EndLine( ps );
}

/* once <slot> */
static void ParseOnce( parser_t *ps, int *once )
{
	const int slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );

	if ( slot != EFV_ARC && slot != EFV_IMPACT )
	{	// (the others are not shown to further victims, or belong to them)
		ParseMsg( ps, qtrue, "once is followed by arc or impact, not by '%s'", ps->tok );
		SkipLine( ps );
		return;
	}
	once[slot] = 1;
	EndLine( ps );
}

/* tilt <degrees>: how far the spin of thrown sabers leans over */
static void ParseTilt( parser_t *ps, float *tilt )
{
	double n;

	if ( !ParseNumber( Token( ps, qfalse ), &n ) || n < 0 || n > 90 )
	{
		ParseMsg( ps, qtrue, "tilt needs degrees from 0 to 90" );
		SkipLine( ps );
		return;
	}
	*tilt = (float)n;
	EndLine( ps );
}

/* weapon_away caster [<from ms> <until ms>], weapon_away target */
static void ParseAway( parser_t *ps, expForceVisual_t *v )
{
	double from, until;

	Token( ps, qfalse );
	if ( !Q_stricmp( ps->tok, "target" ) )
	{
		v->awayTarget = 1;
		EndLine( ps );
		return;
	}
	if ( Q_stricmp( ps->tok, "caster" ) )
	{
		ParseMsg( ps, qtrue, "weapon_away needs caster or target" );
		SkipLine( ps );
		return;
	}
	v->away[0] = 0;
	v->away[1] = -1;
	if ( !Token( ps, qfalse )[0] )
	{
		return;
	}
	if ( !ParseNumber( ps->tok, &from ) || !ParseNumber( Token( ps, qfalse ), &until ) || from < 0 || until <= from || until > 60000 )
	{
		ParseMsg( ps, qtrue, "weapon_away caster needs no times or two, ms from the beginning of the cast" );
		v->away[1] = 0;
		SkipLine( ps );
		return;
	}
	v->away[0] = (int)from;
	v->away[1] = (int)until;
	EndLine( ps );
}

/* flies <units per second> */
static void ParseFlies( parser_t *ps, float *speed )
{
	double n;

	if ( !ParseNumber( Token( ps, qfalse ), &n ) || n < 1 || n > 20000 )
	{
		ParseMsg( ps, qtrue, "flies needs a speed from 1 to 20000" );
		SkipLine( ps );
		return;
	}
	*speed = (float)n;
	EndLine( ps );
}

/* shake caster|release|impact <strength> <ms> [delay]. impact: the view of who is hit, at once */
static void ParseShake( parser_t *ps, expForceShake_t *shake )
{
	const int	slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );
	double		strength, ms, delay = 0;
	int			i;

	if ( slot != EFV_CASTER && slot != EFV_RELEASE && slot != EFV_IMPACT )
	{
		ParseMsg( ps, qtrue, "shake is followed by caster, release or impact, not by '%s'", ps->tok );
		SkipLine( ps );
		return;
	}
	if ( !ParseNumber( Token( ps, qfalse ), &strength ) || strength <= 0 || strength > 10 || !ParseNumber( Token( ps, qfalse ), &ms ) || ms < 1 || ms > 10000 )
	{
		ParseMsg( ps, qtrue, "shake %s needs a strength up to 10 and 1 to 10000 ms", bgExpForceSlotNames[slot] );
		SkipLine( ps );
		return;
	}
	if ( Token( ps, qfalse )[0] && ( !ParseNumber( ps->tok, &delay ) || delay < 0 || delay > ( slot == EFV_IMPACT ? 0 : 60000 ) ) )
	{
		ParseMsg( ps, qtrue, "the delay '%s' is no number from 0 to 60000, or this shake has none", ps->tok );
		SkipLine( ps );
		return;
	}
	for ( i = 0; i < EXPFORCE_SHAKES && shake[i].strength > 0; i++ )
	{
	}
	if ( i == EXPFORCE_SHAKES )
	{
		ParseMsg( ps, qtrue, "more than %d lines shake", EXPFORCE_SHAKES );
	}
	else
	{
		shake[i].slot = slot;
		shake[i].strength = (float)strength;
		shake[i].ms = (int)ms;
		shake[i].delay = (int)delay;
	}
	EndLine( ps );
}

/* needs_hit impact */
static void ParseNeedsHit( parser_t *ps, int *needsHit )
{
	if ( NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) ) != EFV_IMPACT )
	{
		ParseMsg( ps, qtrue, "needs_hit is followed by impact, not by '%s'", ps->tok );
		SkipLine( ps );
		return;
	}
	*needsHit = 1;
	EndLine( ps );
}

/* flight arc <ms> */
static void ParseFlight( parser_t *ps, int *flight )
{
	double n;

	if ( NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) ) != EFV_ARC || !ParseNumber( Token( ps, qfalse ), &n ) || n < 100 || n > 5000 )
	{
		ParseMsg( ps, qtrue, "flight is followed by arc and a number from 100 to 5000" );
		SkipLine( ps );
		return;
	}
	*flight = (int)n;
	EndLine( ps );
}

/* also <slot> "<effect>" [delay] [target or self] [stop <ms> or with], for the visual that is read now */
static void ParseExtra( parser_t *ps )
{
	expForceExtra_t	e;
	double			n;

	memset( &e, 0, sizeof( e ) );
	e.visual = bgNumExpForceVisuals;
	e.slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );
	if ( e.slot < 0 )
	{
		ParseMsg( ps, qtrue, "also is followed by a place, '%s' is none", ps->tok );
		SkipLine( ps );
		return;
	}
	Token( ps, qfalse );
	if ( !ps->tok[0] || strlen( ps->tok ) >= sizeof( e.fx ) )
	{
		ParseMsg( ps, qtrue, "also %s needs the name of an effect of up to %d characters", bgExpForceSlotNames[e.slot], (int)sizeof( e.fx ) - 1 );
		SkipLine( ps );
		return;
	}
	Q_strncpyz( e.fx, ps->tok, sizeof( e.fx ) );
	Token( ps, qfalse );
	if ( ParseNumber( ps->tok, &n ) && n >= 0 && n <= 60000 )
	{
		e.delay = (int)n;
		Token( ps, qfalse );
	}
	if ( !Q_stricmp( ps->tok, "target" ) )
	{
		e.onTarget = 1;
		Token( ps, qfalse );
	}
	else if ( !Q_stricmp( ps->tok, "self" ) )
	{
		e.onSelf = 1;
		Token( ps, qfalse );
	}
	if ( !Q_stricmp( ps->tok, "stop" ) && ParseNumber( Token( ps, qfalse ), &n ) && n >= 100 && n <= 60000 )
	{
		e.stop = (int)n;
		Token( ps, qfalse );
	}
	else if ( !Q_stricmp( ps->tok, "with" ) && ( e.slot == EFV_CASTER || e.slot == EFV_RELEASE || e.slot == EFV_TARGET ) )
	{
		e.with = 1;
		Token( ps, qfalse );
	}
	if ( ps->tok[0] )
	{
		ParseMsg( ps, qtrue, "'%s' does not fit on this line: a delay, target or self, stop and a number from 100 to 60000, or with (caster, release and target only) may follow", ps->tok );
		SkipLine( ps );
		return;
	}
	if ( bgNumExpForceExtras >= MAX_EXPFORCE_EXTRAS )
	{
		ParseMsg( ps, qtrue, "more than %d further effects", MAX_EXPFORCE_EXTRAS );
		return;
	}
	bgExpForceExtras[bgNumExpForceExtras++] = e;
}

/* param <slot> <name> "<value>", for the visual that is read now */
static void ParseParam( parser_t *ps )
{
	expForceParam_t p;

	p.visual = bgNumExpForceVisuals;
	p.slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );
	if ( p.slot < 0 )
	{
		ParseMsg( ps, qtrue, "param is followed by a place, '%s' is none", ps->tok );
		SkipLine( ps );
		return;
	}
	Token( ps, qfalse );
	if ( !ps->tok[0] || strlen( ps->tok ) >= sizeof( p.name ) )
	{
		ParseMsg( ps, qtrue, "param %s needs a name of up to %d characters, and its value", bgExpForceSlotNames[p.slot], (int)sizeof( p.name ) - 1 );
		SkipLine( ps );
		return;
	}
	Q_strncpyz( p.name, ps->tok, sizeof( p.name ) );
	Token( ps, qfalse );
	if ( !ps->tok[0] || strlen( ps->tok ) >= sizeof( p.value ) )
	{
		ParseMsg( ps, qtrue, "%s needs a value of up to %d characters", p.name, (int)sizeof( p.value ) - 1 );
		SkipLine( ps );
		return;
	}
	Q_strncpyz( p.value, ps->tok, sizeof( p.value ) );
	EndLine( ps );
	if ( bgNumExpForceParams >= MAX_EXPFORCE_PARAMS )
	{
		ParseMsg( ps, qtrue, "more than %d values for effects", MAX_EXPFORCE_PARAMS );
		return;
	}
	bgExpForceParams[bgNumExpForceParams++] = p;
}

/* sound <caster|release|impact|target|arc|end> "<event>" [ms] [caster|target] [loop], for the visual that is read now */
static void ParseSound( parser_t *ps, int first )
{
	expForceSound_t	s;
	double			n;

	memset( &s, 0, sizeof( s ) );
	s.visual = bgNumExpForceVisuals;
	s.slot = NameIndex( bgExpForceSlotNames, Token( ps, qfalse ) );
	if ( s.slot != EFV_CASTER && s.slot != EFV_RELEASE && s.slot != EFV_IMPACT && s.slot != EFV_TARGET && s.slot != EFV_ARC && s.slot != EFV_END )
	{
		ParseMsg( ps, qtrue, "sound is followed by caster, release, impact, arc, target or end, not by '%s'", ps->tok );
		SkipLine( ps );
		return;
	}
	s.onTarget = s.slot == EFV_IMPACT || s.slot == EFV_TARGET || s.slot == EFV_END;
	Token( ps, qfalse );
	if ( Q_stricmpn( ps->tok, "Play_", 5 ) || strlen( ps->tok ) >= sizeof( s.event ) || strpbrk( ps->tok, ", " ) )
	{
		ParseMsg( ps, qtrue, "sound %s needs one event that begins with Play_, of up to %d characters", bgExpForceSlotNames[s.slot], (int)sizeof( s.event ) - 1 );
		SkipLine( ps );
		return;
	}
	Q_strncpyz( s.event, ps->tok, sizeof( s.event ) );
	Token( ps, qfalse );
	if ( ParseNumber( ps->tok, &n ) )
	{
		if ( n < 0 || n > 60000 )
		{
			ParseMsg( ps, qtrue, "the delay '%s' is no number from 0 to 60000", ps->tok );
			SkipLine( ps );
			return;
		}
		s.delay = (int)n;
		Token( ps, qfalse );
	}
	if ( !Q_stricmp( ps->tok, "caster" ) || !Q_stricmp( ps->tok, "target" ) )
	{
		s.onTarget = !Q_stricmp( ps->tok, "target" );
		Token( ps, qfalse );
	}
	if ( !Q_stricmp( ps->tok, "loop" ) )
	{
		s.loop = 1;
		Token( ps, qfalse );
	}
	if ( ps->tok[0] || ( s.loop && s.slot == EFV_END ) )
	{
		ParseMsg( ps, qtrue, "'%s' is too much on this line", ps->tok[0] ? ps->tok : "loop" );
		SkipLine( ps );
		return;
	}
	if ( bgNumExpForceSounds >= MAX_EXPFORCE_SOUNDS || bgNumExpForceSounds - first >= EXPFORCE_SOUNDS )
	{
		ParseMsg( ps, qtrue, "more than %d sounds, or %d in one visual", MAX_EXPFORCE_SOUNDS, EXPFORCE_SOUNDS );
		return;
	}
	bgExpForceSounds[bgNumExpForceSounds++] = s;
}

/* <slot> "effect" [delay], fallback <slot> "effect", param <slot> <name> "<value>", again and stop <slot> <ms>, beam <name>, moves self|host|both,
   hand none|left|right|both, needs_hit impact, from, once, flies, flight, also, shake and ParseSound */
static void ParseVisual( parser_t *ps, const char *name )
{
	static expForceVisual_t	v;
	const int				line = ps->tokLine, errors = ps->errors, firstParam = bgNumExpForceParams, firstSound = bgNumExpForceSounds,
							firstExtra = bgNumExpForceExtras;

	memset( &v, 0, sizeof( v ) );
	Q_strncpyz( v.name, name, sizeof( v.name ) );
	Q_strncpyz( v.file, ps->file, sizeof( v.file ) );
	v.line = line;
	if ( BG_ExpForce_Visual( name ) )
	{
		ParseMsg( ps, qtrue, "a second visual %s", name );
	}
	while ( 1 )
	{
		char		key[256];
		const char	*tok;
		int			slot;
		qboolean	fallback;

		Q_strncpyz( key, Token( ps, qtrue ), sizeof( key ) );
		if ( ps->eof )
		{
			ParseMsg( ps, qtrue, "the file ends inside the visual %s of line %d", name, line );
			break;
		}
		if ( key[0] == '}' )
		{
			break;
		}
		if ( !Q_stricmp( key, "beam" ) || !Q_stricmp( key, "moves" ) || !Q_stricmp( key, "hand" ) )
		{
			const qboolean	beam = !Q_stricmp( key, "beam" ) ? qtrue : qfalse, hand = !Q_stricmp( key, "hand" ) ? qtrue : qfalse;
			static const char *const moveNames[] = { "self", "host", "both", NULL };
			const int		i = NameIndex( beam ? beamNames : hand ? bgExpForceHandNames : moveNames, Token( ps, qfalse ) );
			if ( i < 0 )
			{
				ParseMsg( ps, qtrue, "%s cannot be '%s'", key, ps->tok );
				SkipLine( ps );
				continue;
			}
			*( beam ? &v.beam : hand ? &v.hand : &v.hostMoves ) = i;
			EndLine( ps );
			continue;
		}
		if ( !Q_stricmp( key, "again" ) || !Q_stricmp( key, "stop" ) )
		{
			const qboolean again = !Q_stricmp( key, "again" ) ? qtrue : qfalse;
			ParseSlotTime( ps, key, again, again ? v.again : v.stop );
			continue;
		}
		if ( !Q_stricmp( key, "param" ) )
		{
			ParseParam( ps );
			continue;
		}
		if ( !Q_stricmp( key, "needs_hit" ) )
		{
			ParseNeedsHit( ps, &v.needsHit );
			continue;
		}
		if ( !Q_stricmp( key, "sound" ) )
		{
			ParseSound( ps, firstSound );
			continue;
		}
		if ( !Q_stricmp( key, "from" ) )
		{
			ParseFrom( ps, &v );
			continue;
		}
		if ( !Q_stricmp( key, "once" ) )
		{
			ParseOnce( ps, v.once );
			continue;
		}
		if ( !Q_stricmp( key, "flight" ) )
		{
			ParseFlight( ps, &v.flight );
			continue;
		}
		if ( !Q_stricmp( key, "also" ) )
		{
			ParseExtra( ps );
			continue;
		}
		if ( !Q_stricmp( key, "tilt" ) )
		{
			ParseTilt( ps, &v.tilt );
			continue;
		}
		if ( !Q_stricmp( key, "weapon_away" ) )
		{
			ParseAway( ps, &v );
			continue;
		}
		if ( !Q_stricmp( key, "flies" ) )
		{
			ParseFlies( ps, &v.flies );
			continue;
		}
		if ( !Q_stricmp( key, "shake" ) )
		{
			ParseShake( ps, v.shake );
			continue;
		}
		fallback = !Q_stricmp( key, "fallback" ) ? qtrue : qfalse;
		slot = NameIndex( bgExpForceSlotNames, fallback ? Token( ps, qfalse ) : key );
		if ( slot < 0 )
		{
			ParseMsg( ps, qtrue, fallback ? "fallback is followed by a place, '%s' is none" : "unknown key '%s'", fallback ? ps->tok : key );
			SkipLine( ps );
			continue;
		}
		tok = Token( ps, qfalse );
		if ( !tok[0] || strlen( tok ) >= ( fallback ? sizeof( v.fallback[0] ) : sizeof( v.fx[0] ) ) )
		{
			ParseMsg( ps, qtrue, tok[0] ? "the name of the effect is too long" : "the name of the effect is missing" );
			SkipLine( ps );
			continue;
		}
		if ( fallback )
		{
			Q_strncpyz( v.fallback[slot], tok, sizeof( v.fallback[slot] ) );
		}
		else
		{
			Q_strncpyz( v.fx[slot], tok, sizeof( v.fx[slot] ) );
			tok = Token( ps, qfalse );
			if ( tok[0] )
			{
				double n;
				if ( !ParseNumber( tok, &n ) || n < 0 || n > 60000 )
				{
					ParseMsg( ps, qtrue, "the delay '%s' is no number from 0 to 60000", tok );
					SkipLine( ps );
					continue;
				}
				v.delay[slot] = (int)n;
			}
		}
		EndLine( ps );
	}
	if ( ps->errors == errors && bgNumExpForceVisuals >= MAX_EXPFORCE_VISUALS )
	{
		ParseMsg( ps, qtrue, "more than %d visuals", MAX_EXPFORCE_VISUALS );
	}
	if ( ps->errors != errors )
	{
		bgNumExpForceParams = firstParam;
		bgNumExpForceSounds = firstSound;
		bgNumExpForceExtras = firstExtra;
		Com_Printf( S_COLOR_YELLOW "%s:%d: visual %s is left out\n", ps->file, line, name );
		return;
	}
	bgExpForceVisuals[bgNumExpForceVisuals++] = v;
}

/* allow, deny, grant "ids"; set <ability> <key> <value> [mark] (a profile's own values count in mode 2 only) */
static void ParseProfile( parser_t *ps, const char *name )
{
	static expForceProfile_t	pr;
	const int					firstSet = numSets, line = ps->tokLine, errors = ps->errors;

	memset( &pr, 0, sizeof( pr ) );
	Q_strncpyz( pr.name, name, sizeof( pr.name ) );
	Q_strncpyz( pr.file, ps->file, sizeof( pr.file ) );
	pr.line = line;
	if ( BG_ExpForce_Profile( name ) )
	{
		ParseMsg( ps, qtrue, "a second profile %s", name );
	}
	while ( 1 )
	{
		char	key[256], ability[256], field[256];
		char	*list = NULL;
		int		size = 0;

		Q_strncpyz( key, Token( ps, qtrue ), sizeof( key ) );
		if ( ps->eof )
		{
			ParseMsg( ps, qtrue, "the file ends inside the profile %s of line %d", name, line );
			break;
		}
		if ( key[0] == '}' )
		{
			break;
		}
		if ( !Q_stricmp( key, "allow" ) )		{ list = pr.allow;	size = sizeof( pr.allow ); }
		else if ( !Q_stricmp( key, "deny" ) )	{ list = pr.deny;	size = sizeof( pr.deny ); }
		else if ( !Q_stricmp( key, "grant" ) )	{ list = pr.grant;	size = sizeof( pr.grant ); }
		if ( list )
		{	// (several lines add up)
			const char *tok = Token( ps, qfalse );
			if ( !tok[0] || (int)( strlen( list ) + strlen( tok ) + 2 ) > size )
			{
				ParseMsg( ps, qtrue, tok[0] ? "the list %s is too long" : "%s has no value", key );
				SkipLine( ps );
				continue;
			}
			if ( list[0] )
			{
				Q_strcat( list, size, " " );
			}
			Q_strcat( list, size, tok );
			EndLine( ps );
			continue;
		}
		if ( Q_stricmp( key, "set" ) )
		{
			ParseMsg( ps, qtrue, "unknown key '%s'", key );
			SkipLine( ps );
			continue;
		}
		Q_strncpyz( ability, Token( ps, qfalse ), sizeof( ability ) );
		Q_strncpyz( field, Token( ps, qfalse ), sizeof( field ) );
		Token( ps, qfalse );
		if ( !BG_ExpForce_GoodId( ability ) || !field[0] || !ps->tok[0] )
		{
			ParseMsg( ps, qtrue, "set needs an ability, a key and a value" );
			SkipLine( ps );
			continue;
		}
		AddSet( ps, ability, field, ps->tok, -1, bgNumExpForceProfiles );
		if ( !IsMark( Token( ps, qfalse ) ) && ps->tok[0] )
		{
			ParseMsg( ps, qtrue, "'%s' is too much on this line", ps->tok );
		}
		SkipLine( ps );
	}
	if ( ps->errors == errors && bgNumExpForceProfiles >= MAX_EXPFORCE_PROFILES )
	{
		ParseMsg( ps, qtrue, "more than %d profiles", MAX_EXPFORCE_PROFILES );
	}
	if ( ps->errors != errors )
	{
		numSets = firstSet;
		Com_Printf( S_COLOR_YELLOW "%s:%d: profile %s is left out\n", ps->file, line, name );
		return;
	}
	bgExpForceProfiles[bgNumExpForceProfiles++] = pr;
}

/* <power of the game> "visual" */
static void ParseCosmetic( parser_t *ps, const char *name )
{
	expForceCosmeticSet_t	c;
	const int				line = ps->tokLine, errors = ps->errors;

	memset( &c, 0, sizeof( c ) );
	Q_strncpyz( c.name, name, sizeof( c.name ) );
	Q_strncpyz( c.file, ps->file, sizeof( c.file ) );
	c.line = line;
	while ( 1 )
	{
		char	key[256];
		int		power;

		Q_strncpyz( key, Token( ps, qtrue ), sizeof( key ) );
		if ( ps->eof )
		{
			ParseMsg( ps, qtrue, "the file ends inside the cosmetic %s of line %d", name, line );
			break;
		}
		if ( key[0] == '}' )
		{
			break;
		}
		power = NameIndex( cosmeticNames, key );
		if ( power < 0 || !BG_ExpForce_GoodId( Token( ps, qfalse ) ) )
		{
			ParseMsg( ps, qtrue, power < 0 ? "%s cannot have other visuals" : "the visual of %s is missing", key );
			SkipLine( ps );
			continue;
		}
		Q_strncpyz( c.visual[power], ps->tok, sizeof( c.visual[power] ) );
		EndLine( ps );
	}
	if ( ps->errors == errors && numCosmetics >= (int)ARRAY_LEN( cosmetics ) )
	{
		ParseMsg( ps, qtrue, "more than %d cosmetics", (int)ARRAY_LEN( cosmetics ) );
	}
	if ( ps->errors == errors )
	{
		cosmetics[numCosmetics++] = c;
	}
}

void BG_ExpForce_Clear( void )
{
	bgNumExpForce = bgNumExpForceVisuals = bgNumExpForceProfiles = bgNumExpForceParams = bgNumExpForceSounds = bgNumExpForceExtras = 0;
	numSets = numCosmetics = numNet = 0;
	bgExpForceErrors = bgExpForceWarnings = 0;
}

int BG_ExpForce_ParseText( const char *text, const char *file )
{
	static const struct {
		const char	*name;
		void		( *parse )( parser_t *ps, const char *name );
	} blocks[] = {
		{ "ability", ParseAbility },
		{ "visual", ParseVisual },
		{ "profile", ParseProfile },
		{ "cosmetic", ParseCosmetic },
	};
	parser_t	ps, before;
	char		type[256], name[256];
	int			i;

	memset( &ps, 0, sizeof( ps ) );
	ps.file = file;
	ps.p = text;
	ps.line = ps.tokLine = 1;
	if ( !Q_strncmp( text, "\xEF\xBB\xBF", 3 ) )
	{
		ps.p += 3;
	}
	while ( 1 )
	{
		Q_strncpyz( type, Token( &ps, qtrue ), sizeof( type ) );
		if ( ps.eof )
		{
			break;
		}
		for ( i = 0; i < (int)ARRAY_LEN( blocks ); i++ )
		{
			if ( !Q_stricmp( blocks[i].name, type ) )
			{
				break;
			}
		}
		if ( i == (int)ARRAY_LEN( blocks ) )
		{
			ParseMsg( &ps, qtrue, "ability, visual, profile or cosmetic expected, not '%s'", type );
			if ( type[0] == '{' )
			{
				SkipBlock( &ps );
			}
			else if ( type[0] != '}' )
			{
				SkipHead( &ps );
			}
			continue;
		}
		Q_strncpyz( name, Token( &ps, qfalse ), sizeof( name ) );
		if ( !BG_ExpForce_GoodId( name ) )
		{
			ParseMsg( &ps, qtrue, "'%s' is no id for this %s (a to z, 0 to 9 and _, up to %d characters)", name, type, EXPFORCE_ID - 1 );
			SkipHead( &ps );
			continue;
		}
		before = ps;
		if ( Token( &ps, qtrue )[0] != '{' || ps.quoted )
		{
			ps = before;
			ParseMsg( &ps, qtrue, "'{' expected after %s %s", type, name );
			SkipHead( &ps );
			continue;
		}
		ps.tokLine = before.tokLine;
		blocks[i].parse( &ps, name );
	}
	return ps.errors;
}

/*
	the registry
*/
int BG_ExpForce_Find( const char *id )
{
	int i;

	for ( i = 0; i < bgNumExpForce; i++ )
	{
		if ( !Q_stricmp( bgExpForce[i].id, id ) )
		{
			return i;
		}
	}
	return -1;
}

const expForceVisual_t *BG_ExpForce_Visual( const char *name )
{
	int i;

	for ( i = 0; i < bgNumExpForceVisuals; i++ )
	{
		if ( !Q_stricmp( bgExpForceVisuals[i].name, name ) )
		{
			return &bgExpForceVisuals[i];
		}
	}
	return NULL;
}

const expForceProfile_t *BG_ExpForce_Profile( const char *name )
{
	int i;

	for ( i = 0; i < bgNumExpForceProfiles; i++ )
	{
		if ( !Q_stricmp( bgExpForceProfiles[i].name, name ) )
		{
			return &bgExpForceProfiles[i];
		}
	}
	return NULL;
}

const char *BG_ExpForce_Cosmetic( const char *set, int power )
{
	int i;

	for ( i = 0; i < numCosmetics && power >= 0 && power < EFC_NUM; i++ )
	{
		if ( !Q_stricmp( cosmetics[i].name, set ) )
		{
			return cosmetics[i].visual[power];
		}
	}
	return "";
}

qboolean BG_ExpForce_InList( const char *list, const char *id )
{
	char word[EXPFORCE_ID + 1];

	while ( *NextWord( &list, word, sizeof( word ) ) )
	{
		const int len = (int)strlen( word );
		if ( word[len - 1] == '*' ? !Q_stricmpn( word, id, len - 1 ) : !Q_stricmp( word, id ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/* the values of a mode, then those of a profile (in mode 2 only), into a definition. The last of them, NULL = there is none */
static const expForceSet_t *ApplySets( expForceDef_t *d, int mode, int profile )
{
	const expForceSet_t	*last = NULL;
	int					pass, i;

	for ( pass = 0; pass < 2; pass++ )
	{
		for ( i = 0; i < numSets; i++ )
		{
			const expForceSet_t *s = &sets[i];

			if ( ( pass ? mode == 2 && profile >= 0 && s->profile == profile : s->profile < 0 && s->mode == mode ) && !Q_stricmp( s->ability, d->id ) )
			{
				SetField( d, FindField( s->key ), s->value );
				last = s;
			}
		}
	}
	ReadHits( d );
	return last;
}

static void CheckNames( parser_t *ps, const char *key, const char *list )
{
	char word[EXPFORCE_ID + 1];

	while ( *NextWord( &list, word, sizeof( word ) ) )
	{
		int i;

		for ( i = 0; i < bgNumExpForce && !BG_ExpForce_InList( word, bgExpForce[i].id ); i++ );
		if ( i == bgNumExpForce )
		{	// (a "name*" may stand there for files that not every server has)
			ParseMsg( ps, word[strlen( word ) - 1] == '*' ? qfalse : qtrue, "%s: there is no power %s", key, word );
		}
	}
}

/* what only shows when all files are read: names of what is not there, and values of a mode or a profile that do not fit the rest.
   For all modes and profiles, whichever this server uses */
static void CheckRegistry( void )
{
	static expForceDef_t	d;
	parser_t				ps;
	int						i, k, mode;

	memset( &ps, 0, sizeof( ps ) );
	for ( i = 0; i < numSets; i++ )
	{
		ps.file = sets[i].file;
		ps.tokLine = sets[i].line;
		if ( BG_ExpForce_Find( sets[i].ability ) < 0 )
		{
			ParseMsg( &ps, qtrue, "%s: unknown ability", sets[i].ability );
		}
	}
	for ( i = 0; i < bgNumExpForceProfiles; i++ )
	{
		ps.file = bgExpForceProfiles[i].file;
		ps.tokLine = bgExpForceProfiles[i].line;
		CheckNames( &ps, va( "profile %s, allow", bgExpForceProfiles[i].name ), bgExpForceProfiles[i].allow );
		CheckNames( &ps, va( "profile %s, deny", bgExpForceProfiles[i].name ), bgExpForceProfiles[i].deny );
		CheckNames( &ps, va( "profile %s, grant", bgExpForceProfiles[i].name ), bgExpForceProfiles[i].grant );
	}
	for ( i = 0; i < numCosmetics; i++ )
	{
		ps.file = cosmetics[i].file;
		ps.tokLine = cosmetics[i].line;
		for ( k = 0; k < EFC_NUM; k++ )
		{
			if ( cosmetics[i].visual[k][0] && !BG_ExpForce_Visual( cosmetics[i].visual[k] ) )
			{
				ParseMsg( &ps, qfalse, "cosmetic %s: there is no visual %s", cosmetics[i].name, cosmetics[i].visual[k] );
			}
		}
	}
	for ( i = 0; i < bgNumExpForce; i++ )
	{
		const expForceDef_t *base = &bgExpForce[i];

		ps.file = base->file;
		ps.tokLine = base->line;
		if ( base->visual[0] && !BG_ExpForce_Visual( base->visual ) )
		{
			ParseMsg( &ps, qfalse, "%s: there is no visual %s", base->id, base->visual );
		}
		CheckNames( &ps, va( "%s, resets", base->id ), base->resets );
		CheckNames( &ps, va( "%s, combo", base->id ), base->combo );
		for ( mode = 1; mode <= 2; mode++ )
		{
			for ( k = -1; k < ( mode == 2 ? bgNumExpForceProfiles : 0 ); k++ )
			{
				const expForceSet_t *s;

				d = *base;
				s = ApplySets( &d, mode, k );
				if ( !s || ( k >= 0 && s->profile != k ) )
				{	// nothing of its own
					continue;
				}
				ps.file = s->file;
				ps.tokLine = s->line;
				CheckAbility( &ps, &d );
				if ( d.visual[0] && strcmp( d.visual, base->visual ) && !BG_ExpForce_Visual( d.visual ) )
				{
					ParseMsg( &ps, qfalse, "%s: there is no visual %s", d.id, d.visual );
				}
				if ( strcmp( d.resets, base->resets ) )
				{
					CheckNames( &ps, va( "%s, resets", d.id ), d.resets );
				}
			}
		}
	}
}

qboolean BG_ExpForce_Activate( int mode, const char *profile )
{
	const expForceProfile_t	*pr = BG_ExpForce_Profile( profile );
	parser_t				ps;
	int						i;

	CheckRegistry();
	for ( i = 0; i < bgNumExpForce; i++ )
	{
		ApplySets( &bgExpForce[i], mode, pr ? (int)( pr - bgExpForceProfiles ) : -1 );
		memset( &ps, 0, sizeof( ps ) );
		ps.quiet = qtrue;
		CheckAbility( &ps, &bgExpForce[i] );
		bgExpForce[i].bad = ps.errors;		// (a changed value that does not fit the rest: nobody gets it)
	}
	return pr ? qtrue : qfalse;
}

static void HashText( unsigned int *hash, const char *text )
{
	for ( ; *text; text++ )
	{
		*hash = ( *hash ^ (byte)*text ) * 16777619u;
	}
	*hash = ( *hash ^ 0xffu ) * 16777619u;
}

unsigned int BG_ExpForce_Hash( void )
{
	unsigned int	hash = 2166136261u;
	int				n, i;

	for ( n = 1; n <= numNet; n++ )
	{
		const expForceDef_t *d = BG_ExpForce_Net( n );

		HashText( &hash, netNames[n] );
		for ( i = 0; d && i < NUM_FIELDS; i++ )
		{
			if ( fields[i].type == FT_FLOAT )
			{
				HashText( &hash, va( "%g", *(const float *)( (const byte *)d + fields[i].ofs ) ) );
			}
			else if ( fields[i].type != FT_STRING )
			{
				HashText( &hash, va( "%d", *(const int *)( (const byte *)d + fields[i].ofs ) ) );
			}
			else if ( fields[i].flags & FF_COUNTS )
			{
				HashText( &hash, (const char *)d + fields[i].ofs );
			}
		}
	}
	return hash;
}

/* a definition line by line, as a file would have it */
const char *BG_ExpForce_Describe( const expForceDef_t *def, int line )
{
	static char	out[320];
	int			i;

	if ( line == 0 )
	{
		Com_sprintf( out, sizeof( out ), "ability %s (%s:%d) - source %s %s; values: %d source, %d calculated, %d ours", def->id, def->file,
			def->line, def->source[0] ? def->source : "none", def->sourceId, def->marks[0], def->marks[1], def->marks[2] );
		return out;
	}
	for ( i = 0; i < NUM_FIELDS; i++ )
	{
		const byte	*at = (const byte *)def + fields[i].ofs;
		int			k, n;

		if ( fields[i].type == FT_STRING ? !*(const char *)at : fields[i].type == FT_FLOAT ? !*(const float *)at
			: ( !*(const int *)at && fields[i].type != FT_NAME ) || ( fields[i].type == FT_NAME && *(const int *)at < 0 ) )
		{
			continue;
		}
		if ( --line )
		{
			continue;
		}
		n = *(const int *)at;
		switch ( fields[i].type )
		{
		case FT_STRING:
			Com_sprintf( out, sizeof( out ), "  %-14s \"%s\"", fields[i].key, (const char *)at );
			break;
		case FT_FLOAT:
			Com_sprintf( out, sizeof( out ), "  %-14s %g", fields[i].key, *(const float *)at );
			break;
		case FT_INT:
			Com_sprintf( out, sizeof( out ), "  %-14s %d", fields[i].key, n );
			break;
		case FT_NAME:
			Com_sprintf( out, sizeof( out ), "  %-14s %s", fields[i].key, fields[i].names[n] );
			break;
		case FT_BITS:
			Com_sprintf( out, sizeof( out ), "  %-14s", fields[i].key );
			for ( k = 0; fields[i].names[k]; k++ )
			{
				if ( n & ( 1 << k ) )
				{
					Q_strcat( out, sizeof( out ), " " );
					Q_strcat( out, sizeof( out ), fields[i].names[k] );
				}
			}
			break;
		}
		return out;
	}
	return "";
}

/* The release may begin while the wind-up still runs, so that its strike falls on the end of that. A channel has its release after it */
int BG_ExpForce_PoseAt( const expForceDef_t *def, int age, int left )
{
	if ( left >= 0 && left <= def->animReleaseMs && def->animReleaseMs && def->kind != EFK_CHANNEL && def->anims[2] >= 0 )
	{
		return 2;
	}
	return def->anims[1] >= 0 && age >= def->animCastMs ? 1 : 0;
}

/*
	the server's numbers
*/
/* powers of one "group" have one cooldown, under the lowest of their numbers */
static void MakeKeys( void )
{
	int n, k;

	for ( n = 1; n <= numNet; n++ )
	{
		const expForceDef_t *d = BG_ExpForce_Net( n ), *first;

		netKey[n] = n;
		for ( k = 1; d && d->group[0] && k < n; k++ )
		{
			first = BG_ExpForce_Net( k );
			if ( first && !Q_stricmp( first->group, d->group ) )
			{
				netKey[n] = k;
				break;
			}
		}
	}
}

// Most ids begin like this. In the config strings one character stands for it, or the names of all powers would not fit
#define MAX_SHARED		25

/* a name as it is sent: a capital says how many characters it has in common with the one before it, 'C' = 2. The first of a string is whole.
   All that a map sends at its start has to fit into 16000 characters, so these are kept short */
static const char *ShortName( const char *before, const char *id, char *out, int size )
{
	int n = 0;

	while ( n < MAX_SHARED && id[n] && id[n] == before[n] )
	{
		n++;
	}
	if ( n < 2 )
	{
		return id;
	}
	Com_sprintf( out, size, "%c%s", 'A' + n, id + n );
	return out;
}

void BG_ExpForce_MakeList( const expForceProfile_t *profile )
{
	char		brief[EXPFORCE_ID];
	const char	*before = "";
	int			i, n, part = 0, len = 0;

	numNet = 0;
	for ( i = 0; i < bgNumExpForce; i++ )
	{
		const expForceDef_t	*d = &bgExpForce[i];

		if ( !profile || d->bad || !BG_ExpForce_InList( profile->allow, d->id ) || BG_ExpForce_InList( profile->deny, d->id ) )
		{
			continue;
		}
		n = (int)strlen( ShortName( before, d->id, brief, sizeof( brief ) ) ) + 1;
		if ( len + n >= EXPFORCE_NAMES )
		{
			len = 0;
			n = (int)strlen( d->id ) + 1;
			if ( ++part == 3 )
			{
				Com_Printf( S_COLOR_YELLOW "the names of the abilities fill their config strings: %s and those after it are left out\n", d->id );
				break;
			}
		}
		len += n;
		before = d->id;
		numNet++;
		netIndex[numNet] = i;
		Q_strncpyz( netNames[numNet], d->id, sizeof( netNames[numNet] ) );
	}
	MakeKeys();
}

/* (cut where BG_ExpForce_MakeList counted) */
void BG_ExpForce_ListString( int part, char *out, int size )
{
	int			n, at = 0, len = 0;
	char		brief[EXPFORCE_ID];
	const char	*before = "";

	out[0] = 0;
	for ( n = 1; n <= numNet; n++ )
	{
		const char	*name = ShortName( before, netNames[n], brief, sizeof( brief ) );
		int			l = (int)strlen( name ) + 1;

		if ( len + l >= EXPFORCE_NAMES )
		{
			len = 0;
			at++;
			name = netNames[n];
			l = (int)strlen( name ) + 1;
		}
		len += l;
		before = netNames[n];
		if ( at == part )
		{
			if ( out[0] )
			{
				Q_strcat( out, size, " " );
			}
			Q_strcat( out, size, name );
		}
	}
}

int BG_ExpForce_ReadList( const char *part0, const char *part1, const char *part2 )
{
	const char	*parts[3];
	int			i, unknown = 0;
	char		word[EXPFORCE_ID], before[EXPFORCE_ID], whole[2 * EXPFORCE_ID];

	parts[0] = part0;
	parts[1] = part1;
	parts[2] = part2;
	numNet = 0;
	for ( i = 0; i < 3; i++ )
	{
		before[0] = 0;
		while ( numNet < MAX_EXPFORCE && *NextWord( &parts[i], word, sizeof( word ) ) )
		{
			numNet++;
			if ( word[0] > 'A' && word[0] <= 'A' + MAX_SHARED && word[0] - 'A' <= (int)strlen( before ) )
			{
				Com_sprintf( whole, sizeof( whole ), "%.*s%s", word[0] - 'A', before, word + 1 );
				Q_strncpyz( word, whole, sizeof( word ) );
			}
			Q_strncpyz( before, word, sizeof( before ) );
			if ( !BG_ExpForce_GoodId( word ) )
			{	// the client's commands are made with these names. Its number stays taken, but nobody can choose it
				word[0] = 0;
			}
			netIndex[numNet] = word[0] ? BG_ExpForce_Find( word ) : -1;
			Q_strncpyz( netNames[numNet], word, sizeof( netNames[numNet] ) );
			if ( netIndex[numNet] < 0 )
			{
				unknown++;
			}
		}
	}
	MakeKeys();
	return unknown;
}

int BG_ExpForce_Count( void )
{
	return numNet;
}

expForceDef_t *BG_ExpForce_Net( int net )
{
	return ( net < 1 || net > numNet || netIndex[net] < 0 || netIndex[net] >= bgNumExpForce ) ? NULL : &bgExpForce[netIndex[net]];
}

const char *BG_ExpForce_NetName( int net )
{
	return ( net < 1 || net > numNet ) ? "" : netNames[net];
}

int BG_ExpForce_NetByName( const char *id )
{
	int n;

	for ( n = 1; n <= numNet && id[0]; n++ )
	{
		if ( !Q_stricmp( netNames[n], id ) )
		{
			return n;
		}
	}
	return 0;
}

/*
	ticks, cooldowns and costs
*/
qboolean BG_ExpForce_Helps( const expForceDef_t *def )
{
	return ( def->target == EFT_SELF || def->target == EFT_ALLY || ( def->target == EFT_GROUND
		&& ( def->heal || def->healTick || def->healOver || def->shield || def->resist || def->empower ) ) ) ? qtrue : qfalse;
}

int BG_ExpForce_NumTicks( const expForceDef_t *def )
{
	if ( def->areaMs > 0 && def->tickMs > 0 )
	{	// the first one with its beginning, none with its end
		return ( def->areaMs + def->tickMs - 1 ) / def->tickMs;
	}
	if ( def->kind != EFK_CHANNEL || def->tickMs <= 0 || def->channelMs < def->firstTickMs )
	{
		return 0;
	}
	return 1 + ( def->channelMs - def->firstTickMs ) / def->tickMs;
}

void BG_ExpForce_StartClock( expForceClock_t *clock, const expForceDef_t *def, int now )
{
	clock->now = now;
	clock->next = now + def->firstTickMs;
	clock->left = BG_ExpForce_NumTicks( def );
	clock->tickMs = def->tickMs;
}

/* A frame may be longer than a tick, then two are due. After a stall the ticks it swallowed are lost: they never come in one burst */
int BG_ExpForce_RunClock( expForceClock_t *clock, int now )
{
	int ticks = 0;

	if ( now < clock->now )
	{	// the time was set back
		clock->next -= clock->now - now;
	}
	clock->now = now;
	while ( clock->left > 0 && clock->next <= now && ticks < 2 && ( !ticks || now - clock->next < clock->tickMs ) )
	{
		ticks++;
		clock->left--;
		clock->next += clock->tickMs;
	}
	if ( clock->left > 0 && clock->next <= now )
	{
		const int lost = ( now - clock->next ) / clock->tickMs + 1;
		clock->next += lost * clock->tickMs;
		clock->left = lost < clock->left ? clock->left - lost : 0;
	}
	return ticks;
}

static int TimeLeft( int start, int ms, int now )
{
	const int gone = now - start;
	return ( gone < 0 || gone >= ms ) ? 0 : ms - gone;		// (gone < 0: the level's time started again)
}

static int LockLeft( const expForceCooldowns_t *cd, int item, int now )
{
	return item < 0 ? 0 : TimeLeft( cd->item[item].lockStart, cd->item[item].lockMs, now );
}

int BG_ExpForce_CooldownKey( int net )
{
	return net < 1 || net > numNet ? net : netKey[net];
}

static int ChargesOf( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	return d && d->charges > 1 ? d->charges : 1;
}

/* its place among the cooldowns, -1 = it has none */
static int CooldownItem( const expForceCooldowns_t *cd, int net )
{
	const int	key = BG_ExpForce_CooldownKey( net );
	int			i;

	for ( i = 0; i < EXPFORCE_COOLDOWNS; i++ )
	{
		if ( cd->item[i].net == key )
		{
			return i;
		}
	}
	return -1;
}

/* the same, and without one the place that is free first */
static int TakeItem( expForceCooldowns_t *cd, int net, int now )
{
	int i, best = CooldownItem( cd, net ), bestLeft = 0x7fffffff;

	if ( best >= 0 )
	{
		return best;
	}
	for ( i = 0; i < EXPFORCE_COOLDOWNS; i++ )
	{
		const int left = Q_max( TimeLeft( cd->item[i].start, cd->item[i].ms, now ), LockLeft( cd, i, now ) );
		if ( left < bestLeft )
		{
			best = i;
			bestLeft = left;
		}
	}
	memset( &cd->item[best], 0, sizeof( cd->item[best] ) );
	cd->item[best].net = BG_ExpForce_CooldownKey( net );
	return best;
}

void BG_ExpForce_SetCooldown( expForceCooldowns_t *cd, int net, int now, int ms )
{
	const int	i = TakeItem( cd, net, now );
	const int	left = ChargesOf( net ) > 1 ? TimeLeft( cd->item[i].start, cd->item[i].ms, now ) : 0;		// (one use comes back after the other)

	cd->item[i].start = now;
	cd->item[i].each = Q_max( 0, ms );
	cd->item[i].ms = cd->item[i].each + left;
}

void BG_ExpForce_LockCooldown( expForceCooldowns_t *cd, int net, int now, int ms )
{
	const int i = TakeItem( cd, net, now );

	cd->item[i].lockMs = Q_max( ms, LockLeft( cd, i, now ) );
	cd->item[i].lockStart = now;
}

void BG_ExpForce_Resets( expForceCooldowns_t *cd, int net, int now )
{
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	int					n, i;

	for ( n = 1; d && d->resets[0] && n <= numNet; n++ )
	{
		if ( BG_ExpForce_InList( d->resets, netNames[n] ) && ( i = CooldownItem( cd, n ) ) >= 0 )
		{	// of one with charges only one use
			const int each = ChargesOf( n ) > 1 ? cd->item[i].each : 0;
			cd->item[i].ms = each ? Q_max( 0, TimeLeft( cd->item[i].start, cd->item[i].ms, now ) - each ) : 0;
			cd->item[i].start = now;
			cd->item[i].lockMs = 0;
		}
	}
}

int BG_ExpForce_Charges( const expForceCooldowns_t *cd, int net, int now )
{
	const int	i = CooldownItem( cd, net ), all = ChargesOf( net ), left = i < 0 ? 0 : TimeLeft( cd->item[i].start, cd->item[i].ms, now );

	return LockLeft( cd, i, now ) ? 0 : !left ? all : cd->item[i].each <= 0 ? 0 : Q_max( 0, all - ( left + cd->item[i].each - 1 ) / cd->item[i].each );
}

void BG_ExpForce_SetGlobal( expForceCooldowns_t *cd, int now, int ms )
{
	cd->globalStart = now;
	cd->globalMs = ms > 0 ? ms : 0;
}

int BG_ExpForce_CooldownLeft( const expForceCooldowns_t *cd, int net, int now )
{
	const int	i = CooldownItem( cd, net ), global = TimeLeft( cd->globalStart, cd->globalMs, now );
	const int	own = i < 0 ? 0 : TimeLeft( cd->item[i].start, cd->item[i].ms, now ) - ( ChargesOf( net ) - 1 ) * cd->item[i].each;

	return Q_max( Q_max( own, LockLeft( cd, i, now ) ), global );
}

int BG_ExpForce_Scale( int value, float scale )
{
	double v;

	if ( value <= 0 || !( scale > 0.0f ) )
	{
		return 0;
	}
	v = floor( (double)value * scale + 0.5 );
	return v < 1.0 ? 1 : v > 3600000.0 ? 3600000 : (int)v;
}

int BG_ExpForce_StartCost( const expForceDef_t *def, float scale )
{
	return BG_ExpForce_Scale( def->costStart, scale ) + ( def->firstTickMs ? 0 : BG_ExpForce_Scale( def->costTick, scale ) );
}

/* def NULL: this client has no file for it, then its name alone counts */
void BG_ExpForce_Square( const expForceDef_t *def, const char *name, vec4_t back, vec4_t rim, char two[3] )
{
	static const float	colors[EFW_NUM][3] = { { .55f, .15f, .15f }, { .50f, .32f, .10f }, { .15f, .32f, .60f }, { .12f, .48f, .42f },
							{ .20f, .48f, .20f }, { .42f, .20f, .58f } };
	const char			*p = def ? def->name : name, *second;

	VectorCopy( colors[def ? def->wheel : EFW_SPECIAL], back );
	back[3] = 0.75f;
	VectorSet( rim, 1, 1, 1 );
	if ( def && def->side == FORCE_DARKSIDE )
	{
		VectorSet( rim, .9f, .2f, .2f );
	}
	else if ( def && def->side == FORCE_LIGHTSIDE )
	{
		VectorSet( rim, .3f, .5f, 1 );
	}
	for ( second = p; *second && *second != ' ' && *second != '_'; second++ );
	while ( *second == ' ' || *second == '_' || *second == '(' )
	{
		second++;
	}
	two[0] = (char)toupper( (unsigned char)p[0] );
	two[1] = !p[0] ? 0 : *second ? (char)toupper( (unsigned char)*second ) : p[1];
	two[2] = 0;
}

expForceAvailable_t BG_ExpForce_Available( int permission, int cooldownLeft, int force, int startCost )
{
	return permission != EFP_OK ? EFA_NO : cooldownLeft > 0 ? EFA_COOLDOWN : force >= 0 && force < startCost ? EFA_FORCE : EFA_READY;
}

#if defined(_GAME) || defined(_CGAME) || defined(UI_BUILD)
static char fileText[MAX_EXPFORCE_FILE];

/* every file, in the file list's order */
void BG_ExpForce_LoadFiles( void )
{
	char	list[8192], *name;
	int		n, i;

	BG_ExpForce_Clear();
	n = trap->FS_GetFileList( EXPFORCE_DIR, EXPFORCE_EXT, list, sizeof( list ) );
	name = list;
	for ( i = 0; i < n; i++, name += strlen( name ) + 1 )
	{
		fileHandle_t	f = 0;
		int				len;

		if ( !name[0] )
		{
			continue;
		}
		len = trap->FS_Open( va( EXPFORCE_DIR "/%s", name ), &f, FS_READ );
		if ( !f )
		{
			continue;
		}
		if ( len <= 0 || len >= (int)sizeof( fileText ) )
		{
			Com_Printf( S_COLOR_YELLOW EXPFORCE_DIR "/%s: %d bytes, %d is the most\n", name, len, (int)sizeof( fileText ) - 1 );
			bgExpForceErrors++;
			trap->FS_Close( f );
			continue;
		}
		trap->FS_Read( fileText, len, f );
		fileText[len] = 0;
		trap->FS_Close( f );
		if ( (int)strlen( fileText ) != len )
		{
			Com_Printf( S_COLOR_YELLOW EXPFORCE_DIR "/%s is no text file\n", name );
			bgExpForceErrors++;
			continue;
		}
		BG_ExpForce_ParseText( fileText, name );
	}
}
#endif
