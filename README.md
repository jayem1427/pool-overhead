# PoolOverhead

A top-down camera for the pool (billiards) minigame. Press **R3** while lining up a shot and the view
jumps straight above the table, squared to the rails with the long sides across the screen, so you can
see every ball, pocket and the aim line at once. It stays on through your shots until you press R3 again or walk away from the table.
The physics and the shot itself are untouched: it only moves the camera.

It's a [ViceHook](https://github.com/0x000NULL/vicehook) plugin (`.asi`), tested with ViceHook 0.3.2
under LarpCity v1.2.4 (Windows, NVIDIA), game build 1.0.2.1, with a DualSense over Bluetooth.

## How it works

- **Button.** R3 is read straight from the DualSense's HID reports (USB or Bluetooth), shared with the
  game, because neither the minigame nor ViceHook sees that button. An Xbox pad's right-stick click
  (XInput) works too; `button = l3` in the ini switches to the left stick, and you can add a keyboard key.
- **Toggle.** One press turns it on, the next turns it off. While on, it steps aside for the minigame's
  own shot camera and comes back when that ends, and it turns off by itself if you walk away.
- **Finding the table.** On the press, the plugin works out where the game camera's view meets the
  table surface and casts a ray straight down there. The object it hits gives the table's centre,
  surface height and heading; balls are skipped. The camera goes above the centre, turned so the
  rails are parallel to the screen, picking the landscape orientation that faces the way you look.
- **The lamp.** Tables have a lamp hanging over them, so the camera sits above it with a near clip
  plane that hides it.
- **Fallback.** If no table is found, the view centres a little past the cue ball, turned with your aim.
- **Only at a table.** It only switches when you're standing still and the game camera is looking
  down at a surface near you, and never while the minigame's own shot camera is on.
- **Loaded once.** LarpCity v1.2.4 loads `.asi` files in `mods\` and ViceHook loads them again
  (fixed upstream after 1.2.4); a mutex makes the second copy stay idle.

## Install

1. Install ViceHook (its `ViceHook.dll`) in your layer's `mods` folder, as its README says.
2. Put `PoolOverhead.asi` and `PoolOverhead.ini` (from `bin` in the zip) in the same folder.
3. Start the game. A "PoolOverhead ready" notification shows once it's loaded.

## Settings (`PoolOverhead.ini`)

| Key | Default | What it does |
|---|---|---|
| `height` | `2.25` | Metres above the table surface |
| `table_fov` | `48` | Field of view over a table it found (lower = closer) |
| `fov` | `72` | Field of view of the fallback view |
| `near_clip` | `1.4` | Nothing nearer the camera than this is drawn (hides the lamp) |
| `ahead` | `0.5` | Fallback view: metres past the cue ball to centre on |
| `table_drop` | `0.24` | How far the table surface is below the player's position |
| `button` | `r3` | Which stick click toggles the view: `r3` or `l3` |
| `key` | `0` | Extra keyboard key as a virtual-key code (`0x43` = C), `0` = none |

## Build

Needs the Visual Studio 2022 Build Tools (C++ workload) and the `SDK` folder from the ViceHook release
zip. Put that folder next to `build.cmd` (or set `VICEHOOK_SDK` to it) and run `build.cmd`; the plugin
lands in `bin\`.

## Notes

- Camera angles in this game's script natives are radians, and `GET_FINAL_RENDERED_CAM_ROT(2)` gives
  pitch in x and yaw in z.
- Only tested on one table so far. If the view is off on another, `table_drop` and `height` are the
  settings to try first.

No game code or assets are included. MIT licence.
