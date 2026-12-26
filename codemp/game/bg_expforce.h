// NicJK: the expanded Force powers (g_expandedforcepowers) - their definitions (ext_data/forceabilities/*.ability), the server's
// numbers for them, and the timing and cost rules. Used by the game and the cgame; bg_expforce.c compiles on its own as well.
#pragma once

#include "qcommon/q_shared.h"

#define TAYSTJK_CGFLAG_XFSTATUS (1<<3) // understands private xfstatus commands
#define EXPFORCE_DIR			"ext_data/forceabilities"
#define EXPFORCE_EXT			".ability"
#define EXPFORCE_ICONS			"gfx/expforce"	// pictures from the user's own package (tools/swtorfx/pack.py), never shipped

#define MAX_EXPFORCE			255			// numbers 1 to 255 on the network, 0 = none
#define MAX_EXPFORCE_VISUALS	255
#define MAX_EXPFORCE_PROFILES	32
#define MAX_EXPFORCE_SETS		512			// values that a mode or a profile changes
#define MAX_EXPFORCE_PARAMS		256			// values that all visuals together give to their effects
#define MAX_EXPFORCE_SOUNDS		448			// events that all visuals together play
#define MAX_EXPFORCE_EXTRAS		192			// further effects that all visuals together start
#define EXPFORCE_SHAKES			3			// of one visual
#define EXPFORCE_SOUNDS			8			// of one visual
#define MAX_EXPFORCE_FILE		(128*1024)
#define MAX_EXPFORCE_TICKS		64
#define EXPFORCE_ID				48
#define EXPFORCE_FX				128
#define EXPFORCE_NAMES			1900		// characters in one of the three config strings with the ids: room for all 255
#define EXPFORCE_AFTER_STRIKE	250			// ms that the hands stay after the strike, when recovery_ms ends earlier

// The entity that shows a cast to the clients: ET_INVISIBLE with modelindex2 201; weapon = the power's number, modelindex = a number
// that is new for each cast, clientNum = the caster and otherEntityNum2 = the target (ENTITYNUM_NONE = nobody), pos = when it began
// (trTime), how long it takes and the path, apos = the aim (trBase) and a seed (trTime), torsoAnim = bits, generic1 = how often it hit the
// target or its shield took something (it goes round), otherEntityNum = for one more victim: the first, eventParm = one of these
#define EXPFORCE_CARRIER		201
#define EXPFORCE_ECHO			1			// bit 0: shows the same cast on one more victim. Nothing of the caster's own
#define EXPFORCE_BLOCKED		64			// a saber or Absorb took all of it
#define EXPFORCE_PULSE			128			// with EXPFORCE_ECHO: a ward of his has taken something. clientNum = who has it, otherEntityNum2 = who hit him
#define EXPFORCE_KIND( status )	( 2 << ( EST_IS_OVER( status ) ? EST_OVER : ( status ) ) )	// the bits after it: what the target has of it now, EST_...
typedef enum {
	EFS_NONE,
	EFS_CAST,			// the wind-up
	EFS_CHANNEL,
	EFS_TRAVEL,			// from trBase to the target, or along trDelta without one, in trDuration
	EFS_HIT,			// arrived, at trBase
	EFS_GONE,			// ended without a hit, or what lasted is over
	EFS_ACTIVE,			// arrived as EFS_HIT, and it lasts for trDuration
	EFS_RELEASE			// the wind-up is over and paid for, its animation strikes after trDuration
} expForceState_t;

typedef enum { EST_STUN, EST_ROOT, EST_SLOW, EST_OVER, EST_SHIELD, EST_OVER2, EST_OVER3, EST_RESIST, EST_REPEL, EST_EMPOWER, EST_SPEED, EST_CLOAK, EST_MEND, EST_REFLECT, EST_NUM } expStatusKind_t;	// what a power leaves on somebody (append only)
// Only these numbers contribute to the private HUD. The final slot is the active channel.
// They are written as decimal tokens on changes, never copied into playerState or entityState.
typedef struct { int net, start, end, hits; } expForceHudSlot_t;
#define EST_IS_OVER( status )	( ( status ) == EST_OVER || ( status ) == EST_OVER2 || ( status ) == EST_OVER3 )	// three different ones run side by side; the clients see one bit
#define EST_HARMFUL( k, d )	( (k) == EST_STUN || (k) == EST_ROOT || (k) == EST_SLOW || ( EST_IS_OVER( k ) && (d)->damageOver ) )

typedef enum {
	EFK_INSTANT,		// the effect at once (or after "cast", the moment of the animation where it leaves the hand)
	EFK_CAST,			// the effect after an activation time
	EFK_CHANNEL,		// ticks while it lasts
	EFK_PROJECTILE,		// leaves after "cast" and takes effect where it arrives
	EFK_CINEMATIC,		// visuals only
	EFK_NUM
} expForceKind_t;

typedef enum { EFT_ENEMY, EFT_AIM, EFT_SELF, EFT_ALLY, EFT_GROUND, EFT_NUM } expForceTarget_t;
typedef enum { ERW_ALL, ERW_FORCE, ERW_WEAPON, ERW_NUM } expForceResist_t;	// what a ward keeps off
typedef enum { EFM_FREE, EFM_STOP, EFM_STILL, EFM_NUM } expForceMove_t;	// may the caster walk; EFM_STOP: moving ends it; EFM_STILL: he cannot
typedef enum { EFR_NONE, EFR_HELD, EFR_STRIKE, EFR_THROW, EFR_NUM } expForceSaber_t;	// its own lit saber has to be in his hand; EFR_STRIKE: and that is what hits
typedef enum { EFW_DAMAGE, EFW_CONTROL, EFW_DEFENSE, EFW_MOVEMENT, EFW_SUPPORT, EFW_SPECIAL, EFW_NUM } expForceWheel_t;	// pages of the selector

// where a visual hangs
typedef enum { EFV_CASTER, EFV_PROJECTILE, EFV_IMPACT, EFV_TARGET, EFV_END, EFV_RELEASE, EFV_ARC, EFV_MARK, EFV_NUM } expForceSlot_t;

#define EFU_PLAYER		1
#define EFU_BOT			2
#define EFU_NPC			4

// why a player may not use a power at all. What changes from one second to the next (cooldown, Force, his health) is not in it. The
// server sends the number of each power as a letter from 'a' on ("xfs <classes> <letters>", g_expforce.c), so the order stays
typedef enum {
	EFP_OK,
	EFP_NOT_FOR,
	EFP_TAKEN,
	EFP_SWITCHED_OFF,
	EFP_GRANT,
	EFP_BOSS,
	EFP_DARK,
	EFP_LIGHT,
	EFP_CLASS,
	EFP_FORBIDDEN,		// g_forcePowerDisable has the power of the game that it follows
	EFP_NUM
} expForcePermission_t;

typedef enum { EFA_READY, EFA_COOLDOWN, EFA_FORCE, EFA_NO } expForceAvailable_t;	// what a client shows of it

typedef enum { EFH_NONE, EFH_LEFT, EFH_RIGHT, EFH_BOTH, EFH_NUM } expForceHand_t;		// the hand that an animation stretches out, or that an effect sits on

typedef enum { EFB_NONE, EFB_LIGHTNING, EFB_DRAIN, EFB_NUM } expForceBeam_t;	// the game's own beam (activeForcePass)
typedef enum { EFC_LIGHTNING, EFC_DRAIN, EFC_NUM } expForceCosmetic_t;			// powers of the game that can wear other visuals

#define MAX_EXPFORCE_HITS	8
typedef struct expForceDef_s {
	char	id[EXPFORCE_ID], name[EXPFORCE_ID];
	char	source[96], sourceId[24], provenance[192];
	char	visual[EXPFORCE_ID], icon[MAX_QPATH];
	int		kind, target, power, side, classes, users, wheel, boss, needsGrant, move, homing, saberBlock, maxTargets, breakHit;
	int		castMs, channelMs, tickMs, firstTickMs, recoveryMs, cooldownMs, globalMs;
	int		releaseMs;				// after the wind-up, until its animation strikes: only then it leaves the hand or hits
	int		flightMs;				// so long it flies, however far. In place of speed
	int		returnMs;				// EFR_THROW: and so long back to his hands
	int		charges;				// so many uses are stored, cooldownMs is the time for each
	char	group[24], resets[96];	// who shares the cooldown; the ids whose cooldown it ends
	char	combo[96];				// when one of these of the same caster runs on the victim, comboScale percent of the damage
	int		comboScale;
	int		costStart, costTick, damage, damageTick, heal, healTick, gain, interruptMs;
	int		stunMs, rootMs, slow, slowMs, statusBreakMs;
	int		overMs, overTickMs, damageOver, healOver;
	int		leech;					// percent of the health that its hits take, for the caster
	int		shield, shieldMs, shieldLockMs;
	int		resist, resistMs, resistWhat, resistHits, thorns;	// percent of the damage that is kept off, ERW_..., over after so many hits; back to who hit him
	int		renewMs;				// each hit starts resistMs anew, no longer than this in all
	int		speedScale, speedMs;	// percent of his speed
	int		cloakMs;				// nobody sees him, until he strikes or is hit by a power
	int		reflect, reflectMs;		// percent of the damage of these powers that goes back to who casts them
	int		mend, mendMs, mendWaitMs, mendHits;	// health after a hit, for so long, this far apart, so many times
	int		cleanse;				// so many kinds of harm are taken away: stun, root, damage over time, slow
	int		pull;					// an ally flies to the caster with "speed"
	int		stride;					// he is beside the target at once
	float	mendJump;				// after each time it goes on to another ally this near
	int		repelMs;				// so long every lightsaber bounces off him
	int		repelRadius;			// and already so far around his chest, 0 = where it touches him
	float	cone;					// degrees: everybody in range that far around where he looks, 360 = around him
	int		knockback, knockup, knockdown;	// units a second away from the caster and upwards; and he falls
	int		hold;					// a channel without an end of its own: as long as the key is down and his Force lasts. Without a key it has channel_ms
	int		knockLast;				// a channel does it once, when it ends
	int		saberOff;				// who is hit has his saber go out
	int		empower, empowerMs;		// percent more damage from his own powers of this kind, for so long
	int		areaMs;					// on the ground: it stays there for so long and works every tickMs
	int		blink;					// units: he is there at once, as far as there is room
	int		selfBelow;				// only when his own health is at or below so many percent
	int		saber;					// EFR_...
	char	hits[64];				// of a strike with several blows: "<damage>@<ms from the first one> ...". Then "damage" is their sum
	int		hitCount, hitAt[MAX_EXPFORCE_HITS], hitDamage[MAX_EXPFORCE_HITS];	// (read from it)
	int		afterBlockMs;			// only so long after a parry, his own or one of his blow
	int		leap;					// at the end of the cast he jumps to the target, and he lands with the blow, releaseMs later
	int		jumpMs, airMs;			// so long after the key press his feet leave the ground, and so long he is in the air
	int		airHeight;				// so high, of a leap too. 0: as high as LEAP_PULL makes it
	int		step;					// units towards the target during the cast, until he is beside him
	int		slowEnd;				// percent of the speed at the end of slowMs, on the way there it changes evenly
	int		damageEnd;				// in place of the last damageOver
	float	range, rangeMin, arc, aim, radius, speed;
	float	releaseSpeed;			// the strike waits for something unseen as well that goes to the target so fast
	char	animCast[EXPFORCE_ID], animLoop[EXPFORCE_ID], animRelease[EXPFORCE_ID];
	int		animCastMs;
	int		animReleaseMs;			// animRelease begins so long before the wind-up is over
	int		animFrom[3], animSpeed[3];	// (clients) of cast, loop, release: the ms of the animation where it begins, and percent. 0 = as it is
	int		animHand;				// EFH_...: the hands that these animations use. Nothing is moved by it: it has to agree with the "hand" of the visual
	int		animHoldMs;					// after the release animLoop stays this long, then comes animRelease; part of recoveryMs
	char	soundStart[MAX_QPATH], soundHit[MAX_QPATH];
	int		botWeight, botMin;
	int		bad;					// a mode or a profile gave it values that do not fit together
	int		marks[3];				// how many values are the source's own, calculated from it, ours
	int		anims[3];				// (the server) numbers of the animations, -1 none
	char	file[32];
	int		line;
} expForceDef_t;

// the caster's own camera
typedef struct expForceShake_s {
	int		slot;					// counted from: EFV_CASTER the key press, EFV_RELEASE the end of the cast
	float	strength;				// as SWTOR's record has it, 0 = none
	int		ms, delay;
} expForceShake_t;

typedef struct expForceVisual_s {
	char	name[EXPFORCE_ID];
	char	fx[EFV_NUM][EXPFORCE_FX], fallback[EFV_NUM][MAX_QPATH];
	int		delay[EFV_NUM], again[EFV_NUM];	// again: ms after which it starts anew while the state lasts, 0 = never
	int		stop[EFV_NUM];			// ms after which it is stopped, 0 = by itself or with the state
	int		swap[EFV_NUM];			// 1: its caster is the target and its target the caster. 2: both are the caster
	int		once[EFV_NUM];			// not for the further victims
	int		fromFirst;				// the impact on a further victim comes from the first one
	char	startBone[32];			// where the projectile leaves the caster, "" = where the server has it
	float	tilt;					// of thrown sabers: degrees that their spin leans to the side, each to its own
	int		away[2];				// his weapon is out of his hands from so many ms after the beginning of the cast until so many; until -1 = as long as the hands are at it
	int		awayTarget;				// so is the victim's while it holds him
	int		flight;					// the arc flies from its first side to its second one in so many ms
	float	flies;					// the projectile of a power that hits at once: only its look flies, so fast, and the impact waits for it
	expForceShake_t	shake[EXPFORCE_SHAKES];
	int		needsHit;				// a hit of which nothing got through does not show the impact
	int		hostMoves;				// the projectile effect has no motion of its own: it is carried along the path. 2: its target's side as well
	int		beam;
	int		hand;					// EFH_...: the hands of the caster on which its effects sit, as their files have it. EFH_NONE = on neither, or not said
	char	file[32];
	int		line;
} expForceVisual_t;

typedef struct expForceParam_s {
	int		visual, slot;			// visual: its place in bgExpForceVisuals
	char	name[32], value[128];
} expForceParam_t;

// one more effect that begins with that of a slot; it plays to its own end
typedef struct expForceExtra_s {
	int		visual, slot;			// visual: its place in bgExpForceVisuals
	int		delay, stop;			// ms from where the slot begins, without the slot's own delay; stop 0 = by itself
	int		onTarget;				// both its sides are the target
	int		onSelf;					// or the caster
	int		with;					// it ends when that of the slot is ended: for one that never ends by itself
	char	fx[EXPFORCE_FX];
} expForceExtra_t;

// a sound event that SWTOR's record of the power names, beside those in its effects
typedef struct expForceSound_s {
	int		visual;					// its place in bgExpForceVisuals; those of one visual stand together
	int		slot;					// counted from: EFV_CASTER the key press, EFV_RELEASE the end of the cast, EFV_IMPACT the hit, EFV_TARGET when it holds him, EFV_END when that is over
	int		delay, onTarget;
	int		loop;					// it ends with the cast, one of EFV_RELEASE with the hit
	char	event[80];
} expForceSound_t;

typedef struct expForceProfile_s {
	char	name[EXPFORCE_ID];
	char	allow[1024], deny[256], grant[256];		// ids, "name*" for several, "*" for all
	char	file[32];
	int		line;
} expForceProfile_t;

extern expForceDef_t		bgExpForce[MAX_EXPFORCE];
extern int					bgNumExpForce;
extern expForceVisual_t		bgExpForceVisuals[MAX_EXPFORCE_VISUALS];
extern int					bgNumExpForceVisuals;
extern expForceParam_t		bgExpForceParams[MAX_EXPFORCE_PARAMS];
extern int					bgNumExpForceParams;
extern expForceExtra_t		bgExpForceExtras[MAX_EXPFORCE_EXTRAS];
extern int					bgNumExpForceExtras;
extern expForceSound_t		bgExpForceSounds[MAX_EXPFORCE_SOUNDS];
extern int					bgNumExpForceSounds;
extern expForceProfile_t	bgExpForceProfiles[MAX_EXPFORCE_PROFILES];
extern int					bgNumExpForceProfiles;
extern int					bgExpForceErrors, bgExpForceWarnings;	// of the last load

extern const char *const	bgExpForceKindNames[EFK_NUM + 1];
extern const char *const	bgExpForceTargetNames[EFT_NUM + 1];
extern const char *const	bgExpForceMoveNames[EFM_NUM + 1];
extern const char *const	bgExpForceWheelNames[EFW_NUM + 1];
extern const char *const	bgExpForceSlotNames[EFV_NUM + 1];
extern const char *const	bgExpForceHandNames[EFH_NUM + 1];
extern const char *const	bgExpForceClassNames[];
extern const char *const	bgExpForceUserNames[];
extern const char *const	bgExpForcePermissionNames[EFP_NUM + 1];		// "<the power> ..."

// the registry
void						BG_ExpForce_Clear( void );
int							BG_ExpForce_ParseText( const char *text, const char *file );	// how many errors
qboolean					BG_ExpForce_Activate( int mode, const char *profile );			// after all files. qfalse: no such profile
int							BG_ExpForce_Find( const char *id );								// index, or -1
qboolean					BG_ExpForce_GoodId( const char *id );							// a-z 0-9 _ and not too long: nothing else goes into a command
const expForceVisual_t *	BG_ExpForce_Visual( const char *name );
const expForceProfile_t *	BG_ExpForce_Profile( const char *name );
qboolean					BG_ExpForce_InList( const char *list, const char *id );
const char *				BG_ExpForce_Cosmetic( const char *set, int power );				// "" = none
const char *				BG_ExpForce_OneOf( const char *words, int seed );				// one of them, the same for the same seed
int							BG_ExpForce_Classes( const char *names );						// bits, -1 = an unknown name
unsigned int				BG_ExpForce_Hash( void );										// of what counts for the rules, in the server's order
const char *				BG_ExpForce_Describe( const expForceDef_t *def, int line );		// for the console, "" after the last

// the server's numbers
void						BG_ExpForce_MakeList( const expForceProfile_t *profile );
void						BG_ExpForce_ListString( int part, char *out, int size );		// part 0 to 2
int							BG_ExpForce_ReadList( const char *part0, const char *part1, const char *part2 );	// how many are unknown here
int							BG_ExpForce_Count( void );
int							BG_ExpForce_PoseAt( const expForceDef_t *def, int age, int left );	// in the wind-up and the channel: which of "anims". left: ms of the wind-up, -1 = a channel
expForceDef_t *				BG_ExpForce_Net( int net );										// NULL when unknown
const char *				BG_ExpForce_NetName( int net );									// as the server says, "" = none, or no valid id
int							BG_ExpForce_NetByName( const char *id );						// 0 = none

// a channel's ticks
typedef struct expForceClock_s {
	int		now, next, left, tickMs;
} expForceClock_t;

qboolean	BG_ExpForce_Helps( const expForceDef_t *def );		// it is for friends
int							BG_ExpForce_NumTicks( const expForceDef_t *def );
void						BG_ExpForce_StartClock( expForceClock_t *clock, const expForceDef_t *def, int now );
int							BG_ExpForce_RunClock( expForceClock_t *clock, int now );		// ticks to do now

// cooldowns of one caster
#define EXPFORCE_COOLDOWNS		32
typedef struct expForceCooldowns_s {
	struct {
		int		net, start, ms;
		int		each;				// of these ms, for one use of a power with charges
		int		lockStart, lockMs;	// he was interrupted: not before then, however many uses there are
	} item[EXPFORCE_COOLDOWNS];
	int		globalStart, globalMs;
} expForceCooldowns_t;

void						BG_ExpForce_SetCooldown( expForceCooldowns_t *cd, int net, int now, int ms );
void						BG_ExpForce_SetGlobal( expForceCooldowns_t *cd, int now, int ms );
void						BG_ExpForce_LockCooldown( expForceCooldowns_t *cd, int net, int now, int ms );	// not for so long, beside its own cooldown and uses
void						BG_ExpForce_Resets( expForceCooldowns_t *cd, int net, int now );		// ends those that this power's "resets" names
int							BG_ExpForce_CooldownKey( int net );										// the number under which it is kept: one for a whole "group"
int							BG_ExpForce_CooldownLeft( const expForceCooldowns_t *cd, int net, int now );	// until the next use
int							BG_ExpForce_Charges( const expForceCooldowns_t *cd, int net, int now );	// how many uses are ready

int							BG_ExpForce_Scale( int value, float scale );					// a cost, a time or damage by a server's scale
int							BG_ExpForce_StartCost( const expForceDef_t *def, float scale );	// what must be there to begin: the start and the first tick
void						BG_ExpForce_Square( const expForceDef_t *def, const char *name, vec4_t back, vec4_t rim, char two[3] );	// the look of one without a picture
expForceAvailable_t			BG_ExpForce_Available( int permission, int cooldownLeft, int force, int startCost );	// force -1 = not known

#if defined(_GAME) || defined(_CGAME) || defined(UI_BUILD)
void						BG_ExpForce_LoadFiles( void );
#endif

#ifdef _GAME
struct gentity_s;
struct bot_state_s;

// g_expforce.c - the casts. With g_expandedforcepowers 0 each of these returns at once
void		ExpForce_Init( void );
qboolean	ExpForce_On( void );
void		ExpForce_RunFrame( void );
void		ExpForce_CancelAll( void );
void		ExpForce_Cancel( struct gentity_s *ent, qboolean flying );	// what it casts now; with flying also what is on its way
void		ExpForce_ClientBegin( struct gentity_s *ent );
void		ExpForce_ClientGone( struct gentity_s *ent );
void		ExpForce_Userinfo( int clientNum, const char *userinfo );
void		ExpForce_EntityFreed( struct gentity_s *ent );
void		ExpForce_ClientCmd( struct gentity_s *ent, const usercmd_t *cmd );
void		ExpForce_Tick( struct gentity_s *self );
void		ExpForce_Cinematic( int net, const vec3_t from, const vec3_t to, struct gentity_s *target, float speed );
void		Cmd_ExpForce_f( struct gentity_s *ent );
void		Svcmd_ExpForce_f( void );
void		SP_target_expandedforce( struct gentity_s *self );

const char *ExpForce_Refuse( struct gentity_s *ent, int net );									// why not now, NULL = may. Without its target
const char *ExpForce_Cast( struct gentity_s *ent, int net, qboolean held, struct gentity_s *target );	// target: NULL = where it looks. NULL = began
qboolean	ExpForce_Reaches( struct gentity_s *ent, int net, struct gentity_s *target );		// range and line of sight
qboolean	ExpForce_InRange( const struct gentity_s *ent, int net, const struct gentity_s *target );	// of these the range alone, and he is not protected now
qboolean	ExpForce_SabersAway( const struct gentity_s *ent );								// he has thrown both, his hands are empty
qboolean	ExpForce_SaberBlocks( const struct gentity_s *victim );							// a power that a saber blocks
expForceDef_t *ExpForce_Casting( const struct gentity_s *ent );									// NULL = nothing
qboolean	ExpForce_Friends( struct gentity_s *a, struct gentity_s *b );
qboolean	ExpForce_HasStatus( const struct gentity_s *ent, expStatusKind_t kind );
qboolean	ExpForce_HasOver( const struct gentity_s *ent, const expForceDef_t *def );		// what this power does over time runs on him
qboolean	ExpForce_ShieldReady( const struct gentity_s *ent );							// he may get one
qboolean	ExpForce_Held( const struct gentity_s *ent );									// stunned
void		ExpForce_Gravity( struct gentity_s *ent );									// a leap is pulled down harder than a jump
void		ExpForce_Speed( struct gentity_s *ent );										// the speed that his state leaves him
int			ExpForce_Absorb( struct gentity_s *targ, struct gentity_s *attacker, int take, int dflags, int mod );	// what his ward and his shield leave of the damage
qboolean	ExpForce_Repels( struct gentity_s *targ, struct gentity_s *attacker );			// a blade of the attacker touches him: it bounces off
qboolean	ExpForce_BladeStops( struct gentity_s *self, const vec3_t start, const vec3_t end );	// his swinging blade has come to somebody's bubble and bounces off
int			ExpForce_RepelRadius( struct gentity_s *targ );		// the size of that bubble, 0 = none
#define MAX_EXPFORCE_NPC	4			// powers of one NPC
void		ExpForce_NPCGive( struct gentity_s *npc, int net, int weight );
int			ExpForce_NPCPowers( const struct gentity_s *npc, int *nets, int *weights );

// ai_expforce.c - when bots and NPCs use them
qboolean	ExpForce_NPCThink( struct gentity_s *npc, float enemyDist );	// qtrue: it is busy with one
void		ExpForce_NPCKey( struct gentity_s *npc, const char *value );	// "expandedForce" in a .npc file
void		Bot_ExpandedForce( struct bot_state_s *bs );
void		Bot_ExpandedForceCmd( struct bot_state_s *bs, usercmd_t *cmd );
const char	*Bot_ExpandedForceWhy( int client );						// NULL = no bot
const char	*ExpForce_Tally( int client );								// casts, refused presses and the last reason
#endif

// for the movement that game and cgame share
#ifdef _GAME
#define EXPFORCE_IS_ON		ExpForce_On()
#elif defined(_CGAME)
#define EXPFORCE_IS_ON		cgs.expForce
#endif
