# Native block ownership (Revenge of the Sith)

Some saber systems have a block button of their own as part of the game they reproduce - Star Wars: Episode III,
Revenge of the Sith (2005) is the first planned. Such a system must keep its own block exactly as the original:
its input, state, animations, timing and consequences.

`BG_SaberBlockInputPolicy()` (bg_pmove.c) says which code owns the block input for the selected system:

- `SABER_BLOCK_INPUT_SHARED` - the universal Manual Block Button (`BG_ManualBlockHeld`, `BG_ManualBlockCmd`) and
  the system's adapter in its block decision. Every current system.
- `SABER_BLOCK_INPUT_NATIVE` - the system's own. `BG_ManualBlockHeld` is then always false: the shared state
  (`userInt3`) stays 0, the shared stance and adapters never act, and `cg_manualBlock` / `g_manualBlock` do not
  touch the system. The system reads the same physical key (`BUTTON_BLOCK`) itself, or an input of its own if the
  original game's controls need one, and keeps all of its block state in its own fields.

A ROTS system returns `SABER_BLOCK_INPUT_NATIVE` while it is selected. Switching between it and another system
needs no clean-up of the shared state, which is rebuilt every frame; the ROTS system clears its own state when it
is switched off.

NicJK has no ROTS system yet (the ROTS references in the code today are only the ROTS-style SFX saber looks).
