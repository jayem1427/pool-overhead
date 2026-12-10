# NineBall

9-ball for the pool minigame: pick 8-ball or 9-ball before the break.

It's a [VISE](https://github.com/letilav0/VISE) plugin (`.asi`), built against VISE 0.3.2 (ABI 1.1)
for game build 1.0.2.1 under LarpCity (Windows).

**Status (1.1.0).** In the first in-game test (1.0.0) the 9-ball rack and the reading of shots
worked. The game's own 8-ball rules still run under a 9-ball game: the plugin calls each shot by
the 9-ball rules but cannot yet change whose turn it is or what the game does about fouls. 1.1.0
has a new picker, fixed shot detection, and a research mode that collects what is needed to take
the rules over. None of the 1.1.0 changes has been played yet. See [Known limits](#known-limits).

## What it does

- **The choice.** A game of pool starts as 8-ball. Before the break you can pick 9-ball from the
  game's own small list menu (the one a fridge or a shop counter opens), which appears with
  *8-Ball* and *9-Ball* and closes by itself after a few seconds, as 8-ball. Once the break is
  hit, the choice is over.
- **The rack.** For 9-ball the balls 1 to 9 are put in a diamond: the 1 in front on the foot spot,
  the 9 in the middle, the others in a random order. The balls 10 to 15 are taken off the table.
  Picking 8-ball again before the break puts the game's own rack back.
- **The referee.** After every shot the plugin reads the game's own record of it and calls it by
  the WPA 9-ball rules, in one short line in the hint box and in full in `vise.log`:
  - the lowest ball on the table must be the first ball the cue ball hits;
  - after that hit, a ball must go down or some ball must touch a cushion;
  - the cue ball must not go down;
  - a foul is ball in hand for the other player;
  - a ball down on a legal shot keeps the table;
  - the 9 down on a legal shot (on the break or by a combination too) wins the rack;
  - the 9 down on a foul goes back on the foot spot (or the nearest free place behind it).

## Controls

| | `picker = menu` (default) | `picker = dpad` | Keyboard (both) |
|---|---|---|---|
| 9-ball | down, then A, in the list | D-pad right | `9` |
| 8-ball | A on the first row, B, or wait | D-pad left | `8` |

All of it only before the break. The list uses the game's own menu controls and the game takes no
other input while it is open (at most `menu_seconds`). With `picker = dpad` a DualSense (USB or
Bluetooth) is read from its own reports and an Xbox pad through XInput. R3 and B are never used.

## Install

1. Install [VISE](https://github.com/letilav0/VISE/releases) beside your runner's exe (for larp, `bin\`).
2. Copy `NineBall.asi` and `NineBall.ini` (from `bin` after building) into VISE's `plugins\` folder.
3. Start the game. `vise.log` shows `NineBall: 1.1.0 loaded: ...` once it's in.

## Settings (`NineBall.ini`)

| Section | Key | Default | What it does |
|---|---|---|---|
| `game` | `mode` | `choose` | `choose` = 8-ball unless you pick 9-ball, `8` = always 8-ball, `9` = always 9-ball |
| `game` | `picker` | `menu` | `menu` = the game's list menu, `dpad` = D-pad right/left with no list |
| `game` | `menu_seconds` | `6` | How long the list stays open if you do nothing (2 to 20) |
| `game` | `key_8ball`, `key_9ball` | `0x38`, `0x39` | Keys that choose (virtual-key codes), `0` = none |
| `game` | `table_distance` | `4.0` | A pool game is yours when its table is within this many metres |
| `nineball` | `random_rack` | `1` | `0` = the balls 2 to 8 always in the same places |
| `nineball` | `swap_8_and_9` | `0` | Workaround: the black 8-ball plays the 9, the striped 9 plays the 8 (see below) |
| `nineball` | `hud` | `1` | `0` = no shot calls on screen, `vise.log` only |
| `nineball` | `rest_ms` | `800` | A shot is over when nothing has moved for this long |
| `research` | `research` | `0` | `1` = research mode (below) |
| `research` | `full_heap_every_snapshot` | `0` | `1` = 18 MB per snapshot instead of only the changes |
| `debug` | `log_8ball_shots` | `1` | Also log every shot of 8-ball games (nothing is changed) |
| `debug` | `log_script_threads` | `1` | Log the name hashes of scripts that started with the pool game |
| `debug` | `verbose` | `1` | Log every ball placed and every event of every shot |

## Known limits

The plugin controls where the balls stand and reads what happened. It does not yet control the
game's pool script, which still plays 8-ball underneath. So:

- **Turns, fouls and ball in hand are the game's, not 9-ball's.** The game decides who shoots next
  and when the cue ball may be placed, by its 8-ball rules. The plugin announces the 9-ball call.
  In the first test the game put the cue ball back on the head spot after a break that pocketed
  two balls: that is the game's script, not the plugin.
- **The plugin does not know whose shot it is**, so it says "shoot again" or "turn passes" and
  keeps no score.
- **The AI opponent plays 8-ball.** It aims at its group, not at the lowest ball.
- **The win.** The plugin announces the rack won; the game ends the match by its own rules. If it
  ends when the black 8-ball goes down in mid-rack, `swap_8_and_9 = 1` makes the black ball the
  money ball (in the middle of the rack) and the striped 9 the 8.
- **The balls 10 to 15** are off the table for the physics, but the game's script was not told
  they were pocketed.
- **Not implemented:** the push-out, three consecutive fouls, the break's four-balls-to-a-cushion
  rule, balls jumped off the table (counted as down).
- **Not yet seen in the game (1.1.0):** the list menu during the pool minigame (it is the recipe of
  VISE's own `list_menu_helpers.luau`; whether the pool game minds its input being off for those
  seconds is not known), going back from the 9-ball rack to the 8-ball rack, and research mode.
- **The list borrows two text labels** (`INTERACT_DEFUSE`, `INTERACT_THREATEN`) while it is open;
  anything else that shows those labels in those seconds shows "8-Ball" / "9-Ball".
- **Game build 1.0.2.1 only.** On any other build the plugin says so in `vise.log`, leaves the game
  alone and plays 8-ball.

It never writes to the game's memory. It reads it (after checking the build), and changes ball
positions only through the game's own `MISC::_SET_POOL_BALL_POSITION`, never the cue ball.
[docs/game-notes.md](docs/game-notes.md) has the details.

## Research mode

`research = 1` makes the plugin write, for every pool game, a folder
`nineball-research\game-<date>-<time>\` beside VISE's `plugins\` folder. It only reads.

- `index.txt`: the script threads, the script programs that are loaded and which of them mention
  the pool natives, every file written and the address it came from, and every snapshot with what
  the plugin saw at that moment (shot number, balls on the table, aiming flag, cue ball).
- `prog_<hash>_obj.bin`, `prog_<hash>_code.bin`, `prog_<hash>_at<offset>.bin`: the program object,
  its bytecode, and what the object points to, for the programs that mention pool natives (and
  the object and bytecode of every thread's program and of up to 12 programs that were loaded
  with the pool game).
- `thread_<id>_<hash>_found.bin` / `_end.bin` (+ `_ctx.bin`): the thread objects.
- `001_found_heap.bin`: the script heap (2 MB + 16 MB) when the game was found.
- `NNN_<event>_diff.txt`: the heap cells that changed since the snapshot before. Events:
  `shot_end`, `aiming_on` / `aiming_off`, `cue_on` / `cue_off`, `cue_ball_moved` (the game put the
  cue ball somewhere), `new_rack`, `end`.

The game stops for up to about six seconds when a pool game is found and for a moment at each
snapshot. Expect 20 to 60 MB per game.

`python -I tools\nbresearch.py events <folder>` lists a game's snapshots, `cells <folder>` lists
the heap cells that changed only a few times (the script's own state is among them), and
`disasm <prog_..._code.bin>` lists bytecode. The opcode table (`tools\opcodes.json`) was worked
out from the game's interpreter without a real dump to check it against; opcodes have no names yet.

## Build

Needs the Visual Studio 2022 Build Tools (C++ workload) and VISE's Developer SDK (header-only).
Set `VISE_SDK` to the SDK folder (the one with `include\vise.h`), or put it in `vise-sdk\` here, then:

```
build.cmd          -> bin\NineBall.asi, bin\NineBall.ini
tests\run.cmd      -> the rack and rule tests (no game needed)
```

## Licence

MIT, see [LICENSE](LICENSE).
