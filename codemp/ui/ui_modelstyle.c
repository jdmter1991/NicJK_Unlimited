/*
===========================================================================
Copyright (C) 2026, NicJK Unlimited contributors

This file is part of the NicJK Unlimited source code, which is based on OpenJK.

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

// ui_modelstyle.c -- the character menu shows the player models by the skeleton they move with
//
// A model.glm names its skeleton (GLA) in its header; a "skeleton MODEL GLA" line of per-model-anims-config.cfg gives a
// model another one, as in bg_animremap.c. The tabs of modelstyles.h set ui_modelStyle: 0 = all, else a modelStyle_t.

#include "ui_local.h"

typedef enum {
	STYLE_ALL,
	STYLE_JA,			// Jedi Academy's skeleton with its own moves, or with a set made from them (MovieDuels)
	STYLE_ROTS,			// Revenge of the Sith: its own skeletons, and its moves on Jedi Academy's
	STYLE_SWTOR,
	STYLE_WOW,
	STYLE_OTHER			// droids, animals, vehicles
} modelStyle_t;

#define MAX_LINES		256
#define GLM_NAMES		8			// ident, version; then the name of the model and that of its skeleton
#define PLAYERS			"models/players/"

static byte	styles[MAX_Q3PLAYERMODELS];		// beside uiInfo.q3HeadNames
static struct {
	char	model[MAX_QPATH], gla[MAX_QPATH];
} lines[MAX_LINES];
static int	numLines;

static int File_Read( const char *path, char *out, int size )
{
	fileHandle_t	f = 0;
	int				length = trap->FS_Open( path, &f, FS_READ );

	if ( !f )
	{
		return 0;
	}
	length = Com_Clampi( 0, size - 1, length );
	trap->FS_Read( out, length, f );
	trap->FS_Close( f );
	out[length] = '\0';
	return length;
}

static qboolean File_Exists( const char *path )
{
	fileHandle_t	f = 0;

	trap->FS_Open( path, &f, FS_READ );
	if ( f )
	{
		trap->FS_Close( f );
	}
	return (qboolean)( f != 0 );
}

// Before the list of models is made
void UI_ModelStyle_Begin( void )
{
	static char	text[128 * 1024];
	const char	*p = text, *token;

	numLines = 0;
	memset( styles, 0, sizeof( styles ) );
	if ( !File_Read( "per-model-anims-config.cfg", text, sizeof( text ) ) )
	{
		return;
	}
	COM_BeginParseSession( "per-model-anims-config.cfg" );
	while ( numLines < MAX_LINES )
	{
		token = COM_ParseExt( &p, qtrue );
		if ( !token[0] )
		{
			break;
		}
		if ( !Q_stricmp( token, "skeleton" ) )
		{
			Q_strncpyz( lines[numLines].model, COM_ParseExt( &p, qfalse ), sizeof( lines[0].model ) );
			Q_strncpyz( lines[numLines].gla, COM_ParseExt( &p, qfalse ), sizeof( lines[0].gla ) );
			if ( lines[numLines].model[0] && lines[numLines].gla[0] )
			{
				numLines++;
			}
		}
		SkipRestOfLine( &p );
	}
}

// The skeleton by a line of the file: an exact name goes before "name*", and the last of equal lines counts.
static const char *Line_Find( const char *model )
{
	const char	*found = NULL;
	qboolean	exact = qfalse;
	int			i;

	for ( i = 0; i < numLines; i++ )
	{
		const int		length = strlen( lines[i].model );
		const qboolean	group = (qboolean)( lines[i].model[length - 1] == '*' );

		if ( group ? ( exact || Q_stricmpn( lines[i].model, model, length - 1 ) ) : Q_stricmp( lines[i].model, model ) )
		{
			continue;
		}
		found = lines[i].gla;
		exact = (qboolean)!group;
	}
	return ( found && File_Exists( va( "%s.gla", found ) ) ) ? found : NULL;
}

static modelStyle_t Style_OfSkeleton( const char *gla )
{
	const char	*folder = Q_stristr( gla, PLAYERS );

	if ( !folder )
	{
		return STYLE_OTHER;
	}
	folder += strlen( PLAYERS );
	if ( !Q_stricmpn( folder, "rots_rig_", 9 ) || !Q_stricmpn( folder, "_humanoid_rots", 14 ) )
	{
		return STYLE_ROTS;
	}
	if ( !Q_stricmpn( folder, "_humanoid_swtor", 15 ) || Q_stristr( folder, "swtor" ) )
	{
		return STYLE_SWTOR;
	}
	if ( !Q_stricmpn( folder, "_humanoid_wow", 13 ) || !Q_stricmpn( folder, "wow_", 4 ) )
	{
		return STYLE_WOW;
	}
	return Q_stricmpn( folder, "_humanoid", 9 ) ? STYLE_OTHER : STYLE_JA;
}

// The style of a folder of models/players
int UI_ModelStyle_Of( const char *model )
{
	char		head[GLM_NAMES + 2 * MAX_QPATH + 1];
	const char	*gla = Line_Find( model );

	if ( !gla )
	{
		if ( File_Read( va( PLAYERS "%s/model.glm", model ), head, sizeof( head ) ) < (int)sizeof( head ) - 1 || memcmp( head, "2LGM", 4 ) )
		{
			return STYLE_OTHER;
		}
		gla = head + GLM_NAMES + MAX_QPATH;
	}
	return Style_OfSkeleton( gla );
}

void UI_ModelStyle_Set( int head, int style )
{
	if ( head >= 0 && head < MAX_Q3PLAYERMODELS )
	{
		styles[head] = (byte)style;
	}
}

// Does the menu show this entry of uiInfo.q3HeadNames?
qboolean UI_ModelStyle_Shown( int head )
{
	return (qboolean)( ui_modelStyle.integer <= STYLE_ALL || ui_modelStyle.integer > STYLE_OTHER || styles[head] == ui_modelStyle.integer );
}

// A tab was clicked. shown: the name at a place of the list as it is now, "" behind its end. The player's own model stays
// marked if it is in the new list, and stays his model if it is not.
void UI_ModelStyle_Choose( int style, const char *( *shown )( int index, int *actual ) )
{
	menuDef_t	*menu = Menu_GetFocused();
	itemDef_t	*item = menu ? Menu_FindItemByName( menu, "headlist" ) : NULL;
	char		model[MAX_QPATH];
	int			i, actual, place = -1;

	trap->Cvar_Set( "ui_modelStyle", va( "%i", style ) );
	trap->Cvar_Update( &ui_modelStyle );
	trap->Cvar_VariableStringBuffer( "model", model, sizeof( model ) );
	for ( i = 0; i < MAX_Q3PLAYERMODELS; i++ )
	{
		const char	*name = shown( i, &actual );

		if ( !name[0] )
		{
			break;
		}
		if ( !Q_stricmp( name, model ) )
		{
			place = i;
			break;
		}
	}
	uiInfo.q3SelectedHead = place;
	trap->Cvar_Set( "ui_selectedModelIndex", va( "%i", place ) );
	trap->Cvar_Update( &ui_selectedModelIndex );
	if ( item && item->type == ITEM_TYPE_LISTBOX && item->typeData.listbox )
	{
		item->cursorPos = item->typeData.listbox->cursorPos = Q_max( place, 0 );
		item->typeData.listbox->startPos = 0;
	}
}
