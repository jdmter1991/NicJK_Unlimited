/*
cl_expforce.cpp - NicJK: the keys of the expanded Force powers (g_expandedforcepowers).

	bind mouse4 "+expandedforce swtor_force_lightning"		for as long as the key is down
	bind F2 "useforcepower dark_blast_playable"				once

The names stand in the server's config strings; its number for the power goes into bits 18 to 27 of the command's buttons
(BUTTON_XFORCE_...), next to the aim of the same moment. The server decides about everything else.

The cgame's wheel of powers (cg_expforce_ui.c) gets the way of the mouse from here while it is open.
*/
#include "client.h"

static struct {
	int			net;			// 0 = nothing
	int			key;			// the key to watch, 0 = none (typed, or from a script)
	qboolean	hold;			// +expandedforce, not useforcepower
	qboolean	down;
	qboolean	waiting;		// no command has it yet: a short press counts too
	qboolean	parity;
} xf;

static struct {
	qboolean	open;
	int			asked;			// when the cgame last did
	float		x, y;
} wheel;
#define WHEEL_REACH		100.0f
#define WHEEL_FORGOTTEN	250		// ms: the cgame no longer asks, the mouse turns the view again

static const char *ServerString( int index )
{
	const int ofs = cl.gameState.stringOffsets[index];
	return ofs ? cl.gameState.stringData + ofs : "";
}

#define LONGEST_NAME	48			// EXPFORCE_ID of bg_expforce.h
#define MAX_SHARED		25			// (as there)

/* The names in the order of their numbers, from 1. With id: the number of that one, 0 = none. A capital at the beginning says how many
   characters a name has in common with the one before it, the first of each string is whole (ShortName in bg_expforce.c) */
static int Names( const char *id )
{
	int number = 0;

	for ( int part = 1; part < MAX_NICJK_EXPFORCE; part++ )
	{
		const char	*p = ServerString( CS_NICJK_EXPFORCE + part );
		char		name[LONGEST_NAME] = "";

		while ( *p )
		{
			const int	len = (int)strcspn( p, " " );
			if ( len > 0 )
			{
				int shared = *p - 'A';
				if ( shared < 1 || shared > MAX_SHARED || shared > (int)strlen( name ) )
				{
					shared = 0;
				}
				Com_sprintf( name + shared, sizeof( name ) - shared, "%.*s", shared ? len - 1 : len, shared ? p + 1 : p );
				number++;
				if ( !id )
				{
					Com_Printf( "%3d %s\n", number, name );
				}
				else if ( !Q_stricmp( id, name ) )
				{
					return number;
				}
			}
			p += len;
			while ( *p == ' ' )
			{
				p++;
			}
		}
	}
	return id ? 0 : number;
}

static void Press( const char *id, qboolean hold, int key )
{
	const int	net = Names( id );
	const bool	works = ServerString( CS_NICJK_EXPFORCE )[0] == '1' && clc.serverUcmd32 && clc.userinfoUcmd32 && net;

	if ( !works && key > 0 && key < MAX_KEYS && kg.keys[keynames[key].upper].repeats > 1 )
	{	// the system repeats a key that is held: he was told already
		return;
	}
	if ( ServerString( CS_NICJK_EXPFORCE )[0] != '1' )
	{
		Com_Printf( "This server has no expanded Force powers\n" );
		return;
	}
	if ( !clc.serverUcmd32 || !clc.userinfoUcmd32 )
	{
		Com_Printf( "This connection cannot carry the expanded Force powers\n" );
		return;
	}
	if ( !id[0] )
	{
		Names( NULL );
		return;
	}
	if ( !net )
	{
		Com_Printf( "This server has no Force power \"%s\"\n", id );
		return;
	}
	xf.net = net;
	xf.key = key > 0 && key < MAX_KEYS ? key : 0;
	xf.hold = xf.down = hold;
	xf.waiting = qtrue;
	xf.parity = xf.parity ? qfalse : qtrue;
}

static void UseForcePower_f( void )
{
	Press( Cmd_Argv( 1 ), qfalse, 0 );
}

/* a binding adds the key's number and the time */
static void ExpandedForceDown_f( void )
{
	const int key = atoi( Cmd_Argv( 2 ) );

	if ( xf.net && xf.down && xf.key && xf.key == key )
	{
		return;		// repeating key
	}
	Press( Cmd_Argv( 1 ), qtrue, key );
}

static void ExpandedForceUp_f( void )
{
	const char *id = Cmd_Argv( 1 );

	if ( !id[0] || Names( id ) == xf.net )
	{
		xf.down = qfalse;
	}
}

static const cmdList_t xforceCmds[] =
{
	{ "useforcepower", "Use an expanded Force power of this server once; without a name: list them", UseForcePower_f, NULL },
	{ "+expandedforce", "Use an expanded Force power for as long as the key is held", ExpandedForceDown_f, NULL },
	{ "-expandedforce", NULL, ExpandedForceUp_f, NULL },
	{ NULL, NULL, NULL, NULL }
};

void ExpForce_InitInput( void )
{
	Cmd_AddCommandList( xforceCmds );
}

void ExpForce_ShutdownInput( void )
{
	Cmd_RemoveCommandList( xforceCmds );
}

void ExpForce_ReleaseInput( void )
{
	xf.net = 0;
	xf.down = xf.waiting = qfalse;
	wheel.open = qfalse;
}

/* from the cgame, in every frame while its wheel is open */
void ExpForce_Wheel( qboolean open, float *x, float *y )
{
	if ( !open || !wheel.open )
	{
		wheel.x = wheel.y = 0;
	}
	wheel.open = open;
	wheel.asked = Sys_Milliseconds();
	*x = wheel.x;
	*y = wheel.y;
}

/* qtrue: the wheel has taken it */
qboolean ExpForce_WheelMouse( int dx, int dy )
{
	if ( wheel.open && Sys_Milliseconds() - wheel.asked > WHEEL_FORGOTTEN )
	{
		wheel.open = qfalse;
	}
	if ( !wheel.open )
	{
		return qfalse;
	}
	wheel.x += dx;
	wheel.y += dy;
	const float way = sqrtf( wheel.x * wheel.x + wheel.y * wheel.y );
	if ( way > WHEEL_REACH )
	{
		wheel.x *= WHEEL_REACH / way;
		wheel.y *= WHEEL_REACH / way;
	}
	return qtrue;
}

/* the last thing in CL_CmdButtons */
void ExpForce_AddButtons( usercmd_t *cmd )
{
	if ( !xf.net )
	{
		return;
	}
	if ( xf.key && !kg.keys[keynames[xf.key].upper].down )
	{
		xf.down = qfalse;
	}
	if ( !clc.serverUcmd32 || !clc.userinfoUcmd32 || !cl.snap.valid || cl.snap.ps.stats[STAT_HEALTH] <= 0
		|| cl.snap.ps.pm_type == PM_SPECTATOR || ( cl.snap.ps.pm_flags & PMF_FOLLOW ) )
	{
		ExpForce_ReleaseInput();
		return;
	}
	if ( xf.hold && ( Key_GetCatcher() || com_unfocused->integer || com_minimized->integer ) )
	{	// the key may go up where the game does not hear it
		ExpForce_ReleaseInput();
		return;
	}
	if ( !xf.down && !xf.waiting )
	{
		xf.net = 0;
		return;
	}
	cmd->buttons |= ( xf.hold ? BUTTON_XFORCE_HELD : 0 ) | ( xf.net << BUTTON_XFORCE_SHIFT ) | ( xf.parity ? BUTTON_XFORCE_PRESS : 0 );
	xf.waiting = qfalse;
}
