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

// NicJK campaign: SP's NPC-only weapons (WP_BOT_LASER .. WP_NOGHRI_STICK) on the client - their looks as SP's
// cg_weapons.cpp / FX_*.cpp / ext_data/weapons.dat have them. They have no item: players never have them, so
// they are only ever drawn on NPCs (and their shots). Those without a third-person model in SP (noweap.md3:
// the AT-ST's, the TIE's, the probe's...) have none here either.

#include "cg_local.h"
#include "fx_local.h"

static fxHandle_t	spfxATSTShot, spfxATSTWallImpact;
static fxHandle_t	spfxATSTSideMainShot, spfxATSTSideAltShot, spfxATSTSideMainImpact, spfxATSTSideAltExplosion;
static fxHandle_t	spfxEmplacedShotNPC, spfxEmplacedWallImpact;
static fxHandle_t	spfxTuskenShot, spfxTuskenHit, spfxTuskenHitWall;
static fxHandle_t	spfxNoghriShot, spfxNoghriImpact;

/* SP's third-person model of each (its weapons.dat weaponmodel, as SP's G_CreateG2AttachedWeaponModel makes the
   _w.glm of it) - NULL: none in SP */
const char *CG_NPCOnlyWeaponWorldModel( int weaponNum )
{
	switch ( weaponNum )
	{
	case WP_JAWA:			return "models/weapons2/jawa/jawa_gun_w.glm";
	case WP_TUSKEN_RIFLE:	return "models/weapons2/tusken_rifle/tusken_rifle_w.glm";
	case WP_TUSKEN_STAFF:	return "models/weapons2/tusken_staff/tusken_staff_w.glm";
	case WP_SCEPTER:		return "models/weapons2/sith_scepter/sith_scepter_w.glm";
	case WP_NOGHRI_STICK:	return "models/weapons2/noghri_stick/noghri_stick_w.glm";
	default:				return NULL;
	}
}

static const char *CG_NPCOnlyWeaponMD3( int weaponNum )
{
	switch ( weaponNum )
	{
	case WP_JAWA:			return "models/weapons2/jawa/jawa_gun.md3";
	case WP_TUSKEN_RIFLE:	return "models/weapons2/tusken_rifle/tusken_rifle.md3";
	case WP_TUSKEN_STAFF:	return "models/weapons2/tusken_staff/tusken_staff.md3";
	case WP_SCEPTER:		return "models/weapons2/sith_scepter/sith_scepter.md3";
	case WP_NOGHRI_STICK:	return "models/weapons2/noghri_stick/noghri_stick.md3";
	default:				return NULL;
	}
}

/* SP's trail: shortened for a moment just after it is fired, so the tail does not clip */
static void CG_SPShotForward( centity_t *cent, vec3_t forward, int shortenMs )
{
	int dif;

	if ( VectorNormalize2( cent->currentState.pos.trDelta, forward ) == 0.0f )
	{
		forward[2] = 1.0f;
	}
	if ( shortenMs > 0 )
	{
		dif = cg.time - cent->currentState.pos.trTime;
		if ( dif < shortenMs )
		{
			if ( dif < 0 )
			{
				dif = 0;
			}
			VectorScale( forward, ( dif / (float)shortenMs ) * 0.95f + 0.05f, forward );
		}
	}
}

// SP's FX_ATSTMainProjectileThink
static void FX_ATSTMainProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;
	CG_SPShotForward( cent, forward, 30 );
	trap->FX_PlayEffectID( spfxATSTShot, cent->lerpOrigin, forward, -1, -1, qfalse );
}

// SP's FX_ATSTSideMainProjectileThink
static void FX_ATSTSideMainProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;
	CG_SPShotForward( cent, forward, 0 );
	trap->FX_PlayEffectID( spfxATSTSideMainShot, cent->lerpOrigin, forward, -1, -1, qfalse );
}

// SP's FX_ATSTSideAltProjectileThink
static void FX_ATSTSideAltProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;
	CG_SPShotForward( cent, forward, 0 );
	trap->FX_PlayEffectID( spfxATSTSideAltShot, cent->lerpOrigin, forward, -1, -1, qfalse );
}

// SP's FX_EmplacedProjectileThink: an NPC's short emplaced shot (SP's WP_EmplacedFire, which a TIE fighter's and a
// rapid-fire concussion's main fire use, fires it as an emplaced gun's - its green TIE shot is only its turrets')
static void FX_SPEmplacedProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;
	CG_SPShotForward( cent, forward, 75 );
	trap->FX_PlayEffectID( spfxEmplacedShotNPC, cent->lerpOrigin, forward, -1, -1, qfalse );
}

// SP's FX_TuskenShotProjectileThink
static void FX_TuskenShotProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;
	CG_SPShotForward( cent, forward, 75 );
	trap->FX_PlayEffectID( spfxTuskenShot, cent->lerpOrigin, forward, -1, -1, qfalse );
}

// SP's FX_NoghriShotProjectileThink
static void FX_NoghriShotProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;
	CG_SPShotForward( cent, forward, 75 );
	trap->FX_PlayEffectID( spfxNoghriShot, cent->lerpOrigin, forward, -1, -1, qfalse );
}

/* CG_RegisterWeapon for SP's NPC-only weapons (no item): SP's CG_RegisterWeapon and weapons.dat */
void CG_RegisterNPCOnlyWeapon( int weaponNum, weaponInfo_t *weaponInfo )
{
	const char	*md3 = CG_NPCOnlyWeaponMD3( weaponNum );
	vec3_t		mins, maxs;
	int			i;

	if ( md3 )
	{
		weaponInfo->weaponModel = trap->R_RegisterModel( md3 );
		trap->R_ModelBounds( weaponInfo->weaponModel, mins, maxs );
		for ( i = 0; i < 3; i++ )
		{
			weaponInfo->weaponMidpoint[i] = mins[i] + 0.5f * ( maxs[i] - mins[i] );
		}
	}

	switch ( weaponNum )
	{
	case WP_BOT_LASER:	// its shot is a bryar bolt (SP's WP_BotLaser)
	case WP_JAWA:		// SP's WP_FireBryarPistol
		CG_RegisterWeapon( WP_BRYAR_PISTOL );
		if ( weaponNum == WP_JAWA )
		{
			weaponInfo->muzzleEffect = trap->FX_RegisterEffect( "bryar/muzzle_flash" );
			weaponInfo->altMuzzleEffect = weaponInfo->muzzleEffect;
			weaponInfo->flashSound[0] = trap->S_RegisterSound( "sound/weapons/bryar/fire.wav" );
			weaponInfo->altFlashSound[0] = weaponInfo->flashSound[0];
		}
		weaponInfo->missileTrailFunc = FX_BryarProjectileThink;
		weaponInfo->altMissileTrailFunc = FX_BryarProjectileThink;
		break;

	case WP_ATST_MAIN:
		weaponInfo->muzzleEffect = trap->FX_RegisterEffect( "emplaced/muzzle_flash" );
		weaponInfo->altMuzzleEffect = weaponInfo->muzzleEffect;
		weaponInfo->missileTrailFunc = FX_ATSTMainProjectileThink;
		weaponInfo->altMissileTrailFunc = FX_ATSTMainProjectileThink;
		spfxATSTShot = trap->FX_RegisterEffect( "atst/shot" );
		spfxATSTWallImpact = trap->FX_RegisterEffect( "atst/wall_impact" );
		spfxEmplacedWallImpact = trap->FX_RegisterEffect( "emplaced/wall_impact" );
		break;

	case WP_ATST_SIDE:
		weaponInfo->muzzleEffect = trap->FX_RegisterEffect( "emplaced/muzzle_flash" );
		weaponInfo->altMuzzleEffect = weaponInfo->muzzleEffect;
		weaponInfo->missileTrailFunc = FX_ATSTSideMainProjectileThink;
		weaponInfo->altMissileTrailFunc = FX_ATSTSideAltProjectileThink;
		weaponInfo->altMissileModel = trap->R_RegisterModel( "models/weapons2/merr_sonn/projectile.md3" );
		spfxATSTSideMainShot = trap->FX_RegisterEffect( "atst/side_main_shot" );
		spfxATSTSideAltShot = trap->FX_RegisterEffect( "atst/side_alt_shot" );
		spfxATSTSideMainImpact = trap->FX_RegisterEffect( "atst/side_main_impact" );
		spfxATSTSideAltExplosion = trap->FX_RegisterEffect( "atst/side_alt_explosion" );
		break;

	case WP_TIE_FIGHTER:
	case WP_RAPID_FIRE_CONC:
		weaponInfo->muzzleEffect = trap->FX_RegisterEffect( "emplaced/muzzle_flash" );
		weaponInfo->altMuzzleEffect = weaponInfo->muzzleEffect;
		weaponInfo->missileTrailFunc = FX_SPEmplacedProjectileThink;
		weaponInfo->altMissileTrailFunc = FX_SPEmplacedProjectileThink;
		spfxEmplacedShotNPC = trap->FX_RegisterEffect( "emplaced/shotNPC" );
		spfxEmplacedWallImpact = trap->FX_RegisterEffect( "emplaced/wall_impact" );
		trap->FX_RegisterEffect( "ships/imp_blastershot" );	// (SP registers it with the TIE's)
		if ( weaponNum == WP_RAPID_FIRE_CONC )
		{	// its alt is the repeater's alt (SP's repeater_alt_func; the shot is fired as WP_REPEATER)
			CG_RegisterWeapon( WP_REPEATER );
		}
		break;

	case WP_TUSKEN_RIFLE:
		weaponInfo->muzzleEffect = trap->FX_RegisterEffect( "tusken/muzzle_flash" );
		weaponInfo->altMuzzleEffect = weaponInfo->muzzleEffect;
		weaponInfo->missileTrailFunc = FX_TuskenShotProjectileThink;
		weaponInfo->altMissileTrailFunc = FX_TuskenShotProjectileThink;
		weaponInfo->missileDlight = weaponInfo->altMissileDlight = 50;
		VectorSet( weaponInfo->missileDlightColor, 1.0f, 0.75f, 0.25f );
		VectorSet( weaponInfo->altMissileDlightColor, 1.0f, 0.75f, 0.25f );
		weaponInfo->selectSound = trap->S_RegisterSound( "sound/weapons/disruptor/select.wav" );
		spfxTuskenShot = trap->FX_RegisterEffect( "tusken/shot" );
		spfxTuskenHit = trap->FX_RegisterEffect( "tusken/hit" );
		spfxTuskenHitWall = trap->FX_RegisterEffect( "tusken/hitwall" );
		// its melee
		trap->FX_RegisterEffect( "melee/punch_impact" );
		break;

	case WP_TUSKEN_STAFF:
		trap->FX_RegisterEffect( "melee/punch_impact" );
		trap->FX_RegisterEffect( "melee/kick_impact" );
		for ( i = 1; i <= 4; i++ )
		{
			trap->S_RegisterSound( va( "sound/weapons/tusken_staff/stickhit%d.wav", i ) );
		}
		break;

	case WP_SCEPTER:	// its beam is the disruptor's main shot (SP's WP_FireScepter)
		CG_RegisterWeapon( WP_DISRUPTOR );
		trap->R_RegisterShader( "gfx/misc/dr1" );
		break;

	case WP_NOGHRI_STICK:
		weaponInfo->muzzleEffect = trap->FX_RegisterEffect( "noghri_stick/muzzle_flash" );
		weaponInfo->altMuzzleEffect = weaponInfo->muzzleEffect;
		weaponInfo->missileTrailFunc = FX_NoghriShotProjectileThink;
		weaponInfo->altMissileTrailFunc = FX_NoghriShotProjectileThink;
		spfxNoghriShot = trap->FX_RegisterEffect( "noghri_stick/shot" );
		spfxNoghriImpact = trap->FX_RegisterEffect( "noghri_stick/flesh_impact" );
		trap->FX_RegisterEffect( "noghri_stick/gas_cloud" );
		break;

	default:
		break;
	}
}

/* CG_MissileHitWall for them - SP's - qfalse: not one of them */
qboolean CG_NPCOnlyWeaponHitWall( int weapon, vec3_t origin, vec3_t dir, qboolean altFire )
{
	if ( !BG_NPCOnlyWeapon( weapon ) )
	{
		return qfalse;
	}
	CG_RegisterWeapon( weapon );

	switch ( weapon )
	{
	case WP_BOT_LASER:
	case WP_JAWA:
		FX_BryarHitWall( origin, dir );
		break;
	case WP_ATST_MAIN:
		trap->FX_PlayEffectID( spfxATSTWallImpact, origin, dir, -1, -1, qfalse );
		break;
	case WP_ATST_SIDE:
		trap->FX_PlayEffectID( altFire ? spfxATSTSideAltExplosion : spfxATSTSideMainImpact, origin, dir, -1, -1, qfalse );
		break;
	case WP_TIE_FIGHTER:
	case WP_RAPID_FIRE_CONC:
		trap->FX_PlayEffectID( spfxEmplacedWallImpact, origin, dir, -1, -1, qfalse );
		break;
	case WP_TUSKEN_RIFLE:
		trap->FX_PlayEffectID( spfxTuskenHitWall, origin, dir, -1, -1, qfalse );
		break;
	case WP_NOGHRI_STICK:
		trap->FX_PlayEffectID( spfxNoghriImpact, origin, dir, -1, -1, qfalse );	// (SP: no wall impact of its own)
		break;
	default:
		break;
	}
	return qtrue;
}

/* CG_MissileHitPlayer for them - SP's - qfalse: not one of them */
qboolean CG_NPCOnlyWeaponHitPlayer( int weapon, vec3_t origin, vec3_t dir, qboolean altFire, qboolean humanoid )
{
	if ( !BG_NPCOnlyWeapon( weapon ) )
	{
		return qfalse;
	}
	CG_RegisterWeapon( weapon );

	switch ( weapon )
	{
	case WP_BOT_LASER:
	case WP_JAWA:
		FX_BryarHitPlayer( origin, dir, humanoid );
		break;
	case WP_ATST_MAIN:
		trap->FX_PlayEffectID( spfxEmplacedWallImpact, origin, dir, -1, -1, qfalse );	// (SP's: FX_EmplacedHitWall)
		break;
	case WP_ATST_SIDE:
		trap->FX_PlayEffectID( altFire ? spfxATSTSideAltExplosion : spfxATSTSideMainImpact, origin, dir, -1, -1, qfalse );
		break;
	case WP_TIE_FIGHTER:
	case WP_RAPID_FIRE_CONC:
		trap->FX_PlayEffectID( spfxEmplacedWallImpact, origin, dir, -1, -1, qfalse );
		break;
	case WP_TUSKEN_RIFLE:
		trap->FX_PlayEffectID( spfxTuskenHit, origin, dir, -1, -1, qfalse );
		break;
	case WP_NOGHRI_STICK:
		trap->FX_PlayEffectID( spfxNoghriImpact, origin, dir, -1, -1, qfalse );
		break;
	default:
		break;
	}
	return qtrue;
}
