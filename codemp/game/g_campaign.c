/*
===========================================================================
NicJK - the Campaign game mode (gametype 5, GT_SINGLE_PLAYER): the SP campaigns played in the MP engine.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

Plan and status: docs/SP_CAMPAIGN_GAMETYPE.md. Behaviour follows the original SP game code (OpenJK code/game);
co-op ideas follow OpenJediProject (GPLv2).
===========================================================================
*/

#include "g_local.h"
#include "bg_campaign.h"
#include "bg_campaign_maps.h"
#include "bg_campaign_save.h"
extern qboolean WP_SaberStyleValidForSaber( saberInfo_t *, saberInfo_t *, int, int );
#include "bg_local.h"

static vec3_t playerMins = { -15, -15, DEFAULT_MINS_2 };	// the player box (as g_client.c)
static vec3_t playerMaxs = { 15, 15, DEFAULT_MAXS_2 };
void LogExit( const char *string );				// g_main.c
void G_DebugPrint( int printLevel, const char *format, ... );	// g_ICARUScb.c

// Reserve the last start used by each active party member even if
// they have already walked away when the next connection finishes.
static vec3_t campaignStarts[MAX_CLIENTS];
static qboolean campaignCheckpoint;
static qboolean campaignAutoSave;
static int campaignArrivalTier;
static char campaignArrivalMissions[MAX_STRING_CHARS];
static vec3_t campaignCheckpointOrigin;
static float campaignCheckpointYaw;
static char campaignSpawnTarget[MAX_QPATH];
static qboolean Campaign_Checkpoint( vec3_t origin, vec3_t angles );
static int campaignScriptPlayer;
// World progress belongs to the party. A death or handoff must not strand a key.
static char campaignKeys[16][MAX_QPATH];		// SP's level.spawntarget: where the previous map's level change sends us
static int campaignSpotFired[MAX_ENTITIESTOTAL / 32 + 1];	// (starts are logical entities: numbers past MAX_GENTITIES)	// spawn points whose targets have fired (once per map, as in SP)
static void Campaign_UIInit( void );
static void Campaign_UIFrame( void );
static void Campaign_SaveLightSide( void );
static void Campaign_SaveInit( qboolean transition );
static void Campaign_MenuOpen( const char *menu );
static void Campaign_MenuReset( void );
static void Campaign_MenuInfo( char *info );
static void Campaign_MenuForget( int n );
static void Campaign_Transition( const char *mapname, const char *spawntarget, qboolean menuSteps );
static qboolean campaignLeaving;	// the level change is on its way (a second one is ignored)
static void Campaign_SnapshotAll( void );
static void Campaign_SaveRestoreArrival( void );
static void Campaign_SaveFrame( void );

static qboolean campaignAcademy;

qboolean G_CampaignIsAcademy( void ) {
	return campaignAcademy;
}

/*
==================
G_CampaignInit

From G_InitGame, before the entities spawn.
==================
*/
void G_CampaignInit( void ) {
	char name[MAX_QPATH] = { 0 };
	if ( level.gametype == GT_SINGLE_PLAYER ) trap->Cvar_VariableStringBuffer( "mapname", name, sizeof( name ) );
	campaignAcademy = BG_ConfigureCampaignAmmo( level.gametype, name );
	Campaign_MenuReset();
	memset( campaignKeys, 0, sizeof( campaignKeys ) );
	memset( campaignSpotFired, 0, sizeof( campaignSpotFired ) );
	memset( campaignStarts, 0, sizeof( campaignStarts ) );
	campaignCheckpoint = qfalse;
	campaignScriptPlayer = -1;
	campaignSpawnTarget[0] = 0;
	campaignLeaving = qfalse;
	trap->Cvar_Set( "g_campaignEntry", "" );
	campaignAutoSave = trap->Cvar_VariableIntegerValue( "g_campaignAutoSavePending" ) != 0;
	trap->Cvar_Set( "g_campaignAutoSavePending", "" );
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	{
		// SP's maptransition / loadtransition carry the players over; a plain "map" starts the campaign afresh
		// (SP's SV_Map_f clears playersave, tier_storyinfo and tiers_complete)
		const qboolean transition = trap->Cvar_VariableIntegerValue( "g_campaignTransition" ) ? qtrue : qfalse;
		trap->Cvar_Set( "g_campaignTransition", "" );
		if ( !transition ) {
			trap->Cvar_Set( "g_campaignPlayerModel", "" );
			trap->Cvar_Set( "g_campaignPlayerSaber1", "" );
			trap->Cvar_Set( "g_campaignPlayerSaber2", "" );
			trap->Cvar_Set( "tier_storyinfo", "0" );
			trap->Cvar_Set( "tiers_complete", "" );
		}
		campaignAutoSave = transition && campaignAutoSave;
		campaignArrivalTier = trap->Cvar_VariableIntegerValue( "tier_storyinfo" );
		trap->Cvar_VariableStringBuffer( "tiers_complete", campaignArrivalMissions, sizeof( campaignArrivalMissions ) );
		Campaign_SaveInit( transition );
	}
	trap->Cvar_VariableStringBuffer( "g_campaignSpawnTarget", campaignSpawnTarget, sizeof( campaignSpawnTarget ) );
	trap->Cvar_Set( "g_campaignSpawnTarget", "" );	// it belongs to this map load only
	if ( campaignSpawnTarget[0] ) {
		Com_Printf( "Campaign: arriving at spawn target \"%s\"\n", campaignSpawnTarget );
	}
	BG_LoadCampaignAnimations( level.rawmapname );
	Campaign_UIInit();	// SP's objectives (LIGHTSIDE_OBJ carried over from the previous map)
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

// Players parked by a script camera have no CONTENTS_BODY, but their
// positions are still reserved for when the camera releases them.
static qboolean Campaign_OtherPlayer( gentity_t *self, gentity_t *other ) {
	return other != self && other->inuse && other->client && other->client->pers.connected == CON_CONNECTED
		&& other->client->sess.sessionTeam != TEAM_SPECTATOR && other->health > 0;
}

static qboolean Campaign_Occupied( gentity_t *player, const vec3_t pos ) {
	for ( int i = 0; i < level.maxclients; i++ ) {
		gentity_t *other = &g_entities[i];
		if ( !Campaign_OtherPlayer( player, other ) )
			continue;
		int axis;
		for ( axis = 0; axis < 3; axis++ ) {
			const float d = pos[axis] - other->client->ps.origin[axis];
			if ( d + player->r.mins[axis] > other->r.maxs[axis] + 1 ||
				d + player->r.maxs[axis] < other->r.mins[axis] - 1 )
				break;
		}
		if ( axis == 3 )
			return qtrue;
	}
	return qfalse;
}

// Only additional players need a new floor. Walk out from the authored
// start with the actual hull, ignoring bodies on the route but not at rest.
static qboolean Campaign_FreeSpot( gentity_t *player, const vec3_t center, vec3_t out, int *ground ) {
	qboolean alternate = qfalse;
	vec3_t from, end, pos;
	trace_t tr;
	// Use as much step clearance as the ceiling permits. Starting
	// unconditionally one step higher embeds the hull in low passages.
	VectorCopy( center, end );
	end[2] += STEPSIZE;
	trap->Trace( &tr, center, player->r.mins, player->r.maxs, end, player->s.number,
		MASK_PLAYERSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
	if ( tr.startsolid || tr.allsolid ) {
		VectorCopy( end, from );
	} else {
		VectorCopy( tr.endpos, from );
	}
	for ( int ring = 1; ring <= 4; ring++ ) {
		const int count = 8 * ring;
		for ( int i = 0; i < count; i++ ) {
			// Try opposite sides first to spread arrivals around the start.
			const float a = M_PI * ( (i & 1) + 2.0f * (i / 2) / count );
			VectorSet( pos, center[0] + cosf( a ) * 64 * ring, center[1] + sinf( a ) * 64 * ring, from[2] );
			trap->Trace( &tr, from, player->r.mins, player->r.maxs, pos, player->s.number,
				MASK_PLAYERSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
			if ( tr.startsolid || tr.allsolid || tr.fraction < 1.0f )
				continue;
			VectorCopy( pos, end );
			end[2] = center[2] - (player->r.maxs[2] - player->r.mins[2]) - 9;
			trap->Trace( &tr, pos, player->r.mins, player->r.maxs, end, player->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
			if ( tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.plane.normal[2] < MIN_WALK_NORMAL ||
				(tr.contents & CONTENTS_BODY) || Campaign_Occupied( player, tr.endpos ) )
				continue;
			VectorCopy( tr.endpos, pos );
			pos[2] += player->r.mins[2] + 1;
			if ( trap->PointContents( pos, player->s.number ) & (CONTENTS_LAVA | CONTENTS_SLIME) )
				continue;
			if ( ground ) {
				// For initial spawns prefer a different part of the room.
				// Reuse a vacated position only if there is no other safe one.
				int j;
				for ( j = 0; j < level.maxclients; j++ ) {
					if ( Campaign_OtherPlayer( player, &g_entities[j] ) &&
						DistanceSquared( tr.endpos, campaignStarts[j] ) < 48 * 48 )
						break;
				}
				if ( j < level.maxclients ) {
					if ( !alternate ) {
						VectorCopy( tr.endpos, out );
						*ground = tr.entityNum;
						alternate = qtrue;
					}
					continue;
				}
				*ground = tr.entityNum;
			}
			VectorCopy( tr.endpos, out );
			return qtrue;
		}
	}
	return alternate;
}

void G_CampaignPlacePlayer( gentity_t *player ) {
	vec3_t spot;
	for ( int i = 0; i < level.maxclients; i++ ) {
		if ( !Campaign_OtherPlayer( player, &g_entities[i] ) )
			continue;
		if ( Campaign_FreeSpot( player, player->client->ps.origin, spot, &player->client->ps.groundEntityNum ) ) {
			G_SetOrigin( player, spot );
			VectorCopy( spot, player->client->ps.origin );
		} else if ( Campaign_Occupied( player, player->client->ps.origin ) ) {
			// A confined start has no room yet. Let the occupants walk
			// clear. G_KillBox already protects co-op players from telefrags.
			player->r.contents = 0;
			player->client->solidHack = level.time + 1500;
			Com_Printf( "Campaign: no open floor beside player start for %d\n", player->s.number );
		}
		break;
	}
	VectorCopy( player->client->ps.origin, campaignStarts[player->s.number] );
}

static void Campaign_BringPlayer( gentity_t *player, vec3_t pos, vec3_t angles ) {
	// MP's TeleportPlayer treats zero speed as a 400 unit launch.
	TeleportPlayer( player, pos, angles, 0 );
	VectorClear( player->client->ps.velocity );
	VectorClear( player->s.pos.trDelta );
	player->client->ps.pm_flags &= ~PMF_TIME_KNOCKBACK;
	player->client->ps.pm_time = 0;
	if ( developer.integer )
		trap->Print( "Campaign party %d: %.1f %.1f %.1f\n", player->s.number,
			player->client->ps.origin[0], player->client->ps.origin[1], player->client->ps.origin[2] );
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
	VectorCopy( start, origin );
	origin[2] += 9; // SP SelectSpawnPoint clearance before the initial ClientThink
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
	if ( n < 0 || n >= MAX_ENTITIESTOTAL ) {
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

SP's G_ChangeMap for the campaign: "+menu" opens SP's between-levels menu instead (Campaign_MenuOpen: mission
select, Force point, weapon select), "disconnect" ends the campaign, otherwise SP's maptransition: every player's
state is saved (SP's playersave) and the next map loads in the same game mode with the players at its spawn target.
SP's HUB flag (loadtransition) also saves the whole map to come back to it later - MP has no savegames, and no JA
map sets it, so a hub change is a plain transition here.
==================
*/
void G_CampaignChangeMap( const char *mapname, const char *spawntarget, qboolean hub ) {
	(void)hub;
	if ( !mapname || !mapname[0] || campaignLeaving ) {
		return;
	}
	if ( !Q_stricmp( mapname, "disconnect" ) ) {
		LogExit( "Campaign complete." );
		return;
	}
	if ( mapname[0] == '+' ) {
		Campaign_MenuOpen( mapname + 1 );	// SP's "uimenu <name>"
		return;
	}
	Campaign_Transition( mapname, spawntarget, qfalse );
}

/*
==================
G_CampaignLevelChangeSpawn / G_CampaignLevelChange

SP's target_level_change keys (g_target.cpp): "tier_storyinfo" (a number, or "++": one more than now) goes into the
cvar tier_storyinfo when the change is used - it decides what SP's mission select offers next - and a tier mission
(t1_ / t2_ / t3_) adds itself to tiers_complete (the missions SP's menus no longer offer). The tier victory or
story sound plays (spawnflag 2 NO_STORYSOUND: not the story one). "storyhead", "saber_menu" and "weapon_menu" go
into their cvars when the map loads, as in SP.
==================
*/
// the map's own name (the level's mapname field is "maps/<name>.bsp")
static const char *Campaign_MapName( void ) {
	static char name[MAX_QPATH];
	trap->Cvar_VariableStringBuffer( "mapname", name, sizeof( name ) );
	return name;
}

void G_CampaignLevelChangeSpawn( gentity_t *self ) {
	char *s;
	const char *mapname = Campaign_MapName();

	self->count = -1;
	self->noise_index = 0;
	if ( G_SpawnString( "tier_storyinfo", "", &s ) ) {
		if ( *s == '+' ) {
			self->noise_index = G_SoundIndex( va( "sound/chars/tiervictory/%s.mp3", mapname ) );
			self->count = trap->Cvar_VariableIntegerValue( "tier_storyinfo" ) + 1;
		} else {
			self->count = atoi( s );
			if ( !( self->spawnflags & 2 ) ) {
				self->noise_index = G_SoundIndex( va( "sound/chars/storyinfo/%d.mp3", self->count ) );
			}
		}
		if ( G_SpawnString( "storyhead", "", &s ) ) {
			trap->Cvar_Set( "storyhead", s );	// luke, kyle or prot
		} else {
			trap->Cvar_Set( "storyhead", mapname );
		}
	}
	if ( G_SpawnString( "saber_menu", "", &s ) ) {
		trap->Cvar_Set( "saber_menu", s );
	}
	if ( G_SpawnString( "weapon_menu", "1", &s ) ) {
		trap->Cvar_Set( "weapon_menu", s );	// which story mission SP's ingameWpnSelect starts
	} else {
		trap->Cvar_Set( "weapon_menu", "0" );
	}
}

void G_CampaignLevelChange( gentity_t *self ) {
	if ( campaignLeaving || G_CampaignMenuActive() ) {
		return;	// already on the way
	}
	if ( self->count >= 0 ) {
		const char *mapname = Campaign_MapName();
		trap->Cvar_Set( "tier_storyinfo", va( "%i", self->count ) );
		if ( ( mapname[0] == 't' || mapname[0] == 'T' ) && mapname[1] >= '1' && mapname[1] <= '3' && mapname[2] == '_' ) {
			char s[MAX_STRING_CHARS];
			trap->Cvar_VariableStringBuffer( "tiers_complete", s, sizeof( s ) );
			if ( !Q_stristr( s, mapname ) ) {
				trap->Cvar_Set( "tiers_complete", s[0] ? va( "%s %s", s, mapname ) : mapname );
			}
		}
		if ( self->noise_index ) {
			gentity_t *te = G_TempEntity( vec3_origin, EV_GLOBAL_SOUND );
			te->s.eventParm = self->noise_index;
			te->r.svFlags |= SVF_BROADCAST;
		}
	}
	G_CampaignChangeMap( self->message, self->target, ( self->spawnflags & 1 ) ? qtrue : qfalse );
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
	Campaign_SnapshotAll();	// SP's autosave: what a player who dies comes back with

	if ( self->spawnflags & 1 ) {
		// bring the others along, so scripted paths ahead are not blocked for them
		for ( int i = 0; i < level.maxclients; i++ ) {
			gentity_t *player = &g_entities[i];
			vec3_t spot, angles;
			if ( !player->inuse || !player->client || player->client->pers.connected != CON_CONNECTED
				|| player->client->sess.sessionTeam == TEAM_SPECTATOR || player->health <= 0 || player == activator ) {
				continue;
			}
			if ( Campaign_FreeSpot( player, campaignCheckpointOrigin, spot, NULL ) ) {
				VectorSet( angles, 0, campaignCheckpointYaw, 0 );
				Campaign_BringPlayer( player, spot, angles );
			}
		}
	}
}

// co-op: a script moved the script player (SET_ORIGIN) - SP has one player, so the others come along to free spots
// beside the destination, or they would be left behind a door the scene locks (vjun3's boss intro and its skip)
void G_CampaignBringOthers( gentity_t *leader, const vec3_t dest, float yaw ) {
	if ( level.gametype != GT_SINGLE_PLAYER || !leader || leader->s.number != campaignScriptPlayer ) {
		return;
	}
	for ( int i = 0; i < level.maxclients; i++ ) {
		gentity_t *player = &g_entities[i];
		vec3_t spot, angles;
		if ( !player->inuse || !player->client || player->client->pers.connected != CON_CONNECTED
			|| player->client->sess.sessionTeam == TEAM_SPECTATOR || player->health <= 0 || player == leader ) {
			continue;
		}
		if ( Campaign_FreeSpot( player, dest, spot, NULL ) ) {
			VectorSet( angles, 0, yaw, 0 );
			Campaign_BringPlayer( player, spot, angles );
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
	VectorCopy( campaignCheckpointOrigin, origin );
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

// Outcast addresses the live player as "kyle". In Academy that name
// belongs to a separate NPC, so only change the binding on stock JO maps.
qboolean G_CampaignIsOutcast( void ) {
	const char *map = Campaign_MapName();
	for ( int i = 0; i < ARRAY_LEN( outcastMaps ); ++i ) {
		if ( !Q_stricmp( map, outcastMaps[i].map ) )
			return qtrue;
	}
	return qfalse;
}

void G_CampaignUpdateScriptPlayer( void ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	Campaign_UIFrame();	// a failed mission restarts the level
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
			Campaign_SetScriptName( &g_entities[i], G_CampaignIsOutcast() ? "kyle" : "player" );
			return;
		}
	}
}

// the client that is the script "player" now (-1: none)
int G_CampaignScriptPlayer( void ) {
	return campaignScriptPlayer;
}

/*
==============================================================================
SP's campaign screens: the objectives (SP's Q3_SetObjective / objectives.h), the mission failed screen
(Q3_SetMissionFailed), the HUD switches, the script text colours and the end credits. The state belongs to the level
and is shared by every co-op player (SP kept it on the one player's session); it goes to the clients in
CS_CAMPAIGN_UI (bg_campaign.h), so late joiners get it too. cgame/cg_campaignui.c draws it.
==============================================================================
*/
#define CAMPAIGN_FAIL_HOLD	5000	// SP holds the screen at least 2 s (Q3_SetMissionFailed); 5 s here, as the map then restarts for everyone

#define CAMPAIGN_OBJ( n ) #n,
static const char *campaignObjectiveNames[CAMPAIGN_MAX_OBJECTIVES] = { CAMPAIGN_OBJECTIVES };
#undef CAMPAIGN_OBJ
#define CAMPAIGN_MF( n ) "MISSIONFAILED_" #n,
static const char *campaignMissionFailedNames[CAMPAIGN_MAX_MISSIONFAILED] = { CAMPAIGN_MISSIONFAILED };
#undef CAMPAIGN_MF
// SP's statusTextTable (Elite Force's texts; only these set SP's statusTextIndex)
static const char *campaignStatusTextNames[] = {
	"STAT_INSUBORDINATION", "STAT_YOUCAUSEDDEATHOFTEAMMATE", "STAT_DIDNTPROTECTTECH", "STAT_DIDNTPROTECT7OF9",
	"STAT_NOTSTEALTHYENOUGH", "STAT_STEALTHTACTICSNECESSARY", "STAT_WATCHYOURSTEP", "STAT_JUDGEMENTMUCHDESIRED"
};
// SP's SetTextColor names (anything else is white)
static const char *campaignColorNames[] = { "BLACK", "RED", "GREEN", "YELLOW", "BLUE", "CYAN", "MAGENTA", "WHITE" };
static const char *campaignTextColorKeys[CAMPAIGN_NUM_TEXTCOLORS] = { "cc", "tc", "sc" };

static struct {
	qboolean	display[CAMPAIGN_MAX_OBJECTIVES];	// SP's sess.mission_objectives
	int			status[CAMPAIGN_MAX_OBJECTIVES];
	int			updates;				// SP's missionInfo_Updated, counted
	qboolean	hudOff;					// SP's SET_HUD (cg_drawHUD 0)
	qboolean	interfaceOff;			// SP's SET_INTERFACE (cg_drawStatus 0)
	qboolean	failed;					// SP's cg.missionStatusShow
	int			statusTextIndex;		// SP's statusTextIndex: the mission failed reason
	int			restartTime;			// when the failed level starts again
	qboolean	restarting;
	int			statusDeadTime;			// SP's cg.missionStatusDeadTime
	const char	*textColor[CAMPAIGN_NUM_TEXTCOLORS];
	int			prisonersCur, prisonersMax;	// SP's ui_prisonerobj_currtotal / maxtotal
	char		arrivalLightSide[32];	// LIGHTSIDE_OBJ as the level started (a restart goes back to it)
} campaignUI;

static int Campaign_FindName( const char **names, int count, const char *name ) {	// SP's GetIDForString
	for ( int i = 0; i < count; i++ ) {
		if ( !Q_stricmp( names[i], name ) ) {
			return i;
		}
	}
	return -1;
}

// the state to the clients
static void Campaign_UISync( void ) {
	char info[MAX_INFO_STRING];
	char objs[CAMPAIGN_MAX_OBJECTIVES + 1];
	int last = -1;

	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	for ( int i = 0; i < CAMPAIGN_MAX_OBJECTIVES; i++ ) {
		objs[i] = (char)( '0' + ( campaignUI.display[i] ? 3 : 0 ) + campaignUI.status[i] );
		if ( objs[i] != '0' ) {
			last = i;
		}
	}
	objs[last + 1] = 0;

	info[0] = 0;
	if ( objs[0] ) {
		Info_SetValueForKey( info, "o", objs );
	}
	if ( campaignUI.updates ) {
		Info_SetValueForKey( info, "u", va( "%i", campaignUI.updates ) );
	}
	if ( campaignUI.hudOff ) {
		Info_SetValueForKey( info, "h", "0" );
	}
	if ( campaignUI.interfaceOff ) {
		Info_SetValueForKey( info, "i", "0" );
	}
	if ( campaignUI.failed ) {
		Info_SetValueForKey( info, "mf", va( "%i", campaignUI.statusTextIndex ) );
	}
	for ( int i = 0; i < CAMPAIGN_NUM_TEXTCOLORS; i++ ) {
		if ( campaignUI.textColor[i] ) {
			Info_SetValueForKey( info, campaignTextColorKeys[i], campaignUI.textColor[i] );
		}
	}
	if ( campaignUI.prisonersCur || campaignUI.prisonersMax ) {
		Info_SetValueForKey( info, "pc", va( "%i", campaignUI.prisonersCur ) );
		Info_SetValueForKey( info, "pm", va( "%i", campaignUI.prisonersMax ) );
	}
	Campaign_MenuInfo( info );
	trap->SetConfigstring( CS_CAMPAIGN_UI, info );
}

// G_CampaignInit: a new level - SP's G_ReadSessionData clears the objectives but LIGHTSIDE_OBJ, which crosses levels
static void Campaign_UIInit( void ) {
	char s[32];
	int display = 0, status = CAMPAIGN_OBJ_STAT_PENDING;

	memset( &campaignUI, 0, sizeof( campaignUI ) );
	campaignUI.statusTextIndex = -1;
	trap->Cvar_VariableStringBuffer( "g_campaignLightSide", s, sizeof( s ) );
	trap->Cvar_Set( "g_campaignLightSide", "" );	// it belongs to this map load only
	Q_strncpyz( campaignUI.arrivalLightSide, s, sizeof( campaignUI.arrivalLightSide ) );
	if ( s[0] && sscanf( s, "%i %i", &display, &status ) == 2 ) {
		campaignUI.display[CAMPAIGN_LIGHTSIDE_OBJ] = display ? qtrue : qfalse;
		campaignUI.status[CAMPAIGN_LIGHTSIDE_OBJ] = Com_Clampi( CAMPAIGN_OBJ_STAT_PENDING, CAMPAIGN_OBJ_STAT_FAILED, status );
	}
	Campaign_UISync();
}

// SP's G_WriteClientSessionData: "We're saving only one objective"
static void Campaign_SaveLightSide( void ) {
	trap->Cvar_Set( "g_campaignLightSide", va( "%i %i", campaignUI.display[CAMPAIGN_LIGHTSIDE_OBJ] ? 1 : 0,
		campaignUI.status[CAMPAIGN_LIGHTSIDE_OBJ] ) );
}

/*
==================
G_CampaignRestartLevel

The mission failed (or SP's SET_LOADGAME - MP has no savegames): the level starts again from where the players
arrived, with LIGHTSIDE_OBJ as it was then. The checkpoints and the objectives of the level start anew.
==================
*/
void G_CampaignRestartLevel( void ) {
	char mapname[MAX_QPATH];

	if ( level.gametype != GT_SINGLE_PLAYER || campaignUI.restarting ) {
		return;
	}
	trap->Cvar_VariableStringBuffer( "mapname", mapname, sizeof( mapname ) );
	if ( !mapname[0] ) {
		return;
	}
	campaignUI.restarting = qtrue;
	trap->Cvar_Set( "tier_storyinfo", va( "%i", campaignArrivalTier ) );
	trap->Cvar_Set( "tiers_complete", campaignArrivalMissions );
	Com_Printf( "Campaign: restarting %s\n", mapname );
	trap->Cvar_Set( "g_campaignSpawnTarget", campaignSpawnTarget );
	trap->Cvar_Set( "g_campaignLightSide", campaignUI.arrivalLightSide );
	Campaign_SaveRestoreArrival();	// every player as he arrived (SP reloads the level's first save)
	trap->Cvar_Set( "g_campaignTransition", "1" );
	campaignLeaving = qtrue;
	trap->SendConsoleCommand( EXEC_INSERT, va( "%s %s\n", sv_cheats.integer ? "devmap" : "map", mapname ) );	// next, before anything queued
}

static void Campaign_UIFrame( void ) {
	if ( campaignUI.failed && !campaignUI.restarting && level.time >= campaignUI.restartTime ) {
		G_CampaignRestartLevel();
	}
	Campaign_SaveFrame();	// the level start snapshots, and the menu between levels
}

// SP's missionInfo_Updated = qtrue: the "New Objective Information" flash
void G_CampaignObjectiveUpdated( void ) {
	campaignUI.updates++;
	Campaign_UISync();
}

// SP's G_CheckPlayerDarkSide applies at the moment of the choice and
// again when a client spawns. The campaign shares one objective across
// the party. Only NPC allegiance changes. Human session teams stay intact.
qboolean G_CampaignDarkSide( void ) {
	return campaignAcademy && campaignUI.status[CAMPAIGN_LIGHTSIDE_OBJ] == CAMPAIGN_OBJ_STAT_FAILED;
}

void G_CampaignUpdateAllegiance( gentity_t *ent ) {
	if ( !G_CampaignDarkSide() || !ent->client || ent->NPC || ent->s.number >= level.maxclients ||
		ent->client->sess.sessionTeam == TEAM_SPECTATOR ) return;
	ent->client->playerTeam = ent->client->enemyTeam = NPCTEAM_FREE;
	ent->s.teamowner = NPCTEAM_FREE;
}

/*
==================
G_CampaignSetObjective

SP's Q3_SetObjective (setObj: CAMPAIGN_SET_OBJ_*). A shown objective that changes flashes "New Objective
Information" on every player's screen, as in SP.
==================
*/
void G_CampaignSetObjective( const char *name, int setObj ) {
	const int id = Campaign_FindName( campaignObjectiveNames, CAMPAIGN_MAX_OBJECTIVES, name );
	qboolean flash = qfalse;

	if ( id < 0 ) {
		G_DebugPrint( WL_WARNING, "G_CampaignSetObjective: unknown objective \"%s\"\n", name );
		return;
	}
	switch ( setObj ) {
	case CAMPAIGN_SET_OBJ_HIDE:
		campaignUI.display[id] = qfalse;
		break;
	case CAMPAIGN_SET_OBJ_SHOW:
		campaignUI.display[id] = qtrue;
		flash = qtrue;
		break;
	case CAMPAIGN_SET_OBJ_PENDING:
		campaignUI.status[id] = CAMPAIGN_OBJ_STAT_PENDING;
		flash = campaignUI.display[id];
		break;
	case CAMPAIGN_SET_OBJ_SUCCEEDED:
		campaignUI.status[id] = CAMPAIGN_OBJ_STAT_SUCCEEDED;
		flash = campaignUI.display[id];
		break;
	case CAMPAIGN_SET_OBJ_FAILED:
		campaignUI.status[id] = CAMPAIGN_OBJ_STAT_FAILED;
		flash = campaignUI.display[id];
		break;
	default:
		return;
	}
	if ( flash ) {
		campaignUI.updates++;
	}
	if ( id == CAMPAIGN_LIGHTSIDE_OBJ && setObj == CAMPAIGN_SET_OBJ_FAILED && campaignAcademy ) {
		for ( int i = 0; i < level.maxclients; ++i ) {
			gentity_t *player = &g_entities[i];
			if ( !player->inuse || !player->client || player->client->pers.connected != CON_CONNECTED ||
				player->client->sess.sessionTeam == TEAM_SPECTATOR ) continue;
			G_CampaignUpdateAllegiance( player );
			if ( g_saberDarkSideSaberColor.integer ) ClientUserinfoChanged( i );
		}
	}
	Campaign_UISync();
}

// SP's Q3_ObjectiveClearAll
void G_CampaignObjectiveClearAll( void ) {
	memset( campaignUI.display, 0, sizeof( campaignUI.display ) );
	memset( campaignUI.status, 0, sizeof( campaignUI.status ) );
	Campaign_UISync();
}

// SP's get of SET_OBJECTIVE_LIGHTSIDE: LIGHTSIDE_OBJ's status (2: turned to the dark side)
int G_CampaignLightSideStatus( void ) {
	return campaignUI.status[CAMPAIGN_LIGHTSIDE_OBJ];
}

/*
==================
G_CampaignMissionFailed

SP's Q3_SetMissionFailed: the mission failed screen with its reason - on every player's screen - and, after SP's
hold time, the level from its start (SP waits for the player to load a game instead). SP's player dies; here every
player is held where he stands (SP's player_locked) until the restart.
==================
*/
void G_CampaignMissionFailed( const char *reason ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	campaignUI.statusTextIndex = Campaign_FindName( campaignMissionFailedNames, CAMPAIGN_MAX_MISSIONFAILED, reason );
	if ( !campaignUI.failed ) {
		campaignUI.failed = qtrue;
		campaignUI.restartTime = level.time + CAMPAIGN_FAIL_HOLD;
	}
	player_locked = qtrue;
	Campaign_UISync();
}

// SP's Q3_SetStatusText: only SP's own status texts change statusTextIndex (the reason the next failed screen shows)
void G_CampaignSetStatusText( const char *name ) {
	const int id = Campaign_FindName( campaignStatusTextNames, (int)ARRAY_LEN( campaignStatusTextNames ), name );
	if ( id >= 0 ) {
		campaignUI.statusTextIndex = id;
		if ( campaignUI.failed ) {
			Campaign_UISync();
		}
	}
}

// SP's SET_MISSIONSTATUSTIME: how long after the player's death SP's mission status screen comes up (a co-op player
// who dies comes back at the checkpoint, so it only answers the scripts' get)
void G_CampaignSetStatusTime( int msec ) {
	campaignUI.statusDeadTime = level.time + msec;
}

int G_CampaignStatusTime( void ) {
	return campaignUI.statusDeadTime - level.time;
}

// SP's get of SET_MISSIONSTATUSACTIVE (cg.missionStatusShow)
qboolean G_CampaignMissionFailedShown( void ) {
	return campaignUI.failed;
}

// SP's SET_HUD (cg_drawHUD) and SET_INTERFACE (cg_drawStatus), for every player
void G_CampaignSetHUD( qboolean on ) {
	campaignUI.hudOff = on ? qfalse : qtrue;
	Campaign_UISync();
}

void G_CampaignSetInterface( qboolean on ) {
	campaignUI.interfaceOff = on ? qfalse : qtrue;
	Campaign_UISync();
}

// SP's SetTextColor (SET_CAPTIONTEXTCOLOR / SET_CENTERTEXTCOLOR / SET_SCROLLTEXTCOLOR)
void G_CampaignSetTextColor( int which, const char *color ) {
	int c;

	if ( which < 0 || which >= CAMPAIGN_NUM_TEXTCOLORS ) {
		return;
	}
	c = Campaign_FindName( campaignColorNames, (int)ARRAY_LEN( campaignColorNames ), color );
	campaignUI.textColor[which] = campaignColorNames[c >= 0 ? c : (int)ARRAY_LEN( campaignColorNames ) - 1];
	Campaign_UISync();
}

// SP's PrisonerObjCheck: a script variable that counts t2_rancor's prisoners (its objective text shows the count)
void G_CampaignPrisonerObjCheck( const char *name, const char *data ) {
	float value = 0.0f;

	if ( !Q_stricmp( "ui_prisonerobj_currtotal", name ) ) {
		trap->ICARUS_GetFloatVariable( name, &value );
		campaignUI.prisonersCur = (int)value;
		Campaign_UISync();
	} else if ( !Q_stricmp( "ui_prisonerobj_maxtotal", name ) ) {
		campaignUI.prisonersMax = atoi( data );
		Campaign_UISync();
	}
}

// SP's SET_CLOSINGCREDITS (cg_endcredits 1): every player's client rolls the credits, then goes back to the menu
void G_CampaignClosingCredits( void ) {
	if ( level.gametype == GT_SINGLE_PLAYER ) {
		trap->SendServerCommand( -1, "njkcredits" );
	}
}

// SP's SET_END_SCREENDISSOLVE (the renderer's dissolve of the last frame into the game)
void G_CampaignEndScreenDissolve( void ) {
	if ( level.gametype == GT_SINGLE_PLAYER ) {
		trap->SendServerCommand( -1, "njkdissolve" );
	}
}

/*
==============================================================================
the players' carried state (step 3): SP's playersave. SP's maptransition writes the player's health, armor, weapons,
ammo, inventory and Force into the cvars playersave / playerammo / playerinv / playerfplvl (SV_Player_EndOfLevelSave)
and the next map's ClientSpawn reads them back (Player_RestoreFromPrevLevel). In co-op every player has his own,
g_campaignSave<client number> (a client keeps his number over a map change; one who leaves frees it). Academy saber rewards
are carried with the loadout. Unmodified players keep their profile equipment.

A player who dies comes back as SP's reload would bring him: with what he had at the last checkpoint, or else at
his start on this level (SP's autosave on arriving).
==============================================================================
*/
#define CAMPAIGN_SNAP_DELAY		2000	// the level start snapshot waits for what the start scripts give

static campaignLoadout_t campaignArrival[MAX_CLIENTS];	// brought from the previous level
static campaignLoadout_t campaignSnap[MAX_CLIENTS];		// SP's autosave: level start or the last checkpoint
static int campaignSnapTime[MAX_CLIENTS];				// when the level start snapshot is taken (0: done)

// Snap can itself be the destination of Capture. Return a copy before clearing it.
static campaignSaber_t Campaign_Saber( int n ) {
	campaignSaber_t empty = { 0 };
	if ( level.gametype != GT_SINGLE_PLAYER || n < 0 || n >= MAX_CLIENTS ) return empty;
	if ( campaignSnap[n].valid ) return campaignSnap[n].saber;
	if ( campaignArrival[n].valid ) return campaignArrival[n].saber;
	return empty;
}

// Applied to server models and the player's configstring, never to MP userinfo.
const char *G_CampaignHilt( int n, int hand ) {
	const campaignSaber_t s = Campaign_Saber( n );
	if ( !s.hilt[0] || hand < 0 || hand > 1 ) return NULL;
	if ( !s.hilt[hand] ) return "none";
	return va( "%s_%d", s.style == SS_STAFF ? "dual" : "single", s.hilt[hand] );
}

int G_CampaignBladeColor( int n, int hand ) {
	const campaignSaber_t s = Campaign_Saber( n );
	return hand >= 0 && hand <= 1 ? s.color[hand] : 0;
}

// Campaign styles belong to the saved loadout. The MP session preference
// and saber offense rank do not describe the styles learned in Academy.
qboolean G_CampaignCycleStyle( gentity_t *ent, qboolean finishQueue ) {
	gclient_t *cl = ent->client;
	const campaignSaber_t s = Campaign_Saber( ent->s.number );
	int current, choice = SS_NONE;

	if ( !s.known || s.style == SS_DUAL || s.style == SS_STAFF ||
		!G_UsesSingleSaber( cl ) || ( cl->ps.eFlags & EF_ROTS_COMBAT ) )
		return qfalse;

	current = cl->saberCycleQueue ? cl->saberCycleQueue : cl->ps.fd.saberAnimLevel;
	for ( int i = 0; i < ( finishQueue ? 1 : 3 ); ++i ) {
		if ( !finishQueue )
			current = current < SS_FAST || current >= SS_STRONG ? SS_FAST : current + 1;
		if ( current >= SS_FAST && current <= SS_STRONG && ( s.known & ( 1 << current ) ) &&
			WP_SaberStyleValidForSaber( &cl->saber[0], &cl->saber[1], cl->ps.saberHolstered, current ) ) {
			choice = current;
			break;
		}
	}

	// A second press may cycle back to the currently drawn style. Cancel
	// that queued change. Recheck a queued choice if the hilt has changed.
	cl->saberCycleQueue = 0;
	if ( choice == SS_NONE || choice == cl->ps.fd.saberAnimLevel )
		return qtrue;
	if ( !finishQueue && cl->ps.weaponTime > 0 ) {
		cl->saberCycleQueue = choice;
		return qtrue;
	}
	cl->ps.fd.saberAnimLevelBase = cl->ps.fd.saberAnimLevel = cl->ps.fd.saberDrawAnimLevel = choice;
	if ( developer.integer ) Com_Printf( "CAMPSABER cycle=%d known=%d style=%d\n", ent->s.number, s.known, choice );
	return qtrue;
}

static void Campaign_Capture( gentity_t *ent, campaignLoadout_t *l ) {
	const campaignSaber_t saber = Campaign_Saber( ent->s.number );
	const gclient_t *client = ent->client;

	memset( l, 0, sizeof( *l ) );
	l->valid = qtrue;
	l->saber = saber;
	const int style = client->ps.fd.saberAnimLevelBase;
	if ( saber.style != SS_STAFF && saber.style != SS_DUAL && style >= SS_FAST && style <= SS_STRONG &&
		(saber.known & (1 << style)) ) l->saber.style = style;
	l->health = Com_Clampi( 1, 999, ent->health > 0 ? ent->health : client->ps.stats[STAT_HEALTH] );
	l->armor = client->ps.stats[STAT_ARMOR];
	l->weapons = client->ps.stats[STAT_WEAPONS];
	l->weapon = client->ps.weapon;
	l->holdables = client->ps.stats[STAT_HOLDABLE_ITEMS];
	l->holdable = client->ps.stats[STAT_HOLDABLE_ITEM];
	l->forceKnown = client->ps.fd.forcePowersKnown;
	l->forcePower = client->ps.fd.forcePower;
	for ( int i = 0; i < AMMO_MAX; i++ ) {
		l->ammo[i] = client->ps.ammo[i];
	}
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		// (enlightenment raises the levels for a while: the base levels are his own)
		l->forceLevel[i] = client->ps.fd.forceUsingAdded ? client->ps.fd.forcePowerBaseLevel[i] : client->ps.fd.forcePowerLevel[i];
	}
}

// the weapon to hold: the saved one if he still has it, else the saber, else the best he has
static int Campaign_HeldWeapon( int weapons, int wanted ) {
	if ( wanted > WP_NONE && wanted < WP_NUM_WEAPONS && ( weapons & ( 1 << wanted ) ) ) {
		return wanted;
	}
	if ( weapons & ( 1 << WP_SABER ) ) {
		return WP_SABER;
	}
	for ( int w = WP_NUM_PLAYER_WEAPONS - 1; w > WP_NONE; w-- ) {
		if ( weapons & ( 1 << w ) ) {
			return w;
		}
	}
	return WP_NONE;
}

static void Campaign_SetForceRanks( gclient_t *client, const int *ranks, int known ) {
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		client->ps.fd.forcePowerLevel[i] = client->ps.fd.forcePowerBaseLevel[i] = Com_Clampi( FORCE_LEVEL_0, FORCE_LEVEL_3, ranks[i] );
		if ( client->ps.fd.forcePowerLevel[i] ) {
			known |= 1 << i;
		}
	}
	client->ps.fd.forcePowersKnown = known;
	client->ps.fd.forceUsingAdded = 0;
	if ( client->ps.fd.forcePowerSelected < 0 || client->ps.fd.forcePowerSelected >= NUM_FORCE_POWERS ||
		!( client->ps.fd.forcePowersKnown & ( 1 << client->ps.fd.forcePowerSelected ) ) ) {
		client->ps.fd.forcePowerSelected = 0;
		for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
			if ( client->ps.fd.forcePowersKnown & ( 1 << i ) ) {
				client->ps.fd.forcePowerSelected = i;
				break;
			}
		}
	}
}

// SP's WP_InitForcePowers gives a fresh devmap player these levels before
// the level script runs. Do not copy multiplayer ranks or team powers.
static void Campaign_DevPowers( gclient_t *client ) {
	int ranks[NUM_FORCE_POWERS] = { 0 };
	ranks[FP_HEAL] = ranks[FP_LEVITATION] = ranks[FP_SPEED] = FORCE_LEVEL_2;
	ranks[FP_PUSH] = ranks[FP_PULL] = FORCE_LEVEL_1;
	ranks[FP_TELEPATHY] = ranks[FP_GRIP] = FORCE_LEVEL_2;
	ranks[FP_LIGHTNING] = ranks[FP_RAGE] = ranks[FP_PROTECT] = FORCE_LEVEL_1;
	ranks[FP_ABSORB] = ranks[FP_DRAIN] = ranks[FP_SEE] = FORCE_LEVEL_1;
	ranks[FP_SABER_OFFENSE] = ranks[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
	ranks[FP_SABERTHROW] = FORCE_LEVEL_2;
	Campaign_SetForceRanks( client, ranks, 0 );
}

static void Campaign_Apply( gentity_t *ent, const campaignLoadout_t *l ) {
	gclient_t *client = ent->client;

	client->ps.stats[STAT_WEAPONS] = l->weapons;
	client->ps.weapon = Campaign_HeldWeapon( l->weapons, l->weapon );
	client->ps.stats[STAT_HOLDABLE_ITEMS] = l->holdables;
	// An item index can change when a mod changes its item table.
	client->ps.stats[STAT_HOLDABLE_ITEM] = 0;
	if ( l->holdable > 0 && l->holdable < bg_numItems ) {
		const gitem_t *item = &bg_itemlist[l->holdable];
		if ( item->giType == IT_HOLDABLE && item->giTag > HI_NONE && item->giTag < HI_NUM_HOLDABLE &&
			( l->holdables & ( 1 << item->giTag ) ) )
			client->ps.stats[STAT_HOLDABLE_ITEM] = l->holdable;
	}
	for ( int i = 0; i < AMMO_MAX; i++ ) {
		client->ps.ammo[i] = campaignAcademy && i >= AMMO_BLASTER ?
			Com_Clampi( 0, ammoData[i].max, l->ammo[i] ) : l->ammo[i];
	}
	Campaign_SetForceRanks( client, l->forceLevel, l->forceKnown );
	client->ps.fd.forcePower = Com_Clampi( 0, client->ps.fd.forcePowerMax, l->forcePower );
	ent->health = client->ps.stats[STAT_HEALTH] = l->health;
	client->ps.stats[STAT_ARMOR] = l->armor;
	if ( l->saber.known ) {
		const int style = l->saber.style;
		client->ps.fd.saberAnimLevelBase = client->ps.fd.saberAnimLevel = client->ps.fd.saberDrawAnimLevel = style;
		client->saberCycleQueue = 0;
		if ( developer.integer ) Com_Printf( "CAMPSABER equip=%d known=%d style=%d hilts=%d,%d colors=%d,%d blades=%d,%d\n",
			ent->s.number, l->saber.known, style, l->saber.hilt[0], l->saber.hilt[1], l->saber.color[0], l->saber.color[1],
			client->saber[0].numBlades, client->saber[1].model[0] ? client->saber[1].numBlades : 0 );
	}
}

// compact text: version, the general values, then the ammo and the Force levels with their counts
static void Campaign_Serialize( const campaignLoadout_t *l, char *out, int outSize ) {
	out[0] = 0;
	if ( !l->valid ) {
		return;
	}
	Q_strcat( out, outSize, va( "%i %i %i %i %i %i %i %i %i %i", l->saber.known ? CAMPAIGN_SAVE_VERSION : 1, l->health, l->armor, l->weapons,
		l->weapon, l->holdables, l->holdable, l->forceKnown, l->forcePower, AMMO_MAX ) );
	for ( int i = 0; i < AMMO_MAX; i++ ) {
		Q_strcat( out, outSize, va( " %i", l->ammo[i] ) );
	}
	Q_strcat( out, outSize, va( " %i", NUM_FORCE_POWERS ) );
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		Q_strcat( out, outSize, va( " %i", l->forceLevel[i] ) );
	}
	if ( l->saber.known ) Q_strcat( out, outSize, va( " %d %d %d %d %d %d", l->saber.known, l->saber.style,
		l->saber.hilt[0], l->saber.color[0], l->saber.hilt[1], l->saber.color[1] ) );
}

// Publish only the local host's pre-script mission entry. A checkpoint
// replaces campaignSnap, never this record. The engine can read the same
// format at the main menu before the game module has been loaded.
static void Campaign_PublishEntry( const campaignLoadout_t *loadout ) {
	char state[MAX_STRING_CHARS], entry[MAX_STRING_CHARS];
	const char *light = campaignUI.arrivalLightSide;
	Campaign_Serialize( loadout, state, sizeof( state ) );
	if ( strlen( campaignArrivalMissions ) + strlen( state ) + 2 * MAX_QPATH + 80 >= sizeof( entry ) ) {
		Com_Printf( S_COLOR_YELLOW "Campaign: mission entry is too long to save\n" );
		return;
	}
	Com_sprintf( entry, sizeof( entry ), "%s|%s|%i|%s|%s|%i|%s", Campaign_MapName(),
		campaignSpawnTarget, campaignArrivalTier, campaignArrivalMissions,
		light[0] ? light : "0 0", g_npcspskill.integer, state );
	trap->Cvar_Set( "g_campaignEntry", entry );
	if ( developer.integer ) {
		Com_Printf( "CAMPENTRY map=%s tier=%i light=%s skill=%i auto=%i\n",
			Campaign_MapName(), campaignArrivalTier, light[0] ? light : "0 0", g_npcspskill.integer, campaignAutoSave );
	}
	if ( campaignAutoSave ) {
		campaignAutoSave = qfalse;
		trap->SendConsoleCommand( EXEC_INSERT, "campaign_save auto\n" );
	}
}

static void Campaign_LogLoadout( const char *phase, int slot, const campaignLoadout_t *l, int flags ) {
	if ( developer.integer && l->valid ) {
		char s[MAX_STRING_CHARS];
		Campaign_Serialize( l, s, sizeof( s ) );
		Com_Printf( "CAMPLOAD %s client=%i flags=%i state=%s\n", phase, slot, flags, s );
	}
}

// G_CampaignInit: take over what the previous level saved (only after a transition: a plain "map" starts afresh)
static void Campaign_SaveInit( qboolean transition ) {
	char s[MAX_STRING_CHARS];
	int carried = 0;

	memset( campaignArrival, 0, sizeof( campaignArrival ) );
	memset( campaignSnap, 0, sizeof( campaignSnap ) );
	memset( campaignSnapTime, 0, sizeof( campaignSnapTime ) );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		const char *name = va( "g_campaignSave%i", i );
		trap->Cvar_VariableStringBuffer( name, s, sizeof( s ) );
		if ( !s[0] ) {
			continue;
		}
		trap->Cvar_Set( name, "" );	// it belongs to this map load only
		if ( transition && Campaign_Parse( s, &campaignArrival[i] ) ) {
			Campaign_LogLoadout( "read", i, &campaignArrival[i], 0 );
			carried++;
		} else if ( transition ) {
			Com_Printf( S_COLOR_YELLOW "Campaign: invalid carried state for slot %i\n", i );
		}
	}
	if ( carried ) {
		Com_Printf( "Campaign: %i player(s) carry their state over from the previous level\n", carried );
	}
}

// G_CampaignRestartLevel: the players start the level again as they arrived
static void Campaign_SaveRestoreArrival( void ) {
	char s[MAX_STRING_CHARS];
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		Campaign_Serialize( &campaignArrival[i], s, sizeof( s ) );
		trap->Cvar_Set( va( "g_campaignSave%i", i ), s );
	}
}

static qboolean Campaign_IsPlaying( gentity_t *ent ) {
	return ( ent->inuse && ent->client && !ent->NPC && ent->s.eType != ET_NPC
		&& ent->client->pers.connected == CON_CONNECTED
		&& ent->client->sess.sessionTeam != TEAM_SPECTATOR ) ? qtrue : qfalse;
}

// a checkpoint: every living player's state is what he comes back with
static void Campaign_SnapshotAll( void ) {
	for ( int i = 0; i < level.maxclients; i++ ) {
		gentity_t *ent = &g_entities[i];
		if ( Campaign_IsPlaying( ent ) && ent->health > 0 ) {
			Campaign_Capture( ent, &campaignSnap[i] );
			campaignSnapTime[i] = 0;
		}
	}
}

// SP's ClientSpawn and WP_SaberInitBladeData give a new single-saber
// character medium until training. Preserve any extra style taught by
// the hilt. A zero hilt index keeps the player's model, colors and sounds.
static void Campaign_InitialStyle( gclient_t *cl, campaignLoadout_t *loadout ) {
	const saberInfo_t *hilt = &cl->saber[0];
	campaignSaber_t *s = &loadout->saber;
	if ( !campaignAcademy || s->known || !(loadout->weapons & (1 << WP_SABER)) ||
		cl->saber[1].model[0] || !hilt->model[0] || hilt->type != SABER_SINGLE || hilt->numBlades != 1 ||
		(hilt->stylesForbidden & (1 << SS_MEDIUM)) ) return;

	const int learned = hilt->stylesLearned & ~hilt->stylesForbidden & CAMPAIGN_SINGLE_STYLES;
	const int style = (learned & (1 << SS_FAST)) ? SS_FAST :
		(learned & (1 << SS_STRONG)) ? SS_STRONG : SS_MEDIUM;
	s->known = learned | (1 << SS_MEDIUM);
	s->style = style;
	cl->ps.fd.saberAnimLevelBase = cl->ps.fd.saberAnimLevel = cl->ps.fd.saberDrawAnimLevel = style;
	cl->saberCycleQueue = 0;
}

/*
==================
G_CampaignClientSpawn

From ClientSpawn (campaign, not a spectator), after MP's loadout: SP's ClientSpawn decides what the player has.
A player who comes back after dying gets his snapshot (the last checkpoint, or his start on this level). On his
first spawn on a level he gets what he brought from the previous level (Player_RestoreFromPrevLevel) - and unless
the start has KEEP_PREV (1), full health, armor and Force, as SP - or, new to the campaign, SP's start: the saber,
or the stun baton with STUN_BATON (32), full health and armor (none at a KEEP_PREV start). A start
with NOWEAPON (64) takes every weapon away, also brought ones (academy1, t2_dpred). A fresh JA devmap starts with SP developer powers.
Ordinary direct mission selection keeps the configured powers until the campaign scripts assign them.
==================
*/
void G_CampaignClientSpawn( gentity_t *ent, gentity_t *spawnPoint ) {
	const int n = ent - g_entities;
	gclient_t *client = ent->client;
	const int flags = spawnPoint ? spawnPoint->spawnflags : 0;

	if ( level.gametype != GT_SINGLE_PLAYER || n < 0 || n >= MAX_CLIENTS || !client ) {
		return;
	}
	if ( campaignSnap[n].valid ) {
		Campaign_Apply( ent, &campaignSnap[n] );	// SP's reload
		Campaign_LogLoadout( "respawn", n, &campaignSnap[n], flags );
		return;
	}

	if ( campaignArrival[n].valid ) {
		Campaign_Apply( ent, &campaignArrival[n] );
		if ( !( flags & 1 ) ) {	// not KEEP_PREV
			ent->health = client->ps.stats[STAT_HEALTH] = client->ps.stats[STAT_ARMOR] = client->ps.stats[STAT_MAX_HEALTH];
			client->ps.fd.forcePower = client->ps.fd.forcePowerMax;
		}
	} else {
		if ( campaignAcademy && sv_cheats.integer ) {
			Campaign_DevPowers( client );
		}
		client->ps.stats[STAT_WEAPONS] = ( 1 << WP_MELEE ) | ( ( flags & 32 ) ? ( 1 << WP_STUN_BATON ) : ( 1 << WP_SABER ) );
		client->ps.weapon = ( flags & 32 ) ? WP_STUN_BATON : WP_SABER;
		client->ps.stats[STAT_HOLDABLE_ITEMS] = 0;
		client->ps.stats[STAT_HOLDABLE_ITEM] = 0;
		ent->health = client->ps.stats[STAT_HEALTH] = client->ps.stats[STAT_MAX_HEALTH];
		client->ps.stats[STAT_ARMOR] = ( flags & 1 ) ? 0 : client->ps.stats[STAT_MAX_HEALTH];
		client->ps.fd.forcePower = client->ps.fd.forcePowerMax;
	}
	if ( flags & 64 ) {	// NOWEAPON
		// WP_MELEE is a selectable weapon in MP. A stale selection must not
		// rearm the player after ICARUS clears their hands.
		client->ps.stats[STAT_WEAPONS] = 1 << WP_NONE;
		client->ps.weapon = WP_NONE;
		client->ps.weaponstate = WEAPON_READY;
	}
	Campaign_Capture( ent, &campaignSnap[n] );
	Campaign_InitialStyle( client, &campaignSnap[n] );
	Campaign_LogLoadout( "start", n, &campaignSnap[n], flags );
	if ( client->pers.localClient && !( ent->r.svFlags & SVF_BOT ) ) {
		Campaign_PublishEntry( &campaignSnap[n] );
	}
	campaignSnapTime[n] = level.time + CAMPAIGN_SNAP_DELAY;
}

// a player left: his slot starts afresh
void G_CampaignClientDisconnect( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	G_CampaignSetView( clientNum, NULL );
	Campaign_MenuForget( clientNum );
	campaignArrival[clientNum].valid = qfalse;
	campaignSnap[clientNum].valid = qfalse;
	campaignSnapTime[clientNum] = 0;
}

/*
==============================================================================
SP's menus between levels. A level change to "+<menu>" opens SP's UI menu (G_ChangeMap: "uimenu <menu>"):
- ingameMissionSelect (the tier missions end there), ingameMissionSelect1/2/3, ingameGotoTier: the briefing and
  mission select of the tier that tier_storyinfo stands for (minus tiers_complete); after a mission is picked,
  ingameForceSelect - one level up on one of absorb, heal, mindtrick, protect, drain, grip, lightning, rage (max 3) -
  and ingameWpnSelect - weapons and inventory cleared, the saber and the blaster pistol given, up to two weapons and
  one throwable picked - then "maptransition <mission>". tier_storyinfo 3 goes to t1_inter at once; 5 / 11 / 17 also
  offer the story's next part (academy2 / 4 / 6, through ingameForceStatus), 6 / 12 / 18 only that.
- ingameWpnSelect (academy2 / 4 / 6, weapon_menu 1 / 2 / 3): the weapon select, then hoth2 / vjun1 / taspir1.
- saberstyleMenu (academy3) and saberMenu (academy5): a new saber style / the second saber, then tier_storyinfo 7 /
  13 and the mission select of tier 2 / 3.
cgame draws the picker using the choices in CS_CAMPAIGN_UI. While browsing, picks are private and reversible.
A single validated ready command commits the mission and the player's loadout. The first ready player chooses
the map. Co-op waits for all human players or the deadline. The console commands remain available.
==============================================================================
*/
#define CAMPAIGN_MENU_WAIT		90000
#define CAMPAIGN_MENU_GO		10000
#define CAMPAIGN_MAX_CHOICES	6

static const char *campaignTierMissions[3][5] = {	// SP's ingameMissionSelect1/2/3
	{ "t1_sour", "t1_surprise", "t1_fatal", "t1_danger", "t1_rail" },
	{ "t2_rancor", "t2_trip", "t2_wedge", "t2_rogue", "t2_dpred" },
	{ "t3_rift", "t3_stamp", "t3_hevil", "t3_byss", "t3_bounty" }
};
static const char *campaignTierStory[3] = { "academy2", "academy4", "academy6" };		// ingameForceStatus
static const char *campaignWeaponStory[3] = { "hoth2", "vjun1", "taspir1" };		// ingameWpnSelect, weapon_menu 1-3

// SP's ingameForceSelect powers
static const struct { const char *name; int power; } campaignForceChoices[] = {
	{ "absorb", FP_ABSORB }, { "heal", FP_HEAL }, { "mindtrick", FP_TELEPATHY }, { "protect", FP_PROTECT },
	{ "drain", FP_DRAIN }, { "grip", FP_GRIP }, { "lightning", FP_LIGHTNING }, { "rage", FP_RAGE }
};
// SP's ingameWpnSelect: addweaponselection / addthrowweaponselection (weapon, ammo amount)
static const struct { const char *name; int weapon; int ammo; qboolean thrown; } campaignWeaponChoices[] = {
	{ "blaster", WP_BLASTER, 300, qfalse }, { "disruptor", WP_DISRUPTOR, 300, qfalse },
	{ "bowcaster", WP_BOWCASTER, 300, qfalse }, { "demp2", WP_DEMP2, 300, qfalse },
	{ "repeater", WP_REPEATER, 400, qfalse }, { "flechette", WP_FLECHETTE, 400, qfalse },
	{ "concussion", WP_CONCUSSION, 400, qfalse }, { "rocket", WP_ROCKET_LAUNCHER, 10, qfalse },
	{ "thermal", WP_THERMAL, 10, qtrue }, { "detpack", WP_DET_PACK, 5, qtrue }, { "tripmine", WP_TRIP_MINE, 5, qtrue }
};

static struct {
	qboolean	open;
	char		name[MAX_QPATH];
	int			numChoices;
	char		choices[CAMPAIGN_MAX_CHOICES][MAX_QPATH];
	qboolean	tierMission[CAMPAIGN_MAX_CHOICES];	// a tier mission: SP's Force point and weapon select come first
	qboolean	weaponSelect;		// ingameWpnSelect: the weapon select only
	int			primaryCount;
	int			chosen;				// -1: none yet
	int			openTime, goTime;
	int			forcePick[MAX_CLIENTS];		// campaignForceChoices index + 1
	int			weaponPick[MAX_CLIENTS][3];	// campaignWeaponChoices index + 1: two weapons, one throwable
	int			training; // 1 = academy3 style, 2 = academy5 construction
	campaignSaber_t saber[MAX_CLIENTS];
	qboolean	ready[MAX_CLIENTS];
	unsigned	participants;
} campaignMenu;

// The single-player weapon menu adds the repeater and flechette at
// tier_storyinfo 7, then concussion and rockets at 13. A weapon-only
// screen uses weapon_menu 1..3 for the corresponding story mission.
static int Campaign_PrimaryCount( int tier, int weaponMenu )
{
	const int row = tier >= 0 ? tier : weaponMenu - 1;
	return row >= 2 ? 8 : row == 1 ? 6 : 4;
}

static qboolean Campaign_WeaponAllowed( int index )
{
	if ( index < 0 || index >= (int)ARRAY_LEN( campaignWeaponChoices ) ) return qfalse;
	return campaignWeaponChoices[index].thrown || index < campaignMenu.primaryCount ? qtrue : qfalse;
}

static void Campaign_MenuReset( void ) {
	memset( &campaignMenu, 0, sizeof( campaignMenu ) );
	campaignMenu.chosen = -1;
}

static void Campaign_MenuForget( int n ) {
	campaignMenu.ready[n] = qfalse;
	memset( &campaignMenu.saber[n], 0, sizeof( campaignMenu.saber[n] ) );
	campaignMenu.forcePick[n] = 0;
	memset( campaignMenu.weaponPick[n], 0, sizeof( campaignMenu.weaponPick[n] ) );
	if ( campaignMenu.open ) {
		campaignMenu.participants &= ~(1u << n);
		Campaign_UISync();
	}
}

static unsigned Campaign_MenuPlayers( void ) {
	unsigned players = 0;
	for ( int i = 0; i < level.maxclients; ++i ) {
		if ( Campaign_IsPlaying( &g_entities[i] ) && !(g_entities[i].r.svFlags & SVF_BOT) ) {
			players |= 1u << i;
		}
	}
	return players;
}

// MP snapshots omit most Force ranks. Publish the eight selectable ranks per
// slot only while picking. Reuse the objective configstring for late joiners.
static int Campaign_KnownStyles( int n ) {
	return Campaign_Saber( n ).known | (1 << SS_MEDIUM);
}

// A zero hilt already means "use the player's configured saber" in saves.
// Offer it for custom single blades only. An earlier campaign override is
// independent of userinfo and must not silently revert to another hilt.
static qboolean Campaign_KeepCustomHilt( int n ) {
	const gclient_t *cl = g_entities[n].client;
	if ( !cl || G_CampaignHilt( n, 0 ) || cl->saber[1].model[0] ) return qfalse;
	const saberInfo_t *s = &cl->saber[0];
	return s->name[0] && s->model[0] && s->type == SABER_SINGLE && s->numBlades == 1 &&
		!(s->stylesForbidden & CAMPAIGN_SINGLE_STYLES) && Q_stricmpn( s->name, "single_", 7 ) ? qtrue : qfalse;
}

static void Campaign_MenuInfo( char *info ) {
	char maps[192] = "", ranks[8 * MAX_CLIENTS + 1], ready[MAX_CLIENTS + 1];
	int mask = 0;
	if ( !campaignMenu.open ) {
		return;
	}
	for ( int i = 0; i < campaignMenu.numChoices; ++i ) {
		if ( i ) {
			Q_strcat( maps, sizeof( maps ), "," );
		}
		Q_strcat( maps, sizeof( maps ), campaignMenu.choices[i] );
		if ( campaignMenu.tierMission[i] ) {
			mask |= 1 << i;
		}
	}
	for ( int n = 0; n < level.maxclients; ++n ) {
		const gclient_t *cl = g_entities[n].client;
		for ( int k = 0; k < 8; ++k ) {
			const int rank = cl ? cl->ps.fd.forcePowerLevel[campaignForceChoices[k].power] : 0;
			ranks[8*n+k] = '0' + (rank < 0 ? 0 : rank > 3 ? 3 : rank);
		}
		ready[n] = campaignMenu.ready[n] ? '1' : '0';
	}
	ready[level.maxclients] = ranks[8 * level.maxclients] = 0;
	if ( campaignMenu.training ) {
		char known[MAX_CLIENTS + 1];
		for ( int i = 0; i < level.maxclients; ++i ) known[i] = '0' + (Campaign_KnownStyles( i ) >> 1);
		known[level.maxclients] = 0;
		Info_SetValueForKey( info, "learn", va( "%d", campaignMenu.training ) );
		Info_SetValueForKey( info, "styles", known );
		if ( campaignMenu.training == 2 ) {
			char keep[MAX_CLIENTS + 1];
			for ( int i = 0; i < level.maxclients; ++i ) keep[i] = Campaign_KeepCustomHilt( i ) ? '1' : '0';
			keep[level.maxclients] = 0;
			Info_SetValueForKey( info, "keep", keep );
		}
	}
	Info_SetValueForKey( info, "maps", maps );
	Info_SetValueForKey( info, "tier", va( "%d", mask ) );
	Info_SetValueForKey( info, "guns", campaignMenu.weaponSelect ? "1" : "0" );
	Info_SetValueForKey( info, "primaries", va( "%d", campaignMenu.primaryCount ) );
	Info_SetValueForKey( info, "pick", va( "%d", campaignMenu.chosen ) );
	Info_SetValueForKey( info, "go", va( "%d", campaignMenu.goTime ) );
	Info_SetValueForKey( info, "ranks", ranks );
	Info_SetValueForKey( info, "ready", ready );
}

qboolean G_CampaignMenuActive( void ) {
	return level.gametype == GT_SINGLE_PLAYER && campaignMenu.open;
}

static qboolean Campaign_MenuHasTierMission( void ) {
	for ( int i = 0; i < campaignMenu.numChoices; i++ ) {
		if ( campaignMenu.tierMission[i] ) {
			return qtrue;
		}
	}
	return qfalse;
}

static void Campaign_MenuAdd( const char *map, qboolean tierMission ) {
	if ( campaignMenu.numChoices < CAMPAIGN_MAX_CHOICES ) {
		Q_strncpyz( campaignMenu.choices[campaignMenu.numChoices], map, sizeof( campaignMenu.choices[0] ) );
		campaignMenu.tierMission[campaignMenu.numChoices] = tierMission;
		campaignMenu.numChoices++;
	}
}

// the tier's missions not played yet (SP's cvarSubString test on tiers_complete)
static void Campaign_MenuAddTier( int tier ) {
	char done[MAX_STRING_CHARS];
	trap->Cvar_VariableStringBuffer( "tiers_complete", done, sizeof( done ) );
	for ( int i = 0; i < 5; i++ ) {
		if ( !Q_stristr( done, campaignTierMissions[tier][i] ) ) {
			Campaign_MenuAdd( campaignTierMissions[tier][i], qtrue );
		}
	}
	if ( !campaignMenu.numChoices ) {
		Campaign_MenuAdd( campaignTierStory[tier], qfalse );	// all played: the story goes on
	}
}

static void Campaign_MenuPrint( int clientNum ) {
	char s[MAX_STRING_CHARS];

	if ( !campaignMenu.open ) {
		trap->SendServerCommand( clientNum, "print \"No campaign menu is open.\n\"" );
		return;
	}
	Com_sprintf( s, sizeof( s ), "^5Campaign (SP's %s): ", campaignMenu.name );
	if ( campaignMenu.chosen >= 0 ) {
		Q_strcat( s, sizeof( s ), va( "^7next is ^3%s^7 (/mission go: at once)", campaignMenu.choices[campaignMenu.chosen] ) );
	} else {
		Q_strcat( s, sizeof( s ), "^7/mission <name or number>:" );
		for ( int i = 0; i < campaignMenu.numChoices; i++ ) {
			Q_strcat( s, sizeof( s ), va( " ^3%i^7) %s", i + 1, campaignMenu.choices[i] ) );
		}
	}
	trap->SendServerCommand( clientNum, va( "print \"%s\n\"", s ) );
	if ( Campaign_MenuHasTierMission() ) {
		trap->SendServerCommand( clientNum, "print \"  /forcepoint <absorb|heal|mindtrick|protect|drain|grip|lightning|rage>: one Force level\n\"" );
	}
	if ( Campaign_MenuHasTierMission() || campaignMenu.weaponSelect ) {
		const char *extra = campaignMenu.primaryCount == 8 ? " repeater flechette concussion rocket" :
			campaignMenu.primaryCount == 6 ? " repeater flechette" : "";
		trap->SendServerCommand( clientNum, va( "print \"  /loadout <up to two of blaster disruptor bowcaster demp2%s> [thermal|detpack|tripmine] with saber and pistol\n\"", extra ) );
	}
}

static void Campaign_MenuChoose( int choice, gentity_t *by ) {
	campaignMenu.chosen = choice;
	campaignMenu.goTime = level.time + CAMPAIGN_MENU_GO;
	trap->SendServerCommand( -1, va( "print \"Campaign: %s%s picked %s - it starts in %i seconds\n\"",
		by ? by->client->pers.netname : "the server", S_COLOR_WHITE, campaignMenu.choices[choice], CAMPAIGN_MENU_GO / 1000 ) );
	Campaign_UISync();
}

static void Campaign_MenuOpen( const char *menu ) {
	const int story = trap->Cvar_VariableIntegerValue( "tier_storyinfo" );
	int tier = -1;

	Campaign_MenuReset();
	Q_strncpyz( campaignMenu.name, menu, sizeof( campaignMenu.name ) );

	if ( !Q_stricmp( menu, "ingameMissionSelect1" ) || !Q_stricmp( menu, "ingameMissionSelect2" ) || !Q_stricmp( menu, "ingameMissionSelect3" ) ) {
		tier = menu[19] - '1';
	} else if ( !Q_stricmp( menu, "ingameGotoTier" ) || !Q_stricmp( menu, "ingameMissionSelect" ) ) {
		// SP's victory screens (ingamemissionselect.menu) and UI_LoadMissionSelectMenu, by tier_storyinfo
		if ( story == 3 ) {
			Campaign_Transition( "t1_inter", "", qfalse );
			return;
		}
		if ( story == 6 || story == 12 || story == 18 ) {
			Campaign_Transition( campaignTierStory[story / 6 - 1], "", qfalse );
			return;
		}
		tier = ( story <= 6 ) ? 0 : ( story <= 12 ) ? 1 : 2;
	} else if ( !Q_stricmp( menu, "ingameWpnSelect" ) ) {
		const int w = trap->Cvar_VariableIntegerValue( "weapon_menu" );
		if ( w < 1 || w > 3 ) {
			Com_Printf( S_COLOR_YELLOW "Campaign: ingameWpnSelect with weapon_menu %i - no mission to start\n", w );
			return;
		}
		campaignMenu.weaponSelect = qtrue;
		campaignMenu.primaryCount = Campaign_PrimaryCount( -1, w );
		Campaign_MenuAdd( campaignWeaponStory[w - 1], qfalse );
	} else if ( !Q_stricmp( menu, "saberstyleMenu" ) ) {
		campaignMenu.training = 1;
		trap->Cvar_Set( "tier_storyinfo", "7" );
		trap->Cvar_Set( "storyhead", "protocol" );
		tier = 1;
	} else if ( !Q_stricmp( menu, "saberMenu" ) ) {
		campaignMenu.training = 2;
		trap->Cvar_Set( "tier_storyinfo", "13" );
		trap->Cvar_Set( "storyhead", "kyle" );
		tier = 2;
	} else {
		Com_Printf( S_COLOR_YELLOW "Campaign: menu \"%s\" is not one of SP's between-levels menus\n", menu );
		return;
	}

	if ( tier >= 0 ) {
		campaignMenu.primaryCount = Campaign_PrimaryCount( tier, 0 );
		Campaign_MenuAddTier( tier );
		if ( ( story == 5 || story == 11 || story == 17 ) && campaignMenu.tierMission[0] ) {
			Campaign_MenuAdd( campaignTierStory[tier], qfalse );	// or go on with the story
		}
	}
	if ( !campaignMenu.numChoices ) {
		return;
	}
	if ( !campaignMenu.training && campaignMenu.numChoices == 1 && !campaignMenu.tierMission[0] && !campaignMenu.weaponSelect ) {
		Campaign_Transition( campaignMenu.choices[0], "", qfalse );	// nothing to pick
		return;
	}

	campaignMenu.open = qtrue;
	campaignMenu.openTime = level.time;
	if ( campaignMenu.weaponSelect ) {
		campaignMenu.chosen = 0;	// the mission is set, only the weapons to pick
		campaignMenu.goTime = 0;
	}
	player_locked = qtrue;	// SP's game is paused while its menu is up
	Com_Printf( "Campaign: menu %s (tier_storyinfo %i)\n", menu, story );
	campaignMenu.participants = Campaign_MenuPlayers();
	Campaign_UISync();
	Campaign_MenuPrint( -1 );
}

// SP's ingameForceSelect and ingameWpnSelect on the state the player takes to the next level
static void Campaign_MenuApply( int n, campaignLoadout_t *l ) {
	const qboolean tierMission = campaignMenu.chosen >= 0 && campaignMenu.tierMission[campaignMenu.chosen];

	if ( !l->valid || !campaignMenu.open ) {
		return;
	}
	if ( campaignMenu.saber[n].known ) l->saber = campaignMenu.saber[n];
	if ( tierMission && campaignMenu.forcePick[n] ) {
		const int fp = campaignForceChoices[campaignMenu.forcePick[n] - 1].power;
		if ( l->forceLevel[fp] < FORCE_LEVEL_3 ) {
			l->forceLevel[fp]++;
			l->forceKnown |= 1 << fp;
		}
	}
	if ( tierMission || campaignMenu.weaponSelect ) {
		// clearweapons, clearinventory, giveweapon 1 (saber), giveweapon 2 (pistol), equipweapon 1 (MP's fists stay)
		l->weapons = ( 1 << WP_SABER ) | ( 1 << WP_BRYAR_PISTOL ) | ( l->weapons & ( 1 << WP_MELEE ) );
		l->weapon = WP_SABER;
		l->holdables = l->holdable = 0;
		for ( int i = 0; i < 3; i++ ) {
			if ( campaignMenu.weaponPick[n][i] ) {
				const int c = campaignMenu.weaponPick[n][i] - 1;
				const int w = campaignWeaponChoices[c].weapon;
				const int ammo = weaponData[w].ammoIndex;
				l->weapons |= 1 << w;
				if ( ammo > AMMO_NONE && ammo < AMMO_MAX ) {
					l->ammo[ammo] = Q_min( campaignWeaponChoices[c].ammo, ammoData[ammo].max );
				}
			}
		}
	}
}

/*
==================
Campaign_Transition

SP's maptransition: every player's state is saved (with what he picked in the menu), then the next map loads.
A player who is dead at that moment takes his snapshot (SP ignores a level change while its player is dead; in
co-op the others go on).
==================
*/
static void Campaign_Transition( const char *mapname, const char *spawntarget, qboolean menuSteps ) {
	char s[MAX_STRING_CHARS];
	int saved = 0;

	if ( campaignLeaving ) {
		return;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		campaignLoadout_t l;
		gentity_t *ent = &g_entities[i];

		memset( &l, 0, sizeof( l ) );
		if ( i < level.maxclients && Campaign_IsPlaying( ent ) && ent->health > 0 ) {
			Campaign_Capture( ent, &l );
		} else if ( campaignSnap[i].valid ) {
			l = campaignSnap[i];
		} else if ( campaignArrival[i].valid ) {
			l = campaignArrival[i];	// still loading
		}
		if ( menuSteps ) {
			Campaign_MenuApply( i, &l );
		}
		Campaign_LogLoadout( "write", i, &l, 0 );
		Campaign_Serialize( &l, s, sizeof( s ) );
		trap->Cvar_Set( va( "g_campaignSave%i", i ), s );
		if ( s[0] ) {
			saved++;
		}
	}
	campaignLeaving = qtrue;
	campaignMenu.open = qfalse;
	Campaign_UISync();
	Com_Printf( "Campaign: to %s (%i player state(s) saved)\n", mapname, saved );
	if ( campaignScriptPlayer >= 0 && g_entities[campaignScriptPlayer].client ) {
		// the next map's "player" NPCs (the player's double in its cinematics) spawn before anyone has reconnected
		char userinfo[MAX_INFO_STRING];
		trap->GetUserinfo( campaignScriptPlayer, userinfo, sizeof( userinfo ) );
		trap->Cvar_Set( "g_campaignPlayerModel", Info_ValueForKey( userinfo, "model" ) );
		// Early cinematic doubles can spawn before clients reconnect.
		for ( int hand = 0; hand < MAX_SABERS; hand++ ) {
			const char *name = G_CampaignHilt( campaignScriptPlayer, hand );
			const saberInfo_t *saber = &g_entities[campaignScriptPlayer].client->saber[hand];
			if ( !name )
				name = saber->model[0] ? saber->name : "none";
			trap->Cvar_Set( hand ? "g_campaignPlayerSaber2" : "g_campaignPlayerSaber1", name );
		}
	}
	trap->Cvar_Set( "g_campaignTransition", "1" );
	trap->Cvar_Set( "g_campaignSpawnTarget", spawntarget ? spawntarget : "" );
	trap->Cvar_Set( "g_campaignAutoSavePending", "1" );
	Campaign_SaveLightSide();	// SP's G_WriteClientSessionData: the one objective that crosses levels
	trap->SendConsoleCommand( EXEC_INSERT, va( "%s %s\n", sv_cheats.integer ? "devmap" : "map", mapname ) );	// next, before anything queued
}

// from Campaign_UIFrame
static void Campaign_SaveFrame( void ) {
	for ( int i = 0; i < level.maxclients; i++ ) {
		if ( campaignSnapTime[i] && level.time >= campaignSnapTime[i] ) {
			gentity_t *ent = &g_entities[i];
			campaignSnapTime[i] = 0;
			if ( Campaign_IsPlaying( ent ) && ent->health > 0 && !campaignCheckpoint ) {
				Campaign_Capture( ent, &campaignSnap[i] );	// with what the start scripts gave
			}
		}
	}
	if ( !campaignMenu.open || campaignLeaving ) {
		return;
	}
	unsigned participants = Campaign_MenuPlayers(), pending = participants;
	if ( campaignMenu.participants != participants ) {
		campaignMenu.participants = participants;
		Campaign_UISync();
	}
	for ( int i = 0; i < level.maxclients; ++i ) {
		if ( campaignMenu.ready[i] ) {
			pending &= ~(1u << i);
		}
	}
	if ( !participants && campaignMenu.chosen < 0 && level.time >= campaignMenu.openTime + CAMPAIGN_MENU_WAIT ) {
		Campaign_MenuChoose( 0, NULL );
	}
	if ( campaignMenu.chosen >= 0 && ((participants && !pending) ||
		(campaignMenu.goTime && level.time >= campaignMenu.goTime) ||
		(!participants && level.time >= campaignMenu.openTime + CAMPAIGN_MENU_WAIT)) ) {
		Campaign_Transition( campaignMenu.choices[campaignMenu.chosen], "", qtrue );
	}
}

static int Campaign_FindChoice( const char *arg ) {
	const int num = atoi( arg );
	if ( num >= 1 && num <= campaignMenu.numChoices ) {
		return num - 1;
	}
	for ( int i = 0; i < campaignMenu.numChoices; i++ ) {
		if ( !Q_stricmp( arg, campaignMenu.choices[i] ) ) {
			return i;
		}
	}
	return -1;
}

/*
==================
G_CampaignClientCommand

The menu's commands: /mission (/campaignmenu prints the menu again), /forcepoint, /loadout. qtrue: handled.
==================
*/
// Only the selected style and stock indices come from the client. The
// previous styles, menu type and permitted upgrades belong to the server.
static qboolean Campaign_TrainingPick( gentity_t *ent, const int *args, campaignSaber_t *pick ) {
	const int n = ent->s.number, style = args[0];
	const int known = Campaign_KnownStyles( n );
	if ( style >= SS_FAST && style <= SS_STRONG ) {
		if ( known != CAMPAIGN_SINGLE_STYLES && (known & (1 << style)) ) return qfalse;
		pick->known = known | (1 << style);
	} else if ( campaignMenu.training == 2 && (style == SS_DUAL || style == SS_STAFF) ) {
		pick->known = known;
	} else return qfalse;
	pick->style = style;
	pick->hilt[0] = args[1]; pick->color[0] = args[2];
	pick->hilt[1] = args[3]; pick->color[1] = args[4];
	if ( !Campaign_ValidSaber( pick ) ) return qfalse;
	if ( campaignMenu.training == 2 ) return pick->hilt[0] ? qtrue : Campaign_KeepCustomHilt( n );
	if ( pick->hilt[0] ) return qfalse;
	// A dual/staff MP profile cannot express Academy 3's single-saber lesson.
	if ( ent->client->saber[1].model[0] || ent->client->saber[0].numBlades > 1 ) {
		pick->hilt[0] = 1;
		pick->color[0] = SABER_BLUE;
	}
	return qtrue;
}

static void Campaign_MenuReady( gentity_t *ent ) {
	int values[10];
	campaignSaber_t pick = { 0 };
	const int n = ent->s.number;
	const int count = campaignMenu.training ? 10 : 5;
	if ( trap->Argc() != count + 1 || !campaignMenu.open || campaignLeaving ||
		!Campaign_IsPlaying( ent ) || (ent->r.svFlags & SVF_BOT) ) {
		return;
	}
	for ( int i = 0; i < count; ++i ) {
		char arg[16];
		trap->Argv( i + 1, arg, sizeof( arg ) );
		if ( !arg[0] || strlen( arg ) > 2 || strspn( arg, "0123456789" ) != strlen( arg ) ) {
			return;
		}
		values[i] = atoi( arg );
	}
	const int choice = values[0] - 1, force = values[1];
	if ( choice < 0 || choice >= campaignMenu.numChoices ||
		(campaignMenu.chosen >= 0 && campaignMenu.chosen != choice) ) {
		return;
	}
	const qboolean tier = campaignMenu.tierMission[choice];
	if ( force && (!tier || force > ARRAY_LEN( campaignForceChoices ) ||
		ent->client->ps.fd.forcePowerLevel[campaignForceChoices[force-1].power] >= FORCE_LEVEL_3) ) {
		return;
	}
	for ( int k = 2; k <= 4; ++k ) {
		const int w = values[k];
		if ( w && ((!tier && !campaignMenu.weaponSelect) || !Campaign_WeaponAllowed( w - 1 ) ||
			campaignWeaponChoices[w-1].thrown != (k == 4)) ) {
			return;
		}
	}
	if ( values[2] && values[2] == values[3] ) {
		return;
	}
	if ( campaignMenu.training && !Campaign_TrainingPick( ent, values + 5, &pick ) ) {
		if ( developer.integer ) Com_Printf( "CAMPSABER reject=%d lesson=%d\n", n, campaignMenu.training );
		return;
	}
	campaignMenu.saber[n] = pick;
	if ( developer.integer && campaignMenu.training )
		Com_Printf( "CAMPSABER ready=%d lesson=%d known=%d style=%d hilts=%d,%d colors=%d,%d\n",
			n, campaignMenu.training, pick.known, pick.style, pick.hilt[0], pick.hilt[1], pick.color[0], pick.color[1] );
	if ( campaignMenu.chosen < 0 || !campaignMenu.goTime ) {
		campaignMenu.chosen = choice;
		campaignMenu.goTime = level.time + CAMPAIGN_MENU_WAIT;
	}
	campaignMenu.forcePick[n] = force;
	memcpy( campaignMenu.weaponPick[n], &values[2], sizeof( campaignMenu.weaponPick[n] ) );
	campaignMenu.ready[n] = qtrue;
	if ( developer.integer ) {
		Com_Printf( "CAMPMENU ready=%d map=%s force=%d loadout=%d,%d,%d\n", n, campaignMenu.choices[choice],
			force, values[2], values[3], values[4] );
	}
	Campaign_UISync();
}

qboolean G_CampaignClientCommand( gentity_t *ent, const char *cmd ) {
	const int n = ent - g_entities;
	char arg[MAX_TOKEN_CHARS];

	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return qfalse;
	}
	if ( !Q_stricmp( cmd, "campaignready" ) ) {
		Campaign_MenuReady( ent );
		return qtrue;
	}
	if ( !Q_stricmp( cmd, "campaignmenu" ) ) {
		Campaign_MenuPrint( n );
		return qtrue;
	}
	if ( Q_stricmp( cmd, "mission" ) && Q_stricmp( cmd, "forcepoint" ) && Q_stricmp( cmd, "loadout" ) ) {
		return qfalse;
	}
	if ( !campaignMenu.open || campaignLeaving ) {
		Campaign_MenuPrint( n );
		return qtrue;
	}

	if ( !Q_stricmp( cmd, "mission" ) ) {
		int choice;
		trap->Argv( 1, arg, sizeof( arg ) );
		if ( !Q_stricmp( arg, "go" ) && campaignMenu.chosen >= 0 ) {
			campaignMenu.goTime = level.time;
			return qtrue;
		}
		if ( campaignMenu.chosen >= 0 ) {
			Campaign_MenuPrint( n );	// already picked
			return qtrue;
		}
		choice = Campaign_FindChoice( arg );
		if ( choice < 0 || ent->client->sess.sessionTeam == TEAM_SPECTATOR ) {
			Campaign_MenuPrint( n );
			return qtrue;
		}
		Campaign_MenuChoose( choice, ent );
		return qtrue;
	}

	if ( !Q_stricmp( cmd, "forcepoint" ) ) {
		if ( !Campaign_MenuHasTierMission() ) {
			trap->SendServerCommand( n, "print \"No Force point in this menu.\n\"" );
			return qtrue;
		}
		trap->Argv( 1, arg, sizeof( arg ) );
		for ( int i = 0; i < (int)ARRAY_LEN( campaignForceChoices ); i++ ) {
			if ( !Q_stricmp( arg, campaignForceChoices[i].name ) ) {
				if ( ent->client->ps.fd.forcePowerLevel[campaignForceChoices[i].power] >= FORCE_LEVEL_3 ) {
					trap->SendServerCommand( n, va( "print \"%s is at its highest level.\n\"", arg ) );
					return qtrue;
				}
				campaignMenu.forcePick[n] = i + 1;	// one point: a new pick replaces the last (SP's deallocate)
				trap->SendServerCommand( n, va( "print \"Force point: %s (level %i next mission)\n\"", campaignForceChoices[i].name,
					ent->client->ps.fd.forcePowerLevel[campaignForceChoices[i].power] + 1 ) );
				return qtrue;
			}
		}
		Campaign_MenuPrint( n );
		return qtrue;
	}

	// loadout
	if ( !Campaign_MenuHasTierMission() && !campaignMenu.weaponSelect ) {
		trap->SendServerCommand( n, "print \"No weapon select in this menu.\n\"" );
		return qtrue;
	}
	{
		int picks[3] = { 0, 0, 0 }, numWeapons = 0;
		char list[MAX_STRING_CHARS] = "saber, blaster pistol";
		for ( int a = 1; a < trap->Argc(); a++ ) {
			int c;
			trap->Argv( a, arg, sizeof( arg ) );
			for ( c = 0; c < (int)ARRAY_LEN( campaignWeaponChoices ); c++ ) {
				if ( !Q_stricmp( arg, campaignWeaponChoices[c].name ) ) {
					break;
				}
			}
			if ( c == (int)ARRAY_LEN( campaignWeaponChoices ) ) {
				trap->SendServerCommand( n, va( "print \"Unknown weapon %s.\n\"", arg ) );
				Campaign_MenuPrint( n );
				return qtrue;
			}
			if ( !Campaign_WeaponAllowed( c ) ) {
				trap->SendServerCommand( n, "print \"That weapon is unavailable in this tier.\n\"" );
				Campaign_MenuPrint( n );
				return qtrue;
			}
			if ( campaignWeaponChoices[c].thrown ) {
				picks[2] = c + 1;
			} else if ( numWeapons < 2 && picks[0] != c + 1 ) {
				picks[numWeapons++] = c + 1;
			}
		}
		memcpy( campaignMenu.weaponPick[n], picks, sizeof( picks ) );
		for ( int i = 0; i < 3; i++ ) {
			if ( picks[i] ) {
				Q_strcat( list, sizeof( list ), va( ", %s", campaignWeaponChoices[picks[i] - 1].name ) );
			}
		}
		trap->SendServerCommand( n, va( "print \"Loadout for the next mission: %s\n\"", list ) );
	}
	return qtrue;
}

// A map restart rebuilds the panels and their officers together with this inventory.
static int Campaign_KeySlot( const char *name ) {
	for ( int i = 0; i < ARRAY_LEN( campaignKeys ); ++i ) {
		if ( !Q_stricmp( name, campaignKeys[i] ) ) {
			return i;
		}
	}
	return -1;
}

qboolean G_CampaignSecurityKey( gentity_t *holder, const char *name, qboolean pickup ) {
	if ( level.gametype != GT_SINGLE_PLAYER || !holder || !holder->client ||
		( pickup && ( holder->health <= 0 || holder->client->sess.sessionTeam == TEAM_SPECTATOR ) ) ) {
		return qfalse;
	}
	if ( !VALIDSTRING( name ) || !Q_stricmp( name, "none" ) || !Q_stricmp( name, "null" ) ) {
		if ( !pickup && VALIDSTRING( holder->message ) ) {
			int slot = Campaign_KeySlot( holder->message );
			if ( slot >= 0 ) {
				campaignKeys[slot][0] = 0;
			}
		}
		return qfalse;
	}
	int slot = Campaign_KeySlot( "" );
	if ( slot < 0 || strlen( name ) >= MAX_QPATH ) {
		trap->SendServerCommand( -1, "cps \"SP_INGAME_CANT_CARRY_SECURITY_KEY\"" );
		return qfalse;
	}
	Q_strncpyz( campaignKeys[slot], name, sizeof( campaignKeys[slot] ) );
	if ( pickup ) {
		G_Sound( holder, CHAN_AUTO, G_SoundIndex( "sound/weapons/key_pkup.wav" ) );
	}
	trap->SendServerCommand( -1, pickup ? "cps \"SP_INGAME_TOOK_IMPERIAL_SECURITY_KEY\"" :
		"cps \"SP_INGAME_YOU_TOOK_SECURITY_KEY\"" );
	if ( developer.integer ) {
		Com_Printf( "CAMPKEY %s key=%s holder=%d\n", pickup ? "pickup" : "script", name, holder->s.number );
	}
	return qtrue;
}

static void Campaign_PanelUse( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	if ( !activator || !activator->client || (self->flags & FL_INACTIVE) || self->timestamp > level.time ) {
		return;
	}
	int slot = VALIDSTRING( self->message ) ? Campaign_KeySlot( self->message ) : -1;
	if ( developer.integer ) {
		Com_Printf( "CAMPKEY %s key=%s user=%d\n", slot < 0 ? "denied" : "unlocked",
			self->message ? self->message : "", activator->s.number );
	}
	if ( slot < 0 ) {
		self->timestamp = level.time + 1000;
		qboolean haveKey = qfalse;
		for ( int i = 0; i < ARRAY_LEN( campaignKeys ); ++i ) {
			if ( campaignKeys[i][0] ) {
				haveKey = qtrue;
				break;
			}
		}
		trap->SendServerCommand( activator->s.number < level.maxclients ? activator->s.number : -1,
			haveKey ? "cps \"SP_INGAME_INCORRECT_KEY\"" : "cps \"SP_INGAME_NEED_SECURITY_KEY\"" );
		G_Sound( self, CHAN_AUTO, self->soundPos1 );
		G_UseTargets2( self, activator, self->target2 );
		return;
	}
	// The target chain may immediately re-enter or remove the panel.
	self->use = NULL;
	self->r.svFlags &= ~SVF_PLAYER_USABLE;
	campaignKeys[slot][0] = 0;
	trap->SendServerCommand( -1, "cps \"SP_INGAME_SECURITY_KEY_UNLOCKEDDOOR\"" );
	G_Sound( self, CHAN_AUTO, self->soundPos2 );
	G_UseTargets( self, activator );
}

void SP_misc_security_panel( gentity_t *ent ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( ent );
		return;
	}
	ent->s.modelindex = G_ModelIndex( "models/map_objects/kejim/sec_panel.md3" );
	ent->soundPos1 = G_SoundIndex( "sound/movers/sec_panel_fail.mp3" );
	ent->soundPos2 = G_SoundIndex( "sound/movers/sec_panel_pass.mp3" );
	G_SetOrigin( ent, ent->s.origin );
	G_SetAngles( ent, ent->s.angles );
	VectorSet( ent->r.mins, -8, -8, -8 );
	VectorSet( ent->r.maxs, 8, 8, 8 );
	ent->r.contents = CONTENTS_SOLID;
	ent->r.svFlags |= SVF_PLAYER_USABLE;
	if ( ent->spawnflags & 128 ) {
		ent->flags |= FL_INACTIVE;
	}
	ent->use = Campaign_PanelUse;
	trap->LinkEntity( (sharedEntity_t *)ent );
}

static void Campaign_CheckVisible( gentity_t *self ) {
	self->nextthink = level.time + FRAMETIME * 2;
	if ( g_inCamera || (self->flags & FL_INACTIVE) ) {
		return;
	}
	for ( int i = 0; i < level.maxclients; ++i ) {
		gentity_t *player = &g_entities[i];
		vec3_t eye, dir, forward;
		if ( !Campaign_CanBeScriptPlayer( player ) || player->health <= 0 ||
			((self->spawnflags & 2) && !(player->client->ps.fd.forcePowersActive & (1 << FP_SEE))) ) {
			continue;
		}
		VectorCopy( player->client->ps.origin, eye );
		eye[2] += player->client->ps.viewheight;
		VectorSubtract( self->r.currentOrigin, eye, dir );
		AngleVectors( player->client->ps.viewangles, forward, NULL, NULL );
		if ( VectorNormalize( dir ) >= self->radius || DotProduct( forward, dir ) <= self->random ||
			!trap->InPVS( eye, self->r.currentOrigin ) ) {
			continue;
		}
		if ( !(self->spawnflags & 1) ) {
			trace_t tr;
			vec3_t mins = { -1, -1, -1 }, maxs = { 1, 1, 1 };
			trap->Trace( &tr, eye, mins, maxs, self->r.currentOrigin, i, MASK_OPAQUE, qfalse, 0, 0 );
			if ( tr.startsolid || tr.allsolid || tr.fraction < 1 ) {
				continue;
			}
		}
		if ( developer.integer ) {
			Com_Printf( "CAMPVISIBLE target=%s player=%d\n", self->target ? self->target : "", i );
		}
		self->nextthink = 0;
		G_UseTargets( self, player );
		if ( self->inuse && self->think == Campaign_CheckVisible ) {
			G_FreeEntity( self );
		}
		return;
	}
}

void SP_trigger_visible( gentity_t *ent ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( ent );
		return;
	}
	float fov;
	G_SpawnFloat( "fov", "0", &fov );
	ent->random = fov > 0 ? 1 - fov / 90.0f : 0.7f;
	if ( ent->radius <= 0 ) {
		ent->radius = 512;
	}
	if ( ent->spawnflags & 128 ) {
		ent->flags |= FL_INACTIVE;
	}
	G_SetOrigin( ent, ent->s.origin );
	ent->r.svFlags |= SVF_NOCLIENT;
	ent->think = Campaign_CheckVisible;
	ent->nextthink = level.time + FRAMETIME * 2;
	trap->LinkEntity( (sharedEntity_t *)ent );
}

// SP rack slots are single-use pickups. Use the normal item touch, prediction
// and inventory path, but skip MP floor placement, bobbing and respawn.
static void Campaign_RackItem( gentity_t *rack, gitem_t *item, float side, float height, int count ) {
	vec3_t forward, right, pos, angles;
	if ( !item ) {
		return;
	}
	gentity_t *piece = G_Spawn( qtrue );
	RegisterItem( item );
	piece->classname = (char *)item->classname;
	piece->item = item;
	piece->s.eType = ET_ITEM;
	piece->s.modelindex = ITEM_INDEX( item );
	piece->s.modelindex2 = CAMP_RACK_ITEM;
	piece->s.groundEntityNum = ENTITYNUM_WORLD;
	piece->flags |= FL_DROPPED_ITEM;
	piece->spawnflags = 1;
	piece->physicsBounce = 0.1f;
	piece->touch = Touch_Item;
	piece->r.contents = CONTENTS_TRIGGER;
	VectorSet( piece->r.maxs, 6.75f, 6.75f, 6.75f );
	VectorScale( piece->r.maxs, -1, piece->r.mins );
	VectorCopy( rack->s.angles, angles );
	AngleVectors( angles, forward, right, NULL );
	VectorMA( rack->s.origin, side, right, pos );
	pos[2] += height;
	if ( item->giType == IT_WEAPON ) {
		piece->s.eFlags |= EF_DROPPEDWEAPON;
		angles[YAW] += 180 + Q_flrand( -14, 14 );
		angles[PITCH] += Q_flrand( -4, 4 );
		angles[ROLL] += Q_flrand( -4, 4 );
		VectorMA( pos, Q_flrand( -2, 2 ), forward, pos );
	} else {
		angles[YAW] += 90 + Q_flrand( -4, 4 );
		VectorMA( pos, Q_flrand( -0.5f, 0.5f ), forward, pos );
		if ( item->giType == IT_AMMO ) {
			if ( item->giTag == AMMO_BLASTER ) {
				count = g_npcspskill.integer >= 2 ? 35 : 25;
			} else if ( g_npcspskill.integer >= 1 ) {
				count = count * (g_npcspskill.integer == 1 ? 3 : 2) / 4;
			}
		}
	}
	piece->count = count;
	G_SetOrigin( piece, pos );
	G_SetAngles( piece, angles );
	trap->LinkEntity( (sharedEntity_t *)piece );
}

void SP_CampaignRack( gentity_t *rack ) {
	static const struct {
		int flag;
		const char *ammo;
		weapon_t weapon;
		int rounds;
		float height;
	} types[] = {
		{ 1, "ammo_blaster", WP_BLASTER, 15, 23 },
		{ 2, "ammo_metallic_bolts", WP_REPEATER, 100, 24.5f },
		{ 32, "ammo_powercell", WP_NONE, 0, 0 },
		{ 4, "ammo_rockets", WP_ROCKET_LAUNCHER, 4, 25.5f }
	};
	int slots[3], n = 0, gun = -1;
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( rack );
		return;
	}
	const qboolean ammo = !Q_stricmp( rack->classname, "misc_model_ammo_rack" );
	int flags = rack->spawnflags;
	if ( !(flags & (ammo ? 39 : 7)) ) {
		flags |= 1;
	}
	for ( int i = 0; i < ARRAY_LEN( types ); ++i ) {
		if ( !(flags & types[i].flag) || (!ammo && types[i].weapon == WP_NONE) ) {
			continue;
		}
		if ( gun < 0 && types[i].weapon != WP_NONE ) {
			gun = i;
		}
		if ( n < 3 ) {
			slots[n++] = i;
		}
	}
	if ( !ammo || !(flags & 64) ) {
		while ( n < 3 ) {
			slots[n++] = slots[0];
		}
	}
	rack->s.modelindex = G_ModelIndex( ammo ? "models/map_objects/kejim/weaponsrung.md3" :
		"models/map_objects/kejim/weaponsrack.md3" );
	G_SetOrigin( rack, rack->s.origin );
	G_SetAngles( rack, rack->s.angles );
	G_SpawnVector( "mins", ammo ? "-14 -14 -4" : "-16 -6 0", rack->r.mins );
	G_SpawnVector( "maxs", ammo ? "14 14 30" : "16 7 47", rack->r.maxs );
	rack->r.contents = ammo ? CONTENTS_SHOTCLIP|CONTENTS_PLAYERCLIP|CONTENTS_MONSTERCLIP|CONTENTS_BOTCLIP : CONTENTS_SOLID;
	trap->LinkEntity( (sharedEntity_t *)rack );
	for ( int i = 0; i < n; ++i ) {
		int t = slots[i];
		if ( ammo ) {
			gitem_t *item = BG_FindItem( types[t].ammo );
			Campaign_RackItem( rack, item, (i - 1) * 8, 7, item ? item->quantity : 0 );
		} else {
			Campaign_RackItem( rack, BG_FindItemForWeapon( types[t].weapon ), (i - 1) * 9 + Q_flrand( -2, 2 ),
				types[t].height, types[t].rounds );
		}
	}
	if ( ammo ) {
		float side = Q_irand( 0, 1 ) ? 1 : -1;
		if ( (flags & 8) && gun >= 0 ) {
			Campaign_RackItem( rack, BG_FindItemForWeapon( types[gun].weapon ), side * Q_flrand( 4, 10 ),
				types[gun].height + 2.5f, types[gun].rounds );
		}
		if ( flags & 16 ) {
			Campaign_RackItem( rack, BG_FindItem( "item_medpak_instant" ), -side * Q_flrand( 4, 8 ), 24, 20 );
		}
	}
}

// Map-placed SP traps have different damage, beam extents and activation
// rules from the multiplayer weapon. Keep their authored target chains.
static void Campaign_MineExplode( gentity_t *self, qboolean shot ) {
	self->takedamage = qfalse;
	self->use = NULL;
	self->s.eFlags &= ~EF_FIRING;
	self->s.loopSound = 0;
	self->r.contents = 0;
	self->think = G_FreeEntity;
	self->nextthink = level.time + 50;
	if ( developer.integer ) {
		Com_Printf( "CAMPMINE explode id=%d shot=%d target=%s\n", self->s.number, shot, self->target ? self->target : "" );
	}
	G_PlayEffect( EFFECT_EXPLOSION_TRIPMINE, self->r.currentOrigin, self->movedir );
	G_RadiusDamage( self->r.currentOrigin, self, shot ? 30 : 90, shot ? 256 / 3 : 256,
		self, self, MOD_TRIP_MINE_SPLASH );
	if ( self->inuse && self->target ) {
		G_UseTargets( self, self );
	}
}

static void Campaign_MineDie( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod ) {
	Campaign_MineExplode( self, attacker && attacker->s.number < level.maxclients );
}

static void Campaign_MineThink( gentity_t *self ) {
	trace_t tr;
	vec3_t end;
	if ( !(self->s.eFlags & EF_FIRING) ) {
		G_Sound( self, CHAN_WEAPON, self->soundPos1 );
		self->s.loopSound = self->soundPos2;
		self->s.eFlags |= EF_FIRING;
	}
	self->nextthink = level.time + FRAMETIME;
	VectorMA( self->r.currentOrigin, 2048, self->movedir, end );
	trap->Trace( &tr, self->s.origin2, self->r.mins, self->r.maxs, end, self->s.number, MASK_SHOT, qfalse, 0, 0 );
	if ( tr.startsolid || g_entities[tr.entityNum].client ) {
		Campaign_MineExplode( self, qfalse );
	}
}

static void Campaign_MineToggle( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	if ( self->think == Campaign_MineThink ) {
		self->s.eFlags &= ~EF_FIRING;
		self->s.loopSound = 0;
		self->think = NULL;
		self->nextthink = 0;
	} else {
		self->think = Campaign_MineThink;
		self->nextthink = level.time + FRAMETIME;
		self->s.eFlags &= ~EF_NODRAW;
		self->r.contents = CONTENTS_SHOTCLIP;
		self->takedamage = qtrue;
	}
	trap->LinkEntity( (sharedEntity_t *)self );
}

void SP_misc_trip_mine( gentity_t *ent ) {
	trace_t tr;
	vec3_t forward, end, angles;
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( ent );
		return;
	}
	AngleVectors( ent->s.angles, forward, NULL, NULL );
	VectorMA( ent->s.origin, 128, forward, end );
	trap->Trace( &tr, ent->s.origin, NULL, NULL, end, ent->s.number, MASK_SHOT, qfalse, 0, 0 );
	if ( tr.startsolid || tr.allsolid || tr.fraction == 1 ) {
		Com_Printf( "CAMPMINE no mounting surface at %s\n", vtos( ent->s.origin ) );
		G_FreeEntity( ent );
		return;
	}
	RegisterItem( BG_FindItemForWeapon( WP_TRIP_MINE ) );
	ent->s.eType = ET_GENERAL;
	ent->s.weapon = WP_TRIP_MINE;
	ent->s.modelindex = G_ModelIndex( "models/weapons2/laser_trap/laser_trap_w.glm" );
	ent->s.modelGhoul2 = 1;
	ent->s.g2radius = 40;
	ent->s.time = -1;
	ent->s.eFlags |= EF_MISSILE_STICK;
	ent->soundPos1 = G_SoundIndex( "sound/weapons/laser_trap/warning.wav" );
	ent->soundPos2 = G_SoundIndex( "sound/weapons/laser_trap/hum_loop.wav" );
	ent->clipmask = MASK_SHOT;
	ent->r.contents = CONTENTS_SHOTCLIP;
	ent->takedamage = qtrue;
	ent->health = 15;
	ent->die = Campaign_MineDie;
	VectorSet( ent->r.mins, -4, -4, -4 );
	VectorSet( ent->r.maxs, 4, 4, 4 );
	G_SetOrigin( ent, tr.endpos );
	VectorCopy( tr.plane.normal, ent->movedir );
	VectorCopy( ent->movedir, ent->s.pos.trDelta );
	vectoangles( ent->movedir, angles );
	G_SetAngles( ent, angles );
	// Backtrace a beam-width box so the beam starts clear of the mounting wall.
	VectorMA( ent->r.currentOrigin, 32, ent->movedir, end );
	trap->Trace( &tr, end, ent->r.mins, ent->r.maxs, ent->r.currentOrigin, ent->s.number, MASK_SHOT, qfalse, 0, 0 );
	VectorCopy( tr.endpos, ent->s.origin2 );
	if ( ent->spawnflags & 2 ) {
		ent->r.svFlags |= SVF_BROADCAST;
	}
	if ( ent->targetname ) {
		ent->use = Campaign_MineToggle;
	}
	if ( ent->targetname && (ent->spawnflags & 4) ) {
		ent->s.eFlags |= EF_NODRAW;
		ent->r.contents = 0;
		ent->takedamage = qfalse;
	} else if ( !ent->targetname || (ent->spawnflags & 1) ) {
		Campaign_MineToggle( ent, ent, ent );
	}
	trap->LinkEntity( (sharedEntity_t *)ent );
}

// Wedge's planted charges and targeting beacons have different use cycles.
// Advance actual MD3 frames on the server so late joiners see the same state.
static void Campaign_DeviceFrame( gentity_t *self ) {
	if ( self->count == 0 ) { // Defusing a bomb plays frames 0..8 once.
		if ( ++self->s.frame >= 8 ) {
			self->think = NULL;
			return;
		}
	} else {
		if ( ++self->s.frame > 60 ) {
			self->s.frame = 31;
		}
		if ( self->s.frame == 30 ) {
			self->s.loopSound = self->noise_index;
		}
	}
	self->nextthink = level.time + 50;
}

static void Campaign_DeviceUse( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	const qboolean bomb = !Q_stricmp( self->classname, "misc_model_bomb_planted" );
	self->s.frame = 0;
	self->think = NULL;
	self->nextthink = 0;
	self->s.loopSound = 0;
	if ( self->count != 1 ) {
		self->count = 1;
		self->s.eFlags &= ~EF_NODRAW;
		self->r.contents = CONTENTS_SOLID;
		if ( bomb ) {
			self->s.loopSound = self->noise_index;
		}
	} else {
		self->count = 0;
		if ( bomb ) {
			self->use = NULL;
			self->r.svFlags &= ~SVF_PLAYER_USABLE;
			G_Sound( self, CHAN_AUTO, self->soundPos1 );
		} else {
			self->s.eFlags |= EF_NODRAW;
			self->r.contents = 0;
		}
	}
	if ( (bomb && !self->count) || (!bomb && self->count) ) {
		self->think = Campaign_DeviceFrame;
		self->nextthink = level.time + 50;
	}
	trap->LinkEntity( (sharedEntity_t *)self );
	if ( developer.integer ) {
		Com_Printf( "CAMPDEVICE id=%d bomb=%d active=%d\n", self->s.number, bomb, self->count );
	}
	if ( bomb && !self->count ) {
		G_UseTargets( self, activator );
	}
}

void SP_CampaignDevice( gentity_t *ent ) {
	int forceVisible;
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( ent );
		return;
	}
	const qboolean bomb = !Q_stricmp( ent->classname, "misc_model_bomb_planted" );
	ent->s.modelindex = G_ModelIndex( bomb ? "models/map_objects/factory/bomb_new_deact.md3" :
		"models/map_objects/wedge/beacon.md3" );
	ent->noise_index = G_SoundIndex( "sound/interface/ammocon_run" );
	if ( bomb ) {
		ent->soundPos1 = G_SoundIndex( "sound/weapons/overchargeend" );
	}
	VectorSet( ent->r.mins, -16, -16, 0 );
	VectorSet( ent->r.maxs, 16, 16, bomb ? 70 : 24 );
	G_SetOrigin( ent, ent->s.origin );
	G_SetAngles( ent, ent->s.angles );
	G_SpawnInt( "forcevisible", "0", &forceVisible );
	if ( forceVisible ) {
		ent->s.generic1 = CAMP_FORCE_VISIBLE;
		ent->r.svFlags |= SVF_BROADCAST;
	}
	ent->use = Campaign_DeviceUse;
	ent->r.svFlags |= SVF_PLAYER_USABLE;
	ent->s.eFlags |= EF_NODRAW;
	ent->count = 0;
	if ( ent->targetname ) {
		trap->LinkEntity( (sharedEntity_t *)ent );
	} else {
		Campaign_DeviceUse( ent, ent, ent );
	}
}

// SP resolves the target after map spawn. Retain the last endpoint for
// disposable info_nulls and follow surviving targets, including func_train.
static void Campaign_BeamFire( gentity_t *self ) {
	trace_t tr;
	vec3_t dir;
	if ( self->enemy && self->enemy->inuse && self->enemy->targetname &&
		!Q_stricmp( self->enemy->targetname, self->target ) ) {
		VectorCopy( self->enemy->r.currentOrigin, self->pos1 );
	} else {
		self->enemy = NULL;
	}
	VectorSubtract( self->pos1, self->r.currentOrigin, dir );
	VectorNormalize( dir );
	trap->Trace( &tr, self->r.currentOrigin, NULL, NULL, self->pos1, self->s.number, MASK_SHOT, qfalse, 0, 0 );
	if ( self->spawnflags & 2 ) {
		VectorCopy( self->pos1, self->s.origin2 );
		VectorScale( dir, -1, self->s.angles2 );
	} else {
		VectorCopy( tr.endpos, self->s.origin2 );
		VectorCopy( tr.plane.normal, self->s.angles2 );
		if ( tr.fraction == 1 ) {
			VectorScale( dir, -1, self->s.angles2 );
		}
	}
	self->s.time = level.time;
	self->s.eFlags &= ~EF_NODRAW;
	if ( self->damage > 0 && tr.entityNum < ENTITYNUM_WORLD && g_entities[tr.entityNum].takedamage ) {
		G_Damage( &g_entities[tr.entityNum], self, self->activator, dir, tr.endpos, self->damage,
			self->spawnflags & 4 ? DAMAGE_NO_KNOCKBACK : 0, MOD_UNKNOWN );
	}
}

static void Campaign_BeamThink( gentity_t *self ) {
	if ( self->wait < 0 || (self->spawnflags & 8) ) {
		self->think = NULL;
		self->nextthink = 0;
	} else {
		const int jitter = (int)self->random;
		int interval = (int)self->wait + Q_irand( -jitter, jitter );
		self->nextthink = level.time + (interval < 100 ? 100 : interval);
	}
	Campaign_BeamFire( self );
}

static void Campaign_BeamUse( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	self->activator = activator ? activator : self;
	if ( self->spawnflags & 8 ) {
		Campaign_BeamFire( self );
	} else if ( self->think ) {
		self->think = NULL;
		self->nextthink = 0;
		self->s.eFlags |= EF_NODRAW;
	} else {
		self->think = Campaign_BeamThink;
		self->nextthink = level.time + 50;
	}
}

static void Campaign_BeamLink( gentity_t *self ) {
	gentity_t *target = self->target ? G_Find( NULL, FOFS( targetname ), self->target ) : NULL;
	if ( !target ) {
		Com_Printf( "CAMPBEAM missing target at %s\n", vtos( self->s.origin ) );
		G_FreeEntity( self );
		return;
	}
	VectorCopy( target->r.currentOrigin, self->pos1 );
	if ( Q_stricmp( target->classname, "info_null" ) ) {
		self->enemy = target;
	}
	self->think = NULL;
	self->use = Campaign_BeamUse;
	if ( !(self->spawnflags & (1 | 8)) ) {
		self->think = Campaign_BeamThink;
		self->nextthink = level.time + 100;
	}
	if ( developer.integer ) {
		Com_Printf( "CAMPBEAM link=%s type=%s damage=%d\n", self->target, target->classname, self->damage );
	}
	trap->LinkEntity( (sharedEntity_t *)self );
}

void SP_fx_target_beam( gentity_t *ent ) {
	char *effect;
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( ent );
		return;
	}
	G_SetOrigin( ent, ent->s.origin );
	ent->s.generic1 = CAMP_TARGET_BEAM;
	ent->s.eFlags |= EF_NODRAW;
	ent->activator = ent;
	// SP's beam spawn reads "damage" explicitly, overriding the generic "dmg".
	G_SpawnInt( "damage", "0", &ent->damage );
	if ( !(ent->spawnflags & 16) ) {
		G_SpawnString( "fxFile2", "env/targ_beam_impact", &effect );
		ent->s.emplacedOwner = G_EffectIndex( effect );
	}
	ent->wait *= 1000;
	ent->random = fabsf( ent->random * 1000 );
	ent->think = Campaign_BeamLink;
	ent->nextthink = level.time + START_TIME_LINK_ENTS;
}
