/*
===========================================================================
Copyright (C) 2013 - 2026, NicJK contributors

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

// bg_rots_rules.c -- the combat rules of Revenge of the Sith: who is hit, how hard, and what both do then
//
// The numbers and the order of the rules come from the original; the addresses name the function that was read. A
// fighter's own tick (bg_rots.c) only writes down what is dangerous and what its script wants from others. This file
// takes those records once both sides have reached the tick, so ping does not decide an exchange.

#include "qcommon/q_shared.h"
#include "bg_rots.h"

#define TICK_SECONDS			( 1.0f / ROTS_TICKS )
#define FARTHEST_REACH			400.0f		// map units from the feet to the end of any volume
#define SWEEP_STEPS				8
#define TWO_HITS				2			// one-hit and grab sequences take the first blow only
#define FULL_RATING				1000.0f
#define MASTERFUL_TICKS			( 20 * ROTS_TICKS )
#define RATING_PATIENCE			( 10 * ROTS_TICKS )
#define PUSH_SPEED				1500.0f		// game units a second, 0x2697C0

#define FORCE_LEVEL				2			// Versus gives everybody the third level of all powers
#define FORCE_RANGE				600.0f		// game units
#define FORCE_ARC				90.0f		// degrees, whole
#define HOLD_RANGE				612.0f
#define FLING_GRAVITY			192.0f		// half of it: the thrown one is counted to come down at the end, but falls earlier
#define HELD_DROP				36.0f		// from the height he is held at
#define TENTH					( ROTS_TICKS / 10 )

typedef enum {
	TYPE_OTHER,
	TYPE_SABER,
	TYPE_FORCE,
	TYPE_THIRD,
	TYPE_SHOT,
	TYPE_FIFTH,
	TYPE_PAIR,
	TYPE_BALL			// a shock wave or a flying ball; 0 in the original
} damageType_t;

typedef struct rotsBlast_s {	// a spawned volume whose move has no row of its own
	int			type;			// rotsObject_t.type
	int			power;
	float		damage;
	const char	*reaction;		// NULL = the table of the body tells
} rotsBlast_t;

#define ORDER_HOLD			0x2BCA00
#define ORDER_GRAB			0x172E00
#define ORDER_RELEASE		0x172E20
#define ORDER_PARTNER_PLAY	0x174B40
#define DEEPEST_ORDER		4			// a sequence can start the partner's, and that one something of its own
#define PAIR_FRESH			2			// ticks: his own sequence may be ordered a moment after the grab
#define PAIR_ALONE			5			// ticks that somebody plays one half of a pair without the other

typedef struct rotsRules_s {	// what every step needs
	const rotsData_t		*data;
	const rotsRulesEnv_t	*env;
	int64_t					tick;
	const rotsBlast_t		*blast;		// what hits right now is one of these
} rotsRules_t;

/*
===========================================================================
SMALL HELPERS
===========================================================================
*/

static qboolean Flag( const uint32_t flags[2], int flag ) {
	return flags[flag >> 5] >> ( flag & 31 ) & 1 ? qtrue : qfalse;
}

// He plays one half of a sequence made for two and nobody has let go.
static qboolean In_Pair( const rotsFight_t *fight ) {
	return Flag( fight->sim.flags, ROTSQ_GRAB ) || Flag( fight->sim.flags, ROTSQ_GRAB_REACT ) ? qtrue : qfalse;
}

static void Goes_On_Alone( rotsFight_t *fight ) {
	fight->sim.flags[0] &= ~( 1u << ROTSQ_GRAB | 1u << ROTSQ_GRAB_REACT );
}

static qboolean Victim_Listed( const uint32_t *victims, int entity ) {
	return victims[entity >> 5] >> ( entity & 31 ) & 1 ? qtrue : qfalse;
}

static void Victim_List( uint32_t *victims, int entity ) {
	victims[entity >> 5] |= 1u << ( entity & 31 );
}

static rotsTick_t *Record( rotsFight_t *fight, int64_t tick ) {
	rotsTick_t	*record;

	if ( tick < 0 ) {
		return NULL;
	}
	record = &fight->ticks[tick % ROTS_KEPT_TICKS];
	return record->tick == tick ? record : NULL;
}

// Between two movement steps the tick that runs has no record yet: this is the last one that has.
static const rotsTick_t *Newest( rotsFight_t *fight ) {
	int	i;

	for ( i = 0; i < ROTS_KEPT_TICKS; i++ ) {
		const rotsTick_t	*record = Record( fight, fight->sim.tick - i );

		if ( record ) {
			return record;
		}
	}
	return NULL;
}

static rotsFight_t *Fighter( const rotsRules_t *rules, int entity ) {
	return entity >= 0 ? rules->env->fighter( rules->env->env.user, entity ) : NULL;
}

// The world as one fighter sees it: the callbacks leave him out of the others.
static const rotsEnv_t *World( const rotsRules_t *rules, int entity ) {
	const rotsEnv_t	*world = rules->env->asks ? rules->env->asks( rules->env->env.user, entity ) : NULL;

	return world ? world : &rules->env->env;
}

static float YawTo( const vec3_t from, const vec3_t to ) {
	return RAD2DEG( atan2f( to[1] - from[1], to[0] - from[0] ) );
}

static qboolean Send( const rotsRules_t *rules, rotsFight_t *fight, rotsEvent_t event, const rotsCell_t *params, int count );

static qboolean Is_Ordered( const rotsData_t *data, const rotsTick_t *record, uint32_t address ) {
	int	i;

	for ( i = 0; i < record->numOrders; i++ ) {
		if ( record->orders[i].func != ROTS_ORDER_VAR && data->funcs[record->orders[i].func].address == address ) {
			return qtrue;
		}
	}
	return qfalse;
}

// The rules have taken this fighter out of its sequence at rules->tick. What it wrote down for later ticks never
// happened: no blow, no order, and it stands there as it does now.
static void Rewrite( const rotsRules_t *rules, rotsFight_t *fight ) {
	const rotsSim_t	*sim = &fight->sim;
	qboolean		grasped = qfalse;
	int				i;

	for ( i = 0; i < ROTS_KEPT_TICKS; i++ ) {
		rotsTick_t		*record = &fight->ticks[i];
		const int64_t	tick = i == sim->tick % ROTS_KEPT_TICKS ? sim->tick : record->tick;		// the running one gets its number at its end

		if ( tick < rules->tick ) {
			continue;
		}
		record->numVolumes = 0;
		if ( tick == rules->tick ) {
			continue;			// its orders have been carried out already
		}
		grasped |= Is_Ordered( rules->data, record, ORDER_HOLD );
		record->numOrders = 0;
		record->slot = sim->slot;
		record->attack = sim->attack;
		record->row = sim->row;
		record->starts = sim->starts;
		record->frame = sim->frame;
		record->bodyOn = sim->bodyOn;
		record->windows = sim->windows;
		record->flags[0] = sim->flags[0];
		record->flags[1] = sim->flags[1];
	}
	// the script has noted already what it has just ordered
	if ( fight->force.saber == ROTSSABER_IN_HAND ) {
		BG_RotsSetVarInt( rules->data, &fight->sim, ROTSR_SABER_THROWN, 0 );
	}
	if ( grasped ) {
		fight->sim.held = -1;
		Send( rules, fight, ROTSH_FORCE_GRASP_LOST_TARGET, NULL, 0 );
	}
}

// The end of the old sequence and the beginning of the new one give orders of their own: they form and end the pairs, and
// some reactions kill there. Nobody will find them in a record, so they are carried out now.
static void Asked_Begin( const rotsRules_t *rules, rotsFight_t *fight, rotsTick_t *asked ) {
	const rotsTick_t	*stood = Newest( fight );

	if ( stood ) {
		*asked = *stood;
	} else {
		memset( asked, 0, sizeof( *asked ) );
	}
	asked->tick = rules->tick;
	asked->numOrders = asked->numVolumes = asked->lost = 0;
}

static void Asked_Run( const rotsRules_t *rules, rotsFight_t *fight, rotsTick_t *asked ) {
	static int		depth;
	const rotsSim_t	*sim = &fight->sim;

	asked->slot = sim->slot;
	asked->attack = sim->attack;
	asked->row = sim->row;
	asked->starts = sim->starts;
	asked->frame = sim->frame;
	asked->yaw = sim->yaw;
	asked->flags[0] = sim->flags[0];
	asked->flags[1] = sim->flags[1];
	if ( asked->numOrders && depth < DEEPEST_ORDER ) {
		depth++;
		BG_RotsRunOrders( rules->data, rules->env, fight, asked );
		depth--;
	}
}

static qboolean Start( const rotsRules_t *rules, rotsFight_t *fight, int slot, int blend, int start, int target ) {
	rotsLink_t	link;
	rotsTick_t	asked;

	if ( slot < 0 || slot == ROTS_NONE ) {
		return qfalse;
	}
	fight->sim.numQueued = 0;		// what he has asked for before would still come first (0x49D860): this has the last word
	memset( &link, 0, sizeof( link ) );
	link.slot = (uint16_t)slot;
	link.kind = ROTSLINK_REACTION;
	link.blend = (int16_t)blend;
	link.start = (int16_t)start;
	link.target = (int16_t)target;
	link.speed = 1.0f;
	Asked_Begin( rules, fight, &asked );
	if ( !BG_RotsStart( rules->data, &fight->sim, World( rules, fight->sim.entity ), &asked, &link ) ) {
		return qfalse;
	}
	Rewrite( rules, fight );
	fight->begunFor = (int16_t)target;
	fight->begunTick = rules->tick;
	Asked_Run( rules, fight, &asked );
	return qtrue;
}

// Everybody is a record for the test: a fighter as it was in this tick, others as they are now.
static const rotsTick_t *Body( const rotsRules_t *rules, const rotsEnv_t *world, int entity, int64_t tick, rotsTick_t *made ) {
	rotsFight_t	*fight = Fighter( rules, entity );
	rotsOther_t	other;

	if ( fight ) {
		const rotsTick_t	*record = Record( fight, tick );

		return record ? record : Newest( fight );		// nobody has heard of him for a while
	}
	if ( !world->other( world->user, entity, &other ) ) {
		return NULL;
	}
	memset( made, 0, sizeof( *made ) );
	made->tick = tick;
	made->slot = made->attack = made->row = ROTS_NONE;
	VectorCopy( other.origin, made->origin );
	made->yaw = other.yaw;
	made->bodyRadius = other.radius;
	made->bodyHeight = other.height;
	made->bodyOn = other.alive;
	return made;
}

/*
===========================================================================
WHERE CAPSULES MEET
===========================================================================
*/

static void Between( const vec3_t from, const vec3_t to, float part, vec3_t out ) {
	vec3_t	way;

	VectorSubtract( to, from, way );
	VectorMA( from, part, way, out );
}

// Nearest points of two segments; returns the square of their distance, point is the one on the first.
static float Segments_Distance( const vec3_t a, const vec3_t b, const vec3_t c, const vec3_t d, vec3_t point ) {
	vec3_t	first, second, between, other;
	float	lengthA, lengthC, across, alongA, alongC, divisor, s, t;

	VectorSubtract( b, a, first );
	VectorSubtract( d, c, second );
	VectorSubtract( a, c, between );
	lengthA = DotProduct( first, first );
	lengthC = DotProduct( second, second );
	alongC = DotProduct( second, between );
	alongA = DotProduct( first, between );
	across = DotProduct( first, second );
	divisor = lengthA * lengthC - across * across;

	s = divisor > 0.0001f ? Com_Clamp( 0.0f, 1.0f, ( across * alongC - alongA * lengthC ) / divisor ) : 0.0f;
	t = lengthC > 0.0001f ? ( across * s + alongC ) / lengthC : 0.0f;
	if ( t < 0.0f || t > 1.0f || lengthC <= 0.0001f ) {
		t = Com_Clamp( 0.0f, 1.0f, t );
		s = lengthA > 0.0001f ? Com_Clamp( 0.0f, 1.0f, ( across * t - alongA ) / lengthA ) : 0.0f;
	}
	VectorMA( a, s, first, point );
	VectorMA( c, t, second, other );
	return DistanceSquared( point, other );
}

// The original asks once for each picture, with thick capsules, and only where they stand (0xA57E0 > 0xADA40). Here
// the way between two ticks is followed, so a slow server misses nothing: a choice of NicJK.
qboolean BG_RotsSweep( const rotsVolume_t *before, const rotsVolume_t *now, const rotsTick_t *victimBefore, const rotsTick_t *victimNow, vec3_t point ) {
	const float	reach = now->radius + victimNow->bodyRadius;
	int			steps = 1;
	int			i;

	if ( before ) {
		const float	way = Q_max( Distance( before->a, now->a ), Distance( before->b, now->b ) );

		steps = Com_Clampi( 1, SWEEP_STEPS, (int)ceilf( way / Q_max( reach * 0.5f, 1.0f ) ) );
	}
	for ( i = 1; i <= steps; i++ ) {
		const float	part = (float)i / steps;
		vec3_t		a, b, feet, low, high;

		VectorCopy( now->a, a );
		VectorCopy( now->b, b );
		VectorCopy( victimNow->origin, feet );
		if ( before ) {
			Between( before->a, now->a, part, a );
			Between( before->b, now->b, part, b );
		}
		if ( victimBefore ) {
			Between( victimBefore->origin, victimNow->origin, part, feet );
		}
		VectorCopy( feet, low );
		VectorCopy( feet, high );
		low[2] += Q_min( victimNow->bodyRadius, victimNow->bodyHeight * 0.5f );
		high[2] += Q_max( victimNow->bodyHeight - victimNow->bodyRadius, victimNow->bodyHeight * 0.5f );
		if ( Segments_Distance( a, b, low, high, point ) <= reach * reach ) {
			return qtrue;
		}
	}
	return qfalse;
}

// 0x1562E0: quarters of 90 degrees around the victim; in the air only front and back.
static uint32_t Location( const vec3_t origin, float yaw, const uint32_t flags[2], const vec3_t attackerOrigin, qboolean blocking ) {
	const float	angle = AngleNormalize180( YawTo( origin, attackerOrigin ) - yaw );
	uint32_t	location = ROTSLOC_MID;

	if ( Flag( flags, ROTSQ_IN_AIR ) || Flag( flags, ROTSQ_SUSPENDED ) ) {
		location |= ROTSLOC_AIR | ( fabsf( angle ) < 90.0f ? ROTSLOC_FRONT : ROTSLOC_BACK );
	} else if ( fabsf( angle ) <= 45.0f ) {
		location |= ROTSLOC_FRONT;
	} else if ( fabsf( angle ) > 135.0f ) {
		location |= ROTSLOC_BACK;
	} else {
		location |= angle > 0.0f ? ROTSLOC_LEFT : ROTSLOC_RIGHT;
	}
	return blocking ? location | ROTSLOC_BLOCK : location;
}

uint32_t BG_RotsLocation( const rotsTick_t *victim, const vec3_t attackerOrigin, qboolean blocking ) {
	return Location( victim->origin, victim->yaw, victim->flags, attackerOrigin, blocking );
}

// Test an external melee guard without starting a reaction. Struck uses the
// last recorded position with the current yaw and flags, including air rules.
qboolean BG_RotsCanParry( rotsFight_t *fight, const vec3_t from ) {
	const rotsSim_t		*sim = &fight->sim;
	const rotsTick_t	*body;

	if ( sim->dead || !Flag( sim->flags, ROTSQ_BLOCK ) || Flag( sim->flags, ROTSQ_LOCKED ) ) {
		return qfalse;
	}
	body = Newest( fight );
	return (qboolean)( body && !( Location( body->origin, sim->yaw, sim->flags, from, qtrue ) & ROTSLOC_BACK ) );
}

/*
===========================================================================
WHAT THE TABLES SAY
===========================================================================
*/

typedef struct rotsAnswer_s {	// put together from the files that were asked; what one leaves open the next one fills
	const rotsReact_t	*first;				// the first rule that fitted
	const rotsReact_t	*reaction;			// the one that names the victim's reaction, or NULL
	int					attackerReaction;	// name or ROTS_NONE
	int					damage;				// as in the table, -1 = open
	qboolean			timed;
	rotsReactDefault_t	timing;
	qboolean			pushed;
	int					momentum[4];
	qboolean			lengthened;
	int					length[2];
} rotsAnswer_t;

typedef struct rotsBlow_s {		// the question
	const rotsSim_t		*attacker;		// NULL: not one of ours
	const rotsSim_t		*victim;
	const uint32_t		*victimFlags;
	int					victimSlot;
	int					attack;
	const rotsRow_t		*row;			// may be NULL
	uint32_t			location;
	int					power;
	int					damageType;
	float				rawDamage;		// where there is no row
} rotsBlow_t;

static uint32_t Victim_Category( const rotsData_t *data, const rotsBlow_t *blow ) {
	static const struct { int flag; uint32_t category; } flags[] = {
		{ ROTSQ_REACTION, ROTSC_REACTION },
		{ ROTSQ_ALT_STANCE, ROTSC_ALT_STANCE },
		{ ROTSQ_KNOCKDOWN, ROTSC_KNOCKDOWN },
		{ ROTSQ_FACE_DOWN, ROTSC_FACE_DOWN },
		{ ROTSQ_SUSPENDED, ROTSC_SUSPENDED },
		{ ROTSQ_IN_AIR, ROTSC_IN_AIR },
		{ ROTSQ_BLOCK, ROTSC_BLOCK },
		{ ROTSQ_NON_REACTIVE, ROTSC_NON_REACTIVE },
		{ ROTSQ_SABER_LOCK, ROTSC_SABER_LOCK }
	};
	const rotsSeq_t	*seq = blow->victimSlot == ROTS_NONE ? NULL : BG_RotsSeq( data, blow->victim->cls, blow->victimSlot );
	uint32_t		category = seq ? seq->category : 0;
	size_t			i;

	for ( i = 0; i < ARRAY_LEN( flags ); i++ ) {
		if ( Flag( blow->victimFlags, flags[i].flag ) ) {
			category |= flags[i].category;
		} else {
			category &= ~flags[i].category;
		}
	}
	return category;
}

// 0x1AEDE0: the bits are four groups; where the rule names something of a group, one of its bits must be there.
static qboolean Location_Fits( uint32_t wanted, uint32_t location ) {
	static const uint32_t	groups[] = { 0x0000000F, 0x000000F0, 0x00000F00, 0xFFFFF000 };
	size_t					i;

	for ( i = 0; i < ARRAY_LEN( groups ); i++ ) {
		if ( ( wanted & groups[i] ) && !( wanted & groups[i] & location ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

static float Table_Damage( int value, const rotsBlow_t *blow ) {
	const float	normal = blow->row ? blow->row->damage : blow->rawDamage;

	if ( value >= 0 ) {
		return (float)value;
	}
	return value == -1 ? normal : normal * -( value + 1 ) * 0.01f;		// below -1: percent
}

// 0x269A90
static float Resisted_Damage( const rotsSim_t *victim, int type, float damage ) {
	const float	resistance = type >= 0 && type < (int)ARRAY_LEN( victim->resist ) ? victim->resist[type] : 0.0f;

	if ( damage <= 0.0f || resistance >= 1.0f ) {
		return 0.0f;
	}
	return damage * ( 1.0f - resistance );
}

static qboolean Move_Fits( const rotsData_t *data, const rotsReactSet_t *set, int attack, int number ) {
	int	i;

	for ( i = 0; i < set->numMoves; i++ ) {
		const rotsReactMove_t	*move = &data->moves[set->firstMove + i];

		if ( move->attack == attack && ( number < 0 || move->number == number ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean Rule_Fits( const rotsData_t *data, const rotsBlow_t *blow, const rotsReactSet_t *set, const rotsReact_t *rule, qboolean body, uint32_t category ) {
	if ( body ) {
		if ( rule->levels && !( rule->levels >> Com_Clampi( 1, 15, blow->power ) & 1 ) ) {
			return qfalse;
		}
	} else {
		const rotsClass_t	*victim = &data->classes[blow->victim->cls];

		if ( !Move_Fits( data, set, blow->attack, rule->move ) ) {
			return qfalse;
		}
		if ( ( rule->defender[0] || rule->defender[1] )
			&& !( rule->defender[0] & victim->ancestors[0] ) && !( rule->defender[1] & victim->ancestors[1] ) ) {
			return qfalse;
		}
		if ( rule->attacker ) {
			const int	cls = BG_RotsClassByName( data, ROTS_STRING( data, rule->attacker ) );

			if ( cls < 0 || !( data->classes[blow->attacker->cls].ancestors[cls >> 5] >> ( cls & 31 ) & 1 ) ) {
				return qfalse;
			}
		}
		// Somebody on the ground is only reached by rules that say so (0x1AF900 at its end).
		if ( !( rule->category & ( ROTSC_KNOCKDOWN | ROTSC_FACE_DOWN ) ) && ( category & ( ROTSC_KNOCKDOWN | ROTSC_FACE_DOWN ) ) ) {
			return qfalse;
		}
	}
	if ( !Location_Fits( rule->location, blow->location ) || ( rule->category && !( rule->category & category ) ) ) {
		return qfalse;
	}
	if ( ( rule->conditions & ROTSW_CRITICAL ) && !blow->victim->critical ) {
		return qfalse;
	}
	// 0x1539B0, 0x346430: the damage as the row or the rule has it, not what the resistance makes of it. In a duel, where blows
	// count twice, many a deadly one has the reaction of any other, and he falls when that is over.
	if ( ( rule->conditions & ROTSW_ZERO_HEALTH ) && blow->victim->health - Table_Damage( rule->damage, blow ) > 0.0f ) {
		return qfalse;
	}
	return qtrue;
}

static void Answer_Fill( rotsAnswer_t *answer, const rotsReactSet_t *set, const rotsReact_t *rule ) {
	if ( !answer->first ) {
		answer->first = rule;
	}
	if ( !answer->reaction && ( rule->numReactions || ( rule->flags & ROTSRF_NOTHING ) ) ) {
		answer->reaction = rule;
	}
	if ( answer->attackerReaction == ROTS_NONE ) {
		answer->attackerReaction = rule->attackerReaction;
	}
	if ( answer->damage == -1 ) {
		answer->damage = rule->damage;
	}
	if ( !answer->timed ) {
		answer->timed = qtrue;
		answer->timing = set->normal;
		if ( rule->flags & ROTSRF_TWEEN ) {
			memcpy( answer->timing.tween, rule->own.tween, sizeof( answer->timing.tween ) );
		}
		if ( rule->flags & ROTSRF_SKIP ) {
			memcpy( answer->timing.skip, rule->own.skip, sizeof( answer->timing.skip ) );
		}
		if ( rule->flags & ROTSRF_HOMING ) {
			memcpy( answer->timing.homing, rule->own.homing, sizeof( answer->timing.homing ) );
		}
	} else if ( !answer->timing.homing[0] && ( rule->flags & ROTSRF_HOMING ) ) {
		memcpy( answer->timing.homing, rule->own.homing, sizeof( answer->timing.homing ) );
	}
	if ( !answer->pushed && ( rule->flags & ROTSRF_MOMENTUM ) ) {
		int	i;

		answer->pushed = qtrue;
		for ( i = 0; i < 4; i++ ) {
			answer->momentum[i] = rule->momentum[i];
		}
	}
	if ( !answer->lengthened && ( rule->flags & ROTSRF_LENGTH ) ) {
		answer->lengthened = qtrue;
		answer->length[0] = rule->length[0];
		answer->length[1] = rule->length[1];
	}
}

static void Sets_Ask( const rotsData_t *data, const rotsBlow_t *blow, int first, int count, qboolean body, uint32_t category, rotsAnswer_t *answer ) {
	int	i, j;

	for ( i = first; i < first + count; i++ ) {
		const rotsReactSet_t	*set = &data->sets[i];

		for ( j = 0; j < set->numRules; j++ ) {
			const rotsReact_t	*rule = &data->rules[set->firstRule + j];

			if ( Rule_Fits( data, blow, set, rule, body, category ) ) {
				Answer_Fill( answer, set, rule );
				return;
			}
		}
	}
}

// 0x159E20: the tables of the attacker, then the one of the victim's body. qfalse = no rule fits, nothing happens.
static qboolean Tables_Ask( const rotsData_t *data, const rotsBlow_t *blow, rotsAnswer_t *answer ) {
	const rotsClass_t	*victim = &data->classes[blow->victim->cls];
	const uint32_t		category = Victim_Category( data, blow );

	memset( answer, 0, sizeof( *answer ) );
	answer->attackerReaction = ROTS_NONE;
	answer->damage = -1;
	if ( blow->attacker && blow->attack != ROTS_NONE ) {
		const rotsClass_t	*attacker = &data->classes[blow->attacker->cls];

		Sets_Ask( data, blow, attacker->firstReact, attacker->numReacts, qfalse, category, answer );
	}
	Sets_Ask( data, blow, victim->firstBody, victim->numBodies, qtrue, category, answer );
	if ( !answer->pushed && blow->row ) {
		int	i;

		for ( i = 0; i < 4; i++ ) {
			answer->momentum[i] = (int)blow->row->momentum[i];
		}
	}
	if ( !answer->momentum[0] && !answer->momentum[1] && !answer->momentum[2] ) {
		answer->momentum[2] = 1;
	}
	if ( !answer->lengthened && blow->row ) {
		answer->length[0] = blow->row->length[0];
		answer->length[1] = blow->row->length[1];
	}
	return answer->first ? qtrue : qfalse;
}

static void Blow_FromHit( const rotsData_t *data, const rotsSim_t *attacker, const rotsSim_t *victim, const rotsHit_t *hit, rotsBlow_t *blow ) {
	memset( blow, 0, sizeof( *blow ) );
	blow->attacker = attacker;
	blow->victim = victim;
	blow->victimFlags = victim->flags;
	blow->victimSlot = victim->slot;
	blow->attack = hit->attack;
	blow->row = hit->row == ROTS_NONE ? NULL : &data->rows[hit->row];
	blow->location = hit->location;
	blow->power = hit->power;
	blow->damageType = hit->damageType;
	blow->rawDamage = hit->damage;
}

const rotsReact_t *BG_RotsFindReaction( const rotsData_t *data, const rotsSim_t *attacker, const rotsSim_t *victim, const rotsHit_t *hit ) {
	rotsBlow_t		blow;
	rotsAnswer_t	answer;

	Blow_FromHit( data, attacker, victim, hit, &blow );
	Tables_Ask( data, &blow, &answer );
	return answer.reaction ? answer.reaction : answer.first;
}

float BG_RotsDamage( const rotsData_t *data, const rotsSim_t *attacker, const rotsSim_t *victim, const rotsHit_t *hit ) {
	rotsBlow_t		blow;
	rotsAnswer_t	answer;

	Blow_FromHit( data, attacker, victim, hit, &blow );
	if ( !Tables_Ask( data, &blow, &answer ) ) {
		return 0.0f;
	}
	return Resisted_Damage( victim, hit->damageType, Table_Damage( answer.damage, &blow ) );
}

qboolean BG_RotsWindowOpen( const rotsSim_t *attacker, int window ) {
	return window >= 0 && window < ROTS_MAX_WINDOWS && ( attacker->windows >> window & 1 ) ? qtrue : qfalse;
}

/*
===========================================================================
COMBAT RATING
0x269EF0 gives, 0x269500 takes, 0x281230 ends the masterful time and lets the rating fall.
===========================================================================
*/

static qboolean Rating_Counts( const rotsRules_t *rules ) {
	return rules->env->env.rules & ROTSX_RATING ? qtrue : qfalse;
}

static qboolean Is_Masterful( const rotsRules_t *rules, const rotsSim_t *sim ) {
	return Rating_Counts( rules ) && sim->masterfulTicks > 0 ? qtrue : qfalse;
}

static void Rating_Change( const rotsRules_t *rules, rotsFight_t *fight, float points ) {
	rotsSim_t	*sim = &fight->sim;

	if ( !Rating_Counts( rules ) || sim->masterfulTicks > 0 ) {
		return;
	}
	sim->rating = Com_Clamp( 0.0f, FULL_RATING, sim->rating + points );
	if ( points > 0.0f ) {
		fight->ratingIdle = 0;
	}
	if ( sim->rating >= FULL_RATING ) {
		sim->masterfulTicks = MASTERFUL_TICKS;
	}
}

static void Rating_Tick( const rotsRules_t *rules, rotsFight_t *fight ) {
	rotsSim_t	*sim = &fight->sim;

	if ( !Rating_Counts( rules ) ) {
		return;
	}
	if ( sim->masterfulTicks > 0 ) {
		if ( --sim->masterfulTicks == 0 ) {
			sim->rating = 0.0f;
			fight->ratingIdle = 0;
		}
		return;
	}
	if ( ++fight->ratingIdle > RATING_PATIENCE && sim->rating > 0.0f ) {
		const int	step = Q_min( fight->ratingIdle / RATING_PATIENCE, 4 );		// 10, 20, 30, 40 a second

		sim->rating = Q_max( 0.0f, sim->rating - 10.0f * step * TICK_SECONDS );
	}
}

static float Rating_ForHit( const uint32_t flags[2], qboolean blocked, qboolean given ) {
	float	points = given ? 10.0f : -20.0f;

	if ( Flag( flags, ROTSQ_SKILLZ ) ) {
		points = given ? 30.0f : -60.0f;
	} else if ( Flag( flags, ROTSQ_STRONG_ATTACK ) ) {
		points = given ? 20.0f : -40.0f;
	}
	return blocked ? points * 0.5f : points;
}

/*
===========================================================================
A BLOW
===========================================================================
*/

// What the reaction's own script needs for the way it flies (0x158930 > +0x550, read by 0x156840).
static void Blow_Hand( rotsSim_t *victim, const rotsAnswer_t *answer, float yaw ) {
	victim->blow[0] = (float)answer->momentum[0];
	victim->blow[1] = (float)answer->momentum[1];
	victim->blow[2] = (float)answer->momentum[2];
	victim->blowBlocked = (float)answer->momentum[3];
	victim->blowYaw = yaw;
}

// 0x158930: a list of names means one of them at random.
static int Reaction_Name( const rotsRules_t *rules, const rotsReact_t *rule, int entity ) {
	int	pick = 0;

	if ( rule->numReactions > 1 && rules->env->env.random ) {
		pick = rules->env->env.random( rules->env->env.user, rules->tick, entity, rule->firstReaction ) % rule->numReactions;
	} else if ( rule->numReactions > 1 ) {
		pick = (int)( ( (uint32_t)rules->tick * 2654435761u ^ (uint32_t)entity * 40503u ) >> 16 ) % rule->numReactions;
	}
	return rules->data->shorts[rule->firstReaction + pick];
}

// Homing of a reaction (0x158BF5): the victim turns to the attacker, or by 180 away from him, within some ticks. As for the
// attacks the original does not read the degrees a second of the row.
static void Reaction_Turn( rotsSim_t *victim, const rotsAnswer_t *answer, int attacker, const vec3_t from, const vec3_t to ) {
	rotsHoming_t	*homing = &victim->homing;

	if ( answer->timing.homing[0] <= 0 || attacker < 0 || attacker == victim->entity ) {
		return;
	}
	memset( homing, 0, sizeof( *homing ) );
	homing->target = victim->target = (int16_t)attacker;
	homing->ticks = homing->left = answer->timing.homing[0];
	homing->offset = answer->timing.homing[2];
	homing->distance = -1.0f;
	homing->bearing = YawTo( from, to );
	homing->turn = BG_RotsAngle( homing->bearing + homing->offset - victim->yaw );
	homing->place[0] = to[0];
	homing->place[1] = to[1];
}

static void Victim_React( const rotsRules_t *rules, rotsFight_t *fight, const rotsAnswer_t *answer, rotsHit_t *hit, const rotsTick_t *body, const vec3_t from ) {
	const rotsReact_t	*rule = answer->reaction;
	rotsSim_t			*victim = &fight->sim;
	const rotsSeq_t		*seq;
	int					length;

	Blow_Hand( victim, answer, YawTo( from, body->origin ) );
	if ( !rule || ( rule->flags & ROTSRF_NOTHING ) ) {
		return;
	}
	if ( rule->flags & ROTSRF_EVENT ) {
		Send( rules, fight, (rotsEvent_t)rules->data->shorts[rule->firstReaction], NULL, 0 );
		return;
	}
	hit->victimSlot = BG_RotsSlotByName( rules->data, victim->cls, Reaction_Name( rules, rule, hit->victim ) );
	if ( hit->victimSlot < 0 ) {
		hit->victimSlot = ROTS_NONE;
		return;
	}
	seq = BG_RotsSeq( rules->data, victim->cls, hit->victimSlot );
	length = seq && Flag( seq->flags, ROTSQ_BLOCK ) && answer->length[1] > 0 ? answer->length[1] : answer->length[0];
	victim->varLength = (int16_t)Q_max( length, 0 );
	if ( !Start( rules, fight, hit->victimSlot, answer->timing.tween[0], answer->timing.skip[0], hit->attacker ) ) {
		hit->victimSlot = ROTS_NONE;
		return;
	}
	victim->varLength = (int16_t)Q_max( length, 0 );
	Reaction_Turn( victim, answer, hit->attacker, body->origin, from );
}

static void Attacker_React( const rotsRules_t *rules, rotsFight_t *fight, const rotsAnswer_t *answer, rotsHit_t *hit ) {
	if ( answer->attackerReaction == ROTS_NONE ) {
		return;
	}
	fight->sim.target = (int16_t)hit->victim;		// a pair is formed with the one who was hit
	hit->attackerSlot = BG_RotsSlotByName( rules->data, fight->sim.cls, answer->attackerReaction );
	if ( hit->attackerSlot < 0 || !Start( rules, fight, hit->attackerSlot, answer->timing.tween[1], answer->timing.skip[1], hit->victim ) ) {
		hit->attackerSlot = ROTS_NONE;
	}
}

static void Hit_Clear( rotsHit_t *hit, int attacker, int victim ) {
	memset( hit, 0, sizeof( *hit ) );
	hit->attacker = attacker;
	hit->victim = victim;
	hit->attack = hit->row = ROTS_NONE;
	hit->victimSlot = hit->attackerSlot = ROTS_NONE;
}

typedef struct rotsCut_s {		// one volume of one attacker in this tick
	const rotsVolume_t	*before;
	const rotsVolume_t	*now;
	uint32_t			*victims;
	int					attack;
	int					row;
	int					type;
	int					only;		// grabs reach the target and nobody else, -1 = everybody
} rotsCut_t;

// 0x11B7E0: everything strikes from where he stands, but the blades beside the one in his right hand from where they come. That
// is their way through the last five pictures (0x114E20), against a tenth of the place that they hit.
static void Blow_Side( const rotsRules_t *rules, rotsFight_t *attacker, const rotsVolume_t *volume, const vec3_t body, const vec3_t point, vec3_t from ) {
	const rotsTick_t	*first = Record( attacker, rules->tick - 10 );
	const rotsTick_t	*last = Record( attacker, rules->tick - 2 );
	vec3_t				start, end;
	int					i;

	if ( volume->kind != ROTSV_BLADE || !volume->index || !first || !last
		|| !BG_RotsHiltAt( rules->data, &attacker->sim, first, volume->index, start )
		|| !BG_RotsHiltAt( rules->data, &attacker->sim, last, volume->index, end ) ) {
		return;
	}
	for ( i = 0; i < 2; i++ ) {
		from[i] = body[i] - ( end[i] - start[i] ) * ( ROTS_TICKS / 8.0f ) + ( point[i] - body[i] ) * 0.1f;
	}
}

static void Strike_Fighter( const rotsRules_t *rules, rotsFight_t *attacker, rotsFight_t *victim, const rotsTick_t *swing, const rotsTick_t *body, const rotsVolume_t *volume, rotsHit_t *hit ) {
	const uint32_t	swingFlags[2] = { swing->flags[0], swing->flags[1] };
	const rotsTick_t	stood = *body;		// the reactions write over the record
	vec3_t			from, side;
	rotsBlow_t		blow;
	rotsAnswer_t	answer;

	if ( victim->struckIn != body->starts ) {
		victim->struckIn = body->starts;
		victim->struck = 0;
	}
	if ( Flag( stood.flags, ROTSQ_LOCKED )
		|| ( ++victim->struck >= TWO_HITS && ( Flag( stood.flags, ROTSQ_ONE_HIT ) || Flag( stood.flags, ROTSQ_GRAB ) ) ) ) {
		return;
	}
	VectorCopy( swing->origin, from );
	VectorCopy( from, side );
	Blow_Side( rules, attacker, volume, stood.origin, hit->point, side );

	hit->blocked = Flag( stood.flags, ROTSQ_BLOCK ) && !Is_Masterful( rules, &attacker->sim );		// 0x268F40
	hit->location = BG_RotsLocation( &stood, side, hit->blocked );
	if ( hit->location & ROTSLOC_BACK ) {
		hit->blocked = qfalse;		// the tables name BLOCK only with front, left and right; for the rating
	}
	hit->power = Com_Clampi( 1, 255, rules->blast ? rules->blast->power : hit->row == ROTS_NONE ? 1 : rules->data->rows[hit->row].power );
	hit->damage = rules->blast ? rules->blast->damage : 0.0f;

	Blow_FromHit( rules->data, &attacker->sim, &victim->sim, hit, &blow );
	blow.victimFlags = stood.flags;
	blow.victimSlot = stood.slot;
	if ( !Tables_Ask( rules->data, &blow, &answer ) ) {
		return;
	}
	// 0x15A482: whom somebody has just thrown does not hurt him by touching him. Others he does; but they hurt nobody in turn.
	if ( attacker->struckBy == hit->victim && !Flag( attacker->sim.flags, ROTSQ_NON_REACTIVE ) ) {
		return;
	}
	victim->struckBy = (int16_t)hit->attacker;
	if ( attacker->secondHand ) {
		return;
	}
	if ( Flag( swingFlags, ROTSQ_REACTION ) && Flag( swingFlags, ROTSQ_ATTACK ) ) {
		victim->secondHand = 1;
	}
	hit->reaction = answer.reaction ? answer.reaction : answer.first;
	hit->damage = Flag( stood.flags, ROTSQ_SABER_LOCK ) ? 0.0f		// 0x269C20
		: Resisted_Damage( &victim->sim, hit->damageType, Table_Damage( answer.damage, &blow ) );

	if ( rules->blast && rules->blast->reaction ) {
		const int	slot = BG_RotsSlotByName( rules->data, victim->sim.cls, BG_RotsNameByText( rules->data, rules->blast->reaction ) );

		hit->victimSlot = slot >= 0 && Start( rules, victim, slot, 3, 3, hit->attacker ) ? slot : ROTS_NONE;
	} else {
		Victim_React( rules, victim, &answer, hit, &stood, from );
	}
	Attacker_React( rules, attacker, &answer, hit );
	Rating_Change( rules, attacker, Rating_ForHit( swingFlags, hit->blocked, qtrue ) );
	Rating_Change( rules, victim, Rating_ForHit( swingFlags, hit->blocked, qfalse ) );
	rules->env->hit( rules->env->env.user, hit );
}

// Somebody from another combat system. He answers by his own rules; if he parries, the attacker's blade goes back as if
// one of his own kind had blocked.
static void Strike_Other( const rotsRules_t *rules, rotsFight_t *attacker, const rotsTick_t *swing, const rotsTick_t *body, rotsHit_t *hit ) {
	const rotsRow_t	*row = hit->row == ROTS_NONE ? NULL : &rules->data->rows[hit->row];
	const uint32_t	swingFlags[2] = { swing->flags[0], swing->flags[1] };

	hit->location = BG_RotsLocation( body, swing->origin, qfalse );
	hit->power = Com_Clampi( 1, 255, rules->blast ? rules->blast->power : row ? row->power : 1 );
	hit->damage = rules->blast ? rules->blast->damage : row ? row->damage : 0.0f;
	hit->blocked = rules->env->hitOther( rules->env->env.user, hit );
	if ( hit->blocked && hit->damageType == TYPE_SABER ) {
		rotsSim_t		twin = attacker->sim;
		rotsBlow_t		blow;
		rotsAnswer_t	answer;

		memset( twin.flags, 0, sizeof( twin.flags ) );
		twin.flags[ROTSQ_BLOCK >> 5] |= 1u << ( ROTSQ_BLOCK & 31 );
		twin.health = twin.healthMax;
		hit->location = ROTSLOC_MID | ROTSLOC_FRONT | ROTSLOC_BLOCK;
		Blow_FromHit( rules->data, &attacker->sim, &twin, hit, &blow );
		if ( Tables_Ask( rules->data, &blow, &answer ) ) {
			Attacker_React( rules, attacker, &answer, hit );
		}
	}
	Rating_Change( rules, attacker, Rating_ForHit( swingFlags, hit->blocked, qtrue ) );
}

static void Strike( const rotsRules_t *rules, rotsFight_t *attacker, const rotsTick_t *swing, int entity, const rotsTick_t *body, const rotsCut_t *cut, const vec3_t point, qboolean met ) {
	rotsFight_t	*victim = Fighter( rules, entity );
	rotsHit_t	hit;

	Hit_Clear( &hit, attacker->sim.entity, entity );
	hit.attack = (uint16_t)cut->attack;
	hit.row = (uint16_t)cut->row;
	hit.damageType = cut->type;
	hit.met = met ? 1 : 0;
	VectorCopy( point, hit.point );
	if ( victim ) {
		Strike_Fighter( rules, attacker, victim, swing, body, cut->now, &hit );
	} else {
		Strike_Other( rules, attacker, swing, body, &hit );
	}
}

// A blow without an attack of ours: only the table of the body is asked. from NULL = right in front of him.
static qboolean Struck( const rotsRules_t *rules, rotsFight_t *fight, int attacker, const vec3_t from, int power, float damage, qboolean blockable ) {
	const rotsTick_t	*body = Newest( fight );
	rotsTick_t			stood;
	rotsHit_t			hit;
	rotsBlow_t			blow;
	rotsAnswer_t		answer;
	vec3_t				ahead;

	if ( !body || fight->sim.dead || BG_RotsHasFlag( &fight->sim, ROTSQ_LOCKED ) ) {
		return qfalse;
	}
	stood = *body;
	stood.slot = fight->sim.slot;
	stood.starts = fight->sim.starts;
	stood.yaw = fight->sim.yaw;
	stood.flags[0] = fight->sim.flags[0];
	stood.flags[1] = fight->sim.flags[1];
	if ( !from ) {
		ahead[0] = stood.origin[0] + cosf( DEG2RAD( stood.yaw ) );
		ahead[1] = stood.origin[1] + sinf( DEG2RAD( stood.yaw ) );
		ahead[2] = stood.origin[2];
		from = ahead;
	}
	Hit_Clear( &hit, attacker, fight->sim.entity );
	hit.damage = damage;
	hit.damageType = TYPE_OTHER;
	hit.power = Com_Clampi( 1, 255, power );
	hit.location = BG_RotsLocation( &stood, from, blockable && Flag( stood.flags, ROTSQ_BLOCK ) );
	hit.blocked = ( hit.location & ROTSLOC_BLOCK ) && !( hit.location & ROTSLOC_BACK );
	Blow_FromHit( rules->data, NULL, &fight->sim, &hit, &blow );
	fight->struckBy = attacker >= 0 && attacker < ENTITYNUM_WORLD ? (int16_t)attacker : -1;
	if ( Tables_Ask( rules->data, &blow, &answer ) ) {
		Victim_React( rules, fight, &answer, &hit, &stood, from );
	}
	return hit.blocked ? qtrue : qfalse;
}

// A blow from another combat system lands on a fighter. damage is final, of 1000; the caller takes it off. qtrue = blocked.
qboolean BG_RotsStruck( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, int attacker, const vec3_t from, int power, float damage, qboolean blockable ) {
	const rotsRules_t	rules = { data, env, fight->sim.tick - 1 };		// the running tick is not over yet

	return Struck( &rules, fight, attacker, from, power, damage, blockable );
}

// From outside, for the console and the tests: with everything the sequence orders where it starts.
qboolean BG_RotsFightStart( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, int slot, int target ) {
	const rotsRules_t	rules = { data, env, fight->sim.tick - 1 };

	if ( target >= 0 ) {
		fight->sim.target = (int16_t)target;		// whom it may grab
	}
	if ( !Start( &rules, fight, slot, ROTS_BY_DEFAULT, ROTS_BY_DEFAULT, target ) ) {
		return qfalse;
	}
	if ( In_Pair( fight ) ) {
		fight->alone = INT16_MIN;		// one half of a pair is to be looked at
	}
	return qtrue;
}

/*
===========================================================================
VOLUMES AGAINST BODIES
===========================================================================
*/

static const rotsVolume_t *Volume_Before( const rotsTick_t *record, const rotsVolume_t *volume ) {
	int	i;

	if ( !record || volume->fresh ) {
		return NULL;
	}
	for ( i = 0; i < record->numVolumes; i++ ) {
		if ( record->volumes[i].kind == volume->kind && record->volumes[i].index == volume->index ) {
			return &record->volumes[i];
		}
	}
	return NULL;
}

static void Volume_Test( const rotsRules_t *rules, rotsFight_t *attacker, const rotsTick_t *swing, const rotsCut_t *cut ) {
	const rotsEnv_t	*world = World( rules, attacker->sim.entity );
	int				near[32];
	const int		count = world->others( world->user, cut->now->a, FARTHEST_REACH, near, ARRAY_LEN( near ) );
	int				i;

	for ( i = 0; i < count; i++ ) {
		const int			entity = near[i];
		rotsTick_t			made, madeBefore;
		const rotsTick_t	*body, *bodyBefore;
		vec3_t				point;

		if ( entity == attacker->sim.entity || Victim_Listed( cut->victims, entity ) || ( cut->only >= 0 && entity != cut->only ) ) {
			continue;
		}
		body = Body( rules, world, entity, rules->tick, &made );
		if ( !body || !body->bodyOn || !rules->env->mayHurt( rules->env->env.user, attacker->sim.entity, entity ) ) {
			continue;
		}
		if ( rules->env->meets && cut->type == TYPE_SABER && cut->now->kind == ROTSV_BLADE && cut->row != ROTS_NONE && cut->only < 0
			&& !Fighter( rules, entity ) && !Is_Masterful( rules, &attacker->sim )
			&& rules->env->meets( rules->env->env.user, attacker->sim.entity, entity, cut->before, cut->now, rules->data->rows[cut->row].power, point ) ) {
			Victim_List( cut->victims, entity );
			Strike( rules, attacker, swing, entity, body, cut, point, qtrue );
			continue;
		}
		bodyBefore = Body( rules, world, entity, rules->tick - 1, &madeBefore );
		if ( !BG_RotsSweep( cut->before, cut->now, bodyBefore, body, point ) ) {
			continue;
		}
		Victim_List( cut->victims, entity );
		Strike( rules, attacker, swing, entity, body, cut, point, qfalse );
	}
}

static void Swing_Test( const rotsRules_t *rules, rotsFight_t *attacker ) {
	const rotsTick_t	*record = Record( attacker, rules->tick );
	const rotsTick_t	*before = Record( attacker, rules->tick - 1 );
	rotsTick_t			swing;
	int					i;

	if ( !record || !record->numVolumes ) {
		return;
	}
	swing = *record;		// a hit may take the attacker out of his sequence; what touched in this tick still counts
	if ( attacker->swing != swing.starts ) {
		attacker->swing = swing.starts;
		memset( attacker->bladeVictims, 0, sizeof( attacker->bladeVictims ) );
		memset( attacker->limbVictims, 0, sizeof( attacker->limbVictims ) );
	}
	for ( i = 0; i < swing.numVolumes; i++ ) {
		const rotsVolume_t	*volume = &swing.volumes[i];
		rotsCut_t			cut;

		memset( &cut, 0, sizeof( cut ) );
		cut.now = volume;
		cut.before = Volume_Before( before, volume );
		cut.attack = volume->attack;
		cut.row = volume->attack == swing.attack ? swing.row : BG_RotsRowByAttack( rules->data, attacker->sim.cls, volume->attack );
		cut.only = -1;
		if ( volume->kind == ROTSV_BLADE ) {
			cut.type = TYPE_SABER;
			cut.victims = attacker->bladeVictims[volume->index % ROTS_MAX_BLADES];
			if ( volume->fresh ) {
				memset( cut.victims, 0, sizeof( attacker->bladeVictims[0] ) );		// 0x11ABE0
			}
		} else {
			cut.type = TYPE_OTHER;
			cut.victims = attacker->limbVictims;		// all limbs share one, 0x15D0B0
		}
		if ( cut.row != ROTS_NONE && ( rules->data->rows[cut.row].flags & ROTSA_GRAB ) ) {
			cut.only = attacker->sim.target >= 0 ? attacker->sim.target : MAX_GENTITIES;
		}
		Volume_Test( rules, attacker, &swing, &cut );
	}
}

/*
===========================================================================
SPAWNED VOLUMES: shock waves, blasts (0x2EA700)

They hit with the name and the row of the move that sent them (0x148B60), as a shot does. Everybody is hit once.
===========================================================================
*/

#define LAST_BOLT		15			// types 0 to 15 are shots of a blaster, Grievous' are 14 and 15
#define BURST_TYPE		46			// the second ball of Cin Drallig: where it hits a wave spreads, 10 to 120 units in 15 ticks
#define BURST_FROM		10.0f
#define BURST_TO		120.0f
#define BURST_SECONDS	0.25f

// Of the moves that spawn something only "Fury_Attack_Whirlwind" has no row. r_projectile.csv knows the volumes by their own
// names: FORCE_VORTEX draws everybody near, FORCE_SHOCKWAVE throws them. [I: that this table is meant for it]
static const rotsBlast_t blasts[] = {
	{ 33, 5, 100.0f, NULL },
	{ 35, 1, 0.0f, "ForcePull_Vortex" }
};

static const rotsBlast_t *Blast_ForType( int type ) {
	size_t	i;

	for ( i = 0; i < ARRAY_LEN( blasts ); i++ ) {
		if ( blasts[i].type == type ) {
			return &blasts[i];
		}
	}
	return NULL;
}

static void Spawned_Place( const rotsData_t *data, const rotsSpawned_t *spawned, int64_t tick, rotsVolume_t *out ) {
	const rotsObject_t	*object = &data->objects[spawned->object];
	const float			grows = spawned->burst ? BURST_SECONDS : object->growSeconds;		// it lives on at its full size
	const float			from = spawned->burst ? BURST_FROM : object->radius, to = spawned->burst ? BURST_TO : object->endRadius;
	const int			ahead = object->type <= LAST_BOLT ? 1 : 0;		// a shot flies in the tick in which it is fired
	const float			seconds = Q_max( tick - spawned->since + ahead, 0 ) * TICK_SECONDS;
	const float			part = grows > 0.0f ? Com_Clamp( 0.0f, 1.0f, seconds / grows ) : 1.0f;

	memset( out, 0, sizeof( *out ) );
	out->kind = ROTSV_OBJECT;
	out->radius = ( from + ( to - from ) * part ) * ROTS_UNIT;
	VectorMA( spawned->origin, object->kind == ROTSO_FLIES && !spawned->burst ? object->speed * ROTS_UNIT * seconds : 0.0f, spawned->direction, out->a );
	VectorCopy( out->a, out->b );
}

static void Spawned_Tell( const rotsRules_t *rules, const rotsFight_t *owner, int index ) {
	if ( rules->env->spawned ) {
		rules->env->spawned( rules->env->env.user, owner->sim.entity, index, &rules->data->objects[owner->spawned[index].object] );
	}
}

// A ball has met a wall or somebody.
static void Spawned_End( const rotsRules_t *rules, rotsFight_t *owner, int index, const vec3_t at ) {
	rotsSpawned_t	*spawned = &owner->spawned[index];

	if ( rules->data->objects[spawned->object].type == BURST_TYPE && !spawned->burst ) {
		spawned->burst = 1;
		spawned->since = rules->tick;
		VectorCopy( at, spawned->origin );
		memset( spawned->victims, 0, sizeof( spawned->victims ) );
	} else {
		spawned->since = 0;
	}
	Spawned_Tell( rules, owner, index );
}

static qboolean Any_Victim( const uint32_t *victims ) {
	int	i;

	for ( i = 0; i < ROTS_VICTIM_WORDS; i++ ) {
		if ( victims[i] ) {
			return qtrue;
		}
	}
	return qfalse;
}

// 0x17A850( object, bone and way from it, yaw and pitch against the body, 0 ). Way: right, up, ahead.
static void Order_SpawnAttack( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	const float			scale = BG_RotsSize( data, &fight->sim ) * ROTS_UNIT;
	const rotsSlot_t	*slot = BG_RotsSlot( data, fight->sim.cls, tick->slot );
	const float			yaw = DEG2RAD( tick->yaw ), ahead = args[4].f * ROTS_UNIT, right = args[2].f * ROTS_UNIT;
	vec3_t				bone, unused, angles;
	rotsSpawned_t		*spawned = NULL;
	float				radius;
	int					i;

	for ( i = 0; i < ROTS_MAX_SPAWNED && !spawned; i++ ) {
		spawned = fight->spawned[i].since ? NULL : &fight->spawned[i];
	}
	if ( !spawned || (uint32_t)args[0].i >= data->num[ROTSL_OBJECTS] ) {
		return;
	}
	if ( !slot || slot->clip >= data->num[ROTSL_CLIPS] || !BG_RotsTrackAt( data, slot->clip, ROTSTRACK_PLACE, args[1].i, tick->frame, bone, unused, &radius ) ) {
		VectorSet( bone, 0.0f, 0.0f, tick->bodyHeight * 0.6f / scale );
	}
	memset( spawned, 0, sizeof( *spawned ) );
	spawned->since = tick->tick;
	spawned->object = (uint16_t)args[0].i;
	spawned->attack = tick->attack;
	spawned->row = tick->row;
	spawned->origin[0] = tick->origin[0] + ( bone[0] * cosf( yaw ) - bone[1] * sinf( yaw ) ) * scale + ahead * cosf( yaw ) + right * sinf( yaw );
	spawned->origin[1] = tick->origin[1] + ( bone[0] * sinf( yaw ) + bone[1] * cosf( yaw ) ) * scale + ahead * sinf( yaw ) - right * cosf( yaw );
	spawned->origin[2] = tick->origin[2] + bone[2] * scale + args[3].f * ROTS_UNIT;
	VectorSet( angles, -args[6].f, tick->yaw - args[5].f, 0.0f );
	AngleVectors( angles, spawned->direction, NULL, NULL );
	Spawned_Tell( &rules, fight, i - 1 );
}

static void Spawned_Test( const rotsRules_t *rules, rotsFight_t *owner ) {
	const rotsEnv_t	*world = World( rules, owner->sim.entity );
	int				i;

	for ( i = 0; i < ROTS_MAX_SPAWNED; i++ ) {
		rotsSpawned_t		*spawned = &owner->spawned[i];
		const rotsObject_t	*object;
		rotsVolume_t		now, before;
		rotsTick_t			swing;
		rotsCut_t			cut;
		rotsRules_t			with = *rules;
		qboolean			flies;

		if ( !spawned->since || rules->tick < spawned->since ) {
			continue;
		}
		flies = rules->data->objects[spawned->object].kind == ROTSO_FLIES ? qtrue : qfalse;
		object = &rules->data->objects[spawned->object];
		if ( ( rules->tick - spawned->since - 0.5f ) * TICK_SECONDS > ( spawned->burst ? BURST_SECONDS : object->seconds ) ) {
			spawned->since = 0;
			Spawned_Tell( rules, owner, i );
			continue;
		}
		Spawned_Place( rules->data, spawned, rules->tick, &now );
		Spawned_Place( rules->data, spawned, rules->tick - 1, &before );
		before.radius = now.radius;
		if ( flies && !spawned->burst && world->blocked( world->user, before.a, now.a ) ) {
			Spawned_End( rules, owner, i, before.a );
			continue;
		}

		memset( &swing, 0, sizeof( swing ) );
		swing.tick = rules->tick;
		swing.attack = spawned->attack;
		swing.row = spawned->row;
		VectorCopy( now.a, swing.origin );

		memset( &cut, 0, sizeof( cut ) );
		cut.now = &now;
		cut.before = rules->tick > spawned->since ? &before : NULL;
		cut.victims = spawned->victims;
		cut.attack = spawned->attack;
		cut.row = spawned->row;
		cut.type = object->type <= LAST_BOLT ? TYPE_SHOT : TYPE_BALL;
		cut.only = -1;
		with.blast = spawned->row == ROTS_NONE ? Blast_ForType( object->type ) : NULL;
		Volume_Test( &with, owner, &swing, &cut );
		if ( flies && !spawned->burst && object->endRadius <= object->radius && Any_Victim( spawned->victims ) ) {
			Spawned_End( rules, owner, i, now.a );
		}
	}
}

/*
===========================================================================
PUSHES ON THEIR WAY
0x2697C0: everybody in the area is pushed, one after the other, the farther the later.
===========================================================================
*/

typedef struct pushRow_s {
	float	object;			// speed of things, not used here
	float	speed;			// of fighters, game units a second
	float	damage;
} pushRow_t;

// 0x6466F8: level, step of the distance, strength of the victim
static const pushRow_t pushTable[3][4][4] = {
	{
		{ { 600, 264, 1.0f }, { 420, 156, 0.75f }, { 180, 60, 0.25f }, { 300, 120, 0.5f } },
		{ { 420, 156, 0.75f }, { 300, 120, 0.5f }, { 0, 0, 0.1f }, { 180, 60, 0.25f } },
		{ { 300, 120, 0.5f }, { 180, 60, 0.25f }, { 0, 0, 0 }, { 0, 0, 0.1f } },
		{ { 180, 60, 0.25f }, { 0, 0, 0.1f }, { 0, 0, 0 }, { 0, 0, 0 } }
	},
	{
		{ { 960, 312, 1.3f }, { 600, 264, 1.0f }, { 300, 120, 0.5f }, { 420, 156, 0.75f } },
		{ { 600, 264, 1.0f }, { 420, 156, 0.75f }, { 180, 60, 0.25f }, { 300, 120, 0.5f } },
		{ { 420, 156, 0.75f }, { 300, 120, 0.5f }, { 0, 0, 0.1f }, { 180, 60, 0.25f } },
		{ { 300, 120, 0.5f }, { 180, 60, 0.25f }, { 0, 0, 0 }, { 0, 0, 0.1f } }
	},
	{
		{ { 960, 312, 1.3f }, { 960, 312, 1.3f }, { 420, 156, 0.75f }, { 600, 264, 1.0f } },
		{ { 960, 312, 1.3f }, { 600, 264, 1.0f }, { 300, 120, 0.5f }, { 420, 156, 0.75f } },
		{ { 600, 264, 1.0f }, { 420, 156, 0.75f }, { 180, 60, 0.25f }, { 300, 120, 0.5f } },
		{ { 420, 156, 0.75f }, { 300, 120, 0.5f }, { 0, 0, 0.1f }, { 180, 60, 0.25f } }
	}
};
static const float	pushDamage[3] = { 20.0f, 30.0f, 40.0f };

// The handler's own orders are carried out now; the sequence it wants starts with the fighter's next tick.
static qboolean Send( const rotsRules_t *rules, rotsFight_t *fight, rotsEvent_t event, const rotsCell_t *params, int count ) {
	rotsTick_t	asked;

	Asked_Begin( rules, fight, &asked );
	if ( !BG_RotsEvent( rules->data, &fight->sim, World( rules, fight->sim.entity ), &asked, event, params, count ) ) {
		return qfalse;
	}
	Rewrite( rules, fight );
	Asked_Run( rules, fight, &asked );
	return qtrue;
}

static void Damage_Give( const rotsRules_t *rules, int attacker, rotsFight_t *victim, float amount, int type );

// 0x267D60
static void Push_Arrive( const rotsRules_t *rules, rotsFight_t *owner, const rotsPush_t *push ) {
	rotsFight_t			*victim = Fighter( rules, push->victim );
	const pushRow_t		*row;
	rotsOther_t			from, to;
	rotsCell_t			params[4];
	vec3_t				way;

	if ( !rules->env->mayHurt( rules->env->env.user, owner->sim.entity, push->victim ) ) {
		return;			// much can happen while it is under way
	}
	if ( !victim ) {
		rotsHit_t	hit;

		Hit_Clear( &hit, owner->sim.entity, push->victim );
		hit.damageType = TYPE_FORCE;
		hit.power = Q_max( 1, FORCE_LEVEL + 1 - push->step );
		rules->env->hitOther( rules->env->env.user, &hit );
		return;
	}
	if ( victim->sim.immune & ROTSIMMUNE_PUSH ) {
		return;
	}
	if ( !World( rules, push->victim )->other( World( rules, push->victim )->user, owner->sim.entity, &from )
		|| !World( rules, owner->sim.entity )->other( World( rules, owner->sim.entity )->user, push->victim, &to ) ) {
		return;
	}
	row = &pushTable[FORCE_LEVEL][push->step][rules->data->classes[victim->sim.cls].forceClass & 3];
	VectorSubtract( to.origin, from.origin, way );
	way[2] = 0.0f;
	VectorNormalize( way );
	Damage_Give( rules, owner->sim.entity, victim, row->damage * pushDamage[FORCE_LEVEL], TYPE_FORCE );
	params[0].i = owner->sim.entity;
	params[1].i = push->step;
	params[2].f = fabsf( AngleNormalize180( YawTo( to.origin, from.origin ) - victim->sim.yaw ) );
	params[3].i = FORCE_LEVEL;
	VectorClear( victim->sim.blow );
	Send( rules, victim, ROTSH_FORCE_PUSHED, params, 4 );
	if ( row->speed ) {
		VectorScale( way, row->speed, victim->sim.velocity );
		victim->sim.knockedBack = 1;
		victim->sim.friction = 100.0f;			// 0x267FDF
		victim->sim.ownFriction = 1;
	}
}

static void Pushes_Run( const rotsRules_t *rules, rotsFight_t *owner ) {
	int	i;

	for ( i = 0; i < ROTS_MAX_PUSHES; i++ ) {
		rotsPush_t	*push = &owner->pushes[i];

		if ( push->victim >= 0 && push->tick && push->tick <= rules->tick ) {
			const rotsPush_t	arrived = *push;

			push->victim = -1;
			push->tick = 0;
			Push_Arrive( rules, owner, &arrived );
		}
	}
}

/*
===========================================================================
ORDERS
What a script asked for that reaches beyond its own fighter.
===========================================================================
*/

static void Pair_End( const rotsRules_t *rules, rotsFight_t *fight ) {
	rotsFight_t	*partner = Fighter( rules, fight->sim.partner );

	if ( partner && partner->sim.partner == fight->sim.entity ) {
		partner->sim.partner = -1;
		partner->sim.leads = 0;
	}
	fight->sim.partner = -1;
	fight->sim.leads = 0;
}

// 0x1A72C0: a pair lasts as long as both are in sequences made for one and know of each other. The one who is held moves as
// fast as his holder.
static void Pair_Check( const rotsRules_t *rules, rotsFight_t *fight ) {
	const rotsFight_t	*partner = Fighter( rules, fight->sim.partner );

	if ( fight->sim.partner < 0 ) {
		return;
	}
	if ( !partner || partner->sim.partner != fight->sim.entity || ( rules->tick >= fight->pairTick + PAIR_FRESH
		&& !BG_RotsHasFlag( &fight->sim, ROTSQ_GRAB ) && !BG_RotsHasFlag( &fight->sim, ROTSQ_GRAB_REACT ) ) ) {
		Pair_End( rules, fight );
	} else if ( !fight->sim.leads ) {
		fight->sim.speed = partner->sim.speed;
	}
}

// 0x1A72C0 at its end: whoever plays his half without the other one is taken out of it by a light blow from the front that
// costs nothing (0x0A6720). So ends, for example, the wrong answer to a kick out of a block shunt. Only a pair that plays
// together clears the count: who is left alone again before that falls out at once.
static void Pair_Alone( const rotsRules_t *rules, rotsFight_t *fight ) {
	const rotsFight_t	*partner = Fighter( rules, fight->sim.partner );

	if ( !In_Pair( fight ) ) {
		fight->alone = Q_max( fight->alone, 0 );
		return;
	}
	if ( fight->begunTick == rules->tick ) {				// what somebody else began for him plays from the next tick on
		return;
	}
	if ( partner && partner->sim.partner == fight->sim.entity && In_Pair( partner ) ) {
		fight->alone = 0;
		return;
	}
	if ( fight->alone < PAIR_ALONE ) {
		fight->alone++;
	}
	if ( fight->alone == PAIR_ALONE ) {
		Struck( rules, fight, -1, NULL, 1, 0.0f, qfalse );
	}
}

// He died in a move of these two and has a new life already, but the move goes on, and the next one ends it. Nothing in it is
// meant for the new life. (The original knows no return.)
static qboolean Is_Back( const rotsFight_t *fight, int entity ) {
	return (qboolean)( fight->lost == entity && (uint16_t)( fight->sim.starts - fight->lostIn ) <= 1 );
}

// 0x1A7620 asks for his partner, his target and the one who struck him, in this order, and knows only two fighters. Here
// a third one may be his target. What two have begun they do with each other.
static rotsFight_t *Grab_Whom( const rotsRules_t *rules, const rotsFight_t *fight ) {
	const int	asked[] = { fight->begunTick == rules->tick ? fight->begunFor : -1, fight->sim.partner, fight->letGoTick == rules->tick ? fight->letGo : -1, fight->sim.target, fight->struckBy };
	size_t		i;

	for ( i = 0; i < ARRAY_LEN( asked ); i++ ) {
		rotsFight_t	*other = Fighter( rules, asked[i] );

		if ( other && other != fight && ( i < 3 || !Is_Back( fight, asked[i] ) ) ) {
			return other;
		}
	}
	return NULL;
}

static void Order_Grab( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*victim = Grab_Whom( &rules, fight );

	(void)args;
	if ( !victim || ( fight->sim.partner == victim->sim.entity && fight->sim.leads )		// whom the first blow has killed is held as well
		|| ( !victim->sim.dead && !env->mayHurt( env->env.user, fight->sim.entity, victim->sim.entity ) ) ) {
		return;
	}
	Pair_End( &rules, fight );
	Pair_End( &rules, victim );
	fight->sim.partner = (int16_t)victim->sim.entity;
	fight->sim.leads = 1;
	victim->sim.partner = (int16_t)fight->sim.entity;
	victim->sim.leads = 0;
	victim->struckBy = (int16_t)fight->sim.entity;		// 0x1A782C
	fight->pairTick = victim->pairTick = tick->tick;
}

// 0x1A7590: he who has just begun something new with him is not let go.
static void Order_Release( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*partner = Fighter( &rules, fight->sim.partner );

	(void)args;
	if ( partner && partner->sim.partner == fight->sim.entity && partner->sim.ticks > 0 ) {
		Goes_On_Alone( partner );
	}
	if ( partner ) {
		fight->letGo = fight->sim.partner;
		fight->letGoTick = tick->tick;
	}
	Pair_End( &rules, fight );
}

// name, blend, start frame, only if he has me as target, entity
static void Order_PartnerPlay( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*partner = Fighter( &rules, args[4].i > 0 ? args[4].i : fight->sim.partner );
	int					name, wait;

	if ( !partner ) {
		partner = Fighter( &rules, fight->sim.target );
		if ( partner && Is_Back( fight, partner->sim.entity ) ) {
			return;
		}
	}
	if ( !partner || partner == fight || ( args[3].i && partner->sim.target != fight->sim.entity ) ) {
		return;
	}
	name = BG_RotsNameByText( data, ROTS_STRING( data, args[0].u ) );
	wait = partner->sim.tick < tick->tick;		// his own tick is still to come: both are to stay at the same frame
	if ( name >= 0 ) {
		Start( &rules, partner, BG_RotsSlotByName( data, partner->sim.cls, name ), Q_max( args[1].i, wait ), args[2].i, fight->sim.entity );
	}
}

static void Damage_Give( const rotsRules_t *rules, int attacker, rotsFight_t *victim, float amount, int type ) {
	const rotsTick_t	*stood = Newest( victim );
	rotsHit_t			hit;

	Hit_Clear( &hit, attacker, victim->sim.entity );
	hit.damageType = type;
	hit.damage = Resisted_Damage( &victim->sim, type, amount );
	hit.power = 1;
	if ( stood ) {
		VectorCopy( stood->origin, hit.point );
		hit.point[2] += stood->bodyHeight * 0.6f;
	}
	rules->env->hit( rules->env->env.user, &hit );
}

// 0x2BB460: the sequence of a victim hurts its own fighter, at the frame where the partner's blade is there
static void Order_Damage( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	const int			by = fight->sim.partner >= 0 ? fight->sim.partner : fight->struckBy >= 0 ? fight->struckBy : fight->sim.target;

	Damage_Give( &rules, by, fight, args[0].f, args[1].i );
	if ( args[1].i == TYPE_PAIR ) {
		Rating_Change( &rules, fight, -40.0f );
	}
}

// 0x2BBC10: amount and type for the target
static void Order_DamageTarget( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*victim = Fighter( &rules, fight->sim.target );

	if ( victim ) {
		Damage_Give( &rules, fight->sim.entity, victim, args[0].f, args[1].i );
	}
}

// 0x17ACA0
static void Order_ClearLimbVictims( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	(void)data;
	(void)env;
	(void)tick;
	(void)args;
	memset( fight->limbVictims, 0, sizeof( fight->limbVictims ) );
}

// 0x2BBF30
static void Order_RatingClock( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	(void)data;
	(void)env;
	(void)tick;
	(void)args;
	fight->ratingIdle = 0;
}

/*
===========================================================================
THE FORCE
What the powers do to others. Prices, windows and the choice of a victim are in bg_rots_force.c.
===========================================================================
*/

static qboolean Force_Meets( const rotsRules_t *rules, const rotsFight_t *fight, int victim, float range ) {
	const rotsEnv_t	*world = World( rules, fight->sim.entity );
	rotsOther_t		self, other;

	return (qboolean)( victim >= 0 && world->other( world->user, fight->sim.entity, &self ) && world->other( world->user, victim, &other )
		&& other.alive && Distance( self.origin, other.origin ) <= range * ROTS_UNIT );
}

// 0x2BC9D0: angle
// 0x2697C0: nobody waits for a second push
static qboolean Push_Pending( const rotsRules_t *rules, int victim ) {
	int	i, k;

	for ( i = 0; i < ENTITYNUM_WORLD; i++ ) {
		const rotsFight_t	*owner = rules->env->fighter( rules->env->env.user, i );

		for ( k = 0; owner && k < ROTS_MAX_PUSHES; k++ ) {
			if ( owner->pushes[k].victim == victim ) {
				return qtrue;
			}
		}
	}
	return qfalse;
}

static void Order_Push( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	const rotsEnv_t		*world = World( &rules, fight->sim.entity );
	int					victims[ROTS_MAX_PUSHES];
	const int			count = BG_RotsForceVictims( world, fight->sim.entity, tick->yaw, args[0].f, FORCE_ARC, FORCE_RANGE, victims, ROTS_MAX_PUSHES );
	int					i, k, wait;

	if ( env->pushes ) {
		env->pushes( env->env.user, fight->sim.entity );
	}
	for ( i = 0; i < count; i++ ) {
		rotsFight_t	*victim = Fighter( &rules, victims[i] );
		rotsOther_t	other;
		float		distance;

		if ( !env->mayHurt( env->env.user, fight->sim.entity, victims[i] ) || !world->other( world->user, victims[i], &other ) ) {
			continue;
		}
		if ( victim ) {		// 0x282C70: now, not when it reaches him
			Rating_Change( &rules, victim, -5.0f );
			victim->struckBy = (int16_t)fight->sim.entity;
		}
		if ( Push_Pending( &rules, victims[i] ) ) {
			continue;
		}
		distance = Distance( tick->origin, other.origin ) / ROTS_UNIT;
		for ( k = 0; k < ROTS_MAX_PUSHES && fight->pushes[k].victim >= 0; k++ ) {
		}
		if ( k < ROTS_MAX_PUSHES ) {
			fight->pushes[k].victim = (int16_t)victims[i];
			fight->pushes[k].step = distance < 120.0f ? 0 : distance < 240.0f ? 1 : distance < 360.0f ? 2 : 3;
			wait = (int)( distance / PUSH_SPEED * ROTS_TICKS );		// this tick counts too
			fight->pushes[k].tick = tick->tick + ( env->arrives ? env->arrives( env->env.user, wait ) : wait );
		}
	}
}

// 0x282140 and 0x268440. how: 0 = thrown, 1 = thrown on his face, 2 = dropped, 3 = torn away
static void Hold_End( const rotsRules_t *rules, rotsFight_t *holder, int how, float distance, float yaw ) {
	static const float	fast[4] = { 720.0f, 600.0f, 360.0f, 360.0f };
	rotsFight_t			*victim = Fighter( rules, holder->sim.held );
	rotsCell_t			params[2];
	float				speed, time;

	holder->sim.held = -1;
	holder->sim.heldTicks = 0;
	if ( victim && victim->sim.heldBy == holder->sim.entity ) {
		victim->sim.heldBy = -1;
		victim->struckBy = (int16_t)holder->sim.entity;
		params[0].i = how;
		params[1].i = FORCE_LEVEL;
		Send( rules, victim, ROTSH_FORCE_THROWN, params, 2 );
		if ( distance > 0.0f ) {			// 0x284200, 0x0F2BC0
			speed = fast[rules->data->classes[victim->sim.cls].forceClass & 3];
			time = distance / speed;
			victim->sim.velocity[0] = cosf( DEG2RAD( yaw ) ) * speed;
			victim->sim.velocity[1] = sinf( DEG2RAD( yaw ) ) * speed;
			victim->sim.velocity[2] = 0.5f * FLING_GRAVITY * time - HELD_DROP / time;
			victim->sim.knockedBack = 1;
		}
	}
	if ( how > 1 ) {
		Send( rules, holder, how == 3 ? ROTSH_FORCE_GRASP_BROKEN : ROTSH_FORCE_GRASP_LOST_TARGET, NULL, 0 );
	}
}

// 0x2BCA00: entity
static void Order_Hold( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*victim = Fighter( &rules, args[0].i );
	rotsCell_t			from;

	fight->sim.held = -1;
	if ( !victim || victim == fight || victim->sim.dead || victim->sim.heldBy >= 0 || ( victim->sim.immune & ROTSIMMUNE_GRIP )
		|| BG_RotsHasFlag( &victim->sim, ROTSQ_LOCKED ) || !env->mayHurt( env->env.user, fight->sim.entity, args[0].i ) ) {
		Send( &rules, fight, ROTSH_FORCE_GRASP_LOST_TARGET, NULL, 0 );
		return;
	}
	Pair_End( &rules, victim );
	fight->sim.held = (int16_t)args[0].i;
	fight->sim.heldTicks = 0;
	victim->sim.heldBy = (int16_t)fight->sim.entity;
	victim->sim.heldTicks = 0;
	from.i = fight->sim.entity;
	Send( &rules, victim, ROTSH_FORCE_GRASPED, &from, 1 );
	Rating_Change( &rules, victim, -30.0f );
}

// 0x2BCB80: distance, direction in the world, may he fly face first. The hand of the thrower is free already.
static void Order_Fling( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*victim;
	int					i;

	for ( i = 0; fight->sim.held < 0 && i < ENTITYNUM_WORLD; i++ ) {
		rotsFight_t	*other = env->fighter( env->env.user, i );

		if ( other && other->sim.heldBy == fight->sim.entity ) {
			fight->sim.held = (int16_t)i;
		}
	}
	victim = Fighter( &rules, fight->sim.held );
	Hold_End( &rules, fight, victim && args[2].i && fabsf( AngleDelta( args[1].f, victim->sim.yaw ) ) < 45.0f, args[0].f, args[1].f );
}

// 0x2BD0F0: the held one breaks free
static void Order_BreakFree( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*holder = Fighter( &rules, fight->sim.heldBy );
	rotsCell_t			params[2];

	(void)args;
	if ( holder ) {
		holder->sim.held = (int16_t)fight->sim.entity;
		Hold_End( &rules, holder, 3, 0.0f, 0.0f );
	} else if ( fight->sim.heldBy >= 0 ) {
		fight->sim.heldBy = -1;
		params[0].i = 2;
		params[1].i = FORCE_LEVEL;
		Send( &rules, fight, ROTSH_FORCE_THROWN, params, 2 );
	}
}

// 0x282880
static void Hold_Run( const rotsRules_t *rules, rotsFight_t *fight, const rotsTick_t *record ) {
	static const float	strength[4] = { 1.0f, 1.0f, 0.75f, 1.0f };
	rotsFight_t			*victim = Fighter( rules, fight->sim.held );

	if ( fight->sim.held < 0 || !victim || victim->sim.heldBy != fight->sim.entity ) {
		return;
	}
	if ( !Flag( record->flags, ROTSQ_FORCE_ATTACK ) ) {
		Hold_End( rules, fight, 3, 0.0f, 0.0f );
		return;
	}
	fight->sim.heldTicks++;
	if ( victim->sim.ticks > ROTS_TICKS / 2 && victim->sim.ticks % TENTH == 0 ) {		// 0x26AD57, the ticks of his own sequence
		Damage_Give( rules, fight->sim.entity, victim, strength[rules->data->classes[victim->sim.cls].forceClass & 3] * 2.0f, TYPE_OTHER );
	}
	if ( fight->sim.heldTicks <= ROTS_TICKS / 2 ) {
		return;
	}
	fight->sim.force = Q_max( 0.0f, fight->sim.force - 200.0f * TICK_SECONDS );
	if ( fight->sim.force <= 0.0f || victim->sim.dead || !Force_Meets( rules, fight, fight->sim.held, HOLD_RANGE )
		|| !rules->env->mayHurt( rules->env->env.user, fight->sim.entity, fight->sim.held ) ) {
		Hold_End( rules, fight, 2, 0.0f, 0.0f );
	}
}

// Force damage for somebody of whatever kind
static void Force_Hurt( const rotsRules_t *rules, const rotsFight_t *fight, int entity, float amount ) {
	rotsFight_t	*victim = Fighter( rules, entity );
	rotsHit_t	hit;

	if ( victim ) {
		Damage_Give( rules, fight->sim.entity, victim, amount, TYPE_FORCE );
		return;
	}
	Hit_Clear( &hit, fight->sim.entity, entity );
	hit.damageType = TYPE_FORCE;
	hit.damage = amount;
	rules->env->hitOther( rules->env->env.user, &hit );
}

// 0x2BBD40: entity, amount, type. The first touch of the lightning.
static void Order_DamageOther( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*victim = Fighter( &rules, args[0].i );

	if ( victim && env->mayHurt( env->env.user, fight->sim.entity, args[0].i ) ) {
		Damage_Give( &rules, fight->sim.entity, victim, args[1].f, args[2].i );
	}
}

static void Lightning_End( const rotsRules_t *rules, rotsFight_t *fight ) {
	rotsFight_t	*victim = Fighter( rules, fight->force.lightning );
	rotsCell_t	nothing;

	nothing.i = 0;
	fight->force.lightning = -1;
	fight->force.lightningTicks = 0;
	if ( victim && !victim->sim.dead ) {
		Send( rules, victim, ROTSH_FORCE_LIGHTNING_RELEASE, &nothing, 1 );
	}
}

// 0x2BCD70: entity
static void Order_Lightning( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsFight_t			*victim = Fighter( &rules, args[0].i );
	rotsCell_t			level;

	fight->force.lightning = -1;
	fight->force.lightningTicks = 0;
	if ( !Force_Meets( &rules, fight, args[0].i, FORCE_RANGE ) || !env->mayHurt( env->env.user, fight->sim.entity, args[0].i ) ) {
		return;
	}
	fight->force.lightning = (int16_t)args[0].i;
	if ( victim && !( victim->sim.immune & ROTSIMMUNE_LIGHTNING ) ) {
		level.i = FORCE_LEVEL;
		Send( &rules, victim, ROTSH_FORCE_LIGHTNING_HIT, &level, 1 );
		Rating_Change( &rules, victim, -30.0f );
	}
}

// 0x2BCDC0
static void Order_LightningStop( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };

	(void)args;
	if ( fight->force.lightning >= 0 ) {
		Lightning_End( &rules, fight );
	}
}

// 0x279770: from half a second on, 60 a second
static void Lightning_Run( const rotsRules_t *rules, rotsFight_t *fight, const rotsTick_t *record ) {
	rotsForce_t	*force = &fight->force;
	rotsFight_t	*victim = Fighter( rules, force->lightning );

	if ( force->lightning < 0 ) {
		return;
	}
	if ( !Flag( record->flags, ROTSQ_FORCE_ATTACK ) || !Force_Meets( rules, fight, force->lightning, FORCE_RANGE )
		|| ( ( !victim || !victim->sim.dead ) && !rules->env->mayHurt( rules->env->env.user, fight->sim.entity, force->lightning ) ) ) {
		Lightning_End( rules, fight );
		return;
	}
	if ( ++force->lightningTicks <= ROTS_TICKS / 2 || force->lightningTicks % TENTH || ( victim && ( victim->sim.immune & ROTSIMMUNE_LIGHTNING ) ) ) {
		return;
	}
	Force_Hurt( rules, fight, force->lightning, 60.0f * TENTH * TICK_SECONDS );
	if ( victim && victim->sim.dead ) {
		Send( rules, victim, ROTSH_FORCE_LIGHTNING_DEATH, NULL, 0 );
		force->lightning = -1;
	}
}

// 0x2BCE70: how many, who first
static void Order_Stun( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };
	rotsForce_t			*force = &fight->force;
	int					victims[1 + ROTS_MAX_STUNNED];
	const int			most = Com_Clampi( 1, ROTS_MAX_STUNNED, args[0].i );
	const int			count = 1 + BG_RotsForceVictims( World( &rules, fight->sim.entity ), fight->sim.entity, tick->yaw, 0.0f, FORCE_ARC, FORCE_RANGE,
							victims + 1, ROTS_MAX_STUNNED );
	int					i;

	victims[0] = args[1].i;
	force->numStunned = 0;
	for ( i = 0; i < count && force->numStunned < most; i++ ) {
		rotsFight_t	*victim = Fighter( &rules, victims[i] );

		if ( ( i && victims[i] == victims[0] ) || ( victim && victim->sim.stunned ) || !env->mayHurt( env->env.user, fight->sim.entity, victims[i] ) ) {
			continue;
		}
		force->stunned[force->numStunned] = (int16_t)victims[i];
		force->stunTicks[force->numStunned++] = 0;
		if ( victim && !( victim->sim.immune & ROTSIMMUNE_STUN ) ) {
			Send( &rules, victim, ROTSH_FORCE_STUN_HIT, NULL, 0 );
			Rating_Change( &rules, victim, -30.0f );
		}
	}
	fight->sim.stunDone = !force->numStunned;
}

static void Stun_End( const rotsRules_t *rules, rotsFight_t *fight ) {
	int	i;

	for ( i = 0; i < fight->force.numStunned; i++ ) {
		rotsFight_t	*victim = Fighter( rules, fight->force.stunned[i] );

		if ( victim && !victim->sim.dead && !victim->sim.stunned && !( victim->sim.immune & ROTSIMMUNE_STUN ) && fight->force.stunTicks[i] >= 0 ) {
			Send( rules, victim, ROTSH_FORCE_STUN_RELEASE, NULL, 0 );
		}
	}
	fight->force.numStunned = 0;
}

// 0x2BCEB0
static void Order_StunStop( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	const rotsRules_t	rules = { data, env, tick->tick };

	(void)args;
	Stun_End( &rules, fight );
}

// 0x24F9D0: 40 a second from half a second on; who has taken it long enough or is nearly dead stands stunned
static void Stun_Run( const rotsRules_t *rules, rotsFight_t *fight, const rotsTick_t *record ) {
	static const float	patience[4] = { 1.5f, 2.0f, 2.5f, 1.5f };
	rotsForce_t			*force = &fight->force;
	int					left = 0, i;

	if ( !force->numStunned ) {
		return;
	}
	if ( !Flag( record->flags, ROTSQ_FORCE_ATTACK ) ) {
		Order_StunStop( rules->data, rules->env, fight, record, NULL );
		return;
	}
	for ( i = 0; i < force->numStunned; i++ ) {
		rotsFight_t			*victim = Fighter( rules, force->stunned[i] );
		const rotsClass_t	*cls = victim ? &rules->data->classes[victim->sim.cls] : NULL;

		if ( force->stunTicks[i] < 0 || !Force_Meets( rules, fight, force->stunned[i], FORCE_RANGE ) || ( victim && ( victim->sim.immune & ROTSIMMUNE_STUN ) )
			|| !rules->env->mayHurt( rules->env->env.user, fight->sim.entity, force->stunned[i] ) ) {
			continue;
		}
		if ( ++force->stunTicks[i] < ROTS_TICKS / 2 ) {
			continue;
		}
		if ( !victim || victim->sim.health > cls->criticalLimit ) {
			Force_Hurt( rules, fight, force->stunned[i], 40.0f * TICK_SECONDS );
		}
		if ( victim && !victim->sim.dead && ( force->stunTicks[i] > patience[cls->forceClass & 3] * ROTS_TICKS || victim->sim.health <= cls->criticalLimit ) ) {
			force->stunTicks[i] = -1;
			if ( !BG_RotsHasFlag( &victim->sim, ROTSQ_KNOCKDOWN ) && !BG_RotsHasFlag( &victim->sim, ROTSQ_FACE_DOWN ) ) {
				Send( rules, victim, ROTSH_FORCE_STUN_SUCCESS, NULL, 0 );
			}
		}
	}
	for ( i = 0; i < force->numStunned; i++ ) {
		left += force->stunTicks[i] >= 0;
	}
	fight->sim.stunDone = !left;
}

// 0x2BD120: the stunned one is free again
static void Order_StunBreak( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	(void)data;
	(void)env;
	(void)tick;
	(void)args;
	fight->sim.stunned = 0;
}

/*
===========================================================================
THE THROWN SABER
0x2B7160 and its neighbours, third level: 720 units far, 480 units a second, 1.5 times as fast on the way back. The
rules of r_projectile.csv for it are written out here.
===========================================================================
*/

#define SABER_RANGE				720.0f
#define SABER_SPEED				480.0f
#define SABER_BACK				1.5f
#define SABER_TURN				100.0f		// degrees a second
#define SABER_TURN_NEAR			250.0f
#define SABER_RADIUS			20.0f		// NicJK: the spinning blade as a ball [the size in the original is not known]
#define SABER_HEIGHT			50.0f
#define SABER_NEXT_ARC			90.0f
#define SABER_CAUGHT			40.0f
#define SABER_FREE				120.0f		// the way that costs no Force: 0x2B867A

static void Saber_Aim( vec3_t direction, const vec3_t from, const vec3_t to, float degrees ) {
	vec3_t	want;
	float	angle;

	VectorSubtract( to, from, want );
	if ( VectorNormalize( want ) < 1.0f ) {
		return;
	}
	angle = RAD2DEG( acosf( Com_Clamp( -1.0f, 1.0f, DotProduct( direction, want ) ) ) );
	if ( angle > degrees && angle < 179.0f ) {
		Between( direction, want, degrees / angle, direction );
		VectorNormalize( direction );
	} else {
		VectorCopy( want, direction );
	}
}

static qboolean Chest( const rotsRules_t *rules, const rotsFight_t *fight, int entity, vec3_t point ) {
	const rotsEnv_t	*world = World( rules, fight->sim.entity );
	rotsOther_t		other;

	if ( entity < 0 || !world->other( world->user, entity, &other ) || !other.alive ) {
		return qfalse;
	}
	VectorCopy( other.origin, point );
	point[2] += other.height * 0.6f;
	return qtrue;
}

// 0x2BCC80: entity or -1, angle
static void Order_ThrowSaber( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	rotsForce_t	*force = &fight->force;
	const float	yaw = DEG2RAD( tick->yaw - args[1].f );

	(void)env;
	force->saber = ROTSSABER_FLIES;
	BG_RotsSetVarInt( data, &fight->sim, ROTSR_SABER_THROWN, 1 );
	force->saberTarget = (int16_t)args[0].i;
	force->saberWay = 0.0f;
	VectorCopy( tick->origin, force->saberOrigin );
	force->saberOrigin[2] += SABER_HEIGHT * ROTS_UNIT;
	VectorSet( force->saberDirection, cosf( yaw ), sinf( yaw ), 0.0f );
	memset( force->saberVictims, 0, sizeof( force->saberVictims ) );
}

// 0x2B6CF0. qtrue = the victim is dead and the saber may go on.
static qboolean Saber_Strikes( const rotsRules_t *rules, rotsFight_t *fight, int entity, const rotsTick_t *body, const vec3_t point ) {
	rotsFight_t			*victim = Fighter( rules, entity );
	const rotsTick_t	stood = *body;
	rotsHit_t			hit;
	uint32_t			location;
	int					slot;

	Hit_Clear( &hit, fight->sim.entity, entity );
	hit.damageType = TYPE_SABER;
	hit.power = 3;
	hit.damage = 85.0f;
	VectorCopy( point, hit.point );
	if ( !victim ) {
		rules->env->hitOther( rules->env->env.user, &hit );
		return qfalse;
	}
	if ( ( victim->sim.immune & ROTSIMMUNE_THROW ) || Flag( stood.flags, ROTSQ_LOCKED ) ) {
		return qfalse;
	}
	victim->struckBy = (int16_t)fight->sim.entity;
	location = BG_RotsLocation( &stood, fight->force.saberOrigin, Flag( stood.flags, ROTSQ_BLOCK ) );
	hit.blocked = ( location & ROTSLOC_BLOCK ) != 0;		// from any side: the rule names BACK too
	hit.damage = hit.blocked ? 0.0f : Resisted_Damage( &victim->sim, TYPE_SABER, hit.damage );
	rules->env->hit( rules->env->env.user, &hit );
	if ( !hit.blocked ) {
		Rating_Change( rules, victim, -30.0f );
	}
	slot = BG_RotsNameByText( rules->data, hit.blocked ? "Block2_React_Left"
		: victim->sim.dead ? ( location & ROTSLOC_BACK ? "R4_Hit_Back" : "R4_Hit_Front" )
		: ( location & ROTSLOC_BACK ? "R3_Hit_Back" : "R3_Hit_Front" ) );
	slot = slot >= 0 ? BG_RotsSlotByName( rules->data, victim->sim.cls, slot ) : -1;
	if ( slot >= 0 ) {
		VectorClear( victim->sim.blow );
		victim->sim.blow[2] = 1.0f;
		victim->sim.blowYaw = YawTo( fight->force.saberOrigin, stood.origin );
		victim->sim.varLength = 50;
		Start( rules, victim, slot, 3, 3, fight->sim.entity );
		victim->sim.varLength = 50;
	}
	return victim->sim.dead ? qtrue : qfalse;
}

static void Saber_Caught( const rotsRules_t *rules, rotsFight_t *fight ) {
	const int	name = BG_RotsNameByText( rules->data, "ForceSaberThrow_Catch" );
	const int	slot = name >= 0 ? BG_RotsSlotByName( rules->data, fight->sim.cls, name ) : -1;

	fight->force.saber = ROTSSABER_IN_HAND;
	BG_RotsSetVarInt( rules->data, &fight->sim, ROTSR_SABER_THROWN, 0 );
	if ( slot >= 0 && !fight->sim.dead && !BG_RotsHasFlag( &fight->sim, ROTSQ_REACTION ) ) {
		Start( rules, fight, slot, 5, 0, fight->sim.target );
	}
}

float BG_RotsSaberSpeed( const rotsForce_t *force ) {
	return force->saber == ROTSSABER_IN_HAND ? 0.0f : SABER_SPEED * ( force->saber == ROTSSABER_RETURNS ? SABER_BACK : 1.0f ) * ROTS_UNIT;
}

static void Saber_Run( const rotsRules_t *rules, rotsFight_t *fight, const rotsTick_t *record ) {
	const rotsEnv_t	*world = World( rules, fight->sim.entity );
	rotsForce_t		*force = &fight->force;
	const float		step = BG_RotsSaberSpeed( force ) / ROTS_UNIT * TICK_SECONDS;
	vec3_t			before, hand, goal;
	int				near[16];
	int				count, i;

	if ( force->saber == ROTSSABER_IN_HAND ) {
		return;
	}
	VectorCopy( record->origin, hand );
	hand[2] += SABER_HEIGHT * ROTS_UNIT;
	VectorCopy( force->saberOrigin, before );
	if ( force->saberWay + step > SABER_FREE ) {
		fight->sim.force = Q_max( 0.0f, fight->sim.force - step / 6.0f );
	}

	if ( force->saber == ROTSSABER_RETURNS ) {
		force->saberWay += step;
		if ( Distance( before, hand ) <= ( step + SABER_CAUGHT ) * ROTS_UNIT ) {
			Saber_Caught( rules, fight );
			return;
		}
		VectorSubtract( hand, before, force->saberDirection );
		VectorNormalize( force->saberDirection );
		VectorMA( before, step * ROTS_UNIT, force->saberDirection, force->saberOrigin );
		return;
	}

	if ( Chest( rules, fight, force->saberTarget, goal ) ) {
		Saber_Aim( force->saberDirection, before, goal, ( force->saberWay < SABER_RANGE / 4.0f ? SABER_TURN_NEAR : SABER_TURN ) * TICK_SECONDS );
	}
	VectorMA( before, step * ROTS_UNIT, force->saberDirection, force->saberOrigin );
	force->saberWay += step;
	if ( force->saberWay >= SABER_RANGE || fight->sim.force <= 0.0f || fight->sim.dead || Flag( record->flags, ROTSQ_KNOCKDOWN )
		|| world->blocked( world->user, before, force->saberOrigin ) ) {
		VectorCopy( before, force->saberOrigin );
		force->saber = ROTSSABER_RETURNS;
		return;
	}

	count = world->others( world->user, force->saberOrigin, FARTHEST_REACH, near, ARRAY_LEN( near ) );
	for ( i = 0; i < count; i++ ) {
		rotsTick_t			made;
		const rotsTick_t	*body;
		rotsVolume_t		blade;
		vec3_t				point;
		int					next[8];
		int					found, k;

		if ( near[i] == fight->sim.entity || Victim_Listed( force->saberVictims, near[i] ) ) {
			continue;
		}
		body = Body( rules, world, near[i], rules->tick, &made );
		if ( !body || !body->bodyOn || !rules->env->mayHurt( rules->env->env.user, fight->sim.entity, near[i] ) ) {
			continue;
		}
		memset( &blade, 0, sizeof( blade ) );
		blade.radius = SABER_RADIUS * ROTS_UNIT;
		VectorCopy( before, blade.a );
		VectorCopy( force->saberOrigin, blade.b );
		if ( !BG_RotsSweep( NULL, &blade, NULL, body, point ) ) {
			continue;
		}
		Victim_List( force->saberVictims, near[i] );
		if ( !Saber_Strikes( rules, fight, near[i], body, point ) ) {
			force->saber = ROTSSABER_RETURNS;
			return;
		}
		// 0x2B66A0: on to the next one ahead
		force->saberTarget = -1;
		found = world->others( world->user, force->saberOrigin, ( SABER_RANGE - force->saberWay ) * ROTS_UNIT, next, ARRAY_LEN( next ) );
		for ( k = 0; k < found && force->saberTarget < 0; k++ ) {
			if ( next[k] != fight->sim.entity && !Victim_Listed( force->saberVictims, next[k] ) && Chest( rules, fight, next[k], goal )
				&& rules->env->mayHurt( rules->env->env.user, fight->sim.entity, next[k] )
				&& BG_RotsForceArc( force->saberOrigin, RAD2DEG( atan2f( force->saberDirection[1], force->saberDirection[0] ) ), goal, 0.0f, SABER_NEXT_ARC ) ) {
				force->saberTarget = (int16_t)next[k];
			}
		}
		if ( force->saberTarget < 0 ) {
			force->saber = ROTSSABER_RETURNS;
		}
		return;
	}
}

static void Order_SaberBack( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	(void)data;
	(void)env;
	(void)tick;
	(void)args;
	if ( fight->force.saber == ROTSSABER_FLIES ) {		// 0x2B6240
		fight->force.saber = ROTSSABER_RETURNS;
	}
}

/*
===========================================================================
SHOTS

0x26EF70, 0x26F1A0, 0x26EA20. A shot tells the first fighter it is going to meet, a tenth of a second ahead and once in its
life. The fighter's script answers whether the blade will turn it. When it touches the body, the script may still make more
of it: a block raised at the last moment, or the super deflection.
===========================================================================
*/

#define SHOT_HIGHER		60.0f		// up to so far above the shooter's feet, game units
#define SHOT_RISE		0.5f

static void Order_DeflectBolt( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	(void)data;
	(void)env;
	(void)tick;
	if ( args[2].i ) {					// 0x26E620
		fight->shot = args[3].i ? ROTSSHOT_SUPER : ROTSSHOT_PERFECT;
	} else if ( fight->shotComes ) {	// 0x26E600
		fight->shot = args[1].i ? ROTSSHOT_BACK : ROTSSHOT_AWAY;
	}
}

static void Order_LetBoltHit( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args ) {
	(void)data;
	(void)env;
	(void)tick;
	(void)args;
	fight->shot = ROTSSHOT_HITS;
}

// 0x26E690
qboolean BG_RotsShotMeets( const rotsData_t *data, const rotsSim_t *sim, const vec3_t floor, const vec3_t from, const vec3_t way ) {
	const float	radius = data->classes[sim->cls].deflectRadius * ROTS_UNIT, height = data->classes[sim->cls].deflectHeight * ROTS_UNIT;
	const float	x = from[0] - floor[0], y = from[1] - floor[1], z = from[2] - floor[2];
	const float	a = way[0] * way[0] + way[1] * way[1], b = x * way[0] + y * way[1], c = x * x + y * y - radius * radius;
	float		first = 0.0f, last = 1.0f;

	if ( a > 0.0f ) {
		const float	root = b * b - a * c;

		if ( root < 0.0f ) {
			return qfalse;
		}
		first = Q_max( first, ( -b - sqrtf( root ) ) / a );
		last = Q_min( last, ( -b + sqrtf( root ) ) / a );
	} else if ( c > 0.0f ) {
		return qfalse;
	}
	if ( way[2] != 0.0f ) {
		const float	low = -z / way[2], high = ( height - z ) / way[2];

		first = Q_max( first, Q_min( low, high ) );
		last = Q_min( last, Q_max( low, high ) );
	} else if ( z < 0.0f || z > height ) {
		return qfalse;
	}
	return first <= last ? qtrue : qfalse;
}

rotsShot_t BG_RotsShot( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, qboolean touches, rotsShot_t mode, const vec3_t direction ) {
	const rotsRules_t	rules = { data, env, fight->sim.tick - 1 };		// the running tick is not over yet
	const uint16_t		starts = fight->sim.starts;
	rotsTick_t			asked;
	rotsCell_t			params[2];

	if ( fight->sim.dead || ( touches && mode == ROTSSHOT_HITS ) ) {
		return ROTSSHOT_HITS;
	}
	Asked_Begin( &rules, fight, &asked );
	params[0].i = 0;			// the shot; the scripts only hand it on
	params[1].f = BG_RotsAngle( RAD2DEG( atan2f( -direction[1], -direction[0] ) ) - fight->sim.yaw );
	fight->shot = mode;
	fight->shotComes = !touches;
	if ( BG_RotsEvent( data, &fight->sim, World( &rules, fight->sim.entity ), &asked, touches ? ROTSH_PERFECT_DEFLECTION_CHECK : ROTSH_INCOMING_PROJECTILE, params, 2 ) ) {
		if ( fight->sim.starts != starts ) {
			Rewrite( &rules, fight );
		}
		Asked_Run( &rules, fight, &asked );
	}
	return (rotsShot_t)fight->shot;
}

// 0x26EA20
float BG_RotsShotPath( const rotsSim_t *sim, rotsShot_t mode, const vec3_t at, const vec3_t shooter, qboolean tall, const float random[4], vec3_t direction ) {
	if ( mode == ROTSSHOT_AWAY || !shooter ) {
		const float	turn = random[0] * 2.0f * M_PI, up = random[1] * 2.0f - 1.0f, flat = sqrtf( 1.0f - up * up );

		VectorSet( direction, cosf( DEG2RAD( sim->yaw ) ) + cosf( turn ) * flat, sinf( DEG2RAD( sim->yaw ) ) + sinf( turn ) * flat, ( random[2] * 2.0f - 1.0f ) * SHOT_RISE );
		if ( VectorNormalize( direction ) <= 0.0f ) {
			VectorSet( direction, cosf( DEG2RAD( sim->yaw ) ), sinf( DEG2RAD( sim->yaw ) ), 0.0f );
		}
		return 0.75f + random[3] * 0.5f;
	}
	VectorSubtract( shooter, at, direction );
	direction[2] += tall ? random[0] * SHOT_HIGHER * ROTS_UNIT : 0.0f;
	if ( VectorNormalize( direction ) <= 0.0f ) {
		VectorSet( direction, cosf( DEG2RAD( sim->yaw ) ), sinf( DEG2RAD( sim->yaw ) ), 0.0f );
	}
	return 1.0f;
}

const rotsOrderFunc_t rotsOrderFuncs[] = {		// sorted by address
	{ ORDER_GRAB, Order_Grab },
	{ ORDER_RELEASE, Order_Release },
	{ ORDER_PARTNER_PLAY, Order_PartnerPlay },
	{ 0x17A850, Order_SpawnAttack },
	{ 0x17ACA0, Order_ClearLimbVictims },
	{ 0x2BB460, Order_Damage },
	{ 0x2BBC10, Order_DamageTarget },
	{ 0x2BBD40, Order_DamageOther },
	{ 0x2BBF30, Order_RatingClock },
	{ 0x2BC9D0, Order_Push },
	{ ORDER_HOLD, Order_Hold },
	{ 0x2BCB80, Order_Fling },
	{ 0x2BCC80, Order_ThrowSaber },
	{ 0x2BCCC0, Order_SaberBack },
	{ 0x2BCD70, Order_Lightning },
	{ 0x2BCDC0, Order_LightningStop },
	{ 0x2BCE70, Order_Stun },
	{ 0x2BCEB0, Order_StunStop },
	{ 0x2BD0F0, Order_BreakFree },
	{ 0x2BD120, Order_StunBreak },
	{ 0x2BD770, Order_DeflectBolt },
	{ 0x2BD7D0, Order_LetBoltHit },		// ForgetBolt: no fighter turns it any more
	{ 0x2BD810, Order_LetBoltHit }
};
const int rotsNumOrderFuncs = ARRAY_LEN( rotsOrderFuncs );

static rotsOrderCall_t Order_Find( uint32_t address ) {
	int	low = 0, high = rotsNumOrderFuncs - 1;

	while ( low <= high ) {
		const int	middle = ( low + high ) / 2;

		if ( rotsOrderFuncs[middle].address == address ) {
			return rotsOrderFuncs[middle].call;
		}
		if ( rotsOrderFuncs[middle].address < address ) {
			low = middle + 1;
		} else {
			high = middle - 1;
		}
	}
	return NULL;
}

void BG_RotsRunOrders( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick ) {
	const rotsTick_t	asked = *tick;		// an order can start a sequence, which writes over the records
	int					i;

	for ( i = 0; i < asked.numOrders; i++ ) {
		const rotsOrder_t	*order = &asked.orders[i];
		rotsOrderCall_t		call;

		if ( order->func == ROTS_ORDER_VAR ) {
			rotsFight_t	*partner = fight->sim.partner >= 0 ? env->fighter( env->env.user, fight->sim.partner ) : NULL;

			if ( partner && order->args[0].i >= 0 && order->args[0].i < ROTS_MAX_VARS ) {
				partner->sim.vars[order->args[0].i] = order->args[1];
			}
			continue;
		}
		call = Order_Find( data->funcs[order->func].address );
		if ( call ) {
			call( data, env, fight, &asked, order->args );
		} else if ( env->order ) {
			env->order( env->env.user, fight->sim.entity, &asked, order );
		}
	}
}

// The original does these the moment the script asks, and in its next tick the script looks whether they are done: who is
// my partner, and does he play his half? The other orders need the places of the finished tick and wait for it.
static qboolean Is_PairOrder( const rotsData_t *data, const rotsOrder_t *order ) {
	uint32_t	address;

	if ( order->func == ROTS_ORDER_VAR ) {
		return qtrue;
	}
	address = data->funcs[order->func].address;
	return address == ORDER_GRAB || address == ORDER_RELEASE || address == ORDER_PARTNER_PLAY;
}

void BG_RotsPairOrders( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight ) {
	const rotsRules_t	rules = { data, env, fight->sim.tick };
	rotsTick_t			*record = &fight->ticks[fight->sim.tick % ROTS_KEPT_TICKS];
	rotsTick_t			asked;
	int					i, left = 0;

	Asked_Begin( &rules, fight, &asked );
	for ( i = 0; i < record->numOrders; i++ ) {
		if ( Is_PairOrder( data, &record->orders[i] ) ) {
			asked.orders[asked.numOrders++] = record->orders[i];
		} else {
			record->orders[left++] = record->orders[i];
		}
	}
	record->numOrders = left;
	Asked_Run( &rules, fight, &asked );
}

/*
===========================================================================
ONE TICK OF EVERYBODY
===========================================================================
*/

void BG_RotsFightInit( rotsFight_t *fight ) {
	int	i;

	memset( &fight->force, 0, sizeof( fight->force ) );
	memset( fight->spawned, 0, sizeof( fight->spawned ) );
	fight->force.lightning = -1;
	for ( i = 0; i < ROTS_MAX_PUSHES; i++ ) {
		fight->pushes[i].victim = -1;
	}
	fight->sim.partner = fight->sim.held = fight->sim.heldBy = -1;
	fight->struckBy = -1;
	fight->startsSeen = fight->sim.starts;
	fight->secondHand = 0;
	fight->pairTick = 0;
	fight->alone = 0;
	fight->begunFor = fight->letGo = -1;
	fight->begunTick = fight->letGoTick = -1;
	fight->lost = -1;
}

void BG_RotsFightLeave( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight ) {
	const rotsRules_t	rules = { data, env, fight->sim.tick - 1 };
	const int			entity = fight->sim.entity;
	int					i;

	if ( fight->force.lightning >= 0 ) {
		Lightning_End( &rules, fight );
	}
	Stun_End( &rules, fight );
	for ( i = 0; i < ENTITYNUM_WORLD; i++ ) {
		rotsFight_t	*other = env->fighter( env->env.user, i );

		if ( !other || other == fight ) {
			continue;
		}
		if ( other->sim.heldBy == entity ) {
			fight->sim.held = (int16_t)i;
			Hold_End( &rules, fight, 2, 0.0f, 0.0f );
		}
		if ( other->sim.held == entity ) {
			Hold_End( &rules, other, 2, 0.0f, 0.0f );
		}
		if ( other->sim.partner == entity ) {
			if ( fight->sim.dead ) {
				Goes_On_Alone( other );		// whoever has killed him ends his move in peace
				other->lost = (int16_t)entity;
				other->lostIn = other->sim.starts;
			}
			Pair_End( &rules, other );
		}
		if ( other->struckBy == entity ) {
			other->struckBy = -1;
		}
	}
	Pair_End( &rules, fight );
}

void BG_RotsResolveTick( const rotsData_t *data, const rotsRulesEnv_t *env, const int *entities, int count, int64_t tick ) {
	const rotsRules_t	rules = { data, env, tick };
	int					i;

	for ( i = 0; i < count; i++ ) {
		rotsFight_t	*fight = Fighter( &rules, entities[i] );
		rotsTick_t	*record = fight ? Record( fight, tick ) : NULL;

		if ( !record ) {
			continue;
		}
		if ( fight->startsSeen != fight->sim.starts ) {
			fight->startsSeen = fight->sim.starts;
			if ( !BG_RotsHasFlag( &fight->sim, ROTSQ_REACTION ) && ( fight->sim.partner < 0 || fight->sim.leads ) ) {		// 0x1582EF
				fight->struckBy = -1;
				fight->secondHand = 0;
			}
		}
		Pair_Check( &rules, fight );
		Rating_Tick( &rules, fight );
		BG_RotsRunOrders( data, env, fight, record );
		Pushes_Run( &rules, fight );
		Hold_Run( &rules, fight, record );
		Lightning_Run( &rules, fight, record );
		Stun_Run( &rules, fight, record );
		Saber_Run( &rules, fight, record );
	}
	for ( i = 0; i < count; i++ ) {
		rotsFight_t	*fight = Fighter( &rules, entities[i] );

		if ( fight ) {
			Swing_Test( &rules, fight );
			Spawned_Test( &rules, fight );
			fight->done = tick;
		}
	}
	for ( i = 0; i < count; i++ ) {
		rotsFight_t	*fight = Fighter( &rules, entities[i] );

		if ( fight ) {
			Pair_Alone( &rules, fight );
		}
	}
}
