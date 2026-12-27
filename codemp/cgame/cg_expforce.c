/*
cg_expforce.c - NicJK: what a client shows of the expanded Force powers (g_expandedforcepowers; the rules run on the server, g_expforce.c).

The server sends an entity without a model for each cast (EXPFORCE_CARRIER, bg_expforce.h). It says which power, who, at whom, since
when and how far it is; the pictures are worked out from that here, so who joins or comes near in the middle of a cast sees it as it
is by then. The pictures are the native SWTOR effects (cg_swtorfx.h), or where one is not installed an effect of the game.
*/
#include "cg_local.h"
#include <limits.h>
#include "cg_expforce.h"
#include "cg_swtorcast.h"
#include "cg_swtorfx.h"
#include "ghoul2/G2.h"
#include "ui/ui_shared.h"

#define MAX_SHOWN		96
#define MAX_COSMETIC	96
#define STALE			500		// ms after which a hit or an end that was not seen is not shown any more
#define LONGEST			8000	// what plays to its own end is stopped after this many ms: some take 10 s and more
#define MAX_THROWS		16
#define MAX_FLIGHTS		24
#define SHELL			900		// ms that the shell of one hit lasts (electrifyTime), and the way of a snapshot
#define LINE_REACH		2048	// of the game's own powers, as in w_force.c: levels 1 and 2 go along a line, level 3 takes who is within
#define LIGHTNING_REACH	300		// 60 degrees of it and this near (FORCE_LIGHTNING_RADIUS, MAX_DRAIN_DISTANCE)
#define DRAIN_REACH		512
#define HANDS_LATE		150		// ms after which the end of a pose has reached this client
#define HELD_BLEND		250		// ms in which he takes up a pose that is held; a strike comes in 100, as the game has it

extern stringID_table_t animTable[MAX_ANIMATIONS + 1];
extern qboolean PM_SaberInParry( int move );
extern qboolean PM_SaberInKnockaway( int move );
extern qboolean PM_SaberInReflect( int move );
extern qboolean PM_SaberInBounce( int move );
extern qboolean PM_SaberInDeflect( int move );

#define MAX_WITH		6
typedef struct xfShown_s {
	qboolean				used, gone;			// gone: the entity is no longer there, its last effects still play
	qboolean				echo;				// one more victim of a cast that has an entity of its own
	int						carrier, seq;		// which cast
	int						frame;				// when the entity was last there
	int						net;
	const expForceVisual_t	*vis;
	expForceState_t			state;
	int						caster, target;
	int						start, time, length;	// of the cast, of this state, how long that takes
	int						left;				// when the power left his hands, 0 = not yet
	int						seed;
	vec3_t					from, delta, angles;
	int						fx[EFV_NUM];		// what is playing
	int						with[MAX_WITH], withSlot[MAX_WITH];	// further ones that end with that of their slot
	qboolean				done[EFV_NUM];		// was started
	int						played[EFV_NUM];	// when, of what may start anew
	qboolean				lasted;				// was in EFS_ACTIVE
	int						seen;				// when the target was last there, in EFS_ACTIVE
	qboolean				counted;			// its cooldown is noted
	int						nextShot;			// of the game's own projectile effect
	int						stopAt;				// 0 = not yet
	qboolean				cutOff;				// it ended before the strike
	qboolean				placed;				// the projectile begins at the bone
	qboolean				whole;				// seen from its beginning
	int						hit, held;			// when it arrived, and since when it holds the target; 0 = not
	int						lasts;				// how long EFS_ACTIVE takes
	int						hits;				// the server's count, of those that were heard
	int						first;				// of an echo: the main target
	qboolean				blocked;			// nothing got through
	qboolean				arrived, wears;		// it has hit; that was a tick of an area on one who still has the impact effect of an earlier one
	int						shook;				// a bit for each shake that is done
	int						sound[EXPFORCE_SOUNDS];
	qboolean				heard[EXPFORCE_SOUNDS];
	qboolean				pulse;				// (echo) a ward of the caster took something from the target
} xfShown_t;

enum { CF_CASTER, CF_TARGET, CF_ARC, CF_NUM };

typedef struct xfCosmetic_s {					// a power of the game itself with another look
	const expForceVisual_t	*vis;
	int						entity, frame, start;
	int						fx[CF_NUM];
	int						on;					// the figure that fx[CF_TARGET] and fx[CF_ARC] are on
	swfxAnchor_t			to;					// where it went last
} xfCosmetic_t;

typedef struct xfPose_s {						// what was done last to the animation of a caster
	int						carrier, seq, phase;	// of which cast; cast, loop, release or 3 = another animation
	int						number;					// the animation
	int						frame;
} xfPose_t;

typedef struct xfHands_s {						// the newest cast of a caster, and whether his hands are still in it
	int						carrier, seq;
	int						seen;				// cg.time when its entity was last there
	int						until;				// the server's pose is over then, 0 = not known yet
	qboolean				posed, over;		// he had an animation of it; he has done with it
	int                     counterTarget, counterStart, counterEnd;
} xfHands_t;

typedef struct xfFlight_s {						// the look of one flight that the rules know nothing of
	int						fx;
	const expForceVisual_t	*vis;
	int						slot;					// EFV_PROJECTILE: its impact follows; EFV_ARC
	int						target, start, length, seed;
	vec3_t					from, to;
} xfFlight_t;

static xfShown_t			shown[MAX_SHOWN];
static xfFlight_t			flights[MAX_FLIGHTS];
static xfThrow_t			throws[MAX_THROWS];
static int					numThrows;
static xfPose_t				poses[MAX_GENTITIES];
static xfHands_t			hands[MAX_GENTITIES];
static xfCosmetic_t			cosmetic[MAX_COSMETIC];
static int					hitShown[MAX_GENTITIES];	// when he last had a hit that SWTOR's effects show, 0 = never
static struct { const expForceVisual_t *vis; int since, until; }	worn[MAX_GENTITIES];	// the impact effect that an area holds on him
static struct { int fx, since, until; }	loose[SWFX_MAX_ACTIVE];	// what nobody stops: as many as can play at once
static int					frame;
static qboolean				loaded, on, dirty;		// the files are read; the server has the powers on; look at both again
static float				cooldownScale, costScale;
static int					globalMs;				// after any power until the next one
static char					rules[4][EXPFORCE_NAMES + 8];	// what the powers were read from
static expForceCooldowns_t	cooldowns;				// of the player this client looks through, as far as it can tell
static int					cooldownsOf;
static qboolean				cooldownsShared;		// cg_expforceCooldowns has some
static qboolean				cooldownsStand;			// as they stand there: the game did not go on
static int					cooldownsEnd;			// cg.time when the last of them is over
static int					cooldownsClock;			// trap->Milliseconds less cg.time when they were written
static char					letters[MAX_EXPFORCE + 1];	// which of the powers he may use, as the server said ("xfs"). "" = not known
static int					classes;
static int					selected;				// 0 = none
static char					selectedName[EXPFORCE_ID];	// the server's numbers change with its profile, its names do not
static qboolean				selectedNew;			// cg_expandedForceSelected has another one yet
static int					effects[MAX_EXPFORCE_VISUALS][EFV_NUM], fallbacks[MAX_EXPFORCE_VISUALS][EFV_NUM];	// -1 = not asked yet
static int					extras[MAX_EXPFORCE_EXTRAS];	// the same for the further effects
static int					speaker;				// the effect that plays one sound event, -1 = not asked yet
static qboolean				native;					// the SWTOR effects are drawn: cg_swtorFX, and cg_noFX is not 5
static int					icons[MAX_EXPFORCE + 1];	// -1 = not asked yet, 0 = drawn here

static void StopAll( void )
{
	int i, k;

	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		for ( k = 0; k < EFV_NUM; k++ )
		{
			CG_SwtorFx_Stop( shown[i].fx[k] );
		}
		for ( k = 0; k < MAX_WITH; k++ )
		{
			CG_SwtorFx_Stop( shown[i].with[k] );
		}
		for ( k = 0; k < EXPFORCE_SOUNDS; k++ )
		{
			CG_SwtorFx_Kill( shown[i].sound[k] );
		}
	}
	for ( i = 0; i < MAX_COSMETIC; i++ )
	{
		for ( k = 0; k < CF_NUM; k++ )
		{
			CG_SwtorFx_Stop( cosmetic[i].fx[k] );
		}
	}
	for ( i = 0; i < (int)ARRAY_LEN( loose ); i++ )
	{
		CG_SwtorFx_Stop( loose[i].fx );
	}
	for ( i = 0; i < MAX_FLIGHTS; i++ )
	{
		CG_SwtorFx_Stop( flights[i].fx );
	}
	memset( loose, 0, sizeof( loose ) );
	memset( flights, 0, sizeof( flights ) );
}

/* cg_swtorFX is a cvar of the engine: it throws away what plays when that goes to 0, and gives no handles while it is */
static qboolean Native( void )
{
	char text[16];

	trap->Cvar_VariableStringBuffer( "cg_swtorFX", text, sizeof( text ) );
	return ( atoi( text ) && cg_noFX.integer != 5 ) ? qtrue : qfalse;
}

/* it was switched on or off during a map: what lasts begins again where it is by now, in the other look */
static void KeepNative( void )
{
	const qboolean	now = Native();
	int				i;

	if ( now == native )
	{
		return;
	}
	StopAll();
	native = now;
	memset( effects, -1, sizeof( effects ) );
	memset( extras, -1, sizeof( extras ) );
	speaker = -1;
	memset( cosmetic, 0, sizeof( cosmetic ) );
	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		memset( shown[i].fx, 0, sizeof( shown[i].fx ) );
		memset( shown[i].sound, 0, sizeof( shown[i].sound ) );
		if ( !shown[i].stopAt )
		{
			memset( shown[i].done, 0, sizeof( shown[i].done ) );
		}
	}
}

int CG_ExpForce_Order( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	return d && ( d->users & EFU_PLAYER ) && d->kind != EFK_CINEMATIC ? d->wheel * 1000 + net : -1;
}

/* The menus are another module: they read this (ui_expforce.c). First trap->Milliseconds, which both have, or 0 while the game stands (alone
   with bots the in-game menu pauses it, and that clock goes on), then what is left: of the shared one, and <number>:<ms> of each power */
static void ShareCooldowns( void )
{
	const int	now = trap->Milliseconds(), all = BG_ExpForce_CooldownLeft( &cooldowns, 0, cg.time );
	char		text[16 + EXPFORCE_COOLDOWNS * 12];
	int			i;

	cooldownsStand = cg.time == cg.oldTime ? qtrue : qfalse;
	cooldownsClock = now - cg.time;
	cooldownsEnd = cg.time + all;
	Com_sprintf( text, sizeof( text ), "%d %d", cooldownsStand ? 0 : now, all );
	for ( i = 0; i < EXPFORCE_COOLDOWNS; i++ )
	{
		const int net = cooldowns.item[i].net, left = net ? BG_ExpForce_CooldownLeft( &cooldowns, net, cg.time ) : 0;
		if ( net )
		{	// (one with charges has a use ready long before all of them are back)
			cooldownsEnd = Q_max( cooldownsEnd, Q_max( cooldowns.item[i].start + cooldowns.item[i].ms, cooldowns.item[i].lockStart + cooldowns.item[i].lockMs ) );
		}
		if ( left > 0 )
		{
			Q_strcat( text, sizeof( text ), va( " %d:%d", net, left ) );
		}
	}
	trap->Cvar_Set( "cg_expforceCooldowns", text );
	cooldownsShared = qtrue;
}

static void ForgetCooldowns( void )
{
	memset( &cooldowns, 0, sizeof( cooldowns ) );
	if ( cooldownsShared )
	{
		trap->Cvar_Set( "cg_expforceCooldowns", "" );
		cooldownsShared = qfalse;
	}
}

/* in every frame: written again when the game stops or goes on, and when it runs at another speed than the clock */
static void KeepCooldowns( void )
{
	const qboolean stands = cg.time == cg.oldTime ? qtrue : qfalse;

	if ( !cooldownsShared )
	{
		return;
	}
	if ( cg.time >= cooldownsEnd || cg.time < cg.oldTime )
	{	// (a demo goes back)
		ForgetCooldowns();
	}
	else if ( stands != cooldownsStand || ( !stands && abs( trap->Milliseconds() - cg.time - cooldownsClock ) > 200 ) )
	{
		ShareCooldowns();
	}
}

/*
	the powers of this server
*/
static void Preload( void );

static void Load( void )
{
	const char	*info = CG_ConfigString( CS_NICJK_EXPFORCE );
	int			version = 0, mode = 0, count = 0, i;
	unsigned	hash = 0;
	char		profile[EXPFORCE_ID] = "default", now[4][EXPFORCE_NAMES + 8];
	float		rangeScale = 1;
	qboolean	was = on;

	dirty = qfalse;
	on = qfalse;
	cooldownScale = costScale = 1;
	globalMs = 0;
	if ( cgs.expForce )
	{
		on = ( sscanf( info, "%d %x %d %47s %d %f %f %f %d", &version, &hash, &mode, profile, &count, &cooldownScale, &rangeScale, &costScale,
			&globalMs ) >= 5 && version == 1 ) ? qtrue : qfalse;
	}
	Com_sprintf( now[0], sizeof( now[0] ), "%x %d %s %d", hash, mode, profile, count );
	for ( i = 1; i < 4; i++ )
	{
		Q_strncpyz( now[i], on ? CG_ConfigString( CS_NICJK_EXPFORCE + i ) : "", sizeof( now[i] ) );
	}
	if ( on && was && loaded && !strcmp( now[0], rules[0] ) && !strcmp( now[1], rules[1] ) && !strcmp( now[2], rules[2] )
		&& !strcmp( now[3], rules[3] ) )
	{	// only a scale: nothing that is playing has to stop for that
		return;
	}
	for ( i = 0; i < 4; i++ )
	{
		Q_strncpyz( rules[i], now[i], sizeof( rules[i] ) );
	}
	letters[0] = 0;
	classes = 0;
	memset( icons, -1, sizeof( icons ) );
	CG_ExpForce_CloseWheel();
	if ( !on && !cg_swtorForceVisuals.integer && !was )
	{
		return;
	}
	// Give the torso and legs back before reset discards the cast records.
	if ( was ) CG_SwtorCast_Frame( NULL, NULL );
	StopAll();
	CG_ExpForceReset();
	if ( !on && !cg_swtorForceVisuals.integer )
	{
		return;
	}
	BG_ExpForce_LoadFiles();
	BG_ExpForce_Activate( mode, profile );
	memset( effects, -1, sizeof( effects ) );
	memset( extras, -1, sizeof( extras ) );
	memset( fallbacks, -1, sizeof( fallbacks ) );
	speaker = -1;
	loaded = qtrue;
	if ( on )
	{
		int net;
		const int unknown = BG_ExpForce_ReadList( CG_ConfigString( CS_NICJK_EXPFORCE + 1 ), CG_ConfigString( CS_NICJK_EXPFORCE + 2 ),
			CG_ConfigString( CS_NICJK_EXPFORCE + 3 ) );
		if ( unknown || BG_ExpForce_Hash() != hash )
		{
			trap->Print( S_COLOR_YELLOW "This server's expanded Force powers differ from the files here (%d unknown): times and looks may not be right\n", unknown );
		}
		for ( net = 1; net <= BG_ExpForce_Count(); net++ )
		{
			expForceDef_t *d = BG_ExpForce_Net( net );
			if ( d )
			{
				d->anims[0] = GetIDForString( animTable, d->animCast );
				d->anims[1] = GetIDForString( animTable, d->animLoop );
				d->anims[2] = GetIDForString( animTable, d->animRelease );
			}
		}
		selected = BG_ExpForce_NetByName( selectedName );
		if ( CG_ExpForce_Order( selected ) < 0 )
		{
			selected = 0;
		}
		Preload();
	}
}

/*
	which powers he may use. Also kept in a cvar, for the menus and for a restart of this module: the server says it only once
*/
static const char *ThisMap( unsigned int *hash )
{
	*hash = 0;
	sscanf( rules[0], "%x", hash );
	return Info_ValueForKey( CG_ConfigString( CS_SYSTEMINFO ), "sv_serverid" );		// another one with every map
}

static void TakeState( void )
{
	char		text[320], had[MAX_EXPFORCE + 1] = "", map[16] = "";
	unsigned	hash = 0, now;
	int			bits = 0;

	trap->Cvar_VariableStringBuffer( "cg_expforceState", text, sizeof( text ) );
	if ( on && sscanf( text, "%x %d %255s %15s", &hash, &bits, had, map ) == 4 && !strcmp( map, ThisMap( &now ) ) && hash == now )
	{
		Q_strncpyz( letters, had, sizeof( letters ) );
		classes = bits;
	}
}

/* also when CS_SYSTEMINFO changes: after a map_restart the letters may come before the new sv_serverid */
void CG_ExpForce_ShareState( void )
{
	unsigned	hash;
	const char	*map = ThisMap( &hash );

	trap->Cvar_Set( "cg_expforceState", letters[0] ? va( "%08x %d %s %s", hash, classes, letters, map[0] ? map : "0" ) : "" );
}

static void DrawPowerIcon( int net, float x, float y, float size, float alpha, float left, float right, qboolean timer );

// A reliable command replaces all slots together. Treat an invalid list as a
// single bad update. The previous good list continues to expire in game time.
static expForceHudSlot_t selfStatus[EST_NUM + 1];
static int numStatus;

static int StatusNumber( const char **cursor )
{
	const char *p = *cursor;
	int n = 0;
	if ( *p < '0' || *p > '9' ) return -1;
	do
	{
		int digit = *p++ - '0';
		if ( n > ( INT_MAX - digit ) / 10 ) return -1;
		n = n * 10 + digit;
	}
	while ( *p >= '0' && *p <= '9' );
	if ( *p && *p != ' ' ) return -1;
	*cursor = *p ? p + 1 : p;
	return n;
}

// Keep the last complete list across a renderer restart, like the permission
// letters. This private, non-archived cache is valid for one map and player.
static const char *StatusKey( void )
{
	unsigned hash;
	const char *map = ThisMap( &hash );
	return va( "%08x %d %s ", hash, cg.clientNum, map );
}

static void ReadStatus( const char *text, int expected )
{
	const char *p = text;
	expForceHudSlot_t next[EST_NUM + 1] = { {0} };
	int count = 0;
	while ( *p )
	{
		const int k = StatusNumber( &p );
		expForceHudSlot_t *s;
		if ( k < 0 || k > EST_NUM || next[k].net ) return;
		s = &next[k];
		s->net = StatusNumber( &p );
		s->start = StatusNumber( &p );
		s->end = StatusNumber( &p );
		s->hits = StatusNumber( &p );
		if ( s->net < 1 || s->net > BG_ExpForce_Count() || s->start < 0 || s->hits < 0 ||
			( s->end <= s->start && !( k == EST_NUM && !s->end ) ) ) return;
		++count;
	}
	if ( expected >= 0 && count != expected ) return;
	memcpy( selfStatus, next, sizeof( next ) );
	numStatus = count;
	trap->Cvar_Set( "cg_expforceStatusCache", count ? va( "%s%s", StatusKey(), text ) : "" );
}

void CG_ExpForceStatus_f( void )
{
	char text[MAX_STRING_CHARS];
	int fields = trap->Cmd_Argc() - 1;
	if ( dirty ) Load();
	if ( !on || fields < 0 || fields % 5 || fields > 5 * ( EST_NUM + 1 ) ) return;
	trap->Cmd_Args( text, sizeof( text ) );
	if ( strlen( text ) < 768 ) ReadStatus( text, fields / 5 );
}

static void DrawStatusIcon( int k, float x, float y, float size, float alpha, qboolean harmful )
{
	const expForceHudSlot_t *s = &selfStatus[k];
	const int left = s->end - cg.time;
	const float ratio = cgs.widthRatioCoef, w = size * ratio;
	const float scale = size * .016f;
	vec4_t good = { .35f, .92f, 1, alpha }, bad = { 1, .42f, .27f, alpha };
	vec4_t ink = { 0, 0, 0, .76f * alpha }, white = { 1, 1, 1, alpha };
	float *rim = harmful ? bad : good;
	const qboolean timer = s->end && ( cg_swtorStatusDetail.integer & 1 ) ? qtrue : qfalse;
	char badge[16] = "";
	float label = 0;
	if ( harmful ) badge[0] = '!';
	else if ( s->hits && ( cg_swtorStatusDetail.integer & 4 ) ) Com_sprintf( badge, sizeof( badge ), "%d", s->hits );
	if ( badge[0] ) label = CG_Text_Width( badge, scale, FONT_SMALL ) + 3 * ratio;

	CG_FillRect( x - ratio, y - 1, w + 2 * ratio, size + 2, rim );
	DrawPowerIcon( s->net, x, y, size, alpha, harmful ? 0 : label, harmful ? label : 0, timer );
	if ( timer )
	{
		const int seconds = ( left - 1 ) / 1000 + 1;
		const char *t = seconds >= 60 ? va( "%d:%02d", seconds / 60, seconds % 60 ) : va( "%d", seconds );
		const float width = CG_Text_Width( t, scale, FONT_SMALL );
		const float fit = width > w ? scale * w / width : scale;
		const float h = CG_Text_Height( t, fit, FONT_SMALL );
		CG_FillRect( x, y + size - h - 3, w, h + 3, ink );
		CG_Text_Paint( x + ( w - CG_Text_Width( t, fit, FONT_SMALL ) ) * .5f, y + size - h - 3, fit, white, t, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
	}
	if ( s->end && ( cg_swtorStatusDetail.integer & 2 ) )
	{
		CG_FillRect( x, y + size - 1, w, 2, ink );
		CG_FillRect( x, y + size - 1, w * ( (float)left / ( s->end - s->start ) ), 2, rim );
	}
	if ( label > 0 )
	{
		const float at = harmful ? x + w - label : x;
		CG_FillRect( at, y, label, CG_Text_Height( badge, scale, FONT_SMALL ) + 1, ink );
		CG_Text_Paint( at + ratio, y, scale, white, badge, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
	}
}

static void DrawSelfStatus( void )
{
	int list[2][EST_NUM + 1], count[2] = { 0, 0 };
	int group, k, wrap, lanes, width, height, lane = 0;
	float x, y, size, step, ratio, alpha;
	const int layout = Com_Clampi( 0, 2, cg_swtorStatusLayout.integer );
	if ( !numStatus || !cg_swtorStatus.integer || cg.snap->ps.clientNum != cg.clientNum ||
		cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR ) return;
	alpha = Com_Clamp( 0, 1, cg_swtorStatusAlpha.value );
	if ( !( alpha > 0 ) ) return;
	for ( k = 0; k <= EST_NUM; ++k )
	{
		const expForceHudSlot_t *s = &selfStatus[k];
		const expForceDef_t *d;
		if ( !s->net || cg.time < s->start || ( s->end && cg.time >= s->end ) ) continue;
		d = BG_ExpForce_Net( s->net );
		if ( !d ) continue;
		group = EST_HARMFUL( k, d );
		if ( cg_swtorStatus.integer & ( 1 << group ) ) list[group][count[group]++] = k;
	}
	if ( !count[0] && !count[1] ) return;

	// Work in the game's virtual coordinates. Keep the two groups together
	// when wrapping a large font or moving the block against a screen edge.
	ratio = cgs.widthRatioCoef;
	size = (float)Com_Clampi( 14, 42, cg_swtorStatusSize.integer );
	step = size + Com_Clampi( 2, 14, cg_swtorStatusGap.integer );
	// The stock gauges scale with height. On narrower screens keep at least
	// the clearance of the 16:9 layout (ratio .75), also when icons grow.
	// Wrap before the opposite gauge and grow rows up from the same baseline.
	x = layout == 2 ? 80.0f * Q_max( 1.0f, ratio / .75f ) : 12.0f;
	y = layout == 2 ? 420.0f : SCREEN_HEIGHT;
	width = 1 + (int)( ( SCREEN_WIDTH - ( layout == 2 ? 2 * x : 0 ) - ( size + 2 ) * ratio ) / ( step * ratio ) );
	width = Q_max( 1, width );
	height = 1 + (int)( ( y - size - 2 ) / step );
	wrap = Com_Clampi( 1, layout == 1 ? height : width, cg_swtorStatusWrap.integer );
	for ( ;; ++wrap )
	{
		lanes = ( count[0] + wrap - 1 ) / wrap + ( count[1] + wrap - 1 ) / wrap;
		if ( lanes <= ( layout == 1 ? width : height ) || wrap >= ( layout == 1 ? height : width ) ) break;
	}
	width = Q_min( wrap, Q_max( count[0], count[1] ) );
	height = layout == 1 ? width : lanes;
	if ( layout == 1 ) width = lanes;
	x += cg_swtorStatusX.integer;
	y = cg_swtorStatusY.integer + ( layout == 2 ? y - size - ( lanes - 1 ) * step : 202.0f );
	x = Com_Clamp( ratio, SCREEN_WIDTH - ( size + 1 + ( width - 1 ) * step ) * ratio, x );
	y = Com_Clamp( 1, SCREEN_HEIGHT - size - 1 - ( height - 1 ) * step, y );
	for ( group = 0; group < 2; ++group )
	{
		for ( k = 0; k < count[group]; ++k )
		{
			const int row = lane + k / wrap, slot = k % wrap;
			const float dx = ( layout == 1 ? row : slot ) * step * ratio;
			const float dy = ( layout == 1 ? slot : layout == 2 ? lanes - 1 - row : row ) * step;
			DrawStatusIcon( list[group][k], x + dx, y + dy, size, alpha, group ? qtrue : qfalse );
		}
		lane += ( count[group] + wrap - 1 ) / wrap;
	}
}

/* xfs <classes> <letters> */
void CG_ExpForceState_f( void )
{
	if ( dirty )
	{	// (the names came just before it)
		Load();
	}
	classes = atoi( CG_Argv( 1 ) );
	Q_strncpyz( letters, CG_Argv( 2 ), sizeof( letters ) );
	CG_ExpForce_ShareState();
}

qboolean CG_ExpForce_StateKnown( void )
{
	return ( on && letters[0] && cg.snap && cg.snap->ps.clientNum == cg.clientNum ) ? qtrue : qfalse;
}

int CG_ExpForce_Permission( int net )
{
	const int code = CG_ExpForce_StateKnown() && net >= 1 && net <= (int)strlen( letters ) ? letters[net - 1] - 'a' : EFP_OK;
	return code > EFP_OK && code < EFP_NUM ? code : EFP_OK;
}

qboolean CG_ExpForce_On( void )
{
	return on;
}

int CG_ExpForce_Selected( void )
{
	return selected;
}

int CG_ExpForce_CooldownLeft( int net )
{
	return BG_ExpForce_CooldownLeft( &cooldowns, net, cg.time );
}

/* how many uses are ready, -1 = it does not store them */
int CG_ExpForce_Uses( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	return d && d->charges > 1 ? BG_ExpForce_Charges( &cooldowns, net, cg.time ) : -1;
}

/* how much of it is left, 0 to 1 */
float CG_ExpForce_CooldownPart( int net )
{
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	const int			left = CG_ExpForce_CooldownLeft( net ), all = d ? BG_ExpForce_Scale( d->cooldownMs, cooldownScale ) : 0;

	return left <= 0 ? 0 : (float)left / Q_max( left, Q_max( all, cooldowns.globalMs ) );
}

float CG_ExpForce_CostScale( void )
{
	return costScale;
}

void CG_ExpForceInit( void )
{
	char saved[MAX_STRING_CHARS];
	trap->Cvar_Register( NULL, "cg_expforceStatusCache", "", CVAR_ROM|CVAR_INTERNAL );
	trap->Cvar_VariableStringBuffer( "cg_expforceStatusCache", saved, sizeof( saved ) );
	memset( shown, 0, sizeof( shown ) );
	memset( poses, 0, sizeof( poses ) );
	memset( hands, 0, sizeof( hands ) );
	memset( cosmetic, 0, sizeof( cosmetic ) );
	memset( loose, 0, sizeof( loose ) );
	memset( flights, 0, sizeof( flights ) );
	memset( hitShown, 0, sizeof( hitShown ) );
	memset( worn, 0, sizeof( worn ) );
	native = Native();
	loaded = qfalse;
	selected = 0;
	selectedNew = qfalse;
	Q_strncpyz( selectedName, cg_expandedForceSelected.string, sizeof( selectedName ) );
	trap->Cvar_Register( NULL, "cg_expforceState", "", CVAR_ROM|CVAR_INTERNAL );
	trap->Cvar_Register( NULL, "cg_expforceCooldowns", "", CVAR_ROM|CVAR_INTERNAL );
	cooldownsShared = qtrue;
	ForgetCooldowns();
	Load();
	TakeState();
	if ( on && saved[0] )
	{
		const char *key = StatusKey();
		if ( !strncmp( saved, key, strlen( key ) ) ) ReadStatus( saved + strlen( key ), -1 );
	}
}

void CG_ExpForceChanged( void )
{
	dirty = qtrue;
}

/* an effect of a visual, 0 = not installed */
static int Effect( const expForceVisual_t *v, int slot )
{
	int *fx = &effects[v - bgExpForceVisuals][slot];

	if ( !native )
	{
		return 0;
	}
	if ( *fx < 0 )
	{
		*fx = v->fx[slot][0] ? CG_SwtorFx_Register( v->fx[slot] ) : 0;
	}
	return *fx;
}

static int ExtraEffect( int num )
{
	if ( !native )
	{
		return 0;
	}
	if ( extras[num] < 0 )
	{
		extras[num] = CG_SwtorFx_Register( bgExpForceExtras[num].fx );
	}
	return extras[num];
}

/* SWTOR's look is there, or a part of it: then its sounds are heard and not the game's */
static qboolean Wears( const expForceVisual_t *v )
{
	int k;

	for ( k = 0; k < EFV_NUM; k++ )
	{
		if ( Effect( v, k ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/* the effect that plays its sounds is installed. A package from before there were any lacks it */
static qboolean Speaker( void )
{
	if ( speaker < 0 )
	{
		speaker = CG_SwtorFx_Register( "audio_ability_general_dummy" );
	}
	return speaker > 0 ? qtrue : qfalse;
}

/* the game's own sounds are not wanted */
static qboolean Sings( const expForceVisual_t *v )
{
	int i;

	for ( i = 0; i < bgNumExpForceSounds && bgExpForceSounds[i].visual != v - bgExpForceVisuals; i++ )
	{
	}
	return ( Wears( v ) && ( i == bgNumExpForceSounds || Speaker() ) ) ? qtrue : qfalse;
}

static int Fallback( const expForceVisual_t *v, int slot )
{
	int *fx = &fallbacks[v - bgExpForceVisuals][slot];

	if ( *fx < 0 )
	{
		*fx = v->fallback[slot][0] ? trap->FX_RegisterEffect( v->fallback[slot] ) : 0;
	}
	return *fx;
}

/*
	everything that the server's powers can show and play is read with the map: the first cast in a fight would stop the picture for it
*/
static void Preload( void )
{
	int net, i, k;
	const int count = BG_ExpForce_Count();
	int lastUpdate = 0;

	for ( net = 1; net <= count; net++ )
	{
		const expForceDef_t		*d = BG_ExpForce_Net( net );
		const expForceVisual_t	*v = d ? BG_ExpForce_Visual( d->visual ) : NULL;

		// During map loading the last weapon name would otherwise remain on
		// screen for the entire precache. Keep live rules changes off this path.
		if ( cg.loading && ( net == 1 || trap->Milliseconds() - lastUpdate >= 400 ) )
		{
			CG_LoadingString( va( "SWTOR  %d / %d", net, count ) );
			lastUpdate = trap->Milliseconds();
		}
		if ( !v )
		{
			continue;
		}
		for ( k = 0; k < EFV_NUM; k++ )
		{
			if ( !Effect( v, k ) )
			{
				Fallback( v, k );
			}
		}
		for ( i = 0; i < bgNumExpForceExtras; i++ )
		{
			if ( bgExpForceExtras[i].visual == v - bgExpForceVisuals )
			{
				ExtraEffect( i );
			}
		}
		if ( !Wears( v ) || !Speaker() )
		{
			continue;
		}
		for ( i = 0; i < bgNumExpForceSounds; i++ )
		{
			if ( bgExpForceSounds[i].visual == v - bgExpForceVisuals )
			{
				CG_SwtorFx_Register( va( "event:%s", bgExpForceSounds[i].event ) );
			}
		}
	}
}

/*
	places
*/
static qboolean There( int num )
{
	return ( num >= 0 && num < ENTITYNUM_WORLD && ( cg_entities[num].currentValid || ( cg.snap && num == cg.snap->ps.clientNum ) ) ) ? qtrue : qfalse;
}

static void Chest( int num, vec3_t at )
{
	VectorCopy( cg_entities[num].lerpOrigin, at );
	at[2] += 17;
}

static void AtPoint( swfxAnchor_t *a, const vec3_t origin, const vec3_t angles )
{
	a->entity = -1;
	VectorCopy( origin, a->origin );
	VectorCopy( angles, a->angles );
}

static void AtEntity( swfxAnchor_t *a, int num )
{
	memset( a, 0, sizeof( *a ) );
	a->entity = num;
}

static void AimPoint( int num, vec3_t at );

/* where a projectile is, and where it goes */
static void Path( const xfShown_t *s, vec3_t at, vec3_t end )
{
	const float	f = s->length > 0 ? Com_Clamp( 0, 1, (float)( cg.time - s->time ) / s->length ) : 1;
	int			i;

	if ( There( s->target ) )
	{
		if ( s->vis->startBone[0] )
		{
			AimPoint( s->target, end );
		}
		else
		{
			Chest( s->target, end );
		}
	}
	else
	{
		VectorMA( s->from, s->length * 0.001f, s->delta, end );
	}
	for ( i = 0; i < 3; i++ )
	{
		at[i] = s->from[i] + ( end[i] - s->from[i] ) * f;
	}
}

/* these play to their own end, after their cast is over as well */
static qboolean PlaysOut( int slot )
{
	return ( slot == EFV_IMPACT || slot == EFV_END || slot == EFV_RELEASE || slot == EFV_ARC ) ? qtrue : qfalse;
}

static void LetPlay( int fx, int until )
{
	int i, best = 0;

	if ( !fx )
	{
		return;
	}
	for ( i = 0; i < (int)ARRAY_LEN( loose ); i++ )
	{
		if ( !loose[i].fx || !CG_SwtorFx_Alive( loose[i].fx ) )
		{
			best = i;
			break;
		}
		if ( loose[i].until < loose[best].until )
		{
			best = i;
		}
	}
	CG_SwtorFx_Stop( loose[best].fx );
	loose[best].fx = fx;
	loose[best].since = cg.time;
	loose[best].until = until;
}

static void StopLoose( void )
{
	int i;

	for ( i = 0; i < (int)ARRAY_LEN( loose ); i++ )
	{
		if ( loose[i].fx && ( cg.time >= loose[i].until || cg.time < loose[i].since ) )
		{	// (a demo goes back too)
			CG_SwtorFx_Stop( loose[i].fx );
			loose[i].fx = 0;
		}
	}
}

/*
	the caster's animation: the server names one of the game (anim_cast, anim_loop, anim_release), here it gets its place and its speed, so
	that its strike comes with the power's. Only what is drawn: the rules know nothing of it
*/
static qboolean IsCarrier( const entityState_t *es )
{
	return ( es->eType == ET_INVISIBLE && es->modelindex2 == EXPFORCE_CARRIER && !( es->torsoAnim & EXPFORCE_ECHO ) ) ? qtrue : qfalse;
}

/* from < 0: it plays on from where it is, if something has set it again */
static void PoseBone( const centity_t *cent, const char *bone, const animation_t *a, float from, float speed, int blend )
{
	int		first, last, flags = ( a->loopFrames != -1 ? BONE_ANIM_OVERRIDE_LOOP : BONE_ANIM_OVERRIDE_FREEZE ) | ( cg_animBlend.integer ? BONE_ANIM_BLEND : 0 ), was;
	float	at, has;

	if ( !trap->G2API_GetBoneAnim( cent->ghoul2, bone, cg.time, &at, &first, &last, &was, &has, cgs.gameModels, 0 )
		|| ( from < 0 && first == a->firstFrame && fabs( has - speed ) < 0.001f ) )
	{
		return;
	}
	at += a->firstFrame - first;
	first = a->firstFrame;
	last = first + a->numFrames;
	trap->G2API_SetBoneAnim( cent->ghoul2, 0, bone, first, last, flags, speed, cg.time, Com_Clamp( first, last - 1, from < 0 ? at : first + from ), blend );
}

static qboolean TwoHanded( int anim )
{
	return ( anim >= BOTH_FORCE_2HANDEDLIGHTNING && anim <= BOTH_FORCE_2HANDEDLIGHTNING_RELEASE ) ? qtrue : qfalse;
}

static void Pose( const entityState_t *es )
{
	const expForceDef_t	*d = BG_ExpForce_Net( es->weapon );
	centity_t			*cent = &cg_entities[es->clientNum];
	const lerpFrame_t	*lf = &cent->pe.torso;
	const animation_t	*a = lf->animation;
	xfPose_t			*p = &poses[es->clientNum];
	qboolean			anew, other, again;
	int					i, blend, number = lf->animationNumber;
	float				from, speed;

	if ( !d || !There( es->clientNum ) || !cent->ghoul2 || !a )
	{
		return;
	}
	other = ( TwoHanded( number ) && !TwoHanded( cent->currentState.torsoAnim ) ) ? qtrue : qfalse;
	if ( other )
	{	// CG_TorsoAnimShown: on SWTOR's bodies empty hands throw all lightning with both. A power keeps to the hand that its effect sits on
		number += BOTH_FORCELIGHTNING - BOTH_FORCE_2HANDEDLIGHTNING;
		a = &bgAllAnims[cent->localAnimIndex].anims[number];
	}
	for ( i = 0; i < 3 && ( d->anims[i] < 0 || d->anims[i] != number ); i++ )
	{
	}
	anew = ( p->carrier != es->number || p->seq != es->modelindex || p->phase != i || p->frame != frame - 1 ) ? qtrue : qfalse;
	// the game does not begin the animation of the last cast again for this one
	again = ( anew && p->number == number && ( p->carrier != es->number || p->seq != es->modelindex ) ) ? qtrue : qfalse;
	p->carrier = es->number;
	p->seq = es->modelindex;
	p->phase = i;
	p->number = number;
	p->frame = frame;
	if ( i == 3 || ( !other && !again && !d->animFrom[i] && ( !d->animSpeed[i] || d->animSpeed[i] == 100 ) ) || a->frameLerp <= 0 || a->numFrames < 2
		|| a->numFrames != bgAllAnims[0].anims[number].numFrames || a->frameLerp != bgAllAnims[0].anims[number].frameLerp )
	{	// (a model with a motion of its own in that place plays it as it is)
		return;
	}
	from = anew ? (float)d->animFrom[i] / a->frameLerp : -1;
	speed = 50.0f / a->frameLerp * ( d->animSpeed[i] ? d->animSpeed[i] * 0.01f : 1 );
	blend = d->animSpeed[i] && d->animSpeed[i] < 50 ? HELD_BLEND : 100;
	if ( cent->currentState.legsAnim == number && cent->pe.legs.animationNumber == number )
	{
		PoseBone( cent, "model_root", a, from, speed, blend );
	}
	if ( !cent->noLumbar )
	{
		PoseBone( cent, BG_TorsoBone( cent->localAnimIndex ), a, from, speed, blend );
		if ( cent->localAnimIndex <= 1 )
		{
			PoseBone( cent, "Motion", a, from, speed, blend );
		}
	}
}

/* The entity of a cast stays for as long as what it gave lasts, his hands do not: from then on the same animation is something else. An older
   cast never gets them back */
static qboolean Done( const entityState_t *es, const expForceDef_t *d )
{
	centity_t		*cent = &cg_entities[es->clientNum];
	const int		torso = cent->currentState.torsoAnim;
	const xfPose_t	*p = &poses[es->clientNum];
	xfHands_t		*h = &hands[es->clientNum];
	qboolean		posed;

	if ( h->carrier != es->number || h->seq != es->modelindex || cg.time < h->seen )
	{
		const int ahead = ( h->seq - es->modelindex + 32767 ) % 32767;
		if ( h->seq && ahead > 0 && ahead < 16384 && cg.time >= h->seen && cg.time - h->seen < 10000 )
		{
			return qtrue;
		}
		memset( h, 0, sizeof( *h ) );
		h->carrier = es->number;
		h->seq = es->modelindex;
	}
	h->seen = cg.time;
	if ( h->over )
	{
		return qtrue;
	}
	switch ( es->eventParm )
	{	// (as Recover on the server)
	case EFS_NONE:
	case EFS_CAST:
	case EFS_CHANNEL:
		h->until = 0;
		break;
	case EFS_RELEASE:
		h->until = es->pos.trTime + Q_max( d->recoveryMs, es->pos.trDuration + EXPFORCE_AFTER_STRIKE ) + HANDS_LATE;
		break;
	default:
		if ( !h->until )
		{
			h->until = es->pos.trTime + Q_max( d->recoveryMs, d->releaseMs ? EXPFORCE_AFTER_STRIKE : 0 ) + HANDS_LATE;
		}
		break;
	}
	posed = ( torso >= 0 && ( torso == d->anims[0] || torso == d->anims[1] || torso == d->anims[2] ) ) ? qtrue : qfalse;
	if ( !h->until || ( cg.time <= h->until && ( posed || !h->posed ) ) )
	{
		h->posed = posed;
		return qfalse;
	}
	h->over = qtrue;
	CG_SwtorCast_End( es->clientNum );
	if ( posed && p->carrier == es->number && p->seq == es->modelindex && p->phase < 3 && ( d->animFrom[p->phase] || d->animSpeed[p->phase] ) )
	{	// what the game does with it by now has its own beginning and speed
		cent->pe.torso.animationNumber = -1;
		if ( cent->currentState.legsAnim == torso )
		{
			cent->pe.legs.animationNumber = -1;
		}
	}
	return qtrue;
}

/*
	thrown sabers: the server sends the line and the time that they need to its end, the ability has the time back
*/
static void Throws( const snapshot_t *snap )
{
	int i;

	numThrows = 0;
	for ( i = 0; i < snap->numEntities && numThrows < MAX_THROWS; i++ )
	{
		const entityState_t	*es = &snap->entities[i];
		const expForceDef_t	*d = IsCarrier( es ) && es->eventParm == EFS_TRAVEL ? BG_ExpForce_Net( es->weapon ) : NULL;

		if ( d && d->saber == EFR_THROW && es->clientNum >= 0 && es->clientNum < ENTITYNUM_WORLD )
		{
			const expForceVisual_t	*v = BG_ExpForce_Visual( d->visual );
			xfThrow_t				*t = &throws[numThrows++];

			t->caster = es->clientNum;
			t->carrier = es->number;
			t->start = es->pos.trTime;
			t->out = Q_max( es->pos.trDuration, 1 );
			t->back = Q_max( d->returnMs, 1 );
			t->tilt = v ? v->tilt : 0;
			VectorCopy( es->pos.trBase, t->from );
			VectorMA( t->from, t->out * 0.001f, es->pos.trDelta, t->to );
		}
	}
}

/* from CG_Player */
const xfThrow_t *CG_ExpForce_Thrown( int entity )
{
	int i;

	for ( i = 0; i < numThrows; i++ )
	{
		const int since = cg.time - throws[i].start;
		if ( throws[i].caster == entity && since >= 0 && since < throws[i].out + throws[i].back )
		{
			return &throws[i];
		}
	}
	return NULL;
}

/* SWTOR takes the weapon out of the hands for some powers (weapon_away), of him who casts or of him who is stunned */
static struct { int from, until; } away[MAX_GENTITIES];
#define AWAY_ROLLS	150		// ms: while the hands are at it the end is pushed on, so a cast that is broken off ends it

static void Away( const entityState_t *es, const expForceDef_t *d )
{
	const expForceVisual_t	*v = BG_ExpForce_Visual( d->visual );
	const int				num = es->clientNum;
	const qboolean			atIt = es->eventParm == EFS_CAST || es->eventParm == EFS_CHANNEL ? qtrue : qfalse;
	int						start;

	if ( !v || !v->away[1] )
	{
		return;
	}
	if ( atIt )
	{
		away[num].from = es->pos.trTime + v->away[0];
		away[num].until = v->away[1] < 0 ? cg.time + AWAY_ROLLS : Q_min( es->pos.trTime + v->away[1], cg.time + AWAY_ROLLS );
		return;
	}
	if ( v->away[1] < 0 || es->eventParm == EFS_NONE || es->eventParm == EFS_GONE || cg.time >= away[num].until )
	{	// (who comes into view only now keeps it in his hands)
		return;
	}
	start = away[num].from - v->away[0];
	away[num].until = start + v->away[1];
}

static void AwayHeld( const snapshot_t *snap )
{
	int i;

	for ( i = 0; i < snap->numEntities; i++ )
	{
		const entityState_t		*es = &snap->entities[i];
		const int				num = es->otherEntityNum2;
		const expForceDef_t		*d = IsCarrier( es ) && es->eventParm == EFS_ACTIVE && ( es->torsoAnim & EXPFORCE_KIND( EST_STUN ) ) ? BG_ExpForce_Net( es->weapon ) : NULL;
		const expForceVisual_t	*v = d ? BG_ExpForce_Visual( d->visual ) : NULL;

		if ( v && v->awayTarget && num >= 0 && num < ENTITYNUM_WORLD )
		{
			if ( cg.time >= away[num].until )
			{
				away[num].from = cg.time;
			}
			away[num].until = Q_max( away[num].until, cg.time + AWAY_ROLLS );
		}
	}
}

/* from CG_Player. A saber that moves is in his hand */
qboolean CG_ExpForce_WeaponAway( const centity_t *cent )
{
	const int num = cent->currentState.number;

	return ( on && cg_expandedForceAnims.integer && cg_saberHolster.integer && cg.time >= away[num].from && cg.time < away[num].until
		&& cent->currentState.saberMove <= LS_READY && !cent->currentState.saberInFlight && !( cent->currentState.eFlags & EF_DEAD ) ) ? qtrue : qfalse;
}

// A counter can answer a parry to either side. Turn the rendered body and
// attached hilt together without steering the camera or the predicted player.
void CG_ExpForce_CounterFacing( const centity_t *cent, vec3_t angles, matrix3_t axis )
{
	const xfHands_t *h = &hands[cent->currentState.number];
	vec3_t delta, aim;
	float weight;

	if ( !on || !cg_expandedForceAnims.integer || !h->counterEnd || h->over
		|| cg.time < h->counterStart || cg.time >= h->counterEnd
		|| cent->currentState.torsoAnim != BOTH_ROLL_STAB || cent->currentState.weapon != WP_SABER
		|| ( cent->currentState.eFlags & EF_DEAD ) || !There( h->counterTarget ) )
	{
		return;
	}
	VectorSubtract( cg_entities[h->counterTarget].lerpOrigin, cent->lerpOrigin, delta );
	delta[2] = 0;
	if ( VectorLengthSquared( delta ) < 1.0f )
	{
		return;
	}
	vectoangles( delta, aim );
	weight = Com_Clamp( 0, 1, Q_min( ( cg.time - h->counterStart ) / 180.0f, ( h->counterEnd - cg.time ) / 200.0f ) );
	angles[YAW] += AngleNormalize180( aim[YAW] - cent->lerpAngles[YAW] ) * weight;
	AnglesToAxis( angles, axis );
}

/* His newest cast has his hands. The own player is drawn as the next snapshot has him (CG_PredictPlayerState) */
static void Poses( const snapshot_t *snap, qboolean own )
{
	int i, k;

	for ( i = 0; i < snap->numEntities; i++ )
	{
		const entityState_t *es = &snap->entities[i];

		if ( !IsCarrier( es ) || es->clientNum < 0 || es->clientNum >= ENTITYNUM_WORLD || ( es->clientNum == cg.snap->ps.clientNum ) != own )
		{
			continue;
		}
		for ( k = 0; k < snap->numEntities; k++ )
		{	// (their numbers go round after 32767)
			const entityState_t *o = &snap->entities[k];
			const int			ahead = ( o->modelindex - es->modelindex + 32767 ) % 32767;
			if ( IsCarrier( o ) && o->clientNum == es->clientNum && ahead > 0 && ahead < 16384 )
			{
				break;
			}
		}
		if ( k == snap->numEntities )
		{
			const expForceDef_t *d = BG_ExpForce_Net( es->weapon );
			if ( d )
			{
				Away( es, d );
			}
			if ( d && !Done( es, d ) && !CG_SwtorCast_Follow( es, d, hands[es->clientNum].until ) )
			{
				if ( es->eventParm == EFS_CAST && ( !strcmp( d->id, "swtor_riposte" ) || !strcmp( d->id, "swtor_retaliation" ) ) )
				{
					xfHands_t *h = &hands[es->clientNum];
					h->counterTarget = es->otherEntityNum2;
					h->counterStart = es->pos.trTime;
					h->counterEnd = h->counterStart + d->castMs + d->recoveryMs;
				}
				Pose( es );
			}
		}
	}
}

/*
	one cast
*/
/* the values that the visual gives to an effect which has just been started. A name with '@' stands for fields, its value is taken as it is */
/* own: only NicJK's own two (swfx.h), which count for the further effects of a place as well */
static void GiveParams( const expForceVisual_t *vis, int slot, int fx, int seed, qboolean own )
{
	int i;

	for ( i = 0; i < bgNumExpForceParams && fx; i++ )
	{
		const expForceParam_t *p = &bgExpForceParams[i];
		if ( p->slot == slot && vis == &bgExpForceVisuals[p->visual] && ( !own || !Q_strncmp( p->name, "NICJK_", 6 ) ) )
		{
			CG_SwtorFx_Param( fx, p->name, p->name[0] == '@' ? p->value : BG_ExpForce_OneOf( p->value, seed ) );
		}
	}
}

/* there is no native effect for the slot: may one of the game stand in */
static qboolean StandsIn( const xfShown_t *s, int slot )
{
	if ( slot != EFV_IMPACT )
	{	// (Show draws the way of a projectile)
		return slot != EFV_PROJECTILE ? qtrue : qfalse;
	}
	if ( s->echo && s->vis->once[EFV_ARC] && Effect( s->vis, EFV_ARC ) )
	{	// the first one has it
		return qfalse;
	}
	if ( s->fx[EFV_PROJECTILE] && !s->vis->hostMoves )
	{	// it flew by itself and brings an impact of its own
		return qfalse;
	}
	// a visual that names none for the impact shows the hit with another one, if it can
	return ( s->vis->fx[slot][0] || !( s->fx[EFV_ARC] || ( There( s->target ) && Effect( s->vis, EFV_TARGET ) ) ) ) ? qtrue : qfalse;
}

/* what begins together with the effect of a slot, once for each cast */
static void PlayExtras( xfShown_t *s, int slot, const swfxAnchor_t *caster, const swfxAnchor_t *target, int time )
{
	int i;

	for ( i = 0; i < bgNumExpForceExtras; i++ )
	{
		const expForceExtra_t	*e = &bgExpForceExtras[i];
		const int				begin = time - s->vis->delay[slot] + e->delay;
		int						fx;

		if ( e->slot != slot || s->vis != &bgExpForceVisuals[e->visual] || ( e->onTarget && !target ) || !ExtraEffect( i ) )
		{
			continue;
		}
		fx = CG_SwtorFx_Play( ExtraEffect( i ), e->onTarget ? target : caster, e->onSelf ? caster : target, begin, s->seed );
		GiveParams( s->vis, e->slot, fx, s->seed, qtrue );
		if ( e->with )
		{
			int k;
			for ( k = 0; k < MAX_WITH && s->with[k]; k++ )
			{
			}
			if ( k < MAX_WITH )
			{
				s->with[k] = fx;
				s->withSlot[k] = slot;
				continue;
			}
		}
		LetPlay( fx, Q_min( Q_max( begin, cg.time ), cg.time + LONGEST ) + ( e->stop ? e->stop : LONGEST ) );
	}
}

static void Play( xfShown_t *s, int slot, const swfxAnchor_t *caster, const swfxAnchor_t *target, int time, const vec3_t at, const vec3_t dir )
{
	const int fx = Effect( s->vis, slot ), stop = s->vis->stop[slot];

	if ( !s->done[slot] )
	{
		PlayExtras( s, slot, caster, target, time );
	}
	s->done[slot] = qtrue;
	if ( fx )
	{
		const qboolean swap = s->vis->swap[slot] && target ? qtrue : qfalse;
		s->fx[slot] = CG_SwtorFx_Play( fx, swap && s->vis->swap[slot] == 1 ? target : caster, swap ? caster : target, time, s->seed );
		GiveParams( s->vis, slot, s->fx[slot], s->seed, qfalse );
		if ( stop || PlaysOut( slot ) )
		{
			LetPlay( s->fx[slot], Q_min( Q_max( time, cg.time ), cg.time + LONGEST ) + ( stop ? stop : LONGEST ) );
		}
	}
	else if ( StandsIn( s, slot ) && Fallback( s->vis, slot ) )
	{
		vec3_t org, way;
		VectorCopy( at, org );
		VectorCopy( dir, way );
		trap->FX_PlayEffectID( Fallback( s->vis, slot ), org, way, -1, -1, qfalse );
	}
}

static void StopWith( xfShown_t *s, int slot )
{
	int i;

	for ( i = 0; i < MAX_WITH; i++ )
	{
		if ( s->with[i] && s->withSlot[i] == slot )
		{
			CG_SwtorFx_Stop( s->with[i] );
			s->with[i] = 0;
		}
	}
}

static void Stop( xfShown_t *s, int slot )
{
	StopWith( s, slot );
	if ( s->fx[slot] )
	{
		CG_SwtorFx_Stop( s->fx[slot] );
		s->fx[slot] = 0;
	}
}

/* the state that it belongs to is over: one with a time of its own ends then */
static void Leaves( xfShown_t *s, int slot )
{
	if ( slot == EFV_CASTER )
	{	// (the warning is for the cast alone)
		Stop( s, EFV_MARK );
	}
	if ( s->vis->stop[slot] )
	{
		StopWith( s, slot );
		s->fx[slot] = 0;
		return;
	}
	Stop( s, slot );
}

/* ms from the end of the cast to this state, when nothing of what lies between was seen */
static int Missed( const xfShown_t *s, const expForceDef_t *d )
{
	int		ms = d->releaseMs;
	float	speed = d->releaseSpeed;

	if ( s->state <= EFS_CHANNEL || s->state == EFS_RELEASE )
	{
		return 0;
	}
	if ( d->kind == EFK_PROJECTILE && s->state != EFS_TRAVEL )
	{
		ms += d->flightMs;
		speed = d->flightMs ? 0 : d->speed;
	}
	if ( speed > 0 && There( s->caster ) && There( s->target ) )
	{
		ms += (int)( Distance( cg_entities[s->caster].lerpOrigin, cg_entities[s->target].lerpOrigin ) * 1000.0f / speed );
	}
	return ms;
}

static void NewState( xfShown_t *s, const entityState_t *es )
{
	const expForceDef_t *d = BG_ExpForce_Net( s->net );

	s->cutOff = ( es->eventParm == EFS_GONE && ( !s->left || s->state == EFS_RELEASE ) ) ? qtrue : qfalse;
	s->state = (expForceState_t)es->eventParm;
	s->first = es->otherEntityNum;
	s->placed = qfalse;
	s->caster = es->clientNum;
	s->target = es->otherEntityNum2;
	s->time = es->pos.trTime;
	s->length = es->pos.trDuration;
	s->blocked = ( es->torsoAnim & EXPFORCE_BLOCKED ) ? qtrue : qfalse;
	VectorCopy( es->pos.trBase, s->from );
	if ( s->state == EFS_TRAVEL )
	{	// (kept for the impact, which comes from there)
		VectorCopy( es->pos.trDelta, s->delta );
	}
	if ( !s->start )
	{
		s->start = s->time;
	}
	if ( !s->left && s->state >= EFS_CHANNEL && s->state != EFS_GONE )
	{
		s->left = s->time - ( d ? Missed( s, d ) : 0 );
	}
	if ( !s->hit && ( s->state == EFS_HIT || s->state == EFS_ACTIVE ) )
	{
		s->hit = s->time;
	}
	if ( s->state == EFS_ACTIVE )
	{
		s->lasts = s->length;
	}
	if ( !s->held && ( s->state == EFS_CHANNEL || s->state == EFS_ACTIVE ) )
	{
		s->held = s->time;
	}
	if ( s->caster == cg.snap->ps.clientNum && d && d->kind != EFK_CINEMATIC && s->state >= EFS_CHANNEL && s->state != EFS_GONE && !s->counted && !s->echo )
	{	// the cooldown runs from the effect on; the server's own count is what decides
		s->counted = qtrue;
		BG_ExpForce_SetCooldown( &cooldowns, s->net, s->time, BG_ExpForce_Scale( d->cooldownMs, cooldownScale ) );
		BG_ExpForce_Resets( &cooldowns, s->net, s->time );
		BG_ExpForce_SetGlobal( &cooldowns, s->time, BG_ExpForce_Scale( Q_max( globalMs, d->globalMs ), cooldownScale ) );
		ShareCooldowns();
	}
	if ( s->caster == cg.snap->ps.clientNum && d && s->state == EFS_GONE && s->length > 0 && !s->echo )
	{	// interrupted, and locked for so long
		BG_ExpForce_LockCooldown( &cooldowns, s->net, s->time, s->length );
		ShareCooldowns();
	}
}

/*
	its sounds
*/
/* the game's own, where the server leaves them to this client: once each, in place of G_Sound */
static void GameSound( xfShown_t *s, int num, int channel, const char *name )
{
	if ( name[0] && !Sings( s->vis ) )
	{
		const qboolean there = There( num );
		trap->S_StartSound( there ? NULL : s->from, there ? num : ENTITYNUM_WORLD, channel, trap->S_RegisterSound( name ) );
	}
}

static qboolean Wards( const expForceDef_t *d );

/* on himself a sound for the caster and the same one for the target are one */
static qboolean Twice( const xfShown_t *s, const expForceSound_t *e )
{
	int i;

	for ( i = 0; i < bgNumExpForceSounds && e->onTarget && s->target == s->caster; i++ )
	{
		const expForceSound_t *o = &bgExpForceSounds[i];
		if ( o->visual == e->visual && !o->onTarget && o->slot == e->slot && o->delay == e->delay && !strcmp( o->event, e->event ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/* an area strikes several times a second. An impact effect that is stopped after a time stays on the victim for that long: one, not one for each tick */
static qboolean Worn( const xfShown_t *s )
{
	const int stop = s->vis->stop[EFV_IMPACT];

	if ( !stop || ( s->vis->needsHit && s->blocked ) || !BG_ExpForce_Net( s->net )->areaMs || !There( s->target ) )
	{
		return qfalse;
	}
	if ( worn[s->target].vis == s->vis && cg.time >= worn[s->target].since && cg.time < worn[s->target].until )
	{
		return qtrue;
	}
	worn[s->target].vis = s->vis;
	worn[s->target].since = cg.time;
	worn[s->target].until = cg.time + stop;
	return qfalse;
}

/* those that SWTOR's record names, each played as there: by an effect that is nothing but one sound */
static void Sounds( xfShown_t *s )
{
	const int		vis = (int)( s->vis - bgExpForceVisuals );
	const qboolean	casting = ( s->state == EFS_CAST || s->state == EFS_CHANNEL ) ? qtrue : qfalse;
	const qboolean	ward = Wards( BG_ExpForce_Net( s->net ) );
	int				i, n = 0;

	for ( i = 0; i < bgNumExpForceSounds; i++ )
	{
		const expForceSound_t	*e = &bgExpForceSounds[i];
		const qboolean			goesOn = e->slot == EFV_RELEASE ? ( s->left && !s->hit && s->state != EFS_GONE ? qtrue : qfalse )
											: e->slot == EFV_TARGET ? ( s->held && s->state != EFS_GONE ? qtrue : qfalse ) : casting;
		const qboolean			his = e->slot == EFV_CASTER || e->slot == EFV_RELEASE ? qtrue : qfalse;
		const int				from = e->slot == EFV_CASTER ? s->start : e->slot == EFV_RELEASE ? s->left : e->slot == EFV_IMPACT || e->slot == EFV_ARC ? s->hit
													: e->slot == EFV_END ? ( s->state == EFS_GONE && s->lasted ? s->time : 0 ) : s->held;
		int						*fx, num, k = n;
		swfxAnchor_t			at;

		if ( e->visual != vis )
		{
			continue;
		}
		n++;
		fx = &s->sound[k];
		if ( ( e->slot == EFV_ARC ) != s->pulse && ( s->pulse || ward ) )
		{	// (those of a ward's arc are heard with each hit that it takes)
			continue;
		}
		if ( e->loop && !goesOn )
		{
			CG_SwtorFx_Kill( *fx );
			*fx = 0;
			continue;
		}
		if ( !from || ( his && s->echo ) || ( s->wears && e->slot == EFV_IMPACT ) || cg.time < from + e->delay || ( e->loop ? *fx != 0 : s->heard[k] ) || s->cutOff )
		{
			continue;
		}
		s->heard[k] = qtrue;
		if ( !Wears( s->vis ) || !Speaker() || Twice( s, e ) || ( !e->loop && ( cg.time > from + e->delay + STALE || ( e->slot == EFV_CASTER && !s->whole ) ) ) )
		{
			continue;
		}
		num = e->onTarget ? s->target : s->caster;
		if ( There( num ) )
		{
			AtEntity( &at, num );
		}
		else
		{
			AtPoint( &at, s->from, s->angles );
		}
		*fx = CG_SwtorFx_Play( speaker, &at, &at, e->loop ? cg.time : from + e->delay, s->seed );
		if ( *fx )
		{
			CG_SwtorFx_Param( *fx, "@audio", va( "%s,Stop_%s", e->event, e->event + 5 ) );		// (with an end it can be cut)
		}
	}
}

/* its sounds are nobody's any more: what has begun is heard out, unless the cast was broken off */
static void LeaveSounds( xfShown_t *s, qboolean cut )
{
	const int	vis = (int)( s->vis - bgExpForceVisuals );
	int			i, first = 0;

	while ( first < bgNumExpForceSounds && bgExpForceSounds[first].visual != vis )
	{
		first++;
	}
	for ( i = 0; i < EXPFORCE_SOUNDS; i++ )
	{
		if ( cut || ( s->sound[i] && bgExpForceSounds[first + i].loop ) )
		{
			CG_SwtorFx_Kill( s->sound[i] );
		}
		else
		{
			LetPlay( s->sound[i], cg.time + LONGEST );
		}
		s->sound[i] = 0;
	}
}

/* the caster's own camera, by the game's shake: SWTOR's strength is taken as that many units and degrees */
static void Shakes( xfShown_t *s )
{
	int i;

	if ( s->caster != cg.snap->ps.clientNum || s->echo || s->cutOff || cg_screenShake.integer < 2 || !Wears( s->vis ) )
	{	// (1: only explosions, as for the shots of the game's own weapons)
		return;
	}
	for ( i = 0; i < EXPFORCE_SHAKES && s->vis->shake[i].strength > 0; i++ )
	{
		const expForceShake_t	*k = &s->vis->shake[i];
		const int				from = k->slot == EFV_IMPACT ? 0 : k->slot == EFV_RELEASE ? s->left : s->whole ? s->start : 0;
		if ( from && !( s->shook & ( 1 << i ) ) && cg.time >= from + k->delay )
		{
			s->shook |= 1 << i;
			if ( cg.time <= from + k->delay + STALE )
			{
				CGCam_Shake( k->strength, k->ms );
			}
		}
	}
}

/* the camera of who is hit, with each hit */
static void ShakesHim( const xfShown_t *s )
{
	int i;

	if ( s->target != cg.snap->ps.clientNum || s->blocked || cg_screenShake.integer < 2 || !Wears( s->vis ) || cg.time > s->hit + STALE )
	{
		return;
	}
	for ( i = 0; i < EXPFORCE_SHAKES && s->vis->shake[i].strength > 0; i++ )
	{
		if ( s->vis->shake[i].slot == EFV_IMPACT )
		{
			CGCam_Shake( s->vis->shake[i].strength, s->vis->shake[i].ms );
		}
	}
}

/* where a flight ends on him: at the point that SWTOR's effects aim at */
static void AimPoint( int num, vec3_t at )
{
	matrix3_t axis;

	if ( !CG_SwtorFx_Bone( num, "VFX_Aim01", at, axis ) )
	{
		Chest( num, at );
	}
}

static qboolean StartPoint( const xfShown_t *s, vec3_t at )
{
	matrix3_t axis;
	return ( s->vis->startBone[0] && There( s->caster ) && CG_SwtorFx_Bone( s->caster, s->vis->startBone, at, axis ) ) ? qtrue : qfalse;
}

static xfFlight_t *FreeFlight( void )
{
	int i;

	for ( i = 0; i < MAX_FLIGHTS; i++ )
	{
		if ( !flights[i].fx )
		{
			return &flights[i];
		}
	}
	return NULL;
}

/* "flight arc": what goes from one side to the other in a given time, as the life that a hit takes and brings to the caster */
static void FlyArc( const xfShown_t *s )
{
	const int		fx = Effect( s->vis, EFV_ARC ), from = s->vis->swap[EFV_ARC] ? s->target : s->caster, to = s->vis->swap[EFV_ARC] ? s->caster : s->target;
	swfxAnchor_t	at;
	xfFlight_t		*f = FreeFlight();
	vec3_t			dir;

	if ( !fx || !f || s->blocked || from == to || !There( from ) || !There( to ) )
	{
		return;
	}
	AimPoint( from, f->from );
	AimPoint( to, f->to );
	VectorSubtract( f->to, f->from, dir );
	vectoangles( dir, dir );
	f->vis = s->vis;
	f->slot = EFV_ARC;
	f->target = to;
	f->seed = s->seed;
	f->start = s->time + s->vis->delay[EFV_ARC];
	f->length = s->vis->flight;
	AtPoint( &at, f->from, dir );
	f->fx = CG_SwtorFx_Play( fx, &at, &at, f->start, s->seed );
	GiveParams( s->vis, EFV_ARC, f->fx, s->seed, qfalse );
}

/* The power has hit already, its look only sets out: from here on it goes its own way. qfalse: it cannot be shown */
static qboolean FlyOut( xfShown_t *s )
{
	const int		fx = Effect( s->vis, EFV_PROJECTILE );
	swfxAnchor_t	at;
	xfFlight_t		*f = FreeFlight();
	vec3_t			dir;

	if ( !fx || !f || s->echo || !There( s->target ) || !StartPoint( s, f->from ) )
	{
		return qfalse;
	}
	AimPoint( s->target, f->to );
	VectorSubtract( f->to, f->from, dir );
	f->vis = s->vis;
	f->slot = EFV_PROJECTILE;
	f->target = s->target;
	f->seed = s->seed;
	f->start = s->time;
	f->length = (int)( VectorNormalize( dir ) * 1000.0f / s->vis->flies );
	vectoangles( dir, dir );
	AtPoint( &at, f->from, dir );
	f->fx = CG_SwtorFx_Play( fx, &at, &at, s->time, s->seed );
	GiveParams( s->vis, EFV_PROJECTILE, f->fx, s->seed, qfalse );
	return f->fx ? qtrue : qfalse;
}

static void Flights( void )
{
	int i, k;

	for ( i = 0; i < MAX_FLIGHTS; i++ )
	{
		xfFlight_t		*f = &flights[i];
		const int		age = cg.time - f->start;
		swfxAnchor_t	at;
		vec3_t			dir;

		if ( !f->fx )
		{
			continue;
		}
		if ( There( f->target ) )
		{
			AimPoint( f->target, f->to );
		}
		if ( age > -LONGEST && age < f->length )
		{	// (before its time it waits where it begins)
			VectorSubtract( f->to, f->from, dir );
			vectoangles( dir, at.angles );
			for ( k = 0; k < 3; k++ )
			{
				at.origin[k] = f->from[k] + ( f->to[k] - f->from[k] ) * Q_max( age, 0 ) / f->length;
			}
			at.entity = -1;
			CG_SwtorFx_Move( f->fx, qfalse, &at );
			CG_SwtorFx_Move( f->fx, qtrue, &at );
			continue;
		}
		CG_SwtorFx_Stop( f->fx );
		f->fx = 0;
		if ( f->slot == EFV_PROJECTILE && age >= 0 && age <= f->length + STALE && Effect( f->vis, EFV_IMPACT ) )
		{
			int fx;
			if ( There( f->target ) )
			{
				AtEntity( &at, f->target );
			}
			else
			{	// nobody there any more: it looks the way it flew
				VectorSubtract( f->to, f->from, dir );
				vectoangles( dir, dir );
				AtPoint( &at, f->to, dir );
			}
			fx = CG_SwtorFx_Play( Effect( f->vis, EFV_IMPACT ), &at, &at, f->start + f->length, f->seed );
			GiveParams( f->vis, EFV_IMPACT, fx, f->seed, qfalse );
			LetPlay( fx, cg.time + ( f->vis->stop[EFV_IMPACT] ? f->vis->stop[EFV_IMPACT] : LONGEST ) );
		}
	}
}

/* once: what goes off when the power leaves the hand */
static void Leave( xfShown_t *s, const swfxAnchor_t *caster, const vec3_t up )
{
	const int		wait = s->vis->delay[EFV_RELEASE], age = cg.time - s->left;
	swfxAnchor_t	to;

	if ( s->echo || s->done[EFV_RELEASE] || !s->left || age < wait || age > wait + STALE )
	{
		return;
	}
	if ( There( s->target ) )
	{
		AtEntity( &to, s->target );
	}
	else
	{
		AtPoint( &to, s->from, s->angles );
	}
	Play( s, EFV_RELEASE, caster, &to, s->left + wait, s->from, up );
}

/* May one that runs with the state start now: once, or anew with "again". played = from when on */
static qboolean Due( xfShown_t *s, int slot, int since )
{
	const int	from = since + s->vis->delay[slot], again = s->vis->again[slot];
	const int	latest = again && cg.time > from ? from + ( cg.time - from ) / again * again : from;

	if ( cg.time < from || ( s->done[slot] && ( !again || latest == s->played[slot] ) ) )
	{
		return qfalse;
	}
	LetPlay( s->fx[slot], cg.time + LONGEST );
	s->fx[slot] = 0;
	s->played[slot] = latest;
	return qtrue;
}

/* It hit: the wind-up ends, and what belongs to the hit is shown when it is not too old. dir: where it came from */
static qboolean Wards( const expForceDef_t *d )
{
	return ( d->resistMs || d->repelMs || d->reflectMs || d->mendMs ) ? qtrue : qfalse;
}

/* what is on the ground looks where he looked, but lies flat */
static void AtGround( swfxAnchor_t *a, const xfShown_t *s )
{
	vec3_t flat;

	VectorSet( flat, 0, s->angles[YAW], 0 );
	AtPoint( a, s->from, flat );
}

static void Arrive( xfShown_t *s, const swfxAnchor_t *caster, vec3_t at, vec3_t dir )
{
	swfxAnchor_t	target, first;
	vec3_t			up = { 0, 0, 1 };

	Leaves( s, EFV_CASTER );
	VectorScale( s->delta, -1, dir );
	if ( VectorNormalize( dir ) < 0.5f )
	{
		VectorCopy( up, dir );
	}
	VectorCopy( s->from, at );
	if ( There( s->target ) )
	{
		AtEntity( &target, s->target );
		Chest( s->target, at );
	}
	else
	{	// a wall: that is where one that flies by itself ends now, with its own impact
		AtPoint( &target, s->from, s->angles );
		CG_SwtorFx_Move( s->fx[EFV_PROJECTILE], qtrue, &target );
	}
	if ( s->vis->hostMoves )
	{
		Stop( s, EFV_PROJECTILE );
	}
	if ( cg.time - s->time > STALE )
	{
		return;
	}
	if ( Wards( BG_ExpForce_Net( s->net ) ) )
	{	// its arc is for each hit that it takes, and that is all of a pulse
		if ( s->pulse )
		{
			Play( s, EFV_ARC, caster, &target, s->time + s->vis->delay[EFV_ARC], at, dir );
			return;
		}
	}
	else if ( s->vis->flight )
	{
		if ( !( s->echo && s->vis->once[EFV_ARC] ) )
		{
			FlyArc( s );
		}
	}
	else if ( There( s->target ) && !( s->echo && s->vis->once[EFV_ARC] ) )
	{
		Play( s, EFV_ARC, caster, &target, s->time + s->vis->delay[EFV_ARC], at, dir );
	}
	first = target;
	if ( s->echo && s->vis->fromFirst && There( s->first ) )
	{
		AtEntity( &first, s->first );
	}
	if ( BG_ExpForce_Net( s->net )->cone > 0 && !s->echo )
	{	// (it hits nobody first: each victim has an entity of its own)
	}
	else if ( !( s->vis->needsHit && s->blocked ) && !( s->echo && s->vis->once[EFV_IMPACT] ) && !( s->vis->flies > 0 && FlyOut( s ) ) && !s->wears )
	{
		Play( s, EFV_IMPACT, &first, &target, s->time + s->vis->delay[EFV_IMPACT], at, dir );
	}
	if ( !s->vis->hostMoves )
	{	// its own impact plays out
		LetPlay( s->fx[EFV_PROJECTILE], cg.time + LONGEST );
		s->fx[EFV_PROJECTILE] = 0;
	}
}

static qboolean Lasting( const expForceDef_t *d )
{
	return ( d->stunMs || d->rootMs || d->slowMs || d->overMs || d->shieldMs || Wards( d ) ) ? qtrue : qfalse;
}

/* the last tick of what burns him falls on its end: his effect starts once more, and what is on him plays out */
static void LastTick( xfShown_t *s, const expForceDef_t *d )
{
	const int		again = s->vis->again[EFV_TARGET], from = s->hit + s->vis->delay[EFV_TARGET], end = s->hit + s->lasts;
	swfxAnchor_t	target;
	vec3_t			at, up = { 0, 0, 1 };

	if ( d->overMs <= 0 || !again || !s->lasted || s->time < end || end <= s->played[EFV_TARGET] || end < from || ( end - from ) % again
		|| cg.time - s->time > STALE || !There( s->target ) || ( cg_entities[s->target].currentState.eFlags & EF_DEAD ) )
	{
		return;
	}
	LetPlay( s->fx[EFV_TARGET], cg.time + LONGEST );
	s->fx[EFV_TARGET] = 0;
	AtEntity( &target, s->target );
	Chest( s->target, at );
	Play( s, EFV_TARGET, &target, &target, end, at, up );
	if ( !s->vis->stop[EFV_TARGET] )
	{
		LetPlay( s->fx[EFV_TARGET], cg.time + LONGEST );
	}
	s->fx[EFV_TARGET] = 0;
}

/* what the state asks for, in every frame */
static void Show( xfShown_t *s )
{
	const expForceDef_t	*d = BG_ExpForce_Net( s->net );
	swfxAnchor_t		caster, target;
	vec3_t				at, end, dir, up = { 0, 0, 1 };

	if ( !d )
	{
		return;
	}
	if ( There( s->caster ) )
	{
		AtEntity( &caster, s->caster );
	}
	else
	{
		AtPoint( &caster, s->from, s->angles );
	}
	if ( s->state >= EFS_CHANNEL && s->state != EFS_GONE )
	{
		Leave( s, &caster, up );
	}
	if ( s->hit && !s->arrived )
	{
		s->arrived = qtrue;
		s->wears = Worn( s );
		ShakesHim( s );
	}
	Sounds( s );
	Shakes( s );
	switch ( s->state )
	{
	case EFS_CAST:
	case EFS_CHANNEL:
		if ( There( s->target ) )
		{
			AtEntity( &target, s->target );
		}
		else if ( d->target == EFT_GROUND )
		{
			AtGround( &target, s );
			if ( s->state == EFS_CHANNEL && Due( s, EFV_TARGET, s->time ) )
			{
				Play( s, EFV_TARGET, &target, &target, s->played[EFV_TARGET], s->from, up );
			}
		}
		else
		{
			vec3_t forward;
			AngleVectors( s->angles, forward, NULL, NULL );
			VectorMA( s->from, 256, forward, end );
			AtPoint( &target, end, s->angles );
		}
		if ( s->state == EFS_CAST && Effect( s->vis, EFV_MARK ) && ( d->target == EFT_GROUND || There( s->caster ) ) && Due( s, EFV_MARK, s->start ) )
		{	// where it will strike: the place on the ground, or round him
			const swfxAnchor_t *place = d->target == EFT_GROUND ? &target : &caster;
			Play( s, EFV_MARK, place, place, s->played[EFV_MARK], s->from, up );
		}
		if ( There( s->caster ) && Due( s, EFV_CASTER, s->start ) )
		{
			Chest( s->caster, at );
			Play( s, EFV_CASTER, &caster, &target, s->played[EFV_CASTER], at, up );
		}
		if ( s->state == EFS_CHANNEL && There( s->target ) && Due( s, EFV_TARGET, s->time ) )
		{
			Chest( s->target, at );
			Play( s, EFV_TARGET, &target, &target, s->played[EFV_TARGET], at, up );
		}
		break;
	case EFS_RELEASE:
		Leaves( s, EFV_CASTER );
		break;
	case EFS_TRAVEL:
		Leaves( s, EFV_CASTER );
		if ( !s->placed )
		{
			s->placed = qtrue;
			if ( s->length > 0 && StartPoint( s, at ) )
			{	// the server has a point beside his eye. The end stays
				VectorMA( s->from, s->length * 0.001f, s->delta, end );
				VectorCopy( at, s->from );
				VectorSubtract( end, at, s->delta );
				VectorScale( s->delta, 1000.0f / s->length, s->delta );
			}
		}
		Path( s, at, end );
		VectorSubtract( end, s->from, dir );
		VectorNormalize( dir );
		if ( There( s->target ) )
		{
			AtEntity( &target, s->target );
		}
		else
		{
			AtPoint( &target, end, s->angles );
		}
		if ( s->vis->hostMoves )
		{
			vectoangles( dir, caster.angles );
			AtPoint( &caster, at, caster.angles );
		}
		if ( Due( s, EFV_PROJECTILE, s->time - s->vis->delay[EFV_PROJECTILE] ) )
		{
			Play( s, EFV_PROJECTILE, &caster, s->vis->hostMoves == 2 ? &caster : &target, s->played[EFV_PROJECTILE], at, dir );
		}
		else if ( s->vis->hostMoves && s->fx[EFV_PROJECTILE] )
		{
			CG_SwtorFx_Move( s->fx[EFV_PROJECTILE], qfalse, &caster );
			if ( s->vis->hostMoves == 2 )
			{
				CG_SwtorFx_Move( s->fx[EFV_PROJECTILE], qtrue, &caster );
			}
		}
		if ( !s->fx[EFV_PROJECTILE] && Fallback( s->vis, EFV_PROJECTILE ) && cg.time >= s->nextShot && cg.time < s->time + s->length )
		{	// as the game's own missiles: started again and again along the way
			s->nextShot = cg.time + 16;
			trap->FX_PlayEffectID( Fallback( s->vis, EFV_PROJECTILE ), at, dir, -1, -1, qfalse );
		}
		break;
	case EFS_HIT:
		if ( s->stopAt )
		{
			break;
		}
		// one that flies by itself may still be a frame away: it ends with its own impact
		s->stopAt = cg.time + STALE + 1;
		Stop( s, EFV_TARGET );
		Arrive( s, &caster, at, dir );
		if ( There( s->target ) && cg.time - s->time <= STALE && !Lasting( d ) )
		{	// (what would stay on him did not take hold)
			AtEntity( &target, s->target );
			Play( s, EFV_TARGET, &target, &target, s->time + s->vis->delay[EFV_TARGET], at, dir );
		}
		break;
	case EFS_ACTIVE:
		if ( !s->lasted )
		{
			s->lasted = qtrue;
			s->seen = cg.time;
			Arrive( s, &caster, at, dir );
		}
		if ( cg.time - s->time > STALE )
		{
			Stop( s, EFV_PROJECTILE );
		}
		if ( d->target == EFT_GROUND )
		{
			if ( Due( s, EFV_TARGET, s->time ) )
			{
				AtGround( &target, s );
				Play( s, EFV_TARGET, &target, &target, s->played[EFV_TARGET], s->from, up );
			}
		}
		else if ( There( s->target ) )
		{
			s->seen = cg.time;
			if ( Due( s, EFV_TARGET, s->time ) )
			{
				AtEntity( &target, s->target );
				Chest( s->target, at );
				Play( s, EFV_TARGET, &target, &target, s->played[EFV_TARGET], at, up );
			}
		}
		else if ( s->done[EFV_TARGET] && cg.time - s->seen > STALE )
		{	// out of sight: it starts again when he comes back
			Stop( s, EFV_TARGET );
			s->done[EFV_TARGET] = qfalse;
		}
		break;
	case EFS_GONE:
		if ( s->stopAt )
		{
			break;
		}
		s->stopAt = cg.time + 1;
		if ( s->cutOff )
		{
			LeaveSounds( s, qtrue );
			Stop( s, EFV_CASTER );
			Stop( s, EFV_RELEASE );
		}
		Leaves( s, EFV_CASTER );
		LastTick( s, d );
		Stop( s, EFV_TARGET );
		Stop( s, EFV_PROJECTILE );
		if ( d->kind == EFK_CHANNEL )
		{
			Stop( s, EFV_RELEASE );
		}
		if ( cg.time - s->time > STALE )
		{
			break;
		}
		if ( There( s->target ) )
		{
			AtEntity( &target, s->target );
		}
		else
		{
			AtPoint( &target, s->from, s->angles );
		}
		if ( d->target == EFT_GROUND && ( s->lasted || s->held ) )
		{
			AtGround( &target, s );
			Play( s, EFV_END, &target, &target, s->time, s->from, up );
		}
		else if ( s->lasted && There( s->target ) )
		{	// it was on him
			Chest( s->target, at );
			Play( s, EFV_END, &target, &target, s->time, at, up );
		}
		else if ( ( s->held || s->done[EFV_CASTER] ) && There( s->caster ) )
		{
			Chest( s->caster, at );
			Play( s, EFV_END, &caster, &target, s->time, at, up );
		}
		break;
	default:
		break;
	}
}

/* from CG_AddCEntity: the entity of a cast */
void CG_ExpForceCarrier( const centity_t *cent )
{
	const entityState_t	*es = &cent->currentState;
	const expForceDef_t	*d = on ? BG_ExpForce_Net( es->weapon ) : NULL;
	xfShown_t			*s = NULL, *freeOne = NULL;
	int					i, hits = es->generic1 & 255;
	qboolean			anew = qfalse;

	if ( !d || !cg.snap )
	{
		return;
	}
	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		if ( !shown[i].used )
		{
			freeOne = &shown[i];
		}
		else if ( !shown[i].gone && shown[i].carrier == es->number )
		{
			if ( shown[i].seq == es->modelindex )
			{
				s = &shown[i];
			}
			else
			{	// the same slot, another cast
				shown[i].gone = qtrue;
				if ( !shown[i].stopAt )
				{
					shown[i].stopAt = cg.time;
				}
			}
		}
	}
	if ( !s )
	{
		const expForceVisual_t *v = BG_ExpForce_Visual( d->visual );
		if ( !freeOne || !v )
		{
			return;
		}
		s = freeOne;
		memset( s, 0, sizeof( *s ) );
		s->used = qtrue;
		s->carrier = es->number;
		s->seq = es->modelindex;
		s->net = es->weapon;
		s->vis = v;
		s->seed = es->apos.trTime;
		s->echo = ( es->torsoAnim & EXPFORCE_ECHO ) ? qtrue : qfalse;
		s->pulse = ( es->torsoAnim & EXPFORCE_PULSE ) ? qtrue : qfalse;
		VectorCopy( es->apos.trBase, s->angles );
		anew = ( cg.time - es->pos.trTime <= STALE ) ? qtrue : qfalse;
		s->whole = ( anew && ( es->eventParm == EFS_CAST || !d->castMs ) ) ? qtrue : qfalse;
		s->hits = anew ? 0 : hits;
	}
	s->frame = frame;
	if ( s->state != (expForceState_t)es->eventParm || s->time != es->pos.trTime )
	{
		NewState( s, es );
	}
	if ( anew && s->whole && !s->echo && s->caster != ENTITYNUM_NONE )
	{
		GameSound( s, s->caster, CHAN_BODY, d->soundStart );
	}
	if ( hits != s->hits )
	{
		s->hits = hits;
		if ( d->power == FP_LIGHTNING && !d->shield && There( s->target ) && Wears( s->vis ) )
		{	// (only these have the shell from us. That of the game's own Lightning stays)
			hitShown[s->target] = cg.time;
		}
		GameSound( s, s->target, d->shield ? CHAN_ITEM : CHAN_BODY, d->shield ? "sound/weapons/force/protecthit" : d->soundHit );
	}
}

/*
	the look of the game's own lightning and drain
*/
static qboolean Figure( int num )
{
	const entityState_t *es = &cg_entities[num].currentState;
	return ( num < ENTITYNUM_WORLD && There( num ) && ( es->eType == ET_PLAYER || es->eType == ET_NPC ) && !( es->eFlags & EF_DEAD ) ) ? qtrue : qfalse;
}

/* the nearest figure in reach of the powers of level 3 */
static int InCone( int own, const vec3_t from, const vec3_t forward, float reach )
{
	int		i, best = -1;
	float	nearest = reach;

	for ( i = -1; i < cg.snap->numEntities; i++ )
	{
		const int	num = i < 0 ? cg.snap->ps.clientNum : cg.snap->entities[i].number;
		vec3_t		way;
		float		dist;
		trace_t		tr;

		if ( num == own || !Figure( num ) )
		{
			continue;
		}
		VectorSubtract( cg_entities[num].lerpOrigin, from, way );
		way[2] += 8;
		dist = VectorNormalize( way );
		if ( dist >= nearest || DotProduct( way, forward ) < 0.5f )
		{
			continue;
		}
		CG_Trace( &tr, from, NULL, NULL, cg_entities[num].lerpOrigin, own, MASK_SHOT );
		if ( tr.fraction == 1 || tr.entityNum == num )
		{
			nearest = dist;
			best = num;
		}
	}
	return best;
}

/* The game sends no target, it goes where he looks: the same places, for the look only. -1 and a point = nobody is there */
static int LookTarget( const centity_t *cent, qboolean drain, qboolean wide, vec3_t end, vec3_t angles )
{
	const int	own = cent->currentState.number;
	const float	reach = !wide ? LINE_REACH : drain ? DRAIN_REACH : LIGHTNING_REACH;
	vec3_t		from, forward;
	trace_t		tr;
	int			num;

	VectorCopy( own == cg.snap->ps.clientNum ? cg.predictedPlayerState.viewangles : cent->lerpAngles, angles );
	AngleVectors( angles, forward, NULL, NULL );
	VectorCopy( cent->lerpOrigin, from );
	from[2] += 24;
	if ( wide && ( num = InCone( own, from, forward, reach ) ) >= 0 )
	{
		return num;
	}
	VectorMA( from, reach, forward, end );
	CG_Trace( &tr, from, NULL, NULL, end, own, MASK_SHOT );
	VectorCopy( tr.endpos, end );
	return !wide && Figure( tr.entityNum ) ? tr.entityNum : -1;
}

static void StopCosmetic( xfCosmetic_t *c, int first )
{
	int i;

	for ( i = first; i < CF_NUM; i++ )
	{
		CG_SwtorFx_Stop( c->fx[i] );
		c->fx[i] = 0;
	}
}

static void EndCosmetic( xfCosmetic_t *c )
{
	const qboolean	played = c->fx[CF_CASTER] || c->fx[CF_ARC] ? qtrue : qfalse;
	swfxAnchor_t	at;

	StopCosmetic( c, 0 );
	if ( played && Figure( c->entity ) )
	{
		AtEntity( &at, c->entity );
		LetPlay( CG_SwtorFx_Play( Effect( c->vis, EFV_END ), &at, &c->to, cg.time, c->start ), cg.time + ( c->vis->stop[EFV_END] ? c->vis->stop[EFV_END] : LONGEST ) );
	}
	c->vis = NULL;
}

static int PlayCosmetic( const xfCosmetic_t *c, int slot, const swfxAnchor_t *caster, const swfxAnchor_t *target, int time )
{
	const int	*swap = &c->vis->swap[slot];
	const int	fx = CG_SwtorFx_Play( Effect( c->vis, slot ), *swap ? target : caster, *swap ? caster : target, time, c->start );

	GiveParams( c->vis, slot, fx, c->start, qfalse );
	return fx;
}

/* in every frame of the power: true while its look is drawn. The visual's delay does not count here, the game's damage begins at once */
static qboolean Cosmetic( const centity_t *cent, const expForceVisual_t *v, qboolean drain, qboolean wide )
{
	const int		num = cent->currentState.number;
	xfCosmetic_t	*c = NULL;
	swfxAnchor_t	caster, target;
	vec3_t			end, angles;
	int				i, victim, first;

	victim = LookTarget( cent, drain, wide, end, angles );
	if ( drain && victim < 0 )
	{	// it takes from nobody
		return qfalse;
	}
	for ( i = 0; i < MAX_COSMETIC; i++ )
	{
		if ( !cosmetic[i].vis )
		{
			c = &cosmetic[i];
		}
		else if ( cosmetic[i].entity == num && cosmetic[i].vis == v )
		{
			c = &cosmetic[i];
			break;
		}
	}
	if ( !c )
	{
		return qfalse;
	}
	if ( !c->vis || c->start > cg.time )
	{	// (later than now: a demo went back)
		StopCosmetic( c, 0 );
		memset( c, 0, sizeof( *c ) );
		c->vis = v;
		c->entity = num;
		c->start = cg.time;
	}
	c->frame = frame;
	AtEntity( &caster, num );
	if ( victim >= 0 )
	{
		AtEntity( &target, victim );
	}
	else
	{
		AtPoint( &target, end, angles );
	}
	c->to = target;
	if ( !c->fx[CF_CASTER] )
	{
		c->fx[CF_CASTER] = PlayCosmetic( c, EFV_CASTER, &caster, &target, c->start );
	}
	else
	{
		CG_SwtorFx_Move( c->fx[CF_CASTER], v->swap[EFV_CASTER] ? qfalse : qtrue, &target );
	}
	if ( c->on != victim )
	{
		StopCosmetic( c, CF_TARGET );
		c->on = victim;
	}
	if ( !c->fx[CF_ARC] && victim >= 0 )
	{
		c->fx[CF_ARC] = PlayCosmetic( c, EFV_ARC, &caster, &target, cg.time );
	}
	first = Effect( v, EFV_CASTER ) ? CF_CASTER : CF_ARC;
	if ( c->fx[first] && !c->fx[CF_TARGET] && victim >= 0 )
	{
		c->fx[CF_TARGET] = PlayCosmetic( c, EFV_TARGET, &target, &target, cg.time );
	}
	return CG_SwtorFx_Alive( c->fx[first] );		// (all places can be taken)
}

/* from CG_Player: the hit that he has just had shows SWTOR's look on him, the game's electric shell is no part of that */
qboolean CG_ExpForce_ShowsHit( int entity )
{
	const int since = cg.time - hitShown[entity];
	return ( on && native && hitShown[entity] && since >= 0 && since <= SHELL ) ? qtrue : qfalse;
}

/* Lightning or Drain in the set that he wants; his own set has only what he wrote into it, the rest is the shipped one */
static const expForceVisual_t *CosmeticVisual( int power )
{
	const char *name = cg_swtorForceVisuals.integer == 2 ? BG_ExpForce_Cosmetic( "custom", power ) : "";
	return BG_ExpForce_Visual( name[0] ? name : BG_ExpForce_Cosmetic( "default", power ) );
}

/* from CG_Player: is his lightning drawn as the game does it, or is it one of ours */
qboolean CG_ExpForceStock( const centity_t *cent )
{
	const entityState_t	*es = &cent->currentState;
	int					i;

	if ( ( !on && !cg_swtorForceVisuals.integer ) || es->NPC_class == CLASS_VEHICLE || !cg.snap )
	{
		return qtrue;
	}
	for ( i = 0; on && i < cg.snap->numEntities + ( cg.nextSnap ? cg.nextSnap->numEntities : 0 ); i++ )
	{	// (looked up here: he is drawn before the entity of his cast. His own beam is predicted, so it comes before the cast is known to have
		// reached that far, and it can outlast it by a frame: then the game's beam would shoot through the target for a moment)
		const entityState_t	*c = i < cg.snap->numEntities ? &cg.snap->entities[i] : &cg.nextSnap->entities[i - cg.snap->numEntities];
		if ( c->eType == ET_INVISIBLE && c->modelindex2 == EXPFORCE_CARRIER && c->clientNum == es->number )
		{
			const expForceDef_t		*d = BG_ExpForce_Net( c->weapon );
			const expForceVisual_t	*v = d ? BG_ExpForce_Visual( d->visual ) : NULL;
			int						k;
			for ( k = 0; k < MAX_SHOWN; k++ )
			{
				const xfShown_t *s = &shown[k];
				if ( s->used && !s->gone && s->carrier == c->number && s->seq == c->modelindex && s->done[EFV_CASTER] && !s->fx[EFV_CASTER] )
				{	// it could not be played
					return qtrue;
				}
			}
			return v && ( Effect( v, EFV_CASTER ) || Effect( v, EFV_ARC ) || Effect( v, EFV_RELEASE ) ) ? qfalse : qtrue;
		}
	}
	if ( cg_swtorForceVisuals.integer && !( cgs.serverMod == SVMOD_JAPLUS && ( es->eFlags & EF_JAPLUS_FLAMETHROWER ) ) )
	{
		const qboolean			drain = es->activeForcePass > FORCE_LEVEL_3 ? qtrue : qfalse;
		const expForceVisual_t	*v;
		if ( !loaded )
		{
			dirty = qtrue;
			return qtrue;
		}
		v = CosmeticVisual( drain ? EFC_DRAIN : EFC_LIGHTNING );
		if ( v && ( Effect( v, EFV_CASTER ) || Effect( v, EFV_ARC ) ) )
		{
			return Cosmetic( cent, v, drain, ( es->activeForcePass - ( drain ? FORCE_LEVEL_3 : 0 ) >= FORCE_LEVEL_3 ) ? qtrue : qfalse ) ? qfalse : qtrue;
		}
	}
	return qtrue;
}

/* An archived cvar that changes makes the engine write its config file: not in the middle of a fight, but when a menu or the console is
   open, he is dead or the map is over */
static void KeepChoice( void )
{
	if ( selectedNew && ( trap->Key_GetCatcher() || cg.snap->ps.stats[STAT_HEALTH] <= 0 || cg.snap->ps.pm_type == PM_INTERMISSION ) )
	{
		selectedNew = qfalse;
		trap->Cvar_Set( "cg_expandedForceSelected", selectedName );
	}
}

/*
	every frame, after the entities
*/
/* he parried, or his blow was parried: the server counts it from the same moves (ExpForce_Tick) */
static int parriedAt, parriedOf = -1, parriedMove;

qboolean CG_ExpForce_Parried( int ms )
{
	return parriedAt && cg.snap && cg.snap->serverTime - parriedAt <= ms && cg.snap->serverTime >= parriedAt ? qtrue : qfalse;
}

static void WatchParries( const playerState_t *ps )
{
	const int move = ps->saberMove;

	if ( parriedOf != ps->clientNum )
	{
		parriedOf = ps->clientNum;
		parriedAt = 0;
	}
	else if ( move != parriedMove && ( PM_SaberInParry( move ) || PM_SaberInKnockaway( move ) || PM_SaberInReflect( move )
		|| PM_SaberInBounce( move ) || PM_SaberInDeflect( move ) ) )
	{
		parriedAt = cg.snap->serverTime;
	}
	parriedMove = move;
}

void CG_ExpForceFrame( void )
{
	int i, k;

	if ( dirty )
	{
		Load();
	}
	if ( !loaded || !cg.snap )
	{
		return;
	}
	if ( cooldownsOf != cg.snap->ps.clientNum )
	{
		cooldownsOf = cg.snap->ps.clientNum;
		ForgetCooldowns();
	}
	KeepCooldowns();
	WatchParries( &cg.snap->ps );
	KeepNative();
	numThrows = 0;
	if ( on )
	{	// before the effects look for his hands
		const snapshot_t *own = cg.nextSnap && !cg.nextFrameTeleport && !cg.thisFrameTeleport ? cg.nextSnap : cg.snap;
		Throws( cg.snap );
		AwayHeld( cg.snap );
		Poses( cg.snap, qfalse );
		Poses( own, qtrue );
		CG_SwtorCast_Frame( cg.snap, own );
	}
	else
	{
		CG_SwtorCast_Frame( NULL, NULL );
	}
	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		xfShown_t *s = &shown[i];

		if ( !s->used )
		{
			continue;
		}
		if ( s->frame != frame && !s->gone )
		{
			s->gone = qtrue;
			if ( !s->stopAt )
			{	// out of sight, or cut off
				s->stopAt = cg.time;
			}
		}
		if ( s->stopAt > cg.time + STALE + 1 )
		{	// a demo went back
			s->stopAt = cg.time;
		}
		// Force Leech and Serenity return to the caster 400 ms after the hit,
		// just as the carrier expires. Finish a pending release during the
		// existing hit grace period. Never finish a cancelled or unseen hit.
		if ( !s->gone || ( s->state == EFS_HIT && s->arrived && s->left && !s->echo
			&& !s->done[EFV_RELEASE] && s->vis->delay[EFV_RELEASE] > 0
			&& cg.time >= s->left + s->vis->delay[EFV_RELEASE] ) )
		{
			Show( s );
		}
		if ( s->stopAt && cg.time >= s->stopAt && s->gone )
		{
			for ( k = 0; k < EFV_NUM; k++ )
			{
				if ( !PlaysOut( k ) )
				{	// (cut off in the middle of the cast: all of it)
					if ( s->left )
					{
						Leaves( s, k );
					}
					Stop( s, k );
				}
				StopWith( s, k );
			}
			LeaveSounds( s, s->left && s->state != EFS_CHANNEL ? qfalse : qtrue );
			s->used = qfalse;
		}
	}
	for ( i = 0; i < MAX_COSMETIC; i++ )
	{
		if ( cosmetic[i].vis && cosmetic[i].frame != frame )
		{
			EndCosmetic( &cosmetic[i] );
		}
	}
	Flights();
	StopLoose();
	frame++;
	CG_ExpForce_WheelFrame();
	KeepChoice();
}

/* map_restart: the effects are gone already (CG_SwtorFx_Reset) */
void CG_ExpForceReset( void )
{
	if ( numStatus ) trap->Cvar_Set( "cg_expforceStatusCache", "" );
	numStatus = 0;
	memset( selfStatus, 0, sizeof( selfStatus ) );
	CG_SwtorCast_Reset();
	memset( away, 0, sizeof( away ) );
	numThrows = 0;
	memset( shown, 0, sizeof( shown ) );
	memset( poses, 0, sizeof( poses ) );
	memset( hands, 0, sizeof( hands ) );
	memset( cosmetic, 0, sizeof( cosmetic ) );
	memset( loose, 0, sizeof( loose ) );
	memset( flights, 0, sizeof( flights ) );
	memset( hitShown, 0, sizeof( hitShown ) );
	memset( worn, 0, sizeof( worn ) );
	ForgetCooldowns();
	CG_ExpForce_CloseWheel();
}

/*
	the selection and its line on the screen
*/
void CG_ExpForce_Choose( int net )
{
	if ( CG_ExpForce_Order( net ) < 0 )
	{
		return;
	}
	selected = net;
	if ( strcmp( selectedName, BG_ExpForce_NetName( net ) ) )
	{
		Q_strncpyz( selectedName, BG_ExpForce_NetName( net ), sizeof( selectedName ) );
		selectedNew = qtrue;
	}
}

static void Select( int way )
{
	int net, best = 0, first = 0;

	if ( !on )
	{
		trap->Print( "This server has no expanded Force powers\n" );
		return;
	}
	if ( CG_ExpForce_WheelTurn( way ) )
	{
		return;
	}
	for ( net = 1; net <= BG_ExpForce_Count(); net++ )
	{
		const int o = CG_ExpForce_Order( net );
		if ( o < 0 )
		{
			continue;
		}
		if ( !first || ( o - CG_ExpForce_Order( first ) ) * way < 0 )
		{	// where it begins again
			first = net;
		}
		if ( selected && ( o - CG_ExpForce_Order( selected ) ) * way > 0 && ( !best || ( o - CG_ExpForce_Order( best ) ) * way < 0 ) )
		{
			best = net;
		}
	}
	CG_ExpForce_Choose( best ? best : first );
}

void CG_NextExpandedForce_f( void )
{
	Select( 1 );
}

void CG_PrevExpandedForce_f( void )
{
	Select( -1 );
}

/* the key's number and time go on to the engine's command, it watches the key */
void CG_ExpandedForceDown_f( void )
{
	if ( on && BG_ExpForce_NetName( selected )[0] )
	{
		trap->SendConsoleCommand( va( "+expandedforce %s %d\n", BG_ExpForce_NetName( selected ), atoi( CG_Argv( 1 ) ) ) );
	}
}

void CG_ExpandedForceUp_f( void )
{
	trap->SendConsoleCommand( "-expandedforce\n" );
}

/* One picture for a power: its "icon", or gfx/expforce/<its name>, or a square in the colour of its category with two letters. The menus
   have the same (ui_expforce.c) */
static void DrawPowerIcon( int net, float x, float y, float size, float alpha, float left, float right, qboolean timer )
{
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	const float			w = size * cgs.widthRatioCoef, edge = cgs.widthRatioCoef;
	float				scale = size * 0.028f, width = w, height = size;
	vec4_t				back = { 0, 0, 0, 0 }, rim = { 1, 1, 1, 0 }, white = { 1, 1, 1, 0 };
	char				two[3];

	if ( net < 1 || net > MAX_EXPFORCE )
	{
		return;
	}
	if ( icons[net] < 0 )
	{
		icons[net] = d && d->icon[0] ? trap->R_RegisterShaderNoMip( d->icon ) : 0;
		if ( !icons[net] && BG_ExpForce_NetName( net )[0] )
		{
			icons[net] = trap->R_RegisterShaderNoMip( va( EXPFORCE_ICONS "/%s", BG_ExpForce_NetName( net ) ) );
		}
	}
	rim[3] = white[3] = alpha;
	if ( icons[net] )
	{
		trap->R_SetColor( white );
		CG_DrawPic( x, y, w, size, icons[net] );
		trap->R_SetColor( NULL );
		return;
	}
	BG_ExpForce_Square( d, BG_ExpForce_NetName( net ), back, rim, two );
	back[3] *= alpha;
	CG_FillRect( x, y, w, size, back );
	CG_FillRect( x, y, w, 1, rim );
	CG_FillRect( x, y + size - 1, w, 1, rim );
	CG_FillRect( x, y, edge, size, rim );
	CG_FillRect( x + w - edge, y, edge, size, rim );
	// With no icon pack, keep the initials out of the status badge and timer.
	if ( timer || left || right )
	{
		const float textWidth = CG_Text_Width( two, scale, FONT_SMALL );
		const float textHeight = CG_Text_Height( two, scale, FONT_SMALL );
		width -= left + right + 2 * edge;
		if ( timer ) height -= CG_Text_Height( "0", size * 0.016f, FONT_SMALL ) + 3;
		if ( width <= 0 || height <= 0 ) return;
		x += left + edge;
		if ( textWidth > width ) scale *= width / textWidth;
		if ( textHeight > height ) scale = Q_min( scale, size * 0.028f * height / textHeight );
	}
	CG_Text_Paint( x + ( width - CG_Text_Width( two, scale, FONT_SMALL ) ) * 0.5f, y + ( height - CG_Text_Height( two, scale, FONT_SMALL ) ) * 0.5f, scale, white,
		two, 0, 0, 0, FONT_SMALL );
}

void CG_ExpForce_Icon( int net, float x, float y, float size, float alpha )
{
	DrawPowerIcon( net, x, y, size, alpha, 0, 0, qfalse );
}

static void DrawLine( void )
{
	const expForceDef_t	*d = BG_ExpForce_Net( selected ), *cast;
	vec4_t				back = { 0, 0, 0, 0.4f }, bar = { 0.75f, 0.35f, 0.95f, 0.8f }, wait = { 0.6f, 0.6f, 0.6f, 1 }, ready = { 1, 1, 1, 1 };
	char				text[EXPFORCE_ID + 24];
	int					i, left, net;

	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		const xfShown_t *s = &shown[i];
		if ( s->used && !s->gone && s->caster == cg.snap->ps.clientNum && ( s->state == EFS_CAST || s->state == EFS_CHANNEL ) && s->length > 0
			&& ( cast = BG_ExpForce_Net( s->net ) ) != NULL && cast->kind != EFK_CINEMATIC )
		{
			const float f = Com_Clamp( 0, 1, (float)( cg.time - s->time ) / s->length );
			CG_FillRect( 260, 412, 120, 5, back );
			CG_FillRect( 260, 412, 120 * ( s->state != EFS_CHANNEL ? f : cast->hold ? 1 : 1 - f ), 5, bar );
			d = cast;
			break;
		}
	}
	if ( !d )
	{
		return;
	}
	net = BG_ExpForce_NetByName( d->id );
	left = CG_ExpForce_CooldownLeft( net );
	Q_strncpyz( text, d->name, sizeof( text ) );
	if ( left > 0 )
	{
		Q_strcat( text, sizeof( text ), va( "  %.1f", left * 0.001f ) );
	}
	else if ( CG_ExpForce_Uses( net ) >= 0 )
	{
		Q_strcat( text, sizeof( text ), va( " (%d)", CG_ExpForce_Uses( net ) ) );
	}
	CG_Text_Paint( 320 - CG_Text_Width( text, 0.5f, FONT_SMALL ) * 0.5f, 398, 0.5f, left > 0 ? wait : ready, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
}

void CG_DrawExpandedForce( void )
{
	if ( !on || !cg.snap || cg.snap->ps.stats[STAT_HEALTH] <= 0 )
	{
		return;
	}
	if ( cg_expandedForceHud.integer )
	{
		DrawLine();
	}
	CG_ExpForce_DrawExtras();
	DrawSelfStatus();
}
