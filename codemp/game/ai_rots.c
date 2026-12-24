/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code.

NicJK is free software; you can redistribute it and/or modify it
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

// How a bot fights as a "Revenge of the Sith" fighter. Finding the way stays with the normal bot code; near an enemy this file
// replaces the finished command. A bot plays on the same pad as a player: it presses buttons and gets nothing for free.
//
// From the original (rots_work/reports/07, 13): the rhythm of attacking and waiting (0x18D740), one decision to block for each
// swing of the target (0x17BFF0), the chances and ranges of the classes, and the weights of the choice of a move (0x17C9D0).
// The combos below and the times between two presses are NicJK's.

#include "b_local.h"
#include "bg_pmove_rots.h"

#define SEES_RANGE		1400.0f		// game units
#define NEAR_RANGE		95.0f		// attacks reach this far with their own steps
#define BLADE_HEIGHT	80.0f		// map units: so much higher or lower they still hit
#define FORCE_NEAR		170.0f
#define PRESS_MSEC		60
#define MAX_COMBO		5

typedef struct character_s {
	const char	*name;
	float		block;				// chance for each swing
	float		blockRange;
	float		aggression;
	int			grab;				// the keys of the move that takes hold of somebody who blocks
	int			most;				// so many attack one target at the same time
	float		zone;				// the others wait at this distance
} character_t;

static const character_t characters[] = {
	{ "OldObiWan",		0.7f, 100.0f, 1.0f, BUTTON_ATTACK | BUTTON_ALT_ATTACK, 4, 200.0f },
	{ "ObiWan",			1.0f, 100.0f, 0.9f, BUTTON_ATTACK | BUTTON_ALT_ATTACK, 4, 200.0f },
	{ "Grievous",		0.0f, 250.0f, 1.0f, BUTTON_ATTACK | BUTTON_ALT_ATTACK, 1, 300.0f },
	{ "JDBrute",		1.0f, 150.0f, 0.8f, BUTTON_ATTACK | BUTTON_ALT_ATTACK, 2, 200.0f },
	{ "Yoda",			1.0f, 100.0f, 1.0f, BUTTON_FORCE_LIGHTNING, 4, 200.0f },		// no grab: his blast goes through a block
	{ "",				1.0f, 100.0f, 1.0f, BUTTON_ATTACK | BUTTON_ALT_ATTACK, 4, 200.0f },
};

typedef enum {
	COMBO_PLAIN,
	COMBO_OPENS,		// good against a block
	COMBO_STARTS,		// good after a time without an attack
	COMBO_KILLS			// only on a target that can be finished
} comboKind_t;

typedef struct combo_s {
	const char	*keys;				// f fast, s strong, S strong and held: the charged attack, c critical, g both: grab, j jump forward
	float		weight;
	comboKind_t	kind;
} combo_t;

static const combo_t combos[] = {
	{ "f",		1.0f, COMBO_PLAIN },
	{ "ff",		2.0f, COMBO_PLAIN },
	{ "fff",	3.0f, COMBO_PLAIN },
	{ "ffff",	2.0f, COMBO_PLAIN },
	{ "ffs",	2.0f, COMBO_PLAIN },
	{ "fs",		2.0f, COMBO_OPENS },
	{ "fffs",	2.0f, COMBO_PLAIN },
	{ "s",		1.0f, COMBO_OPENS },
	{ "S",		1.0f, COMBO_OPENS },
	{ "ss",		2.0f, COMBO_OPENS },
	{ "sf",		1.0f, COMBO_PLAIN },
	{ "sss",	1.0f, COMBO_OPENS },
	{ "g",		1.0f, COMBO_OPENS },
	{ "rjf",	0.5f, COMBO_STARTS },
	{ "rjs",	0.5f, COMBO_STARTS },
	{ "c",		1.0f, COMBO_KILLS },
};

typedef struct rotsBot_s {
	int			lastTime;
	int			phaseEnds;
	qboolean	attacks;			// this phase of the rhythm
	char		combo[MAX_COMBO + 1];
	int			at;					// next key of the combo
	int			keyTime;
	int			buttons;			// pressed now
	int			buttonsEnd;
	int			blockUntil;
	int			swing;				// of the target, already decided about
	int			swingTime;
	qboolean	willBlock;
	int			parried;			// own blows in a row that were blocked
	int			lastState;			// of the target, to count them
	int			attackTime;			// the last own attack
	qboolean	forceComes;			// the target uses the Force against this one
	int			forceSeen;
	qboolean	willDefend;
	int			healUntil;
	float		health;
	int			runEnd;
	int			jumpEnd;
	int			aroundUntil;		// straight ahead is no way: until then the paths of the map
	vec3_t		walkFrom;
	int			walkTime;
	qboolean	reaches;			// what Reaches said last
	float		edge;				// map units to where the floor ends on the way to the enemy
	int			reachTime;
	int			forceTime;
	int			holdButtons;		// a Force key that stays down
	int			holdEnds;
	int			sideTime;
	int			side;
	int			mashTime;
	int			riseTime;
	int			enemy;				// entity + 1
	float		range;				// to it
	int			place;				// quarter around the enemy + 1; 0: waits
	int			placeTime;
	qboolean	shares;				// others have places around the same enemy
	float		bearing;			// from the enemy to this one, degrees
	int			round;				// the way round the enemy to the quarter: 1 or -1
} rotsBot_t;

static rotsBot_t bots[MAX_GENTITIES];		// NPCs too
static float firstQuarter[MAX_GENTITIES];	// where the quarters around somebody begin, in degrees

static const character_t *Character( const rotsPm_t *me )
{
	const char	*name = ROTS_STRING( me->data, me->data->classes[me->sim->cls].name );
	size_t		i;

	for ( i = 0; i < ARRAY_LEN( characters ) - 1; i++ )
	{
		if ( !Q_stricmp( name, characters[i].name ) )
		{
			break;
		}
	}
	return &characters[i];
}

static float Range( const gentity_t *self, const gentity_t *other )
{
	const float	x = self->client->ps.origin[0] - other->client->ps.origin[0], y = self->client->ps.origin[1] - other->client->ps.origin[1];

	return sqrtf( x * x + y * y ) / ROTS_UNIT;
}

static qboolean Sees( const gentity_t *self, const gentity_t *other )
{
	trace_t	trace;
	vec3_t	from, to;

	VectorCopy( self->client->ps.origin, from );
	from[2] += self->client->ps.viewheight;
	VectorCopy( other->client->ps.origin, to );
	to[2] += other->client->ps.viewheight * 0.5f;
	trap->Trace( &trace, from, NULL, NULL, to, self->s.number, MASK_SOLID, qfalse, 0, 0 );
	return (qboolean)( trace.fraction >= 1.0f || trace.entityNum == other->s.number );
}

// Players and bots fight each other by the rules of the mode; with an NPC on either side its teams decide.
static qboolean Hostile( const gentity_t *self, gentity_t *other )
{
	if ( self->s.eType == ET_NPC )
	{
		return NPC_ValidEnemy( other );		// NPCS.NPC is this one: G_RotsNpcThink
	}
	if ( other->s.eType != ET_NPC )
	{	// friendly fire makes nobody an enemy
		return (qboolean)!OnSameTeam( (gentity_t *)self, other );
	}
	if ( other->m_pVehicle )
	{	// it is as good or bad as who sits in it
		gentity_t	*pilot = (gentity_t *)other->m_pVehicle->m_pPilot;

		return (qboolean)( pilot && pilot != self && !OnSameTeam( (gentity_t *)self, pilot ) );
	}
	return (qboolean)( other->enemy == self || other->client->enemyTeam == NPCTEAM_PLAYER || other->client->playerTeam == NPCTEAM_FREE );
}

#define SEES_HEIGHT		300.0f		// map units

static float Height( const gentity_t *self, const gentity_t *other )
{
	return fabsf( other->client->ps.origin[2] - self->client->ps.origin[2] );
}

#define PLACES			4
#define PLACE_MSEC		500

// How many computer fighters have a place around somebody, counted once a frame
static int At_Work( int enemy )
{
	static int	counted = -1, working[MAX_GENTITIES];
	int			i;

	if ( counted != level.time )
	{
		counted = level.time;
		memset( working, 0, sizeof( working ) );
		for ( i = 0; i < level.num_entities; i++ )
		{
			if ( bots[i].place && bots[i].enemy && level.time - bots[i].lastTime < PLACE_MSEC )
			{
				working[bots[i].enemy - 1]++;
			}
		}
	}
	return working[enemy];
}

// The nearest one, with a liking for the one that is fought already and for who can be finished. Where all places are taken he
// goes only when nobody else is about: the original has one or two players, a server here has up to 32.
static gentity_t *Enemy( const gentity_t *self, const rotsPm_t *me )
{
	gentity_t	*best = NULL;
	float		bestValue = 2.0f * SEES_RANGE + 1.0f;
	int			i;

	for ( i = 0; i < level.num_entities; i++ )
	{
		gentity_t		*other = &g_entities[i];
		const rotsPm_t	*fighter;
		float			value;

		if ( !other->inuse || !other->client || other == self || other->health <= 0 || ( other->s.eType != ET_PLAYER && other->s.eType != ET_NPC )
			|| ( i < MAX_CLIENTS && other->client->sess.sessionTeam == TEAM_SPECTATOR )
			|| Height( self, other ) > SEES_HEIGHT || !G_RotsMayHurt( self, other ) || !Hostile( self, other ) )
		{
			continue;
		}
		value = Range( self, other ) + Height( self, other );
		if ( value > SEES_RANGE )
		{
			continue;
		}
		fighter = BG_RotsFighter( i );
		if ( i == me->sim->target )
		{
			value *= 0.6f;
		}
		if ( fighter && fighter->sim->critical )
		{
			value *= 0.5f;
		}
		if ( !( bots[self->s.number].place && bots[self->s.number].enemy == i + 1 ) && At_Work( i ) >= Q_min( Character( me )->most, PLACES ) )
		{
			value = SEES_RANGE + value;
		}
		if ( value < bestValue && Sees( self, other ) )
		{
			bestValue = value;
			best = other;
		}
	}
	return best;
}

#define SAME_FLOOR		60.0f		// map units, as all in this function
#define WAY_STEP		32.0f
#define WAY_STEPS		16
#define STEP_UP			40.0f		// a slope of 45 degrees, or two stairs
#define DROP			100.0f
#define EDGE_NEAR		100.0f		// the attacks of the Force carry their user forward
#define NO_EDGE			100000.0f

// Can the enemy be walked to straight ahead? Follows the floor over stairs and slopes; an edge or another floor ends the way.
// What stands in the way shows by itself (Walk_Check).
static qboolean Reaches( const gentity_t *self, const gentity_t *enemy, float *edge )
{
	trace_t	trace;
	vec3_t	way, at, from, to, mins, maxs;
	float	left;
	int		i;

	VectorSubtract( enemy->client->ps.origin, self->client->ps.origin, way );
	way[2] = 0.0f;
	left = VectorNormalize( way ) - 40.0f;
	VectorCopy( self->r.mins, mins );
	VectorCopy( self->r.maxs, maxs );
	maxs[2] = mins[2] + 8.0f;
	VectorCopy( self->client->ps.origin, at );
	*edge = NO_EDGE;
	for ( i = 0; i < WAY_STEPS && left > 0.0f; i++, left -= WAY_STEP )
	{
		VectorMA( at, Q_min( left, WAY_STEP ), way, at );
		VectorCopy( at, from );
		VectorCopy( at, to );
		from[2] += STEP_UP;
		to[2] -= DROP;
		trap->Trace( &trace, from, mins, maxs, to, self->s.number, MASK_PLAYERSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
		if ( !trace.startsolid )
		{
			if ( trace.fraction >= 1.0f )
			{
				*edge = i * WAY_STEP;
				return qfalse;
			}
			at[2] = trace.endpos[2];
		}
	}
	return (qboolean)( enemy->client->ps.groundEntityNum == ENTITYNUM_NONE
		|| fabsf( enemy->client->ps.origin[2] - at[2] ) <= SAME_FLOOR + Q_max( left, 0.0f ) * 0.8f );
}

// Not in every frame, and not while the bot itself jumps or is thrown.
static qboolean Way_Is_Free( rotsBot_t *bot, const gentity_t *self, const gentity_t *enemy )
{
	if ( !bot->reachTime )
	{
		bot->reaches = qtrue;
		bot->edge = NO_EDGE;
	}
	if ( self->client->ps.groundEntityNum != ENTITYNUM_NONE && ( !bot->reachTime || level.time - bot->reachTime >= 100 ) )
	{
		bot->reachTime = level.time;
		bot->reaches = Reaches( self, enemy, &bot->edge );
	}
	return bot->reaches;
}

// Who wants to walk and stays where he is has something before him that he does not see.
static void Walk_Check( rotsBot_t *bot, const gentity_t *self, qboolean walks )
{
	if ( !walks || DistanceSquared( self->client->ps.origin, bot->walkFrom ) > 16.0f * 16.0f )
	{
		VectorCopy( self->client->ps.origin, bot->walkFrom );
		bot->walkTime = level.time;
	}
	else if ( level.time - bot->walkTime > 700 )
	{
		bot->aroundUntil = level.time + 1500;
		bot->walkTime = level.time;
	}
}

static void Look( usercmd_t *cmd, vec3_t viewangles, const gentity_t *self, const gentity_t *at )
{
	vec3_t	way, angles;

	VectorSubtract( at->client->ps.origin, self->client->ps.origin, way );
	vectoangles( way, angles );
	cmd->angles[YAW] = ANGLE2SHORT( angles[YAW] ) - self->client->ps.delta_angles[YAW];
	cmd->angles[PITCH] = ANGLE2SHORT( AngleNormalize180( angles[PITCH] ) ) - self->client->ps.delta_angles[PITCH];
	viewangles[YAW] = angles[YAW];		// the guard against cliffs reads the direction here
}

static void Press( rotsBot_t *bot, int buttons, int msec )
{
	bot->buttons = buttons;
	bot->buttonsEnd = level.time + msec;
}

static qboolean Is_Blocking( const gentity_t *ent, const rotsPm_t *fighter )
{
	return fighter ? BG_RotsHasFlag( fighter->sim, ROTSQ_BLOCK ) : (qboolean)( ent->client->ps.userInt3 != 0 );
}

static qboolean Is_Attacking( const gentity_t *ent, const rotsPm_t *fighter )
{
	return fighter ? BG_RotsHasFlag( fighter->sim, ROTSQ_ATTACK ) : BG_SaberInAttack( ent->client->ps.saberMove );
}

static int Swing_Of( const gentity_t *ent, const rotsPm_t *fighter )
{
	return fighter ? fighter->sim->starts : ent->client->ps.saberMove;
}

static qboolean Plays( const rotsPm_t *fighter, const char *name )
{
	return (qboolean)!Q_stricmpn( ROTS_STRING( fighter->data, BG_RotsSeq( fighter->data, fighter->sim->cls, fighter->sim->slot )->name ), name,
		(int)strlen( name ) );
}

static qboolean Can_Finish( const gentity_t *ent, const rotsPm_t *fighter )
{
	return fighter ? (qboolean)( fighter->sim->critical != 0 ) : (qboolean)( ent->health <= 10 );
}

// 0x17C9D0: moves that open a block count twice against one, ten times once it has held four blows; an opening counts ten
// times after four seconds without an attack; a finisher comes before everything, and never on a target that is not ready.
// A block turns every finisher aside but that of Grievous (Choose_Combo): then it is one move among others.
static float Combo_Weight( const combo_t *combo, const rotsBot_t *bot, qboolean blocking, float finish )
{
	switch ( combo->kind )
	{
	case COMBO_OPENS:	return combo->weight * ( blocking ? ( bot->parried >= 4 ? 10.0f : 2.0f ) : 1.0f );
	case COMBO_STARTS:	return combo->weight * ( level.time - bot->attackTime >= 4000 ? 10.0f : 1.0f );
	case COMBO_KILLS:	return combo->weight * finish;
	default:			return combo->weight;
	}
}

static void Choose_Combo( rotsBot_t *bot, const rotsPm_t *me, qboolean blocking, qboolean ready )
{
	const float	finish = !ready ? 0.0f : blocking && me->sim->healLimit > 0.0f ? 1.0f : 100000.0f;
	float		sum = 0.0f, pick;
	int			i;

	for ( i = 0; i < (int)ARRAY_LEN( combos ); i++ )
	{
		sum += Combo_Weight( &combos[i], bot, blocking, finish );
	}
	pick = flrand( 0.0f, sum );
	for ( i = 0; i < (int)ARRAY_LEN( combos ) - 1; i++ )
	{
		pick -= Combo_Weight( &combos[i], bot, blocking, finish );
		if ( pick < 0.0f )
		{
			break;
		}
	}
	Q_strncpyz( bot->combo, combos[i].kind == COMBO_KILLS && !ready ? "ff" : combos[i].keys, sizeof( bot->combo ) );
	bot->at = 0;
}

static void Play_Combo( rotsBot_t *bot, const rotsPm_t *me )
{
	int	msec = PRESS_MSEC;

	if ( !bot->combo[bot->at] || level.time < bot->keyTime )
	{
		return;
	}
	if ( ( bot->combo[bot->at] == 'S' || bot->combo[bot->at] == 'r' ) && BG_RotsHasFlag( me->sim, ROTSQ_ATTACK ) )
	{	// a charged or a jump attack comes only after the last one has ended
		return;
	}
	switch ( bot->combo[bot->at++] )
	{
	case 's':	Press( bot, BUTTON_ALT_ATTACK, msec );						break;
	case 'S':	Press( bot, BUTTON_ALT_ATTACK, msec = 350 );				break;
	case 'c':	Press( bot, BUTTON_USE, msec );								break;
	case 'g':	Press( bot, Character( me )->grab, msec );		break;
	case 'r':	bot->keyTime = bot->runEnd = level.time + 100;				return;		// only who runs has an attack in the jump
	case 'j':	bot->jumpEnd = level.time + msec;							break;
	default:	Press( bot, BUTTON_ATTACK, msec );							break;
	}
	bot->keyTime = level.time + msec + Q_irand( 180, 300 );
}

static int Reaction_Msec( float skill )
{
	return 320 - 45 * (int)skill;
}

// 0x17BFF0: one roll for each swing of the target, seen after the time a player would need.
static void Think_Block( rotsBot_t *bot, const character_t *character, float skill, float range, qboolean attacking, int swing )
{
	if ( swing != bot->swing )
	{
		bot->swing = swing;
		bot->swingTime = level.time;
		bot->willBlock = (qboolean)( flrand( 0.0f, 1.0f ) < character->block * ( 0.35f + 0.13f * skill ) );
	}
	if ( attacking && bot->willBlock && range <= character->blockRange * 1.3f && level.time - bot->swingTime >= Reaction_Msec( skill ) )
	{
		bot->blockUntil = level.time + 150;
	}
}

// A held block is the answer to the powers of the Force too, from any distance. One roll for the whole attack, which is made
// of several sequences. The defence counts as a Force attack itself: two who defend against each other would never stop.
static void Think_Defence( rotsBot_t *bot, const character_t *character, float skill, const rotsPm_t *me, const rotsPm_t *other )
{
	const qboolean	comes = (qboolean)( other && BG_RotsHasFlag( other->sim, ROTSQ_FORCE_ATTACK ) && !Plays( other, "ForceDefense" )
		&& other->sim->target == me->sim->entity );

	if ( comes && !bot->forceComes )
	{
		bot->forceSeen = level.time;
		bot->willDefend = (qboolean)( character->block > 0.0f && flrand( 0.0f, 1.0f ) < 0.35f + 0.13f * skill );
	}
	bot->forceComes = comes;
	if ( comes && bot->willDefend && level.time - bot->forceSeen >= Reaction_Msec( skill ) )
	{
		bot->blockUntil = level.time + 150;
	}
}

#define HEAL_RANGE	380.0f
#define HEAL_ENDS	250.0f

// Nobody is near: whoever has lost much stands still and heals. Any other key would end it.
static qboolean Rest( rotsBot_t *bot, usercmd_t *cmd, const gentity_t *self, const rotsPm_t *me )
{
	const rotsSim_t		*sim = me->sim;
	const playerState_t	*ps = &self->client->ps;

	if ( Plays( me, "ForceHeal" ) || level.time < bot->healUntil )
	{
		return qtrue;
	}
	if ( sim->force < 350.0f || sim->health >= sim->healLimit || sim->health >= sim->healthMax * 0.6f || level.time < bot->forceTime
		|| ps->groundEntityNum == ENTITYNUM_NONE || ps->powerups[PW_REDFLAG] || ps->powerups[PW_BLUEFLAG] || ps->powerups[PW_NEUTRALFLAG] )
	{
		return qfalse;
	}
	cmd->generic_cmd = GENCMD_FORCE_HEAL;
	bot->healUntil = level.time + 500;
	bot->forceTime = level.time + Q_irand( 2500, 4000 );
	return qtrue;
}

static void Think_Force( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, float range )
{
	if ( level.time < bot->forceTime )
	{
		return;
	}
	if ( me->sim->healLimit <= 0.0f )
	{	// Grievous has no Force powers; the key held down makes him roll at his enemy
		if ( range > 150.0f && range < 500.0f )
		{
			bot->holdButtons = BUTTON_FORCE_LIGHTNING;
			bot->holdEnds = level.time + Q_irand( 900, 1300 );
			bot->forceTime = level.time + Q_irand( 2500, 7000 );
		}
		return;
	}
	if ( me->sim->force < 350.0f )
	{
		return;
	}
	bot->forceTime = level.time + Q_irand( 2500, 7000 );
	if ( range > HEAL_RANGE && me->sim->health < me->sim->healthMax * 0.55f )
	{	// only who presses nothing else heals
		cmd->generic_cmd = GENCMD_FORCE_HEAL;
		cmd->forwardmove = 0;
		bot->healUntil = level.time + 2500;
		bot->combo[0] = '\0';
		bot->at = 0;
	}
	else if ( range > FORCE_NEAR && range < 560.0f )
	{
		switch ( Q_irand( 0, 3 ) )
		{
		case 0:
			cmd->generic_cmd = GENCMD_SABERATTACKCYCLE;		// throws the saber
			break;
		case 1:
			cmd->generic_cmd = GENCMD_FORCE_THROW;
			break;
		case 2:
			bot->holdButtons = BUTTON_FORCEGRIP;
			bot->holdEnds = level.time + Q_irand( 700, 1600 );
			break;
		default:
			bot->holdButtons = BUTTON_FORCE_LIGHTNING;
			bot->holdEnds = level.time + Q_irand( 700, 1500 );
			break;
		}
	}
	else if ( range <= FORCE_NEAR && Q_irand( 0, 3 ) == 0 )
	{
		cmd->generic_cmd = GENCMD_FORCE_THROW;
	}
}

// Blade against blade. Only the first sequence has the flag; the break has follow-ups that are pressed once.
static qboolean In_Lock( const rotsPm_t *me )
{
	return (qboolean)( BG_RotsHasFlag( me->sim, ROTSQ_SABER_LOCK ) || ( Plays( me, "SaberLock" ) && !Plays( me, "SaberLockBreak" ) ) );
}

// Held, stunned or blade against blade: whoever presses faster gets out. On the ground: up again after a moment.
static qboolean Think_Trouble( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, float skill )
{
	const rotsSim_t	*sim = me->sim;

	if ( sim->heldBy >= 0 || sim->stunned || In_Lock( me ) )
	{
		if ( level.time >= bot->mashTime )
		{
			Press( bot, BUTTON_ATTACK, 40 );
			bot->mashTime = level.time + (int)( 1000.0f / ( 5.0f + 1.3f * skill ) ) + Q_irand( -15, 30 );
		}
		return qtrue;
	}
	if ( BG_RotsHasFlag( sim, ROTSQ_KNOCKDOWN ) )
	{
		if ( !bot->riseTime )
		{
			bot->riseTime = level.time + Q_irand( 250, 900 );
		}
		else if ( level.time >= bot->riseTime )
		{
			if ( Q_irand( 0, 2 ) )
			{
				cmd->upmove = 127;
				cmd->forwardmove = (signed char)( Q_irand( 0, 1 ) ? -127 : 0 );
			}
			else
			{
				Press( bot, BUTTON_ATTACK, PRESS_MSEC );
			}
			bot->riseTime = level.time + Q_irand( 200, 500 );
		}
		return qtrue;
	}
	bot->riseTime = 0;
	return qfalse;
}

/*
===============================================================================

KEYS FROM A LIST

"rots keys 41 60 strong, 64 +block, 90 -block, 100 stick 0" lets a computer fighter press these keys at these ticks (60 a
second, from the command on) and do nothing else until "rots keys 41". The notation is that of tests/rots/duel.c, so that
the same scene can be played there and in the game.

===============================================================================
*/

#define MAX_KEYS	64
#define TAP_TICKS	4		// a key without + or -
#define NO_STICK	-1000.0f

enum {
	KEY_NONE = -4,
	KEY_WEAK,				// from here on almost dead
	KEY_LIES,				// falls down here
	KEY_STICK
};

typedef struct rotsKey_s {
	int		tick;
	int		button;			// rotsButton_t or one of these
	int		way;			// 1 down, 0 up, 2 a tap
	float	angle;			// of the stick, 0 = towards the target, positive = right; NO_STICK = let go
} rotsKey_t;

typedef struct rotsKeys_s {
	int64_t		begins;
	int			last;			// tick
	int			count;
	rotsKey_t	keys[MAX_KEYS];
} rotsKeys_t;

static rotsKeys_t	*lists[MAX_GENTITIES];
static qboolean		standStill;		// "rots scene": nobody does anything without a list

void G_RotsStandStill( qboolean still )
{
	standStill = still;
}

qboolean G_RotsScene( void )
{
	return standStill;
}

static int Key_Button( const char *name )
{
	char	known[32];
	int		i;

	for ( i = 0; i < ROTSB_COUNT; i++ )
	{
		if ( !Q_stricmp( name, BG_RotsButtonNames( 1u << i, known, sizeof( known ) ) ) )
		{
			return i;
		}
	}
	return !Q_stricmp( name, "stick" ) ? KEY_STICK : !Q_stricmp( name, "weak" ) ? KEY_WEAK : !Q_stricmp( name, "lies" ) ? KEY_LIES : KEY_NONE;
}

qboolean G_RotsKeys( int entity, const char *text )
{
	rotsKeys_t	*list;

	free( lists[entity] );
	lists[entity] = NULL;
	if ( !text[0] )
	{
		return qtrue;
	}
	list = (rotsKeys_t *)calloc( 1, sizeof( *list ) );
	if ( !list )
	{
		return qfalse;
	}
	list->begins = BG_RotsTickAt( level.time );
	list->last = -1;
	while ( text && list->count < MAX_KEYS )
	{
		rotsKey_t	*key = &list->keys[list->count];
		char		word[32];
		int			length = 0;

		if ( sscanf( text, " %d %31[^ ,]%n", &key->tick, word, &length ) < 2 )
		{
			break;
		}
		key->way = word[0] == '+' ? 1 : word[0] == '-' ? 0 : 2;
		key->button = Key_Button( key->way == 2 ? word : word + 1 );
		key->angle = NO_STICK;
		if ( key->button == KEY_STICK )
		{
			sscanf( text + length, " %f", &key->angle );
		}
		if ( key->button == KEY_NONE )
		{
			trap->Print( "There is no key %s.\n", word );
			free( list );
			return qfalse;
		}
		list->count++;
		text = strchr( text, ',' );
		text = text ? text + 1 : NULL;
	}
	lists[entity] = list;
	return qtrue;
}

static void Play_Keys( int entity, rotsKeys_t *list, usercmd_t *cmd )
{
	static const int	buttons[ROTSB_COUNT] = { BUTTON_ATTACK, BUTTON_ALT_ATTACK, 0, BUTTON_BLOCK, BUTTON_FORCEGRIP, BUTTON_USE, 0,
		BUTTON_FORCE_LIGHTNING };
	const int			now = (int)( BG_RotsTickAt( level.time ) - list->begins );
	uint32_t			down = 0;
	float				angle = NO_STICK;
	int					i;

	for ( i = 0; i < list->count; i++ )
	{
		const rotsKey_t	*key = &list->keys[i];

		if ( key->tick > now )
		{
			continue;
		}
		if ( key->button == KEY_STICK )
		{
			angle = key->angle;
		}
		else if ( key->button < 0 )
		{
			if ( key->tick > list->last )
			{
				G_RotsBringDown( entity, (qboolean)( key->button == KEY_LIES ) );
			}
		}
		else if ( key->way == 1 || ( key->way == 2 && now < key->tick + TAP_TICKS ) )
		{
			down |= 1u << key->button;
		}
		else if ( key->way == 0 )
		{
			down &= ~( 1u << key->button );
		}
	}
	list->last = now;
	cmd->buttons = 0;
	for ( i = 0; i < ROTSB_COUNT; i++ )
	{
		cmd->buttons |= ( down >> i & 1 ) ? buttons[i] : 0;
	}
	cmd->generic_cmd = ( down >> ROTSB_THROW & 1 ) ? GENCMD_SABERATTACKCYCLE : 0;
	cmd->upmove = ( down >> ROTSB_JUMP & 1 ) ? 127 : 0;
	cmd->forwardmove = (signed char)( angle > NO_STICK ? 127.0f * cosf( DEG2RAD( angle ) ) : 0.0f );
	cmd->rightmove = (signed char)( angle > NO_STICK ? 127.0f * sinf( DEG2RAD( angle ) ) : 0.0f );
}

static void Count_Parries( rotsBot_t *bot, const rotsPm_t *me, const rotsPm_t *other, qboolean blocking )
{
	if ( other )
	{
		if ( other->sim->starts != bot->lastState )
		{
			bot->lastState = other->sim->starts;
			bot->parried = !BG_RotsHasFlag( other->sim, ROTSQ_REACTION ) ? bot->parried : blocking ? bot->parried + 1 : 0;
		}
		return;
	}
	if ( blocking && !bot->lastState && BG_RotsHasFlag( me->sim, ROTSQ_ATTACK ) )
	{
		bot->parried++;
	}
	else if ( !blocking && BG_RotsHasFlag( me->sim, ROTSQ_ATTACK ) )
	{
		bot->parried = 0;
	}
	bot->lastState = blocking;
}

static void Add_Pressed( const rotsBot_t *bot, usercmd_t *cmd )
{
	if ( level.time < bot->holdEnds )
	{
		cmd->buttons |= bot->holdButtons;
	}
	if ( level.time < bot->buttonsEnd )
	{
		cmd->buttons |= bot->buttons;
	}
	if ( level.time < bot->jumpEnd )
	{
		cmd->upmove = cmd->forwardmove = 127;
	}
	else if ( level.time < bot->runEnd )
	{
		cmd->forwardmove = 127;
		cmd->rightmove = 0;
	}
}

#define ZONE_DEPTH		40.0f

// 0x17E8A0: around everybody who is attacked are four quarters, one for each computer fighter. They begin 45 degrees beside the
// first one. Who finds no quarter free, or as many at work as his class allows, waits; every half second he tries again,
// and whoever is closer than the farthest of those at work takes the place of that one.
static void Take_Place( int self, int enemy, float range, float bearing, int most, float zone, qboolean out )
{
	rotsBot_t	*bot = &bots[self];
	qboolean	taken[PLACES] = { qfalse };
	int			farthest = -1, count = 0, mine, i;

	if ( bot->enemy != enemy + 1 )
	{
		bot->place = bot->placeTime = 0;
	}
	bot->enemy = enemy + 1;
	bot->range = range;
	bot->bearing = bearing;
	if ( out && range > zone )
	{	// 0x18F180: thrown out of the fight
		bot->place = 0;
	}
	if ( level.time < bot->placeTime )
	{
		return;
	}
	bot->placeTime = level.time + PLACE_MSEC;
	bot->place = 0;
	for ( i = 0; i < MAX_GENTITIES; i++ )
	{
		const rotsBot_t	*other = &bots[i];

		if ( i == self || !other->place || other->enemy != enemy + 1 || level.time - other->lastTime > PLACE_MSEC || other->lastTime > level.time )
		{
			continue;
		}
		if ( !taken[other->place - 1] )
		{
			taken[other->place - 1] = qtrue;
			count++;
		}
		if ( farthest < 0 || other->range > bots[farthest].range )
		{
			farthest = i;
		}
	}
	bot->shares = (qboolean)( count > 0 );
	if ( !count )
	{
		firstQuarter[enemy] = bearing - 45.0f;
	}
	mine = Com_Clampi( 0, PLACES - 1, (int)( AngleNormalize360( bearing - firstQuarter[enemy] ) / 90.0f ) );
	if ( count >= Q_min( most, PLACES ) )
	{
		if ( range < bots[farthest].range )
		{
			bot->place = bots[farthest].place;
			bots[farthest].place = 0;
		}
		return;
	}
	if ( taken[mine] )
	{	// the next one on the nearer side, then the other side, then across
		const float	within = AngleNormalize360( bearing - firstQuarter[enemy] ) - 90.0f * mine;
		const int	side = within > 45.0f ? 1 : PLACES - 1;

		mine = !taken[( mine + side ) % PLACES] ? ( mine + side ) % PLACES
			: !taken[( mine + PLACES - side ) % PLACES] ? ( mine + PLACES - side ) % PLACES : ( mine + 2 ) % PLACES;
	}
	bot->place = mine + 1;
}

// How far it is to the middle of the own quarter, in degrees.
static float From_Quarter( const rotsBot_t *bot )
{
	return AngleNormalize180( firstQuarter[bot->enemy - 1] + 90.0f * ( bot->place - 1 ) + 45.0f - bot->bearing );
}

// "rots groups": whom each computer fighter attacks, from which quarter and how far away
void G_RotsListGroups( void )
{
	int	i;

	for ( i = 0; i < level.num_entities; i++ )
	{
		const rotsBot_t	*bot = &bots[i];
		const rotsPm_t	*fighter = BG_RotsFighter( i );

		if ( fighter && bot->enemy && level.time - bot->lastTime < PLACE_MSEC )
		{
			trap->Print( "%4d attacks %4d %s, bearing %.0f, distance %.0f, %s\n", i, bot->enemy - 1,
				bot->place ? va( "from quarter %d (%.0f to go)", bot->place, From_Quarter( bot ) ) : "waits", AngleNormalize360( bot->bearing ), bot->range, BG_RotsHasFlag( fighter->sim, ROTSQ_ATTACK ) ? "strikes" : "" );
		}
	}
}

// Walks to a point beside the enemy, face to him. "to" is the bearing from the enemy, "distance" how far from him.
static void Walk_To( const rotsBot_t *bot, usercmd_t *cmd, float to, float distance )
{
	const gentity_t	*self = &g_entities[bot - bots];
	const float		turn = DEG2RAD( to - bot->bearing );
	float			ahead = bot->range - distance * cosf( turn ), right = distance * sinf( turn );		// he looks at the enemy
	const float		way = sqrtf( ahead * ahead + right * right );
	const float		yaw = DEG2RAD( bot->bearing + 180.0f );
	vec3_t			from, there;
	trace_t			trace;

	cmd->forwardmove = cmd->rightmove = 0;
	if ( way < 12.0f )
	{
		return;
	}
	ahead /= way;
	right /= way;
	VectorCopy( self->client->ps.origin, from );
	VectorSet( there, from[0] + 48.0f * ( cosf( yaw ) * ahead + sinf( yaw ) * right ), from[1] + 48.0f * ( sinf( yaw ) * ahead - cosf( yaw ) * right ), from[2] );
	trap->Trace( &trace, from, NULL, NULL, there, self->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( trace.fraction < 1.0f )
	{	// a wall or somebody: straight on instead
		cmd->forwardmove = (signed char)( bot->range > distance ? 127 : 0 );
		return;
	}
	VectorCopy( there, from );
	there[2] -= DROP;
	trap->Trace( &trace, from, NULL, NULL, there, self->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( trace.fraction < 1.0f )
	{
		cmd->forwardmove = (signed char)( ahead * 127.0f );
		cmd->rightmove = (signed char)( right * 127.0f );
	}
}

// 0x186A20: to the middle of the own quarter, half as far away as now but not closer than a third of the zone. Whose quarter
// is on the other side goes round the enemy, not through him.
static void Walk_Round( rotsBot_t *bot, usercmd_t *cmd, float zone )
{
	float		turn = From_Quarter( bot );
	const float	distance = Q_max( 0.35f * zone, 0.5f * bot->range );

	if ( fabsf( turn ) < 120.0f || !bot->round )
	{
		bot->round = turn < 0.0f ? -1 : 1;
	}
	else if ( turn * bot->round < 0.0f )
	{	// right across both ways are as long: he keeps to the one he has begun
		turn += 360.0f * bot->round;
	}

	if ( fabsf( turn ) > 60.0f )
	{
		Walk_To( bot, cmd, bot->bearing + ( turn > 0.0f ? 45.0f : -45.0f ), Com_Clamp( 0.5f * zone, 0.75f * zone, bot->range ) );
	}
	else
	{
		Walk_To( bot, cmd, bot->bearing + turn, distance );
	}
}

// Without a place: at the edge of the zone, face to the enemy, going round him.
static void Wait_Outside( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, float zone, float range )
{
	if ( level.time >= bot->sideTime )
	{
		bot->side = Q_irand( -1, 1 );
		bot->sideTime = level.time + Q_irand( 1000, 2500 );
	}
	Walk_To( bot, cmd, bot->bearing + bot->side * 20.0f, Com_Clamp( zone - ZONE_DEPTH, zone, range ) );
	Think_Force( bot, cmd, me, range );
}

// Everything a fighter does while he sees an enemy he can reach.
static void Fight( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, const gentity_t *enemy, float skill, float range )
{
	const character_t	*character = Character( me );
	const rotsPm_t		*other = BG_RotsFighter( enemy->s.number );
	const qboolean		blocking = Is_Blocking( enemy, other ), finish = Can_Finish( enemy, other );
	const qboolean		attacks = (qboolean)( BG_RotsHasFlag( me->sim, ROTSQ_ATTACK ) && !Plays( me, "ForceDefense" ) );

	if ( level.time >= bot->phaseEnds )
	{	// 0x18D740
		bot->attacks = (qboolean)!bot->attacks;
		bot->phaseEnds = level.time + 300 + (int)( flrand( 0.0f, 8000.0f ) * ( bot->attacks ? character->aggression : 1.0f - character->aggression ) );
	}
	if ( attacks || !bot->attackTime )
	{
		bot->attackTime = level.time;
	}
	Count_Parries( bot, me, other, blocking );
	if ( range < HEAL_ENDS || me->sim->health < bot->health )
	{
		bot->healUntil = 0;
	}
	bot->health = me->sim->health;
	if ( Think_Trouble( bot, cmd, me, skill ) )
	{
		bot->combo[0] = '\0';
		bot->at = 0;
		bot->healUntil = 0;
		return;
	}
	Think_Block( bot, character, skill, range, Is_Attacking( enemy, other ), Swing_Of( enemy, other ) );
	Think_Defence( bot, character, skill, me, other );
	if ( level.time < bot->blockUntil && !attacks )
	{
		cmd->buttons |= BUTTON_BLOCK;
		bot->combo[0] = '\0';
		bot->at = 0;
		bot->healUntil = bot->buttonsEnd = bot->runEnd = bot->jumpEnd = 0;
		return;
	}
	if ( level.time < bot->healUntil )
	{
		return;
	}
	if ( !bot->place && !attacks && !bot->combo[bot->at] )
	{
		Wait_Outside( bot, cmd, me, character->zone, range );
		return;
	}
	if ( range > NEAR_RANGE )
	{
		cmd->forwardmove = 127;
		if ( bot->shares && fabsf( From_Quarter( bot ) ) > 15.0f )
		{	// into the own quarter on the way to him
			Walk_Round( bot, cmd, character->zone );
		}
		Think_Force( bot, cmd, me, range );
		if ( range < NEAR_RANGE * 1.6f && ( !bot->shares || fabsf( From_Quarter( bot ) ) <= 45.0f ) && bot->attacks && !bot->combo[bot->at] && level.time >= bot->keyTime )
		{
			Choose_Combo( bot, me, blocking, finish );
		}
	}
	else
	{
		cmd->forwardmove = (signed char)( range < 45.0f ? 0 : 64 );
		Think_Force( bot, cmd, me, range );
		if ( bot->attacks )
		{
			if ( !bot->combo[bot->at] && level.time >= bot->keyTime + 150 )
			{
				Choose_Combo( bot, me, blocking, finish );
			}
		}
		else
		{	// goes round the target while it waits
			if ( level.time >= bot->sideTime )
			{
				bot->side = Q_irand( -1, 1 );
				bot->sideTime = level.time + Q_irand( 500, 1500 );
			}
			cmd->forwardmove = 0;
			cmd->rightmove = (signed char)( bot->side * 100 );
			if ( bot->shares && fabsf( From_Quarter( bot ) ) > 15.0f )
			{
				Walk_Round( bot, cmd, character->zone );
			}
		}
	}
	Play_Combo( bot, me );
}

// The enemy is in sight, but there is no straight way to him: block, defend and use the Force from here. qfalse: go on on
// the paths of the map.
static qboolean Fight_From_Afar( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, const gentity_t *enemy, float skill, float range )
{
	const character_t	*character = Character( me );
	const rotsPm_t		*other = BG_RotsFighter( enemy->s.number );

	Think_Block( bot, character, skill, range, Is_Attacking( enemy, other ), Swing_Of( enemy, other ) );
	Think_Defence( bot, character, skill, me, other );
	if ( level.time < bot->blockUntil )
	{
		cmd->buttons |= BUTTON_BLOCK;
		bot->healUntil = bot->holdEnds = 0;
		return qtrue;
	}
	if ( level.time >= bot->healUntil && level.time >= bot->holdEnds && bot->edge > EDGE_NEAR )
	{
		Think_Force( bot, cmd, me, range );
	}
	return (qboolean)( cmd->generic_cmd || level.time < bot->healUntil || level.time < bot->holdEnds );
}

/*
==================
G_RotsBotCommand

Called with the finished command of a bot. qfalse: there is nobody to fight, or no straight way to him. Then the command
stays as it is but for the buttons that would swing at nothing.
==================
*/
qboolean G_RotsBotCommand( int clientNum, float skill, usercmd_t *cmd, vec3_t viewangles )
{
	gentity_t		*self = &g_entities[clientNum];
	const rotsPm_t	*me = BG_RotsFighter( clientNum );
	rotsBot_t		*bot = &bots[clientNum];
	gentity_t		*enemy;
	usercmd_t		press;
	float			range;
	qboolean		reaches, near;

	if ( !me || self->health <= 0 )
	{	// a dead one presses attack to come back: that stays with the normal code
		memset( bot, 0, sizeof( *bot ) );
		return qfalse;
	}
	if ( bot->lastTime > level.time || level.time - bot->lastTime > 2000 )
	{
		memset( bot, 0, sizeof( *bot ) );
		bot->forceTime = level.time + Q_irand( 1000, 4000 );
	}
	bot->lastTime = level.time;
	cmd->buttons &= ~( BUTTON_ATTACK | BUTTON_ALT_ATTACK | BUTTON_FORCEPOWER | BUTTON_FORCEGRIP | BUTTON_FORCE_LIGHTNING
		| BUTTON_FORCE_DRAIN | BUTTON_BLOCK | BUTTON_WALKING );
	cmd->generic_cmd = cmd->generic_cmd == GENCMD_ENGAGE_DUEL ? GENCMD_ENGAGE_DUEL : 0;

	enemy = Enemy( self, me );
	self->enemy = self->s.eType == ET_NPC && enemy ? enemy : self->enemy;
	me->sim->ai = lists[clientNum] || standStill ? 0 : 1;		// who plays a list plays it like a player: no counter by chance
	if ( lists[clientNum] || standStill )
	{
		if ( enemy )
		{
			Look( cmd, viewangles, self, enemy );
		}
		if ( lists[clientNum] )
		{
			Play_Keys( clientNum, lists[clientNum], cmd );
		}
		else
		{
			cmd->forwardmove = cmd->rightmove = cmd->upmove = 0;
		}
		return qtrue;
	}
	skill = Com_Clamp( 1.0f, 5.0f, skill );
	range = enemy ? Range( self, enemy ) : 0.0f;
	if ( enemy )
	{
		const character_t	*character = Character( me );
		vec3_t				from;

		VectorSubtract( self->client->ps.origin, enemy->client->ps.origin, from );
		Take_Place( clientNum, enemy->s.number, range, vectoyaw( from ), character->most, character->zone,
			(qboolean)( BG_RotsHasFlag( me->sim, ROTSQ_REACTION ) || BG_RotsHasFlag( me->sim, ROTSQ_KNOCKDOWN ) ) );
	}
	else
	{
		bot->place = bot->enemy = 0;
	}
	press = *cmd;
	press.buttons &= ~BUTTON_USE;
	press.upmove = press.forwardmove = press.rightmove = 0;
	reaches = (qboolean)( enemy && Way_Is_Free( bot, self, enemy ) );
	near = (qboolean)( enemy && range <= NEAR_RANGE && Height( self, enemy ) <= BLADE_HEIGHT );
	if ( enemy && !reaches )
	{
		bot->aroundUntil = level.time + 500;
	}
	if ( !near && ( !reaches || level.time < bot->aroundUntil ) )
	{
		qboolean	busy = Think_Trouble( bot, &press, me, skill );		// gets up or free, whoever is near

		bot->combo[0] = '\0';
		bot->at = 0;
		Walk_Check( bot, self, qfalse );
		if ( busy )
		{
			bot->healUntil = 0;
		}
		else if ( enemy )
		{
			busy = Fight_From_Afar( bot, &press, me, enemy, skill, range );
			if ( busy )
			{
				Look( &press, viewangles, self, enemy );
			}
		}
		else
		{
			busy = Rest( bot, &press, self, me );
		}
		if ( busy )
		{
			Add_Pressed( bot, &press );
			*cmd = press;
		}
		return busy;
	}
	Look( &press, viewangles, self, enemy );
	Fight( bot, &press, me, enemy, skill, range );
	if ( !reaches )
	{	// he stands on a box, or behind a gap: strike from here
		press.forwardmove = press.rightmove = 0;
		bot->jumpEnd = bot->runEnd = 0;
	}
	Walk_Check( bot, self, (qboolean)( press.forwardmove == 127 && !BG_RotsHasFlag( me->sim, ROTSQ_ATTACK )
		&& !BG_RotsHasFlag( me->sim, ROTSQ_REACTION ) && !BG_RotsHasFlag( me->sim, ROTSQ_FORCE_ATTACK ) && !Plays( me, "Force" ) ) );
	Add_Pressed( bot, &press );
	*cmd = press;
	return qtrue;
}

// Out of a fight: after the enemy it does not see any more, to the goal a script has set, or after its leader.
static void Npc_Walk( gentity_t *self, usercmd_t *cmd )
{
	gentity_t	*goal = self->enemy, *leader = self->client->leader;

	if ( goal )
	{
		if ( NPCS.NPCInfo->goalEntity && NPCS.NPCInfo->goalEntity != goal )
		{	// NPC_ClearGoal comes back to it when the enemy is dead
			NPCS.NPCInfo->lastGoalEntity = NPCS.NPCInfo->goalEntity;
		}
		NPCS.NPCInfo->goalEntity = goal;
		NPCS.NPCInfo->goalRadius = 48;
	}
	else
	{
		goal = UpdateGoal();		// tells the script when it is reached
		if ( !goal && leader && leader->inuse && leader->client && leader->health > 0 && Range( self, leader ) > 100.0f )
		{
			NPCS.NPCInfo->goalEntity = goal = leader;
			NPCS.NPCInfo->goalRadius = 80;
		}
	}
	if ( !goal )
	{
		return;
	}
	NPC_MoveToGoal( qtrue );
	NPC_UpdateAngles( qtrue, qtrue );
	cmd->forwardmove = NPCS.ucmd.forwardmove;
	cmd->rightmove = NPCS.ucmd.rightmove;
	cmd->upmove = NPCS.ucmd.upmove;
	cmd->angles[YAW] = NPCS.ucmd.angles[YAW];
}

/*
==================
G_RotsNpcThink

Takes the place of the behaviour states of an NPC. It fights like the bots. qfalse: not such a fighter.
==================
*/
qboolean G_RotsNpcThink( gentity_t *self )
{
	const float	skill = Com_Clamp( 1.0f, 5.0f, 1.0f + 2.0f * g_npcspskill.integer );
	gentity_t	*before = self->enemy;
	usercmd_t	cmd;
	vec3_t		angles;
	qboolean	busy;

	if ( !BG_RotsFighter( self->s.number ) || self->health <= 0 )
	{
		return qfalse;
	}
	self->nextthink = level.time + 1;		// in every frame of the server, like a player
	if ( self->enemy && ( !NPC_ValidEnemy( self->enemy ) || !G_RotsMayHurt( self, self->enemy ) ) )
	{
		self->enemy = NULL;
	}
	memset( &cmd, 0, sizeof( cmd ) );
	VectorCopy( self->client->ps.viewangles, angles );
	cmd.angles[YAW] = ANGLE2SHORT( angles[YAW] ) - self->client->ps.delta_angles[YAW];
	busy = G_RotsBotCommand( self->s.number, skill, &cmd, angles );
	// the client asks this number who is a friend; "npc spawn" leaves it empty
	self->s.teamowner = standStill || ( self->enemy && self->enemy->client && self->enemy->client->playerTeam == self->client->playerTeam )
		? NPCTEAM_FREE : self->client->playerTeam;
	if ( before && self->enemy != before && NPCS.NPCInfo->goalEntity == before )
	{
		NPC_ClearGoal();		// back to where it was going
	}
	if ( !busy )
	{
		Npc_Walk( self, &cmd );
	}
	cmd.weapon = WP_SABER;
	cmd.serverTime = level.time;
	ClientThink( self->s.number, &cmd );
	return qtrue;
}
