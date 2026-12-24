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

// "showcase NAME" plays the moves named in showcase/NAME.txt on several NPCs that stand side by side, so that the same move
// can be compared on different skeletons (per-model-anims-config.cfg). Needs cheats; costs one comparison a frame otherwise.
// Words of a script:
//   cast TYPE TYPE ...            the NPC types, from left to right (at most SHOW_CAST)
//   stance ANIM                   how they stand between two moves
//   slow FACTOR                   the moves after this line are shown a second time at this speed; 1 leaves that out
//   title "WORDS"                 stands on the screen until the first move
//   then NAME                     goes on with showcase/NAME.txt at the end
//   show "TITLE" ANIM ANIM ...    animations played one after the other
//   go "TITLE" ANIM ANIM ...      the same for walks, jumps and rolls: the fighters also make the way of the animation, which in
//                                 the game is the player's business ("physics" in rootmotion.cfg)
// "showcase" alone ends it and removes the NPCs.

#include "g_local.h"
#include "bg_saga.h"
#include "bg_animremap.h"
#include "bg_rootmotion.h"

#define SHOW_CAST		4
#define SHOW_ITEMS		160
#define SHOW_ANIMS		8
#define SHOW_FILE		32768
#define SHOW_AHEAD		50.0f			// units from the viewer to the fighters
#define SHOW_APART		90.0f
#define SHOW_LIGHT		( 255 | 245 << 8 | 230 << 16 | 70 << 24 )	// red, green, blue, the reach in steps of 4 units
#define SHOW_ENTER		1200			// ms until everybody is there
#define SHOW_REST		600				// ms in the stance before each move
#define SHOW_IGNITE		1500			// ms more before the first one, until the blades are out

extern stringID_table_t animTable[MAX_ANIMATIONS+1];
extern gentity_t *NPC_SpawnType( gentity_t *ent, char *npc_type, char *targetname, qboolean isVehicle );

static void Showcase_Start( gentity_t *ent, const char *name );

static struct {
	qboolean	on;
	int			viewer;
	int			lamp;					// an entity that is only a light
	int			fighters[SHOW_CAST], numFighters;
	vec3_t		places[SHOW_CAST];
	float		yaw;
	int			stance;
	char		title[96];
	char		then[MAX_QPATH];
	struct {
		char	title[96];
		float	slow;
		qboolean	go;				// the fighters also make the ways that the game leaves to the player's keys
		int		anims[SHOW_ANIMS], count;
	} items[SHOW_ITEMS];
	int			numItems, item, step;	// step -1: the stance before the move
	qboolean	slowly;
	int			next;
	int			began, length;			// of the animation that plays
	int			played;					// when an animation was begun last
	float		part;					// of its way that was made
} show;

static gentity_t *Fighter( int which )
{
	gentity_t *ent = &g_entities[show.fighters[which]];

	return ( ent->inuse && ent->client && ent->NPC && ent->targetname && !Q_stricmp( ent->targetname, "showcase" ) ) ? ent : NULL;
}

static void Showcase_End( void )
{
	int i;

	if ( !show.on )
		return;
	for ( i = 0; i < show.numFighters; i++ )
	{
		gentity_t *ent = Fighter( i );

		if ( ent )
		{
			ent->think = G_FreeEntity;
			ent->nextthink = level.time;
		}
	}
	if ( show.lamp && g_entities[show.lamp].inuse && !Q_stricmp( g_entities[show.lamp].classname, "showcase_lamp" ) )
		G_FreeEntity( &g_entities[show.lamp] );
	if ( g_entities[show.viewer].client )
		g_entities[show.viewer].client->ps.eFlags &= ~EF_NODRAW;
	trap->Cvar_Set( "timescale", "1" );
	show.on = qfalse;
}

// Everybody plays an animation from its start. Returns how long the longest of them lasts.
static int Showcase_Play( int anim )
{
	int i, longest = 100;

	show.played = level.time;
	for ( i = 0; i < show.numFighters; i++ )
	{
		gentity_t	*ent = Fighter( i );
		int			length;
		float		speed = 1.0f;

		if ( !ent )
			continue;
		G_SetAnim( ent, NULL, SETANIM_BOTH, anim, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD|SETANIM_FLAG_RESTART, 100 );
		BG_SaberStartTransAnim( ent->s.number, ent->client->ps.fd.saberAnimLevel, ent->client->ps.weapon, anim, &speed, ent->client->ps.brokenLimbs );
		length = ent->client->ps.legsTimer = BG_SaberMoveTime( &bgAllAnims[ent->localAnimIndex].anims[anim], anim, speed );	// the way of the animation (PM_RootMotion) is measured by it
		if ( length > longest )
			longest = length;
		// Pmove must not go over to another animation before we do
		ent->client->ps.torsoTimer = ent->client->ps.weaponTime = length + 1000;
	}
	return longest;
}

static void Showcase_Stand( void )
{
	int i;

	for ( i = 0; i < show.numFighters; i++ )
	{
		gentity_t	*ent = Fighter( i );
		vec3_t		angles;

		if ( !ent )
			continue;
		VectorSet( angles, 0, show.yaw, 0 );
		ent->r.svFlags |= SVF_ICARUS_FREEZE;	// NPC_Think: no thoughts of its own
		ent->takedamage = qfalse;
		ent->client->ps.saberHolstered = 0;
		ent->client->ps.saberMove = LS_READY;
		VectorCopy( show.places[i], ent->client->ps.origin );
		VectorClear( ent->client->ps.velocity );
		G_SetOrigin( ent, show.places[i] );
		SetClientViewAngle( ent, angles );
		ent->NPC->desiredYaw = ent->NPC->lockedDesiredYaw = show.yaw;
		ent->NPC->desiredPitch = ent->NPC->lockedDesiredPitch = 0;
		trap->LinkEntity( (sharedEntity_t *)ent );
	}
}

// The ways that Jedi Academy leaves to the player, for "go"
static void Showcase_Go( void )
{
	const float	to = show.length ? Com_Clamp( 0.0f, 1.0f, ( level.time - show.began ) / (float)show.length ) : 1.0f;
	int			i;

	for ( i = 0; i < show.numFighters; i++ )
	{
		gentity_t			*ent = Fighter( i );
		const bgRootMove_t	*move;
		vec3_t				step, end;
		vec3_t				mins = { -15, -15, DEFAULT_MINS_2 }, maxs = { 15, 15, DEFAULT_MAXS_2 };
		trace_t				tr;

		move = ent ? BG_RootMotion_Find( G_AnimRemap_RootMotion( ent ), ent->client->ps.legsAnim ) : NULL;
		if ( !move || !( move->flags & ROOTMOTION_PHYSICS ) )
			continue;
		BG_RootMotion_WorldStep( move, show.part, to, show.yaw, step, NULL );
		VectorAdd( ent->client->ps.origin, step, end );
		trap->Trace( &tr, ent->client->ps.origin, mins, maxs, end, ent->s.number, MASK_PLAYERSOLID, qfalse, 0, 0 );
		VectorCopy( tr.endpos, ent->client->ps.origin );
		if ( step[2] )
			ent->client->ps.velocity[2] = 0;		// the way holds him up
		VectorCopy( tr.endpos, ent->r.currentOrigin );
	}
	show.part = to;
}

// What comes next in the script
static void Showcase_Direct( void )
{
	int i;

	if ( show.step > 0 && show.item < show.numItems && show.items[show.item].go )
		Showcase_Go();
	if ( level.time < show.next )
		return;
	if ( show.item >= show.numItems )
	{
		if ( show.then[0] )
		{
			char name[MAX_QPATH];

			Q_strncpyz( name, show.then, sizeof( name ) );
			Showcase_End();
			Showcase_Start( &g_entities[show.viewer], name );
			return;
		}
		trap->SendServerCommand( show.viewer, "cp \"The end\n\"" );
		trap->Print( "showcase: the end\n" );
		Showcase_End();
		return;
	}
	if ( show.step < 0 )
	{
		trap->Cvar_Set( "timescale", show.slowly ? va( "%f", show.items[show.item].slow ) : "1" );
		Showcase_Stand();
		Showcase_Play( show.stance );
		trap->SendServerCommand( show.viewer, va( "cp \"%s%s\n\"", show.items[show.item].title, show.slowly ? " (slowly)" : "" ) );
		show.next = level.time + (int)( SHOW_REST * ( show.slowly ? show.items[show.item].slow : 1 ) );
		if ( !show.item && !show.slowly )
			show.next += SHOW_IGNITE;
		show.step = 0;
		return;
	}
	if ( show.step < show.items[show.item].count )
	{
		show.length = Showcase_Play( show.items[show.item].anims[show.step++] );
		show.began = level.time;
		show.part = 0;
		show.next = level.time + show.length;
		return;
	}
	if ( !show.slowly )
	{	// how far everybody came
		char far[128] = "";

		for ( i = 0; i < show.numFighters; i++ )
		{
			gentity_t *ent = Fighter( i );

			if ( ent )
				Q_strcat( far, sizeof( far ), va( "%s%.0f", i ? ", " : "", Distance( ent->client->ps.origin, show.places[i] ) ) );
		}
		trap->SendServerCommand( show.viewer, va( "print \"%s: units from the start, from left to right: %s\n\"", show.items[show.item].title, far ) );
	}
	show.step = -1;
	if ( !show.slowly && show.items[show.item].slow < 1 )
		show.slowly = qtrue;
	else
	{
		show.slowly = qfalse;
		show.item++;
	}
}

void G_ShowcaseFrame( void )
{
	int i;

	if ( !show.on )
		return;
	if ( g_entities[show.viewer].inuse && g_entities[show.viewer].client )
		g_entities[show.viewer].client->ps.eFlags |= EF_NODRAW;		// the viewer's own body would stand in the way
	else
	{
		Showcase_End();
		return;
	}
	Showcase_Direct();	// before they move: an animation follows on the last one without a frame of the stance between them
	if ( !show.on )
		return;
	for ( i = 0; i < show.numFighters; i++ )
	{	// They move every frame, by the time that went by. NPC_Think would take 100 ms for each thought of a frozen one, so
		// that the animations ran out long before their time
		gentity_t *ent = Fighter( i );
		usercmd_t cmd;

		if ( !ent || !( ent->r.svFlags & SVF_ICARUS_FREEZE ) )
			continue;
		ent->nextthink = level.time + 1000;
		if ( show.played == level.time )
		{	// the animation begins now: its first step is the next frame's, or it would end a frame before the next one
			ent->client->ps.commandTime = level.time;
			continue;
		}
		if ( ent->client->ps.commandTime >= level.time )	// its own thoughts were ahead of the time
			ent->client->ps.commandTime = level.time - 1;
		if ( ent->client->ps.legsTimer > 0 && ent->client->ps.legsTimer <= level.time - ent->client->ps.commandTime )	// the legs wait for the next move too
			ent->client->ps.legsTimer = level.time - ent->client->ps.commandTime + 1;
		memset( &cmd, 0, sizeof( cmd ) );
		cmd.serverTime = level.time;
		cmd.angles[PITCH] = ANGLE2SHORT( 0 ) - ent->client->ps.delta_angles[PITCH];
		cmd.angles[YAW] = ANGLE2SHORT( show.yaw ) - ent->client->ps.delta_angles[YAW];
		ClientThink( ent->s.number, &cmd );
	}
}

static int Showcase_Anim( const char *name )
{
	int anim = GetIDForString( animTable, name );

	if ( anim < 0 )
		trap->Print( S_COLOR_YELLOW "showcase: no animation %s\n", name );
	return anim;
}

// Returns what is wrong with the script, or NULL
static const char *Showcase_Read( const char *text, char cast[SHOW_CAST][MAX_QPATH] )
{
	const char *p = text, *token;

	float slow = 1;

	COM_BeginParseSession( "showcase" );
	while ( ( token = COM_ParseExt( &p, qtrue ) )[0] )
	{
		if ( !Q_stricmp( token, "cast" ) )
		{
			while ( ( token = COM_ParseExt( &p, qfalse ) )[0] )
			{
				if ( show.numFighters == SHOW_CAST )
					return "too many in the cast";
				Q_strncpyz( cast[show.numFighters++], token, MAX_QPATH );
			}
		}
		else if ( !Q_stricmp( token, "stance" ) )
		{
			show.stance = Showcase_Anim( COM_ParseExt( &p, qfalse ) );
			if ( show.stance < 0 )
				return "no such stance";
		}
		else if ( !Q_stricmp( token, "slow" ) )
			slow = Com_Clamp( 0.1f, 1.0f, atof( COM_ParseExt( &p, qfalse ) ) );
		else if ( !Q_stricmp( token, "title" ) )
			Q_strncpyz( show.title, COM_ParseExt( &p, qfalse ), sizeof( show.title ) );
		else if ( !Q_stricmp( token, "then" ) )
			Q_strncpyz( show.then, COM_ParseExt( &p, qfalse ), sizeof( show.then ) );
		else if ( !Q_stricmp( token, "show" ) || !Q_stricmp( token, "go" ) )
		{
			const qboolean go = !Q_stricmp( token, "go" ) ? qtrue : qfalse;

			if ( show.numItems == SHOW_ITEMS )
				return "too many moves";
			show.items[show.numItems].go = go;
			show.items[show.numItems].slow = slow;
			Q_strncpyz( show.items[show.numItems].title, COM_ParseExt( &p, qfalse ), sizeof( show.items[0].title ) );
			while ( ( token = COM_ParseExt( &p, qfalse ) )[0] )
			{
				int anim = Showcase_Anim( token );

				if ( anim < 0 )
					continue;
				if ( show.items[show.numItems].count == SHOW_ANIMS )
					return "too many animations in one move";
				show.items[show.numItems].anims[show.items[show.numItems].count++] = anim;
			}
			if ( show.items[show.numItems].count )
				show.numItems++;
		}
		else
			return "unknown word";
	}
	return !show.numFighters ? "no cast" : !show.numItems ? "no moves" : NULL;
}

void Cmd_Showcase_f( gentity_t *ent )
{
	char name[MAX_QPATH];

	Showcase_End();
	if ( trap->Argc() < 2 )
		return;
	trap->Argv( 1, name, sizeof( name ) );
	Showcase_Start( ent, name );
}

static void Showcase_Start( gentity_t *ent, const char *name )
{
	static char		text[SHOW_FILE];
	char			cast[SHOW_CAST][MAX_QPATH];
	const char		*wrong;
	fileHandle_t	f;
	int				length, i;
	vec3_t			angles, forward, right, middle;

	length = trap->FS_Open( va( "showcase/%s.txt", name ), &f, FS_READ );
	if ( !f || length <= 0 || length >= SHOW_FILE )
	{
		if ( f )
			trap->FS_Close( f );
		trap->SendServerCommand( ent - g_entities, va( "print \"showcase/%s.txt is missing, empty or too long\n\"", name ) );
		return;
	}
	trap->FS_Read( text, length, f );
	trap->FS_Close( f );
	text[length] = 0;

	memset( &show, 0, sizeof( show ) );
	show.stance = BOTH_STAND2;
	show.step = -1;
	show.viewer = ent - g_entities;
	wrong = Showcase_Read( text, cast );
	if ( wrong )
	{
		trap->SendServerCommand( ent - g_entities, va( "print \"showcase/%s.txt: %s\n\"", name, wrong ) );
		return;
	}

	show.yaw = ent->client->ps.viewangles[YAW];
	VectorSet( angles, 0, show.yaw, 0 );
	AngleVectors( angles, forward, right, NULL );
	VectorMA( ent->client->ps.origin, SHOW_AHEAD, forward, middle );
	for ( i = 0; i < show.numFighters; i++ )
	{
		gentity_t	*fighter;
		trace_t		tr;
		vec3_t		end;
		vec3_t		mins = { -15, -15, DEFAULT_MINS_2 }, maxs = { 15, 15, DEFAULT_MAXS_2 };

		VectorMA( middle, ( i - ( show.numFighters - 1 ) * 0.5f ) * SHOW_APART, right, show.places[i] );
		VectorCopy( show.places[i], end );
		end[2] -= 512;
		trap->Trace( &tr, show.places[i], mins, maxs, end, ent->s.number, MASK_PLAYERSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
		if ( !tr.startsolid && !tr.allsolid )
			VectorCopy( tr.endpos, show.places[i] );
		fighter = NPC_SpawnType( ent, cast[i], "showcase", qfalse );
		if ( !fighter )
		{
			trap->SendServerCommand( ent - g_entities, va( "print \"showcase: no NPC %s\n\"", cast[i] ) );
			show.fighters[i] = ENTITYNUM_NONE;
			continue;
		}
		show.fighters[i] = fighter->s.number;
		VectorCopy( show.places[i], fighter->client->ps.origin );	// before the next one appears in the same place
		G_SetOrigin( fighter, show.places[i] );
		trap->LinkEntity( (sharedEntity_t *)fighter );
	}
	{
		gentity_t	*lamp = G_Spawn( qtrue );

		VectorMA( ent->client->ps.origin, SHOW_AHEAD * 0.3f, forward, middle );
		middle[2] += 50;
		lamp->classname = "showcase_lamp";
		lamp->s.eType = ET_GENERAL;
		lamp->s.constantLight = SHOW_LIGHT;
		lamp->r.svFlags |= SVF_BROADCAST;
		G_SetOrigin( lamp, middle );
		trap->LinkEntity( (sharedEntity_t *)lamp );
		show.lamp = lamp->s.number;
	}
	show.on = qtrue;
	show.next = level.time + SHOW_ENTER;
	if ( show.title[0] )
	{
		trap->SendServerCommand( show.viewer, va( "cp \"%s\n\"", show.title ) );
		trap->Print( "showcase: %s\n", name );
	}
}
