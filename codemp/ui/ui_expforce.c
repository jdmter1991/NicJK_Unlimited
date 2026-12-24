/*
ui_expforce.c - NicJK: the pages "Powers" and "Keys" of the options tab FORCE (newmenu_tab4.menu): the expanded Force powers of the server
(g_expandedforcepowers), which of them this player may use, their keys and the quick slots.

Which powers there are comes from the server's config strings, as in the client module (cg_expforce.c). What only that module is told it
leaves in two cvars:
	cg_expforceState		<hash of the powers> <classes> <a letter for each power, see expForcePermission_t> <sv_serverid>
	cg_expforceCooldowns	<trap->Milliseconds, 0 while the game stands> <ms left of the shared cooldown> <number>:<ms left> ...
*/
#include "ui_local.h"
#include "ui_expforce.h"
#include "game/bg_expforce.h"

#define TAB				"newmenu_tab4"
#define SERVER_BUTTON	"options_tab_4_page_2_button"
#define LIST			"tab4_power_list"
#define NUM_SLOTS		8
#define PAGE_USABLE		( EFW_NUM + 1 )		// ui_expforce_page: 0 = all, then the categories, then this

void Item_RunScript( itemDef_t *item, const char *s );		// ui_shared.c

static qboolean		on, connected, differs;	// differs: the files here are not the server's
static char			rules[4][EXPFORCE_NAMES + 8];
static float		cooldownScale, rangeScale, costScale;
static int			rows[MAX_EXPFORCE], numRows;	// the server's numbers
static char			chosen[EXPFORCE_ID];
static char			letters[MAX_EXPFORCE + 1];	// "" = the server has not said it
static int			waits[MAX_EXPFORCE + 1];	// ms until it is ready, 0 or less = it is
static char			keyNames[MAX_EXPFORCE + 1][24];
static int			icons[MAX_EXPFORCE + 1];	// -1 = not asked yet, 0 = drawn here
static int			refreshed, keysRead;		// 0 = at once

/* "" = empty. A config file may have put anything there: only a proper name goes on */
static const char *SlotId( int slot )
{
	static char id[EXPFORCE_ID + 1];		// (one longer than a name may be, so that a cut one is not taken)

	trap->Cvar_VariableStringBuffer( va( "cg_expandedForceSlot%d", slot ), id, sizeof( id ) );
	return BG_ExpForce_GoodId( id ) ? id : "";
}

static void SlotNames( void )
{
	int slot, i;

	for ( slot = 1; slot <= NUM_SLOTS; slot++ )
	{
		const char *id = SlotId( slot );
		if ( id[0] && !bgNumExpForce )
		{	// on no server with powers: only for their names
			BG_ExpForce_LoadFiles();
		}
		i = id[0] ? BG_ExpForce_Find( id ) : -1;
		trap->Cvar_Set( va( "ui_expforce_slotname%d", slot ), va( "%d  %s", slot, !id[0] ? "empty" : i >= 0 ? bgExpForce[i].name : id ) );
	}
}

/*
	what the server has
*/
static void ReadRules( void )
{
	static char	big[BIG_INFO_STRING];
	char		now[4][EXPFORCE_NAMES + 8], profile[EXPFORCE_ID] = "default";
	int			i, version = 0, mode = 0, count = 0, has = 0;
	unsigned	hash = 0;

	big[0] = 0;
	trap->GetConfigString( CS_SERVERINFO, big, sizeof( big ) );
	connected = big[0] ? qtrue : qfalse;
	sscanf( Info_ValueForKey( big, "njkx" ), "%*d %*d %*d %*d %*d %*d %*f %*d %*d %*d %*d %*d %d", &has );	// (other mods use these strings for something else)
	for ( i = 0; i < 4; i++ )
	{
		now[i][0] = 0;
		if ( has )
		{
			trap->GetConfigString( CS_NICJK_EXPFORCE + i, now[i], sizeof( now[i] ) );
		}
	}
	if ( !strcmp( now[0], rules[0] ) && !strcmp( now[1], rules[1] ) && !strcmp( now[2], rules[2] ) && !strcmp( now[3], rules[3] ) )
	{
		return;
	}
	memcpy( rules, now, sizeof( rules ) );
	cooldownScale = rangeScale = costScale = 1;
	on = ( sscanf( rules[0], "%d %x %d %47s %d %f %f %f", &version, &hash, &mode, profile, &count, &cooldownScale, &rangeScale, &costScale ) >= 5
		&& version == 1 ) ? qtrue : qfalse;
	BG_ExpForce_Clear();
	differs = qfalse;
	if ( on )
	{
		BG_ExpForce_LoadFiles();
		BG_ExpForce_Activate( mode, profile );
		differs = ( BG_ExpForce_ReadList( rules[1], rules[2], rules[3] ) || BG_ExpForce_Hash() != hash ) ? qtrue : qfalse;
	}
	memset( icons, -1, sizeof( icons ) );
	keysRead = 0;
	SlotNames();
}

static void ReadState( void )
{
	static char		big[BIG_INFO_STRING];
	char			text[640 + EXPFORCE_COOLDOWNS * 12], had[MAX_EXPFORCE + 1] = "", map[16] = "";
	const char		*p;
	unsigned		hash = 0, ours = 1;
	int				classes, i, net, left, written = 0, all = 0, gone;

	letters[0] = 0;
	trap->Cvar_VariableStringBuffer( "cg_expforceState", text, sizeof( text ) );
	if ( sscanf( text, "%x %d %255s %15s", &hash, &classes, had, map ) == 4 && sscanf( rules[0], "%*d %x", &ours ) == 1 && hash == ours )
	{
		big[0] = 0;
		trap->GetConfigString( CS_SYSTEMINFO, big, sizeof( big ) );
		if ( !strcmp( map, Info_ValueForKey( big, "sv_serverid" ) ) )
		{	// (else it is of another map or server with the same powers)
			Q_strncpyz( letters, had, sizeof( letters ) );
		}
	}
	trap->Cvar_VariableStringBuffer( "cg_expforceCooldowns", text, sizeof( text ) );
	sscanf( text, "%d %d", &written, &all );
	gone = written ? trap->Milliseconds() - written : 0;
	for ( i = 0; i <= MAX_EXPFORCE; i++ )
	{
		waits[i] = all - gone;
	}
	for ( p = strchr( text, ' ' ); p; p = strchr( p + 1, ' ' ) )
	{
		if ( sscanf( p, "%d:%d", &net, &left ) == 2 && net >= 1 && net <= MAX_EXPFORCE && left > all )
		{
			waits[net] = left - gone;
		}
	}
}

/* an expForcePermission_t, -1 = the server has not said it */
static int Permission( int net )
{
	const int code = net >= 1 && net <= (int)strlen( letters ) ? letters[net - 1] - 'a' : -1;
	return code < EFP_NUM ? code : EFP_OK;
}

static int CooldownLeft( int net )
{
	return Q_max( 0, waits[BG_ExpForce_CooldownKey( net )] );
}

/* the number of the power that a key begins with, 0 = none */
static int BoundPower( const char *binding )
{
	char command[32], arg[EXPFORCE_ID];

	if ( sscanf( binding, " %31[+a-zA-Z] %47[a-zA-Z0-9_]", command, arg ) != 2 )
	{
		return 0;
	}
	if ( !Q_stricmp( command, "+expandedforceslot" ) )
	{
		return atoi( arg ) >= 1 && atoi( arg ) <= NUM_SLOTS ? BG_ExpForce_NetByName( SlotId( atoi( arg ) ) ) : 0;
	}
	return !Q_stricmp( command, "+expandedforce" ) || !Q_stricmp( command, "useforcepower" ) ? BG_ExpForce_NetByName( arg ) : 0;
}

static void ReadKeys( void )
{
	char	binding[MAX_STRING_CHARS];
	int		key, net;

	memset( keyNames, 0, sizeof( keyNames ) );
	for ( key = 0; key < MAX_KEYS; key++ )
	{
		trap->Key_GetBindingBuf( key, binding, sizeof( binding ) );
		net = binding[0] ? BoundPower( binding ) : 0;
		if ( net && !keyNames[net][0] )
		{
			trap->Key_KeynumToStringBuf( key, keyNames[net], sizeof( keyNames[net] ) );
			Q_strupr( keyNames[net] );
		}
	}
}

/*
	the rows
*/
static const char *Name( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	return d ? d->name : BG_ExpForce_NetName( net );
}

/* its place in the list, -1 = not in it */
static int Order( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	const char			*id = BG_ExpForce_NetName( net ), *find = ui_expforce_find.string;
	const int			page = ui_expforce_page.integer, wheel = d ? d->wheel : EFW_NUM, may = Permission( net );

	if ( !id[0] || may == EFP_NOT_FOR || ( d && ( !( d->users & EFU_PLAYER ) || d->kind == EFK_CINEMATIC ) ) )
	{	// never his
		return -1;
	}
	if ( page == PAGE_USABLE ? may > EFP_OK : page > 0 && page != wheel + 1 )
	{
		return -1;
	}
	if ( find[0] && !Q_stristr( Name( net ), find ) && !Q_stristr( id, find ) )
	{
		return -1;
	}
	return wheel * 1000 + net;
}

/* the list box has a mark of its own: it stays with the power when the rows move */
static void MarkRow( int row )
{
	menuDef_t		*menu = Menus_FindByName( TAB );
	itemDef_t		*list = menu ? Menu_FindItemByName( menu, LIST ) : NULL;
	listBoxDef_t	*box = list && list->type == ITEM_TYPE_LISTBOX ? list->typeData.listbox : NULL;
	int				shown;

	if ( !box )
	{
		return;
	}
	shown = box->elementHeight > 0 ? (int)( ( list->window.rect.h - 2 ) / box->elementHeight ) : 0;
	list->cursorPos = box->cursorPos = row;
	if ( box->startPos > row )
	{
		box->startPos = row;
	}
	else if ( shown > 0 && row >= box->startPos + shown )
	{
		box->startPos = row - shown + 1;
	}
}

static void MakeRows( void )
{
	int now[MAX_EXPFORCE], orders[MAX_EXPFORCE], num = 0, net, i, mark = -1;

	for ( net = 1; on && net <= BG_ExpForce_Count(); net++ )
	{
		const int order = Order( net );
		if ( order < 0 )
		{
			continue;
		}
		for ( i = num++; i > 0 && orders[i - 1] > order; i-- )
		{
			now[i] = now[i - 1];
			orders[i] = orders[i - 1];
		}
		now[i] = net;
		orders[i] = order;
	}
	for ( i = 0; i < num; i++ )
	{
		if ( !Q_stricmp( BG_ExpForce_NetName( now[i] ), chosen ) )
		{
			mark = i;
		}
	}
	if ( mark >= 0 && num == numRows && !memcmp( now, rows, num * sizeof( now[0] ) ) )
	{
		return;
	}
	memcpy( rows, now, num * sizeof( now[0] ) );
	numRows = num;
	if ( mark < 0 )
	{
		mark = 0;
		Q_strncpyz( chosen, num ? BG_ExpForce_NetName( rows[0] ) : "", sizeof( chosen ) );
	}
	MarkRow( mark );
}

/* at most ten times in a second, the keys once */
static void Refresh( void )
{
	const int now = trap->Milliseconds() | 1;

	if ( refreshed && now - refreshed >= 0 && now - refreshed < 100 )
	{
		return;
	}
	refreshed = now;
	ReadRules();
	ReadState();
	if ( on && ( !keysRead || now - keysRead < 0 || now - keysRead >= 1000 ) )
	{
		keysRead = now;
		ReadKeys();
	}
	MakeRows();
}

int UI_ExpForce_Count( void )
{
	Refresh();
	return numRows;
}

static const char *Seconds( int ms )
{
	return va( ms % 1000 ? "%.1f s" : "%.0f s", ms * 0.001f );
}

const char *UI_ExpForce_Text( int index, int column )
{
	static const char *const	why[EFP_NUM] = { "ready", "not for you", "taken", "off here", "needs a grant", "boss only", "dark side", "light side", "other class", "off here" };
	const char					*text;
	int							net, may;

	if ( index < 0 || index >= numRows )
	{
		return "";
	}
	net = rows[index];
	may = Permission( net );
	switch ( column )
	{
	case 0:
		text = Name( net );
		break;
	case 1:
		text = may < 0 ? "?" : may == EFP_OK && CooldownLeft( net ) ? Seconds( CooldownLeft( net ) ) : why[may];
		break;
	default:
		text = keyNames[net];
		break;
	}
	return may > EFP_OK ? va( S_COLOR_GREY "%s", text ) : text;
}

void UI_ExpForce_Select( int index )
{
	if ( index >= 0 && index < numRows )
	{
		Q_strncpyz( chosen, BG_ExpForce_NetName( rows[index] ), sizeof( chosen ) );
	}
}

/*
	the chosen one below the list
*/

/* the same as in the game (CG_ExpForce_Icon) */
static void DrawIcon( int net, float x, float y, float size, int font )
{
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	const float			edge = uiInfo.uiDC.widthRatioCoef, w = size * edge, scale = size * 0.02f;
	vec4_t				back = { 0, 0, 0, 0 }, rim = { 1, 1, 1, 1 }, white = { 1, 1, 1, 1 };
	char				two[3];

	if ( icons[net] < 0 )
	{
		icons[net] = d && d->icon[0] ? trap->R_RegisterShaderNoMip( d->icon ) : 0;
		if ( !icons[net] )
		{
			icons[net] = trap->R_RegisterShaderNoMip( va( EXPFORCE_ICONS "/%s", BG_ExpForce_NetName( net ) ) );
		}
	}
	if ( icons[net] )
	{
		UI_DrawHandlePic( x, y, w, size, icons[net] );
		return;
	}
	BG_ExpForce_Square( d, BG_ExpForce_NetName( net ), back, rim, two );
	UI_FillRect( x, y, w, size, back );
	UI_FillRect( x, y, w, 1, rim );
	UI_FillRect( x, y + size - 1, w, 1, rim );
	UI_FillRect( x, y, edge, size, rim );
	UI_FillRect( x + w - edge, y, edge, size, rim );
	uiInfo.uiDC.drawText( x + ( w - uiInfo.uiDC.textWidth( two, scale, font ) ) * 0.5f, y + ( size - uiInfo.uiDC.textHeight( two, scale, font ) ) * 0.5f, scale,
		white, two, 0, 0, ITEM_TEXTSTYLE_NORMAL, font );
}

/* smaller when it is too long, and cut when it is still too long then */
static void Line( float x, float y, float width, float scale, vec4_t color, int font, const char *text )
{
	const float w = uiInfo.uiDC.textWidth( text, scale, font );

	uiInfo.uiDC.drawText( x, y, w > width ? scale * Q_max( width / w, 0.75f ) : scale, color, text, 0, (int)width + 1, ITEM_TEXTSTYLE_NORMAL, font );
}

/* "Damage" from "damage" */
static const char *Capital( const char *word )
{
	return va( "%c%s", toupper( (unsigned char)word[0] ), word[0] ? word + 1 : "" );
}

static void KeyAndSlots( int net, char *text, int size )
{
	const char	*id = BG_ExpForce_NetName( net );
	int			slot, found = 0;

	Q_strncpyz( text, keyNames[net][0] ? va( "Key %s", keyNames[net] ) : "No key", size );
	for ( slot = 1; slot <= NUM_SLOTS; slot++ )
	{
		if ( !Q_stricmp( SlotId( slot ), id ) )
		{
			Q_strcat( text, size, va( found++ ? ", %d" : " - quick slot %d", slot ) );
		}
	}
}

void UI_ExpForce_DrawDetail( const rectDef_t *rect, float scale, vec4_t color, int font )
{
	const float			size = 28, left = rect->x + size * uiInfo.uiDC.widthRatioCoef + 6, right = rect->x + rect->w - 10, step = ( rect->h - 30 ) * 0.25f;
	const int			net = BG_ExpForce_NetByName( chosen );
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	const int			may = Permission( net );
	vec4_t				red = { 1, 0.45f, 0.4f, 1 }, yellow = { 1, 0.82f, 0.42f, 1 };
	char				text[256];
	float				y = rect->y;
	int					i, found;

	if ( !numRows || !net )
	{
		Line( rect->x, y, right - rect->x, scale, color, font, !connected ? "Join a server to see its powers" : !on ? "This server has no expanded Force powers"
			: "No power fits" );
		return;
	}
	DrawIcon( net, rect->x, y, size, font );
	Line( left, y, right - left, scale, color, font, d ? va( "%s - %s", d->name, Capital( bgExpForceWheelNames[d->wheel] ) ) : BG_ExpForce_NetName( net ) );
	if ( d )
	{
		const int	wait = BG_ExpForce_Scale( d->cooldownMs, cooldownScale ), cost = BG_ExpForce_Scale( d->costStart, costScale ),
					tick = BG_ExpForce_Scale( d->costTick, costScale );

		Com_sprintf( text, sizeof( text ), "%s", d->kind != EFK_CHANNEL && d->castMs > 0 ? va( "Cast %s", Seconds( d->castMs ) ) : d->kind != EFK_CHANNEL ? "At once"
			: d->hold ? "Hold the key" : va( "Channel %s", Seconds( d->channelMs ) ) );
		Q_strcat( text, sizeof( text ), d->kind == EFK_PROJECTILE ? " - it flies" : "" );
		Q_strcat( text, sizeof( text ), wait ? va( " - cooldown %s", Seconds( wait ) ) : " - no cooldown" );
		Q_strcat( text, sizeof( text ), d->charges > 1 ? va( ", %d uses", d->charges ) : "" );
		Line( left, y + 14, right - left, scale, color, font, text );

		Com_sprintf( text, sizeof( text ), cost || !tick ? "Force %d" : "Force", cost );
		if ( tick )
		{
			Q_strcat( text, sizeof( text ), va( "%s %d every %s", cost ? " and" : "", tick, Seconds( d->tickMs ) ) );
		}
		Q_strcat( text, sizeof( text ), d->target == EFT_SELF ? " - on yourself" : va( " - range %.0f", d->range * rangeScale ) );
		Line( rect->x, y + 30, right - rect->x, scale, color, font, text );

		Q_strncpyz( text, d->side == FORCE_DARKSIDE ? "Dark side" : d->side == FORCE_LIGHTSIDE ? "Light side" : "Both sides", sizeof( text ) );
		for ( i = found = 0; bgExpForceClassNames[i]; i++ )
		{
			if ( d->classes & ( 1 << i ) )
			{
				Q_strcat( text, sizeof( text ), va( "%s%s", found++ ? ", " : " - ", Capital( bgExpForceClassNames[i] ) ) );
			}
		}
		Line( rect->x, y + 30 + step, right - rect->x, scale, color, font, text );
	}
	else
	{
		Line( left, y + 14, right - left, scale, color, font, "You have no file for this one" );
	}
	KeyAndSlots( net, text, sizeof( text ) );
	Line( rect->x, y + 30 + step * 2, right - rect->x, scale, color, font, text );
	if ( may > EFP_OK )
	{
		Line( rect->x, y + 30 + step * 3, right - rect->x, scale, red, font, va( "This power %s", bgExpForcePermissionNames[may] ) );
	}
	else if ( differs )
	{
		Line( rect->x, y + 30 + step * 3, right - rect->x, scale, yellow, font, "Your files differ from the server's" );
	}
}

/*
	uiScript expforce <what>
*/
static void SetSlot( qboolean set )
{
	const int net = BG_ExpForce_NetByName( chosen );

	if ( set && ( !numRows || !net ) )
	{
		return;
	}
	trap->Cvar_Set( va( "cg_expandedForceSlot%d", Com_Clampi( 1, NUM_SLOTS, ui_expforce_slot.integer ) ), set ? BG_ExpForce_NetName( net ) : "" );
	keysRead = refreshed = 0;
	SlotNames();
}

void UI_ExpForce_Script( const char *what )
{
	if ( !Q_stricmp( what, "open" ) )
	{
		keysRead = refreshed = 0;
		memset( icons, -1, sizeof( icons ) );
		Refresh();
		SlotNames();
	}
	else if ( !Q_stricmp( what, "server" ) )
	{	// the page of the server's options, from the host menu
		menuDef_t *menu = Menus_ActivateByName( TAB );
		itemDef_t *button = menu ? Menu_FindItemByName( menu, SERVER_BUTTON ) : NULL;
		if ( button )
		{
			Item_RunScript( button, button->action );
		}
	}
	else if ( !Q_stricmp( what, "setslot" ) || !Q_stricmp( what, "clearslot" ) )
	{
		SetSlot( !Q_stricmp( what, "setslot" ) ? qtrue : qfalse );
	}
	else
	{
		Com_Printf( "unknown UI script expforce %s\n", what );
	}
}
