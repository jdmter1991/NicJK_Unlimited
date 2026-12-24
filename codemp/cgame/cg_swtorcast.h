// NicJK: SWTOR's own clips for the casts of the expanded Force powers, on models whose skeleton file has them (swtor_casts.cfg beside it).
// Only what is drawn: the server plays the game's animation that stands in for the clip.
#pragma once

#include "cg_local.h"
#include "cg_expforce.h"

qboolean	CG_SwtorCast_Follow( const entityState_t *es, const expForceDef_t *d, int until );	// the newest cast of es->clientNum, whose pose ends at until, 0 = not known. qtrue: he plays SWTOR's clip
void		CG_SwtorCast_End( int num );		// his hands have done with it
void		CG_SwtorCast_Frame( const snapshot_t *others, const snapshot_t *own );		// after all casts. NULL = the powers are off
void		CG_SwtorCast_Reset( void );
int			CG_SwtorCast_Arms( const centity_t *cent );		// the arms that his clip reaches out with now: 1 left, 2 right, 3 both, 0 = none. -1 = no clip
