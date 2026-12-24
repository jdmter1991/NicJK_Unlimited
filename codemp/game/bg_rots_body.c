/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code, based on OpenJK.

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

#include "qcommon/q_shared.h"
#include "bg_public.h"
#include "bg_local.h"
#include "bg_rots_body.h"

#ifdef _GAME
	#include "g_local.h"
#elif _CGAME
	#include "cgame/cg_local.h"
#endif

#define MAX_BODIES		48
#define MAX_STRANGERS	256

static rotsBody_t	bodies[MAX_BODIES];
static int			numBodies;
static byte			skeletons[MAX_BODIES];		// 0 = not looked up yet, 1 = there, 2 = missing

// models that are no such body, so that each is looked up on the disc only once
static char			strangers[MAX_STRANGERS][MAX_QPATH];
static int			numStrangers;

static void Body_ParseLine( rotsBody_t *body, const char *line )
{
	const char *p = line, *word = COM_ParseExt( &p, qfalse );

	if ( !Q_stricmp( word, "name" ) )
	{
		Q_strncpyz( body->title, COM_ParseExt( &p, qfalse ), sizeof( body->title ) );
	}
	else if ( !Q_stricmp( word, "class" ) )
	{
		Q_strncpyz( body->className, COM_ParseExt( &p, qfalse ), sizeof( body->className ) );
	}
	else if ( !Q_stricmp( word, "standin" ) )
	{
		Q_strncpyz( body->standIn, COM_ParseExt( &p, qfalse ), sizeof( body->standIn ) );
	}
	else if ( !Q_stricmp( word, "cape" ) )
	{
		Q_strncpyz( body->cape, COM_ParseExt( &p, qfalse ), sizeof( body->cape ) );
	}
	else if ( !Q_stricmp( word, "hilts" ) )
	{
		while ( body->numHilts < ROTS_BODY_HILTS && ( word = COM_ParseExt( &p, qfalse ) )[0] )
		{
			Q_strncpyz( body->hilts[body->numHilts++], word, sizeof( body->hilts[0] ) );
		}
	}
	else if ( !Q_stricmp( word, "bone" ) && body->numCopies < ROTS_BODY_COPIES )
	{
		Q_strncpyz( body->copies[body->numCopies].bone, COM_ParseExt( &p, qfalse ), sizeof( body->copies[0].bone ) );
		Q_strncpyz( body->copies[body->numCopies].copy, COM_ParseExt( &p, qfalse ), sizeof( body->copies[0].copy ) );
		body->numCopies++;
	}
}

static const rotsBody_t *Body_Load( const char *folder )
{
	char			text[8192], *line, *next;
	fileHandle_t	f = 0;
	rotsBody_t		*body = &bodies[numBodies];
	int				len;

	if ( numBodies >= MAX_BODIES )
	{
		return NULL;
	}
	len = trap->FS_Open( va( "models/players/%s/rots.cfg", folder ), &f, FS_READ );
	if ( !f )
	{
		return NULL;
	}
	if ( len <= 0 || len >= (int)sizeof( text ) )
	{
		trap->FS_Close( f );
		return NULL;
	}
	trap->FS_Read( text, len, f );
	text[len] = 0;
	trap->FS_Close( f );

	memset( body, 0, sizeof( *body ) );
	Q_strncpyz( body->folder, folder, sizeof( body->folder ) );
	for ( line = text; line; line = next )
	{
		next = strchr( line, '\n' );
		if ( next )
		{
			*next++ = 0;
		}
		Body_ParseLine( body, line );
	}
	if ( !body->className[0] || !body->standIn[0] )
	{
		Com_Printf( S_COLOR_YELLOW "models/players/%s/rots.cfg names no %s\n", folder, body->className[0] ? "standin" : "class" );
		return NULL;
	}
	numBodies++;
	return body;
}

const rotsBody_t *BG_RotsBody( const char *modelName )
{
	const rotsBody_t	*body;
	char				folder[MAX_QPATH], *slash;
	int					i;

	if ( !modelName || !modelName[0] )
	{
		return NULL;
	}
	Q_strncpyz( folder, modelName, sizeof( folder ) );
	slash = strchr( folder, '/' );
	if ( slash )
	{
		*slash = 0;
	}
	for ( i = 0; i < numBodies; i++ )
	{
		if ( !Q_stricmp( bodies[i].folder, folder ) )
		{
			return &bodies[i];
		}
	}
	for ( i = 0; i < numStrangers; i++ )
	{
		if ( !Q_stricmp( strangers[i], folder ) )
		{
			return NULL;
		}
	}
	body = Body_Load( folder );
	if ( !body && numStrangers < MAX_STRANGERS )
	{
		Q_strncpyz( strangers[numStrangers++], folder, sizeof( strangers[0] ) );
	}
	return body;
}

static qboolean File_Read( const char *path, char *out, int size )
{
	fileHandle_t	f = 0;
	int				len = trap->FS_Open( path, &f, FS_READ );

	if ( !f )
	{
		return qfalse;
	}
	if ( len >= size && size )
	{
		trap->FS_Read( out, size, f );
	}
	trap->FS_Close( f );
	return (qboolean)( len >= size );
}

qboolean BG_RotsBody_HasSkeleton( const rotsBody_t *body )
{
	const int	i = body - bodies;
	char		head[8 + 2 * MAX_QPATH];			// ident, version, name of the model, name of the skeleton

	if ( !skeletons[i] )
	{
		skeletons[i] = 2;
		if ( File_Read( va( "models/players/%s/model.glm", body->folder ), head, sizeof( head ) ) )
		{
			head[sizeof( head ) - 1] = '\0';
			if ( File_Read( va( "%s.gla", head + 8 + MAX_QPATH ), NULL, 0 ) )
			{
				skeletons[i] = 1;
			}
		}
	}
	return (qboolean)( skeletons[i] == 1 );
}

/*
===============================================================================

SKELETONS

===============================================================================
*/

#define MAX_RIGS		16
#define MAX_RIG_CLIPS	4096

static rotsRig_t	rigs[MAX_RIGS];		// also the skeletons without a clips.txt, with numClips 0
static int			numRigs;

static int QDECL Rig_CompareClips( const void *a, const void *b )
{
	return Q_stricmp( ( (const rotsRigClip_t *)a )->name, ( (const rotsRigClip_t *)b )->name );
}

static char *Rig_ReadText( const char *path )
{
	fileHandle_t	f = 0;
	int				len = trap->FS_Open( path, &f, FS_READ );
	char			*text = NULL;

	if ( !f )
	{
		return NULL;
	}
	if ( len > 0 && len < 1024 * 1024 )
	{
		text = (char *)malloc( len + 1 );
	}
	if ( text )
	{
		trap->FS_Read( text, len, f );
		text[len] = 0;
	}
	trap->FS_Close( f );
	return text;
}

static void Rig_ParseLine( rotsRig_t *rig, const char *line )
{
	rotsRigClip_t	clip;
	char		format[32];

	if ( !Q_strncmp( line, "//", 2 ) || sscanf( line, "step %d", &rig->step ) == 1 || rig->numClips >= MAX_RIG_CLIPS )
	{
		return;
	}
	memset( &clip, 0, sizeof( clip ) );
	Com_sprintf( format, sizeof( format ), "%%%ds %%d %%d %%d", MAX_QPATH - 1 );
	if ( sscanf( line, format, clip.name, &clip.first, &clip.count, &clip.ticks ) == 4 && clip.first >= 0 && clip.count > 0 )
	{
		rig->clips[rig->numClips++] = clip;
	}
}

static void Rig_Load( rotsRig_t *rig )
{
	char *text = Rig_ReadText( va( "%s/clips.txt", rig->folder ) ), *line, *next;
	int lines = 0;

	if ( !text )
	{
		return;
	}
	for ( line = text; ( line = strchr( line, '\n' ) ) != NULL; line++ )
	{
		lines++;
	}
	rig->clips = (rotsRigClip_t *)malloc( ( lines + 1 ) * sizeof( rotsRigClip_t ) );
	for ( line = text; line && rig->clips; line = next )
	{
		next = strchr( line, '\n' );
		if ( next )
		{
			*next++ = 0;
		}
		Rig_ParseLine( rig, line );
	}
	free( text );
	if ( rig->step <= 0 )
	{
		rig->numClips = 0;
	}
	qsort( rig->clips, rig->numClips, sizeof( rotsRigClip_t ), Rig_CompareClips );
}

const rotsRig_t *BG_RotsRig( const char *glaName )
{
	char		folder[MAX_QPATH], *slash;
	rotsRig_t	*rig;
	int			i;

	if ( !glaName || !glaName[0] )
	{
		return NULL;
	}
	Q_strncpyz( folder, glaName, sizeof( folder ) );
	slash = strrchr( folder, '/' );
	if ( slash )
	{
		*slash = 0;
	}
	for ( i = 0; i < numRigs; i++ )
	{
		if ( !Q_stricmp( rigs[i].folder, folder ) )
		{
			return rigs[i].numClips ? &rigs[i] : NULL;
		}
	}
	if ( numRigs >= MAX_RIGS )
	{
		return NULL;
	}
	rig = &rigs[numRigs++];
	memset( rig, 0, sizeof( *rig ) );
	Q_strncpyz( rig->folder, folder, sizeof( rig->folder ) );
	Rig_Load( rig );
	return rig->numClips ? rig : NULL;
}

const rotsRigClip_t *BG_RotsRigClip( const rotsRig_t *rig, const char *name )
{
	int low = 0, high = rig->numClips - 1;

	while ( low <= high )
	{
		int middle = ( low + high ) / 2, order = Q_stricmp( name, rig->clips[middle].name );

		if ( !order )
		{
			return &rig->clips[middle];
		}
		if ( order < 0 )
		{
			high = middle - 1;
		}
		else
		{
			low = middle + 1;
		}
	}
	return NULL;
}

void BG_RotsFreeRigs( void )
{
	while ( numRigs > 0 )
	{
		free( rigs[--numRigs].clips );
	}
}
