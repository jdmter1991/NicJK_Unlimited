/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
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

// g_camera.c -- NicJK campaign: the SP script camera (SP's cg_camera.cpp), run by the server for every player.
//
// The map scripts drive one camera, as in SP: move, pan, roll, zoom, follow a camera group, track a path_corner chain,
// distance, ROFF paths with their cut / fov notetracks, fades and shakes. The game runs it each server frame and puts
// the result on one broadcast entity (CS_CAMPAIGN_CAMERA names it); cgame/cg_camera.c draws the view from it, with the
// cinematic bars, the fade and the shake, interpolating between snapshots. The engine merges what the camera sees into
// every snapshot (SVF_PORTAL on a broadcast entity). While the camera is on, the players are frozen and can't be hit by
// what they walk into (SP's player had no contents in a cinematic); the use button skips the cinematic (its skip script).

#include "g_local.h"
#include "bg_campaign.h"

#define MAX_CAMERA_GROUP_SUBJECTS	16
#define MAX_ACCEL_PER_FRAME			10.0f
#define MAX_SHAKE_INTENSITY			16.0f
#define	CAMERA_DEFAULT_FOV			90.0f

#define CAMERA_MOVING		0x00000001
#define CAMERA_PANNING		0x00000002
#define CAMERA_ZOOMING		0x00000004
#define	CAMERA_FADING		0x00000010
#define	CAMERA_FOLLOWING	0x00000020
#define	CAMERA_TRACKING		0x00000040
#define CAMERA_ROFFING		0x00000080
#define CAMERA_CUT			0x00000200
#define CAMERA_ACCEL		0x00000400

typedef struct campaignCamera_s {
	vec3_t	origin, angles, origin2, angles2;
	float	move_duration, move_time;
	float	FOV, FOV2, FOV_duration, FOV_time, FOV_vel, FOV_acc;
	float	pan_time, pan_duration;
	char	cameraGroup[MAX_QPATH];
	float	cameraGroupZOfs;
	char	cameraGroupTag[MAX_QPATH];
	vec3_t	subjectPos;
	float	subjectSpeed, followSpeed;
	qboolean followInitLerp, hasFollowPoint;
	float	distance;
	qboolean distanceInitLerp;
	int		trackEntNum;
	vec3_t	trackToOrg, moveDir;
	float	speed, initSpeed;
	qboolean trackInitLerp;
	int		nextTrackEntUpdateTime;
	vec4_t	fade_source, fade_dest;
	float	fade_time, fade_duration;
	int		info_state;
	float	shake_intensity;
	int		shake_duration, shake_start;
	int		roff;			// index + 1 into camRoffs
	int		roff_frame, next_roff_time;
	int		bar_time;
	// what the camera shows this frame (SP's cg.refdef)
	vec3_t	viewOrg, viewAngles;
	float	viewFOV;
	int		cuts;			// counts the cuts, so clients don't interpolate across one
} campaignCamera_t;

static campaignCamera_t	cam;
static int				cinematicScriptStart;
qboolean				g_inCamera;		// SP's in_camera
static gentity_t		*camEnt;

/*
-------------------------
ROFF files for camera paths (SP's g_roff.cpp loader)
-------------------------
*/
#define MAX_CAMERA_ROFFS	32

typedef struct camRoffFrame_s {
	vec3_t	origin_delta, rotate_delta;
	int		mStartNote, mNumNotes;
} camRoffFrame_t;

typedef struct camRoff_s {
	char			name[MAX_QPATH];
	int				type, frames, mFrameTime, numNotes;
	camRoffFrame_t	*data;
	char			**notes;
} camRoff_t;

static camRoff_t	camRoffs[MAX_CAMERA_ROFFS];
static int			numCamRoffs;

static int Cam_LoadRoff( const char *name )
{
	char			path[MAX_QPATH + 12];
	qboolean		scriptPath;
	fileHandle_t	f;
	int				len, i, version, count;
	byte			*buf;
	camRoff_t		*r;

	for ( i = 0; i < numCamRoffs; i++ )
	{
		if ( !Q_stricmp( camRoffs[i].name, name ) )
			return i + 1;
	}
	if ( numCamRoffs >= MAX_CAMERA_ROFFS )
	{
		Com_Printf( S_COLOR_RED"ROFF camera playback failed: too many camera ROFFs\n" );
		return 0;
	}
	// SP G_LoadRoff resolves map subdirectories relative to scripts/.
	// Preserve already qualified names and legacy root-relative paths.
	scriptPath = !Q_stricmpn( name, "scripts/", 8 ) || !Q_stricmpn( name, "scripts\\", 8 );
	Com_sprintf( path, sizeof( path ), "%s%s", scriptPath ? "" : "scripts/", name );
	if ( !strchr( COM_SkipPath( path ), '.' ) )
		Q_strcat( path, sizeof( path ), ".rof" );

	f = 0;
	len = trap->FS_Open( path, &f, FS_READ );
	if ( (len <= 0 || !f) && !scriptPath && (strchr( name, '/' ) || strchr( name, '\\' )) )
	{
		if ( f )
			trap->FS_Close( f );
		f = 0;
		len = trap->FS_Open( path + 8, &f, FS_READ );
	}
	if ( len <= 0 || !f )
	{
		if ( f )
			trap->FS_Close( f );
		Com_Printf( S_COLOR_RED"ROFF camera playback failed: %s not found\n", path );
		return 0;
	}
	buf = (byte *)G_Alloc( len + 1 );
	if ( !buf )
	{
		trap->FS_Close( f );
		return 0;
	}
	trap->FS_Read( buf, len, f );
	trap->FS_Close( f );
	buf[len] = 0;

	if ( len < 12 || Q_strncmp( (char *)buf, "ROFF", 4 ) )
	{
		Com_Printf( S_COLOR_RED"ROFF camera playback failed: %s is not a ROFF\n", path );
		return 0;
	}
	r = &camRoffs[numCamRoffs];
	memset( r, 0, sizeof( *r ) );
	Q_strncpyz( r->name, name, sizeof( r->name ) );
	version = LittleLong( *(int *)( buf + 4 ) );
	if ( version == 1 )
	{	// old school: the count is a float, 100 ms frames, no notes
		const float *in;
		count = (int)LittleFloat( *(float *)( buf + 8 ) );
		if ( count <= 0 || 12 + count * 24 > len )
			return 0;
		r->type = 1;
		r->mFrameTime = 100;
		r->data = (camRoffFrame_t *)G_Alloc( count * sizeof( camRoffFrame_t ) );
		in = (const float *)( buf + 12 );
		for ( i = 0; i < count; i++, in += 6 )
		{
			r->data[i].origin_delta[0] = LittleFloat( in[0] );
			r->data[i].origin_delta[1] = LittleFloat( in[1] );
			r->data[i].origin_delta[2] = LittleFloat( in[2] );
			r->data[i].rotate_delta[0] = LittleFloat( in[3] );
			r->data[i].rotate_delta[1] = LittleFloat( in[4] );
			r->data[i].rotate_delta[2] = LittleFloat( in[5] );
			r->data[i].mStartNote = -1;
		}
	}
	else if ( version == 2 )
	{
		const byte *p;
		count = LittleLong( *(int *)( buf + 8 ) );
		if ( count <= 0 || len < 20 || 20 + count * 32 > len )
			return 0;
		r->type = 2;
		r->mFrameTime = LittleLong( *(int *)( buf + 12 ) );
		r->numNotes = LittleLong( *(int *)( buf + 16 ) );
		if ( r->mFrameTime < 50 )
		{
			Com_Printf( S_COLOR_RED"Error: \"%s\" has an invalid ROFF framerate (%d < 50)\n", path, r->mFrameTime );
			r->mFrameTime = 50;
		}
		r->data = (camRoffFrame_t *)G_Alloc( count * sizeof( camRoffFrame_t ) );
		p = buf + 20;
		for ( i = 0; i < count; i++, p += 32 )
		{
			const float *fl = (const float *)p;
			r->data[i].origin_delta[0] = LittleFloat( fl[0] );
			r->data[i].origin_delta[1] = LittleFloat( fl[1] );
			r->data[i].origin_delta[2] = LittleFloat( fl[2] );
			r->data[i].rotate_delta[0] = LittleFloat( fl[3] );
			r->data[i].rotate_delta[1] = LittleFloat( fl[4] );
			r->data[i].rotate_delta[2] = LittleFloat( fl[5] );
			r->data[i].mStartNote = LittleLong( *(int *)( p + 24 ) );
			r->data[i].mNumNotes = LittleLong( *(int *)( p + 28 ) );
		}
		if ( r->numNotes > 0 )
		{	// the notes follow the frames: null terminated strings (the buffer stays, they point into it)
			char *s = (char *)p;
			r->notes = (char **)G_Alloc( r->numNotes * sizeof( char * ) );
			for ( i = 0; i < r->numNotes; i++ )
			{
				if ( s >= (char *)buf + len )
				{
					r->numNotes = i;
					break;
				}
				r->notes[i] = s;
				s += strlen( s ) + 1;
			}
		}
	}
	else
	{
		Com_Printf( S_COLOR_RED"ROFF camera playback failed: %s has ROFF version %d\n", path, version );
		return 0;
	}
	r->frames = count;
	return ++numCamRoffs;
}

/*
-------------------------
The camera entity
-------------------------
*/
static void Cam_EnsureEntity( void )
{
	if ( camEnt && camEnt->inuse && camEnt->classname && !strcmp( camEnt->classname, "campaign_camera" ) )
		return;
	camEnt = G_Spawn( qtrue );
	camEnt->classname = "campaign_camera";
	camEnt->s.eType = ET_INVISIBLE;
	camEnt->r.svFlags |= SVF_BROADCAST;
	camEnt->r.contents = 0;
	camEnt->s.pos.trType = TR_INTERPOLATE;
	camEnt->s.apos.trType = TR_INTERPOLATE;
	VectorCopy( cam.viewOrg, camEnt->s.origin );
	G_SetOrigin( camEnt, cam.viewOrg );
	camEnt->s.pos.trType = TR_INTERPOLATE;
	trap->LinkEntity( (sharedEntity_t *)camEnt );
	trap->SetConfigstring( CS_CAMPAIGN_CAMERA, va( "%i", camEnt->s.number ) );
}

static void Cam_Cut( void )
{
	cam.cuts++;
}

/*
-------------------------
Script commands (SP's CGCam_*)
-------------------------
*/
static void Cam_FollowDisable( void )
{
	cam.info_state &= ~CAMERA_FOLLOWING;
	cam.cameraGroup[0] = 0;
	cam.cameraGroupZOfs = 0;
	cam.cameraGroupTag[0] = 0;
}

static void Cam_TrackDisable( void )
{
	cam.info_state &= ~CAMERA_TRACKING;
	cam.trackEntNum = ENTITYNUM_WORLD;
}

static void Cam_DistanceDisable( void )
{
	cam.distance = 0;
}

static void Cam_StopRoff( void )
{
	cam.info_state &= ~( CAMERA_ROFFING | CAMERA_MOVING );
}

// SP stamps camera commands with cg.time. Before the first rendered
// snapshot this is zero, while the game has already run its map startup.
// Anchor that single window to the first campaign player. A later spawn,
// a change of script player or a co-op join must not reopen it.
static int firstCameraPlayerTime;
static int cameraRainShake;

static void Cam_RecordPlayerStart( void )
{
	int player;
	if ( firstCameraPlayerTime >= 0 )
		return;
	// A trigger touched by ClientSpawn can enable the camera even before
	// G_CampaignUpdateScriptPlayer assigns the player script name.
	for ( player = 0; player < level.maxclients; player++ )
	{
		const gentity_t *ent = &g_entities[player];
		if ( ent->inuse && ent->client && ent->client->pers.connected == CON_CONNECTED &&
			ent->client->sess.sessionTeam != TEAM_SPECTATOR )
		{
			firstCameraPlayerTime = ent->client->pers.enterTime;
			break;
		}
	}
}

extern qboolean G_CampaignIsAcademy( void );

static int Cam_ScriptTime( void )
{
	// JA SV_SpawnServer starts at 1000 and runs five 100 ms frames.
	// The reference joins at 1700 on a map change, 1900 in a new
	// session. Its first rendered frame follows four 50 ms ticks later.
	const int tick = 50;
	const int spJoin = 1000 + 5 * 100 + ( level.newSession ? 400 : 200 );
	int elapsed, spElapsed;

	Cam_RecordPlayerStart();
	if ( firstCameraPlayerTime < 0 || G_CampaignSkippingCinematic() )
		return level.time;
	elapsed = level.time - firstCameraPlayerTime;
	if ( elapsed < 0 || elapsed >= 4 * tick )
		return level.time;
	// A deferred runner enters on the next SP script tick. A command
	// executed in ClientSpawn itself has no delay.
	spElapsed = elapsed ? ( elapsed / tick + 1 ) * tick : 0;
	return level.time - ( spJoin + spElapsed );
}

// SP times blends from the last rendered frame, including the first
// move of a camera enabled during play. Preserve the map startup clock
// until the player has a rendered frame. A path launched after ENABLE
// starts on the same render clock as other camera motion.
static int Cam_BlendTime( void )
{
	const int commandTime = Cam_ScriptTime();
	const int spTick = 50;
	// OpenJK's CL_SetCGameTime marks a snapshot extrapolated within 5 ms
	// of its server time. CL_AdjustTimeDelta then backs off 2 ms or
	// advances 1 ms. At steady state the previous render is one tick
	// behind, plus a 5..7 ms interpolation delay. Use its midpoint for
	// the shared camera, independent of individual clients' frame rates.
	const int spInterpolation = 6;
	if ( commandTime == level.time && g_inCamera &&
		firstCameraPlayerTime >= 0 && level.time - firstCameraPlayerTime >= 4 * spTick &&
		!G_CampaignSkippingCinematic() )
		return level.time - spTick - ( G_CampaignIsAcademy() ? spInterpolation : 0 );
	return commandTime;
}

static void Cam_Enable( void )
{
	int i;
	const int commandTime = Cam_ScriptTime();

	// ICARUS traces use session time. Anchor the corresponding map tick
	// so multi-map QA can compare them with local animation samples.
	if ( trap->Cvar_VariableIntegerValue( "g_ICARUSDebug" ) >= 5 )
		Com_Printf( "CAMPCLOCK map=%d\nCAMPENTRY start=%d entered=%d previous=%d lead=%d\n", level.time, level.startTime,
			firstCameraPlayerTime, level.previousTime, level.time - commandTime );
	cam.bar_time = commandTime;
	cam.FOV = CAMERA_DEFAULT_FOV;
	cam.FOV2 = CAMERA_DEFAULT_FOV;
	cam.next_roff_time = 0;
	// Like JA CGCam_Enable, retain the script camera transform (zero
	// on map entry). MOVE can set position without a matching PAN.
	// The player's independent view direction must not aim that shot.
	if ( !g_inCamera )
		cinematicScriptStart = level.time;
	g_inCamera = qtrue;
	Cam_Cut();
	Cam_EnsureEntity();

	for ( i = 0; i < level.maxclients; i++ )
	{	// the players are not allowed to do anything
		gentity_t *ent = &g_entities[i];
		int p;
		if ( !ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED || ent->client->sess.sessionTeam == TEAM_SPECTATOR )
			continue;
		VectorClear( ent->client->ps.velocity );
		ent->r.contents = 0;
		ent->client->ps.zoomMode = 0;
		for ( p = 0; p < NUM_FORCE_POWERS; p++ )
		{	// deactivate any active force powers
			if ( ent->client->ps.fd.forcePowersActive & ( 1 << p ) )
				WP_ForcePowerStop( ent, (forcePowers_t)p );
			ent->client->ps.fd.forcePowerDuration[p] = 0;
		}
	}
}

void G_CampaignCameraStopSkip( void );

static void Cam_Disable( void )
{
	int i;

	g_inCamera = qfalse;
	cam.bar_time = level.time;
	for ( i = 0; i < level.maxclients; i++ )
	{
		gentity_t *ent = &g_entities[i];
		if ( !ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED || ent->client->sess.sessionTeam == TEAM_SPECTATOR )
			continue;
		if ( ent->health > 0 )
			ent->r.contents = CONTENTS_BODY;
	}
	trap->SendServerCommand( -1, "cts" );	// the cinematic's caption text stops
	G_CampaignCameraStopSkip();				// we're skipping the cinematic and it's over now
	Cam_Cut();
}

static void Cam_SetPosition( vec3_t org )
{
	VectorCopy( org, cam.origin );
	VectorCopy( cam.origin, cam.viewOrg );
	Cam_Cut();
}

static void Cam_Move( vec3_t dest, float duration )
{
	if ( cam.info_state & CAMERA_ROFFING )
		cam.info_state &= ~CAMERA_ROFFING;
	Cam_TrackDisable();
	Cam_DistanceDisable();
	if ( !duration )
	{
		cam.info_state &= ~CAMERA_MOVING;
		Cam_SetPosition( dest );
		return;
	}
	cam.info_state |= CAMERA_MOVING;
	VectorCopy( dest, cam.origin2 );
	cam.move_duration = duration;
	cam.move_time = Cam_BlendTime();
}

static void Cam_SetAngles( vec3_t ang )
{
	VectorCopy( ang, cam.angles );
	VectorCopy( cam.angles, cam.viewAngles );
	Cam_Cut();
}

static void Cam_Pan( vec3_t dest, vec3_t panDirection, float duration )
{
	int		i;
	float	delta1, delta2;

	Cam_FollowDisable();
	Cam_DistanceDisable();
	if ( !duration )
	{
		Cam_SetAngles( dest );
		cam.info_state &= ~CAMERA_PANNING;
		return;
	}
	for ( i = 0; i < 3; i++ )
	{
		dest[i] = AngleNormalize360( dest[i] );
		delta1 = dest[i] - AngleNormalize360( cam.angles[i] );
		if ( delta1 < 0 )
			delta2 = delta1 + 360;
		else
			delta2 = delta1 - 360;
		if ( !panDirection[i] )
		{	// didn't specify a direction, pick shortest
			if ( Q_fabs( delta1 ) < Q_fabs( delta2 ) )
				cam.angles2[i] = delta1;
			else
				cam.angles2[i] = delta2;
		}
		else if ( panDirection[i] < 0 )
		{
			if ( delta1 < 0 )
				cam.angles2[i] = delta1;
			else if ( delta1 > 0 )
				cam.angles2[i] = delta2;
			else
				cam.angles2[i] = 0;
		}
		else
		{
			if ( delta1 > 0 )
				cam.angles2[i] = delta1;
			else if ( delta1 < 0 )
				cam.angles2[i] = delta2;
			else
				cam.angles2[i] = 0;
		}
	}
	cam.info_state |= CAMERA_PANNING;
	cam.pan_duration = duration;
	cam.pan_time = Cam_BlendTime();
}

static void Cam_Roll( float dest, float duration )
{
	if ( !duration )
	{
		cam.angles[2] = dest;
		return;
	}
	// FIXME/NOTE (SP): this will override current panning!!!
	cam.info_state |= CAMERA_PANNING;
	VectorCopy( cam.angles, cam.angles2 );
	cam.angles2[2] = AngleDelta( dest, cam.angles[2] );
	cam.pan_duration = duration;
	cam.pan_time = level.time;
}

static void Cam_SetFov( float fov )
{
	// JA CGCam_SetFOV changes the source of a running zoom. At the
	// exact endpoint the next camera update still renders the zoom
	// target, just as CGCam_Update does. A later cut takes effect at once.
	if ( ( cam.info_state & CAMERA_ZOOMING ) && level.time <= cam.FOV_time + cam.FOV_duration )
	{
		cam.FOV = fov;
		return;
	}
	cam.info_state &= ~( CAMERA_ZOOMING | CAMERA_ACCEL );
	cam.FOV = cam.FOV2 = cam.viewFOV = fov;
}

static void Cam_Zoom( float FOV, float duration )
{
	if ( !duration )
	{
		Cam_SetFov( FOV );
		return;
	}
	cam.info_state &= ~CAMERA_ACCEL;
	cam.info_state |= CAMERA_ZOOMING;
	cam.FOV_time = Cam_BlendTime();
	cam.FOV2 = FOV;
	cam.FOV_duration = duration;
}

static void Cam_Zoom2( float FOV, float FOV2, float duration )
{
	if ( !duration )
	{
		Cam_SetFov( FOV2 );
		return;
	}
	cam.info_state &= ~CAMERA_ACCEL;
	cam.info_state |= CAMERA_ZOOMING;
	cam.FOV_time = level.time;
	cam.FOV = FOV;
	cam.FOV2 = FOV2;
	cam.FOV_duration = duration;
}

static void Cam_ZoomAccel( float initialFOV, float fovVelocity, float fovAccel, float duration )
{
	if ( !duration )
		return;
	cam.info_state &= ~CAMERA_ZOOMING;
	cam.info_state |= CAMERA_ACCEL;
	cam.FOV_time = level.time;
	cam.FOV2 = initialFOV;
	cam.FOV_vel = fovVelocity;
	cam.FOV_acc = fovAccel;
	cam.FOV_duration = duration;
}

static void Cam_Fade( vec4_t source, vec4_t dest, float duration )
{
	if ( !duration )
	{	// instant
		cam.info_state &= ~CAMERA_FADING;
		cam.fade_duration = 0;
		VectorCopy4( dest, cam.fade_source );
		VectorCopy4( dest, cam.fade_dest );
		cam.fade_time = Cam_ScriptTime();
		Cam_EnsureEntity();
		return;
	}
	VectorCopy4( source, cam.fade_source );
	VectorCopy4( dest, cam.fade_dest );
	cam.fade_duration = duration;
	cam.fade_time = Cam_BlendTime();
	cam.info_state |= CAMERA_FADING;
	Cam_EnsureEntity();
}

static void Cam_Follow( const char *cameraGroup, float speed, float initLerp )
{
	Cam_FollowDisable();
	if ( !cameraGroup || !cameraGroup[0] || !Q_stricmp( "none", cameraGroup ) || !Q_stricmp( "NULL", cameraGroup ) )
		return;	// turn off all aiming
	cam.info_state |= CAMERA_FOLLOWING;
	cam.info_state &= ~CAMERA_PANNING;
	Q_strncpyz( cam.cameraGroup, cameraGroup, sizeof( cam.cameraGroup ) );
	cam.followSpeed = speed ? speed : 100.0f;
	cam.followInitLerp = initLerp ? qtrue : qfalse;
}

static void Cam_Track( const char *trackName, float speed, float initLerp )
{
	gentity_t *trackEnt;

	Cam_TrackDisable();
	if ( !Q_stricmp( "none", trackName ) )
		return;	// turn off tracking
	trackEnt = G_Find( NULL, FOFS( targetname ), trackName );
	if ( !trackEnt )
	{
		Com_Printf( S_COLOR_RED"ERROR: %s camera track target not found\n", trackName );
		return;
	}
	cam.info_state |= CAMERA_TRACKING;
	cam.info_state &= ~CAMERA_MOVING;
	cam.trackEntNum = trackEnt->s.number;
	cam.initSpeed = speed / 10.0f;
	cam.speed = speed;
	cam.nextTrackEntUpdateTime = level.time;
	cam.trackInitLerp = initLerp ? qtrue : qfalse;
	VectorSubtract( trackEnt->r.currentOrigin, cam.origin, cam.moveDir );
	if ( !cam.trackInitLerp )
	{	// want to snap to first position
		VectorCopy( trackEnt->r.currentOrigin, cam.origin );
		Cam_Cut();
		if ( trackEnt->target && trackEnt->target[0] )
		{
			gentity_t *newTrackEnt = G_Find( NULL, FOFS( targetname ), trackEnt->target );
			if ( newTrackEnt )
				VectorSubtract( newTrackEnt->r.currentOrigin, cam.origin, cam.moveDir );
		}
	}
	VectorNormalize( cam.moveDir );
}

static void Cam_Distance( float distance, float initLerp )
{
	cam.distance = distance;
	cam.distanceInitLerp = initLerp ? qtrue : qfalse;
}

static void Cam_Shake( float intensity, int duration )
{
	if ( intensity > MAX_SHAKE_INTENSITY )
		intensity = MAX_SHAKE_INTENSITY;
	cam.shake_intensity = intensity;
	cam.shake_duration = duration;
	cam.shake_start = Cam_ScriptTime();
	Cam_EnsureEntity();
}

// CGCam_Roff schedules from the previous render but starts interpolation
// on the frame that consumes the delta. During map entry CL_AdjustTimeDelta
// backs off 2 ms per frame. Until it has crossed its 5 ms threshold the
// next 50 ms ROFF sample is not yet due on that first render.
static int Cam_RoffTime( int frameMsec )
{
	const int command = Cam_ScriptTime();
	const int tick = 50;
	const int interpolation = 6;
	if ( !G_CampaignIsAcademy() || command != level.time || firstCameraPlayerTime < 0 ||
		G_CampaignSkippingCinematic() )
		return command;
	if ( frameMsec == tick )
	{
		const int joinTicks = level.newSession ? 1 : 4;
		const int age = level.time - firstCameraPlayerTime;
		const int frame = age / tick + (age > 0) - joinTicks;
		if ( level.time == cinematicScriptStart || frame <= 4 )
			return command - interpolation;
	}
	return level.time > cinematicScriptStart ? Cam_BlendTime() : command;
}

static void Cam_StartRoff( const char *roff )
{
	Cam_FollowDisable();
	Cam_TrackDisable();
	cam.info_state |= CAMERA_MOVING | CAMERA_PANNING;
	cam.roff = Cam_LoadRoff( roff );
	if ( !cam.roff )
	{
		Com_Printf( S_COLOR_RED"ROFF camera playback failed\n" );
		return;
	}
	cam.info_state |= CAMERA_ROFFING;
	cam.roff_frame = 0;
	cam.next_roff_time = Cam_RoffTime( camRoffs[cam.roff - 1].mFrameTime );
}

/*
-------------------------
ROFF notetracks: cut, fov, fovzoom, fovaccel (SP's CG_RoffNotetrackCallback)
-------------------------
*/
static float Cam_NoteFloat( const char **s, qboolean *isNumber )
{
	char t[64];
	int d = 0;
	while ( **s == ' ' )
		( *s )++;
	while ( **s && !isspace( (unsigned char)**s ) && d < (int)sizeof( t ) - 1 )
		t[d++] = *( *s )++;
	t[d] = 0;
	if ( isNumber )
		*isNumber = ( d && ( isdigit( (unsigned char)t[0] ) || t[0] == '-' || t[0] == '.' ) ) ? qtrue : qfalse;
	return atof( t );
}

static void Cam_RoffNotetrack( const char *notetrack )
{
	char		type[256];
	const char	*args = NULL;
	int			i = 0;

	if ( !notetrack )
		return;
	while ( notetrack[i] && notetrack[i] != ' ' && i < (int)sizeof( type ) - 1 )
	{
		type[i] = notetrack[i];
		i++;
	}
	type[i] = 0;
	if ( notetrack[i] == ' ' )
		args = notetrack + i + 1;

	if ( !strcmp( type, "cut" ) )
	{
		cam.info_state |= CAMERA_CUT;
		Cam_Cut();
		if ( args )
			Cam_RoffNotetrack( args );
	}
	else if ( !strcmp( type, "fov" ) )
	{
		if ( args && isdigit( (unsigned char)args[0] ) )
			Cam_Zoom( atof( args ), 0 );
		else
			Com_Printf( "camera roff 'fov' notetrack missing fov argument\n" );
	}
	else if ( !strcmp( type, "fovzoom" ) )
	{	// fovzoom <begin fov or anything for the current one> <end fov> <time>
		qboolean	num;
		float		beginFOV, endFOV, fovTime;
		const char	*s = args;
		if ( !s )
			return;
		beginFOV = Cam_NoteFloat( &s, &num );
		if ( !num )
			beginFOV = cam.FOV;
		while ( *s == ' ' )
			s++;
		if ( !*s )
		{
			Com_Printf( "camera roff 'fovzoom' notetrack missing 'end fov' argument\n" );
			return;
		}
		endFOV = Cam_NoteFloat( &s, NULL );
		while ( *s == ' ' )
			s++;
		if ( !*s )
		{
			Com_Printf( "camera roff 'fovzoom' notetrack missing 'time' argument\n" );
			return;
		}
		fovTime = Cam_NoteFloat( &s, NULL );
		Cam_Zoom2( beginFOV, endFOV, fovTime );
	}
	else if ( !strcmp( type, "fovaccel" ) )
	{	// fovaccel <begin fov or anything for the current one> <velocity> <acceleration> <time>
		qboolean	num;
		float		beginFOV, fovDelta, fovDelta2, fovTime;
		const char	*s = args;
		if ( !s )
			return;
		beginFOV = Cam_NoteFloat( &s, &num );
		if ( !num )
			beginFOV = cam.FOV;
		fovDelta = Cam_NoteFloat( &s, NULL );
		fovDelta2 = Cam_NoteFloat( &s, NULL );
		fovTime = Cam_NoteFloat( &s, NULL );
		Cam_ZoomAccel( beginFOV, fovDelta, fovDelta2, fovTime );
	}
}

/*
-------------------------
Per frame (SP's CGCam_Update)
-------------------------
*/
// A ROFF can store a small turn across +/-180 as a nearly full revolution.
// A server snapshot between authored frames must use the short arc.
// Keep the raw endpoints for accumulation and the exact notes for cuts.
static float Cam_RoffDelta( float delta )
{
	if ( ( delta > 180.0f || delta < -180.0f ) && G_CampaignIsAcademy() )
	{
		delta = fmodf( delta, 360.0f );
		if ( delta > 180.0f )
			delta -= 360.0f;
		else if ( delta < -180.0f )
			delta += 360.0f;
	}
	return delta;
}

static void Cam_Roff( void )
{
	while ( cam.next_roff_time <= level.time )
	{
		camRoff_t		*roff;
		camRoffFrame_t	*data;
		vec3_t			org, ang;
		// A camera command can arrive between snapshots. Do not lose the
		// sub-frame remainder when advancing a frame of the path.
		const int frameTime = G_CampaignIsAcademy() ? cam.next_roff_time : level.time;

		if ( !cam.roff )
			return;
		roff = &camRoffs[cam.roff - 1];
		data = &roff->data[cam.roff_frame];
		VectorCopy( data->origin_delta, org );
		VectorCopy( data->rotate_delta, ang );
		if ( roff->type == 2 )
		{
			cam.info_state &= ~CAMERA_CUT;
			if ( ( data->mStartNote != -1 || data->mNumNotes ) && data->mStartNote >= 0 && data->mStartNote < roff->numNotes )
				Cam_RoffNotetrack( roff->notes[data->mStartNote] );
		}
		ang[ROLL] = -ang[ROLL];

		if ( cam.roff_frame )
		{
			if ( !( cam.info_state & CAMERA_FOLLOWING ) )
				VectorAdd( cam.angles, cam.angles2, cam.angles );
			VectorCopy( cam.origin2, cam.origin );
		}
		if ( !( cam.info_state & CAMERA_FOLLOWING ) )
		{
			VectorCopy( ang, cam.angles2 );
			cam.pan_time = frameTime;
			cam.pan_duration = roff->mFrameTime;
		}
		VectorAdd( cam.origin, org, cam.origin2 );
		cam.move_time = frameTime;
		cam.move_duration = roff->mFrameTime;

		if ( ++cam.roff_frame >= roff->frames )
		{
			Cam_StopRoff();
			return;
		}
		cam.next_roff_time += roff->mFrameTime;
	}
}

static void Cam_FollowUpdate( int frametime )
{
	vec3_t		center, dir, cameraAngles, vec, focus[MAX_CAMERA_GROUP_SUBJECTS];
	gentity_t	*from = NULL;
	int			num_subjects = 0, i;

	if ( !cam.cameraGroup[0] )
		return;
	while ( NULL != ( from = G_Find( from, FOFS( cameraGroup ), cam.cameraGroup ) ) )
	{
		qboolean focused = qfalse;

		if ( num_subjects >= MAX_CAMERA_GROUP_SUBJECTS )
		{
			Com_Printf( S_COLOR_RED"ERROR: Too many subjects in shot composition %s", cam.cameraGroup );
			break;
		}
		if ( from->client && cam.cameraGroupTag[0] && from->ghoul2 )
		{
			int newBolt = trap->G2API_AddBolt( from->ghoul2, 0, cam.cameraGroupTag );
			if ( newBolt != -1 )
			{
				mdxaBone_t	boltMatrix;
				vec3_t		fromAngles;
				VectorSet( fromAngles, 0, from->client->ps.viewangles[YAW], 0 );
				trap->G2API_GetBoltMatrix( from->ghoul2, 0, newBolt, &boltMatrix, fromAngles, from->r.currentOrigin, level.time, NULL, from->modelScale );
				BG_GiveMeVectorFromMatrix( &boltMatrix, ORIGIN, focus[num_subjects] );
				focused = qtrue;
			}
		}
		if ( !focused )
		{
			VectorCopy( from->r.currentOrigin, focus[num_subjects] );
			if ( from->client )
				focus[num_subjects][2] += from->client->ps.viewheight;	// track to their eyes
		}
		if ( cam.cameraGroupZOfs )
			focus[num_subjects][2] += cam.cameraGroupZOfs;
		num_subjects++;
	}
	if ( !num_subjects )
		return;	// bad cameragroup

	VectorCopy( focus[0], center );
	for ( i = 1; i < num_subjects; i++ )
		VectorAdd( focus[i], center, center );
	VectorScale( center, 1.0f / (float)num_subjects, center );

	VectorSubtract( cam.subjectPos, center, vec );
	cam.subjectSpeed = VectorLengthSquared( vec ) * 100.0f / ( frametime > 0 ? frametime : 1 );
	VectorCopy( center, cam.subjectPos );
	cam.hasFollowPoint = qtrue;
	VectorSubtract( center, cam.viewOrg, dir );	// the camera's last view origin (SP: cg.refdef.vieworg)
	vectoangles( dir, cameraAngles );

	if ( cam.followInitLerp )
	{	// lerping
		float frac = frametime / 100.0f * cam.followSpeed / 100.f;
		for ( i = 0; i < 3; i++ )
		{
			cameraAngles[i] = AngleNormalize180( cameraAngles[i] );
			cameraAngles[i] = AngleNormalize180( cam.angles[i] + frac * AngleNormalize180( cameraAngles[i] - cam.angles[i] ) );
			cameraAngles[i] = AngleNormalize180( cameraAngles[i] );
		}
	}
	else
	{	// snapping, should do this first time if follow_lerp_to_start_duration is zero
		cam.followInitLerp = qtrue;
		for ( i = 0; i < 3; i++ )
			cameraAngles[i] = AngleNormalize180( cameraAngles[i] );
		cam.subjectSpeed = 0;
		Cam_Cut();
	}
	VectorCopy( cameraAngles, cam.angles );
}

static void Cam_TrackEntUpdate( void )
{
	gentity_t	*trackEnt = NULL, *newTrackEnt = NULL;
	qboolean	reached = qfalse;

	if ( cam.trackEntNum >= 0 && cam.trackEntNum < ENTITYNUM_WORLD )
	{	// we're already heading to a path_corner
		vec3_t vec;
		trackEnt = &g_entities[cam.trackEntNum];
		VectorSubtract( trackEnt->r.currentOrigin, cam.origin, vec );
		if ( VectorLengthSquared( vec ) < 256 )	// 16 squared
		{
			G_UseTargets( trackEnt, trackEnt );
			reached = qtrue;
		}
	}
	if ( trackEnt && reached )
	{
		if ( trackEnt->target && trackEnt->target[0] )
		{	// find our next path_corner
			newTrackEnt = G_Find( NULL, FOFS( targetname ), trackEnt->target );
			if ( newTrackEnt )
			{
				if ( newTrackEnt->radius < 0 )
				{	// don't bother trying to maintain a radius
					cam.distance = 0;
					cam.speed = cam.initSpeed;
				}
				else if ( newTrackEnt->radius > 0 )
					cam.distance = newTrackEnt->radius;
				if ( newTrackEnt->speed < 0 )
					cam.speed = cam.initSpeed;	// go back to our default speed
				else if ( newTrackEnt->speed > 0 )
					cam.speed = newTrackEnt->speed / 10.0f;
			}
		}
		else
			Cam_TrackDisable();	// stop thinking if this is the last one
	}
	if ( newTrackEnt )
	{	// update will lerp this
		cam.info_state |= CAMERA_TRACKING;
		cam.trackEntNum = newTrackEnt->s.number;
		VectorCopy( newTrackEnt->r.currentOrigin, cam.trackToOrg );
	}
	cam.nextTrackEntUpdateTime = level.time + 100;
}

static void Cam_TrackUpdate( int frametime )
{
	vec3_t	goalVec, curVec, trackPos, vec;
	float	goalDist, dist;

	if ( cam.nextTrackEntUpdateTime <= level.time )
		Cam_TrackEntUpdate();

	VectorSubtract( cam.trackToOrg, cam.origin, goalVec );
	goalDist = VectorNormalize( goalVec );
	if ( goalDist > 100 )
		goalDist = 100;
	else if ( goalDist < 10 )
		goalDist = 10;

	if ( cam.distance && ( cam.info_state & CAMERA_FOLLOWING ) )
	{
		float adjust = 0.0f, desiredSpeed, dot;

		if ( !cam.distanceInitLerp )
		{
			VectorSubtract( cam.origin, cam.subjectPos, vec );
			VectorNormalize( vec );
			VectorMA( cam.subjectPos, cam.distance, vec, cam.origin );
			cam.distanceInitLerp = qtrue;	// snap
			Cam_Cut();
			return;
		}
		else if ( cam.subjectSpeed > 0.05f )
		{	// don't start moving until subject moves
			float max_allowed_accel;
			VectorSubtract( cam.subjectPos, cam.origin, vec );
			dist = VectorNormalize( vec );
			dot = DotProduct( goalVec, vec );
			if ( dist > cam.distance )
			{	// too far away
				if ( dot > 0 )
					adjust = ( dist - cam.distance );			// speed up
				else if ( dot < 0 )
					adjust = ( dist - cam.distance ) * -1.0f;	// slow down
			}
			else if ( dist < cam.distance )
			{	// too close
				if ( dot > 0 )
					adjust = ( cam.distance - dist ) * -1.0f;	// slow down
				else if ( dot < 0 )
					adjust = ( cam.distance - dist );			// speed up
			}
			desiredSpeed = adjust;
			max_allowed_accel = MAX_ACCEL_PER_FRAME * ( frametime / 100.0f );
			if ( !cam.subjectSpeed )
				cam.speed = desiredSpeed;	// full stop
			else if ( cam.speed - desiredSpeed > max_allowed_accel )
				cam.speed -= max_allowed_accel;	// new speed much slower, slow down at max accel
			else if ( desiredSpeed - cam.speed > max_allowed_accel )
				cam.speed += max_allowed_accel;	// new speed much faster, speed up at max accel
			else
				cam.speed = desiredSpeed;	// remember this speed
		}
	}

	VectorScale( goalVec, frametime / 100.0f, goalVec );
	VectorScale( cam.moveDir, ( 100.0f - frametime ) / 100.0f, curVec );
	VectorAdd( goalVec, curVec, cam.moveDir );
	VectorNormalize( cam.moveDir );
	VectorMA( cam.origin, cam.speed * frametime / 100.0f, cam.moveDir, trackPos );
	VectorCopy( trackPos, cam.origin );
}

static void Cam_Update( int frametime )
{
	int			i;
	qboolean	checkFollow = qfalse, checkTrack = qfalse;

	if ( cam.info_state & CAMERA_ROFFING )
		Cam_Roff();

	if ( cam.info_state & CAMERA_ACCEL )
	{
		float t = ( level.time - cam.FOV_time ) * 0.001f;
		if ( cam.FOV_time + cam.FOV_duration < level.time )
			cam.info_state &= ~CAMERA_ACCEL;
		else
		{
			float actualFOV_X = cam.FOV2 + cam.FOV_vel * t + 0.5f * cam.FOV_acc * t * t;
			if ( actualFOV_X < 1 )
				actualFOV_X = 1;
			else if ( actualFOV_X > 180 )
				actualFOV_X = 180;
			cam.FOV = actualFOV_X;
		}
		cam.viewFOV = cam.FOV;
	}
	else if ( cam.info_state & CAMERA_ZOOMING )
	{
		if ( cam.FOV_time + cam.FOV_duration < level.time )
		{
			cam.viewFOV = cam.FOV = cam.FOV2;
			cam.info_state &= ~CAMERA_ZOOMING;
		}
		else
			cam.viewFOV = cam.FOV + ( ( cam.FOV2 - cam.FOV ) / cam.FOV_duration ) * ( level.time - cam.FOV_time );
	}
	else
		cam.viewFOV = cam.FOV;

	if ( ( cam.info_state & CAMERA_ROFFING ) && !( cam.info_state & CAMERA_FOLLOWING ) )
	{
		if ( cam.info_state & CAMERA_CUT )
		{
			for ( i = 0; i < 3; i++ )
				cam.viewAngles[i] = AngleNormalize360( cam.angles[i] + cam.angles2[i] );
		}
		else
		{
			for ( i = 0; i < 3; i++ )
				cam.viewAngles[i] = cam.angles[i] + ( Cam_RoffDelta( cam.angles2[i] ) / cam.pan_duration ) * ( level.time - cam.pan_time );
		}
	}
	else if ( cam.info_state & CAMERA_PANNING )
	{
		if ( cam.info_state & CAMERA_CUT )
		{
			for ( i = 0; i < 3; i++ )
				cam.viewAngles[i] = AngleNormalize360( cam.angles[i] + cam.angles2[i] );
		}
		else if ( cam.pan_time + cam.pan_duration < level.time )
		{	// finished panning
			for ( i = 0; i < 3; i++ )
				cam.angles[i] = AngleNormalize360( cam.angles[i] + cam.angles2[i] );
			cam.info_state &= ~CAMERA_PANNING;
			VectorCopy( cam.angles, cam.viewAngles );
		}
		else
		{	// still panning
			for ( i = 0; i < 3; i++ )
				cam.viewAngles[i] = cam.angles[i] + ( cam.angles2[i] / cam.pan_duration ) * ( level.time - cam.pan_time );
		}
	}
	else
		checkFollow = qtrue;

	if ( cam.info_state & CAMERA_MOVING )
	{
		if ( cam.move_time + cam.move_duration < level.time )
		{
			VectorCopy( cam.origin2, cam.origin );
			cam.info_state &= ~CAMERA_MOVING;
			VectorCopy( cam.origin, cam.viewOrg );
		}
		else if ( cam.info_state & CAMERA_CUT )
			VectorCopy( cam.origin2, cam.viewOrg );
		else
		{
			for ( i = 0; i < 3; i++ )
				cam.viewOrg[i] = cam.origin[i] + ( ( cam.origin2[i] - cam.origin[i] ) / cam.move_duration ) * ( level.time - cam.move_time );
		}
	}
	else
		checkTrack = qtrue;

	if ( checkFollow )
	{
		if ( cam.info_state & CAMERA_FOLLOWING )
			Cam_FollowUpdate( frametime );	// this needs to be done after camera movement
		VectorCopy( cam.angles, cam.viewAngles );
	}
	if ( checkTrack )
	{
		if ( cam.info_state & CAMERA_TRACKING )
			Cam_TrackUpdate( frametime );	// this has to run AFTER Follow if the camera is following a cameraGroup
		VectorCopy( cam.origin, cam.viewOrg );
	}
}

/*
-------------------------
Skipping a cinematic (SP's G_StartCinematicSkip / G_StopCinematicSkip): its skip script runs and time runs fast
until the camera is off again
-------------------------
*/
static char		cinematicSkipScript[64];
static qboolean	skippingCinematic;

void G_CampaignSetCinematicSkipScript( const char *scriptname )
{
	if ( !scriptname || !scriptname[0] || !Q_stricmp( scriptname, "NULL" ) || !Q_stricmp( scriptname, "none" ) )
		cinematicSkipScript[0] = 0;
	else
		Q_strncpyz( cinematicSkipScript, scriptname, sizeof( cinematicSkipScript ) );
}

void G_CampaignCameraStopSkip( void )
{
	if ( !skippingCinematic )
		return;
	skippingCinematic = qfalse;
	trap->Cvar_Set( "skippingCinematic", "0" );
	trap->Cvar_Set( "timescale", "1" );
}

static void G_CampaignCameraStartSkip( void )
{
	// A skip script can disable the camera before a snapshot carries
	// CAMF_SKIPPING. Deliver the cut reliably, ahead of the skip script.
	trap->SendServerCommand( -1, "njkvoicecut" );
	// Do not replay a pending voice event after the cut. Events emitted
	// by a following scene are created after this pass and remain audible.
	for ( int i = MAX_CLIENTS; i < level.num_entities; i++ )
	{
		gentity_t *ev = &g_entities[i];
		if ( ev->inuse && ev->freeAfterEvent && ev->s.eType == ET_EVENTS + EV_ENTITY_SOUND &&
			( ev->s.trickedentindex == CHAN_VOICE || ev->s.trickedentindex == CHAN_VOICE_ATTEN ||
			  ev->s.trickedentindex == CHAN_VOICE_GLOBAL ) )
			ev->r.svFlags |= SVF_NOCLIENT;
	}

	// skipping first: the skip script usually turns the camera off at once (SP only queued it for the next frame),
	// and turning it off ends the skip
	skippingCinematic = qtrue;
	trap->Cvar_Set( "skippingCinematic", "1" );
	trap->Cvar_Set( "timescale", "100" );
	if ( cinematicSkipScript[0] )
	{
		int pnum = G_CampaignScriptPlayer();
		char script[MAX_QPATH];
		Q_strncpyz( script, cinematicSkipScript, sizeof( script ) );
		cinematicSkipScript[0] = 0;
		if ( pnum >= 0 )
			trap->ICARUS_RunScript( (sharedEntity_t *)&g_entities[pnum], va( "%s/%s", Q3_SCRIPT_DIR, script ) );
	}
	if ( !g_inCamera )
		G_CampaignCameraStopSkip();
}

qboolean G_CampaignSkippingCinematic( void )
{
	return skippingCinematic;
}

// SP advances ICARUS every 50 ms. Its wait test is strictly "elapsed > wait",
// so advancing it at 40 Hz removes 25 ms from every whole-tick wait. Keep
// camera interpolation, movement and the server's own tick rate independent.
qboolean G_CampaignScriptFrame( void )
{
	const int spTick = 50;
	if ( level.gametype != GT_SINGLE_PLAYER || !g_inCamera || skippingCinematic )
		return qtrue;
	if ( level.time <= cinematicScriptStart || level.previousTime < cinematicScriptStart )
		return qtrue;
	return ( level.time - cinematicScriptStart ) / spTick !=
		( level.previousTime - cinematicScriptStart ) / spTick ? qtrue : qfalse;
}

void G_MaintainIcarus( int entNum )
{
	if ( G_CampaignScriptFrame() )
	{
		// NPC movement may have expired a track since the frame's initial
		// task check. SP signals this before the NPC runs its next script.
		if ( level.gametype == GT_SINGLE_PLAYER && entNum >= 0 && entNum < MAX_GENTITIES )
		{
			gentity_t *ent = &g_entities[entNum];
			if ( ent->s.eType == ET_NPC && ent->client &&
				( ent->taskID[TID_ANIM_LOWER] >= 0 || ent->taskID[TID_ANIM_UPPER] >= 0 ) &&
				G_CampaignIsAcademy() )
				G_ICARUS_CheckTasksCompleted( ent );
		}
		trap->ICARUS_MaintainTaskManager( entNum );
	}
}

/*
-------------------------
The game's side
-------------------------
*/

// a script's camera command, from the engine's ICARUS (icarus/Q3_Interface.cpp): "<command> <arguments>"
void G_CampaignCameraCommand( const char *data )
{
	char	cmd[32], name[MAX_QPATH];
	float	f[9];
	int		i;

	memset( f, 0, sizeof( f ) );
	name[0] = 0;
	if ( sscanf( data, "%31s", cmd ) != 1 )
		return;
	data += strlen( cmd );
	while ( *data == ' ' )
		data++;
	if ( *data == '"' )
	{	// a name: follow / track / path
		const char *e = strchr( data + 1, '"' );
		int len = e ? (int)( e - data - 1 ) : (int)strlen( data + 1 );
		if ( len >= (int)sizeof( name ) )
			len = sizeof( name ) - 1;
		memcpy( name, data + 1, len );
		name[len] = 0;
		data = e ? e + 1 : data + strlen( data );
	}
	sscanf( data, "%f %f %f %f %f %f %f %f %f", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6], &f[7], &f[8] );

	if ( !Q_stricmp( cmd, "enable" ) )
		Cam_Enable();
	else if ( !Q_stricmp( cmd, "disable" ) )
		Cam_Disable();
	else if ( !Q_stricmp( cmd, "zoom" ) )
		Cam_Zoom( f[0], f[1] );
	else if ( !Q_stricmp( cmd, "pan" ) )
	{
		vec3_t dest, dir;
		VectorSet( dest, f[0], f[1], f[2] );
		VectorSet( dir, f[3], f[4], f[5] );
		Cam_Pan( dest, dir, f[6] );
	}
	else if ( !Q_stricmp( cmd, "move" ) )
	{
		vec3_t dest;
		VectorSet( dest, f[0], f[1], f[2] );
		Cam_Move( dest, f[3] );
	}
	else if ( !Q_stricmp( cmd, "roll" ) )
		Cam_Roll( f[0], f[1] );
	else if ( !Q_stricmp( cmd, "shake" ) )
		Cam_Shake( f[0], (int)f[1] );
	else if ( !Q_stricmp( cmd, "follow" ) )
		Cam_Follow( name, f[0], f[1] );
	else if ( !Q_stricmp( cmd, "track" ) )
		Cam_Track( name, f[0], f[1] );
	else if ( !Q_stricmp( cmd, "distance" ) )
		Cam_Distance( f[0], f[1] );
	else if ( !Q_stricmp( cmd, "path" ) )
		Cam_StartRoff( name );
	else if ( !Q_stricmp( cmd, "fade" ) )
	{
		vec4_t src, dst;
		for ( i = 0; i < 4; i++ )
		{
			src[i] = f[i];
			dst[i] = f[4 + i];
		}
		Cam_Fade( src, dst, f[8] );
	}
}

// SP's camera group sets (SET_CAMERA_GROUP is on the entity, the z offset and tag are the camera's)
void G_CampaignCameraGroupZOfs( float ofs )
{
	cam.cameraGroupZOfs = ofs;
}

void G_CampaignCameraGroupTag( const char *tag )
{
	Q_strncpyz( cam.cameraGroupTag, tag ? tag : "", sizeof( cam.cameraGroupTag ) );
}

qboolean G_CampaignInCamera( void )
{
	return g_inCamera;
}

// Security monitors are local to the viewer. A private portal gives just
// that viewer the camera's PVS. The player's actual body stays in the room.
typedef struct {
	gentity_t *source, *portal;
	int cycleTime, cut, lastAngles[3];
} monitorView_t;
static monitorView_t monitors[MAX_CLIENTS];

static void Monitor_Exit( int n );

static qboolean Monitor_Panel( gentity_t *source ) {
	return source && source->inuse && source->s.generic1 == CAMP_PANEL &&
		source->classname && !Q_stricmp( source->classname, "misc_panel_turret" );
}

static void Panel_Input( gentity_t *gun, gentity_t *player, usercmd_t *cmd ) {
	monitorView_t *m = &monitors[player->s.number];
	if ( level.time >= m->cycleTime &&
		(cmd->forwardmove || cmd->rightmove || cmd->upmove || (cmd->buttons & BUTTON_USE)) ) {
		Monitor_Exit( player->s.number );
		return;
	}
	vec3_t angles;
	VectorCopy( gun->r.currentAngles, angles );
	for ( int i = PITCH; i <= YAW; ++i ) {
		float delta = AngleNormalize180( SHORT2ANGLE( cmd->angles[i] - m->lastAngles[i] ) );
		m->lastAngles[i] = cmd->angles[i];
		float limit = i == PITCH ? gun->random : gun->radius;
		float offset = AngleSubtract( angles[i] + delta, gun->pos1[i] );
		if ( limit > 0 ) offset = Com_Clamp( -limit, limit, offset );
		angles[i] = AngleNormalize180( gun->pos1[i] + offset );
	}
	G_SetAngles( gun, angles );
	gun->s.apos.trType = TR_INTERPOLATE;
	if ( !(cmd->buttons & (BUTTON_ATTACK | BUTTON_ALT_ATTACK)) || level.time < gun->attackDebounceTime ) return;
	gun->attackDebounceTime = level.time + gun->delay;
	vec3_t start, dir;
	AngleVectors( angles, dir, NULL, NULL );
	VectorCopy( gun->r.currentOrigin, start );
	start[2] -= 4;
	gentity_t *bolt = CreateMissileNew( start, dir, gun->speed, 10000, gun, qfalse, qfalse, qfalse );
	bolt->classname = "b_proj";
	bolt->s.weapon = WP_TURRET;
	VectorSet( bolt->r.mins, -9, -9, -9 );
	VectorSet( bolt->r.maxs, 9, 9, 9 );
	bolt->damage = gun->damage;
	bolt->dflags = DAMAGE_DEATH_KNOCKBACK;
	bolt->methodOfDeath = MOD_TURBLAST;
	bolt->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
	bolt->passThroughNum = gun->s.number + 1;
	G_Sound( gun, CHAN_AUTO, gun->genericValue11 );
	VectorMA( start, 32, dir, start );
	start[2] -= 4;
	G_PlayEffectID( gun->genericValue13, start, dir );
	if ( developer.integer ) Com_Printf( "CAMPPANEL shot=%d viewer=%d time=%d pitch=%.1f yaw=%.1f alt=%d\n",
		gun->s.number, player->s.number, level.time, angles[PITCH], angles[YAW], !!(cmd->buttons & BUTTON_ALT_ATTACK) );
}

static void Panel_Use( gentity_t *gun, gentity_t *other, gentity_t *player ) {
	if ( !player || !player->client || player->s.number >= level.maxclients ||
		player->health <= 0 || player->client->sess.sessionTeam == TEAM_SPECTATOR ||
		g_inCamera || gun->useDebounceTime > level.time || (gun->flags & FL_INACTIVE) ) return;
	const int n = player->s.number;
	if ( G_CampaignViewSource( n ) ) return;
	for ( int i = 0; i < level.maxclients; ++i ) {
		if ( G_CampaignViewSource( i ) == gun ) return;
	}
	G_SetAngles( gun, gun->pos1 );
	gun->useDebounceTime = level.time + 200;
	G_CampaignSetView( n, gun );
	if ( gun->spawnflags & 1 ) G_Sound( gun, CHAN_AUTO, gun->genericValue12 );
	G_Sound( player, CHAN_AUTO, gun->soundPos1 );
	if ( gun->target ) G_UseTargets( gun, player );
}

static void Panel_Die( gentity_t *gun, gentity_t *inflictor, gentity_t *attacker, int damage, int mod ) {
	gun->die = NULL;
	gun->takedamage = qfalse;
	gun->use = NULL;
	gentity_t *viewer = NULL;
	for ( int i = 0; i < level.maxclients; ++i ) {
		if ( G_CampaignViewSource( i ) == gun ) {
			viewer = &g_entities[i];
			G_CampaignSetView( i, NULL );
		}
	}
	gentity_t *activator = viewer ? viewer : attacker;
	if ( gun->target3 ) G_UseTargets2( gun, activator, gun->target3 );
	if ( gun->inuse && gun->target2 ) G_UseTargets2( gun, activator, gun->target2 );
}

void SP_misc_panel_turret( gentity_t *gun ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( gun );
		return;
	}
	G_SpawnFloat( "radius", "90", &gun->radius );
	G_SpawnFloat( "random", "60", &gun->random );
	G_SpawnFloat( "speed", "3000", &gun->speed );
	G_SpawnInt( "delay", "200", &gun->delay );
	G_SpawnInt( "damage", "50", &gun->damage );
	if ( gun->delay < FRAMETIME ) gun->delay = FRAMETIME;
	gun->takedamage = (gun->spawnflags & 1) ? qtrue : qfalse;
	gun->s.modelindex = G_ModelIndex( "models/map_objects/imp_mine/ladyluck_gun.md3" );
	gun->soundPos1 = G_SoundIndex( "sound/movers/camera_on.mp3" );
	gun->soundPos2 = G_SoundIndex( "sound/movers/camera_off.mp3" );
	gun->genericValue11 = G_SoundIndex( "sound/movers/objects/ladygun_fire" );
	gun->genericValue12 = G_SoundIndex( "sound/movers/objects/ladygun_on" );
	gun->genericValue13 = G_EffectIndex( "ships/imp_blastermuzzleflash" );
	VectorCopy( gun->s.angles, gun->pos1 );
	G_SetOrigin( gun, gun->s.origin );
	G_SetAngles( gun, gun->s.angles );
	VectorSet( gun->r.mins, -8, -8, -12 );
	VectorSet( gun->r.maxs, 8, 8, 0 );
	gun->r.contents = CONTENTS_SOLID;
	gun->s.eType = ET_GENERAL;
	gun->s.generic1 = CAMP_PANEL;
	gun->s.weapon = WP_TURRET;
	gun->use = Panel_Use;
	gun->die = Panel_Die;
	trap->LinkEntity( (sharedEntity_t *)gun );
	if ( developer.integer ) Com_Printf( "CAMPPANEL gun=%d name=%s yaw=%.0f limit=%.0f pitch=%.0f delay=%d health=%d\n",
		gun->s.number, gun->targetname ? gun->targetname : "", gun->pos1[YAW], (double)gun->radius, gun->random, gun->delay, gun->health );
}

static qboolean Monitor_Camera( gentity_t *source ) {
	return source && source->inuse && source->s.generic1 == CAMP_MONITOR &&
		source->classname && !Q_stricmp( source->classname, "misc_camera" );
}

gentity_t *G_CampaignViewSource( int n ) {
	if ( level.gametype != GT_SINGLE_PLAYER || n < 0 || n >= level.maxclients ) return NULL;
	gentity_t *source = monitors[n].source;
	return source && source->inuse ? source : NULL;
}

void G_CampaignSetView( int n, gentity_t *source ) {
	if ( level.gametype != GT_SINGLE_PLAYER || n < 0 || n >= level.maxclients ) return;
	monitorView_t *m = &monitors[n];
	if ( !source ) {
		if ( m->portal && m->portal->inuse && m->portal->s.modelindex2 == CAMP_MONITOR ) {
			G_FreeEntity( m->portal );
		}
		memset( m, 0, sizeof( *m ) );
		return;
	}
	if ( !source->inuse || source->s.number >= ENTITYNUM_WORLD ||
		(Monitor_Camera( source ) && source->health <= 0) ) return;
	if ( !m->portal ) {
		m->portal = G_Spawn( qtrue );
		m->portal->classname = "campaign_monitor";
		m->portal->s.eType = ET_INVISIBLE;
		m->portal->s.modelindex2 = CAMP_MONITOR;
		m->portal->s.clientNum = n;
		m->portal->r.svFlags = SVF_SINGLECLIENT | SVF_BROADCAST | SVF_PORTAL;
		m->portal->r.singleClient = n;
	}
	m->source = source;
	m->cycleTime = level.time + (Monitor_Camera( source ) ? (int)(1000 * source->wait) : 500);
	m->cut = (m->cut + 1) & CAMF_CUT_MASK;
	m->portal->s.generic1 = CAMF_ON | (m->cut << CAMF_CUT_SHIFT);
	m->portal->s.otherEntityNum = source->s.number;
	m->portal->s.angles2[0] = Monitor_Panel( source ) ? 90 : 120;
	m->portal->s.weapon = Monitor_Panel( source ) ? WP_TURRET : WP_NONE;
	if ( Monitor_Panel( source ) ) {
		m->cycleTime = level.time + 200;
		for ( int i = 0; i < 3; ++i ) m->lastAngles[i] = g_entities[n].client->pers.cmd.angles[i];
	}
	if ( developer.integer ) {
		Com_Printf( "CAMPMONITOR view=%s viewer=%d portal=%d\n",
			source->targetname ? source->targetname : "", n, m->portal->s.number );
	}
}

static void Monitor_Exit( int n ) {
	gentity_t *source = G_CampaignViewSource( n );
	gentity_t *player = &g_entities[n];
	G_CampaignSetView( n, NULL );
	if ( Monitor_Panel( source ) && player->inuse && player->client ) {
		source->useDebounceTime = level.time + 200;
		if ( developer.integer ) Com_Printf( "CAMPPANEL exit=%d viewer=%d\n", source->s.number, n );
		G_Sound( player, CHAN_AUTO, source->soundPos2 );
		if ( source->target2 ) G_UseTargets2( source, player, source->target2 );
	} else if ( Monitor_Camera( source ) && player->inuse && player->client ) {
		if ( developer.integer ) Com_Printf( "CAMPMONITOR exit=%s viewer=%d target=%s\n",
			source->targetname ? source->targetname : "", n, source->target4 ? source->target4 : "" );
		G_Sound( player, CHAN_AUTO, source->soundPos2 );
		G_UseTargets2( source, player, source->target4 );
	}
}

static void Monitor_Use( gentity_t *self, gentity_t *other, gentity_t *player ) {
	if ( !player || !player->client || player->s.number >= level.maxclients || player->health <= 0 ||
		player->client->sess.sessionTeam == TEAM_SPECTATOR || self->health <= 0 || g_inCamera ) return;
	int n = player->s.number;
	if ( G_CampaignViewSource( n ) == self ) {
		gentity_t *next = self->target2 ? G_Find( NULL, FOFS( targetname ), self->target2 ) : NULL;
		if ( !Monitor_Camera( next ) || next == self || next->health <= 0 || (next->flags & FL_INACTIVE) ) {
			Monitor_Exit( n );
			return;
		}
		self = next;
	}
	G_CampaignSetView( n, self );
	G_Sound( player, CHAN_AUTO, self->soundPos1 );
	G_UseTargets2( self, player, self->target3 );
}

static void Monitor_Input( gentity_t *player, usercmd_t *cmd ) {
	int n = player->s.number;
	gentity_t *source = G_CampaignViewSource( n );
	if ( !source ) return;
	if ( Monitor_Panel( source ) ) {
		Panel_Input( source, player, cmd );
	} else if ( cmd->forwardmove || cmd->rightmove || cmd->upmove ) {
		Monitor_Exit( n );
	} else if ( (cmd->buttons & BUTTON_USE) && level.time >= monitors[n].cycleTime ) {
		if ( Monitor_Camera( source ) ) Monitor_Use( source, player, player );
		else Monitor_Exit( n );
	}
	for ( int i = 0; i < 3; ++i ) {
		player->client->ps.delta_angles[i] = ANGLE2SHORT( player->client->ps.viewangles[i] ) - cmd->angles[i];
	}
	cmd->forwardmove = cmd->rightmove = cmd->upmove = 0;
	cmd->buttons = cmd->generic_cmd = 0;
	player->client->ps.useDelay = level.time + 350;
}

static void Monitor_Frame( void ) {
	for ( int i = 0; i < level.maxclients; ++i ) {
		gentity_t *portal = monitors[i].portal;
		if ( !portal ) continue;
		gentity_t *source = G_CampaignViewSource( i );
		gentity_t *viewer = &g_entities[i];
		if ( !source || !viewer->inuse || !viewer->client || viewer->client->sess.sessionTeam == TEAM_SPECTATOR ||
			viewer->health <= 0 || g_inCamera ) {
			G_CampaignSetView( i, NULL );
			continue;
		}
		vec3_t eye;
		VectorCopy( source->r.currentOrigin, eye );
		if ( source->client ) eye[2] += source->client->ps.viewheight;
		G_SetOrigin( portal, eye );
		VectorCopy( eye, portal->s.origin2 );
		portal->s.pos.trType = TR_INTERPOLATE;
		G_SetAngles( portal, source->client ? source->client->ps.viewangles : source->r.currentAngles );
		portal->s.apos.trType = TR_INTERPOLATE;
		trap->LinkEntity( (sharedEntity_t *)portal );
	}
}

void G_CampaignCameraInit( void )
{
	memset( monitors, 0, sizeof( monitors ) );
	memset( &cam, 0, sizeof( cam ) );
	firstCameraPlayerTime = -1;
	cameraRainShake = -1;
	cam.FOV = cam.FOV2 = cam.viewFOV = CAMERA_DEFAULT_FOV;
	cam.trackEntNum = ENTITYNUM_WORLD;
	cam.bar_time = -100000;
	g_inCamera = qfalse;
	camEnt = NULL;
	numCamRoffs = 0;
	cinematicSkipScript[0] = 0;
	if ( skippingCinematic )
		G_CampaignCameraStopSkip();
	trap->SetConfigstring( CS_CAMPAIGN_CAMERA, "" );
}

// a player's think while the camera is on: no moving or buttons; the use button skips the cinematic (SP's
// ClientCinematicThink). Returns qtrue when it took the command.
qboolean G_CampaignCameraClientThink( gentity_t *ent, usercmd_t *ucmd )
{
	gclient_t *client = ent->client;

	if ( !client )
		return qfalse;
	if ( !g_inCamera )
	{
		// A switch may enable a camera later in this very user command.
		// The same held button must not count as a second press to skip it.
		client->campaignCamOldButtons = ucmd->buttons;
		Monitor_Input( ent, ucmd );
		if ( !g_inCamera )
			return qfalse;
	}
	if ( !(ent->r.svFlags & SVF_BOT) && ( ucmd->buttons & BUTTON_USE ) && !( client->campaignCamOldButtons & BUTTON_USE ) )
	{
		if ( skippingCinematic )
			G_CampaignCameraStopSkip();
		else
			G_CampaignCameraStartSkip();
	}
	client->campaignCamOldButtons = ucmd->buttons;
	{	// the view stays where it is (SP's player didn't think at all) - a script may still turn it
		int i;
		for ( i = 0; i < 3; i++ )
			client->ps.delta_angles[i] = ANGLE2SHORT( client->ps.viewangles[i] ) - ucmd->angles[i];
	}
	ucmd->buttons = 0;
	ucmd->forwardmove = 0;
	ucmd->rightmove = 0;
	ucmd->upmove = 0;
	ucmd->generic_cmd = 0;
	client->ps.eFlags &= ~EF_FIRING;
	VectorClear( client->ps.velocity );
	return qtrue;
}

// each server frame
// SP fx_rain flag 16 requests outsideShake. The JA campaign uses
// inside brushes on its rain-shake map. Check the script player, not
// the moving camera. Do not disturb a stronger ICARUS shake here.
static void Cam_RainShake( void )
{
	int player, contents;
	if ( cameraRainShake < 0 )
	{
		gentity_t *rain = NULL;
		cameraRainShake = 0;
		while ( ( rain = G_Find( rain, FOFS( classname ), "fx_rain" ) ) != NULL )
		{
			if ( rain->spawnflags & 16 )
				cameraRainShake = 1;
		}
	}
	if ( !cameraRainShake || !G_CampaignScriptFrame() ||
		( cam.shake_intensity > 0.45f && level.time < cam.shake_start + cam.shake_duration ) )
		return;
	player = G_CampaignScriptPlayer();
	if ( player < 0 || player >= level.maxclients )
		return;
	contents = trap->PointContents( g_entities[player].r.currentOrigin, player );
	if ( contents & ( CONTENTS_INSIDE | CONTENTS_SOLID | CONTENTS_WATER ) )
		return;
	cam.shake_start = level.time;
	cam.shake_duration = 100;
	cam.shake_intensity = 0.45f;
}

void G_CampaignCameraFrame( void )
{
	int frametime = level.time - level.previousTime;
	int bits;

	if ( level.gametype != GT_SINGLE_PLAYER )
		return;
	Cam_RecordPlayerStart();
	Monitor_Frame();
	cam.hasFollowPoint = qfalse;
	if ( g_inCamera )
	{
		Cam_RainShake();
		Cam_Update( frametime );
	}
	if ( !camEnt || !camEnt->inuse )
		return;

	// what the clients need (cgame/cg_camera.c reads it back)
	G_SetOrigin( camEnt, cam.viewOrg );
	camEnt->s.pos.trType = TR_INTERPOLATE;
	VectorCopy( cam.viewOrg, camEnt->s.origin2 );			// the engine merges what is seen from here
	VectorCopy( cam.viewAngles, camEnt->s.apos.trBase );
	camEnt->s.apos.trType = TR_INTERPOLATE;
	// A scripted linear move has a known end even if the next snapshot
	// is late. Keep origin2 at the live viewpoint for SVF_PORTAL visibility.
	// The unused origin and angular timestamp carry the goal and end time.
	camEnt->s.apos.trTime = 0;
	if ( g_inCamera && ( cam.info_state & CAMERA_MOVING ) &&
		!( cam.info_state & ( CAMERA_ROFFING | CAMERA_CUT ) ) )
	{
		VectorCopy( cam.origin2, camEnt->s.origin );
		camEnt->s.apos.trTime = (int)( cam.move_time + cam.move_duration );
	}
	camEnt->s.angles2[0] = cam.viewFOV;
	camEnt->s.angles2[1] = cam.fade_source[3];
	camEnt->s.angles2[2] = cam.fade_dest[3];
	VectorCopy( cam.fade_source, camEnt->s.pos.trDelta );	// TR_INTERPOLATE: trDelta is free
	VectorCopy( cam.fade_dest, camEnt->s.angles );
	camEnt->s.time = (int)cam.fade_time;
	camEnt->s.speed = cam.fade_duration;
	camEnt->s.time2 = cam.bar_time;
	camEnt->s.pos.trTime = cam.shake_start;
	camEnt->s.pos.trDuration = cam.shake_duration;
	camEnt->s.apos.trDelta[0] = cam.shake_intensity;
	camEnt->s.apos.trDelta[1] = ( cam.FOV + cam.FOV2 ) * 0.5f;
	// The script camera has no model. Reuse its networked bone vector
	// for the focus point, and the spare angular delta for FOLLOW speed.
	// Keep the authoritative angles for older clients and discontinuities.
	camEnt->s.apos.trDelta[2] = 0.0f;
	VectorClear( camEnt->s.boneAngles1 );
	if ( cam.hasFollowPoint && !( cam.info_state & CAMERA_TRACKING ) &&
		!skippingCinematic && G_CampaignIsAcademy() )
	{
		VectorCopy( cam.subjectPos, camEnt->s.boneAngles1 );
		camEnt->s.apos.trDelta[2] = cam.followSpeed;
	}
	bits = ( g_inCamera ? CAMF_ON : 0 ) | ( skippingCinematic ? CAMF_SKIPPING : 0 ) | ( ( cam.cuts & CAMF_CUT_MASK ) << CAMF_CUT_SHIFT );
	camEnt->s.generic1 = bits;
	// while it has the view the engine also sends what it sees, and the client's visible areas are the camera's
	// (sv_snapshot.cpp) - only then, or a player's own view would get the camera's areas
	if ( g_inCamera )
		camEnt->r.svFlags |= SVF_PORTAL;
	else
		camEnt->r.svFlags &= ~SVF_PORTAL;
	trap->LinkEntity( (sharedEntity_t *)camEnt );
}

static void Monitor_Aim( gentity_t *self ) {
	gentity_t *target = self->target ? G_Find( NULL, FOFS( targetname ), self->target ) : NULL;
	self->s.loopSound = 0;
	self->nextthink = level.time + 100;
	if ( target ) {
		vec3_t dir, angles;
		VectorSubtract( target->r.currentOrigin, self->r.currentOrigin, dir );
		vectoangles( dir, angles );
		for ( int i = 0; i < 3; ++i ) {
			const float delta = AngleNormalize180( angles[i] - self->r.currentAngles[i] );
			if ( fabsf( delta ) > 0.1f ) self->s.loopSound = self->noise_index;
			self->s.apos.trBase[i] = self->r.currentAngles[i];
			self->s.apos.trDelta[i] = delta * 10;
			self->r.currentAngles[i] = AngleNormalize180( angles[i] );
		}
		self->s.apos.trType = TR_LINEAR_STOP;
		self->s.apos.trTime = level.time;
		self->s.apos.trDuration = 100;
	}
}

static void Monitor_Die( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod ) {
	self->takedamage = qfalse;
	self->r.contents = 0;
	self->s.eFlags |= EF_NODRAW;
	self->s.loopSound = 0;
	self->use = NULL;
	self->think = NULL;
	self->nextthink = 0;
	trap->LinkEntity( (sharedEntity_t *)self );
	for ( int i = 0; i < level.maxclients; ++i ) {
		if ( G_CampaignViewSource( i ) == self ) Monitor_Exit( i );
	}
	G_PlayEffectID( G_EffectIndex( "sparks/spark" ), self->r.currentOrigin, self->r.currentAngles );
	G_UseTargets2( self, attacker ? attacker : self, self->closetarget );
}

void SP_misc_camera( gentity_t *self ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( self );
		return;
	}
	gentity_t *base = G_Spawn( qtrue );
	base->classname = "campaign_camera_base";
	base->s.modelindex = G_ModelIndex( "models/map_objects/kejim/impcam_base.md3" );
	VectorCopy( self->s.origin, base->s.origin );
	base->s.origin[2] += 16;
	G_SetOrigin( base, base->s.origin );
	G_SetAngles( base, self->s.angles );
	trap->LinkEntity( (sharedEntity_t *)base );

	self->s.modelindex = G_ModelIndex( "models/map_objects/kejim/impcam.md3" );
	self->s.generic1 = CAMP_MONITOR;
	self->soundPos1 = G_SoundIndex( "sound/movers/camera_on.mp3" );
	self->soundPos2 = G_SoundIndex( "sound/movers/camera_off.mp3" );
	self->noise_index = G_SoundIndex( "sound/movers/objects/cameramove_lp2" );
	G_SpawnFloat( "wait", "0.5", &self->wait );
	G_SetOrigin( self, self->s.origin );
	G_SetAngles( self, self->s.angles );
	VectorSet( self->r.mins, -8, -8, -12 );
	VectorSet( self->r.maxs, 8, 8, 0 );
	self->r.contents = CONTENTS_SOLID;
	self->health = 10;
	if ( self->spawnflags & 1 ) {
		G_EffectIndex( "sparks/spark" );
		self->takedamage = qtrue;
		self->die = Monitor_Die;
	}
	self->use = Monitor_Use;
	self->think = Monitor_Aim;
	self->nextthink = level.time + START_TIME_LINK_ENTS;
	trap->LinkEntity( (sharedEntity_t *)self );
}
