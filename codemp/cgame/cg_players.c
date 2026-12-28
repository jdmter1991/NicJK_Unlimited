/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

// cg_players.c -- handle the media and animation for player entities
#include "cg_local.h"
#include "game/bg_campaign.h"
#include "game/bg_campaign_maps.h"
#include "ghoul2/G2.h"
#include "game/bg_saga.h"
#include "game/bg_animremap.h"
#include "game/bg_rootmotion.h"
#include "game/bg_rots_body.h"
#include "cJSON.h"
#include "hud_tribes.h"
#include "cg_expforce.h"
#include "cg_swtorfx.h"

extern int			cgSiegeTeam1PlShader;
extern int			cgSiegeTeam2PlShader;

extern void CG_AddRadarEnt(centity_t *cent);	//cg_ents.c
extern void CG_AddBracketedEnt(centity_t *cent);	//cg_ents.c
extern qboolean CG_InFighter( void );
extern qboolean WP_SaberBladeUseSecondBladeStyle( saberInfo_t *saber, int bladeNum );


//for g2 surface routines
#define TURN_ON				0x00000000
#define TURN_OFF			0x00000100

extern stringID_table_t animTable [MAX_ANIMATIONS+1];

char	*cg_customSoundNames[MAX_CUSTOM_SOUNDS] = {
	"*death1",
	"*death2",
	"*death3",
	"*jump1",
	"*pain25",
	"*pain50",
	"*pain75",
	"*pain100",
	"*falling1",
	"*choke1",
	"*choke2",
	"*choke3",
	"*gasp",
	"*land1",
	"*taunt",
	"*roll",
	NULL
};

//NPC sounds:
//Used as a supplement to the basic set for enemies and hazard team
// (keep numbers in ascending order in order for variant-capping to work)
const char	*cg_customCombatSoundNames[MAX_CUSTOM_COMBAT_SOUNDS] =
{
	"*anger1",	//Say when acquire an enemy when didn't have one before
	"*anger2",
	"*anger3",
	"*victory1",	//Say when killed an enemy
	"*victory2",
	"*victory3",
	"*confuse1",	//Say when confused
	"*confuse2",
	"*confuse3",
	"*pushed1",	//Say when force-pushed
	"*pushed2",
	"*pushed3",
	"*choke1",
	"*choke2",
	"*choke3",
	"*ffwarn",
	"*ffturn",
	NULL
};

//Used as a supplement to the basic set for stormtroopers
// (keep numbers in ascending order in order for variant-capping to work)
const char	*cg_customExtraSoundNames[MAX_CUSTOM_EXTRA_SOUNDS] =
{
	"*chase1",
	"*chase2",
	"*chase3",
	"*cover1",
	"*cover2",
	"*cover3",
	"*cover4",
	"*cover5",
	"*detected1",
	"*detected2",
	"*detected3",
	"*detected4",
	"*detected5",
	"*lost1",
	"*outflank1",
	"*outflank2",
	"*escaping1",
	"*escaping2",
	"*escaping3",
	"*giveup1",
	"*giveup2",
	"*giveup3",
	"*giveup4",
	"*look1",
	"*look2",
	"*sight1",
	"*sight2",
	"*sight3",
	"*sound1",
	"*sound2",
	"*sound3",
	"*suspicious1",
	"*suspicious2",
	"*suspicious3",
	"*suspicious4",
	"*suspicious5",
	NULL
};

//Used as a supplement to the basic set for jedi
// (keep numbers in ascending order in order for variant-capping to work)
const char	*cg_customJediSoundNames[MAX_CUSTOM_JEDI_SOUNDS] =
{
	"*combat1",
	"*combat2",
	"*combat3",
	"*jdetected1",
	"*jdetected2",
	"*jdetected3",
	"*taunt1",
	"*taunt2",
	"*taunt3",
	"*jchase1",
	"*jchase2",
	"*jchase3",
	"*jlost1",
	"*jlost2",
	"*jlost3",
	"*deflect1",
	"*deflect2",
	"*deflect3",
	"*gloat1",
	"*gloat2",
	"*gloat3",
	"*pushfail",
	NULL
};

//Used for DUEL taunts
const char	*cg_customDuelSoundNames[MAX_CUSTOM_DUEL_SOUNDS] =
{
	"*anger1",	//Say when acquire an enemy when didn't have one before
	"*anger2",
	"*anger3",
	"*victory1",	//Say when killed an enemy
	"*victory2",
	"*victory3",
	"*taunt1",
	"*taunt2",
	"*taunt3",
	"*deflect1",
	"*deflect2",
	"*deflect3",
	"*gloat1",
	"*gloat2",
	"*gloat3",
	NULL
};

void CG_Disintegration(centity_t *cent, refEntity_t *ent);

/*
================
CG_CustomSound

================
*/
sfxHandle_t	CG_CustomSound( int clientNum, const char *soundName ) {
	clientInfo_t *ci;
	int			i;
	int			numCSounds = 0;
	int			numCComSounds = 0;
	int			numCExSounds = 0;
	int			numCJediSounds = 0;
	int			numCSiegeSounds = 0;
	int			numCVGSSounds = 0;
	int			numCDuelSounds = 0;
	char		lSoundName[MAX_QPATH];

	if ( soundName[0] != '*' ) {
		return trap->S_RegisterSound( soundName );
	}

	COM_StripExtension( soundName, lSoundName, sizeof( lSoundName ) );

	if ( clientNum < 0 )
	{
		clientNum = 0;
	}

	if (clientNum >= MAX_CLIENTS)
	{
		ci = cg_entities[clientNum].npcClient;
	}
	else
	{
		ci = &cgs.clientinfo[ clientNum ];
	}

	if (!ci)
	{
		return 0;
	}

	for (i = 0; i < MAX_CUSTOM_SOUNDS; i++)
	{
		if (!cg_customSoundNames[i])
		{
			numCSounds = i;
			break;
		}
	}

	if (clientNum >= MAX_CLIENTS)
	{ //these are only for npc's
		for (i = 0; i < MAX_CUSTOM_SOUNDS; i++)
		{
			if (!cg_customCombatSoundNames[i])
			{
				numCComSounds = i;
				break;
			}
		}

		for (i = 0; i < MAX_CUSTOM_SOUNDS; i++)
		{
			if (!cg_customExtraSoundNames[i])
			{
				numCExSounds = i;
				break;
			}
		}

		for (i = 0; i < MAX_CUSTOM_SOUNDS; i++)
		{
			if (!cg_customJediSoundNames[i])
			{
				numCJediSounds = i;
				break;
			}
		}
	}

    if (cgs.gametype >= GT_TEAM || com_buildScript.integer)
	{ //siege only
		for (i = 0; i < MAX_CUSTOM_SIEGE_SOUNDS; i++)
		{
			if (!bg_customSiegeSoundNames[i])
			{
				numCSiegeSounds = i;
				break;
			}
		}
	}

	for (i = 0; i < MAX_CUSTOM_VGS_SOUNDS; i++)
	{
		if (!bg_customVGSSoundNames[i])
		{
			numCVGSSounds = i;
			break;
		}
	}

    //if (cgs.gametype == GT_DUEL || cgs.gametype == GT_POWERDUEL || com_buildScript.integer)
	{ //Duel only
		for (i = 0; i < MAX_CUSTOM_SOUNDS; i++)
		{
			if (!cg_customDuelSoundNames[i])
			{
				numCDuelSounds = i;
				break;
			}
		}
	}

	for ( i = 0 ; i < MAX_CUSTOM_SOUNDS ; i++ )
	{
		if ( i < numCSounds && !strcmp( lSoundName, cg_customSoundNames[i] ) )
		{
			return ci->sounds[i];
		}
		else if ( (cgs.gametype >= GT_TEAM || com_buildScript.integer) && i < numCSiegeSounds && !strcmp( lSoundName, bg_customSiegeSoundNames[i] ) )
		{ //siege only
			return ci->siegeSounds[i];
		}
		else if ( i < numCDuelSounds && !strcmp( lSoundName, cg_customDuelSoundNames[i] ) )
		{ //duel?
			return ci->duelSounds[i];
		}
		else if ( clientNum >= MAX_CLIENTS && i < numCComSounds && !strcmp( lSoundName, cg_customCombatSoundNames[i] ) )
		{ //npc only
			return ci->combatSounds[i];
		}
		else if ( clientNum >= MAX_CLIENTS && i < numCExSounds && !strcmp( lSoundName, cg_customExtraSoundNames[i] ) )
		{ //npc only
			return ci->extraSounds[i];
		}
		else if ( clientNum >= MAX_CLIENTS && i < numCJediSounds && !strcmp( lSoundName, cg_customJediSoundNames[i] ) )
		{ //npc only
			return ci->jediSounds[i];
		}
	}

	for (i = 0; i < MAX_CUSTOM_VGS_SOUNDS; i++) {
		if (i < numCVGSSounds && !strcmp(lSoundName, bg_customVGSSoundNames[i])) {
            if (ci->gender == GENDER_FEMALE) {
                return cgs.media.femaleVGSSounds[i];
            } else {
                return cgs.media.maleVGSSounds[i];
            }
        }
	}

	//trap->Error( ERR_DROP, "Unknown custom sound: %s", lSoundName );
#ifndef FINAL_BUILD
	Com_Printf( "Unknown custom sound: %s\n", lSoundName );
#endif
	return 0;
}

/*
=============================================================================

CLIENT INFO

=============================================================================
*/
#define MAX_SURF_LIST_SIZE	1024
qboolean CG_ParseSurfsFile( const char *modelName, const char *skinName, char *surfOff, char *surfOn )
{
	const char	*text_p;
	int			len;
	const char	*token;
	const char	*value;
	char		text[20000];
	char		sfilename[MAX_QPATH];
	fileHandle_t	f;
	int			i = 0;

	while (skinName && skinName[i])
	{
		if (skinName[i] == '|')
		{ //this is a multi-part skin, said skins do not support .surf files
			return qfalse;
		}

		i++;
	}


	// Load and parse .surf file
	Com_sprintf( sfilename, sizeof( sfilename ), "models/players/%s/model_%s.surf", modelName, skinName );

	// load the file
	len = trap->FS_Open( sfilename, &f, FS_READ );
	if ( len <= 0 )
	{//no file
		return qfalse;
	}
	if ( len >= sizeof( text ) - 1 )
	{
		Com_Printf( "File %s too long\n", sfilename );
		trap->FS_Close( f );
		return qfalse;
	}

	trap->FS_Read( text, len, f );
	text[len] = 0;
	trap->FS_Close( f );

	// parse the text
	text_p = text;

	surfOff[0] = '\0';
	surfOn[0] = '\0';

	COM_BeginParseSession ("CG_ParseSurfsFile");

	// read information for surfOff and surfOn
	while ( 1 )
	{
		token = COM_ParseExt( &text_p, qtrue );
		if ( !token || !token[0] )
		{
			break;
		}

		// surfOff
		if ( !Q_stricmp( token, "surfOff" ) )
		{
			if ( COM_ParseString( &text_p, &value ) )
			{
				continue;
			}
			if ( surfOff && surfOff[0] )
			{
				Q_strcat( surfOff, MAX_SURF_LIST_SIZE, "," );
				Q_strcat( surfOff, MAX_SURF_LIST_SIZE, value );
			}
			else
			{
				Q_strncpyz( surfOff, value, MAX_SURF_LIST_SIZE );
			}
			continue;
		}

		// surfOn
		if ( !Q_stricmp( token, "surfOn" ) )
		{
			if ( COM_ParseString( &text_p, &value ) )
			{
				continue;
			}
			if ( surfOn && surfOn[0] )
			{
				Q_strcat( surfOn, MAX_SURF_LIST_SIZE, ",");
				Q_strcat( surfOn, MAX_SURF_LIST_SIZE, value );
			}
			else
			{
				Q_strncpyz( surfOn, value, MAX_SURF_LIST_SIZE );
			}
			continue;
		}
	}
	return qtrue;
}

/*
==========================
CG_RegisterClientModelname
==========================
*/
qboolean BG_IsValidCharacterModel(const char *modelName, const char *skinName);
qboolean BG_ValidateSkinForTeam( const char *modelName, char *skinName, int team, float *colors );

/*
CG_OwnSkeletonPlayer

NicJK: is this player model shown on its own skeleton (its own GLA, animation.cfg, actions - BG_OwnSkeletonModel)? Only
when the server plays it so too (g_ownSkeletons in its serverinfo): a stock server gives that player the game's stand-in,
and its timing and saber traces with it - this client then shows the stand-in as well.
*/
qboolean CG_OwnSkeletonPlayer( const char *modelName )
{
	if ( !atoi( Info_ValueForKey( CG_ConfigString( CS_SERVERINFO ), "g_ownSkeletons" ) ) )
	{
		return qfalse;
	}
	return BG_OwnSkeletonModel( modelName );
}

/*
==================
CG_OwnSkeletonBolts

NicJK: a model on its own skeleton has none of the game's names for the bone that moves it and for its lower back: SWTOR's
names, then those of "Revenge of the Sith". Bolts it has already are kept.
==================
*/
static void CG_OwnSkeletonBolts( clientInfo_t *ci, void *ghoul2 )
{
	static const char *motion[] = { "Root", "model_root" };
	static const char *lowerBack[] = { "LowerBack", "Pelvis", "Root", "spine1_g" };
	int i;

	for ( i = 0; i < (int)ARRAY_LEN( motion ) && ci->bolt_motion == -1; i++ )
	{
		ci->bolt_motion = trap->G2API_AddBolt( ghoul2, 0, motion[i] );
	}
	for ( i = 0; i < (int)ARRAY_LEN( lowerBack ) && ci->bolt_llumbar == -1; i++ )
	{
		ci->bolt_llumbar = trap->G2API_AddBolt( ghoul2, 0, lowerBack[i] );
	}
}

static qboolean CG_RegisterClientModelname( clientInfo_t *ci, const char *modelName, const char *skinName, const char *teamName, int clientNum ) {
	int handle;
	char		afilename[MAX_QPATH];
	char		/**GLAName,*/ *slash;
	char		GLAName[MAX_QPATH];
	vec3_t	tempVec = {0,0,0};
	qboolean badModel = qfalse;
	char	surfOff[MAX_SURF_LIST_SIZE];
	char	surfOn[MAX_SURF_LIST_SIZE];
	int		checkSkin;
	char	*useSkinName;
	qboolean triedStandIn = qfalse; // NicJK

retryModel:
	if (badModel)
	{
		const rotsBody_t *fighter = triedStandIn ? NULL : BG_RotsBody( modelName ); // NicJK

		// NicJK: the default model itself was rejected (e.g. an per-model-anims-config.cfg
		// "skeleton" line gave it a GLA that is not humanoid): stop instead of
		// retrying the same model forever
		if (modelName && !Q_stricmp(modelName, DEFAULT_MODEL))
		{
			Com_Printf(S_COLOR_YELLOW "WARNING: default model %s could not be used (check per-model-anims-config.cfg skeleton lines)\n", DEFAULT_MODEL);
			return qfalse;
		}
#if 0
		if (modelName && modelName[0])
		{
			Com_Printf("WARNING: Attempted to load an unsupported multiplayer model %s! (bad or missing bone, or missing animation sequence)\n", modelName);
		}
#endif
		// NicJK: a fighter of "Revenge of the Sith" without his skeleton is shown as the character that his rots.cfg names
		triedStandIn = qtrue;
		modelName = fighter ? fighter->standIn : DEFAULT_MODEL;
		skinName = "default";

		badModel = qfalse;
	}

	// First things first.  If this is a ghoul2 model, then let's make sure we demolish this first.
	if (ci->ghoul2Model && trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
	{
		trap->G2API_CleanGhoul2Models(&(ci->ghoul2Model));
	}

	if (!BG_IsValidCharacterModel(modelName, skinName))
	{
		modelName = DEFAULT_MODEL;
		skinName = "default";
	}

	if ( cgs.gametype >= GT_TEAM && !cgs.jediVmerc && cgs.gametype != GT_SIEGE )
	{ //We won't force colors for siege.
		BG_ValidateSkinForTeam( ci->modelName, ci->skinName, ci->team, ci->colorOverride );
		skinName = ci->skinName;
	}
	else
	{
		ci->colorOverride[0] = ci->colorOverride[1] = ci->colorOverride[2] = 0.0f;
	}

	// fix for transparent custom skin parts
	if (strchr(skinName, '|')
		&& strstr(skinName,"head")
		&& strstr(skinName,"torso")
		&& strstr(skinName,"lower"))
	{//three part skin
		useSkinName = va("models/players/%s/|%s", modelName, skinName);
	}
	else
	{
		useSkinName = va("models/players/%s/model_%s.skin", modelName, skinName);
	}

	checkSkin = trap->R_RegisterSkin(useSkinName);

	if (checkSkin)
	{
		ci->torsoSkin = checkSkin;
	}
	else
	{ //fallback to the default skin
		ci->torsoSkin = trap->R_RegisterSkin(va("models/players/%s/model_default.skin", modelName, skinName));
	}
	Com_sprintf( afilename, sizeof( afilename ), "models/players/%s/model.glm", modelName );
	handle = trap->G2API_InitGhoul2Model(&ci->ghoul2Model, afilename, 0, ci->torsoSkin, 0, 0, 0);

	if (handle<0)
	{
		return qfalse;
	}

	// The model is now loaded.

	trap->G2API_SetSkin(ci->ghoul2Model, 0, ci->torsoSkin, ci->torsoSkin);

	GLAName[0] = 0;

	trap->G2API_GetGLAName( ci->ghoul2Model, 0, GLAName);
	if (GLAName[0] != 0)
	{
		if (!strstr(GLAName, "players/_humanoid/") /*&&
			(!strstr(GLAName, "players/rockettrooper/") || cgs.gametype != GT_SIEGE)*/ //only allow rockettrooper in siege
			&& !(cg_permodelanims.integer && BG_AnimRemap_OwnSkeleton(GLAName)) // NicJK: a model's own humanoid skeleton (animremap)
			&& !CG_OwnSkeletonPlayer(modelName)) // NicJK: a model on its own skeleton, when the server plays it so too
		{ //Bad!
			badModel = qtrue;
			goto retryModel;
		}
	}

	if (!BGPAFtextLoaded)
	{
		if (GLAName[0] == 0/*GLAName == NULL*/)
		{
			badModel = qtrue;
			goto retryModel;
		}
		Q_strncpyz( afilename, GLAName, sizeof( afilename ));
		slash = Q_strrchr( afilename, '/' );
		if ( slash )
		{
			strcpy(slash, "/animation.cfg");
		}	// Now afilename holds just the path to the animation.cfg
		else
		{	// Didn't find any slashes, this is a raw filename right in base (whish isn't a good thing)
			return qfalse;
		}

		// NicJK animremap: a model on its own humanoid skeleton still plays the humanoid game table
		if (cg_permodelanims.integer && BG_AnimRemap_OwnSkeleton(GLAName))
			Q_strncpyz( afilename, "models/players/_humanoid/animation.cfg", sizeof( afilename ) );
		// NicJK: a model on its own skeleton - the humanoid table is loaded here all the same (the game's own; its own
		// table comes with its entity, CG_G2SkelForModel)
		if (CG_OwnSkeletonPlayer(modelName))
			Q_strncpyz( afilename, "models/players/_humanoid/animation.cfg", sizeof( afilename ) );

		//rww - All player models must use humanoid, no matter what.
		if (Q_stricmp(afilename, "models/players/_humanoid/animation.cfg") /*&&
			Q_stricmp(afilename, "models/players/rockettrooper/animation.cfg")*/)
		{
			Com_Printf( "Model does not use supported animation config.\n");
			return qfalse;
		}
		else if (BG_ParseAnimationFile("models/players/_humanoid/animation.cfg", bgHumanoidAnimations, qtrue) == -1)
		{
			Com_Printf( "Failed to load animation file models/players/_humanoid/animation.cfg\n" );
			return qfalse;
		}

		BG_ParseAnimationEvtFile( "models/players/_humanoid/", 0, -1 ); //get the sounds for the humanoid anims
//		if (cgs.gametype == GT_SIEGE)
//		{
//			BG_ParseAnimationEvtFile( "models/players/rockettrooper/", 1, 1 ); //parse rockettrooper too
//		}
		//For the time being, we're going to have all real players use the generic humanoid soundset and that's it.
		//Only npc's will use model-specific soundsets.

	//	BG_ParseAnimationSndFile(va("models/players/%s/", modelName), 0, -1);
	}
	else if (!bgAllEvents[0].eventsParsed)
	{ //make sure the player anim sounds are loaded even if the anims already are
		BG_ParseAnimationEvtFile( "models/players/_humanoid/", 0, -1 );
//		if (cgs.gametype == GT_SIEGE)
//		{
//			BG_ParseAnimationEvtFile( "models/players/rockettrooper/", 1, 1 );
//		}
	}

	if ( CG_ParseSurfsFile( modelName, skinName, surfOff, surfOn ) )
	{//turn on/off any surfs
		const char	*token;
		const char	*p;

		//Now turn on/off any surfaces
		if ( surfOff[0] )
		{
			p = surfOff;
			COM_BeginParseSession ("CG_RegisterClientModelname: surfOff");
			while ( 1 )
			{
				token = COM_ParseExt( &p, qtrue );
				if ( !token[0] )
				{//reached end of list
					break;
				}
				//turn off this surf
				trap->G2API_SetSurfaceOnOff( ci->ghoul2Model, token, 0x00000002/*G2SURFACEFLAG_OFF*/ );
			}
		}
		if ( surfOn[0] )
		{
			p = surfOn;
			COM_BeginParseSession ("CG_RegisterClientModelname: surfOn");
			while ( 1 )
			{
				token = COM_ParseExt( &p, qtrue );
				if ( !token[0] )
				{//reached end of list
					break;
				}
				//turn on this surf
				trap->G2API_SetSurfaceOnOff( ci->ghoul2Model, token, 0 );
			}
		}
	}


	ci->bolt_rhand = trap->G2API_AddBolt(ci->ghoul2Model, 0, "*r_hand");

	if (!trap->G2API_SetBoneAnim(ci->ghoul2Model, 0, "model_root", 0, 12, BONE_ANIM_OVERRIDE_LOOP, 1.0f, cg.time, -1, -1))
	{
		badModel = qtrue;
	}

	// (NicJK: a model on its own skeleton has SWTOR's bones, not these - its look and lean come from cg_pose.c, as the
	// NicJK NPCs')
	if (!CG_OwnSkeletonPlayer(modelName) && !trap->G2API_SetBoneAngles(ci->ghoul2Model, 0, "upper_lumbar", tempVec, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, NULL, 0, cg.time))
	{
		badModel = qtrue;
	}

	if (!CG_OwnSkeletonPlayer(modelName) && !trap->G2API_SetBoneAngles(ci->ghoul2Model, 0, "cranium", tempVec, BONE_ANGLES_POSTMULT, POSITIVE_Z, NEGATIVE_Y, POSITIVE_X, NULL, 0, cg.time))
	{
		badModel = qtrue;
	}

	ci->bolt_lhand = trap->G2API_AddBolt(ci->ghoul2Model, 0, "*l_hand");

	//rhand must always be first bolt. lhand always second. Whichever you want the
	//jetpack bolted to must always be third.
	trap->G2API_AddBolt(ci->ghoul2Model, 0, "*chestg");

	//claw bolts
	trap->G2API_AddBolt(ci->ghoul2Model, 0, "*r_hand_cap_r_arm");
	trap->G2API_AddBolt(ci->ghoul2Model, 0, "*l_hand_cap_l_arm");

	ci->bolt_head = trap->G2API_AddBolt(ci->ghoul2Model, 0, "*head_top");
	if (ci->bolt_head == -1)
	{
		ci->bolt_head = trap->G2API_AddBolt(ci->ghoul2Model, 0, "ceyebrow");
	}

	ci->bolt_motion = trap->G2API_AddBolt(ci->ghoul2Model, 0, "Motion");

	//We need a lower lumbar bolt for footsteps
	ci->bolt_llumbar = trap->G2API_AddBolt(ci->ghoul2Model, 0, "lower_lumbar");

	if (CG_OwnSkeletonPlayer(modelName))
	{
		CG_OwnSkeletonBolts(ci, ci->ghoul2Model);
	}

	if (ci->bolt_rhand == -1 || ci->bolt_lhand == -1 || ci->bolt_head == -1 || ci->bolt_motion == -1 || ci->bolt_llumbar == -1)
	{
		badModel = qtrue;
	}

	if (badModel)
	{
		goto retryModel;
	}

	if (!Q_stricmp(modelName, "boba_fett"))
	{ //special case, turn off the jetpack surfs
		trap->G2API_SetSurfaceOnOff(ci->ghoul2Model, "torso_rjet", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(ci->ghoul2Model, "torso_cjet", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(ci->ghoul2Model, "torso_ljet", TURN_OFF);
	}

//	ent->s.radius = 90;

	if (clientNum != -1)
	{
		/*
		if (cg_entities[clientNum].ghoul2 && trap->G2_HaveWeGhoul2Models(cg_entities[clientNum].ghoul2))
		{
			trap->G2API_CleanGhoul2Models(&(cg_entities[clientNum].ghoul2));
		}
		trap->G2API_DuplicateGhoul2Instance(ci->ghoul2Model, &cg_entities[clientNum].ghoul2);
		*/

		cg_entities[clientNum].ghoul2weapon = NULL;
	}

	Q_strncpyz (ci->teamName, teamName, sizeof(ci->teamName));

	// Model icon for drawing the portrait on screen
	ci->modelIcon = trap->R_RegisterShaderNoMip ( va ( "models/players/%s/icon_%s", modelName, skinName ) );
	if (!ci->modelIcon)
	{
        int i = 0;
		int j;
		char iconName[1024];
		strcpy(iconName, "icon_");
		j = strlen(iconName);
		while (skinName[i] && skinName[i] != '|' && j < 1024)
		{
            iconName[j] = skinName[i];
			j++;
			i++;
		}
		iconName[j] = 0;
		if (skinName[i] == '|')
		{ //looks like it actually may be a custom model skin, let's try getting the icon...
			ci->modelIcon = trap->R_RegisterShaderNoMip ( va ( "models/players/%s/%s", modelName, iconName ) );
		}
	}
	return qtrue;
}

/*
====================
CG_ColorFromString
====================
*/
static void CG_ColorFromString( const char *v, vec3_t color ) {
	int val;

	VectorClear( color );

	val = atoi( v );

	if ( val < 1 || val > 7 ) {
		VectorSet( color, 1, 1, 1 );
		return;
	}

	if ( val & 1 ) {
		color[2] = 1.0f;
	}
	if ( val & 2 ) {
		color[1] = 1.0f;
	}
	if ( val & 4 ) {
		color[0] = 1.0f;
	}
}

/*
====================
CG_ColorFromInt
====================
*/
static void CG_ColorFromInt( int val, vec3_t color ) {
	VectorClear( color );

	if ( val < 1 || val > 7 ) {
		VectorSet( color, 1, 1, 1 );
		return;
	}

	if ( val & 1 ) {
		color[2] = 1.0f;
	}
	if ( val & 2 ) {
		color[1] = 1.0f;
	}
	if ( val & 4 ) {
		color[0] = 1.0f;
	}
}

//load anim info
int CG_G2SkelForModel(void *g2)
{
	char GLAName[MAX_QPATH];

	GLAName[0] = 0;
	trap->G2API_GetGLAName(g2, 0, GLAName);

	// NicJK animremap: a model's own humanoid skeleton plays the humanoid game
	// (table 0); its own frames are applied where it is drawn
	if (cg_permodelanims.integer && BG_AnimRemap_OwnSkeleton(GLAName))
		return 0;

	return BG_ModelAnimSet( GLAName, cgs.gametype == GT_SINGLE_PLAYER );
}

//get the appropriate anim events file index
int CG_G2EvIndexForModel(void *g2, int animIndex)
{
	int evtIndex = -1;
	char GLAName[MAX_QPATH];
	char *slash;

	if (animIndex == -1)
	{
		assert(!"shouldn't happen, bad animIndex");
		return -1;
	}

	GLAName[0] = 0;
	trap->G2API_GetGLAName(g2, 0, GLAName);

	// NicJK animremap: a model's own skeleton has its own animevents.cfg, keyed
	// to the frames of its own animation.cfg
	if (cg_permodelanims.integer && BG_AnimRemap_OwnSkeleton(GLAName))
	{
		int ownSlot = BG_AnimRemap_OwnSkeletonSlot(GLAName);
		if (ownSlot >= 0)
			animIndex = ownSlot;
	}

	slash = Q_strrchr( GLAName, '/' );
	if ( slash )
	{
		slash++;
		*slash = 0;

		evtIndex = BG_ParseAnimationEvtFile(GLAName, animIndex, bgNumAnimEvents);
	}

	return evtIndex;
}

// NicJK: the custom sounds of a model are looked up once per level. A player's info is rebuilt whenever its
// configstring changes (a respawn that changes the sabers, a name or team change), and every rebuild used to open
// sounds.cfg and register every custom sound again: file opens inside the pk3s, many times a second with 31 bots.
typedef struct {
	char		modelName[MAX_QPATH], skinName[MAX_QPATH];
	qboolean	modelloaded, isDefaultModel, teamSounds;
	gender_t	gender;
	sfxHandle_t	sounds[MAX_CUSTOM_SOUNDS], siegeSounds[MAX_CUSTOM_SIEGE_SOUNDS], duelSounds[MAX_CUSTOM_DUEL_SOUNDS];
} ciSoundCache_t;
#define CI_SOUND_CACHE	64
static ciSoundCache_t	ciSoundCache[CI_SOUND_CACHE];
static int				ciSoundCacheNum, ciSoundCacheNext;

void CG_ClearCISoundCache( void )
{
	ciSoundCacheNum = ciSoundCacheNext = 0;
}

static void CG_LoadCISoundsUncached(clientInfo_t *ci, qboolean modelloaded, qboolean isDefaultModel);

void CG_LoadCISounds(clientInfo_t *ci, qboolean modelloaded, qboolean isDefaultModel)
{
	const qboolean teamSounds = ( cgs.gametype >= GT_TEAM || com_buildScript.integer ) ? qtrue : qfalse;
	ciSoundCache_t *c;
	int i;

	for ( i = 0; i < ciSoundCacheNum; i++ ) {
		c = &ciSoundCache[i];
		if ( c->modelloaded == modelloaded && c->isDefaultModel == isDefaultModel && c->teamSounds == teamSounds
			&& ( !isDefaultModel || c->gender == ci->gender )
			&& !Q_stricmp( c->modelName, ci->modelName ) && !Q_stricmp( c->skinName, ci->skinName ) ) {
			ci->gender = c->gender;
			memcpy( ci->sounds, c->sounds, sizeof( ci->sounds ) );
			memcpy( ci->siegeSounds, c->siegeSounds, sizeof( ci->siegeSounds ) );
			memcpy( ci->duelSounds, c->duelSounds, sizeof( ci->duelSounds ) );
			return;
		}
	}

	CG_LoadCISoundsUncached( ci, modelloaded, isDefaultModel );

	c = &ciSoundCache[ciSoundCacheNext];
	ciSoundCacheNext = ( ciSoundCacheNext + 1 ) % CI_SOUND_CACHE;
	if ( ciSoundCacheNum < CI_SOUND_CACHE )
		ciSoundCacheNum++;
	Q_strncpyz( c->modelName, ci->modelName, sizeof( c->modelName ) );
	Q_strncpyz( c->skinName, ci->skinName, sizeof( c->skinName ) );
	c->modelloaded = modelloaded; c->isDefaultModel = isDefaultModel; c->teamSounds = teamSounds;
	c->gender = ci->gender;
	memcpy( c->sounds, ci->sounds, sizeof( c->sounds ) );
	memcpy( c->siegeSounds, ci->siegeSounds, sizeof( c->siegeSounds ) );
	memcpy( c->duelSounds, ci->duelSounds, sizeof( c->duelSounds ) );
}

static void CG_LoadCISoundsUncached(clientInfo_t *ci, qboolean modelloaded, qboolean isDefaultModel)
{
	fileHandle_t f;
	qboolean	isFemale = qfalse;
	int			i = 0;
	int			fLen = 0;
	const char	*dir;
	char		soundpath[MAX_QPATH];
	char		soundName[1024];
	const char	*s;

	dir = ci->modelName;

	if ( !ci->skinName[0] || !Q_stricmp( "default", ci->skinName ) )
	{//try default sounds.cfg first
		fLen = trap->FS_Open(va("models/players/%s/sounds.cfg", dir), &f, FS_READ);
		if ( !f )
		{//no?  Look for _default sounds.cfg
			fLen = trap->FS_Open(va("models/players/%s/sounds_default.cfg", dir), &f, FS_READ);
		}
	}
	else
	{//use the .skin associated with this skin
		fLen = trap->FS_Open(va("models/players/%s/sounds_%s.cfg", dir, ci->skinName), &f, FS_READ);
		if ( !f )
		{//fall back to default sounds
			fLen = trap->FS_Open(va("models/players/%s/sounds.cfg", dir), &f, FS_READ);
		}
	}

	soundpath[0] = 0;

	if (!isDefaultModel)
	{
		if (f)
		{
			trap->FS_Read(soundpath, fLen, f);
			soundpath[fLen] = 0;

			i = fLen;

			while (i >= 0 && soundpath[i] != '\n') {
				if (soundpath[i] == 'f') {
					isFemale = qtrue;
					soundpath[i] = 0;
				}
				i--;
			}

			i = 0;

			while (soundpath[i] && soundpath[i] != '\r' && soundpath[i] != '\n') {
				i++;
			}
			soundpath[i] = 0;

			trap->FS_Close(f);
		}
	}
	else
	{ //use ci gender for default models
		if (ci->gender == GENDER_FEMALE)
			isFemale = qtrue;
		else
			isFemale = qfalse;
	}

	if (isFemale)
		ci->gender = GENDER_FEMALE;
	else
		ci->gender = GENDER_MALE;

	trap->S_Shutup(qtrue);

	for ( i = 0 ; i < MAX_CUSTOM_SOUNDS ; i++ )
	{
		s = cg_customSoundNames[i];
		if ( !s ) {
			break;
		}

		Com_sprintf(soundName, sizeof(soundName), "%s", s+1);
		COM_StripExtension(soundName, soundName, sizeof( soundName ) );
		//strip the extension because we might want .mp3's

		ci->sounds[i] = 0;
		// if the model didn't load use the sounds of the default model
		if (soundpath[0])
		{
			ci->sounds[i] = trap->S_RegisterSound( va("sound/chars/%s/misc/%s", soundpath, soundName) );
		}
		else
		{
			if (modelloaded)
			{
				ci->sounds[i] = trap->S_RegisterSound( va("sound/chars/%s/misc/%s", dir, soundName) );
			}
		}

		if (!ci->sounds[i])
		{ //failed the load, try one out of the generic path
			if (isFemale)
			{
				ci->sounds[i] = trap->S_RegisterSound( va("sound/%s/%s", DEFAULT_FEMALE_SOUNDPATH, soundName) );
			}
			else
			{
				ci->sounds[i] = trap->S_RegisterSound( va("sound/%s/%s", DEFAULT_MALE_SOUNDPATH, soundName) );
			}
		}

		if (!ci->sounds[i] && i == 15) //"*roll"
			ci->sounds[i] = ci->sounds[3]; //fallback to jumpsound if model doesn't have a custom roll sound
	}

	if (cgs.gametype >= GT_TEAM || com_buildScript.integer)
	{ //load the siege sounds then
		for ( i = 0 ; i < MAX_CUSTOM_SIEGE_SOUNDS; i++ )
		{
			s = bg_customSiegeSoundNames[i];
			if ( !s )
			{
				break;
			}

			Com_sprintf(soundName, sizeof(soundName), "%s", s+1);
			COM_StripExtension(soundName, soundName, sizeof( soundName ) );
			//strip the extension because we might want .mp3's

			ci->siegeSounds[i] = 0;
			// if the model didn't load use the sounds of the default model
			if (soundpath[0])
			{
				ci->siegeSounds[i] = trap->S_RegisterSound( va("sound/chars/%s/misc/%s", soundpath, soundName) );
				if ( !ci->siegeSounds[i] )
					ci->siegeSounds[i] = trap->S_RegisterSound( va( "sound/%s/%s", soundpath, soundName ) );
			}
			else
			{
				if (modelloaded)
				{
					ci->siegeSounds[i] = trap->S_RegisterSound( va("sound/chars/%s/misc/%s", dir, soundName) );
				}
			}

			if (!ci->siegeSounds[i])
			{ //failed the load, try one out of the generic path
				if (isFemale)
				{
					ci->siegeSounds[i] = trap->S_RegisterSound( va("sound/%s/%s", DEFAULT_FEMALE_SOUNDPATH, soundName) );
				}
				else
				{
					ci->siegeSounds[i] = trap->S_RegisterSound( va("sound/%s/%s", DEFAULT_MALE_SOUNDPATH, soundName) );
				}
			}
		}
	}

	//if (cgs.gametype == GT_DUEL ||cgs.gametype == GT_POWERDUEL || com_buildScript.integer)
	{ //load the Duel sounds then
		for ( i = 0 ; i < MAX_CUSTOM_DUEL_SOUNDS; i++ )
		{
			s = cg_customDuelSoundNames[i];
			if ( !s )
			{
				break;
			}

			Com_sprintf(soundName, sizeof(soundName), "%s", s+1);
			COM_StripExtension(soundName, soundName, sizeof( soundName ) );
			//strip the extension because we might want .mp3's

			ci->duelSounds[i] = 0;
			// if the model didn't load use the sounds of the default model
			if (soundpath[0])
			{
				ci->duelSounds[i] = trap->S_RegisterSound( va("sound/chars/%s/misc/%s", soundpath, soundName) );
			}
			else
			{
				if (modelloaded)
				{
					ci->duelSounds[i] = trap->S_RegisterSound( va("sound/chars/%s/misc/%s", dir, soundName) );
				}
			}

			if (!ci->duelSounds[i])
			{ //failed the load, try one out of the generic path
				if (isFemale)
				{
					ci->duelSounds[i] = trap->S_RegisterSound( va("sound/%s/%s", DEFAULT_FEMALE_SOUNDPATH, soundName) );
				}
				else
				{
					ci->duelSounds[i] = trap->S_RegisterSound( va("sound/%s/%s", DEFAULT_MALE_SOUNDPATH, soundName) );
				}
			}
		}
	}

	trap->S_Shutup(qfalse);
}

static char *defaultModelTable[] = {
	 "luke" ,
	 "jedi_rm" ,
	 "jedi_kdm" ,
	 "jedi_hm" ,
	 "rodian" ,
	 "jedi" ,
	 "prisoner" ,
	 "imperial" ,
	 "bespin_cop" ,
	 "rebel" ,
};
static const int MAX_DEFAULT_MODELS = ARRAY_LEN(defaultModelTable);

static char *defaultFemaleModelTable[] = {
	 "alora" ,
	 "alora2" ,
	 "jedi_hf" ,
	 "jedi_tf" ,
	 "jedi_zf" ,
	 "monmothma" , //viewers found this one confusing to fight against
	 "tavion_new" ,
	 "tavion" ,
};
static const int MAX_DEFAULT_FEMALE_MODELS = ARRAY_LEN(defaultFemaleModelTable);

static char *defaultSkinTable[] = {
	 "default" ,
	 "red" ,
	 "blue" ,
};
static const int MAX_DEFAULT_SKINS = ARRAY_LEN(defaultSkinTable);

static char *jadenFemaleTwilekHeadTable[] = {
	 "head_a1" ,
	 "head_a2" ,
	//{ "head_a3" }, //no
	 "head_a4" ,
	 "head_b1" ,
	 "head_b2" ,
	 "head_b3" ,
	 "head_b4" ,
};
static const int MAX_JADENTF_HEADS = ARRAY_LEN(jadenFemaleTwilekHeadTable);

static char *jadenFemaleHeadTable[] = {
	 "head_a1" ,
	 "head_b1" ,
	 "head_c1" ,
};
static const int MAX_JADENF_HEADS = ARRAY_LEN(jadenFemaleHeadTable);

static char *jadenFemaleTorsoTable[] = {
	 "torso_a1" ,
	 "torso_b1" ,
	 "torso_c1" ,
	 "torso_d1" ,
	 "torso_e1" ,
	 "torso_f1" ,
	//{ "torso_g1" }, //no
};
static const int MAX_JADENF_TORSOS = ARRAY_LEN(jadenFemaleTorsoTable);

static char *jadenFemaleLowerTable[] = {
	 "lower_a1" ,
	 "lower_b1" ,
	 "lower_c1" ,
	 "lower_d1" ,
	//{ "lower_e1" }, //no
};
static const int MAX_JADENF_LOWERS = ARRAY_LEN(jadenFemaleLowerTable);

static char *jadenMaleHumanHeadTable[] = {
	 "head_a1" ,
	 "head_a2" ,
	 "head_b1" ,
	 "head_b2" ,
	 "head_c1" ,
};
static const int MAX_JADENHM_HEADS = ARRAY_LEN(jadenMaleHumanHeadTable);

static char *jadenMaleHeadTable[] = {
	 "head_a1" ,
	 "head_b1" ,
	 "head_c1" ,
};
static const int MAX_JADENM_HEADS = ARRAY_LEN(jadenMaleHeadTable);

static char *jadenMaleHumanTorsoTable[] = {
	 "torso_a1" ,
	 "torso_b1" ,
	 "torso_c1" ,
	 "torso_d1" ,
	 "torso_d2" ,
	 "torso_e1" ,
	 "torso_f1" ,
};
static const int MAX_JADENHM_TORSOS = ARRAY_LEN(jadenMaleHumanTorsoTable);

static char *jadenMaleTorsoTable[] = {
	 "torso_a1" ,
	 "torso_b1" ,
	 "torso_c1" ,
	 "torso_d1" ,
	 "torso_e1" ,
	 "torso_f1" ,
};
static const int MAX_JADENM_TORSOS = ARRAY_LEN(jadenMaleTorsoTable);

static char *jadenMaleLowerTable[] = {
	 "lower_a1" ,
	 "lower_b1" ,
	 "lower_c1" ,
	 "lower_d1" ,
};
static const int MAX_JADENM_LOWERS = ARRAY_LEN(jadenMaleLowerTable);



/*
===================
CG_LoadClientInfo

Load it now, taking the disk hits.
This will usually be deferred to a safe time
===================
*/
void CG_LoadClientInfo( clientInfo_t *ci ) {
	qboolean	modelloaded;
	qboolean	isDefaultModel;
	int			clientNum;
	int			i;
	char		teamname[MAX_QPATH];
	char		*fallbackModel = DEFAULT_MODEL;
	char		*customDefaultModel = DEFAULT_MODEL;

	if ( !cg_defaultModelRandom.integer ) {
		if ( cg_defaultModel.value )
			customDefaultModel = cg_defaultModel.string;

		if ( ci->gender == GENDER_FEMALE ) {
			fallbackModel = DEFAULT_MODEL_FEMALE;
			if ( cg_defaultFemaleModel.value )
				customDefaultModel = cg_defaultFemaleModel.string;
			else
				customDefaultModel = DEFAULT_MODEL_FEMALE;
		}
	}

	clientNum = ci - cgs.clientinfo;

	if (clientNum < 0 || clientNum >= MAX_CLIENTS)
	{
		clientNum = -1;
	}

	//ci->deferred = qfalse;

	/*
	if (ci->team == TEAM_SPECTATOR)
	{
		// reset any existing players and bodies, because they might be in bad
		// frames for this new model
		clientNum = ci - cgs.clientinfo;
		for ( i = 0 ; i < MAX_GENTITIES ; i++ ) {
			if ( cg_entities[i].currentState.clientNum == clientNum
				&& cg_entities[i].currentState.eType == ET_PLAYER ) {
				CG_ResetPlayerEntity( &cg_entities[i] );
			}
		}

		if (ci->ghoul2Model && trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
		{
			trap->G2API_CleanGhoul2Models(&ci->ghoul2Model);
		}

		return;
	}
	*/

	isDefaultModel = qfalse;
	teamname[0] = 0;
	if( cgs.gametype >= GT_TEAM) {
		if( ci->team == TEAM_BLUE ) {
			Q_strncpyz(teamname, DEFAULT_BLUETEAM_NAME/*cg_blueTeamName.string*/, sizeof(teamname) );
		} else {
			Q_strncpyz(teamname, DEFAULT_REDTEAM_NAME/*cg_redTeamName.string*/, sizeof(teamname) );
		}
	}
	if( teamname[0] ) {
		strcat( teamname, "/" );
	}
	modelloaded = qtrue;
	if (cgs.gametype == GT_SIEGE &&
		(ci->team == TEAM_SPECTATOR || ci->siegeIndex == -1))
	{ //yeah.. kind of a hack I guess. Don't care until they are actually ingame with a valid class.
		if ( !CG_RegisterClientModelname( ci, fallbackModel, "default", teamname, -1 ) )
		{
			trap->Error( ERR_DROP, "DEFAULT_MODEL (%s) failed to register", fallbackModel );
		}
	}
	else
	{
		if ( !CG_RegisterClientModelname( ci, ci->modelName, ci->skinName, teamname, clientNum ) ) {
			//trap->Error( ERR_DROP, "CG_RegisterClientModelname( %s, %s, %s, %s %s ) failed", ci->modelName, ci->skinName, ci->headModelName, ci->headSkinName, teamname );
			//rww - DO NOT error out here! Someone could just type in a nonsense model name and crash everyone's client.
			//Give it a chance to load default model for this client instead.

			isDefaultModel = qtrue;
			if (cg_defaultModelRandom.integer) //random model
			{
				char *newModelName = NULL;
				char *newSkinName = NULL;
				int j, sum = 0;

				for (j = 0; ci->modelName[j] != '\0'; j++) {
					sum += (int)tolower(ci->modelName[j]); //Convert to lowercase
				}
				if (sum < 0) { //sanity...
					sum = 0;
				}

				if (ci->gender == GENDER_FEMALE) {
					newModelName = defaultFemaleModelTable[sum % MAX_DEFAULT_FEMALE_MODELS];
				}
				else { //assume male
					newModelName = defaultModelTable[sum % MAX_DEFAULT_MODELS];
				}

				if (Q_stricmpn(newModelName, "jedi_", 5)) { //normal default skin
					if (!Q_stricmp(ci->skinName, "default") || !Q_stricmp(ci->skinName, "red") || !Q_stricmp(ci->skinName, "blue"))
						newSkinName = ci->skinName; //use the original skin name if they already have a valid one set
					else //randomly pick default/red/blue 
						newSkinName = defaultSkinTable[sum % MAX_DEFAULT_SKINS]; 

					ci->modelIcon = trap->R_RegisterShaderNoMip(va("icon_%s", newSkinName));
				}
				else {//we got a jaden
					char *newHead = "head_a1";
					char *newTorso = "torso_b1";
					char *newLower = "lower_a1";

					if (ci->gender == GENDER_FEMALE) {
						if (!Q_stricmp(newModelName, "jedi_tf")) {
							newHead = jadenFemaleTwilekHeadTable[sum % MAX_JADENTF_HEADS];
						}
						else {
							newHead = jadenFemaleHeadTable[sum % MAX_JADENF_HEADS];
						}

						newTorso = jadenFemaleTorsoTable[sum % MAX_JADENF_TORSOS];
						newLower = jadenFemaleLowerTable[sum % MAX_JADENF_LOWERS];
					}
					else { //male
						if (Q_stricmp(newModelName, "jedi_hm")) {
							newHead = jadenMaleHumanHeadTable[sum % MAX_JADENHM_HEADS];
							newTorso = jadenMaleHumanTorsoTable[sum % MAX_JADENHM_TORSOS];
						}
						else { //heads+torsos are the same for the other species
							newHead = jadenMaleHeadTable[sum % MAX_JADENM_HEADS];
							newTorso = jadenMaleTorsoTable[sum % MAX_JADENM_TORSOS];
						}
						//lowers are the same for every male species
						newLower = jadenMaleLowerTable[sum % MAX_JADENM_LOWERS];
					}

					newSkinName = va("%s|%s|%s", newHead, newTorso, newLower);
					ci->modelIcon = trap->R_RegisterShaderNoMip(va("icon_%s", newHead));
				}

				if (cgs.gametype >= GT_TEAM && cgs.gametype != GT_SIEGE) {//validate team color
					BG_ValidateSkinForTeam(newModelName, ci->skinName, ci->team, ci->colorOverride);
					newSkinName = ci->skinName;
				}

				if (!CG_RegisterClientModelname(ci, newModelName, newSkinName, teamname, clientNum))
					trap->Error(ERR_DROP, "DEFAULT_MODEL / skin (%s/%s) failed to register", newModelName, newSkinName);

				modelloaded = qtrue;
			}
			// fall back to default team name
			else if( cgs.gametype >= GT_TEAM) {
				// keep skin name
				if( ci->team == TEAM_BLUE ) {
					Q_strncpyz(teamname, DEFAULT_BLUETEAM_NAME, sizeof(teamname) );
				} else {
					Q_strncpyz(teamname, DEFAULT_REDTEAM_NAME, sizeof(teamname) );
				}
				if ( !CG_RegisterClientModelname( ci, customDefaultModel, ci->skinName, teamname, -1 ) ) {
					customDefaultModel = fallbackModel;
					if ( !CG_RegisterClientModelname( ci, fallbackModel, ci->skinName, teamname, -1 ) ) {
						trap->Error( ERR_DROP, "DEFAULT_MODEL / skin (%s/%s) failed to register", fallbackModel, ci->skinName );
					}
				}
			} else {
				if ( !CG_RegisterClientModelname( ci, customDefaultModel, "default", teamname, -1 ) ) {
					customDefaultModel = fallbackModel;
					if ( !CG_RegisterClientModelname( ci, fallbackModel, "default", teamname, -1 ) ) {
						trap->Error( ERR_DROP, "DEFAULT_MODEL (%s) failed to register", fallbackModel );
					}
				}
			}
			modelloaded = qfalse;
		}
	}

	if (clientNum != -1)
	{
		trap->G2API_ClearAttachedInstance(clientNum);
	}

	if (clientNum != -1 && ci->ghoul2Model && trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
	{
		if (cg_entities[clientNum].ghoul2 && trap->G2_HaveWeGhoul2Models(cg_entities[clientNum].ghoul2))
		{
			trap->G2API_CleanGhoul2Models(&cg_entities[clientNum].ghoul2);
		}
		trap->G2API_DuplicateGhoul2Instance(ci->ghoul2Model, &cg_entities[clientNum].ghoul2);

		//Attach the instance to this entity num so we can make use of client-server
		//shared operations if possible.
		trap->G2API_AttachInstanceToEntNum(cg_entities[clientNum].ghoul2, clientNum, qfalse);


		if (trap->G2API_AddBolt(cg_entities[clientNum].ghoul2, 0, "face") == -1)
		{ //check now to see if we have this bone for setting anims and such
			cg_entities[clientNum].noFace = qtrue;
		}

		cg_entities[clientNum].localAnimIndex = CG_G2SkelForModel(cg_entities[clientNum].ghoul2);
		cg_entities[clientNum].eventAnimIndex = CG_G2EvIndexForModel(cg_entities[clientNum].ghoul2, cg_entities[clientNum].localAnimIndex);
	}

	ci->newAnims = qfalse;
	if ( ci->torsoModel ) {
		orientation_t tag;
		// if the torso model has the "tag_flag"
		if ( trap->R_LerpTag( &tag, ci->torsoModel, 0, 0, 1, "tag_flag" ) ) {
			ci->newAnims = qtrue;
		}
	}

	// sounds
	if (cgs.gametype == GT_SIEGE &&
		(ci->team == TEAM_SPECTATOR || ci->siegeIndex == -1))
	{ //don't need to load sounds
	}
	else
	{
		CG_LoadCISounds(ci, modelloaded, isDefaultModel);
	}

	ci->deferred = qfalse;

	// reset any existing players and bodies, because they might be in bad
	// frames for this new model
	clientNum = ci - cgs.clientinfo;
	for ( i = 0 ; i < MAX_GENTITIES ; i++ ) {
		if ( cg_entities[i].currentState.clientNum == clientNum
			&& cg_entities[i].currentState.eType == ET_PLAYER ) {
			CG_ResetPlayerEntity( &cg_entities[i] );
		}
	}
}


//Take care of initializing all the ghoul2 saber stuff based on clientinfo data. -rww
static void CG_InitG2SaberData(int saberNum, clientInfo_t *ci)
{
	trap->G2API_InitGhoul2Model(&ci->ghoul2Weapons[saberNum], ci->saber[saberNum].model, 0, ci->saber[saberNum].skin, 0, 0, 0);

	if (ci->ghoul2Weapons[saberNum])
	{
		int k = 0;
		int tagBolt;
		char *tagName;

		if (ci->saber[saberNum].skin)
		{
			trap->G2API_SetSkin(ci->ghoul2Weapons[saberNum], 0, ci->saber[saberNum].skin, ci->saber[saberNum].skin);
		}

		if (ci->saber[saberNum].saberFlags & SFL_BOLT_TO_WRIST)
		{
			trap->G2API_SetBoltInfo(ci->ghoul2Weapons[saberNum], 0, 3+saberNum);
		}
		else
		{
			trap->G2API_SetBoltInfo(ci->ghoul2Weapons[saberNum], 0, saberNum);
		}

		while (k < ci->saber[saberNum].numBlades)
		{
			tagName = va("*blade%i", k+1);
			tagBolt = trap->G2API_AddBolt(ci->ghoul2Weapons[saberNum], 0, tagName);

			if (tagBolt == -1)
			{
				if (k == 0)
				{ //guess this is an 0ldsk3wl saber
					tagBolt = trap->G2API_AddBolt(ci->ghoul2Weapons[saberNum], 0, "*flash");

					if (tagBolt == -1)
					{
						assert(0);
					}
					break;
				}

				if (tagBolt == -1)
				{
					assert(0);
					break;
				}
			}

			k++;
		}
	}
}


/*
======================
CG_CopyClientInfoModel
======================
*/
static void CG_CopyClientInfoModel( clientInfo_t *from, clientInfo_t *to )
{
	VectorCopy( from->headOffset, to->headOffset );
//	to->footsteps = from->footsteps;
	to->gender = from->gender;

	to->legsModel = from->legsModel;
	to->legsSkin = from->legsSkin;
	to->torsoModel = from->torsoModel;
	to->torsoSkin = from->torsoSkin;
	//to->headModel = from->headModel;
	//to->headSkin = from->headSkin;
	to->modelIcon = from->modelIcon;

	to->newAnims = from->newAnims;

	//to->ghoul2Model = from->ghoul2Model;
	//rww - Trying to use the same ghoul2 pointer for two seperate clients == DISASTER
	assert(to->ghoul2Model != from->ghoul2Model);

	if (to->ghoul2Model && trap->G2_HaveWeGhoul2Models(to->ghoul2Model))
	{
		trap->G2API_CleanGhoul2Models(&to->ghoul2Model);
	}
	if (from->ghoul2Model && trap->G2_HaveWeGhoul2Models(from->ghoul2Model))
	{
		trap->G2API_DuplicateGhoul2Instance(from->ghoul2Model, &to->ghoul2Model);
	}

	//Don't do this, I guess. Just leave the saber info in the original, so it will be
	//properly initialized.
	/*
	strcpy(to->saberName, from->saberName);
	strcpy(to->saber2Name, from->saber2Name);

	while (i < MAX_SABERS)
	{
		if (to->ghoul2Weapons[i] && trap->G2_HaveWeGhoul2Models(to->ghoul2Weapons[i]))
		{
			trap->G2API_CleanGhoul2Models(&to->ghoul2Weapons[i]);
		}

		WP_SetSaber(to->saber, 0, to->saberName);
		WP_SetSaber(to->saber, 1, to->saber2Name);

		j = 0;

		while (j < MAX_SABERS)
		{
			if (to->saber[j].model[0])
			{
				CG_InitG2SaberData(j, to);
			}
			j++;
		}
		i++;
	}
	*/

	to->bolt_head = from->bolt_head;
	to->bolt_lhand = from->bolt_lhand;
	to->bolt_rhand = from->bolt_rhand;
	to->bolt_motion = from->bolt_motion;
	to->bolt_llumbar = from->bolt_llumbar;

	to->siegeIndex = from->siegeIndex;

	memcpy( to->sounds, from->sounds, sizeof( to->sounds ) );
	memcpy( to->siegeSounds, from->siegeSounds, sizeof( to->siegeSounds ) );
	memcpy( to->duelSounds, from->duelSounds, sizeof( to->duelSounds ) );
}

/*
======================
CG_ScanForExistingClientInfo
======================
*/
static qboolean CG_ScanForExistingClientInfo( clientInfo_t *ci, int clientNum ) {
	int		i;
	clientInfo_t	*match;

	for ( i = 0 ; i < cgs.maxclients ; i++ ) {
		match = &cgs.clientinfo[ i ];
		if ( !match->infoValid ) {
			continue;
		}
		if ( match->deferred ) {
			continue;
		}
		if ( !Q_stricmp( ci->modelName, match->modelName )
			&& !Q_stricmp( ci->skinName, match->skinName )
			&& !Q_stricmp( ci->saberName, match->saberName)
			&& !Q_stricmp( ci->saber2Name, match->saber2Name)
//			&& !Q_stricmp( ci->headModelName, match->headModelName )
//			&& !Q_stricmp( ci->headSkinName, match->headSkinName )
//			&& !Q_stricmp( ci->blueTeam, match->blueTeam )
//			&& !Q_stricmp( ci->redTeam, match->redTeam )
			&& (cgs.gametype < GT_TEAM || ci->team == match->team)
			&& ci->siegeIndex == match->siegeIndex
			&& match->ghoul2Model
			&& match->bolt_head) //if the bolts haven't been initialized, this "match" is useless to us
		{
			// this clientinfo is identical, so use it's handles

			ci->deferred = qfalse;

			//rww - Filthy hack. If this is actually the info already belonging to us, just reassign the pointer.
			//Switching instances when not necessary produces small animation glitches.
			//Actually, before, were we even freeing the instance attached to the old clientinfo before copying
			//this new clientinfo over it? Could be a nasty leak possibility. (though this should remedy it in theory)
			if (clientNum == i)
			{
				if (match->ghoul2Model && trap->G2_HaveWeGhoul2Models(match->ghoul2Model))
				{ //The match has a valid instance (if it didn't, we'd probably already be fudged (^_^) at this state)
					if (ci->ghoul2Model && trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
					{ //First kill the copy we have if we have one. (but it should be null)
						trap->G2API_CleanGhoul2Models(&ci->ghoul2Model);
					}

					VectorCopy( match->headOffset, ci->headOffset );
//					ci->footsteps = match->footsteps;
					ci->gender = match->gender;

					ci->legsModel = match->legsModel;
					ci->legsSkin = match->legsSkin;
					ci->torsoModel = match->torsoModel;
					ci->torsoSkin = match->torsoSkin;
					ci->modelIcon = match->modelIcon;

					ci->newAnims = match->newAnims;

					ci->bolt_head = match->bolt_head;
					ci->bolt_lhand = match->bolt_lhand;
					ci->bolt_rhand = match->bolt_rhand;
					ci->bolt_motion = match->bolt_motion;
					ci->bolt_llumbar = match->bolt_llumbar;
					ci->siegeIndex = match->siegeIndex;

					memcpy( ci->sounds, match->sounds, sizeof( ci->sounds ) );
					memcpy( ci->siegeSounds, match->siegeSounds, sizeof( ci->siegeSounds ) );
					memcpy( ci->duelSounds, match->duelSounds, sizeof( ci->duelSounds ) );

					//We can share this pointer, because it already belongs to this client.
					//The pointer itself and the ghoul2 instance is never actually changed, just passed between
					//clientinfo structures.
					ci->ghoul2Model = match->ghoul2Model;

					//Don't need to do this I guess, whenever this function is called the saber stuff should
					//already be taken care of in the new info.
					/*
					while (k < MAX_SABERS)
					{
						if (match->ghoul2Weapons[k] && match->ghoul2Weapons[k] != ci->ghoul2Weapons[k])
						{
							if (ci->ghoul2Weapons[k])
							{
								trap->G2API_CleanGhoul2Models(&ci->ghoul2Weapons[k]);
							}
                            ci->ghoul2Weapons[k] = match->ghoul2Weapons[k];
						}
						k++;
					}
					*/
				}
			}
			else
			{
				CG_CopyClientInfoModel( match, ci );
			}

			return qtrue;
		}
	}

	// nothing matches, so defer the load
	return qfalse;
}

/*
======================
CG_SetDeferredClientInfo

We aren't going to load it now, so grab some other
client's info to use until we have some spare time.
======================
*/
static void CG_SetDeferredClientInfo( clientInfo_t *ci ) {
	int		i;
	clientInfo_t	*match;

	// if someone else is already the same models and skins we
	// can just load the client info
	for ( i = 0 ; i < cgs.maxclients ; i++ ) {
		match = &cgs.clientinfo[ i ];
		if ( !match->infoValid || match->deferred ) {
			continue;
		}
		if ( Q_stricmp( ci->skinName, match->skinName ) ||
			 Q_stricmp( ci->modelName, match->modelName ) ||
//			 Q_stricmp( ci->headModelName, match->headModelName ) ||
//			 Q_stricmp( ci->headSkinName, match->headSkinName ) ||
			 (cgs.gametype >= GT_TEAM && ci->team != match->team && ci->team != TEAM_SPECTATOR) ) {
			continue;
		}

		 /*
		if (Q_stricmp(ci->saberName, match->saberName) ||
			Q_stricmp(ci->saber2Name, match->saber2Name))
		{
			continue;
		}
		*/

		// just load the real info cause it uses the same models and skins
		CG_LoadClientInfo( ci );
		return;
	}

	// if we are in teamplay, only grab a model if the skin is correct
	if ( cgs.gametype >= GT_TEAM ) {
		for ( i = 0 ; i < cgs.maxclients ; i++ ) {
			match = &cgs.clientinfo[ i ];
			if ( !match->infoValid || match->deferred ) {
				continue;
			}
			if ( ci->team != TEAM_SPECTATOR &&
				(Q_stricmp( ci->skinName, match->skinName ) ||
				 (cgs.gametype >= GT_TEAM && ci->team != match->team)) ) {
				continue;
			}

			/*
			if (Q_stricmp(ci->saberName, match->saberName) ||
				Q_stricmp(ci->saber2Name, match->saber2Name))
			{
				continue;
			}
			*/

			ci->deferred = qtrue;
			CG_CopyClientInfoModel( match, ci );
			return;
		}
		// load the full model, because we don't ever want to show
		// an improper team skin.  This will cause a hitch for the first
		// player, when the second enters.  Combat shouldn't be going on
		// yet, so it shouldn't matter
		CG_LoadClientInfo( ci );
		return;
	}

	// find the first valid clientinfo and grab its stuff
	for ( i = 0 ; i < cgs.maxclients ; i++ ) {
		match = &cgs.clientinfo[ i ];
		if ( !match->infoValid ) {
			continue;
		}

		/*
		if (Q_stricmp(ci->saberName, match->saberName) ||
			Q_stricmp(ci->saber2Name, match->saber2Name))
		{
			continue;
		}
		*/

		if (match->deferred)
		{ //no deferring off of deferred info. Because I said so.
			continue;
		}

		ci->deferred = qtrue;
		CG_CopyClientInfoModel( match, ci );
		return;
	}

	// we should never get here...
	//trap->Print( "CG_SetDeferredClientInfo: no valid clients!\n" );
	//Actually it is possible now because of the unique sabers.

	CG_LoadClientInfo( ci );
}

void CG_validateCosmetic(const char *cosmeticPath, const char *cosName, cosmeticItem_t **ciCosmetic, cosmeticItem_t *localCosmetics, int totalCosmetics)
{
	fileHandle_t file;
	char path[MAX_QPATH];
	int fileSize;
	int i;
	cosmeticItem_t *item = NULL;

	if (!Q_stricmp(cosName, "none")) //No hat.
	{
		*ciCosmetic = NULL;
		return;
	}

	if (strlen(cosName) > MAX_COSMETIC_LENGTH)
	{
		Com_Printf(S_COLOR_YELLOW"WARNING: illegal cosmetic detected, skipping: [%s].\n", cosName);
		*ciCosmetic = NULL;
		return;
	}

	for (i = 0; i < totalCosmetics; i++)
	{
		if (!Q_stricmp(cosName, localCosmetics[i].name))
		{
			item = &localCosmetics[i];
			break;
		}
	}

	if (!item) //Cosmetic is not found.
	{
		item = NULL;
		return;
	}

	//this should always be true, but check again just to be safe.
	Com_sprintf(path, sizeof(path), "%s%s.md3", cosmeticPath, item->name);
	fileSize = trap->FS_Open(path, &file, FS_READ);

	if (fileSize <= 0) // File Doesnt exist.
	{
		*ciCosmetic = NULL;
	}
	else
	{
		*ciCosmetic = item;
	}

	trap->FS_Close(file);
}
#define VALID_COSMETIC_OFFSETS(x, y, z) (cJSON_IsNumber(x) && cJSON_IsNumber(y) && cJSON_IsNumber(z))
static void CG_LoadCustomCosmeticOffsets(const char *settingsPath, int pathLen, cosmeticItem_t **cosmetic, const char *model, const char *skin)
{
	char fullPath[MAX_QPATH];
	char *cosmeticName;
	fileHandle_t file;
	int fileSize, i;
	qboolean modelFallback = qfalse; //Let's set the default value to false.

	if (*cosmetic == NULL) return;

	cosmeticName = (*cosmetic)->name;

	if (pathLen + strlen(cosmeticName) + strlen("cosmetic") + 1 >= MAX_QPATH)
	{
		Com_Printf(S_COLOR_YELLOW"WARNING: Skipping custom offsets for cosmetic (%s), path too long.\n", cosmeticName);
		return;
	}

	Com_sprintf(fullPath, sizeof(fullPath),"%s%s.cosmetic", settingsPath, cosmeticName);
	fileSize = trap->FS_Open(fullPath, &file, FS_READ);

	if (fileSize <= 0) //File doesn't exist.
	{
		(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
		trap->FS_Close(file);
	}
	else
	{
		char *buff = malloc((fileSize + 1) * sizeof(char));
		cJSON *json;
		cJSON *jsonModel;
		cJSON *jsonSkin;
		cJSON *jsonModelFallback;
		cJSON *xOffset, *yOffset, *zOffset;

		if (!buff)
		{
			trap->FS_Close(file);
			trap->Error(ERR_DROP,S_COLOR_RED"ERROR: Failed to allocate memory of cosmetic offsets.\n");
		}

		trap->FS_Read(buff, fileSize, file);
		buff[fileSize] = '\0';
		trap->FS_Close(file);

		json = cJSON_Parse(buff);

		if (!json)
		{
			Com_Printf(S_COLOR_YELLOW"WARNING: Skipping custom offsets for cosmetic (%s), failed to parse JSON.\n", cosmeticName);
			(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
			free(buff);
			return;
		}

		jsonModel = cJSON_GetObjectItemCaseSensitive(json, va("%s",model));

		if (!jsonModel) // No custom offsets for the exact model have been been found, lets look for wildcard names.
		{
			char* ptr;
			int longestLen = 0;
			int skinLen = strlen(model);
			int len;
			int index = -1;

			for (i = 0; i < cJSON_GetArraySize(json); i++)
			{
				cJSON* temp = cJSON_GetArrayItem(json, i);

				if (!cJSON_IsObject(temp)) continue;
				ptr = strchr(temp->string, '*');
				if (!ptr) continue;
				len = ptr - temp->string;

				if (len <= skinLen && !strncmp(temp->string, model, len))
				{
					if (len > longestLen)
					{
						longestLen = len;
						index = i;
					}
				}
			}

			if (index > -1) //We found a wildcard model.
			{
				jsonModel = cJSON_GetArrayItem(json, index);
				goto foundValidModel;
			}
			else
			{
				(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
				cJSON_Delete(json);
				free(buff);
				return;
			}
		}
		else
		{
			foundValidModel:
			jsonModelFallback = cJSON_GetObjectItem(jsonModel, "modelFallback");
			if (cJSON_IsBool(jsonModelFallback))
			{
				if (cJSON_IsTrue(jsonModelFallback)) {
					modelFallback = qtrue;
				}
				else
				{
					modelFallback = qfalse;
				}
			}

			jsonSkin = cJSON_GetObjectItemCaseSensitive(jsonModel, va("%s", skin));

			if (!jsonSkin) // No custom offsets for the exact skin have been been found, lets look for wildcard names.
			{	
				char *ptr;
				int longestLen = 0;
				int skinLen = strlen(skin);
				int len;
				int index = -1;

				for (i = 0; i < cJSON_GetArraySize(jsonModel); i++)
				{
					cJSON *temp = cJSON_GetArrayItem(jsonModel, i);

					if (!cJSON_IsObject(temp)) continue;
					ptr = strchr(temp->string, '*');
					if (!ptr) continue;
					len = ptr - temp->string;

					if (len <= skinLen && !strncmp(temp->string, skin, len))
					{
						if (len > longestLen)
						{
							longestLen = len;
							index = i;
						}
					}
				}

				if (index > -1) //We found a wildcard skin.
				{
					jsonSkin = cJSON_GetArrayItem(jsonModel, index);

					xOffset = cJSON_GetObjectItemCaseSensitive(jsonSkin, "xOffset");
					yOffset = cJSON_GetObjectItemCaseSensitive(jsonSkin, "yOffset");
					zOffset = cJSON_GetObjectItemCaseSensitive(jsonSkin, "zOffset");

					if (VALID_COSMETIC_OFFSETS(xOffset, yOffset, zOffset)) {
						(*cosmetic)->xOffset = xOffset->valueint;
						(*cosmetic)->yOffset = yOffset->valueint;
						(*cosmetic)->zOffset = zOffset->valueint;
					}
					else
					{
						Com_Printf(S_COLOR_YELLOW"WARNING: Skipping custom offsets for cosmetic (%s), the skin (%s) JSON object does not contain valid offset values.\n", cosmeticName, jsonSkin->string);
						(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
					}
				}
				else //No wildcard found, check if we should fallback to the model's offsets or not.
				{
					if (modelFallback)
					{
						xOffset = cJSON_GetObjectItemCaseSensitive(jsonModel, "xOffset");
						yOffset = cJSON_GetObjectItemCaseSensitive(jsonModel, "yOffset");
						zOffset = cJSON_GetObjectItemCaseSensitive(jsonModel, "zOffset");

						if (VALID_COSMETIC_OFFSETS(xOffset, yOffset, zOffset)) {
							(*cosmetic)->xOffset = xOffset->valueint;
							(*cosmetic)->yOffset = yOffset->valueint;
							(*cosmetic)->zOffset = zOffset->valueint;
						}
						else
						{
							Com_Printf(S_COLOR_YELLOW"WARNING: Skipping custom offsets for cosmetic (%s), the model (%s) JSON object does not contain valid offset values.\n", cosmeticName, jsonModel->string);
							(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
						}
					}
					else
					{
						(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
					}
				}
			}
			else
			{
				xOffset = cJSON_GetObjectItemCaseSensitive(jsonSkin, "xOffset");
				yOffset = cJSON_GetObjectItemCaseSensitive(jsonSkin, "yOffset");
				zOffset = cJSON_GetObjectItemCaseSensitive(jsonSkin, "zOffset");

				if (VALID_COSMETIC_OFFSETS(xOffset, yOffset, zOffset)) {
					(*cosmetic)->xOffset = xOffset->valueint;
					(*cosmetic)->yOffset = yOffset->valueint;
					(*cosmetic)->zOffset = zOffset->valueint;
				}
				else
				{
					Com_Printf(S_COLOR_YELLOW"WARNING: Skipping custom offsets for cosmetic (%s),the skin (%s) JSON object does not contain valid offset values.\n", cosmeticName, jsonSkin->string);
					(*cosmetic)->xOffset = (*cosmetic)->yOffset = (*cosmetic)->zOffset = 0;
				}
			}
		}
		cJSON_Delete(json);
		free(buff);
	}
}


/*
======================
CG_NewClientInfo
======================
*/
void WP_SetSaber( int entNum, saberInfo_t *sabers, int saberNum, const char *saberName );
void WP_ScaleSaber( int entNum, saberInfo_t *sabers, int saberNum, const char *saberName, float scale, qboolean speedScale );
static QINLINE void ParseRGBSaber(char *str, vec3_t c);//rgb

void CG_NewClientInfo( int clientNum, qboolean entitiesInitialized ) {
	clientInfo_t *ci;
	clientInfo_t newInfo;
	const char	*configstring;
	const char	*v;
	const char	*yo;//rgb
	char cosmeticStr[MAX_COSMETIC_LENGTH];
	char		*slash = NULL;
	char		saber1[MAX_QPATH] = {0}, saber2[MAX_QPATH] = {0};
	int			parsed = 0;
	void *oldGhoul2;
	void *oldG2Weapons[MAX_SABERS];
	int i = 0;
	int k = 0;
	int r, g, b, full;//rgb
	qboolean saberUpdate[MAX_SABERS];

	ci = &cgs.clientinfo[clientNum];

	oldGhoul2 = ci->ghoul2Model;

	while (k < MAX_SABERS)
	{
		oldG2Weapons[k] = ci->ghoul2Weapons[k];
		k++;
	}

	configstring = CG_ConfigString( clientNum + CS_PLAYERS );
	if ( !configstring[0] ) {
		if (ci->ghoul2Model && trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
		{ //clean this stuff up first
			trap->G2API_CleanGhoul2Models(&ci->ghoul2Model);
		}
		k = 0;
		while (k < MAX_SABERS)
		{
			if (ci->ghoul2Weapons[k] && trap->G2_HaveWeGhoul2Models(ci->ghoul2Weapons[k]))
			{
				trap->G2API_CleanGhoul2Models(&ci->ghoul2Weapons[k]);
			}
			k++;
		}

		memset( ci, 0, sizeof( *ci ) );
		return;		// player just left
	}

	// build into a temp buffer so the defer checks can use
	// the old value
	memset( &newInfo, 0, sizeof( newInfo ) );
	newInfo.jpSaberScale = -1; //rescale for a JA+ modelscale once we see the entity

	// isolate the player's name
	v = Info_ValueForKey(configstring, "n");
	Q_strncpyz( newInfo.name, v, sizeof( newInfo.name ) );
	Q_strncpyz( newInfo.cleanname, v, sizeof( newInfo.cleanname ) );
	Q_StripColor( newInfo.cleanname );

	// colors
	v = Info_ValueForKey( configstring, "c1" );
	CG_ColorFromString( v, newInfo.color1 );

	newInfo.icolor1 = atoi(v);

	//hats
	Q_StripDigits(v, cosmeticStr, sizeof(cosmeticStr), REMOVE_DIGITS_INITIAL);
	if (*cosmeticStr)
	{
		if (ci->hat)
		{
			if (Q_stricmp(ci->hat->name, cosmeticStr))
			{
				CG_validateCosmetic(COSMETIC_HATS_PATH, cosmeticStr, &newInfo.hat, localCosmetics.hats, localCosmetics.totalHats);
			}
			else
			{
				newInfo.hat = ci->hat;
			}
		}
		else
		{
			CG_validateCosmetic(COSMETIC_HATS_PATH, cosmeticStr, &newInfo.hat, localCosmetics.hats, localCosmetics.totalHats);
		}
	}
	else
	{
		newInfo.hat = NULL;
	}

	v = Info_ValueForKey( configstring, "c2" );
	CG_ColorFromString( v, newInfo.color2 );

	newInfo.icolor2 = atoi(v);

	//capes
	Q_StripDigits(v, cosmeticStr, sizeof(cosmeticStr), REMOVE_DIGITS_INITIAL);
	if (*cosmeticStr)
	{
		if (ci->cape)
		{
			if (Q_stricmp(ci->cape->name, cosmeticStr))
			{
				CG_validateCosmetic(COSMETIC_CAPES_PATH, cosmeticStr, &newInfo.cape, localCosmetics.capes, localCosmetics.totalCapes);
			}
			else
			{
				newInfo.cape = ci->cape;
			}
		}
		else
		{
			CG_validateCosmetic(COSMETIC_CAPES_PATH, cosmeticStr, &newInfo.cape, localCosmetics.capes, localCosmetics.totalCapes);
		}
	}
	else
	{
		newInfo.cape = NULL;
	}

	// bot skill
	v = Info_ValueForKey( configstring, "skill" );
	// players have -1 skill so you can determine the bots from the scoreboard code
	if ( v && v[0] )
		newInfo.botSkill = atoi( v );
	else
		newInfo.botSkill = -1;

	// handicap
	v = Info_ValueForKey( configstring, "hc" );
	newInfo.handicap = atoi( v );

	// wins
	v = Info_ValueForKey( configstring, "w" );
	newInfo.wins = atoi( v );

	// losses
	v = Info_ValueForKey( configstring, "l" );
	newInfo.losses = atoi( v );

	// team
	v = Info_ValueForKey( configstring, "t" );
	newInfo.team = atoi( v );

	newInfo.deaths = 0;
	if (ci) {
		if (newInfo.team != ci->team)
			newInfo.deaths = 0; //reset their death count if they switched teams
		else
			newInfo.deaths = ci->deaths;
	}

	// copy team info out to menu
	if ( clientNum == cg.clientNum )	//this is me
	{
		trap->Cvar_Set("ui_team", v);
		trap->Cvar_Set("ui_myteam", v);
		trap->Cvar_Update(&ui_myteam);
	}

	// rgb
	yo = Info_ValueForKey( configstring, "c3" );
	full = atoi( yo );
	if (!full)
		full = 255;
	r = full & 255;
	g = (full >> 8) & 255;
	b = full >> 16;
	if ( cg.clientNum == clientNum && newInfo.icolor1 == SABER_RGB ) {
		if (newInfo.hat)
		{
			trap->Cvar_Set("color1", va("%i%s", SABER_RGB, newInfo.hat->name));
		}
		else
		{
			trap->Cvar_Set( "color1", va( "%i", SABER_RGB ) );
		}

		trap->Cvar_Set( "cp_sbRGB1", yo );
	}

	ParseRGBSaber( va( "%i,%i,%i", r, g, b ), newInfo.rgb1 );

	yo = Info_ValueForKey( configstring, "c4" );
	full = atoi( yo );
	if (!full)
		full = 255;
	r = full & 255;
	g = (full >> 8) & 255;
	b = full >> 16;
	if ( cg.clientNum == clientNum && newInfo.icolor2 == SABER_RGB ) {
		if (newInfo.cape)
		{
			trap->Cvar_Set("color2", va("%i%s", SABER_RGB, newInfo.cape->name));
		}
		else
		{
			trap->Cvar_Set("color2", va("%i", SABER_RGB));
		}

		trap->Cvar_Set( "cp_sbRGB2", yo );
	}

	ParseRGBSaber( va( "%i,%i,%i", r, g, b ), newInfo.rgb2 );
	// rgb end

	// seasonal cosmetics
	yo = Info_ValueForKey(configstring, "c5");
	newInfo.cosmetics = atoi(yo);
	newInfo.rootMotion = atoi( Info_ValueForKey( configstring, "rm" ) );

	// Gender hints
	newInfo.gender = GENDER_MALE; //reset this so default/missing models don't inherit it from deferred userinfo
	v = Info_ValueForKey(configstring, "ds");
	if ( v )
	{
		if ( *v == 'f' )
			newInfo.gender = GENDER_FEMALE;
		else
			newInfo.gender = GENDER_MALE;
	}

	// team task
	v = Info_ValueForKey( configstring, "tt" );
	newInfo.teamTask = atoi(v);

	// team leader
	v = Info_ValueForKey( configstring, "tl" );
	newInfo.teamLeader = atoi(v);

//	v = Info_ValueForKey( configstring, "g_redteam" );
//	Q_strncpyz(newInfo.redTeam, v, MAX_TEAMNAME);

//	v = Info_ValueForKey( configstring, "g_blueteam" );
//	Q_strncpyz(newInfo.blueTeam, v, MAX_TEAMNAME);

	// model
	v = Info_ValueForKey( configstring, "model" );
	Q_strncpyz( newInfo.rotsModel, v, sizeof( newInfo.rotsModel ) ); // NicJK
	if ( cg_forceModel.integer ) {
		// forcemodel makes everyone use a single model
		// to prevent load hitches
		char modelStr[MAX_QPATH];
		char *skin;

		trap->Cvar_VariableStringBuffer( "model", modelStr, sizeof( modelStr ) );
		if ( ( skin = strchr( modelStr, '/' ) ) == NULL) {
			skin = "default";
		} else {
			*skin++ = 0;
		}
		Q_strncpyz( newInfo.skinName, skin, sizeof( newInfo.skinName ) );
		Q_strncpyz( newInfo.modelName, modelStr, sizeof( newInfo.modelName ) );

		if ( cgs.gametype >= GT_TEAM ) {
			// keep skin name
			slash = strchr( v, '/' );
			if ( slash ) {
				Q_strncpyz( newInfo.skinName, slash + 1, sizeof( newInfo.skinName ) );
			}
		}
	//}
	//loda	

		if ((newInfo.team != cg.predictedPlayerState.persistant[PERS_TEAM] || cg.predictedPlayerState.persistant[PERS_TEAM] == TEAM_FREE) && strlen(cg_forceEnemyModel.string) && Q_stricmp(cg_forceEnemyModel.string, "0") && Q_stricmp(cg_forceEnemyModel.string, "none"))
		{
			if (clientNum != cg.clientNum)	//this is me
				Q_strncpyz( newInfo.modelName, cg_forceEnemyModel.string, sizeof(newInfo.modelName));
		}
		else if (newInfo.team == cg.predictedPlayerState.persistant[PERS_TEAM] && cg.predictedPlayerState.persistant[PERS_TEAM] != TEAM_FREE && strlen(cg_forceAllyModel.string) && Q_stricmp(cg_forceAllyModel.string, "0") && Q_stricmp(cg_forceAllyModel.string, "none"))
		{
			if (clientNum != cg.clientNum)	//this is me
				Q_strncpyz( newInfo.modelName, cg_forceAllyModel.string, sizeof(newInfo.modelName));
		}
	}
	//loda
	else {
		Q_strncpyz( newInfo.modelName, v, sizeof( newInfo.modelName ) );

		slash = strchr( newInfo.modelName, '/' );
		if ( !slash ) {
			// modelName didn not include a skin name
			Q_strncpyz( newInfo.skinName, "default", sizeof( newInfo.skinName ) );
		} else {
			Q_strncpyz( newInfo.skinName, slash + 1, sizeof( newInfo.skinName ) );
			// truncate modelName
			*slash = 0;

			//check skin name for a trailing slash or something
			slash = strrchr(newInfo.skinName, '/');
			if (slash) {
				*slash = 0;	
			}
		}
	}

	//Now that the model and skin are validated, we can load custom offsets for cosmetics if needed.
	if ((newInfo.hat && newInfo.hat != ci->hat) || (Q_stricmp(newInfo.modelName, ci->modelName) && newInfo.hat) || (Q_stricmp(newInfo.skinName, ci->skinName) && newInfo.hat))
	CG_LoadCustomCosmeticOffsets(COSMETIC_HATS_SETTINGS_PATH, COSMETIC_HATS_SETTINGS_PATH_LENGTH,&newInfo.hat, newInfo.modelName, newInfo.skinName);

	if ((newInfo.cape && newInfo.cape != ci->cape) || (Q_stricmp(newInfo.modelName, ci->modelName) && newInfo.cape) || (Q_stricmp(newInfo.skinName, ci->skinName) && newInfo.cape))
	CG_LoadCustomCosmeticOffsets(COSMETIC_CAPES_SETTINGS_PATH, COSMETIC_CAPES_SETTINGS_PATH_LENGTH, &newInfo.cape, newInfo.modelName, newInfo.skinName);

	if (cgs.gametype == GT_SIEGE)
	{ //entries only sent in siege mode
		//siege desired team
		v = Info_ValueForKey( configstring, "sdt" );
		if (v && v[0])
		{
            newInfo.siegeDesiredTeam = atoi(v);
		}
		else
		{
			newInfo.siegeDesiredTeam = 0;
		}

		//siege classname
		v = Info_ValueForKey( configstring, "siegeclass" );
		newInfo.siegeIndex = -1;

		if (v)
		{
			siegeClass_t *siegeClass = BG_SiegeFindClassByName(v);

			if (siegeClass)
			{ //See if this class forces a model, if so, then use it. Same for skin.
				newInfo.siegeIndex = BG_SiegeFindClassIndexByName(v);

				if (siegeClass->forcedModel[0])
				{
					Q_strncpyz( newInfo.modelName, siegeClass->forcedModel, sizeof( newInfo.modelName ) );
				}

				if (siegeClass->forcedSkin[0])
				{
					Q_strncpyz( newInfo.skinName, siegeClass->forcedSkin, sizeof( newInfo.skinName ) );
				}

				if (siegeClass->hasForcedSaberColor)
				{
					newInfo.icolor1 = siegeClass->forcedSaberColor;

					CG_ColorFromInt( newInfo.icolor1, newInfo.color1 );
				}
				if (siegeClass->hasForcedSaber2Color)
				{
					newInfo.icolor2 = siegeClass->forcedSaber2Color;

					CG_ColorFromInt( newInfo.icolor2, newInfo.color2 );
				}
			}
		}
	}

	saberUpdate[0] = qfalse;
	saberUpdate[1] = qfalse;

	//saber being used
	v = Info_ValueForKey( configstring, "st" );

	if (clientNum == cg.clientNum && strlen(cg_forceOwnSaber.string) && Q_stricmp(cg_forceOwnSaber.string, "none"))
	{
		parsed = sscanf(cg_forceOwnSaber.string, "%s %s", saber1, saber2);
		if (parsed > 0 && saber1[0] && Q_stricmp(saber1, "none"))
			v = saber1;
	}

	if (v && Q_stricmp(v, ci->saberName))
	{
		Q_strncpyz( newInfo.saberName, v, 64 );
		WP_SetSaber(clientNum, newInfo.saber, 0, newInfo.saberName);
		saberUpdate[0] = qtrue;
	}
	else
	{
		Q_strncpyz( newInfo.saberName, ci->saberName, 64 );
		memcpy(&newInfo.saber[0], &ci->saber[0], sizeof(newInfo.saber[0]));
		newInfo.ghoul2Weapons[0] = ci->ghoul2Weapons[0];
	}

	if (newInfo.saber[0].soundLoop == trap->S_RegisterSound("sound/weapons/saber/saberhum4.wav")) {//probably a base hilt
		newInfo.saber[0].soundLoop = cgs.media.saberHumSounds[clientNum % 5]; //JAPRO - Clientside - Use all saber hum sounds found in base assets
	}

	v = Info_ValueForKey( configstring, "st2" );

	if (clientNum == cg.clientNum && parsed == 2)
	{
		if (saber2[0] && Q_stricmp(saber2, "none"))
			v = saber2;
	}

	if (v && Q_stricmp(v, ci->saber2Name))
	{
		Q_strncpyz( newInfo.saber2Name, v, 64 );
		WP_SetSaber(clientNum, newInfo.saber, 1, newInfo.saber2Name);
		saberUpdate[1] = qtrue;
	}
	else
	{
		Q_strncpyz( newInfo.saber2Name, ci->saber2Name, 64 );
		memcpy(&newInfo.saber[1], &ci->saber[1], sizeof(newInfo.saber[1]));
		newInfo.ghoul2Weapons[1] = ci->ghoul2Weapons[1];
	}

	if (newInfo.saber[0].soundLoop == trap->S_RegisterSound("sound/weapons/saber/saberhum4.wav")) {//probably a base hilt
		newInfo.saber[0].soundLoop = cgs.media.saberHumSounds[clientNum % 5]; //JAPRO - Clientside - Use all saber hum sounds found in base assets
	}

	if (saberUpdate[0] || saberUpdate[1])
	{
		int j = 0;

		while (j < MAX_SABERS)
		{
			if (saberUpdate[j])
			{
				if (newInfo.saber[j].model[0])
				{
					if (oldG2Weapons[j])
					{ //free the old instance(s)
						trap->G2API_CleanGhoul2Models(&oldG2Weapons[j]);
						oldG2Weapons[j] = 0;
					}

					CG_InitG2SaberData(j, &newInfo);
				}
				else
				{
					if (oldG2Weapons[j])
					{ //free the old instance(s)
						trap->G2API_CleanGhoul2Models(&oldG2Weapons[j]);
						oldG2Weapons[j] = 0;
					}
				}

				cg_entities[clientNum].weapon = 0;
				cg_entities[clientNum].ghoul2weapon = NULL; //force a refresh
			}
			j++;
		}
	}

	//Check for any sabers that didn't get set again, if they didn't, then reassign the pointers for the new ci
	k = 0;
	while (k < MAX_SABERS)
	{
		if (oldG2Weapons[k])
		{
			newInfo.ghoul2Weapons[k] = oldG2Weapons[k];
		}
		k++;
	}

	//duel team
	v = Info_ValueForKey( configstring, "dt" );

	if (v)
	{
		newInfo.duelTeam = atoi(v);
	}
	else
	{
		newInfo.duelTeam = 0;
	}

	// force powers
	v = Info_ValueForKey( configstring, "forcepowers" );
	Q_strncpyz( newInfo.forcePowers, v, sizeof( newInfo.forcePowers ) );

	if (cgs.gametype >= GT_TEAM	&& !cgs.jediVmerc && cgs.gametype != GT_SIEGE )
	{ //We won't force colors for siege.
		BG_ValidateSkinForTeam( newInfo.modelName, newInfo.skinName, newInfo.team, newInfo.colorOverride );
	}
	else
	{
		newInfo.colorOverride[0] = newInfo.colorOverride[1] = newInfo.colorOverride[2] = 0.0f;
	}

	// scan for an existing clientinfo that matches this modelname
	// so we can avoid loading checks if possible
	if ( !CG_ScanForExistingClientInfo( &newInfo, clientNum ) ) {
		// if we are defering loads, just have it pick the first valid
		if (cg.snap && cg.snap->ps.clientNum == clientNum)
		{ //rww - don't defer your own client info ever
			CG_LoadClientInfo( &newInfo );
		}
		else if (  cg_deferPlayers.integer && cgs.gametype != GT_SIEGE && !com_buildScript.integer && !cg.loading ) {
			// keep whatever they had if it won't violate team skins
			CG_SetDeferredClientInfo( &newInfo );
		} else {
			CG_LoadClientInfo( &newInfo );
		}
	}

	// replace whatever was there with the new one
	newInfo.infoValid = qtrue;
	if (ci->ghoul2Model &&
		ci->ghoul2Model != newInfo.ghoul2Model &&
		trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
	{ //We must kill this instance before we remove our only pointer to it from the cgame.
	  //Otherwise we will end up with extra instances all over the place, I think.
		trap->G2API_CleanGhoul2Models(&ci->ghoul2Model);
	}
	*ci = newInfo;

	//force a weapon change anyway, for all clients being rendered to the current client
	while (i < MAX_CLIENTS)
	{
		cg_entities[i].ghoul2weapon = NULL;
		i++;
	}

	if (clientNum != -1)
	{ //don't want it using an invalid pointer to share
		trap->G2API_ClearAttachedInstance(clientNum);
	}

	// Check if the ghoul2 model changed in any way.  This is safer than assuming we have a legal cent shile loading info.
	if (entitiesInitialized && ci->ghoul2Model && (oldGhoul2 != ci->ghoul2Model))
	{	// Copy the new ghoul2 model to the centity.
		animation_t *anim;
		centity_t *cent = &cg_entities[clientNum];
		// NicJK: a model on its own skeleton - the game's frame numbers mean other animations in its GLA (and it has no
		// lower_lumbar): it took a stray pose until it moved. Its own are set below, from its own set
		qboolean ownSkel = (qboolean)( CG_G2SkelForModel( ci->ghoul2Model ) > 1 );

		anim = &bgHumanoidAnimations[ (cg_entities[clientNum].currentState.legsAnim) ];

		if (anim && !ownSkel)
		{
			int flags = BONE_ANIM_OVERRIDE_FREEZE;
			int firstFrame = anim->firstFrame;
			int setFrame = -1;
			float animSpeed = 50.0f / anim->frameLerp;

			if (anim->loopFrames != -1)
			{
				flags = BONE_ANIM_OVERRIDE_LOOP;
			}

			if (cent->pe.legs.frame >= anim->firstFrame && cent->pe.legs.frame <= (anim->firstFrame + anim->numFrames))
			{
				setFrame = cent->pe.legs.frame;
			}

			//rww - Set the animation again because it just got reset due to the model change
			trap->G2API_SetBoneAnim(ci->ghoul2Model, 0, "model_root", firstFrame, anim->firstFrame + anim->numFrames, flags, animSpeed, cg.time, setFrame, 150);

			cg_entities[clientNum].currentState.legsAnim = 0;
		}

		anim = &bgHumanoidAnimations[ (cg_entities[clientNum].currentState.torsoAnim) ];

		if (anim && !ownSkel)
		{
			int flags = BONE_ANIM_OVERRIDE_FREEZE;
			int firstFrame = anim->firstFrame;
			int setFrame = -1;
			float animSpeed = 50.0f / anim->frameLerp;

			if (anim->loopFrames != -1)
			{
				flags = BONE_ANIM_OVERRIDE_LOOP;
			}

			if (cent->pe.torso.frame >= anim->firstFrame && cent->pe.torso.frame <= (anim->firstFrame + anim->numFrames))
			{
				setFrame = cent->pe.torso.frame;
			}

			//rww - Set the animation again because it just got reset due to the model change
			trap->G2API_SetBoneAnim(ci->ghoul2Model, 0, "lower_lumbar", firstFrame, anim->firstFrame + anim->numFrames, flags, animSpeed, cg.time, setFrame, 150);

			cg_entities[clientNum].currentState.torsoAnim = 0;
		}

		if (cg_entities[clientNum].ghoul2 && trap->G2_HaveWeGhoul2Models(cg_entities[clientNum].ghoul2))
		{
			trap->G2API_CleanGhoul2Models(&cg_entities[clientNum].ghoul2);
		}
		trap->G2API_DuplicateGhoul2Instance(ci->ghoul2Model, &cg_entities[clientNum].ghoul2);

		if (clientNum != -1)
		{
			//Attach the instance to this entity num so we can make use of client-server
			//shared operations if possible.
			trap->G2API_AttachInstanceToEntNum(cg_entities[clientNum].ghoul2, clientNum, qfalse);
		}

		if (trap->G2API_AddBolt(cg_entities[clientNum].ghoul2, 0, "face") == -1)
		{ //check now to see if we have this bone for setting anims and such
			cg_entities[clientNum].noFace = qtrue;
		}

		cg_entities[clientNum].localAnimIndex = CG_G2SkelForModel(cg_entities[clientNum].ghoul2);
		cg_entities[clientNum].eventAnimIndex = CG_G2EvIndexForModel(cg_entities[clientNum].ghoul2, cg_entities[clientNum].localAnimIndex);
		// NicJK: what it is doing now set again on the new model this frame, from its own animation set - it takes
		// that pose at once (idle, walking, running ...), its own variant of it
		cent->pe.legs.animationNumber = cent->pe.torso.animationNumber = -1;

		if (cg_entities[clientNum].currentState.number != cg.predictedPlayerState.clientNum &&
			cg_entities[clientNum].currentState.weapon == WP_SABER)
		{
			cg_entities[clientNum].weapon = cg_entities[clientNum].currentState.weapon;
			if (cg_entities[clientNum].ghoul2 && ci->ghoul2Model)
			{
				CG_CopyG2WeaponInstance(&cg_entities[clientNum], cg_entities[clientNum].currentState.weapon, cg_entities[clientNum].ghoul2);
				cg_entities[clientNum].ghoul2weapon = CG_G2WeaponInstance(&cg_entities[clientNum], cg_entities[clientNum].currentState.weapon);
			}
			if (!cg_entities[clientNum].currentState.saberHolstered)
			{ //if not holstered set length and desired length for both blades to full right now.
				int j;
				BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
				BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

				i = 0;
				while (i < MAX_SABERS)
				{
					j = 0;
					while (j < ci->saber[i].numBlades)
					{
						ci->saber[i].blade[j].length = ci->saber[i].blade[j].lengthMax;
						j++;
					}
					i++;
				}
			}
		}
	}
}


qboolean cgQueueLoad = qfalse;
/*
======================
CG_ActualLoadDeferredPlayers

Called at the beginning of CG_Player if cgQueueLoad is set.
======================
*/
void CG_ActualLoadDeferredPlayers( void )
{
	int		i;
	clientInfo_t	*ci;

	// scan for a deferred player to load
	for ( i = 0, ci = cgs.clientinfo ; i < cgs.maxclients ; i++, ci++ ) {
		if ( ci->infoValid && ci->deferred ) {
			CG_LoadClientInfo( ci );
//			break;
		}
	}
}

/*
======================
CG_LoadDeferredPlayers

Called each frame when a player is dead
and the scoreboard is up
so deferred players can be loaded
======================
*/
void CG_LoadDeferredPlayers( void ) {
	cgQueueLoad = qtrue;
}

/*
=============================================================================

PLAYER ANIMATION

=============================================================================
*/

#define	FOOTSTEP_DISTANCE	32
static void _PlayerFootStep( const vec3_t origin,
								const float orientation,
								const float radius,
								centity_t *const cent, footstepType_t footStepType )
{
	vec3_t		end, mins = {-7, -7, 0}, maxs = {7, 7, 2};
	trace_t		trace;
	footstep_t	soundType = FOOTSTEP_TOTAL;
	qboolean	bMark = qfalse;
	qhandle_t footMarkShader;
	int			effectID = -1;
	//float		alpha;

	// send a trace down from the player to the ground
	VectorCopy( origin, end );
	end[2] -= FOOTSTEP_DISTANCE;

	trap->CM_Trace(&trace, origin, end, mins, maxs, 0, MASK_WATER, 0); //check if we're standing in water first
	if (trace.fraction < 1.0f)
		return;

	CG_Trace( &trace, origin, mins, maxs, end, cent->currentState.number, MASK_PLAYERSOLID );

	// no shadow if too high
	if ( trace.fraction >= 1.0f )
	{
		return;
	}

	//check for foot-steppable surface flag
	switch( trace.surfaceFlags & MATERIAL_MASK )
	{
		case MATERIAL_MUD:
			bMark = qtrue;
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_MUDRUN;
			} else {
				soundType = FOOTSTEP_MUDWALK;
			}
			effectID = cgs.effects.footstepMud;
			break;
		case MATERIAL_DIRT:
			bMark = qtrue;
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_DIRTRUN;
			} else {
				soundType = FOOTSTEP_DIRTWALK;
			}
			effectID = cgs.effects.footstepSand;
			break;
		case MATERIAL_SAND:
			bMark = qtrue;
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_SANDRUN;
			} else {
				soundType = FOOTSTEP_SANDWALK;
			}
			effectID = cgs.effects.footstepSand;
			break;
		case MATERIAL_SNOW:
			bMark = qtrue;
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_SNOWRUN;
			} else {
				soundType = FOOTSTEP_SNOWWALK;
			}
			effectID = cgs.effects.footstepSnow;
			break;
		case MATERIAL_SHORTGRASS:
		case MATERIAL_LONGGRASS:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_GRASSRUN;
			} else {
				soundType = FOOTSTEP_GRASSWALK;
			}
			break;
		case MATERIAL_SOLIDMETAL:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_METALRUN;
			} else {
				soundType = FOOTSTEP_METALWALK;
			}
			break;
		case MATERIAL_HOLLOWMETAL:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_PIPERUN;
			} else {
				soundType = FOOTSTEP_PIPEWALK;
			}
			break;
		case MATERIAL_GRAVEL:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_GRAVELRUN;
			} else {
				soundType = FOOTSTEP_GRAVELWALK;
			}
			effectID = cgs.effects.footstepGravel;
			break;
		case MATERIAL_CARPET:
		case MATERIAL_FABRIC:
		case MATERIAL_CANVAS:
		case MATERIAL_RUBBER:
		case MATERIAL_PLASTIC:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_RUGRUN;
			} else {
				soundType = FOOTSTEP_RUGWALK;
			}
			break;
		case MATERIAL_SOLIDWOOD:
		case MATERIAL_HOLLOWWOOD:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_WOODRUN;
			} else {
				soundType = FOOTSTEP_WOODWALK;
			}
			break;

		default:
		//fall through
		case MATERIAL_GLASS:
		case MATERIAL_WATER:
		case MATERIAL_FLESH:
		case MATERIAL_BPGLASS:
		case MATERIAL_DRYLEAVES:
		case MATERIAL_GREENLEAVES:
		case MATERIAL_TILES:
		case MATERIAL_PLASTER:
		case MATERIAL_SHATTERGLASS:
		case MATERIAL_ARMOR:
		case MATERIAL_COMPUTER:

		case MATERIAL_CONCRETE:
		case MATERIAL_ROCK:
		case MATERIAL_ICE:
		case MATERIAL_MARBLE:
			if ( footStepType == FOOTSTEP_HEAVY_R || footStepType == FOOTSTEP_HEAVY_L) {
				soundType = FOOTSTEP_STONERUN;
			} else {
				soundType = FOOTSTEP_STONEWALK;
			}
			break;
	}
	if (soundType < FOOTSTEP_TOTAL)
	{
	 	trap->S_StartSound( NULL, cent->currentState.clientNum, CHAN_BODY, cgs.media.footsteps[soundType][rand()&3] );
	}

	if ( cg_footsteps.integer < 4 )
	{//debugging - 4 always does footstep effect
		if ( cg_footsteps.integer < 2 )	//1 for sounds, 2 for effects, 3 for marks
		{
			return;
		}
	}

	if ( effectID != -1 )
	{
		trap->FX_PlayEffectID( effectID, trace.endpos, trace.plane.normal, -1, -1, qfalse );
	}

	if ( cg_footsteps.integer < 4 )
	{//debugging - 4 always does footstep effect
		if ( !bMark || cg_footsteps.integer < 3 )	//1 for sounds, 2 for effects, 3 for marks
		{
			return;
		}
	}

	switch ( footStepType )
	{
	case FOOTSTEP_HEAVY_R:
		footMarkShader = cgs.media.fshrMarkShader;
		break;
	case FOOTSTEP_HEAVY_L:
		footMarkShader = cgs.media.fshlMarkShader;
		break;
	case FOOTSTEP_R:
		footMarkShader = cgs.media.fsrMarkShader;
		break;
	default:
	case FOOTSTEP_L:
		footMarkShader = cgs.media.fslMarkShader;
		break;
	}

	// fade the shadow out with height
//	alpha = 1.0 - trace.fraction;

	// add the mark as a temporary, so it goes directly to the renderer
	// without taking a spot in the cg_marks array
	if (trace.plane.normal[0] || trace.plane.normal[1] || trace.plane.normal[2])
	{
		CG_ImpactMark( footMarkShader, trace.endpos, trace.plane.normal,
			orientation, 1,1,1, 1.0f, qfalse, radius, qfalse );
	}
}

static void CG_PlayerFootsteps( centity_t *cent, footstepType_t footStepType )
{
	if ( !cg_footsteps.integer )
	{
		return;
	}

	//FIXME: make this a feature of NPCs in the NPCs.cfg? Specify a footstep shader, if any?
	if ( cent->currentState.NPC_class != CLASS_ATST
		&& cent->currentState.NPC_class != CLASS_CLAW
		&& cent->currentState.NPC_class != CLASS_FISH
		&& cent->currentState.NPC_class != CLASS_FLIER2
		&& cent->currentState.NPC_class != CLASS_GLIDER
		&& cent->currentState.NPC_class != CLASS_INTERROGATOR
		&& cent->currentState.NPC_class != CLASS_MURJJ
		&& cent->currentState.NPC_class != CLASS_PROBE
		&& cent->currentState.NPC_class != CLASS_R2D2
		&& cent->currentState.NPC_class != CLASS_R5D2
		&& cent->currentState.NPC_class != CLASS_REMOTE
		&& cent->currentState.NPC_class != CLASS_SEEKER
		&& cent->currentState.NPC_class != CLASS_SENTRY
		&& cent->currentState.NPC_class != CLASS_SWAMP )
	{
		mdxaBone_t	boltMatrix;
		vec3_t tempAngles, sideOrigin;
		int footBolt = -1;

		tempAngles[PITCH]	= 0;
		tempAngles[YAW]		= cent->pe.legs.yawAngle;
		tempAngles[ROLL]	= 0;

		switch ( footStepType )
		{
		case FOOTSTEP_R:
		case FOOTSTEP_HEAVY_R:
			footBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*r_leg_foot");//cent->gent->footRBolt;
			break;
		case FOOTSTEP_L:
		case FOOTSTEP_HEAVY_L:
		default:
			footBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*l_leg_foot");//cent->gent->footLBolt;
			break;
		}


		//FIXME: get yaw orientation of the foot and use on decal
		trap->G2API_GetBoltMatrix( cent->ghoul2, 0, footBolt, &boltMatrix, tempAngles, cent->lerpOrigin,
				cg.time, cgs.gameModels, cent->modelScale);
		BG_GiveMeVectorFromMatrix( &boltMatrix, ORIGIN, sideOrigin );
		sideOrigin[2] += 15;	//fudge up a bit for coplanar
		_PlayerFootStep( sideOrigin, cent->pe.legs.yawAngle, 6, cent, footStepType );
	}
}

void CG_PlayerAnimEventDo( centity_t *cent, animevent_t *animEvent )
{
	soundChannel_t channel = CHAN_AUTO;
	clientInfo_t *client = NULL;
	qhandle_t swingSound = 0;
	qhandle_t spinSound = 0;

	if ( !cent || !animEvent )
	{
		return;
	}

	switch ( animEvent->eventType )
	{
	case AEV_SOUNDCHAN:
		channel = (soundChannel_t)animEvent->eventData[AED_SOUNDCHANNEL];
	case AEV_SOUND:
		{	// are there variations on the sound?
			const int holdSnd = animEvent->eventData[ AED_SOUNDINDEX_START+Q_irand( 0, animEvent->eventData[AED_SOUND_NUMRANDOMSNDS] ) ];
			if ( holdSnd > 0 )
			{
				trap->S_StartSound( NULL, cent->currentState.number, channel, holdSnd );
			}
		}
		break;
	case AEV_SABER_SWING:
		if (cent->currentState.eType == ET_NPC)
		{
			client = cent->npcClient;
			assert(client);
		}
		else
		{
			client = &cgs.clientinfo[cent->currentState.clientNum];
		}
		if ( client && client->infoValid && client->saber[animEvent->eventData[AED_SABER_SWING_SABERNUM]].swingSound[0] )
		{//custom swing sound
			swingSound = client->saber[0].swingSound[Q_irand(0,2)];
		}
		else
		{
			int		randomSwing = 1;
			switch ( animEvent->eventData[AED_SABER_SWING_TYPE] )
			{
			default:
			case 0://SWING_FAST
				randomSwing = Q_irand( 1, 3 );
				break;
			case 1://SWING_MEDIUM
				randomSwing = Q_irand( 4, 6 );
				break;
			case 2://SWING_STRONG
				randomSwing = Q_irand( 7, 9 );
				break;
			}
			swingSound = trap->S_RegisterSound(va("sound/weapons/saber/saberhup%i.wav", randomSwing));
		}
		trap->S_StartSound(cent->currentState.pos.trBase, cent->currentState.number, CHAN_AUTO, swingSound );
		break;
	case AEV_SABER_SPIN:
		if (cent->currentState.eType == ET_NPC)
		{
			client = cent->npcClient;
			assert(client);
		}
		else
		{
			client = &cgs.clientinfo[cent->currentState.clientNum];
		}
		if ( client
			&& client->infoValid
			&& client->saber[AED_SABER_SPIN_SABERNUM].spinSound )
		{//use override
			spinSound = client->saber[AED_SABER_SPIN_SABERNUM].spinSound;
		}
		else
		{
			switch ( animEvent->eventData[AED_SABER_SPIN_TYPE] )
			{
			case 0://saberspinoff
				spinSound = trap->S_RegisterSound( "sound/weapons/saber/saberspinoff.wav" );
				break;
			case 1://saberspin
				spinSound = trap->S_RegisterSound( "sound/weapons/saber/saberspin.wav" );
				break;
			case 2://saberspin1
				spinSound = trap->S_RegisterSound( "sound/weapons/saber/saberspin1.wav" );
				break;
			case 3://saberspin2
				spinSound = trap->S_RegisterSound( "sound/weapons/saber/saberspin2.wav" );
				break;
			case 4://saberspin3
				spinSound = trap->S_RegisterSound( "sound/weapons/saber/saberspin3.wav" );
				break;
			default://random saberspin1-3
				spinSound = trap->S_RegisterSound( va( "sound/weapons/saber/saberspin%d.wav", Q_irand(1,3)) );
				break;
			}
		}
		if ( spinSound )
		{
			trap->S_StartSound( NULL, cent->currentState.clientNum, CHAN_AUTO, spinSound );
		}
		break;
	case AEV_FOOTSTEP:
		CG_PlayerFootsteps( cent, (footstepType_t)animEvent->eventData[AED_FOOTSTEP_TYPE] );
		break;
	case AEV_EFFECT:
#if 0 //SP method
		//add bolt, play effect
		if ( animEvent->stringData != NULL && cent && cent->gent && cent->gent->ghoul2.size() )
		{//have a bolt name we want to use
			animEvent->eventData[AED_BOLTINDEX] = gi.G2API_AddBolt( &cent->gent->ghoul2[cent->gent->playerModel], animEvent->stringData );
			animEvent->stringData = NULL;//so we don't try to do this again
		}
		if ( animEvent->eventData[AED_BOLTINDEX] != -1 )
		{//have a bolt we want to play the effect on
			G_PlayEffect( animEvent->eventData[AED_EFFECTINDEX], cent->gent->playerModel, animEvent->eventData[AED_BOLTINDEX], cent->currentState.clientNum );
		}
		else
		{//play at origin?  FIXME: maybe allow a fwd/rt/up offset?
			theFxScheduler.PlayEffect( animEvent->eventData[AED_EFFECTINDEX], cent->lerpOrigin, qfalse );
		}
#else //my method
		if (animEvent->stringData && animEvent->stringData[0] && cent && cent->ghoul2)
		{
			animEvent->eventData[AED_MODELINDEX] = 0;
			if ( ( Q_stricmpn( "*blade", animEvent->stringData, 6 ) == 0
					|| Q_stricmp( "*flash", animEvent->stringData ) == 0 ) )
			{//must be a weapon, try weapon 0?
				animEvent->eventData[AED_BOLTINDEX] = trap->G2API_AddBolt( cent->ghoul2, 1, animEvent->stringData );
				if ( animEvent->eventData[AED_BOLTINDEX] != -1 )
				{//found it!
					animEvent->eventData[AED_MODELINDEX] = 1;
				}
				else
				{//hmm, just try on the player model, then?
					animEvent->eventData[AED_BOLTINDEX] = trap->G2API_AddBolt( cent->ghoul2, 0, animEvent->stringData );
				}
			}
			else
			{
				animEvent->eventData[AED_BOLTINDEX] = trap->G2API_AddBolt( cent->ghoul2, 0, animEvent->stringData );
			}
			animEvent->stringData[0] = 0;
		}
		if ( animEvent->eventData[AED_BOLTINDEX] != -1 )
		{
			vec3_t lAngles;
			vec3_t bPoint, bAngle;
			mdxaBone_t matrix;

			VectorSet(lAngles, 0, cent->lerpAngles[YAW], 0);

			trap->G2API_GetBoltMatrix(cent->ghoul2, animEvent->eventData[AED_MODELINDEX], animEvent->eventData[AED_BOLTINDEX], &matrix, lAngles,
				cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
			BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, bPoint);
			VectorSet(bAngle, 0, 1, 0);

			trap->FX_PlayEffectID(animEvent->eventData[AED_EFFECTINDEX], bPoint, bAngle, -1, -1, qfalse);
		}
		else
		{
			vec3_t bAngle;

			VectorSet(bAngle, 0, 1, 0);
			trap->FX_PlayEffectID(animEvent->eventData[AED_EFFECTINDEX], cent->lerpOrigin, bAngle, -1, -1, qfalse);
		}
#endif
		break;
	//Would have to keep track of this on server to for these, it's not worth it.
	case AEV_FIRE:
	case AEV_MOVE:
		break;
		/*
	case AEV_FIRE:
		//add fire event
		if ( animEvent->eventData[AED_FIRE_ALT] )
		{
			G_AddEvent( cent->gent, EV_ALT_FIRE, 0 );
		}
		else
		{
			G_AddEvent( cent->gent, EV_FIRE_WEAPON, 0 );
		}
		break;
	case AEV_MOVE:
		//make him jump
		if ( cent && cent->gent && cent->gent->client )
		{
			if ( cent->gent->client->ps.groundEntityNum != ENTITYNUM_NONE )
			{//on something
				vec3_t	fwd, rt, up, angles = {0, cent->gent->client->ps.viewangles[YAW], 0};
				AngleVectors( angles, fwd, rt, up );
				//FIXME: set or add to velocity?
				VectorScale( fwd, animEvent->eventData[AED_MOVE_FWD], cent->gent->client->ps.velocity );
				VectorMA( cent->gent->client->ps.velocity, animEvent->eventData[AED_MOVE_RT], rt, cent->gent->client->ps.velocity );
				VectorMA( cent->gent->client->ps.velocity, animEvent->eventData[AED_MOVE_UP], up, cent->gent->client->ps.velocity );

				if ( animEvent->eventData[AED_MOVE_UP] > 0 )
				{//a jump
					cent->gent->client->ps.pm_flags |= PMF_JUMPING;

					G_AddEvent( cent->gent, EV_JUMP, 0 );
					//FIXME: if have force jump, do this?  or specify sound in the event data?
					//cent->gent->client->ps.forceJumpZStart = cent->gent->client->ps.origin[2];//so we don't take damage if we land at same height
					//G_SoundOnEnt( cent->gent, CHAN_BODY, "sound/weapons/force/jump.wav" );
				}
			}
		}
		break;
		*/
	default:
		return;
		break;
	}
}

/*
NicJK per-model-anims-config.cfg: frames this client's model shows for each animation number.
Animation numbers (what the server sends and the game code checks) never change.
*/
// GLA of the Ghoul2 model this client is drawn with (a model's own GLA, or
// _humanoid if the model fell back to the default one)
static const char *CG_AnimRemapGLA( int entNum, clientInfo_t *ci )
{
	// Read again every frame (a copy of a name): a client that just joined is drawn with another client's model
	// until its own has loaded ("defer player models"), and its own instance may then sit at the same address -
	// cached by the pointer, everyone after a WoW-skeleton player kept that model's frame table.
	static int cachedTime[MAX_CLIENTS];
	static char cachedGLA[MAX_CLIENTS][MAX_QPATH];
	void *g2 = cg_entities[entNum].ghoul2;

	if ( !g2 || !trap->G2_HaveWeGhoul2Models( g2 ) )
		g2 = ci->ghoul2Model;
	if ( cachedTime[entNum] != cg.time || !cg.time )
	{
		cachedTime[entNum] = cg.time;
		cachedGLA[entNum][0] = 0;
		if ( g2 && trap->G2_HaveWeGhoul2Models( g2 ) )
			trap->G2API_GetGLAName( g2, 0, cachedGLA[entNum] );
	}
	return cachedGLA[entNum];
}

const animation_t *CG_AnimRemapVisual( int entNum, int animIndex, clientInfo_t *ci )
{
	if ( entNum >= MAX_CLIENTS && entNum < MAX_GENTITIES && cg_entities[entNum].currentState.eType == ET_BODY )
	{	// a corpse is drawn with its player's model: its frames are that model's
		entNum = cg_entities[entNum].currentState.clientNum;
		ci = NULL;
	}
	if ( cg_permodelanims.integer && animIndex == 0 && entNum >= 0 && entNum < MAX_CLIENTS )
	{
		if ( !ci )
			ci = &cgs.clientinfo[entNum];
		if ( ci->infoValid )
			return BG_AnimRemap_Visual( entNum, animIndex, ci->modelName, ci->skinName, CG_AnimRemapGLA( entNum, ci ) );
	}
	return bgAllAnims[animIndex].anims;
}

// Table for predicting the local player: only differs for lines in "timing" mode,
// and only when the server uses remaps too (g_permodelanims in the serverinfo).
animation_t *CG_AnimRemapPmove( int entNum, int animIndex )
{
	clientInfo_t *ci;

	static int permodelTime = -1, permodelOn = 0;

	if ( animIndex != 0 || entNum < 0 || entNum >= MAX_CLIENTS )
		return NULL;
	// prediction runs this for every replayed command: read the serverinfo once per frame, not each time
	if ( permodelTime != cg.time ) {
		permodelTime = cg.time;
		permodelOn = atoi( Info_ValueForKey( CG_ConfigString( CS_SERVERINFO ), "g_permodelanims" ) );
	}
	if ( !permodelOn )
		return NULL;
	ci = &cgs.clientinfo[entNum];
	if ( !ci->infoValid )
		return NULL;
	return BG_AnimRemap_Pmove( entNum, animIndex, ci->modelName, ci->skinName, CG_AnimRemapGLA( entNum, ci ) );
}

// Ways of the animations for predicting the local player, the ones the server moves him by (G_AnimRemap_RootMotion): of the
// model he has there, also when cg_forceModel shows another one
const bgRootSet_t *CG_AnimRemapRootMotion( int entNum, int animIndex )
{
	static int			told;
	const clientInfo_t	*ci;
	const bgRootSet_t	*set;

	if ( !cgs.rootMotion || animIndex != 0 || entNum < 0 || entNum >= MAX_CLIENTS )
		return NULL;
	ci = &cgs.clientinfo[entNum];
	if ( !ci->infoValid || !ci->rootMotion || !atoi( Info_ValueForKey( CG_ConfigString( CS_SERVERINFO ), "g_permodelanims" ) ) )
		return NULL;
	set = BG_RootMotion_ClientSet( entNum, ci->rotsModel );
	if ( told != ci->rootMotion && ci->rootMotion != ( set ? BG_RootMotion_Sum( set ) : 0 ) ) {
		told = ci->rootMotion;
		trap->Print( S_COLOR_YELLOW "The server has another rootmotion.cfg for %s: your own moves will stutter. Use the same files.\n", ci->rotsModel );
	}
	return set;
}

/*
void CG_PlayerAnimEvents( int animFileIndex, int eventFileIndex, qboolean torso, int oldFrame, int frame, const vec3_t org, int entNum )

play any keyframed sounds - only when start a new frame
This func is called once for legs and once for torso
*/
void CG_PlayerAnimEvents( int animFileIndex, int eventFileIndex, qboolean torso, int oldFrame, int frame, int entNum )
{
	int		i;
	int		firstFrame = 0, lastFrame = 0;
	qboolean	doEvent = qfalse, inSameAnim = qfalse, loopAnim = qfalse, match = qfalse, animBackward = qfalse;
	animevent_t *animEvents = NULL;

	if ( torso )
	{
		animEvents = bgAllEvents[eventFileIndex].torsoAnimEvents;
	}
	else
	{
		animEvents = bgAllEvents[eventFileIndex].legsAnimEvents;
	}
	if ( fabs((float)(oldFrame-frame)) > 1 )
	{//given a range, see if keyFrame falls in that range
		int oldAnim, anim;
		if ( torso )
		{
			/*
			if ( cg_reliableAnimSounds.integer > 1 )
			{//more precise, slower
				oldAnim = PM_TorsoAnimForFrame( &g_entities[entNum], oldFrame );
				anim = PM_TorsoAnimForFrame( &g_entities[entNum], frame );
			}
			else
			*/
			{//less precise, but faster
				oldAnim = cg_entities[entNum].currentState.torsoAnim;
				anim = cg_entities[entNum].nextState.torsoAnim;
			}
		}
		else
		{
			/*
			if ( cg_reliableAnimSounds.integer > 1 )
			{//more precise, slower
				oldAnim = PM_LegsAnimForFrame( &g_entities[entNum], oldFrame );
				anim = PM_TorsoAnimForFrame( &g_entities[entNum], frame );
			}
			else
			*/
			{//less precise, but faster
				oldAnim = cg_entities[entNum].currentState.legsAnim;
				anim = cg_entities[entNum].nextState.legsAnim;
			}
		}
		if ( anim != oldAnim )
		{//not in same anim
			inSameAnim = qfalse;
			//FIXME: we *could* see if the oldFrame was *just about* to play the keyframed sound...
		}
		else
		{//still in same anim, check for looping anim
			animation_t *animation;

			inSameAnim = qtrue;
			animation = (animation_t *)&CG_AnimRemapVisual( entNum, animFileIndex, NULL )[anim];
			animBackward = (animation->frameLerp<0);
			if ( animation->loopFrames != -1 )
			{//a looping anim!
				loopAnim = qtrue;
				firstFrame = animation->firstFrame;
				lastFrame = animation->firstFrame+animation->numFrames;
			}
		}
	}

	// Check for anim sound
	for (i=0;i<MAX_ANIM_EVENTS;++i)
	{
		if ( animEvents[i].eventType == AEV_NONE )	// No event, end of list
		{
			break;
		}

		match = qfalse;
		if ( animEvents[i].keyFrame == frame )
		{//exact match
			match = qtrue;
		}
		else if ( fabs((float)(oldFrame-frame)) > 1 /*&& cg_reliableAnimSounds.integer*/ )
		{//given a range, see if keyFrame falls in that range
			if ( inSameAnim )
			{//if changed anims altogether, sorry, the sound is lost
				if ( fabs((float)(oldFrame-animEvents[i].keyFrame)) <= 3
					 || fabs((float)(frame-animEvents[i].keyFrame)) <= 3 )
				{//must be at least close to the keyframe
					if ( animBackward )
					{//animation plays backwards
						if ( oldFrame > animEvents[i].keyFrame && frame < animEvents[i].keyFrame )
						{//old to new passed through keyframe
							match = qtrue;
						}
						else if ( loopAnim )
						{//hmm, didn't pass through it linearally, see if we looped
							if ( animEvents[i].keyFrame >= firstFrame && animEvents[i].keyFrame < lastFrame )
							{//keyframe is in this anim
								if ( oldFrame > animEvents[i].keyFrame
									&& frame > oldFrame )
								{//old to new passed through keyframe
									match = qtrue;
								}
							}
						}
					}
					else
					{//anim plays forwards
						if ( oldFrame < animEvents[i].keyFrame && frame > animEvents[i].keyFrame )
						{//old to new passed through keyframe
							match = qtrue;
						}
						else if ( loopAnim )
						{//hmm, didn't pass through it linearally, see if we looped
							if ( animEvents[i].keyFrame >= firstFrame && animEvents[i].keyFrame < lastFrame )
							{//keyframe is in this anim
								if ( oldFrame < animEvents[i].keyFrame
									&& frame < oldFrame )
								{//old to new passed through keyframe
									match = qtrue;
								}
							}
						}
					}
				}
			}
		}
		if ( match )
		{
			switch ( animEvents[i].eventType )
			{
			case AEV_SOUND:
			case AEV_SOUNDCHAN:
				// Determine probability of playing sound
				if (!animEvents[i].eventData[AED_SOUND_PROBABILITY])	// 100%
				{
					doEvent = qtrue;
				}
				else if (animEvents[i].eventData[AED_SOUND_PROBABILITY] > Q_irand(0, 99) )
				{
					doEvent = qtrue;
				}
				break;
			case AEV_SABER_SWING:
				// Determine probability of playing sound
				if (!animEvents[i].eventData[AED_SABER_SWING_PROBABILITY])	// 100%
				{
					doEvent = qtrue;
				}
				else if (animEvents[i].eventData[AED_SABER_SWING_PROBABILITY] > Q_irand(0, 99) )
				{
					doEvent = qtrue;
				}
				break;
			case AEV_SABER_SPIN:
				// Determine probability of playing sound
				if (!animEvents[i].eventData[AED_SABER_SPIN_PROBABILITY])	// 100%
				{
					doEvent = qtrue;
				}
				else if (animEvents[i].eventData[AED_SABER_SPIN_PROBABILITY] > Q_irand(0, 99) )
				{
					doEvent = qtrue;
				}
				break;
			case AEV_FOOTSTEP:
				// Determine probability of playing sound
				if (!animEvents[i].eventData[AED_FOOTSTEP_PROBABILITY])	// 100%
				{
					doEvent = qtrue;
				}
				else if (animEvents[i].eventData[AED_FOOTSTEP_PROBABILITY] > Q_irand(0, 99) )
				{
					doEvent = qtrue;
				}
				break;
			case AEV_EFFECT:
				// Determine probability of playing sound
				if (!animEvents[i].eventData[AED_EFFECT_PROBABILITY])	// 100%
				{
					doEvent = qtrue;
				}
				else if (animEvents[i].eventData[AED_EFFECT_PROBABILITY] > Q_irand(0, 99) )
				{
					doEvent = qtrue;
				}
				break;
			case AEV_FIRE:
				// Determine probability of playing sound
				if (!animEvents[i].eventData[AED_FIRE_PROBABILITY])	// 100%
				{
					doEvent = qtrue;
				}
				else if (animEvents[i].eventData[AED_FIRE_PROBABILITY] > Q_irand(0, 99) )
				{
					doEvent = qtrue;
				}
				break;
			case AEV_MOVE:
				doEvent = qtrue;
				break;
			default:
				//doEvent = qfalse;//implicit
				break;
			}
			// do event
			if ( doEvent )
			{
				CG_PlayerAnimEventDo( &cg_entities[entNum], &animEvents[i] );
			}
		}
	}
}

// NicJK: a client whose model is drawn with a skeleton of its own (a SWTOR set, the NicJK humanoid ...) plays that
// skeleton's frames, so its sounds and footsteps are that skeleton's animevents.cfg - keyed to its frames. Its
// Ghoul2 instance names the standard humanoid (the skeleton is applied where it is drawn), so the events looked up
// from the instance were the humanoid's, whose keyframes never came round: no footsteps, no swing sounds.
// -1: none (the usual events). Cached per client by model name.
static int CG_OwnSkeletonEvents( int clientNum )
{
	static char cachedModel[MAX_CLIENTS][MAX_QPATH];
	static int cachedEvt[MAX_CLIENTS];
	clientInfo_t *ci = &cgs.clientinfo[clientNum];
	char gla[MAX_QPATH];

	if ( !ci->infoValid || !ci->modelName[0] )
		return -1;
	if ( cachedModel[clientNum][0] && !Q_stricmp( cachedModel[clientNum], ci->modelName ) )
		return cachedEvt[clientNum];
	Q_strncpyz( cachedModel[clientNum], ci->modelName, sizeof( cachedModel[clientNum] ) );
	cachedEvt[clientNum] = -1;
	if ( BG_AnimRemap_ModelSkeletonGLA( ci->modelName, gla, sizeof( gla ) ) )
	{
		const int slot = BG_AnimRemap_OwnSkeletonSlot( gla );
		char *slash = Q_strrchr( gla, '/' );

		if ( slot >= 0 && slash )
		{
			slash[1] = 0;
			cachedEvt[clientNum] = BG_ParseAnimationEvtFile( gla, slot, bgNumAnimEvents );
		}
	}
	return cachedEvt[clientNum];
}

void CG_TriggerAnimSounds( centity_t *cent )
{ //this also sets the lerp frames, so I suggest you keep calling it regardless of if you want anim sounds.
	int		curFrame = 0;
	float	currentFrame = 0;
	int		sFileIndex;

	assert(cent->localAnimIndex >= 0);

	sFileIndex = cent->eventAnimIndex;
	if ( cg_permodelanims.integer && cent->localAnimIndex == 0 )
	{	// (a model on a skeleton of its own: that skeleton's events)
		int num = cent->currentState.number;

		if ( num >= MAX_CLIENTS && cent->currentState.eType == ET_BODY )
			num = cent->currentState.clientNum;
		if ( num >= 0 && num < MAX_CLIENTS )
		{
			const int own = CG_OwnSkeletonEvents( num );
			if ( own >= 0 )
				sFileIndex = own;
		}
	}

	if (trap->G2API_GetBoneFrame(cent->ghoul2, "model_root", cg.time, &currentFrame, cgs.gameModels, 0))
	{
		// the above may have failed, not sure what to do about it, current frame will be zero in that case
		curFrame = floor( currentFrame );
	}
	if ( curFrame != cent->pe.legs.frame )
	{
		CG_PlayerAnimEvents( cent->localAnimIndex, sFileIndex, qfalse, cent->pe.legs.frame, curFrame, cent->currentState.number );
	}
	cent->pe.legs.oldFrame = cent->pe.legs.frame;
	cent->pe.legs.frame = curFrame;

	if (cent->noLumbar)
	{ //probably a droid or something.
		cent->pe.torso.oldFrame = cent->pe.legs.oldFrame;
		cent->pe.torso.frame = cent->pe.legs.frame;
		return;
	}

	if (trap->G2API_GetBoneFrame(cent->ghoul2, "lower_lumbar", cg.time, &currentFrame, cgs.gameModels, 0))
	{
		curFrame = floor( currentFrame );
	}
	if ( curFrame != cent->pe.torso.frame )
	{
		CG_PlayerAnimEvents( cent->localAnimIndex, sFileIndex, qtrue, cent->pe.torso.frame, curFrame, cent->currentState.number );
	}
	cent->pe.torso.oldFrame = cent->pe.torso.frame;
	cent->pe.torso.frame = curFrame;
	cent->pe.torso.backlerp = 1.0f - (currentFrame - (float)curFrame);
}


static qboolean CG_FirstAnimFrame(lerpFrame_t *lf, qboolean torsoOnly, float speedScale);

qboolean CG_InRoll( centity_t *cent )
{
	switch ( (cent->currentState.legsAnim) )
	{
	case BOTH_GETUP_BROLL_B:
	case BOTH_GETUP_BROLL_F:
	case BOTH_GETUP_BROLL_L:
	case BOTH_GETUP_BROLL_R:
	case BOTH_GETUP_FROLL_B:
	case BOTH_GETUP_FROLL_F:
	case BOTH_GETUP_FROLL_L:
	case BOTH_GETUP_FROLL_R:
	case BOTH_ROLL_F:
	case BOTH_ROLL_B:
	case BOTH_ROLL_R:
	case BOTH_ROLL_L:
		if ( cent->pe.legs.animationTime > cg.time )
		{
			return qtrue;
		}
		break;
	}
	return qfalse;
}

qboolean CG_InRollAnim( centity_t *cent )
{
	switch ( (cent->currentState.legsAnim) )
	{
	case BOTH_ROLL_F:
	case BOTH_ROLL_B:
	case BOTH_ROLL_R:
	case BOTH_ROLL_L:
		return qtrue;
	}
	return qfalse;
}

/*
===============
CG_SetLerpFrameAnimation
===============
*/
qboolean BG_SaberStanceAnim( int anim );
qboolean PM_RunningAnim( int anim );
extern int bgNumAllAnims;
// Whether an animation is wind-up, stroke, transition or return of a lightsaber (BOTH_A1_T__B_ to the returns of the staff)
static qboolean CG_StrokeAnim( int anim ) {
	return ( anim >= BOTH_A1_T__B_ && anim < BOTH_A1_T__B_ + 7 * SABER_ANIM_GROUP_SIZE ) ? qtrue : qfalse;
}

// NicJK: on a skeleton whose strokes are made in one flow ("joined" in rootmotion.cfg) the next move begins in the pose and with
// the speed in which this one ends. The usual blend of 100 ms would hold the body up at every seam.
#define JOINED_BLEND	30		// ms, for the part of a picture between the last one that was drawn and the seam
// Whether a move begins in the very pose in which the last one ends: both of one style, and the blade is where it was
// (BOTH_A1_TL_BR > BOTH_T1_BR__R > BOTH_A1__R__L > BOTH_R1__L_S1)
static qboolean CG_SamePose( int oldAnim, int newAnim ) {
	const char *before = GetStringForID( animTable, oldAnim ), *after = GetStringForID( animTable, newAnim );

	return ( before && after && strlen( before ) >= 13 && strlen( after ) >= 13 && before[6] == after[6] && before[5] != 'R' && after[5] != 'S'
		&& before[11] == after[8] && before[12] == after[9] ) ? qtrue : qfalse;
}

static const bgRootSet_t *CG_RootSet( const centity_t *cent, const clientInfo_t *ci ) {
	return cent->localAnimIndex > 0 ? BG_RootMotion_AnimSet( cent->localAnimIndex )
		: cent->currentState.number < MAX_CLIENTS ? BG_RootMotion_ClientSet( cent->currentState.number, ci->rotsModel ) : NULL;
}

static qboolean CG_FlowsOn( centity_t *cent, clientInfo_t *ci, const lerpFrame_t *lf, int newAnimation, qboolean torsoOnly ) {
	const animation_t	*old = lf->animation;
	const bgRootSet_t	*set;
	float				at = 0.0f;

	if ( !old || old->numFrames < 2 || lf->animationNumber == newAnimation || !cent->ghoul2
		|| !CG_StrokeAnim( lf->animationNumber ) || !CG_StrokeAnim( newAnimation ) )
		return qfalse;
	set = CG_RootSet( cent, ci );
	if ( !BG_RootMotion_Joined( set )
		|| !trap->G2API_GetBoneFrame( cent->ghoul2, torsoOnly ? BG_TorsoBone( cent->localAnimIndex ) : "model_root", cg.time, &at, NULL, 0 ) )
		return qfalse;
	return old->frameLerp > 0 && at >= old->firstFrame + old->numFrames - 3 && at <= old->firstFrame + old->numFrames;	// he was through with it
}

static void CG_SetLerpFrameAnimation( centity_t *cent, clientInfo_t *ci, lerpFrame_t *lf, int newAnimation, float animSpeedMult, qboolean torsoOnly, qboolean flipState) {
	animation_t	*anim;
	float animSpeed;
	int	  flags=BONE_ANIM_OVERRIDE_FREEZE;
	int oldAnim = -1;
	int blendTime = 100;
	float oldSpeed = lf->animationSpeed;
	const qboolean flowsOn = CG_FlowsOn( cent, ci, lf, newAnimation, torsoOnly );

	if (cent->localAnimIndex > 0)
	{ //rockettroopers can't have broken arms, nor can anything else but humanoids
		ci->brokenLimbs = cent->currentState.brokenLimbs;
	}

	oldAnim = lf->animationNumber;

	if ( newAnimation >= ANIM_NAMED_FIRST && newAnimation < ANIM_NAMED_FIRST + MAX_NAMED_ANIMS
		&& !BG_ValidAnim( cent->localAnimIndex, newAnimation ) )
	{	// NicJK: a named animation its set (here) doesn't have - stand instead of dropping the game
		static int warned[MAX_GENTITIES];
		if ( warned[cent->currentState.number] != newAnimation )
		{
			char gla[MAX_QPATH];
			gla[0] = 0;
			if ( cent->ghoul2 )
			{
				trap->G2API_GetGLAName( cent->ghoul2, 0, gla );
			}
			warned[cent->currentState.number] = newAnimation;
			Com_Printf( "^3named animation %i not in the set of entity %i (set %i: %i named, class %i, GLA %s, eType %i, npc %i)\n",
				newAnimation, cent->currentState.number, cent->localAnimIndex,
				( cent->localAnimIndex >= 0 && cent->localAnimIndex < bgNumAllAnims ) ? bgAllAnims[cent->localAnimIndex].numNamed : -1,
				cent->currentState.NPC_class, gla, cent->currentState.eType, cent->npcClient ? 1 : 0 );
		}
		newAnimation = BOTH_STAND1;
	}

	lf->animationNumber = newAnimation;

	if ( newAnimation < 0 || ( newAnimation >= MAX_TOTALANIMATIONS && !BG_ValidAnim( cent->localAnimIndex, newAnimation ) ) ) {
		trap->Error( ERR_DROP, "Bad animation number: %i", newAnimation );
	}

	const qboolean sceneClip = BG_CinematicAnim( cent->localAnimIndex, newAnimation );
	if ( sceneClip ) anim = &bgAllAnims[0].anims[newAnimation];
	else anim = (animation_t *)&CG_AnimRemapVisual( cent->currentState.number, cent->localAnimIndex, ci )[ newAnimation ];

	if ( !sceneClip && cent->localAnimIndex > 1 && cent->currentState.number >= 0 && cent->currentState.number < MAX_CLIENTS
		&& cg_animVariants.integer )
	{	// NicJK: one of its variations in its place (the server's pick; the predicted player picks the same itself),
		// fitted to its length - the game plays the animation itself, this is only what is shown
		const int part = ( lf == &cent->pe.legs ) ? 0 : 1;
		const int n = BG_AnimVariants( cent->localAnimIndex, newAnimation );

		if ( n > 1 )
		{
			int v;
			const animation_t *va;

			if ( cent->currentState.number == cg.predictedPlayerState.clientNum && !cg.demoPlayback
				&& !( cg.snap && ( cg.snap->ps.pm_flags & PMF_FOLLOW ) ) )
			{
				v = BG_PickAnimVariant( cent->currentState.number, newAnimation, cg.animVarStart[part], n );
			}
			else
			{
				v = 1 + ( ( cent->currentState.time >> ( part ? 8 : 0 ) ) & 63 );
			}
			va = BG_AnimVariant( cent->localAnimIndex, newAnimation, v );
			if ( va && va->numFrames > 0 )
			{
				static animation_t fitted[MAX_CLIENTS][2];
				animation_t *f = &fitted[cent->currentState.number][part];
				const int whole = anim->numFrames * abs( anim->frameLerp );

				*f = *va;
				f->frameLerp = whole / va->numFrames;
				if ( f->frameLerp < 1 )
				{
					f->frameLerp = 1;
				}
				if ( va->frameLerp < 0 )
				{
					f->frameLerp = -f->frameLerp;
				}
				anim = f;
			}
			if ( cg_animVariants.integer > 1 )
			{
				char pred[48] = "";
				if ( cent->currentState.number == cg.predictedPlayerState.clientNum && !cg.demoPlayback
					 && !( cg.snap && ( cg.snap->ps.pm_flags & PMF_FOLLOW ) ) )
				{	// (the local player's own pick: from the command it predicted, to compare with the server's)
					Com_sprintf( pred, sizeof( pred ), " predicted, start %d", cg.animVarStart[part] );
				}
				trap->Print( "AnimVariant: client %d %s %s: variation %d of %d (frames %d-%d)%s\n", cent->currentState.number,
					part ? "torso" : "legs", GetStringForID( animTable, newAnimation ), v, n, anim->firstFrame,
					anim->firstFrame + anim->numFrames - 1, pred );
			}
		}
	}

	lf->animation = anim;
	lf->animationTime = lf->frameTime + abs(anim->frameLerp);

	if ( cg_permodelanims.integer > 1 && cent->currentState.number < MAX_CLIENTS && cent->localAnimIndex == 0 )
	{ // NicJK animremap debug: which frames this player's model really shows
		const animation_t *stock = &bgAllAnims[0].anims[newAnimation];
		trap->Print( "AnimRemap debug: client %d (%s) %s %s: frames %d-%d%s\n", cent->currentState.number, ci->modelName,
			lf == &cent->pe.legs ? "legs" : "torso", GetStringForID( animTable, newAnimation ),
			anim->firstFrame, anim->firstFrame + anim->numFrames - 1,
			( anim->firstFrame != stock->firstFrame || anim->numFrames != stock->numFrames ) ? " (remapped)" : "" );
	}

	if (cent->localAnimIndex > 1 &&
		anim->firstFrame == 0 &&
		anim->numFrames == 0)
	{ //We'll allow this for non-humanoids.
		return;
	}

	if ( cg_debugAnim.integer && (cg_debugAnim.integer < 0 || cg_debugAnim.integer == cent->currentState.clientNum) ) {
		// (NicJK: which part it is - the two were swapped - and the frames it plays, its set)
		trap->Print( "%d: %d %s Anim: %i, '%s' frames %d+%d (set %d)\n", cg.time, cent->currentState.clientNum,
			lf == &cent->pe.legs ? "LEGS" : "TORSO", newAnimation, GetStringForID(animTable, newAnimation),
			anim->firstFrame, anim->numFrames, cent->localAnimIndex );
	}

	if (cent->ghoul2)
	{
		qboolean resumeFrame = qfalse;
		float cinematicStart = -1;
		float beginFrame = -1;	// NicJK: the frame it is on as it is (an int dropped the part between frames: a hitch)
		int firstFrame;
		int lastFrame;
#if 0 //disabled for now
		float unused;
#endif

		animSpeed = 50.0f / anim->frameLerp;
		if (lf->animation->loopFrames != -1)
		{
			flags = BONE_ANIM_OVERRIDE_LOOP;
		}

		if (animSpeed < 0)
		{
			lastFrame = anim->firstFrame;
			firstFrame = anim->firstFrame + anim->numFrames;
		}
		else
		{
			firstFrame = anim->firstFrame;
			lastFrame = anim->firstFrame + anim->numFrames;
		}

		if (cg_animBlend.integer)
		{
			flags |= BONE_ANIM_BLEND;
		}

		if (BG_InDeathAnim(newAnimation))
		{
			flags &= ~BONE_ANIM_BLEND;
		}
		else if ( oldAnim != -1 &&
			BG_InDeathAnim(oldAnim))
		{
			flags &= ~BONE_ANIM_BLEND;
		}
		else if ( oldAnim == -1 )
		{	// NicJK: a model just put on, or come into view: it takes the pose at once (blended from nothing, it showed
			// its bind pose turning into it)
			flags &= ~BONE_ANIM_BLEND;
		}

		if (flags & BONE_ANIM_BLEND)
		{
			if (BG_FlippingAnim(newAnimation))
			{
				blendTime = 200;
			}
			else if ( oldAnim != -1 &&
				(BG_FlippingAnim(oldAnim)) )
			{
				blendTime = 200;
			}
		}

		if ( ( flags & BONE_ANIM_BLEND ) && ( newAnimation >= ANIM_NAMED_FIRST || oldAnim >= ANIM_NAMED_FIRST ) )
		{//NicJK animation system: named animations crossfade (as long as its behavior says)
			blendTime = BG_BehaviorBlend( cent->localAnimIndex );
			if ( lf == &cent->pe.torso && newAnimation == CG_DualLightningAnim( cent, cent->currentState.torsoAnim ) )
			{	// (the two-saber cast: its arms out as quick as its lightning starts)
				blendTime = 120;
			}
		}

		if ( flowsOn && CG_SamePose( oldAnim, newAnimation ) )
			flags &= ~BONE_ANIM_BLEND;	// the blend holds the old picture and fades it out: he would stand still for a moment
		else if ( flowsOn && blendTime > JOINED_BLEND )
			blendTime = JOINED_BLEND;

		animSpeed *= animSpeedMult;

		BG_SaberStartTransAnim(cent->currentState.number, cent->currentState.fireflag, cent->currentState.weapon, newAnimation, &animSpeed, cent->currentState.brokenLimbs);

		{	// NicJK: a move of a flow is shown to its last picture, and then the next one begins (BG_SaberMovePace)
			float speed = 1.0f, pace;

			BG_SaberStartTransAnim( cent->currentState.number, cent->currentState.fireflag, cent->currentState.weapon, newAnimation, &speed, cent->currentState.brokenLimbs );
			pace = newAnimation < MAX_ANIMATIONS && cent->localAnimIndex >= 0 && cent->localAnimIndex < bgNumAllAnims
				? BG_SaberMovePace( CG_RootSet( cent, ci ), &bgAllAnims[cent->localAnimIndex].anims[newAnimation], anim, newAnimation, speed ) : 0.0f;
			if ( pace > 0.0f )
				animSpeed = pace * animSpeedMult;
		}

		if (torsoOnly)
		{
			if (lf->animationTorsoSpeed != animSpeedMult && newAnimation == oldAnim &&
				flipState == lf->lastFlip)
			{ //same animation, but changing speed, so we will want to resume off the frame we're on.
				resumeFrame = qtrue;
			}
			lf->animationTorsoSpeed = animSpeedMult;
		}
		else
		{
			if (lf->animationSpeed != animSpeedMult && newAnimation == oldAnim &&
				flipState == lf->lastFlip)
			{ //same animation, but changing speed, so we will want to resume off the frame we're on.
				resumeFrame = qtrue;
			}
			lf->animationSpeed = animSpeedMult;
		}
		if ( resumeFrame && cent->localAnimIndex > 1 )
		{	// NicJK: only its pace changed - on from the same frame, no crossfade into itself
			blendTime = 0;
		}

		if ( sceneClip )
		{
			// SP starts ICARUS clips on its previous client clock. A continuing
			// actor is about one 50 ms SP tick into the clip by the time the
			// snapshot is drawn. Ghoul2 speeds are expressed in frames per tick.
			// Keep the opening pose, resumes, reverse and short clips intact.
			if ( !resumeFrame && cent->currentState.eType == ET_NPC && CG_CampaignCameraOn() &&
				cent->campaignFace.eyeModel == cent->ghoul2 && cent->campaignFace.eyeTime > 0 &&
				cg.time >= cent->campaignFace.eyeTime && cg.time - cent->campaignFace.eyeTime < 100 &&
				animSpeed > 0 && firstFrame + animSpeed < lastFrame - 1 )
			{
				cinematicStart = firstFrame + animSpeed;
			}
			// The root selects the animation bank for the whole instance.
			flags &= ~BONE_ANIM_BLEND;
			if ( !torsoOnly )
				flags |= BONE_ANIM_CINEMATIC;
		}

		//vehicles may have torso etc but we only want to animate the root bone
		if ( cent->currentState.NPC_class == CLASS_VEHICLE )
		{
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "model_root", firstFrame, lastFrame, flags, animSpeed,cg.time, beginFrame, blendTime);
			return;
		}

		if (torsoOnly && !cent->noLumbar)
		{ //rww - The guesswork based on the lerp frame figures is usually BS, so I've resorted to a call to get the frame of the bone directly.
			float GBAcFrame = 0;
			if (resumeFrame)
			{ //we already checked, and this is the same anim, same flip state, but different speed, so we want to resume with the new speed off of the same frame.
				trap->G2API_GetBoneFrame(cent->ghoul2, BG_TorsoBone(cent->localAnimIndex), cg.time, &GBAcFrame, NULL, 0);
				beginFrame = GBAcFrame;
			}

			//even if resuming, also be sure to check if we are running the same frame on the legs. If so, we want to use their frame no matter what.
			trap->G2API_GetBoneFrame(cent->ghoul2, "model_root", cg.time, &GBAcFrame, NULL, 0);

			if ( cent->currentState.torsoAnim == cent->currentState.legsAnim &&
				( !sceneClip || ci->legsAnim == newAnimation ) &&
				GBAcFrame >= anim->firstFrame && GBAcFrame <= anim->firstFrame + anim->numFrames )
			{ //if the legs are already running this anim, pick up on the exact same frame to avoid the "wobbly spine" problem.
				beginFrame = GBAcFrame;
			}

			if (firstFrame > lastFrame || ci->torsoAnim == newAnimation)
			{ //don't resume on backwards playing animations.. I guess.
				beginFrame = -1;
			}

			if ( beginFrame < 0 && cinematicStart >= 0 )
				beginFrame = cinematicStart;
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, BG_TorsoBone(cent->localAnimIndex), firstFrame, lastFrame, flags, animSpeed,cg.time, beginFrame, blendTime);	// NicJK: its upper body's bone

			// Update the torso frame with the new animation
			cent->pe.torso.frame = firstFrame;

			if (ci)
			{
				ci->torsoAnim = newAnimation;
			}
		}
		else
		{
			if (resumeFrame)
			{ //we already checked, and this is the same anim, same flip state, but different speed, so we want to resume with the new speed off of the same frame.
				float GBAcFrame = 0;
				trap->G2API_GetBoneFrame(cent->ghoul2, "model_root", cg.time, &GBAcFrame, NULL, 0);
				beginFrame = GBAcFrame;
			}

			if ((beginFrame < firstFrame) || (beginFrame > lastFrame))
			{ //out of range, don't use it then.
				beginFrame = -1;
			}

			// The torso still has the outgoing frame here. Its number can also
			// be valid in a different GLA (e.g. STAND6 inside Vjun3 CIN_4).
			// Start a scripted take at its own first frame, even on a restart.
			// A genuine speed change already saved the root frame above.
			if ( !sceneClip && !BG_CinematicAnim( cent->localAnimIndex, oldAnim ) &&
				cent->currentState.torsoAnim == cent->currentState.legsAnim &&
				(ci->legsAnim != newAnimation || oldSpeed != animSpeed))
			{ //alright, we are starting an anim on the legs, and that same anim is already playing on the toro, so pick up the frame.
				float GBAcFrame = 0;
				float oldBeginFrame = beginFrame;

				trap->G2API_GetBoneFrame(cent->ghoul2, BG_TorsoBone(cent->localAnimIndex), cg.time, &GBAcFrame, NULL, 0);
				beginFrame = GBAcFrame;
				if ((beginFrame < firstFrame) || (beginFrame > lastFrame))
				{ //out of range, don't use it then.
					beginFrame = oldBeginFrame;
				}
			}

			if ( beginFrame < 0 && cinematicStart >= 0 )
				beginFrame = cinematicStart;
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "model_root", firstFrame, lastFrame, flags, animSpeed, cg.time, beginFrame, blendTime);

			if (ci)
			{
				ci->legsAnim = newAnimation;
			}
		}

		if (cent->localAnimIndex <= 1 && (cent->currentState.torsoAnim) == newAnimation && !cent->noLumbar)
		{ //make sure we're humanoid before we access the motion bone
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "Motion", firstFrame, lastFrame, flags, animSpeed, cg.time, beginFrame, blendTime);
		}

#if 0 //disabled for now
		if (cent->localAnimIndex <= 1 && cent->currentState.brokenLimbs &&
			(cent->currentState.brokenLimbs & (1 << BROKENLIMB_LARM)))
		{ //broken left arm
			char *brokenBone = "lhumerus";
			animation_t *armAnim;
			int armFirstFrame;
			int armLastFrame;
			int armFlags = 0;
			float armAnimSpeed;

			armAnim = &bgAllAnims[cent->localAnimIndex].anims[ BOTH_DEAD21 ];
			ci->brokenLimbs = cent->currentState.brokenLimbs;

			armFirstFrame = armAnim->firstFrame;
			armLastFrame = armAnim->firstFrame+armAnim->numFrames;
			armAnimSpeed = 50.0f / armAnim->frameLerp;
			armFlags = BONE_ANIM_OVERRIDE_LOOP;

			if (cg_animBlend.integer)
			{
				armFlags |= BONE_ANIM_BLEND;
			}

			trap->G2API_SetBoneAnim(cent->ghoul2, 0, brokenBone, armFirstFrame, armLastFrame, armFlags, armAnimSpeed, cg.time, -1, blendTime);
		}
		else if (cent->localAnimIndex <= 1 && cent->currentState.brokenLimbs &&
			(cent->currentState.brokenLimbs & (1 << BROKENLIMB_RARM)))
		{ //broken right arm
			char *brokenBone = "rhumerus";
			char *supportBone = "lhumerus";

			ci->brokenLimbs = cent->currentState.brokenLimbs;

			//Only put the arm in a broken pose if the anim is such that we
			//want to allow it.
			if ((//cent->currentState.weapon == WP_MELEE ||
				cent->currentState.weapon != WP_SABER ||
				BG_SaberStanceAnim(newAnimation) ||
				PM_RunningAnim(newAnimation)) &&
				cent->currentState.torsoAnim == newAnimation &&
				(!ci->saber[1].model[0] || cent->currentState.weapon != WP_SABER))
			{
				int armFirstFrame;
				int armLastFrame;
				int armFlags = 0;
				float armAnimSpeed;
				animation_t *armAnim;

				if (cent->currentState.weapon == WP_MELEE ||
					cent->currentState.weapon == WP_SABER ||
					cent->currentState.weapon == WP_BRYAR_PISTOL)
				{ //don't affect this arm if holding a gun, just make the other arm support it
					armAnim = &bgAllAnims[cent->localAnimIndex].anims[ BOTH_ATTACK2 ];

					//armFirstFrame = armAnim->firstFrame;
					armFirstFrame = armAnim->firstFrame+armAnim->numFrames;
					armLastFrame = armAnim->firstFrame+armAnim->numFrames;
					armAnimSpeed = 50.0f / armAnim->frameLerp;
					armFlags = BONE_ANIM_OVERRIDE_LOOP;

					/*
					if (cg_animBlend.integer)
					{
						armFlags |= BONE_ANIM_BLEND;
					}
					*/
					//No blend on the broken arm

					trap->G2API_SetBoneAnim(cent->ghoul2, 0, brokenBone, armFirstFrame, armLastFrame, armFlags, armAnimSpeed, cg.time, -1, 0);
				}
				else
				{ //we want to keep the broken bone updated for some cases
					trap->G2API_SetBoneAnim(cent->ghoul2, 0, brokenBone, firstFrame, lastFrame, flags, animSpeed, cg.time, beginFrame, blendTime);
				}

				if (newAnimation != BOTH_MELEE1 &&
					newAnimation != BOTH_MELEE2 &&
					(newAnimation == TORSO_WEAPONREADY2 || newAnimation == BOTH_ATTACK2 || cent->currentState.weapon < WP_BRYAR_PISTOL))
				{
					//Now set the left arm to "support" the right one
					armAnim = &bgAllAnims[cent->localAnimIndex].anims[ BOTH_STAND2 ];
					armFirstFrame = armAnim->firstFrame;
					armLastFrame = armAnim->firstFrame+armAnim->numFrames;
					armAnimSpeed = 50.0f / armAnim->frameLerp;
					armFlags = BONE_ANIM_OVERRIDE_LOOP;

					if (cg_animBlend.integer)
					{
						armFlags |= BONE_ANIM_BLEND;
					}

					trap->G2API_SetBoneAnim(cent->ghoul2, 0, supportBone, armFirstFrame, armLastFrame, armFlags, armAnimSpeed, cg.time, -1, 150);
				}
				else
				{ //we want to keep the support bone updated for some cases
					trap->G2API_SetBoneAnim(cent->ghoul2, 0, supportBone, firstFrame, lastFrame, flags, animSpeed, cg.time, beginFrame, blendTime);
				}
			}
			else if (cent->currentState.torsoAnim == newAnimation)
			{ //otherwise, keep it set to the same as the torso
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, brokenBone, firstFrame, lastFrame, flags, animSpeed, cg.time, beginFrame, blendTime);
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, supportBone, firstFrame, lastFrame, flags, animSpeed, cg.time, beginFrame, blendTime);
			}
		}
		else if (ci &&
			(ci->brokenLimbs ||
			trap->G2API_GetBoneFrame(cent->ghoul2, "lhumerus", cg.time, &unused, cgs.gameModels, 0) ||
			trap->G2API_GetBoneFrame(cent->ghoul2, "rhumerus", cg.time, &unused, cgs.gameModels, 0)))
			//rwwFIXMEFIXME: brokenLimbs gets stomped sometimes, but it shouldn't.
		{ //remove the bone now so it can be set again
			char *brokenBone = NULL;
			int broken = 0;

			//Warning: Don't remove bones that you've added as bolts unless you want to invalidate your bolt index
			//(well, in theory, I haven't actually run into the problem)
			if (ci->brokenLimbs & (1<<BROKENLIMB_LARM))
			{
				brokenBone = "lhumerus";
				broken |= (1<<BROKENLIMB_LARM);
			}
			else if (ci->brokenLimbs & (1<<BROKENLIMB_RARM))
			{ //can only have one arm broken at once.
				brokenBone = "rhumerus";
				broken |= (1<<BROKENLIMB_RARM);

				//want to remove the support bone too then
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, "lhumerus", 0, 1, 0, 0, cg.time, -1, 0);
				if (!trap->G2API_RemoveBone(cent->ghoul2, "lhumerus", 0))
				{
					assert(0);
					Com_Printf("WARNING: Failed to remove lhumerus\n");
				}
			}

			if (!brokenBone)
			{
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, "lhumerus", 0, 1, 0, 0, cg.time, -1, 0);
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, "rhumerus", 0, 1, 0, 0, cg.time, -1, 0);
				trap->G2API_RemoveBone(cent->ghoul2, "lhumerus", 0);
				trap->G2API_RemoveBone(cent->ghoul2, "rhumerus", 0);
				ci->brokenLimbs = 0;
			}
			else
			{
				//Set the flags and stuff to 0, so that the remove will succeed
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, brokenBone, 0, 1, 0, 0, cg.time, -1, 0);

				//Now remove it
				if (!trap->G2API_RemoveBone(cent->ghoul2, brokenBone, 0))
				{
					assert(0);
					Com_Printf("WARNING: Failed to remove %s\n", brokenBone);
				}
				ci->brokenLimbs &= ~broken;
			}
		}
#endif
	}
}


/*
===============
CG_FirstAnimFrame

Returns true if the lerpframe is on its first frame of animation.
Otherwise false.

This is used to scale an animation into higher-speed without restarting
the animation before it completes at normal speed, in the case of a looping
animation (such as the leg running anim).
===============
*/
static qboolean CG_FirstAnimFrame(lerpFrame_t *lf, qboolean torsoOnly, float speedScale)
{
	if (torsoOnly)
	{
		if (lf->animationTorsoSpeed == speedScale)
		{
			return qfalse;
		}
	}
	else
	{
		if (lf->animationSpeed == speedScale)
		{
			return qfalse;
		}
	}

	//I don't care where it is in the anim now, I am going to pick up from the same bone frame.
/*
	if (lf->animation->numFrames < 2)
	{
		return qtrue;
	}

	if (lf->animation->firstFrame == lf->frame)
	{
		return qtrue;
	}
*/

	return qtrue;
}

/*
===============
CG_RunLerpFrame

Sets cg.snap, cg.oldFrame, and cg.backlerp
cg.time should be between oldFrameTime and frameTime after exit
===============
*/
// NicJK animation system: a named walk / run plays at the speed the model really moves - its natural speed (the
// 5th value on its animation.cfg line) against the entity's speed now; in steps of a tenth (no restart for every
// wobble), between half and three times as fast
qboolean PM_WalkingAnim( int anim );
qboolean PM_RunningAnim( int anim );

// (the game's own walk / run on a model's own animations - BOTH_WALK2 playing SWTOR's mv_walk_forward: the natural speed
// of the named animation on its frames; 0: none)
static float CG_StockAnimNatural( int animIndex, int anim )
{
	static struct { int animIndex, anim; float speed; } cache[64];
	static int	numCache;
	const bgLoadedAnim_t	*set;
	const animation_t		*a;
	float	speed = 0;
	int		i, k;

	for ( i = 0; i < numCache; i++ )
	{
		if ( cache[i].animIndex == animIndex && cache[i].anim == anim )
		{
			return cache[i].speed;
		}
	}
	if ( animIndex > 1 && animIndex < bgNumAllAnims && bgAllAnims[animIndex].anims && bgAllAnims[animIndex].named )
	{
		set = &bgAllAnims[animIndex];
		a = &set->anims[anim];
		for ( k = 0; k < set->numNamed; k++ )
		{
			const animation_t *b = &set->anims[ANIM_NAMED_FIRST + k];
			if ( b->firstFrame == a->firstFrame && b->numFrames == a->numFrames && set->named[k].speed > 0 )
			{
				speed = set->named[k].speed;
				break;
			}
		}
	}
	if ( numCache < 64 )
	{
		cache[numCache].animIndex = animIndex;
		cache[numCache].anim = anim;
		cache[numCache].speed = speed;
		numCache++;
	}
	return speed;
}

static float CG_NamedAnimPace( centity_t *cent, int anim )
{
	float	natural, v, pace;

	if ( anim < ANIM_NAMED_FIRST )
	{	// NicJK: the game's own walks and runs on a model's own animations paced too - SWTOR's walk is made for 47
		// units a second, the game walks faster: its feet slid and it looked slowed down
		if ( cent->localAnimIndex <= 1 || anim < 0 || !( PM_WalkingAnim( anim ) || PM_RunningAnim( anim ) ) )
		{
			return 1.0f;
		}
		natural = CG_StockAnimNatural( cent->localAnimIndex, anim );
		if ( natural <= 0 )
		{	// (a walk / run of its own without a speed - the saber stance's BOTH_WALK2 / BOTH_RUN2 on SWTOR's frames: it
			// played at its own pace and slid, 2026-11-30 - its plain walk's / run's)
			natural = BG_NamedAnimSpeed( cent->localAnimIndex,
				BG_NamedAnim( cent->localAnimIndex, PM_WalkingAnim( anim ) ? "mv_walk_forward" : "mv_run_forward" ) );
		}
	}
	else
	{
		natural = BG_NamedAnimSpeed( cent->localAnimIndex, anim );
		if ( natural <= 0 )
		{	// (SWTOR's walks / runs holding a gun - mv_rifle_walk_forward ... - came without one: played at their own
			// pace whatever its speed, its feet slid. Its plain walk's / run's, the same stride)
			const char *nm = BG_AnimNameOf( cent->localAnimIndex, anim );
			if ( !Q_strncmp( nm, "mv_", 3 ) && ( strstr( nm, "_walk" ) || strstr( nm, "_run" ) ) )
			{
				natural = BG_NamedAnimSpeed( cent->localAnimIndex,
					BG_NamedAnim( cent->localAnimIndex, strstr( nm, "_walk" ) ? "mv_walk_forward" : "mv_run_forward" ) );
			}
		}
	}
	if ( natural <= 0 )
	{
		return 1.0f;
	}
	v = sqrt( cent->currentState.pos.trDelta[0] * cent->currentState.pos.trDelta[0]
			  + cent->currentState.pos.trDelta[1] * cent->currentState.pos.trDelta[1] );
	if ( v < 5 )
	{
		return 1.0f;
	}
	pace = v / natural;
	if ( pace < 0.5f )
	{
		pace = 0.5f;
	}
	else if ( pace > 3.0f )
	{	// (the game walks at about 125 units a second, SWTOR's walk is made for 47: up to three times as fast)
		pace = 3.0f;
	}
	return floor( pace * 10.0f + 0.5f ) / 10.0f;
}

static void CG_RunLerpFrame( centity_t *cent, clientInfo_t *ci, lerpFrame_t *lf, qboolean flipState, int newAnimation, float speedScale, qboolean torsoOnly)
{
	{	// NicJK: paced to its speed - and kept at the pace it plays while the new one is near it: each change sets the
		// animation again (from the frame it is on), its speed wobbling round a step set it again and again - a stutter
		float pace = CG_NamedAnimPace( cent, newAnimation );
		speedScale *= pace;
		if ( pace != 1.0f && newAnimation == lf->animationNumber && lf->animation )
		{
			float cur = torsoOnly ? lf->animationTorsoSpeed : lf->animationSpeed;
			if ( cur > 0 && fabs( speedScale - cur ) < 0.12f * cur )
			{
				speedScale = cur;
			}
		}
	}
	// debugging tool to get no animations
	if ( cg_animSpeed.integer == 0 ) {
		lf->oldFrame = lf->frame = lf->backlerp = 0;
		return;
	}

	// see if the animation sequence is switching
	if (cent->currentState.forceFrame)
	{
		if (lf->lastForcedFrame != cent->currentState.forceFrame)
		{
			int flags = BONE_ANIM_OVERRIDE_FREEZE|BONE_ANIM_BLEND;
			float animSpeed = 1.0f;
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "lower_lumbar", cent->currentState.forceFrame, cent->currentState.forceFrame+1, flags, animSpeed, cg.time, -1, 150);
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "model_root", cent->currentState.forceFrame, cent->currentState.forceFrame+1, flags, animSpeed, cg.time, -1, 150);
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "Motion", cent->currentState.forceFrame, cent->currentState.forceFrame+1, flags, animSpeed, cg.time, -1, 150);
		}

		lf->lastForcedFrame = cent->currentState.forceFrame;

		lf->animationNumber = 0;
	}
	else
	{
		lf->lastForcedFrame = -1;

		static int	fireStart[MAX_GENTITIES];
		if ( torsoOnly && newAnimation >= ANIM_NAMED_FIRST && newAnimation != lf->animationNumber
			 && cent->currentState.number >= 0 && cent->currentState.number < MAX_GENTITIES )
		{	// (a gun's fire starting fresh: from now)
			fireStart[cent->currentState.number] = cg.time;
		}
		if ( torsoOnly && newAnimation >= ANIM_NAMED_FIRST && newAnimation == lf->animationNumber && lf->animation
			 && lf->lastFlip != flipState && cent->currentState.number >= 0 && cent->currentState.number < MAX_GENTITIES )
		{	// NicJK: SWTOR's gun fire (cb_*_fire_*: a second of its guns going off, both of a pair) plays on through the
			// shots - set again only once it is over (each shot set it again from its start: only its first steps
			// showed, its hands barely moved, 2026-11-30)
			const char	*nm = BG_AnimNameOf( cent->localAnimIndex, newAnimation );
			if ( ( !Q_strncmp( nm, "cb_pistol_", 10 ) || !Q_strncmp( nm, "cb_2pistol_", 11 ) || !Q_strncmp( nm, "cb_rifle_", 9 )
				   || !Q_strncmp( nm, "cb_bfg_", 7 ) ) && ( strstr( nm, "_fire_" ) || strstr( nm, "_attack_" ) ) )
			{
				float	sp = lf->animationTorsoSpeed > 0 ? lf->animationTorsoSpeed : 1.0f;
				int		len = (int)( lf->animation->numFrames * abs( lf->animation->frameLerp ) / sp );
				if ( cg.time - fireStart[cent->currentState.number] < len - 50 )
				{
					lf->lastFlip = flipState;
				}
				else
				{
					fireStart[cent->currentState.number] = cg.time;
				}
			}
		}
		if ( (newAnimation != lf->animationNumber || cent->currentState.brokenLimbs != ci->brokenLimbs || lf->lastFlip != flipState || !lf->animation) || (CG_FirstAnimFrame(lf, torsoOnly, speedScale)) )
		{
			if ( cg_poseDebug.integer == 13 && !torsoOnly && cent->currentState.number == cg.predictedPlayerState.clientNum )
			{//(tests: each time its legs' animation is set - a walk set again and again stutters)
				Com_Printf( "legs set %d: %s pace %.2f (speed %.0f)%s\n", cg.time, BG_AnimNameOf( cent->localAnimIndex, newAnimation ),
					speedScale, sqrt( cent->currentState.pos.trDelta[0] * cent->currentState.pos.trDelta[0]
									  + cent->currentState.pos.trDelta[1] * cent->currentState.pos.trDelta[1] ),
					newAnimation == lf->animationNumber ? " (same animation: its pace)" : "" );
			}
			CG_SetLerpFrameAnimation( cent, ci, lf, newAnimation, speedScale, torsoOnly, flipState);
		}
	}

	lf->lastFlip = flipState;

	if ( lf->frameTime > cg.time + 200 ) {
		lf->frameTime = cg.time;
	}

	if ( lf->oldFrameTime > cg.time ) {
		lf->oldFrameTime = cg.time;
	}

	if ( lf->frameTime )
	{// calculate current lerp value
		if ( lf->frameTime == lf->oldFrameTime )
			lf->backlerp = 0.0f;
		else
			lf->backlerp = 1.0f - (float)( cg.time - lf->oldFrameTime ) / ( lf->frameTime - lf->oldFrameTime );
	}
}

/*
===============
CG_ClearLerpFrame
===============
*/
static void CG_ClearLerpFrame( centity_t *cent, clientInfo_t *ci, lerpFrame_t *lf, int animationNumber, qboolean torsoOnly) {
	lf->frameTime = lf->oldFrameTime = cg.time;
	CG_SetLerpFrameAnimation( cent, ci, lf, animationNumber, 1, torsoOnly, qfalse );

	if ( lf->animation->frameLerp < 0 )
	{//Plays backwards
		lf->oldFrame = lf->frame = (lf->animation->firstFrame + lf->animation->numFrames);
	}
	else
	{
		lf->oldFrame = lf->frame = lf->animation->firstFrame;
	}
}

static void CG_UpdateNPCBoneAvailability( centity_t *cent ) {
	if ( cent->currentState.eType != ET_NPC )
	{
		return;
	}

	if ( cent->currentState.NPC_class == CLASS_VEHICLE )
	{
		cent->noLumbar = qtrue;
		cent->noFace = qtrue;
		return;
	}

	cent->noLumbar = qfalse;
	cent->noFace = qfalse;

	if ( !cent->ghoul2 )
	{
		return;
	}

	if ( trap->G2API_AddBolt( cent->ghoul2, 0, BG_TorsoBone( cent->localAnimIndex ) ) == -1 )	// NicJK: its upper body's bone
	{
		cent->noLumbar = qtrue;
	}

	if ( trap->G2API_AddBolt( cent->ghoul2, 0, "face" ) == -1 )
	{
		cent->noFace = qtrue;
	}
}

/*
===============
CG_PlayerAnimation
===============
*/
qboolean PM_WalkingAnim( int anim );

/*
CG_TorsoAnimShown

NicJK: the upper body animation drawn. Unarmed - fists, no weapon, or its sabers put away - force lightning is cast with
both hands: the game's two-handed lightning (when its model has it). Only how it looks: the server's lightning, and so
its damage, stay as they are. Models on their own skeleton only: the game's own two-handed lightning stands with its hips
34 degrees to the left - its upper body alone, on legs that stand straight, faced 40 degrees to the right.
*/
/*
CG_GunAnimShown

NicJK: a model on its own SWTOR skeleton holding a gun - SWTOR's set for that kind of gun in place of the game's own
(it held a gun at its hip, its arms hanging): its class from its weapon of its own (ext_data/weapons: pistol, 2pistol,
rifle, bfg), else from the game's gun. Only where its model has the animation.
*/
static int CG_GunAnimShown( centity_t *cent, int anim )
{
	static struct { int animIndex, anim, weapon, def, shown; } cache[128];
	static int			numCache, next;
	const weaponDef_t	*wd;
	const char			*cls, *suffix;
	int					w = cent->currentState.weapon, i, def, shown;
	qboolean			alt = qfalse;

	if ( cent->localAnimIndex <= 1 || cent->localAnimIndex >= bgNumAllAnims || !bgAllAnims[cent->localAnimIndex].numNamed
		 || anim < 0 || anim >= MAX_TOTALANIMATIONS )
	{
		return anim;
	}
	wd = CG_EntWeaponDef( cent );
	{	// (its alt fire: SWTOR's big shot, kept while that plays - the flag is only up the moment it fires)
		static int altUntil[MAX_GENTITIES];
		int n_ = cent->currentState.number;
		if ( n_ >= 0 && n_ < MAX_GENTITIES )
		{
			if ( cent->currentState.eFlags & EF_ALT_FIRING )
			{
				altUntil[n_] = cg.time + 1000;
			}
			alt = (qboolean)( cg.time < altUntil[n_] );
		}
	}
	def = ( wd ? (int)( wd - bgWeaponDefs ) + 1 : 0 ) | ( alt ? 0x10000 : 0 );	// (cache key: alt fire shows another)
	for ( i = 0; i < numCache; i++ )
	{
		if ( cache[i].animIndex == cent->localAnimIndex && cache[i].anim == anim && cache[i].weapon == w && cache[i].def == def )
		{
			return cache[i].shown;
		}
	}
	if ( wd && wd->cls[0] )
	{
		cls = wd->cls;
	}
	else switch ( w )
	{
	case WP_BRYAR_PISTOL: case WP_BRYAR_OLD:									cls = "pistol"; break;
	case WP_BLASTER: case WP_DISRUPTOR: case WP_BOWCASTER: case WP_DEMP2:
	case WP_FLECHETTE: case WP_CONCUSSION:										cls = "rifle"; break;
	case WP_REPEATER: case WP_ROCKET_LAUNCHER:									cls = "bfg"; break;
	default:																	cls = NULL; break;
	}
	switch ( anim )
	{
	case TORSO_WEAPONREADY1: case TORSO_WEAPONREADY2: case TORSO_WEAPONREADY3: case TORSO_WEAPONREADY4:
	case TORSO_WEAPONREADY10: case TORSO_WEAPONIDLE2: case TORSO_WEAPONIDLE3: case TORSO_WEAPONIDLE4:
	case TORSO_WEAPONIDLE10: case BOTH_STAND1:									suffix = "cb_%s_idle_1"; break;
	case BOTH_ATTACK1: case BOTH_ATTACK2: case BOTH_ATTACK3: case BOTH_ATTACK4:	// (its alt fire: SWTOR's big shot)
		// (a pair: SWTOR's attack - both guns going off, its hands moving 27 - 35; its "fire" barely moves them, 4)
		suffix = alt ? "cb_%s_fire_big_1" : ( cls && !strcmp( cls, "2pistol" ) ) ? "cb_%s_attack_1" : "cb_%s_fire_1"; break;
	case TORSO_RAISEWEAP1: case TORSO_RAISEWEAP4:								suffix = "cb_%s_normal_to_combat"; break;
	case BOTH_WALK1: case BOTH_WALK2: case BOTH_WALK_STAFF: case BOTH_WALK_DUAL:	suffix = "mv_%s_walk_forward"; break;
	case BOTH_WALKBACK1: case BOTH_WALKBACK2: case BOTH_WALKBACK_STAFF:
	case BOTH_WALKBACK_DUAL:													suffix = "mv_%s_walk_back"; break;
	case BOTH_RUN1: case BOTH_RUN2: case BOTH_RUN_STAFF: case BOTH_RUN_DUAL:		suffix = "mv_%s_run_forward"; break;
	case BOTH_RUNBACK1: case BOTH_RUNBACK2: case BOTH_RUNBACK_STAFF:
	case BOTH_RUNBACK_DUAL:														suffix = "mv_%s_run_back"; break;
	case BOTH_JUMP1: case BOTH_FORCEJUMP1:										suffix = "mv_%s_jump_start"; break;
	case BOTH_INAIR1: case BOTH_FORCEINAIR1:									suffix = "mv_%s_jump_mid_idle"; break;
	case BOTH_LAND1: case BOTH_FORCELAND1:										suffix = "mv_%s_jump_end"; break;
	default:																	suffix = NULL; break;
	}
	shown = anim;
	if ( cls && suffix )
	{
		int named = BG_NamedAnimOwn( cent->localAnimIndex, va( suffix, cls ) );
		if ( named >= 0 )
		{
			shown = named;
		}
	}
	i = numCache < 128 ? numCache++ : ( next++ & 127 );
	cache[i].animIndex = cent->localAnimIndex;
	cache[i].anim = anim;
	cache[i].weapon = w;
	cache[i].def = def;
	cache[i].shown = shown;
	return shown;
}

/* NicJK: the legs' animation drawn (a gun's SWTOR set: CG_GunAnimShown) */
int CG_LegsAnimShown( centity_t *cent )
{
	int anim = cent->currentState.legsAnim, run = -1;

	switch ( anim )
	{	// NicJK: a walk too fast for its model's own walk - SWTOR's is made for 47 units a second, the game walks at ~125
		// (it played three times as fast and still slid) - its run instead, slowed to a jog: above the speed between
		// the two (their naturals' geometric mean), back below 85 % of it
	case BOTH_WALK1:			run = BOTH_RUN1;			break;
	case BOTH_WALK2:			run = BOTH_RUN2;			break;
	case BOTH_WALK_STAFF:		run = BOTH_RUN_STAFF;		break;
	case BOTH_WALK_DUAL:		run = BOTH_RUN_DUAL;		break;
	case BOTH_WALKBACK1:		run = BOTH_RUNBACK1;		break;
	case BOTH_WALKBACK2:		run = BOTH_RUNBACK2;		break;
	case BOTH_WALKBACK_STAFF:	run = BOTH_RUNBACK_STAFF;	break;
	case BOTH_WALKBACK_DUAL:	run = BOTH_RUNBACK_DUAL;	break;
	default:					break;
	}
	if ( run >= 0 && cent->localAnimIndex > 1 && cent->localAnimIndex < bgNumAllAnims && bgAllAnims[cent->localAnimIndex].numNamed
		 && cent->currentState.number >= 0 && cent->currentState.number < MAX_GENTITIES )
	{
		static qboolean	jog[MAX_GENTITIES];
		float			w = BG_NamedAnimSpeed( cent->localAnimIndex, BG_NamedAnim( cent->localAnimIndex, "mv_walk_forward" ) );
		float			r = BG_NamedAnimSpeed( cent->localAnimIndex, BG_NamedAnim( cent->localAnimIndex, "mv_run_forward" ) );
		float			v = sqrt( cent->currentState.pos.trDelta[0] * cent->currentState.pos.trDelta[0]
								  + cent->currentState.pos.trDelta[1] * cent->currentState.pos.trDelta[1] );
		qboolean		*j = &jog[cent->currentState.number];

		if ( w > 0 && r > w )
		{
			float split = sqrt( w * r );
			if ( v > split * 1.08f )
			{
				*j = qtrue;
			}
			else if ( v < split * 0.85f )
			{
				*j = qfalse;
			}
			if ( *j && bgAllAnims[cent->localAnimIndex].anims[run].numFrames > 0 )
			{
				anim = run;
			}
		}
	}
	return CG_GunAnimShown( cent, anim );
}

/*
NicJK: a SWTOR skeleton charging its gun's alt (the pistols' charged shot: SWTOR's Power Shot / Charged Burst): SWTOR's
charge - its class's fire_special start, then its loop while it holds, its end once let go. -1: none
*/
static int CG_GunChargeAnim( centity_t *cent )
{
	static int		chargeFrom[MAX_GENTITIES], endUntil[MAX_GENTITIES];
	static qboolean	was[MAX_GENTITIES];
	const weaponDef_t *wd;
	const char		*cls = NULL;
	int				n = cent->currentState.number, idx = cent->localAnimIndex, a;
	qboolean		charging = (qboolean)( cent->currentState.modelindex2 == WEAPON_CHARGING_ALT );

	if ( n < 0 || n >= MAX_GENTITIES || idx <= 1 || idx >= bgNumAllAnims || !bgAllAnims[idx].numNamed )
	{
		return -1;
	}
	wd = CG_EntWeaponDef( cent );
	if ( wd && wd->cls[0] )
	{
		cls = wd->cls;
	}
	else if ( cent->currentState.weapon == WP_BRYAR_PISTOL || cent->currentState.weapon == WP_BRYAR_OLD )
	{
		cls = "pistol";
	}
	if ( !cls )
	{
		was[n] = qfalse;
		return -1;
	}
	if ( charging )
	{
		int start = BG_NamedAnimOwn( idx, va( "cb_%s_fire_special_start_1", cls ) );
		int loop = BG_NamedAnimOwn( idx, va( "cb_%s_fire_special_loop_1", cls ) );
		if ( !was[n] )
		{
			chargeFrom[n] = cg.time;
			was[n] = qtrue;
		}
		if ( start >= 0 && cg.time - chargeFrom[n] < bgAllAnims[idx].anims[start].numFrames * abs( bgAllAnims[idx].anims[start].frameLerp ) )
		{
			return start;
		}
		return loop >= 0 ? loop : start;
	}
	if ( was[n] )
	{
		was[n] = qfalse;
		a = BG_NamedAnimOwn( idx, va( "cb_%s_fire_special_end_1", cls ) );
		endUntil[n] = a >= 0 ? cg.time + bgAllAnims[idx].anims[a].numFrames * abs( bgAllAnims[idx].anims[a].frameLerp ) : 0;
	}
	if ( cg.time < endUntil[n] )
	{
		return BG_NamedAnimOwn( idx, va( "cb_%s_fire_special_end_1", cls ) );
	}
	return -1;
}

/* NicJK: two sabers, both lit: force lightning cast with both blades held out (SWTOR's Devastating Blast), on a model
   that has it - the animation drawn in anim's place, or -1 */
int CG_DualLightningAnim( centity_t *cent, int anim )
{
	const entityState_t	*s = &cent->currentState;
	const clientInfo_t	*ci = s->eType == ET_NPC ? cent->npcClient
						: ( s->number >= 0 && s->number < MAX_CLIENTS ) ? &cgs.clientinfo[s->number] : NULL;

	if ( !ci || cent->localAnimIndex <= 1 || s->weapon != WP_SABER || s->saberHolstered || s->saberInFlight
		|| !ci->saber[0].model[0] || !ci->saber[1].model[0] )
	{
		return -1;
	}
	switch ( anim )
	{
	case BOTH_FORCELIGHTNING_START:
		return BG_NamedAnimOwn( cent->localAnimIndex, "nj_2saber_lightning_start" );
	case BOTH_FORCELIGHTNING:
	case BOTH_FORCELIGHTNING_HOLD:
		return BG_NamedAnimOwn( cent->localAnimIndex, "nj_2saber_lightning_loop" );
	case BOTH_FORCELIGHTNING_RELEASE:
		return BG_NamedAnimOwn( cent->localAnimIndex, "nj_2saber_lightning_end" );
	default:
		return -1;
	}
}

int CG_TorsoAnimShown( centity_t *cent )
{
	const entityState_t	*s = &cent->currentState;
	int					two;

	// NicJK: a model whose skeleton file runs with the whole body ("nicjk-torso: legs": a WoW character's motions,
	// from wow.export) swings its arms with the legs while walking or running, weapons drawn or not, as in WoW -
	// where this game holds the torso in its saber stance
	if ( s->number >= 0 && s->number < MAX_CLIENTS && BG_SaberStanceAnim( s->torsoAnim )
		&& ( PM_RunningAnim( s->legsAnim ) || PM_WalkingAnim( s->legsAnim ) ) && BG_AnimRemap_TorsoLegsClient( s->number ) )
	{
		return s->legsAnim;
	}

	{	// NicJK: charging its gun's alt on a SWTOR skeleton - SWTOR's charge
		int ch = CG_GunChargeAnim( cent );
		if ( ch >= 0 )
		{
			return ch;
		}
	}
	two = CG_DualLightningAnim( cent, s->torsoAnim );
	if ( two >= 0 )
	{
		return two;
	}
	switch ( s->torsoAnim )
	{
	case BOTH_FORCELIGHTNING:			two = BOTH_FORCE_2HANDEDLIGHTNING;			break;
	case BOTH_FORCELIGHTNING_START:		two = BOTH_FORCE_2HANDEDLIGHTNING_START;	break;
	case BOTH_FORCELIGHTNING_HOLD:		two = BOTH_FORCE_2HANDEDLIGHTNING_HOLD;		break;
	case BOTH_FORCELIGHTNING_RELEASE:	two = BOTH_FORCE_2HANDEDLIGHTNING_RELEASE;	break;
	default:							return CG_GunAnimShown( cent, s->torsoAnim );
	}
	if ( !( s->weapon == WP_MELEE || s->weapon == WP_NONE || ( s->weapon == WP_SABER && s->saberHolstered >= 2 ) )
		|| cent->localAnimIndex <= 1 || cent->localAnimIndex >= bgNumAllAnims || !bgAllAnims[cent->localAnimIndex].anims
		|| bgAllAnims[cent->localAnimIndex].anims[two].numFrames <= 0 )
	{
		return s->torsoAnim;
	}
	return two;
}

static void CG_PlayerAnimation( centity_t *cent, int *legsOld, int *legs, float *legsBackLerp,
						int *torsoOld, int *torso, float *torsoBackLerp ) {
	clientInfo_t	*ci;
	int				clientNum;
	float			speedScale;

	clientNum = cent->currentState.clientNum;

	if ( cg_noPlayerAnims.integer ) {
		*legsOld = *legs = *torsoOld = *torso = 0;
		return;
	}
	if ( CG_RotsAnimate( cent ) )
	{ // NicJK: a Revenge of the Sith fighter (cg_rots.c)
		*legsOld = *legs = *torsoOld = *torso = cent->pe.legs.frame;
		*legsBackLerp = *torsoBackLerp = 0.0f;
		return;
	}

	if (!PM_RunningAnim(cent->currentState.legsAnim) &&
		!PM_WalkingAnim(cent->currentState.legsAnim))
	{ //if legs are not in a walking/running anim then just animate at standard speed
		speedScale = 1.0f;
	}
	else if (cent->currentState.forcePowersActive & (1 << FP_RAGE))
	{
		speedScale = 1.3f;
	}
	else if (cent->currentState.forcePowersActive & (1 << FP_SPEED))
	{
		speedScale = 1.7f;
	}
	else
	{
		speedScale = 1.0f;
	}

	if (cent->currentState.eType == ET_NPC)
	{
		ci = cent->npcClient;
		assert(ci);
	}
	else
	{
		ci = &cgs.clientinfo[ clientNum ];
	}

	CG_RunLerpFrame( cent, ci, &cent->pe.legs, cent->currentState.legsFlip, CG_LegsAnimShown( cent ), speedScale, qfalse);

	if (!(cent->currentState.forcePowersActive & (1 << FP_RAGE)))
	{ //don't affect torso anim speed unless raged
		speedScale = 1.0f;
	}
	else
	{
		speedScale = 1.7f;
	}

	*legsOld = cent->pe.legs.oldFrame;
	*legs = cent->pe.legs.frame;
	*legsBackLerp = cent->pe.legs.backlerp;

	// If this is not a vehicle, you may lerm the frame (since vehicles never have a torso anim). -AReis
	if ( cent->currentState.NPC_class != CLASS_VEHICLE )
	{
		CG_RunLerpFrame( cent, ci, &cent->pe.torso, cent->currentState.torsoFlip, CG_TorsoAnimShown( cent ), speedScale, qtrue );

		*torsoOld = cent->pe.torso.oldFrame;
		*torso = cent->pe.torso.frame;
		*torsoBackLerp = cent->pe.torso.backlerp;
		// Dev trace: compare received animation IDs with actual Ghoul2 playback.
		if ( cg_debugAnim.integer == -2 && cgs.gametype == GT_SINGLE_PLAYER && cent->currentState.eType == ET_NPC && cent->ghoul2 )
		{
			static int next[MAX_GENTITIES], legsSeen[MAX_GENTITIES], torsoSeen[MAX_GENTITIES];
			int n = cent->currentState.number;
			// A 9-frame cinematic insert at 20 fps can fall entirely between
			// periodic samples. Trace every track change as well.
			if ( next[n] <= cg.time || next[n] > cg.time + 500 ||
				legsSeen[n] != cent->currentState.legsAnim || torsoSeen[n] != cent->currentState.torsoAnim )
			{
				int a, b, f;
				float speed, root = -1, upper = -1;
				legsSeen[n] = cent->currentState.legsAnim;
				torsoSeen[n] = cent->currentState.torsoAnim;
				next[n] = cg.time + ( CG_CampaignCameraOn() ? 100 : 500 );
				trap->G2API_GetBoneAnim(cent->ghoul2, "model_root", cg.time, &root, &a, &b, &f, &speed, cgs.gameModels, 0);
				trap->G2API_GetBoneAnim(cent->ghoul2, BG_TorsoBone(cent->localAnimIndex), cg.time, &upper, &a, &b, &f, &speed, cgs.gameModels, 0);
				Com_Printf("CAMPFRAME %d %d %s %.1f %s %.1f pos=%.1f,%.1f,%.1f yaw=%.1f wp=%d slots=%d%d morelight=%d\n", cg.time, n,
					GetStringForID(animTable, cent->currentState.legsAnim), root,
					GetStringForID(animTable, cent->currentState.torsoAnim), upper, cent->lerpOrigin[0], cent->lerpOrigin[1], cent->lerpOrigin[2], cent->lerpAngles[YAW], cent->currentState.weapon,
					trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 1 ), trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 2 ),
					cent->currentState.userInt1 );
			}
		}
	}
}




/*
=============================================================================

PLAYER ANGLES

=============================================================================
*/

#if 0
typedef struct boneAngleParms_s {
	void *ghoul2;
	int modelIndex;
	char *boneName;
	vec3_t angles;
	int flags;
	int up;
	int right;
	int forward;
	qhandle_t *modelList;
	int blendTime;
	int currentTime;

	qboolean refreshSet;
} boneAngleParms_t;

boneAngleParms_t cgBoneAnglePostSet;
#endif

void CG_G2SetBoneAngles(void *ghoul2, int modelIndex, const char *boneName, const vec3_t angles, const int flags,
								const int up, const int right, const int forward, qhandle_t *modelList,
								int blendTime , int currentTime )
{ //we want to hold off on setting the bone angles until the end of the frame, because every time we set
  //them the entire skeleton has to be reconstructed.
#if 0
	//This function should ONLY be called from CG_Player() or a function that is called only within CG_Player().
	//At the end of the frame we will check to use this information to call SetBoneAngles
	memset(&cgBoneAnglePostSet, 0, sizeof(cgBoneAnglePostSet));
	cgBoneAnglePostSet.ghoul2 = ghoul2;
	cgBoneAnglePostSet.modelIndex = modelIndex;
	cgBoneAnglePostSet.boneName = (char *)boneName;

	cgBoneAnglePostSet.angles[0] = angles[0];
	cgBoneAnglePostSet.angles[1] = angles[1];
	cgBoneAnglePostSet.angles[2] = angles[2];

	cgBoneAnglePostSet.flags = flags;
	cgBoneAnglePostSet.up = up;
	cgBoneAnglePostSet.right = right;
	cgBoneAnglePostSet.forward = forward;
	cgBoneAnglePostSet.modelList = modelList;
	cgBoneAnglePostSet.blendTime = blendTime;
	cgBoneAnglePostSet.currentTime = currentTime;

	cgBoneAnglePostSet.refreshSet = qtrue;
#endif
	//We don't want to go with the delayed approach, we want out bolt points and everything to be updated in realtime.
	//We'll just take the reconstructs and live with them.
	trap->G2API_SetBoneAngles(ghoul2, modelIndex, boneName, angles, flags, up, right, forward, modelList,
		blendTime, currentTime);
}

/*
================
CG_Rag_Trace

Variant on CG_Trace. Doesn't trace for ents because ragdoll engine trace code has no entity
trace access. Maybe correct this sometime, so bmodel col. at least works with ragdoll.
But I don't want to slow it down..
================
*/
void	CG_Rag_Trace( trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end,
					 int skipNumber, int mask ) {
	trap->CM_Trace ( result, start, end, mins, maxs, 0, mask, 0);
	result->entityNum = result->fraction != 1.0 ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
}

//#define _RAG_BOLT_TESTING

#ifdef _RAG_BOLT_TESTING
void CG_TempTestFunction(centity_t *cent, vec3_t forcedAngles)
{
	mdxaBone_t boltMatrix;
	vec3_t tAngles;
	vec3_t bOrg;
	vec3_t bDir;
	vec3_t uOrg;

	VectorSet(tAngles, 0, cent->lerpAngles[YAW], 0);

	trap->G2API_GetBoltMatrix(cent->ghoul2, 1, 0, &boltMatrix, tAngles, cent->lerpOrigin,
		cg.time, cgs.gameModels, cent->modelScale);
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, bOrg);
	BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, bDir);

	VectorMA(bOrg, 40, bDir, uOrg);

	CG_TestLine(bOrg, uOrg, 50, 0x0000ff, 1);

	cent->turAngles[YAW] = forcedAngles[YAW];
}
#endif

//list of valid ragdoll effectors
static const char *cg_effectorStringTable[] =
{ //commented out the ones I don't want dragging to affect
//	"thoracic",
//	"rhand",
	"lhand",
	"rtibia",
	"ltibia",
	"rtalus",
	"ltalus",
//	"rradiusX",
	"lradiusX",
	"rfemurX",
	"lfemurX",
//	"ceyebrow",
	NULL //always terminate
};

//we want to see which way the pelvis is facing to get a relatively oriented base settling frame
//this is to avoid the arms stretching in opposite directions on the body trying to reach the base
//pose if the pelvis is flipped opposite of the base pose or something -rww
static int CG_RagAnimForPositioning(centity_t *cent)
{
	int bolt;
	vec3_t dir;
	mdxaBone_t matrix;

	assert(cent->ghoul2);
	bolt = trap->G2API_AddBolt(cent->ghoul2, 0, "pelvis");
	assert(bolt > -1);

	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, bolt, &matrix, cent->turAngles, cent->lerpOrigin,
		cg.time, cgs.gameModels, cent->modelScale);
	BG_GiveMeVectorFromMatrix(&matrix, NEGATIVE_Z, dir);

	if (dir[2] > 0.0f)
	{ //facing up
		return BOTH_DEADFLOP2;
	}
	else
	{ //facing down
		return BOTH_DEADFLOP1;
	}
}

//rww - cgame interface for the ragdoll stuff.
//Returns qtrue if the entity is now in a ragdoll state, otherwise qfalse.
qboolean CG_RagDoll(centity_t *cent, vec3_t forcedAngles)
{
	vec3_t usedOrg;
	qboolean inSomething = qfalse;
	int ragAnim;//BOTH_DEAD1; //BOTH_DEATH1;

	if (!broadsword.integer)
	{
		return qfalse;
	}

	if (cent->localAnimIndex)
	{ //don't rag non-humanoids
		return qfalse;
	}

	if (cg.time - cent->lastRagTime < 100) { //Sad hack of a floodprotect for ragdolls to avoid soundspam/fps fucking
		return qfalse;
	}
	cent->lastRagTime = cg.time;

	VectorCopy(cent->lerpOrigin, usedOrg);

	if (!cent->isRagging)
	{ //If we're not in a ragdoll state, perform the checks.
		if (cent->currentState.eFlags & EF_RAG)
		{ //want to go into it no matter what then
			inSomething = qtrue;
		}
		else if (cent->currentState.groundEntityNum == ENTITYNUM_NONE)
		{
			vec3_t cVel;

			VectorCopy(cent->currentState.pos.trDelta, cVel);

			if (VectorNormalize(cVel) > 400)
			{ //if he's flying through the air at a good enough speed, switch into ragdoll
				inSomething = qtrue;
			}
		}

		if (cent->currentState.eType == ET_BODY)
		{ //just rag bodies immediately if their own was ragging on respawn
			if (cent->ownerRagging)
			{
				cent->isRagging = qtrue;
				return qfalse;
			}
		}

		if (broadsword.integer > 1)
		{
			inSomething = qtrue;
		}

		if (!inSomething)
		{
			int anim = (cent->currentState.legsAnim);
			int dur = (bgAllAnims[cent->localAnimIndex].anims[anim].numFrames-1) * fabs((float)(bgAllAnims[cent->localAnimIndex].anims[anim].frameLerp));
			int i = 0;
			int boltChecks[5];
			vec3_t boltPoints[5];
			vec3_t trStart, trEnd;
			vec3_t tAng;
			qboolean deathDone = qfalse;
			trace_t tr;
			mdxaBone_t boltMatrix;

			VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

			if (cent->pe.legs.animationTime > 50 && (cg.time - cent->pe.legs.animationTime) > dur)
			{ //Looks like the death anim is done playing
				deathDone = qtrue;
			}

			if (deathDone)
			{ //only trace from the hands if the death anim is already done.
				boltChecks[0] = trap->G2API_AddBolt(cent->ghoul2, 0, "rhand");
				boltChecks[1] = trap->G2API_AddBolt(cent->ghoul2, 0, "lhand");
			}
			else
			{ //otherwise start the trace loop at the cranium.
				i = 2;
			}
			boltChecks[2] = trap->G2API_AddBolt(cent->ghoul2, 0, "cranium");
			//boltChecks[3] = trap->G2API_AddBolt(cent->ghoul2, 0, "rtarsal");
			//boltChecks[4] = trap->G2API_AddBolt(cent->ghoul2, 0, "ltarsal");
			boltChecks[3] = trap->G2API_AddBolt(cent->ghoul2, 0, "rtalus");
			boltChecks[4] = trap->G2API_AddBolt(cent->ghoul2, 0, "ltalus");

			//This may seem bad, but since we have a bone cache now it should manage to not be too disgustingly slow.
			//Do the head first, because the hands reference it anyway.
			trap->G2API_GetBoltMatrix(cent->ghoul2, 0, boltChecks[2], &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
			BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltPoints[2]);

			while (i < 5)
			{
				if (i < 2)
				{ //when doing hands, trace to the head instead of origin
					trap->G2API_GetBoltMatrix(cent->ghoul2, 0, boltChecks[i], &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
					BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltPoints[i]);
					VectorCopy(boltPoints[i], trStart);
					VectorCopy(boltPoints[2], trEnd);
				}
				else
				{
					if (i > 2)
					{ //2 is the head, which already has the bolt point.
						trap->G2API_GetBoltMatrix(cent->ghoul2, 0, boltChecks[i], &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
						BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltPoints[i]);
					}
					VectorCopy(boltPoints[i], trStart);
					VectorCopy(cent->lerpOrigin, trEnd);
				}

				//Now that we have all that sorted out, trace between the two points we desire.
				CG_Rag_Trace(&tr, trStart, NULL, NULL, trEnd, cent->currentState.number, MASK_SOLID);

				if (tr.fraction != 1.0 || tr.startsolid || tr.allsolid)
				{ //Hit something or start in solid, so flag it and break.
					//This is a slight hack, but if we aren't done with the death anim, we don't really want to
					//go into ragdoll unless our body has a relatively "flat" pitch.
#if 0
					vec3_t vSub;

					//Check the pitch from the head to the right foot (should be reasonable)
					VectorSubtract(boltPoints[2], boltPoints[3], vSub);
					VectorNormalize(vSub);
					vectoangles(vSub, vSub);

					if (deathDone || (vSub[PITCH] < 50 && vSub[PITCH] > -50))
					{
						inSomething = qtrue;
					}
#else
					inSomething = qtrue;
#endif
					break;
				}

				i++;
			}
		}

		if (inSomething)
		{
			cent->isRagging = qtrue;
#if 0
			VectorClear(cent->lerpOriginOffset);
#endif
		}
	}

	if (cent->isRagging)
	{ //We're in a ragdoll state, so make the call to keep our positions updated and whatnot.
		sharedRagDollParams_t tParms;
		sharedRagDollUpdateParams_t tuParms;

		ragAnim = CG_RagAnimForPositioning(cent);

		if (cent->ikStatus)
		{ //ik must be reset before ragdoll is started, or you'll get some interesting results.
			trap->G2API_SetBoneIKState(cent->ghoul2, cg.time, NULL, IKS_NONE, NULL);
			cent->ikStatus = qfalse;
		}

		//these will be used as "base" frames for the ragoll settling.
		tParms.startFrame = bgAllAnims[cent->localAnimIndex].anims[ragAnim].firstFrame;// + bgAllAnims[cent->localAnimIndex].anims[ragAnim].numFrames;
		tParms.endFrame = bgAllAnims[cent->localAnimIndex].anims[ragAnim].firstFrame + bgAllAnims[cent->localAnimIndex].anims[ragAnim].numFrames;
#if 0
		{
			float animSpeed = 0;
			int blendTime = 600;
			int flags = 0;//BONE_ANIM_OVERRIDE_FREEZE;

			if (bgAllAnims[cent->localAnimIndex].anims[ragAnim].loopFrames != -1)
			{
				flags = BONE_ANIM_OVERRIDE_LOOP;
			}

			/*
			if (cg_animBlend.integer)
			{
				flags |= BONE_ANIM_BLEND;
			}
			*/

			animSpeed = 50.0f / bgAllAnims[cent->localAnimIndex].anims[ragAnim].frameLerp;
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "lower_lumbar", tParms.startFrame, tParms.endFrame, flags, animSpeed,cg.time, -1, blendTime);
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "Motion", tParms.startFrame, tParms.endFrame, flags, animSpeed, cg.time, -1, blendTime);
			trap->G2API_SetBoneAnim(cent->ghoul2, 0, "model_root", tParms.startFrame, tParms.endFrame, flags, animSpeed, cg.time, -1, blendTime);
		}
#elif 1 //with my new method of doing things I want it to continue the anim
		{
			float currentFrame;
			int startFrame, endFrame;
			int flags;
			float animSpeed;

			if (trap->G2API_GetBoneAnim(cent->ghoul2, "model_root", cg.time, &currentFrame, &startFrame, &endFrame, &flags, &animSpeed, cgs.gameModels, 0))
			{ //lock the anim on the current frame.
				int blendTime = 500;
				animation_t *curAnim = &bgAllAnims[cent->localAnimIndex].anims[cent->currentState.legsAnim];

				if (currentFrame >= (curAnim->firstFrame + curAnim->numFrames-1))
				{ //this is sort of silly but it works for now.
					currentFrame = (curAnim->firstFrame + curAnim->numFrames-2);
				}

				trap->G2API_SetBoneAnim(cent->ghoul2, 0, "lower_lumbar", currentFrame, currentFrame+1, flags, animSpeed,cg.time, currentFrame, blendTime);
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, "model_root", currentFrame, currentFrame+1, flags, animSpeed, cg.time, currentFrame, blendTime);
				trap->G2API_SetBoneAnim(cent->ghoul2, 0, "Motion", currentFrame, currentFrame+1, flags, animSpeed, cg.time, currentFrame, blendTime);
			}
		}
#endif
		CG_G2SetBoneAngles(cent->ghoul2, 0, "upper_lumbar", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, cgs.gameModels, 0, cg.time);
		CG_G2SetBoneAngles(cent->ghoul2, 0, "lower_lumbar", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, cgs.gameModels, 0, cg.time);
		CG_G2SetBoneAngles(cent->ghoul2, 0, "thoracic", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, cgs.gameModels, 0, cg.time);
		CG_G2SetBoneAngles(cent->ghoul2, 0, "cervical", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, cgs.gameModels, 0, cg.time);

		VectorCopy(forcedAngles, tParms.angles);
		VectorCopy(usedOrg, tParms.position);
		VectorCopy(cent->modelScale, tParms.scale);
		tParms.me = cent->currentState.number;

		tParms.collisionType = 1;
		tParms.RagPhase = RP_DEATH_COLLISION;
		tParms.fShotStrength = 4;

		trap->G2API_SetRagDoll(cent->ghoul2, &tParms);

		VectorCopy(forcedAngles, tuParms.angles);
		VectorCopy(usedOrg, tuParms.position);
		VectorCopy(cent->modelScale, tuParms.scale);
		tuParms.me = cent->currentState.number;
		tuParms.settleFrame = tParms.endFrame-1;

		if (cent->currentState.groundEntityNum != ENTITYNUM_NONE)
		{
			VectorClear(tuParms.velocity);
		}
		else
		{
			VectorScale(cent->currentState.pos.trDelta, 2.0f, tuParms.velocity);
		}

		trap->G2API_AnimateG2Models(cent->ghoul2, cg.time, &tuParms);

		//So if we try to get a bolt point it's still correct
		cent->turAngles[YAW] =
		cent->lerpAngles[YAW] =
		cent->pe.torso.yawAngle =
		cent->pe.legs.yawAngle = forcedAngles[YAW];

		if (cent->currentState.ragAttach &&
			(cent->currentState.eType != ET_NPC || cent->currentState.NPC_class != CLASS_VEHICLE))
		{
			centity_t *grabEnt;

			if (cent->currentState.ragAttach == ENTITYNUM_NONE)
			{ //switch cl 0 and entitynum_none, so we can operate on the "if non-0" concept
				grabEnt = &cg_entities[0];
			}
			else
			{
				grabEnt = &cg_entities[cent->currentState.ragAttach];
			}

			if (grabEnt->ghoul2)
			{
				mdxaBone_t matrix;
				vec3_t bOrg;
				vec3_t thisHand;
				vec3_t hands;
				vec3_t pcjMin, pcjMax;
				vec3_t pDif;
				vec3_t thorPoint;
				float difLen;
				int thorBolt;

				//Get the person who is holding our hand's hand location
				trap->G2API_GetBoltMatrix(grabEnt->ghoul2, 0, 0, &matrix, grabEnt->turAngles, grabEnt->lerpOrigin,
					cg.time, cgs.gameModels, grabEnt->modelScale);
				BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, bOrg);

				//Get our hand's location
				trap->G2API_GetBoltMatrix(cent->ghoul2, 0, 0, &matrix, cent->turAngles, cent->lerpOrigin,
					cg.time, cgs.gameModels, cent->modelScale);
				BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, thisHand);

				//Get the position of the thoracic bone for hinting its velocity later on
				thorBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "thoracic");
				trap->G2API_GetBoltMatrix(cent->ghoul2, 0, thorBolt, &matrix, cent->turAngles, cent->lerpOrigin,
					cg.time, cgs.gameModels, cent->modelScale);
				BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, thorPoint);

				VectorSubtract(bOrg, thisHand, hands);

				if (VectorLength(hands) < 3.0f)
				{
					trap->G2API_RagForceSolve(cent->ghoul2, qfalse);
				}
				else
				{
					trap->G2API_RagForceSolve(cent->ghoul2, qtrue);
				}

				//got the hand pos of him, now we want to make our hand go to it
				trap->G2API_RagEffectorGoal(cent->ghoul2, "rhand", bOrg);
				trap->G2API_RagEffectorGoal(cent->ghoul2, "rradius", bOrg);
				trap->G2API_RagEffectorGoal(cent->ghoul2, "rradiusX", bOrg);
				trap->G2API_RagEffectorGoal(cent->ghoul2, "rhumerusX", bOrg);
				trap->G2API_RagEffectorGoal(cent->ghoul2, "rhumerus", bOrg);

				//Make these two solve quickly so we can update decently
				trap->G2API_RagPCJGradientSpeed(cent->ghoul2, "rhumerus", 1.5f);
				trap->G2API_RagPCJGradientSpeed(cent->ghoul2, "rradius", 1.5f);

				//Break the constraints on them I suppose
				VectorSet(pcjMin, -999, -999, -999);
				VectorSet(pcjMax, 999, 999, 999);
				trap->G2API_RagPCJConstraint(cent->ghoul2, "rhumerus", pcjMin, pcjMax);
				trap->G2API_RagPCJConstraint(cent->ghoul2, "rradius", pcjMin, pcjMax);

				cent->overridingBones = cg.time + 2000;

				//hit the thoracic velocity to the hand point
				VectorSubtract(bOrg, thorPoint, hands);
				VectorNormalize(hands);
				VectorScale(hands, 2048.0f, hands);
				trap->G2API_RagEffectorKick(cent->ghoul2, "thoracic", hands);
				trap->G2API_RagEffectorKick(cent->ghoul2, "ceyebrow", hands);

				VectorSubtract(cent->ragLastOrigin, cent->lerpOrigin, pDif);
				VectorCopy(cent->lerpOrigin, cent->ragLastOrigin);

				if (cent->ragLastOriginTime >= cg.time && cent->currentState.groundEntityNum != ENTITYNUM_NONE)
				{ //make sure it's reasonably updated
					difLen = VectorLength(pDif);
					if (difLen > 0.0f)
					{ //if we're being dragged, then kick all the bones around a bit
						vec3_t dVel;
						vec3_t rVel;
						int i = 0;

						if (difLen < 12.0f)
						{
							VectorScale(pDif, 12.0f/difLen, pDif);
							difLen = 12.0f;
						}

						while (cg_effectorStringTable[i])
						{
							VectorCopy(pDif, dVel);
							dVel[2] = 0;

							//Factor in a random velocity
							VectorSet(rVel, flrand(-0.1f, 0.1f), flrand(-0.1f, 0.1f), flrand(0.1f, 0.5));
							VectorScale(rVel, 8.0f, rVel);

							VectorAdd(dVel, rVel, dVel);
							VectorScale(dVel, 10.0f, dVel);

							trap->G2API_RagEffectorKick(cent->ghoul2, cg_effectorStringTable[i], dVel);

#if 0
							{
								mdxaBone_t bm;
								vec3_t borg;
								vec3_t vorg;
								int b = trap->G2API_AddBolt(cent->ghoul2, 0, cg_effectorStringTable[i]);

								trap->G2API_GetBoltMatrix(cent->ghoul2, 0, b, &bm, cent->turAngles, cent->lerpOrigin, cg.time,
									cgs.gameModels, cent->modelScale);
								BG_GiveMeVectorFromMatrix(&bm, ORIGIN, borg);

								VectorMA(borg, 1.0f, dVel, vorg);

								CG_TestLine(borg, vorg, 50, 0x0000ff, 1);
							}
#endif

							i++;
						}
					}
				}
				cent->ragLastOriginTime = cg.time + 1000;
			}
		}
		else if (cent->overridingBones)
		{ //reset things to their normal rag state
			vec3_t pcjMin, pcjMax;
			vec3_t dVel;

			//got the hand pos of him, now we want to make our hand go to it
			trap->G2API_RagEffectorGoal(cent->ghoul2, "rhand", NULL);
			trap->G2API_RagEffectorGoal(cent->ghoul2, "rradius", NULL);
			trap->G2API_RagEffectorGoal(cent->ghoul2, "rradiusX", NULL);
			trap->G2API_RagEffectorGoal(cent->ghoul2, "rhumerusX", NULL);
			trap->G2API_RagEffectorGoal(cent->ghoul2, "rhumerus", NULL);

			VectorSet(dVel, 0.0f, 0.0f, -64.0f);
			trap->G2API_RagEffectorKick(cent->ghoul2, "rhand", dVel);

			trap->G2API_RagPCJGradientSpeed(cent->ghoul2, "rhumerus", 0.0f);
			trap->G2API_RagPCJGradientSpeed(cent->ghoul2, "rradius", 0.0f);

			VectorSet(pcjMin,-100.0f,-40.0f,-15.0f);
			VectorSet(pcjMax,-15.0f,80.0f,15.0f);
			trap->G2API_RagPCJConstraint(cent->ghoul2, "rhumerus", pcjMin, pcjMax);

			VectorSet(pcjMin,-25.0f,-20.0f,-20.0f);
			VectorSet(pcjMax,90.0f,20.0f,-20.0f);
			trap->G2API_RagPCJConstraint(cent->ghoul2, "rradius", pcjMin, pcjMax);

			if (cent->overridingBones < cg.time)
			{
				trap->G2API_RagForceSolve(cent->ghoul2, qfalse);
				cent->overridingBones = 0;
			}
			else
			{
				trap->G2API_RagForceSolve(cent->ghoul2, qtrue);
			}
		}

		return qtrue;
	}

	return qfalse;
}

//set the bone angles of this client entity based on data from the server -rww
void CG_G2ServerBoneAngles(centity_t *cent)
{
	int i = 0;
	int bone = cent->currentState.boneIndex1;
	int flags, up, right, forward;
	vec3_t boneAngles;

	VectorCopy(cent->currentState.boneAngles1, boneAngles);

	while (i < 4)
	{ //cycle through the 4 bone index values on the entstate
		if (bone)
		{ //if it's non-0 then it could have something in it.
			const char *boneName = CG_ConfigString(CS_G2BONES+bone);

			if (boneName && boneName[0])
			{ //got the bone, now set the angles from the corresponding entitystate boneangles value.
				flags = BONE_ANGLES_POSTMULT;

				//get the orientation out of our bit field
				forward = (cent->currentState.boneOrient)&7; //3 bits from bit 0
				right = (cent->currentState.boneOrient>>3)&7; //3 bits from bit 3
				up = (cent->currentState.boneOrient>>6)&7; //3 bits from bit 6

				trap->G2API_SetBoneAngles(cent->ghoul2, 0, boneName, boneAngles, flags, up, right, forward, cgs.gameModels, 100, cg.time);
			}
		}

		switch (i)
		{
		case 0:
			bone = cent->currentState.boneIndex2;
			VectorCopy(cent->currentState.boneAngles2, boneAngles);
			break;
		case 1:
			bone = cent->currentState.boneIndex3;
			VectorCopy(cent->currentState.boneAngles3, boneAngles);
			break;
		case 2:
			bone = cent->currentState.boneIndex4;
			VectorCopy(cent->currentState.boneAngles4, boneAngles);
			break;
		default:
			break;
		}

		i++;
	}
}

/*
-------------------------
CG_G2SetHeadBlink
-------------------------
*/
static void CG_G2SetHeadBlink( centity_t *cent, qboolean bStart )
{
	vec3_t	desiredAngles;
	int blendTime = 80;
	qboolean bWink = qfalse;
	const int hReye = trap->G2API_AddBolt( cent->ghoul2, 0, "reye" );
	const int hLeye = trap->G2API_AddBolt( cent->ghoul2, 0, "leye" );

	if (hLeye == -1)
	{
		return;
	}

	VectorClear(desiredAngles);

	if (bStart)
	{
		desiredAngles[YAW] = cgs.gametype == GT_SINGLE_PLAYER ? -38 : -50;
		if ( (cgs.gametype != GT_SINGLE_PLAYER || (!CG_CampaignCameraOn() && !cent->campaignFace.closedUntil)) &&
			Q_flrand(0.0f, 1.0f) > 0.95f )
		{
			bWink = qtrue;
			blendTime /=3;
		}
	}
	trap->G2API_SetBoneAngles( cent->ghoul2, 0, "leye", desiredAngles,
		BONE_ANGLES_POSTMULT, POSITIVE_Y, POSITIVE_Z, POSITIVE_X, NULL, blendTime, cg.time );

	if (hReye == -1)
	{
		return;
	}

	if (!bWink)
	{
		trap->G2API_SetBoneAngles( cent->ghoul2, 0, "reye", desiredAngles,
			BONE_ANGLES_POSTMULT, POSITIVE_Y, POSITIVE_Z, POSITIVE_X, NULL, blendTime, cg.time );
	}
}

/*
-------------------------
CG_G2SetHeadAnims
-------------------------
*/
static qboolean CG_CampaignHumanoid( const centity_t *cent )
{
	const int idx = cent->localAnimIndex;
	return cgs.gametype == GT_SINGLE_PLAYER && idx >= 0 && idx < bgNumAllAnims &&
		bgAllAnims[idx].campaignHumanoid;
}

qboolean CG_CampaignActor( const centity_t *cent )
{
	return CG_CampaignHumanoid( cent ) && ( CG_CampaignCameraOn() ||
		BG_CinematicAnim( cent->localAnimIndex, cent->currentState.legsAnim ) );
}

static void CG_G2SetHeadAnim( centity_t *cent, int anim )
{
	const int blendTime = 50;
	const animation_t *animations = BG_CampaignFaceTable( cent->localAnimIndex, cent->currentState.legsAnim );
	if ( animations[anim].numFrames <= 0 || !animations[anim].frameLerp )
		return;
	int	animFlags = BONE_ANIM_OVERRIDE ;//| BONE_ANIM_BLEND;
	// animSpeed is 1.0 if the frameLerp (ms/frame) is 50 (20 fps).
//	float		timeScaleMod = (cg_timescale.value&&gent&&gent->s.clientNum==0&&!player_locked&&!MatrixMode&&gent->client->ps.forcePowersActive&(1<<FP_SPEED))?(1.0/cg_timescale.value):1.0;
	const float		timeScaleMod = (timescale.value)?(1.0/timescale.value):1.0;
	float animSpeed = 50.0f / animations[anim].frameLerp * timeScaleMod;
	int	firstFrame;
	int	lastFrame;

	if (anim == FACE_DEAD)
	{
		animFlags |= BONE_ANIM_OVERRIDE_FREEZE;
	}
	// animSpeed is 1.0 if the frameLerp (ms/frame) is 50 (20 fps).
	if ( animSpeed < 0 )
	{//play anim backwards

		lastFrame = animations[anim].firstFrame -1;
		firstFrame = (animations[anim].numFrames -1) + animations[anim].firstFrame ;
	}
	else
	{
		firstFrame = animations[anim].firstFrame;
		lastFrame = (animations[anim].numFrames) + animations[anim].firstFrame;
	}

	// first decide if we are doing an animation on the head already
//	int startFrame, endFrame;
//	const qboolean animatingHead =  gi.G2API_GetAnimRangeIndex(&gent->ghoul2[gent->playerModel], cent->gent->faceBone, &startFrame, &endFrame);

//	if (!animatingHead || ( animations[anim].firstFrame != startFrame ) )// only set the anim if we aren't going to do the same animation again
	{
	//	gi.G2API_SetBoneAnimIndex(&gent->ghoul2[gent->playerModel], cent->gent->faceBone,
	//		firstFrame, lastFrame, animFlags, animSpeed, cg.time, -1, blendTime);
		trap->G2API_SetBoneAnim(cent->ghoul2, 0, "face", firstFrame, lastFrame, animFlags, animSpeed,
			cg.time, -1, blendTime);
	}
}

/*
===============
CG_BreathPuffs
===============
Description: Makes the player appear to have breath puffs (from the cold).
Added 11/06/02 by Aurelio Reis.
Ported to MP 01/14/2019
*/
//extern vmCvar_t	cg_drawBreath;
static void CG_BreathPuffs( centity_t *cent, vec3_t angles, vec3_t origin )
{
	clientInfo_t *ci = &cgs.clientinfo[cent->currentState.number];

	/*	cg_drawBreath.integer	== 0 - Don't draw at all.
								== 1 - Draw both (but bubbles only when under water).
								== 2 - Draw only cold breath.
								== 3 - Draw only under water bubbles (when under water)	*/

	if ( !cg.snap || !ci || (cent->currentState.eFlags & EF_DEAD) )
	{
		return;
	}

	if (cent->breathPuffTime > cg.time) {
		return;
	}

	//Update these here incase we don't have a head_front bolt.
	// TODO: It'd be nice if they breath faster when they're more damaged or when running...
	if (trap->S_GetVoiceVolume(cent->currentState.number) > 0)
	{//make breath when talking
		cent->breathPuffTime = cg.time + 300; // every 200 ms
		cent->breathTime = cg.time + 150;
	}
	else
	{
		cent->breathPuffTime = cg.time + 3000; // every 3 seconds.
		cent->breathTime = cg.time + 1500;
	}

	if (cg_stylePlayer.integer & JAPRO_STYLE_DISABLEBREATHING)
		return;

	if (cent->currentState.clientNum == cg.predictedPlayerState.clientNum && !cg.renderingThirdPerson) {
		return;
	}

	// Get the head-front bolt/tag.
	int bolt = trap->G2API_AddBolt( cent->ghoul2, 0, "*head_front" );
	if ( bolt == -1 )
	{
		return;
	}

	vec3_t vEffectOrigin;
	mdxaBone_t	boltMatrix;
	trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt, &boltMatrix, angles, origin, cg.time, cgs.gameModels, cent->modelScale );
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, vEffectOrigin);

	int contents = cg.refdef.viewContents;
	if ( contents & ( CONTENTS_SLIME | CONTENTS_LAVA ) )	// If they're submerged in something bad, leave.
	{
		return;
	}

	// Show bubbles effect if we're under water.
	//if ( (contents & CONTENTS_WATER) && ( cg_drawBreath.integer == 1 || cg_drawBreath.integer == 3 ) )
	if (contents & CONTENTS_WATER)
	{
		trap->FX_PlayBoltedEffectID(cgs.effects.waterBreath, vEffectOrigin, cent->ghoul2, bolt, cent->currentState.clientNum, 0, -1, qfalse);
	}
	// Draw cold breath effect.
	//else if ( (cg_drawBreath.integer == 1 || cg_drawBreath.integer == 2)) || cg_drawBreath.integer == -1 )
	else if (cg.coldBreathEffects)
	{
		trap->FX_PlayBoltedEffectID(cgs.effects.breath, vEffectOrigin, cent->ghoul2, bolt, cent->currentState.clientNum, 0, -1, qtrue);
	}
}

// Keep cues on the entity. A scripted double can speak independently of
// the player and a command may precede the first snapshot of a new NPC.
void CG_CampaignFace_f( void )
{
	if ( cgs.gametype != GT_SINGLE_PLAYER || trap->Cmd_Argc() != 5 )
		return;

	const int n = atoi( CG_Argv( 1 ) );
	const int eyes = atoi( CG_Argv( 2 ) );
	const int anim = atoi( CG_Argv( 3 ) );
	const int end = atoi( CG_Argv( 4 ) );
	if ( n < 0 || n >= ENTITYNUM_WORLD || eyes < CAMP_EYES_KEEP || eyes > CAMP_EYES_TIMED ||
		anim < CAMP_FACE_NORMAL || anim > FACE_FROWN )
		return;

	centity_t *cent = &cg_entities[n];
	if ( eyes != CAMP_EYES_KEEP )
	{
		cent->campaignFace.closedUntil = eyes == CAMP_EYES_CLOSE ? -1 : eyes == CAMP_EYES_TIMED ? end : 0;
		cent->campaignFace.blinkAt = cg.time + Q_irand( 3000, 5000 );
	}
	if ( anim != CAMP_FACE_KEEP )
	{
		cent->campaignFace.expression = anim == CAMP_FACE_NORMAL ? FACE_TALK0 : anim;
		cent->campaignFace.expressionUntil = anim == CAMP_FACE_NORMAL ? 0 : end;
		cent->campaignFace.idleAt = cg.time + Q_irand( 6000, 10000 );
	}
	if ( cg_debugAnim.integer == -2 )
		Com_Printf( "CAMPFACECUE %d actor=%d eyes=%d anim=%d end=%d\n", cg.time, n, eyes, anim, end );
}

static void CG_CampaignBlink( centity_t *cent )
{
	if ( !cent->campaignFace.blinkAt )
		cent->campaignFace.blinkAt = cg.time + Q_irand( 4000, 8000 );

	int until = cent->campaignFace.closedUntil;
	if ( until > 0 && until <= cg.time )
	{
		cent->campaignFace.closedUntil = until = 0;
		cent->campaignFace.blinkAt = cg.time + Q_irand( 4000, 8000 );
	}

	qboolean close = until != 0;
	if ( !close && cg.time >= cent->campaignFace.blinkAt )
	{
		close = qtrue;
		// Natural blinks can wink outside a cutscene. A forced close never does.
		CG_G2SetHeadBlink( cent, qtrue );
		cent->campaignFace.closedUntil = cg.time + 300;
	}
	else if ( close != cent->campaignFace.closed )
		CG_G2SetHeadBlink( cent, close );

	if ( close != cent->campaignFace.closed && cg_debugAnim.integer == -2 )
		Com_Printf( "CAMPEYES %d actor=%d closed=%d\n", cg.time, cent->currentState.number, close );
	cent->campaignFace.closed = close;
}

static qboolean CG_CampaignHeadAnim( centity_t *cent )
{
	const int n = cent->currentState.number;
	const int voice = trap->S_GetVoiceVolume( n );
	int anim = -1;
	if ( cent->currentState.eFlags & EF_DEAD )
		anim = FACE_DEAD;
	else
	{
		CG_CampaignBlink( cent );
		if ( voice == -1 || (voice >= 1 && voice <= 4) )
		{
			// A quiet sample in an active voice channel is different from
			// no voice channel. SP explicitly closes the mouth on that sample.
			anim = voice == -1 ? FACE_TALK0 : FACE_TALK1 + voice - 1;
			cent->campaignFace.expressionUntil = 0;
			cent->campaignFace.idleAt = cg.time + Q_irand( 2000, 7000 );
		}
		else if ( cent->campaignFace.expressionUntil > cg.time )
			anim = cent->campaignFace.expression;
		else if ( !cent->campaignFace.idleAt || cent->campaignFace.expressionUntil )
		{
			cent->campaignFace.expressionUntil = 0;
			cent->campaignFace.idleAt = cg.time + Q_irand( 7000, 10000 );
		}
		else if ( cg.time >= cent->campaignFace.idleAt )
		{
			cent->campaignFace.expression = anim = FACE_ALERT + Q_irand( 0, 2 );
			cent->campaignFace.expressionUntil = cg.time + 2000;
		}
	}

	if ( anim >= 0 )
		CG_G2SetHeadAnim( cent, anim );
	if ( cg_debugAnim.integer == -2 && (cent->campaignFace.traceVoice != voice ||
		cent->campaignFace.traceAnim != anim + 1) )
	{
		if ( voice > 0 )
			Com_Printf( "CAMPVOICE %d actor=%d volume=%d\n", cg.time, n, voice );
		if ( anim >= 0 )
		{
			int start = -1, end = -1, flags = 0;
			float frame = -1, speed = 0;
			const qboolean read = trap->G2API_GetBoneAnim( cent->ghoul2, "face", cg.time,
				&frame, &start, &end, &flags, &speed, cgs.gameModels, 0 );
			Com_Printf( "CAMPFACE %d actor=%d voice=%d anim=%s read=%d first=%d end=%d frame=%.2f speed=%.3f\n",
				cg.time, n, voice, BG_AnimNameOf( cent->localAnimIndex, anim ), read, start, end, frame, speed );
		}
		else
			Com_Printf( "CAMPFACEIDLE %d actor=%d\n", cg.time, n );
		cent->campaignFace.traceVoice = voice;
		cent->campaignFace.traceAnim = anim + 1;
	}
	return anim >= 0;
}

qboolean CG_G2PlayerHeadAnims( centity_t *cent )
{
	clientInfo_t *ci = NULL;
	int anim = -1;
	int voiceVolume = 0;

	if ( CG_CampaignHumanoid( cent ) )
		return cent->noFace ? qfalse : CG_CampaignHeadAnim( cent );

	if ( cent->localAnimIndex > 1 )
	{
		return qfalse;
	}

	if (cent->noFace)
	{	// i don't have a face
		return qfalse;
	}

	if (cent->currentState.number < MAX_CLIENTS)
	{
		ci = &cgs.clientinfo[cent->currentState.number];
	}
	else
	{
		ci = cent->npcClient;
	}

	if (!ci)
	{
		return qfalse;
	}

	if ( cent->currentState.eFlags & EF_DEAD )
	{//Dead people close their eyes and don't make faces!
		anim = FACE_DEAD;
		ci->facial_blink = -1;
	}
	else
	{
		if (!ci->facial_blink)
		{	// set the timers
			ci->facial_blink = cg.time + flrand(4000.0, 8000.0);
			ci->facial_frown = cg.time + flrand(6000.0, 10000.0);
			ci->facial_aux = cg.time + flrand(6000.0, 10000.0);
		}

		//are we blinking?
		if (ci->facial_blink < 0)
		{	// yes, check if we are we done blinking ?
			if (-(ci->facial_blink) < cg.time)
			{	// yes, so reset blink timer
				ci->facial_blink = cg.time + flrand(4000.0, 8000.0);
				CG_G2SetHeadBlink( cent, qfalse );	//stop the blink
			}
		}
		else // no we aren't blinking
		{
			if (ci->facial_blink < cg.time)// but should we start ?
			{
				CG_G2SetHeadBlink( cent, qtrue );
				if (ci->facial_blink == 1)
				{//requested to stay shut by SET_FACEEYESCLOSED
					ci->facial_blink = -(cg.time + 99999999.0f);// set blink timer
				}
				else
				{
					ci->facial_blink = -(cg.time + 300.0f);// set blink timer
				}
			}
		}

		voiceVolume = trap->S_GetVoiceVolume(cent->currentState.number);

		if (voiceVolume > 0)	// if we aren't talking, then it will be 0, -1 for talking but paused
		{
			anim = FACE_TALK1 + voiceVolume -1;
		}
		else if (voiceVolume == 0)	//don't do aux if in a slient part of speech
		{//not talking
			if (ci->facial_aux < 0)	// are we auxing ?
			{	//yes
				if (-(ci->facial_aux) < cg.time)// are we done auxing ?
				{	// yes, reset aux timer
					ci->facial_aux = cg.time + flrand(7000.0, 10000.0);
				}
				else
				{	// not yet, so choose aux
					anim = FACE_ALERT;
				}
			}
			else // no we aren't auxing
			{	// but should we start ?
				if (ci->facial_aux < cg.time)
				{//yes
					anim = FACE_ALERT;
					// set aux timer
					ci->facial_aux = -(cg.time + 2000.0);
				}
			}

			if (anim != -1)	//we we are auxing, see if we should override with a frown
			{
				if (ci->facial_frown < 0)// are we frowning ?
				{	// yes,
					if (-(ci->facial_frown) < cg.time)//are we done frowning ?
					{	// yes, reset frown timer
						ci->facial_frown = cg.time + flrand(7000.0, 10000.0);
					}
					else
					{	// not yet, so choose frown
						anim = FACE_FROWN;
					}
				}
				else// no we aren't frowning
				{	// but should we start ?
					if (ci->facial_frown < cg.time)
					{
						anim = FACE_FROWN;
						// set frown timer
						ci->facial_frown = -(cg.time + 2000.0);
					}
				}
			}

		}//talking
	}//dead
	if (anim != -1)
	{
		CG_G2SetHeadAnim( cent, anim );
		return qtrue;
	}
	return qfalse;
}

extern int cgFPLSState;
// SP stores the animated eye point and facing from the last rendered pose.
// Seated clips can move a head a long way from its entity origin.
static void CG_CampaignSampleEyes( centity_t *cent, const vec3_t angles, clientInfo_t *ci )
{
	mdxaBone_t matrix;
	vec3_t forward;
	if ( !cent->ghoul2 )
		return;
	if ( cent->campaignFace.eyeModel != cent->ghoul2 )
	{
		cent->campaignFace.eyeModel = cent->ghoul2;
		cent->campaignFace.traceFeetReady = qfalse;
		cent->campaignFace.eyeBolt = trap->G2API_AddBolt( cent->ghoul2, 0, "*head_eyes" );
		cent->campaignFace.eyeTime = 0;
	}
	if ( cent->campaignFace.eyeBolt < 0 ||
		!trap->G2API_GetBoltMatrix( cent->ghoul2, 0, cent->campaignFace.eyeBolt, &matrix, angles,
			cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) )
		return;

	BG_GiveMeVectorFromMatrix( &matrix, ORIGIN, cent->campaignFace.eyePoint );
	// MP's GetBoltMatrix rotates the first two axes for legacy users:
	// its +X column is the -Y column read by SP at *head_eyes.
	BG_GiveMeVectorFromMatrix( &matrix, POSITIVE_X, forward );
	vectoangles( forward, cent->campaignFace.eyeAngles );
	cent->campaignFace.eyeTime = cg.time;

	if ( cg_debugAnim.integer == -2 && cent->currentState.eType == ET_NPC && ci &&
		(cent->campaignFace.nextPoseTrace <= cg.time || cent->campaignFace.nextPoseTrace > cg.time + 100) )
	{
		vec3_t hand = { 0 };
		cent->campaignFace.nextPoseTrace = cg.time + 100;
		if ( CG_CampaignCameraOn() && BG_CinematicAnim( cent->localAnimIndex, cent->currentState.legsAnim ) )
		{
			// Foot bolts are animation markers, not soles. Sample the floor at
			// each animated foot, which can move far from a stationary hull.
			if ( !cent->campaignFace.traceFeetReady )
			{
				cent->campaignFace.traceFeet[0] = trap->G2API_AddBolt( cent->ghoul2, 0, "*l_leg_foot" );
				cent->campaignFace.traceFeet[1] = trap->G2API_AddBolt( cent->ghoul2, 0, "*r_leg_foot" );
				cent->campaignFace.traceFeetReady = qtrue;
			}
			for ( int i = 0; i < 2; i++ )
			{
				const int bolt = cent->campaignFace.traceFeet[i];
				if ( bolt < 0 || !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt, &matrix,
					angles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) )
					continue;
				trace_t tr;
				vec3_t start, end;
				BG_GiveMeVectorFromMatrix( &matrix, ORIGIN, start );
				VectorCopy( start, end );
				start[2] += 16;
				end[2] -= 64;
				CG_Trace( &tr, start, NULL, NULL, end, cent->currentState.number, MASK_SOLID );
				if ( !tr.startsolid && tr.fraction < 1 )
					Com_Printf( "CAMPFEET %d actor=%d side=%c root=%.2f mark=%.2f hull=%.2f bolt=%.2f floor=%.2f\n",
						cg.time, cent->currentState.number, i ? 'R' : 'L', cent->lerpOrigin[2],
						cent->currentState.origin[2], cent->currentState.pos.trBase[2], start[2] - 16, tr.endpos[2] );
			}
		}
		if ( ci->bolt_rhand >= 0 && trap->G2API_GetBoltMatrix( cent->ghoul2, 0, ci->bolt_rhand, &matrix,
			angles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) )
			BG_GiveMeVectorFromMatrix( &matrix, ORIGIN, hand );
		const float *eye = cent->campaignFace.eyePoint;
		Com_Printf( "CAMPPOSE %d %d eyes=%.2f,%.2f,%.2f yaw=%.2f pitch=%.2f hand=%.2f,%.2f,%.2f\n",
			cg.time, cent->currentState.number, eye[0], eye[1], eye[2],
			AngleNormalize180( cent->campaignFace.eyeAngles[YAW] ),
			AngleNormalize180( cent->campaignFace.eyeAngles[PITCH] ), hand[0], hand[1], hand[2] );
	}
}

static qboolean CG_CampaignHasEyes( const centity_t *cent )
{
	return cent->currentValid && cent->campaignFace.eyeTime > 0 &&
		cent->campaignFace.eyeTime <= cg.time && cg.time - cent->campaignFace.eyeTime < 250 &&
		cent->ghoul2 && cent->ghoul2 == cent->campaignFace.eyeModel;
}

static void CG_CampaignLook( centity_t *cent, clientInfo_t *ci, vec3_t lookAngles )
{
	const int target = cent->currentState.lookTarget;
	const int voice = trap->S_GetVoiceVolume( cent->currentState.number );
	const int rise = voice - cent->campaignFace.lastVolume;
	cent->campaignFace.lastVolume = voice;
	VectorCopy( cent->lerpAngles, lookAngles );

	// On the first draw the authored origin may be far from the animated head.
	// Let the pose supply an eye transform before steering a cinematic double.
	if ( cent->currentState.eType == ET_NPC && !CG_CampaignHasEyes( cent ) &&
		(cent->campaignFace.eyeModel != cent->ghoul2 || cent->campaignFace.eyeBolt >= 0) )
	{
		cent->pe.legs.yawAngle = cent->lerpAngles[YAW];
		VectorClear( ci->lastHeadAngles );
		ci->lookTime = 0;
		return;
	}
	if ( cent->currentState.hasLookTarget && (unsigned)target < ENTITYNUM_WORLD &&
		target != cent->currentState.number && cg_entities[target].currentValid )
	{
		const centity_t *other = &cg_entities[target];
		const qboolean eyes = CG_CampaignHasEyes( cent );
		const float *from = eyes ? cent->campaignFace.eyePoint : cent->lerpOrigin;
		const float *to = CG_CampaignHasEyes( other ) ? other->campaignFace.eyePoint : other->lerpOrigin;
		vec3_t dir, aim, delta;
		VectorSubtract( to, from, dir );
		if ( VectorLengthSquared( dir ) > 0.001f )
		{
			vectoangles( dir, aim );
			// BG_G2PlayerAngles subtracts body angles. Supply the angular
			// error relative to the animated eyes in that coordinate system.
			AnglesSubtract( aim, eyes ? cent->campaignFace.eyeAngles : cent->lerpAngles, delta );
			VectorAdd( cent->lerpAngles, delta, lookAngles );
			ci->lookTime = cg.time + 1000;
		}
	}

	// Match SP's speech emphasis, with a bounded step after a stalled frame.
	if ( !voice )
		VectorClear( cent->campaignFace.targetBob );
	else if ( rise > 2 )
	{
		for ( int i = 0; i < 3; ++i )
			cent->campaignFace.targetBob[i] = Com_Clamp( -7, 7,
				cent->campaignFace.targetBob[i] + Q_flrand( -rise, rise ) );
	}
	if ( voice || VectorLengthSquared( cent->campaignFace.bob ) >= 1.0f )
	{
		const float step = Com_Clamp( 0, 1, cg.frametime / 150.0f );
		for ( int i = 0; i < 3; ++i )
		{
			cent->campaignFace.bob[i] += (cent->campaignFace.targetBob[i] - cent->campaignFace.bob[i]) * step;
			lookAngles[i] = AngleNormalize180( lookAngles[i] + cent->campaignFace.bob[i] );
		}
		ci->lookTime = cg.time + 1000;
	}
}

static void CG_G2PlayerAngles( centity_t *cent, matrix3_t legs, vec3_t legsAngles)
{
	clientInfo_t *ci;

	//rww - now do ragdoll stuff
	if ((cent->currentState.eFlags & EF_DEAD) || (cent->currentState.eFlags & EF_RAG))
	{
		vec3_t forcedAngles;

		VectorClear(forcedAngles);
		forcedAngles[YAW] = cent->lerpAngles[YAW];

		if (CG_RagDoll(cent, forcedAngles))
		{ //if we managed to go into the rag state, give our ent axis the forced angles and return.
			AnglesToAxis( forcedAngles, legs );
			VectorCopy(forcedAngles, legsAngles);
			return;
		}
	}
	else if (cent->isRagging)
	{
		cent->isRagging = qfalse;
		trap->G2API_SetRagDoll(cent->ghoul2, NULL); //calling with null parms resets to no ragdoll.
	}

	if (cent->currentState.eType == ET_NPC)
	{
		ci = cent->npcClient;
		assert(ci);
	}
	else
	{
		ci = &cgs.clientinfo[cent->currentState.number];
	}

	//rww - Quite possibly the most arguments for a function ever.
	const qboolean sceneActor = CG_CampaignActor( cent );
	if ( cent->localAnimIndex <= 1 || sceneActor )
	{
		vec3_t lookAngles;
		entityState_t *emplaced = NULL;

		// ICARUS SET_LOOK_TARGET drives the scene even if ambient head turns are disabled.
		const int torso = cent->currentState.torsoAnim;
		const qboolean idle = torso == BOTH_STAND1IDLE1 || torso == BOTH_STAND2IDLE1 ||
			torso == BOTH_STAND2IDLE2 || torso == BOTH_STAND3IDLE1 ||
			torso == BOTH_STAND5IDLE1 || torso == BOTH_STAND9IDLE1;
		const qboolean hasTarget = cent->currentState.hasLookTarget &&
			(unsigned)cent->currentState.lookTarget < MAX_GENTITIES;
		if ( sceneActor )
			CG_CampaignLook( cent, ci, lookAngles );
		else if ( hasTarget && cg_headTurn.integer && !idle &&
			!( cg.snap->ps.duelInProgress && cent->currentState.clientNum == cg.snap->ps.clientNum &&
			   cent->currentState.lookTarget != cg.snap->ps.duelIndex ) )
		{
			VectorSubtract(cg_entities[cent->currentState.lookTarget].lerpOrigin, cent->lerpOrigin, lookAngles);
			vectoangles(lookAngles, lookAngles);
			ci->lookTime = cg.time + cg_headTurn.integer * 1000;
		}
		else
		{
			VectorCopy(cent->lerpAngles, lookAngles);
		}

		if (!(cg_stylePlayer.integer & JAPRO_STYLE_DISABLEBREATHING) && cent->currentState.eType == ET_PLAYER && !(cent->currentState.eFlags & EF_DEAD) && !cent->currentState.otherEntityNum2)
		{
			CG_BreathPuffs(cent, cent->lerpAngles, cent->currentState.origin);

			if (cent->currentState.torsoAnim < BOTH_ATTACK1 || cent->currentState.torsoAnim > BOTH_ROLL_STAB ||
				(cent->currentState.torsoAnim >= BOTH_SABERFAST_STANCE && cent->currentState.torsoAnim <= BOTH_SABERSTAFF_STANCE))
			{ //not attacking
				if (cent->breathTime - cg.time < 0)
					cent->lerpAngles[PITCH] += (float)(cent->breathTime - cg.time) * 0.0025f;
				else
					cent->lerpAngles[PITCH] -= (float)(cent->breathTime - cg.time) * 0.0025f;
			}
		}

	    if ( !sceneActor && !(cgFPLSState && cent->currentState.clientNum == cg.predictedPlayerState.clientNum) )
			lookAngles[PITCH] = 0;

		if (cent->currentState.otherEntityNum2)
		{
			emplaced = &cg_entities[cent->currentState.otherEntityNum2].currentState;
		}

		BG_G2HipsOf(cent->localAnimIndex > 0 ? BG_RootMotion_AnimSet(cent->localAnimIndex)
			: cent->currentState.number < MAX_CLIENTS ? BG_RootMotion_ClientSet(cent->currentState.number, ci->rotsModel) : NULL);
		BG_G2PlayerAngles(cent->ghoul2, ci->bolt_motion, &cent->currentState, cg.time,
			cent->lerpOrigin, cent->lerpAngles, legs, legsAngles, &cent->pe.torso.yawing, &cent->pe.torso.pitching,
			&cent->pe.legs.yawing, &cent->pe.torso.yawAngle, &cent->pe.torso.pitchAngle, &cent->pe.legs.yawAngle,
			cg.frametime, cent->turAngles, cent->modelScale, ci->legsAnim, ci->torsoAnim, &ci->corrTime,
			lookAngles, ci->lastHeadAngles, ci->lookTime, emplaced, &ci->superSmoothTime);

		if ( sceneActor && cg_debugAnim.integer == -2 && cent->currentState.eType == ET_NPC )
		{
			static int nextLook[MAX_GENTITIES];
			const int n = cent->currentState.number;
			if ( nextLook[n] <= cg.time || nextLook[n] > cg.time + 250 )
			{
				nextLook[n] = cg.time + 250;
				Com_Printf( "CAMPLOOK %d %d target=%d yaw=%.1f pitch=%.1f\n", cg.time, n,
					cent->currentState.hasLookTarget ? (int)cent->currentState.lookTarget : -1,
					ci->lastHeadAngles[YAW], ci->lastHeadAngles[PITCH] );
			}
		}

		if (cent->currentState.heldByClient && cent->currentState.heldByClient <= MAX_CLIENTS)
		{ //then put our arm in this client's hand
			//is index+1 because index 0 is valid.
			int heldByIndex = cent->currentState.heldByClient-1;
			centity_t *other = &cg_entities[heldByIndex];

			if (other && other->ghoul2 && ci->bolt_lhand)
			{
				mdxaBone_t boltMatrix;
				vec3_t boltOrg;

				trap->G2API_GetBoltMatrix(other->ghoul2, 0, ci->bolt_lhand, &boltMatrix, other->turAngles, other->lerpOrigin, cg.time, cgs.gameModels, other->modelScale);
				BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltOrg);

				BG_IK_MoveArm(cent->ghoul2, ci->bolt_lhand, cg.time, &cent->currentState,
					cent->currentState.torsoAnim/*BOTH_DEAD1*/, boltOrg, &cent->ikStatus, cent->lerpOrigin, cent->lerpAngles, cent->modelScale, 500, qfalse);
			}
		}
		else if (cent->ikStatus)
		{ //make sure we aren't IKing if we don't have anyone to hold onto us.
			BG_IK_MoveArm(cent->ghoul2, ci->bolt_lhand, cg.time, &cent->currentState,
				cent->currentState.torsoAnim/*BOTH_DEAD1*/, vec3_origin, &cent->ikStatus, cent->lerpOrigin, cent->lerpAngles, cent->modelScale, 500, qtrue);
		}
	}
	else if ( cent->m_pVehicle && cent->m_pVehicle->m_pVehicleInfo->type == VH_WALKER )
	{
		vec3_t lookAngles;

		VectorCopy(cent->lerpAngles, legsAngles);
		legsAngles[PITCH] = 0;
		AnglesToAxis( legsAngles, legs );

		VectorCopy(cent->lerpAngles, lookAngles);
		lookAngles[YAW] = lookAngles[ROLL] = 0;

		BG_G2ATSTAngles( cent->ghoul2, cg.time, lookAngles );
	}
	else
	{
		if (cent->currentState.eType == ET_NPC &&
			cent->currentState.NPC_class == CLASS_VEHICLE &&
			cent->m_pVehicle &&
			cent->m_pVehicle->m_pVehicleInfo->type == VH_FIGHTER)
		{ //fighters actually want to take pitch and roll into account for the axial angles
			VectorCopy(cent->lerpAngles, legsAngles);
			AnglesToAxis( legsAngles, legs );
		}
		else if (cent->currentState.eType == ET_NPC &&
			cent->currentState.m_iVehicleNum &&
			cent->currentState.NPC_class != CLASS_VEHICLE )
		{ //an NPC bolted to a vehicle should use the full angles
			VectorCopy(cent->lerpAngles, legsAngles);
			AnglesToAxis( legsAngles, legs );
		}
		else
		{
			vec3_t nhAngles;

			if (cent->currentState.eType == ET_NPC &&
				cent->currentState.NPC_class == CLASS_VEHICLE &&
				cent->m_pVehicle &&
				cent->m_pVehicle->m_pVehicleInfo->type == VH_SPEEDER)
			{ //yeah, a hack, sorry.
				VectorSet(nhAngles, 0, cent->lerpAngles[YAW], cent->lerpAngles[ROLL]);
			}
			else
			{
				VectorSet(nhAngles, 0, CG_PoseLegsYaw( cent ), 0);	// NicJK: its legs' own heading (they step round)
			}
			AnglesToAxis( nhAngles, legs );
			// NicJK: the angles it is drawn with, for everything placed by its bolts - its saber blades above all (they
			// were left unset here: CG_Player's rootAngles was whatever its stack held, and a SWTOR player's blade came
			// out of its hilt turned that far)
			VectorCopy( nhAngles, legsAngles );
			// ... and the ones the force effects read (BG_G2PlayerAngles sets them for the game's own skeleton): bolts
			// asked for with turAngles - the hand that grips, pushes, casts lightning or drains - as it is drawn, and
			// the torso's aim the way it looks (the lightning, the drain go there). Left stale, the effects stood
			// behind or beside the body and the lightning kept one heading.
			VectorCopy( nhAngles, cent->turAngles );
			cent->pe.legs.yawAngle = nhAngles[YAW];
			cent->pe.torso.yawAngle = cent->lerpAngles[YAW];
			cent->pe.torso.pitchAngle = cent->lerpAngles[PITCH];
		}
	}

	//See if we have any bone angles sent from the server
	CG_G2ServerBoneAngles(cent);
}
//==========================================================================

/*
===============
CG_TrailItem
===============
*/
#if 0
static void CG_TrailItem( centity_t *cent, qhandle_t hModel ) {
	refEntity_t		ent;
	vec3_t			angles;
	matrix3_t		axis;

	VectorCopy( cent->lerpAngles, angles );
	angles[PITCH] = 0;
	angles[ROLL] = 0;
	AnglesToAxis( angles, axis );

	memset( &ent, 0, sizeof( ent ) );
	VectorMA( cent->lerpOrigin, -16, axis[0], ent.origin );
	ent.origin[2] += 16;
	angles[YAW] += 90;
	AnglesToAxis( angles, ent.axis );

	ent.hModel = hModel;
	trap->R_AddRefEntityToScene( &ent );
}
#endif

/*
===============
CG_PlayerFlag
===============
*/
static void CG_PlayerFlag( centity_t *cent, qhandle_t hModel ) {
	refEntity_t		ent;
	vec3_t			angles;
	matrix3_t		axis;
	vec3_t			boltOrg, tAng, getAng, right;
	mdxaBone_t		boltMatrix;
	clientInfo_t	*ci;

	if (cent->currentState.number == cg.snap->ps.clientNum &&
		!cg.renderingThirdPerson)
	{
		return;
	}

	if (!cent->ghoul2)
	{
		return;
	}

	if (cent->currentState.eType == ET_NPC)
	{
		ci = cent->npcClient;
		assert(ci);
	}
	else
	{
		ci = &cgs.clientinfo[cent->currentState.number];
	}

	VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_llumbar, &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltOrg);

	BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_X, tAng);
	vectoangles(tAng, tAng);

	VectorCopy(cent->lerpAngles, angles);

	boltOrg[2] -= 12;
	VectorSet(getAng, 0, cent->lerpAngles[1], 0);
	AngleVectors(getAng, 0, right, 0);
	boltOrg[0] += right[0]*8;
	boltOrg[1] += right[1]*8;
	boltOrg[2] += right[2]*8;

	angles[PITCH] = -cent->lerpAngles[PITCH]/2-30;
	angles[YAW] = tAng[YAW]+270;

	AnglesToAxis(angles, axis);

	memset( &ent, 0, sizeof( ent ) );
	VectorMA( boltOrg, 24, axis[0], ent.origin );

	angles[ROLL] += 20;
	AnglesToAxis( angles, ent.axis );

	ent.hModel = hModel;

	ent.modelScale[0] = 0.5;
	ent.modelScale[1] = 0.5;
	ent.modelScale[2] = 0.5;
	ScaleModelAxis(&ent);

	if (cent->currentState.number == cg.snap->ps.clientNum && cg_thirdPersonFlagAlpha.integer != 1)
	{ //If we're the current client (in third person), render the flag on our back transparently
		ent.renderfx |= RF_FORCE_ENT_ALPHA;
		ent.shaderRGBA[3] = cg_thirdPersonFlagAlpha.value*255;//JAPRO - Clientside - Transparant Flag option
	}

	//FIXME: Not doing this at the moment because sorting totally messes up

	trap->R_AddRefEntityToScene( &ent );
}


/*
===============
CG_PlayerPowerups
===============
*/
static void CG_PlayerPowerups( centity_t *cent, refEntity_t *torso ) {
	int		powerups;

	powerups = cent->currentState.powerups;
	if ( !powerups ) {
		return;
	}

	// quad gives a dlight
	if ( powerups & ( 1 << PW_QUAD ) )
		trap->R_AddLightToScene( cent->lerpOrigin, 200 + (rand()&31), 0.2f, 0.2f, 1 );

	if (cent->currentState.eType == ET_NPC)
		assert(cent->npcClient);

	// redflag
	if ( powerups & ( 1 << PW_REDFLAG ) ) {
		CG_PlayerFlag( cent, cgs.media.redFlagModel );
		trap->R_AddLightToScene( cent->lerpOrigin, 200 + (rand()&31), 1.0, 0.2f, 0.2f );
	}

	// blueflag
	if ( powerups & ( 1 << PW_BLUEFLAG ) ) {
		CG_PlayerFlag( cent, cgs.media.blueFlagModel );
		trap->R_AddLightToScene( cent->lerpOrigin, 200 + (rand()&31), 0.2f, 0.2f, 1.0 );
	}

	// neutralflag
	if ( powerups & ( 1 << PW_NEUTRALFLAG ) ) {
		if ( cgs.media.neutralFlagModel ) {
			CG_PlayerFlag( cent, cgs.media.neutralFlagModel );//loda
		}
		trap->R_AddLightToScene( cent->lerpOrigin, 200 + (rand()&31), 0.2, 1.0f, 0.2f );
	}

	// haste leaves smoke trails
	/*
	if ( powerups & ( 1 << PW_HASTE ) ) {
		CG_HasteTrail( cent );
	}
	*/
}


/*
===============
CG_PlayerFloatSprite

Float a sprite over the player's head
===============
*/
static void CG_PlayerFloatSprite( centity_t *cent, qhandle_t shader ) {
	int				rf;
	refEntity_t		ent;

	if ( cent->currentState.number == cg.snap->ps.clientNum && !cg.renderingThirdPerson ) {
		rf = RF_THIRD_PERSON;		// only show in mirrors
	} else {
		rf = 0;
	}

	memset( &ent, 0, sizeof( ent ) );
	VectorCopy( cent->lerpOrigin, ent.origin );
	ent.origin[2] += 48;
	ent.reType = RT_SPRITE;
	ent.customShader = shader;
	ent.radius = 10;
	ent.renderfx = rf;
	ent.shaderRGBA[0] = 255;
	ent.shaderRGBA[1] = 255;
	ent.shaderRGBA[2] = 255;
	ent.shaderRGBA[3] = 255;
	trap->R_AddRefEntityToScene( &ent );
}



/*
===============
CG_PlayerFloatSprite

Same as above but allows custom RGBA values
===============
*/
#if 0
static void CG_PlayerFloatSpriteRGBA( centity_t *cent, qhandle_t shader, vec4_t rgba ) {
	int				rf;
	refEntity_t		ent;

	if ( cent->currentState.number == cg.snap->ps.clientNum && !cg.renderingThirdPerson ) {
		rf = RF_THIRD_PERSON;		// only show in mirrors
	} else {
		rf = 0;
	}

	memset( &ent, 0, sizeof( ent ) );
	VectorCopy( cent->lerpOrigin, ent.origin );
	ent.origin[2] += 48;
	ent.reType = RT_SPRITE;
	ent.customShader = shader;
	ent.radius = 10;
	ent.renderfx = rf;
	ent.shaderRGBA[0] = rgba[0];
	ent.shaderRGBA[1] = rgba[1];
	ent.shaderRGBA[2] = rgba[2];
	ent.shaderRGBA[3] = rgba[3];
	trap->R_AddRefEntityToScene( &ent );
}
#endif


/*
===============
CG_PlayerSprites

Float sprites over the player's head
===============
*/
static void CG_PlayerSprites( centity_t *cent ) {
//	int		team;

	if (cg.snap &&
		CG_IsMindTricked(cent->currentState.trickedentindex,
		cent->currentState.trickedentindex2,
		cent->currentState.trickedentindex3,
		cent->currentState.trickedentindex4,
		cg.snap->ps.clientNum))
	{
		return; //this entity is mind-tricking the current client, so don't render it
	}

	if ( cent->currentState.eFlags & EF_CONNECTION ) {
		CG_PlayerFloatSprite( cent, cgs.media.connectionShader );
		return;
	}

	if (cent->vChatTime > cg.time)
	{
		CG_PlayerFloatSprite( cent, cgs.media.vchatShader );
	}
	else if ( cgs.gametype != GT_SINGLE_PLAYER && cent->currentState.eType != ET_NPC &&
		(cent->currentState.eFlags & EF_TALK) )
	{
		CG_PlayerFloatSprite( cent, cgs.media.balloonShader );
		return;
	}
}

/*
===============
CG_PlayerShadow

Returns the Z component of the surface being shadowed

  should it return a full plane instead of a Z?
===============
*/
#define	SHADOW_DISTANCE		512
static qboolean CG_PlayerShadow( centity_t *cent, float *shadowPlane ) {
	vec3_t		end, mins = {-15, -15, 0}, maxs = {15, 15, 2};
	trace_t		trace;
	float		alpha;
	float		radius = 24.0f;

	*shadowPlane = 0;

	if ( cg_shadows.integer == 0 ) {
		return qfalse;
	}

	// no shadows when cloaked
	if ( cent->currentState.powerups & ( 1 << PW_CLOAKED ))
	{
		return qfalse;
	}

	if (cent->currentState.eFlags & EF_DEAD)
	{
		return qfalse;
	}

	if (CG_IsMindTricked(cent->currentState.trickedentindex,
		cent->currentState.trickedentindex2,
		cent->currentState.trickedentindex3,
		cent->currentState.trickedentindex4,
		cg.snap->ps.clientNum))
	{
		return qfalse; //this entity is mind-tricking the current client, so don't render it
	}

	if ( cg_shadows.integer == 1 )
	{//dropshadow
		if (cent->currentState.m_iVehicleNum &&
			cent->currentState.NPC_class != CLASS_VEHICLE )
		{//riding a vehicle, no dropshadow
			return qfalse;
		}
	}
	// send a trace down from the player to the ground
	VectorCopy( cent->lerpOrigin, end );
	if (cg_shadows.integer == 2)
	{ //stencil
		end[2] -= 4096.0f;

		trap->CM_Trace( &trace, cent->lerpOrigin, end, mins, maxs, 0, MASK_PLAYERSOLID, 0 );

		if ( trace.fraction == 1.0 || trace.startsolid || trace.allsolid )
		{
			trace.endpos[2] = cent->lerpOrigin[2]-25.0f;
		}
	}
	else
	{
		end[2] -= SHADOW_DISTANCE;

		trap->CM_Trace( &trace, cent->lerpOrigin, end, mins, maxs, 0, MASK_PLAYERSOLID, 0 );

		// no shadow if too high
		if ( trace.fraction == 1.0 || trace.startsolid || trace.allsolid ) {
			return qfalse;
		}
	}

	if (cg_shadows.integer == 2)
	{ //stencil shadows need plane to be on ground
		*shadowPlane = trace.endpos[2];
	}
	else
	{
		*shadowPlane = trace.endpos[2] + 1;
	}

	if ( cg_shadows.integer != 1 ) {	// no mark for stencil or projection shadows
		return qtrue;
	}

	// fade the shadow out with height
	alpha = 1.0 - trace.fraction;

	// bk0101022 - hack / FPE - bogus planes?
	//assert( DotProduct( trace.plane.normal, trace.plane.normal ) != 0.0f )

	// add the mark as a temporary, so it goes directly to the renderer
	// without taking a spot in the cg_marks array
	if ( cent->currentState.NPC_class == CLASS_REMOTE
		|| cent->currentState.NPC_class == CLASS_SEEKER
		|| cent->currentState.NPC_class == CLASS_MOUSE )
	{
		radius = 8.0f;
	}
	CG_ImpactMark( cgs.media.shadowMarkShader, trace.endpos, trace.plane.normal,
		cent->pe.legs.yawAngle, alpha,alpha,alpha,1, qfalse, radius, qtrue );

	return qtrue;
}


/*
===============
CG_PlayerSplash

Draw a mark at the water surface
===============
*/
static void CG_PlayerSplash( centity_t *cent ) {
	vec3_t		start, end;
	trace_t		trace;
	int			contents;
	polyVert_t	verts[4];

	if ( !cg_shadows.integer ) {
		return;
	}

	VectorCopy( cent->lerpOrigin, end );
	end[2] -= 24;

	// if the feet aren't in liquid, don't make a mark
	// this won't handle moving water brushes, but they wouldn't draw right anyway...
	contents = CG_PointContents( end, 0 );
	if ( !( contents & ( CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ) ) ) {
		return;
	}

	VectorCopy( cent->lerpOrigin, start );
	start[2] += 32;

	// if the head isn't out of liquid, don't make a mark
	contents = CG_PointContents( start, 0 );
	if ( contents & ( CONTENTS_SOLID | CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ) ) {
		return;
	}

	// trace down to find the surface
	trap->CM_Trace( &trace, start, end, NULL, NULL, 0, ( CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ), 0 );

	if ( trace.fraction == 1.0 ) {
		return;
	}

	// create a mark polygon
	VectorCopy( trace.endpos, verts[0].xyz );
	verts[0].xyz[0] -= 32;
	verts[0].xyz[1] -= 32;
	verts[0].st[0] = 0;
	verts[0].st[1] = 0;
	verts[0].modulate[0] = 255;
	verts[0].modulate[1] = 255;
	verts[0].modulate[2] = 255;
	verts[0].modulate[3] = 255;

	VectorCopy( trace.endpos, verts[1].xyz );
	verts[1].xyz[0] -= 32;
	verts[1].xyz[1] += 32;
	verts[1].st[0] = 0;
	verts[1].st[1] = 1;
	verts[1].modulate[0] = 255;
	verts[1].modulate[1] = 255;
	verts[1].modulate[2] = 255;
	verts[1].modulate[3] = 255;

	VectorCopy( trace.endpos, verts[2].xyz );
	verts[2].xyz[0] += 32;
	verts[2].xyz[1] += 32;
	verts[2].st[0] = 1;
	verts[2].st[1] = 1;
	verts[2].modulate[0] = 255;
	verts[2].modulate[1] = 255;
	verts[2].modulate[2] = 255;
	verts[2].modulate[3] = 255;

	VectorCopy( trace.endpos, verts[3].xyz );
	verts[3].xyz[0] += 32;
	verts[3].xyz[1] -= 32;
	verts[3].st[0] = 1;
	verts[3].st[1] = 0;
	verts[3].modulate[0] = 255;
	verts[3].modulate[1] = 255;
	verts[3].modulate[2] = 255;
	verts[3].modulate[3] = 255;

	trap->R_AddPolysToScene( cgs.media.wakeMarkShader, 4, verts, 1 );
}

#define REFRACT_EFFECT_DURATION		500
static void CG_ForcePushBlur( vec3_t org, centity_t *cent )
{
	if (!cent || !cg_renderToTextureFX.integer)
	{
		localEntity_t	*ex;

		ex = CG_AllocLocalEntity();
		ex->leType = LE_PUFF;
		ex->refEntity.reType = RT_SPRITE;
		ex->radius = 2.0f;
		ex->startTime = cg.time;
		ex->endTime = ex->startTime + 120;
		VectorCopy( org, ex->pos.trBase );
		ex->pos.trTime = cg.time;
		ex->pos.trType = TR_LINEAR;
		VectorScale( cg.refdef.viewaxis[1], 55, ex->pos.trDelta );

		ex->color[0] = 24;
		ex->color[1] = 32;
		ex->color[2] = 40;
		ex->refEntity.customShader = trap->R_RegisterShader( "gfx/effects/forcePush" );

		ex = CG_AllocLocalEntity();
		ex->leType = LE_PUFF;
		ex->refEntity.reType = RT_SPRITE;
		ex->refEntity.rotation = 180.0f;
		ex->radius = 2.0f;
		ex->startTime = cg.time;
		ex->endTime = ex->startTime + 120;
		VectorCopy( org, ex->pos.trBase );
		ex->pos.trTime = cg.time;
		ex->pos.trType = TR_LINEAR;
		VectorScale( cg.refdef.viewaxis[1], -55, ex->pos.trDelta );

		ex->color[0] = 24;
		ex->color[1] = 32;
		ex->color[2] = 40;
		ex->refEntity.customShader = trap->R_RegisterShader( "gfx/effects/forcePush" );
	}
	else
	{ //superkewl "refraction" (well sort of) effect -rww
		refEntity_t ent;
		vec3_t ang;
		float scale;
		float vLen;
		float alpha;
		int tDif;

		if (!cent->bodyFadeTime)
		{ //the duration for the expansion and fade
			cent->bodyFadeTime = cg.time + REFRACT_EFFECT_DURATION;
		}

		//closer tDif is to 0, the closer we are to
		//being "done"
		tDif = (cent->bodyFadeTime - cg.time);

		if ((REFRACT_EFFECT_DURATION-tDif) < 200)
		{ //stop following the hand after a little and stay in a fixed spot
			//save the initial spot of the effect
			VectorCopy(org, cent->pushEffectOrigin);
		}

		//scale from 1.0f to 0.1f then hold at 0.1 for the rest of the duration
		if (cent->currentState.powerups & (1 << PW_PULL))
		{
			scale = (float)(REFRACT_EFFECT_DURATION-tDif)*0.003f;
		}
		else
		{
			scale = (float)(tDif)*0.003f;
		}

		if (scale > 1.0f)
		{
			scale = 1.0f;
		}
		else if (scale < 0.2f)
		{
			scale = 0.2f;
		}

		//start alpha at 244, fade to 10
		alpha = (float)tDif*0.488f;

		if (alpha > 244.0f)
		{
			alpha = 244.0f;
		}
		else if (alpha < 10.0f)
		{
			alpha = 10.0f;
		}

		memset( &ent, 0, sizeof( ent ) );
		ent.shaderTime = (cent->bodyFadeTime-REFRACT_EFFECT_DURATION) / 1000.0f;

		VectorCopy( cent->pushEffectOrigin, ent.origin );

		VectorSubtract(ent.origin, cg.refdef.vieworg, ent.axis[0]);
		vLen = VectorLength(ent.axis[0]);
		if (vLen <= 0.1f)
		{	// Entity is right on vieworg.  quit.
			return;
		}

		vectoangles(ent.axis[0], ang);
		ang[ROLL] += 180.0f;
		AnglesToAxis(ang, ent.axis);

		//radius must be a power of 2, and is the actual captured texture size
		if (vLen < 128)
		{
			ent.radius = 256;
		}
		else if (vLen < 256)
		{
			ent.radius = 128;
		}
		else if (vLen < 512)
		{
			ent.radius = 64;
		}
		else
		{
			ent.radius = 32;
		}

		VectorScale(ent.axis[0], scale, ent.axis[0]);
		VectorScale(ent.axis[1], scale, ent.axis[1]);
		VectorScale(ent.axis[2], scale, ent.axis[2]);

		ent.hModel = cgs.media.halfShieldModel;
		ent.customShader = cgs.media.refractionShader; //cgs.media.cloakedShader;
		ent.nonNormalizedAxes = qtrue;

		//make it partially transparent so it blends with the background
		ent.renderfx = (RF_DISTORTION|RF_FORCE_ENT_ALPHA);
		ent.shaderRGBA[0] = 255.0f;
		ent.shaderRGBA[1] = 255.0f;
		ent.shaderRGBA[2] = 255.0f;
		ent.shaderRGBA[3] = alpha;

		trap->R_AddRefEntityToScene( &ent );
	}
}

static const char *cg_pushBoneNames[] =
{
	"cranium",
	"lower_lumbar",
	"rhand",
	"lhand",
	"ltibia",
	"rtibia",
	"lradius",
	"rradius",
	NULL
};

static void CG_ForcePushBodyBlur( centity_t *cent )
{
	vec3_t fxOrg;
	mdxaBone_t	boltMatrix;
	int bolt;
	int i;

	if (cent->localAnimIndex > 1)
	{ //Sorry, the humanoid IS IN ANOTHER CASTLE.
		return;
	}

	if (cg.snap &&
		CG_IsMindTricked(cent->currentState.trickedentindex,
		cent->currentState.trickedentindex2,
		cent->currentState.trickedentindex3,
		cent->currentState.trickedentindex4,
		cg.snap->ps.clientNum))
	{
		return; //this entity is mind-tricking the current client, so don't render it
	}

	assert(cent->ghoul2);

	for (i = 0; cg_pushBoneNames[i]; i++)
	{ //go through all the bones we want to put a blur effect on
		bolt = trap->G2API_AddBolt(cent->ghoul2, 0, cg_pushBoneNames[i]);

		if (bolt == -1)
		{
			assert(!"You've got an invalid bone/bolt name in cg_pushBoneNames");
			continue;
		}

		trap->G2API_GetBoltMatrix(cent->ghoul2, 0, bolt, &boltMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
		BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, fxOrg);

		//standard effect, don't be refractive (for now)
		CG_ForcePushBlur(fxOrg, NULL);
	}
}

static void CG_ForceGripEffect( vec3_t org )
{
	localEntity_t	*ex;
	float wv = sin( cg.time * 0.004f ) * 0.08f + 0.1f;

	ex = CG_AllocLocalEntity();
	ex->leType = LE_PUFF;
	ex->refEntity.reType = RT_SPRITE;
	ex->radius = 2.0f;
	ex->startTime = cg.time;
	ex->endTime = ex->startTime + 120;
	VectorCopy( org, ex->pos.trBase );
	ex->pos.trTime = cg.time;
	ex->pos.trType = TR_LINEAR;
	VectorScale( cg.refdef.viewaxis[1], 55, ex->pos.trDelta );

	ex->color[0] = 200+((wv*255));
	if (ex->color[0] > 255)
	{
		ex->color[0] = 255;
	}
	ex->color[1] = 0;
	ex->color[2] = 0;
	ex->refEntity.customShader = trap->R_RegisterShader( "gfx/effects/forcePush" );

	ex = CG_AllocLocalEntity();
	ex->leType = LE_PUFF;
	ex->refEntity.reType = RT_SPRITE;
	ex->refEntity.rotation = 180.0f;
	ex->radius = 2.0f;
	ex->startTime = cg.time;
	ex->endTime = ex->startTime + 120;
	VectorCopy( org, ex->pos.trBase );
	ex->pos.trTime = cg.time;
	ex->pos.trType = TR_LINEAR;
	VectorScale( cg.refdef.viewaxis[1], -55, ex->pos.trDelta );

	/*
	ex->color[0] = 200+((wv*255));
	if (ex->color[0] > 255)
	{
		ex->color[0] = 255;
	}
	*/
	ex->color[0] = 255;
	ex->color[1] = 255;
	ex->color[2] = 255;
	ex->refEntity.customShader = cgs.media.redSaberGlowShader;//trap->R_RegisterShader( "gfx/effects/forcePush" );
}


/*
===============
CG_AddRefEntityWithPowerups

Adds a piece with modifications or duplications for powerups
Also called by CG_Missile for quad rockets, but nobody can tell...
===============
*/
void CG_AddRefEntityWithPowerups( refEntity_t *ent, entityState_t *state, int team ) {

	if (CG_IsMindTricked(state->trickedentindex,
		state->trickedentindex2,
		state->trickedentindex3,
		state->trickedentindex4,
		cg.snap->ps.clientNum))
	{
		return; //this entity is mind-tricking the current client, so don't render it
	}

	trap->R_AddRefEntityToScene( ent );
}

#define MAX_SHIELD_TIME	2000.0
#define MIN_SHIELD_TIME	2000.0


void CG_PlayerShieldHit(int entitynum, vec3_t dir, int amount)
{
	centity_t *cent;
	int	time;

	if (entitynum < 0 || entitynum >= MAX_GENTITIES)
	{
		return;
	}

	cent = &cg_entities[entitynum];

	if (amount > 100)
	{
		time = cg.time + MAX_SHIELD_TIME;		// 2 sec.
	}
	else
	{
		time = cg.time + 500 + amount*15;
	}

	if (time > cent->damageTime)
	{
		cent->damageTime = time;
		VectorScale(dir, -1, dir);
		vectoangles(dir, cent->damageAngles);
	}
}


void CG_DrawPlayerShield(centity_t *cent, vec3_t origin)
{
	refEntity_t ent;
	int			alpha;
	float		scale;

	// Don't draw the shield when the player is dead.
	if (cent->currentState.eFlags & EF_DEAD)
	{
		return;
	}

	memset( &ent, 0, sizeof( ent ) );

	VectorCopy( origin, ent.origin );
	ent.origin[2] += 10.0;
	AnglesToAxis( cent->damageAngles, ent.axis );

	alpha = 255.0 * ((cent->damageTime - cg.time) / MIN_SHIELD_TIME) + Q_flrand(0.0f, 1.0f)*16;
	if (alpha>255)
		alpha=255;

	// Make it bigger, but tighter if more solid
	scale = 1.4 - ((float)alpha*(0.4/255.0));		// Range from 1.0 to 1.4
	VectorScale( ent.axis[0], scale, ent.axis[0] );
	VectorScale( ent.axis[1], scale, ent.axis[1] );
	VectorScale( ent.axis[2], scale, ent.axis[2] );

	ent.hModel = cgs.media.halfShieldModel;
	ent.customShader = cgs.media.halfShieldShader;
	ent.shaderRGBA[0] = alpha;
	ent.shaderRGBA[1] = alpha;
	ent.shaderRGBA[2] = alpha;
	ent.shaderRGBA[3] = 255;
	trap->R_AddRefEntityToScene( &ent );
}


void CG_PlayerHitFX(centity_t *cent)
{
	// only do the below fx if the cent in question is...uh...me, and it's first person.
	if (cent->currentState.clientNum != cg.predictedPlayerState.clientNum || cg.renderingThirdPerson)
	{
		if (cent->damageTime > cg.time
			&& cent->currentState.NPC_class != CLASS_VEHICLE )
		{
			CG_DrawPlayerShield(cent, cent->lerpOrigin);
		}

		return;
	}
}



/*
=================
CG_LightVerts
=================
*/
int CG_LightVerts( vec3_t normal, int numVerts, polyVert_t *verts )
{
	int				i, j;
	float			incoming;
	vec3_t			ambientLight;
	vec3_t			lightDir;
	vec3_t			directedLight;

	trap->R_LightForPoint( verts[0].xyz, ambientLight, directedLight, lightDir );

	for (i = 0; i < numVerts; i++) {
		incoming = DotProduct (normal, lightDir);
		if ( incoming <= 0 ) {
			verts[i].modulate[0] = ambientLight[0];
			verts[i].modulate[1] = ambientLight[1];
			verts[i].modulate[2] = ambientLight[2];
			verts[i].modulate[3] = 255;
			continue;
		}
		j = ( ambientLight[0] + incoming * directedLight[0] );
		if ( j > 255 ) {
			j = 255;
		}
		verts[i].modulate[0] = j;

		j = ( ambientLight[1] + incoming * directedLight[1] );
		if ( j > 255 ) {
			j = 255;
		}
		verts[i].modulate[1] = j;

		j = ( ambientLight[2] + incoming * directedLight[2] );
		if ( j > 255 ) {
			j = 255;
		}
		verts[i].modulate[2] = j;

		verts[i].modulate[3] = 255;
	}
	return qtrue;
}

//rgb
static QINLINE void ParseRGBSaber( char *str, vec3_t c ) {
	int i;
	char *p = str;

	for (i = 0; i < 3; i++) {
		c[i] = (int)strtod( p, (char **)&p );
		p++;
	}
}

#define PLUGIN_NO_BLACKSABERS (((cgs.serverMod < SVMOD_JAPLUS) && !(cgs.taystJKinfo & TAYSTJK_INFO_BLACKSABERS)) || (cp_pluginDisable.integer & JAPRO_PLUGIN_BLACKSABERSDISABLE))
static QINLINE int ClampSaberColor(int color) {
	if (color >= NUM_SABER_COLORS)
		color = color % NUM_SABER_COLORS; //cap it to highest 'valid' color?

	if (color == SABER_BLACK || color == SABER_REDBLACK)
		return (PLUGIN_NO_BLACKSABERS || cg_noRGBSabers.integer) ? SABER_ORANGE : color;

	if (color > SABER_PURPLE && (cg_noRGBSabers.integer || ((cgs.serverMod < SVMOD_JAPLUS) && !(cgs.taystJKinfo & TAYSTJK_INFO_RGBSABERS)))) {
		if (disco.integer)
			color = Q_irand(0, 5);
		else if (color >= SABER_RGB && cg_noRGBSabers.integer > 1 && ((cgs.serverMod >= SVMOD_JAPLUS) || (cgs.taystJKinfo & TAYSTJK_INFO_RGBSABERS)))
			color = SABER_RGB;
		else if (color > SABER_PURPLE && (cg_noRGBSabers.integer || ((cgs.serverMod < SVMOD_JAPLUS) && !(cgs.taystJKinfo & TAYSTJK_INFO_RGBSABERS))))
			color -= SABER_RGB; //roll over to a normal base color?
	}

	return color;
}
//rgb

// (the SFX glow and core sizes: 0 or less would make the renderer draw thousands of glow sprites)
#define CG_SFXSIZE(cv) ( (cv).value < 0.1f ? 0.1f : (cv).value )
static clientInfo_t cgNoClientInfo;	// (an NPC whose client info is not set up yet: no custom colours)

static void CG_RGBForSaberColor( saber_colors_t color, vec3_t rgb, int cnum, int bnum ) //rgb
{
	clientInfo_t *ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	} else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif
		
	switch( color )
	{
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
			break;
		case SABER_RGB:
#if NEW_SABER_PARMS
			if (ci->saber[bnum].useCustomRGBColor) {
				VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
				break;
			}
#endif
		case SABER_FLAME1:
		case SABER_ELEC1:
		case SABER_FLAME2:
		case SABER_ELEC2:
			if ( cnum < MAX_CLIENTS ) {
				int i;

				if ( bnum == 0 )
					VectorCopy( ci->rgb1, rgb );
				else
					VectorCopy( ci->rgb2, rgb );
				for ( i = 0; i < 3; i++ )
					rgb[i] /= 255;
			}
			else
				VectorSet( rgb, 0.2f, 0.4f, 1.0f );
			break;
		default:
			VectorSet( rgb, 0.2f, 0.4f, 1.0f );
			break;
	}
}

static void CG_RGBForSaberColorTPM(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		VectorSet(rgb, 0.412f, 0.071f, 0.063f);  // 691210 - TPM 4k red
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.969f, 0.549f, 0.008f);  // f78c02
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		VectorSet(rgb, 0.161f, 0.522f, 0.133f);  // 298522 - TPM 4k green
		break;
	case SABER_BLUE:
		VectorSet(rgb, 0.035f, 0.271f, 1.000f);  // 0945ff - TPM 4K blue
		break;
	case SABER_PURPLE:
		VectorSet(rgb, 0.565f, 0.204f, 0.976f);  // 9034f9 - ROTS 4k purple
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_RGBForSaberColorTPMTheatrical(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		VectorSet(rgb, 0.388f, 0.098f, 0.090f);  // 631917
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.969f, 0.549f, 0.008f);  // f78c02
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		VectorSet(rgb, 0.259f, 0.573f, 0.267f);  // 429244
		break;
	case SABER_BLUE:
		VectorSet(rgb, 0.035f, 0.200f, 0.467f);  // 093377
		break;
	case SABER_PURPLE:
		VectorSet(rgb, 0.451f, 0.235f, 0.588f);  // 733c96
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_RGBForSaberColorAOTCTheatrical(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		VectorSet(rgb, 0.388f, 0.098f, 0.090f);  // 631917
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.969f, 0.549f, 0.008f);  // f78c02
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		VectorSet(rgb, 0.078f, 0.478f, 0.224f);  // 147A39
		break;
	case SABER_BLUE:
		VectorSet(rgb, 0.000f, 0.141f, 0.349f);  // 002459
		break;
	case SABER_PURPLE:
		VectorSet(rgb, 0.290f, 0.118f, 0.475f);  // 4a1e79
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_RGBForSaberColorROTS(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			VectorSet(rgb, 0.616f, 0.086f, 0.114f);  // 9d161d - EP3
		}
		else {
			VectorSet(rgb, 0.486f, 0.094f, 0.098f);  // 7c1819 - ROTS 4k red
		}
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.969f, 0.549f, 0.008f);  // f78c02
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			VectorSet(rgb, 0.161f, 0.565f, 0.082f);  // 299015 - EP3
		}
		else {
			VectorSet(rgb, 0.184f, 0.569f, 0.086f);  // 2f9116 - ROTS 4k green
		}
		break;
	case SABER_BLUE:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			VectorSet(rgb, 0.078f, 0.173f, 0.569f);  // 142c91 - EP3
		}
		else {
			VectorSet(rgb, 0.137f, 0.278f, 0.976f);  // 2347f9  - ROTS 4k blue
		}
		break;
	case SABER_PURPLE:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			VectorSet(rgb, 0.427f, 0.059f, 0.624f);  // 6d0f9f - EP3
		}
		else {
			VectorSet(rgb, 0.565f, 0.204f, 0.976f);  // 9034f9 - ROTS 4k purple
		}
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_RGBForSaberColorOT(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		if (cg_SFXSabersOTrestored.integer == 1) {
			VectorSet(rgb, 0.576f, 0.145f, 0.129f);  // 932521 - restored version
		}
		else {
			VectorSet(rgb, 0.569f, 0.086f, 0.145f);  // 911625 - SE 4k
		}
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.969f, 0.549f, 0.008f);  // f78c02
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		if (cg_SFXSabersOTrestored.integer == 1) {
			VectorSet(rgb, 0.035f, 0.549f, 0.000f);  // 098c00 - restored
		}
		else {
			VectorSet(rgb, 0.000f, 0.349f, 0.000f);  // 005900 - SE 4k
		}
		break;
	case SABER_BLUE:
		if (cg_SFXSabersOTrestored.integer == 1) {
			VectorSet(rgb, 0.102f, 0.263f, 0.565f);  // 1a4390 - restored
		}
		else {
			VectorSet(rgb, 0.098f, 0.227f, 0.408f);  // 193a68 - SE 4k
		}
		break;
	case SABER_PURPLE:
		VectorSet(rgb, 0.565f, 0.204f, 0.976f);  // 9034f9
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_RGBForSaberColorMcquarrie(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		VectorSet(rgb, 0.576f, 0.145f, 0.129f);  // 932521 - restored version
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.969f, 0.549f, 0.008f);  // f78c02
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		VectorSet(rgb, 0.035f, 0.549f, 0.000f);  // 098c00 - restored
		break;
	case SABER_BLUE:
		VectorSet(rgb, 0.102f, 0.263f, 0.565f);  // 1a4390 - restored
		break;
	case SABER_PURPLE:
		VectorSet(rgb, 0.565f, 0.204f, 0.976f);  // 9034f9
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_RGBForSaberColorAhsoka(saber_colors_t color, vec3_t rgb, int cnum, int bnum) //rgb // Niksata Edit
{
	clientInfo_t* ci = NULL;
	if (cnum >= MAX_CLIENTS) {
		ci = cg_entities[cnum].npcClient ? cg_entities[cnum].npcClient : &cgNoClientInfo;
	}
	else {
		ci = &cgs.clientinfo[cnum];
	}
#if NEW_SABER_PARMS
	if (ci->saber[bnum].useCustomRGBColor)
		color = SABER_RGB;
#endif

	switch (color)
	{
	case SABER_RED:
		VectorSet(rgb, 0.537f, 0.000f, 0.000f);  // 890000
		break;
	case SABER_ORANGE:
		VectorSet(rgb, 0.475f, 0.114f, 0.000f);  // 791d00
		break;
	case SABER_YELLOW:
		VectorSet(rgb, 0.808f, 0.667f, 0.000f);  // ceaa00
		break;
	case SABER_GREEN:
		VectorSet(rgb, 0.000f, 0.569f, 0.004f);  // 009101
		break;
	case SABER_BLUE:
		VectorSet(rgb, 0.035f, 0.141f, 0.259f);  // 092442
		break;
	case SABER_PURPLE:
		VectorSet(rgb, 0.573f, 0.125f, 0.816f);  // 9220d0
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		VectorSet(rgb, 1.0f, 1.0f, 1.0f);
		break;
	case SABER_RGB:
#if NEW_SABER_PARMS
		if (ci->saber[bnum].useCustomRGBColor) {
			VectorSet(rgb, ci->saber[bnum].customRGB[0], ci->saber[bnum].customRGB[1], ci->saber[bnum].customRGB[2]);
			break;
		}
#endif
	case SABER_FLAME1:
	case SABER_ELEC1:
	case SABER_FLAME2:
	case SABER_ELEC2:
		if (cnum < MAX_CLIENTS) {
			int i;

			if (bnum == 0)
				VectorCopy(ci->rgb1, rgb);
			else
				VectorCopy(ci->rgb2, rgb);
			for (i = 0; i < 3; i++)
				rgb[i] /= 255;
		}
		else
			VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	default:
		VectorSet(rgb, 0.2f, 0.4f, 1.0f);
		break;
	}
} // Niksata Edit

static void CG_DoSaberLight( saberInfo_t *saber, int cnum, int bnum )//rgb
{
	vec3_t		positions[MAX_BLADES*2], mid={0}, rgbs[MAX_BLADES*2], rgb={0};
	float		lengths[MAX_BLADES*2]={0}, totallength = 0, numpositions = 0, dist, diameter = 0;
	int			i, j;

	//RGB combine all the colors of the sabers you're using into one averaged color!
	if ( !saber )
	{
		return;
	}

	//cancel if black sabers? --loda 
	
	if ( (saber->saberFlags2&SFL2_NO_DLIGHT) )
	{//no dlight!
		return;
	}

	for ( i = 0; i < saber->numBlades; i++ )
	{
		if ( saber->blade[i].length >= 0.5f )
		{
			//FIXME: make RGB sabers
			CG_RGBForSaberColor( saber->blade[i].color, rgbs[i], cnum, bnum );//rgb
			lengths[i] = saber->blade[i].length;
			if ( saber->blade[i].length*2.0f > diameter )
			{
				diameter = saber->blade[i].length*2.0f;
			}
			totallength += saber->blade[i].length;
			VectorMA( saber->blade[i].muzzlePoint, saber->blade[i].length, saber->blade[i].muzzleDir, positions[i] );
			if ( !numpositions )
			{//first blade, store middle of that as midpoint
				VectorMA( saber->blade[i].muzzlePoint, saber->blade[i].length*0.5, saber->blade[i].muzzleDir, mid );
				VectorCopy( rgbs[i], rgb );
			}
			numpositions++;
		}
	}

	if ( totallength )
	{//actually have something to do
		if ( numpositions == 1 )
		{//only 1 blade, midpoint is already set (halfway between the start and end of that blade), rgb is already set, so it diameter
		}
		else
		{//multiple blades, calc averages
			VectorClear( mid );
			VectorClear( rgb );
			//now go through all the data and get the average RGB and middle position and the radius
			for ( i = 0; i < MAX_BLADES*2; i++ )
			{
				if ( lengths[i] )
				{
					VectorMA( rgb, lengths[i], rgbs[i], rgb );
					VectorAdd( mid, positions[i], mid );
				}
			}

			//get middle rgb
			VectorScale( rgb, 1/totallength, rgb );//get the average, normalized RGB
			//get mid position
			VectorScale( mid, 1/numpositions, mid );
			//find the farthest distance between the blade tips, this will be our diameter
			for ( i = 0; i < MAX_BLADES*2; i++ )
			{
				if ( lengths[i] )
				{
					for ( j = 0; j < MAX_BLADES*2; j++ )
					{
						if ( lengths[j] )
						{
							dist = Distance( positions[i], positions[j] );
							if ( dist > diameter )
							{
								diameter = dist;
							}
						}
					}
				}
			}
		}

		trap->R_AddLightToScene( mid, diameter + (Q_flrand(0.0f, 1.0f)*8.0f), rgb[0], rgb[1], rgb[2] );
	}
}

static void CG_AddSaberIgnitionFlareEffect(const vec3_t origin, float radius, const vec3_t rgbColor, int rfx, qhandle_t shader, float scale, float whiteOutScale) {
	refEntity_t saber;
	memset(&saber, 0, sizeof(saber));
	float clampedValue;

	vec3_t modifiableRGB;
	VectorCopy(rgbColor, modifiableRGB);
	VectorScale(modifiableRGB, 255.0f, modifiableRGB);

	// Add main ignition flare
	saber.renderfx = rfx;
	saber.radius = radius * scale;
	VectorCopy(origin, saber.origin);
	saber.reType = RT_SPRITE;
	saber.customShader = shader;

	for (int i = 0; i < 3; i++) {
		clampedValue = modifiableRGB[i] < 0.0f ? 0.0f : (modifiableRGB[i] > 255.0f ? 255.0f : modifiableRGB[i]);
		saber.shaderRGBA[i] = (byte)clampedValue; // Explicit cast to byte after clamping
	}

	saber.shaderRGBA[3] = 255;
	trap->R_AddRefEntityToScene(&saber);

	// Add white flash in the middle
	if (whiteOutScale > 0.0f) {
		saber.radius *= whiteOutScale;
		for (int i = 0; i <= 3; i++) {
			saber.shaderRGBA[i] = 255;
		}
		trap->R_AddRefEntityToScene(&saber);
	}
}

void CG_DoSaber( vec3_t origin, vec3_t dir, float length, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum )//rgb
{
	vec3_t		mid, rgb;//rgb
	qhandle_t	blade = 0, glow = 0;
	refEntity_t saber, sbak;//rgb
	float radiusmult, radiusRange, radiusStart;
	float saberRadius = 0.0f;
	float pulse = 0.0f;//rgb
	int i;//rgb

	if ( length < 0.5f )
	{
		// if the thing is so short, just forget even adding me.
		return;
	}

	// Find the midpoint of the saber for lighting purposes
	VectorMA( origin, length * 0.5f, dir, mid );

	switch( color )
	{
		case SABER_RED:
			glow = cgs.media.redSaberGlowShader;
			blade = cgs.media.redSaberCoreShader;
			break;
		case SABER_ORANGE:
			glow = cgs.media.orangeSaberGlowShader;
			blade = cgs.media.orangeSaberCoreShader;
			break;
		case SABER_YELLOW:
			glow = cgs.media.yellowSaberGlowShader;
			blade = cgs.media.yellowSaberCoreShader;
			break;
		case SABER_GREEN:
			glow = cgs.media.greenSaberGlowShader;
			blade = cgs.media.greenSaberCoreShader;
			break;
		case SABER_BLUE:
			glow = cgs.media.blueSaberGlowShader;
			blade = cgs.media.blueSaberCoreShader;
			break;
		case SABER_PURPLE:
			glow = cgs.media.purpleSaberGlowShader;
			blade = cgs.media.purpleSaberCoreShader;
			break;
		case SABER_RGB:
			glow = cgs.media.rgbSaberGlowShader;
			blade = cgs.media.rgbSaberCoreShader;
			break;
#if _SHITTYLINEFX
		case SABER_FLAME1:
			glow = cgs.media.rgbSaberGlow2Shader;
			blade = cgs.media.rgbSaberCore2Shader;
			break;
		case SABER_ELEC1:
			glow = cgs.media.rgbSaberGlow3Shader;
			blade = cgs.media.rgbSaberCore3Shader;
			break;
		case SABER_FLAME2:
			glow = cgs.media.rgbSaberGlow4Shader;
			blade = cgs.media.rgbSaberCore4Shader;
			break;
		case SABER_ELEC2:
			glow = cgs.media.rgbSaberGlow5Shader;
			blade = cgs.media.rgbSaberCore5Shader;
			break;
#endif
		case SABER_BLACK:
		case SABER_REDBLACK:
			glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
			blade = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
			doLight = qfalse;
			break;
		default:
			glow = cgs.media.blueSaberGlowShader;
			blade = cgs.media.blueSaberCoreShader;
			break;
	}

#if NEW_SABER_PARMS
	if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
		if (cgs.clientinfo[cnum].saber[bnum].customBladeShader)
			blade = cgs.clientinfo[cnum].saber[bnum].customBladeShader;
		if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
			glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
	}
#endif

	CG_RGBForSaberColor( color, rgb , cnum, bnum ); //rgb (always: the glow and core below are tinted with it)
	if (doLight)
	{	// always add a light because sabers cast a nice glow before they slice you in half!!  or something...
		float light = length*1.4f + Q_flrand(0.0f, 1.0f)*3.0f; //rgb
		trap->R_AddLightToScene( mid, light, rgb[0], rgb[1], rgb[2] ); //rgb
	}

	Com_Memset( &saber, 0, sizeof( refEntity_t ));

	// Saber glow is it's own ref type because it uses a ton of sprites, otherwise it would eat up too many
	//	refEnts to do each glow blob individually
	saber.saberLength = length;

	// Jeff, I did this because I foolishly wished to have a bright halo as the saber is unleashed.
	// It's not quite what I'd hoped tho.  If you have any ideas, go for it!  --Pat
	if (length < lengthMax)
	{
		radiusmult = 1.0 + (2.0 / length);		// Note this creates a curve, and length cannot be < 0.5.
	}
	else
	{
		radiusmult = 1.0;
	}

	if (cg_saberTrail.integer == 2 && cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
	{ //draw the blade as a post-render so it doesn't get in the cap...
		rfx |= RF_FORCEPOST;
	}

	for ( i=0; i<3; i++ ) //rgb
		rgb[i] *= 255; //rgb

	radiusRange = radius * 0.075f;
	radiusStart = radius-radiusRange;

	saberRadius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange)*radiusmult;

	if (cg_saberIgnitionFlare.integer && length <= (lengthMax * 0.25f)) {
		vec3_t flareRGB;
		VectorCopy(rgb, flareRGB);
		VectorScale( flareRGB, 255.0f, flareRGB );
		CG_AddSaberIgnitionFlareEffect(origin, saberRadius, rgb, rfx, cgs.media.saberIgnitionFlare, 1.5f, 0.25f);
	}

	saber.radius = saberRadius;

	VectorCopy( origin, saber.origin );
	VectorCopy( dir, saber.axis[0] );
	saber.reType = RT_SABER_GLOW;
	saber.customShader = glow;

	//rgb
	if ( color < SABER_RGB )
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for ( i = 0; i < 3; i++ )
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 0xff;
	}
	//rgb

	saber.renderfx = rfx;

	trap->R_AddRefEntityToScene( &saber );

	// Do the hot core
	VectorMA( origin, length, dir, saber.origin );
	VectorMA( origin, -1, dir, saber.oldorigin );


//	CG_TestLine(saber.origin, saber.oldorigin, 50, 0x000000ff, 3);
	saber.customShader = blade;
	saber.reType = RT_LINE;
	radiusStart = radius/3.0f;
	saber.radius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange)*radiusmult;
//	saber.radius = (1.0 + Q_flrand(-1.0f, 1.0f) * 0.2f)*radiusmult;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;

	trap->R_AddRefEntityToScene( &saber );

	//rgb
	memcpy( &sbak, &saber, sizeof(sbak) );

	if ( color >= SABER_RGB ) {
		switch ( color ) {
			default:
			case SABER_RGB:
				sbak.customShader = cgs.media.rgbSaberCoreShader;
				break;
#if _SHITTYLINEFX
			case SABER_FLAME1:
				sbak.customShader = cgs.media.rgbSaberCore2Shader;
				break;
			case SABER_ELEC1:
				sbak.customShader = cgs.media.rgbSaberCore3Shader;
				break;
			case SABER_FLAME2:
				sbak.customShader = cgs.media.rgbSaberCore4Shader;
				break;
			case SABER_ELEC2:
				sbak.customShader = cgs.media.rgbSaberCore5Shader;
				break;
#endif
			case SABER_BLACK:
			case SABER_REDBLACK:
				sbak.customShader = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
				break;
		}
	}

	sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;

	pulse = Q_fabs( sinf( (float)cg.time / 400.0f ) ) * 0.1f;
	sbak.radius = pulse + 0.8f;

	trap->R_AddRefEntityToScene( &saber );
	//rgb
}

void CG_DoSFXSaberTPM(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		glow = cgs.media.redSaberGlowShaderTPM4k;
		core = cgs.media.ShaderSaberBladeTPM4k;
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderTPM4k;
		core = cgs.media.ShaderSaberBladeTPM4k;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderTPM4k;
		core = cgs.media.ShaderSaberBladeTPM4k;
		break;
	case SABER_GREEN:
		glow = cgs.media.greenSaberGlowShaderTPM4k; // TPM 4k green glow
		core = cgs.media.ShaderSaberBladeTPM4k;
		break;
	case SABER_PURPLE:
		glow = cgs.media.purpleSaberGlowShaderTPM4k;
		core = cgs.media.ShaderSaberBladeTPM4k;
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderTPM4k;
		core = cgs.media.ShaderSaberBladeTPM4k;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		glow = cgs.media.blueSaberGlowShaderTPM4k; // TPM 4k blue glow
		core = cgs.media.ShaderSaberBladeTPM4k;
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorTPM(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.66f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.66f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	coreradius = ((radius * 0.4f * v2) + Q_flrand(-0.9f, 0.9f) * 0.1f) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeTPM); // Niksata Edit original value
	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	effectradius = ((radius * 1.6 * v1) + /*2*/ 1.5 * 0.1f) * radiusmult; // Niksata Edit ep1
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeTPM); // TPM glow size

	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f);
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	// CORE SHADER SELECTION
	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		// RGB SURFACE SHADER SELECTION
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	// CORE SHADER SELECTION
	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		// RGB SURFACE SHADER SELECTION
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		// CORE SHADER SELECTION
		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			// RGB SURFACE SHADER SELECTION
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

void CG_DoSFXSaberTheatricalTPM(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		glow = cgs.media.redSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeTPMTheatrical;
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeTPMTheatrical;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeTPMTheatrical;
		break;
	case SABER_GREEN:
		glow = cgs.media.greenSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeTPMTheatrical;
		break;
	case SABER_PURPLE:
		glow = cgs.media.purpleSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeTPMTheatrical;
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeRGBTPMTheatrical;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBladeRGBTPMTheatrical;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBladeRGBTPMTheatrical;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBladeRGBTPMTheatrical;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBladeRGBTPMTheatrical;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		glow = cgs.media.blueSaberGlowShaderTPMTheatrical;
		core = cgs.media.ShaderSaberBladeTPMTheatrical;
		break;
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorTPMTheatrical(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.66f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.66f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	coreradius = ((radius * 0.4f * v2) + Q_flrand(-0.9f, 0.9f) * 0.1f) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeTPM); // Niksata Edit original value

	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius = ((radius * 1.6) + 1.5 * 0.1f) * radiusmult; // Remove v1 for even glow
	effectradius = ((radius * 1.6 * v1) + /*2*/ 1.5 * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeTPM); // Niksata Edit ep1 theatrical

	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f);
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

void CG_DoSFXSaberTheatricalAOTC(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		glow = cgs.media.redSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeAOTCTheatrical;
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeAOTCTheatrical;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeAOTCTheatrical;
		break;
	case SABER_GREEN:
		glow = cgs.media.greenSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeAOTCTheatrical;
		break;
	case SABER_PURPLE:
		glow = cgs.media.purpleSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeAOTCTheatrical;
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeRGBAOTCTheatrical;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBladeRGBAOTCTheatrical;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBladeRGBAOTCTheatrical;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBladeRGBAOTCTheatrical;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBladeRGBAOTCTheatrical;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		glow = cgs.media.blueSaberGlowShaderAOTCTheatrical;
		core = cgs.media.ShaderSaberBladeAOTCTheatrical;
		break;
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorAOTCTheatrical(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.66f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.66f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	coreradius = ((radius * 0.4f * v2) + Q_flrand(-0.9f, 0.9f) * 0.1f) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeAOTC); // Niksata Edit original value

	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius = ((radius * 1.6) + 1.5 * 0.1f) * radiusmult; // Remove v1 for even glow
	effectradius = ((radius * 1.6 * v1) + /*2*/ 1.5 * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeAOTC); // Niksata Edit ep1 theatrical

	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f);
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

void CG_DoSFXSaberROTS(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			glow = cgs.media.redSaberGlowShaderROTSBluray; // ROTS Bluray
			core = cgs.media.ShaderSaberBlade;
		}
		else {
			glow = cgs.media.redSaberGlowShaderROTS; // ROTS 4k
			core = cgs.media.ShaderSaberBlade;
		}
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderROTS;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderROTS;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_GREEN:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			glow = cgs.media.greenSaberGlowShaderROTSBluray; // ROTS Bluray
			core = cgs.media.ShaderSaberBlade;
		}
		else {
			glow = cgs.media.greenSaberGlowShaderROTS; // ROTS 4k
			core = cgs.media.ShaderSaberBlade;
		}
		break;
	case SABER_PURPLE:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			glow = cgs.media.purpleSaberGlowShaderROTSBluray; // ROTS Bluray
			core = cgs.media.ShaderSaberBlade;
		}
		else {
			glow = cgs.media.purpleSaberGlowShaderROTS; // ROTS 4k
			core = cgs.media.ShaderSaberBlade;
		}
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderROTS;
		core = cgs.media.ShaderSaberBladeRGB;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBlade;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		if (cg_SFXSabersROTSBluray.integer == 1) {
			glow = cgs.media.blueSaberGlowShaderROTSBluray; // ROTS Bluray
			core = cgs.media.ShaderSaberBlade;
		}
		else {
			glow = cgs.media.blueSaberGlowShaderROTS; // ROTS 4k
			core = cgs.media.ShaderSaberBlade;
		}
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorROTS(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.66f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.66f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	coreradius = ((radius * 0.4f * v2) + Q_flrand(-0.9f, 0.9f) * 0.1f) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeROTS); // Niksata Edit original value
	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	effectradius = ((radius * 1.6 * v1) + /*2*/ 1.5 * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeROTS); // Niksata Edit ep3

	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f);
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	// CORE SHADER SELECTION
	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		// RGB SURFACE SHADER SELECTION
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	// CORE SHADER SELECTION
	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		// RGB SURFACE SHADER SELECTION
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		// CORE SHADER SELECTION
		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			// RGB SURFACE SHADER SELECTION
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

void CG_DoSFXSaberOT(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	float radiusRange = radius * 0.075f;
	float radiusStart = radius / 3.0f;
	float saberRadius = 0.0f;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		if (cg_SFXSabersOTrestored.integer == 1) {
			glow = cgs.media.redSaberGlowShaderOTrestored; // 4k Restored
			core = cgs.media.ShaderSaberBladeOTredrestored;
		}
		else {
			glow = cgs.media.redSaberGlowShaderOT; // 4k SE
			core = cgs.media.ShaderSaberBladeOTred;
		}
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderOT;
		core = cgs.media.ShaderSaberBladeOTorange;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderOT;
		core = cgs.media.ShaderSaberBladeOTyellow;
		break;
	case SABER_GREEN:
		if (cg_SFXSabersOTrestored.integer == 1) {
			glow = cgs.media.greenSaberGlowShaderOTrestored; // 4k Restored
			core = cgs.media.ShaderSaberBladeOTgreenrestored;
		}
		else {
			glow = cgs.media.greenSaberGlowShaderOT; // 4k SE
			core = cgs.media.ShaderSaberBladeOTgreen;
		}
		break;
	case SABER_PURPLE:
		glow = cgs.media.purpleSaberGlowShaderOT;
		core = cgs.media.ShaderSaberBladeOTpurple;
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderOT;
		core = cgs.media.ShaderSaberBladeRGBOT;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBladeRGBOT;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBladeRGBOT;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBladeRGBOT;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBladeRGBOT;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		if (cg_SFXSabersOTrestored.integer == 1) {
			glow = cgs.media.blueSaberGlowShaderOTrestored; // 4k Restored
			core = cgs.media.ShaderSaberBladeOTbluerestored;
		}
		else {
			glow = cgs.media.blueSaberGlowShaderOT; // 4k SE
			core = cgs.media.ShaderSaberBladeOTblue;
		}
		break;
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorOT(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.66f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.66f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	coreradius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeOT); // Niksata Edit original value

	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius = ((radius * 1.6) + 1.5 * 0.1f) * radiusmult; // Remove v1 for even glow
	radiusmult = 1.0f;

	if (blade_len < lengthMax) {
		radiusmult = 1.0 + (2.0 / blade_len);
	}
	else {
		radiusmult = 1.0;
	}
	effectradius = (radius + Q_flrand(-1.0f, 1.0f) * radiusRange) * radiusmult; // Niksata Edit ot
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeOT); // Niksata Edit ot

	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius * 0.056f, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f); // saber flare scale values // Niksata Edit
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

void CG_DoSFXSaberMcquarrie(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	float radiusRange = radius * 0.075f;
	float radiusStart = radius / 3.0f;
	float saberRadius = 0.0f;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		glow = cgs.media.redSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeMcquarriered;
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeMcquarrieorange;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeMcquarrieyellow;
		break;
	case SABER_GREEN:
		glow = cgs.media.greenSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeMcquarriegreen;
		break;
	case SABER_PURPLE:
		glow = cgs.media.purpleSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeMcquarriepurple;
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeRGBMcquarrie;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBladeRGBMcquarrie;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBladeRGBMcquarrie;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBladeRGBMcquarrie;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBladeRGBMcquarrie;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		glow = cgs.media.blueSaberGlowShaderMcquarrie;
		core = cgs.media.ShaderSaberBladeMcquarrieblue;
		break;
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorOT(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.66f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.66f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	if (color == SABER_BLACK || color == SABER_REDBLACK) // Niksata Edit
	{
		coreradius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeOT); // Niksata Edit original value
	}
	else
	{
		coreradius = (radiusStart + Q_flrand(-1.0f, 1.0f) * radiusRange) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeMcquarrie); // Niksata Edit original value
	} // Niksata Edit
	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius = ((radius * 1.6) + 1.5 * 0.1f) * radiusmult; // Remove v1 for even glow
	radiusmult = 1.0f;

	if (blade_len < lengthMax) {
		radiusmult = 1.0 + (2.0 / blade_len);
	}
	else {
		radiusmult = 1.0;
	}
	effectradius = (radius + Q_flrand(-1.0f, 1.0f) * radiusRange) * radiusmult; // Niksata Edit ot
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	if (color == SABER_BLACK || color == SABER_REDBLACK) // Niksata Edit
	{
		effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeOT); // Niksata Edit ot
	}
	else
	{
		effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeMcquarrie); // Niksata Edit ot
	} // Niksata Edit
	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius * 0.056f, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f); // saber flare scale values // Niksata Edit
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

// NicJK: the Ahsoka blade's motion glow (0 = none): set where its motion trail is drawn, as its SFX trail used to set it
static float cgAhsokaMotionGlow = 0.0f;

void CG_DoSFXSaberAhsoka(vec3_t blade_muz, vec3_t blade_tip, vec3_t trail_tip, vec3_t trail_muz, float lengthMax, float radius, saber_colors_t color, int rfx, qboolean doLight, int cnum, int bnum) { // Niksata Edit
	vec3_t	dif, mid, blade_dir, end_dir, trail_dir, base_dir, rgb;
	float radiusmult, effectradius, coreradius, effectalpha, AngleScale, blade_len, end_len, trail_len, base_len, DisTip, DisMuz, DisDif, glowscale = 0.5f, v1, v2, len, pulse;
	int i;
	qhandle_t	glow = 0;
	qhandle_t    core = 0;
	refEntity_t saber, sbak;

	VectorSubtract(blade_tip, blade_muz, blade_dir);
	blade_len = VectorLength(blade_dir);
	VectorNormalize(blade_dir);

	VectorSubtract(trail_tip, trail_muz, trail_dir);
	trail_len = VectorLength(trail_dir);
	VectorNormalize(trail_dir);

	if (blade_len < 0.5f) // Niksata Edit
		return;

	VectorSubtract(trail_tip, blade_tip, end_dir);
	VectorSubtract(trail_muz, blade_muz, base_dir);
	end_len = VectorLength(end_dir);
	base_len = VectorLength(base_dir);
	VectorNormalize(end_dir);
	VectorNormalize(base_dir);

	switch (color) {
	case SABER_RED:
		glow = cgs.media.redSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsokared;
		break;
	case SABER_ORANGE:
		glow = cgs.media.orangeSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsokaorange;
		break;
	case SABER_YELLOW:
		glow = cgs.media.yellowSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsokayellow;
		break;
	case SABER_GREEN:
		glow = cgs.media.greenSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsokagreen;
		break;
	case SABER_PURPLE:
		glow = cgs.media.purpleSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsokapurple;
		break;
		//	case SABER_WHITE:
	case SABER_RGB:
		glow = cgs.media.rgbSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsoka;
#if NEW_SABER_PARMS
		if (cnum >= 0 && cnum < MAX_CLIENTS && cgs.clientinfo[cnum].infoValid) {
			if (cgs.clientinfo[cnum].saber[bnum].customGlowShader)
				glow = cgs.clientinfo[cnum].saber[bnum].customGlowShader;
		}
#endif
		break;
	case SABER_FLAME1:
		glow = cgs.media.rgbSaberGlow2Shader;
		core = cgs.media.ShaderSaberBladeAhsoka;
		break;
	case SABER_ELEC1:
		glow = cgs.media.rgbSaberGlow3Shader;
		core = cgs.media.ShaderSaberBladeAhsoka;
		break;
	case SABER_FLAME2:
		glow = cgs.media.rgbSaberGlow4Shader;
		core = cgs.media.ShaderSaberBladeAhsoka;
		break;
	case SABER_ELEC2:
		glow = cgs.media.rgbSaberGlow5Shader;
		core = cgs.media.ShaderSaberBladeAhsoka;
		break;
	case SABER_BLACK:
	case SABER_REDBLACK:
		glow = (color == SABER_REDBLACK ? cgs.media.redblackSaberGlowShader : cgs.media.blackSaberGlowShader);
		core = (color == SABER_REDBLACK ? cgs.media.redblackSaberCoreShader : cgs.media.blackSaberCoreShader);
		doLight = qfalse;
		break;
	default:
		glow = cgs.media.blueSaberGlowShaderAhsoka;
		core = cgs.media.ShaderSaberBladeAhsokablue;
		break;
	}

	VectorMA(blade_muz, blade_len * 0.5f, blade_dir, mid);

	// (the colour always: the glow and core below are tinted with it - black blades switch only the light off)
	CG_RGBForSaberColorAhsoka(color, rgb, cnum, bnum);
	if (color == SABER_RGB) {
		VectorScale(rgb, 0.77f, rgb);  // RGB sabers get 40% brightness
	}
	else {
		VectorScale(rgb, 0.77f, rgb); // Other colors get 66% brightness
	}
	if (doLight) {
		trap->R_AddLightToScene(mid, (blade_len * 2.0f) + (Q_flrand(0.0f, 1.0f) * 10.0f), rgb[0], rgb[1], rgb[2]);
	}

	// Distance Scale
	VectorSubtract(mid, cg.refdef.vieworg, dif);
	len = VectorLength(dif);
	if (len > 4000)
		len = 4000;
	else if (len < 1)
		len = 1;

	v1 = ((len + 400) / 400);
	v2 = ((len + 4000) / 4000);

	if (end_len > 1 || base_len > 1) // Niksata Edit
	{
		if (end_len > base_len)
			glowscale = (end_len + 4) * 0.1;
		else
			glowscale = (base_len + 4) * 0.1;

		if (glowscale > 1.0)
			glowscale = 1.0;
	}
	if (cgAhsokaMotionGlow > glowscale) // NicJK: with the motion trail, the glow of a moving blade as with its SFX trail
		glowscale = cgAhsokaMotionGlow;
	effectalpha = glowscale; // Niksata Edit
	//effectalpha *= 0.85f; // Niksata Edit - default working value
	// Check saber color and apply specific brightness multipliers // Niksata Edit
	if (color == SABER_BLUE) {
		effectalpha = glowscale * 1.0f; // Brightest for blue
	}
	else if (color == SABER_GREEN) {
		effectalpha = glowscale * 0.75f; // Dimmest for green
	}
	else if (color == SABER_YELLOW || color == SABER_ORANGE) {
		effectalpha = glowscale * 0.75f; // Medium-dimmest for yellow, orange
	}
	else if (color == SABER_RED) {
		effectalpha = glowscale * 0.85f; // Medium for red
	}
	else {
		effectalpha = glowscale * 0.85f; // Standard for purple, RGB, flame, electric, black
	} // Niksata Edit

	// Angle Scale
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(blade_muz, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	// NicJK: the glow keeps its width at every view angle (the strength is evened out below, once the radius is known)
	AngleScale = 1.0f;

	Com_Memset(&saber, 0, sizeof(refEntity_t));

	if (blade_len < lengthMax)
		radiusmult = 0.5f + ((blade_len / lengthMax) / 2);
	else
		radiusmult = 1.0f;

	//pulse = Q_fabs(sinf((float)cg.time / 25.0f)) * 0.25f; // Niksata Edit

	//effectradius = ((radius * 1.6f * v1) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * cg_SFXSabersGlowSize.value; // Niksata Edit original value
	coreradius = ((radius * 0.4f * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult * CG_SFXSIZE(cg_SFXSabersCoreSizeAhsoka); // Niksata Edit original value

	//coreradius = ((radius * 0.4 * v2) + Q_flrand(-1.0f, 1.0f) * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius = ((radius * 1.6) + 1.5 * 0.1f) * radiusmult; // Remove v1 for even glow
	effectradius = ((radius * 1.6 * v1) + /*2*/ 1.5 * 0.1f) * radiusmult; // Niksata Edit ep3
	//effectradius *= /*0.70f*/ 0.65f; // Niksata Edit ep3
	effectradius *= CG_SFXSIZE(cg_SFXSabersGlowSizeAhsoka); // Niksata Edit ahsoka

	//float ignite_len, ignite_radius;
	//ignite_len = lengthMax * 0.25f;
	//ignite_radius = effectradius * effectradius * 1.5f;
	//ignite_radius -= blade_len;
	{ // NicJK: the glow's colour the same at every view angle. The glow is sprites 0.65 radius apart along the blade;
	  // seen at an angle th to the line of sight they lie sin(th) as far apart on screen, so 1/sin(th) more of them
	  // overlap - until, end-on, all of them do. Their strength times sin(th) (no less than one sprite's worth of the
	  // whole chain) keeps each pixel of the glow as bright as a blade seen side-on. (It faded by 1.2 - cos^2 down to
	  // 0.2 and shrank to 0.4: the glow all but vanished from 60 degrees on, leaving the white core.)
		vec3_t toMid;
		float c, sinTh, minS;
		VectorSubtract(mid, cg.refdef.vieworg, toMid);
		VectorNormalize(toMid);
		c = Q_fabs(DotProduct(toMid, blade_dir));
		if (c > 1.0f)
			c = 1.0f;
		sinTh = sqrtf(1.0f - c * c);
		minS = (blade_len > 0.001f) ? (2.0f * effectradius / blade_len) : 1.0f;
		if (minS > 1.0f)
			minS = 1.0f;
		effectalpha *= (sinTh > minS) ? sinTh : minS;
	}
	float ignite_len = lengthMax * 0.25f, ignite_radius = (effectradius * effectradius * 1.5f) - blade_len;
	//Com_Printf("effectradius %f ignite_radius %f\n", effectradius, ignite_radius);



	if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
		rfx |= RF_FORCEPOST;

	VectorScale(rgb, 255.0f, rgb);
	//saber ignition flare
	if (cg_saberIgnitionFlare.integer && blade_len <= ignite_len) {
		CG_AddSaberIgnitionFlareEffect(blade_muz, ignite_radius, rgb, rfx, cgs.media.saberIgnitionFlare, 1.0f, 0.25f);
	}

	saber.renderfx = rfx;
	if (blade_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (blade_len - (saber.radius / 2));
		VectorCopy(blade_muz, saber.origin);
		VectorCopy(blade_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(blade_muz, blade_len, blade_dir, saber.origin);
	VectorMA(blade_muz, -1, blade_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	saber.renderfx = rfx;
	if (trail_len - ((effectradius * AngleScale) / 2) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (trail_len - (saber.radius / 2));
		VectorCopy(trail_muz, saber.origin);
		VectorCopy(trail_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}

		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	VectorMA(trail_muz, trail_len, trail_dir, saber.origin);
	VectorMA(trail_muz, -1, trail_dir, saber.oldorigin);

	saber.customShader = core;
	saber.reType = RT_LINE;

	saber.radius = coreradius;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color < SABER_RGB)
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		// Add the saber surface that provides color.
		saber.customShader = core;
		sbak.reType = RT_LINE;
		sbak.shaderTexCoord[0] = sbak.shaderTexCoord[1] = 1.0f;
		sbak.shaderRGBA[0] = sbak.shaderRGBA[1] = sbak.shaderRGBA[2] = sbak.shaderRGBA[3] = 0xff;
		sbak.radius = coreradius;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}

	VectorMA(blade_muz, blade_len - 0.5f, blade_dir, blade_tip);
	VectorMA(trail_muz, trail_len - 0.5f, trail_dir, trail_tip);

	if (base_len > 2) {
		saber.renderfx = rfx;
		if (base_len - (effectradius * AngleScale) > 0) {
			saber.radius = effectradius * AngleScale;
			saber.saberLength = (base_len - (effectradius * AngleScale));
			VectorMA(blade_muz, ((effectradius * AngleScale) / 2), base_dir, saber.origin);
			VectorCopy(base_dir, saber.axis[0]);
			saber.reType = RT_SABER_GLOW;
			saber.customShader = glow;
			if (color < SABER_RGB)
				saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
			else {
				for (i = 0; i < 3; i++)
					saber.shaderRGBA[i] = rgb[i] * effectalpha;
				saber.shaderRGBA[3] = 255 * effectalpha;
			}
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}

		// Do the hot core
		VectorMA(blade_muz, base_len, base_dir, saber.origin);
		VectorMA(blade_muz, -0.1f, base_dir, saber.oldorigin);

		saber.customShader = core;
		saber.reType = RT_LINE;

		saber.radius = coreradius;
		saber.saberLength = base_len;

		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i];
			saber.shaderRGBA[3] = 255;
		}
		sbak = saber;
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);

		if (color >= SABER_RGB) {
			// Add the saber surface that provides color.
			saber.customShader = core;
			saber.reType = RT_LINE;
			saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
			saber.radius = coreradius;
			saber.saberLength = base_len;
			trap->R_AddRefEntityToScene(&saber/*, cnum*/);
		}
	}

	// (the tip's distance always - the "if (end_len > 1)" here had lost its return and held only this line, so a still
	//  blade used a stale distance)
	VectorSubtract(blade_tip, cg.refdef.vieworg, dif);
	DisTip = VectorLength(dif);

	VectorSubtract(trail_tip, cg.refdef.vieworg, dif);
	DisMuz = VectorLength(dif);

	if (DisTip > DisMuz)
		DisDif = DisTip - DisMuz;
	else if (DisTip < DisMuz)
		DisDif = DisMuz - DisTip;
	else
		DisDif = 0;

	if (end_len > 0.001f && DisDif > end_len * 0.7f)
	{ // NicJK: the tip edge's glow eases from 1 to 0.3 as it turns towards the camera (it stepped 0.7 / 0.5 / 0.3)
		float f = (DisDif / end_len - 0.7f) / 0.2f;
		if (f > 1.0f)
			f = 1.0f;
		effectalpha *= 1.0f - 0.7f * f;
	}

	saber.renderfx = rfx;
	if (end_len - (effectradius * AngleScale) > 0) {
		saber.radius = effectradius * AngleScale;
		saber.saberLength = (end_len - (effectradius * AngleScale));
		VectorMA(blade_tip, ((effectradius * AngleScale) / 2), end_dir, saber.origin);
		VectorCopy(end_dir, saber.axis[0]);
		saber.reType = RT_SABER_GLOW;
		saber.customShader = glow;
		if (color < SABER_RGB)
			saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff * effectalpha;
		else {
			for (i = 0; i < 3; i++)
				saber.shaderRGBA[i] = rgb[i] * effectalpha;
			saber.shaderRGBA[3] = 255 * effectalpha;
		}
		trap->R_AddRefEntityToScene(&saber/*, cnum*/);
	}

	// Do the hot core
	if (end_len < 1.0f) // NicJK: a still tip has no edge to draw (a zero-length line here faced any way, frame to frame)
		return;
	VectorMA(blade_tip, end_len, end_dir, saber.origin);
	VectorMA(blade_tip, -0.1f, end_dir, saber.oldorigin);

	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		saber.customShader = cgs.media.ShaderSaberEndblack;
	}
	else {
		saber.customShader = cgs.media.ShaderSaberEnd;
	}
	saber.reType = RT_LINE;

	// NicJK: the tip edge's width grows smoothly with the tip's movement, 1x the core at 3 units to 5x at 25 (it jumped:
	// 1x -> 0.6x at 3 units and 1.8x -> 5x at 9, so a swaying or steadily moving blade flickered at the tip)
	if (end_len <= 3.0f)
		AngleScale = 1.0f;
	else if (end_len >= 25.0f)
		AngleScale = 5.0f;
	else
		AngleScale = 1.0f + (end_len - 3.0f) * (4.0f / 22.0f);

	if (end_len > 0.001f) // (a still blade: end_len 0 - no division by it)
		AngleScale -= (((DisDif / end_len) * (DisDif / end_len)) * AngleScale);

	if (AngleScale < 0.01)
		AngleScale = 0.0;

	saber.radius = (coreradius * AngleScale);
	saber.saberLength = end_len;

	saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
	if (color == SABER_BLACK || color == SABER_REDBLACK) {
		// Explicit black for black sabers
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = 0;  // Black RGB
		saber.shaderRGBA[3] = 255;  // Full alpha
	}
	else if (color < SABER_RGB) {
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
	}
	else {
		for (i = 0; i < 3; i++)
			saber.shaderRGBA[i] = rgb[i];
		saber.shaderRGBA[3] = 255;
	}
	sbak = saber;
	trap->R_AddRefEntityToScene(&saber/*, cnum*/);

	if (color >= SABER_RGB) {
		sbak.customShader = cgs.media.ShaderSaberEndRGB;
		saber.reType = RT_LINE;
		saber.shaderTexCoord[0] = saber.shaderTexCoord[1] = 1.0f;
		saber.shaderRGBA[0] = saber.shaderRGBA[1] = saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;
		saber.radius = (coreradius * AngleScale);
		saber.saberLength = end_len;
		trap->R_AddRefEntityToScene(&sbak/*, cnum*/);
	}
} // Niksata Edit

//--------------------------------------------------------------
// CG_GetTagWorldPosition
//
// Can pass in NULL for the axis
//--------------------------------------------------------------
void CG_GetTagWorldPosition( refEntity_t *model, char *tag, vec3_t pos, matrix3_t axis )
{
	orientation_t	orientation;
	int i = 0;

	// Get the requested tag
	trap->R_LerpTag( &orientation, model->hModel, model->oldframe, model->frame,
		1.0f - model->backlerp, tag );

	VectorCopy( model->origin, pos );
	for ( i = 0 ; i < 3 ; i++ )
	{
		VectorMA( pos, orientation.origin[i], model->axis[i], pos );
	}

	if ( axis )
	{
		MatrixMultiply( orientation.axis, model->axis, axis );
	}
}

#define	MAX_MARK_FRAGMENTS	128
#define	MAX_MARK_POINTS		384
extern markPoly_t *CG_AllocMark();

void CG_CreateSaberMarks( vec3_t start, vec3_t end, vec3_t normal )
{
//	byte			colors[4];
	int				i, j;
	int				numFragments;
	matrix3_t		axis;
	vec3_t			originalPoints[4], mid;
	vec3_t			markPoints[MAX_MARK_POINTS], projection;
	polyVert_t		*v, verts[MAX_VERTS_ON_POLY];
	markPoly_t		*mark;
	markFragment_t	markFragments[MAX_MARK_FRAGMENTS], *mf;

	float	radius = 0.65f;

	if ( !cg_marks.integer )
	{
		return;
	}

	VectorSubtract( end, start, axis[1] );
	VectorNormalize( axis[1] );

	// create the texture axis
	VectorCopy( normal, axis[0] );
	CrossProduct( axis[1], axis[0], axis[2] );

	// create the full polygon that we'll project
	for ( i = 0 ; i < 3 ; i++ )
	{	// stretch a bit more in the direction that we are traveling in...  debateable as to whether this makes things better or worse
		originalPoints[0][i] = start[i] - radius * axis[1][i] - radius * axis[2][i];
		originalPoints[1][i] = end[i] + radius * axis[1][i] - radius * axis[2][i];
		originalPoints[2][i] = end[i] + radius * axis[1][i] + radius * axis[2][i];
		originalPoints[3][i] = start[i] - radius * axis[1][i] + radius * axis[2][i];
	}

	VectorScale( normal, -1, projection );

	// get the fragments
	numFragments = trap->R_MarkFragments( 4, (const float (*)[3])originalPoints,
					projection, MAX_MARK_POINTS, markPoints[0], MAX_MARK_FRAGMENTS, markFragments );

	for ( i = 0, mf = markFragments ; i < numFragments ; i++, mf++ )
	{
		// we have an upper limit on the complexity of polygons that we store persistantly
		if ( mf->numPoints > MAX_VERTS_ON_POLY )
		{
			mf->numPoints = MAX_VERTS_ON_POLY;
		}

		for ( j = 0, v = verts ; j < mf->numPoints ; j++, v++ )
		{
			vec3_t delta;

			// Set up our texture coords, this may need some work
			VectorCopy( markPoints[mf->firstPoint + j], v->xyz );
			VectorAdd( end, start, mid );
			VectorScale( mid, 0.5f, mid );
			VectorSubtract( v->xyz, mid, delta );

			v->st[0] = 0.5 + DotProduct( delta, axis[1] ) * (0.05f + Q_flrand(0.0f, 1.0f) * 0.03f);
			v->st[1] = 0.5 + DotProduct( delta, axis[2] ) * (0.15f + Q_flrand(0.0f, 1.0f) * 0.05f);
		}

		if (cg_saberDynamicMarks.integer)
		{
			int i = 0;
			int i_2 = 0;
			addpolyArgStruct_t apArgs;
			vec3_t x;

			memset (&apArgs, 0, sizeof(apArgs));

			while (i < 4)
			{
				while (i_2 < 3)
				{
					apArgs.p[i][i_2] = verts[i].xyz[i_2];

					i_2++;
				}

				i_2 = 0;
				i++;
			}

			i = 0;
			i_2 = 0;

			while (i < 4)
			{
				while (i_2 < 2)
				{
					apArgs.ev[i][i_2] = verts[i].st[i_2];

					i_2++;
				}

				i_2 = 0;
				i++;
			}

			//When using addpoly, having a situation like this tends to cause bad results.
			//(I assume it doesn't like trying to draw a polygon over two planes and extends
			//the vertex out to some odd value)
			VectorSubtract(apArgs.p[0], apArgs.p[3], x);
			if (VectorLength(x) > 3.0f)
			{
				return;
			}

			apArgs.numVerts = mf->numPoints;
			VectorCopy(vec3_origin, apArgs.vel);
			VectorCopy(vec3_origin, apArgs.accel);

			apArgs.alpha1 = 1.0f;
			apArgs.alpha2 = 0.0f;
			apArgs.alphaParm = 255.0f;

			VectorSet(apArgs.rgb1, 0.0f, 0.0f, 0.0f);
			VectorSet(apArgs.rgb2, 0.0f, 0.0f, 0.0f);

			apArgs.rgbParm = 0.0f;

			apArgs.bounce = 0;
			apArgs.motionDelay = 0;
			apArgs.killTime = cg_saberDynamicMarkTime.integer;
			apArgs.shader = cgs.media.rivetMarkShader;
			apArgs.flags = 0x08000000|0x00000004;

			trap->FX_AddPoly(&apArgs);

			apArgs.shader = cgs.media.mSaberDamageGlow;
			apArgs.rgb1[0] = 215 + Q_flrand(0.0f, 1.0f) * 40.0f;
			apArgs.rgb1[1] = 96 + Q_flrand(0.0f, 1.0f) * 32.0f;
			apArgs.rgb1[2] = apArgs.alphaParm = Q_flrand(0.0f, 1.0f)*15.0f;

			apArgs.rgb1[0] /= 255;
			apArgs.rgb1[1] /= 255;
			apArgs.rgb1[2] /= 255;
			VectorCopy(apArgs.rgb1, apArgs.rgb2);

			apArgs.killTime = 100;

			trap->FX_AddPoly(&apArgs);
		}
		else
		{
			// save it persistantly, do burn first
			mark = CG_AllocMark();
			mark->time = cg.time;
			mark->alphaFade = qtrue;
			mark->markShader = cgs.media.rivetMarkShader;
			mark->poly.numVerts = mf->numPoints;
			mark->color[0] = mark->color[1] = mark->color[2] = mark->color[3] = 255;
			memcpy( mark->verts, verts, mf->numPoints * sizeof( verts[0] ) );

			// And now do a glow pass
			// by moving the start time back, we can hack it to fade out way before the burn does
			mark = CG_AllocMark();
			mark->time = cg.time - 8500;
			mark->alphaFade = qfalse;
			mark->markShader = cgs.media.mSaberDamageGlow;
			mark->poly.numVerts = mf->numPoints;
			mark->color[0] = 215 + Q_flrand(0.0f, 1.0f) * 40.0f;
			mark->color[1] = 96 + Q_flrand(0.0f, 1.0f) * 32.0f;
			mark->color[2] = mark->color[3] = Q_flrand(0.0f, 1.0f)*15.0f;
			memcpy( mark->verts, verts, mf->numPoints * sizeof( verts[0] ) );
		}
	}
}

qboolean CG_G2TraceCollide(trace_t *tr, vec3_t const mins, vec3_t const maxs, const vec3_t lastValidStart, const vec3_t lastValidEnd)
{
	G2Trace_t		G2Trace;
	centity_t		*g2Hit;
	vec3_t			angles;
	int				tN = 0;
	float			fRadius = 0.0f;

	if (mins && maxs &&
		(mins[0] || maxs[0]))
	{
		fRadius=(maxs[0]-mins[0])/2.0f;
	}

	memset (&G2Trace, 0, sizeof(G2Trace));

	while (tN < MAX_G2_COLLISIONS)
	{
		G2Trace[tN].mEntityNum = -1;
		tN++;
	}
	g2Hit = &cg_entities[tr->entityNum];

	if (g2Hit && g2Hit->ghoul2)
	{
		angles[ROLL] = angles[PITCH] = 0;
		angles[YAW] = g2Hit->lerpAngles[YAW];

		if (com_optvehtrace.integer &&
			g2Hit->currentState.eType == ET_NPC &&
			g2Hit->currentState.NPC_class == CLASS_VEHICLE &&
			g2Hit->m_pVehicle)
		{
			trap->G2API_CollisionDetectCache ( G2Trace, g2Hit->ghoul2, angles, g2Hit->lerpOrigin, cg.time, g2Hit->currentState.number, (float *)lastValidStart, (float *)lastValidEnd, g2Hit->modelScale, 0, cg_g2TraceLod.integer, fRadius );
		}
		else
		{
			trap->G2API_CollisionDetect ( G2Trace, g2Hit->ghoul2, angles, g2Hit->lerpOrigin, cg.time, g2Hit->currentState.number, (float *)lastValidStart, (float *)lastValidEnd, g2Hit->modelScale, 0, cg_g2TraceLod.integer, fRadius );
		}

		if (G2Trace[0].mEntityNum != g2Hit->currentState.number)
		{
			tr->fraction = 1.0f;
			tr->entityNum = ENTITYNUM_NONE;
			tr->startsolid = 0;
			tr->allsolid = 0;
			return qfalse;
		}
		else
		{ //Yay!
			VectorCopy(G2Trace[0].mCollisionPosition, tr->endpos);
			VectorCopy(G2Trace[0].mCollisionNormal, tr->plane.normal);
			return qtrue;
		}
	}

	return qfalse;
}

void CG_G2SaberEffects(vec3_t start, vec3_t end, centity_t *owner)
{
	trace_t trace;
	vec3_t startTr;
	vec3_t endTr;
	qboolean backWards = qfalse;
	qboolean doneWithTraces = qfalse;

	while (!doneWithTraces)
	{
		if (!backWards)
		{
			VectorCopy(start, startTr);
			VectorCopy(end, endTr);
		}
		else
		{
			VectorCopy(end, startTr);
			VectorCopy(start, endTr);
		}

		CG_Trace( &trace, startTr, NULL, NULL, endTr, owner->currentState.number, MASK_PLAYERSOLID );

		if (trace.entityNum < MAX_CLIENTS)
		{ //hit a client..
			CG_G2TraceCollide(&trace, NULL, NULL, startTr, endTr);

			if (trace.entityNum != ENTITYNUM_NONE)
			{ //it succeeded with the ghoul2 trace
				if (cg_fleshSparks.integer)
					trap->FX_PlayEffectID( cgs.effects.mSaberBloodSparks, trace.endpos, trace.plane.normal, -1, -1, qfalse );
				{	// NicJK: a weapon with its own hit sounds (a sword) makes those, not a lightsaber's
					const clientInfo_t *oci = ( owner->currentState.number < MAX_CLIENTS ) ? &cgs.clientinfo[owner->currentState.number] : NULL;
					qhandle_t hs = ( oci && oci->infoValid && oci->saber[0].hitSound[0] ) ? oci->saber[0].hitSound[Q_irand( 0, 2 )] : 0;
					trap->S_StartSound(trace.endpos, trace.entityNum, CHAN_AUTO, hs ? hs : trap->S_RegisterSound(va("sound/weapons/saber/saberhit%i.wav", Q_irand(1, 3))));
				}
			}
		}

		if (!backWards)
		{
			backWards = qtrue;
		}
		else
		{
			doneWithTraces = qtrue;
		}
	}
}

#define CG_MAX_SABER_COMP_TIME 400 //last registered saber entity hit must match within this many ms for the client effect to take place.

void CG_AddGhoul2Mark(int shader, float size, vec3_t start, vec3_t end, int entnum,
					  vec3_t entposition, float entangle, void *ghoul2, vec3_t scale, int lifeTime)
{
	SSkinGoreData goreSkin;

	assert(ghoul2);

	memset ( &goreSkin, 0, sizeof(goreSkin) );

	if (trap->G2API_GetNumGoreMarks(ghoul2, 0) >= cg_ghoul2Marks.integer)
	{ //you've got too many marks already
		return;
	}

	goreSkin.growDuration = -1; // default expandy time
	goreSkin.goreScaleStartFraction = 1.0; // default start scale
	goreSkin.frontFaces = qtrue;
	goreSkin.backFaces = qtrue;
	goreSkin.lifeTime = lifeTime; //last randomly 10-20 seconds
	/*
	if (lifeTime)
	{
		goreSkin.fadeOutTime = lifeTime*0.1; //default fade duration is relative to lifetime.
	}
	goreSkin.fadeRGB = qtrue; //fade on RGB instead of alpha (this depends on the shader really, modify if needed)
	*/
	//rwwFIXMEFIXME: fade has sorting issues with other non-fading decals, disabled until fixed

	goreSkin.baseModelOnly = qfalse;

	goreSkin.currentTime = cg.time;
	goreSkin.entNum      = entnum;
	goreSkin.SSize		 = size;
	goreSkin.TSize		 = size;
	goreSkin.theta		 = flrand(0.0f,6.28f);
	goreSkin.shader		 = shader;

	if (!scale[0] && !scale[1] && !scale[2])
	{
		VectorSet(goreSkin.scale, 1.0f, 1.0f, 1.0f);
	}
	else
	{
		VectorCopy(goreSkin.scale, scale);
	}

	VectorCopy (start, goreSkin.hitLocation);

	VectorSubtract(end, start, goreSkin.rayDirection);
	if (VectorNormalize(goreSkin.rayDirection)<.1f)
	{
		return;
	}

	VectorCopy ( entposition, goreSkin.position );
	goreSkin.angles[YAW] = entangle;

	trap->G2API_AddSkinGore(ghoul2, &goreSkin);
}

void CG_SaberCompWork(vec3_t start, vec3_t end, centity_t *owner, int saberNum, int bladeNum)
{
	trace_t trace;
	vec3_t startTr;
	vec3_t endTr;
	qboolean backWards = qfalse;
	qboolean doneWithTraces = qfalse;
	qboolean doEffect = qfalse;
	clientInfo_t *client = NULL;

	if ((cg.time - owner->serverSaberHitTime) > CG_MAX_SABER_COMP_TIME)
	{
		return;
	}

	if (cg.time == owner->serverSaberHitTime)
	{ //don't want to do it the same frame as the server hit, to avoid burst effect concentrations every x ms.
		return;
	}

	while (!doneWithTraces)
	{
		if (!backWards)
		{
			VectorCopy(start, startTr);
			VectorCopy(end, endTr);
		}
		else
		{
			VectorCopy(end, startTr);
			VectorCopy(start, endTr);
		}

		CG_Trace( &trace, startTr, NULL, NULL, endTr, owner->currentState.number, MASK_PLAYERSOLID );

		if (trace.entityNum == owner->serverSaberHitIndex)
		{ //this is the guy the server says we last hit, so continue.
			if (cg_entities[trace.entityNum].ghoul2)
			{ //If it has a g2 instance, do the proper ghoul2 checks
				CG_G2TraceCollide(&trace, NULL, NULL, startTr, endTr);

				if (trace.entityNum != ENTITYNUM_NONE)
				{ //it succeeded with the ghoul2 trace
					doEffect = qtrue;

					if (cg_ghoul2Marks.integer)
					{
						vec3_t ePos;
						centity_t *trEnt = &cg_entities[trace.entityNum];

						if (trEnt->ghoul2)
						{
							if (trEnt->currentState.eType != ET_NPC ||
								trEnt->currentState.NPC_class != CLASS_VEHICLE ||
								!trEnt->m_pVehicle ||
								trEnt->m_pVehicle->m_pVehicleInfo->type != VH_FIGHTER)
							{ //don't do on fighters cause they have crazy full axial angles
								int weaponMarkShader = 0, markShader = cgs.media.bdecal_saberglow;

								VectorSubtract(endTr, trace.endpos, ePos);
								VectorNormalize(ePos);
								VectorMA(trace.endpos, 4.0f, ePos, ePos);

								if (owner->currentState.eType == ET_NPC)
								{
									client = owner->npcClient;
								}
								else
								{
									client = &cgs.clientinfo[owner->currentState.clientNum];
								}
								if ( client
									&& client->infoValid )
								{
									if ( WP_SaberBladeUseSecondBladeStyle( &client->saber[saberNum], bladeNum ) )
									{
										if ( client->saber[saberNum].g2MarksShader2 )
										{//we have a shader to use instead of the standard mark shader
											markShader = client->saber[saberNum].g2MarksShader2;
										}
										if ( client->saber[saberNum].g2WeaponMarkShader2 )
										{//we have a shader to use as a splashback onto the weapon model
											weaponMarkShader = client->saber[saberNum].g2WeaponMarkShader2;
										}
									}
									else
									{
										if ( client->saber[saberNum].g2MarksShader )
										{//we have a shader to use instead of the standard mark shader
											markShader = client->saber[saberNum].g2MarksShader;
										}
										if ( client->saber[saberNum].g2WeaponMarkShader )
										{//we have a shader to use as a splashback onto the weapon model
											weaponMarkShader = client->saber[saberNum].g2WeaponMarkShader;
										}
									}
								}
								CG_AddGhoul2Mark(markShader, flrand(3.0f, 4.0f),
									trace.endpos, ePos, trace.entityNum, trEnt->lerpOrigin, trEnt->lerpAngles[YAW],
									trEnt->ghoul2, trEnt->modelScale, Q_irand(5000, 10000));
								if ( weaponMarkShader )
								{
									vec3_t splashBackDir;
									VectorScale( ePos, -1 , splashBackDir );
									CG_AddGhoul2Mark(weaponMarkShader, flrand(0.5f, 2.0f),
										trace.endpos, splashBackDir, owner->currentState.clientNum, owner->lerpOrigin, owner->lerpAngles[YAW],
										owner->ghoul2, owner->modelScale, Q_irand(5000, 10000));
								}
							}
						}
					}
				}
			}
			else
			{ //otherwise, we're all set.
				doEffect = qtrue;
			}

			if (doEffect)
			{
				int hitPersonFxID = cgs.effects.mSaberBloodSparks;
				int hitOtherFxID = cgs.effects.mSaberCut;

				if (owner->currentState.eType == ET_NPC)
				{
					client = owner->npcClient;
				}
				else
				{
					client = &cgs.clientinfo[owner->currentState.clientNum];
				}
				if ( client && client->infoValid )
				{
					if ( WP_SaberBladeUseSecondBladeStyle( &client->saber[saberNum], bladeNum ) )
					{//use second blade style values
						if ( client->saber[saberNum].hitPersonEffect2 )
						{
							hitPersonFxID = client->saber[saberNum].hitPersonEffect2;
						}
						if ( client->saber[saberNum].hitOtherEffect2 )
						{//custom hit other effect
							hitOtherFxID = client->saber[saberNum].hitOtherEffect2;
						}
					}
					else
					{//use first blade style values
						if ( client->saber[saberNum].hitPersonEffect )
						{
							hitPersonFxID = client->saber[saberNum].hitPersonEffect;
						}
						if ( client->saber[saberNum].hitOtherEffect )
						{//custom hit other effect
							hitOtherFxID = client->saber[saberNum].hitOtherEffect;
						}
					}
				}
				if (!trace.plane.normal[0] && !trace.plane.normal[1] && !trace.plane.normal[2])
				{ //who cares, just shoot it somewhere.
					trace.plane.normal[1] = 1;
				}

				if (owner->serverSaberFleshImpact)
				{ //do standard player/live ent hit sparks
					if (cg_fleshSparks.integer)
						trap->FX_PlayEffectID( hitPersonFxID, trace.endpos, trace.plane.normal, -1, -1, qfalse );
					//trap->S_StartSound(trace.endpos, trace.entityNum, CHAN_AUTO, trap->S_RegisterSound(va("sound/weapons/saber/saberhit%i.wav", Q_irand(1, 3))));
				}
				else if (cg_fleshSparks.integer)
				{ //do the cut effect
					trap->FX_PlayEffectID( hitOtherFxID, trace.endpos, trace.plane.normal, -1, -1, qfalse );
				}
				doEffect = qfalse;
			}
		}

		/*
		if (!backWards)
		{
			backWards = qtrue;
		}
		else
		{
			doneWithTraces = qtrue;
		}
		*/
		doneWithTraces = qtrue; //disabling backwards tr for now, sometimes it just makes too many effects.
	}
}

#define SABER_TRAIL_TIME	40.0f
#define FX_USE_ALPHA		0x08000000

qboolean BG_SuperBreakWinAnim( int anim );

// NicJK: cg_SFXSabers 5 "Vanilla + SFX Trail" - a trail of its own: it looks exactly like the game's trail (slices from
// where the blade is to where it was, each kept and fading for the move's trail time, saberBlur in the blade's colour),
// but it is drawn whenever the blade moves - stance, running, blocking, turning, transitions - as the SFX trails are,
// not only during attacks. Moves without a trail time of their own use the game's default (SABER_TRAIL_TIME).
static void CG_SaberMotionTrailVanilla( centity_t *cent, clientInfo_t *client, int saberNum, int bladeNum,
	saberTrail_t *trail, const vec3_t org_, const vec3_t end, const vec3_t dir, saber_colors_t scolor, qboolean dontDraw,
	qboolean ahsoka, float tipOffset, float vTip, float vHilt )
{
	effectTrailArgStruct_t fx;
	vec3_t rgb1, tipNow;
	qhandle_t shader;
	float trailDur, diff, oldAlpha;
	const qboolean swordTrail = (qboolean)( ( !WP_SaberBladeUseSecondBladeStyle( &client->saber[saberNum], bladeNum ) && client->saber[saberNum].trailStyle == 1 )
		|| ( WP_SaberBladeUseSecondBladeStyle( &client->saber[saberNum], bladeNum ) && client->saber[saberNum].trailStyle2 == 1 ) );
	int i;

	VectorMA( end, tipOffset, dir, tipNow );	// (where the blade's core ends: the game's blade at end, Ahsoka's 1.5 before -
											//  the game's trail reached 3 past it, which drawn on every small movement showed
											//  as a flickering sliver beyond the tip)

	if ( !trail->lastTime || cg.time < trail->lastTime || cg.time - trail->lastTime > 2000 )
	{ // new, or not drawn for a while: start from here
		VectorCopy( org_, trail->base );
		VectorCopy( tipNow, trail->tip );
		trail->lastTime = cg.time;
		return;
	}
	if ( cg.time <= trail->lastTime + 2 ) // (the game's 2 ms: no flood of tiny slices at very high frame rates)
		return;
	{ // a blade that has barely moved (stance sway) adds no slice: only hairline slivers along the blade would show
		vec3_t dt, db;
		VectorSubtract( tipNow, trail->tip, dt );
		VectorSubtract( org_, trail->base, db );
		if ( VectorLengthSquared( dt ) < 0.25f && VectorLengthSquared( db ) < 0.25f ) {
			trail->lastTime = cg.time;	// (keep the old edge: the next real movement starts its slice from here)
			return;
		}
	}

	// the trail time: the move's own, as the game's trail; moves without one (stance, running, transitions) the default
	trailDur = trail->duration / 5.0f;
	if ( !trailDur )
		trailDur = BG_SuperBreakWinAnim( cent->currentState.torsoAnim ) ? 150.0f : SABER_TRAIL_TIME;

	if ( !dontDraw )
	{
		// the game's trail colours (a hilt's own RGB colour turns it into an RGB blade, as in the game's trail)
#if NEW_SABER_PARMS
		if ( client->saber[saberNum].useCustomRGBColor )
			scolor = SABER_RGB;
#endif
		switch ( scolor ) {
		case SABER_RED:		VectorSet( rgb1, 255.0f, 0.0f, 0.0f ); break;
		case SABER_ORANGE:	VectorSet( rgb1, 255.0f, 64.0f, 0.0f ); break;
		case SABER_YELLOW:	VectorSet( rgb1, 255.0f, 255.0f, 0.0f ); break;
		case SABER_GREEN:	VectorSet( rgb1, 0.0f, 255.0f, 0.0f ); break;
		case SABER_PURPLE:	VectorSet( rgb1, 220.0f, 0.0f, 255.0f ); break;
		case SABER_BLACK:
		case SABER_REDBLACK:	VectorSet( rgb1, 0.0f, 0.0f, 0.0f ); break;
		case SABER_RGB:
#if NEW_SABER_PARMS
			if ( client->saber[saberNum].useCustomRGBColor ) {
				VectorScale( client->saber[saberNum].customRGB, 255.0f, rgb1 );	// (customRGB is 0-1)
				break;
			}
#endif
			if ( cent->currentState.clientNum < MAX_CLIENTS )
				VectorCopy( saberNum == 0 ? cgs.clientinfo[cent->currentState.clientNum].rgb1 : cgs.clientinfo[cent->currentState.clientNum].rgb2, rgb1 );
			else
				VectorSet( rgb1, 0.0f, 64.0f, 255.0f );
			break;
		case SABER_BLUE:
		default:		VectorSet( rgb1, 0.0f, 64.0f, 255.0f ); break;
		}

		// the game's trail shaders
		if ( scolor == SABER_BLACK || scolor == SABER_REDBLACK )
			shader = cgs.media.blackBlurShader;
		else if ( ahsoka && scolor >= SABER_RED && scolor <= SABER_RGB )
			shader = cgs.media.ahsokaTrailShader[scolor];	// (the same trail in the Ahsoka colours: SFX_SabersAhsokaTrail.shader)
		else
			shader = cgs.media.saberBlurShader;
#if NEW_SABER_PARMS
		if ( client->saber[saberNum].customTrailShader )
			shader = client->saber[saberNum].customTrailShader;
#endif
		if ( swordTrail ) {
			shader = cgs.media.swordTrailShader;
			VectorSet( rgb1, 32.0f, 32.0f, 32.0f );	// (the game's faint sword motion trail)
			trailDur *= 2.0f;
		}

		// the game's slice: new hilt end, new tip, old tip, old hilt end; across it the texture slides so the slice
		// fades out over the trail time
		diff = cg.time - trail->lastTime;
		oldAlpha = 1.0f - ( diff / trailDur );
		if ( oldAlpha < 0.0f )
			oldAlpha = 0.0f;

		memset( &fx, 0, sizeof( fx ) );
		VectorCopy( org_, fx.mVerts[0].origin );
		VectorCopy( tipNow, fx.mVerts[1].origin );
		VectorCopy( trail->tip, fx.mVerts[2].origin );
		VectorCopy( trail->base, fx.mVerts[3].origin );
		for ( i = 0; i < 4; i++ ) {
			VectorCopy( rgb1, fx.mVerts[i].rgb );
			fx.mVerts[i].alpha = 255.0f;
		}
		// (along the blade: the texture from vTip at the tip to vHilt at the hilt; the Ahsoka trail textures have the
		//  game's gradient with shorter soft ends, so they cover the whole blade)
		fx.mVerts[0].ST[0] = 0.0f;	fx.mVerts[0].ST[1] = vHilt;	fx.mVerts[0].destST[0] = 1.0f;	fx.mVerts[0].destST[1] = vHilt;
		fx.mVerts[1].ST[0] = 0.0f;	fx.mVerts[1].ST[1] = vTip;	fx.mVerts[1].destST[0] = 1.0f;	fx.mVerts[1].destST[1] = vTip;
		fx.mVerts[2].ST[0] = 1.0f - oldAlpha;	fx.mVerts[2].ST[1] = vTip;
		fx.mVerts[2].destST[0] = 1.0f + fx.mVerts[2].ST[0];	fx.mVerts[2].destST[1] = vTip;
		fx.mVerts[3].ST[0] = 1.0f - oldAlpha;	fx.mVerts[3].ST[1] = vHilt;
		fx.mVerts[3].destST[0] = 1.0f + fx.mVerts[2].ST[0];	fx.mVerts[3].destST[1] = vHilt;
		fx.mShader = shader;
		fx.mKillTime = trailDur;
		fx.mSetFlags = FX_USE_ALPHA;
		trap->FX_AddPrimitive( &fx );
	}

	// always: where the blade is now, so the next slice starts here
	VectorCopy( org_, trail->base );
	VectorCopy( tipNow, trail->tip );
	trail->lastTime = cg.time;
}


// NicJK: /sfxSaberInfo - what the SFX sabers draw for you now: the selected blade style (and a value that is none), its
// size and colour-grade settings (out-of-range values flagged), the trail setting, and per blade of your sabers its
// colour, hilt flags and whether that style's glow / core shaders for the colour are loaded (missing assets).
const char *SaberColorToString( saber_colors_t color ); // bg_saberLoad.c

static const char *CG_SFXStyleName( int v )
{
	switch ( v ) {
	case 0:		return "Vanilla";
	case 5:		return "Vanilla + SFX Trail";
	case 1:		return "TPM";
	case 11:	return "Theatrical TPM";
	case 2:		return "AOTC";
	case 3:		return "ROTS";
	case 4:		return "OT";
	case 44:	return "McQuarrie";
	case 7:		return "Ahsoka";
	default:	return NULL;
	}
}

static float CG_CvarNow( const char *name )
{ // (the live value: a vmCvar is only brought up to date once a frame)
	char buf[64];
	trap->Cvar_VariableStringBuffer( name, buf, sizeof( buf ) );
	return (float)atof( buf );
}

static void CG_SFXSizeLine( const char *label, const char *glowCvar, const char *coreCvar )
{ // (the live values: a vmCvar is only brought up to date once a frame)
	const float glow = CG_CvarNow( glowCvar ), core = CG_CvarNow( coreCvar );
	Com_Printf( "  %s glow size %g%s, core size %g%s\n", label,
		glow, glow < 0.1f ? " (^3below 0.1: drawn at 0.1^7)" : "",
		core, core < 0.1f ? " (^3below 0.1: drawn at 0.1^7)" : "" );
}

void CG_SFXSaberInfo_f( void )
{
	const int v = (int)CG_CvarNow( "cg_SFXSabers" );
	const int trailCv = (int)CG_CvarNow( "cg_saberTrail" );
	const int bluray = (int)CG_CvarNow( "cg_SFXSabersROTSBluray" ), restored = (int)CG_CvarNow( "cg_SFXSabersOTrestored" );
	const char *name = CG_SFXStyleName( v );
	clientInfo_t *ci = &cgs.clientinfo[cg.clientNum];
	int s, b;

	if ( name )
		Com_Printf( "SFX sabers: cg_SFXSabers %i = %s\n", v, name );
	else
		Com_Printf( "SFX sabers: cg_SFXSabers %i = ^3no such style^7 - the game's own blade is drawn (styles: 0, 5, 1, 11, 2, 3, 4, 44, 7)\n", v );
	switch ( v ) {
	case 1: case 11:	CG_SFXSizeLine( "TPM", "cg_SFXSabersGlowSizeTPM", "cg_SFXSabersCoreSizeTPM" ); break;
	case 2:				CG_SFXSizeLine( "AOTC", "cg_SFXSabersGlowSizeAOTC", "cg_SFXSabersCoreSizeAOTC" ); break;
	case 3:				CG_SFXSizeLine( "ROTS", "cg_SFXSabersGlowSizeROTS", "cg_SFXSabersCoreSizeROTS" );
		Com_Printf( "  colour grade: %s (cg_SFXSabersROTSBluray %i)\n", bluray == 1 ? "Blu-ray" : "4K", bluray );
		break;
	case 4:				CG_SFXSizeLine( "OT", "cg_SFXSabersGlowSizeOT", "cg_SFXSabersCoreSizeOT" );
		Com_Printf( "  colour grade: %s (cg_SFXSabersOTrestored %i)\n", restored == 1 ? "restored" : "Special Edition 4K", restored );
		break;
	case 44:			CG_SFXSizeLine( "McQuarrie", "cg_SFXSabersGlowSizeMcquarrie", "cg_SFXSabersCoreSizeMcquarrie" ); break;
	case 7:				CG_SFXSizeLine( "Ahsoka", "cg_SFXSabersGlowSizeAhsoka", "cg_SFXSabersCoreSizeAhsoka" ); break;
	default: break;
	}
	if ( v == 0 )
		Com_Printf( "  trail: the game's (cg_saberTrail %i: %s)\n", trailCv, trailCv ? "in attacks" : "off" );
	else if ( v == 5 || v == 7 )
		Com_Printf( "  trail: the game's trail drawn whenever the blade moves%s (cg_saberTrail %i%s)\n", v == 7 ? ", Ahsoka colours" : "",
			trailCv, ( v == 5 && !trailCv ) ? ": off" : "" );
	else if ( name )
		Com_Printf( "  trail: the film style's own, always drawn (cg_saberTrail %i has no effect on it)\n", trailCv );

	if ( !ci->infoValid ) {
		Com_Printf( "  (no player info yet)\n" );
		return;
	}
	for ( s = 0; s < MAX_SABERS; s++ ) {
		saberInfo_t *sab = &ci->saber[s];
		if ( !sab->model[0] || !sab->numBlades )
			continue;
		for ( b = 0; b < sab->numBlades; b++ ) {
			const saber_colors_t c = sab->blade[b].color;
			const qboolean noTrail = (qboolean)( ( !WP_SaberBladeUseSecondBladeStyle( sab, b ) && sab->trailStyle > 1 )
				|| ( WP_SaberBladeUseSecondBladeStyle( sab, b ) && sab->trailStyle2 > 1 ) );
			const char *cn = SaberColorToString( c );
			Com_Printf( "  saber %i (%s) blade %i: colour %s%s%s%s%s\n", s + 1, sab->name, b + 1, cn ? cn : va( "%i", c ),
				noTrail ? ", ^3the hilt has no trail^7" : "",
				sab->useCustomRGBColor ? va( ", hilt colour %i %i %i", (int)( sab->customRGB[0] * 255 ), (int)( sab->customRGB[1] * 255 ), (int)( sab->customRGB[2] * 255 ) ) : "",
				sab->customGlowShader ? ", hilt glow shader" : "", sab->customTrailShader ? ", hilt trail shader" : "" );
		}
	}
	if ( v == 7 ) {
		for ( b = SABER_RED; b <= SABER_RGB; b++ ) {
			if ( !cgs.media.ahsokaTrailShader[b] || cgs.media.ahsokaTrailShader[b] == cgs.media.whiteShader )
				Com_Printf( "  ^3Ahsoka trail shader for colour %i is missing^7 (shaders/SFX_SabersAhsokaTrail.shader in japro-assets.pk3)\n", b );
		}
	}
}

void CG_AddSaberBlade( centity_t *cent, centity_t *scent, refEntity_t *saber, int renderfx, int modelIndex, int saberNum, int bladeNum, vec3_t origin, vec3_t angles, qboolean fromSaber, qboolean dontDraw)
{
	qboolean m2fxSheathed = qfalse;
	const int rotsHand = CG_RotsHand( cent, saberNum );		// NicJK: 2 and 3 for the lower hands of Grievous
	const int trailMove = CG_RotsTrailMove( cent, rotsHand );	// NicJK: the move, but a ROTS fighter's script says when the trail is on
	float plainRadius;
	vec3_t	org_, end, v, rgb1,
			axis_[3] = {{0,0,0}, {0,0,0}, {0,0,0}};	// shut the compiler up
	trace_t	trace;
	int i = 0;
	int trailDur;
	float saberLen;
	float diff;
	clientInfo_t *client;
	centity_t *saberEnt;
	saberTrail_t *saberTrail = 0;
	mdxaBone_t	boltMatrix;
	vec3_t futureAngles;
	effectTrailArgStruct_t fx;
	int scolor = 0;
	int	useModelIndex = 0;
	qboolean sfxSabers = (cg_saberTrail.integer == 3 || cg_saberTrail.integer == -3);

	if (cent->currentState.eType == ET_NPC)
	{
		client = cent->npcClient;
		assert(client);
	}
	else
	{
		client = &cgs.clientinfo[cent->currentState.number];
	}

	saberEnt = &cg_entities[cent->currentState.saberEntityNum];
	saberLen = client->saber[saberNum].blade[bladeNum].length;
	if ( ( cent->currentState.eFlags & EF_ROTS_COMBAT ) && cent->currentState.iModelScale > 0 ) {
		saberLen *= cent->currentState.iModelScale / 100.0f;	// NicJK: the blade of a ROTS fighter grows with him, as in the original; so do his hits
	}

	if (saberLen <= 0 && !dontDraw)
	{ //don't bother then.
		// NicJK: a WoW weapon (WoW emitter data, <model>.m2fx) keeps its glow and particles when it is sheathed,
		// as in WoW: only its emitters are run below, no blade
		if ( !CG_M2FX_Active( CG_M2FX_ForModel( client->saber[saberNum].model ) ) ) {
			return;
		}
		m2fxSheathed = qtrue;
	}

	if ((cgs.jcinfo2 & JAPRO_CINFO2_WTTRIBES) && !(cg.predictedPlayerState.stats[STAT_RACEMODE]))
		saberLen = 56;
		//Com_Printf("SaberLen is %i\n", saberLen);

	futureAngles[YAW] = angles[YAW];
	futureAngles[PITCH] = angles[PITCH];
	futureAngles[ROLL] = angles[ROLL];


	if ( fromSaber )
	{
		useModelIndex = 0;
	}
	else
	{
		useModelIndex = saberNum+1;
	}
	//Assume bladeNum is equal to the bolt index because bolts should be added in order of the blades.
	//if there is an effect on this blade, play it
	// (a saber whose model comes with WoW emitter data, <model>.m2fx, plays that instead: cg_m2fx.c)
	if ( !cl_paused.integer && !CG_M2FX_Active( CG_M2FX_ForModel( client->saber[saberNum].model ) ) ) {
		if ( !WP_SaberBladeUseSecondBladeStyle( &client->saber[saberNum], bladeNum )
				&& client->saber[saberNum].bladeEffect )
		{
			trap->FX_PlayBoltedEffectID(client->saber[saberNum].bladeEffect, scent->lerpOrigin,
				scent->ghoul2, bladeNum, scent->currentState.number, useModelIndex, -1, qfalse);
		}
		else if ( WP_SaberBladeUseSecondBladeStyle( &client->saber[saberNum], bladeNum )
				&& client->saber[saberNum].bladeEffect2 )
		{
			trap->FX_PlayBoltedEffectID(client->saber[saberNum].bladeEffect2, scent->lerpOrigin,
				scent->ghoul2, bladeNum, scent->currentState.number, useModelIndex, -1, qfalse);
		}
	}
	//get the boltMatrix
	trap->G2API_GetBoltMatrix(scent->ghoul2, useModelIndex, bladeNum, &boltMatrix, futureAngles, origin, cg.time, cgs.gameModels, scent->modelScale);

	// WoW emitters of the saber model, attached to this blade tag (cg_m2fx.c)
	if ( !cl_paused.integer ) {
		int m2fx = CG_M2FX_ForModel( client->saber[saberNum].model );
		if ( CG_M2FX_Active( m2fx ) ) {
			int part;

			// the saber model's own loop, when it has moving parts
			CG_M2FX_ModelAnim( m2fx, scent->ghoul2, useModelIndex, ( scent->currentState.number << 6 ) | ( saberNum << 4 ) );
			part = CG_M2FX_PartForBolt( m2fx, va( "*blade%d", bladeNum + 1 ) );
			if ( part >= 0 ) {
				vec3_t	m2Origin, m2Axis[3];
				int		r;
				// a tag made by wow.export: its matrix columns are (-y, -z, x) of the model (measured in game)
				for ( r = 0; r < 3; r++ ) {
					m2Origin[r] = boltMatrix.matrix[r][3];
					m2Axis[0][r] = boltMatrix.matrix[r][2];
					m2Axis[1][r] = -boltMatrix.matrix[r][0];
					m2Axis[2][r] = -boltMatrix.matrix[r][1];
				}
				CG_M2FX_Run( m2fx, part, ( scent->currentState.number << 6 ) | ( saberNum << 4 ) | bladeNum, m2Origin, m2Axis );
			}
		}
	}
	if ( m2fxSheathed ) {
		return;	// sheathed WoW weapon: emitters only
	}

	// work the matrix axis stuff into the original axis and origins used.
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, org_);
	BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, axis_[0]);

	if ( saberLen > 0 && !dontDraw )
	{	// NicJK: SWTOR's effects on a saber follow this blade (cg_swtorfx.c)
		vec3_t side;
		BG_GiveMeVectorFromMatrix( &boltMatrix, POSITIVE_X, side );
		CG_SwtorFx_Blade( cent->currentState.number, saberNum, bladeNum, org_, axis_[0], side );
	}

	if (!fromSaber && saberEnt && !cent->currentState.saberInFlight)
	{
		VectorCopy(org_, saberEnt->currentState.pos.trBase);

		VectorCopy(axis_[0], saberEnt->currentState.apos.trBase);
	}

	VectorMA( org_, saberLen, axis_[0], end );

	VectorAdd( end, axis_[0], end );

	if (cent->currentState.eType == ET_NPC)
	{
		if (cent->currentState.boltToPlayer)
		{
			if (saberNum == 0)
			{
				scolor = (cent->currentState.boltToPlayer & 0x07) - 1;
			}
			else
			{
				scolor = ((cent->currentState.boltToPlayer & 0x38) >> 3) - 1;
			}
		}
		else
		{
			scolor = client->saber[saberNum].blade[bladeNum].color;
		}
	}
	else
	{
		if (saberNum == 0)
		{
			if (cg_saberStaffMultiColor.integer && bladeNum >= 1)
				scolor = client->icolor2;
			else
				scolor = client->icolor1;
		}
		else
		{
			scolor = client->icolor2;
		}
	}

	if (cgs.gametype >= GT_TEAM &&
		cgs.gametype != GT_SIEGE &&
		!cgs.jediVmerc &&
		cent->currentState.eType != ET_NPC)
	{
		if (client->team == TEAM_RED && (cg_saberTeamColors.integer || scolor == SABER_BLUE || scolor > SABER_PURPLE))
		{
			scolor = SABER_RED;
		}
		else if (client->team == TEAM_BLUE && (cg_saberTeamColors.integer || scolor == SABER_RED || scolor > SABER_PURPLE))
		{
			scolor = SABER_BLUE;
		}
	}

	scolor = ClampSaberColor(scolor);

#if NEW_SABER_PARMS
	if (client->saber[saberNum].useCustomRGBColor) {
		scolor = SABER_RGB;
	}
#endif

	if (!cg_saberContact.integer)
	{ //if we don't have saber contact enabled, just add the blade and don't care what it's touching
		goto CheckTrail;
	}

	if (!dontDraw)
	{
		// the blade's base-to-tip world trace: the compensation below and the wall-mark loop used to trace it twice
		trace_t bladeTrace;
		CG_Trace( &bladeTrace, org_, NULL, NULL, end, ENTITYNUM_NONE, MASK_SOLID );

		if (cg_saberModelTraceEffect.integer)
		{
			CG_G2SaberEffects(org_, end, cent);
		}
		else if (cg_saberClientVisualCompensation.integer)
		{
			trace = bladeTrace;

			if (trace.fraction != 1)
			{ //nudge the endpos a very small amount from the beginning to the end, so the comp trace hits at the end.
			//I'm only bothering with this because I want to do a backwards trace too in the comp trace, so if the
			//blade is sticking through a player or something the standard trace doesn't it, it will make sparks
			//on each side.
				vec3_t seDif;

				VectorSubtract(trace.endpos, org_, seDif);
				VectorNormalize(seDif);
				trace.endpos[0] += seDif[0]*0.1f;
				trace.endpos[1] += seDif[1]*0.1f;
				trace.endpos[2] += seDif[2]*0.1f;
			}

			if (client->saber[saberNum].blade[bladeNum].storageTime < cg.time)
			{ //debounce it in case our framerate is absurdly high. Using storageTime since it's not used for anything else in the client.
				CG_SaberCompWork(org_, trace.endpos, cent, saberNum, bladeNum);

				client->saber[saberNum].blade[bladeNum].storageTime = cg.time + 5;
			}
		}

		for ( i = 0; i < 1; i++ )//was 2 because it would go through architecture and leave saber trails on either side of the brush - but still looks bad if we hit a corner, blade is still 8 longer than hit
		{
			if ( i )
			{//tracing from end to base
				CG_Trace( &trace, end, NULL, NULL, org_, ENTITYNUM_NONE, MASK_SOLID );
			}
			else
			{//tracing from base to end (traced once above)
				trace = bladeTrace;
			}

			if ( trace.fraction < 1.0f )
			{
				vec3_t trDir;
				VectorCopy(trace.plane.normal, trDir);
				if (!trDir[0] && !trDir[1] && !trDir[2])
				{
					trDir[1] = 1;
				}

				if ( (client->saber[saberNum].saberFlags2&SFL2_NO_WALL_MARKS) )
				{//don't actually draw the marks/impact effects
				}
				else
				{
					if (!(trace.surfaceFlags & SURF_NOIMPACT) ) // never spark on sky
					{
						trap->FX_PlayEffectID( cgs.effects.mSparks, trace.endpos, trDir, -1, -1, qfalse );
					}
				}

				//Stop saber? (it wouldn't look right if it was stuck through a thin wall and unable to hurt players on the other side)
				VectorSubtract(org_, trace.endpos, v);
				saberLen = VectorLength(v);

				VectorCopy(trace.endpos, end);

				if ( (client->saber[saberNum].saberFlags2&SFL2_NO_WALL_MARKS) )
				{//don't actually draw the marks
				}
				else
				{//draw marks if we hit a wall
					// All I need is a bool to mark whether I have a previous point to work with.
					//....come up with something better..
					if ( client->saber[saberNum].blade[bladeNum].trail.haveOldPos[i] )
					{
						if ( trace.entityNum == ENTITYNUM_WORLD || cg_entities[trace.entityNum].currentState.eType == ET_TERRAIN || (cg_entities[trace.entityNum].currentState.eFlags & EF_PERMANENT) )
						{//only put marks on architecture
							float markDistance = Distance(client->saber[saberNum].blade[bladeNum].trail.oldPos[i], trace.endpos);
							if (markDistance > 8.0f)
							{ // Let's do some cool burn/glowing mark bits!!!
								// The old point is stale when the player respawned, was moved or was not drawn for a while with
								// the blade still against something: the mark then ran from there to here, a dark strip tens of
								// metres long hanging on whatever lay along it (two per blade: tip-first and base-first trace).
								// A blade does not travel this far along a surface in one frame, so only shorter marks are drawn.
								if (markDistance < 128.0f)
								CG_CreateSaberMarks( client->saber[saberNum].blade[bladeNum].trail.oldPos[i], trace.endpos, trace.plane.normal );
								// stash point so we can connect-the-dots later
								VectorCopy(trace.endpos, client->saber[saberNum].blade[bladeNum].trail.oldPos[i]);
								VectorCopy(trace.plane.normal, client->saber[saberNum].blade[bladeNum].trail.oldNormal[i]);
							}
							//make a sound
							if ( cg.time - client->saber[saberNum].blade[bladeNum].hitWallDebounceTime >= 100 )
							{//ugh, need to have a real sound debouncer... or do this game-side
								client->saber[saberNum].blade[bladeNum].hitWallDebounceTime = cg.time;
								// NicJK: a weapon with its own wall sounds (a sword) makes those, not a lightsaber's
								trap->S_StartSound ( trace.endpos, -1, CHAN_WEAPON, client->saber[saberNum].bounceSound[0]
									? client->saber[saberNum].bounceSound[Q_irand( 0, 2 )]
									: trap->S_RegisterSound( va("sound/weapons/saber/saberhitwall%i", Q_irand(1, 3)) ) );
							}
						}
					}
					else
					{
						// if we impact next frame, we'll mark a slash mark
						client->saber[saberNum].blade[bladeNum].trail.haveOldPos[i] = qtrue;
		//				CG_ImpactMark( cgs.media.rivetMarkShader, client->saber[saberNum].blade[bladeNum].trail.oldPos[i], client->saber[saberNum].blade[bladeNum].trail.oldNormal[i],
		//						0.0f, 1.0f, 1.0f, 1.0f, 1.0f, qfalse, 1.1f, qfalse );
						// stash point so we can connect-the-dots later
						VectorCopy( trace.endpos, client->saber[saberNum].blade[bladeNum].trail.oldPos[i] );
						VectorCopy( trace.plane.normal, client->saber[saberNum].blade[bladeNum].trail.oldNormal[i] );
					}
				}
			}
			else
			{
				if ( client->saber[saberNum].blade[bladeNum].trail.haveOldPos[i] )
				{
					// Hmmm, no impact this frame, but we have an old point
					// Let's put the mark there, we should use an endcap mark to close the line, but we
					//	can probably just get away with a round mark
	//					CG_ImpactMark( cgs.media.rivetMarkShader, client->saber[saberNum].blade[bladeNum].trail.oldPos[i], client->saber[saberNum].blade[bladeNum].trail.oldNormal[i],
	//							0.0f, 1.0f, 1.0f, 1.0f, 1.0f, qfalse, 1.1f, qfalse );
				}

				// we aren't impacting, so turn off our mark tracking mechanism
				client->saber[saberNum].blade[bladeNum].trail.haveOldPos[i] = qfalse;
			}
		}
	}
CheckTrail:

	if (!cg_saberTrail.integer && (cg_SFXSabers.integer < 1 || cg_SFXSabers.integer == 5)) // Niksata Edit (NicJK: Vanilla + SFX Trail is the game's own blade: its trail goes with cg_saberTrail too)
	{ //don't do the trail in this case
		goto JustDoIt;
	}

	if ((!WP_SaberBladeUseSecondBladeStyle(&client->saber[saberNum], bladeNum) && client->saber[saberNum].trailStyle > 1)
		|| (WP_SaberBladeUseSecondBladeStyle(&client->saber[saberNum], bladeNum) && client->saber[saberNum].trailStyle2 > 1))
	{//don't actually draw the trail at all
		if (cg_SFXSabers.integer == 1 || cg_SFXSabers.integer == 11 || cg_SFXSabers.integer == 2 || cg_SFXSabers.integer == 3 || cg_SFXSabers.integer == 4 || cg_SFXSabers.integer == 44 || cg_SFXSabers.integer == 7)
		{ // NicJK: the SFX blades are drawn from these four points (base, tip, trail tip, trail base): the blade alone
			VectorCopy(org_, fx.mVerts[0].origin);
			VectorMA(end, -1.5f, axis_[0], fx.mVerts[1].origin);
			VectorCopy(fx.mVerts[1].origin, fx.mVerts[2].origin);
			VectorCopy(fx.mVerts[0].origin, fx.mVerts[3].origin);
		}
		goto JustDoIt;
	}

	//FIXME: if trailStyle is 1, use the motion blur instead

	saberTrail = &client->saber[saberNum].blade[bladeNum].trail;
	if (trailMove >= 0 && trailMove < LS_MOVE_MAX)
		saberTrail->duration = saberMoveData[trailMove].trailLength;
	else
		saberTrail->duration = 0;

	if (cg_SFXSabers.integer == 5 || cg_SFXSabers.integer == 7) {
		// NicJK: Vanilla + SFX Trail (the game's blade) and Ahsoka (its own two-colour blade): the game's trail, drawn
		// whenever the blade moves (CG_SaberMotionTrailVanilla)
		if (cg_SFXSabers.integer == 7) {
			// the Ahsoka blade's glow as bright as it was with its SFX trail: by how far the tip moved since the last frame
			vec3_t tipAhsoka, moved;
			VectorMA(end, -1.5f, axis_[0], tipAhsoka);
			VectorSubtract(tipAhsoka, saberTrail->tip, moved);
			cgAhsokaMotionGlow = (saberTrail->lastTime && cg.time - saberTrail->lastTime < 100) ? (VectorLength(moved) + 4.0f) * 0.1f : 0.0f;
			if (cgAhsokaMotionGlow > 1.0f)
				cgAhsokaMotionGlow = 1.0f;
		}
		CG_SaberMotionTrailVanilla(cent, client, saberNum, bladeNum, saberTrail, org_, end, axis_[0], scolor, dontDraw,
			(qboolean)(cg_SFXSabers.integer == 7), cg_SFXSabers.integer == 7 ? -1.5f : 0.0f,
			0.0f, 1.0f);
		if (cg_SFXSabers.integer == 7) {
			// the Ahsoka blade where it is now only: no SFX trail pieces, no SFX fill - the trail above is its trail
			VectorCopy(org_, fx.mVerts[0].origin);
			VectorMA(end, -1.5f, axis_[0], fx.mVerts[1].origin);
			VectorCopy(fx.mVerts[1].origin, fx.mVerts[2].origin);
			VectorCopy(fx.mVerts[0].origin, fx.mVerts[3].origin);
			saberTrail = NULL;
		}
		goto JustDoIt;
	}

	if (cg_SFXSabers.integer < 1) { // Niksata Edit
		if (cent->currentState.saberMove < 0 || cent->currentState.saberMove >= LS_MOVE_MAX) {
#if 0 //defined(_DEBUG)
			trap->Print("ignoring trail for move %i, not in range [0, %i]\n",
				cent->currentState.saberMove, LS_MOVE_MAX - 1
			);
#endif
			goto JustDoIt;
		}

		trailDur = (saberTrail->duration / 5.0f);
		if (!trailDur)
		{ //hmm.. ok, default
			if (BG_SuperBreakWinAnim(cent->currentState.torsoAnim))
			{
				trailDur = 150;
			}
			else
			{
				trailDur = SABER_TRAIL_TIME;
			}
		}

		// if we happen to be timescaled or running in a high framerate situation, we don't want to flood
		//	the system with very small trail slices...but perhaps doing it by distance would yield better results?
		if (cg.time > saberTrail->lastTime + 2 || cg_saberTrail.integer == 2) // 2ms
		{
			if (!dontDraw)
			{
				if ((BG_SuperBreakWinAnim(cent->currentState.torsoAnim) || saberMoveData[trailMove].trailLength > 0 || ((cent->currentState.powerups & (1 << PW_SPEED) && cg_speedTrail.integer)) || (cent->currentState.saberInFlight && saberNum == 0)) && cg.time < saberTrail->lastTime + 2000) // if we have a stale segment, don't draw until we have a fresh one
				{
#if 0
					if (cg_saberTrail.integer == 2 && cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
					{
						polyVert_t	verts[4];

						VectorCopy(org_, verts[0].xyz);
						VectorMA(end, 3.0f, axis_[0], verts[1].xyz);
						VectorCopy(saberTrail->tip, verts[2].xyz);
						VectorCopy(saberTrail->base, verts[3].xyz);

						//tc doesn't even matter since we're just gonna stencil an outline, but whatever.
						verts[0].st[0] = 0;
						verts[0].st[1] = 0;
						verts[0].modulate[0] = 255;
						verts[0].modulate[1] = 255;
						verts[0].modulate[2] = 255;
						verts[0].modulate[3] = 255;

						verts[1].st[0] = 0;
						verts[1].st[1] = 1;
						verts[1].modulate[0] = 255;
						verts[1].modulate[1] = 255;
						verts[1].modulate[2] = 255;
						verts[1].modulate[3] = 255;

						verts[2].st[0] = 1;
						verts[2].st[1] = 1;
						verts[2].modulate[0] = 255;
						verts[2].modulate[1] = 255;
						verts[2].modulate[2] = 255;
						verts[2].modulate[3] = 255;

						verts[3].st[0] = 1;
						verts[3].st[1] = 0;
						verts[3].modulate[0] = 255;
						verts[3].modulate[1] = 255;
						verts[3].modulate[2] = 255;
						verts[3].modulate[3] = 255;

						//don't capture postrender objects (now we'll postrender the saber so it doesn't get in the capture)
						trap->R_SetRefractProp(1.0f, 0.0f, qtrue, qtrue);

						//shader 2 is always the crazy refractive shader.
						trap->R_AddPolyToScene(2, 4, verts);
					}
					else
#endif
					{
						vec3_t	rgb1 = { 255.0f,255.0f,255.0f };
#if _SHITTYLINEFX
						qhandle_t trailShader;//rgb
#endif

#if NEW_SABER_PARMS
						if (client->saber[saberNum].useCustomRGBColor) //set if hilt definition has customRGB colors set
							scolor = SABER_RGB;
#endif
						switch (scolor)
						{
						case SABER_RED:
							VectorSet(rgb1, 255.0f, 0.0f, 0.0f);
							break;
						case SABER_ORANGE:
							VectorSet(rgb1, 255.0f, 64.0f, 0.0f);
							break;
						case SABER_YELLOW:
							VectorSet(rgb1, 255.0f, 255.0f, 0.0f);
							break;
						case SABER_GREEN:
							VectorSet(rgb1, 0.0f, 255.0f, 0.0f);
							break;
						case SABER_BLUE:
						default:
							VectorSet(rgb1, 0.0f, 64.0f, 255.0f);
							break;
						case SABER_PURPLE:
							VectorSet(rgb1, 220.0f, 0.0f, 255.0f);
							break;
#if _SHITTYLINEFX
						case SABER_FLAME1:
						case SABER_ELEC1:
						case SABER_FLAME2:
						case SABER_ELEC2:
#endif
							//rgb
						case SABER_RGB:
						{
							int cnum = cent->currentState.clientNum;
#if NEW_SABER_PARMS
							if (client->saber[saberNum].useCustomRGBColor) {//set if hilt definition has customRGB colors set
								VectorSet(rgb1, client->saber[saberNum].customRGB[0] * 255.0f, client->saber[saberNum].customRGB[1] * 255.0f, client->saber[saberNum].customRGB[2] * 255.0f); // (customRGB is 0-1)
								break;
							}
#endif
							if (cnum < MAX_CLIENTS) {
								clientInfo_t* ci = &cgs.clientinfo[cnum];

								if (saberNum == 0)
									VectorCopy(ci->rgb1, rgb1);
								else
									VectorCopy(ci->rgb2, rgb1);
							}
							else {
								VectorSet(rgb1, 0.0f, 64.0f, 255.0f);
							}
						}
						break;
						//rgb
						case SABER_BLACK:
						case SABER_REDBLACK:
							VectorSet(rgb1, 0.0f, 0.0f, 0.0f);
							break;
						}

						//rgb
						switch (scolor) {
						case SABER_RED:
						case SABER_ORANGE:
						case SABER_YELLOW:
						case SABER_GREEN:
						case SABER_BLUE:
						case SABER_PURPLE:
						case SABER_RGB:
						default:
							trailShader = cgs.media.saberBlurShader;
							break;
#if _SHITTYLINEFX
						case SABER_FLAME1:
							trailShader = cgs.media.rgbSaberTrail2Shader;
							break;
						case SABER_ELEC1:
							trailShader = cgs.media.rgbSaberTrail3Shader;
							break;
						case SABER_FLAME2:
							trailShader = cgs.media.rgbSaberTrail4Shader;
							break;
						case SABER_ELEC2:
							trailShader = cgs.media.rgbSaberTrail5Shader;
							break;
#endif
						case SABER_BLACK:
						case SABER_REDBLACK:
							trailShader = cgs.media.blackBlurShader;
							break;
						}
						//rgb

#if NEW_SABER_PARMS
						if (client->saber[saberNum].customTrailShader)
							trailShader = client->saber[saberNum].customTrailShader;
#endif

						//Here we will use the happy process of filling a struct in with arguments and passing it to a trap function
						//so that we can take the struct and fill in an actual CTrail type using the data within it once we get it
						//into the effects area

						// Go from new muzzle to new end...then to old end...back down to old muzzle...finally
						//	connect back to the new muzzle...this is our trail quad
						VectorCopy(org_, fx.mVerts[0].origin);
						VectorMA(end, 3.0f, axis_[0], fx.mVerts[1].origin);

						VectorCopy(saberTrail->tip, fx.mVerts[2].origin);
						VectorCopy(saberTrail->base, fx.mVerts[3].origin);

						diff = cg.time - saberTrail->lastTime;

						// I'm not sure that clipping this is really the best idea
						//This prevents the trail from showing at all in low framerate situations.
						//if ( diff <= SABER_TRAIL_TIME * 2 )
						if (diff <= 10000)
						{ //don't draw it if the last time is way out of date
							float oldAlpha = 1.0f - (diff / trailDur);

							if (cg_saberTrail.integer == 2 && cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
							{//does other stuff below
							}
							else
							{
								if ((!WP_SaberBladeUseSecondBladeStyle(&client->saber[saberNum], bladeNum) && client->saber[saberNum].trailStyle == 1)
									|| (WP_SaberBladeUseSecondBladeStyle(&client->saber[saberNum], bladeNum) && client->saber[saberNum].trailStyle2 == 1))
								{//motion trail
									fx.mShader = cgs.media.swordTrailShader;
									VectorSet(rgb1, 32.0f, 32.0f, 32.0f); // make the sith sword trail pretty faint
									trailDur *= 2.0f; // stay around twice as long?
								}
								else
								{
									fx.mShader = trailShader;//rgb
								}
								fx.mKillTime = trailDur;
								fx.mSetFlags = FX_USE_ALPHA;
							}

							// New muzzle
							VectorCopy(rgb1, fx.mVerts[0].rgb);
							fx.mVerts[0].alpha = 255.0f;

							fx.mVerts[0].ST[0] = 0.0f;
							fx.mVerts[0].ST[1] = 1.0f;
							fx.mVerts[0].destST[0] = 1.0f;
							fx.mVerts[0].destST[1] = 1.0f;

							// new tip
							VectorCopy(rgb1, fx.mVerts[1].rgb);
							fx.mVerts[1].alpha = 255.0f;

							fx.mVerts[1].ST[0] = 0.0f;
							fx.mVerts[1].ST[1] = 0.0f;
							fx.mVerts[1].destST[0] = 1.0f;
							fx.mVerts[1].destST[1] = 0.0f;

							// old tip
							VectorCopy(rgb1, fx.mVerts[2].rgb);
							fx.mVerts[2].alpha = 255.0f;

							fx.mVerts[2].ST[0] = 1.0f - oldAlpha; // NOTE: this just happens to contain the value I want
							fx.mVerts[2].ST[1] = 0.0f;
							fx.mVerts[2].destST[0] = 1.0f + fx.mVerts[2].ST[0];
							fx.mVerts[2].destST[1] = 0.0f;

							// old muzzle
							VectorCopy(rgb1, fx.mVerts[3].rgb);
							fx.mVerts[3].alpha = 255.0f;

							fx.mVerts[3].ST[0] = 1.0f - oldAlpha; // NOTE: this just happens to contain the value I want
							fx.mVerts[3].ST[1] = 1.0f;
							fx.mVerts[3].destST[0] = 1.0f + fx.mVerts[2].ST[0];
							fx.mVerts[3].destST[1] = 1.0f;

							if (cg_saberTrail.integer == 2 && cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4)
							{
								trap->R_SetRefractionProperties(1.0f, 0.0f, qtrue, qtrue); //don't need to do this every frame.. but..

								if (BG_SaberInAttack(trailMove)
									|| BG_SuperBreakWinAnim(cent->currentState.torsoAnim))
								{ //in attack, strong trail
									fx.mKillTime = 300;
								}
								else
								{ //faded trail
									fx.mKillTime = 40;
								}
								fx.mShader = 2; //2 is always refractive shader
								fx.mSetFlags = FX_USE_ALPHA;
							}
							/*
							else
							{
								fx.mShader = cgs.media.saberBlurShader;
								fx.mKillTime = trailDur;
								fx.mSetFlags = FX_USE_ALPHA;
							}
							*/

							trap->FX_AddPrimitive(&fx);
						}
					}
				}
			}

			// we must always do this, even if we aren't active..otherwise we won't know where to pick up from
			VectorCopy(org_, saberTrail->base);
			VectorMA(end, 3.0f, axis_[0], saberTrail->tip);
			saberTrail->lastTime = cg.time;
		}
	}
	else {
		// SFX Saber trail
		saberTrail->duration = 0;

		if (!saberTrail->lastTime || !saberTrail->inAction
			|| cg.time - saberTrail->lastTime > 100 || cg.time < saberTrail->lastTime) {
			// (new, or not drawn for a while - re-lit, respawned, teleported, back in view, a new map: start over
			//  here, or the first frame reaches back to where the blade was then. The blade is drawn this frame too.)
			VectorCopy(org_, saberTrail->base);
			VectorMA(end, -1.5f, axis_[0], saberTrail->tip);
			VectorCopy(saberTrail->base, saberTrail->dualbase);
			VectorCopy(saberTrail->tip, saberTrail->dualtip);
			saberTrail->lastTime = cg.time;
			saberTrail->inAction = cg.time;
		}
		else if (cg.time > saberTrail->lastTime) {
			float dirlen0, dirlen1, dirlen2, lagscale;
			vec3_t dir0, dir1, dir2;

			VectorCopy(saberTrail->base, saberTrail->dualbase);
			VectorCopy(saberTrail->tip, saberTrail->dualtip);

			VectorCopy(org_, saberTrail->base);
			VectorMA(end, -1.5f, axis_[0], saberTrail->tip);

			VectorSubtract(saberTrail->dualtip, saberTrail->tip, dir0);
			VectorSubtract(saberTrail->dualbase, saberTrail->base, dir1);
			VectorSubtract(saberTrail->dualtip, saberTrail->dualbase, dir2);

			dirlen0 = VectorLength(dir0);
			dirlen1 = VectorLength(dir1);
			dirlen2 = VectorLength(dir2);

			if (trailMove < 0 || trailMove >= LS_MOVE_MAX
				|| saberMoveData[trailMove].trailLength == 0) {
				dirlen0 *= 0.5f;
				dirlen1 *= 0.3f;
			}
			else {
				dirlen0 *= 1.0f;
				dirlen1 *= 0.5f;
			}
			if (CG_RotsTrailOff( cent, rotsHand )) // NicJK: the script of a ROTS fighter has ended it
				dirlen0 = dirlen1 = 0.0f;

			lagscale = (cg.time - saberTrail->lastTime);
			lagscale = 1 - (lagscale * 3 / 200); // Niksata Edit

			if (lagscale < 0.1f)
				lagscale = 0.1f;

			VectorNormalize(dir0);
			VectorNormalize(dir1);

			VectorMA(saberTrail->tip, dirlen0 * lagscale, dir0, saberTrail->dualtip);
			VectorMA(saberTrail->base, dirlen1 * lagscale, dir1, saberTrail->dualbase);
			VectorSubtract(saberTrail->dualtip, saberTrail->dualbase, dir1);
			VectorNormalize(dir1);

			VectorMA(saberTrail->dualbase, dirlen2, dir1, saberTrail->dualtip);

			saberTrail->lastTime = cg.time;
		}

		if (!dontDraw) {
			switch (scolor) {
			case SABER_RED:
				VectorSet(rgb1, 255.0f, 0.0f, 0.0f);
				break;
			case SABER_ORANGE:
				VectorSet(rgb1, 255.0f, 64.0f, 0.0f);
				break;
			case SABER_YELLOW:
				VectorSet(rgb1, 255.0f, 255.0f, 0.0f);
				break;
			case SABER_GREEN:
				VectorSet(rgb1, 0.0f, 255.0f, 0.0f);
				break;
			case SABER_BLUE:
				VectorSet(rgb1, 0.0f, 64.0f, 255.0f);
				break;
			case SABER_PURPLE:
				VectorSet(rgb1, 220.0f, 0.0f, 255.0f);
				break;
			case SABER_RGB:
			{
				int cnum = cent->currentState.clientNum;
#if NEW_SABER_PARMS
				if (client->saber[saberNum].useCustomRGBColor) //set if hilt definition has customRGB colors set
					VectorSet(rgb1, client->saber[saberNum].customRGB[0] * 255.0f, client->saber[saberNum].customRGB[1] * 255.0f, client->saber[saberNum].customRGB[2] * 255.0f); // (customRGB is 0-1)
				else
#endif
					if (cnum < MAX_CLIENTS) {
						clientInfo_t* ci = &cgs.clientinfo[cnum];

						if (saberNum == 0)
							VectorCopy(ci->rgb1, rgb1);
						else
							VectorCopy(ci->rgb2, rgb1);
					}
					else {
						VectorSet(rgb1, 0.0f, 64.0f, 255.0f);
					}
			}
			break;
			case SABER_BLACK:
			case SABER_REDBLACK:
				VectorSet(rgb1, 0.0f, 0.0f, 0.0f);
				break;
			default:
				VectorSet(rgb1, 0.0f, 64.0f, 255.0f);
				break;
			}

			VectorCopy(saberTrail->base, fx.mVerts[0].origin);
			VectorCopy(saberTrail->tip, fx.mVerts[1].origin);
			VectorCopy(saberTrail->dualtip, fx.mVerts[2].origin);
			VectorCopy(saberTrail->dualbase, fx.mVerts[3].origin);
		}
	}

JustDoIt:

	if (dontDraw)
	{
		return;
	}

	if ((client->saber[saberNum].saberFlags2 & SFL2_NO_BLADE))
	{//don't actually draw the blade at all
		if (client->saber[saberNum].numBlades < 3
			&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT))
		{//hmm, but still add the dlight
			CG_DoSaberLight(&client->saber[saberNum], cent->currentState.clientNum, saberNum);//rgb
		}
		return;
	}
	// Pass in the renderfx flags attached to the saber weapon model...this is done so that saber glows
//	will get rendered properly in a mirror...not sure if this is necessary??
//CG_DoSaber( org_, axis_[0], saberLen, client->saber[saberNum].blade[bladeNum].lengthMax, client->saber[saberNum].blade[bladeNum].radius,
//	scolor, renderfx, (qboolean)(saberNum==0&&bladeNum==0) );
	plainRadius = client->saber[saberNum].blade[bladeNum].radius;
	client->saber[saberNum].blade[bladeNum].radius *= CG_RotsBladeGlow( cent, rotsHand ); // NicJK: a charged blow of a ROTS fighter
	if (cg_SFXSabers.integer == 1) { // Niksata Edit
		CG_DoSFXSaberTPM(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
	}
	else if (cg_SFXSabers.integer == 11) { // Niksata Edit
		CG_DoSFXSaberTheatricalTPM(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
	}// Niksata Edit
	else if (cg_SFXSabers.integer == 2) { // Niksata Edit
		CG_DoSFXSaberTheatricalAOTC(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
	}// Niksata Edit
	else if (cg_SFXSabers.integer == 3) { // Niksata Edit
		CG_DoSFXSaberROTS(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
	}// Niksata Edit
	else if (cg_SFXSabers.integer == 4) { // Niksata Edit
		CG_DoSFXSaberOT(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
	}// Niksata Edit
	else if (cg_SFXSabers.integer == 44) { // Niksata Edit
		CG_DoSFXSaberMcquarrie(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
	}// Niksata Edit
	else if (cg_SFXSabers.integer == 7) { // Niksata Edit
		CG_DoSFXSaberAhsoka(fx.mVerts[0].origin, fx.mVerts[1].origin, fx.mVerts[2].origin, fx.mVerts[3].origin,
			(client->saber[saberNum].blade[bladeNum].lengthMax), (client->saber[saberNum].blade[bladeNum].radius),
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3
				&& !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, (saberNum == 0 && cg_saberStaffMultiColor.integer && bladeNum >= 1) ? 1 : saberNum); // (a staff\'s second blade in its own colour: the 2nd colour slot)
		cgAhsokaMotionGlow = 0.0f; // (set again for the next blade where its trail is drawn)
	}// Niksata Edit
	else {
		CG_DoSaber(org_, axis_[0], saberLen, client->saber[saberNum].blade[bladeNum].lengthMax, client->saber[saberNum].blade[bladeNum].radius,
			scolor, renderfx, (qboolean)(client->saber[saberNum].numBlades < 3 && !(client->saber[saberNum].saberFlags2 & SFL2_NO_DLIGHT)), cent->currentState.clientNum, saberNum);//rgb -- fix casting?
	}
	client->saber[saberNum].blade[bladeNum].radius = plainRadius;
	if ( bladeNum == 0 && ( cent->currentState.eFlags & EF_ROTS_COMBAT ) )
	{
		vec3_t	bladeColour;

		CG_RGBForSaberColor( scolor, bladeColour, cent->currentState.clientNum, saberNum );
		VectorScale( bladeColour, 255.0f, bladeColour );
		CG_RotsBladeDrawn( cent, rotsHand, org_, axis_[0], saberLen, bladeColour );
	}

	if ((cg_SFXSabers.integer == 1 || cg_SFXSabers.integer == 11 || cg_SFXSabers.integer == 2 || cg_SFXSabers.integer == 3 || cg_SFXSabers.integer == 4 || cg_SFXSabers.integer == 44 || cg_SFXSabers.integer == 7) && saberTrail && cg.time > saberTrail->inAction) // Niksata Edit
	{
		saberTrail->inAction = cg.time;

		// Fix black trail shader // Niksata Edit
		if (scolor == SABER_BLACK || scolor == SABER_REDBLACK) { // NicJK: color 12 uses the black trail too
			if (cg_SFXSabers.integer == 7) {
				fx.mShader = cgs.media.ShaderSaberTrailblackAhsoka;
			}
			else {
				fx.mShader = cgs.media.ShaderSaberTrailblack;
			}
			VectorSet(rgb1, 0.0f, 0.0f, 0.0f);
		}
		else {
			if (cg_SFXSabers.integer == 7) {
				fx.mShader = cgs.media.ShaderSaberTrailAhsoka;
			}
			else {
				fx.mShader = cgs.media.ShaderSaberTrail;
			}
		} // Niksata Edit
		/*
		// Niksata Edit - Per-style SFX saber trail colors
		switch (cg_SFXSabers.integer)
		{
		case 1:  // TPM
			VectorSet(rgb1, 255.0f, 255.0f, 255.0f);
			break;

		case 11: // Theatrical TPM
			VectorSet(rgb1, 229.0f, 220.0f, 217.0f);
			break;

		case 2:  // AOTC
			VectorSet(rgb1, 252.0f, 252.0f, 253.0f);
			break;

		case 3:  // ROTS
			VectorSet(rgb1, 255.0f, 255.0f, 255.0f);
			break;

		case 4:  // OT
			VectorSet(rgb1, 253.0f, 253.0f, 253.0f);
			break;

		case 44: // McQuarrie
			VectorSet(rgb1, 217.0f, 214.0f, 212.0f);
			break;

		case 7:  // Ahsoka
			VectorSet(rgb1, 219.0f, 233.0f, 235.0f);
			break;

		default:
			break;
		}
		*/
		fx.mKillTime = 2;
		fx.mSetFlags = FX_USE_ALPHA;

		// New muzzle
		VectorCopy(rgb1, fx.mVerts[0].rgb);
		fx.mVerts[0].alpha = 255.0f;

		fx.mVerts[0].ST[0] = 0.0f;
		fx.mVerts[0].ST[1] = 4.0f;
		fx.mVerts[0].destST[0] = 4.0f;
		fx.mVerts[0].destST[1] = 4.0f;

		// new tip
		VectorCopy(rgb1, fx.mVerts[1].rgb);
		fx.mVerts[1].alpha = 255.0f;

		fx.mVerts[1].ST[0] = 0.0f;
		fx.mVerts[1].ST[1] = 0.0f;
		fx.mVerts[1].destST[0] = 4.0f;
		fx.mVerts[1].destST[1] = 0.0f;

		// old tip
		VectorCopy(rgb1, fx.mVerts[2].rgb);
		fx.mVerts[2].alpha = 255.0f;

		fx.mVerts[2].ST[0] = 4.0f;
		fx.mVerts[2].ST[1] = 0.0f;
		fx.mVerts[2].destST[0] = 4.0f;
		fx.mVerts[2].destST[1] = 0.0f;

		// old muzzle
		VectorCopy(rgb1, fx.mVerts[3].rgb);
		fx.mVerts[3].alpha = 255.0f;

		fx.mVerts[3].ST[0] = 4.0f;
		fx.mVerts[3].ST[1] = 4.0f;
		fx.mVerts[3].destST[0] = 4.0f;
		fx.mVerts[3].destST[1] = 4.0f;

		trap->FX_AddPrimitive(&fx);
	}
} // Niksata Edit

int CG_IsMindTricked(int trickIndex1, int trickIndex2, int trickIndex3, int trickIndex4, int client)
{
	int checkIn;
	int sub = 0;

	if (cg_entities[client].currentState.forcePowersActive & (1 << FP_SEE))
	{
		return 0;
	}

	if (client > 47)
	{
		checkIn = trickIndex4;
		sub = 48;
	}
	else if (client > 31)
	{
		checkIn = trickIndex3;
		sub = 32;
	}
	else if (client > 15)
	{
		checkIn = trickIndex2;
		sub = 16;
	}
	else
	{
		checkIn = trickIndex1;
	}

	if (checkIn & (1 << (client-sub)))
	{
		return 1;
	}

	return 0;
}

#define SPEED_TRAIL_DISTANCE 6

void CG_DrawPlayerSphere(centity_t *cent, vec3_t origin, float scale, int shader)
{
	refEntity_t ent;
	vec3_t ang;
	float vLen;
	vec3_t viewDir;

	// Don't draw the shield when the player is dead.
	if (cent->currentState.eFlags & EF_DEAD)
	{
		return;
	}

	memset( &ent, 0, sizeof( ent ) );

	VectorCopy( origin, ent.origin );
	ent.origin[2] += 9.0;

	VectorSubtract(ent.origin, cg.refdef.vieworg, ent.axis[0]);
	vLen = VectorLength(ent.axis[0]);
	if (vLen <= 0.1f)
	{	// Entity is right on vieworg.  quit.
		return;
	}

	VectorCopy(ent.axis[0], viewDir);
	VectorInverse(viewDir);
	VectorNormalize(viewDir);

	vectoangles(ent.axis[0], ang);
	ang[ROLL] += 180.0f;
	ang[PITCH] += 180.0f;
	AnglesToAxis(ang, ent.axis);

	VectorScale(ent.axis[0], scale, ent.axis[0]);
	VectorScale(ent.axis[1], scale, ent.axis[1]);
	VectorScale(ent.axis[2], scale, ent.axis[2]);

	ent.nonNormalizedAxes = qtrue;

	ent.hModel = cgs.media.halfShieldModel;
	ent.customShader = shader;

	trap->R_AddRefEntityToScene( &ent );

	if (!cg.renderingThirdPerson && cent->currentState.number == cg.predictedPlayerState.clientNum)
	{ //don't do the rest then
		return;
	}
	if (!cg_renderToTextureFX.integer)
	{
		return;
	}

	ang[PITCH] -= 180.0f;
	AnglesToAxis(ang, ent.axis);

	VectorScale(ent.axis[0], scale*0.5f, ent.axis[0]);
	VectorScale(ent.axis[1], scale*0.5f, ent.axis[1]);
	VectorScale(ent.axis[2], scale*0.5f, ent.axis[2]);

	ent.renderfx = (RF_DISTORTION|RF_FORCE_ENT_ALPHA);
	if (shader == cgs.media.invulnerabilityShader)
	{ //ok, ok, this is a little hacky. sorry!
		ent.shaderRGBA[0] = 0;
		ent.shaderRGBA[1] = 255;
		ent.shaderRGBA[2] = 0;
		ent.shaderRGBA[3] = 100;
	}
	else if (shader == cgs.media.ysalimariShader)
	{
		ent.shaderRGBA[0] = 255;
		ent.shaderRGBA[1] = 255;
		ent.shaderRGBA[2] = 0;
		ent.shaderRGBA[3] = 100;
	}
	else if (shader == cgs.media.endarkenmentShader)
	{
		ent.shaderRGBA[0] = 100;
		ent.shaderRGBA[1] = 0;
		ent.shaderRGBA[2] = 0;
		ent.shaderRGBA[3] = 20;
	}
	else if (shader == cgs.media.enlightenmentShader)
	{
		ent.shaderRGBA[0] = 255;
		ent.shaderRGBA[1] = 255;
		ent.shaderRGBA[2] = 255;
		ent.shaderRGBA[3] = 20;
	}
	else
	{ //ysal red/blue, boon
		ent.shaderRGBA[0] = 255.0f;
		ent.shaderRGBA[1] = 255.0f;
		ent.shaderRGBA[2] = 255.0f;
		ent.shaderRGBA[3] = 20;
	}

	ent.radius = 256;

	VectorMA(ent.origin, 40.0f, viewDir, ent.origin);

	ent.customShader = trap->R_RegisterShader("effects/refract_2");
	trap->R_AddRefEntityToScene( &ent );
}

// rate limit for per-player force effects that are restarted while a power is held
static int cg_forceFxNextTime[MAX_GENTITIES];

static qboolean CG_ForceFxDue(int entityNum)
{
	if (cg_forceFxInterval.integer <= 0 || entityNum < 0 || entityNum >= MAX_GENTITIES)
	{
		return qtrue;
	}
	// (the second test recovers from cg.time going backwards, e.g. after a map restart)
	if (cg.time < cg_forceFxNextTime[entityNum] && cg_forceFxNextTime[entityNum] - cg.time <= 1000)
	{
		return qfalse;
	}
	cg_forceFxNextTime[entityNum] = cg.time + cg_forceFxInterval.integer;
	return qtrue;
}

void CG_AddLightningBeam(vec3_t start, vec3_t end)
{
	vec3_t	dir, chaos,
			c1, c2,
			v1, v2;
	float	len,
			s1, s2, s3;

	addbezierArgStruct_t b;

	VectorCopy(start, b.start);
	VectorCopy(end, b.end);

	VectorSubtract( b.end, b.start, dir );
	len = VectorNormalize( dir );

	// Get the base control points, we'll work from there
	VectorMA( b.start, 0.3333f * len, dir, c1 );
	VectorMA( b.start, 0.6666f * len, dir, c2 );

	// get some chaos values that really aren't very chaotic :)
	s1 = sin( cg.time * 0.005f ) * 2 + Q_flrand(-1.0f, 1.0f) * 0.2f;
	s2 = sin( cg.time * 0.001f );
	s3 = sin( cg.time * 0.011f );

	VectorSet( chaos, len * 0.01f * s1,
						len * 0.02f * s2,
						len * 0.04f * (s1 + s2 + s3));

	VectorAdd( c1, chaos, c1 );
	VectorScale( chaos, 4.0f, v1 );

	VectorSet( chaos, -len * 0.02f * s3,
						len * 0.01f * (s1 * s2),
						-len * 0.02f * (s1 + s2 * s3));

	VectorAdd( c2, chaos, c2 );
	VectorScale( chaos, 2.0f, v2 );

	VectorSet( chaos, 1.0f, 1.0f, 1.0f );

	VectorCopy(c1, b.control1);
	VectorCopy(vec3_origin, b.control1Vel);
	VectorCopy(c2, b.control2);
	VectorCopy(vec3_origin, b.control2Vel);

	b.size1 = 6.0f;
	b.size2 = 6.0f;
	b.sizeParm = 0.0f;
	b.alpha1 = 0.0f;
	b.alpha2 = 0.2f;
	b.alphaParm = 0.5f;

	/*
	VectorCopy(WHITE, b.sRGB);
	VectorCopy(WHITE, b.eRGB);
	*/

	b.sRGB[0] = 255;
	b.sRGB[1] = 255;
	b.sRGB[2] = 255;
	VectorCopy(b.sRGB, b.eRGB);

	b.rgbParm = 0.0f;
	b.killTime = 50;
	b.shader = trap->R_RegisterShader( "gfx/misc/electric2" );
	b.flags = 0x00000001; //FX_ALPHA_LINEAR

	trap->FX_AddBezier(&b);
}

void CG_AddRandomLightning(vec3_t start, vec3_t end)
{
	vec3_t inOrg, outOrg;

	VectorCopy(start, inOrg);
	VectorCopy(end, outOrg);

	if ( rand() & 1 )
	{
		outOrg[0] += Q_irand(0, 24);
		inOrg[0] += Q_irand(0, 8);
	}
	else
	{
		outOrg[0] -= Q_irand(0, 24);
		inOrg[0] -= Q_irand(0, 8);
	}

	if ( rand() & 1 )
	{
		outOrg[1] += Q_irand(0, 24);
		inOrg[1] += Q_irand(0, 8);
	}
	else
	{
		outOrg[1] -= Q_irand(0, 24);
		inOrg[1] -= Q_irand(0, 8);
	}

	if ( rand() & 1 )
	{
		outOrg[2] += Q_irand(0, 50);
		inOrg[2] += Q_irand(0, 40);
	}
	else
	{
		outOrg[2] -= Q_irand(0, 64);
		inOrg[2] -= Q_irand(0, 40);
	}

	CG_AddLightningBeam(inOrg, outOrg);
}

extern char *forceHolocronModels[];

qboolean CG_ThereIsAMaster(void)
{
	int i = 0;
	centity_t *cent;

	while (i < MAX_CLIENTS)
	{
		cent = &cg_entities[i];

		if (cent && cent->currentState.isJediMaster)
		{
			return qtrue;
		}

		i++;
	}

	return qfalse;
}

#if 0
void CG_DrawNoForceSphere(centity_t *cent, vec3_t origin, float scale, int shader)
{
	refEntity_t ent;

	// Don't draw the shield when the player is dead.
	if (cent->currentState.eFlags & EF_DEAD)
	{
		return;
	}

	memset( &ent, 0, sizeof( ent ) );

	VectorCopy( origin, ent.origin );
	ent.origin[2] += 9.0;

	VectorSubtract(cg.refdef.vieworg, ent.origin, ent.axis[0]);
	if (VectorNormalize(ent.axis[0]) <= 0.1f)
	{	// Entity is right on vieworg.  quit.
		return;
	}

	VectorCopy(cg.refdef.viewaxis[2], ent.axis[2]);
	CrossProduct(ent.axis[0], ent.axis[2], ent.axis[1]);

	VectorScale(ent.axis[0], scale, ent.axis[0]);
	VectorScale(ent.axis[1], scale, ent.axis[1]);
	VectorScale(ent.axis[2], -scale, ent.axis[2]);

	ent.shaderRGBA[3] = (cent->currentState.genericenemyindex - cg.time)/8;
	ent.renderfx |= RF_RGB_TINT;
	if (ent.shaderRGBA[3] > 200)
	{
		ent.shaderRGBA[3] = 200;
	}
	if (ent.shaderRGBA[3] < 1)
	{
		ent.shaderRGBA[3] = 1;
	}

	ent.shaderRGBA[2] = 0;
	ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[3];

	ent.hModel = cgs.media.halfShieldModel;
	ent.customShader = shader;

	trap->R_AddRefEntityToScene( &ent );
}
#endif

//Checks to see if the model string has a * appended with a custom skin name after.
//If so, it terminates the model string correctly, parses the skin name out, and returns
//the handle of the registered skin.
int CG_HandleAppendedSkin(char *modelName)
{
	char skinName[MAX_QPATH];
	char *p;
	qhandle_t skinID = 0;
	int i = 0;

	//see if it has a skin name
	p = Q_strrchr(modelName, '*');

	if (p)
	{ //found a *, we should have a model name before it and a skin name after it.
		*p = 0; //terminate the modelName string at this point, then go ahead and parse to the next 0 for the skin.
		p++;

		while (p && *p)
		{
			skinName[i] = *p;
			i++;
			p++;
		}
		skinName[i] = 0;

		if (skinName[0])
		{ //got it, register the skin under the model path.
			char baseFolder[MAX_QPATH];

			strcpy(baseFolder, modelName);
			p = Q_strrchr(baseFolder, '/'); //go back to the first /, should be the path point

			if (p)
			{ //got it.. terminate at the slash and register.
				char *useSkinName;

				*p = 0;

				if (strchr(skinName, '|'))
				{//three part skin
					useSkinName = va("%s/|%s", baseFolder, skinName);
				}
				else
				{
					useSkinName = va("%s/model_%s.skin", baseFolder, skinName);
				}

				skinID = trap->R_RegisterSkin(useSkinName);
			}
		}
	}

	return skinID;
}

//Create a temporary ghoul2 instance and get the gla name so we can try loading animation data and sounds.
void BG_GetVehicleModelName(char *modelName, const char *vehicleName, size_t len);
void BG_GetVehicleSkinName(char *skinname, int len);

void CG_CacheG2AnimInfo(char *modelName)
{
    void *g2 = NULL;
    char *slash;
    char useModel[MAX_QPATH] = {0};
    char useSkin[MAX_QPATH] = {0};
    int animIndex;

    Q_strncpyz(useModel, modelName, sizeof( useModel ) );
    Q_strncpyz(useSkin, modelName, sizeof( useSkin ) );

    if (modelName[0] == '$')
    { //it's a vehicle name actually, let's precache the whole vehicle
        char* vehType = &modelName[1];
        int iVehIndex = BG_VehicleGetIndex(vehType);

        if (iVehIndex == -1) { //Pre-empt a crash and just treat it as a swoop!
            Q_strncpyz(useModel, "$swoop_mp", sizeof(useModel));
            Q_strncpyz(useSkin, "$swoop_mp", sizeof(useSkin));
        }
		if ( useSkin[0] )
		{ //use a custom skin
			trap->R_RegisterSkin(va("models/players/%s/model_%s.skin", useModel, useSkin));
		}
		else
		{
			trap->R_RegisterSkin(va("models/players/%s/model_default.skin", useModel));
		}
		Q_strncpyz(useModel, va("models/players/%s/model.glm", useModel), sizeof( useModel ) );
	}

	trap->G2API_InitGhoul2Model(&g2, useModel, 0, 0, 0, 0, 0);

	if (g2)
	{
		char GLAName[MAX_QPATH];
		char originalModelName[MAX_QPATH];

		animIndex = -1;

		GLAName[0] = 0;
		trap->G2API_GetGLAName(g2, 0, GLAName);

		Q_strncpyz(originalModelName, useModel, sizeof( originalModelName ) );

		animIndex = BG_ModelAnimSet( GLAName, cgs.gametype == GT_SINGLE_PLAYER );

		if (animIndex != -1)
		{
			slash = Q_strrchr( originalModelName, '/' );
			if ( slash )
			{
				slash++;
				*slash = 0;
			}

			BG_ParseAnimationEvtFile(originalModelName, animIndex, bgNumAnimEvents);
		}

		//Now free the temp instance
		trap->G2API_CleanGhoul2Models(&g2);
	}
}

static void CG_RegisterVehicleAssets( Vehicle_t *pVeh )
{
	/*
	if ( pVeh->m_pVehicleInfo->exhaustFX )
	{
		pVeh->m_pVehicleInfo->iExhaustFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->exhaustFX );
	}
	if ( pVeh->m_pVehicleInfo->trailFX )
	{
		pVeh->m_pVehicleInfo->iTrailFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->trailFX );
	}
	if ( pVeh->m_pVehicleInfo->impactFX )
	{
		pVeh->m_pVehicleInfo->iImpactFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->impactFX );
	}
	if ( pVeh->m_pVehicleInfo->explodeFX )
	{
		pVeh->m_pVehicleInfo->iExplodeFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->explodeFX );
	}
	if ( pVeh->m_pVehicleInfo->wakeFX )
	{
		pVeh->m_pVehicleInfo->iWakeFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->wakeFX );
	}

	if ( pVeh->m_pVehicleInfo->dmgFX )
	{
		pVeh->m_pVehicleInfo->iDmgFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->dmgFX );
	}
	if ( pVeh->m_pVehicleInfo->wpn1FX )
	{
		pVeh->m_pVehicleInfo->iWpn1FX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->wpn1FX );
	}
	if ( pVeh->m_pVehicleInfo->wpn2FX )
	{
		pVeh->m_pVehicleInfo->iWpn2FX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->wpn2FX );
	}
	if ( pVeh->m_pVehicleInfo->wpn1FireFX )
	{
		pVeh->m_pVehicleInfo->iWpn1FireFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->wpn1FireFX );
	}
	if ( pVeh->m_pVehicleInfo->wpn2FireFX )
	{
		pVeh->m_pVehicleInfo->iWpn2FireFX = trap->FX_RegisterEffect( pVeh->m_pVehicleInfo->wpn2FireFX );
	}
	*/
}

extern void CG_HandleNPCSounds(centity_t *cent);

extern void G_CreateAnimalNPC( Vehicle_t **pVeh, const char *strAnimalType );
extern void G_CreateSpeederNPC( Vehicle_t **pVeh, const char *strType );
extern void G_CreateWalkerNPC( Vehicle_t **pVeh, const char *strAnimalType );
extern void G_CreateFighterNPC( Vehicle_t **pVeh, const char *strType );

extern playerState_t *cgSendPS[MAX_GENTITIES];
void CG_G2AnimEntModelLoad(centity_t *cent)
{
    const char *cModelName = CG_ConfigString( CS_MODELS+cent->currentState.modelindex );

    if (!cent->npcClient)
    { //have not init'd client yet
        return;
    }

    if (cModelName && cModelName[0])
    {
        char modelName[MAX_QPATH];
        int skinID;
        char *slash;

        strcpy( modelName, cModelName );

        if ( cent->currentState.NPC_class == CLASS_VEHICLE && modelName[0] == '$' )
        { //vehicles pass their veh names over as model names, then we get the model name from the veh type
            //create a vehicle object clientside for this type
            char *vehType = &modelName[1];
            int iVehIndex = BG_VehicleGetIndex( vehType );

            if ( iVehIndex == -1 ) { //Pre-empt a crash and just treat it as a swoop!
                Q_strncpyz(modelName, "$swoop_mp", sizeof( modelName ));
                vehType = &modelName[1];
                iVehIndex = BG_VehicleGetIndex( vehType );
            }

			switch( g_vehicleInfo[iVehIndex].type )
			{
				case VH_ANIMAL:
					// Create the animal (making sure all it's data is initialized).
					G_CreateAnimalNPC( &cent->m_pVehicle, vehType );
					break;
				case VH_SPEEDER:
					// Create the speeder (making sure all it's data is initialized).
					G_CreateSpeederNPC( &cent->m_pVehicle, vehType );
					break;
				case VH_FIGHTER:
					// Create the fighter (making sure all it's data is initialized).
					G_CreateFighterNPC( &cent->m_pVehicle, vehType );
					break;
				case VH_WALKER:
					// Create the walker (making sure all it's data is initialized).
					G_CreateWalkerNPC( &cent->m_pVehicle, vehType );
					break;

				default:
					assert(!"vehicle with an unknown type - couldn't create vehicle_t");
					break;
			}

			//set up my happy prediction hack
			cent->m_pVehicle->m_vOrientation = &cgSendPS[cent->currentState.number]->vehOrientation[0];

			cent->m_pVehicle->m_pParentEntity = (bgEntity_t *)cent;

			//attach the handles for fx cgame-side
			CG_RegisterVehicleAssets(cent->m_pVehicle);

			BG_GetVehicleModelName(modelName, modelName, sizeof( modelName ) );
			if (cent->m_pVehicle->m_pVehicleInfo->skin &&
				cent->m_pVehicle->m_pVehicleInfo->skin[0])
			{ //use a custom skin
				skinID = trap->R_RegisterSkin(va("models/players/%s/model_%s.skin", modelName, cent->m_pVehicle->m_pVehicleInfo->skin));
			}
			else
			{
				skinID = trap->R_RegisterSkin(va("models/players/%s/model_default.skin", modelName));
			}
			strcpy(modelName, va("models/players/%s/model.glm", modelName));

			//this sound is *only* used for vehicles now
			cgs.media.noAmmoSound = trap->S_RegisterSound( "sound/weapons/noammo.wav" );
		}
		else
		{
			CG_RotsNPCModel( modelName, sizeof( modelName ) ); // NicJK
			skinID = CG_HandleAppendedSkin(modelName); //get the skin if there is one.
		}

		if (cent->ghoul2)
		{ //clean it first!
            trap->G2API_CleanGhoul2Models(&cent->ghoul2);
		}

		trap->G2API_InitGhoul2Model(&cent->ghoul2, modelName, 0, skinID, 0, 0, 0);

		if (cent->ghoul2)
		{
			char GLAName[MAX_QPATH];
			char originalModelName[MAX_QPATH];
			char *saber;
			int j = 0;

			if (cent->currentState.NPC_class == CLASS_VEHICLE &&
				cent->m_pVehicle)
			{ //do special vehicle stuff
				char strTemp[128];
				int i;

				// Setup the default first bolt
				i = trap->G2API_AddBolt( cent->ghoul2, 0, "model_root" );

				// Setup the droid unit.
				cent->m_pVehicle->m_iDroidUnitTag = trap->G2API_AddBolt( cent->ghoul2, 0, "*droidunit" );

				// Setup the Exhausts.
				for ( i = 0; i < MAX_VEHICLE_EXHAUSTS; i++ )
				{
					Com_sprintf( strTemp, 128, "*exhaust%i", i + 1 );
					cent->m_pVehicle->m_iExhaustTag[i] = trap->G2API_AddBolt( cent->ghoul2, 0, strTemp );
				}

				// Setup the Muzzles.
				for ( i = 0; i < MAX_VEHICLE_MUZZLES; i++ )
				{
					Com_sprintf( strTemp, 128, "*muzzle%i", i + 1 );
					cent->m_pVehicle->m_iMuzzleTag[i] = trap->G2API_AddBolt( cent->ghoul2, 0, strTemp );
					if ( cent->m_pVehicle->m_iMuzzleTag[i] == -1 )
					{//ergh, try *flash?
						Com_sprintf( strTemp, 128, "*flash%i", i + 1 );
						cent->m_pVehicle->m_iMuzzleTag[i] = trap->G2API_AddBolt( cent->ghoul2, 0, strTemp );
					}
				}

				// Setup the Turrets.
				for ( i = 0; i < MAX_VEHICLE_TURRETS; i++ )
				{
					if ( cent->m_pVehicle->m_pVehicleInfo->turret[i].gunnerViewTag )
					{
						cent->m_pVehicle->m_iGunnerViewTag[i] = trap->G2API_AddBolt( cent->ghoul2, 0, cent->m_pVehicle->m_pVehicleInfo->turret[i].gunnerViewTag );
					}
					else
					{
						cent->m_pVehicle->m_iGunnerViewTag[i] = -1;
					}
				}
			}

			if (cent->currentState.npcSaber1)
			{
				saber = (char *)CG_ConfigString(CS_MODELS+cent->currentState.npcSaber1);
				assert(!saber || !saber[0] || saber[0] == '@');
				//valid saber names should always start with '@' for NPCs

				if (saber && saber[0])
				{
					saber++; //skip over the @
					WP_SetSaber(cent->currentState.number, cent->npcClient->saber, 0, saber);
				}
			}
			if (cent->currentState.npcSaber2)
			{
				saber = (char *)CG_ConfigString(CS_MODELS+cent->currentState.npcSaber2);
				assert(!saber || !saber[0] || saber[0] == '@');
				//valid saber names should always start with '@' for NPCs

				if (saber && saber[0])
				{
					saber++; //skip over the @
					WP_SetSaber(cent->currentState.number, cent->npcClient->saber, 1, saber);
				}
			}

			// If this is a not vehicle, give it saber stuff...
			if ( cent->currentState.NPC_class != CLASS_VEHICLE )
			{
				while (j < MAX_SABERS)
				{
					if (cent->npcClient->saber[j].model[0])
					{
						if (cent->npcClient->ghoul2Weapons[j])
						{ //free the old instance(s)
							trap->G2API_CleanGhoul2Models(&cent->npcClient->ghoul2Weapons[j]);
							cent->npcClient->ghoul2Weapons[j] = 0;
						}

						CG_InitG2SaberData(j, cent->npcClient);
					}
					j++;
				}
			}

			trap->G2API_SetSkin(cent->ghoul2, 0, skinID, skinID);

			cent->localAnimIndex = -1;

			GLAName[0] = 0;
			trap->G2API_GetGLAName(cent->ghoul2, 0, GLAName);

			strcpy(originalModelName, modelName);

			if (GLAName[0] &&
				!strstr(GLAName, "players/_humanoid/") /*&&
				!strstr(GLAName, "players/rockettrooper/")*/)
			{ //it doesn't use humanoid anims.
				cent->localAnimIndex = BG_ModelAnimSet( GLAName, cgs.gametype == GT_SINGLE_PLAYER );
				//NicJK: a held weapon hangs on the first bolt, a second one on the next (a droid's blaster from SWTOR)
				if ( trap->G2API_AddBolt( cent->ghoul2, 0, "*r_hand" ) != -1 )
				{
					trap->G2API_AddBolt( cent->ghoul2, 0, "*l_hand" );
				}
			}
			else
			{ //humanoid index.
				trap->G2API_AddBolt(cent->ghoul2, 0, "*r_hand");
				trap->G2API_AddBolt(cent->ghoul2, 0, "*l_hand");

				//rhand must always be first bolt. lhand always second. Whichever you want the
				//jetpack bolted to must always be third.
				trap->G2API_AddBolt(cent->ghoul2, 0, "*chestg");

				//claw bolts
				trap->G2API_AddBolt(cent->ghoul2, 0, "*r_hand_cap_r_arm");
				trap->G2API_AddBolt(cent->ghoul2, 0, "*l_hand_cap_l_arm");

				if (strstr(GLAName, "players/rockettrooper/"))
				{
					cent->localAnimIndex = 1;
				}
				else
				{
					cent->localAnimIndex = 0;
				}

				if (trap->G2API_AddBolt(cent->ghoul2, 0, "*head_top") == -1)
				{
					trap->G2API_AddBolt(cent->ghoul2, 0, "ceyebrow");
				}
				trap->G2API_AddBolt(cent->ghoul2, 0, "Motion");
			}

			CG_UpdateNPCBoneAvailability( cent );

			if (cent->localAnimIndex != -1)
			{
				slash = Q_strrchr( originalModelName, '/' );
				if ( slash )
				{
					slash++;
					*slash = 0;
				}

				cent->eventAnimIndex = BG_ParseAnimationEvtFile(originalModelName, cent->localAnimIndex, bgNumAnimEvents);
			}
		}
	}

	trap->S_Shutup(qtrue);
	CG_HandleNPCSounds(cent); //handle sound loading here as well.
	trap->S_Shutup(qfalse);
}

//for now this is just gonna create a big explosion on the area of the surface,
//because I am lazy.
static void CG_CreateSurfaceDebris(centity_t *cent, int surfNum, int fxID, qboolean throwPart)
{
	int lostPartFX = 0;
	int b;
	vec3_t v, d;
	mdxaBone_t boltMatrix;
	const char *surfName = bgToggleableSurfaces[surfNum];

	if (!cent->ghoul2)
	{ //oh no
		return;
	}

	//let's add the surface as a bolt so we can get the base point of it
	if (bgToggleableSurfaceDebris[surfNum] == 3)
	{ //right wing flame
		b = trap->G2API_AddBolt(cent->ghoul2, 0, "*r_wingdamage");
		if ( throwPart
			&& cent->m_pVehicle
			&& cent->m_pVehicle->m_pVehicleInfo )
		{
			lostPartFX = cent->m_pVehicle->m_pVehicleInfo->iRWingFX;
		}
	}
	else if (bgToggleableSurfaceDebris[surfNum] == 4)
	{ //left wing flame
		b = trap->G2API_AddBolt(cent->ghoul2, 0, "*l_wingdamage");
		if ( throwPart
			&& cent->m_pVehicle
			&& cent->m_pVehicle->m_pVehicleInfo )
		{
			lostPartFX = cent->m_pVehicle->m_pVehicleInfo->iLWingFX;
		}
	}
	else if (bgToggleableSurfaceDebris[surfNum] == 5)
	{ //right wing flame 2
		b = trap->G2API_AddBolt(cent->ghoul2, 0, "*r_wingdamage");
		if ( throwPart
			&& cent->m_pVehicle
			&& cent->m_pVehicle->m_pVehicleInfo )
		{
			lostPartFX = cent->m_pVehicle->m_pVehicleInfo->iRWingFX;
		}
	}
	else if (bgToggleableSurfaceDebris[surfNum] == 6)
	{ //left wing flame 2
		b = trap->G2API_AddBolt(cent->ghoul2, 0, "*l_wingdamage");
		if ( throwPart
			&& cent->m_pVehicle
			&& cent->m_pVehicle->m_pVehicleInfo )
		{
			lostPartFX = cent->m_pVehicle->m_pVehicleInfo->iLWingFX;
		}
	}
	else if (bgToggleableSurfaceDebris[surfNum] == 7)
	{ //nose flame
		b = trap->G2API_AddBolt(cent->ghoul2, 0, "*nosedamage");
		if ( cent->m_pVehicle
			&& cent->m_pVehicle->m_pVehicleInfo )
		{
			lostPartFX = cent->m_pVehicle->m_pVehicleInfo->iNoseFX;
		}
	}
	else
	{
		b = trap->G2API_AddBolt(cent->ghoul2, 0, surfName);
	}

	if (b == -1)
	{ //couldn't find this surface apparently
		return;
	}

	//now let's get the position and direction of this surface and make a big explosion
	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, b, &boltMatrix, cent->lerpAngles, cent->lerpOrigin, cg.time,
		cgs.gameModels, cent->modelScale);
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, v);
	BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_Z, d);

	trap->FX_PlayEffectID(fxID, v, d, -1, -1, qfalse);
	if ( throwPart && lostPartFX )
	{//throw off a ship part, too
		vec3_t	fxFwd;
		AngleVectors( cent->lerpAngles, fxFwd, NULL, NULL );
		trap->FX_PlayEffectID(lostPartFX, v, fxFwd, -1, -1, qfalse);
	}
}

//for now this is just gonna create a big explosion on the area of the surface,
//because I am lazy.
static void CG_CreateSurfaceSmoke(centity_t *cent, int shipSurf, int fxID)
{
	int b = -1;
	vec3_t v, d;
	mdxaBone_t boltMatrix;
	const char *surfName = NULL;

	if (!cent->ghoul2)
	{ //oh no
		return;
	}

	//let's add the surface as a bolt so we can get the base point of it
	if ( shipSurf == SHIPSURF_FRONT )
	{ //front flame/smoke
		surfName = "*nosedamage";
	}
	else if (shipSurf == SHIPSURF_BACK )
	{ //back flame/smoke
		surfName = "*exhaust1";//FIXME: random?  Some point in-between?
	}
	else if (shipSurf == SHIPSURF_RIGHT )
	{ //right wing flame/smoke
		surfName = "*r_wingdamage";
	}
	else if (shipSurf == SHIPSURF_LEFT )
	{ //left wing flame/smoke
		surfName = "*l_wingdamage";
	}
	else
	{//unknown surf!
		return;
	}
	b = trap->G2API_AddBolt(cent->ghoul2, 0, surfName);
	if (b == -1)
	{ //couldn't find this surface apparently
		return;
	}

	//now let's get the position and direction of this surface and make a big explosion
	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, b, &boltMatrix, cent->lerpAngles, cent->lerpOrigin, cg.time,
		cgs.gameModels, cent->modelScale);
	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, v);
	BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_Z, d);

	trap->FX_PlayEffectID(fxID, v, d, -1, -1, qfalse);
}

#define SMOOTH_G2ANIM_LERPANGLES

qboolean CG_VehicleShouldDrawShields( centity_t *vehCent )
{
	if ( vehCent->damageTime > cg.time //ship shields currently taking damage
		&& vehCent->currentState.NPC_class == CLASS_VEHICLE
		&& vehCent->m_pVehicle
		&& vehCent->m_pVehicle->m_pVehicleInfo )
	{
		return qtrue;
	}
	return qfalse;
}

/*
extern	vmCvar_t		cg_showVehBounds;
extern void BG_VehicleAdjustBBoxForOrientation( Vehicle_t *veh, vec3_t origin, vec3_t mins, vec3_t maxs,
										int clientNum, int tracemask,
										void (*localTrace)(trace_t *results, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int passEntityNum, int contentMask)); // bg_pmove.c
*/
qboolean CG_VehicleAttachDroidUnit( centity_t *droidCent, refEntity_t *legs )
{
	if ( droidCent
		&& droidCent->currentState.owner
		&& droidCent->currentState.clientNum >= MAX_CLIENTS )
	{//the only NPCs that can ride a vehicle are droids...???
		centity_t *vehCent = &cg_entities[droidCent->currentState.owner];
		if ( vehCent
			&& vehCent->m_pVehicle
			&& vehCent->ghoul2
			&& vehCent->m_pVehicle->m_iDroidUnitTag != -1 )
		{
			mdxaBone_t boltMatrix;
			vec3_t	fwd, rt, tempAng;

			trap->G2API_GetBoltMatrix(vehCent->ghoul2, 0, vehCent->m_pVehicle->m_iDroidUnitTag, &boltMatrix, vehCent->lerpAngles, vehCent->lerpOrigin, cg.time,
				cgs.gameModels, vehCent->modelScale);
			BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, droidCent->lerpOrigin);
			BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_X, fwd);//WTF???
			BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, rt);//WTF???
			vectoangles( fwd, droidCent->lerpAngles );
			vectoangles( rt, tempAng );
			droidCent->lerpAngles[ROLL] = tempAng[PITCH];

			return qtrue;
		}
	}
	return qfalse;
}

// Keep the normal NPC snapshot, sound and event handling for rigid SP droids.
// The server accepts only a single-frame lower.md3 with no torso or head.
static qboolean CG_CampaignRigidNPC( const entityState_t *s )
{
	return cgs.gametype == GT_SINGLE_PLAYER && s->eType == ET_NPC && !s->modelGhoul2 &&
		s->modelindex > 0 && s->modelindex < MAX_MODELS &&
		COM_CompareExtension( CG_ConfigString( CS_MODELS + s->modelindex ), ".md3" );
}

static void CG_DrawRigidNPC( centity_t *cent )
{
	const entityState_t *s = &cent->currentState;
	refEntity_t ent = { 0 };
	vec3_t angles;

	ent.hModel = cgs.gameModels[s->modelindex];
	if ( !ent.hModel || (s->eFlags & EF_NODRAW) )
		return;

	VectorCopy( cent->lerpOrigin, ent.origin );
	VectorCopy( ent.origin, ent.oldorigin );
	VectorCopy( cent->lerpAngles, angles );
	if ( s->NPC_class == CLASS_MOUSE )
		angles[PITCH] = 0; // the chassis follows the floor, not the look target
	AnglesToAxis( angles, ent.axis );
	if ( s->iModelScale && s->iModelScale != 100 )
	{
		int i;
		for ( i = 0; i < 3; ++i )
			VectorScale( ent.axis[i], s->iModelScale / 100.0f, ent.axis[i] );
		ent.nonNormalizedAxes = qtrue;
	}
	cent->pe.legs.yawAngle = angles[YAW];
	if ( CG_PlayerShadow( cent, &ent.shadowPlane ) && cg_shadows.integer == 3 )
		ent.renderfx |= RF_SHADOW_PLANE;
	trap->R_AddRefEntityToScene( &ent );

	if ( cg_debugAnim.integer == -2 && cg.time / 500 != cg.oldTime / 500 )
		Com_Printf( "CAMPMD3 t=%d ent=%d model=%s pos=%.1f,%.1f,%.1f yaw=%.1f loop=%d\n",
			cg.time, s->number, CG_ConfigString( CS_MODELS + s->modelindex ),
			ent.origin[0], ent.origin[1], ent.origin[2], angles[YAW], s->loopSound );
}

void CG_G2Animated( centity_t *cent )
{
#ifdef SMOOTH_G2ANIM_LERPANGLES
	float angSmoothFactor = 0.7f;
#endif


	if ( CG_CampaignRigidNPC( &cent->currentState ) )
	{
		CG_DrawRigidNPC( cent );
		return;
	}

	if (!cent->ghoul2)
	{ //Initialize this g2 anim ent, then return (will start rendering next frame)
		CG_G2AnimEntModelLoad(cent);
		cent->npcLocalSurfOff = 0;
		cent->npcLocalSurfOn = 0;
		return;
	}

	if (cent->npcLocalSurfOff != cent->currentState.surfacesOff ||
		cent->npcLocalSurfOn != cent->currentState.surfacesOn)
	{ //looks like it's time for an update.
		int i = 0;

		while (i < BG_NUM_TOGGLEABLE_SURFACES && bgToggleableSurfaces[i])
		{
			if (!(cent->npcLocalSurfOff & (1 << i)) &&
				(cent->currentState.surfacesOff & (1 << i)))
			{ //it wasn't off before but it's off now, so reflect this change in the g2 instance.
				if (bgToggleableSurfaceDebris[i] > 0)
				{ //make some local debris of this thing?
					//FIXME: throw off the proper model effect, too
					CG_CreateSurfaceDebris(cent, i, cgs.effects.mShipDestDestroyed, qtrue);
				}

				trap->G2API_SetSurfaceOnOff(cent->ghoul2, bgToggleableSurfaces[i], TURN_OFF);
			}

			if (!(cent->npcLocalSurfOn & (1 << i)) &&
				(cent->currentState.surfacesOn & (1 << i)))
			{ //same as above, but on instead of off.
				trap->G2API_SetSurfaceOnOff(cent->ghoul2, bgToggleableSurfaces[i], TURN_ON);
			}

			i++;
		}

		cent->npcLocalSurfOff = cent->currentState.surfacesOff;
		cent->npcLocalSurfOn = cent->currentState.surfacesOn;
	}


	/*
	if (cent->currentState.weapon &&
		!trap->G2API_HasGhoul2ModelOnIndex(&(cent->ghoul2), 1) &&
		!(cent->currentState.eFlags & EF_DEAD))
	{ //if the server says we have a weapon and we haven't copied one onto ourselves yet, then do so.
		trap->G2API_CopySpecificGhoul2Model(g2WeaponInstances[cent->currentState.weapon], 0, cent->ghoul2, 1);

		if (cent->currentState.weapon == WP_SABER)
		{
			trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, trap->S_RegisterSound( "sound/weapons/saber/saberon.wav" ));
		}
	}
	*/

	if (cent->torsoBolt && !(cent->currentState.eFlags & EF_DEAD))
	{ //he's alive and has a limb missing still, reattach it and reset the weapon
		CG_ReattachLimb(cent);
	}

	if (((cent->currentState.eFlags & EF_DEAD) || (cent->currentState.eFlags & EF_RAG)) && !cent->localAnimIndex)
	{
		vec3_t forcedAngles;

		VectorClear(forcedAngles);
		forcedAngles[YAW] = cent->lerpAngles[YAW];

		CG_RagDoll(cent, forcedAngles);
	}

#ifdef SMOOTH_G2ANIM_LERPANGLES
	// A camera actor already has interpolated snapshot angles. Applying the MP
	// filter here turns it from zero on entry and distorts turns across 180.
	if ( cent->currentState.eType != ET_NPC || !CG_CampaignActor( cent ) )
	{
		if ((cent->lerpAngles[YAW] > 0 && cent->smoothYaw < 0) ||
			(cent->lerpAngles[YAW] < 0 && cent->smoothYaw > 0))
		{ //keep it from snapping around on the threshold
			cent->smoothYaw = -cent->smoothYaw;
		}
		cent->lerpAngles[YAW] = cent->smoothYaw+(cent->lerpAngles[YAW]-cent->smoothYaw)*angSmoothFactor;
	}
	cent->smoothYaw = cent->lerpAngles[YAW];
#endif

	//now just render as a player
	CG_Player(cent);

	/*
	if ( cg_showVehBounds.integer )
	{//show vehicle bboxes
		if ( cent->currentState.clientNum >= MAX_CLIENTS
			&& cent->currentState.NPC_class == CLASS_VEHICLE
			&& cent->m_pVehicle
			&& cent->m_pVehicle->m_pVehicleInfo
			&& cent->currentState.clientNum != cg.predictedVehicleState.clientNum )
		{//not the predicted vehicle
			vec3_t NPCDEBUG_RED = {1.0, 0.0, 0.0};
			vec3_t absmin, absmax;
			vec3_t bmins, bmaxs;
			float *old = cent->m_pVehicle->m_vOrientation;
			cent->m_pVehicle->m_vOrientation = &cent->lerpAngles[0];

			BG_VehicleAdjustBBoxForOrientation( cent->m_pVehicle, cent->lerpOrigin, bmins, bmaxs,
										cent->currentState.number, MASK_PLAYERSOLID, NULL );
			cent->m_pVehicle->m_vOrientation = old;

			VectorAdd( cent->lerpOrigin, bmins, absmin );
			VectorAdd( cent->lerpOrigin, bmaxs, absmax );
			CG_Cube( absmin, absmax, NPCDEBUG_RED, 0.25 );
		}
	}
	*/
}
//rww - here ends the majority of my g2animent stuff.

//Disabled for now, I'm too lazy to keep it working with all the stuff changing around.
#if 1
int cgFPLSState = 0;
void CG_ForceFPLSPlayerModel(centity_t *cent, clientInfo_t *ci)
{
	animation_t *anim;

	if (cg_fpls.integer && !cg.renderingThirdPerson)
	{ //set the fpls model
		/*int				skinHandle;

		//skinHandle = trap->R_RegisterSkin("models/players/kyle/model_fpls2.skin");
		skinHandle = trap->R_RegisterSkin("models/players/jan/model_fpls2.skin");

		trap->G2API_CleanGhoul2Models(&(ci->ghoul2Model));

		ci->torsoSkin = skinHandle;
		//trap->G2API_InitGhoul2Model(&ci->ghoul2Model, "models/players/kyle/model.glm", 0, ci->torsoSkin, 0, 0, 0);
		trap->G2API_InitGhoul2Model(&ci->ghoul2Model, "models/players/jan/model.glm", 0, ci->torsoSkin, 0, 0, 0);*/

		ci->bolt_rhand = trap->G2API_AddBolt(ci->ghoul2Model, 0, "*r_hand");

		trap->G2API_SetBoneAnim(ci->ghoul2Model, 0, "model_root", 0, 12, BONE_ANIM_OVERRIDE_LOOP, 1.0f, cg.time, -1, -1);
		trap->G2API_SetBoneAngles(ci->ghoul2Model, 0, "upper_lumbar", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, NULL, 0, cg.time);
		trap->G2API_SetBoneAngles(ci->ghoul2Model, 0, "cranium", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_Z, NEGATIVE_Y, POSITIVE_X, NULL, 0, cg.time);

		ci->bolt_lhand = trap->G2API_AddBolt(ci->ghoul2Model, 0, "*l_hand");

		//rhand must always be first bolt. lhand always second. Whichever you want the
		//jetpack bolted to must always be third.
		trap->G2API_AddBolt(ci->ghoul2Model, 0, "*chestg");

		//claw bolts
		trap->G2API_AddBolt(ci->ghoul2Model, 0, "*r_hand_cap_r_arm");
		trap->G2API_AddBolt(ci->ghoul2Model, 0, "*l_hand_cap_l_arm");

		ci->bolt_head = trap->G2API_AddBolt(ci->ghoul2Model, 0, "*head_top");
		if (ci->bolt_head == -1)
		{
			ci->bolt_head = trap->G2API_AddBolt(ci->ghoul2Model, 0, "ceyebrow");
		}

		ci->bolt_motion = trap->G2API_AddBolt(ci->ghoul2Model, 0, "Motion");

		//We need a lower lumbar bolt for footsteps
		ci->bolt_llumbar = trap->G2API_AddBolt(ci->ghoul2Model, 0, "lower_lumbar");
		if (CG_OwnSkeletonPlayer(ci->modelName))
		{
			CG_OwnSkeletonBolts(ci, ci->ghoul2Model);
		}

		CG_CopyG2WeaponInstance(cent, cent->currentState.weapon, ci->ghoul2Model);
	}
	else
	{
		CG_RegisterClientModelname(ci, ci->modelName, ci->skinName, ci->teamName, cent->currentState.number);
	}

	anim = (animation_t *)&CG_AnimRemapVisual( cent->currentState.number, cent->localAnimIndex, ci )[ cent->currentState.legsAnim ];

	if (anim)
	{
		int flags = BONE_ANIM_OVERRIDE_FREEZE;
		int firstFrame = anim->firstFrame;
		int setFrame = -1;
		float animSpeed = 50.0f / anim->frameLerp;

		if (anim->loopFrames != -1)
		{
			flags = BONE_ANIM_OVERRIDE_LOOP;
		}

		if (cent->pe.legs.frame >= anim->firstFrame && cent->pe.legs.frame <= (anim->firstFrame + anim->numFrames))
		{
			setFrame = cent->pe.legs.frame;
		}

		trap->G2API_SetBoneAnim(ci->ghoul2Model, 0, "model_root", firstFrame, anim->firstFrame + anim->numFrames, flags, animSpeed, cg.time, setFrame, 150);

		cent->currentState.legsAnim = 0;
	}

	anim = (animation_t *)&CG_AnimRemapVisual( cent->currentState.number, cent->localAnimIndex, ci )[ cent->currentState.torsoAnim ];

	if (anim)
	{
		int flags = BONE_ANIM_OVERRIDE_FREEZE;
		int firstFrame = anim->firstFrame;
		int setFrame = -1;
		float animSpeed = 50.0f / anim->frameLerp;

		if (anim->loopFrames != -1)
		{
			flags = BONE_ANIM_OVERRIDE_LOOP;
		}

		if (cent->pe.torso.frame >= anim->firstFrame && cent->pe.torso.frame <= (anim->firstFrame + anim->numFrames))
		{
			setFrame = cent->pe.torso.frame;
		}

		trap->G2API_SetBoneAnim(ci->ghoul2Model, 0, "lower_lumbar", firstFrame, anim->firstFrame + anim->numFrames, flags, animSpeed, cg.time, setFrame, 150);

		cent->currentState.torsoAnim = 0;
	}

	trap->G2API_CleanGhoul2Models(&(cent->ghoul2));
	trap->G2API_DuplicateGhoul2Instance(ci->ghoul2Model, &cent->ghoul2);

	if (cg_fpls.integer && !cg.renderingThirdPerson) { //there's definitely a better place to do this
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "head_eyes_mouth", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "heada_eyes_mouth", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "head", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "heada", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "heada_face", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "headb", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "headb_face", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "headb_eyes_mouth", TURN_OFF);
		//TIE Pilot
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "torso_l_hose", TURN_OFF);
		trap->G2API_SetSurfaceOnOff(cent->ghoul2, "torso_r_hose", TURN_OFF);
		
		if (cg_fpls.integer == 2 || cg_fpls.integer == 3) { //removes everything but the saber hilt
			trap->G2API_SetSurfaceOnOff(cent->ghoul2, "hips", TURN_OFF);
			trap->G2API_SetSurfaceOnOff(cent->ghoul2, "hipsa", TURN_OFF);
			trap->G2API_SetSurfaceOnOff(cent->ghoul2, "torso", TURN_OFF);
			trap->G2API_SetSurfaceOnOff(cent->ghoul2, "torsoa", TURN_OFF);
		}
	}

	//Attach the instance to this entity num so we can make use of client-server
	//shared operations if possible.
	trap->G2API_AttachInstanceToEntNum(cent->ghoul2, cent->currentState.number, qfalse);
}
#endif

//for allocating and freeing npc clientinfo structures.
//Remember to free this before game shutdown no matter what
//and don't stomp over it, as it is dynamic memory from the
//exe.
void CG_CreateNPCClient(clientInfo_t **ci)
{
	//trap->TrueMalloc((void **)ci, sizeof(clientInfo_t));
	*ci = (clientInfo_t *) BG_Alloc(sizeof(clientInfo_t));
}

void CG_DestroyNPCClient(clientInfo_t **ci)
{
	memset(*ci, 0, sizeof(clientInfo_t));
	//trap->TrueFree((void **)ci);
}

static void CG_ForceElectrocution( centity_t *cent, const vec3_t origin, vec3_t tempAngles, qhandle_t shader, qboolean alwaysDo )
{
	// Undoing for now, at least this code should compile if I ( or anyone else ) decides to work on this effect
	qboolean	found = qfalse;
	vec3_t		fxOrg, fxOrg2, dir;
	vec3_t		rgb;
	mdxaBone_t	boltMatrix;
	trace_t		tr;
	int bolt=-1;
	int iter=0;
	int torsoBolt = -1;
	int elbowLBolt = -1;
	int elbowRBolt = -1;
	int handLBolt = -1;
	int handRBolt = -1;
	int footLBolt = -1;
	int footRBolt = -1;

	VectorSet(rgb, 1, 1, 1);

	if (cent->localAnimIndex <= 1)
	{ //humanoid
		torsoBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "lower_lumbar");
		elbowLBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*l_arm_elbow");
		elbowRBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*r_arm_elbow");
		handLBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*l_hand");
		handRBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*r_hand");
		footLBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*l_leg_foot");
		footRBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*r_leg_foot");
	}
	else if (cent->currentState.NPC_class == CLASS_PROTOCOL)
	{ //any others that can use these bolts too?
		torsoBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "lower_lumbar");
		elbowLBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*bicep_lg");
		elbowRBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*bicep_rg");
		handLBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*hand_l");
		handRBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*weapon");
		footLBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*foot_lg");
		footRBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*foot_rg");
	}

	// Pick a random start point
	while (bolt<0)
	{
		int test;
		if (iter>5)
		{
			test=iter-5;
		}
		else
		{
			test=Q_irand(0,6);
		}
		switch(test)
		{
		case 0:
			// Right Elbow
			bolt=elbowRBolt;
			break;
		case 1:
			// Left Hand
			bolt=handLBolt;
			break;
		case 2:
			// Right hand
			bolt=handRBolt;
			break;
		case 3:
			// Left Foot
			bolt=footLBolt;
			break;
		case 4:
			// Right foot
			bolt=footRBolt;
			break;
		case 5:
			// Torso
			bolt=torsoBolt;
			break;
		case 6:
		default:
			// Left Elbow
			bolt=elbowLBolt;
			break;
		}
		if (++iter==20)
			break;
	}
	if (bolt>=0)
	{
		found = trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt,
				&boltMatrix, tempAngles, origin, cg.time,
				cgs.gameModels, cent->modelScale);
	}

	// Make sure that it's safe to even try and get these values out of the Matrix, otherwise the values could be garbage
	if ( found )
	{
		BG_GiveMeVectorFromMatrix( &boltMatrix, ORIGIN, fxOrg );
		if ( Q_flrand(0.0f, 1.0f) > 0.5f )
		{
			BG_GiveMeVectorFromMatrix( &boltMatrix, NEGATIVE_X, dir );
		}
		else
		{
			BG_GiveMeVectorFromMatrix( &boltMatrix, NEGATIVE_Y, dir );
		}

		// Add some fudge, makes us not normalized, but that isn't really important
		dir[0] += Q_flrand(-1.0f, 1.0f) * 0.4f;
		dir[1] += Q_flrand(-1.0f, 1.0f) * 0.4f;
		dir[2] += Q_flrand(-1.0f, 1.0f) * 0.4f;
	}
	else
	{
		// Just use the lerp Origin and a random direction
		VectorCopy( cent->lerpOrigin, fxOrg );
		VectorSet( dir, Q_flrand(-1.0f, 1.0f), Q_flrand(-1.0f, 1.0f), Q_flrand(-1.0f, 1.0f) ); // Not normalized, but who cares.
		switch ( cent->currentState.NPC_class )
		{
		case CLASS_PROBE:
			fxOrg[2] += 50;
			break;
		case CLASS_MARK1:
			fxOrg[2] += 50;
			break;
		case CLASS_ATST:
			fxOrg[2] += 120;
			break;
		default:
			break;
		}
	}

	VectorMA( fxOrg, Q_flrand(0.0f, 1.0f) * 40 + 40, dir, fxOrg2 );

	CG_Trace( &tr, fxOrg, NULL, NULL, fxOrg2, -1, CONTENTS_SOLID );

	if ( tr.fraction < 1.0f || Q_flrand(0.0f, 1.0f) > 0.94f || alwaysDo )
	{
		addElectricityArgStruct_t p;

		VectorCopy(fxOrg, p.start);
		VectorCopy(tr.endpos, p.end);
		p.size1 = 1.5f;
		p.size2 = 4.0f;
		p.sizeParm = 0.0f;
		p.alpha1 = 1.0f;
		p.alpha2 = 0.5f;
		p.alphaParm = 0.0f;
		VectorCopy(rgb, p.sRGB);
		VectorCopy(rgb, p.eRGB);
		p.rgbParm = 0.0f;
		p.chaos = 5.0f;
		p.killTime = (Q_flrand(0.0f, 1.0f) * 50 + 100);
		p.shader = shader;
		p.flags = (0x00000001 | 0x00000100 | 0x02000000 | 0x04000000 | 0x01000000);

		trap->FX_AddElectricity(&p);

		//In other words:
		/*
		FX_AddElectricity( fxOrg, tr.endpos,
			1.5f, 4.0f, 0.0f,
			1.0f, 0.5f, 0.0f,
			rgb, rgb, 0.0f,
			5.5f, Q_flrand(0.0f, 1.0f) * 50 + 100, shader, FX_ALPHA_LINEAR | FX_SIZE_LINEAR | FX_BRANCH | FX_GROW | FX_TAPER );
		*/
	}
}

void *cg_g2JetpackInstance = NULL;

#define JETPACK_MODEL "models/weapons2/jetpack/model.glm"

void CG_InitJetpackGhoul2(void)
{
	if (cg_g2JetpackInstance)
	{
		assert(!"Tried to init jetpack inst, already init'd");
		return;
	}

	trap->G2API_InitGhoul2Model(&cg_g2JetpackInstance, JETPACK_MODEL, 0, 0, 0, 0, 0);

	assert(cg_g2JetpackInstance);

	//Indicate which bolt on the player we will be attached to
	//In this case bolt 0 is rhand, 1 is lhand, and 2 is the bolt
	//for the jetpack (*chestg)
	trap->G2API_SetBoltInfo(cg_g2JetpackInstance, 0, 2);

	//Add the bolts jet effects will be played from
	trap->G2API_AddBolt(cg_g2JetpackInstance, 0, "torso_ljet");
	trap->G2API_AddBolt(cg_g2JetpackInstance, 0, "torso_rjet");
}

void CG_CleanJetpackGhoul2(void)
{
	if (cg_g2JetpackInstance)
	{
		trap->G2API_CleanGhoul2Models(&cg_g2JetpackInstance);
		cg_g2JetpackInstance = NULL;
	}
}

#define RARMBIT			(1 << (G2_MODELPART_RARM-10))
#define RHANDBIT		(1 << (G2_MODELPART_RHAND-10))
#define WAISTBIT		(1 << (G2_MODELPART_WAIST-10))

#if 0
static void CG_VehicleHeatEffect( vec3_t org, centity_t *cent )
{
	refEntity_t ent;
	vec3_t ang;
	float scale;
	float vLen;
	float alpha;

	if (!cg_renderToTextureFX.integer)
	{
		return;
	}
	scale = 0.1f;

	alpha = 200.0f;

	memset( &ent, 0, sizeof( ent ) );

	VectorCopy( org, ent.origin );

	VectorSubtract(ent.origin, cg.refdef.vieworg, ent.axis[0]);
	vLen = VectorLength(ent.axis[0]);
	if (VectorNormalize(ent.axis[0]) <= 0.1f)
	{	// Entity is right on vieworg.  quit.
		return;
	}

	vectoangles(ent.axis[0], ang);
	AnglesToAxis(ang, ent.axis);

	//radius must be a power of 2, and is the actual captured texture size
	ent.radius = 32;

	VectorScale(ent.axis[0], scale, ent.axis[0]);
	VectorScale(ent.axis[1], scale, ent.axis[1]);
	VectorScale(ent.axis[2], -scale, ent.axis[2]);

	ent.hModel = cgs.media.halfShieldModel;
	ent.customShader = cgs.media.cloakedShader;

	//make it partially transparent so it blends with the background
	ent.renderfx = (RF_DISTORTION|RF_FORCE_ENT_ALPHA);
	ent.shaderRGBA[0] = 255.0f;
	ent.shaderRGBA[1] = 255.0f;
	ent.shaderRGBA[2] = 255.0f;
	ent.shaderRGBA[3] = alpha;

	trap->R_AddRefEntityToScene( &ent );
}
#endif

static int lastFlyBySound[MAX_GENTITIES] = {0};
#define	FLYBYSOUNDTIME 2000
int	cg_lastHyperSpaceEffectTime = 0;
static QINLINE void CG_VehicleEffects(centity_t *cent)
{
	Vehicle_t *pVehNPC;

	if (cent->currentState.eType != ET_NPC ||
		cent->currentState.NPC_class != CLASS_VEHICLE ||
		!cent->m_pVehicle)
	{
		return;
	}

	pVehNPC = cent->m_pVehicle;

	if ( cent->currentState.clientNum == cg.predictedPlayerState.m_iVehicleNum//my vehicle
		&& (cent->currentState.eFlags2&EF2_HYPERSPACE) )//hyperspacing
	{//in hyperspace!
		if ( cg.predictedVehicleState.hyperSpaceTime
			&& (cg.time-cg.predictedVehicleState.hyperSpaceTime) < HYPERSPACE_TIME )
		{
			if ( !cg_lastHyperSpaceEffectTime
				|| (cg.time - cg_lastHyperSpaceEffectTime) > HYPERSPACE_TIME+500 )
			{//can't be from the last time we were in hyperspace, so play the effect!
				trap->FX_PlayBoltedEffectID( cgs.effects.mHyperspaceStars, cent->lerpOrigin, cent->ghoul2, 0,
											cent->currentState.number, 0, 0, qtrue );
				cg_lastHyperSpaceEffectTime = cg.time;
			}
		}
	}

	//FLYBY sound
	if ( cent->currentState.clientNum != cg.predictedPlayerState.m_iVehicleNum
		&& (pVehNPC->m_pVehicleInfo->soundFlyBy||pVehNPC->m_pVehicleInfo->soundFlyBy2) )
	{//not my vehicle
		if ( cent->currentState.speed && cg.predictedPlayerState.speed+cent->currentState.speed > 500 )
		{//he's moving and between the two of us, we're moving fast
			vec3_t diff;
			VectorSubtract( cent->lerpOrigin, cg.predictedPlayerState.origin, diff );
			if ( VectorLength( diff ) < 2048 )
			{//close
				vec3_t	myFwd, theirFwd;
				AngleVectors( cg.predictedPlayerState.viewangles, myFwd, NULL, NULL );
				VectorScale( myFwd, cg.predictedPlayerState.speed, myFwd );
				AngleVectors( cent->lerpAngles, theirFwd, NULL, NULL );
				VectorScale( theirFwd, cent->currentState.speed, theirFwd );
				if ( lastFlyBySound[cent->currentState.clientNum]+FLYBYSOUNDTIME < cg.time )
				{//okay to do a flyby sound on this vehicle
					if ( DotProduct( myFwd, theirFwd ) < 500 )
					{
						int flyBySound = 0;
						if ( pVehNPC->m_pVehicleInfo->soundFlyBy && pVehNPC->m_pVehicleInfo->soundFlyBy2 )
						{
							flyBySound = Q_irand(0,1)?pVehNPC->m_pVehicleInfo->soundFlyBy:pVehNPC->m_pVehicleInfo->soundFlyBy2;
						}
						else if ( pVehNPC->m_pVehicleInfo->soundFlyBy  )
						{
							flyBySound = pVehNPC->m_pVehicleInfo->soundFlyBy;
						}
						else //if ( pVehNPC->m_pVehicleInfo->soundFlyBy2 )
						{
							flyBySound = pVehNPC->m_pVehicleInfo->soundFlyBy2;
						}
						trap->S_StartSound(NULL, cent->currentState.clientNum, CHAN_LESS_ATTEN, flyBySound );
						lastFlyBySound[cent->currentState.clientNum] = cg.time;
					}
				}
			}
		}
	}

	if ( !cent->currentState.speed//was stopped
		&& cent->nextState.speed > 0//now moving forward
		&& cent->m_pVehicle->m_pVehicleInfo->soundEngineStart )
	{//engines rev up for the first time
		trap->S_StartSound(NULL, cent->currentState.clientNum, CHAN_LESS_ATTEN, cent->m_pVehicle->m_pVehicleInfo->soundEngineStart );
	}
	// Animals don't exude any effects...
	if ( pVehNPC->m_pVehicleInfo->type != VH_ANIMAL )
	{
		if (pVehNPC->m_pVehicleInfo->surfDestruction && cent->ghoul2)
		{ //see if anything has been blown off
			int i = 0;
			qboolean surfDmg = qfalse;

			while (i < BG_NUM_TOGGLEABLE_SURFACES)
			{
				if (bgToggleableSurfaceDebris[i] > 1)
				{ //this is decidedly a destroyable surface, let's check its status
					int surfTest = trap->G2API_GetSurfaceRenderStatus(cent->ghoul2, 0, bgToggleableSurfaces[i]);

					if ( surfTest != -1
						&& (surfTest&TURN_OFF) )
					{ //it exists, but it's off...
						surfDmg = qtrue;

						//create some flames
                        CG_CreateSurfaceDebris(cent, i, cgs.effects.mShipDestBurning, qfalse);
					}
				}

				i++;
			}

			if (surfDmg)
			{ //if any surface are damaged, neglect exhaust etc effects (so we don't have exhaust trails coming out of invisible surfaces)
				return;
			}
		}

		if ( pVehNPC->m_iLastFXTime <= cg.time )
		{//until we attach it, we need to debounce this
			vec3_t	fwd, rt, up;
			vec3_t	flat;
			float nextFXDelay = 50;
			VectorSet(flat, 0, cent->lerpAngles[1], cent->lerpAngles[2]);
			AngleVectors( flat, fwd, rt, up );
			if ( cent->currentState.speed > 0 )
			{//FIXME: only do this when accelerator is being pressed! (must have a driver?)
				vec3_t	org;
				qboolean doExhaust = qfalse;
				VectorMA( cent->lerpOrigin, -16, up, org );
				VectorMA( org, -42, fwd, org );
				// Play damage effects.
				//if ( pVehNPC->m_iArmor <= 75 )
				if (0)
				{//hurt
					trap->FX_PlayEffectID( cgs.effects.mBlackSmoke, org, fwd, -1, -1, qfalse );
				}
				else if ( pVehNPC->m_pVehicleInfo->iTrailFX )
				{//okay, do normal trail
					trap->FX_PlayEffectID( pVehNPC->m_pVehicleInfo->iTrailFX, org, fwd, -1, -1, qfalse );
				}
				//=====================================================================
				//EXHAUST FX
				//=====================================================================
				//do exhaust
				if ( (cent->currentState.eFlags&EF_JETPACK_ACTIVE) )
				{//cheap way of telling us the vehicle is in "turbo" mode
					doExhaust = (pVehNPC->m_pVehicleInfo->iTurboFX!=0);
				}
				else
				{
					doExhaust = (pVehNPC->m_pVehicleInfo->iExhaustFX!=0);
				}
				if ( doExhaust && cent->ghoul2 )
				{
					int i;
					int fx;

					for ( i = 0; i < MAX_VEHICLE_EXHAUSTS; i++ )
					{
						// We hit an invalid tag, we quit (they should be created in order so tough luck if not).
						if ( pVehNPC->m_iExhaustTag[i] == -1 )
						{
							break;
						}

						if ( (cent->currentState.brokenLimbs&(1<<SHIPSURF_DAMAGE_BACK_HEAVY)) )
						{//engine has taken heavy damage
							if ( !Q_irand( 0, 1 ) )
							{//50% chance of not drawing this engine glow this frame
								continue;
							}
						}
						else if ( (cent->currentState.brokenLimbs&(1<<SHIPSURF_DAMAGE_BACK_LIGHT)) )
						{//engine has taken light damage
							if ( !Q_irand( 0, 4 ) )
							{//20% chance of not drawing this engine glow this frame
								continue;
							}
						}

						if ( (cent->currentState.eFlags&EF_JETPACK_ACTIVE) //cheap way of telling us the vehicle is in "turbo" mode
							&& pVehNPC->m_pVehicleInfo->iTurboFX )//they have a valid turbo exhaust effect to play
						{
							fx = pVehNPC->m_pVehicleInfo->iTurboFX;
						}
						else
						{//play the normal one
							fx = pVehNPC->m_pVehicleInfo->iExhaustFX;
						}

						if (pVehNPC->m_pVehicleInfo->type == VH_FIGHTER)
						{
							trap->FX_PlayBoltedEffectID(fx, cent->lerpOrigin, cent->ghoul2, pVehNPC->m_iExhaustTag[i],
														cent->currentState.number, 0, 0, qtrue);
						}
						else
						{ //fixme: bolt these too
							mdxaBone_t boltMatrix;
							vec3_t boltOrg, boltDir;

							trap->G2API_GetBoltMatrix(cent->ghoul2, 0, pVehNPC->m_iExhaustTag[i], &boltMatrix, flat,
								cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);

							BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltOrg);
							VectorCopy(fwd, boltDir); //fixme?

							trap->FX_PlayEffectID( fx, boltOrg, boltDir, -1, -1, qfalse );
						}
					}
				}
				//=====================================================================
				//WING TRAIL FX
				//=====================================================================
				//do trail
				//FIXME: not in space!!!
				if ( pVehNPC->m_pVehicleInfo->iTrailFX != 0 && cent->ghoul2 )
				{
					int i;
					vec3_t boltOrg, boltDir;
					mdxaBone_t boltMatrix;
					vec3_t getBoltAngles;

					VectorCopy(cent->lerpAngles, getBoltAngles);
					if (pVehNPC->m_pVehicleInfo->type != VH_FIGHTER)
					{ //only fighters use pitch/roll in refent axis
                        getBoltAngles[PITCH] = getBoltAngles[ROLL] = 0.0f;
					}

					for ( i = 1; i < 5; i++ )
					{
						int trailBolt = trap->G2API_AddBolt(cent->ghoul2, 0, va("*trail%d",i) );
						// We hit an invalid tag, we quit (they should be created in order so tough luck if not).
						if ( trailBolt == -1 )
						{
							break;
						}

						trap->G2API_GetBoltMatrix(cent->ghoul2, 0, trailBolt, &boltMatrix, getBoltAngles,
							cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);

						BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltOrg);
						VectorCopy(fwd, boltDir); //fixme?

						trap->FX_PlayEffectID( pVehNPC->m_pVehicleInfo->iTrailFX, boltOrg, boltDir, -1, -1, qfalse );
					}
				}
			}
			//FIXME armor needs to be sent over network
			{
				if ( (cent->currentState.eFlags&EF_DEAD) )
				{//just plain dead, use flames
					vec3_t	up ={0,0,1};
					vec3_t boltOrg;

					//if ( pVehNPC->m_iDriverTag == -1 )
					{//doh!  no tag
						VectorCopy( cent->lerpOrigin, boltOrg );
					}
					//else
					//{
					//	mdxaBone_t boltMatrix;
					//	vec3_t getBoltAngles;

					//	VectorCopy(cent->lerpAngles, getBoltAngles);
					//	if (pVehNPC->m_pVehicleInfo->type != VH_FIGHTER)
					//	{ //only fighters use pitch/roll in refent axis
					//		getBoltAngles[PITCH] = getBoltAngles[ROLL] = 0.0f;
					//	}

					//	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, pVehNPC->m_iDriverTag, &boltMatrix, getBoltAngles,
					//		cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);

					//	BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, boltOrg);
					//}
					trap->FX_PlayEffectID( cgs.effects.mShipDestBurning, boltOrg, up, -1, -1, qfalse );
				}
			}
			if ( cent->currentState.brokenLimbs )
			{
				int i;
				if ( !Q_irand( 0, 5 ) )
				{
					for ( i = SHIPSURF_FRONT; i <= SHIPSURF_LEFT; i++ )
					{
						if ( (cent->currentState.brokenLimbs&(1<<((i-SHIPSURF_FRONT)+SHIPSURF_DAMAGE_FRONT_HEAVY))) )
						{//heavy damage, do both effects
							if ( pVehNPC->m_pVehicleInfo->iInjureFX )
							{
								CG_CreateSurfaceSmoke( cent, i, pVehNPC->m_pVehicleInfo->iInjureFX );
							}
							if ( pVehNPC->m_pVehicleInfo->iDmgFX )
							{
								CG_CreateSurfaceSmoke( cent, i, pVehNPC->m_pVehicleInfo->iDmgFX );
							}
						}
						else if ( (cent->currentState.brokenLimbs&(1<<((i-SHIPSURF_FRONT)+SHIPSURF_DAMAGE_FRONT_LIGHT))) )
						{//only light damage
							if ( pVehNPC->m_pVehicleInfo->iInjureFX )
							{
								CG_CreateSurfaceSmoke( cent, i, pVehNPC->m_pVehicleInfo->iInjureFX );
							}
						}
					}
				}
			}
			/*
			if ( pVehNPC->m_iArmor <= 50 )
			{//FIXME: use as a proportion of max armor?
				VectorMA( cent->lerpOrigin, 64, fwd, org );
				VectorScale( fwd, -1, fwd );

				trap->FX_PlayEffectID( cgs.effects.mBlackSmoke, org, fwd, -1, -1, qfalse );
			}
			if ( pVehNPC->m_iArmor <= 0 )
			{//FIXME: should use something attached.. but want it to build up over time, so...
				if ( flrand( 0, cg.time - pVehNPC->m_iDieTime ) < 1000 )
				{//flaming!
					VectorMA( cent->lerpOrigin, flrand(-64, 64), fwd, org );
					VectorScale( fwd, -1, fwd );
					trap->FX_PlayEffectID( trap->FX_RegisterEffect("ships/fire"), org, fwd, -1, -1, qfalse );
					nextFXDelay = 50;
				}
			}
			*/
			pVehNPC->m_iLastFXTime = cg.time + nextFXDelay;
		}
	}
}

/*
===============
CG_Player
===============
*/
int BG_EmplacedView(vec3_t baseAngles, vec3_t angles, float *newYaw, float constraint);

float CG_RadiusForCent( centity_t *cent )
{
	if ( cent->currentState.eType == ET_NPC )
	{
		if (cent->currentState.NPC_class == CLASS_VEHICLE &&
			cent->m_pVehicle &&
			cent->m_pVehicle->m_pVehicleInfo->g2radius)
		{ //has override
			return cent->m_pVehicle->m_pVehicleInfo->g2radius;
		}
		else if ( cgs.gametype == GT_SINGLE_PLAYER && (cent->currentState.time2 & CAMPAIGN_RADIUS_MASK) )
		{
			return CAMPAIGN_RADIUS_HIGH( cent->currentState.time2 ) | cent->currentState.g2radius;
		}
		else if ( cent->currentState.g2radius )
		{
			return cent->currentState.g2radius;
		}
	}
	else if ( cent->currentState.g2radius )
	{
		return cent->currentState.g2radius;
	}
	return 64.0f;
}

static qboolean CG_JAPlusInOtherDimension( const centity_t *cent )
{
	return (qboolean)(JAPLUS_SERVER_HAS(JAPLUS_CINFO_ALTDIM)
		&& cent->currentState.number < MAX_CLIENTS
		&& cent->currentState.number != cg.predictedPlayerState.clientNum
		&& ((cent->currentState.eFlags ^ cg.predictedPlayerState.eFlags) & EF_ALT_DIM));
}

//JA+ with jp_allowModelScale scales players' sabers to their model, which also changes their speed with jp_allowDmgSpeedScale
static void CG_JAPlusUpdateSaberScale( const centity_t *cent, clientInfo_t *ci )
{
	const int iModelScale = JAPLUS_SERVER_HAS(JAPLUS_CINFO_MODELSCALE) ? cent->currentState.iModelScale : 0;
	const float scale = (iModelScale > 0) ? iModelScale / 100.0f : 1.0f;
	const qboolean speedScale = (qboolean)!!(cgs.cinfo & JAPLUS_CINFO_DMGSPEEDSCALE);

	if ( cgs.serverMod != SVMOD_JAPLUS || cent->currentState.number >= MAX_CLIENTS || ci->jpSaberScale == iModelScale )
	{
		return;
	}
	ci->jpSaberScale = iModelScale;
	WP_ScaleSaber( cent->currentState.number, ci->saber, 0, ci->saberName, scale, speedScale );
	WP_ScaleSaber( cent->currentState.number, ci->saber, 1, ci->saber2Name, scale, speedScale );
}

static float cg_vehThirdPersonAlpha = 1.0f;
extern vec3_t	cg_crosshairPos;
void CG_CheckThirdPersonAlpha( centity_t *cent, refEntity_t *legs )
{
	float alpha = 1.0f;
	int	setFlags = 0;

	if ( cent->m_pVehicle )
	{//a vehicle
		if ( cg.predictedPlayerState.m_iVehicleNum != cent->currentState.clientNum//not mine
			&& cent->m_pVehicle->m_pVehicleInfo
			&& cent->m_pVehicle->m_pVehicleInfo->cameraOverride
			&& cent->m_pVehicle->m_pVehicleInfo->cameraAlpha )//it has alpha
		{//make sure it's not using any alpha
			legs->renderfx |= RF_FORCE_ENT_ALPHA;
			legs->shaderRGBA[3] = 255;
			return;
		}
	}

	if ( !cg.renderingThirdPerson )
	{
		return;
	}

	if ( cg.predictedPlayerState.m_iVehicleNum )
	{//in a vehicle
		if ( cg.predictedPlayerState.m_iVehicleNum == cent->currentState.clientNum )
		{//this is my vehicle
			if ( cent->m_pVehicle
				&& cent->m_pVehicle->m_pVehicleInfo
				&& cent->m_pVehicle->m_pVehicleInfo->cameraOverride
				&& cent->m_pVehicle->m_pVehicleInfo->cameraAlpha )
			{//vehicle has auto third-person alpha on
				trace_t trace;
				vec3_t	dir2Crosshair, end;
				VectorSubtract( cg_crosshairPos, cg.refdef.viewangles, dir2Crosshair );
				VectorNormalize( dir2Crosshair );
				VectorMA( cg.refdef.viewangles, cent->m_pVehicle->m_pVehicleInfo->cameraRange*2.0f, dir2Crosshair, end );
				CG_G2Trace( &trace, cg.refdef.viewangles, vec3_origin, vec3_origin, end, ENTITYNUM_NONE, CONTENTS_BODY );
				if ( trace.entityNum == cent->currentState.clientNum
					|| trace.entityNum == cg.predictedPlayerState.clientNum)
				{//hit me or the vehicle I'm in
					cg_vehThirdPersonAlpha -= 0.1f*cg.frametime/50.0f;
					if ( cg_vehThirdPersonAlpha < cent->m_pVehicle->m_pVehicleInfo->cameraAlpha )
					{
						cg_vehThirdPersonAlpha = cent->m_pVehicle->m_pVehicleInfo->cameraAlpha;
					}
				}
				else
				{
					cg_vehThirdPersonAlpha += 0.1f*cg.frametime/50.0f;
					if ( cg_vehThirdPersonAlpha > 1.0f )
					{
						cg_vehThirdPersonAlpha = 1.0f;
					}
				}
				alpha = cg_vehThirdPersonAlpha;
			}
			else
			{//use the cvar
				//reset this
				cg_vehThirdPersonAlpha = 1.0f;
				//use the cvar
				alpha = cg_thirdPersonAlpha.value;
			}
		}
	}
	else if ( cg.predictedPlayerState.clientNum == cent->currentState.clientNum )
	{//it's me
		//reset this
		cg_vehThirdPersonAlpha = 1.0f;
		//use the cvar
		setFlags = RF_FORCE_ENT_ALPHA;
		alpha = cg_thirdPersonAlpha.value;
	}

	if ( alpha < 1.0f )
	{
		legs->renderfx |= setFlags;
		legs->shaderRGBA[3] = (unsigned char)(alpha * 255.0f);
	}
}

//[Kameleon] - Nerevar's Santa Hat feature. call somewhere in cg_players@void CG_Player
void CG_DrawCosmeticOnPlayer(centity_t* cent, int time, qhandle_t* gameModels, qhandle_t hatModel, refEntity_t parent, int position)
{
    int newBolt = 0;
    mdxaBone_t matrix;
    vec3_t boltOrg, bAngles;
    refEntity_t re;

    if (!cent->ghoul2)
    {
        return;
    }

    if (cent->currentState.eFlags & EF_DEAD)
    {
    	return;
    }

    if (!cg.renderingThirdPerson && cent->currentState.clientNum == cg.clientNum)
    {
    	return;
    }

    if (!cg.renderingThirdPerson && cg.snap->ps.clientNum == cent->currentState.clientNum && cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR && (cg.snap->ps.pm_flags & PMF_FOLLOW))
    {
    	return;
    }

    if (CG_IsMindTricked(cent->currentState.trickedentindex, cent->currentState.trickedentindex2, cent->currentState.trickedentindex3, cent->currentState.trickedentindex4, cg.snap->ps.clientNum))
    {
    	return;
    }

    if (position == 0)//hat
        newBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*head_top");
    else if (position == 1)//cape
    	newBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*back");
    else if (position == 2) {//grogu - no idea how to stop him from having limited roll/pitch angles
    	newBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*back");
    }

    if (newBolt != -1)
    {
    	memset(&re, 0, sizeof(refEntity_t));

    	// My angle fix :3 - Kameleon
    	VectorCopy(cent->lerpAngles, bAngles);
    	bAngles[PITCH] = 0;
    	bAngles[YAW] = cent->turAngles[YAW];

    	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, newBolt, &matrix, bAngles, cent->lerpOrigin, time, gameModels, cent->modelScale);
    	BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, boltOrg);

    	BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_X, re.axis[0]); //fwd
    	BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_Y, re.axis[1]); //right
    	BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_Z, re.axis[2]); //up/down

    	VectorMA(boltOrg, 0, re.axis[1], boltOrg);
    	VectorMA(boltOrg, 0, re.axis[1], boltOrg);
    	VectorMA(boltOrg, -2, re.axis[2], boltOrg);

		//rotational transitions
		//configure the initial rotational axis
		/*VectorCopy(axis[1], ent.axis[0]);
		VectorScale(axis[0], -1, ent.axis[1]); //reversed since this is a right hand rule system.
		VectorCopy(axis[2], ent.axis[2]);

		//debug/config rotation statement.

		ApplyAxisRotation(ent.axis, PITCH, AngOffset[PITCH]);
		ApplyAxisRotation(ent.axis, YAW, AngOffset[YAW]);
		ApplyAxisRotation(ent.axis, ROLL, AngOffset[ROLL]);

		VectorCopy(boltOrg, ent.origin);*/
 
        re.hModel = hatModel;
        VectorCopy(boltOrg, re.lightingOrigin);
        VectorCopy(boltOrg, re.origin);

		re.renderfx = parent.renderfx;
		re.customShader = parent.customShader;
 
        trap->R_AddRefEntityToScene(&re);
    }
}
//[/Kameleon]

static void CG_DrawCosmeticOnPlayer2(centity_t* cent, int time, qhandle_t* gameModels, cosmeticItem_t *cosmetic, refEntity_t parent, int position)
{
	int newBolt = 0;
	mdxaBone_t matrix;
	vec3_t boltOrg, bAngles;
	refEntity_t re;

	if (!cosmetic)
	{
		return;
	}

	if (!cent->ghoul2)
	{
		return;
	}

	if (cent->currentState.eFlags & EF_DEAD)
	{
		return;
	}

	if (!cg.renderingThirdPerson && cent->currentState.clientNum == cg.clientNum)
	{
		return;
	}

	if (!cg.renderingThirdPerson && cg.snap->ps.clientNum == cent->currentState.clientNum && cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR && (cg.snap->ps.pm_flags & PMF_FOLLOW))
	{
		return;
	}

	if (CG_IsMindTricked(cent->currentState.trickedentindex, cent->currentState.trickedentindex2, cent->currentState.trickedentindex3, cent->currentState.trickedentindex4, cg.snap->ps.clientNum))
	{
		return;
	}

	if (position == 0)//hat
		newBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*head_top");
	else if (position == 1)//cape
		newBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*back");
	else if (position == 2) {//grogu - no idea how to stop him from having limited roll/pitch angles
		newBolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*back");
	}

	if (newBolt != -1)
	{
		memset(&re, 0, sizeof(refEntity_t));

		// My angle fix :3 - Kameleon
		VectorCopy(cent->lerpAngles, bAngles);
		bAngles[PITCH] = 0;
		bAngles[YAW] = cent->turAngles[YAW];

		trap->G2API_GetBoltMatrix(cent->ghoul2, 0, newBolt, &matrix, bAngles, cent->lerpOrigin, time, gameModels, cent->modelScale);
		BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, boltOrg);

		BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_X, re.axis[0]); //fwd
		BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_Y, re.axis[1]); //right
		BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_Z, re.axis[2]); //up/down

		VectorMA(boltOrg, 0, re.axis[1], boltOrg);
		VectorMA(boltOrg, 0, re.axis[1], boltOrg);
		VectorMA(boltOrg, -2, re.axis[2], boltOrg);

		boltOrg[0] += cosmetic->xOffset;
		boltOrg[1] += cosmetic->yOffset;
		boltOrg[2] += cosmetic->zOffset;

		//rotational transitions
		//configure the initial rotational axis
		/*VectorCopy(axis[1], ent.axis[0]);
		VectorScale(axis[0], -1, ent.axis[1]); //reversed since this is a right hand rule system.
		VectorCopy(axis[2], ent.axis[2]);

		//debug/config rotation statement.

		ApplyAxisRotation(ent.axis, PITCH, AngOffset[PITCH]);
		ApplyAxisRotation(ent.axis, YAW, AngOffset[YAW]);
		ApplyAxisRotation(ent.axis, ROLL, AngOffset[ROLL]);

		VectorCopy(boltOrg, ent.origin);*/


		re.hModel = cosmetic->handle;
		VectorCopy(boltOrg, re.lightingOrigin);
		VectorCopy(boltOrg, re.origin);

		re.renderfx = parent.renderfx;
		re.customShader = parent.customShader;

		trap->R_AddRefEntityToScene(&re);
	}
}
//[/Kameleon]

extern qboolean BG_InSlopeAnim( int anim );
extern void CG_CubeOutline(vec3_t mins, vec3_t maxs, int time, unsigned int color, float alpha);
/*
Players outside the view (cg_offscreenPlayers, default 1)

A player the camera cannot have in frame gets none of the work that only matters for drawing:
no bone angles, no shadow and splash traces, no model, saber blades, trails, lights or effects.
What can be heard is kept: the animation still advances (footsteps and other animation sounds
come from it) and the saber hum still plays from where the player is. Nothing is unloaded, so
there is no hitch when the player comes into view; the first drawn frame does the full work.
The test is a sphere of 160 units round the player against the view frustum, so a saber, a
shadow or an effect reaching in from just outside the frame is still drawn. 0 turns this off.
*/
int cgPlayersSkipped;
extern qboolean CG_CullPointAndRadius( const vec3_t pt, float radius );
static qboolean CG_PlayerOutsideView( centity_t *cent ) {
	static vmCvar_t cg_offscreenPlayers;
	static qboolean registered;
	vec3_t mid;

	if ( !registered ) {
		trap->Cvar_Register( &cg_offscreenPlayers, "cg_offscreenPlayers", "1", CVAR_ARCHIVE );
		registered = qtrue;
	}
	trap->Cvar_Update( &cg_offscreenPlayers );
	if ( !cg_offscreenPlayers.integer || !cg.snap ) {
		return qfalse;
	}
	if ( cent->currentState.eType != ET_PLAYER || cent->currentState.number >= MAX_CLIENTS
		|| cent->currentState.number == cg.snap->ps.clientNum || cent->currentState.number == cg.predictedPlayerState.clientNum
		|| cent->currentState.m_iVehicleNum || cent->currentState.heldByClient || cg.predictedPlayerState.m_iVehicleNum ) {
		return qfalse;	// the player being watched, and anyone riding or being carried, always gets the full work
	}
	VectorCopy( cent->lerpOrigin, mid );
	mid[2] += 12;
	return CG_CullPointAndRadius( mid, 160 );
}

double cgPlayerSect[8];
int cgPlayerSectOn;
static double cgpLast;
extern double CG_ProfNowUs( void );
#define CGP_MARK(i) do { if (cgPlayerSectOn) { const double n_ = CG_ProfNowUs(); cgPlayerSect[i] += n_ - cgpLast; cgpLast = n_; } } while (0)

// NicJK: where an off-hand weapon hangs while it is off (saberInfo_t.holsterPlace; lightsabers on the hip like
// SWTOR, WoW weapons where WoW sheathes them: sheathe types 1/2/4/7 back, 3/6 hip). 0 = stays in the hand.
static int CG_SaberHolsterPlace( const saberInfo_t *saber )
{
	switch ( saber->holsterPlace )
	{
	case SABER_HOLSTER_NONE:
		return 0;
	case SABER_HOLSTER_BACK:
		return SABER_HOLSTER_BACK;
	case SABER_HOLSTER_HIPS:
	case SABER_HOLSTER_LHIP:
		return SABER_HOLSTER_HIPS;
	default:
		break;
	}
	switch ( saber->wowSheathe )
	{
	case 1: case 2: case 4: case 7:
		return SABER_HOLSTER_BACK;
	default:
		return SABER_HOLSTER_HIPS;
	}
}

// NicJK: a WoW weapon (wowSheathe set) that is off hangs exactly where WoW and wowhead's viewer sheathe it: the
// weapon model's origin and axes at the character's sheath attachment, no turn of its own. The attachment is
// wowhead's for the item's sheathe type and hand (main hand / off hand): 26/27 back, 28 shield, 30/31 staff,
// 32/33 hips (the main hand on the left hip, the off hand on the right).
static int CG_WowSheathPoint( int sheathe, int hand )
{
	static const int points[10][2] = {
		{ 26, 27 }, { 26, 27 }, { 30, 31 }, { 32, 33 }, { 26, 27 }, { 26, 27 }, { 26, 27 }, { 26, 27 }, { 26, 27 }, { 33, 28 }
	};
	if ( sheathe < 0 || sheathe > 9 )
	{
		sheathe = 0;
	}
	return points[sheathe][hand ? 1 : 0];
}

// Those sheath frames on the stock humanoid skeleton (wow.export's stockSheaths of WoW's human male, fitted to the
// game's skeleton like its JA-skeleton characters): the game bone and the frame in that bone's bind frame (3x4 rows).
typedef struct { int point; const char *bone; float m[12]; } cgWowSheath_t;
static const cgWowSheath_t cgWowSheaths[] = {
	{ 26, "thoracic", { 0.483f, -0.0871f, -0.8713f, 7.9988f, 0.8746f, 0.0f, 0.4848f, -7.1863f, -0.0422f, -0.9962f, 0.0762f, 8.4872f } },
	{ 27, "thoracic", { 0.483f, 0.0871f, -0.8713f, 7.9989f, -0.8746f, 0.0f, -0.4848f, 7.1504f, -0.0422f, 0.9962f, 0.0762f, 9.9204f } },
	{ 28, "thoracic", { 0.2f, -0.1133f, 0.9732f, -4.7021f, -0.9795f, 0.0f, 0.2013f, -0.0179f, -0.0228f, -0.9936f, -0.1109f, 11.0593f } },
	{ 30, "thoracic", { -0.4826f, 0.0958f, 0.8706f, -1.7013f, 0.8746f, 0.0f, 0.4848f, 1.3261f, 0.0465f, 0.9954f, -0.0838f, 9.3606f } },
	{ 31, "thoracic", { -0.4826f, -0.0958f, 0.8706f, -1.7013f, -0.8746f, 0.0f, -0.4848f, -1.362f, 0.0465f, -0.9954f, -0.0838f, 10.605f } },
	{ 32, "lower_lumbar", { 0.7874f, 0.1426f, -0.5997f, -5.0457f, -0.1397f, 0.9888f, 0.0517f, 7.9411f, 0.6004f, 0.0431f, 0.7986f, -0.0079f } },
	{ 33, "lower_lumbar", { 0.7616f, -0.1621f, -0.6275f, -4.8128f, 0.1638f, 0.9849f, -0.0556f, -7.7378f, 0.6271f, -0.0604f, 0.7766f, -0.0642f } },
};

static const cgWowSheath_t *CG_StockWowSheath( int point )
{
	int i;
	for ( i = 0; i < (int)ARRAY_LEN( cgWowSheaths ); i++ )
	{
		if ( cgWowSheaths[i].point == point )
		{
			return &cgWowSheaths[i];
		}
	}
	return NULL;
}

#define CG_HOLSTER_WOW	100	// (a place: the hilt at a stock WoW sheath frame)
#define CG_HOLSTER_RHIP	101	// (a place: a lightsaber on the right hip - the main hand's, cg_holsterHipR)
#define CG_HOLSTER_CFG	102	// (a place: a holsters.cfg line - its tag and its matrix)

// NicJK: model-specific holster places - holsters.cfg (GameData/nicjk or any pk3; optional: without it, or without a
// line for a model, nothing changes). Where a weapon that is put away hangs, by this precedence:
//   1. model/saber  - a line for this model and this saber          e.g. NikolayAngelovFormal/saber_sidious_hd main ...
//   2. model        - a line for this model (any saber)            e.g. NikolayAngelov*  off  *hip_l  0 0 0 0 -9 0
//   3. the weapon's own default - its .sab holsterPlace / wowSheathe and the model's tags (*holster_r/l, *hip_r/l ...)
//   4. the fallback - the cg_holster* offsets
// Line: MODEL[/SABER]  main|off|both  TAG  [pitch yaw roll x y z]  (the turn and offset in the tag's frame, as the
// cg_holster* cvars). MODEL is the folder under models/players; "Name*" matches every model starting with Name; the
// most specific line wins. It only says WHERE: when a weapon is put away is unchanged (a lightsaber switched off stays
// in the hand; the off hand's in Fast stance, a sword switched off and everything while another weapon is out go to
// the belt). Read at start; /holsters_reload reads it again. Looked up again whenever a player's model or saber
// changes (cached per player by those names).
typedef struct {
	char	model[64];
	qboolean prefix;
	char	saber[64];
	int		slot;			// 0 main, 1 off, -1 both
	char	tag[64];
	float	m[12];
} cgHolsterCfg_t;
#define MAX_HOLSTER_CFG	512
static cgHolsterCfg_t cgHolsterCfg[MAX_HOLSTER_CFG];
static int cgHolsterCfgCount, cgHolsterCfgGen = 1;

void CG_LoadHolsterConfig( void )
{
	static char buf[65536];
	fileHandle_t f;
	int len;
	char *line, *next;

	cgHolsterCfgCount = 0;
	cgHolsterCfgGen++;
	len = trap->FS_Open( "holsters.cfg", &f, FS_READ );
	if ( !f || len <= 0 )
	{
		if ( f )
			trap->FS_Close( f );
		return;
	}
	if ( len >= (int)sizeof( buf ) )
	{
		Com_Printf( S_COLOR_YELLOW "holsters.cfg: larger than %d bytes, the rest is not read\n", (int)sizeof( buf ) - 1 );
		len = sizeof( buf ) - 1;
	}
	trap->FS_Read( buf, len, f );
	trap->FS_Close( f );
	buf[len] = 0;
	for ( line = buf; line && *line; line = next )
	{
		char name[128] = { 0 }, slot[16] = { 0 }, tag[64] = { 0 }, *c, *slash;
		float v[6] = { 0, 0, 0, 0, 0, 0 };
		vec3_t angles, axis[3];
		cgHolsterCfg_t *h;
		int n, i, j;

		next = strchr( line, '\n' );
		if ( next )
			*next++ = 0;
		if ( ( c = strstr( line, "//" ) ) != NULL )
			*c = 0;
		if ( ( c = strchr( line, '#' ) ) != NULL )
			*c = 0;
		n = sscanf( line, "%127s %15s %63s %f %f %f %f %f %f", name, slot, tag, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5] );
		if ( n <= 0 )
			continue;
		if ( n < 3 || ( Q_stricmp( slot, "main" ) && Q_stricmp( slot, "off" ) && Q_stricmp( slot, "both" ) ) )
		{
			Com_Printf( S_COLOR_YELLOW "holsters.cfg: line \"%s\" left out (MODEL[/SABER] main|off|both TAG [pitch yaw roll x y z])\n", line );
			continue;
		}
		if ( cgHolsterCfgCount >= MAX_HOLSTER_CFG )
		{
			Com_Printf( S_COLOR_YELLOW "holsters.cfg: more than %d lines, the rest are left out\n", MAX_HOLSTER_CFG );
			break;
		}
		h = &cgHolsterCfg[cgHolsterCfgCount++];
		memset( h, 0, sizeof( *h ) );
		slash = strchr( name, '/' );
		if ( slash )
		{
			*slash = 0;
			Q_strncpyz( h->saber, slash + 1, sizeof( h->saber ) );
		}
		Q_strncpyz( h->model, name, sizeof( h->model ) );
		n = strlen( h->model );
		if ( n && h->model[n - 1] == '*' )
		{
			h->model[n - 1] = 0;
			h->prefix = qtrue;
		}
		h->slot = !Q_stricmp( slot, "main" ) ? 0 : ( !Q_stricmp( slot, "off" ) ? 1 : -1 );
		Q_strncpyz( h->tag, tag, sizeof( h->tag ) );
		VectorSet( angles, v[0], v[1], v[2] );
		AnglesToAxis( angles, axis );
		for ( i = 0; i < 3; i++ )
		{
			for ( j = 0; j < 3; j++ )
				h->m[i * 4 + j] = axis[j][i];
			h->m[i * 4 + 3] = v[3 + i];
		}
	}
	Com_Printf( "holsters.cfg: %d model-specific holster line(s)\n", cgHolsterCfgCount );
}

void CG_HolstersReload_f( void )
{
	CG_LoadHolsterConfig();
}

// -> the line for this model, hand and saber (most specific), or NULL; *source 1 = model/saber line, 2 = model line
static const cgHolsterCfg_t *CG_HolsterConfigFind( const char *model, const char *saber, int s, int *source )
{
	const cgHolsterCfg_t *best = NULL;
	int bestScore = 0, i;
	for ( i = 0; i < cgHolsterCfgCount; i++ )
	{
		const cgHolsterCfg_t *h = &cgHolsterCfg[i];
		int score;
		if ( h->slot >= 0 && h->slot != s )
			continue;
		if ( h->saber[0] && Q_stricmp( h->saber, saber ) )
			continue;
		if ( h->prefix ? Q_stricmpn( h->model, model, strlen( h->model ) ) : Q_stricmp( h->model, model ) )
			continue;
		score = ( h->saber[0] ? 2000 : 0 ) + ( h->prefix ? (int)strlen( h->model ) : 1000 ) + ( h->slot >= 0 ? 1 : 0 );
		if ( score > bestScore )
		{
			bestScore = score;
			best = h;
		}
	}
	if ( source )
		*source = best ? ( best->saber[0] ? 1 : 2 ) : 0;
	return best;
}

static const cgHolsterCfg_t *CG_HolsterConfig( centity_t *cent, const clientInfo_t *ci, int s, int *source )
{
	static struct { int gen; char key[160]; const cgHolsterCfg_t *hit; int source; } cache[MAX_CLIENTS][MAX_SABERS];
	const int num = cent->currentState.number;
	char key[160];
	if ( !cgHolsterCfgCount )
	{
		if ( source )
			*source = 0;
		return NULL;
	}
	if ( num < 0 || num >= MAX_CLIENTS )
	{
		return CG_HolsterConfigFind( ci->modelName, ci->saber[s].name, s, source );
	}
	Com_sprintf( key, sizeof( key ), "%s|%s", ci->modelName, ci->saber[s].name );
	if ( cache[num][s].gen != cgHolsterCfgGen || strcmp( cache[num][s].key, key ) )
	{ // (a new model or saber, or the file read again: look it up again)
		cache[num][s].gen = cgHolsterCfgGen;
		Q_strncpyz( cache[num][s].key, key, sizeof( cache[num][s].key ) );
		cache[num][s].hit = CG_HolsterConfigFind( ci->modelName, ci->saber[s].name, s, &cache[num][s].source );
	}
	if ( source )
		*source = cache[num][s].source;
	return cache[num][s].hit;
}

static const char *CG_HolsterSourceName( int source, int place )
{
	if ( source == 1 )
		return "holsters.cfg model/saber";
	if ( source == 2 )
		return "holsters.cfg model";
	if ( place == CG_HOLSTER_WOW )
		return "weapon default (WoW sheath)";
	if ( place )
		return "weapon default (holsterPlace) + cg_holster* offsets";
	return "model tag";
}

// NicJK: turns and moves a hilt hung at a hip/back tag (cg_holsterHip for lightsabers, cg_holsterSwordHip for
// WoW and other bladeless weapons, cg_holsterBack; "pitch yaw roll x y z" in the
// tag's frame) with a bone override on the hilt model's root bone - the blade bolts and blade effects follow it.
// place 0 removes it. Needs the NicJK engine (nicjk_cgext); elsewhere the hilt hangs at the tag unturned.
// The hilt's turn and offset in the frame of the tag it hangs at, for a place (see CG_SetHolsterMatrix); place 0 = none.
static void CG_HolsterOffsetMatrix( int place, qboolean sword, const float *wowMatrix, mdxaBone_t *m )
{
	int i, j;
	memset( m, 0, sizeof( *m ) );
	if ( ( place == CG_HOLSTER_WOW || place == CG_HOLSTER_CFG ) && wowMatrix )
	{ // (a WoW weapon at its sheath frame: the whole matrix, worked out by the caller)
		for ( i = 0; i < 3; i++ )
		{
			for ( j = 0; j < 4; j++ )
			{
				m->matrix[i][j] = wowMatrix[i * 4 + j];
			}
		}
	}
	else if ( place )
	{
		float v[6] = { 0, 0, 0, 0, 0, 0 };
		vec3_t angles, axis[3];
		sscanf( place == SABER_HOLSTER_BACK ? cg_holsterBack.string
			: ( sword ? cg_holsterSwordHip.string : ( place == CG_HOLSTER_RHIP ? cg_holsterHipR.string : cg_holsterHip.string ) ),
			"%f %f %f %f %f %f",
			&v[0], &v[1], &v[2], &v[3], &v[4], &v[5] );
		VectorSet( angles, v[0], v[1], v[2] );
		AnglesToAxis( angles, axis );
		for ( i = 0; i < 3; i++ )
		{
			for ( j = 0; j < 3; j++ )
			{
				m->matrix[i][j] = axis[j][i];
			}
			m->matrix[i][3] = v[3 + i];
		}
	}
	else
	{
		m->matrix[0][0] = m->matrix[1][1] = m->matrix[2][2] = 1.0f;
	}
}

static void CG_SetHolsterMatrix( centity_t *cent, int saberNum, int place, qboolean sword, const float *wowMatrix )
{
	static int applied[MAX_GENTITIES][MAX_SABERS];
	static const char *rootBones[] = { "ModView internal default", "model_root" };
	static int engineHasIt = -1;
	int *last = &applied[cent->currentState.number][saberNum];
	mdxaBone_t m;
	int i;

	if ( !place && !*last )
	{
		return;
	}
	if ( engineHasIt < 0 )
	{ // (a ROM cvar the NicJK engine sets before it loads the cgame; another engine has no such import)
		char buf[16];
		trap->Cvar_VariableStringBuffer( "nicjk_cgext", buf, sizeof( buf ) );
		engineHasIt = ( atoi( buf ) >= 1 );
	}
	if ( !engineHasIt )
	{
		return;
	}
	CG_HolsterOffsetMatrix( place, sword, wowMatrix, &m );
	for ( i = 0; i < (int)ARRAY_LEN( rootBones ); i++ )
	{
		if ( trap->ext.G2API_SetBoneAnglesMatrix( cent->ghoul2, saberNum + 1, rootBones[i], &m,
			place ? BONE_ANGLES_PREMULT : 0, 0, cg.time ) )
		{
			break;
		}
	}
	*last = place;
}

// NicJK: a player who switches from the lightsaber to another weapon wears the saber setup - each hilt, single, dual or
// staff, as it is - on the body until the saber is drawn again (brief 7.6). This is the weapon switch only: a saber
// that is merely switched off stays in the hand (base JKA), the off hand's in Fast stance is handled above.
// The hilts are drawn as their own render entities at the holster tags, so the player's own model slots (1/2 the
// weapon in each hand, 3 the jetpack) are untouched and nothing can stay linked after a switch, a respawn or a model
// change; the place is worked out each frame from the current model's tags. Who had the saber: the local player's own
// weapons (exact); anyone else from having been seen holding it since their last death (other clients are not sent
// a player's weapons). Visual only.
static qboolean cgHadSaber[MAX_CLIENTS];

// The hilts drawn on the body: an instance of each client's saber model of its own. The saber instances the hands
// use (clientInfo_t.ghoul2Weapons) are bolt-linked to a hand and are not drawn on their own. Made again when the
// saber model or skin changes; freed at cgame shutdown (CG_FreeHolsterGhoul2).
#define HOLSTER_NPCS	8	// (thrown sabers of NPCs: they share these)
static void *cgHolsterG2[MAX_CLIENTS + HOLSTER_NPCS][MAX_SABERS];
static char cgHolsterG2Model[MAX_CLIENTS + HOLSTER_NPCS][MAX_SABERS][MAX_QPATH];
static int cgHolsterG2Skin[MAX_CLIENTS + HOLSTER_NPCS][MAX_SABERS];

void CG_FreeHolsterGhoul2( void )
{
	int c, s;
	for ( c = 0; c < MAX_CLIENTS + HOLSTER_NPCS; c++ )
	{
		for ( s = 0; s < MAX_SABERS; s++ )
		{
			if ( cgHolsterG2[c][s] && trap->G2_HaveWeGhoul2Models( cgHolsterG2[c][s] ) )
			{
				trap->G2API_CleanGhoul2Models( &cgHolsterG2[c][s] );
			}
			cgHolsterG2[c][s] = NULL;
			cgHolsterG2Model[c][s][0] = 0;
		}
	}
}

static void *CG_HolsterGhoul2( int client, int s, const saberInfo_t *saber )
{
	if ( !cgHolsterG2[client][s] || Q_stricmp( cgHolsterG2Model[client][s], saber->model ) || cgHolsterG2Skin[client][s] != saber->skin )
	{
		if ( cgHolsterG2[client][s] && trap->G2_HaveWeGhoul2Models( cgHolsterG2[client][s] ) )
		{
			trap->G2API_CleanGhoul2Models( &cgHolsterG2[client][s] );
		}
		cgHolsterG2[client][s] = NULL;
		trap->G2API_InitGhoul2Model( &cgHolsterG2[client][s], saber->model, 0, saber->skin, 0, 0, 0 );
		if ( cgHolsterG2[client][s] && saber->skin )
		{
			trap->G2API_SetSkin( cgHolsterG2[client][s], 0, saber->skin, saber->skin );
		}
		Q_strncpyz( cgHolsterG2Model[client][s], saber->model, sizeof( cgHolsterG2Model[client][s] ) );
		cgHolsterG2Skin[client][s] = saber->skin;
	}
	return ( cgHolsterG2[client][s] && trap->G2_HaveWeGhoul2Models( cgHolsterG2[client][s] ) ) ? cgHolsterG2[client][s] : NULL;
}

void CG_AxisToAnglesNJ( vec3_t axis[3], vec3_t angles )
{
	const float len = sqrtf( axis[0][0] * axis[0][0] + axis[0][1] * axis[0][1] );
	if ( len > 1e-5f )
	{
		angles[YAW] = RAD2DEG( atan2f( axis[0][1], axis[0][0] ) );
		angles[PITCH] = RAD2DEG( atan2f( -axis[0][2], len ) );
		angles[ROLL] = RAD2DEG( atan2f( axis[1][2], axis[2][2] ) );
	}
	else
	{ // looking straight up or down
		angles[YAW] = RAD2DEG( atan2f( -axis[1][0], axis[1][1] ) );
		angles[PITCH] = axis[0][2] > 0 ? -90.0f : 90.0f;
		angles[ROLL] = 0;
	}
}

// The turn of a hilt at its holster as its root-bone override on its own instance (the NicJK engine's import, as
// CG_SetHolsterMatrix uses on a linked hilt). qfalse: the engine has no such import.
static qboolean CG_HolsterOverrideRoot( void *ghoul2, const mdxaBone_t *m, int place )
{
	static const char *rootBones[] = { "ModView internal default", "model_root" };
	static int engineHasIt = -1;
	int i;
	if ( engineHasIt < 0 )
	{
		char buf[16];
		trap->Cvar_VariableStringBuffer( "nicjk_cgext", buf, sizeof( buf ) );
		engineHasIt = ( atoi( buf ) >= 1 );
	}
	if ( !engineHasIt )
	{
		return qfalse;
	}
	for ( i = 0; i < (int)ARRAY_LEN( rootBones ); i++ )
	{
		if ( trap->ext.G2API_SetBoneAnglesMatrix( ghoul2, 0, rootBones[i], (mdxaBone_t *)m,
			place ? BONE_ANGLES_PREMULT : 0, 0, cg.time ) )
		{
			break;
		}
	}
	return qtrue;
}

// NicJK: a power that throws both lightsabers (cg_expforce.c has the line and the times): each spins out from its own
// hand, a little to its own side, and comes back to where that hand is by then. They are the sabers he holds, drawn
// from instances of their own; the hilts in his hands are taken off meanwhile (CG_HiltsInHands). qfalse: not thrown
#define THROW_APART		62.0f	// at the end of the line, to each side
#define THROW_LEAVES	150		// ms in which they take up the line from the hand
#define THROW_SPIN		1.44f	// degrees in a ms
#define THROW_MIDDLE	14.0f	// from the hilt's end to the point about which it turns

static qboolean CG_DrawThrownSabers( centity_t *cent, clientInfo_t *ci, const refEntity_t *body )
{
	static centity_t	flying[MAX_SABERS];
	const xfThrow_t		*t = CG_ExpForce_Thrown( cent->currentState.number );
	const int			num = cent->currentState.number;
	const int			slot = num < MAX_CLIENTS ? num : MAX_CLIENTS + num % HOLSTER_NPCS;
	const int			since = t ? cg.time - t->start : 0;
	vec3_t				line, forward, right, up;
	int					s, i, b;

	if ( !t || !ci->saber[1].model[0] || !cent->ghoul2 )
	{
		return qfalse;
	}
	VectorSubtract( t->to, t->from, line );
	if ( VectorNormalize2( line, forward ) < 1.0f )
	{
		AngleVectors( cent->turAngles, forward, NULL, NULL );
	}
	VectorSet( right, forward[1], -forward[0], 0 );
	if ( VectorNormalize( right ) < 0.01f )
	{	// straight up or down
		AngleVectors( cent->turAngles, NULL, right, NULL );
	}
	CrossProduct( right, forward, up );

	for ( s = 0; s < MAX_SABERS; s++ )
	{
		saberInfo_t			*saber = &ci->saber[s];
		centity_t			*fly = &flying[s];
		const float			side = s ? -1.0f : 1.0f, turn = DEG2RAD( since * THROW_SPIN * side ), lean = DEG2RAD( t->tilt * side );
		void				*g2 = CG_HolsterGhoul2( slot, s, saber );
		mdxaBone_t			hand;
		vec3_t				home, far, at, across, axis[3], angles;
		refEntity_t			ent;
		trace_t				tr;
		float				f;

		if ( !g2 )
		{
			continue;
		}
		trap->G2API_GetBoltMatrix( cent->ghoul2, 0, s ? ci->bolt_lhand : ci->bolt_rhand, &hand, cent->turAngles, cent->lerpOrigin, cg.time,
			cgs.gameModels, cent->modelScale );
		BG_GiveMeVectorFromMatrix( &hand, ORIGIN, home );
		VectorMA( t->to, THROW_APART * side, right, far );
		CG_Trace( &tr, t->to, NULL, NULL, far, num, CONTENTS_SOLID );
		VectorCopy( tr.endpos, far );
		if ( since < t->out )
		{	// (the line starts at his chest, the saber in his hand)
			const float	leaves = Com_Clamp( 0, 1, (float)since / THROW_LEAVES );
			f = (float)since / t->out;
			for ( i = 0; i < 3; i++ )
			{
				const float start = home[i] + ( t->from[i] - home[i] ) * leaves;
				at[i] = start + ( far[i] - start ) * f;
			}
		}
		else
		{
			f = (float)( since - t->out ) / t->back;
			for ( i = 0; i < 3; i++ )
			{
				at[i] = far[i] + ( home[i] - far[i] ) * f;
			}
		}

		// the blade goes round in a plane that has the line of flight in it; the blade is the model's own upwards axis
		for ( i = 0; i < 3; i++ )
		{
			across[i] = right[i] * cosf( lean ) + up[i] * sinf( lean );
		}
		for ( i = 0; i < 3; i++ )
		{
			axis[2][i] = forward[i] * cosf( turn ) + across[i] * sinf( turn );
		}
		CrossProduct( forward, across, axis[1] );
		VectorNormalize( axis[1] );
		CrossProduct( axis[1], axis[2], axis[0] );
		CG_AxisToAnglesNJ( axis, angles );
		VectorMA( at, -THROW_MIDDLE, axis[2], at );

		// (as on his belt, this instance may have a turn of its own there)
		{
			mdxaBone_t straight;
			CG_HolsterOffsetMatrix( 0, qfalse, NULL, &straight );
			CG_HolsterOverrideRoot( g2, &straight, 0 );
		}
		for ( b = 0; b < saber->numBlades; b++ )
		{
			if ( trap->G2API_AddBolt( g2, 0, va( "*blade%i", b + 1 ) ) == -1 && !b )
			{
				trap->G2API_AddBolt( g2, 0, "*flash" );
				break;
			}
		}

		memset( &ent, 0, sizeof( ent ) );
		VectorCopy( at, ent.origin );
		VectorCopy( at, ent.oldorigin );
		VectorCopy( angles, ent.angles );
		AnglesToAxis( angles, ent.axis );
		ent.renderfx = body->renderfx & RF_MINLIGHT;
		ent.ghoul2 = g2;
		ent.radius = 64;
		trap->R_AddRefEntityToScene( &ent );

		memset( fly, 0, sizeof( *fly ) );
		fly->currentState.number = ENTITYNUM_NONE;
		fly->ghoul2 = g2;
		VectorCopy( at, fly->lerpOrigin );
		VectorCopy( angles, fly->lerpAngles );
		for ( b = 0; b < saber->numBlades; b++ )
		{
			CG_AddSaberBlade( cent, fly, NULL, 0, 0, s, b, at, angles, qtrue, qfalse );
		}
		if ( saber->numBlades > 2 )
		{
			CG_DoSaberLight( saber, cent->currentState.clientNum, s );
		}
		if ( !s )
		{
			trap->S_AddLoopingSound( t->carrier, at, vec3_origin, trap->S_RegisterSound( "sound/weapons/saber/saberspin.wav" ) );
		}
	}
	return qtrue;
}

static qboolean powerHiltsOff[MAX_GENTITIES];

// The hilts leave the hands with the blades. Their models are taken off the player, as the game does it with the one saber of its own
// throw: shrunk to nothing they would be seen, since the renderer smooths the bones of a player's models and gives them their size back
#include "cg_quake_hilt.inc"
static void CG_HiltsInHands( centity_t *cent, qboolean there )
{
	qboolean		*const isOff = &powerHiltsOff[cent->currentState.number];
	int				s;

	if ( there )
	{
		if ( *isOff && !trap->G2API_HasGhoul2ModelOnIndex( &(cent->ghoul2), 1 ) )
		{
			CG_CopyG2WeaponInstance( cent, WP_SABER, cent->ghoul2 );
		}
		*isOff = qfalse;
		return;
	}
	for ( s = MAX_SABERS; s > 0; s-- )
	{
		if ( trap->G2API_HasGhoul2ModelOnIndex( &(cent->ghoul2), s ) )
		{
			trap->G2API_RemoveGhoul2Model( &(cent->ghoul2), s );
		}
	}
	*isOff = qtrue;
}

static void CG_DrawWeaponSwitchHolsters( centity_t *cent, clientInfo_t *ci, const refEntity_t *body, qboolean away )
{
	const int num = cent->currentState.number;
	const int slot = num < MAX_CLIENTS ? num : MAX_CLIENTS + num % HOLSTER_NPCS;
	const qboolean ownSkel = CG_OwnSkeletonPlayer( ci->modelName );
	qboolean hasSaber;
	int s;

	// (away: out of his hands for a power, CG_ExpForce_WeaponAway. That NPCs have too)
	if ( !away && ( num < 0 || num >= MAX_CLIENTS || cent->currentState.eType != ET_PLAYER ) )
	{
		return;
	}
	if ( cent->currentState.eFlags & EF_DEAD )
	{
		if ( num < MAX_CLIENTS )
		{
			cgHadSaber[num] = qfalse;
		}
		return;
	}
	if ( !away && cent->currentState.weapon == WP_SABER )
	{
		cgHadSaber[num] = qtrue;
		return;
	}
	if ( away )
	{
		hasSaber = qtrue;
	}
	else if ( cg.snap && num == cg.snap->ps.clientNum && !cg.demoPlayback )
	{
		hasSaber = ( cg.predictedPlayerState.stats[STAT_WEAPONS] & ( 1 << WP_SABER ) ) ? qtrue : qfalse;
	}
	else
	{
		hasSaber = cgHadSaber[num];
	}
	if ( !hasSaber || !ci->saber[0].model[0] )
	{
		return;
	}

	for ( s = 0; s < MAX_SABERS; s++ )
	{
		saberInfo_t *saber = &ci->saber[s];
		const qboolean sword = ( saber->wowSheathe > 0 || ( saber->saberFlags2 & SFL2_NO_BLADE ) ) ? qtrue : qfalse;
		int bolt = -1, place = 0, hsrc = 0;
		float wowMatrix[12];
		mdxaBone_t boltMat, offset, world;
		refEntity_t ent;
		void *holsterG2;
		vec3_t axis[3];
		int i, j;

		if ( !saber->model[0] )
		{
			continue;
		}
		if ( s == 0 ? !cg_saberHolster.integer : !cg_offhandHolster.integer )
		{
			continue;
		}
		{ // a holsters.cfg line for this model (and saber) says where (precedence 1-2)
			const cgHolsterCfg_t *hc = CG_HolsterConfig( cent, ci, s, &hsrc );
			if ( hc && ( bolt = trap->G2API_AddBolt( cent->ghoul2, 0, hc->tag ) ) >= 0 )
			{
				memcpy( wowMatrix, hc->m, sizeof( wowMatrix ) );
				place = CG_HOLSTER_CFG;
			}
			else
			{
				bolt = -1;
				hsrc = 0;
			}
		}
		if ( bolt < 0 && saber->wowSheathe > 0 )
		{ // a WoW weapon: its WoW sheath (the model's own tag, or the stock skeleton's frame for it)
			const int point = CG_WowSheathPoint( saber->wowSheathe, s );
			bolt = trap->G2API_AddBolt( cent->ghoul2, 0, va( "*wsheath_%d", point ) );
			if ( bolt < 0 && !ownSkel )
			{
				const cgWowSheath_t *sheath = CG_StockWowSheath( point );
				if ( sheath && ( bolt = trap->G2API_AddBolt( cent->ghoul2, 0, sheath->bone ) ) >= 0 )
				{
					static const float identity[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
					const float *u = saber->wowHasUnGrip ? saber->wowUnGrip : identity;
					int r, c;
					for ( r = 0; r < 3; r++ )
					{
						for ( c = 0; c < 4; c++ )
						{
							wowMatrix[r * 4 + c] = sheath->m[r * 4] * u[c] + sheath->m[r * 4 + 1] * u[4 + c] + sheath->m[r * 4 + 2] * u[8 + c]
								+ ( c == 3 ? sheath->m[r * 4 + 3] : 0.0f );
						}
					}
					place = CG_HOLSTER_WOW;
				}
			}
		}
		if ( bolt < 0 && !sword )
		{ // a lightsaber: the model's own belt socket (own skeletons, the Durasteel Studio's SWTOR characters)
			bolt = trap->G2API_AddBolt( cent->ghoul2, 0, s ? "*holster_l" : "*holster_r" );
		}
		if ( bolt < 0 )
		{ // the hip or the back (a two-handed staff on the back)
			place = ( saber->saberFlags & SFL_TWO_HANDED ) && saber->holsterPlace == SABER_HOLSTER_NONE
				? SABER_HOLSTER_BACK : CG_SaberHolsterPlace( saber );
			if ( !place )
			{
				place = SABER_HOLSTER_HIPS;
			}
			bolt = trap->G2API_AddBolt( cent->ghoul2, 0, place == SABER_HOLSTER_BACK ? "*back" : ( s ? "*hip_l" : "*hip_r" ) );
			if ( bolt >= 0 && place != SABER_HOLSTER_BACK && !s )
			{
				place = CG_HOLSTER_RHIP;
			}
		}
		if ( bolt < 0 )
		{
			continue;
		}

		trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt, &boltMat, cent->turAngles, cent->lerpOrigin, cg.time,
			cgs.gameModels, cent->modelScale );
		CG_HolsterOffsetMatrix( place, sword, wowMatrix, &offset );
		holsterG2 = CG_HolsterGhoul2( slot, s, saber );
		if ( !holsterG2 )
		{
			continue;
		}
		if ( CG_HolsterOverrideRoot( holsterG2, &offset, place ) )
		{ // the hilt at the tag and the turn as the hilt's own root-bone override - exactly as a hilt linked to the
		  // tag gets it (CG_SetHolsterMatrix), so a model whose root bone is turned (a WoW weapon) hangs the same
			world = boltMat;
		}
		else
		{ // (an engine without the NicJK extension: the turn folded into the hilt's place)
			for ( i = 0; i < 3; i++ )
			{ // world = bolt * offset
				for ( j = 0; j < 4; j++ )
				{
					world.matrix[i][j] = boltMat.matrix[i][0] * offset.matrix[0][j] + boltMat.matrix[i][1] * offset.matrix[1][j]
						+ boltMat.matrix[i][2] * offset.matrix[2][j] + ( j == 3 ? boltMat.matrix[i][3] : 0.0f );
				}
			}
		}

		memset( &ent, 0, sizeof( ent ) );
		for ( i = 0; i < 3; i++ )
		{
			vec3_t col;
			VectorSet( col, world.matrix[0][i], world.matrix[1][i], world.matrix[2][i] );
			VectorNormalize2( col, axis[i] );
			ent.origin[i] = world.matrix[i][3];
		}
		CG_AxisToAnglesNJ( axis, ent.angles );
		AnglesToAxis( ent.angles, ent.axis );

		VectorCopy( ent.origin, ent.oldorigin );
		VectorCopy( body->lightingOrigin, ent.lightingOrigin );
		ent.renderfx = body->renderfx & ( RF_THIRD_PERSON | RF_LIGHTING_ORIGIN | RF_MINLIGHT | RF_SHADOW_PLANE );
		ent.shadowPlane = body->shadowPlane;
		ent.ghoul2 = holsterG2;
		ent.radius = 32;
		VectorCopy( cent->modelScale, ent.modelScale );
		trap->R_AddRefEntityToScene( &ent );
		if ( cg_poseDebug.integer == 8 )
		{ // (tests: once per change - weapon, model, saber, where it hangs and from which setting)
			static int lastSwitch[MAX_CLIENTS][MAX_SABERS];
			const int sig = 1 + bolt + 1000 * place + 100000 * cent->currentState.weapon;
			if ( lastSwitch[num][s] != sig )
			{
				lastSwitch[num][s] = sig;
				Com_Printf( "holster(weapon switch): ent %d %s %s hand %s: another weapon out (weapon %d) - on the body (bolt %d, %s) t %d\n",
					num, ci->modelName, s ? "off" : "main", saber->name, cent->currentState.weapon, bolt,
					CG_HolsterSourceName( hsrc, place ), cg.time );
			}
		}
	}
}

// Mirror SP's separate cinematicModel. The weapon slots (1 and 2) and
// jetpack (3) change independently. Attach through the real hand bolt.
static void CG_CampaignHandModel( centity_t *cent )
{
	const int slot = 4;
	const int state = cent->currentState.bolt2;
	const int wanted = (state & CAMPAIGN_HAND_MODEL) && !(cent->currentState.eFlags & EF_DEAD) ? state : 0;
	const int model = wanted & CAMPAIGN_HAND_INDEX;
	const char *path;
	void *prop = NULL;
	int bolt;

	if ( !cent->ghoul2 || (!wanted && !cent->campaignHandModel) )
		return;
	if ( trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, slot ) )
	{
		if ( wanted == cent->campaignHandModel )
			return;
		trap->G2API_RemoveGhoul2Model( &cent->ghoul2, slot );
	}
	cent->campaignHandModel = 0;
	if ( !model || model >= MAX_MODELS )
		return;
	path = CG_ConfigString( CS_MODELS + model );
	if ( !path || !path[0] )
		return;
	bolt = trap->G2API_AddBolt( cent->ghoul2, 0, (wanted & CAMPAIGN_HAND_LEFT) ? "*l_hand" : "*r_hand" );
	if ( bolt >= 0 && trap->G2API_InitGhoul2Model( &prop, path, 0, 0, 0, 0, 0 ) >= 0 )
	{
		trap->G2API_SetBoltInfo( prop, 0, bolt );
		trap->G2API_CopySpecificGhoul2Model( prop, 0, cent->ghoul2, slot );
		cent->campaignHandModel = wanted;
		if ( cg_debugAnim.integer == -2 )
			Com_Printf( "CAMPPROP %d actor=%d hand=%s model=%s attached=%d\n", cg.time,
				cent->currentState.number, (wanted & CAMPAIGN_HAND_LEFT) ? "left" : "right", path,
				trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, slot ) );
	}
	if ( prop )
		trap->G2API_CleanGhoul2Models( &prop );
}

static qboolean CG_CampaignAcademyMap( void )
{
	const char *map = cgs.rawmapname;
	if ( !Q_stricmpn( map, "maps/", 5 ) )
		map += 5;
	for ( int i = 0; i < ARRAY_LEN( academyMaps ); i++ )
		if ( !Q_stricmp( map, academyMaps[i].map ) )
			return qtrue;
	return qfalse;
}

// SP advances an active blade by its full length per second. A second
// draw of this actor in the same frame must not advance the blade twice.
static void CG_CampaignBladeFrame( saberInfo_t *saber, int now, int elapsed, qboolean superBreak )
{
	if ( elapsed <= 0 )
		return;
	for ( int b = 0; b < saber->numBlades; b++ )
	{
		bladeInfo_t *blade = &saber->blade[b];
		const float target = blade->desiredLength < 0 ? blade->lengthMax : blade->desiredLength;
		const float step = blade->lengthMax / 10.0f * elapsed / 100.0f;
		if ( blade->extendDebounce == now )
			continue;
		blade->extendDebounce = now;
		if ( blade->length < target )
		{
			blade->length += step;
			if ( superBreak || blade->length > target )
				blade->length = target;
		}
		else if ( blade->length > target )
		{
			blade->length -= step;
			if ( blade->length < target )
				blade->length = target;
		}
	}
}

// SP loops force/heal2 on the chest for up to three seconds. The MP
// effect API has no matching stop call, so issue one burst per repeat
// while the power is active. This also handles a remote player cancelling.
typedef struct {
	int end, next;
} campaignHealPulse_t;
static campaignHealPulse_t campaignHealPulse[MAX_GENTITIES];

static void CG_CampaignHeal( centity_t *cent )
{
	const entityState_t *state = &cent->currentState;
	campaignHealPulse_t *pulse = &campaignHealPulse[state->number];
	int bolt, effect;

	if ( !(state->forcePowersActive & (1 << FP_HEAL)) || (state->eFlags & EF_DEAD) )
	{
		pulse->end = 0;
		return;
	}
	if ( !pulse->end || cg.time < pulse->end - 3000 )
	{
		if ( !CG_CampaignAcademyMap() )
			return;
		pulse->next = cg.time;
		pulse->end = cg.time + 3000;
	}
	if ( cg.time < pulse->next || cg.time >= pulse->end || !cent->ghoul2 )
		return;

	// Retain the cadence from heal2.efx without replaying missed bursts.
	pulse->next += ( ( cg.time - pulse->next ) / 300 + 1 ) * 300;
	bolt = trap->G2API_AddBolt( cent->ghoul2, 0, "thoracic" );
	if ( bolt < 0 )
		return;
	effect = trap->FX_RegisterEffect( "force/heal2" );
	if ( effect > 0 )
		trap->FX_PlayBoltedEffectID( effect, cent->lerpOrigin, cent->ghoul2, bolt, state->number, 0, 0, qtrue );
}

void CG_Player( centity_t *cent ) {
	clientInfo_t	*ci;
	refEntity_t		legs;
	refEntity_t		torso;
	int				clientNum;
	int				renderfx;
	qboolean		shadow = qfalse;
	float			shadowPlane = 0;
	vec3_t			rootAngles;
	float			angle;
	vec3_t			angles, dir, elevated, enang, seekorg;
	int				iwantout = 0, successchange = 0;
	int				team;
	mdxaBone_t 		boltMatrix, lHandMatrix;
	mdxaBone_t 		headMatrix; //fpls
	int				doAlpha = 0;
	qboolean		gotLHandMatrix = qfalse;
	qboolean		castRaised = qtrue;
	vec3_t			castLead = { 0, 0, 0 };
	qboolean		g2HasWeapon = qfalse;
	qboolean		saberAway = qfalse;		// NicJK: out of his hands for a power of the expanded Force powers
	qboolean		drawPlayerSaber = qfalse;
	qboolean		checkDroidShields = qfalse;

	// SP's camera owns the scene. The live clients are parked by the
	// server while NPC_Player doubles perform the script. Test entity
	// type, since a double can share the player's model and client info.
	if ( cent->currentState.eType == ET_PLAYER && CG_CampaignCameraOn() )
		return;

	if (cgPlayerSectOn) cgpLast = CG_ProfNowUs();

	if (cent->currentState.eFlags & EF_RADAROBJECT)
	{
		CG_AddRadarEnt(cent);
	}
	if (cent->currentState.eFlags2 & EF2_BRACKET_ENTITY)
	{
		if ( CG_InFighter() ) //
		{//only bracken when in a fighter
			CG_AddBracketedEnt(cent);
		}
	}


	//first if we are not an npc and we are using an emplaced gun then make sure our
	//angles are visually capped to the constraints (otherwise it's possible to lerp
	//a little outside and look kind of twitchy)
	if (cent->currentState.weapon == WP_EMPLACED_GUN &&
		cent->currentState.otherEntityNum2)
	{
		float empYaw;

		if (BG_EmplacedView(cent->lerpAngles, cg_entities[cent->currentState.otherEntityNum2].currentState.angles, &empYaw, cg_entities[cent->currentState.otherEntityNum2].currentState.origin2[0]))
		{
			cent->lerpAngles[YAW] = empYaw;
		}
	}

	// Keep the interpolated, physics-settled origin for cinematic doubles
	// too. The script's spawn mark may still be above the walkable floor.
	if (cent->currentState.iModelScale)
	{ //if the server says we have a custom scale then set it now.
		cent->modelScale[0] = cent->modelScale[1] = cent->modelScale[2] = cent->currentState.iModelScale/100.0f;
		if ( cent->currentState.NPC_class != CLASS_VEHICLE )
		{
			if (cent->modelScale[2] && cent->modelScale[2] != 1.0f)
			{
				cent->lerpOrigin[2] += 24 * (cent->modelScale[2] - 1);
			}
		}
	}
	else
	{
		VectorClear(cent->modelScale);
	}

	//smooth only what the server extrapolates, so the filter hides extrapolation's corrections without changing interpolated players
	if (((cg_smoothClients.integer == 1 && cent->currentState.pos.trType == TR_LINEAR_STOP) || cent->currentState.heldByClient) && (cent->currentState.groundEntityNum >= ENTITYNUM_WORLD || cent->currentState.eType == ET_TERRAIN) &&
		!(cent->currentState.eFlags2 & EF2_HYPERSPACE) && cg.predictedPlayerState.m_iVehicleNum != cent->currentState.number)
	{ //always smooth when being thrown
		vec3_t			posDif;
		float			smoothFactor;
		int				k = 0;
		float			fTolerance = 20000.0f;

		if (cent->currentState.heldByClient)
		{ //smooth the origin more when in this state, because movement is origin-based on server.
			smoothFactor = 0.2f;
		}
		else if ( (cent->currentState.powerups & (1 << PW_SPEED)) ||
			(cent->currentState.forcePowersActive & (1 << FP_RAGE)) )
		{ //we're moving fast so don't smooth as much
			smoothFactor = 0.6f;
		}
		else if (cent->currentState.eType == ET_NPC && cent->currentState.NPC_class == CLASS_VEHICLE &&
			cent->m_pVehicle && cent->m_pVehicle->m_pVehicleInfo->type == VH_FIGHTER)
		{ //greater smoothing for flying vehicles, since they move so fast
			fTolerance = 6000000.0f;//500000.0f; //yeah, this is so wrong..but..
			smoothFactor = 0.5f;
		}
		else
		{
			smoothFactor = 0.5f;
		}

		if (DistanceSquared(cent->beamEnd,cent->lerpOrigin) > smoothFactor*fTolerance) //10000
		{
			VectorCopy(cent->lerpOrigin, cent->beamEnd);
		}

		VectorSubtract(cent->lerpOrigin, cent->beamEnd, posDif);

		for (k=0;k<3;k++)
		{
			cent->beamEnd[k]=(cent->beamEnd[k]+posDif[k]*smoothFactor);
			cent->lerpOrigin[k]=cent->beamEnd[k];
		}
	}
	else
	{
		VectorCopy(cent->lerpOrigin, cent->beamEnd);
	}

	if (cent->currentState.m_iVehicleNum &&
		cent->currentState.NPC_class != CLASS_VEHICLE)
	{ //this player is riding a vehicle
		centity_t *veh = &cg_entities[cent->currentState.m_iVehicleNum];

		cent->lerpAngles[YAW] = veh->lerpAngles[YAW];

		//Attach ourself to the vehicle
        if (veh->m_pVehicle &&
			cent->playerState &&
			veh->playerState &&
			cent->ghoul2 &&
			veh->ghoul2 )
		{
			if ( veh->currentState.owner != cent->currentState.clientNum )
			{//FIXME: what about visible passengers?
				if ( CG_VehicleAttachDroidUnit( cent, &legs ) )
				{
					checkDroidShields = qtrue;
				}
			}
			// fix for screen blinking when spectating person on vehicle and then
			// switching to someone else, often happens on siege
			else if ( veh->currentState.owner != ENTITYNUM_NONE &&
				(cent->playerState->clientNum != cg.snap->ps.clientNum))
			{//has a pilot...???
				vec3_t oldPSOrg;

				//make sure it has its pilot and parent set
				veh->m_pVehicle->m_pPilot = (bgEntity_t *)&cg_entities[veh->currentState.owner];
				veh->m_pVehicle->m_pParentEntity = (bgEntity_t *)veh;

				VectorCopy(veh->playerState->origin, oldPSOrg);

				//update the veh's playerstate org for getting the bolt
				VectorCopy(veh->lerpOrigin, veh->playerState->origin);
				VectorCopy(cent->lerpOrigin, cent->playerState->origin);

				//Now do the attach
				VectorCopy(veh->lerpAngles, veh->playerState->viewangles);
				veh->m_pVehicle->m_pVehicleInfo->AttachRiders(veh->m_pVehicle);

				//copy the "playerstate origin" to the lerpOrigin since that's what we use to display
				VectorCopy(cent->playerState->origin, cent->lerpOrigin);

				VectorCopy(oldPSOrg, veh->playerState->origin);
			}
		}
	}

	// the client number is stored in clientNum.  It can't be derived
	// from the entity number, because a single client may have
	// multiple corpses on the level using the same clientinfo
	if (cent->currentState.eType != ET_NPC)
	{
		clientNum = cent->currentState.clientNum;
		if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
			trap->Error( ERR_DROP, "Bad clientNum on player entity");
		}
		ci = &cgs.clientinfo[ clientNum ];
	}
	else
	{
		if (!cent->npcClient)
		{
			CG_CreateNPCClient(&cent->npcClient); //allocate memory for it

			if (!cent->npcClient)
			{
				assert(0);
				return;
			}

			memset(cent->npcClient, 0, sizeof(clientInfo_t));
			cent->npcClient->ghoul2Model = NULL;
		}

		assert(cent->npcClient);

		if (cent->npcClient->ghoul2Model != cent->ghoul2 && cent->ghoul2)
		{
			cent->npcClient->ghoul2Model = cent->ghoul2;
			if ( cent->localAnimIndex <= 1 || CG_CampaignHumanoid( cent ) )
			{
				cent->npcClient->bolt_rhand = trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "*r_hand");
				cent->npcClient->bolt_lhand = trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "*l_hand");

				//rhand must always be first bolt. lhand always second. Whichever you want the
				//jetpack bolted to must always be third.
				trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "*chestg");

				//claw bolts
				trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "*r_hand_cap_r_arm");
				trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "*l_hand_cap_l_arm");

				cent->npcClient->bolt_head = trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "*head_top");
				if (cent->npcClient->bolt_head == -1)
				{
					cent->npcClient->bolt_head = trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "ceyebrow");
				}
				cent->npcClient->bolt_motion = trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "Motion");
				cent->npcClient->bolt_llumbar = trap->G2API_AddBolt(cent->npcClient->ghoul2Model, 0, "lower_lumbar");
			}
			else
			{
				cent->npcClient->bolt_rhand = -1;
				cent->npcClient->bolt_lhand = -1;
				cent->npcClient->bolt_head = -1;
				cent->npcClient->bolt_motion = -1;
				cent->npcClient->bolt_llumbar = -1;
			}
			cent->npcClient->team = TEAM_FREE;
			cent->npcClient->infoValid = qtrue;
		}
		ci = cent->npcClient;
	}

	// it is possible to see corpses from disconnected players that may
	// not have valid clientinfo
	if ( !ci->infoValid ) {
		return;
	}

	if ( cent->currentState.eType != ET_NPC )
	{
		CG_JAPlusUpdateSaberScale( cent, ci );
	}

	// Add the player to the radar if on the same team and its a team game
	if (cgs.gametype >= GT_TEAM)
	{
		if ( cent->currentState.eType != ET_NPC &&
			cg.snap->ps.clientNum != cent->currentState.number &&
			ci->team == cg.snap->ps.persistant[PERS_TEAM] )
		{
			CG_AddRadarEnt(cent);
		}
	}

	if (cent->currentState.eType == ET_NPC &&
		cent->currentState.NPC_class == CLASS_VEHICLE)
	{ //add vehicles
		CG_AddRadarEnt(cent);
		if ( CG_InFighter() )
		{//this is a vehicle, bracket it
			if ( cg.predictedPlayerState.m_iVehicleNum != cent->currentState.clientNum )
			{//don't add the vehicle I'm in... :)
				CG_AddBracketedEnt(cent);
			}
		}

	}

	if (!cent->ghoul2)
	{ //not ready yet?
#ifdef _DEBUG
		Com_Printf("WARNING: Client %i has a null ghoul2 instance\n", cent->currentState.number);
#endif
		trap->G2API_ClearAttachedInstance(cent->currentState.number);

		if (ci->ghoul2Model &&
			trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
		{
#ifdef _DEBUG
			Com_Printf("Clientinfo instance was valid, duplicating for cent\n");
#endif
			trap->G2API_DuplicateGhoul2Instance(ci->ghoul2Model, &cent->ghoul2);

			//Attach the instance to this entity num so we can make use of client-server
			//shared operations if possible.
			trap->G2API_AttachInstanceToEntNum(cent->ghoul2, cent->currentState.number, qfalse);

			if (trap->G2API_AddBolt(cent->ghoul2, 0, "face") == -1)
			{ //check now to see if we have this bone for setting anims and such
				cent->noFace = qtrue;
			}

			cent->localAnimIndex = CG_G2SkelForModel(cent->ghoul2);
			cent->eventAnimIndex = CG_G2EvIndexForModel(cent->ghoul2, cent->localAnimIndex);
			cent->animSetG2 = cent->ghoul2;
		}
		return;
	}

	// NicJK: its animation set looked up for the model it has now. A map_restart (each duel round) set every player's
	// to the humanoid one while keeping their models, and a model on its own skeleton then played the humanoid's frame
	// numbers in its own GLA - a run showed a death, its stance some other clip
	if ( cent->currentState.number < MAX_CLIENTS && cent->animSetG2 != cent->ghoul2 )
	{
		const int set = CG_G2SkelForModel( cent->ghoul2 );

		if ( set >= 0 && set != cent->localAnimIndex )
		{
			cent->localAnimIndex = set;
			cent->eventAnimIndex = CG_G2EvIndexForModel( cent->ghoul2, set );
			cent->pe.legs.animationNumber = cent->pe.torso.animationNumber = -1;	// (set again from its own set)
		}
		cent->animSetG2 = cent->ghoul2;
	}

	if (ci->superSmoothTime)
	{ //do crazy smoothing
		if (ci->superSmoothTime > cg.time)
		{ //do it
			trap->G2API_AbsurdSmoothing(cent->ghoul2, qtrue);
		}
		else
		{ //turn it off
			ci->superSmoothTime = 0;
			trap->G2API_AbsurdSmoothing(cent->ghoul2, qfalse);
		}
	}

	if (cg.predictedPlayerState.pm_type == PM_INTERMISSION)
	{ //don't show all this shit during intermission
		if ( cent->currentState.eType == ET_NPC
			&& cent->currentState.NPC_class != CLASS_VEHICLE )
		{//NPC in intermission
		}
		else
		{//don't render players or vehicles in intermissions, allow other NPCs for scripts
			return;
		}
	}

	CG_VehicleEffects(cent);

	if (IsJaPRO() && cg.predictedPlayerState.stats[STAT_MOVEMENTSTYLE] == MV_TRIBES) { //play wind sound if we are going fast.  idk how to scale the volume so we are scaling the position of the speaker away from us (above us) to achieve that result
		const float speed2 = VectorLengthSquared(cg.predictedPlayerState.velocity);
		const float max_vol_speed = 3000*3000;
		const float min_vol_speed = 500*500;
		if (speed2 > min_vol_speed) {
			float offset;
			if (speed2 > max_vol_speed)
				offset = 0;
			else
				offset = (((((max_vol_speed) - speed2) / ((max_vol_speed) - (min_vol_speed)))) * (1500 - 0) + 0); //speaker 1500u above us is a good min volume i guess

			vec3_t soundSpot;
			//Com_Printf("Going fast %.2f, %i\n", speed2, offset);

			VectorCopy(cent->lerpOrigin, soundSpot);
			soundSpot[2] += offset;

			trap->S_AddLoopingSound(cent->currentState.number, soundSpot, vec3_origin, cgs.media.tribesFastSound); //find a better sound for this
		}
	}

	if ((cent->currentState.eFlags & EF_JETPACK) && !(cent->currentState.eFlags & EF_DEAD) &&
		cg_g2JetpackInstance)
	{ //should have a jetpack attached
		//1 is rhand weap, 2 is lhand weap (akimbo sabs), 3 is jetpack
		if (!trap->G2API_HasGhoul2ModelOnIndex(&(cent->ghoul2), 3))
		{
			trap->G2API_CopySpecificGhoul2Model(cg_g2JetpackInstance, 0, cent->ghoul2, 3);
		}

		if (cent->currentState.eFlags & EF_JETPACK_ACTIVE)
		{
			mdxaBone_t mat;
			vec3_t flamePos, flameDir;
			int n = 0;

			if (cgs.jcinfo2 & JAPRO_CINFO2_WTTRIBES) {
				vec3_t forward, right;
				VectorCopy(cent->lerpOrigin, flamePos);
				AngleVectors(cent->turAngles, forward, right, NULL);
				VectorMA(flamePos, -6, forward, flamePos); //adjust based on Modelscale ?
				flamePos[2] += 22;

				flameDir[0] = 0; //Adjust this based on movedir?
				flameDir[1] = 0;
				flameDir[2] = 1;

				VectorMA(flamePos, -6, right, flamePos); //adjust based on Modelscale ?

				trap->FX_PlayEffectID(cgs.effects.mTribesJet, flamePos, flameDir, -1, -1, qfalse);

				VectorMA(flamePos, 10, right, flamePos); //adjust based on Modelscale ?

				trap->FX_PlayEffectID(cgs.effects.mTribesJet, flamePos, flameDir, -1, -1, qfalse);

				trap->S_AddLoopingSound(cent->currentState.number, cent->lerpOrigin, vec3_origin, cgs.media.tribesJetSound);
			} else {
				while (n < 2)
				{
					//Get the position/dir of the flame bolt on the jetpack model bolted to the player
					trap->G2API_GetBoltMatrix(cent->ghoul2, 3, n, &mat, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
					BG_GiveMeVectorFromMatrix(&mat, ORIGIN, flamePos);

					if (n == 0) {
						BG_GiveMeVectorFromMatrix(&mat, NEGATIVE_Y, flameDir);
						VectorMA(flamePos, -9.5f, flameDir, flamePos);
						BG_GiveMeVectorFromMatrix(&mat, POSITIVE_X, flameDir);
						VectorMA(flamePos, -13.5f, flameDir, flamePos);
					}
					else
					{
						BG_GiveMeVectorFromMatrix(&mat, POSITIVE_X, flameDir);
						VectorMA(flamePos, -9.5f, flameDir, flamePos);
						BG_GiveMeVectorFromMatrix(&mat, NEGATIVE_Y, flameDir);
						VectorMA(flamePos, -13.5f, flameDir, flamePos);
					}

					if (cent->currentState.eFlags & EF_JETPACK_FLAMING)
					{ //create effects
						//FIXME: Just one big effect
						//Play the effect
						trap->FX_PlayEffectID(cgs.effects.mBobaJet, flamePos, flameDir, -1, -1, qfalse);
						trap->FX_PlayEffectID(cgs.effects.mBobaJet, flamePos, flameDir, -1, -1, qfalse);

						//Keep the jet fire sound looping
						trap->S_AddLoopingSound(cent->currentState.number, cent->lerpOrigin, vec3_origin,
							trap->S_RegisterSound("sound/effects/fire_lp"));
					}
					else
					{ //just idling
						//FIXME: Different smaller effect for idle
						//Play the effect
						trap->FX_PlayEffectID(cgs.effects.mBobaJet, flamePos, flameDir, -1, -1, qfalse);
					}

					n++;
				}
			}
			trap->S_AddLoopingSound( cent->currentState.number, cent->lerpOrigin, vec3_origin,
				trap->S_RegisterSound( "sound/boba/JETHOVER" ) );
		}
	}
	else if (trap->G2API_HasGhoul2ModelOnIndex(&(cent->ghoul2), 3))
	{ //fixme: would be good if this could be done not every frame
		trap->G2API_RemoveGhoul2Model(&(cent->ghoul2), 3);
	}

	g2HasWeapon = trap->G2API_HasGhoul2ModelOnIndex(&(cent->ghoul2), 1);

	// WP_NONE has no G2 instance to copy. A scripted actor cloned from
	// a player can already have both weapon models even with a NULL
	// weapon cache. Detach those slots when ICARUS unequips the actor.
	if ( cgs.gametype == GT_SINGLE_PLAYER && cent->currentState.eType == ET_NPC &&
		cent->currentState.weapon == WP_NONE && cent->currentState.NPC_class != CLASS_VEHICLE &&
		!(cent->currentState.eFlags & EF_DEAD) && ( CG_CampaignCameraOn() || BG_CinematicAnim( cent->localAnimIndex, cent->currentState.legsAnim ) ) )
	{
		if ( trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 2 ) )
			trap->G2API_RemoveGhoul2Model( &cent->ghoul2, 2 );
		if ( g2HasWeapon )
			trap->G2API_RemoveGhoul2Model( &cent->ghoul2, 1 );
		g2HasWeapon = qfalse;
	}

	// A power temporarily removes the hilts. CG_HiltsInHands restores them.
	// Clearing the equipped weapon here would replay both ignition sounds each frame.
	if ( !g2HasWeapon && !( cent->weapon == WP_SABER && cent->currentState.weapon == WP_SABER
		&& powerHiltsOff[cent->currentState.number] ) )
	{ //force a redup of the weapon instance onto the client instance
		cent->ghoul2weapon = NULL;
		cent->weapon = 0;
	}

	if (cent->torsoBolt && !(cent->currentState.eFlags & EF_DEAD))
	{ //he's alive and has a limb missing still, reattach it and reset the weapon
		CG_ReattachLimb(cent);
	}

	if (cent->isRagging && !(cent->currentState.eFlags & EF_DEAD) && !(cent->currentState.eFlags & EF_RAG))
	{ //make sure we don't ragdoll ever while alive unless directly told to with eFlags
		cent->isRagging = qfalse;
		trap->G2API_SetRagDoll(cent->ghoul2, NULL); //calling with null parms resets to no ragdoll.
	}

	if (cent->ghoul2 && cent->torsoBolt && ((cent->torsoBolt & RARMBIT) || (cent->torsoBolt & RHANDBIT) || (cent->torsoBolt & WAISTBIT)) && g2HasWeapon)
	{ //kill the weapon if the limb holding it is no longer on the model
		trap->G2API_RemoveGhoul2Model(&(cent->ghoul2), 1);
		g2HasWeapon = qfalse;
	}

	if (!cent->trickAlphaTime || (cg.time - cent->trickAlphaTime) > 1000)
	{ //things got out of sync, perhaps a new client is trying to fill in this slot
		cent->trickAlpha = 255;
		cent->trickAlphaTime = cg.time;
	}

	if (cent->currentState.eFlags & EF_NODRAW)
	{ //If nodraw, return here
		return;
	}
	else if (cent->currentState.eFlags2 & EF2_SHIP_DEATH)
	{ //died in ship, don't draw, we were "obliterated"
		return;
	}

//JAPRO - Clientside - Draw Duelers - Start
	if (cent->currentState.number != cg.snap->ps.clientNum && ((cg.predictedPlayerState.clientNum != cent->currentState.owner) || (cent->currentState.eType != ET_NPC || cent->currentState.NPC_class != CLASS_VEHICLE))) { // we only care about other players
		if (cg.snap->ps.duelInProgress) { // we are dueling
			if (cent->currentState.number != cg.snap->ps.duelIndex) { // don't draw this entity because we aren't dueling them
				if ((cg.predictedPlayerState.persistant[PERS_TEAM] != TEAM_SPECTATOR) || cg.predictedPlayerState.pm_flags & PMF_FOLLOW)
					if ((cgs.serverMod == SVMOD_JAPLUS && cgs.jpDuelAlpha >= 0 && !(cp_pluginDisable.integer & JAPRO_PLUGIN_DUELSEEOTHERS)) || cgs.serverMod == SVMOD_JAPRO || (cgs.serverMod != SVMOD_JAPLUS && cg_stylePlayer.integer & JAPRO_STYLE_HIDENONDUELERS))
						return;
			}
		}
		else if (IsRacemode(&cg.predictedPlayerState)) { //We are racing
			if ((cg_stylePlayer.integer & JAPRO_STYLE_HIDEDUELERS1) && cent->currentState.bolt1 == 1) // this entity is dueling, don't draw
					return;
			if ((cg_stylePlayer.integer & JAPRO_STYLE_HIDERACERS3) && cent->currentState.bolt1 == 2) // this entity is racing, don't draw
					return;
			if (cg_stylePlayer.integer & JAPRO_STYLE_HIDERACERS2)
				return;
		}
		else { // we are in ffa
			if ((cg_stylePlayer.integer & JAPRO_STYLE_HIDEDUELERS1) && cent->currentState.bolt1 == 1) // this entity is dueling, don't draw
					return;
			if ((cg_stylePlayer.integer & JAPRO_STYLE_HIDERACERS1) && cent->currentState.bolt1 == 2) // this entity is racing, don't draw
					return;
		}
	}
//JAPRO - Clientside - Draw Duelers - End

//JAPRO - Clientside - Draw Player Collision Hitbox - Start
	if (cg_drawHitBox.integer) {
		vec3_t bmins = {-15, -15, DEFAULT_MINS_2}, bmaxs = {15, 15, DEFAULT_MAXS_2}, absmin, absmax;
		int x, zd, zu;

		if (pm && pm->ps && cent->currentState.clientNum == pm->ps->clientNum)
		{
			VectorCopy(pm->mins, bmins);
			VectorCopy(pm->maxs, bmaxs);
		}
		else if (cent->currentState.solid) {
			x = (cent->currentState.solid & 255);
			zd = ((cent->currentState.solid >> 8) & 255);
			zu = ((cent->currentState.solid >> 16) & 255) - 32;

			bmins[0] = bmins[1] = -x;
			bmaxs[0] = bmaxs[1] = x;
			bmins[2] = -zd;
			bmaxs[2] = zu;
		}

		if (!CG_IsMindTricked(cent->currentState.trickedentindex,
			cent->currentState.trickedentindex2,
			cent->currentState.trickedentindex3,
			cent->currentState.trickedentindex4, cg.snap->ps.clientNum))
		{

			VectorAdd( cent->lerpOrigin, bmins, absmin );
			VectorAdd( cent->lerpOrigin, bmaxs, absmax );
			CG_CubeOutline( absmin, absmax, 1, COLOR_RED, 0.25 );
		}
	}
//JAPRO - Clientside - Draw Player Collision Hitbox - End

/*
	if (cg_strafeTrailPlayers.integer && cg_strafeTrailLife.value > 0.0f) {
		if (!CG_IsMindTricked(cent->currentState.trickedentindex,
			cent->currentState.trickedentindex2,
			cent->currentState.trickedentindex3,
			cent->currentState.trickedentindex4,
			cg.snap->ps.clientNum)) {

			if (cent->lastStrafeTrailTime < cg.time - 50) {
				//vec3_t diff;
				int time;
				//float dist;

				time = cg_strafeTrailLife.value * 1000;
				if (time <= 0)
					time = 1;
				else if (time > 60*1000*60)
				time = 60*60;

				//Com_Printf("Snapshot time is %i\n", cent->snapShotTime);

				//VectorSubtract(cent->lerpOrigin, cent->lastOrigin, diff);
				//dist = VectorLengthSquared(cent->currentState.pos.trDelta);
				if (VectorLengthSquared(cent->currentState.pos.trDelta)) {
					CG_TestLine( cent->lerpOrigin, cent->lastOrigin, time, 0x00FF00, 3 );	 //only do this every second maybe . ?
				}
				cent->lastStrafeTrailTime = cg.time;
				VectorCopy( cent->lerpOrigin, cent->lastOrigin );
			}
		}
	}
*/


	//If this client has tricked you.
	if (CG_IsMindTricked(cent->currentState.trickedentindex,
		cent->currentState.trickedentindex2,
		cent->currentState.trickedentindex3,
		cent->currentState.trickedentindex4,
		cg.snap->ps.clientNum))
	{
		if (cent->trickAlpha > 1)
		{
			cent->trickAlpha -= (cg.time - cent->trickAlphaTime)*0.5;
			cent->trickAlphaTime = cg.time;

			if (cent->trickAlpha < 0)
			{
				cent->trickAlpha = 0;
			}

			doAlpha = 1;
		}
		else
		{
			doAlpha = 1;
			cent->trickAlpha = 1;
			cent->trickAlphaTime = cg.time;
			iwantout = 1;
		}
	}
	else
	{
		if (cent->trickAlpha < 255)
		{
			cent->trickAlpha += (cg.time - cent->trickAlphaTime);
			cent->trickAlphaTime = cg.time;

			if (cent->trickAlpha > 255)
			{
				cent->trickAlpha = 255;
			}

			doAlpha = 1;
		}
		else
		{
			cent->trickAlpha = 255;
			cent->trickAlphaTime = cg.time;
		}
	}

	// get the player model information
	renderfx = 0;
	if ( cent->currentState.number == cg.snap->ps.clientNum) {
		if (!cg.renderingThirdPerson) {
#if 0 //fpls stuff
			if (!cg_fpls.integer && cent->currentState.weapon != WP_SABER)
#else
			if (cent->currentState.weapon != WP_SABER && cent->currentState.weapon != WP_MELEE) //fix so it works with melee
#endif
			{
				renderfx = RF_THIRD_PERSON;			// only draw in mirrors
			}
		} else {
			if (com_cameraMode.integer) {
				iwantout = 1;


				// goto minimal_add;

				// NOTENOTE Temporary
				return;
			}
		}
	}

	// Update the player's client entity information regarding weapons.
	// Explanation:  The entitystate has a weapond defined on it.  The cliententity does as well.
	// The cliententity's weapon tells us what the ghoul2 instance on the cliententity has bolted to it.
	// If the entitystate and cliententity weapons differ, then the state's needs to be copied to the client.
	// Save the old weapon, to verify that it is or is not the same as the new weapon.
	// rww - Make sure weapons don't get set BEFORE cent->ghoul2 is initialized or else we'll have no
	// weapon bolted on
	if (cent->currentState.saberInFlight)
	{
		cent->ghoul2weapon = CG_G2WeaponInstance(cent, WP_SABER);
	}

	if (cent->ghoul2 &&
		(cent->currentState.eType != ET_NPC || (cent->currentState.NPC_class != CLASS_VEHICLE&&cent->currentState.NPC_class != CLASS_REMOTE&&cent->currentState.NPC_class != CLASS_SEEKER)) && //don't add weapon models to NPCs that have no bolt for them!
		cent->ghoul2weapon != CG_G2WeaponInstance(cent, cent->currentState.weapon) &&
		!(cent->currentState.eFlags & EF_DEAD) && !cent->torsoBolt &&
		cg.snap && (cent->currentState.number != cg.snap->ps.clientNum || (cg.snap->ps.pm_flags & PMF_FOLLOW)))
	{
		if (ci->team == TEAM_SPECTATOR)
		{
			cent->ghoul2weapon = NULL;
			cent->weapon = 0;
		}
		else
		{
			CG_CopyG2WeaponInstance(cent, cent->currentState.weapon, cent->ghoul2);

			if (cent->currentState.eType != ET_NPC)
			{
				if (cent->weapon == WP_SABER
					&& cent->weapon != cent->currentState.weapon
					&& !cent->currentState.saberHolstered)
				{ //switching away from the saber
					//trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, trap->S_RegisterSound( "sound/weapons/saber/saberoffquick.wav" ));
					if (ci->saber[0].soundOff
						&& !cent->currentState.saberHolstered)
					{
						trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, ci->saber[0].soundOff);
					}

					if (ci->saber[1].soundOff &&
						ci->saber[1].model[0] &&
						!cent->currentState.saberHolstered)
					{
						trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, ci->saber[1].soundOff);
					}

				}
				else if (cent->currentState.weapon == WP_SABER
					&& cent->weapon != cent->currentState.weapon
					&& !cent->saberWasInFlight)
				{ //switching to the saber
					//trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, trap->S_RegisterSound( "sound/weapons/saber/saberon.wav" ));
					if (ci->saber[0].soundOn)
					{
						trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, ci->saber[0].soundOn);
					}

					if (ci->saber[1].soundOn)
					{
						trap->S_StartSound(cent->lerpOrigin, cent->currentState.number, CHAN_AUTO, ci->saber[1].soundOn);
					}

					BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
					BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);
				}
			}

			cent->weapon = cent->currentState.weapon;
			cent->ghoul2weapon = CG_G2WeaponInstance(cent, cent->currentState.weapon);
		}
	}
	else if ((cent->currentState.eFlags & EF_DEAD) || cent->torsoBolt)
	{
		cent->ghoul2weapon = NULL; //be sure to update after respawning/getting limb regrown
	}


	if (cent->saberWasInFlight && g2HasWeapon)
	{
		 cent->saberWasInFlight = qfalse;
	}

	memset (&legs, 0, sizeof(legs));

	CG_SetGhoul2Info(&legs, cent);

	VectorCopy(cent->modelScale, legs.modelScale);
	legs.radius = CG_RadiusForCent( cent );
	VectorClear(legs.angles);

	if ( CG_PlayerOutsideView( cent ) )
	{ //out of frame: keep what can be heard, skip what could only be seen
		int sb, bl;

		CG_PlayerAnimation( cent, &legs.oldframe, &legs.frame, &legs.backlerp,
			 &torso.oldframe, &torso.frame, &torso.backlerp );

		if ( cent->currentState.weapon == WP_SABER && cent->currentState.saberHolstered < 2
			&& !cent->currentState.saberInFlight && !(cent->currentState.eFlags & EF_DEAD) )
		{ //the hum of a lit saber
			if ( ci->saber[0].model[0] && ci->saber[0].soundLoop )
			{
				trap->S_AddLoopingSound( cent->currentState.number, cent->lerpOrigin, vec3_origin, ci->saber[0].soundLoop );
			}
			if ( ci->saber[1].model[0] && ci->saber[1].soundLoop && ci->saber[0].soundLoop != ci->saber[1].soundLoop
				&& !cent->currentState.saberHolstered )
			{
				trap->S_AddLoopingSound( cent->currentState.number, cent->lerpOrigin, vec3_origin, ci->saber[1].soundLoop );
			}
		}
		//a blade trail must not be stretched from where the blade was when it left the frame
		for ( sb = 0; sb < MAX_SABERS; sb++ )
		{
			for ( bl = 0; bl < MAX_BLADES; bl++ )
			{
				ci->saber[sb].blade[bl].trail.lastTime = 0;
				ci->saber[sb].blade[bl].trail.inAction = 0;
			}
		}
		cgPlayersSkipped++;
		return;
	}

	if (ci->colorOverride[0] != 0.0f ||
		ci->colorOverride[1] != 0.0f ||
		ci->colorOverride[2] != 0.0f)
	{
		legs.shaderRGBA[0] = ci->colorOverride[0]*255.0f;
		legs.shaderRGBA[1] = ci->colorOverride[1]*255.0f;
		legs.shaderRGBA[2] = ci->colorOverride[2]*255.0f;
		legs.shaderRGBA[3] = cent->currentState.customRGBA[3];
	}
	else
	{
		legs.shaderRGBA[0] = cent->currentState.customRGBA[0];
		legs.shaderRGBA[1] = cent->currentState.customRGBA[1];
		legs.shaderRGBA[2] = cent->currentState.customRGBA[2];
		legs.shaderRGBA[3] = cent->currentState.customRGBA[3];
	}

// minimal_add:

	team = ci->team;

	//JAPRO TRIBES IFFS - START

	cent->drawingIFF = qfalse;
	if (cent->currentState.number != cg.snap->ps.clientNum && cent->currentState.eType != ET_NPC && (cgs.jcinfo2 & JAPRO_CINFO2_WTTRIBES) && !(cent->currentState.eFlags & EF_DEAD) && (cent->currentState.bolt1 != 2)) {
		float dist = Distance(cg.snap->ps.origin, cent->currentState.pos.trBase);
		float size = 4 + (dist * 0.008f);
		if (cg.snap->ps.persistant[PERS_TEAM] == team && cgs.gametype >= GT_TEAM) {//Friend
			CG_TribesIFF(cent, cgs.media.teamBlueShader, size);
			cent->drawingIFF = qtrue;
		}
		else {//Enemy
			if (dist < 7500) {
				CG_TribesIFF(cent, cgs.media.teamRedShader, size);
				cent->drawingIFF = qtrue;
			}
		}
	}
	//JAPRO TRIBES IFFS - END
	else if (cgs.gametype >= GT_TEAM && cg_drawFriend.integer &&
		cent->currentState.number != cg.snap->ps.clientNum &&
		cent->currentState.eType != ET_NPC)
	{	// If the view is either a spectator or on the same team as this character, show a symbol above their head.
		if ((cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR || cg.snap->ps.persistant[PERS_TEAM] == team) &&
			!(cent->currentState.eFlags & EF_DEAD))
		{
			if (cgs.gametype == GT_SIEGE)
			{ //check for per-map team shaders
				if (team == SIEGETEAM_TEAM1)
				{
					if (cgSiegeTeam1PlShader)
					{
						CG_PlayerFloatSprite( cent, cgSiegeTeam1PlShader);
					}
					else
					{ //if there isn't one fallback to default
						CG_PlayerFloatSprite( cent, cgs.media.teamRedShader);
					}
				}
				else
				{
					if (cgSiegeTeam2PlShader)
					{
						CG_PlayerFloatSprite( cent, cgSiegeTeam2PlShader);
					}
					else
					{ //if there isn't one fallback to default
						CG_PlayerFloatSprite( cent, cgs.media.teamBlueShader);
					}
				}
			}
			else
			{ //generic teamplay
				if (team == TEAM_RED)
				{
					CG_PlayerFloatSprite( cent, cgs.media.teamRedShader);
				}
				else	// if (team == TEAM_BLUE)
				{
					CG_PlayerFloatSprite( cent, cgs.media.teamBlueShader);
				}
			}
		}
	}
	else if (cgs.gametype == GT_POWERDUEL && cg_drawFriend.integer &&
		cent->currentState.number != cg.snap->ps.clientNum)
	{
		if (cg.predictedPlayerState.persistant[PERS_TEAM] != TEAM_SPECTATOR &&
			cent->currentState.number < MAX_CLIENTS &&
			!(cent->currentState.eFlags & EF_DEAD) &&
			ci &&
			cgs.clientinfo[cg.snap->ps.clientNum].duelTeam == ci->duelTeam)
		{ //ally in powerduel, so draw the icon
			CG_PlayerFloatSprite( cent, cgs.media.powerDuelAllyShader);
		}
		else if (cg.predictedPlayerState.persistant[PERS_TEAM] == TEAM_SPECTATOR &&
			cent->currentState.number < MAX_CLIENTS &&
			!(cent->currentState.eFlags & EF_DEAD) &&
			ci->duelTeam == DUELTEAM_DOUBLE)
		{
			CG_PlayerFloatSprite( cent, cgs.media.powerDuelAllyShader);
		}
	}

	if (cgs.gametype == GT_JEDIMASTER && cg_drawFriend.integer &&
		cent->currentState.number != cg.snap->ps.clientNum)			// Don't show a sprite above a player's own head in 3rd person.
	{	// If the view is either a spectator or on the same team as this character, show a symbol above their head.
		if ((cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR || cg.snap->ps.persistant[PERS_TEAM] == team) &&
			!(cent->currentState.eFlags & EF_DEAD))
		{
			if (CG_ThereIsAMaster())
			{
				if (!cg.snap->ps.isJediMaster)
				{
					if (!cent->currentState.isJediMaster)
					{
						CG_PlayerFloatSprite( cent, cgs.media.teamRedShader);
					}
				}
			}
		}
	}

	// add the shadow
	shadow = CG_PlayerShadow( cent, &shadowPlane );

	if ( ((cent->currentState.eFlags & EF_SEEKERDRONE) || cent->currentState.genericenemyindex != -1) && cent->currentState.eType != ET_NPC )
	{
		refEntity_t		seeker;

		memset( &seeker, 0, sizeof(seeker) );

		VectorCopy(cent->lerpOrigin, elevated);
		elevated[2] += 40;

		VectorCopy( elevated, seeker.lightingOrigin );
		seeker.shadowPlane = shadowPlane;
		seeker.renderfx = 0; //renderfx;
							 //don't show in first person?

		angle = ((cg.time / 12) & 255) * (M_PI * 2) / 255;
		dir[0] = cos(angle) * 20;
		dir[1] = sin(angle) * 20;
		dir[2] = cos(angle) * 5;
		VectorAdd(elevated, dir, seeker.origin);

		VectorCopy(seeker.origin, seekorg);

		if (cent->currentState.genericenemyindex > MAX_GENTITIES)
		{
			float prefig = (cent->currentState.genericenemyindex-cg.time)/80;

			if (prefig > 55)
			{
				prefig = 55;
			}
			else if (prefig < 1)
			{
				prefig = 1;
			}

			elevated[2] -= 55-prefig;

			angle = ((cg.time / 12) & 255) * (M_PI * 2) / 255;
			dir[0] = cos(angle) * 20;
			dir[1] = sin(angle) * 20;
			dir[2] = cos(angle) * 5;
			VectorAdd(elevated, dir, seeker.origin);
		}
		else if (cent->currentState.genericenemyindex != ENTITYNUM_NONE && cent->currentState.genericenemyindex != -1)
		{
			centity_t *enent = &cg_entities[cent->currentState.genericenemyindex];

			if (enent)
			{
				VectorSubtract(enent->lerpOrigin, seekorg, enang);
				VectorNormalize(enang);
				vectoangles(enang, angles);
				successchange = 1;
			}
		}

		if (!successchange)
		{
			angles[0] = sin(angle) * 30;
			angles[1] = (angle * 180 / M_PI) + 90;
			if (angles[1] > 360)
				angles[1] -= 360;
			angles[2] = 0;
		}

		AnglesToAxis( angles, seeker.axis );

		seeker.hModel = trap->R_RegisterModel("models/items/remote.md3");
		trap->R_AddRefEntityToScene( &seeker );
	}

	// add a water splash if partially in and out of water
	CG_PlayerSplash( cent );

	if ( (cg_shadows.integer == 3 || cg_shadows.integer == 2) && shadow ) {
		renderfx |= RF_SHADOW_PLANE;
	}
	renderfx |= RF_LIGHTING_ORIGIN;			// use the same origin for all

	// if we've been hit, display proper fullscreen fx
	CG_PlayerHitFX(cent);

	VectorCopy( cent->lerpOrigin, legs.origin );

	VectorCopy( cent->lerpOrigin, legs.lightingOrigin );
	legs.shadowPlane = shadowPlane;
	// Q3_SetMoreLight mirrors SCF_MORELIGHT into NPC entityState.userInt1.
	if ( cgs.gametype == GT_SINGLE_PLAYER && cent->currentState.eType == ET_NPC && cent->currentState.userInt1 )
		renderfx |= RF_MORELIGHT;
	legs.renderfx = renderfx;
	if (cg_shadows.integer == 2 && (renderfx & RF_THIRD_PERSON))
	{ //can see own shadow
		legs.renderfx |= RF_SHADOW_ONLY;
	}
	VectorCopy (legs.origin, legs.oldorigin);	// don't positionally lerp at all

	//hack to fix bugged player animations
	const qboolean sceneHumanoid = CG_CampaignActor( cent );
	if ( sceneHumanoid && cent->localAnimIndex > 1 )
		CG_PoseBeginScene( cent );

	if (!sceneHumanoid && cent->currentState.eType != ET_NPC && (cent->currentState.weapon != WP_SABER || cent->currentState.saberInFlight))
	{
		if (cent->currentState.torsoAnim == BOTH_RUN2 || cent->currentState.torsoAnim == BOTH_RUN_DUAL)
			cent->currentState.torsoAnim = BOTH_RUN1;

		if (cent->currentState.legsAnim == BOTH_RUN2 || cent->currentState.legsAnim == BOTH_RUN_DUAL)
			cent->currentState.legsAnim = BOTH_RUN1;

		if (cent->currentState.torsoAnim == BOTH_RUNBACK2 || cent->currentState.torsoAnim == BOTH_RUNBACK_DUAL)
			cent->currentState.torsoAnim = BOTH_RUNBACK1;

		if (cent->currentState.legsAnim == BOTH_RUNBACK2 || cent->currentState.legsAnim == BOTH_RUNBACK_DUAL)
			cent->currentState.legsAnim = BOTH_RUNBACK1;

		if (cent->currentState.torsoAnim == BOTH_WALK2 || cent->currentState.torsoAnim == BOTH_WALK_DUAL)
			cent->currentState.torsoAnim = BOTH_WALK1;

		if (cent->currentState.legsAnim == BOTH_WALK2 || cent->currentState.legsAnim == BOTH_WALK_DUAL)
			cent->currentState.legsAnim = BOTH_WALK1;

		if (cent->currentState.torsoAnim == BOTH_WALKBACK2 || cent->currentState.torsoAnim == BOTH_WALKBACK_DUAL)
			cent->currentState.torsoAnim = BOTH_WALKBACK1;

		if (cent->currentState.legsAnim == BOTH_WALKBACK2 || cent->currentState.legsAnim == BOTH_WALKBACK_DUAL)
			cent->currentState.legsAnim = BOTH_WALKBACK1;

		if (cent->currentState.saberInFlight && cent->currentState.torsoAnim == BOTH_STAND1)
			cent->currentState.torsoAnim = cent->currentState.legsAnim;

		if (cgs.serverMod != SVMOD_JAPRO || !cg.predictedPlayerState.stats[STAT_RACEMODE] || !(cgs.jcinfo2 & (1 << JAPRO_CINFO2_RACEMODE)))
		{
			if (cent->currentState.torsoAnim == BOTH_RUN_STAFF)
				cent->currentState.torsoAnim = BOTH_RUN1;

			if (cent->currentState.legsAnim == BOTH_RUN_STAFF)
				cent->currentState.legsAnim = BOTH_RUN1;

			if (cent->currentState.torsoAnim == BOTH_RUNBACK_STAFF)
				cent->currentState.torsoAnim = BOTH_RUNBACK1;

			if (cent->currentState.legsAnim == BOTH_RUNBACK_STAFF)
				cent->currentState.legsAnim = BOTH_RUNBACK1;

			if (cent->currentState.torsoAnim == BOTH_WALK_STAFF)
				cent->currentState.torsoAnim = BOTH_WALK1;

			if (cent->currentState.legsAnim == BOTH_WALK_STAFF)
				cent->currentState.legsAnim = BOTH_WALK1;

			if (cent->currentState.torsoAnim == BOTH_WALKBACK_STAFF)
				cent->currentState.torsoAnim = BOTH_WALKBACK1;

			if (cent->currentState.legsAnim == BOTH_WALKBACK_STAFF)
				cent->currentState.legsAnim = BOTH_WALKBACK1;
		}

		if (cent->currentState.weapon == WP_BRYAR_OLD && cent->currentState.torsoAnim == BOTH_STAND1) {
			cent->currentState.torsoAnim = BOTH_ATTACK2;
		}
		else if (cent->currentState.weapon == WP_CONCUSSION) {

			if (cent->currentState.legsAnim == BOTH_ATTACK2)
				cent->currentState.legsAnim = BOTH_ATTACK3;
			if (cent->currentState.torsoAnim == BOTH_ATTACK2)
				cent->currentState.torsoAnim = BOTH_ATTACK3;
		}
	}

	if (!sceneHumanoid && (cg_stylePlayer.integer & JAPRO_STYLE_ALTERNATEPOSE))
	{ //jk2 standing animation, do this only with saber off & not in a slope anim
		if (cent->currentState.weapon == WP_SABER && !BG_InSlopeAnim(cent->currentState.legsAnim)) {
			if (cent->currentState.saberHolstered == 2 || cent->currentState.saberInFlight) {
				if (cent->currentState.torsoAnim == BOTH_STAND1)
					cent->currentState.torsoAnim = BOTH_STAND9;
				else if (cent->currentState.torsoAnim == BOTH_STAND1IDLE1)
					cent->currentState.torsoAnim = BOTH_STAND9IDLE1;

				if (cent->currentState.legsAnim == BOTH_STAND1 && cent->currentState.torsoAnim != BOTH_CONSOLE1)
					cent->currentState.legsAnim = BOTH_STAND9;
				else if (cent->currentState.legsAnim == BOTH_STAND1IDLE1)
					cent->currentState.legsAnim = BOTH_STAND9IDLE1;
			}
		}
	}


	CGP_MARK(0);
	CG_G2PlayerAngles( cent, legs.axis, rootAngles );
	CG_ExpForce_CounterFacing( cent, rootAngles, legs.axis );
	CGP_MARK(1);
	if ( !CG_CampaignHumanoid( cent ) )
		CG_G2PlayerHeadAnims( cent );
	CGP_MARK(2);

	if ( (cent->currentState.eFlags2&EF2_HELD_BY_MONSTER)
		&& cent->currentState.hasLookTarget )//NOTE: lookTarget is an entity number, so this presumes that client 0 is NOT a Rancor...
	{
		centity_t	*rancor = &cg_entities[cent->currentState.lookTarget];
		if ( rancor )
		{
			BG_AttachToRancor( rancor->ghoul2, //ghoul2 info
				rancor->lerpAngles[YAW],
				rancor->lerpOrigin,
				cg.time,
				cgs.gameModels,
				rancor->modelScale,
				(rancor->currentState.eFlags2&EF2_GENERIC_NPC_FLAG),
				legs.origin,
				legs.angles,
				NULL );

			if ( cent->isRagging )
			{//hack, ragdoll has you way at bottom of bounding box
				VectorMA( legs.origin, 32, legs.axis[2], legs.origin );
			}
			VectorCopy( legs.origin, legs.oldorigin );
			VectorCopy( legs.origin, legs.lightingOrigin );

			VectorCopy( legs.angles, cent->lerpAngles );
			VectorCopy( cent->lerpAngles, rootAngles );//??? tempAngles );//tempAngles is needed a lot below
			VectorCopy( cent->lerpAngles, cent->turAngles );
			VectorCopy( legs.origin, cent->lerpOrigin );
		}
	}
	//This call is mainly just to reconstruct the skeleton. But we'll get the left hand matrix while we're at it.
	//If we don't reconstruct the skeleton after setting the bone angles, we will get bad bolt points on the model
	//(e.g. the weapon model bolt will look "lagged") if there's no other GetBoltMatrix call for the rest of the
	//frame. Yes, this is stupid and needs to be fixed properly.
	//The current solution is to force it not to reconstruct the skeleton for the first GBM call in G2PlayerAngles.
	//It works and we end up only reconstructing it once, but it doesn't seem like the best solution.
	trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &lHandMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
	gotLHandMatrix = qtrue;
#if 1
	if (cg.renderingThirdPerson)
	{
		if (cgFPLSState != 0)
		{
			CG_ForceFPLSPlayerModel(cent, ci);
			cgFPLSState = 0;
			return;
		}
	}
	else if (ci->team == TEAM_SPECTATOR || (cg.snap && (cg.snap->ps.pm_flags & PMF_FOLLOW)))
	{ //don't allow this when spectating
		if (cgFPLSState != 0)
		{
			trap->Cvar_Set("cg_fpls", "0");
			cg_fpls.integer = 0;

			CG_ForceFPLSPlayerModel(cent, ci);
			cgFPLSState = 0;
			return;
		}

		if (cg_fpls.integer)
		{
			trap->Cvar_Set("cg_fpls", "0");
		}
	}
	else
	{
		if (cg_fpls.integer && (cent->currentState.weapon == WP_SABER || cent->currentState.weapon == WP_MELEE) && cg.snap && cent->currentState.number == cg.snap->ps.clientNum) //|| cent->currentState.weapon == WP_MELEE)?
		{

			if (cgFPLSState != cg_fpls.integer)
			{
				CG_ForceFPLSPlayerModel(cent, ci);
				cgFPLSState = cg_fpls.integer;
				return;
			}

			if (cg_fpls.integer < 3) {
				trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_head, &headMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
				BG_GiveMeVectorFromMatrix(&headMatrix, ORIGIN, cg.refdef.vieworg);
			}
		}
		else if (!cg_fpls.integer && cgFPLSState)
		{
			if (cgFPLSState != cg_fpls.integer)
			{
				CG_ForceFPLSPlayerModel(cent, ci);
				cgFPLSState = cg_fpls.integer;
				return;
			}
		}
	}
#endif

	if (cent->currentState.eFlags & EF_DEAD)
	{
		//rww - since our angles are fixed when we're dead this shouldn't be an issue anyway
		//we need to render the dying/dead player because we are now spawning the body on respawn instead of death
		//return;
	}

	ScaleModelAxis(&legs);

	// WoW emitters of the model, attached to its bolts (cg_m2fx.c)
	if ( !cl_paused.integer ) {
		CG_M2FX_Player( cent, ci );
	}

	memset( &torso, 0, sizeof(torso) );

	//rww - force speed "trail" effect
	if ((!(cent->currentState.powerups & (1 << PW_SPEED)) && !CG_RotsRushes( cent )) || doAlpha || !cg_speedTrail.integer) // NicJK: also a rush of a ROTS fighter
	{
		cent->frame_minus1_refreshed = 0;
		cent->frame_minus2_refreshed = 0;
	}

	if (cent->frame_minus1_refreshed ||
		cent->frame_minus2_refreshed)
	{
		vec3_t			tDir;
		int				distVelBase;

		VectorCopy(cent->currentState.pos.trDelta, tDir);
		distVelBase = SPEED_TRAIL_DISTANCE*(VectorNormalize(tDir)*0.004);

		if (cent->frame_minus1_refreshed)
		{
			refEntity_t reframe_minus1 = legs;
			reframe_minus1.renderfx |= RF_FORCE_ENT_ALPHA;
			reframe_minus1.shaderRGBA[0] = legs.shaderRGBA[0];
			reframe_minus1.shaderRGBA[1] = legs.shaderRGBA[1];
			reframe_minus1.shaderRGBA[2] = legs.shaderRGBA[2];
			reframe_minus1.shaderRGBA[3] = 100;

			//rww - if the client gets a bad framerate we will only receive frame positions
			//once per frame anyway, so we might end up with speed trails very spread out.
			//in order to avoid that, we'll get the direction of the last trail from the player
			//and place the trail refent a set distance from the player location this frame
			VectorSubtract(cent->frame_minus1, legs.origin, tDir);
			VectorNormalize(tDir);

			cent->frame_minus1[0] = legs.origin[0]+tDir[0]*distVelBase;
			cent->frame_minus1[1] = legs.origin[1]+tDir[1]*distVelBase;
			cent->frame_minus1[2] = legs.origin[2]+tDir[2]*distVelBase;

			VectorCopy(cent->frame_minus1, reframe_minus1.origin);

			//reframe_minus1.customShader = 2;

			trap->R_AddRefEntityToScene(&reframe_minus1);
		}

		if (cent->frame_minus2_refreshed)
		{
			refEntity_t reframe_minus2 = legs;

			reframe_minus2.renderfx |= RF_FORCE_ENT_ALPHA;
			reframe_minus2.shaderRGBA[0] = legs.shaderRGBA[0];
			reframe_minus2.shaderRGBA[1] = legs.shaderRGBA[1];
			reframe_minus2.shaderRGBA[2] = legs.shaderRGBA[2];
			reframe_minus2.shaderRGBA[3] = 50;

			//Same as above but do it between trail points instead of the player and first trail entry
			VectorSubtract(cent->frame_minus2, cent->frame_minus1, tDir);
			VectorNormalize(tDir);

			cent->frame_minus2[0] = cent->frame_minus1[0]+tDir[0]*distVelBase;
			cent->frame_minus2[1] = cent->frame_minus1[1]+tDir[1]*distVelBase;
			cent->frame_minus2[2] = cent->frame_minus1[2]+tDir[2]*distVelBase;

			VectorCopy(cent->frame_minus2, reframe_minus2.origin);

			//reframe_minus2.customShader = 2;

			trap->R_AddRefEntityToScene(&reframe_minus2);
		}
	}

#define STRAFETRAILS 0
#if STRAFETRAILS
#define STRAFETRAILWEIGHT_X 300
#define STRAFETRAILWEIGHT_Y 1500
	//Raz: BEGIN strafe trails
	if ( cg_strafeTrail.integer != 1 || VectorLength( cent->currentState.pos.trDelta ) < STRAFETRAILWEIGHT_X ) {
		cent->frame_minus1_refreshed2 = 0;
		cent->frame_minus2_refreshed2 = 0;
	}

	if ( cent->frame_minus1_refreshed2 || cent->frame_minus2_refreshed2 ) {
		vec3_t tDir, vel;
		float distVelBase, speed;
		vec4_t stColor;
		const vec4_t stColorRed = { 1.0f, 0.0f, 0.0f, 0.7f }, stColorYellow = { 0.8f, 0.8f, 0.0f, 0.0f };

		if ( cent->currentState.number == cg.snap->ps.clientNum )
			VectorCopy( cg.predictedPlayerState.velocity, vel );
		else
			VectorCopy( cent->currentState.pos.trDelta, vel );
		vel[2] = 0.0f;

		speed = Com_Clamp( 0.0f, STRAFETRAILWEIGHT_X, VectorLength( vel ) );

		VectorCopy( cent->currentState.pos.trDelta, tDir );
		speed = speed - STRAFETRAILWEIGHT_X;
		//	distVelBase = (speed)*(VectorNormalize( tDir ));
		distVelBase = min( (speed) / (STRAFETRAILWEIGHT_Y - STRAFETRAILWEIGHT_X), 1.0f );

		stColor[0] = stColorYellow[0] + distVelBase*(stColorRed[0] - stColorYellow[0]);
		stColor[1] = stColorYellow[1] + distVelBase*(stColorRed[1] - stColorYellow[1]);
		stColor[2] = stColorYellow[2] + distVelBase*(stColorRed[2] - stColorYellow[2]);
		stColor[3] = stColorYellow[3] + distVelBase*(stColorRed[3] - stColorYellow[3]);
		distVelBase *= 15.0f;

		if ( cent->frame_minus1_refreshed2 ) {
			refEntity_t reframe_minus1 = legs;
			reframe_minus1.renderfx = RF_RGB_TINT | RF_FORCE_ENT_ALPHA;
			reframe_minus1.shaderRGBA[0] = stColor[0] * 255;
			reframe_minus1.shaderRGBA[1] = stColor[1] * 255;
			reframe_minus1.shaderRGBA[2] = stColor[2] * 255;
			reframe_minus1.shaderRGBA[3] = stColor[3] * 255;

			// if the client gets a bad framerate we will only receive frame positions once per frame anyway, so we might
			//	end up with speed trails very spread out. in order to avoid that, we'll get the direction of the last
			//	trail from the player and place the trail refent a set distance from the player location this frame
			VectorSubtract( cent->frame_minus1, legs.origin, tDir );
			VectorNormalize( tDir );

			cent->frame_minus12[0] = legs.origin[0] + tDir[0]*distVelBase;
			cent->frame_minus12[1] = legs.origin[1] + tDir[1]*distVelBase;
			cent->frame_minus12[2] = legs.origin[2] + tDir[2]*distVelBase;

			VectorCopy( cent->frame_minus12, reframe_minus1.origin );

			reframe_minus1.customShader = cgs.media.solidWhite;//media.gfx.world.solidWhite;

			//SE_R_AddRefEntityToScene( &reframe_minus1, cent->currentState.number );
			trap->R_AddRefEntityToScene( &reframe_minus1 );
		}

		if ( cent->frame_minus2_refreshed2 ) {
			refEntity_t reframe_minus2 = legs;

			reframe_minus2.renderfx = RF_RGB_TINT | RF_FORCE_ENT_ALPHA;
			reframe_minus2.shaderRGBA[0] = stColor[0] * 255;
			reframe_minus2.shaderRGBA[1] = stColor[1] * 255;
			reframe_minus2.shaderRGBA[2] = stColor[2] * 255;
			reframe_minus2.shaderRGBA[3] = (stColor[3] * 255)*0.75f;

			// Same as above but do it between trail points instead of the player and first trail entry
			VectorSubtract( cent->frame_minus22, cent->frame_minus12, tDir );
			VectorNormalize( tDir );

			cent->frame_minus22[0] = cent->frame_minus12[0] + tDir[0]*distVelBase;
			cent->frame_minus22[1] = cent->frame_minus12[1] + tDir[1]*distVelBase;
			cent->frame_minus22[2] = cent->frame_minus12[2] + tDir[2]*distVelBase;

			VectorCopy( cent->frame_minus22, reframe_minus2.origin );

			reframe_minus2.customShader = cgs.media.solidWhite;;//media.gfx.world.solidWhite;

			//SE_R_AddRefEntityToScene( &reframe_minus2, cent->currentState.number );
			trap->R_AddRefEntityToScene( &reframe_minus2 );
		}
	}
	else if ( cg_strafeTrail.integer == 2 ) {
		vec3_t vel;
		float speed;
		if ( cent->currentState.number == cg.snap->ps.clientNum )
			VectorCopy( cg.predictedPlayerState.velocity, vel );
		else
			VectorCopy( cent->currentState.pos.trDelta, vel );
		vel[2] = 0.0f;

		speed = Com_Clamp( 0.0f, STRAFETRAILWEIGHT_X, VectorLength( vel ) );

		if ( speed > STRAFETRAILWEIGHT_X ) {
			localEntity_t *leCore = CG_AllocLocalEntity();
			refEntity_t   *reCore = &leCore->refEntity;
			localEntity_t *leGlow = CG_AllocLocalEntity();
			refEntity_t   *reGlow = &leGlow->refEntity;
#define RADIUS   4
#define ROTATION 1
#define SPACING  5
			vec3_t move, vec;
			float  len;
			vec3_t start, end;
			float speed2 = speed - STRAFETRAILWEIGHT_X;

			if ( cent->currentState.number == cg.snap->ps.clientNum ) {
				if ( cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR )
					goto skipTrail;
				VectorCopy( cent->lerpOrigin, start );
				VectorCopy( cent->lastOrigin, end );
			}
			else {
				VectorCopy( cent->lerpOrigin, start );
				VectorCopy( cent->lastOrigin, end );
			}
			VectorCopy( start, move );
			VectorSubtract( end, start, vec );
			len = VectorNormalize( vec );
			if ( len > 1000.0f )
				goto skipTrail;

			//Glow
			leGlow->leType = LE_FADE_RGB;
			leGlow->startTime = cg.time;
			leGlow->endTime = cg.time + min( speed2 * 2, ( STRAFETRAILWEIGHT_Y ) );
			leGlow->lifeRate = 1.0f / (leGlow->endTime - leGlow->startTime);
			reGlow->shaderTime = cg.time / min( speed2 * 2, ( STRAFETRAILWEIGHT_Y ) );
			reGlow->reType = RT_LINE;
			reGlow->radius = min( speed2 / STRAFETRAILWEIGHT_Y, 1.0f )*7.0f;
			reGlow->customShader = trap->R_RegisterShader( "gfx/misc/whiteline2" );//media.gfx.world.strafeTrail;
			VectorCopy( start, reGlow->origin );
			VectorCopy( end, reGlow->oldorigin );
			reGlow->shaderRGBA[0] = ci->rgb1[0];
			reGlow->shaderRGBA[1] = ci->rgb1[1];
			reGlow->shaderRGBA[2] = ci->rgb1[2];
			reGlow->shaderRGBA[3] = 255;
			leGlow->color[0] = ci->rgb1[0] / 255;
			leGlow->color[1] = ci->rgb1[1] / 255;
			leGlow->color[2] = ci->rgb1[2] / 255;
			leGlow->color[3] = 1.0f;

			//Core
			leCore->leType = LE_FADE_RGB;
			leCore->startTime = cg.time;
			leCore->endTime = cg.time + min( speed2 * 2, ( STRAFETRAILWEIGHT_Y ) );
			leCore->lifeRate = 1.0f / (leCore->endTime - leCore->startTime);
			reCore->shaderTime = cg.time / min( speed2 * 2, ( STRAFETRAILWEIGHT_Y ) );
			reCore->reType = RT_LINE;
			reCore->radius = min( speed2 / STRAFETRAILWEIGHT_Y, 1.0f )*4.0f;
			reCore->customShader = trap->R_RegisterShader( "gfx/misc/whiteline2" );//media.gfx.world.strafeTrail;
			VectorCopy( start, reCore->origin );
			VectorCopy( end, reCore->oldorigin );
			reCore->shaderRGBA[0] = ci->rgb1[0];
			reCore->shaderRGBA[1] = ci->rgb1[1];
			reCore->shaderRGBA[2] = ci->rgb1[2];
			reCore->shaderRGBA[3] = 255;
			leCore->color[0] = 1.0f;
			leCore->color[1] = 1.0f;
			leCore->color[2] = 1.0f;
			leCore->color[3] = 0.6f;

			AxisClear( reGlow->axis );
			AxisClear( reCore->axis );
		}
	}
skipTrail:
	VectorCopy( cent->lerpOrigin, cent->lastOrigin );
#endif
	//END strafe trails

	//trigger animation-based sounds, done before next lerp frame.
	CG_TriggerAnimSounds(cent);

	// get the animation state (after rotation, to allow feet shuffle)
	CGP_MARK(3);
	CG_PlayerAnimation( cent, &legs.oldframe, &legs.frame, &legs.backlerp,
		 &torso.oldframe, &torso.frame, &torso.backlerp );
	CGP_MARK(4);
	// A change of GLA on model_root clears the old bank's bone overrides.
	// Bind the face after that switch, including the first frame of a take.
	if ( CG_CampaignHumanoid( cent ) )
		CG_G2PlayerHeadAnims( cent );
	if ( cent->localAnimIndex > 1 && !cent->noLumbar && cent->currentState.torsoAnim == cent->currentState.legsAnim
		&& Q_stricmp( BG_TorsoBone( cent->localAnimIndex ), "lower_lumbar" ) )
	{	// NicJK: its upper body plays what its legs play - in step with them, frame for frame (its own upper-body
		// bone - SWTOR's RootSpine - would drift off them whenever the walk's pace changes)
		const char	*tb = BG_TorsoBone( cent->localAnimIndex );
		float		rf, tf, rsp, tsp;
		int			rs, re, rfl, ts, te, tfl;

		if ( trap->G2API_GetBoneAnim( cent->ghoul2, "model_root", cg.time, &rf, &rs, &re, &rfl, &rsp, cgs.gameModels, 0 ) )
		{
			qboolean have = trap->G2API_GetBoneAnim( cent->ghoul2, tb, cg.time, &tf, &ts, &te, &tfl, &tsp, cgs.gameModels, 0 );

			if ( !have || ts != rs || te != re )
			{	// (a new animation: crossfaded as the legs are - none yet, a model just put on: at once)
				trap->G2API_SetBoneAnim( cent->ghoul2, 0, tb, rs, re, have ? ( rfl | BONE_ANIM_BLEND ) : ( rfl & ~BONE_ANIM_BLEND ),
					rsp, cg.time, rf, have ? 150 : 0 );
			}
			else if ( tsp != rsp || fabs( tf - rf ) > 0.5f )
			{
				trap->G2API_SetBoneAnim( cent->ghoul2, 0, tb, rs, re, rfl & ~BONE_ANIM_BLEND, rsp, cg.time, rf, 0 );
			}
		}
	}
	if ( sceneHumanoid )
		CG_CampaignSampleEyes( cent, rootAngles, ci );
	// The SP path already turned the head and spine toward SET_LOOK_TARGET.
	// Applying the custom pose layer here would turn the actor a second time.
	if ( !sceneHumanoid || cent->localAnimIndex <= 1 )
	{	// NicJK: look-at, additive layers, physics bones (on its own skeleton) - turned as it is drawn: (0, yaw, 0)
		vec3_t poseAngles;
		VectorSet( poseAngles, 0, CG_PoseLegsYaw( cent ), 0 );
		CG_PoseThink( cent, poseAngles );
		CG_PoseArmIK( cent, poseAngles );	// NicJK: the game's skeleton: its other hand onto a SWTOR gun
	}

	// add the talk baloon or disconnect icon
	CG_PlayerSprites( cent );

	if (cent->currentState.eFlags & EF_DEAD)
	{ //keep track of death anim frame for when we copy off the bodyqueue
		ci->frame = cent->pe.torso.frame;
	}

	// NicJK: a model on its own skeleton: its hands as this frame's pose has them - read above, before the pose was set,
	// the lightning came from where they were (up to 20 units off while it turned, looked up or landed). And nothing
	// from them until they are up: the first moments of a cast still come from its hip
	if ( cent->localAnimIndex > 1 && cent->currentState.number >= 0 && cent->currentState.number < MAX_GENTITIES )
	{
		static int	castFrom[MAX_GENTITIES], castLast[MAX_GENTITIES];
		const int	n = cent->currentState.number;

		if ( cent->currentState.activeForcePass && cent->currentState.NPC_class != CLASS_VEHICLE )
		{
			if ( cg.time - castLast[n] > 200 || cg.time < castLast[n] )
			{
				castFrom[n] = cg.time;
			}
			castLast[n] = cg.time;
			// (its arms out: the game's own animations crossfade in 100 ms, the two-saber cast's arms go further)
			castRaised = (qboolean)( cg.time - castFrom[n]
				>= ( CG_DualLightningAnim( cent, cent->currentState.torsoAnim ) >= 0 ? 150 : 100 ) );
			if ( castRaised )
			{	// (one ms on: a skeleton built for this frame already is not built again)
				trap->G2API_GetBoltMatrix( cent->ghoul2, 0, ci->bolt_lhand, &lHandMatrix, cent->turAngles, cent->lerpOrigin,
					cg.time + 1, cgs.gameModels, cent->modelScale );
				gotLHandMatrix = qtrue;
				// (what it starts stays where it started for 50 - 80 ms: a moving caster's hands left it behind them - so
				// it starts where they are in the middle of that)
				VectorScale( cent->currentState.pos.trDelta, 0.04f, castLead );
				lHandMatrix.matrix[0][3] += castLead[0];
				lHandMatrix.matrix[1][3] += castLead[1];
				lHandMatrix.matrix[2][3] += castLead[2];
			}
		}
	}

	// The lightning / drain effect used to be started on every rendered frame. Each start spawns
	// bolts with collision traces, impact effects, an emitter and several dynamic lights that live
	// 50-80 ms, so the number alive at once (and the cost) grew with the frame rate. Start it at
	// most once every cg_forceFxInterval ms per player instead (16 ms = what a 60 fps client shows).
	if (cent->currentState.activeForcePass && !CG_ExpForceStock(cent))
	{
		// NicJK: it is an expanded Force power, or wears its look (cg_expforce.c)
	}
	else if (cent->currentState.activeForcePass && (!castRaised || !CG_ForceFxDue(cent->currentState.number)))
	{
		// not time for a new burst yet; the bursts already playing keep animating
	}
	else if (cent->currentState.activeForcePass > FORCE_LEVEL_3
		&& cent->currentState.NPC_class != CLASS_VEHICLE)
	{
		matrix3_t axis;
		vec3_t tAng, fAng, fxDir;
		vec3_t efOrg;

		int realForceLev = (cent->currentState.activeForcePass - FORCE_LEVEL_3);

		VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

		VectorSet( fAng, cent->pe.torso.pitchAngle, cent->pe.torso.yawAngle, 0 );

		AngleVectors( fAng, fxDir, NULL, NULL );

		if ( cent->currentState.torsoAnim == BOTH_FORCE_2HANDEDLIGHTNING_HOLD
			&& Q_irand( 0, 1 ) )
		{//alternate back and forth between left and right
			mdxaBone_t 	rHandMatrix;
			trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_rhand, &rHandMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
			efOrg[0] = rHandMatrix.matrix[0][3];
			efOrg[1] = rHandMatrix.matrix[1][3];
			efOrg[2] = rHandMatrix.matrix[2][3];
		}
		else
		{
			//trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
			if (!gotLHandMatrix)
			{
				trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &lHandMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
				gotLHandMatrix = qtrue;
			}
			efOrg[0] = lHandMatrix.matrix[0][3];
			efOrg[1] = lHandMatrix.matrix[1][3];
			efOrg[2] = lHandMatrix.matrix[2][3];
		}

		AnglesToAxis( fAng, axis );

		if ( realForceLev > FORCE_LEVEL_2 )
		{//arc
			//trap->FX_PlayEffectID( cgs.effects.forceLightningWide, efOrg, fxDir );
			//trap->FX_PlayEntityEffectID(cgs.effects.forceDrainWide, efOrg, axis, cent->boltInfo, cent->currentState.number, -1, -1);
			if (cg_drainFX.integer == 1)
				trap->FX_PlayEntityEffectID(cgs.effects.forceDrainWide, efOrg, axis, -1, -1, -1, -1);
			else if (cg_drainFX.integer == 2)
				trap->FX_PlayEntityEffectID(cgs.effects.forceDrainWideJaPRO, efOrg, axis, -1, -1, -1, -1);
		}
		else
		{//line
			//trap->FX_PlayEffectID( cgs.effects.forceLightning, efOrg, fxDir );
			//trap->FX_PlayEntityEffectID(cgs.effects.forceDrain, efOrg, axis, cent->boltInfo, cent->currentState.number, -1, -1);
			if (cg_drainFX.integer == 1)
				trap->FX_PlayEntityEffectID(cgs.effects.forceDrain, efOrg, axis, -1, -1, -1, -1);
			else if (cg_drainFX.integer == 2)
				trap->FX_PlayEntityEffectID(cgs.effects.forceDrainJaPRO, efOrg, axis, -1, -1, -1, -1);
		}

		/*
		if (cent->bolt4 < cg.time)
		{
			cent->bolt4 = cg.time + 100;
			trap->S_StartSound(NULL, cent->currentState.number, CHAN_AUTO, trap->S_RegisterSound("sound/weapons/force/drain.wav") );
		}
		*/
	}
	else if ( cent->currentState.activeForcePass
		&& cent->currentState.NPC_class != CLASS_VEHICLE)
	{//doing the electrocuting
		matrix3_t axis;
		vec3_t tAng, fAng, fxDir;
		vec3_t efOrg;

		VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

		VectorSet( fAng, cent->pe.torso.pitchAngle, cent->pe.torso.yawAngle, 0 );

		AngleVectors( fAng, fxDir, NULL, NULL );

		//trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
		if (!gotLHandMatrix)
		{
			trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &lHandMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
			gotLHandMatrix = qtrue;
		}

		efOrg[0] = lHandMatrix.matrix[0][3];
		efOrg[1] = lHandMatrix.matrix[1][3];
		efOrg[2] = lHandMatrix.matrix[2][3];

		AnglesToAxis( fAng, axis );

		if ( cgs.serverMod == SVMOD_JAPLUS && (cent->currentState.eFlags & EF_JAPLUS_FLAMETHROWER) )
		{//JA+'s flamethrower replaces the lightning
			trap->FX_PlayEntityEffectID(cgs.effects.japlusFlameJet, efOrg, axis, -1, -1, -1, -1);
		}
		else if ( cent->currentState.activeForcePass > FORCE_LEVEL_2 )
		{//arc
			//trap->FX_PlayEffectID( cgs.effects.forceLightningWide, efOrg, fxDir );
			//trap->FX_PlayEntityEffectID(cgs.effects.forceLightningWide, efOrg, axis, cent->boltInfo, cent->currentState.number, -1, -1);
			trap->FX_PlayEntityEffectID(cgs.effects.forceLightningWide, efOrg, axis, -1, -1, -1, -1);
		}
		else
		{//line
			//trap->FX_PlayEffectID( cgs.effects.forceLightning, efOrg, fxDir );
			//trap->FX_PlayEntityEffectID(cgs.effects.forceLightning, efOrg, axis, cent->boltInfo, cent->currentState.number, -1, -1);
			trap->FX_PlayEntityEffectID(cgs.effects.forceLightning, efOrg, axis, -1, -1, -1, -1);
		}

		// NicJK: cast with both hands (unarmed: CG_TorsoAnimShown) - from its right hand as well, the same lightning (the
		// server's one bolt does the damage, as from one hand)
		{
			int shown = CG_TorsoAnimShown( cent );
			if ( ( shown == BOTH_FORCE_2HANDEDLIGHTNING || shown == BOTH_FORCE_2HANDEDLIGHTNING_START
				   || shown == BOTH_FORCE_2HANDEDLIGHTNING_HOLD
				   || CG_DualLightningAnim( cent, cent->currentState.torsoAnim ) >= 0 )
				 && !( cgs.serverMod == SVMOD_JAPLUS && ( cent->currentState.eFlags & EF_JAPLUS_FLAMETHROWER ) ) )
			{
				mdxaBone_t rHandMatrix;
				if ( trap->G2API_GetBoltMatrix( cent->ghoul2, 0, ci->bolt_rhand, &rHandMatrix, cent->turAngles, cent->lerpOrigin,
						cg.time + 1, cgs.gameModels, cent->modelScale ) )
				{
					vec3_t rOrg;
					VectorSet( rOrg, rHandMatrix.matrix[0][3], rHandMatrix.matrix[1][3], rHandMatrix.matrix[2][3] );
					VectorAdd( rOrg, castLead, rOrg );
					trap->FX_PlayEntityEffectID( cent->currentState.activeForcePass > FORCE_LEVEL_2 ? cgs.effects.forceLightningWide
						: cgs.effects.forceLightning, rOrg, axis, -1, -1, -1, -1 );
				}
			}
			if ( cg_poseDebug.integer == 10 && !( cg.clientFrame % 10 ) )
			{
				Com_Printf( "lightning %i: shown anim %i, aimed yaw %.0f pitch %.0f (its yaw %.0f, view %.0f, drawn at %.0f)\n",
					cent->currentState.number, shown, fAng[YAW], fAng[PITCH], cent->lerpAngles[YAW],
					cg.predictedPlayerState.viewangles[YAW], cent->turAngles[YAW] );
			}
		}

		/*
		if (cent->bolt4 < cg.time)
		{
			cent->bolt4 = cg.time + 100;
			trap->S_StartSound(NULL, cent->currentState.number, CHAN_AUTO, trap->S_RegisterSound("sound/weapons/force/lightning.wav") );
		}
		*/
	}

	//fullbody push effect
	if (cent->currentState.eFlags & EF_BODYPUSH)
	{
		CG_ForcePushBodyBlur(cent);
	}

	if ( cent->currentState.powerups & (1 << PW_DISINT_4) )
	{
		vec3_t tAng;
		vec3_t efOrg;

		//VectorSet( tAng, 0, cent->pe.torso.yawAngle, 0 );
		VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

		//trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
		if (!gotLHandMatrix)
		{
			trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_lhand, &lHandMatrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);
			gotLHandMatrix = qtrue;
		}

		efOrg[0] = lHandMatrix.matrix[0][3];
		efOrg[1] = lHandMatrix.matrix[1][3];
		efOrg[2] = lHandMatrix.matrix[2][3];

		if ( (cent->currentState.forcePowersActive & (1 << FP_GRIP)) &&
			(cg.renderingThirdPerson || cent->currentState.number != cg.snap->ps.clientNum) )
		{
			vec3_t boltDir;
			vec3_t origBolt;
			VectorCopy(efOrg, origBolt);
			BG_GiveMeVectorFromMatrix( &lHandMatrix, NEGATIVE_Y, boltDir );

			CG_ForceGripEffect( efOrg );
			CG_ForceGripEffect( efOrg );

			/*
			//Render a scaled version of the model's hand with a n337 looking shader
			{
				const char *rotateBone;
				char *limbName;
				char *limbCapName;
				vec3_t armAng;
				refEntity_t regrip_arm;
				float wv = sin( cg.time * 0.003f ) * 0.08f + 0.1f;

				//rotateBone = "lradius";
				rotateBone = "lradiusX";
				limbName = "l_arm";
				limbCapName = "l_arm_cap_torso";

				if (cent->grip_arm && trap->G2_HaveWeGhoul2Models(cent->grip_arm))
				{
					trap->G2API_CleanGhoul2Models(&(cent->grip_arm));
				}

				memset( &regrip_arm, 0, sizeof(regrip_arm) );

				VectorCopy(origBolt, efOrg);


				//efOrg[2] += 8;
				efOrg[2] -= 4;

				VectorCopy(efOrg, regrip_arm.origin);
				VectorCopy(regrip_arm.origin, regrip_arm.lightingOrigin);

				//VectorCopy(cent->lerpAngles, armAng);
				VectorAdd(vec3_origin, rootAngles, armAng);
				//armAng[ROLL] = -90;
				armAng[ROLL] = 0;
				armAng[PITCH] = 0;
				AnglesToAxis(armAng, regrip_arm.axis);

				trap->G2API_DuplicateGhoul2Instance(cent->ghoul2, &cent->grip_arm);

				//remove all other models
				if (trap->G2API_HasGhoul2ModelOnIndex(&(cent->grip_arm), 1))
				{ //weapon right
					trap->G2API_RemoveGhoul2Model(&(cent->grip_arm), 1);
				}
				if (trap->G2API_HasGhoul2ModelOnIndex(&(cent->grip_arm), 2))
				{ //weapon left
					trap->G2API_RemoveGhoul2Model(&(cent->grip_arm), 2);
				}
				if (trap->G2API_HasGhoul2ModelOnIndex(&(cent->grip_arm), 3))
				{ //jetpack
					trap->G2API_RemoveGhoul2Model(&(cent->grip_arm), 3);
				}

				trap->G2API_SetRootSurface(cent->grip_arm, 0, limbName);
				trap->G2API_SetNewOrigin(cent->grip_arm, trap->G2API_AddBolt(cent->grip_arm, 0, rotateBone));
				trap->G2API_SetSurfaceOnOff(cent->grip_arm, limbCapName, 0);

				regrip_arm.modelScale[0] = 1;//+(wv*6);
				regrip_arm.modelScale[1] = 1;//+(wv*6);
				regrip_arm.modelScale[2] = 1;//+(wv*6);
				ScaleModelAxis(&regrip_arm);

				regrip_arm.radius = 64;

				regrip_arm.customShader = trap->R_RegisterShader( "gfx/misc/red_portashield" );

				regrip_arm.renderfx |= RF_RGB_TINT;
				regrip_arm.shaderRGBA[0] = 255 - (wv*900);
				if (regrip_arm.shaderRGBA[0] < 30)
				{
					regrip_arm.shaderRGBA[0] = 30;
				}
				if (regrip_arm.shaderRGBA[0] > 255)
				{
					regrip_arm.shaderRGBA[0] = 255;
				}
				regrip_arm.shaderRGBA[1] = regrip_arm.shaderRGBA[2] = regrip_arm.shaderRGBA[0];

				regrip_arm.ghoul2 = cent->grip_arm;
				trap->R_AddRefEntityToScene( &regrip_arm );
			}
			*/
		}
		else if (!(cent->currentState.forcePowersActive & (1 << FP_GRIP)))
		{
			//use refractive effect
			CG_ForcePushBlur( efOrg, cent );
		}
	}
	else if (cent->bodyFadeTime)
	{ //reset the counter for keeping track of push refraction effect state
		cent->bodyFadeTime = 0;
	}

	if (cent->currentState.weapon == WP_STUN_BATON && cent->currentState.number == cg.snap->ps.clientNum)
	{
		if (cgs.serverMod == SVMOD_JAPRO && cg.predictedPlayerState.stats[STAT_RACEMODE]) { //We are racing
		}
		else {
			trap->S_AddLoopingSound(cent->currentState.number, cg.refdef.vieworg, vec3_origin, trap->S_RegisterSound("sound/weapons/baton/idle.wav"));
		}
	}

	//NOTE: All effects that should be visible during mindtrick should go above here

	if (iwantout)
	{
		goto stillDoSaber;
		//return;
	}
	else if (doAlpha)
	{
		legs.renderfx |= RF_FORCE_ENT_ALPHA;
		legs.shaderRGBA[3] = cent->trickAlpha;

		if (legs.shaderRGBA[3] < 1)
		{ //don't cancel it out even if it's < 1
			legs.shaderRGBA[3] = 1;
		}
	}

	if (cent->teamPowerEffectTime > cg.time)
	{
		if (cent->teamPowerType == 3)
		{ //absorb is a somewhat different effect entirely
			//Guess I'll take care of it where it's always been, just checking these values instead.
		}
		else
		{
			vec4_t preCol;
			int preRFX;

			preRFX = legs.renderfx;

			legs.renderfx |= RF_RGB_TINT;
			legs.renderfx |= RF_FORCE_ENT_ALPHA;

			preCol[0] = legs.shaderRGBA[0];
			preCol[1] = legs.shaderRGBA[1];
			preCol[2] = legs.shaderRGBA[2];
			preCol[3] = legs.shaderRGBA[3];

			if (cent->teamPowerType == 1)
			{ //heal
				legs.shaderRGBA[0] = 0;
				legs.shaderRGBA[1] = 255;
				legs.shaderRGBA[2] = 0;
			}
			else if (cent->teamPowerType == 0)
			{ //regen
				legs.shaderRGBA[0] = 0;
				legs.shaderRGBA[1] = 0;
				legs.shaderRGBA[2] = 255;
			}
			else
			{ //drain
				legs.shaderRGBA[0] = 255;
				legs.shaderRGBA[1] = 0;
				legs.shaderRGBA[2] = 0;
			}

			legs.shaderRGBA[3] = ((cent->teamPowerEffectTime - cg.time)/8);

			legs.customShader = trap->R_RegisterShader( "powerups/ysalimarishell" );
			trap->R_AddRefEntityToScene(&legs);

			legs.customShader = 0;
			legs.renderfx = preRFX;
			legs.shaderRGBA[0] = preCol[0];
			legs.shaderRGBA[1] = preCol[1];
			legs.shaderRGBA[2] = preCol[2];
			legs.shaderRGBA[3] = preCol[3];
		}
	}

	//If you've tricked this client.
	if (CG_IsMindTricked(cg.snap->ps.fd.forceMindtrickTargetIndex,
		cg.snap->ps.fd.forceMindtrickTargetIndex2,
		cg.snap->ps.fd.forceMindtrickTargetIndex3,
		cg.snap->ps.fd.forceMindtrickTargetIndex4,
		cent->currentState.number))
	{
		if (cent->ghoul2)
		{
			vec3_t efOrg;
			vec3_t tAng, fxAng;
			matrix3_t axis;

			//VectorSet( tAng, 0, cent->pe.torso.yawAngle, 0 );
			VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

			trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_head, &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);

			BG_GiveMeVectorFromMatrix(&boltMatrix, ORIGIN, efOrg);
			BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, fxAng);

 			axis[0][0] = boltMatrix.matrix[0][0];
 			axis[0][1] = boltMatrix.matrix[1][0];
		 	axis[0][2] = boltMatrix.matrix[2][0];

 			axis[1][0] = boltMatrix.matrix[0][1];
 			axis[1][1] = boltMatrix.matrix[1][1];
		 	axis[1][2] = boltMatrix.matrix[2][1];

 			axis[2][0] = boltMatrix.matrix[0][2];
 			axis[2][1] = boltMatrix.matrix[1][2];
		 	axis[2][2] = boltMatrix.matrix[2][2];

			//trap->FX_PlayEntityEffectID(trap->FX_RegisterEffect("force/confusion.efx"), efOrg, axis, cent->boltInfo, cent->currentState.number);
			trap->FX_PlayEntityEffectID(cgs.effects.mForceConfustionOld, efOrg, axis, -1, -1, -1, -1);
		}
	}

	if (cgs.gametype == GT_HOLOCRON && cent->currentState.time2 && (cg.renderingThirdPerson || cg.snap->ps.clientNum != cent->currentState.number))
	{
		int i = 0;
		int renderedHolos = 0;
		refEntity_t		holoRef;

		while (i < NUM_FORCE_POWERS && renderedHolos < 3)
		{
			if (cent->currentState.time2 & (1 << i))
			{
				memset( &holoRef, 0, sizeof(holoRef) );

				VectorCopy(cent->lerpOrigin, elevated);
				elevated[2] += 8;

				VectorCopy( elevated, holoRef.lightingOrigin );
				holoRef.shadowPlane = shadowPlane;
				holoRef.renderfx = 0;//RF_THIRD_PERSON;

				if (renderedHolos == 0)
				{
					angle = ((cg.time / 8) & 255) * (M_PI * 2) / 255;
					dir[0] = cos(angle) * 20;
					dir[1] = sin(angle) * 20;
					dir[2] = cos(angle) * 20;
					VectorAdd(elevated, dir, holoRef.origin);

					angles[0] = sin(angle) * 30;
					angles[1] = (angle * 180 / M_PI) + 90;
					if (angles[1] > 360)
						angles[1] -= 360;
					angles[2] = 0;
					AnglesToAxis( angles, holoRef.axis );
				}
				else if (renderedHolos == 1)
				{
					angle = ((cg.time / 8) & 255) * (M_PI * 2) / 255 + M_PI;
					if (angle > M_PI * 2)
						angle -= (float)M_PI * 2;
					dir[0] = sin(angle) * 20;
					dir[1] = cos(angle) * 20;
					dir[2] = cos(angle) * 20;
					VectorAdd(elevated, dir, holoRef.origin);

					angles[0] = cos(angle - 0.5 * M_PI) * 30;
					angles[1] = 360 - (angle * 180 / M_PI);
					if (angles[1] > 360)
						angles[1] -= 360;
					angles[2] = 0;
					AnglesToAxis( angles, holoRef.axis );
				}
				else
				{
					angle = ((cg.time / 6) & 255) * (M_PI * 2) / 255 + 0.5 * M_PI;
					if (angle > M_PI * 2)
						angle -= (float)M_PI * 2;
					dir[0] = sin(angle) * 20;
					dir[1] = cos(angle) * 20;
					dir[2] = 0;
					VectorAdd(elevated, dir, holoRef.origin);

					VectorCopy(dir, holoRef.axis[1]);
					VectorNormalize(holoRef.axis[1]);
					VectorSet(holoRef.axis[2], 0, 0, 1);
					CrossProduct(holoRef.axis[1], holoRef.axis[2], holoRef.axis[0]);
				}

				holoRef.modelScale[0] = 0.5;
				holoRef.modelScale[1] = 0.5;
				holoRef.modelScale[2] = 0.5;
				ScaleModelAxis(&holoRef);

				{
					float wv;
					addspriteArgStruct_t fxSArgs;
					vec3_t holoCenter;

					holoCenter[0] = holoRef.origin[0] + holoRef.axis[2][0]*18;
					holoCenter[1] = holoRef.origin[1] + holoRef.axis[2][1]*18;
					holoCenter[2] = holoRef.origin[2] + holoRef.axis[2][2]*18;

					wv = sin( cg.time * 0.004f ) * 0.08f + 0.1f;

					VectorCopy(holoCenter, fxSArgs.origin);
					VectorClear(fxSArgs.vel);
					VectorClear(fxSArgs.accel);
					fxSArgs.scale = wv*60;
					fxSArgs.dscale = wv*60;
					fxSArgs.sAlpha = wv*12;
					fxSArgs.eAlpha = wv*12;
					fxSArgs.rotation = 0.0f;
					fxSArgs.bounce = 0.0f;
					fxSArgs.life = 1.0f;

					fxSArgs.flags = 0x08000000|0x00000001;

					if (forcePowerDarkLight[i] == FORCE_DARKSIDE)
					{ //dark
						fxSArgs.sAlpha *= 3;
						fxSArgs.eAlpha *= 3;
						fxSArgs.shader = cgs.media.redSaberGlowShader;
						trap->FX_AddSprite(&fxSArgs);
					}
					else if (forcePowerDarkLight[i] == FORCE_LIGHTSIDE)
					{ //light
						fxSArgs.sAlpha *= 1.5;
						fxSArgs.eAlpha *= 1.5;
						fxSArgs.shader = cgs.media.redSaberGlowShader;
						trap->FX_AddSprite(&fxSArgs);
						fxSArgs.shader = cgs.media.greenSaberGlowShader;
						trap->FX_AddSprite(&fxSArgs);
						fxSArgs.shader = cgs.media.blueSaberGlowShader;
						trap->FX_AddSprite(&fxSArgs);
					}
					else
					{ //neutral
						if (i == FP_SABER_OFFENSE ||
							i == FP_SABER_DEFENSE ||
							i == FP_SABERTHROW)
						{ //saber power
							fxSArgs.sAlpha *= 1.5;
							fxSArgs.eAlpha *= 1.5;
							fxSArgs.shader = cgs.media.greenSaberGlowShader;
							trap->FX_AddSprite(&fxSArgs);
						}
						else
						{
							fxSArgs.sAlpha *= 0.5;
							fxSArgs.eAlpha *= 0.5;
							fxSArgs.shader = cgs.media.greenSaberGlowShader;
							trap->FX_AddSprite(&fxSArgs);
							fxSArgs.shader = cgs.media.blueSaberGlowShader;
							trap->FX_AddSprite(&fxSArgs);
						}
					}
				}

				holoRef.hModel = trap->R_RegisterModel(forceHolocronModels[i]);
				trap->R_AddRefEntityToScene( &holoRef );

				renderedHolos++;
			}
			i++;
		}
	}

	if ((cent->currentState.powerups & (1 << PW_YSALAMIRI)) ||
		(cgs.gametype == GT_CTY && ((cent->currentState.powerups & (1 << PW_REDFLAG)) || (cent->currentState.powerups & (1 << PW_BLUEFLAG)))) )
	{
		if (cgs.gametype == GT_CTY && (cent->currentState.powerups & (1 << PW_REDFLAG)))
		{
			CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.4f, cgs.media.ysaliredShader);
		}
		else if (cgs.gametype == GT_CTY && (cent->currentState.powerups & (1 << PW_BLUEFLAG)))
		{
			CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.4f, cgs.media.ysaliblueShader);
		}
		else
		{
			if (!IsRacemode(&cg.predictedPlayerState) &&
				!(cg_stylePlayer.integer & JAPRO_STYLE_HIDEYSALSHELL && cent->currentState.number == cg.predictedPlayerState.clientNum))
			{
				CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.4f, cgs.media.ysalimariShader);
			}
		}
	}
	
	if (cent->currentState.powerups & (1 << PW_FORCE_BOON))
	{
		CG_DrawPlayerSphere(cent, cent->lerpOrigin, 2.0f, cgs.media.boonShader);
	}

	if (cent->currentState.powerups & (1 << PW_FORCE_ENLIGHTENED_DARK))
	{
		CG_DrawPlayerSphere(cent, cent->lerpOrigin, 2.0f, cgs.media.endarkenmentShader);
	}
	else if (cent->currentState.powerups & (1 << PW_FORCE_ENLIGHTENED_LIGHT))
	{
		CG_DrawPlayerSphere(cent, cent->lerpOrigin, 2.0f, cgs.media.enlightenmentShader);
	}

	if (cent->currentState.eFlags & EF_INVULNERABLE)
	{
		if (
			(cg_stylePlayer.integer & JAPRO_STYLE_COLOREDSPAWNBUBBLE)
			&& cgs.gametype >= GT_TEAM && cgs.gametype != GT_CTY
			&& cent->currentState.number < MAX_CLIENTS
		) {
			if (cgs.clientinfo[cent->currentState.number].team == TEAM_RED)
				CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.2f, cgs.media.ysaliredShader);
			else
				CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.2f, cgs.media.ysaliblueShader);
		}
		else {
		    if(cg_stylePlayer.integer & JAPRO_STYLE_NEWRESPAWN){
                CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.2f, cgs.media.ysaligreenShader);
            }else{
                CG_DrawPlayerSphere(cent, cent->lerpOrigin, 1.0f, cgs.media.invulnerabilityShader);
            }
		}
	}
stillDoSaber:
	if ((cent->currentState.eFlags & EF_DEAD) && cent->currentState.weapon == WP_SABER)
	{
		//cent->saberLength = 0;
		BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
		BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

		drawPlayerSaber = qtrue;
	}
	else if (cent->currentState.weapon == WP_SABER
		&& cent->currentState.saberHolstered < 2 )
	{
		if ( (!cent->currentState.saberInFlight //saber not in flight
				|| ci->saber[1].soundLoop) //???
			&& !(cent->currentState.eFlags & EF_DEAD))//still alive
		{
			vec3_t soundSpot;
			qboolean didFirstSound = qfalse;

			if (cg.snap->ps.clientNum == cent->currentState.number)
			{
				//trap->S_AddLoopingSound( cent->currentState.number, cg.refdef.vieworg, vec3_origin,
				//	trap->S_RegisterSound( "sound/weapons/saber/saberhum1.wav" ) );
				VectorCopy(cg.refdef.vieworg, soundSpot);
			}
			else
			{
				//trap->S_AddLoopingSound( cent->currentState.number, cent->lerpOrigin, vec3_origin,
				//	trap->S_RegisterSound( "sound/weapons/saber/saberhum1.wav" ) );
				VectorCopy(cent->lerpOrigin, soundSpot);
			}

			if (ci->saber[0].model[0]
				&& ci->saber[0].soundLoop
				&& !cent->currentState.saberInFlight)
			{
				int i = 0;
				qboolean hasLen = qfalse;

				while (i < ci->saber[0].numBlades)
				{
					if (ci->saber[0].blade[i].length)
					{
						hasLen = qtrue;
						break;
					}
					i++;
				}

				if (hasLen)
				{
					trap->S_AddLoopingSound( cent->currentState.number, soundSpot, vec3_origin,
						ci->saber[0].soundLoop );
					didFirstSound = qtrue;
				}
			}
			if (ci->saber[1].model[0]
				&& ci->saber[1].soundLoop
					&& (!didFirstSound || ci->saber[0].soundLoop != ci->saber[1].soundLoop))
			{
				int i = 0;
				qboolean hasLen = qfalse;

				while (i < ci->saber[1].numBlades)
				{
					if (ci->saber[1].blade[i].length)
					{
						hasLen = qtrue;
						break;
					}
					i++;
				}

				if (hasLen)
				{
					trap->S_AddLoopingSound( cent->currentState.number, soundSpot, vec3_origin,
						ci->saber[1].soundLoop );
				}
			}
		}

		if (iwantout
			&& !cent->currentState.saberInFlight)
		{
			if (cent->currentState.eFlags & EF_DEAD)
			{
				if (cent->ghoul2
					&& cent->currentState.saberInFlight
					&& g2HasWeapon)
				{ //special case, kill the saber on a freshly dead player if another source says to.
					trap->G2API_RemoveGhoul2Model(&(cent->ghoul2), 1);
					g2HasWeapon = qfalse;
				}
			}
			return;
			//goto endOfCall;
		}

		if (g2HasWeapon
			&& cent->currentState.saberInFlight)
		{ //keep this set, so we don't re-unholster the thing when we get it back, even if it's knocked away.
			cent->saberWasInFlight = qtrue;
		}

		if (cent->currentState.saberInFlight
			&& cent->currentState.saberEntityNum)
		{
			centity_t *saberEnt;

			saberEnt = &cg_entities[cent->currentState.saberEntityNum];

			if (/*!cent->bolt4 &&*/ g2HasWeapon || !cent->bolt3 ||
				saberEnt->serverSaberHitIndex != saberEnt->currentState.modelindex/*|| !cent->saberLength*/)
			{ //saber is in flight, do not have it as a standard weapon model
				qboolean addBolts = qfalse;
				mdxaBone_t boltMat;

				if (g2HasWeapon)
				{
					//ah well, just stick it over the right hand right now.
					trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_rhand, &boltMat, cent->turAngles, cent->lerpOrigin,
						cg.time, cgs.gameModels, cent->modelScale);
					BG_GiveMeVectorFromMatrix(&boltMat, ORIGIN, saberEnt->currentState.pos.trBase);

					trap->G2API_RemoveGhoul2Model(&(cent->ghoul2), 1);
					g2HasWeapon = qfalse;
				}

				//cent->bolt4 = 1;

				saberEnt->currentState.pos.trTime = cg.time;
				saberEnt->currentState.apos.trTime = cg.time;

				VectorCopy(saberEnt->currentState.pos.trBase, saberEnt->lerpOrigin);
				VectorCopy(saberEnt->currentState.apos.trBase, saberEnt->lerpAngles);

				cent->bolt3 = saberEnt->currentState.apos.trBase[0];
				if (!cent->bolt3)
				{
					cent->bolt3 = 1;
				}
				cent->bolt2 = 0;

				saberEnt->currentState.bolt2 = 123;

				if (saberEnt->ghoul2 &&
					saberEnt->serverSaberHitIndex == saberEnt->currentState.modelindex)
				{
					// now set up the gun bolt on it
					addBolts = qtrue;
				}
				else
				{
					const char *saberModel = CG_ConfigString( CS_MODELS+saberEnt->currentState.modelindex );

					saberEnt->serverSaberHitIndex = saberEnt->currentState.modelindex;

					if (saberEnt->ghoul2)
					{ //clean if we already have one (because server changed model string index)
						trap->G2API_CleanGhoul2Models(&(saberEnt->ghoul2));
						saberEnt->ghoul2 = 0;
					}

					if (saberModel && saberModel[0])
					{
						trap->G2API_InitGhoul2Model(&saberEnt->ghoul2, saberModel, 0, 0, 0, 0, 0);
					}
					else if (ci->saber[0].model[0])
					{
						trap->G2API_InitGhoul2Model(&saberEnt->ghoul2, ci->saber[0].model, 0, 0, 0, 0, 0);
					}
					else
					{
						trap->G2API_InitGhoul2Model(&saberEnt->ghoul2, DEFAULT_SABER_MODEL, 0, 0, 0, 0, 0);
					}
					//trap->G2API_DuplicateGhoul2Instance(cent->ghoul2, &saberEnt->ghoul2);

					if (saberEnt->ghoul2)
					{
						addBolts = qtrue;
						//cent->bolt4 = 2;

						VectorCopy(saberEnt->currentState.pos.trBase, saberEnt->lerpOrigin);
						VectorCopy(saberEnt->currentState.apos.trBase, saberEnt->lerpAngles);
						saberEnt->currentState.pos.trTime = cg.time;
						saberEnt->currentState.apos.trTime = cg.time;
					}
				}

				if (addBolts)
				{
					int m = 0;
					int tagBolt;
					char *tagName;

					while (m < ci->saber[0].numBlades)
					{
						tagName = va("*blade%i", m+1);
						tagBolt = trap->G2API_AddBolt(saberEnt->ghoul2, 0, tagName);

						if (tagBolt == -1)
						{
							if (m == 0)
							{ //guess this is an 0ldsk3wl saber
								tagBolt = trap->G2API_AddBolt(saberEnt->ghoul2, 0, "*flash");

								if (tagBolt == -1)
								{
									assert(0);
								}
								break;
							}

							if (tagBolt == -1)
							{
								assert(0);
								break;
							}
						}

						m++;
					}
				}
			}
			/*else if (cent->bolt4 != 2)
			{
				if (saberEnt->ghoul2)
				{
					trap->G2API_AddBolt(saberEnt->ghoul2, 0, "*flash");
					cent->bolt4 = 2;
				}
			}*/

			if (saberEnt && saberEnt->ghoul2 /*&& cent->bolt4 == 2*/)
			{
				vec3_t bladeAngles;
				vec3_t tAng;
				vec3_t efOrg;
				float wv;
				int k = 0;
				int l = 0;
				addspriteArgStruct_t fxSArgs;

				if (!cent->bolt2)
				{
					cent->bolt2 = cg.time;
				}

				if (cent->bolt3 != 90)
				{
					if (cent->bolt3 < 90)
					{
						cent->bolt3 += (cg.time - cent->bolt2)*0.5;

						if (cent->bolt3 > 90)
						{
							cent->bolt3 = 90;
						}
					}
					else if (cent->bolt3 > 90)
					{
						cent->bolt3 -= (cg.time - cent->bolt2)*0.5;

						if (cent->bolt3 < 90)
						{
							cent->bolt3 = 90;
						}
					}
				}

				cent->bolt2 = cg.time;

				saberEnt->currentState.apos.trBase[0] = cent->bolt3;
				saberEnt->lerpAngles[0] = cent->bolt3;

				if (!saberEnt->currentState.saberInFlight && saberEnt->currentState.bolt2 != 123)
				{ //owner is pulling is back
					if ( !(ci->saber[0].saberFlags&SFL_RETURN_DAMAGE)
						|| cent->currentState.saberHolstered )
					{
						vec3_t owndir;

						VectorSubtract(saberEnt->lerpOrigin, cent->lerpOrigin, owndir);
						VectorNormalize(owndir);

						vectoangles(owndir, owndir);

						owndir[0] += 90;

						VectorCopy(owndir, saberEnt->currentState.apos.trBase);
						VectorCopy(owndir, saberEnt->lerpAngles);
						VectorClear(saberEnt->currentState.apos.trDelta);
					}
				}

				//We don't actually want to rely entirely on server updates to render the position of the saber, because we actually know generally where
				//it's going to be before the first position update even gets here, and it needs to start getting rendered the instant the saber model is
				//removed from the player hand. So we'll just render it manually and let normal rendering for the entity be ignored.
				if (!saberEnt->currentState.saberInFlight && saberEnt->currentState.bolt2 != 123)
				{ //tell it that we're a saber and to render the glow around our handle because we're being pulled back
					saberEnt->bolt3 = 999;
				}

				saberEnt->currentState.modelGhoul2 = 1;
				CG_ManualEntityRender(saberEnt);
				saberEnt->bolt3 = 0;
				saberEnt->currentState.modelGhoul2 = 127;

				VectorCopy(saberEnt->lerpAngles, bladeAngles);
				bladeAngles[ROLL] = 0;

				if ( ci->saber[0].numBlades > 1//staff
					&& cent->currentState.saberHolstered == 1 )//extra blades off
				{//only first blade should be on
					BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
					BG_SI_SetDesiredLength(&ci->saber[0], -1, 0);
				}
				else
				{
					BG_SI_SetDesiredLength(&ci->saber[0], -1, -1);
				}
				if ( ci->saber[1].model[0]	//dual sabers
					&& cent->currentState.saberHolstered == 1 )//second one off
				{
					BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);
				}
				else
				{
					BG_SI_SetDesiredLength(&ci->saber[1], -1, -1);
				}

				//while (l < MAX_SABERS)
				//Only want to do for the first saber actually, it's the one in flight.
				while (l < 1)
				{
					if (!ci->saber[l].model[0])
					{
						break;
					}

					k = 0;
					while (k < ci->saber[l].numBlades)
					{
						if ( //cent->currentState.fireflag == SS_STAFF&& //in saberstaff style
							l == 0//first saber
							&& cent->currentState.saberHolstered == 1 //extra blades should be off
							&& k > 0 )//this is an extra blade
						{//extra blades off
							//don't draw them
							CG_AddSaberBlade(cent, saberEnt, NULL, 0, 0, l, k, saberEnt->lerpOrigin, bladeAngles, qtrue, qtrue);
						}
						else
						{
							CG_AddSaberBlade(cent, saberEnt, NULL, 0, 0, l, k, saberEnt->lerpOrigin, bladeAngles, qtrue, qfalse);
						}

						k++;
					}
					if ( ci->saber[l].numBlades > 2 )
					{//add a single glow for the saber based on all the blade colors combined
						CG_DoSaberLight( &ci->saber[l], cent->currentState.clientNum, l );//rgb
					}

					l++;
				}

				//Make the player's hand glow while guiding the saber
				VectorSet( tAng, cent->turAngles[PITCH], cent->turAngles[YAW], cent->turAngles[ROLL] );

				trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_rhand, &boltMatrix, tAng, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale);

				efOrg[0] = boltMatrix.matrix[0][3];
				efOrg[1] = boltMatrix.matrix[1][3];
				efOrg[2] = boltMatrix.matrix[2][3];

				wv = sin( cg.time * 0.003f ) * 0.08f + 0.1f;

				//trap->FX_AddSprite( NULL, efOrg, NULL, NULL, 8.0f, 8.0f, wv, wv, 0.0f, 0.0f, 1.0f, cgs.media.yellowSaberGlowShader, 0x08000000 );
				VectorCopy(efOrg, fxSArgs.origin);
				VectorClear(fxSArgs.vel);
				VectorClear(fxSArgs.accel);
				fxSArgs.scale = 8.0f;
				fxSArgs.dscale = 8.0f;
				fxSArgs.sAlpha = wv;
				fxSArgs.eAlpha = wv;
				fxSArgs.rotation = 0.0f;
				fxSArgs.bounce = 0.0f;
				fxSArgs.life = 1.0f;
				fxSArgs.shader = cgs.media.yellowDroppedSaberShader;
				fxSArgs.flags = 0x08000000;
				trap->FX_AddSprite(&fxSArgs);
			}
		}
		else
		{
			if ( ci->saber[0].numBlades > 1//staff
				&& cent->currentState.saberHolstered == 1 )//extra blades off
			{//only first blade should be on
				BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
				BG_SI_SetDesiredLength(&ci->saber[0], -1, 0);
			}
			else
			{
				BG_SI_SetDesiredLength(&ci->saber[0], -1, -1);
			}
			if ( ci->saber[1].model[0]	//dual sabers
				&& cent->currentState.saberHolstered == 1 )//second one off
			{
				BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);
			}
			else
			{
				BG_SI_SetDesiredLength(&ci->saber[1], -1, -1);
			}
		}

		// NicJK: the hands of a ROTS fighter switch their blades each on its own
		if ( CG_RotsBladeOff( cent, 0 ) )
			BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
		if ( CG_RotsBladeOff( cent, 1 ) )
			BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

		//If the arm the saber is in is broken, turn it off.
		/*
		if (cent->currentState.brokenLimbs & (1 << BROKENLIMB_RARM))
		{
			BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
		}
		*/
		//Leaving right arm on, at least for now.
		if (cent->currentState.brokenLimbs & (1 << BROKENLIMB_LARM))
		{
			BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);
		}

		if (!cent->currentState.saberEntityNum)
		{
			BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
			//BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);
		}
		/*
		else
		{
			BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
			BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);
		}
		*/
		drawPlayerSaber = qtrue;
	}
	else if (cent->currentState.weapon == WP_SABER)
	{
		//cent->saberLength = 0;
		BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
		BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

		drawPlayerSaber = qtrue;
	}
	else
	{
		//cent->saberLength = 0;
		BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
		BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

		BG_SI_SetLength(&ci->saber[0], 0);
		BG_SI_SetLength(&ci->saber[1], 0);
	}

#ifdef _RAG_BOLT_TESTING
	if (cent->currentState.eFlags & EF_RAG)
	{
		CG_TempTestFunction(cent, cent->turAngles);
	}
#endif

	if (cent->currentState.weapon == WP_SABER)
	{
		if ( cgs.gametype == GT_SINGLE_PLAYER && cg_debugAnim.integer == -2 &&
			(cent->currentState.eType == ET_NPC || cent->currentState.number == cg.clientNum) &&
			cg.time / 500 != cg.oldTime / 500 )
		{
			Com_Printf( "CAMPHILT %d actor=%d primary=%s model=%s secondary=%s attached=%d\n",
				cg.time, cent->currentState.number, ci->saber[0].name, ci->saber[0].model,
				ci->saber[1].model[0] ? ci->saber[1].name : "none",
				trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 1 ) );
		}
		// The MP holster state cannot represent a secondary-only blade.
		// Respect scripted per-blade commands while still using the normal
		// extension/retraction, sound, bolt and trail paths.
		if ( cent->currentState.eType == ET_NPC && CG_CampaignCameraOn() &&
			(cent->currentState.time2 & CAMPAIGN_SCRIPT_BLADES) &&
			!(cent->currentState.eFlags & EF_DEAD) && !cent->currentState.saberInFlight )
		{
			for ( int s = 0; s < MAX_SABERS; s++ )
				for ( int b = 0; b < ci->saber[s].numBlades; b++ )
					BG_SI_SetDesiredLength( &ci->saber[s], (cent->currentState.time2 & CAMPAIGN_BLADE_BIT(s,b)) ? -1 : 0, b );
		}
		if ( cgs.gametype == GT_SINGLE_PLAYER && CG_CampaignCameraOn() && CG_CampaignAcademyMap() )
		{
			const qboolean win = BG_SuperBreakWinAnim( cent->currentState.torsoAnim );
			for ( int s = 0; s < MAX_SABERS; s++ )
				CG_CampaignBladeFrame( &ci->saber[s], cg.time, cg.frametime, win );
		}
		else
		{
			BG_SI_SetLengthGradual(&ci->saber[0], cg.time);
			BG_SI_SetLengthGradual(&ci->saber[1], cg.time);
		}
		if ( cg_debugAnim.integer == -2 && CG_CampaignCameraOn() && cent->currentState.eType == ET_NPC )
		{
			static int next[MAX_GENTITIES];
			const int n = cent->currentState.number;
			if ( cg.time >= next[n] || next[n] - cg.time > 250 )
			{
				next[n] = cg.time + 250;
				Com_Printf( "CAMPBLADE %d actor=%d state=%d lengths=%.1f,%.1f,%.1f radius=%.0f\n", cg.time, n,
					cent->currentState.saberHolstered, ci->saber[0].blade[0].length,
					ci->saber[0].blade[1].length, ci->saber[1].blade[0].length, CG_RadiusForCent( cent ) );
			}
		}
	}

	if ( cent->currentState.weapon == WP_SABER && !cent->currentState.saberInFlight )
	{ // NicJK: where an unlit hilt hangs. An own-skeleton player's sabers hang on its belt (SWTOR's sockets: bolts
	  // *holster_r / *holster_l) once they are off and their blades are in; any player's off-hand weapon hangs at
	  // its holsterPlace (lightsabers: hip, WoW weapons: their WoW sheathe place) once it is off - Dual switched to
	  // Fast. In the hand again the moment it is lit. The hilt follows the bolt it is linked to (G2 model link), so
	  // the blade code below and the blade effects find it wherever it is.
		const qboolean ownSkel = CG_OwnSkeletonPlayer( ci->modelName );
		const qboolean thrown = ( drawPlayerSaber && ci->saber[1].model[0] && CG_ExpForce_Thrown( cent->currentState.number ) ) ? qtrue : qfalse;
		int s, b;
		saberAway = ( !thrown && drawPlayerSaber && CG_ExpForce_WeaponAway( cent ) ) ? qtrue : qfalse;
		CG_HiltsInHands( cent, thrown || saberAway ? qfalse : qtrue );
		if ( !thrown && !saberAway ) CGQ_CheckHilt( cent, ci );
		if ( saberAway )
		{ // back in his hands they light up anew
			BG_SI_SetLength( &ci->saber[0], 0 );
			BG_SI_SetLength( &ci->saber[1], 0 );
		}
		g2HasWeapon = trap->G2API_HasGhoul2ModelOnIndex( &(cent->ghoul2), 1 );
		for ( s = 0; s < MAX_SABERS; s++ )
		{
			int holster = -1, link, place = 0, hsrc = 0;
			float wowMatrix[12];
			qboolean off;
			// a melee weapon that is not a lightsaber (a WoW weapon, a bladeless sword) is put away when it is
			// switched off; a lightsaber switched off stays in the hand, as in base JKA - only the off hand's,
			// when a dual wielder switches it off to fight with one saber, goes to the belt (saberHolstered 1)
			const qboolean sword = ( ci->saber[s].wowSheathe > 0 || ( ci->saber[s].saberFlags2 & SFL2_NO_BLADE ) ) ? qtrue : qfalse;

			if ( !ci->saber[s].model[0] || !trap->G2API_HasGhoul2ModelOnIndex( &(cent->ghoul2), s + 1 ) )
			{
				continue;
			}
			if ( !ownSkel && ( s == 1 ? !cg_offhandHolster.integer : ( !cg_saberHolster.integer || !sword ) )
				&& !( ci->saber[s].wowSheathe > 0 && trap->G2API_AddBolt( cent->ghoul2, 0, "*wsheath_26" ) >= 0 ) )
			{ // stock models: the off-hand weapon (cg_offhandHolster), and a main-hand sword (cg_saberHolster; a main-hand
			  // lightsaber always stays in the hand; a model wow.export made wears both WoW weapons at its sheaths)
				CG_SetHolsterMatrix( cent, s, 0, qfalse, NULL );
				continue;
			}
			off = ( ( sword && cent->currentState.saberHolstered == 2 ) || ( s == 1 && cent->currentState.saberHolstered == 1 ) );
			for ( b = 0; off && b < ci->saber[s].numBlades; b++ )
			{
				if ( ci->saber[s].blade[b].length > 0 )
				{
					off = qfalse;
				}
			}
			hsrc = 0;
			if ( off )
			{ // a holsters.cfg line for this model (and saber) says where (precedence 1-2)
				const cgHolsterCfg_t *hc = CG_HolsterConfig( cent, ci, s, &hsrc );
				if ( hc && ( holster = trap->G2API_AddBolt( cent->ghoul2, 0, hc->tag ) ) >= 0 )
				{
					memcpy( wowMatrix, hc->m, sizeof( wowMatrix ) );
					place = CG_HOLSTER_CFG;
				}
				else
				{
					if ( hc && cg_poseDebug.integer == 8 )
						Com_Printf( S_COLOR_YELLOW "holster: model %s has no tag %s (holsters.cfg) - the weapon's default is used\n", ci->modelName, hc->tag );
					holster = -1;
					hsrc = 0;
				}
			}
			if ( holster < 0 && off && ci->saber[s].wowSheathe > 0 )
			{ // a WoW weapon: at the sheath attachment of its sheathe type and hand, as WoW wears it - an own-skeleton
			  // model's own tag, a stock model's game bone with that frame (the root override, after the weapon's
			  // own grip is undone)
				const int point = CG_WowSheathPoint( ci->saber[s].wowSheathe, s );
				holster = trap->G2API_AddBolt( cent->ghoul2, 0, va( "*wsheath_%d", point ) );
				if ( holster < 0 && !ownSkel && ( s == 1 ? cg_offhandHolster.integer : cg_saberHolster.integer ) )
				{
					const cgWowSheath_t *sheath = CG_StockWowSheath( point );
					if ( sheath && ( holster = trap->G2API_AddBolt( cent->ghoul2, 0, sheath->bone ) ) >= 0 )
					{
						static const float identity[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
						const float *u = ci->saber[s].wowHasUnGrip ? ci->saber[s].wowUnGrip : identity;
						int r, c;
						for ( r = 0; r < 3; r++ )
						{
							for ( c = 0; c < 4; c++ )
							{
								wowMatrix[r * 4 + c] = sheath->m[r * 4] * u[c] + sheath->m[r * 4 + 1] * u[4 + c] + sheath->m[r * 4 + 2] * u[8 + c]
									+ ( c == 3 ? sheath->m[r * 4 + 3] : 0.0f );
							}
						}
						place = CG_HOLSTER_WOW;
					}
				}
			}
			if ( ownSkel && holster < 0 )
			{
				holster = trap->G2API_AddBolt( cent->ghoul2, 0, s ? "*holster_l" : "*holster_r" );
			}
			if ( off && holster < 0 && !ownSkel && ( s == 1 ? cg_offhandHolster.integer : cg_saberHolster.integer )
				&& ( s == 1 || ci->saber[s].wowSheathe <= 0 ) )
			{ // a lightsaber off on the game's skeleton - kept apart from the WoW sheaths above: a model with its own belt
			  // tags (the Durasteel Studio's SWTOR characters on the game's skeleton: SWTOR's belt sockets, as on their
			  // SWTOR-skeleton versions) hangs it there as it is; any other on its hips as single player does - the main
			  // hand's on the right (*hip_r), the off hand's on the left (*hip_l)
				if ( ci->saber[s].wowSheathe <= 0 && !( ci->saber[s].saberFlags2 & SFL2_NO_BLADE ) )
				{
					holster = trap->G2API_AddBolt( cent->ghoul2, 0, s ? "*holster_l" : "*holster_r" );
				}
				if ( holster < 0 )
				{
					place = CG_SaberHolsterPlace( &ci->saber[s] );
					if ( place )
					{
						holster = trap->G2API_AddBolt( cent->ghoul2, 0, place == SABER_HOLSTER_BACK ? "*back" : ( s ? "*hip_l" : "*hip_r" ) );
						if ( holster < 0 )
						{
							place = 0;
						}
						else if ( place != SABER_HOLSTER_BACK && !s )
						{
							place = CG_HOLSTER_RHIP;
						}
					}
				}
			}
			link = ( off && holster >= 0 ) ? holster : ( ( ci->saber[s].saberFlags & SFL_BOLT_TO_WRIST ) ? 3 + s : s );
			if ( cg_poseDebug.integer == 8 )
			{	// (tests: each change of where a saber hangs)
				static int lastLink[MAX_GENTITIES][MAX_SABERS];
				if ( lastLink[cent->currentState.number][s] != link + 1 )
				{ // (once per change: model, saber, why it hangs or stays, where, from which setting)
					lastLink[cent->currentState.number][s] = link + 1;
					Com_Printf( "holster: ent %d %s %s hand %s: %s%s (bolt %d, %s; holstered %d, blade %.1f) t %d\n",
						cent->currentState.number, ci->modelName, s ? "off" : "main", ci->saber[s].name,
						( off && holster >= 0 ) ? ( sword ? "a sword switched off - put away" : "the off hand in Fast stance - on the belt" )
							: ( sword ? "in the hand (drawn)" : "in the hand (a lightsaber switched off stays in the hand)" ),
						( off && holster < 0 ) ? " - NO TAG FOR IT, stays in the hand" : "",
						holster, ( off && holster >= 0 ) ? CG_HolsterSourceName( hsrc, place ) : "-",
						cent->currentState.saberHolstered, ci->saber[s].blade[0].length, cg.time );
				}
			}
			trap->G2API_SetBoltInfo( cent->ghoul2, s + 1, link );
			CG_SetHolsterMatrix( cent, s, ( off && holster >= 0 ) ? place : 0,
				( ci->saber[s].wowSheathe > 0 || ( ci->saber[s].saberFlags2 & SFL2_NO_BLADE ) ), wowMatrix );
		}
	}

	if ( cgs.gametype == GT_SINGLE_PLAYER )
		CG_CampaignHandModel( cent );
	CG_DrawWeaponSwitchHolsters( cent, ci, &legs, saberAway );

	if (drawPlayerSaber && !saberAway && !CG_DrawThrownSabers( cent, ci, &legs ))
	{
		centity_t *saberEnt;
		int k = 0;
		int l = 0;

		if (!cent->currentState.saberEntityNum)
		{
			l = 1; //The "primary" saber is missing or in flight or something, so only try to draw in the second one
		}
		else if (!cent->currentState.saberInFlight)
		{
			saberEnt = &cg_entities[cent->currentState.saberEntityNum];

			if (/*cent->bolt4 && */!g2HasWeapon)
			{
				trap->G2API_CopySpecificGhoul2Model(CG_G2WeaponInstance(cent, WP_SABER), 0, cent->ghoul2, 1);

				if (saberEnt && saberEnt->ghoul2)
				{
					trap->G2API_CleanGhoul2Models(&(saberEnt->ghoul2));
				}

				saberEnt->currentState.modelindex = 0;
				saberEnt->ghoul2 = NULL;
				VectorClear(saberEnt->currentState.pos.trBase);
			}

			cent->bolt3 = 0;
			cent->bolt2 = 0;
		}
		else
		{
			l = 1; //The "primary" saber is missing or in flight or something, so only try to draw in the second one
		}

		while (l < MAX_SABERS)
		{
			k = 0;

			if (!ci->saber[l].model[0])
			{
				break;
			}

			if (cent->currentState.eFlags2&EF2_HELD_BY_MONSTER)
			{
				//vectoangles(legs.axis[0], rootAngles);
#if 0
				if ( cent->currentState.hasLookTarget )//NOTE: lookTarget is an entity number, so this presumes that client 0 is NOT a Rancor...
				{
					centity_t	*rancor = &cg_entities[cent->currentState.lookTarget];
					if ( rancor && rancor->ghoul2 )
					{
						BG_AttachToRancor( rancor->ghoul2, //ghoul2 info
							rancor->lerpAngles[YAW],
							rancor->lerpOrigin,
							cg.time,
							cgs.gameModels,
							rancor->modelScale,
							(rancor->currentState.eFlags2&EF2_GENERIC_NPC_FLAG),
							legs.origin,
							rootAngles,
							NULL );
					}
				}
#else
				vectoangles(legs.axis[0], rootAngles);
#endif
			}

			while (k < ci->saber[l].numBlades)
			{
				if ( //cent->currentState.fireflag == SS_STAFF&& //in saberstaff style
					cent->currentState.saberHolstered == 1 //extra blades should be off
					&& k > 0 //this is an extra blade
					&& ci->saber[l].blade[k].length <= 0 )//it's completely off
				{//extra blades off
					//don't draw them
					CG_AddSaberBlade( cent, cent, NULL, 0, 0, l, k, legs.origin, rootAngles, qfalse, qtrue);
				}
				else if ( ci->saber[1].model[0]//we have a second saber
					&& cent->currentState.saberHolstered == 1 //it should be off
					&& l > 0//and this is the second one
					&& ci->saber[l].blade[k].length <= 0 )//it's completely off
				{//second saber is turned off and this blade is done with turning off
					CG_AddSaberBlade( cent, cent, NULL, 0, 0, l, k, legs.origin, rootAngles, qfalse, qtrue);
				}
				else
				{
					CG_AddSaberBlade( cent, cent, NULL, 0, 0, l, k, legs.origin, rootAngles, qfalse, qfalse);
				}

				k++;
			}
			if ( ci->saber[l].numBlades > 2 )
			{//add a single glow for the saber based on all the blade colors combined
				CG_DoSaberLight( &ci->saber[l], cent->currentState.clientNum, l );//rgb
			}

			l++;
		}
	}

	if (cent->currentState.saberInFlight && !cent->currentState.saberEntityNum)
	{ //reset the length if the saber is knocked away
		BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
		BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

		if (g2HasWeapon)
		{ //and remember to kill the bolton model in case we didn't get a thrown saber update first
			trap->G2API_RemoveGhoul2Model(&(cent->ghoul2), 1);
			g2HasWeapon = qfalse;
		}
		cent->bolt3 = 0;
		cent->bolt2 = 0;
	}

	if (cent->currentState.eFlags & EF_DEAD)
	{
		if (cent->ghoul2 && cent->currentState.saberInFlight && g2HasWeapon)
		{ //special case, kill the saber on a freshly dead player if another source says to.
			trap->G2API_RemoveGhoul2Model(&(cent->ghoul2), 1);
			g2HasWeapon = qfalse;
		}
	}

	if (iwantout)
	{
		return;
		//goto endOfCall;
	}

	if ((cg.snap->ps.fd.forcePowersActive & (1 << FP_SEE)) && cg.snap->ps.clientNum != cent->currentState.number)
	{
		legs.shaderRGBA[0] = 255;
		legs.shaderRGBA[1] = 255;
		legs.shaderRGBA[2] = 0;
		legs.renderfx |= RF_MINLIGHT;
	}
	
//JAPRO - Clientside - Brightskins - Start
	if (cg_stylePlayer.integer & JAPRO_STYLE_FULLBRIGHT)
	{
		if (cgs.jaPROEngine) {
			legs.renderfx |= RF_FULLBRIGHT;
		}
		else {
			legs.shaderRGBA[0] = 255;
			legs.shaderRGBA[1] = 255;
			legs.shaderRGBA[2] = 255;
			legs.renderfx |= RF_RGB_TINT;
		}
	}
	
	if (cgs.jaPROEngine && !(cg_stylePlayer.integer & JAPRO_STYLE_PLAYERLOD) && (cg.snap->ps.clientNum == cent->currentState.number)) {
		legs.renderfx |= RF_NOLOD;
	}
//JAPRO - Clientside - Brightskins - End

	if (cg.snap->ps.duelInProgress)
	{ //I guess go ahead and glow your own client too in a duel
		if (cent->currentState.number != cg.snap->ps.duelIndex &&
			cent->currentState.number != cg.snap->ps.clientNum)
		{ //everyone not involved in the duel is drawn very dark
			legs.shaderRGBA[0] /= 5.0f;
			legs.shaderRGBA[1] /= 5.0f;
			legs.shaderRGBA[2] /= 5.0f;
			legs.renderfx |= RF_RGB_TINT;
		}
		else {
			if (cgs.jaPROEngine && !(cg_stylePlayer.integer & JAPRO_STYLE_PLAYERLOD))
				legs.renderfx |= RF_NOLOD;

			if (cg_stylePlayer.integer & JAPRO_STYLE_SHELL)
			{ //adjust the glow by how far away you are from your dueling partner
				centity_t *duelEnt;

				duelEnt = &cg_entities[cg.snap->ps.duelIndex];

				if (duelEnt)
				{
					vec3_t vecSub;
					float subLen = 0;

					VectorSubtract(duelEnt->lerpOrigin, cg.snap->ps.origin, vecSub);
					subLen = VectorLength(vecSub);

					if (subLen < 1)
					{
						subLen = 1;
					}

					if (subLen > 1024)
					{
						subLen = 1024;
					}

					{
						unsigned char savRGBA[3];
						savRGBA[0] = legs.shaderRGBA[0];
						savRGBA[1] = legs.shaderRGBA[1];
						savRGBA[2] = legs.shaderRGBA[2];
						legs.shaderRGBA[0] = Q_max(255 - subLen / 4, 1);
						legs.shaderRGBA[1] = Q_max(255 - subLen / 4, 1);
						legs.shaderRGBA[2] = Q_max(255 - subLen / 4, 1);

						legs.renderfx &= ~RF_RGB_TINT;
						legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
						legs.customShader = cgs.media.forceShell;

						if (cgs.jaPROEngine && !(cg_stylePlayer.integer & JAPRO_STYLE_PLAYERLOD)) //high shell lod?
							legs.renderfx |= RF_NOLOD;

						trap->R_AddRefEntityToScene(&legs);	//draw the shell

						legs.customShader = 0;	//reset to player model
						if (cgs.serverMod >= SVMOD_JAPLUS) { // don't dim color
							legs.shaderRGBA[0] = savRGBA[0];
							legs.shaderRGBA[1] = savRGBA[1];
							legs.shaderRGBA[2] = savRGBA[2];
						}
						else {
							legs.shaderRGBA[0] = Q_max(savRGBA[0] - subLen / 8, 1);
							legs.shaderRGBA[1] = Q_max(savRGBA[1] - subLen / 8, 1);
							legs.shaderRGBA[2] = Q_max(savRGBA[2] - subLen / 8, 1);
						}

						if (subLen <= 1024) {
							if (cg_stylePlayer.integer & JAPRO_STYLE_SHELL)
								legs.renderfx |= (cgs.jaPROEngine ? RF_FULLBRIGHT : RF_RGB_TINT);
						}
					}
				}
			}
		}
	}
	else
	{
		if (cent->currentState.bolt1 == 1
			&& !(cent->currentState.eFlags & EF_DEAD) && cent->currentState.number != cg.snap->ps.clientNum
			&& (!cg.snap->ps.duelInProgress || cg.snap->ps.duelIndex != cent->currentState.number)
			&& !(cg_stylePlayer.integer & JAPRO_STYLE_VFXDUELERS))
		{
			legs.shaderRGBA[0] = 50;
			legs.shaderRGBA[1] = 50;
			legs.shaderRGBA[2] = 50;
			legs.renderfx |= RF_RGB_TINT;
		}
	}

	if (cent->currentState.eFlags & EF_DISINTEGRATION)
	{
		if (!cent->dustTrailTime)
		{
			cent->dustTrailTime = cg.time;
			cent->miscTime = legs.frame;
		}

		if ((cg.time - cent->dustTrailTime) > 1500)
		{ //avoid rendering the entity after disintegration has finished anyway
			//goto endOfCall;
			return;
		}

		trap->G2API_SetBoneAnim(legs.ghoul2, 0, "model_root", cent->miscTime, cent->miscTime, BONE_ANIM_OVERRIDE_FREEZE, 1.0f, cg.time, cent->miscTime, -1);

		if (!cent->noLumbar)
		{
			trap->G2API_SetBoneAnim(legs.ghoul2, 0, "lower_lumbar", cent->miscTime, cent->miscTime, BONE_ANIM_OVERRIDE_FREEZE, 1.0f, cg.time, cent->miscTime, -1);

			if (cent->localAnimIndex <= 1)
			{
				trap->G2API_SetBoneAnim(legs.ghoul2, 0, "Motion", cent->miscTime, cent->miscTime, BONE_ANIM_OVERRIDE_FREEZE, 1.0f, cg.time, cent->miscTime, -1);
			}
		}

		CG_Disintegration(cent, &legs);

		//goto endOfCall;
		return;
	}
	else
	{
		cent->dustTrailTime = 0;
		cent->miscTime = 0;
	}

	if (cent->currentState.powerups & (1 << PW_CLOAKED))
	{
		if (!cent->cloaked)
		{
			cent->cloaked = qtrue;
			cent->uncloaking = cg.time + 2000;
		}
	}
	else if (cent->cloaked)
	{
		cent->cloaked = qfalse;
		cent->uncloaking = cg.time + 2000;
	}

	if (cent->uncloaking > cg.time)
	{//in the middle of cloaking
		if ((cg.snap->ps.fd.forcePowersActive & (1 << FP_SEE))
			&& cg.snap->ps.clientNum != cent->currentState.number)
		{//just draw him
			trap->R_AddRefEntityToScene( &legs );
		}
		else
		{
			float perc = (float)(cent->uncloaking - cg.time) / 2000.0f;
			if (( cent->currentState.powerups & ( 1 << PW_CLOAKED )))
			{//actually cloaking, so reverse it
				perc = 1.0f - perc;
			}

			if ( perc >= 0.0f && perc <= 1.0f )
			{
				legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
				legs.renderfx |= RF_RGB_TINT;
				legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = 255.0f * perc;
				legs.shaderRGBA[3] = 0;
				legs.customShader = cgs.media.cloakedShader;
				trap->R_AddRefEntityToScene( &legs );

				legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = 255;
				legs.shaderRGBA[3] = 255 * (1.0f - perc); // let model alpha in
				legs.customShader = 0; // use regular skin
				legs.renderfx &= ~RF_RGB_TINT;
				legs.renderfx |= RF_FORCE_ENT_ALPHA;
				trap->R_AddRefEntityToScene( &legs );
			}
		}
	}
	else if (( cent->currentState.powerups & ( 1 << PW_CLOAKED )))
	{//fully cloaked
		if ((cg.snap->ps.fd.forcePowersActive & (1 << FP_SEE))
			&& cg.snap->ps.clientNum != cent->currentState.number)
		{//just draw him
			trap->R_AddRefEntityToScene( &legs );
		}
		else
		{
			if (cg.renderingThirdPerson || cent->currentState.number != cg.predictedPlayerState.clientNum)
			{
				/*
				legs.renderfx = 0;//&= ~(RF_RGB_TINT|RF_ALPHA_FADE);
				legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = legs.shaderRGBA[3] = 255;
				legs.customShader = cgs.media.cloakedShader;

				legs.nonNormalizedAxes = qtrue;

				legs.modelScale[0] = 1.02f;
				legs.modelScale[1] = 1.02f;
				legs.modelScale[2] = 1.02f;
				VectorScale( legs.axis[0], legs.modelScale[0], legs.axis[0] );
				VectorScale( legs.axis[1], legs.modelScale[1], legs.axis[1] );
				VectorScale( legs.axis[2], legs.modelScale[2], legs.axis[2] );

				ScaleModelAxis(&legs);

				trap->R_AddRefEntityToScene( &legs );

				legs.modelScale[0] = 0.98f;
				legs.modelScale[1] = 0.98f;
				legs.modelScale[2] = 0.98f;
				VectorScale( legs.axis[0], legs.modelScale[0], legs.axis[0] );
				VectorScale( legs.axis[1], legs.modelScale[1], legs.axis[1] );
				VectorScale( legs.axis[2], legs.modelScale[2], legs.axis[2] );

				ScaleModelAxis(&legs);
				*/

				if (cg_shadows.integer != 2 && cgs.glconfig.stencilBits >= 4 && cg_renderToTextureFX.integer)
				{
					trap->R_SetRefractionProperties(1.0f, 0.0f, qfalse, qfalse); //don't need to do this every frame.. but..
					legs.customShader = 2; //crazy "refractive" shader
					trap->R_AddRefEntityToScene( &legs );
					legs.customShader = 0;
				}
				else
				{ //stencil buffer's in use, sorry
					legs.renderfx = 0;//&= ~(RF_RGB_TINT|RF_ALPHA_FADE);
					legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = legs.shaderRGBA[3] = 255;
					legs.customShader = cgs.media.cloakedShader;
					trap->R_AddRefEntityToScene( &legs );
					legs.customShader = 0;
				}
			}
		}
	}

	{
		qboolean stylePlayer1 = qfalse;
		qboolean stylePlayer2 = qfalse;
		qboolean drawPlayer = qtrue;
		if (cent->currentState.number != cg.snap->ps.clientNum && ((cg.predictedPlayerState.clientNum != cent->currentState.owner) || (cent->currentState.eType != ET_NPC || cent->currentState.NPC_class != CLASS_VEHICLE))) { //Never change our own appeareance
			if (cg.snap->ps.duelInProgress) { //We are dueling
											  //Uhh.. dont draw anyone differently since they are invis i guess and us/opponent look normal
			}
			else if (cgs.serverMod == SVMOD_JAPRO && cg.predictedPlayerState.stats[STAT_RACEMODE] && cg.predictedPlayerState.stats[STAT_MOVEMENTSTYLE] != MV_COOP_JKA) {// We are racing
				if ((!cent->currentState.bolt1 && !(cg_stylePlayer.integer & JAPRO_STYLE_NONRACERVFXDISABLE)) //they're in FFA or they're another racer
				|| !(cg_stylePlayer.integer & JAPRO_STYLE_RACERVFXDISABLE))
				{
					stylePlayer1 = qtrue;
					stylePlayer2 = qfalse;
					drawPlayer = qfalse;
				}
			}
			else { //We are in ffa
				if (cent->currentState.bolt1 == 1 && (cg_stylePlayer.integer & JAPRO_STYLE_VFXDUELERS)) { //They are dueling
					stylePlayer1 = qfalse;
					stylePlayer2 = qtrue;
					drawPlayer = qfalse;
				}
				else if (cgs.serverMod == SVMOD_JAPRO && cent->currentState.bolt1 == 2 && !(cg_stylePlayer.integer & JAPRO_STYLE_RACERVFXDISABLE)) { //They are racing
					stylePlayer1 = qtrue;
					stylePlayer2 = qfalse;
					drawPlayer = qfalse;
				}
			}
		}

		if (!(cent->currentState.powerups & (1 << PW_CLOAKED)) && (stylePlayer1 || stylePlayer2 || drawPlayer)) {
			if (stylePlayer1) {
				legs.renderfx &= ~RF_RGB_TINT;
				legs.shaderRGBA[3] = 50;
				legs.customShader = cgs.media.raceShader;
			}

			if (stylePlayer2) {
				legs.renderfx &= ~RF_RGB_TINT;
				legs.shaderRGBA[3] = 100;
				legs.customShader = cgs.media.duelShader;
			}

			if (drawPlayer)
				CG_CheckThirdPersonAlpha( cent, &legs );

			if (drawPlayer && CG_JAPlusInOtherDimension( cent ))
			{//JA+'s show players in the other alternate dimension as ghosts
				legs.renderfx |= RF_FORCE_ENT_ALPHA;
				legs.shaderRGBA[3] = Com_Clampi( 1, 255, cp_altDimAlpha.integer );
			}

			if ( cent->currentState.eFlags & EF_ROTS_COMBAT )
			{	// NicJK: the second pair of arms and sabers of General Grievous, weapons that are put away
				CG_RotsArms( cent, &legs, rootAngles );
			}

			trap->R_AddRefEntityToScene(&legs);
		}
	}

	//[Kameleon] - Nerevar's Santa Hat.
	//Cosmetics
	if (!(cg_stylePlayer.integer & JAPRO_STYLE_HIDECOSMETICS))
	{
		cosmeticItem_t *hat = cg_forceCosmetics.integer ? cgs.clientinfo[cg.clientNum].hat : ci->hat;
		cosmeticItem_t *cape = cg_forceCosmetics.integer ? cgs.clientinfo[cg.clientNum].cape : ci->cape;

		if ((cg_stylePlayer.integer & JAPRO_STYLE_SEASONALCOSMETICS))
		{
			qtime_t time = { 0 };
			trap->RealTime(&time);
			//the months follow array indexing (0 = january, 11 = december)
			if ((time.tm_mon == 10 && time.tm_mday > 21) || time.tm_mon == 11 || (time.tm_mon == 0 && time.tm_mday < 8)) { //Christmas
				if (!ci->cosmetics) ci->cosmetics |= JAPRO_COSMETIC_SANTAHAT;
				if (!hat) hat = CG_CosmeticForName("santahat", localCosmetics.hats, localCosmetics.totalHats);
			}
			else if (time.tm_mon == 9 && time.tm_mday == 31) { //Halloween
				if (!ci->cosmetics) ci->cosmetics |= JAPRO_COSMETIC_PUMKIN;
				if (!hat) hat = CG_CosmeticForName("pumpkin", localCosmetics.hats, localCosmetics.totalHats);
			}
		}

		if (cgs.serverMod == SVMOD_JAPRO)
		{
			if (ci->cosmetics & JAPRO_COSMETIC_SANTAHAT) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.santaHat, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_PUMKIN) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.pumpkin, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_CAP) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.cap, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_FEDORA) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.fedora, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_CRINGE) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.kringekap, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_SOMBRERO) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.sombrero, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_TOPHAT) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.tophat, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_GRADCAP) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.gradcap, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_FEDORA2) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.fedora2, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_FEDORA3) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.fedora3, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_FEDORA4) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.fedora4, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_HEADCRAB) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.headcrab, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_HORNS) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.horns, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_METALHELM) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.metalhelm, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_AFRO) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.afro, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_BUCKET) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.bucket, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_CROWN) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.crown, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_MARIO) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.mario, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_PREDATOR) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.predator, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_SAIYAN) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.saiyan, legs, 0);
			}
			if (ci->cosmetics & JAPRO_COSMETIC_MASK) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.mask, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_BEARD) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.beard, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_PLAGUEMASK) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.plaguemask, legs, 0);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_GLASSES) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.glasses, legs, 0);
			}
			//Can be combined
			if (ci->cosmetics & JAPRO_COSMETIC_GOOSE) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.goose, legs, 1);
			}
			if (ci->cosmetics & JAPRO_COSMETIC_VADERCAPE) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.vadercape, legs, 1);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_YODACAPE) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.yodacape, legs, 1);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_AK47) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.ak47, legs, 1);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_CROWBAR) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.crowbar, legs, 1);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_ROYALCAPE) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.royalcape, legs, 1);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_GROGUCAPE) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.grogucape, legs, 2);
			}
			else if (ci->cosmetics & JAPRO_COSMETIC_RPG) {
				CG_DrawCosmeticOnPlayer(cent, cg.time, cgs.gameModels, cgs.media.cosmetics.rpg, legs, 1);
			}
		}
		else
		{
			CG_DrawCosmeticOnPlayer2(cent, cg.time, cgs.gameModels, hat, legs, 0);
			CG_DrawCosmeticOnPlayer2(cent, cg.time, cgs.gameModels, cape, legs, 1);
		}
	}
	//[/Kameleon]

	//cent->frame_minus2 = cent->frame_minus1;
	VectorCopy(cent->frame_minus1, cent->frame_minus2);

	if (cent->frame_minus1_refreshed)
		cent->frame_minus2_refreshed = 1;
#if STRAFETRAILS
	VectorCopy( cent->frame_minus1, cent->frame_minus2 );
	if ( cent->frame_minus1_refreshed2 )
		cent->frame_minus2_refreshed2 = 1;
	cent->frame_minus1_refreshed2 = 1;
#endif

	//cent->frame_minus1 = legs;
	VectorCopy(legs.origin, cent->frame_minus1);

	cent->frame_minus1_refreshed = 1;

	if (!cent->frame_hold_refreshed && (cent->currentState.powerups & (1 << PW_SPEEDBURST)))
	{
		cent->frame_hold_time = cg.time + 254;
	}

	if (cent->frame_hold_time >= cg.time)
	{
		refEntity_t reframe_hold;

		if (!cent->frame_hold_refreshed)
		{ //We're taking the ghoul2 instance from the original refent and duplicating it onto our refent alias so that we can then freeze the frame and fade it for the effect
			if (cent->frame_hold && trap->G2_HaveWeGhoul2Models(cent->frame_hold) &&
				cent->frame_hold != cent->ghoul2)
			{
				trap->G2API_CleanGhoul2Models(&(cent->frame_hold));
			}
			reframe_hold = legs;
			cent->frame_hold_refreshed = 1;
			reframe_hold.ghoul2 = NULL;

			trap->G2API_DuplicateGhoul2Instance(cent->ghoul2, &cent->frame_hold);

			//Set the animation to the current frame and freeze on end
			//trap->G2API_SetBoneAnim(cent->frame_hold.ghoul2, 0, "model_root", cent->frame_hold.frame, cent->frame_hold.frame, BONE_ANIM_OVERRIDE_FREEZE, 1.0f, cg.time, cent->frame_hold.frame, -1);
			trap->G2API_SetBoneAnim(cent->frame_hold, 0, "model_root", legs.frame, legs.frame, 0, 1.0f, cg.time, legs.frame, -1);
		}
		else
		{
			reframe_hold = legs;
			reframe_hold.ghoul2 = cent->frame_hold;
		}

		reframe_hold.renderfx |= RF_FORCE_ENT_ALPHA;
		reframe_hold.shaderRGBA[3] = (cent->frame_hold_time - cg.time);
		if (reframe_hold.shaderRGBA[3] > 254)
		{
			reframe_hold.shaderRGBA[3] = 254;
		}
		if (reframe_hold.shaderRGBA[3] < 1)
		{
			reframe_hold.shaderRGBA[3] = 1;
		}

		reframe_hold.ghoul2 = cent->frame_hold;
		trap->R_AddRefEntityToScene(&reframe_hold);
	}
	else
	{
		cent->frame_hold_refreshed = 0;
	}

	//
	// add the gun / barrel / flash
	//
	if (cent->currentState.weapon != WP_EMPLACED_GUN)
	{
		CG_AddPlayerWeapon( &legs, NULL, cent, ci->team, rootAngles, qtrue );
	}
	// add powerups floating behind the player
	CG_PlayerPowerups( cent, &legs );

	if ((cent->currentState.forcePowersActive & (1 << FP_RAGE)) &&
		(cg.renderingThirdPerson || cent->currentState.number != cg.snap->ps.clientNum))
	{
		//legs.customShader = cgs.media.rageShader;
		legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
		legs.renderfx &= ~RF_MINLIGHT;

		legs.renderfx |= RF_RGB_TINT;
		legs.shaderRGBA[0] = 255;
		legs.shaderRGBA[1] = legs.shaderRGBA[2] = 0;
		legs.shaderRGBA[3] = 255;

		if ( rand() & 1 )
		{
			legs.customShader = cgs.media.electricBodyShader;
		}
		else
		{
			legs.customShader = cgs.media.electricBody2Shader;
		}

		trap->R_AddRefEntityToScene(&legs);
	}

//Old effects
//JAPRO - Clientside - Draw Duelers/Racers Style - Start
	if (cent->currentState.number != cg.snap->ps.clientNum && ((cg.predictedPlayerState.clientNum != cent->currentState.owner) || (cent->currentState.eType != ET_NPC || cent->currentState.NPC_class != CLASS_VEHICLE))) { //Never change our own appeareance
		if (cg.snap->ps.duelInProgress) { //We are dueling
			//Uhh.. dont draw anyone differently since they are invis i guess and us/opponent look normal
		}
		else { //We are in ffa
			if (!(cg_stylePlayer.integer & JAPRO_STYLE_VFXDUELERS) && cent->currentState.bolt1 == 1) { //They are dueling and we want base duel visuals (default)
					legs.shaderRGBA[0] = 100;
					legs.shaderRGBA[1] = 100;
					legs.shaderRGBA[2] = 255;

					legs.renderfx &= ~RF_RGB_TINT;
					legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
					legs.customShader = cgs.media.forceSightBubble;

					trap->R_AddRefEntityToScene( &legs );
			}
		}
	}
//JAPRO - Clientside - Draw Duelers/Racers Style - End

	if ( CG_VehicleShouldDrawShields( cent ) //vehicle
		|| (checkDroidShields && CG_VehicleShouldDrawShields( &cg_entities[cent->currentState.m_iVehicleNum] )) )//droid in vehicle
	{//Vehicles have form-fitting shields
		Vehicle_t *pVeh = cent->m_pVehicle;
		if ( checkDroidShields )
		{
			pVeh = cg_entities[cent->currentState.m_iVehicleNum].m_pVehicle;
		}
		legs.shaderRGBA[0] = 255;
		legs.shaderRGBA[1] = 255;
		legs.shaderRGBA[2] = 255;
		legs.shaderRGBA[3] = 10.0f+(sin((float)(cg.time/4))*128.0f);//112.0 * ((cent->damageTime - cg.time) / MIN_SHIELD_TIME) + Q_flrand(0.0f, 1.0f)*16;

		legs.renderfx &= ~RF_RGB_TINT;
		legs.renderfx &= ~RF_FORCE_ENT_ALPHA;

		if ( pVeh
			&& pVeh->m_pVehicleInfo
			&& pVeh->m_pVehicleInfo->shieldShaderHandle )
		{//use the vehicle-specific shader
			legs.customShader = pVeh->m_pVehicleInfo->shieldShaderHandle;
		}
		else
		{
			legs.customShader = cgs.media.playerShieldDamage;
		}

		trap->R_AddRefEntityToScene( &legs );
	}
	if ( cgs.gametype == GT_SINGLE_PLAYER )
		CG_CampaignHeal( cent );

	//For now, these two are using the old shield shader. This is just so that you
	//can tell it apart from the JM/duel shaders, but it's still very obvious.
	if (cent->currentState.forcePowersActive & (1 << FP_PROTECT))
	{ //aborb is represented by green..
		refEntity_t prot;

		memcpy(&prot, &legs, sizeof(prot));

		prot.shaderRGBA[0] = 0;
		prot.shaderRGBA[1] = 128;
		prot.shaderRGBA[2] = 0;
		prot.shaderRGBA[3] = 254;

		prot.renderfx &= ~RF_RGB_TINT;
		prot.renderfx &= ~RF_FORCE_ENT_ALPHA;
		prot.customShader = cgs.media.protectShader;

		/*
		if (!prot.modelScale[0] && !prot.modelScale[1] && !prot.modelScale[2])
		{
			prot.modelScale[0] = prot.modelScale[1] = prot.modelScale[2] = 1.0f;
		}
		VectorScale(prot.modelScale, 1.1f, prot.modelScale);
		prot.origin[2] -= 2.0f;
		ScaleModelAxis(&prot);
		*/

		trap->R_AddRefEntityToScene( &prot );
	}
	CG_RotsShell( cent, &legs );	// NicJK: Force defence and the gun of a ROTS fighter
	//if (cent->currentState.forcePowersActive & (1 << FP_ABSORB))
	//Showing only when the power has been active (absorbed something) recently now, instead of always.
	//AND
	//always show if it is you with the absorb on
	if (((cgs.jk2_102sabersystem || (cg_alwaysShowAbsorb.integer && cgs.serverMod != SVMOD_BASEENHANCED)) && cent->currentState.forcePowersActive & (1<<FP_ABSORB)) || // JK2 1.02 draws it whenever absorb is on (mv cg_players.c:7550)
		(cent->teamPowerEffectTime > cg.time && cent->teamPowerType == 3))
	{ //aborb is represented by blue..
		legs.shaderRGBA[0] = 0;
		legs.shaderRGBA[1] = 0;
		legs.shaderRGBA[2] = 255;
		legs.shaderRGBA[3] = 254;

		legs.renderfx &= ~RF_RGB_TINT;
		legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
		legs.customShader = cgs.media.playerShieldDamage;

		trap->R_AddRefEntityToScene( &legs );
	}

	if (cent->currentState.isJediMaster && cg.snap->ps.clientNum != cent->currentState.number)
	{
		legs.shaderRGBA[0] = 100;
		legs.shaderRGBA[1] = 100;
		legs.shaderRGBA[2] = 255;

		legs.renderfx &= ~RF_RGB_TINT;
		legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
		legs.renderfx |= RF_NODEPTH;
		legs.customShader = cgs.media.forceShell;

		trap->R_AddRefEntityToScene( &legs );

		legs.renderfx &= ~RF_NODEPTH;
	}

	if ((cg.snap->ps.fd.forcePowersActive & (1 << FP_SEE)) && cg.snap->ps.clientNum != cent->currentState.number && cg_auraShell.integer)
	{
		if (cgs.gametype == GT_SIEGE)
		{	// A team game
			if ( ci->team == TEAM_SPECTATOR || ci->team == TEAM_FREE )
			{//yellow
				legs.shaderRGBA[0] = 255;
				legs.shaderRGBA[1] = 255;
				legs.shaderRGBA[2] = 0;
			}
			else if ( ci->team != cgs.clientinfo[cg.snap->ps.clientNum].team )
			{//red
				legs.shaderRGBA[0] = 255;
				legs.shaderRGBA[1] = 50;
				legs.shaderRGBA[2] = 50;
			}
			else
			{//green
				legs.shaderRGBA[0] = 50;
				legs.shaderRGBA[1] = 255;
				legs.shaderRGBA[2] = 50;
			}
		}
		else if (cgs.gametype >= GT_TEAM)
		{	// A team game
			switch(ci->team)
			{
			case TEAM_RED:
				legs.shaderRGBA[0] = 255;
				legs.shaderRGBA[1] = 50;
				legs.shaderRGBA[2] = 50;
				break;
			case TEAM_BLUE:
				legs.shaderRGBA[0] = 75;
				legs.shaderRGBA[1] = 75;
				legs.shaderRGBA[2] = 255;
				break;

			default:
				legs.shaderRGBA[0] = 255;
				legs.shaderRGBA[1] = 255;
				legs.shaderRGBA[2] = 0;
				break;
			}
		}
		else
		{	// Not a team game
			legs.shaderRGBA[0] = 255;
			legs.shaderRGBA[1] = 255;
			legs.shaderRGBA[2] = 0;
		}

/*		if (cg.snap->ps.fd.forcePowerLevel[FP_SEE] <= FORCE_LEVEL_1)
		{
			legs.renderfx |= RF_MINLIGHT;
		}
		else
*/		{	// See through walls.
			legs.renderfx |= RF_MINLIGHT | RF_NODEPTH;

			if (cg.snap->ps.fd.forcePowerLevel[FP_SEE] < FORCE_LEVEL_2)
			{ //only level 2+ can see players through walls
				legs.renderfx &= ~RF_NODEPTH;
			}
		}

		legs.renderfx &= ~RF_RGB_TINT;
		legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
		legs.customShader = cgs.media.sightShell;

		trap->R_AddRefEntityToScene( &legs );
	}

	//JAPRO SPEC HUD cs:go style hehe
	else if (cg_specHud.integer
		&& ((cg.predictedPlayerState.persistant[PERS_TEAM] == TEAM_SPECTATOR) || cg.demoPlayback || (cg.predictedPlayerState.pm_flags & PMF_FOLLOW)) 
		&& (cent->currentState.eType == ET_PLAYER)
		&& (cg.snap->ps.clientNum != cent->currentState.number)
		&& !(cent->currentState.eFlags & EF_DEAD)
		&& (cent->currentState.bolt1 != 2)) //Dont do for racers
	{
		trace_t trace;
		CG_Trace(&trace, cg.refdef.vieworg, vec3_origin, vec3_origin, cent->lerpOrigin, cg.clientNum, CONTENTS_SOLID|CONTENTS_BODY);

		if (trace.entityNum >= MAX_CLIENTS) { //No LOS to the player
			if (ci->team == TEAM_BLUE) {
				legs.shaderRGBA[0] = 0;
				legs.shaderRGBA[1] = 0;
				legs.shaderRGBA[2] = 200;
			}
			else { //Show them as red in FFA instead of yellow to avoid confusion also..
				legs.shaderRGBA[0] = 200;
				legs.shaderRGBA[1] = 0;
				legs.shaderRGBA[2] = 0;
			}
			legs.renderfx |= RF_MINLIGHT | RF_NODEPTH;
			legs.renderfx &= ~RF_RGB_TINT;
			legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
			legs.customShader = cgs.media.playerShieldDamage;
		
			trap->R_AddRefEntityToScene( &legs );
		}
	}
	//end japro spec hud

	// Electricity
	//------------------------------------------------
	if ( cent->currentState.emplacedOwner > cg.time && !CG_ExpForce_ShowsHit( cent->currentState.number ) )
	{
		int	dif = cent->currentState.emplacedOwner - cg.time;
		vec3_t tempAngles;

		if ( dif > 0 && Q_flrand(0.0f, 1.0f) > 0.4f )
		{
			// fade out over the last 500 ms
			int brightness = 255;

			if ( dif < 500 )
			{
				brightness = floor((dif - 500.0f) / 500.0f * 255.0f );
			}

			legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
			legs.renderfx &= ~RF_MINLIGHT;

			legs.renderfx |= RF_RGB_TINT;
			legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = brightness;
			legs.shaderRGBA[3] = 255;

			if ( rand() & 1 )
			{
				legs.customShader = cgs.media.electricBodyShader;
			}
			else
			{
				legs.customShader = cgs.media.electricBody2Shader;
			}

			trap->R_AddRefEntityToScene( &legs );

			if ( Q_flrand(0.0f, 1.0f) > 0.9f )
				trap->S_StartSound ( NULL, cent->currentState.number, CHAN_AUTO, cgs.media.crackleSound );
		}

		VectorSet(tempAngles, 0, cent->lerpAngles[YAW], 0);
		CG_ForceElectrocution( cent, legs.origin, tempAngles, cgs.media.boltShader, qfalse );
	}

	if (cent->currentState.powerups & (1 << PW_SHIELDHIT))
	{
		/*
		legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = 255.0f * 0.5f;//t;
		legs.shaderRGBA[3] = 255;
		legs.renderfx &= ~RF_ALPHA_FADE;
		legs.renderfx |= RF_RGB_TINT;
		*/

		legs.shaderRGBA[0] = legs.shaderRGBA[1] = legs.shaderRGBA[2] = Q_irand(1, 255);

		legs.renderfx &= ~RF_FORCE_ENT_ALPHA;
		legs.renderfx &= ~RF_MINLIGHT;
		legs.renderfx &= ~RF_RGB_TINT;
		legs.customShader = cgs.media.playerShieldDamage;

		trap->R_AddRefEntityToScene( &legs );
	}
#if 0
endOfCall:

	if (cgBoneAnglePostSet.refreshSet)
	{
		trap->G2API_SetBoneAngles(cgBoneAnglePostSet.ghoul2, cgBoneAnglePostSet.modelIndex, cgBoneAnglePostSet.boneName,
			cgBoneAnglePostSet.angles, cgBoneAnglePostSet.flags, cgBoneAnglePostSet.up, cgBoneAnglePostSet.right,
			cgBoneAnglePostSet.forward, cgBoneAnglePostSet.modelList, cgBoneAnglePostSet.blendTime, cgBoneAnglePostSet.currentTime);

		cgBoneAnglePostSet.refreshSet = qfalse;
	}
#endif
}


//=====================================================================

/*
===============
CG_ResetPlayerEntity

A player just came into view or teleported, so reset all animation info
===============
*/
void CG_ResetPlayerEntity( centity_t *cent )
{
	clientInfo_t *ci;
	int i = 0;
	int j = 0;

	campaignHealPulse[cent->currentState.number].end = 0;

//	cent->errorTime = -99999;		// guarantee no error decay added
//	cent->extrapolated = qfalse;

	if (cent->currentState.eType == ET_NPC)
	{
		if (cent->currentState.NPC_class == CLASS_VEHICLE &&
			cent->m_pVehicle &&
			cent->m_pVehicle->m_pVehicleInfo->type == VH_FIGHTER &&
			cg.predictedPlayerState.m_iVehicleNum &&
			cent->currentState.number == cg.predictedPlayerState.m_iVehicleNum)
		{ //holy hackery, batman!
			//I don't think this will break anything. But really, do I ever?
			return;
		}

		if (!cent->npcClient)
		{
			CG_CreateNPCClient(&cent->npcClient); //allocate memory for it

			if (!cent->npcClient)
			{
				assert(0);
				return;
			}

			memset(cent->npcClient, 0, sizeof(clientInfo_t));
			cent->npcClient->ghoul2Model = NULL;
		}

		ci = cent->npcClient;

		assert(ci);

		//just force these guys to be set again, it won't hurt anything if they're
		//already set.
		cent->npcLocalSurfOff = 0;
		cent->npcLocalSurfOn = 0;
		if ( CG_CampaignRigidNPC( &cent->currentState ) )
		{
			CG_HandleNPCSounds( cent );
			return; // no skeleton, bolts or humanoid lerp frames
		}
		CG_UpdateNPCBoneAvailability( cent );
	}
	else
	{
		ci = &cgs.clientinfo[ cent->currentState.clientNum ];
	}

	while (i < MAX_SABERS)
	{
		j = 0;
		while (j < ci->saber[i].numBlades)
		{
			ci->saber[i].blade[j].trail.lastTime = -20000;
			j++;
		}
		i++;
	}

	ci->facial_blink = -1;
	ci->facial_frown = 0;
	ci->facial_aux = 0;
	ci->superSmoothTime = 0;

	//reset lerp origin smooth point
	VectorCopy(cent->lerpOrigin, cent->beamEnd);

	if (!(cent->currentState.eFlags & EF_DEAD))
	{
		CG_ClearLerpFrame( cent, ci, &cent->pe.legs, cent->currentState.legsAnim, qfalse);
		CG_ClearLerpFrame( cent, ci, &cent->pe.torso, cent->currentState.torsoAnim, qtrue);

		BG_EvaluateTrajectory( &cent->currentState.pos, cg.time, cent->lerpOrigin );
		BG_EvaluateTrajectory( &cent->currentState.apos, cg.time, cent->lerpAngles );

//		VectorCopy( cent->lerpOrigin, cent->rawOrigin );
		VectorCopy( cent->lerpAngles, cent->rawAngles );

		memset( &cent->pe.legs, 0, sizeof( cent->pe.legs ) );
		cent->pe.legs.yawAngle = cent->rawAngles[YAW];
		cent->pe.legs.yawing = qfalse;
		cent->pe.legs.pitchAngle = 0;
		cent->pe.legs.pitching = qfalse;

		memset( &cent->pe.torso, 0, sizeof( cent->pe.torso ) );
		cent->pe.torso.yawAngle = cent->rawAngles[YAW];
		cent->pe.torso.yawing = qfalse;
		cent->pe.torso.pitchAngle = cent->rawAngles[PITCH];
		cent->pe.torso.pitching = qfalse;
/*
		if (cent->currentState.eType == ET_NPC)
		{ //just start them off at 0 pitch
			cent->pe.torso.pitchAngle = 0;
		}*/

		if ((cent->ghoul2 == NULL) && ci->ghoul2Model && trap->G2_HaveWeGhoul2Models(ci->ghoul2Model))
		{
			trap->G2API_DuplicateGhoul2Instance(ci->ghoul2Model, &cent->ghoul2);
			cent->weapon = 0;
			cent->ghoul2weapon = NULL;

			//Attach the instance to this entity num so we can make use of client-server
			//shared operations if possible.
			trap->G2API_AttachInstanceToEntNum(cent->ghoul2, cent->currentState.number, qfalse);

			if (trap->G2API_AddBolt(cent->ghoul2, 0, "face") == -1)
			{ //check now to see if we have this bone for setting anims and such
				cent->noFace = qtrue;
			}

			cent->localAnimIndex = CG_G2SkelForModel(cent->ghoul2);
			cent->eventAnimIndex = CG_G2EvIndexForModel(cent->ghoul2, cent->localAnimIndex);
			CG_UpdateNPCBoneAvailability( cent );

			//CG_CopyG2WeaponInstance(cent->currentState.weapon, ci->ghoul2Model);
			//cent->weapon = cent->currentState.weapon;
		}
	}

	//do this to prevent us from making a saber unholster sound the first time we enter the pvs
	if (cent->currentState.number != cg.predictedPlayerState.clientNum &&
		cent->currentState.weapon == WP_SABER &&
		cent->weapon != cent->currentState.weapon)
	{
		cent->weapon = cent->currentState.weapon;
		if (cent->ghoul2 && ci->ghoul2Model)
		{
			CG_CopyG2WeaponInstance(cent, cent->currentState.weapon, cent->ghoul2);
			cent->ghoul2weapon = CG_G2WeaponInstance(cent, cent->currentState.weapon);
		}
		if (!cent->currentState.saberHolstered)
		{ //if not holstered set length and desired length for both blades to full right now.
			BG_SI_SetDesiredLength(&ci->saber[0], 0, -1);
			BG_SI_SetDesiredLength(&ci->saber[1], 0, -1);

			i = 0;
			while (i < MAX_SABERS)
			{
				j = 0;
				while (j < ci->saber[i].numBlades)
				{
					ci->saber[i].blade[j].length = ci->saber[i].blade[j].lengthMax;
					j++;
				}
				i++;
			}
		}
	}


	if ( cg_debugPosition.integer ) {
		trap->Print("%i ResetPlayerEntity yaw=%i\n", cent->currentState.number, cent->pe.torso.yawAngle );
	}
}

