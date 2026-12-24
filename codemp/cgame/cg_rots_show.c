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

// What the moves of "Revenge of the Sith" show and sound like here. The scripts of the original order effects, sounds,
// trails and the glow of the blades by name; the three tables below say what of Jedi Academy takes their place, and
// they are all that a modder needs to change. "rots_shows" in the console lists every order and every name that rots.dat
// has, and what becomes of it; "cg_rotsDebug 2" prints each of them when it is carried out.
//
// Nothing of this comes over the network: every client lets a copy of the script of each fighter run along the frames it
// draws (BG_RotsShowFrame), the own one as well as all others. Only which way a script went, one word, comes from the server.

#include "cg_local.h"
#include "cg_rots_show.h"

/*
===============================================================================

SOUNDS

Clips name them at their frames, and the scripts with PlaySound. The first line fits whose name is the beginning of the
original's name.

===============================================================================
*/

typedef struct showSound_s {
	const char	*name;				// beginning of the original's name
	const char	*sound;				// NULL = nothing here is like it, or it is not needed
	int			first, last;		// for the number in the name
	int			channel;
	const char	*note;
} showSound_t;

static const showSound_t showSounds[] = {
	{ "wep_ls_swing_med",		"sound/weapons/saber/saberhup%d.wav", 4, 6, CHAN_WEAPON },
	{ "wep_ls_swing_slow",		"sound/weapons/saber/saberhup%d.wav", 7, 9, CHAN_WEAPON },
	{ "wep_ls_swing",			"sound/weapons/saber/saberhup%d.wav", 1, 3, CHAN_WEAPON },
	{ "wep_ls_dble_swing",		"sound/weapons/saber/saberspin%d.wav", 1, 3, CHAN_WEAPON },
	{ "wep_ls_attack",			"sound/weapons/saber/saberhup%d.wav", 7, 9, CHAN_WEAPON },
	{ "wep_ls_drag",			"sound/weapons/saber/saberhitwall%d.wav", 1, 3, CHAN_AUTO },
	{ "wep_ls_plunge",			"sound/weapons/saber/saberhit%d.wav", 1, 3, CHAN_AUTO },
	{ "wep_ls_hit",				"sound/weapons/saber/saberhit%d.wav", 1, 3, CHAN_AUTO },
	{ "saberhit",				"sound/weapons/saber/saberhit%d.wav", 1, 3, CHAN_AUTO },
	{ "wep_ls_prjctl_deflect",	"sound/weapons/saber/saberblock%d.wav", 1, 9, CHAN_AUTO },
	{ "wep_grevbg_zap",			"sound/weapons/saber/saberblock%d.wav", 1, 9, CHAN_AUTO },
	{ "drd_grevbg_swish",		"sound/weapons/melee/swing%d.wav", 1, 4, CHAN_AUTO },
	{ "jedi_whoosh",			"sound/weapons/melee/swing%d.wav", 1, 4, CHAN_AUTO },
	{ "jedi_kick",				"sound/weapons/melee/punch%d.mp3", 1, 4, CHAN_AUTO },
	{ "jedi_punch",				"sound/weapons/melee/punch%d.mp3", 1, 4, CHAN_AUTO },
	{ "jedi_ls_hilt_bash",		"sound/weapons/melee/punch%d.mp3", 1, 4, CHAN_AUTO },
	{ "drd_grp_bone_crack",		"sound/weapons/melee/punch%d.mp3", 1, 4, CHAN_AUTO },
	{ "jedi_flap",				"sound/player/roll1.wav", 0, 0, CHAN_BODY },
	{ "jedi_cloth_flap",		"sound/player/roll1.wav", 0, 0, CHAN_BODY },
	{ "jedi_bodyfall",			"sound/player/bodyfall_human%d.wav", 1, 3, CHAN_BODY },
	{ "fly_bipd_bdyfll",		"sound/player/bodyfall_human%d.wav", 1, 3, CHAN_BODY },
	{ "drd_grp_bfall",			"sound/player/bodyfall_human%d.wav", 1, 3, CHAN_BODY },
	{ "force_push",				"sound/weapons/force/push.wav", 0, 0, CHAN_AUTO },
	{ "for_force_shockwave",	"sound/weapons/force/push.wav", 0, 0, CHAN_AUTO },
	{ "for_force_throw",		"sound/weapons/force/push.wav", 0, 0, CHAN_AUTO },
	{ "for_force_draw",			"sound/weapons/force/pull.wav", 0, 0, CHAN_AUTO },
	{ "for_force_charge",		"sound/weapons/force/jumpbuild.wav", 0, 0, CHAN_AUTO },		// _sm: with the glow of a charged blow
	{ "for_force_heal",			"sound/weapons/force/heal.wav", 0, 0, CHAN_AUTO },
	{ "for_force_stun",			"sound/weapons/force/distract.wav", 0, 0, CHAN_AUTO },
	{ "for_force_defend",		"sound/weapons/force/protecthit.mp3", 0, 0, CHAN_AUTO },
	{ "for_block_force",		"sound/weapons/force/protecthit.mp3", 0, 0, CHAN_AUTO },
	{ "force_jump",				"sound/weapons/force/jump.wav", 0, 0, CHAN_AUTO },
	{ "for_speed",				"sound/weapons/force/speed.wav", 0, 0, CHAN_AUTO },
	{ "for_slow_mo",			"sound/weapons/force/speed.wav", 0, 0, CHAN_AUTO,	"a critical blow; the time itself does not slow down here" },
	{ "force_lightning",		"sound/weapons/force/lightning.wav", 0, 0, CHAN_AUTO },
	{ "for_lightning",			"sound/weapons/force/lightning.wav", 0, 0, CHAN_AUTO },
	{ "amb_elecarc",			"sound/ambience/spark%d.wav", 1, 6, CHAN_AUTO },
	{ "drd_charge",				"sound/weapons/bryar/altcharge.wav", 0, 0, CHAN_WEAPON },			// Grievous' gun

	{ "wep_battledroidBlaster",	NULL, 0, 0, 0,	"the light shot of Grievous' gun: Ball_Show in g_rots.c plays it" },
	{ "wep_droidsniper",		NULL, 0, 0, 0,	"the heavy one: Ball_Show" },
	{ "LFE_",					NULL, 0, 0, 0,	"for the subwoofer alone, always beneath another sound" },
	{ "grievous_",				NULL, 0, 0, 0,	"the servos of his body; Jedi Academy has nothing like them" },
	{ "fly_PickAccessPanel",	NULL, 0, 0, 0,	"panels and doors of the levels" },
	{ "imp_accessPanel",		NULL, 0, 0, 0,	"panels and doors of the levels" },
	{ "imp_smallCutableDoor",	NULL, 0, 0, 0,	"panels and doors of the levels" },
	{ "mac_beep_console",		NULL, 0, 0, 0,	"panels and doors of the levels" },
};

// What the fighters say. *: the voice of the player's own model.
typedef struct showLine_s {
	const char	*name;				// kind of line in the original
	const char	*sound;
	const char	*note;
} showLine_t;

static const showLine_t showLines[] = {
	{ "EKK",	"*jump1.wav",		"a cry with a heavy blow" },
	{ "ESP",	"*jump1.wav",		"with a special one" },
	{ "EPH",	"*jump1.wav",		"with a kick" },
	{ "TNT",	"*taunt.wav",		"before the fight" },
	{ "KIL",	"*victory1.wav",	"after it" },
	{ "HIT",	"*pain50.wav",		"held in a grab" },
	{ "TRK",	NULL,				"droids that the stun has confused" },
	{ "TKE",	NULL,				"droids that the stun has confused" },
	{ "DIE",	NULL,				"Jedi Academy's own cry of death" },
};

/*
===============================================================================

EFFECTS

===============================================================================
*/

// in place of a file, or beside it
#define IMAGES		1		// the pictures that Force speed leaves behind a body
#define SHELL		2		// the blue shell of Jedi Academy's Absorb around the body
#define SHELL_GREEN	4		// that of Protect
#define MUZZLE		8		// the flash before a gun; the files of the weapons bring the sound of a shot with them

typedef struct showEffect_s {
	const char	*name;				// in the original, without regard to case
	const char	*effect;			// effects/<this>.efx, NULL = none
	int			again;				// ms until an effect that lasts is played again
	int			flags;				// IMAGES, SHELL, SHELL_GREEN, MUZZLE
	const char	*note;
	int			lasts;				// ms, for one that is played again and that no script ends; 0 = a script does
} showEffect_t;

static const showEffect_t showEffects[] = {
	{ "IDS_FX_LIGHTSABER_IMPACT_HEAVY",		"melee/kick_impact_silent", 0, 0,	"thrown to the ground in a paired move; the blood of a wound is EV_SABER_HIT, from the server" },
	{ "IDS_FX_LIGHTSABER_BODY_IMPACT",		NULL, 0, 0,							"the wound of the same frame: EV_SABER_HIT, Hit_Show in g_rots.c. None at the cut arm (frame 30 of Kill_ArmCut_Stab_GR and Grievous_Kill_ArmCut_Stab_GR) and the light blows of Obiwan_Grab_Launch_Grievous_GR" },
	{ "IDS_FX_LIGHTSABER_Body_Impale",		"saber/blood_sparks_50_mp", 0, 0,	"the blade in the body, finishing moves" },
	{ "IDS_FX_LIGHTSABER_Body_Impale_Rev",	"saber/blood_sparks_50_mp" },
	{ "IDS_FX_BattleDroid_Impale",			"sparks/spark_exp_nosnd" },
	{ "IDS_FX_BattleDroid_Impale-Z",		"sparks/spark_exp_nosnd" },
	{ "IDS_FX_SuperBattleDroid_Impale",		"sparks/spark_exp_nosnd" },
	{ "ids_fx_char_static_shock",			"env/small_electricity", 300 },
	{ "ids_fx_char_flames",					"env/small_fire", 300 },
	{ "IDS_FX_LIGHTSABER_ground_pound",		NULL, 0, 0,							"the shock wave of the same blow: Rules_Spawned in g_rots.c shows dust or stones, and shakes the view for a slam" },
	{ "IDS_FX_FURY_DiveBomb",				"scepter/recharge", 0 },
	{ "IDS_FX_FURY_DiveBomb_Impact",		NULL, 0, 0,							"the landing of the same blow: Rules_Spawned in g_rots.c shows dust and shakes the view" },
	{ "IDS_FX_FURY_SHOCKWAVE",				"thermal/shockwave" },
	{ "IDS_FX_FURY_DRILL_ATTACK",			"force/pushblur", 0, IMAGES },
	{ "IDS_FX_FURY_Chargeup",				"force/kothos_recharge", 200 },
	{ "IDS_FX_FURY_Chargeup_Explode",		"thermal/shockwave" },
	{ "IDS_FX_Focus_Chargeup",				"force/confusion_old", 50 },
	{ "IDS_FX_Focus_Chargeup_Explode",		"thermal/shockwave" },
	{ "IDS_FX_Focus_Clearing",				"thermal/shockwave" },
	{ "IDS_FX_Focus_Clearing_Hit2",			"thermal/shockwave" },
	{ "IDS_FX_Focus_Clearing_Hit3",			"thermal/shockwave" },
	{ "IDS_FX_Focus_Bullet_Attack",			NULL, 0, IMAGES,					"Force speed and the rush of a critical kick" },
	{ "IDS_FX_FORCE_LIGHTNING_GLOW",		NULL, 0, 0,							"Jedi Academy's lightning lights the hand itself (activeForcePass, Show_Force in g_rots.c)" },
	{ "IDS_FX_Force_Grapple_flash",			"force/pushblur" },
	{ "IDS_FX_Force_Stun_hand",				"force/confusion_old", 50 },
	{ "IDS_FX_Force_MindTricked",			"force/confusion" },
	{ "IDS_FX_FORCE_HEAL_EXPLODE",			"force/heal2" },
	{ "IDS_FX_Force_Throw",					"force/pushblur", 100, 0,			"the hand that throws somebody out of the grasp, until the arm has come forward" },
	{ "IDS_FX_Force_Push_Fizzle",			"force/confusion_old", 50, 0,		"not enough Force: a short glow of the hand and nothing more", 300 },
	{ "IDS_FX_Force_Block_Shield",			NULL, 50, SHELL,					"Force defence" },
	{ "IDS_FX_LIGHTSABER_Deflect_Shield",	NULL, 50, SHELL_GREEN,				"the blade that throws every shot back" },
	{ "IDS_FX_FORCE_HEAL_GATHER",			"force/confusion_old", 50 },
	{ "IDS_FX_Force_Stunned",				"force/confusion", 1000 },
	{ "IDS_FX_Force_Grasp",					"force/pushblur" },
	{ "IDS_FX_2player_Grapple_Block",		"force/pushblur" },
	{ "IDS_FX_dust_jackhammer",				"env/slide_dust", 60 },
	{ "IDS_FX_Valor_Palm_Blast",			"concussion/alt_ring" },
	{ "IDS_FX_Valor_Grab_Launch_GB",		"force/pushblur" },
	{ "IDS_FX_Valor_Chargeup",				"force/confusion_old", 50 },
	{ "IDS_FX_Valor_Chargeup_explode",		"thermal/shockwave" },
	{ "IDS_FX_Valor_FORCESHOCK",			"thermal/shockwave" },
	{ "IDS_FX_FURY_SHOCKWAVE08",			"thermal/shockwave" },
	{ "IDS_FX_Grievous_tripple_chargeup_1",	"force/confusion_old", 50 },
	{ "IDS_FX_Grievous_tripple_chargeup_2",	"force/kothos_recharge", 200 },
	{ "IDS_FX_Grievous_tripple_chargeup_3",	"force/kothos_recharge", 100 },
	{ "IDS_FX_grievous_chargeup_explode",	"thermal/shockwave" },
	{ "IDS_FX_Grievous_Gun_Blast_Muzzle",		NULL, 0, MUZZLE,				"the flash; the sound is that of the shot" },
	{ "IDS_FX_Grievous_Gun_Blast_lrg_Muzzle",	NULL, 0, MUZZLE,				"the flash; the sound is that of the shot" },
	{ "IDS_FX_Body_Guard_Knee_sparks",		"sparks/spark_nosnd", 105 },
	{ "IDS_FX_elec_sparks11",				"sparks/spark_nosnd", 105 },
};

// What the original makes once, when it sets up a fighter (0x410870 for everybody, the rest where it makes one of the
// class). The scripts only let them begin and end, by the place that keeps them.
typedef struct showMade_s {
	const char	*cls;				// NULL = everybody
	int			handle;
	const char	*name;
	const char	*bone;
} showMade_t;

static const showMade_t showMade[] = {
	{ NULL,			0x2CC,	"IDS_FX_dust_jackhammer",				"ankle_R_g" },
	{ NULL,			0x2D0,	"IDS_FX_dust_jackhammer",				"ankle_L_g" },
	{ NULL,			0x2D4,	"IDS_FX_2player_Grapple_Block",			"spine2_g" },
	{ NULL,			0x39C,	"IDS_FX_FORCE_HEAL_GATHER",				"root_pelvis_g" },
	{ NULL,			0x3A4,	"IDS_FX_Force_Block_Shield",			"root_g" },
	{ NULL,			0x3A8,	"IDS_FX_Force_Grasp",					"wrist_L_g" },
	{ NULL,			0x3B8,	"IDS_FX_Force_Stunned",					"head_g" },
	{ NULL,			0x3C0,	"IDS_FX_Force_Push_Fizzle",				"wrist_L_g" },
	{ NULL,			0x3C4,	"IDS_FX_LIGHTSABER_Deflect_Shield",		"wrist_L_g" },
	{ "Dooku",		0x434,	"IDS_FX_Valor_Palm_Blast",				"elbow_L_g" },
	{ "Dooku",		0x438,	"IDS_FX_Valor_Grab_Launch_GB",			"wrist_L_g" },
	{ "Dooku",		0x43C,	"IDS_FX_Valor_Chargeup",				"wrist_L_g" },
	{ "Dooku",		0x440,	"IDS_FX_Valor_FORCESHOCK",				"ankle_L_g" },
	{ "Dooku",		0x444,	"IDS_FX_Valor_Chargeup_explode",		"elbow_R_g" },
	{ "CinDrallig",	0x434,	"IDS_FX_Valor_Palm_Blast",				"elbow_L_g" },
	{ "CinDrallig",	0x438,	"IDS_FX_Valor_Grab_Launch_GB",			"wrist_L_g" },
	{ "Yoda",		0x438,	"IDS_FX_FURY_SHOCKWAVE08",				"head_g" },
	{ "Grievous",	0x524,	"IDS_FX_Grievous_tripple_chargeup_1",	"spine2_g" },
	{ "Grievous",	0x528,	"IDS_FX_Grievous_tripple_chargeup_3",	"spine2_g" },
	{ "Grievous",	0x52C,	"IDS_FX_Grievous_tripple_chargeup_2",	"spine2_g" },
	{ "Grievous",	0x534,	"IDS_FX_Grievous_Gun_Blast_Muzzle",		"weapon_R" },
	{ "Grievous",	0x53C,	"IDS_FX_Grievous_Gun_Blast_lrg_Muzzle",	"weapon_R" },
	{ "Grievous",	0x540,	"IDS_FX_Body_Guard_Knee_sparks",		"ankle_L_g" },
	{ "Grievous",	0x544,	"IDS_FX_Body_Guard_Knee_sparks",		"ankle_R_g" },
	{ "Grievous",	0x548,	"IDS_FX_grievous_chargeup_explode",		"root_pelvis_g" },
	{ "Grievous",	0x54C,	"IDS_FX_elec_sparks11",					"wrist_L_g" },
	{ "Grievous",	0x550,	"IDS_FX_elec_sparks11",					"wrist_R_g" },
};

#define MAX_GHOSTS		40			// fighters in view at once
extern int cg_saberFlashTime;		// cg_draw.c
extern vec3_t cg_saberFlashPos;

#define HANDS			4
#define KEPT_FX			12			// that one fighter has at once: flames burn at ten bones
#define ONE_SHOT		( KEPT_FX - 1 )
#define KEPT_MSEC		15000		// no effect lasts longer, whatever happens to its end
#define DONE			32			// orders of the last moment, against doing them twice
#define DONE_MSEC		250
#define UNSEEN_MSEC		300			// after so long he begins anew, without the sounds and flashes of the way there
#define MAX_CATCH_UP	400			// frames
#define LATE_SHINE		12			// frames: so late the news of a charged blow may come
#define RUSH_MSEC		600
#define MUZZLE_MSEC		70
#define MUZZLE_AHEAD	16.0f		// from the hand

typedef struct ghostFx_s {
	const showEffect_t	*effect;
	int			handle;				// place in the original that keeps it, 0 = free
	const char	*bone;
	qboolean	blade;				// at the middle of the blade
	qboolean	on;
	int			next, ends;
} ghostFx_t;

typedef struct blade_s {
	int			time;
	vec3_t		base, dir;
	float		length;
} blade_t;

typedef struct ghost_s {
	int			entity;
	int			time;				// of the last picture, 0 = not used
	int			teleport;			// EF_TELEPORT_BIT
	rotsSim_t	sim;				// the copy that the script runs with
	int			word;
	int			blades;				// that his class has
	int			at;					// the last frame that has been asked, -1 = none
	float		speed;				// of the last picture
	qboolean	looped;
	ghostFx_t	fx[KEPT_FX];
	uint8_t		trail[HANDS];		// 0 none, 1 faint, 2 of a blow
	qboolean	trails;				// he has said so
	uint8_t		bright;				// bit = hand: glows
	uint8_t		charge;				// bit = hand: gathers light
	int			lit;				// bit = hand: the blade is out, -1 = not known yet
	int			heard[HANDS][2];	// when it was last heard to go in and out
	int			flash[HANDS];		// kind of a block
	int			flashEnds[HANDS];
	int			rushEnds;
	int			muzzleEnds;
	int			leaves;				// where the script went at the last frame, -1 = it goes on
	vec3_t		middle[HANDS];		// of the blades
	int			middleTime[HANDS];
	blade_t		drawn[HANDS][2];	// in this picture and in the one before it
	int			clashNext;			// so long no further clash of his blades
	qboolean	silent;				// a duel of two others
	struct {
		int			time;
		uint32_t	address;
		int			slot, frame, arg;
	} done[DONE];
	int			nextDone;
} ghost_t;

static ghost_t	*ghosts;			// MAX_GHOSTS, as soon as there is a fighter
static int		numGhosts;			// that may be in use

// The run that calls the functions of the table.
static struct {
	const rotsData_t	*data;
	ghost_t				*ghost;
	centity_t			*cent;
	const rotsFunc_t	*func;
	int					frame;
	qboolean			quiet;		// only what lasts: the way to a moment that is seen for the first time
	rotsEnv_t			env;
	float				up;			// of the fighter above the ground, for the scripts
} show;

static void Tell( const char *what, const char *name, const char *ours )
{
	if ( cg_rotsDebug.integer >= 2 )
	{
		trap->Print( "ROTS show %d: %d %s %d: %s %s -> %s\n", cg.time, show.cent->currentState.number,
			BG_RotsSequenceName( show.data, show.ghost->sim.cls, show.ghost->sim.slot ), show.frame, what, name, ours );
	}
}

// Has this been ordered a moment ago? A correction of the prediction lets a script run once more.
static qboolean Done_Before( int arg )
{
	ghost_t	*g = show.ghost;
	int		i;

	for ( i = 0; i < DONE; i++ )
	{
		if ( g->done[i].time && cg.time - g->done[i].time < DONE_MSEC && g->done[i].address == show.func->address && g->done[i].arg == arg
			&& g->done[i].slot == g->sim.slot && g->done[i].frame == show.frame )
		{
			return qtrue;
		}
	}
	i = g->nextDone++ % DONE;
	g->done[i].time = cg.time;
	g->done[i].address = show.func->address;
	g->done[i].arg = arg;
	g->done[i].slot = g->sim.slot;
	g->done[i].frame = show.frame;
	return qfalse;
}

static const char *Text( const rotsData_t *data, int offset )
{
	return offset >= 0 && offset < data->num[ROTSL_STRINGS] ? ROTS_STRING( data, offset ) : "";
}

static const clientInfo_t *Client_Info( const centity_t *cent )
{
	const int	number = cent->currentState.number;

	return cent->currentState.eType == ET_NPC ? cent->npcClient : number < MAX_CLIENTS ? &cgs.clientinfo[number] : NULL;
}

static const showSound_t *Sound_Find( const char *name )
{
	size_t	i;

	for ( i = 0; i < ARRAY_LEN( showSounds ); i++ )
	{
		if ( !Q_stricmpn( name, showSounds[i].name, (int)strlen( showSounds[i].name ) ) )
		{
			return &showSounds[i];
		}
	}
	return NULL;
}

static const showEffect_t *Effect_Find( const char *name )
{
	size_t	i;

	for ( i = 0; i < ARRAY_LEN( showEffects ); i++ )
	{
		if ( !Q_stricmp( name, showEffects[i].name ) )
		{
			return &showEffects[i];
		}
	}
	return NULL;
}

// A class that NicJK has made out of one of the game (tools/rots, xbe/variants.py) has what that one has.
static const showMade_t *Made_Find( const rotsData_t *data, int cls, int handle )
{
	size_t	i;

	for ( ; cls != ROTS_NONE; cls = data->classes[cls].parent )
	{
		for ( i = 0; i < ARRAY_LEN( showMade ); i++ )
		{
			if ( showMade[i].handle == handle && ( !showMade[i].cls || !Q_stricmp( showMade[i].cls, ROTS_STRING( data, data->classes[cls].name ) ) ) )
			{
				return &showMade[i];
			}
		}
	}
	return NULL;
}

static const showLine_t *Line_Find( const char *name )
{
	size_t	i;

	for ( i = 0; i < ARRAY_LEN( showLines ); i++ )
	{
		if ( !Q_stricmp( name, showLines[i].name ) )
		{
			return &showLines[i];
		}
	}
	return NULL;
}

qboolean CG_RotsSound( centity_t *cent, const char *name )
{
	const showSound_t	*one = Sound_Find( name );
	const clientInfo_t	*ci = Client_Info( cent );
	sfxHandle_t			sound = 0;

	if ( !one )
	{
		return qfalse;
	}
	if ( !strncmp( one->name, "wep_ls_swing", 12 ) && ci && ci->infoValid && ci->saber[0].swingSound[0] )
	{
		sound = ci->saber[0].swingSound[Q_irand( 0, 2 )];
	}
	else if ( one->sound )
	{
		sound = trap->S_RegisterSound( one->last ? va( one->sound, Q_irand( one->first, one->last ) ) : one->sound );
	}
	if ( cg_rotsDebug.integer >= 2 )
	{
		trap->Print( "ROTS sound %d: %d %s -> %s\n", cg.time, cent->currentState.number, name, one->sound ? one->sound : "nothing" );
	}
	if ( sound )
	{
		trap->S_StartSound( NULL, cent->currentState.number, one->channel, sound );
	}
	return qtrue;
}

/*
===============================================================================

THE ORDERS

===============================================================================
*/

static ghostFx_t *Fx_Slot( int handle )
{
	ghost_t	*g = show.ghost;
	int		i, best = 0;

	if ( !handle )
	{
		return &g->fx[ONE_SHOT];
	}
	for ( i = 0; i < ONE_SHOT; i++ )
	{
		if ( g->fx[i].handle == handle )
		{
			return &g->fx[i];
		}
		if ( !g->fx[i].handle || ( !g->fx[i].on && g->fx[best].on ) )
		{
			best = i;
		}
	}
	memset( &g->fx[best], 0, sizeof( g->fx[best] ) );
	g->fx[best].handle = handle;
	return &g->fx[best];
}

static qboolean Bone_Place( centity_t *cent, const char *bone, vec3_t origin )
{
	const int	bolt = cent->ghoul2 ? trap->G2API_AddBolt( cent->ghoul2, 0, bone ) : -1;
	mdxaBone_t	matrix;

	if ( bolt < 0 )
	{
		return qfalse;
	}
	trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt, &matrix, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale );
	BG_GiveMeVectorFromMatrix( &matrix, ORIGIN, origin );
	return qtrue;
}

static void Fx_Play( ghost_t *g, centity_t *cent, const ghostFx_t *fx )
{
	static vec3_t	up = { 0.0f, 0.0f, 1.0f };
	vec3_t			origin;

	if ( fx->effect->flags & IMAGES )
	{
		g->rushEnds = cg.time + RUSH_MSEC;
	}
	if ( fx->effect->flags & MUZZLE )
	{
		g->muzzleEnds = cg.time + MUZZLE_MSEC;
	}
	if ( !fx->effect->effect )
	{
		return;
	}
	if ( fx->blade && cg.time - g->middleTime[0] < 200 && cg.time >= g->middleTime[0] )
	{
		VectorCopy( g->middle[0], origin );
	}
	else if ( !Bone_Place( cent, fx->blade ? "wrist_R_g" : fx->bone ? fx->bone : "root_g", origin ) )
	{
		VectorCopy( cent->lerpOrigin, origin );
	}
	trap->FX_PlayEffectID( trap->FX_RegisterEffect( fx->effect->effect ), origin, up, -1, -1, qfalse );
}

static const char *Effect_Ours( const showEffect_t *effect )
{
	return effect->effect ? effect->effect : ( effect->flags & IMAGES ) ? "the pictures of Force speed" : ( effect->flags & SHELL ) ? "the shell of Absorb"
		: ( effect->flags & SHELL_GREEN ) ? "the shell of Protect" : ( effect->flags & MUZZLE ) ? "the flash of a muzzle" : effect->note;
}

static void Fx_Start( ghostFx_t *fx, int arg )
{
	if ( !fx->effect )
	{
		Tell( "effect", va( "%X", fx->handle ), "nobody knows what it is" );
		return;
	}
	if ( fx->handle && fx->effect->again )
	{
		if ( fx->effect->lasts && ( show.quiet || Done_Before( arg ) ) )
		{
			return;
		}
		if ( !fx->on )
		{
			Tell( "effect starts", fx->effect->name, Effect_Ours( fx->effect ) );
			fx->next = 0;
		}
		fx->on = qtrue;
		fx->ends = cg.time + ( fx->effect->lasts ? fx->effect->lasts : ( fx->effect->flags & ( SHELL | SHELL_GREEN ) ) ? 3 * KEPT_MSEC : KEPT_MSEC );
		return;
	}
	if ( fx->handle && ( fx->effect->flags & IMAGES ) )
	{
		if ( fx->on )
		{
			return;
		}
		fx->on = qtrue;
		fx->ends = cg.time + KEPT_MSEC;
	}
	if ( !show.quiet && !Done_Before( arg ) )
	{
		Tell( "effect", fx->effect->name, Effect_Ours( fx->effect ) );
		Fx_Play( show.ghost, show.cent, fx );
	}
}

// One effect from its table, once, at a bone or at the blade.
static void Fx_Once( const char *name, const char *bone, int arg )
{
	ghostFx_t	fx;

	memset( &fx, 0, sizeof( fx ) );
	fx.effect = Effect_Find( name );
	fx.bone = bone;
	fx.blade = (qboolean)!bone;
	Fx_Start( &fx, arg );
}

static void Do_CreateFx( const rotsCell_t *args )
{
	ghostFx_t	*fx = Fx_Slot( args[0].i );

	memset( fx, 0, sizeof( *fx ) );
	fx->handle = args[0].i;
	fx->effect = Effect_Find( Text( show.data, args[1].i ) );
}

// The same, and it begins at once.
static void Do_CreateFxOn( const rotsCell_t *args )
{
	Do_CreateFx( args );
	Fx_Start( Fx_Slot( args[0].i ), args[0].i );
}

static void Do_FxOnBone( const rotsCell_t *args )
{
	Fx_Slot( args[0].i )->bone = Text( show.data, args[1].i );
}

static void Do_FxOnSaber( const rotsCell_t *args )
{
	Fx_Slot( args[0].i )->blade = qtrue;
}

static void Do_FxMessage( const rotsCell_t *args )
{
	ghostFx_t	*fx = Fx_Slot( args[0].i );

	if ( args[1].i == 4 && !fx->effect && args[0].i )
	{
		const showMade_t	*made = Made_Find( show.data, show.ghost->sim.cls, args[0].i );

		if ( made )
		{
			fx->effect = Effect_Find( made->name );
			fx->bone = made->bone;
		}
	}
	if ( args[1].i == 4 )
	{	// several of them can begin at the same frame, at different bones
		Fx_Start( fx, args[0].i ? args[0].i : fx->bone ? (int)( fx->bone - show.data->strings ) : 0 );
	}
	else if ( args[1].i == 5 && args[0].i )
	{
		memset( fx, 0, sizeof( *fx ) );
	}
}

static void Do_ImpaleDroid( const rotsCell_t *args )
{
	Fx_Once( "IDS_FX_BattleDroid_Impale", NULL, 0 );
}

static void Do_ImpaleBody( const rotsCell_t *args )
{
	Fx_Once( "IDS_FX_LIGHTSABER_Body_Impale", NULL, 0 );
}

#define THROW_HANDLE	0x3BC		// where the original keeps this one; the script ends it with FxMessage
#define THROW_MSEC		700			// and if somebody interrupts the throw nobody does: 10 to 51 are its frames

static void Do_Throw( const rotsCell_t *args )
{
	ghostFx_t	*fx = Fx_Slot( THROW_HANDLE );

	fx->effect = Effect_Find( "IDS_FX_Force_Throw" );
	fx->bone = "wrist_L_g";
	Fx_Start( fx, THROW_HANDLE );
	fx->ends = cg.time + THROW_MSEC;
}

static void Do_Rush( const rotsCell_t *args )
{
	Fx_Once( "IDS_FX_Focus_Bullet_Attack", "root_g", 0 );
}

#define RUSH_HANDLE		0x398		// where the original keeps the one of its Force speed

static void Do_RushKept( const rotsCell_t *args )
{
	ghostFx_t	*fx = Fx_Slot( RUSH_HANDLE );

	fx->effect = Effect_Find( "IDS_FX_Focus_Bullet_Attack" );
	Fx_Start( fx, RUSH_HANDLE );
}

static void Do_PlaySound( const rotsCell_t *args )
{
	if ( !show.quiet && !Done_Before( args[0].i ) )
	{
		CG_RotsSound( show.cent, Text( show.data, args[0].i ) );
	}
}

static void Do_Say( const rotsCell_t *args )
{
	const char			*name = Text( show.data, args[0].i );
	const showLine_t	*line = Line_Find( name );
	const int			number = show.cent->currentState.number;

	if ( line && line->sound && !show.quiet && !Done_Before( args[0].i ) )
	{
		Tell( "voice", name, line->sound );
		trap->S_StartSound( NULL, number, CHAN_VOICE, CG_CustomSound( number, line->sound ) );
	}
}

static void Blades( uint8_t *bits, int hand, qboolean on )
{
	if ( hand >= 0 && hand < HANDS )
	{
		*bits = on ? *bits | 1 << hand : *bits & ~( 1 << hand );
	}
}

static void Do_Trail( const rotsCell_t *args )
{
	if ( args[1].i >= 0 && args[1].i < HANDS )
	{
		show.ghost->trail[args[1].i] = args[0].i ? 2 : 0;
		show.ghost->trails = qtrue;
	}
}

static void Do_Trail2( const rotsCell_t *args )
{
	if ( args[2].i >= 0 && args[2].i < HANDS )
	{
		show.ghost->trail[args[2].i] = args[0].i ? ( args[1].i ? 2 : 1 ) : 0;
		show.ghost->trails = qtrue;
	}
}

static void Do_Bright( const rotsCell_t *args )
{
	if ( !show.ghost->bright )
	{
		Tell( "blade", "bright", "a larger glow" );
	}
	show.ghost->bright = 0xFF;
}

static void Do_Plain( const rotsCell_t *args )
{
	show.ghost->bright = 0;
}

static void Do_Charge( const rotsCell_t *args )
{
	Tell( "blade", "gathers light", "a flare at its middle" );
	show.ghost->charge = 0xFF;
}

static void Do_ChargeEnds( const rotsCell_t *args )
{
	show.ghost->charge = 0;
}

static void Do_HandBright( const rotsCell_t *args )
{
	Tell( "blade", va( "%d bright", args[0].i ), "a larger glow" );
	Blades( &show.ghost->bright, args[0].i, qtrue );
}

// The hand by the place where the original keeps its effect.
static int Hand_Of( int handle )
{
	return handle == 0x490 ? 0 : handle == 0x48C ? 1 : handle == 0x554 ? 2 : 3;
}

static void Do_HandCharge( const rotsCell_t *args )
{
	Blades( &show.ghost->charge, Hand_Of( args[0].i ), qtrue );
}

static void Do_HandChargeEnds( const rotsCell_t *args )
{
	Blades( &show.ghost->charge, Hand_Of( args[0].i ), qfalse );
	Blades( &show.ghost->bright, Hand_Of( args[0].i ), qfalse );
}

// The blow is over, also one that somebody has ended early: 0x3A84D0 comes at a frame of its own.
static void Do_HandPlain( const rotsCell_t *args )
{
	Blades( &show.ghost->charge, args[3].i, qfalse );
	Blades( &show.ghost->bright, args[3].i, qfalse );
}

static void Do_Flash( const rotsCell_t *args )
{
	const int	hand = args[2].i;

	if ( hand >= 0 && hand < HANDS && !show.quiet && !Done_Before( args[0].i ) )
	{
		Tell( "blade", args[0].i == 3 ? "flash of a shunt" : "flash of a block", "a short glow" );
		show.ghost->flash[hand] = args[0].i;
		show.ghost->flashEnds[hand] = cg.time + 100 + 80 * args[0].i;
	}
}

// The sound comes with the server's word (Blades_Hear). Seconds of 0 stand where nobody is to hear it.
static void Blade_Moves( int hand, float seconds )
{
	if ( hand >= 0 && hand < HANDS && seconds <= 0.0f )
	{
		show.ghost->heard[hand][0] = show.ghost->heard[hand][1] = cg.time;
	}
}

static void Do_Blade( const rotsCell_t *args )
{
	Blade_Moves( args[1].i, args[0].f );
}

static void Do_AllBlades( const rotsCell_t *args )
{
	int	i;

	for ( i = 0; i < HANDS; i++ )
	{
		Blade_Moves( i, args[0].f );
	}
}

static void Do_NoForce( const rotsCell_t *args )
{
	if ( show.cent->currentState.number == cg.predictedPlayerState.clientNum && !show.quiet && !Done_Before( 0 ) )
	{
		Tell( "message", "not enough Force", "the HUD flashes and warns" );
		cg.forceHUDTotalFlashTime = cg.time + 1000;
	}
}

/*
===============================================================================

THE TABLE OF THE ORDERS

===============================================================================
*/

#define ELSEWHERE	NULL, 0, "elsewhere: "		// shown by other code: nothing is done twice
#define LEFT_OUT	NULL, 0, "left out: "		// on purpose

typedef struct showFunc_s {
	uint32_t	address;			// in the original
	void		( *call )( const rotsCell_t *args );
	int			cells;				// arguments that it reads
	const char	*note;
} showFunc_t;

static const showFunc_t showFuncs[] = {
	{ 0x172420,	LEFT_OUT "eyes that open and close; the models here have no such meshes" },
	{ 0x174600,	ELSEWHERE "the legs of a circling fighter, part of the pose" },
	{ 0x1746A0,	ELSEWHERE "the legs of a circling fighter, part of the pose" },
	{ 0x1746F0,	ELSEWHERE "the legs of a circling fighter, part of the pose" },
	{ 0x175FA0,	Do_CreateFx, 2,		"an effect: the table of the effects" },
	{ 0x176000,	Do_CreateFxOn, 2,		"an effect: the table of the effects" },
	{ 0x1760B0,	Do_FxMessage, 2,		"it begins or ends" },
	{ 0x176100,	Do_FxOnBone, 2,		"where it is" },
	{ 0x176180,	Do_FxOnSaber, 2,		"where it is" },
	{ 0x1761D0,	LEFT_OUT "how far beside its bone an effect is and how it is turned; ours are round" },
	{ 0x1767A0,	LEFT_OUT "a trail behind a kicking foot; Jedi Academy has them for blades only" },
	{ 0x1767F0,	LEFT_OUT "a trail behind a kicking foot; Jedi Academy has them for blades only" },
	{ 0x176BF0,	LEFT_OUT "slow motion: the others in the match would stand still too" },
	{ 0x176CF0,	LEFT_OUT "rumble of the pad" },
	{ 0x178AC0,	ELSEWHERE "a landing: EV_FALL, sent by Rots_Land in bg_pmove_rots.c" },
	{ 0x178C40,	LEFT_OUT "lets the item that he has picked up fade away; nobody picks up items here" },
	{ 0x178CE0,	ELSEWHERE "the trail of the blade, together with BladeTrail" },
	{ 0x178D00,	ELSEWHERE "the trail of the blade, together with BladeTrail" },
	{ 0x179020,	ELSEWHERE "Grievous' gun and arms: cg_rots_arms.c" },
	{ 0x179050,	ELSEWHERE "Grievous' gun and arms: cg_rots_arms.c" },
	{ 0x1790D0,	ELSEWHERE "Grievous' gun and arms: cg_rots_arms.c" },
	{ 0x17A7B0,	LEFT_OUT "a switch for all limbs at the end of a state; what is seen of it is not known" },
	{ 0x17ACC0,	Do_Say, 1,				"a line of the voice: the table of the lines" },
	{ 0x17AD20,	Do_PlaySound, 2,		"a sound: the table of the sounds" },
	{ 0x2BB250,	LEFT_OUT "the camera of two locked sabers; here everybody has his own view" },
	{ 0x2BB570,	LEFT_OUT "a switch that is set at the start; no code is known that asks for it" },
	{ 0x2BB670,	LEFT_OUT "eyes that open and close; the models here have no such meshes" },
	{ 0x2BB7E0,	Do_NoForce, 0,			"Jedi Academy's flash of the HUD, for the own player" },
	{ 0x2BB8E0,	LEFT_OUT "the limb that a finishing move cuts off; Jedi Academy cuts bodies on its own skeleton only" },
	{ 0x2BC1B0,	Do_Trail, 2,			"the trail of a blow" },
	{ 0x2BC210,	Do_Trail2, 3,			"half as long a sweep of the blade, or the trail of a blow. The half one is there with the NicJK blades only (cg_SFXSabers)" },
	{ 0x2BC270,	LEFT_OUT "the colour of the blade: every player has chosen one" },
	{ 0x2BC300,	Do_HandPlain, 4,		"the blade as always, at the end of a charged blow of Grievous; its colour is the one that the player has chosen" },
	{ 0x2BC3F0,	Do_Flash, 3,			"the blade that blocks lights up; sparks and sound are EV_SABER_BLOCK, from the server. In a saber lock when one of the two gains the upper hand; the small ones between are the clashes of Blade_Clashes" },
	{ 0x2BC540,	Do_Blade, 2,			"ROTS_SHOW_OUT in the server's word, with the sound of the saber, in Jedi Academy's own time" },
	{ 0x2BC590,	Do_Blade, 2,			"ROTS_SHOW_OUT in the server's word, with the sound of the saber, in Jedi Academy's own time" },
	{ 0x2BC5E0,	ELSEWHERE "a weapon that is put away: ROTS_SHOW_AWAY in the server's word. Of the first two sabers only the blade goes" },
	{ 0x2BC640,	ELSEWHERE "a weapon that is put away: ROTS_SHOW_AWAY in the server's word. Of the first two sabers only the blade goes" },
	{ 0x2BCFA0,	LEFT_OUT "a number that is set at the start; no code is known that asks for it" },
	{ 0x389E70,	Do_AllBlades, 1,		"the same for all blades" },
	{ 0x389EE0,	Do_AllBlades, 1,		"the same for all blades" },
	{ 0x3A8280,	Do_HandBright, 1,		"the blade glows: charged blow of Grievous" },
	{ 0x3A8390,	Do_HandCharge, 1,		"a flare at the middle of his blade" },
	{ 0x3A84D0,	Do_HandChargeEnds, 1,	"it ends" },
	{ 0x400640,	Do_Plain, 0,			"the blade as always" },
	{ 0x4007C0,	Do_Bright, 0,			"the blade glows: charged, critical and finishing blows" },
	{ 0x400960,	Do_ChargeEnds, 0,		"it ends" },
	{ 0x401C70,	ELSEWHERE "the wave of a push: Rules_Pushes in g_rots.c" },
	{ 0x401D10,	Do_Throw, 0,			"the hand that throws" },
	{ 0x401E60,	Do_Rush, 0,			"the pictures that Force speed leaves behind" },
	{ 0x401EA0,	Do_RushKept, 0,		"the same, as long as he runs" },
	{ 0x401EE0,	Do_ImpaleDroid, 0,		"at the blade" },
	{ 0x401F40,	Do_ImpaleBody, 0,		"at the blade" },
	{ 0x4106D0,	Do_Charge, 0,			"a flare at the middle of the blade" },
};

static const showFunc_t *Func_Find( uint32_t address )
{
	int	low = 0, high = (int)ARRAY_LEN( showFuncs ) - 1;

	while ( low <= high )
	{
		const int	middle = ( low + high ) / 2;

		if ( showFuncs[middle].address == address )
		{
			return &showFuncs[middle];
		}
		if ( showFuncs[middle].address < address )
		{
			low = middle + 1;
		}
		else
		{
			high = middle - 1;
		}
	}
	return NULL;
}

/*
===============================================================================

THE RUN

===============================================================================
*/

static float Show_Ground( void *user, const vec3_t origin, float reach )
{
	return show.up;
}

static qboolean Show_Blocked( void *user, const vec3_t from, const vec3_t to )
{
	return qfalse;
}

static qboolean Show_Nobody( void *user, int entity, rotsOther_t *out )
{
	return qfalse;
}

static int Show_Others( void *user, const vec3_t origin, float range, int *entities, int most )
{
	return 0;
}

static void Show_Call( void *user, const rotsFunc_t *func, const rotsCell_t *args, int frame )
{
	const showFunc_t	*one = Func_Find( func->address );

	if ( one && one->call && one->cells <= func->cells )		// a rots.dat of before has no names for them
	{
		show.func = func;
		show.frame = frame;
		one->call( args );
	}
}

static ghost_t *Ghost_Find( int entity )
{
	int	i;

	for ( i = 0; i < numGhosts; i++ )
	{
		if ( ghosts[i].time && ghosts[i].entity == entity )
		{
			return &ghosts[i];
		}
	}
	return NULL;
}

// The one of this fighter, or the one that has not been needed for the longest time.
static ghost_t *Ghost_Get( int entity )
{
	ghost_t	*g = Ghost_Find( entity );
	int		i;

	if ( g )
	{
		return g;
	}
	if ( !ghosts )
	{
		ghosts = (ghost_t *)calloc( MAX_GHOSTS, sizeof( ghost_t ) );
		if ( !ghosts )
		{
			return NULL;
		}
	}
	if ( numGhosts < MAX_GHOSTS )
	{
		g = &ghosts[numGhosts++];
	}
	else
	{
		for ( g = ghosts, i = 1; i < MAX_GHOSTS; i++ )
		{
			if ( ghosts[i].time < g->time )
			{
				g = &ghosts[i];
			}
		}
	}
	memset( g, 0, sizeof( *g ) );
	g->entity = entity;
	return g;
}

void CG_RotsShowRestart( void )
{
	free( ghosts );
	ghosts = NULL;
	numGhosts = 0;
}

static void Ghost_Clear( ghost_t *g, const centity_t *cent, const rotsSeen_t *seen )
{
	const int	entity = g->entity;

	memset( g, 0, sizeof( *g ) );
	g->entity = entity;
	g->teleport = cent->currentState.eFlags & EF_TELEPORT_BIT;
	g->sim.entity = (uint16_t)entity;
	g->sim.cls = (uint8_t)seen->cls;
	g->sim.size = (uint16_t)cent->currentState.iModelScale;
	g->sim.slot = ROTS_NONE;
	g->blades = seen->data->classes[seen->cls].blades;
	g->sim.partner = g->sim.target = g->sim.held = -1;
	g->at = g->lit = -1;
}

static void Frames_Run( ghost_t *g, const rotsSeen_t *seen, int from, int to, int way )
{
	int	left = MAX_CATCH_UP;

	for ( ; ( to - from ) * way >= 0 && left > 0; from += way, left-- )
	{
		g->leaves = BG_RotsShowFrame( seen->data, &g->sim, &show.env, from, g->word );
		g->at = from;
	}
}

// A blade goes in or out: the sound of the saber, once for blades that do it together.
static void Blades_Hear( ghost_t *g, const centity_t *cent, int word )
{
	const clientInfo_t	*ci = Client_Info( cent );
	const int			lit = word >> ROTS_SHOW_OUT & ( ( 1 << HANDS ) - 1 );
	const int			changed = g->lit < 0 || show.quiet || ( cent->currentState.eFlags & EF_DEAD ) ? 0 : g->lit ^ lit;
	qboolean			sounds[2] = { qfalse, qfalse };
	int					hand;

	if ( !( word & ROTS_SHOW_KNOWN ) )
	{
		return;
	}
	g->lit = lit;
	for ( hand = 0; hand < HANDS; hand++ )
	{
		const int			out = lit >> hand & 1;
		const saberInfo_t	*saber = ci && ci->infoValid ? &ci->saber[hand % MAX_SABERS] : NULL;

		if ( !( changed >> hand & 1 ) || ( g->heard[hand][out] && cg.time - g->heard[hand][out] < 2 * DONE_MSEC ) )
		{
			continue;
		}
		g->heard[hand][out] = cg.time;
		if ( sounds[out] || !saber || !saber->model[0] )
		{
			continue;
		}
		sounds[out] = qtrue;
		Tell( "blade", va( "%d %s", hand, out ? "out" : "in" ), "the sound of the saber" );
		if ( out ? saber->soundOn : saber->soundOff )
		{
			trap->S_StartSound( NULL, cent->currentState.number, CHAN_AUTO, out ? saber->soundOn : saber->soundOff );
		}
	}
}

static void Fx_Keep( ghost_t *g, centity_t *cent )
{
	int	i;

	for ( i = 0; i < ONE_SHOT; i++ )
	{
		ghostFx_t	*fx = &g->fx[i];

		if ( !fx->on )
		{
			continue;
		}
		if ( cg.time > fx->ends || !fx->effect )
		{
			fx->on = qfalse;
		}
		else if ( cg.time >= fx->next )
		{
			fx->next = cg.time + Q_max( fx->effect->again, 50 );
			Fx_Play( g, cent, fx );
		}
	}
}

static void Show_Nothing( void *user, const rotsFunc_t *func, const rotsCell_t *args, int frame )
{
}

// The frame at which the script goes on to the sequence that is seen now, by a run that nobody sees. -1 = at none of them.
static int Tail_Find( const ghost_t *g, const rotsSeen_t *seen, int to )
{
	static rotsSim_t	sim;
	rotsEnv_t			env = show.env;
	int					frame, leaves;

	sim = g->sim;
	env.shown = Show_Nothing;
	for ( frame = g->at + 1; frame <= to; frame++ )
	{
		leaves = BG_RotsShowFrame( seen->data, &sim, &env, frame, g->word );
		if ( leaves == seen->slot || leaves == ROTS_NONE )
		{
			return frame;
		}
	}
	return -1;
}

// The last frames of a sequence are mostly not drawn: the rules are ahead of the picture. If there was time enough for the
// frame at which the script goes on, or for the last one, it has come so far. Many orders stand just there.
static void Tail_Run( ghost_t *g, const rotsSeen_t *seen, int msec )
{
	const int	last = BG_RotsShowLast( seen->data, g->sim.cls, g->sim.slot );
	const int	reach = g->at + 2 + (int)( msec * g->speed * ( ROTS_TICKS / 1000.0f ) );
	int			to;

	if ( g->at < 0 || g->speed <= 0.0f || last <= g->at || g->leaves == seen->slot )
	{
		return;
	}
	to = Tail_Find( g, seen, Q_min( reach, last ) );
	if ( to < 0 && !g->looped && last <= reach )
	{
		to = last;
	}
	if ( to >= 0 )
	{
		Frames_Run( g, seen, g->at + 1, to, 1 );
	}
}

// The news of a charged blow came later than its frame. The scripts ask at the start whether the button is held, so
// everything runs once more, and what was to be seen or heard longer ago stays quiet.
static void Shine_Late( ghost_t *g, const rotsSeen_t *seen, int way, int last )
{
	const int		at = g->at, slot = g->sim.slot;
	const int		first = way > 0 ? 0 : last;
	const int		loud = Com_Clampi( 0, Q_max( last, 0 ), at - LATE_SHINE * way );
	const qboolean	quiet = show.quiet;

	if ( at < 0 )
	{
		return;
	}
	show.quiet = qtrue;
	show.frame = -1;
	g->sim.slot = ROTS_NONE;		// he does not leave it
	g->sim.force = g->sim.forceMax;	// it has been paid
	BG_RotsShowStart( seen->data, &g->sim, &show.env, slot, first, g->word );
	if ( ( loud - first ) * way > 0 )
	{
		Frames_Run( g, seen, first, loud - way, way );
	}
	show.quiet = quiet;
	Frames_Run( g, seen, loud, at, way );
}

// Two locked sabers: the clip of both turns round when one of them gains the upper hand. The scripts count for it how
// often each has pressed, which nobody knows here.
static void Lock_Turns( ghost_t *g, const rotsSeen_t *seen )
{
	if ( !show.quiet && !Q_stricmpn( BG_RotsSequenceName( seen->data, seen->cls, seen->slot ), "SaberLockStrug", 14 ) )
	{
		Tell( "blade", "flash in a lock", "a short glow" );
		g->flash[0] = 3;
		g->flashEnds[0] = cg.time + 100 + 80 * 3;
		g->clashNext = 0;
	}
}

// A play list can play the same frames several times: each shot of Grievous' light gun is one round of them. qtrue = he has
// gone back to where the next step begins, and it is no correction of the prediction.
static qboolean Step_Again( ghost_t *g, const rotsSeen_t *seen, int now )
{
	const rotsSeq_t	*seq = BG_RotsSeq( seen->data, seen->cls, seen->slot );
	int				i;

	for ( i = Q_max( g->sim.step, 0 ); seq && i + 1 < seq->numSteps; i++ )
	{
		const rotsStep_t	*step = &seen->data->steps[seq->firstStep + i], *next = step + 1;

		if ( g->at < step->first || g->at > step->last )
		{
			break;
		}
		if ( next->first < step->last - 3 && next->first >= 0 && step->last - g->at <= 3 && now >= next->first && now < step->last - 3 )
		{
			Frames_Run( g, seen, g->at + 1, step->last, 1 );
			memset( g->done, 0, sizeof( g->done ) );
			g->sim.step = (int16_t)( i + 1 );
			Frames_Run( g, seen, next->first, now, 1 );
			return qtrue;
		}
	}
	return qfalse;
}

// Without an order at its end a sequence plays again, also when it is not marked as a loop: Grievous curled up and charging.
static qboolean Goes_Round( const ghost_t *g, const rotsSeen_t *seen, int now, int last, int msec )
{
	const rotsSeq_t	*seq = BG_RotsSeq( seen->data, seen->cls, seen->slot );

	return (qboolean)( g->sim.slot == seen->slot && g->at >= 0 && !seen->looped && seen->speed > 0.0f && seen->frame >= 0.0f
		&& seq && seq->pass[ROTSP_END] == ROTS_NONE && ( g->at - now ) > last / 2
		&& last - g->at <= 2 + (int)( msec * seen->speed * ( ROTS_TICKS / 1000.0f ) ) );
}

/*
==================
CG_RotsShowRun

Lets the script of a fighter run up to the frame that is drawn now. The same guards as for the sounds of the clips
(Cues_Run): what lies before a moment that is seen for the first time only sets what lasts, a small step back is a
correction of the prediction, a large one a loop or the same sequence once more.
==================
*/
void CG_RotsShowRun( centity_t *cent, const rotsSeen_t *seen )
{
	ghost_t				*g = Ghost_Get( cent->currentState.number );
	const rotsClip_t	*clip = BG_RotsClip( seen->data, seen->cls, seen->slot );
	const int			way = seen->speed < 0.0f ? -1 : 1;
	const int			now = way > 0 ? (int)floorf( seen->frame ) : (int)ceilf( seen->frame );
	int					msec, last;
	qboolean			fresh, begins, round;

	if ( !g || !clip )
	{
		return;
	}
	msec = g->time ? cg.time - g->time : -1;
	fresh = (qboolean)( msec < 0 || msec > UNSEEN_MSEC || g->sim.cls != seen->cls
		|| g->teleport != (int)( cent->currentState.eFlags & EF_TELEPORT_BIT ) );
	if ( fresh )
	{
		Ghost_Clear( g, cent, seen );
	}
	g->time = cg.time;

	show.data = seen->data;
	show.ghost = g;
	show.cent = cent;
	show.quiet = (qboolean)( fresh || seen->silent );
	g->silent = seen->silent;
	show.up = cent->currentState.groundEntityNum == ENTITYNUM_NONE ? -1.0f : 0.0f;
	memset( &show.env, 0, sizeof( show.env ) );
	show.env.ground = Show_Ground;
	show.env.blocked = Show_Blocked;
	show.env.other = seen->other ? seen->other : Show_Nobody;
	show.env.others = Show_Others;
	show.env.shown = Show_Call;
	g->sim.tick = (int64_t)cg.time * ROTS_TICKS / 1000;
	g->sim.target = g->sim.chosenTarget = seen->target;
	g->sim.force = seen->force;
	g->sim.forceMax = 1500.0f;
	g->sim.health = g->sim.healthMax = seen->data->classes[seen->cls].health;
	g->sim.healLimit = g->sim.health + ( ( seen->word & ROTS_SHOW_WHOLE ) ? 0.0f : 1.0f );

	last = clip->ticks - ( seen->looped ? 2 : 1 );
	round = Goes_Round( g, seen, now, last, msec );
	begins = (qboolean)( g->sim.slot != seen->slot
		|| ( seen->frame < 0.0f && g->at >= 0 )
		|| ( g->at >= 0 && !seen->looped && !round && ( now - g->at ) * way < 0 && abs( now - g->at ) > clip->ticks / 2 ) );
	if ( begins )
	{
		if ( !fresh )
		{
			Tail_Run( g, seen, msec );
		}
		g->word = seen->word;
		show.frame = -1;
		if ( !BG_RotsShowStart( seen->data, &g->sim, &show.env, seen->slot, Q_max( now, 0 ), g->word ) )
		{
			return;
		}
		g->at = g->leaves = -1;
	}
	else if ( ( seen->word & ROTS_SHOW_SHINES ) && !( g->word & ROTS_SHOW_SHINES ) )
	{
		g->word = seen->word | ( g->word & ROTS_SHOW_HOLDS );
		Shine_Late( g, seen, way, last );
	}
	else
	{	// the server lets go at the frame at which the script throws, or strikes: these two hold until the sequence ends
		g->word = seen->word | ( g->word & ( ROTS_SHOW_SHINES | ROTS_SHOW_HOLDS ) );
	}

	if ( seen->frame >= 0.0f )
	{
		if ( g->at < 0 )
		{	// it may have begun in the middle of its clip. Whoever comes into view has done all of it
			int	from = fresh ? ( seen->looped ? now : way > 0 ? 0 : last ) : (int)floorf( seen->frame - seen->speed * msec * ( ROTS_TICKS / 1000.0f ) ) + way;

			from = Com_Clampi( 0, Q_max( last, 0 ), from );
			Frames_Run( g, seen, ( now - from ) * way < 0 ? now : from, now, way );
		}
		else if ( ( now - g->at ) * way > 0 )
		{
			Frames_Run( g, seen, g->at + way, now, way );
		}
		else if ( now < g->at && way > 0 && Step_Again( g, seen, now ) )
		{
		}
		else if ( round || ( seen->looped && abs( now - g->at ) > clip->ticks / 2 ) )
		{	// it has gone round
			Frames_Run( g, seen, g->at + way, way > 0 ? last : 0, way );
			Frames_Run( g, seen, way > 0 ? 0 : last, now, way );
		}
	}
	if ( !begins && g->speed * seen->speed < 0.0f )
	{
		Lock_Turns( g, seen );
	}
	g->speed = seen->speed;
	g->looped = seen->looped;
	Blades_Hear( g, cent, seen->word );
	if ( !seen->silent )
	{
		Fx_Keep( g, cent );
	}
}

/*
===============================================================================

WHAT THE BLADES AND THE BODY ASK

===============================================================================
*/

static const ghost_t *Ghost_Now( const centity_t *cent )
{
	const ghost_t	*g = numGhosts && ( cent->currentState.eFlags & EF_ROTS_COMBAT ) ? Ghost_Find( cent->currentState.number ) : NULL;

	return g && cg.time - g->time <= UNSEEN_MSEC && cg.time >= g->time ? g : NULL;
}

// How much wider the blade glows than always.
float CG_RotsBladeGlow( const centity_t *cent, int saberNum )
{
	const ghost_t	*g = Ghost_Now( cent );
	float			glow = 1.0f;

	if ( !g || saberNum < 0 || saberNum >= HANDS )
	{
		return 1.0f;
	}
	if ( g->bright >> saberNum & 1 )
	{
		glow = 1.7f + 0.3f * sinf( cg.time * 0.02f );
	}
	if ( g->flashEnds[saberNum] > cg.time )
	{
		glow = Q_max( glow, 1.0f + 0.5f * g->flash[saberNum] * Q_min( ( g->flashEnds[saberNum] - cg.time ) / 150.0f, 1.0f ) );
	}
	return glow;
}

// Blades of two hands go in and out each on its own, and a weapon can be put away. saberHolstered only says whether any
// blade is out.
qboolean CG_RotsBladeOff( const centity_t *cent, int saberNum )
{
	const ghost_t	*g = Ghost_Now( cent );

	if ( !g || !( g->word & ROTS_SHOW_KNOWN ) || cent->currentState.saberInFlight || saberNum < 0 || saberNum >= Q_min( MAX_SABERS, g->blades ) )
	{
		return qfalse;
	}
	return (qboolean)( ( g->word >> ( ROTS_SHOW_AWAY + saberNum ) & 1 ) || !( g->word >> ( ROTS_SHOW_OUT + saberNum ) & 1 ) );
}

// The move whose trail the blade has.
int CG_RotsTrailMove( const centity_t *cent, int saberNum )
{
	const ghost_t	*g = Ghost_Now( cent );

	if ( !g || !g->trails || saberNum < 0 || saberNum >= HANDS )
	{
		return cent->currentState.saberMove;
	}
	return g->trail[saberNum] == 2 ? LS_A_T2B : LS_READY;
}

// The NicJK blades sweep a little without a move as well. The original's do only when a script says so.
qboolean CG_RotsTrailOff( const centity_t *cent, int saberNum )
{
	const ghost_t	*g = Ghost_Now( cent );

	return (qboolean)( g && g->trails && saberNum >= 0 && saberNum < HANDS && !g->trail[saberNum] );
}

// The body has been drawn: a shell around it, and the flash of a gun in the hand.
void CG_RotsShell( centity_t *cent, const refEntity_t *body )
{
	const ghost_t	*g = Ghost_Now( cent );
	refEntity_t		more;
	vec3_t			forward;
	int				i, flags = 0;

	if ( !g || ( cent->currentState.eFlags & EF_DEAD ) )
	{
		return;
	}
	for ( i = 0; i < ONE_SHOT; i++ )
	{
		flags |= g->fx[i].on && g->fx[i].effect ? g->fx[i].effect->flags : 0;
	}
	if ( flags & ( SHELL | SHELL_GREEN ) )
	{
		more = *body;
		more.renderfx &= ~( RF_RGB_TINT | RF_FORCE_ENT_ALPHA );
		more.customShader = ( flags & SHELL ) ? cgs.media.playerShieldDamage : cgs.media.protectShader;
		more.shaderRGBA[0] = 0;
		more.shaderRGBA[1] = ( flags & SHELL ) ? 0 : 128;
		more.shaderRGBA[2] = ( flags & SHELL ) ? 255 : 0;
		more.shaderRGBA[3] = 254;
		trap->R_AddRefEntityToScene( &more );
	}
	if ( g->muzzleEnds > cg.time )
	{
		memset( &more, 0, sizeof( more ) );
		if ( !Bone_Place( cent, "weapon_R", more.origin ) )
		{
			return;
		}
		AngleVectors( cent->lerpAngles, forward, NULL, NULL );
		VectorMA( more.origin, MUZZLE_AHEAD, forward, more.origin );
		more.reType = RT_SPRITE;
		more.customShader = trap->R_RegisterShader( "gfx/effects/blasterFrontFlash" );
		more.radius = 10.0f;
		more.rotation = (float)( g->muzzleEnds % 360 );
		more.shaderRGBA[0] = more.shaderRGBA[1] = more.shaderRGBA[2] = more.shaderRGBA[3] = 255;
		trap->R_AddRefEntityToScene( &more );
		trap->R_AddLightToScene( more.origin, 120.0f, 1.0f, 0.5f, 0.3f );
	}
}

// The pictures of Force speed, also in a move that rushes ahead.
qboolean CG_RotsRushes( const centity_t *cent )
{
	const ghost_t	*g = Ghost_Now( cent );

	return (qboolean)( g && g->rushEnds > cg.time );
}

#define CLASH_NEAR		5.0f		// units between the middles of two blades that touch
#define CLASH_NEAR_LOCK	8.0f		// the clips of a lock were made for the original's bodies, a body may be a little larger or smaller
#define CLASH_ONCE		400			// msec: a blow that meets a blade
#define CLASH_LOCK		180			// msec: locked blades go on grating, at uneven times
#define CLASH_LOCK_MORE	170
#define CLASH_FLARES	3				// one flare for so many of these: it hides both fighters

// Where two blades are nearest to each other. Returns the distance: its sign says on which side the second one is, so it
// changes when one goes through the other. qfalse in "inside": the nearest point is beyond an end.
static float Blades_Apart( const blade_t *a, const blade_t *b, vec3_t point, qboolean *inside )
{
	vec3_t	between, across, onA, onB;
	float	along, atA, atB, dA, dB, side, sine;

	VectorSubtract( b->base, a->base, between );
	along = DotProduct( a->dir, b->dir );
	sine = 1.0f - along * along;
	dA = DotProduct( between, a->dir );
	dB = DotProduct( between, b->dir );
	atA = sine > 0.001f ? ( dA - along * dB ) / sine : a->length * 0.5f;
	*inside = (qboolean)( sine > 0.001f && atA >= 0.0f && atA <= a->length );
	atA = Com_Clamp( 0.0f, a->length, atA );
	atB = atA * along - dB;
	*inside = (qboolean)( *inside && atB >= 0.0f && atB <= b->length );
	atB = Com_Clamp( 0.0f, b->length, atB );
	atA = Com_Clamp( 0.0f, a->length, atB * along + dA );
	VectorMA( a->base, atA, a->dir, onA );
	VectorMA( b->base, atB, b->dir, onB );
	VectorAdd( onA, onB, point );
	VectorScale( point, 0.5f, point );
	CrossProduct( a->dir, b->dir, across );
	side = DotProduct( between, across );
	return side < 0.0f ? -Distance( onA, onB ) : Distance( onA, onB );
}

static qboolean Is_Locked( const ghost_t *g )
{
	return (qboolean)( show.data && !Q_stricmpn( BG_RotsSequenceName( show.data, g->sim.cls, g->sim.slot ), "SaberLock", 9 ) );
}

static qboolean Is_Blocking( const ghost_t *g )
{
	const char	*name = show.data ? BG_RotsSequenceName( show.data, g->sim.cls, g->sim.slot ) : "";

	return (qboolean)( !Q_stricmpn( name, "Block", 5 ) || !Q_stricmpn( name, "TrapShunt", 9 ) );
}

// Jedi Academy's own clash, or that of the hilt: sparks, flare and sound, as EV_SABER_BLOCK shows a blow that is stopped.
static void Clash_Show( const centity_t *cent, int hand, vec3_t point, qboolean flare )
{
	const clientInfo_t	*client = Client_Info( cent );
	const saberInfo_t	*saber = client && client->infoValid && hand < MAX_SABERS ? &client->saber[hand] : NULL;
	vec3_t				up = { 0.0f, 0.0f, 1.0f };

	trap->FX_PlayEffectID( saber && saber->blockEffect ? saber->blockEffect : cgs.effects.mSaberBlock, point, up, -1, -1, qfalse );
	trap->S_StartSound( point, cent->currentState.number, CHAN_AUTO, saber && saber->blockSound[0]
		? saber->blockSound[Q_irand( 0, 2 )] : trap->S_RegisterSound( va( "sound/weapons/saber/saberblock%d.wav", Q_irand( 1, 9 ) ) ) );
	if ( flare && ( !saber || !( saber->saberFlags2 & SFL2_NO_CLASH_FLARE ) ) )
	{
		cg_saberFlashTime = cg.time - 50;
		VectorCopy( point, cg_saberFlashPos );
	}
}

// Does this blade meet one of somebody else that has been drawn in the same picture? Counted are locked sabers and a
// blow that meets a blade; a blow against a block is the server's word.
static void Blade_Clashes( ghost_t *g, const centity_t *cent, int hand )
{
	const qboolean	locked = Is_Locked( g );
	const blade_t	*mine = g->drawn[hand];
	int				i, k;

	if ( g->silent || g->clashNext > cg.time || ( !locked && Is_Blocking( g ) ) )
	{
		return;
	}
	for ( i = 0; i < numGhosts; i++ )
	{
		ghost_t	*other = &ghosts[i];

		if ( other == g || other->time != cg.time || other->silent || other->clashNext > cg.time || Is_Locked( other ) != locked || ( !locked && Is_Blocking( other ) ) )
		{
			continue;
		}
		for ( k = 0; k < HANDS; k++ )
		{
			const blade_t	*his = other->drawn[k];
			vec3_t			point, before;
			float			apart, was;
			qboolean		inside, wasInside, flare;

			if ( his[0].time != cg.time || ( !locked && g->trail[hand] != 2 && other->trail[k] != 2 ) )
			{
				continue;
			}
			apart = Blades_Apart( &mine[0], &his[0], point, &inside );
			if ( fabsf( apart ) > ( locked ? CLASH_NEAR_LOCK : CLASH_NEAR ) )
			{	// not near now: has one gone through the other since the last picture?
				if ( !inside || !mine[1].time || cg.time - mine[1].time > 100 || his[1].time != mine[1].time )
				{
					continue;
				}
				was = Blades_Apart( &mine[1], &his[1], before, &wasInside );
				if ( !wasInside || was * apart >= 0.0f )
				{
					continue;
				}
				VectorAdd( point, before, point );
				VectorScale( point, 0.5f, point );
			}
			if ( cg_rotsDebug.integer >= 2 )
			{
				trap->Print( "ROTS clash %d: %d and %d, %s, %.1f apart\n", cg.time, g->entity, other->entity, locked ? "locked" : "a blow", apart );
			}
			// the first touch, and when one gains the upper hand (Lock_Turns)
			flare = (qboolean)( !locked || !g->clashNext || !other->clashNext || cg.time - g->clashNext > CLASH_ONCE || !Q_irand( 0, CLASH_FLARES - 1 ) );
			g->clashNext = other->clashNext = cg.time + ( locked ? CLASH_LOCK + Q_irand( 0, CLASH_LOCK_MORE ) : CLASH_ONCE );
			Clash_Show( cent, hand, point, flare );
			return;
		}
	}
}

// The blade has been drawn. rgb: 0 to 255
void CG_RotsBladeDrawn( const centity_t *cent, int saberNum, const vec3_t base, const vec3_t dir, float length, const vec3_t rgb )
{
	ghost_t		*g = (ghost_t *)Ghost_Now( cent );
	refEntity_t	flare;
	int			i;

	if ( !g || saberNum < 0 || saberNum >= HANDS || length < 4.0f )
	{
		return;
	}
	VectorMA( base, length * 0.5f, dir, g->middle[saberNum] );
	g->middleTime[saberNum] = cg.time;
	if ( g->drawn[saberNum][0].time != cg.time )
	{	// a mirror draws him twice
		g->drawn[saberNum][1] = g->drawn[saberNum][0];
		g->drawn[saberNum][0].time = cg.time;
		VectorCopy( base, g->drawn[saberNum][0].base );
		VectorCopy( dir, g->drawn[saberNum][0].dir );
		g->drawn[saberNum][0].length = length;
		Blade_Clashes( g, cent, saberNum );
	}
	if ( !( g->charge >> saberNum & 1 ) )
	{
		return;
	}
	memset( &flare, 0, sizeof( flare ) );
	flare.reType = RT_SPRITE;
	flare.customShader = cgs.media.saberIgnitionFlare;
	VectorCopy( g->middle[saberNum], flare.origin );
	flare.radius = 20.0f + 5.0f * sinf( cg.time * 0.03f );
	for ( i = 0; i < 3; i++ )
	{
		flare.shaderRGBA[i] = (byte)Com_Clampi( 0, 255, (int)rgb[i] );
	}
	flare.shaderRGBA[3] = 255;
	trap->R_AddRefEntityToScene( &flare );
	flare.radius *= 0.4f;
	flare.shaderRGBA[0] = flare.shaderRGBA[1] = flare.shaderRGBA[2] = 255;
	trap->R_AddRefEntityToScene( &flare );
}

/*
===============================================================================

THE LIST

===============================================================================
*/

#define MAX_LISTED	192
#define MAX_HANDLES	64

typedef struct listed_s {
	const char	*kind;
	const char	*name;
	int			count;
} listed_t;

static struct {
	listed_t	names[MAX_LISTED];
	int			numNames;
	int			*funcs;					// times each function is called
	const rotsData_t	*data;
	int			cls;
	int			created[MAX_HANDLES], numCreated;	// effects that a script makes, and those that one lets begin
	int			begun[MAX_HANDLES], numBegun;
	char		unknown[MAX_HANDLES][16];
} list;

static void List_Name( const char *kind, const char *name )
{
	int	i;

	for ( i = 0; i < list.numNames; i++ )
	{
		if ( !strcmp( list.names[i].kind, kind ) && !Q_stricmp( list.names[i].name, name ) )
		{
			list.names[i].count++;
			return;
		}
	}
	if ( list.numNames < MAX_LISTED )
	{
		list.names[list.numNames].kind = kind;
		list.names[list.numNames].name = name;
		list.names[list.numNames++].count = 1;
	}
}

static void List_Handle( int *handles, int *count, int handle )
{
	int	i;

	for ( i = 0; i < *count && handles[i] != handle; i++ )
	{
	}
	if ( handle && i == *count && i < MAX_HANDLES )
	{
		handles[( *count )++] = handle;
	}
}

// Effects that begin although no script makes them and showMade does not know them either.
static void List_Unknown( void )
{
	int	i, k;

	for ( i = 0; i < list.numBegun; i++ )
	{
		for ( k = 0; k < list.numCreated && list.created[k] != list.begun[i]; k++ )
		{
		}
		if ( k == list.numCreated )
		{
			Com_sprintf( list.unknown[i], sizeof( list.unknown[i] ), "kept at %X", list.begun[i] );
			List_Name( "effect", list.unknown[i] );
		}
	}
}

static void List_Call( void *user, const rotsFunc_t *func, const rotsCell_t *args, int frame )
{
	const showFunc_t	*one = Func_Find( func->address );

	list.funcs[func - list.data->funcs]++;
	if ( one && one->cells > func->cells )
	{
		return;
	}
	if ( func->address == 0x175FA0 || func->address == 0x176000 )
	{
		List_Name( "effect", Text( list.data, args[1].i ) );
		List_Handle( list.created, &list.numCreated, args[0].i );
	}
	else if ( func->address == 0x1760B0 && args[0].i && args[1].i == 4 )
	{
		const showMade_t	*made = Made_Find( list.data, list.cls, args[0].i );

		if ( made )
		{
			List_Name( "effect", made->name );
		}
		else
		{
			List_Handle( list.begun, &list.numBegun, args[0].i );
		}
	}
	else if ( func->address == 0x17AD20 )
	{
		List_Name( "sound", Text( list.data, args[0].i ) );
	}
	else if ( func->address == 0x17ACC0 )
	{
		List_Name( "voice", Text( list.data, args[0].i ) );
	}
}

// Every sequence of every class once: plain, charged, and without enough Force.
static void List_Scripts( const rotsData_t *data )
{
	byte		*seen = (byte *)calloc( data->num[ROTSL_SEQS], 1 );
	rotsSim_t	*sim = (rotsSim_t *)calloc( 1, sizeof( *sim ) );
	rotsEnv_t	env;
	int			cls, slot, pass, frame;

	memset( &env, 0, sizeof( env ) );
	env.ground = Show_Ground;
	env.blocked = Show_Blocked;
	env.other = Show_Nobody;
	env.others = Show_Others;
	env.shown = List_Call;
	for ( cls = 0; seen && sim && cls < data->num[ROTSL_CLASSES]; cls++ )
	{
		for ( slot = 0; slot < data->classes[cls].numSlots; slot++ )
		{
			const rotsSlot_t	*one = BG_RotsSlot( data, cls, slot );
			const rotsClip_t	*clip = one ? BG_RotsClip( data, cls, slot ) : NULL;

			if ( !clip || one->seq >= data->num[ROTSL_SEQS] || seen[one->seq] )
			{
				continue;
			}
			seen[one->seq] = 1;
			list.cls = cls;
			for ( pass = 0; pass < 3; pass++ )
			{
				const int	word = ROTS_SHOW_KNOWN | ROTS_SHOW_HOLDS | ROTS_SHOW_ARMS | ( pass == 0 ? ROTS_SHOW_PAYS : pass == 1 ? ROTS_SHOW_SHINES : 0 );

				memset( sim, 0, sizeof( *sim ) );
				sim->cls = (uint8_t)cls;
				sim->slot = ROTS_NONE;
				sim->target = sim->partner = sim->held = -1;
				sim->force = pass == 2 ? 0.0f : 1500.0f;
				sim->forceMax = 1500.0f;
				sim->healLimit = 1.0f;
				if ( !BG_RotsShowStart( data, sim, &env, slot, 0, word ) )
				{
					continue;
				}
				for ( frame = 0; frame < clip->ticks; frame++ )
				{
					BG_RotsShowFrame( data, sim, &env, frame, word );
				}
				BG_RotsShowLeave( data, sim, &env );
			}
		}
	}
	free( seen );
	free( sim );
	List_Unknown();
}

static const char *List_Answer( const listed_t *one, qboolean *open )
{
	const showSound_t	*sound = !strcmp( one->kind, "sound" ) ? Sound_Find( one->name ) : NULL;
	const showEffect_t	*effect = !strcmp( one->kind, "effect" ) ? Effect_Find( one->name ) : NULL;
	const showLine_t	*line = !strcmp( one->kind, "voice" ) ? Line_Find( one->name ) : NULL;

	*open = (qboolean)( !sound && !effect && !line );
	if ( *open )
	{
		return S_COLOR_YELLOW "no line in cg_rots_show.c" S_COLOR_WHITE;
	}
	if ( sound )
	{
		return sound->sound ? sound->sound : sound->note;
	}
	if ( effect )
	{
		return Effect_Ours( effect );
	}
	return line->sound ? line->sound : line->note;
}

// rots_shows: what the scripts order and what becomes of it
void CG_RotsShows( const rotsData_t *data )
{
	int	i, open = 0, older = 0;

	memset( &list, 0, sizeof( list ) );
	list.data = data;
	list.funcs = (int *)calloc( data->num[ROTSL_FUNCS], sizeof( int ) );
	if ( !list.funcs )
	{
		return;
	}
	List_Scripts( data );
	trap->Print( "Orders of the scripts\n" );
	for ( i = 0; i < data->num[ROTSL_FUNCS]; i++ )
	{
		const rotsFunc_t	*func = &data->funcs[i];
		const showFunc_t	*one = Func_Find( func->address );

		if ( func->kind != ROTSK_PRESENTATION )
		{
			continue;
		}
		open += !one;
		older += one && one->cells > func->cells;
		trap->Print( "  %06X %-18s %6d  %s\n", func->address, ROTS_STRING( data, func->name ), list.funcs[i],
			one ? one->note : S_COLOR_YELLOW "no line in cg_rots_show.c" S_COLOR_WHITE );
	}
	for ( i = 0; i < data->num[ROTSL_CUES]; i++ )
	{
		const char	*name = ROTS_STRING( data, data->cues[i].name );

		if ( data->cues[i].kind == ROTSCUE_SOUND && Q_stricmpn( name, "fs_", 3 ) && Q_stricmpn( name, "grievous_fs_", 12 ) )
		{
			List_Name( "sound", name );
		}
	}
	trap->Print( "Names\n" );
	for ( i = 0; i < list.numNames; i++ )
	{
		qboolean	none;
		const char	*answer = List_Answer( &list.names[i], &none );

		open += none;
		trap->Print( "  %-6s %-36s %5d  %s\n", list.names[i].kind, list.names[i].name, list.names[i].count, answer );
	}
	if ( older )
	{
		trap->Print( S_COLOR_YELLOW "%s was made by an older rots.py, without the names of the effects: they are not shown.\n", ROTS_DAT_PATH );
	}
	trap->Print( "%d without a line%s\n", open, list.numNames == MAX_LISTED ? ", and the list is full" : "" );
	free( list.funcs );
	list.funcs = NULL;
}
