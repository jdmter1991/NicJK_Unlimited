/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code.

NicJK is free software; you can redistribute it and/or modify it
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

#pragma once

// Filename:-	bg_rots.h
//
// The fighters of "Revenge of the Sith": the file ext_data/rots/rots.dat, the state of one fighter, the interpreter.
//
//	1  the file				records of rots.dat, written by tools/rots
//	2  loaded data			rotsData_t
//	3  input				rotsPad_t, rotsTracker_t
//	4  the fighter			rotsSim_t
//	5  the world			rotsEnv_t, callbacks
//	6  result of a tick		rotsMove_t, rotsTick_t
//	7  a run of byte code	rotsRun_t, for the authors of script functions
//	8  the network			ps.ammo[10..15] and entityState.pos.trDuration
//	9  functions of bg_rots.c
//	10 bg_rots_rules.c		hits, reactions, windows, damage, Force
//
// Units. The scripts and rotsSim_t count in units of the original ("game units"), with the axes of Jedi Academy:
// x forward, y left, z up, yaw in degrees counter-clockwise. The original has x right, y up, z forward; a direction of it
// has yaw = atan2( -x, z ), and its angles against the body (0x177EB0) are positive to the left, like yaw.
// rotsEnv_t, rotsMove_t and rotsTick_t speak the units of the map:
// map = game * ROTS_UNIT * BG_RotsSize() for root motion and capsules, game * ROTS_UNIT for all other distances.
//
// A tick is 1/60 s. Its number is commandTime * 60 / 1000 in 64 bits.

#include <stddef.h>
#include <stdint.h>

#if defined( _GAME ) || defined( _CGAME )
	#include "qcommon/q_shared.h"
#else	// the test program
	typedef float vec3_t[3];
	typedef enum { qfalse, qtrue } qboolean;
#endif

// stops the compiler when a record has another size than tools/rots writes
#define ROTS_SIZE( type, bytes )	typedef char type##_size[ sizeof( type ) == ( bytes ) ? 1 : -1 ]

#define ROTS_TICKS			60			// a second
#define ROTS_UNIT			0.858f		// map units in one unit of the original
#define ROTS_NONE			0xFFFF		// no sequence, slot, block, row ...
#define ROTS_BY_DEFAULT		( -0x200 )	// blend or start frame of a link: the sequence's own

#define ROTS_MAX_SLOTS		2048		// 11 bits on the wire
#define ROTS_MAX_VARS		256
#define ROTS_MAX_WINDOWS	32
#define ROTS_MAX_LIMBS		16
#define ROTS_MAX_BLADES		4
#define ROTS_MAX_STATES		8
#define ROTS_MAX_PARAMS		4			// of an event
#define ROTS_MAX_FORCE		1500


/*
===========================================================================
1	THE FILE

Little-endian. Header, directory, then the lumps, each at an offset that divides by 4. A lump is a table of records of
one size. "String" is an offset into ROTSL_STRINGS, 0 = "". "Block" is an index into ROTSL_BLOCKS or ROTS_NONE.
"Name" is an index into ROTSL_NAMES or ROTS_NONE.
===========================================================================
*/

#define ROTS_DAT_PATH		"ext_data/rots/rots.dat"
#define ROTS_DAT_IDENT		0x53544F52	// "ROTS"
#define ROTS_DAT_VERSION	5			// every change of a record, an op code or an enum below counts it up

typedef enum {
	ROTSL_STRINGS,		// bytes, every text ends with 0
	ROTSL_WORDS,		// 32-bit constants of the byte code, int or float
	ROTSL_SHORTS,		// uint16_t, lists
	ROTSL_CODE,			// uint32_t, instructions
	ROTSL_BLOCKS,		// rotsBlock_t
	ROTSL_FUNCS,		// rotsFunc_t, by address
	ROTSL_HELPERS,		// rotsHelper_t
	ROTSL_VARS,			// rotsVar_t
	ROTSL_NAMES,		// uint32_t strings: names of sequences, sorted without regard to case
	ROTSL_ATTACKS,		// uint32_t strings: attack names, sorted the same way
	ROTSL_WINDOWS,		// uint32_t strings: names of counter windows; the index is the bit
	ROTSL_PLACES,		// uint32_t strings: bones that spawned volumes start from
	ROTSL_CLIPS,		// rotsClip_t
	ROTSL_ROOT,			// rotsRoot_t, one a tick
	ROTSL_TRACKS,		// rotsTrack_t
	ROTSL_SAMPLES,		// int16_t
	ROTSL_CUES,			// rotsCue_t
	ROTSL_SEQS,			// rotsSeq_t, one for each function
	ROTSL_STEPS,		// rotsStep_t
	ROTSL_CLASSES,		// rotsClass_t, all classes of the program; bit n of a class mask is class n
	ROTSL_SLOTS,		// rotsSlot_t
	ROTSL_SLOTOF,		// uint16_t: slot of a name, one line of ROTSL_NAMES entries for each playable class
	ROTSL_SUBS,			// rotsSub_t
	ROTSL_STATES,		// rotsState_t
	ROTSL_WALLS,		// rotsWall_t
	ROTSL_LIMBS,		// rotsLimb_t
	ROTSL_OBJECTS,		// rotsObject_t
	ROTSL_ROWS,			// rotsRow_t, attack table
	ROTSL_SETS,			// rotsReactSet_t
	ROTSL_MOVES,		// rotsReactMove_t
	ROTSL_RULES,		// rotsReact_t
	ROTSL_COUNTERS,		// rotsCounter_t: which sequence answers which counter window
	ROTSL_ROWOF,		// uint16_t: attack row of an attack name, one line of ROTSL_ATTACKS entries for each playable class
	ROTSL_COUNT
} rotsLumpNum_t;

typedef struct rotsLump_s {
	uint32_t	offset;			// from the start of the file
	uint32_t	count;			// records
	uint32_t	size;			// of one record
} rotsLump_t;

typedef struct rotsHeader_s {
	uint32_t	ident;
	uint32_t	version;
	uint32_t	fileSize;
	uint32_t	crc;			// CRC-32 (zlib) of everything behind this field
	uint8_t		program[16];	// "program.md5" of the JSON
	uint32_t	numLumps;		// ROTSL_COUNT
	uint32_t	reserved;		// 0
	rotsLump_t	lumps[ROTSL_COUNT];
} rotsHeader_t;

// ------------------------------------------------------------------------------------------------------- byte code
//
// A stack machine with cells of 32 bits. The compiler has settled every type, so an instruction never looks at one.
// An instruction is one word: bits 0-7 op code, 8-15 a, 16-31 b. The jump distance b is signed and counts from the
// next instruction. x is the cell below the top, y the top.

typedef enum {
	ROP_END,			// leaves the block; in a helper that returns something the result lies on the stack
	ROP_INT,			// push b, signed
	ROP_WORD,			// push ROTSL_WORDS[b]
	ROP_VAR,			// push variable b of a: 0 own, 1 partner (0 without a partner)
	ROP_SET_VAR,		// pop into variable b of a, cut to the size of the variable
	ROP_TEMP,			// push temporary b
	ROP_SET_TEMP,		// pop into temporary b
	ROP_ARG,			// push argument cell b of the helper
	ROP_PARAM,			// push parameter b of the event
	ROP_POP,			// drop b cells
	ROP_JUMP,			// always
	ROP_JUMP_ZERO,		// pop, jump if 0
	ROP_JUMP_SET,		// pop, jump if not 0
	ROP_CALL,			// function b of the dictionary with a argument cells; pushes rotsFunc_t.ret cells
	ROP_HELPER,			// helper b with a argument cells; pushes rotsHelper_t.ret cells

	ROP_ADD,			// x + y, wraps around
	ROP_SUB,
	ROP_MUL,
	ROP_DIV,			// signed, towards zero; by zero gives 0
	ROP_MOD,			// sign of x; by zero gives 0
	ROP_NEG,			// -y
	ROP_AND,			// bits
	ROP_OR,
	ROP_XOR,
	ROP_SHL,			// y & 31
	ROP_SHR,			// signed
	ROP_SHR_U,
	ROP_BIT_NOT,		// ~y
	ROP_NOT,			// !y

	ROP_EQ,				// results are 0 or 1; for int, bool and every kind of index
	ROP_NE,
	ROP_LT,				// signed
	ROP_LE,
	ROP_GT,
	ROP_GE,
	ROP_LT_U,			// unsigned
	ROP_LE_U,
	ROP_GT_U,
	ROP_GE_U,

	ROP_ADD_F,			// float
	ROP_SUB_F,
	ROP_MUL_F,
	ROP_DIV_F,			// by zero gives 0
	ROP_NEG_F,
	ROP_ABS_F,
	ROP_EQ_F,			// every comparison with a NaN gives 0, ROP_NE_F gives 1
	ROP_NE_F,
	ROP_LT_F,
	ROP_LE_F,
	ROP_GT_F,
	ROP_GE_F,

	ROP_TO_FLOAT,		// signed int -> float
	ROP_TO_INT,			// float -> int, towards zero
	ROP_COUNT
} rotsOp_t;

#define ROP_CODE( word )	( ( word ) & 0xFF )
#define ROP_A( word )		( ( ( word ) >> 8 ) & 0xFF )
#define ROP_B( word )		( ( word ) >> 16 )
#define ROP_B_SIGNED( word )	( (int16_t)( ( word ) >> 16 ) )

#define ROTS_MAX_STACK		64			// cells of one block, with its calls' arguments
#define ROTS_MAX_TEMPS		64
#define ROTS_MAX_CELLS		16			// arguments of one call
#define ROTS_MAX_DEPTH		8			// helpers in helpers
#define ROTS_MAX_WORK		20000		// instructions of one pass; more is an error of the data

typedef union rotsCell_u {
	int32_t		i;
	uint32_t	u;
	float		f;
} rotsCell_t;

typedef struct rotsBlock_s {
	uint32_t	first;			// in ROTSL_CODE
	uint16_t	count;			// instructions, the last one is ROP_END
	uint8_t		stack;			// deepest stack
	uint8_t		temps;
} rotsBlock_t;
ROTS_SIZE( rotsBlock_t, 8 );

typedef enum {
	ROTSK_GAMEPLAY,		// without an implementation its sequence is incomplete and never starts
	ROTSK_HELPER,		// calculates only; the same rule
	ROTSK_PRESENTATION,	// may be missing: does nothing, gives 0
	ROTSK_LEVEL,		// doors, climbing ...: the same
	ROTSK_BOT,			// the same, but rots_list names it
	ROTSK_COUNT
} rotsFuncKind_t;

typedef struct rotsFunc_s {
	uint32_t	address;		// in the original; binds the function to its implementation
	uint32_t	name;			// string
	uint8_t		kind;			// rotsFuncKind_t
	uint8_t		cells;			// arguments
	uint8_t		ret;			// cells of the result, 0 to 3
	uint8_t		pure;			// changes nothing
} rotsFunc_t;
ROTS_SIZE( rotsFunc_t, 12 );

// Functions of our own in the dictionary, for what the original reads straight from memory. So low an address does not
// occur in the original. A sequence argument of ROTS_NONE means the running one.
#define ROTSN_SEQ_SPEED			1			// ( seq ) -> float, the speed in its record
#define ROTSN_SEQ_FRAMES		2			// ( seq ) -> int, ticks of its clip
#define ROTSN_STATE_PRIORITY	3			// () -> int, of the running state: 10, 20, 30, 70, 80, 800
#define ROTSN_STATE_TICK		4			// (), runs ROTSS_TICK of the running state
#define ROTSN_STATE_TICK2		5			// (), runs ROTSS_TICK2 of the running state
#define ROTSN_STATE_LEAVE		6			// (), runs ROTSS_LEAVE of the running state: a committed sequence plays

typedef struct rotsHelper_s {	// a function of the original's scripts, translated like the sequences
	uint32_t	address;
	uint32_t	name;			// string
	uint16_t	block;
	uint8_t		cells;
	uint8_t		ret;			// 0 or 1
} rotsHelper_t;
ROTS_SIZE( rotsHelper_t, 12 );

typedef enum {
	ROTST_I32,
	ROTST_F32,
	ROTST_U8,
	ROTST_I8,
	ROTST_U16,
	ROTST_I16
} rotsVarType_t;

// Variables that C code reads or writes beside the scripts. The number behind the name is the offset in the original.
typedef enum {
	ROTSR_NONE,				// only the scripts use it
	ROTSR_STATE,			// 0x10	index of the running state
	ROTSR_TURN_RATE,		// 0x34
	ROTSR_BLOCK_UP,			// 0x77
	ROTSR_BLOCK_TARGET,		// 0xA0
	ROTSR_STATE_MASK,		// 0xC0	asked by wall rules
	ROTSR_STICK_ANY,		// 0xE0	left stick against the camera
	ROTSR_STICK_FORWARD,	// 0xE3	is it pushed there at all
	ROTSR_STICK_BACK,		// 0xE4
	ROTSR_STICK_LEFT,		// 0xE1
	ROTSR_STICK_RIGHT,		// 0xE2
	ROTSR_STICK_X,			// 0xE8	to the right
	ROTSR_STICK_Y,			// 0xEC	ahead
	ROTSR_STICK,			// 0xF0	0 to 1
	ROTSR_STICK_ANGLE,		// 0xFC	against the body, positive to the RIGHT (0x178250), unlike 0x177EB0
	ROTSR_MOVE_X,			// 0x104
	ROTSR_MOVE_Y,			// 0x108
	ROTSR_MOVE,				// 0x10C
	ROTSR_MOVE_ANGLE,		// 0x114
	ROTSR_FRAME,			// 0x120	whole frame of the pass; 1 - blend to 0 while a new clip waits
	ROTSR_START_FRAME,		// 0x124
	ROTSR_HELD,				// 0x1D3
	ROTSR_CHARGED,			// 0x1D4
	ROTSR_IS_NPC,			// 0x1D6
	ROTSR_JUMP_LATCHED,		// 0x1D9
	ROTSR_NO_INPUT,			// 0x1DA
	ROTSR_STALK_MODE,		// 0x1EC	1 block, 2 saber thrown, 3 grasp
	ROTSR_CAN_HEAL,			// 0x2D9
	ROTSR_CAN_GRASP,		// 0x2DB
	ROTSR_CAN_PUSH,			// 0x2DC
	ROTSR_CAN_LIGHTNING,	// 0x2DD
	ROTSR_CAN_STUN,			// 0x2DE
	ROTSR_CAN_THROW,		// 0x2DF
	ROTSR_SABER_THROWN,		// 0x2F9
	ROTSR_COST_LIGHTNING,	// 0x330
	ROTSR_COST_STUN,		// 0x334
	ROTSR_COST_THROW,		// 0x338
	ROTSR_COST_PUSH,		// 0x33C
	ROTSR_COST_GRASP,		// 0x340
	ROTSR_LOCK_SCORE,		// 0x364
	ROTSR_LOCK_WINDOW,		// 0x368
	ROTSR_LOCK_TICKS,		// 0x36C
	ROTSR_COUNT
} rotsRole_t;

typedef struct rotsVar_s {
	uint32_t	name;			// string
	uint16_t	offset;			// in the original's script instance
	uint8_t		type;			// rotsVarType_t
	uint8_t		role;			// rotsRole_t
} rotsVar_t;
ROTS_SIZE( rotsVar_t, 8 );

// ----------------------------------------------------------------------------------------------------------- clips

typedef struct rotsClip_s {
	uint32_t	name;			// string; the same as in clips.txt of the rig
	uint16_t	ticks;			// frames are 0 to ticks - 1
	uint8_t		numTracks;
	uint8_t		numCues;
	uint32_t	firstRoot;		// ticks records in ROTSL_ROOT; 0xFFFFFFFF = stands on the spot
	uint32_t	firstTrack;
	uint32_t	firstCue;
	uint16_t	reserved;		// 0
	uint16_t	walksIn;		// 1 = the places count from where the fighter stood before: he goes to the first one while the clip fades in
} rotsClip_t;
ROTS_SIZE( rotsClip_t, 24 );

typedef struct rotsRoot_s {		// where the character stands at a tick of the clip, seen from its place at frame 0 (see walksIn)
	float		x, y;			// game units
	float		yaw;			// degrees, not cut at 360
} rotsRoot_t;
ROTS_SIZE( rotsRoot_t, 12 );

typedef enum {
	ROTSTRACK_BLADE,	// index 0 right hand, 1 left hand, 2 and 3 the lower hands of Grievous
	ROTSTRACK_LIMB,		// index in the class's limbs
	ROTSTRACK_PARTNER,	// where the partner of a paired move stands
	ROTSTRACK_PLACE,	// index in ROTSL_PLACES
	ROTSTRACK_HIPS		// index 0; the clips without it have one height for each class: rotsSlot_t.hips
} rotsTrackKind_t;

// Samples are 1/ROTS_POINT game units in the space of the character (origin at the floor, turned by the body yaw).
// Blade and limb: 6 numbers a tick, both ends of the capsule. Partner: 4 numbers, x y z and the yaw (65536 = 360).
// Place: 4 numbers, x y z 0. Hips: their height.
#define ROTS_POINT			64.0f

typedef struct rotsTrack_s {
	uint32_t	first;			// in ROTSL_SAMPLES
	uint16_t	from;			// first tick of the clip with a sample
	uint16_t	count;			// ticks with a sample
	uint8_t		kind;			// rotsTrackKind_t
	uint8_t		index;
	uint16_t	reserved;
	float		radius;			// game units, before the scale that the sequence sets
} rotsTrack_t;
ROTS_SIZE( rotsTrack_t, 16 );

typedef enum {
	ROTSCUE_STEP_LEFT,
	ROTSCUE_STEP_RIGHT,
	ROTSCUE_SOUND,
	ROTSCUE_EFFECT
} rotsCueKind_t;

typedef struct rotsCue_s {
	uint16_t	tick;
	uint8_t		kind;			// rotsCueKind_t
	uint8_t		reserved;
	uint32_t	name;			// string
} rotsCue_t;
ROTS_SIZE( rotsCue_t, 8 );

// ------------------------------------------------------------------------------------------------------- sequences

// Flags of a sequence: bit n & 31 of flags[n >> 5]. The running copy in rotsSim_t can be changed by the script.
typedef enum {
	ROTSQ_COMMITTED = 1,
	ROTSQ_REACTION,
	ROTSQ_BLOCK,
	ROTSQ_FALLING,
	ROTSQ_STALK,
	ROTSQ_ATTACK,
	ROTSQ_OPTIONAL,
	ROTSQ_IN_AIR,
	ROTSQ_CAN_CARRY,
	ROTSQ_SUSPENDED,
	ROTSQ_LOOPED,
	ROTSQ_LEDGE_GRAB,
	ROTSQ_IDLE,
	ROTSQ_INTERACTION,
	ROTSQ_KNOCKDOWN,
	ROTSQ_GRAB,
	ROTSQ_GRAB_REACT,
	ROTSQ_FLYING,
	ROTSQ_CRAWL,
	ROTSQ_FACE_DOWN,
	ROTSQ_WALL_SPLAT,
	ROTSQ_COUNTER,
	ROTSQ_LOW,
	ROTSQ_ONE_HIT,
	ROTSQ_NO_LAYER = 30,
	ROTSQ_LOCKED = 34,
	ROTSQ_OWN_FRICTION = 40,
	ROTSQ_FORCE_MELEE = 44,
	ROTSQ_MOVES_EACH_TICK = 46,		// the original moves the others once for each picture
	ROTSQ_ALT_STANCE = 50,
	ROTSQ_FORCE_ATTACK,
	ROTSQ_LIGHT_ATTACK,
	ROTSQ_STRONG_ATTACK,
	ROTSQ_SKILLZ,
	ROTSQ_FORCE_THROWN,
	ROTSQ_DOUBLE_OVER,
	ROTSQ_DOUBLE_OVER_2,
	ROTSQ_NON_REACTIVE,
	ROTSQ_ON_KNEES,
	ROTSQ_SABER_LOCK
} rotsSeqFlag_t;

// the column SeqCategory of the tables, as bits
#define ROTSC_IDLE			0x0001
#define ROTSC_WALKING		0x0002
#define ROTSC_TURNING		0x0004
#define ROTSC_STALKING		0x0008
#define ROTSC_FALLING		0x0010
#define ROTSC_DEATH			0x0020
#define ROTSC_ALT_STANCE	0x0040		// from here on asked in the running flags
#define ROTSC_KNOCKDOWN		0x0080
#define ROTSC_FACE_DOWN		0x0100
#define ROTSC_SUSPENDED		0x0200
#define ROTSC_IN_AIR		0x0400
#define ROTSC_BLOCK			0x0800
#define ROTSC_NON_REACTIVE	0x1000
#define ROTSC_SABER_LOCK	0x2000
#define ROTSC_REACTION		0x4000

typedef enum {
	ROTSP_START,		// once, before the first tick
	ROTSP_LEAVE,		// once, when another sequence starts
	ROTSP_END,			// the play list is over
	ROTSP_FRAMES,		// every whole frame, before the code of the step
	ROTSP_COUNT
} rotsPass_t;

typedef struct rotsSeq_s {
	uint32_t	name;			// string
	uint32_t	address;		// of its function
	float		speed;
	uint32_t	flags[2];
	uint32_t	firstStep;
	uint16_t	numSteps;
	uint16_t	category;		// ROTSC_*
	uint16_t	pass[ROTSP_COUNT];	// blocks
	uint16_t	next;			// name of the sequence that follows by itself, or ROTS_NONE
	int16_t		nextBlend;
	int16_t		nextStart;
	uint16_t	reserved;
} rotsSeq_t;
ROTS_SIZE( rotsSeq_t, 44 );

#define ROTS_NO_FRAME		( -1024 )	// rotsSim_t.lastFrame
#define ROTS_LAST			0x7FFF		// the last frame: ticks - 1, in a looped sequence ticks - 2
#define ROTS_BEFORE_LAST( n )	( ROTS_LAST - ( n ) )	// "last-n", n up to 255

typedef enum {
	ROTSSTEP_RANGE,		// first to last, one frame a tick times the speeds; last < first plays backwards
	ROTSSTEP_VAR,		// a range as fast or slow as it takes for the sequence to last rotsSim_t.varLength ticks
	ROTSSTEP_REPEAT,	// stands at first for ticks ticks
	ROTSSTEP_TWEEN		// from first to last in ticks ticks
} rotsStepKind_t;

typedef struct rotsStep_s {		// one entry of the play list, with its own code
	int16_t		first;			// below 0: the code is asked while the clip waits as well; it plays from 0
	int16_t		last;			// below 0: this entry has only the code for the wait
	uint16_t	ticks;
	uint16_t	block;			// runs at every whole frame of the step
	uint8_t		kind;			// rotsStepKind_t
	uint8_t		reserved[3];
} rotsStep_t;
ROTS_SIZE( rotsStep_t, 12 );

// --------------------------------------------------------------------------------------------------------- classes

typedef enum {
	ROTSH_INIT,							// spawn: what the compiler could not turn into numbers of rotsClass_t
	ROTSH_RULES,						// "StateManager", every tick
	ROTSH_HEALTH_CHECK,					// "TickHealthCheck", every tick
	ROTSH_DEFLECTION_COUNTER,			// "UpdateDeflectionCounter", every tick
	ROTSH_FORCE_PUSHED,					// from, x, angle, level
	ROTSH_FORCE_GRASPED,
	ROTSH_FORCE_THROWN,					// direction, x
	ROTSH_FORCE_LIGHTNING_HIT,			// level
	ROTSH_FORCE_LIGHTNING_NEAR_DEATH,
	ROTSH_FORCE_LIGHTNING_RELEASE,		// x
	ROTSH_FORCE_LIGHTNING_DEATH,
	ROTSH_FORCE_LIGHTNING_TARGETS_GONE,
	ROTSH_FORCE_STUN_HIT,
	ROTSH_FORCE_STUN_RELEASE,
	ROTSH_FORCE_STUN_SUCCESS,
	ROTSH_FORCE_GRASP_LOST_TARGET,
	ROTSH_FORCE_GRASP_BROKEN,
	ROTSH_TELEPORTED_TO_GROUND,
	ROTSH_INCOMING_PROJECTILE,
	ROTSH_PERFECT_DEFLECTION_CHECK,		// projectile, angle
	ROTSH_ALLY_AGGRESSION,
	ROTSH_HIT_BY,
	ROTSH_KILLED,
	ROTSH_DISMEMBERMENT,
	ROTSH_TWO_ARMS,
	ROTSH_FOUR_ARMS,
	ROTSH_COUNT
} rotsEvent_t;

typedef struct rotsSlot_s {
	uint16_t	seq;			// ROTS_NONE = empty
	uint16_t	clip;
	uint16_t	row;			// attack row or ROTS_NONE
	uint16_t	name;
	uint16_t	cape;			// clip that moves the bones of a cape meanwhile, or ROTS_NONE; it has no clock of its own but shows
								// the tick of the body's clip
	uint16_t	capeFromEnd;	// 1 = that tick is counted from the end of the cape's clip
	uint16_t	hips;			// their height in 1/ROTS_POINT if the clip holds them there, 0 = it has a track of it
	uint16_t	reserved;		// 0
} rotsSlot_t;
ROTS_SIZE( rotsSlot_t, 16 );

typedef struct rotsClass_s {
	uint32_t	name;			// string
	uint32_t	ancestors[2];	// mask of this class and all it comes from: "Jedi" and "Human" in the tables
	uint16_t	parent;			// class or ROTS_NONE
	uint8_t		playable;		// the numbers below are filled
	uint8_t		blades;			// at full number, Grievous 4
	uint32_t	firstSlot;
	uint16_t	numSlots;
	uint16_t	slotLine;		// line of ROTSL_SLOTOF and ROTSL_ROWOF
	uint16_t	firstSub;		// in the order of the original; the first that fits counts
	uint16_t	numSubs;
	uint16_t	firstState;		// highest priority first
	uint16_t	numStates;
	uint16_t	firstWall;
	uint16_t	numWalls;
	uint16_t	firstLimb;
	uint16_t	numLimbs;
	uint16_t	firstReact;		// own reactions (r_<class>), then those of the parents
	uint16_t	numReacts;
	uint16_t	firstBody;		// body sets (b_<class>), asked after the reactions of the attacker
	uint16_t	numBodies;
	uint16_t	firstCounter;	// in the order of the original
	uint16_t	numCounters;
	float		scale;			// Dooku 1.04, Vader 1.1
	float		bodyRadius;		// game units, before the scale
	float		bodyHeight;
	float		health;			// 1000 in Versus
	float		force;			// at the start
	float		forceMax;
	float		criticalLimit;	// health below which finishers are allowed
	float		deflectRadius;	// cylinder that catches shots
	float		deflectHeight;
	uint32_t	forceClass;
	uint16_t	handlers[ROTSH_COUNT];	// blocks, inherited ones filled in
} rotsClass_t;
ROTS_SIZE( rotsClass_t, 144 );

// 0x1779D0: a sequence with ROTSQ_COUNTER starts only while the target holds the window open
typedef struct rotsCounter_s {
	uint16_t	window;			// of ROTSL_WINDOWS
	uint16_t	slot;			// of this class
	uint16_t	variable;		// that holds the chance of a bot, or ROTS_NONE
	uint16_t	reserved;
	float		chance;			// 0 to 1, without a variable
} rotsCounter_t;
ROTS_SIZE( rotsCounter_t, 12 );

typedef struct rotsSub_s {		// Substitute: instead of one sequence another one starts. The last that fits counts
	uint16_t	from;			// slot
	uint16_t	to;				// slot
	uint16_t	condition;		// block with one result, or ROTS_NONE = always
	uint16_t	reserved;
} rotsSub_t;
ROTS_SIZE( rotsSub_t, 8 );

typedef enum {
	ROTSS_CAN_ENTER,	// one result
	ROTSS_EXIT,			// a change runs EXIT of the old, ENTER and START of the new one, then the index changes
	ROTSS_ENTER,		// also when the state machine is asked and the running state wins again
	ROTSS_START,
	ROTSS_TICK,
	ROTSS_TICK2,
	ROTSS_LEAVE,
	ROTSS_COUNT
} rotsStatePart_t;

typedef struct rotsState_s {
	uint32_t	name;			// string: idle, walking, running, stalking, falling, death
	uint16_t	priority;		// 10, 20, 30, 70, 80, 800
	uint16_t	mask;			// asked by attack rows (column State) and wall rules
	uint16_t	part[ROTSS_COUNT];	// blocks
	uint16_t	reserved;
} rotsState_t;
ROTS_SIZE( rotsState_t, 24 );

typedef struct rotsWall_s {		// what a flying or staggering body does at a wall; the first that fits counts
	uint16_t	slot;			// ROTS_NONE = only the event
	int16_t		blend;
	int16_t		start;
	uint8_t		low;			// the wall must (1) or must not (0) be there at the height of the hips
	uint8_t		high;			// ... and at the height of the head
	float		angle;			// 0 hits with the front, 180 with the back
	float		arc;			// whole width
	float		minSpeed;		// over the ground, game units a second
	uint32_t	anyFlag[2][2];	// two masks of sequence flags; one bit of each mask that is not 0 must be set
	uint32_t	stateMask;		// 0 = any; else one bit of ROTSR_STATE_MASK
	uint32_t	event;			// string, 0 = none
} rotsWall_t;
ROTS_SIZE( rotsWall_t, 44 );

typedef struct rotsLimb_s {
	uint32_t	bone;			// string
	float		radius;			// game units
	uint16_t	offset;			// of its handle in the original's class object
	uint16_t	reserved;
} rotsLimb_t;
ROTS_SIZE( rotsLimb_t, 12 );

// ---------------------------------------------------------------------------------------------------------- tables

typedef enum {
	ROTSO_GROWS,		// a sphere that grows from radius to endRadius
	ROTSO_FLIES			// the same, moving along its angles
} rotsObjectKind_t;

typedef struct rotsObject_s {	// spawned volumes: shock waves, blasts
	uint32_t	name;			// string
	uint32_t	attack;			// attack name or 0xFFFFFFFF = that of the owner's sequence
	uint16_t	type;			// number in the original
	uint8_t		kind;			// rotsObjectKind_t
	uint8_t		flags;			// 0
	float		radius;			// game units
	float		endRadius;
	float		seconds;		// life
	float		speed;			// game units a second
	float		growSeconds;	// until endRadius is reached
} rotsObject_t;
ROTS_SIZE( rotsObject_t, 32 );

#define ROTSA_GRAB				0x00000001	// flags of an attack row, as in the original
#define ROTSA_DODGE				0x00000002
#define ROTSA_TAUNT				0x00000004
#define ROTSA_BREAK				0x00000008
#define ROTSA_KILL				0x00000020
#define ROTSA_CHASE				0x00000040
#define ROTSA_DASH_IN			0x00000080
#define ROTSA_DASH_OUT			0x00000100
#define ROTSA_ANTI_BLOCK		0x00000200
#define ROTSA_NO_MERCY			0x00000400
#define ROTSA_HELPLESS			0x00000800
#define ROTSA_TELEPORT			0x00001000
#define ROTSA_RANGE				0x00002000
#define ROTSA_RETREAT			0x00004000
#define ROTSA_OPENER			0x00008000
#define ROTSA_COUNTER			0x00010000
#define ROTSA_JUMP				0x00040000
#define ROTSA_SCOOT_OUT			0x00080000
#define ROTSA_ATTACK			0x00100000
#define ROTSA_NO_BLOCK			0x00800000
#define ROTSA_NO_DODGE			0x01000000
#define ROTSA_HIT_OBJECTS		0x02000000
#define ROTSA_DEAD_TAUNT		0x04000000
#define ROTSA_ANTI_SPELL		0x08000000
#define ROTSA_ANTI_PROJECTILE	0x10000000
#define ROTSA_TAKE_COVER		0x20000000

typedef struct rotsRow_s {		// a_<class>.csv; an empty cell is 0 unless something else is said
	uint32_t	name;			// string
	uint32_t	states;			// mask of rotsState_t.mask, 0 = any
	uint32_t	category;		// ROTSC_*, 0 = any
	uint32_t	flags;			// ROTSA_*
	float		damage;
	float		momentum[4];	// one number in the table fills only the first; numMomentum tells
	float		speedOpen;
	float		bias;
	int16_t		power;
	int16_t		length[2];		// LengthMod
	int16_t		range[2];		// game units, -1 = any
	int16_t		height[2];		// the target's above the fighter's, both 0 = -32 to 68
	int16_t		facing;			// degrees: 0 front, 180 back
	int16_t		arc;			// 0 = any
	int16_t		homing[5];		// ticks, rate, angle, distance, largest correction; -1 = not said
	int16_t		recovery;
	int16_t		forceCost;
	uint8_t		numMomentum;
	uint8_t		condition;		// ROTSW_*
	uint16_t	counter;		// attack name or ROTS_NONE
	uint32_t	hit;			// string
	uint32_t	attacker;		// string: classes, 0 = any
	uint32_t	weapon;			// string
} rotsRow_t;
ROTS_SIZE( rotsRow_t, 92 );

#define ROTSW_CRITICAL			0x01		// column Condition(s)
#define ROTSW_ZERO_HEALTH		0x02

#define ROTSLOC_BLOCK			0x0002		// where a blow lands, as in the original
#define ROTSLOC_AIR				0x0004
#define ROTSLOC_MID				0x0010
#define ROTSLOC_LOW				0x0020
#define ROTSLOC_HIGH			0x0040
#define ROTSLOC_HEAD			0x0080
#define ROTSLOC_FRONT			0x0100
#define ROTSLOC_LEFT			0x0200
#define ROTSLOC_RIGHT			0x0400
#define ROTSLOC_BACK			0x0800		// limbs from 0x1000 on

typedef struct rotsReactDefault_s {
	int16_t		tween[2];		// blend of victim and attacker
	int16_t		skip[2];		// start frame of victim and attacker
	int16_t		homing[3];
	int16_t		reserved;
} rotsReactDefault_t;
ROTS_SIZE( rotsReactDefault_t, 16 );

typedef struct rotsReactSet_s {
	uint32_t	section;		// string, for messages
	uint32_t	firstMove;
	uint32_t	firstRule;
	uint16_t	numMoves;
	uint16_t	numRules;
	rotsReactDefault_t	normal;
} rotsReactSet_t;
ROTS_SIZE( rotsReactSet_t, 32 );

typedef struct rotsReactMove_s {
	uint16_t	attack;			// attack name
	int16_t		number;			// what rotsReact_t.move asks for
} rotsReactMove_t;
ROTS_SIZE( rotsReactMove_t, 4 );

#define ROTSRF_EVENT			0x01		// reactions[0] is a rotsEvent_t, not a name ("*..." in the table)
#define ROTSRF_NOTHING			0x02		// "NULL": the victim plays on
#define ROTSRF_TWEEN			0x04		// the cell is filled; else the set's default counts
#define ROTSRF_SKIP				0x08
#define ROTSRF_HOMING			0x10
#define ROTSRF_LENGTH			0x20		// else the attack row's
#define ROTSRF_MOMENTUM			0x40
#define ROTSRF_SOUND_VARIES		0x80		// "name*": one of several

// One line of r_<class>.csv or b_<class>.csv. In each file the first that fits counts. The file of the attacker, those of
// its parents and the one of the victim's body are all asked; each fills only what is still open: no reaction (none and
// not ROTSRF_NOTHING), no attackerReaction, damage -1, a missing ROTSRF_ flag.
typedef struct rotsReact_s {
	uint32_t	attacker;		// string, 0 = any
	uint32_t	defender[2];	// mask of classes, 0 0 = any
	uint32_t	location;		// ROTSLOC_*, 0 = any
	uint32_t	category;		// ROTSC_* of the victim, 0 = any
	uint32_t	firstReaction;	// in ROTSL_SHORTS: names of sequences; one of them at random
	uint32_t	sound;			// string
	uint32_t	effect;			// string
	uint16_t	numReactions;
	uint16_t	attackerReaction;	// name of a sequence or ROTS_NONE
	int16_t		move;			// -1 = any
	uint16_t	levels;			// body sets: bit n = power level n, 0 = any
	int16_t		damage;			// -1 = the attack's, below -1 = that many percent of it
	uint8_t		flags;			// ROTSRF_*
	uint8_t		conditions;		// ROTSW_*
	rotsReactDefault_t	own;
	int16_t		length[2];
	int16_t		momentum[4];
} rotsReact_t;
ROTS_SIZE( rotsReact_t, 72 );

/*
===========================================================================
2	LOADED DATA

One malloc block for a module: rotsData_t, the file, the arrays that the loader makes. Nothing in it changes after
BG_RotsLoad. The block of the server and that of the client are separate.
===========================================================================
*/

struct rotsRun_s;
typedef void ( *rotsCall_t )( struct rotsRun_s *run, const rotsCell_t *args, rotsCell_t *result );

typedef struct rotsNative_s {	// a function of the original's script interface, written anew
	uint32_t	address;
	const char	*name;
	uint8_t		cells;			// must agree with the file, or the file is refused
	uint8_t		ret;
	uint8_t		fresh;			// 1 = does nothing when the same whole frame is asked a second time (byte 0x6943D0)
	rotsCall_t	call;			// NULL = an order: written into rotsTick_t.orders as it is; has no result
} rotsNative_t;

typedef struct rotsData_s {
	const rotsHeader_t		*header;
	uint32_t				crc;
	int						num[ROTSL_COUNT];	// records

	const char				*strings;
	const rotsCell_t		*words;
	const uint16_t			*shorts;
	const uint32_t			*code;
	const rotsBlock_t		*blocks;
	const rotsFunc_t		*funcs;
	const rotsHelper_t		*helpers;
	const rotsVar_t			*vars;
	const uint32_t			*names;
	const uint32_t			*attacks;
	const uint32_t			*windows;
	const uint32_t			*places;
	const rotsClip_t		*clips;
	const rotsRoot_t		*root;
	const rotsTrack_t		*tracks;
	const int16_t			*samples;
	const rotsCue_t			*cues;
	const rotsSeq_t			*seqs;
	const rotsStep_t		*steps;
	const rotsClass_t		*classes;
	const rotsSlot_t		*slots;
	const uint16_t			*slotOf;
	const rotsSub_t			*subs;
	const rotsState_t		*states;
	const rotsWall_t		*walls;
	const rotsLimb_t		*limbs;
	const rotsObject_t		*objects;
	const rotsRow_t			*rows;
	const rotsReactSet_t	*sets;
	const rotsReactMove_t	*moves;
	const rotsReact_t		*rules;
	const rotsCounter_t		*counters;
	const uint16_t			*rowOf;

	const rotsNative_t		**natives;			// one for each function, NULL = not written yet
	uint16_t				*missing;			// one for each block: first function it misses, or ROTS_NONE
	uint16_t				*incomplete;		// one for each sequence: the same for all its passes and steps
	uint16_t				*attackOf;			// one for each name: the attack of the same name or ROTS_NONE
	uint16_t				role[ROTSR_COUNT];	// variable of a role or ROTS_NONE
} rotsData_t;

#define ROTS_STRING( data, offset )		( ( data )->strings + ( offset ) )

/*
===========================================================================
3	INPUT
===========================================================================
*/

// numbers of the original, as the scripts pass them
typedef enum {
	ROTSB_FAST,
	ROTSB_STRONG,
	ROTSB_JUMP,
	ROTSB_STALK,
	ROTSB_GRASP,
	ROTSB_CRITICAL,
	ROTSB_CROUCH,
	ROTSB_STUN,
	ROTSB_THROW,
	ROTSB_EXT2,
	ROTSB_L3,
	ROTSB_R3,
	ROTSB_COUNT
} rotsButton_t;

typedef struct rotsPad_s {		// one tick of input, made from the usercmd
	uint16_t	down;			// bit = rotsButton_t
	uint16_t	pressed;		// went down since the last tick, also when it is up again; counts as down
	float		stick[2];		// forward, left; 1 long at the edge. The sticks of the original go a little further (Read_Stick)
	float		aim[2];			// right stick, forward and left: chooses the target (bg_pmove_rots.c does that)
	float		cameraYaw;		// degrees
	uint8_t		empty;			// dead, talking, frozen: nothing counts, the tracker forgets
	uint8_t		circled;		// the right stick has just gone round
} rotsPad_t;

#define ROTS_PAD_TICKS		60			// the original looks no further back
#define ROTS_STICK_ONE		127			// the edge of an axis; the original has the same steps

typedef struct rotsTracker_s {
	uint16_t	down[ROTS_PAD_TICKS];	// ring
	uint16_t	way[ROTS_PAD_TICKS];	// where the stick pointed to in the world, 65536 = 360
	uint16_t	went[ROTS_PAD_TICKS];	// went down in that tick, also when it was down in the tick before
	int8_t		stick[ROTS_PAD_TICKS][2];	// forward, left; ROTS_STICK_ONE = 1
	uint8_t		at;						// entry of the present tick
	uint8_t		sinceCircle;			// ticks since the right stick last went round (StickCircle( n, 0 ): n >= this), 255 = long
	uint8_t		reserved[2];
	uint16_t	held[ROTSB_COUNT];		// ticks down, 0 = up. "Pressed" is: it was 1 within the last n ticks
	uint16_t	up[ROTSB_COUNT];		// ticks up
} rotsTracker_t;

/*
===========================================================================
4	THE FIGHTER

Plain data without pointers: a copy is a snapshot. The server keeps one for each entity that fights, the client one for
each command.
===========================================================================
*/

typedef enum {
	ROTSLINK_OFFER,			// a candidate; the choice falls at the end of the tick
	ROTSLINK_BRANCH,		// at once
	ROTSLINK_STATE,			// the state machine chooses
	ROTSLINK_NEXT,			// the play list is over
	ROTSLINK_REACTION		// from outside: a hit, the partner, a console command
} rotsLinkKind_t;

typedef struct rotsLink_s {
	uint16_t	slot;
	uint8_t		kind;			// rotsLinkKind_t
	uint8_t		flags;
	int16_t		blend;			// ticks
	int16_t		start;			// frame
	int16_t		target;			// entity or -1
	int16_t		reserved;
	float		speed;			// play speed (0x49C5B0: times the speed of the script), 0 = 1
} rotsLink_t;

#define ROTSLF_NO_TARGET	0x01		// flags of an offer: allowed without a target
#define ROTSLF_FIRST_ONLY	0x02		// ask only the first target
#define ROTSLF_HOME			0x10		// ours: the row of the sequence turns and draws the fighter to link.target

typedef struct rotsHoming_s {	// 0x1A8410, 0x1A8610: turns and draws the fighter to somebody
	int16_t		target;			// entity, -1 = off
	int16_t		ticks;			// all
	int16_t		left;
	int16_t		reserved;
	float		distance;		// wanted, game units; -1 = only turns
	float		rate;			// degrees a tick, 0 = in time for the end
	float		offset;			// degrees
	float		turn;			// still to turn
	float		way;			// still to go
	float		bearing;		// of the target a tick ago
	float		place[2];		// of the target a tick ago, map units
} rotsHoming_t;

#define ROTS_MAX_QUEUE		4

#define ROTSIMMUNE_PUSH			0x01
#define ROTSIMMUNE_GRIP			0x02
#define ROTSIMMUNE_LIGHTNING	0x04
#define ROTSIMMUNE_STUN			0x08
#define ROTSIMMUNE_THROW		0x20

typedef struct rotsSim_s {
	int64_t			tick;				// the last one done

	// who
	uint16_t		entity;
	uint8_t			cls;
	uint8_t			ai;					// a bot or NPC: counters come by chance
	uint8_t			dead;
	uint8_t			critical;			// may be finished
	uint8_t			stance;				// flag 50 as it was when the sequence started
	uint8_t			state;				// index in the class's states, 0xFF = none
	uint16_t		size;				// percent, as he is drawn (iModelScale); 0 = the size of his class

	// the running sequence
	uint16_t		slot;
	uint16_t		clip;
	uint16_t		row;
	uint16_t		attack;				// attack name; the sequence's own until the script sets another
	uint16_t		lastSlot;
	uint16_t		starts;				// counts every start; a pass that sees it change was left behind
	uint32_t		flags[2];			// running copy of rotsSeq_t.flags
	float			frame;
	float			frameBefore;		// at the end of the tick before
	float			speed;				// set by the script, first the sequence's
	float			playSpeed;			// of the link
	uint8_t			startedBy;			// rotsLinkKind_t, for the log
	int32_t			ticks;				// since the start
	int16_t			blend;				// ticks the old clip needs to fade
	int16_t			blendLeft;			// > 0: the new clip waits at its start frame
	int16_t			startFrame;
	int16_t			varLength;			// ticks of a whole sequence with a "var" step, from the attacker's row (LengthMod); 0 = as it is
	// the play list as the original runs it (0x49C5B0, 0x49C800, 0x49C250)
	int16_t			step;
	int16_t			loops;
	int16_t			lastFrame;			// the whole frame that was asked last, ROTS_NO_FRAME = none
	uint8_t			inPhase;			// between the last frame of the step and the next step
	uint8_t			lastRan;			// the last frame of the step has been asked
	uint8_t			fromEnd;			// the start frame was -1
	uint8_t			loopEnded;			// in this tick
	float			cursor;				// in the step. The recordings of the original show this number; "frame" is what is seen
	float			phase;				// 0 to 1
	float			hold;				// of a repeat step: at 1 its frame counts as a new one
	int16_t			nextBlend;			// SetNextBlend for the next start, each on its own, -1 = not set
	int16_t			nextStart;
	uint32_t		once;				// bit n: Once( n ) has been asked
	int16_t			recovery;			// column RecoveryTime of the row that was chosen last
	rotsLink_t		queue[ROTS_MAX_QUEUE];	// asked for while a sequence was starting; done in the next tick
	uint8_t			numQueued;

	// what the sequence switches; every start sets it back
	uint8_t			rootMoves;			// root motion over the ground
	uint8_t			rootRises;			// and in height
	uint8_t			liftTicks;			// left, see Lift_Step
	float			lift;				// game units, of each of them
	float			hipsBefore;			// height, when the last clip ended
	uint8_t			bodyOn;				// can be hit
	uint8_t			collides;			// stops at other fighters
	uint8_t			protectedStart;		// 0x176F00
	uint8_t			shines;				// this blow is charged or critical and shows it: BG_RotsPackShow
	uint8_t			bladesOut;			// bit = hand
	uint8_t			weaponsAway;		// bit = hand: neither hilt nor blade is there. Only to be seen, like the next one
	uint8_t			gunInHand;			// Grievous: his gun is in the hand, not at the hip
	uint8_t			bladesOn;			// they cut
	uint16_t		bladeAttack[ROTS_MAX_BLADES];		// 0x116200: what the blow was called when the blade went on. It stays so for it
	uint16_t		limbsOn;			// bit = limb: it hits
	uint16_t		limbFlags;			// 0x17A770, bit = limb of the own body that no blow meets; nobody asks it yet
	float			bladeScale[ROTS_MAX_BLADES][2];		// radius, length
	float			limbScale[ROTS_MAX_LIMBS][2];		// the same
	uint8_t			bladesFresh;		// went on in this tick, see rotsVolume_t.fresh
	uint16_t		limbsFresh;
	float			bodyRadius;
	float			bodyHeight;
	float			resist[8];			// by damage type
	uint32_t		windows;			// counter windows this fighter has opened against itself, bit = ROTSL_WINDOWS
	int16_t			windowTicks[ROTS_MAX_WINDOWS];		// left, -1 = until the sequence ends

	// movement, game units
	float			yaw;				// of the body
	float			yawBefore;
	float			cameraYaw;			// of the last tick's input
	float			stickYaw;			// the direction the scripts keep (char+0x5F0)
	float			wantYaw;			// 0x1739D0: turns there at the start of the next tick
	float			turnRate;			// degrees a tick, 0 = does not turn
	int8_t			turnSide;			// 0 = the shorter way, 1 only to the left, -1 only to the right
	uint8_t			ownFriction;		// "friction" counts; else the ground stops everything at once
	uint8_t			launched;			// velocity upwards in this tick: the ground does not count yet
	uint8_t			hasAirControl;
	uint8_t			walksAfterSpeed;	// 0x179270
	uint8_t			circles;			// 0x174600: walks around stalkTarget where stalkAngle points
	int16_t			stalkTarget;
	float			stalkAngle;			// 0x1746F0, against the body, positive = right
	rotsHoming_t	homing;
	vec3_t			velocity;			// a second; beside root motion
	float			friction;			// a second each second
	float			gravity;			// factor
	float			airControl[3];		// acceleration, highest speed, turn in degrees a second
	float			rootBefore[2];		// mean way of the old clip a tick, x and y; counts while the new one waits
	int16_t			clipTicks;			// the running clip has moved for so long
	uint8_t			airborne;
	uint8_t			knockedBack;		// the velocity comes from a blow
	// The blow that started the running reaction (char+0x550, +0x54C, +0x590). bg_rots_rules.c fills it before it starts
	// the victim's sequence; 0x179F60 in the start pass turns it into a slide or, with height, into a flight (0x156840).
	float			blow[3];			// way in game units: right, up, away; "away" is the line attacker > victim
	float			blowBlocked;		// a sequence with ROTSQ_BLOCK goes this many units instead, in the same direction
	float			blowYaw;			// direction of "away" in the world
	// The slide (0x154BF0): v( t ) = way * ( p + 1 ) / ( T * p ) * ( 1 - ( t / T ) ^ p ), added to the step of the tick.
	float			slide[3];			// whole way, game units, world axes; 0x17A670 ends it
	float			slidePower;			// p
	float			wallAngle;			// against the body, positive = left: the wall that BG_RotsWall found last
	int16_t			slideTicks;			// T, 0 = none
	int16_t			slideDone;			// t
	int16_t			airTicks;

	// the others, entity numbers, -1 = none
	int16_t			target;
	int16_t			chosenTarget;		// by the right stick
	int16_t			chosenTicks;		// left
	int16_t			partner;			// of a paired move
	uint8_t			leads;				// this one holds the other
	int16_t			held;				// by my grip (char+0xF70)
	int16_t			heldBy;				// whose grip holds me
	int16_t			heldTicks;			// how long, for both of them
	uint8_t			immune;				// char+0xAD4, switched by AttackTypeFlag: ROTSIMMUNE_*
	uint8_t			stunned;
	uint8_t			stunDone;			// nobody is left whom the own stun could take: from the rules
	float			pushAngle;			// 0x2BC990 has looked there; 0x2BC9D0 pushes there. 0x2BCA80: there 0x2BCB80 throws
	uint8_t			connected;			// a blow of this fighter has landed (0x2BBEA0); the script takes it back

	// strength
	float			health;
	float			healthMax;
	float			healLimit;			// nobody heals himself above it (char+0xFF0)
	float			force;
	float			forceMax;
	float			rating;				// 0 to 1000
	int32_t			masterfulTicks;		// left
	uint8_t			forceAtStart;		// class of the Force at the start of the sequence, 2 bits, on the wire

	// second layer over arms and torso: deflections, the throw in the air
	uint8_t			layerBlend;			// ticks, into the clip or, when it is off, out of it
	uint8_t			layerOut;			// the same for its end
	uint8_t			layerHead;			// it moves the head too
	uint8_t			layerStarts;		// counts them, 5 bits go over the wire
	uint16_t		layerClip;			// ROTS_NONE = off
	float			layerFrame;
	float			layerSpeed;

	rotsTracker_t	input;
	rotsCell_t		vars[ROTS_MAX_VARS];	// of the scripts; kept from sequence to sequence
} rotsSim_t;

/*
===========================================================================
5	THE WORLD

Questions of the interpreter. Map units. Every answer must be the same on the client and on the server for the same
tick, as far as the client can know it. Nothing here changes the world: what a script does to others goes into
rotsTick_t.orders.
===========================================================================
*/

typedef struct rotsOther_s {
	int32_t			entity;
	vec3_t			origin;				// at the floor
	vec3_t			velocity;
	float			yaw;				// of the body
	float			radius;
	float			height;
	uint8_t			alive;
	uint8_t			airborne;
	uint8_t			enemy;
	uint8_t			reserved;
	const rotsSim_t	*sim;				// NULL: not a fighter of this kind
} rotsOther_t;

typedef struct rotsEnv_s {
	void		*user;					// handed back to every callback

	// height of the origin above the ground, at most reach; -1 = nothing there. 0 = stands
	float		( *ground )( void *user, const vec3_t origin, float reach );
	// a point as the original's height test uses it: is there a wall between the two
	qboolean	( *blocked )( void *user, const vec3_t from, const vec3_t to );
	// one other fighter; qfalse = gone
	qboolean	( *other )( void *user, int entity, rotsOther_t *out );
	// everybody within range, nearest first; returns the number
	int			( *others )( void *user, const vec3_t origin, float range, int *entities, int most );
	// 0 to 32767; NULL = the built-in one: tick, entity and call site give the number
	int			( *random )( void *user, int64_t tick, int entity, uint32_t site );
	// text for the log; NULL = silent
	void		( *print )( void *user, const char *text );

	int			rules;					// ROTSX_*

	// the tick of a fighter is over and it has given orders: BG_RotsPairOrders. NULL = nobody carries them out here
	void		( *asked )( void *user, int entity );

	// what is to be seen and heard: only BG_RotsShowStart and BG_RotsShowFrame ask it. frame: of the sequence, args as in
	// tools/rots/rots_core/xbe/known_*.json
	void		( *shown )( void *user, const rotsFunc_t *func, const rotsCell_t *args, int frame );
} rotsEnv_t;

#define ROTSX_RATING			0x01		// the combat rating counts
#define ROTSX_SERVER			0x02		// this is the server: orders are carried out

/*
===========================================================================
6	RESULT OF A TICK

BG_RotsTick gives the wish to move. The caller moves the fighter through the map and hands the new place to
BG_RotsEndTick, which fills in the volumes.
===========================================================================
*/

typedef struct rotsMove_s {		// map units, world axes
	vec3_t		step;			// root motion, homing and pair correction of this tick
	vec3_t		root;			// the part of it that comes from the clip; the original shows it one tick late
	vec3_t		velocity;		// a second, to be added
	float		yaw;			// of the body after the tick
	uint8_t		collides;		// 0 = passes through other fighters
	uint8_t		flying;			// 1 = leaves the ground in this tick, or the height is the script's: no step down
	uint8_t		started;		// a new sequence began in this tick
	uint8_t		reserved;
} rotsMove_t;

typedef enum {
	ROTSV_BLADE,
	ROTSV_LIMB,
	ROTSV_OBJECT
} rotsVolumeKind_t;

typedef struct rotsVolume_s {	// a capsule in the map, map units
	uint8_t		kind;			// rotsVolumeKind_t
	uint8_t		index;			// hand, limb, object
	uint8_t		fresh;			// went on in this tick: its list of victims is empty, no sweep from the tick before
	uint8_t		reserved;
	uint16_t	attack;			// attack name
	float		radius;
	vec3_t		a, b;
} rotsVolume_t;

#define ROTS_ORDER_VAR		0xFFFF		// rotsOrder_t.func: store args[1] in variable args[0].i of the partner

typedef struct rotsOrder_s {	// a call that reaches beyond the own fighter, or something to see and hear
	uint16_t	func;			// index in ROTSL_FUNCS; its kind tells who takes it
	uint8_t		cells;
	uint8_t		pass;			// rotsPass_t, or ROTSP_COUNT + step
	int32_t		frame;
	rotsCell_t	args[8];
} rotsOrder_t;

#define ROTS_MAX_VOLUMES	12
#define ROTS_MAX_ORDERS		16

typedef struct rotsTick_s {
	int64_t		tick;
	uint16_t	slot;
	uint16_t	attack;			// attack name
	uint16_t	row;
	uint16_t	starts;			// rotsSim_t.starts: other value, other swing
	float		frame;
	vec3_t		origin;			// at the floor, map units
	float		yaw;
	float		bodyRadius;		// map units
	float		bodyHeight;
	uint8_t		bodyOn;
	uint8_t		numVolumes;
	uint8_t		numOrders;
	uint8_t		lost;			// orders that found no place: an error of the data
	uint32_t	windows;
	uint32_t	flags[2];		// of the sequence, as they were in this tick
	rotsVolume_t	volumes[ROTS_MAX_VOLUMES];
	rotsOrder_t		orders[ROTS_MAX_ORDERS];
} rotsTick_t;

/*
===========================================================================
7	A RUN OF BYTE CODE

What a script function gets. It reads and writes run->sim, asks run->env, adds offers with BG_RotsOffer and hands
everything that reaches others to BG_RotsOrder.
A function that only reaches others needs no code here: its line in rotsNatives has call NULL.
===========================================================================
*/

#define ROTS_MAX_OFFERS		16
#define ROTS_MAX_TARGETS	16

typedef struct rotsRun_s {
	const rotsData_t	*data;
	rotsSim_t			*sim;
	const rotsEnv_t		*env;
	rotsMove_t			*move;
	rotsTick_t			*record;	// NULL = nobody keeps it
	const rotsPad_t		*pad;
	const rotsCell_t	*params;	// of the event, or NULL
	int					numParams;
	int					pass;		// rotsPass_t, or ROTSP_COUNT + step
	uint16_t			pending;	// slot that is about to start, in a leave pass; else ROTS_NONE
	uint32_t			site;		// changes with every instruction: seed of random numbers
	int					work;		// instructions left
	int					depth;		// helpers in helpers
	uint8_t				starting;	// inside a start or leave pass: links go to the queue
	uint8_t				repeated;	// the same whole frame is asked again: see rotsNative_t.fresh
	uint8_t				turned;		// a start that was asked for between two ticks sees the turn of this one
	uint8_t				silent;		// rebuild: no orders, no Force spent
	uint8_t				settles;	// and yet the state may change
	uint8_t				failed;		// broken data; the run stops
	uint8_t				shows;		// only what is to be seen: calls of the presentation go to rotsEnv_t.shown
	uint8_t				leaves;		// silent: the script has asked for another sequence
	uint16_t			leavesTo;	// its slot, ROTS_NONE = the one that the state finds
	uint8_t				targetsKnown;
	uint8_t				numTargets;
	uint8_t				numOffers;
	int16_t				targets[ROTS_MAX_TARGETS];	// enemies, the best one first (0x1A8000)
	rotsLink_t			offers[ROTS_MAX_OFFERS];
} rotsRun_t;

/*
===========================================================================
8	THE NETWORK

The owner reads ps.ammo[10] to ps.ammo[15], everybody else entityState.pos.trDuration. The functions take the first of
the six numbers; the network keeps 16 bits of each, so the upper halves may hold anything.

  0  slot 11, stance 1, airborne 1, blade 1, critical 1, restart 1 (lowest bit of rotsSim_t.starts)
  1  frame: see BG_RotsPackFrame
  2  ticks 10, held 1, charged 1, Force at the start 2, upper bits of the var length 2
  3  yaw of the body, 65536 = 360
  4  partner + 1 11, lower bits of the var length 5
  5  Force 11, rating 5

  observer: slot 11, critical 1, blend class 4, frame 16
===========================================================================
*/

#define ROTS_WIRE_FIRST		10			// index in ps.ammo. Others may use these places on fighters without EF_ROTS_COMBAT: the branch SWTOR takes 15
#define ROTS_WIRE_WORDS		6
#define ROTS_WIRE_TICKS		1023		// the count stops here
#define ROTS_RATING_STEPS	31

typedef struct rotsWire_s {		// the six numbers, taken apart
	uint16_t	slot;
	uint8_t		stance;
	uint8_t		airborne;
	uint8_t		blade;
	uint8_t		critical;
	uint8_t		restart;
	uint8_t		held;
	uint8_t		charged;
	uint8_t		forceAtStart;
	uint8_t		varLength;		// 0 to 127
	uint8_t		rating;			// steps
	int16_t		blendLeft;
	int16_t		partner;		// -1 = none
	uint16_t	yaw;
	uint16_t	force;
	uint16_t	ticks;
	float		frame;
} rotsWire_t;

// Frame x 64. While a new clip waits: -( start frame * 64 + ticks left ), so the wait survives the network.
// Good for frames up to 510 (the longest clip has 381) and waits up to 63.
static inline int BG_RotsPackFrame( float frame, int blendLeft ) {
	int	value;

	if ( blendLeft > 0 ) {
		value = -( (int)frame * 64 + ( blendLeft < 63 ? blendLeft : 63 ) );
	} else {
		value = (int)( frame * 64.0f + 0.5f );
	}
	return value & 0xFFFF;
}

static inline float BG_RotsUnpackFrame( int packed, int *blendLeft ) {
	const int	value = (int16_t)( packed & 0xFFFF );

	if ( value < 0 ) {
		*blendLeft = -value & 63;
		return (float)( -value >> 6 );
	}
	*blendLeft = 0;
	return value / 64.0f;
}

static inline int BG_RotsPackYaw( float yaw ) {
	return (int)( yaw * ( 65536.0f / 360.0f ) + ( yaw < 0.0f ? -0.5f : 0.5f ) ) & 0xFFFF;
}

// blends of the original: 0 to 10, 12, 15; the rest is for porting tools
static inline int BG_RotsBlendTicks( int blendClass ) {
	static const uint8_t	ticks[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 15, 20, 30, 60 };

	return ticks[blendClass & 15];
}

static inline int BG_RotsBlendClass( int ticks ) {
	int	i;

	for ( i = 0; i < 15 && BG_RotsBlendTicks( i ) < ticks; i++ ) {
	}
	return i;
}

static inline void BG_RotsPackWire( const rotsWire_t *in, int words[ROTS_WIRE_WORDS] ) {
	words[0] = ( in->slot & 2047 ) | ( in->stance & 1 ) << 11 | ( in->airborne & 1 ) << 12 | ( in->blade & 1 ) << 13
		| ( in->critical & 1 ) << 14 | ( in->restart & 1 ) << 15;
	words[1] = BG_RotsPackFrame( in->frame, in->blendLeft );
	words[2] = ( in->ticks < ROTS_WIRE_TICKS ? in->ticks : ROTS_WIRE_TICKS ) | ( in->held & 1 ) << 10
		| ( in->charged & 1 ) << 11 | ( in->forceAtStart & 3 ) << 12 | ( in->varLength >> 5 & 3 ) << 14;
	words[3] = in->yaw;
	words[4] = ( ( in->partner + 1 ) & 2047 ) | ( in->varLength & 31 ) << 11;
	words[5] = ( in->force & 2047 ) | ( in->rating & 31 ) << 11;
}

static inline void BG_RotsUnpackWire( const int words[ROTS_WIRE_WORDS], rotsWire_t *out ) {
	int	blendLeft;

	out->slot = words[0] & 2047;
	out->stance = ( words[0] >> 11 ) & 1;
	out->airborne = ( words[0] >> 12 ) & 1;
	out->blade = ( words[0] >> 13 ) & 1;
	out->critical = ( words[0] >> 14 ) & 1;
	out->restart = ( words[0] >> 15 ) & 1;
	out->frame = BG_RotsUnpackFrame( words[1], &blendLeft );
	out->blendLeft = (int16_t)blendLeft;
	out->ticks = words[2] & 1023;
	out->held = ( words[2] >> 10 ) & 1;
	out->charged = ( words[2] >> 11 ) & 1;
	out->forceAtStart = ( words[2] >> 12 ) & 3;
	out->yaw = words[3] & 0xFFFF;
	out->partner = (int16_t)( ( words[4] & 2047 ) - 1 );
	out->varLength = (uint8_t)( ( ( words[4] >> 11 ) & 31 ) | ( ( words[2] >> 14 ) & 3 ) << 5 );
	out->force = words[5] & 2047;
	out->rating = ( words[5] >> 11 ) & 31;
}

// frame: with the part of the running tick
static inline int BG_RotsPackObserver( int slot, qboolean critical, int blend, float frame, int blendLeft ) {
	const uint32_t	word = (uint32_t)( slot & 2047 ) | (uint32_t)( critical ? 1 : 0 ) << 11
		| (uint32_t)BG_RotsBlendClass( blend ) << 12 | (uint32_t)BG_RotsPackFrame( frame, blendLeft ) << 16;

	return (int)word;
}

static inline float BG_RotsUnpackObserver( int word, int *slot, qboolean *critical, int *blend, int *blendLeft ) {
	const uint32_t	bits = (uint32_t)word;

	*slot = (int)( bits & 2047 );
	*critical = ( bits >> 11 ) & 1 ? qtrue : qfalse;
	*blend = BG_RotsBlendTicks( (int)( bits >> 12 ) & 15 );
	return BG_RotsUnpackFrame( (int)( bits >> 16 ), blendLeft );
}

/*
The second layer, one word for the owner (ps.rocketTargetTime) and for all others (entityState.apos.trDuration):
clip + 1 (13 bits, 0 = off), frame in halves (8), head (1), blend ticks (3), speed (2), number of its start (5).
*/
#define ROTS_LAYER_SPEEDS		{ 1.0f, 1.5f, 1.6f, 1.75f }		// all that the scripts use

typedef struct rotsLayer_s {
	int		clip;				// index in ROTSL_CLIPS, -1 = off
	float	frame;
	float	speed;
	int		blend;				// ticks
	int		starts;
	qboolean	head;
} rotsLayer_t;

static inline int BG_RotsPackLayer( const rotsSim_t *sim ) {
	static const float	speeds[4] = ROTS_LAYER_SPEEDS;
	const int			blend = sim->layerBlend < 7 ? sim->layerBlend : 7;
	int					speed = 3, half = (int)( sim->layerFrame * 2.0f );

	while ( speed > 0 && sim->layerSpeed < speeds[speed] - 0.01f ) {
		speed--;
	}
	half = half < 0 ? 0 : half > 255 ? 255 : half;
	if ( sim->layerClip == ROTS_NONE ) {
		return (int)( (uint32_t)blend << 22 | (uint32_t)( sim->layerStarts & 31 ) << 27 );
	}
	return (int)( (uint32_t)( ( sim->layerClip + 1 ) & 8191 ) | (uint32_t)half << 13 | (uint32_t)( sim->layerHead & 1 ) << 21
		| (uint32_t)blend << 22 | (uint32_t)speed << 25 | (uint32_t)( sim->layerStarts & 31 ) << 27 );
}

static inline void BG_RotsUnpackLayer( int word, rotsLayer_t *out ) {
	static const float	speeds[4] = ROTS_LAYER_SPEEDS;
	const uint32_t		bits = (uint32_t)word;

	out->clip = (int)( bits & 8191 ) - 1;
	out->frame = ( bits >> 13 & 255 ) * 0.5f;
	out->head = ( bits >> 21 & 1 ) ? qtrue : qfalse;
	out->blend = (int)( bits >> 22 & 7 );
	out->speed = speeds[bits >> 25 & 3];
	out->starts = (int)( bits >> 27 & 31 );
}

// rocketTargetTime is a float, but goes over the network as its 32 bits. Assigning the word would round it.
static inline void BG_RotsLayerToState( int word, playerState_t *ps ) {
	memcpy( &ps->rocketTargetTime, &word, sizeof( word ) );
}

static inline int BG_RotsLayerFromState( const playerState_t *ps ) {
	int	word;

	memcpy( &word, &ps->rocketTargetTime, sizeof( word ) );
	return word;
}

// What is to be seen of him (BG_RotsPackShow), for who plays or follows him. All others get it in entityState.apos.trTime.
static inline void BG_RotsShowToState( int word, playerState_t *ps ) {
	memcpy( &ps->rocketLockTime, &word, sizeof( word ) );
}

static inline int BG_RotsShowFromState( const playerState_t *ps ) {
	int	word;

	memcpy( &word, &ps->rocketLockTime, sizeof( word ) );
	return word;
}

typedef enum {
	ROTSCMP_SAME,		// go on from the ring entry
	ROTSCMP_CORRECT,	// only frame, ticks, yaw or Force differ: BG_RotsCorrect
	ROTSCMP_REBUILD		// another sequence or switch: BG_RotsRebuild
} rotsCompare_t;

/*
===========================================================================
9	FUNCTIONS OF bg_rots.c
===========================================================================
*/

// Load. Copies the file. NULL and a sentence in error if anything is wrong: size, version, CRC, an index out of range,
// an unknown op code, a stack that does not fit, a function with another number of arguments.
rotsData_t	*BG_RotsLoad( const void *file, size_t size, char *error, size_t errorSize );
void		BG_RotsFree( rotsData_t *data );

// What is not written yet. index from 0 on; qfalse = no more. cls -1 = all.
typedef struct rotsMissing_s {
	int			cls;
	int			slot;			// or ROTS_NONE: a handler, state or helper of the class
	const char	*name;			// of the sequence or handler
	const char	*func;
	uint32_t	address;
	int			kind;			// rotsFuncKind_t
} rotsMissing_t;
qboolean	BG_RotsListIncomplete( const rotsData_t *data, int cls, int index, rotsMissing_t *out );
// for logs and the screen, "-" = nothing; the lists have a space between their names
const char	*BG_RotsSequenceName( const rotsData_t *data, int cls, int slot );
const char	*BG_RotsLinkName( int kind );
const char	*BG_RotsButtonNames( uint32_t bits, char *out, int size );
const char	*BG_RotsWindowNames( const rotsData_t *data, uint32_t bits, char *out, int size );

// Lookup. Names without regard to case and to brackets. -1 or NULL = not there.
int			BG_RotsClassByName( const rotsData_t *data, const char *name );
int			BG_RotsNameByText( const rotsData_t *data, const char *text );
int			BG_RotsAttackByText( const rotsData_t *data, const char *text );
int			BG_RotsSlotByName( const rotsData_t *data, int cls, int name );
uint16_t	BG_RotsRowByAttack( const rotsData_t *data, int cls, int attack );		// ROTS_NONE = no table has this name
const rotsSlot_t	*BG_RotsSlot( const rotsData_t *data, int cls, int slot );	// also NULL for an empty slot
const rotsSeq_t		*BG_RotsSeq( const rotsData_t *data, int cls, int slot );
const rotsClip_t	*BG_RotsClip( const rotsData_t *data, int cls, int slot );
qboolean	BG_RotsHasFlag( const rotsSim_t *sim, int flag );					// rotsSeqFlag_t, running copy

// A new fighter: clears the state, runs the class's INIT and enters the first state.
void		BG_RotsSpawn( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, int cls, int entity, float yaw, int64_t tick );

// Starts a sequence at once, with substitutions, LEAVE of the old and START of the new one. qfalse = refused: an empty
// slot or an incomplete sequence. blend and start of the link: ROTS_BY_DEFAULT = the sequence's own.
qboolean	BG_RotsStart( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record, const rotsLink_t *link );

// One tick: input, state machine and class rules, frame events and links in the order of the code, choice of the
// candidate, wish to move. record may be NULL.
void		BG_RotsTick( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, const rotsPad_t *pad, rotsMove_t *move, rotsTick_t *record );
// Second half, after the caller has moved the fighter. origin: at the floor, map units.
void		BG_RotsEndTick( const rotsData_t *data, rotsSim_t *sim, const vec3_t origin, qboolean onGround, rotsTick_t *record );
float		BG_RotsHeldHeight( int ticks );		// above the ground, game units, of who hangs in a grip so long

// Runs a handler of the class. qfalse = the class has none.
qboolean	BG_RotsEvent( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record, rotsEvent_t event, const rotsCell_t *params, int numParams );
// A stopped or flying body at a wall: angle of the contact against the body, speed in game units. qtrue = a rule fitted.
qboolean	BG_RotsWall( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record, float angle, float speed, qboolean low, qboolean high );

// Way of the character between two frames of a clip, in game units and the axes of the character at frame "from".
void		BG_RotsRootDelta( const rotsData_t *data, int clip, float from, float to, vec3_t delta, float *yaw );
// Capsule or partner of a clip at a frame, game units, axes of the character. qfalse = no such track there.
qboolean	BG_RotsTrackAt( const rotsData_t *data, int clip, rotsTrackKind_t kind, int index, float frame, vec3_t a, vec3_t b, float *radius );
float		BG_RotsSize( const rotsData_t *data, const rotsSim_t *sim );
qboolean	BG_RotsHiltAt( const rotsData_t *data, const rotsSim_t *sim, const rotsTick_t *record, int hand, vec3_t out );
// Where the victim of a pair stands and looks: his clip tells where its partner is. qfalse = he moves by himself.
qboolean	BG_RotsPairPlace( const rotsData_t *data, const rotsSim_t *victim, const rotsOther_t *leader, vec3_t floor, float *yaw );
// Two fighters are round to each other. way: where one of them goes in these seconds; it is changed so that he stops at the
// other one and slides along him. space: both radii. All in map units. qtrue = they touch.
qboolean	BG_RotsKeepApart( vec3_t way, const vec3_t from, const vec3_t other, float space, float seconds, qboolean otherMoves );

// The network. words = &ps->ammo[ROTS_WIRE_FIRST].
void		BG_RotsPack( const rotsData_t *data, const rotsSim_t *sim, int words[ROTS_WIRE_WORDS] );
rotsCompare_t	BG_RotsCompare( const rotsData_t *data, const rotsSim_t *mine, const int words[ROTS_WIRE_WORDS] );
void		BG_RotsCorrect( const rotsData_t *data, rotsSim_t *sim, const int words[ROTS_WIRE_WORDS] );
// Makes a state from the packed values alone: enters the slot, runs its ticks silently, then writes the packed values
// over it. sim comes in as the newest known state that is not later than these values.
qboolean	BG_RotsRebuild( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, const int words[ROTS_WIRE_WORDS], int64_t tick );

// bg_rots_force.c: the powers of the Force, own part. Arguments without the script's own instance and class.
void		BG_RotsForcePush( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceGraspStart( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceGrasp( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceHeld( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceFlingAngle( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceFling( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceFlingSpeed( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceSetStunned( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceLightningTarget( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceLightningPay( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceLightning( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceLightningLives( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceStunLook( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceStun( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceStunLives( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceClass( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
int			BG_RotsGraspTarget( const rotsRun_t *run, float angle );		// -1 = nobody. In bg_rots_script.c
void		BG_RotsForceThrow( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
void		BG_RotsForceLevel( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result );
// Everybody alive the Force reaches: angle against the body, positive = right; arc whole; range in game units.
int			BG_RotsForceVictims( const rotsEnv_t *env, int entity, float yaw, float angle, float arc, float range, int *victims, int most );
qboolean	BG_RotsForceArc( const vec3_t origin, float yaw, const vec3_t point, float angle, float arc );

// What the original shows in a sequence, for the client: cgame/cg_rots_show.c. The scripts themselves say it, frame by
// frame, to env->shown; nothing else of them happens. sim is a copy that serves only this and has a class.
// The word is what the others cannot know: which way the scripts went.
#define ROTS_SHOW_KNOWN		1			// there is such a word
#define ROTS_SHOW_SHINES	2			// a charged or critical blow
#define ROTS_SHOW_HOLDS		4			// the grasp has somebody
#define ROTS_SHOW_ARMS		8			// Grievous has all four arms
#define ROTS_SHOW_GUN		16			// his gun is in the hand
#define ROTS_SHOW_AWAY		5			// first of four bits, one for each hand: neither hilt nor blade is there
#define ROTS_SHOW_OUT		9			// the same: the blade is lit
#define ROTS_SHOW_PAYS		0x2000		// there was enough Force, and somebody to use it on
#define ROTS_SHOW_WHOLE		0x4000		// he has all the health that he can heal back
int			BG_RotsPackShow( const rotsData_t *data, const rotsSim_t *sim );
void		BG_RotsReadShow( const rotsData_t *data, rotsSim_t *sim, int word );	// arms, weapons and blades of a fighter who is new here
// leaves the sequence of before and begins this one, which is first seen at this frame. qfalse = there is no such slot
qboolean	BG_RotsShowStart( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, int slot, int frame, int word );
// The slot of the sequence to which the script goes at this frame, ROTS_NONE = the one that the state finds, -1 = it goes on.
// Buttons that nobody knows here can make it wrong.
int			BG_RotsShowFrame( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, int frame, int word );
int			BG_RotsShowLast( const rotsData_t *data, int cls, int slot );		// the last frame that is played, -1 = none
void		BG_RotsShowLeave( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env );

// For the authors of script functions.
extern const rotsNative_t	rotsNatives[];		// bg_rots_script.c: everything the byte code may call, sorted by address
extern const int			rotsNumNatives;
void		BG_RotsOffer( rotsRun_t *run, const rotsLink_t *link );
void		BG_RotsOrder( rotsRun_t *run, uint32_t address, const rotsCell_t *args, int cells );
void		BG_RotsRequest( rotsRun_t *run, const rotsLink_t *link );	// BRANCH, STATE: at once or into the queue
int			BG_RotsRandom( rotsRun_t *run, int low, int high );			// both ends can come out
uint16_t	BG_RotsSubstitute( rotsRun_t *run, uint16_t slot );			// what starts instead of this one now
float		BG_RotsVarFloat( const rotsData_t *data, const rotsSim_t *sim, rotsRole_t role );
int			BG_RotsVarInt( const rotsData_t *data, const rotsSim_t *sim, rotsRole_t role );
void		BG_RotsSetVarFloat( const rotsData_t *data, rotsSim_t *sim, rotsRole_t role, float value );
void		BG_RotsSetVarInt( const rotsData_t *data, rotsSim_t *sim, rotsRole_t role, int value );
rotsCell_t	*BG_RotsVarAt( const rotsData_t *data, rotsSim_t *sim, int offset );	// by its place in the original, NULL = nobody uses it
void		BG_RotsRunState( rotsRun_t *run, rotsStatePart_t part );			// of the running state
void		BG_RotsChooseState( rotsRun_t *run, qboolean again );				// 0x38A0A0
void		BG_RotsForceState( rotsRun_t *run, int priority, qboolean enter );	// 0x38A030
qboolean	BG_RotsSelf( const rotsRun_t *run, rotsOther_t *self );				// the own fighter; qfalse = nobody answers
qboolean	BG_RotsOther( const rotsRun_t *run, int entity, rotsOther_t *other );
float		BG_RotsAngle( float degrees );										// exact, -180 to 180; q_math rounds to 16 bits
void		BG_RotsHome( rotsRun_t *run, const rotsHoming_t *homing );			// 0x1A8410
void		BG_RotsHomeByRow( rotsRun_t *run, const rotsRow_t *row, int target, qboolean draws );
qboolean	BG_RotsTargetFits( rotsRun_t *run, const rotsRow_t *row, int target );	// 0x174F20

/*
===========================================================================
10	bg_rots_rules.c

Hits, reactions, windows, damage, Force, rating. Only the server and the test program run it. It takes the records of
ticks that both fighters have reached and may change both states.
===========================================================================
*/

#define ROTS_KEPT_TICKS		32			// of a fighter: half a second
#define ROTS_MAX_SPAWNED	8
#define ROTS_VICTIM_WORDS	32			// one bit for each entity

typedef struct rotsSpawned_s {	// a flying or growing volume
	int64_t		since;			// tick, 0 = free
	uint16_t	object;			// ROTSL_OBJECTS
	uint16_t	attack;
	uint16_t	row;
	uint16_t	burst;			// 1 = it has hit something and is a shock wave now
	vec3_t		origin;			// map units
	vec3_t		direction;
	uint32_t	victims[ROTS_VICTIM_WORDS];
} rotsSpawned_t;

typedef struct rotsPush_s {		// a push on its way to somebody
	int16_t		victim;			// -1 = free
	int16_t		step;			// 0 to 3 by the distance when it left
	int64_t		tick;			// when it arrives
} rotsPush_t;

#define ROTS_MAX_PUSHES		8
#define ROTS_MAX_STUNNED	5

typedef enum {
	ROTSSABER_IN_HAND,
	ROTSSABER_FLIES,
	ROTSSABER_RETURNS
} rotsSaber_t;

typedef struct rotsForce_s {	// what the powers of one fighter are doing to others
	int16_t		lightning;		// victim of the lightning, -1 = none
	int16_t		numStunned;
	int32_t		lightningTicks;
	int16_t		stunned[ROTS_MAX_STUNNED];
	int16_t		stunTicks[ROTS_MAX_STUNNED];		// -1: is stunned
	uint8_t		saber;			// rotsSaber_t
	uint8_t		reserved;
	int16_t		saberTarget;
	float		saberWay;		// flown, game units
	vec3_t		saberOrigin;	// map units
	vec3_t		saberDirection;
	uint32_t	saberVictims[ROTS_VICTIM_WORDS];
} rotsForce_t;

typedef enum {					// what becomes of a shot that meets a fighter, as in the original (projectile+0x70C)
	ROTSSHOT_HITS,
	ROTSSHOT_AWAY,				// turned to the front, somewhere
	ROTSSHOT_BACK,				// turned to who fired it
	ROTSSHOT_PERFECT,			// the same: blocked at the last moment
	ROTSSHOT_SUPER				// the same with more force; also for shots that nothing else turns
} rotsShot_t;

typedef struct rotsFight_s {	// what the server knows beside rotsSim_t
	rotsSim_t	sim;
	rotsTick_t	ticks[ROTS_KEPT_TICKS];		// ring, tick % ROTS_KEPT_TICKS
	int64_t		done;						// the last tick with its hits resolved
	uint16_t	swing;						// rotsTick_t.starts the lists below belong to
	uint32_t	bladeVictims[ROTS_MAX_BLADES][ROTS_VICTIM_WORDS];
	uint32_t	limbVictims[ROTS_VICTIM_WORDS];
	uint16_t	struckIn;					// rotsTick_t.starts in which the blows below were taken
	uint16_t	struck;
	int32_t		ratingIdle;					// ticks since the last gain
	rotsSpawned_t	spawned[ROTS_MAX_SPAWNED];
	rotsPush_t	pushes[ROTS_MAX_PUSHES];
	rotsForce_t	force;
	uint8_t		shot;						// rotsShot_t of the shot the scripts are asked about now
	uint8_t		shotComes;					// it is still on its way
	int16_t		struckBy;					// who struck, pushed or threw him, -1 = nobody; a new sequence that is no reaction ends it (0x1582EF)
	uint16_t	startsSeen;					// rotsSim_t.starts, when that was looked at
	uint8_t		secondHand;					// it was somebody's flying body: his own hurts nobody (0x15A524)
	int64_t		pairTick;					// when it was formed; the sequences of the pair may still be to come
	int16_t		alone;						// ticks in sequences made for two, since the other one last played his half
	int16_t		begunFor;					// what the rules began for him last: with whom (-1 = nobody), and when
	int64_t		begunTick;
	int16_t		letGo;						// whom he let go last, and when: the next half may take him again at once
	int64_t		letGoTick;
	int16_t		lost;						// who died in a move of theirs and came back before its end, -1 = nobody, and rotsSim_t.starts of it
	uint16_t	lostIn;
} rotsFight_t;

void		BG_RotsFightInit( rotsFight_t *fight );		// after BG_RotsSpawn: nobody is held, pushed or stunned
struct rotsRulesEnv_s;
void		BG_RotsFightLeave( const rotsData_t *data, const struct rotsRulesEnv_s *env, rotsFight_t *fight );	// before he is gone: lets go of all
qboolean	BG_RotsFightStart( const rotsData_t *data, const struct rotsRulesEnv_s *env, rotsFight_t *fight, int slot, int target );
float		BG_RotsSaberSpeed( const rotsForce_t *force );	// of the thrown saber, map units a second

typedef struct rotsHit_s {
	int			attacker;		// entities
	int			victim;
	uint16_t	attack;
	uint16_t	row;
	uint32_t	location;		// ROTSLOC_*
	int			power;
	int			damageType;		// 1 saber, 2 Force, 4 shot, 6 paired move
	float		damage;			// of 1000
	vec3_t		point;			// map units
	const rotsReact_t	*reaction;	// NULL = none fitted
	int			victimSlot;		// what they start, ROTS_NONE = nothing
	int			attackerSlot;
	uint8_t		blocked;
	uint8_t		met;			// the blade of somebody who is not of this kind was in the way
} rotsHit_t;

typedef struct rotsRulesEnv_s {
	rotsEnv_t	env;			// user is that of these callbacks too; random and rules count, the rest is asked of asks()
	const rotsEnv_t	*( *asks )( void *user, int entity );				// the world as this fighter asks it, without himself
	rotsFight_t	*( *fighter )( void *user, int entity );							// NULL = not of this kind
	qboolean	( *mayHurt )( void *user, int attacker, int victim );
	// a hit that has been decided; the caller changes the health and shows it
	void		( *hit )( void *user, const rotsHit_t *hit );
	// a victim that is not of this kind: qtrue = the blow was parried
	qboolean	( *hitOther )( void *user, const rotsHit_t *hit );
	// asked in every tick of a blade near such a victim: does his own blade stop it here (point)? May be NULL
	qboolean	( *meets )( void *user, int attacker, int victim, const rotsVolume_t *before, const rotsVolume_t *now, int power, vec3_t point );
	void		( *pushes )( void *user, int entity );				// a push leaves the hand; may be NULL
	// a blast or shock wave begins, bursts, or (since is 0) ends; index in rotsFight_t.spawned; may be NULL
	void		( *spawned )( void *user, int entity, int index, const rotsObject_t *object );
	// an order that the rules do not know; may be NULL. What is only seen and heard does not come here: BG_RotsShowFrame
	void		( *order )( void *user, int entity, const rotsTick_t *tick, const rotsOrder_t *order );
	int			( *arrives )( void *user, int ticks );				// a push needs so many ticks; for the replay of recordings, may be NULL
} rotsRulesEnv_t;

// How an order is carried out. An order without a line here goes to rotsRulesEnv_t.order.
typedef void ( *rotsOrderCall_t )( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick, const rotsCell_t *args );
typedef struct rotsOrderFunc_s {
	uint32_t		address;
	rotsOrderCall_t	call;
} rotsOrderFunc_t;
extern const rotsOrderFunc_t	rotsOrderFuncs[];	// sorted by address
extern const int				rotsNumOrderFuncs;

// Resolves one tick that everybody in the list has reached, in this order of attackers. The caller alternates it.
void		BG_RotsResolveTick( const rotsData_t *data, const rotsRulesEnv_t *env, const int *entities, int count, int64_t tick );
// Carries out what the scripts of one tick asked for: pairs, objects, damage, Force, variables of the partner.
void		BG_RotsRunOrders( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, const rotsTick_t *tick );
// for rotsEnv_t.asked: carries out at once what forms, ends and plays the pairs, and takes it out of the record
void		BG_RotsPairOrders( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight );
// Do two capsules meet on their way from the tick before to this one.
qboolean	BG_RotsSweep( const rotsVolume_t *before, const rotsVolume_t *now, const rotsTick_t *victimBefore, const rotsTick_t *victimNow, vec3_t point );
uint32_t	BG_RotsLocation( const rotsTick_t *victim, const vec3_t attackerOrigin, qboolean blocking );
qboolean	BG_RotsCanParry( rotsFight_t *fight, const vec3_t from );
const rotsReact_t	*BG_RotsFindReaction( const rotsData_t *data, const rotsSim_t *attacker, const rotsSim_t *victim, const rotsHit_t *hit );
qboolean	BG_RotsWindowOpen( const rotsSim_t *attacker, int window );
float		BG_RotsDamage( const rotsData_t *data, const rotsSim_t *attacker, const rotsSim_t *victim, const rotsHit_t *hit );
// A blow of another combat system: starts the victim's reaction. damage is final and taken off by the caller.
// qtrue = blocked.
qboolean	BG_RotsStruck( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, int attacker, const vec3_t from, int power, float damage, qboolean blockable );
// Shots. A shot on this way (map units) would come so near that the fighter can answer it. floor: where the fighter stands.
qboolean	BG_RotsShotMeets( const rotsData_t *data, const rotsSim_t *sim, const vec3_t floor, const vec3_t from, const vec3_t way );
// The fighter's scripts say what becomes of it: once when it will be there in ROTS_SHOT_AHEAD seconds (touches is false),
// and, if that turns it at all, again when it touches the body. direction: of the shot; mode: the answer so far.
#define ROTS_SHOT_AHEAD		0.1f
rotsShot_t	BG_RotsShot( const rotsData_t *data, const rotsRulesEnv_t *env, rotsFight_t *fight, qboolean touches, rotsShot_t mode, const vec3_t direction );
// Where a turned shot goes: a unit vector and a factor for the speed. shooter: where its owner stands, NULL = nobody is
// there; tall: the owner is somebody with a body. random: four numbers of 0 to 1.
float		BG_RotsShotPath( const rotsSim_t *sim, rotsShot_t mode, const vec3_t at, const vec3_t shooter, qboolean tall, const float random[4], vec3_t direction );
