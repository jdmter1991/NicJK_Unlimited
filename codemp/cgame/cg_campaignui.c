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

// cg_campaignui.c -- NicJK campaign: SP's in-game campaign screens in the Campaign game mode (GT_SINGLE_PLAYER).
// The server keeps the level's state (game/g_campaign.c) and sends it in CS_CAMPAIGN_UI (game/bg_campaign.h); here
// it is drawn as SP's cgame draws it: the datapad's objectives (cg_info.cpp CG_DrawDataPadObjectives), the "New
// Objective Information" flash (cg_draw.cpp), the mission failed screen (cg_scoreboard.cpp CG_MissionFailed and
// ui/missionfailed.menu), the scroll text (cg_text.cpp CG_ScrollText), the end credits (cg_credits.cpp) and the
// script's HUD switch and text colours.

#include "cg_local.h"
#include "ui/ui_shared.h"
#include "game/bg_campaign.h"

extern displayContextDef_t cgDC;

#define CAMPAIGN_OBJ( n ) #n,
static const char *cgObjectiveNames[CAMPAIGN_MAX_OBJECTIVES] = { CAMPAIGN_OBJECTIVES };
#undef CAMPAIGN_OBJ
#define CAMPAIGN_MF( n ) "SP_INGAME_MISSIONFAILED_" #n,
static const char *cgMissionFailedTexts[CAMPAIGN_MAX_MISSIONFAILED] = { CAMPAIGN_MISSIONFAILED };
#undef CAMPAIGN_MF

// SP's SetTextColor names and their colours
static const struct {
	const char	*name;
	int			color;
} cgTextColorNames[] = {
	{ "BLACK", CT_BLACK }, { "RED", CT_RED }, { "GREEN", CT_GREEN }, { "YELLOW", CT_YELLOW },
	{ "BLUE", CT_BLUE }, { "CYAN", CT_CYAN }, { "MAGENTA", CT_MAGENTA }, { "WHITE", CT_WHITE }
};
static const char *cgTextColorKeys[CAMPAIGN_NUM_TEXTCOLORS] = { "cc", "tc", "sc" };

#define MAX_SCROLL_LINES	64
#define DISSOLVE_TIME		750		// SP's fDISSOLVE_SECONDS

static struct {
	char		cs[MAX_INFO_STRING];	// CS_CAMPAIGN_UI as last parsed
	qboolean	parsed;

	qboolean	display[CAMPAIGN_MAX_OBJECTIVES];
	int			status[CAMPAIGN_MAX_OBJECTIVES];
	int			updates;
	qboolean	hudOff, interfaceOff;
	qboolean	failed;
	int			failReason;
	qboolean	textColorSet[CAMPAIGN_NUM_TEXTCOLORS];
	vec4_t		textColor[CAMPAIGN_NUM_TEXTCOLORS];
	int			prisonersCur, prisonersMax;

	qboolean	infoUpdated;			// SP's missionInfo_Updated
	int			infoFlashTime;			// SP's cg.missionInfoFlashTime
	qboolean	showObjectives;			// the datapad's objectives are up

	int			scrollTime;				// SP's cg.scrollTextTime
	int			scrollLines;
	int			scrollWidth;			// SP's giScrollTextPixelWidth
	char		scrollText[MAX_SCROLL_LINES][256];

	int			dissolveTime;
} cgCUI;

static qhandle_t CG_CampaignFont( qhandle_t font )
{
	return font ? font : cgDC.Assets.qhMediumFont;
}

/*
===============================================================================
THE SERVER'S STATE (CS_CAMPAIGN_UI)
===============================================================================
*/
static void Mission_Parse( const char *cs );

static void CG_CampaignUIParse( void )
{
	const char	*cs, *v;
	int			i, updates, n;

	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return;
	cs = CG_ConfigString( CS_CAMPAIGN_UI );
	if ( !cs )
		cs = "";
	if ( cgCUI.parsed && !strcmp( cs, cgCUI.cs ) )
		return;
	Q_strncpyz( cgCUI.cs, cs, sizeof( cgCUI.cs ) );

	v = Info_ValueForKey( cs, "o" );
	n = (int)strlen( v );
	for ( i = 0; i < CAMPAIGN_MAX_OBJECTIVES; i++ )
	{
		const int c = ( i < n && v[i] >= '0' && v[i] <= '5' ) ? v[i] - '0' : 0;
		cgCUI.display[i] = ( c >= 3 ) ? qtrue : qfalse;
		cgCUI.status[i] = c % 3;
	}

	updates = atoi( Info_ValueForKey( cs, "u" ) );
	if ( cgCUI.parsed ? ( updates != cgCUI.updates ) : ( updates && cg.time - cgs.levelStartTime < 15000 ) )
	{	// SP's missionInfo_Updated (a player who comes in at the level start still sees the first objectives' flash)
		cgCUI.infoUpdated = qtrue;
		cgCUI.infoFlashTime = 0;
	}
	cgCUI.updates = updates;

	cgCUI.hudOff = !Q_stricmp( Info_ValueForKey( cs, "h" ), "0" ) ? qtrue : qfalse;
	cgCUI.interfaceOff = !Q_stricmp( Info_ValueForKey( cs, "i" ), "0" ) ? qtrue : qfalse;
	v = Info_ValueForKey( cs, "mf" );
	cgCUI.failed = v[0] ? qtrue : qfalse;
	cgCUI.failReason = atoi( v );

	for ( i = 0; i < CAMPAIGN_NUM_TEXTCOLORS; i++ )
	{
		int c;

		v = Info_ValueForKey( cs, cgTextColorKeys[i] );
		cgCUI.textColorSet[i] = v[0] ? qtrue : qfalse;
		VectorCopy4( colorTable[CT_WHITE], cgCUI.textColor[i] );	// SP: an unknown name is white
		for ( c = 0; c < (int)ARRAY_LEN( cgTextColorNames ); c++ )
		{
			if ( !Q_stricmp( v, cgTextColorNames[c].name ) )
			{
				VectorCopy4( colorTable[cgTextColorNames[c].color], cgCUI.textColor[i] );
				break;
			}
		}
	}
	cgCUI.prisonersCur = atoi( Info_ValueForKey( cs, "pc" ) );
	cgCUI.prisonersMax = atoi( Info_ValueForKey( cs, "pm" ) );
	cgCUI.parsed = qtrue;
	Mission_Parse( cs );
}

void CG_CampaignUIInit( void )
{
	CG_MissionClose();
	memset( &cgCUI, 0, sizeof( cgCUI ) );
}

// SP's cg_drawHUD / cg_drawStatus as the scripts set them (SET_HUD / SET_INTERFACE)
qboolean CG_CampaignUIHUDShown( void )
{
	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return qtrue;
	CG_CampaignUIParse();
	return ( cgCUI.hudOff || cgCUI.interfaceOff ) ? qfalse : qtrue;
}

// SP's textcolor_caption / center / scroll (which: campaignTextColor_t); the alpha stays the caller's (its fade)
const float *CG_CampaignUITextColor( int which, const float *color )
{
	static vec4_t out;

	if ( cgs.gametype != GT_SINGLE_PLAYER || which < 0 || which >= CAMPAIGN_NUM_TEXTCOLORS )
		return color;
	CG_CampaignUIParse();
	if ( !cgCUI.textColorSet[which] )
		return color;
	VectorCopy( cgCUI.textColor[which], out );
	out[3] = cgCUI.textColor[which][3] * color[3];
	return out;
}

/*
===============================================================================
OBJECTIVES - SP's datapad page (cg_info.cpp), held up with +campaign_objectives
===============================================================================
*/
static const short objectiveStartingYpos = 75;		// Y starting position for objective text
static const short objectiveStartingXpos = 60;		// X starting position for objective text
static const int objectiveTextBoxWidth = 500;		// Width (in pixels) of text box
static const int objectiveTextBoxHeight = 300;		// Height (in pixels) of text box
#define OBJ_GRAPHIC_SIZE 240

// the objective text has two %d (or %i) for SP's prisoner count: fill them in without using the text as a format
static void CG_CampaignPrisonerText( char *text, int size, int cur, int max )
{
	char	out[2048];
	int		o = 0, num = 0;
	const char *s;

	for ( s = text; *s && o < (int)sizeof( out ) - 16; s++ )
	{
		if ( s[0] == '%' && ( s[1] == 'd' || s[1] == 'i' ) && num < 2 )
		{
			o += Com_sprintf( out + o, sizeof( out ) - o, "%i", num++ ? max : cur );
			s++;
			continue;
		}
		out[o++] = *s;
	}
	out[o] = 0;
	Q_strncpyz( text, out, size );
}

// SP's ObjectivePrint_Line: one objective, broken into lines that fit the text box
static void CG_CampaignObjectiveLine( int objectIndex, int *missionYcnt, qboolean *bountyGraphic )
{
	const int	font = cgDC.Assets.qhMediumFont;
	const int	lineHeight = trap->R_Font_HeightPixels( font, 1.0f );
	char		text[2048];
	char		line[1024];
	const char	*s, *lineStart, *bestBreak;
	int			len;

	trap->SE_GetStringTextString( va( "OBJECTIVES_%s", cgObjectiveNames[objectIndex] ), text, sizeof( text ) );

	// A hack to be able to count prisoners
	if ( objectIndex == CAMPAIGN_T2_RANCOR_OBJ5 )
		CG_CampaignPrisonerText( text, sizeof( text ), cgCUI.prisonersCur, cgCUI.prisonersMax );

	lineStart = text;
	while ( *lineStart )
	{
		while ( *lineStart == ' ' )
			lineStart++;
		if ( !*lineStart )
			break;
		// the longest run of words that fits (measured at each word's end)
		bestBreak = NULL;
		for ( s = lineStart; ; s++ )
		{
			if ( *s != ' ' && *s )
				continue;
			len = Q_min( (int)( s - lineStart ), (int)sizeof( line ) - 1 );
			memcpy( line, lineStart, len );
			line[len] = 0;
			if ( bestBreak && trap->R_Font_StrLenPixels( line, font, 1.0f ) > objectiveTextBoxWidth )
				break;
			bestBreak = s;
			if ( !*s )
				break;
		}
		len = Q_min( (int)( bestBreak - lineStart ), (int)sizeof( line ) - 1 );
		memcpy( line, lineStart, len );
		line[len] = 0;
		trap->R_Font_DrawString( objectiveStartingXpos, objectiveStartingYpos + lineHeight * ( *missionYcnt ), line,
			colorTable[CT_WHITE], font, -1, 1.0f );
		( *missionYcnt )++;
		lineStart = bestBreak;
	}

	if ( objectIndex == CAMPAIGN_T3_BOUNTY_OBJ1 )
		*bountyGraphic = qtrue;
}

// SP's CG_DrawDataPadObjectives
static void CG_CampaignDrawObjectives( void )
{
	static const vec4_t	backColor = { 0.0f, 0.0f, 0.0f, 0.75f };
	const int	font = cgDC.Assets.qhMediumFont;
	const int	iYPixelsPerLine = trap->R_Font_HeightPixels( font, 1.0f );
	const short	titleXPos = objectiveStartingXpos - 22;		// X starting position for title text
	const short	titleYPos = objectiveStartingYpos - 23;		// Y starting position for title text
	const short	graphic_size = 16;							// Size (width and height) of graphic used to show status of objective
	const short	graphicXpos = objectiveStartingXpos - graphic_size - 8;	// Amount of X to backup from text starting position
	const short	graphicYOffset = ( iYPixelsPerLine - graphic_size ) / 2;	// Amount of Y to raise graphic so it's in the center of the text line
	char		text[1024] = { 0 };
	int			i, totalY, missionYcnt = 0;
	qboolean	bountyGraphic = qfalse;

	cgCUI.infoUpdated = qfalse;		// This will stop the text from flashing
	cgCUI.infoFlashTime = 0;

	// SP's datapad page is a full menu; here a panel over the game
	CG_FillRect( 16, titleYPos - 16, SCREEN_WIDTH - 32, objectiveTextBoxHeight + 60, backColor );

	// Title Text at the top
	trap->SE_GetStringTextString( "SP_INGAME_OBJECTIVES", text, sizeof( text ) );
	trap->R_Font_DrawString( titleXPos, titleYPos, text, colorTable[CT_TITLE], font, -1, 1.0f );

	// Print all active objectives
	for ( i = 0; i < CAMPAIGN_MAX_OBJECTIVES; i++ )
	{
		if ( !cgCUI.display[i] )
			continue;
		totalY = objectiveStartingYpos + ( iYPixelsPerLine * missionYcnt ) + ( iYPixelsPerLine / 2 );

		//	Draw graphics that show if mission has been accomplished or not
		trap->R_SetColor( colorTable[CT_BLUE3] );
		CG_DrawPic( graphicXpos, totalY - graphicYOffset, graphic_size, graphic_size, trap->R_RegisterShaderNoMip( "gfx/hud/objective_circle" ) );	// Circle in front
		if ( cgCUI.status[i] == CAMPAIGN_OBJ_STAT_SUCCEEDED )
			CG_DrawPic( graphicXpos, totalY - graphicYOffset, graphic_size, graphic_size, trap->R_RegisterShaderNoMip( "gfx/hud/message_on" ) );	// Center Dot
		trap->R_SetColor( NULL );

		// Print current objective text
		CG_CampaignObjectiveLine( i, &missionYcnt, &bountyGraphic );
	}

	if ( bountyGraphic )
	{
		trap->R_SetColor( NULL );
		CG_DrawPic( 355, 50, OBJ_GRAPHIC_SIZE, OBJ_GRAPHIC_SIZE, trap->R_RegisterShaderNoMip( "textures/system/viewscreen1" ) );
	}

	// No mission text?
	if ( !missionYcnt )
	{
		// Set the message a quarter of the way down and in the center of the text box
		const int messageYPosition = objectiveStartingYpos + ( objectiveTextBoxHeight / 4 );
		int messageXPosition;

		trap->SE_GetStringTextString( "SP_INGAME_OBJNONE", text, sizeof( text ) );
		messageXPosition = objectiveStartingXpos + ( objectiveTextBoxWidth / 2 ) - ( trap->R_Font_StrLenPixels( text, font, 1.0f ) / 2 );
		trap->R_Font_DrawString( messageXPosition, messageYPosition, text, colorTable[CT_WHITE], font, -1, 1.0f );
	}
}

// SP's "New Objective Information" (cg_draw.cpp CG_Draw2D)
static void CG_CampaignDrawInfoFlash( void )
{
	const int	font = cgDC.Assets.qhMediumFont;
	char		text[1024] = { 0 };
	int			w;

	if ( !cgCUI.infoUpdated || cg.snap->ps.stats[STAT_HEALTH] <= 0 )
		return;
	if ( !cgCUI.infoFlashTime )
		cgCUI.infoFlashTime = cg.time + cg_missionInfoFlashTime.integer;
	if ( cgCUI.infoFlashTime < cg.time )	// Time's up.  They didn't read it.
	{
		cgCUI.infoFlashTime = 0;
		cgCUI.infoUpdated = qfalse;
	}
	trap->SE_GetStringTextString( "SP_INGAME_NEW_OBJECTIVE_INFO", text, sizeof( text ) );
	w = trap->R_Font_StrLenPixels( text, font, 1.0f );
	trap->R_Font_DrawString( ( SCREEN_WIDTH / 2 ) - ( w / 2 ), 20, text, colorTable[CT_LTRED1], font, -1, 1.0f );
}

void CG_CampaignObjectivesDown_f( void )
{
	cgCUI.showObjectives = qtrue;
}

void CG_CampaignObjectivesUp_f( void )
{
	cgCUI.showObjectives = qfalse;
}

void CG_CampaignObjectives_f( void )
{
	cgCUI.showObjectives = !cgCUI.showObjectives;
}

/*
===============================================================================
MISSION FAILED - SP's missionfailed_menu, without its load buttons (the server starts the level again)
===============================================================================
*/
static void CG_CampaignDrawMissionFailed( void )
{
	static const vec4_t	backColor = { 0.015f, 0.015f, 0.229f, 0.5f };
	static const vec4_t	red = { 1, 0, 0, 1 };
	const int			bigFont = CG_CampaignFont( cgDC.Assets.qhBigFont );
	const char			*key;
	char				text[1024] = { 0 };
	int					w;

	// SP's CG_MissionFailed: the reason
	if ( cgCUI.failReason == -1 )	// Our HERO DIED!!!
		key = "SP_INGAME_MISSIONFAILED_PLAYER";
	else if ( cgCUI.failReason >= 0 && cgCUI.failReason < CAMPAIGN_MAX_MISSIONFAILED )
		key = cgMissionFailedTexts[cgCUI.failReason];
	else
		key = "SP_INGAME_MISSIONFAILED_UNKNOWN";

	// Top Background
	CG_FillRect( 50, 10, 540, 80, backColor );
	// Title
	trap->SE_GetStringTextString( "SP_INGAME_MISSIONFAILED", text, sizeof( text ) );
	w = trap->R_Font_StrLenPixels( text, bigFont, 1.0f );
	trap->R_Font_DrawString( ( SCREEN_WIDTH - w ) / 2, 20, text, red, bigFont, -1, 1.0f );
	// Text saying why you failed
	trap->SE_GetStringTextString( key, text, sizeof( text ) );
	w = trap->R_Font_StrLenPixels( text, bigFont, 0.7f );
	trap->R_Font_DrawString( ( SCREEN_WIDTH - w ) / 2, 60, text, red, bigFont, -1, 0.7f );
}

/*
===============================================================================
SCROLL TEXT - SP's cg_text.cpp CG_ScrollText / CG_DrawScrollText ("st <string key>")
===============================================================================
*/
static void CG_CampaignScrollText( const char *str, int iPixelWidth )
{
	static char	psText[8192];
	const int	font = cgDC.Assets.qhMediumFont;
	const char	*s, *holds, *psBestLineBreakSrcPos, *psLastGood_s;
	int			i;

	cgCUI.scrollWidth = iPixelWidth;
	if ( !trap->SE_GetStringTextString( str, psText, sizeof( psText ) ) )
	{
		trap->Print( "WARNING: CG_ScrollText given invalid text key :'%s'\n", str );
		return;
	}

	cgCUI.scrollTime = cg.time;
	cgCUI.scrollLines = 1;
	memset( cgCUI.scrollText, 0, sizeof( cgCUI.scrollText ) );

	s = psText;
	i = 0;
	holds = s;
	psBestLineBreakSrcPos = s;
	while ( *s )
	{
		qboolean	bIsTrailingPunctuation;
		int			iAdvanceCount;
		unsigned int uiLetter;
		char		*line = cgCUI.scrollText[i];
		const int	lineSize = (int)sizeof( cgCUI.scrollText[0] );

		psLastGood_s = s;
		uiLetter = trap->R_AnyLanguage_ReadCharFromString( s, &iAdvanceCount, &bIsTrailingPunctuation );
		s += iAdvanceCount;

		// concat onto string so far...
		if ( uiLetter == 32 && line[0] == '\0' )
		{
			holds++;
			continue;	// unless it's a space at the start of a line, in which case ignore it.
		}
		if ( uiLetter > 255 )
			Q_strcat( line, lineSize, va( "%c%c", uiLetter >> 8, uiLetter & 0xFF ) );
		else
			Q_strcat( line, lineSize, va( "%c", uiLetter & 0xFF ) );

		// record last-good linebreak pos...  (ie if we've just concat'd a punctuation point (western or asian) or space)
		if ( bIsTrailingPunctuation || uiLetter == ' ' )
			psBestLineBreakSrcPos = s;

		if ( uiLetter == '\n' )
		{	// explicit new line...
			line[strlen( line ) - 1] = '\0';	// kill the CR
			if ( ++i >= MAX_SCROLL_LINES )
				break;
			holds = s;
			cgCUI.scrollLines++;
		}
		else if ( trap->R_Font_StrLenPixels( line, font, 1.0f ) >= iPixelWidth )
		{	// reached screen edge, so cap off string at bytepos after last good position...
			if ( psBestLineBreakSrcPos == holds )
				psBestLineBreakSrcPos = psLastGood_s;	// force a break after last good letter
			if ( psBestLineBreakSrcPos - holds < lineSize )
				line[psBestLineBreakSrcPos - holds] = '\0';
			holds = s = psBestLineBreakSrcPos;
			if ( ++i >= MAX_SCROLL_LINES )
				break;
			cgCUI.scrollLines++;
		}
	}
	if ( cgCUI.scrollLines > MAX_SCROLL_LINES )
		cgCUI.scrollLines = MAX_SCROLL_LINES;

	CG_CaptionTextStop();	// No captions during scrolling
}

void CG_CampaignScrollText_f( void )
{
	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return;
	CG_CampaignScrollText( CG_Argv( 1 ), SCREEN_WIDTH - 16 );
}

// SP's CG_LCARSText_f: its cgame never drew the LCARS frame - only a console note, as here
void CG_CampaignLCARSText_f( void )
{
	trap->Print( "LCARS text (not drawn, as in SP): \"%s\"\n", CG_Argv( 1 ) );
}

#define SCROLL_LPM (1/50.0) // 1 line per 50 ms
static void CG_CampaignDrawScrollText( void )
{
	const int	font = cgDC.Assets.qhMediumFont;
	const int	fontHeight = (int)( 1.5f * (float)trap->R_Font_HeightPixels( font, 1.0f ) );	// taiwanese & japanese need 1.5 fontheight spacing
	const float	*color;
	int			i, x, y;

	if ( !cgCUI.scrollTime )
		return;

	// SP leaves textcolor_scroll unset (black, see-through) until a script sets it; here white then
	color = CG_CampaignUITextColor( CAMPAIGN_TEXT_SCROLL, colorTable[CT_WHITE] );
	trap->R_SetColor( color );

	y = (int)( SCREEN_HEIGHT - ( cg.time - cgCUI.scrollTime ) * SCROLL_LPM );

	// See if text has finished scrolling off screen
	if ( ( y + cgCUI.scrollLines * fontHeight ) < 1 )
	{
		cgCUI.scrollTime = 0;
		trap->R_SetColor( NULL );
		return;
	}

	for ( i = 0; i < cgCUI.scrollLines; ++i )
	{
		// Is this line off top of screen?
		if ( ( y + ( ( i + 1 ) * fontHeight ) ) < 1 )
		{
			y += fontHeight;
			continue;
		}
		// or past bottom of screen?
		else if ( y > SCREEN_HEIGHT )
			break;

		x = ( SCREEN_WIDTH - cgCUI.scrollWidth ) / 2;
		trap->R_Font_DrawString( x, y, cgCUI.scrollText[i], color, font, -1, 1.0f );
		y += fontHeight;
	}

	trap->R_SetColor( NULL );
}

/*
===============================================================================
END CREDITS - SP's cg_credits.cpp ("njkcredits"): the CREDITS_RAVEN string's cards, then its lines scrolling up;
at the end the client goes back to the main menu (SP: "disconnect")
===============================================================================
*/
#define fCARD_FADESECONDS		1.0f	// fade up time, also fade down time
#define fCARD_SUSTAINSECONDS	2.0f	// hold time before fade down
#define fLINE_SECONDTOSCROLLUP	15.0f	// how long one line takes to scroll up the screen

#define MAX_LINE_BYTES		2048
#define CREDITS_POOL		32768
#define MAX_CREDIT_CARDS	64
#define MAX_CREDIT_LINES	512
#define MAX_CREDIT_SUBS		1024

typedef struct {
	int			iLine;
	const char	*text;
	int			firstSub, numSubs;	// a card's names, a dotted line's right-hand names
	qboolean	done;				// scrolled off the top
} creditItem_t;

static struct {
	qboolean		running;
	int				iStartTime;
	char			pool[CREDITS_POOL];
	int				poolUsed;
	creditItem_t	cards[MAX_CREDIT_CARDS];
	int				numCards, curCard, cardTime;
	creditItem_t	lines[MAX_CREDIT_LINES];
	int				numLines;
	const char		*subs[MAX_CREDIT_SUBS];
	int				numSubs;
	vec4_t			color;
} cgCredits;

static const char *CG_CreditsStore( const char *s )
{
	const int len = (int)strlen( s ) + 1;
	char *out;

	if ( cgCredits.poolUsed + len > CREDITS_POOL )
		return "";
	out = cgCredits.pool + cgCredits.poolUsed;
	memcpy( out, s, len );
	cgCredits.poolUsed += len;
	return out;
}

static const char *Capitalize( const char *psTest )
{
	static char sTemp[MAX_LINE_BYTES];

	Q_strncpyz( sTemp, psTest, sizeof( sTemp ) );
	Q_strupr( sTemp );	// capitalise titles
	return sTemp;
}

// cope with hyphenated names and initials (awkward gits)...
static qboolean CountsAsWhiteSpaceForCaps( unsigned char c )
{
	return ( isspace( c ) || c == '-' || c == '.' || c == '(' || c == ')' || c == '\'' ) ? qtrue : qfalse;
}

static const char *UpperCaseFirstLettersOnly( const char *psTest )
{
	static char sTemp[MAX_LINE_BYTES];
	char *p;

	Q_strncpyz( sTemp, psTest, sizeof( sTemp ) );
	Q_strlwr( sTemp );
	p = sTemp;
	while ( *p )
	{
		while ( *p && CountsAsWhiteSpaceForCaps( *p ) ) p++;
		if ( *p )
		{
			*p = toupper( (unsigned char)*p );
			while ( *p && !CountsAsWhiteSpaceForCaps( *p ) ) p++;
		}
	}

	// now restore any weird stuff...
	p = strstr( sTemp, " Mc" );	// eg "Mcfarrell" should be "McFarrell"
	if ( p && isalpha( (unsigned char)p[3] ) )
		p[3] = toupper( (unsigned char)p[3] );
	p = strstr( sTemp, " O'" );	// eg "O'flaherty" should be "O'Flaherty"
	if ( p && isalpha( (unsigned char)p[3] ) )
		p[3] = toupper( (unsigned char)p[3] );
	p = strstr( sTemp, "Lucasarts" );
	if ( p )
		p[5] = 'A';	// capitalise the 'A' in LucasArts (jeez...)
	return sTemp;
}

// sort entries by their last name (starts at back of string and moves forward until start or just before whitespace)
static const char *CG_CreditsSurname( const char *s )
{
	const char *p = s + strlen( s );
	while ( p > s && !isspace( (unsigned char)p[-1] ) )
		p--;
	return p;
}

static int QDECL CG_CreditsSortBySurname( const void *a, const void *b )
{
	return Q_stricmp( CG_CreditsSurname( *(const char * const *)a ), CG_CreditsSurname( *(const char * const *)b ) );
}

// a "title;name;name..." line: the first part as the item's text, the rest as its (sorted) names
static void CG_CreditsSplit( creditItem_t *item, const char *sLine, qboolean capitalizeTitle )
{
	char		part[MAX_LINE_BYTES];
	const char	*p = sLine;

	item->text = NULL;
	item->firstSub = cgCredits.numSubs;
	item->numSubs = 0;
	while ( *p )
	{
		const char	*semi = strchr( p, ';' );
		const int	len = semi ? (int)( semi - p ) : (int)strlen( p );

		Q_strncpyz( part, p, Q_min( len + 1, (int)sizeof( part ) ) );
		p += len;
		if ( *p == ';' )
			p++;
		if ( !item->text || !item->text[0] )
			item->text = CG_CreditsStore( capitalizeTitle ? Capitalize( part ) : part );
		else if ( cgCredits.numSubs < MAX_CREDIT_SUBS )
		{
			cgCredits.subs[cgCredits.numSubs++] = CG_CreditsStore( UpperCaseFirstLettersOnly( part ) );
			item->numSubs++;
		}
	}
	if ( item->numSubs > 1 )	// sort entries by alpha...
		qsort( &cgCredits.subs[item->firstSub], item->numSubs, sizeof( cgCredits.subs[0] ), CG_CreditsSortBySurname );
}

static void CG_Credits_Init( const char *psStripReference, const vec4_t v4Color )
{
	static char	psMallocText[16384];
	typedef enum { eNothing = 0, eLine, eDotEntry, eTitle, eCard } Mode_e;
	Mode_e		eMode = eNothing;
	qboolean	bCardsFinished = qfalse;
	int			iLineNumber = 0;
	const char	*psTextParse;

	memset( &cgCredits, 0, sizeof( cgCredits ) );

	// Play the light side end credits music, or the dark side's
	if ( cgCUI.status[CAMPAIGN_LIGHTSIDE_OBJ] != CAMPAIGN_OBJ_STAT_FAILED )
		trap->S_StartBackgroundTrack( "music/endcredits.mp3", "", qfalse );
	else
		trap->S_StartBackgroundTrack( "music/vjun3/vjun3_explore.mp3", "", qfalse );

	VectorCopy4( v4Color, cgCredits.color );	// a copy so we can poke into alpha channel

	if ( !trap->SE_GetStringTextString( psStripReference, psMallocText, sizeof( psMallocText ) ) )
	{
		trap->Print( "WARNING: CG_Credits_Init(): invalid text key :'%s'\n", psStripReference );
		return;
	}

	// read whole string in and process as cards, lines etc...
	psTextParse = psMallocText;
	while ( *psTextParse != '\0' )
	{
		char	sLine[MAX_LINE_BYTES];
		int		len = 0;

		// read a line...
		while ( *psTextParse == ' ' )
			psTextParse++;	// a space at the start of a line is ignored
		while ( *psTextParse && *psTextParse != '\n' )
		{
			if ( len < (int)sizeof( sLine ) - 1 )
				sLine[len++] = *psTextParse;
			psTextParse++;
		}
		sLine[len] = 0;
		if ( *psTextParse == '\n' )
			psTextParse++;

		// have we got a command word?...
		if ( !Q_stricmpn( sLine, "(#", 2 ) )
		{
			if ( !Q_stricmp( sLine, "(#CARD)" ) )
			{
				if ( !bCardsFinished )
					eMode = eCard;
				else
				{
					trap->Print( S_COLOR_YELLOW "CG_Credits_Init(): No current support for cards after scroll!\n" );
					eMode = eNothing;
				}
			}
			else if ( !Q_stricmp( sLine, "(#TITLE)" ) )
			{
				eMode = eTitle;
				bCardsFinished = qtrue;
			}
			else if ( !Q_stricmp( sLine, "(#LINE)" ) )
			{
				eMode = eLine;
				bCardsFinished = qtrue;
			}
			else if ( !Q_stricmp( sLine, "(#DOTENTRY)" ) )
			{
				eMode = eDotEntry;
				bCardsFinished = qtrue;
			}
			else
			{
				trap->Print( S_COLOR_YELLOW "CG_Credits_Init(): bad keyword \"%s\"!\n", sLine );
				eMode = eNothing;
			}
			continue;
		}
		if ( !sLine[0] && !*psTextParse )
			break;

		// else we've got some text to display...
		switch ( eMode )
		{
		case eLine:
			if ( cgCredits.numLines < MAX_CREDIT_LINES )
			{
				creditItem_t *item = &cgCredits.lines[cgCredits.numLines++];
				item->iLine = iLineNumber++;
				item->text = CG_CreditsStore( sLine );
			}
			break;

		case eDotEntry:
			if ( cgCredits.numLines < MAX_CREDIT_LINES )
			{
				creditItem_t *item = &cgCredits.lines[cgCredits.numLines];
				item->iLine = iLineNumber;
				CG_CreditsSplit( item, sLine, qfalse );
				if ( item->text && item->text[0] && item->numSubs )
				{
					cgCredits.numLines++;
					iLineNumber += item->numSubs;
				}
				else
					cgCredits.numSubs = item->firstSub;
			}
			break;

		case eTitle:
			if ( cgCredits.numLines < MAX_CREDIT_LINES )
			{
				creditItem_t *item = &cgCredits.lines[cgCredits.numLines++];
				iLineNumber++;	// leading blank line
				item->iLine = iLineNumber++;
				item->text = CG_CreditsStore( Capitalize( sLine ) );
				iLineNumber++;	// trailing blank line
			}
			break;

		case eCard:
			if ( cgCredits.numCards < MAX_CREDIT_CARDS )
			{
				creditItem_t *item = &cgCredits.cards[cgCredits.numCards];
				CG_CreditsSplit( item, sLine, qtrue );
				if ( item->text && item->text[0] )
				{
					item->iLine = -1;	// flag "not set yet" (its start time)
					cgCredits.numCards++;
				}
				else
					cgCredits.numSubs = item->firstSub;
			}
			break;

		default:
			break;
		}
	}

	cgCredits.running = ( cgCredits.numCards || cgCredits.numLines ) ? qtrue : qfalse;
	cgCredits.iStartTime = cg.time;
}

// returns qtrue if still drawing...
static qboolean CG_Credits_Draw( void )
{
	const int	font = cgDC.Assets.qhMediumFont;
	const float	scale = 1.0f;
	const int	iFontHeight = (int)( 1.5f * (float)trap->R_Font_HeightPixels( font, scale ) );	// taiwanese & japanese need 1.5 fontheight spacing
	int			i, j;

	if ( !cgCredits.running )
		return qfalse;

	// display cards first...
	if ( cgCredits.curCard < cgCredits.numCards )
	{
		creditItem_t	*card = &cgCredits.cards[cgCredits.curCard];
		float			fSecondsElapsed;
		int				iLines, iYpos, iWidth;

		if ( card->iLine == -1 )
		{	// onceonly time init...
			card->iLine = 0;
			cgCredits.cardTime = cg.time;
		}

		// play with the alpha channel for fade up/down...
		fSecondsElapsed = ( cg.time - cgCredits.cardTime ) / 1000.0f;
		if ( fSecondsElapsed < fCARD_FADESECONDS )
			cgCredits.color[3] = fSecondsElapsed / fCARD_FADESECONDS;	// fading up...
		else if ( fSecondsElapsed > fCARD_FADESECONDS + fCARD_SUSTAINSECONDS )
			cgCredits.color[3] = 1.0f - ( ( fSecondsElapsed - ( fCARD_FADESECONDS + fCARD_SUSTAINSECONDS ) ) / fCARD_FADESECONDS );	// fading down...
		else
			cgCredits.color[3] = 1.0f;
		if ( cgCredits.color[3] < 0.0f )
			cgCredits.color[3] = 0.0f;	// ... otherwise numbers that have dipped slightly -ve flash up fullbright after fade down

		// how many lines is it?
		iLines = card->numSubs + 2;	// +2 for title itself & one seperator line
		iYpos = ( SCREEN_HEIGHT - ( iLines * iFontHeight ) ) / 2;

		// draw it, title first...
		iWidth = trap->R_Font_StrLenPixels( card->text, font, scale );
		trap->R_Font_DrawString( ( SCREEN_WIDTH - iWidth ) / 2, iYpos, card->text, cgCredits.color, font, -1, scale );
		iYpos += iFontHeight * 2;	// skip blank line then move to main pos
		for ( j = 0; j < card->numSubs; j++ )
		{
			const char *s = cgCredits.subs[card->firstSub + j];
			iWidth = trap->R_Font_StrLenPixels( s, font, scale );
			trap->R_Font_DrawString( ( SCREEN_WIDTH - iWidth ) / 2, iYpos, s, cgCredits.color, font, -1, scale );
			iYpos += iFontHeight;
		}

		// next card?...
		if ( fSecondsElapsed > fCARD_FADESECONDS + fCARD_SUSTAINSECONDS + fCARD_FADESECONDS )
		{
			if ( ++cgCredits.curCard >= cgCredits.numCards )
				cgCredits.iStartTime = cg.time;	// all cards gone, so re-init timer for lines...
		}
		return qtrue;
	}

	// doing scroll text...
	{
		const float	fSecondsElapsed = ( cg.time - cgCredits.iStartTime ) / 1000.0f;
		const float	fPixelsPerSecond = ( (float)SCREEN_HEIGHT / fLINE_SECONDTOSCROLLUP );
		qboolean	any = qfalse;

		for ( i = 0; i < cgCredits.numLines; i++ )
		{
			creditItem_t	*line = &cgCredits.lines[i];
			int				iYpos, iTextLinesThisItem;

			if ( line->done )
				continue;
			any = qtrue;
			iYpos = SCREEN_HEIGHT + ( line->iLine * iFontHeight );
			iYpos -= (int)( fPixelsPerSecond * fSecondsElapsed );
			iTextLinesThisItem = Q_max( line->numSubs, 1 );
			if ( iYpos + ( iTextLinesThisItem * iFontHeight ) < 0 )
				line->done = qtrue;	// scrolled off top of screen
			else if ( iYpos < SCREEN_HEIGHT )
			{	// onscreen, so print it...
				const qboolean	bIsDotted = line->numSubs ? qtrue : qfalse;	// eg "STUNTS ...................... MR ED"
				const int		iWidth = trap->R_Font_StrLenPixels( line->text, font, scale );

				cgCredits.color[3] = 1.0f;
				trap->R_Font_DrawString( bIsDotted ? 4 : ( SCREEN_WIDTH - iWidth ) / 2, iYpos, line->text, cgCredits.color, font, -1, scale );

				// now print any dotted members...
				for ( j = 0; j < line->numSubs; j++ )
				{
					const char *s = cgCredits.subs[line->firstSub + j];
					trap->R_Font_DrawString( SCREEN_WIDTH - 4 - trap->R_Font_StrLenPixels( s, font, scale ), iYpos, s, cgCredits.color, font, -1, scale );
					iYpos += iFontHeight;
				}
			}
		}
		if ( any )
			return qtrue;
	}

	cgCredits.running = qfalse;
	return qfalse;
}

void CG_CampaignCredits_f( void )
{
	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return;
	CG_CampaignUIParse();	// the light or the dark side's music
	CG_Credits_Init( "CREDITS_RAVEN", colorTable[CT_ICON_BLUE] );
	if ( !cgCredits.running )
		trap->SendConsoleCommand( "disconnect\n" );
}

/*
===============================================================================
END SCREEN DISSOLVE - SP's renderer dissolves the last frame (a cinematic's) into the game; MP's renderers cannot
keep a frame, so the game fades in from black over SP's dissolve time instead
===============================================================================
*/
void CG_CampaignDissolve_f( void )
{
	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return;
	cgCUI.dissolveTime = cg.time;
}

static void CG_CampaignDrawDissolve( void )
{
	vec4_t	color = { 0, 0, 0, 1 };
	int		t;

	if ( !cgCUI.dissolveTime )
		return;
	t = cg.time - cgCUI.dissolveTime;
	if ( t < 0 || t >= DISSOLVE_TIME )
	{
		cgCUI.dissolveTime = 0;
		return;
	}
	color[3] = 1.0f - (float)t / DISSOLVE_TIME;
	CG_FillRect( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, color );
}

/*
==================
CG_CampaignUIDraw

From CG_Draw2D, after the script camera's bars and fade: returns qtrue when a campaign screen covers the HUD (the
credits, the mission failed screen, the objectives).
==================
*/
qboolean CG_CampaignUIDraw( void )
{
	qboolean covers = qfalse;

	if ( cgs.gametype != GT_SINGLE_PLAYER )
		return qfalse;
	CG_CampaignUIParse();

	CG_CampaignDrawDissolve();
	CG_CampaignDrawScrollText();

	// end credits
	if ( cgCredits.running )
	{
		if ( !CG_Credits_Draw() )
			trap->SendConsoleCommand( "disconnect\n" );	// SP: back to the main menu
		return qtrue;
	}

	if ( cgCUI.failed )
	{
		CG_CampaignDrawMissionFailed();
		return qtrue;
	}

	if ( cgCUI.showObjectives )
	{
		CG_CampaignDrawObjectives();
		covers = qtrue;
	}
	else if ( !CG_CampaignCameraOn() )
		CG_CampaignDrawInfoFlash();

	return covers;
}

// SP intermission. Only the server chooses the available maps and commits
// the result. Browsing, reading a briefing and undoing picks stay local.
typedef enum { MS_MAP, MS_BRIEF, MS_FORCE, MS_GUNS, MS_READY, MS_STYLE, MS_SABER } missionPage_t;
enum { MS_BACK = 40, MS_NEXT, MS_PREV_FIELD = 50 };
enum { MS_SINGLE, MS_DUAL, MS_STAFF };
typedef struct { int id, x, y, w, h; } missionButton_t;
static struct {
	qboolean open, captured, mouse, guns;
	missionPage_t page;
	char maps[6][MAX_QPATH];
	char reply[1024];
	int count, tier, locked, goTime, map, rank[8];
	int focus, force, gear[3], mx, my, hover, numButtons;
	int primaryCount;
	int training, known, style, form, hilt[2], blade[2];
	qboolean keepHilt;
	struct {
		void *model;
		char path[MAX_QPATH];
		int bolt[2];
	} preview[2];
	missionButton_t buttons[16];
} ms;

static const struct {
	const char *map, *planet, *speaker, *voice;
	int x, y;
} msWorlds[] = {
	{ "t1_sour", "tatooine", "kyle", "07kyk001", 255, 204 },
	{ "t1_surprise", "tatooine", "kyle", "04kyk001", 255, 204 },
	{ "t1_fatal", "bakura", "luke", "08luk001", 226, 132 },
	{ "t1_danger", "blenjeel", "luke", "06luk001", 317, 177 },
	{ "t1_rail", "core", "kyle", "05kyk001", 334, 142 },
	{ "t2_rancor", "narkreeta", "protocol", "12pro001", 340, 174 },
	{ "t2_trip", "zonju", "protocol", "15pro001", 170, 224 },
	{ "t2_wedge", "krildor", "wedge", "13wea001", 270, 114 },
	{ "t2_rogue", "coruscant", "kyle", "14kyk001", 348, 104 },
	{ "t2_dpred", "dosuun", "protocol", "16pro001", 164, 164 },
	{ "t3_rift", "chandrila", "luke", "23luk001", 280, 119 },
	{ "t3_stamp", "tanaab", "kyle", "25kyk001", 395, 137 },
	{ "t3_hevil", "yalara", "luke", "22luk001", 181, 163 },
	{ "t3_byss", "byss", "kyle", "21kyk001", 305, 114 },
	{ "t3_bounty", "ordman", "kyle", "24kyk001", 389, 79 },
};

static int Mission_World( int i ) {
	for ( int w = 0; w < ARRAY_LEN( msWorlds ); ++w ) {
		if ( !Q_stricmp( msWorlds[w].map, ms.maps[i] ) ) return w;
	}
	return -1;
}

// Order matches campaignForceChoices and campaignWeaponChoices in g_campaign.c.
static const struct { const char *label, *icon, *key; } msForce[] = {
	{ "Absorb", "lt_absorb", "ABSORB" }, { "Heal", "lt_heal", "HEAL" },
	{ "Mind Trick", "lt_mind_trick", "MIND_TRICK" }, { "Protect", "lt_protect", "PROTECT" },
	{ "Drain", "dk_drain", "DRAIN" }, { "Grip", "dk_grip", "GRIP" },
	{ "Lightning", "dk_l1", "LIGHTNING" }, { "Rage", "dk_rage", "RAGE" }
};
static const struct { const char *label, *icon, *key; } msGear[] = {
	{ "Blaster rifle", "blaster", "BLASTER_RIFLE" }, { "Disruptor", "disruptor", "DISRUPTOR_RIFLE" },
	{ "Bowcaster", "bowcaster", "BOWCASTER" }, { "DEMP 2", "demp2", "DEMP2" },
	{ "Repeater", "repeater", "HEAVYREPEATER" }, { "Flechette", "flechette", "FLECHETTE" },
	{ "Concussion rifle", "c_rifle", "CONCUSSION" }, { "Rocket launcher", "merrsonn", "MERR_SONN" },
	{ "Thermal detonators", "thermal", "THERMAL_DETONATOR" }, { "Detonation packs", "detpack", "DET_PACK" },
	{ "Trip mines", "tripmine", "TRIP_MINE" }
};

void CG_MissionClose( void ) {
	for ( int i = 0; i < 2; ++i ) {
		if ( ms.preview[i].model ) trap->G2API_CleanGhoul2Models( &ms.preview[i].model );
	}
	if ( ms.captured ) {
		trap->Key_SetCatcher( trap->Key_GetCatcher() & ~KEYCATCH_CGAME );
	}
	memset( &ms, 0, sizeof( ms ) );
}

static void Mission_Page( missionPage_t page ) {
	ms.page = page;
	ms.numButtons = 0;
	ms.hover = -1;
	ms.mouse = qfalse;
	ms.focus = page == MS_MAP ? ms.map : page == MS_FORCE && ms.force ? ms.force - 1 : 0;
	if ( page == MS_STYLE ) ms.focus = ms.style - SS_FAST;
	if ( page == MS_SABER ) ms.focus = ms.form;
}

static void Mission_Parse( const char *cs ) {
	char maps[192], *map;
	const char *ranks, *ready;
	int n = cg.clientNum;
	Q_strncpyz( maps, Info_ValueForKey( cs, "maps" ), sizeof( maps ) );
	if ( !maps[0] || n < 0 || n >= MAX_CLIENTS ) {
		CG_MissionClose();
		return;
	}
	ms.count = 0;
	for ( map = maps; map && *map && ms.count < ARRAY_LEN( ms.maps ); ) {
		char *next = strchr( map, ',' );
		if ( next ) *next++ = 0;
		if ( strspn( map, "abcdefghijklmnopqrstuvwxyz0123456789_" ) != strlen( map ) ) {
			CG_MissionClose();
			return;
		}
		Q_strncpyz( ms.maps[ms.count++], map, MAX_QPATH );
		map = next;
	}
	ms.tier = atoi( Info_ValueForKey( cs, "tier" ) );
	ms.guns = atoi( Info_ValueForKey( cs, "guns" ) ) != 0;
	ms.primaryCount = atoi( Info_ValueForKey( cs, "primaries" ) );
	// Older servers advertise all weapons without a tier limit.
	if ( ms.primaryCount != 4 && ms.primaryCount != 6 ) ms.primaryCount = 8;
	ms.locked = atoi( Info_ValueForKey( cs, "pick" ) );
	ms.goTime = atoi( Info_ValueForKey( cs, "go" ) );
	if ( !ms.count || ms.locked >= ms.count || ms.locked < -1 ) {
		CG_MissionClose();
		return;
	}
	ranks = Info_ValueForKey( cs, "ranks" );
	if ( strlen( ranks ) >= (n + 1) * 8 ) {
		for ( int i = 0; i < 8; ++i ) {
			ms.rank[i] = Com_Clampi( 0, 3, ranks[n*8+i] - '0' );
		}
	}
	if ( !ms.open ) {
		ms.open = qtrue;
		ms.mx = 320;
		ms.my = 240;
		ms.map = 0;
		ms.training = Com_Clampi( 0, 2, atoi( Info_ValueForKey( cs, "learn" ) ) );
		const char *styles = Info_ValueForKey( cs, "styles" );
		ms.known = (int)strlen( styles ) > n ? (Com_Clampi( 0, 7, styles[n]-'0' ) << 1) : 0;
		ms.known |= 1 << SS_MEDIUM;
		ms.style = (ms.known & (1 << SS_FAST)) ? SS_STRONG : SS_FAST;
		const char *keep = Info_ValueForKey( cs, "keep" );
		ms.keepHilt = ms.training == 2 && (int)strlen( keep ) > n && keep[n] == '1';
		ms.hilt[0] = ms.keepHilt ? 0 : 1;
		ms.hilt[1] = 1;
		ms.blade[0] = SABER_BLUE;
		ms.blade[1] = SABER_GREEN;
		Mission_Page( ms.training == 1 ? MS_STYLE : ms.training == 2 ? MS_SABER : ms.guns ? MS_GUNS : MS_MAP );
	}
	if ( ms.locked >= 0 && (ms.page == MS_STYLE || ms.page == MS_SABER) ) {
		ms.map = ms.locked; // A co-op pick locks the map, never another player's lesson.
	} else if ( ms.locked >= 0 && (ms.locked != ms.map || ms.page == MS_MAP) ) {
		ms.map = ms.locked;
		Mission_Page( ms.guns ? MS_GUNS : MS_BRIEF );
	}
	ready = Info_ValueForKey( cs, "ready" );
	if ( (int)strlen( ready ) > n && ready[n] == '1' ) Mission_Page( MS_READY );
}

static qboolean Mission_Tier( void ) {
	return (ms.tier & (1 << ms.map)) != 0;
}

static void Mission_Commit( void ) {
	const int *gear = ms.gear;
	const qboolean armed = Mission_Tier() || ms.guns;
	char saber[64] = "";
	if ( ms.training ) {
		const int style = ms.form == MS_DUAL ? SS_DUAL : ms.form == MS_STAFF ? SS_STAFF : ms.style;
		Com_sprintf( saber, sizeof( saber ), " %d %d %d %d %d", style,
			ms.training == 2 ? ms.hilt[0] : 0, ms.training == 2 && ms.hilt[0] ? ms.blade[0] : 0,
			ms.form == MS_DUAL ? ms.hilt[1] : 0, ms.form == MS_DUAL ? ms.blade[1] : 0 );
	}
	trap->SendClientCommand( va( "campaignready %d %d %d %d %d%s", ms.map + 1,
		Mission_Tier() ? ms.force : 0, armed ? gear[0] : 0, armed ? gear[1] : 0, armed ? gear[2] : 0, saber ) );
}

static int Mission_FieldCount( void ) {
	return ms.form == MS_DUAL ? 7 : ms.hilt[0] ? 5 : 4;
}

static qboolean Mission_CanLearn( int style ) {
	return (style >= SS_FAST && style <= SS_STRONG &&
		(ms.known == ((1 << SS_FAST) | (1 << SS_MEDIUM) | (1 << SS_STRONG)) || !(ms.known & (1 << style)))) ? qtrue : qfalse;
}

static void Mission_Adjust( int id, int dir ) {
	if ( id < 3 || id >= Mission_FieldCount() ) return;
	ms.focus = id;
	const int hand = (id - 3) / 2;
	const int first = id == 3 && ms.form == MS_SINGLE && ms.keepHilt ? 0 : 1;
	const int count = (ms.form == MS_STAFF || !(id & 1) ? 5 : 9) + 1 - first;
	int *v = id & 1 ? &ms.hilt[hand] : &ms.blade[hand];
	*v = first + (*v - first + dir + count) % count;
}

static qboolean Mission_GearAvailable( int id ) {
	return id >= 0 && id < 11 && (id >= 8 || id < ms.primaryCount) ? qtrue : qfalse;
}

static void Mission_Act( int id ) {
	if ( !ms.open || ms.page == MS_READY ) return;
	if ( id == MS_BACK ) {
		trap->S_StartLocalSound( trap->S_RegisterSound( "sound/interface/esc.mp3" ), CHAN_LOCAL_SOUND );
		if ( ms.page == MS_STYLE && ms.training == 2 ) Mission_Page( MS_SABER );
		else if ( ms.training && (ms.page == MS_MAP || (ms.page == MS_BRIEF && ms.locked >= 0)) )
			Mission_Page( ms.form == MS_SINGLE ? MS_STYLE : MS_SABER );
		else if ( ms.page == MS_BRIEF && ms.locked < 0 ) Mission_Page( MS_MAP );
		else if ( ms.page == MS_FORCE ) Mission_Page( MS_BRIEF );
		else if ( ms.page == MS_GUNS && !ms.guns ) Mission_Page( MS_FORCE );
		return;
	}
	if ( id == MS_NEXT ) {
		trap->S_StartLocalSound( trap->S_RegisterSound( "sound/interface/button1.mp3" ), CHAN_LOCAL_SOUND );
		if ( ms.page == MS_SABER && ms.form == MS_SINGLE ) {
			Mission_Page( MS_STYLE );
		} else if ( ms.page == MS_STYLE || ms.page == MS_SABER ) {
			if ( ms.page == MS_STYLE && !ms.mouse && Mission_CanLearn( ms.focus + SS_FAST ) ) ms.style = ms.focus + SS_FAST;
			Mission_Page( ms.locked < 0 ? MS_MAP : MS_BRIEF );
		} else if ( ms.page == MS_MAP ) {
			ms.map = ms.focus;
			Mission_Page( MS_BRIEF );
		} else if ( ms.page == MS_BRIEF && Mission_Tier() ) {
			int w = Mission_World( ms.map );
			ms.reply[0] = 0;
			if ( w >= 0 ) {
				const char *sound = va( "sound/chars/%s/%s.mp3", msWorlds[w].speaker, msWorlds[w].voice );
				trap->S_StartLocalSound( trap->S_RegisterSound( sound ), CHAN_VOICE );
				trap->SE_GetStringTextString( va( "%s_%s", msWorlds[w].map, msWorlds[w].voice ),
					ms.reply, sizeof( ms.reply ) );
			}
			Mission_Page( MS_FORCE );
		} else if ( ms.page == MS_FORCE ) {
			qboolean available = qfalse;
			for ( int i = 0; i < 8; ++i ) {
				if ( ms.rank[i] < 3 ) available = qtrue;
			}
			if ( !available || ms.force ) Mission_Page( MS_GUNS );
		} else if ( ms.page != MS_GUNS || (ms.gear[0] && ms.gear[1] && ms.gear[2]) ) {
			Mission_Commit();
		}
		return;
	}
	if ( id < 0 ) return;
	if ( ms.page == MS_STYLE ) {
		if ( id < 3 && Mission_CanLearn( id + SS_FAST ) ) {
			ms.focus = id;
			ms.style = id + SS_FAST;
		}
	} else if ( ms.page == MS_SABER ) {
		if ( id < 3 ) {
			ms.focus = ms.form = id;
			if ( ms.form != MS_SINGLE && !ms.hilt[0] ) ms.hilt[0] = 1;
			if ( ms.form == MS_STAFF && ms.hilt[0] > 5 ) ms.hilt[0] = 1;
		} else if ( id >= MS_PREV_FIELD ) Mission_Adjust( id - MS_PREV_FIELD, -1 );
		else Mission_Adjust( id, 1 );
	} else if ( ms.page == MS_MAP && id < ms.count ) {
		ms.map = id;
		Mission_Page( MS_BRIEF );
	} else if ( ms.page == MS_FORCE && id < 8 ) {
		ms.focus = id;
		if ( ms.rank[id] < 3 ) ms.force = ms.force == id + 1 ? 0 : id + 1;
	} else if ( ms.page == MS_GUNS && Mission_GearAvailable( id ) ) {
		int w = id + 1;
		ms.focus = id;
		if ( id >= 8 ) ms.gear[2] = ms.gear[2] == w ? 0 : w;
		else if ( ms.gear[0] == w ) {
			ms.gear[0] = ms.gear[1];
			ms.gear[1] = 0;
		} else if ( ms.gear[1] == w ) ms.gear[1] = 0;
		else if ( !ms.gear[0] ) ms.gear[0] = w;
		else ms.gear[1] = w;
	}
}

static int Mission_Hit( void ) {
	for ( int i = 0; i < ms.numButtons; ++i ) {
		const missionButton_t *b = &ms.buttons[i];
		if ( ms.mx >= b->x && ms.my >= b->y && ms.mx < b->x + b->w && ms.my < b->y + b->h ) return b->id;
	}
	return -1;
}

qboolean CG_MissionMouse( int x, int y ) {
	if ( !ms.open || !ms.captured ) return qfalse;
	if ( !x && !y ) return qtrue;
	ms.mx = Com_Clampi( 0, 639, ms.mx + x );
	ms.my = Com_Clampi( 0, 479, ms.my + y );
	ms.mouse = qtrue;
	ms.hover = Mission_Hit();
	if ( ms.hover >= 0 && ms.hover < MS_BACK ) ms.focus = ms.hover;
	return qtrue;
}

qboolean CG_MissionKey( int key, qboolean down ) {
	if ( !ms.open || !ms.captured ) return qfalse;
	if ( !down || (key & K_CHAR_FLAG) ) return qtrue;
	if ( key == A_MOUSE1 ) {
		Mission_Act( Mission_Hit() );
		return qtrue;
	}
	ms.mouse = qfalse;
	ms.hover = -1;
	if ( ms.page == MS_SABER && ms.focus >= 3 && (key == A_CURSOR_LEFT || key == A_CURSOR_RIGHT) ) {
		Mission_Adjust( ms.focus, key == A_CURSOR_RIGHT ? 1 : -1 );
		return qtrue;
	}
	const int count = ms.page == MS_SABER ? Mission_FieldCount() : ms.page == MS_STYLE ? 3 : ms.page == MS_MAP ? ms.count : ms.page == MS_FORCE ? 8 : ms.page == MS_GUNS ? 11 : 1;
	int step = 0;
	switch ( key ) {
	case A_CURSOR_DOWN: step = ms.page == MS_GUNS ? 4 : 1; break;
	case A_CURSOR_UP: step = ms.page == MS_GUNS ? -4 : -1; break;
	case A_TAB: case A_MWHEELDOWN: step = 1; break;
	case A_MWHEELUP: step = -1; break;
	case A_CURSOR_LEFT: step = ms.page == MS_FORCE ? -4 : -1; break;
	case A_CURSOR_RIGHT: step = ms.page == MS_FORCE ? 4 : 1; break;
	case A_ESCAPE: case A_MOUSE2: case A_BACKSPACE: Mission_Act( MS_BACK ); break;
	case A_ENTER: case A_KP_ENTER: Mission_Act( MS_NEXT ); break;
	case A_SPACE: Mission_Act( ms.page == MS_BRIEF ? MS_NEXT : ms.focus ); break;
	default:
		if ( key >= A_1 && key <= A_9 ) Mission_Act( key - A_1 );
		break;
	}
	if ( step ) {
		do {
			ms.focus = (ms.focus + count + step) % count;
		} while ( (ms.page == MS_STYLE && !Mission_CanLearn( ms.focus + SS_FAST )) ||
			(ms.page == MS_GUNS && !Mission_GearAvailable( ms.focus )) );
		if ( ms.page == MS_STYLE ) ms.style = ms.focus + SS_FAST;
	}
	return qtrue;
}

// Bindable equivalents for controllers and keyboard-only clients.
void CG_MissionNav_f( void ) {
	char arg[32];
	if ( !ms.open || !ms.captured ) return;
	trap->Cmd_Argv( 1, arg, sizeof( arg ) );
	if ( !Q_stricmp( arg, "back" ) ) CG_MissionKey( A_BACKSPACE, qtrue );
	else if ( !Q_stricmp( arg, "next" ) ) CG_MissionKey( A_ENTER, qtrue );
	else if ( !Q_stricmp( arg, "left" ) ) CG_MissionKey( A_CURSOR_LEFT, qtrue );
	else if ( !Q_stricmp( arg, "right" ) ) CG_MissionKey( A_CURSOR_RIGHT, qtrue );
	else if ( !Q_stricmp( arg, "up" ) ) CG_MissionKey( A_MWHEELUP, qtrue );
	else if ( !Q_stricmp( arg, "down" ) ) CG_MissionKey( A_MWHEELDOWN, qtrue );
	else if ( !Q_stricmp( arg, "select" ) ) CG_MissionKey( A_SPACE, qtrue );
	else if ( atoi( arg ) >= 1 && atoi( arg ) <= 11 ) Mission_Act( atoi( arg ) - 1 );
}

static const vec4_t msWhite = { 0.95f, 0.97f, 1, 1 };
static const vec4_t msBlue = { 0.44f, 0.82f, 1, 1 };
static const vec4_t msGold = { 1, 0.85f, 0.28f, 1 };
static const vec4_t msMuted = { 0.62f, 0.66f, 0.85f, 1 };
static const vec4_t msFocus = { 0.26f, 0.48f, 1, 0.38f };
static const vec4_t msShade = { 0, 0, 0.09f, 0.72f };

static void Mission_Pic( int x, int y, int w, int h, const char *name ) {
	qhandle_t pic = trap->R_RegisterShaderNoMip( name );
	if ( pic ) CG_DrawPic( x, y, w, h, pic );
}

static void Mission_Text( int x, int y, int width, float scale, const float *color, const char *text, qboolean center ) {
	const int font = cgDC.Assets.qhMediumFont;
	int len = trap->R_Font_StrLenPixels( text, font, scale );
	if ( len > width ) {
		scale *= (float)width / len;
		len = width;
	}
	if ( center ) x += (width - len) / 2;
	trap->R_Font_DrawString( x, y, text, color, font, -1, scale );
}

static void Mission_String( const char *key, const char *fallback, char *out, int size ) {
	out[0] = 0;
	if ( !trap->SE_GetStringTextString( key, out, size ) || !out[0] ) {
		Q_strncpyz( out, fallback, size );
	}
}

static void Mission_Title( int i, char *text, int size ) {
	if ( ms.tier & (1 << i) ) {
		Mission_String( va( "MENUS_%s_TITLE", ms.maps[i] ), ms.maps[i], text, size );
	} else {
		Q_strncpyz( text, ms.guns ? ms.maps[i] : "Return to the Academy", size );
	}
}

// Wrap by rendered width. Shrink long translated briefings to fit the panel.
static void Mission_Paragraph( int x, int y, int w, int h, const char *text ) {
	const int font = cgDC.Assets.qhMediumFont;
	char lines[32][512];
	int rows = 0, lineHeight = 0;
	float scale = 0.69f;
	for ( int attempt = 0; attempt < 10; ++attempt, scale -= 0.035f ) {
		const char *s = text;
		rows = 0;
		lineHeight = trap->R_Font_HeightPixels( font, scale ) + 1;
		while ( *s && rows < ARRAY_LEN( lines ) ) {
			const char *start = s, *space = NULL;
			char *line = lines[rows++];
			while ( *s && *s != '\n' && s - start < 505 ) {
				int bytes = 1;
				qboolean punctuation;
				trap->R_AnyLanguage_ReadCharFromString( s, &bytes, &punctuation );
				if ( bytes <= 0 ) bytes = 1;
				if ( *s == ' ' ) space = s;
				s += bytes;
				memcpy( line, start, s - start );
				line[s-start] = 0;
				if ( trap->R_Font_StrLenPixels( line, font, scale ) > w ) {
					if ( space && space > start ) s = space;
					else if ( s - start > bytes ) s -= bytes;
					break;
				}
			}
			memcpy( line, start, s - start );
			line[s-start] = 0;
			while ( *s == ' ' || *s == '\r' || *s == '\n' ) ++s;
		}
		if ( (rows * lineHeight <= h && !*s) || attempt == 9 ) break;
	}
	for ( int i = 0; i < rows && (i + 1) * lineHeight <= h; ++i )
		Mission_Text( x, y + i * lineHeight, w, scale, msWhite, lines[i], qfalse );
}

static qboolean Mission_Button( int id, int x, int y, int w, int h ) {
	if ( ms.numButtons >= ARRAY_LEN( ms.buttons ) ) return qfalse;
	missionButton_t *b = &ms.buttons[ms.numButtons++];
	b->id = id; b->x = x; b->y = y; b->w = w; b->h = h;
	const qboolean focus = id == ms.hover || (id < MS_BACK && id == ms.focus);
	if ( focus ) CG_FillRect( x, y, w, h, msFocus );
	return focus;
}

static void Mission_Nav( int id, int x, int y, int w, const char *label ) {
	qboolean active = Mission_Button( id, x, y, w, 22 );
	Mission_Text( x+4, y+1, w-8, 0.68f, active || id == MS_NEXT ? msGold : msWhite, label, qtrue );
}

static void Mission_Map( void ) {
	char title[192], briefing[4096];
	const qboolean list = ms.page == MS_MAP;
	const int i = list ? ms.focus : ms.map;
	const char *map = ms.maps[i];
	Mission_Title( i, title, sizeof( title ) );
	Mission_Pic( 0, 0, 640, 480, "gfx/menus/mission_back" );
	Mission_Pic( 20, 20, 600, 256, "gfx/menus/star_field" );
	Mission_Pic( 20, 310, 351, 150, "gfx/menus/mission_bottomleft_grid" );
	CG_FillRect( 20, 310, 351, 150, msShade );
	Mission_Pic( 395, 315, 174, 116, va( "levelshots/%s", map ) );
	if ( list ) {
		Mission_Pic( 62, 20, 516, 256, "gfx/menus/mission_galaxy" );
		// Two Tatooine assignments share a marker. Keep both list entries.
		for ( int pass = 0; pass <= 1; ++pass ) {
			for ( int k = 0; k < ms.count; ++k ) {
				int w = Mission_World( k );
				if ( w < 0 || (k == i) != pass ) continue;
				int size = pass ? 28 : 19;
				Mission_Pic( msWorlds[w].x-size/2, msWorlds[w].y-size/2, size, size,
					pass ? "gfx/menus/mission_loc_but_on" : "gfx/menus/mission_loc_but_off" );
			}
		}
		Mission_Text( 32, 29, 240, 0.8f, msBlue, "GALACTIC MAP", qfalse );
		Mission_Text( 34, 313, 315, 0.72f, msBlue, "MISSIONS", qfalse );
		const int spacing = ms.count > 5 ? 20 : 23;
		for ( int k = 0; k < ms.count; ++k ) {
			char name[192];
			int y = 335 + spacing * k;
			Mission_Title( k, name, sizeof( name ) );
			qboolean focus = Mission_Button( k, 36, y, 331, spacing );
			Mission_Text( 44, y+1, 18, 0.65f, msBlue, va( "%d", k+1 ), qfalse );
			Mission_Text( 64, y+1, 296, 0.66f, focus ? msGold : msWhite, name, qfalse );
		}
		if ( ms.training ) Mission_Nav( MS_BACK, 36, 445, 92, "<   BACK" );
		Mission_Nav( MS_NEXT, 400, 440, 176, "BRIEFING   >" );
	} else {
		Mission_Text( 32, 29, 562, 0.85f, msGold, title, qfalse );
		Mission_String( va( "BRIEFINGS_%s", map ), "Continue your training at the Jedi Academy.", briefing, sizeof( briefing ) );
		CG_FillRect( 30, 63, 374, 201, msShade );
		Mission_Paragraph( 40, 71, 354, 188, briefing );
		Mission_Text( 38, 321, 314, 0.7f, msBlue, "MISSION BRIEFING", qfalse );
		Mission_Text( 38, 353, 316, 0.69f, msWhite, title, qfalse );
		Mission_Text( 38, 387, 314, 0.57f, msMuted, Mission_Tier() ? "Allocate a Force point after accepting" : "Continue the story", qfalse );
		if ( ms.locked < 0 ) Mission_Nav( MS_BACK, 44, 427, 93, "<   BACK" );
		Mission_Nav( MS_NEXT, 400, 440, 176, "ACCEPT   >" );
	}
	for ( int w = 0; w < ARRAY_LEN( msWorlds ); ++w ) {
		if ( Q_stricmp( msWorlds[w].map, map ) ) continue;
		int h = list ? 115 : 188;
		int width = (int)(h * cgs.widthRatioCoef);
		Mission_Pic( (list ? 538 : 510) - width/2, (list ? 140 : 160)-h/2, width, h,
			va( "gfx/menus/planets/%s", msWorlds[w].planet ) );
		break;
	}
	if ( list ) {
		CG_FillRect( 144, 243, 352, 26, msShade );
		Mission_Text( 153, 246, 334, 0.74f, msGold, title, qtrue );
	}
}

static void Mission_Footer( qboolean back, const char *action ) {
	if ( back ) Mission_Nav( MS_BACK, 36, 449, 92, "<   BACK" );
	Mission_Text( 132, 453, 358, 0.52f, msMuted, "Arrows to browse     Space to select     Enter to continue", qtrue );
	if ( action ) Mission_Nav( MS_NEXT, 490, 449, 112, action );
}

extern void CG_DoSaber( vec3_t origin, vec3_t dir, float length, float lengthMax, float radius,
	saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum );

// Render the actual hilt and both staff emitters. Place the camera relative
// to the blade bolt so the different model pivots do not shift the preview.
static void Mission_Preview( int hand, int x, int y, int w, int h ) {
	const qboolean staff = ms.form == MS_STAFF ? qtrue : qfalse;
	const saberInfo_t *current = &cgs.clientinfo[cg.clientNum].saber[0];
	char path[MAX_QPATH];
	if ( !ms.hilt[hand] ) {
		Q_strncpyz( path, current->model, sizeof( path ) );
	} else {
		const char *base = va( "saber_%s%d", staff ? "dual_" : "", ms.hilt[hand] );
		Com_sprintf( path, sizeof( path ), "models/weapons2/%s/%s.glm", base, base );
	}
	if ( Q_stricmp( path, ms.preview[hand].path ) ) {
		if ( ms.preview[hand].model ) trap->G2API_CleanGhoul2Models( &ms.preview[hand].model );
		Q_strncpyz( ms.preview[hand].path, path, sizeof( ms.preview[hand].path ) );
		trap->G2API_InitGhoul2Model( &ms.preview[hand].model, path, 0, 0, 0, 0, 0 );
		if ( ms.preview[hand].model ) {
			for ( int i = 0; i <= (int)staff; ++i ) {
				ms.preview[hand].bolt[i] = trap->G2API_AddBolt( ms.preview[hand].model, 0, va( "*blade%d", i + 1 ) );
			}
		}
	}
	void *model = ms.preview[hand].model;
	if ( !model ) return;
	vec3_t pos[2], dir[2], center;
	for ( int i = 0; i <= (int)staff; ++i ) {
		mdxaBone_t bolt;
		if ( ms.preview[hand].bolt[i] < 0 || !trap->G2API_GetBoltMatrix( model, 0, ms.preview[hand].bolt[i],
			&bolt, vec3_origin, vec3_origin, cg.time, NULL, vec3_origin ) ) return;
		BG_GiveMeVectorFromMatrix( &bolt, ORIGIN, pos[i] );
		BG_GiveMeVectorFromMatrix( &bolt, NEGATIVE_Y, dir[i] );
		if ( !VectorNormalize( dir[i] ) ) return;
	}
	refdef_t rd = { 0 };
	refEntity_t ent = { 0 };
	rd.rdflags = RDF_NOWORLDMODEL;
	rd.time = cg.time;
	// The 2D canvas uses virtual units. RenderScene expects pixels. The
	// legacy screen scale fields truncate fractional viewport ratios.
	rd.x = x * cgs.glconfig.vidWidth / SCREEN_WIDTH;
	rd.y = y * cgs.glconfig.vidHeight / SCREEN_HEIGHT;
	rd.width = w * cgs.glconfig.vidWidth / SCREEN_WIDTH;
	rd.height = h * cgs.glconfig.vidHeight / SCREEN_HEIGHT;
	if ( !rd.width || !rd.height ) return;
	rd.fov_x = 32;
	rd.fov_y = 2 * RAD2DEG( atanf( tanf( DEG2RAD(16.0f) ) * rd.height / rd.width ) );
	const float length = staff ? 30.0f : 34.0f;
	if ( staff ) {
		VectorAdd( pos[0], pos[1], center );
		VectorScale( center, 0.5f, center );
	} else VectorMA( pos[0], 10.0f, dir[0], center );
	VectorScale( dir[0], -1, rd.viewaxis[1] );
	vec3_t perpendicular;
	PerpendicularVector( perpendicular, rd.viewaxis[1] );
	RotatePointAroundVector( rd.viewaxis[0], rd.viewaxis[1], perpendicular, cg.time * 0.017f );
	CrossProduct( rd.viewaxis[0], rd.viewaxis[1], rd.viewaxis[2] );
	VectorMA( center, staff ? -167.0f : -102.0f, rd.viewaxis[0], rd.vieworg );
	AxisClear( ent.axis );
	ent.ghoul2 = model;
	ent.radius = 40;
	ent.renderfx = RF_NOSHADOW;
	trap->R_ClearScene();
	trap->R_AddRefEntityToScene( &ent );
	for ( int i = 0; i <= (int)staff; ++i ) {
		CG_DoSaber( pos[i], dir[i], length, length, 1.7f, ms.hilt[hand] ? (saber_colors_t)ms.blade[hand] : current->blade[0].color, 0, qfalse, cg.clientNum, hand );
	}
	trap->R_RenderScene( &rd );
	trap->R_SetColor( NULL );
}

static void Mission_Style( void ) {
	static const char *names[] = { "Fast", "Medium", "Strong" };
	static const char *keys[] = { "MENUS_COMBATSTYLEFAST", "MENUS_COMBATSTYLEMEDIUM", "MENUS_COMBATSTYLEHEAVY" };
	static const char *description[] = {
		"Short, quick attacks. Close the distance and keep your opponent under pressure.",
		"Balanced reach and speed. Combine attacks and defense as the fight changes.",
		"Long, powerful swings. Time your attack carefully and allow room to recover."
	};
	char title[128], label[128];
	Mission_Pic( 0, 0, 640, 480, "gfx/menus/sabermenu_back" );
	Mission_String( "MENUS_CHOOSE_SABER_STYLE", "Choose a lightsaber style", title, sizeof( title ) );
	CG_FillRect( 30, 30, 580, 398, msShade );
	Mission_Text( 50, 49, 540, 0.97f, msGold, title, qtrue );
	Mission_Text( 50, 90, 540, 0.62f, msMuted, "Learn an additional style for your single lightsaber", qtrue );
	for ( int i = 0; i < 3; ++i ) {
		const int x = 52 + i * 182;
		const qboolean allowed = Mission_CanLearn( i + SS_FAST );
		const qboolean selected = ms.style == i + SS_FAST;
		CG_FillRect( x, 124, 172, 95, selected ? msFocus : msShade );
		if ( allowed ) Mission_Button( i, x, 124, 172, 95 );
		Mission_String( keys[i], names[i], label, sizeof( label ) );
		Mission_Text( x+7, 138, 158, 0.87f, selected ? msGold : allowed ? msWhite : msMuted, label, qtrue );
		Mission_Text( x+7, 183, 158, 0.53f, selected ? msGold : msMuted,
			selected ? "SELECTED" : allowed ? "AVAILABLE" : "LEARNED", qtrue );
	}
	Mission_Paragraph( 70, 281, 500, 94, description[ms.style - SS_FAST] );
	Mission_Text( 55, 379, 530, 0.55f, msBlue, "Use Saber Attack Cycle in combat to switch between learned styles.", qtrue );
	Mission_Footer( ms.training == 2, "MISSIONS   >" );
}

static void Mission_Saber( void ) {
	static const char *forms[] = { "Single", "Dual", "Staff" };
	static const char *colors[] = { "", "Orange", "Yellow", "Green", "Blue", "Purple" };
	const qboolean dual = ms.form == MS_DUAL;
	Mission_Pic( 0, 0, 640, 480, "gfx/menus/sabermenu_back" );
	CG_FillRect( 30, 20, 580, 414, msShade );
	Mission_Text( 50, 26, 540, 0.93f, msGold, "Construct your lightsaber", qtrue );
	for ( int i = 0; i < 3; ++i ) {
		const int x = 51 + i * 183;
		CG_FillRect( x, 68, 172, 35, ms.form == i ? msFocus : msShade );
		Mission_Button( i, x, 68, 172, 35 );
		Mission_Text( x+5, 73, 162, 0.73f, ms.form == i ? msGold : msWhite, forms[i], qtrue );
	}
	for ( int hand = 0; hand <= (int)dual; ++hand ) {
		const int y = 110 + hand * 140;
		char name[128];
		if ( !ms.hilt[hand] ) Q_strncpyz( name, "Equipped", sizeof( name ) );
		else Mission_String( va( "MENUS_%s_HILT%d", ms.form == MS_STAFF ? "STAFF" : "SINGLE", ms.hilt[hand] ),
			va( "Hilt %d", ms.hilt[hand] ), name, sizeof( name ) );
		CG_FillRect( 49, y, 542, 114, msShade );
		Mission_Text( 64, y+5, 193, 0.53f, msBlue, dual ? (hand ? "LEFT HAND" : "RIGHT HAND") : "HILT AND BLADE", qfalse );
		for ( int row = 0; row < 2; ++row ) {
			const int id = 3 + hand * 2 + row, by = y + 27 + row * 39;
			if ( row && !ms.hilt[hand] ) {
				Mission_Text( 64, by+4, 192, 0.60f, msMuted, "Keep blade color", qtrue );
				continue;
			}
			Mission_Button( MS_PREV_FIELD + id, 63, by, 29, 34 );
			Mission_Button( id, 92, by, 167, 34 );
			const float *ink = ms.focus == id || ms.hover == MS_PREV_FIELD + id ? msGold : msWhite;
			Mission_Text( 65, by+3, 25, 0.76f, ink, "<", qtrue );
			Mission_Text( 93, by+4, 136, 0.68f, ink, row ? colors[ms.blade[hand]] : name, qtrue );
			Mission_Text( 230, by+3, 27, 0.76f, ink, ">", qtrue );
		}
		Mission_Preview( hand, 267, y + 2, 312, 110 );
	}
	if ( !dual ) Mission_Text( 55, 317, 530, 0.65f, msWhite, ms.form == MS_STAFF ?
		"Fight with a double-bladed lightsaber." : "Keep a single blade and learn another fighting style.", qtrue );
	Mission_Text( 50, 385, 540, 0.56f, msMuted, "Left and right change the highlighted hilt or blade color.", qtrue );
	Mission_Footer( qfalse, ms.form == MS_SINGLE ? "STYLE   >" : "MISSIONS   >" );
}

static void Mission_Force( void ) {
	char text[2048];
	const int f = ms.focus;
	qboolean available = qfalse;
	Mission_Pic( 0, 0, 640, 480, "gfx/menus/forcemenu_back" );
	Mission_Text( 21, 33, 146, 0.7f, msBlue, "LIGHT SIDE", qtrue );
	Mission_Text( 472, 33, 146, 0.7f, msWhite, "DARK SIDE", qtrue );
	for ( int i = 0; i < 8; ++i ) {
		const int x = i < 4 ? 21 : 472, y = 59 + 48 * (i%4);
		const qboolean chosen = ms.force == i+1;
		if ( ms.rank[i] < 3 ) available = qtrue;
		Mission_Button( i, x, y, 146, 45 );
		Mission_Pic( x+5, y+6, 26, 34, va( "gfx/mp/NEW_f_icon_%s", msForce[i].icon ) );
		Mission_Text( x+39, y+5, 103, 0.69f, chosen ? msGold : msWhite, msForce[i].label, qfalse );
		for ( int k = 0; k < 3; ++k )
			CG_FillRect( x+40+29*k, y+30, 24, 5, k < ms.rank[i] ? msBlue : chosen && k == ms.rank[i] ? msGold : msShade );
	}
	Mission_Text( 185, 42, 270, 0.83f, msBlue, "FORCE POWERS", qtrue );
	Mission_Pic( 281, 77, 78, 100, va( "gfx/mp/NEW_f_icon_%s", msForce[f].icon ) );
	Mission_Text( 184, 187, 272, 0.85f, msGold, msForce[f].label, qtrue );
	Mission_Text( 184, 218, 272, 0.62f, msWhite, ms.rank[f] == 3 ? "Maximum rank" :
		va( "Level %d   >   Level %d", ms.rank[f], ms.rank[f]+1 ), qtrue );
	Mission_Text( 36, 282, 560, 0.78f, msGold, ms.force ? va( "Force point assigned to %s", msForce[ms.force-1].label ) :
		available ? "Allocate one Force point" : "All powers mastered", qfalse );
	Mission_String( va( "SP_INGAME_FORCE_%s_LVL%d_DESC", msForce[f].key, Q_min( 3, ms.rank[f]+1 ) ),
		msForce[f].label, text, sizeof( text ) );
	Mission_Paragraph( 36, 312, 565, ms.reply[0] ? 53 : 98, text );
	if ( ms.reply[0] ) {
		CG_FillRect( 36, 368, 565, 1, msFocus );
		Mission_Paragraph( 36, 375, 565, 43, ms.reply );
	}
	Mission_Footer( qtrue, (ms.force || !available) ? "WEAPONS   >" : NULL );
}

static void Mission_GearIcon( int i, int x, int y, int w, int h ) {
	Mission_Pic( x, y, w, h, va( "gfx/hud/w_icon_%s", msGear[i].icon ) );
}

static void Mission_Guns( void ) {
	char text[2048];
	const int f = ms.focus;
	Mission_Pic( 0, 0, 640, 480, "gfx/menus/weaponmenu_back" );
	Mission_Text( 20, 30, 90, 0.59f, msBlue, "EQUIPPED", qtrue );
	Mission_Pic( 40, 56, 49, 48, "gfx/hud/w_icon_lightsaber" );
	Mission_Pic( 40, 111, 49, 48, "gfx/hud/w_icon_blaster_pistol" );
	Mission_Text( 502, 30, 116, 0.59f, msBlue, "SELECTED", qtrue );
	for ( int k = 0; k < 3; ++k ) {
		if ( ms.gear[k] ) Mission_GearIcon( ms.gear[k]-1, 542, 52+40*k, 37, 37 );
		else CG_DrawRect( 545, 56+40*k, 30, 29, 1, msMuted );
	}
	Mission_Text( 133, 28, 346, 0.82f, msGold, msGear[f].label, qtrue );
	Mission_String( va( "SP_INGAME_%s_DESC", msGear[f].key ), msGear[f].label, text, sizeof( text ) );
	Mission_Paragraph( 139, 62, 337, 107, text );
	Mission_Text( 24, 183, 592, 0.61f, msBlue, "CHOOSE TWO WEAPONS", qtrue );
	Mission_Text( 24, 359, 592, 0.61f, msBlue, "CHOOSE ONE EXPLOSIVE", qtrue );
	for ( int i = 0; i < 11; ++i ) {
		if ( !Mission_GearAvailable( i ) ) continue;
		const int inset = ms.primaryCount == 6 && i >= 4 && i < 8 ? 148 : 0;
		const int x = i < 8 ? 26 + inset + 148 * (i%4) : 26 + 197 * (i-8);
		const int y = i < 8 ? (ms.primaryCount == 4 ? 242 : 206 + 72 * (i/4)) : 380;
		const int w = i < 8 ? 144 : 193, h = i < 8 ? 69 : 37;
		const qboolean picked = ms.gear[0] == i+1 || ms.gear[1] == i+1 || ms.gear[2] == i+1;
		Mission_Button( i, x, y, w, h );
		if ( picked ) CG_DrawRect( x, y, w, h, 1, msGold );
		Mission_GearIcon( i, x+(i < 8 ? 49 : 8), y+2, i < 8 ? 45 : 32, i < 8 ? 45 : 32 );
		Mission_Text( x+(i < 8 ? 5 : 42), y+(i < 8 ? 46 : 10), i < 8 ? 134 : 145,
			0.62f, picked ? msGold : msWhite, msGear[i].label, qtrue );
	}
	Mission_Footer( !ms.guns, ms.gear[0] && ms.gear[1] && ms.gear[2] ? "BEGIN   >" : NULL );
}

qboolean CG_MissionMenuDraw( void ) {
	if ( cgs.gametype != GT_SINGLE_PLAYER ) return qfalse;
	CG_CampaignUIParse();
	if ( !ms.open ) return qfalse;
	if ( !cg.snap || cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR || cg.demoPlayback ) {
		if ( ms.captured ) {
			trap->Key_SetCatcher( trap->Key_GetCatcher() & ~KEYCATCH_CGAME );
			ms.captured = qfalse;
		}
		return qfalse;
	}
	int keys = trap->Key_GetCatcher();
	if ( !(keys & KEYCATCH_CGAME) ) trap->Key_SetCatcher( keys | KEYCATCH_CGAME );
	ms.captured = qtrue;
	ms.numButtons = 0;
	trap->R_SetColor( NULL );
	if ( ms.page == MS_STYLE ) Mission_Style();
	else if ( ms.page == MS_SABER ) Mission_Saber();
	else if ( ms.page == MS_FORCE ) Mission_Force();
	else if ( ms.page == MS_GUNS ) Mission_Guns();
	else if ( ms.page == MS_READY ) {
		Mission_Pic( 0, 0, 640, 480, "gfx/menus/star_field" );
		Mission_Text( 32, 205, 576, 0.89f, msGold, "Waiting for the other players", qtrue );
	} else Mission_Map();
	if ( ms.goTime > cg.time ) {
		CG_FillRect( 514, 0, 126, 20, msShade );
		Mission_Text( 515, 1, 122, 0.62f, msWhite, va( "Launch in %ds", (ms.goTime - cg.time + 999)/1000 ), qtrue );
	}
	if ( ms.mouse ) Mission_Pic( ms.mx-2, ms.my-2, 20, 24, "gfx/menus/cursor1" );
	return qtrue;
}
