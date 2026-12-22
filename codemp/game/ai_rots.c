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

#define SEES_RANGE		700.0f		// game units
#define NEAR_RANGE		95.0f		// attacks reach this far with their own steps
#define FORCE_NEAR		170.0f
#define PRESS_MSEC		60
#define MAX_COMBO		5

typedef struct character_s {
	const char	*name;
	float		block;				// chance for each swing
	float		blockRange;
	float		aggression;
} character_t;

static const character_t characters[] = {
	{ "OldObiWan",		0.7f, 100.0f, 1.0f },
	{ "ObiWan",			1.0f, 100.0f, 0.9f },
	{ "Grievous",		0.0f, 250.0f, 1.0f },
	{ "",				1.0f, 100.0f, 1.0f },
};

typedef struct combo_s {
	const char	*keys;				// f fast, s strong, c critical, g both: grab, b block and towards: shunt
	float		weight;
	qboolean	opens;				// against a block
} combo_t;

static const combo_t combos[] = {
	{ "f",		1.0f, qfalse },
	{ "ff",		2.0f, qfalse },
	{ "fff",	3.0f, qfalse },
	{ "ffff",	2.0f, qfalse },
	{ "ffs",	2.0f, qfalse },
	{ "fs",		2.0f, qtrue },
	{ "fffs",	2.0f, qfalse },
	{ "s",		1.0f, qtrue },
	{ "ss",		2.0f, qtrue },
	{ "sf",		1.0f, qfalse },
	{ "sss",	1.0f, qtrue },
	{ "c",		1.0f, qtrue },
	{ "g",		1.0f, qtrue },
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
	int			forceTime;
	int			holdButtons;		// a Force key that stays down
	int			holdEnds;
	int			sideTime;
	int			side;
	int			mashTime;
	int			riseTime;
} rotsBot_t;

static rotsBot_t bots[MAX_GENTITIES];		// NPCs too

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
	return (qboolean)( other->s.eType != ET_NPC || other->enemy == self || other->client->enemyTeam == NPCTEAM_PLAYER
		|| other->client->playerTeam == NPCTEAM_FREE );
}

// The nearest one, with a liking for the one that is fought already and for who can be finished.
static gentity_t *Enemy( const gentity_t *self, const rotsPm_t *me )
{
	gentity_t	*best = NULL;
	float		bestValue = SEES_RANGE;
	int			i;

	for ( i = 0; i < level.num_entities; i++ )
	{
		gentity_t		*other = &g_entities[i];
		const rotsPm_t	*fighter;
		float			value;

		if ( !other->inuse || !other->client || other == self || other->health <= 0 || ( other->s.eType != ET_PLAYER && other->s.eType != ET_NPC )
			|| ( i < MAX_CLIENTS && other->client->sess.sessionTeam == TEAM_SPECTATOR )
			|| fabsf( other->client->ps.origin[2] - self->client->ps.origin[2] ) > 150.0f || !G_RotsMayHurt( self, other ) || !Hostile( self, other ) )
		{
			continue;
		}
		value = Range( self, other );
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
		if ( value < bestValue && Sees( self, other ) )
		{
			bestValue = value;
			best = other;
		}
	}
	return best;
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

// 0x17C9D0: moves that open a block count twice against one, ten times once it has held four blows.
static void Choose_Combo( rotsBot_t *bot, qboolean blocking, float force )
{
	const float	opens = blocking ? ( bot->parried >= 4 ? 10.0f : 2.0f ) : 1.0f;
	float		sum = 0.0f, pick;
	int			i;

	for ( i = 0; i < (int)ARRAY_LEN( combos ); i++ )
	{
		sum += combos[i].weight * ( combos[i].opens ? opens : 1.0f );
	}
	pick = flrand( 0.0f, sum );
	for ( i = 0; i < (int)ARRAY_LEN( combos ) - 1; i++ )
	{
		pick -= combos[i].weight * ( combos[i].opens ? opens : 1.0f );
		if ( pick <= 0.0f )
		{
			break;
		}
	}
	Q_strncpyz( bot->combo, combos[i].keys[0] == 'c' && force < 300.0f ? "ff" : combos[i].keys, sizeof( bot->combo ) );
	bot->at = 0;
}

static void Play_Combo( rotsBot_t *bot )
{
	int	buttons;

	if ( !bot->combo[bot->at] || level.time < bot->keyTime )
	{
		return;
	}
	switch ( bot->combo[bot->at++] )
	{
	case 's':	buttons = BUTTON_ALT_ATTACK;					break;
	case 'c':	buttons = BUTTON_USE;							break;
	case 'g':	buttons = BUTTON_ATTACK | BUTTON_ALT_ATTACK;	break;
	default:	buttons = BUTTON_ATTACK;						break;
	}
	Press( bot, buttons, PRESS_MSEC );
	bot->keyTime = level.time + Q_irand( 240, 360 );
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
	if ( attacking && bot->willBlock && range <= character->blockRange * 1.3f && level.time - bot->swingTime >= 320 - 45 * (int)skill )
	{
		bot->blockUntil = level.time + 150;
	}
}

static void Think_Force( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, float range, float force )
{
	if ( level.time < bot->forceTime || force < 350.0f )
	{
		return;
	}
	bot->forceTime = level.time + Q_irand( 2500, 7000 );
	if ( range > 380.0f && me->sim->health < me->sim->healthMax * 0.55f )
	{
		cmd->generic_cmd = GENCMD_FORCE_HEAL;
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

// Held, stunned or blade against blade: whoever presses faster gets out. On the ground: up again after a moment.
static qboolean Think_Trouble( rotsBot_t *bot, usercmd_t *cmd, const rotsPm_t *me, float skill )
{
	const rotsSim_t	*sim = me->sim;

	if ( sim->heldBy >= 0 || sim->stunned || BG_RotsHasFlag( sim, ROTSQ_SABER_LOCK ) )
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
==================
G_RotsBotCommand

Called with the finished command of a bot. Out of a fight only the buttons that would swing at nothing are taken away.
==================
*/
void G_RotsBotCommand( int clientNum, float skill, usercmd_t *cmd, vec3_t viewangles )
{
	gentity_t			*self = &g_entities[clientNum];
	const rotsPm_t		*me = BG_RotsFighter( clientNum );
	rotsBot_t			*bot = &bots[clientNum];
	const character_t	*character;
	const rotsPm_t		*other;
	gentity_t			*enemy;
	float				range, force;
	qboolean			attacking, blocking;

	if ( !me || self->health <= 0 )
	{	// a dead one presses attack to come back: that stays with the normal code
		memset( bot, 0, sizeof( *bot ) );
		return;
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
	if ( !enemy )
	{
		bot->combo[0] = '\0';
		return;
	}
	character = Character( me );
	other = BG_RotsFighter( enemy->s.number );
	skill = Com_Clamp( 1.0f, 5.0f, skill );
	range = Range( self, enemy );
	force = me->sim->force;
	attacking = Is_Attacking( enemy, other );
	blocking = Is_Blocking( enemy, other );
	cmd->buttons &= ~BUTTON_USE;
	cmd->upmove = 0;
	cmd->rightmove = 0;
	Look( cmd, viewangles, self, enemy );

	if ( level.time >= bot->phaseEnds )
	{	// 0x18D740
		bot->attacks = (qboolean)!bot->attacks;
		bot->phaseEnds = level.time + 300 + (int)( flrand( 0.0f, 8000.0f ) * ( bot->attacks ? character->aggression : 1.0f - character->aggression ) );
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

	if ( Think_Trouble( bot, cmd, me, skill ) )
	{
		bot->combo[0] = '\0';
	}
	else
	{
		Think_Block( bot, character, skill, range, attacking, Swing_Of( enemy, other ) );
		if ( level.time < bot->blockUntil && !BG_RotsHasFlag( me->sim, ROTSQ_ATTACK ) )
		{
			cmd->buttons |= BUTTON_BLOCK;
			cmd->forwardmove = 0;
			bot->combo[0] = '\0';
		}
		else if ( range > NEAR_RANGE )
		{
			cmd->forwardmove = 127;
			Think_Force( bot, cmd, me, range, force );
			if ( range < NEAR_RANGE * 1.6f && bot->attacks && !bot->combo[bot->at] && level.time >= bot->keyTime )
			{
				Choose_Combo( bot, blocking, force );
			}
		}
		else
		{
			cmd->forwardmove = (signed char)( range < 45.0f ? 0 : 64 );
			Think_Force( bot, cmd, me, range, force );
			if ( bot->attacks )
			{
				if ( !bot->combo[bot->at] && level.time >= bot->keyTime + 150 )
				{
					Choose_Combo( bot, blocking, force );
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
			}
		}
		Play_Combo( bot );
	}
	if ( level.time < bot->holdEnds )
	{
		cmd->buttons |= bot->holdButtons;
	}
	if ( level.time < bot->buttonsEnd )
	{
		cmd->buttons |= bot->buttons;
	}
}

/*
==================
G_RotsNpcThink

Takes the place of the behaviour states of an NPC. It fights like the bots; whom it does not see any more it follows on the
paths of the map. qfalse: not such a fighter.
==================
*/
qboolean G_RotsNpcThink( gentity_t *self )
{
	const float	skill = Com_Clamp( 1.0f, 5.0f, 1.0f + 2.0f * g_npcspskill.integer );
	usercmd_t	cmd;
	vec3_t		angles;

	if ( !BG_RotsFighter( self->s.number ) || self->health <= 0 )
	{
		return qfalse;
	}
	self->nextthink = level.time + 1;		// in every frame of the server, like a player
	if ( self->enemy && !NPC_ValidEnemy( self->enemy ) )
	{
		self->enemy = NULL;
	}
	memset( &cmd, 0, sizeof( cmd ) );
	VectorCopy( self->client->ps.viewangles, angles );
	cmd.angles[YAW] = ANGLE2SHORT( angles[YAW] ) - self->client->ps.delta_angles[YAW];
	G_RotsBotCommand( self->s.number, skill, &cmd, angles );
	if ( self->enemy && !cmd.buttons && !cmd.forwardmove && !cmd.rightmove && Range( self, self->enemy ) > NEAR_RANGE * 2.0f )
	{
		NPCS.NPCInfo->goalEntity = self->enemy;
		NPCS.NPCInfo->goalRadius = 48;
		NPC_MoveToGoal( qtrue );
		NPC_UpdateAngles( qtrue, qtrue );
		cmd.forwardmove = NPCS.ucmd.forwardmove;
		cmd.rightmove = NPCS.ucmd.rightmove;
		cmd.upmove = NPCS.ucmd.upmove;
		cmd.angles[YAW] = NPCS.ucmd.angles[YAW];
	}
	cmd.weapon = WP_SABER;
	cmd.serverTime = level.time;
	ClientThink( self->s.number, &cmd );
	return qtrue;
}
