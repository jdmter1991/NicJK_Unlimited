// Native SWTOR effects on players, NPCs, entities and points. The engine runs them (client/cl_swtorfx.cpp); this side finds the bones.
#pragma once

#define SWFX_MAX_ACTIVE		256		// as MAX_INSTANCES in cl_swtorfx.cpp. Who plays many counts his own: 72 for looks of the game's own powers, 48 for entities and scripts

typedef struct swfxAnchor_s {
	int			entity;					// the entity it hangs on, or -1 for a fixed point
	vec3_t		origin, angles;			// for a point; the ground point of a figure that would stand there
} swfxAnchor_t;

qboolean	CG_SwtorFx_On( void );							// the engine has them, cg_swtorFX is on and cg_noFX is not 5
int			CG_SwtorFx_Register( const char *name );		// a path as in the game's files, or an alias of ext_data/swtorfx.cfg; 0 = not available or switched off, so do not keep a 0
int			CG_SwtorFx_Play( int fx, const swfxAnchor_t *caster, const swfxAnchor_t *target, int startTime, int seed );	// target may be NULL. A handle, 0 = none
int CG_SwtorFx_PlayMap( int fx, const vec3_t origin, const matrix3_t axes, int seed );
int			CG_SwtorFx_Free( void );						// how many more can play

// What cg_swtorFXQuality leaves to the looks of the game's own powers, out of the room that all effects of a view have (cl_swtorfx.cpp)
typedef struct swfxShare_s {
	int			all;					// quads and triangles; 0 = only hits, Lightning, Drain and Grip, which are the cues
	int			bubbles;				// looks that are a model around the figure
	float		reach;					// farther away than this a figure has the game's own picture
} swfxShare_t;
const swfxShare_t *CG_SwtorFx_Share( void );

// One of its own values, before the frame ends in which it was played: a condition, or "@name" for the fields that this leads to. "@quiet": without its sounds.
void		CG_SwtorFx_Param( int handle, const char *name, const char *value );
void		CG_SwtorFx_Stop( int handle );					// as the effect itself ends
void		CG_SwtorFx_Kill( int handle );					// at once
qboolean	CG_SwtorFx_Alive( int handle );
void		CG_SwtorFx_Move( int handle, qboolean target, const swfxAnchor_t *to );
void		CG_SwtorFx_EntityGone( int entity );			// stops what hangs on it
void		CG_SwtorFx_Frame( void );						// once per frame, after the players have their poses and before the effects are drawn
void		CG_SwtorFx_Blade( int entity, int saber, int blade, const vec3_t base, const vec3_t dir, const vec3_t side );	// a blade as it is drawn in this frame; side is square to dir
void		CG_SwtorFx_Reset( void );						// map start, map_restart, shutdown
void		CG_SwtorFxRunner_f( void );						// the command fx_swtor_runner

// Where a SWTOR bone of a figure is, with the directions of its x, y and z. False when the model has no such bone.
qboolean	CG_SwtorFx_Bone( int entity, const char *bone, vec3_t origin, matrix3_t axis );
