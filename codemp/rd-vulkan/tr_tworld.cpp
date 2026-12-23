/*
===========================================================================
tr_tworld.cpp -- cooked static world ("tworld"), prototype

A map may ship maps/<name>.tworld next to its BSP. The file holds a table of
unique meshes, their per-material index ranges and a table of placements
(instances). The BSP keeps collision, entities and spawns; this file is only
drawn.

This prototype deliberately reuses the existing MD3 vertex-buffer path
(SF_VBO_MDVMESH, vbo_mdv pipelines) and ordinary shader_t materials, so no
new SPIR-V is needed. Each visible placement costs one draw call per
material range (no GPU instancing).

File version 2 adds: a constant tint per material, a sun and an ambient
colour (applied through "rgbGen lightingDiffuse" with a private entity
uniform per placement), up to three levels of detail per mesh chosen by
projected size, and culling of placements that are too small on screen.

Materials flagged as blended (water, glass, decals, glow) are drawn by a
second draw surface that sorts with the other blended shaders, after all
opaque geometry; within it placements are not depth-sorted.

The whole pass is one draw surface (SF_TWORLD) owned by the world entity;
its back-end function culls placements against the view frustum and issues
the draws itself, so the 4095 render-entity and 65536 draw-surface limits do
not apply to placements.
===========================================================================
*/

#include "tr_local.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <algorithm>
#include <array>
#include <vector>

// CPU time of the cooked-world pass per section, summed between two statistics lines (r_tworldStats)
static double s_twTime[4];
static inline double TW_Now( void ) { return std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now().time_since_epoch() ).count(); }

/*
Worker pool for the cooked world's per-frame CPU work (r_tworldThreads). A job set is a function and a job count;
the calling thread and the workers take job numbers from one counter until none are left, and the call returns when
every job has finished. Jobs write only their own output ranges, so the result does not depend on which thread ran
which job or in what order. Threads are started once (and again only when r_tworldThreads changes), nothing is
allocated per frame, and the pool stops before the renderer is unloaded (R_TWorldShutdownThreads).
*/
#define TW_MAX_THREADS	16
#define TW_CULL_JOBS	32		// culling jobs per view: several per thread, so threads that finish early take more
#define TW_STATE_UNKNOWN	0xFF	// lodState: no decision yet (the plain switch distances apply)
#define TW_STATE_SMALL		0xFE	// lodState: left out as too small
#define TW_FILL_JOBS	16		// instance-data jobs per pass at most (two per thread)

typedef void ( *twJobFunc_t )( void *ctx, int job );

static struct {
	std::thread					threads[TW_MAX_THREADS];
	int							numThreads;
	std::mutex					lock;
	std::condition_variable		wake, finished;
	unsigned					generation;		// bumped for every job set
	qboolean					quit;
	twJobFunc_t					func;
	void						*ctx;
	std::atomic<int>			numJobs;
	std::atomic<int>			nextJob;
	int							jobsDone;		// under lock
} s_twPool;

static void TW_PoolRunJobs( void ) {
	int done = 0, job;
	while ( ( job = s_twPool.nextJob.fetch_add( 1 ) ) < s_twPool.numJobs.load() ) {
		s_twPool.func( s_twPool.ctx, job );
		done++;
	}
	if ( done ) {
		std::lock_guard<std::mutex> g( s_twPool.lock );
		s_twPool.jobsDone += done;
		if ( s_twPool.jobsDone >= s_twPool.numJobs.load() )
			s_twPool.finished.notify_one();
	}
}

static void TW_PoolWorker( void ) {
	unsigned seen = 0;
	for ( ;; ) {
		{
			std::unique_lock<std::mutex> g( s_twPool.lock );
			s_twPool.wake.wait( g, [&] { return s_twPool.quit || s_twPool.generation != seen; } );
			if ( s_twPool.quit )
				return;
			seen = s_twPool.generation;
		}
		TW_PoolRunJobs();
	}
}

static void TW_PoolStop( void ) {
	int i;
	if ( !s_twPool.numThreads )
		return;
	{
		std::lock_guard<std::mutex> g( s_twPool.lock );
		s_twPool.quit = qtrue;
	}
	s_twPool.wake.notify_all();
	for ( i = 0; i < s_twPool.numThreads; i++ ) {
		if ( s_twPool.threads[i].joinable() )
			s_twPool.threads[i].join();
	}
	s_twPool.numThreads = 0;
	s_twPool.quit = qfalse;
}

// worker threads besides the calling one: n < 0 = automatic (hardware threads - 1, at most 7), 0 = none
static int TW_PoolResolve( int n ) {
	if ( n < 0 ) {
		const unsigned hw = std::thread::hardware_concurrency();
		n = hw > 1 ? (int)hw - 1 : 0;
		if ( n > 7 )
			n = 7;
	}
	return n > TW_MAX_THREADS ? TW_MAX_THREADS : n;
}

static void TW_PoolSize( int n ) {
	int i;
	n = TW_PoolResolve( n );
	if ( n == s_twPool.numThreads )
		return;
	TW_PoolStop();
	for ( i = 0; i < n; i++ ) {
		try {
			s_twPool.threads[i] = std::thread( TW_PoolWorker );
		} catch ( ... ) {
			break;			// could not start a thread: work with the ones there are
		}
		s_twPool.numThreads++;
	}
}

// runs func( ctx, 0 .. numJobs - 1 ) on the calling thread and the workers; returns when all have finished
static void TW_PoolRun( twJobFunc_t func, void *ctx, int numJobs ) {
	int i;
	if ( numJobs <= 0 )
		return;
	if ( !s_twPool.numThreads || numJobs == 1 ) {
		for ( i = 0; i < numJobs; i++ )
			func( ctx, i );
		return;
	}
	{
		std::lock_guard<std::mutex> g( s_twPool.lock );
		s_twPool.func = func;
		s_twPool.ctx = ctx;
		s_twPool.numJobs.store( numJobs );
		s_twPool.nextJob.store( 0 );
		s_twPool.jobsDone = 0;
		s_twPool.generation++;
	}
	s_twPool.wake.notify_all();
	TW_PoolRunJobs();
	std::unique_lock<std::mutex> g( s_twPool.lock );
	s_twPool.finished.wait( g, [] { return s_twPool.jobsDone >= s_twPool.numJobs.load(); } );
}

#ifdef USE_VBO_MDV
static void TW_CheckFree( void );
static void TW_ForgetWorld( void );
#endif

// stop the workers before the renderer is unloaded (RE_Shutdown)
void R_TWorldShutdownThreads( void ) {
	TW_PoolStop();
#ifdef USE_VBO_MDV
	TW_CheckFree();
	// the world's buffers are released with the renderer's resources right after this: drop the pointer so nothing
	// draws from freed buffers before the next R_LoadTWorld sets it again
	TW_ForgetWorld();
#endif
}

#ifdef USE_VBO_MDV

#define TWORLD_MAGIC	"TWLD"
#define TWORLD_VERSION	2
#define TWORLD_MAX_LODS	3

#pragma pack(push, 1)
typedef struct {
	char		magic[4];
	uint32_t	version;
	uint32_t	numMaterials;
	uint32_t	numMeshes;
	uint32_t	numSubmeshes;
	uint32_t	numInstances;
	uint32_t	numVerts;
	uint32_t	numIndexes;
	float		mins[3];
	float		maxs[3];
	float		unitsPerMetre;
	float		sunDir[3];		// unit vector pointing towards the sun
	float		sunColor[3];
	float		ambientColor[3];
	uint32_t	reserved[4];
} twHeader_t;				// 112 bytes

typedef struct {
	char		shader[64];
	float		tint[3];
	uint32_t	flags;			// TWMAT_*
} twMaterial_t;				// 80 bytes

#define TW_GI_CELL		96.0f
#define TW_GI_SLOT		160.0f
#define TW_GI_EMPTY		-32768

#define TWMAT_BLEND		1		// drawn in the blended pass
// flags bits 1-3: animation (0 none, 1 water ripples, 2 vegetation sway, 3 cloth); the instanced path only.
// flags bits 8-15: opacity * 255 (0 = opaque); bits 16-31: detail texture repeats per unit of UV (0 = none).
// The detail texture is the image of the material shader's second stage.
#define TWMAT_UNLIT		32		// (16 is the light bake's own, tools/naboo/pipeline/cook_v1.py) takes no light on any map: overlays that multiply what is under them, glows

typedef struct {
	uint32_t	firstVert, numVerts;
	uint32_t	firstIndex, numIndexes;
	uint32_t	numLods;
	uint32_t	lodFirstSub[TWORLD_MAX_LODS];
	uint32_t	lodNumSubs[TWORLD_MAX_LODS];
	float		center[3];
	float		radius;
} twMesh_t;					// 60 bytes

typedef struct {
	uint32_t	material;
	uint32_t	firstIndex;		// relative to the mesh's first index
	uint32_t	numIndexes;
	uint32_t	reserved;
} twSubmesh_t;				// 16 bytes

typedef struct {
	uint32_t	mesh;
	float		m[12];			// row-major 3x4: world = m * (x, y, z, 1)
	float		center[3];		// world-space bounding sphere
	float		radius;
} twInstance_t;				// 68 bytes

typedef struct {
	float		xyz[3];
	float		normal[3];
	float		st[2];
} twVertex_t;				// 32 bytes
#pragma pack(pop)

typedef struct {
	shader_t		*shader;
	int				tintIndex;		// index into tworld_t::tints
	int				pass;			// 0 opaque, 1 blended
	uint32_t		pipeline[2];	// instanced pipeline index + 1 (normal view, mirror view); 0 = not created yet
	float			texNoScale;		// 1 = base texture is a pre-compressed image without the upload light scale
	int				vertexBase;		// first vertex of its mesh in the shared vertex buffer (r_tworldMergeBuffers), else 0
	int				closedSign;		// opaque part of a closed mesh: +1 outward with counter-clockwise front faces, -1 inward, 0 open (TW_ClosedSign)
	srfVBOMDVMesh_t	surf;
} tworldSub_t;

typedef struct {
	int				numLods;
	int				lodFirstSub[TWORLD_MAX_LODS];
	int				lodNumSubs[TWORLD_MAX_LODS];
	int				lodPassMask[TWORLD_MAX_LODS];	// bit 0: has opaque ranges, bit 1: has blended ranges
	float			zmin, zmax;		// vertical extent in mesh space (animation reference heights)
	float			clothTop;		// cloth: top of the cloth parts (mesh space)
	float			clothPin;		// cloth: height where a still part (metal bar, frame) holds it, -1e9 = hangs free
} tworldMesh_t;

typedef struct {
	int				mesh;
	float			matrix[16];		// column-major model matrix
	vec3_t			center;
	float			radius;
} tworldInst_t;

typedef struct twCell_s {
	vec3_t	center;
	float	radius;			// bounding sphere of the placements' spheres
	float	maxInstRadius;
	int		first, count;	// range in cellOrder
} twCell_t;

#define TW_SMALL_RADIUS		160.0f		// placements up to this radius go to the fine grid
#define TW_CELL_SMALL		1024.0f
#define TW_CELL_LARGE		8192.0f

#define TW_WOW_DAY_MAX		96
#define TW_WOW_DAY_FLOATS	28
#define TW_WOW_SKY_MAX		16
#define TW_WOW_STORM_FLOATS	34		// a storm line: the day line's 28, then fog start, density, end (game units), colour

typedef struct tworld_s {
	surfaceType_t	surfaceType;	// SF_TWORLD, must be first: the opaque pass
	surfaceType_t	blendSurfaceType;	// SF_TWORLD again: the blended pass
	shader_t		*blendSortShader;	// a blended material's shader, used only to sort the blended pass

	int				numMeshes, numSubs, numInstances;
	qboolean		mergedBuffers;	// meshes share buffers: only the instanced path can draw them (vertex offsets)
	tworldMesh_t	*meshes;
	tworldSub_t		*subs;
	tworldInst_t	*instances;

	vec3_t			mins, maxs;
	int				numVerts, numIndexes;

	int				numTints;
	vec3_t			*tints;			// one per material
	float			*alphas;		// one per material: opacity for the instanced path
	float			*details;		// one per material: detail repeats per unit of UV, 0 = none
	byte			*anims;			// one per material: animation type

	// instanced path, per-frame scratch
	int				*visInst;		// visible placement indexes
	int				*visAllInst;	// placements that passed the view tests this view (both passes), and their detail levels
	byte			*visAllLod;
	int				numVisAll;
	uint32_t		*visKey;		// distance bucket of each tested placement, then scratch for the sort
	int				*sortInst;
	int				*visAllMesh, *sortMesh;	// mesh of each tested placement
	byte			*sortLod;
	// LOD hysteresis (r_tworldLodHysteresis): each placement's last decision in the player's view, TW_STATE_UNKNOWN
	// before the first one; read by every view, written only by the player's view
	byte			*lodState;
	int				*drawList;		// submeshes with something to draw in this pass, nearest first
	struct twCullRec_s	*cullRecs;	// one compact record per placement, in cell order
	// the culling split into jobs (r_tworldThreads): job j tests cells cullJobFirst[j] .. cullJobFirst[j + 1] - 1 and
	// writes its placements at the first record index of its cells; the sort reads the jobs' results in job order
	int				numCullJobs;
	int				cullJobFirst[TW_CULL_JOBS + 1];
	int				cullJobBase[TW_CULL_JOBS], cullJobCount[TW_CULL_JOBS], cullJobSmall[TW_CULL_JOBS], cullJobSwitch[TW_CULL_JOBS];
	int				*fillCount;		// TW_FILL_JOBS rows of numSubs + 1: records per job and material range, then each job's first position
	// interior visibility (maps/<name>.tportal): an axis-aligned interior box and the openings out of it
	qboolean		hasPortal;
	vec3_t			portalMins, portalMaxs;
	int				numPortals;
	float			portals[256][6];	// axis (0 = plane x, 1 = plane y), plane position, centre along the other axis, centre z, half width, half height

	// placements grouped into cells of a grid, small ones and large ones separately, so that whole cells can be
	// rejected by the view frustum and, for small placements, by distance
	struct twCell_s	*cells;
	int				numCells;
	int				*cellOrder;		// placement indexes, cell after cell
	byte			*visLod;
	int				*batchCount, *batchStart, *batchCursor;	// per submesh
	int				*subOrder;		// submesh indexes sorted by shader
	vec3_t			sunDir, sunColor, ambientColor;
	vec3_t			skyZenith, skyHorizon;	// display-space sky colours for water reflections
	float			metresPerUnit;
	float			originM[2];			// source-scene x, y (metres) of the world origin, for world-projected textures

	// physically based path: optional per-material maps and values (maps/<name>.tpbr)
	image_t			**pbrImages;		// normal map per material, or NULL
	float			*pbrScales;			// normal map repeats per unit of UV
	float			*pbrPacks;			// roughness * 255 + 256 * metallic * 255 + 65536 * flags
	image_t			**tileImages;		// tiling colour layer per material, or NULL
	float			*tilePacks;			// 2 * repeats in U + 1024 * repeats in V
	float			*fxScroll;			// per material: WoW effect texture scroll (maps/<name>.twfx), 4 floats, or NULL
	// layered stone (maps/<name>.tlayer): materials whose colour the shader computes from the source's own formula
	int				numLayers;
	struct twLayer_s	*layers;
	int				*layerOf;			// per material: layer index + 1, 0 = none
	int				numPbrMaps;

	// sky occlusion per placement (maps/<name>.tsky): 0 = open sky .. 255 = enclosed; NULL without the file
	byte			*skyOcc;
	byte			*giInst;		// baked sky and bounce light per placement (maps/<name>.tgi), 4 bytes each, or NULL
	// repeated meshes (maps/<name>.tgix): light per vertex of every placement, as a texture the vertex shader reads
	image_t			*giXImage;
	int				*giXBase;		// per placement: its first sample, -1 = none
	vec3_t			giSun;			// the source sun's light on a surface facing it, in the bake's units
	// the source sky for reflections (maps/<name>.tenv), in the same units: colour at the horizon, at envSky[9] of the
	// way up (as the sine of the height) and straight up
	float			envSky[10];
	float			fogBoxHalfM;	// source fog box half size in x and y (metres, centred on the scene origin), 0 = none
	qboolean		hasEnv;
	// light for models: the baked light of upward-facing vertices on a grid, up to four heights per cell
	short			*giGridZ;		// height slot (world z / TW_GI_SLOT), TW_GI_EMPTY = unused
	byte			*giGridRGB;		// 255 * sqrt( light / 2 )
	int				giGridW, giGridH;

	// local lights (maps/<name>.tlights): lamps that light their surroundings
	int				numLights;
	float			*lights;			// 8 floats each: position, radius, colour (already times intensity), unused
	// every lamp at any distance (maps/<name>.tlampocc + rows below the sun map in <name>_shadow.dds, made by
	// tools/bake_lamp_occlusion.py): each placement lists the lamps that reach it (8 indices + 1, two per float);
	// the shader tests each against the lamp's baked occlusion map. 0 = not available (the four nearest lamps are used)
	int				lampSunHeight;		// texel row where the lamp rows start = height of the sun map
	int				lampTileRow;		// texel row of the first occlusion tile
	float			(*instLamps)[4];

	// baked sun shadow map (maps/<name>_shadow.dds + maps/<name>.tshadow), NULL when the map has none
	image_t			*shadowImage;
	// finer map over the central area (maps/<name>_shadow2.dds + .tshadow2): same axes and depth as the main map
	image_t			*shadow2Image;
	float			shadow2[5];			// origin in main-map texels (x, y), texels per main texel, width, height
	qboolean		shadow2Cover;		// its texels also say how much of them the caster covers
	float			shadowRow[3][4];	// world -> texel x, texel y, depth 0..1
	float			shadowTexel;		// world units per texel
	float			shadowRange;		// world units covered by depth 0..1
	int				shadowLowW, shadowLowH;
	float			shadowLowScale[2];	// full-size texels per texel of the reduced copy
	uint16_t		*shadowLow;			// reduced copy for CPU lookups

	// WoW lighting (maps/<name>.twlight, written by wow.export's JATWorldBuilder; r_tworldWoWLight): the map viewer's
	// light, albedo * ( hemispheric ambient by the normal's z + direct * N.L ), in display values. See docs/wow_lighting.md
	qboolean		hasWoW;
	vec3_t			wowSun, wowDirect, wowAmbient, wowHorizon, wowGround, wowFog;
	// WoW's day (the .twlight's day lines, every half hour): time (half-minutes 0-2880), then sun, direct, ambient,
	// horizon, ground, sky top, sky horizon, close river, close ocean (3 floats each); TW_WoWTimeUpdate
	int				wowDayCount;
	float			wowDay[TW_WOW_DAY_MAX][TW_WOW_DAY_FLOATS];
	int				wowTimeFrame;		// the frame the day's light was last worked out for
	// WoW's sky box at times of day (the .twlight's skyslice lines): the time (half-minutes) and its six faces in
	// the order of a sky shader's outer box (rt bk lf ft up dn); R_TWorldWoWSky
	int				wowSkyCount;
	float			wowSkyTime[TW_WOW_SKY_MAX];
	image_t			*wowSky[TW_WOW_SKY_MAX][6];
	float			wowTimeNow;			// the time of day it was worked out for (half-minutes), -1 = none yet
	// WoW's day in bad weather (the .twlight's storm lines: the storm LightParams of every light zone, with their fog)
	// and its sky slices (stormslice lines); the weather (tr_wowweather.cpp) blends towards them by its strength
	int				wowStormCount;
	float			wowStorm[TW_WOW_DAY_MAX][TW_WOW_STORM_FLOATS];
	int				wowStormSkyCount;
	float			wowStormSkyTime[TW_WOW_SKY_MAX];
	image_t			*wowStormSky[TW_WOW_SKY_MAX][6];
	float			wowWeatherNow;		// the weather's strength it was worked out for
	float			wowStormFogStart, wowStormFogDensity;	// the weather's fog: game units, per game unit (0 = none)
	vec3_t			wowStormFog;
	float			wowFogStart, wowFogEnd;		// game units; end <= start: no fog
	float			wowGIRef;		// baked light (.tgi, per unit of the facing factor) of open upward surfaces, 0 = no .tgi
	vec3_t			wowGIRefRGB;	// its colour (luminance wowGIRef)
	byte			*wowUnlit;		// per material: 1 = its shader stage is rgbGen identity (add / mod blends): drawn unlit with WoW's light; 2 = TWMAT_UNLIT: always
	float			*wowIntAmb;		// per mesh: the WMO's interior ambient colour (3 floats; maps/<name>.twvl), or NULL
	// WoW's own terrain texturing (maps/<name>.twterrain, r_tworldWoWTerrain): per material its chunk table and alpha
	// maps (NULL: not WoW terrain), and the map's ground texture atlas; such materials take tile code 250
	image_t			**terrTable;
	image_t			**terrAlpha;
	image_t			*terrAtlas;

	// statistics of the last view drawn
	int				c_instances, c_draws, c_indexes, c_small, c_lod[TWORLD_MAX_LODS], c_uboFail;
	int				c_lodSwitch, c_lodSwitchSum, c_lodSwitchFrames;	// placements that changed level or size-culling in the player's view
	int				lastStatsTime;
} tworld_t;

static tworld_t	*s_tworld;

static void TW_ForgetWorld( void ) {
	s_tworld = NULL;
}
static cvar_t	*r_tworld;
static cvar_t	*r_tworldStats;
static cvar_t	*r_tworldCullSize;
static cvar_t	*r_tworldLodSize1;
static cvar_t	*r_tworldLodSize2;
static cvar_t	*r_tworldLodMinDist;
static cvar_t	*r_tworldLodHysteresis;
static cvar_t	*r_tworldLodDebug;
static cvar_t	*r_tworldShadowFineLod;
static cvar_t	*r_tworldCullClosed;
static cvar_t	*r_tworldMergeBuffers;
static cvar_t	*r_tworldLight;
static cvar_t	*r_tworldInstancing;
static cvar_t	*r_tworldThreads;
static cvar_t	*r_tworldThreadsCheck;
static cvar_t	*r_tworldShadows;
static cvar_t	*r_tworldShadowOffset;
static cvar_t	*r_tworldShadowBias;
static cvar_t	*r_tworldWaterBump;
static cvar_t	*r_tworldPBR;
static cvar_t	*r_tworldFoliageLight;
static cvar_t	*r_tworldHaze;
static cvar_t	*r_tworldHazeBox;
static cvar_t	*r_tworldLamps;
static cvar_t	*r_tworldLampDebug;
static cvar_t	*r_tworldLampDistance;
static cvar_t	*r_tworldIndoor;
static cvar_t	*r_tworldAO;
static cvar_t	*r_tworldSourceLight;
static cvar_t	*r_tworldLayered;
static cvar_t	*r_tworldView;
static cvar_t	*r_tworldLogView;
static cvar_t	*r_tworldBloom;
static cvar_t	*r_tworldShadowDetail;
static cvar_t	*r_tworldSkyMirror;
static cvar_t	*r_tworldPortal;
static cvar_t	*r_tworldBench;
static cvar_t	*r_tworldWoWLight;
static cvar_t	*r_tworldWoWFx;
static cvar_t	*r_tworldWoWTerrain;
static cvar_t	*r_tworldWoWTime;
static cvar_t	*r_tworldWoWDayLength;
static cvar_t	*r_tworldWoWServerTime;
static cvar_t	*r_tworldWoWGI;
static cvar_t	*r_tworldWoWTerrainAO;
static cvar_t	*r_tworldWoWGIRef;
static cvar_t	*r_tworldWoWVertexLight;

// WoW lighting is on for this map: it has a .twlight file and r_tworldWoWLight is 1
static inline qboolean TW_WoWOn( const tworld_t *tw ) {
	return (qboolean)( tw && tw->hasWoW && r_tworldWoWLight && r_tworldWoWLight->integer );
}
static int s_twWoW;		// this pass draws with WoW lighting (set before the records are written)

void R_TWSkyLoad( const char *path );	// tr_twsky.cpp

/*
=================
TW_LoadWoWLight

maps/<name>.twlight, text: "twlight 1", then lines "sun x y z" (unit vector towards the sun, game axes), "direct r g b",
"ambient r g b" (sky-facing), "horizon r g b", "ground r g b" and optionally "fog r g b start end" (game units, 0 0 =
none). '#' starts a comment. Missing colour lines fall back to the ambient (horizon, ground) or the world header.
=================
*/
static void TW_LoadWoWLight( tworld_t *tw, const char *bspName )
{
	char name[MAX_QPATH];
	char *buf = NULL;
	long len;
	int version = 0, got = 0;
	const char *p;

	tw->hasWoW = qfalse;
	tw->wowDayCount = 0;
	tw->wowSkyCount = 0;
	tw->wowStormCount = 0;
	tw->wowStormSkyCount = 0;
	tw->wowWeatherNow = -1.0f;
	tw->wowStormFogDensity = 0.0f;
	tw->wowTimeFrame = -1;
	tw->wowTimeNow = -1.0f;
	R_TWSkyLoad( NULL );		// (tr_twsky.cpp: the live WoW sky, from the "skymodel" line)
	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".twlight" );
	len = ri.FS_ReadFile( name, (void **)&buf );
	if ( len <= 0 || !buf )
		return;
	VectorCopy( tw->sunDir, tw->wowSun );
	VectorCopy( tw->sunColor, tw->wowDirect );
	VectorCopy( tw->ambientColor, tw->wowAmbient );
	VectorClear( tw->wowFog );
	tw->wowFogStart = tw->wowFogEnd = 0.0f;
	qboolean haveHorizon = qfalse, haveGround = qfalse;
	p = buf;
	while ( p && *p && p < buf + len ) {
		char line[256], key[32];
		float v[5] = { 0, 0, 0, 0, 0 };
		const char *e = p;
		int n, k;
		while ( e < buf + len && *e && *e != '\n' )
			e++;
		n = (int)( e - p );
		if ( n > (int)sizeof( line ) - 1 )
			n = (int)sizeof( line ) - 1;
		Com_Memcpy( line, p, n );
		line[n] = 0;
		p = ( e < buf + len && *e ) ? e + 1 : NULL;
		for ( k = 0; line[k]; k++ )
			if ( line[k] == '#' ) { line[k] = 0; break; }
		key[0] = 0;
		if ( !Q_strncmp( line, "day ", 4 ) ) {
			// a day line: time and 27 values (TW_WoWTimeUpdate), in order of time
			float d[TW_WOW_DAY_FLOATS];
			char *c = line + 4, *end;
			int nf = 0;
			while ( nf < TW_WOW_DAY_FLOATS ) {
				d[nf] = (float)strtod( c, &end );
				if ( end == c )
					break;
				c = end;
				nf++;
			}
			if ( nf == TW_WOW_DAY_FLOATS && tw->wowDayCount < TW_WOW_DAY_MAX && d[0] >= 0.0f && d[0] < 2880.0f
				&& ( !tw->wowDayCount || d[0] > tw->wowDay[tw->wowDayCount - 1][0] ) )
				Com_Memcpy( tw->wowDay[tw->wowDayCount++], d, sizeof( d ) );
			continue;
		}
		if ( !Q_strncmp( line, "storm ", 6 ) ) {
			// a storm line: as a day line, then the weather's fog
			float d[TW_WOW_STORM_FLOATS];
			char *c = line + 6, *end;
			int nf = 0;
			while ( nf < TW_WOW_STORM_FLOATS ) {
				d[nf] = (float)strtod( c, &end );
				if ( end == c )
					break;
				c = end;
				nf++;
			}
			if ( nf == TW_WOW_STORM_FLOATS && tw->wowStormCount < TW_WOW_DAY_MAX && d[0] >= 0.0f && d[0] < 2880.0f
				&& ( !tw->wowStormCount || d[0] > tw->wowStorm[tw->wowStormCount - 1][0] ) )
				Com_Memcpy( tw->wowStorm[tw->wowStormCount++], d, sizeof( d ) );
			continue;
		}
		if ( !Q_strncmp( line, "skymodel ", 9 ) ) {
			// WoW's skybox model for the live sky (r_tworldWoWSky, tr_twsky.cpp): maps/<name>.twsky
			char model[MAX_QPATH];
			if ( sscanf( line + 9, "%63s", model ) == 1 )
				R_TWSkyLoad( model );
			continue;
		}
		if ( !Q_strncmp( line, "skyslice ", 9 ) ) {
			// a sky slice: its time and the faces' path without the face name (<prefix>rt ... <prefix>dn)
			static const char *suf[6] = { "rt", "bk", "lf", "ft", "up", "dn" };
			char prefix[MAX_QPATH];
			float st;
			if ( sscanf( line + 9, "%f %63s", &st, prefix ) == 2 && tw->wowSkyCount < TW_WOW_SKY_MAX && st >= 0.0f && st < 2880.0f
				&& ( !tw->wowSkyCount || st > tw->wowSkyTime[tw->wowSkyCount - 1] ) ) {
				int f, ok = 1;
				for ( f = 0; f < 6; f++ ) {
					char img[MAX_QPATH];
					Com_sprintf( img, sizeof( img ), "%s%s", prefix, suf[f] );
					tw->wowSky[tw->wowSkyCount][f] = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_PICMIP | IMGFLAG_CLAMPTOEDGE ) );
					if ( !tw->wowSky[tw->wowSkyCount][f] )
						ok = 0;
				}
				if ( ok )
					tw->wowSkyTime[tw->wowSkyCount++] = st;
			}
			continue;
		}
		if ( !Q_strncmp( line, "stormslice ", 11 ) ) {
			// a storm sky slice (as a sky slice): its time and the faces' path without the face name (<prefix>rt ... <prefix>dn)
			static const char *suf[6] = { "rt", "bk", "lf", "ft", "up", "dn" };
			char prefix[MAX_QPATH];
			float st;
			if ( sscanf( line + 11, "%f %63s", &st, prefix ) == 2 && tw->wowStormSkyCount < TW_WOW_SKY_MAX && st >= 0.0f && st < 2880.0f
				&& ( !tw->wowStormSkyCount || st > tw->wowStormSkyTime[tw->wowStormSkyCount - 1] ) ) {
				int f, ok = 1;
				for ( f = 0; f < 6; f++ ) {
					char img[MAX_QPATH];
					Com_sprintf( img, sizeof( img ), "%s%s", prefix, suf[f] );
					tw->wowStormSky[tw->wowStormSkyCount][f] = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_PICMIP | IMGFLAG_CLAMPTOEDGE ) );
					if ( !tw->wowStormSky[tw->wowStormSkyCount][f] )
						ok = 0;
				}
				if ( ok )
					tw->wowStormSkyTime[tw->wowStormSkyCount++] = st;
			}
			continue;
		}
		k = sscanf( line, "%31s %f %f %f %f %f", key, &v[0], &v[1], &v[2], &v[3], &v[4] );
		if ( k < 2 )
			continue;
		if ( !Q_stricmp( key, "twlight" ) )				version = (int)v[0];
		else if ( !Q_stricmp( key, "sun" ) && k >= 4 )		{ VectorCopy( v, tw->wowSun ); got |= 1; }
		else if ( !Q_stricmp( key, "direct" ) && k >= 4 )	{ VectorCopy( v, tw->wowDirect ); got |= 2; }
		else if ( !Q_stricmp( key, "ambient" ) && k >= 4 )	{ VectorCopy( v, tw->wowAmbient ); got |= 4; }
		else if ( !Q_stricmp( key, "horizon" ) && k >= 4 )	{ VectorCopy( v, tw->wowHorizon ); haveHorizon = qtrue; }
		else if ( !Q_stricmp( key, "ground" ) && k >= 4 )	{ VectorCopy( v, tw->wowGround ); haveGround = qtrue; }
		else if ( !Q_stricmp( key, "fog" ) && k >= 6 )		{ VectorCopy( v, tw->wowFog ); tw->wowFogStart = v[3]; tw->wowFogEnd = v[4]; }
	}
	ri.FS_FreeFile( buf );
	if ( version != 1 || VectorNormalize( tw->wowSun ) < 0.5f ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s: not a version 1 WoW light file, not used\n", name );
		return;
	}
	if ( !haveHorizon ) VectorCopy( tw->wowAmbient, tw->wowHorizon );
	if ( !haveGround ) VectorCopy( tw->wowAmbient, tw->wowGround );
	if ( tw->wowFogEnd <= tw->wowFogStart )
		tw->wowFogStart = tw->wowFogEnd = 0.0f;
	tw->hasWoW = qtrue;
	ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: WoW lighting (r_tworldWoWLight): sun %.3f %.3f %.3f, direct %.3f %.3f %.3f, ambient %.3f %.3f %.3f%s%s\n",
		name, tw->wowSun[0], tw->wowSun[1], tw->wowSun[2], tw->wowDirect[0], tw->wowDirect[1], tw->wowDirect[2],
		tw->wowAmbient[0], tw->wowAmbient[1], tw->wowAmbient[2], tw->wowFogEnd > 0.0f ? ", fog" : "", ( got & 7 ) != 7 ? " (some lines missing: header values used)" : "" );
	if ( tw->wowDayCount )
		ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: WoW's day: %i times, %i sky slices (r_tworldWoWTime, r_tworldWoWDayLength)\n", name, tw->wowDayCount, tw->wowSkyCount );
	if ( DotProduct( tw->wowSun, tw->sunDir ) < 0.9994f )		// 2 degrees
		ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s: its sun differs from the world file's (%.3f %.3f %.3f) by %.1f degrees: a baked sun shadow map is for the world file's sun\n",
			name, tw->sunDir[0], tw->sunDir[1], tw->sunDir[2], acosf( Com_Clamp( -1.0f, 1.0f, DotProduct( tw->wowSun, tw->sunDir ) ) ) * ( 180.0f / (float)M_PI ) );
}

/*
=================
TW_WoWTimeUpdate

WoW's day/night: the light of the time of day, interpolated between the .twlight's day lines as the client
interpolates LightData (linear between keys, wrapping at midnight), into the values the frame uses (sun, direct,
ambient, horizon, ground, the sky colours of the reflections). r_tworldWoWTime: -2 = the server host's real time of
day (r_tworldWoWServerTime, set by cgame from the server's g_wowClock; as -1 when the server sends none), 0-2880
half-minutes fixed (1440 = the map viewer's time, as the build), -1 = WoW's clock running on the game time
(tr.refdef.floatTime: the server's time, the same on every client), one day in r_tworldWoWDayLength minutes. Once per
frame.
=================
*/
static void TW_WoWTimeUpdate( tworld_t *tw )
{
	float t, f;
	int a, b, c;
	const float *ra, *rb;

	if ( !tw || !tw->hasWoW || tw->wowDayCount < 1 || tw->wowTimeFrame == tr.frameCount )
		return;
	tw->wowTimeFrame = tr.frameCount;
	t = r_tworldWoWTime->value;
	if ( t < -1.5f ) {
		// the server host's time of day (cgame CG_WoWClockFrame from the server's g_wowClock), else the running day
		t = r_tworldWoWServerTime->value;
		if ( t < 0.0f )
			t = -1.0f;
	}
	if ( t < 0.0f ) {
		const float len = 60.0f * ( r_tworldWoWDayLength->value > 0.1f ? r_tworldWoWDayLength->value : 48.0f );
		t = fmodf( 1440.0f + tr.refdef.floatTime / len * 2880.0f, 2880.0f );
	}
	t = fmodf( t, 2880.0f );
	{
		vec3_t flash;
		const float w = R_WoWWeatherSky( flash );
		if ( t == tw->wowTimeNow && w == tw->wowWeatherNow && !VectorLength( flash ) )
			return;
		tw->wowWeatherNow = w;
	}
	tw->wowTimeNow = t;
	for ( a = tw->wowDayCount - 1; a > 0 && tw->wowDay[a][0] > t; a-- )
		;
	if ( tw->wowDay[a][0] > t )
		a = tw->wowDayCount - 1;		// before the first key: from the last one, over midnight
	b = ( a + 1 ) % tw->wowDayCount;
	ra = tw->wowDay[a]; rb = tw->wowDay[b];
	{
		float span = rb[0] - ra[0], into = t - ra[0];
		if ( span <= 0.0f ) span += 2880.0f;
		if ( into < 0.0f ) into += 2880.0f;
		f = ( b == a ) ? 0.0f : Com_Clamp( 0.0f, 1.0f, into / span );
	}
	for ( c = 0; c < 3; c++ ) {
		tw->wowSun[c]		= ra[1 + c] + ( rb[1 + c] - ra[1 + c] ) * f;
		tw->wowDirect[c]	= ra[4 + c] + ( rb[4 + c] - ra[4 + c] ) * f;
		tw->wowAmbient[c]	= ra[7 + c] + ( rb[7 + c] - ra[7 + c] ) * f;
		tw->wowHorizon[c]	= ra[10 + c] + ( rb[10 + c] - ra[10 + c] ) * f;
		tw->wowGround[c]	= ra[13 + c] + ( rb[13 + c] - ra[13 + c] ) * f;
		tw->skyZenith[c]	= ra[16 + c] + ( rb[16 + c] - ra[16 + c] ) * f;
		tw->skyHorizon[c]	= ra[19 + c] + ( rb[19 + c] - ra[19 + c] ) * f;
	}
	// WoW's weather: towards the storm light (the storm LightParams, as WoW's weather turns its light) by the
	// weather's strength, with its fog; a lightning flash brightens the light and the sky (R_WoWWeatherSky)
	tw->wowStormFogDensity = 0.0f;
	{
		vec3_t flash;
		const float w = R_WoWWeatherSky( flash );
		if ( w > 0.0f && tw->wowStormCount ) {
			const float *sa, *sb;
			float sf, so[TW_WOW_STORM_FLOATS];
			int i;
			for ( a = tw->wowStormCount - 1; a > 0 && tw->wowStorm[a][0] > t; a-- )
				;
			if ( tw->wowStorm[a][0] > t )
				a = tw->wowStormCount - 1;
			b = ( a + 1 ) % tw->wowStormCount;
			sa = tw->wowStorm[a]; sb = tw->wowStorm[b];
			{
				float span = sb[0] - sa[0], into = t - sa[0];
				if ( span <= 0.0f ) span += 2880.0f;
				if ( into < 0.0f ) into += 2880.0f;
				sf = ( b == a ) ? 0.0f : Com_Clamp( 0.0f, 1.0f, into / span );
			}
			for ( i = 1; i < TW_WOW_STORM_FLOATS; i++ )
				so[i] = sa[i] + ( sb[i] - sa[i] ) * sf;
			for ( c = 0; c < 3; c++ ) {
				tw->wowDirect[c]	+= ( so[4 + c] - tw->wowDirect[c] ) * w;
				tw->wowAmbient[c]	+= ( so[7 + c] - tw->wowAmbient[c] ) * w;
				tw->wowHorizon[c]	+= ( so[10 + c] - tw->wowHorizon[c] ) * w;
				tw->wowGround[c]	+= ( so[13 + c] - tw->wowGround[c] ) * w;
				tw->skyZenith[c]	+= ( so[16 + c] - tw->skyZenith[c] ) * w;
				tw->skyHorizon[c]	+= ( so[19 + c] - tw->skyHorizon[c] ) * w;
				tw->wowStormFog[c]	= so[31 + c];
			}
			tw->wowStormFogStart = so[28];
			tw->wowStormFogDensity = so[29] * w;
		}
		for ( c = 0; c < 3; c++ ) {
			tw->wowAmbient[c] += flash[c];
			tw->wowHorizon[c] += flash[c];
			tw->wowGround[c] += flash[c];
			tw->skyZenith[c] += flash[c];
			tw->skyHorizon[c] += flash[c];
		}
	}
	if ( VectorNormalize( tw->wowSun ) < 0.5f )
		VectorSet( tw->wowSun, 0.0f, 0.0f, 1.0f );
}

/*
=================
R_TWorldWoWSky

WoW's day/night sky (tr_sky.cpp DrawSkyBox): the sky slices around the time of day and how far it is from the first
to the second (0 .. 1), for a map with WoW lighting on and sky slices. Faces in sky shader order (rt bk lf ft up dn).
=================
*/
/*
=================
R_TWorldWoWTimeNow

WoW's time of day for the live WoW sky (tr_twsky.cpp), half-minutes 0..2880; false without WoW lighting on a cooked
world.
=================
*/
qboolean R_TWorldWoWTimeNow( float *timeOfDay )
{
	tworld_t *tw = s_tworld;
	if ( !tw || !TW_WoWOn( tw ) || tw->wowDayCount < 1 || !r_tworld || !r_tworld->integer )
		return qfalse;
	TW_WoWTimeUpdate( tw );
	*timeOfDay = ( tw->wowTimeNow >= 0.0f ) ? tw->wowTimeNow : 1440.0f;
	return qtrue;
}

/*
=================
R_TWorldWoWLightNow

WoW's light now (the day's, with the weather's): sky-facing ambient, direct colour and the direction towards the sun,
for WoW's weather particles (tr_wowweather.cpp); false without WoW lighting.
=================
*/
qboolean R_TWorldWoWLightNow( vec3_t ambient, vec3_t direct, vec3_t sun )
{
	tworld_t *tw = s_tworld;
	if ( !tw || !TW_WoWOn( tw ) || !r_tworld || !r_tworld->integer )
		return qfalse;
	TW_WoWTimeUpdate( tw );
	VectorCopy( tw->wowAmbient, ambient );
	VectorCopy( tw->wowDirect, direct );
	VectorCopy( tw->wowSun, sun );
	return qtrue;
}

qboolean R_TWorldWoWSky( image_t ***first, image_t ***second, float *f )
{
	tworld_t *tw = s_tworld;
	float t, span, into;
	int a, b;

	if ( !tw || !TW_WoWOn( tw ) || tw->wowSkyCount < 1 || !r_tworld || !r_tworld->integer )
		return qfalse;
	TW_WoWTimeUpdate( tw );
	t = ( tw->wowTimeNow >= 0.0f ) ? tw->wowTimeNow : 1440.0f;
	for ( a = tw->wowSkyCount - 1; a > 0 && tw->wowSkyTime[a] > t; a-- )
		;
	if ( tw->wowSkyTime[a] > t )
		a = tw->wowSkyCount - 1;
	b = ( a + 1 ) % tw->wowSkyCount;
	span = tw->wowSkyTime[b] - tw->wowSkyTime[a];
	into = t - tw->wowSkyTime[a];
	if ( span <= 0.0f ) span += 2880.0f;
	if ( into < 0.0f ) into += 2880.0f;
	*first = tw->wowSky[a];
	*second = tw->wowSky[b];
	*f = ( a == b ) ? 0.0f : Com_Clamp( 0.0f, 1.0f, into / span );
	return qtrue;
}

/*
=================
R_TWorldWoWStormSky

The storm sky slices around the time of day (as R_TWorldWoWSky) and the weather's strength, to draw over the sky;
false without bad weather or storm slices.
=================
*/
qboolean R_TWorldWoWStormSky( image_t ***first, image_t ***second, float *f, float *w )
{
	tworld_t *tw = s_tworld;
	float t, span, into;
	int a, b;

	if ( !tw || !TW_WoWOn( tw ) || tw->wowStormSkyCount < 1 || !r_tworld || !r_tworld->integer )
		return qfalse;
	TW_WoWTimeUpdate( tw );
	*w = R_WoWWeatherSky( NULL );
	if ( *w <= 0.0f )
		return qfalse;
	t = ( tw->wowTimeNow >= 0.0f ) ? tw->wowTimeNow : 1440.0f;
	for ( a = tw->wowStormSkyCount - 1; a > 0 && tw->wowStormSkyTime[a] > t; a-- )
		;
	if ( tw->wowStormSkyTime[a] > t )
		a = tw->wowStormSkyCount - 1;
	b = ( a + 1 ) % tw->wowStormSkyCount;
	span = tw->wowStormSkyTime[b] - tw->wowStormSkyTime[a];
	into = t - tw->wowStormSkyTime[a];
	if ( span <= 0.0f ) span += 2880.0f;
	if ( into < 0.0f ) into += 2880.0f;
	*first = tw->wowStormSky[a];
	*second = tw->wowStormSky[b];
	*f = ( a == b ) ? 0.0f : Com_Clamp( 0.0f, 1.0f, into / span );
	return qtrue;
}


static const int64_t		*s_cellKeys;
static int TW_CompareCellKeys( const void *a, const void *b )
{
	const int64_t ka = s_cellKeys[*(const int *)a], kb = s_cellKeys[*(const int *)b];
	if ( ka != kb )
		return ( ka < kb ) ? -1 : 1;
	return *(const int *)a - *(const int *)b;
}

/*
=================
TW_BuildCells

Sorts the placements by (size class, grid cell) and records each cell's bounding sphere.
=================
*/
typedef struct twCullRec_s {
	vec3_t	center;
	float	radius;
	int		inst;
	short	numLods;
	short	pad;
	int		mesh;
} twCullRec_t;				// 28 bytes

static void TW_BuildCells( tworld_t *tw )
{
	const int n = tw->numInstances;
	int64_t *keys;
	int i, numCells = 0, c = -1;

	tw->cellOrder = (int *)ri.Hunk_Alloc( sizeof( int ) * ( n + 1 ), h_low );
	if ( !n )
		return;
	keys = (int64_t *)Z_Malloc( sizeof( int64_t ) * n, TAG_TEMP_WORKSPACE, qtrue );
	for ( i = 0; i < n; i++ ) {
		const tworldInst_t *in = &tw->instances[i];
		const int isSmall = ( in->radius <= TW_SMALL_RADIUS ) ? 1 : 0;
		const float cs = isSmall ? TW_CELL_SMALL : TW_CELL_LARGE;
		const int64_t cx = (int64_t)floorf( in->center[0] / cs ) + 100000, cy = (int64_t)floorf( in->center[1] / cs ) + 100000;
		keys[i] = ( (int64_t)isSmall << 40 ) | ( cx << 20 ) | cy;
		tw->cellOrder[i] = i;
	}
	s_cellKeys = keys;
	qsort( tw->cellOrder, n, sizeof( int ), TW_CompareCellKeys );
	for ( i = 0; i < n; i++ ) {
		if ( i == 0 || keys[tw->cellOrder[i]] != keys[tw->cellOrder[i - 1]] )
			numCells++;
	}
	tw->cells = (twCell_t *)ri.Hunk_Alloc( sizeof( twCell_t ) * numCells, h_low );
	tw->numCells = numCells;
	for ( i = 0; i < n; i++ ) {
		if ( i == 0 || keys[tw->cellOrder[i]] != keys[tw->cellOrder[i - 1]] ) {
			c++;
			tw->cells[c].first = i;
		}
		tw->cells[c].count++;
	}
	for ( c = 0; c < numCells; c++ ) {
		twCell_t *cell = &tw->cells[c];
		vec3_t mins, maxs;
		ClearBounds( mins, maxs );
		for ( i = 0; i < cell->count; i++ ) {
			const tworldInst_t *in = &tw->instances[tw->cellOrder[cell->first + i]];
			AddPointToBounds( in->center, mins, maxs );
			if ( in->radius > cell->maxInstRadius )
				cell->maxInstRadius = in->radius;
		}
		VectorAdd( mins, maxs, cell->center );
		VectorScale( cell->center, 0.5f, cell->center );
		cell->radius = Distance( maxs, cell->center ) + cell->maxInstRadius;
	}
	Z_Free( keys );
	tw->cullRecs = (twCullRec_t *)ri.Hunk_Alloc( sizeof( twCullRec_t ) * ( n + 1 ), h_low );
	for ( i = 0; i < n; i++ ) {
		const tworldInst_t *in = &tw->instances[tw->cellOrder[i]];
		VectorCopy( in->center, tw->cullRecs[i].center );
		tw->cullRecs[i].radius = in->radius;
		tw->cullRecs[i].inst = tw->cellOrder[i];
		tw->cullRecs[i].numLods = (short)tw->meshes[in->mesh].numLods;
		tw->cullRecs[i].mesh = in->mesh;
		{
			// solid = every material of the full-detail level is static and opaque (stone, wood, metal): such a
			// mesh keeps its full detail up to r_tworldLodMinDist however small it is
			const tworldMesh_t *cm = &tw->meshes[in->mesh];
			int sj, solid = 1;
			for ( sj = 0; sj < cm->lodNumSubs[0]; sj++ ) {
				const tworldSub_t *cs = &tw->subs[cm->lodFirstSub[0] + sj];
				const shaderStage_t *st0 = cs->shader ? cs->shader->stages[0] : NULL;
				if ( tw->anims[cs->tintIndex] != 0 || cs->pass != 0 || ( st0 && ( st0->stateBits & GLS_ATEST_BITS ) ) )
					solid = 0;
			}
			tw->cullRecs[i].pad = (short)solid;
		}
	}
	{
		// culling jobs: runs of whole cells with about the same number of placements each
		int job = 0, acc = 0;
		const int per = ( n + TW_CULL_JOBS - 1 ) / TW_CULL_JOBS;
		tw->cullJobFirst[0] = 0;
		for ( c = 0; c < numCells - 1 && job < TW_CULL_JOBS - 1; c++ ) {
			acc += tw->cells[c].count;
			if ( acc >= per * ( job + 1 ) )
				tw->cullJobFirst[++job] = c + 1;
		}
		tw->numCullJobs = job + 1;
		tw->cullJobFirst[tw->numCullJobs] = numCells;
		for ( job = 0; job < tw->numCullJobs; job++ )
			tw->cullJobBase[job] = tw->cells[tw->cullJobFirst[job]].first;
	}
	ri.Printf( PRINT_ALL, "R_LoadTWorld: %i placements in %i culling cells, %i culling jobs\n", n, numCells, tw->numCullJobs );
}

static const tworldSub_t *s_sortSubs;
static int TW_CompareSubs( const void *a, const void *b )
{
	const shader_t *sa = s_sortSubs[*(const int *)a].shader, *sb = s_sortSubs[*(const int *)b].shader;
	if ( sa != sb )
		return ( sa < sb ) ? -1 : 1;
	return *(const int *)a - *(const int *)b;
}

#pragma pack(push, 1)
typedef struct {
	char		magic[4];		// "TSHD"
	uint32_t	version;		// 1
	uint32_t	width, height;	// of the full-size map in the .dds
	uint32_t	lowWidth, lowHeight;
	float		row[3][4];
	float		texelUnits, depthRange, lowScaleX, lowScaleY;
} twShadowHeader_t;				// 88 bytes, followed by lowWidth * lowHeight uint16 depths
#pragma pack(pop)

/*
=================
R_LoadTWorldShadow

Optional baked sun shadows: a 16-bit depth map seen from the sun (tools: bake_sun_shadow.py) and a small file
with the world -> map transform plus a reduced copy of the map for CPU lookups.
=================
*/
static void R_LoadTWorldShadow( tworld_t *tw, const char *bspName )
{
	char	name[MAX_QPATH], imgName[MAX_QPATH];
	byte	*buffer = NULL;
	long	len;
	const twShadowHeader_t *h;
	image_t	*image;
	size_t	lowBytes;

	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strncpyz( imgName, name, sizeof( imgName ) );
	Q_strcat( name, sizeof( name ), ".tshadow" );
	Q_strcat( imgName, sizeof( imgName ), "_shadow" );

	len = ri.FS_ReadFile( name, (void **)&buffer );
	if ( len <= 0 || !buffer )
		return;

	h = (const twShadowHeader_t *)buffer;
	if ( len < (long)sizeof( *h ) || memcmp( h->magic, "TSHD", 4 ) || h->version != 1
		|| h->lowWidth < 1 || h->lowHeight < 1 || h->lowWidth > 4096 || h->lowHeight > 4096
		|| (size_t)len != sizeof( *h ) + (size_t)h->lowWidth * h->lowHeight * 2 ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorldShadow: %s: bad file\n", name );
		ri.FS_FreeFile( buffer );
		return;
	}

	image = R_FindImageFile( imgName, (imgFlags_t)( IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE | IMGFLAG_NOLIGHTSCALE ) );
	if ( !image || image->internalFormat != VK_FORMAT_R16_UNORM
		|| image->width != (int)h->width || image->height < (int)h->height ) {		// taller: lamp rows below the sun map
		ri.Printf( PRINT_WARNING, "R_LoadTWorldShadow: %s.dds is missing, not R16 or not the size the .tshadow file names\n", imgName );
		ri.FS_FreeFile( buffer );
		return;
	}

	Com_Memcpy( tw->shadowRow, h->row, sizeof( tw->shadowRow ) );
	tw->shadowTexel = h->texelUnits;
	tw->shadowRange = h->depthRange;
	tw->shadowLowW = (int)h->lowWidth;
	tw->shadowLowH = (int)h->lowHeight;
	tw->shadowLowScale[0] = h->lowScaleX;
	tw->shadowLowScale[1] = h->lowScaleY;
	lowBytes = (size_t)h->lowWidth * h->lowHeight * 2;
	tw->shadowLow = (uint16_t *)ri.Hunk_Alloc( (int)lowBytes, h_low );
	Com_Memcpy( tw->shadowLow, h + 1, lowBytes );
	tw->shadowImage = image;
	{
		// "TSH2", version 1, width, height, then origin x, origin y (main-map texels), scale, unused
		char n2[MAX_QPATH], i2[MAX_QPATH];
		byte *b2 = NULL;
		long l2;
		COM_StripExtension( bspName, n2, sizeof( n2 ) );
		Q_strncpyz( i2, n2, sizeof( i2 ) );
		Q_strcat( n2, sizeof( n2 ), ".tshadow2" );
		Q_strcat( i2, sizeof( i2 ), "_shadow2" );
		l2 = ( vk.maxBoundDescriptorSets >= VK_DESC_COUNT ) ? ri.FS_ReadFile( n2, (void **)&b2 ) : 0;
		if ( l2 >= 32 && b2 && !memcmp( b2, "TSH2", 4 ) && ( (const uint32_t *)b2 )[1] == 1 ) {
			const uint32_t w2 = ( (const uint32_t *)b2 )[2], h2 = ( (const uint32_t *)b2 )[3];
			const float *p2 = (const float *)( b2 + 16 );
			image_t *im2 = R_FindImageFile( i2, (imgFlags_t)( IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE | IMGFLAG_NOLIGHTSCALE ) );
			// one value per texel (depth) or two (depth, and how much of the texel its caster covers: tools/shadow_raster.cpp)
			if ( im2 && ( im2->internalFormat == VK_FORMAT_R16_UNORM || im2->internalFormat == VK_FORMAT_R16G16_UNORM ) && im2->width == (int)w2 && im2->height == (int)h2 && p2[2] >= 1.0f ) {
				tw->shadow2Image = im2;
				tw->shadow2Cover = ( im2->internalFormat == VK_FORMAT_R16G16_UNORM ) ? qtrue : qfalse;
				tw->shadow2[0] = p2[0]; tw->shadow2[1] = p2[1]; tw->shadow2[2] = p2[2]; tw->shadow2[3] = (float)w2; tw->shadow2[4] = (float)h2;
				ri.Printf( PRINT_ALL, "R_LoadTWorldShadow: %s: finer map %u x %u, %.2f units per texel\n", i2, w2, h2, h->texelUnits / p2[2] );
			} else {
				ri.Printf( PRINT_WARNING, "R_LoadTWorldShadow: %s.dds is missing, not R16 or not the size its .tshadow2 file names\n", i2 );
			}
		}
		if ( b2 )
			ri.FS_FreeFile( b2 );
	}

	ri.Printf( PRINT_ALL, "R_LoadTWorldShadow: %s: %u x %u, %.2f units per texel, CPU copy %u x %u\n",
		imgName, h->width, h->height, h->texelUnits, h->lowWidth, h->lowHeight );
	ri.FS_FreeFile( buffer );
}

/*
=================
TW_SunVisibility

CPU lookup in the reduced shadow map: 1 when the point sees the sun, 0 when it is occluded.
=================
*/
static float TW_SunVisibility( const tworld_t *tw, const vec3_t p )
{
	float	c[3];
	int		i, x, y;

	for ( i = 0; i < 3; i++ )
		c[i] = tw->shadowRow[i][0] * p[0] + tw->shadowRow[i][1] * p[1] + tw->shadowRow[i][2] * p[2] + tw->shadowRow[i][3];
	x = (int)floorf( c[0] / tw->shadowLowScale[0] );
	y = (int)floorf( c[1] / tw->shadowLowScale[1] );
	if ( x < 0 || y < 0 || x >= tw->shadowLowW || y >= tw->shadowLowH )
		return 1.0f;
	// the reduced copy keeps the deepest value of each block; allow two of its texels of slope
	return ( c[2] - 2.0f * tw->shadowTexel * tw->shadowLowScale[0] / tw->shadowRange <= tw->shadowLow[y * tw->shadowLowW + x] / 65535.0f ) ? 1.0f : 0.0f;
}

#pragma pack(push, 1)
typedef struct {
	char		image[64];		// normal map, empty = none
	float		scale;			// its repeats per unit of UV
	float		roughness, metallic;
	uint32_t	flags;			// 1: roughness = 1 - base alpha, 2: metallic = normal map alpha, 4: metallic = normal map blue
} twPbrMaterial_t;				// 80 bytes

typedef struct {
	twPbrMaterial_t	pbr;
	char		tile[64];		// tiling colour layer, empty = none
	float		tileU, tileV;	// its repeats per unit of UV (whole numbers up to 255)
} twPbrMaterial2_t;				// 152 bytes, file version 2
#pragma pack(pop)

/*
=================
R_TWorldNoBloom

The source scene has no bloom; with the source's light and tone curve the picture matches it only without the
full-screen bloom pass (measured: sky and stone come out about 1.2 times as bright with r_bloom 1).
=================
*/
qboolean R_TWorldNoBloom( void )
{
	// (WoW lighting has no tone curve and keeps the normal bloom)
	return (qboolean)( s_tworld && s_tworld->giInst && r_tworldSourceLight && r_tworldSourceLight->integer && r_tworldBloom && !r_tworldBloom->integer
		&& !TW_WoWOn( s_tworld ) );
}

#pragma pack(push, 1)
typedef struct {
	uint32_t	material;
	char		rock[64], mask[64], dirt[64], grunge[64];
	float		p[44];			// the fragment shader's block "Layered", eleven vec4
} twLayerRec_t;					// 436 bytes
#pragma pack(pop)

typedef struct twLayer_s {
	float		p[44];
	image_t		*rock, *mask, *dirt, *grunge;
	uint32_t	uboOffset;		// this pass's copy of p in the per-frame buffer
} twLayer_t;

static int s_twLodDebug;
static int s_twCullClosed;			// r_tworldCullClosed, pipelines rebuilt when it changes
static int s_twShadowFineLod;		// r_tworldShadowFineLod for this pass			// r_tworldLodDebug for this pass (set before the records are written)
static int s_twLayered;			// this pass draws layered materials with their formula (set before the records are written)

/*
=================
R_LoadTWorldLayers

Optional maps/<name>.tlayer (tools/naboo/pipeline/cook_v1.py, layered_materials.py): "TLYR", version 1, count, then
one record per material. The source computes these stone materials from a tiling rock texture, a grunge pattern
projected from world position, a dirt layer on upward faces and two masks; the record holds that formula's
constants and textures, and tworld.frag evaluates it per pixel with the surface's own normal and position.
Without the file (or with r_tworldLayered 0) the materials use their baked texture.
=================
*/
static void R_LoadTWorldLayers( tworld_t *tw, const char *bspName )
{
	char		name[MAX_QPATH];
	byte		*buffer = NULL;
	long		len;
	int			i, n, ok = 0;
	const imgFlags_t fl = (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE );

	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".tlayer" );
	len = ri.FS_ReadFile( name, (void **)&buffer );
	if ( len <= 0 || !buffer )
		return;
	n = ( len >= 12 ) ? (int)( (const uint32_t *)buffer )[2] : 0;
	if ( len < 12 || memcmp( buffer, "TLYR", 4 ) || ( (const uint32_t *)buffer )[1] != 1 || n < 0
		|| (size_t)len != 12 + (size_t)n * sizeof( twLayerRec_t ) || vk.maxBoundDescriptorSets < VK_DESC_COUNT ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorldLayers: %s is not usable\n", name );
		ri.FS_FreeFile( buffer );
		return;
	}
	tw->layers = (twLayer_t *)ri.Hunk_Alloc( sizeof( twLayer_t ) * ( n + 1 ), h_low );
	tw->layerOf = (int *)ri.Hunk_Alloc( sizeof( int ) * ( tw->numTints + 1 ), h_low );
	for ( i = 0; i < n; i++ ) {
		twLayerRec_t rec;
		twLayer_t *ly = &tw->layers[tw->numLayers];
		Com_Memcpy( &rec, buffer + 12 + (size_t)i * sizeof( rec ), sizeof( rec ) );
		rec.rock[63] = rec.mask[63] = rec.dirt[63] = rec.grunge[63] = 0;
		if ( rec.material >= (uint32_t)tw->numTints )
			continue;
		ly->rock = R_FindImageFile( rec.rock, fl );
		ly->grunge = R_FindImageFile( rec.grunge, fl );
		ly->mask = rec.mask[0] ? R_FindImageFile( rec.mask, fl ) : NULL;
		ly->dirt = rec.dirt[0] ? R_FindImageFile( rec.dirt, fl ) : NULL;
		// only data that reached the GPU unmodified is usable: pre-compressed .dds files
		if ( !ly->rock || !( ly->rock->flags & IMGFLAG_NOSCALE ) || !ly->grunge || !( ly->grunge->flags & IMGFLAG_NOSCALE )
			|| ( rec.mask[0] && ( !ly->mask || !( ly->mask->flags & IMGFLAG_NOSCALE ) ) )
			|| ( rec.dirt[0] && ( !ly->dirt || !( ly->dirt->flags & IMGFLAG_NOSCALE ) ) ) )
			continue;
		Com_Memcpy( ly->p, rec.p, sizeof( ly->p ) );
		ly->uboOffset = ~0U;
		tw->layerOf[rec.material] = ++tw->numLayers;
		ok++;
	}
	ri.Printf( PRINT_ALL, "R_LoadTWorldLayers: %s: %i of %i layered materials\n", name, ok, n );
	ri.FS_FreeFile( buffer );
}

/*
=================
R_LoadTWorldLampOcclusion

Optional maps/<name>.tlampocc (tools/bake_lamp_occlusion.py): "TLOC", version 1, lamps, tile size, sun map height,
parameter row, first tile row, tiles per row. The lamp parameters and one octahedral occlusion tile per lamp are
rows of the shadow texture below the sun map. With it every lamp lights what it reaches at any distance; each
placement gets the (up to 8) lamps whose radius touches its bounds, nearest first.
=================
*/
static void R_LoadTWorldLampOcclusion( tworld_t *tw, const char *bspName )
{
	char		name[MAX_QPATH];
	uint32_t	*buf = NULL;
	long		len;
	int			i, k, tooMany = 0, lit = 0;

	tw->lampSunHeight = 0;
	tw->instLamps = NULL;
	if ( !tw->numLights || !tw->shadowImage )
		return;
	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".tlampocc" );
	len = ri.FS_ReadFile( name, (void **)&buf );
	if ( !buf )
		return;
	if ( len != 32 || memcmp( buf, "TLOC", 4 ) || buf[1] != 3 || (int)buf[2] != tw->numLights || buf[3] != 64 || buf[2] > 4095
		|| buf[5] != buf[4] || (int)buf[6] != (int)buf[4] + 2 * ( ( (int)buf[2] + tw->shadowImage->width / 4 - 1 ) / ( tw->shadowImage->width / 4 ) )
		|| (int)buf[7] != tw->shadowImage->width / 64
		|| tw->shadowImage->height < (int)( buf[6] + ( ( buf[2] + buf[7] - 1 ) / buf[7] ) * 64 ) ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorldLampOcclusion: %s does not match the lamps or the shadow texture\n", name );
		ri.FS_FreeFile( buf );
		return;
	}
	tw->lampSunHeight = (int)buf[4];
	tw->lampTileRow = (int)buf[6];
	ri.FS_FreeFile( buf );

	tw->instLamps = (float (*)[4])ri.Hunk_Alloc( sizeof( float ) * 4 * ( tw->numInstances + 1 ), h_low );
	for ( i = 0; i < tw->numInstances; i++ ) {
		const tworldInst_t *in = &tw->instances[i];
		int		best[8];
		float	bestD[8];
		int		nb = 0, q;
		for ( k = 0; k < tw->numLights; k++ ) {
			const float *L = tw->lights + k * 8;
			const float gap = Distance( L, in->center ) - L[3] - in->radius;
			if ( gap >= 0.0f )
				continue;
			if ( nb == 8 ) {
				tooMany++;
				if ( gap >= bestD[7] )
					continue;
				nb = 7;
			}
			for ( q = nb; q > 0 && bestD[q - 1] > gap; q-- ) {
				best[q] = best[q - 1]; bestD[q] = bestD[q - 1];
			}
			best[q] = k; bestD[q] = gap; nb++;
		}
		for ( q = 0; q < 4; q++ ) {
			const int a = ( 2 * q < nb ) ? best[2 * q] + 1 : 0, b = ( 2 * q + 1 < nb ) ? best[2 * q + 1] + 1 : 0;
			tw->instLamps[i][q] = (float)( a + b * 4096 );		// two 12-bit values: exact in a float
		}
		if ( nb )
			lit++;
	}
	ri.Printf( PRINT_ALL, "R_LoadTWorldLampOcclusion: %s: %i lamps at any distance, %i placements lit (%i lamp lists capped at 8)\n",
		name, tw->numLights, lit, tooMany );
}

/*
=================
R_LoadTWorldPBR

Optional maps/<name>.tpbr: "TPBR", version 1, material count, then one twPbrMaterial_t per material of the
world file. Without it the physically based path still works, with default roughness and no normal maps.
=================
*/
static void R_LoadTWorldPBR( tworld_t *tw, const char *bspName )
{
	char	name[MAX_QPATH];
	byte	*buffer = NULL;
	long	len;
	int		i, n, nt = 0, version;
	size_t	stride;

	tw->pbrImages = (image_t **)ri.Hunk_Alloc( sizeof( image_t * ) * ( tw->numTints + 1 ), h_low );
	tw->pbrScales = (float *)ri.Hunk_Alloc( sizeof( float ) * ( tw->numTints + 1 ), h_low );
	tw->pbrPacks = (float *)ri.Hunk_Alloc( sizeof( float ) * ( tw->numTints + 1 ), h_low );
	tw->tileImages = (image_t **)ri.Hunk_Alloc( sizeof( image_t * ) * ( tw->numTints + 1 ), h_low );
	tw->tilePacks = (float *)ri.Hunk_Alloc( sizeof( float ) * ( tw->numTints + 1 ), h_low );

	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".tpbr" );
	len = ri.FS_ReadFile( name, (void **)&buffer );
	if ( len <= 0 || !buffer )
		return;
	version = ( len >= 12 ) ? (int)( (const uint32_t *)buffer )[1] : 0;
	stride = ( version == 2 ) ? sizeof( twPbrMaterial2_t ) : sizeof( twPbrMaterial_t );
	if ( len < 12 || memcmp( buffer, "TPBR", 4 ) || ( version != 1 && version != 2 )
		|| ( (const uint32_t *)buffer )[2] != (uint32_t)tw->numTints
		|| (size_t)len != 12 + (size_t)tw->numTints * stride ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorldPBR: %s does not match the world file\n", name );
		ri.FS_FreeFile( buffer );
		return;
	}
	n = 0;
	for ( i = 0; i < tw->numTints; i++ ) {
		char img[MAX_QPATH];
		const twPbrMaterial_t *pmi = (const twPbrMaterial_t *)( buffer + 12 + (size_t)i * stride );
		const int r = (int)( Com_Clamp( 0.0f, 1.0f, pmi->roughness ) * 255.0f + 0.5f );
		const int m = (int)( Com_Clamp( 0.0f, 1.0f, pmi->metallic ) * 255.0f + 0.5f );
		tw->pbrPacks[i] = (float)( ( r < 1 ? 1 : r ) + 256 * m + 65536 * (int)( pmi->flags & 127 ) );
		tw->pbrScales[i] = ( pmi->scale > 0.0f ) ? pmi->scale : 1.0f;
		if ( version == 2 ) {
			const twPbrMaterial2_t *p2 = (const twPbrMaterial2_t *)pmi;
			const int tu = (int)( Com_Clamp( 0.0f, 255.0f, p2->tileU ) + 0.5f ), tv = (int)( Com_Clamp( 0.0f, 255.0f, p2->tileV ) + 0.5f );
			Q_strncpyz( img, p2->tile, sizeof( img ) );
			if ( img[0] && tu > 0 && tv > 0 && vk.maxBoundDescriptorSets >= 5 ) {
				image_t *im = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE ) );
				if ( im && ( im->flags & IMGFLAG_NOSCALE ) ) {
					tw->tileImages[i] = im;
					tw->tilePacks[i] = (float)( 2 * tu + 1024 * tv );
					nt++;
				}
			}
		}
		Q_strncpyz( img, pmi->image, sizeof( img ) );
		if ( img[0] ) {
			image_t *im = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE ) );
			// only data that reached the GPU unmodified is usable as a normal map: a pre-compressed .dds
			if ( im && ( im->flags & IMGFLAG_NOSCALE ) ) {
				tw->pbrImages[i] = im;
				n++;
			}
		}
	}
	tw->numPbrMaps = n;
	ri.Printf( PRINT_ALL, "R_LoadTWorldPBR: %s: %i materials, %i with a normal map, %i with a tiling colour layer\n", name, tw->numTints, n, nt );
	ri.FS_FreeFile( buffer );
}

/*
=================
TW_ReadWoWTerrain

Optional maps/<name>.twterrain (wow.export JATerrainWriter): WoW's own terrain texturing. Binary: 'TWTR', version 1,
the world file's mesh and vertex counts, the number of materials and of terrain meshes, the ground texture atlas
(char[64]); per material its index, its chunk table and alpha map images (char[64] each); per terrain mesh its index,
its vertex count, and per vertex the chunk's place (two floats: 2 * chunk column + u, 2 * chunk row + v) and its
MCCV vertex colour (r, g, b, 1). Those vertices carry the place in the second UV set and the colour where the WMO
vertex light would be (tworld.vert in_wvl), the materials take tile code 250 (tworld.frag) with the chunk table in
the detail slot, the atlas in the tile slot and the alpha maps in the extra slot. Everything or nothing: when an
image is missing the map keeps its baked tile textures. Returns per mesh its vertex data inside *buf, or NULL.
=================
*/
static const byte **TW_ReadWoWTerrain( tworld_t *tw, const char *bspName, const twHeader_t *h, const twMesh_t *fmesh, byte **buf )
{
	char			name[MAX_QPATH], img[MAX_QPATH];
	long			len;
	const byte		*b;
	const byte		**meshVerts;
	uint32_t		numMats, numTerr, e;
	size_t			o;
	image_t			*atlas;

	*buf = NULL;
	if ( !r_tworldWoWTerrain->integer || vk.maxBoundDescriptorSets < VK_DESC_COUNT )
		return NULL;
	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".twterrain" );
	len = ri.FS_ReadFile( name, (void **)buf );
	if ( len <= 0 || !*buf )
		return NULL;
	b = *buf;
	if ( len < 88 || memcmp( b, "TWTR", 4 ) || ( (const uint32_t *)b )[1] != 1 || ( (const uint32_t *)b )[2] != h->numMeshes
		|| ( (const uint32_t *)b )[3] != h->numVerts ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s does not match the world file, not used\n", name );
		ri.FS_FreeFile( *buf );
		*buf = NULL;
		return NULL;
	}
	numMats = ( (const uint32_t *)b )[4];
	numTerr = ( (const uint32_t *)b )[5];
	Q_strncpyz( img, (const char *)b + 24, sizeof( img ) < 64 ? sizeof( img ) : 64 );
	atlas = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE ) );
	if ( !atlas || !( atlas->flags & IMGFLAG_NOSCALE ) ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s: ground texture atlas %s.dds not found, not used\n", name, img );
		ri.FS_FreeFile( *buf );
		*buf = NULL;
		return NULL;
	}
	tw->terrTable = (image_t **)ri.Hunk_Alloc( sizeof( image_t * ) * ( h->numMaterials + 1 ), h_low );
	tw->terrAlpha = (image_t **)ri.Hunk_Alloc( sizeof( image_t * ) * ( h->numMaterials + 1 ), h_low );
	o = 88;
	for ( e = 0; e < numMats; e++, o += 132 ) {
		uint32_t mi;
		image_t *ti, *ai;
		if ( o + 132 > (size_t)len )
			break;
		mi = *(const uint32_t *)( b + o );
		Q_strncpyz( img, (const char *)b + o + 4, 64 );
		ti = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE | IMGFLAG_NOSCALE | IMGFLAG_CLAMPTOEDGE ) );
		Q_strncpyz( img, (const char *)b + o + 68, 64 );
		ai = R_FindImageFile( img, (imgFlags_t)( IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE | IMGFLAG_NOSCALE | IMGFLAG_CLAMPTOEDGE ) );
		if ( mi >= h->numMaterials || !ti || !ai || ti->width != 128 || ti->height != 32 || ai->height != 1024 )
			break;
		tw->terrTable[mi] = ti;
		tw->terrAlpha[mi] = ai;
	}
	meshVerts = NULL;
	if ( e == numMats ) {
		meshVerts = (const byte **)Z_Malloc( sizeof( byte * ) * ( h->numMeshes + 1 ), TAG_TEMP_WORKSPACE, qtrue );
		for ( e = 0; e < numTerr && o + 8 <= (size_t)len; e++ ) {
			const uint32_t mi = *(const uint32_t *)( b + o ), nv = *(const uint32_t *)( b + o + 4 );
			o += 8;
			if ( mi >= h->numMeshes || nv != fmesh[mi].numVerts || o + (size_t)nv * 12 > (size_t)len )
				break;
			meshVerts[mi] = b + o;
			o += (size_t)nv * 12;
		}
	}
	if ( !meshVerts || e != numTerr ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s: an image or a mesh does not match, not used\n", name );
		if ( meshVerts )
			Z_Free( (void *)meshVerts );
		tw->terrTable = tw->terrAlpha = NULL;
		ri.FS_FreeFile( *buf );
		*buf = NULL;
		return NULL;
	}
	tw->terrAtlas = atlas;
	ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: WoW terrain texturing, %u materials, %u meshes, atlas %i x %i\n", name, numMats, numTerr, atlas->width, atlas->height );
	return meshVerts;
}

/*
=================
R_LoadTWorldWoWFx

Optional maps/<name>.twfx (wow.export JATWorldBuilder.write_effects): WoW's effect cards - fog, mist, light shafts,
clouds - drawn as WoW draws them (the map viewer's mpv_m2 shaders, plus the scrolling it leaves out). Text: "twfx 1",
then per material: its index, the mode (1 = t1 x t2, 2 = 2 x t1 x t2, + 4 fade when seen edge-on, + 8 second texture,
+ 16 the second texture on the second UV set, maps/<name>.tuv2), the first texture's scroll u v and the second's
(UV per second), the second texture or "-". Such a material takes tile code 251 (tworld.frag) and the second texture
the tile slot; its scroll rides in the placement's lamp values (TW_WriteInstRecord). r_tworldWoWFx 0: not used.
=================
*/
static void R_LoadTWorldWoWFx( tworld_t *tw, const char *bspName )
{
	char		name[MAX_QPATH];
	char		*buffer = NULL;
	const char	*p, *tok;
	long		len;
	int			n = 0;

	if ( !r_tworldWoWFx->integer || vk.maxBoundDescriptorSets < 5 )
		return;
	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".twfx" );
	len = ri.FS_ReadFile( name, (void **)&buffer );
	if ( len <= 0 || !buffer )
		return;
	p = buffer;
	tok = COM_ParseExt( &p, qtrue );
	if ( Q_stricmp( tok, "twfx" ) || atoi( COM_ParseExt( &p, qfalse ) ) != 1 ) {
		ri.Printf( PRINT_WARNING, "R_LoadTWorldWoWFx: %s is not a twfx 1 file\n", name );
		ri.FS_FreeFile( buffer );
		return;
	}
	tw->fxScroll = (float *)ri.Hunk_Alloc( sizeof( float ) * 4 * ( tw->numTints + 1 ), h_low );
	while ( 1 ) {
		int mi, mode, k;
		float sc[4];
		tok = COM_ParseExt( &p, qtrue );
		if ( !tok[0] )
			break;
		mi = atoi( tok );
		mode = atoi( COM_ParseExt( &p, qfalse ) );
		for ( k = 0; k < 4; k++ )
			sc[k] = atof( COM_ParseExt( &p, qfalse ) );
		tok = COM_ParseExt( &p, qfalse );
		if ( mi < 0 || mi >= tw->numTints || mode < 0 || mode > 127 )
			continue;
		if ( ( mode & 8 ) ) {
			image_t *im = ( tok[0] && strcmp( tok, "-" ) ) ? R_FindImageFile( tok, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_NOLIGHTSCALE ) ) : NULL;
			if ( !im ) {
				ri.Printf( PRINT_WARNING, "R_LoadTWorldWoWFx: %s: material %i: second texture %s not found\n", name, mi, tok );
				mode &= ~( 8 | 16 | 3 );
			} else {
				tw->tileImages[mi] = im;
			}
		}
		tw->tilePacks[mi] = (float)( 2 * mode + 1024 * 251 );
		for ( k = 0; k < 4; k++ )
			tw->fxScroll[mi * 4 + k] = sc[k];
		n++;
	}
	ri.Printf( PRINT_ALL, "R_LoadTWorldWoWFx: %s: %i materials drawn as WoW's effects\n", name, n );
	ri.FS_FreeFile( buffer );
}

#define TW_ERR( msg ) { ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s: " msg "\n", name ); ri.FS_FreeFile( buffer ); return; }

/*
=================
R_LoadTWorld

Called once per map after the BSP has loaded. bspName is "maps/<name>.bsp".
=================
*/
void R_LoadTWorld( const char *bspName )
{
	char			name[MAX_QPATH];
	byte			*buffer = NULL;
	long			len;
	const twHeader_t	*h;
	const twMaterial_t	*fmat;
	const twMesh_t		*fmesh;
	const twSubmesh_t	*fsub;
	const twInstance_t	*finst;
	const twVertex_t	*fvert;
	const float			**uv2Table = NULL;
	byte				*aoBuf = NULL;
	const byte			*aoVerts = NULL;		// one byte per vertex of the file, or NULL
	byte				*giBuf = NULL;
	const byte			*giVerts = NULL;		// four bytes per vertex of the file, or NULL
	byte				*wvlBuf = NULL;
	const byte			*wvlVerts = NULL;		// WoW lighting: WMO vertex light, four bytes per vertex of the file (maps/<name>.twvl), or NULL
	uint32_t			numInstFile = 0;
	byte				*uv2Buf = NULL;
	byte				*terrBuf = NULL;
	const byte			**terrVerts = NULL;		// WoW terrain: per mesh its vertex data in terrBuf (TW_ReadWoWTerrain), or NULL
	const uint32_t		*findex;
	shader_t		**shaders;
	tworld_t		*tw;
	uint32_t		i, j, l;
	size_t			need;
	int				startTime;

	s_tworld = NULL;

	r_tworld = ri.Cvar_Get( "r_tworld", "1", CVAR_ARCHIVE_ND, "Draw the cooked static world (maps/<name>.tworld) when a map has one" );
	r_tworldStats = ri.Cvar_Get( "r_tworldStats", "0", CVAR_TEMP, "Print cooked-world draw statistics once per second" );
	r_tworldLodHysteresis = ri.Cvar_Get( "r_tworldLodHysteresis", "0.15", CVAR_ARCHIVE_ND, "Cooked world: LOD and small-object hysteresis (default 0.15). A placement keeps its detail level (or stays drawn) until its distance passes the switch distance by this fraction, and switches back only when it comes this fraction closer than it (0 = off, one distance for both ways)" );
	r_tworldMergeBuffers = ri.Cvar_Get( "r_tworldMergeBuffers", "1", CVAR_ARCHIVE_ND | CVAR_LATCH, "Cooked world: meshes share vertex and index buffers of about 64 MB (a few dozen GPU allocations instead of two per mesh, thousands on Naboo; faster load). 0 = one pair per mesh (old)" );
	r_tworldCullClosed = ri.Cvar_Get( "r_tworldCullClosed", "1", CVAR_ARCHIVE_ND, "Cooked world: back faces of closed opaque meshes are not drawn (the source materials are two-sided; a closed mesh's back faces are never seen from outside). 0 = off (every face drawn, old), 1 = on, 2 = on with the opposite winding (test), 3 = force culling on every opaque mesh (test only: the upper bound, breaks open shells)" );
	r_tworldShadowFineLod = ri.Cvar_Get( "r_tworldShadowFineLod", "0", CVAR_ARCHIVE_ND, "Cooked world: placements drawn at a coarser detail level than this take their sun shadow from the main map, not the finer one (the finer map was baked from the full-detail meshes, and a coarse mesh lies below the curved surface it stands for: domes and roofs would shadow themselves in patches). 2 = always the finer map" );
	r_tworldLodDebug = ri.Cvar_Get( "r_tworldLodDebug", "0", CVAR_TEMP, "Cooked world debug: tint placements by detail level (full: unchanged, level 1: green, level 2: red)" );
	// sizes are bounding-sphere radius divided by distance (roughly 1/1000 per pixel of radius at 1080p)
	r_tworldCullSize = ri.Cvar_Get( "r_tworldCullSize", "0.004", CVAR_ARCHIVE_ND, "Cooked world: skip placements smaller than this (radius / distance)" );
	r_tworldLodSize1 = ri.Cvar_Get( "r_tworldLodSize1", "0.12", CVAR_ARCHIVE_ND, "Cooked world: use detail level 1 below this size (radius / distance)" );
	r_tworldLodMinDist = ri.Cvar_Get( "r_tworldLodMinDist", "1200", CVAR_ARCHIVE_ND, "Cooked world: solid (static, opaque) meshes keep their full detail up to this distance in world units, whatever their size; the second reduced level starts at three times this" );
	r_tworldLodSize2 = ri.Cvar_Get( "r_tworldLodSize2", "0.035", CVAR_ARCHIVE_ND, "Cooked world: use detail level 2 below this size (radius / distance)" );
	r_tworldLight = ri.Cvar_Get( "r_tworldLight", "1", CVAR_ARCHIVE_ND, "Cooked world: brightness scale of the sun and ambient light" );

	r_tworldShadows = ri.Cvar_Get( "r_tworldShadows", "1", CVAR_ARCHIVE_ND, "Cooked world: baked sun shadows, 0 = off, up to 1 = sun fully removed in shadow" );
	r_tworldShadowOffset = ri.Cvar_Get( "r_tworldShadowOffset", "2.0", CVAR_TEMP, "Cooked world shadows: receiver offset along its normal, in shadow map texels" );
	r_tworldShadowBias = ri.Cvar_Get( "r_tworldShadowBias", "1.5", CVAR_TEMP, "Cooked world shadows: depth bias, in shadow map texels" );
	r_tworldWaterBump = ri.Cvar_Get( "r_tworldWaterBump", "0.015", CVAR_ARCHIVE_ND, "Cooked world water: slope of the ripples (0 = mirror)" );
	r_tworldPBR = ri.Cvar_Get( "r_tworldPBR", "1", CVAR_ARCHIVE_ND, "Cooked world: 1 = physically based shading (normal maps, roughness, metallic), 0 = classic shading" );
	r_tworldFoliageLight = ri.Cvar_Get( "r_tworldFoliageLight", "0.6", CVAR_ARCHIVE_ND, "Cooked world: share of the ambient light that reaches foliage (1 = lit like open surfaces)" );
	r_tworldHaze = ri.Cvar_Get( "r_tworldHaze", "110000", CVAR_ARCHIVE_ND, "Cooked world: distance in world units at which haze has taken half of the view (0 = no haze)" );
	r_tworldHazeBox = ri.Cvar_Get( "r_tworldHazeBox", "1", CVAR_ARCHIVE_ND, "Cooked world: 1 = the haze counts only the part of the view inside the source scene's fog box (maps/<name>.tfog), as the source's fog does; 0 = the whole distance (far mountain backdrops fade to flat bands)" );
	r_tworldBench = ri.Cvar_Get( "r_tworldBench", "0", CVAR_TEMP, "Cooked world: benchmark section label; every change prints the frame-time figures of the section that ended (0 = off)" );
	r_tworldPortal = ri.Cvar_Get( "r_tworldPortal", "1", CVAR_ARCHIVE_ND, "Cooked world: inside an interior, draw the outside only through its openings (0 = draw everything)" );
	r_tworldAO = ri.Cvar_Get( "r_tworldAO", "0.6", CVAR_ARCHIVE_ND, "Cooked world: strength of the baked ambient occlusion of each mesh (0 = off)" );
	r_tworldLayered = ri.Cvar_Get( "r_tworldLayered", "1", CVAR_ARCHIVE_ND, "Cooked world: stone materials with a maps/<name>.tlayer record are computed from the source's formula per pixel (0 = their baked texture)" );
	r_tworldBloom = ri.Cvar_Get( "r_tworldBloom", "0", CVAR_ARCHIVE_ND, "Cooked world lit with the source scene's light: 1 = keep the full-screen bloom (r_bloom). Off by default: the bloom adds about a fifth to the brightness of a daylight scene, which the source render does not have" );
	r_tworldSkyMirror = ri.Cvar_Get( "r_tworldSkyMirror", "1", CVAR_ARCHIVE_ND, "Cooked world lit with source light: metal and polished surfaces mirror the source's sky at its real brightness (maps/<name>.tenv); 0 = the older, much dimmer reflection" );
	r_tworldShadowDetail = ri.Cvar_Get( "r_tworldShadowDetail", "1", CVAR_ARCHIVE_ND, "Cooked world: use the finer sun shadow map of the central area where the map has one (maps/<name>_shadow2.dds); 0 = the main map everywhere" );
	r_tworldLogView = ri.Cvar_Get( "r_tworldLogView", "0", CVAR_TEMP, "Cooked world: print the eye position and view direction whenever they change (for renders of the source scene from the same camera)" );
	r_tworldView = ri.Cvar_Get( "r_tworldView", "0", CVAR_TEMP, "Cooked world, for comparisons with the source render: 1 = surface colour only, 2 = light only (square root of light / 4), 3 = a grey ramp across the screen (what the display path does to a value)" );
	r_tworldSourceLight = ri.Cvar_Get( "r_tworldSourceLight", "1", CVAR_ARCHIVE_ND, "Cooked world: light it with the source scene's baked sky and bounce light, its sun and its tone curve (needs maps/<name>.tgi; 0 = the older lighting)" );
	r_tworldIndoor = ri.Cvar_Get( "r_tworldIndoor", "0.55", CVAR_ARCHIVE_ND, "Cooked world: share of the ambient light inside fully enclosed spaces (1 = no darkening)" );
	r_tworldLamps = ri.Cvar_Get( "r_tworldLamps", "1", CVAR_ARCHIVE_ND, "Cooked world: brightness of the local lights (lamps), 0 = off" );
	r_tworldLampDistance = ri.Cvar_Get( "r_tworldLampDistance", "4000", CVAR_ARCHIVE_ND, "Cooked world: lamp light is drawn up to this distance from the camera (world units), fading over the last quarter; 0 = no limit" );
	r_tworldLampDebug = ri.Cvar_Get( "r_tworldLampDebug", "0", CVAR_TEMP, "Cooked world: lamp debug view, 1 = no occlusion test, 2 = placements with lamps in red" );
	r_tworldInstancing = ri.Cvar_Get( "r_tworldInstancing", "1", CVAR_ARCHIVE_ND, "Cooked world: 1 = one instanced draw per mesh level and material, 0 = one draw per placement through the model path" );
	r_tworldWoWLight = ri.Cvar_Get( "r_tworldWoWLight", "1", CVAR_ARCHIVE_ND, "Cooked world: maps with a maps/<name>.twlight file (WoW exports) are lit as the wow.export map viewer and WoW light them: texture x ( sky / horizon / ground ambient by the normal + direct x N.L ), with the baked sun shadow, AO and .tgi light on top; no tone curve. 0 = the usual tworld lighting. Other maps are never affected" );
	r_tworldWoWTerrain = ri.Cvar_Get( "r_tworldWoWTerrain", "1", CVAR_ARCHIVE_ND | CVAR_LATCH, "Cooked world: maps with a maps/<name>.twterrain file (WoW exports) texture their ground the way WoW does: per map chunk up to eight tiling ground textures at full resolution, blended by the chunk's alpha maps with WoW's height blend, times the vertex colour; the baked tile texture only in the distance. 0 = the baked tile textures everywhere (blurry close up). Takes effect at the next map load" );
	r_tworldWoWFx = ri.Cvar_Get( "r_tworldWoWFx", "1", CVAR_ARCHIVE_ND | CVAR_LATCH, "Cooked world: maps with a maps/<name>.twfx file (WoW exports) draw WoW's effect cards (fog, mist, light shafts, clouds) as WoW does: two-texture combiners, scrolling textures, fading when seen edge-on. 0 = their first texture only. Takes effect at the next map load" );
	r_tworldWoWTime = ri.Cvar_Get( "r_tworldWoWTime", "-2", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: WoW's time of day for maps whose .twlight has WoW's day: -2 = the server host's real time of day (as WoW follows the realm's clock), 0-2880 half-minutes fixed (720 = 6:00, 1440 = noon, 2160 = 18:00), -1 = WoW's day/night cycle running on the game time (r_tworldWoWDayLength)" );
	r_tworldWoWServerTime = ri.Cvar_Get( "r_tworldWoWServerTime", "-1", CVAR_TEMP, "Cooked world, WoW lighting: the server host's time of day in half-minutes, set by cgame (-1 = none)" );
	r_tworldWoWDayLength = ri.Cvar_Get( "r_tworldWoWDayLength", "48", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: minutes of game time per WoW day when r_tworldWoWTime is -1" );
	r_tworldWoWTerrainAO = ri.Cvar_Get( "r_tworldWoWTerrainAO", "0", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: how much of the baked occlusion (.tao / .tgi) WoW's terrain takes, 0 .. 1 (0 = none, as in WoW, whose ground has no baked occlusion; 1 = as every other mesh). Only WoW terrain (maps with a .twterrain): buildings, props and other maps keep theirs" );
	r_tworldWoWGI = ri.Cvar_Get( "r_tworldWoWGI", "1", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: strength of the baked .tgi light (DevoGI sky visibility and bounce light) on the ambient; 0 = the vertex AO alone" );
	r_tworldWoWVertexLight = ri.Cvar_Get( "r_tworldWoWVertexLight", "1", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: scale of the WMO vertex light (maps/<name>.twvl) on the prepared MOCV / 255; 1 = matches WoW screenshots of the Seat of the Pantheon, 2 = as WebWowViewerCpp passes it to its shader, 0 = off" );
	r_tworldWoWGIRef = ri.Cvar_Get( "r_tworldWoWGIRef", "0", CVAR_ARCHIVE_ND, "Cooked world, WoW lighting: the .tgi light that counts as open sky (the ambient unchanged), per unit of the facing factor; 0 = found from the map's upward-facing baked surfaces at load" );
	r_tworldThreads = ri.Cvar_Get( "r_tworldThreads", "-1", CVAR_ARCHIVE_ND, "Cooked world: worker threads for the per-frame culling and instance data, besides the main thread; -1 = automatic (hardware threads - 1, at most 7), 0 = single-threaded" );
	r_tworldThreadsCheck = ri.Cvar_Get( "r_tworldThreadsCheck", "0", CVAR_TEMP, "Cooked world debug: every frame, compare the threaded culling and instance data with the one-thread path; r_tworldStats prints the result" );

	COM_StripExtension( bspName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".tworld" );

	if ( !vk.vboMdvActive ) {
		// the cooked world is drawn through the model VBO path. Say so instead of showing an empty map, and turn the
		// (latched, saved) settings on so that the next start of the game or vid_restart draws it
		if ( ri.FS_ReadFile( name, NULL ) > 0 ) {
			ri.Printf( PRINT_WARNING, "WARNING: %s is not drawn: it needs r_vbo 1 and r_vbo_models 1. Both are set now; restart the game or type vid_restart.\n", name );
			ri.Cvar_Set( "r_vbo", "1" );
			ri.Cvar_Set( "r_vbo_models", "1" );
		}
		return;
	}

	len = ri.FS_ReadFile( name, (void **)&buffer );
	if ( len <= 0 || !buffer )
		return;		// most maps have none

	startTime = ri.Milliseconds();

	if ( len < (long)sizeof( twHeader_t ) )
		TW_ERR( "file too short" );

	h = (const twHeader_t *)buffer;
	if ( memcmp( h->magic, TWORLD_MAGIC, 4 ) || h->version != TWORLD_VERSION )
		TW_ERR( "wrong magic or version (this build reads version 2)" );

	need = sizeof( twHeader_t )
		+ (size_t)h->numMaterials * sizeof( twMaterial_t )
		+ (size_t)h->numMeshes * sizeof( twMesh_t )
		+ (size_t)h->numSubmeshes * sizeof( twSubmesh_t )
		+ (size_t)h->numInstances * sizeof( twInstance_t )
		+ (size_t)h->numVerts * sizeof( twVertex_t )
		+ (size_t)h->numIndexes * sizeof( uint32_t );
	if ( need != (size_t)len )
		TW_ERR( "size does not match the header counts" );

	fmat	= (const twMaterial_t *)( h + 1 );
	fmesh	= (const twMesh_t *)( fmat + h->numMaterials );
	fsub	= (const twSubmesh_t *)( fmesh + h->numMeshes );
	finst	= (const twInstance_t *)( fsub + h->numSubmeshes );
	fvert	= (const twVertex_t *)( finst + h->numInstances );
	findex	= (const uint32_t *)( fvert + h->numVerts );

	// validate every range before touching the GPU
	for ( i = 0; i < h->numMeshes; i++ ) {
		const twMesh_t *m = &fmesh[i];
		if ( (uint64_t)m->firstVert + m->numVerts > h->numVerts || (uint64_t)m->firstIndex + m->numIndexes > h->numIndexes
			|| m->numVerts == 0 || m->numLods < 1 || m->numLods > TWORLD_MAX_LODS )
			TW_ERR( "mesh range out of bounds" );
		for ( l = 0; l < m->numLods; l++ ) {
			if ( (uint64_t)m->lodFirstSub[l] + m->lodNumSubs[l] > h->numSubmeshes )
				TW_ERR( "mesh detail level out of bounds" );
			for ( j = 0; j < m->lodNumSubs[l]; j++ ) {
				const twSubmesh_t *s = &fsub[m->lodFirstSub[l] + j];
				if ( s->material >= h->numMaterials || (uint64_t)s->firstIndex + s->numIndexes > m->numIndexes )
					TW_ERR( "submesh range out of bounds" );
			}
		}
		for ( j = 0; j < m->numIndexes; j++ ) {
			if ( findex[m->firstIndex + j] >= m->numVerts )
				TW_ERR( "vertex index out of bounds" );
		}
	}
	for ( i = 0; i < h->numInstances; i++ ) {
		if ( finst[i].mesh >= h->numMeshes )
			TW_ERR( "instance mesh out of bounds" );
	}

	tw = (tworld_t *)ri.Hunk_Alloc( sizeof( *tw ), h_low );
	tw->surfaceType = SF_TWORLD;
	tw->numMeshes = h->numMeshes;
	tw->numSubs = h->numSubmeshes;
	tw->numInstances = h->numInstances;
	tw->numVerts = h->numVerts;
	tw->numIndexes = h->numIndexes;
	VectorCopy( h->mins, tw->mins );
	VectorCopy( h->maxs, tw->maxs );
	VectorCopy( h->sunDir, tw->sunDir );
	VectorNormalize( tw->sunDir );
	VectorCopy( h->sunColor, tw->sunColor );
	VectorCopy( h->ambientColor, tw->ambientColor );
	tw->metresPerUnit = ( h->unitsPerMetre > 0.001f ) ? 1.0f / h->unitsPerMetre : 0.0254f;
	Com_Memcpy( tw->originM, &h->reserved[2], sizeof( tw->originM ) );		// two floats; zero in older files
	{
		// the source scene's fog box (maps/<name>.tfog, tools/naboo/pipeline/write_tfog.py): the distance haze counts
		// only the part of the view ray inside it, as the source's fog does. Used when it is centred on the scene
		// origin in x and y (the shader finds the source metres from the origin alone); otherwise the haze counts the
		// whole distance, as before.
		char fname[MAX_QPATH];
		byte *fb = NULL;
		long fl;
		tw->fogBoxHalfM = 0.0f;
		COM_StripExtension( bspName, fname, sizeof( fname ) );
		Q_strcat( fname, sizeof( fname ), ".tfog" );
		fl = ri.FS_ReadFile( fname, (void **)&fb );
		if ( fl >= 32 && fb && !memcmp( fb, "TFOG", 4 ) && ( (const uint32_t *)fb )[1] == 1 ) {
			const float *b = (const float *)( fb + 8 );
			if ( fabsf( b[0] + b[3] ) < 1.0f && fabsf( b[1] + b[4] ) < 1.0f && b[3] > 1.0f && fabsf( b[3] - b[4] ) < 1.0f ) {
				tw->fogBoxHalfM = b[3];
				ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: haze within %.0f m of the scene origin\n", fname, b[3] );
			} else {
				ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s: the fog box is not centred on the scene origin, not used\n", fname );
			}
		}
		if ( fb )
			ri.FS_FreeFile( fb );
	}
	if ( h->reserved[0] || h->reserved[1] ) {
		for ( i = 0; i < 3; i++ ) {
			tw->skyZenith[i] = ( ( h->reserved[0] >> ( 16 - 8 * i ) ) & 255 ) / 255.0f;
			tw->skyHorizon[i] = ( ( h->reserved[1] >> ( 16 - 8 * i ) ) & 255 ) / 255.0f;
		}
	} else {
		VectorSet( tw->skyZenith, 0.35f, 0.50f, 0.80f );
		VectorSet( tw->skyHorizon, 0.75f, 0.80f, 0.85f );
	}
	TW_LoadWoWLight( tw, bspName );
	tw->meshes =(tworldMesh_t *)ri.Hunk_Alloc( sizeof( tworldMesh_t ) * h->numMeshes, h_low );
	tw->subs = (tworldSub_t *)ri.Hunk_Alloc( sizeof( tworldSub_t ) * ( h->numSubmeshes + 1 ), h_low );
	tw->instances = (tworldInst_t *)ri.Hunk_Alloc( sizeof( tworldInst_t ) * ( h->numInstances + 1 ), h_low );
	tw->numTints = h->numMaterials;
	tw->tints = (vec3_t *)ri.Hunk_Alloc( sizeof( vec3_t ) * ( h->numMaterials + 1 ), h_low );

	// materials are ordinary shaders (scripts generated by the cooker) plus a constant tint
	shaders = (shader_t **)ri.Hunk_AllocateTempMemory( sizeof( shader_t * ) * ( h->numMaterials + 1 ) );
	for ( i = 0; i < h->numMaterials; i++ ) {
		char sname[MAX_QPATH];
		Q_strncpyz( sname, fmat[i].shader, sizeof( sname ) );
		shaders[i] = R_FindShader( sname, lightmapsNone, stylesDefault, qtrue );
		if ( !shaders[i] )
			shaders[i] = tr.defaultShader;
		VectorCopy( fmat[i].tint, tw->tints[i] );
		if ( ( fmat[i].flags & TWMAT_BLEND ) && !tw->blendSortShader && shaders[i] != tr.defaultShader )
			tw->blendSortShader = shaders[i];
	}
	tw->alphas = (float *)ri.Hunk_Alloc( sizeof( float ) * ( h->numMaterials + 1 ), h_low );
	for ( i = 0; i < h->numMaterials; i++ ) {
		const uint32_t a = ( fmat[i].flags >> 8 ) & 255;
		tw->alphas[i] = a ? a / 255.0f : 1.0f;
	}
	tw->details = (float *)ri.Hunk_Alloc( sizeof( float ) * ( h->numMaterials + 1 ), h_low );
	tw->anims = (byte *)ri.Hunk_Alloc( h->numMaterials + 1, h_low );
	for ( i = 0; i < h->numMaterials; i++ ) {
		tw->details[i] = (float)( ( fmat[i].flags >> 16 ) & 0xffff );
		tw->anims[i] = (byte)( ( fmat[i].flags >> 1 ) & 7 );
	}
	if ( tw->hasWoW ) {
		// WoW lighting: materials whose (first) stage takes no light (rgbGen identity: wow.export's additive and
		// modulating blends, glows) stay unlit, as the viewer draws its unlit batches
		int numUnlit = 0;
		tw->wowUnlit = (byte *)ri.Hunk_Alloc( h->numMaterials + 1, h_low );
		for ( i = 0; i < h->numMaterials; i++ ) {
			const shaderStage_t *st = ( shaders[i] && shaders[i] != tr.defaultShader ) ? shaders[i]->stages[0] : NULL;
			if ( st && ( st->bundle[0].rgbGen == CGEN_IDENTITY || st->bundle[0].rgbGen == CGEN_IDENTITY_LIGHTING
				|| st->bundle[0].rgbGen == CGEN_VERTEX || st->bundle[0].rgbGen == CGEN_EXACT_VERTEX || st->bundle[0].rgbGen == CGEN_CONST ) ) {
				tw->wowUnlit[i] = 1;
				numUnlit++;
			}
		}
		ri.Printf( PRINT_ALL, "R_LoadTWorld: WoW lighting: %d of %u materials unlit (rgbGen identity / vertex / const)\n", numUnlit, h->numMaterials );
	}
	for ( i = 0; i < h->numMaterials; i++ ) {
		if ( !( fmat[i].flags & TWMAT_UNLIT ) )
			continue;
		if ( !tw->wowUnlit )
			tw->wowUnlit = (byte *)ri.Hunk_Alloc( h->numMaterials + 1, h_low );
		tw->wowUnlit[i] = 2;
	}

	// the far plane and the cull distance must cover the cooked world, whatever the BSP's worldspawn says
	{
		vec3_t size;
		float need;
		VectorSubtract( h->maxs, h->mins, size );
		need = VectorLength( size ) / 1.732f;
		if ( need < 8.0e6f && tr.distanceCull < need )
			tr.distanceCull = need;
	}
	tw->visInst = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numInstances + 1 ), h_low );
	tw->visLod = (byte *)ri.Hunk_Alloc( h->numInstances + 1, h_low );
	tw->visAllInst = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numInstances + 1 ), h_low );
	tw->visAllLod = (byte *)ri.Hunk_Alloc( h->numInstances + 1, h_low );
	tw->visKey = (uint32_t *)ri.Hunk_Alloc( sizeof( uint32_t ) * ( h->numInstances + 1 ), h_low );
	tw->sortInst = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numInstances + 1 ), h_low );
	tw->visAllMesh = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numInstances + 1 ), h_low );
	tw->sortMesh = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numInstances + 1 ), h_low );
	tw->sortLod = (byte *)ri.Hunk_Alloc( h->numInstances + 1, h_low );
	tw->lodState = (byte *)ri.Hunk_Alloc( h->numInstances + 1, h_low );
	Com_Memset( tw->lodState, TW_STATE_UNKNOWN, h->numInstances + 1 );
	tw->drawList = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numSubmeshes + 1 ), h_low );
	tw->batchCount = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numSubmeshes + 1 ) * 3, h_low );
	tw->batchStart = tw->batchCount + h->numSubmeshes + 1;
	tw->batchCursor = tw->batchStart + h->numSubmeshes + 1;
	tw->subOrder = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numSubmeshes + 1 ), h_low );
	tw->fillCount = (int *)ri.Hunk_Alloc( sizeof( int ) * ( h->numSubmeshes + 1 ) * TW_FILL_JOBS, h_low );
	tw->blendSurfaceType = SF_TWORLD;

	if ( tw->hasWoW )
		terrVerts = TW_ReadWoWTerrain( tw, bspName, h, fmesh, &terrBuf );

	// optional second UV set (maps/<name>.tuv2): "TUV2", version 1, count, then per entry the mesh index, its vertex
	// count and two floats per vertex. Meshes whose colour texture uses another UV set than their normal map.
	{
		char uname[MAX_QPATH];
		long ulen;
		COM_StripExtension( bspName, uname, sizeof( uname ) );
		Q_strcat( uname, sizeof( uname ), ".tuv2" );
		uv2Table = (const float **)ri.Hunk_AllocateTempMemory( sizeof( float * ) * ( h->numMeshes + 1 ) );
		Com_Memset( uv2Table, 0, sizeof( float * ) * ( h->numMeshes + 1 ) );
		ulen = ri.FS_ReadFile( uname, (void **)&uv2Buf );
		if ( ulen >= 12 && uv2Buf && !memcmp( uv2Buf, "TUV2", 4 ) && ( (const uint32_t *)uv2Buf )[1] == 1 ) {
			const uint32_t n = ( (const uint32_t *)uv2Buf )[2];
			size_t o = 12;
			uint32_t e, used = 0;
			for ( e = 0; e < n && o + 8 <= (size_t)ulen; e++ ) {
				const uint32_t mi = *(const uint32_t *)( uv2Buf + o ), nv = *(const uint32_t *)( uv2Buf + o + 4 );
				o += 8;
				if ( o + (size_t)nv * 8 > (size_t)ulen )
					break;
				if ( mi < h->numMeshes && nv == fmesh[mi].numVerts ) {
					uv2Table[mi] = (const float *)( uv2Buf + o );
					used++;
				}
				o += (size_t)nv * 8;
			}
			ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: second UV set for %u meshes\n", uname, used );
		}
	}

	{
		// optional ambient occlusion per vertex: "TAO1", version 1, vertex count, then one byte per vertex
		char aname[MAX_QPATH];
		long alen;
		COM_StripExtension( bspName, aname, sizeof( aname ) );
		Q_strcat( aname, sizeof( aname ), ".tao" );
		alen = ri.FS_ReadFile( aname, (void **)&aoBuf );
		if ( alen >= 12 && aoBuf && !memcmp( aoBuf, "TAO1", 4 ) && ( (const uint32_t *)aoBuf )[1] == 1
			&& ( (const uint32_t *)aoBuf )[2] == h->numVerts && (size_t)alen == 12 + (size_t)h->numVerts ) {
			aoVerts = aoBuf + 12;
			ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: ambient occlusion for %u vertices\n", aname, h->numVerts );
		}
	}

	{
		// optional baked sky and bounce light (tools/bake_vertex_gi.cpp): "TGI1", version 1, vertex count, placement
		// count, sun light RGB (3 floats), then 4 bytes per vertex and 4 per placement: r, g, b = 255 * sqrt( light / 2 ),
		// a = 255 where baked
		char gname[MAX_QPATH];
		long glen;
		COM_StripExtension( bspName, gname, sizeof( gname ) );
		Q_strcat( gname, sizeof( gname ), ".tgi" );
		glen = ri.FS_ReadFile( gname, (void **)&giBuf );
		if ( glen >= 28 && giBuf && !memcmp( giBuf, "TGI1", 4 ) && ( (const uint32_t *)giBuf )[1] == 1
			&& ( (const uint32_t *)giBuf )[2] == h->numVerts && ( (const uint32_t *)giBuf )[3] == h->numInstances
			&& (size_t)glen == 28 + (size_t)h->numVerts * 4 + (size_t)h->numInstances * 4 ) {
			giVerts = giBuf + 28;
			Com_Memcpy( tw->giSun, giBuf + 16, 12 );
			{
				char ename[MAX_QPATH];
				byte *eb = NULL;
				long el;
				COM_StripExtension( bspName, ename, sizeof( ename ) );
				Q_strcat( ename, sizeof( ename ), ".tenv" );
				el = ri.FS_ReadFile( ename, (void **)&eb );
				if ( el >= 48 && eb && !memcmp( eb, "TENV", 4 ) && ( (const uint32_t *)eb )[1] == 1 ) {
					Com_Memcpy( tw->envSky, eb + 8, 40 );
					tw->hasEnv = ( tw->envSky[9] > 0.01f && tw->envSky[9] < 0.99f ) ? qtrue : qfalse;
					ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: the source sky for reflections\n", ename );
				}
				if ( eb )
					ri.FS_FreeFile( eb );
			}
			tw->giInst = (byte *)ri.Hunk_Alloc( h->numInstances * 4 + 4, h_low );
			Com_Memcpy( tw->giInst, giVerts + (size_t)h->numVerts * 4, (size_t)h->numInstances * 4 );
			{
				// the grid for models: upward-facing baked vertices of meshes placed once, by cell and height slot
				const int gw = (int)( ( h->maxs[0] - h->mins[0] ) / TW_GI_CELL ) + 1, gh = (int)( ( h->maxs[1] - h->mins[1] ) / TW_GI_CELL ) + 1;
				if ( gw > 0 && gh > 0 && gw <= 4096 && gh <= 4096 ) {
					const size_t slots = (size_t)gw * gh * 4;
					float *acc = (float *)Z_Malloc( (int)( slots * 4 * sizeof( float ) ), TAG_TEMP_WORKSPACE, qtrue );
					int *one = (int *)Z_Malloc( (int)( ( h->numMeshes + 1 ) * sizeof( int ) ), TAG_TEMP_WORKSPACE, qtrue );
					uint32_t mi, vi, ii;
					size_t e;
					tw->giGridZ = (short *)ri.Hunk_Alloc( (int)( slots * sizeof( short ) ), h_low );
					tw->giGridRGB = (byte *)ri.Hunk_Alloc( (int)( slots * 3 ), h_low );
					tw->giGridW = gw; tw->giGridH = gh;
					for ( e = 0; e < slots; e++ )
						tw->giGridZ[e] = TW_GI_EMPTY;
					for ( ii = 0; ii < h->numInstances; ii++ )		// 0: unused, -1: several placements, else placement + 1
						if ( finst[ii].mesh < h->numMeshes )
							one[finst[ii].mesh] = one[finst[ii].mesh] ? -1 : (int)ii + 1;
					for ( mi = 0; mi < h->numMeshes; mi++ ) {
						const float *M;
						if ( one[mi] <= 0 )
							continue;
						M = finst[one[mi] - 1].m;
						for ( vi = fmesh[mi].firstVert; vi < fmesh[mi].firstVert + fmesh[mi].numVerts; vi++ ) {
							const twVertex_t *v = &fvert[vi];
							const byte *g = giVerts + (size_t)vi * 4;
							float w[3];
							int cx, cy, zs, k;
							if ( !g[3] || g[1] < 10 || M[8] * v->normal[0] + M[9] * v->normal[1] + M[10] * v->normal[2] < 0.7f )
								continue;
							w[0] = M[0] * v->xyz[0] + M[1] * v->xyz[1] + M[2] * v->xyz[2] + M[3];
							w[1] = M[4] * v->xyz[0] + M[5] * v->xyz[1] + M[6] * v->xyz[2] + M[7];
							w[2] = M[8] * v->xyz[0] + M[9] * v->xyz[1] + M[10] * v->xyz[2] + M[11];
							cx = (int)( ( w[0] - h->mins[0] ) / TW_GI_CELL ); cy = (int)( ( w[1] - h->mins[1] ) / TW_GI_CELL );
							zs = (int)floorf( w[2] / TW_GI_SLOT );
							if ( cx < 0 || cy < 0 || cx >= gw || cy >= gh || zs <= TW_GI_EMPTY || zs > 32767 )
								continue;
							for ( k = 0; k < 4; k++ ) {
								e = ( (size_t)cy * gw + cx ) * 4 + k;
								if ( tw->giGridZ[e] == TW_GI_EMPTY )
									tw->giGridZ[e] = (short)zs;
								if ( tw->giGridZ[e] == zs ) {
									acc[e * 4] += g[0]; acc[e * 4 + 1] += g[1]; acc[e * 4 + 2] += g[2]; acc[e * 4 + 3] += 1.0f;
									break;
								}
							}
						}
					}
					for ( e = 0; e < slots; e++ ) {
						if ( acc[e * 4 + 3] > 0.0f ) {
							tw->giGridRGB[e * 3] = (byte)( acc[e * 4] / acc[e * 4 + 3] + 0.5f );
							tw->giGridRGB[e * 3 + 1] = (byte)( acc[e * 4 + 1] / acc[e * 4 + 3] + 0.5f );
							tw->giGridRGB[e * 3 + 2] = (byte)( acc[e * 4 + 2] / acc[e * 4 + 3] + 0.5f );
						}
					}
					Z_Free( acc ); Z_Free( one );
				}
			}
			ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: baked sky and bounce light for %u vertices, %u placements\n", gname, h->numVerts, h->numInstances );
			{
				// repeated meshes: "TGX1", version 2, placements, samples, row width, then the first sample of every placement.
				// The samples are maps/<name>_gi.dds, a 16-bit data texture with two texels per sample (tools/naboo/pipeline/pack_gix.py)
				char xname[MAX_QPATH], iname[MAX_QPATH];
				byte *xb = NULL;
				long xl;
				Com_sprintf( xname, sizeof( xname ), "%sx", gname );
				COM_StripExtension( gname, iname, sizeof( iname ) );
				Q_strcat( iname, sizeof( iname ), "_gi" );
				xl = ( vk.maxBoundDescriptorSets >= VK_DESC_COUNT ) ? ri.FS_ReadFile( xname, (void **)&xb ) : 0;
				if ( xl >= 20 && xb ) {
					const uint32_t *xh = (const uint32_t *)xb;
					const uint32_t nInst = xh[2], nSamp = xh[3], w = xh[4];
					const uint32_t rows = w ? ( 2 * nSamp + w - 1 ) / w : 0;
					if ( !memcmp( xb, "TGX1", 4 ) && xh[1] == 2 && nInst == h->numInstances && w == 8192 && rows > 0 && rows <= 16384
						&& (size_t)xl == 20 + (size_t)nInst * 4 ) {
						image_t *gim = R_FindImageFile( iname, (imgFlags_t)( IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE | IMGFLAG_NOLIGHTSCALE ) );
						if ( gim && gim->internalFormat == VK_FORMAT_R16_UNORM && gim->width == (int)w && gim->height == (int)rows ) {
							tw->giXBase = (int *)ri.Hunk_Alloc( (int)( nInst * sizeof( int ) ), h_low );
							Com_Memcpy( tw->giXBase, xb + 20, (size_t)nInst * 4 );
							tw->giXImage = gim;
							ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: light per vertex for the placements of repeated meshes, %u samples\n", xname, nSamp );
						} else {
							ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s.dds is missing, not R16 or not the size %s names\n", iname, xname );
						}
					} else {
						ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s does not match the world file\n", xname );
					}
				}
				if ( xb )
					ri.FS_FreeFile( xb );
			}
		}
	}

	if ( tw->hasWoW ) {
		// WoW lighting: the WMOs' vertex light (maps/<name>.twvl, wow.export JATWorldBuilder.write_vertex_light): "TWVL",
		// version 1, vertex count, mesh count, 4 bytes per vertex (rgb: the client's precomputed light MOCV after
		// FixColorVertexAlpha, used as 2 x rgb / 255; a: 255 = lit from outside .. 0 = interior), then per mesh its
		// interior ambient colour (3 floats)
		char wname[MAX_QPATH];
		long wlen;
		COM_StripExtension( bspName, wname, sizeof( wname ) );
		Q_strcat( wname, sizeof( wname ), ".twvl" );
		wlen = ri.FS_ReadFile( wname, (void **)&wvlBuf );
		if ( wlen >= 16 && wvlBuf && !memcmp( wvlBuf, "TWVL", 4 ) && ( (const uint32_t *)wvlBuf )[1] == 1
			&& ( (const uint32_t *)wvlBuf )[2] == h->numVerts && ( (const uint32_t *)wvlBuf )[3] == h->numMeshes
			&& (size_t)wlen == 16 + (size_t)h->numVerts * 4 + (size_t)h->numMeshes * 12 ) {
			wvlVerts = wvlBuf + 16;
			tw->wowIntAmb = (float *)ri.Hunk_Alloc( sizeof( float ) * 3 * ( h->numMeshes + 1 ), h_low );
			Com_Memcpy( tw->wowIntAmb, wvlBuf + 16 + (size_t)h->numVerts * 4, (size_t)h->numMeshes * 12 );
			ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: WMO vertex light for %u vertices\n", wname, h->numVerts );
		} else if ( wlen > 0 ) {
			ri.Printf( PRINT_WARNING, "R_LoadTWorld: %s does not match the world file, not used\n", wname );
		}
	}

	tw->wowGIRef = 0.0f;
	if ( tw->hasWoW && giVerts ) {
		// WoW lighting with a .tgi: the baked light (sky that reaches the surface + bounce light, the sun excluded) is
		// used relative to what an open, upward surface receives, which keeps WoW's ambient unchanged. That reference:
		// the 90th percentile of the luminance of the upward-facing baked surfaces (open ground; the 70th used before
		// counted partly hidden ground as open and darkened open maps to about 0.7), per unit of the facing factor the
		// vertex shader applies (tworld.vert: mix( 0.5, 1.15, n.z / 2 + 0.5 )). The shader uses it as an occlusion
		// only (at most 1): WoW has no bounce light, open areas keep WoW's brightness.
		// (luminance, r, g, b) per sample
		std::vector<std::array<float, 4>> lum;
		std::vector<int> once( h->numMeshes, 0 );
		uint32_t ii, vi;
		auto addSample = [&]( const byte *g, const float div ) {
			const float r = g[0] * g[0] * ( 2.0f / 65025.0f ) / div, gg = g[1] * g[1] * ( 2.0f / 65025.0f ) / div, b = g[2] * g[2] * ( 2.0f / 65025.0f ) / div;
			lum.push_back( { 0.2126f * r + 0.7152f * gg + 0.0722f * b, r, gg, b } );
		};
		for ( ii = 0; ii < h->numInstances; ii++ )
			once[finst[ii].mesh] = once[finst[ii].mesh] ? -1 : (int)ii + 1;
		for ( ii = 0; ii < h->numInstances; ii++ ) {
			const byte *g = tw->giInst + ii * 4;
			const float *M = finst[ii].m;
			if ( !g[3] || once[finst[ii].mesh] > 0 )
				continue;		// singly placed meshes: their vertices below
			// a repeated mesh's one value counts once per placement, if the placement stands upright
			if ( M[10] < 0.7f )
				continue;
			addSample( g, 1.0f );
		}
		for ( ii = 0; ii < h->numMeshes; ii++ ) {
			const float *M;
			if ( once[ii] <= 0 )
				continue;
			M = finst[once[ii] - 1].m;
			for ( vi = fmesh[ii].firstVert; vi < fmesh[ii].firstVert + fmesh[ii].numVerts; vi += 3 ) {		// every third vertex is plenty
				const twVertex_t *v = &fvert[vi];
				const byte *g = giVerts + (size_t)vi * 4;
				vec3_t n;
				float nl, nz;
				if ( !g[3] )
					continue;
				n[0] = M[0] * v->normal[0] + M[1] * v->normal[1] + M[2] * v->normal[2];
				n[1] = M[4] * v->normal[0] + M[5] * v->normal[1] + M[6] * v->normal[2];
				n[2] = M[8] * v->normal[0] + M[9] * v->normal[1] + M[10] * v->normal[2];
				nl = VectorLength( n );
				nz = ( nl > 1e-6f ) ? n[2] / nl : 0.0f;
				if ( nz < 0.7f )
					continue;
				addSample( g, 0.5f + 0.65f * ( nz * 0.5f + 0.5f ) );
			}
		}
		if ( lum.size() >= 16 ) {
			// the colour: the mean of the samples between the 85th and the 95th percentile
			size_t k, n = 0;
			std::sort( lum.begin(), lum.end(), []( const std::array<float, 4> &a, const std::array<float, 4> &b ) { return a[0] < b[0]; } );
			tw->wowGIRef = lum[lum.size() * 9 / 10][0];
			VectorClear( tw->wowGIRefRGB );
			for ( k = lum.size() * 85 / 100; k <= lum.size() * 95 / 100 && k < lum.size(); k++, n++ ) {
				tw->wowGIRefRGB[0] += lum[k][1]; tw->wowGIRefRGB[1] += lum[k][2]; tw->wowGIRefRGB[2] += lum[k][3];
			}
			if ( n ) {
				const float lm = 0.2126f * tw->wowGIRefRGB[0] + 0.7152f * tw->wowGIRefRGB[1] + 0.0722f * tw->wowGIRefRGB[2];
				if ( lm > 1e-6f )
					VectorScale( tw->wowGIRefRGB, tw->wowGIRef / lm, tw->wowGIRefRGB );		// that colour at the 90th percentile's luminance
			}
			ri.Printf( PRINT_ALL, "R_LoadTWorld: WoW lighting: the .tgi light of open upward surfaces is %.4f (%.4f %.4f %.4f, from %d samples)\n",
				tw->wowGIRef, tw->wowGIRefRGB[0], tw->wowGIRefRGB[1], tw->wowGIRefRGB[2], (int)lum.size() );
		}
		if ( tw->wowGIRef <= 1e-4f || tw->wowGIRefRGB[0] <= 1e-5f || tw->wowGIRefRGB[1] <= 1e-5f || tw->wowGIRefRGB[2] <= 1e-5f )
			tw->wowGIRef = 0.0f;
	}

	// one vertex buffer and one index buffer per mesh (all detail levels), in the MD3 VBO layout
	int numClosedSubs = 0;
	size_t closedTris = 0;
	// shared buffers: meshes are packed into groups of about 64 MB; a mesh keeps its own (local) indices and is
	// drawn with its group's vertex offset (the light lookup subtracts it again: tworld.vert, gl_VertexIndex)
	const qboolean mergeBuffers = ( r_tworldMergeBuffers->integer && r_tworldInstancing->integer ) ? qtrue : qfalse;
	std::vector<byte> gData;
	std::vector<uint32_t> gIdx;
	std::vector<int> gMeshes;
	std::vector<int> meshVertBase( mergeBuffers ? h->numMeshes : 0 ), meshIdxBase( mergeBuffers ? h->numMeshes : 0 );
	int numGroups = 0;
	auto flushGroup = [&]() {
		if ( gMeshes.empty() )
			return;
		char gName[MAX_QPATH];
		Com_sprintf( gName, sizeof( gName ), "tworld_g%d", numGroups++ );
		VBO_t *gv = R_CreateVBO( gName, gData.data(), (int)gData.size() );
		IBO_t *gi = R_CreateIBO( gName, (const byte *)gIdx.data(), (int)( gIdx.size() * sizeof( uint32_t ) ) );
		gv->offsets[0] = 0;
		gv->offsets[5] = sizeof( vec4_t );
		gv->offsets[2] = sizeof( vec4_t ) * 2;
		gv->offsets[8] = sizeof( vec4_t ) * 2 + sizeof( vec2_t );
		for ( int gm : gMeshes ) {
			const twMesh_t *mm = &fmesh[gm];
			for ( uint32_t gl = 0; gl < mm->numLods; gl++ )
				for ( uint32_t gj = 0; gj < mm->lodNumSubs[gl]; gj++ ) {
					tw->subs[mm->lodFirstSub[gl] + gj].surf.vbo = gv;
					tw->subs[mm->lodFirstSub[gl] + gj].surf.ibo = gi;
				}
		}
		gData.clear();
		gIdx.clear();
		gMeshes.clear();
	};
	for ( i = 0; i < h->numMeshes; i++ ) {
		const twMesh_t *m = &fmesh[i];
		const int stride = sizeof( vec4_t ) + sizeof( vec4_t ) + sizeof( vec2_t ) + sizeof( vec4_t );
		const int dataSize = stride * m->numVerts;
		byte *data = (byte *)Z_Malloc( dataSize, TAG_TEMP_WORKSPACE, qtrue );
		byte *p = data;
		char bufName[MAX_QPATH];
		VBO_t *vbo;
		IBO_t *ibo;

		tw->meshes[i].zmin = tw->meshes[i].zmax = fvert[m->firstVert].xyz[2];
		for ( j = 0; j < m->numVerts; j++, p += stride ) {
			const twVertex_t *v = &fvert[m->firstVert + j];
			float *out = (float *)p;
			if ( v->xyz[2] < tw->meshes[i].zmin ) tw->meshes[i].zmin = v->xyz[2];
			if ( v->xyz[2] > tw->meshes[i].zmax ) tw->meshes[i].zmax = v->xyz[2];
			out[0] = v->xyz[0]; out[1] = v->xyz[1]; out[2] = v->xyz[2];
			out[3] = aoVerts ? aoVerts[m->firstVert + j] * ( 1.0f / 255.0f ) : 1.0f;
			if ( giVerts && giVerts[( m->firstVert + j ) * 4 + 3] ) {
				// a baked vertex carries its light instead of its openness: -( 1 + r + 256 g + 65536 b ), exact in a float
				const byte *g = giVerts + (size_t)( m->firstVert + j ) * 4;
				out[3] = -( 1.0f + (float)g[0] + 256.0f * (float)g[1] + 65536.0f * (float)g[2] );
			}
			out[4] = v->normal[0]; out[5] = v->normal[1]; out[6] = v->normal[2]; out[7] = 0.0f;
			out[8] = v->st[0]; out[9] = v->st[1];
			if ( uv2Table[i] ) {
				Com_Memcpy( out + 10, uv2Table[i] + j * 2, 8 );		// the file is not aligned
			} else {
				out[10] = v->st[0]; out[11] = v->st[1];
			}
			// WoW lighting: the WMO vertex light in the two spare floats (tworld.vert in_wvl): 1 + r + 256 g + 65536 b
			// (exact in a float; 0 = none), and how much the vertex is lit from outside
			if ( wvlVerts ) {
				const byte *w = wvlVerts + (size_t)( m->firstVert + j ) * 4;
				out[12] = 1.0f + (float)w[0] + 256.0f * (float)w[1] + 65536.0f * (float)w[2];
				out[13] = w[3] * ( 1.0f / 255.0f );
			}
			// WoW terrain: the chunk's place in the second UV set, the vertex colour (MCCV) where the vertex light would be
			if ( terrVerts && terrVerts[i] ) {
				const byte *tv = terrVerts[i] + (size_t)j * 12;
				Com_Memcpy( out + 10, tv, 8 );
				out[12] = 1.0f + (float)tv[8] + 256.0f * (float)tv[9] + 65536.0f * (float)tv[10];
				out[13] = 1.0f;
			}
		}

		if ( mergeBuffers ) {
			if ( !gMeshes.empty() && gData.size() + (size_t)dataSize > ( (size_t)64 << 20 ) )
				flushGroup();
			meshVertBase[i] = (int)( gData.size() / stride );
			meshIdxBase[i] = (int)gIdx.size();
			gData.insert( gData.end(), data, data + dataSize );
			gIdx.insert( gIdx.end(), findex + m->firstIndex, findex + m->firstIndex + m->numIndexes );
			gMeshes.push_back( i );
			vbo = NULL;		// set with the group (flushGroup)
			ibo = NULL;
			Z_Free( data );
		} else {
			Com_sprintf( bufName, sizeof( bufName ), "tworld_%u", i );
			vbo = R_CreateVBO( bufName, data, dataSize );
			// (vertex-cache order, if wanted, is done offline by tools/tworld_vcache.exe --vcache)
			ibo = R_CreateIBO( bufName, (const byte *)( findex + m->firstIndex ), sizeof( uint32_t ) * m->numIndexes );
			Z_Free( data );

			vbo->offsets[0] = 0;
			vbo->offsets[5] = sizeof( vec4_t );
			vbo->offsets[2] = sizeof( vec4_t ) * 2;
			vbo->offsets[8] = sizeof( vec4_t ) * 2 + sizeof( vec2_t );
		}

		// cloth fixed to metal at its lower end (banners with a weighted bar, awnings on their frame): the height
		// where the still part of the mesh meets the cloth. The cloth waves only above it (tworld.vert)
		tw->meshes[i].clothTop = tw->meshes[i].zmax;
		tw->meshes[i].clothPin = -1e9f;
		if ( m->numLods > 0 ) {
			float cMin = 1e9f, cMax = -1e9f, sTop[64];
			int nStill = 0;
			for ( j = 0; j < m->lodNumSubs[0]; j++ ) {
				const twSubmesh_t *s = &fsub[m->lodFirstSub[0] + j];
				const qboolean cloth = ( tw->anims[s->material] == 3 ) ? qtrue : qfalse;
				float lo = 1e9f, hi = -1e9f;
				uint32_t k;
				if ( ( fmat[s->material].flags & TWMAT_BLEND ) && !cloth )
					continue;
				for ( k = 0; k < s->numIndexes; k++ ) {
					const float z = fvert[m->firstVert + findex[m->firstIndex + s->firstIndex + k]].xyz[2];
					if ( z < lo ) lo = z;
					if ( z > hi ) hi = z;
				}
				if ( cloth ) {
					if ( lo < cMin ) cMin = lo;
					if ( hi > cMax ) cMax = hi;
				} else if ( nStill < 64 ) {
					sTop[nStill++] = hi;
				}
			}
			if ( cMax > cMin ) {
				tw->meshes[i].clothTop = cMax;
				for ( j = 0; j < nStill; j++ ) {
					if ( sTop[j] > cMin ) {
						const float pin = ( sTop[j] < cMax ) ? sTop[j] : cMax;
						if ( pin > tw->meshes[i].clothPin )
							tw->meshes[i].clothPin = pin;
					}
				}
			}
		}

		tw->meshes[i].numLods = m->numLods;
		for ( l = 0; l < m->numLods; l++ ) {
			tw->meshes[i].lodFirstSub[l] = m->lodFirstSub[l];
			tw->meshes[i].lodNumSubs[l] = m->lodNumSubs[l];

			for ( j = 0; j < m->lodNumSubs[l]; j++ ) {
				const twSubmesh_t *s = &fsub[m->lodFirstSub[l] + j];
				tworldSub_t *out = &tw->subs[m->lodFirstSub[l] + j];

				out->shader = shaders[s->material];
				out->tintIndex = s->material;
				out->pass = ( fmat[s->material].flags & TWMAT_BLEND ) ? 1 : 0;
				{
					const shaderStage_t *st0 = out->shader->stages[0];
					const image_t *im0 = st0 ? st0->bundle[0].image[0] : NULL;
					out->texNoScale = ( im0 && ( im0->flags & IMGFLAG_NOLIGHTSCALE ) ) ? 1.0f : 0.0f;
				}
				tw->meshes[i].lodPassMask[l] |= 1 << out->pass;
				out->surf.surfaceType = SF_VBO_MDVMESH;
				out->surf.vbo = vbo;
				out->surf.ibo = ibo;
				out->surf.indexOffset = ( mergeBuffers ? meshIdxBase[i] : 0 ) + s->firstIndex;
				out->vertexBase = mergeBuffers ? meshVertBase[i] : 0;
				out->surf.numIndexes = s->numIndexes;
				out->surf.numVerts = m->numVerts;
				out->surf.minIndex = 0;
				out->surf.maxIndex = m->numVerts - 1;
			}

			// back-face culling for a closed mesh: tools/tworld_vcache.exe tests each level's opaque parts offline and
			// writes the result into the submesh's spare field (0x434C00nn: 1 = counter-clockwise faces outward, 2 =
			// inward); a file without it gets no culling. (Testing at load took about 25 s on Naboo.)
			int sign = 0;
			for ( j = 0; j < m->lodNumSubs[l]; j++ ) {
				const uint32_t tag = fsub[m->lodFirstSub[l] + j].reserved;
				if ( ( tag & 0xFFFF0000u ) == 0x434C0000u )
					sign = ( ( tag & 0xFF ) == 1 ) ? 1 : ( ( tag & 0xFF ) == 2 ) ? -1 : 0;
			}
			for ( j = 0; j < m->lodNumSubs[l]; j++ ) {
				tworldSub_t *out = &tw->subs[m->lodFirstSub[l] + j];
				out->closedSign = ( out->pass == 0 ) ? sign : 0;
				if ( sign && out->pass == 0 ) {
					numClosedSubs++;
					closedTris += out->surf.numIndexes / 3;
				}
			}
		}
	}
	flushGroup();
	tw->mergedBuffers = mergeBuffers;
	if ( mergeBuffers )
		ri.Printf( PRINT_ALL, "R_LoadTWorld: %d shared vertex/index buffer pairs for %u meshes (r_tworldMergeBuffers)\n", numGroups, h->numMeshes );
	ri.Printf( PRINT_ALL, "R_LoadTWorld: %d submeshes (%u triangles) are closed opaque surfaces: back faces culled with r_tworldCullClosed\n", numClosedSubs, (unsigned)closedTris );
	ri.Hunk_FreeTempMemory( shaders );

	for ( i = 0; i < h->numSubmeshes; i++ )
		tw->subOrder[i] = i;
	s_sortSubs = tw->subs;
	qsort( tw->subOrder, h->numSubmeshes, sizeof( int ), TW_CompareSubs );

	for ( i = 0; i < h->numInstances; i++ ) {
		const twInstance_t *in = &finst[i];
		tworldInst_t *out = &tw->instances[i];
		float *mm = out->matrix;

		out->mesh = in->mesh;
		mm[0] = in->m[0];  mm[1] = in->m[4];  mm[2] = in->m[8];   mm[3] = 0.0f;
		mm[4] = in->m[1];  mm[5] = in->m[5];  mm[6] = in->m[9];   mm[7] = 0.0f;
		mm[8] = in->m[2];  mm[9] = in->m[6];  mm[10] = in->m[10]; mm[11] = 0.0f;
		mm[12] = in->m[3]; mm[13] = in->m[7]; mm[14] = in->m[11]; mm[15] = 1.0f;
		VectorCopy( in->center, out->center );
		out->radius = in->radius;
	}

	ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: %u meshes, %u submeshes, %u instances, %u materials, %u verts, %u tris (all detail levels), %.1f MB file, %i ms\n",
		name, h->numMeshes, h->numSubmeshes, h->numInstances, h->numMaterials, h->numVerts, h->numIndexes / 3,
		len / ( 1024.0f * 1024.0f ), ri.Milliseconds() - startTime );

	numInstFile = h->numInstances;		// the header lives in the file buffer, which is released next
	ri.FS_FreeFile( buffer );
	if ( aoBuf )
		ri.FS_FreeFile( aoBuf );
	if ( giBuf )
		ri.FS_FreeFile( giBuf );
	if ( wvlBuf )
		ri.FS_FreeFile( wvlBuf );
	if ( uv2Buf )
		ri.FS_FreeFile( uv2Buf );
	ri.Hunk_FreeTempMemory( uv2Table );
	if ( terrVerts )
		Z_Free( (void *)terrVerts );
	if ( terrBuf )
		ri.FS_FreeFile( terrBuf );
	{
		// optional sky occlusion: "TSKY", version 1, placement count, then one byte per placement
		char kname[MAX_QPATH];
		byte *kbuf = NULL;
		long klen;
		COM_StripExtension( bspName, kname, sizeof( kname ) );
		Q_strcat( kname, sizeof( kname ), ".tsky" );
		klen = ri.FS_ReadFile( kname, (void **)&kbuf );
		if ( klen >= 12 && kbuf && !memcmp( kbuf, "TSKY", 4 ) && ( (const uint32_t *)kbuf )[1] == 1
			&& ( (const uint32_t *)kbuf )[2] == numInstFile && (size_t)klen == 12 + (size_t)numInstFile ) {
			tw->skyOcc = (byte *)ri.Hunk_Alloc( numInstFile + 1, h_low );
			Com_Memcpy( tw->skyOcc, kbuf + 12, numInstFile );
			ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: sky occlusion for %u placements\n", kname, numInstFile );
		}
		if ( kbuf )
			ri.FS_FreeFile( kbuf );
	}
	TW_BuildCells( tw );
	{
		// optional interior visibility: "TPRT", version 1, count, six floats (box), then six floats per opening
		char pname[MAX_QPATH];
		byte *pbuf = NULL;
		long plen;
		COM_StripExtension( bspName, pname, sizeof( pname ) );
		Q_strcat( pname, sizeof( pname ), ".tportal" );
		plen = ri.FS_ReadFile( pname, (void **)&pbuf );
		if ( plen >= 36 && pbuf && !memcmp( pbuf, "TPRT", 4 ) && ( (const uint32_t *)pbuf )[1] == 1 ) {
			const uint32_t n = ( (const uint32_t *)pbuf )[2];
			if ( n <= 256 && (size_t)plen == 36 + (size_t)n * 24 ) {
				Com_Memcpy( tw->portalMins, pbuf + 12, 12 );
				Com_Memcpy( tw->portalMaxs, pbuf + 24, 12 );
				Com_Memcpy( tw->portals, pbuf + 36, n * 24 );
				tw->numPortals = (int)n;
				tw->hasPortal = qtrue;
				ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: interior box with %i openings\n", pname, tw->numPortals );
			}
		}
		if ( pbuf )
			ri.FS_FreeFile( pbuf );
	}
	{
		// optional local lights: "TLGT", version 1, count, then 8 floats per light
		char lname[MAX_QPATH];
		byte *lbuf = NULL;
		long llen;
		COM_StripExtension( bspName, lname, sizeof( lname ) );
		Q_strcat( lname, sizeof( lname ), ".tlights" );
		llen = ri.FS_ReadFile( lname, (void **)&lbuf );
		if ( llen >= 12 && lbuf ) {
			const uint32_t n = ( (const uint32_t *)lbuf )[2];
			if ( !memcmp( lbuf, "TLGT", 4 ) && ( (const uint32_t *)lbuf )[1] == 1 && n <= 4096 && (size_t)llen == 12 + (size_t)n * 32 ) {
				tw->lights = (float *)ri.Hunk_Alloc( (int)( n * 32 + 4 ), h_low );
				Com_Memcpy( tw->lights, lbuf + 12, n * 32 );
				tw->numLights = (int)n;
				ri.Printf( PRINT_ALL, "R_LoadTWorld: %s: %i local lights\n", lname, tw->numLights );
			}
		}
		if ( lbuf )
			ri.FS_FreeFile( lbuf );
	}
	R_LoadTWorldShadow( tw, bspName );
	R_LoadTWorldLampOcclusion( tw, bspName );
	R_LoadTWorldPBR( tw, bspName );
	R_LoadTWorldWoWFx( tw, bspName );
	if ( tw->terrAtlas ) {
		// WoW terrain materials: tile code 250, the atlas in the tile slot (TW_ReadWoWTerrain)
		for ( i = 0; i < tw->numTints; i++ )
			if ( tw->terrTable[i] ) {
				tw->tilePacks[i] = 1024.0f * 250.0f;
				tw->tileImages[i] = tw->terrAtlas;
			}
	}
	R_LoadTWorldLayers( tw, bspName );
	s_tworld = tw;
}

// the baked sky and bounce light at a point (source units), from the nearest height slot of its grid cell
static qboolean TW_GridLight( const tworld_t *tw, const vec3_t p, vec3_t out )
{
	const int cx0 = (int)floorf( ( p[0] - tw->mins[0] ) / TW_GI_CELL ), cy0 = (int)floorf( ( p[1] - tw->mins[1] ) / TW_GI_CELL );
	float best = 200.0f;		// further than this above or below: no value (a hall above buried terrain keeps the interior light)
	int ring, dx, dy, k, found = -1;

	if ( !tw->giGridZ )
		return qfalse;
	for ( ring = 0; ring < 2 && found < 0; ring++ ) {
		for ( dy = -ring; dy <= ring; dy++ ) {
			for ( dx = -ring; dx <= ring; dx++ ) {
				const int cx = cx0 + dx, cy = cy0 + dy;
				if ( cx < 0 || cy < 0 || cx >= tw->giGridW || cy >= tw->giGridH )
					continue;
				for ( k = 0; k < 4; k++ ) {
					const int e = ( cy * tw->giGridW + cx ) * 4 + k;
					float d;
					if ( tw->giGridZ[e] == TW_GI_EMPTY )
						continue;
					d = fabsf( ( tw->giGridZ[e] + 0.5f ) * TW_GI_SLOT - p[2] );
					if ( d < best ) {
						best = d; found = e;
					}
				}
			}
		}
	}
	if ( found < 0 )
		return qfalse;
	for ( k = 0; k < 3; k++ ) {
		const float v = tw->giGridRGB[found * 3 + k] * ( 1.0f / 255.0f );
		out[k] = v * v * 2.0f;
	}
	return qtrue;
}

/*
=================
R_TWorldEntityLight

Entity lighting on a map whose BSP has no light grid: use the cooked world's sun and ambient colour, so
players and other models are shaded like the geometry around them (same response curve in both shaders).
With a baked sun shadow map the sun part is scaled by how much of the entity sees the sun (five lookups
around its origin, so the change at a shadow edge is gradual).
=================
*/
qboolean R_TWorldEntityLight( trRefEntity_t *ent )
{
	float scale;

	if ( !s_tworld || !r_tworld || !r_tworld->integer )
		return qfalse;

	scale = 255.0f * tr.identityLight * r_tworldLight->value;
	VectorScale( s_tworld->ambientColor, scale, ent->ambientLight );
	VectorScale( s_tworld->sunColor, scale, ent->directedLight );
	VectorCopy( s_tworld->sunDir, ent->lightDir );
	if ( TW_WoWOn( s_tworld ) ) {
		TW_WoWTimeUpdate( s_tworld );
		// WoW lighting: the same light as the world around the model. A model has one ambient colour: a body is
		// mostly sides, so the hemisphere's mean over directions with the horizon weighted most (1/4 sky, 1/2 horizon,
		// 1/4 ground), scaled by the baked light around it where the map has a .tgi
		vec3_t a;
		float k = 1.0f;
		int c;
		for ( c = 0; c < 3; c++ )
			a[c] = 0.25f * s_tworld->wowAmbient[c] + 0.5f * s_tworld->wowHorizon[c] + 0.25f * s_tworld->wowGround[c];
		if ( s_tworld->wowGIRef > 0.0f && r_tworldWoWGI->value > 0.0f ) {
			vec3_t l;
			if ( TW_GridLight( s_tworld, ent->e.origin, l ) ) {
				// the grid holds upward vertices' light (facing factor 1.15)
				const float r = ( 0.2126f * l[0] + 0.7152f * l[1] + 0.0722f * l[2] ) / ( 1.15f * s_tworld->wowGIRef );
				k = 1.0f + Com_Clamp( 0.0f, 4.0f, r_tworldWoWGI->value ) * ( Com_Clamp( 0.25f, 1.5f, r ) - 1.0f );
			}
		}
		// WoW's ambient factor 0.7 .. 1.1 by N.L (0.9 facing away, tworld.frag) in the model shader's terms: 0.9 x the
		// ambient, and 0.2 x the ambient added to the directed light
		VectorScale( a, scale * k * 0.9f, ent->ambientLight );
		VectorScale( s_tworld->wowDirect, scale, ent->directedLight );
		VectorMA( ent->directedLight, scale * k * 0.2f, a, ent->directedLight );
		VectorCopy( s_tworld->wowSun, ent->lightDir );
	} else if ( r_tworldSourceLight->integer && s_tworld->giInst ) {
		// source light: the ambient part from the baked light around the model. The ambient colour stands for
		// open shade on the ground, which the bake gives 0.199 (green) in source units: 0.74 * light ^ ( 1 / 2.2 ).
		vec3_t l;
		const float *o = ent->e.origin, *mn = s_tworld->portalMins, *mx = s_tworld->portalMaxs;
		// not inside (or in a doorway of) the interior: its floors stand above buried, unlit ground
		const qboolean interior = (qboolean)( s_tworld->hasPortal && o[0] > mn[0] - 200.0f && o[1] > mn[1] - 200.0f && o[2] > mn[2] - 200.0f
			&& o[0] < mx[0] + 200.0f && o[1] < mx[1] + 200.0f && o[2] < mx[2] + 200.0f );
		if ( !interior && TW_GridLight( s_tworld, ent->e.origin, l ) ) {
			ent->ambientLight[0] = 0.74f * powf( l[0], 1.0f / 2.2f ) * scale;
			ent->ambientLight[1] = 0.74f * powf( l[1], 1.0f / 2.2f ) * scale;
			ent->ambientLight[2] = 0.74f * powf( l[2], 1.0f / 2.2f ) * scale;
		}
	}

	if ( s_tworld->shadowImage && r_tworldShadows->value > 0.0f ) {
		static const float ofs[5][3] = { { 0, 0, 24 }, { 20, 0, 8 }, { -20, 0, 8 }, { 0, 20, 40 }, { 0, -20, 40 } };
		const float strength = ( r_tworldShadows->value > 1.0f ) ? 1.0f : r_tworldShadows->value;
		float vis = 0.0f;
		vec3_t p;
		int i;
		for ( i = 0; i < 5; i++ ) {
			VectorAdd( ent->e.origin, ofs[i], p );
			vis += TW_SunVisibility( s_tworld, p );
		}
		VectorScale( ent->directedLight, 1.0f - strength * ( 1.0f - vis * 0.2f ), ent->directedLight );
	}
	return qtrue;
}

/*
=================
R_AddTWorldSurface

Front end: one draw surface for the whole cooked world, and its bounds added
to the visible bounds so the far plane covers it.
=================
*/
void R_AddTWorldSurface( void )
{
	if ( !s_tworld || !r_tworld || !r_tworld->integer )
		return;

	AddPointToBounds( s_tworld->mins, tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
	AddPointToBounds( s_tworld->maxs, tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );

	R_AddDrawSurf( &s_tworld->surfaceType, tr.defaultShader, 0, 0 );

	if ( s_tworld->blendSortShader )
		R_AddDrawSurf( &s_tworld->blendSurfaceType, s_tworld->blendSortShader, 0, 0 );
}

/*
=================
RB_TWorldInstanced

Instanced path: cull and pick detail levels as usual, then group the visible
placements by (mesh level, material) range, write one 64-byte record per
placement into the per-frame buffer and issue one instanced draw per group.
Returns qfalse only when the path is not available.
=================
*/
typedef struct {
	float	row0[4], row1[4], row2[4];
	float	tint[4];
	float	params[4];		// x: detail repeats per unit of UV
	float	lamps[4];		// lamps that reach the placement: two indices + 1 per value (a + 4096 * b), 0 = none
	float	gi[4];			// baked sky and bounce light of the placement per unit of the facing factor; a = 1: valid
} twInstData_t;				// 112 bytes (vk_pipelines.cpp: the instance binding's stride)

// r_tworldThreadsCheck: the threaded results compared with the one-thread path every frame (a debug aid; the scratch
// buffers exist only while it is on)
static struct {
	int				*inst, *mesh;
	byte			*lod;
	int				capInst;
	twInstData_t	*data;
	int				capData;
	int				cullViews, cullBad, fillPasses, fillBad;
} s_twCheck;

static qboolean TW_CheckAlloc( const int numInst, const int numRecords ) {
	if ( numInst > s_twCheck.capInst ) {
		if ( s_twCheck.inst ) {
			Z_Free( s_twCheck.inst ); Z_Free( s_twCheck.mesh ); Z_Free( s_twCheck.lod );
		}
		s_twCheck.inst = (int *)Z_Malloc( sizeof( int ) * numInst, TAG_GENERAL, qfalse );
		s_twCheck.mesh = (int *)Z_Malloc( sizeof( int ) * numInst, TAG_GENERAL, qfalse );
		s_twCheck.lod = (byte *)Z_Malloc( numInst, TAG_GENERAL, qfalse );
		s_twCheck.capInst = numInst;
	}
	if ( numRecords > s_twCheck.capData ) {
		if ( s_twCheck.data )
			Z_Free( s_twCheck.data );
		s_twCheck.capData = numRecords + numRecords / 2;
		s_twCheck.data = (twInstData_t *)Z_Malloc( sizeof( twInstData_t ) * s_twCheck.capData, TAG_GENERAL, qfalse );
	}
	return qtrue;
}

static void TW_CheckFree( void ) {
	if ( s_twCheck.inst ) {
		Z_Free( s_twCheck.inst ); Z_Free( s_twCheck.mesh ); Z_Free( s_twCheck.lod );
	}
	if ( s_twCheck.data )
		Z_Free( s_twCheck.data );
	Com_Memset( &s_twCheck, 0, sizeof( s_twCheck ) );
}

// one placement's record for one material range of the instanced path
static inline void TW_WriteInstRecord( const tworld_t *tw, twInstData_t *out, const int instIndex, const tworldMesh_t *mesh, const tworldSub_t *sub, const float *m, const qboolean usePbr, const int lod )
{
	out->row0[0] = m[0]; out->row0[1] = m[4]; out->row0[2] = m[8];  out->row0[3] = m[12];
	out->row1[0] = m[1]; out->row1[1] = m[5]; out->row1[2] = m[9];  out->row1[3] = m[13];
	out->row2[0] = m[2]; out->row2[1] = m[6]; out->row2[2] = m[10]; out->row2[3] = m[14];
	VectorCopy( tw->tints[sub->tintIndex], out->tint );
	out->tint[3] = tw->alphas[sub->tintIndex];
	out->params[0] = tw->details[sub->tintIndex];
	out->params[1] = sub->texNoScale + ( ( s_twLayered && tw->layerOf && tw->layerOf[sub->tintIndex] ) ? 1024.0f * 253.0f : tw->tilePacks[sub->tintIndex] );
	if ( tw->instLamps ) {
		const float *il = tw->instLamps[instIndex];
		out->lamps[0] = il[0]; out->lamps[1] = il[1]; out->lamps[2] = il[2]; out->lamps[3] = il[3];
	} else if ( s_twWoW && tw->wowIntAmb ) {
		// WoW lighting: the WMO's interior ambient colour (tworld.frag; the lamp lists are not used on these maps)
		const float *ia = tw->wowIntAmb + ( mesh - tw->meshes ) * 3;
		out->lamps[0] = ia[0] * tr.identityLight; out->lamps[1] = ia[1] * tr.identityLight; out->lamps[2] = ia[2] * tr.identityLight; out->lamps[3] = 0.0f;
	} else {
		out->lamps[0] = out->lamps[1] = out->lamps[2] = out->lamps[3] = 0.0f;
	}
	// a WoW effect (tile code 251, R_LoadTWorldWoWFx): its textures' scroll in place of the lamps (tworld.vert)
	if ( tw->fxScroll && ( (int)tw->tilePacks[sub->tintIndex] >> 10 ) == 251 ) {
		const float *sc = tw->fxScroll + sub->tintIndex * 4;
		out->lamps[0] = sc[0]; out->lamps[1] = sc[1]; out->lamps[2] = sc[2]; out->lamps[3] = sc[3];
	}
	if ( tw->giXBase && tw->giXBase[instIndex] >= 0 && tw->giInst && tw->giInst[instIndex * 4 + 3] ) {
		// its own light per vertex: the first sample's number in two exact parts, a = 2
		out->gi[0] = (float)( tw->giXBase[instIndex] & 4095 ); out->gi[1] = (float)( tw->giXBase[instIndex] >> 12 );
		out->gi[2] = (float)sub->vertexBase;		// gl_VertexIndex includes the shared buffer's offset: the shader subtracts it
		out->gi[3] = 2.0f;
	} else if ( tw->giInst && tw->giInst[instIndex * 4 + 3] ) {
		const byte *g = tw->giInst + instIndex * 4;
		out->gi[0] = g[0] * g[0] * ( 2.0f / 65025.0f ); out->gi[1] = g[1] * g[1] * ( 2.0f / 65025.0f ); out->gi[2] = g[2] * g[2] * ( 2.0f / 65025.0f );
		out->gi[3] = 1.0f;
	} else {
		out->gi[0] = out->gi[1] = out->gi[2] = out->gi[3] = 0.0f;
	}
	// a material that takes no light (wowUnlit) says so by a = -1 (tworld.vert)
	if ( tw->wowUnlit && tw->wowUnlit[sub->tintIndex] > ( s_twWoW ? 0 : 1 ) ) {
		out->gi[0] = out->gi[1] = out->gi[2] = 0.0f;
		out->gi[3] = -1.0f;
	}
	// animation type, plus the placement's sky occlusion in the fraction (0 .. 0.98)
	out->params[2] = (float)tw->anims[sub->tintIndex] + ( tw->skyOcc ? tw->skyOcc[instIndex] * ( 0.98f / 255.0f ) : 0.0f );
	// material flags 16 (leaves let light through), 32 (the source reads the normal map as sRGB) and 64 (clear
	// glass) ride on the animation type, so swaying vegetation, whose fourth value is its base height, has them too
	if ( tw->pbrPacks )
		out->params[2] += (float)( (int)( tw->pbrPacks[sub->tintIndex] * ( 1.0f / 65536.0f ) ) & 112 );
	if ( tw->anims[sub->tintIndex] == 0 || tw->anims[sub->tintIndex] >= 6 ) {
		// physically based path: packed material values; a normal map takes the second texture slot
		out->params[3] = tw->pbrPacks[sub->tintIndex];
		if ( usePbr && out->params[0] <= 0.0f && tw->pbrImages[sub->tintIndex] && ( (int)tw->tilePacks[sub->tintIndex] >> 10 ) != 254 )
			out->params[0] = -tw->pbrScales[sub->tintIndex];
	}
	else if ( tw->anims[sub->tintIndex] == 4 )
		out->params[3] = sub->shader->stages[1] ? 1.0f : 0.0f;		// foam: a second noise texture is present
	else if ( tw->anims[sub->tintIndex] == 3 ) {
		// cloth: the top of its cloth, plus 4096 * ( 1 + length down to the still part holding it ) when one does
		const float top = mesh->clothTop;
		float n = 0.0f;
		if ( mesh->clothPin > -1e8f && top < 2000.0f && top > -2000.0f )
			n = 1.0f + floorf( top - mesh->clothPin + 0.5f );
		out->params[3] = top + 4096.0f * n;
	}
	else
		out->params[3] = mesh->zmin;
	if ( lod > s_twShadowFineLod )
		out->params[2] += 128.0f;		// flag 128: coarse mesh, sun shadow from the main map only (tworld.frag)
	if ( s_twLodDebug && lod > 0 ) {
		// debug view: detail level 1 green, level 2 red
		out->tint[0] = ( lod == 1 ) ? 0.3f : 1.0f;
		out->tint[1] = ( lod == 1 ) ? 1.0f : 0.25f;
		out->tint[2] = 0.25f;
	}
}

// the instance-data job: visible placements job * chunk .. (job + 1) * chunk - 1, written at the cursors counted for this job
typedef struct {
	const tworld_t	*tw;
	twInstData_t	*data;
	int				pass, numVis, chunk, stride;
	qboolean		usePbr;
} twFillCtx_t;

static void TW_FillJob( void *ctx, int job )
{
	const twFillCtx_t	*c = (const twFillCtx_t *)ctx;
	const tworld_t		*tw = c->tw;
	int					*cursor = tw->fillCount + job * c->stride;
	const int			end = ( job + 1 ) * c->chunk < c->numVis ? ( job + 1 ) * c->chunk : c->numVis;
	int					i, j;

	for ( i = job * c->chunk; i < end; i++ ) {
		const tworldInst_t *inst = &tw->instances[tw->visInst[i]];
		const tworldMesh_t *mesh = &tw->meshes[inst->mesh];
		const int lod = tw->visLod[i];
		for ( j = 0; j < mesh->lodNumSubs[lod]; j++ ) {
			const int s = mesh->lodFirstSub[lod] + j;
			const tworldSub_t *sub = &tw->subs[s];
			if ( sub->pass != c->pass || !sub->surf.numIndexes )
				continue;
			TW_WriteInstRecord( tw, &c->data[cursor[s]++], tw->visInst[i], mesh, sub, inst->matrix, c->usePbr, lod );
		}
	}
}

// the view tests of one view (pass 0), shared by every culling job
typedef struct {
	tworld_t		*tw;
	const cplane_t	*frustum;
	const float		*viewOrg;
	const float		**act;		// openings that count for this view
	int				numAct;
	qboolean		cull, inside;
	float			cullSize, kCull, kLod1, kLod2, lodMinDist;
	float			hystUp, hystDown;	// LOD hysteresis: 1 + h and 1 - h (both 1 when off)
	qboolean		writeState;			// the player's view: remember each decision in lodState
} twCullCtx_t;

/*
Tests the placements of cells cellFirst .. cellEnd - 1 against the view and writes the ones that pass, with their
detail level and distance bucket, to sortInst / sortMesh / sortLod / visKey from index outBase on (the first record
index of those cells, so jobs never overlap). Returns how many it wrote; *smallOut counts the ones too small to draw, *switchOut the ones whose decision changed.

LOD hysteresis (r_tworldLodHysteresis h > 0): every switch distance T (between two detail levels, or between drawn and
too small) becomes a band. A placement on the finer side (or drawn) moves to the coarser side (or out) only beyond
T * (1 + h); one on the coarser side comes back only nearer than T * (1 - h). So a placement near a switch distance no
longer flips back and forth with small camera moves, and turning away and back keeps its level. The decision is
remembered per placement (lodState) by the player's view only; mirrors and portals read it. A cell is written by one
job only, so the jobs never write the same placement.
*/
static int TW_CullCells( const twCullCtx_t *c, const int cellFirst, const int cellEnd, const int outBase, int *smallOut, int *switchOut )
{
	tworld_t		*tw = c->tw;
	const cplane_t	*frustum = c->frustum;
	const float		*viewOrg = c->viewOrg;
	const float		**act = c->act;
	const int		numAct = c->numAct;
	const qboolean	cull = c->cull, inside = c->inside;
	const float		cullSize = c->cullSize, kCull = c->kCull, kLod1 = c->kLod1, kLod2 = c->kLod2, lodMinDist = c->lodMinDist;
	const float		hUp = c->hystUp, hDown = c->hystDown;
	const float		hUp2 = hUp * hUp, hDown2 = hDown * hDown;
	const qboolean	hyst = (qboolean)( hUp > 1.0f );
	const float		cellCullSize = hyst ? cullSize / hUp : cullSize;	// a drawn placement stays until T * (1 + h)
	byte			*state = tw->lodState;
	const qboolean	writeState = c->writeState;
	int				ci, k, p, n = 0, nSmall = 0, nSwitch = 0;

	for ( ci = cellFirst; ci < cellEnd; ci++ ) {
		const twCell_t *cell = &tw->cells[ci];
		const twCullRec_t *rec = &tw->cullRecs[cell->first];
		qboolean testEach = cull;			// qfalse when the whole cell lies inside the view
		if ( cull ) {
			vec3_t cd;
			float cdist;
			float minSide = 1e30f;
			for ( p = 0; p < 4; p++ ) {
				const float side = DotProduct( cell->center, frustum[p].normal ) - frustum[p].dist;
				if ( side < -cell->radius )
					break;
				if ( side < minSide )
					minSide = side;
			}
			if ( p < 4 )
				continue;
			if ( minSide > cell->radius )
				testEach = qfalse;
			// too far for even the largest placement of the cell to pass the size test
			VectorSubtract( cell->center, viewOrg, cd );
			cdist = VectorLength( cd ) - cell->radius;
			if ( cdist > 1.0f && cell->maxInstRadius < cellCullSize * cdist ) {
				nSmall += cell->count;
				continue;
			}
		}
		if ( inside && cell->maxInstRadius < 1500.0f ) {
			// a whole cell outside the interior that cannot be seen through any opening
			const float m = cell->radius + 150.0f;
			if ( cell->center[0] < tw->portalMins[0] - m || cell->center[0] > tw->portalMaxs[0] + m
				|| cell->center[1] < tw->portalMins[1] - m || cell->center[1] > tw->portalMaxs[1] + m ) {
				vec3_t cd2;
				int pi;
				VectorSubtract( cell->center, viewOrg, cd2 );
				for ( pi = 0; pi < numAct; pi++ ) {
					const float *po = act[pi];
					const int ax = ( po[0] > 0.5f ) ? 1 : 0, ox = 1 - ax;
					float tt, grow;
					if ( fabsf( cd2[ax] ) < 1e-3f )
						break;				// cannot tell: keep the cell
					tt = ( po[1] - viewOrg[ax] ) / cd2[ax];
					if ( tt <= 0.0f )
						continue;
					if ( tt > 1.0f )
						tt = 1.0f;
					grow = cell->radius * tt + 16.0f;
					if ( fabsf( viewOrg[ox] + cd2[ox] * tt - po[2] ) < po[4] + grow )
						break;
				}
				if ( pi == numAct ) {
					nSmall += cell->count;
					continue;
				}
			}
		}
		for ( k = 0; k < cell->count; k++, rec++ ) {
			vec3_t	d;
			float	d2, t;
			int		lod = 0;

			if ( testEach ) {
				for ( p = 0; p < 4; p++ ) {
					if ( DotProduct( rec->center, frustum[p].normal ) - frustum[p].dist < -rec->radius )
						break;
				}
				if ( p < 4 )
					continue;
			}
			VectorSubtract( rec->center, viewOrg, d );
			// (placements that are themselves enclosed belong to the interior wherever they stand)
			if ( inside && rec->radius < 1500.0f && !( tw->skyOcc && tw->skyOcc[rec->inst] >= 120 ) ) {
				const float m = rec->radius + 150.0f;
				if ( rec->center[0] < tw->portalMins[0] - m || rec->center[0] > tw->portalMaxs[0] + m
					|| rec->center[1] < tw->portalMins[1] - m || rec->center[1] > tw->portalMaxs[1] + m
					|| rec->center[2] < tw->portalMins[2] - m || rec->center[2] > tw->portalMaxs[2] + m ) {
					// outside the interior: visible only through an opening. The line from the eye to the placement
					// must cross the opening's plane inside its rectangle, grown by the placement's radius.
					int pi;
					for ( pi = 0; pi < numAct; pi++ ) {
						const float *po = act[pi];
						const int ax = ( po[0] > 0.5f ) ? 1 : 0, ox = 1 - ax;
						const float den = d[ax];
						float tt, hx, hz, grow;
						if ( fabsf( den ) < 1e-3f )
							continue;
						tt = ( po[1] - viewOrg[ax] ) / den;
						if ( tt <= 0.0f || tt > 1.0f )
							continue;
						grow = rec->radius * tt + 16.0f;
						hx = viewOrg[ox] + d[ox] * tt - po[2];
						hz = viewOrg[2] + d[2] * tt - po[3];
						if ( fabsf( hx ) < po[4] + grow && fabsf( hz ) < po[5] + grow )
							break;
					}
					if ( pi == numAct ) {
						nSmall++;
						continue;
					}
				}
			}
			d2 = DotProduct( d, d );
			t = rec->radius + 1.0f;
			if ( d2 > t * t ) {
				// hysteresis: the squared-distance factor of each switch, from the last decision (1 without one)
				const int prev = hyst ? state[rec->inst] : TW_STATE_UNKNOWN;
				const int prevLevel = ( prev == TW_STATE_SMALL ) ? 3 : prev;	// too small counts as coarser than every level
				float f;
				t = rec->radius * kCull;
				f = ( prev == TW_STATE_UNKNOWN ) ? 1.0f : ( prev == TW_STATE_SMALL ? hDown2 : hUp2 );
				if ( kCull > 0.0f && d2 > t * t * f ) {
					nSmall++;
					if ( writeState && state[rec->inst] != TW_STATE_SMALL ) {
						if ( state[rec->inst] != TW_STATE_UNKNOWN )
							nSwitch++;
						state[rec->inst] = TW_STATE_SMALL;
					}
					continue;
				}
				// solid meshes: no reduced level nearer than lodMinDist (the second one not nearer than 3 x that). A short
				// balustrade piece has the same balusters as a long one and must not lose them five times sooner.
				t = rec->radius * kLod2;
				if ( rec->pad && t < lodMinDist * 3.0f )
					t = lodMinDist * 3.0f;
				f = ( prev == TW_STATE_UNKNOWN ) ? 1.0f : ( prevLevel >= 2 ? hDown2 : hUp2 );
				if ( rec->numLods > 2 && d2 > t * t * f )
					lod = 2;
				else {
					t = rec->radius * kLod1;
					if ( rec->pad && t < lodMinDist )
						t = lodMinDist;
					f = ( prev == TW_STATE_UNKNOWN ) ? 1.0f : ( prevLevel >= 1 ? hDown2 : hUp2 );
					if ( rec->numLods > 1 && d2 > t * t * f )
						lod = 1;
				}
			}
			if ( writeState && state[rec->inst] != (byte)lod ) {
				if ( state[rec->inst] != TW_STATE_UNKNOWN )
					nSwitch++;
				state[rec->inst] = (byte)lod;
			}
			{
				const int at = outBase + n;
				// bucket = exponent of the squared distance to the placement's near side, two buckets per doubling
				float nearD = sqrtf( d2 ) - rec->radius;
				uint32_t bits;
				int b;
				tw->sortInst[at] = rec->inst;
				tw->sortMesh[at] = rec->mesh;
				tw->sortLod[at] = (byte)lod;
				if ( nearD < 1.0f ) nearD = 1.0f;
				Com_Memcpy( &bits, &nearD, 4 );
				b = (int)( bits >> 22 ) - ( 127 << 1 );
				tw->visKey[at] = (uint32_t)( b < 0 ? 0 : ( b > 63 ? 63 : b ) );
			}
			n++;
		}
	}
	*smallOut = nSmall;
	*switchOut = nSwitch;
	return n;
}

static void TW_CullJob( void *ctx, int job )
{
	const twCullCtx_t *c = (const twCullCtx_t *)ctx;
	tworld_t *tw = c->tw;
	tw->cullJobCount[job] = TW_CullCells( c, tw->cullJobFirst[job], tw->cullJobFirst[job + 1], tw->cullJobBase[job], &tw->cullJobSmall[job], &tw->cullJobSwitch[job] );
}

static qboolean RB_TWorldInstanced( tworld_t *tw, const int pass )
{
	const cplane_t	*frustum = backEnd.viewParms.frustum;
	const qboolean	cull = (qboolean)( !r_nocull->integer );
	const float		cullSize = r_tworldCullSize->value;
	const float		lodSize1 = r_tworldLodSize1->value;
	const float		lodSize2 = r_tworldLodSize2->value;
	const float		light = r_tworldLight->value;
	const float		*viewOrg = backEnd.viewParms.ori.origin;
	const int		mirror = ( backEnd.viewParms.portalView == PV_MIRROR ) ? 1 : 0;
	int				i, j, p, ci, k, numVis = 0, total = 0, run = 0, draws = 0, indexes = 0, numDrawList = 0;
	uint32_t		bufOffset, uboOffset, mainOffset = ~0U;
	const qboolean	usePbr = (qboolean)( r_tworldPBR->integer != 0 );
	twInstData_t	*data;
	vkUniformEntity_t u = {};

	if ( vk.geometry_buffer_size_new )
		return qtrue;		// the per-frame buffer is being replaced; nothing can be drawn from it this frame

	if ( pass == 0 ) {
		tw->c_instances = tw->c_draws = tw->c_indexes = tw->c_small = tw->c_uboFail = 0;
		tw->c_lod[0] = tw->c_lod[1] = tw->c_lod[2] = 0;
	}

	const double tA = TW_Now();
	Com_Memset( tw->batchCount, 0, sizeof( int ) * tw->numSubs );

	if ( pass == 0 ) {
		// view tests, once per view. size = radius / ( distance - radius ) < limit  <=>  distance > radius * ( 1 + limit ) / limit
		const float kCull = ( cullSize > 0.0f ) ? ( 1.0f + cullSize ) / cullSize : 0.0f;
		const float kLod1 = ( lodSize1 > 0.0f ) ? ( 1.0f + lodSize1 ) / lodSize1 : 1e30f;
		const float kLod2 = ( lodSize2 > 0.0f ) ? ( 1.0f + lodSize2 ) / lodSize2 : 1e30f;
		int nAll = 0;
		// openings that count for this view: doors always, windows while they are near (the nearest 24)
		const float	*act[40];
		int		numAct = 0;
		// camera inside the interior box (not for mirror or portal views)
		const qboolean inside = (qboolean)( tw->hasPortal && r_tworldPortal->integer && backEnd.viewParms.portalView == PV_NONE
			&& viewOrg[0] > tw->portalMins[0] && viewOrg[0] < tw->portalMaxs[0] && viewOrg[1] > tw->portalMins[1] && viewOrg[1] < tw->portalMaxs[1]
			&& viewOrg[2] > tw->portalMins[2] && viewOrg[2] < tw->portalMaxs[2] );
		if ( inside ) {
			float	wd[24];
			int		wi[24], nw = 0, q, q2;
			for ( q = 0; q < tw->numPortals; q++ ) {
				const float *po = tw->portals[q];
				const int ax = ( po[0] > 0.5f ) ? 1 : 0, ox = 1 - ax;
				float dx, dy, dz, dd;
				if ( po[5] > 150.0f ) {
					if ( numAct < 16 )
						act[numAct++] = po;
					continue;
				}
				dx = po[1] - viewOrg[ax]; dy = po[2] - viewOrg[ox]; dz = po[3] - viewOrg[2];
				dd = dx * dx + dy * dy + dz * dz;
				if ( dd > 3000.0f * 3000.0f )
					continue;
				// keep the 24 nearest
				for ( q2 = nw; q2 > 0 && wd[q2 - 1] > dd; q2-- ) {
					if ( q2 < 24 ) { wd[q2] = wd[q2 - 1]; wi[q2] = wi[q2 - 1]; }
				}
				if ( q2 < 24 ) {
					wd[q2] = dd; wi[q2] = q;
					if ( nw < 24 ) nw++;
				}
			}
			for ( q = 0; q < nw; q++ )
				act[numAct++] = tw->portals[wi[q]];
		}
		{
			// the view tests: on the worker threads in jobs of whole cells (r_tworldThreads), or in one run here
			twCullCtx_t	cc;
			int			numJobs = 1, jb, b;
			int			cnt[65];
			cc.tw = tw; cc.frustum = frustum; cc.viewOrg = viewOrg; cc.act = act; cc.numAct = numAct;
			cc.cull = cull; cc.inside = inside; cc.cullSize = cullSize; cc.kCull = kCull; cc.kLod1 = kLod1; cc.kLod2 = kLod2; cc.lodMinDist = r_tworldLodMinDist->value;
			{
				const float h = Com_Clamp( 0.0f, 0.5f, r_tworldLodHysteresis->value );
				cc.hystUp = 1.0f + h; cc.hystDown = 1.0f - h;
			}
			cc.writeState = (qboolean)( backEnd.viewParms.portalView == PV_NONE && !( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) );
			TW_PoolSize( r_tworldThreads->integer );
			if ( s_twPool.numThreads && tw->numCullJobs > 1 ) {
				numJobs = tw->numCullJobs;
				TW_PoolRun( TW_CullJob, &cc, numJobs );
			} else {
				tw->cullJobBase[0] = 0;
				tw->cullJobCount[0] = TW_CullCells( &cc, 0, tw->numCells, 0, &tw->cullJobSmall[0], &tw->cullJobSwitch[0] );
			}
			// counting sort, nearest first, over the jobs' results in job order (the order of the cells)
			Com_Memset( cnt, 0, sizeof( cnt ) );
			for ( jb = 0; jb < numJobs; jb++ ) {
				const int base = tw->cullJobBase[jb], end = base + tw->cullJobCount[jb];
				for ( k = base; k < end; k++ )
					cnt[tw->visKey[k] + 1]++;
				nAll += tw->cullJobCount[jb];
				tw->c_small += tw->cullJobSmall[jb];
				if ( cc.writeState )
					tw->c_lodSwitch += tw->cullJobSwitch[jb];
			}
			for ( b = 1; b < 65; b++ )
				cnt[b] += cnt[b - 1];
			for ( jb = 0; jb < numJobs; jb++ ) {
				const int base = tw->cullJobBase[jb], end = base + tw->cullJobCount[jb];
				for ( k = base; k < end; k++ ) {
					const int at = cnt[tw->visKey[k]]++;
					tw->visAllInst[at] = tw->sortInst[k];
					tw->visAllMesh[at] = tw->sortMesh[k];
					tw->visAllLod[at] = tw->sortLod[k];
				}
			}
			if ( numJobs > 1 && r_tworldThreadsCheck->integer && TW_CheckAlloc( tw->numInstances + 1, 0 ) ) {
				// debug: the same view tests in one run, compared with the jobs' result (placements, order, levels)
				// (the hysteresis decisions are stable: a second run over the state the jobs just wrote decides the same)
				int sm = 0, sw = 0, nRef, bad = 0;
				twCullCtx_t ccRef = cc;
				ccRef.writeState = qfalse;
				nRef = TW_CullCells( &ccRef, 0, tw->numCells, 0, &sm, &sw );
				Com_Memset( cnt, 0, sizeof( cnt ) );
				for ( k = 0; k < nRef; k++ )
					cnt[tw->visKey[k] + 1]++;
				for ( b = 1; b < 65; b++ )
					cnt[b] += cnt[b - 1];
				for ( k = 0; k < nRef; k++ ) {
					const int at = cnt[tw->visKey[k]]++;
					s_twCheck.inst[at] = tw->sortInst[k];
					s_twCheck.mesh[at] = tw->sortMesh[k];
					s_twCheck.lod[at] = tw->sortLod[k];
				}
				if ( nRef != nAll || sm != tw->c_small ) {
					bad = 1;
				} else {
					for ( k = 0; k < nAll && !bad; k++ )
						bad = ( s_twCheck.inst[k] != tw->visAllInst[k] || s_twCheck.mesh[k] != tw->visAllMesh[k] || s_twCheck.lod[k] != tw->visAllLod[k] );
				}
				s_twCheck.cullViews++;
				s_twCheck.cullBad += bad;
			}
		}
		tw->numVisAll = nAll;
	}

	// the instance data written in jobs on the worker threads (r_tworldThreads): the visible placements split into runs
	// of fillChunk; each job writes its run's records at positions counted here, exactly where the one-thread loop
	// below would put them
	const int		fillStride = tw->numSubs + 1;
	const int		fillJobs = ( s_twPool.numThreads && tw->fillCount && tw->numVisAll >= 2048 )
							? ( ( s_twPool.numThreads + 1 ) * 2 < TW_FILL_JOBS ? ( s_twPool.numThreads + 1 ) * 2 : TW_FILL_JOBS ) : 0;
	const int		fillChunk = fillJobs ? ( tw->numVisAll + fillJobs - 1 ) / fillJobs : 0;

	// this pass: the placements whose mesh has something to draw in it
	for ( k = 0; k < tw->numVisAll; k++ ) {
		const int i = tw->visAllInst[k];
		const int lod = tw->visAllLod[k];
		const tworldMesh_t *mesh = &tw->meshes[tw->visAllMesh[k]];

		if ( !( mesh->lodPassMask[lod] & ( 1 << pass ) ) )
			continue;

		int *fillRow = fillJobs ? tw->fillCount + ( numVis / fillChunk ) * fillStride : NULL;
		tw->visInst[numVis] = i;
		tw->visLod[numVis] = (byte)lod;
		numVis++;

		for ( j = 0; j < mesh->lodNumSubs[lod]; j++ ) {
			const int s = mesh->lodFirstSub[lod] + j;
			if ( tw->subs[s].pass == pass && tw->subs[s].surf.numIndexes ) {
				if ( tw->batchCount[s]++ == 0 ) {
					tw->drawList[numDrawList++] = s;		// first seen = nearest
					if ( fillJobs ) {
						int fj;
						for ( fj = 0; fj < fillJobs; fj++ )
							tw->fillCount[fj * fillStride + s] = 0;
					}
				}
				if ( fillRow )
					fillRow[s]++;
				total++;
			}
		}

		if ( pass == 0 ) {
			tw->c_instances++;
			tw->c_lod[lod]++;
		}
	}

	const double tB = TW_Now();
	s_twTime[0] += tB - tA;
	if ( !total )
		return qtrue;

	data = (twInstData_t *)vk_reserve_uniform( (size_t)total * sizeof( twInstData_t ), &bufOffset );
	// WoW lighting (maps/<name>.twlight): its sky-facing ambient, direct colour and sun take the places of the
	// header's; the display values are what the viewer shows, so they carry the overbright scale's inverse
	const qboolean wow = TW_WoWOn( tw );
	s_twWoW = wow ? 1 : 0;
	if ( wow )
		TW_WoWTimeUpdate( tw );
	if ( wow ) {
		VectorScale( tw->wowAmbient, light * tr.identityLight, u.ambientLight );
		VectorScale( tw->wowDirect, light * tr.identityLight, u.directedLight );
		VectorCopy( tw->wowSun, u.localLightOrigin );
	} else {
		VectorScale( tw->ambientColor, light, u.ambientLight );
		VectorScale( tw->sunColor, light, u.directedLight );
		VectorCopy( tw->sunDir, u.localLightOrigin );
	}
	u.ambientLight[3] = (float)backEnd.refdef.floatTime;		// animation time
	// light scale for pre-compressed textures, the same curve R_LightScaleTexture bakes into uncompressed ones
	u.localViewOrigin[0] = r_intensity->value;
	if ( !glConfig.deviceSupportsGamma && !vk.fboActive ) {
		u.localViewOrigin[1] = 1.0f / r_gamma->value;
		u.localViewOrigin[2] = (float)( 1 << tr.overbrightBits );
	} else {
		u.localViewOrigin[1] = 1.0f;
		u.localViewOrigin[2] = 1.0f;
	}
	if ( tw->shadowImage && r_tworldShadows->value > 0.0f ) {
		Com_Memcpy( u.modelMatrix, tw->shadowRow, sizeof( tw->shadowRow ) );
		u.modelMatrix[12] = r_tworldShadowOffset->value * tw->shadowTexel;
		u.modelMatrix[13] = r_tworldShadowBias->value * tw->shadowTexel / tw->shadowRange;
		u.modelMatrix[14] = r_tworldShadows->value;		// above 1: debug views, see tworld.frag
	}
	// where the sun map ends and the lamp rows begin (0 = no lamp rows: the sun lookup uses the whole texture)
	u.modelMatrix[15] = (float)tw->lampSunHeight;
	// directedLight.a = 1: the finer shadow map is on (its rectangle is in the main block, see below)
	u.directedLight[3] = ( tw->shadow2Image && r_tworldShadowDetail->integer && ( tw->instLamps || !tw->numLights ) && tw->shadowImage && r_tworldShadows->value > 0.0f ) ? 1.0f : 0.0f;
	uboOffset = data ? vk_append_uniform( &u, sizeof( u ), vk.uniform_entity_item_size ) : ~0U;
	{
		// the pass's own block in the main uniform slot: camera and sky, for water reflections
		vkUniform_t m = {};
		float *f = (float *)&m;
		int u2on = 0;
		VectorCopy( viewOrg, f );					f[3] = tw->metresPerUnit;
		VectorCopy( tw->skyZenith, f + 4 );			f[7] = r_tworldWaterBump->value;
		VectorCopy( tw->skyHorizon, f + 8 );
		// spare.x: sign = physically based path on / off, magnitude - 1 = the fog box half size in metres (0 = none)
		f[12] = ( usePbr ? 1.0f : -1.0f ) * ( 1.0f + ( r_tworldHazeBox->integer ? tw->fogBoxHalfM : 0.0f ) );
		f[13] = r_tworldFoliageLight->value;
		f[14] = ( r_tworldHaze->value > 1.0f && !wow ) ? 0.693147f / r_tworldHaze->value : 0.0f;		// WoW: its own fog below
		if ( wow )
			f[14] = -1.0f - Com_Clamp( 0.0f, 1.0f, r_tworldWoWTerrainAO->value );		// (no haze in WoW mode) spare.z < 0: -1 - the WoW terrain's occlusion share
		f[35] = Com_Clamp( 0.0f, 1.0f, r_tworldIndoor->value );
		f[43] = Com_Clamp( 0.0f, 1.0f, r_tworldAO->value );
		if ( wow ) {
			// WoW lighting, in slots that only the source light and the four-nearest-lamps path use (both off here; the
			// shader's lamp loop is off with it): lightColor[3].a = -1 (on), lightPos[2] horizon ambient + fog start,
			// lightPos[3] ground ambient + fog end (game units; end 0 = no fog), lightColor[0].rgb fog colour,
			// lightColor[3].rgb the .tgi light of open sky (0 = none), lightPos[1].z the .tgi strength, lightPos[0].w the
			// overbright scale's inverse (for unlit materials)
			const float s = light * tr.identityLight;
			const float ref = ( r_tworldWoWGIRef->value > 0.0f ) ? r_tworldWoWGIRef->value / tw->wowGIRef : 1.0f;
			f[47] = -1.0f;
			VectorScale( tw->wowHorizon, s, f + 24 );	f[27] = tw->wowFogStart;
			VectorScale( tw->wowGround, s, f + 28 );	f[31] = tw->wowFogEnd;
			VectorScale( tw->wowFog, tr.identityLight, f + 32 );
			if ( tw->wowStormFogDensity > 0.0f && tw->wowFogEnd <= tw->wowFogStart ) {
				// WoW's weather fog: WoW's exponential fog from its start, at the density (a negative end says so)
				f[27] = tw->wowStormFogStart;
				f[31] = -tw->wowStormFogDensity;
				VectorScale( tw->wowStormFog, tr.identityLight, f + 32 );
			}
			if ( tw->wowGIRef > 0.0f ) {
				VectorScale( tw->wowGIRefRGB, ref, f + 44 );
				f[22] = Com_Clamp( 0.0f, 4.0f, r_tworldWoWGI->value );
			}
			f[19] = tr.identityLight;
			f[23] = Com_Clamp( 0.0f, 8.0f, r_tworldWoWVertexLight->value ) * light * tr.identityLight;		// lightPos[1].w: the WMO vertex light's scale
		}
		// source light: lightPos[3].xyz = the source sun (its w stays 0, so the lamp loop skips it), lightColor[3].a = on
		if ( !wow && tw->giInst && r_tworldSourceLight->integer && ( tw->instLamps || !tw->numLights ) ) {
			f[28] = tw->giSun[0] * light; f[29] = tw->giSun[1] * light; f[30] = tw->giSun[2] * light;
			f[47] = 1.0f + Com_Clamp( 0.0f, 4.0f, (float)r_tworldView->integer );		// 2 / 3 / 4: the comparison views
			// the sky that metal and polished stone mirror, in slots the lamp list leaves free here: lightColor[0].rgb
			// horizon, lightPos[2].xyz part of the way up, lightColor[3].rgb straight up, lightPos[1].z how far up
			// the middle colour sits (0 = no such data)
			if ( tw->hasEnv && r_tworldSkyMirror->integer ) {
				f[32] = tw->envSky[0] * light; f[33] = tw->envSky[1] * light; f[34] = tw->envSky[2] * light;
				f[24] = tw->envSky[3] * light; f[25] = tw->envSky[4] * light; f[26] = tw->envSky[5] * light;
				f[44] = tw->envSky[6] * light; f[45] = tw->envSky[7] * light; f[46] = tw->envSky[8] * light;
				f[22] = tw->envSky[9];
			}
		}
		{
			// how enclosed the viewer is: the sky occlusion of the small placements within 500 units, nearer ones
			// counting more, eased over a few frames (window panes show daylight only to a viewer indoors)
			static float viewerIndoor = 0.0f;
			static int indoorTick = 0;
			float sum = 0.0f, wsum = 0.0f, target = 0.0f;
			if ( tw->skyOcc && pass == 0 && ( indoorTick++ & 7 ) == 0 ) {
				int ii;
				float sum = 0.0f, wsum = 0.0f, target = 0.0f;
				for ( ii = 0; ii < tw->numInstances; ii++ ) {
					const twCullRec_t *rec = &tw->cullRecs[ii];
					vec3_t dd;
					float d2;
					if ( rec->radius < 40.0f || rec->radius > 900.0f )
						continue;
					VectorSubtract( rec->center, viewOrg, dd );
					d2 = DotProduct( dd, dd );
					if ( d2 < 500.0f * 500.0f ) {
						const float wgt = 1.0f / ( 100.0f + sqrtf( d2 ) );
						sum += wgt * tw->skyOcc[rec->inst]; wsum += wgt;
					}
				}
				if ( wsum > 0.0f )
					target = Com_Clamp( 0.0f, 1.0f, ( sum / wsum / 255.0f - 0.35f ) / 0.3f );
				viewerIndoor += ( target - viewerIndoor ) * 0.6f;
			}
			f[39] = viewerIndoor;
		}
		f[11] = tw->originM[0];
		f[15] = tw->originM[1];
		// the finer shadow map's rectangle, in the colour slots of lamps 1 and 2: free unless the four-nearest-lamps
		// path below fills them (maps with lamps but without baked lamp occlusion)
		if ( tw->shadow2Image && r_tworldShadowDetail->integer && ( tw->instLamps || !tw->numLights ) ) {
			f[36] = tw->shadow2[0]; f[37] = tw->shadow2[1]; f[38] = tw->shadow2[2];
			f[40] = tw->shadow2[3]; f[41] = tw->shadow2[4]; f[42] = tw->shadow2Cover ? 2.0f : 1.0f;
			u2on = 1;
		}
		if ( tw->instLamps ) {
			// every lamp at any distance: the placements carry their lamp lists, the shader reads the lamps from the
			// shadow texture. lightPos[*].w = 0 switches the nearest-four path off; lightPos[0].x is the brightness
			f[16] = r_tworldLamps->value;
			f[17] = 1.0f;
			f[18] = r_tworldLampDebug->value;
			f[20] = (float)tw->lampTileRow;		// lightPos[1].x (lightPos[1].w stays 0)
			f[21] = r_tworldLampDistance->value > 0.0f ? r_tworldLampDistance->value : 1e9f;		// lightPos[1].y
		} else if ( tw->numLights && r_tworldLamps->value > 0.0f && !wow ) {		// (WoW lighting uses these slots)
			// the four lights nearest the camera (distance beyond their radius)
			int best[5] = { -1, -1, -1, -1, -1 };
			float bestD[5] = { 1e30f, 1e30f, 1e30f, 1e30f, 1e30f };
			int li, lj, lk;
			for ( li = 0; li < tw->numLights; li++ ) {
				const float *L = tw->lights + li * 8;
				vec3_t dd;
				float dist;
				VectorSubtract( L, viewOrg, dd );
				dist = VectorLength( dd ) - L[3];
				for ( lj = 0; lj < 5; lj++ ) {
					if ( dist < bestD[lj] ) {
						for ( lk = 4; lk > lj; lk-- ) { best[lk] = best[lk - 1]; bestD[lk] = bestD[lk - 1]; }
						best[lj] = li; bestD[lj] = dist;
						break;
					}
				}
			}
			for ( lj = 0; lj < 4; lj++ ) {
				if ( best[lj] >= 0 && bestD[lj] < 20000.0f ) {
					const float *L = tw->lights + best[lj] * 8;
					VectorCopy( L, f + 16 + lj * 4 );
					f[16 + lj * 4 + 3] = 1.0f / ( L[3] * L[3] );
					// fade each lamp out as it approaches the distance of the fifth nearest: it reaches zero just
					// before another lamp takes its place, so lamps never switch on or off visibly
					float fadeL = 1.0f;
					if ( best[4] >= 0 ) {
						const float span = ( bestD[4] > 0.0f ? bestD[4] : 0.0f ) * 0.3f + 60.0f;
						fadeL = Com_Clamp( 0.0f, 1.0f, ( bestD[4] - bestD[lj] ) / span );
					}
					VectorScale( L + 4, r_tworldLamps->value * fadeL, f + 32 + lj * 4 );
				}
			}
		}
		mainOffset = ( uboOffset != ~0U ) ? vk_append_uniform( &m, sizeof( m ), vk.uniform_item_size ) : ~0U;
	}
	if ( r_tworldLogView->integer && pass == 0 && !mirror && backEnd.viewParms.portalView == PV_NONE ) {
		static float last[6];
		const float *fw = backEnd.viewParms.ori.axis[0];
		if ( fabsf( last[0] - viewOrg[0] ) + fabsf( last[1] - viewOrg[1] ) + fabsf( last[2] - viewOrg[2] ) > 0.01f
			|| fabsf( last[3] - fw[0] ) + fabsf( last[4] - fw[1] ) + fabsf( last[5] - fw[2] ) > 0.0005f ) {
			VectorCopy( viewOrg, last ); VectorCopy( fw, last + 3 );
			ri.Printf( PRINT_ALL, "TWVIEW %.3f %.3f %.3f  %.5f %.5f %.5f  fov %.3f %.3f\n", viewOrg[0], viewOrg[1], viewOrg[2], fw[0], fw[1], fw[2], backEnd.viewParms.fovX, backEnd.viewParms.fovY );
		}
	}
	// layered stone: every layer's constants for this pass. If one does not fit, the pass uses the baked textures
	s_twLodDebug = r_tworldLodDebug->integer;
	s_twShadowFineLod = r_tworldShadowFineLod->integer;
	if ( r_tworldCullClosed->integer != s_twCullClosed ) {
		// the culling mode is part of each submesh's pipeline: forget them, they are found again on first draw
		s_twCullClosed = r_tworldCullClosed->integer;
		for ( int k = 0; k < tw->numSubs; k++ )
			tw->subs[k].pipeline[0] = tw->subs[k].pipeline[1] = 0;
	}
	s_twLayered = 0;
	if ( tw->numLayers && r_tworldLayered->integer && mainOffset != ~0U ) {
		s_twLayered = 1;
		for ( i = 0; i < tw->numLayers; i++ ) {
			tw->layers[i].uboOffset = vk_append_uniform( tw->layers[i].p, sizeof( tw->layers[i].p ), vk.uniform_global_item_size );
			if ( tw->layers[i].uboOffset == ~0U ) {
				s_twLayered = 0;
				break;
			}
		}
	}

	if ( !data || uboOffset == ~0U || mainOffset == ~0U ) {
		// per-frame buffer too small: skip the cooked world this frame and ask for a bigger buffer
		tw->c_uboFail++;
		if ( !vk.geometry_buffer_size_new && vk.geometry_buffer_size < ( 256u << 20 ) )
			vk.geometry_buffer_size_new = vk.geometry_buffer_size * 2;
		return qtrue;
	}

	const double tC = TW_Now();
	s_twTime[1] += tC - tB;
	for ( i = 0; i < tw->numSubs; i++ ) {
		tw->batchStart[i] = tw->batchCursor[i] = run;
		run += tw->batchCount[i];
	}

	if ( fillJobs ) {
		// each job's first record per material range: the ranges' starts plus the earlier jobs' counts
		twFillCtx_t fc;
		int fj, d;
		for ( d = 0; d < numDrawList; d++ ) {
			const int s = tw->drawList[d];
			int cur = tw->batchStart[s];
			for ( fj = 0; fj < fillJobs; fj++ ) {
				const int n = tw->fillCount[fj * fillStride + s];
				tw->fillCount[fj * fillStride + s] = cur;
				cur += n;
			}
		}
		fc.tw = tw; fc.data = data; fc.pass = pass; fc.numVis = numVis; fc.chunk = fillChunk; fc.stride = fillStride; fc.usePbr = usePbr;
		TW_PoolRun( TW_FillJob, &fc, fillJobs );
		if ( r_tworldThreadsCheck->integer && TW_CheckAlloc( 0, total ) ) {
			// debug: the same records written in one run into a scratch buffer, compared byte for byte
			for ( i = 0; i < numVis; i++ ) {
				const tworldInst_t *inst = &tw->instances[tw->visInst[i]];
				const tworldMesh_t *mesh = &tw->meshes[inst->mesh];
				const int lod = tw->visLod[i];
				for ( j = 0; j < mesh->lodNumSubs[lod]; j++ ) {
					const int s = mesh->lodFirstSub[lod] + j;
					const tworldSub_t *sub = &tw->subs[s];
					if ( sub->pass != pass || !sub->surf.numIndexes )
						continue;
					TW_WriteInstRecord( tw, &s_twCheck.data[tw->batchCursor[s]++], tw->visInst[i], mesh, sub, inst->matrix, usePbr, lod );
				}
			}
			s_twCheck.fillPasses++;
			s_twCheck.fillBad += ( memcmp( s_twCheck.data, data, (size_t)total * sizeof( twInstData_t ) ) != 0 ) ? 1 : 0;
		}
	} else {
		for ( i = 0; i < numVis; i++ ) {
			const tworldInst_t *inst = &tw->instances[tw->visInst[i]];
			const tworldMesh_t *mesh = &tw->meshes[inst->mesh];
			const int lod = tw->visLod[i];
			for ( j = 0; j < mesh->lodNumSubs[lod]; j++ ) {
				const int s = mesh->lodFirstSub[lod] + j;
				const tworldSub_t *sub = &tw->subs[s];
				if ( sub->pass != pass || !sub->surf.numIndexes )
					continue;
				TW_WriteInstRecord( tw, &data[tw->batchCursor[s]++], tw->visInst[i], mesh, sub, inst->matrix, usePbr, lod );
			}
		}
	}

	const double tD = TW_Now();
	s_twTime[2] += tD - tC;
	// world matrix in the push constants, dynamic state, our lighting uniform
	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64 );
	vk_update_mvp( NULL );
	vk_tworld_set_dynamic_state();
	vk_tworld_reset_descriptors();
	vk_update_descriptor( VK_DESC_UNIFORM, vk.cmd->uniform_descriptor );
	vk_update_descriptor_offset( VK_DESC_UNIFORM_ENTITY_BINDING, uboOffset );
	vk_update_descriptor_offset( VK_DESC_UNIFORM_MAIN_BINDING, mainOffset );

	// opaque pass: nearest batch first; blended pass: the fixed order
	for ( i = 0; i < ( pass == 0 ? numDrawList : tw->numSubs ); i++ ) {
		const int s = ( pass == 0 ) ? tw->drawList[i] : tw->subOrder[i];
		const int count = tw->batchCount[s];
		tworldSub_t *sub = &tw->subs[s];
		const shaderStage_t *stage;
		image_t *image;
		VkBuffer bufs[2];
		VkDeviceSize offs[2];

		if ( !count )
			continue;

		stage = sub->shader->stages[0];
		if ( !stage )
			continue;

		if ( !sub->pipeline[mirror] ) {
			Vk_Pipeline_Def def;
			Com_Memset( &def, 0, sizeof( def ) );
			def.shader_type = TYPE_TWORLD;
			def.state_bits = stage->stateBits;
			def.face_culling = sub->shader->cullType;
			// closed opaque meshes: their back faces can never be seen from outside (r_tworldCullClosed, TW_ClosedSign)
			if ( def.face_culling == CT_TWO_SIDED && sub->pass == 0 && s_twCullClosed ) {
				int sign = sub->closedSign;
				if ( s_twCullClosed == 3 )
					sign = 1;		// test: every opaque mesh, for the upper bound
				else if ( s_twCullClosed == 2 )
					sign = -sign;	// test: the opposite winding
				if ( sign )
					def.face_culling = ( sign > 0 ) ? CT_BACK_SIDED : CT_FRONT_SIDED;	// this renderer's front faces are the cook's clockwise ones (checked in game: CT_FRONT_SIDED on counter-clockwise outward meshes showed their insides)
			}
			def.polygon_offset = sub->shader->polygonOffset;
			def.mirror = (qboolean)mirror;
			sub->pipeline[mirror] = vk_find_pipeline_ext( 0, &def, qfalse ) + 1;
		}

		image = stage->bundle[0].image[0] ? stage->bundle[0].image[0] : tr.whiteImage;

		vk_bind_pipeline( sub->pipeline[mirror] - 1 );
		vk_update_descriptor( VK_DESC_TEXTURE0, image->descriptor_set );
		{
			const shaderStage_t *ds = ( tw->details[sub->tintIndex] > 0.0f || tw->anims[sub->tintIndex] == 1 || tw->anims[sub->tintIndex] == 4 ) ? sub->shader->stages[1] : NULL;
			image_t *detail = ( ds && ds->bundle[0].image[0] ) ? ds->bundle[0].image[0] : tr.whiteImage;
			// blended ground (tile code 254): the second texture is its weight map, with or without the PBR path
			if ( !ds && ( tw->anims[sub->tintIndex] == 0 || tw->anims[sub->tintIndex] >= 6 ) && tw->pbrImages[sub->tintIndex] && ( usePbr || ( (int)tw->tilePacks[sub->tintIndex] >> 10 ) == 254 ) )
				detail = tw->pbrImages[sub->tintIndex];
			vk_update_descriptor( VK_DESC_TEXTURE0 + 1, detail->descriptor_set );
		}
		vk_update_descriptor( VK_DESC_TEXTURE0 + 2, ( tw->shadowImage ? tw->shadowImage : tr.whiteImage )->descriptor_set );
		if ( vk.maxBoundDescriptorSets >= 5 )
			vk_update_descriptor( VK_DESC_TEXTURE0 + 3, ( tw->tileImages[sub->tintIndex] ? tw->tileImages[sub->tintIndex] : tr.whiteImage )->descriptor_set );
		if ( vk.maxBoundDescriptorSets >= VK_DESC_COUNT )
			vk_update_descriptor( VK_DESC_TWORLD_GI, ( tw->giXImage ? tw->giXImage : tr.whiteImage )->descriptor_set );
		if ( vk.maxBoundDescriptorSets >= VK_DESC_COUNT )
			vk_update_descriptor( VK_DESC_TWORLD_SHADOW2, ( tw->shadow2Image ? tw->shadow2Image : tr.whiteImage )->descriptor_set );
		if ( vk.maxBoundDescriptorSets >= VK_DESC_COUNT ) {
			const twLayer_t *ly = ( s_twLayered && tw->layerOf[sub->tintIndex] ) ? &tw->layers[tw->layerOf[sub->tintIndex] - 1] : NULL;
			if ( ly ) {
				// the formula's textures: dirt, masks (the material's normal map), rock, grunge; its constants
				vk_update_descriptor( VK_DESC_TEXTURE0, ( ly->dirt ? ly->dirt : tr.whiteImage )->descriptor_set );
				if ( ly->mask )
					vk_update_descriptor( VK_DESC_TEXTURE0 + 1, ly->mask->descriptor_set );
				vk_update_descriptor( VK_DESC_TEXTURE0 + 3, ly->rock->descriptor_set );
				vk_update_descriptor( VK_DESC_TWORLD_EXTRA, ly->grunge->descriptor_set );
				vk_reset_descriptor( VK_DESC_UNIFORM );
				vk_update_descriptor( VK_DESC_UNIFORM, vk.cmd->uniform_descriptor );
				vk_update_descriptor_offset( VK_DESC_UNIFORM_GLOBAL_BINDING, ly->uboOffset );
			} else if ( tw->terrTable && tw->terrTable[sub->tintIndex] ) {
				// WoW terrain (tile code 250): the chunk table in the detail slot, the alpha maps in the extra slot
				vk_update_descriptor( VK_DESC_TEXTURE0 + 1, tw->terrTable[sub->tintIndex]->descriptor_set );
				vk_update_descriptor( VK_DESC_TWORLD_EXTRA, tw->terrAlpha[sub->tintIndex]->descriptor_set );
			} else {
				vk_update_descriptor( VK_DESC_TWORLD_EXTRA, tr.whiteImage->descriptor_set );
			}
		}
		vk_bind_descriptor_sets();

		if ( sub->shader->polygonOffset )
			qvkCmdSetDepthBias( vk.cmd->command_buffer, r_offsetUnits->value, 0.0f, r_offsetFactor->value );

		bufs[0] = sub->surf.vbo->buffer;	offs[0] = 0;
		bufs[1] = vk.cmd->vertex_buffer;	offs[1] = (VkDeviceSize)bufOffset + (VkDeviceSize)tw->batchStart[s] * sizeof( twInstData_t );
		qvkCmdBindVertexBuffers( vk.cmd->command_buffer, 0, 2, bufs, offs );
		vk_bind_index_buffer( sub->surf.ibo->buffer, 0, VK_INDEX_TYPE_UINT32 );
		qvkCmdDrawIndexed( vk.cmd->command_buffer, sub->surf.numIndexes, count, sub->surf.indexOffset, sub->vertexBase, 0 );

		draws++;
		indexes += sub->surf.numIndexes * count;
	}

	vk_tworld_reset_descriptors();
	s_twTime[3] += TW_Now() - tD;

	if ( pass == 0 ) {
		tw->c_draws = draws;
		tw->c_indexes = indexes;
	}
	return qtrue;
}

/*
=================
RB_SurfaceTWorld

Back end: cull placements, pick a detail level, set the model-view matrix and
a private lighting uniform per placement, and draw each material range
through the normal stage iterator.
=================
*/
void RB_SurfaceTWorld( void *surface )
{
	tworld_t		*tw = s_tworld;
	const int		pass = ( tw && surface == (void *)&tw->blendSurfaceType ) ? 1 : 0;
	shader_t		*savedShader = tess.shader;
	const int		savedFog = tess.fogNum;
	const uint32_t	savedWorldUbo = vk.cmd->entity_ubo_offset[REFENTITYNUM_WORLD];
	const cplane_t	*frustum = backEnd.viewParms.frustum;
	const qboolean	cull = (qboolean)( !r_nocull->integer );
	const float		cullSize = r_tworldCullSize->value;
	const float		lodSize1 = r_tworldLodSize1->value;
	const float		lodSize2 = r_tworldLodSize2->value;
	const float		light = r_tworldLight->value;
	const float		*viewOrg = backEnd.viewParms.ori.origin;
	float			modelView[16];
	int				i, j, p;

	if ( !tw )
		return;

	// finish whatever batch was open (normally nothing: our dummy shader has no geometry)
	RB_EndSurface();

	if ( ( r_tworldInstancing->integer || tw->mergedBuffers ) && RB_TWorldInstanced( tw, pass ) ) {
		RB_BeginSurface( savedShader, savedFog );
		goto stats;
	}

	if ( pass == 0 ) {
		tw->c_instances = tw->c_draws = tw->c_indexes = tw->c_small = tw->c_uboFail = 0;
		tw->c_lod[0] = tw->c_lod[1] = tw->c_lod[2] = 0;
	}

	for ( i = 0; i < tw->numInstances; i++ ) {
		const tworldInst_t *inst = &tw->instances[i];
		const tworldMesh_t *mesh = &tw->meshes[inst->mesh];
		vec3_t	d;
		float	dist, size;
		int		lod = 0, lastTint = -1;

		if ( cull ) {
			for ( p = 0; p < 4; p++ ) {
				if ( DotProduct( inst->center, frustum[p].normal ) - frustum[p].dist < -inst->radius )
					break;
			}
			if ( p < 4 )
				continue;
		}

		// projected size: radius over distance to the surface of the bounding sphere
		VectorSubtract( inst->center, viewOrg, d );
		dist = VectorLength( d ) - inst->radius;
		if ( dist > 1.0f ) {
			size = inst->radius / dist;
			if ( size < cullSize ) {
				if ( pass == 0 )
					tw->c_small++;
				continue;
			}
			if ( mesh->numLods > 2 && size < lodSize2 )
				lod = 2;
			else if ( mesh->numLods > 1 && size < lodSize1 )
				lod = 1;
		}

		if ( !( mesh->lodPassMask[lod] & ( 1 << pass ) ) )
			continue;		// nothing of this placement belongs to this pass

		myGlMultMatrix( inst->matrix, backEnd.viewParms.world.modelViewMatrix, modelView );
		Com_Memcpy( vk_world.modelview_transform, modelView, 64 );
		vk_update_mvp( NULL );

		if ( pass == 0 ) {
			tw->c_instances++;
			tw->c_lod[lod]++;
		}

		for ( j = 0; j < mesh->lodNumSubs[lod]; j++ ) {
			tworldSub_t *sub = &tw->subs[mesh->lodFirstSub[lod] + j];

			if ( !sub->surf.numIndexes || sub->pass != pass )
				continue;

			// lighting uniform: sun and ambient multiplied by the material tint, normals rotated by the placement
			if ( sub->tintIndex != lastTint ) {
				const float *tint = tw->tints[sub->tintIndex];
				vkUniformEntity_t u = {};
				uint32_t ofs;

				u.ambientLight[0] = tw->ambientColor[0] * tint[0] * light;
				u.ambientLight[1] = tw->ambientColor[1] * tint[1] * light;
				u.ambientLight[2] = tw->ambientColor[2] * tint[2] * light;
				u.directedLight[0] = tw->sunColor[0] * tint[0] * light;
				u.directedLight[1] = tw->sunColor[1] * tint[1] * light;
				u.directedLight[2] = tw->sunColor[2] * tint[2] * light;
				VectorCopy( tw->sunDir, u.localLightOrigin );
				u.localLightOrigin[3] = 0.0f;		// directional
				Com_Memcpy( u.modelMatrix, inst->matrix, sizeof( u.modelMatrix ) );

				ofs = vk_append_uniform( &u, sizeof( u ), vk.uniform_entity_item_size );
				if ( ofs != ~0U ) {
					vk.cmd->entity_ubo_offset[REFENTITYNUM_WORLD] = ofs;
					lastTint = sub->tintIndex;
				} else {
					// per-frame buffer full: keep the previous uniform for this frame and ask for a
					// bigger buffer, which the frame code creates before the next frame
					tw->c_uboFail++;
					if ( !vk.geometry_buffer_size_new && vk.geometry_buffer_size < ( 256u << 20 ) )
						vk.geometry_buffer_size_new = vk.geometry_buffer_size * 2;
				}
			}

			RB_BeginSurface( sub->shader, 0 );
			RB_SurfaceVBOMDVMesh( &sub->surf );
			RB_EndSurface();

			tw->c_draws++;
			tw->c_indexes += sub->surf.numIndexes;
		}
	}

	// back to the world matrix, the world lighting uniform and the batch the caller expects
	vk.cmd->entity_ubo_offset[REFENTITYNUM_WORLD] = savedWorldUbo;
	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64 );
	vk_update_mvp( NULL );
	RB_BeginSurface( savedShader, savedFog );

stats:
	// benchmark recorder: frame times between two changes of r_tworldBench (a label). Each change prints the
	// finished section: frames, average, 1 % low (99th-percentile frame time) and the worst frame.
	if ( pass == 0 && r_tworldBench && backEnd.viewParms.portalView == PV_NONE ) {
		static double	lastT = 0.0, sumMs = 0.0, worstMs = 0.0;
		static int		hist[800], frames = 0, lastMod = -1;		// 0.25 ms bins up to 200 ms
		static char		label[64] = "";
		const double	t = TW_Now();
		if ( lastT > 0.0 && label[0] ) {
			const double ms = t - lastT;
			int b = (int)( ms * 4.0 );
			hist[b < 0 ? 0 : ( b > 799 ? 799 : b )]++;
			sumMs += ms; frames++;
			if ( ms > worstMs ) worstMs = ms;
		}
		lastT = t;
		if ( r_tworldBench->modificationCount != lastMod ) {
			lastMod = r_tworldBench->modificationCount;
			if ( label[0] && frames > 10 ) {
				int acc = 0, b = 799;
				const int cut = frames / 100;
				for ( ; b > 0; b-- ) {
					acc += hist[b];
					if ( acc > cut )
						break;
				}
				ri.Printf( PRINT_ALL, "TWBENCH %s: frames %i, avg %.1f fps (%.2f ms), 1%% low %.1f fps (%.2f ms), worst frame %.1f ms, %i x %i, %i placements, %i draws, %i tris\n",
					label, frames, 1000.0 * frames / sumMs, sumMs / frames, 1000.0 / ( ( b + 1 ) * 0.25 ), ( b + 1 ) * 0.25, worstMs,
					glConfig.vidWidth, glConfig.vidHeight, tw->c_instances, tw->c_draws, tw->c_indexes / 3 );
			}
			Q_strncpyz( label, r_tworldBench->string, sizeof( label ) );
			if ( !Q_stricmp( label, "0" ) || !Q_stricmp( label, "off" ) )
				label[0] = 0;
			Com_Memset( hist, 0, sizeof( hist ) );
			sumMs = worstMs = 0.0; frames = 0;
		}
	}
	if ( pass == 0 && r_tworldStats && r_tworldStats->integer && backEnd.viewParms.portalView == PV_NONE ) {
		const int now = ri.Milliseconds();
		static int statFrames = 0;
		statFrames++;
		if ( now - tw->lastStatsTime >= 1000 ) {
			const float fps = statFrames * 1000.0f / (float)( now - tw->lastStatsTime );
			const double statN = statFrames > 0 ? statFrames : 1;
			statFrames = 0;
			tw->lastStatsTime = now;
			if ( r_tworldThreadsCheck->integer )
				ri.Printf( PRINT_ALL, "TWORLD threads check (%i workers): culling %i views, %i differ; instance data %i passes, %i differ\n",
					s_twPool.numThreads, s_twCheck.cullViews, s_twCheck.cullBad, s_twCheck.fillPasses, s_twCheck.fillBad );
			ri.Printf( PRINT_ALL, "TWORLD cpu ms per frame: cull %.2f, uniforms %.2f, fill %.2f, draw %.2f (frame %.2f)\n",
				s_twTime[0] / statN, s_twTime[1] / statN, s_twTime[2] / statN, s_twTime[3] / statN, 1000.0f / fps );
			s_twTime[0] = s_twTime[1] = s_twTime[2] = s_twTime[3] = 0.0;
			ri.Printf( PRINT_ALL, "TWORLD view: %.0f fps, %i of %i instances (lod %i/%i/%i, %i too small), %i draws, %i tris%s\n",
				fps, tw->c_instances, tw->numInstances, tw->c_lod[0], tw->c_lod[1], tw->c_lod[2], tw->c_small,
				tw->c_draws, tw->c_indexes / 3, tw->c_uboFail ? " UNIFORM BUFFER FULL" : "" );
			ri.Printf( PRINT_ALL, "TWORLD lod switches: %.1f per frame (hysteresis %.2f)\n", tw->c_lodSwitch / statN, r_tworldLodHysteresis->value );
			tw->c_lodSwitch = 0;
		}
	}
}

#else // !USE_VBO_MDV

void R_LoadTWorld( const char *bspName ) {}
void R_AddTWorldSurface( void ) {}
qboolean R_TWorldNoBloom( void ) { return qfalse; }
void RB_SurfaceTWorld( void *surface ) {}

#endif
