/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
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

//====================================================================================
//
//rww - ICARUS callback file, all that can be handled within vm's is handled in here.
//
//====================================================================================

#include "qcommon/q_shared.h"
#include "bg_public.h"
#include "b_local.h"
#include "icarus/Q3_Interface.h"
#include "icarus/Q3_Registers.h"
#include "g_nav.h"
#include "bg_campaign.h"	// NicJK campaign: SP's campaign screens (g_campaign.c)

qboolean BG_SabersOff( playerState_t *ps );
extern stringID_table_t WPTable[];
extern stringID_table_t BSTable[];
// NicJK campaign: what SP's sets use from the rest of the game module
extern stringID_table_t TeamTable[];
static qboolean player_weapons_locked = qfalse;	// SP's FL_LOCK_PLAYER_WEAPONS on the player (SET_LOCK_PLAYER_WEAPONS)
saber_colors_t TranslateSaberColor( const char *name );
void WP_SetSaber( int entNum, saberInfo_t *sabers, int saberNum, const char *saberName );
qboolean G_SetSaber( gentity_t *ent, int saberNum, char *saberName, qboolean siegeOverride );
qboolean G_SaberModelSetup( gentity_t *ent );
qboolean saberKnockOutOfHand( gentity_t *saberent, gentity_t *saberOwner, vec3_t velocity );
void saberKnockDown( gentity_t *saberent, gentity_t *saberOwner, gentity_t *other );
void G_GetDismemberBolt( gentity_t *self, vec3_t boltPoint, int limbType );
void G_Dismember( gentity_t *ent, gentity_t *enemy, vec3_t point, int limbType, float limbRollBase, float limbPitchBase, int deathAnim, qboolean postDeath );
void G_SoundOnEnt( gentity_t *ent, soundChannel_t channel, const char *soundPath );


//This is a hack I guess. It's because we can't include the file this enum is in
//unless we're using cpp. But we need it for the interpreter stuff.
//In any case, DO NOT modify this enum.

// Hack++
// This code is compiled as C++ on Xbox. We could try and rig something above
// so that we only get the C version of the includes (no full Icarus) in that
// scenario, but I think we'll just try to leave this out instead.
//#if defined(__linux__) && defined(__GCC__) || !defined(__linux__)
enum
{
	TK_EOF = -1,
	TK_UNDEFINED,
	TK_COMMENT,
	TK_EOL,
	TK_CHAR,
	TK_STRING,
	TK_INT,
	TK_INTEGER = TK_INT,
	TK_FLOAT,
	TK_IDENTIFIER,
	TK_USERDEF,
};
//#endif

#include "icarus/interpreter.h"

extern stringID_table_t animTable [MAX_ANIMATIONS+1];

stringID_table_t setTable[] =
{
	ENUM2STRING(SET_SPAWNSCRIPT),//0
	ENUM2STRING(SET_USESCRIPT),
	ENUM2STRING(SET_AWAKESCRIPT),
	ENUM2STRING(SET_ANGERSCRIPT),
	ENUM2STRING(SET_ATTACKSCRIPT),
	ENUM2STRING(SET_VICTORYSCRIPT),
	ENUM2STRING(SET_PAINSCRIPT),
	ENUM2STRING(SET_FLEESCRIPT),
	ENUM2STRING(SET_DEATHSCRIPT),
	ENUM2STRING(SET_DELAYEDSCRIPT),
	ENUM2STRING(SET_BLOCKEDSCRIPT),
	ENUM2STRING(SET_FFIRESCRIPT),
	ENUM2STRING(SET_FFDEATHSCRIPT),
	ENUM2STRING(SET_MINDTRICKSCRIPT),
	ENUM2STRING(SET_NO_MINDTRICK),
	ENUM2STRING(SET_ORIGIN),
	ENUM2STRING(SET_TELEPORT_DEST),
	ENUM2STRING(SET_ANGLES),
	ENUM2STRING(SET_XVELOCITY),
	ENUM2STRING(SET_YVELOCITY),
	ENUM2STRING(SET_ZVELOCITY),
	ENUM2STRING(SET_Z_OFFSET),
	ENUM2STRING(SET_ENEMY),
	ENUM2STRING(SET_LEADER),
	ENUM2STRING(SET_NAVGOAL),
	ENUM2STRING(SET_ANIM_UPPER),
	ENUM2STRING(SET_ANIM_LOWER),
	ENUM2STRING(SET_ANIM_BOTH),
	ENUM2STRING(SET_ANIM_HOLDTIME_LOWER),
	ENUM2STRING(SET_ANIM_HOLDTIME_UPPER),
	ENUM2STRING(SET_ANIM_HOLDTIME_BOTH),
	ENUM2STRING(SET_PLAYER_TEAM),
	ENUM2STRING(SET_ENEMY_TEAM),
	ENUM2STRING(SET_BEHAVIOR_STATE),
	ENUM2STRING(SET_BEHAVIOR_STATE),
	ENUM2STRING(SET_HEALTH),
	ENUM2STRING(SET_ARMOR),
	ENUM2STRING(SET_DEFAULT_BSTATE),
	ENUM2STRING(SET_CAPTURE),
	ENUM2STRING(SET_DPITCH),
	ENUM2STRING(SET_DYAW),
	ENUM2STRING(SET_EVENT),
	ENUM2STRING(SET_TEMP_BSTATE),
	ENUM2STRING(SET_COPY_ORIGIN),
	ENUM2STRING(SET_VIEWTARGET),
	ENUM2STRING(SET_WEAPON),
	ENUM2STRING(SET_ITEM),
	ENUM2STRING(SET_WALKSPEED),
	ENUM2STRING(SET_RUNSPEED),
	ENUM2STRING(SET_YAWSPEED),
	ENUM2STRING(SET_AGGRESSION),
	ENUM2STRING(SET_AIM),
	ENUM2STRING(SET_FRICTION),
	ENUM2STRING(SET_GRAVITY),
	ENUM2STRING(SET_IGNOREPAIN),
	ENUM2STRING(SET_IGNOREENEMIES),
	ENUM2STRING(SET_IGNOREALERTS),
	ENUM2STRING(SET_DONTSHOOT),
	ENUM2STRING(SET_DONTFIRE),
	ENUM2STRING(SET_LOCKED_ENEMY),
	ENUM2STRING(SET_NOTARGET),
	ENUM2STRING(SET_LEAN),
	ENUM2STRING(SET_CROUCHED),
	ENUM2STRING(SET_WALKING),
	ENUM2STRING(SET_RUNNING),
	ENUM2STRING(SET_CHASE_ENEMIES),
	ENUM2STRING(SET_LOOK_FOR_ENEMIES),
	ENUM2STRING(SET_FACE_MOVE_DIR),
	ENUM2STRING(SET_ALT_FIRE),
	ENUM2STRING(SET_DONT_FLEE),
	ENUM2STRING(SET_FORCED_MARCH),
	ENUM2STRING(SET_NO_RESPONSE),
	ENUM2STRING(SET_NO_COMBAT_TALK),
	ENUM2STRING(SET_NO_ALERT_TALK),
	ENUM2STRING(SET_UNDYING),
	ENUM2STRING(SET_TREASONED),
	ENUM2STRING(SET_DISABLE_SHADER_ANIM),
	ENUM2STRING(SET_SHADER_ANIM),
	ENUM2STRING(SET_INVINCIBLE),
	ENUM2STRING(SET_NOAVOID),
	ENUM2STRING(SET_SHOOTDIST),
	ENUM2STRING(SET_TARGETNAME),
	ENUM2STRING(SET_TARGET),
	ENUM2STRING(SET_TARGET2),
	ENUM2STRING(SET_LOCATION),
	ENUM2STRING(SET_PAINTARGET),
	ENUM2STRING(SET_TIMESCALE),
	ENUM2STRING(SET_VISRANGE),
	ENUM2STRING(SET_EARSHOT),
	ENUM2STRING(SET_VIGILANCE),
	ENUM2STRING(SET_HFOV),
	ENUM2STRING(SET_VFOV),
	ENUM2STRING(SET_DELAYSCRIPTTIME),
	ENUM2STRING(SET_FORWARDMOVE),
	ENUM2STRING(SET_RIGHTMOVE),
	ENUM2STRING(SET_LOCKYAW),
	ENUM2STRING(SET_SOLID),
	ENUM2STRING(SET_CAMERA_GROUP),
	ENUM2STRING(SET_CAMERA_GROUP_Z_OFS),
	ENUM2STRING(SET_CAMERA_GROUP_TAG),
	ENUM2STRING(SET_LOOK_TARGET),
	ENUM2STRING(SET_ADDRHANDBOLT_MODEL),
	ENUM2STRING(SET_REMOVERHANDBOLT_MODEL),
	ENUM2STRING(SET_ADDLHANDBOLT_MODEL),
	ENUM2STRING(SET_REMOVELHANDBOLT_MODEL),
	ENUM2STRING(SET_FACEAUX),
	ENUM2STRING(SET_FACEBLINK),
	ENUM2STRING(SET_FACEBLINKFROWN),
	ENUM2STRING(SET_FACEFROWN),
	ENUM2STRING(SET_FACENORMAL),
	ENUM2STRING(SET_FACEEYESCLOSED),
	ENUM2STRING(SET_FACEEYESOPENED),
	ENUM2STRING(SET_SCROLLTEXT),
	ENUM2STRING(SET_LCARSTEXT),
	ENUM2STRING(SET_SCROLLTEXTCOLOR),
	ENUM2STRING(SET_CAPTIONTEXTCOLOR),
	ENUM2STRING(SET_CENTERTEXTCOLOR),
	ENUM2STRING(SET_PLAYER_USABLE),
	ENUM2STRING(SET_STARTFRAME),
	ENUM2STRING(SET_ENDFRAME),
	ENUM2STRING(SET_ANIMFRAME),
	ENUM2STRING(SET_LOOP_ANIM),
	ENUM2STRING(SET_INTERFACE),
	ENUM2STRING(SET_SHIELDS),
	ENUM2STRING(SET_NO_KNOCKBACK),
	ENUM2STRING(SET_INVISIBLE),
	ENUM2STRING(SET_VAMPIRE),
	ENUM2STRING(SET_FORCE_INVINCIBLE),
	ENUM2STRING(SET_GREET_ALLIES),
	ENUM2STRING(SET_PLAYER_LOCKED),
	ENUM2STRING(SET_LOCK_PLAYER_WEAPONS),
	ENUM2STRING(SET_NO_IMPACT_DAMAGE),
	ENUM2STRING(SET_PARM1),
	ENUM2STRING(SET_PARM2),
	ENUM2STRING(SET_PARM3),
	ENUM2STRING(SET_PARM4),
	ENUM2STRING(SET_PARM5),
	ENUM2STRING(SET_PARM6),
	ENUM2STRING(SET_PARM7),
	ENUM2STRING(SET_PARM8),
	ENUM2STRING(SET_PARM9),
	ENUM2STRING(SET_PARM10),
	ENUM2STRING(SET_PARM11),
	ENUM2STRING(SET_PARM12),
	ENUM2STRING(SET_PARM13),
	ENUM2STRING(SET_PARM14),
	ENUM2STRING(SET_PARM15),
	ENUM2STRING(SET_PARM16),
	ENUM2STRING(SET_DEFEND_TARGET),
	ENUM2STRING(SET_WAIT),
	ENUM2STRING(SET_COUNT),
	ENUM2STRING(SET_SHOT_SPACING),
	ENUM2STRING(SET_VIDEO_PLAY),
	ENUM2STRING(SET_VIDEO_FADE_IN),
	ENUM2STRING(SET_VIDEO_FADE_OUT),
	ENUM2STRING(SET_REMOVE_TARGET),
	ENUM2STRING(SET_LOADGAME),
	ENUM2STRING(SET_MENU_SCREEN),
	ENUM2STRING(SET_OBJECTIVE_SHOW),
	ENUM2STRING(SET_OBJECTIVE_HIDE),
	ENUM2STRING(SET_OBJECTIVE_SUCCEEDED),
	ENUM2STRING(SET_OBJECTIVE_FAILED),
	ENUM2STRING(SET_MISSIONFAILED),
	ENUM2STRING(SET_TACTICAL_SHOW),
	ENUM2STRING(SET_TACTICAL_HIDE),
	ENUM2STRING(SET_FOLLOWDIST),
	ENUM2STRING(SET_SCALE),
	ENUM2STRING(SET_OBJECTIVE_CLEARALL),
	ENUM2STRING(SET_MISSIONSTATUSTEXT),
	ENUM2STRING(SET_WIDTH),
	ENUM2STRING(SET_CLOSINGCREDITS),
	ENUM2STRING(SET_SKILL),
	ENUM2STRING(SET_MISSIONSTATUSTIME),
	ENUM2STRING(SET_FULLNAME),
	ENUM2STRING(SET_FORCE_HEAL_LEVEL),
	ENUM2STRING(SET_FORCE_JUMP_LEVEL),
	ENUM2STRING(SET_FORCE_SPEED_LEVEL),
	ENUM2STRING(SET_FORCE_PUSH_LEVEL),
	ENUM2STRING(SET_FORCE_PULL_LEVEL),
	ENUM2STRING(SET_FORCE_MINDTRICK_LEVEL),
	ENUM2STRING(SET_FORCE_GRIP_LEVEL),
	ENUM2STRING(SET_FORCE_LIGHTNING_LEVEL),
	ENUM2STRING(SET_SABER_THROW),
	ENUM2STRING(SET_SABER_DEFENSE),
	ENUM2STRING(SET_SABER_OFFENSE),
	ENUM2STRING(SET_VIEWENTITY),
	ENUM2STRING(SET_WATCHTARGET),
	ENUM2STRING(SET_SABERACTIVE),
	ENUM2STRING(SET_ADJUST_AREA_PORTALS),
	ENUM2STRING(SET_DMG_BY_HEAVY_WEAP_ONLY),
	ENUM2STRING(SET_SHIELDED),
	ENUM2STRING(SET_NO_GROUPS),
	ENUM2STRING(SET_FIRE_WEAPON),
	ENUM2STRING(SET_INACTIVE),
	ENUM2STRING(SET_FUNC_USABLE_VISIBLE),
	ENUM2STRING(SET_MISSION_STATUS_SCREEN),
	ENUM2STRING(SET_END_SCREENDISSOLVE),
	ENUM2STRING(SET_LOOPSOUND),
	ENUM2STRING(SET_ICARUS_FREEZE),
	ENUM2STRING(SET_ICARUS_UNFREEZE),
	ENUM2STRING(SET_USE_CP_NEAREST),
	ENUM2STRING(SET_MORELIGHT),
	ENUM2STRING(SET_CINEMATIC_SKIPSCRIPT),
	ENUM2STRING(SET_NO_FORCE),
	ENUM2STRING(SET_NO_FALLTODEATH),
	ENUM2STRING(SET_DISMEMBERABLE),
	ENUM2STRING(SET_NO_ACROBATICS),
	ENUM2STRING(SET_MUSIC_STATE),
	ENUM2STRING(SET_USE_SUBTITLES),
	ENUM2STRING(SET_CLEAN_DAMAGING_ENTS),
	ENUM2STRING(SET_HUD),
	// NicJK campaign: the SP set names (OpenJK code/game/Q3_Interface.cpp setTable)
	ENUM2STRING(SET_RAILCENTERTRACKLOCKED),
	ENUM2STRING(SET_RAILCENTERTRACKUNLOCKED),
	ENUM2STRING(SET_SKIN),
	ENUM2STRING(SET_SABER1),
	ENUM2STRING(SET_SABER2),
	ENUM2STRING(SET_PLAYERMODEL),
	ENUM2STRING(SET_VEHICLE),
	ENUM2STRING(SET_SECURITY_KEY),
	ENUM2STRING(SET_CENTERTEXT),
	ENUM2STRING(SET_SABER_ORIGIN),
	ENUM2STRING(SET_FACESMILE),
	ENUM2STRING(SET_FACEGLAD),
	ENUM2STRING(SET_FACEHAPPY),
	ENUM2STRING(SET_FACESHOCKED),
	ENUM2STRING(SET_RENDER_CULL_RADIUS),
	ENUM2STRING(SET_DISTSQRD_TO_PLAYER),
	ENUM2STRING(SET_SABER1BLADEON),
	ENUM2STRING(SET_SABER1BLADEOFF),
	ENUM2STRING(SET_SABER2BLADEON),
	ENUM2STRING(SET_SABER2BLADEOFF),
	ENUM2STRING(SET_DAMAGEENTITY),
	ENUM2STRING(SET_FIRE_WEAPON_NO_ANIM),
	ENUM2STRING(SET_SAFE_REMOVE),
	ENUM2STRING(SET_BOBA_JET_PACK),
	ENUM2STRING(SET_NO_PVS_CULL),
	ENUM2STRING(SET_CLOAK),
	ENUM2STRING(SET_FORCE_HEAL),
	ENUM2STRING(SET_FORCE_SPEED),
	ENUM2STRING(SET_FORCE_PUSH),
	ENUM2STRING(SET_FORCE_PUSH_FAKE),
	ENUM2STRING(SET_FORCE_PULL),
	ENUM2STRING(SET_FORCE_MIND_TRICK),
	ENUM2STRING(SET_FORCE_GRIP),
	ENUM2STRING(SET_FORCE_LIGHTNING),
	ENUM2STRING(SET_FORCE_SABERTHROW),
	ENUM2STRING(SET_FORCE_RAGE),
	ENUM2STRING(SET_FORCE_PROTECT),
	ENUM2STRING(SET_FORCE_ABSORB),
	ENUM2STRING(SET_FORCE_DRAIN),
	ENUM2STRING(SET_WINTER_GEAR),
	ENUM2STRING(SET_NO_ANGLES),
	ENUM2STRING(SET_FORCE_RAGE_LEVEL),
	ENUM2STRING(SET_FORCE_PROTECT_LEVEL),
	ENUM2STRING(SET_FORCE_ABSORB_LEVEL),
	ENUM2STRING(SET_FORCE_DRAIN_LEVEL),
	ENUM2STRING(SET_FORCE_SIGHT_LEVEL),
	ENUM2STRING(SET_SABER1_COLOR1),
	ENUM2STRING(SET_SABER1_COLOR2),
	ENUM2STRING(SET_SABER2_COLOR1),
	ENUM2STRING(SET_SABER2_COLOR2),
	ENUM2STRING(SET_DISMEMBER_LIMB),
	ENUM2STRING(SET_OBJECTIVE_SUCCEEDED_NO_UPDATE),
	ENUM2STRING(SET_OBJECTIVE_LIGHTSIDE),

//FIXME: add BOTH_ attributes here too
	{"",	SET_},
};

void Q3_TaskIDClear( int *taskID )
{
	*taskID = -1;
}

void G_DebugPrint( int printLevel, const char *format, ... )
{
	va_list		argptr;
	char		text[1024] = {0};

	//Don't print messages they don't want to see
	//if ( g_ICARUSDebug->integer < level )
	if (developer.integer != 2)
		return;

	va_start( argptr, format );
	Q_vsnprintf(text, sizeof( text ), format, argptr );
	va_end( argptr );

	//Add the color formatting
	switch ( printLevel )
	{
		case WL_ERROR:
			Com_Printf ( S_COLOR_RED"ERROR: %s", text );
			break;

		case WL_WARNING:
			Com_Printf ( S_COLOR_YELLOW"WARNING: %s", text );
			break;

		case WL_DEBUG:
			{
				int		entNum;
				char	*buffer;

				entNum = atoi( text );

				//if ( ( ICARUS_entFilter >= 0 ) && ( ICARUS_entFilter != entNum ) )
				//	return;

				buffer = (char *) text;
				buffer += 5;

				if ( ( entNum < 0 ) || ( entNum >= MAX_GENTITIES ) )
					entNum = 0;

				Com_Printf ( S_COLOR_BLUE"DEBUG: %s(%d): %s\n", g_entities[entNum].script_targetname, entNum, buffer );
				break;
			}
		default:
		case WL_VERBOSE:
			Com_Printf ( S_COLOR_GREEN"INFO: %s", text );
			break;
	}
}

/*
-------------------------
Q3_GetAnimLower
-------------------------
*/
static char *Q3_GetAnimLower( gentity_t *ent )
{
	int anim = 0;

	if ( ent->client == NULL )
	{
		G_DebugPrint( WL_WARNING, "Q3_GetAnimLower: attempted to read animation state off non-client!\n" );
		return NULL;
	}

	anim = ent->client->ps.legsAnim;

	return (char *)animTable[anim].name;
}

/*
-------------------------
Q3_GetAnimUpper
-------------------------
*/
static char *Q3_GetAnimUpper( gentity_t *ent )
{
	int anim = 0;

	if ( ent->client == NULL )
	{
		G_DebugPrint( WL_WARNING, "Q3_GetAnimUpper: attempted to read animation state off non-client!\n" );
		return NULL;
	}

	anim = ent->client->ps.torsoAnim;

	return (char *)animTable[anim].name;
}

/*
-------------------------
Q3_GetAnimBoth
-------------------------
*/
static char *Q3_GetAnimBoth( gentity_t *ent )
{
 	char	*lowerName, *upperName;

	lowerName = Q3_GetAnimLower( ent );
	upperName = Q3_GetAnimUpper( ent );

	if ( !lowerName || !lowerName[0] )
	{
		G_DebugPrint( WL_WARNING, "Q3_GetAnimBoth: NULL legs animation string found!\n" );
		return NULL;
	}

	if ( !upperName || !upperName[0] )
	{
		G_DebugPrint( WL_WARNING, "Q3_GetAnimBoth: NULL torso animation string found!\n" );
		return NULL;
	}

	if ( Q_stricmp( lowerName, upperName ) )
	{
#ifdef _DEBUG	// sigh, cut down on tester reports that aren't important
		G_DebugPrint( WL_WARNING, "Q3_GetAnimBoth: legs and torso animations did not match : returning legs\n" );
#endif
	}

	return lowerName;
}


/*
==============================================================================
NicJK campaign: completing the ICARUS tasks MP started but never finished (SP g_main.cpp G_CheckTasksCompleted and
bg_panimate.cpp) - without this a script waiting on a voice line or an animation waits forever.
==============================================================================
*/
extern qboolean G_CampaignIsAcademy( void );
static int icarusVoiceDoneTime[MAX_ENTITIESTOTAL];	// (logical entities too: script runners play lines)

// The single-player mixer signals completion on the tick following
// the last audio frame, both in cinematics and during ordinary dialogue.
// sound/null is the explicit request to stop a voice channel.
static int G_CampaignVoiceWait( const char *path, int ms, qboolean academy, qboolean inCamera )
{
	if ( academy && !Q_stricmp( path, "sound/null" ) )
		return 50;
	if ( ms <= 0 )
		return 500;
	return ( ( ms + 49 ) / 50 + ( academy || inCamera ? 1 : 2 ) ) * 50;
}

// Dialogue is variable-rate Layer III. Raven's Xing headers can report zero
// frames. Walk complete frames, and use the mono PCM byte count written by
// the game's encoder when it agrees to within one frame of decoder padding.
static int G_VoiceMp3Ms( const byte *data, int len, qboolean streamVoice ) {
	static const int rates[] = { 44100, 48000, 32000 };
	static const int bitrates[2][16] = {
		{ 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 },
		{ 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 } };
	const int encodedBytes = len;
	qboolean mono = qtrue;
	int i = 0, hz = 0, samples = 0, pcm = 0;
	if ( len >= 128 && !memcmp( data + len - 128, "TAG", 3 ) ) {
		const byte *album = data + len - 128 + 63;
		if ( !memcmp( album, "#UNCOMP ", 8 ) ) {
			for ( int j = 8; j < 17 && album[j] >= '0' && album[j] <= '9'; ++j )
				pcm = pcm * 10 + album[j] - '0';
		}
		len -= 128;
	}
	if ( len >= 10 && !memcmp( data, "ID3", 3 ) ) {
		i = 10 + ( ( data[6] & 127 ) << 21 | ( data[7] & 127 ) << 14 |
		           ( data[8] & 127 ) << 7 | ( data[9] & 127 ) );
	}
	while ( i <= len - 4 ) {
		const int version = ( data[i+1] >> 3 ) & 3;
		const int rate = ( data[i+2] >> 2 ) & 3;
		const int kbps = bitrates[version == 3 ? 0 : 1][data[i+2] >> 4];
		if ( data[i] != 0xff || ( data[i+1] & 0xe6 ) != 0xe2 || version == 1 || rate == 3 || !kbps ) {
			if ( samples ) break;
			++i;
			continue;
		}
		const int frameHz = rates[rate] >> ( version == 3 ? 0 : version == 2 ? 1 : 2 );
		const int bytes = ( version == 3 ? 144000 : 72000 ) * kbps / frameHz + ( ( data[i+2] >> 1 ) & 1 );
		if ( bytes > len - i || ( hz && frameHz != hz ) ) break;
		if ( ( data[i+3] & 0xc0 ) != 0xc0 ) mono = qfalse;
		hz = frameHz;
		samples += version == 3 ? 1152 : 576;
		i += bytes;
	}
	if ( !hz ) return 0;
	if ( pcm > 0 && !( pcm & 1 ) && abs( pcm / 2 - samples ) <= 1152 ) {
		samples = pcm / 2;
		// OpenJK SP's x64 sound loader reserves another 2304 PCM bytes
		// for streamed dialogue. Short clips decoded to WAV have no tail.
		// Only Raven's tagged mono 44.1 kHz character files use this path.
		if ( streamVoice && mono && hz == 44100 && encodedBytes + 31776 < pcm + 2304 ) {
			samples += 1152;
			return (int)ceil( samples * 1000.0 / hz );
		}
	}
	return (int)( samples * 1000.0 / hz + 0.5 );
}

// Server-side ICARUS has no mixer. Limit temporary storage to a voice clip.
static int G_SoundFileLengthMs( const char *name ) {
	char path[MAX_QPATH];
	fileHandle_t f;
	byte head[4096];
	int len, got, i;

	Com_sprintf( path, sizeof( path ), "%s.mp3", name );
	len = trap->FS_Open( path, &f, FS_READ );
	if ( f ) {
		int ms = 0;
		if ( len > 0 && len <= 4 * 1024 * 1024 ) {
			byte *data = (byte *)calloc( len, 1 );
			if ( data ) {
				// The legacy syscall wrapper returns zero even after a successful read.
				const int bytes = trap->FS_Read( data, len, f );
				if ( bytes == 0 || bytes == len )
					ms = G_VoiceMp3Ms( data, len, G_CampaignIsAcademy() && !Q_stricmpn( name, "sound/chars/", 12 ) );
				free( data );
			}
		}
		trap->FS_Close( f );
		if ( ms ) return ms;
	}
	Com_sprintf( path, sizeof( path ), "%s.wav", name );
	len = trap->FS_Open( path, &f, FS_READ );
	if ( f && len > 0 ) {
		int byteRate = 0, dataSize = 0;
		got = len < (int)sizeof( head ) ? len : (int)sizeof( head );
		trap->FS_Read( head, got, f );
		trap->FS_Close( f );
		for ( i = 12; i + 8 <= got; ) {
			const int csize = head[i + 4] | head[i + 5] << 8 | head[i + 6] << 16 | head[i + 7] << 24;
			if ( !memcmp( head + i, "fmt ", 4 ) && i + 20 <= got ) {
				byteRate = head[i + 16] | head[i + 17] << 8 | head[i + 18] << 16 | head[i + 19] << 24;
			} else if ( !memcmp( head + i, "data", 4 ) ) {
				dataSize = csize;
				break;
			}
			if ( csize < 0 ) {
				break;
			}
			i += 8 + csize + ( csize & 1 );
		}
		if ( byteRate > 0 && dataSize > 0 ) {
			return (int)( (double)dataSize * 1000.0 / byteRate );
		}
	}
	return 0;
}

// once per frame for every entity (G_RunFrame)
void G_ICARUS_CheckTasksCompleted( gentity_t *ent ) {
	const int n = ent->s.number;

	if ( icarusVoiceDoneTime[n] && level.time >= icarusVoiceDoneTime[n] ) {
		icarusVoiceDoneTime[n] = 0;
		if ( trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_CHAN_VOICE ) ) {
			trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_CHAN_VOICE );
		}
	}

	if ( ent->client ) {
		// SP bg_panimate.cpp: the legs / torso timers ran out
		if ( ent->client->ps.legsTimer <= 0 && trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_ANIM_LOWER ) ) {
			if ( !trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_ANIM_BOTH ) ) {
				trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_ANIM_LOWER );
			} else {
				Q3_TaskIDClear( &ent->taskID[TID_ANIM_LOWER] );	// bottom is done, regardless
				if ( !trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_ANIM_UPPER ) ) {
					trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_ANIM_BOTH );
				}
			}
		}
		if ( ent->client->ps.torsoTimer <= 0 && trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_ANIM_UPPER ) ) {
			if ( !trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_ANIM_BOTH ) ) {
				trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_ANIM_UPPER );
			} else {
				Q3_TaskIDClear( &ent->taskID[TID_ANIM_UPPER] );	// top is done, regardless
				if ( !trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_ANIM_LOWER ) ) {
					trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_ANIM_BOTH );
				}
			}
		}
	}
}

int Q3_PlaySound( int taskID, int entID, const char *name, const char *channel )
{
	int voiceMs = -1;
	gentity_t		*ent = &g_entities[entID];
	char			finalName[MAX_QPATH];
	soundChannel_t	voice_chan = CHAN_VOICE; // set a default so the compiler doesn't bitch
	qboolean		type_voice = qfalse;
	int				soundHandle;
	qboolean		bBroadcast;

	Q_strncpyz( finalName, name, MAX_QPATH );
	Q_strupr(finalName);
	//G_AddSexToMunroString( finalName, qtrue );

	COM_StripExtension( (const char *)finalName, finalName, sizeof( finalName ) );

	soundHandle = G_SoundIndex( (char *) finalName );
	bBroadcast = qfalse;

	if ( ( Q_stricmp( channel, "CHAN_ANNOUNCER" ) == 0 ) || (ent->classname && Q_stricmp("target_scriptrunner", ent->classname ) == 0) ) {
		bBroadcast = qtrue;
	}


	// moved here from further down so I can easily check channel-type without code dup...
	//
	if ( Q_stricmp( channel, "CHAN_VOICE" ) == 0 )
	{
		voice_chan = CHAN_VOICE;
		type_voice = qtrue;
	}
	else if ( Q_stricmp( channel, "CHAN_VOICE_ATTEN" ) == 0 )
	{
		voice_chan = level.gametype == GT_SINGLE_PLAYER ? CHAN_VOICE_ATTEN : CHAN_AUTO;
		type_voice = qtrue;
	}
	else if ( Q_stricmp( channel, "CHAN_VOICE_GLOBAL" ) == 0 ) // this should broadcast to everyone, put only casue animation on G_SoundOnEnt...
	{
		voice_chan = level.gametype == GT_SINGLE_PLAYER ? CHAN_VOICE_GLOBAL : CHAN_AUTO;
		type_voice = qtrue;
		bBroadcast = qtrue;
	}

	// NicJK campaign: SP's captions - every player near the speaker (or all, in a cinematic or a broadcast) gets the
	// line; their cg_subtitles decides (SP's g_subtitles). Not while a cinematic is skipped.
	if ( level.gametype == GT_SINGLE_PLAYER && !G_CampaignSkippingCinematic()
		&& ( type_voice || !Q_stricmpn( finalName, "SOUND/CHARS/", 12 ) ) )
	{
		const int ms = voiceMs = G_SoundFileLengthMs( finalName );
		const int	flags = ( g_inCamera ? 1 : 0 ) | ( ( ent->NPC && ( ent->NPC->scriptFlags & SCF_USE_SUBTITLES ) ) ? 2 : 0 );
		const float	range = !Q_stricmp( channel, "CHAN_VOICE_ATTEN" ) ? 350.0f : 1200.0f;
		int			i;

		for ( i = 0; i < level.maxclients; i++ )
		{
			gentity_t *pl = &g_entities[i];
			if ( !pl->inuse || !pl->client || pl->client->pers.connected != CON_CONNECTED || ( pl->r.svFlags & SVF_BOT ) )
				continue;
			if ( g_inCamera || bBroadcast || DistanceSquared( ent->r.currentOrigin, pl->r.currentOrigin ) < range * range )
				trap->SendServerCommand( i, va( "ct \"%s\" %i %i", finalName, ms > 0 ? ms : 2000, flags ) );
		}
	}

	// if we're in-camera, check for skipping cinematic and ifso, no subtitle print (since screen is not being
	//	updated anyway during skipping). This stops leftover subtitles being left onscreen after unskipping.
	//
	/*
	if (!in_camera ||
		(!g_skippingcin || !g_skippingcin->integer)
		)	// paranoia towards project end <g>
	{
		// Text on
		// certain NPC's we always want to use subtitles regardless of subtitle setting
		if (g_subtitles->integer == 1 || (ent->NPC && (ent->NPC->scriptFlags & SCF_USE_SUBTITLES) ) ) // Show all text
		{
			if ( in_camera)	// Cinematic
			{
				trap->SendServerCommand( -1, va("ct \"%s\" %i", finalName, soundHandle) );
			}
			else //if (precacheWav[i].speaker==SP_NONE)	//  lower screen text
			{
				sharedEntity_t		*ent2 = SV_GentityNum(0);
				// the numbers in here were either the original ones Bob entered (350), or one arrived at from checking the distance Chell stands at in stasis2 by the computer core that was submitted as a bug report...
				//
				if (bBroadcast || (DistanceSquared(ent->currentOrigin, ent2->currentOrigin) < ((voice_chan == CHAN_VOICE_ATTEN)?(350 * 350):(1200 * 1200)) ) )
				{
					trap->SendServerCommand( -1, va("ct \"%s\" %i", finalName, soundHandle) );
				}
			}
		}
		// Cinematic only
		else if (g_subtitles->integer == 2) // Show only talking head text and CINEMATIC
		{
			if ( in_camera)	// Cinematic text
			{
				trap->SendServerCommand( -1, va("ct \"%s\" %i", finalName, soundHandle));
			}
		}

	}
	*/

	if ( type_voice )
	{
		char buf[128];
		float tFVal = 0;

		trap->Cvar_VariableStringBuffer("timescale", buf, sizeof(buf));

		tFVal = atof(buf);


		if ( tFVal > 1.0f || ( level.gametype == GT_SINGLE_PLAYER && G_CampaignSkippingCinematic() ) )
		{//Skip the damn sound!
			return qtrue;
		}
		else
		{
			//This the voice channel
			// Voice amplitude is keyed by the speaker, not by a temporary
			// sound event. Preserve ICARUS completion and caption timing.
			if ( level.gametype == GT_SINGLE_PLAYER )
				G_EntitySound( ent, voice_chan, G_SoundIndex( finalName ) );
			else
				G_Sound( ent, voice_chan, G_SoundIndex((char *) finalName) );
		}
		//Remember we're waiting for this
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_CHAN_VOICE, taskID );
		{//NicJK: when the line ends (G_ICARUS_CheckTasksCompleted); unknown length: half a second
			if ( voiceMs < 0 )
				voiceMs = G_SoundFileLengthMs( finalName );
			if ( level.gametype == GT_SINGLE_PLAYER )
				voiceMs = G_CampaignVoiceWait( finalName, voiceMs, G_CampaignIsAcademy(), g_inCamera );
			icarusVoiceDoneTime[ent->s.number] = level.time + ( voiceMs > 0 ? voiceMs : 500 );
		}

		return qfalse;
	}

	if ( bBroadcast )
	{//Broadcast the sound
		gentity_t	*te;

		te = G_TempEntity( ent->r.currentOrigin, EV_GLOBAL_SOUND );
		te->s.eventParm = soundHandle;
		te->r.svFlags |= SVF_BROADCAST;
	}
	else
	{
		G_Sound( ent, CHAN_AUTO, soundHandle );
	}

	return qtrue;
}

/*
-------------------------
Q3_Play
-------------------------
*/
void Q3_Play( int taskID, int entID, const char *type, const char *name )
{
	gentity_t *ent = &g_entities[entID];

	if ( !Q_stricmp( type, "PLAY_ROFF" ) )
	{
		// Try to load the requested ROFF
		ent->roffid = trap->ROFF_Cache((char*)name);
		if ( ent->roffid )
		{
			ent->roffname = G_NewString( name );

			// Start the roff from the beginning
			//ent->roff_ctr = 0;

			//Save this off for later
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );

			// Let the ROFF playing start.
			//ent->next_roff_time = level.time;

			//rww - Maybe use pos1 and pos2? I don't think we need to care if these values are sent across the net.
			// These need to be initialised up front...
			//VectorCopy( ent->r.currentOrigin, ent->pos1 );
			//VectorCopy( ent->r.currentAngles, ent->pos2 );
			// Player snapshots use angles2[YAW] for movementDir (0..7).
			// Keep the full loop transform outside replicated state.
			VectorCopy( ent->r.currentOrigin, ent->roffStartOrigin );
			VectorCopy( ent->r.currentAngles, ent->roffStartAngles );

			trap->LinkEntity( (sharedEntity_t *)ent );

			trap->ROFF_Play(ent->s.number, ent->roffid, qtrue);
		}
	}
}

/*
=============
anglerCallback

Utility function
=============
*/
void anglerCallback( gentity_t *ent )
{
	//Complete the task
	trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_ANGLE_FACE );

	//Set the currentAngles, clear all movement
	VectorMA( ent->s.apos.trBase, (ent->s.apos.trDuration*0.001f), ent->s.apos.trDelta, ent->r.currentAngles );
	VectorCopy( ent->r.currentAngles, ent->s.apos.trBase );
	VectorClear( ent->s.apos.trDelta );
	ent->s.apos.trDuration = 1;
	ent->s.apos.trType = TR_STATIONARY;
	ent->s.apos.trTime = level.time;

	//Stop thinking
	ent->reached = 0;
	if ( ent->think == anglerCallback )
	{
		ent->think = 0;
	}

	//link
	trap->LinkEntity( (sharedEntity_t *)ent );
}

void MatchTeam( gentity_t *teamLeader, int moverState, int time );
void Blocked_Mover( gentity_t *ent, gentity_t *other );

/*
=============
moverCallback

Utility function
=============
*/
void moverCallback( gentity_t *ent )
{	//complete the task
	trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_MOVE_NAV );

	// play sound
	ent->s.loopSound = 0;//stop looping sound
	ent->s.loopIsSoundset = qfalse;
	G_PlayDoorSound( ent, BMS_END );//play end sound

	if ( ent->moverState == MOVER_1TO2 )
	{//reached open
		// reached pos2
		MatchTeam( ent, MOVER_POS2, level.time );
		//SetMoverState( ent, MOVER_POS2, level.time );
	}
	else if ( ent->moverState == MOVER_2TO1 )
	{//reached closed
		MatchTeam( ent, MOVER_POS1, level.time );
		//SetMoverState( ent, MOVER_POS1, level.time );
		//close the portal
		if ( ent->r.svFlags & SVF_MOVER_ADJ_AREA_PORTALS )
		{// NicJK campaign: SP's SET_ADJUST_AREA_PORTALS
			trap->AdjustAreaPortalState( (sharedEntity_t *)ent, qfalse );
		}
	}

	if ( ent->blocked == Blocked_Mover )
	{
		ent->blocked = 0;
	}

//	if ( !Q_stricmp( "misc_model_breakable", ent->classname ) && ent->physicsBounce )
//	{//a gravity-affected model
//		misc_model_breakable_gravity_init( ent, qfalse );
//	}
}

void Blocked_Mover( gentity_t *ent, gentity_t *other )
{
	// remove anything other than a client -- no longer the case

	// don't remove security keys or goodie keys
	if ( other->s.eType == ET_ITEM)
	{
		// should we be doing anything special if a key blocks it... move it somehow..?
	}
	// if your not a client, or your a dead client remove yourself...
	else if ( other->s.number && (!other->client || (other->client && other->health <= 0 && other->r.contents == CONTENTS_CORPSE && !other->message)) )
	{
		//if ( !other->taskManager || !other->taskManager->IsRunning() )
		{
			// if an item or weapon can we do a little explosion..?
			G_FreeEntity( other );
			return;
		}
	}

	if ( ent->damage ) {
		G_Damage( other, ent, ent, NULL, NULL, ent->damage, 0, MOD_CRUSH );
	}
}

/*
=============
moveAndRotateCallback

Utility function
=============
*/
void moveAndRotateCallback( gentity_t *ent )
{
	//stop turning
	anglerCallback( ent );
	//stop moving
	moverCallback( ent );
}

/*
=============
Q3_Lerp2Start

Lerps the origin of an entity to its starting position
=============
*/
void Q3_Lerp2Start( int entID, int taskID, float duration )
{
	gentity_t	*ent = &g_entities[entID];

	if(!ent)
	{
		G_DebugPrint( WL_WARNING, "Q3_Lerp2Start: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_Lerp2Start: ent %d is NOT a mover!\n", entID);
		return;
	}

	if ( ent->s.eType != ET_MOVER )
	{
		ent->s.eType = ET_MOVER;
	}

	//FIXME: set up correctly!!!
	ent->moverState = MOVER_2TO1;
	ent->s.eType = ET_MOVER;
	ent->reached = moverCallback;		//Callsback the the completion of the move
	if ( ent->damage )
	{
		ent->blocked = Blocked_Mover;
	}

	ent->s.pos.trDuration = duration * 10;	//In seconds
	ent->s.pos.trTime = level.time;

	trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );
	// starting sound
	G_PlayDoorLoopSound( ent );
	G_PlayDoorSound( ent, BMS_START );	//??

	trap->LinkEntity( (sharedEntity_t *)ent );
}

/*
=============
Q3_Lerp2End

Lerps the origin of an entity to its ending position
=============
*/
void Q3_Lerp2End( int entID, int taskID, float duration )
{
	gentity_t	*ent = &g_entities[entID];

	if(!ent)
	{
		G_DebugPrint( WL_WARNING, "Q3_Lerp2End: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_Lerp2End: ent %d is NOT a mover!\n", entID);
		return;
	}

	if ( ent->s.eType != ET_MOVER )
	{
		ent->s.eType = ET_MOVER;
	}

	if ( ent->moverState == MOVER_POS1 && (ent->r.svFlags & SVF_MOVER_ADJ_AREA_PORTALS) )
	{// NicJK campaign: SP's SET_ADJUST_AREA_PORTALS - open the portal
		trap->AdjustAreaPortalState( (sharedEntity_t *)ent, qtrue );
	}

	//FIXME: set up correctly!!!
	ent->moverState = MOVER_1TO2;
	ent->s.eType = ET_MOVER;
	ent->reached = moverCallback;		//Callsback the the completion of the move
	if ( ent->damage )
	{
		ent->blocked = Blocked_Mover;
	}

	ent->s.pos.trDuration = duration * 10;	//In seconds
	ent->s.time = level.time;

	trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );
	// starting sound
	G_PlayDoorLoopSound( ent );
	G_PlayDoorSound( ent, BMS_START );	//??

	trap->LinkEntity( (sharedEntity_t *)ent );
}

void InitMoverTrData( gentity_t *ent );

/*
=============
Q3_Lerp2Pos

Lerps the origin and angles of an entity to the destination values

=============
*/
void Q3_Lerp2Pos( int taskID, int entID, vec3_t origin, vec3_t angles, float duration )
{
	gentity_t	*ent = &g_entities[entID];
	vec3_t		ang;
	int			i;
	moverState_t moverState;

	if(!ent)
	{
		G_DebugPrint( WL_WARNING, "Q3_Lerp2Pos: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_Lerp2Pos: ent %d is NOT a mover!\n", entID);
		return;
	}

	if ( ent->s.eType != ET_MOVER )
	{
		ent->s.eType = ET_MOVER;
	}

	//Don't allow a zero duration
	if ( duration == 0 )
		duration = 1;

	//
	// Movement

	moverState = ent->moverState;

	if ( moverState == MOVER_POS1 || moverState == MOVER_2TO1 )
	{
		VectorCopy( ent->r.currentOrigin, ent->pos1 );
		VectorCopy( origin, ent->pos2 );

		if ( moverState == MOVER_POS1 && (ent->r.svFlags & SVF_MOVER_ADJ_AREA_PORTALS) )
		{// NicJK campaign: SP's SET_ADJUST_AREA_PORTALS - open the portal
			trap->AdjustAreaPortalState( (sharedEntity_t *)ent, qtrue );
		}

		moverState = MOVER_1TO2;
	}
	else
	{
		VectorCopy( ent->r.currentOrigin, ent->pos2 );
		VectorCopy( origin, ent->pos1 );

		moverState = MOVER_2TO1;
	}

	InitMoverTrData( ent );

	ent->s.pos.trDuration = duration;

	// start it going
	MatchTeam( ent, moverState, level.time );
	//SetMoverState( ent, moverState, level.time );

	//Only do the angles if specified
	if ( angles != NULL )
	{
		//
		// Rotation

		for ( i = 0; i < 3; i++ )
		{
			ang[i] = AngleDelta( angles[i], ent->r.currentAngles[i] );
			ent->s.apos.trDelta[i] = ( ang[i] / ( duration * 0.001f ) );
		}

		VectorCopy( ent->r.currentAngles, ent->s.apos.trBase );

		if ( ent->alt_fire )
		{
			ent->s.apos.trType = TR_LINEAR_STOP;
		}
		else
		{
			ent->s.apos.trType = TR_NONLINEAR_STOP;
		}
		ent->s.apos.trDuration = duration;

		ent->s.apos.trTime = level.time;

		ent->reached = moveAndRotateCallback;
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANGLE_FACE, taskID );
	}
	else
	{
		//Setup the last bits of information
		ent->reached = moverCallback;
	}

	if ( ent->damage )
	{
		ent->blocked = Blocked_Mover;
	}

	trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );
	// starting sound
	G_PlayDoorLoopSound( ent );
	G_PlayDoorSound( ent, BMS_START );	//??

	trap->LinkEntity( (sharedEntity_t *)ent );
}

/*
=============
Q3_LerpAngles

Lerps the angles to the destination value
=============
*/
void Q3_Lerp2Angles( int taskID, int entID, vec3_t angles, float duration )
{
	gentity_t	*ent = &g_entities[entID];
	vec3_t		ang;
	int			i;

	if(!ent)
	{
		G_DebugPrint( WL_WARNING, "Q3_Lerp2Angles: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_Lerp2Angles: ent %d is NOT a mover!\n", entID);
		return;
	}

	//If we want an instant move, don't send 0...
	ent->s.apos.trDuration = (duration>0) ? duration : 1;

	for ( i = 0; i < 3; i++ )
	{
		ang [i] = AngleSubtract( angles[i], ent->r.currentAngles[i]);
		ent->s.apos.trDelta[i] = ( ang[i] / ( ent->s.apos.trDuration * 0.001f ) );
	}

	VectorCopy( ent->r.currentAngles, ent->s.apos.trBase );

	if ( ent->alt_fire )
	{
		ent->s.apos.trType = TR_LINEAR_STOP;
	}
	else
	{
		ent->s.apos.trType = TR_NONLINEAR_STOP;
	}

	ent->s.apos.trTime = level.time;

	trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANGLE_FACE, taskID );

	//ent->e_ReachedFunc = reachedF_NULL;
	ent->think = anglerCallback;
	ent->nextthink = level.time + duration;

	trap->LinkEntity( (sharedEntity_t *)ent );
}

/*
=============
Q3_GetTag

Gets the value of a tag by the give name
=============
*/
int	Q3_GetTag( int entID, const char *name, int lookup, vec3_t info )
{
	gentity_t	*ent = &g_entities[entID];

	if (!ent->inuse)
	{
		assert(0);
		return 0;
	}

	switch ( lookup )
	{
	case TYPE_ORIGIN:
		return TAG_GetOrigin( ent->ownername, name, info );
		break;

	case TYPE_ANGLES:
		return TAG_GetAngles( ent->ownername, name, info );
		break;
	}

	return 0;
}

//-----------------------------------------------

/*
============
Q3_Use

Uses an entity
============
*/
extern void G_ScriptUseTargets( gentity_t *ent, const char *target );

void Q3_Use( int entID, const char *target )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_Use: invalid entID %d\n", entID);
		return;
	}

	if( !target || !target[0] )
	{
		G_DebugPrint( WL_WARNING, "Q3_Use: string is NULL!\n" );
		return;
	}

	G_ScriptUseTargets( ent, target );
}

/*
============
Q3_Kill
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: const char *name
============
*/
void Q3_Kill( int entID, const char *name )
{
	gentity_t	*ent = &g_entities[entID];
	gentity_t	*victim = NULL;
	int			o_health;

	if( !Q_stricmp( name, "self") )
	{
		victim = ent;
	}
	else if( !Q_stricmp( name, "enemy" ) )
	{
		victim = ent->enemy;
	}
	else
	{
		victim = G_Find (NULL, FOFS(targetname), (char *) name );
	}

	if ( !victim )
	{
		G_DebugPrint( WL_WARNING, "Q3_Kill: can't find %s\n", name);
		return;
	}

	//rww - I guess this would only apply to NPCs anyway. I'm not going to bother.
	//if ( victim == ent )
	//{//don't ICARUS_FreeEnt me, I'm in the middle of a script!  (FIXME: shouldn't ICARUS handle this internally?)
	//	victim->svFlags |= SVF_KILLED_SELF;
	//}

	o_health = victim->health;
	victim->health = 0;
	if ( victim->client )
	{
		victim->flags |= FL_NO_KNOCKBACK;
	}
	//G_SetEnemy(victim, ent);
	if( victim->die != NULL )	// check can be omitted
	{
		//GEntity_DieFunc( victim, NULL, NULL, o_health, MOD_UNKNOWN );
		victim->die(victim, victim, victim, o_health, MOD_UNKNOWN);
	}
}

/*
============
Q3_RemoveEnt
  Description	:
  Return type	: void
  Argument		: sharedEntity_t *victim
============
*/
void Q3_RemoveEnt( gentity_t *victim )
{
	if( victim->client )
	{
		if ( victim->s.eType != ET_NPC )
		{
			G_DebugPrint( WL_WARNING, "Q3_RemoveEnt: You can't remove clients in MP!\n" );
			assert(0); //can't remove clients in MP
		}
		else
		{//remove the NPC
			if ( victim->client->NPC_class == CLASS_VEHICLE )
			{//eject everyone out of a vehicle that's about to remove itself
				Vehicle_t *pVeh = victim->m_pVehicle;
				if ( pVeh && pVeh->m_pVehicleInfo )
				{
					pVeh->m_pVehicleInfo->EjectAll( pVeh );
				}
			}
			victim->think = G_FreeEntity;
			victim->nextthink = level.time + 100;
		}
		/*
		//ClientDisconnect(ent);
		victim->s.eFlags |= EF_NODRAW;
		victim->s.eType = ET_INVISIBLE;
		victim->contents = 0;
		victim->health = 0;
		victim->targetname = NULL;

		if ( victim->NPC && victim->NPC->tempGoal != NULL )
		{
			G_FreeEntity( victim->NPC->tempGoal );
			victim->NPC->tempGoal = NULL;
		}
		if ( victim->client->ps.saberEntityNum != ENTITYNUM_NONE && victim->client->ps.saberEntityNum > 0 )
		{
			if ( g_entities[victim->client->ps.saberEntityNum].inuse )
			{
				G_FreeEntity( &g_entities[victim->client->ps.saberEntityNum] );
			}
			victim->client->ps.saberEntityNum = ENTITYNUM_NONE;
		}
		//Disappear in half a second
		victim->e_ThinkFunc = thinkF_G_FreeEntity;
		victim->nextthink = level.time + 500;
		return;
		*/
	}
	else
	{
		victim->think = G_FreeEntity;
		victim->nextthink = level.time + 100;
	}
}


/*
============
Q3_Remove
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: const char *name
============
*/
void Q3_Remove( int entID, const char *name )
{
	gentity_t *ent = &g_entities[entID];
	gentity_t	*victim = NULL;

	if( !Q_stricmp( "self", name ) )
	{
		victim = ent;
		if ( !victim )
		{
			G_DebugPrint( WL_WARNING, "Q3_Remove: can't find %s\n", name );
			return;
		}
		Q3_RemoveEnt( victim );
	}
	else if( !Q_stricmp( "enemy", name ) )
	{
		victim = ent->enemy;
		if ( !victim )
		{
			G_DebugPrint( WL_WARNING, "Q3_Remove: can't find %s\n", name );
			return;
		}
		Q3_RemoveEnt( victim );
	}
	else
	{
		victim = G_Find( NULL, FOFS(targetname), (char *) name );
		if ( !victim )
		{
			G_DebugPrint( WL_WARNING, "Q3_Remove: can't find %s\n", name );
			return;
		}

		while ( victim )
		{
			Q3_RemoveEnt( victim );
			victim = G_Find( victim, FOFS(targetname), (char *) name );
		}
	}
}

/*
=================================================

  Get / Set Functions

=================================================
*/

/*
============
Q3_GetFloat
  Description	:
  Return type	: int
  Argument		:  int entID
  Argument		: int type
  Argument		: const char *name
  Argument		: float *value
============
*/
int Q3_GetFloat( int entID, int type, const char *name, float *value )
{
	gentity_t	*ent = &g_entities[entID];
	int toGet = 0;

	if ( !ent )
	{
		return 0;
	}

	toGet = GetIDForString( setTable, name );	//FIXME: May want to make a "getTable" as well
	//FIXME: I'm getting really sick of these huge switch statements!

	//NOTENOTE: return true if the value was correctly obtained
	switch ( toGet )
	{
	case SET_PARM1:
	case SET_PARM2:
	case SET_PARM3:
	case SET_PARM4:
	case SET_PARM5:
	case SET_PARM6:
	case SET_PARM7:
	case SET_PARM8:
	case SET_PARM9:
	case SET_PARM10:
	case SET_PARM11:
	case SET_PARM12:
	case SET_PARM13:
	case SET_PARM14:
	case SET_PARM15:
	case SET_PARM16:
		if (ent->parms == NULL)
		{
			G_DebugPrint( WL_ERROR, "GET_PARM: %s %s did not have any parms set!\n", ent->classname, ent->targetname );
			return 0;	// would prefer qfalse, but I'm fitting in with what's here <sigh>
		}
		*value = atof( ent->parms->parm[toGet - SET_PARM1] );
		break;

	case SET_COUNT:
		*value = ent->count;
		break;

	case SET_HEALTH:
		*value = ent->health;
		break;

	case SET_SKILL:
		*value = g_npcspskill.integer;	// NicJK campaign: SP's g_spskill
		break;

	case SET_XVELOCITY://## %f="0.0" # Velocity along X axis
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_XVELOCITY, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->ps.velocity[0];
		break;

	case SET_YVELOCITY://## %f="0.0" # Velocity along Y axis
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_YVELOCITY, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->ps.velocity[1];
		break;

	case SET_ZVELOCITY://## %f="0.0" # Velocity along Z axis
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_ZVELOCITY, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->ps.velocity[2];
		break;

	case SET_Z_OFFSET:
		*value = ent->r.currentOrigin[2] - ent->s.origin[2];
		break;

	// NicJK campaign: from here on SP's GetFloat (the MP stubs returned nothing for most of these)
	case SET_DPITCH://## %f="0.0" # Pitch for NPC to turn to
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_DPITCH, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->desiredPitch;
		break;

	case SET_DYAW://## %f="0.0" # Yaw for NPC to turn to
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_DYAW, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->desiredPitch;	// sic: SP returns the pitch here too
		break;

	case SET_WIDTH://## %f="0.0" # Width of NPC bounding box
		*value = ent->r.mins[0];
		break;
	case SET_TIMESCALE://## %f="0.0" # Speed-up slow down game (0 - 1.0)
		{
			char	ts[MAX_CVAR_VALUE_STRING];

			trap->Cvar_VariableStringBuffer( "timescale", ts, sizeof( ts ) );
			*value = atof( ts );
		}
		break;
	case SET_CAMERA_GROUP_Z_OFS://## %s="NULL" # all ents with this cameraGroup will be focused on
		return 0;
		break;

	case SET_VISRANGE://## %f="0.0" # How far away NPC can see
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_VISRANGE, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.visrange;
		break;

	case SET_EARSHOT://## %f="0.0" # How far an NPC can hear
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_EARSHOT, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.earshot;
		break;

	case SET_VIGILANCE://## %f="0.0" # How often to look for enemies (0 - 1.0)
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_VIGILANCE, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.vigilance;
		break;

	case SET_GRAVITY://## %f="0.0" # Change this ent's gravity - 800 default
		if ( ent->client && ent->NPC && (ent->NPC->aiFlags & NPCAI_CUSTOM_GRAVITY) )
		{
			*value = ent->client->ps.gravity;
		}
		else
		{
			*value = g_gravity.value;
		}
		break;

	case SET_FACEEYESCLOSED:
	case SET_FACEEYESOPENED:
	case SET_FACEAUX:		//## %f="0.0" # Set face to Aux expression for number of seconds
	case SET_FACEBLINK:		//## %f="0.0" # Set face to Blink expression for number of seconds
	case SET_FACEBLINKFROWN:	//## %f="0.0" # Set face to Blinkfrown expression for number of seconds
	case SET_FACEFROWN:		//## %f="0.0" # Set face to Frown expression for number of seconds
	case SET_FACESMILE:		//## %f="0.0" # Set face to Smile expression for number of seconds
	case SET_FACEGLAD:		//## %f="0.0" # Set face to Glad expression for number of seconds
	case SET_FACEHAPPY:		//## %f="0.0" # Set face to Happy expression for number of seconds
	case SET_FACESHOCKED:		//## %f="0.0" # Set face to Shocked expression for number of seconds
	case SET_FACENORMAL:		//## %f="0.0" # Set face to Normal expression for number of seconds
		G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_FACE___ not implemented\n" );	// SP neither
		return 0;
		break;
	case SET_WAIT:		//## %f="0.0" # Change an entity's wait field
		*value = ent->wait;
		break;
	case SET_FOLLOWDIST:		//## %f="0.0" # How far away to stay from leader in BS_FOLLOW_LEADER
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_FOLLOWDIST, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->followDist;
		break;
	//# #sep ints
	case SET_ANIM_HOLDTIME_LOWER://## %d="0" # Hold lower anim for number of milliseconds
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_ANIM_HOLDTIME_LOWER, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->ps.legsTimer;
		break;
	case SET_ANIM_HOLDTIME_UPPER://## %d="0" # Hold upper anim for number of milliseconds
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_ANIM_HOLDTIME_UPPER, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->ps.torsoTimer;
		break;
	case SET_ANIM_HOLDTIME_BOTH://## %d="0" # Hold lower and upper anims for number of milliseconds
		G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_ANIM_HOLDTIME_BOTH not implemented\n" );	// SP neither
		return 0;
		break;
	case SET_ARMOR://## %d="0" # Change armor
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_ARMOR, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->ps.stats[STAT_ARMOR];
		break;
	case SET_WALKSPEED://## %d="0" # Change walkSpeed
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_WALKSPEED, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.walkSpeed;
		break;
	case SET_RUNSPEED://## %d="0" # Change runSpeed
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_RUNSPEED, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.runSpeed;
		break;
	case SET_YAWSPEED://## %d="0" # Change yawSpeed
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_YAWSPEED, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.yawSpeed;
		break;
	case SET_AGGRESSION://## %d="0" # Change aggression 1-5
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_AGGRESSION, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.aggression;
		break;
	case SET_AIM://## %d="0" # Change aim 1-5
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_AIM, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.aim;
		break;
	case SET_FRICTION://## %d="0" # Change ent's friction - 6 default
		return 0;	// MP's playerState has no friction (Q3_SetFriction is unsupported too)
		break;
	case SET_SHOOTDIST://## %d="0" # How far the ent can shoot - 0 uses weapon
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_SHOOTDIST, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.shootDistance;
		break;
	case SET_HFOV://## %d="0" # Horizontal field of view
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_HFOV, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.hfov;
		break;
	case SET_VFOV://## %d="0" # Vertical field of view
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_VFOV, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->stats.vfov;
		break;
	case SET_DELAYSCRIPTTIME://## %d="0" # How many seconds to wait before running delayscript
		*value = ent->delayScriptTime - level.time;
		break;
	case SET_FORWARDMOVE://## %d="0" # NPC move forward -127(back) to 127
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_FORWARDMOVE, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->forced_forwardmove;
		break;
	case SET_RIGHTMOVE://## %d="0" # NPC move right -127(left) to 127
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_RIGHTMOVE, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = ent->client->forced_rightmove;
		break;
	case SET_STARTFRAME:	//## %d="0" # frame to start animation sequence on
		*value = ent->startFrame;
		break;
	case SET_ENDFRAME:	//## %d="0" # frame to end animation sequence on
		*value = ent->endFrame;
		break;
	case SET_ANIMFRAME:	//## %d="0" # of current frame
		*value = ent->s.frame;
		break;

	case SET_SHOT_SPACING://## %d="1000" # Time between shots for an NPC - reset to defaults when changes weapon
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_SHOT_SPACING, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->burstSpacing;
		break;
	case SET_MISSIONSTATUSTIME://## %d="0" # Amount of time until Mission Status should be shown after death
		*value = G_CampaignStatusTime();	// NicJK campaign: SP's cg.missionStatusDeadTime - level.time
		break;
	//# #sep booleans
	case SET_IGNOREPAIN://## %t="BOOL_TYPES" # Do not react to pain
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_IGNOREPAIN, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = ent->NPC->ignorePain;
		break;
	case SET_IGNOREENEMIES://## %t="BOOL_TYPES" # Do not acquire enemies
		*value = (ent->r.svFlags&SVF_IGNORE_ENEMIES) ? 1 : 0;
		break;
	case SET_IGNOREALERTS://## Do not get enemy set by allies in area(ambush)
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_IGNOREALERTS, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = (ent->NPC->scriptFlags&SCF_IGNORE_ALERTS);
		break;
	case SET_DONTSHOOT://## %t="BOOL_TYPES" # Others won't shoot you
		*value = (ent->flags&FL_DONT_SHOOT);
		break;
	case SET_NOTARGET://## %t="BOOL_TYPES" # Others won't pick you as enemy
		*value = (ent->flags&FL_NOTARGET);
		break;
	case SET_DONTFIRE://## %t="BOOL_TYPES" # Don't fire your weapon
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_DONTFIRE, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = (ent->NPC->scriptFlags&SCF_DONT_FIRE);
		break;

	case SET_LOCKED_ENEMY://## %t="BOOL_TYPES" # Keep current enemy until dead
		*value = (ent->r.svFlags&SVF_LOCKEDENEMY) ? 1 : 0;
		break;
	case SET_CROUCHED://## %t="BOOL_TYPES" # Force NPC to crouch
	case SET_WALKING://## %t="BOOL_TYPES" # Force NPC to move at walkSpeed
	case SET_RUNNING://## %t="BOOL_TYPES" # Force NPC to move at runSpeed
	case SET_CHASE_ENEMIES://## %t="BOOL_TYPES" # NPC will chase after enemies
	case SET_LOOK_FOR_ENEMIES://## %t="BOOL_TYPES" # NPC will be on the lookout for enemies
	case SET_FACE_MOVE_DIR://## %t="BOOL_TYPES" # NPC will face in the direction it's moving
	case SET_FORCED_MARCH://## %t="BOOL_TYPES" # Force NPC to move at runSpeed
	case SET_ALT_FIRE://## %t="BOOL_TYPES" # Force NPC to use altfire when shooting
	case SET_NO_RESPONSE://## %t="BOOL_TYPES" # NPCs will do generic responses when this is on (usescripts override generic responses as well)
	case SET_NO_COMBAT_TALK://## %t="BOOL_TYPES" # NPCs will not do their combat talking noises when this is on
	case SET_NO_ALERT_TALK://## %t="BOOL_TYPES" # NPCs will not do their combat talking noises when this is on
	case SET_USE_CP_NEAREST://## %t="BOOL_TYPES" # NPCs will use their closest combat points, not try and find ones next to the player, or flank player
	case SET_NO_FORCE:
	case SET_NO_ACROBATICS:
	case SET_USE_SUBTITLES:
	case SET_NO_FALLTODEATH://## %t="BOOL_TYPES" # NPC will not be affected by force powers
	case SET_MORELIGHT://## %t="BOOL_TYPES" # NPCs will use their closest combat points, not try and find ones next to the player, or flank player
	case SET_NO_GROUPS:
	case SET_FIRE_WEAPON_NO_ANIM:
	case SET_SAFE_REMOVE:
	case SET_NO_MINDTRICK:
		{// an NPC's script flag (SP: one case each, the same test)
			int	scf = 0;

			if ( ent->NPC == NULL )
			{
				G_DebugPrint( WL_WARNING, "Q3_GetFloat: %s, %s not an NPC\n", name, ent->targetname );
				return 0;
			}
			switch ( toGet )
			{
			case SET_CROUCHED:				scf = SCF_CROUCHED;				break;
			case SET_WALKING:				scf = SCF_WALKING;				break;
			case SET_RUNNING:				scf = SCF_RUNNING;				break;
			case SET_CHASE_ENEMIES:			scf = SCF_CHASE_ENEMIES;		break;
			case SET_LOOK_FOR_ENEMIES:		scf = SCF_LOOK_FOR_ENEMIES;		break;
			case SET_FACE_MOVE_DIR:			scf = SCF_FACE_MOVE_DIR;		break;
			case SET_FORCED_MARCH:			scf = SCF_FORCED_MARCH;			break;	// SP tested the set number here (a bug)
			case SET_ALT_FIRE:				scf = SCF_ALT_FIRE;				break;
			case SET_NO_RESPONSE:			scf = SCF_NO_RESPONSE;			break;
			case SET_NO_COMBAT_TALK:		scf = SCF_NO_COMBAT_TALK;		break;
			case SET_NO_ALERT_TALK:			scf = SCF_NO_ALERT_TALK;		break;
			case SET_USE_CP_NEAREST:		scf = SCF_USE_CP_NEAREST;		break;
			case SET_NO_FORCE:				scf = SCF_NO_FORCE;				break;
			case SET_NO_ACROBATICS:			scf = SCF_NO_ACROBATICS;		break;
			case SET_USE_SUBTITLES:			scf = SCF_USE_SUBTITLES;		break;
			case SET_NO_FALLTODEATH:		scf = SCF_NO_FALLTODEATH;		break;
			case SET_MORELIGHT:				scf = SCF_MORELIGHT;			break;
			case SET_NO_GROUPS:				scf = SCF_NO_GROUPS;			break;
			case SET_FIRE_WEAPON_NO_ANIM:	scf = SCF_FIRE_WEAPON_NO_ANIM;	break;
			case SET_SAFE_REMOVE:			scf = SCF_SAFE_REMOVE;			break;
			case SET_NO_MINDTRICK:			scf = SCF_NO_MIND_TRICK;		break;
			default:						break;
			}
			*value = (ent->NPC->scriptFlags & scf) ? 1 : 0;
		}
		break;
	case SET_UNDYING://## %t="BOOL_TYPES" # Can take damage down to 1 but not die
		*value = (ent->flags&FL_UNDYING) ? 1 : 0;
		break;
	case SET_NOAVOID://## %t="BOOL_TYPES" # Will not avoid other NPCs or architecture
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_NOAVOID, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = (ent->NPC->aiFlags&NPCAI_NO_COLL_AVOID) ? 1 : 0;
		break;

	case SET_SOLID://## %t="BOOL_TYPES" # Make yourself notsolid or solid
		*value = ent->r.contents;
		break;
	case SET_PLAYER_USABLE://## %t="BOOL_TYPES" # Can be activateby the player's "use" button
		*value = (ent->r.svFlags&SVF_PLAYER_USABLE);
		break;
	case SET_LOOP_ANIM://## %t="BOOL_TYPES" # For non-NPCs: loop your animation sequence
		*value = ent->loopAnim;
		break;
	case SET_INTERFACE://## %t="BOOL_TYPES" # Player interface on/off
		G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_INTERFACE not implemented\n" );	// SP neither
		return 0;
		break;
	case SET_SHIELDS://## %t="BOOL_TYPES" # NPC has no shields (Borg do not adapt)
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_SHIELDS, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = (ent->NPC->aiFlags&NPCAI_SHIELDS) ? 1 : 0;
		break;
	case SET_SABERACTIVE:
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_SABERACTIVE, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = !BG_SabersOff( &ent->client->ps );
		break;
	case SET_INVISIBLE://## %t="BOOL_TYPES" # Makes an NPC not solid and not visible
		*value = (ent->s.eFlags&EF_NODRAW);
		break;
	case SET_VAMPIRE://## %t="BOOL_TYPES" # Makes an NPC not solid and not visible
		G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_VAMPIRE: campaign cgame step pending\n" );
		return 0;
		break;
	case SET_FORCE_INVINCIBLE://## %t="BOOL_TYPES" # Makes an NPC not solid and not visible
		if ( !ent->client )
		{
			return 0;
		}
		*value = (ent->client->invincibleTime > level.time);
		break;
	case SET_GREET_ALLIES://## %t="BOOL_TYPES" # Makes an NPC greet teammates
		if ( ent->NPC == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_GREET_ALLIES, %s not an NPC\n", ent->targetname );
			return 0;
		}
		*value = (ent->NPC->aiFlags&NPCAI_GREET_ALLIES) ? 1 : 0;
		break;
	case SET_VIDEO_FADE_IN://## %t="BOOL_TYPES" # Makes video playback fade in
		G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_VIDEO_FADE_IN not implemented\n" );	// SP neither
		return 0;
		break;
	case SET_VIDEO_FADE_OUT://## %t="BOOL_TYPES" # Makes video playback fade out
		G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_VIDEO_FADE_OUT not implemented\n" );	// SP neither
		return 0;
		break;
	case SET_PLAYER_LOCKED://## %t="BOOL_TYPES" # Makes it so player cannot move
		*value = player_locked;
		break;
	case SET_LOCK_PLAYER_WEAPONS://## %t="BOOL_TYPES" # Makes it so player cannot switch weapons
		*value = player_weapons_locked;
		break;
	case SET_NO_IMPACT_DAMAGE://## %t="BOOL_TYPES" # Makes it so player cannot switch weapons
		*value = (ent->flags&FL_NO_IMPACT_DMG) ? 1 : 0;
		break;
	case SET_NO_KNOCKBACK://## %t="BOOL_TYPES" # Stops this ent from taking knockback from weapons
		*value = (ent->flags&FL_NO_KNOCKBACK);
		break;
	case SET_INVINCIBLE://## %t="BOOL_TYPES" # Completely unkillable
		*value = (ent->flags&FL_GODMODE);
		break;
	case SET_MISSIONSTATUSACTIVE:	//# Turns on Mission Status Screen
		*value = G_CampaignMissionFailedShown();	// NicJK campaign: SP's cg.missionStatusShow
		break;
	case SET_DISMEMBERABLE://## %t="BOOL_TYPES" # NPC will not be affected by force powers
		if ( ent->client == NULL )
		{
			G_DebugPrint( WL_WARNING, "Q3_GetFloat: SET_DISMEMBERABLE, %s not a client\n", ent->targetname );
			return 0;
		}
		*value = !(ent->client->noDismember);
		break;
	case SET_TREASONED://## %t="BOOL_TYPES" # Player has turned on his own- scripts will stop: NPCs will turn on him and level changes load the brig
		G_DebugPrint( WL_VERBOSE, "SET_TREASONED is disabled, do not use\n" );
		*value = 0;
		break;
	case SET_DISABLE_SHADER_ANIM:	//## %t="BOOL_TYPES" # Shaders won't animate
		*value = ent->s.userInt2 ? 1 : 0;
		break;
	case SET_SHADER_ANIM:	//## %t="BOOL_TYPES" # Shader will be under frame control
		*value = (ent->s.eFlags & EF_SHADER_ANIM) ? 1 : 0;
		break;

	case SET_OBJECTIVE_LIGHTSIDE:
		*value = G_CampaignLightSideStatus();	// NicJK campaign: SP's LIGHTSIDE_OBJ status (2: the dark side)
		break;

	case SET_DISTSQRD_TO_PLAYER:	// SP (kef 4/16/03): squared distance to the player (here: the campaign's script player)
		{
			const int	pnum = G_CampaignScriptPlayer();
			vec3_t		distSquared;

			if ( pnum < 0 || pnum >= MAX_CLIENTS || !g_entities[pnum].inuse )
			{
				return 0;
			}
			VectorSubtract( g_entities[pnum].r.currentOrigin, ent->r.currentOrigin, distSquared );
			*value = VectorLengthSquared( distSquared );
		}
		break;

	default:
		if ( trap->ICARUS_VariableDeclared( name ) != VTYPE_FLOAT )
			return 0;

		return trap->ICARUS_GetFloatVariable( name, value );
	}

	return 1;
}


/*
============
Q3_GetVector
  Description	:
  Return type	: int
  Argument		:  int entID
  Argument		: int type
  Argument		: const char *name
  Argument		: vec3_t value
============
*/
int Q3_GetVector( int entID, int type, const char *name, vec3_t value )
{
	gentity_t	*ent = &g_entities[entID];
	int toGet = 0;
	if ( !ent )
	{
		return 0;
	}

	toGet = GetIDForString( setTable, name );	//FIXME: May want to make a "getTable" as well
	//FIXME: I'm getting really sick of these huge switch statements!

	//NOTENOTE: return true if the value was correctly obtained
	switch ( toGet )
	{
	case SET_PARM1:
	case SET_PARM2:
	case SET_PARM3:
	case SET_PARM4:
	case SET_PARM5:
	case SET_PARM6:
	case SET_PARM7:
	case SET_PARM8:
	case SET_PARM9:
	case SET_PARM10:
	case SET_PARM11:
	case SET_PARM12:
	case SET_PARM13:
	case SET_PARM14:
	case SET_PARM15:
	case SET_PARM16:
		if ( sscanf( ent->parms->parm[toGet - SET_PARM1], "%f %f %f", &value[0], &value[1], &value[2] ) != 3 ) {
			G_DebugPrint( WL_WARNING, "Q3_GetVector: failed sscanf on SET_PARM%d (%s)\n", toGet, name );
			VectorClear( value );
		}
		break;

	case SET_ORIGIN:
		VectorCopy(ent->r.currentOrigin, value);
		break;

	case SET_ANGLES:
		VectorCopy(ent->r.currentAngles, value);
		break;

	case SET_TELEPORT_DEST://## %v="0.0 0.0 0.0" # Set origin here as soon as the area is clear
		G_DebugPrint( WL_WARNING, "Q3_GetVector: SET_TELEPORT_DEST not implemented\n" );
		return 0;
		break;

	default:

		if ( trap->ICARUS_VariableDeclared( name ) != VTYPE_VECTOR )
			return 0;

		return trap->ICARUS_GetVectorVariable( name, value );
	}

	return 1;
}

static char *G_GetLocationForEnt( gentity_t *ent );

/*
============
Q3_GetString
  Description	:
  Return type	: int
  Argument		:  int entID
  Argument		: int type
  Argument		: const char *name
  Argument		: char **value
============
*/
int Q3_GetString( int entID, int type, const char *name, char **value )
{
	gentity_t	*ent = &g_entities[entID];
	int toGet = 0;
	if ( !ent )
	{
		return 0;
	}

	toGet = GetIDForString( setTable, name );	//FIXME: May want to make a "getTable" as well

	switch ( toGet )
	{
	case SET_ANIM_BOTH:
		*value = (char *) Q3_GetAnimBoth( ent );

		if ( !value || !value[0] )
			return 0;

		break;

	case SET_PARM1:
	case SET_PARM2:
	case SET_PARM3:
	case SET_PARM4:
	case SET_PARM5:
	case SET_PARM6:
	case SET_PARM7:
	case SET_PARM8:
	case SET_PARM9:
	case SET_PARM10:
	case SET_PARM11:
	case SET_PARM12:
	case SET_PARM13:
	case SET_PARM14:
	case SET_PARM15:
	case SET_PARM16:
		if ( ent->parms )
		{
			*value = (char *) ent->parms->parm[toGet - SET_PARM1];
		}
		else
		{
			G_DebugPrint( WL_WARNING, "Q3_GetString: invalid ent %s has no parms!\n", ent->targetname );
			return 0;
		}
		break;

	case SET_TARGET:
		*value = (char *) ent->target;
		break;

	case SET_LOCATION:
		// Script conditions read the current volume, independent of any
		// pending SET_LOCATION task. SP fails the get outside named areas.
		if ( level.gametype != GT_SINGLE_PLAYER || !value )
			return 0;
		*value = G_GetLocationForEnt( ent );
		return *value && **value;

	//# #sep Scripts and other file paths
	case SET_SPAWNSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when spawned //0 - do not change these, these are equal to BSET_SPAWN, etc
		*value = ent->behaviorSet[BSET_SPAWN];
		break;
	case SET_USESCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when used
		*value = ent->behaviorSet[BSET_USE];
		break;
	case SET_AWAKESCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when startled
		*value = ent->behaviorSet[BSET_AWAKE];
		break;
	case SET_ANGERSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script run when find an enemy for the first time
		*value = ent->behaviorSet[BSET_ANGER];
		break;
	case SET_ATTACKSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when you shoot
		*value = ent->behaviorSet[BSET_ATTACK];
		break;
	case SET_VICTORYSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when killed someone
		*value = ent->behaviorSet[BSET_VICTORY];
		break;
	case SET_LOSTENEMYSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when you can't find your enemy
		*value = ent->behaviorSet[BSET_LOSTENEMY];
		break;
	case SET_PAINSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when hit
		*value = ent->behaviorSet[BSET_PAIN];
		break;
	case SET_FLEESCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when hit and low health
		*value = ent->behaviorSet[BSET_FLEE];
		break;
	case SET_DEATHSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when killed
		*value = ent->behaviorSet[BSET_DEATH];
		break;
	case SET_DELAYEDSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run after a delay
		*value = ent->behaviorSet[BSET_DELAYED];
		break;
	case SET_BLOCKEDSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when blocked by teammate
		*value = ent->behaviorSet[BSET_BLOCKED];
		break;
	case SET_FFIRESCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when player has shot own team repeatedly
		*value = ent->behaviorSet[BSET_FFIRE];
		break;
	case SET_FFDEATHSCRIPT://## %s="NULL" !!"W:\game\base\scripts\!!#*.txt" # Script to run when player kills a teammate
		*value = ent->behaviorSet[BSET_FFDEATH];
		break;

	//# #sep Standard strings
	case SET_ENEMY://## %s="NULL" # Set enemy by targetname
		return 0;
		break;
	case SET_LEADER://## %s="NULL" # Set for BS_FOLLOW_LEADER
		return 0;
		break;
	case SET_CAPTURE://## %s="NULL" # Set captureGoal by targetname
		return 0;
		break;

	case SET_TARGETNAME://## %s="NULL" # Set/change your targetname
		*value = ent->targetname;
		break;
	case SET_PAINTARGET://## %s="NULL" # Set/change what to use when hit
		return 0;
		break;
	case SET_CAMERA_GROUP://## %s="NULL" # all ents with this cameraGroup will be focused on
		return 0;
		break;
	case SET_CAMERA_GROUP_TAG://## %s="NULL" # all ents with this cameraGroup will be focused on
		return 0;
		break;
	case SET_LOOK_TARGET://## %s="NULL" # object for NPC to look at
		if ( ent->client == NULL )
		{// NicJK campaign: SP's (was a "not supported" that still returned success)
			G_DebugPrint( WL_WARNING, "Q3_GetString: SET_LOOK_TARGET, %s not a client\n", ent->targetname );
			return 0;
		}
		if ( ent->client->renderInfo.lookTarget < 0 || ent->client->renderInfo.lookTarget >= ENTITYNUM_WORLD
			|| !g_entities[ent->client->renderInfo.lookTarget].targetname )
		{
			return 0;
		}
		*value = g_entities[ent->client->renderInfo.lookTarget].targetname;
		break;
	case SET_TARGET2://## %s="NULL" # Set/change your target2: on NPC's: this fires when they're knocked out by the red hypo
		return 0;
		break;

	case SET_REMOVE_TARGET://## %s="NULL" # Target that is fired when someone completes the BS_REMOVE behaviorState
		return 0;
		break;
	case SET_WEAPON:
		return 0;
		break;

	case SET_ITEM:
		return 0;
		break;
	case SET_MUSIC_STATE:
		return 0;
		break;
	//The below cannot be gotten
	case SET_NAVGOAL://## %s="NULL" # *Move to this navgoal then continue script
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_NAVGOAL not implemented\n" );
		return 0;
		break;
	case SET_VIEWTARGET://## %s="NULL" # Set angles toward ent by targetname
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_VIEWTARGET not implemented\n" );
		return 0;
		break;
	case SET_WATCHTARGET://## %s="NULL" # Set angles toward ent by targetname
		return 0;
		break;
	case SET_VIEWENTITY: {
		gentity_t *source = G_CampaignViewSource( entID );
		*value = source ? source->targetname : NULL;
		return *value != NULL;
	}
	case SET_CAPTIONTEXTCOLOR:	//## %s=""  # Color of text RED:WHITE:BLUE: YELLOW
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_CAPTIONTEXTCOLOR not implemented\n" );
		return 0;
		break;
	case SET_CENTERTEXTCOLOR:	//## %s=""  # Color of text RED:WHITE:BLUE: YELLOW
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_CENTERTEXTCOLOR not implemented\n" );
		return 0;
		break;
	case SET_SCROLLTEXTCOLOR:	//## %s=""  # Color of text RED:WHITE:BLUE: YELLOW
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_SCROLLTEXTCOLOR not implemented\n" );
		return 0;
		break;
	case SET_COPY_ORIGIN://## %s="targetname"  # Copy the origin of the ent with targetname to your origin
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_COPY_ORIGIN not implemented\n" );
		return 0;
		break;
	case SET_DEFEND_TARGET://## %s="targetname"  # This NPC will attack the target NPC's enemies
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_COPY_ORIGIN not implemented\n" );
		return 0;
		break;
	case SET_VIDEO_PLAY://## %s="filename" !!"W:\game\base\video\!!#*.roq" # Play a Video (inGame)
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_VIDEO_PLAY not implemented\n" );
		return 0;
		break;
	case SET_LOADGAME://## %s="exitholodeck" # Load the savegame that was auto-saved when you started the holodeck
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_LOADGAME not implemented\n" );
		return 0;
		break;
	case SET_LOCKYAW://## %s="off"  # Lock legs to a certain yaw angle (or "off" or "auto" uses current)
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_LOCKYAW not implemented\n" );
		return 0;
		break;
	case SET_SCROLLTEXT:	//## %s="" # key of text string to print
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_SCROLLTEXT not implemented\n" );
		return 0;
		break;
	case SET_LCARSTEXT:	//## %s="" # key of text string to print in LCARS frame
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_LCARSTEXT not implemented\n" );
		return 0;
		break;

	case SET_CENTERTEXT:
		G_DebugPrint( WL_WARNING, "Q3_GetString: SET_CENTERTEXT not implemented\n" );	// NicJK campaign: SP neither
		return 0;
		break;

	case SET_FULLNAME://## %s="NULL" # Set/change your targetname
		*value = ent->fullName;
		break;
	default:

		if ( trap->ICARUS_VariableDeclared( name ) != VTYPE_STRING )
			return 0;

		return trap->ICARUS_GetStringVariable( name, (const char *) *value );
	}

	return 1;
}

/*
============
MoveOwner
  Description	:
  Return type	: void
  Argument		: sharedEntity_t *self
============
*/
qboolean SpotWouldTelefrag2( gentity_t *mover, vec3_t dest );
void MoveOwner( gentity_t *self )
{
	gentity_t *owner = &g_entities[self->r.ownerNum];

	self->nextthink = level.time + FRAMETIME;
	self->think = G_FreeEntity;

	if ( !owner || !owner->inuse )
	{
		return;
	}

	if ( SpotWouldTelefrag2( owner, self->r.currentOrigin ) )
	{
		self->think = MoveOwner;
	}
	else
	{
		G_SetOrigin( owner, self->r.currentOrigin );
		trap->ICARUS_TaskIDComplete( (sharedEntity_t *)owner, TID_MOVE_NAV );
	}
}

/*
=============
Q3_SetTeleportDest

Copies passed origin to ent running script once there is nothing there blocking the spot
=============
*/
static qboolean Q3_SetTeleportDest( int entID, vec3_t org )
{
	gentity_t	*teleEnt = &g_entities[entID];

	if ( teleEnt )
	{
		if ( SpotWouldTelefrag2( teleEnt, org ) )
		{
			gentity_t *teleporter = G_SpawnLogical();

			G_SetOrigin( teleporter, org );
			teleporter->r.ownerNum = teleEnt->s.number;

			teleporter->think = MoveOwner;
			teleporter->nextthink = level.time + FRAMETIME;

			return qfalse;
		}
		else
		{
			G_SetOrigin( teleEnt, org );
		}
	}

	return qtrue;
}

/*
=============
Q3_SetOrigin

Sets the origin of an entity directly
=============
*/
static void Q3_SetOrigin( int entID, vec3_t origin )
{
	gentity_t	*ent = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetOrigin: bad ent %d\n", entID);
		return;
	}

	trap->UnlinkEntity ((sharedEntity_t *)ent);

	if(ent->client)
	{
		if ( level.gametype == GT_SINGLE_PLAYER && ent->NPC )
			VectorCopy( origin, ent->s.origin );
		VectorCopy(origin, ent->client->ps.origin);
		VectorCopy(origin, ent->r.currentOrigin);
		ent->client->ps.origin[2] += 1;

		VectorClear (ent->client->ps.velocity);
		ent->client->ps.pm_time = 160;		// hold time
		ent->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;

		ent->client->ps.eFlags ^= EF_TELEPORT_BIT;
		G_ResetTrail( ent );//unlagged

//		G_KillBox (ent);
	}
	else
	{
		G_SetOrigin( ent, origin );
	}

	trap->LinkEntity( (sharedEntity_t *)ent );
}

/*
=============
Q3_SetCopyOrigin

Copies origin of found ent into ent running script
=============`
*/
static void Q3_SetCopyOrigin( int entID, const char *name )
{
	gentity_t	*found = G_Find( NULL, FOFS(targetname), (char *) name);

	if(found)
	{
		Q3_SetOrigin( entID, found->r.currentOrigin );
		SetClientViewAngle( &g_entities[entID], found->s.angles );
	}
	else
	{
		G_DebugPrint( WL_WARNING, "Q3_SetCopyOrigin: ent %s not found!\n", name);
	}
}

/*
=============
Q3_SetVelocity

Set the velocity of an entity directly
=============
*/
static void Q3_SetVelocity( int entID, int axis, float speed )
{
	gentity_t	*found = &g_entities[entID];
	//FIXME: Not supported
	if(!found)
	{
		G_DebugPrint( WL_WARNING, "Q3_SetVelocity invalid entID %d\n", entID);
		return;
	}

	if(!found->client)
	{
		G_DebugPrint( WL_WARNING, "Q3_SetVelocity: not a client %d\n", entID);
		return;
	}

	//FIXME: add or set?
	found->client->ps.velocity[axis] += speed;

	found->client->ps.pm_time = 500;
	found->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
}

/*
=============
Q3_SetAngles

Sets the angles of an entity directly
=============
*/
static void Q3_SetDYaw( int entID, float data );
static void Q3_SetAngles( int entID, vec3_t angles )
{
	gentity_t	*ent = &g_entities[entID];


	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAngles: bad ent %d\n", entID);
		return;
	}

	if (ent->client)
	{
		SetClientViewAngle( ent, angles );
		// SP also changes the AI heading. Otherwise the next NPC update
		// turns a teleported actor back to its previous mark.
		if ( level.gametype == GT_SINGLE_PLAYER && ent->NPC )
			Q3_SetDYaw( entID, angles[YAW] );
	}
	else
	{
		VectorCopy( angles, ent->s.angles );
		if ( level.gametype == GT_SINGLE_PLAYER )
		{
			VectorCopy( angles, ent->s.apos.trBase );
			VectorCopy( angles, ent->r.currentAngles );
		}
	}
	trap->LinkEntity( (sharedEntity_t *)ent );
}

/*
=============
Q3_Lerp2Origin

Lerps the origin to the destination value
=============
*/
void Q3_Lerp2Origin( int taskID, int entID, vec3_t origin, float duration )
{
	gentity_t	*ent = &g_entities[entID];
	moverState_t moverState;

	if(!ent)
	{
		G_DebugPrint( WL_WARNING, "Q3_Lerp2Origin: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_Lerp2Origin: ent %d is NOT a mover!\n", entID);
		return;
	}

	if ( ent->s.eType != ET_MOVER )
	{
		ent->s.eType = ET_MOVER;
	}

	moverState = ent->moverState;

	if ( moverState == MOVER_POS1 || moverState == MOVER_2TO1 )
	{
		VectorCopy( ent->r.currentOrigin, ent->pos1 );
		VectorCopy( origin, ent->pos2 );

		if ( moverState == MOVER_POS1 && (ent->r.svFlags & SVF_MOVER_ADJ_AREA_PORTALS) )
		{// NicJK campaign: SP's SET_ADJUST_AREA_PORTALS - open the portal
			trap->AdjustAreaPortalState( (sharedEntity_t *)ent, qtrue );
		}

		moverState = MOVER_1TO2;
	}
	else if ( moverState == MOVER_POS2 || moverState == MOVER_1TO2 )
	{
		VectorCopy( ent->r.currentOrigin, ent->pos2 );
		VectorCopy( origin, ent->pos1 );

		moverState = MOVER_2TO1;
	}

	InitMoverTrData( ent );	//FIXME: This will probably break normal things that are being moved...

	ent->s.pos.trDuration = duration;

	// start it going
	MatchTeam( ent, moverState, level.time );
	//SetMoverState( ent, moverState, level.time );

	ent->reached = moverCallback;
	if ( ent->damage )
	{
		ent->blocked = Blocked_Mover;
	}
	if ( taskID != -1 )
	{
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );
	}
	// starting sound
	G_PlayDoorLoopSound( ent );//start looping sound
	G_PlayDoorSound( ent, BMS_START );	//play start sound

	trap->LinkEntity( (sharedEntity_t *)ent );
}

static void Q3_SetOriginOffset( int entID, int axis, float offset )
{
	gentity_t	*ent = &g_entities[entID];
	vec3_t origin;
	float duration;

	if(!ent)
	{
		G_DebugPrint( WL_WARNING, "Q3_SetOriginOffset: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetOriginOffset: ent %d is NOT a mover!\n", entID);
		return;
	}

	VectorCopy( ent->s.origin, origin );
	origin[axis] += offset;
	duration = 0;
	if ( ent->speed )
	{
		duration = fabs(offset)/fabs(ent->speed)*1000.0f;
	}
	Q3_Lerp2Origin( -1, entID, origin, duration );
}

/*
=============
Q3_SetEnemy

Sets the enemy of an entity
=============
*/
static void Q3_SetEnemy( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetEnemy: invalid entID %d\n", entID);
		return;
	}

	if( !Q_stricmp("NONE", name) || !Q_stricmp("NULL", name))
	{
		if(ent->NPC)
		{
			G_ClearEnemy(ent);
		}
		else
		{
			ent->enemy = NULL;
		}
	}
	else
	{
		gentity_t	*enemy = G_Find( NULL, FOFS(targetname), (char *) name);

		if(enemy == NULL)
		{
			G_DebugPrint( WL_ERROR, "Q3_SetEnemy: no such enemy: '%s'\n", name );
			return;
		}
		/*else if(enemy->health <= 0)
		{
			//G_DebugPrint( WL_ERROR, "Q3_SetEnemy: ERROR - desired enemy has health %d\n", enemy->health );
			return;
		}*/
		else
		{
			if(ent->NPC)
			{
				G_SetEnemy( ent, enemy );
				ent->cantHitEnemyCounter = 0;
			}
			else
			{
				G_SetEnemy(ent, enemy);
			}
		}
	}
}


/*
=============
Q3_SetLeader

Sets the leader of an NPC
=============
*/
static void Q3_SetLeader( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLeader: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetLeader: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	if( !Q_stricmp("NONE", name) || !Q_stricmp("NULL", name))
	{
		ent->client->leader = NULL;
	}
	else
	{
		gentity_t	*leader = G_Find( NULL, FOFS(targetname), (char *) name);

		if(leader == NULL)
		{
			//G_DebugPrint( WL_ERROR,"Q3_SetEnemy: unable to locate enemy: '%s'\n", name );
			return;
		}
		else if(leader->health <= 0)
		{
			//G_DebugPrint( WL_ERROR,"Q3_SetEnemy: ERROR - desired enemy has health %d\n", enemy->health );
			return;
		}
		else
		{
			ent->client->leader = leader;
		}
	}
}

/*
=============
Q3_SetNavGoal

Sets the navigational goal of an entity
=============
*/
static qboolean Q3_SetNavGoal( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[ entID ];
	vec3_t		goalPos;

	if ( !ent->health )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNavGoal: tried to set a navgoal (\"%s\") on a corpse! \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNavGoal: tried to set a navgoal (\"%s\") on a non-NPC: \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if ( !ent->NPC->tempGoal )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNavGoal: tried to set a navgoal (\"%s\") on a dead NPC: \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if ( !ent->NPC->tempGoal->inuse )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNavGoal: NPC's (\"%s\") navgoal is freed: \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if( Q_stricmp( "null", name) == 0
		|| Q_stricmp( "NULL", name) == 0 )
	{
		ent->NPC->goalEntity = NULL;
		trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_MOVE_NAV );
		return qfalse;
	}
	else
	{
		//Get the position of the goal
		if ( TAG_GetOrigin2( NULL, name, goalPos ) == qfalse )
		{
			gentity_t	*targ = G_Find(NULL, FOFS(targetname), (char*)name);
			if ( !targ )
			{
				G_DebugPrint( WL_ERROR, "Q3_SetNavGoal: can't find NAVGOAL \"%s\"\n", name );
				return qfalse;
			}
			else
			{
				ent->NPC->goalEntity = targ;
				ent->NPC->goalRadius = sqrt(ent->r.maxs[0]+ent->r.maxs[0]) + sqrt(targ->r.maxs[0]+targ->r.maxs[0]);
				ent->NPC->aiFlags &= ~NPCAI_TOUCHED_GOAL;
			}
		}
		else
		{
			int	goalRadius = TAG_GetRadius( NULL, name );
			NPC_SetMoveGoal( ent, goalPos, goalRadius, qtrue, -1, NULL );
			//We know we want to clear the lastWaypoint here
			ent->NPC->goalEntity->lastWaypoint = WAYPOINT_NONE;
			ent->NPC->aiFlags &= ~NPCAI_TOUCHED_GOAL;
	#ifdef _DEBUG
			//this is *only* for debugging navigation
			ent->NPC->tempGoal->target = G_NewString( name );
	#endif// _DEBUG
		return qtrue;
		}
	}
	return qfalse;
}
/*
============
SetLowerAnim
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int animID
============
*/
static void SetLowerAnim( int entID, int animID)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "SetLowerAnim: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "SetLowerAnim: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	G_SetAnim(ent,NULL,SETANIM_LEGS,animID,SETANIM_FLAG_RESTART|SETANIM_FLAG_HOLD|SETANIM_FLAG_OVERRIDE,0);
	// ICARUS can run after this NPC's last movement update. Publish the
	// accepted cinematic track in this snapshot, as SP does on assignment.
	if ( level.gametype == GT_SINGLE_PLAYER && ent->s.eType == ET_NPC &&
		BG_CinematicAnim( ent->localAnimIndex, animID ) && ent->client->ps.legsAnim == animID )
	{
		// SP holds from the first frame to the last. A later script hold overrides this.
		const animation_t *pose = &bgAllAnims[ent->localAnimIndex].anims[animID];
		if ( pose->numFrames > 1 )
			ent->client->ps.legsTimer = (pose->numFrames - 1) * abs( pose->frameLerp );
		ent->s.legsAnim = animID;
		ent->s.legsFlip = ent->client->ps.legsFlip;
		ent->s.time &= ~0xffff; // clear only the previous named leg animation
	}
}

/*
============
SetUpperAnim
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int animID
============
*/
static void SetUpperAnim ( int entID, int animID)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "SetUpperAnim: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "SetLowerAnim: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	G_SetAnim(ent,NULL,SETANIM_TORSO,animID,SETANIM_FLAG_RESTART|SETANIM_FLAG_HOLD|SETANIM_FLAG_OVERRIDE,0);
	if ( level.gametype == GT_SINGLE_PLAYER && ent->s.eType == ET_NPC &&
		BG_CinematicAnim( ent->localAnimIndex, animID ) && ent->client->ps.torsoAnim == animID )
	{
		// SP holds from the first frame to the last. A later script hold overrides this.
		const animation_t *pose = &bgAllAnims[ent->localAnimIndex].anims[animID];
		if ( pose->numFrames > 1 )
			ent->client->ps.torsoTimer = (pose->numFrames - 1) * abs( pose->frameLerp );
		ent->s.torsoAnim = animID;
		ent->s.torsoFlip = ent->client->ps.torsoFlip;
		ent->s.time &= 0xffff; // leave a separate leg track intact
	}
}

/*
=============
Q3_SetAnimUpper

Sets the upper animation of an entity
=============
*/
extern qboolean G_CampaignIsOutcast( void );

// The Academy rig omits Outcast's numbered talk gestures. A successful
// ICARUS task on a missing clip can leave the prior infinite hold in place.
// Keep native clips when present. Otherwise use a talking pose and keep
// the Outcast clip's (frames - 1) * 50 ms timing, at least one tick.
static int Q3_CampaignAnim( int entID, const char *name, int *duration )
{
	static const struct { const char *name; int ms; } gestures[] = {
		{ "BOTH_TALKGESTURE1", 3000 },
		{ "BOTH_TALKGESTURE10", 1900 },
		{ "BOTH_TALKGESTURE11START", 1600 },
		{ "BOTH_TALKGESTURE11STOP", 750 },
		{ "BOTH_TALKGESTURE12", 8400 },
		{ "BOTH_TALKGESTURE13", 5950 },
		{ "BOTH_TALKGESTURE13START", 900 },
		{ "BOTH_TALKGESTURE13STOP", 950 },
		{ "BOTH_TALKGESTURE14", 2900 },
		{ "BOTH_TALKGESTURE15", 5450 },
		{ "BOTH_TALKGESTURE15START", 700 },
		{ "BOTH_TALKGESTURE15STOP", 450 },
		{ "BOTH_TALKGESTURE16", 2650 },
		{ "BOTH_TALKGESTURE17", 2500 },
		{ "BOTH_TALKGESTURE18", 8000 },
		{ "BOTH_TALKGESTURE19START", 2200 },
		{ "BOTH_TALKGESTURE19STOP", 1150 },
		{ "BOTH_TALKGESTURE2", 1900 },
		{ "BOTH_TALKGESTURE20START", 1500 },
		{ "BOTH_TALKGESTURE21", 900 },
		{ "BOTH_TALKGESTURE22", 1600 },
		{ "BOTH_TALKGESTURE23", 3350 },
		{ "BOTH_TALKGESTURE3", 2350 },
		{ "BOTH_TALKGESTURE4", 8000 },
		{ "BOTH_TALKGESTURE4START", 1000 },
		{ "BOTH_TALKGESTURE4STOP", 1000 },
		{ "BOTH_TALKGESTURE5START", 1200 },
		{ "BOTH_TALKGESTURE5", 50 },
		{ "BOTH_TALKGESTURE6START", 2000 },
		{ "BOTH_TALKGESTURE6STOP", 600 },
		{ "BOTH_TALKGESTURE6", 50 },
		{ "BOTH_TALKGESTURE7", 1550 },
		{ "BOTH_TALKGESTURE7START", 1400 },
		{ "BOTH_TALKGESTURE8START", 2200 },
		{ "BOTH_TALKGESTURE8", 50 },
		{ "BOTH_TALKGESTURE9", 2100 },
	};
	const gentity_t *ent = &g_entities[entID];
	const int anim = GetIDForString( animTable, name );
	unsigned int i;

	*duration = 0;
	if ( level.gametype == GT_SINGLE_PLAYER && ent->client && anim >= 0 &&
		anim < MAX_ANIMATIONS && ent->localAnimIndex >= 0 && ent->localAnimIndex < MAX_ANIM_FILES &&
		bgAllAnims[ent->localAnimIndex].anims && G_CampaignIsAcademy() )
	{
		// SP holds a scripted clip over the intervals between frames. Read
		// the actor's table so per-model overrides keep their own timing.
		const animation_t *clip = &bgAllAnims[ent->localAnimIndex].anims[anim];
		if ( clip->numFrames > 1 )
			*duration = ( clip->numFrames - 1 ) * abs( clip->frameLerp );
		return anim;
	}
	if ( level.gametype != GT_SINGLE_PLAYER || !ent->client ||
		Q_stricmpn( name, "BOTH_TALKGESTURE", sizeof( "BOTH_TALKGESTURE" ) - 1 ) || !G_CampaignIsOutcast() ||
		( anim >= 0 && BG_HasAnimation( ent->localAnimIndex, anim ) ) )
		return anim;

	for ( i = 0; i < ARRAY_LEN( gestures ); ++i )
	{
		if ( !Q_stricmp( name, gestures[i].name ) )
		{
			const int clip = gestures[i].ms < 1800 ? BOTH_STAND1_TALK1 : BOTH_TALK1;
			if ( !BG_HasAnimation( ent->localAnimIndex, clip ) )
				return -1;
			*duration = gestures[i].ms;
			return clip;
		}
	}
	return anim;
}

static qboolean Q3_SetAnimUpper( int entID, const char *anim_name )
{
	int duration;
	int animID = Q3_CampaignAnim( entID, anim_name, &duration );

	if( animID == -1 )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAnimUpper: unknown animation sequence '%s'\n", anim_name );
		return qfalse;
	}

	/*
	if ( !PM_HasAnimation( SV_GentityNum(entID), animID ) )
	{
		return qfalse;
	}
	*/

	SetUpperAnim( entID, animID );
	if ( duration && g_entities[entID].client->ps.torsoAnim == animID )
		g_entities[entID].client->ps.torsoTimer = duration;
	return qtrue;
}

/*
=============
Q3_SetAnimLower

Sets the lower animation of an entity
=============
*/
static qboolean Q3_SetAnimLower( int entID, const char *anim_name )
{
	int duration;
	int animID = Q3_CampaignAnim( entID, anim_name, &duration );

	if( animID == -1 )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAnimLower: unknown animation sequence '%s'\n", anim_name );
		return qfalse;
	}

	/*
	if ( !PM_HasAnimation( SV_GentityNum(entID), animID ) )
	{
		return qfalse;
	}
	*/

	SetLowerAnim( entID, animID );
	if ( duration && g_entities[entID].client->ps.legsAnim == animID )
		g_entities[entID].client->ps.legsTimer = duration;
	return qtrue;
}

/*
============
Q3_SetAnimHoldTime
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int int_data
  Argument		: qboolean lower
============
*/
static void Q3_SetAnimHoldTime( int entID, int int_data, qboolean lower )
{//NicJK campaign: SP's - how long the current animation holds; -1 until a script says otherwise, 0 lets it go
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAnimHoldTime: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetAnimHoldTime: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	if ( int_data < 0 )
	{//SP's -1: hold it until a script lets it go (cinematic poses: BOTH_CIN_*) - MP only holds while the timer is above 0
		int_data = 0x3fffffff;
	}
	if ( lower )
	{
		ent->client->ps.legsTimer = int_data;
	}
	else
	{
		ent->client->ps.torsoTimer = int_data;
	}
}

/*
============
Q3_SetHealth
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int data
============
*/
static void Q3_SetHealth( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetHealth: invalid entID %d\n", entID);
		return;
	}

	if ( data < 0 )
	{
		data = 0;
	}

	ent->health = data;

	if(!ent->client)
	{
		return;
	}

	ent->client->ps.stats[STAT_HEALTH] = data;

	// SP sets an NPC's health directly. Calling player_die here replaces
	// the next scripted pose and schedules the actor for corpse removal.
	if ( ent->NPC && ent->s.eType == ET_NPC && G_CampaignIsAcademy() )
	{
		if ( data > ent->client->ps.stats[STAT_MAX_HEALTH] )
		{
			ent->client->ps.stats[STAT_MAX_HEALTH] = data;
			ent->client->pers.maxHealth = data;
		}
		if ( ent->s.shouldtarget )
		{
			if ( data > ent->maxHealth )
				ent->maxHealth = data;
			G_ScaleNetHealth( ent );
		}
		return;
	}

	if ( ent->client->ps.stats[STAT_HEALTH] > ent->client->ps.stats[STAT_MAX_HEALTH] )
	{
		ent->health = ent->client->ps.stats[STAT_HEALTH] = ent->client->ps.stats[STAT_MAX_HEALTH];
	}
	if ( data == 0 )
	{
		ent->health = 1;
		if ( ent->client->sess.sessionTeam == TEAM_SPECTATOR )
		{ //this would be silly
			return;
		}

		if ( ent->client->tempSpectate >= level.time )
		{ //this would also be silly
			return;
		}

		ent->flags &= ~FL_GODMODE;
		ent->client->ps.stats[STAT_HEALTH] = ent->health = -999;
		player_die (ent, ent, ent, 100000, MOD_FALLING);
	}
}


/*
============
Q3_SetArmor
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int data
============
*/
static void Q3_SetArmor( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetArmor: invalid entID %d\n", entID);
		return;
	}

	if(!ent->client)
	{
		return;
	}

	ent->client->ps.stats[STAT_ARMOR] = data;
	if ( ent->client->ps.stats[STAT_ARMOR] > ent->client->ps.stats[STAT_MAX_HEALTH] )
	{
		ent->client->ps.stats[STAT_ARMOR] = ent->client->ps.stats[STAT_MAX_HEALTH];
	}
}


/*
============
Q3_SetBState
  Description	:
  Return type	: static qboolean
  Argument		:  int entID
  Argument		: const char *bs_name
FIXME: this should be a general NPC wrapper function
	that is called ANY time	a bState is changed...
============
*/
static qboolean Q3_SetBState( int entID, const char *bs_name )
{
	gentity_t	*ent  = &g_entities[entID];
	bState_t	bSID;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetBState: invalid entID %d\n", entID);
		return qtrue;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetBState: '%s' is not an NPC\n", ent->targetname );
		return qtrue;//ok to complete
	}

	bSID = (bState_t)(GetIDForString( BSTable, bs_name ));
	if ( bSID != (bState_t)-1 )
	{
		if ( bSID == BS_SEARCH || bSID == BS_WANDER )
		{
			//FIXME: Reimplement

			if( ent->waypoint != WAYPOINT_NONE )
			{
				NPC_BSSearchStart( ent->waypoint, bSID );
			}
			else
			{
				ent->waypoint = NAV_FindClosestWaypointForEnt( ent, WAYPOINT_NONE );

				if( ent->waypoint != WAYPOINT_NONE )
				{
					NPC_BSSearchStart( ent->waypoint, bSID );
				}
				/*else if( ent->lastWaypoint >=0 && ent->lastWaypoint < num_waypoints )
				{
					NPC_BSSearchStart( ent->lastWaypoint, bSID );
				}
				else if( ent->lastValidWaypoint >=0 && ent->lastValidWaypoint < num_waypoints )
				{
					NPC_BSSearchStart( ent->lastValidWaypoint, bSID );
				}*/
				else
				{
					G_DebugPrint( WL_ERROR, "Q3_SetBState: '%s' is not in a valid waypoint to search from!\n", ent->targetname );
					return qtrue;
				}
			}
		}


		ent->NPC->tempBehavior = BS_DEFAULT;//need to clear any temp behaviour
		if ( ent->NPC->behaviorState == BS_NOCLIP && bSID != BS_NOCLIP )
		{//need to rise up out of the floor after noclipping
			ent->r.currentOrigin[2] += 0.125;
			G_SetOrigin( ent, ent->r.currentOrigin );
		}
		// After camera release an explicit return to AI ends the map
		// performance. MP's positive stand-in for an indefinite SP hold
		// otherwise keeps the walking and ready paths locked in that bank.
		if ( level.gametype == GT_SINGLE_PLAYER && ent->client && !G_CampaignInCamera() &&
			ent->NPC->behaviorState == BS_CINEMATIC && bSID == BS_DEFAULT )
		{
			playerState_t *ps = &ent->client->ps;
			if ( BG_CinematicAnim( ent->localAnimIndex, ps->legsAnim ) )
				ps->legsTimer = 0;
			if ( BG_CinematicAnim( ent->localAnimIndex, ps->torsoAnim ) )
				ps->torsoTimer = 0;
		}
		ent->NPC->behaviorState = bSID;
		if ( bSID == BS_DEFAULT )
		{
			ent->NPC->defaultBehavior = bSID;
		}
	}

	ent->NPC->aiFlags &= ~NPCAI_TOUCHED_GOAL;

//	if ( bSID == BS_FLY )
//	{//FIXME: need a set bState wrapper
//		ent->client->moveType = MT_FLYSWIM;
//	}
//	else
	{
		//FIXME: these are presumptions!
		//Q3_SetGravity( entID, g_gravity->value );
		//ent->client->moveType = MT_RUNJUMP;
	}

	if ( bSID == BS_NOCLIP )
	{
		ent->client->noclip = qtrue;
	}
	else
	{
		ent->client->noclip = qfalse;
	}

/*
	if ( bSID == BS_FACE || bSID == BS_POINT_AND_SHOOT || bSID == BS_FACE_ENEMY )
	{
		ent->NPC->aimTime = level.time + 5 * 1000;//try for 5 seconds
		return qfalse;//need to wait for task complete message
	}
*/

//	if ( bSID == BS_SNIPER || bSID == BS_ADVANCE_FIGHT )
	if ( bSID == BS_ADVANCE_FIGHT )
	{
		return qfalse;//need to wait for task complete message
	}

/*
	if ( bSID == BS_SHOOT || bSID == BS_POINT_AND_SHOOT )
	{//Let them shoot right NOW
		ent->NPC->shotTime = ent->attackDebounceTime = level.time;
	}
*/
	if ( bSID == BS_JUMP )
	{
		ent->NPC->jumpState = JS_FACING;
	}

	return qtrue;//ok to complete
}


/*
============
Q3_SetTempBState
  Description	:
  Return type	: static qboolean
  Argument		:  int entID
  Argument		: const char *bs_name
============
*/
static qboolean Q3_SetTempBState( int entID, const char *bs_name )
{
	gentity_t	*ent  = &g_entities[entID];
	bState_t	bSID;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetTempBState: invalid entID %d\n", entID);
		return qtrue;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetTempBState: '%s' is not an NPC\n", ent->targetname );
		return qtrue;//ok to complete
	}

	bSID = (bState_t)(GetIDForString( BSTable, bs_name ));
	if ( bSID != (bState_t)-1 )
	{
		ent->NPC->tempBehavior = bSID;
	}

/*
	if ( bSID == BS_FACE || bSID == BS_POINT_AND_SHOOT || bSID == BS_FACE_ENEMY )
	{
		ent->NPC->aimTime = level.time + 5 * 1000;//try for 5 seconds
		return qfalse;//need to wait for task complete message
	}
*/

/*
	if ( bSID == BS_SHOOT || bSID == BS_POINT_AND_SHOOT )
	{//Let them shoot right NOW
		ent->NPC->shotTime = ent->attackDebounceTime = level.time;
	}
*/
	return qtrue;//ok to complete
}


/*
============
Q3_SetDefaultBState
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: const char *bs_name
============
*/
static void Q3_SetDefaultBState( int entID, const char *bs_name )
{
	gentity_t	*ent  = &g_entities[entID];
	bState_t	bSID;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDefaultBState: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetDefaultBState: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	bSID = (bState_t)(GetIDForString( BSTable, bs_name ));
	if ( bSID != (bState_t)-1 )
	{
		ent->NPC->defaultBehavior = bSID;
	}
}


/*
============
Q3_SetDPitch
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetDPitch( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];
	int pitchMin;
	int pitchMax;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDPitch: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC || !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetDPitch: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	pitchMin = -ent->client->renderInfo.headPitchRangeUp + 1;
	pitchMax = ent->client->renderInfo.headPitchRangeDown - 1;

	//clamp angle to -180 -> 180
	data = AngleNormalize180( data );

	//Clamp it to my valid range
	if ( data < -1 )
	{
		if ( data < pitchMin )
		{
			data = pitchMin;
		}
	}
	else if ( data > 1 )
	{
		if ( data > pitchMax )
		{
			data = pitchMax;
		}
	}

	ent->NPC->lockedDesiredPitch = ent->NPC->desiredPitch = data;
}


/*
============
Q3_SetDYaw
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetDYaw( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDYaw: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetDYaw: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	if(!ent->enemy)
	{//don't mess with this if they're aiming at someone
		ent->NPC->lockedDesiredYaw = ent->NPC->desiredYaw = ent->s.angles[1] = data;
	}
	else
	{
		G_DebugPrint( WL_WARNING, "Could not set DYAW: '%s' has an enemy (%s)!\n", ent->targetname, ent->enemy->targetname );
	}
}


/*
============
Q3_SetShootDist
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetShootDist( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetShootDist: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetShootDist: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.shootDistance = data;
}


/*
============
Q3_SetVisrange
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetVisrange( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetVisrange: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetVisrange: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.visrange = data;
}


/*
============
Q3_SetEarshot
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetEarshot( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetEarshot: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetEarshot: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.earshot = data;
}


/*
============
Q3_SetVigilance
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetVigilance( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetVigilance: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetVigilance: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.vigilance = data;
}


/*
============
Q3_SetVFOV
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int data
============
*/
static void Q3_SetVFOV( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetVFOV: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetVFOV: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.vfov = data;
}


/*
============
Q3_SetHFOV
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int data
============
*/
static void Q3_SetHFOV( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetHFOV: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetHFOV: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.hfov = data;
}


/*
============
Q3_SetWidth
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: float data
============
*/
static void Q3_SetWidth( int entID, int data )
{// NicJK campaign: SP's Q3_SetWidth
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetWidth: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetWidth: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->r.maxs[0] = ent->r.maxs[1] =  data;
	ent->r.mins[0] = ent->r.mins[1] = -data;
	trap->LinkEntity( (sharedEntity_t *)ent );
}

/*
============
Q3_SetTimeScale
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: const char *data
============
*/
static void Q3_SetTimeScale( int entID, const char *data )
{
	trap->Cvar_Set("timescale", data);
}


/*
============
Q3_SetInvisible
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: qboolean invisible
============
*/
static void Q3_SetInvisible( int entID, qboolean invisible )
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetInvisible: invalid entID %d\n", entID);
		return;
	}

	if ( invisible )
	{
		self->s.eFlags |= EF_NODRAW;
		if ( self->client )
		{
			self->client->ps.eFlags |= EF_NODRAW;
		}
		self->r.contents = 0;
	}
	else
	{
		self->s.eFlags &= ~EF_NODRAW;
		if ( self->client )
		{
			self->client->ps.eFlags &= ~EF_NODRAW;
		}
	}
}

/*
============
Q3_SetVampire
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: qboolean vampire
============
*/
static void Q3_SetVampire( int entID, qboolean vampire )
{// NicJK campaign: SP's vampire is only a look (PW_DISINT_2, the ghost shell drawn by SP's cgame)
	G_DebugPrint( WL_WARNING, "Q3_SetVampire: campaign cgame step pending\n" );
}
/*
============
Q3_SetGreetAllies
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: qboolean greet
============
*/
static void Q3_SetGreetAllies( int entID, qboolean greet )
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetGreetAllies: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetGreetAllies: ent %s is not an NPC!\n", self->targetname );
		return;
	}

	if ( greet )
	{
		self->NPC->aiFlags |= NPCAI_GREET_ALLIES;
	}
	else
	{
		self->NPC->aiFlags &= ~NPCAI_GREET_ALLIES;
	}
}


/*
============
Q3_SetViewTarget
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *name
============
*/
static void Q3_SetViewTarget (int entID, const char *name)
{
	gentity_t	*self  = &g_entities[entID];
	gentity_t	*viewtarget = G_Find( NULL, FOFS(targetname), (char *) name);
	vec3_t		viewspot, selfspot, viewvec, viewangles;

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetViewTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetViewTarget: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	//FIXME: Exception handle here
	if (viewtarget == NULL)
	{
		G_DebugPrint( WL_WARNING, "Q3_SetViewTarget: can't find ViewTarget: '%s'\n", name );
		return;
	}

	//FIXME: should we set behavior to BS_FACE and keep facing this ent as it moves
	//around for a script-specified length of time...?
	VectorCopy ( self->s.origin, selfspot );
	selfspot[2] += self->client->ps.viewheight;

	if ( viewtarget->client )
	{
		VectorCopy ( viewtarget->client->renderInfo.eyePoint, viewspot );
	}
	else
	{
		VectorCopy ( viewtarget->s.origin, viewspot );
	}

	VectorSubtract( viewspot, selfspot, viewvec );

	vectoangles( viewvec, viewangles );

	Q3_SetDYaw( entID, viewangles[YAW] );
	Q3_SetDPitch( entID, viewangles[PITCH] );
}


/*
============
Q3_SetWatchTarget
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *name
============
*/
static void Q3_SetWatchTarget (int entID, const char *name)
{
	gentity_t	*self  = &g_entities[entID];
	gentity_t	*watchTarget = NULL;

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetWatchTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetWatchTarget: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if ( Q_stricmp( "NULL", name ) == 0 || Q_stricmp( "NONE", name ) == 0 || ( self->targetname && (Q_stricmp( self->targetname, name ) == 0) ) )
	{//clearing watchTarget
		self->NPC->watchTarget = NULL;
	}

	watchTarget = G_Find( NULL, FOFS(targetname), (char *) name);
	if ( watchTarget == NULL )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetWatchTarget: can't find WatchTarget: '%s'\n", name );
		return;
	}

	self->NPC->watchTarget = watchTarget;
}

void Q3_SetLoopSound(int entID, const char *name)
{
	sfxHandle_t	index;
	gentity_t	*self  = &g_entities[entID];

	if ( Q_stricmp( "NULL", name ) == 0 || Q_stricmp( "NONE", name )==0)
	{
		self->s.loopSound = 0;
		self->s.loopIsSoundset = qfalse;
		return;
	}

	index = G_SoundIndex( (char*)name );

	if (index)
	{
		self->s.loopSound = index;
		self->s.loopIsSoundset = qfalse;
	}
	else
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLoopSound: can't find sound file: '%s'\n", name );
	}
}

void Q3_SetICARUSFreeze( int entID, const char *name, qboolean freeze )
{
	gentity_t	*self  = G_Find( NULL, FOFS(targetname), name );
	if ( !self )
	{//hmm, targetname failed, try script_targetname?
		self = G_Find( NULL, FOFS(script_targetname), name );
	}

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetICARUSFreeze: invalid ent %s\n", name);
		return;
	}

	if ( freeze )
	{
		self->r.svFlags |= SVF_ICARUS_FREEZE;
	}
	else
	{
		self->r.svFlags &= ~SVF_ICARUS_FREEZE;
	}
}

/*
============
Q3_SetViewEntity
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *name
============
*/
void Q3_SetViewEntity(int entID, const char *name)
{
	if ( level.gametype != GT_SINGLE_PLAYER || entID < 0 || entID >= level.maxclients ) return;
	if ( !VALIDSTRING( name ) || !Q_stricmp( name, "NULL" ) || !Q_stricmp( name, "none" ) ) {
		G_CampaignSetView( entID, NULL );
	} else {
		gentity_t *source = G_Find( NULL, FOFS( targetname ), name );
		if ( source && source->s.number < ENTITYNUM_WORLD ) G_CampaignSetView( entID, source );
	}
}

/*
============
Q3_SetWeapon
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *wp_name
============
*/
extern void ChangeWeapon( gentity_t *ent, int newWeapon );
static void Q3_SetWeapon (int entID, const char *wp_name)
{
	gentity_t	*ent  = &g_entities[entID];
	int		wp = GetIDForString( WPTable, wp_name );
	if ( level.gametype == GT_SINGLE_PLAYER && ent->client && !Q_stricmp( wp_name, "drop" ) )
	{
		TossClientWeapon( ent, vec3_origin, 0 );
		wp = WP_NONE;
	}

	if ( wp < 0 || wp >= WP_NUM_WEAPONS || !ent->client )
	{//NicJK: an unknown weapon or no client: keep what it has (was a crash)
		G_DebugPrint( WL_WARNING, "Q3_SetWeapon: weapon %s not available in MP\n", wp_name );
		return;
	}
	if ( ( entID < MAX_CLIENTS || level.gametype != GT_SINGLE_PLAYER ) && wp >= WP_NUM_PLAYER_WEAPONS )
	{//NicJK campaign: SP's NPC-only weapons (WP_SCEPTER, WP_TUSKEN_STAFF, ...) are never a player's
		G_DebugPrint( WL_WARNING, "Q3_SetWeapon: %s is an NPC-only weapon, not for a player\n", wp_name );
		return;
	}
	if ( level.gametype == GT_SINGLE_PLAYER )
	{
		playerState_t *ps = &ent->client->ps;
		// SP G_SetWeapon distinguishes an empty hand from lost inventory.
		if ( ent->NPC )
		{
			ent->NPC->aiFlags &= ~NPCAI_MATCHPLAYERWEAPON;
			if ( wp != WP_NONE )
				ps->stats[STAT_WEAPONS] = (1 << wp);
			ChangeWeapon( ent, wp );
		}
		else if ( wp != WP_NONE )
			ps->stats[STAT_WEAPONS] |= (1 << wp);
		// SP initializes blade data when a script supplies the first
		// saber. MP also needs its owner entity for the primary blade.
		// A thrown or disarmed saber already has a stored entity.
		if ( wp == WP_SABER && !ps->saberEntityNum && !ent->client->saberStoredIndex )
			WP_SaberInitBladeData( ent );
		ps->weapon = ent->s.weapon = ent->client->pers.cmd.weapon = wp;
		ps->weaponstate = WEAPON_READY;
		return;
	}
	ent->client->ps.stats[STAT_WEAPONS] = (1<<wp);
	ChangeWeapon( ent, wp );
}

/*
============
Q3_SetItem
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *wp_name
============
*/
static void Q3_SetItem (int entID, const char *item_name)
{// NicJK campaign: SP's Q3_SetItem - SP's inventory items as MP's holdable items
	gentity_t	*self  = &g_entities[entID];
	int			hi = -1;

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetItem: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetItem: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	if ( !Q_stricmp( item_name, "INV_ELECTROBINOCULARS" ) )		hi = HI_BINOCULARS;
	else if ( !Q_stricmp( item_name, "INV_BACTA_CANISTER" ) )	hi = HI_MEDPAC;
	else if ( !Q_stricmp( item_name, "INV_SEEKER" ) )			hi = HI_SEEKER;
	else if ( !Q_stricmp( item_name, "INV_SENTRY" ) )			hi = HI_SENTRY_GUN;
	else if ( !Q_stricmp( item_name, "INV_LIGHTAMP_GOGGLES" ) )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetItem: MP has no light amp goggles\n" );
		return;
	}
	else
	{
		G_DebugPrint( WL_ERROR, "Q3_SetItem: unknown item %s\n", item_name );
		return;
	}

	// SP counts up to 5 bacta / seekers / sentries; MP's holdables are one each
	self->client->ps.stats[STAT_HOLDABLE_ITEMS] |= ( 1 << hi );
	if ( !self->client->ps.stats[STAT_HOLDABLE_ITEM] )
	{
		gitem_t	*item = BG_FindItemForHoldable( hi );

		if ( item )
		{
			self->client->ps.stats[STAT_HOLDABLE_ITEM] = item - bg_itemlist;
		}
	}
}



/*
============
Q3_SetWalkSpeed
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: int int_data
============
*/
static void Q3_SetWalkSpeed (int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetWalkSpeed: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetWalkSpeed: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data == 0)
	{
		self->NPC->stats.walkSpeed = self->client->ps.speed = 1;
	}

	self->NPC->stats.walkSpeed = self->client->ps.speed = int_data;
}


/*
============
Q3_SetRunSpeed
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: int int_data
============
*/
static void Q3_SetRunSpeed (int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetRunSpeed: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetRunSpeed: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data == 0)
	{
		self->NPC->stats.runSpeed = self->client->ps.speed = 1;
	}

	self->NPC->stats.runSpeed = self->client->ps.speed = int_data;
}


/*
============
Q3_SetYawSpeed
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: float float_data
============
*/
static void Q3_SetYawSpeed (int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetYawSpeed: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetYawSpeed: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	self->NPC->stats.yawSpeed = float_data;
}


/*
============
Q3_SetAggression
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: int int_data
============
*/
static void Q3_SetAggression(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];


	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAggression: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetAggression: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data < 1 || int_data > 5)
		return;

	self->NPC->stats.aggression = int_data;
}


/*
============
Q3_SetAim
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: int int_data
============
*/
static void Q3_SetAim(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAim: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetAim: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data < 1 || int_data > 5)
		return;

	self->NPC->stats.aim = int_data;
}


/*
============
Q3_SetFriction
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: int int_data
============
*/
static void Q3_SetFriction(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetFriction: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetFriction: '%s' is not an NPC/player!\n", self->targetname );
		return;
	}

	G_DebugPrint( WL_WARNING, "Q3_SetFriction currently unsupported in MP\n");
	//	self->client->ps.friction = int_data;
}


/*
============
Q3_SetGravity
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: float float_data
============
*/
static void Q3_SetGravity(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetGravity: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetGravity: '%s' is not an NPC/player!\n", self->targetname );
		return;
	}

	//FIXME: what if we want to return them to normal global gravity?
	if ( self->NPC )
	{
		self->NPC->aiFlags |= NPCAI_CUSTOM_GRAVITY;
	}
	self->client->ps.gravity = float_data;
}


/*
============
Q3_SetWait
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: float float_data
============
*/
static void Q3_SetWait(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetWait: invalid entID %d\n", entID);
		return;
	}

	self->wait = float_data;
}


static void Q3_SetShotSpacing(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetShotSpacing: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetShotSpacing: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	self->NPC->aiFlags &= ~NPCAI_BURST_WEAPON;
	self->NPC->burstSpacing = int_data;
}

/*
============
Q3_SetFollowDist
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: float float_data
============
*/
static void Q3_SetFollowDist(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetFollowDist: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client || !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetFollowDist: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	self->NPC->followDist = float_data;
}


/*
============
Q3_SetScale
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: float float_data
============
*/
static void Q3_SetScale(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetScale: invalid entID %d\n", entID);
		return;
	}

	if (self->client)
	{
		self->client->ps.iModelScale = float_data*100.0f;
	}
	else
	{
		self->s.iModelScale = float_data*100.0f;
	}
}

/*
============
Q3_GameSideCheckStringCounterIncrement
  Description	:
  Return type	: static float
  Argument		: const char *string
============
*/
static float Q3_GameSideCheckStringCounterIncrement( const char *string )
{
	char	*numString;
	float	val = 0.0f;

	if ( string[0] == '+' )
	{//We want to increment whatever the value is by whatever follows the +
		if ( string[1] )
		{
			numString = (char *)&string[1];
			val = atof( numString );
		}
	}
	else if ( string[0] == '-' )
	{//we want to decrement
		if ( string[1] )
		{
			numString = (char *)&string[1];
			val = atof( numString ) * -1;
		}
	}

	return val;
}

/*
============
Q3_SetCount
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *data
============
*/
static void Q3_SetCount(int entID, const char *data)
{
	gentity_t	*self  = &g_entities[entID];
	float		val = 0.0f;

	//FIXME: use FOFS() stuff here to make a generic entity field setting?
	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetCount: invalid entID %d\n", entID);
		return;
	}

	if ( (val = Q3_GameSideCheckStringCounterIncrement( data )) )
	{
		self->count += (int)(val);
	}
	else
	{
		self->count = atoi((char *) data);
	}
}


/*
============
Q3_SetTargetName
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *targetname
============
*/
static void Q3_SetTargetName (int entID, const char *targetname)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetTargetName: invalid entID %d\n", entID);
		return;
	}

	if(!Q_stricmp("NULL", ((char *)targetname)))
	{
		self->targetname = NULL;
	}
	else
	{
		self->targetname = G_NewString( targetname );
	}
}


/*
============
Q3_SetTarget
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *target
============
*/
static void Q3_SetTarget (int entID, const char *target)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetTarget: invalid entID %d\n", entID);
		return;
	}

	if(!Q_stricmp("NULL", ((char *)target)))
	{
		self->target = NULL;
	}
	else
	{
		self->target = G_NewString( target );
	}
}

/*
============
Q3_SetTarget2
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *target
============
*/
static void Q3_SetTarget2 (int entID, const char *target2)
{
	G_DebugPrint( WL_WARNING, "Q3_SetTarget2 does not exist in MP\n");
	/*
	sharedEntity_t	*self  = SV_GentityNum(entID);

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetTarget2: invalid entID %d\n", entID);
		return;
	}

	if(!Q_stricmp("NULL", ((char *)target2)))
	{
		self->target2 = NULL;
	}
	else
	{
		self->target2 = G_NewString( target2 );
	}
	*/
}
/*
============
Q3_SetRemoveTarget
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *target
============
*/
static void Q3_SetRemoveTarget (int entID, const char *target)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetRemoveTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetRemoveTarget: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if( !Q_stricmp("NULL", ((char *)target)) )
	{
		self->target3 = NULL;
	}
	else
	{
		self->target3 = G_NewString( target );
	}
}


/*
============
Q3_SetPainTarget
  Description	:
  Return type	: void
  Argument		: int entID
  Argument		: const char *targetname
============
*/
static void Q3_SetPainTarget (int entID, const char *targetname)
{// NicJK campaign: SP's Q3_SetPainTarget (MP fires paintarget in NPC_Pain and breakables)
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetPainTarget: invalid entID %d\n", entID);
		return;
	}

	if(Q_stricmp("NULL", ((char *)targetname)) == 0)
	{
		self->paintarget = NULL;
	}
	else
	{
		self->paintarget = G_NewString((char *)targetname);
	}
}

/*
============
Q3_SetFullName
  Description	:
  Return type	: static void
  Argument		: int entID
  Argument		: const char *fullName
============
*/
static void Q3_SetFullName (int entID, const char *fullName)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetFullName: invalid entID %d\n", entID);
		return;
	}

	if(!Q_stricmp("NULL", ((char *)fullName)))
	{
		self->fullName = NULL;
	}
	else
	{
		self->fullName = G_NewString( fullName );
	}
}

static void Q3_SetMusicState( const char *dms )
{// NicJK campaign: SP sets level.dmState for its dynamic music, which only SP's client plays (MP's cgame has no
 // dynamic music state - the engine's "s_dynamic" is a local console command)
	G_DebugPrint( WL_WARNING, "Q3_SetMusicState: %s: campaign cgame step pending\n", dms );
}

static void Q3_SetForcePowerLevel ( int entID, int forcePower, int forceLevel )
{
	gentity_t	*self  = &g_entities[entID];

	if ( forcePower < FP_FIRST || forceLevel >= NUM_FORCE_POWERS )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetForcePowerLevel: Force Power index %d out of range (%d-%d)\n", forcePower, FP_FIRST, (NUM_FORCE_POWERS-1) );
		return;
	}

	if ( forceLevel < 0 || forceLevel >= NUM_FORCE_POWER_LEVELS )
	{
		if ( forcePower != FP_SABER_OFFENSE || forceLevel >= SS_NUM_SABER_STYLES )
		{
			G_DebugPrint( WL_ERROR, "Q3_SetForcePowerLevel: Force power setting %d out of range (0-3)\n", forceLevel );
			return;
		}
	}

	if ( !self )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetForcePowerLevel: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetForcePowerLevel: ent %s is not a player or NPC\n", self->targetname );
		return;
	}

	self->client->ps.fd.forcePowerLevel[forcePower] = forceLevel;
	if ( forceLevel )
	{
		self->client->ps.fd.forcePowersKnown |= ( 1 << forcePower );
	}
	else
	{
		self->client->ps.fd.forcePowersKnown &= ~( 1 << forcePower );
	}
}
/*
============
Q3_SetParm
  Description	:
  Return type	: void
  Argument		: int entID
  Argument		: int parmNum
  Argument		: const char *parmValue
============
*/
void Q3_SetParm (int entID, int parmNum, const char *parmValue)
{
	gentity_t	*ent = &g_entities[entID];
	float		val;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetParm: invalid entID %d\n", entID);
		return;
	}

	if ( parmNum < 0 || parmNum >= MAX_PARMS )
	{
		G_DebugPrint( WL_WARNING, "SET_PARM: parmNum %d out of range!\n", parmNum );
		return;
	}

	if( !ent->parms )
	{
		ent->parms = (parms_t *)G_Alloc( sizeof(parms_t) );
		memset( ent->parms, 0, sizeof(parms_t) );
	}

	if ( (val = Q3_GameSideCheckStringCounterIncrement( parmValue )) )
	{
		val += atof( ent->parms->parm[parmNum] );
		Com_sprintf( ent->parms->parm[parmNum], sizeof(ent->parms->parm[parmNum]), "%f", val );
	}
	else
	{//Just copy the string
		//copy only 16 characters
		strncpy( ent->parms->parm[parmNum], parmValue, sizeof(ent->parms->parm[parmNum]) );
		//set the last character to null in case we had to truncate their passed string
		if ( ent->parms->parm[parmNum][sizeof(ent->parms->parm[parmNum]) - 1] != 0 )
		{//Tried to set a string that is too long
			ent->parms->parm[parmNum][sizeof(ent->parms->parm[parmNum]) - 1] = 0;
			G_DebugPrint( WL_WARNING, "SET_PARM: parm%d string too long, truncated to '%s'!\n", parmNum, ent->parms->parm[parmNum] );
		}
	}
}



/*
=============
Q3_SetCaptureGoal

Sets the capture spot goal of an entity
=============
*/
static void Q3_SetCaptureGoal( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[entID];
	gentity_t	*goal = G_Find( NULL, FOFS(targetname), (char *) name);

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetCaptureGoal: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetCaptureGoal: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	//FIXME: Exception handle here
	if (goal == NULL)
	{
		G_DebugPrint( WL_ERROR, "Q3_SetCaptureGoal: can't find CaptureGoal target: '%s'\n", name );
		return;
	}

	if(ent->NPC)
	{
		ent->NPC->captureGoal = goal;
		ent->NPC->goalEntity = goal;
		ent->NPC->goalTime = level.time + 100000;
	}
}

/*
=============
Q3_SetEvent

?
=============
*/
static void Q3_SetEvent( int entID, const char *event_name )
{// NicJK campaign: SP's eventTable has no events (every case is commented out) - SP does nothing either
	G_DebugPrint( WL_VERBOSE, "Q3_SetEvent: %s - no script events (as in SP)\n", event_name );
}

/*
============
Q3_SetIgnorePain

?
============
*/
static void Q3_SetIgnorePain( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetIgnorePain: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetIgnorePain: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	ent->NPC->ignorePain = data;
}

/*
============
Q3_SetIgnoreEnemies

?
============
*/
static void Q3_SetIgnoreEnemies( int entID, qboolean data)
{// NicJK campaign: SP's Q3_SetIgnoreEnemies
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetIgnoreEnemies: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetIgnoreEnemies: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( data )
	{
		ent->r.svFlags |= SVF_IGNORE_ENEMIES;
	}
	else
	{
		ent->r.svFlags &= ~SVF_IGNORE_ENEMIES;
	}
}

/*
============
Q3_SetIgnoreAlerts

?
============
*/
static void Q3_SetIgnoreAlerts( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetIgnoreAlerts: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetIgnoreAlerts: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(data)
	{
		ent->NPC->scriptFlags |= SCF_IGNORE_ALERTS;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_IGNORE_ALERTS;
	}
}


/*
============
Q3_SetNoTarget

?
============
*/
static void Q3_SetNoTarget( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoTarget: invalid entID %d\n", entID);
		return;
	}

	if(data)
		ent->flags |= FL_NOTARGET;
	else
		ent->flags &= ~FL_NOTARGET;
}

/*
============
Q3_SetDontShoot

?
============
*/
static void Q3_SetDontShoot( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDontShoot: invalid entID %d\n", entID);
		return;
	}

	if(add)
	{
		ent->flags |= FL_DONT_SHOOT;
	}
	else
	{
		ent->flags &= ~FL_DONT_SHOOT;
	}
}

/*
============
Q3_SetDontFire

?
============
*/
static void Q3_SetDontFire( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDontFire: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetDontFire: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_DONT_FIRE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_DONT_FIRE;
	}
}

/*
============
Q3_SetFireWeapon

?
============
*/
static void Q3_SetFireWeapon(int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_FireWeapon: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetFireWeapon: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_FIRE_WEAPON;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_FIRE_WEAPON;
	}
}


/*
============
Q3_SetInactive

?
============
*/
static void Q3_SetInactive(int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetInactive: invalid entID %d\n", entID);
		return;
	}

	if(add)
	{
		ent->flags |= FL_INACTIVE;
	}
	else
	{
		ent->flags &= ~FL_INACTIVE;
	}
}

/*
============
Q3_SetFuncUsableVisible

?
============
*/
static void Q3_SetFuncUsableVisible(int entID, qboolean visible )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetFuncUsableVisible: invalid entID %d\n", entID);
		return;
	}

	// Yeah, I know that this doesn't even do half of what the func_usable use code does, but if I've got two things on top of each other...and only
	//	one is visible at a time....and neither can ever be used......and finally, the shader on it has the shader_anim stuff going on....It doesn't seem
	//	like I can easily use the other version without nasty side effects.
	if( visible )
	{
		ent->r.svFlags &= ~SVF_NOCLIENT;
		ent->s.eFlags &= ~EF_NODRAW;
	}
	else
	{
		ent->r.svFlags |= SVF_NOCLIENT;
		ent->s.eFlags |= EF_NODRAW;
	}
}

/*
============
Q3_SetLockedEnemy

?
============
*/
static void Q3_SetLockedEnemy ( int entID, qboolean locked)
{// NicJK campaign: SP's Q3_SetLockedEnemy (honoured in NPC_FindEnemy / NPC_PickEnemy / G_ClearEnemy)
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLockedEnemy: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetLockedEnemy: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( locked )
	{
		ent->r.svFlags |= SVF_LOCKEDENEMY;
	}
	else
	{
		ent->r.svFlags &= ~SVF_LOCKEDENEMY;
	}
}

/*
============
Q3_SetScriptFlag

NicJK campaign: SP's many one-flag sets on an NPC's scriptFlags, in one place
============
*/
static void Q3_SetScriptFlag( int entID, int flag, qboolean add, const char *setName )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "%s: invalid entID %d\n", setName, entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "%s: '%s' is not an NPC!\n", setName, ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= flag;
	}
	else
	{
		ent->NPC->scriptFlags &= ~flag;
	}
}

char cinematicSkipScript[1024];

/*
============
Q3_SetCinematicSkipScript

============
*/
static void Q3_SetCinematicSkipScript( char *scriptname )
{	// NicJK campaign: the script that runs when the cinematic is skipped (g_camera.c)
	G_CampaignSetCinematicSkipScript( scriptname );
}

/*
============
Q3_SetNoMindTrick

?
============
*/
static void Q3_SetNoMindTrick( int entID, qboolean add)
{// NicJK campaign: SP's Q3_SetNoMindTrick
	gentity_t	*ent  = &g_entities[entID];

	Q3_SetScriptFlag( entID, SCF_NO_MIND_TRICK, add, "Q3_SetNoMindTrick" );
	if ( add && ent && ent->NPC )
	{//ends a mind trick already on it
		ent->NPC->confusionTime = 0;
	}
}

/*
============
Q3_SetCrouched

?
============
*/
static void Q3_SetCrouched( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetCrouched: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetCrouched: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_CROUCHED;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_CROUCHED;
	}
}

/*
============
Q3_SetWalking

?
============
*/
static void Q3_SetWalking( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetWalking: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetWalking: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_WALKING;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_WALKING;
	}
	return;
}

/*
============
Q3_SetRunning

?
============
*/
static void Q3_SetRunning( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetRunning: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetRunning: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_RUNNING;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_RUNNING;
	}
}

/*
============
Q3_SetForcedMarch

?
============
*/
static void Q3_SetForcedMarch( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetForcedMarch: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetForcedMarch: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_FORCED_MARCH;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_FORCED_MARCH;
	}
}
/*
============
Q3_SetChaseEnemies

indicates whether the npc should chase after an enemy
============
*/
static void Q3_SetChaseEnemies( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetChaseEnemies: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetChaseEnemies: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_CHASE_ENEMIES;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_CHASE_ENEMIES;
	}
}

/*
============
Q3_SetLookForEnemies

if set npc will be on the look out for potential enemies
if not set, npc will ignore enemies
============
*/
static void Q3_SetLookForEnemies( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLookForEnemies: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetLookForEnemies: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_LOOK_FOR_ENEMIES;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_LOOK_FOR_ENEMIES;
	}
}

/*
============
Q3_SetFaceMoveDir

============
*/
static void Q3_SetFaceMoveDir( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetFaceMoveDir: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetFaceMoveDir: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_FACE_MOVE_DIR;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_FACE_MOVE_DIR;
	}
}

/*
============
Q3_SetAltFire

?
============
*/
static void Q3_SetAltFire( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAltFire: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetAltFire: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_ALT_FIRE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_ALT_FIRE;
	}

	ChangeWeapon( ent, 	ent->client->ps.weapon );
}

/*
============
Q3_SetDontFlee

?
============
*/
static void Q3_SetDontFlee( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDontFlee: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetDontFlee: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_DONT_FLEE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_DONT_FLEE;
	}
}

/*
============
Q3_SetNoResponse

?
============
*/
static void Q3_SetNoResponse( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoResponse: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNoResponse: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_NO_RESPONSE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_RESPONSE;
	}
}

/*
============
Q3_SetCombatTalk

?
============
*/
static void Q3_SetCombatTalk( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetCombatTalk: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetCombatTalk: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_COMBAT_TALK;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_COMBAT_TALK;
	}
}

/*
============
Q3_SetAlertTalk

?
============
*/
static void Q3_SetAlertTalk( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAlertTalk: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetAlertTalk: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_ALERT_TALK;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_ALERT_TALK;
	}
}

/*
============
Q3_SetUseCpNearest

?
============
*/
static void Q3_SetUseCpNearest( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetUseCpNearest: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetUseCpNearest: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_USE_CP_NEAREST;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_USE_CP_NEAREST;
	}
}

/*
============
Q3_SetNoForce

?
============
*/
static void Q3_SetNoForce( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoForce: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNoForce: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_FORCE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_FORCE;
	}
}

/*
============
Q3_SetNoAcrobatics

?
============
*/
static void Q3_SetNoAcrobatics( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoAcrobatics: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNoAcrobatics: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_ACROBATICS;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_ACROBATICS;
	}
}

/*
============
Q3_SetUseSubtitles

?
============
*/
static void Q3_SetUseSubtitles( int entID, qboolean add)
{// NicJK campaign: SP's Q3_SetUseSubtitles
	Q3_SetScriptFlag( entID, SCF_USE_SUBTITLES, add, "Q3_SetUseSubtitles" );
}

/*
============
Q3_SetNoFallToDeath

?
============
*/
static void Q3_SetNoFallToDeath( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoFallToDeath: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNoFallToDeath: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_FALLTODEATH;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_FALLTODEATH;
	}
}

/*
============
Q3_SetDismemberable

?
============
*/
static void Q3_SetDismemberable( int entID, qboolean dismemberable)
{// NicJK campaign: SP's Q3_SetDismemberable (honoured in G_CheckForDismemberment)
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDismemberable: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetDismemberable: '%s' is not an client!\n", ent->targetname );
		return;
	}

	ent->client->noDismember = !dismemberable;
}


/*
============
Q3_SetMoreLight

?
============
*/
static void Q3_SetMoreLight( int entID, qboolean add )
{
	gentity_t *ent = &g_entities[entID];
	Q3_SetScriptFlag( entID, SCF_MORELIGHT, add, "Q3_SetMoreLight" );
	// Campaign NPCs use the existing one-bit entityState field. Keep it
	// in snapshots so clients joining mid-scene also receive the setting.
	if ( level.gametype == GT_SINGLE_PLAYER && ent->NPC )
		ent->s.userInt1 = (ent->NPC->scriptFlags & SCF_MORELIGHT) != 0;
}

/*
============
Q3_SetUndying

?
============
*/
static void Q3_SetUndying( int entID, qboolean undying)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetUndying: invalid entID %d\n", entID);
		return;
	}

	if(undying)
	{
		ent->flags |= FL_UNDYING;
	}
	else
	{
		ent->flags &= ~FL_UNDYING;
	}
}

/*
============
Q3_SetInvincible

?
============
*/
static void Q3_SetInvincible( int entID, qboolean invincible)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetInvincible: invalid entID %d\n", entID);
		return;
	}

	if ( !Q_stricmp( "func_breakable", ent->classname ) )
	{
		if ( invincible )
		{
			ent->spawnflags |= 1;
		}
		else
		{
			ent->spawnflags &= ~1;
		}
		return;
	}

	if ( invincible )
	{
		ent->flags |= FL_GODMODE;
	}
	else
	{
		ent->flags &= ~FL_GODMODE;
	}
}
/*
============
Q3_SetForceInvincible
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: qboolean forceInv
============
*/
static void Q3_SetForceInvincible( int entID, qboolean forceInv )
{// NicJK campaign: SP's Q3_SetForceInvincible - god mode plus PW_INVINCIBLE (MP: client->invincibleTime)
	gentity_t	*self  = &g_entities[entID];

	if ( !self || !self->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetForceInvincible: entID %d not a client\n", entID);
		return;
	}

	Q3_SetInvincible( entID, forceInv );
	self->client->invincibleTime = forceInv ? Q3_INFINITE : 0;
}

/*
============
Q3_SetNoAvoid

?
============
*/
static void Q3_SetNoAvoid( int entID, qboolean noAvoid)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoAvoid: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetNoAvoid: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(noAvoid)
	{
		ent->NPC->aiFlags |= NPCAI_NO_COLL_AVOID;
	}
	else
	{
		ent->NPC->aiFlags &= ~NPCAI_NO_COLL_AVOID;
	}
}

/*
============
SolidifyOwner
  Description	:
  Return type	: void
  Argument		: sharedEntity_t *self
============
*/
void SolidifyOwner( gentity_t *self )
{
	int oldContents;
	gentity_t *owner = &g_entities[self->r.ownerNum];

	self->nextthink = level.time + FRAMETIME;
	self->think = G_FreeEntity;

	if ( !owner || !owner->inuse )
	{
		return;
	}

	oldContents = owner->r.contents;
	owner->r.contents = CONTENTS_BODY;
	if ( SpotWouldTelefrag2( owner, owner->r.currentOrigin ) )
	{
		owner->r.contents = oldContents;
		self->think = SolidifyOwner;
	}
	else
	{
		if ( level.gametype == GT_SINGLE_PLAYER && owner->NPC )
			owner->clipmask |= CONTENTS_BODY;
		trap->ICARUS_TaskIDComplete( (sharedEntity_t *)owner, TID_RESIZE );
	}
}


/*
============
Q3_SetSolid

?
============
*/
static qboolean Q3_SetSolid( int entID, qboolean solid)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent || !ent->inuse )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetSolid: invalid entID %d\n", entID);
		return qtrue;
	}

	if ( solid )
	{//FIXME: Presumption
		int oldContents = ent->r.contents;
		ent->r.contents = CONTENTS_BODY;
		if ( SpotWouldTelefrag2( ent, ent->r.currentOrigin ) )
		{
			gentity_t *solidifier = G_Spawn(qtrue);

			solidifier->r.ownerNum = ent->s.number;

			solidifier->think = SolidifyOwner;
			solidifier->nextthink = level.time + FRAMETIME;

			ent->r.contents = oldContents;
			return qfalse;
		}
		ent->clipmask |= CONTENTS_BODY;
	}
	else
	{//FIXME: Presumption
		if ( ent->s.eFlags & EF_NODRAW )
		{//We're invisible too, so set contents to none
			ent->r.contents = 0;
		}
		else
		{
			ent->r.contents = CONTENTS_CORPSE;
		}
		if ( level.gametype == GT_SINGLE_PLAYER && ent->NPC )
			ent->clipmask &= ~CONTENTS_BODY;
	}
	return qtrue;
}

/*
============
Q3_SetForwardMove

?
============
*/
static void Q3_SetForwardMove( int entID, int fmoveVal)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetForwardMove: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetForwardMove: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	ent->client->forced_forwardmove = fmoveVal;	// NicJK campaign: SP's (applied in G_ICARUS_ScriptUcmd)
}

/*
============
Q3_SetRightMove

?
============
*/
static void Q3_SetRightMove( int entID, int rmoveVal)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetRightMove: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetRightMove: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	ent->client->forced_rightmove = rmoveVal;	// NicJK campaign: SP's (applied in G_ICARUS_ScriptUcmd)
}

/*
============
Q3_SetLockAngle

?
============
*/
static void Q3_SetLockAngle( int entID, const char *lockAngle)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLockAngle: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetLockAngle: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	G_DebugPrint( WL_WARNING, "Q3_SetLockAngle is not currently available. Ask if you really need it.\n");
	/*
	if(Q_stricmp("off", lockAngle) == 0)
	{//free it
		ent->client->renderInfo.renderFlags &= ~RF_LOCKEDANGLE;
	}
	else
	{
		ent->client->renderInfo.renderFlags |= RF_LOCKEDANGLE;


		if(Q_stricmp("auto", lockAngle) == 0)
		{//use current yaw
			ent->client->renderInfo.lockYaw = ent->client->ps.viewangles[YAW];
		}
		else
		{//specified yaw
			ent->client->renderInfo.lockYaw = atof((char *)lockAngle);
		}
	}
	*/
}


/*
============
Q3_CameraGroup

?
============
*/
static void Q3_CameraGroup( int entID, char *camG)
{	// NicJK campaign: SP's - the script camera can follow every entity of a group
	gentity_t *ent = &g_entities[entID];

	if ( !ent->inuse )
	{
		G_DebugPrint( WL_WARNING, "Q3_CameraGroup: invalid entID %d\n", entID );
		return;
	}
	ent->cameraGroup = G_NewString( camG );
}

/*
============
Q3_CameraGroupZOfs

?
============
*/
static void Q3_CameraGroupZOfs( float camGZOfs )
{
	G_CampaignCameraGroupZOfs( camGZOfs );
}
/*
============
Q3_CameraGroup

?
============
*/
static void Q3_CameraGroupTag( char *camGTag )
{
	G_CampaignCameraGroupTag( camGTag );
}

// SP stores one cinematicModel per actor, separate from both weapons.
// Live actors have no corpse weapon. Encode the hand and configstring in
// bolt2 so a late join, a PVS change or a skipped scene gets current state.
static void Q3_SetHandModel( int entID, const char *path, qboolean left )
{
	gentity_t *ent = &g_entities[entID];
	if ( level.gametype != GT_SINGLE_PLAYER || !ent->client || (ent->s.eFlags & EF_DEAD) )
		return;

	ent->s.bolt2 = 0;
	if ( path && path[0] && Q_stricmp( path, "NULL" ) )
	{
		int model = G_ModelIndex( path );
		if ( model > 0 && model < MAX_MODELS )
			ent->s.bolt2 = CAMPAIGN_HAND_MODEL | (left ? CAMPAIGN_HAND_LEFT : 0) | model;
	}
}

/*
============
Q3_LookTarget

?
============
*/
static void Q3_LookTarget( int entID, char *targetName)
{
	gentity_t	*ent  = &g_entities[entID];
	gentity_t	*targ = NULL;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_LookTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_LookTarget: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	if(Q_stricmp("none", targetName) == 0 || Q_stricmp("NULL", targetName) == 0)
	{//clearing look target
		NPC_ClearLookTarget( ent );
		return;
	}

	targ = G_Find(NULL, FOFS(targetname), targetName);
	if(!targ)
	{
		targ  = G_Find(NULL, FOFS(script_targetname), targetName);
		if (!targ)
		{
			targ  = G_Find(NULL, FOFS(NPC_targetname), targetName);
			if (!targ)
			{
				G_DebugPrint( WL_ERROR, "Q3_LookTarget: Can't find ent %s\n", targetName );
				return;
			}
		}
	}

	NPC_SetLookTarget( ent, targ->s.number, 0 );
}

/*
============
Q3_Face

?
============
*/
static void Q3_Face( int entID, int expression, float holdtime )
{
	campaignEyes_t eyes = CAMP_EYES_KEEP;
	int face = CAMP_FACE_KEEP;

	if ( level.gametype != GT_SINGLE_PLAYER || entID < 0 || entID >= ENTITYNUM_WORLD ||
		!g_entities[entID].inuse || !g_entities[entID].client )
		return;

	switch ( expression )
	{
	case SET_FACEEYESCLOSED: eyes = CAMP_EYES_CLOSE; break;
	case SET_FACEEYESOPENED: eyes = CAMP_EYES_OPEN; break;
	case SET_FACEBLINK:      eyes = CAMP_EYES_TIMED; break;
	case SET_FACEAUX:        face = FACE_ALERT; break;
	case SET_FACEBLINKFROWN: eyes = CAMP_EYES_TIMED; face = FACE_FROWN; break;
	case SET_FACEFROWN:      face = FACE_FROWN; break;
	case SET_FACESMILE:      eyes = CAMP_EYES_TIMED; face = FACE_SMILE; break;
	case SET_FACEGLAD:       eyes = CAMP_EYES_CLOSE; face = FACE_TALK1; break;
	case SET_FACEHAPPY:      eyes = CAMP_EYES_TIMED; face = FACE_TALK1; break;
	case SET_FACESHOCKED:    eyes = CAMP_EYES_OPEN; face = FACE_TALK3; break;
	case SET_FACENORMAL:     eyes = CAMP_EYES_OPEN; face = CAMP_FACE_NORMAL; break;
	default: return;
	}

	const int ms = holdtime > 0 ? (int)(Com_Clamp( 0, 86400, holdtime ) * 1000.0f) : 0;
	trap->SendServerCommand( -1, va( "njkface %d %d %d %d", entID, (int)eyes, face, level.time + ms ) );
}

/*
============
Q3_SetLocation
  Description	:
  Return type	: qboolean
  Argument		:  int entID
  Argument		: const char *location
============
*/
/*
============
G_GetLocationForEnt

NicJK campaign: SP's - the "message" of the trigger_location the entity is in
============
*/
static char *G_GetLocationForEnt( gentity_t *ent )
{
	vec3_t		mins, maxs;
	gentity_t	*found = NULL;

	VectorAdd( ent->r.currentOrigin, ent->r.mins, mins );
	VectorAdd( ent->r.currentOrigin, ent->r.maxs, maxs );

	while ( (found = G_Find( found, FOFS(classname), "trigger_location" )) != NULL )
	{
		if ( trap->EntityContact( mins, maxs, (sharedEntity_t *)found, qfalse ) )
		{
			return found->message;
		}
	}

	return NULL;
}

/*QUAKED trigger_location (.1 .5 .1) ?
NicJK campaign: SP's trigger_location.
When an ent is asked for it's location, it will return this ent's "message" field if it is in it.
  "message" - location name

  NOTE: always rectangular
*/
void SP_trigger_location( gentity_t *ent )
{
	if ( !ent->message || !ent->message[0] )
	{
		trap->Print( "WARNING: trigger_location with no message!\n" );
		G_FreeEntity( ent );
		return;
	}

	trap->SetBrushModel( (sharedEntity_t *)ent, ent->model );
	ent->r.contents = 0;
	ent->r.svFlags = SVF_NOCLIENT;

	trap->LinkEntity( (sharedEntity_t *)ent );
}

static qboolean Q3_SetLocation( int entID, const char *location )
{// NicJK campaign: SP's Q3_SetLocation - the task completes when the entity is in that location
	gentity_t	*ent = &g_entities[entID];
	char		*currentLoc;

	if ( !ent )
	{
		return qtrue;
	}

	if ( !G_Find( NULL, FOFS(classname), "trigger_location" ) )
	{// no named areas on this map (or trigger_location is not spawned yet): don't hold the script forever
		G_DebugPrint( WL_WARNING, "Q3_SetLocation: no trigger_location on this map (%s)\n", location );
		return qtrue;
	}

	currentLoc = G_GetLocationForEnt( ent );
	if ( currentLoc && currentLoc[0] && Q_stricmp( location, currentLoc ) == 0 )
	{
		return qtrue;
	}

	ent->message = G_NewString( location );
	return qfalse;
}

/*
============
Q3_SetPlayerLocked
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean locked
============
*/
qboolean	player_locked = qfalse;
static void Q3_SetPlayerLocked( int entID, qboolean locked )
{// NicJK campaign: SP's Q3_SetPlayerLocked - every player (SP: player 0) is held still (G_ICARUS_ScriptUcmd)
	int	i;

	player_locked = locked;
	for ( i = 0; i < MAX_CLIENTS; i++ )
	{
		gentity_t *pl = &g_entities[i];

		if ( pl->inuse && pl->client )
		{//stop him too
			VectorClear( pl->client->ps.velocity );
		}
	}
}

/*
============
Q3_SetLockPlayerWeapons
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean locked
============
*/
static void Q3_SetLockPlayerWeapons( int entID, qboolean locked )
{// NicJK campaign: SP's Q3_SetLockPlayerWeapons (SP: player 0's FL_LOCK_PLAYER_WEAPONS) - every player, applied in
 // G_ICARUS_ScriptUcmd
	player_weapons_locked = locked;
}


/*
============
Q3_SetNoImpactDamage
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean locked
============
*/
static void Q3_SetNoImpactDamage( int entID, qboolean noImp )
{// NicJK campaign: SP's Q3_SetNoImpactDamage (honoured in G_Damage: no MOD_FALLING damage)
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoImpactDamage: invalid entID %d\n", entID);
		return;
	}

	ent->flags &= ~FL_NO_IMPACT_DMG;

	if( noImp )
	{
		ent->flags |= FL_NO_IMPACT_DMG;
	}
}

/*
============
Q3_SetBehaviorSet

?
============
*/
static qboolean Q3_SetBehaviorSet( int entID, int toSet, const char *scriptname)
{
	gentity_t	*ent  = &g_entities[entID];
	bSet_t		bSet = BSET_INVALID;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetBehaviorSet: invalid entID %d\n", entID);
		return qfalse;
	}

	switch(toSet)
	{
	case SET_SPAWNSCRIPT:
		bSet = BSET_SPAWN;
		break;
	case SET_USESCRIPT:
		bSet = BSET_USE;
		break;
	case SET_AWAKESCRIPT:
		bSet = BSET_AWAKE;
		break;
	case SET_ANGERSCRIPT:
		bSet = BSET_ANGER;
		break;
	case SET_ATTACKSCRIPT:
		bSet = BSET_ATTACK;
		break;
	case SET_VICTORYSCRIPT:
		bSet = BSET_VICTORY;
		break;
	case SET_LOSTENEMYSCRIPT:
		bSet = BSET_LOSTENEMY;
		break;
	case SET_PAINSCRIPT:
		bSet = BSET_PAIN;
		break;
	case SET_FLEESCRIPT:
		bSet = BSET_FLEE;
		break;
	case SET_DEATHSCRIPT:
		bSet = BSET_DEATH;
		break;
	case SET_DELAYEDSCRIPT:
		bSet = BSET_DELAYED;
		break;
	case SET_BLOCKEDSCRIPT:
		bSet = BSET_BLOCKED;
		break;
	case SET_FFIRESCRIPT:
		bSet = BSET_FFIRE;
		break;
	case SET_FFDEATHSCRIPT:
		bSet = BSET_FFDEATH;
		break;
	case SET_MINDTRICKSCRIPT:
		bSet = BSET_MINDTRICK;
		break;
	}

	if(bSet < BSET_SPAWN || bSet >= NUM_BSETS)
	{
		return qfalse;
	}

	if(!Q_stricmp("NULL", scriptname))
	{
		if ( ent->behaviorSet[bSet] != NULL )
		{
//			trap->TagFree( ent->behaviorSet[bSet] );
		}

		ent->behaviorSet[bSet] = NULL;
		//memset( &ent->behaviorSet[bSet], 0, sizeof(ent->behaviorSet[bSet]) );
	}
	else
	{
		if ( scriptname )
		{
			if ( ent->behaviorSet[bSet] != NULL )
			{
//				trap->TagFree( ent->behaviorSet[bSet] );
			}

			ent->behaviorSet[bSet] = G_NewString( (char *) scriptname );	//FIXME: This really isn't good...
		}

		//ent->behaviorSet[bSet] = scriptname;
		//strncpy( (char *) &ent->behaviorSet[bSet], scriptname, MAX_BSET_LENGTH );
	}
	return qtrue;
}

/*
============
Q3_SetDelayScriptTime

?
============
*/
static void Q3_SetDelayScriptTime(int entID, int delayTime)
{// NicJK campaign: SP's Q3_SetDelayScriptTime (NPC_ExecuteBState runs the delayed script)
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDelayScriptTime: invalid entID %d\n", entID);
		return;
	}

	ent->delayScriptTime = level.time + delayTime;
}




/*
============
Q3_SetPlayerUsable
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean usable
============
*/
static void Q3_SetPlayerUsable( int entID, qboolean usable )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetPlayerUsable: invalid entID %d\n", entID);
		return;
	}

	if(usable)
	{
		ent->r.svFlags |= SVF_PLAYER_USABLE;
	}
	else
	{
		ent->r.svFlags &= ~SVF_PLAYER_USABLE;
	}
}

/*
============
Q3_SetDisableShaderAnims
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int disabled
============
*/
static void Q3_SetDisableShaderAnims( int entID, int disabled )
{
	// SP's EF_DISABLE_SHADER_ANIM. Keep this independent of EF_SHADER_ANIM
	// (explicit frame selection). userInt2 already has one snapshot bit.
	if ( level.gametype == GT_SINGLE_PLAYER )
		g_entities[entID].s.userInt2 = disabled ? 1 : 0;
}

/*
============
Q3_SetShaderAnim
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int disabled
============
*/
static void Q3_SetShaderAnim( int entID, int disabled )
{// NicJK campaign: SP's Q3_SetShaderAnim - the shader animates by s.frame
	gentity_t *ent = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetShaderAnim: invalid entID %d\n", entID);
		return;
	}

	if ( disabled )
	{
		ent->s.eFlags |= EF_SHADER_ANIM;
	}
	else
	{
		ent->s.eFlags &= ~EF_SHADER_ANIM;
	}
}

/*
============
Q3_SetStartFrame
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int startFrame
============
*/
static void Q3_SetStartFrame( int entID, int startFrame )
{// NicJK campaign: SP's Q3_SetStartFrame (G_ICARUS_EntityFrame runs the animation)
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetStartFrame: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLoopAnim: command not valid on players/NPCs!\n" );
		return;
	}

	ent->scriptFrames |= 1;	// G_ICARUS_EntityFrame animates it

	if ( startFrame >= 0 )
	{
		ent->s.frame = startFrame;
		ent->startFrame = startFrame;
	}
}


/*
============
Q3_SetEndFrame
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int endFrame
============
*/
static void Q3_SetEndFrame( int entID, int endFrame )
{// NicJK campaign: SP's Q3_SetEndFrame
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetEndFrame: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetEndFrame: command not valid on players/NPCs!\n" );
		return;
	}

	ent->scriptFrames |= 1;	// G_ICARUS_EntityFrame animates it

	if ( endFrame >= 0 )
	{
		ent->endFrame = endFrame;
	}
}

/*
============
Q3_SetAnimFrame
  Description	:
  Return type	: static void
  Argument		:  int entID
  Argument		: int startFrame
============
*/
static void Q3_SetAnimFrame( int entID, int animFrame )
{// NicJK campaign: SP's Q3_SetAnimFrame
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAnimFrame: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAnimFrame: command not valid on players/NPCs!\n" );
		return;
	}

	ent->scriptFrames |= 1;	// G_ICARUS_EntityFrame animates it

	if ( animFrame >= ent->endFrame )
	{
		ent->s.frame = ent->endFrame;
	}
	else if ( animFrame >= ent->startFrame )
	{
		ent->s.frame = animFrame;
	}
	else
	{
		// FIXME/NOTE: Set s.frame anyway??
		G_DebugPrint( WL_WARNING, "Q3_SetAnimFrame: value must be valid number between StartFrame and EndFrame.\n" );
		return;
	}
}

/*
============
Q3_SetLoopAnim
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean loopAnim
============
*/
static void Q3_SetLoopAnim( int entID, qboolean loopAnim )
{// NicJK campaign: SP's Q3_SetLoopAnim
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLoopAnim: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetLoopAnim: command not valid on players/NPCs!\n" );
		return;
	}

	ent->scriptFrames |= 1;	// G_ICARUS_EntityFrame animates it

	ent->loopAnim = loopAnim;
}


/*
============
Q3_SetShields
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean shields
============
*/
static void Q3_SetShields( int entID, qboolean shields )
{// NicJK campaign: SP's Q3_SetShields
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetShields: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetShields: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( shields )
	{
		ent->NPC->aiFlags |= NPCAI_SHIELDS;
	}
	else
	{
		ent->NPC->aiFlags &= ~NPCAI_SHIELDS;
	}
}

/*
============
Q3_SetSaberActive
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean shields
============
*/
static qboolean Q3_SwitchToSaber( gentity_t *ent, const char *setName );

// SP scripts set absolute blade states. A multiplayer toggle can be
// refused by a weapon cooldown or invert a partially active staff.
static int Q3_AvailableBlades( gentity_t *ent )
{
	int mask = 0;
	for ( int s = 0; s < MAX_SABERS; s++ )
	{
		saberInfo_t *saber = &ent->client->saber[s];
		if ( !saber->model[0] )
			continue;
		for ( int b = 0; b < saber->numBlades; b++ )
			mask |= CAMPAIGN_BLADE_BIT(s,b);
	}
	return mask ? mask : 1;
}

static void Q3_SetCampaignBlades( gentity_t *ent, int mask, qboolean individual )
{
	playerState_t *ps = &ent->client->ps;
	const int all = Q3_AvailableBlades( ent );
	const int previous = ps->saberHolstered;
	mask &= all;
	ps->saberHolstered = !mask ? 2 : (mask == 1 && all != 1 ? 1 : 0);
	if ( ent->NPC )
		ps->holocronBits = (ps->holocronBits & ~CAMPAIGN_BLADE_MASK) |
			(individual ? (CAMPAIGN_SCRIPT_BLADES | mask) : 0);
	for ( int s = 0; s < MAX_SABERS; s++ )
	{
		saberInfo_t *saber = &ent->client->saber[s];
		if ( !saber->model[0] )
			continue;
		for ( int b = 0; b < saber->numBlades; b++ )
			BG_SI_BladeActivate( saber, b, (mask & CAMPAIGN_BLADE_BIT(s,b)) ? qtrue : qfalse );
		if ( previous == 2 && mask && saber->soundOn )
			G_Sound( ent, CHAN_WEAPON, saber->soundOn );
		else if ( previous != 2 && !mask && saber->soundOff )
			G_Sound( ent, CHAN_WEAPON, saber->soundOff );
	}
}

static void Q3_SetSaberActive( int entID, qboolean active )
{
	gentity_t *ent = &g_entities[entID];

	if (!ent || !ent->inuse)
	{
		return;
	}

	if (!ent->client)
	{
		G_DebugPrint( WL_WARNING, "Q3_SetSaberActive: %d is not a client\n", entID);
		return;	// NicJK: was a NULL dereference
	}

	if ( level.gametype == GT_SINGLE_PLAYER )
	{
		// An off command after SET_WEAPON WP_NONE must not reattach
		// the weapon model the script has just removed.
		if ( !active && ent->client->ps.weapon == WP_NONE )
			Q3_SetCampaignBlades( ent, 0, qfalse );
		else if ( Q3_SwitchToSaber( ent, "Q3_SetSaberActive" ) )
			Q3_SetCampaignBlades( ent, active ? Q3_AvailableBlades( ent ) : 0, qfalse );
		return;
	}

	// NicJK (SP Q3_SetSaberActive): turning it on switches to the saber first; the old test was inverted (it turned an
	// active saber off and left an inactive one off)
	if ( active )
	{
		if ( ent->client->ps.weapon != WP_SABER && ( ent->client->ps.stats[STAT_WEAPONS] & ( 1 << WP_SABER ) ) )
		{
			ChangeWeapon( ent, WP_SABER );
			ent->client->ps.weapon = WP_SABER;
			ent->s.weapon = WP_SABER;
		}
		if ( ent->client->ps.weapon == WP_SABER && BG_SabersOff( &ent->client->ps ) )
		{
			Cmd_ToggleSaber_f(ent);
		}
	}
	else if ( ent->client->ps.weapon == WP_SABER && !BG_SabersOff( &ent->client->ps ) )
	{
		Cmd_ToggleSaber_f(ent);
	}
}

/*
============
Q3_SetNoKnockback
  Description	:
  Return type	: void
  Argument		:  int entID
  Argument		: qboolean noKnockback
============
*/
static void Q3_SetNoKnockback( int entID, qboolean noKnockback )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetNoKnockback: invalid entID %d\n", entID);
		return;
	}

	if ( noKnockback )
	{
		ent->flags |= FL_NO_KNOCKBACK;
	}
	else
	{
		ent->flags &= ~FL_NO_KNOCKBACK;
	}
}

/*
============
Q3_SetCleanDamagingEnts
  Description	:
  Return type	: void
============
*/
static void Q3_SetCleanDamagingEnts( void )
{// NicJK campaign: SP's Q3_SetCleanDamagingEnts - removes placed explosives and the players' sentries, kills seekers
	gentity_t	*ent;
	int			i;

	for ( i = 0; i < ENTITYNUM_WORLD; i++ )
	{
		ent = &g_entities[i];

		if ( !ent->inuse )
		{
			continue;
		}

		if ( !ent->client && ent->classname
			&& ( !Q_stricmp( ent->classname, "detpack" ) || !Q_stricmp( ent->classname, "laserTrap" )
				|| !Q_stricmp( ent->classname, "thermal_detonator" ) ) )
		{
			// check for a client, otherwise we could remove someone holding this weapon
			G_FreeEntity( ent );
		}
		else if ( !ent->client && ent->classname && !Q_stricmp( ent->classname, "sentryGun" )
			&& ent->parent && ent->parent->s.number < MAX_CLIENTS )
		{
			// a player-owned personal assault sentry gun (SP: "PAS")
			G_FreeEntity( ent );
		}
		else if ( ent->client && ent->client->NPC_class == CLASS_SEEKER )
		{
			// they blow up when they run out of ammo, so this may as well just do the same.
			G_Damage( ent, ent, ent, NULL, NULL, 999, 0, MOD_UNKNOWN );
		}
	}
}

/*
-------------------------
Q3_SetTextColor
-------------------------
*/
static void Q3_SetTextColor ( int textcolor,const char *color)
{// NicJK campaign: SP's textcolor_caption / center / scroll, read by its cgame's text prints - here they go to every
	// client (g_campaign.c, CS_CAMPAIGN_UI)
	G_CampaignSetTextColor( textcolor, color );
}

/*
=============
Q3_SetCaptionTextColor

Change color text prints in
=============
*/
static void Q3_SetCaptionTextColor ( const char *color)
{
	Q3_SetTextColor(CAMPAIGN_TEXT_CAPTION,color);
}

/*
=============
Q3_SetCenterTextColor

Change color text prints in
=============
*/
static void Q3_SetCenterTextColor ( const char *color)
{
	Q3_SetTextColor(CAMPAIGN_TEXT_CENTER,color);
}

/*
=============
Q3_SetScrollTextColor

Change color text prints in
=============
*/
static void Q3_SetScrollTextColor ( const char *color)
{
	Q3_SetTextColor(CAMPAIGN_TEXT_SCROLL,color);
}

/*
=============
Q3_ScrollText

Prints a message in the center of the screen
=============
*/
static void Q3_ScrollText ( const char *id)
{// NicJK campaign: SP's "st" (a string key scrolled up the screen), to every player (cgame/cg_campaignui.c)
	if ( level.gametype == GT_SINGLE_PLAYER )
	{
		trap->SendServerCommand( -1, va("st \"%s\"", id));
	}
}

/*
=============
Q3_LCARSText

Prints a message in the center of the screen giving it an LCARS frame around it
=============
*/
static void Q3_LCARSText ( const char *id)
{// NicJK campaign: SP's "lt", to every player (SP's own cgame only prints it to the console)
	if ( level.gametype == GT_SINGLE_PLAYER )
	{
		trap->SendServerCommand( -1, va("lt \"%s\"", id));
	}
}

/*
=============================================================================

NicJK campaign: SP's sets that base MP had no function for (OpenJK code/game/Q3_Interface.cpp), and the per-frame
parts of SP's script state

=============================================================================
*/

/*
============
Q3_SetAdjustAreaPortals
============
*/
static void Q3_SetAdjustAreaPortals( int entID, qboolean adjust )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetAdjustAreaPortals: invalid entID %d\n", entID);
		return;
	}

	ent->r.svFlags = (adjust) ? (ent->r.svFlags|SVF_MOVER_ADJ_AREA_PORTALS) : (ent->r.svFlags&~SVF_MOVER_ADJ_AREA_PORTALS);
}

/*
============
Q3_SetDmgByHeavyWeapOnly
============
*/
static void Q3_SetDmgByHeavyWeapOnly( int entID, qboolean dmg )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetDmgByHeavyWeapOnly: invalid entID %d\n", entID);
		return;
	}

	ent->flags = (dmg) ? (ent->flags|FL_DMG_BY_HEAVY_WEAP_ONLY) : (ent->flags&~FL_DMG_BY_HEAVY_WEAP_ONLY);
}

/*
============
Q3_SetShielded
============
*/
static void Q3_SetShielded( int entID, qboolean dmg )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetShielded: invalid entID %d\n", entID);
		return;
	}

	ent->flags = (dmg) ? (ent->flags|FL_SHIELDED) : (ent->flags&~FL_SHIELDED);
}

/*
============
Q3_ScriptTeam

SP's script team names (TEAM_PLAYER ...) are MP's NPCTEAM_ names
============
*/
static int Q3_ScriptTeam( const char *teamName )
{
	int	team = GetIDForString( TeamTable, teamName );

	if ( team < 0 )
	{
		team = GetIDForString( TeamTable, va( "NPC%s", teamName ) );
	}
	return team;
}

/*
============
Q3_SetPlayerTeam
============
*/
static void Q3_SetPlayerTeam( int entID, const char *teamName )
{
	gentity_t	*ent  = &g_entities[entID];
	int			newTeam;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetPlayerTeam: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetPlayerTeam: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	newTeam = Q3_ScriptTeam( teamName );
	if ( newTeam < 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetPlayerTeam: unknown team %s\n", teamName );
		return;
	}
	ent->client->playerTeam = (npcteam_t)newTeam;
	if ( ent->NPC )
	{// MP's cgame reads an NPC's team from s.teamowner
		ent->s.teamowner = newTeam;
	}
}

/*
============
Q3_SetEnemyTeam
============
*/
static void Q3_SetEnemyTeam( int entID, const char *teamName )
{
	gentity_t	*ent  = &g_entities[entID];
	int			newTeam;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetEnemyTeam: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetEnemyTeam: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	newTeam = Q3_ScriptTeam( teamName );
	if ( newTeam < 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetEnemyTeam: unknown team %s\n", teamName );
		return;
	}
	ent->client->enemyTeam = (npcteam_t)newTeam;
}

/*
============
Q3_SetRenderCullRadius

SP sets s.radius; MP's entity state carries the ghoul2 cull radius in s.g2radius, which is 8 bits on the network
============
*/
static void Q3_SetRenderCullRadius( int entID, float float_data )
{
	gentity_t	*self  = &g_entities[entID];
	int			radius = (int)float_data;

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetRenderCullRadius: invalid entID %d\n", entID);
		return;
	}

	if ( radius < 0 )
	{
		radius = 0;
	}
	if ( level.gametype == GT_SINGLE_PLAYER && self->NPC && self->client )
	{
		// Animated roots can move well outside the collision hull.
		// Preserve the script's full radius, including exact multiples of 256.
		playerState_t *ps = &self->client->ps;
		if ( radius > 32767 )
			radius = 32767;
		ps->holocronBits = (ps->holocronBits & ~CAMPAIGN_RADIUS_MASK) | CAMPAIGN_RADIUS_BITS( radius );
		radius &= 255;
	}
	else if ( radius > 255 )
	{
		radius = 255;
	}
	self->s.g2radius = radius;
}

/*
============
Q3_SetBobaJetPack

Turn on/off Boba's jet pack (SP: the jet effects on his jet bolts - MP's game cannot play a bolted effect, so the
sounds only)
============
*/
static void Q3_SetBobaJetPack( int entID, qboolean add )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetBobaJetPack: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetBobaJetPack: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	// make sure we this is Boba Fett
	if ( ent->client && ent->client->NPC_class != CLASS_BOBAFETT )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetBobaJetPack: '%s' is not Boba Fett!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		//take-off sound
		G_SoundOnEnt( ent, CHAN_ITEM, "sound/chars/boba/bf_blast-off.wav" );
		//jet loop sound
		ent->s.loopSound = G_SoundIndex( "sound/chars/boba/bf_jetpack_lp.wav" );
	}
	else
	{
		//stop jet loop sound
		ent->s.loopSound = 0;
		G_SoundOnEnt( ent, CHAN_ITEM, "sound/chars/boba/bf_land.wav" );
	}
}

/*
============
Q3_SetBroadcast

SP's SET_NO_PVS_CULL
============
*/
static void Q3_SetBroadcast( int entID, qboolean broadcast )
{
	gentity_t *ent = &g_entities[entID];

	if ( broadcast )
	{
		ent->r.svFlags |= SVF_BROADCAST;
	}
	else
	{
		ent->r.svFlags &= ~SVF_BROADCAST;
	}
}

/*
============
Q3_SetCloak

SP's Saboteur_Cloak / Saboteur_Decloak (SET_CLOAK)
============
*/
static void Q3_Decloak( gentity_t *self, int uncloakTime )
{
	if ( self && self->client )
	{
		if ( self->client->ps.powerups[PW_CLOAKED] && TIMER_Done( self, "decloakwait" ) )
		{//Uncloak
			self->client->ps.powerups[PW_CLOAKED] = 0;
			G_SoundOnEnt( self, CHAN_ITEM, "sound/chars/shadowtrooper/decloak.wav" );
			TIMER_Set( self, "nocloak", uncloakTime );
		}
	}
}

static void Q3_SetCloak( int entID, qboolean cloak )
{
	gentity_t *self = &g_entities[entID];

	if ( !cloak )
	{
		Q3_Decloak( self, 2000 );
		return;
	}
	if ( self && self->client && self->NPC )
	{
		if ( TIMER_Done( self, "nocloak" ) )
		{//not sitting around waiting to cloak again
			if ( !(self->NPC->aiFlags&NPCAI_SHIELDS) )
			{//not allowed to cloak, actually
				Q3_Decloak( self, 2000 );
			}
			else if ( !self->client->ps.powerups[PW_CLOAKED] )
			{//cloak
				self->client->ps.powerups[PW_CLOAKED] = Q3_INFINITE;
				G_SoundOnEnt( self, CHAN_ITEM, "sound/chars/shadowtrooper/cloak.wav" );
			}
		}
	}
}

/*
============
Q3_SetForcePower

SP's - forces a force power on (the instant ones fire once, grip / lightning / drain / saber throw hold until turned
off; G_ICARUS_ScriptUcmd does it, as SP's WP_CheckForcedPowers)
============
*/
static void Q3_SetForcePower( int entID, int forcePower, qboolean powerOn )
{
	gentity_t *ent = &g_entities[entID];

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetForcePower: invalid entID %d\n", entID);
		return;
	}
	if ( !ent->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetForcePower: ent # %d not a client!\n", entID );
		return;
	}
	if ( powerOn )
	{
		ent->client->forcePowersForced |= (1<<forcePower);
	}
	else
	{
		ent->client->forcePowersForced &= ~(1<<forcePower);
	}
}

/*
============
Q3_SetForcePushFake

SP's ForceThrow( ent, qfalse, qtrue ): the push gesture and sound, pushing nothing
============
*/
static void Q3_SetForcePushFake( int entID )
{
	gentity_t *self = &g_entities[entID];

	if ( !self || !self->client )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetForcePushFake: ent # %d not a client!\n", entID );
		return;
	}

	G_Sound( self, CHAN_BODY, G_SoundIndex( "sound/weapons/force/push.wav" ) );
	if ( self->client->ps.forceHandExtend == HANDEXTEND_NONE )
	{
		self->client->ps.forceHandExtend = HANDEXTEND_FORCEPUSH;
		self->client->ps.forceHandExtendTime = level.time + 1000;
	}
	self->client->ps.powerups[PW_DISINT_4] = level.time + 1100;
	self->client->ps.powerups[PW_PULL] = 0;
}

/*
============
Q3_SwitchToSaber

SP's Q3_SetSaberBladeActive: switch to the saber first
============
*/
static qboolean Q3_SwitchToSaber( gentity_t *ent, const char *setName )
{
	if ( level.gametype == GT_SINGLE_PLAYER && !ent->client->ps.saberEntityNum && !ent->client->saberStoredIndex &&
		(ent->client->ps.weapon == WP_SABER || (ent->client->ps.stats[STAT_WEAPONS] & (1 << WP_SABER))) )
		WP_SaberInitBladeData( ent );
	if ( ent->client->ps.weapon != WP_SABER )
	{
		if ( (ent->client->ps.stats[STAT_WEAPONS]&(1<<WP_SABER)) )
		{//change to it right now
			ChangeWeapon( ent, WP_SABER );
			ent->client->ps.weapon = WP_SABER;
			ent->s.weapon = WP_SABER;
			ent->client->ps.weaponstate = WEAPON_READY;
			G_AddEvent( ent, EV_GENERAL_SOUND, G_SoundIndex( "sound/weapons/change.wav" ));
		}
		else
		{
			G_DebugPrint( WL_ERROR, "%s: '%s' is not using a saber!\n", setName, ent->targetname );
			return qfalse;
		}
	}
	return qtrue;
}

/*
============
Q3_SetSaberBladeActive

SP's - one blade of one saber on or off. MP's network carries only ps.saberHolstered (0 all on, 1 only the first
blade of the first saber, 2 all off), so the blades come out the nearest of those three.
============
*/
static void Q3_SetSaberBladeActive( int entID, int iSaber, int iBlade, qboolean bActive )
{
	gentity_t	*ent  = &g_entities[entID];
	qboolean	wasOff, primaryOn, othersOn;
	int			numBlades = 0, holstered;

	if ( !ent )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetSaberBladeActive: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetSaberBladeActive: '%s' is not an player/NPC!\n", ent->targetname );
		return;
	}

	if ( !Q3_SwitchToSaber( ent, "Q3_SetSaberBladeActive" ) )
	{
		return;
	}

	if ( iSaber < 0 || iSaber >= MAX_SABERS || !ent->client->saber[iSaber].model[0]
		|| iBlade < 0 || iBlade >= ent->client->saber[iSaber].numBlades )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetSaberBladeActive: '%s' has no blade %d on saber %d\n", ent->targetname, iBlade, iSaber+1 );
		return;
	}

	if ( level.gametype == GT_SINGLE_PLAYER && ent->NPC )
	{
		playerState_t *ps = &ent->client->ps;
		const int bit = CAMPAIGN_BLADE_BIT(iSaber,iBlade);
		int mask = ps->saberHolstered == 2 ? 0 : ps->saberHolstered == 1 ? 1 : Q3_AvailableBlades( ent );
		if ( ps->holocronBits & CAMPAIGN_SCRIPT_BLADES )
			mask = ps->holocronBits & (CAMPAIGN_SCRIPT_BLADES - 1);
		Q3_SetCampaignBlades( ent, bActive ? (mask | bit) : (mask & ~bit), qtrue );
		return;
	}

	numBlades = ent->client->saber[0].numBlades + ( ent->client->saber[1].model[0] ? ent->client->saber[1].numBlades : 0 );
	holstered = ent->client->ps.saberHolstered;
	wasOff = ( holstered >= 2 );
	primaryOn = ( holstered < 2 );
	othersOn = ( holstered == 0 && numBlades > 1 );

	if ( iSaber == 0 && iBlade == 0 )
	{
		primaryOn = bActive;
	}
	else if ( bActive )
	{
		othersOn = qtrue;
	}
	else if ( numBlades <= 2 )
	{// the only other blade
		othersOn = qfalse;
	}

	if ( primaryOn )
	{
		holstered = othersOn ? 0 : 1;
	}
	else
	{// MP cannot show other blades without the first one: on if one was just turned on, else off
		holstered = ( othersOn && bActive ) ? 0 : 2;
	}

	BG_SI_BladeActivate( &ent->client->saber[iSaber], iBlade, bActive );
	ent->client->ps.saberHolstered = holstered;

	if ( wasOff && holstered < 2 && ent->client->saber[0].soundOn )
	{
		G_Sound( ent, CHAN_WEAPON, ent->client->saber[0].soundOn );
	}
	else if ( !wasOff && holstered >= 2 && ent->client->saber[0].soundOff )
	{
		G_Sound( ent, CHAN_WEAPON, ent->client->saber[0].soundOff );
	}
}

/*
============
Q3_SetSaber

SP's WP_SetSaber from a script (SET_SABER1 / SET_SABER2). A player's sabers go out through its userinfo (as the
"saber" command does), an NPC's through s.npcSaber1 / 2.
============
*/
static void Q3_SetSaber( int entID, int saberNum, const char *saberName )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent || !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetSaber: ent %d is not a player/NPC!\n", entID );
		return;
	}

	if ( entID < MAX_CLIENTS )
	{
		char	userinfo[MAX_INFO_STRING];

		trap->GetUserinfo( entID, userinfo, sizeof( userinfo ) );
		Info_SetValueForKey( userinfo, va( "saber%i", saberNum+1 ), saberName );
		trap->SetUserinfo( entID, userinfo );
		G_SetSaber( ent, saberNum, (char *)saberName, qtrue );
		ClientUserinfoChanged( entID );
	}
	else
	{
		WP_SetSaber( entID, ent->client->saber, saberNum, saberName );
		if ( level.gametype == GT_SINGLE_PLAYER && ent->NPC )
			ent->client->ps.holocronBits &= ~CAMPAIGN_BLADE_MASK;
		if ( saberNum == 0 )
		{
			ent->s.npcSaber1 = G_ModelIndex( va( "@%s", ent->client->saber[0].name ) );
		}
		else
		{
			ent->s.npcSaber2 = ent->client->saber[1].model[0] ? G_ModelIndex( va( "@%s", ent->client->saber[1].name ) ) : 0;
		}
	}
	G_SaberModelSetup( ent );
}

/*
============
Q3_SetSaberColor

SP's WP_SaberSetColor from a script (SET_SABER1_COLOR1 ...). MP sends one colour a saber: the first blade's
colour (COLOR1) is the one shown - a player's through its userinfo color1 / color2, an NPC's in s.boltToPlayer.
============
*/
static void Q3_SetSaberColor( int entID, int saberNum, int bladeNum, const char *colorName )
{
	gentity_t		*ent  = &g_entities[entID];
	saber_colors_t	color = TranslateSaberColor( colorName );

	if ( !ent || !ent->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetSaberColor: ent %d is not a player/NPC!\n", entID );
		return;
	}
	if ( saberNum < 0 || saberNum >= MAX_SABERS || bladeNum < 0 || bladeNum >= MAX_BLADES )
	{
		return;
	}

	ent->client->saber[saberNum].blade[bladeNum].color = color;
	if ( bladeNum != 0 )
	{
		return;
	}

	if ( entID < MAX_CLIENTS )
	{
		char	userinfo[MAX_INFO_STRING];

		trap->GetUserinfo( entID, userinfo, sizeof( userinfo ) );
		Info_SetValueForKey( userinfo, va( "color%i", saberNum+1 ), va( "%i", (int)color ) );
		trap->SetUserinfo( entID, userinfo );
		ClientUserinfoChanged( entID );
	}
	else if ( saberNum == 0 )
	{
		ent->s.boltToPlayer = ( ent->s.boltToPlayer & 0x38 ) + ( color + 1 );
	}
	else
	{
		ent->s.boltToPlayer = ( ent->s.boltToPlayer & 0x7 ) + ( ( color + 1 ) << 3 );
	}
}

/*
============
Q3_SetSaberOrigin

SP's WP_SetSaberOrigin: knocks the saber out of hand (or stops a thrown one) and drops it at that spot
============
*/
static void Q3_SetSaberOrigin( int entID, vec3_t newOrg )
{
	gentity_t	*self  = &g_entities[entID];
	gentity_t	*dropped;

	if ( !self || !self->client )
	{
		return;
	}
	if ( self->client->ps.saberEntityNum <= 0 || self->client->ps.saberEntityNum >= ENTITYNUM_WORLD )
	{//no saber ent to reposition
		return;
	}
	if ( self->client->NPC_class == CLASS_SABER_DROID )
	{//saber droids can't drop their saber
		return;
	}
	dropped = &g_entities[self->client->ps.saberEntityNum];
	if ( !self->client->ps.saberInFlight )
	{//not already in air
		if ( !saberKnockOutOfHand( dropped, self, vec3_origin ) )
		{//couldn't throw it
			G_DebugPrint( WL_WARNING, "Q3_SetSaberOrigin: could not drop %s's saber\n", self->targetname );
			return;
		}
	}
	else
	{//drop it instantly
		saberKnockDown( dropped, self, self );
	}
	G_SetOrigin( dropped, newOrg );
	VectorClear( dropped->s.pos.trDelta );
	trap->LinkEntity( (sharedEntity_t *)dropped );
	//don't pull it back on the next frame
	if ( self->NPC )
	{
		self->NPC->last_ucmd.buttons &= ~BUTTON_ATTACK;
	}
}

/*
============
Q3_DismemberLimb

SP's - cuts off the limb at that hit location (SP's HLTable names: HL_HEAD, HL_ARM_RT ...)
============
*/
static void Q3_DismemberLimb( int entID, const char *hitLocName )
{
	static const char *hlNames[HL_MAX] =
	{
		"HL_NONE", "HL_FOOT_RT", "HL_FOOT_LT", "HL_LEG_RT", "HL_LEG_LT", "HL_WAIST", "HL_BACK_RT", "HL_BACK_LT",
		"HL_BACK", "HL_CHEST_RT", "HL_CHEST_LT", "HL_CHEST", "HL_ARM_RT", "HL_ARM_LT", "HL_HAND_RT", "HL_HAND_LT",
		"HL_HEAD", "HL_GENERIC1", "HL_GENERIC2", "HL_GENERIC3", "HL_GENERIC4", "HL_GENERIC5", "HL_GENERIC6"
	};
	gentity_t	*self  = &g_entities[entID];
	int			hitLoc = HL_NONE, part = -1, i;
	vec3_t		point;

	if ( !self )
	{
		G_DebugPrint( WL_WARNING, "Q3_DismemberLimb: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		G_DebugPrint( WL_ERROR, "Q3_DismemberLimb: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	if ( !self->ghoul2 )
	{
		G_DebugPrint( WL_ERROR, "Q3_DismemberLimb: '%s' is not a ghoul model!\n", self->targetname );
		return;
	}

	for ( i = HL_NONE + 1; i < HL_MAX; i++ )
	{
		if ( !Q_stricmp( hitLocName, hlNames[i] ) )
		{
			hitLoc = i;
			break;
		}
	}

	switch ( hitLoc )
	{
	case HL_FOOT_RT:
	case HL_LEG_RT:
		part = G2_MODELPART_RLEG;
		break;
	case HL_FOOT_LT:
	case HL_LEG_LT:
		part = G2_MODELPART_LLEG;
		break;
	case HL_ARM_RT:
	case HL_CHEST_RT:
	case HL_BACK_LT:
		part = G2_MODELPART_RARM;
		break;
	case HL_HAND_RT:
		part = G2_MODELPART_RHAND;
		break;
	case HL_ARM_LT:
	case HL_CHEST_LT:
	case HL_BACK_RT:
	case HL_HAND_LT:
		part = G2_MODELPART_LARM;
		break;
	case HL_WAIST:
	case HL_BACK:
	case HL_CHEST:
		part = G2_MODELPART_WAIST;
		break;
	case HL_HEAD:
		part = G2_MODELPART_HEAD;
		break;
	default:
		break;
	}

	if ( part < 0 )
	{
		G_DebugPrint( WL_ERROR, "Q3_DismemberLimb: '%s' is not a valid hit location!\n", hitLocName );
		return;
	}

	G_GetDismemberBolt( self, point, part );
	G_Dismember( self, self, point, part, 90, 0, self->client->ps.torsoAnim, qfalse );
}

/*
============
Q3_SetSkin

SP just sets the skin on the entity's ghoul2 model ("models/players/tavion_new/model_possessed.skin"). A player's
skin goes out through its userinfo model; MP's cgame never reloads an NPC's model, so an NPC's needs a cgame step.
============
*/
static void Q3_SetSkin( int entID, const char *skinPath )
{
	gentity_t	*ent  = &g_entities[entID];
	char		model[MAX_QPATH], skin[MAX_QPATH];
	const char	*p, *file;

	if ( !ent || !ent->inuse || !ent->client || entID >= MAX_CLIENTS )
	{
		G_DebugPrint( WL_WARNING, "Q3_SetSkin: %s: campaign cgame step pending (only a player's skin can change)\n", skinPath );
		return;
	}

	// models/players/<model>/model_<skin>.skin -> <model>/<skin>
	p = skinPath;
	if ( !Q_stricmpn( p, "models/players/", 15 ) )
	{
		p += 15;
	}
	file = strchr( p, '/' );
	if ( !file || file == p )
	{
		G_DebugPrint( WL_ERROR, "Q3_SetSkin: can't read the model of %s\n", skinPath );
		return;
	}
	Q_strncpyz( model, p, ( (int)( file - p ) + 1 < (int)sizeof( model ) ) ? (int)( file - p ) + 1 : (int)sizeof( model ) );
	file++;
	if ( !Q_stricmpn( file, "model_", 6 ) )
	{
		file += 6;
	}
	Q_strncpyz( skin, file, sizeof( skin ) );
	COM_StripExtension( skin, skin, sizeof( skin ) );

	{
		char	userinfo[MAX_INFO_STRING];

		trap->GetUserinfo( entID, userinfo, sizeof( userinfo ) );
		Info_SetValueForKey( userinfo, "model", va( "%s/%s", model, skin ) );
		trap->SetUserinfo( entID, userinfo );
		ClientUserinfoChanged( entID );
	}
}

/*
============
Q3_CenterPrint

SP's CenterPrint: a "@" string key or "!" plain text goes to the screen centre, anything else is a developer note
============
*/
static void Q3_CenterPrint( const char *text )
{
	if ( text[0] == '@' )
	{// a string key - MP's "cps" looks it up
		trap->SendServerCommand( -1, va( "cps \"%s\"", text ) );
		return;
	}
	if ( text[0] == '!' )
	{
		trap->SendServerCommand( -1, va( "cp \"%s\"", text + 1 ) );
		return;
	}

	G_DebugPrint( WL_VERBOSE, "%s\n", text );	// Just a developers note
}

/*
============
G_ICARUS_ClearPlayerLocks

NicJK campaign: SP's player_locked and locked weapons do not outlive the level (SP: the player entity's flag is
new each map) - call it when a level starts
============
*/
void G_ICARUS_ClearPlayerLocks( void )
{
	player_locked = qfalse;
	player_weapons_locked = qfalse;
}

/*
============
G_ICARUS_ScriptUcmd

NicJK campaign: SP's script overrides of a client's command - player_locked (SP cg_predict / bg_pangles), the locked
weapons (FL_LOCK_PLAYER_WEAPONS), forced movement (SP ClientThink_real) and forced force powers
(SP WP_CheckForcedPowers). Call it with the command before the client's Pmove.
============
*/
void G_ICARUS_ScriptUcmd( gentity_t *ent, usercmd_t *ucmd )
{
	gclient_t	*client;
	int			forcePower;

	if ( !ent || !ent->client || !ucmd )
	{
		return;
	}
	client = ent->client;

	if ( ent->s.number < MAX_CLIENTS )
	{
		if ( player_locked )
		{//lock out player control - no moving, no buttons, the view does not turn
			int i;

			ucmd->forwardmove = 0;
			ucmd->rightmove = 0;
			ucmd->buttons = 0;
			ucmd->upmove = 0;
			for ( i = 0; i < 3; i++ )
			{
				ucmd->angles[i] = ANGLE2SHORT( client->ps.viewangles[i] ) - client->ps.delta_angles[i];
			}
		}
		if ( player_weapons_locked )
		{//no weapon change, and (as SP's comment says) no force powers either
			ucmd->weapon = client->ps.weapon;
			ucmd->buttons &= ~(BUTTON_FORCEPOWER|BUTTON_FORCEGRIP|BUTTON_FORCE_LIGHTNING|BUTTON_FORCE_DRAIN|BUTTON_XFORCE_MASK);
		}
	}

	//Apply forced movement
	if ( client->forced_forwardmove )
	{
		ucmd->forwardmove = client->forced_forwardmove;
	}
	if ( client->forced_rightmove )
	{
		ucmd->rightmove = client->forced_rightmove;
	}

	if ( !client->forcePowersForced )
	{
		return;
	}
	for ( forcePower = FP_FIRST; forcePower < NUM_FORCE_POWERS; forcePower++ )
	{
		if ( !(client->forcePowersForced&(1<<forcePower)) )
		{
			continue;
		}
		switch ( forcePower )
		{
		case FP_HEAL:
			ForceHeal( ent );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_SPEED:
			ForceSpeed( ent, 0 );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_PUSH:
			ForceThrow( ent, qfalse );	// SP's forced push cannot be resisted; MP's push has no such switch
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_PULL:
			ForceThrow( ent, qtrue );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_TELEPATHY:
			ForceTelepathy( ent );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_GRIP:
			ucmd->buttons &= ~(BUTTON_ATTACK|BUTTON_ALT_ATTACK|BUTTON_FORCE_DRAIN|BUTTON_FORCE_LIGHTNING);
			ucmd->buttons |= BUTTON_FORCEGRIP;	//holds until cleared
			break;
		case FP_LIGHTNING:
			ucmd->buttons &= ~(BUTTON_ATTACK|BUTTON_ALT_ATTACK|BUTTON_FORCEGRIP|BUTTON_FORCE_DRAIN);
			ucmd->buttons |= BUTTON_FORCE_LIGHTNING;	//holds until cleared
			break;
		case FP_SABERTHROW:
			ucmd->buttons &= ~(BUTTON_ATTACK|BUTTON_FORCEGRIP|BUTTON_FORCE_DRAIN|BUTTON_FORCE_LIGHTNING);
			ucmd->buttons |= BUTTON_ALT_ATTACK;	//holds until cleared?
			break;
		case FP_RAGE:
			ForceRage( ent );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_PROTECT:
			ForceProtect( ent );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_ABSORB:
			ForceAbsorb( ent );
			client->forcePowersForced &= ~(1<<forcePower);	//do only once
			break;
		case FP_DRAIN:
			ucmd->buttons &= ~(BUTTON_ATTACK|BUTTON_ALT_ATTACK|BUTTON_FORCEGRIP|BUTTON_FORCE_LIGHTNING);
			ucmd->buttons |= BUTTON_FORCE_DRAIN;	//holds until cleared
			break;
		default:	// levitation, saber defense / offense, sight: nothing (as in SP)
			break;
		}
	}
}

/*
============
G_ICARUS_Animate

NicJK campaign: SP's G_Animate - steps a non-client's s.frame from startFrame to endFrame (a script's
SET_STARTFRAME / SET_ENDFRAME / SET_LOOP_ANIM) and completes the animation task at the end. Only entities a script
gave frames are touched (SP runs it on every non-client and exempts SVF_SELF_ANIMATING ones).
============
*/
static void G_ICARUS_Animate( gentity_t *self )
{
	if ( self->s.eFlags & EF_SHADER_ANIM )
	{
		return;
	}
	if ( level.time < self->scriptFrameTime )
	{// SP steps one frame a 20 fps server frame
		return;
	}
	self->scriptFrameTime = level.time + 50;

	if ( self->s.frame == self->endFrame )
	{
		if ( self->scriptFrames & 2 )
		{
			if ( self->loopAnim )
			{
				self->s.frame = self->startFrame;
			}
			else
			{
				self->scriptFrames &= ~2;
			}

			//Finished sequence - FIXME: only do this once even on looping anims?
			trap->ICARUS_TaskIDComplete( (sharedEntity_t *)self, TID_ANIM_BOTH );
		}
		return;
	}

	self->scriptFrames |= 2;

	if ( self->startFrame < self->endFrame )
	{
		if ( self->s.frame < self->startFrame || self->s.frame > self->endFrame )
		{
			self->s.frame = self->startFrame;
		}
		else
		{
			self->s.frame++;
		}
	}
	else if ( self->startFrame > self->endFrame )
	{
		if ( self->s.frame > self->startFrame || self->s.frame < self->endFrame )
		{
			self->s.frame = self->startFrame;
		}
		else
		{
			self->s.frame--;
		}
	}
	else
	{
		self->s.frame = self->endFrame;
	}
}

/*
============
G_ICARUS_EntityFrame

NicJK campaign: SP's per-frame script work on one entity (SP G_RunFrame): the frame animation, and completing a
SET_LOCATION task once the entity is in that trigger_location. Call it once a frame for every entity in use.
============
*/
void G_ICARUS_EntityFrame( gentity_t *ent )
{
	if ( !ent || !ent->inuse )
	{
		return;
	}

	if ( !ent->client && (ent->scriptFrames & 1) && G_CampaignScriptFrame() )
	{
		G_ICARUS_Animate( ent );
	}

	if ( ent->taskID[TID_LOCATION] >= 0 && trap->ICARUS_TaskIDPending( (sharedEntity_t *)ent, TID_LOCATION ) )
	{
		char	*currentLoc = G_GetLocationForEnt( ent );

		if ( currentLoc && currentLoc[0] && ent->message && Q_stricmp( ent->message, currentLoc ) == 0 )
		{//we're in the desired location
			trap->ICARUS_TaskIDComplete( (sharedEntity_t *)ent, TID_LOCATION );
		}
		//FIXME: else see if were in other trigger_locations?
	}
}

void UnLockDoors(gentity_t *const ent);
void LockDoors(gentity_t *const ent);

//returns qtrue if it got to the end, otherwise qfalse.
static int campaignVideoFadeIn, campaignVideoFadeOut;	// NicJK campaign: SET_VIDEO_FADE_IN / OUT for SET_VIDEO_PLAY

qboolean Q3_Set( int taskID, int entID, const char *type_name_shared, const char *data_shared )
{
	gentity_t	*ent = &g_entities[entID];
	float		float_data;
	int			int_data, toSet;
	vec3_t		vector_data;
	// NicJK: type_name and data point into the engine's one shared buffer - a set that runs other script code (a use, a
	// script) would overwrite them, so this set works on its own copies
	char		type_name[MAX_STRING_CHARS], data[MAX_STRING_CHARS * 2];

	Q_strncpyz( type_name, type_name_shared ? type_name_shared : "", sizeof( type_name ) );
	Q_strncpyz( data, data_shared ? data_shared : "", sizeof( data ) );

	if ( !Q_stricmp( type_name, "NJK_CAMERA" ) )
	{	// NicJK campaign: a script camera command from the engine's ICARUS (not a task)
		G_CampaignCameraCommand( data );
		return qtrue;
	}

	//Set this for callbacks
	toSet = GetIDForString( setTable, type_name );

	//TODO: Throw in a showscript command that will list each command and what they're doing...
	//		maybe as simple as printing that line of the script to the console preceeded by the person's name?
	//		showscript can take any number of targetnames or "all"?  Groupname?
	switch ( toSet )
	{
	case SET_ORIGIN:
		if ( sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] ) != 3 ) {
			G_DebugPrint( WL_WARNING, "Q3_Set: failed sscanf on SET_ORIGIN (%s)\n", type_name );
			VectorClear( vector_data );
		}
		if ( ent->client )
		{//NicJK campaign: a player / NPC moves its own position (SP's G_SetOrigin does) - else it snaps back
			Q3_SetOrigin( entID, vector_data );
			if ( entID < MAX_CLIENTS )
			{//co-op: the other players come along (SP has one player)
				G_CampaignBringOthers( ent, vector_data, ent->client->ps.viewangles[YAW] );
			}
		}
		else
		{
			G_SetOrigin( ent, vector_data );
		}
		if ( Q_strncmp( "NPC_", ent->classname, 4 ) == 0 )
		{//hack for moving spawners
			VectorCopy( vector_data, ent->s.origin);
		}
		break;

	case SET_TELEPORT_DEST:
		if ( sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] ) != 3 ) {
			G_DebugPrint( WL_WARNING, "Q3_Set: failed sscanf on SET_TELEPORT_DEST (%s)\n", type_name );
			VectorClear( vector_data );
		}
		if ( !Q3_SetTeleportDest( entID, vector_data ) )
		{
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );
			return qfalse;
		}
		break;

	case SET_COPY_ORIGIN:
		Q3_SetCopyOrigin( entID, (char *) data );
		break;

	case SET_ANGLES:
		//Q3_SetAngles( entID, *(vec3_t *) data);
		if ( sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] ) != 3 ) {
			G_DebugPrint( WL_WARNING, "Q3_Set: failed sscanf on SET_ANGLES (%s)\n", type_name );
			VectorClear( vector_data );
		}
		Q3_SetAngles( entID, vector_data);
		break;

	case SET_XVELOCITY:
		float_data = atof((char *) data);
		Q3_SetVelocity( entID, 0, float_data);
		break;

	case SET_YVELOCITY:
		float_data = atof((char *) data);
		Q3_SetVelocity( entID, 1, float_data);
		break;

	case SET_ZVELOCITY:
		float_data = atof((char *) data);
		Q3_SetVelocity( entID, 2, float_data);
		break;

	case SET_Z_OFFSET:
		float_data = atof((char *) data);
		Q3_SetOriginOffset( entID, 2, float_data);
		break;

	case SET_ENEMY:
		Q3_SetEnemy( entID, (char *) data );
		break;

	case SET_LEADER:
		Q3_SetLeader( entID, (char *) data );
		break;

	case SET_NAVGOAL:
		if ( Q3_SetNavGoal( entID, (char *) data ) )
		{
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_MOVE_NAV, taskID );
			return qfalse;	//Don't call it back
		}
		break;

	case SET_ANIM_UPPER:
		if ( Q3_SetAnimUpper( entID, (char *) data ) )
		{
			Q3_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the top
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_UPPER, taskID );
			return qfalse;	//Don't call it back
		}
		break;

	case SET_ANIM_LOWER:
		if ( Q3_SetAnimLower( entID, (char *) data ) )
		{
			Q3_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the bottom
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_LOWER, taskID );
			return qfalse;	//Don't call it back
		}
		break;

	case SET_ANIM_BOTH:
		{
			int	both = 0;
			if ( Q3_SetAnimUpper( entID, (char *) data ) )
			{
				trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_UPPER, taskID );
				both++;
			}
			else
			{
				G_DebugPrint( WL_ERROR, "Q3_SetAnimUpper: %s does not have anim %s!\n", ent->targetname, (char *)data );
			}
			if ( Q3_SetAnimLower( entID, (char *) data ) )
			{
				trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_LOWER, taskID );
				both++;
			}
			else
			{
				G_DebugPrint( WL_ERROR, "Q3_SetAnimLower: %s does not have anim %s!\n", ent->targetname, (char *)data );
			}
			if ( both >= 2 )
			{
				trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_BOTH, taskID );
			}
			if ( both )
			{
				return qfalse;	//Don't call it back
			}
		}
		break;

	case SET_ANIM_HOLDTIME_LOWER:
		int_data = atoi((char *) data);
		Q3_SetAnimHoldTime( entID, int_data, qtrue );
		Q3_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the bottom
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_LOWER, taskID );
		return qfalse;	//Don't call it back
		break;

	case SET_ANIM_HOLDTIME_UPPER:
		int_data = atoi((char *) data);
		Q3_SetAnimHoldTime( entID, int_data, qfalse );
		Q3_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the top
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_UPPER, taskID );
		return qfalse;	//Don't call it back
		break;

	case SET_ANIM_HOLDTIME_BOTH:
		int_data = atoi((char *) data);
		Q3_SetAnimHoldTime( entID, int_data, qfalse );
		Q3_SetAnimHoldTime( entID, int_data, qtrue );
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_BOTH, taskID );
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_UPPER, taskID );
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_LOWER, taskID );
		return qfalse;	//Don't call it back
		break;

	case SET_PLAYER_TEAM:
		Q3_SetPlayerTeam( entID, (char *) data );	// NicJK campaign: SP's
		break;

	case SET_ENEMY_TEAM:
		Q3_SetEnemyTeam( entID, (char *) data );	// NicJK campaign: SP's
		break;

	case SET_HEALTH:
		int_data = atoi((char *) data);
		Q3_SetHealth( entID, int_data );
		break;

	case SET_ARMOR:
		int_data = atoi((char *) data);
		Q3_SetArmor( entID, int_data );
		break;

	case SET_BEHAVIOR_STATE:
		if( !Q3_SetBState( entID, (char *) data ) )
		{
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_BSTATE, taskID );
			return qfalse;//don't complete
		}
		break;

	case SET_DEFAULT_BSTATE:
		Q3_SetDefaultBState( entID, (char *) data );
		break;

	case SET_TEMP_BSTATE:
		if( !Q3_SetTempBState( entID, (char *) data ) )
		{
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_BSTATE, taskID );
			return qfalse;//don't complete
		}
		break;

	case SET_CAPTURE:
		Q3_SetCaptureGoal( entID, (char *) data );
		break;

	case SET_DPITCH://FIXME: make these set tempBehavior to BS_FACE and await completion?  Or set lockedDesiredPitch/Yaw and aimTime?
		float_data = atof((char *) data);
		Q3_SetDPitch( entID, float_data );
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANGLE_FACE, taskID );
		return qfalse;
		break;

	case SET_DYAW:
		float_data = atof((char *) data);
		Q3_SetDYaw( entID, float_data );
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANGLE_FACE, taskID );
		return qfalse;
		break;

	case SET_EVENT:
		Q3_SetEvent( entID, (char *) data );
		break;

	case SET_VIEWTARGET:
		Q3_SetViewTarget( entID, (char *) data );
		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANGLE_FACE, taskID );
		return qfalse;
		break;

	case SET_WATCHTARGET:
		Q3_SetWatchTarget( entID, (char *) data );
		break;

	case SET_VIEWENTITY:
		Q3_SetViewEntity( entID, (char *) data );
		break;

	case SET_LOOPSOUND:
		Q3_SetLoopSound( entID, (char *) data );
		break;

	case SET_ICARUS_FREEZE:
	case SET_ICARUS_UNFREEZE:
		Q3_SetICARUSFreeze( entID, (char *) data, (qboolean)(toSet==SET_ICARUS_FREEZE) );
		break;

	case SET_WEAPON:
		Q3_SetWeapon ( entID, (char *) data);
		break;

	case SET_ITEM:
		Q3_SetItem ( entID, (char *) data);
		break;

	case SET_WALKSPEED:
		int_data = atoi((char *) data);
		Q3_SetWalkSpeed ( entID, int_data);
		break;

	case SET_RUNSPEED:
		int_data = atoi((char *) data);
		Q3_SetRunSpeed ( entID, int_data);
		break;

	case SET_WIDTH:
		int_data = atoi((char *) data);
		Q3_SetWidth( entID, int_data );
		return qfalse;
		break;

	case SET_YAWSPEED:
		float_data = atof((char *) data);
		Q3_SetYawSpeed ( entID, float_data);
		break;

	case SET_AGGRESSION:
		int_data = atoi((char *) data);
		Q3_SetAggression ( entID, int_data);
		break;

	case SET_AIM:
		int_data = atoi((char *) data);
		Q3_SetAim ( entID, int_data);
		break;

	case SET_FRICTION:
		int_data = atoi((char *) data);
		Q3_SetFriction ( entID, int_data);
		break;

	case SET_GRAVITY:
		float_data = atof((char *) data);
		Q3_SetGravity ( entID, float_data);
		break;

	case SET_WAIT:
		float_data = atof((char *) data);
		Q3_SetWait( entID, float_data);
		break;

	case SET_FOLLOWDIST:
		float_data = atof((char *) data);
		Q3_SetFollowDist( entID, float_data);
		break;

	case SET_SCALE:
		float_data = atof((char *) data);
		Q3_SetScale( entID, float_data);
		break;

	case SET_RENDER_CULL_RADIUS:	// NicJK campaign: SP's
		float_data = atof((char *) data);
		Q3_SetRenderCullRadius( entID, float_data );
		break;

	case SET_COUNT:
		Q3_SetCount( entID, (char *) data);
		break;

	case SET_SHOT_SPACING:
		int_data = atoi((char *) data);
		Q3_SetShotSpacing( entID, int_data );
		break;

	case SET_IGNOREPAIN:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetIgnorePain( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetIgnorePain( entID, qfalse);
		break;

	case SET_IGNOREENEMIES:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetIgnoreEnemies( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetIgnoreEnemies( entID, qfalse);
		break;

	case SET_IGNOREALERTS:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetIgnoreAlerts( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetIgnoreAlerts( entID, qfalse);
		break;

	case SET_DONTSHOOT:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetDontShoot( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetDontShoot( entID, qfalse);
		break;

	case SET_DONTFIRE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetDontFire( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetDontFire( entID, qfalse);
		break;

	case SET_LOCKED_ENEMY:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetLockedEnemy( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetLockedEnemy( entID, qfalse);
		break;

	case SET_NOTARGET:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoTarget( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			Q3_SetNoTarget( entID, qfalse);
		break;

	case SET_LEAN:	// NicJK campaign: SP's Q3_SetLean (NPC_ApplyScriptFlags leans by SCF_LEAN_RIGHT / LEFT)
		if(!Q_stricmp("right", ((char *)data)))
		{
			Q3_SetScriptFlag( entID, SCF_LEAN_LEFT, qfalse, "Q3_SetLean" );
			Q3_SetScriptFlag( entID, SCF_LEAN_RIGHT, qtrue, "Q3_SetLean" );
		}
		else if(!Q_stricmp("left", ((char *)data)))
		{
			Q3_SetScriptFlag( entID, SCF_LEAN_RIGHT, qfalse, "Q3_SetLean" );
			Q3_SetScriptFlag( entID, SCF_LEAN_LEFT, qtrue, "Q3_SetLean" );
		}
		else
		{
			Q3_SetScriptFlag( entID, SCF_LEAN_RIGHT|SCF_LEAN_LEFT, qfalse, "Q3_SetLean" );
		}
		break;

	case SET_SHOOTDIST:
		float_data = atof((char *) data);
		Q3_SetShootDist( entID, float_data );
		break;

	case SET_TIMESCALE:
		Q3_SetTimeScale( entID, (char *) data );
		break;

	case SET_VISRANGE:
		float_data = atof((char *) data);
		Q3_SetVisrange( entID, float_data );
		break;

	case SET_EARSHOT:
		float_data = atof((char *) data);
		Q3_SetEarshot( entID, float_data );
		break;

	case SET_VIGILANCE:
		float_data = atof((char *) data);
		Q3_SetVigilance( entID, float_data );
		break;

	case SET_VFOV:
		int_data = atoi((char *) data);
		Q3_SetVFOV( entID, int_data );
		break;

	case SET_HFOV:
		int_data = atoi((char *) data);
		Q3_SetHFOV( entID, int_data );
		break;

	case SET_TARGETNAME:
		Q3_SetTargetName( entID, (char *) data );
		break;

	case SET_TARGET:
		Q3_SetTarget( entID, (char *) data );
		break;

	case SET_TARGET2:
		Q3_SetTarget2( entID, (char *) data );
		break;

	case SET_LOCATION:
		if ( !Q3_SetLocation( entID, (char *) data ) )
		{
			trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_LOCATION, taskID );
			return qfalse;
		}
		break;

	case SET_PAINTARGET:
		Q3_SetPainTarget( entID, (char *) data );
		break;

	case SET_DEFEND_TARGET:
		G_DebugPrint( WL_WARNING, "Q3_SetDefendTarget unimplemented\n", entID );
		//Q3_SetEnemy( entID, (char *) data);
		break;

	case SET_PARM1:
	case SET_PARM2:
	case SET_PARM3:
	case SET_PARM4:
	case SET_PARM5:
	case SET_PARM6:
	case SET_PARM7:
	case SET_PARM8:
	case SET_PARM9:
	case SET_PARM10:
	case SET_PARM11:
	case SET_PARM12:
	case SET_PARM13:
	case SET_PARM14:
	case SET_PARM15:
	case SET_PARM16:
		Q3_SetParm( entID, (toSet-SET_PARM1), (char *) data );
		break;

	case SET_SPAWNSCRIPT:
	case SET_USESCRIPT:
	case SET_AWAKESCRIPT:
	case SET_ANGERSCRIPT:
	case SET_ATTACKSCRIPT:
	case SET_VICTORYSCRIPT:
	case SET_PAINSCRIPT:
	case SET_FLEESCRIPT:
	case SET_DEATHSCRIPT:
	case SET_DELAYEDSCRIPT:
	case SET_BLOCKEDSCRIPT:
	case SET_FFIRESCRIPT:
	case SET_FFDEATHSCRIPT:
	case SET_MINDTRICKSCRIPT:
		if( !Q3_SetBehaviorSet(entID, toSet, (char *) data) )
			G_DebugPrint( WL_ERROR, "Q3_SetBehaviorSet: Invalid bSet %s\n", type_name );
		break;

	case SET_NO_MINDTRICK:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoMindTrick( entID, qtrue);
		else
			Q3_SetNoMindTrick( entID, qfalse);
		break;

	case SET_CINEMATIC_SKIPSCRIPT :
		Q3_SetCinematicSkipScript((char *) data);
		break;

	case SET_RAILCENTERTRACKLOCKED :
	case SET_RAILCENTERTRACKUNLOCKED :
		G_RailLock( data, toSet == SET_RAILCENTERTRACKLOCKED ? qtrue : qfalse );
		break;


	case SET_DELAYSCRIPTTIME:
		int_data = atoi((char *) data);
		Q3_SetDelayScriptTime( entID, int_data );
		break;

	case SET_CROUCHED:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetCrouched( entID, qtrue);
		else
			Q3_SetCrouched( entID, qfalse);
		break;

	case SET_WALKING:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetWalking( entID, qtrue);
		else
			Q3_SetWalking( entID, qfalse);
		break;

	case SET_RUNNING:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetRunning( entID, qtrue);
		else
			Q3_SetRunning( entID, qfalse);
		break;

	case SET_CHASE_ENEMIES:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetChaseEnemies( entID, qtrue);
		else
			Q3_SetChaseEnemies( entID, qfalse);
		break;

	case SET_LOOK_FOR_ENEMIES:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetLookForEnemies( entID, qtrue);
		else
			Q3_SetLookForEnemies( entID, qfalse);
		break;

	case SET_FACE_MOVE_DIR:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetFaceMoveDir( entID, qtrue);
		else
			Q3_SetFaceMoveDir( entID, qfalse);
		break;

	case SET_ALT_FIRE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetAltFire( entID, qtrue);
		else
			Q3_SetAltFire( entID, qfalse);
		break;

	case SET_DONT_FLEE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetDontFlee( entID, qtrue);
		else
			Q3_SetDontFlee( entID, qfalse);
		break;

	case SET_FORCED_MARCH:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetForcedMarch( entID, qtrue);
		else
			Q3_SetForcedMarch( entID, qfalse);
		break;

	case SET_NO_RESPONSE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoResponse( entID, qtrue);
		else
			Q3_SetNoResponse( entID, qfalse);
		break;

	case SET_NO_COMBAT_TALK:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetCombatTalk( entID, qtrue);
		else
			Q3_SetCombatTalk( entID, qfalse);
		break;

	case SET_NO_ALERT_TALK:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetAlertTalk( entID, qtrue);
		else
			Q3_SetAlertTalk( entID, qfalse);
		break;

	case SET_USE_CP_NEAREST:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetUseCpNearest( entID, qtrue);
		else
			Q3_SetUseCpNearest( entID, qfalse);
		break;

	case SET_NO_FORCE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoForce( entID, qtrue);
		else
			Q3_SetNoForce( entID, qfalse);
		break;

	case SET_NO_ACROBATICS:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoAcrobatics( entID, qtrue);
		else
			Q3_SetNoAcrobatics( entID, qfalse);
		break;

	case SET_USE_SUBTITLES:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetUseSubtitles( entID, qtrue);
		else
			Q3_SetUseSubtitles( entID, qfalse);
		break;

	case SET_NO_FALLTODEATH:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoFallToDeath( entID, qtrue);
		else
			Q3_SetNoFallToDeath( entID, qfalse);
		break;

	case SET_DISMEMBERABLE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetDismemberable( entID, qtrue);
		else
			Q3_SetDismemberable( entID, qfalse);
		break;

	case SET_MORELIGHT:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetMoreLight( entID, qtrue);
		else
			Q3_SetMoreLight( entID, qfalse);
		break;


	case SET_TREASONED:
		G_DebugPrint( WL_VERBOSE, "SET_TREASONED is disabled, do not use\n" );
		/*
		G_TeamRetaliation( NULL, SV_GentityNum(0), qfalse );
		ffireLevel = FFIRE_LEVEL_RETALIATION;
		*/
		break;

	case SET_UNDYING:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetUndying( entID, qtrue);
		else
			Q3_SetUndying( entID, qfalse);
		break;

	case SET_INVINCIBLE:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetInvincible( entID, qtrue);
		else
			Q3_SetInvincible( entID, qfalse);
		break;

	case SET_NOAVOID:
		if(!Q_stricmp("true", ((char *)data)))
			Q3_SetNoAvoid( entID, qtrue);
		else
			Q3_SetNoAvoid( entID, qfalse);
		break;

	case SET_SOLID:
		if(!Q_stricmp("true", ((char *)data)))
		{
			if ( !Q3_SetSolid( entID, qtrue) )
			{
				trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_RESIZE, taskID );
				return qfalse;
			}
		}
		else
		{
			Q3_SetSolid( entID, qfalse);
		}
		break;

	case SET_INVISIBLE:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetInvisible( entID, qtrue );
		else
			Q3_SetInvisible( entID, qfalse );
		break;

	case SET_VAMPIRE:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetVampire( entID, qtrue );
		else
			Q3_SetVampire( entID, qfalse );
		break;

	case SET_FORCE_INVINCIBLE:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetForceInvincible( entID, qtrue );
		else
			Q3_SetForceInvincible( entID, qfalse );
		break;

	case SET_GREET_ALLIES:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetGreetAllies( entID, qtrue );
		else
			Q3_SetGreetAllies( entID, qfalse );
		break;

	case SET_PLAYER_LOCKED:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetPlayerLocked( entID, qtrue );
		else
			Q3_SetPlayerLocked( entID, qfalse );
		break;

	case SET_LOCK_PLAYER_WEAPONS:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetLockPlayerWeapons( entID, qtrue );
		else
			Q3_SetLockPlayerWeapons( entID, qfalse );
		break;

	case SET_NO_IMPACT_DAMAGE:
		if( !Q_stricmp("true", ((char *)data)) )
			Q3_SetNoImpactDamage( entID, qtrue );
		else
			Q3_SetNoImpactDamage( entID, qfalse );
		break;

	case SET_FORWARDMOVE:
		int_data = atoi((char *) data);
		Q3_SetForwardMove( entID, int_data);
		break;

	case SET_RIGHTMOVE:
		int_data = atoi((char *) data);
		Q3_SetRightMove( entID, int_data);
		break;

	case SET_LOCKYAW:
		Q3_SetLockAngle( entID, data);
		break;

	case SET_CAMERA_GROUP:
		Q3_CameraGroup(entID, (char *)data);
		break;
	case SET_CAMERA_GROUP_Z_OFS:
		float_data = atof((char *) data);
		Q3_CameraGroupZOfs( float_data );
		break;
	case SET_CAMERA_GROUP_TAG:
		Q3_CameraGroupTag( (char *)data );
		break;

	//FIXME: put these into camera commands
	case SET_LOOK_TARGET:
		Q3_LookTarget(entID, (char *)data);
		break;

	case SET_ADDRHANDBOLT_MODEL:
		Q3_SetHandModel( entID, data, qfalse );
		break;

	case SET_REMOVERHANDBOLT_MODEL:
		Q3_SetHandModel( entID, NULL, qfalse );
		break;

	case SET_ADDLHANDBOLT_MODEL:
		Q3_SetHandModel( entID, data, qtrue );
		break;

	case SET_REMOVELHANDBOLT_MODEL:
		Q3_SetHandModel( entID, NULL, qtrue );
		break;

	case SET_FACEEYESCLOSED:
	case SET_FACEEYESOPENED:
	case SET_FACEAUX:
	case SET_FACEBLINK:
	case SET_FACEBLINKFROWN:
	case SET_FACEFROWN:
	case SET_FACESMILE:
	case SET_FACEGLAD:
	case SET_FACEHAPPY:
	case SET_FACESHOCKED:
	case SET_FACENORMAL:
		float_data = atof((char *) data);
		Q3_Face(entID, toSet, float_data);
		break;

	case SET_SCROLLTEXT:
		Q3_ScrollText( (char *)data );
		break;

	case SET_LCARSTEXT:
		Q3_LCARSText( (char *)data );
		break;

	case SET_CENTERTEXT:	// NicJK campaign: SP's
		Q3_CenterPrint( (char *)data );
		break;

	case SET_CAPTIONTEXTCOLOR:
		Q3_SetCaptionTextColor ( (char *)data );
		break;
	case SET_CENTERTEXTCOLOR:
		Q3_SetCenterTextColor ( (char *)data );
		break;
	case SET_SCROLLTEXTCOLOR:
		Q3_SetScrollTextColor ( (char *)data );
		break;

	case SET_PLAYER_USABLE:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetPlayerUsable(entID, qtrue);
		}
		else
		{
			Q3_SetPlayerUsable(entID, qfalse);
		}
		break;

	case SET_STARTFRAME:
		int_data = atoi((char *) data);
		Q3_SetStartFrame(entID, int_data);
		break;

	case SET_ENDFRAME:
		int_data = atoi((char *) data);
		Q3_SetEndFrame(entID, int_data);

		trap->ICARUS_TaskIDSet( (sharedEntity_t *)ent, TID_ANIM_BOTH, taskID );
		return qfalse;
		break;

	case SET_ANIMFRAME:
		int_data = atoi((char *) data);
		Q3_SetAnimFrame(entID, int_data);
		return qfalse;
		break;

	case SET_LOOP_ANIM:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetLoopAnim(entID, qtrue);
		}
		else
		{
			Q3_SetLoopAnim(entID, qfalse);
		}
		break;

	case SET_INTERFACE:
		// NicJK campaign: SP sets cg_drawStatus, a cvar of the player's own client - here every player's status display
		G_CampaignSetInterface( !Q_stricmp( "true", (char *)data ) ? qtrue : qfalse );
		break;

	case SET_SHIELDS:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetShields(entID, qtrue);
		}
		else
		{
			Q3_SetShields(entID, qfalse);
		}
		break;

	case SET_SABERACTIVE:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetSaberActive( entID, qtrue );
		}
		else
		{
			Q3_SetSaberActive( entID, qfalse );
		}
		break;

	// NicJK campaign: SP's sets from here to SET_NO_GROUPS
	case SET_SABER1BLADEON:
		int_data = atoi((char *) data);
		Q3_SetSaberBladeActive( entID, 0, int_data, qtrue );
		break;

	case SET_SABER1BLADEOFF:
		int_data = atoi((char *) data);
		Q3_SetSaberBladeActive( entID, 0, int_data, qfalse );
		break;

	case SET_SABER2BLADEON:
		int_data = atoi((char *) data);
		Q3_SetSaberBladeActive( entID, 1, int_data, qtrue );
		break;

	case SET_SABER2BLADEOFF:
		int_data = atoi((char *) data);
		Q3_SetSaberBladeActive( entID, 1, int_data, qfalse );
		break;

	case SET_DAMAGEENTITY:
		int_data = atoi((char *) data);
		G_Damage( ent, ent, ent, NULL, NULL, int_data, 0, MOD_UNKNOWN );
		break;

	case SET_SABER_ORIGIN:
		if ( sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] ) != 3 ) {
			G_DebugPrint( WL_WARNING, "Q3_Set: failed sscanf on SET_SABER_ORIGIN (%s)\n", data );
			break;
		}
		Q3_SetSaberOrigin( entID, vector_data );
		break;

	case SET_ADJUST_AREA_PORTALS:
		Q3_SetAdjustAreaPortals( entID, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;

	case SET_DMG_BY_HEAVY_WEAP_ONLY:
		Q3_SetDmgByHeavyWeapOnly( entID, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;

	case SET_SHIELDED:
		Q3_SetShielded( entID, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;

	case SET_NO_GROUPS:
		Q3_SetScriptFlag( entID, SCF_NO_GROUPS, (qboolean)(Q_stricmp("true",(char*)data)==0), "Q3_SetNoGroups" );
		break;

	case SET_FIRE_WEAPON:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetFireWeapon( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			Q3_SetFireWeapon( entID, qfalse);
		}
		break;

	case SET_FIRE_WEAPON_NO_ANIM:	// NicJK campaign: SP's
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetScriptFlag( entID, SCF_FIRE_WEAPON_NO_ANIM, qtrue, "Q3_SetFireWeaponNoAnim" );
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			Q3_SetScriptFlag( entID, SCF_FIRE_WEAPON_NO_ANIM, qfalse, "Q3_SetFireWeaponNoAnim" );
		}
		break;

	case SET_SAFE_REMOVE:	// NicJK campaign: SP's
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetScriptFlag( entID, SCF_SAFE_REMOVE, qtrue, "Q3_SetSafeRemove" );
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			Q3_SetScriptFlag( entID, SCF_SAFE_REMOVE, qfalse, "Q3_SetSafeRemove" );
		}
		break;

	case SET_BOBA_JET_PACK:	// NicJK campaign: SP's
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetBobaJetPack( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			Q3_SetBobaJetPack( entID, qfalse);
		}
		break;

	case SET_INACTIVE:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetInactive( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			Q3_SetInactive( entID, qfalse);
		}
		else if(!Q_stricmp("unlocked", ((char *)data)))
		{
			UnLockDoors(&g_entities[entID]);
		}
		else if(!Q_stricmp("locked", ((char *)data)))
		{
			LockDoors(&g_entities[entID]);
		}
		break;
	case SET_END_SCREENDISSOLVE:
		G_CampaignEndScreenDissolve();	// NicJK campaign: SP's "endscreendissolve" (cgame: a fade - no renderer dissolve)
		break;

	case SET_MISSION_STATUS_SCREEN:
		// NicJK campaign: SP has no case for it (its cg_missionstatusscreen was taken out) - a plain script variable
		trap->ICARUS_SetVar( taskID, entID, type_name, data );
		break;

	case SET_FUNC_USABLE_VISIBLE:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetFuncUsableVisible( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			Q3_SetFuncUsableVisible( entID, qfalse);
		}
		break;

	case SET_NO_KNOCKBACK:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetNoKnockback(entID, qtrue);
		}
		else
		{
			Q3_SetNoKnockback(entID, qfalse);
		}
		break;

	case SET_VIDEO_PLAY:
		// don't do this check now, James doesn't want a scripted cinematic to also skip any Video cinematics as well,
		//	the "timescale" and "skippingCinematic" cvars will be set back to normal in the Video code, so doing a
		//	skip will now only skip one section of a multiple-part story (eg VOY1 bridge sequence)
		//
//		if ( g_timescale->value <= 1.0f )
		{	// NicJK campaign: every player's client plays it (cgame/cg_camera.c)
			trap->SendServerCommand( -1, va( "njkvid \"%s\" %i %i", (char *)data, campaignVideoFadeIn, campaignVideoFadeOut ) );
		}
		break;

	case SET_VIDEO_FADE_IN:	// NicJK campaign: SP's cl_VidFadeUp, for the next video
		campaignVideoFadeIn = !Q_stricmp( "true", (char *)data ) ? 1 : 0;
		break;

	case SET_VIDEO_FADE_OUT:	// SP's cl_VidFadeDown
		campaignVideoFadeOut = !Q_stricmp( "true", (char *)data ) ? 1 : 0;
		break;
	case SET_REMOVE_TARGET:
		Q3_SetRemoveTarget( entID, (const char *) data );
		break;

	case SET_LOADGAME:
		// NicJK campaign: SP loads a savegame ("load <name>"); MP has none - the level starts again (g_campaign.c)
		G_CampaignRestartLevel();
		break;

	case SET_MENU_SCREEN:
		//UI_SetActiveMenu( (const char *) data );
		break;

	// NicJK campaign: SP's objectives are the level's, shared by every player (g_campaign.c, CS_CAMPAIGN_UI)
	case SET_OBJECTIVE_SHOW:
		G_CampaignObjectiveUpdated();	// SP: missionInfo_Updated (flashing text), cg_updatedDataPadObjective
		G_CampaignSetObjective((const char *) data ,CAMPAIGN_SET_OBJ_SHOW);
		G_CampaignSetObjective((const char *) data ,CAMPAIGN_SET_OBJ_PENDING);
		break;
	case SET_OBJECTIVE_HIDE:
		G_CampaignSetObjective((const char *) data ,CAMPAIGN_SET_OBJ_HIDE);
		break;
	case SET_OBJECTIVE_SUCCEEDED:
		G_CampaignObjectiveUpdated();	// SP: missionInfo_Updated (flashing text), cg_updatedDataPadObjective
		G_CampaignSetObjective((const char *) data ,CAMPAIGN_SET_OBJ_SUCCEEDED);
		break;
	case SET_OBJECTIVE_SUCCEEDED_NO_UPDATE:
		G_CampaignSetObjective((const char *) data ,CAMPAIGN_SET_OBJ_SUCCEEDED);
		break;
	case SET_OBJECTIVE_FAILED:
		G_CampaignSetObjective((const char *) data ,CAMPAIGN_SET_OBJ_FAILED);
		break;

	case SET_OBJECTIVE_CLEARALL:
		G_CampaignObjectiveClearAll();
		break;

	case SET_MISSIONFAILED:
		G_CampaignMissionFailed((const char *) data);	// every player sees it; the level then starts again
		break;

	case SET_MISSIONSTATUSTEXT:
		G_CampaignSetStatusText((const char *) data);
		break;

	case SET_MISSIONSTATUSTIME:
		G_CampaignSetStatusTime( atoi((char *) data) );	// SP: cg.missionStatusDeadTime = level.time + int_data
		break;

	case SET_CLOSINGCREDITS:
		G_CampaignClosingCredits();	// SP: cg_endcredits 1 - every player's client rolls the credits
		break;

	case SET_SKILL:
//		//can never be set
		break;

	case SET_FULLNAME:
		Q3_SetFullName( entID, (char *) data );
		break;

	case SET_DISABLE_SHADER_ANIM:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetDisableShaderAnims( entID, qtrue);
		}
		else
		{
			Q3_SetDisableShaderAnims( entID, qfalse);
		}
		break;

	case SET_SHADER_ANIM:
		if(!Q_stricmp("true", ((char *)data)))
		{
			Q3_SetShaderAnim( entID, qtrue);
		}
		else
		{
			Q3_SetShaderAnim( entID, qfalse);
		}
		break;

	case SET_MUSIC_STATE:
		Q3_SetMusicState( (char *) data );
		break;

	case SET_CLEAN_DAMAGING_ENTS:
		Q3_SetCleanDamagingEnts();
		break;

	case SET_HUD:
		// NicJK campaign: SP sets cg_drawHUD - here every player's HUD (CS_CAMPAIGN_UI)
		G_CampaignSetHUD( !Q_stricmp( "true", (char *)data ) ? qtrue : qfalse );
		break;

	case SET_FORCE_HEAL_LEVEL:
	case SET_FORCE_JUMP_LEVEL:
	case SET_FORCE_SPEED_LEVEL:
	case SET_FORCE_PUSH_LEVEL:
	case SET_FORCE_PULL_LEVEL:
	case SET_FORCE_MINDTRICK_LEVEL:
	case SET_FORCE_GRIP_LEVEL:
	case SET_FORCE_LIGHTNING_LEVEL:
	case SET_SABER_THROW:
	case SET_SABER_DEFENSE:
	case SET_SABER_OFFENSE:
	case SET_FORCE_RAGE_LEVEL:
	case SET_FORCE_PROTECT_LEVEL:
	case SET_FORCE_ABSORB_LEVEL:
	case SET_FORCE_DRAIN_LEVEL:
	case SET_FORCE_SIGHT_LEVEL:
		{//NicJK: an explicit map - MP's force power order is not SP's (toSet-SET_FORCE_HEAL_LEVEL gave SABER_THROW ->
		 //FP_RAGE, SABER_DEFENSE -> FP_PROTECT, SABER_OFFENSE -> FP_ABSORB)
			int fp = -1;
			switch ( toSet )
			{
			case SET_FORCE_HEAL_LEVEL:		fp = FP_HEAL;				break;
			case SET_FORCE_JUMP_LEVEL:		fp = FP_LEVITATION;			break;
			case SET_FORCE_SPEED_LEVEL:		fp = FP_SPEED;				break;
			case SET_FORCE_PUSH_LEVEL:		fp = FP_PUSH;				break;
			case SET_FORCE_PULL_LEVEL:		fp = FP_PULL;				break;
			case SET_FORCE_MINDTRICK_LEVEL:	fp = FP_TELEPATHY;			break;
			case SET_FORCE_GRIP_LEVEL:		fp = FP_GRIP;				break;
			case SET_FORCE_LIGHTNING_LEVEL:	fp = FP_LIGHTNING;			break;
			case SET_SABER_THROW:			fp = FP_SABERTHROW;			break;
			case SET_SABER_DEFENSE:			fp = FP_SABER_DEFENSE;		break;
			case SET_SABER_OFFENSE:			fp = FP_SABER_OFFENSE;		break;
			case SET_FORCE_RAGE_LEVEL:		fp = FP_RAGE;				break;
			case SET_FORCE_PROTECT_LEVEL:	fp = FP_PROTECT;			break;
			case SET_FORCE_ABSORB_LEVEL:	fp = FP_ABSORB;				break;
			case SET_FORCE_DRAIN_LEVEL:		fp = FP_DRAIN;				break;
			case SET_FORCE_SIGHT_LEVEL:		fp = FP_SEE;				break;
			default: break;
			}
			int_data = atoi((char *) data);
			if ( fp >= 0 )
				Q3_SetForcePowerLevel( entID, fp, int_data );
		}
		break;

	// NicJK campaign: SP's sets from here to SET_SKIN
	case SET_SABER1:
	case SET_SABER2:
		Q3_SetSaber( entID, toSet-SET_SABER1, (char *)data );
		break;

	case SET_PLAYERMODEL:
		G_DebugPrint( WL_WARNING, "SET_PLAYERMODEL: campaign UI step pending (%s)\n", data );
		break;

	case SET_VEHICLE:
		// SP: Use( entID, data ) - uses the target named so (the vehicle's own preconditions still apply)
		if ( data[0] )
		{
			G_ScriptUseTargets( ent, data );
		}
		break;

	case SET_SECURITY_KEY:
		G_CampaignSecurityKey( ent, data, qfalse );
		break;

	case SET_SABER1_COLOR1:
	case SET_SABER1_COLOR2:
		Q3_SetSaberColor( entID, 0, toSet-SET_SABER1_COLOR1, (char *)data );
		break;
	case SET_SABER2_COLOR1:
	case SET_SABER2_COLOR2:
		Q3_SetSaberColor( entID, 1, toSet-SET_SABER2_COLOR1, (char *)data );
		break;
	case SET_DISMEMBER_LIMB:
		Q3_DismemberLimb( entID, (char *)data );
		break;
	case SET_NO_PVS_CULL:
		Q3_SetBroadcast( entID, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	// Set a Saboteur to cloak (true) or un-cloak (false).
	case SET_CLOAK:
		Q3_SetCloak( entID, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_HEAL:
		Q3_SetForcePower( entID, FP_HEAL, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_SPEED:
		Q3_SetForcePower( entID, FP_SPEED, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_PUSH:
		Q3_SetForcePower( entID, FP_PUSH, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_PUSH_FAKE:
		Q3_SetForcePushFake( entID );
		break;
	case SET_FORCE_PULL:
		Q3_SetForcePower( entID, FP_PULL, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_MIND_TRICK:
		Q3_SetForcePower( entID, FP_TELEPATHY, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_GRIP:
		Q3_SetForcePower( entID, FP_GRIP, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_LIGHTNING:
		Q3_SetForcePower( entID, FP_LIGHTNING, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_SABERTHROW:
		Q3_SetForcePower( entID, FP_SABERTHROW, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_RAGE:
		Q3_SetForcePower( entID, FP_RAGE, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_PROTECT:
		Q3_SetForcePower( entID, FP_PROTECT, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_ABSORB:
		Q3_SetForcePower( entID, FP_ABSORB, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;
	case SET_FORCE_DRAIN:
		Q3_SetForcePower( entID, FP_DRAIN, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		break;

	case SET_WINTER_GEAR:
		// SP swaps the player's torso / legs to the "torso_g1" / "lower_e1" winter skins of its character
		G_DebugPrint( WL_WARNING, "SET_WINTER_GEAR: campaign UI step pending\n" );
		break;

	case SET_NO_ANGLES:
		// SP's FL_NO_ANGLES is read by SP's cgame (no bone angle overrides); MP's entity flags never reach the client
		G_DebugPrint( WL_WARNING, "SET_NO_ANGLES: campaign cgame step pending\n" );
		break;

	case SET_SKIN:
		Q3_SetSkin( entID, (char *)data );
		break;

	case SET_OBJECTIVE_LIGHTSIDE:
		// NicJK campaign: SP has no set for it (a value to get; set LIGHTSIDE_OBJ with SET_OBJECTIVE_*) - a plain
		// script variable, as SP's default
		trap->ICARUS_SetVar( taskID, entID, type_name, data );
		break;

	case SET_DISTSQRD_TO_PLAYER:
		// SP: a value to get only (Q3_GetFloat); setting it is a plain script variable
		trap->ICARUS_SetVar( taskID, entID, type_name, data );
		break;

	default:
		//G_DebugPrint( WL_ERROR, "Q3_Set: '%s' is not a valid set field\n", type_name );
		trap->ICARUS_SetVar( taskID, entID, type_name, data );
		G_CampaignPrisonerObjCheck( type_name, (const char *)data );	// NicJK campaign: SP's PrisonerObjCheck
		break;
	}

	return qtrue;
}
