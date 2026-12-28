/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code, based on OpenJK.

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


#pragma once

// Filename:-	bg_rootmotion.h
//
// Ways that an animation makes over the ground and through the air.
//
// Jedi Academy's animations stand on the spot and the game's code moves the player. A skeleton of its own
// (models/players/_humanoid_*/_humanoid.gla) may bring animations that need their own way: a leap that has to land where
// its feet do. The way lies in rootmotion.cfg beside the .gla. tools/rots writes it for the fighters of "Revenge of the
// Sith"; any other skeleton can have one:
//
//	rootmotion 1
//	joined
//	whole
//	whole NAME
//	anim NAME SECONDS KEYS [ground] [up] [yaw] [physics] [reach UNITS]
//	PART FORWARD LEFT UP YAW		one line for each key, KEYS of them
//
// "joined" (may be left out) says that wind-up, stroke, transition and return of the lightsaber begin exactly as the one before
// ends, at the same speed: the client then need not blend them into each other, which would hold the body up every time.
// "whole" (may be left out) says that wind-ups, strokes and transitions are always made with the whole body and make their own way,
// also when he runs: leaps, which an upper body on running legs cannot show. With a name it is so for this stroke only, a spin,
// and the movement keys go on moving him.
// PART runs from 0, the first frame of the animation, to 1, its last one, however long the game plays it. FORWARD, LEFT and
// UP are units from the place at the start, forward is where the body looked then. YAW is in degrees to the left. Between two
// keys the way is straight. SECONDS is the length from the first frame to the last at 30 frames a second. The words say what
// the way contains; "physics" means that the game's own code moves the player while this animation plays (running, jumping),
// the way is only information then. "reach" marks a move in which Jedi Academy's own code moves the player: how far it takes
// him along and, if a second number follows, up, for hosts who want its distances (g_rootMotion 2). A way that is in the
// bones is not listed: nothing may be moved twice.
//
// This module only reads and measures. It keeps no state of a player, so the server and the prediction of the client get the
// same step from the same times. PM_RootMotion (bg_pmove.c) moves the player. docs/rots/JA_VERSIONS.md has the whole story.

#include "qcommon/q_shared.h"

#define ROOTMOTION_GROUND	1		// forward and left
#define ROOTMOTION_UP		2		// the height of a flight; gravity has to rest meanwhile
#define ROOTMOTION_YAW		4		// the body turns to another heading
#define ROOTMOTION_PHYSICS	8		// the game moves the player itself
#define ROOTMOTION_REACH	16		// Jedi Academy's own code moves the player in this move too

typedef struct bgRootKey_s {
	float	part, forward, left, up, yaw;
} bgRootKey_t;

typedef struct bgRootMove_s {
	int					anim;		// BOTH_*
	int					flags;		// ROOTMOTION_*
	float				seconds;	// length of the original
	float				stretch;	// what forward and left have to be multiplied by for Jedi Academy's distance, 1 without "reach"
	float				lift;		// the same for up
	float				flightEnd;	// part at which the last flight of the way is over, 0 without one
	int					numKeys;
	const bgRootKey_t	*keys;
} bgRootMove_t;

// All ways of one skeleton. The pointers below stay valid until BG_RootMotion_Reset.
typedef struct bgRootSet_s bgRootSet_t;

// The ways of a skeleton (its .gla or its animation.cfg, with or without the ending), NULL if it brings none.
const bgRootSet_t *BG_RootMotion_Set( const char *gla );

// The same for a player's model ("model/skin"), remembered for each client until the name changes, and for an animation set
// of its own (bgAllAnims, computer-controlled characters), so that both may be asked for every command.
const bgRootSet_t *BG_RootMotion_ClientSet( int clientNum, const char *modelSkin );
const bgRootSet_t *BG_RootMotion_AnimSet( int animIndex );

// Whether the moves of a stroke follow each other without a break ("joined").
qboolean BG_RootMotion_Joined( const bgRootSet_t *set );

// Named JA-compatible packs can opt into blended turns and extended chains.
qboolean BG_AnimForgeSet( const bgRootSet_t *set );
int BG_AnimForgeLegsForPose( const bgRootSet_t *set, int legs, int torso );
float BG_AnimForgeJumpTurn( const bgRootSet_t *set, float legsFrame, float torsoFrame, float turned );
int BG_AnimForgeBase( int anim );

// Whether a stroke is always made with the legs ("whole").
qboolean BG_RootMotion_Whole( const bgRootSet_t *set, int anim );
// Whether it is a leap besides, which takes him its own way whatever keys are held.
qboolean BG_RootMotion_Leaps( const bgRootSet_t *set, int anim );

// By how much the legs have to turn to the left when the upper body plays another animation. The game leaves the upper body as
// the stroke has it and the legs run straight on: a stroke that turns the hips far would wring the waist. hips.cfg beside the
// .gla says for every frame of the skeleton where the hips look; 0 without one. The frames are those that are drawn now.
// turned: how far the way he goes has turned the legs already.
float BG_RootMotion_LegsTurn( const bgRootSet_t *set, float legsFrame, float torsoFrame, float turned );

// To be called before BG_G2PlayerAngles (bg_pmove.c) with the skeleton of the figure, NULL for one without a table.
void BG_G2HipsOf( const bgRootSet_t *set );

// The way of an animation, NULL if there is none.
const bgRootMove_t *BG_RootMotion_Find( const bgRootSet_t *set, int anim );

// A number for the text of the file, never 0 or 1: a client with another file than the server predicts other steps.
int BG_RootMotion_Sum( const bgRootSet_t *set );

// The step from one part of the animation to a later one, seen from where the body stands and looks at "from":
// forward, left, up; yaw (may be NULL) in degrees. to < from: a loop that started again in between.
void BG_RootMotion_Step( const bgRootMove_t *move, float from, float to, vec3_t step, float *yaw );

// The same, turned to the world by the yaw of the body.
void BG_RootMotion_WorldStep( const bgRootMove_t *move, float from, float to, float bodyYaw, vec3_t step, float *yaw );

// The part that is drawn when the animation has been played for so many milliseconds. whole: how long the game's own
// animation lasts, to which the frames of the skeleton are stretched (bg_animremap.c, "fit").
float BG_RootMotion_Part( const bgRootMove_t *move, int whole, float played );

// Does the way begin to rise between these two parts?
qboolean BG_RootMotion_TakesOff( const bgRootMove_t *move, float from, float to );

// Forget all tables; they are read again when they are needed (new map, new files).
void BG_RootMotion_Reset( void );
