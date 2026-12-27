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

// cg_camera.c -- NicJK campaign: the client half of the SP script camera. The server runs the camera (game/g_camera.c)
// and puts it on one entity, named by CS_CAMPAIGN_CAMERA; here the view is drawn from it (interpolated between
// snapshots, never across a cut), with SP's cinematic bars, fade and shake (cg_camera.cpp's CGCam_DrawWideScreen /
// CGCam_UpdateShake).

#include "cg_local.h"
#include "ui/ui_shared.h"
#include "game/bg_campaign.h"

extern displayContextDef_t cgDC;

#define	BAR_DURATION	1000.0f
#define BAR_HEIGHT		( 480 / 10 )

static centity_t *CG_ScriptCameraEnt( void )
{
	const char	*s;
	int			num;
	centity_t	*cent;

	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return NULL;
	s = CG_ConfigString( CS_CAMPAIGN_CAMERA );
	if ( !s || !s[0] )
		return NULL;
	num = atoi( s );
	if ( num <= 0 || num >= ENTITYNUM_WORLD )
		return NULL;
	cent = &cg_entities[num];
	if ( !cent->currentValid )
		return NULL;
	return cent;
}

// The source camera is visible to the other players in its room.
static centity_t *CG_CampaignCameraEnt( void ) {
	centity_t *script = CG_ScriptCameraEnt();
	if ( cgs.gametype != GT_SINGLE_PLAYER || !cg.snap ||
		(script && (script->currentState.generic1 & CAMF_ON)) ) return script;
	for ( int i = 0; i < cg.snap->numEntities; ++i ) {
		const entityState_t *s = &cg.snap->entities[i];
		if ( s->eType == ET_INVISIBLE && s->modelindex2 == CAMP_MONITOR && s->clientNum == cg.clientNum &&
			cg_entities[s->number].currentValid ) return &cg_entities[s->number];
	}
	return script;
}

qboolean CG_CampaignViewing( int num ) {
	centity_t *view = CG_CampaignCameraEnt();
	return view && view->currentState.modelindex2 == CAMP_MONITOR && view->currentState.otherEntityNum == num;
}

qboolean CG_CampaignCameraOn( void )
{
	centity_t *cent = CG_CampaignCameraEnt();
	return ( cent && ( cent->currentState.generic1 & CAMF_ON ) ) ? qtrue : qfalse;
}

static float CG_CampaignCameraFOVAvg( const centity_t *cent )
{
	return cent->currentState.apos.trDelta[1] ? cent->currentState.apos.trDelta[1] : 90.0f;
}

// SP's CGCam_UpdateShake: also shakes the player's own view
static void CG_CampaignCameraShake( const centity_t *cent, vec3_t origin, vec3_t angles )
{
	const entityState_t *s = &cent->currentState;
	float	intensity_scale, intensity;
	vec3_t	delta;
	int		i;

	int start = s->pos.trTime, duration = s->pos.trDuration;
	float amplitude = s->apos.trDelta[0];
	// SP shares one shake between scripted commands and local effects.
	// Resolve the latest start before building the camera axes and frustum.
	if ( ( s->generic1 & CAMF_ON ) && cgScreenEffects.shake_duration > 0 &&
		cgScreenEffects.shake_start <= cg.time )
	{
		if ( duration <= 0 || cgScreenEffects.shake_start >= start )
		{
			start = cgScreenEffects.shake_start;
			duration = cgScreenEffects.shake_duration;
			amplitude = cgScreenEffects.shake_intensity;
		}
		else if ( start <= cg.time )
			cgScreenEffects.shake_duration = 0;
	}
	if ( duration <= 0 || cg.time < start || cg.time - start > duration )
		return;
	intensity_scale = 1.0f - ( (float)( cg.time - start ) / duration ) * ( CG_CampaignCameraFOVAvg( cent ) / 90.0f );
	intensity = amplitude * intensity_scale;
	for ( i = 0; i < 3; i++ )
		delta[i] = Q_flrand( -1.0f, 1.0f ) * intensity;
	VectorAdd( origin, delta, origin );
	// JA CGCam_UpdateShake reuses the vertical displacement as roll.
	for ( i = 0; i < 2; i++ )
		delta[i] = Q_flrand( -1.0f, 1.0f ) * intensity;
	VectorAdd( angles, delta, angles );
}

void CG_CampaignCameraShakeView( void )
{
	centity_t *cent = CG_CampaignCameraEnt();
	if ( !cent )
		return;
	CG_CampaignCameraShake( cent, cg.refdef.vieworg, cg.refdef.viewangles );
	AnglesToAxis( cg.refdef.viewangles, cg.refdef.viewaxis );
}

// A scripted PAN can cross zero with an already unwrapped starting
// angle. At its endpoint the next snapshot can be two turns away.
static float CG_CampaignLerpAngle( float from, float to, float frac )
{
	float delta = fmodf( to - from, 360.0f );
	if ( delta > 180.0f )
		delta -= 360.0f;
	else if ( delta < -180.0f )
		delta += 360.0f;
	return from + frac * delta;
}

// SP computes FOLLOW from the rendered camera after MOVE. Filtering at
// the server tick rate instead makes a crossing subject drift off center.
// The server still supplies the initial view and the view after a cut.
static void CG_CampaignFollowView( const entityState_t *cur, const entityState_t *next,
	const vec3_t org, vec3_t angles )
{
	static int camera = -1, sequence, lastTime;
	static vec3_t lastAngles;
	vec3_t target, dir, desired;
	int i;

	if ( !cur || !( cur->apos.trDelta[2] > 0.0f ) || ( cur->generic1 & CAMF_SKIPPING ) )
	{
		camera = -1;
		return;
	}
	if ( camera == cur->number && sequence == cur->generic1 &&
		cg.time >= lastTime && cg.time - lastTime <= 100 )
	{
		const float frac = ( cg.time - lastTime ) / 100.0f * cur->apos.trDelta[2] / 100.0f;
		VectorCopy( cur->boneAngles1, target );
		if ( next && next->generic1 == cur->generic1 && next->apos.trDelta[2] > 0.0f )
		{
			for ( i = 0; i < 3; i++ )
				target[i] += cg.frameInterpolation * ( next->boneAngles1[i] - target[i] );
		}
		VectorSubtract( target, org, dir );
		vectoangles( dir, desired );
		for ( i = 0; i < 3; i++ )
		{
			const float to = AngleNormalize180( desired[i] );
			angles[i] = AngleNormalize180( lastAngles[i] + frac * AngleNormalize180( to - lastAngles[i] ) );
		}
	}
	camera = cur->number;
	sequence = cur->generic1;
	lastTime = cg.time;
	VectorCopy( angles, lastAngles );
}

// builds cg.refdef from the script camera while it has the view; qfalse when it hasn't
qboolean CG_CampaignCameraView( void )
{
	centity_t		*cent = CG_CampaignCameraEnt();
	const entityState_t	*cur, *next;
	vec3_t			org, ang;
	float			fov_x, fov_y, x;
	int				i;

	if ( !cent || !( cent->currentState.generic1 & CAMF_ON ) )
	{
		CG_CampaignFollowView( NULL, NULL, NULL, NULL );
		return qfalse;
	}
	cur = &cent->currentState;
	next = &cent->nextState;
	if ( cent->interpolate && cg.nextSnap && ( ( next->generic1 >> CAMF_CUT_SHIFT ) & CAMF_CUT_MASK ) == ( ( cur->generic1 >> CAMF_CUT_SHIFT ) & CAMF_CUT_MASK ) )
	{	// between the two snapshots
		float f = cg.frameInterpolation;
		for ( i = 0; i < 3; i++ )
		{
			org[i] = cur->pos.trBase[i] + f * ( next->pos.trBase[i] - cur->pos.trBase[i] );
			ang[i] = CG_CampaignLerpAngle( cur->apos.trBase[i], next->apos.trBase[i], f );
		}
		fov_x = cur->angles2[0] + f * ( next->angles2[0] - cur->angles2[0] );
	}
	else
	{
		VectorCopy( cur->pos.trBase, org );
		VectorCopy( cur->apos.trBase, ang );
		fov_x = cur->angles2[0];
		// When there is no future snapshot, keep a known linear MOVE
		// advancing for at most one SP tick. Never cross a known cut,
		// extrapolate a monitor or advance beyond the scripted endpoint.
		if ( !cg.nextSnap && cg.snap && cur->apos.trTime > cg.snap->serverTime &&
			cg.time > cg.snap->serverTime && cent == CG_ScriptCameraEnt() )
		{
			int remaining = cur->apos.trTime - cg.snap->serverTime;
			int age = cg.time - cg.snap->serverTime;
			float f;
			if ( age > 50 ) age = 50;
			if ( age > remaining ) age = remaining;
			f = (float)age / remaining;
			for ( i = 0; i < 3; i++ )
				org[i] += f * ( cur->origin[i] - org[i] );
			if ( cg_debugAnim.integer == -2 )
				Com_Printf( "CAMPMOVE %d age=%d remaining=%d\n", cg.time, age, remaining );
		}
	}
	if ( fov_x < 1 )
		fov_x = 1;
	else if ( fov_x > 179 )
		fov_x = 179;

	CG_CampaignFollowView( cur->apos.trDelta[2] > 0.0f && cent == CG_ScriptCameraEnt() ? cur : NULL,
		cent->interpolate && cg.nextSnap ? next : NULL, org, ang );
	CG_CampaignCameraShake( cent, org, ang );
	VectorCopy( org, cg.refdef.vieworg );
	VectorCopy( ang, cg.refdef.viewangles );
	AnglesToAxis( cg.refdef.viewangles, cg.refdef.viewaxis );

	// Scripted zoom is a horizontal lens angle. Match OpenJK SP's default
	// framing even when the MP gameplay view uses widescreen compensation.
	if ( cg_debugAnim.integer == -2 )
	{
		static int nextLens;
		if ( nextLens <= cg.time || nextLens > cg.time + 50 )
		{
			nextLens = cg.time + 50;
			Com_Printf( "CAMPLENS %d fov=%.2f origin=%.2f,%.2f,%.2f pitch=%.2f yaw=%.2f roll=%.2f\n",
				cg.time, fov_x, org[0], org[1], org[2], ang[PITCH], ang[YAW], ang[ROLL] );
		}
	}
	x = cg.refdef.width / tan( fov_x / 360 * M_PI );
	fov_y = atan2( cg.refdef.height, x );
	fov_y = fov_y * 360 / M_PI;
	cg.refdef.fov_x = fov_x;
	cg.refdef.fov_y = fov_y;
	cg.refdef.viewContents = CG_PointContents( cg.refdef.vieworg, -1 );
	return qtrue;
}

// SP's CGCam_DrawWideScreen: the cinematic bars and the script fade
void CG_CampaignCameraDraw2D( void )
{
	centity_t			*cent = CG_CampaignCameraEnt();
	const entityState_t	*s;
	vec4_t				color;
	float				f;
	int					i;

	if ( !cent )
		return;
	s = &cent->currentState;
	if ( s->modelindex2 == CAMP_MONITOR ) {
		trap->R_SetColor( NULL );
		if ( s->weapon == WP_TURRET ) {
			qhandle_t overlay = trap->R_RegisterShaderNoMip( "gfx/hud/generic_target" );
			CG_DrawPic( 30, 90, 128, 300, overlay );
			CG_DrawPic( 610, 90, -128, 300, overlay );
			CG_DrawPic( 296, 216, 48, 48, trap->R_RegisterShaderNoMip( "gfx/2d/panel_crosshair" ) );
		} else {
			CG_DrawPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, trap->R_RegisterShaderNoMip( "gfx/2d/workingCamera" ) );
		}
		return;
	}
	f = ( cg.time - s->time2 ) / BAR_DURATION;
	if ( f < 0 )
		f = 0;
	else if ( f > 1 )
		f = 1;
	if ( !( s->generic1 & CAMF_ON ) )
		f = 1.0f - f;
	if ( f > 0 )
	{
		float h = BAR_HEIGHT * f;
		color[0] = color[1] = color[2] = 0.0f;
		color[3] = f;
		CG_FillRect( 0, 0, SCREEN_WIDTH, h, color );
		CG_FillRect( 0, SCREEN_HEIGHT - h, SCREEN_WIDTH, h, color );
	}

	// fade: source (pos.trDelta, angles2[1]) to dest (angles, angles2[2]) from time over speed ms
	if ( s->speed <= 0 || cg.time >= s->time + s->speed )
	{
		VectorCopy( s->angles, color );
		color[3] = s->angles2[2];
	}
	else
	{
		float t = ( cg.time - s->time ) / s->speed;
		if ( t < 0 )
			t = 0;
		for ( i = 0; i < 3; i++ )
			color[i] = s->pos.trDelta[i] + t * ( s->angles[i] - s->pos.trDelta[i] );
		color[3] = s->angles2[1] + t * ( s->angles2[2] - s->angles2[1] );
	}
	if ( color[3] > 0.0f )
		CG_FillRect( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, color );
}

/*
===============================================================================
CAPTION TEXT (SP's cg_text.cpp): a speech line's text, from the level's string package, shown two lines at a time
while it plays. The server sends "ct <sound> <length ms> <flags>" (flags 1: in a cinematic, 2: always shown) and
"cts" when a cinematic ends. cg_subtitles as SP's g_subtitles: 0 off, 1 all speech, 2 cinematics only.
===============================================================================
*/
#define MAX_CAPTION_LINES	32

static struct {
	int		time, nextTime, letterTime, currentLine, lines, y;
	char	text[MAX_CAPTION_LINES][256];
} cgCaption;

void CG_CaptionTextStop( void )
{
	cgCaption.time = 0;
}

static int CG_CaptionStringWithRetry( const char *ref, char *dest, int size )
{
	char		level[MAX_QPATH];
	const char	*map, *p;

	if ( ref[0] == '#' )	// the package name is already built in
		return trap->SE_GetStringTextString( ref + 1, dest, size ) ? (int)strlen( dest ) : 0;
	map = cgs.mapname;	// maps/<name>.bsp
	p = strrchr( map, '/' );
	Q_strncpyz( level, p ? p + 1 : map, sizeof( level ) );
	COM_StripExtension( level, level, sizeof( level ) );
	Q_strupr( level );
	if ( trap->SE_GetStringTextString( va( "%s_%s", level, ref ), dest, size ) && dest[0] )
		return (int)strlen( dest );
	if ( !Q_stricmp( level, "YAVIN1B" ) && trap->SE_GetStringTextString( va( "YAVIN1_%s", ref ), dest, size ) && dest[0] )
		return (int)strlen( dest );	// additional string file some levels need (SP)
	return 0;
}

static void CG_CaptionText( const char *str, int playingTimeMS, qboolean inCamera )
{
	const char	*s, *holds, *bestBreak, *lastGood;
	char		text[8192];
	int			i, holdTime, lengthInChars, fontHeight;
	const int	font = cgDC.Assets.qhMediumFont;
	const float	scale = trap->R_Language_IsAsian() ? 0.8f : 1.0f;

	holds = strrchr( str, '/' );
	if ( !holds )
		return;
	text[0] = 0;
	if ( !CG_CaptionStringWithRetry( holds + 1, text, sizeof( text ) ) )
		return;

	fontHeight = (int)( ( trap->R_Language_IsAsian() ? 1.4f : 1.0f ) * (float)trap->R_Font_HeightPixels( font, scale ) );
	cgCaption.time = cg.time;
	if ( inCamera )
		cgCaption.y = SCREEN_HEIGHT - ( ( 480 / 10 ) / 2 );	// a centred Y, in the lower bar
	else
		cgCaption.y = (int)( 0.88f * ( (float)SCREEN_HEIGHT - (float)fontHeight * 1.5f ) );	// above the HUD
	cgCaption.currentLine = 0;
	cgCaption.lines = 1;
	memset( cgCaption.text, 0, sizeof( cgCaption.text ) );

	// break it into lines
	i = 0;
	s = text;
	holds = s;
	lengthInChars = strlen( s );
	if ( !lengthInChars )
		lengthInChars = 1;
	cgCaption.letterTime = playingTimeMS / lengthInChars;
	bestBreak = s;
	while ( *s && i < MAX_CAPTION_LINES )
	{
		qboolean	trailingPunct;
		int			advance;
		unsigned int letter;

		lastGood = s;
		letter = trap->R_AnyLanguage_ReadCharFromString( s, &advance, &trailingPunct );
		s += advance;
		if ( letter == 32 && cgCaption.text[i][0] == '\0' )
		{	// a space at the start of a line
			holds++;
			continue;
		}
		if ( letter > 255 )
			Q_strcat( cgCaption.text[i], sizeof( cgCaption.text[i] ), va( "%c%c", letter >> 8, letter & 0xFF ) );
		else
			Q_strcat( cgCaption.text[i], sizeof( cgCaption.text[i] ), va( "%c", letter & 0xFF ) );
		if ( letter == '\n' )
		{	// explicit new line
			cgCaption.text[i][strlen( cgCaption.text[i] ) - 1] = '\0';
			i++;
			holds = s;
			bestBreak = s;
			cgCaption.lines++;
		}
		else if ( trap->R_Font_StrLenPixels( cgCaption.text[i], font, scale ) >= SCREEN_WIDTH )
		{	// reached the screen edge: cap the line after the last good break
			if ( !( letter > 255 && trailingPunct && !trap->R_Language_UsesSpaces() ) )
			{
				if ( bestBreak == holds )
					bestBreak = lastGood;	// no space or punctuation right across: break after the last good letter
				if ( bestBreak - holds >= 0 && bestBreak - holds < (int)sizeof( cgCaption.text[i] ) )
					cgCaption.text[i][bestBreak - holds] = '\0';
				holds = s = bestBreak;
				i++;
				cgCaption.lines++;
			}
		}
		if ( trailingPunct || letter == ' ' || ( letter > 255 && !trap->R_Language_UsesSpaces() ) )
			bestBreak = s;
	}
	if ( cgCaption.lines > MAX_CAPTION_LINES )
		cgCaption.lines = MAX_CAPTION_LINES;

	// how long each two lines stay up
	holdTime = strlen( cgCaption.text[0] );
	if ( cgCaption.lines > 1 )
		holdTime += strlen( cgCaption.text[1] );
	cgCaption.nextTime = cg.time + holdTime * cgCaption.letterTime;
}

void CG_CaptionText_f( void )
{
	int flags = atoi( CG_Argv( 3 ) );

	if ( !( flags & 2 ) )
	{	// the player's subtitle setting (SP's g_subtitles)
		if ( cg_subtitles.integer == 0 )
			return;
		if ( cg_subtitles.integer == 2 && !( flags & 1 ) )
			return;
	}
	CG_CaptionText( CG_Argv( 1 ), atoi( CG_Argv( 2 ) ), ( flags & 1 ) ? qtrue : qfalse );
}

void CG_DrawCaptionText( void )
{
	static const vec4_t	white = { 1, 1, 1, 1 };
	const int			font = cgDC.Assets.qhMediumFont;
	const float			scale = trap->R_Language_IsAsian() ? 0.8f : 1.0f;
	centity_t			*cent;
	const float			*color;
	int					i, x, y, w, fontHeight;
	qboolean			twoLines;

	if ( !cgCaption.time )
		return;
	cent = CG_CampaignCameraEnt();
	if ( cent && ( cent->currentState.generic1 & CAMF_SKIPPING ) )
	{
		cgCaption.time = 0;
		return;
	}
	if ( cgCaption.nextTime < cg.time )
	{
		cgCaption.currentLine += 2;
		if ( cgCaption.currentLine >= cgCaption.lines )
		{
			cgCaption.time = 0;
			return;
		}
		else
		{
			int holdTime = strlen( cgCaption.text[cgCaption.currentLine] );
			if ( cgCaption.currentLine + 1 < MAX_CAPTION_LINES )
				holdTime += strlen( cgCaption.text[cgCaption.currentLine + 1] );
			cgCaption.nextTime = cg.time + holdTime * cgCaption.letterTime;
		}
	}

	fontHeight = (int)( ( trap->R_Language_IsAsian() ? 1.4f : 1.0f ) * (float)trap->R_Font_HeightPixels( font, scale ) );
	twoLines = ( cgCaption.currentLine + 1 < MAX_CAPTION_LINES && cgCaption.text[cgCaption.currentLine + 1][0] ) ? qtrue : qfalse;
	y = cgCaption.y - ( (float)fontHeight * ( twoLines ? 1 : 0.5f ) );	// y was a centred position
	y -= trap->R_Language_IsAsian() ? 0 : 4;
	color = CG_CampaignUITextColor( CAMPAIGN_TEXT_CAPTION, white );	// SP's textcolor_caption (SET_CAPTIONTEXTCOLOR)
	trap->R_SetColor( color );
	for ( i = cgCaption.currentLine; i < cgCaption.currentLine + 2 && i < MAX_CAPTION_LINES; ++i )
	{
		w = trap->R_Font_StrLenPixels( cgCaption.text[i], font, scale );
		if ( w )
		{
			x = ( SCREEN_WIDTH - w ) / 2;
			trap->R_Font_DrawString( x, y, cgCaption.text[i], color, font, -1, scale );
			y += fontHeight;
		}
	}
	trap->R_SetColor( NULL );
}

/*
===============================================================================
IN-GAME VIDEO (SP's SET_VIDEO_PLAY / inGameCinematic)
The server sends "njkvid <name> <fade in> <fade out>". On a solo listen
server, hold the game clock for the movie, as OpenJK SP does.
===============================================================================
*/
static struct {
	int			handle;
	int			startTime;
	qboolean	fadeIn, fadeOut;
	qboolean	paused, captured;
} cgVideo = { -1 };

static void CG_CampaignVideoRelease( void )
{
	if ( cgVideo.captured )
	{
		cgVideo.captured = qfalse;
		trap->Key_SetCatcher( trap->Key_GetCatcher() & ~KEYCATCH_CGAME );
	}
	if ( cgVideo.paused )
	{
		cgVideo.paused = qfalse;
		if ( !(trap->Key_GetCatcher() & KEYCATCH_UI) )
			trap->Cvar_Set( "cl_paused", "0" );
		if ( cg_debugAnim.integer == -2 )
			Com_Printf( "CAMPVIDEO resume %d %d\n", cg.time, trap->Milliseconds() );
	}
}

static qboolean CG_CampaignVideoSolo( void )
{
	int i;
	if ( cgs.gametype != GT_SINGLE_PLAYER || !cgs.localServer || cg.demoPlayback )
		return qfalse;
	for ( i = 0; i < cgs.maxclients; ++i )
	{
		const clientInfo_t *ci = &cgs.clientinfo[i];
		if ( i != cg.clientNum && ci->infoValid && ci->botSkill < 0 )
			return qfalse;
	}
	return qtrue;
}

static void CG_CampaignVideoHold( void )
{
	int keys;
	char value[16];
	if ( !CG_CampaignVideoSolo() )
		return;
	// The listening client owns this pause. Do not take a menu's pause
	// or its keys. SV_CheckPaused independently checks for other players.
	keys = trap->Key_GetCatcher();
	trap->Cvar_VariableStringBuffer( "cl_paused", value, sizeof( value ) );
	if ( atoi( value ) || (keys & (KEYCATCH_CGAME | KEYCATCH_UI)) )
		return;
	cgVideo.captured = qtrue;
	trap->Key_SetCatcher( keys | KEYCATCH_CGAME );
	cgVideo.paused = qtrue;
	trap->Cvar_Set( "cl_paused", "1" );
	if ( cg_debugAnim.integer == -2 )
		Com_Printf( "CAMPVIDEO hold %d %d\n", cg.time, trap->Milliseconds() );
}

void CG_CampaignVideoStop( void )
{
	if ( cgVideo.handle >= 0 )
		trap->CIN_StopCinematic( cgVideo.handle );
	cgVideo.handle = -1;
	CG_CampaignVideoRelease();
}

void CG_CampaignVideo_f( void )
{
	char name[MAX_QPATH];

	CG_CampaignVideoStop();
	Q_strncpyz( name, CG_Argv( 1 ), sizeof( name ) );
	if ( !name[0] )
		return;
	if ( !strchr( name, '.' ) )
		Q_strcat( name, sizeof( name ), ".roq" );
	cgVideo.fadeIn = atoi( CG_Argv( 2 ) ) ? qtrue : qfalse;
	cgVideo.fadeOut = atoi( CG_Argv( 3 ) ) ? qtrue : qfalse;
	cgVideo.startTime = trap->Milliseconds();
	// This handle is advanced here, not by the standalone cinematic player.
	// CIN_system would switch cls.state away from the active game and stop
	// snapshots, including the script camera's skip and end commands.
	cgVideo.handle = trap->CIN_PlayCinematic( name, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0 );
	if ( cgVideo.handle >= 0 )
		CG_CampaignVideoHold();
}

qboolean CG_CampaignVideoPlaying( void )
{
	return cgVideo.handle >= 0 ? qtrue : qfalse;
}

// over everything else; qtrue while a video plays
qboolean CG_CampaignVideoDraw( void )
{
	centity_t *cent;
	e_status status;

	if ( cgVideo.handle < 0 )
		return qfalse;
	if ( cgVideo.paused && !CG_CampaignVideoSolo() )
		CG_CampaignVideoRelease();
	cent = CG_CampaignCameraEnt();
	if ( cent && ( cent->currentState.generic1 & CAMF_SKIPPING ) )
	{
		CG_CampaignVideoStop();
		return qfalse;
	}
	status = trap->CIN_RunCinematic( cgVideo.handle );
	// Non-looping movies release their handle on completion. Some clients
	// return FMV_IDLE after closing the file. Never draw the stale frame.
	if ( status == FMV_EOF || status == FMV_IDLE )
	{
		cgVideo.handle = -1;
		CG_CampaignVideoRelease();
		return qfalse;
	}
	trap->CIN_DrawCinematic( cgVideo.handle );
	if ( cgVideo.fadeIn )
	{
		const unsigned int elapsed = (unsigned int)trap->Milliseconds() - (unsigned int)cgVideo.startTime;
		if ( elapsed < 1000 )
		{
			vec4_t black = { 0, 0, 0, 0 };
			black[3] = 1.0f - elapsed / 1000.0f;
			CG_FillRect( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, black );
		}
	}
	return qtrue;
}
