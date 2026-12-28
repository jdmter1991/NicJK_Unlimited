// Native SWTOR effects on JA figures, see cg_swtorfx.h. The engine asks for SWTOR bones by name; here they are found on the JA skeleton.
#include "cg_local.h"
#include "cg_swtorfx.h"

#define SWFX_BONES		64
#define SWFX_LOST_TIME	500		// ms that an entity may be missing from the snapshots before its effects stop
#define SWFX_SPEED		2170.0f	// 7 SWTOR units per second, the speed of the game's own Dark Blast missile

typedef struct swfxBone_s {
	const char	*name, *bone;				// SWTOR's and JA's
	vec3_t		offset;						// in the JA bone's own frame, in JA units
	matrix3_t	axis;						// SWTOR's x, y and z in that frame
} swfxBone_t;

// Worked out from the base poses of the eight SWTOR body types fitted to the JA skeleton.
static const swfxBone_t swfxBones[] = {
	{ "VFX_Aim01", "thoracic", { -2.56f, -0.01f, -4.88f }, { { 0.998f, 0.000f, 0.062f }, { 0.062f, 0.000f, -0.998f }, { 0.000f, 1.000f, 0.000f } } },
	{ "head", "cranium", { -0.71f, 0.00f, 0.95f }, { { 0.991f, -0.017f, -0.136f }, { -0.017f, -1.000f, 0.000f }, { -0.136f, 0.002f, -0.991f } } },
	{ "vfx_chest", "thoracic", { -0.76f, -0.01f, 0.20f }, { { 0.998f, 0.000f, 0.062f }, { 0.062f, 0.000f, -0.998f }, { 0.000f, 1.000f, 0.000f } } },
	{ "leftweapon", "lhand", { 2.19f, 1.79f, 0.26f }, { { 0.206f, -0.923f, 0.325f }, { 0.945f, 0.274f, 0.178f }, { -0.254f, 0.270f, 0.929f } } },
	{ "vfx_hand_right", "rhand", { 1.72f, 0.03f, 0.50f }, { { 0.968f, -0.169f, 0.186f }, { 0.200f, 0.072f, -0.977f }, { 0.152f, 0.983f, 0.103f } } },
	{ "rightweapon", "rhand", { 2.31f, -1.56f, 0.50f }, { { -0.147f, -0.984f, -0.104f }, { 0.968f, -0.164f, 0.189f }, { -0.203f, -0.073f, 0.976f } } },
	// a lightsaber's own point, while no blade is drawn: at the emitter, y along the blade (the same on 324 sabers of SWTOR)
	{ "fx_saber", "rhand", { 3.37f, -1.18f, -4.57f }, { { -0.147f, -0.984f, -0.104f }, { 0.203f, 0.073f, -0.976f }, { 0.968f, -0.164f, 0.189f } } },
	{ "fx_saber_02", "lhand", { 3.51f, 0.39f, -4.57f }, { { 0.206f, -0.923f, 0.325f }, { 0.254f, -0.270f, -0.929f }, { 0.945f, 0.274f, 0.178f } } },
	{ "vfx_hand_left", "lhand", { 1.70f, 0.21f, 0.58f }, { { 0.943f, 0.279f, 0.179f }, { -0.256f, 0.268f, 0.929f }, { 0.211f, -0.922f, 0.324f } } },
	{ "vfx_elbow_left", "lradius", { 0.09f, -0.08f, 0.04f }, { { 1.000f, 0.005f, 0.008f }, { 0.007f, -0.947f, -0.321f }, { 0.005f, 0.321f, -0.947f } } },
	{ "vfx_head", "cranium", { 1.67f, -0.05f, -0.77f }, { { 0.991f, -0.017f, -0.136f }, { -0.017f, -1.000f, 0.000f }, { -0.136f, 0.002f, -0.991f } } },
	{ "rightwrist", "rhand", { 0.03f, 0.01f, 0.17f }, { { 0.969f, -0.167f, 0.183f }, { 0.197f, 0.072f, -0.978f }, { 0.151f, 0.983f, 0.103f } } },
	{ "leftwrist", "lhand", { 0.03f, 0.02f, 0.20f }, { { 0.944f, 0.279f, 0.179f }, { -0.255f, 0.268f, 0.929f }, { 0.211f, -0.922f, 0.324f } } },
	{ "vfx_shoulder_left", "lhumerus", { 0.75f, 0.55f, 0.47f }, { { 0.998f, -0.050f, -0.032f }, { -0.053f, -0.994f, -0.096f }, { -0.027f, 0.098f, -0.995f } } },
	{ "vfx_shoulder_right", "rhumerus", { 0.76f, -0.54f, 0.49f }, { { 0.998f, 0.050f, -0.034f }, { 0.053f, -0.995f, 0.085f }, { -0.029f, -0.087f, -0.996f } } },
	{ "fc_eye_right", "cranium", { 1.28f, -1.00f, -2.32f }, { { 1.000f, -0.017f, 0.000f }, { -0.017f, -1.000f, 0.000f }, { 0.000f, 0.000f, -1.000f } } },
	{ "vfx_elbow_right", "rradius", { 0.30f, 0.07f, 0.10f }, { { 1.000f, -0.005f, 0.011f }, { -0.006f, -0.996f, 0.090f }, { 0.011f, -0.090f, -0.996f } } },
	{ "vfx_knee_right", "rtibia", { 0.02f, 0.06f, 0.22f }, { { 1.000f, 0.005f, -0.006f }, { 0.004f, -1.000f, -0.002f }, { -0.007f, 0.002f, -1.000f } } },
	{ "vfx_knee_left", "ltibia", { 0.01f, 0.04f, 0.14f }, { { 1.000f, 0.000f, 0.003f }, { 0.000f, -1.000f, 0.003f }, { 0.003f, -0.003f, -1.000f } } },
	{ "vfx_neck", "cervical", { -0.16f, -0.01f, 1.30f }, { { 0.994f, 0.000f, -0.111f }, { 0.000f, -1.000f, 0.000f }, { -0.111f, 0.000f, -0.994f } } },
	{ "vfx_hip_right", "rfemurYZ", { -2.92f, -0.22f, -0.66f }, { { 0.999f, 0.015f, 0.050f }, { 0.015f, -1.000f, -0.003f }, { 0.050f, 0.003f, -0.999f } } },
	{ "vfx_hip_left", "lfemurYZ", { -2.96f, 0.26f, -0.78f }, { { 0.999f, -0.012f, 0.052f }, { -0.012f, -1.000f, 0.003f }, { 0.052f, -0.004f, -0.999f } } },
	{ "fc_eye_left", "cranium", { 1.32f, 0.94f, -2.32f }, { { 1.000f, -0.017f, 0.000f }, { -0.017f, -1.000f, 0.000f }, { 0.000f, 0.000f, -1.000f } } },
	{ "vfx_foot_right", "rtalus", { 3.14f, 0.17f, 0.46f }, { { 0.997f, 0.014f, 0.073f }, { 0.015f, -1.000f, -0.022f }, { 0.073f, 0.023f, -0.997f } } },
	{ "vfx_foot_left", "ltalus", { 2.94f, -0.02f, 0.79f }, { { 0.998f, -0.012f, 0.068f }, { -0.014f, -0.999f, 0.032f }, { 0.068f, -0.033f, -0.997f } } },
	{ "nameplate", "pelvis", { 23.53f, -0.01f, 0.08f }, { { 0.000f, 0.000f, -1.000f }, { 0.000f, -1.000f, 0.000f }, { -1.000f, 0.000f, 0.000f } } },
	{ "vfx_jetpack_heel_right", "rtalus", { -0.46f, 0.20f, -2.79f }, { { 0.812f, -0.001f, 0.584f }, { 0.584f, 0.011f, -0.812f }, { -0.005f, 1.000f, 0.009f } } },
	{ "camera", "pelvis", { 23.53f, -0.01f, 0.08f }, { { 0.000f, 0.000f, -1.000f }, { 0.000f, -1.000f, 0.000f }, { -1.000f, 0.000f, 0.000f } } },
	{ "vfx_tail", "pelvis", { 3.93f, -0.01f, 3.86f }, { { 1.000f, 0.000f, 0.000f }, { 0.000f, 0.000f, -1.000f }, { 0.000f, 1.000f, 0.000f } } },
	{ "vfx_jetpack_heel_left", "ltalus", { -0.05f, -0.01f, -2.90f }, { { 0.819f, 0.006f, 0.573f }, { 0.573f, -0.051f, -0.818f }, { 0.024f, 0.999f, -0.046f } } },
	{ "vfx_jetpack_back", "thoracic", { -0.44f, -0.01f, 4.34f }, { { 0.000f, -1.000f, 0.000f }, { 1.000f, 0.000f, 0.000f }, { 0.000f, 0.000f, 1.000f } } },
	{ "socket_pistol_right", "rfemurYZ", { -0.30f, -3.88f, -2.80f }, { { 0.055f, 0.997f, -0.056f }, { 0.998f, -0.056f, -0.012f }, { -0.016f, -0.055f, -0.998f } } },
	{ "vfx_belt_back_left", "pelvis", { 6.04f, 3.04f, 2.84f }, { { 0.000f, 0.882f, -0.472f }, { 1.000f, 0.000f, 0.000f }, { 0.000f, -0.472f, -0.882f } } },
	{ "socket_saber_right", "pelvis", { 0.53f, 6.65f, 0.46f }, { { -0.154f, -0.988f, -0.006f }, { -0.053f, 0.014f, -0.999f }, { 0.987f, -0.154f, -0.054f } } },
	{ "socket_pistol_left", "lfemurYZ", { -0.33f, 3.61f, -2.78f }, { { -0.061f, 0.996f, -0.064f }, { 0.998f, 0.059f, -0.024f }, { -0.020f, -0.065f, -0.998f } } },
	{ "socket_weapon_back_right", "thoracic", { 10.51f, -4.05f, 4.88f }, { { -0.001f, 0.001f, -1.000f }, { 0.008f, 1.000f, 0.000f }, { 1.000f, -0.008f, -0.001f } } },
	{ "socket_weapon_back_left", "thoracic", { 5.79f, 8.00f, 5.12f }, { { 0.001f, -0.042f, -0.999f }, { -1.000f, 0.000f, -0.001f }, { 0.000f, 0.999f, -0.042f } } },
	{ "LeftThumbFinger1", "l_d1_j1", { 0.75f, -0.03f, -0.07f }, { { 0.898f, -0.115f, -0.426f }, { 0.372f, 0.715f, 0.592f }, { 0.236f, -0.690f, 0.684f } } },
	{ "RightThumbFinger1", "r_d1_j1", { 0.73f, 0.01f, -0.07f }, { { 0.888f, 0.180f, -0.424f }, { -0.435f, 0.632f, -0.642f }, { 0.152f, 0.754f, 0.639f } } },
	{ "LeftIndexFinger1", "l_d2_j2", { 0.09f, 0.12f, 0.03f }, { { 0.981f, 0.012f, -0.192f }, { 0.191f, 0.051f, 0.980f }, { 0.022f, -0.999f, 0.048f } } },
	{ "RightIndexFinger1", "r_d2_j2", { 0.10f, -0.11f, 0.04f }, { { 0.975f, -0.091f, -0.201f }, { -0.208f, -0.075f, -0.975f }, { 0.074f, 0.993f, -0.092f } } },
	{ "LeftThumbFinger2", "l_d1_j2", { 0.31f, 0.06f, -0.42f }, { { 0.877f, -0.221f, -0.427f }, { 0.473f, 0.234f, 0.850f }, { -0.088f, -0.947f, 0.309f } } },
	{ "RightThumbFinger2", "r_d1_j2", { 0.26f, -0.02f, -0.45f }, { { 0.854f, 0.231f, -0.466f }, { -0.499f, 0.113f, -0.859f }, { -0.146f, 0.966f, 0.212f } } },
	{ "LeftIndexFinger", "l_d2_j1", { 0.23f, 0.10f, -0.04f }, { { 0.999f, 0.019f, 0.039f }, { -0.039f, 0.042f, 0.998f }, { 0.017f, -0.999f, 0.043f } } },
	{ "RightIndexFinger", "r_d2_j1", { 0.24f, -0.06f, -0.02f }, { { 0.999f, -0.040f, 0.027f }, { 0.022f, -0.106f, -0.994f }, { 0.042f, 0.994f, -0.105f } } },
	{ "LeftIndexFinger2", "l_d2_j2", { 0.89f, 0.14f, -0.12f }, { { 0.874f, -0.005f, -0.486f }, { 0.486f, 0.052f, 0.873f }, { 0.021f, -0.999f, 0.048f } } },
	{ "RightIndexFinger2", "r_d2_j2", { 0.90f, -0.19f, -0.12f }, { { 0.862f, -0.110f, -0.494f }, { -0.501f, -0.043f, -0.865f }, { 0.074f, 0.993f, -0.093f } } },
	{ "LeftMiddleFinger", "l_d4_j1", { 0.15f, -0.64f, 0.17f }, { { 0.999f, 0.038f, -0.033f }, { 0.033f, 0.004f, 0.999f }, { 0.038f, -0.999f, 0.003f } } },
	{ "RightMiddleFinger", "r_d4_j1", { 0.26f, 0.63f, 0.12f }, { { 0.995f, -0.034f, -0.090f }, { -0.095f, -0.207f, -0.974f }, { 0.014f, 0.978f, -0.209f } } },
	{ "LeftMiddleFinger1", "l_d4_j2", { 0.17f, -0.58f, 0.26f }, { { 0.977f, 0.064f, 0.206f }, { -0.208f, 0.029f, 0.978f }, { 0.057f, -0.997f, 0.042f } } },
	{ "RightMiddleFinger1", "r_d4_j2", { 0.33f, 0.58f, 0.22f }, { { 0.979f, -0.133f, 0.155f }, { 0.132f, -0.166f, -0.977f }, { 0.156f, 0.977f, -0.145f } } },
	{ "LeftMiddleFinger2", "l_d4_j2", { 1.01f, -0.52f, 0.44f }, { { 0.997f, 0.054f, -0.054f }, { 0.052f, 0.045f, 0.998f }, { 0.056f, -0.998f, 0.042f } } },
	{ "RightMiddleFinger2", "r_d4_j2", { 1.16f, 0.46f, 0.35f }, { { 0.979f, -0.173f, -0.104f }, { -0.127f, -0.126f, -0.984f }, { 0.157f, 0.977f, -0.146f } } },
	{ "LeftRingFinger2", "l_d4_j2", { 0.85f, 0.24f, 0.34f }, { { 0.970f, -0.040f, 0.239f }, { -0.230f, 0.159f, 0.960f }, { -0.076f, -0.986f, 0.145f } } },
	{ "RightRingFinger2", "r_d4_j2", { 0.79f, -0.27f, 0.39f }, { { 0.979f, -0.038f, 0.198f }, { 0.197f, -0.019f, -0.980f }, { 0.041f, 0.999f, -0.011f } } },
	{ "LeftPinkFinger1", "l_d4_j2", { 0.11f, 0.86f, -0.41f }, { { 0.909f, -0.191f, 0.371f }, { -0.318f, 0.258f, 0.912f }, { -0.270f, -0.947f, 0.174f } } },
	{ "RightPinkFinger1", "r_d4_j2", { -0.01f, -0.90f, -0.37f }, { { 0.953f, 0.107f, 0.283f }, { 0.264f, 0.158f, -0.951f }, { -0.146f, 0.982f, 0.123f } } },
	{ "LeftPinkFinger2", "l_d4_j2", { 0.79f, 0.71f, -0.13f }, { { 0.950f, -0.233f, 0.206f }, { -0.154f, 0.221f, 0.963f }, { -0.270f, -0.947f, 0.174f } } },
	{ "RightPinkFinger2", "r_d4_j2", { 0.69f, -0.82f, -0.16f }, { { 0.985f, 0.132f, 0.112f }, { 0.094f, 0.137f, -0.986f }, { -0.146f, 0.982f, 0.123f } } },
	{ "Pelvis", "pelvis", { 3.93f, -0.01f, -0.19f }, { { 1.000f, 0.000f, 0.000f }, { 0.000f, 0.000f, -1.000f }, { 0.000f, 1.000f, 0.000f } } },
	{ "Root", "pelvis", { 3.93f, -0.01f, -0.19f }, { { 0.000f, 0.000f, -1.000f }, { 1.000f, 0.000f, 0.000f }, { 0.000f, -1.000f, 0.000f } } },	// where Pelvis is, 1.1 to 1.3 m up; only Bip01 is on the ground
	{ "LowerBack", "lower_lumbar", { -0.59f, -0.01f, -0.19f }, { { 1.000f, 0.000f, 0.000f }, { 0.000f, 0.000f, -1.000f }, { 0.000f, 1.000f, 0.000f } } },
	{ "LeftCollar", "lclavical", { 1.24f, -0.10f, 1.10f }, { { 0.973f, 0.194f, -0.123f }, { 0.192f, -0.981f, -0.029f }, { -0.126f, 0.004f, -0.992f } } },
	{ "RightCollar", "rclavical", { 1.26f, 0.10f, 1.10f }, { { 0.973f, -0.194f, -0.123f }, { -0.192f, -0.981f, 0.029f }, { -0.126f, -0.004f, -0.992f } } },
	{ "LeftUlna", "lradiusX", { -4.06f, -0.00f, 0.08f }, { { 1.000f, 0.000f, 0.017f }, { 0.005f, -0.947f, -0.322f }, { 0.016f, 0.322f, -0.947f } } },
	{ "RightUlna", "rradiusX", { -4.07f, 0.07f, 0.10f }, { { 1.000f, -0.005f, 0.011f }, { -0.006f, -0.996f, 0.090f }, { 0.011f, -0.090f, -0.996f } } },
	{ "LeftToe", "ltalus", { 4.93f, -0.08f, 0.81f }, { { 0.758f, 0.004f, 0.652f }, { -0.652f, 0.025f, 0.758f }, { -0.013f, -1.000f, 0.021f } } },
	{ "RightToe", "rtalus", { 5.19f, 0.21f, 0.24f }, { { 0.755f, -0.004f, 0.655f }, { -0.655f, -0.029f, 0.755f }, { 0.016f, -1.000f, -0.025f } } },
};

// Bones without a place of their own above. NULL is the ground point. Which bone comes closest is a choice, not SWTOR data.
static const char *swfxLike[][2] = {
	{ "FxRoot", NULL }, { "vfx_groundbone", NULL }, { "master", NULL }, { "bip01", NULL }, { "bip_01", NULL }, { "vfx_root", NULL }, { "grannyrootbone", NULL },
	{ "righthand", "rightwrist" }, { "lefthand", "leftwrist" }, { "chest", "vfx_chest" }, { "chest1", "vfx_chest" }, { "chest2", "vfx_chest" },
	{ "leftelbow", "vfx_elbow_left" }, { "rightelbow", "vfx_elbow_right" }, { "leftshoulder", "vfx_shoulder_left" }, { "rightshoulder", "vfx_shoulder_right" },
	{ "leftknee", "vfx_knee_left" }, { "rightknee", "vfx_knee_right" }, { "lefthip", "vfx_hip_left" }, { "righthip", "vfx_hip_right" },
	{ "leftankle", "vfx_foot_left" }, { "rightankle", "vfx_foot_right" }, { "neck", "vfx_neck" }, { "neck1", "vfx_neck" },
	{ "rootspine", "pelvis" }, { "fx_chest", "vfx_chest" },
	// points of weapons, when a figure is asked for them
	{ "fx_saber_01", "fx_saber" }, { "fx_saber01", "fx_saber" }, { "fx_saber02", "fx_saber_02" },
	{ "fx_clash", "vfx_aim01" },
};

typedef struct swfxSide_s {
	qboolean		used, detached;
	swfxAnchor_t	at;
	int				lost;						// when it was last seen
	void			*ghoul2;					// what the bolts below belong to
	short			row[SWFX_BONES], bolt[SWFX_BONES];	// row: -1 = the ground point, -2 = no such bone
	int				known;
} swfxSide_t;

typedef struct swfxSlot_s {
	int				inst, serial;
	swfxSide_t		side[2];
	int				aim;						// "target_ground": the row that stands for the target's ground point, -1 = none
	const char		*hand;						// "caster_hand": "left" or "right", NULL = as the file says
	qboolean		carried;					// the preview of a missile that has no way of its own
	vec3_t			from, to;
	int				start, arrive;
	qboolean		mapPlacement;
	matrix3_t		mapAxes;					// SWTOR basis in JA space, including signed local scale
} swfxSlot_t;

static swfxSlot_t	swfxSlots[SWFX_MAX_ACTIVE];
static int			swfxSerial;
static struct { char name[64], path[MAX_QPATH * 2], ground[32]; int fx; } swfxAlias[512];
static int			swfxAliases = -1;

static qboolean CG_SwtorFx_EngineHas( int level ) {
	static int	has = -1;
	if ( has < 0 ) {
		char buf[16];
		trap->Cvar_VariableStringBuffer( "nicjk_cgext", buf, sizeof( buf ) );
		has = atoi( buf );
	}
	return has >= level ? qtrue : qfalse;
}
static qboolean CG_SwtorFx_Engine( void ) { return CG_SwtorFx_EngineHas( 2 ); }

// cg_swtorFX is a cvar of the engine, and with cg_noFX 5 no effect is drawn at all. Nothing remembers the answer, so both can change within a map.
qboolean CG_SwtorFx_On( void ) {
	char buf[16];
	if ( !CG_SwtorFx_Engine() || cg_noFX.integer == 5 ) return qfalse;
	trap->Cvar_VariableStringBuffer( "cg_swtorFX", buf, sizeof( buf ) );
	return atoi( buf ) ? qtrue : qfalse;
}

const swfxShare_t *CG_SwtorFx_Share( void ) {
	static const swfxShare_t shares[] = { { 0, 0, 1000 }, { 3000, 1, 1000 }, { 5000, 2, 1500 }, { 8000, 3, 2500 }, { 10000, 4, 4000 } };
	char buf[16];
	trap->Cvar_VariableStringBuffer( "cg_swtorFXQuality", buf, sizeof( buf ) );
	return &shares[Com_Clampi( 0, ARRAY_LEN( shares ) - 1, atoi( buf ) )];
}

// ---------------------------------------------------------------- names
static void CG_SwtorFx_ReadAliases( void ) {			// lines of "name path [target_ground=bone]"
	static char		text[65536];
	fileHandle_t	f;
	const char		*p = text;
	int				len = trap->FS_Open( "ext_data/swtorfx.cfg", &f, FS_READ );

	swfxAliases = 0;
	if ( !f ) return;
	if ( len >= (int)sizeof( text ) ) {
		trap->Print( S_COLOR_YELLOW "ext_data/swtorfx.cfg is too long\n" );
		len = sizeof( text ) - 1;
	}
	trap->FS_Read( text, len, f );
	trap->FS_Close( f );
	text[len] = 0;
	COM_BeginParseSession( "ext_data/swtorfx.cfg" );
	while ( 1 ) {
		const char *t = COM_ParseExt( &p, qtrue );
		if ( !*t ) break;
		if ( swfxAliases == (int)ARRAY_LEN( swfxAlias ) ) {
			trap->Print( S_COLOR_YELLOW "ext_data/swtorfx.cfg: more than %i names, the rest is left out\n", swfxAliases );
			break;
		}
		Q_strncpyz( swfxAlias[swfxAliases].name, t, sizeof( swfxAlias[0].name ) );
		t = COM_ParseExt( &p, qfalse );
		if ( !*t ) {
			trap->Print( S_COLOR_YELLOW "ext_data/swtorfx.cfg: %s has no path\n", swfxAlias[swfxAliases].name );
			continue;
		}
		Q_strncpyz( swfxAlias[swfxAliases].path, t, sizeof( swfxAlias[0].path ) );
		while ( *( t = COM_ParseExt( &p, qfalse ) ) ) {
			if ( !Q_stricmpn( t, "target_ground=", 14 ) ) Q_strncpyz( swfxAlias[swfxAliases].ground, t + 14, sizeof( swfxAlias[0].ground ) );
			else trap->Print( S_COLOR_YELLOW "ext_data/swtorfx.cfg: %s: unknown word %s\n", swfxAlias[swfxAliases].name, t );
		}
		swfxAliases++;
	}
}

int CG_SwtorFx_Register( const char *name ) {
	int i, fx;
	if ( !name || !*name || !CG_SwtorFx_On() ) return 0;
	if ( swfxAliases < 0 ) CG_SwtorFx_ReadAliases();
	for ( i = 0; i < swfxAliases; i++ ) {
		if ( !Q_stricmp( swfxAlias[i].name, name ) ) {
			name = swfxAlias[i].path;
			break;
		}
	}
	fx = trap->ext.SWTORFX_Register( name );
	for ( i = 0; i < swfxAliases; i++ ) {			// the effect itself has the word, however it is named
		if ( swfxAlias[i].ground[0] && !Q_stricmp( swfxAlias[i].path, name ) ) swfxAlias[i].fx = fx;
	}
	return fx;
}

// ---------------------------------------------------------------- places
static int CG_SwtorFx_Row( const char *bone ) {
	int i;
	for ( i = 0; i < (int)ARRAY_LEN( swfxLike ); i++ ) {
		if ( !Q_stricmp( swfxLike[i][0], bone ) ) {
			if ( !swfxLike[i][1] ) return -1;
			bone = swfxLike[i][1];
			break;
		}
	}
	for ( i = 0; i < (int)ARRAY_LEN( swfxBones ); i++ ) {
		if ( !Q_stricmp( swfxBones[i].name, bone ) ) return i;
	}
	return -2;
}

// "target_ground": some flights of cutscenes end between the feet of a stand-in, and half of their arcs would run below the floor
static int CG_SwtorFx_Aim( const char *bone ) {
	const int row = CG_SwtorFx_Row( bone );
	if ( row == -2 ) trap->Print( S_COLOR_YELLOW "target_ground: there is no place %s\n", bone );
	return row < 0 ? -1 : row;
}

// "caster_hand": the same place on the hand that casts: vfx_hand_right -> vfx_hand_left, RightWrist -> LeftWrist, and the fingers
static const char *CG_SwtorFx_Hand( const char *bone, const char *hand ) {
	static char	other[64];
	const char	*from = hand[0] == 'l' ? "right" : "left", *at = Q_stristr( bone, from );
	if ( !at || ( !Q_stristr( bone, "hand" ) && !Q_stristr( bone, "wrist" ) && !Q_stristr( bone, "finger" ) ) ) return bone;
	Com_sprintf( other, sizeof( other ), "%.*s%s%s", (int)( at - bone ), bone, hand, at + strlen( from ) );
	return CG_SwtorFx_Row( other ) >= 0 ? other : bone;
}

static qboolean CG_SwtorFx_IsFigure( const centity_t *cent ) {
	return ( cent->ghoul2 && ( cent->currentState.eType == ET_PLAYER || cent->currentState.eType == ET_NPC ) ) ? qtrue : qfalse;
}

// The ground point of an entity, or of a figure that would stand at a point. SWTOR figures have x to their left, y up and look along z.
static void CG_SwtorFx_Ground( const swfxAnchor_t *a, vec3_t origin, matrix3_t axis ) {
	const centity_t	*cent = a->entity >= 0 ? &cg_entities[a->entity] : NULL;
	vec3_t			angles, look[3];

	if ( !cent ) {
		VectorCopy( a->origin, origin );
		VectorCopy( a->angles, angles );
	} else {
		VectorCopy( cent->lerpOrigin, origin );
		VectorCopy( cent->lerpAngles, angles );
		if ( CG_SwtorFx_IsFigure( cent ) ) {
			origin[2] += DEFAULT_MINS_2 * ( cent->modelScale[2] ? cent->modelScale[2] : 1.0f );
			angles[PITCH] = angles[ROLL] = 0;
		}
	}
	AnglesToAxis( angles, look );
	VectorCopy( look[1], axis[0] );
	VectorCopy( look[2], axis[1] );
	VectorCopy( look[0], axis[2] );
}

// Figures with a skeleton of their own (droids, creatures, ROTS fighters) have none of the bones above. Without these an effect would end between
// their feet. The place is that of the first bone or tag that the model has, else a point on its body: parts of its height above the ground, and to its left.
#define SWFX_STAND_IN	0x10000
static const struct { const char *bone, *others[4]; float up, left; } swfxStandIns[] = {
	{ "thoracic",		{ "spine3_g", "upper_spine", "*chestg", "*torso" },		0.62f, 0 },
	{ "cranium",		{ "head_g", "head_bone", "*head_eyes", "*head_top" },	0.92f, 0 },
	{ "cervical",		{ "neck_g", "neck_mid", "*neckg" },						0.82f, 0 },
	{ "lower_lumbar",	{ "spine1_g", "lower_spine", "*gutg" },					0.52f, 0 },
	{ "pelvis",			{ "root_pelvis_g", "hip_bone" },						0.48f, 0 },
	{ "lclavical",		{ "clav_L_g", "shoulder_L_g", "L_shoulder_bone" },		0.75f, 0.08f },
	{ "rclavical",		{ "clav_R_g", "shoulder_R_g", "R_shoulder_bone" },		0.75f, -0.08f },
	{ "lhumerus",		{ "shoulder_L_g", "L_upper_arm", "*shldr_l" },			0.74f, 0.12f },
	{ "rhumerus",		{ "shoulder_R_g", "R_upper_arm", "*shldr_r" },			0.74f, -0.12f },
	{ "lradius",		{ "elbow_L_g", "L_lower_arm", "*l_arm_elbow" },			0.6f, 0.17f },
	{ "rradius",		{ "elbow_R_g", "R_lower_arm", "*r_arm_elbow" },			0.6f, -0.17f },
	{ "lradiusX",		{ "forearmTwist_L_g", "wrist_L_g", "L_lower_arm" },		0.55f, 0.18f },
	{ "rradiusX",		{ "forearmTwist_R_g", "wrist_R_g", "R_lower_arm" },		0.55f, -0.18f },
	{ "lhand",			{ "wrist_L_g", "L_hand_bone", "*l_hand" },				0.48f, 0.2f },
	{ "rhand",			{ "wrist_R_g", "R_hand_bone", "*r_hand" },				0.48f, -0.2f },
	{ "lfemurYZ",		{ "hip_L_g", "L_thigh", "*hip_l" },						0.48f, 0.08f },
	{ "rfemurYZ",		{ "hip_R_g", "R_thigh", "*hip_r" },						0.48f, -0.08f },
	{ "ltibia",			{ "knee_L_g", "L_calve", "*hips_l_knee" },				0.27f, 0.08f },
	{ "rtibia",			{ "knee_R_g", "R_calve", "*hips_r_knee" },				0.27f, -0.08f },
	{ "ltalus",			{ "ankle_L_g", "L_foot_bone", "*l_leg_foot" },			0.04f, 0.08f },
	{ "rtalus",			{ "ankle_R_g", "R_foot_bone", "*r_leg_foot" },			0.04f, -0.08f },
	{ "l_d1",			{ "thumb1_L_g", "L_thumb_base", "wrist_L_g", "*l_hand" },	0.46f, 0.2f },
	{ "r_d1",			{ "thumb1_R_g", "R_thumb_base", "wrist_R_g", "*r_hand" },	0.46f, -0.2f },
	{ "l_d2",			{ "index1_L_g", "L_index_base", "wrist_L_g", "*l_hand" },	0.44f, 0.2f },
	{ "r_d2",			{ "index1_R_g", "R_index_base", "wrist_R_g", "*r_hand" },	0.44f, -0.2f },
	{ "l_d4",			{ "middle1_L_g", "L_mid_base", "wrist_L_g", "*l_hand" },	0.44f, 0.2f },
	{ "r_d4",			{ "middle1_R_g", "R_mid_base", "wrist_R_g", "*r_hand" },	0.44f, -0.2f },
};

static int CG_SwtorFx_StandIn( int row ) {
	const char	*bone = swfxBones[row].bone;
	const int	finger = ( bone[1] == '_' && bone[2] == 'd' ) ? 4 : 0;		// all joints of a finger share a line
	int			i;
	for ( i = 0; i < (int)ARRAY_LEN( swfxStandIns ); i++ ) {
		if ( finger ? !Q_stricmpn( swfxStandIns[i].bone, bone, finger ) : !Q_stricmp( swfxStandIns[i].bone, bone ) ) return i;
	}
	return 0;
}

// The bolt of a place, marked when it is that of another bone, or -1 for a point on the body.
static int CG_SwtorFx_Bolt( centity_t *cent, int row ) {
	int i, line, bolt = trap->G2API_AddBolt( cent->ghoul2, 0, swfxBones[row].bone );
	if ( bolt >= 0 ) return bolt;
	line = CG_SwtorFx_StandIn( row );
	for ( i = 0; i < (int)ARRAY_LEN( swfxStandIns[line].others ) && swfxStandIns[line].others[i]; i++ ) {
		bolt = trap->G2API_AddBolt( cent->ghoul2, 0, swfxStandIns[line].others[i] );
		if ( bolt >= 0 ) return bolt | SWFX_STAND_IN;
	}
	return -1;
}

// Axes of a stand-in are those of the figure: how the other bone is turned is not known.
static qboolean CG_SwtorFx_StandInPlace( centity_t *cent, int row, int bolt, vec3_t origin, matrix3_t axis ) {
	const int		line = CG_SwtorFx_StandIn( row ), solid = cent->currentState.solid;
	float			height = ( DEFAULT_MAXS_2 - DEFAULT_MINS_2 ) * ( cent->modelScale[2] ? cent->modelScale[2] : 1.0f );
	swfxAnchor_t	a;
	mdxaBone_t		m;

	memset( &a, 0, sizeof( a ) );
	a.entity = cent->currentState.number;
	CG_SwtorFx_Ground( &a, origin, axis );
	if ( bolt >= 0 ) {
		if ( !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt & ~SWFX_STAND_IN, &m, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) ) return qfalse;
		BG_GiveMeVectorFromMatrix( &m, ORIGIN, origin );
		return qtrue;
	}
	if ( solid && solid != SOLID_BMODEL ) height = ( ( solid >> 16 ) & 255 ) - 32 + ( ( solid >> 8 ) & 255 );	// as CG_Trace unpacks it
	VectorMA( origin, height * swfxStandIns[line].up, axis[1], origin );
	VectorMA( origin, height * swfxStandIns[line].left, axis[0], origin );
	return qtrue;
}

// ---------------------------------------------------------------- the blades
// What hangs on a lightsaber is where the game draws its blade in this very frame: CG_AddSaberBlade tells it, in the hand and thrown.
#define SWFX_BLADES	3							// of each hand that are kept
typedef struct swfxBlade_s {
	int			time;							// of the frame that drew it
	vec3_t		base, dir, side;
} swfxBlade_t;
static swfxBlade_t	swfxBlades[MAX_GENTITIES][MAX_SABERS][SWFX_BLADES];

void CG_SwtorFx_Blade( int entity, int saber, int blade, const vec3_t base, const vec3_t dir, const vec3_t side ) {
	swfxBlade_t	*b;
	if ( entity < 0 || entity >= MAX_GENTITIES || saber < 0 || saber >= MAX_SABERS || blade < 0 || blade >= SWFX_BLADES ) return;
	b = &swfxBlades[entity][saber][blade];
	b->time = cg.time;
	VectorCopy( base, b->base );
	VectorCopy( dir, b->dir );
	VectorCopy( side, b->side );
}

// fx_saber is the first blade; fx_saber_02 the other end of a staff, else the saber in the left hand
static qboolean CG_SwtorFx_BladePlace( const centity_t *cent, const char *name, vec3_t origin, matrix3_t axis ) {
	const swfxBlade_t	*mine = swfxBlades[cent->currentState.number][0], *b = &mine[0];

	if ( Q_stricmpn( name, "fx_saber", 8 ) ) return qfalse;
	if ( name[8] ) b = mine[1].time == cg.time ? &mine[1] : &swfxBlades[cent->currentState.number][1][0];
	if ( !cg.time || b->time != cg.time ) return qfalse;
	VectorCopy( b->base, origin );
	VectorCopy( b->dir, axis[1] );
	VectorMA( b->side, -DotProduct( b->side, b->dir ), b->dir, axis[0] );
	if ( VectorNormalize( axis[0] ) < 0.1f ) PerpendicularVector( axis[0], axis[1] );
	CrossProduct( axis[0], axis[1], axis[2] );
	return qtrue;
}

static qboolean CG_SwtorFx_BoltPlace( centity_t *cent, int row, int bolt, vec3_t origin, matrix3_t axis ) {
	const swfxBone_t	*b = &swfxBones[row];
	mdxaBone_t			m;
	vec3_t				c[3];
	int					i, k;

	if ( CG_SwtorFx_BladePlace( cent, b->name, origin, axis ) ) return qtrue;
	if ( bolt < 0 || ( bolt & SWFX_STAND_IN ) ) return CG_SwtorFx_StandInPlace( cent, row, bolt, origin, axis );
	if ( !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, bolt, &m, cent->turAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) ) {
		return qfalse;
	}
	for ( i = 0; i < 3; i++ ) {					// the function hands out the bone's columns turned
		c[0][i] = m.matrix[i][1];
		c[1][i] = -m.matrix[i][0];
		c[2][i] = m.matrix[i][2];
		origin[i] = m.matrix[i][3];
	}
	for ( k = 0; k < 3; k++ ) {
		VectorMA( origin, b->offset[k] * ( cent->modelScale[k] ? cent->modelScale[k] : 1.0f ), c[k], origin );
		for ( i = 0; i < 3; i++ ) axis[k][i] = c[0][i] * b->axis[k][0] + c[1][i] * b->axis[k][1] + c[2][i] * b->axis[k][2];
	}
	return qtrue;
}

qboolean CG_SwtorFx_Bone( int entity, const char *bone, vec3_t origin, matrix3_t axis ) {
	centity_t	*cent;
	int			row = CG_SwtorFx_Row( bone );

	if ( entity < 0 || entity >= MAX_GENTITIES || row == -2 ) return qfalse;
	cent = &cg_entities[entity];
	if ( row == -1 ) {
		swfxAnchor_t a;
		memset( &a, 0, sizeof( a ) );
		a.entity = entity;
		CG_SwtorFx_Ground( &a, origin, axis );
		return qtrue;
	}
	return CG_SwtorFx_IsFigure( cent ) ? CG_SwtorFx_BoltPlace( cent, row, CG_SwtorFx_Bolt( cent, row ), origin, axis ) : qfalse;
}

static void CG_SwtorFx_PlaceSide( swfxSlot_t *s, qboolean target ) {
	swfxSide_t	*side = &s->side[target];
	centity_t	*cent = side->at.entity >= 0 ? &cg_entities[side->at.entity] : NULL;
	const char	*name;
	vec3_t		origin;
	matrix3_t	axis;
	int			i;

	if ( s->mapPlacement ) {
		trap->ext.SWTORFX_Place( s->inst, target, -1, side->at.origin, s->mapAxes );
		return;
	}
	CG_SwtorFx_Ground( &side->at, origin, axis );
	trap->ext.SWTORFX_Place( s->inst, target, -1, origin, axis );
	if ( !cent || !CG_SwtorFx_IsFigure( cent ) ) return;
	if ( side->ghoul2 != cent->ghoul2 ) {		// a new model: the bolts are other ones
		side->ghoul2 = cent->ghoul2;
		side->known = 0;
	}
	for ( i = 0; i < SWFX_BONES && ( name = trap->ext.SWTORFX_Bone( s->inst, target, i ) ) != NULL; i++ ) {
		if ( i >= side->known ) {
			side->row[i] = CG_SwtorFx_Row( s->hand && !target ? CG_SwtorFx_Hand( name, s->hand ) : name );
			if ( side->row[i] == -1 && target ) side->row[i] = s->aim;
			side->bolt[i] = side->row[i] >= 0 ? CG_SwtorFx_Bolt( cent, side->row[i] ) : -1;
			side->known = i + 1;
		}
		if ( side->row[i] >= 0 && CG_SwtorFx_BoltPlace( cent, side->row[i], side->bolt[i], origin, axis ) ) {
			trap->ext.SWTORFX_Place( s->inst, target, i, origin, axis );
		}
	}
	// some effects shine on the body itself; one's own is not seen in first person. A vehicle keeps its pose for hits at another level of detail
	if ( CG_SwtorFx_EngineHas( 3 ) && cent->currentState.NPC_class != CLASS_VEHICLE && ( cg.renderingThirdPerson || side->at.entity != cg.predictedPlayerState.clientNum ) ) {
		trap->ext.SWTORFX_Figure( s->inst, target, cent->ghoul2, cent->turAngles, cent->lerpOrigin, cent->modelScale, cg.time );
	}
}

// ---------------------------------------------------------------- playing
static swfxSlot_t *CG_SwtorFx_Slot( int handle ) {
	swfxSlot_t *s;
	if ( handle <= 0 ) return NULL;
	s = &swfxSlots[( handle - 1 ) % SWFX_MAX_ACTIVE];
	return s->inst && s->serial == handle ? s : NULL;
}

int CG_SwtorFx_Play( int fx, const swfxAnchor_t *caster, const swfxAnchor_t *target, int startTime, int seed ) {
	swfxSlot_t	*s;
	int			i;

	if ( !fx || !caster || !CG_SwtorFx_On() || caster->entity >= MAX_GENTITIES || ( target && target->entity >= MAX_GENTITIES ) ) return 0;
	for ( i = 0; i < SWFX_MAX_ACTIVE && swfxSlots[i].inst; i++ );
	if ( i == SWFX_MAX_ACTIVE ) return 0;
	s = &swfxSlots[i];
	memset( s, 0, sizeof( *s ) );
	s->inst = trap->ext.SWTORFX_Play( fx, startTime, seed );
	if ( !s->inst ) return 0;
	swfxSerial = ( swfxSerial + 1 ) & 0xFFFFF;
	s->serial = swfxSerial * SWFX_MAX_ACTIVE + i + 1;
	s->start = startTime;
	s->aim = -1;
	for ( i = 0; i < swfxAliases; i++ ) {
		if ( swfxAlias[i].ground[0] && swfxAlias[i].fx == fx ) s->aim = CG_SwtorFx_Aim( swfxAlias[i].ground );
	}
	s->side[0].used = qtrue;
	s->side[0].at = *caster;
	s->side[0].lost = s->side[1].lost = cg.time;
	if ( target ) {
		s->side[1].used = qtrue;
		s->side[1].at = *target;
	}
	return s->serial;
}

int CG_SwtorFx_PlayMap( int fx, const vec3_t origin, const matrix3_t axes, int seed ) {
	swfxAnchor_t point = { 0 };
	swfxSlot_t *slot;
	int handle;
	point.entity = -1;
	VectorCopy( origin, point.origin );
	handle = CG_SwtorFx_Play( fx, &point, NULL, cg.time, seed );
	slot = CG_SwtorFx_Slot( handle );
	if ( slot ) {
		slot->mapPlacement = qtrue;
		memcpy( slot->mapAxes, axes, sizeof( slot->mapAxes ) );
	}
	return handle;
}

int CG_SwtorFx_Free( void ) {
	int i, n = 0;
	for ( i = 0; i < SWFX_MAX_ACTIVE; i++ ) if ( !swfxSlots[i].inst ) n++;
	return n;
}

void CG_SwtorFx_Stop( int handle ) {
	swfxSlot_t *s = CG_SwtorFx_Slot( handle );
	if ( s ) trap->ext.SWTORFX_Stop( s->inst, qfalse );
}

void CG_SwtorFx_Param( int handle, const char *name, const char *value ) {
	swfxSlot_t *s = CG_SwtorFx_Slot( handle );
	if ( !s ) return;
	if ( !Q_stricmp( name, "target_ground" ) ) s->aim = CG_SwtorFx_Aim( value );
	else if ( !Q_stricmp( name, "caster_hand" ) ) {
		s->hand = !Q_stricmp( value, "left" ) ? "left" : !Q_stricmp( value, "right" ) ? "right" : NULL;
		s->side[0].known = 0;
	} else trap->ext.SWTORFX_Param( s->inst, name, value );
}

void CG_SwtorFx_Kill( int handle ) {
	swfxSlot_t *s = CG_SwtorFx_Slot( handle );
	if ( s ) {
		trap->ext.SWTORFX_Stop( s->inst, qtrue );
		s->inst = 0;
	}
}

qboolean CG_SwtorFx_Alive( int handle ) {
	const swfxSlot_t *s = CG_SwtorFx_Slot( handle );
	return s ? trap->ext.SWTORFX_Alive( s->inst ) : qfalse;
}

void CG_SwtorFx_Move( int handle, qboolean target, const swfxAnchor_t *to ) {
	swfxSlot_t *s = CG_SwtorFx_Slot( handle );
	if ( !s || !to || to->entity >= MAX_GENTITIES || s->side[target != qfalse].detached ) return;
	s->side[target != qfalse].used = qtrue;
	s->side[target != qfalse].at = *to;
	s->side[target != qfalse].lost = cg.time;
}

// Keep the final placement for any fade, but never let a new occupant of
// the same entity slot capture it. A brief gap between snapshots is fine.
static void CG_SwtorFx_Detach( swfxSlot_t *s, swfxSide_t *side ) {
	memset( side, 0, sizeof( *side ) );
	side->at.entity = -1;
	side->detached = qtrue;
	trap->ext.SWTORFX_Stop( s->inst, qfalse );
}

void CG_SwtorFx_EntityGone( int entity ) {
	int i, k;
	if ( entity < 0 || entity >= MAX_GENTITIES ) return;
	memset( swfxBlades[entity], 0, sizeof( swfxBlades[entity] ) );
	for ( i = 0; i < SWFX_MAX_ACTIVE; i++ ) {
		swfxSlot_t *s = &swfxSlots[i];
		for ( k = 0; k < 2 && s->inst; k++ ) {
			swfxSide_t *side = &s->side[k];
			if ( side->used && side->at.entity == entity ) CG_SwtorFx_Detach( s, side );
		}
	}
}

void CG_SwtorFx_Frame( void ) {
	const qboolean	on = CG_SwtorFx_On();
	int				i, k;
	for ( i = 0; i < SWFX_MAX_ACTIVE; i++ ) {
		swfxSlot_t *s = &swfxSlots[i];
		if ( !s->inst ) continue;
		if ( !on ) trap->ext.SWTORFX_Stop( s->inst, qtrue );	// with cg_noFX 5 nobody draws them, so their time would stand still and they would go on later
		if ( !trap->ext.SWTORFX_Alive( s->inst ) ) {
			s->inst = 0;
			continue;
		}
		if ( s->carried ) {
			const float f = Com_Clamp( 0, 1, (float)( cg.time - s->start ) / ( s->arrive - s->start ) );
			for ( k = 0; k < 3; k++ ) s->side[0].at.origin[k] = s->from[k] + f * ( s->to[k] - s->from[k] );
			if ( f >= 1 ) trap->ext.SWTORFX_Stop( s->inst, qfalse );
		}
		for ( k = 0; k < 2; k++ ) {
			swfxSide_t *side = &s->side[k];
			if ( !side->used ) continue;
			if ( side->at.entity >= 0 && side->at.entity != cg.snap->ps.clientNum && !cg_entities[side->at.entity].currentValid ) {
				if ( cg.time - side->lost > SWFX_LOST_TIME ) CG_SwtorFx_Detach( s, side );
				continue;						// it stays where it was last seen
			}
			side->lost = cg.time;
			CG_SwtorFx_PlaceSide( s, (qboolean)k );
		}
	}
}

void CG_SwtorFx_Reset( void ) {
	int i;
	for ( i = 0; i < SWFX_MAX_ACTIVE; i++ ) {
		if ( swfxSlots[i].inst && CG_SwtorFx_Engine() ) trap->ext.SWTORFX_Stop( swfxSlots[i].inst, qtrue );
	}
	memset( swfxSlots, 0, sizeof( swfxSlots ) );
	memset( swfxBlades, 0, sizeof( swfxBlades ) );
	swfxAliases = -1;
}

// ---------------------------------------------------------------- the runner
// On demand in a devmap or demo. Match the instance numbers to swtorfx_info.
// Read the blade samples already drawn. Do not query or pose another model.
static void CG_SwtorFx_TellAnchors( int me ) {
	int i, k, j, active = 0, links = 0, detached = 0, sabers = 0, fresh = 0;
	for ( i = 0; i < SWFX_MAX_ACTIVE; ++i ) {
		const swfxSlot_t *s = &swfxSlots[i];
		if ( !s->inst ) continue;
		++active;
		for ( k = 0; k < 2; ++k ) {
			const swfxSide_t *side = &s->side[k];
			const int ent = side->at.entity;
			if ( side->detached ) ++detached;
			if ( !side->used || ent < 0 || ent >= MAX_GENTITIES ) continue;
			++links;
			for ( j = 0; j < side->known; ++j ) {
				const int row = side->row[j];
				const char *name;
				vec3_t origin;
				matrix3_t axis;
				qboolean drawn;
				if ( row < 0 ) continue;
				name = swfxBones[row].name;
				if ( Q_stricmpn( name, "fx_saber", 8 ) ) continue;
				drawn = side->lost == cg.time && CG_SwtorFx_BladePlace( &cg_entities[ent], name, origin, axis );
				if ( drawn ) ++fresh;
				if ( ++sabers <= 8 ) trap->Print( "SWTORFX %d %s %d %s %s at %d ms\n",
					s->inst, k ? "target" : "caster", ent, name, drawn ? "blade" : "no blade", cg.time - s->start );
			}
		}
	}
	trap->Print( "SWTORFX anchors at %d: %d active, %d entity links, %d detached sides, %d of %d saber points on current blades\n",
		cg.time, active, links, detached, fresh, sabers );
	if ( !cg.time || me < 0 || me >= MAX_GENTITIES ) return;
	for ( i = 0; i < MAX_SABERS; ++i ) for ( j = 0; j < SWFX_BLADES; ++j ) {
		const swfxBlade_t *b = &swfxBlades[me][i][j];
		if ( b->time == cg.time ) trap->Print( "SWTORFX own saber %d blade %d base %.1f %.1f %.1f direction %.3f %.3f %.3f\n",
			i, j, b->base[0], b->base[1], b->base[2], b->dir[0], b->dir[1], b->dir[2] );
	}
}

// Where the bones that an effect asks for are on its figures: units forwards, to the left and up from the ground point.
static void CG_SwtorFx_TellBones( const swfxSlot_t *s ) {
	const char	*name;
	int			t, i;

	for ( t = 0; t < 2; t++ ) {
		const swfxSide_t	*side = &s->side[t];
		centity_t			*cent = side->at.entity >= 0 ? &cg_entities[side->at.entity] : NULL;
		vec3_t				ground, at, way;
		matrix3_t			axis, turned;
		if ( !cent || !CG_SwtorFx_IsFigure( cent ) ) continue;
		CG_SwtorFx_Ground( &side->at, ground, axis );
		for ( i = 0; i < side->known && ( name = trap->ext.SWTORFX_Bone( s->inst, t, i ) ) != NULL; i++ ) {
			const int row = side->row[i];
			if ( row < 0 ) {
				trap->Print( "%s %s: %s\n", t ? "target" : "caster", name, row == -1 ? "the ground point" : S_COLOR_YELLOW "no such bone, so the ground point" );
			} else if ( CG_SwtorFx_BoltPlace( cent, row, side->bolt[i], at, turned ) ) {
				VectorSubtract( at, ground, way );
				trap->Print( "%s %s: %.1f forwards, %.1f left, %.1f up (%s%s)\n", t ? "target" : "caster", name,
					DotProduct( way, axis[2] ), DotProduct( way, axis[0] ), DotProduct( way, axis[1] ),
					side->bolt[i] < 0 ? "by height, no " : ( side->bolt[i] & SWFX_STAND_IN ) ? "stands in for " : "", swfxBones[row].bone );
			} else {
				trap->Print( S_COLOR_YELLOW "%s %s: this model has no %s\n", t ? "target" : "caster", name, swfxBones[row].bone );
			}
		}
	}
}

// What stands behind the effect: words, and values of the form name=value that go to the effect.
static void CG_SwtorFx_Words( char words[2][16], int handle ) {
	char	arg[MAX_STRING_CHARS], *value;
	int		i, n = 0;

	memset( words, 0, 2 * sizeof( words[0] ) );
	for ( i = 2; i < trap->Cmd_Argc(); i++ ) {
		Q_strncpyz( arg, CG_Argv( i ), sizeof( arg ) );
		value = strchr( arg, '=' );
		if ( value ) {
			*value++ = 0;
			CG_SwtorFx_Param( handle, arg, value );
		} else if ( n < 2 ) {
			Q_strncpyz( words[n++], arg, sizeof( words[0] ) );
		}
	}
}

// fx_swtor_runner <effect> [self|point|carry] [speed] [name=value ...]    fx_swtor_runner stop    fx_swtor_runner bones
void CG_SwtorFxRunner_f( void ) {
	static int		started[SWFX_MAX_ACTIVE], count;
	swfxAnchor_t	caster, target;
	trace_t			tr;
	vec3_t			end, eye, ahead;
	matrix3_t		axis;
	char			name[MAX_QPATH * 2], cheats[8], words[2][16];
	int				i, fx, handle, me = cg.snap ? cg.snap->ps.clientNum : 0;

	Q_strncpyz( name, CG_Argv( 1 ), sizeof( name ) );
	trap->Cvar_VariableStringBuffer( "sv_cheats", cheats, sizeof( cheats ) );
	if ( !name[0] ) {
		trap->Print( "usage: fx_swtor_runner <effect> [self|point|carry] [speed] [name=value ...], fx_swtor_runner stop, fx_swtor_runner bones, fx_swtor_runner anchors\n" );
		return;
	}
	if ( !cg.snap || ( !atoi( cheats ) && !cg.demoPlayback ) ) {
		trap->Print( "fx_swtor_runner needs a map with cheats, or a demo\n" );
		return;
	}
	if ( !Q_stricmp( name, "stop" ) ) {
		for ( i = 0; i < (int)ARRAY_LEN( started ); i++ ) {
			if ( started[i] ) CG_SwtorFx_Stop( started[i] );
			started[i] = 0;
		}
		return;
	}
	if ( !Q_stricmp( name, "anchors" ) ) {
		CG_SwtorFx_TellAnchors( me );
		return;
	}
	if ( !Q_stricmp( name, "bones" ) ) {
		for ( i = 0; i < (int)ARRAY_LEN( started ); i++ ) {
			const swfxSlot_t *s = started[i] ? CG_SwtorFx_Slot( started[i] ) : NULL;
			if ( s ) CG_SwtorFx_TellBones( s );
		}
		return;
	}
	fx = CG_SwtorFx_Register( name );
	if ( !fx ) {
		trap->Print( CG_SwtorFx_On() ? "%s is not installed\n" : "SWTOR effects are switched off, or this engine has none: %s\n", name );
		return;
	}
	CG_SwtorFx_Words( words, 0 );
	Q_strncpyz( name, words[0], sizeof( name ) );
	memset( &caster, 0, sizeof( caster ) );
	caster.entity = me;
	target = caster;
	VectorCopy( cg.predictedPlayerState.origin, eye );			// along the player's own view, not the third person camera's
	eye[2] += cg.predictedPlayerState.viewheight;
	AngleVectors( cg.predictedPlayerState.viewangles, ahead, NULL, NULL );
	VectorMA( eye, 4096, ahead, end );
	CG_Trace( &tr, eye, NULL, NULL, end, me, CONTENTS_SOLID | CONTENTS_BODY );
	target.entity = tr.entityNum < ENTITYNUM_WORLD && CG_SwtorFx_IsFigure( &cg_entities[tr.entityNum] ) ? tr.entityNum : -1;
	VectorCopy( tr.endpos, target.origin );
	target.angles[YAW] = cg.predictedPlayerState.viewangles[YAW] + 180;

	if ( !Q_stricmp( name, "point" ) ) {
		handle = CG_SwtorFx_Play( fx, &target, &target, cg.time, cg.time );
	} else if ( !Q_stricmp( name, "self" ) ) {
		handle = CG_SwtorFx_Play( fx, &caster, &caster, cg.time, cg.time );
	} else if ( !Q_stricmp( name, "carry" ) ) {
		float speed = atof( words[1] );
		caster.entity = -1;
		if ( !CG_SwtorFx_Bone( me, "vfx_hand_right", caster.origin, axis ) ) VectorCopy( eye, caster.origin );
		VectorSubtract( target.origin, caster.origin, end );
		vectoangles( end, caster.angles );
		handle = CG_SwtorFx_Play( fx, &caster, &target, cg.time, cg.time );
		if ( CG_SwtorFx_Slot( handle ) ) {
			swfxSlot_t *s = CG_SwtorFx_Slot( handle );
			s->carried = qtrue;
			VectorCopy( caster.origin, s->from );
			VectorCopy( target.origin, s->to );
			s->start = cg.time;
			s->arrive = cg.time + 1 + (int)( 1000 * VectorLength( end ) / ( speed > 0 ? speed : SWFX_SPEED ) );
			trap->Print( "path supplied by the preview: %.0f units at %.0f units per second\n", VectorLength( end ), speed > 0 ? speed : SWFX_SPEED );
		}
	} else {
		handle = CG_SwtorFx_Play( fx, &caster, &target, cg.time, cg.time );
	}
	CG_SwtorFx_Words( words, handle );
	if ( handle ) {
		int *place = &started[count++ % ARRAY_LEN( started )];
		if ( *place ) CG_SwtorFx_Stop( *place );		// some never end by themselves
		*place = handle;
	}
}
