/*
===========================================================================
NicJK Unlimited - per-model-anims-config.cfg "skeleton" lines (renderer side)

    skeleton  MODEL  GLA

makes every .glm in models/players/MODEL/ use GLA (path without or with
.gla) instead of the one named in its header; MODEL may end in * (every
model whose name starts with it; an exact name wins), e.g.

    skeleton  kyle  models/players/_humanoid_vader/_humanoid

The GLA must have the humanoid bones; the game side (bg_animremap.c) checks
that and draws the model with the animation.cfg next to that GLA. Only used
when cg_permodelanims or g_permodelanims is on, and only when the GLA file exists.
The header's animName is rewritten in the loaded copy of the model, so
G2API_GetGLAName reports the GLA really in use.

Models stay cached: a changed line applies after the model is loaded again
(vid_restart or restarting the game).

Each renderer includes this once, in the file that loads .glm files. It uses
the renderer's import table (ri).
===========================================================================
*/

#pragma once

static void R_AnimRemapGLAOverride( const char *modName, char *animName, int animNameSize )
{
	char model[MAX_QPATH];
	char *buf = NULL;
	const char *p;
	char *line, *next;
	long len;
	int i;

	if ( !ri.Cvar_VariableIntegerValue( "cg_permodelanims" ) && !ri.Cvar_VariableIntegerValue( "g_permodelanims" ) )
		return;
	if ( !modName || Q_stricmpn( modName, "models/players/", 15 ) )
		return;

	p = modName + 15;
	for ( i = 0; p[i] && p[i] != '/' && p[i] != '\\' && i < (int)sizeof( model ) - 1; i++ )
		model[i] = p[i];
	model[i] = 0;
	if ( !model[0] || ( p[i] != '/' && p[i] != '\\' ) )
		return;

	len = ri.FS_ReadFile( "per-model-anims-config.cfg", (void **)&buf );
	if ( len <= 0 || !buf )
		return;

	// the model's line: an exact name wins over a "name*" pattern (every model whose name starts with it), and among
	// equals the last line wins - the same choice as the game side (bg_animremap.c AR_ModelGLA)
	{
		char best[MAX_QPATH];
		int bestRank = 0;	// 1 = pattern, 2 = exact name

		best[0] = 0;
		for ( line = buf; line && *line; line = next )
		{
			char key[64], name[MAX_QPATH], gla[MAX_QPATH];
			char *dot;
			int nlen, rank;

			next = strchr( line, '\n' );
			if ( next )
				*next++ = 0;
			if ( sscanf( line, "%63s %63s %63s", key, name, gla ) != 3 )
				continue;
			if ( Q_stricmp( key, "skeleton" ) )
				continue;
			nlen = (int)strlen( name );
			if ( nlen > 1 && name[nlen - 1] == '*' )
				rank = Q_stricmpn( name, model, nlen - 1 ) ? 0 : 1;
			else
				rank = Q_stricmp( name, model ) ? 0 : 2;
			if ( !rank || rank < bestRank )
				continue;
			dot = strrchr( gla, '.' );
			if ( dot && !Q_stricmp( dot, ".gla" ) )
				*dot = 0;
			Q_strncpyz( best, gla, sizeof( best ) );
			bestRank = rank;
		}
		if ( best[0] && Q_stricmp( best, animName ) )
		{
			if ( ri.FS_ReadFile( va( "%s.gla", best ), NULL ) <= 0 )
			{
				ri.Printf( PRINT_ALL, S_COLOR_YELLOW "AnimRemap: skeleton %s %s: no such GLA, %s keeps %s\n", model, best, modName, animName );
			}
			else
			{
				ri.Printf( PRINT_ALL, "AnimRemap: %s uses skeleton %s instead of %s (per-model-anims-config.cfg)\n", modName, best, animName );
				Q_strncpyz( animName, best, animNameSize );
			}
		}
	}
	ri.FS_FreeFile( buf );
}
