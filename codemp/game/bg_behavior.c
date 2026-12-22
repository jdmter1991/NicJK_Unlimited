/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code, based on OpenJK.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

/*
NicJK animation system: behaviors - SWTOR's way (its action manager, /anim/humanoid/am_humanoid.xml: inputs, masks,
actions; its locomotion networks: states by speed and the inputs).

A behavior says what a body plays, chosen from how it moves - like a game's behavior graph: states, each with the
conditions it holds under and the animations it plays (by name: SWTOR's), transitions between states that play an
animation of their own, and fidgets (now and then another idle). Shared by the server and the client (both read the
same files: the same choice). It belongs to an animation set: models/players/<its folder>/behavior.beh beside its
animation.cfg, else the built-in one below (the same form - a model's own file is a copy of it, changed).

The form:

	blend <ms>							crossfade between its animations (default 250)
	walkrun <speed>						where a walk becomes a run (default: between its walk's and its run's natural
										speeds - animation.cfg's 5th value)
	state <name> { <lines> }			the first state whose conditions all hold plays. Its lines:
		if <variable> <op> <value>		a condition (op: < > <= >= == !=; value: a number, or "walkrun")
		anim <name> <name> ...			what it plays: the first of these the model has. "{weapon}" in a name is its
										weapon's set (unarmed saber 2saber pole pistol 2pistol rifle sniper bfg) - and
										a name with it falls back to the same name without "{weapon}_"
		fidget <ms> <name> <name> ...	about every <ms> standing in this state, one of these once
	transition <from> <to> { anim <name> ... }	played once when it goes from one state to the other ("*": any;
										several: idle,ready,walk)
	inherit default						the built-in one too, after its own lines (its own win)
	mask upperbody <bone>				SWTOR's upper body: the bone it hangs from (an upper-body action plays there,
										the legs go on moving) - default lower_lumbar (the game's models)
	action <Name> [flags] { <lines> }	what the game asks for by SWTOR's action names (Attack, Damage, Death,
										KnockDown, GetUp, Jump, Land, Emote ...): its lines as a state's ("if"
										conditions; anim: the animations it may play - one of those the model has,
										as asked); several lines of one name: the first whose conditions hold.
										Flags: fullBody (else the upper body, as SWTOR's actions), loop, locked
										(it cannot move), blendIn <s>, blendOut <s>

Inputs (SWTOR's names, conditions as variables - if Weapon == rifle): Stance (Normal, Ready, Combat), Weapon
(unarmed saber 2saber pole pistol 2pistol rifle sniper bfg), Posture (Upright, Crouch, KnockedDown), BrainState
(Lucid, Stunned, Dead).

Variables: speed (along the ground), forward (along its facing; less than 0 backwards), side (to its right), up
(vertical speed), ground (1 on the ground), alert (1 an enemy about), water (0-3), turn (degrees a second, more than
0 to its left).

Every animation's own speed: a named walk or run plays at the speed the body really moves (cg_players.c).
*/

#include "qcommon/q_shared.h"
#include "bg_public.h"
#include "bg_local.h"

#ifdef _GAME
	#include "g_local.h"
#elif _CGAME
	#include "cgame/cg_local.h"
#elif UI_BUILD
	#include "ui/ui_local.h"
#endif

#define BEH_MAX					16			// behavior files loaded at once
#define BEH_MAX_STATES			24
#define BEH_MAX_TRANS			16
#define BEH_MAX_CONDS			6
#define BEH_MAX_ANIMS			8
#define BEH_NAME				48

enum { BV_SPEED, BV_FORWARD, BV_SIDE, BV_UP, BV_GROUND, BV_ALERT, BV_WATER, BV_TURN, BV_STANCE, BV_WEAPON, BV_POSTURE,
	   BV_BRAIN, BV_SIDEWAYS, BV_MAX };
static const char *bvNames[BV_MAX] = { "speed", "forward", "side", "up", "ground", "alert", "water", "turn", "Stance",
									   "Weapon", "Posture", "BrainState", "sideways" };
// (SWTOR's input values, by name)
static const char *bvStance[] = { "Normal", "Ready", "Combat", NULL };
static const char *bvPosture[] = { "Upright", "Crouch", "KnockedDown", NULL };
static const char *bvBrain[] = { "Lucid", "Stunned", "Dead", NULL };
enum { OP_LT, OP_GT, OP_LE, OP_GE, OP_EQ, OP_NE };

typedef struct {
	int		var, op;
	float	value;
	qboolean walkrun;		// (the value is the walk/run speed)
} behCond_t;

typedef struct {
	char		name[BEH_NAME];
	behCond_t	conds[BEH_MAX_CONDS];
	int			numConds;
	char		anims[BEH_MAX_ANIMS][BEH_NAME];
	int			numAnims;
	int			fidgetMs;
	char		fidgets[BEH_MAX_ANIMS][BEH_NAME];
	int			numFidgets;
} behState_t;

typedef struct {
	char		from[BEH_NAME * 4], to[BEH_NAME * 4];
	char		anims[BEH_MAX_ANIMS][BEH_NAME];
	int			numAnims;
} behTrans_t;

#define BEH_MAX_ACTIONS			32
typedef struct {
	char		name[BEH_NAME];
	int			flags;					// BEH_ACT_*
	int			blendIn, blendOut;		// ms
	behState_t	v;						// its conditions and animations
} behAction_t;

typedef struct {
	char		file[MAX_QPATH];
	int			blend;
	float		walkrun;
	char		maskUpper[MAX_QPATH];	// the upper body's bone ("": lower_lumbar)
	behAction_t	actions[BEH_MAX_ACTIONS];
	int			numActions;
	behState_t	states[BEH_MAX_STATES];
	int			numStates;
	behTrans_t	trans[BEH_MAX_TRANS];
	int			numTrans;
} behavior_t;

static behavior_t	behaviors[BEH_MAX];
static int			numBehaviors;
static int			setBehavior[MAX_ANIM_FILES];		// a set's behavior, plus one (0: none)
static char			setBehaviorFile[MAX_ANIM_FILES][MAX_QPATH];	// (the set it was found for)

// the weapon sets ({weapon})
#define BEH_WEAPONS		9
static const char *behWeapons[BEH_WEAPONS + 1] = { "unarmed", "saber", "2saber", "pole", "pistol", "2pistol", "rifle",
												   "sniper", "bfg", NULL };

// resolved animations: per set, per state (and fidget / transition), per weapon set - (-2: not yet)
static short	resState[MAX_ANIM_FILES][BEH_MAX_STATES][BEH_WEAPONS];
static short	resTrans[MAX_ANIM_FILES][BEH_MAX_TRANS][BEH_WEAPONS];

// per entity: its state now, since when, its next fidget, its turning (server and client keep their own)
typedef struct {
	int		set;			// (the set these are for, plus one)
	int		state;			// plus one
	int		since;
	int		nextFidget;
	float	lastYaw;
	int		lastTime;
	float	turn;
} behEnt_t;
static behEnt_t behEnts[MAX_GENTITIES];

/*
-------------------------
The built-in behavior (creatures, droids, humanoid NPCs): SWTOR's names
-------------------------
*/
static const char *behDefault =
	"blend 250\n"
	"state jump { if ground == 0 if up > 0 anim mv_{weapon}_jump_mid_idle mv_jump_mid_idle mv_jump_mid mv_fall }\n"
	"state fall { if ground == 0 anim mv_{weapon}_fall mv_fall mv_jump_mid_idle mv_jump_mid }\n"
	"state runBack { if forward < -10 if speed > walkrun anim mv_cb_{weapon}_run_back mv_{weapon}_run_back mv_run_back mv_walk_back }\n"
	"state walkBack { if forward < -10 if speed > 10 anim mv_cb_{weapon}_walk_back mv_{weapon}_walk_back mv_walk_back mv_run_back }\n"
	"state runAlert { if alert == 1 if speed > walkrun anim mv_cb_{weapon}_run_forward mv_cb_run_forward mv_{weapon}_run_forward mv_run_forward }\n"
	"state run { if speed > walkrun anim mv_{weapon}_run_forward mv_run_forward mv_walk_forward }\n"
	"state walkAlert { if alert == 1 if speed > 10 anim mv_cb_{weapon}_walk_forward mv_cb_walk_forward mv_{weapon}_walk_forward mv_walk_forward mv_run_forward }\n"
	"state walk { if speed > 10 anim mv_{weapon}_walk_forward mv_walk_forward mv_run_forward }\n"
	"state turnLeft { if turn > 120 anim mv_cb_{weapon}_turn_ccw_90 mv_cb_turn_ccw_90 mv_{weapon}_turn_ccw_90 mv_turn_ccw_90 }\n"
	"state turnRight { if turn < -120 anim mv_cb_{weapon}_turn_cw_90 mv_cb_turn_cw_90 mv_{weapon}_turn_cw_90 mv_turn_cw_90 }\n"
	"state ready { if alert == 1 anim cb_ready_1 cb_{weapon}_ready_1 cb_{weapon}_idle_right_1 cb_{weapon}_idle_1 ex_idle_1 dl_idle fidget 7000 cb_ready_2 cb_ready_3 }\n"
	"state idle { anim ex_idle_1 dl_idle cb_ready_1 fidget 9000 ex_idle_2 ex_idle_3 ex_idle_4 }\n"
	"transition idle ready { anim cb_enter }\n"
	"transition ready idle { anim cb_exit }\n"
	"transition fall,jump idle,ready,walk,walkAlert,walkBack { anim mv_{weapon}_jump_end mv_jump_end }\n"
	"transition fall,jump run,runAlert,runBack { anim mv_{weapon}_run_jump_end mv_run_jump_end }\n"
	"action Damage fullBody blendIn 0.1 { anim dg_damage_1 dg_damage_2 dg_damage_3 }\n"
	"action CritDamage fullBody blendIn 0.1 { anim dg_crit_damage_1 dg_crit_damage_2 dg_damage_1 }\n"
	"action Death fullBody blendIn 0.1 { anim dg_death_1 dg_death_2 dg_death_3 }\n";

static void Beh_Word( char *out, const char *tok )
{//a name, a trailing ';' dropped
	int n;

	Q_strncpyz( out, tok, BEH_NAME );
	n = strlen( out );
	if ( n && out[n - 1] == ';' )
	{
		out[n - 1] = 0;
	}
}

static qboolean Beh_Keyword( const char *t )
{
	return (qboolean)( !Q_stricmp( t, "if" ) || !Q_stricmp( t, "anim" ) || !Q_stricmp( t, "fidget" )
					   || !strcmp( t, "}" ) || !strcmp( t, ";" ) );
}

/* a block's body, after its '{' */
static void Beh_ParseBody( const char **p, const char *file, behState_t *st, behTrans_t *tr );

/* the block of a state or a transition: { ... } */
static void Beh_ParseBlock( const char **p, const char *file, behState_t *st, behTrans_t *tr )
{
	const char *t = COM_ParseExt( p, qtrue );

	if ( strcmp( t, "{" ) )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: %s: '{' expected, found '%s'\n", file, t );
		return;
	}
	Beh_ParseBody( p, file, st, tr );
}

static void Beh_ParseBody( const char **p, const char *file, behState_t *st, behTrans_t *tr )
{
	const char *t = COM_ParseExt( p, qtrue );

	while ( t[0] && strcmp( t, "}" ) )
	{
		if ( !strcmp( t, ";" ) )
		{
			t = COM_ParseExt( p, qtrue );
			continue;
		}
		if ( !Q_stricmp( t, "if" ) && st && st->numConds < BEH_MAX_CONDS )
		{
			behCond_t	*c = &st->conds[st->numConds];
			char		var[BEH_NAME], op[8];
			int			k;

			Beh_Word( var, COM_ParseExt( p, qtrue ) );
			Q_strncpyz( op, COM_ParseExt( p, qtrue ), sizeof( op ) );
			t = COM_ParseExt( p, qtrue );
			c->var = -1;
			for ( k = 0; k < BV_MAX; k++ )
			{
				if ( !Q_stricmp( var, bvNames[k] ) )
				{
					c->var = k;
				}
			}
			c->op = !strcmp( op, "<" ) ? OP_LT : !strcmp( op, ">" ) ? OP_GT : !strcmp( op, "<=" ) ? OP_LE
				  : !strcmp( op, ">=" ) ? OP_GE : !strcmp( op, "!=" ) ? OP_NE : OP_EQ;
			c->walkrun = (qboolean)!Q_stricmpn( t, "walkrun", 7 );
			c->value = c->walkrun ? 0 : atof( t );
			if ( !c->walkrun && ( ( t[0] >= 'a' && t[0] <= 'z' ) || ( t[0] >= 'A' && t[0] <= 'Z' ) || t[0] == '2' ) )
			{//an input's value by its name (Weapon == rifle, Stance != Normal)
				const char	**names = c->var == BV_STANCE ? bvStance : c->var == BV_WEAPON ? behWeapons
									: c->var == BV_POSTURE ? bvPosture : c->var == BV_BRAIN ? bvBrain : NULL;
				char		val[BEH_NAME];
				int			n;

				Beh_Word( val, t );
				for ( n = 0; names && names[n]; n++ )
				{
					if ( !Q_stricmp( names[n], val ) )
					{
						c->value = n;
						break;
					}
				}
				if ( names && !names[n] )
				{
					Com_Printf( S_COLOR_YELLOW "WARNING: %s: '%s' is not a value of %s\n", file, val, var );
				}
			}
			if ( c->var < 0 )
			{
				Com_Printf( S_COLOR_YELLOW "WARNING: %s: no variable named '%s'\n", file, var );
			}
			else
			{
				st->numConds++;
			}
			t = COM_ParseExt( p, qtrue );
		}
		else if ( !Q_stricmp( t, "anim" ) || !Q_stricmp( t, "fidget" ) )
		{
			qboolean	fidget = (qboolean)!Q_stricmp( t, "fidget" );
			char		(*list)[BEH_NAME];
			int			*num;

			if ( fidget && st )
			{
				st->fidgetMs = atoi( COM_ParseExt( p, qtrue ) );
				list = st->fidgets;
				num = &st->numFidgets;
			}
			else if ( st )
			{
				list = st->anims;
				num = &st->numAnims;
			}
			else
			{
				list = tr->anims;
				num = &tr->numAnims;
			}
			t = COM_ParseExt( p, qtrue );
			while ( t[0] && !Beh_Keyword( t ) )
			{
				if ( *num < BEH_MAX_ANIMS )
				{
					Beh_Word( list[*num], t );
					if ( list[*num][0] )
					{
						(*num)++;
					}
				}
				if ( t[strlen( t ) - 1] == ';' )
				{
					t = COM_ParseExt( p, qtrue );
					break;
				}
				t = COM_ParseExt( p, qtrue );
			}
		}
		else
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: %s: unknown '%s'\n", file, t );
			t = COM_ParseExt( p, qtrue );
		}
	}
}

static void Beh_ParseText( behavior_t *b, const char *text, const char *file );

static void Beh_Parse( behavior_t *b, const char *text, const char *file )
{
	memset( b, 0, sizeof( *b ) );
	Q_strncpyz( b->file, file, sizeof( b->file ) );
	b->blend = 250;
	Beh_ParseText( b, text, file );
}

/* (inherit default: the built-in one after its own lines - its own come first, so they win) */
static void Beh_ParseText( behavior_t *b, const char *text, const char *file )
{
	const char	*p = text;
	const char	*t;
	qboolean	inherit = qfalse;

	COM_BeginParseSession( file );
	while ( 1 )
	{
		t = COM_ParseExt( &p, qtrue );
		if ( !t[0] )
		{
			break;
		}
		if ( !Q_stricmp( t, "inherit" ) )
		{
			inherit = (qboolean)!Q_stricmp( COM_ParseExt( &p, qtrue ), "default" );
		}
		else if ( !Q_stricmp( t, "blend" ) )
		{
			b->blend = atoi( COM_ParseExt( &p, qtrue ) );
		}
		else if ( !Q_stricmp( t, "walkrun" ) )
		{
			b->walkrun = atof( COM_ParseExt( &p, qtrue ) );
		}
		else if ( !Q_stricmp( t, "state" ) && b->numStates < BEH_MAX_STATES )
		{
			behState_t *st = &b->states[b->numStates++];

			Beh_Word( st->name, COM_ParseExt( &p, qtrue ) );
			Beh_ParseBlock( &p, file, st, NULL );
		}
		else if ( !Q_stricmp( t, "mask" ) )
		{
			char which[BEH_NAME];

			Q_strncpyz( which, COM_ParseExt( &p, qtrue ), sizeof( which ) );
			t = COM_ParseExt( &p, qtrue );
			if ( !Q_stricmp( which, "upperbody" ) )
			{
				Q_strncpyz( b->maskUpper, t, sizeof( b->maskUpper ) );
			}
		}
		else if ( !Q_stricmp( t, "action" ) && b->numActions < BEH_MAX_ACTIONS )
		{
			behAction_t *a = &b->actions[b->numActions++];

			Beh_Word( a->name, COM_ParseExt( &p, qtrue ) );
			a->blendIn = 200;					// (SWTOR's header: blendInTime 0.2, blendOutTime 0.4)
			a->blendOut = 400;
			t = COM_ParseExt( &p, qtrue );
			while ( t[0] && strcmp( t, "{" ) )
			{
				if ( !Q_stricmp( t, "fullBody" ) ) a->flags |= BEH_ACT_FULLBODY;
				else if ( !Q_stricmp( t, "upperBody" ) ) a->flags &= ~BEH_ACT_FULLBODY;
				else if ( !Q_stricmp( t, "loop" ) || !Q_stricmp( t, "ambient" ) ) a->flags |= BEH_ACT_LOOP;
				else if ( !Q_stricmp( t, "locked" ) ) a->flags |= BEH_ACT_LOCKED;
				else if ( !Q_stricmp( t, "blendIn" ) ) a->blendIn = (int)( atof( COM_ParseExt( &p, qtrue ) ) * 1000 );
				else if ( !Q_stricmp( t, "blendOut" ) ) a->blendOut = (int)( atof( COM_ParseExt( &p, qtrue ) ) * 1000 );
				else Com_Printf( S_COLOR_YELLOW "WARNING: %s: action %s: unknown '%s'\n", file, a->name, t );
				t = COM_ParseExt( &p, qtrue );
			}
			Beh_ParseBody( &p, file, &a->v, NULL );
		}
		else if ( !Q_stricmp( t, "transition" ) && b->numTrans < BEH_MAX_TRANS )
		{
			behTrans_t *tr = &b->trans[b->numTrans++];

			Q_strncpyz( tr->from, COM_ParseExt( &p, qtrue ), sizeof( tr->from ) );
			Q_strncpyz( tr->to, COM_ParseExt( &p, qtrue ), sizeof( tr->to ) );
			Beh_ParseBlock( &p, file, NULL, tr );
		}
		else
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: %s: unknown '%s'\n", file, t );
		}
	}
	if ( inherit && text != behDefault )
	{
		Beh_ParseText( b, behDefault, file );
	}
}

/*
-------------------------
BG_BehaviorLoad

A set's behavior: its folder's behavior.beh, else the built-in one. (BG_ParseAnimationFile, for sets with names of
their own.)
-------------------------
*/
void BG_BehaviorLoad( int animIndex, const char *animCfg )
{
	char			path[MAX_QPATH], *slash;
	fileHandle_t	f;
	int				len, i, k;
	static char		text[32768];

	if ( animIndex < 0 || animIndex >= MAX_ANIM_FILES )
	{
		return;
	}
	Q_strncpyz( path, animCfg, sizeof( path ) );
	slash = strrchr( path, '/' );
	if ( slash )
	{
		Q_strncpyz( slash + 1, "behavior.beh", sizeof( path ) - ( slash + 1 - path ) );
	}
	else
	{
		Q_strncpyz( path, "behavior.beh", sizeof( path ) );
	}
	len = trap->FS_Open( path, &f, FS_READ );
	if ( len <= 0 || len >= (int)sizeof( text ) )
	{
		if ( len > 0 )
		{
			trap->FS_Close( f );
		}
		Q_strncpyz( path, "*default", sizeof( path ) );
		text[0] = 0;
	}
	else
	{
		trap->FS_Read( text, len, f );
		text[len] = 0;
		trap->FS_Close( f );
	}
	for ( i = 0; i < numBehaviors && Q_stricmp( behaviors[i].file, path ); i++ )
	{
	}
	if ( i == numBehaviors )
	{
		if ( numBehaviors >= BEH_MAX )
		{
			i = 0;	//(full: the first - the built-in one, loaded first)
		}
		else
		{
			Beh_Parse( &behaviors[numBehaviors], text[0] ? text : behDefault, path );
			numBehaviors++;
		}
	}
	setBehavior[animIndex] = i + 1;
	Q_strncpyz( setBehaviorFile[animIndex], animCfg, sizeof( setBehaviorFile[0] ) );
	for ( i = 0; i < BEH_MAX_STATES; i++ )
	{
		for ( k = 0; k < BEH_WEAPONS; k++ )
		{
			resState[animIndex][i][k] = -2;
		}
	}
	for ( i = 0; i < BEH_MAX_TRANS; i++ )
	{
		for ( k = 0; k < BEH_WEAPONS; k++ )
		{
			resTrans[animIndex][i][k] = -2;
		}
	}
}

static behavior_t *Beh_Of( int animIndex )
{
	if ( animIndex < 0 || animIndex >= MAX_ANIM_FILES || !setBehavior[animIndex]
		|| Q_stricmp( setBehaviorFile[animIndex], bgAllAnims[animIndex].filename ) )
	{
		return NULL;
	}
	return &behaviors[setBehavior[animIndex] - 1];
}

int BG_BehaviorBlend( int animIndex )
{
	behavior_t *b = Beh_Of( animIndex );

	return b ? b->blend : 250;
}

/* the first of a list the set has: {weapon} filled in, then without it - its own names first, the whole list,
   then the game's matching ones (an ex_idle_1 it lacks must not hide the dl_idle it has) */
static int Beh_ResolvePass( int animIndex, char (*list)[BEH_NAME], int num, int weapon, qboolean own );

static int Beh_Resolve( int animIndex, char (*list)[BEH_NAME], int num, int weapon )
{
	int anim = Beh_ResolvePass( animIndex, list, num, weapon, qtrue );

	return anim >= 0 ? anim : Beh_ResolvePass( animIndex, list, num, weapon, qfalse );
}

static int Beh_ResolvePass( int animIndex, char (*list)[BEH_NAME], int num, int weapon, qboolean own )
{
	char	name[BEH_NAME * 2];
	int		k, anim;
	int		(*find)( int, const char * ) = own ? BG_NamedAnimOwn : BG_NamedAnim;

	for ( k = 0; k < num; k++ )
	{
		const char *w = strstr( list[k], "{weapon}" );

		if ( w )
		{
			int pre = w - list[k];

			Com_sprintf( name, sizeof( name ), "%.*s%s%s", pre, list[k], behWeapons[weapon], w + 8 );
			anim = find( animIndex, name );
			if ( anim >= 0 )
			{
				return anim;
			}
			// without it: mv_{weapon}_run_forward -> mv_run_forward
			Com_sprintf( name, sizeof( name ), "%.*s%s", pre, list[k], w[8] == '_' ? w + 9 : w + 8 );
			if ( pre > 0 && name[pre - 1] == '_' && w[8] != '_' )
			{
				memmove( name + pre - 1, name + pre, strlen( name + pre ) + 1 );
			}
			anim = find( animIndex, name );
		}
		else
		{
			anim = find( animIndex, list[k] );
		}
		if ( anim >= 0 )
		{
			return anim;
		}
	}
	return -1;
}

/* a state's name in a list ("*": any; "idle,ready,walk") */
static qboolean Beh_NameIn( const char *list, const char *name )
{
	const char	*c = list;
	int			n = strlen( name );

	if ( !strcmp( list, "*" ) )
	{
		return qtrue;
	}
	while ( *c )
	{
		const char *end = strchr( c, ',' );
		int len = end ? (int)( end - c ) : (int)strlen( c );

		if ( len == n && !Q_stricmpn( c, name, n ) )
		{
			return qtrue;
		}
		if ( !end )
		{
			break;
		}
		c = end + 1;
	}
	return qfalse;
}

static qboolean Beh_Holds( const behavior_t *b, const behState_t *st, const float *v, float walkrun )
{
	int k;

	for ( k = 0; k < st->numConds; k++ )
	{
		const behCond_t	*c = &st->conds[k];
		float			x = v[c->var], y = c->walkrun ? walkrun : c->value;
		qboolean		ok;

		switch ( c->op )
		{
		case OP_LT: ok = (qboolean)( x < y ); break;
		case OP_GT: ok = (qboolean)( x > y ); break;
		case OP_LE: ok = (qboolean)( x <= y ); break;
		case OP_GE: ok = (qboolean)( x >= y ); break;
		case OP_NE: ok = (qboolean)( x != y ); break;
		default: ok = (qboolean)( x == y ); break;
		}
		if ( !ok )
		{
			return qfalse;
		}
	}
	return qtrue;
}

/* the weapon set of a weapon (and its saber style) */
int BG_BehaviorWeapon( const playerState_t *ps )
{
	switch ( ps->weapon )
	{
	case WP_SABER:
		if ( ps->saberHolstered == 2 )
		{
			return 0;
		}
		return ps->fd.saberAnimLevel == SS_DUAL ? 2 : ps->fd.saberAnimLevel == SS_STAFF ? 3 : 1;
	case WP_BRYAR_PISTOL:
	case WP_BRYAR_OLD:
		return 4;
	case WP_DISRUPTOR:
		return 7;
	case WP_REPEATER:
	case WP_FLECHETTE:
	case WP_ROCKET_LAUNCHER:
	case WP_CONCUSSION:
		return 8;
	case WP_BLASTER:
	case WP_BOWCASTER:
	case WP_DEMP2:
		return 6;
	default:
		return 0;
	}
}

/*
-------------------------
BG_BehaviorPick

What its behavior plays now (an animation number), or -1 (it has none, or nothing fits). *once: play it once and
hold it (a transition, a fidget) - the state is chosen again after it.
-------------------------
*/
qboolean BG_InKnockDown( int anim );

/* the inputs that are not movement: Weapon, Posture, BrainState (Stance: the caller's) */
static void Beh_Inputs( const playerState_t *ps, int stance, float *v )
{
	v[BV_STANCE] = stance;
	v[BV_WEAPON] = BG_BehaviorWeapon( ps );
	v[BV_POSTURE] = BG_InKnockDown( ps->legsAnim ) ? 2 : ( ps->pm_flags & PMF_DUCKED ) ? 1 : 0;
	v[BV_BRAIN] = ( ps->stats[STAT_HEALTH] <= 0 || ps->pm_type == PM_DEAD ) ? 2 : 0;
}

int BG_BehaviorPick( int animIndex, int entNum, int time, const playerState_t *ps, float speed, qboolean alert,
					 int waterLevel, int stance, int *once )
{
	behavior_t	*b = Beh_Of( animIndex );
	behEnt_t	*e;
	float		v[BV_MAX], walkrun;
	vec3_t		yaw, fwd, right;
	int			i, k, weapon, anim, prev;

	*once = 0;
	if ( !b || entNum < 0 || entNum >= MAX_GENTITIES )
	{
#ifdef _GAME
		static int warned;
		if ( warned++ < 5 )
		{
			Com_Printf( "behavior: none for set %d (%s; loaded for %s)\n", animIndex,
				animIndex >= 0 && animIndex < MAX_ANIM_FILES ? bgAllAnims[animIndex].filename : "?",
				animIndex >= 0 && animIndex < MAX_ANIM_FILES ? setBehaviorFile[animIndex] : "?" );
		}
#endif
		return -1;
	}
	e = &behEnts[entNum];
	if ( e->set != animIndex + 1 )
	{
		memset( e, 0, sizeof( *e ) );
		e->set = animIndex + 1;
		e->lastYaw = ps->viewangles[YAW];
		e->lastTime = time;
	}
	// turning: degrees a second, smoothed
	if ( time > e->lastTime )
	{
		float rate = AngleSubtract( ps->viewangles[YAW], e->lastYaw ) * 1000.0f / ( time - e->lastTime );

		e->turn = e->turn * 0.7f + rate * 0.3f;
		e->lastYaw = ps->viewangles[YAW];
		e->lastTime = time;
	}
	VectorSet( yaw, 0, ps->viewangles[YAW], 0 );
	AngleVectors( yaw, fwd, right, NULL );
	v[BV_SPEED] = speed;
	v[BV_FORWARD] = ps->velocity[0] * fwd[0] + ps->velocity[1] * fwd[1];
	v[BV_SIDE] = ps->velocity[0] * right[0] + ps->velocity[1] * right[1];
	v[BV_UP] = ps->velocity[2];
	v[BV_GROUND] = ps->groundEntityNum != ENTITYNUM_NONE ? 1 : 0;
	v[BV_ALERT] = alert ? 1 : 0;
	v[BV_WATER] = waterLevel;
	v[BV_TURN] = e->turn;
	v[BV_SIDEWAYS] = fabs( v[BV_SIDE] ) - fabs( v[BV_FORWARD] );	// (more than 0: it moves more sideways than on)
	Beh_Inputs( ps, stance, v );

	walkrun = b->walkrun;
	if ( walkrun <= 0 )
	{//between its walk's and its run's own speeds
		float w = BG_NamedAnimSpeed( animIndex, BG_NamedAnim( animIndex, "mv_walk_forward" ) );
		float r = BG_NamedAnimSpeed( animIndex, BG_NamedAnim( animIndex, "mv_run_forward" ) );

		if ( w <= 0 )
		{
			w = 100;
		}
		if ( r <= w )
		{
			r = w * 2.5f;
		}
		walkrun = ( w + r ) * 0.5f;
	}
	weapon = BG_BehaviorWeapon( ps );

	for ( i = 0; i < b->numStates; i++ )
	{
		if ( !Beh_Holds( b, &b->states[i], v, walkrun ) )
		{
			continue;
		}
		if ( resState[animIndex][i][weapon] == -2 )
		{
			resState[animIndex][i][weapon] = (short)Beh_Resolve( animIndex, b->states[i].anims, b->states[i].numAnims,
																   weapon );
		}
		if ( resState[animIndex][i][weapon] < 0 )
		{//(the model has none of its animations: the next state)
			continue;
		}
		break;
	}
	if ( i == b->numStates )
	{
#ifdef _GAME
		static int warned;
		if ( warned++ < 5 )
		{
			Com_Printf( "behavior %s (set %d, %d named): no state fits (%d states, weapon %d, speed %.0f, alert %.0f)\n",
				b->file, animIndex, bgAllAnims[animIndex].numNamed, b->numStates, weapon, v[BV_SPEED], v[BV_ALERT] );
		}
#endif
		return -1;
	}
	anim = resState[animIndex][i][weapon];
	prev = e->state - 1;
	if ( prev != i )
	{//a new state: a transition first, when it has one
		e->state = i + 1;
		e->since = time;
		e->nextFidget = 0;
		if ( prev >= 0 )
		{
			for ( k = 0; k < b->numTrans; k++ )
			{
				behTrans_t *tr = &b->trans[k];

				if ( Beh_NameIn( tr->from, b->states[prev].name ) && Beh_NameIn( tr->to, b->states[i].name ) )
				{
					if ( resTrans[animIndex][k][weapon] == -2 )
					{
						resTrans[animIndex][k][weapon] = (short)Beh_Resolve( animIndex, tr->anims, tr->numAnims, weapon );
					}
					if ( resTrans[animIndex][k][weapon] >= 0 )
					{
						*once = 1;
						return resTrans[animIndex][k][weapon];
					}
				}
			}
		}
	}
	// a fidget now and then
	if ( b->states[i].numFidgets && b->states[i].fidgetMs > 0 )
	{
		if ( !e->nextFidget )
		{
			e->nextFidget = time + b->states[i].fidgetMs / 2 + ( ( entNum * 7919 + time ) % ( b->states[i].fidgetMs ) );
		}
		else if ( time >= e->nextFidget )
		{
			int pick = BG_NamedAnim( animIndex, b->states[i].fidgets[( time / 50 + entNum ) % b->states[i].numFidgets] );

			e->nextFidget = 0;
			if ( pick >= 0 )
			{
				*once = 1;
				return pick;
			}
		}
	}
	return anim;
}

/*
-------------------------
SWTOR's upper body and actions
-------------------------
*/
const char *BG_TorsoBone( int animIndex )
{
	behavior_t *b = Beh_Of( animIndex );

	return ( b && b->maskUpper[0] ) ? b->maskUpper : "lower_lumbar";
}

/* is this one of the names an action line lists ({weapon}: any weapon's, or without it)? */
static qboolean Beh_Lists( const behState_t *v, const char *name )
{
	int k, w;

	for ( k = 0; k < v->numAnims; k++ )
	{
		const char *x = strstr( v->anims[k], "{weapon}" );

		if ( !x )
		{
			if ( !Q_stricmp( v->anims[k], name ) )
			{
				return qtrue;
			}
			continue;
		}
		for ( w = 0; w <= BEH_WEAPONS; w++ )
		{
			char	full[BEH_NAME * 2];
			int		pre = (int)( x - v->anims[k] );

			if ( w < BEH_WEAPONS )
			{
				Com_sprintf( full, sizeof( full ), "%.*s%s%s", pre, v->anims[k], behWeapons[w], x + 8 );
			}
			else
			{
				Com_sprintf( full, sizeof( full ), "%.*s%s", pre > 0 ? pre - ( v->anims[k][pre - 1] == '_' ) : 0,
					v->anims[k], x + 8 + ( pre == 0 && x[8] == '_' ) );
			}
			if ( !Q_stricmp( full, name ) )
			{
				return qtrue;
			}
		}
	}
	return qfalse;
}

int BG_ActionAnim( int animIndex, const char *action, const playerState_t *ps, int stance, int pick, int *flags,
				   int *blendIn )
{
	behavior_t	*b = Beh_Of( animIndex );
	float		v[BV_MAX];
	int			i, k, weapon;

	if ( flags ) *flags = 0;
	if ( blendIn ) *blendIn = 200;
	if ( !b || !action )
	{
		return -1;
	}
	memset( v, 0, sizeof( v ) );
	v[BV_SPEED] = sqrt( ps->velocity[0] * ps->velocity[0] + ps->velocity[1] * ps->velocity[1] );
	v[BV_UP] = ps->velocity[2];
	v[BV_GROUND] = ps->groundEntityNum != ENTITYNUM_NONE ? 1 : 0;
	v[BV_ALERT] = stance > 0 ? 1 : 0;
	Beh_Inputs( ps, stance, v );
	weapon = (int)v[BV_WEAPON];
	for ( i = 0; i < b->numActions; i++ )
	{
		behAction_t	*a = &b->actions[i];
		int			have[BEH_MAX_ANIMS], n = 0;

		if ( Q_stricmp( a->name, action ) || !Beh_Holds( b, &a->v, v, 0 ) )
		{
			continue;
		}
		for ( k = 0; k < a->v.numAnims; k++ )
		{//(the ones the model has, as a list: one of them, as asked)
			int anim = Beh_Resolve( animIndex, &a->v.anims[k], 1, weapon );
			if ( anim >= 0 )
			{
				have[n++] = anim;
			}
		}
		if ( !n )
		{
			continue;
		}
		if ( flags ) *flags = a->flags;
		if ( blendIn ) *blendIn = a->blendIn;
		return have[( pick < 0 ? -pick : pick ) % n];
	}
	return -1;
}

/* can it back off - a run-back / walk-back loop of its own (then it keeps facing what it fights: SWTOR's lock-on). Not
   SWTOR's mv_run_left / right: those are one-off side steps that carry the body off (played as loops it slides off
   and jumps back) - SWTOR moves sideways with its legs the way it goes and its upper body turned (ad_mv_*_yaw) */
qboolean BG_BehaviorCanStrafe( int animIndex )
{
	static const char *names[] = { "mv_cb_unarmed_run_back", "mv_cb_run_back", "mv_run_back", "mv_cb_unarmed_walk_back",
								   "mv_cb_walk_back", "mv_walk_back", NULL };
	int i;

	for ( i = 0; names[i]; i++ )
	{
		if ( BG_NamedAnimOwn( animIndex, names[i] ) >= 0 )
		{
			return qtrue;
		}
	}
	return qfalse;
}

int BG_ActionFlagsOf( int animIndex, int anim )
{
	behavior_t	*b = Beh_Of( animIndex );
	const char	*name = BG_AnimNameOf( animIndex, anim );
	int			i;

	if ( !b || !name || !name[0] )
	{
		return -1;
	}
	for ( i = 0; i < b->numActions; i++ )
	{
		if ( Beh_Lists( &b->actions[i].v, name ) )
		{
			return b->actions[i].flags;
		}
	}
	return -1;
}

/*
==================
BG_OwnSkeletonModel

A player model that keeps its own skeleton and animations (as the NicJK NPCs do) instead of the game's _humanoid one:
its folder holds a behavior.beh (the NicJK exports write it) and its .glm names a GLA that is not _humanoid's and that
is there with its animation.cfg (a skeleton shared by several models lies in another pk3: without it the model counts as
unknown, where the game would stop with an error).
modelName: "name" or "name/skin". The answer is kept (the files are read once per name).
==================
*/
#define OWNSKEL_CACHE 64
static char		ownSkelName[OWNSKEL_CACHE][MAX_QPATH];
static qboolean	ownSkelIs[OWNSKEL_CACHE];
static int		ownSkelNum;

static qboolean OwnSkel_FileExists( const char *path )
{
	fileHandle_t f = 0;
	int len = trap->FS_Open( path, &f, FS_READ );

	if ( f )
	{
		trap->FS_Close( f );
	}
	return (qboolean)( len > 0 );
}

static qboolean OwnSkel_SkeletonExists( const char *glaName )
{//(glaName: without its extension)
	char path[MAX_QPATH], *slash;

	if ( !OwnSkel_FileExists( va( "%s.gla", glaName ) ) )
	{
		return qfalse;
	}
	Q_strncpyz( path, glaName, sizeof( path ) );
	slash = strrchr( path, '/' );
	if ( slash )
	{
		*slash = 0;
	}
	return OwnSkel_FileExists( va( "%s/animation.cfg", path ) );
}

qboolean BG_OwnSkeletonModel( const char *modelName )
{
	char			name[MAX_QPATH], *slash;
	fileHandle_t	f;
	int				i, len;
	qboolean		is = qfalse;

	if ( !modelName || !modelName[0] )
	{
		return qfalse;
	}
	Q_strncpyz( name, modelName, sizeof( name ) );
	slash = strchr( name, '/' );
	if ( slash )
	{
		*slash = 0;
	}
	for ( i = 0; i < ownSkelNum; i++ )
	{
		if ( !Q_stricmp( ownSkelName[i], name ) )
		{
			return ownSkelIs[i];
		}
	}
	len = trap->FS_Open( va( "models/players/%s/behavior.beh", name ), &f, FS_READ );
	if ( f )
	{
		trap->FS_Close( f );
	}
	if ( len > 0 )
	{//(its .glm: "2LGM", version, name[64], the GLA's name[64])
		char hdr[4 + 4 + 64 + 64];
		len = trap->FS_Open( va( "models/players/%s/model.glm", name ), &f, FS_READ );
		if ( f && len >= (int)sizeof( hdr ) )
		{
			trap->FS_Read( hdr, sizeof( hdr ), f );
			hdr[sizeof( hdr ) - 1] = 0;
			is = (qboolean)( !memcmp( hdr, "2LGM", 4 ) && hdr[72] && !Q_stristr( hdr + 72, "_humanoid" ) );
		}
		if ( f )
		{
			trap->FS_Close( f );
		}
		is = (qboolean)( is && OwnSkel_SkeletonExists( hdr + 72 ) );
	}
	if ( ownSkelNum < OWNSKEL_CACHE )
	{
		Q_strncpyz( ownSkelName[ownSkelNum], name, MAX_QPATH );
		ownSkelIs[ownSkelNum++] = is;
	}
	return is;
}

