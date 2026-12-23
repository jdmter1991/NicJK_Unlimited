# Test programs for the fighters of Revenge of the Sith, without the engine. Not part of the normal build:
#	cmake -S tests/rots -B <folder> [-DROTS_SANITIZE=ON]		the programs are in <folder>/bin
# rots_replay plays one fighter from recorded input, duel plays two or more with hits and blocks, bots plays the computer
# fighters of the game (ai_rots.c). All need a rots.dat, which
# "python tools/rots/rots.py dat" makes from one's own copy of the game, or the made-up one of tools/rots/tests/made_up.py.
cmake_minimum_required(VERSION 3.10)
project(rots_tests C)

option(ROTS_SANITIZE "Build with the address sanitizer" OFF)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(RULES
	"${ROOT}/codemp/game/bg_rots.c"
	"${ROOT}/codemp/game/bg_rots_script.c"
	"${ROOT}/codemp/game/bg_rots_force.c"
	"${ROOT}/codemp/game/bg_rots_rules.c"
	"${ROOT}/codemp/qcommon/q_shared.c"
	"${ROOT}/shared/qcommon/q_color.c"
	"${ROOT}/shared/qcommon/q_math.c"
	"${ROOT}/shared/qcommon/q_string.c"
)

# the headers of the game want the file that the build of the engine makes; nothing of it is used here
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/made/qcommon/q_version.h" "")

foreach(PROGRAM rots_replay duel bots)
	add_executable(${PROGRAM} ${PROGRAM}.c ${RULES})
	target_include_directories(${PROGRAM} PRIVATE "${ROOT}/codemp" "${ROOT}/shared" "${ROOT}/lib/cJSON/include"
		"${CMAKE_CURRENT_BINARY_DIR}/made")
	target_compile_definitions(${PROGRAM} PRIVATE _GAME _CRT_SECURE_NO_WARNINGS)
	set_target_properties(${PROGRAM} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin$<0:>")		# for every configuration
	if(MSVC)
		target_compile_options(${PROGRAM} PRIVATE /W4 /wd4100)
		if(ROTS_SANITIZE)
			target_compile_options(${PROGRAM} PRIVATE /fsanitize=address /Zi)
		endif()
	else()
		target_compile_definitions(${PROGRAM} PRIVATE "ARCH_STRING=\"${CMAKE_SYSTEM_PROCESSOR}\"")
		target_compile_options(${PROGRAM} PRIVATE -Wall -Wextra -Wno-unused-parameter -ffp-contract=off)
		target_link_libraries(${PROGRAM} PRIVATE m)
		if(ROTS_SANITIZE)
			target_compile_options(${PROGRAM} PRIVATE -fsanitize=address,undefined -g)
			target_link_options(${PROGRAM} PRIVATE -fsanitize=address,undefined)
		endif()
	endif()
endforeach()
