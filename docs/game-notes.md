# Game facts NineBall is built on (game build 1.0.2.1)

> Written for NineBall (now Pool+'s 9-ball feature, `src\nineball\`); `NineBall:` log lines are `Pool+ 9-ball:`
> lines since Pool+ 3.0, and `nineball_hud` is `scripts\poolplus_hud.luau`.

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
| `MISC::_HIT_POOL_CUE_BALL` | (i32 sim, f32 heading, f32 power, strike offset x/y in one cell, ped) | handler RVA `0x3E891B0` -> `0x3EAEA90` -> `0x39084A0`: stores power at `+0xBD0A0`, heading at `+0xBD0A4`, offset times a constant at `+0xBD090`, sets hit pending `+0xBD0DD`, clears the 16 shot records, frame counter to 0. The ped only sets a flag byte (0 for a null handle) passed on to `0x39085D0` |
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
- Cushions (measured, 1.3.0 session): the cushion events of the shot records put a ball's centre at
  |x| 0.57-0.58 on the long cushions (63 events) and |y| 1.19-1.20 on the short ones (29 events),
  logged to two decimals; a few lower values are fast balls caught a frame early, 0.62-0.63 are in
  pocket jaws. `src\nineball\aim.hpp` uses 0.578 and 1.193 as the lines a ball's centre turns at: a 2:1 bed of
  about 1.23 x 2.46 m between the cushion noses. The ±0.683 / ±1.293 "on the table" bounds are the
  simulation's off-table test, not the cushions.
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

## Written by the plugin (1.2.0 to 1.4.0)

- `MISC::_SET_POOL_BALL_POSITION` on slot 0, only to put the cue ball back where a legal shot left it
  (`enforce = 1`). The handler looks the slot up like any other and was documented with "no check on slot", but the
  cue ball was never set by a plugin before: the next reading must show it in place (within 5 mm), else the
  plugin stops for the game. Seen working in 1.2.1 after shots 1, 4, 9 and 11.
- `MISC::_HIT_POOL_CUE_BALL` (1.3.0, `ai_nine = 1`): on the tick the plugin first sees a hit by the
  computer (frame counter 1 to 3, no object ball moved yet, cue ball within 0.3 m of where it stood) whose
  line does not reach the lowest ball first: `_SET_POOL_BALL_POSITION(sim, 0, start)` then
  `_HIT_POOL_CUE_BALL(sim, heading, power, 0/0, null ped)`. The next reading must show that heading and
  power, or after two misses it stops for the game. Seen working in 1.3.0 (shots 16, 18, 20, 22). 1.4.0 plays
  it whenever the computer's line does not reach the lowest ball first (see `src\nineball\aim.hpp`).
- 1.4.0: a 4 KB page of its own (`VirtualAlloc` at a fixed address) for the shot calls, read by
  `scripts\nineball_hud.luau`; with `trap = 1`, the debug registers of the process's threads.
- The small line on screen: `PLAYER::_REGISTER_STANDALONE_INTERACTION` (definition `0x86466347`, the player,
  zero vectors, offset flag on), `VISE::_SET_INTERACTION_PROMPT_TEXT`, `PLAYER::_GRANT_INTERACTION`,
  `PLAYER::_UNREGISTER_STANDALONE_INTERACTION` after `hud_seconds`. This build has no text drawing, subtitle or
  help-text natives that a plugin can call safely; VISE's `vise.ui.on_hud` is Luau only.

## Seen in the game (second test, 1.2.1; log and a 10 fps screen recording)

One 9-ball game of 15 shots against the computer, then the game ended its simulation.

| Shot | By | 9-ball call | The game (screen) | Cue ball after |
|---|---|---|---|---|
| 1 break | you | legal, nothing down | "STRIPE OFF TABLE" (red tag), then "Wait your turn" | game moved it to (+0.21,+0.87); plugin put it back |
| 2 | opponent | foul (hit the 6) | "Solid pocketed" feed, "STRIPES ASSIGNED" (you are stripes) | stays |
| 3 | opponent | foul (hit the 7) | nothing; then "Take your shot" | stays |
| 4 | you | legal, 1 down | "SOLID POCKETED", "SOLID HIT FIRST" (red tags) | head spot; plugin put it back |
| 5 | opponent | legal | | stays |
| 6 | you | foul (hit the 4) | "SOLID POCKETED", "SOLID HIT FIRST" | behind the head string (-0.45,+0.78) |
| 7 | opponent | legal, 2 down | "Solid pocketed" | stays |
| 8 | opponent | foul (hit the 8) | "8-BALL HIT FIRST" (tag with a person icon) | head spot; "MOVE CUE BALL" for you |
| 9 | you | legal, 3 down | "SOLID POCKETED", "SOLID HIT FIRST" | head spot; plugin put it back |
| 10 | opponent | foul (hit the 7) | | stays |
| 11 | you | legal | "SOLID HIT FIRST" | head spot; plugin put it back |
| 12-14 | opponent | 12 foul, 13 legal, 14 legal | (recording on the desktop) | |
| 15 | you | legal, 8 down | the game ended its simulation right after | |

- **Turns.** The game passes the turn by its 8-ball rules. Red tags are your fouls, tags with a
  person icon the opponent's; the bottom-centre line says "Take your shot" or "Wait your turn".
- **Groups.** You got stripes: every shot of yours on a solid is a game foul, ball in hand to the
  computer (the cue ball to the head spot or behind the head string).
- **Balls 10-15** out of play count as "STRIPE OFF TABLE" (a foul) after the break.
- **Whose shot.** The cue-active byte (`+0xBD0DE`) rose before each of your shots (1, 4, 6, 9, 11,
  15) and never before the computer's. That is how 1.3.0 tells them apart.
- **Probe cell `+0x4415F0`** (script region) went 0 to 6: +1 after each of your shots that the game
  called a foul (1, 4, 6, 9, 11) and +1 at shot 15 (game over). Not after the computer's foul at shot
  8. `+0x512EA0` stayed 1; `+0x5972C4` and `+0x54415C` were unreadable (region at `0x2836B0000`).
- **The cue heading** (`+0xBD0A4`, the hit native's heading) is in degrees in table coordinates and
  points along the cue towards the player: the cue ball travels at `atan2(dy, dx) = heading - 180`.
  Shots 1, 2, 4 and 6 (first-tick movement against the logged heading) agree within a degree.
  Power ran 1.65 to 3.65 on normal shots, 5.47 on the break.
- **The prompt line** (1.2.1 `hud_style = prompt`) was readable when you stood at the table (it is
  drawn at your character) and shrank to a small red mark while aiming.

## The bottom-centre line (static analysis)

- The game's own line ("Take your shot", "Wait your turn", "Hold L2 to aim...") is drawn by the pool
  script through the HUD message system. `HUD::_PLAY_HUD_MESSAGE_00..12` (handlers at RVA
  `0x44C1670` + `0xC0 * n`) take one argument: a pointer to an object in the script heap (the handler
  checks it against the young region at RVA `0xABCE178` and marks the card table), passed to
  `0x44F2860`. A plugin cannot make such an object without VISE's script-heap support, which VISE
  keeps for Luau (`vise.gameui.hud`, message types 0, 1, 3, 4, 6, 7, 8, 11, 12; the core logs
  `game ui surfaces: hud=ready`). Which type is the bottom line is not known.
- `HUD::_SET_CUSTOM_UI_MESSAGE_HASH` and `_SET_CUSTOM_MESSAGE_LABEL` call slots `0x68` and `0x70` of a
  UI object at RVA `0x9E24DA0` (29 code references); not followed further.
- The label route (lending the label that holds "Take your shot", as the list menu lends
  `INTERACT_*`) needs that label's hash; the text store (`DOES_TEXT_LABEL_EXIST` -> `0x1CD5270` ->
  `0x375D280` -> `0x37580D0`, banks at RVA `0xAB44480`, count at `0xAB4449C`) was not decoded far
  enough to find it.
- 1.3.0's `hud_style = bottom` therefore uses the interaction prompt at a world point in front of the
  camera, checked with `HUD::GET_HUD_SCREEN_POSITION_FROM_WORLD_POSITION` to land near (0.5, 0.84) of
  the screen. Not seen in the game.

## Seen in the game (third test, 1.3.0; log and recording game3.mkv)

- **Whose shot** came out alternating you / opponent as the game played it.
- **ai_nine's take-over works.** Shots 16, 18, 20 and 22: the plugin put the cue ball back and called
  `_HIT_POOL_CUE_BALL`; the next reading showed its heading and power at frame 1 ("our shot is being
  played"). The cue ball had already moved 0.1-0.2 m by then (the game's hit and ours in one frame).
- **But it gave up five times** (shots 2, 4, 8, 10, 13): its only fallback was a full hit on the ball's
  centre, and when another ball was on that line the opponent's 8-ball shot stood ("first ball on our
  line: slot 7"). 1.4.0 replaces this with the chooser in `src\nineball\aim.hpp`; replayed on the ball positions
  logged before those five shots it picks a straight partial hit (shots 2, 4, 10) or a one-cushion kick
  off the +x cushion (shots 8, 13); for the other six of the computer's shots it picks a pot.
- **`hud_style = bottom`** (interaction prompt in front of the camera) was not readable either.

## Showing text: what a plugin can reach (VISE 0.3.2 as installed)

- The game's own notices and HUD messages are built by VISE's core (`game ui surfaces: hud=ready (types
  0,1,3,4,6,7,8,11,12)`) and handed only to `vise-luau.asi` (`vise_luau_set_gameui_bridge`, called by the
  core). `vise_core.dll` exports nothing else for it; Luau sees it as `vise.gameui` (`notice(kind, title,
  body, picture, seconds, answers)`, kinds tip/toast/banner/big/card/choice -> HUD types 4/11/0/1/12/7).
  Which kind is drawn at the bottom centre is not known.
- `vise_luau_queue_source` (exported by `vise-luau.asi`) returns 7 (`unavailable`) while the plugin
  watches a scripts folder: its first check is the "watching" flag at state `+0x1F0`, set by
  `vise_luau_watch_directory`, and the tick reads queued source only when that flag is clear. VISE's
  README says the same (queue source *or* watch a folder). This install watches `bin\scripts`, so a
  plugin cannot hand Luau a script that way.
- `vise.memory.read(address, size)` checks only that the address is a whole number in range, then
  reads with `VirtualQuery` / `ReadProcessMemory`: any readable memory of the process, including a page a
  plugin allocated. That is the 1.4.0 channel: the plugin allocates one page at the first free one of
  0x4E4E42000000, 0x5E4E42000000, 0x6E4E42000000, 0x3E4E42000000 and the companion script polls it.
- VISE's own natives (`vise_core.dll`): `VISE::_SHOW_HINT`, `_SET_TEXT_LABEL`, `_CLEAR_TEXT_LABEL`,
  `_SET_INTERACTION_PROMPT_TEXT`, `_ADD_TEXT_MESSAGE`. None posts a HUD message.
- The overlay (`vise.ui.on_hud` with `draw_text`, any size and place on screen): bound only by the core's
  DX12 ImGui overlay, which `vise.ini` turns off here (`enable_overlay=false`, logged at start).
  `vise-menu` has its own D3D11 overlay and does not bind the Luau UI bridge. Turning the core overlay on
  would mean an ImGui frame every rendered frame, and whether its DX12 hook draws at all under LarpCity
  (which `vise-menu` reaches through D3D11) is not known. Not used.

## The trap (1.4.0, `trap = 1`; run once in the game, see below)

- Hardware execute breakpoints on the handlers (image RVAs) `0x3E891B0` `_HIT_POOL_CUE_BALL`, `0x4464590`
  `STAT_POOL_GAME_ENDED`, `0x3E84D40` `GET_BALL_FIRST_CONTACT_EVENT`, `0x3E86940`
  `GET_NUMBER_OF_BALL_CUSHION_HITS` (from research.hpp's table, which the 1.1.0 index.txt files list as
  handler addresses). Before arming: research mode's seven code checks, and each address must follow
  padding (CC/C3/90).
- DR0-DR3 / DR7 (L0-L3, execute, length 1) are set on every thread of the process by a worker thread that
  suspends one thread at a time. A thread whose DR7 already has local or global bits for slots 0-3 that
  are not ours is left alone. Set again 10 s and 60 s after the first time, for threads that started
  since.
- The vectored exception handler (first in the chain) takes only single-step exceptions at one of the
  four addresses; it sets RF and continues. For a caller (return address on top of the stack) not seen
  before it copies the registers, unwinds the chain with `RtlLookupFunctionEntry`/`RtlVirtualUnwind`
  (falling back to the return address on the stack where there is no unwind data), copies 32 stack
  words, and looks for the interpreter's run state: a register among rbp, rbx, rsi, rdi, r12-r15 whose
  `+0x08` is one of the script thread objects (read from the thread array before arming); then `+0x48`
  frame, frame `+0` ip, `+8` program, program `+0x10` hash, `+0xE8` code, and 64 bytes of bytecode at
  ip - 16. After 20000 hits a hitting thread drops its breakpoints. With the trap disarmed, a breakpoint
  left on some thread is cleared on that thread at its first hit.
- Tested outside the game with dummy functions and a fake run state in rbp (worker, handler, unwinding,
  dedup, dump files, disarm). Not known: whether the game's threads keep debug registers (the emulator
  could reset thread contexts), whether the game image has unwind data registered (if not, the chain is
  the stack's top return address only and the stack copy has the rest), and whether the interpreter
  calls natives with the run state still in rbp.

## What the trap showed (1.4.0 in the game, `trap-20261209-230056`) and the decode (1.5.0, offline)

- The trap worked: the game's threads keep their debug registers and the interpreter calls natives with
  its run state in rbp. 16 `HIT_POOL_CUE_BALL` hits in a 12-shot game: one per shot from the pool script
  plus the plugin's 4 own replays. Opponent shots came with strike offset (0, -0.1).
- **1.4.0 dedup bug:** every native call of every script returns to the same place
  (`game+0x3DE7511`, after `call r15` in the interpreter's native-call handler), and the key
  `(return address << 2) | slot | 1` made slots 0/1 and 2/3 share keys. So all script callers of a
  native collapsed into one, and `STAT_POOL_GAME_ENDED`'s caller was never written. 1.5.0 keys on the
  script's ip: `(ip << 3) | slot << 1 | 1`.
- **The pool rules are program `0x9EDAAB12`** (it ran inside the thread of program `0xDA956BAB`; 1.1.0
  saw it in the script store but did not dump it). Its `MISC::_HIT_POOL_CUE_BALL` call is at code
  `+0x17AF69` in a function at `+0x17AF15` (4 argument cells, 2 locals). Argument 0 is an object; the
  function reads its heading at `self+8+0x114` (fmod 360), a pointer at `+0x260` (then `+0x40`, the sim
  id) and the ped at `+0x248`. `GET_NUMBER_OF_BALL_CUSHION_HITS` is called at `+0x8E8BB` in a function at
  `+0x8E850`. First-hit decisions use `MISC::_GET_NUMBER_OF_BALLS_HIT_FIRST_BY_BALL` (handler
  `0x3E869A0`) and `_GET_BALLS_HIT_FIRST_BY_BALL` (`0x3E84DA0`). The function at `+0x8E904` is a
  16-way switch returning rack positions.

### Bytecode (all instruction lengths now known; `tools\opcodes.json`)

- An instruction is a u16 opcode, handler = `(opcode * 0x3315) & 0xFFFF`, then operand bytes decoded as
  `((b ^ key[i]) * 0x6D) & 0xFF`, key `85 94 A7 B6 C1 D0 E3 F2` (`src\nineball\bytecode.hpp`).
- Native call: handler 139 (opcode `0xCD1F`), 6 bytes: u32 handler RVA, u8 argument cells, u8 return
  cells. The handler gets `rcx` = { u64* args, u64* rets, i32 argc @+0x10, i32 retc @+0x14 }.
- Function entry: handler 131, 1 byte = argument cells << 4 | local cells.
- Calls: 133 (u8 program reference, u32 offset; 5 bytes), 134 (u8, u16; 3). Code offsets count from
  program `+0xE8`. Object calls: 135 (6), 136 (4), 137 (3), 399 (7). Returns: 144, 145 (0), 146 (1).
- Jumps: 156 and 157 unconditional (4 and 1 byte), 38 conditional ones whose length is their offset's
  width; target = start of the operand + offset. Switch: 158 (8 bytes: u32 count, u32 table offset into
  the data at program `+0xF0`; targets relative to the operand start; default falls through).
- Object fields: 407 load i32 at `obj+8+u16`, 408 load a pointer, 404 load u8, 436 store. An object's
  first 8 bytes are its type; its size is the u16 at type `+0x70`.
- Others: 140 (4), 141 (5), 142 (2), 127 (5), 400 (6), 130 (1), 370 (1), 378 (2), 459 (7: a store into
  another program's statics through program `+0x158`), 467 (0), 468 (1), 505 (16, a tail call; its
  second 8 bytes decode with the key at `0x146178EF0`).
- Interpreter run state (in rbp): `+0x08` thread, `+0x18` statics of the running instance, `+0x20` their
  program object, `+0x48` call frame, `+0x70` locals, `+0x90` value-stack top. Call frame (0x38 bytes):
  `+0` ip (at a native call: the instruction's address), `+8` program, `+0x10` argument cells, `+0x18`
  locals.
- Program object: `+0x10` hash, `+0xE8` code, `+0xF0` end of code / start of data, `+0x144` count and
  `+0x148` table of references (24 bytes each), `+0x158` statics pointer.
- `MISC::_HIT_POOL_CUE_BALL`'s arguments (8-byte cells): sim (i32), heading (f32), power (f32), strike
  offset (two f32 in one cell), ped (two cells). Its handler reads them at `+0x3E891F3`, after its argc
  check, and only stores them in the sim.
- `tools\nbnatives.py` names native handlers by the hash each handler stores on its error path
  (`48 B9 <hash> 48 89 08`), mapped to its function through `.pdata`: 6851 named, `tools\natives.json`.
  `tools\nbresearch.py window <caller file>` decodes a trap window with natives named.

### The intercept (1.5.0, `ai_intercept = 1`; not run in the game yet)

At `MISC::_HIT_POOL_CUE_BALL`'s first instruction the exception handler acts only if all of these
hold: not the plugin's own call (its thread id is set around the call); a run state in a register; its
program's hash is `0x9EDAAB12`; the 10 bytes at the script's ip decode as a native call of handler
`0x3E891B0` with 6 arguments and no return; the context says argc 6, retc 0; the arguments sit at the top
of that script's value stack; the plugin has a plan for this sim (published by the tick with a sequence
counter when the balls rest and no cue of the player's was active since the last shot); the sim's id
still matches; the player's cue byte (`+0xBD0DE`) is 0; every ball is within 3 mm of where the plan was
made and no ball came or went; and the call's own heading does not reach the lowest ball first. Then it
writes heading and power into argument cells 1 and 2 and zeroes cell 3 (strike offset). Its code checks
(five, `trap.hpp kIcSigs`) are made before arming; any mismatch and the 1.4 replay alone is used.

## The pool script's rule variables (1.6.0; mapped offline from the 1.5.1 trap)

Material: the 1.5.1 trap of an 8-ball game (`trap-20261210-001500`: `watch.txt` with 3 games, block
files) and of a 9-ball game (`trap-20261210-002528`: the program dump `prog_9EDAAB12_code.bin`,
2641328 bytes, and block files; its `watch.txt` was still held open by the game), read against the whole
program, decoded with `tools\opcodes.json` (the scratch decompiler printed every function involved).
Offsets are raw, from the object's start; the script's field operand is the offset minus 8 (an object's
first 8 bytes are its type).

### The objects

- **Player** (one per side, 0x2D8 bytes): the self of the script's `MISC::_HIT_POOL_CUE_BALL` call
  (code+0x17AF69). In the 8-ball session `0x283AF14B8` (you) and `0x283AF1178` (the opponent).
- **Game** (0x268 bytes): player `+0x278`. `0x283C14B78` in the 8-ball session; the self of
  `STAT_POOL_GAME_ENDED` (code+0x19AC5F) and of the first-contact check (code+0x150E45).
- **Table settings** (0x1A8 bytes): game `+0x220`; the same object as player `+0x268` (corrected in 1.7.0; 1.6 wrote `+0x270`).
- **Ball table**: settings `+0x38`, a script array: `+0x08` count (16), `+0x10` entry size, entries from
  `+0x28` (handler 155 indexes it with a bounds check). Entry `+0x10` group, `+0x14` state.

### The cells

| Object | Offset | Type | Meaning | How it is known |
|---|---|---|---|---|
| game | `+0x160` | ptr | the opponent (computer) | watch: constant; = the second player |
| game | `+0x168` | ptr | the shooter | watch: flips between the two players at every turn change of the 8-ball game (events 2, 5, 19, 25, 29, 33, 37, 42); written only at 0x177C01 / 0x1785C8 (1775F9) with the other player (02B494) |
| game | `+0x170` | ptr | you | constant; compared with the shooter before GET_PLAYER_INDEX |
| game | `+0x0DC` | u32 | flags: bit 5 foul, bit 6 legal pot, bit 7/8 a solid/stripe went in on the open table, bit 9 legal break done, bit 14 trick-shot bonus, bit 18 groups given out, bit 27 shot in motion | set/clear sites decoded (below); watch: 0x28828800 before the break (no bit 9, no bit 18) |
| game | `+0x0A4` | u8 | game over | watch: 0 -> 1 at the end of both games; read at code+0x193BF1 before the end-of-shot ruling |
| game | `+0x0EC` | i32 | the winner's player index | -1 at the start; written by 19A8D5 (the 8 down) and 19AB16 (the end) |
| game | `+0x0D4` | i32 | balls down in this visit | reset to 0 at each turn change |
| game | `+0x1E4` | u32 | 19C518's wait timer (1 s, while the script's messages play) | registered at code+0x19C773 |
| game | `+0x200` | u32 | the 30 s turn timer 1787F5 registers when it has ruled (a new handle each ruling) | registered at code+0x178927 |
| player | `+0x168` | i32 | group: `0x69744F73` open, `0x9EF7DC81` solids, `0x72E737B3` stripes, `0x2A13D29A` on the 8 | watch: you open -> stripes and the opponent open -> solids at event 7 of the 8-ball game; the opponent -> on the 8 at event 64; both on the 8 at the end of the 9-ball game; written at 0x15086E/0x15088E/0x1508D7/0x1508F7 (15078B) |
| player | `+0x138` | i32 | fouls | the 9-ball game ended 8 (you) / 1; +1 on the script's foul path |
| player | `+0x140` | i32 | shots | +1 in the hit function (code+0x17AFFD) |
| player | `+0x260` | u8 | player index | compared with PLAYER::GET_PLAYER_INDEX; copied to the winner cell |
| settings | `+0x7C` | i32 | the game kind: `0x931B0408` 8-ball (also `0x5C3F6CAF`, `0x90AE36D7`: other modes) | 1.5.1 settings block: `0x931B0408`; 69 comparisons in the program |
| ball entry | `+0x10` | i32 | the ball's group (as the player's, cue `0x5D613117`) | 14FE71 compares it with the shooter's group; 19A689 picks "CUE/SOLID/STRIPE OFF TABLE" by it |
| ball entry | `+0x14` | i32 | `0xF1434A31` on the table, `0x31474B47` down, `0xC12C2C84` off the table ("settled off"; any ball) | 19C9D8 writes "down" when a ball drops and ignores balls not "on the table"; 19B8E9 at rest (code+0x19C1D9) writes "off the table" for a ball "on the table" outside the table's script area, then calls 19A689 (1.6 notes called this value "the 8 settled": wrong, corrected in 1.7.0) |

### What the script does with them (decoded)

- **A ball drops**: callback 19C9D8(game, ball) (registered by 19382B with the settings object). Ball
  not "on the table": return. Ball 0: a "scratch" message. **Ball 8: 19A8D5** (below). Any other:
  102CC5 (only without bit 18: sets bit 6, and bit 7 for a solid / bit 8 for a stripe) then 14FE71
  (only with bit 18: bit 6 if the ball's group is the shooter's or the shooter is open, else bit 5
  "wrong group" with its message).
- **A ball leaves the table**: callback 19A689(game, ball): bit 5 and "CUE/SOLID/STRIPE OFF TABLE" by
  the ball's group; ball 8: the shooter loses (foul count +1, winner = the other, game over).
- **Wrong first contact**: callback 150CF1: bit 5 and its message.
- **The break**: 16C087(game, legal): legal sets bit 9; illegal sets bit 5 and clears bits 9, 18, 29.
- **The 8 drops** (19A8D5): before a legal break (no bit 9): the shooter wins. Else the shooter wins if
  his group is not open and none of his group's balls is still "on the table", else he loses (foul
  count +1, bit 5, 19AB16 at once). The win path writes winner = shooter's index, then game over = 1,
  nothing else.
- **The balls stop** (19382B, every frame while bit 27): max speed (+0xC0) <= 0.005 and game over 0:
  clear bit 27, call 19C518, which waits for the script's messages and the AI (a 1 s timer) and then
  calls **1787F5**: 1500A8 (commentary), **15078B** (bit 18 set: nothing; else bit 7 -> the shooter
  solids, the other stripes, bit 18; bit 8 the reverse; both: neither), then **1775F9**: bit 5 -> the
  foul path (foul count +1, ball in hand, the shooter = the other player); else bit 6 -> the same player
  again; else the shooter = the other player. Then bits 5 and 6 are cleared.
- **Game over set when the balls stop**: no ruling; the end runs (19B8E9 -> 19AB16): with bit 5 (and
  the 8 not "settled") the win goes to the other player; `STAT_POOL_GAME_ENDED(hash, won, ?, quit)` with
  won = winner is you.

### The takeover (1.6.0, `src\nineball\takeover.hpp`)

| When | Cell | Written | Why |
|---|---|---|---|
| each hit (breakpoint on `HIT_POOL_CUE_BALL`, before the ball moves) and each tick | both players `+0x168` | open | no group, no wrong-group foul (14FE71 legal for every ball) |
| same | game `+0xDC` | bit 18 set | 15078B and 102CC5 never give out groups |
| same | ball 8 entry `+0x14` | down (if on the table) | 19C9D8 ignores the black ball: no 19A8D5, the 8 is a normal ball |
| same | balls 10-15 entries `+0x10` | on the 8 (if solid/stripe) | the "off the table" message is no longer "STRIPE" |
| each tick while bit 27 (shot in motion) | game `+0xDC` | bits 5/6 by the 9-ball ruling of the shot so far | 1775F9 passes / keeps the turn and gives ball in hand by them |
| the 9 down, legal so far | game `+0xEC`, then `+0xA4` | the shooter's index, 1 | the script's own "legal 8" end; bit 5 kept clear so 19AB16 does not hand the win over |
| a foul after that, before the balls stop | game `+0xA4`, `+0xEC` | 0, the old winner | the game goes on; the plugin re-spots the 9 |

Checks before any write: program hash `0x9EDAAB12`; 12 code windows (`kSigs`: the pocket dispatch, the
group check, the bit 18 skips, the bit 5/6 tests, the rest check, the end cells) byte for byte; the
layout (`readView`): both players of one type pointing back at the game, the shooter one of them, groups
among the four, indexes distinct, game over 0/1, kind 8-ball, 16 ball entries of a plausible size,
every group and state one the script uses. Each write is a compare-and-swap from the value just read.
`tests\rules_test.cpp` decodes the windows and checks their meaning, and runs the checks and writes on
a model of the objects.

Not proven offline: that the HUD reads well with both players open all game; that the script's
"move cue ball" follows bit 5 in every case (seen for its own fouls in 1.2.1); that nothing else reads
the 8's entry in a way that matters (its ball tracker may show the 8 down); the exact frame order of the
plugin's tick against the script's rest check.

### 1.7.0: the review, checked against the bytecode

Each point of the review of 1.6 was read again in the decoded program (code offsets below; the helper
scripts' output, the three traps of 2026-12-10). Verdicts and what 1.7.0 does:

- **F1 (verified, narrower than reported).** 19B8E9, when the balls stop: every ball "on the table" that
  is outside `_IS_POINT_IN_SCRIPT_AREA` is set "off the table" (code+0x19C1D9) and 19A689(game, slot)
  runs: bit 5 and "X OFF TABLE". The parked balls 10-15 were "on the table": a foul after the break in
  both 9-ball traps (flags 0x28828800 -> 0x20828A20 at the first ruling, after a legal break). It hits
  the first rest only (then they are "off the table"), i.e. the break. 19A689 picks the ball by slot,
  so 1.6's group write (10-15 "on the 8") changed nothing. 1.7.0 sets their state to "off the table"
  at the hit, and no longer writes their group. Only 1787F5 and 19AB16 read that state, and only for
  ball 8: the 8 must never be set "off the table" (1787F5 then returns without ruling at all).
- **F2 (verified).** 08E71C (first contact, at rest, after a legal break): the first ball's group is "on
  the 8" and the shooter's is not: 150CF1, a foul (code+0x08E78B). The rack (1393EB) makes ball 8 "on the
  8". 1.7.0 writes the 8's group "solids" (only from "on the 8"); an open shooter is then legal for any
  first ball (code+0x08E7D6).
- **F3 (verified).** The script rules in the frame bit 27 clears (19C518 calls 1787F5 at once) or up to
  seconds later (19C518 waits on a 1 s timer at `+0x1E4` while messages play). 1.6 wrote bits 5/6 only
  while bit 27 was set. 1.7.0 keeps a window open after the rest: every tick it writes the final 9-ball
  bits until the script has ruled: the shooter changed, a new timer at `+0x200`, game over, or a cap
  (1.5 s, 8 s while the wait timer runs). It logs the bits the script had.
- **F4 (verified).** 1.6 counted a ball that left the bed without a pocket as potted; a jumped 9 was a
  win, then 19A689 (bit 5) and 19AB16 gave that win to the other player. 1.7.0: a jumped ball is a foul
  and stays off; a jumped 9 is spotted.
- **F5 (verified; the 8 stays "down").** 19C9D8 sends slot 8 to 19A8D5 whatever its group: an 8 "on the
  table" ends the game by 8-ball rules; "off the table" stops 1787F5. No state is both waited for by the
  rest check (F02BBEC counts only balls "on the table") and ignored by the pocket. So the script does
  not wait for a rolling 8: an 8 that drops after the script has ruled is logged `rules: LATE` (with a
  notice). The cue ball placed by the game on top of the 8 (16BDA8 places clear of balls "on the table"
  only) is moved off by the plugin.
- **F6 (partly verified).** The plugin's re-spot already avoids the cue ball; the real problem is that the
  re-spotted 9 stayed "down"/"off the table" to the script (placement, rest, AI ignore it). 1.7.0 sets it
  "on the table" after the re-spot.
- **F7 (verified).** 19382B (code+0x193AB4): more than 3500 ms into the computer's shot with bit 5 set,
  `F124075(you, 1)` hands you the ball while the balls still move; 19B8E9 also readies the next shooter
  from bits 5/6 while the balls slow down. 1.6 set bit 5 for "nothing hit yet" from the first tick. 1.7.0
  writes fouls the rest of the shot can undo (nothing hit, no cushion, a bad break) only when the balls
  are about to stop (largest speed of the script's balls < 0.10, nothing moved more than 3 mm since the
  last tick); final fouls (scratch, wrong ball first, a ball off the table) at once.
- **F8 (break).** The script's own break check (08E850) always calls the break legal in 9-ball (the 8 is
  "down"); 1.7.0 adds the WPA rule to the plugin's ruling: a ball in or four object balls to a cushion.

18 code windows are now checked (6 added: the first-hit checks, the "off the table" write at rest, 1787F5's
"8 off the table" return, both timers). The takeover is off with `swap_8_and_9 = 1`.

The log lines of 1.7.0 meant to settle what is left in one game:
`rules: hit N` (players, indexes, flags, timers), `rules: balls at the hit/at the rest` (16 entries:
group o/s/t/8/c, state T/D/X), `rules: fact:` (a ball into a pocket or off the bed, ms after the hit),
`rules: shot N: the balls are about to stop` (the speed), `rules: rest:` (each change from the stop until
the script ruled), `rules: rest: closed` (how, with the bits it had), `rules: LATE`, `rules: bih:`,
`rules: nudge`, `rules: ai-bih`, and every failed compare-and-swap with the value found.

### 1.7.1: the first 1.7.0 game

One 9-ball game with 1.7.0 (14 shots) and the session log after it; an adversarial review of the fixes.

- **The computer scratched twice** (shots 9 and 13), both at the 4.2 power cap (1.7.0's power was
  `1.2 * length / max(cos cut, 0.3)`: a 67 degree cut pins it). 1.7.1 simulates each candidate shot: the
  ball motion fitted (scipy, least squares on 154 logged positions of 23 clean shots of the 1.5.1 and 1.7.0
  sessions): 1.255 m/s per power; sliding 3.0 m/s² until rolling (5/7 of the stun speed kept along the
  spin); rolling 0.107 m/s² + 0.172/s × speed; cushions: speed across ×0.897, along ×0.745 (the fit 0.713;
  0.745 matches both logged kicks), spin across ×0.03; balls: restitution 0.952. Pocket mouths from the
  logged cushion contacts: corner 0.045 m, side 0.075 m along the cushion lines. Check in the tests:
  0.114 m rms over 119 points (the stored subset), the 5-cushion kick of shot 7 stops 0.16 m off; shot 13's
  rolling cue ball leaves the 8 at 43.7 degrees (logged ~43; the stun tangent line 24.6). A pot is played
  at the lowest power (0.1 steps) at which it pots and the cue ball stays up at 0.9×, 1× and 1.1×; pots
  that pot only with a scratch are turned down (`N pot(s) turned down` in the plan line).
- **Replay of the 8 computer shots of the 1.7.0 game** (tests, `tests\fit_data.inc`): all 8 planned
  differently, mostly far softer (pots 1.5-1.8 for shots 2, 6, 11, 12, 13; 3.4 for shot 9 against 4.2).
  The model puts 1.7.0's shot 13 cue ball at a pocket mouth; it does not reproduce shot 9's side-pocket
  scratch (the shot was played with offset -0.1 that the model does not use); the new plans keep the
  cue ball up in the model. Shot 7's kick (40.79, hit nothing) misses the 4 in the model too; the new
  kick is 43.97 at 3.2, margin 2.9 degrees. Shot 3's kick (hit the 4 first in the model) becomes a kick
  that reaches the 2.
- **Kicks**: tan(out) ≈ 0.87 tan(in) (shot 3: 19.2 -> 16.9; shot 7: 40.8 -> 36.8); the model gives 36.7
  for shot 7. 1.7.0's 0.2 degree margin was far below the ~4 degree error; 1.7.1 wants 1 degree either
  side in the simulated sweep.
- **Fix 3 as first specified (hold bit 5 to the rest) was dropped** (review item 1, verified): 19C518
  rules in the frame bit 27 clears unless messages are pending (shots 8 and 10 were ruled "before the first
  tick after the rest"), so a foul the script cannot see (the wrong ball first, no cushion) would be lost.
  1.7.1 holds the computer's fouls while its shot is not about to end, and writes them once the largest
  speed is under 0.02 m/s (latched) or the shot will end before 3.5 s at the slowest deceleration
  (0.09 m/s²) with 0.6 s to spare. `rules: ai-hold:` logs a held foul. The keep bit waits with it.
- **Scratch only from a pocket event** (both sides): a cue ball still on the bed with a pocket index and
  no pocket event is not down yet (motion only; at rest the index counts as before).
- **The 8's group leaked** (review item 2, verified in the session log: the second game's first hit read
  "8 sT"; flags 0x20828800, bit 29 kept). The cell written is remembered; at leaving a game and at each
  hit of an 8-ball game it is put back "on the 8" (compare-and-swap from "solids" only). The 8-ball hit
  logs the 16 ball entries once, bit 29 is logged at each hit.
- **The win** (review item 3): written only once the cue ball cannot reach a pocket (off the bed,
  v²/(2·0.09) < distance to the nearest pocket − 0.10 m, or under 0.03 m/s); a foul that undoes it writes
  game over 0 first, then the winner, then bit 5. The "script stopped the shot" line logs 9 down, the cue
  ball's pocket event, game over, bits 5/6 and slot 8's position and speed.
- **A late 9** (item 4): the 9 down after the script ruled with no game over: spotted, the turn stays.
- **Provisional fouls** (item 5): "about to stop" is latched per shot; a withdrawn bit 5 is logged.
- **`rules: bih:`** (item 7): not logged in the first second after a hit; the nudge is unchanged.

New log lines: `rules: ai-hold:`, `the computer's shot is about to end`, `bit 5 withdrawn`, `the win waits
until the cue ball`, `rules: LATE 9`, `rules: 8-ball game: at the hit`, `... ball 8 group solids -> on the 8`,
and the plan line's margin, cue ball rest, risky / near a pocket and turned-down pots.

## Not known

- Whether the 1.7.0 takeover holds in the game in every case (see the two sections above); the speed
  units of the snapshot's velocities (assumed m/s, as the script's 0.005 / 0.125 thresholds).
- Whether the run state's `+0x90` points at the last pushed cell or just past it (the intercept accepts
  both); whether the ped argument tells the player's shots from the computer's.
- Which `vise.gameui` notice kind the game draws at the bottom centre.
- Whether the bytecode of a program is one block starting at `+0xE8`, and how long it is: the
  dump takes everything up to the end of the memory region (at most 4 MB).
- The scripts on disk could not be read (the archive is not in a readable form).

## 1.8.0 (from the 1.7.1 game's log and screen grab; offline)

- **The big grey-purple box.** In the 1.7.1 game the companion script's toast for call 13 ("Opponent: legal, 7
  down, shoots again. On: 8.") was refused by `vise.gameui.notice` with `internal` while the game's camera showed
  the computer's turn (the same refusal as call 2). 1.7.1's script then fell back to `VISE::_SHOW_HINT`, the
  game's hint box: a large dark panel across the lower screen with the title (`9-BALL`) over a rule and the text.
  It logged the refusal only once (`once("refused_toast")`), so call 13's fallback left no `nineball_hud` line.
  1.8.0: the script retries the notice every 0.5 s for 6 s and never uses the hint box; the plugin no longer
  falls back to the hint box in `hud_style = luau` either.
- **The computer's own good lines.** Of the computer's 12 shots in that game, 10 were replaced in the call and
  2 were left alone because the game's own aim was already at the lowest ball (both potted). With `[ai]
  difficulty` under 100, `InterceptPlan.always` replaces those too, so every computer shot gets the difficulty's
  error; at 100 they are left alone as in 1.7.1.
- **vise-menu** (the installed `vise-menu.asi`): extension items are actions and toggles only: the Luau JSON
  bridge (`custom_menu.json`, item types `action` / `toggle`) and the C++ table from `vise_menu_get_ext_v1`
  (`vise_menu_register_submenu`, `_action`, `_toggle`, `_unregister_item`, `_unregister_submenu`; not in the
  SDK headers). No slider or value item.
