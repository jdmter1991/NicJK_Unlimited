// NicJK: the expanded Force powers on the client (g_expandedforcepowers): what cg_expforce.c knows about them, for the quick slots, the
// bar and the wheel (cg_expforce_ui.c). It shows what the server said; the server decides.
#pragma once

#include "cg_local.h"

// cg_expforce.c
qboolean	CG_ExpForce_On( void );
int			CG_ExpForce_Order( int net );			// where a power stands in the selection, -1 = it cannot be chosen
int			CG_ExpForce_Selected( void );			// 0 = none
void		CG_ExpForce_Choose( int net );
qboolean	CG_ExpForce_StateKnown( void );			// the server said which powers he may use
int			CG_ExpForce_Permission( int net );		// EFP_..., EFP_OK when not known
qboolean	CG_ExpForce_Parried( int ms );		// he parried within this time
int			CG_ExpForce_CooldownLeft( int net );
float		CG_ExpForce_CooldownPart( int net );
int			CG_ExpForce_Uses( int net );
float		CG_ExpForce_CostScale( void );
void		CG_ExpForce_Icon( int net, float x, float y, float size, float alpha );	// size is its height, x and y its top left corner
void		CG_ExpForceStatus_f( void );
void		CG_ExpForceState_f( void );
void		CG_ExpForce_ShareState( void );
qboolean	CG_ExpForce_ShowsHit( int entity );		// a hit just now that is SWTOR's to show

// both sabers of a fighter on their way out and back
typedef struct xfThrow_s {
	int		caster, carrier;
	int		start, out, back;	// ms: when they left, how long out, how long back
	vec3_t	from, to;
	float	tilt;				// degrees that their spin leans over
} xfThrow_t;
const xfThrow_t	*CG_ExpForce_Thrown( int entity );	// NULL: they are in his hands
void		CG_ExpForce_CounterFacing( const centity_t *cent, vec3_t angles, matrix3_t axis );
qboolean	CG_ExpForce_WeaponAway( const centity_t *cent );	// it hangs on his belt while his hands or a stun are at work

// cg_expforce_ui.c
void		CG_ExpForce_DrawExtras( void );
void		CG_ExpForce_WheelFrame( void );
void		CG_ExpForce_CloseWheel( void );
qboolean	CG_ExpForce_WheelTurn( int way );		// qfalse: it is not open
void		CG_ExpandedForceSlotDown_f( void );
void		CG_ExpandedForceSlotUp_f( void );
void		CG_ExpandedForceSlot_f( void );
void		CG_ExpandedForceWheelDown_f( void );
void		CG_ExpandedForceWheelUp_f( void );
