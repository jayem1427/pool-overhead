# NineBall

9-ball for the pool minigame, with a choice of 8-ball or 9-ball every time a game of pool starts.

It's a [VISE](https://github.com/letilav0/VISE) plugin (`.asi`), built against VISE 0.3.2 (ABI 1.1)
for game build 1.0.2.1 under LarpCity (Windows).

**Status: built and loaded in VISE's offline host, not yet played in the game.** The plugin is
written from the game's code, not from watching it run, and the game's own 8-ball script still runs
under a 9-ball game. Read [Known limits](#known-limits) before judging it; the first game's
`vise.log` settles the open points.

## What it does

- **The choice.** When a game of pool starts at a table near you, the game's hint box asks
  *8-ball or 9-ball?* Nothing chosen in 8 seconds, or the break taken first: 8-ball, and the plugin
  only watches and writes to the log. It can never hold up a normal game.
- **The rack.** For 9-ball the balls 1 to 9 are put in a diamond: the 1 in front on the foot spot,
  the 9 in the middle, the others in a random order. The balls 10 to 15 are taken off the table
  (the game keeps them below the bed, out of play) and put back out if the game returns them.
- **The referee.** After every shot the plugin reads the game's own record of it and calls it by
  the WPA 9-ball rules, in the hint box and in `vise.log`:
  - the lowest ball on the table must be the first ball the cue ball hits;
  - after that hit, a ball must go down or some ball must touch a cushion;
  - the cue ball must not go down;
  - a foul is ball in hand for the other player;
  - a ball down on a legal shot keeps the table;
  - the 9 down on a legal shot (on the break or by a combination too) wins the rack;
  - the 9 down on a foul goes back on the foot spot (or the nearest free place behind it).

## Controls

| | Pad | Keyboard |
|---|---|---|
| 8-ball | D-pad left, then confirm | `8` |
| 9-ball | D-pad right, then confirm | `9` |
| Confirm | L3 (left stick click) by default | - |

A DualSense (USB or Bluetooth) is read from its own reports and an Xbox pad through XInput, shared
with the game, and only while the choice is on screen. R3 and B are never used.

## Install

1. Install [VISE](https://github.com/letilav0/VISE/releases) beside your runner's exe (for larp, `bin\`).
2. Copy `NineBall.asi` and `NineBall.ini` (from `bin` after building) into VISE's `plugins\` folder.
3. Start the game. `vise.log` shows `NineBall: 1.0.0 loaded: ...` once it's in.

## Settings (`NineBall.ini`)

| Section | Key | Default | What it does |
|---|---|---|---|
| `game` | `mode` | `ask` | `ask` = choose each game, `8` = always 8-ball, `9` = always 9-ball |
| `game` | `prompt_seconds` | `8` | How long the choice stays open (3 to 30); then 8-ball |
| `game` | `confirm_button` | `l3` | `l3`, `l1`, `r1`, `create` (View/Back), `dpad_up`, `dpad_down` |
| `game` | `key_8ball`, `key_9ball` | `0x38`, `0x39` | Keys that choose at once (virtual-key codes), `0` = none |
| `game` | `table_distance` | `4.0` | A pool game is yours when its table is within this many metres |
| `nineball` | `random_rack` | `1` | `0` = the balls 2 to 8 always in the same places |
| `nineball` | `swap_8_and_9` | `0` | Workaround: the black 8-ball plays the 9, the striped 9 plays the 8 (see below) |
| `nineball` | `hud` | `1` | `0` = nothing on screen, `vise.log` only |
| `nineball` | `rest_ms` | `800` | A shot is over when nothing has moved for this long |
| `debug` | `log_8ball_shots` | `1` | Also log every shot of 8-ball games (nothing is changed) |
| `debug` | `log_script_threads` | `1` | Log the name hashes of scripts that started with the pool game |
| `debug` | `verbose` | `1` | Log every ball placed and every event of every shot |

## Known limits

The plugin controls where the balls stand and reads what happened. It does not control the game's
pool script, which could not be read and still plays 8-ball underneath. So:

- **Turns, fouls and ball in hand are the game's, not 9-ball's.** The game decides who shoots next
  and when the cue ball may be placed, by its 8-ball rules. The plugin announces the 9-ball call;
  when the two disagree you have to play on by the plugin's call yourself (against yourself or a
  friend passing the pad that works; against the game's AI it does not).
- **The plugin does not know whose shot it is**, so it says "the shooter" and keeps no score.
- **The AI opponent plays 8-ball.** It will aim at "its" group, not at the lowest ball; the plugin
  will call those shots fouls.
- **The win.** The plugin announces the rack won; the game shows its own win/lose screen only by
  its own rules, most likely when the black 8-ball goes down. If the game ends the match when the
  8 is potted in mid-rack, set `swap_8_and_9 = 1`: the black ball then stands in the middle of the
  rack as the money ball and the striped 9 counts as the 8, so the game's end and the 9-ball end
  fall on the same ball.
- **The balls 10 to 15** are off the table for the physics, but the game's script was not told
  they were pocketed. What it makes of that (ball counts on screen, groups) is not known.
- **Not implemented:** the push-out, three consecutive fouls, the break's four-balls-to-a-cushion
  rule, balls jumped off the table (counted as down).
- **Not yet seen in the game:** whether the hint box shows during the minigame, whether D-pad
  left/right or L3 do something of their own in the minigame (change `confirm_button`, or use the
  keys), whether other characters' pool games near you are picked up, and how the game reacts to
  the moved balls. `vise.log` records all of it.
- **Game build 1.0.2.1 only.** On any other build the plugin says so in `vise.log`, leaves the game
  alone and plays 8-ball.

It never writes to the game's memory. It reads it (after checking the build), and changes ball
positions only through the game's own `MISC::_SET_POOL_BALL_POSITION`, never the cue ball.
[docs/game-notes.md](docs/game-notes.md) has the details.

## Build

Needs the Visual Studio 2022 Build Tools (C++ workload) and VISE's Developer SDK (header-only).
Set `VISE_SDK` to the SDK folder (the one with `include\vise.h`), or put it in `vise-sdk\` here, then:

```
build.cmd          -> bin\NineBall.asi, bin\NineBall.ini
tests\run.cmd      -> the rack and rule tests (no game needed)
```

## Licence

MIT, see [LICENSE](LICENSE).
