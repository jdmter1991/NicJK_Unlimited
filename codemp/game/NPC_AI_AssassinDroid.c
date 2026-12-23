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

// NicJK campaign: SP's assassin droid (OpenJK code/game/AI_AssassinDroid.cpp and its CheckArmor rules in
// g_combat.cpp, GPLv2): a bubble shield that recharges from its armor, shocks and shoves whoever comes near, drops
// while it fires, and soaks up most damage types. It otherwise fights as a stormtrooper.
// MP: the shield is its model's "force_shield" surface (a toggleable surface, so the clients see it); SP's
// PW_GALAK_SHIELD shell and the shock powerup become the surface and MP's electrify effect.

#include "b_local.h"

#define	ASSASSIN_SHIELD_SIZE	75
#define TURN_ON					0x00000000
#define TURN_OFF				0x00000100

static qboolean BubbleShield_IsOn( gentity_t *self )
{
	return ( self->flags & FL_SHIELDED ) ? qtrue : qfalse;
}

static void BubbleShield_TurnOn( gentity_t *self )
{
	if ( !BubbleShield_IsOn( self ) )
	{
		self->flags |= FL_SHIELDED;
		NPC_SetSurfaceOnOff( self, "force_shield", TURN_ON );
	}
}

static void BubbleShield_TurnOff( gentity_t *self )
{
	if ( BubbleShield_IsOn( self ) )
	{
		self->flags &= ~FL_SHIELDED;
		NPC_SetSurfaceOnOff( self, "force_shield", TURN_OFF );
	}
}

// the shield goes when it dies (SP g_combat.cpp player_die)
void AssassinDroid_ShieldOff( gentity_t *self )
{
	if ( self && self->client && self->client->NPC_class == CLASS_ASSASSIN_DROID )
	{
		self->client->ps.stats[STAT_ARMOR] = 0;
		BubbleShield_TurnOff( self );
	}
}

// at spawn (SP NPC_SetMiscDefaultData): full armor, the shield's surface hidden until it goes up
void AssassinDroid_Init( gentity_t *self )
{
	self->client->ps.stats[STAT_ARMOR] = 250;	// start with full armor
	if ( self->s.weapon == WP_BLASTER )
	{
		self->NPC->scriptFlags |= SCF_ALT_FIRE;
	}
	self->flags |= FL_NO_KNOCKBACK;
	self->flags &= ~FL_SHIELDED;
	NPC_SetSurfaceOnOff( self, "force_shield", TURN_OFF );
}

// Push A Particular Ent
static void BubbleShield_PushEnt( gentity_t *self, gentity_t *pushed, vec3_t smackDir )
{
	G_Damage( pushed, self, self, smackDir, self->r.currentOrigin, (g_npcspskill.integer+1)*Q_irand( 5, 10 ), DAMAGE_NO_KNOCKBACK, MOD_DEMP2 );
	G_Throw( pushed, smackDir, 10 );

	// Make Em Electric
	if ( pushed->client )
	{
		pushed->client->ps.electrifyTime = level.time + 1000;
	}
}

// Go Through All The Ents Within The Radius Of The Shield And Push Them
static void BubbleShield_PushRadiusEnts( gentity_t *self )
{
	int			touch[128];
	int			numEnts, i;
	const float	radius = ASSASSIN_SHIELD_SIZE;
	vec3_t		mins, maxs;
	vec3_t		smackDir;
	float		smackDist;

	for ( i = 0; i < 3; i++ )
	{
		mins[i] = self->r.currentOrigin[i] - radius;
		maxs[i] = self->r.currentOrigin[i] + radius;
	}

	numEnts = trap->EntitiesInBox( mins, maxs, touch, 128 );
	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *ent = &g_entities[touch[i]];

		// Only Clients (MP: living ones, not spectators)
		if ( !ent->inuse || !ent->client || ent->health <= 0
			|| ( ent->s.number < MAX_CLIENTS && ent->client->sess.sessionTeam == TEAM_SPECTATOR ) )
		{
			continue;
		}
		// Don't Push Away Other Assassin Droids
		if ( ent->client->NPC_class == self->client->NPC_class )
		{
			continue;
		}
		// Should Have Already Pushed The Enemy If He Touched Us
		if ( self->enemy && self->NPC->touchedByPlayer == self->enemy && ent == self->enemy )
		{
			continue;
		}
		// Do The Vector Distance Test
		VectorSubtract( ent->r.currentOrigin, self->r.currentOrigin, smackDir );
		smackDist = VectorNormalize( smackDir );
		if ( smackDist < radius )
		{
			BubbleShield_PushEnt( self, ent, smackDir );
		}
	}
}

void BubbleShield_Update( void )
{
	gentity_t *self = NPCS.NPC;

	// Shields Go When You Die
	if ( self->health <= 0 )
	{
		BubbleShield_TurnOff( self );
		return;
	}

	// Recharge Shields
	self->client->ps.stats[STAT_ARMOR] += 1;
	if ( self->client->ps.stats[STAT_ARMOR] > 250 )
	{
		self->client->ps.stats[STAT_ARMOR] = 250;
	}

	// If We Have Enough Armor And Are Not Shooting Right Now, Kick The Shield On
	if ( self->client->ps.stats[STAT_ARMOR] > 100 && TIMER_Done( self, "ShieldsDown" ) )
	{
		// Check On Timers To Raise And Lower Shields
		if ( (level.time - NPCS.NPCInfo->enemyLastSeenTime) < 1000 && TIMER_Done( self, "ShieldsUp" ) )
		{
			TIMER_Set( self, "ShieldsDown", 2000 );		// Drop Shields
			TIMER_Set( self, "ShieldsUp", Q_irand( 4000, 5000 ) );	// Then Bring Them Back Up For At Least 3 sec
		}

		BubbleShield_TurnOn( self );
		if ( BubbleShield_IsOn( self ) )
		{
			// (SP also fades its shell shader with the armor left - MP's surface has no such value)

			// If Touched By An Enemy, ALWAYS Shove Them
			if ( self->enemy && self->NPC->touchedByPlayer == self->enemy )
			{
				vec3_t dir;
				VectorSubtract( self->enemy->r.currentOrigin, self->r.currentOrigin, dir );
				VectorNormalize( dir );
				BubbleShield_PushEnt( self, self->enemy, dir );
			}

			// Push Anybody Else Near
			BubbleShield_PushRadiusEnts( self );
		}
	}
	else
	{// Shields Gone
		BubbleShield_TurnOff( self );
	}
}

// SP's CheckArmor for the assassin droid: how much of the damage its armor / shield takes
int AssassinDroid_CheckArmor( gentity_t *ent, int damage, int mod, int dflags )
{
	gclient_t	*client = ent->client;
	int			previousArmor;

	if ( !damage || !client )
	{
		return 0;
	}

	// The Assassin Always Completely Ignores These Damage Types (MP has no gas or impact damage)
	if ( mod == MOD_LAVA || mod == MOD_SLIME || mod == MOD_WATER ||
		( mod == MOD_FORCE_DARK && !( dflags & DAMAGE_JA_LIGHTNING ) ) || mod == MOD_MELEE ||
		mod == MOD_BOWCASTER || mod == MOD_BRYAR_PISTOL || mod == MOD_BRYAR_PISTOL_ALT || mod == MOD_BLASTER ||
		mod == MOD_DISRUPTOR_SNIPER || mod == MOD_REPEATER || mod == MOD_REPEATER_ALT )
	{
		return damage;
	}

	// If The Shield Is Not On, No Additional Protection
	if ( !(ent->flags & FL_SHIELDED) )
	{
		// He Does Ignore Half Saber Damage, Even Shield Down
		if ( mod == MOD_SABER )
		{
			return (int)( (float)(damage)*0.75f );
		}
		return 0;
	}

	// If The Shield Is Up, He Ignores These Damage Types
	if ( mod == MOD_SABER || mod == MOD_FLECHETTE || mod == MOD_FLECHETTE_ALT_SPLASH || mod == MOD_DISRUPTOR )
	{
		return damage;
	}

	// The Demp Completely Destroys The Shield
	if ( mod == MOD_DEMP2 || mod == MOD_DEMP2_ALT )
	{
		client->ps.stats[STAT_ARMOR] = 0;
		return 0;
	}

	// Otherwise, The Shield Absorbs As Much Damage As Possible
	previousArmor = client->ps.stats[STAT_ARMOR];
	client->ps.stats[STAT_ARMOR] -= damage;
	if ( client->ps.stats[STAT_ARMOR] < 0 )
	{
		client->ps.stats[STAT_ARMOR] = 0;
	}
	return ( previousArmor - client->ps.stats[STAT_ARMOR] );
}
