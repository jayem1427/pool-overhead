# NineBall

9-ball for the pool minigame: pick 8-ball or 9-ball before the break.

It's a [VISE](https://github.com/letilav0/VISE) plugin (`.asi`), built against VISE 0.3.2 (ABI 1.1)
for game build 1.0.2.1 under LarpCity (Windows).

**Status (1.3.0).** 1.2.1 was played once (log and screen recording): the list menu, the 9-ball rack
and the referee worked, and twice the plugin put the cue ball back after the game had moved it. The
small prompt line of 1.2 was not readable (a small mark near the bottom of the screen). 1.3.0:

- the calls go back to the hint box by default; `hud_style = bottom` tries a line near the bottom
  centre (see [Known limits](#known-limits): not seen in the game yet);
- every shot is put down to you or the opponent, and the calls say whose it was;
- `ai_nine = 1`: when the computer's shot would not hit the lowest ball first, the plugin plays its own
  shot at the lowest ball instead (not seen in the game yet).

Turns, groups and the end of the game are still the game's 8-ball ones, see [Known limits](#known-limits).

## What it does

- **The choice.** A game of pool starts as 8-ball. Before the break you can pick 9-ball from the
  game's own small list menu (the one a fridge or a shop counter opens), which appears with
  *8-Ball* and *9-Ball* and closes by itself after a few seconds, as 8-ball. Once the break is
  hit, the choice is over.
- **The rack.** For 9-ball the balls 1 to 9 are put in a diamond: the 1 in front on the foot spot,
  the 9 in the middle, the others in a random order. The balls 10 to 15 are taken off the table.
  Picking 8-ball again before the break puts the game's own rack back.
- **The referee.** After every shot the plugin reads the game's own record of it and calls it by
  the WPA 9-ball rules, on screen (the hint box, or with `hud_style = bottom` one line near the bottom)
  and in full in `vise.log`. It says whose shot it was (yours or the opponent's: the game makes your
  cue active when your turn begins):
  - the lowest ball on the table must be the first ball the cue ball hits;
  - after that hit, a ball must go down or some ball must touch a cushion;
  - the cue ball must not go down;
  - a foul is ball in hand for the other player;
  - a ball down on a legal shot keeps the table;
  - the 9 down on a legal shot (on the break or by a combination too) wins the rack;
  - the 9 down on a foul goes back on the foot spot (or the nearest free place behind it).

- **The opponent.** With `ai_nine = 1`, at the first moment of each of the computer's shots the plugin
  checks whether its line hits the lowest ball first. If not, it puts the cue ball back where it
  stood and plays its own shot at the lowest ball with the game's `MISC::_HIT_POOL_CUE_BALL`: a
  ghost-ball shot at the best pocket with a clear path, else a full hit on the ball. You may see the
  cue ball jump back a few centimetres as it starts. If no ball is in the way of its line, the
  computer's own shot stands.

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
3. Start the game. `vise.log` shows `NineBall: 1.3.0 loaded: ...` once it's in.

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
| `nineball` | `hud_style` | `hint` | `hint` = the game's hint box, `bottom` = one line near the bottom centre (try-out, falls back to the hint box), `prompt` = the 1.2 prompt line on your character, `log` = `vise.log` only |
| `nineball` | `hud_seconds` | `3.5` | How long a call stays on screen (1.5 to 8) |
| `nineball` | `enforce` | `1` | After a legal 9-ball shot, put the cue ball back where it stopped if the game moved it (below) |
| `nineball` | `ai_nine` | `1` | The computer opponent aims at the lowest ball (above) |
| `nineball` | `rest_ms` | `800` | A shot is over when nothing has moved for this long |
| `research` | `research` | `0` | `1` = research mode (below): a few `probe` lines per shot |
| `research` | `dumps` | `0` | `1` = also write the large dump files of 1.1.0 |
| `research` | `probe_cells` | `0x4415F0,...` | Offsets into the script region whose words the probe lines show |
| `research` | `full_heap_every_snapshot` | `0` | `1` = 18 MB per snapshot instead of only the changes |
| `debug` | `log_8ball_shots` | `1` | Also log every shot of 8-ball games (nothing is changed) |
| `debug` | `log_script_threads` | `1` | Log the name hashes of scripts that started with the pool game |
| `debug` | `verbose` | `1` | Log every ball placed and every event of every shot |

- **The cue ball stays.** After a shot the referee calls legal (not a foul, not the winning 9), if
  the game's 8-ball script then moves the cue ball (to the head spot, behind the head string), the
  plugin puts it back where it stopped with the game's own `MISC::_SET_POOL_BALL_POSITION` on
  slot 0, at most 3 times per shot, and only if no ball stands there. The next reading must show
  the ball there; twice in a game it does not and the plugin stops trying for that game
  (`enforce:` lines in `vise.log`). After a foul the game places the cue ball as it always does,
  which is close enough to ball in hand behind the string. Switch off with `enforce = 0`.

## Known limits

The plugin controls where the balls stand, reads what happened, and (with `ai_nine`) replays the
computer's shot. It does not control the game's pool script, which still plays 8-ball underneath.
What the 1.2.1 recording showed the game doing (details in `docs\game-notes.md`):

- **Turns are the game's.** It passes the turn by its 8-ball rules, whatever the 9-ball call says.
- **Groups.** After the first ball down the game gives out solids and stripes. In a 9-ball rack the
  only stripe is the 9, so if you get stripes, almost every shot of yours is an 8-ball foul to the game
  ("SOLID HIT FIRST", "SOLID POCKETED"): it hands the computer the turn with ball in hand. After a shot
  that 9-ball calls legal, `enforce` puts the cue ball back where it stopped, so the computer plays it
  from there; the turn still goes to the computer.
- **"STRIPE OFF TABLE"** after the break: the game counts the balls 10 to 15 (taken out of play) as
  knocked off the table: a foul by its rules.
- **The end.** The game ends the match by 8-ball rules (in 1.2.1 when the 8 went down). The 9 down on
  a legal shot is announced as the rack won, but the game plays on.
- **Ball in hand after a 9-ball foul** is only there when the game also calls a foul; the plugin cannot
  start the game's "move cue ball" mode.
- **`hud_style = bottom`** is a try-out. The game's own bottom line ("Take your shot", "Wait your
  turn") is a HUD message posted by the pool script; the game's functions for it take an object of the
  script heap, and VISE builds such messages only for Luau scripts, so a plugin cannot post one.
  `bottom` uses the interaction prompt of 1.2 placed at a point in front of the camera that the game's
  own projection puts at the bottom centre, moved with the camera. It carries the prompt's button glyph.
  Whether the game draws it in full there or only as a mark is not known; `hint` is the default.
- **`ai_nine`** acts one tick after the computer's hit (the game's script hits, the simulation moves the
  ball, then the plugin sees it). Its aim does not use spin or position play, and its power is a guess
  from the distances. Not seen in the game yet.
- **Whose shot** is read from the game's "cue active" byte; if a turn of yours ever passes without it,
  that shot would be taken for the computer's (the log says which it took each shot to be).
- **Not implemented:** the push-out, three consecutive fouls, the break's four-balls-to-a-cushion
  rule, balls jumped off the table (counted as down).
- **The list borrows two text labels** (`INTERACT_DEFUSE`, `INTERACT_THREATEN`) while it is open;
  anything else that shows those labels in those seconds shows "8-Ball" / "9-Ball".
- **Game build 1.0.2.1 only.** On any other build the plugin says so in `vise.log`, leaves the game
  alone and plays 8-ball.

It never writes to the game's memory. It reads it (after checking the build), changes ball positions
only through the game's own `MISC::_SET_POOL_BALL_POSITION`, and plays the computer's replaced shots
through the game's own `MISC::_HIT_POOL_CUE_BALL`.
[docs/game-notes.md](docs/game-notes.md) has the details.

## Research mode

`research = 1` is read-only. By default (`dumps = 0`) it adds **probe lines** to `vise.log`: the
words at the offsets in `probe_cells` (into the script region at image RVA `0xABCE1E8`) at the start
of each shot, at its ruling, when the game moves the cue ball and at the end:

```
NineBall: probe shot_start: region 0x2836B0000 | +0x4415F0=3(4.2e-45) +0x5972C4=9(...) ... | <table state>
```

The default cells are candidates from the 1.1.0 dumps (see `docs\game-notes.md`): `+0x4415F0` rose by
one at each of five of six "the game moved the cue ball" events and changed at no other event.

`dumps = 1` brings back the 1.1.0 files in `nineball-research\game-<date>-<time>\` (20 to 60 MB a
game, the game stops for a moment at each snapshot): `index.txt`, the script threads and programs,
`001_found_heap.bin`, `NNN_<event>_diff.txt`. `python -I tools\nbresearch.py events|cells <folder>`
and `disasm <prog_..._code.bin>` read them; the analysis is in `docs\game-notes.md`.

## Build

Needs the Visual Studio 2022 Build Tools (C++ workload) and VISE's Developer SDK (header-only).
Set `VISE_SDK` to the SDK folder (the one with `include\vise.h`), or put it in `vise-sdk\` here, then:

```
build.cmd          -> bin\NineBall.asi, bin\NineBall.ini
tests\run.cmd      -> the rack and rule tests (no game needed)
```

## Licence

MIT, see [LICENSE](LICENSE).
