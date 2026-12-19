/*
===========================================================================
NicJK unified engine - the server side of the SP renderer interface for the SP host: the original SP Ghoul2,
model, skin and animation-config code (sp_g2server_ns.cpp) behind the SP refexport_t the SP server and game
module call. Nothing is drawn here: shaders and images are answered with the default shader, weather queries with
"indoors, no wind". The renderer's SP interface (stage 5) adds the drawing side.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt). The export list is OpenJK's (rd-vanilla/tr_init.cpp).
===========================================================================
*/
#include "sphost/sp_ns_begin.h"
#if defined( _WIN32 )
#	include <windows.h>
#	include <GL/gl.h>
#elif defined( MACOS_X )
#	include <OpenGL/gl.h>
#else
#	include <GL/gl.h>
#endif
#include "sphost/sp_services.h"

namespace SPHOST_NAMESPACE {
#include "server/exe_headers.h"
#include "rd-vanilla/tr_local.h"
#include "client/client.h"
#include "ghoul2/G2.h"
#include "qcommon/MiniHeap.h"
#include "sphost/sp_host_local.h"

// the renderer's globals (tr_main.cpp, tr_init.cpp in the SP renderer)
trGlobals_t		tr;
refimport_t		ri;
glconfig_t		glConfig;
glstate_t		glState;

extern refexport_t re;	// sp_qcommon_ns.cpp

// the SP engine's entry to the Ghoul2 instance container
IGhoul2InfoArray &_TheGhoul2InfoArray( void ) {
	return TheGhoul2InfoArray();
}

/*
==============================================================================
shaders: the server needs handles only (model surfaces and skins name their shaders)
==============================================================================
*/
static shader_t serverDefaultShader;

shader_t *R_FindShader( const char *name, const int *lightmapIndex, const byte *styles, qboolean mipRawImage ) {
	(void)name; (void)lightmapIndex; (void)styles; (void)mipRawImage;
	return &serverDefaultShader;
}

shader_t *R_GetShaderByHandle( qhandle_t hShader ) {
	(void)hShader;
	return &serverDefaultShader;
}

qhandle_t RE_RegisterShader( const char *name ) { (void)name; return 0; }
qhandle_t RE_RegisterShaderNoMip( const char *name ) { (void)name; return 0; }

// the SP renderer's RE_SVModelInit without images and shaders
static void RE_SVModelInit_Server( void ) {
	tr.numModels = 0;
	tr.numShaders = 0;
	tr.numSkins = 0;
	memset( &serverDefaultShader, 0, sizeof( serverDefaultShader ) );
	Q_strncpyz( serverDefaultShader.name, "<default>", sizeof( serverDefaultShader.name ) );
	tr.defaultShader = &serverDefaultShader;
	R_ModelInit();
}

/*
==============================================================================
weather queries (tr_WorldEffects in the SP renderer): no weather on the server side yet
==============================================================================
*/
static bool WE_GetWindVector( vec3_t windVector, vec3_t atPoint ) { (void)atPoint; VectorClear( windVector ); return false; }
static bool WE_GetWindGusting( vec3_t atpoint ) { (void)atpoint; return false; }
static bool WE_IsOutside( vec3_t pos ) { (void)pos; return false; }
static float WE_IsOutsideCausingPain( vec3_t pos ) { (void)pos; return 0.0f; }
static float WE_GetChanceOfSaberFizz( void ) { return 0.0f; }
static bool WE_IsShaking( vec3_t pos ) { (void)pos; return false; }
static void WE_AddWeatherZone( vec3_t mins, vec3_t maxs ) { (void)mins; (void)maxs; }
static bool WE_SetTempGlobalFogColor( vec3_t color ) { (void)color; return false; }

/*
==============================================================================
the import table: the SP host's own functions (same namespace, same SP layout)
==============================================================================
*/
static void QDECL RI_Printf( int printLevel, const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list ap;
	va_start( ap, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	if ( printLevel == PRINT_DEVELOPER ) Com_DPrintf( "%s", text ); else Com_Printf( "%s", text );
}

static void NORETURN QDECL RI_Error( int errorLevel, const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list ap;
	va_start( ap, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	Com_Error( errorLevel, "%s", text );
}

extern CMiniHeap *G2VertSpaceServer;	// sv_init.cpp
static CMiniHeap *RI_GetG2VertSpaceServer( void ) { return G2VertSpaceServer; }
static void *RI_Malloc( int iSize, memtag_t eTag, qboolean zeroIt, int iAlign ) { return Z_Malloc( iSize, eTag, zeroIt, iAlign ); }
static int RI_FileExists( const char *file ) { return FS_ReadFile( file, NULL ) > 0 ? 1 : 0; }
static qboolean RI_FS_FileExists( const char *file ) { return RI_FileExists( file ) ? qtrue : qfalse; }
static int RI_FS_FileIsInPAK( const char *filename ) { (void)filename; return 0; }
static int RI_Milliseconds( void ) { return Sys_Milliseconds2(); }
static int RI_com_frameTime( void ) { return com_frameTime; }

// the renderer cvars the Ghoul2 and model code read (defaults from the SP renderer's tr_init.cpp)
cvar_t *broadsword, *broadsword_dircap, *broadsword_dontstopanim, *broadsword_kickbones, *broadsword_ragtobase, *broadsword_waitforshot, *r_Ghoul2AnimSmooth, *r_Ghoul2BlendMultiplier, *r_Ghoul2NoBlend, *r_Ghoul2NoLerp, *r_Ghoul2UnSqash, *r_Ghoul2UnSqashAfterSmooth, *r_lodbias, *r_lodscale, *r_modelpoolmegs, *r_noGhoul2, *r_shadowRange, *r_shadows, *r_verbose;

// tr_shader.cpp
const int lightmapsNone[MAXLIGHTMAPS] = { LIGHTMAP_NONE, LIGHTMAP_NONE, LIGHTMAP_NONE, LIGHTMAP_NONE };
const byte stylesDefault[MAXLIGHTMAPS] = { LS_NORMAL, LS_NONE, LS_NONE, LS_NONE };

/*
==============================================================================
drawing: the server side draws nothing (the renderer's SP interface does, stage 5)
==============================================================================
*/
// the renderer's memory wrappers (tr_subs.cpp in the SP renderer, whose Com_Printf / Com_Error copies the host has)
void *R_Malloc( int iSize, memtag_t eTag, qboolean bZeroit ) { return Z_Malloc( iSize, eTag, bZeroit, 4 ); }
void R_Free( void *ptr ) { Z_Free( ptr ); }
int R_MemSize( memtag_t eTag ) { return Z_MemSize( eTag ); }
void R_MorphMallocTag( void *pvBuffer, memtag_t eDesiredTag ) { Z_MorphMallocTag( pvBuffer, eDesiredTag ); }
void *R_Hunk_Alloc( int iSize, qboolean bZeroit ) { return Z_Malloc( iSize, TAG_HUNKALLOC, bZeroit, 4 ); }

shaderCommands_t tess;
void R_Init( void ) {}
void RE_ClearScene( void ) {}
void R_IssuePendingRenderCommands( void ) {}
void R_Images_DeleteLightMaps( void ) {}
qboolean RE_InitDissolve( qboolean bForceCircularExtroWipe ) { (void)bForceCircularExtroWipe; return qfalse; }
qboolean RE_RegisterImages_LevelLoadEnd( void ) { return qfalse; }
qboolean R_FogParmsMatch( int fog1, int fog2 ) { (void)fog1; (void)fog2; return qtrue; }
float ProjectRadius( float r, vec3_t location ) { (void)r; (void)location; return 0.0f; }
int R_CullLocalPointAndRadius( const vec3_t pt, float radius ) { (void)pt; (void)radius; return CULL_OUT; }
void RB_CheckOverflow( int verts, int indexes ) { (void)verts; (void)indexes; }
void R_AddDrawSurf( const surfaceType_t *surface, const shader_t *shader, int fogIndex, int dlightMap ) { (void)surface; (void)shader; (void)fogIndex; (void)dlightMap; }
void R_SetupEntityLighting( const trRefdef_t *refdef, trRefEntity_t *ent ) { (void)refdef; (void)ent; }
void RE_LoadWorldMap_Actual( const char *name, world_t &worldData, int index ) { (void)name; (void)worldData; (void)index; }

// the SP renderer's declarations of these (tr_init.cpp)
extern void R_LoadImage( const char *shortname, byte **pic, int *width, int *height );
extern void R_WorldEffectCommand(const char *command);
extern qboolean R_inPVS( vec3_t p1, vec3_t p2 );
extern void RE_GetModelBounds(refEntity_t *refEnt, vec3_t bounds1, vec3_t bounds2);
extern void G2API_AnimateG2Models(CGhoul2Info_v &ghoul2, int AcurrentTime,CRagDollUpdateParams *params);
extern qboolean G2API_GetRagBonePos(CGhoul2Info_v &ghoul2, const char *boneName, vec3_t pos, vec3_t entAngles, vec3_t entPos, vec3_t entScale);
extern qboolean G2API_RagEffectorKick(CGhoul2Info_v &ghoul2, const char *boneName, vec3_t velocity);
extern qboolean G2API_RagForceSolve(CGhoul2Info_v &ghoul2, qboolean force);
extern qboolean G2API_SetBoneIKState(CGhoul2Info_v &ghoul2, int time, const char *boneName, int ikState, sharedSetBoneIKStateParams_t *params);
extern qboolean G2API_IKMove(CGhoul2Info_v &ghoul2, int time, sharedIKMoveParams_t *params);
extern qboolean G2API_RagEffectorGoal(CGhoul2Info_v &ghoul2, const char *boneName, vec3_t pos);
extern qboolean G2API_RagPCJGradientSpeed(CGhoul2Info_v &ghoul2, const char *boneName, const float speed);
extern qboolean G2API_RagPCJConstraint(CGhoul2Info_v &ghoul2, const char *boneName, vec3_t min, vec3_t max);
extern void G2API_SetRagDoll(CGhoul2Info_v &ghoul2,CRagDollParams *parms);
extern void G2Time_ResetTimers(void);
extern void G2Time_ReportTimers(void);
extern IGhoul2InfoArray &TheGhoul2InfoArray();

void SPHost_InitRefServer( void ) {
	memset( &ri, 0, sizeof( ri ) );
	ri.Printf = RI_Printf;
	ri.Error = RI_Error;
	ri.Milliseconds = RI_Milliseconds;
	ri.Malloc = RI_Malloc;
	ri.Z_Free = Z_Free;
	ri.Cmd_Argc = Cmd_Argc;
	ri.Cmd_Argv = Cmd_Argv;
	ri.Cmd_AddCommand = Cmd_AddCommand;
	ri.Cmd_RemoveCommand = Cmd_RemoveCommand;
	ri.Cvar_Set = Cvar_Set;
	ri.Cvar_Get = Cvar_Get;
	ri.Cvar_SetValue = Cvar_SetValue;
	ri.Cvar_VariableStringBuffer = Cvar_VariableStringBuffer;
	ri.Cvar_VariableString = Cvar_VariableString;
	ri.Cvar_VariableValue = Cvar_VariableValue;
	ri.Cvar_VariableIntegerValue = Cvar_VariableIntegerValue;
	ri.LowPhysicalMemory = Sys_LowPhysicalMemory;
	ri.SE_GetString = SE_GetString;
	ri.FS_FreeFile = FS_FreeFile;
	ri.FS_FreeFileList = FS_FreeFileList;
	ri.FS_Read = FS_Read;
	ri.FS_ReadFile = FS_ReadFile;
	ri.FS_FCloseFile = FS_FCloseFile;
	ri.FS_FOpenFileRead = FS_FOpenFileRead;
	ri.FS_FOpenFileWrite = FS_FOpenFileWrite;
	ri.FS_FOpenFileByMode = FS_FOpenFileByMode;
	ri.FS_FileExists = RI_FS_FileExists;
	ri.FS_FileIsInPAK = RI_FS_FileIsInPAK;
	ri.FS_ListFiles = FS_ListFiles;
	ri.FS_Write = FS_Write;
	ri.CM_ClusterPVS = CM_ClusterPVS;
	ri.CM_PointContents = CM_PointContents;
	ri.GetG2VertSpaceServer = RI_GetG2VertSpaceServer;
	ri.SV_PointContents = SV_PointContents;
	ri.CL_IsRunningInGameCinematic = CL_IsRunningInGameCinematic;
	ri.com_frameTime = RI_com_frameTime;
	ri.Z_MemSize = Z_MemSize;
	ri.Z_MorphMallocTag = Z_MorphMallocTag;
	ri.Cmd_ExecuteString = Cmd_ExecuteString;
	ri.Cmd_ArgsBuffer = Cmd_ArgsBuffer;
	ri.Cvar_CheckRange = Cvar_CheckRange;

	broadsword = ri.Cvar_Get( "broadsword", "1", 0);
	broadsword_dircap = ri.Cvar_Get( "broadsword_dircap", "64", 0);
	broadsword_dontstopanim = ri.Cvar_Get( "broadsword_dontstopanim", "0", 0);
	broadsword_kickbones = ri.Cvar_Get( "broadsword_kickbones", "1", 0);
	broadsword_ragtobase = ri.Cvar_Get( "broadsword_ragtobase", "2", 0);
	broadsword_waitforshot = ri.Cvar_Get( "broadsword_waitforshot", "0", 0);
	r_Ghoul2AnimSmooth = ri.Cvar_Get( "r_ghoul2animsmooth", "0.25", 0);
	r_Ghoul2BlendMultiplier = ri.Cvar_Get( "r_ghoul2blendmultiplier", "1", 0);
	r_Ghoul2NoBlend = ri.Cvar_Get( "r_ghoul2noblend", "0", 0);
	r_Ghoul2NoLerp = ri.Cvar_Get( "r_ghoul2nolerp", "0", 0);
	r_Ghoul2UnSqash = ri.Cvar_Get( "r_ghoul2unsquash", "1", 0);
	r_Ghoul2UnSqashAfterSmooth = ri.Cvar_Get( "r_ghoul2unsquashaftersmooth", "1", 0);
	r_lodbias = ri.Cvar_Get( "r_lodbias", "0", CVAR_ARCHIVE_ND );
	r_lodscale = ri.Cvar_Get( "r_lodscale", "10", CVAR_ARCHIVE_ND );
	r_modelpoolmegs = ri.Cvar_Get("r_modelpoolmegs", "20", CVAR_ARCHIVE);
	r_noGhoul2 = ri.Cvar_Get( "r_noghoul2", "0", CVAR_CHEAT);
	r_shadowRange = ri.Cvar_Get( "r_shadowRange", "1000", CVAR_ARCHIVE_ND );
	r_shadows = ri.Cvar_Get( "cg_shadows", "1", 0 );
	r_verbose = ri.Cvar_Get( "r_verbose", "0", CVAR_CHEAT );

	memset( &re, 0, sizeof( re ) );
	re.RegisterModel = RE_RegisterModel;
	re.RegisterSkin = RE_RegisterSkin;
	re.GetAnimationCFG = RE_GetAnimationCFG;
	re.RegisterShader = RE_RegisterShader;
	re.RegisterShaderNoMip = RE_RegisterShaderNoMip;
	re.RegisterMedia_LevelLoadBegin = RE_RegisterMedia_LevelLoadBegin;
	re.RegisterMedia_GetLevel = RE_RegisterMedia_GetLevel;
	re.RegisterModels_LevelLoadEnd = RE_RegisterModels_LevelLoadEnd;
	re.SVModelInit = RE_SVModelInit_Server;
	re.TheGhoul2InfoArray = TheGhoul2InfoArray;
	re.GetWindVector = WE_GetWindVector;
	re.GetWindGusting = WE_GetWindGusting;
	re.IsOutside = WE_IsOutside;
	re.IsOutsideCausingPain = WE_IsOutsideCausingPain;
	re.GetChanceOfSaberFizz = WE_GetChanceOfSaberFizz;
	re.IsShaking = WE_IsShaking;
	re.AddWeatherZone = WE_AddWeatherZone;
	re.SetTempGlobalFogColor = WE_SetTempGlobalFogColor;

#define G2EX(x)	re.G2API_##x = G2API_##x

	G2EX(AddBolt);
	G2EX(AddBoltSurfNum);
	G2EX(AddSurface);
	G2EX(AnimateG2Models);
	G2EX(AttachEnt);
	G2EX(AttachG2Model);
	G2EX(CollisionDetect);
	G2EX(CleanGhoul2Models);
	G2EX(CopyGhoul2Instance);
	G2EX(DetachEnt);
	G2EX(DetachG2Model);
	G2EX(GetAnimFileName);
	G2EX(GetAnimFileNameIndex);
	G2EX(GetAnimFileInternalNameIndex);
	G2EX(GetAnimIndex);
	G2EX(GetAnimRange);
	G2EX(GetAnimRangeIndex);
	G2EX(GetBoneAnim);
	G2EX(GetBoneAnimIndex);
	G2EX(GetBoneIndex);
	G2EX(GetBoltMatrix);
	G2EX(GetGhoul2ModelFlags);
	G2EX(GetGLAName);
	G2EX(GetParentSurface);
	G2EX(GetRagBonePos);
	G2EX(GetSurfaceIndex);
	G2EX(GetSurfaceName);
	G2EX(GetSurfaceRenderStatus);
	G2EX(GetTime);
	G2EX(GiveMeVectorFromMatrix);
	G2EX(HaveWeGhoul2Models);
	G2EX(IKMove);
	G2EX(InitGhoul2Model);
	G2EX(IsPaused);
	G2EX(ListBones);
	G2EX(ListSurfaces);
	G2EX(LoadGhoul2Models);
	G2EX(LoadSaveCodeDestructGhoul2Info);
	G2EX(PauseBoneAnim);
	G2EX(PauseBoneAnimIndex);
	G2EX(PrecacheGhoul2Model);
	G2EX(RagEffectorGoal);
	G2EX(RagEffectorKick);
	G2EX(RagForceSolve);
	G2EX(RagPCJConstraint);
	G2EX(RagPCJGradientSpeed);
	G2EX(RemoveBolt);
	G2EX(RemoveBone);
	G2EX(RemoveGhoul2Model);
	G2EX(RemoveSurface);
	G2EX(SaveGhoul2Models);
	G2EX(SetAnimIndex);
	G2EX(SetBoneAnim);
	G2EX(SetBoneAnimIndex);
	G2EX(SetBoneAngles);
	G2EX(SetBoneAnglesIndex);
	G2EX(SetBoneAnglesMatrix);
	G2EX(SetBoneIKState);
	G2EX(SetGhoul2ModelFlags);
	G2EX(SetGhoul2ModelIndexes);
	G2EX(SetLodBias);
	//G2EX(SetModelIndexes);
	G2EX(SetNewOrigin);
	G2EX(SetRagDoll);
	G2EX(SetRootSurface);
	G2EX(SetShader);
	G2EX(SetSkin);
	G2EX(SetSurfaceOnOff);
	G2EX(SetTime);
	G2EX(StopBoneAnim);
	G2EX(StopBoneAnimIndex);
	G2EX(StopBoneAngles);
	G2EX(StopBoneAnglesIndex);
#ifdef _G2_GORE
	G2EX(AddSkinGore);
	G2EX(ClearSkinGore);
#endif

#ifdef G2_PERFORMANCE_ANALYSIS
	re.G2Time_ReportTimers = G2Time_ReportTimers;
	re.G2Time_ResetTimers = G2Time_ResetTimers;
#endif


}

} // namespace SPHOST_NAMESPACE
