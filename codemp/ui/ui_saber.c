/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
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

/*
=======================================================================

USER INTERFACE SABER LOADING & DISPLAY CODE

=======================================================================
*/

#include "ui_local.h"
#include "ui_shared.h"

void WP_SaberLoadParms( void );
qboolean WP_SaberParseParm( const char *saberName, const char *parmname, char *saberData );
saber_colors_t TranslateSaberColor( const char *name );
const char *SaberColorToString( saber_colors_t color );
saber_styles_t TranslateSaberStyle( const char *name );
saberType_t TranslateSaberType( const char *name );

qboolean	ui_saber_parms_parsed = qfalse;

static qhandle_t redSaberGlowShader;
static qhandle_t redSaberCoreShader;
static qhandle_t orangeSaberGlowShader;
static qhandle_t orangeSaberCoreShader;
static qhandle_t yellowSaberGlowShader;
static qhandle_t yellowSaberCoreShader;
static qhandle_t greenSaberGlowShader;
static qhandle_t greenSaberCoreShader;
static qhandle_t blueSaberGlowShader;
static qhandle_t blueSaberCoreShader;
static qhandle_t purpleSaberGlowShader;
static qhandle_t purpleSaberCoreShader;
static qhandle_t rgbSaberGlowShader; 
static qhandle_t rgbSaberCoreShader;
static qhandle_t rgbSaberGlow2Shader;
static qhandle_t rgbSaberCore2Shader;
static qhandle_t rgbSaberTrail2Shader;
static qhandle_t rgbSaberGlow3Shader;
static qhandle_t rgbSaberCore3Shader;
static qhandle_t rgbSaberTrail3Shader;
static qhandle_t rgbSaberGlow4Shader;
static qhandle_t rgbSaberCore4Shader;
static qhandle_t rgbSaberTrail4Shader;
static qhandle_t rgbSaberGlow5Shader;
static qhandle_t rgbSaberCore5Shader;
static qhandle_t rgbSaberTrail5Shader;
static qhandle_t blackSaberGlowShader;
static qhandle_t blackSaberCoreShader;
static qhandle_t redblackSaberGlowShader;	// NicJK saber color 12
static qhandle_t redblackSaberCoreShader;
static qhandle_t blackBlurShader;

void UI_CacheSaberGlowGraphics( void )
{//FIXME: these get fucked by vid_restarts
	redSaberGlowShader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/red_glow" );
	redSaberCoreShader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/red_line" );
	orangeSaberGlowShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/orange_glow" );
	orangeSaberCoreShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/orange_line" );
	yellowSaberGlowShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/yellow_glow" );
	yellowSaberCoreShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/yellow_line" );
	greenSaberGlowShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/green_glow" );
	greenSaberCoreShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/green_line" );
	blueSaberGlowShader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/blue_glow" );
	blueSaberCoreShader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/blue_line" );
	purpleSaberGlowShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/purple_glow" );
	purpleSaberCoreShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/purple_line" );
	rgbSaberGlowShader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBglow1" );
	rgbSaberCoreShader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBcore1" );

	//Flame 1
	rgbSaberGlow2Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBglow2" );
	rgbSaberCore2Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBcore2" );
	rgbSaberTrail2Shader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBtrail2" );

	//Electric 1
	rgbSaberGlow3Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBglow3" );
	rgbSaberCore3Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBcore3" );
	rgbSaberTrail3Shader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBtrail3" );

	//Flame 2
	rgbSaberGlow4Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBglow4" );
	rgbSaberCore4Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBcore4" );
	rgbSaberTrail4Shader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBtrail4" );

	//Electric 2
	rgbSaberGlow5Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBglow5" );
	rgbSaberCore5Shader			= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBcore5" );
	rgbSaberTrail5Shader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/RGBtrail5" );

	//Black
	blackSaberGlowShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/blackglow" );
	blackSaberCoreShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/blackcore" );
	redblackSaberGlowShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/redblackglow" );
	redblackSaberCoreShader		= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/redblackcore" );
	blackBlurShader				= trap->R_RegisterShaderNoMip( "gfx/effects/sabers/blacktrail" );
}

qboolean UI_SaberModelForSaber( const char *saberName, char *saberModel )
{
	return WP_SaberParseParm( saberName, "saberModel", saberModel );
}

qboolean UI_SaberSkinForSaber( const char *saberName, char *saberSkin )
{
	return WP_SaberParseParm( saberName, "customSkin", saberSkin );
}

qboolean UI_SaberTypeForSaber( const char *saberName, char *saberType )
{
	return WP_SaberParseParm( saberName, "saberType", saberType );
}

int UI_SaberNumBladesForSaber( const char *saberName )
{
	int numBlades;
	char	numBladesString[8]={0};
	WP_SaberParseParm( saberName, "numBlades", numBladesString );
	numBlades = atoi( numBladesString );
	if ( numBlades < 1 )
	{
		numBlades = 1;
	}
	else if ( numBlades > 8 )
	{
		numBlades = 8;
	}
	return numBlades;
}

qboolean UI_SaberShouldDrawBlade( const char *saberName, int bladeNum )
{
	int bladeStyle2Start = 0, noBlade = 0;
	char	bladeStyle2StartString[8]={0};
	char	noBladeString[8]={0};
	WP_SaberParseParm( saberName, "bladeStyle2Start", bladeStyle2StartString );
	if ( bladeStyle2StartString[0] )
	{
		bladeStyle2Start = atoi( bladeStyle2StartString );
	}
	if ( bladeStyle2Start
		&& bladeNum >= bladeStyle2Start )
	{//use second blade style
		WP_SaberParseParm( saberName, "noBlade2", noBladeString );
		if ( noBladeString[0] )
		{
			noBlade = atoi( noBladeString );
		}
	}
	else
	{//use first blade style
		WP_SaberParseParm( saberName, "noBlade", noBladeString );
		if ( noBladeString[0] )
		{
			noBlade = atoi( noBladeString );
		}
	}
	return ((qboolean)(noBlade==0));
}

qboolean UI_IsSaberTwoHanded( const char *saberName )
{
	int twoHanded;
	char	twoHandedString[8]={0};
	WP_SaberParseParm( saberName, "twoHanded", twoHandedString );
	if ( !twoHandedString[0] )
	{//not defined defaults to "no"
		return qfalse;
	}
	twoHanded = atoi( twoHandedString );
	return ((qboolean)(twoHanded!=0));
}

float UI_SaberBladeLengthForSaber( const char *saberName, int bladeNum )
{
	char	lengthString[8]={0};
	float	length = 40.0f;
	WP_SaberParseParm( saberName, "saberLength", lengthString );
	if ( lengthString[0] )
	{
		length = atof( lengthString );
		if ( length < 0.0f )
		{
			length = 0.0f;
		}
	}

	WP_SaberParseParm( saberName, va("saberLength%d", bladeNum+1), lengthString );
	if ( lengthString[0] )
	{
		length = atof( lengthString );
		if ( length < 0.0f )
		{
			length = 0.0f;
		}
	}

	return length;
}

float UI_SaberBladeRadiusForSaber( const char *saberName, int bladeNum )
{
	char	radiusString[8]={0};
	float	radius = 3.0f;
	WP_SaberParseParm( saberName, "saberRadius", radiusString );
	if ( radiusString[0] )
	{
		radius = atof( radiusString );
		if ( radius < 0.0f )
		{
			radius = 0.0f;
		}
	}

	WP_SaberParseParm( saberName, va("saberRadius%d", bladeNum+1), radiusString );
	if ( radiusString[0] )
	{
		radius = atof( radiusString );
		if ( radius < 0.0f )
		{
			radius = 0.0f;
		}
	}

	return radius;
}

qboolean UI_SaberProperNameForSaber( const char *saberName, char *saberProperName )
{
	char	stringedSaberName[1024];
	qboolean ret = WP_SaberParseParm( saberName, "name", stringedSaberName );
	// if it's a stringed reference translate it
	if( ret && stringedSaberName[0] == '@')
	{
		trap->SE_GetStringTextString(&stringedSaberName[1], saberProperName, 1024);
	}
	else
	{
		// no stringed so just use it as it
		strcpy( saberProperName, stringedSaberName );
	}

	return ret;
}

qboolean UI_SaberValidForPlayerInMP( const char *saberName )
{
	char allowed [8]={0};
	if ( !WP_SaberParseParm( saberName, "notInMP", allowed ) )
	{//not defined, default is yes
		return qtrue;
	}
	if ( !allowed[0] )
	{//not defined, default is yes
		return qtrue;
	}
	else
	{//return value
		return ((qboolean)(atoi(allowed)==0));
	}
}

void UI_SaberLoadParms( void )
{
	ui_saber_parms_parsed = qtrue;
	UI_CacheSaberGlowGraphics();

	WP_SaberLoadParms();
}

static void UI_RGBForSaberColor( saber_colors_t color, vec3_t rgb, int bnum ) {
	int i;

	switch ( color ) {
	case SABER_RED:
		VectorSet( rgb, 1.0f, 0.2f, 0.2f );
		break;
	case SABER_ORANGE:
		VectorSet( rgb, 1.0f, 0.5f, 0.1f );
		break;
	case SABER_YELLOW:
		VectorSet( rgb, 1.0f, 1.0f, 0.2f );
		break;
	case SABER_GREEN:
		VectorSet( rgb, 0.2f, 1.0f, 0.2f );
		break;
	case SABER_BLUE:
		VectorSet( rgb, 0.2f, 0.4f, 1.0f );
		break;
	case SABER_PURPLE:
		VectorSet( rgb, 0.9f, 0.2f, 1.0f );
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet( rgb, 1.0f, 1.0f, 1.0f );
	default:
	case SABER_RGB:
		if ( bnum == 0 ) {
			rgb[0] = atoi( UI_Cvar_VariableString( "ui_sab1_r" ) );
			rgb[1] = atoi( UI_Cvar_VariableString( "ui_sab1_g" ) );
			rgb[2] = atoi( UI_Cvar_VariableString( "ui_sab1_b" ) );
		}
		else {
			rgb[0] = atoi( UI_Cvar_VariableString( "ui_sab2_r" ) );
			rgb[1] = atoi( UI_Cvar_VariableString( "ui_sab2_g" ) );
			rgb[2] = atoi( UI_Cvar_VariableString( "ui_sab2_b" ) );
		}
		for ( i = 0; i < 3; i++ )
			rgb[i] /= 255;
		break;
	}
}

void UI_DoSaber( vec3_t origin, vec3_t dir, float length, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum )
{
	vec3_t		mid, rgb = { 1,1,1 };
	qhandle_t	blade = 0, glow = 0;
	refEntity_t saber, sbak;
	float radiusmult, radiusRange, radiusStart, pulse;
	int i;

	// if the thing is so short, just forget even adding me.
	if ( length < 0.5f )
		return;

	// Find the midpoint of the saber for lighting purposes
	VectorMA( origin, length * 0.5f, dir, mid );

	switch( color )
	{
		case SABER_RED:
			glow = redSaberGlowShader;
			blade = redSaberCoreShader;
			break;
		case SABER_ORANGE:
			glow = orangeSaberGlowShader;
			blade = orangeSaberCoreShader;
			break;
		case SABER_YELLOW:
			glow = yellowSaberGlowShader;
			blade = yellowSaberCoreShader;
			break;
		case SABER_GREEN:
			glow = greenSaberGlowShader;
			blade = greenSaberCoreShader;
			break;
		case SABER_BLUE:
			glow = blueSaberGlowShader;
			blade = blueSaberCoreShader;
			break;
		case SABER_PURPLE:
			glow = purpleSaberGlowShader;
			blade = purpleSaberCoreShader;
			break;
		case SABER_RGB:
		default:
			glow = rgbSaberGlowShader;
			blade = rgbSaberCoreShader;
			break;
		case SABER_FLAME1:
			glow = rgbSaberGlow2Shader;
			blade = rgbSaberCore2Shader;
			break;
		case SABER_ELEC1:
			glow = rgbSaberGlow3Shader;
			blade = rgbSaberCore3Shader;
			break;
		case SABER_FLAME2:
			glow = rgbSaberGlow4Shader;
			blade = rgbSaberCore4Shader;
			break;
		case SABER_ELEC2:
			glow = rgbSaberGlow5Shader;
			blade = rgbSaberCore5Shader;
			break;
		case SABER_BLACK:
		case SABER_REDBLACK:
			glow = (color == SABER_REDBLACK) ? redblackSaberGlowShader : blackSaberGlowShader;
			blade = (color == SABER_REDBLACK) ? redblackSaberCoreShader : blackSaberCoreShader;
			break;
	}

	UI_RGBForSaberColor( color, rgb, bnum );

	memset( &saber, 0, sizeof( refEntity_t ));

	// Saber glow is it's own ref type because it uses a ton of sprites, otherwise it would eat up too many
	//	refEnts to do each glow blob individually
	saber.saberLength = length;

	// Jeff, I did this because I foolishly wished to have a bright halo as the saber is unleashed.
	// It's not quite what I'd hoped tho.  If you have any ideas, go for it!  --Pat
	if (length < lengthMax )
		radiusmult = 1.0 + (2.0 / length);		// Note this creates a curve, and length cannot be < 0.5.
	else
		radiusmult = 1.0;

	for ( i = 0; i < 3; i++ )
		rgb[i] *= 255;

	radiusRange = radius * 0.075f;
	radiusStart = radius-radiusRange;

	saber.radius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange)*radiusmult;
	//saber.radius = (2.8f + Q_flrand(-1.0f, 1.0f) * 0.2f)*radiusmult;

	VectorCopy( origin, saber.origin );
	VectorCopy( dir, saber.axis[0] );
	saber.reType = RT_SABER_GLOW;
	saber.customShader = glow;
	if ( color < SABER_RGB )
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for ( i = 0; i < 3; i++ )
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 0xff;
	}

	trap->R_AddRefEntityToScene( &saber );
	saber.renderfx = rfx;

	// Do the hot core
	VectorMA( origin, length, dir, saber.origin );
	VectorMA( origin, -1, dir, saber.oldorigin );
	saber.customShader = blade;
	saber.reType = RT_LINE;
	radiusStart = radius/3.0f;
	saber.radius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange)*radiusmult;
//	saber.radius = (1.0 + Q_flrand(-1.0f, 1.0f) * 0.2f)*radiusmult;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;

	memcpy( &sbak, &saber, sizeof(sbak) );

	if ( color >= SABER_RGB ) {
		switch ( color ) {
		default:
		case SABER_RGB:
			sbak.customShader = rgbSaberCoreShader;
			break;
		case SABER_FLAME1:
			sbak.customShader = rgbSaberCore2Shader;
			break;
		case SABER_ELEC1:
			sbak.customShader = rgbSaberCore3Shader;
			break;
		case SABER_FLAME2:
			sbak.customShader = rgbSaberCore4Shader;
			break;
		case SABER_ELEC2:
			sbak.customShader = rgbSaberCore5Shader;
			break;
		case SABER_BLACK:
		case SABER_REDBLACK:
			sbak.customShader = (color == SABER_REDBLACK) ? redblackSaberCoreShader : blackSaberCoreShader;
			break;
		}
	}

	sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;

	pulse = Q_fabs(sinf((float)trap->Milliseconds() / 400.0f)) * 0.1f;
	sbak.radius = pulse + 1.0f;

	trap->R_AddRefEntityToScene( &sbak );
}


// NicJK: the saber screen's preview in the SFX blade style the game uses (cg_SFXSabers): a still blade as the game draws
// it for each film style (cg_players.c CG_DoSFXSaber*): that style's glow and core shaders for the colour (ROTS Blu-ray
// and OT Restored grades as set), its sizes with the cg_SFXSabersGlowSize* / CoreSize* settings, its glow strength per
// colour; a still blade is drawn twice there (the blade and its trail at the same place), so it is here.
static const char *UI_SFXColourName( saber_colors_t color )
{
	switch ( color ) {
	case SABER_RED:		return "red";
	case SABER_ORANGE:	return "orange";
	case SABER_YELLOW:	return "yellow";
	case SABER_GREEN:	return "green";
	case SABER_PURPLE:	return "purple";
	case SABER_BLUE:	return "blue";
	default:			return NULL;	// RGB and the rest
	}
}

static float UI_SFXSize( const char *cvar )
{
	const float v = trap->Cvar_VariableValue( cvar );
	return v < 0.1f ? 0.1f : v;	// (as the game's CG_SFXSIZE)
}

static qboolean UI_DoSFXSaber( int style, vec3_t origin, vec3_t dir, float length, float lengthMax, float radius,
	saber_colors_t color, int bnum )
{
	const char *c = UI_SFXColourName( color );
	const qboolean rotsBluray = (qboolean)( trap->Cvar_VariableValue( "cg_SFXSabersROTSBluray" ) == 1.0f );
	const qboolean otRestored = (qboolean)( trap->Cvar_VariableValue( "cg_SFXSabersOTrestored" ) == 1.0f );
	char glowName[MAX_QPATH], coreName[MAX_QPATH];
	const char *glowSize, *coreSize;
	qhandle_t glow, core;
	vec3_t mid, rgb = { 1, 1, 1 };
	refEntity_t saber;
	float len, v1, v2, radiusmult, effectradius, coreradius, effectalpha, rgbScale = 0.66f;
	int i, pass;

	if ( length < 0.5f )
		return qtrue;

	switch ( style ) {
	case 1:		// TPM
		Com_sprintf( glowName, sizeof( glowName ), c ? "gfx/effects/sabers/%s_glow_tpm4k" : "gfx/effects/sabers/RGBglow1_tpm4k", c );
		Q_strncpyz( coreName, "SFX_Sabers/saber_blade_tpm_4k", sizeof( coreName ) );
		glowSize = "cg_SFXSabersGlowSizeTPM"; coreSize = "cg_SFXSabersCoreSizeTPM";
		break;
	case 11:	// TPM theatrical
		Com_sprintf( glowName, sizeof( glowName ), c ? "gfx/effects/sabers/%s_glow_tpm" : "gfx/effects/sabers/RGBglow1_tpm", c );
		Q_strncpyz( coreName, "SFX_Sabers/saber_blade_tpm", sizeof( coreName ) );
		glowSize = "cg_SFXSabersGlowSizeTPM"; coreSize = "cg_SFXSabersCoreSizeTPM";
		break;
	case 2:		// AOTC
		Com_sprintf( glowName, sizeof( glowName ), c ? "gfx/effects/sabers/%s_glow_aotc" : "gfx/effects/sabers/RGBglow1ep2_theatrical", c );
		Q_strncpyz( coreName, "SFX_Sabers/saber_blade_aotc", sizeof( coreName ) );
		glowSize = "cg_SFXSabersGlowSizeAOTC"; coreSize = "cg_SFXSabersCoreSizeAOTC";
		break;
	case 3:		// ROTS (Blu-ray grade for red, green, purple, blue when set)
		if ( !c )
			Q_strncpyz( glowName, "gfx/effects/sabers/RGBglow1_rots", sizeof( glowName ) );
		else
			Com_sprintf( glowName, sizeof( glowName ), "gfx/effects/sabers/%s_glow_rots%s", c,
				( rotsBluray && ( color == SABER_RED || color == SABER_GREEN || color == SABER_PURPLE || color == SABER_BLUE ) ) ? "_bluray" : "" );
		Q_strncpyz( coreName, "SFX_Sabers/saber_blade", sizeof( coreName ) );
		glowSize = "cg_SFXSabersGlowSizeROTS"; coreSize = "cg_SFXSabersCoreSizeROTS";
		break;
	case 4:		// OT (restored grade for red, green, blue when set)
	{
		const char *rest = ( otRestored && ( color == SABER_RED || color == SABER_GREEN || color == SABER_BLUE ) ) ? "_restored" : "";
		Com_sprintf( glowName, sizeof( glowName ), "gfx/effects/sabers/ot_%s_glow%s", c ? c : "rgb", c ? rest : "" );
		Com_sprintf( coreName, sizeof( coreName ), "SFX_Sabers/ot_%s_blade%s", c ? c : "rgb", c ? rest : "" );
		glowSize = "cg_SFXSabersGlowSizeOT"; coreSize = "cg_SFXSabersCoreSizeOT";
		break;
	}
	case 44:	// McQuarrie
		Com_sprintf( glowName, sizeof( glowName ), "gfx/effects/sabers/mcquarrie_%s_glow", c ? c : "rgb" );
		Com_sprintf( coreName, sizeof( coreName ), "SFX_Sabers/mcquarrie_%s_blade", c ? c : "rgb" );
		glowSize = "cg_SFXSabersGlowSizeMcquarrie"; coreSize = "cg_SFXSabersCoreSizeMcquarrie";
		break;
	case 7:		// Ahsoka
		Com_sprintf( glowName, sizeof( glowName ), "gfx/effects/sabers/ahsoka_%s_glow", c ? c : "rgb" );
		Com_sprintf( coreName, sizeof( coreName ), "SFX_Sabers/ahsoka_%s_blade", c ? c : "rgb" );
		glowSize = "cg_SFXSabersGlowSizeAhsoka"; coreSize = "cg_SFXSabersCoreSizeAhsoka";
		rgbScale = 0.77f;
		break;
	default:
		return qfalse;	// (vanilla, Vanilla + SFX Trail: the game's own blade)
	}
	if ( color == SABER_BLACK || color == SABER_REDBLACK ) {	// (the game's black blades in every style)
		Q_strncpyz( glowName, color == SABER_REDBLACK ? "gfx/effects/sabers/redblackglow" : "gfx/effects/sabers/blackglow", sizeof( glowName ) );
		Q_strncpyz( coreName, color == SABER_REDBLACK ? "gfx/effects/sabers/redblackcore" : "gfx/effects/sabers/blackcore", sizeof( coreName ) );
	}
	glow = trap->R_RegisterShaderNoMip( glowName );
	core = trap->R_RegisterShaderNoMip( coreName );

	VectorMA( origin, length * 0.5f, dir, mid );
	len = VectorLength( mid );	// (the preview's camera sits at the origin)
	if ( len > 4000 )
		len = 4000;
	else if ( len < 1 )
		len = 1;
	v1 = ( len + 400 ) / 400;
	v2 = ( len + 4000 ) / 4000;
	radiusmult = ( length < lengthMax ) ? 0.5f + ( ( length / lengthMax ) / 2 ) : 1.0f;

	if ( style == 4 || style == 44 ) {
		const float radiusRange = radius * 0.075f, radiusStart = radius / 3.0f;
		coreradius = ( radiusStart + Q_flrand( -1.0f, 1.0f ) * radiusRange ) * radiusmult * UI_SFXSize( coreSize );
		effectradius = ( radius + Q_flrand( -1.0f, 1.0f ) * radiusRange ) * radiusmult * UI_SFXSize( glowSize );
	}
	else {
		coreradius = ( ( radius * 0.4f * v2 ) + Q_flrand( -0.9f, 0.9f ) * 0.1f ) * radiusmult * UI_SFXSize( coreSize );
		effectradius = ( ( radius * 1.6f * v1 ) + 1.5f * 0.1f ) * radiusmult * UI_SFXSize( glowSize );
	}

	// a still blade's glow: half strength, times the colour's own (the game's numbers)
	if ( color == SABER_BLUE )
		effectalpha = 0.5f;
	else if ( color == SABER_GREEN || color == SABER_YELLOW || color == SABER_ORANGE )
		effectalpha = 0.5f * 0.75f;
	else
		effectalpha = 0.5f * 0.85f;

	if ( color >= SABER_RGB ) {
		UI_RGBForSaberColor( color, rgb, bnum );
		VectorScale( rgb, rgbScale * 255.0f, rgb );
	}

	for ( pass = 0; pass < 2; pass++ ) {	// (the blade, and its trail at the same place)
		memset( &saber, 0, sizeof( saber ) );
		if ( length - ( effectradius / 2 ) > 0 ) {
			saber.radius = effectradius;
			saber.saberLength = length - ( saber.radius / 2 );
			VectorCopy( origin, saber.origin );
			VectorCopy( dir, saber.axis[0] );
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if ( color < SABER_RGB )
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = (byte)( 255 * effectalpha );
			else {
				for ( i = 0; i < 3; i++ )
					saber.shaderRGBA[i] = (byte)( rgb[i] * effectalpha );
				saber.shaderRGBA[3] = (byte)( 255 * effectalpha );
			}
			trap->R_AddRefEntityToScene( &saber );
		}
		memset( &saber, 0, sizeof( saber ) );
		VectorMA( origin, length, dir, saber.origin );
		VectorMA( origin, -1, dir, saber.oldorigin );
		saber.customShader = core;
		saber.reType = RT_LINE;
		saber.radius = coreradius;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if ( color < SABER_RGB )
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for ( i = 0; i < 3; i++ )
				saber.shaderRGBA[i] = (byte)rgb[i];
			saber.shaderRGBA[3] = 0xff;
		}
		trap->R_AddRefEntityToScene( &saber );
	}
	return qtrue;
}

void UI_SaberDrawBlade( itemDef_t *item, char *saberName, int saberModel, saberType_t saberType, vec3_t origin, vec3_t angles, int bladeNum )
{
	char bladeColorString[MAX_QPATH];
	saber_colors_t bladeColor;
	float bladeLength,bladeRadius;
	vec3_t	bladeOrigin={0};
	matrix3_t	axis;
//	vec3_t	angles={0};
	mdxaBone_t	boltMatrix;
	qboolean tagHack = qfalse;
	int snum;
	char *tagName;
	int bolt;
	float scale;

    memset (axis, 0, sizeof (axis));

	if ( (item->flags&ITF_ISSABER) && saberModel < 2 )
	{
		snum = 0;
		trap->Cvar_VariableStringBuffer("ui_saber_color", bladeColorString, sizeof(bladeColorString) );
	}
	else//if ( item->flags&ITF_ISSABER2 ) - presumed
	{
		snum = 1;
		trap->Cvar_VariableStringBuffer("ui_saber2_color", bladeColorString, sizeof(bladeColorString) );
	}

	if ( !trap->G2API_HasGhoul2ModelOnIndex(&(item->ghoul2),saberModel) )
	{//invalid index!
		return;
	}

	bladeColor = TranslateSaberColor( bladeColorString );

	bladeLength = UI_SaberBladeLengthForSaber( saberName, bladeNum );
	bladeRadius = UI_SaberBladeRadiusForSaber( saberName, bladeNum );

	tagName = va( "*blade%d", bladeNum+1 );
	bolt = trap->G2API_AddBolt( item->ghoul2,saberModel, tagName );

	if ( bolt == -1 )
	{
		tagHack = qtrue;
		//hmm, just fall back to the most basic tag (this will also make it work with pre-JKA saber models
		bolt = trap->G2API_AddBolt( item->ghoul2,saberModel, "*flash" );
		if ( bolt == -1 )
		{//no tag_flash either?!!
			bolt = 0;
		}
	}

//	angles[PITCH] = curYaw;
//	angles[ROLL] = 0;

	trap->G2API_GetBoltMatrix( item->ghoul2, saberModel, bolt, &boltMatrix, angles, origin, uiInfo.uiDC.realTime, NULL, vec3_origin );//NULL was cgs.model_draw

	// work the matrix axis stuff into the original axis and origins used.
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, bladeOrigin);
	BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, axis[0]);//front (was NEGATIVE_Y, but the md3->glm exporter screws up this tag somethin' awful)
																//		...changed this back to NEGATIVE_Y
	BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_X, axis[1]);//right ... and changed this to NEGATIVE_X
	BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_Z, axis[2]);//up

	// Where do I get scale from?
//	scale = DC->xscale;
	scale = 1.0f;

	if ( tagHack )
	{
		switch ( saberType )
		{
		case SABER_SINGLE:
				VectorMA( bladeOrigin, scale, axis[0], bladeOrigin );
			break;
		case SABER_DAGGER:
		case SABER_LANCE:
			break;
		case SABER_STAFF:
			if ( bladeNum == 0 )
			{
				VectorMA( bladeOrigin, 12*scale, axis[0], bladeOrigin );
			}
			if ( bladeNum == 1 )
			{
				VectorScale( axis[0], -1, axis[0] );
				VectorMA( bladeOrigin, 12*scale, axis[0], bladeOrigin );
			}
			break;
		case SABER_BROAD:
			if ( bladeNum == 0 )
			{
				VectorMA( bladeOrigin, -1*scale, axis[1], bladeOrigin );
			}
			else if ( bladeNum == 1 )
			{
				VectorMA( bladeOrigin, 1*scale, axis[1], bladeOrigin );
			}
			break;
		case SABER_PRONG:
			if ( bladeNum == 0 )
			{
				VectorMA( bladeOrigin, -3*scale, axis[1], bladeOrigin );
			}
			else if ( bladeNum == 1 )
			{
				VectorMA( bladeOrigin, 3*scale, axis[1], bladeOrigin );
			}
			break;
		case SABER_ARC:
			VectorSubtract( axis[1], axis[2], axis[1] );
			VectorNormalize( axis[1] );
			switch ( bladeNum )
			{
			case 0:
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				VectorScale( axis[0], 0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			case 1:
				VectorScale( axis[0], 0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			case 2:
				VectorMA( bladeOrigin, -8*scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			case 3:
				VectorMA( bladeOrigin, -16*scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			}
			break;
		case SABER_SAI:
			if ( bladeNum == 1 )
			{
				VectorMA( bladeOrigin, -3*scale, axis[1], bladeOrigin );
			}
			else if ( bladeNum == 2 )
			{
				VectorMA( bladeOrigin, 3*scale, axis[1], bladeOrigin );
			}
			break;
		case SABER_CLAW:
			switch ( bladeNum )
			{
			case 0:
				VectorMA( bladeOrigin, 2*scale, axis[0], bladeOrigin );
				VectorMA( bladeOrigin, 2*scale, axis[2], bladeOrigin );
				break;
			case 1:
				VectorMA( bladeOrigin, 2*scale, axis[0], bladeOrigin );
				VectorMA( bladeOrigin, 2*scale, axis[2], bladeOrigin );
				VectorMA( bladeOrigin, 2*scale, axis[1], bladeOrigin );
				break;
			case 2:
				VectorMA( bladeOrigin, 2*scale, axis[0], bladeOrigin );
				VectorMA( bladeOrigin, 2*scale, axis[2], bladeOrigin );
				VectorMA( bladeOrigin, -2*scale, axis[1], bladeOrigin );
				break;
			}
			break;
		case SABER_STAR:
			switch ( bladeNum )
			{
			case 0:
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				break;
			case 1:
				VectorScale( axis[0], 0.33f, axis[0] );
				VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				break;
			case 2:
				VectorScale( axis[0], -0.33f, axis[0] );
				VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				break;
			case 3:
				VectorScale( axis[0], -1, axis[0] );
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				break;
			case 4:
				VectorScale( axis[0], -0.33f, axis[0] );
				VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				break;
			case 5:
				VectorScale( axis[0], 0.33f, axis[0] );
				VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				VectorMA( bladeOrigin, 8*scale, axis[0], bladeOrigin );
				break;
			}
			break;
		case SABER_TRIDENT:
			switch ( bladeNum )
			{
			case 0:
				VectorMA( bladeOrigin, 24*scale, axis[0], bladeOrigin );
				break;
			case 1:
				VectorMA( bladeOrigin, -6*scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24*scale, axis[0], bladeOrigin );
				break;
			case 2:
				VectorMA( bladeOrigin, 6*scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24*scale, axis[0], bladeOrigin );
				break;
			case 3:
				VectorMA( bladeOrigin, -32*scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -1, axis[0] );
				break;
			}
			break;
		case SABER_SITH_SWORD:
			//no blade
			break;
		default:
			break;
		}
	}
	if ( saberType == SABER_SITH_SWORD )
	{//draw no blade
		return;
	}

	if ( !UI_DoSFXSaber( (int)trap->Cvar_VariableValue( "cg_SFXSabers" ), bladeOrigin, axis[0], bladeLength, bladeLength,
		bladeRadius, bladeColor, snum ) )
		UI_DoSaber( bladeOrigin, axis[0], bladeLength, bladeLength, bladeRadius, bladeColor, 0, qfalse, 0, snum );
}

void UI_GetSaberForMenu( char *saber, int saberNum )
{
	char saberTypeString[MAX_QPATH]={0};
	saberType_t saberType = SABER_NONE;

	if ( saberNum == 0 )
	{
		trap->Cvar_VariableStringBuffer("ui_saber", saber, MAX_QPATH );
		if ( !UI_SaberValidForPlayerInMP( saber ) )
		{
			trap->Cvar_Set( "ui_saber", DEFAULT_SABER );
			trap->Cvar_VariableStringBuffer("ui_saber", saber, MAX_QPATH );
		}
	}
	else
	{
		trap->Cvar_VariableStringBuffer("ui_saber2", saber, MAX_QPATH );
		if ( !UI_SaberValidForPlayerInMP( saber ) )
		{
			trap->Cvar_Set( "ui_saber2", DEFAULT_SABER );
			trap->Cvar_VariableStringBuffer("ui_saber2", saber, MAX_QPATH );
		}
	}
	//read this from the sabers.cfg
	UI_SaberTypeForSaber( saber, saberTypeString );
	if ( saberTypeString[0] )
	{
		saberType = TranslateSaberType( saberTypeString );
	}

	switch ( uiInfo.movesTitleIndex )
	{
	case 0://MD_ACROBATICS:
		break;
	case 1://MD_SINGLE_FAST:
	case 2://MD_SINGLE_MEDIUM:
	case 3://MD_SINGLE_STRONG:
		if ( saberType != SABER_SINGLE )
		{
			Q_strncpyz(saber, DEFAULT_SABER, MAX_QPATH);
		}
		break;
	case 4://MD_DUAL_SABERS:
		if ( saberType != SABER_SINGLE )
		{
			Q_strncpyz(saber, DEFAULT_SABER, MAX_QPATH);
		}
		break;
	case 5://MD_SABER_STAFF:
		if ( saberType == SABER_SINGLE || saberType == SABER_NONE )
		{
			Q_strncpyz(saber, DEFAULT_SABER_STAFF, MAX_QPATH);
		}
		break;
	}
}

void UI_SaberDrawBlades( itemDef_t *item, vec3_t origin, vec3_t angles )
{
	//NOTE: only allows one saber type in view at a time
	char saber[MAX_QPATH];
	int saberNum = 0;
	int saberModel = 0;
	int	numSabers = 1;

	if ( (item->flags&ITF_ISCHARACTER)//hacked sabermoves sabers in character's hand
		&& uiInfo.movesTitleIndex == 4 /*MD_DUAL_SABERS*/ )
	{
		numSabers = 2;
	}

	for ( saberNum = 0; saberNum < numSabers; saberNum++ )
	{
		if ( (item->flags&ITF_ISCHARACTER) )//hacked sabermoves sabers in character's hand
		{
			UI_GetSaberForMenu( saber, saberNum );
			saberModel = saberNum + 1;
		}
		else if ( (item->flags&ITF_ISSABER) )
		{
			trap->Cvar_VariableStringBuffer("ui_saber", saber, sizeof(saber) );
			if ( !UI_SaberValidForPlayerInMP( saber ) )
			{
				trap->Cvar_Set( "ui_saber", DEFAULT_SABER );
				trap->Cvar_VariableStringBuffer("ui_saber", saber, sizeof(saber) );
			}
			saberModel = 0;
		}
		else if ( (item->flags&ITF_ISSABER2) )
		{
			trap->Cvar_VariableStringBuffer("ui_saber2", saber, sizeof(saber) );
			if ( !UI_SaberValidForPlayerInMP( saber ) )
			{
				trap->Cvar_Set( "ui_saber2", DEFAULT_SABER );
				trap->Cvar_VariableStringBuffer("ui_saber2", saber, sizeof(saber) );
			}
			saberModel = 0;
		}
		else
		{
			return;
		}
		if ( saber[0] )
		{
			saberType_t saberType;
			int curBlade = 0;
			int numBlades = UI_SaberNumBladesForSaber( saber );
			if ( numBlades )
			{//okay, here we go, time to draw each blade...
				char	saberTypeString[MAX_QPATH]={0};
				UI_SaberTypeForSaber( saber, saberTypeString );
				saberType = TranslateSaberType( saberTypeString );
				for ( curBlade = 0; curBlade < numBlades; curBlade++ )
				{
					if ( UI_SaberShouldDrawBlade( saber, curBlade ) )
					{
						UI_SaberDrawBlade( item, saber, saberModel, saberType, origin, angles, curBlade );
					}
				}
			}
		}
	}
}

void UI_SaberAttachToChar( itemDef_t *item )
{
	int	numSabers = 1;
 	int	saberNum = 0;

	if ( trap->G2API_HasGhoul2ModelOnIndex(&(item->ghoul2),2) )
	{//remove any extra models
		trap->G2API_RemoveGhoul2Model(&(item->ghoul2), 2);
	}
	if ( trap->G2API_HasGhoul2ModelOnIndex(&(item->ghoul2),1) )
	{//remove any extra models
		trap->G2API_RemoveGhoul2Model(&(item->ghoul2), 1);
	}

	if ( uiInfo.movesTitleIndex == 4 /*MD_DUAL_SABERS*/ )
	{
		numSabers = 2;
	}

	for ( saberNum = 0; saberNum < numSabers; saberNum++ )
	{
		//bolt sabers
		char modelPath[MAX_QPATH];
		char skinPath[MAX_QPATH];
		char saber[MAX_QPATH];

		UI_GetSaberForMenu( saber, saberNum );

		if ( UI_SaberModelForSaber( saber, modelPath ) )
		{//successfully found a model
			int g2Saber = trap->G2API_InitGhoul2Model( &(item->ghoul2), modelPath, 0, 0, 0, 0, 0 ); //add the model
			if ( g2Saber )
			{
				int boltNum;
				//get the customSkin, if any
				if ( UI_SaberSkinForSaber( saber, skinPath ) )
				{
					int g2skin = trap->R_RegisterSkin(skinPath);
					trap->G2API_SetSkin( item->ghoul2, g2Saber, 0, g2skin );//this is going to set the surfs on/off matching the skin file
				}
				else
				{
					trap->G2API_SetSkin( item->ghoul2, g2Saber, 0, 0 );//turn off custom skin
				}
				if ( saberNum == 0 )
				{
					boltNum = trap->G2API_AddBolt( item->ghoul2, 0, "*r_hand");
				}
				else
				{
					boltNum = trap->G2API_AddBolt( item->ghoul2, 0, "*l_hand");
				}
				trap->G2API_AttachG2Model( item->ghoul2, g2Saber, item->ghoul2, boltNum, 0);
			}
		}
	}
}
