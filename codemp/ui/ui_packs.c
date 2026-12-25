/*
ui_packs.c - NicJK: the options for the fighters of Revenge of the Sith and for the effects and powers of The Old Republic are grey as long as
their packages are missing. NicJK does not bring them: the player makes them with nicjk/tools from his own copies of the two games.

The menus (newmenu_tab2.menu, newmenu_tab4.menu) ask these cvars:
	ui_rotsPack			1 = the fights of Revenge of the Sith are there
	ui_rotsForceKey		what the key of the stun does for the player's model: the dark side has lightning there
	ui_swtorPack		1 = the package of The Old Republic is there
	ui_swtorRows		1 = it is there, and the expanded powers are on
	ui_swtorReload		1 = it is there, and this player runs a server
*/
#include "ui_local.h"
#include "ui_packs.h"
#include "ui_shared.h"

// one file that each of them surely has
#define ROTS_FILE	"ext_data/rots/rots.dat"
#define SWTOR_FILE	"ext_data/swtorfx.cfg"

static char	keyModel[MAX_QPATH];

static qboolean Is_There( const char *path )
{
	fileHandle_t	f = 0;
	const int		len = trap->FS_Open( path, &f, FS_READ );

	if ( f )
	{
		trap->FS_Close( f );
	}
	return (qboolean)( f && len > 0 );
}

// The classes of rots.dat that have lightning in place of the stun (tools/rots, variants.py and the game's own program)
static qboolean Has_Lightning( const char *className )
{
	static const char *const	dark[] = { "Vader", "Dooku", "Chancellor", "AnakinDark", "CinDralligDark" };
	int							i;

	for ( i = 0; i < (int)ARRAY_LEN( dark ); i++ )
	{
		if ( !Q_stricmp( className, dark[i] ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

// The line "class" of models/players/<model>/rots.cfg. qfalse = this model is no fighter of Revenge of the Sith.
static qboolean Class_OfModel( const char *model, char *out, int size )
{
	char			text[8192], folder[MAX_QPATH], *slash;
	const char		*p = text, *token;
	fileHandle_t	f = 0;
	int				len;

	out[0] = '\0';
	Q_strncpyz( folder, model, sizeof( folder ) );
	slash = strchr( folder, '/' );
	if ( slash )
	{
		*slash = '\0';
	}
	len = trap->FS_Open( va( "models/players/%s/rots.cfg", folder ), &f, FS_READ );
	if ( !f )
	{
		return qfalse;
	}
	len = Com_Clampi( 0, sizeof( text ) - 1, len );
	trap->FS_Read( text, len, f );
	trap->FS_Close( f );
	text[len] = '\0';

	COM_BeginParseSession( "rots.cfg" );
	while ( ( token = COM_ParseExt( &p, qtrue ) )[0] )
	{
		if ( !Q_stricmp( token, "class" ) )
		{
			Q_strncpyz( out, COM_ParseExt( &p, qfalse ), size );
			return qtrue;
		}
		SkipRestOfLine( &p );
	}
	return qfalse;
}

static void Name_ForceKey( void )
{
	char		className[64];
	menuDef_t	*menu = Menus_FindByName( "newmenu_tab2" );
	itemDef_t	*item = menu ? Menu_FindItemByName( menu, "newmenu_options_tab_2_page_3_forcekey_name" ) : NULL;

	if ( item )
	{
		item->textRect.w = 0;		// the place of the new name is worked out anew
	}
	if ( !Class_OfModel( keyModel, className, sizeof( className ) ) )
	{	// nobody of them: both, so that the key can be chosen before the fighter
		trap->Cvar_Set( "ui_rotsForceKey", "Lightning or Stun:" );
		return;
	}
	trap->Cvar_Set( "ui_rotsForceKey", Has_Lightning( className ) ? "Lightning:" : "Stun:" );
}

void UI_Packs_Init( void )
{
	trap->Cvar_Set( "ui_rotsPack", Is_There( ROTS_FILE ) ? "1" : "0" );
	trap->Cvar_Set( "ui_swtorPack", Is_There( SWTOR_FILE ) ? "1" : "0" );
	trap->Cvar_VariableStringBuffer( "model", keyModel, sizeof( keyModel ) );
	Name_ForceKey();
	UI_Packs_Refresh();
}

void UI_Packs_Refresh( void )
{
	static int	shown = -1, running = -1;
	char		model[MAX_QPATH];
	int			rows, server;

	trap->Cvar_VariableStringBuffer( "model", model, sizeof( model ) );
	if ( Q_stricmp( model, keyModel ) )
	{
		Q_strncpyz( keyModel, model, sizeof( keyModel ) );
		Name_ForceKey();
	}
	rows = trap->Cvar_VariableValue( "ui_swtorPack" ) && trap->Cvar_VariableValue( "g_expandedforcepowers" );
	if ( rows != shown )
	{
		shown = rows;
		trap->Cvar_Set( "ui_swtorRows", rows ? "1" : "0" );
	}
	server = trap->Cvar_VariableValue( "ui_swtorPack" ) && trap->Cvar_VariableValue( "sv_running" );
	if ( server != running )
	{
		running = server;
		trap->Cvar_Set( "ui_swtorReload", server ? "1" : "0" );
	}
}
