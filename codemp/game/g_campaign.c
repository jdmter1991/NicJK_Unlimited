/*
===========================================================================
NicJK - the Campaign game mode (gametype 5, GT_SINGLE_PLAYER): the SP campaigns played in the MP engine.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

Plan and status: docs/SP_CAMPAIGN_GAMETYPE.md. Behaviour follows the original SP game code (OpenJK code/game);
co-op ideas follow OpenJediProject (GPLv2).
===========================================================================
*/

#include "g_local.h"

static vec3_t playerMins = { -15, -15, DEFAULT_MINS_2 };	// the player box (as g_client.c)
static vec3_t playerMaxs = { 15, 15, DEFAULT_MAXS_2 };
qboolean SpotWouldTelefrag3( vec3_t spot );	// g_client.c
void LogExit( const char *string );				// g_main.c

static qboolean campaignCheckpoint;
static vec3_t campaignCheckpointOrigin;
static float campaignCheckpointYaw;
static char campaignSpawnTarget[MAX_QPATH];
static qboolean Campaign_Checkpoint( vec3_t origin, vec3_t angles );
static int campaignScriptPlayer;		// SP's level.spawntarget: where the previous map's level change sends us
static int campaignSpotFired[MAX_GENTITIES / 32 + 1];	// spawn points whose targets have fired (once per map, as in SP)

/*
==================
G_CampaignInit

From G_InitGame, before the entities spawn.
==================
*/
void G_CampaignInit( void ) {
	memset( campaignSpotFired, 0, sizeof( campaignSpotFired ) );
	campaignCheckpoint = qfalse;
	campaignScriptPlayer = -1;
	campaignSpawnTarget[0] = 0;
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	trap->Cvar_VariableStringBuffer( "g_campaignSpawnTarget", campaignSpawnTarget, sizeof( campaignSpawnTarget ) );
	trap->Cvar_Set( "g_campaignSpawnTarget", "" );	// it belongs to this map load only
	if ( campaignSpawnTarget[0] ) {
		Com_Printf( "Campaign: arriving at spawn target \"%s\"\n", campaignSpawnTarget );
	}
}

// SP spawnflags 2 on a start: drop the player to the floor under it
static void Campaign_DropToFloor( vec3_t origin ) {
	trace_t tr;
	vec3_t end;
	VectorCopy( origin, end );
	end[2] = MIN_WORLD_COORD;
	trap->Trace( &tr, origin, playerMins, playerMaxs, end, ENTITYNUM_NONE, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( tr.fraction < 1.0f && !tr.allsolid && !tr.startsolid ) {
		VectorCopy( tr.endpos, origin );
	}
}

// a free standing place for one more player at or beside the start (co-op: nobody spawns inside another player)
static qboolean Campaign_FreeSpot( const vec3_t center, vec3_t out ) {
	static const float rings[] = { 0.0f, 48.0f, 96.0f, 144.0f };
	for ( int r = 0; r < (int)ARRAY_LEN( rings ); r++ ) {
		const int steps = r ? 8 : 1;
		for ( int i = 0; i < steps; i++ ) {
			const float a = ( 2.0f * M_PI * i ) / steps;
			vec3_t p;
			trace_t tr;
			VectorSet( p, center[0] + cosf( a ) * rings[r], center[1] + sinf( a ) * rings[r], center[2] );
			if ( r ) {
				// reachable from the start, and room for a player
				trap->Trace( &tr, center, playerMins, playerMaxs, p, ENTITYNUM_NONE, MASK_PLAYERSOLID, qfalse, 0, 0 );
				if ( tr.fraction < 1.0f || tr.startsolid ) {
					continue;
				}
			}
			if ( !SpotWouldTelefrag3( p ) ) {
				VectorCopy( p, out );
				return qtrue;
			}
		}
	}
	VectorCopy( center, out );
	return qfalse;
}

/*
==================
G_CampaignSelectSpawnPoint

SP's SelectSpawnPoint: the spawn target if the level change named one (any entity with that targetname, as in SP),
otherwise a player start of the map - one without a targetname first, since named starts belong to transitions.
==================
*/
gentity_t *G_CampaignSelectSpawnPoint( gentity_t *ent, vec3_t origin, vec3_t angles ) {
	gentity_t *spot = NULL;
	(void)ent;

	// a checkpoint on this map comes first
	if ( Campaign_Checkpoint( origin, angles ) ) {
		for ( gentity_t *s = NULL; ( s = G_Find( s, FOFS( classname ), "info_player_deathmatch" ) ) != NULL; ) {
			return s;	// any start: its targets have fired already (G_CampaignShouldFireSpawnTargets)
		}
	}

	if ( campaignSpawnTarget[0] ) {
		spot = G_Find( NULL, FOFS( targetname ), campaignSpawnTarget );
		if ( !spot ) {
			Com_Printf( S_COLOR_YELLOW "Campaign: spawn target \"%s\" not found, using the map start\n", campaignSpawnTarget );
		}
	}
	if ( !spot ) {
		gentity_t *named = NULL;
		for ( gentity_t *s = NULL; ( s = G_Find( s, FOFS( classname ), "info_player_deathmatch" ) ) != NULL; ) {
			if ( !s->targetname || !s->targetname[0] ) {
				spot = s;
				break;
			}
			if ( !named ) {
				named = s;
			}
		}
		if ( !spot ) {
			spot = named;
		}
	}
	if ( !spot ) {
		trap->Error( ERR_DROP, "Campaign: this map has no player start" );
		return NULL;
	}

	vec3_t start;
	VectorCopy( spot->s.origin, start );
	if ( spot->spawnflags & 2 ) {
		Campaign_DropToFloor( start );
	}
	Campaign_FreeSpot( start, origin );
	VectorCopy( spot->s.angles, angles );
	return spot;
}

/*
==================
G_CampaignShouldFireSpawnTargets

In SP a start's targets fire when the player arrives on the map - once. In co-op the later players must not fire
the intro scripts again.
==================
*/
qboolean G_CampaignShouldFireSpawnTargets( gentity_t *spot ) {
	const int n = spot - g_entities;
	if ( n < 0 || n >= MAX_GENTITIES ) {
		return qfalse;
	}
	if ( campaignSpotFired[n >> 5] & ( 1 << ( n & 31 ) ) ) {
		return qfalse;
	}
	campaignSpotFired[n >> 5] |= 1 << ( n & 31 );
	return qtrue;
}

/*
==================
G_CampaignChangeMap

SP's G_ChangeMap for the campaign: "+menu" opens a menu instead (mission select / briefing, step 3), "disconnect"
ends the campaign, otherwise the next map loads in the same game mode and the players arrive at its spawn target.
Hubs and the players' carried state follow in step 3 (docs/SP_CAMPAIGN_GAMETYPE.md).
==================
*/
void G_CampaignChangeMap( const char *mapname, const char *spawntarget, qboolean hub ) {
	(void)hub;
	if ( !mapname || !mapname[0] ) {
		return;
	}
	if ( !Q_stricmp( mapname, "disconnect" ) ) {
		LogExit( "Campaign complete." );
		return;
	}
	if ( mapname[0] == '+' ) {
		// the SP menu (ingame mission select, briefing): step 3 opens it on the clients
		Com_Printf( "Campaign: menu \"%s\" requested (not yet supported)\n", mapname + 1 );
		return;
	}
	trap->Cvar_Set( "g_campaignSpawnTarget", spawntarget ? spawntarget : "" );
	trap->SendConsoleCommand( EXEC_APPEND, va( "%s %s\n", sv_cheats.integer ? "devmap" : "map", mapname ) );
}

/*
==============================================================================
checkpoints (step 2): SP's target_autosave saves the game; in the campaign it is a checkpoint - dead players come back
there instead of at the map start (the OJP design; spawnflag 1 also brings the other living players there)
==============================================================================
*/
static void target_autosave_use( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	(void)other;
	G_ActivateBehavior( self, BSET_USE );
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	if ( activator && activator->NPC ) {
		return;		// NPCs walking through a trigger do not move the checkpoint
	}
	if ( activator && activator->client ) {
		VectorCopy( activator->client->ps.origin, campaignCheckpointOrigin );
		campaignCheckpointYaw = activator->client->ps.viewangles[YAW];
	} else {
		VectorCopy( self->s.origin, campaignCheckpointOrigin );
		campaignCheckpointYaw = self->s.angles[YAW];
	}
	campaignCheckpoint = qtrue;
	trap->SendServerCommand( -1, "cps \"SP_INGAME_CHECKPOINT\"" );

	if ( self->spawnflags & 1 ) {
		// bring the others along, so scripted paths ahead are not blocked for them
		for ( int i = 0; i < level.maxclients; i++ ) {
			gentity_t *player = &g_entities[i];
			vec3_t spot, angles;
			if ( !player->inuse || !player->client || player->client->pers.connected != CON_CONNECTED
				|| player->client->sess.sessionTeam == TEAM_SPECTATOR || player->health <= 0 || player == activator ) {
				continue;
			}
			if ( Campaign_FreeSpot( campaignCheckpointOrigin, spot ) ) {
				VectorSet( angles, 0, campaignCheckpointYaw, 0 );
				TeleportPlayer( player, spot, angles, 0 );	// 0: no exit velocity
			}
		}
	}
}

/*QUAKED target_autosave (1 0 0) (-4 -4 -4) (4 4 4) TELEPORT_ALL
Campaign: a checkpoint - dead players respawn where the activator stood. Other game modes: nothing.
TELEPORT_ALL - also brings the other living players to it
*/
void SP_target_autosave( gentity_t *self ) {
	G_SetOrigin( self, self->s.origin );
	self->use = target_autosave_use;
}

// the checkpoint, if one was reached on this map
static qboolean Campaign_Checkpoint( vec3_t origin, vec3_t angles ) {
	if ( !campaignCheckpoint ) {
		return qfalse;
	}
	Campaign_FreeSpot( campaignCheckpointOrigin, origin );
	VectorSet( angles, 0, campaignCheckpointYaw, 0 );
	return qtrue;
}

/*
==============================================================================
target_secret: SP's "you found a secret" (the mission statistics follow in step 7)
==============================================================================
*/
static void target_secret_use( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	(void)other;
	G_Sound( ( activator && activator->client ) ? activator : self, CHAN_AUTO, self->noise_index );
	trap->SendServerCommand( ( activator && activator->client ) ? activator->s.number : -1, "cps \"SP_INGAME_SECRET_AREA\"" );
}

/*QUAKED target_secret (1 0 1) (-4 -4 -4) (4 4 4)
You found a Secret!
"count" - how many secrets on this level, if more than one on a level, be sure they all have the same count!
*/
void SP_target_secret( gentity_t *self ) {
	G_SetOrigin( self, self->s.origin );
	self->use = target_secret_use;
	self->noise_index = G_SoundIndex( "sound/interface/secret_area" );
}

/*
==============================================================================
the script "player" (step 2): SP's player entity has targetname / script_targetname "player", which the map scripts
affect(). In the campaign that is one of the players - the lowest-numbered one in the game; the name moves only when
that player leaves or spectates (a move mid-script would cut the script off).
==============================================================================
*/
static qboolean Campaign_CanBeScriptPlayer( gentity_t *ent ) {
	return ( ent->inuse && ent->client && ent->client->pers.connected == CON_CONNECTED
		&& ent->client->sess.sessionTeam != TEAM_SPECTATOR ) ? qtrue : qfalse;
}

static void Campaign_SetScriptName( gentity_t *ent, char *name ) {
	trap->ICARUS_FreeEnt( (sharedEntity_t *)ent );
	ent->targetname = ent->script_targetname = name;
	trap->ICARUS_InitEnt( (sharedEntity_t *)ent );
}

void G_CampaignUpdateScriptPlayer( void ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	if ( campaignScriptPlayer >= 0 && Campaign_CanBeScriptPlayer( &g_entities[campaignScriptPlayer] ) ) {
		return;
	}
	if ( campaignScriptPlayer >= 0 && g_entities[campaignScriptPlayer].inuse ) {
		Campaign_SetScriptName( &g_entities[campaignScriptPlayer], NULL );
	}
	campaignScriptPlayer = -1;
	for ( int i = 0; i < level.maxclients; i++ ) {
		if ( Campaign_CanBeScriptPlayer( &g_entities[i] ) ) {
			campaignScriptPlayer = i;
			Campaign_SetScriptName( &g_entities[i], "player" );
			return;
		}
	}
}

// the client that is the script "player" now (-1: none)
int G_CampaignScriptPlayer( void ) {
	return campaignScriptPlayer;
}
