// Native SWTOR effects on players, NPCs, entities and points. The engine runs them (client/cl_swtorfx.cpp); this side finds the bones.
#pragma once

#define SWFX_MAX_ACTIVE		128

typedef struct swfxAnchor_s {
	int			entity;					// the entity it hangs on, or -1 for a fixed point
	vec3_t		origin, angles;			// for a point; the ground point of a figure that would stand there
} swfxAnchor_t;

int			CG_SwtorFx_Register( const char *name );		// a path as in the game's files, or an alias of ext_data/swtorfx.cfg; 0 = not available
int			CG_SwtorFx_Play( int fx, const swfxAnchor_t *caster, const swfxAnchor_t *target, int startTime, int seed );	// target may be NULL. A handle, 0 = none
void		CG_SwtorFx_Param( int handle, const char *name, const char *value );	// one of its own values, before the frame ends in which it was played
void		CG_SwtorFx_Stop( int handle );					// as the effect itself ends
void		CG_SwtorFx_Kill( int handle );					// at once
qboolean	CG_SwtorFx_Alive( int handle );
void		CG_SwtorFx_Move( int handle, qboolean target, const swfxAnchor_t *to );
void		CG_SwtorFx_EntityGone( int entity );			// stops what hangs on it
void		CG_SwtorFx_Frame( void );						// once per frame, after the players have their poses and before the effects are drawn
void		CG_SwtorFx_Reset( void );						// map start, map_restart, shutdown
void		CG_SwtorFxRunner_f( void );						// the command fx_swtor_runner

// Where a SWTOR bone of a figure is, with the directions of its x, y and z. False when the model has no such bone.
qboolean	CG_SwtorFx_Bone( int entity, const char *bone, vec3_t origin, matrix3_t axis );
