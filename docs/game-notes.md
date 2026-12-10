# Game facts NineBall is built on (game build 1.0.2.1)

Read from the game executable's code (static disassembly, nothing run or changed). They hold for the
image with time stamp `0x6AF783D4` and size `0xB06D000` only; the plugin checks both, plus five
pieces of code byte for byte, before it reads anything, and turns 9-ball off if any differs.
Nothing here has been seen running yet: the first in-game log confirms or corrects it.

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

## Not known

The game's pool script could not be read (the script archive is not in a readable form), so its
rules, turn handling, AI shot choice and reaction to moved balls are unknown until seen in play.
