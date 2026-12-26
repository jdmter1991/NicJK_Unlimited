/*
g_expforce.c - NicJK: the casts of the expanded Force powers (g_expandedforcepowers), on the server.

What a power does stands in ext_data/forceabilities (bg_expforce.c). A cast is an entry of a table here, never a part of
gclient_t: ClientSpawn clears that. It has up to three parts with lives of their own - the caster's pose, the effect itself and an
entity without a model that tells the clients' cgame what to show - and it is moved on once per frame: the posed part from the
caster's WP_ForcePowersUpdate, the rest from ExpForce_RunFrame.

A power follows the rules of one of the game's own (its "power"): who may be hit in a duel, whether absorb takes it, whether the
server forbids it. Players without this cgame see the pose, hear the sounds and get the effect; they are never sent the entity.
*/
#include "g_local.h"
#include "bg_local.h"

extern stringID_table_t	animTable[MAX_ANIMATIONS + 1];
extern qboolean	BG_SabersOff( playerState_t *ps );
extern qboolean	BG_InKnockDown( int anim );
extern qboolean	WP_SaberBlockLightning( gentity_t *self, gentity_t *attacker, int *damage );
extern void		WP_SaberBlockNonRandom( gentity_t *self, vec3_t hitloc, qboolean missileBlock );
extern int		WP_SaberCanBlock( gentity_t *self, vec3_t point, int dflags, int mod, qboolean projectile, int attackStr );
extern void		G_ManualBlockReact( gentity_t *attacker, gentity_t *defender, vec3_t hitloc, int dmg );
extern void		WP_SaberClearDamage( void );
extern void		WP_SaberDamageAdd( int victim, vec3_t dir, vec3_t spot, int damage, qboolean dismember, int knockBackFlags );
extern void		WP_SaberDoHit( gentity_t *self, int saberNum, int bladeNum );
extern void		WP_SaberApplyDamage( gentity_t *self );
extern qboolean	PM_SaberInParry( int move );
extern qboolean	PM_SaberInKnockaway( int move );
extern qboolean	PM_SaberInReflect( int move );
extern qboolean	PM_SaberInBounce( int move );
extern qboolean	PM_SaberInDeflect( int move );
extern int		WP_AbsorbConversion( gentity_t *attacked, int atdAbsLevel, gentity_t *attacker, int atPower, int atPowerLevel, int atForceSpent );
extern void		Jedi_Cloak( gentity_t *self );
extern void		Jedi_Decloak( gentity_t *self );
extern void		G_Knockdown( gentity_t *victim );
extern qboolean	G_ThereIsAMaster( void );
extern gentity_t	*G_SoundTempEntity( vec3_t origin, int event, int channel );

typedef enum { ECS_FREE, ECS_CAST, ECS_CHANNEL, ECS_TRAVEL, ECS_ACTIVE, ECS_DONE, ECS_RELEASE, ECS_STRIKE } castState_t;	// ECS_STRIKE: between the first and the last blow

static const char *CastStateName( castState_t state )
{
	switch ( state )
	{
	case ECS_FREE:    return "free";
	case ECS_CAST:    return "cast";
	case ECS_CHANNEL: return "channel";
	case ECS_TRAVEL:  return "travel";
	case ECS_ACTIVE:  return "active";
	case ECS_DONE:    return "done";
	case ECS_RELEASE: return "release";
	case ECS_STRIKE:  return "strike";
	}
	return "unknown";
}

typedef struct expCast_s {
	castState_t		state;
	int				net;
	int				caster, casterGen;		// ENTITYNUM_NONE: a map or a command shows it, nobody casts it
	int				target, targetGen;		// ENTITYNUM_NONE: none
	int				start, stateStart, stateEnd;
	qboolean		posed;					// the caster's hands belong to it
	int				poseEnd, anim;			// 0 = not yet; -1 = no animation
	int				poseStart;				// when the hands began to come back
	qboolean		stockBeam;				// it shows the game's own lightning (activeForcePass)
	qboolean		held;					// the key is down, letting it go ends a channel
	int				frame, health;			// when the caster was last here, and how healthy
	expForceClock_t	clock;
	vec3_t			origin, end, pos;		// a projectile's way
	int				carrier, carrierEnd;	// 0 = none
	int				serial;					// what lasts knows by it which cast it is from
	qboolean		echo;					// shows one more victim
	qboolean		blocked;				// nothing got through to its target
	qboolean		pulse;					// (echo) shows that a ward took something
	qboolean		area;					// ECS_ACTIVE: it is on the ground and not on somebody
	float			leechRest;				// of the health that it brings him, less than 1
	int				hit;					// the next blow of a strike
	qboolean		charged;				// the victim has paid for the block of this strike
	qboolean		back;					// both thrown sabers are on their way home
	qboolean		gained;
	qboolean		jumped;					// "jump_ms" is over
	byte			met[MAX_GENTITIES / 8];	// whom they have come to: nobody is hit twice
} expCast_t;

typedef struct expStatus_s {				// what a power left on somebody
	int				net;					// 0 = none
	int				start, end, value;		// value: percent of the speed, or what a shield still takes
	int				health;					// stun and root: his, when it was last looked at
	int				left;					// so many hits until it is over, 0 = they are not counted
	float			rest;					// of the damage that it keeps off, less than 1
	int				caster, casterGen, serial;
	expForceClock_t	clock;					// EST_IS_OVER
} expStatus_t;

typedef struct expEnt_s {					// by entity number, for as long as that is the same one
	int					gen;
	int					buttons;			// of the last command
	int					classes;
	expForceCooldowns_t	cooldowns;
	byte				granted[MAX_EXPFORCE / 8 + 1], taken[MAX_EXPFORCE / 8 + 1];
	int					npcNets[MAX_EXPFORCE_NPC], npcWeights[MAX_EXPFORCE_NPC];
	int					told;				// when he was last told why not
	int					begun;				// when he last began one
	int					waiting;			// the buttons of a press that waits for his hands, 0 = none
	expStatus_t			status[EST_NUM];
	int					guard, shieldLock;	// not before then: the next stun or root, the next shield
	int					shieldSound, stunAnim;
	int					parried, lastMove;	// when he last parried or was parried, 0 = never, or used since
	int					pulse, struck, thorns;	// when his ward last showed, counted a hit, hurt somebody
	int				flies;					// until when a leap of his lasts: it is pulled down harder than a jump,
	float			pull;					// so many times as hard
} expEnt_t;

#define MAX_CASTS			192
#define MAX_CARRIERS		96
#define CARRIERS_KEPT		24				// of them for new casts, not for echoes
#define MAX_VICTIMS			32				// of one effect, the most that "max_targets" takes
#define MAX_FLYING			4				// of one caster
#define NEAR_DISTANCE		1024.0f			// always shown to who is this close, and to the others up to FAR_DISTANCE when they could see it
#define FAR_DISTANCE		6000.0f
#define LINGER				400				// how long the entity stays after the end, so everybody gets it
#define BETWEEN_CASTS		500				// from one beginning to the next. A wind-up that is given up costs nothing else, but it has a sound and an entity
#define PRESS_WAITS			1000			// a press waits this long at most for the end of the last cast's animation, a swing or a parry
#define HOLD_GUARD			6000			// after a stun or a root nobody can hold him for this long. Ours: SWTOR's rule for it is on its server
#define PULSE_EVERY			250				// ms between two pictures of a ward that takes hits
#define HIT_EVERY			300				// hits of a ward that counts them
#define GROUND_ECHOES		8				// with each tick of what is on the ground
#define STRIDE_GAP			64.0f			// from middle to middle, beside somebody
#define LEAP_MAX			900.0f			// units a second over the ground
#define LEAP_RISE			1100.0f
#define LEAP_PULL			2.2f			// a leap rises and falls so much faster than a jump: as much higher in the same time, so the blow still meets its animation
#define LEAP_UP				256.0f			// so much higher or lower than he may the other one stand
#define STRIKE_MORE			32.0f			// a blow of the saber reaches so much farther than the range at which it begins
#define THORNS_REACH		1240.0f			// SWTOR's 4.0 units
#define MAX_OWN_SOUNDS		32				// the map needs the game's numbers for sounds and effects too, and when they run out the game
#define MAX_OWN_EFFECTS		8				// ends with an error (G_FindConfigstringIndex)
#define SPARE_NUMBERS		8

static qboolean					on;
static int						mode;
static int						scalesSeen;		// (how often the scales had been changed when the clients were told)
static int						Scales( void );
static void						SendRules( void );
static const expForceProfile_t	*profile;
static expCast_t				casts[MAX_CASTS];
static expEnt_t					ents[MAX_GENTITIES];
static int						numCarriers, sequence, serials;
static int						shieldHitSound;
static qboolean					canSee[MAX_CLIENTS];		// this client's cgame draws the casts
static char						stateSent[MAX_CLIENTS][MAX_EXPFORCE + 1];	// what he was told about his powers, "" = nothing yet
static int						classesSent[MAX_CLIENTS];
static int						startSound[MAX_EXPFORCE + 1], hitSound[MAX_EXPFORCE + 1], hitEffect[MAX_EXPFORCE + 1];
static int						beams[MAX_EXPFORCE + 1];
static qboolean					onEach[MAX_EXPFORCE + 1];	// there is something to see or to hear on each victim

qboolean ExpForce_On( void )
{
	return on;
}

#define BIT( set, n )		( ( set )[( n ) >> 3] & ( 1 << ( ( n ) & 7 ) ) )
#define SETBIT( set, n )	( ( set )[( n ) >> 3] |= (byte)( 1 << ( ( n ) & 7 ) ) )
#define CLEARBIT( set, n )	( ( set )[( n ) >> 3] &= (byte)~( 1 << ( ( n ) & 7 ) ) )

static gentity_t *Entity( int num, int gen )
{
	return ( num < 0 || num >= ENTITYNUM_WORLD || !g_entities[num].inuse || !g_entities[num].client || ents[num].gen != gen )
		? NULL : &g_entities[num];
}

static void Eye( const gentity_t *ent, vec3_t eye )
{
	VectorCopy( ent->client->ps.origin, eye );
	eye[2] += ent->client->ps.viewheight;
}

static void Chest( const gentity_t *ent, vec3_t at )
{
	VectorCopy( ent->r.currentOrigin, at );
	at[2] += ent->r.mins[2] + ( ent->r.maxs[2] - ent->r.mins[2] ) * 0.65f;
}

/*
	what the clients see
*/
static qboolean ShownTo( const expCast_t *c, const gentity_t *viewer )
{
	const playerState_t	*ps = &viewer->client->ps;		// (of whom he follows)
	vec3_t				at[3];
	int					i, n = 0;

	if ( ps->duelInProgress && c->caster != ENTITYNUM_NONE && c->caster != ps->clientNum && c->caster != ps->duelIndex )
	{	// as with the players themselves: duellists see only each other, the others see everybody
		return qfalse;
	}
	VectorCopy( c->pos, at[n] );
	n++;
	if ( Entity( c->caster, c->casterGen ) )
	{	// (an NPC may have been removed, the entity stays a little longer than he)
		Eye( &g_entities[c->caster], at[n] );
		n++;
	}
	if ( Entity( c->target, c->targetGen ) )
	{
		Eye( &g_entities[c->target], at[n] );
		n++;
	}
	for ( i = 0; i < n; i++ )
	{
		const float dist = DistanceSquared( ps->origin, at[i] );
		if ( dist < NEAR_DISTANCE * NEAR_DISTANCE || ( dist < FAR_DISTANCE * FAR_DISTANCE && trap->InPVS( ps->origin, at[i] ) ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/* The clients that see the cast, or with "without" those that would if their cgame could. The engine asks for the number in the
   snapshot, and for a follower that is the player he follows: he gets what that player gets, only a bot has no say */
static void Viewers( const expCast_t *c, gentity_t *ent, qboolean without )
{
	enum { NOBODY, CANNOT, CAN };
	byte	sees[MAX_CLIENTS] = { 0 };
	int		i;

	ent->r.svFlags |= SVF_BROADCASTCLIENTS;
	ent->r.broadcastClients[0] = ent->r.broadcastClients[1] = 0;
	for ( i = 0; i < level.maxclients; i++ )
	{
		const gentity_t	*viewer = &g_entities[i];
		int				num;

		if ( !viewer->inuse || !viewer->client || viewer->client->pers.connected != CON_CONNECTED || ( viewer->r.svFlags & SVF_BOT ) )
		{
			continue;
		}
		num = viewer->client->ps.clientNum;
		if ( num != i && ( num < 0 || num >= level.maxclients || !g_entities[num].inuse || !g_entities[num].client
			|| !( g_entities[num].r.svFlags & SVF_BOT ) ) )
		{
			continue;
		}
		if ( canSee[i] )
		{
			sees[num] = CAN;
		}
		else if ( sees[num] == NOBODY )
		{
			sees[num] = CANNOT;
		}
	}
	for ( i = 0; i < level.maxclients; i++ )
	{
		if ( sees[i] == ( without ? CANNOT : CAN ) && ShownTo( c, &g_entities[i] ) )
		{
			Q_AddToBitflags( ent->r.broadcastClients, i, 32 );
		}
	}
}

/* (Q_irand has 15 bits) */
static int Seed( void )
{
	return ( Q_irand( 0, 32767 ) << 15 ) + Q_irand( 1, 32767 );
}

static void NewCarrier( expCast_t *c, int seed )
{
	gentity_t *ent;

	c->carrier = 0;
	if ( numCarriers >= MAX_CARRIERS || level.num_entities > ENTITYNUM_MAX_NORMAL - 64 )
	{	// the effect counts, not the look of it
		return;
	}
	ent = G_Spawn( qfalse );
	if ( !ent->inuse )
	{
		return;
	}
	numCarriers++;
	sequence = sequence % 32767 + 1;
	ent->classname = "expandedforce";
	ent->r.contents = 0;
	ent->s.eType = ET_INVISIBLE;
	ent->s.modelindex2 = EXPFORCE_CARRIER;
	ent->s.modelindex = sequence;
	ent->s.weapon = c->net;
	ent->s.clientNum = c->caster;
	ent->s.apos.trType = TR_STATIONARY;
	ent->s.apos.trTime = seed;
	if ( c->caster != ENTITYNUM_NONE )
	{
		VectorCopy( g_entities[c->caster].client->ps.viewangles, ent->s.apos.trBase );
	}
	c->carrier = ent->s.number;
}

static int Kinds( const expCast_t *c );

static void ShowState( expCast_t *c, expForceState_t state, int time )
{
	gentity_t *ent = &g_entities[c->carrier];

	if ( !c->carrier )
	{
		return;
	}
	ent->s.torsoAnim = Kinds( c );
	ent->s.eventParm = state;
	ent->s.otherEntityNum2 = c->target;
	ent->s.pos.trType = state == EFS_TRAVEL ? TR_LINEAR : TR_STATIONARY;
	ent->s.pos.trTime = c->stateStart;
	ent->s.pos.trDuration = time;
	VectorCopy( state == EFS_TRAVEL ? c->origin : c->pos, ent->s.pos.trBase );
	VectorClear( ent->s.pos.trDelta );
	if ( state == EFS_TRAVEL && time > 0 )
	{
		VectorSubtract( c->end, c->origin, ent->s.pos.trDelta );
		VectorScale( ent->s.pos.trDelta, 1000.0f / time, ent->s.pos.trDelta );
	}
	VectorCopy( c->pos, ent->r.currentOrigin );
	Viewers( c, ent, qfalse );
	trap->LinkEntity( (sharedEntity_t *)ent );
}

static void FreeCarrier( expCast_t *c )
{
	const int num = c->carrier;

	if ( num )
	{
		c->carrier = 0;
		numCarriers--;
		G_FreeEntity( &g_entities[num] );
	}
}

/* the impact for clients without this cgame: an effect of the game */
static void OthersSeeHit( const expCast_t *c )
{
	gentity_t	*te;
	vec3_t		dir;

	if ( !hitEffect[c->net] || level.num_entities > ENTITYNUM_MAX_NORMAL - 64 )
	{
		return;
	}
	VectorSubtract( c->origin, c->pos, dir );
	VectorNormalize( dir );
	te = G_PlayEffectID( hitEffect[c->net], (float *)c->pos, dir );
	Viewers( c, te, qtrue );
}

/* A sound of Jedi Academy: only for clients that do not see the cast. The others play it themselves where they have no SWTOR effect for the
   power (cg_expforce.c), counted: how often it was heard on the cast's target goes to them with its entity */
static void Sound( const expCast_t *c, gentity_t *ent, int channel, int sound, qboolean count )
{
	gentity_t *te;

	if ( !c || !c->carrier )
	{	// nobody sees it
		if ( sound )
		{
			G_Sound( ent, channel, sound );
		}
		return;
	}
	if ( count )
	{
		g_entities[c->carrier].s.generic1 = ( g_entities[c->carrier].s.generic1 + 1 ) & 255;
	}
	if ( sound && level.num_entities <= ENTITYNUM_MAX_NORMAL - 64 )
	{
		te = G_SoundTempEntity( ent->r.currentOrigin, EV_GENERAL_SOUND, channel );
		te->s.eventParm = sound;
		te->s.saberEntityNum = channel;
		Viewers( c, te, qtrue );
	}
}

/* both his sabers are on their way: he can neither strike nor block with them */
qboolean ExpForce_SabersAway( const gentity_t *ent )
{
	int i;

	for ( i = 0; i < MAX_CASTS && on && ent && ent->client; i++ )
	{
		if ( casts[i].state == ECS_TRAVEL && casts[i].caster == ent->s.number && BG_ExpForce_Net( casts[i].net )->saber == EFR_THROW )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/*
	the pose
*/
static expCast_t *Posed( const gentity_t *ent )
{
	int i;

	for ( i = 0; i < MAX_CASTS; i++ )
	{
		if ( casts[i].state != ECS_FREE && casts[i].posed && casts[i].caster == ent->s.number )
		{
			return &casts[i];
		}
	}
	return NULL;
}

expForceDef_t *ExpForce_Casting( const gentity_t *ent )
{
	const expCast_t *c = on ? Posed( ent ) : NULL;
	return c && ( c->state == ECS_CAST || c->state == ECS_CHANNEL || c->state == ECS_STRIKE ) ? BG_ExpForce_Net( c->net ) : NULL;
}

static void SetPose( gentity_t *ent, expCast_t *c, int anim )
{
	playerState_t *ps = &ent->client->ps;

	c->anim = anim;
	if ( anim >= 0 )
	{	// (renewed in every frame, and longer than any frame, so that it cannot run out in between)
		ps->forceHandExtend = HANDEXTEND_TAUNT;
		ps->forceDodgeAnim = anim;
		ps->forceHandExtendTime = level.time + 1000;
	}
}

static qboolean PoseTaken( const gentity_t *ent, const expCast_t *c )
{
	const playerState_t *ps = &ent->client->ps;
	return ( c->anim >= 0 && ( ps->forceHandExtend != HANDEXTEND_TAUNT || ps->forceDodgeAnim != c->anim ) ) ? qtrue : qfalse;
}

static void EndPose( expCast_t *c )
{
	gentity_t *ent = c->posed ? Entity( c->caster, c->casterGen ) : NULL;

	c->posed = qfalse;
	if ( !ent )
	{
		return;
	}
	if ( c->stockBeam )
	{
		ent->client->ps.activeForcePass = 0;
	}
	if ( c->anim >= 0 && !PoseTaken( ent, c ) )
	{
		ent->client->ps.forceHandExtend = HANDEXTEND_NONE;
		ent->client->ps.forceHandExtendTime = 0;
	}
}

static expCast_t *FreeCast( void )
{
	int i;

	for ( i = 0; i < MAX_CASTS; i++ )
	{
		if ( casts[i].state == ECS_FREE )
		{
			return &casts[i];
		}
	}
	return NULL;
}

/* without the SWTOR effects, and for who has another cgame, a beam looks like the game's own */
static void ShowBeam( gentity_t *ent, expCast_t *c )
{
	ent->client->ps.activeForcePass = beams[c->net] == EFB_DRAIN ? FORCE_LEVEL_3 + FORCE_LEVEL_2 : FORCE_LEVEL_2;
	c->stockBeam = qtrue;
}

/* the pose after the release: with anim_hold_ms the hand stays out while the effect is still on it */
static int EndingPose( const expCast_t *c, const expForceDef_t *d )
{
	if ( d->animHoldMs > 0 && level.time < c->poseStart + d->animHoldMs )
	{	// (without a loop the one of the cast: for a power that has no wind-up, its hands strike later than its effect begins)
		return d->anims[1] >= 0 ? d->anims[1] : c->anim;
	}
	return d->anims[2] >= 0 ? d->anims[2] : c->anim;
}

/* the pose now. left: ms until the strike, < 0 = none */
static int CastPose( const expCast_t *c, const expForceDef_t *d, int left )
{
	return d->anims[BG_ExpForce_PoseAt( d, level.time - c->start, left )];
}

/* the hands after the wind-up: the animation's end, then they are free. wait: ms until the strike */
static void Recover( expCast_t *c, const expForceDef_t *d, int wait )
{
	gentity_t *ent = Entity( c->caster, c->casterGen );

	if ( ent && c->stockBeam )
	{
		ent->client->ps.activeForcePass = 0;
		c->stockBeam = qfalse;
	}
	if ( !ent || ( d->recoveryMs <= 0 && wait <= 0 ) )
	{
		EndPose( c );
		return;
	}
	c->poseStart = level.time;
	c->poseEnd = level.time + ( wait > 0 ? Q_max( d->recoveryMs, wait + EXPFORCE_AFTER_STRIKE ) : d->recoveryMs );
	SetPose( ent, c, wait > 0 ? CastPose( c, d, wait ) : EndingPose( c, d ) );
}

/*
	the end
*/
static void Finish( expCast_t *c, expForceState_t state )
{
	c->state = ECS_DONE;
	c->stateStart = level.time;
	c->carrierEnd = level.time + LINGER;
	ShowState( c, state, 0 );
}

/* it has arrived: over at once, or it stays for a while */
static void Land( expCast_t *c, int lasts )
{
	if ( lasts <= 0 )
	{
		Finish( c, EFS_HIT );
		return;
	}
	c->state = ECS_ACTIVE;
	c->stateStart = level.time;
	c->stateEnd = level.time + lasts;
	ShowState( c, EFS_ACTIVE, lasts );
}

/*
	what lasts: stun, root, slow, damage and healing over time, a shield
*/
/* A fighter under the ROTS rules: they have Force powers, states and an exact health of their own. He takes damage and nothing else */
static qboolean Marked( const gentity_t *ent )
{
	return ( ent->client->ps.eFlags & ( 1 << 12 ) ) ? qtrue : qfalse;
}

static expStatus_t *Has( const gentity_t *ent, expStatusKind_t kind )
{
	expStatus_t *s;

	if ( !on || !ent || ent - g_entities >= MAX_GENTITIES || !ent->client )
	{
		return NULL;
	}
	s = &ents[ent - g_entities].status[kind];
	return s->net && level.time < s->end ? s : NULL;
}

static void Take( gentity_t *victim, expStatusKind_t kind )
{
	expEnt_t *e = &ents[victim->s.number];

	if ( kind == EST_STUN && e->status[kind].net && victim->client->ps.forceHandExtend == HANDEXTEND_TAUNT && victim->client->ps.forceDodgeAnim == e->stunAnim )
	{
		victim->client->ps.forceHandExtend = HANDEXTEND_NONE;
		victim->client->ps.forceHandExtendTime = 0;
	}
	if ( kind == EST_CLOAK && e->status[kind].net && victim->client->ps.powerups[PW_CLOAKED] )
	{
		Jedi_Decloak( victim );
	}
	memset( &e->status[kind], 0, sizeof( e->status[kind] ) );
}

static void TakeAll( gentity_t *victim )
{
	int k;

	for ( k = 0; k < EST_NUM; k++ )
	{
		Take( victim, (expStatusKind_t)k );
	}
}

/* where one more effect over time goes: the place that this power of this caster has already, else a free one, else the one that ends first */
static expStatusKind_t OverPlace( const expCast_t *c, const gentity_t *victim )
{
	static const expStatusKind_t	places[] = { EST_OVER, EST_OVER2, EST_OVER3 };
	expStatusKind_t					best = EST_OVER;
	int								i, first = 0x7fffffff;

	for ( i = 0; i < (int)ARRAY_LEN( places ); i++ )
	{
		const expStatus_t	*s = Has( victim, places[i] );
		const int			end = s ? s->end : 0;

		if ( s && s->net == c->net && s->caster == c->caster && s->casterGen == c->casterGen )
		{
			return places[i];
		}
		if ( end < first )
		{
			first = end;
			best = places[i];
		}
	}
	return best;
}

static int bubblesEnd;		// nobody has a bubble that stops blades after this time

static void Give( const expCast_t *c, gentity_t *victim, expStatusKind_t kind, int ms, int value )
{
	const expForceDef_t	*d = BG_ExpForce_Net( c->net );
	const expStatus_t	*old;
	expStatus_t			*s;

	if ( kind == EST_OVER && ms > 0 )
	{
		kind = OverPlace( c, victim );
	}
	old = Has( victim, kind );
	s = &ents[victim->s.number].status[kind];
	if ( ms <= 0 || ( Marked( victim ) && !EST_IS_OVER( kind ) ) || ( kind == EST_SLOW && old && old->value < value )
		|| ( ( kind == EST_STUN || kind == EST_ROOT ) && old && old->end > level.time + ms ) )
	{	// (what holds him more stays)
		return;
	}
	Take( victim, kind );
	s->net = c->net;
	s->start = level.time;
	s->end = level.time + ms;
	s->value = value;
	s->caster = c->caster;
	s->casterGen = c->casterGen;
	s->serial = c->serial;
	s->health = victim->health;		// the hit that brings it does not end it
	s->left = kind == EST_RESIST ? d->resistHits : kind == EST_MEND ? d->mendHits : 0;
	if ( kind == EST_REPEL && d->repelRadius )
	{
		bubblesEnd = Q_max( bubblesEnd, s->end );
	}
	if ( kind == EST_CLOAK )
	{
		Jedi_Cloak( victim );
	}
	if ( EST_IS_OVER( kind ) )
	{
		s->clock.now = level.time;
		s->clock.next = level.time + d->overTickMs;
		s->clock.left = d->overMs / d->overTickMs;
		s->clock.tickMs = d->overTickMs;
	}
}

/* what the target has from this cast, for the clients */
static int Kinds( const expCast_t *c )
{
	const gentity_t	*victim = Entity( c->target, c->targetGen );
	int				k, bits = ( c->echo ? EXPFORCE_ECHO : 0 ) | ( c->blocked ? EXPFORCE_BLOCKED : 0 ) | ( c->pulse ? EXPFORCE_PULSE : 0 );

	for ( k = 0; k < EST_NUM && victim; k++ )
	{
		const expStatus_t *s = Has( victim, (expStatusKind_t)k );
		if ( s && s->serial == c->serial )
		{
			bits |= EXPFORCE_KIND( k );
		}
	}
	return bits;
}

/* ms of the longest that he has from this cast */
static int Lasts( const expCast_t *c, const gentity_t *victim )
{
	int k, ms = 0;

	for ( k = 0; k < EST_NUM; k++ )
	{
		const expStatus_t *s = Has( victim, (expStatusKind_t)k );
		if ( s && s->serial == c->serial )
		{
			const expForceDef_t *d = BG_ExpForce_Net( s->net );
			// (renewed by hits it may last longer; it is asked again each frame)
			ms = Q_max( ms, ( k == EST_RESIST && d->renewMs ? s->start + d->renewMs : s->end ) - level.time );
		}
	}
	return ms;
}

static qboolean Boss( const gentity_t *ent )
{
	return ( ent->NPC && ( ent->NPC->aiFlags & NPCAI_BOSS_CHARACTER ) ) ? qtrue : qfalse;
}

static qboolean CanHold( const gentity_t *victim )
{
	const playerState_t *ps = &victim->client->ps;

	return ( !Marked( victim ) && BG_KnockDownable( &victim->client->ps ) && !ps->saberLockFrame && ps->saberLockTime <= level.time && !victim->client->sess.raceMode
		&& ( victim->s.eType == ET_NPC || g_expandedforcepowers_control.integer ) && victim->s.NPC_class != CLASS_VEHICLE
		&& !Boss( victim ) && !Rosh_BeingHealed( &g_entities[victim->s.number] ) ) ? qtrue : qfalse;
}

/* the powers of the game that his hands hold on to */
static void StopHands( gentity_t *ent )
{
	static const forcePowers_t	hands[] = { FP_GRIP, FP_LIGHTNING, FP_DRAIN };
	int							i;

	for ( i = 0; i < (int)ARRAY_LEN( hands ); i++ )
	{
		if ( ent->client->ps.fd.forcePowersActive & ( 1 << hands[i] ) )
		{
			WP_ForcePowerStop( ent, hands[i] );
		}
	}
}

/* stun and root. The next one has to wait, but for a root shorter than a second: that is only the weight of a hit */
static void Restrain( const expCast_t *c, gentity_t *victim, const expForceDef_t *d )
{
	expEnt_t		*e = &ents[victim->s.number];
	const qboolean	brief = !d->stunMs && d->rootMs < 1000 ? qtrue : qfalse;

	if ( ( !d->stunMs && !d->rootMs ) || !CanHold( victim ) || ( !brief && level.time < e->guard ) )
	{
		return;
	}
	if ( d->stunMs )
	{
		ExpForce_Cancel( victim, qfalse );
		StopHands( victim );
		e->stunAnim = BG_HasAnimation( victim->localAnimIndex, BOTH_SONICPAIN_HOLD ) ? BOTH_SONICPAIN_HOLD : BOTH_CHOKE3;
	}
	Give( c, victim, EST_STUN, d->stunMs, 0 );
	Give( c, victim, EST_ROOT, d->rootMs, 0 );
	if ( !brief )
	{
		e->guard = level.time + Q_max( d->stunMs, d->rootMs ) + HOLD_GUARD;
	}
}

qboolean ExpForce_HasStatus( const gentity_t *ent, expStatusKind_t kind )
{
	return Has( ent, kind ) ? qtrue : qfalse;
}

qboolean ExpForce_HasOver( const gentity_t *ent, const expForceDef_t *def )
{
	int k;

	for ( k = 0; k < EST_NUM; k++ )
	{
		const expStatus_t *s = EST_IS_OVER( k ) ? Has( ent, (expStatusKind_t)k ) : NULL;
		if ( s && BG_ExpForce_Net( s->net ) == def )
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean ExpForce_ShieldReady( const gentity_t *ent )
{
	return level.time >= ents[ent->s.number].shieldLock ? qtrue : qfalse;
}

qboolean ExpForce_Held( const gentity_t *ent )
{
	return Has( ent, EST_STUN ) && !Marked( ent ) ? qtrue : qfalse;
}

/* ps.basespeed is made of it and goes to the client, so the client's prediction follows */
void ExpForce_Speed( gentity_t *ent )
{
	const expStatus_t	*s;
	const expCast_t		*c;

	if ( !on || !ent->client || Marked( ent ) )
	{
		return;
	}
	c = Posed( ent );
	if ( Has( ent, EST_STUN ) || Has( ent, EST_ROOT )
		|| ( c && c->state == ECS_RELEASE && BG_ExpForce_Net( c->net )->leap )	// (his keys do not steer the flight)
		|| ( c && c->state != ECS_ACTIVE && c->state != ECS_DONE && BG_ExpForce_Net( c->net )->move == EFM_STILL ) )
	{
		ent->client->ps.speed = 0;
		return;
	}
	s = Has( ent, EST_SPEED );
	if ( s )
	{
		ent->client->ps.speed = ent->client->ps.speed * s->value / 100;
	}
	s = Has( ent, EST_SLOW );
	if ( s )
	{
		const expForceDef_t	*d = BG_ExpForce_Net( s->net );
		int					left = s->value;
		if ( d->slowEnd && s->end > s->start )
		{
			left += ( d->slowEnd - left ) * ( level.time - s->start ) / ( s->end - s->start );
		}
		ent->client->ps.speed = ent->client->ps.speed * left / 100;
	}
}

/* ps.gravity goes to the client as well, so his own picture of a leap agrees with this one */
void ExpForce_Gravity( gentity_t *ent )
{
	expEnt_t *e = &ents[ent->s.number];

	if ( e->flies <= level.time || !ent->client )
	{
		return;
	}
	if ( ent->client->ps.groundEntityNum != ENTITYNUM_NONE )
	{	// down again
		e->flies = 0;
		return;
	}
	ent->client->ps.gravity *= e->pull;
}

/* the cast that left it on him, while it is shown */
static const expCast_t *CastOn( const gentity_t *ent, int serial )
{
	int i;

	for ( i = 0; i < MAX_CASTS; i++ )
	{
		if ( casts[i].state == ECS_ACTIVE && casts[i].serial == serial && casts[i].target == ent->s.number )
		{
			return &casts[i];
		}
	}
	return NULL;
}

static qboolean MayHurt( gentity_t *self, gentity_t *other, const expForceDef_t *d );

/* how his ward looks when it takes something: from who has it to who hit him, a short entity of its own */
static void Pulse( gentity_t *who, const gentity_t *by, int net )
{
	expEnt_t	*e = &ents[who->s.number];
	expCast_t	*c;

	if ( ( level.time - e->pulse < PULSE_EVERY && level.time >= e->pulse ) || numCarriers >= MAX_CARRIERS - CARRIERS_KEPT || !( c = FreeCast() ) )
	{
		return;
	}
	e->pulse = level.time;
	memset( c, 0, sizeof( *c ) );
	c->net = net;
	c->caster = who->s.number;
	c->casterGen = e->gen;
	c->target = by && by->client ? by->s.number : who->s.number;
	c->targetGen = ents[c->target].gen;
	c->start = level.time;
	c->echo = c->pulse = qtrue;
	c->anim = -1;
	Chest( who, c->origin );
	Chest( &g_entities[c->target], c->pos );
	NewCarrier( c, Seed() );
	if ( c->carrier )
	{	// (else it stays a free one)
		g_entities[c->carrier].s.otherEntityNum = ENTITYNUM_NONE;
		g_entities[c->carrier].s.generic1 = 1;
		Land( c, 0 );
	}
}

/* a ward that holds only so many hits has taken one (a blade touches several times in one swing). With the last one its bounce ends too */
static void Struck( gentity_t *targ, expStatus_t *ward )
{
	expEnt_t	*e = &ents[targ->s.number];
	expStatus_t	*blades;

	if ( !ward->left || ( level.time - e->struck < HIT_EVERY && level.time >= e->struck ) )
	{
		return;
	}
	e->struck = level.time;
	if ( !--ward->left )
	{
		ward->end = level.time;
		blades = Has( targ, EST_REPEL );
		if ( blades && blades->net == ward->net )
		{
			blades->end = level.time;
		}
	}
}

/* from the saber code of both kinds and from G_Damage: his blade gets no farther than the ward */
qboolean ExpForce_Repels( gentity_t *targ, gentity_t *attacker )
{
	const expStatus_t	*s = targ && targ->health > 0 ? Has( targ, EST_REPEL ) : NULL;
	playerState_t		*ps;

	if ( !s || !attacker || !attacker->client || attacker == targ || Marked( targ ) )
	{
		return qfalse;
	}
	ps = &attacker->client->ps;
	if ( ps->saberInFlight || BG_SaberInAttack( ps->saberMove ) || BG_SaberInSpecial( ps->saberMove ) || ( ps->eFlags & EF_ROTS_COMBAT ) )
	{	// (a blade that only leans on him is kept off quietly. A fighter by the ROTS rules has no such moves: he comes here once a blow)
		expStatus_t *ward = Has( targ, EST_RESIST );

		Pulse( targ, attacker, s->net );
		if ( ward && ward->net == s->net )
		{	// a blow that bounces is one that the ward has held
			Struck( targ, ward );
		}
		if ( !ps->saberInFlight && !BG_SaberInSpecial( ps->saberMove ) && !( ps->eFlags & EF_ROTS_COMBAT ) )
		{
			ps->saberBlocked = BLOCKED_ATK_BOUNCE;
		}
	}
	return qtrue;
}

int ExpForce_RepelRadius( gentity_t *targ )
{
	const expStatus_t	*s = on && targ && targ->client && targ->health > 0 && !Marked( targ ) ? Has( targ, EST_REPEL ) : NULL;
	const expForceDef_t	*d = s ? BG_ExpForce_Net( s->net ) : NULL;

	return d ? d->repelRadius : 0;
}

/* from the saber code of both kinds, before it looks for whom the blade hits. A blade that is not swung goes in: his body still keeps it off */
qboolean ExpForce_BladeStops( gentity_t *self, const vec3_t start, const vec3_t end )
{
	const playerState_t	*ps = &self->client->ps;
	vec3_t				blade, at, way;
	trace_t				tr;
	float				size, along;
	int					i, radius;

	if ( !on || level.time > bubblesEnd || ( !BG_SaberInAttack( ps->saberMove ) && !BG_SaberInSpecial( ps->saberMove ) ) )
	{
		return qfalse;
	}
	VectorSubtract( end, start, blade );
	size = DotProduct( blade, blade );
	for ( i = 0; i < level.num_entities; i++ )
	{
		gentity_t *other = &g_entities[i];

		if ( other == self || !other->inuse || !other->client || !( radius = ExpForce_RepelRadius( other ) ) || OnSameTeam( self, other )
			|| ( ps->duelInProgress && ps->duelIndex != i ) || ( other->client->ps.duelInProgress && other->client->ps.duelIndex != self->s.number ) )
		{	// (whom he cannot hurt does not stop his blade either)
			continue;
		}
		Chest( other, at );
		VectorSubtract( at, start, way );
		along = size > 0 ? Com_Clamp( 0, 1, DotProduct( way, blade ) / size ) : 0;
		VectorMA( start, along, blade, way );
		if ( DistanceSquared( at, way ) > radius * radius )
		{
			continue;
		}
		JP_Trace( &tr, at, NULL, NULL, way, other->s.number, CONTENTS_SOLID, qfalse, 0, 0 );
		if ( tr.fraction == 1 && ExpForce_Repels( other, self ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/* percent of all that is not the world's own. The rest below 1 waits for the next hit: many are only 1 or 2 */
static int Resist( gentity_t *targ, gentity_t *attacker, int take, int mod )
{
	static qboolean		back;			// thorns give no thorns
	expStatus_t			*s = Has( targ, EST_RESIST );
	const expForceDef_t	*d = s ? BG_ExpForce_Net( s->net ) : NULL;
	expEnt_t			*e = &ents[targ->s.number];
	int					part;

	if ( !d || ( d->resistWhat != ERW_ALL && ( d->resistWhat == ERW_FORCE ) != ( mod == MOD_FORCE_DARK ) ) )
	{
		return take;
	}
	s->rest += take * s->value * 0.01f;
	part = Q_min( take, (int)( s->rest + 0.001f ) );
	s->rest = Q_max( s->rest - part, 0.0f );
	Pulse( targ, attacker, s->net );
	if ( d->renewMs )
	{
		s->end = Q_max( s->end, Q_min( level.time + d->resistMs, s->start + d->renewMs ) );
	}
	Struck( targ, s );
	if ( d->thorns && !back && attacker && attacker->client && attacker != targ && attacker->health > 0 && MayHurt( targ, attacker, d )
		&& ( level.time - e->thorns >= 1000 || level.time < e->thorns ) && Distance( targ->r.currentOrigin, attacker->r.currentOrigin ) <= THORNS_REACH )
	{
		e->thorns = level.time;
		back = qtrue;
		G_Damage( attacker, targ, targ, NULL, NULL, Q_max( 1, BG_ExpForce_Scale( d->thorns, g_expandedforcepowers_damageScale.value ) ), DAMAGE_NO_KNOCKBACK, MOD_FORCE_DARK );
		back = qfalse;
	}
	return take - part;
}

/* from G_Damage, before armour and the game's own Protect */
int ExpForce_Absorb( gentity_t *targ, gentity_t *attacker, int take, int dflags, int mod )
{
	expStatus_t	*s = NULL;
	int			part;

	if ( !on || !targ->client || take <= 0 || ( dflags & DAMAGE_NO_PROTECTION ) || Marked( targ ) || !( Has( targ, EST_SHIELD ) || Has( targ, EST_RESIST ) ) )
	{
		return take;
	}
	switch ( mod )
	{	// the world's, not an enemy's
	case MOD_WATER: case MOD_SLIME: case MOD_LAVA: case MOD_CRUSH: case MOD_TELEFRAG: case MOD_FALLING: case MOD_SUICIDE:
	case MOD_TRIGGER_HURT: case MOD_TEAM_CHANGE:
		return take;
	default:
		break;
	}
	take = Resist( targ, attacker, take, mod );
	s = Has( targ, EST_SHIELD );
	if ( !s || take <= 0 )
	{
		return take;
	}
	part = Q_min( take, s->value );
	s->value -= part;
	if ( part && ( level.time - ents[targ->s.number].shieldSound >= 200 || level.time < ents[targ->s.number].shieldSound ) )
	{
		ents[targ->s.number].shieldSound = level.time;
		Sound( CastOn( targ, s->serial ), targ, CHAN_ITEM, shieldHitSound, qtrue );
	}
	return take - part;
}

static qboolean Helps( const expForceDef_t *d );

/* the same cast, shown on one more victim. blocked: nothing got through */
static void Echo( const expCast_t *c, gentity_t *victim, qboolean blocked )
{
	expCast_t *e = numCarriers < MAX_CARRIERS - CARRIERS_KEPT ? FreeCast() : NULL;

	if ( !e )
	{
		return;
	}
	memset( e, 0, sizeof( *e ) );
	e->net = c->net;
	e->caster = c->caster;
	e->casterGen = c->casterGen;
	e->target = victim->s.number;
	e->targetGen = ents[e->target].gen;
	e->start = c->start;
	e->serial = c->serial;
	e->echo = qtrue;
	e->blocked = blocked;
	e->anim = -1;
	VectorCopy( c->pos, e->origin );
	Chest( victim, e->pos );
	NewCarrier( e, Seed() );
	if ( e->carrier )
	{	// (else it stays a free one)
		g_entities[e->carrier].s.otherEntityNum = c->target;
		g_entities[e->carrier].s.generic1 = Helps( BG_ExpForce_Net( c->net ) ) ? 0 : 1;
		Land( e, blocked || BG_ExpForce_Net( c->net )->target == EFT_GROUND ? 0 : Lasts( e, victim ) );
	}
}

/* cut off, whatever it was doing */
static void Drop( expCast_t *c )
{
	EndPose( c );
	if ( c->state != ECS_DONE )
	{
		Finish( c, EFS_GONE );
	}
}

/* ends what he casts, and that power waits at least so long. The entity tells it his client, which counts for itself */
static void Interrupt( gentity_t *victim, int ms )
{
	expCast_t *c = Posed( victim );

	if ( ms <= 0 || Marked( victim ) || Boss( victim ) )
	{
		return;
	}
	if ( c && c->state == ECS_RELEASE )
	{	// too late, it only waits for its strike
		EndPose( c );
	}
	StopHands( victim );
	if ( !c || ( c->state != ECS_CAST && c->state != ECS_CHANNEL ) )
	{
		return;
	}
	BG_ExpForce_LockCooldown( &ents[victim->s.number].cooldowns, c->net, level.time, ms );
	Drop( c );
	if ( c->carrier )
	{
		g_entities[c->carrier].s.pos.trDuration = ms;
	}
}

/* his hands are needed elsewhere: what has left them goes on */
static void CutOff( expCast_t *c, qboolean flying )
{
	if ( c->state == ECS_ACTIVE || ( c->state == ECS_TRAVEL && !flying ) )
	{
		EndPose( c );
		return;
	}
	if ( c->state == ECS_CHANNEL && BG_ExpForce_Net( c->net )->knockLast && Entity( c->target, c->targetGen ) )
	{	// whom he held is free
		gentity_t		*target = &g_entities[c->target];
		const expStatus_t *s = Has( target, EST_STUN );
		if ( s && s->serial == c->serial )
		{
			Take( target, EST_STUN );
		}
	}
	Drop( c );
}

void ExpForce_Cancel( gentity_t *ent, qboolean flying )
{
	int i;

	if ( !on || !ent )
	{
		return;
	}
	if ( ent - g_entities < MAX_GENTITIES )
	{
		ents[ent - g_entities].waiting = 0;
		if ( flying && ent->client )
		{	// (a duel, another team)
			TakeAll( ent );
		}
	}
	for ( i = 0; i < MAX_CASTS; i++ )
	{
		// (one that waits for its strike no longer has his hands after a block)
		if ( casts[i].state != ECS_FREE && casts[i].caster == ent->s.number && ( casts[i].posed || flying || casts[i].state == ECS_RELEASE ) )
		{
			CutOff( &casts[i], flying );
		}
	}
}

void ExpForce_CancelAll( void )
{
	int i;

	if ( !on )
	{
		return;
	}
	for ( i = 0; i < MAX_CASTS; i++ )
	{
		if ( casts[i].state != ECS_FREE )
		{
			Drop( &casts[i] );
			FreeCarrier( &casts[i] );
			casts[i].state = ECS_FREE;
		}
	}
	for ( i = 0; i < MAX_GENTITIES; i++ )
	{
		if ( g_entities[i].inuse && g_entities[i].client )
		{
			TakeAll( &g_entities[i] );
		}
	}
}

/*
	who may do what to whom
*/
static int UserOf( const gentity_t *ent )
{
	return ent->s.eType == ET_NPC ? EFU_NPC : ( ent->r.svFlags & SVF_BOT ) ? EFU_BOT : EFU_PLAYER;
}

/* he only watches: he may have health and a place, but nobody can touch him */
static qboolean Watches( const gentity_t *ent )
{
	return ( ent->s.number < MAX_CLIENTS && ( ent->client->sess.sessionTeam == TEAM_SPECTATOR || ( ent->client->ps.pm_flags & PMF_FOLLOW )
		|| ent->client->tempSpectate >= level.time ) ) ? qtrue : qfalse;
}

/* by the profile, the grants, the side and the class: EFP_... */
static int PermissionCode( const gentity_t *ent, int net, const expForceDef_t *d )
{
	const expEnt_t	*e = &ents[ent->s.number];
	const int		user = UserOf( ent );
	const qboolean	granted = ( BIT( e->granted, net ) || BG_ExpForce_InList( profile->grant, d->id ) ) ? qtrue : qfalse;

	if ( d->kind == EFK_CINEMATIC || !( d->users & user ) )
	{
		return EFP_NOT_FOR;
	}
	if ( BIT( e->taken, net ) )
	{
		return EFP_TAKEN;
	}
	if ( ( user == EFU_BOT && !g_expandedforcepowers_bots.integer ) || ( user == EFU_NPC && !g_expandedforcepowers_npcs.integer ) )
	{
		return EFP_SWITCHED_OFF;
	}
	if ( d->needsGrant && !granted )
	{
		return EFP_GRANT;
	}
	if ( user == EFU_NPC )
	{	// (its .npc file or a script names it)
		return EFP_OK;
	}
	if ( d->boss && !g_expandedforcepowers_bossabilities.integer && !( mode == 2 && granted ) )
	{
		return EFP_BOSS;
	}
	if ( d->side && g_expandedforcepowers_alignment.integer && !G_ForceBothSides() && ent->client->ps.fd.forceSide != d->side )
	{
		return d->side == FORCE_DARKSIDE ? EFP_DARK : EFP_LIGHT;
	}
	if ( d->classes && g_expandedforcepowers_classrestrictions.integer && !( d->classes & e->classes ) )
	{
		return EFP_CLASS;
	}
	return EFP_OK;
}

static const char *Permission( const gentity_t *ent, int net, const expForceDef_t *d )
{
	const int code = PermissionCode( ent, net, d );

	if ( code == EFP_NOT_FOR && UserOf( ent ) == EFU_NPC )
	{
		return "is not for NPCs";
	}
	return code == EFP_OK ? NULL : bgExpForcePermissionNames[code];
}

/* the rules of the power of the game that it follows (as in WP_ForcePowerUsable, which also asks whether he knows that power) */
static const char *Forbidden( gentity_t *ent, const expForceDef_t *d )
{
	const gclient_t		*client = ent->client;
	const playerState_t	*ps = &client->ps;
	const int			bit = 1 << d->power;
	const int			needHand = ( 1 << FP_PUSH ) | ( 1 << FP_PULL ) | ( 1 << FP_TELEPATHY ) | ( 1 << FP_GRIP ) | ( 1 << FP_LIGHTNING ) | ( 1 << FP_DRAIN );

	if ( level.intermissiontime || level.intermissionQueued || level.pause.state != PAUSE_NONE )
	{
		return "cannot be used now";
	}
	if ( ent->health <= 0 || ps->stats[STAT_HEALTH] <= 0 || ( ps->eFlags & EF_DEAD ) || ps->pm_type > PM_FLOAT || client->noclip || Watches( ent ) )
	{
		return "cannot be used now";
	}
	if ( Marked( ent ) )
	{
		return "cannot be used under the ROTS rules";
	}
	if ( ( g_forcePowerDisable.integer & bit ) || ps->saberLockFrame || ( !ps->duelInProgress && ( JK2O_FORCEDISABLEFFA & bit ) )
		|| ( client->sess.raceMode && !ps->duelInProgress ) || !BG_CanUseFPNow( level.gametype, &ent->client->ps, level.time, (forcePowers_t)d->power ) )
	{
		return "is not allowed here";
	}
	if ( JK2O_DEBUGMELEE && ( ps->pm_flags & PMF_STUCK_TO_WALL ) )
	{
		return "cannot be used on a wall";
	}
	if ( d->saber && ( ps->weapon != WP_SABER || !ps->saberEntityNum || ps->saberInFlight || BG_SabersOff( &ent->client->ps ) ) )
	{
		return "needs a lit saber in your hand";
	}
	if ( d->saber == EFR_THROW && ( !client->saber[1].model[0] || ps->saberHolstered ) )
	{
		return "needs two lit sabers";
	}
	if ( !ps->saberHolstered && client->saber[0].model[0] && ( ( !d->saber && g_saberRestrictForce.integer && ( needHand & bit ) )
		|| ( ( client->saber[0].forceRestrictions | client->saber[1].forceRestrictions ) & bit ) ) )
	{
		return "needs a free hand";
	}
	return NULL;
}

qboolean ExpForce_Friends( gentity_t *a, gentity_t *b )
{
	if ( a == b || OnSameTeam( a, b ) )
	{
		return qtrue;
	}
	if ( a->s.eType != ET_NPC && b->s.eType != ET_NPC )
	{
		return qfalse;
	}
	return ( a->client->playerTeam == b->client->playerTeam && a->client->playerTeam != NPCTEAM_FREE
		&& !( a->s.eType == ET_NPC && a->enemy == b ) && !( b->s.eType == ET_NPC && b->enemy == a ) ) ? qtrue : qfalse;
}

/* G_Damage would do nothing to him now. Then a power without damage does nothing either */
static qboolean Spared( const gentity_t *self, const gentity_t *other )
{
	const gclient_t *client = other->client;

	return ( ( ( client->ps.eFlags & EF_INVULNERABLE ) && client->invulnerableTimer > level.time ) || client->invincibleTime > level.time
		|| ( ( other->flags & FL_GODMODE ) && other->s.eType != ET_NPC )
		|| ( level.gametype == GT_JEDIMASTER && !g_friendlyFire.value && !client->ps.isJediMaster && !self->client->ps.isJediMaster
		&& G_ThereIsAMaster() ) ) ? qtrue : qfalse;
}

static qboolean Races( const gentity_t *ent )
{
	return ( ent->client->sess.raceMode && !ent->client->ps.duelInProgress ) ? qtrue : qfalse;
}

/* Under the JK2 1.02 saber system ForcePowerUsableOn asks for less (w_force_jk2.c). The powers here have the same rules under all three, so the
   rest of it stands here once more */
static qboolean UsableOn( gentity_t *self, gentity_t *other, forcePowers_t power )
{
	const playerState_t *ps = &other->client->ps;

	if ( !ForcePowerUsableOn( self, other, power ) )
	{
		return qfalse;
	}
	if ( !JK2SABER() )
	{
		return qtrue;
	}
	if ( self->client->noclip || other->client->noclip || Races( self ) || Races( other )
		|| ( power == FP_GRIP && ( ( ps->fd.forcePowersActive & ( 1 << FP_ABSORB ) ) || ( ps->weapon == WP_SABER && BG_SaberInSpecial( ps->saberMove ) ) ) )
		|| ( ( power == FP_PUSH || power == FP_PULL ) && BG_InKnockDown( ps->legsAnim ) && !g_pushPullKnockDown.integer
		&& !( g_tweakForce.integer & FT_PUSHPULLKD ) ) )
	{
		return qfalse;
	}
	return ( other->s.eType != ET_NPC || ( other->s.NPC_class == CLASS_VEHICLE ? power == FP_LIGHTNING : level.gametype != GT_SIEGE ) ) ? qtrue : qfalse;
}

static qboolean MayHurt( gentity_t *self, gentity_t *other, const expForceDef_t *d )
{
	if ( other == self || !other->inuse || !other->client || !other->takedamage || other->health <= 0 || Watches( other ) || Spared( self, other )
		|| ( ExpForce_Friends( self, other ) && !( g_expandedforcepowers_friendlyfire.integer && g_friendlyFire.integer ) ) )
	{
		return qfalse;
	}
	return UsableOn( self, other, (forcePowers_t)d->power );
}

static qboolean MayHelp( gentity_t *self, gentity_t *other )
{
	return ( other->inuse && other->client && !Marked( other ) && other->health > 0 && ExpForce_Friends( self, other )
		&& ( other == self || ( !self->client->ps.duelInProgress && !other->client->ps.duelInProgress && !Watches( other ) ) ) ) ? qtrue : qfalse;
}

/* it is for friends */
static qboolean Helps( const expForceDef_t *d )
{
	return BG_ExpForce_Helps( d );
}

static float RangeScale( void )
{
	return g_expandedforcepowers_rangeScale.value > 0 ? g_expandedforcepowers_rangeScale.value : 0;
}

static float Range( const expForceDef_t *d )
{
	return d->range * RangeScale();
}

/* asked when a target is chosen. Who comes nearer afterwards is still hit */
static qboolean TooNear( const gentity_t *self, const gentity_t *other, const expForceDef_t *d )
{
	vec3_t eye, at;

	if ( d->rangeMin <= 0 )
	{
		return qfalse;
	}
	Eye( self, eye );
	Chest( other, at );
	return Distance( eye, at ) < d->rangeMin * RangeScale() ? qtrue : qfalse;
}

static qboolean InSight( const gentity_t *self, const gentity_t *other )
{
	vec3_t	eye, at;
	trace_t	tr;

	Eye( self, eye );
	Chest( other, at );
	JP_Trace( &tr, eye, NULL, NULL, at, self->s.number, MASK_SOLID, qfalse, 0, 0 );
	if ( tr.fraction == 1.0f || tr.entityNum == other->s.number )
	{
		return qtrue;
	}
	Eye( other, at );
	JP_Trace( &tr, eye, NULL, NULL, at, self->s.number, MASK_SOLID, qfalse, 0, 0 );
	return ( tr.fraction == 1.0f || tr.entityNum == other->s.number ) ? qtrue : qfalse;
}

/* in range, no farther than this many degrees from where he looks, and in sight. *dot: the cosine of that angle */
static qboolean ReachesBy( const gentity_t *self, const gentity_t *other, const expForceDef_t *d, float degrees, float more, float *dot )
{
	vec3_t	eye, at, dir, forward;
	float	cosine, front;

	Eye( self, eye );
	Chest( other, at );
	VectorSubtract( at, eye, dir );
	if ( VectorLength( dir ) > Range( d ) + more )
	{
		return qfalse;
	}
	AngleVectors( self->client->ps.viewangles, forward, NULL, NULL );
	// the angle goes to the nearest point of the body's upright middle line: the chest alone lies 30 degrees below the
	// eyes of somebody who touches it
	front = forward[0] * dir[0] + forward[1] * dir[1];
	if ( front > 0.0f )
	{
		dir[2] = Com_Clamp( other->r.currentOrigin[2] + other->r.mins[2] - eye[2], other->r.currentOrigin[2] + other->r.maxs[2] - eye[2],
			forward[2] * ( dir[0] * dir[0] + dir[1] * dir[1] ) / front );
	}
	VectorNormalize( dir );
	cosine = DotProduct( forward, dir );
	if ( dot )
	{
		*dot = cosine;
	}
	return ( ( degrees >= 180.0f || cosine >= cosf( DEG2RAD( degrees ) ) ) && InSight( self, other ) ) ? qtrue : qfalse;
}

static qboolean Reaches( const gentity_t *self, const gentity_t *other, const expForceDef_t *d, float degrees, float *dot )
{
	return ReachesBy( self, other, d, degrees, 0, dot );
}

/* the distance only, and that nothing protects him now: cheap enough for a bot to ask it of all his powers */
qboolean ExpForce_InRange( const gentity_t *ent, int net, const gentity_t *target )
{
	const expForceDef_t	*d = on ? BG_ExpForce_Net( net ) : NULL;
	vec3_t				eye, at;

	if ( !d || !target || !target->client )
	{
		return qfalse;
	}
	Eye( ent, eye );
	Chest( target, at );
	return ( Distance( eye, at ) <= Range( d ) && !TooNear( ent, target, d ) && !Spared( ent, target ) ) ? qtrue : qfalse;
}

qboolean ExpForce_Reaches( gentity_t *ent, int net, gentity_t *target )
{
	const expForceDef_t *d = on ? BG_ExpForce_Net( net ) : NULL;

	return ( d && ( d->target == EFT_SELF || ( target && target->client && ( Helps( d ) ? MayHelp( ent, target ) : MayHurt( ent, target, d ) )
		&& !TooNear( ent, target, d ) && Reaches( ent, target, d, 180.0f, NULL ) ) ) ) ? qtrue : qfalse;
}

/* who is at the crosshair, or closest to it */
static gentity_t *FindTarget( gentity_t *self, const expForceDef_t *d )
{
	const qboolean	help = Helps( d );
	const float		range = Range( d );
	int				list[MAX_GENTITIES], num, i;
	vec3_t			eye, mins, maxs;
	gentity_t		*best = NULL;
	float			bestDot = -2.0f, dot;

	Eye( self, eye );
	for ( i = 0; i < 3; i++ )
	{
		mins[i] = eye[i] - range;
		maxs[i] = eye[i] + range;
	}
	num = trap->EntitiesInBox( mins, maxs, list, MAX_GENTITIES );
	for ( i = 0; i < num; i++ )
	{
		gentity_t *other = &g_entities[list[i]];

		if ( !other->client || other == self || !( help ? MayHelp( self, other ) : MayHurt( self, other, d ) )
			|| TooNear( self, other, d ) || !Reaches( self, other, d, d->aim, &dot ) || dot <= bestDot )
		{
			continue;
		}
		best = other;
		bestDot = dot;
	}
	return best ? best : help && !d->pull ? self : NULL;
}

/*
	damage and healing
*/
/* his saber would take it now. Not JK2O_LIGHTNINGBLOCK: that is 0 under the JK2 1.02 saber system */
qboolean ExpForce_SaberBlocks( const gentity_t *victim )
{
	playerState_t *ps = &victim->client->ps;

	return ( g_lightningBlockEnabled.integer && !ExpForce_SabersAway( victim ) && ps->weapon == WP_SABER && !BG_SabersOff( ps ) && ps->saberBlocking
		&& ps->fd.forcePower >= g_lightningBlockCost.integer ) ? qtrue : qfalse;
}

/* The game's saber takes lightning (g_lightningBlockEnabled), but WP_SaberBlockLightning says no under the JK2 1.02 saber system. The powers
   here have the same rules under all three, so for that one its steps stand here once more */
static void SaberBlock( gentity_t *victim, gentity_t *attacker, int *damage )
{
	playerState_t	*ps = &victim->client->ps;
	vec3_t			from;

	if ( !ExpForce_SaberBlocks( victim ) )
	{
		return;
	}
	if ( !JK2SABER() )
	{
		WP_SaberBlockLightning( victim, attacker, damage );
		return;
	}
	ps->fd.forcePower = Q_max( 0, ps->fd.forcePower - g_lightningBlockCost.integer );
	*damage = 0;
	if ( ps->saberBlockTime < level.time )
	{
		Eye( attacker, from );
		WP_SaberBlockNonRandom( victim, from, qfalse );
	}
	ps->saberBlockTime = level.time + 200;
	ps->saberBlocking = qtrue;
	G_Sound( victim, CHAN_AUTO, G_SoundIndex( "sound/weapons/saber_plasma/kr_saberblock1.wav" ) );
}

/* qfalse: nothing got through. A power without damage is weighed as if it had a little: a saber and Absorb stop it in the same way.
   c: the cast that does it, NULL = a tick of what it left behind: that is quiet, and no saber stops it. *heard: he was within its reach */
static qboolean Hurt( const expCast_t *c, gentity_t *self, gentity_t *victim, const expForceDef_t *d, int net, int damage, int spent, qboolean *heard )
{
	gclient_t		*client = victim->client;
	const qboolean	quiet = c ? qfalse : qtrue;
	static qboolean	back;			// what comes back does not go back once more
	qboolean		harmless;
	vec3_t			dir, at;

	if ( !quiet )
	{
		self->client->dangerTime = level.time;
		self->client->ps.eFlags &= ~EF_INVULNERABLE;
		self->client->invulnerableTimer = 0;
	}
	if ( !MayHurt( self, victim, d ) || client->noLightningTime >= level.time )
	{
		return qfalse;
	}
	if ( !quiet && !back && victim != self && Has( victim, EST_REFLECT ) )
	{
		const expStatus_t	*s = Has( victim, EST_REFLECT );
		const int			part = damage * s->value / 100;
		Pulse( victim, self, s->net );
		*heard = qtrue;
		if ( part > 0 && MayHurt( victim, self, d ) )
		{
			back = qtrue;
			G_Damage( self, victim, victim, NULL, NULL, Q_max( 1, BG_ExpForce_Scale( part, g_expandedforcepowers_damageScale.value ) ), DAMAGE_NO_KNOCKBACK, MOD_FORCE_DARK );
			back = qfalse;
		}
		if ( s->value >= 100 )
		{
			return qfalse;
		}
		damage -= part;
	}
	if ( Has( self, EST_EMPOWER ) )
	{
		damage = damage * ( 100 + Has( self, EST_EMPOWER )->value ) / 100;
	}
	damage = BG_ExpForce_Scale( damage, g_expandedforcepowers_damageScale.value );
	harmless = damage <= 0 ? qtrue : qfalse;
	if ( harmless )
	{
		damage = FORCE_LEVEL_3;
	}
	if ( Jedi_BossShieldLightning( victim ) )
	{	// a boss of the campaign lets a third through, as with the game's own lightning
		damage /= 3;
	}
	else if ( d->saberBlock && !quiet )
	{
		SaberBlock( victim, self, &damage );
	}
	if ( client->ps.fd.forcePowersActive & ( 1 << FP_ABSORB ) )
	{	// (asked only when it is on: with g_fixLightning the function also gives Force to who does not absorb)
		const int left = WP_AbsorbConversion( victim, client->ps.fd.forcePowerLevel[FP_ABSORB], self, d->power, FORCE_LEVEL_3, spent );
		if ( left >= 0 )
		{
			damage = damage * left / FORCE_LEVEL_3;
		}
	}
	Chest( victim, at );
	VectorSubtract( at, self->client->ps.origin, dir );
	VectorNormalize( dir );
	if ( damage > 0 && !harmless )
	{	// (G_Damage makes 1 of 0)
		G_Damage( victim, self, self, dir, at, damage, quiet || Marked( victim ) ? DAMAGE_NO_KNOCKBACK : 0, MOD_FORCE_DARK );
	}
	if ( quiet )
	{
		return damage > 0 ? qtrue : qfalse;
	}
	// (one more victim is counted on the entity that shows him)
	Sound( c, victim, CHAN_BODY, hitSound[net], victim->s.number == c->target || c->state == ECS_CHANNEL ? qtrue : qfalse );
	*heard = qtrue;
	if ( d->power == FP_LIGHTNING && client->ps.electrifyTime < level.time + 400 )
	{
		client->ps.electrifyTime = level.time + 800;
	}
	if ( client->ps.powerups[PW_CLOAKED] )
	{
		Jedi_Decloak( victim );
		client->cloakToggleTime = level.time + Q_irand( 3000, 10000 );
	}
	return damage > 0 ? qtrue : qfalse;
}

/* One blow of a strike. Nothing is traced, the file says when, whom and how much. It is a saber hit like any other: armour, Protect, wards.
   Only the Manual Block Button stops it, and a ward from which blades bounce. qfalse: nothing got through */
static qboolean Blow( expCast_t *c, gentity_t *self, gentity_t *victim, const expForceDef_t *d, int damage, qboolean *heard )
{
	playerState_t	*ps = &self->client->ps;
	const int		move = ps->saberMove;
	qboolean		stopped = qfalse;
	vec3_t			dir, at;

	self->client->dangerTime = level.time;
	ps->eFlags &= ~EF_INVULNERABLE;
	self->client->invulnerableTimer = 0;
	if ( !MayHurt( self, victim, d ) )
	{
		return qfalse;
	}
	if ( Has( self, EST_EMPOWER ) )
	{
		damage = damage * ( 100 + Has( self, EST_EMPOWER )->value ) / 100;
	}
	damage = BG_ExpForce_Scale( damage, g_expandedforcepowers_damageScale.value );
	Chest( victim, at );
	VectorSubtract( at, ps->origin, dir );
	VectorNormalize( dir );
	*heard = qtrue;
	ps->saberMove = LS_A3_SPECIAL;		// (for the two functions: it is a special move, the attacker does not bounce)
	if ( ExpForce_Repels( victim, self ) )
	{
		stopped = qtrue;
	}
	else if ( d->saberBlock && victim->client->ps.userInt3 && WP_SaberCanBlock( victim, at, 0, MOD_SABER, qfalse, 3 ) )
	{
		stopped = qtrue;
		if ( d->saber == EFR_THROW )
		{	// (who threw it stands too far away to be thrown back)
			WP_SaberBlockNonRandom( victim, at, qfalse );
			G_Sound( victim, CHAN_AUTO, G_SoundIndex( va( "sound/weapons/saber/saberblock%d.wav", Q_irand( 1, 9 ) ) ) );
		}
		else if ( !Marked( victim ) && !c->charged )
		{	// (a fighter under the ROTS rules has a guard of his own)
			c->charged = qtrue;
			G_ManualBlockReact( self, victim, at, Q_max( damage, 2 ) );
		}
	}
	ps->saberMove = move;
	if ( stopped )
	{
		return qfalse;
	}
	if ( damage > 0 )
	{
		WP_SaberClearDamage();
		WP_SaberDamageAdd( victim->s.number, dir, at, damage, qfalse, DAMAGE_NO_KNOCKBACK );
		WP_SaberDoHit( self, ( c->hit & 1 ) && self->client->saber[1].model[0] && !ps->saberHolstered ? 1 : 0, 0 );
		WP_SaberApplyDamage( self );
		WP_SaberClearDamage();
	}
	return qtrue;
}

static void Heal( gentity_t *self, gentity_t *other, int amount )
{
	const int max = other->client->ps.stats[STAT_MAX_HEALTH];

	amount = BG_ExpForce_Scale( amount, g_expandedforcepowers_healingScale.value );
	if ( !MayHelp( self, other ) || other->health >= max )
	{
		return;
	}
	other->health = other->health + amount > max ? max : other->health + amount;
	other->client->ps.stats[STAT_HEALTH] = other->health;
}

/* who else is within the radius of a place, the closest first; at most max of them */
static int Gather( gentity_t *self, const expForceDef_t *d, const vec3_t from, const gentity_t *not, int max, int *out )
{
	const float	radius = d->cone > 0 ? Range( d ) : d->radius;
	int		list[MAX_GENTITIES], num, i, k, count = 0;
	float	dist[MAX_VICTIMS];
	vec3_t	mins, maxs, at;

	max = Q_min( max, MAX_VICTIMS );
	for ( i = 0; i < 3; i++ )
	{
		mins[i] = from[i] - radius;
		maxs[i] = from[i] + radius;
	}
	num = trap->EntitiesInBox( mins, maxs, list, MAX_GENTITIES );
	for ( i = 0; i < num; i++ )
	{
		gentity_t	*other = &g_entities[list[i]];
		float		far;
		trace_t		tr;

		if ( other == not || !other->client || !( Helps( d ) ? MayHelp( self, other ) : MayHurt( self, other, d ) ) )
		{
			continue;
		}
		Chest( other, at );
		far = DistanceSquared( at, from );
		if ( far > radius * radius || max <= 0 || ( count == max && far >= dist[count - 1] ) )
		{
			continue;
		}
		if ( d->cone > 0 )
		{
			if ( other == self || !Reaches( self, other, d, d->cone * 0.5f, NULL ) )
			{
				continue;
			}
		}
		else
		{
			JP_Trace( &tr, from, NULL, NULL, at, ENTITYNUM_NONE, MASK_SOLID, qfalse, 0, 0 );
			if ( tr.fraction < 1.0f && tr.entityNum != other->s.number )
			{
				continue;
			}
		}
		count = Q_min( count + 1, max );
		for ( k = count - 1; k > 0 && dist[k - 1] > far; k-- )
		{
			dist[k] = dist[k - 1];
			out[k] = out[k - 1];
		}
		dist[k] = far;
		out[k] = list[i];
	}
	return count;
}

/* one of the powers of that list, of the same caster, does something to him over time */
static qboolean RunsOn( const expCast_t *c, const gentity_t *victim, const char *list )
{
	int k;

	for ( k = 0; k < EST_NUM; k++ )
	{
		const expStatus_t *s = EST_IS_OVER( k ) ? Has( victim, (expStatusKind_t)k ) : NULL;
		if ( s && s->caster == c->caster && s->casterGen == c->casterGen && BG_ExpForce_InList( list, BG_ExpForce_NetName( s->net ) ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/* a part of the health that a hit really took goes to the caster: what a shield kept off gives nothing */
static void Leech( expCast_t *c, gentity_t *self, const expForceDef_t *d, int lost )
{
	const int	max = self->client->ps.stats[STAT_MAX_HEALTH];
	int			whole;

	if ( lost <= 0 || self->health <= 0 || self->health >= max || Marked( self ) )
	{
		return;
	}
	c->leechRest += lost * d->leech * 0.01f * Q_max( g_expandedforcepowers_healingScale.value, 0.0f );
	whole = (int)( c->leechRest + 0.001f );
	c->leechRest = Q_max( c->leechRest - whole, 0.0f );
	self->health = Q_min( self->health + whole, max );
	self->client->ps.stats[STAT_HEALTH] = self->health;
}

/* away from the caster and off his feet. A boss is moved by half and stands */
static void Knock( gentity_t *self, gentity_t *victim, const expForceDef_t *d )
{
	playerState_t	*ps = &victim->client->ps;
	const float		part = Boss( victim ) ? 0.5f : 1.0f;
	vec3_t			dir;

	if ( ( !d->knockback && !d->knockup && !d->knockdown ) || Marked( victim ) || !BG_KnockDownable( ps ) || ps->saberLockFrame || ps->saberLockTime > level.time
		|| victim->client->sess.raceMode || victim->s.NPC_class == CLASS_VEHICLE || Rosh_BeingHealed( victim )
		|| ( victim->s.eType != ET_NPC && !g_expandedforcepowers_control.integer ) )
	{
		return;
	}
	if ( d->knockback || d->knockup )
	{
		VectorSubtract( ps->origin, self->client->ps.origin, dir );
		dir[2] = 0;
		if ( VectorNormalize( dir ) < 1.0f )
		{
			AngleVectors( self->client->ps.viewangles, dir, NULL, NULL );
			dir[2] = 0;
			VectorNormalize( dir );
		}
		ps->otherKiller = self->s.number;	// (who falls to his death by it is his)
		ps->otherKillerTime = level.time + ( JK2O_FIXKILLCREDIT ? 2000 : 5000 );
		ps->otherKillerDebounceTime = level.time + 100;
		victim->client->pushEffectTime = level.time + 600;
		ps->velocity[0] = dir[0] * d->knockback * part;
		ps->velocity[1] = dir[1] * d->knockback * part;
		ps->velocity[2] = Q_max( ps->velocity[2], d->knockup * part );
		ps->pm_time = 200;
		ps->pm_flags |= PMF_TIME_KNOCKBACK;
	}
	if ( d->knockdown && part == 1.0f )
	{
		G_Knockdown( victim );
	}
}

/* the end of a channel that throws who it held */
static void KnockLast( const expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	gentity_t *target = Entity( c->target, c->targetGen );

	if ( d->knockLast && target && target != self && target->health > 0 && MayHurt( self, target, d ) && Reaches( self, target, d, d->arc * 0.5f, NULL ) )
	{
		Take( target, EST_STUN );		// (held in the air he would not fly)
		Take( target, EST_ROOT );
		Knock( self, target, d );
	}
}

/* his saber goes out; he may light it again at once when nothing else holds him */
static void SaberOff( gentity_t *victim )
{
	playerState_t *ps = &victim->client->ps;

	if ( ps->weapon != WP_SABER || ps->saberHolstered >= 2 || ps->saberInFlight || !CanHold( victim ) )
	{
		return;
	}
	ps->saberHolstered = 2;
	if ( victim->client->saber[0].soundOff )
	{
		G_Sound( victim, CHAN_WEAPON, victim->client->saber[0].soundOff );
	}
}

static void Place( gentity_t *self, const vec3_t to )
{
	playerState_t *ps = &self->client->ps;

	trap->UnlinkEntity( (sharedEntity_t *)self );
	VectorCopy( to, ps->origin );
	VectorClear( ps->velocity );
	ps->fd.forceJumpZStart = ps->origin[2];		// (what he falls from here on counts, not from where he was)
	ps->eFlags ^= EF_TELEPORT_BIT;				// (nobody sees him glide there)
	G_ResetTrail( self );
	VectorCopy( ps->origin, self->r.currentOrigin );
	trap->LinkEntity( (sharedEntity_t *)self );
}

/* beside who he goes for, on the side he comes from. Without room there he stays where he is */
static void Stride( gentity_t *self, const gentity_t *target )
{
	const playerState_t	*ps = &self->client->ps;
	vec3_t				dir, to;
	trace_t				tr;

	if ( self->client->sess.raceMode || ps->m_iVehicleNum || ps->saberLockFrame || Has( self, EST_ROOT ) )
	{
		return;
	}
	VectorSubtract( ps->origin, target->client->ps.origin, dir );
	dir[2] = 0;
	if ( VectorNormalize( dir ) < STRIDE_GAP )
	{
		return;
	}
	VectorMA( target->client->ps.origin, STRIDE_GAP, dir, to );
	to[2] += 2;
	JP_Trace( &tr, target->client->ps.origin, self->r.mins, self->r.maxs, to, target->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( tr.startsolid || tr.allsolid || tr.fraction < 1.0f )
	{
		return;
	}
	Place( self, to );
}

/* an ally comes flying: the throw that lands before the caster's feet */
static void Pull( gentity_t *self, gentity_t *other, const expForceDef_t *d )
{
	playerState_t	*ps = &other->client->ps;
	vec3_t			dir;
	float			dist, t;

	if ( other == self || Marked( other ) || !BG_KnockDownable( ps ) || ps->saberLockFrame || ps->saberLockTime > level.time
		|| other->client->sess.raceMode || other->s.NPC_class == CLASS_VEHICLE || Rosh_BeingHealed( other ) )
	{
		return;
	}
	VectorSubtract( self->client->ps.origin, ps->origin, dir );
	t = dir[2];
	dir[2] = 0;
	dist = VectorNormalize( dir ) - STRIDE_GAP;
	if ( dist <= 0 )
	{
		return;
	}
	VectorScale( dir, d->speed, ps->velocity );
	dist /= d->speed;
	ps->velocity[2] = Q_min( t / dist + 0.5f * ps->gravity * dist, 600.0f );
	ps->fd.forceJumpZStart = Q_max( ps->origin[2], self->client->ps.origin[2] );
	ps->pm_time = Q_min( (int)( dist * 1000 ), 1500 );
	ps->pm_flags |= PMF_TIME_KNOCKBACK;
	ps->groundEntityNum = ENTITYNUM_NONE;
}

/* takes away so many kinds of what others left on him */
static void Cleanse( gentity_t *other, int kinds )
{
	static const expStatusKind_t	order[] = { EST_STUN, EST_ROOT, EST_OVER, EST_SLOW };
	int								i, k;

	for ( i = 0; i < 4 && kinds > 0; i++ )
	{
		qboolean had = qfalse;

		for ( k = 0; k < EST_NUM; k++ )
		{
			const expStatus_t *s = k == (int)order[i] || ( order[i] == EST_OVER && EST_IS_OVER( k ) ) ? Has( other, (expStatusKind_t)k ) : NULL;
			if ( s && !( EST_IS_OVER( k ) && !BG_ExpForce_Net( s->net )->damageOver ) )
			{
				Take( other, (expStatusKind_t)k );
				had = qtrue;
			}
		}
		kinds -= had ? 1 : 0;
	}
}

/* he is somewhere else, where he looks to and as far as there is room */
static void Blink( gentity_t *self, const expForceDef_t *d )
{
	playerState_t	*ps = &self->client->ps;
	vec3_t			from, to, forward;
	trace_t			tr;

	AngleVectors( ps->viewangles, forward, NULL, NULL );
	VectorCopy( ps->origin, from );
	VectorCopy( from, to );
	to[2] += 18;		// over a step
	JP_Trace( &tr, from, self->r.mins, self->r.maxs, to, self->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( tr.startsolid )
	{
		return;
	}
	VectorCopy( tr.endpos, from );
	VectorMA( from, d->blink, forward, to );
	JP_Trace( &tr, from, self->r.mins, self->r.maxs, to, self->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( tr.startsolid || tr.allsolid )
	{
		return;
	}
	Place( self, tr.endpos );
}

/* all that the power does to one of them. qfalse: nothing got through */
static qboolean Strike( expCast_t *c, gentity_t *self, const expForceDef_t *d, gentity_t *other, int damage, int heal, int spent, qboolean *heard )
{
	expEnt_t	*e = &ents[other->s.number];
	const int	gen = e->gen, own = ents[self->s.number].gen, before = other->health;
	qboolean	got;

	if ( Helps( d ) )
	{
		if ( !MayHelp( self, other ) )
		{
			return qfalse;
		}
		Heal( self, other, heal );
		Give( c, other, EST_OVER, d->overMs, 0 );
		if ( d->shield && level.time >= e->shieldLock )
		{
			Give( c, other, EST_SHIELD, d->shieldMs, BG_ExpForce_Scale( d->shield, g_expandedforcepowers_healingScale.value ) );
			e->shieldLock = level.time + d->shieldLockMs;
		}
		Give( c, other, EST_REPEL, d->repelMs, 0 );
		Give( c, other, EST_RESIST, d->resistMs, d->resist );
		Give( c, other, EST_EMPOWER, d->empowerMs, d->empower );
		Give( c, other, EST_SPEED, d->speedMs, d->speedScale );
		Give( c, other, EST_CLOAK, d->cloakMs, 0 );
		Give( c, other, EST_REFLECT, d->reflectMs, d->reflect );
		Give( c, other, EST_MEND, d->mendMs, d->mend );
		if ( d->cleanse )
		{
			Cleanse( other, d->cleanse );
		}
		if ( d->pull )
		{
			Pull( self, other, d );
		}
		return qtrue;
	}
	if ( d->comboScale && RunsOn( c, other, d->combo ) )
	{
		damage = damage * d->comboScale / 100;
	}
	{
		const expStatus_t	*ward = Has( other, EST_RESIST );
		const expForceDef_t	*w = ward && ward->value >= 100 && !Marked( other ) ? BG_ExpForce_Net( ward->net ) : NULL;
		if ( w && w->resistWhat != ( d->saber >= EFR_STRIKE ? ERW_FORCE : ERW_WEAPON ) )
		{	// nothing of it gets through, also not what does no damage
			Pulse( other, self, ward->net );
			*heard = qtrue;
			return qfalse;
		}
	}
	got = d->saber >= EFR_STRIKE ? Blow( c, self, other, d, damage, heard ) : Hurt( c, self, other, d, c->net, damage, spent, heard );
	if ( d->leech && got && Entity( self->s.number, own ) )
	{
		Leech( c, self, d, before - ( Entity( other->s.number, gen ) ? Q_max( other->health, 0 ) : 0 ) );
	}
	if ( !got )
	{
		return qfalse;
	}
	if ( Entity( other->s.number, gen ) && other->health > 0 )
	{
		Interrupt( other, d->interruptMs );
		if ( !d->knockLast )
		{
			Knock( self, other, d );
		}
		if ( d->saberOff )
		{
			SaberOff( other );
		}
		Restrain( c, other, d );
		Give( c, other, EST_SLOW, d->slowMs, d->slow );
		Give( c, other, EST_OVER, d->overMs, 0 );
	}
	return qtrue;
}

static void Affect( expCast_t *c, gentity_t *self, const expForceDef_t *d, gentity_t *victim, int damage, int heal, int spent );

static void ActiveFrame( expCast_t *c )
{
	gentity_t *target = Entity( c->target, c->targetGen );

	if ( c->area )
	{	// it goes on when he is dead, but not when he is gone
		const expForceDef_t	*d = BG_ExpForce_Net( c->net );
		gentity_t			*self = Entity( c->caster, c->casterGen );
		int					ticks = self ? BG_ExpForce_RunClock( &c->clock, level.time ) : 0;

		for ( ; ticks > 0 && c->state == ECS_ACTIVE; ticks-- )
		{
			Affect( c, self, d, NULL, d->damage, d->heal, 0 );
		}
		if ( c->state == ECS_ACTIVE && ( !self || level.time >= c->stateEnd ) )
		{
			Finish( c, EFS_GONE );
		}
		return;
	}

	if ( level.time >= c->stateEnd || !target || Lasts( c, target ) <= 0 )
	{
		Finish( c, EFS_GONE );
		return;
	}
	Chest( target, c->pos );		// (Viewers asks for it)
	if ( c->carrier )
	{
		g_entities[c->carrier].s.torsoAnim = Kinds( c );
	}
}

/* Force that comes back, once for each release or tick, however many it hit */
static void Gain( gentity_t *self, const expForceDef_t *d )
{
	playerState_t *ps = &self->client->ps;

	if ( d->gain && self->health > 0 && !Marked( self ) && ps->fd.forcePower < ps->fd.forcePowerMax )
	{
		ps->fd.forcePower = Q_min( ps->fd.forcePowerMax, ps->fd.forcePower + BG_ExpForce_Scale( d->gain, g_expandedforcepowers_costScale.value ) );
	}
}

/* he was hit: some health back, and on it goes to the nearest other ally */
static void Mend( gentity_t *ent, expStatus_t *s, const expForceDef_t *d )
{
	const expStatus_t	was = *s;
	gentity_t			*caster = &g_entities[s->caster], *next = NULL;
	const expCast_t		*c = CastOn( ent, s->serial );
	float				best = d->mendJump * d->mendJump;
	int					i;

	Heal( caster, ent, s->value );
	Pulse( ent, NULL, s->net );
	s->clock.next = level.time + d->mendWaitMs;
	if ( --s->left <= 0 )
	{
		Take( ent, EST_MEND );
		return;
	}
	if ( d->mendJump <= 0 )
	{
		return;
	}
	for ( i = 0; i < level.num_entities; i++ )
	{
		gentity_t	*other = &g_entities[i];
		float		dist;

		if ( other == ent || !other->inuse || !other->client || other->health <= 0 || !MayHelp( caster, other ) || Marked( other ) || Has( other, EST_MEND ) )
		{
			continue;
		}
		dist = DistanceSquared( ent->client->ps.origin, other->client->ps.origin );
		if ( dist < best && trap->InPVS( ent->client->ps.origin, other->client->ps.origin ) )
		{
			best = dist;
			next = other;
		}
	}
	if ( !next )
	{
		return;
	}
	ents[next->s.number].status[EST_MEND] = was;
	ents[next->s.number].status[EST_MEND].left = was.left - 1;
	ents[next->s.number].status[EST_MEND].clock.next = level.time + d->mendWaitMs;
	ents[next->s.number].status[EST_MEND].health = next->health;
	if ( c )
	{
		Echo( c, next, qfalse );
	}
	Take( ent, EST_MEND );
}

static void StatusFrame( gentity_t *ent )
{
	expEnt_t	*e = &ents[ent->s.number];
	qboolean	any = qfalse;
	int			k;

	for ( k = 0; k < EST_NUM; k++ )
	{
		if ( e->status[k].net && !Entity( e->status[k].caster, e->status[k].casterGen ) )
		{
			Take( ent, (expStatusKind_t)k );
		}
		any |= e->status[k].net ? qtrue : qfalse;
	}
	if ( !any )
	{
		return;
	}
	if ( ent->health <= 0 || ( ent->client->ps.eFlags & EF_DEAD ) || Watches( ent ) || level.intermissiontime || level.pause.state != PAUSE_NONE )
	{
		TakeAll( ent );
		return;
	}
	if ( Marked( ent ) )
	{	// he may have changed to those rules just now
		for ( k = 0; k < EST_NUM; k++ )
		{
			if ( !EST_IS_OVER( k ) )
			{
				Take( ent, (expStatusKind_t)k );
			}
		}
	}
	for ( k = 0; k < EST_NUM; k++ )
	{	// (first: the last tick comes at the end)
		const expStatus_t	s = e->status[k];
		const expForceDef_t	*d = EST_IS_OVER( k ) ? BG_ExpForce_Net( s.net ) : NULL;
		gentity_t			*caster = &g_entities[s.caster];
		const int			gen = e->gen;
		qboolean			hit;
		int					ticks = d ? BG_ExpForce_RunClock( &e->status[k].clock, level.time ) : 0;

		if ( !d )
		{
			continue;
		}
		if ( Helps( d ) ? !MayHelp( caster, ent ) : !MayHurt( caster, ent, d ) )
		{
			Take( ent, (expStatusKind_t)k );
			ticks = 0;
		}
		for ( ; ticks > 0; ticks-- )
		{
			if ( d->healOver )
			{
				Heal( caster, ent, d->healOver );
				Gain( caster, d );
				continue;
			}
			hit = Hurt( NULL, caster, ent, d, s.net, d->damageEnd && ticks == 1 && !e->status[k].clock.left ? d->damageEnd : d->damageOver, 0, NULL );
			if ( hit && Entity( s.caster, s.casterGen ) )
			{
				Gain( caster, d );
			}
			if ( !Entity( ent - g_entities, gen ) || ent->health <= 0 )
			{
				if ( Entity( ent - g_entities, gen ) )
				{
					TakeAll( ent );
				}
				return;
			}
		}
	}
	for ( k = 0; k < EST_NUM; k++ )
	{
		expStatus_t			*s = &e->status[k];
		const expForceDef_t	*d = BG_ExpForce_Net( s->net );

		if ( d && ( level.time >= s->end || ( k == EST_SHIELD && s->value <= 0 )
			|| ( ( k == EST_STUN || k == EST_ROOT ) && d->statusBreakMs && ent->health < s->health && level.time - s->start >= d->statusBreakMs ) ) )
		{
			Take( ent, (expStatusKind_t)k );
			continue;
		}
		if ( d && k == EST_CLOAK && ( !ent->client->ps.powerups[PW_CLOAKED] || ( ent->client->pers.cmd.buttons & ( BUTTON_ATTACK | BUTTON_ALT_ATTACK ) ) ) )
		{	// (something else has shown him, or he strikes)
			Take( ent, EST_CLOAK );
			continue;
		}
		if ( d && k == EST_MEND && ent->health < s->health && level.time >= s->clock.next )
		{
			Mend( ent, s, d );
		}
		s->health = ent->health;
	}
	if ( e->status[EST_STUN].net )
	{
		playerState_t *ps = &ent->client->ps;
		if ( ps->forceHandExtend == HANDEXTEND_NONE || ( ps->forceHandExtend == HANDEXTEND_TAUNT && ps->forceDodgeAnim == e->stunAnim ) )
		{	// (a knockdown or a choke goes first)
			ps->forceHandExtend = HANDEXTEND_TAUNT;
			ps->forceDodgeAnim = e->stunAnim;
			ps->forceHandExtendTime = level.time + 1000;
		}
	}
}

/* the effect on its target, and on who is near it */
static void Affect( expCast_t *c, gentity_t *self, const expForceDef_t *d, gentity_t *victim, int damage, int heal, int spent )
{
	const qboolean	show = onEach[c->net] && ( c->state != ECS_CHANNEL || d->target == EFT_GROUND ) ? qtrue : qfalse;		// (a channel would show the same with each tick)
	const int		own = self->s.number, gen = ents[own].gen;
	qboolean		heard, hit = victim && Strike( c, self, d, victim, damage, heal, spent, &heard ) ? qtrue : qfalse;
	int				list[MAX_VICTIMS], num, i, shown = 0;
	vec3_t			middle;

	c->blocked = victim && !hit ? qtrue : qfalse;
	if ( d->cone > 0 )
	{
		vec3_t eye;
		Eye( self, eye );
		num = Gather( self, d, eye, NULL, d->maxTargets, list );
	}
	else
	{
		VectorCopy( c->pos, middle );
		if ( d->target == EFT_GROUND )
		{	// (the point lies on the floor)
			middle[2] += 24;
		}
		num = d->radius > 0 ? Gather( self, d, middle, victim, d->maxTargets - ( victim ? 1 : 0 ), list ) : 0;
	}
	for ( i = 0; i < num; i++ )
	{
		gentity_t *other = &g_entities[list[i]];
		qboolean	got;
		heard = qfalse;
		if ( !other->inuse || !other->client )
		{
			continue;
		}
		got = Strike( c, self, d, other, damage, heal, spent, &heard );
		hit |= got;
		if ( show && ( d->target != EFT_GROUND || ++shown <= GROUND_ECHOES ) && ( got || ( heard && other->inuse && other->client ) ) )
		{	// (a bolt that his saber takes is seen too)
			Echo( c, other, !got );
		}
	}
	if ( hit && Entity( own, gen ) )
	{
		Gain( self, d );
	}
}

/*
	from the key to the effect
*/
static int CooldownOf( const expForceDef_t *d )
{
	return BG_ExpForce_Scale( d->cooldownMs, g_expandedforcepowers_cooldownScale.value );
}

const char *ExpForce_Refuse( gentity_t *ent, int net )
{
	const expForceDef_t	*d = on ? BG_ExpForce_Net( net ) : NULL;
	const char			*why;

	if ( !d || !ent->client )
	{
		return "is not on this server";
	}
	why = Permission( ent, net, d );
	if ( !why )
	{
		why = Forbidden( ent, d );
	}
	if ( !why && d->selfBelow && ent->health * 100 > ent->client->ps.stats[STAT_MAX_HEALTH] * d->selfBelow )
	{
		why = "is only for when you are hurt";
	}
	if ( !why && d->afterBlockMs && ( !ents[ent->s.number].parried || level.time - ents[ent->s.number].parried > d->afterBlockMs ) )
	{
		why = "is ready only after a block";
	}
	if ( !why && ( d->blink || d->stride || d->leap || d->cloakMs ) && ( ent->client->ps.powerups[PW_REDFLAG] || ent->client->ps.powerups[PW_BLUEFLAG] || ent->client->ps.powerups[PW_NEUTRALFLAG]
		|| ent->client->ps.m_iVehicleNum ) )
	{
		why = "cannot be used now";
	}
	if ( !why && d->saber && ExpForce_SabersAway( ent ) )
	{
		why = "needs a lit saber in your hand";
	}
	if ( !why && Has( ent, EST_STUN ) )
	{
		why = "cannot be used now";
	}
	if ( !why && BG_ExpForce_CooldownLeft( &ents[ent->s.number].cooldowns, net, level.time ) )
	{
		why = "is not ready yet";
	}
	if ( !why && ent->client->ps.fd.forcePower < BG_ExpForce_StartCost( d, g_expandedforcepowers_costScale.value ) )
	{
		why = "needs more Force";
	}
	return why;
}

static qboolean Busy( const gentity_t *ent )
{
	const playerState_t *ps = &ent->client->ps;

	return ( ps->forceHandExtend != HANDEXTEND_NONE || ps->weaponTime > 0 || ps->userInt3 || BG_InKnockDown( ps->legsAnim )
		|| ( ps->fd.forcePowersActive & ( ( 1 << FP_GRIP ) | ( 1 << FP_LIGHTNING ) | ( 1 << FP_DRAIN ) ) ) || ps->activeForcePass ) ? qtrue : qfalse;
}

/* ms until he can begin the next one: his last cast, a swing and a parry have his hands. While a cast is not over yet: for ever */
static int HandsLeft( const gentity_t *ent )
{
	const expEnt_t	*e = &ents[ent->s.number];
	const expCast_t	*c = Posed( ent );
	const int		gone = level.time - e->begun;
	int				left = e->begun && gone >= 0 && gone < BETWEEN_CASTS ? BETWEEN_CASTS - gone : 0;

	left = Q_max( left, ent->client->ps.weaponTime );
	if ( c )
	{
		const int pose = c->state == ECS_CAST || c->state == ECS_CHANNEL || c->state == ECS_STRIKE ? 0x7fffffff : c->poseEnd > level.time ? c->poseEnd - level.time : 1;
		left = pose > left ? pose : left;
	}
	return left;
}

/* While his hands are ours the blade itself hurts nobody who touches it: the blows are counted by the file. (Longer than the pose, because
   after a leap the game goes on with a short move of its own) */
static void RestBlade( gentity_t *ent )
{
	playerState_t *ps = &ent->client->ps;

	ps->saberIdleWound = Q_max( ps->saberIdleWound, level.time + 300 );
	ps->saberAttackWound = Q_max( ps->saberAttackWound, level.time + 100 );
}

/* a projectile leaves the left hand, about there */
static void Hand( const gentity_t *ent, vec3_t at )
{
	vec3_t	eye, forward, right, want;
	trace_t	tr;

	Eye( ent, eye );
	AngleVectors( ent->client->ps.viewangles, forward, right, NULL );
	VectorMA( eye, 24.0f, forward, want );
	VectorMA( want, -8.0f, right, want );
	want[2] -= 12.0f;
	JP_Trace( &tr, eye, NULL, NULL, want, ent->s.number, MASK_SOLID, qfalse, 0, 0 );
	VectorCopy( tr.endpos, at );
}

static void Launch( expCast_t *c, const expForceDef_t *d, float speed )
{
	c->state = ECS_TRAVEL;
	c->stateStart = level.time;
	VectorCopy( c->origin, c->pos );
	c->stateEnd = level.time + ( speed <= 0 ? d->flightMs : (int)( Distance( c->origin, c->end ) * 1000.0f / speed + 0.5f ) );
	if ( c->stateEnd <= level.time )
	{
		c->stateEnd = level.time + 1;
	}
	ShowState( c, EFS_TRAVEL, c->stateEnd - c->stateStart );
}

static void ChannelFrame( expCast_t *c, gentity_t *self, const expForceDef_t *d );

/* ms from the end of the cast to the strike of its animation */
static int StrikeWait( const expCast_t *c, const gentity_t *self, const expForceDef_t *d )
{
	const gentity_t	*target = d->releaseSpeed > 0 ? Entity( c->target, c->targetGen ) : NULL;
	int				wait = d->releaseMs;

	if ( target )
	{
		vec3_t from, to;
		Chest( self, from );
		Chest( target, to );
		wait += (int)( Distance( from, to ) * 1000.0f / d->releaseSpeed + 0.5f );
	}
	return wait;
}

/* The blows that are due. One that finds him out of reach misses, the next one may still hit */
static void StrikeFrame( expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	while ( c->state == ECS_STRIKE && level.time - c->stateStart >= d->hitAt[c->hit] )
	{
		const int	n = c->hit;
		gentity_t	*target = Entity( c->target, c->targetGen );
		qboolean	met = target && target->health > 0 && ReachesBy( self, target, d, d->arc * 0.5f, STRIKE_MORE, NULL ) ? qtrue : qfalse;

		if ( met )
		{
			Chest( target, c->pos );
			Affect( c, self, d, target, d->hitDamage[n], 0, 0 );
			if ( c->state != ECS_STRIKE )
			{	// (what the damage set off has ended it)
				return;
			}
		}
		if ( ++c->hit < d->hitCount )
		{
			if ( met && Entity( c->target, c->targetGen ) )
			{
				Echo( c, target, c->blocked );
			}
			continue;
		}
		Recover( c, d, 0 );
		if ( met )
		{
			Land( c, Entity( c->target, c->targetGen ) ? Lasts( c, target ) : 0 );
			OthersSeeHit( c );
		}
		else
		{
			Finish( c, EFS_GONE );
		}
	}
}

static qboolean MayFly( const gentity_t *self )
{
	const playerState_t *ps = &self->client->ps;

	return ( self->client->sess.raceMode || ps->m_iVehicleNum || ps->saberLockFrame || Has( self, EST_ROOT ) ) ? qfalse : qtrue;
}

/* His feet leave the ground, and after "ms" they are "up" higher than now, in between "height" higher (0: as LEAP_PULL has it). A throw that the game's own gravity ends, so his client foresees it.
   qfalse: he stays where he is */
static qboolean TakeOff( gentity_t *self, int ms, float up, int height )
{
	expEnt_t		*e = &ents[self->s.number];
	playerState_t	*ps = &self->client->ps;
	const float		t = ms * 0.001f;

	if ( !MayFly( self ) )
	{
		return qfalse;
	}
	if ( e->flies > level.time && e->pull > 0 )
	{	// (still in the last one)
		ps->gravity /= e->pull;
	}
	e->pull = height && ps->gravity > 0 ? 8.0f * height / ( t * t * ps->gravity ) : LEAP_PULL;
	ps->gravity *= e->pull;						// (from the next command on ExpForce_Gravity does it)
	e->flies = level.time + ms;
	ps->velocity[2] = Com_Clamp( 0.0f, LEAP_RISE, up / t + 0.5f * ps->gravity * t );
	ps->fd.forceJumpZStart = ps->origin[2];		// (he may come down lower than he began, and is not hurt)
	ps->groundEntityNum = ENTITYNUM_NONE;
	return qtrue;
}

/* On the way to who will be struck: over the whole flight at one speed, so that he is beside him when the blow falls. It only changes when the other one moves */
static void LeapFrame( const expCast_t *c, gentity_t *self, const gentity_t *target )
{
	playerState_t	*ps = &self->client->ps;
	const int		left = c->stateEnd - level.time;
	vec3_t			way;
	float			dist;

	if ( !MayFly( self ) )
	{
		return;
	}
	VectorSubtract( target->client->ps.origin, ps->origin, way );
	way[2] = 0;
	dist = VectorNormalize( way ) - STRIDE_GAP;
	if ( dist <= 0 || left <= 0 )
	{
		ps->velocity[0] = ps->velocity[1] = 0;
		return;
	}
	dist = Q_min( dist * 1000.0f / Q_max( left, level.time - level.previousTime ), LEAP_MAX );
	ps->velocity[0] = way[0] * dist;
	ps->velocity[1] = way[1] * dist;
}

/* A step to who will be struck, over the whole cast. Who runs there faster is not held back */
static void StepFrame( const expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	const gentity_t	*target = Entity( c->target, c->targetGen );
	const float		speed = d->step * 1000.0f / d->castMs;
	playerState_t	*ps = &self->client->ps;
	vec3_t			way;
	float			now;

	if ( !target || !MayFly( self ) )
	{
		return;
	}
	VectorSubtract( target->client->ps.origin, ps->origin, way );
	way[2] = 0;
	if ( VectorNormalize( way ) <= STRIDE_GAP )
	{
		return;
	}
	now = DotProduct( ps->velocity, way );
	if ( now < speed )
	{
		ps->velocity[0] += way[0] * ( speed - now );
		ps->velocity[1] += way[1] * ( speed - now );
	}
}

/* the strike: it leaves the hand, or it hits */
static void LetFly( expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	gentity_t *target = Entity( c->target, c->targetGen );

	if ( d->saber == EFR_STRIKE && target && !ReachesBy( self, target, d, d->arc * 0.5f, STRIKE_MORE, NULL ) )
	{	// a miss. It is paid for
		Finish( c, EFS_GONE );
		return;
	}

	if ( d->saber == EFR_THROW )
	{	// along the line of his eyes, or to the chest of who is in it, up to a wall
		vec3_t	dir;
		trace_t	tr;
		Chest( self, c->origin );
		if ( target )
		{
			Chest( target, c->end );
			VectorSubtract( c->end, c->origin, dir );
			VectorNormalize( dir );
		}
		else
		{
			AngleVectors( self->client->ps.viewangles, dir, NULL, NULL );
		}
		c->target = ENTITYNUM_NONE;
		VectorMA( c->origin, Range( d ), dir, c->end );
		JP_Trace( &tr, c->origin, NULL, NULL, c->end, self->s.number, MASK_SOLID, qfalse, 0, 0 );
		VectorMA( tr.endpos, tr.fraction < 1.0f ? -Q_min( 8.0f, tr.fraction * Range( d ) ) : 0, dir, c->end );
		Launch( c, d, 0 );
		return;
	}
	if ( d->kind == EFK_PROJECTILE )
	{
		Hand( self, c->origin );
		if ( target )
		{
			Chest( target, c->end );
			if ( !d->homing )
			{	// to where he is now, and on
				vec3_t dir;
				VectorSubtract( c->end, c->origin, dir );
				VectorNormalize( dir );
				VectorMA( c->origin, Range( d ), dir, c->end );
				c->target = ENTITYNUM_NONE;
			}
		}
		else
		{
			vec3_t	eye, forward;
			trace_t	tr;
			Eye( self, eye );
			AngleVectors( self->client->ps.viewangles, forward, NULL, NULL );
			VectorMA( eye, Range( d ), forward, c->end );
			JP_Trace( &tr, eye, NULL, NULL, c->end, self->s.number, MASK_SHOT, qfalse, 0, 0 );
			if ( tr.fraction < 1.0f )
			{	// on the crosshair's point, and through it: the hand is not where the eye is
				VectorSubtract( tr.endpos, c->origin, forward );
				VectorNormalize( forward );
				VectorMA( c->origin, Range( d ), forward, c->end );
			}
		}
		Launch( c, d, d->speed );
		return;
	}
	if ( target )
	{
		Chest( target, c->pos );
		if ( d->stride )
		{	// (first: it hits from there, and what it does may kill him)
			Stride( self, target );
			Give( c, self, EST_SPEED, d->speedMs, d->speedScale );
		}
	}
	else if ( d->cone > 0 )
	{
		Chest( self, c->pos );
	}
	else if ( d->target == EFT_GROUND )
	{
		VectorCopy( c->end, c->pos );
		if ( d->areaMs )
		{
			c->area = qtrue;
			Land( c, d->areaMs );
			BG_ExpForce_StartClock( &c->clock, d, level.time );
			OthersSeeHit( c );
			ActiveFrame( c );
			return;
		}
	}
	else if ( d->target == EFT_AIM )
	{
		vec3_t	eye, forward;
		trace_t	tr;
		Eye( self, eye );
		AngleVectors( self->client->ps.viewangles, forward, NULL, NULL );
		VectorMA( eye, Range( d ), forward, c->end );
		JP_Trace( &tr, eye, NULL, NULL, c->end, self->s.number, MASK_SHOT, qfalse, 0, 0 );
		VectorCopy( tr.endpos, c->pos );
	}
	Affect( c, self, d, target, d->damage, d->heal, BG_ExpForce_Scale( d->costStart, g_expandedforcepowers_costScale.value ) );
	Land( c, target ? Lasts( c, target ) : 0 );
	OthersSeeHit( c );
	if ( d->blink && self->health > 0 )
	{
		Blink( self, d );
	}
}

/* The end of the wind-up. What it costs is taken here: an interrupted one costs nothing */
static void Release( expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	if ( !Helps( d ) && Has( self, EST_CLOAK ) )
	{
		Take( self, EST_CLOAK );
	}
	expEnt_t	*e = &ents[self->s.number];
	gentity_t	*target = Entity( c->target, c->targetGen );
	const int	cost = BG_ExpForce_Scale( d->costStart, g_expandedforcepowers_costScale.value );
	int			wait, global = g_expandedforcepowers_globalCooldown.integer;

	if ( c->target != ENTITYNUM_NONE && c->target != c->caster && ( !target
		|| !( Helps( d ) ? MayHelp( self, target ) : MayHurt( self, target, d ) )
		|| ( d->saber != EFR_STRIKE && !Reaches( self, target, d, d->arc * 0.5f, NULL ) ) ) )
	{	// (a strike misses then: its swing goes on)
		target = NULL;
		c->target = ENTITYNUM_NONE;
	}
	if ( ( !target && ( d->target == EFT_ENEMY || d->target == EFT_ALLY ) ) || ( d->shield && target && !ExpForce_ShieldReady( target ) )
		|| self->client->ps.fd.forcePower < BG_ExpForce_StartCost( d, g_expandedforcepowers_costScale.value ) )
	{
		Drop( c );
		return;
	}
	self->client->ps.fd.forcePower -= cost;
	BG_ExpForce_SetCooldown( &e->cooldowns, c->net, level.time, CooldownOf( d ) );
	BG_ExpForce_Resets( &e->cooldowns, c->net, level.time );
	if ( global < d->globalMs )
	{
		global = d->globalMs;
	}
	BG_ExpForce_SetGlobal( &e->cooldowns, level.time, BG_ExpForce_Scale( global, g_expandedforcepowers_cooldownScale.value ) );
	if ( d->afterBlockMs )
	{
		e->parried = 0;
	}
	c->stateStart = level.time;
	if ( d->hitCount > 1 )
	{
		c->state = ECS_STRIKE;
		ShowState( c, EFS_CHANNEL, d->hitAt[d->hitCount - 1] );
		StrikeFrame( c, self, d );
		return;
	}
	if ( d->kind == EFK_CHANNEL )
	{
		c->state = ECS_CHANNEL;
		c->stateEnd = level.time + d->channelMs;
		BG_ExpForce_StartClock( &c->clock, d, level.time );
		if ( beams[c->net] )
		{
			ShowBeam( self, c );
		}
		if ( d->target == EFT_GROUND )
		{
			VectorCopy( c->end, c->pos );
		}
		ShowState( c, EFS_CHANNEL, d->channelMs );
		ChannelFrame( c, self, d );
		return;
	}
	wait = StrikeWait( c, self, d );
	Recover( c, d, wait );
	if ( wait > 0 )
	{
		c->state = ECS_RELEASE;
		c->stateEnd = level.time + wait;
		if ( target )
		{
			Chest( target, c->end );
			if ( d->leap && TakeOff( self, wait, Com_Clamp( -LEAP_UP, LEAP_UP, target->client->ps.origin[2] - self->client->ps.origin[2] ), d->airHeight ) )
			{
				LeapFrame( c, self, target );
			}
		}
		ShowState( c, EFS_RELEASE, wait );
		return;
	}
	LetFly( c, self, d );
}

/* in one frame: he was moved elsewhere */
static qboolean Jumped( const vec3_t from, const vec3_t to )
{
	return DistanceSquared( from, to ) > 512.0f * 512.0f ? qtrue : qfalse;
}

/* paid for, it waits for the strike. The rules of the moment count: nobody is hit who may not be any more, and a dead one casts nothing.
   After a block his hands are free, so ExpForce_Tick does not look at him */
static void ReleaseFrame( expCast_t *c )
{
	const expForceDef_t	*d = BG_ExpForce_Net( c->net );
	gentity_t			*self = Entity( c->caster, c->casterGen ), *target = Entity( c->target, c->targetGen );
	vec3_t				at;

	if ( !self || self->health <= 0 || ExpForce_Held( self ) || BG_InKnockDown( self->client->ps.legsAnim )
		|| self->client->ps.forceHandExtend == HANDEXTEND_KNOCKDOWN || self->client->ps.forceHandExtend == HANDEXTEND_CHOKE
		|| ( target ? target->health <= 0 || ( target != self && !( Helps( d ) ? MayHelp( self, target ) : MayHurt( self, target, d ) ) )
		: d->target != EFT_AIM && d->target != EFT_GROUND ) )
	{
		Drop( c );
		return;
	}
	if ( target )
	{	// (who walks out of reach is still hit)
		Chest( target, at );
		if ( Jumped( at, c->end ) )
		{
			Drop( c );
			return;
		}
		VectorCopy( at, c->end );
		if ( d->leap )
		{
			LeapFrame( c, self, target );
		}
	}
	if ( d->target != EFT_GROUND )
	{
		Chest( self, c->pos );
	}
	if ( level.time >= c->stateEnd )
	{
		LetFly( c, self, d );
	}
}

static void Refused( gentity_t *ent, int net, const char *why )
{
	expEnt_t *e = &ents[ent->s.number];

	if ( UserOf( ent ) != EFU_PLAYER || ( e->told && level.time - e->told >= 0 && level.time - e->told < 500 ) )
	{
		return;
	}
	e->told = level.time;
	trap->SendServerCommand( ent->s.number, va( "print \"%s %s\n\"", BG_ExpForce_Net( net ) ? BG_ExpForce_Net( net )->name : "That power", why ) );
}

/* the place that he means: at the feet of who is at his crosshair, or where he looks. qfalse: there is no ground */
static qboolean Point( gentity_t *self, const expForceDef_t *d, gentity_t *target, vec3_t out )
{
	vec3_t	eye, forward, at;
	trace_t	tr;

	if ( !target )
	{
		target = FindTarget( self, d );
	}
	if ( !target && BG_ExpForce_Helps( d ) && ( self->s.eType == ET_NPC || ( self->r.svFlags & SVF_BOT ) ) )
	{	// they look at their enemy, and what heals belongs under their own feet
		target = self;
	}
	if ( target )
	{
		VectorCopy( target->client->ps.origin, at );
	}
	else
	{
		Eye( self, eye );
		AngleVectors( self->client->ps.viewangles, forward, NULL, NULL );
		VectorMA( eye, Range( d ), forward, at );
		JP_Trace( &tr, eye, NULL, NULL, at, self->s.number, MASK_SOLID, qfalse, 0, 0 );
		VectorMA( tr.endpos, tr.fraction < 1.0f ? 8.0f : 0.0f, tr.plane.normal, at );
	}
	VectorCopy( at, out );
	out[2] -= 1024;
	JP_Trace( &tr, at, NULL, NULL, out, ENTITYNUM_NONE, MASK_SOLID, qfalse, 0, 0 );
	if ( tr.startsolid || tr.fraction == 1.0f )
	{
		return qfalse;
	}
	VectorCopy( tr.endpos, out );
	return qtrue;
}

const char *ExpForce_Cast( gentity_t *ent, int net, qboolean held, gentity_t *target )
{
	vec3_t				place;
	const expForceDef_t	*d;
	expCast_t			*c = FreeCast();
	const char			*why = ExpForce_Refuse( ent, net );
	int					i, flying = 0;

	if ( why )
	{
		return why;
	}
	d = BG_ExpForce_Net( net );
	if ( Busy( ent ) || HandsLeft( ent ) )
	{
		return "needs your hands";
	}
	for ( i = 0; i < MAX_CASTS; i++ )
	{
		if ( casts[i].caster == ent->s.number && casts[i].state == ECS_TRAVEL )
		{
			flying++;
		}
	}
	if ( !c || flying >= MAX_FLYING )
	{
		return "cannot be used now";
	}
	if ( d->target == EFT_SELF )
	{
		target = ent;
	}
	else if ( d->cone > 0 )
	{	// all in front of him, nobody is the first
		target = NULL;
	}
	else if ( !target )
	{
		target = FindTarget( ent, d );
	}
	else if ( !ExpForce_Reaches( ent, net, target ) || !Reaches( ent, target, d, d->arc * 0.5f, NULL ) )
	{
		target = NULL;
	}
	if ( d->target == EFT_GROUND )
	{	// fixed now, whoever walks away from it
		if ( !Point( ent, d, target, place ) )
		{
			return "needs a place on the ground";
		}
		target = NULL;
	}
	else if ( !target && d->target != EFT_AIM )
	{
		return "needs a target";
	}
	if ( d->shield && target && !ExpForce_ShieldReady( target ) )
	{
		return target == ent ? "cannot protect you again yet" : "cannot protect him again yet";
	}

	memset( c, 0, sizeof( *c ) );
	c->state = ECS_CAST;
	c->net = net;
	c->serial = ++serials;
	c->caster = ent->s.number;
	c->casterGen = ents[c->caster].gen;
	ents[c->caster].begun = level.time;
	c->target = target ? target->s.number : ENTITYNUM_NONE;
	c->targetGen = target ? ents[c->target].gen : 0;
	c->start = c->stateStart = level.time;
	c->stateEnd = level.time + d->castMs;
	c->posed = qtrue;
	c->held = held;
	c->frame = level.framenum;
	c->health = ent->health;
	Chest( ent, c->pos );
	if ( d->target == EFT_GROUND )
	{
		VectorCopy( place, c->end );
		VectorCopy( place, c->pos );
	}
	BG_ClearRocketLock( &ent->client->ps );
	SetPose( ent, c, d->anims[0] );
	NewCarrier( c, Seed() );
	Sound( c, ent, CHAN_BODY, startSound[net], qfalse );
	if ( d->castMs > 0 )
	{
		ShowState( c, EFS_CAST, d->castMs );
	}
	else
	{
		Release( c, ent, d );
	}
	return NULL;
}

/* the ticks that are due */
static void ChannelFrame( expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	const int	cost = BG_ExpForce_Scale( d->costTick, g_expandedforcepowers_costScale.value );
	gentity_t	*target = Entity( c->target, c->targetGen );
	int			ticks;

	if ( d->hold && c->held )
	{	// it ends with the key or with his Force
		c->stateEnd = level.time + d->channelMs;
		c->clock.left = BG_ExpForce_NumTicks( d );
	}
	ticks = BG_ExpForce_RunClock( &c->clock, level.time );
	if ( d->target == EFT_GROUND )
	{	// nobody has to stand there
		qboolean ends = level.time >= c->stateEnd ? qtrue : qfalse;
		for ( ; ticks > 0; ticks-- )
		{
			if ( self->client->ps.fd.forcePower < cost )
			{
				ends = qtrue;
				break;
			}
			self->client->ps.fd.forcePower -= cost;
			Affect( c, self, d, NULL, d->damageTick, d->healTick, cost );
			if ( c->state != ECS_CHANNEL )
			{
				return;
			}
		}
		if ( ends )
		{
			Recover( c, d, 0 );
			Finish( c, EFS_GONE );
		}
		return;
	}
	if ( !target || target->health <= 0 )
	{
		Recover( c, d, 0 );
		Finish( c, EFS_GONE );
		return;
	}
	for ( ; ticks > 0; ticks-- )
	{
		if ( self->client->ps.fd.forcePower < cost || ( target != self && !Reaches( self, target, d, d->arc * 0.5f, NULL ) )
			|| !( Helps( d ) ? MayHelp( self, target ) : MayHurt( self, target, d ) ) )
		{
			KnockLast( c, self, d );
			Recover( c, d, 0 );
			Finish( c, EFS_GONE );
			return;
		}
		self->client->ps.fd.forcePower -= cost;
		Chest( target, c->pos );
		Affect( c, self, d, target, d->damageTick, d->healTick, cost );
		if ( c->state != ECS_CHANNEL )
		{	// (what the damage set off has ended it)
			return;
		}
		if ( c->carrier )
		{
			g_entities[c->carrier].s.torsoAnim = Kinds( c );
		}
		if ( target->health <= 0 )
		{
			break;
		}
	}
	if ( level.time >= c->stateEnd || target->health <= 0 )
	{
		KnockLast( c, self, d );
		Recover( c, d, 0 );
		Finish( c, EFS_GONE );
	}
}

/* a channel ends when its key goes up, also while it winds up. A cast goes on: one press is enough for it, as in SWTOR */
static void LetGo( expCast_t *c, const expForceDef_t *d )
{
	c->held = qfalse;
	if ( c->state == ECS_CHANNEL )
	{
		gentity_t *self = Entity( c->caster, c->casterGen );
		if ( self )
		{
			KnockLast( c, self, d );
		}
		Recover( c, d, 0 );
		Finish( c, EFS_GONE );
	}
	else if ( c->state == ECS_CAST && d->kind == EFK_CHANNEL )
	{
		Drop( c );
	}
}

static struct { int casts, refused, net; const char *why; }	tally[MAX_CLIENTS];

/* for "expforce bots" */
const char *ExpForce_Tally( int client )
{
	return tally[client].why ? va( "%d cast, %d refused (%s %s)", tally[client].casts, tally[client].refused, BG_ExpForce_NetName( tally[client].net ), tally[client].why )
		: va( "%d cast", tally[client].casts );
}

/* a key went down, or a press has waited long enough */
static void Press( gentity_t *ent, int net, int bits )
{
	const char	*why = ExpForce_Refuse( ent, net );
	const int	left = HandsLeft( ent );

	if ( !why && left > 0 && ( left <= PRESS_WAITS || ( ( bits & BUTTON_XFORCE_HELD ) && !Posed( ent ) ) ) )
	{	// it would be lost: the key is down already and does not go down again. (Whoever holds a ward up under blows gets it after the parry)
		ents[ent->s.number].waiting = bits;
		return;
	}
	if ( !why )
	{
		why = ExpForce_Cast( ent, net, ( bits & BUTTON_XFORCE_HELD ) ? qtrue : qfalse, NULL );
	}
	if ( ent->s.number < MAX_CLIENTS )
	{
		if ( why )
		{
			tally[ent->s.number].refused++;
			tally[ent->s.number].net = net;
			tally[ent->s.number].why = why;
		}
		else
		{
			tally[ent->s.number].casts++;
		}
	}
	if ( why )
	{
		Refused( ent, net, why );
	}
}

/* from ClientThink: the buttons */
void ExpForce_ClientCmd( gentity_t *ent, const usercmd_t *cmd )
{
	const int			bits = cmd->buttons & BUTTON_XFORCE_MASK, net = ( bits >> BUTTON_XFORCE_SHIFT ) & 255;
	int					last, waiting;
	qboolean			block;
	expEnt_t			*e;
	expCast_t			*c;

	if ( !on || !ent->client || ent->s.eType == ET_NPC )
	{
		return;
	}
	e = &ents[ent->s.number];
	last = e->buttons;
	block = ( ( cmd->buttons & BUTTON_BLOCK ) && BG_ManualBlockHeld( &ent->client->ps, cmd ) ) ? qtrue : qfalse;
	if ( bits == last && !block && !e->waiting )
	{
		return;
	}
	e->buttons = bits;
	if ( block )
	{	// the block goes first. What is paid for goes on without his hands
		c = Posed( ent );
		e->waiting = 0;
		if ( c && c->state == ECS_RELEASE )
		{
			EndPose( c );
		}
		else if ( c )
		{
			CutOff( c, qfalse );
		}
	}
	c = Posed( ent );
	if ( c && c->held && ( !( bits & BUTTON_XFORCE_HELD ) || net != c->net ) )
	{
		LetGo( c, BG_ExpForce_Net( c->net ) );
	}
	if ( net && ( net != ( ( last >> BUTTON_XFORCE_SHIFT ) & 255 ) || ( ( bits ^ last ) & BUTTON_XFORCE_PRESS ) ) )
	{
		e->waiting = 0;
		c = Posed( ent );
		if ( c && c->net == net && c->state == ECS_CHANNEL )
		{	// useforcepower a second time
			LetGo( c, BG_ExpForce_Net( net ) );
		}
		else if ( block )
		{
			Refused( ent, net, "needs your hands" );
		}
		else
		{
			Press( ent, net, bits );
		}
		return;
	}
	waiting = e->waiting;
	if ( waiting )
	{
		const int			waits = ( waiting >> BUTTON_XFORCE_SHIFT ) & 255;
		const expForceDef_t	*d = BG_ExpForce_Net( waits );

		if ( ( waiting & BUTTON_XFORCE_HELD ) && ( !( bits & BUTTON_XFORCE_HELD ) || net != waits ) )
		{	// its key is up again: as LetGo
			waiting &= ~BUTTON_XFORCE_HELD;
			e->waiting = !d || d->kind == EFK_CHANNEL ? 0 : waiting;
		}
		if ( e->waiting && !HandsLeft( ent ) )
		{
			e->waiting = 0;
			Press( ent, waits, waiting );
		}
	}
}

/* from WP_ForcePowersUpdate, once in each server frame: the part of a cast that has the caster's hands */
void ExpForce_Tick( gentity_t *self )
{
	expCast_t			*c;
	const expForceDef_t	*d;
	const usercmd_t		*cmd;

	if ( !on || !self || !self->client )
	{
		return;
	}
	{	// a parry, a shot that he sent off, or a blow of his own that was parried
		expEnt_t	*e = &ents[self->s.number];
		const int	move = self->client->ps.saberMove;
		if ( move != e->lastMove && ( PM_SaberInParry( move ) || PM_SaberInKnockaway( move ) || PM_SaberInReflect( move )
			|| PM_SaberInBounce( move ) || PM_SaberInDeflect( move ) ) )
		{
			e->parried = level.time;
		}
		e->lastMove = move;
	}
	c = Posed( self );
	if ( !c )
	{
		return;
	}
	c->frame = level.framenum;
	d = BG_ExpForce_Net( c->net );
	if ( d->saber )
	{
		RestBlade( self );
	}
	cmd = &self->client->pers.cmd;
	if ( Forbidden( self, d ) || PoseTaken( self, c ) || BG_InKnockDown( self->client->ps.legsAnim )
		|| ( UserOf( self ) == EFU_PLAYER && level.time - self->client->lastCmdTime > 1000 ) )
	{
		ExpForce_Cancel( self, qfalse );
		return;
	}
	if ( c->state == ECS_CAST || c->state == ECS_CHANNEL || c->state == ECS_STRIKE )
	{
		if ( ( d->move == EFM_STOP && ( cmd->forwardmove || cmd->rightmove || cmd->upmove > 0 ) )
			|| ( d->breakHit && c->health - self->health >= d->breakHit ) )
		{
			Drop( c );
			return;
		}
		// Force does not come back meanwhile
		self->client->ps.fd.forcePowerRegenDebounceTime = Q_max( self->client->ps.fd.forcePowerRegenDebounceTime, level.time + 200 );
		SetPose( self, c, CastPose( c, d, c->state == ECS_CAST ? c->stateEnd - level.time + StrikeWait( c, self, d ) : -1 ) );
		if ( c->stockBeam )
		{
			ShowBeam( self, c );
		}
	}
	c->health = self->health;
	if ( d->step && c->state == ECS_CAST )
	{
		StepFrame( c, self, d );
	}
	if ( d->jumpMs && !c->jumped && ( c->state == ECS_CAST || c->state == ECS_STRIKE ) && level.time - c->start >= d->jumpMs )
	{
		c->jumped = qtrue;
		if ( self->client->ps.groundEntityNum != ENTITYNUM_NONE )
		{
			TakeOff( self, d->airMs, 0, d->airHeight );
		}
	}
	if ( c->state == ECS_CAST && level.time >= c->stateEnd )
	{
		Release( c, self, d );
	}
	else if ( c->state == ECS_CHANNEL )
	{
		ChannelFrame( c, self, d );
	}
	else if ( c->state == ECS_STRIKE )
	{
		StrikeFrame( c, self, d );
	}
	else if ( c->state != ECS_CAST )
	{
		if ( level.time >= c->poseEnd )
		{
			EndPose( c );
		}
		else
		{
			SetPose( self, c, c->state == ECS_RELEASE ? CastPose( c, d, Q_max( 0, c->stateEnd - level.time ) ) : EndingPose( c, d ) );
		}
	}
}

/* Whom the two sabers have come to. qfalse: they do not get any farther this way */
static qboolean ThrowMeets( expCast_t *c, gentity_t *self, const expForceDef_t *d, const vec3_t at )
{
	int		list[MAX_VICTIMS], i, n;
	vec3_t	way, to;

	n = Gather( self, d, at, self, MAX_VICTIMS, list );
	VectorSubtract( c->end, c->origin, way );
	for ( i = 0; i < n && c->hit < d->maxTargets; i++ )
	{
		gentity_t	*other = &g_entities[list[i]];
		qboolean	got, heard = qfalse;

		if ( !other->inuse || !other->client || ( c->met[list[i] >> 3] & ( 1 << ( list[i] & 7 ) ) ) )
		{
			continue;
		}
		Chest( other, to );
		VectorSubtract( to, c->origin, to );
		if ( DotProduct( to, way ) < 0 )
		{	// (behind him)
			continue;
		}
		c->met[list[i] >> 3] |= 1 << ( list[i] & 7 );
		got = Strike( c, self, d, other, d->damage, 0, 0, &heard );
		c->hit++;
		if ( c->state != ECS_TRAVEL || !Entity( c->caster, c->casterGen ) )
		{	// (what the damage set off has ended it)
			return qfalse;
		}
		if ( got && !c->gained )
		{
			c->gained = qtrue;
			Gain( self, d );
		}
		if ( !other->inuse || !other->client )
		{
			continue;
		}
		if ( got || heard )
		{
			Echo( c, other, !got );
		}
		if ( !got && !c->back && Has( other, EST_REPEL ) )
		{
			return qfalse;
		}
	}
	return qtrue;
}

/* both sabers out to the end of the line, and back to where he is by now. The clients draw the same from the same numbers */
static void ThrowFrame( expCast_t *c, gentity_t *self, const expForceDef_t *d )
{
	vec3_t	was, now, to, at;
	float	frac, dist;
	int		i, k, steps;

	if ( !self || self->health <= 0 || self->client->ps.weapon != WP_SABER || BG_SabersOff( &self->client->ps ) )
	{
		Finish( c, EFS_GONE );
		return;
	}
	RestBlade( self );
	if ( !c->back )
	{
		frac = Com_Clamp( 0.0f, 1.0f, (float)( level.time - c->stateStart ) / Q_max( 1, c->stateEnd - c->stateStart ) );
		VectorCopy( c->origin, was );
		VectorCopy( c->end, to );
	}
	else
	{
		frac = Com_Clamp( 0.0f, 1.0f, (float)( level.time - c->stateEnd ) / d->returnMs );
		VectorCopy( c->end, was );
		Chest( self, to );
	}
	for ( i = 0; i < 3; i++ )
	{
		now[i] = was[i] + ( to[i] - was[i] ) * frac;
	}
	VectorCopy( c->pos, was );
	VectorCopy( now, c->pos );
	dist = Distance( was, now );
	steps = Jumped( was, now ) ? 0 : 1 + (int)( dist / d->radius );		// (he was moved elsewhere: nobody in between is hit)
	for ( k = 1; k <= steps; k++ )
	{
		for ( i = 0; i < 3; i++ )
		{
			at[i] = was[i] + ( now[i] - was[i] ) * k / steps;
		}
		if ( !ThrowMeets( c, self, d, at ) )
		{
			if ( c->state == ECS_TRAVEL && Entity( c->caster, c->casterGen ) )
			{	// they bounce off a ward: home from here, and his hands are free so much earlier
				const int less = c->stateEnd - level.time;
				VectorCopy( at, c->pos );
				VectorCopy( at, c->end );
				c->back = qtrue;
				c->stateEnd = level.time;
				if ( c->posed )
				{
					c->poseStart -= less;
					c->poseEnd -= less;
				}
				if ( c->carrier )
				{
					g_entities[c->carrier].s.pos.trDuration = Q_max( 1, level.time - c->stateStart );
				}
			}
			return;
		}
	}
	if ( !c->back && level.time >= c->stateEnd )
	{
		c->back = qtrue;
	}
	else if ( c->back && level.time >= c->stateEnd + d->returnMs )
	{
		Finish( c, EFS_GONE );
	}
}

static void Travel( expCast_t *c )
{
	const expForceDef_t	*d = BG_ExpForce_Net( c->net );
	gentity_t			*self = Entity( c->caster, c->casterGen ), *target = Entity( c->target, c->targetGen );
	const float			frac = Com_Clamp( 0.0f, 1.0f, (float)( level.time - c->stateStart ) / (float)( c->stateEnd - c->stateStart ) );
	vec3_t				next;
	trace_t				tr;
	int					i;

	if ( d->saber == EFR_THROW && c->caster != ENTITYNUM_NONE )
	{
		ThrowFrame( c, self, d );
		return;
	}
	if ( target && target->health > 0 )
	{	// it follows him, and takes as long as at the start
		Chest( target, next );
		if ( c->caster != ENTITYNUM_NONE && Jumped( next, c->end ) )
		{
			Finish( c, EFS_GONE );
			return;
		}
		VectorCopy( next, c->end );
	}
	for ( i = 0; i < 3; i++ )
	{
		next[i] = c->origin[i] + ( c->end[i] - c->origin[i] ) * frac;
	}
	if ( c->caster == ENTITYNUM_NONE )
	{	// a picture: nothing stops it and it hurts nobody
		VectorCopy( next, c->pos );
		// A short cinematic shot can finish before its first snapshot. Leave its travel
		// state visible through 100 ms. The client clamps the original trajectory at the
		// destination, so the flight speed and the timing of playable attacks stay intact.
		if ( frac >= 1.0f && ( d->kind != EFK_CINEMATIC || !c->carrier || level.time - c->stateStart > 100 ) )
		{
			Finish( c, EFS_HIT );
		}
		return;
	}
	if ( !self )
	{
		Finish( c, EFS_GONE );
		return;
	}
	JP_Trace( &tr, c->pos, NULL, NULL, next, self->s.number, target ? MASK_SOLID : MASK_SHOT, qfalse, 0, 0 );
	VectorCopy( tr.endpos, c->pos );
	if ( tr.fraction < 1.0f && ( !target || tr.entityNum != target->s.number ) )
	{	// a wall, or somebody in the way of one without a target
		target = ( !target && tr.entityNum < ENTITYNUM_WORLD && g_entities[tr.entityNum].client ) ? &g_entities[tr.entityNum] : NULL;
	}
	else if ( frac < 1.0f )
	{
		return;
	}
	else if ( !target )
	{	// as far as it goes
		Finish( c, EFS_GONE );
		return;
	}
	c->target = target ? target->s.number : ENTITYNUM_NONE;
	c->targetGen = target ? ents[c->target].gen : 0;
	Affect( c, self, d, target, d->damage, d->heal, BG_ExpForce_Scale( d->costStart, g_expandedforcepowers_costScale.value ) );
	if ( c->state == ECS_TRAVEL )
	{
		Land( c, target ? Lasts( c, target ) : 0 );
		OthersSeeHit( c );
	}
}

/* nobody casts it: from a map, a script or a command */
void ExpForce_Cinematic( int net, const vec3_t from, const vec3_t to, gentity_t *target, float speed )
{
	const expForceDef_t	*d = on ? BG_ExpForce_Net( net ) : NULL;
	expCast_t			*c = d ? FreeCast() : NULL;

	if ( !c || ( speed <= 0 && d->speed <= 0 && !d->flightMs ) )
	{
		return;
	}
	memset( c, 0, sizeof( *c ) );
	c->net = net;
	c->caster = ENTITYNUM_NONE;
	c->target = target && target->client ? target->s.number : ENTITYNUM_NONE;
	c->targetGen = target && target->client ? ents[c->target].gen : 0;
	c->start = level.time;
	c->anim = -1;
	VectorCopy( from, c->origin );
	VectorCopy( to, c->end );
	NewCarrier( c, Seed() );
	Launch( c, d, speed > 0 ? speed : d->speed );
}

/*
	the life of entities and clients
*/
static void Forget( int num, qboolean all )
{
	int i;

	for ( i = 0; i < MAX_CASTS; i++ )
	{
		expCast_t *c = &casts[i];

		if ( c->state == ECS_FREE )
		{
			continue;
		}
		if ( c->carrier == num && num )
		{	// (somebody else has removed it)
			c->carrier = 0;
			numCarriers--;
		}
		if ( c->caster == num )
		{
			Drop( c );
		}
		else if ( c->target == num )
		{
			c->target = ENTITYNUM_NONE;		// a channel ends, a projectile flies on to where he was
		}
	}
	if ( all )
	{
		const int gen = ents[num].gen;
		memset( &ents[num], 0, sizeof( ents[num] ) );
		ents[num].gen = gen;
	}
	ents[num].gen++;
}

void ExpForce_EntityFreed( gentity_t *ent )
{
	if ( on && ent - g_entities < MAX_GENTITIES )
	{
		Forget( (int)( ent - g_entities ), qtrue );
	}
}

// Private self state only. The reliable command replaces all slots atomically.
// Never send per-tick damage, remaining milliseconds or moving hold deadlines.
static expForceHudSlot_t hudSent[MAX_CLIENTS][EST_NUM + 1];
static int hudNext[MAX_CLIENTS];
static qboolean hudCapable[MAX_CLIENTS], hudKnown[MAX_CLIENTS];

static void SendStatus( int num )
{
	const gentity_t *ent = &g_entities[num];
	expForceHudSlot_t slots[EST_NUM + 1];
	char payload[768]; // 15 slots, at most 2+3+10+10+10 digits and 5 spaces each
	int k;
	if ( !hudCapable[num] || !canSee[num] || !ent->client ||
		ent->client->pers.connected != CON_CONNECTED || ( ent->r.svFlags & SVF_BOT ) ||
		level.time < hudNext[num] ) return;

	memset( slots, 0, sizeof( slots ) );
	if ( ent->health > 0 && ent->client->sess.sessionTeam != TEAM_SPECTATOR )
	{
		const expCast_t *c = Posed( ent );
		for ( k = 0; k < EST_NUM; ++k )
		{
			const expStatus_t *s = Has( ent, (expStatusKind_t)k );
			int j;
			if ( !s ) continue;
			// A single cast can give several simultaneous benefits (e.g. Camouflage).
			// Only combine identical timers from that cast. Charges, other casters
			// and independently expiring effects still have their own icons.
			for ( j = 0; j < k; ++j )
			{
				const expForceDef_t *d;
				if ( slots[j].net != s->net || slots[j].start != s->start || slots[j].end != s->end ||
					s->left || slots[j].hits || ents[num].status[j].serial != s->serial ) continue;
				d = BG_ExpForce_Net( s->net );
				if ( d && EST_HARMFUL( j, d ) == EST_HARMFUL( k, d ) ) break;
			}
			if ( j < k ) continue;
			slots[k].net = s->net;
			slots[k].start = s->start;
			slots[k].end = s->end;
			slots[k].hits = s->left;
		}
		if ( c && c->state == ECS_CHANNEL )
		{
			const expForceDef_t *d = BG_ExpForce_Net( c->net );
			slots[EST_NUM].net = c->net;
			slots[EST_NUM].start = c->stateStart;
			slots[EST_NUM].end = d && d->hold && c->held ? 0 : c->stateEnd;
		}
	}
	// The initial empty list also clears any previous state after a reload of the same rules.
	if ( hudKnown[num] && !memcmp( hudSent[num], slots, sizeof( slots ) ) ) return;
	memcpy( hudSent[num], slots, sizeof( slots ) );
	hudKnown[num] = qtrue;
	hudNext[num] = level.time + 100;
	payload[0] = 0;
	for ( k = 0; k <= EST_NUM; ++k )
	{
		const expForceHudSlot_t *s = &slots[k];
		if ( s->net )
			Q_strcat( payload, sizeof( payload ), va( " %d %d %d %d %d", k, s->net, s->start, s->end, s->hits ) );
	}
	trap->SendServerCommand( num, va( "xfstatus%s", payload ) );
}

void ExpForce_ClientBegin( gentity_t *ent )
{
	if ( on )
	{	// (also after a change of the team: what he was given, and his cooldowns, stay)
		Forget( ent->s.number, qfalse );
	}
}

void ExpForce_ClientGone( gentity_t *ent )
{
	if ( on )
	{
		Forget( (int)( ent - g_entities ), qtrue );
		hudCapable[ent - g_entities] = qfalse;
		hudKnown[ent - g_entities] = qfalse;
		hudNext[ent - g_entities] = 0;
		canSee[ent - g_entities] = qfalse;
		stateSent[ent - g_entities][0] = 0;
	}
}

void ExpForce_Userinfo( int clientNum, const char *userinfo )
{
	if ( on )
	{
		const int flags = atoi( Info_ValueForKey( userinfo, "taystJKcgflags" ) );
		const qboolean can = ( flags & TAYSTJK_CGFLAG_EXPFORCE ) ? qtrue : qfalse;
		const qboolean hud = ( flags & TAYSTJK_CGFLAG_XFSTATUS ) ? qtrue : qfalse;

		if ( hudCapable[clientNum] != hud || canSee[clientNum] != can )
		{
			hudCapable[clientNum] = hud;
			hudKnown[clientNum] = qfalse;
			hudNext[clientNum] = 0;
		}
		if ( canSee[clientNum] != can )
		{
			canSee[clientNum] = can;
			stateSent[clientNum][0] = 0;
		}
	}
}

/* Tells one client which powers he may use, for his screen and his menus: a letter for each number. One client in each frame, and only
   when it differs from what he has: so grants, class, side, team and the server's settings need no call of their own */
static void SendState( int clientNum )
{
	const gentity_t	*ent = &g_entities[clientNum];
	char			letters[MAX_EXPFORCE + 1];
	int				net;

	if ( !canSee[clientNum] || !ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED || ( ent->r.svFlags & SVF_BOT ) )
	{
		return;
	}
	for ( net = 1; net <= BG_ExpForce_Count(); net++ )
	{
		const expForceDef_t	*d = BG_ExpForce_Net( net );
		int					code = PermissionCode( ent, net, d );

		if ( code == EFP_OK && ( g_forcePowerDisable.integer & ( 1 << d->power ) ) )
		{
			code = EFP_FORBIDDEN;
		}
		letters[net - 1] = (char)( 'a' + code );
	}
	letters[BG_ExpForce_Count()] = 0;
	if ( strcmp( letters, stateSent[clientNum] ) || classesSent[clientNum] != ents[clientNum].classes )
	{
		Q_strncpyz( stateSent[clientNum], letters, sizeof( stateSent[clientNum] ) );
		classesSent[clientNum] = ents[clientNum].classes;
		trap->SendServerCommand( clientNum, va( "xfs %d %s", classesSent[clientNum], letters ) );
	}
}

/* (they outlive a map_restart; nothing is sent when they are empty) */
static void ClearStrings( void )
{
	int i;
	for ( i = 0; i < MAX_NICJK_EXPFORCE; i++ )
	{
		trap->SetConfigstring( CS_NICJK_EXPFORCE + i, "" );
	}
}

static void TurnOff( void )
{
	if ( !on )
	{
		return;
	}
	ExpForce_CancelAll();
	ClearStrings();
	on = qfalse;
}

/* from G_RunFrame, after all entities */
void ExpForce_RunFrame( void )
{
	int i;

	if ( !on )
	{
		return;
	}
	if ( !g_expandedforcepowers.integer )
	{	// off at once; on again with the next map, or with "expforce reload"
		TurnOff();
		return;
	}
	if ( scalesSeen != Scales() )
	{
		scalesSeen = Scales();
		SendRules();
	}
	for ( i = 0; i < MAX_CASTS; i++ )
	{
		expCast_t *c = &casts[i];

		if ( c->state == ECS_FREE )
		{
			continue;
		}
		if ( c->posed && ( c->frame < level.framenum - 1 || !Entity( c->caster, c->casterGen ) || g_entities[c->caster].health <= 0 ) )
		{	// his powers are no longer looked at: he watches, is dead or away
			if ( c->state == ECS_TRAVEL || c->state == ECS_ACTIVE )
			{
				EndPose( c );
			}
			else
			{
				Drop( c );
			}
		}
		if ( level.intermissiontime || level.pause.state != PAUSE_NONE )
		{
			Drop( c );
		}
		if ( c->state == ECS_TRAVEL )
		{
			Travel( c );
		}
		else if ( c->state == ECS_RELEASE )
		{
			ReleaseFrame( c );
		}
		else if ( c->state == ECS_ACTIVE )
		{
			ActiveFrame( c );
		}
		if ( c->state == ECS_DONE && level.time >= c->carrierEnd )
		{
			FreeCarrier( c );
		}
		if ( c->state == ECS_DONE && !c->carrier && !c->posed )
		{
			c->state = ECS_FREE;
		}
		else if ( c->carrier && ( level.framenum + i ) % 8 == 0 )
		{	// who came near, and who joined
			Viewers( c, &g_entities[c->carrier], qfalse );
		}
	}
	for ( i = 0; i < level.num_entities; i++ )
	{
		if ( g_entities[i].inuse && g_entities[i].client )
		{
			StatusFrame( &g_entities[i] );
			if ( i < level.maxclients ) SendStatus( i );
		}
	}
	SendState( level.framenum % level.maxclients );
}

/*
	start and end
*/
static int StandIn( const expForceDef_t *d, const char *name )
{
	int anim;

	if ( !name[0] )
	{
		return -1;
	}
	anim = GetIDForString( animTable, name );
	if ( anim < 0 )
	{
		Com_Printf( S_COLOR_YELLOW "%s:%d: %s: there is no animation %s\n", d->file, d->line, d->id, name );
		return -1;
	}
	switch ( anim )
	{	// moving ends these ones in PM_ (g_spForces)
	case BOTH_MINDTRICK1: case BOTH_MINDTRICK2:
	case BOTH_FORCEHEAL_START: case BOTH_FORCEHEAL_STOP: case BOTH_FORCEHEAL_QUICK:
	case BOTH_FORCE_RAGE:
	case BOTH_FORCE_DRAIN: case BOTH_FORCE_DRAIN_START: case BOTH_FORCE_DRAIN_HOLD: case BOTH_FORCE_DRAIN_RELEASE:
	case BOTH_FORCE_ABSORB: case BOTH_FORCE_ABSORB_START: case BOTH_FORCE_ABSORB_END:
	case BOTH_FORCE_PROTECT: case BOTH_FORCE_PROTECT_FAST:
		Com_Printf( S_COLOR_YELLOW "%s:%d: %s: the animation %s is cut by g_spForces\n", d->file, d->line, d->id, name );
		break;
	default:
		break;
	}
	return anim;
}

/* the number of a sound or an effect of the game, 0 = none: the effect counts, not the sound or the look of it */
static int OwnNumber( const expForceDef_t *d, const char *name, int start, int max, int *left )
{
	char	there[MAX_STRING_CHARS];
	int		i;

	if ( !name[0] )
	{
		return 0;
	}
	for ( i = 1; i < max; i++ )
	{
		trap->GetConfigstring( start + i, there, sizeof( there ) );
		if ( !there[0] )
		{
			break;
		}
		if ( !strcmp( there, name ) )
		{
			return i;
		}
	}
	if ( *left <= 0 || i >= max - SPARE_NUMBERS )
	{
		Com_Printf( S_COLOR_YELLOW "%s:%d: %s: no number is left for %s, it is left out\n", d->file, d->line, d->id, name );
		bgExpForceWarnings++;
		return 0;
	}
	( *left )--;
	return start == CS_SOUNDS ? G_SoundIndex( name ) : G_EffectIndex( name );
}

/* what the clients need for the numbers they show. A host may change the last four in the middle of a map */
static int Scales( void )
{
	return g_expandedforcepowers_cooldownScale.modificationCount + g_expandedforcepowers_rangeScale.modificationCount
		+ g_expandedforcepowers_costScale.modificationCount + g_expandedforcepowers_globalCooldown.modificationCount;
}

static void SendRules( void )
{
	trap->SetConfigstring( CS_NICJK_EXPFORCE, va( "1 %08x %d %s %d %g %g %g %d", BG_ExpForce_Hash(), mode, profile->name, BG_ExpForce_Count(),
		g_expandedforcepowers_cooldownScale.value, g_expandedforcepowers_rangeScale.value, g_expandedforcepowers_costScale.value,
		Q_max( g_expandedforcepowers_globalCooldown.integer, 0 ) ) );
}

void ExpForce_Init( void )
{
	int	i, net, sounds = MAX_OWN_SOUNDS, impacts = MAX_OWN_EFFECTS;
	char list[EXPFORCE_NAMES + 8];

	on = qfalse;
	if ( !g_expandedforcepowers.integer )
	{
		ClearStrings();
		return;
	}
	memset( casts, 0, sizeof( casts ) );
	memset( ents, 0, sizeof( ents ) );
	memset( hudKnown, 0, sizeof( hudKnown ) );
	memset( hudNext, 0, sizeof( hudNext ) );
	memset( hudCapable, 0, sizeof( hudCapable ) );
	memset( canSee, 0, sizeof( canSee ) );
	memset( stateSent, 0, sizeof( stateSent ) );
	memset( startSound, 0, sizeof( startSound ) );
	memset( hitSound, 0, sizeof( hitSound ) );
	memset( hitEffect, 0, sizeof( hitEffect ) );
	memset( beams, 0, sizeof( beams ) );
	numCarriers = shieldHitSound = bubblesEnd = 0;
	mode = g_expandedforcepowers_mode.integer < 0 || g_expandedforcepowers_mode.integer > 2 ? 0 : g_expandedforcepowers_mode.integer;
	BG_ExpForce_LoadFiles();
	if ( !BG_ExpForce_Activate( mode, g_expandedforcepowers_profile.string ) )
	{
		Com_Printf( S_COLOR_YELLOW "g_expandedforcepowers_profile: there is no profile \"%s\", the server offers no expanded Force powers\n",
			g_expandedforcepowers_profile.string );
		ClearStrings();
		return;
	}
	profile = BG_ExpForce_Profile( g_expandedforcepowers_profile.string );
	BG_ExpForce_MakeList( profile );
	for ( net = 1; net <= BG_ExpForce_Count(); net++ )
	{
		expForceDef_t			*d = BG_ExpForce_Net( net );
		const expForceVisual_t	*v = BG_ExpForce_Visual( d->visual );

		d->anims[0] = StandIn( d, d->animCast );
		d->anims[1] = StandIn( d, d->animLoop );
		d->anims[2] = StandIn( d, d->animRelease );
		startSound[net] = OwnNumber( d, d->soundStart, CS_SOUNDS, MAX_SOUNDS, &sounds );
		hitSound[net] = OwnNumber( d, d->soundHit, CS_SOUNDS, MAX_SOUNDS, &sounds );
		hitEffect[net] = v ? OwnNumber( d, v->fallback[EFV_IMPACT], CS_EFFECTS, MAX_FX, &impacts ) : 0;
		beams[net] = v ? v->beam : EFB_NONE;
		onEach[net] = hitSound[net] || ( v && ( v->fx[EFV_ARC][0] || v->fx[EFV_IMPACT][0] || v->fx[EFV_TARGET][0] ) ) ? qtrue : qfalse;
		if ( d->shield && !shieldHitSound )
		{
			shieldHitSound = OwnNumber( d, "sound/weapons/force/protecthit", CS_SOUNDS, MAX_SOUNDS, &sounds );
		}
	}
	on = qtrue;
	scalesSeen = Scales();
	SendRules();
	for ( i = 0; i < 3; i++ )
	{
		BG_ExpForce_ListString( i, list, sizeof( list ) );
		trap->SetConfigstring( CS_NICJK_EXPFORCE + 1 + i, list );
	}
	for ( i = 0; i < level.maxclients; i++ )
	{	// (on in the middle of a map)
		char userinfo[MAX_INFO_STRING];
		if ( g_entities[i].inuse && g_entities[i].client && g_entities[i].client->pers.connected == CON_CONNECTED )
		{
			trap->GetUserinfo( i, userinfo, sizeof( userinfo ) );
			ExpForce_Userinfo( i, userinfo );
		}
	}
	Com_Printf( "%d expanded Force powers (profile %s, mode %d), %d errors, %d warnings\n", BG_ExpForce_Count(), profile->name, mode,
		bgExpForceErrors, bgExpForceWarnings );
}

/*
	NPCs (their .npc file or a command says which they have)
*/
void ExpForce_NPCGive( gentity_t *npc, int net, int weight )
{
	expEnt_t	*e = &ents[npc->s.number];
	int			i, slot = -1;

	for ( i = 0; i < MAX_EXPFORCE_NPC; i++ )
	{
		if ( e->npcNets[i] == net )
		{
			slot = i;
			break;
		}
		if ( slot < 0 && !e->npcNets[i] )
		{
			slot = i;
		}
	}
	if ( on && slot >= 0 )
	{
		e->npcNets[slot] = weight > 0 ? net : 0;
		e->npcWeights[slot] = weight;
	}
}

int ExpForce_NPCPowers( const gentity_t *npc, int *nets, int *weights )
{
	const expEnt_t	*e = &ents[npc->s.number];
	int				i, n = 0;

	for ( i = 0; i < MAX_EXPFORCE_NPC && on; i++ )
	{
		if ( e->npcNets[i] )
		{
			nets[n] = e->npcNets[i];
			weights[n++] = e->npcWeights[i];
		}
	}
	return n;
}

/*
	commands
*/
static gentity_t	*replyTo;		// NULL = the server's console
static char			reply[1000];

static void FlushReply( void )
{
	if ( reply[0] )
	{
		if ( replyTo )
		{
			trap->SendServerCommand( replyTo->s.number, va( "print \"%s\"", reply ) );
		}
		else
		{
			trap->Print( "%s", reply );
		}
		reply[0] = 0;
	}
}

static void Reply( const char *fmt, ... )
{
	char	text[400];
	va_list	args;

	va_start( args, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, args );
	va_end( args );
	text[sizeof( text ) - 1] = 0;
	if ( replyTo )
	{
		Q_strstrip( text, "\"", "'" );
	}
	if ( strlen( reply ) + strlen( text ) + 2 >= sizeof( reply ) )
	{
		FlushReply();
	}
	Q_strcat( reply, sizeof( reply ), text );
	Q_strcat( reply, sizeof( reply ), "\n" );
}

/* a number, a player's name, an NPC's targetname, or "me" */
static gentity_t *Who( const char *name )
{
	const qboolean	number = name[0] && strspn( name, "0123456789" ) == strlen( name ) ? qtrue : qfalse;
	int				i;

	if ( !Q_stricmp( name, "me" ) && replyTo )
	{
		return replyTo;
	}
	for ( i = 0; i < level.num_entities; i++ )
	{
		gentity_t	*ent = &g_entities[i];
		char		clean[MAX_NETNAME];

		if ( !ent->inuse || !ent->client || ( i < MAX_CLIENTS && ent->client->pers.connected != CON_CONNECTED ) )
		{
			continue;
		}
		Q_strncpyz( clean, i < MAX_CLIENTS ? ent->client->pers.netname : ent->targetname ? ent->targetname : "", sizeof( clean ) );
		Q_CleanStr( clean );
		if ( number ? atoi( name ) == i : ( clean[0] && !Q_stricmp( clean, name ) ) )
		{
			return ent;
		}
	}
	Reply( "%s is neither a player nor an NPC here", name );
	return NULL;
}

static qboolean FileThere( const char *name )
{
	fileHandle_t f = 0;

	trap->FS_Open( name, &f, FS_READ );
	if ( f )
	{
		trap->FS_Close( f );
	}
	return f ? qtrue : qfalse;
}

/* (a client takes a .wav or an .mp3, whatever the name ends in) */
static qboolean SoundThere( const char *name )
{
	char bare[MAX_QPATH];

	COM_StripExtension( name, bare, sizeof( bare ) );
	return ( FileThere( va( "%s.wav", bare ) ) || FileThere( va( "%s.mp3", bare ) ) ) ? qtrue : qfalse;
}

static void Validate( void )
{
	int net, bad = bgExpForceErrors, i;

	Reply( "%d powers, %d visuals, %d profiles; %d errors and %d warnings while loading (see the server's console)", bgNumExpForce,
		bgNumExpForceVisuals, bgNumExpForceProfiles, bgExpForceErrors, bgExpForceWarnings );
	for ( net = 1; net <= BG_ExpForce_Count(); net++ )
	{
		const expForceDef_t		*d = BG_ExpForce_Net( net );
		const expForceVisual_t	*v = BG_ExpForce_Visual( d->visual );
		const char *const		anims[3] = { d->animCast, d->animLoop, d->animRelease };
		const char *const		sounds[2] = { d->soundStart, d->soundHit };

		for ( i = 0; i < 3; i++ )
		{
			if ( anims[i][0] && d->anims[i] < 0 )
			{
				Reply( "%s: there is no animation %s", d->id, anims[i] );
				bad++;
			}
		}
		for ( i = 0; i < 2; i++ )
		{
			if ( sounds[i][0] && !SoundThere( sounds[i] ) )
			{
				Reply( "%s: there is no sound %s", d->id, sounds[i] );
				bad++;
			}
		}
		if ( !v )
		{
			Reply( "%s: there is no visual %s", d->id, d->visual[0] ? d->visual : "for it" );
			bad++;
		}
		for ( i = 0; v && i < EFV_NUM; i++ )
		{
			if ( v->fallback[i][0] && !FileThere( va( "effects/%s.efx", v->fallback[i] ) ) )
			{
				Reply( "%s: there is no effect %s", v->name, v->fallback[i] );
				bad++;
			}
		}
	}
	Reply( bad ? "%d things are wrong" : bgExpForceWarnings ? "nothing is wrong, but see the warnings" : "all is well", bad );
}

/* the files again; what players and NPCs were given stays theirs, by name */
static void Reload( void )
{
	static expEnt_t	old[MAX_GENTITIES];
	static char		names[MAX_EXPFORCE + 1][EXPFORCE_ID];
	const int		count = on ? BG_ExpForce_Count() : 0;
	int				i, n, k;

	for ( n = 1; n <= count; n++ )
	{
		Q_strncpyz( names[n], BG_ExpForce_NetName( n ), sizeof( names[n] ) );
	}
	memcpy( old, ents, sizeof( old ) );
	TurnOff();
	G_UpdateCvars();		// (a mode or a profile set just before it, by the same script)
	ExpForce_Init();
	for ( i = 0; i < MAX_GENTITIES && on && count; i++ )
	{
		if ( !g_entities[i].inuse || !g_entities[i].client )
		{
			continue;
		}
		ents[i].classes = old[i].classes;
		ents[i].buttons = old[i].buttons;
		for ( n = 1; n <= count; n++ )
		{
			const int net = BG_ExpForce_NetByName( names[n] );

			if ( net && BIT( old[i].granted, n ) )
			{
				SETBIT( ents[i].granted, net );
			}
			if ( net && BIT( old[i].taken, n ) )
			{
				SETBIT( ents[i].taken, net );
			}
			for ( k = 0; k < MAX_EXPFORCE_NPC; k++ )
			{
				if ( net && old[i].npcNets[k] == n )
				{
					ExpForce_NPCGive( &g_entities[i], net, old[i].npcWeights[k] );
				}
			}
		}
	}
}

static void Command( void )
{
	static const char usage[] = "expforce list | inspect <power> | casts | states | give <who> <power> | take <who> <power> | class <who> <classes|none> |\n"
		"         cast <who> <power> [at whom] | stop <who|all> | reload | validate";
	char		what[32], a[MAX_TOKEN_CHARS], b[MAX_TOKEN_CHARS], c[MAX_TOKEN_CHARS];
	gentity_t	*ent, *at = NULL;
	int			net, i, n;

	trap->Argv( 1, what, sizeof( what ) );
	trap->Argv( 2, a, sizeof( a ) );
	trap->Argv( 3, b, sizeof( b ) );
	trap->Argv( 4, c, sizeof( c ) );
	if ( !Q_stricmp( what, "reload" ) && ( !replyTo || sv_cheats.integer ) )
	{
		Reload();
		Reply( on ? "%d expanded Force powers, %d errors" : "The expanded Force powers are off", BG_ExpForce_Count(), bgExpForceErrors );
		return;
	}
	if ( !on )
	{
		Reply( "The expanded Force powers are off (g_expandedforcepowers)" );
		return;
	}
	if ( !Q_stricmp( what, "list" ) )
	{
		Reply( "profile %s, mode %d", profile->name, mode );
		for ( net = 1; net <= BG_ExpForce_Count(); net++ )
		{
			const expForceDef_t	*d = BG_ExpForce_Net( net );
			const char			*why = replyTo ? Permission( replyTo, net, d ) : NULL;
			Reply( "%3d %-32s %-10s %-10s %s", net, d->id, bgExpForceWheelNames[d->wheel], bgExpForceKindNames[d->kind], why ? why : "" );
		}
		return;
	}
	if ( replyTo && !sv_cheats.integer )
	{
		Reply( "Cheats are not enabled on this server: only expforce list" );
		return;
	}
	if ( !Q_stricmp( what, "validate" ) )
	{
		Validate();
	}
	else if ( !Q_stricmp( what, "inspect" ) && a[0] )
	{
		i = BG_ExpForce_Find( a );
		if ( i < 0 )
		{
			Reply( "There is no power %s", a );
			return;
		}
		for ( net = 0; BG_ExpForce_Describe( &bgExpForce[i], net )[0]; net++ )
		{
			Reply( "%s", BG_ExpForce_Describe( &bgExpForce[i], net ) );
		}
		Reply( "  on this server: %s", BG_ExpForce_NetByName( a ) ? va( "number %d", BG_ExpForce_NetByName( a ) ) : "no" );
	}
	else if ( !Q_stricmp( what, "casts" ) )
	{
		for ( i = 0; i < MAX_CASTS; i++ )
		{
			if ( casts[i].state != ECS_FREE )
			{
				Reply( "%s by %d at %d: %s for %d ms%s, entity %d", BG_ExpForce_NetName( casts[i].net ), casts[i].caster, casts[i].target,
					CastStateName( casts[i].state ), level.time - casts[i].stateStart, casts[i].posed ? ", posed" : "", casts[i].carrier );
			}
		}
		Reply( "%d entities", numCarriers );
	}
	else if ( !Q_stricmp( what, "states" ) )
	{
		static const char *const kinds[EST_NUM] = { "stun", "root", "slow", "over time", "shield", "over time", "over time", "ward", "blades bounce",
			"stronger", "speed", "hidden", "heals when hit", "throws powers back" };
		for ( i = 0; i < level.num_entities; i++ )
		{
			if ( !g_entities[i].inuse || !g_entities[i].client )
			{
				continue;
			}
			if ( Marked( &g_entities[i] ) )
			{
				Reply( "%d: ROTS rules, only damage reaches him", i );
			}
			for ( n = 0; n < EST_NUM; n++ )
			{
				const expStatus_t *s = Has( &g_entities[i], (expStatusKind_t)n );
				if ( s )
				{
					Reply( "%d: %s of %s by %d, %d ms left, value %d", i, kinds[n], BG_ExpForce_NetName( s->net ), s->caster, s->end - level.time, s->value );
				}
			}
			if ( ents[i].guard > level.time || ents[i].shieldLock > level.time )
			{
				Reply( "%d: cannot be held for %d ms, no other shield for %d ms", i, Q_max( ents[i].guard - level.time, 0 ), Q_max( ents[i].shieldLock - level.time, 0 ) );
			}
		}
	}
	else if ( !Q_stricmp( what, "bots" ) )
	{
		for ( i = 0; i < MAX_CLIENTS; i++ )
		{
			if ( Bot_ExpandedForceWhy( i ) )
			{
				Reply( "%s", Bot_ExpandedForceWhy( i ) );
			}
		}
	}
	else if ( !Q_stricmp( what, "stop" ) && a[0] )
	{
		if ( !Q_stricmp( a, "all" ) )
		{
			ExpForce_CancelAll();
		}
		else if ( ( ent = Who( a ) ) != NULL )
		{
			ExpForce_Cancel( ent, qtrue );
		}
	}
	else if ( !Q_stricmp( what, "class" ) && b[0] )
	{
		ent = Who( a );
		i = BG_ExpForce_Classes( b );
		if ( i < 0 )
		{
			Reply( "%s is no class", b );
		}
		else if ( ent )
		{
			ents[ent->s.number].classes = i;
		}
	}
	else if ( !Q_stricmp( what, "cast" ) && !sv_cheats.integer )
	{
		Reply( "Cheats are not enabled on this server" );
	}
	else if ( ( !Q_stricmp( what, "give" ) || !Q_stricmp( what, "take" ) || !Q_stricmp( what, "cast" ) ) && b[0] )
	{
		ent = Who( a );
		net = BG_ExpForce_NetByName( b );
		if ( !net )
		{
			Reply( "This server does not offer %s", b );
			return;
		}
		if ( !Q_stricmp( what, "cast" ) && c[0] && !( at = Who( c ) ) )
		{	// (at nobody else)
			return;
		}
		if ( !Q_stricmp( what, "cast" ) && BG_ExpForce_Net( net )->kind == EFK_CINEMATIC )
		{	// from in front of him to where he looks, or to somebody
			vec3_t		from, to, forward;

			if ( ent )
			{
				const float range = BG_ExpForce_Net( net )->range > 0 ? BG_ExpForce_Net( net )->range : 1024.0f;
				trace_t tr;
				Hand( ent, from );
				AngleVectors( ent->client->ps.viewangles, forward, NULL, NULL );
				VectorMA( from, range, forward, to );
				JP_Trace( &tr, from, NULL, NULL, to, ent->s.number, MASK_SOLID, qfalse, 0, 0 );
				VectorCopy( tr.endpos, to );
				if ( at )
				{
					Chest( at, to );
				}
				ExpForce_Cinematic( net, from, to, at, 0 );
			}
			return;
		}
		if ( !ent )
		{
			return;
		}
		if ( !( BG_ExpForce_Net( net )->users & UserOf( ent ) ) )
		{
			Reply( "%s is not for %s", b, bgExpForceUserNames[UserOf( ent ) == EFU_NPC ? 2 : UserOf( ent ) == EFU_BOT ? 1 : 0] );
		}
		else if ( !Q_stricmp( what, "cast" ) )
		{
			const char *why = ExpForce_Cast( ent, net, qfalse, at ? at : ent->s.eType == ET_NPC ? ent->enemy : NULL );
			Reply( "%s %s", b, why ? why : "begins" );
		}
		else if ( !Q_stricmp( what, "give" ) )
		{
			SETBIT( ents[ent->s.number].granted, net );
			CLEARBIT( ents[ent->s.number].taken, net );
			if ( ent->s.eType == ET_NPC )
			{
				ExpForce_NPCGive( ent, net, Q_max( BG_ExpForce_Net( net )->botWeight, 1 ) );
			}
		}
		else
		{
			SETBIT( ents[ent->s.number].taken, net );
			CLEARBIT( ents[ent->s.number].granted, net );
			ExpForce_NPCGive( ent, net, 0 );
		}
	}
	else
	{
		Reply( "%s", usage );
	}
}

void Cmd_ExpForce_f( gentity_t *ent )
{
	replyTo = ent;
	Command();
	FlushReply();
	replyTo = NULL;
}

void Svcmd_ExpForce_f( void )
{
	replyTo = NULL;
	Command();
	FlushReply();
}

/*QUAKED target_expandedforce (1 0 0) (-8 -8 -8) (8 8 8)
An expanded Force power for a scene (only with g_expandedforcepowers 1). A map's trigger or a script's use() starts it.

"ability"	which: a cinematic one flies from here (or from "target2") to "target", without damage and without a caster. With any other,
			"target2" - a player or an NPC - uses it, by the same rules as always
"target"	where to, or at whom
"target2"	who, or from where. Without it a power that needs a caster is used by the one who set this off
"speed"		of a cinematic one, units per second (default: the ability's)
*/
static void target_expandedforce_use( gentity_t *self, gentity_t *other, gentity_t *activator )
{
	const int			net = on ? BG_ExpForce_NetByName( self->message ) : 0;
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	gentity_t			*to, *from;
	vec3_t				start, end;

	G_ActivateBehavior( self, BSET_USE );
	if ( !d || !net )
	{
		return;
	}
	to = self->target && self->target[0] ? G_Find( NULL, FOFS( targetname ), self->target ) : NULL;
	from = self->target2 && self->target2[0] ? G_Find( NULL, FOFS( targetname ), self->target2 ) : NULL;
	if ( d->kind != EFK_CINEMATIC )
	{
		if ( !from )
		{
			from = activator;
		}
		if ( from && from->inuse && from->client && !from->isLogical )
		{
			ExpForce_Cast( from, net, qfalse, to && to->client ? to : NULL );
		}
		return;
	}
	if ( !to )
	{
		return;
	}
	if ( from && from->client )
	{
		Hand( from, start );
	}
	else
	{
		VectorCopy( from ? from->r.currentOrigin : self->s.origin, start );
	}
	if ( to->client )
	{
		Chest( to, end );
	}
	else
	{
		VectorCopy( to->s.origin, end );
	}
	ExpForce_Cinematic( net, start, end, to, self->speed );
}

void SP_target_expandedforce( gentity_t *self )
{
	char *ability;

	G_SpawnString( "ability", "", &ability );
	self->message = G_NewString( ability );
	G_SetOrigin( self, self->s.origin );
	self->use = target_expandedforce_use;
}
