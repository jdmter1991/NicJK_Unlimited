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

static vec3_t playerMins = { -15, -15, DEFAULT_MINS_2 };	// the player box (as g_client.c)
static vec3_t playerMaxs = { 15, 15, DEFAULT_MAXS_2 };
qboolean SpotWouldTelefrag3( vec3_t spot );	// g_client.c
void LogExit( const char *string );				// g_main.c
void G_DebugPrint( int printLevel, const char *format, ... );	// g_ICARUScb.c

static qboolean campaignCheckpoint;
static vec3_t campaignCheckpointOrigin;
static float campaignCheckpointYaw;
static char campaignSpawnTarget[MAX_QPATH];
static qboolean Campaign_Checkpoint( vec3_t origin, vec3_t angles );
static int campaignScriptPlayer;		// SP's level.spawntarget: where the previous map's level change sends us
static int campaignSpotFired[MAX_ENTITIESTOTAL / 32 + 1];	// (starts are logical entities: numbers past MAX_GENTITIES)	// spawn points whose targets have fired (once per map, as in SP)
static void Campaign_UIInit( void );
static void Campaign_UIFrame( void );
static void Campaign_SaveLightSide( void );
static void Campaign_SaveInit( qboolean transition );
static void Campaign_MenuOpen( const char *menu );
static void Campaign_Transition( const char *mapname, const char *spawntarget, qboolean menuSteps );
static qboolean campaignLeaving;	// the level change is on its way (a second one is ignored)
static qboolean Campaign_MenuIsOpen( void );
static void Campaign_SnapshotAll( void );
static void Campaign_SaveRestoreArrival( void );
static void Campaign_SaveFrame( void );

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
	campaignLeaving = qfalse;
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return;
	}
	{
		// SP's maptransition / loadtransition carry the players over; a plain "map" starts the campaign afresh
		// (SP's SV_Map_f clears playersave, tier_storyinfo and tiers_complete)
		const qboolean transition = trap->Cvar_VariableIntegerValue( "g_campaignTransition" ) ? qtrue : qfalse;
		trap->Cvar_Set( "g_campaignTransition", "" );
		if ( !transition ) {
			trap->Cvar_Set( "tier_storyinfo", "0" );
			trap->Cvar_Set( "tiers_complete", "" );
		}
		Campaign_SaveInit( transition );
	}
	trap->Cvar_VariableStringBuffer( "g_campaignSpawnTarget", campaignSpawnTarget, sizeof( campaignSpawnTarget ) );
	trap->Cvar_Set( "g_campaignSpawnTarget", "" );	// it belongs to this map load only
	if ( campaignSpawnTarget[0] ) {
		Com_Printf( "Campaign: arriving at spawn target \"%s\"\n", campaignSpawnTarget );
	}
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
				// reachable from the start, and room for a player (from a little above it: a start that touches the
				// floor would make every trace start solid, and everyone would spawn on the centre)
				vec3_t from;
				VectorCopy( center, from );
				from[2] += 4.0f;
				p[2] += 4.0f;
				trap->Trace( &tr, from, playerMins, playerMaxs, p, ENTITYNUM_NONE, MASK_PLAYERSOLID, qfalse, 0, 0 );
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
	if ( campaignLeaving || Campaign_MenuIsOpen() ) {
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
			if ( Campaign_FreeSpot( campaignCheckpointOrigin, spot ) ) {
				VectorSet( angles, 0, campaignCheckpointYaw, 0 );
				TeleportPlayer( player, spot, angles, 0 );	// 0: no exit velocity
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
		if ( Campaign_FreeSpot( dest, spot ) ) {
			VectorSet( angles, 0, yaw, 0 );
			TeleportPlayer( player, spot, angles, 0 );	// 0: no exit velocity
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
			Campaign_SetScriptName( &g_entities[i], "player" );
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
	// (SP's G_CheckPlayerDarkSide when LIGHTSIDE_OBJ fails - its player team and red saber - is not part of co-op;
	// the state itself crosses the levels and scripts read it with SET_OBJECTIVE_LIGHTSIDE)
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
g_campaignSave<client number> (a client keeps his number over a map change; one who leaves frees it). The sabers
are not in it: MP's sabers come from the player's own saber1 / saber2, which carry over by themselves.

A player who dies comes back as SP's reload would bring him: with what he had at the last checkpoint, or else at
his start on this level (SP's autosave on arriving).
==============================================================================
*/
#define CAMPAIGN_SAVE_VERSION	1
#define CAMPAIGN_SNAP_DELAY		2000	// the level start snapshot waits for what the start scripts give

typedef struct {
	qboolean	valid;
	int			health, armor;
	int			weapons, weapon;
	int			holdables, holdable;
	int			forceKnown, forcePower;
	int			ammo[AMMO_MAX];
	int			forceLevel[NUM_FORCE_POWERS];
} campaignLoadout_t;

static campaignLoadout_t campaignArrival[MAX_CLIENTS];	// brought from the previous level
static campaignLoadout_t campaignSnap[MAX_CLIENTS];		// SP's autosave: level start or the last checkpoint
static int campaignSnapTime[MAX_CLIENTS];				// when the level start snapshot is taken (0: done)

static void Campaign_Capture( gentity_t *ent, campaignLoadout_t *l ) {
	const gclient_t *client = ent->client;

	memset( l, 0, sizeof( *l ) );
	l->valid = qtrue;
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

static void Campaign_Apply( gentity_t *ent, const campaignLoadout_t *l ) {
	gclient_t *client = ent->client;
	int known = 0;

	client->ps.stats[STAT_WEAPONS] = l->weapons;
	client->ps.weapon = Campaign_HeldWeapon( l->weapons, l->weapon );
	client->ps.stats[STAT_HOLDABLE_ITEMS] = l->holdables;
	client->ps.stats[STAT_HOLDABLE_ITEM] = l->holdable;
	for ( int i = 0; i < AMMO_MAX; i++ ) {
		client->ps.ammo[i] = l->ammo[i];
	}
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		client->ps.fd.forcePowerLevel[i] = client->ps.fd.forcePowerBaseLevel[i] = Com_Clampi( FORCE_LEVEL_0, FORCE_LEVEL_3, l->forceLevel[i] );
		if ( client->ps.fd.forcePowerLevel[i] ) {
			known |= 1 << i;
		}
	}
	client->ps.fd.forcePowersKnown = l->forceKnown | known;
	client->ps.fd.forceUsingAdded = 0;
	if ( !( client->ps.fd.forcePowersKnown & ( 1 << client->ps.fd.forcePowerSelected ) ) ) {
		for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
			if ( client->ps.fd.forcePowersKnown & ( 1 << i ) ) {
				client->ps.fd.forcePowerSelected = i;
				break;
			}
		}
	}
	client->ps.fd.forcePower = Com_Clampi( 0, client->ps.fd.forcePowerMax, l->forcePower );
	ent->health = client->ps.stats[STAT_HEALTH] = l->health;
	client->ps.stats[STAT_ARMOR] = l->armor;
}

// compact text: version, the general values, then the ammo and the Force levels with their counts
static void Campaign_Serialize( const campaignLoadout_t *l, char *out, int outSize ) {
	out[0] = 0;
	if ( !l->valid ) {
		return;
	}
	Q_strcat( out, outSize, va( "%i %i %i %i %i %i %i %i %i %i", CAMPAIGN_SAVE_VERSION, l->health, l->armor, l->weapons,
		l->weapon, l->holdables, l->holdable, l->forceKnown, l->forcePower, AMMO_MAX ) );
	for ( int i = 0; i < AMMO_MAX; i++ ) {
		Q_strcat( out, outSize, va( " %i", l->ammo[i] ) );
	}
	Q_strcat( out, outSize, va( " %i", NUM_FORCE_POWERS ) );
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		Q_strcat( out, outSize, va( " %i", l->forceLevel[i] ) );
	}
}

static qboolean Campaign_ReadInt( const char **p, int *out ) {
	char *end;
	long v;
	while ( **p == ' ' ) {
		( *p )++;
	}
	v = strtol( *p, &end, 10 );
	if ( end == *p ) {
		return qfalse;
	}
	*p = end;
	*out = (int)v;
	return qtrue;
}

static qboolean Campaign_Parse( const char *s, campaignLoadout_t *l ) {
	int version, count, v;

	memset( l, 0, sizeof( *l ) );
	if ( !Campaign_ReadInt( &s, &version ) || version != CAMPAIGN_SAVE_VERSION
		|| !Campaign_ReadInt( &s, &l->health ) || !Campaign_ReadInt( &s, &l->armor )
		|| !Campaign_ReadInt( &s, &l->weapons ) || !Campaign_ReadInt( &s, &l->weapon )
		|| !Campaign_ReadInt( &s, &l->holdables ) || !Campaign_ReadInt( &s, &l->holdable )
		|| !Campaign_ReadInt( &s, &l->forceKnown ) || !Campaign_ReadInt( &s, &l->forcePower )
		|| !Campaign_ReadInt( &s, &count ) ) {
		return qfalse;
	}
	for ( int i = 0; i < count; i++ ) {
		if ( !Campaign_ReadInt( &s, &v ) ) {
			return qfalse;
		}
		if ( i < AMMO_MAX ) {
			l->ammo[i] = v;
		}
	}
	if ( !Campaign_ReadInt( &s, &count ) ) {
		return qfalse;
	}
	for ( int i = 0; i < count; i++ ) {
		if ( !Campaign_ReadInt( &s, &v ) ) {
			return qfalse;
		}
		if ( i < NUM_FORCE_POWERS ) {
			l->forceLevel[i] = v;
		}
	}
	l->health = Com_Clampi( 1, 999, l->health );
	l->valid = qtrue;
	return qtrue;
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
			carried++;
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

/*
==================
G_CampaignClientSpawn

From ClientSpawn (campaign, not a spectator), after MP's loadout: SP's ClientSpawn decides what the player has.
A player who comes back after dying gets his snapshot (the last checkpoint, or his start on this level). On his
first spawn on a level he gets what he brought from the previous level (Player_RestoreFromPrevLevel) - and unless
the start has KEEP_PREV (1), full health, armor and Force, as SP - or, new to the campaign, SP's start: the saber,
or the stun baton with STUN_BATON (32), full health and armor (none at a KEEP_PREV start); MP's fists stay. A start
with NOWEAPON (64) takes every weapon away, also brought ones (academy1, t2_dpred). The Force levels of a new player
are his MP Force setup.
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
		return;
	}

	if ( campaignArrival[n].valid ) {
		Campaign_Apply( ent, &campaignArrival[n] );
		if ( !( flags & 1 ) ) {	// not KEEP_PREV
			ent->health = client->ps.stats[STAT_HEALTH] = client->ps.stats[STAT_ARMOR] = client->ps.stats[STAT_MAX_HEALTH];
			client->ps.fd.forcePower = client->ps.fd.forcePowerMax;
		}
	} else {
		client->ps.stats[STAT_WEAPONS] = ( 1 << WP_MELEE ) | ( ( flags & 32 ) ? ( 1 << WP_STUN_BATON ) : ( 1 << WP_SABER ) );
		client->ps.weapon = ( flags & 32 ) ? WP_STUN_BATON : WP_SABER;
		client->ps.stats[STAT_HOLDABLE_ITEMS] = 0;
		client->ps.stats[STAT_HOLDABLE_ITEM] = 0;
		ent->health = client->ps.stats[STAT_HEALTH] = client->ps.stats[STAT_MAX_HEALTH];
		client->ps.stats[STAT_ARMOR] = ( flags & 1 ) ? 0 : client->ps.stats[STAT_MAX_HEALTH];
		client->ps.fd.forcePower = client->ps.fd.forcePowerMax;
	}
	if ( flags & 64 ) {	// NOWEAPON
		client->ps.stats[STAT_WEAPONS] = 1 << WP_MELEE;
		client->ps.weapon = WP_MELEE;
	}
	Campaign_Capture( ent, &campaignSnap[n] );
	campaignSnapTime[n] = level.time + CAMPAIGN_SNAP_DELAY;
}

// a player left: his slot starts afresh
void G_CampaignClientDisconnect( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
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
MP's UI has none of these screens, so the game runs them: every player gets the choices in the console and picks
with /mission, /forcepoint and /loadout; the players are held (SP's game is paused in the menu). The first mission
any player picks goes; it starts CAMPAIGN_MENU_GO later (time for the others' picks), or at once with /mission go.
Without a pick the first mission on offer starts after CAMPAIGN_MENU_WAIT. The saber style and saber screens are
MP's own saber setup (userinfo saber1 / saber2, the style keys).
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
	int			chosen;				// -1: none yet
	int			openTime, goTime;
	int			forcePick[MAX_CLIENTS];		// campaignForceChoices index + 1
	int			weaponPick[MAX_CLIENTS][3];	// campaignWeaponChoices index + 1: two weapons, one throwable
} campaignMenu;

static qboolean Campaign_MenuIsOpen( void ) {
	return campaignMenu.open;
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
		trap->SendServerCommand( clientNum, "print \"  /loadout <up to two of blaster disruptor bowcaster demp2 repeater flechette concussion rocket> [thermal|detpack|tripmine]: saber and pistol always\n\"" );
	}
}

static void Campaign_MenuChoose( int choice, gentity_t *by ) {
	campaignMenu.chosen = choice;
	campaignMenu.goTime = level.time + CAMPAIGN_MENU_GO;
	trap->SendServerCommand( -1, va( "print \"Campaign: %s%s picked %s - it starts in %i seconds\n\"",
		by ? by->client->pers.netname : "the server", S_COLOR_WHITE, campaignMenu.choices[choice], CAMPAIGN_MENU_GO / 1000 ) );
	if ( campaignMenu.tierMission[choice] ) {
		// SP's briefing text of the mission (strings BRIEFINGS_<MAP>)
		trap->SendServerCommand( -1, va( "cps \"BRIEFINGS_%s\"", campaignMenu.choices[choice] ) );
	}
}

static void Campaign_MenuOpen( const char *menu ) {
	const int story = trap->Cvar_VariableIntegerValue( "tier_storyinfo" );
	int tier = -1;

	memset( &campaignMenu, 0, sizeof( campaignMenu ) );
	campaignMenu.chosen = -1;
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
		Campaign_MenuAdd( campaignWeaponStory[w - 1], qfalse );
	} else if ( !Q_stricmp( menu, "saberstyleMenu" ) ) {
		trap->Cvar_Set( "tier_storyinfo", "7" );
		trap->Cvar_Set( "storyhead", "protocol" );
		tier = 1;
	} else if ( !Q_stricmp( menu, "saberMenu" ) ) {
		trap->Cvar_Set( "tier_storyinfo", "13" );
		trap->Cvar_Set( "storyhead", "kyle" );
		tier = 2;
	} else {
		Com_Printf( S_COLOR_YELLOW "Campaign: menu \"%s\" is not one of SP's between-levels menus\n", menu );
		return;
	}

	if ( tier >= 0 ) {
		Campaign_MenuAddTier( tier );
		if ( ( story == 5 || story == 11 || story == 17 ) && campaignMenu.tierMission[0] ) {
			Campaign_MenuAdd( campaignTierStory[tier], qfalse );	// or go on with the story
		}
	}
	if ( !campaignMenu.numChoices ) {
		return;
	}
	if ( campaignMenu.numChoices == 1 && !campaignMenu.tierMission[0] && !campaignMenu.weaponSelect ) {
		Campaign_Transition( campaignMenu.choices[0], "", qfalse );	// nothing to pick
		return;
	}

	campaignMenu.open = qtrue;
	campaignMenu.openTime = level.time;
	if ( campaignMenu.weaponSelect ) {
		campaignMenu.chosen = 0;	// the mission is set, only the weapons to pick
		campaignMenu.goTime = level.time + CAMPAIGN_MENU_WAIT / 3;
	}
	player_locked = qtrue;	// SP's game is paused while its menu is up
	Com_Printf( "Campaign: menu %s (tier_storyinfo %i)\n", menu, story );
	trap->SendServerCommand( -1, "cp \"Mission complete - pick what comes next in the console\n(/mission, /forcepoint, /loadout)\"" );
	Campaign_MenuPrint( -1 );
}

// SP's ingameForceSelect and ingameWpnSelect on the state the player takes to the next level
static void Campaign_MenuApply( int n, campaignLoadout_t *l ) {
	const qboolean tierMission = campaignMenu.chosen >= 0 && campaignMenu.tierMission[campaignMenu.chosen];

	if ( !l->valid || !campaignMenu.open ) {
		return;
	}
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
		Campaign_Serialize( &l, s, sizeof( s ) );
		trap->Cvar_Set( va( "g_campaignSave%i", i ), s );
		if ( s[0] ) {
			saved++;
		}
	}
	campaignLeaving = qtrue;
	campaignMenu.open = qfalse;
	Com_Printf( "Campaign: to %s (%i player state(s) saved)\n", mapname, saved );
	if ( campaignScriptPlayer >= 0 && g_entities[campaignScriptPlayer].client ) {
		// the next map's "player" NPCs (the player's double in its cinematics) spawn before anyone has reconnected
		char userinfo[MAX_INFO_STRING];
		trap->GetUserinfo( campaignScriptPlayer, userinfo, sizeof( userinfo ) );
		trap->Cvar_Set( "g_campaignPlayerModel", Info_ValueForKey( userinfo, "model" ) );
	}
	trap->Cvar_Set( "g_campaignTransition", "1" );
	trap->Cvar_Set( "g_campaignSpawnTarget", spawntarget ? spawntarget : "" );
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
	if ( campaignMenu.chosen < 0 && level.time >= campaignMenu.openTime + CAMPAIGN_MENU_WAIT ) {
		Campaign_MenuChoose( 0, NULL );
	}
	if ( campaignMenu.chosen >= 0 && level.time >= campaignMenu.goTime ) {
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
qboolean G_CampaignClientCommand( gentity_t *ent, const char *cmd ) {
	const int n = ent - g_entities;
	char arg[MAX_TOKEN_CHARS];

	if ( level.gametype != GT_SINGLE_PLAYER ) {
		return qfalse;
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
