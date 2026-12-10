# Game facts NineBall is built on (game build 1.0.2.1)

Read from the game executable's code (static disassembly, nothing run or changed). They hold for the
image with time stamp `0x6AF783D4` and size `0xB06D000` only; the plugin checks both, plus five
pieces of code byte for byte, before it reads anything, and turns 9-ball off if any differs.
The pool simulation part was confirmed by the first in-game test (see below); the script runtime part has not been seen running.

## Pool natives (argument layouts from their handlers)

All look the simulation up by id and do nothing if there is no such id.

| Native | Arguments | Notes |
|---|---|---|
| `MISC::_START_POOL_TABLE_SIMULATION` | () -> i32 id | id 0..1023 |
| `MISC::_STOP_SIMULATING_POOL_TABLE` | (i32 sim) | not used by the plugin |
| `MISC::_SET_POOL_TABLE_OBJECT` | (table, i32 sim) | |
| `MISC::_SET_POOL_TABLE_BALL_OBJECT` | (ball, i32 slot, i32 sim) | |
| `MISC::_PLACE_POOL_BALLS` | (i32 sim, bool fromObjects) | false = the built-in triangle rack |
| `MISC::_SET_POOL_BALL_POSITION` | (i32 sim, i32 slot, x and y as two floats in one cell) | world x, y. No check on slot. Object balls are placed as given; velocity zeroed; outside the bed (\|x\| >= 0.683 or \|y\| >= 1.293 in table coordinates) the ball goes to z -0.1835 and is flagged off the table |
| `MISC::_GET_POCKET_POSITION_ON_POOL_TABLE` | (i32 sim, i32 pocket 0..5, out) -> bool | out: 4 floats, 16-byte aligned, world. False for an unknown sim: a safe "does this sim exist" probe |
| `MISC::_HIT_POOL_CUE_BALL` | (i32 sim, f32, f32, two floats in one cell, ped) | sets the hit flag, frame counter to 0 |
| `MISC::_GET_BALLS_HIT_FIRST_BY_BALL` | third argument is a script array it reallocates | never call from a plugin |

The plugin calls only `_GET_POCKET_POSITION_ON_POOL_TABLE`, `_SET_POOL_BALL_POSITION` (slots 1..15
only) and, to undo a rack that did not hold, `_PLACE_POOL_BALLS(sim, false)`.

## Memory layout (read-only use)

- Image RVA `0x9DC5D20`: pointer to `{ sim** list; u16 count; u16 room; i32 counter; i32 lastId }`.
- Simulation (size `0xBD0F0`):
  - `+0x20 + p*0x10`: pocket p in table coordinates (x, y, z, radius 0.069).
  - `+0x5E8`: table object. `+0x608 + i*0x10`: ball object of slot i.
  - `+0x700 + i*0x80`: ball i: `+0x30` position, `+0x40` velocity, `+0x64` pocket (-1 none), `+0x68` on-table byte.
  - `+0x1700 + i*0xBB90`: shot record of ball i: 300 positions, then at `+0x12C0` 300 frames of
    events (0x90 bytes: 4 x position, 4 x velocity with the other ball's index in the fourth value,
    4 x type: -1 none, 0 cushion, 1 ball, 2 pocket), frame count at `+0xBB80`.
  - `+0xBD020..`: table right, forward, up, origin (world = origin + right*x + forward*y + up*z).
  - `+0xBD0A0` power, `+0xBD0A4` cue heading, `+0xBD0C8` id, `+0xBD0CC` frame counter (0 at a hit,
    +1 per simulated update, stops at 299), `+0xBD0DC` aiming enabled, `+0xBD0DD` hit pending, `+0xBD0DE` cue active.
- Table coordinates: x across, y along, origin mid-bed. Head spot (0, +0.6465), foot spot (0, -0.6465).
  Ball radius 0.0355. Pockets: (±0.645, ±1.261) and (±0.695, 0).
- The simulation steps while a hit is pending or aiming is disabled, so the frame counter also runs
  outside shots; it is the reset to 0 that marks a hit.
- When the simulation pockets a ball it also raises a game event. Moving a ball out of play with
  `_SET_POOL_BALL_POSITION` does not, so the game's 8-ball script may still count the balls 10..15
  as on the table. Unverified what it makes of that.

## Seen in the game (first test, 1.0.0)

- The memory layout above read correctly: 16 balls, the opening rack at the listed places, pocket 0
  from the native and from memory equal to the millimetre.
- `_SET_POOL_BALL_POSITION` moved the object balls and took 10..15 out of play as described.
- The frame counter (`+0xBD0CC`) is -1 before the first shot and restarts at every hit (-1 -> 1,
  later 127 -> 1). That restart is what the plugin takes as "a shot was played".
- The hit-pending byte (`+0xBD0DD`) was never seen set at a script tick: not usable.
- Ball velocities keep their last value when the simulation stops stepping: not usable to tell
  whether the balls are at rest. The plugin compares positions.
- Shot events: frame 0 holds contacts between balls that touch in the rack; the cue ball's first
  `ball` event names the ball it hit (the "other" field is a ball slot).
- After a break that pocketed two balls, the game's script put the cue ball back on the head spot.
- No new script thread starts with a pool game (6 threads before and after).

## The script runtime (static analysis; nothing of this section has been seen running)

The game does not use the old one-thread-per-script machine. Scripts are programs of bytecode run
by an interpreter; script objects live in a garbage-collected heap; a few threads host everything.

### Threads

- Image RVA `0x9DF7858`: pointer to an array of thread pointers; `u16` count at RVA `0x9DF7860`.
- Thread object: `+0x270` (and `+0x278`) program, `+0x2A8` pointer to a 0x2058-byte block,
  `+0x2B0` / `+0x2B4` handles of script objects it runs, `+0x2B8` name hash (= program `+0x10`),
  `+0x2E0` / `+0x2E8` start arguments, `+0x344` state byte (4, 5, 6 = ending, 7 = dead), `+0x348` id
  (0 = free slot). Vtable at RVA `0x6308290`: `[1]` start with a program, `[3]` update.
- Thread by id: open-addressing table at RVA `0x98C1848` (16-byte entries: id, pointer), mask from
  the count at RVA `0x98C1840`.

### Programs

- Program object: `+0x10` name hash, `+0x14` kind (the thread code treats `<= 2` and `> 2`
  differently), `+0xE8` base of the bytecode, `+0x144` count and `+0x148` pointer of a table of
  24-byte entries (other programs or types it refers to).
- The script store (RVA `0x9DD7BC8`): `+0x38` entries, `+0x40` entry size, `+0x60` in-use bits. Name
  hash to slot: buckets at RVA `0x9DD7C58` (count at `0x9DD7C60`), nodes `{hash, slot, next}` at RVA
  `0x9DD7C48`. The first pointer of an entry leads to an object with the program's id at `+0x10`;
  whether that object is the program itself is not settled (research mode dumps it).

### Memory

- RVA `0xABCE178`: pointer to a 2 MB region; RVA `0xABCE1E8`: pointer to a 16 MB region with a card
  table at RVA `0xABCE1F8` (one byte per 512 bytes). Every store of a pointer into the 2 MB region
  marks a card of the 16 MB region: a young and an old generation of a script heap. Script
  objects, and so the pool game's own variables, live there. Research mode calls them heap A and B.

### The interpreter (RVA `0x3DE2550`)

- Run state (`rbp`): `+0x08` thread, `+0x10` state, `+0x48` current call frame, `+0x70` locals,
  `+0x90` top of the value stack (8-byte cells, grows up).
- Call frame (0x38 bytes): `+0x00` instruction pointer, `+0x08` program, `+0x10` value stack at
  entry, `+0x18` / `+0x20` locals. A call sets the instruction pointer to program `+0xE8` + offset.
- An instruction is a 16-bit opcode followed by its operand bytes. The handler is
  `table[(opcode * 0x3315) & 0xFFFF]`, table at RVA `0x6553900`, 530 entries (487 different
  handlers), so opcode = handler number * 0x843D (mod 65536).
- The operand bytes are scrambled: the interpreter takes the 8 bytes after the opcode and
  computes `((byte[i] XOR key[i]) * 0x6D) AND 0xFF` with key `85 94 A7 B6 C1 D0 E3 F2`; handlers
  read their operands from the result.
- `tools\opcodes.json` lists, for every handler: its number, opcode value, address, how many
  operand bytes it takes and which of them it reads. The lengths were derived by following each
  handler to the place where it fetches the next instruction: 468 are certain, 40 are jumps
  (a 1- or 4-byte relative offset, taken as relative to the start of the operands), 2 are
  conditional forms, 20 are calls, returns and switches whose length is a guess. No handler has a
  name yet; the first instructions of each are in the file.
- Natives are called through a table, not by address from compiled code; the program or its
  tables are expected to hold the natives' hashes or handler addresses, which is how research mode
  recognises the pool game's programs.

## What the 1.1.0 dumps showed (one 9-ball game, 15 shots, offline analysis)

- **Programs.** `prog_<hash>_obj.bin` is the program object; `+0xE8` is the code base (object + 0x180),
  `+0xF0` the end of the code, `+0x148` / `+0x144` a table of 24-byte entries `{object pointer, u64
  with the program hash in the low half, ...}` (other programs it refers to; e.g. 9866AF61 lists 48391B87,
  B407AF85, ...). Tables follow the code (for 9866AF61 at object + 0xF990). The `_code.bin` files run to
  the end of the memory region, so most of each file is not code.
- **The opcode table does not decode cleanly.** `nbresearch.py disasm` starts plausibly (runs of the same
  handler with operands stepping by 8 look like frame-local accesses) but stops at the first call, return or
  switch: after 0x130, 0xFD, 0x224 and 0x14DB bytes in the four programs, because the lengths of the
  20 "flow" handlers are guesses. It cannot be used to find the pool script until those lengths are known.
- **The pool program was not identified.** None of the 4 programs behind the 5 running threads (5B5EEFFE,
  71BD9CF7, DA956BAB, 9866AF61), nor the 14 others in the store, holds any of the 10 pool native
  hashes (searched as 8 bytes and as either half, in every dump). Natives are therefore not called by hash
  from the parts of the programs that were dumped: the native tables are elsewhere or in another form.
  No new program or thread appeared with the pool game, so the pool game may be a part of a program that
  was already running (one of the five threads) rather than a script of its own.
- **Heap.** The two region pointers (RVA `0xABCE178`, `0xABCE1E8`) held the same address, so "heap A" and
  "heap B" are the same memory: offsets `A+x` and `B+x` are into one 16 MB region (only 0xFB0000 of it
  readable). Whether its address is the same from run to run is not known.
- **Candidate cells** (offsets into that region, 30 snapshots, 6 of them "the game moved the cue ball"):
  `+0x4415F0` rose 0 to 5 at 5 of the 6 cue-ball moves and changed at no other snapshot (looks like a count
  of ball-in-hand placements; unchanged at the move that put the ball at (-0.494, +0.984)); `+0x5972C4` rose
  with every shot (0 to 22: a shot or frame count); `+0x512EA0`, `+0x54415C`, `+0x507F78`, `+0x3A8F74`
  toggled 0/1 or 0/2 at the cue-ball moves and at other snapshots too (turn or phase flags). Thousands of other cells change
  between shots (animation, UI), the snapshots are taken at moments chosen by the plugin and not by the
  script, and no pointer chain from a thread to any of them is known: so none of them is written. 1.2.0
  logs them (probe lines) around every shot to see whether they follow the game's turn.
- **The game's rulings.** Its own 8-ball logic moved the cue ball to the head spot (0, +0.646) or to a place
  behind the head string after shots that the 9-ball referee called legal (shots 4, 9, 13, 16, 19, 24 of the
  game), and after the referee's fouls too.

## Written by the plugin (1.2.0)

- `MISC::_SET_POOL_BALL_POSITION` on slot 0, only to put the cue ball back where a legal shot left it
  (`enforce = 1`). The handler looks the slot up like any other and was documented with "no check on slot", but the
  cue ball was never set by a plugin before: the next reading must show it in place (within 5 mm), else the
  plugin stops for the game. Not yet seen in the game.
- The small line on screen: `PLAYER::_REGISTER_STANDALONE_INTERACTION` (definition `0x86466347`, the player,
  zero vectors, offset flag on), `VISE::_SET_INTERACTION_PROMPT_TEXT`, `PLAYER::_GRANT_INTERACTION`,
  `PLAYER::_UNREGISTER_STANDALONE_INTERACTION` after `hud_seconds`. This build has no text drawing, subtitle or
  help-text natives that a plugin can call safely; VISE's `vise.ui.on_hud` is Luau only.

## Not known

- Which program is the pool game, where its variables are, and what they mean (see above: not found).
- Whether the bytecode of a program is one block starting at `+0xE8`, and how long it is: the
  dump takes everything up to the end of the memory region (at most 4 MB).
- The scripts on disk could not be read (the archive is not in a readable form).
