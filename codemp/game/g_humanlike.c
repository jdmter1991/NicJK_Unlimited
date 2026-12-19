/*
===========================================================================
Copyright (C) 2026 NicJK Unlimited contributors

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

// g_humanlike.c -- NicJK: bots that pass as players, and Force experience.
//
// g_botSimPing    bots show a believable ping: every bot keeps its own line between g_botSimPingMin and
//                 g_botSimPingMax, drifts a few ms a second towards a target that moves every 6-20 s, with a
//                 small jitter and a rare short spike. The value goes into the bot's ps.ping, which the
//                 scoreboard reads and the engine copies into its own ping (getstatus, rcon status). The
//                 "skill" key is left out of a bot's player configstring, so no client shows "BOT" for it.
// g_botsAsPlayers read by the engine (sv_main.cpp SVC_Info): g_humanplayers counts the bots too.
// g_forceExp      players start at g_minForceRank and earn Force points (g_forceExpPerKill a kill, scaled by
//                 the victim's rank against the killer's) up to g_maxForceRank. A kill of a bot earns the
//                 same as a kill of a human, and bots earn and rank up the same way. A new rank applies from
//                 the next spawn; a human's Force menu is told the new rank at once ("nfr").

#include "g_local.h"

/*
=============================================================================

Simulated bot ping

=============================================================================
*/

typedef struct botSimPing_s {
	int		key;			// pers.enterTime of the bot this belongs to (a new bot in the slot starts over)
	int		base;			// this bot's own usual ping
	int		cur;			// drifts towards target
	int		target;
	int		spike;			// a short lag spike, dies away
	int		shown;			// what the scoreboard shows until the next step
	int		nextStep;
	int		nextTarget;
} botSimPing_t;

static botSimPing_t botSimPing[MAX_CLIENTS];

qboolean G_BotSimPingOn( void ) {
	return (qboolean)( g_botSimPing.integer || g_fakeClients.integer );
}

void G_BotSimPingThink( gentity_t *ent ) {
	gclient_t		*cl = ent->client;
	botSimPing_t	*sp;
	int				lo, hi, spread, d;

	if ( !cl || !(ent->r.svFlags & SVF_BOT) || ent->s.number < 0 || ent->s.number >= MAX_CLIENTS )
		return;

	if ( !G_BotSimPingOn() ) {
		cl->ps.ping = 0;	// as the engine leaves it for a bot
		return;
	}

	lo = Com_Clampi( 1, 900, g_botSimPingMin.integer );
	hi = Com_Clampi( lo, 900, g_botSimPingMax.integer );
	sp = &botSimPing[ent->s.number];

	if ( sp->key != cl->pers.enterTime || sp->base < lo || sp->base > hi ) {
		// most bots near the low middle of the range, a few far up it - like a real server's players
		sp->key = cl->pers.enterTime;
		sp->base = lo + (int)( (hi - lo) * flrand( 0.0f, 1.0f ) * flrand( 0.35f, 1.0f ) );
		sp->cur = sp->target = sp->shown = sp->base;
		sp->spike = 0;
		sp->nextStep = 0;
		sp->nextTarget = level.time + Q_irand( 5000, 15000 );
	}

	if ( level.time >= sp->nextTarget ) {
		spread = (hi - lo) / 6;
		if ( spread < 3 )
			spread = 3;
		sp->target = Com_Clampi( lo, hi, sp->base + Q_irand( -spread, spread ) );
		sp->nextTarget = level.time + Q_irand( 6000, 20000 );
	}

	if ( level.time >= sp->nextStep ) {
		d = sp->target - sp->cur;
		if ( d > 2 || d < -2 )
			sp->cur += ( d > 0 ? 1 : -1 ) * Q_irand( 1, 3 );
		else
			sp->cur += d;

		if ( sp->spike )
			sp->spike = ( sp->spike < 6 ) ? 0 : sp->spike / 2;
		else if ( !Q_irand( 0, 89 ) )
			sp->spike = Q_irand( 20, 60 );

		sp->shown = Com_Clampi( 1, 999, sp->cur + Q_irand( -2, 2 ) + sp->spike );
		sp->nextStep = level.time + Q_irand( 800, 1200 );
	}

	cl->ps.ping = sp->shown;
}

// g_botSimPing / g_fakeClients changed: the bots' configstrings get or lose their "skill" key
void G_BotSimPingRefresh( void ) {
	int i;

	for ( i = 0; i < level.maxclients && i < MAX_CLIENTS; i++ ) {
		gentity_t *ent = &g_entities[i];

		if ( !ent->inuse || !ent->client || !(ent->r.svFlags & SVF_BOT) || ent->client->pers.connected == CON_DISCONNECTED )
			continue;
		if ( !G_BotSimPingOn() )
			ent->client->ps.ping = 0;
		ClientUserinfoChanged( i );
	}
}

/*
=============================================================================

Force experience

=============================================================================
*/

static const char *forceExpRankNames[NUM_FORCE_MASTERY_LEVELS] = {
	"Uninitiated", "Initiate", "Padawan", "Jedi", "Jedi Adept", "Jedi Guardian", "Jedi Knight", "Jedi Master"
};

static int ForceExp_MaxRank( void ) {
	return Com_Clampi( 0, NUM_FORCE_MASTERY_LEVELS - 1, g_maxForceRank.integer );
}

static int ForceExp_MinRank( void ) {
	return Com_Clampi( 0, ForceExp_MaxRank(), g_minForceRank.integer );
}

static qboolean ForceExp_Applies( gentity_t *ent ) {
	if ( !g_forceExp.integer || level.gametype == GT_SIEGE )	// Siege classes have their own powers
		return qfalse;
	if ( !ent || !ent->client || ent->s.eType == ET_NPC || ent->s.number < 0 || ent->s.number >= MAX_CLIENTS )
		return qfalse;
	return qtrue;
}

// The highest Force rank this player may build powers for: g_maxForceRank, or with g_forceExp the rank earned.
int G_ForceRankCap( gentity_t *ent ) {
	int maxRank, rank;
	float budget;

	if ( !ForceExp_Applies( ent ) )
		return g_maxForceRank.integer;

	maxRank = ForceExp_MaxRank();
	rank = ForceExp_MinRank();
	budget = forceMasteryPoints[rank] + ent->client->pers.forceExp;
	while ( rank < maxRank && forceMasteryPoints[rank + 1] <= budget )
		rank++;
	return rank;
}

// A player killed another player (not a teammate, not themselves). Bots and humans earn and give the same.
void G_ForceExpKill( gentity_t *attacker, gentity_t *victim ) {
	int oldRank, newRank, victimRank, maxPoints;
	float ratio, gain;

	if ( !ForceExp_Applies( attacker ) || !ForceExp_Applies( victim ) || attacker == victim )
		return;
	if ( level.warmupTime || attacker->client->sess.raceMode || victim->client->sess.raceMode )
		return;
	if ( g_forceExpPerKill.value <= 0.0f )
		return;

	oldRank = G_ForceRankCap( attacker );
	victimRank = G_ForceRankCap( victim );

	// as OJP's experience did: a kill of someone above you is worth more, below you less
	ratio = (float)( victimRank + 1 ) / (float)( oldRank + 1 );
	if ( ratio < 0.5f )
		ratio = 0.5f;
	else if ( ratio > 2.0f )
		ratio = 2.0f;
	gain = g_forceExpPerKill.value * ratio;

	maxPoints = forceMasteryPoints[ForceExp_MaxRank()] - forceMasteryPoints[ForceExp_MinRank()];
	attacker->client->pers.forceExp += gain;
	if ( attacker->client->pers.forceExp > maxPoints )
		attacker->client->pers.forceExp = maxPoints;

	newRank = G_ForceRankCap( attacker );
	if ( newRank <= oldRank )
		return;

	// the new rank's powers come with the next spawn (ClientSpawn re-reads them)
	attacker->client->ps.fd.forceDoInit = 1;

	if ( !(attacker->r.svFlags & SVF_BOT) ) {
		trap->SendServerCommand( attacker->s.number, va( "nfr %i %i %i", newRank, 0, attacker->client->sess.sessionTeam ) );
		trap->SendServerCommand( attacker->s.number, va( "cp \"Force rank: %s\n^7%i Force points - more powers from your next spawn\"",
			forceExpRankNames[newRank], forceMasteryPoints[newRank] ) );
	}
	G_LogPrintf( "ForceRank: %i %i: %s^7 reached %s\n", attacker->s.number, newRank, attacker->client->pers.netname, forceExpRankNames[newRank] );
}
