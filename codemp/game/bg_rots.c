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

// Filename:-	bg_rots.c
//
// The interpreter for the fighters of "Revenge of the Sith": it loads rots.dat, runs the byte code, plays the sequences
// and works out how the fighter wants to move. The script functions stand in bg_rots_script.c. Addresses are places in
// the original that a rule was read from.

#include "qcommon/q_shared.h"
#include "bg_rots.h"

#define GRAVITY				384.0f			// game units a second each second (0x1650A0)
#define FORCE_A_TICK		( 31.25f / 60.0f )
#define LEAST				1e-6f			// what is left of a tick when a step ends exactly on it (0x49C5B0)
#define MAX_FRAMES			64				// whole frames of one tick
#define RAMP_TICKS			20				// so long the way of a clip needs to count fully in a blend (0x80270)
#define VAR_ON_GROUND		0x1DC			// of the scripts: stood on the ground a tick ago

/*
===========================================================================
LOAD
===========================================================================
*/

typedef struct rotsLoad_s {
	rotsData_t		*data;
	char			*error;
	size_t			errorSize;
} rotsLoad_t;

static const uint16_t	lumpSizes[ROTSL_COUNT] = {
	1, 4, 2, 4, sizeof( rotsBlock_t ), sizeof( rotsFunc_t ), sizeof( rotsHelper_t ), sizeof( rotsVar_t ), 4, 4, 4, 4,
	sizeof( rotsClip_t ), sizeof( rotsRoot_t ), sizeof( rotsTrack_t ), 2, sizeof( rotsCue_t ), sizeof( rotsSeq_t ),
	sizeof( rotsStep_t ), sizeof( rotsClass_t ), sizeof( rotsSlot_t ), 2, sizeof( rotsSub_t ), sizeof( rotsState_t ),
	sizeof( rotsWall_t ), sizeof( rotsLimb_t ), sizeof( rotsObject_t ), sizeof( rotsRow_t ), sizeof( rotsReactSet_t ),
	sizeof( rotsReactMove_t ), sizeof( rotsReact_t ), sizeof( rotsCounter_t ), 2
};

static qboolean Load_Fail( const rotsLoad_t *load, const char *format, ... ) {
	va_list	args;

	va_start( args, format );
	Q_vsnprintf( load->error, load->errorSize, format, args );
	va_end( args );
	return qfalse;
}

static uint32_t Load_Crc( const uint8_t *bytes, size_t count ) {
	uint32_t	table[256], crc = 0xFFFFFFFFu;
	uint32_t	i;
	size_t		at;

	for ( i = 0; i < 256; i++ ) {
		uint32_t	value = i;
		int			bit;

		for ( bit = 0; bit < 8; bit++ ) {
			value = value & 1 ? value >> 1 ^ 0xEDB88320u : value >> 1;
		}
		table[i] = value;
	}
	for ( at = 0; at < count; at++ ) {
		crc = table[( crc ^ bytes[at] ) & 0xFF] ^ crc >> 8;
	}
	return crc ^ 0xFFFFFFFFu;
}

static qboolean Check_Header( const rotsLoad_t *load, const void *file, size_t size ) {
	const rotsHeader_t	*header = (const rotsHeader_t *)file;
	int					i;

	if ( size < sizeof( *header ) || header->ident != ROTS_DAT_IDENT ) {
		return Load_Fail( load, "this is no rots.dat" );
	}
	if ( header->version != ROTS_DAT_VERSION || header->numLumps != ROTSL_COUNT ) {
		return Load_Fail( load, "version %u, this program needs %d: export the file again", header->version, ROTS_DAT_VERSION );
	}
	if ( header->fileSize != size ) {
		return Load_Fail( load, "%u bytes, but it should have %u", (unsigned)size, header->fileSize );
	}
	if ( Load_Crc( (const uint8_t *)file + offsetof( rotsHeader_t, program ), size - offsetof( rotsHeader_t, program ) ) != header->crc ) {
		return Load_Fail( load, "the file is damaged: wrong checksum" );
	}
	for ( i = 0; i < ROTSL_COUNT; i++ ) {
		const rotsLump_t	*lump = &header->lumps[i];

		if ( lump->size != lumpSizes[i] || lump->offset % 4 || lump->offset < sizeof( *header ) || lump->offset > size
			|| (uint64_t)lump->count * lump->size > size - lump->offset || lump->count > 0x7FFFFFFF ) {
			return Load_Fail( load, "table %d does not fit into the file", i );
		}
	}
	if ( !header->lumps[ROTSL_STRINGS].count
		|| ( (const char *)file )[header->lumps[ROTSL_STRINGS].offset + header->lumps[ROTSL_STRINGS].count - 1] ) {
		return Load_Fail( load, "the texts have no end" );
	}
	return qtrue;
}

static void Load_Tables( rotsData_t *data ) {
	const uint8_t	*file = (const uint8_t *)data->header;
	int				i;

#define TABLE( member, lump )	data->member = (const void *)( file + data->header->lumps[lump].offset )
	for ( i = 0; i < ROTSL_COUNT; i++ ) {
		data->num[i] = (int)data->header->lumps[i].count;
	}
	TABLE( strings, ROTSL_STRINGS );
	TABLE( words, ROTSL_WORDS );
	TABLE( shorts, ROTSL_SHORTS );
	TABLE( code, ROTSL_CODE );
	TABLE( blocks, ROTSL_BLOCKS );
	TABLE( funcs, ROTSL_FUNCS );
	TABLE( helpers, ROTSL_HELPERS );
	TABLE( vars, ROTSL_VARS );
	TABLE( names, ROTSL_NAMES );
	TABLE( attacks, ROTSL_ATTACKS );
	TABLE( windows, ROTSL_WINDOWS );
	TABLE( places, ROTSL_PLACES );
	TABLE( clips, ROTSL_CLIPS );
	TABLE( root, ROTSL_ROOT );
	TABLE( tracks, ROTSL_TRACKS );
	TABLE( samples, ROTSL_SAMPLES );
	TABLE( cues, ROTSL_CUES );
	TABLE( seqs, ROTSL_SEQS );
	TABLE( steps, ROTSL_STEPS );
	TABLE( classes, ROTSL_CLASSES );
	TABLE( slots, ROTSL_SLOTS );
	TABLE( slotOf, ROTSL_SLOTOF );
	TABLE( subs, ROTSL_SUBS );
	TABLE( states, ROTSL_STATES );
	TABLE( walls, ROTSL_WALLS );
	TABLE( limbs, ROTSL_LIMBS );
	TABLE( objects, ROTSL_OBJECTS );
	TABLE( rows, ROTSL_ROWS );
	TABLE( sets, ROTSL_SETS );
	TABLE( moves, ROTSL_MOVES );
	TABLE( rules, ROTSL_RULES );
	TABLE( counters, ROTSL_COUNTERS );
	TABLE( rowOf, ROTSL_ROWOF );
#undef TABLE
}

/*
Every number of the file that points somewhere is checked once here, so nothing behind the loader has to doubt it.
*/

static qboolean Points( const rotsData_t *data, rotsLumpNum_t lump, uint32_t value ) {
	return (qboolean)( value < (uint32_t)data->num[lump] );
}

static qboolean Points_Or_None( const rotsData_t *data, rotsLumpNum_t lump, uint16_t value ) {
	return (qboolean)( value == ROTS_NONE || value < data->num[lump] );
}

static qboolean Range_Fits( const rotsData_t *data, rotsLumpNum_t lump, uint32_t first, uint32_t count ) {
	return (qboolean)( first <= (uint32_t)data->num[lump] && count <= (uint32_t)data->num[lump] - first );
}

static qboolean Blocks_Fit( const rotsData_t *data, const uint16_t *blocks, int count ) {
	int	i;

	for ( i = 0; i < count; i++ ) {
		if ( !Points_Or_None( data, ROTSL_BLOCKS, blocks[i] ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

static qboolean Strings_Fit( const rotsData_t *data, const uint32_t *strings, int count ) {
	int	i;

	for ( i = 0; i < count; i++ ) {
		if ( !Points( data, ROTSL_STRINGS, strings[i] ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

// Numbers of a tick.
static int Track_Width( int kind ) {
	return kind <= ROTSTRACK_LIMB ? 6 : kind == ROTSTRACK_HIPS ? 1 : 4;
}

static qboolean Clip_Fits( const rotsData_t *data, const rotsClip_t *clip ) {
	int	i;

	if ( !Points( data, ROTSL_STRINGS, clip->name ) || clip->ticks < 1 || clip->ticks > 511
		|| ( clip->firstRoot != 0xFFFFFFFFu && !Range_Fits( data, ROTSL_ROOT, clip->firstRoot, clip->ticks ) )
		|| !Range_Fits( data, ROTSL_TRACKS, clip->firstTrack, clip->numTracks )
		|| !Range_Fits( data, ROTSL_CUES, clip->firstCue, clip->numCues ) ) {
		return qfalse;
	}
	for ( i = 0; i < clip->numTracks; i++ ) {
		const rotsTrack_t	*track = &data->tracks[clip->firstTrack + i];
		const int			width = Track_Width( track->kind );

		if ( track->kind > ROTSTRACK_HIPS || track->from + track->count > clip->ticks
			|| !Range_Fits( data, ROTSL_SAMPLES, track->first, (uint32_t)track->count * width ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

static qboolean Seq_Fits( const rotsData_t *data, const rotsSeq_t *seq ) {
	int	i;

	if ( !Points( data, ROTSL_STRINGS, seq->name ) || !Range_Fits( data, ROTSL_STEPS, seq->firstStep, seq->numSteps )
		|| !Blocks_Fit( data, seq->pass, ROTSP_COUNT ) || !Points_Or_None( data, ROTSL_NAMES, seq->next ) ) {
		return qfalse;
	}
	for ( i = 0; i < seq->numSteps; i++ ) {
		const rotsStep_t	*step = &data->steps[seq->firstStep + i];

		if ( step->kind > ROTSSTEP_TWEEN || !Points_Or_None( data, ROTSL_BLOCKS, step->block )
			|| ( step->kind >= ROTSSTEP_REPEAT && !step->ticks ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

static qboolean Class_Fits( const rotsData_t *data, const rotsClass_t *cls ) {
	if ( !Points( data, ROTSL_STRINGS, cls->name ) || !Points_Or_None( data, ROTSL_CLASSES, cls->parent ) ) {
		return qfalse;
	}
	return (qboolean)( Blocks_Fit( data, cls->handlers, ROTSH_COUNT ) && cls->numSlots <= ROTS_MAX_SLOTS
		&& cls->numStates <= ROTS_MAX_STATES && cls->numLimbs <= ROTS_MAX_LIMBS && cls->blades <= ROTS_MAX_BLADES
		&& Range_Fits( data, ROTSL_SLOTS, cls->firstSlot, cls->numSlots )
		&& ( !cls->playable || ( Range_Fits( data, ROTSL_SLOTOF, (uint32_t)cls->slotLine * data->num[ROTSL_NAMES], data->num[ROTSL_NAMES] )
			&& Range_Fits( data, ROTSL_ROWOF, (uint32_t)cls->slotLine * data->num[ROTSL_ATTACKS], data->num[ROTSL_ATTACKS] ) ) )
		&& Range_Fits( data, ROTSL_SUBS, cls->firstSub, cls->numSubs ) && Range_Fits( data, ROTSL_STATES, cls->firstState, cls->numStates )
		&& Range_Fits( data, ROTSL_WALLS, cls->firstWall, cls->numWalls ) && Range_Fits( data, ROTSL_LIMBS, cls->firstLimb, cls->numLimbs )
		&& Range_Fits( data, ROTSL_SETS, cls->firstReact, cls->numReacts ) && Range_Fits( data, ROTSL_SETS, cls->firstBody, cls->numBodies )
		&& Range_Fits( data, ROTSL_COUNTERS, cls->firstCounter, cls->numCounters ) );
}

static qboolean Rule_Fits( const rotsData_t *data, const rotsReact_t *rule ) {
	int	i;

	if ( !Strings_Fit( data, &rule->attacker, 1 ) || !Strings_Fit( data, &rule->sound, 2 )
		|| !Range_Fits( data, ROTSL_SHORTS, rule->firstReaction, rule->numReactions )
		|| !Points_Or_None( data, ROTSL_NAMES, rule->attackerReaction ) ) {
		return qfalse;
	}
	for ( i = 0; i < rule->numReactions; i++ ) {
		const uint16_t	reaction = data->shorts[rule->firstReaction + i];

		if ( reaction >= ( rule->flags & ROTSRF_EVENT ? ROTSH_COUNT : data->num[ROTSL_NAMES] ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

#define EACH( lump, what, test ) \
	for ( i = 0; i < data->num[lump]; i++ ) { \
		if ( !( test ) ) { \
			return Load_Fail( load, "%s %d points to nothing", what, i ); \
		} \
	}

static qboolean Check_Records( const rotsLoad_t *load ) {
	const rotsData_t	*data = load->data;
	int					i;

	if ( data->num[ROTSL_VARS] > ROTS_MAX_VARS || data->num[ROTSL_WINDOWS] > ROTS_MAX_WINDOWS || data->num[ROTSL_CLASSES] > 64 ) {
		return Load_Fail( load, "too many variables, counter windows or classes" );
	}
	EACH( ROTSL_NAMES, "name", Points( data, ROTSL_STRINGS, data->names[i] ) );
	EACH( ROTSL_ATTACKS, "attack", Points( data, ROTSL_STRINGS, data->attacks[i] ) );
	EACH( ROTSL_WINDOWS, "counter window", Points( data, ROTSL_STRINGS, data->windows[i] ) );
	EACH( ROTSL_PLACES, "place", Points( data, ROTSL_STRINGS, data->places[i] ) );
	EACH( ROTSL_VARS, "variable", Points( data, ROTSL_STRINGS, data->vars[i].name ) && data->vars[i].type <= ROTST_I16
		&& data->vars[i].role < ROTSR_COUNT );
	EACH( ROTSL_FUNCS, "function", Points( data, ROTSL_STRINGS, data->funcs[i].name ) && data->funcs[i].kind < ROTSK_COUNT
		&& data->funcs[i].cells <= ROTS_MAX_CELLS && data->funcs[i].ret <= 3 );
	EACH( ROTSL_HELPERS, "helper", Points( data, ROTSL_STRINGS, data->helpers[i].name ) && Points( data, ROTSL_BLOCKS, data->helpers[i].block )
		&& data->helpers[i].cells <= ROTS_MAX_CELLS && data->helpers[i].ret <= 1 );
	EACH( ROTSL_CLIPS, "clip", Clip_Fits( data, &data->clips[i] ) );
	EACH( ROTSL_CUES, "cue", Points( data, ROTSL_STRINGS, data->cues[i].name ) );
	EACH( ROTSL_SEQS, "sequence", Seq_Fits( data, &data->seqs[i] ) );
	EACH( ROTSL_CLASSES, "class", Class_Fits( data, &data->classes[i] ) );
	EACH( ROTSL_SLOTS, "slot", Points_Or_None( data, ROTSL_SEQS, data->slots[i].seq ) && Points_Or_None( data, ROTSL_CLIPS, data->slots[i].clip )
		&& Points_Or_None( data, ROTSL_ROWS, data->slots[i].row ) && Points_Or_None( data, ROTSL_NAMES, data->slots[i].name )
		&& Points_Or_None( data, ROTSL_CLIPS, data->slots[i].cape ) );
	EACH( ROTSL_SUBS, "substitution", Points_Or_None( data, ROTSL_BLOCKS, data->subs[i].condition ) );
	EACH( ROTSL_STATES, "state", Points( data, ROTSL_STRINGS, data->states[i].name ) && Blocks_Fit( data, data->states[i].part, ROTSS_COUNT ) );
	EACH( ROTSL_WALLS, "wall rule", Points( data, ROTSL_STRINGS, data->walls[i].event ) );
	EACH( ROTSL_LIMBS, "limb", Points( data, ROTSL_STRINGS, data->limbs[i].bone ) );
	EACH( ROTSL_OBJECTS, "object", Points( data, ROTSL_STRINGS, data->objects[i].name )
		&& ( data->objects[i].attack == 0xFFFFFFFFu || Points( data, ROTSL_ATTACKS, data->objects[i].attack ) ) );
	EACH( ROTSL_ROWS, "attack row", Points( data, ROTSL_STRINGS, data->rows[i].name ) && Points_Or_None( data, ROTSL_ATTACKS, data->rows[i].counter )
		&& Strings_Fit( data, &data->rows[i].hit, 3 ) );
	EACH( ROTSL_SETS, "reaction set", Points( data, ROTSL_STRINGS, data->sets[i].section )
		&& Range_Fits( data, ROTSL_MOVES, data->sets[i].firstMove, data->sets[i].numMoves )
		&& Range_Fits( data, ROTSL_RULES, data->sets[i].firstRule, data->sets[i].numRules ) );
	EACH( ROTSL_MOVES, "move", Points( data, ROTSL_ATTACKS, data->moves[i].attack ) );
	EACH( ROTSL_RULES, "reaction", Rule_Fits( data, &data->rules[i] ) );
	EACH( ROTSL_COUNTERS, "counter", Points( data, ROTSL_WINDOWS, data->counters[i].window )
		&& Points_Or_None( data, ROTSL_VARS, data->counters[i].variable ) );
	EACH( ROTSL_ROWOF, "row of an attack", Points_Or_None( data, ROTSL_ROWS, data->rowOf[i] ) );
	EACH( ROTSL_BLOCKS, "block", data->blocks[i].count && data->blocks[i].stack <= ROTS_MAX_STACK && data->blocks[i].temps <= ROTS_MAX_TEMPS
		&& Range_Fits( data, ROTSL_CODE, data->blocks[i].first, data->blocks[i].count ) );
	return qtrue;
}

typedef enum {
	OPER_NONE,
	OPER_WORD,
	OPER_VAR,
	OPER_TEMP,
	OPER_JUMP,
	OPER_CALL,
	OPER_HELPER,
	OPER_COUNT
} rotsOperand_t;

static const uint8_t	opTakes[ROP_COUNT] = {
	0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0,	2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1, 1,	2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
	2, 2, 2, 2, 1, 1, 2, 2, 2, 2, 2, 2, 1, 1
};
static const uint8_t	opGives[ROP_COUNT] = {
	0, 1, 1, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0,	1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,	1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
	1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1
};
static const uint8_t	opOperand[ROP_JUMP_SET + 3] = {
	OPER_NONE, OPER_NONE, OPER_WORD, OPER_VAR, OPER_VAR, OPER_TEMP, OPER_TEMP, OPER_NONE, OPER_NONE, OPER_COUNT,
	OPER_JUMP, OPER_JUMP, OPER_JUMP, OPER_CALL, OPER_HELPER
};

// What an instruction does to the stack. qfalse = its operand points to nothing.
static qboolean Op_Effect( const rotsData_t *data, const rotsBlock_t *block, uint32_t word, int *takes, int *gives ) {
	const uint32_t	op = ROP_CODE( word ), a = ROP_A( word ), b = ROP_B( word );

	if ( op >= ROP_COUNT ) {
		return qfalse;
	}
	*takes = opTakes[op];
	*gives = opGives[op];
	switch ( op < ARRAY_LEN( opOperand ) ? opOperand[op] : OPER_NONE ) {
	case OPER_WORD:
		return Points( data, ROTSL_WORDS, b );
	case OPER_VAR:
		return (qboolean)( a <= 1 && Points( data, ROTSL_VARS, b ) );
	case OPER_TEMP:
		return (qboolean)( b < block->temps );
	case OPER_COUNT:
		*takes = (int)b;
		return qtrue;
	case OPER_CALL:
		if ( !Points( data, ROTSL_FUNCS, b ) || a != data->funcs[b].cells ) {
			return qfalse;
		}
		*takes = (int)a;
		*gives = data->funcs[b].ret;
		return qtrue;
	case OPER_HELPER:
		if ( !Points( data, ROTSL_HELPERS, b ) || a != data->helpers[b].cells ) {
			return qfalse;
		}
		*takes = (int)a;
		*gives = data->helpers[b].ret;
		return qtrue;
	default:
		return qtrue;
	}
}

// Follows all ways through a block. depth: scratch, one for each instruction; todo: the same, places still to visit.
static qboolean Check_Block( const rotsLoad_t *load, int number, int16_t *depth, uint16_t *todo ) {
	const rotsData_t	*data = load->data;
	const rotsBlock_t	*block = &data->blocks[number];
	const uint32_t		*code = &data->code[block->first];
	int					waiting = 1, end = -1, i;

	for ( i = 0; i < block->count; i++ ) {
		int	takes, gives;

		if ( !Op_Effect( data, block, code[i], &takes, &gives ) ) {
			return Load_Fail( load, "block %d, instruction %d: unknown or pointing to nothing", number, i );
		}
		depth[i] = -1;
	}
	depth[0] = 0;
	todo[0] = 0;
	while ( waiting ) {
		int	at = todo[--waiting];
		int	takes = 0, gives = 0, after, ways[2], numWays = 0;

		Op_Effect( data, block, code[at], &takes, &gives );
		after = depth[at] - takes + gives;
		if ( depth[at] < takes || after > block->stack ) {
			return Load_Fail( load, "block %d, instruction %d: the stack does not fit", number, at );
		}
		switch ( ROP_CODE( code[at] ) ) {
		case ROP_END:
			if ( end >= 0 && end != depth[at] ) {
				return Load_Fail( load, "block %d ends with different stacks", number );
			}
			end = depth[at];
			break;
		case ROP_JUMP_ZERO:
		case ROP_JUMP_SET:
			ways[numWays++] = at + 1;
			// falls through
		case ROP_JUMP:
			ways[numWays++] = at + 1 + ROP_B_SIGNED( code[at] );
			break;
		default:
			ways[numWays++] = at + 1;
			break;
		}
		for ( i = 0; i < numWays; i++ ) {
			if ( ways[i] < 0 || ways[i] >= block->count || ( depth[ways[i]] >= 0 && depth[ways[i]] != after ) ) {
				return Load_Fail( load, "block %d, instruction %d leads nowhere", number, at );
			}
			if ( depth[ways[i]] < 0 ) {
				depth[ways[i]] = (int16_t)after;
				todo[waiting++] = (uint16_t)ways[i];
			}
		}
	}
	return qtrue;
}

static qboolean Check_Code( const rotsLoad_t *load ) {
	const rotsData_t	*data = load->data;
	int16_t				*depth;
	qboolean			good = qtrue;
	int					i;

	depth = (int16_t *)malloc( 0x10000 * 2 * sizeof( *depth ) );
	if ( !depth ) {
		return Load_Fail( load, "no memory" );
	}
	for ( i = 0; i < data->num[ROTSL_BLOCKS] && good; i++ ) {
		good = Check_Block( load, i, depth, (uint16_t *)depth + 0x10000 );
	}
	free( depth );
	return good;
}

static const rotsNative_t *Native_By_Address( uint32_t address ) {
	int	low = 0, high = rotsNumNatives - 1;

	while ( low <= high ) {
		const int	middle = ( low + high ) / 2;

		if ( rotsNatives[middle].address == address ) {
			return &rotsNatives[middle];
		}
		if ( rotsNatives[middle].address < address ) {
			low = middle + 1;
		} else {
			high = middle - 1;
		}
	}
	return NULL;
}

// A function that may be missing is left out when the file describes it in another way than this program knows it.
static qboolean Bind_Functions( const rotsLoad_t *load ) {
	const rotsData_t	*data = load->data;
	int					i;

	for ( i = 0; i < data->num[ROTSL_FUNCS]; i++ ) {
		const rotsFunc_t	*func = &data->funcs[i];
		const rotsNative_t	*native = Native_By_Address( func->address );

		data->natives[i] = native;
		if ( native && ( native->cells != func->cells || ( native->ret != func->ret && func->ret ) ) ) {		// 0 = the file has no use for the answer
			if ( func->kind >= ROTSK_PRESENTATION ) {
				data->natives[i] = NULL;
				continue;
			}
			return Load_Fail( load, "%s 0x%X has %d numbers and gives %d; this program knows it with %d and %d",
				ROTS_STRING( data, func->name ), func->address, func->cells, func->ret, native->cells, native->ret );
		}
	}
	return qtrue;
}

// The first function a block misses, looking through its helpers as well.
static uint16_t Block_Missing( const rotsData_t *data, const rotsBlock_t *block ) {
	int	i;

	for ( i = 0; i < block->count; i++ ) {
		const uint32_t	word = data->code[block->first + i];

		if ( ROP_CODE( word ) == ROP_CALL && !data->natives[ROP_B( word )] && data->funcs[ROP_B( word )].kind <= ROTSK_HELPER ) {
			return (uint16_t)ROP_B( word );
		}
		if ( ROP_CODE( word ) == ROP_HELPER && data->missing[data->helpers[ROP_B( word )].block] != ROTS_NONE ) {
			return data->missing[data->helpers[ROP_B( word )].block];
		}
	}
	return ROTS_NONE;
}

static void Mark_Incomplete( rotsData_t *data ) {
	qboolean	more = qtrue;
	int			i, j;

	for ( i = 0; i < data->num[ROTSL_BLOCKS]; i++ ) {
		data->missing[i] = ROTS_NONE;
	}
	while ( more ) {
		more = qfalse;
		for ( i = 0; i < data->num[ROTSL_BLOCKS]; i++ ) {
			if ( data->missing[i] == ROTS_NONE ) {
				data->missing[i] = Block_Missing( data, &data->blocks[i] );
				more = (qboolean)( more || data->missing[i] != ROTS_NONE );
			}
		}
	}
	for ( i = 0; i < data->num[ROTSL_SEQS]; i++ ) {
		const rotsSeq_t	*seq = &data->seqs[i];

		data->incomplete[i] = ROTS_NONE;
		for ( j = 0; j < ROTSP_COUNT + seq->numSteps && data->incomplete[i] == ROTS_NONE; j++ ) {
			const uint16_t	block = j < ROTSP_COUNT ? seq->pass[j] : data->steps[seq->firstStep + j - ROTSP_COUNT].block;

			if ( block != ROTS_NONE ) {
				data->incomplete[i] = data->missing[block];
			}
		}
	}
}

static void Load_Roles( rotsData_t *data ) {
	int	i;

	for ( i = 0; i < ROTSR_COUNT; i++ ) {
		data->role[i] = ROTS_NONE;
	}
	for ( i = 0; i < data->num[ROTSL_VARS]; i++ ) {
		if ( data->vars[i].role != ROTSR_NONE ) {
			data->role[data->vars[i].role] = (uint16_t)i;
		}
	}
	for ( i = 0; i < data->num[ROTSL_NAMES]; i++ ) {
		const int	attack = BG_RotsAttackByText( data, ROTS_STRING( data, data->names[i] ) );

		data->attackOf[i] = attack < 0 ? ROTS_NONE : (uint16_t)attack;
	}
}

#define ALIGN( size )	( ( ( size ) + 15 ) & ~(size_t)15 )

rotsData_t *BG_RotsLoad( const void *file, size_t size, char *error, size_t errorSize ) {
	const rotsHeader_t	*header = (const rotsHeader_t *)file;
	const size_t		head = ALIGN( sizeof( rotsData_t ) );
	rotsLoad_t			load = { NULL, error, errorSize };
	size_t				natives, shorts;
	uint8_t				*block;

	if ( !Check_Header( &load, file, size ) ) {
		return NULL;
	}
	natives = head + ALIGN( size );
	shorts = natives + header->lumps[ROTSL_FUNCS].count * sizeof( const rotsNative_t * );
	block = (uint8_t *)malloc( shorts + ( header->lumps[ROTSL_BLOCKS].count + header->lumps[ROTSL_SEQS].count
		+ header->lumps[ROTSL_NAMES].count ) * sizeof( uint16_t ) );
	if ( !block ) {
		Load_Fail( &load, "no memory" );
		return NULL;
	}
	load.data = (rotsData_t *)block;
	memset( load.data, 0, sizeof( *load.data ) );
	memcpy( block + head, file, size );
	load.data->header = (const rotsHeader_t *)( block + head );
	load.data->crc = header->crc;
	Load_Tables( load.data );
	load.data->natives = (const rotsNative_t **)( block + natives );
	load.data->missing = (uint16_t *)( block + shorts );
	load.data->incomplete = load.data->missing + load.data->num[ROTSL_BLOCKS];
	load.data->attackOf = load.data->incomplete + load.data->num[ROTSL_SEQS];
	if ( !Check_Records( &load ) || !Check_Code( &load ) || !Bind_Functions( &load ) ) {
		free( block );
		return NULL;
	}
	Mark_Incomplete( load.data );
	Load_Roles( load.data );
	return load.data;
}

void BG_RotsFree( rotsData_t *data ) {
	free( data );
}

/*
===========================================================================
LOOKUP
===========================================================================
*/

static int Plain_Char( const char **text ) {
	while ( **text == '(' || **text == ')' ) {
		( *text )++;
	}
	if ( !**text ) {
		return 0;
	}
	return tolower( (unsigned char)*( *text )++ );
}

// Names without regard to case and to brackets, as the compiler sorts them.
static int Plain_Compare( const char *a, const char *b ) {
	int	x, y;

	do {
		x = Plain_Char( &a );
		y = Plain_Char( &b );
	} while ( x && x == y );
	return x - y;
}

static int Search_Names( const rotsData_t *data, const uint32_t *names, int count, const char *text ) {
	int	low = 0, high = count - 1;

	while ( low <= high ) {
		const int	middle = ( low + high ) / 2;
		const int	order = Plain_Compare( ROTS_STRING( data, names[middle] ), text );

		if ( !order ) {
			return middle;
		}
		if ( order < 0 ) {
			low = middle + 1;
		} else {
			high = middle - 1;
		}
	}
	return -1;
}

int BG_RotsNameByText( const rotsData_t *data, const char *text ) {
	return Search_Names( data, data->names, data->num[ROTSL_NAMES], text );
}

int BG_RotsAttackByText( const rotsData_t *data, const char *text ) {
	return Search_Names( data, data->attacks, data->num[ROTSL_ATTACKS], text );
}

int BG_RotsClassByName( const rotsData_t *data, const char *name ) {
	int	i;

	for ( i = 0; i < data->num[ROTSL_CLASSES]; i++ ) {
		if ( !Plain_Compare( ROTS_STRING( data, data->classes[i].name ), name ) ) {
			return i;
		}
	}
	return -1;
}

int BG_RotsSlotByName( const rotsData_t *data, int cls, int name ) {
	uint16_t	slot;

	if ( cls < 0 || cls >= data->num[ROTSL_CLASSES] || !data->classes[cls].playable || name < 0 || name >= data->num[ROTSL_NAMES] ) {
		return -1;
	}
	slot = data->slotOf[data->classes[cls].slotLine * data->num[ROTSL_NAMES] + name];
	return slot == ROTS_NONE ? -1 : slot;
}

uint16_t BG_RotsRowByAttack( const rotsData_t *data, int cls, int attack ) {
	if ( cls < 0 || cls >= data->num[ROTSL_CLASSES] || !data->classes[cls].playable || attack < 0 || attack >= data->num[ROTSL_ATTACKS] ) {
		return ROTS_NONE;
	}
	return data->rowOf[data->classes[cls].slotLine * data->num[ROTSL_ATTACKS] + attack];
}

const rotsSlot_t *BG_RotsSlot( const rotsData_t *data, int cls, int slot ) {
	const rotsSlot_t	*found;

	if ( cls < 0 || cls >= data->num[ROTSL_CLASSES] || slot < 0 || slot >= data->classes[cls].numSlots ) {
		return NULL;
	}
	found = &data->slots[data->classes[cls].firstSlot + slot];
	return found->seq == ROTS_NONE ? NULL : found;
}

const rotsSeq_t *BG_RotsSeq( const rotsData_t *data, int cls, int slot ) {
	const rotsSlot_t	*found = BG_RotsSlot( data, cls, slot );

	return found ? &data->seqs[found->seq] : NULL;
}

const rotsClip_t *BG_RotsClip( const rotsData_t *data, int cls, int slot ) {
	const rotsSlot_t	*found = BG_RotsSlot( data, cls, slot );

	return found && found->clip != ROTS_NONE ? &data->clips[found->clip] : NULL;
}

static qboolean Flags_Have( const uint32_t flags[2], int flag ) {
	return (qboolean)( flags[flag >> 5] >> ( flag & 31 ) & 1 );
}

qboolean BG_RotsHasFlag( const rotsSim_t *sim, int flag ) {
	return Flags_Have( sim->flags, flag );
}

static qboolean Report_Block( const rotsData_t *data, uint16_t block, int *index, const char *name, rotsMissing_t *out ) {
	if ( block == ROTS_NONE || data->missing[block] == ROTS_NONE || ( *index )-- ) {
		return qfalse;
	}
	out->slot = ROTS_NONE;
	out->name = name;
	out->func = ROTS_STRING( data, data->funcs[data->missing[block]].name );
	out->address = data->funcs[data->missing[block]].address;
	out->kind = data->funcs[data->missing[block]].kind;
	return qtrue;
}

static qboolean Report_Class( const rotsData_t *data, int cls, int *index, rotsMissing_t *out ) {
	const rotsClass_t	*info = &data->classes[cls];
	int					i, j;

	out->cls = cls;
	for ( i = 0; i < info->numSlots; i++ ) {
		const rotsSlot_t	*slot = BG_RotsSlot( data, cls, i );

		if ( slot && data->incomplete[slot->seq] != ROTS_NONE && !( *index )-- ) {
			const rotsFunc_t	*func = &data->funcs[data->incomplete[slot->seq]];

			out->slot = i;
			out->name = ROTS_STRING( data, data->seqs[slot->seq].name );
			out->func = ROTS_STRING( data, func->name );
			out->address = func->address;
			out->kind = func->kind;
			return qtrue;
		}
	}
	for ( i = 0; i < info->numStates; i++ ) {
		const rotsState_t	*state = &data->states[info->firstState + i];

		for ( j = 0; j < ROTSS_COUNT; j++ ) {
			if ( Report_Block( data, state->part[j], index, ROTS_STRING( data, state->name ), out ) ) {
				return qtrue;
			}
		}
	}
	for ( i = 0; i < ROTSH_COUNT; i++ ) {
		if ( Report_Block( data, info->handlers[i], index, "handler", out ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

qboolean BG_RotsListIncomplete( const rotsData_t *data, int cls, int index, rotsMissing_t *out ) {
	int	i;

	for ( i = 0; i < data->num[ROTSL_CLASSES]; i++ ) {
		if ( data->classes[i].playable && ( cls < 0 || cls == i ) && Report_Class( data, i, &index, out ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

const char *BG_RotsSequenceName( const rotsData_t *data, int cls, int slot ) {
	const rotsSlot_t	*info = BG_RotsSlot( data, cls, slot );

	return info ? ROTS_STRING( data, data->seqs[info->seq].name ) : "-";
}

const char *BG_RotsLinkName( int kind ) {
	static const char *const	names[] = { "offer", "branch", "state", "next", "outside" };		// rotsLinkKind_t

	return kind >= 0 && kind < (int)ARRAY_LEN( names ) ? names[kind] : "-";
}

const char *BG_RotsButtonNames( uint32_t bits, char *out, int size ) {
	static const char *const	names[ROTSB_COUNT] = { "fast", "strong", "jump", "block", "grasp", "critical", "crouch", "stun", "throw", "ext2", "l3", "r3" };
	int							i;

	out[0] = 0;
	for ( i = 0; i < ROTSB_COUNT; i++ ) {
		if ( bits >> i & 1 ) {
			Q_strcat( out, size, va( "%s%s", out[0] ? " " : "", names[i] ) );
		}
	}
	return out[0] ? out : "-";
}

const char *BG_RotsWindowNames( const rotsData_t *data, uint32_t bits, char *out, int size ) {
	int	i;

	out[0] = 0;
	for ( i = 0; i < data->num[ROTSL_WINDOWS] && i < ROTS_MAX_WINDOWS; i++ ) {
		if ( bits >> i & 1 ) {
			Q_strcat( out, size, va( "%s%s", out[0] ? " " : "", ROTS_STRING( data, data->windows[i] ) ) );
		}
	}
	return out[0] ? out : "-";
}

/*
===========================================================================
BYTE CODE
===========================================================================
*/

static void Run_Begin( rotsRun_t *run, const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record ) {
	memset( run, 0, sizeof( *run ) );
	run->data = data;
	run->sim = sim;
	run->env = env;
	run->record = record;
	run->work = ROTS_MAX_WORK;
	run->pending = ROTS_NONE;
}

static void Run_Fail( rotsRun_t *run, const char *why ) {
	if ( !run->failed && run->env->print ) {
		const rotsSeq_t	*seq = BG_RotsSeq( run->data, run->sim->cls, run->sim->slot );

		run->env->print( run->env->user, va( "ROTS: %s in %s, code %u\n", why, seq ? ROTS_STRING( run->data, seq->name ) : "no sequence", run->site ) );
	}
	run->failed = 1;
}

static int32_t Cut( uint8_t type, int32_t value ) {
	switch ( type ) {
	case ROTST_U8:
		return (uint8_t)value;
	case ROTST_I8:
		return (int8_t)value;
	case ROTST_U16:
		return (uint16_t)value;
	case ROTST_I16:
		return (int16_t)value;
	default:
		return value;
	}
}

static int32_t Whole( float value ) {
	return value > -2147483648.0f && value < 2147483648.0f ? (int32_t)value : INT32_MIN;	// as cvttss2si does it
}

static int32_t Divide( int32_t x, int32_t y, qboolean rest ) {
	if ( !y ) {
		return 0;
	}
	return (int32_t)( rest ? (int64_t)x % y : (int64_t)x / y );
}

static rotsCell_t Partner_Var( const rotsRun_t *run, int var ) {
	rotsOther_t	partner;
	rotsCell_t	nothing;

	nothing.i = 0;
	return BG_RotsOther( run, run->sim->partner, &partner ) && partner.sim ? partner.sim->vars[var] : nothing;
}

static void Order_Add( rotsRun_t *run, uint16_t func, const rotsCell_t *args, int cells ) {
	rotsOrder_t	*order;

	if ( !run->record || run->silent ) {
		return;
	}
	if ( run->record->numOrders == ROTS_MAX_ORDERS || cells > (int)ARRAY_LEN( order->args ) ) {
		run->record->lost++;
		return;
	}
	order = &run->record->orders[run->record->numOrders++];
	order->func = func;
	order->cells = (uint8_t)cells;
	order->pass = (uint8_t)run->pass;
	order->frame = BG_RotsVarInt( run->data, run->sim, ROTSR_FRAME );
	memset( order->args, 0, sizeof( order->args ) );
	memcpy( order->args, args, cells * sizeof( *args ) );
}

void BG_RotsOrder( rotsRun_t *run, uint32_t address, const rotsCell_t *args, int cells ) {
	int	i;

	for ( i = 0; i < run->data->num[ROTSL_FUNCS]; i++ ) {
		if ( run->data->funcs[i].address == address ) {
			Order_Add( run, (uint16_t)i, args, cells );
			return;
		}
	}
	if ( run->record && !run->silent ) {
		run->record->lost++;
	}
}

static void Set_Partner_Var( rotsRun_t *run, int var, rotsCell_t value ) {
	rotsCell_t	args[2];

	args[0].i = var;
	args[1] = value;
	Order_Add( run, ROTS_ORDER_VAR, args, 2 );
}

// Calls that mark a charged or critical blow: the blade grows brighter, or the whole body rushes ahead.
static qboolean Shines( uint32_t address ) {
	return address == 0x3A8280 || address == 0x4007C0 || address == 0x401E60;
}

// A run that only shows (BG_RotsShowFrame): what is seen is told, what calculates works, everything else does nothing.
static void Show_Function( rotsRun_t *run, int number, const rotsCell_t *args, rotsCell_t *result ) {
	const rotsFunc_t	*func = &run->data->funcs[number];
	const rotsNative_t	*native = run->data->natives[number];

	if ( func->kind == ROTSK_PRESENTATION ) {
		run->env->shown( run->env->user, func, args, BG_RotsVarInt( run->data, run->sim, ROTSR_FRAME ) );
	} else if ( func->kind == ROTSK_HELPER && native && native->call ) {
		native->call( run, args, result );
	} else if ( func->address == 0x2BCE70 ) {		// StartStun: whoever stays in its sequence has found somebody
		result->i = 1;
	} else if ( func->address == 0x173DD0 || func->address == 0x38A140 ) {		// Branch, ToState
		run->leaves = 1;
		run->leavesTo = func->address == 0x173DD0 ? (uint16_t)args[0].i : ROTS_NONE;
	}
}

static void Call_Function( rotsRun_t *run, int number, const rotsCell_t *args, rotsCell_t *result ) {
	const rotsNative_t	*native = run->data->natives[number];

	memset( result, 0, 3 * sizeof( *result ) );
	if ( run->shows ) {
		Show_Function( run, number, args, result );
		return;
	}
	if ( run->data->funcs[number].kind == ROTSK_PRESENTATION && Shines( run->data->funcs[number].address ) ) {
		run->sim->shines = 1;
	}
	if ( !native || ( native->fresh && run->repeated ) ) {
		return;
	}
	if ( native->call ) {
		native->call( run, args, result );
	} else {
		Order_Add( run, (uint16_t)number, args, native->cells );
	}
}

static rotsCell_t Run_Block( rotsRun_t *run, int number, const rotsCell_t *args, int cells );

static rotsCell_t Run_Helper( rotsRun_t *run, int number, const rotsCell_t *args ) {
	const rotsHelper_t	*helper = &run->data->helpers[number];
	rotsCell_t			result;

	result.i = 0;
	if ( run->depth >= ROTS_MAX_DEPTH ) {
		Run_Fail( run, "helpers too deep" );
		return result;
	}
	run->depth++;
	result = Run_Block( run, helper->block, args, helper->cells );
	run->depth--;
	return result;
}

#define INT_OP( op, expression )	case op: top--; top[0].i = (int32_t)( expression ); break
#define FLOAT_OP( op, expression )	case op: top--; top[0].f = ( expression ); break
#define TEST_OP( op, member, sign )	case op: top--; top[0].i = top[0].member sign top[1].member; break

// Runs one block to its end. The loader has checked every index and the depth of the stack.
static rotsCell_t Run_Block( rotsRun_t *run, int number, const rotsCell_t *args, int cells ) {
	const rotsData_t	*data = run->data;
	const rotsBlock_t	*block = &data->blocks[number];
	const uint32_t		*code = &data->code[block->first];
	rotsCell_t			stack[ROTS_MAX_STACK + 4], temps[ROTS_MAX_TEMPS];
	rotsCell_t			*top = stack;		// the highest filled cell; stack[0] is never used
	int					at = 0;

	memset( temps, 0, sizeof( temps[0] ) * block->temps );
	stack[0].i = 0;
	if ( data->missing[number] != ROTS_NONE ) {
		return stack[0];
	}
	while ( !run->failed ) {
		const uint32_t	word = code[at];
		const uint32_t	b = ROP_B( word );

		run->site = block->first + at++;
		if ( --run->work < 0 ) {
			Run_Fail( run, "endless code" );
			break;
		}
		switch ( ROP_CODE( word ) ) {
		case ROP_END:
			return *top;
		case ROP_INT:
			( ++top )->i = ROP_B_SIGNED( word );
			break;
		case ROP_WORD:
			*++top = data->words[b];
			break;
		case ROP_VAR:
			*++top = ROP_A( word ) ? Partner_Var( run, (int)b ) : run->sim->vars[b];
			break;
		case ROP_SET_VAR:
			top->i = Cut( data->vars[b].type, top->i );
			if ( ROP_A( word ) ) {
				Set_Partner_Var( run, (int)b, *top );
			} else {
				run->sim->vars[b] = *top;
			}
			top--;
			break;
		case ROP_TEMP:
			*++top = temps[b];
			break;
		case ROP_SET_TEMP:
			temps[b] = *top--;
			break;
		case ROP_ARG:
			( ++top )->i = (int)b < cells ? args[b].i : 0;
			break;
		case ROP_PARAM:
			( ++top )->i = (int)b < run->numParams ? run->params[b].i : 0;
			break;
		case ROP_POP:
			top -= b;
			break;
		case ROP_JUMP:
			at += ROP_B_SIGNED( word );
			break;
		case ROP_JUMP_ZERO:
			if ( !( top-- )->i ) {
				at += ROP_B_SIGNED( word );
			}
			break;
		case ROP_JUMP_SET:
			if ( ( top-- )->i ) {
				at += ROP_B_SIGNED( word );
			}
			break;
		case ROP_CALL: {
			rotsCell_t	result[3];

			top -= ROP_A( word );
			Call_Function( run, (int)b, top + 1, result );
			memcpy( top + 1, result, data->funcs[b].ret * sizeof( *result ) );
			top += data->funcs[b].ret;
			break;
		}
		case ROP_HELPER: {
			rotsCell_t	result;

			top -= ROP_A( word );
			result = Run_Helper( run, (int)b, top + 1 );
			if ( data->helpers[b].ret ) {
				*++top = result;
			}
			break;
		}
		INT_OP( ROP_ADD, top[0].u + top[1].u );
		INT_OP( ROP_SUB, top[0].u - top[1].u );
		INT_OP( ROP_MUL, top[0].u * top[1].u );
		INT_OP( ROP_DIV, Divide( top[0].i, top[1].i, qfalse ) );
		INT_OP( ROP_MOD, Divide( top[0].i, top[1].i, qtrue ) );
		INT_OP( ROP_AND, top[0].u & top[1].u );
		INT_OP( ROP_OR, top[0].u | top[1].u );
		INT_OP( ROP_XOR, top[0].u ^ top[1].u );
		INT_OP( ROP_SHL, top[0].u << ( top[1].u & 31 ) );
		INT_OP( ROP_SHR, top[0].i >> ( top[1].u & 31 ) );
		INT_OP( ROP_SHR_U, top[0].u >> ( top[1].u & 31 ) );
		case ROP_NEG:
			top->u = 0u - top->u;
			break;
		case ROP_BIT_NOT:
			top->u = ~top->u;
			break;
		case ROP_NOT:
			top->i = !top->i;
			break;
		TEST_OP( ROP_EQ, i, == );
		TEST_OP( ROP_NE, i, != );
		TEST_OP( ROP_LT, i, < );
		TEST_OP( ROP_LE, i, <= );
		TEST_OP( ROP_GT, i, > );
		TEST_OP( ROP_GE, i, >= );
		TEST_OP( ROP_LT_U, u, < );
		TEST_OP( ROP_LE_U, u, <= );
		TEST_OP( ROP_GT_U, u, > );
		TEST_OP( ROP_GE_U, u, >= );
		FLOAT_OP( ROP_ADD_F, top[0].f + top[1].f );
		FLOAT_OP( ROP_SUB_F, top[0].f - top[1].f );
		FLOAT_OP( ROP_MUL_F, top[0].f * top[1].f );
		FLOAT_OP( ROP_DIV_F, top[1].f != 0.0f ? top[0].f / top[1].f : 0.0f );
		case ROP_NEG_F:
			top->f = -top->f;
			break;
		case ROP_ABS_F:
			top->f = fabsf( top->f );
			break;
		TEST_OP( ROP_EQ_F, f, == );
		TEST_OP( ROP_NE_F, f, != );
		TEST_OP( ROP_LT_F, f, < );
		TEST_OP( ROP_LE_F, f, <= );
		TEST_OP( ROP_GT_F, f, > );
		TEST_OP( ROP_GE_F, f, >= );
		case ROP_TO_FLOAT:
			top->f = (float)top->i;
			break;
		case ROP_TO_INT:
			top->i = Whole( top->f );
			break;
		default:
			Run_Fail( run, "unknown code" );
			break;
		}
	}
	stack[0].i = 0;
	return stack[0];
}

// A block that nothing is put into. qfalse = there is none, or it gave 0.
static qboolean Run_Pass( rotsRun_t *run, uint16_t block, int pass ) {
	const int	before = run->pass, work = run->work;
	rotsCell_t	result;

	if ( block == ROTS_NONE ) {
		return qfalse;
	}
	run->pass = pass;
	run->work = ROTS_MAX_WORK;
	result = Run_Block( run, block, NULL, 0 );
	run->pass = before;
	run->work = work;
	run->failed = 0;			// only this pass is broken
	return (qboolean)( result.i != 0 );
}

/*
===========================================================================
VARIABLES, RANDOM NUMBERS, THE OTHERS
===========================================================================
*/

rotsCell_t *BG_RotsVarAt( const rotsData_t *data, rotsSim_t *sim, int offset ) {
	int	i;

	for ( i = 0; i < data->num[ROTSL_VARS]; i++ ) {
		if ( data->vars[i].offset == offset ) {
			return &sim->vars[i];
		}
	}
	return NULL;
}

static rotsCell_t *Var_Of_Role( const rotsData_t *data, const rotsSim_t *sim, rotsRole_t role ) {
	return data->role[role] == ROTS_NONE ? NULL : (rotsCell_t *)&sim->vars[data->role[role]];
}

float BG_RotsVarFloat( const rotsData_t *data, const rotsSim_t *sim, rotsRole_t role ) {
	const rotsCell_t	*var = Var_Of_Role( data, sim, role );

	return var ? var->f : 0.0f;
}

int BG_RotsVarInt( const rotsData_t *data, const rotsSim_t *sim, rotsRole_t role ) {
	const rotsCell_t	*var = Var_Of_Role( data, sim, role );

	return var ? var->i : 0;
}

void BG_RotsSetVarFloat( const rotsData_t *data, rotsSim_t *sim, rotsRole_t role, float value ) {
	rotsCell_t	*var = Var_Of_Role( data, sim, role );

	if ( var ) {
		var->f = value;
	}
}

void BG_RotsSetVarInt( const rotsData_t *data, rotsSim_t *sim, rotsRole_t role, int value ) {
	rotsCell_t	*var = Var_Of_Role( data, sim, role );

	if ( var ) {
		var->i = Cut( data->vars[data->role[role]].type, value );
	}
}

// 0x176BB0. The client has to come to the same number as the server, so tick, entity and place in the code give it.
int BG_RotsRandom( rotsRun_t *run, int low, int high ) {
	uint32_t	number;

	if ( run->env->random ) {
		number = (uint32_t)run->env->random( run->env->user, run->sim->tick, run->sim->entity, run->site );
	} else {
		number = (uint32_t)run->sim->tick * 0x9E3779B1u ^ run->sim->entity * 0x85EBCA77u ^ run->site * 0xC2B2AE3Du;
		number = ( number ^ number >> 15 ) * 0x2C1B3C6Du;
		number = ( number ^ number >> 12 ) * 0x297A2D39u;
		number ^= number >> 15;
	}
	low += (int)( ( number & 0x7FFF ) * ( 1.0f / 32768.0f ) * ( high - low + 1 ) );
	return low > high ? high : low;
}

qboolean BG_RotsOther( const rotsRun_t *run, int entity, rotsOther_t *other ) {
	return entity >= 0 && run->env->other ? run->env->other( run->env->user, entity, other ) : qfalse;
}

qboolean BG_RotsSelf( const rotsRun_t *run, rotsOther_t *self ) {
	return BG_RotsOther( run, run->sim->entity, self );
}

float BG_RotsAngle( float degrees ) {
	degrees = fmodf( degrees, 360.0f );
	if ( degrees > 180.0f ) {
		return degrees - 360.0f;
	}
	return degrees <= -180.0f ? degrees + 360.0f : degrees;
}

static float Bearing( const vec3_t from, const vec3_t to ) {
	return RAD2DEG( atan2f( to[1] - from[1], to[0] - from[0] ) );
}

static float Flat_Distance( const vec3_t a, const vec3_t b ) {
	const float	x = b[0] - a[0], y = b[1] - a[1];

	return sqrtf( x * x + y * y );
}

/*
===========================================================================
INPUT
===========================================================================
*/

static void Input_Tick( rotsSim_t *sim, const rotsPad_t *pad ) {
	rotsTracker_t	*input = &sim->input;
	int				i;

	sim->cameraYaw = pad->cameraYaw;
	if ( pad->empty ) {
		memset( input, 0, sizeof( *input ) );
		input->sinceCircle = 255;
		return;
	}
	input->at = ( input->at + 1 ) % ROTS_PAD_TICKS;
	input->down[input->at] = pad->down | pad->pressed;
	input->went[input->at] = pad->pressed;
	for ( i = 0; i < 2; i++ ) {
		input->stick[input->at][i] = (int8_t)floorf( Com_Clamp( -1.0f, 1.0f, pad->stick[i] ) * ROTS_STICK_ONE + 0.5f );
	}
	input->way[input->at] = (uint16_t)BG_RotsPackYaw( pad->cameraYaw + RAD2DEG( atan2f( pad->stick[1], pad->stick[0] ) ) );
	input->sinceCircle = pad->circled ? 0 : input->sinceCircle < 255 ? input->sinceCircle + 1 : 255;
	for ( i = 0; i < ROTSB_COUNT; i++ ) {
		if ( pad->pressed >> i & 1 ) {
			input->held[i] = 1;				// it may have been up for a moment
			input->up[i] = 0;
		} else if ( pad->down >> i & 1 ) {
			input->held[i] += input->held[i] < 0xFFFF;
			input->went[input->at] |= ( input->held[i] == 1 ) << i;
			input->up[i] = 0;
		} else {
			input->held[i] = 0;
			input->up[i] += input->up[i] < 0xFFFF;
		}
	}
}

/*
===========================================================================
CLIPS
===========================================================================
*/

static rotsRoot_t Root_At( const rotsData_t *data, const rotsClip_t *clip, float frame ) {
	static const rotsRoot_t	still = { 0.0f, 0.0f, 0.0f };
	const rotsRoot_t		*root;
	rotsRoot_t				out;
	int						whole;

	if ( clip->firstRoot == 0xFFFFFFFFu ) {
		return still;
	}
	root = &data->root[clip->firstRoot];
	if ( frame <= 0.0f ) {
		return root[0];
	}
	whole = (int)frame;
	if ( whole >= clip->ticks - 1 ) {
		return root[clip->ticks - 1];
	}
	frame -= (float)whole;
	root += whole;
	out.x = root[0].x + ( root[1].x - root[0].x ) * frame;
	out.y = root[0].y + ( root[1].y - root[0].y ) * frame;
	out.yaw = root[0].yaw + ( root[1].yaw - root[0].yaw ) * frame;
	return out;
}

static void Turned( float x, float y, float yaw, float *outX, float *outY ) {
	const float	angle = DEG2RAD( yaw ), s = sinf( angle ), c = cosf( angle );

	*outX = x * c - y * s;
	*outY = x * s + y * c;
}

void BG_RotsRootDelta( const rotsData_t *data, int clip, float from, float to, vec3_t delta, float *yaw ) {
	const rotsRoot_t	a = Root_At( data, &data->clips[clip], from );
	const rotsRoot_t	b = Root_At( data, &data->clips[clip], to );

	Turned( b.x - a.x, b.y - a.y, -a.yaw, &delta[0], &delta[1] );
	delta[2] = 0.0f;
	*yaw = b.yaw - a.yaw;
}

qboolean BG_RotsTrackAt( const rotsData_t *data, int clip, rotsTrackKind_t kind, int index, float frame, vec3_t a, vec3_t b, float *radius ) {
	const rotsClip_t	*info = &data->clips[clip];
	int					i, j;

	for ( i = 0; i < info->numTracks; i++ ) {
		const rotsTrack_t	*track = &data->tracks[info->firstTrack + i];
		const int			width = Track_Width( kind );
		const int16_t		*now, *next;
		float				numbers[6], part;
		int					at;

		if ( track->kind != kind || track->index != index || frame < track->from || !track->count
			|| frame > track->from + track->count ) {
			continue;
		}
		at = (int)frame - track->from;
		if ( at >= track->count ) {
			at = track->count - 1;
		}
		part = frame - ( track->from + at );
		now = &data->samples[track->first + at * width];
		next = at + 1 < track->count ? now + width : now;
		memset( numbers, 0, sizeof( numbers ) );
		for ( j = 0; j < width; j++ ) {
			const int	way = kind == ROTSTRACK_PARTNER && j == 3 ? (int16_t)( next[j] - now[j] ) : next[j] - now[j];

			numbers[j] = now[j] + way * part;
		}
		VectorScale( numbers, 1.0f / ROTS_POINT, a );
		if ( kind == ROTSTRACK_PARTNER ) {
			VectorSet( b, numbers[3] * ( 360.0f / 65536.0f ), 0.0f, 0.0f );
		} else {
			VectorScale( numbers + 3, 1.0f / ROTS_POINT, b );
		}
		*radius = track->radius;
		return qtrue;
	}
	return qfalse;
}

static float Hips_Height( const rotsData_t *data, const rotsSim_t *sim ) {
	const rotsSlot_t	*slot = BG_RotsSlot( data, sim->cls, sim->slot );
	vec3_t				height, unused;
	float				radius;

	if ( !slot || slot->clip >= data->num[ROTSL_CLIPS] ) {
		return 0.0f;
	}
	if ( !slot->hips && BG_RotsTrackAt( data, slot->clip, ROTSTRACK_HIPS, 0, Q_max( sim->frame, 0.0f ), height, unused, &radius ) ) {
		return height[0];
	}
	return slot->hips / ROTS_POINT;
}

// How big he is: the size of his class in the original, or that in which this model is drawn, which has the first in it.
float BG_RotsSize( const rotsData_t *data, const rotsSim_t *sim ) {
	return sim->size ? sim->size * 0.01f : data->classes[sim->cls].scale;
}

/*
==================
BG_RotsPairPlace

0x15E890, "Grapple Defend": the clip of the victim has a track of its own that says where the attacker is, seen from him.
The recordings follow it to a tenth of a unit, from the first tick of the pair on.
==================
*/
qboolean BG_RotsPairPlace( const rotsData_t *data, const rotsSim_t *victim, const rotsOther_t *leader, vec3_t floor, float *yaw ) {
	const rotsClip_t	*clip = BG_RotsClip( data, victim->cls, victim->slot );
	const float			scale = BG_RotsSize( data, victim ) * ROTS_UNIT;
	vec3_t				at, turn;
	float				radius, angle;

	if ( victim->partner < 0 || victim->leads || !leader->sim || leader->sim->partner != victim->entity || !clip
		|| !BG_RotsTrackAt( data, (int)( clip - data->clips ), ROTSTRACK_PARTNER, 0, Q_max( victim->frame, 0.0f ), at, turn, &radius ) ) {
		return qfalse;
	}
	*yaw = BG_RotsAngle( leader->sim->yaw - turn[0] );
	angle = DEG2RAD( *yaw );
	floor[0] = leader->origin[0] - ( at[0] * cosf( angle ) - at[1] * sinf( angle ) ) * scale;
	floor[1] = leader->origin[1] - ( at[0] * sinf( angle ) + at[1] * cosf( angle ) ) * scale;
	floor[2] = leader->origin[2] - at[2] * scale;
	return qtrue;
}

/*
==================
BG_RotsKeepApart

Measured in recordings of the original: nobody moves anybody else. Who runs into the other one stops there and slides along
him. Two who stand in each other, as at the end of a paired move, stay so until one of them moves; then each goes back by
himself while they are deeper than a unit.
==================
*/
#define APART_SPEED		( 50.0f * ROTS_UNIT )	// a second
#define APART_DEPTH		ROTS_UNIT				// 0.98 units stay, 1.43 do not
#define APART_GAP		( 0.01f * ROTS_UNIT )

qboolean BG_RotsKeepApart( vec3_t way, const vec3_t from, const vec3_t other, float space, float seconds, qboolean otherMoves ) {
	const float	length = sqrtf( way[0] * way[0] + way[1] * way[1] );
	vec3_t		away;
	float		distance, ahead, along, reach, free;

	VectorSubtract( from, other, away );
	away[2] = 0.0f;
	distance = VectorNormalize( away );
	ahead = -DotProduct( way, away );
	if ( distance < space ) {
		if ( length <= APART_GAP && !otherMoves ) {
			return qtrue;
		}
		if ( ahead > 0.0f ) {		// never deeper: two who move in one frame each see the other where he was, and a lunge is faster than the way back
			VectorMA( way, ahead, away, way );
		}
		if ( space - distance > APART_DEPTH ) {
			VectorMA( way, APART_SPEED * seconds, away, way );
		}
		return qtrue;
	}
	if ( ahead <= 0.0f ) {
		return qfalse;
	}
	along = distance * ahead / length;		// to the point of his way that is nearest to the other one
	reach = ( space + APART_GAP ) * ( space + APART_GAP ) - ( distance * distance - along * along );
	free = reach > 0.0f ? Q_max( along - sqrtf( reach ), 0.0f ) / length : 1.0f;
	if ( free >= 1.0f ) {
		return qfalse;
	}
	VectorMA( from, free, way, away );
	VectorSubtract( away, other, away );
	away[2] = 0.0f;
	VectorNormalize( away );
	VectorMA( way, -( 1.0f - free ) * DotProduct( way, away ), away, way );
	return qtrue;
}

/*
===========================================================================
THE PLAY LIST

A sequence plays a list of steps, each a piece of its clip. The rules here are those of the original's player to the
last fraction, because links, windows and blows hang on whole frames: 0x49C5B0 a range, 0x49C800 a frame that is held,
0x49C250 two frames mixed, 0x49CA90 from step to step, 0x49CBF0 the frames that are asked.
===========================================================================
*/

typedef struct rotsStride_s {	// one step, worked out for the clip
	int			kind;
	int			first, last;
	int			next;			// first frame of the step after it, -1 = this is the last one
	int			way;			// 1 or -1
	int			total;			// frames between first and last
	float		ticks;			// of a repeat or tween
	float		rate;			// frames for each unit of time
	float		back;			// time for each frame that is left over
} rotsStride_t;

typedef struct rotsPlayer_s {
	rotsRun_t			*run;
	const rotsSeq_t		*seq;
	const rotsClip_t	*clip;
	int					clipIndex;
	int					last;			// highest frame of the list
	qboolean			looped;
	qboolean			moved;			// the clip has run in this tick
	qboolean			again;			// a held frame counts as a new one
	int					numFrames;		// that have to be asked
	int16_t				frames[MAX_FRAMES];
	int16_t				steps[MAX_FRAMES];
	float				way[2];			// root motion of this tick, axes of the body at its beginning
	float				turn;
} rotsPlayer_t;

// qfalse = nothing plays
static qboolean Player_Begin( rotsPlayer_t *player, rotsRun_t *run ) {
	const rotsSim_t	*sim = run->sim;

	memset( player, 0, sizeof( *player ) );
	player->run = run;
	player->seq = BG_RotsSeq( run->data, sim->cls, sim->slot );
	player->clip = BG_RotsClip( run->data, sim->cls, sim->slot );
	if ( !player->seq || !player->clip ) {
		return qfalse;
	}
	player->clipIndex = (int)( player->clip - run->data->clips );
	player->looped = Flags_Have( player->seq->flags, ROTSQ_LOOPED );
	player->last = player->clip->ticks - ( player->looped ? 2 : 1 );
	if ( player->last < 0 ) {
		player->last = 0;
	}
	return qtrue;
}

static const rotsStep_t *Step_Of( const rotsPlayer_t *player, int number ) {
	return &player->run->data->steps[player->seq->firstStep + number];
}

// Steps whose text ends below 0 only have code for the wait. -1 = there is none behind this one
static int Next_Step( const rotsPlayer_t *player, int number ) {
	for ( number++; number < player->seq->numSteps; number++ ) {
		if ( Step_Of( player, number )->last >= 0 ) {
			return number;
		}
	}
	return -1;
}

static int Frame_Of( const rotsPlayer_t *player, int frame ) {
	if ( frame >= ROTS_BEFORE_LAST( 255 ) ) {
		frame = player->last - ( ROTS_LAST - frame );
	}
	return frame < 0 ? 0 : frame > player->last ? player->last : frame;
}

static void Step_Ends( const rotsPlayer_t *player, const rotsStep_t *step, int *first, int *last ) {
	*first = Frame_Of( player, step->first );
	*last = Frame_Of( player, step->last );
	if ( player->looped && step->first == ROTS_LAST && !step->last && player->clip->ticks > 1 ) {
		*first = player->clip->ticks - 1;		// 0x1F45B0: a loop that runs backwards
		*last = 1;
	}
}

// 0x1F4660: the ticks of all steps at speed 1
static int Play_Ticks( const rotsPlayer_t *player ) {
	int	ticks = 0, i;

	for ( i = Next_Step( player, -1 ); i >= 0; i = Next_Step( player, i ) ) {
		const rotsStep_t	*step = Step_Of( player, i );
		int					first, last;

		Step_Ends( player, step, &first, &last );
		ticks += step->kind == ROTSSTEP_TWEEN ? step->ticks : ( abs( last - first ) + 1 ) * ( step->kind == ROTSSTEP_REPEAT ? step->ticks : 1 );
	}
	return ticks;
}

static void Stride_Of( const rotsPlayer_t *player, int number, rotsStride_t *stride ) {
	const rotsStep_t	*step = Step_Of( player, number );
	const int			next = Next_Step( player, number ), whole = player->run->sim->varLength;
	int					end;

	Step_Ends( player, step, &stride->first, &stride->last );
	stride->next = -1;
	if ( next >= 0 ) {
		Step_Ends( player, Step_Of( player, next ), &stride->next, &end );
	}
	stride->kind = step->kind;
	stride->ticks = step->ticks ? step->ticks : 1.0f;
	stride->way = stride->last > stride->first || ( stride->last == stride->first && stride->first <= stride->next ) ? 1 : -1;
	stride->total = abs( stride->last - stride->first );
	stride->rate = stride->back = 1.0f;
	if ( step->kind == ROTSSTEP_VAR && whole ) {
		const float	ticks = (float)Q_max( stride->total + 1 + whole - Play_Ticks( player ), 1 );

		stride->rate = stride->total / ticks + 0.0001f;
		stride->back = stride->total ? ticks / stride->total : 1.0f;
	} else if ( step->kind == ROTSSTEP_REPEAT ) {
		stride->rate = 1.0f / stride->ticks + LEAST;
		stride->back = stride->ticks;
	}
}

static void Ask_Frame( rotsPlayer_t *player, int frame ) {
	if ( player->numFrames < MAX_FRAMES ) {
		player->frames[player->numFrames] = (int16_t)frame;
		player->steps[player->numFrames++] = player->run->sim->step;
	}
}

static void Add_Way( rotsPlayer_t *player, float from, float to ) {
	vec3_t	delta;
	float	yaw, x, y;

	BG_RotsRootDelta( player->run->data, player->clipIndex, from, to, delta, &yaw );
	Turned( delta[0], delta[1], player->turn, &x, &y );
	player->way[0] += x;
	player->way[1] += y;
	player->turn += yaw;
}

// Whole frames are counted from the first frame of the step.
static int Whole_Frame( const rotsStride_t *stride, float cursor ) {
	return stride->first + stride->way * (int)( ( cursor - stride->first ) * stride->way );
}

// The original takes root motion from the frame that was reached plus the part that is over (0x49D0A6), also where a list runs
// backwards and the part leads to the frame before. In sum that is the same way, but who walks with the guard up goes the length of
// every single tick (0x162750): with the stick half pushed he gets farther to the right and back than his clip.
static float Root_Frame( const rotsStride_t *stride, float cursor ) {
	const int	whole = Whole_Frame( stride, cursor );

	return whole + fabsf( cursor - whole );
}

// Between the last frame of a step and the next step the clip only moves on if the frames are neighbours; after the last step it does.
static void Add_Way_Across( rotsPlayer_t *player, const rotsStride_t *stride, float from, float to ) {
	if ( stride->next == stride->last + stride->way || stride->next < 0 ) {
		Add_Way( player, stride->last + from, to < 1.0f ? stride->last + to : (float)( stride->last + stride->way ) );
	}
}

// These four give the time that is left over, 0 = the step goes on.

static float Run_Phase( rotsPlayer_t *player, const rotsStride_t *stride, float time ) {
	rotsSim_t	*sim = player->run->sim;
	const float	before = sim->phase;

	sim->phase += time;
	if ( sim->phase > 1.0f ) {
		Add_Way_Across( player, stride, before, 1.0f );
		return sim->phase - 1.0f;
	}
	Add_Way_Across( player, stride, before, sim->phase );
	Ask_Frame( player, (int)sim->cursor );
	return 0.0f;
}

static float Run_Range( rotsPlayer_t *player, const rotsStride_t *stride, float time ) {
	rotsSim_t	*sim = player->run->sim;
	const float	before = sim->cursor;
	int			frame = Whole_Frame( stride, before );
	float		over;

	sim->cursor += time * stride->rate * stride->way;
	over = ( sim->cursor - stride->first ) * stride->way - stride->total;
	if ( over <= 0.0f ) {
		const int	now = Whole_Frame( stride, sim->cursor );

		for ( ; ( now - frame ) * stride->way > 0; frame += stride->way ) {
			Ask_Frame( player, frame );
		}
		Ask_Frame( player, now );		// also if the speed is negative and the clip runs back, 0x49C7D1
		Add_Way( player, Root_Frame( stride, before ), Root_Frame( stride, sim->cursor ) );
		return 0.0f;
	}
	for ( ; ( stride->last - frame ) * stride->way > 0; frame += stride->way ) {
		Ask_Frame( player, frame );
	}
	Add_Way( player, Root_Frame( stride, before ), (float)stride->last );
	sim->cursor = (float)stride->last;
	if ( over >= 1.0f ) {
		if ( !stride->total && !sim->lastRan ) {
			Ask_Frame( player, stride->first );
		}
		Add_Way_Across( player, stride, 0.0f, 1.0f );
		over -= 1.0f;
		over = over >= 1.0f ? 0.0f : over * stride->back;
		return over > 0.0f ? over : LEAST;
	}
	Ask_Frame( player, stride->last );
	Add_Way_Across( player, stride, 0.0f, over );
	sim->lastRan = 1;
	sim->inPhase = 1;
	sim->phase = over;
	return 0.0f;
}

static float Run_Held( rotsPlayer_t *player, const rotsStride_t *stride, float time ) {
	rotsSim_t	*sim = player->run->sim;

	if ( !sim->inPhase ) {
		return Run_Range( player, stride, time );
	}
	sim->hold += time * stride->rate;
	if ( sim->hold >= 1.0f / stride->ticks ) {
		sim->hold -= 1.0f / stride->ticks;
		player->again = qtrue;
	}
	return Run_Phase( player, stride, time * stride->rate );
}

static float Run_Tween( rotsPlayer_t *player, const rotsStride_t *stride, float time ) {
	rotsSim_t	*sim = player->run->sim;
	const float	way = (float)( stride->last - stride->first ), before = sim->phase;

	if ( sim->inPhase ) {
		return Run_Phase( player, stride, time );
	}
	sim->phase += time / stride->ticks;
	Add_Way( player, stride->first + way * before, stride->first + way * ( sim->phase < 1.0f ? sim->phase : 1.0f ) );
	if ( sim->phase > 1.0f ) {
		sim->phase = ( sim->phase - 1.0f ) * stride->ticks;
		if ( sim->phase > 1.0f ) {
			return sim->phase - 1.0f;
		}
		sim->inPhase = 1;
	}
	Ask_Frame( player, (int)sim->cursor );
	return 0.0f;
}

static float Run_Step( rotsPlayer_t *player, float time ) {
	rotsStride_t	stride;

	Stride_Of( player, player->run->sim->step, &stride );
	if ( stride.kind == ROTSSTEP_TWEEN ) {
		return Run_Tween( player, &stride, time );
	}
	if ( stride.kind == ROTSSTEP_REPEAT ) {
		return Run_Held( player, &stride, time );
	}
	return player->run->sim->inPhase ? Run_Phase( player, &stride, time ) : Run_Range( player, &stride, time );
}

static void Enter_Step( rotsPlayer_t *player, int number ) {
	rotsSim_t	*sim = player->run->sim;
	int			last, first;

	Step_Ends( player, Step_Of( player, number ), &first, &last );
	sim->step = (int16_t)number;
	sim->cursor = (float)first;
	sim->inPhase = sim->lastRan = 0;
	sim->phase = sim->hold = 0.0f;
	sim->lastFrame = ROTS_NO_FRAME;
}

// Time that is left when the whole list is over, else 0.
static float Run_List( rotsPlayer_t *player, float time ) {
	time = Run_Step( player, time );
	while ( time > 0.0f ) {
		const int	next = Next_Step( player, player->run->sim->step );

		if ( next < 0 ) {
			return time;
		}
		Enter_Step( player, next );
		time = Run_Step( player, time );
	}
	return 0.0f;
}

// Asks the code of the frames that the list has passed. qtrue = something else plays now.
static qboolean Ask_Frames( rotsPlayer_t *player ) {
	rotsRun_t		*run = player->run;
	rotsSim_t		*sim = run->sim;
	const uint16_t	starts = sim->starts;
	int				i;

	for ( i = 0; i < player->numFrames; i++ ) {
		const int	frame = player->frames[i], step = player->steps[i];

		BG_RotsSetVarInt( run->data, sim, ROTSR_FRAME, frame );
		if ( frame == sim->lastFrame && i < player->numFrames - 1 ) {
			continue;
		}
		run->repeated = frame == sim->lastFrame && !player->again;
		Run_Pass( run, player->seq->pass[ROTSP_FRAMES], ROTSP_FRAMES );
		if ( sim->starts == starts ) {
			Run_Pass( run, Step_Of( player, step )->block, ROTSP_COUNT + step );
		}
		run->repeated = 0;
		if ( sim->starts != starts ) {
			return qtrue;
		}
		sim->lastFrame = (int16_t)frame;
	}
	player->numFrames = 0;
	return qfalse;
}

// What is seen: between two frames of a step, or between its last frame and the next step.
static float Seen_Frame( const rotsPlayer_t *player ) {
	const rotsSim_t	*sim = player->run->sim;
	rotsStride_t	stride;

	Stride_Of( player, sim->step, &stride );
	if ( !sim->inPhase ) {
		return stride.kind == ROTSSTEP_TWEEN ? stride.first + ( stride.last - stride.first ) * sim->phase : sim->cursor;
	}
	if ( abs( stride.next - stride.last ) == 1 && stride.next >= 0 ) {
		return stride.last + ( stride.next - stride.last ) * sim->phase;
	}
	if ( stride.next < 0 ) {
		return stride.way > 0 && ( player->looped || stride.last < player->clip->ticks - 1 ) ? stride.last + sim->phase : (float)stride.last;
	}
	return (float)( sim->phase < 0.5f ? stride.last : stride.next );
}

// 0x49D0E0: the step and the place a sequence starts at.
static void Seek_Frame( rotsPlayer_t *player, int start ) {
	const int	firstStep = Next_Step( player, -1 );
	int			first, last, end, begin, number, lastStep = firstStep;

	if ( firstStep < 0 ) {
		return;
	}
	for ( number = firstStep; number >= 0; number = Next_Step( player, number ) ) {
		lastStep = number;
	}
	Step_Ends( player, Step_Of( player, firstStep ), &first, &last );
	Step_Ends( player, Step_Of( player, lastStep ), &begin, &end );
	if ( start == ROTS_BY_DEFAULT ) {
		start = first;
	} else if ( start < 0 ) {
		start = first < end ? 0 : player->clip->ticks + start;
	}
	for ( number = firstStep; number >= 0; number = Next_Step( player, number ) ) {
		int	a, b;

		Step_Ends( player, Step_Of( player, number ), &a, &b );
		if ( ( start - a ) * ( start - b ) <= 0 ) {
			Enter_Step( player, number );
			player->run->sim->cursor = (float)start;
			return;
		}
	}
	Enter_Step( player, firstStep );
	if ( abs( start - last ) < abs( start - first ) ) {
		player->run->sim->cursor = (float)last;
	}
}

/*
===========================================================================
A SEQUENCE STARTS
===========================================================================
*/

uint16_t BG_RotsSubstitute( rotsRun_t *run, uint16_t slot ) {
	const rotsClass_t	*cls = &run->data->classes[run->sim->cls];
	int					i;

	for ( i = cls->numSubs - 1; i >= 0; i-- ) {
		const rotsSub_t	*sub = &run->data->subs[cls->firstSub + i];

		if ( sub->from == slot && ( sub->condition == ROTS_NONE || Run_Pass( run, sub->condition, ROTSP_LEAVE ) ) ) {
			return sub->to;
		}
	}
	return slot;
}

static qboolean Can_Start( const rotsData_t *data, int cls, uint16_t slot ) {
	const rotsSlot_t	*found = BG_RotsSlot( data, cls, slot );

	return (qboolean)( found && found->clip != ROTS_NONE && data->incomplete[found->seq] == ROTS_NONE );
}

// The mean way of the running clip in a tick. The original does not ask here whether its step runs backwards: who ends such a clip
// slides against his way for a moment.
static void Mean_Way( rotsRun_t *run, float way[2] ) {
	rotsPlayer_t	player;

	way[0] = way[1] = 0.0f;
	if ( Player_Begin( &player, run ) && player.seq->numSteps && player.clip->firstRoot != 0xFFFFFFFFu ) {
		const rotsRoot_t	*root = &run->data->root[player.clip->firstRoot];
		const int			ticks = player.clip->ticks;

		way[0] = ( root[ticks - 1].x - root[0].x ) / ticks;
		way[1] = ( root[ticks - 1].y - root[0].y ) / ticks;
	}
}

// The way of the clip that is left, for the time the new one waits (0x80270).
static void Remember_Way( rotsRun_t *run ) {
	rotsSim_t	*sim = run->sim;
	const float	part = sim->clipTicks < RAMP_TICKS ? sim->clipTicks / (float)RAMP_TICKS : 1.0f;

	Mean_Way( run, sim->rootBefore );
	sim->rootBefore[0] *= part;
	sim->rootBefore[1] *= part;
	sim->clipTicks = 0;
}

// 0x1599E0, 0x267850: what a sequence has switched goes back when it is left.
static void Leave_Sequence( rotsRun_t *run ) {
	rotsSim_t	*sim = run->sim;
	int			i;

	sim->bladesOn = 0;
	sim->limbsOn = 0;
	sim->bodyOn = 1;
	sim->gravity = 1.0f;
	sim->once = 0;
	BG_RotsSetVarInt( run->data, sim, ROTSR_STATE_MASK, 1 );
	for ( i = 0; i < ROTS_MAX_WINDOWS; i++ ) {
		if ( sim->windowTicks[i] < 0 ) {
			sim->windows &= ~( 1u << i );
			sim->windowTicks[i] = 0;
		}
	}
}

// 0x1582A0: what every sequence begins with.
static void Enter_Sequence( rotsRun_t *run, uint16_t slot ) {
	rotsSim_t			*sim = run->sim;
	const rotsClass_t	*cls = &run->data->classes[sim->cls];
	const rotsSlot_t	*found = BG_RotsSlot( run->data, sim->cls, slot );
	const rotsSeq_t		*seq = &run->data->seqs[found->seq];

	sim->slot = slot;
	sim->clip = found->clip;
	sim->row = found->row;
	sim->attack = run->data->attackOf[found->name];
	sim->flags[0] = seq->flags[0];
	sim->flags[1] = seq->flags[1];
	sim->stance = Flags_Have( seq->flags, ROTSQ_ALT_STANCE );
	sim->speed = seq->speed;
	sim->playSpeed = 1.0f;
	sim->ticks = 0;
	sim->rootMoves = 1;
	sim->collides = 1;
	sim->protectedStart = 0;
	sim->shines = 0;
	sim->bodyRadius = cls->bodyRadius;
	sim->bodyHeight = cls->bodyHeight;
	sim->forceAtStart = (uint8_t)( sim->force >= 1500.0f ? 3 : sim->force > 0.0f ? sim->force / 500.0f : 0.0f );
	if ( !BG_RotsHasFlag( sim, ROTSQ_OWN_FRICTION ) ) {
		const qboolean	flies = BG_RotsHasFlag( sim, ROTSQ_FLYING );

		sim->friction = flies ? 2.0f : 0.0f;
		sim->ownFriction = flies || BG_RotsHasFlag( sim, ROTSQ_IN_AIR ) || BG_RotsHasFlag( sim, ROTSQ_FALLING )
			|| BG_RotsHasFlag( sim, ROTSQ_SUSPENDED );
	}
}

static int First_Frame_Asked( const rotsPlayer_t *player, int blend, int start ) {
	int	first, last;

	if ( blend || start >= 0 || Next_Step( player, -1 ) < 0 ) {
		return blend ? -blend : start;
	}
	Step_Ends( player, Step_Of( player, Next_Step( player, -1 ) ), &first, &last );
	return last < first ? last : start;
}

// 0x49D2A0. The order counts: both passes can see what the other half has already done.
static qboolean Start_Sequence( rotsRun_t *run, const rotsLink_t *link ) {
	rotsSim_t		*sim = run->sim;
	const uint16_t	slot = run->silent ? link->slot : BG_RotsSubstitute( run, link->slot );
	const rotsSeq_t	*old = BG_RotsSeq( run->data, sim->cls, sim->slot );
	const uint8_t	starting = run->starting, repeated = run->repeated;
	int				blend = link->blend > 0 ? link->blend : 0;
	int				start = link->start;
	rotsPlayer_t	player;

	if ( !Can_Start( run->data, sim->cls, slot ) ) {
		return qfalse;
	}
	blend = sim->nextBlend != -1 ? sim->nextBlend : blend;
	start = sim->nextStart != -1 ? sim->nextStart : start;
	sim->nextBlend = sim->nextStart = -1;
	sim->starts++;
	sim->startedBy = link->kind;
	run->starting = 1;
	run->repeated = 0;
	if ( old ) {
		run->pending = slot;
		Run_Pass( run, old->pass[ROTSP_LEAVE], ROTSP_LEAVE );
		run->pending = ROTS_NONE;
		sim->lastSlot = sim->slot;
		sim->hipsBefore = Hips_Height( run->data, sim );
	}
	Remember_Way( run );
	Leave_Sequence( run );
	Enter_Sequence( run, slot );
	sim->blend = sim->blendLeft = (int16_t)( blend > 0 ? blend : 0 );
	sim->startFrame = (int16_t)start;
	sim->fromEnd = start == -1;
	sim->loops = start > 0;
	Player_Begin( &player, run );
	Seek_Frame( &player, start );
	sim->frame = sim->frameBefore = sim->cursor;
	BG_RotsSetVarInt( run->data, sim, ROTSR_FRAME, First_Frame_Asked( &player, sim->blend, start ) );
	BG_RotsSetVarInt( run->data, sim, ROTSR_START_FRAME, start );
	Run_Pass( run, player.seq->pass[ROTSP_START], ROTSP_START );
	if ( link->speed > 0.0f ) {
		sim->playSpeed = link->speed;
	}
	run->starting = starting;
	run->repeated = repeated;
	if ( run->move ) {
		run->move->started = 1;
	}
	return qtrue;
}

/*
===========================================================================
WHAT IS TO BE SEEN

The scripts order effects, sounds, trails and the glow of the blades at the same frames at which they strike. The client
lets a copy of the fighter run through the frames it draws, and only these orders are carried out.
===========================================================================
*/

#define VAR_HOLDS		0x2F2		// the grasp has somebody
#define VAR_PAYS		0x2F3		// there was enough Force for a critical blow
#define VAR_FOUR_ARMS	0x590

static qboolean Var_Is_Set( const rotsData_t *data, const rotsSim_t *sim, int offset ) {
	const rotsCell_t	*var = BG_RotsVarAt( data, (rotsSim_t *)sim, offset );

	return (qboolean)( var && var->i );
}

static void Set_Var( const rotsData_t *data, rotsSim_t *sim, int offset, int value ) {
	rotsCell_t	*var = BG_RotsVarAt( data, sim, offset );

	if ( var ) {
		var->i = value;
	}
}

int BG_RotsPackShow( const rotsData_t *data, const rotsSim_t *sim ) {
	return ROTS_SHOW_KNOWN | ( sim->shines ? ROTS_SHOW_SHINES : 0 ) | ( Var_Is_Set( data, sim, VAR_HOLDS ) ? ROTS_SHOW_HOLDS : 0 )
		| ( Var_Is_Set( data, sim, VAR_FOUR_ARMS ) ? ROTS_SHOW_ARMS : 0 ) | ( sim->gunInHand ? ROTS_SHOW_GUN : 0 )
		| ( sim->weaponsAway & 15 ) << ROTS_SHOW_AWAY | ( sim->bladesOut & 15 ) << ROTS_SHOW_OUT
		| ( Var_Is_Set( data, sim, VAR_PAYS ) ? ROTS_SHOW_PAYS : 0 ) | ( sim->health >= sim->healLimit ? ROTS_SHOW_WHOLE : 0 );
}

void BG_RotsReadShow( const rotsData_t *data, rotsSim_t *sim, int word ) {
	if ( word & ROTS_SHOW_KNOWN ) {
		Set_Var( data, sim, VAR_FOUR_ARMS, ( word & ROTS_SHOW_ARMS ) != 0 );
		sim->gunInHand = ( word & ROTS_SHOW_GUN ) != 0;
		sim->weaponsAway = (uint8_t)( word >> ROTS_SHOW_AWAY & 15 );
		sim->bladesOut = (uint8_t)( word >> ROTS_SHOW_OUT & 15 );
	}
}

static void Show_Begin( rotsRun_t *run, const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env ) {
	Run_Begin( run, data, sim, env, NULL );
	run->silent = 1;
	run->shows = 1;
	run->starting = 1;
}

// The scripts ask for the button and the Force before they strike harder. The word says how it came out.
static void Show_Word( const rotsData_t *data, rotsSim_t *sim, int word ) {
	const int	shines = ( word & ROTS_SHOW_SHINES ) ? 1 : 0;
	int			i;

	BG_RotsSetVarInt( data, sim, ROTSR_HELD, shines );
	Set_Var( data, sim, VAR_PAYS, shines || ( word & ROTS_SHOW_PAYS ) );
	for ( i = 0; i < ROTSB_COUNT; i++ ) {
		sim->input.held[i] = shines ? 1000 : 0;
	}
	// only loops ask for these: who stays in one still holds them
	sim->input.held[ROTSB_L3] = sim->input.held[ROTSB_R3] = sim->input.held[ROTSB_STUN] = 1000;
	if ( word & ROTS_SHOW_KNOWN ) {
		Set_Var( data, sim, VAR_HOLDS, ( word & ROTS_SHOW_HOLDS ) != 0 );
		Set_Var( data, sim, VAR_FOUR_ARMS, ( word & ROTS_SHOW_ARMS ) != 0 );
	}
}

qboolean BG_RotsShowStart( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, int slot, int frame, int word ) {
	const rotsSeq_t	*old = BG_RotsSeq( data, sim->cls, sim->slot );
	rotsRun_t		run;
	rotsPlayer_t	player;

	if ( !BG_RotsSeq( data, sim->cls, slot ) || !BG_RotsClip( data, sim->cls, slot ) ) {
		return qfalse;
	}
	Show_Begin( &run, data, sim, env );
	if ( old ) {
		run.pending = (uint16_t)slot;
		Run_Pass( &run, old->pass[ROTSP_LEAVE], ROTSP_LEAVE );
		run.pending = ROTS_NONE;
		sim->lastSlot = sim->slot;
	}
	Enter_Sequence( &run, (uint16_t)slot );
	sim->step = 0;
	sim->once = 0;
	Player_Begin( &player, &run );
	Show_Word( data, sim, word );
	BG_RotsSetVarInt( data, sim, ROTSR_FRAME, frame );
	BG_RotsSetVarInt( data, sim, ROTSR_START_FRAME, frame );
	Run_Pass( &run, player.seq->pass[ROTSP_START], ROTSP_START );
	return qtrue;
}

void BG_RotsShowLeave( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env ) {
	const rotsSeq_t	*seq = BG_RotsSeq( data, sim->cls, sim->slot );
	rotsRun_t		run;

	if ( seq ) {
		Show_Begin( &run, data, sim, env );
		Run_Pass( &run, seq->pass[ROTSP_LEAVE], ROTSP_LEAVE );
	}
}

int BG_RotsShowLast( const rotsData_t *data, int cls, int slot ) {
	rotsSim_t		sim;
	rotsRun_t		run;
	rotsPlayer_t	player;
	int				i, next, first, last = -1;

	sim.cls = (uint8_t)cls;
	sim.slot = (uint16_t)slot;
	run.data = data;
	run.sim = &sim;
	if ( Player_Begin( &player, &run ) ) {
		for ( i = Next_Step( &player, -1 ); i >= 0; i = next ) {
			next = Next_Step( &player, i );
			if ( next < 0 ) {
				Step_Ends( &player, Step_Of( &player, i ), &first, &last );
			}
		}
	}
	return last;
}

static int Show_Leaves( const rotsRun_t *run ) {
	return run->leaves ? run->leavesTo : -1;
}

int BG_RotsShowFrame( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, int frame, int word ) {
	rotsRun_t		run;
	rotsPlayer_t	player;
	int				i, first, last;

	Show_Begin( &run, data, sim, env );
	if ( !Player_Begin( &player, &run ) ) {
		return -1;
	}
	Show_Word( data, sim, word );
	BG_RotsSetVarInt( data, sim, ROTSR_FRAME, frame );
	Run_Pass( &run, player.seq->pass[ROTSP_FRAMES], ROTSP_FRAMES );
	for ( i = 0; i < player.seq->numSteps; i++ ) {
		const int	number = ( sim->step + i ) % player.seq->numSteps;		// from the last one on

		if ( Step_Of( &player, number )->last < 0 ) {
			continue;
		}
		Step_Ends( &player, Step_Of( &player, number ), &first, &last );
		if ( ( frame - first ) * ( frame - last ) <= 0 ) {
			break;
		}
	}
	if ( i == player.seq->numSteps ) {
		return Show_Leaves( &run );
	}
	i = ( sim->step + i ) % player.seq->numSteps;
	while ( qtrue ) {
		const int	next = Next_Step( &player, i );

		sim->step = (int16_t)i;
		Run_Pass( &run, Step_Of( &player, i )->block, ROTSP_COUNT + i );
		if ( next < 0 ) {
			break;
		}
		Step_Ends( &player, Step_Of( &player, i ), &first, &last );
		if ( frame != last ) {
			return Show_Leaves( &run );
		}
		Step_Ends( &player, Step_Of( &player, next ), &first, &last );
		if ( first != frame ) {
			return Show_Leaves( &run );		// steps that begin with the frame at which this one ends are asked too
		}
		i = next;
	}
	Step_Ends( &player, Step_Of( &player, i ), &first, &last );
	if ( frame == last ) {		// loops too, each time: some go on elsewhere from here
		Run_Pass( &run, player.seq->pass[ROTSP_END], ROTSP_END );
	}
	return Show_Leaves( &run );
}

// 0x49D860: a link that a leave or start pass asks for waits for the next tick.
void BG_RotsRequest( rotsRun_t *run, const rotsLink_t *link ) {
	rotsSim_t	*sim = run->sim;

	if ( run->silent ) {
		run->leaves = 1;
		run->leavesTo = link->slot;
		return;
	}
	if ( !run->starting ) {
		Start_Sequence( run, link );
	} else if ( sim->numQueued < ROTS_MAX_QUEUE ) {
		sim->queue[sim->numQueued++] = *link;
	}
}

static void Run_Queue( rotsRun_t *run ) {
	rotsLink_t	queue[ROTS_MAX_QUEUE];
	const int	count = run->sim->numQueued;
	int			i;

	memcpy( queue, run->sim->queue, sizeof( queue ) );
	run->sim->numQueued = 0;
	run->turned = 1;
	for ( i = 0; i < count; i++ ) {
		Start_Sequence( run, &queue[i] );
	}
	run->turned = 0;
}

/*
===========================================================================
STATES
===========================================================================
*/

static const rotsState_t *State_Of( const rotsRun_t *run, int state ) {
	const rotsClass_t	*cls = &run->data->classes[run->sim->cls];

	return state < cls->numStates ? &run->data->states[cls->firstState + state] : NULL;
}

static void Run_State( rotsRun_t *run, int state, rotsStatePart_t part ) {
	const rotsState_t	*info = State_Of( run, state );

	if ( info ) {
		Run_Pass( run, info->part[part], run->pass );
	}
}

void BG_RotsRunState( rotsRun_t *run, rotsStatePart_t part ) {
	Run_State( run, run->sim->state, part );
}

static void Set_State( rotsRun_t *run, int state ) {
	run->sim->state = (uint8_t)state;
	BG_RotsSetVarInt( run->data, run->sim, ROTSR_STATE, run->data->classes[run->sim->cls].numStates - 1 - state );	// the original counts from below
}

static void Change_State( rotsRun_t *run, int state, qboolean enter ) {
	BG_RotsRunState( run, ROTSS_EXIT );
	if ( enter ) {
		Run_State( run, state, ROTSS_ENTER );
	}
	Run_State( run, state, ROTSS_START );
	Set_State( run, state );
}

void BG_RotsChooseState( rotsRun_t *run, qboolean again ) {
	const int	lowest = run->data->classes[run->sim->cls].numStates - 1;
	int			state;

	if ( lowest < 0 || ( run->silent && !run->settles ) ) {
		run->leaves = 1;
		run->leavesTo = ROTS_NONE;
		return;
	}
	for ( state = 0; state < lowest; state++ ) {
		if ( Run_Pass( run, State_Of( run, state )->part[ROTSS_CAN_ENTER], run->pass ) ) {
			break;
		}
	}
	if ( state != run->sim->state ) {
		Change_State( run, state, qtrue );
	} else if ( again && !run->silent ) {
		BG_RotsRunState( run, ROTSS_ENTER );
	}
}

void BG_RotsForceState( rotsRun_t *run, int priority, qboolean enter ) {
	int	state;

	if ( run->silent ) {
		return;
	}
	for ( state = 0; State_Of( run, state ); state++ ) {
		if ( State_Of( run, state )->priority == priority ) {
			Change_State( run, state, enter );
			return;
		}
	}
}

/*
===========================================================================
TURNING AND HOMING
===========================================================================
*/

// 0x16D620: the turn that TurnTo asked for a tick ago. A reaction may ask for several ticks.
static void Turn_Step( rotsSim_t *sim ) {
	float	angle = BG_RotsAngle( sim->wantYaw - sim->yaw );

	if ( sim->turnRate <= 0.0f ) {
		return;
	}
	if ( sim->turnSide > 0 && angle < 0.0f ) {
		angle += 360.0f;
	} else if ( sim->turnSide < 0 && angle > 0.0f ) {
		angle -= 360.0f;
	}
	if ( fabsf( angle ) <= sim->turnRate ) {
		sim->yaw = sim->wantYaw;
	} else {
		sim->yaw = BG_RotsAngle( sim->yaw + ( angle > 0.0f ? sim->turnRate : -sim->turnRate ) );
	}
	sim->turnRate = 0.0f;
}

// 0x1A8410: turn and way are measured now, the fighter begins with them in the next tick.
void BG_RotsHome( rotsRun_t *run, const rotsHoming_t *wish ) {
	rotsHoming_t	*homing = &run->sim->homing;
	rotsOther_t		self, other;

	run->sim->target = wish->target;
	*homing = *wish;
	if ( wish->ticks <= 0 || !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, wish->target, &other ) ) {
		homing->target = -1;
		return;
	}
	homing->left = homing->ticks;
	homing->bearing = Bearing( self.origin, other.origin );
	homing->turn = BG_RotsAngle( homing->bearing + homing->offset - run->sim->yaw );
	if ( homing->turn == 0.0f && fmodf( run->sim->yaw, 90.0f ) != 0.0f ) {
		homing->turn = 0.00001f;		// the original's rounding leaves a little, except along the axes of the world
	}
	homing->way = homing->distance >= 0.0f ? Flat_Distance( self.origin, other.origin ) / ROTS_UNIT - homing->distance : 0.0f;
	homing->place[0] = other.origin[0];
	homing->place[1] = other.origin[1];
}

// 0x172450, 0x174F20. The original never reads the row's second number, the degrees a second. draws: only what was offered draws
// the fighter to a distance, a branch of a script only turns him.
void BG_RotsHomeByRow( rotsRun_t *run, const rotsRow_t *row, int target, qboolean draws ) {
	rotsHoming_t	homing;
	rotsOther_t		self, other;

	if ( row->homing[0] <= 0 || run->sim->partner >= 0 || !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, target, &other ) ) {
		return;		// the recordings show no turn in a paired move
	}
	memset( &homing, 0, sizeof( homing ) );
	homing.target = (int16_t)target;
	homing.ticks = row->homing[0];
	homing.offset = row->homing[2] != -1 ? row->homing[2] : 0.0f;
	homing.distance = -1.0f;
	if ( draws && row->homing[3] >= 0 ) {
		const float	now = Flat_Distance( self.origin, other.origin ) / ROTS_UNIT;
		const float	most = row->homing[4] > 0 ? row->homing[4] : 100000.0f;
		const float	wanted = row->homing[3];

		if ( ( row->range[1] < 0 || now <= row->range[1] ) && ( ( row->flags & ROTSA_SCOOT_OUT ) || wanted < now ) ) {
			homing.distance = fabsf( now - wanted ) <= most ? wanted : now + ( wanted > now ? most : -most );
		}
	}
	BG_RotsHome( run, &homing );
}

// Who has nothing to turn at the beginning, or is done, does not follow the target with the eyes any more.
static void Home_Turn( rotsSim_t *sim, float bearing ) {
	rotsHoming_t	*homing = &sim->homing;
	float			most, turn;

	if ( homing->turn == 0.0f ) {
		return;
	}
	homing->turn = BG_RotsAngle( homing->turn + BG_RotsAngle( bearing - homing->bearing ) );
	homing->bearing = bearing;
	most = homing->rate > 0.0f ? homing->rate : fabsf( homing->turn / ( homing->left + 1 ) * ( homing->left / (float)homing->ticks + 2.0f ) );
	turn = Com_Clamp( -most, most, homing->turn );
	homing->turn -= turn;
	sim->yaw = BG_RotsAngle( sim->yaw + turn );
}

// 0x1A8610: turns, and draws the fighter along the line to the target so that both are done in the last tick.
static void Home_Step( rotsRun_t *run ) {
	rotsSim_t		*sim = run->sim;
	rotsHoming_t	*homing = &sim->homing;
	rotsOther_t		self, other;
	float			bearing;

	if ( homing->target < 0 ) {
		return;
	}
	homing->left--;
	if ( !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, homing->target, &other ) || !other.alive ) {
		sim->target = homing->target = -1;
		return;
	}
	bearing = Bearing( self.origin, other.origin );
	homing->way += ( ( other.origin[0] - homing->place[0] ) * cosf( DEG2RAD( bearing ) )
		+ ( other.origin[1] - homing->place[1] ) * sinf( DEG2RAD( bearing ) ) ) / ROTS_UNIT;
	homing->place[0] = other.origin[0];
	homing->place[1] = other.origin[1];
	Home_Turn( sim, bearing );
	if ( homing->distance >= 0.0f ) {
		const float	step = ( homing->ticks - homing->left ) / (float)homing->ticks * homing->way;

		homing->way -= step;
		run->move->step[0] += step * ROTS_UNIT * cosf( DEG2RAD( bearing ) );
		run->move->step[1] += step * ROTS_UNIT * sinf( DEG2RAD( bearing ) );
	}
	sim->stickYaw = sim->yaw;
	sim->turnRate = 0.0f;
	if ( homing->left <= 0 ) {
		homing->target = -1;
	}
}

/*
===========================================================================
OFFERS
===========================================================================
*/

void BG_RotsOffer( rotsRun_t *run, const rotsLink_t *link ) {
	if ( !run->silent && run->numOffers < ROTS_MAX_OFFERS ) {
		run->offers[run->numOffers++] = *link;
	}
}

// 0x16CAC0, 0x16C7C0: the first offer of the tick wins.
static const rotsRow_t *Row_Of( const rotsRun_t *run, uint16_t slot ) {
	const rotsSlot_t	*found = BG_RotsSlot( run->data, run->sim->cls, slot );

	return found && found->row != ROTS_NONE ? &run->data->rows[found->row] : NULL;
}

static void Choose_Offer( rotsRun_t *run ) {
	rotsSim_t			*sim = run->sim;
	const rotsLink_t	link = run->offers[0];
	const rotsRow_t		*row;

	if ( !run->numOffers ) {
		return;
	}
	run->numOffers = 0;
	row = Row_Of( run, link.slot );
	if ( !Can_Start( run->data, sim->cls, link.slot ) ) {
		return;
	}
	sim->target = link.target;		// 0x1A8410: with nobody in reach he starts without a target, and turns to the stick for a tick
	sim->homing.target = -1;
	if ( row && ( link.flags & ROTSLF_HOME ) ) {
		BG_RotsHomeByRow( run, row, link.target, qtrue );
	}
	if ( Start_Sequence( run, &link ) && row ) {
		sim->force = Com_Clamp( 0.0f, sim->forceMax, sim->force - row->forceCost );
		sim->recovery = row->recovery;
	}
}

/*
===========================================================================
MOVEMENT
===========================================================================
*/

// 0x7F390, 0x80270: while a new clip waits, the mean way of the old one goes over into that of the new one.
static void Blend_Way( rotsRun_t *run, float way[2] ) {
	const rotsSim_t		*sim = run->sim;
	const rotsSeq_t		*old = BG_RotsSeq( run->data, sim->cls, sim->lastSlot );
	const float			part = Q_min( ( sim->clipTicks - 1 ) / ( sim->blend + 1.0f ), 1.0f );
	const float			before = ( 1.0f - part ) * ( 1.0f - part );
	float				now[2];

	way[0] = way[1] = 0.0f;
	if ( sim->blend < 1 || !old ) {
		return;
	}
	if ( !BG_RotsHasFlag( sim, ROTSQ_ATTACK ) && ( BG_RotsHasFlag( sim, ROTSQ_COMMITTED ) || Flags_Have( old->flags, ROTSQ_COMMITTED )
		|| ( BG_RotsHasFlag( sim, ROTSQ_IDLE ) && Flags_Have( old->flags, ROTSQ_IDLE ) ) ) ) {
		return;
	}
	Mean_Way( run, now );
	way[0] = before * sim->rootBefore[0] + part * now[0];
	way[1] = before * sim->rootBefore[1] + part * now[1];
}

// 0x1F889A, 0x60F70, 0x38240: a hit takes the victim to the place where its clip begins, in equal parts while the old one fades.
static void Walk_In( const rotsRun_t *run, float way[2] ) {
	const rotsSim_t		*sim = run->sim;
	const rotsClip_t	*clip = BG_RotsClip( run->data, sim->cls, sim->slot );
	rotsRoot_t			place;

	if ( clip && clip->walksIn && sim->clipTicks <= sim->blend + 1 ) {
		place = Root_At( run->data, clip, sim->startFrame );
		way[0] += place.x / ( sim->blend + 1 );
		way[1] += place.y / ( sim->blend + 1 );
	}
}

// 0x162750: who walks with the guard up goes where the stick points and keeps his distance on a circle around the target.
static void Circle_Way( const rotsRun_t *run, float way[2] ) {
	const rotsSim_t	*sim = run->sim;
	const float		speed = sqrtf( way[0] * way[0] + way[1] * way[1] );
	const float		ahead = cosf( DEG2RAD( sim->stalkAngle ) ) * speed, right = sinf( DEG2RAD( sim->stalkAngle ) ) * speed;
	rotsOther_t		self, target;
	float			radius, angle;

	if ( !sim->circles || !BG_RotsHasFlag( sim, ROTSQ_STALK ) || BG_RotsHasFlag( sim, ROTSQ_IDLE ) ) {
		return;
	}
	Turned( ahead, -right, sim->yaw, &way[0], &way[1] );
	if ( sim->stalkTarget < 0 || !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, sim->stalkTarget, &target ) ) {
		return;
	}
	radius = Flat_Distance( self.origin, target.origin ) - ahead;
	if ( radius >= ROTS_UNIT ) {
		angle = DEG2RAD( Bearing( target.origin, self.origin ) ) + right / radius;
		way[0] = target.origin[0] + cosf( angle ) * radius - self.origin[0];
		way[1] = target.origin[1] + sinf( angle ) * radius - self.origin[1];
	}
}

// Read from the recordings: when a clip that holds the hips at one height begins in the air, they stay where they are and the
// character moves instead, in equal parts while the old clip fades. On the ground the floor holds him.
static void Lift_Step( rotsRun_t *run ) {
	rotsSim_t	*sim = run->sim;

	if ( sim->clipTicks == 1 ) {
		const rotsSlot_t	*slot = BG_RotsSlot( run->data, sim->cls, sim->slot );

		sim->liftTicks = slot && slot->hips && sim->hipsBefore > 0.0f ? (uint8_t)( sim->blend + 1 ) : 0;
		sim->lift = ( sim->hipsBefore - ( slot ? slot->hips : 0 ) / ROTS_POINT ) * BG_RotsSize( run->data, sim ) / ( sim->blend + 1 );
	}
	if ( !sim->rootMoves || !( sim->launched || sim->airborne ) ) {
		sim->liftTicks = 0;
	}
	if ( sim->liftTicks ) {
		sim->liftTicks--;
		run->move->root[2] += sim->lift * ROTS_UNIT;
	}
}

// 0x16BFA0: root motion of the tick. player: what the play list has walked, unless something else has started since.
static void Root_Step( rotsRun_t *run, const rotsPlayer_t *player, qboolean started ) {
	rotsSim_t	*sim = run->sim;
	const float	scale = BG_RotsSize( run->data, sim ) * ROTS_UNIT;
	float		way[2] = { 0.0f, 0.0f };
	float		turn = 0.0f;

	sim->clipTicks += sim->clipTicks < 0x7FFF;
	if ( started || !player->moved ) {
		Blend_Way( run, way );
	} else if ( !BG_RotsHasFlag( sim, ROTSQ_IDLE ) ) {		// an idle clip gives its way only at the end of the loop, and then it is 0
		way[0] = player->way[0];
		way[1] = player->way[1];
		turn = player->turn;
	}
	Walk_In( run, way );
	if ( sim->rootMoves ) {
		Turned( way[0] * scale, way[1] * scale, sim->yaw, &run->move->root[0], &run->move->root[1] );
		Circle_Way( run, run->move->root );
	}
	Lift_Step( run );
	VectorAdd( run->move->step, run->move->root, run->move->step );
	sim->yaw = BG_RotsAngle( sim->yaw + turn );
}

// 0x154BF0, 0x151D30: the part of its way that a slide goes in the coming tick; the original brakes at the end of a tick.
static float Slide_Part( const rotsSim_t *sim ) {
	const float	power = sim->slidePower, ticks = sim->slideTicks;
	float		speed = 1.0f;
	int			i;

	for ( i = 1; i <= sim->slideDone; i++ ) {
		speed -= power * powf( (float)i, power - 1.0f ) / powf( ticks, power );
	}
	return Q_max( speed, 0.0f ) * ( power + 1.0f ) / ( power * ticks );
}

static void Slide_Way( const rotsSim_t *sim, vec3_t way ) {
	VectorScale( sim->slide, sim->slideTicks > 0 ? Slide_Part( sim ) * ROTS_UNIT : 0.0f, way );
}

// before: what was left of a slide when the tick began. Who ends it in the middle still goes that way in this tick (0x156DF0).
static void Slide_Step( rotsRun_t *run, const vec3_t before ) {
	rotsSim_t	*sim = run->sim;
	vec3_t		way;

	if ( sim->slideTicks <= 0 ) {
		VectorAdd( run->move->step, before, run->move->step );
		return;
	}
	Slide_Way( sim, way );
	VectorAdd( run->move->step, way, run->move->step );
	if ( ++sim->slideDone >= sim->slideTicks ) {
		sim->slideTicks = sim->slideDone = 0;
	}
}

// 0x2B4B30, 0x2B4C30: the highest speed counts without the stick as well
static void Air_Control_Step( rotsRun_t *run ) {
	rotsSim_t	*sim = run->sim;
	const float	right = BG_RotsVarFloat( run->data, sim, ROTSR_STICK_X ), ahead = BG_RotsVarFloat( run->data, sim, ROTSR_STICK_Y );
	const float	angle = -BG_RotsVarFloat( run->data, sim, ROTSR_STICK_ANGLE );		// positive to the left from here on
	float		speed;

	if ( !sim->hasAirControl ) {
		return;
	}
	if ( fabsf( right ) > 0.1f || fabsf( ahead ) > 0.1f ) {
		sim->velocity[0] += cosf( DEG2RAD( sim->yaw + angle ) ) * sim->airControl[0] / ROTS_TICKS;
		sim->velocity[1] += sinf( DEG2RAD( sim->yaw + angle ) ) * sim->airControl[0] / ROTS_TICKS;
		if ( sim->airControl[2] != 0.0f && fabsf( angle ) < 90.0f ) {
			sim->stickYaw = sim->wantYaw = BG_RotsAngle( sim->yaw + angle );
			sim->turnRate = sim->airControl[2] / ROTS_TICKS;
			sim->turnSide = 0;
		}
	}
	speed = sqrtf( sim->velocity[0] * sim->velocity[0] + sim->velocity[1] * sim->velocity[1] );
	if ( speed > sim->airControl[1] && speed > 0.0f ) {
		sim->velocity[0] *= sim->airControl[1] / speed;
		sim->velocity[1] *= sim->airControl[1] / speed;
	}
}

static void Friction_Step( rotsSim_t *sim, float seconds ) {
	const float	speed = sqrtf( sim->velocity[0] * sim->velocity[0] + sim->velocity[1] * sim->velocity[1] );
	float		left = 0.0f;

	if ( sim->ownFriction && speed > 0.0f ) {
		left = Q_max( speed - sim->friction * seconds, 0.0f ) / speed;
	}
	sim->velocity[0] *= left;
	sim->velocity[1] *= left;
}

// 0x1650A0: first gravity, then the way, then friction. The tick of a launch has no gravity yet: "airborne" is of the tick before.
static void Velocity_Step( rotsRun_t *run ) {
	rotsSim_t	*sim = run->sim;

	if ( sim->airborne ) {
		sim->velocity[2] -= GRAVITY * sim->gravity / ROTS_TICKS;
	}
	VectorScale( sim->velocity, ROTS_UNIT, run->move->velocity );
	Friction_Step( sim, 1.0f / ROTS_TICKS );
}

// 0x2B50A0: who hangs in somebody's grip is lifted, floats there and turns to him; nothing else moves him.
#define HELD_HEIGHT		36.0f		// 0x2681B0: of the third level, which Versus gives everybody
#define HELD_RISE		0.35f
#define HELD_TURN		( 720.0f / ROTS_TICKS )
#define THROWN_TURN		( 360.0f / ROTS_TICKS )

float BG_RotsHeldHeight( int ticks ) {
	const float	time = (float)ticks / ROTS_TICKS;

	return time > HELD_RISE ? HELD_HEIGHT + 0.5f * sinf( 4.0f * time ) : HELD_HEIGHT * ( 0.5f - 0.5f * cosf( (float)M_PI * time / HELD_RISE ) );
}

static void Held_Step( rotsRun_t *run ) {
	rotsSim_t	*sim = run->sim;
	rotsMove_t	*move = run->move;
	rotsOther_t	self, holder;
	float		turn;

	if ( sim->heldBy < 0 ) {
		if ( BG_RotsHasFlag( sim, ROTSQ_FORCE_THROWN ) && ( sim->velocity[0] || sim->velocity[1] ) ) {		// 0x2B5730: along his way, forwards or backwards
			turn = BG_RotsAngle( RAD2DEG( atan2f( sim->velocity[1], sim->velocity[0] ) ) - sim->yaw );
			turn = fabsf( turn ) < 45.0f ? turn : BG_RotsAngle( turn + 180.0f );
			if ( fabsf( turn ) > 5.0f ) {
				move->yaw = sim->yaw = BG_RotsAngle( sim->yaw + ( turn > 0.0f ? THROWN_TURN : -THROWN_TURN ) );
			}
		}
		return;
	}
	VectorClear( sim->velocity );
	VectorClear( move->velocity );
	VectorClear( move->root );
	VectorSet( move->step, 0.0f, 0.0f, ( BG_RotsHeldHeight( sim->heldTicks + 1 ) - BG_RotsHeldHeight( sim->heldTicks ) ) * ROTS_UNIT );
	move->flying = 1;
	sim->heldTicks += sim->heldTicks < 0x7FFF;
	if ( BG_RotsSelf( run, &self ) && BG_RotsOther( run, sim->heldBy, &holder ) ) {
		turn = BG_RotsAngle( Bearing( self.origin, holder.origin ) - sim->yaw );
		if ( fabsf( turn ) > 5.0f ) {
			move->yaw = sim->yaw = BG_RotsAngle( sim->yaw + ( turn > 0.0f ? HELD_TURN : -HELD_TURN ) * ( fabsf( turn ) < 20.0f ? 0.25f : 1.0f ) );
		}
	}
}

/*
===========================================================================
THE TICK
===========================================================================
*/

static void Run_Handler( rotsRun_t *run, rotsEvent_t event ) {
	Run_Pass( run, run->data->classes[run->sim->cls].handlers[event], ROTSP_FRAMES );
}

static void Windows_Step( rotsSim_t *sim ) {
	int	i;

	for ( i = 0; i < ROTS_MAX_WINDOWS; i++ ) {
		if ( sim->windowTicks[i] > 0 && !--sim->windowTicks[i] ) {
			sim->windows &= ~( 1u << i );
		}
	}
}

// 0x49C9F0: one tick of the wait. Steps with a negative first frame have code for it.
static void Wait_Step( rotsPlayer_t *player ) {
	rotsRun_t		*run = player->run;
	rotsSim_t		*sim = run->sim;
	const uint16_t	starts = sim->starts;
	int				frame, i;

	frame = -( --sim->blendLeft );
	BG_RotsSetVarInt( run->data, sim, ROTSR_FRAME, frame );
	Run_Pass( run, player->seq->pass[ROTSP_FRAMES], ROTSP_FRAMES );
	if ( sim->starts != starts || frame >= 0 ) {
		return;
	}
	for ( i = 0; i < player->seq->numSteps; i++ ) {
		const rotsStep_t	*step = Step_Of( player, i );

		if ( step->first <= frame && frame <= step->last ) {
			Run_Pass( run, step->block, ROTSP_COUNT + i );
			return;
		}
	}
}

static void Start_Next( rotsPlayer_t *player ) {
	rotsRun_t	*run = player->run;
	const int	slot = BG_RotsSlotByName( run->data, run->sim->cls, player->seq->next );
	rotsLink_t	link;

	memset( &link, 0, sizeof( link ) );
	link.kind = ROTSLINK_NEXT;
	link.slot = slot < 0 ? run->sim->slot : (uint16_t)slot;
	link.blend = slot < 0 ? 1 : player->seq->nextBlend;
	link.start = slot < 0 ? 1 : player->seq->nextStart;
	link.target = -1;
	Start_Sequence( run, &link );
}

// The list is over: another sequence follows, or the pass "end" is asked and the list begins again.
static void End_List( rotsPlayer_t *player, float time ) {
	rotsRun_t		*run = player->run;
	rotsSim_t		*sim = run->sim;
	const uint16_t	starts = sim->starts;
	const int		firstStep = Next_Step( player, -1 );
	int				first, last, begin, end;

	if ( player->seq->next != ROTS_NONE ) {
		Start_Next( player );
		return;
	}
	sim->ticks = 0;
	Step_Ends( player, Step_Of( player, firstStep ), &first, &last );
	Step_Ends( player, Step_Of( player, sim->step ), &begin, &end );
	BG_RotsSetVarInt( run->data, sim, ROTSR_FRAME, end );
	if ( sim->loops > 0 || first < end || sim->fromEnd ) {
		Run_Pass( run, player->seq->pass[ROTSP_END], ROTSP_END );
	}
	sim->loopEnded = 1;
	if ( sim->starts != starts ) {
		return;
	}
	sim->loops += sim->loops < 0x7FFF;
	do {
		Enter_Step( player, firstStep );
		time = Run_List( player, time );
		if ( Ask_Frames( player ) ) {
			return;
		}
	} while ( time > LEAST );
}

static void Play_Step( rotsPlayer_t *player ) {
	rotsSim_t		*sim = player->run->sim;
	float			time;

	if ( Next_Step( player, -1 ) < 0 ) {
		return;
	}
	player->moved = qtrue;
	time = Run_List( player, sim->speed * sim->playSpeed );
	if ( Ask_Frames( player ) ) {
		return;
	}
	if ( time > 0.0f || ( sim->inPhase && sim->phase >= 1.0f && Next_Step( player, sim->step ) < 0 ) ) {
		End_List( player, time );
	}
}

static void Play( rotsRun_t *run, rotsPlayer_t *player ) {
	rotsSim_t		*sim = run->sim;
	const uint16_t	starts = sim->starts;

	if ( !Player_Begin( player, run ) ) {
		return;
	}
	if ( sim->blendLeft > 0 ) {
		Wait_Step( player );
	} else {
		Play_Step( player );
	}
	if ( sim->starts == starts && player->moved ) {
		sim->frame = Seen_Frame( player );
	}
}

static void Move_Result( rotsRun_t *run ) {
	const rotsSim_t	*sim = run->sim;

	run->move->yaw = sim->yaw;
	run->move->collides = sim->collides;
	run->move->flying = sim->launched || ( sim->airborne && sim->gravity <= 0.0f );
}

// The second layer runs beside everything else and ends with its clip.
static void Layer_Step( const rotsData_t *data, rotsSim_t *sim ) {
	if ( sim->layerClip == ROTS_NONE ) {
		return;
	}
	sim->layerFrame += sim->layerSpeed;
	if ( sim->layerFrame >= data->clips[sim->layerClip].ticks - 1 ) {
		sim->layerClip = ROTS_NONE;
		sim->layerBlend = sim->layerOut;
	}
}

void BG_RotsTick( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, const rotsPad_t *pad, rotsMove_t *move, rotsTick_t *record ) {
	rotsRun_t		run;
	rotsPlayer_t	player;
	uint16_t		starts;
	vec3_t			slide;

	memset( move, 0, sizeof( *move ) );
	if ( record ) {
		record->numOrders = record->numVolumes = record->lost = 0;
	}
	Run_Begin( &run, data, sim, env, record );
	run.move = move;
	run.pad = pad;
	sim->tick++;
	sim->yawBefore = sim->yaw;
	sim->frameBefore = sim->frame;
	sim->critical = sim->health <= data->classes[sim->cls].criticalLimit + 0.001f;
	Slide_Way( sim, slide );
	Input_Tick( sim, pad );
	Windows_Step( sim );
	Home_Step( &run );
	Turn_Step( sim );
	Layer_Step( data, sim );
	Run_Queue( &run );
	sim->ticks++;
	sim->loopEnded = 0;
	Run_Handler( &run, ROTSH_DEFLECTION_COUNTER );
	Run_Handler( &run, ROTSH_RULES );
	Run_Handler( &run, ROTSH_HEALTH_CHECK );
	starts = sim->starts;
	Play( &run, &player );
	Choose_Offer( &run );
	if ( !BG_RotsHasFlag( sim, ROTSQ_FORCE_ATTACK ) && !sim->dead ) {
		sim->force = Q_min( sim->force + FORCE_A_TICK, sim->forceMax );
	}
	Air_Control_Step( &run );
	Root_Step( &run, &player, (qboolean)( sim->starts != starts ) );
	Slide_Step( &run, slide );
	Velocity_Step( &run );
	sim->recovery -= sim->recovery > 0;
	Move_Result( &run );
	Held_Step( &run );
	if ( record && record->numOrders && env->asked ) {
		env->asked( env->user, sim->entity );
	}
}

/*
===========================================================================
AFTER THE MOVE
===========================================================================
*/

static void Body_Point( const vec3_t point, const rotsTick_t *record, float scale, vec3_t out ) {
	Turned( point[0], point[1], record->yaw, &out[0], &out[1] );
	out[2] = point[2];
	VectorMA( record->origin, scale, out, out );
}

// Where the hilt in that hand was in the tick of the record, map units.
qboolean BG_RotsHiltAt( const rotsData_t *data, const rotsSim_t *sim, const rotsTick_t *record, int hand, vec3_t out ) {
	const rotsClip_t	*clip = BG_RotsClip( data, sim->cls, record->slot );
	vec3_t				a, b;
	float				radius;

	if ( !clip || !BG_RotsTrackAt( data, (int)( clip - data->clips ), ROTSTRACK_BLADE, hand, record->frame, a, b, &radius ) ) {
		return qfalse;
	}
	Body_Point( a, record, BG_RotsSize( data, sim ) * ROTS_UNIT, out );
	return qtrue;
}

static void Add_Volume( const rotsData_t *data, const rotsSim_t *sim, rotsTick_t *record, rotsVolumeKind_t kind, int index, const float factor[2], qboolean fresh ) {
	const float		scale = BG_RotsSize( data, sim ) * ROTS_UNIT;
	rotsVolume_t	*volume;
	vec3_t			a, b;
	float			radius;

	if ( record->numVolumes == ROTS_MAX_VOLUMES || sim->clip >= data->num[ROTSL_CLIPS]
		|| !BG_RotsTrackAt( data, sim->clip, kind == ROTSV_BLADE ? ROTSTRACK_BLADE : ROTSTRACK_LIMB, index, sim->frame, a, b, &radius ) ) {
		return;
	}
	VectorSubtract( b, a, b );
	VectorMA( a, factor[1], b, b );
	volume = &record->volumes[record->numVolumes++];
	volume->kind = (uint8_t)kind;
	volume->index = (uint8_t)index;
	volume->fresh = (uint8_t)fresh;
	volume->reserved = 0;
	volume->attack = kind == ROTSV_BLADE ? sim->bladeAttack[index] : sim->attack;
	volume->radius = radius * factor[0] * scale;
	Body_Point( a, record, scale, volume->a );
	Body_Point( b, record, scale, volume->b );
}

static void Fill_Record( const rotsData_t *data, const rotsSim_t *sim, const vec3_t origin, rotsTick_t *record ) {
	const float	scale = BG_RotsSize( data, sim ) * ROTS_UNIT;
	int			i;

	record->tick = sim->tick;
	record->slot = sim->slot;
	record->attack = sim->attack;
	record->row = sim->row;
	record->starts = sim->starts;
	record->frame = sim->frame;
	VectorCopy( origin, record->origin );
	record->yaw = sim->yaw;
	record->bodyRadius = sim->bodyRadius * scale;
	record->bodyHeight = sim->bodyHeight * scale;
	record->bodyOn = sim->bodyOn;
	record->windows = sim->windows;
	record->flags[0] = sim->flags[0];
	record->flags[1] = sim->flags[1];
	for ( i = 0; i < ROTS_MAX_BLADES; i++ ) {
		if ( sim->bladesOn >> i & 1 ) {
			Add_Volume( data, sim, record, ROTSV_BLADE, i, sim->bladeScale[i], (qboolean)( sim->bladesFresh >> i & 1 ) );
		}
	}
	for ( i = 0; i < ROTS_MAX_LIMBS; i++ ) {
		if ( sim->limbsOn >> i & 1 ) {
			Add_Volume( data, sim, record, ROTSV_LIMB, i, sim->limbScale[i], (qboolean)( sim->limbsFresh >> i & 1 ) );
		}
	}
}

void BG_RotsEndTick( const rotsData_t *data, rotsSim_t *sim, const vec3_t origin, qboolean onGround, rotsTick_t *record ) {
	sim->airborne = ( sim->launched && sim->velocity[2] > 0.0f ) || !onGround;		// a leap can also go down
	sim->launched = 0;
	sim->airTicks = sim->airborne ? sim->airTicks + ( sim->airTicks < 0x7FFF ) : 0;
	if ( !sim->airborne ) {
		sim->velocity[2] = 0.0f;
	}
	if ( record ) {
		Fill_Record( data, sim, origin, record );
	}
	sim->bladesFresh = 0;
	sim->limbsFresh = 0;
}

/*
===========================================================================
FROM OUTSIDE
===========================================================================
*/

static void Clear_Sim( const rotsData_t *data, rotsSim_t *sim, int cls, int entity, float yaw, int64_t tick ) {
	const rotsClass_t	*info = &data->classes[cls];
	int					i;

	memset( sim, 0, sizeof( *sim ) );
	sim->tick = tick;
	sim->entity = (uint16_t)entity;
	sim->cls = (uint8_t)cls;
	sim->state = 0xFF;
	sim->slot = sim->lastSlot = sim->clip = sim->row = sim->attack = sim->layerClip = ROTS_NONE;
	sim->nextBlend = sim->nextStart = -1;
	sim->yaw = sim->yawBefore = sim->stickYaw = sim->wantYaw = yaw;
	sim->playSpeed = sim->speed = sim->gravity = 1.0f;
	sim->bodyOn = sim->collides = sim->rootMoves = 1;
	sim->bodyRadius = info->bodyRadius;
	sim->bodyHeight = info->bodyHeight;
	sim->health = sim->healthMax = sim->healLimit = info->health;
	sim->forceMax = info->forceMax;
	sim->force = Q_min( info->force, info->forceMax );
	sim->bladesOut = (uint8_t)( ( 1 << info->blades ) - 1 );
	sim->target = sim->chosenTarget = sim->partner = sim->held = sim->heldBy = sim->homing.target = -1;
	sim->input.sinceCircle = 255;
	for ( i = 1; i <= 6; i++ ) {
		sim->resist[i] = -1.0f;			// Versus: all but damage without a type counts twice
	}
	for ( i = 0; i < ROTS_MAX_BLADES; i++ ) {
		sim->bladeScale[i][0] = sim->bladeScale[i][1] = 1.0f;
	}
	for ( i = 0; i < ROTS_MAX_LIMBS; i++ ) {
		sim->limbScale[i][0] = sim->limbScale[i][1] = 1.0f;
	}
}

void BG_RotsSpawn( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, int cls, int entity, float yaw, int64_t tick ) {
	static const rotsPad_t	idle = { 0 };
	rotsCell_t				*onGround = BG_RotsVarAt( data, sim, VAR_ON_GROUND );
	rotsRun_t				run;

	Clear_Sim( data, sim, cls, entity, yaw, tick );
	Run_Begin( &run, data, sim, env, NULL );
	run.pad = &idle;
	Run_Handler( &run, ROTSH_INIT );
	if ( onGround ) {
		onGround->i = 1;
	}
	BG_RotsChooseState( &run, qtrue );
	if ( sim->slot == ROTS_NONE ) {
		const int	slot = BG_RotsSlotByName( data, cls, BG_RotsNameByText( data, "Idle" ) );
		rotsLink_t	link;

		memset( &link, 0, sizeof( link ) );
		link.slot = slot < 0 ? ROTS_NONE : (uint16_t)slot;
		link.target = -1;
		Start_Sequence( &run, &link );
	}
}

qboolean BG_RotsStart( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record, const rotsLink_t *link ) {
	rotsRun_t	run;

	Run_Begin( &run, data, sim, env, record );
	if ( ( link->flags & ROTSLF_HOME ) && Row_Of( &run, link->slot ) ) {
		BG_RotsHomeByRow( &run, Row_Of( &run, link->slot ), link->target, qtrue );
	}
	return Start_Sequence( &run, link );
}

// Links of a handler wait for the next tick, as every call from outside the own tick does (0x49D860).
qboolean BG_RotsEvent( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record, rotsEvent_t event, const rotsCell_t *params, int numParams ) {
	const uint16_t	block = data->classes[sim->cls].handlers[event];
	rotsRun_t		run;

	if ( block == ROTS_NONE || data->missing[block] != ROTS_NONE ) {
		return qfalse;
	}
	Run_Begin( &run, data, sim, env, record );
	run.params = params;
	run.numParams = numParams;
	run.starting = 1;
	Run_Handler( &run, event );
	return qtrue;
}

static qboolean Any_Flag( const rotsSim_t *sim, const uint32_t mask[2] ) {
	return (qboolean)( !( mask[0] | mask[1] ) || ( sim->flags[0] & mask[0] ) || ( sim->flags[1] & mask[1] ) );
}

qboolean BG_RotsWall( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, rotsTick_t *record, float angle, float speed, qboolean low, qboolean high ) {
	const rotsClass_t	*cls = &data->classes[sim->cls];
	const uint32_t		state = (uint32_t)BG_RotsVarInt( data, sim, ROTSR_STATE_MASK );
	int					i;

	sim->wallAngle = angle;
	for ( i = 0; i < cls->numWalls; i++ ) {
		const rotsWall_t	*wall = &data->walls[cls->firstWall + i];
		rotsLink_t			link;

		if ( !low != !wall->low || !high != !wall->high || speed < wall->minSpeed || !Any_Flag( sim, wall->anyFlag[0] )
			|| !Any_Flag( sim, wall->anyFlag[1] ) || ( wall->stateMask && !( wall->stateMask & state ) )
			|| fabsf( BG_RotsAngle( angle - wall->angle ) ) > wall->arc * 0.5f ) {
			continue;
		}
		memset( &link, 0, sizeof( link ) );
		link.slot = wall->slot;
		link.kind = ROTSLINK_REACTION;
		link.blend = wall->blend;
		link.start = wall->start;
		link.target = -1;
		return wall->slot == ROTS_NONE ? qtrue : BG_RotsStart( data, sim, env, record, &link );
	}
	return qfalse;
}

/*
===========================================================================
THE NETWORK
===========================================================================
*/

void BG_RotsPack( const rotsData_t *data, const rotsSim_t *sim, int words[ROTS_WIRE_WORDS] ) {
	rotsWire_t	wire;

	(void)data;
	memset( &wire, 0, sizeof( wire ) );
	wire.slot = sim->slot & ( ROTS_MAX_SLOTS - 1 );
	wire.stance = sim->stance;
	wire.airborne = sim->airborne;
	wire.blade = sim->bladesOut != 0;
	wire.critical = sim->critical;
	wire.restart = sim->starts & 1;
	wire.held = BG_RotsVarInt( data, sim, ROTSR_HELD ) != 0;
	wire.charged = BG_RotsVarInt( data, sim, ROTSR_CHARGED ) != 0;
	wire.forceAtStart = sim->forceAtStart;
	wire.varLength = (uint8_t)Com_Clampi( 0, 127, sim->varLength );
	wire.rating = (uint8_t)Com_Clampi( 0, ROTS_RATING_STEPS, (int)( sim->rating * ROTS_RATING_STEPS / 1000.0f + 0.5f ) );
	wire.blendLeft = sim->blendLeft;
	wire.partner = sim->partner;
	wire.yaw = (uint16_t)BG_RotsPackYaw( sim->yaw );
	wire.force = (uint16_t)( sim->force + 0.5f );
	wire.ticks = (uint16_t)Com_Clampi( 0, ROTS_WIRE_TICKS, sim->ticks );
	wire.frame = sim->blendLeft > 0 ? sim->cursor : sim->frame;
	BG_RotsPackWire( &wire, words );
}

rotsCompare_t BG_RotsCompare( const rotsData_t *data, const rotsSim_t *mine, const int words[ROTS_WIRE_WORDS] ) {
	int	own[ROTS_WIRE_WORDS], i;

	BG_RotsPack( data, mine, own );
	for ( i = 0; i < ROTS_WIRE_WORDS && !( ( own[i] ^ words[i] ) & 0xFFFF ); i++ ) {
	}
	if ( i == ROTS_WIRE_WORDS ) {
		return ROTSCMP_SAME;
	}
	if ( ( ( own[0] ^ words[0] ) | ( own[4] ^ words[4] ) | ( ( own[2] ^ words[2] ) & ~ROTS_WIRE_TICKS ) ) & 0xFFFF ) {
		return ROTSCMP_REBUILD;
	}
	return ROTSCMP_CORRECT;
}

static void Place_Frame( rotsPlayer_t *player, float frame, int blendLeft ) {
	rotsSim_t	*sim = player->run->sim;
	int			number;

	Seek_Frame( player, (int)frame );
	for ( number = Next_Step( player, -1 ); number >= 0; number = Next_Step( player, number ) ) {
		rotsStride_t	stride;

		Stride_Of( player, number, &stride );
		if ( stride.kind != ROTSSTEP_TWEEN && ( frame - stride.first ) * ( frame - stride.last ) <= 0.0f ) {
			Enter_Step( player, number );
			sim->cursor = frame;
			break;
		}
		if ( ( abs( stride.next - stride.last ) == 1 || stride.next < 0 ) && ( frame - stride.last ) * stride.way > 0.0f
			&& ( frame - stride.last ) * stride.way < 1.0f ) {
			Enter_Step( player, number );
			sim->cursor = (float)stride.last;
			sim->inPhase = sim->lastRan = 1;
			sim->phase = ( frame - stride.last ) * stride.way;
			break;
		}
	}
	sim->frame = frame;
	sim->blendLeft = (int16_t)blendLeft;
	sim->blend = (int16_t)Q_max( sim->blend, blendLeft );
	sim->lastFrame = blendLeft > 0 ? ROTS_NO_FRAME : (int16_t)sim->cursor;
}

// The network rounds it; what rounds to the same stays as it is.
static float Exact_Force( const rotsSim_t *sim, const rotsWire_t *wire ) {
	return wire->force == (uint16_t)( sim->force + 0.5f ) ? sim->force : wire->force;
}

static void Write_Wire( rotsRun_t *run, const rotsWire_t *wire ) {
	rotsSim_t		*sim = run->sim;
	rotsPlayer_t	player;

	if ( Player_Begin( &player, run ) && Next_Step( &player, -1 ) >= 0
		&& BG_RotsPackFrame( sim->frame, sim->blendLeft ) != BG_RotsPackFrame( wire->frame, wire->blendLeft ) ) {
		Place_Frame( &player, wire->frame, wire->blendLeft );
	}
	sim->ticks = wire->ticks;
	sim->force = Exact_Force( sim, wire );
	sim->rating = wire->rating * 1000.0f / ROTS_RATING_STEPS;
	if ( BG_RotsPackYaw( sim->yaw ) != wire->yaw ) {
		const float	was = sim->yaw;
		const float	now = BG_RotsAngle( wire->yaw * ( 360.0f / 65536.0f ) );

		// Want_Own_Dir copies the heading. If that copy survives a correction,
		// an idle Turn_To can steer back to the mispredicted angle every tick.
		// Keep any independently requested destination and turns in progress.
		if ( sim->stickYaw == was ) {
			sim->stickYaw = now;
			if ( sim->wantYaw == was ) {
				sim->wantYaw = now;
			}
		}
		if ( sim->yawBefore == was ) {
			sim->yawBefore = now;
		}
		sim->yaw = now;
	}
}

void BG_RotsCorrect( const rotsData_t *data, rotsSim_t *sim, const int words[ROTS_WIRE_WORDS] ) {
	static rotsEnv_t	nobody;
	rotsWire_t			wire;
	rotsRun_t			run;

	BG_RotsUnpackWire( words, &wire );
	Run_Begin( &run, data, sim, &nobody, NULL );
	Write_Wire( &run, &wire );
}

/*
The state anew. What the packed values leave out comes from the newest state that is known:
	of the same start, not later than the values: it goes on, only the code of the frames since then runs
	of the same start, but later: the sequence starts again and runs its code up to the frame
	of another start: so too, and the start frame, the length of the blend and the state are guessed
*/
typedef struct known_s {
	rotsSim_t	sim;			// the newest state
	qboolean	same;			// the same start has made both
	int			gone;			// ticks since then, less than 0 = it is of a later tick
	int			start;			// frame
	int			blend;
	qboolean	early;			// a state starts its sequence before the play list runs in the same tick, everything else after it
} known_t;

static void Read_Known( const rotsData_t *data, const rotsSim_t *sim, const rotsWire_t *wire, int64_t tick, known_t *known ) {
	const rotsSeq_t	*seq = BG_RotsSeq( data, sim->cls, wire->slot );

	known->sim = *sim;
	known->same = (qboolean)( sim->slot == wire->slot && ( sim->starts & 1 ) == wire->restart );
	known->gone = (int)( tick - sim->tick );
	known->early = (qboolean)( seq && !Flags_Have( seq->flags, ROTSQ_ATTACK ) );
	if ( known->same ) {
		known->start = sim->startFrame;
		known->blend = sim->blend;
	} else if ( wire->blendLeft > 0 ) {
		known->start = (int)wire->frame;
		known->blend = wire->blendLeft + wire->ticks + known->early;
	} else {
		known->start = 0;
		known->blend = Q_min( wire->ticks + known->early, 2 );		// nearly every link blends, and much code waits for frame -1
	}
}

// The newest state is of the very same moment: only switches differ.
static qboolean Same_Moment( const known_t *known, const rotsWire_t *wire ) {
	const rotsSim_t	*old = &known->sim;

	return (qboolean)( known->same && old->ticks == wire->ticks
		&& BG_RotsPackFrame( old->blendLeft > 0 ? old->cursor : old->frame, old->blendLeft ) == BG_RotsPackFrame( wire->frame, wire->blendLeft ) );
}

static void Write_Switches( const rotsData_t *data, rotsSim_t *sim, const rotsWire_t *wire ) {
	sim->partner = wire->partner;
	sim->airborne = wire->airborne;
	sim->critical = wire->critical;
	sim->varLength = wire->varLength;
	sim->force = Exact_Force( sim, wire );
	sim->forceAtStart = wire->forceAtStart;
	BG_RotsSetVarInt( data, sim, ROTSR_HELD, wire->held );
	BG_RotsSetVarInt( data, sim, ROTSR_CHARGED, wire->charged );
}

// The code of the ticks in which the clip has waited, until "left" of them are to come.
static void Repeat_Wait( rotsPlayer_t *player, int left ) {
	while ( player->run->sim->blendLeft > left ) {
		player->run->sim->tick++;
		Windows_Step( player->run->sim );
		Wait_Step( player );
	}
}

// The code of the frames from one to another, each with its step, so that windows, blades and switches are right again.
static void Repeat_Code( rotsPlayer_t *player, int step, int frame, int lastStep, int lastFrame ) {
	rotsRun_t		*run = player->run;
	rotsStride_t	stride;
	int				last;

	for ( ; step >= 0; step = Next_Step( player, step ) ) {
		Stride_Of( player, step, &stride );
		last = step == lastStep ? lastFrame : stride.last;
		for ( ; ( last - frame ) * stride.way >= 0; frame += stride.way ) {
			Windows_Step( run->sim );
			BG_RotsSetVarInt( run->data, run->sim, ROTSR_FRAME, frame );
			Run_Pass( run, player->seq->pass[ROTSP_FRAMES], ROTSP_FRAMES );
			Run_Pass( run, Step_Of( player, step )->block, ROTSP_COUNT + step );
		}
		if ( step == lastStep ) {
			return;
		}
		frame = stride.next;
	}
}

// The same from the beginning of the list.
static void Repeat_List( rotsPlayer_t *player, int lastStep, int lastFrame ) {
	const int		first = Next_Step( player, -1 );
	rotsStride_t	stride;

	Stride_Of( player, first, &stride );
	Repeat_Code( player, first, stride.first, lastStep, lastFrame );
}

static qboolean Lies_Before( rotsPlayer_t *player, int step, int frame, int otherStep, int otherFrame ) {
	rotsStride_t	stride;

	Stride_Of( player, step, &stride );
	return (qboolean)( step < otherStep || ( step == otherStep && ( otherFrame - frame ) * stride.way > 0 ) );
}

static void Go_On( rotsPlayer_t *player, const known_t *known, const rotsWire_t *wire ) {
	const rotsSim_t	*old = &known->sim;
	rotsSim_t		*sim = player->run->sim;
	const qboolean	again = (qboolean)( wire->ticks < Q_min( old->ticks + known->gone, ROTS_WIRE_TICKS ) );	// the list has begun anew since then
	int				next = (int)old->cursor, last = old->step, frame;
	rotsStride_t	stride;

	Repeat_Wait( player, wire->blendLeft );
	Place_Frame( player, wire->frame, wire->blendLeft );
	frame = (int)sim->cursor;
	if ( wire->blendLeft > 0 ) {
		return;
	}
	if ( old->lastFrame == ROTS_NO_FRAME && wire->ticks <= old->blend && frame == next ) {
		sim->lastFrame = ROTS_NO_FRAME;		// not one frame has been asked yet
		return;
	}
	Stride_Of( player, old->step, &stride );
	next += old->lastFrame == next ? stride.way : 0;
	if ( again ) {
		while ( Next_Step( player, last ) >= 0 ) {
			last = Next_Step( player, last );
		}
		Stride_Of( player, last, &stride );
		Repeat_Code( player, old->step, next, last, stride.last );
		Repeat_List( player, sim->step, frame );
		sim->loops++;
	} else if ( !Lies_Before( player, sim->step, frame, old->step, next ) ) {
		Repeat_Code( player, old->step, next, sim->step, frame );
	}
}

// Where a sequence of which only the number of its ticks is known has started: at the beginning, or so much before the present
// frame, as no frame lasts longer than a tick.
static void Likely_Start( rotsPlayer_t *player, int ticks, int *step, int *frame ) {
	const rotsSim_t	*sim = player->run->sim;
	const int		most = (int)( ticks * Q_max( sim->speed * sim->playSpeed, 1.0f ) );
	rotsStride_t	stride;

	Stride_Of( player, sim->step, &stride );
	if ( ticks < ROTS_WIRE_TICKS && ( (int)sim->cursor - stride.first ) * stride.way > most ) {
		*step = sim->step;
		*frame = (int)sim->cursor - most * stride.way;
		return;
	}
	*step = Next_Step( player, -1 );
	Stride_Of( player, *step, &stride );
	*frame = stride.first;
}

static qboolean Start_Again( rotsRun_t *run, rotsPlayer_t *player, const known_t *known, const rotsWire_t *wire, int64_t tick ) {
	rotsSim_t	*sim = run->sim;
	rotsLink_t	link;
	int			step, frame;

	memset( &link, 0, sizeof( link ) );
	link.slot = wire->slot;
	link.target = -1;
	link.blend = (int16_t)known->blend;
	link.start = (int16_t)known->start;
	if ( known->same ) {
		link.speed = sim->playSpeed;
		sim->slot = ROTS_NONE;				// it has not ended: no leave pass
	}
	sim->nextBlend = sim->nextStart = -1;
	sim->tick = tick - wire->ticks;			// so that the start pass draws the same random numbers
	sim->force = Q_max( sim->force, wire->forceAtStart * 500.0f );		// and finds what it has paid since
	if ( !Start_Sequence( run, &link ) || !Player_Begin( player, run ) || Next_Step( player, -1 ) < 0 ) {
		return qfalse;
	}
	step = sim->step;
	frame = (int)sim->cursor;
	Repeat_Wait( player, wire->blendLeft );
	Place_Frame( player, wire->frame, wire->blendLeft );
	if ( known->same ? wire->ticks <= known->blend && sim->frame == frame : wire->ticks + known->early == 0 ) {
		sim->lastFrame = ROTS_NO_FRAME;		// not one frame has been asked yet
	} else if ( wire->blendLeft <= 0 ) {
		if ( !known->same ) {
			Likely_Start( player, wire->ticks, &step, &frame );
		}
		if ( Lies_Before( player, sim->step, (int)sim->cursor, step, frame ) ) {
			Repeat_List( player, sim->step, (int)sim->cursor );
		} else {
			Repeat_Code( player, step, frame, sim->step, (int)sim->cursor );
		}
	}
	sim->loops = 1;
	return qtrue;
}

// What the code of the sequence does not say, or says only once.
static void Keep_Known( rotsSim_t *sim, const rotsSim_t *old ) {
	sim->rootBefore[0] = old->rootBefore[0];
	sim->rootBefore[1] = old->rootBefore[1];
	sim->homing = old->homing;
	sim->wantYaw = old->wantYaw;
	sim->turnRate = old->turnRate;
	sim->turnSide = old->turnSide;
	VectorCopy( old->slide, sim->slide );
	sim->slidePower = old->slidePower;
	sim->slideTicks = old->slideTicks;
	sim->slideDone = old->slideDone;
	sim->lastSlot = old->lastSlot;
	sim->liftTicks = old->liftTicks;
	sim->lift = old->lift;
	sim->held = old->held;
	sim->heldTicks = old->heldTicks;
	if ( BG_RotsHasFlag( sim, ROTSQ_FALLING ) ) {
		sim->gravity = old->gravity;		// of the state
	}
	if ( old->loops > ( old->startFrame > 0 ) ) {		// nobody can tell how often the code of a loop has run
		sim->loops = old->loops;
		sim->speed = old->speed;			// so too: the stick sets it
		memcpy( sim->vars, old->vars, sizeof( sim->vars ) );
	}
}

// The rest of the turn and of the way toward the target.
static void Homing_Later( rotsRun_t *run, int gone ) {
	rotsHoming_t	*homing = &run->sim->homing;
	rotsOther_t		self, other;

	if ( !gone || homing->target < 0 ) {
		return;
	}
	if ( homing->left < homing->ticks || homing->ticks > gone ) {		// else the script orders it anew in every tick
		homing->left = (int16_t)( homing->left - gone );
	}
	if ( homing->left <= 0 || !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, homing->target, &other ) ) {
		homing->target = -1;
	} else if ( homing->turn != 0.0f ) {
		homing->bearing = Bearing( self.origin, other.origin );
		homing->turn = BG_RotsAngle( homing->bearing + homing->offset - run->sim->yaw );
	}
}

// The network has the velocity of the whole body. In the air it is the script's and that of the clip.
static void Velocity_Later( rotsRun_t *run ) {
	rotsSim_t		*sim = run->sim;
	const float		scale = BG_RotsSize( run->data, sim ) * ROTS_TICKS;
	rotsOther_t		self;
	vec3_t			way, step;
	float			turn;

	sim->launched = 0;
	if ( !sim->airborne ) {
		if ( !sim->ownFriction ) {
			VectorClear( sim->velocity );
		}
		return;
	}
	if ( !BG_RotsSelf( run, &self ) ) {
		return;
	}
	VectorScale( self.velocity, 1.0f / ROTS_UNIT, sim->velocity );
	if ( sim->rootMoves && sim->blendLeft <= 0 && sim->clip != ROTS_NONE ) {
		BG_RotsRootDelta( run->data, sim->clip, Q_max( sim->frame - sim->speed, 0.0f ), sim->frame, way, &turn );
		Turned( way[0] * scale, way[1] * scale, sim->yaw, &step[0], &step[1] );
		sim->velocity[0] -= step[0];
		sim->velocity[1] -= step[1];
	}
}

static void Moves_Later( rotsRun_t *run, const known_t *known ) {
	rotsSim_t	*sim = run->sim;
	const int	gone = known->same ? known->gone : 0;

	sim->clipTicks = (int16_t)( known->same ? Q_max( known->sim.clipTicks + gone, 0 ) : sim->ticks + 1 );
	Homing_Later( run, gone );
	if ( sim->slideTicks ) {
		sim->slideDone = (int16_t)Q_max( sim->slideDone + gone, 0 );
		if ( sim->slideDone >= sim->slideTicks ) {
			sim->slideTicks = sim->slideDone = 0;
		}
	}
	Velocity_Later( run );
}

qboolean BG_RotsRebuild( const rotsData_t *data, rotsSim_t *sim, const rotsEnv_t *env, const int words[ROTS_WIRE_WORDS], int64_t tick ) {
	static const rotsPad_t	idle = { 0 };
	rotsWire_t				wire;
	rotsRun_t				run;
	rotsPlayer_t			player;
	known_t					known;

	BG_RotsUnpackWire( words, &wire );
	Read_Known( data, sim, &wire, tick, &known );
	Run_Begin( &run, data, sim, env, NULL );
	run.pad = &idle;
	run.silent = 1;
	Write_Switches( data, sim, &wire );
	if ( Same_Moment( &known, &wire ) ) {
		Write_Wire( &run, &wire );
		sim->tick = tick;
		return qtrue;
	}
	if ( known.same && known.gone >= 0 && Player_Begin( &player, &run ) && Next_Step( &player, -1 ) >= 0 ) {
		Go_On( &player, &known, &wire );
	} else if ( !Start_Again( &run, &player, &known, &wire, tick ) ) {
		*sim = known.sim;
		return qfalse;
	} else if ( known.same ) {
		VectorCopy( known.sim.velocity, sim->velocity );
		Keep_Known( sim, &known.sim );
	} else {
		VectorCopy( known.sim.velocity, sim->velocity );
	}
	sim->tick = tick;
	Write_Wire( &run, &wire );
	Write_Switches( data, sim, &wire );
	Moves_Later( &run, &known );
	sim->starts = ( sim->starts & ~1 ) | wire.restart;
	if ( !known.same ) {
		run.settles = 1;
		Run_Handler( &run, ROTSH_RULES );		// which state has started it
	}
	sim->numQueued = 0;
	return qtrue;
}
