/*
===========================================================================
Copyright (C) 2026 NicJK contributors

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

// tr_twsky.cpp: the live WoW sky of a cooked WoW map (r_tworldWoWSky 1): WoW's sky drawn as WoW draws it, instead of
// the sky box slices cross-faded by the time of day. First the sky dome, WoW's six sky colours by elevation (the map
// viewer's SkyRenderer: the zenith, rings at 70, 40, 20, 8 and 2 degrees, the fog colour from just under the
// horizon down), then the zone's skybox M2 (LightSkybox) around the camera: skinned on the CPU every frame, with
// WoW's blend modes and the colours, alphas, texture weights and texture transforms of the current time. Unlit, no
// fog, at the far end of the depth range. The model comes from maps/<name>.twsky (wow.export's JATWorldBuilder
// write_sky_model, which documents the format), named by the .twlight's "skymodel" line; the time of day is the WoW
// lighting's (r_tworldWoWTime).

#include "tr_local.h"

// tr_tworld.cpp: WoW's time of day now (half-minutes 0..2880), false without WoW lighting on a cooked world
qboolean R_TWorldWoWTimeNow( float *timeOfDay );

#define TWSKY_MAX_BATCH_VERTS	( SHADER_MAX_VERTEXES - 4 )
#define TWSKY_RING_SEGMENTS		24

typedef struct { int mode; float dur; int frames; } twskyTimeline_t;
typedef struct { int timeline, comps, frames; const float *values; } twskyTrack_t;
typedef struct {
	int first, count, blend, combine, flags, uv[2], edge, tex[2], tt[2], color, alpha, weight, psHash;
} twskyBatch_t;
typedef struct { float pos[3], normal[3], uv1[2], uv2[2]; byte bone[4], weight[4]; } twskyVert_t;

typedef struct {
	qboolean		valid;
	char			name[MAX_QPATH];
	byte			*data;			// the whole file (Z_Malloc), the arrays point into it
	int				flags;
	float			radius;
	int				numVerts, numIndexes, numTextures, numBatches, numBones, numTimelines, numTracks, skyFrames;
	image_t			*images[64];
	twskyTimeline_t	*timelines;
	twskyTrack_t	*tracks;
	int				*bones;			// parent, track per bone
	twskyBatch_t	*batches;
	twskyVert_t		*verts;
	uint16_t		*indexes;
	const float		*sky;
	// worked out per frame
	float			*trackNow;		// each track's current value, at trackOfs
	int				*trackOfs;
	float			*boneMat;		// 12 per bone
	byte			*boneDone;
	float			*skinned;		// 6 per vertex: position, normal
	int				*remap;			// vertex -> tess vertex of the current chunk
	int				lastFrame;
} twsky_t;

static twsky_t	s_twsky;
static cvar_t	*r_tworldWoWSky;

static void TWSky_Register( void ) {
	if ( !r_tworldWoWSky )
		r_tworldWoWSky = ri.Cvar_Get( "r_tworldWoWSky", "0", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: 1 = WoW's live sky for maps with a .twsky (the sky dome with WoW's sky colours and the zone's animated skybox model, as WoW draws it), 0 = the pre-rendered sky box slices cross-faded by the time of day, 2 = the live sky drawn as the map viewer draws it (no colours, texture weights or transforms: to compare with the slices)" );
}

static void TWSky_Free( void ) {
	void *blocks[] = { s_twsky.data, s_twsky.timelines, s_twsky.tracks, s_twsky.trackOfs, s_twsky.trackNow,
		s_twsky.boneMat, s_twsky.boneDone, s_twsky.skinned, s_twsky.remap };
	for ( size_t i = 0; i < ARRAY_LEN( blocks ); i++ )
		if ( blocks[i] )
			Z_Free( blocks[i] );
	Com_Memset( &s_twsky, 0, sizeof( s_twsky ) );
}

/*
=================
R_TWSkyLoad

Called by tr_tworld.cpp's .twlight loader: NULL when a map's WoW light is read (forget the last sky), then the
"skymodel" line's path. The images are found here, at map load, as the sky slices are.
=================
*/
void R_TWSkyLoad( const char *path )
{
	byte *buf = NULL;
	long len;
	int i, ofs;

	TWSky_Register();
	TWSky_Free();
	if ( !path || !path[0] )
		return;
	len = ri.FS_ReadFile( path, (void **)&buf );
	if ( len <= 0 || !buf )
		return;
	s_twsky.data = (byte *)Z_Malloc( (int)len, TAG_GENERAL, qfalse );
	Com_Memcpy( s_twsky.data, buf, len );
	ri.FS_FreeFile( buf );
	Q_strncpyz( s_twsky.name, path, sizeof( s_twsky.name ) );

	const byte *d = s_twsky.data;
	ofs = 0;
#define NEED( n ) if ( ofs + (long)( n ) > len ) goto bad
#define RINT() ( ofs += 4, *(const int *)( d + ofs - 4 ) )
#define RFLOAT() ( ofs += 4, *(const float *)( d + ofs - 4 ) )
	NEED( 48 );
	if ( memcmp( d, "TWSK", 4 ) )
		goto bad;
	ofs = 4;
	if ( RINT() != 1 )
		goto bad;
	s_twsky.flags = RINT();
	s_twsky.radius = RFLOAT();
	s_twsky.numVerts = RINT();
	s_twsky.numIndexes = RINT();
	s_twsky.numTextures = RINT();
	s_twsky.numBatches = RINT();
	s_twsky.numBones = RINT();
	s_twsky.numTimelines = RINT();
	s_twsky.numTracks = RINT();
	s_twsky.skyFrames = RINT();
	if ( s_twsky.numVerts < 0 || s_twsky.numVerts > 65536 || s_twsky.numIndexes < 0 || s_twsky.numTextures < 0
		|| s_twsky.numTextures > 64 || s_twsky.numBatches < 0 || s_twsky.numBones < 0 || s_twsky.numBones > 1024
		|| s_twsky.numTimelines < 0 || s_twsky.numTracks < 0 || s_twsky.skyFrames < 0 || s_twsky.radius <= 0.0f )
		goto bad;
	NEED( s_twsky.numTextures * 68 );
	for ( i = 0; i < s_twsky.numTextures; i++ ) {
		char img[MAX_QPATH];
		Q_strncpyz( img, (const char *)( d + ofs ), sizeof( img ) );
		const int clamp = *(const int *)( d + ofs + 64 );
		ofs += 68;
		s_twsky.images[i] = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_PICMIP | ( clamp ? IMGFLAG_CLAMPTOEDGE : 0 ) ) );
		if ( !s_twsky.images[i] ) {
			ri.Printf( PRINT_WARNING, "R_TWSkyLoad: %s: texture %s not found\n", path, img );
			s_twsky.images[i] = tr.whiteImage;
		}
	}
	NEED( s_twsky.numTimelines * 12 );
	s_twsky.timelines = (twskyTimeline_t *)Z_Malloc( sizeof( twskyTimeline_t ) * ( s_twsky.numTimelines + 1 ), TAG_GENERAL, qtrue );
	for ( i = 0; i < s_twsky.numTimelines; i++ ) {
		s_twsky.timelines[i].mode = RINT();
		s_twsky.timelines[i].dur = RFLOAT();
		s_twsky.timelines[i].frames = RINT();
		if ( s_twsky.timelines[i].frames < 1 )
			goto bad;
	}
	s_twsky.tracks = (twskyTrack_t *)Z_Malloc( sizeof( twskyTrack_t ) * ( s_twsky.numTracks + 1 ), TAG_GENERAL, qtrue );
	s_twsky.trackOfs = (int *)Z_Malloc( sizeof( int ) * ( s_twsky.numTracks + 1 ), TAG_GENERAL, qtrue );
	{
		int total = 0;
		for ( i = 0; i < s_twsky.numTracks; i++ ) {
			twskyTrack_t *t = &s_twsky.tracks[i];
			NEED( 12 );
			t->timeline = RINT();
			t->comps = RINT();
			t->frames = RINT();
			if ( t->timeline >= s_twsky.numTimelines || t->comps < 1 || t->comps > 16 || t->frames < 1
				|| ( t->timeline >= 0 && t->frames != s_twsky.timelines[t->timeline].frames ) )
				goto bad;
			NEED( t->frames * t->comps * 4 );
			t->values = (const float *)( d + ofs );
			ofs += t->frames * t->comps * 4;
			s_twsky.trackOfs[i] = total;
			total += t->comps;
		}
		s_twsky.trackNow = (float *)Z_Malloc( sizeof( float ) * ( total + 1 ), TAG_GENERAL, qtrue );
	}
	NEED( s_twsky.numBones * 8 );
	s_twsky.bones = (int *)( d + ofs );
	ofs += s_twsky.numBones * 8;
	NEED( s_twsky.numBatches * (long)sizeof( twskyBatch_t ) );
	s_twsky.batches = (twskyBatch_t *)( d + ofs );
	ofs += s_twsky.numBatches * sizeof( twskyBatch_t );
	NEED( s_twsky.numVerts * (long)sizeof( twskyVert_t ) );
	s_twsky.verts = (twskyVert_t *)( d + ofs );
	ofs += s_twsky.numVerts * sizeof( twskyVert_t );
	NEED( s_twsky.numIndexes * 2 );
	s_twsky.indexes = (uint16_t *)( d + ofs );
	ofs += s_twsky.numIndexes * 2;
	NEED( s_twsky.skyFrames * 18 * 4 );
	s_twsky.sky = (const float *)( d + ofs );
#undef NEED
#undef RINT
#undef RFLOAT
	for ( i = 0; i < s_twsky.numIndexes; i++ )
		if ( s_twsky.indexes[i] >= s_twsky.numVerts )
			goto bad;
	for ( i = 0; i < s_twsky.numBatches; i++ ) {
		twskyBatch_t *b = &s_twsky.batches[i];
		int j;
		if ( b->first < 0 || b->count < 0 || b->first + b->count > s_twsky.numIndexes )
			goto bad;
		for ( j = 0; j < 2; j++ ) {
			if ( b->tex[j] >= s_twsky.numTextures ) b->tex[j] = -1;
			if ( b->tt[j] >= s_twsky.numTracks ) b->tt[j] = -1;
		}
		if ( b->color >= s_twsky.numTracks ) b->color = -1;
		if ( b->alpha >= s_twsky.numTracks ) b->alpha = -1;
		if ( b->weight >= s_twsky.numTracks ) b->weight = -1;
	}
	for ( i = 0; i < s_twsky.numBones; i++ ) {
		if ( s_twsky.bones[i * 2] >= s_twsky.numBones ) s_twsky.bones[i * 2] = -1;
		if ( s_twsky.bones[i * 2 + 1] >= s_twsky.numTracks ) s_twsky.bones[i * 2 + 1] = -1;
	}
	s_twsky.boneMat = (float *)Z_Malloc( sizeof( float ) * 12 * ( s_twsky.numBones + 1 ), TAG_GENERAL, qtrue );
	s_twsky.boneDone = (byte *)Z_Malloc( s_twsky.numBones + 1, TAG_GENERAL, qtrue );
	s_twsky.skinned = (float *)Z_Malloc( sizeof( float ) * 6 * ( s_twsky.numVerts + 1 ), TAG_GENERAL, qtrue );
	s_twsky.remap = (int *)Z_Malloc( sizeof( int ) * ( s_twsky.numVerts + 1 ), TAG_GENERAL, qtrue );
	s_twsky.lastFrame = -1;
	s_twsky.valid = qtrue;
	ri.Printf( PRINT_ALL, "R_TWSkyLoad: %s: WoW's live sky (r_tworldWoWSky): %i vertexes, %i batches, %i bones, %i textures, %i tracks, %i sky colour frames\n",
		path, s_twsky.numVerts, s_twsky.numBatches, s_twsky.numBones, s_twsky.numTextures, s_twsky.numTracks, s_twsky.skyFrames );
	return;
bad:
	ri.Printf( PRINT_WARNING, "R_TWSkyLoad: %s: not a version 1 WoW sky model, not used\n", path );
	TWSky_Free();
}

// where a timeline is now: the frame before, the one after and how far between (wrapping around)
static void TWSky_TimelinePos( int tl, float wowTime, int *f0, int *f1, float *w ) {
	const twskyTimeline_t *t = &s_twsky.timelines[tl];
	double p;
	if ( t->mode == 0 )
		p = wowTime / 2880.0 * t->frames;
	else {
		const double dur = t->dur > 1.0f ? t->dur : 1.0;
		p = fmod( (double)backEnd.refdef.time, dur ) / dur * t->frames;
	}
	if ( p < 0.0 )
		p = 0.0;
	*f0 = (int)p;
	*w = (float)( p - *f0 );
	*f0 %= t->frames;
	*f1 = ( *f0 + 1 ) % t->frames;
}

static void TWSky_UpdateTracks( float wowTime ) {
	int i, c;
	for ( i = 0; i < s_twsky.numTracks; i++ ) {
		const twskyTrack_t *t = &s_twsky.tracks[i];
		float *out = s_twsky.trackNow + s_twsky.trackOfs[i];
		if ( t->timeline < 0 || t->frames < 2 ) {
			Com_Memcpy( out, t->values, sizeof( float ) * t->comps );
			continue;
		}
		int f0, f1;
		float w;
		TWSky_TimelinePos( t->timeline, wowTime, &f0, &f1, &w );
		const float *a = t->values + f0 * t->comps, *b = t->values + f1 * t->comps;
		for ( c = 0; c < t->comps; c++ )
			out[c] = a[c] + ( b[c] - a[c] ) * w;
	}
}

static const float *TWSky_Track( int track ) {
	return ( track >= 0 ) ? s_twsky.trackNow + s_twsky.trackOfs[track] : NULL;
}

// a bone's matrix: its parent's times its own (3x4 rows)
static void TWSky_Bone( int i, int depth ) {
	float *m = s_twsky.boneMat + i * 12;
	const int parent = s_twsky.bones[i * 2];
	const float *local = TWSky_Track( s_twsky.bones[i * 2 + 1] );
	static const float ident[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
	if ( s_twsky.boneDone[i] )
		return;
	s_twsky.boneDone[i] = 1;
	if ( !local )
		local = ident;
	if ( parent < 0 || parent == i || depth > 64 ) {
		Com_Memcpy( m, local, sizeof( float ) * 12 );
		return;
	}
	TWSky_Bone( parent, depth + 1 );
	const float *p = s_twsky.boneMat + parent * 12;
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 4; c++ ) {
			float s = p[r * 4 + 0] * local[0 * 4 + c] + p[r * 4 + 1] * local[1 * 4 + c] + p[r * 4 + 2] * local[2 * 4 + c];
			if ( c == 3 )
				s += p[r * 4 + 3];
			m[r * 4 + c] = s;
		}
	}
}

static void TWSky_Skin( void ) {
	int i, k;
	Com_Memset( s_twsky.boneDone, 0, s_twsky.numBones );
	for ( i = 0; i < s_twsky.numBones; i++ )
		TWSky_Bone( i, 0 );
	for ( i = 0; i < s_twsky.numVerts; i++ ) {
		const twskyVert_t *v = &s_twsky.verts[i];
		float *o = s_twsky.skinned + i * 6;
		int wsum = 0;
		for ( k = 0; k < 4; k++ )
			wsum += v->weight[k];
		if ( !s_twsky.numBones || !wsum ) {
			VectorCopy( v->pos, o );
			VectorCopy( v->normal, o + 3 );
			continue;
		}
		float m[12] = { 0 };
		for ( k = 0; k < 4; k++ ) {
			if ( !v->weight[k] || v->bone[k] >= s_twsky.numBones )
				continue;
			const float w = v->weight[k] / 255.0f, *b = s_twsky.boneMat + v->bone[k] * 12;
			for ( int e = 0; e < 12; e++ )
				m[e] += w * b[e];
		}
		for ( k = 0; k < 3; k++ ) {
			o[k] = m[k * 4] * v->pos[0] + m[k * 4 + 1] * v->pos[1] + m[k * 4 + 2] * v->pos[2] + m[k * 4 + 3];
			o[3 + k] = m[k * 4] * v->normal[0] + m[k * 4 + 1] * v->normal[1] + m[k * 4 + 2] * v->normal[2];
		}
		VectorNormalize( o + 3 );
	}
}

static uint32_t TWSky_Pipeline( int shaderType, int mul2x, uint32_t stateBits, cullType_t cull ) {
	Vk_Pipeline_Def def;
	Com_Memset( &def, 0, sizeof( def ) );
	def.shader_type = (Vk_Shader_Type)shaderType;
	def.mul2x = mul2x;
	def.state_bits = stateBits;
	def.face_culling = cull;
	def.mirror = backEnd.viewParms.portalView == PV_MIRROR ? qtrue : qfalse;
	return vk_find_pipeline_ext( 0, &def, qfalse );
}

static void TWSky_Flush( uint32_t pipe, uint32_t geo ) {
	if ( tess.numIndexes ) {
		vk_bind_pipeline( pipe );
		vk_bind_index();
		vk_bind_geometry( geo );
		vk_draw_geometry( r_showsky->integer ? DEPTH_RANGE_ZERO : DEPTH_RANGE_ONE, qtrue );
	}
	tess.numVertexes = 0;
	tess.numIndexes = 0;
}

// the sky dome (the map viewer's SkyRenderer): six colours by elevation, the fog colour under the horizon
static void TWSky_DrawDome( float wowTime, float dist ) {
	static const float ringElev[6] = { 70.0f, 40.0f, 20.0f, 8.0f, 2.0f, -2.862f };
	static const int ringBand[6] = { 0, 1, 2, 3, 4, 5 };
	float col[6][3];
	int r, s, f0, f1, c;
	float w;

	if ( s_twsky.skyFrames < 1 )
		return;
	{
		double p = wowTime / 2880.0 * s_twsky.skyFrames;
		f0 = (int)p;
		w = (float)( p - f0 );
		f0 %= s_twsky.skyFrames;
		f1 = ( f0 + 1 ) % s_twsky.skyFrames;
	}
	for ( c = 0; c < 18; c++ )
		( &col[0][0] )[c] = s_twsky.sky[f0 * 18 + c] + ( s_twsky.sky[f1 * 18 + c] - s_twsky.sky[f0 * 18 + c] ) * w;

	tess.numVertexes = 0;
	tess.numIndexes = 0;
	const float *org = backEnd.viewParms.ori.origin;
	const float il = tr.identityLight * 255.0f;
#define DOME_VERT( x, y, z, band ) do { \
		VectorSet( tess.xyz[tess.numVertexes], org[0] + ( x ) * dist, org[1] + ( y ) * dist, org[2] + ( z ) * dist ); \
		tess.texCoords[0][tess.numVertexes][0] = tess.texCoords[0][tess.numVertexes][1] = 0.5f; \
		for ( int cc = 0; cc < 3; cc++ ) tess.svars.colors[0][tess.numVertexes][cc] = (byte)Com_Clamp( 0.0f, 255.0f, col[band][cc] * il + 0.5f ); \
		tess.svars.colors[0][tess.numVertexes][3] = 255; \
		tess.numVertexes++; } while ( 0 )
	DOME_VERT( 0.0f, 0.0f, 1.0f, 0 );		// zenith
	for ( r = 0; r < 6; r++ ) {
		const float e = DEG2RAD( ringElev[r] ), z = sinf( e ), h = cosf( e );
		for ( s = 0; s < TWSKY_RING_SEGMENTS; s++ ) {
			const float a = s * ( 2.0f * (float)M_PI / TWSKY_RING_SEGMENTS );
			DOME_VERT( cosf( a ) * h, sinf( a ) * h, z, ringBand[r] );
		}
	}
	DOME_VERT( 0.0f, 0.0f, -1.0f, 5 );		// nadir: the fog colour
#undef DOME_VERT
	const int nadir = tess.numVertexes - 1;
	for ( s = 0; s < TWSKY_RING_SEGMENTS; s++ ) {
		const int n = ( s + 1 ) % TWSKY_RING_SEGMENTS;
		tess.indexes[tess.numIndexes++] = 0;
		tess.indexes[tess.numIndexes++] = 1 + s;
		tess.indexes[tess.numIndexes++] = 1 + n;
		for ( r = 1; r < 6; r++ ) {
			const int a0 = 1 + ( r - 1 ) * TWSKY_RING_SEGMENTS, a1 = 1 + r * TWSKY_RING_SEGMENTS;
			tess.indexes[tess.numIndexes++] = a0 + s;
			tess.indexes[tess.numIndexes++] = a1 + s;
			tess.indexes[tess.numIndexes++] = a1 + n;
			tess.indexes[tess.numIndexes++] = a0 + s;
			tess.indexes[tess.numIndexes++] = a1 + n;
			tess.indexes[tess.numIndexes++] = a0 + n;
		}
		const int l = 1 + 5 * TWSKY_RING_SEGMENTS;
		tess.indexes[tess.numIndexes++] = l + s;
		tess.indexes[tess.numIndexes++] = nadir;
		tess.indexes[tess.numIndexes++] = l + n;
	}
	vk_select_texture( 0 );
	vk_bind( tr.whiteImage );
	tess.svars.texcoordPtr[0] = tess.texCoords[0];
	TWSky_Flush( TWSky_Pipeline( TYPE_SINGLE_TEXTURE, 0, 0, CT_TWO_SIDED ), TESS_XYZ | TESS_RGBA0 | TESS_ST0 );
}

// sphere map coordinates as WoW's Diffuse_Env (the map viewer's calc_env_coord), from the view's axes
static void TWSky_EnvCoord( const float *pos, const float *nrm, float *st ) {
	const float *ax = &backEnd.viewParms.ori.axis[0][0];
	// view space as GL's: x right (-left), y up, z back (-forward)
	vec3_t p, n, r;
	p[0] = -DotProduct( pos, ax + 3 ); p[1] = DotProduct( pos, ax + 6 ); p[2] = -DotProduct( pos, ax );
	n[0] = -DotProduct( nrm, ax + 3 ); n[1] = DotProduct( nrm, ax + 6 ); n[2] = -DotProduct( nrm, ax );
	VectorNormalize( p );
	VectorNormalize( n );
	const float d = 2.0f * DotProduct( p, n );
	VectorMA( p, -d, n, r );
	float m = 2.0f * sqrtf( r[0] * r[0] + r[1] * r[1] + ( r[2] + 1.0f ) * ( r[2] + 1.0f ) );
	if ( m < 1e-4f )
		m = 1e-4f;
	st[0] = r[0] / m + 0.5f;
	st[1] = r[1] / m + 0.5f;
}

/*
=================
R_TWSkyDraw

The live WoW sky in place of the sky box (tr_sky.cpp DrawSkyBox), once per view. False when it is off or the map
has none: the sky box is drawn as before.
=================
*/
qboolean R_TWSkyDraw( void )
{
	float wowTime;
	int i, j, k;

	TWSky_Register();
	if ( !r_tworldWoWSky->integer || !s_twsky.valid || !R_TWorldWoWTimeNow( &wowTime ) )
		return qfalse;
	if ( backEnd.skyRenderedThisView )
		return qtrue;

	const float zFar = backEnd.viewParms.zFar > 64.0f ? backEnd.viewParms.zFar : 1024.0f;
	// the dome and the model well inside the far plane (the depth range puts them behind everything anyway)
	const float domeDist = zFar * 0.5f;
	const float scale = zFar * 0.45f / ( s_twsky.radius * 1.5f );
	const float *org = backEnd.viewParms.ori.origin;
	const float il = tr.identityLight * 255.0f;

	TWSky_DrawDome( wowTime, domeDist );

	// the model: this frame's tracks and skinning (once per frame, also for several views)
	if ( s_twsky.lastFrame != tr.frameCount ) {
		s_twsky.lastFrame = tr.frameCount;
		TWSky_UpdateTracks( wowTime );
		TWSky_Skin();
	}

	for ( i = 0; i < s_twsky.numBatches; i++ ) {
		const twskyBatch_t *b = &s_twsky.batches[i];
		const float *col = TWSky_Track( b->color ), *alp = TWSky_Track( b->alpha ), *wgt = TWSky_Track( b->weight );
		const float *tm[2] = { TWSky_Track( b->tt[0] ), TWSky_Track( b->tt[1] ) };
		float rgba[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		uint32_t state;
		int shaderType, mul2x = 0, two = 0;
		uint32_t geo = TESS_XYZ | TESS_RGBA0 | TESS_ST0;

		if ( !b->count || b->tex[0] < 0 )
			continue;
		if ( r_tworldWoWSky->integer == 2 ) {
			// (comparison with the sky box slices: as the map viewer draws the model, without the colours, texture
			// weights and texture transforms, only the first batch of each mesh part)
			int prev;
			for ( prev = 0; prev < i; prev++ )
				if ( s_twsky.batches[prev].first == b->first && s_twsky.batches[prev].count == b->count )
					break;
			if ( prev < i )
				continue;
			col = alp = wgt = NULL;
			tm[0] = tm[1] = NULL;
		}
		if ( col ) VectorCopy( col, rgba );
		if ( alp ) rgba[3] = alp[0];
		if ( wgt ) rgba[3] *= wgt[0];
		if ( rgba[3] <= 0.0f )
			continue;
		switch ( b->blend ) {
		default:
		case 0: state = 0; break;													// opaque
		case 1: state = GLS_ATEST_GE_80; break;										// alpha key
		case 2: state = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA; break;	// alpha
		case 3: state = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE; break;					// no-alpha add
		case 4: state = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE; break;			// add
		case 5: state = GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO; break;			// mod
		case 6: state = GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_SRC_COLOR; break;		// mod2x
		case 7: state = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA; break;	// blend add
		}
		// (additive surfaces fade by their alpha: premultiplied, as the map viewer's M2 renderer does)
		const qboolean premul = ( b->blend == 3 ) ? qtrue : qfalse;
		switch ( b->tex[1] >= 0 ? b->combine : 0 ) {
		default:
		case 0: shaderType = TYPE_SINGLE_TEXTURE; break;
		case 1: shaderType = TYPE_MULTI_TEXTURE_MUL2; two = 1; break;
		case 2: shaderType = TYPE_BLEND2_MUL; mul2x = 1; two = 1; geo |= TESS_RGBA1; break;
		case 3: shaderType = TYPE_MULTI_TEXTURE_ADD2; two = 1; break;
		}
		if ( two )
			geo |= TESS_ST1;
		// (the M2's front faces wind the other way round from the game's: its back faces are culled as WoW does)
		const uint32_t pipe = TWSky_Pipeline( shaderType, mul2x, state, ( b->flags & 4 ) ? CT_TWO_SIDED : CT_BACK_SIDED );

		tess.numVertexes = 0;
		tess.numIndexes = 0;
		for ( k = 0; k < s_twsky.numVerts; k++ )
			s_twsky.remap[k] = -1;
		for ( j = 0; j + 2 < b->count; j += 3 ) {
			const uint16_t *tri = s_twsky.indexes + b->first + j;
			if ( tess.numVertexes + 3 > TWSKY_MAX_BATCH_VERTS || tess.numIndexes + 3 > SHADER_MAX_INDEXES ) {
				vk_select_texture( 0 );
				vk_bind( s_twsky.images[b->tex[0]] );
				if ( two ) { vk_select_texture( 1 ); vk_bind( s_twsky.images[b->tex[1]] ); vk_select_texture( 0 ); }
				tess.svars.texcoordPtr[0] = tess.texCoords[0];
				tess.svars.texcoordPtr[1] = tess.texCoords[1];
				TWSky_Flush( pipe, geo );
				for ( k = 0; k < s_twsky.numVerts; k++ )
					s_twsky.remap[k] = -1;
			}
			for ( k = 0; k < 3; k++ ) {
				const int vi = tri[k];
				if ( s_twsky.remap[vi] < 0 ) {
					const int n = tess.numVertexes++;
					const twskyVert_t *v = &s_twsky.verts[vi];
					const float *sp = s_twsky.skinned + vi * 6;
					float a = rgba[3];
					s_twsky.remap[vi] = n;
					VectorMA( org, scale, sp, tess.xyz[n] );
					for ( int t = 0; t < 2; t++ ) {
						float *st = tess.texCoords[t][n];
						const int src = b->uv[t];
						if ( src == 2 )
							TWSky_EnvCoord( sp, sp + 3, st );
						else {
							const float *uv = ( src == 1 ) ? v->uv2 : v->uv1;
							if ( tm[t] ) {
								st[0] = tm[t][0] * uv[0] + tm[t][1] * uv[1] + tm[t][2];
								st[1] = tm[t][3] * uv[0] + tm[t][4] * uv[1] + tm[t][5];
							} else {
								st[0] = uv[0];
								st[1] = uv[1];
							}
						}
					}
					if ( b->edge ) {
						// Diffuse_EdgeFade: alpha times (N.V) squared
						vec3_t vdir;
						VectorNegate( sp, vdir );
						VectorNormalize( vdir );
						const float nv = fabsf( DotProduct( sp + 3, vdir ) );
						a *= Com_Clamp( 0.0f, 1.0f, nv * nv );
					}
					const float cm = premul ? a : 1.0f;
					for ( int c = 0; c < 3; c++ )
						tess.svars.colors[0][n][c] = (byte)Com_Clamp( 0.0f, 255.0f, rgba[c] * cm * il + 0.5f );
					tess.svars.colors[0][n][3] = (byte)Com_Clamp( 0.0f, 255.0f, a * 255.0f + 0.5f );
					if ( mul2x )
						*(int *)tess.svars.colors[1][n] = -1;		// white
				}
				tess.indexes[tess.numIndexes++] = s_twsky.remap[vi];
			}
		}
		vk_select_texture( 0 );
		vk_bind( s_twsky.images[b->tex[0]] );
		if ( two ) { vk_select_texture( 1 ); vk_bind( s_twsky.images[b->tex[1]] ); vk_select_texture( 0 ); }
		tess.svars.texcoordPtr[0] = tess.texCoords[0];
		tess.svars.texcoordPtr[1] = tess.texCoords[1];
		TWSky_Flush( pipe, geo );
	}
	tess.numVertexes = 0;
	tess.numIndexes = 0;
	return qtrue;
}
