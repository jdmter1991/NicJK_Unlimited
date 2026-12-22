// Compiled into ui_main.c so a stock or customized menu package can use
// the same campaign selector without replacing multiplayer arena lists.
#include "../game/bg_campaign_maps.h"

extern menuDef_t Menus[MAX_MENUS];
extern int menuCount;

static const campaignMap_t academyMaps[] = {
	{ "yavin1", "Arrival on Yavin 4" },
	{ "yavin1b", "Jungle Approach" },
	{ "academy1", "Academy Welcome" },
	{ "yavin2", "Training Grounds" },
	{ "t1_sour", "Tatooine - Mercenaries" },
	{ "t1_surprise", "Tatooine - Droid Recovery" },
	{ "t1_fatal", "Bakura" },
	{ "t1_danger", "Blenjeel" },
	{ "t1_rail", "Corellia" },
	{ "t1_inter", "Interdiction" },
	{ "academy2", "Hoth Briefing" },
	{ "hoth2", "Hoth Wasteland" },
	{ "hoth3", "Echo Base" },
	{ "academy3", "Saber Training" },
	{ "t2_rancor", "Nar Kreeta" },
	{ "t2_trip", "Zonju V" },
	{ "t2_wedge", "Kril'dor" },
	{ "t2_rogue", "Coruscant" },
	{ "t2_dpred", "Dosuun" },
	{ "academy4", "Vjun Briefing" },
	{ "vjun1", "Vjun Approach" },
	{ "vjun2", "Bast Castle" },
	{ "vjun3", "Castle Summit" },
	{ "academy5", "Saber Construction" },
	{ "t3_rift", "Chandrila" },
	{ "t3_stamp", "Tanaab" },
	{ "t3_hevil", "Yalara" },
	{ "t3_byss", "Byss" },
	{ "t3_bounty", "Ord Mantell" },
	{ "academy6", "Taspir Briefing" },
	{ "taspir1", "Taspir Approach" },
	{ "taspir2", "Taspir Facility" },
	{ "kor1", "Korriban" },
	{ "kor2", "Tomb of Ragnos" },
};

static void Campaign_Color( vec4_t color, float r, float g, float b, float a ) {
	color[0] = r;
	color[1] = g;
	color[2] = b;
	color[3] = a;
}

static itemDef_t *Campaign_Button( menuDef_t *menu, const char *name, const char *label,
	const char *action, int x, int y, int w, int h, float scale, qboolean center, int tone ) {
	itemDef_t *item;
	if ( !menu || menu->itemCount >= MAX_MENUITEMS )
		return NULL;
	item = UI_Alloc( sizeof(*item) );
	if ( !item )
		return NULL;
	Item_Init( item );
	item->parent = menu;
	item->window.name = String_Alloc( name );
	item->type = ITEM_TYPE_BUTTON;
	item->window.flags = WINDOW_VISIBLE | WINDOW_FORECOLORSET;
	item->window.rectClient.x = x;
	item->window.rectClient.y = y;
	item->window.rectClient.w = w;
	item->window.rectClient.h = h;
	item->window.style = WINDOW_STYLE_FILLED;
	Campaign_Color( item->window.backColor, .065f, .125f, .19f, .96f );
	Campaign_Color( item->window.foreColor, .78f, .89f, 1, 1 );
	if ( tone == 1 ) {
		Campaign_Color( item->window.backColor, .11f, .23f, .34f, 1 );
		Campaign_Color( item->window.foreColor, 1, .78f, .32f, 1 );
	} else if ( tone == 2 ) {
		Campaign_Color( item->window.backColor, .045f, .085f, .14f, 1 );
	} else if ( tone == 3 ) {
		Campaign_Color( item->window.foreColor, .46f, .52f, .61f, 1 );
	}
	item->text = String_Alloc( label );
	item->iMenuFont = 3;
	item->textscale = scale;
	item->textalignment = center ? ITEM_ALIGN_CENTER : ITEM_ALIGN_LEFT;
	item->textalignx = center ? w * .5f : 9;
	item->textaligny = 1;
	if ( action )
		item->action = String_Alloc( action );
	else
		item->window.flags |= WINDOW_DECORATION;
	menu->items[menu->itemCount++] = item;
	return item;
}

static void Campaign_Page( qboolean outcast ) {
	const campaignMap_t *list = outcast ? outcastMaps : academyMaps;
	const int count = outcast ? ARRAY_LEN( outcastMaps ) : ARRAY_LEN( academyMaps );
	const int rows = (count + 1) / 2;
	int available = 0;
	menuDef_t *menu = &Menus[menuCount++];
	Menu_Init( menu );
	menu->window.name = outcast ? "campaign_outcast" : "campaign";
	menu->fullScreen = qtrue;
	menu->window.style = WINDOW_STYLE_FILLED;
	Campaign_Color( menu->window.backColor, .015f, .033f, .065f, 1 );
	Campaign_Color( menu->focusColor, 1, .8f, .22f, 1 );
	menu->onESC = "close all ; open main";
	Campaign_Button( menu, "heading", "CAMPAIGN   /   SELECT A MAP", NULL, 26, 10, 588, 26, .92f, qtrue, 2 );
	Campaign_Button( menu, "academy", "JEDI ACADEMY", outcast ? "close all ; open campaign" : NULL,
		26, 42, 290, 26, .90f, qtrue, outcast ? 0 : 1 );
	Campaign_Button( menu, "outcast", "JEDI OUTCAST", outcast ? NULL : "close all ; open campaign_outcast",
		324, 42, 290, 26, .90f, qtrue, outcast ? 1 : 0 );
	for ( int i = 0; i < count; ++i ) {
		fileHandle_t file = 0;
		const campaignMap_t *entry = &list[i];
		const int len = trap->FS_Open( va("maps/%s.bsp", entry->map), &file, FS_READ );
		const qboolean found = file && len > 0;
		if ( file )
			trap->FS_Close( file );
		if ( found )
			++available;
		Campaign_Button( menu, entry->map, va("%02d    %s", i+1, entry->title),
			found ? va("close all ; exec \"set g_gametype 5; map %s\"", entry->map) : NULL,
			i < rows ? 26 : 324, 78 + (i % rows) * 21, 290, 20, .73f, qfalse,
			found ? (i % rows % 2 ? 2 : 0) : 3 );
	}
	Campaign_Button( menu, "back", "BACK", menu->onESC, 26, 444, 110, 24, .80f, qtrue, 1 );
	Campaign_Button( menu, "count", available == count ? va("%d maps   /   Choose a mission to start", count) :
		va("%d of %d installed   /   Missing maps are dimmed", available, count),
		NULL, 144, 444, 470, 24, .74f, qtrue, 2 );
	Menu_PostParse( menu );
}

static void Campaign_InstallMenus( void ) {
	menuDef_t *mainMenu = Menus_FindByName("main");
	menuDef_t *create = Menus_FindByName("createserver");
	if ( !mainMenu || Menus_FindByName("campaign") || menuCount + 2 > MAX_MENUS )
		return;
	Campaign_Page( qfalse );
	Campaign_Page( qtrue );
	Campaign_Button( mainMenu, "campaignMaps", "CAMPAIGNS", "close all ; open campaign",
		235, 402, 170, 28, .94f, qtrue, 1 );
	Menu_UpdatePosition( mainMenu );
	if ( create ) {
		Campaign_Button( create, "campaignMaps", "CAMPAIGNS", "close all ; open campaign",
			500, 2, 130, 20, .70f, qtrue, 1 );
		Menu_UpdatePosition( create );
	}
}
