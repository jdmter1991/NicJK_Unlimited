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
}

void CG_CampaignUIInit( void )
{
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
