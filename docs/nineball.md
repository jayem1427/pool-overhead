# NineBall

> **This is NineBall's README as of 1.8.0**, kept for its version history and the details of the rules
> takeover, the computer opponent and research mode. Since Pool+ 3.0 NineBall is Pool+'s 9-ball feature:
> read `NineBall.asi` / `NineBall.ini` / `scripts\nineball_hud.luau` / `NineBall:` below as `PoolPlus.asi` /
> `PoolPlus.ini` / `scripts\poolplus_hud.luau` / `Pool+ 9-ball:`, the vise-menu page *NineBall (9-ball)* as
> *Pool+*, and `src\` as `src\nineball\`. Installing and building: [the Pool+ README](../README.md).

9-ball for the pool minigame: pick 8-ball or 9-ball before the break.

It's a [VISE](https://github.com/letilav0/VISE) plugin (`.asi`), built against VISE 0.3.2 (ABI 1.1)
for game build 1.0.2.1 under LarpCity (Windows).

**Status (1.8.0).** 1.7.1 played a whole 9-ball game correctly in the game. 1.8.0 is polish:

- **A difficulty for the computer** (`[ai] difficulty`, 0 to 100, default 35; `src\skill.hpp`). 100 is the
  1.7.1 opponent. Below that the computer plays its planned shot as a person would: the aim off by a small
  random angle (larger on thin cuts, long shots and kicks), the power off a little, and now and then a hard
  pot turned down for a plain hit on the lowest ball. A draw that would hit the wrong ball first, nothing,
  or scratch is mostly drawn again with less error, so it still plays the lowest ball first nearly always.
  Below 100 every computer shot is played this way, also when the game's own aim was already at the lowest
  ball. By the shot model over 1200 seeded shots on random tables (`tests\rules_test.cpp`): at 35 it makes
  about 56% of the pots it plans (84% of the easy ones), plays safe on 6%, fouls on about 1.4%; at 70: 78%,
  0.2% fouls; at 0: 41%, 2.6% fouls; at 100: all of them. Each shot's error is an `ai: skill` line.
- **A NineBall page in vise-menu** (F4 / Insert, *Extensions & Custom Menus*, *NineBall (9-ball)*):
  difficulty easier / harder in steps of 5 (press the difficulty row for 35 again), the ball marker and
  the shot calls on or off. Applied at once and saved to `NineBall.ini`. vise-menu offers plugins and
  scripts only buttons and on/off switches, no slider (see [Known limits](#known-limits)).
- **No more big grey-purple box.** The game refuses its notices while its camera shows the computer's
  shot; 1.7.1's script then put the call in the game's hint box (the large panel with a `9-BALL` title).
  1.8.0 tries the small notice again for a few seconds and never uses the hint box.
- **The ball to hit is shown** (`ball_marker`): on your turn in 9-ball a warm light pulses over the lowest
  ball for `marker_seconds` (3) when your turn starts and when that ball changes, then fades out. Never
  on the computer's turn or after the game. Not seen in the game yet.

Built and tested offline; not seen in the game yet.

**1.7.1.** The first 1.7.0 game (details in `docs\game-notes.md`, "1.7.1"):

- **The computer's aim simulates the shot.** Ball motion fitted to the logged shot records (sliding and
  rolling friction, cushions, ball-ball contacts, pocket mouths); the computer plays the lowest power that
  pots, and turns down any plan whose cue ball the model sends into a pocket (1.7.0 scratched twice at the
  4.2 power cap). Kicks are aimed by the simulated path (1.7.0's mirror missed by ~9 cm: a sliding ball
  comes off a cushion narrower than it went in).
- **The computer's fouls** are written when its shot is about to end (19382B hands you the ball early
  when bit 5 is set 3.5 s into its shot), still while the balls move (the script rules in the frame they
  stop). A scratch counts once the cue ball's pocket event happened. A provisional foul, once written,
  stays (1.7.0 flickered).
- **The win on the 9** waits until the cue ball can no longer follow it in; a foul that undoes the win
  clears game over first. A 9 that drops after the script ruled is spotted, the turn as the script gave it.
- **The 8's group** ("solids" in 9-ball) is put back to "on the 8" when the game is left and at the hits of
  an 8-ball game (it leaked into the next game). `rules: bih:` no longer logs the struck cue ball.
- `menu_seconds` defaults to 10.

Built and tested offline (624 checks); not seen in the game yet.

**1.7.0.** 1.6.x never wrote its rules in a game (1.6.0 stood down on the computer's player index,
fixed in 1.6.1). A review of the pool program against the 1.6 design found that its writes would not have
been enough; 1.7.0 fixes each point, read from the bytecode (details and evidence in `docs\game-notes.md`,
"1.7.0"):

- **Balls 10-15 are "off the table" to the script.** They were parked off the bed but stayed "on the table"
  in the script's ball table, so at every rest of the balls the script found them outside the table and
  called a foul ("X OFF TABLE", ball in hand: seen after a legal break in both 9-ball traps). The takeover
  now sets their state to the script's own "off the table" mark.
- **Hitting the 8 first is legal.** The script's first-contact check calls a ball of group "on the 8" hit
  first a foul for a shooter who is not on the 8; the 8's group is now "solids" (the shooter is open, so
  any group is legal).
- **The turn bits after the balls stop.** The script rules in the frame the balls stop, or up to seconds
  later while its messages play; 1.6 wrote only while the shot was in motion. 1.7.0 writes the final 9-ball
  ruling again every tick after the stop until the script has taken it (it sees the script's own ruling
  timer and the shooter change), and logs what the script had when it ruled.
- **Fouls that the rest of the shot can undo** (nothing hit yet, no cushion yet, a break not yet legal) are
  written only when the balls are about to stop: the script hands you the ball early if bit 5 is set 3.5 s
  into the computer's shot, and readies the next shooter while the balls slow down.
- **A ball off the table** (no pocket) is a foul and stays off; the 9 off the table is spotted. 1.6 counted
  a jumped 9 as potted (a win), which the script then handed to the other player.
- **The break**: a ball in, or four object balls to a cushion, else a foul (ball in hand).
- **The re-spotted 9** is "on the table" to the script again, so it is seen when the balls rest and when
  the cue ball is placed. The 8 stays "down" to the script all game (else its drop ends the game by
  8-ball rules); when the game puts the cue ball on top of it, the plugin moves the cue ball off.
- **The log of one game is enough to finish**: `rules: hit`, `balls`, `fact`, `rest`, `bih`, `nudge`,
  `LATE`, `ai-bih` lines (see `docs\game-notes.md`), every write and every failed compare-and-swap with
  the value found. 18 code windows are checked byte for byte before any write.

Built and tested offline (529 checks).

1.6.0: the 1.5.1 trap dumped the pool program (`0x9EDAAB12`) and watched its state in an
8-ball and a 9-ball game; with its bytecode decoded, the script's rule variables are mapped (the map is in
`docs\game-notes.md`). 1.6.0:

- **The rules takeover (`[rules] rules = 1`, now on by default) makes the pool script play 9-ball** in
  9-ball games. It writes a handful of the script's own cells, never its code:
  - at every hit and while the balls rest: both players' group to "open" and the script's "groups given
    out" bit, so no groups are ever assigned and no shot is a wrong-group foul; the black 8's entry in the
    script's ball table to "down", so the script no longer ends the game when the 8 drops (the 8 is a
    normal ball); the balls 10-15 (out of play) no longer marked as stripes, so no "STRIPE OFF TABLE";
  - while the script has the shot in motion: its two turn bits by the 9-ball ruling of the shot so far:
    a foul (the lowest ball not hit first, nothing hit, no cushion after the hit, the cue ball down) sets
    the script's foul bit (it then passes the turn with ball in hand, as it does for its own fouls); a
    legal shot with a ball down sets its "keep the table" bit; otherwise neither (the turn passes);
  - when the 9 drops on a shot that is legal so far: the winner (the shooter's player index) and game
    over, the same two cells the script's own "legal 8" path writes, so the script ends the game and
    reports the right winner (`STAT_POOL_GAME_ENDED`); taken back if a foul follows before the balls
    stop (the 9 is then put back on the foot spot, as before).
  Before any write it checks the pool program (hash and 12 code windows, byte for byte) and the objects'
  layout (both players, the game, the table settings, the 16-entry ball table, every value one the
  script uses); every write is a compare-and-swap from the value just read and is logged (`rules:` lines
  in `vise.log`). Any check that fails: it stands down for that game and the script plays 8-ball as
  before. 8-ball games are never touched. Built and tested offline only: not seen in the game yet.
- The objects are found through the hardware breakpoint on `MISC::_HIT_POOL_CUE_BALL` (the trap's, as
  `ai_intercept`); `rules = 1` arms it on its own and also logs every `HIT` / `STAT` call.
- `hud_kind` defaults to `toast`.

1.5.0 / 1.5.1:

- **The computer's shot is replaced before any ball moves** (`ai_intercept = 1`, default on with
  `ai_nine`). While the balls rest on the computer's turn the plugin works out its shot at the lowest
  ball; when the pool script calls `MISC::_HIT_POOL_CUE_BALL` for the computer, a hardware breakpoint
  on the native stops the call, and if the computer's own line would not reach the lowest ball first,
  the plugin writes its heading and power into the call's arguments (and a strike offset of 0). Every
  check must hold or the call is left alone and the 1.4 replay is still there. Not seen in the game yet.
- (1.5.0) `rules = 1` wrote nothing yet; it turned on the trap's program dump and state watch, which
  mapped the variables 1.6.0 writes.
- **Trap fixes:** callers are told apart by their bytecode position (1.4.0 merged them, and never wrote
  `STAT_POOL_GAME_ENDED`'s caller); each `HIT` and `STAT` call is logged with its arguments.

1.4.0:

- **The opponent always plays at the lowest ball.** Its own shot stands only if it already hits the lowest
  ball first. Otherwise the plugin plays, best first: a pot, a straight hit (full or partial), a kick off
  one cushion, off two cushions, the hit with the most margin, and as a last resort a soft hit straight at
  the ball although a ball is in the way. Replayed offline on the five abandoned turns of the 1.3.0 log,
  it now picks three straight hits and two one-cushion kicks. Not seen in the game yet.
- **The calls as one of the game's own notices** (`hud_style = luau`, the default): a short line, gone
  after `hud_seconds`. VISE lets only Luau scripts post the game's notices, so the plugin hands each call
  to the companion script `scripts\nineball_hud.luau`, which must be installed too (below). Which of the
  game's notice kinds sits at the bottom of the screen is not known yet: `hud_kind` picks it (`tip` by
  default; `cycle` tries them in turn). Not seen in the game yet.
- **Research:** `trap = 1` notes who calls four of the pool natives (hardware breakpoints, see
  [Research mode](#research-mode)).

With `rules = 0`, turns, groups and the end of the game are the game's 8-ball ones, see [Known limits](#known-limits).

## What it does

- **The choice.** A game of pool starts as 8-ball. Before the break you can pick 9-ball from the
  game's own small list menu (the one a fridge or a shop counter opens), which appears with
  *8-Ball* and *9-Ball* and closes by itself after a few seconds, as 8-ball. Once the break is
  hit, the choice is over.
- **The rack.** For 9-ball the balls 1 to 9 are put in a diamond: the 1 in front on the foot spot,
  the 9 in the middle, the others in a random order. The balls 10 to 15 are taken off the table.
  Picking 8-ball again before the break puts the game's own rack back.
- **The referee.** After every shot the plugin reads the game's own record of it and calls it by
  the WPA 9-ball rules, on screen (one of the game's small notices through the companion script)
  and in full in `vise.log`. It says whose shot it was (yours or the opponent's: the game makes your
  cue active when your turn begins):
  - the lowest ball on the table must be the first ball the cue ball hits;
  - after that hit, a ball must go down or some ball must touch a cushion;
  - the cue ball must not go down;
  - no object ball may leave the table (it stays off; the 9 is spotted);
  - on the break a ball must go in or four object balls must touch a cushion;
  - a foul is ball in hand for the other player;
  - a ball down on a legal shot keeps the table;
  - the 9 down on a legal shot (on the break or by a combination too) wins the rack;
  - the 9 down on a foul goes back on the foot spot (or the nearest free place behind it).

- **The opponent.** With `ai_nine = 1`, at the first moment of each of the computer's shots the plugin
  checks whether its line hits the lowest ball first. If not, it puts the cue ball back where it
  stood and plays its own shot at the lowest ball with the game's `MISC::_HIT_POOL_CUE_BALL`, the first
  of these that works (`src\aim.hpp`):
  1. a pot: a ghost-ball shot at the best pocket, both paths clear, played at the lowest power at which
     the simulated shot pots the ball and the cue ball stays up (also at 10% less and more power);
  2. a straight hit: a line on which the lowest ball is the first ball met, at least 0.6 degrees wide
     (a full hit if the line is clear, else the middle of the widest partial window);
  3. a one-cushion kick: around the mirror point, the middle of the widest run of headings whose simulated
     path reaches the ball first (at least 1 degree either side), cue ball up;
  4. a two-cushion kick, the same with the ball mirrored twice;
  5. of every heading that reaches the ball first (straight, one or two cushions) the middle of the
     widest run;
  6. last resort: a soft hit straight at the ball although a ball is in the way (`LAST RESORT` in the log).

  The simulation (1.7.1) is fitted to the logged shots: 1.255 m/s per unit of power, sliding 3.0 m/s²,
  rolling 0.107 m/s² + 0.172/s, cushions keep 0.897 of the speed across and 0.745 along, balls 0.952
  (about 0.11 m rms over 119 logged positions). Hits and kicks use the lowest power that still reaches
  the ball and a cushion. You may see the cue ball
  jump back a few centimetres as it starts. `ai:` lines in `vise.log` say which kind of shot it played.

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
3. Copy `scripts\nineball_hud.luau` into VISE's `scripts\` folder (beside `plugins\`; VISE loads the
   scripts there by itself). It shows the shot calls on screen and adds the NineBall page to vise-menu;
   without it, use `hud_style = hint` (and change the difficulty in `NineBall.ini`).
4. Start the game. `vise.log` shows `NineBall: 1.8.0 loaded: ...`, `NineBall: hud luau: mailbox at ...`,
   `nineball_hud: NineBall's mailbox found at ...` and `nineball_hud: NineBall page added to vise-menu`
   once both are in. If vise-menu does not list the page, use its *Refresh Script Menus* item.

## Settings (`NineBall.ini`)

| Section | Key | Default | What it does |
|---|---|---|---|
| `game` | `mode` | `choose` | `choose` = 8-ball unless you pick 9-ball, `8` = always 8-ball, `9` = always 9-ball |
| `game` | `picker` | `menu` | `menu` = the game's list menu, `dpad` = D-pad right/left with no list |
| `game` | `menu_seconds` | `10` | How long the list stays open if you do nothing (2 to 20) |
| `game` | `key_8ball`, `key_9ball` | `0x38`, `0x39` | Keys that choose (virtual-key codes), `0` = none |
| `game` | `table_distance` | `4.0` | A pool game is yours when its table is within this many metres |
| `nineball` | `random_rack` | `1` | `0` = the balls 2 to 8 always in the same places |
| `nineball` | `swap_8_and_9` | `0` | Workaround: the black 8-ball plays the 9, the striped 9 plays the 8 (see below) |
| `nineball` | `hud` | `1` | `0` = no shot calls on screen, `vise.log` only |
| `nineball` | `hud_style` | `luau` | `luau` = one of the game's notices, shown by `scripts\nineball_hud.luau` (never the hint box since 1.8.0); `hint` = the game's hint box (the big panel); `bottom` = the 1.3 try-out line (not readable); `prompt` = the 1.2 prompt line on your character; `log` = `vise.log` only |
| `nineball` | `hud_kind` | `toast` | With `luau`: `tip`, `toast`, `banner`, `big`, `card`, or `cycle` (each call the next kind, its name in front) |
| `nineball` | `hud_seconds` | `3.5` | How long a call stays on screen (1.5 to 8) |
| `nineball` | `enforce` | `1` | After a legal 9-ball shot, put the cue ball back where it stopped if the game moved it (below) |
| `nineball` | `ai_nine` | `1` | The computer opponent aims at the lowest ball (above) |
| `nineball` | `ai_intercept` | `1` | With `ai_nine`: replace the computer's shot inside the game's own call, before any ball moves (above); `0` = the 1.4 replay only |
| `nineball` | `rest_ms` | `800` | A shot is over when nothing has moved for this long |
| `nineball` | `ball_marker` | `1` | On your turn in 9-ball a light pulses over the ball to hit first (1.8.0); `0` = off |
| `nineball` | `marker_seconds` | `3` | How long it pulses (1 to 10) |
| `ai` | `difficulty` | `35` | How well the computer plays, 0 (a beginner) to 100 (the 1.7.1 opponent); also in vise-menu |
| `ai` | `seed` | `0` | The seed of the computer's errors; `0` = new each session (logged), else replayable |
| `rules` | `rules` | `1` | The rules takeover (1.6.0, 1.7.0): in 9-ball games the pool script plays 9-ball (no groups, the 8 a normal ball, balls 10-15 off the table, turns, fouls and the win by the 9-ball ruling); every write logged; `0` = the 1.5 behaviour. Off with `swap_8_and_9 = 1` |
| `research` | `research` | `0` | `1` = research mode (below): a few `probe` lines per shot |
| `research` | `dumps` | `0` | `1` = also write the large dump files of 1.1.0 |
| `research` | `probe_cells` | `0x4415F0,...` | Offsets into the script region whose words the probe lines show |
| `research` | `full_heap_every_snapshot` | `0` | `1` = 18 MB per snapshot instead of only the changes |
| `research` | `trap` | `0` | `1` = hardware breakpoints on four pool natives while a game is followed (below) |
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

1.8.0:

- **No slider in vise-menu.** vise-menu's extension items are buttons and on/off switches only, for Luau
  scripts (`custom_menu.json`, `scripts\lib\menu_bridge.luau`) and for C++ plugins alike (its
  `vise_menu_get_ext_v1` table registers submenus, actions and toggles), so the difficulty is set with
  *Harder (+5)* / *Easier (-5)*. A script can only write its own storage, so the page saves the values to
  `scripts\.data\nineball_hud.json`; the plugin reads that file once a second, applies the change and
  writes it to `NineBall.ini` (`settings:` lines in `vise.log`). VISE's ImGui overlay has a real slider
  (`vise.ui.slider_int`) but is off in this install (`enable_overlay=false`).
- **The ball marker** uses `GRAPHICS::DRAW_LIGHT_WITH_RANGE`, a light for one frame, drawn each plugin tick;
  VISE's native list has no ABI note for it and it has not been seen in the game yet. If it fails three
  times in a row it switches itself off (`marker:` lines). The calls' `On: n.` still name the ball.
- **A refused notice** (while the game's camera shows the computer's shot) is shown a few seconds late, or,
  if the game keeps refusing for 6 s or a newer call comes, not at all (it is in `vise.log`).

Earlier:


With `rules = 1` (1.7.0) the points below about turns, groups, "STRIPE OFF TABLE" and the end are what
the takeover addresses (not seen in the game yet). Its own limits: the 8 is "down" to the script all game,
so the script does not wait for the 8 when it decides the balls have stopped: an 8 still rolling when
everything else has stopped, which then drops, comes after the script's ruling of the turn if the script
rules at once (a `rules: LATE` line says so, and a notice; the turn stays as the game gave it). The script's
ball tracker may show the 8 as down from the break; its commentary may still name groups ("SOLID
POCKETED"). A win needs the 9 to drop before the script sees the balls stop (the 9 always counts for that). With `rules = 0`, the plugin controls where the balls stand, reads what happened, and (with
`ai_nine`) replays the computer's shot, and the game's pool script plays 8-ball underneath.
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
- **The calls on screen** need the companion script: the game's notices are posted by VISE for Luau
  scripts only (`vise.gameui`), and VISE's way for a plugin to hand a script source
  (`vise_luau_queue_source`) is closed while VISE watches the scripts folder, as it does here. So the
  plugin writes each call into a 256-byte block of its own memory at a fixed address and the script reads
  it every tick. Which notice kind appears at the bottom of the screen, above the game's own "Take your
  shot" line, is not known: try `hud_kind = cycle` for one game and keep the kind that sits right.
  `hud_style = bottom` (1.3) was not readable in the game.
- **`ai_nine`** acts inside the game's own call with `ai_intercept` (1.5.0); when that leaves the call
  alone (the table moved since the plan, a check failed) it acts one tick after the computer's hit (the
  game's script hits, the simulation moves the ball, then the plugin sees it). Its aim strikes the cue ball's centre and does not play position;
  the shot simulation (1.7.1) is a fit, about 0.1 m off after several cushions. A partial hit or a kick that reaches
  the right ball can still be a 9-ball foul (no cushion after the contact).
- **Whose shot** is read from the game's "cue active" byte; if a turn of yours ever passes without it,
  that shot would be taken for the computer's (the log says which it took each shot to be).
- **Not implemented:** the push-out, three consecutive fouls.
- **The list borrows two text labels** (`INTERACT_DEFUSE`, `INTERACT_THREATEN`) while it is open;
  anything else that shows those labels in those seconds shows "8-Ball" / "9-Ball".
- **Game build 1.0.2.1 only.** On any other build the plugin says so in `vise.log`, leaves the game
  alone and plays 8-ball.

It reads the game's memory (after checking the build), changes ball positions only through the game's
own `MISC::_SET_POOL_BALL_POSITION`, and plays the computer's replaced shots through the game's own
`MISC::_HIT_POOL_CUE_BALL`. The one write to the game's memory is `ai_intercept`'s: the heading, power
and strike offset arguments of one `MISC::_HIT_POOL_CUE_BALL` call of the pool script, on the script's
value stack, before the native reads them. No code is patched, on disk or in memory. The call mailbox is
a page the plugin allocates for itself. With `trap = 1` or `ai_intercept = 1` it sets the CPU's debug
registers of the game's threads while a game is followed.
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

**Trap** (`trap = 1`, independent of `research`): "catch the pool script in the act". When a pool game is
found, the plugin puts a hardware execute breakpoint (debug registers DR0-DR3, set on every thread of the
process through `SetThreadContext` from a short-lived thread; nothing is patched) on the handlers of
`MISC::_HIT_POOL_CUE_BALL`, `STAT_POOL_GAME_ENDED`, `GET_BALL_FIRST_CONTACT_EVENT` and
`GET_NUMBER_OF_BALL_CUSHION_HITS`. A vectored exception handler notes each distinct caller (the caller
chain, the stack, and, if a register holds the script interpreter's run state, the script thread, program
and bytecode position) and lets the native run. Per caller one line and one small file:

```
NineBall: trap: HIT_POOL_CUE_BALL caller 1: SCRIPT: thread id 7 name 0x..., program 0x... hash 0x..., ip ... = code+0x..., run state in rbp | thread ... | chain game+0x... <- ...
NineBall: trap: GET_NUMBER_OF_BALL_CUSHION_HITS caller 2: GAME CODE (no script run state in the registers) | ...
```

Files: `nineball-research\trap-<date>-<time>\caller_NN_<native>.txt` (registers, chain, stack, bytecode
around the position, the script thread object). The breakpoints come off when the game ends
(`trap: off (...)` with the hit counts) and when the plugin unloads; threads whose debug registers are
already in use are left alone; the plugin stays loaded until the game exits once the trap was armed. Its
own replaced shots show up as a caller in `vise_core.dll` (VISE's native call).

1.5.0 adds, with `trap = 1` (in 1.5.0 also with `rules = 1`; from 1.6.0 `rules = 1` writes and no longer turns the research on):

- `trap: HIT_POOL_CUE_BALL from 0x9EDAAB12 code+0x17AF69: sim .., heading .., power .., offset (..), ped ..`
  for every call, and the same for `STAT_POOL_GAME_ENDED`;
- `prog_9EDAAB12_code.bin`, `_data.bin`, `_obj.bin`, `_info.txt`: the pool program whole, once
  (`python -I tools\nbresearch.py funcs|natives|disasm <prog_..._code.bin>`);
- the state watch: the object the calling script function works on, the heap objects it points to and
  the run state's statics, snapshotted at each shot start, ruling, shot end, cue on/off, cue ball moved,
  `STAT_POOL_GAME_ENDED` and game end; `watch.txt` lists the 4-byte cells that changed
  (`block N +0xOFF: old -> new`), `block_NN_first.bin` / `_end.bin` hold the whole blocks;
  one `trap: watch N (event): M cell(s) changed` line per event in `vise.log`.

`dumps = 1` brings back the 1.1.0 files in `nineball-research\game-<date>-<time>\` (20 to 60 MB a
game, the game stops for a moment at each snapshot): `index.txt`, the script threads and programs,
`001_found_heap.bin`, `NNN_<event>_diff.txt`. `python -I tools\nbresearch.py events|cells <folder>`
and `disasm <prog_..._code.bin>` read them; the analysis is in `docs\game-notes.md`.

## Build

Needs the Visual Studio 2022 Build Tools (C++ workload) and VISE's Developer SDK (header-only).
Set `VISE_SDK` to the SDK folder (the one with `include\vise.h`), or put it in `vise-sdk\` here, then:

```
build.cmd          -> bin\NineBall.asi, bin\NineBall.ini
tests\run.cmd      -> the rack, rule and aim tests (no game needed)
```

## Licence

MIT, see [LICENSE](LICENSE).
