/*
cg_expforce.c - NicJK: what a client shows of the expanded Force powers (g_expandedforcepowers; the rules run on the server, g_expforce.c).

The server sends an entity without a model for each cast (EXPFORCE_CARRIER, bg_expforce.h). It says which power, who, at whom, since
when and how far it is; the pictures are worked out from that here, so who joins or comes near in the middle of a cast sees it as it
is by then. The pictures are the native SWTOR effects (cg_swtorfx.h), or where one is not installed an effect of the game.
*/
#include "cg_local.h"
#include "cg_swtorfx.h"
#include "ui/ui_shared.h"

#define MAX_SHOWN		64
#define MAX_COSMETIC	32
#define STALE			500		// ms after which a hit or an end that was not seen is not shown any more

typedef struct xfShown_s {
	qboolean				used, gone;			// gone: the entity is no longer there, its last effects still play
	int						carrier, seq;		// which cast
	int						frame;				// when the entity was last there
	int						net;
	const expForceVisual_t	*vis;
	expForceState_t			state;
	int						caster, target;
	int						start, time, length;	// of the cast, of this state, how long that takes
	int						seed;
	vec3_t					from, delta, angles;
	int						fx[EFV_NUM];		// what is playing
	qboolean				done[EFV_NUM];		// was started
	qboolean				counted;			// its cooldown is noted
	int						nextShot;			// of the game's own projectile effect
	int						stopAt;				// 0 = not yet
} xfShown_t;

typedef struct xfCosmetic_s {					// a power of the game itself with another look
	const expForceVisual_t	*vis;
	int						entity, frame, start;
	int						fx[2];				// EFV_CASTER, EFV_TARGET
} xfCosmetic_t;

static xfShown_t			shown[MAX_SHOWN];
static xfCosmetic_t			cosmetic[MAX_COSMETIC];
static int					frame;
static qboolean				loaded, on, dirty;		// the files are read; the server has the powers on; look at both again
static float				cooldownScale, costScale;
static int					globalMs;				// after any power until the next one
static char					rules[4][MAX_STRING_CHARS];	// what the powers were read from
static expForceCooldowns_t	cooldowns;				// of the player this client looks through, as far as it can tell
static int					cooldownsOf;
static int					selected;				// 0 = none
static char					selectedName[EXPFORCE_ID];	// the server's numbers change with its profile, its names do not
static int					effects[MAX_EXPFORCE_VISUALS][EFV_NUM], fallbacks[MAX_EXPFORCE_VISUALS][EFV_NUM];	// -1 = not asked yet

static void StopAll( void )
{
	int i, k;

	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		for ( k = 0; k < EFV_NUM; k++ )
		{
			CG_SwtorFx_Stop( shown[i].fx[k] );
		}
	}
	for ( i = 0; i < MAX_COSMETIC; i++ )
	{
		CG_SwtorFx_Stop( cosmetic[i].fx[0] );
		CG_SwtorFx_Stop( cosmetic[i].fx[1] );
	}
}

/* where a power stands in the selection, -1 = it cannot be chosen */
static int Order( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	return d && ( d->users & EFU_PLAYER ) && d->kind != EFK_CINEMATIC ? d->wheel * 1000 + net : -1;
}

/*
	the powers of this server
*/
static void Load( void )
{
	const char	*info = CG_ConfigString( CS_NICJK_EXPFORCE );
	int			version = 0, mode = 0, count = 0, i;
	unsigned	hash = 0;
	char		profile[EXPFORCE_ID] = "default", now[4][MAX_STRING_CHARS];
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
	if ( !on && !cg_swtorForceVisuals.integer )
	{
		return;
	}
	StopAll();
	CG_ExpForceReset();
	BG_ExpForce_LoadFiles();
	BG_ExpForce_Activate( mode, profile );
	memset( effects, -1, sizeof( effects ) );
	memset( fallbacks, -1, sizeof( fallbacks ) );
	loaded = qtrue;
	if ( on )
	{
		const int unknown = BG_ExpForce_ReadList( CG_ConfigString( CS_NICJK_EXPFORCE + 1 ), CG_ConfigString( CS_NICJK_EXPFORCE + 2 ),
			CG_ConfigString( CS_NICJK_EXPFORCE + 3 ) );
		if ( unknown || BG_ExpForce_Hash() != hash )
		{
			trap->Print( S_COLOR_YELLOW "This server's expanded Force powers differ from the files here (%d unknown): times and looks may not be right\n", unknown );
		}
		selected = BG_ExpForce_NetByName( selectedName );
		if ( Order( selected ) < 0 )
		{
			selected = 0;
		}
	}
}

void CG_ExpForceInit( void )
{
	memset( shown, 0, sizeof( shown ) );
	memset( cosmetic, 0, sizeof( cosmetic ) );
	loaded = qfalse;
	selected = 0;
	selectedName[0] = 0;
	Load();
}

void CG_ExpForceChanged( void )
{
	dirty = qtrue;
}

/* an effect of a visual, 0 = not installed */
static int Effect( const expForceVisual_t *v, int slot )
{
	int *fx = &effects[v - bgExpForceVisuals][slot];

	if ( *fx < 0 )
	{
		*fx = v->fx[slot][0] ? CG_SwtorFx_Register( v->fx[slot] ) : 0;
	}
	return *fx;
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

/* where a projectile is, and where it goes */
static void Path( const xfShown_t *s, vec3_t at, vec3_t end )
{
	const float	f = s->length > 0 ? Com_Clamp( 0, 1, (float)( cg.time - s->time ) / s->length ) : 1;
	int			i;

	if ( There( s->target ) )
	{
		Chest( s->target, end );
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

/*
	one cast
*/
static void Play( xfShown_t *s, int slot, const swfxAnchor_t *caster, const swfxAnchor_t *target, int time, const vec3_t at, const vec3_t dir )
{
	const int fx = Effect( s->vis, slot );

	s->done[slot] = qtrue;
	if ( fx )
	{
		s->fx[slot] = CG_SwtorFx_Play( fx, caster, target, time, s->seed );
	}
	else if ( slot == EFV_IMPACT && s->fx[EFV_PROJECTILE] && !s->vis->hostMoves )
	{	// it flew by itself and brings an impact of its own: nothing to stand in for
		return;
	}
	else if ( Fallback( s->vis, slot ) && slot != EFV_PROJECTILE )
	{
		vec3_t org, way;
		VectorCopy( at, org );
		VectorCopy( dir, way );
		trap->FX_PlayEffectID( Fallback( s->vis, slot ), org, way, -1, -1, qfalse );
	}
}

static void Stop( xfShown_t *s, int slot )
{
	if ( s->fx[slot] )
	{
		CG_SwtorFx_Stop( s->fx[slot] );
		s->fx[slot] = 0;
	}
}

static void NewState( xfShown_t *s, const entityState_t *es )
{
	const expForceDef_t *d = BG_ExpForce_Net( s->net );

	s->state = (expForceState_t)es->eventParm;
	s->caster = es->clientNum;
	s->target = es->otherEntityNum2;
	s->time = es->pos.trTime;
	s->length = es->pos.trDuration;
	VectorCopy( es->pos.trBase, s->from );
	if ( s->state == EFS_TRAVEL )
	{	// (kept for the impact, which comes from there)
		VectorCopy( es->pos.trDelta, s->delta );
	}
	if ( !s->start )
	{
		s->start = s->time;
	}
	if ( s->caster == cg.snap->ps.clientNum && d && s->state >= EFS_CHANNEL && s->state <= EFS_HIT && !s->counted )
	{	// the cooldown runs from the effect on; the server's own count is what decides
		s->counted = qtrue;
		BG_ExpForce_SetCooldown( &cooldowns, s->net, s->time, BG_ExpForce_Scale( d->cooldownMs, cooldownScale ) );
		BG_ExpForce_SetGlobal( &cooldowns, s->time, BG_ExpForce_Scale( Q_max( globalMs, d->globalMs ), cooldownScale ) );
	}
}

/* what the state asks for, in every frame */
static void Show( xfShown_t *s )
{
	const expForceDef_t	*d = BG_ExpForce_Net( s->net );
	swfxAnchor_t		caster, target;
	vec3_t				at, end, dir, up = { 0, 0, 1 };
	const int			age = cg.time - s->start;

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
	switch ( s->state )
	{
	case EFS_CAST:
	case EFS_CHANNEL:
		if ( There( s->target ) )
		{
			AtEntity( &target, s->target );
		}
		else
		{
			vec3_t forward;
			AngleVectors( s->angles, forward, NULL, NULL );
			VectorMA( s->from, 256, forward, end );
			AtPoint( &target, end, s->angles );
		}
		if ( !s->done[EFV_CASTER] && age >= s->vis->delay[EFV_CASTER] && There( s->caster ) )
		{
			Chest( s->caster, at );
			Play( s, EFV_CASTER, &caster, &target, s->start + s->vis->delay[EFV_CASTER], at, up );
		}
		if ( s->state == EFS_CHANNEL && !s->done[EFV_TARGET] && cg.time - s->time >= s->vis->delay[EFV_TARGET] && There( s->target ) )
		{
			Chest( s->target, at );
			Play( s, EFV_TARGET, &target, &target, s->time + s->vis->delay[EFV_TARGET], at, up );
		}
		break;
	case EFS_TRAVEL:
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
		if ( !s->done[EFV_PROJECTILE] )
		{
			Play( s, EFV_PROJECTILE, &caster, &target, s->time, at, dir );
		}
		else if ( s->vis->hostMoves && s->fx[EFV_PROJECTILE] )
		{
			CG_SwtorFx_Move( s->fx[EFV_PROJECTILE], qfalse, &caster );
		}
		if ( !s->fx[EFV_PROJECTILE] && Fallback( s->vis, EFV_PROJECTILE ) && cg.time >= s->nextShot && cg.time < s->time + s->length )
		{	// as the game's own missiles: started again and again along the way
			s->nextShot = cg.time + 16;
			trap->FX_PlayEffectID( Fallback( s->vis, EFV_PROJECTILE ), at, dir, -1, -1, qfalse );
		}
		break;
	case EFS_HIT:
	case EFS_GONE:
		if ( s->stopAt )
		{
			break;
		}
		// one that flies by itself may still be a frame away: it ends with its own impact
		s->stopAt = cg.time + ( s->state == EFS_HIT ? STALE : 0 ) + 1;
		Stop( s, EFV_CASTER );
		Stop( s, EFV_TARGET );
		if ( s->state == EFS_HIT && !There( s->target ) )
		{	// a wall: that is where it ends now, with its own impact
			AtPoint( &target, s->from, s->angles );
			CG_SwtorFx_Move( s->fx[EFV_PROJECTILE], qtrue, &target );
		}
		if ( s->state == EFS_GONE || s->vis->hostMoves )
		{
			Stop( s, EFV_PROJECTILE );
		}
		if ( cg.time - s->time > STALE )
		{
			break;
		}
		if ( s->state == EFS_HIT )
		{
			VectorScale( s->delta, -1, dir );
			if ( VectorNormalize( dir ) < 0.5f )
			{
				VectorCopy( up, dir );
			}
			if ( There( s->target ) )
			{
				AtEntity( &target, s->target );
				Chest( s->target, at );
			}
			else
			{
				VectorCopy( s->from, at );
			}
			Play( s, EFV_IMPACT, &target, &target, s->time, at, dir );
			if ( There( s->target ) )
			{
				Play( s, EFV_TARGET, &target, &target, s->time + s->vis->delay[EFV_TARGET], at, dir );
			}
		}
		else if ( s->done[EFV_CASTER] && There( s->caster ) )
		{
			Chest( s->caster, at );
			Play( s, EFV_END, &caster, NULL, s->time, at, up );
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
	int					i;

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
		VectorCopy( es->apos.trBase, s->angles );
	}
	s->frame = frame;
	if ( s->state != (expForceState_t)es->eventParm || s->time != es->pos.trTime )
	{
		NewState( s, es );
	}
}

/*
	the look of the game's own lightning and drain
*/
static qboolean CosmeticFor( const centity_t *cent, const expForceVisual_t *v )
{
	xfCosmetic_t	*c = NULL;
	int				i;

	for ( i = 0; i < MAX_COSMETIC; i++ )
	{
		if ( cosmetic[i].vis && cosmetic[i].entity == cent->currentState.number && cosmetic[i].vis == v )
		{
			c = &cosmetic[i];
			break;
		}
		if ( !cosmetic[i].vis )
		{
			c = &cosmetic[i];
		}
	}
	if ( !c )
	{
		return qfalse;
	}
	if ( !c->vis )
	{
		memset( c, 0, sizeof( *c ) );
		c->vis = v;
		c->entity = cent->currentState.number;
		c->start = cg.time;
	}
	c->frame = frame;
	return qtrue;
}

static void ShowCosmetic( xfCosmetic_t *c )
{
	const centity_t	*cent = &cg_entities[c->entity];
	swfxAnchor_t	caster, target;
	vec3_t			from, forward, end;
	trace_t			tr;
	int				i;

	if ( c->frame != frame )
	{
		for ( i = 0; i < 2; i++ )
		{
			CG_SwtorFx_Stop( c->fx[i] );
		}
		c->vis = NULL;
		return;
	}
	// the game's lightning has no target, it goes where he looks: the same line, for the look only
	AngleVectors( c->entity == cg.snap->ps.clientNum ? cg.predictedPlayerState.viewangles : cent->lerpAngles, forward, NULL, NULL );
	VectorCopy( cent->lerpOrigin, from );
	from[2] += 24;
	VectorMA( from, 2048, forward, end );
	CG_Trace( &tr, from, NULL, NULL, end, c->entity, MASK_SHOT );
	AtEntity( &caster, c->entity );
	if ( tr.entityNum < ENTITYNUM_WORLD && ( cg_entities[tr.entityNum].currentState.eType == ET_PLAYER || cg_entities[tr.entityNum].currentState.eType == ET_NPC ) )
	{
		AtEntity( &target, tr.entityNum );
	}
	else
	{
		vec3_t angles;
		vectoangles( forward, angles );
		AtPoint( &target, tr.endpos, angles );
	}
	if ( !c->fx[0] )
	{
		c->fx[0] = CG_SwtorFx_Play( Effect( c->vis, EFV_CASTER ), &caster, &target, c->start, c->start );
	}
	else
	{
		CG_SwtorFx_Move( c->fx[0], qtrue, &target );
	}
	if ( target.entity < 0 )
	{
		CG_SwtorFx_Stop( c->fx[1] );
		c->fx[1] = 0;
	}
	else if ( !c->fx[1] && Effect( c->vis, EFV_TARGET ) )
	{
		c->fx[1] = CG_SwtorFx_Play( Effect( c->vis, EFV_TARGET ), &target, &target, cg.time, c->start );
	}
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
	for ( i = 0; on && i < cg.snap->numEntities; i++ )
	{	// (looked up here: he is drawn before the entity of his cast)
		const entityState_t	*c = &cg.snap->entities[i];
		if ( c->eType == ET_INVISIBLE && c->modelindex2 == EXPFORCE_CARRIER && c->clientNum == es->number && c->eventParm == EFS_CHANNEL )
		{
			const expForceDef_t		*d = BG_ExpForce_Net( c->weapon );
			const expForceVisual_t	*v = d ? BG_ExpForce_Visual( d->visual ) : NULL;
			return v && Effect( v, EFV_CASTER ) ? qfalse : qtrue;
		}
	}
	if ( cg_swtorForceVisuals.integer && !( cgs.serverMod == SVMOD_JAPLUS && ( es->eFlags & EF_JAPLUS_FLAMETHROWER ) ) )
	{
		const expForceVisual_t *v;
		if ( !loaded )
		{
			dirty = qtrue;
			return qtrue;
		}
		v = BG_ExpForce_Visual( BG_ExpForce_Cosmetic( cg_swtorForceVisuals.integer == 2 ? "custom" : "default",
			es->activeForcePass > FORCE_LEVEL_3 ? EFC_DRAIN : EFC_LIGHTNING ) );
		if ( v && Effect( v, EFV_CASTER ) )
		{
			return CosmeticFor( cent, v ) ? qfalse : qtrue;
		}
	}
	return qtrue;
}

/*
	every frame, after the entities
*/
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
		memset( &cooldowns, 0, sizeof( cooldowns ) );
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
		if ( !s->gone )
		{
			Show( s );
		}
		if ( s->stopAt && cg.time >= s->stopAt && s->gone )
		{
			for ( k = 0; k < EFV_NUM; k++ )
			{
				if ( k != EFV_IMPACT && k != EFV_END )
				{	// (these two end by themselves)
					Stop( s, k );
				}
			}
			s->used = qfalse;
		}
	}
	for ( i = 0; i < MAX_COSMETIC; i++ )
	{
		if ( cosmetic[i].vis )
		{
			ShowCosmetic( &cosmetic[i] );
		}
	}
	frame++;
}

/* map_restart: the effects are gone already (CG_SwtorFx_Reset) */
void CG_ExpForceReset( void )
{
	memset( shown, 0, sizeof( shown ) );
	memset( cosmetic, 0, sizeof( cosmetic ) );
	memset( &cooldowns, 0, sizeof( cooldowns ) );
}

/*
	the selection and its line on the screen
*/
static void Select( int way )
{
	int net, best = 0, first = 0;

	if ( !on )
	{
		trap->Print( "This server has no expanded Force powers\n" );
		return;
	}
	for ( net = 1; net <= BG_ExpForce_Count(); net++ )
	{
		const int o = Order( net );
		if ( o < 0 )
		{
			continue;
		}
		if ( !first || ( o - Order( first ) ) * way < 0 )
		{	// where it begins again
			first = net;
		}
		if ( selected && ( o - Order( selected ) ) * way > 0 && ( !best || ( o - Order( best ) ) * way < 0 ) )
		{
			best = net;
		}
	}
	selected = best ? best : first;
	Q_strncpyz( selectedName, BG_ExpForce_NetName( selected ), sizeof( selectedName ) );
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

void CG_DrawExpandedForce( void )
{
	const expForceDef_t	*d = BG_ExpForce_Net( selected );
	vec4_t				back = { 0, 0, 0, 0.4f }, bar = { 0.75f, 0.35f, 0.95f, 0.8f }, wait = { 0.6f, 0.6f, 0.6f, 1 }, ready = { 1, 1, 1, 1 };
	char				text[EXPFORCE_ID + 16];
	int					i, left;

	if ( !on || !cg_expandedForceHud.integer || !cg.snap || cg.snap->ps.stats[STAT_HEALTH] <= 0 )
	{
		return;
	}
	for ( i = 0; i < MAX_SHOWN; i++ )
	{
		const xfShown_t *s = &shown[i];
		if ( s->used && !s->gone && s->caster == cg.snap->ps.clientNum && ( s->state == EFS_CAST || s->state == EFS_CHANNEL ) && s->length > 0 )
		{
			const float f = Com_Clamp( 0, 1, (float)( cg.time - s->time ) / s->length );
			CG_FillRect( 260, 412, 120, 5, back );
			CG_FillRect( 260, 412, 120 * ( s->state == EFS_CHANNEL ? 1 - f : f ), 5, bar );
			d = BG_ExpForce_Net( s->net );
			break;
		}
	}
	if ( !d )
	{
		return;
	}
	left = BG_ExpForce_CooldownLeft( &cooldowns, BG_ExpForce_NetByName( d->id ), cg.time );
	Com_sprintf( text, sizeof( text ), left > 0 ? "%s  %.1f" : "%s", d->name, left * 0.001f );
	CG_Text_Paint( 320 - CG_Text_Width( text, 0.5f, FONT_SMALL ) * 0.5f, 398, 0.5f, left > 0 ? wait : ready, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
}
