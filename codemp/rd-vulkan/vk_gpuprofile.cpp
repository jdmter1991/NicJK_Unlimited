/*
===========================================================================
GPU frame timing per stage (r_gpuProfile)

Adapted from DevoJK's r_devoProfile (Dadunito/DevoJK, "DevoJK by Devoted", GPLv2, commit aeeedc2a7),
with NicJK's own stages (cooked world, BSP world, models, blended, sky, glow, bloom).

A timestamp is written into the frame's command buffer wherever the GPU's work moves from one stage
to the next (vk_gpuprof_mark), and read back when that command buffer comes round again: its fence
has been waited on by then, so nothing stalls. Times are averaged over r_gpuProfileWindow ms.

 r_gpuProfile 1: on screen.  2: on screen and one line to the console per window (for benchmark logs).
 Off (0) costs nothing: no query pool, no timestamps.
===========================================================================
*/
#include "tr_local.h"
#include "../rd-common/tr_font.h"

#define GP_QUERIES	1024

static VkQueryPool	gpPool[NUM_COMMAND_BUFFERS];
static int			gpCount[NUM_COMMAND_BUFFERS];
static bool			gpValid[NUM_COMMAND_BUFFERS];
static uint8_t		gpCat[NUM_COMMAND_BUFFERS][GP_QUERIES];
static int			gpSlot = -1;
static int			gpCur = GP_OTHER;
static double		gpPeriodNs = 1.0;
static double		gpSum[GP_COUNT], gpSumTotal;
static int			gpFrames;
static int			gpLastMs;
static double		gpShown[GP_COUNT], gpShownTotal;
static int			gpShownFrames;

static cvar_t *r_gpuProfile, *r_gpuProfileWindow;

static const char *gpNames[GP_COUNT] = {
	"2D, setup, other", "Cooked world", "Cooked world blended", "BSP world", "Models",
	"Blended / effects", "Sky", "Dynamic lights", "Refraction", "Glow", "Other views", "Bloom and gamma",
	"Soft particles depth"
};
static const char *gpShort[GP_COUNT] = {
	"other", "tworld", "tworldBlend", "bsp", "models", "blended", "sky", "dlights", "refract", "glow", "views", "post", "softDepth"
};

void vk_gpuprof_register( void )
{
	r_gpuProfile = ri.Cvar_Get( "r_gpuProfile", "0", CVAR_TEMP, "GPU time per frame stage (timestamp queries)\n 0: off\n 1: on screen\n 2: on screen and logged to the console" );
	r_gpuProfileWindow = ri.Cvar_Get( "r_gpuProfileWindow", "1000", CVAR_TEMP, "r_gpuProfile: averaging window in milliseconds" );
}

void vk_gpuprof_begin( void )
{
	gpSlot = -1;
	if ( !r_gpuProfile || !r_gpuProfile->integer || !qvkCreateQueryPool || !qvkCmdWriteTimestamp )
		return;
	const int slot = (int)( vk.cmd - vk.tess );
	if ( slot < 0 || slot >= NUM_COMMAND_BUFFERS )
		return;
	if ( gpPool[slot] == VK_NULL_HANDLE ) {
		VkPhysicalDeviceProperties props;
		qvkGetPhysicalDeviceProperties( vk.physical_device, &props );
		if ( props.limits.timestampPeriod <= 0.0f )
			return;
		gpPeriodNs = props.limits.timestampPeriod;
		VkQueryPoolCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
		info.queryType = VK_QUERY_TYPE_TIMESTAMP;
		info.queryCount = GP_QUERIES;
		if ( qvkCreateQueryPool( vk.device, &info, NULL, &gpPool[slot] ) != VK_SUCCESS ) {
			gpPool[slot] = VK_NULL_HANDLE;
			return;
		}
		gpCount[slot] = 0;
		gpValid[slot] = false;
	}
	// the last frame recorded in this command buffer (its fence was waited on in vk_begin_frame)
	if ( gpValid[slot] && gpCount[slot] > 1 ) {
		static uint64_t t[GP_QUERIES];
		const int n = gpCount[slot];
		if ( qvkGetQueryPoolResults( vk.device, gpPool[slot], 0, n, sizeof( uint64_t ) * n, t, sizeof( uint64_t ), VK_QUERY_RESULT_64_BIT ) == VK_SUCCESS ) {
			for ( int i = 1; i < n; i++ )
				gpSum[gpCat[slot][i]] += ( t[i] >= t[i - 1] ? (double)( t[i] - t[i - 1] ) : 0.0 ) * gpPeriodNs * 1e-6;
			gpSumTotal += ( t[n - 1] >= t[0] ? (double)( t[n - 1] - t[0] ) : 0.0 ) * gpPeriodNs * 1e-6;
			gpFrames++;
		}
	}
	gpValid[slot] = false;
	gpCount[slot] = 0;
	qvkCmdResetQueryPool( vk.cmd->command_buffer, gpPool[slot], 0, GP_QUERIES );	// outside any render pass
	gpSlot = slot;
	gpCur = GP_OTHER;
	vk_gpuprof_mark( GP_OTHER );
}

// from here on the GPU's work belongs to 'category' (no timestamp if it already does)
void vk_gpuprof_mark( int category )
{
	const int slot = gpSlot;
	if ( slot < 0 ) {
		gpCur = category;
		return;
	}
	if ( category == gpCur && gpCount[slot] > 0 )
		return;
	if ( gpCount[slot] >= GP_QUERIES - 1 )	// keep the last query for vk_gpuprof_end
		return;
	const int q = gpCount[slot]++;
	qvkCmdWriteTimestamp( vk.cmd->command_buffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, gpPool[slot], q );
	gpCat[slot][q] = (uint8_t)gpCur;
	gpCur = category;
}

int vk_gpuprof_category( void )
{
	return gpCur;
}

// the stage of a batch of the 3D view about to be drawn
int vk_gpuprof_surface_category( const shader_t *shader, int entityNum, int surfType )
{
	if ( backEnd.isGlowPass )
		return GP_GLOW;
	if ( backEnd.refractionFill )
		return GP_REFRACT;
	if ( backEnd.viewParms.portalView != PV_NONE || ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) )
		return GP_VIEWS;
	if ( shader->isSky )
		return GP_SKY;
	if ( surfType == SF_TWORLD )
		return shader->sort > SS_OPAQUE ? GP_TWORLD_BLEND : GP_TWORLD;
	if ( shader->sort > SS_OPAQUE )
		return GP_BLENDED;
	return entityNum == REFENTITYNUM_WORLD ? GP_BSP : GP_MODELS;
}

void vk_gpuprof_end( void )
{
	const int slot = gpSlot;
	if ( slot < 0 )
		return;
	if ( gpCount[slot] < GP_QUERIES ) {
		const int q = gpCount[slot]++;
		qvkCmdWriteTimestamp( vk.cmd->command_buffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, gpPool[slot], q );
		gpCat[slot][q] = (uint8_t)gpCur;
	}
	gpValid[slot] = true;
	gpSlot = -1;
}

// a frame recorded but not submitted (vk_resize_geometry_buffer): its timestamps are never written
void vk_gpuprof_discard( void )
{
	if ( gpSlot >= 0 )
		gpValid[gpSlot] = false;
	gpSlot = -1;
}

void vk_gpuprof_shutdown( void )
{
	for ( int i = 0; i < NUM_COMMAND_BUFFERS; i++ ) {
		if ( gpPool[i] != VK_NULL_HANDLE && qvkDestroyQueryPool )
			qvkDestroyQueryPool( vk.device, gpPool[i], NULL );
		gpPool[i] = VK_NULL_HANDLE;
		gpCount[i] = 0;
		gpValid[i] = false;
	}
	gpSlot = -1;
}

// front end, end of each frame: average the window and draw it on top of everything
void R_GpuProfileDraw( void )
{
	if ( !r_gpuProfile || !r_gpuProfile->integer ) {
		gpFrames = 0;
		gpSumTotal = 0.0;
		Com_Memset( gpSum, 0, sizeof( gpSum ) );
		gpShownFrames = 0;
		return;
	}
	const int now = ri.Milliseconds();
	const int window = r_gpuProfileWindow->integer > 100 ? r_gpuProfileWindow->integer : 100;
	if ( now - gpLastMs >= window && gpFrames > 0 ) {
		for ( int c = 0; c < GP_COUNT; c++ )
			gpShown[c] = gpSum[c] / gpFrames;
		gpShownTotal = gpSumTotal / gpFrames;
		gpShownFrames = gpFrames;
		if ( r_gpuProfile->integer >= 2 ) {
			char line[512];
			int len = Com_sprintf( line, sizeof( line ), "gpuprof frames %d total %.3f", gpShownFrames, gpShownTotal );
			for ( int c = 0; c < GP_COUNT && len < (int)sizeof( line ) - 32; c++ )
				len += Com_sprintf( line + len, sizeof( line ) - len, " %s %.3f", gpShort[c], gpShown[c] );
			ri.Printf( PRINT_ALL, "%s\n", line );
		}
		gpFrames = 0;
		gpSumTotal = 0.0;
		Com_Memset( gpSum, 0, sizeof( gpSum ) );
		gpLastMs = now;
	}
	static int font = 0;
	if ( !font )
		font = RE_RegisterFont( "ocr_a" );
	if ( !font || !tr.whiteShader )
		return;
	const float shade[4] = { 0.0f, 0.0f, 0.0f, 0.6f };
	const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	const float grey[4] = { 0.75f, 0.75f, 0.75f, 1.0f };
	const float gold[4] = { 0.95f, 0.75f, 0.35f, 1.0f };
	const float x = 8.0f, y0 = 120.0f, line = 13.0f, w = 250.0f;
	RE_SetColor( shade );
	RE_StretchPic( x - 4.0f, y0 - 4.0f, w, line * ( GP_COUNT + 2 ) + 6.0f, 0, 0, 1, 1, tr.whiteShader->index );
	RE_SetColor( NULL );
	RE_Font_DrawString( (int)x, (int)y0, va( "GPU per frame (%d frames)", gpShownFrames ), gold, font, -1, 0.45f );
	float y = y0 + line;
	for ( int c = 0; c < GP_COUNT; c++ ) {
		const double ms = gpShown[c];
		const double share = gpShownTotal > 0.0 ? 100.0 * ms / gpShownTotal : 0.0;
		RE_Font_DrawString( (int)x, (int)y, gpNames[c], grey, font, -1, 0.4f );
		RE_Font_DrawString( (int)( x + 150.0f ), (int)y, va( "%6.2f ms %3.0f%%", ms, share ), white, font, -1, 0.4f );
		y += line;
	}
	RE_Font_DrawString( (int)x, (int)y, "All", gold, font, -1, 0.4f );
	RE_Font_DrawString( (int)( x + 150.0f ), (int)y, va( "%6.2f ms", gpShownTotal ), gold, font, -1, 0.4f );
}
