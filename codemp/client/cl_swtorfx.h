// Native SWTOR effects, see cl_swtorfx.cpp. The functions in the middle are the cgame's, through cgameImport_t::ext.
#pragma once

void		CL_SwtorFx_Init( void );
void		CL_SwtorFx_Shutdown( void );
void		CL_SwtorFx_Render( void );

int			CL_SwtorFx_Register( const char *name );
int			CL_SwtorFx_Play( int fx, int startTime, int seed );
void		CL_SwtorFx_Stop( int inst, qboolean now );
qboolean	CL_SwtorFx_Alive( int inst );
const char	*CL_SwtorFx_Bone( int inst, qboolean target, int index );
void		CL_SwtorFx_Place( int inst, qboolean target, int index, const vec3_t origin, const matrix3_t axis );
void		CL_SwtorFx_Param( int inst, const char *name, const char *value );
void		CL_SwtorFx_Figure( int inst, qboolean target, void *ghoul2, const vec3_t angles, const vec3_t origin, const vec3_t scale, int time );
