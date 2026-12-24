/*
cg_expforce_ui.c - NicJK: the quick slots, the bar and the wheel of the expanded Force powers (g_expandedforcepowers).

	bind mouse4 "+expandedforceslot 1"		the power of cg_expandedForceSlot1, for as long as the key is down
	bind mouse3 "+expandedforcewheel"		the mouse chooses while the key is down, letting it go takes what is picked

The wheel is no menu: a key catcher would let go of every key, and the player would stop walking. The engine gives it the way of the
mouse instead (nicjk_cgext 4). With another engine expandedforcenext and expandedforceprev move the pick.
*/
#include "cg_expforce.h"
#include "hud_tribes.h"

#define NUM_SLOTS		8
#define WHEEL_ENTRIES	8
#define WHEEL_PAGES		( 1 + EFW_NUM + MAX_EXPFORCE / WHEEL_ENTRIES + 1 )
#define WHEEL_RADIUS	110
#define WHEEL_DEAD		24			// of the mouse's way, 100 at most: closer to the middle nothing is picked

typedef struct xfPage_s {
	int			category;			// -1 = the quick slots
	int			part, parts;
	int			num, nets[WHEEL_ENTRIES];
} xfPage_t;

static struct {
	qboolean	open, mouse;		// mouse: the engine tells its way
	int			page, numPages;
	int			pick;				// -1 = nothing
	xfPage_t	pages[WHEEL_PAGES];
} wheel;

static vmCvar_t *const slotCvars[NUM_SLOTS] = { &cg_expandedForceSlot1, &cg_expandedForceSlot2, &cg_expandedForceSlot3, &cg_expandedForceSlot4,
	&cg_expandedForceSlot5, &cg_expandedForceSlot6, &cg_expandedForceSlot7, &cg_expandedForceSlot8 };
static char				slotDown[NUM_SLOTS][EXPFORCE_ID];	// what the key of the slot holds
static const char		*slotKeys[NUM_SLOTS];
static int				slotKeysAsked;
static int				toldKey;		// the key that is down since he was told something

static vec4_t	white = { 1, 1, 1, 1 }, grey = { 0.6f, 0.6f, 0.6f, 1 }, red = { 0.95f, 0.25f, 0.2f, 1 };

/*
	the quick slots
*/

/* "" = empty. A config file may have put anything there: only a proper name goes on */
static const char *SlotId( int slot )
{
	const char *id = slotCvars[slot]->string;
	return BG_ExpForce_GoodId( id ) ? id : "";
}

/* the number in the first argument, -1 = none */
static int SlotArg( void )
{
	const int n = atoi( CG_Argv( 1 ) );
	return n >= 1 && n <= NUM_SLOTS ? n - 1 : -1;
}

/* the system repeats a key that is held, and each time its binding runs again: once is enough. (0 = not from a key) */
static void Tell( int key, const char *text )
{
	if ( !key || key != toldKey )
	{
		trap->Print( "%s\n", text );
	}
	toldKey = key;
}

static void KeyUp( int key )
{
	if ( key == toldKey )
	{
		toldKey = 0;
	}
}

/* the binding adds the key's number and the time. The number goes on to the engine's command, it watches the key */
void CG_ExpandedForceSlotDown_f( void )
{
	const int slot = SlotArg(), key = atoi( CG_Argv( 2 ) );

	if ( slot < 0 )
	{
		trap->Print( "usage: +expandedforceslot <1 to %d>\n", NUM_SLOTS );
		return;
	}
	if ( !CG_ExpForce_On() )
	{
		Tell( key, "This server has no expanded Force powers" );
		return;
	}
	if ( !SlotId( slot )[0] )
	{
		Tell( key, va( "Quick slot %d is empty", slot + 1 ) );
		return;
	}
	Q_strncpyz( slotDown[slot], SlotId( slot ), sizeof( slotDown[slot] ) );
	CG_ExpForce_Choose( BG_ExpForce_NetByName( slotDown[slot] ) );
	trap->SendConsoleCommand( va( "+expandedforce %s %d\n", slotDown[slot], key ) );
}

/* (with its name: another power that is held goes on) */
void CG_ExpandedForceSlotUp_f( void )
{
	const int slot = SlotArg();

	KeyUp( atoi( CG_Argv( 2 ) ) );
	if ( slot >= 0 && slotDown[slot][0] )
	{
		trap->SendConsoleCommand( va( "-expandedforce %s\n", slotDown[slot] ) );
		slotDown[slot][0] = 0;
	}
}

/* expandedforceslot <1-8> [power | none] */
void CG_ExpandedForceSlot_f( void )
{
	const int	slot = SlotArg();
	char		id[EXPFORCE_ID + 1];

	if ( slot < 0 )
	{
		trap->Print( "usage: expandedforceslot <1 to %d> [a power's name | none]\n", NUM_SLOTS );
		return;
	}
	Q_strncpyz( id, CG_Argv( 2 ), sizeof( id ) );
	if ( !id[0] )
	{
		trap->Print( "Quick slot %d: %s\n", slot + 1, SlotId( slot )[0] ? SlotId( slot ) : "empty" );
		return;
	}
	Q_strlwr( id );
	if ( !BG_ExpForce_GoodId( id ) )
	{
		trap->Print( "That is no name of a power\n" );
		return;
	}
	trap->Cvar_Set( va( "cg_expandedForceSlot%d", slot + 1 ), strcmp( id, "none" ) ? id : "" );
}

/*
	one power on the screen
*/
static expForceAvailable_t Available( int net )
{
	const expForceDef_t *d = BG_ExpForce_Net( net );
	const playerState_t	*ps = &cg.snap->ps;

	if ( d && ( ( d->saber && ( ps->weapon != WP_SABER || ps->saberInFlight || ps->saberHolstered == 2 ) )
		|| ( d->saber == EFR_THROW && ( ps->saberHolstered || !cgs.clientinfo[ps->clientNum].saber[1].model[0] ) ) || ( d->afterBlockMs && !CG_ExpForce_Parried( d->afterBlockMs ) ) )
		&& CG_ExpForce_Permission( net ) == EFP_OK && CG_ExpForce_CooldownLeft( net ) <= 0 )
	{	// grey, as without enough Force
		return EFA_FORCE;
	}
	return BG_ExpForce_Available( CG_ExpForce_Permission( net ), CG_ExpForce_CooldownLeft( net ), cg.snap->ps.fd.forcePower,
		d ? BG_ExpForce_StartCost( d, CG_ExpForce_CostScale() ) : 0 );
}

static void Edge( float x, float y, float w, float h, const float *color )
{
	const float side = cgs.widthRatioCoef;

	CG_FillRect( x, y, w, 1, color );
	CG_FillRect( x, y + h - 1, w, 1, color );
	CG_FillRect( x, y, side, h, color );
	CG_FillRect( x + w - side, y, side, h, color );
}

static void Centered( float x, float y, float scale, vec4_t color, const char *text )
{
	CG_Text_Paint( x - CG_Text_Width( text, scale, FONT_SMALL ) * 0.5f, y, scale, color, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
}

/* its picture, and over it how it stands */
static void DrawPower( int net, float x, float y, float size )
{
	const expForceAvailable_t	state = Available( net );
	const int					left = CG_ExpForce_CooldownLeft( net );
	const float					w = size * cgs.widthRatioCoef;
	const vec4_t				cover = { 0, 0, 0, 0.65f };

	CG_ExpForce_Icon( net, x, y, size, state == EFA_NO ? 0.35f : 1 );
	if ( state == EFA_NO )
	{
		CG_FillRect( x, y, w, size, cover );
	}
	else if ( state == EFA_COOLDOWN )
	{
		const float h = size * CG_ExpForce_CooldownPart( net );
		CG_FillRect( x, y + size - h, w, h, cover );
		Centered( x + w * 0.5f, y + size * 0.3f, size * 0.02f, white, va( left < 9950 ? "%.1f" : "%.0f", left * 0.001f ) );
	}
	else if ( state == EFA_FORCE )
	{
		Edge( x, y, w, size, red );
	}
	if ( state != EFA_NO && CG_ExpForce_Uses( net ) >= 0 )
	{	// in the lower right corner
		const char *uses = va( "%d", CG_ExpForce_Uses( net ) );
		CG_Text_Paint( x + w - CG_Text_Width( uses, size * 0.016f, FONT_SMALL ) - cgs.widthRatioCoef, y + size * 0.6f, size * 0.016f, white, uses, 0, 0,
			ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
	}
}

/*
	the bar (cg_expandedForceHud 2)
*/
static void DrawBar( void )
{
	const float	size = 24, step = ( size + 3 ) * cgs.widthRatioCoef, left = 320 - ( step * NUM_SLOTS - 3 * cgs.widthRatioCoef ) * 0.5f, y = 446;
	const int	now = trap->Milliseconds();
	int			i;

	if ( cg.snap->ps.clientNum != cg.clientNum || cg.forceSelectTime + WEAPON_SELECT_TIME > cg.time || cg.weaponSelectTime + WEAPON_SELECT_TIME > cg.time
		|| cg.invenSelectTime + WEAPON_SELECT_TIME > cg.time )
	{	// (the game's own selection is drawn there)
		return;
	}
	if ( !slotKeysAsked || now - slotKeysAsked > 500 || now < slotKeysAsked )
	{	// it goes through all keys
		slotKeysAsked = now;
		for ( i = 0; i < NUM_SLOTS; i++ )
		{
			const int key = trap->Key_GetKey( va( "+expandedforceslot %d", i + 1 ) );
			slotKeys[i] = key > 0 && key < MAX_KEYS ? keyCodeNames[key] : NULL;
		}
	}
	for ( i = 0; i < NUM_SLOTS; i++ )
	{
		const int net = BG_ExpForce_NetByName( SlotId( i ) );
		if ( !net )
		{
			continue;
		}
		DrawPower( net, left + step * i, y, size );
		if ( slotKeys[i] )
		{
			Centered( left + step * i + size * 0.5f * cgs.widthRatioCoef, y + size + 1, 0.35f, white, slotKeys[i] );
		}
	}
}

/*
	the wheel
*/
static void WheelMouse( qboolean open, float *x, float *y )
{
	*x = *y = 0;
	if ( wheel.mouse )
	{
		trap->ext.ExpForce_Wheel( open, x, y );
	}
}

static qboolean EngineHasWheel( void )
{
	char buf[16];

	trap->Cvar_VariableStringBuffer( "nicjk_cgext", buf, sizeof( buf ) );
	return atoi( buf ) >= 4 ? qtrue : qfalse;
}

static void AddToPages( int category, int net )
{
	xfPage_t *p = wheel.numPages ? &wheel.pages[wheel.numPages - 1] : NULL;

	if ( !p || p->category != category || p->num == WHEEL_ENTRIES )
	{
		const int part = p && p->category == category ? p->part + 1 : 0;
		if ( wheel.numPages == WHEEL_PAGES )
		{
			return;
		}
		p = &wheel.pages[wheel.numPages++];
		memset( p, 0, sizeof( *p ) );
		p->category = category;
		p->part = part;
	}
	p->nets[p->num++] = net;
}

/* first the quick slots, then the categories, and the page that has the chosen power is open */
static void MakePages( void )
{
	int i, k, category, net, found = -1;

	wheel.numPages = 0;
	for ( i = 0; i < NUM_SLOTS; i++ )
	{
		net = BG_ExpForce_NetByName( SlotId( i ) );
		if ( net && CG_ExpForce_Order( net ) >= 0 )
		{
			AddToPages( -1, net );
		}
	}
	for ( category = 0; category < EFW_NUM; category++ )
	{
		for ( net = 1; net <= BG_ExpForce_Count(); net++ )
		{
			if ( CG_ExpForce_Order( net ) >= 0 && BG_ExpForce_Net( net )->wheel == category )
			{
				AddToPages( category, net );
			}
		}
	}
	wheel.page = 0;
	wheel.pick = -1;
	for ( i = 0; i < wheel.numPages; i++ )
	{
		for ( k = i; k + 1 < wheel.numPages && wheel.pages[k + 1].category == wheel.pages[i].category; k++ );
		wheel.pages[i].parts = wheel.pages[k].part + 1;
		for ( k = 0; k < wheel.pages[i].num && found < 0; k++ )
		{
			if ( wheel.pages[i].nets[k] == CG_ExpForce_Selected() )
			{
				found = wheel.page = i;
				wheel.pick = wheel.mouse ? -1 : k;
			}
		}
	}
}

/* he plays himself, and nothing else has the keys or the mouse */
static qboolean MayChoose( void )
{
	char away[16];

	if ( !CG_ExpForce_On() || !cg.snap || cg.demoPlayback || cg.snap->ps.clientNum != cg.clientNum || cg.snap->ps.stats[STAT_HEALTH] <= 0
		|| cg.snap->ps.pm_type == PM_SPECTATOR || cg.snap->ps.pm_type == PM_INTERMISSION || ( cg.snap->ps.pm_flags & PMF_FOLLOW ) || trap->Key_GetCatcher()
		|| ( cg.snap->ps.eFlags & EF_ROTS_COMBAT ) )	// (under the rules of ROTS he has none of these powers)
	{
		return qfalse;
	}
	trap->Cvar_VariableStringBuffer( "com_unfocused", away, sizeof( away ) );
	return atoi( away ) ? qfalse : qtrue;
}

void CG_ExpForce_CloseWheel( void )
{
	float x, y;

	if ( wheel.open )
	{
		wheel.open = qfalse;
		WheelMouse( qfalse, &x, &y );
	}
}

/* in every frame, also when nothing is drawn: the engine takes the mouse back when it is not asked for a while */
void CG_ExpForce_WheelFrame( void )
{
	float x, y;

	if ( !wheel.open )
	{
		return;
	}
	if ( !MayChoose() )
	{
		CG_ExpForce_CloseWheel();
		return;
	}
	if ( wheel.mouse )
	{
		const int n = wheel.pages[wheel.page].num;

		WheelMouse( qtrue, &x, &y );
		// the first one is at the top, the others follow clockwise; the mouse counts y downwards
		wheel.pick = x * x + y * y < WHEEL_DEAD * WHEEL_DEAD ? -1
			: ( (int)floor( atan2( x, -y ) * n / ( 2 * M_PI ) + 0.5 ) + n ) % n;
	}
}

qboolean CG_ExpForce_WheelTurn( int way )
{
	if ( !wheel.open )
	{
		return qfalse;
	}
	if ( !wheel.mouse )
	{
		wheel.pick += way;
		if ( wheel.pick >= 0 && wheel.pick < wheel.pages[wheel.page].num )
		{
			return qtrue;
		}
	}
	wheel.page = ( wheel.page + way + wheel.numPages ) % wheel.numPages;
	wheel.pick = wheel.mouse ? -1 : way > 0 ? 0 : wheel.pages[wheel.page].num - 1;
	return qtrue;
}

void CG_ExpandedForceWheelDown_f( void )
{
	if ( !CG_ExpForce_On() )
	{
		Tell( atoi( CG_Argv( 1 ) ), "This server has no expanded Force powers" );
		return;
	}
	if ( wheel.open || !MayChoose() )
	{
		return;
	}
	wheel.mouse = EngineHasWheel();
	MakePages();
	if ( wheel.numPages )
	{
		wheel.open = qtrue;
		CG_ExpForce_WheelFrame();
	}
}

void CG_ExpandedForceWheelUp_f( void )
{
	int net;

	KeyUp( atoi( CG_Argv( 1 ) ) );
	CG_ExpForce_WheelFrame();
	if ( !wheel.open )
	{
		return;
	}
	net = wheel.pick < 0 ? 0 : wheel.pages[wheel.page].nets[wheel.pick];
	CG_ExpForce_CloseWheel();
	if ( net )
	{
		CG_ExpForce_Choose( net );
		if ( cg_expandedForceWheelUse.integer )
		{
			trap->SendConsoleCommand( va( "useforcepower %s\n", BG_ExpForce_NetName( net ) ) );
		}
	}
}

static void DrawWheel( void )
{
	const xfPage_t		*page = &wheel.pages[wheel.page];
	const vec4_t		back = { 0, 0, 0, 0.55f }, bright = { 1, 0.85f, 0.4f, 1 };
	const int			net = wheel.pick < 0 ? CG_ExpForce_Selected() : page->nets[wheel.pick];
	const expForceDef_t	*d = BG_ExpForce_Net( net );
	const char			*title = page->category < 0 ? "quick slots" : bgExpForceWheelNames[page->category];
	int					i;

	for ( i = 0; i < page->num; i++ )
	{
		const double	turn = 2 * M_PI * i / page->num;
		const float		size = i == wheel.pick ? 40 : 32;
		const float		x = 320 + (float)sin( turn ) * WHEEL_RADIUS * cgs.widthRatioCoef, y = 240 - (float)cos( turn ) * WHEEL_RADIUS;
		const float		w = ( size + 4 ) * cgs.widthRatioCoef;

		CG_FillRect( x - w * 0.5f, y - size * 0.5f - 2, w, size + 4, back );
		DrawPower( page->nets[i], x - size * 0.5f * cgs.widthRatioCoef, y - size * 0.5f, size );
		if ( i == wheel.pick )
		{
			Edge( x - w * 0.5f, y - size * 0.5f - 2, w, size + 4, bright );
		}
	}
	Centered( 320, 240 - WHEEL_RADIUS - 46, 0.5f, white, page->parts > 1 ? va( "%s  %d / %d", title, page->part + 1, page->parts ) : title );
	if ( d )
	{
		const expForceAvailable_t	state = Available( net );
		const int					cost = BG_ExpForce_StartCost( d, CG_ExpForce_CostScale() );
		const float					room = 160 * cgs.widthRatioCoef, width = CG_Text_Width( d->name, 0.55f, FONT_SMALL );

		Centered( 320, 216, width > room ? 0.55f * room / width : 0.55f, wheel.pick < 0 ? grey : white, d->name );
		if ( cost )
		{
			Centered( 320, 246, 0.45f, state == EFA_FORCE ? red : grey, va( "%d Force", cost ) );
		}
		if ( state == EFA_NO )
		{
			Centered( 320, 258, 0.45f, grey, bgExpForcePermissionNames[CG_ExpForce_Permission( net )] );
		}
		else if ( state == EFA_COOLDOWN )
		{
			Centered( 320, 258, 0.45f, grey, va( "%.1f s", CG_ExpForce_CooldownLeft( net ) * 0.001f ) );
		}
	}
}

/* from CG_DrawExpandedForce: he is alive, and the server has the powers */
void CG_ExpForce_DrawExtras( void )
{
	if ( cg_expandedForceHud.integer >= 2 )
	{
		DrawBar();
	}
	if ( wheel.open )
	{
		DrawWheel();
	}
}
