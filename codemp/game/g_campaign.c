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
	Campaign_SaveLightSide();	// SP's G_WriteClientSessionData: the one objective that crosses levels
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
	trap->SendConsoleCommand( EXEC_APPEND, va( "%s %s\n", sv_cheats.integer ? "devmap" : "map", mapname ) );
}

static void Campaign_UIFrame( void ) {
	if ( campaignUI.failed && !campaignUI.restarting && level.time >= campaignUI.restartTime ) {
		G_CampaignRestartLevel();
	}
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
