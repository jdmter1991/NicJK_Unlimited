// ai_expforce.c - NicJK: when bots and NPCs use the expanded Force powers (g_expandedforcepowers). They only decide: a bot presses the
// same buttons as a player, an NPC asks ExpForce_Cast, and the rules, the costs and the cooldowns are the same for all.
#include "g_local.h"
#include "botlib/botlib.h"
#include "botlib/be_aas.h"
#include "botlib/be_ea.h"
#include "botlib/be_ai_char.h"
#include "botlib/be_ai_chat.h"
#include "botlib/be_ai_gen.h"
#include "botlib/be_ai_goal.h"
#include "botlib/be_ai_move.h"
#include "botlib/be_ai_weap.h"
#include "ai_main.h"

// "<id> [weight]" - the weight is the chance in percent of each time it thinks about it
void ExpForce_NPCKey( gentity_t *npc, const char *value )
{
	char	id[EXPFORCE_ID] = {0};
	int		weight = 0, net;

	if ( !ExpForce_On() )
	{
		return;
	}
	sscanf( value, "%47s %d", id, &weight );
	net = BG_ExpForce_NetByName( id );
	if ( !net )
	{
		Com_Printf( S_COLOR_YELLOW "expandedForce %s of an NPC: this server does not offer it\n", id );
		return;
	}
	ExpForce_NPCGive( npc, net, weight > 0 ? weight : BG_ExpForce_Net( net )->botWeight );
}

/* does it make sense now, against him at this distance: 0 = no, more than 1 = very much so. For bots and NPCs alike */
static float Sense( const gentity_t *self, const gentity_t *enemy, const expForceDef_t *d, float dist )
{
	const int max = Q_max( self->client->ps.stats[STAT_MAX_HEALTH], 1 );

	if ( BG_ExpForce_Helps( d ) )
	{
		if ( d->shield && ExpForce_ShieldReady( self ) && enemy && dist < 1200 )
		{
			return 1;
		}
		if ( d->repelMs && enemy && enemy->client->ps.weapon == WP_SABER && dist < 180 && !ExpForce_HasStatus( self, EST_REPEL ) )
		{
			return BG_SaberInAttack( enemy->client->ps.saberMove ) ? 2.0f : 0.5f;
		}
		if ( d->resistMs && enemy && dist < 1200 && !ExpForce_HasStatus( self, EST_RESIST ) )
		{
			return 1;
		}
		if ( d->empowerMs && enemy && dist < 1500 && !ExpForce_HasStatus( self, EST_EMPOWER ) )
		{
			return 1;
		}
		if ( d->reflectMs && enemy && ExpForce_Casting( enemy ) && !ExpForce_HasStatus( self, EST_REFLECT ) )
		{
			return 3;
		}
		if ( d->cleanse && ( ExpForce_HasStatus( self, EST_ROOT ) || ExpForce_HasStatus( self, EST_SLOW ) ) )
		{
			return 2.5f;
		}
		if ( d->mend && enemy && dist < 1200 && self->health * 100 < max * 80 && !ExpForce_HasStatus( self, EST_MEND ) )
		{
			return 1;
		}
		if ( d->cloakMs )
		{	// to get away
			return enemy && self->health * 100 < max * 40 && !ExpForce_HasStatus( self, EST_CLOAK ) ? 1.0f : 0;
		}
		if ( d->speedMs )
		{
			return enemy && dist > 500 && dist < 2000 && !ExpForce_HasStatus( self, EST_SPEED ) ? 0.6f : 0;
		}
		if ( d->blink )
		{	// to who is out of reach
			return enemy && dist > d->blink * 0.8f && dist < d->blink * 3.0f ? 0.7f : 0;
		}
		if ( !( d->heal || d->healOver || d->healTick ) || self->health * 100 >= max * 60 || ( d->castMs > 1000 && enemy && dist <= 300 ) )
		{
			return 0;
		}
		return self->health * 100 < max * 35 ? 2.0f : 1.0f;
	}
	if ( !enemy || dist < d->botMin )
	{	// in reach of his saber the hands are needed for something else
		return 0;
	}
	if ( d->saber == EFR_STRIKE )
	{	// between two swings, while he stands before him
		float value = 1;
		if ( enemy->client->ps.userInt3 )
		{	// he holds his block: what passes it is worth more
			value = d->saberBlock ? 0.2f : 2.0f;
		}
		if ( d->afterBlockMs )
		{	// (open for a few seconds only)
			value *= 2;
		}
		if ( d->hitCount > 1 && VectorLengthSquared( enemy->client->ps.velocity ) > 100 * 100 )
		{
			value *= 0.5f;
		}
		return dist < d->range * 0.9f ? value : 0;
	}
	if ( d->interruptMs && !d->damage && !d->damageTick )
	{	// it is good for nothing else, and the moment is short
		return ExpForce_Casting( enemy )
			|| ( enemy->client->ps.fd.forcePowersActive & ( ( 1 << FP_GRIP ) | ( 1 << FP_LIGHTNING ) | ( 1 << FP_DRAIN ) ) ) ? 3.0f : 0;
	}
	if ( ( d->stunMs || d->rootMs >= 1000 ) && ( ExpForce_HasStatus( enemy, EST_STUN ) || ExpForce_HasStatus( enemy, EST_ROOT ) ) )
	{
		return 0;
	}
	if ( d->overMs && ExpForce_HasOver( enemy, d ) )
	{
		return 0;
	}
	return 1;
}

qboolean ExpForce_NPCThink( gentity_t *npc, float enemyDist )
{
	int					nets[MAX_EXPFORCE_NPC], weights[MAX_EXPFORCE_NPC], n, i;
	const expForceDef_t	*d;

	if ( !ExpForce_On() || !npc || !npc->client )
	{
		return qfalse;
	}
	d = ExpForce_Casting( npc );
	if ( d )
	{
		return d->move == EFM_STOP ? qtrue : qfalse;
	}
	n = ExpForce_NPCPowers( npc, nets, weights );
	if ( !n || !npc->enemy || !npc->enemy->client || npc->enemy->health <= 0 || !TIMER_Done( npc, "expandedForce" ) )
	{
		return qfalse;
	}
	TIMER_Set( npc, "expandedForce", Q_irand( 500, 1200 ) );
	i = Q_irand( 0, n - 1 );
	d = BG_ExpForce_Net( nets[i] );
	if ( !d || Q_irand( 1, 100 ) > weights[i] || Sense( npc, npc->enemy, d, enemyDist ) <= 0 || ExpForce_Refuse( npc, nets[i] )
		|| ( ( d->target == EFT_AIM || ( d->target == EFT_GROUND && !BG_ExpForce_Helps( d ) ) ) && !ExpForce_Reaches( npc, nets[i], npc->enemy ) )	// (it would go off without a target, at nothing)
		|| ExpForce_Cast( npc, nets[i], qfalse, !BG_ExpForce_Helps( d ) ? npc->enemy : NULL ) )
	{
		return qfalse;
	}
	TIMER_Set( npc, "expandedForce", d->castMs + d->channelMs + Q_irand( 1500, 3500 ) );
	return d->move == EFM_STOP ? qtrue : qfalse;
}

typedef enum { BEW_BEGINS, BEW_OFF, BEW_NO_ENEMY, BEW_SIGHT, BEW_HANDS, BEW_SEQUENCE, BEW_CLOSE, BEW_RANGE, BEW_NOTHING, BEW_CHANCE, BEW_AIM, BEW_NUM } botExpForceWhy_t;
static const char *const botExpForceWhy[BEW_NUM] = { "begins", "off or dead", "no enemy", "out of sight", "hands busy", "in a sequence", "too close",
	"out of reach", "nothing fits", "not this time", "looks elsewhere" };

typedef struct botExpForce_s {
	int			net;				// the key it holds, 0 = none
	int			since, until, next;
	qboolean	parity;
	int			counts[BEW_NUM];	// what his looks came to, for "expforce bots"
	int			last;
} botExpForce_t;
static botExpForce_t	plans[MAX_CLIENTS];

static qboolean AtEnemy( const expForceDef_t *d )
{
	return BG_ExpForce_Helps( d ) ? qfalse : qtrue;
}

/* is it worth it now: 0 = no */
static float Bot_ExpandedForceValue( bot_state_t *bs, gentity_t *self, int net )
{
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	const playerState_t	*ps = &self->client->ps;
	gentity_t			*enemy = bs->currentEnemy;
	const int			max = Q_max( ps->stats[STAT_MAX_HEALTH], 1 );
	const float			sense = d ? Sense( self, enemy, d, bs->frame_Enemy_Len ) : 0;
	int					cost;
	float				value;

	if ( sense <= 0 || !d->botWeight || !( d->users & EFU_BOT ) || ExpForce_Refuse( self, net ) )
	{
		return 0;
	}
	value = d->botWeight * sense;
	if ( BG_ExpForce_Helps( d ) )
	{
		return value;
	}
	if ( ( enemy->client->ps.fd.forcePowersActive & ( 1 << FP_ABSORB ) )
		|| ( d->saberBlock && ExpForce_SaberBlocks( enemy ) ) )
	{
		value *= 0.2f;
	}
	cost = BG_ExpForce_Scale( d->costStart, g_expandedforcepowers_costScale.value )
		+ BG_ExpForce_Scale( d->costTick, g_expandedforcepowers_costScale.value ) * BG_ExpForce_NumTicks( d );
	if ( ps->fd.forcePower < cost + 20 )
	{	// not down to the last drop: the rest is for pushing and jumping
		value *= 0.3f;
	}
	if ( self->health * 100 < max * 30 && d->kind == EFK_CHANNEL )
	{
		value *= 0.5f;
	}
	return value * flrand( 0.5f, 1.0f );
}

void Bot_ExpandedForce( bot_state_t *bs )
{
	botExpForce_t	*plan = &plans[bs->client];
	gentity_t		*self = &g_entities[bs->client], *enemy = bs->currentEnemy;
	int				net, best = 0;
	float			bestValue = 0, all = 0;
	qboolean		away = qfalse;
	vec3_t			forward, dir;

	if ( level.time < plan->since )
	{	// a new map
		memset( plan, 0, sizeof( *plan ) );
	}
	if ( !ExpForce_On() || !g_expandedforcepowers_bots.integer || !self->client || self->health <= 0 )
	{
		plan->net = 0;
		plan->last = BEW_OFF;
		return;
	}
	if ( plan->net )
	{
		if ( level.time > plan->until || !enemy || enemy->health <= 0
			|| ( level.time > plan->since + 250 && !ExpForce_Casting( self ) ) )
		{
			plan->net = 0;
		}
		return;
	}
	if ( level.time < plan->next )
	{
		return;
	}
	plan->next = level.time + Q_irand( 350, 650 );
	plan->last = !enemy || !enemy->client || enemy->health <= 0 ? BEW_NO_ENEMY : !bs->frame_Enemy_Vis ? BEW_SIGHT
		: self->client->ps.weaponTime > 0 || self->client->ps.forceHandExtend != HANDEXTEND_NONE ? BEW_HANDS
		: bs->seqType || bs->seqPrepUntil > level.time ? BEW_SEQUENCE : BEW_BEGINS;
	if ( plan->last != BEW_BEGINS )
	{
		plan->counts[plan->last]++;
		return;
	}
	for ( net = 1; net <= BG_ExpForce_Count(); net++ )
	{
		const float value = Bot_ExpandedForceValue( bs, self, net );
		if ( value > 0 && AtEnemy( BG_ExpForce_Net( net ) ) && !ExpForce_InRange( self, net, enemy ) )
		{
			away = qtrue;
		}
		else if ( value > 0 )
		{	// a draw in which the better ones have more lots: of many powers the best few would be all that he ever uses
			const float lots = value * value;
			all += lots;
			if ( !best || flrand( 0.0f, all ) < lots )
			{
				best = net;
			}
			bestValue = Q_max( bestValue, value );
		}
	}
	if ( !best || Q_irand( 1, 100 ) > bestValue )
	{
		plan->last = best ? BEW_CHANCE : away ? BEW_RANGE : bs->frame_Enemy_Len < 160 ? BEW_CLOSE : BEW_NOTHING;
		plan->counts[plan->last]++;
		return;
	}
	if ( AtEnemy( BG_ExpForce_Net( best ) ) )
	{	// it goes where he looks, as with a player
		const expForceDef_t *d = BG_ExpForce_Net( best );
		const float aim = d->cone > 0 ? d->cone * 0.5f : Q_max( d->aim, 5.0f );
		VectorSubtract( enemy->client->ps.origin, self->client->ps.origin, dir );
		VectorNormalize( dir );
		AngleVectors( self->client->ps.viewangles, forward, NULL, NULL );
		plan->last = DotProduct( forward, dir ) < cosf( DEG2RAD( Q_min( aim, 180.0f ) ) ) ? BEW_AIM
			: !ExpForce_Reaches( self, best, enemy ) ? BEW_RANGE : BEW_BEGINS;		// (something is in between, or a rule of the game's own power)
		if ( plan->last != BEW_BEGINS )
		{
			plan->counts[plan->last]++;
			return;
		}
	}
	plan->net = best;
	plan->counts[BEW_BEGINS]++;
	plan->since = level.time;
	plan->until = level.time + BG_ExpForce_Net( best )->castMs + BG_ExpForce_Net( best )->channelMs + 300;
	plan->parity = plan->parity ? qfalse : qtrue;
	plan->next = plan->until + Q_irand( 500, 2000 );
}

void Bot_ExpandedForceCmd( bot_state_t *bs, usercmd_t *cmd )
{
	const botExpForce_t	*plan = &plans[bs->client];
	const expForceDef_t	*d;

	if ( !plan->net || !ExpForce_On() )
	{
		return;
	}
	d = BG_ExpForce_Net( plan->net );
	cmd->buttons |= BUTTON_XFORCE_HELD | ( plan->net << BUTTON_XFORCE_SHIFT ) | ( plan->parity ? BUTTON_XFORCE_PRESS : 0 );
	if ( d && d->move == EFM_STOP )
	{
		cmd->forwardmove = cmd->rightmove = cmd->upmove = 0;
	}
}

/* what a bot's last look came to, for the developer command. NULL: no bot */
const char *Bot_ExpandedForceWhy( int client )
{
	const gentity_t		*ent = &g_entities[client];
	const botExpForce_t	*plan = &plans[client];
	static char			text[512];
	int					i;

	if ( !ent->inuse || !ent->client || !( ent->r.svFlags & SVF_BOT ) )
	{
		return NULL;
	}
	Com_sprintf( text, sizeof( text ), "%s: %s, now \"%s\"", ent->client->pers.netname, ExpForce_Tally( client ), botExpForceWhy[plan->last] );
	for ( i = 0; i < BEW_NUM; i++ )
	{
		if ( plan->counts[i] )
		{
			Q_strcat( text, sizeof( text ), va( ", %s %d", botExpForceWhy[i], plan->counts[i] ) );
		}
	}
	return text;
}
