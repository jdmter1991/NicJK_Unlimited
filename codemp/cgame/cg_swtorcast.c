/*
cg_swtorcast.c - NicJK: SWTOR's own clips for the casts of the expanded Force powers (docs/features/EXPANDED_FORCE_POWERS.md, "SWTOR's own clips").

A skeleton file can have the clips behind the frames that its animation.cfg knows. swtor_casts.cfg beside it says where they are; a model
with a skeleton of its own has them as named animations. The server knows nothing of that: it plays an animation of the game, and only as
long as that is on him the clip is drawn in its place, so a knockdown, a death or a saber lock ends it by itself. Where the clip is by now
is worked out from the times of the cast's entity (EXPFORCE_CARRIER, bg_expforce.h).
*/
#include "cg_swtorcast.h"
#include "ghoul2/G2.h"

#define MAX_SETS		64
#define MAX_CLIPS		160			// of one skeleton file
#define MAX_ALL_CLIPS	8192		// about fifty skeletons with SWTOR's clips
#define MAX_CAST_FILE	32768
#define CLIP_NAME		48
#define GLA_HEADER		80			// so much of mdxaHeader_t: ident, version, name[64], fScale, numFrames
#define TAKE_UP			120			// ms in which a clip is taken up
#define JOIN			50			// from one clip of a power to the next
#define FRAMES_OFF		2.0f		// so far a clip may be from its place before it is set again
#define REACHES_BEFORE	200			// ms before the strike: from then on the arm is stretched out

typedef struct swClip_s {
	char	name[CLIP_NAME];
	int		first, frames;
	int		loops;
	float	fps;
	int		strike;					// ms from its beginning, -1 = not known
	int		hand;					// EFH_..., EFH_NONE = none leads, or not said
} swClip_t;

typedef struct swSet_s {
	char	gla[MAX_QPATH];			// as the model names its skeleton, without ".gla"
	int		clip, count;			// its clips in allClips, 0 = it has none
} swSet_t;

enum { SC_START, SC_LOOP, SC_STRIKE, SC_END, SC_NUM };

/* the clips that the records of the powers name. start, loop, then the one that strikes, or the end of a channel. The strike is note 12 of the
   clip in SWTOR's files, for a skeleton that does not say it. (inferred): the record names a state, and the clip was found by its name */
typedef struct swPower_s {
	const char	*id;
	const char	*clip[SC_NUM];
	int			strike;
	const char	*victim[2];			// start and loop of who is stunned by it
} swPower_t;

static const swPower_t powers[] = {
	{ "dark_blast_npc",					{ NULL, NULL, "fp_1h_elect_instant_right_2" }, 465 },
	{ "dark_blast_playable",			{ NULL, NULL, "fp_1h_elect_instant_right_2" }, 465 },
	// (dark_blast_cinematic_playable holds its arm out for a second after the release, that clip takes it back: it keeps the game's animation)
	{ "swtor_force_lightning",			{ "fp_2h_elect_drain_start", "fp_2h_elect_drain_loop", NULL, "fp_2h_elect_drain_end" } },
	{ "swtor_disturbance",				{ NULL, "fp_1h_tele_cast_right_loop_1", "fp_1h_tele_cast_right_end_1" }, 267 },			// loop inferred
	{ "swtor_telekinetic_throw",		{ "cb_buff_rejuvenate_start", "cb_buff_rejuvenate_loop", NULL, "cb_buff_rejuvenate_end" } },
	{ "swtor_benevolence",				{ "cb_buff_benevolence_start", "cb_buff_benevolence_loop", "cb_buff_benevolence_end" }, 467 },
	{ "swtor_force_mend",				{ NULL, NULL, "fp_force_lift_end" }, 276 },
	{ "swtor_telekinetic_wave",			{ NULL, "fp_telekinetic_wave_loop", "fp_telekinetic_wave_end" }, 536 },
	{ "swtor_mind_crush",				{ NULL, "fp_1h_tele_cast_right_loop_1", "fp_1h_tele_cast_right_end_1" }, 267 },			// both inferred
	{ "swtor_force_stun",				{ NULL, NULL, "fp_force_stun_01" }, 400 },				// (his victim's state, DamageMind, has no known clip)
	{ "swtor_force_armor",				{ NULL, NULL, "cb_buff_force_armor_01" }, 467 },
	{ "swtor_project",					{ NULL, NULL, "fp_consular_project_01" }, 466 },
	{ "swtor_shock",					{ NULL, NULL, "fp_1h_elect_instant_right_2" }, 465 },
	{ "swtor_lightning_strike",			{ NULL, "fp_1h_elect_charge_right_2", "fp_1h_elect_instant_right_4" }, 267 },			// loop inferred
	{ "swtor_chain_lightning",			{ NULL, "fp_1h_elect_charge_right_1", "fp_2h_elect_instant_right_1" }, 200 },			// loop inferred
	{ "swtor_thundering_blast",			{ NULL, "fp_1h_elect_charge_right_1", "fp_1h_elect_instant_right_1" }, 229 },			// both inferred
	{ "swtor_crushing_darkness",		{ NULL, "fp_1h_elect_charge_right_2", "fp_1h_elect_instant_right_1" }, 229 },			// both inferred
	{ "swtor_force_slow",				{ NULL, NULL, "cb_buff_force_slow_01" }, 667 },
	{ "swtor_electrocute",				{ NULL, NULL, "fp_1h_elect_instant_right_1" }, 229, { "dg_incap_shock_start", "dg_incap_shock_loop" } },	// victim inferred
	{ "swtor_static_barrier",			{ NULL, NULL, "cb_buff_unleash" }, 726 },
	{ "swtor_dark_heal",				{ "cb_buff_consumption_enter", "cb_buff_consumption_loop", "cb_buff_consumption_exit" }, 344 },
	{ "swtor_unnatural_preservation",	{ NULL, NULL, "fp_force_lift_end" }, 276 },
	{ "swtor_volt_rush",				{ NULL, NULL, "fp_volt_rush_1" }, 433 },				// inferred
	{ "swtor_force_scream",				{ NULL, NULL, "cb_buff_frenzy" }, 321 },
	{ "swtor_disruption",				{ NULL, NULL, "fp_1h_elect_instant_right_4" }, 267 },
	{ "swtor_dual_saber_throw",			{ "cb_2saber_throw_start_01", "cb_2saber_throw_loop_01", "cb_2saber_throw_end_01" }, 100 },	// its strike is the catch
	{ "swtor_twin_saber_throw",			{ "cb_2saber_throw_start_02", "cb_2saber_throw_loop_02", "cb_2saber_throw_end_02" }, 200 },
	// more of them, by tools of the work folder from the same records
	{ "swtor_force_breach",               { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_force_breach_combat",        { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_force_breach_shadow",        { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_psychokinetic_blast",        { NULL, NULL, "fp_pole_spin_blast_01" }, 133 },
	{ "swtor_telekinetic_burst",          { "fp_burst_enter_02", "fp_burst_loop_02", "fp_burst_exit_02" }, 367 },
	{ "swtor_telekinetic_gust",           { NULL, NULL, "fp_1h_tele_cast_right_end_1" }, 267 },
	{ "swtor_vanquish",                   { "fp_1h_tele_cast_right_start_1", "fp_1h_tele_cast_right_loop_1", "fp_1h_tele_cast_right_end_1" }, 267 },
	{ "swtor_sever_force",                { NULL, NULL, "fp_1h_tele_cast_right_end_1" }, 267 },
	{ "swtor_weaken_mind",                { NULL, NULL, "fp_force_stun_01" }, 400 },
	{ "swtor_cascading_debris",           { "fp_pole_multicast_start_02", "fp_pole_multicast_loop_02", NULL, "fp_pole_multicast_end_02" } },
	{ "swtor_turbulence",                 { "fp_1h_tele_cast_right_start_1", "fp_1h_tele_cast_right_loop_1", "fp_1h_tele_cast_right_end_1" }, 267 },
	{ "swtor_deliverance",                { "fp_1h_tele_cast_right_start_1", "fp_1h_tele_cast_right_loop_1", "fp_1h_tele_cast_right_end_2" }, 427 },
	{ "swtor_rejuvenate",                 { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_healing_trance",             { "cb_buff_rejuvenate_start", "cb_buff_rejuvenate_loop", NULL, "fp_2h_elect_drain_end" } },
	{ "swtor_force_slow_consular",        { NULL, NULL, "cb_buff_force_slow_01" }, 667 },
	{ "swtor_telekinetic_blitz",          { NULL, NULL, "fp_power_surge_1" }, 467 },
	{ "swtor_discharge",                  { NULL, NULL, "fp_force_wave" }, 335 },
	{ "swtor_discharge_dark",             { NULL, NULL, "fp_force_wave" }, 335 },
	{ "swtor_discharge_surge",            { NULL, NULL, "fp_force_wave" }, 335 },
	{ "swtor_ball_lightning",             { NULL, NULL, "fp_pole_spin_blast_01" }, 133 },
	{ "swtor_lightning_bolt",             { "fp_burst_enter_01", "fp_burst_loop_01", "fp_burst_exit_01" }, 367 },
	{ "swtor_lightning_flash",            { NULL, NULL, "fp_1h_elect_instant_right_5" }, 433 },
	{ "swtor_demolish",                   { NULL, "fp_1h_elect_charge_right_2", "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_creeping_terror",            { NULL, NULL, "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_affliction",                 { NULL, NULL, "fp_1h_elect_instant_right_4" }, 267 },
	{ "swtor_depredating_volts",          { "fp_pole_multicast_start", "fp_pole_multicast_loop", NULL, "fp_pole_multicast_end" } },
	{ "swtor_dark_infusion",              { "cb_buff_dark_infusion_enter_01", "cb_buff_dark_infusion_loop_01", "cb_buff_dark_infusion_exit_02" }, 300 },
	{ "swtor_resurgence",                 { NULL, NULL, "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_innervate",                  { "fp_2h_elect_drain_start", "fp_2h_elect_drain_loop", NULL, "fp_2h_elect_drain_end" } },
	{ "swtor_force_leech",                { NULL, "fp_1h_elect_charge_right_2", "cb_buff_consumption_exit" }, 344 },
	{ "swtor_force_serenity",             { "fp_force_life_steal_start_01", "fp_force_life_steal_loop_01", "fp_force_life_steal_end_01" }, 267 },
	{ "swtor_force_kick",                 { NULL, NULL, "cb_saber_kick_attack_right_2" }, 248 },
	{ "swtor_force_in_balance",           { NULL, NULL, "cb_buff_consumption_exit" }, 344 },
	{ "swtor_death_field",                { NULL, NULL, "cb_buff_consumption_exit" }, 344 },
	{ "swtor_force_storm",                { "fp_lightning_storm_start", "fp_lightning_storm_loop", NULL, "fp_lightning_storm_end" } },
	{ "swtor_overload",                   { NULL, NULL, "fp_overload" }, 331 },
	{ "swtor_kinetic_ward",               { NULL, NULL, "cb_buff_kinetic_ward_01" }, 533 },
	{ "swtor_dark_ward",                  { NULL, NULL, "cb_buff_kinetic_ward_01" }, 533 },
	{ "swtor_revivification",             { NULL, "fp_telekinetic_blast_loop", "fp_telekinetic_blast_end" }, 275 },
	{ "swtor_guarded_by_the_force",       { NULL, NULL, "cb_buff_gather_strength" }, 470 },
	{ "swtor_awe",                        { NULL, NULL, "fp_force_wave" }, 335 },
	{ "swtor_focused_burst",              { NULL, NULL, "fp_force_projectile_01" }, 800 },
	{ "swtor_undying_rage",               { NULL, NULL, "cb_buff_unleash" }, 726 },
	{ "swtor_raging_burst",               { NULL, NULL, "fp_force_projectile_02" }, 800 },
	{ "swtor_force_rend",                 { NULL, NULL, "fp_force_gash_01" }, 533 },
	{ "swtor_force_wave",                 { NULL, NULL, "fp_force_wave" }, 335 },
	{ "swtor_forcequake",                 { "cb_consular_force_quake_enter_01", "cb_consular_force_quake_loop_01", NULL, "cb_consular_force_quake_exit_01" } },
	{ "swtor_wandering_mend",             { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_roaming_mend",               { NULL, NULL, "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_rescue",                     { NULL, NULL, "fp_force_pull_1" }, 600 },
	{ "swtor_extrication",                { NULL, NULL, "fp_force_pull_1" }, 600 },
	{ "swtor_resilience",                 { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_force_shroud",               { NULL, NULL, "cb_buff_consumption_exit" }, 344 },
	{ "swtor_expunge",                    { NULL, NULL, "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_shadow_stride",              { NULL, NULL, "cb_pole_instant_teleport_01" }, 100 },
	{ "swtor_force_speed_consular",       { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_force_cloak_consular",       { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_rebuke",                     { NULL, NULL, "cb_buff_unleash" }, 726 },
	{ "swtor_cloak_of_pain",              { NULL, NULL, "cb_buff_unleash" }, 726 },
	{ "swtor_focused_defense",            { NULL, NULL, "cb_buff_benevolence_end" }, 467 },
	{ "swtor_enraged_defense",            { NULL, NULL, "cb_buff_unleash" }, 726 },
	{ "swtor_force_camouflage",           { NULL, NULL, "cb_buff_feint" }, 351 },
	{ "swtor_force_camouflage_knight",    { NULL, NULL, "cb_buff_feint" }, 351 },
	{ "swtor_saber_reflect_knight",       { NULL, NULL, "cb_buff_saber_reflect_01" }, 330 },
	// the scenes of Valkorion: pieces of the animations of the conversations
	{ "valkorion_tutaminis",              { "cine_hand_start", "cine_hand_loop", NULL, "cine_hand_end" } },
	{ "valkorion_lightning",              { "cine_lightning_start", "cine_lightning_loop", NULL, "cine_lightning_end" } },
	{ "valkorion_power_wave",             { NULL, NULL, "cine_thrust" }, 1050 },
	{ "valkorion_implosion",              { NULL, NULL, "cine_explosion" }, 3700 },
	{ "valkorion_stasis",                 { NULL, NULL, "cine_gesture" }, 1000 },
	{ "valkorion_dark_strike",            { NULL, NULL, "cine_thrust" }, 1050 },
	{ "valkorion_power_drain",            { "cine_brace_start", "cine_brace_loop", NULL, "cine_lightning_end" } },
	{ "valkorion_domination",             { NULL, NULL, "cine_gesture" }, 1000 },
	{ "valkorion_crushing_grip",          { "cine_onehand_start", "cine_onehand_loop", NULL, "cine_push_left_4" } },
	{ "valkorion_time_stop",              { NULL, NULL, "cine_gesture" }, 1000 },
	{ "valkorion_grant_power",            { NULL, NULL, "cine_brace_start" }, 1200 },
	{ "valkorion_phase_step",             { NULL, NULL, "cine_push_left_4" }, 700 },
	{ "valkorion_raise_dead",             { "cine_lift_start", "cine_lift_loop", NULL, "cine_lift_end" } },
	{ "valkorion_dark_tendrils",          { NULL, NULL, "cine_brace_start" }, 1200 },
	{ "valkorion_dark_awakening",         { "cine_raise_start", "cine_raise_loop", NULL, "cine_raise_end" } },
	{ "valkorion_shatter",                { NULL, NULL, "cine_push_left_2" }, 850 },
	{ "valkorion_twin_blast",             { NULL, NULL, "cine_push_left_4" }, 700 },
	{ "valkorion_force_shield",           { NULL, NULL, "cine_gesture" }, 1000 },
	{ "valkorion_possession",             { "cine_raise_start", "cine_raise_loop", "cine_thrust" }, 1050 },
	{ "valkorion_force_storm",            { "cine_raise_start", "cine_raise_loop", "cine_thrust" }, 1050 },
	{ "emperor_lightning",                { "cine_onehand_start", "cine_onehand_loop", NULL, "cine_onehand_end" } },
	{ "emperor_chain_blast",              { "cine_brace_start", "cine_brace_loop", "cine_thrust" }, 1050 },
	{ "emperor_electric_ward",            { NULL, NULL, "cine_ward_start" }, 600 },
	{ "tenebrae_eruption",                { NULL, NULL, "cine_explosion" }, 3700 },
	{ "tenebrae_rooting",                 { NULL, NULL, "cine_brace_start" }, 1200 },
	{ "tenebrae_lightning_burst",         { "cine_brace_start", "cine_brace_loop", "cine_thrust" }, 1050 },
	{ "tenebrae_immortality",             { "cine_raise_start", "cine_raise_loop", "cine_thrust" }, 1050 },
	{ "vitiate_devour_force",             { "cine_brace_start", "cine_brace_loop", NULL, "cine_lightning_end" } },
	{ "valkorion_harmful_wave",           { "cine_raise_start", "cine_raise_loop", "cine_thrust" }, 1050 },
	{ "valkorion_grasping_darkness",      { NULL, NULL, "cine_brace_start" }, 1200 },
	{ "vitiate_soul_trap",                { "cine_brace_start", "cine_brace_loop", "cine_thrust" }, 1050 },
	{ "valkorion_dark_ritual",            { "cine_raise_start", "cine_raise_loop", NULL, "cine_lightning_end" } },
	{ "valkorion_affliction",             { NULL, NULL, "fp_1h_elect_instant_right_4" }, 267 },
	{ "valkorion_electrocution",          { NULL, NULL, "fp_1h_elect_instant_right_1" }, 229 },
	{ "valkorion_project_tree",           { "cine_brace_start", "cine_brace_loop", "cine_thrust" }, 1050 },
	{ "valkorion_project_stalactite",     { "cine_brace_start", "cine_brace_loop", "cine_thrust" }, 1050 },
	// SWTOR's opponents
	{ "swtor_npc_force_storm",            { "fp_lightning_storm_start", "fp_lightning_storm_loop", NULL, "fp_lightning_storm_end" } },
	{ "swtor_npc_force_storm_stay",       { NULL, "fp_1h_elect_charge_right_1", "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_npc_shockwave",              { "fp_2h_elect_drain_start", "fp_2h_elect_drain_loop", "fp_2h_elect_drain_end" } },
	{ "swtor_npc_shockwave_light",        { "fp_force_lift_start", "fp_force_lift_loop", "cb_buff_gather_strength" } },
	{ "swtor_npc_force_shield",           { NULL, NULL, "cb_buff_unleash" }, 831 },
	{ "swtor_npc_blastwave",              { "fp_2h_elect_drain_start", "fp_2h_elect_drain_loop", "fp_1h_elect_instant_right_1" }, 229 },
	{ "swtor_npc_blink",                  { NULL, NULL, "cb_saber_blink_teleport_01" }, 133 },
	{ "swtor_npc_force_slam",             { NULL, NULL, "fp_force_slam_1" }, 933 },
	{ "swtor_npc_force_blast",            { "fp_1h_tele_cast_right_start_1", "fp_1h_tele_cast_right_loop_1", "fp_1h_tele_cast_right_end_1" }, 267 },
	{ "swtor_npc_death_field",            { NULL, "fp_1h_elect_charge_right_2", "cb_buff_consumption_exit" }, 344 },
	// with a lit saber
	{ "swtor_ravage",                     { NULL, NULL, "cb_saber_ravage_whole" }, 233 },
	{ "swtor_retaliation",                { NULL, NULL, "cb_saber_sp1_attack_right_5" }, 502 },
	{ "swtor_furious_strike",             { NULL, NULL, "cb_saber_sp1_attack_right_9" }, 433 },
	{ "swtor_obliterate",                 { NULL, NULL, "cb_saber_charge_4" }, 661 },
	{ "swtor_impale",                     { NULL, NULL, "cb_saber_sp2_attack_right_13" }, 807 },
	{ "swtor_shatter",                    { NULL, NULL, "cb_saber_sp2_attack_right_4" }, 672 },
	{ "swtor_vengeful_slam",              { NULL, NULL, "cb_saber_360_smash_01" }, 633 },
	{ "swtor_blade_barrage",              { NULL, NULL, "cb_saber_blade_barrage_whole" }, 233 },
	{ "swtor_riposte",                    { NULL, NULL, "cb_saber_sp1_attack_right_5" }, 502 },
	{ "swtor_zealous_leap",               { NULL, NULL, "cb_saber_charge_3" }, 651 },
	{ "swtor_overhead_slash",             { NULL, NULL, "cb_saber_sp2_attack_right_2" }, 706 },
	{ "swtor_plasma_brand",               { NULL, NULL, "cb_saber_sp2_attack_right_4" }, 672 },
	{ "swtor_vigilant_thrust",            { NULL, NULL, "cb_saber_360_smash_02" }, 633 },
	{ "swtor_blade_storm",                { NULL, NULL, "cb_saber_crit_attack_right_1" }, 648 },
	{ "swtor_force_exhaustion",           { NULL, NULL, "fp_1h_elect_instant_right_4" }, 267 },
};

enum { SW_CASTS, SW_HOLDS, SW_NUM };		// what he does, and what holds him

typedef struct swCast_s {
	const swPower_t	*power;			// NULL = none
	int				carrier, seq;	// which cast
	int				frame;			// when its entity was last there
	int				anims[3];		// the game's animations that stand in for the clips, -1 = none
	int				hand;			// EFH_..., of the ability
	qboolean		whole;			// a blow, a leap or a lunge: the clip has his legs too, also in the air
	qboolean		channel, timed;	// timed: its strike comes at a moment that is known, the clip has to meet it
	qboolean		started;
	int				start, strike, ended;	// ended: the channel's end, 0 = not yet
	int				until;			// when the server's pose is over, 0 = not known
	qboolean		drawn, onLegs;	// this cast, in the last frame
	qboolean		left;			// what an earlier one has drawn may still be on him
	int				arms;
	int				first, last;	// frames of the clip that was set last
} swCast_t;

static swSet_t		sets[MAX_SETS];
static int			numSets;
static swClip_t		allClips[MAX_ALL_CLIPS];
static int			numClips;
static swCast_t		casts[SW_NUM][MAX_GENTITIES];
static int			numCasts, frame, looked;

/*
	swtor_casts.cfg: name, first frame, frames, 0 (goes round) or -1, frames a second, ms of the strikes ("233,1200", -1 = none), leading hand
*/
static qboolean Number( const char *s, int lo, int hi, int *to )
{
	char	*end;
	long	v;

	if ( !s[0] )
	{
		return qfalse;
	}
	v = strtol( s, &end, 10 );
	*to = (int)v;
	return ( !*end && v >= lo && v <= hi ) ? qtrue : qfalse;
}

static qboolean Strikes( char *s, int *first )
{
	int		n = 0, v;
	char	*next;

	for ( ; s; s = next, n++ )
	{
		next = strchr( s, ',' );
		if ( next )
		{
			*next++ = 0;
		}
		if ( !Number( s, n || next ? 0 : -1, 60000, &v ) )
		{
			return qfalse;
		}
		if ( !n )
		{
			*first = v;
		}
	}
	return qtrue;
}

/* one line, its name is read. What is wrong with it, NULL = nothing */
static const char *Line( const char **p, swClip_t *c )
{
	char	word[6][32], *dot;
	int		i, whole;

	for ( i = 0; i < 6; i++ )
	{
		Q_strncpyz( word[i], COM_ParseExt( p, qfalse ), sizeof( word[i] ) );
	}
	if ( !word[5][0] || COM_ParseExt( p, qfalse )[0] )
	{
		return "not seven words";
	}
	if ( !Number( word[0], 0, 65535, &c->first ) || !Number( word[1], 2, 4096, &c->frames ) )
	{
		return "its frames";
	}
	if ( strcmp( word[2], "0" ) && strcmp( word[2], "-1" ) )
	{
		return "neither 0 nor -1";
	}
	c->loops = !strcmp( word[2], "0" );
	c->fps = atof( word[3] );
	dot = strchr( word[3], '.' );
	if ( dot )
	{
		*dot = 0;
	}
	if ( !Number( word[3], 1, 100, &whole ) || ( dot && !Number( dot + 1, 0, 999999999, &whole ) ) )
	{
		return "its frames a second";
	}
	if ( !Strikes( word[4], &c->strike ) )
	{
		return "its strikes";
	}
	for ( c->hand = EFH_NONE; c->hand < EFH_NUM && strcmp( word[5], bgExpForceHandNames[c->hand] ); c->hand++ )
	{
	}
	return c->hand < EFH_NUM ? NULL : "no such hand";
}

/* how many frames the skeleton file has, 0 = it cannot be read */
static int FramesOf( const char *gla )
{
	fileHandle_t	f = 0;
	byte			head[GLA_HEADER];
	int				frames = 0, len = trap->FS_Open( va( "%s.gla", gla ), &f, FS_READ );

	if ( !f )
	{
		return 0;
	}
	if ( len > GLA_HEADER )
	{
		trap->FS_Read( head, sizeof( head ), f );
		if ( !memcmp( head, "2LGA", 4 ) )
		{
			memcpy( &frames, head + GLA_HEADER - 4, 4 );
		}
	}
	trap->FS_Close( f );
	return frames;
}

/* any fault, and none of the file counts */
static void ReadSet( swSet_t *s )
{
	static char		text[MAX_CAST_FILE];
	char			path[MAX_QPATH + 32];
	const char		*p = text, *why = NULL, *name;
	fileHandle_t	f = 0;
	int				len, k, frames, end = 0;

	s->clip = numClips;
	s->count = 0;
	Q_strncpyz( path, s->gla, sizeof( path ) );
	if ( !strrchr( path, '/' ) )
	{
		return;
	}
	strcpy( strrchr( path, '/' ), "/swtor_casts.cfg" );
	len = trap->FS_Open( path, &f, FS_READ );
	if ( !f )
	{
		return;
	}
	if ( len > 0 && len < (int)sizeof( text ) )
	{
		trap->FS_Read( text, len, f );
		text[len] = 0;
	}
	else
	{
		why = "its size";
	}
	trap->FS_Close( f );
	for ( name = NULL; !why; )
	{
		swClip_t *c = &allClips[numClips + s->count];

		name = COM_ParseExt( &p, qtrue );
		if ( !name[0] )
		{
			break;
		}
		if ( s->count >= MAX_CLIPS || numClips + s->count >= MAX_ALL_CLIPS )
		{
			why = "too many clips";
			break;
		}
		if ( strlen( name ) >= CLIP_NAME )
		{
			why = "a name that is too long";
			break;
		}
		Q_strncpyz( c->name, name, sizeof( c->name ) );
		for ( k = 0; k < s->count && strcmp( allClips[numClips + k].name, c->name ); k++ )
		{
		}
		why = k < s->count ? "it is there twice" : Line( &p, c );
		if ( !why && c->first < end )
		{
			why = "it begins inside the one before";
		}
		end = c->first + c->frames;
		if ( why )
		{
			why = va( "%s: %s", c->name, why );
			break;
		}
		s->count++;
	}
	if ( !why && !s->count )
	{
		why = "no clips";
	}
	if ( !why && ( frames = FramesOf( s->gla ) ) != end )
	{	// the last clip ends with the file. Otherwise the skeleton is another package's, and there are other motions or none in these places
		why = va( "the clips end at frame %d, the skeleton file at %d", end, frames );
	}
	if ( why )
	{
		Com_Printf( S_COLOR_YELLOW "%s: %s. The powers show the game's animations on these models\n", path, why );
		s->count = 0;
	}
	numClips += s->count;
}

static const swSet_t *SetOf( const centity_t *cent )
{
	char	gla[MAX_QPATH];
	int		i, len;

	gla[0] = 0;
	trap->G2API_GetGLAName( cent->ghoul2, 0, gla );
	len = (int)strlen( gla );
	if ( len > 4 && !Q_stricmp( gla + len - 4, ".gla" ) )
	{
		gla[len - 4] = 0;
	}
	if ( !gla[0] )
	{
		return NULL;
	}
	for ( i = 0; i < numSets; i++ )
	{
		if ( !Q_stricmp( sets[i].gla, gla ) )
		{
			return &sets[i];
		}
	}
	if ( numSets >= MAX_SETS )
	{
		return NULL;
	}
	Q_strncpyz( sets[numSets].gla, gla, sizeof( sets[numSets].gla ) );
	ReadSet( &sets[numSets] );
	return &sets[numSets++];
}

static qboolean ClipOf( const centity_t *cent, const swSet_t *set, const char *name, swClip_t *to )
{
	const animation_t	*a;
	int					i;

	for ( i = 0; set && i < set->count; i++ )
	{
		if ( !strcmp( allClips[set->clip + i].name, name ) )
		{
			*to = allClips[set->clip + i];
			return qtrue;
		}
	}
	i = cent->localAnimIndex > 1 ? BG_NamedAnimOwn( cent->localAnimIndex, name ) : -1;
	if ( i < 0 )
	{
		return qfalse;
	}
	a = &bgAllAnims[cent->localAnimIndex].anims[i];
	if ( a->frameLerp <= 0 || a->numFrames < 2 )
	{
		return qfalse;
	}
	Q_strncpyz( to->name, name, sizeof( to->name ) );
	to->first = a->firstFrame;
	to->frames = a->numFrames;
	to->loops = a->loopFrames != -1;
	to->fps = 1000.0f / a->frameLerp;
	to->strike = -1;
	to->hand = EFH_NONE;
	return qtrue;
}

/*
	which clip, and where in it
*/
static int Length( const swClip_t *c )
{
	return (int)( ( c->frames - 1 ) * 1000.0f / c->fps + 0.5f );
}

/* ms of an ending that are left out. This one swings the hands up and back to where they cast before it lowers them: with the end of the
   server's pose at 300 ms it looked as if he began again, and the lowering was never seen */
static int EndFrom( const swClip_t *c )
{
	return !strcmp( c->name, "fp_2h_elect_drain_end" ) ? 270 : 0;
}

/* the part that he plays at this time, since when and how fast. The strike of its clip falls on the moment when the power leaves the hand */
static int PartNow( const swCast_t *c, const swClip_t *clip, int time, int *begin, float *rate )
{
	const swClip_t	*s = &clip[SC_STRIKE];
	const qboolean	before = clip[SC_START].frames || clip[SC_LOOP].frames ? qtrue : qfalse;
	const int		windUp = Q_max( c->strike - c->start, 1 );

	*begin = c->start;
	*rate = 1;
	if ( s->frames )
	{
		if ( c->timed && s->strike > 0 )
		{
			if ( windUp < s->strike || !before )
			{	// it has less time than the clip takes, or more, and nothing else to do
				*rate = Com_Clamp( 0.1f, 2.0f, (float)s->strike / windUp );
			}
			*begin = c->strike - (int)( s->strike / *rate + 0.5f );
		}
		if ( !before || time >= *begin )
		{
			return SC_STRIKE;
		}
		*begin = c->start;
		*rate = 1;
	}
	if ( c->ended && clip[SC_END].frames && time >= c->ended )
	{
		*begin = c->ended - EndFrom( &clip[SC_END] );
		return SC_END;
	}
	if ( clip[SC_START].frames && ( !clip[SC_LOOP].frames || time < c->start + Length( &clip[SC_START] ) ) )
	{
		return SC_START;
	}
	if ( clip[SC_START].frames )
	{
		*begin += Length( &clip[SC_START] );
	}
	return SC_LOOP;
}

/* in frames from the clip's beginning */
static float PlaceIn( const swClip_t *c, int since, float rate )
{
	const float at = Q_max( since, 0 ) * 0.001f * c->fps * rate;

	return c->loops ? fmod( at, c->frames ) : Q_min( at, (float)( c->frames - 1 ) );
}

/*
	drawing
*/
static void SetClip( const centity_t *cent, const char *bone, const swClip_t *clip, float at, float rate, int blend )
{
	const int	last = clip->first + clip->frames;
	const float	speed = clip->fps / 20.0f * rate;
	int			first, end, flags;
	float		is, has;

	if ( !trap->G2API_GetBoneAnim( cent->ghoul2, bone, cg.time, &is, &first, &end, &flags, &has, cgs.gameModels, 0 ) )
	{
		return;
	}
	if ( first == clip->first && end == last && fabs( has - speed ) < 0.001f )
	{
		float off = fabs( is - clip->first - at );
		if ( clip->loops )
		{
			off = Q_min( off, clip->frames - off );
		}
		if ( off < FRAMES_OFF )
		{
			return;
		}
	}
	trap->G2API_SetBoneAnim( cent->ghoul2, 0, bone, clip->first, last,
		( clip->loops ? BONE_ANIM_OVERRIDE_LOOP : BONE_ANIM_OVERRIDE_FREEZE ) | ( cg_animBlend.integer ? BONE_ANIM_BLEND : 0 ),
		speed, cg.time, Com_Clamp( clip->first, clip->loops ? last - 0.01f : last - 1, clip->first + at ), blend );
}

static qboolean StillOn( const centity_t *cent, const char *bone, const swCast_t *c )
{
	int		first, last, flags;
	float	at, speed;

	return ( trap->G2API_GetBoneAnim( cent->ghoul2, bone, cg.time, &at, &first, &last, &flags, &speed, cgs.gameModels, 0 )
		&& first == c->first && last == c->last ) ? qtrue : qfalse;
}

/* The game sets an animation only when its number changes. Where the clip is still on him it has to begin its own again */
static void LetGo( swCast_t *c, int num )
{
	centity_t *cent = &cg_entities[num];

	if ( ( c->drawn || c->left ) && cent->ghoul2 )
	{
		if ( StillOn( cent, "model_root", c ) )
		{
			cent->pe.legs.animationNumber = -1;
		}
		if ( !cent->noLumbar && StillOn( cent, BG_TorsoBone( cent->localAnimIndex ), c ) )
		{
			cent->pe.torso.animationNumber = -1;
		}
	}
	c->drawn = c->onLegs = c->left = qfalse;
	c->arms = 0;
}

static qboolean StandsIn( const swCast_t *c, int anim )
{
	return ( anim >= 0 && ( anim == c->anims[0] || anim == c->anims[1] || anim == c->anims[2] ) ) ? qtrue : qfalse;
}

qboolean PM_RunningAnim( int anim );
qboolean PM_WalkingAnim( int anim );

static qboolean MayDraw( const swCast_t *c, const centity_t *cent, int num )
{
	const entityState_t *es = &cent->currentState;

	return ( cg_expandedForceAnims.integer && c->started && ( !c->until || cg.time <= c->until ) && cent->ghoul2 && cent->pe.torso.animation && !cent->isRagging && !es->forceFrame
		&& ( cent->currentValid || ( cg.snap && num == cg.snap->ps.clientNum ) )
		&& !( es->eFlags & ( EF_DEAD | EF_ROTS_COMBAT ) )		// (the second one: fighters under the rules of ROTS)
		&& StandsIn( c, es->torsoAnim ) ) ? qtrue : qfalse;
}

/* qtrue: he plays a clip */
static qboolean Draw( swCast_t *c, int num, qboolean holds )
{
	const centity_t	*cent = &cg_entities[num];
	swClip_t		clip[SC_NUM];
	const swSet_t	*set;
	int				i, part, begin, blend;
	float			at, rate;

	if ( !MayDraw( c, cent, num ) )
	{
		LetGo( c, num );
		return qfalse;
	}
	set = SetOf( cent );
	memset( clip, 0, sizeof( clip ) );
	for ( i = 0; i < SC_NUM; i++ )
	{	// all of a power's, or none
		const char *name = !holds ? c->power->clip[i] : i <= SC_LOOP ? c->power->victim[i] : NULL;
		if ( name && !ClipOf( cent, set, name, &clip[i] ) )
		{
			LetGo( c, num );
			return qfalse;
		}
	}
	if ( clip[SC_STRIKE].strike < 0 )
	{
		clip[SC_STRIKE].strike = c->power->strike;
	}
	part = PartNow( c, clip, cg.time, &begin, &rate );
	blend = c->drawn ? JOIN : TAKE_UP;
	at = PlaceIn( &clip[part], cg.time - begin, rate );
	if ( !cent->noLumbar )
	{
		SetClip( cent, BG_TorsoBone( cent->localAnimIndex ), &clip[part], at, rate, blend );
		if ( cent->localAnimIndex <= 1 )
		{
			SetClip( cent, "Motion", &clip[part], at, rate, blend );
		}
	}
	if ( cent->pe.legs.animationNumber == cent->currentState.legsAnim && ( StandsIn( c, cent->currentState.legsAnim )
		|| ( c->whole && !holds && !PM_RunningAnim( cent->currentState.legsAnim ) && !PM_WalkingAnim( cent->currentState.legsAnim ) ) ) )
	{	// he stands: the server gives it to his legs as well. In a leap it gives them the game's jump, and that is not SWTOR's move. Who runs by his keys goes on running
		SetClip( cent, "model_root", &clip[part], at, rate, c->onLegs ? JOIN : TAKE_UP );
		c->onLegs = qtrue;
	}
	else
	{
		c->onLegs = qfalse;
	}
	c->arms = 0;
	if ( !holds && ( part == SC_STRIKE ? ( cg.time - begin ) * rate >= clip[part].strike - REACHES_BEFORE : (int)c->channel ) )
	{
		c->arms = clip[part].hand != EFH_NONE ? clip[part].hand : c->hand;
	}
	c->first = clip[part].first;
	c->last = clip[part].first + clip[part].frames;
	c->drawn = qtrue;
	c->left = qfalse;
	return qtrue;
}

/*
	whose cast it is and how far it is
*/
static swCast_t *Take( int kind, int num, const entityState_t *es, const swPower_t *power )
{
	swCast_t *c = &casts[kind][num];

	if ( c->power != power || c->carrier != es->number || c->seq != es->modelindex )
	{	// (what the last one has drawn is replaced, or let go in Draw)
		const qboolean	left = c->drawn || c->left ? qtrue : qfalse;
		const int		first = c->first, last = c->last;

		if ( !c->power )
		{
			numCasts++;
		}
		memset( c, 0, sizeof( *c ) );
		c->power = power;
		c->carrier = es->number;
		c->seq = es->modelindex;
		c->left = left;
		c->first = first;
		c->last = last;
	}
	c->frame = frame;
	return c;
}

static void Forget( swCast_t *c, int num )
{
	if ( c->power )
	{
		LetGo( c, num );
		memset( c, 0, sizeof( *c ) );
		numCasts--;
	}
}

static const swPower_t *PowerOf( const expForceDef_t *d )
{
	int i;

	for ( i = 0; i < (int)ARRAY_LEN( powers ); i++ )
	{
		if ( !strcmp( powers[i].id, d->id ) )
		{
			return &powers[i];
		}
	}
	return NULL;
}

static void Times( swCast_t *c, const entityState_t *es, const expForceDef_t *d )
{
	const int	time = es->pos.trTime, windUp = d->castMs + d->releaseMs;

	c->channel = d->kind == EFK_CHANNEL ? qtrue : qfalse;
	c->hand = d->animHand;
	c->whole = ( d->saber == EFR_STRIKE || d->leap || d->jumpMs || d->step ) ? qtrue : qfalse;
	memcpy( c->anims, d->anims, sizeof( c->anims ) );
	switch ( es->eventParm )
	{
	case EFS_NONE:
		return;
	case EFS_CAST:
		c->start = time;
		c->strike = time + Com_Clampi( 0, 60000, es->pos.trDuration ) + d->releaseMs + ( d->saber == EFR_THROW ? d->flightMs + d->returnMs : 0 );
		c->timed = qtrue;
		break;
	case EFS_RELEASE:
		if ( !c->started )
		{
			c->start = time - d->castMs;
		}
		// (the server's strike may wait for something unseen that flies to the target: his hand does not)
		c->strike = time + d->releaseMs;
		c->timed = qtrue;
		break;
	default:
		if ( !c->started )
		{	// seen from here on. Of what has flown it is not known when it left the hand
			if ( es->eventParm != EFS_TRAVEL && ( d->kind == EFK_PROJECTILE || d->releaseSpeed > 0 ) )
			{
				return;
			}
			c->start = c->channel ? time : time - windUp;
			c->strike = time;
			c->timed = windUp > 0 ? qtrue : qfalse;
		}
		if ( d->saber == EFR_THROW && es->eventParm == EFS_TRAVEL )
		{	// his last clip catches them: that is its strike
			c->strike = time + es->pos.trDuration + d->returnMs;
			c->timed = qtrue;
		}
		if ( c->channel && es->eventParm != EFS_CHANNEL && !c->ended )
		{
			c->ended = time;
		}
		break;
	}
	c->started = qtrue;
}

void CG_SwtorCast_End( int num )
{
	Forget( &casts[SW_CASTS][num], num );
}

qboolean CG_SwtorCast_Follow( const entityState_t *es, const expForceDef_t *d, int until )
{
	const swPower_t	*power = PowerOf( d );
	swCast_t		*c;

	if ( !power )
	{	// (his last one may stand in with the same animation)
		Forget( &casts[SW_CASTS][es->clientNum], es->clientNum );
		return qfalse;
	}
	if ( !cg_expandedForceAnims.integer && !casts[SW_CASTS][es->clientNum].power )
	{
		return qfalse;
	}
	c = Take( SW_CASTS, es->clientNum, es, power );
	Times( c, es, d );
	c->until = until;
	return Draw( c, es->clientNum, qfalse );
}

/* who is stunned: the server holds him in one of two animations. The other one is the game's choke */
static void Holds( const snapshot_t *snap, qboolean own )
{
	int i;

	for ( i = 0; i < snap->numEntities; i++ )
	{
		const entityState_t	*es = &snap->entities[i];
		const int			num = es->otherEntityNum2;
		const expForceDef_t	*d;
		const swPower_t		*power;
		swCast_t			*c;

		if ( es->eType != ET_INVISIBLE || es->modelindex2 != EXPFORCE_CARRIER || !( es->torsoAnim & EXPFORCE_KIND( EST_STUN ) )
			|| es->eventParm != EFS_ACTIVE || num < 0 || num >= ENTITYNUM_WORLD || ( num == cg.snap->ps.clientNum ) != own )
		{
			continue;
		}
		d = BG_ExpForce_Net( es->weapon );
		power = d ? PowerOf( d ) : NULL;
		c = &casts[SW_HOLDS][num];
		if ( !power || !power->victim[SC_START] )
		{	// it holds him in place of an earlier one
			if ( c->start <= es->pos.trTime )
			{
				Forget( c, num );
			}
			continue;
		}
		if ( c->power && c->frame == frame && c->start > es->pos.trTime )
		{	// the newest one holds him
			continue;
		}
		c = Take( SW_HOLDS, num, es, power );
		c->start = es->pos.trTime;
		c->started = qtrue;
		c->anims[0] = BG_HasAnimation( cg_entities[num].localAnimIndex, BOTH_SONICPAIN_HOLD ) ? BOTH_SONICPAIN_HOLD : BOTH_CHOKE3;
		c->anims[1] = c->anims[2] = -1;
	}
}

/* the skeleton files are looked at before somebody casts, one figure in each frame */
static void LookAhead( const snapshot_t *snap )
{
	const int		n = snap->numEntities + 1;
	const int		num = ( looked = ( looked + 1 ) % n ) ? snap->entities[looked - 1].number : snap->ps.clientNum;
	const centity_t	*cent = &cg_entities[num];

	if ( ( cent->currentState.eType == ET_PLAYER || cent->currentState.eType == ET_NPC ) && cent->ghoul2 )
	{
		SetOf( cent );
	}
}

void CG_SwtorCast_Frame( const snapshot_t *others, const snapshot_t *own )
{
	int kind, i;

	if ( others && own && cg_expandedForceAnims.integer )
	{
		LookAhead( others );
		Holds( others, qfalse );
		Holds( own, qtrue );
	}
	for ( kind = 0; kind < SW_NUM && numCasts > 0; kind++ )
	{
		for ( i = 0; i < MAX_GENTITIES; i++ )
		{
			swCast_t *c = &casts[kind][i];

			if ( !c->power || ( kind == SW_CASTS && c->frame == frame ) )
			{
				continue;
			}
			// the entity of the cast is gone before his hands are down: the clip goes on for as long as the server's pose
			if ( !others || ( !Draw( c, i, kind == SW_HOLDS ? qtrue : qfalse ) && c->frame != frame ) )
			{
				Forget( c, i );
			}
		}
	}
	frame++;
}

/* map_restart: the figures are made anew */
void CG_SwtorCast_Reset( void )
{
	memset( casts, 0, sizeof( casts ) );
	numCasts = 0;
}

int CG_SwtorCast_Arms( const centity_t *cent )
{
	const int num = cent->currentState.number;

	if ( !numCasts || num < 0 || num >= MAX_GENTITIES || !casts[SW_CASTS][num].drawn )
	{
		return -1;
	}
	return casts[SW_CASTS][num].arms;
}
