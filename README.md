# PoolOverhead

![The overhead view over the pool table](docs/cover.png)

A top-down camera for the pool (billiards) minigame. Press **R3** while lining up a shot and the view
jumps straight above the table, squared to the rails with the long sides across the screen, so you can
see every ball, pocket and the aim line at once. It stays on through your shots until you press R3 again or walk away from the table.
The physics and the shot itself are untouched: it only moves the camera.

It's a [VISE](https://github.com/letilav0/VISE) plugin (`.asi`), built against VISE 0.3.2 (ABI 1.1)
under LarpCity v1.3.0 (Windows, NVIDIA), game build 1.0.2.1, with a DualSense over Bluetooth.

## How it works

- **Button.** R3 is read straight from the DualSense's HID reports (USB or Bluetooth), shared with the
  game, because the minigame doesn't hand that button to mods. An Xbox pad's right-stick click
  (XInput) works too; `button = l3` in the ini switches to the left stick, and you can add a keyboard key.
- **Toggle.** One press turns it on, the next turns it off. While on, it steps aside for the minigame's
  own shot camera and comes back when that ends, and it turns off by itself if you walk away.
- **Finding the table.** On the press, the plugin works out where the game camera's view meets the
  table surface and casts a ray straight down there. The object it hits gives the table's centre,
  surface height and heading; balls are skipped. The camera goes above the middle of the table's top,
  turned so the rails are parallel to the screen. It is always the same way round; `flip = 1` turns it
  end for end.
- **The game's own camera button.** In the pool game R3 is also the game's Change Camera button. For a
  moment after the press, the plugin keeps its view in front of the game's.
- **The lamp.** Tables have a lamp hanging over them, so the camera sits above it with a near clip
  plane that hides it.
- **Only at a pool table.** Anywhere else R3 does nothing. The first time you try it over a table, it
  measures the table's top with a few rays: about 2.5 x 1.4 m and twice as long as wide is a pool table, at
  any bar. `vise.log` says what it measured. `table_models` lists models taken without measuring.
- **Only at a table.** It only switches when you're standing still and the game camera is looking
  down at a surface near you, and never while the minigame's own shot camera is on.

## Install

1. Install [VISE](https://github.com/letilav0/VISE/releases) beside your runner's exe (for larp, `bin\`),
   or let [Ignition](https://github.com/zro-zro-zro-zro/Ignition)'s Mods tab do it.
2. Put `PoolOverhead.asi` and `PoolOverhead.ini` (from `bin` in the zip) in VISE's `plugins\` folder.
3. Start the game. `vise.log` shows "PoolOverhead: R3 toggles the overhead view" once it's loaded.

Version 1.x ran on ViceHook instead; its last ViceHook version is the commit before 2.0.

## Settings (`PoolOverhead.ini`)

| Key | Default | What it does |
|---|---|---|
| `height` | `2.25` | Metres above the table surface |
| `table_fov` | `48` | Field of view over a table it found (lower = closer) |
| `near_clip` | `1.4` | Nothing nearer the camera than this is drawn (hides the lamp) |
| `table_drop` | `0.24` | How far the table surface is below the player's position |
| `button` | `r3` | Which stick click toggles the view: `r3` or `l3` |
| `flip` | `0` | `1` turns the view round, end for end |
| `table_models` | `0x85D0327384C390FC` | Pool table models taken without measuring (64-bit model keys, comma-separated); `any` = any table |
| `key` | `0` | Extra keyboard key as a virtual-key code (`0x43` = C), `0` = none |

## Build

Needs the Visual Studio 2022 Build Tools (C++ workload) and VISE's Developer SDK
(`VISE-Developer-SDK-*-windows-x64.zip`; the SDK is header-only). Put the folder with `includeise.h` next
to `build.cmd` as `vise-sdk` (or set `VISE_SDK` to it) and run `build.cmd`; the plugin lands in `bin\`.
VISE's offline host checks it loads without the game:
`vise-sdkinise-sdk-host.exe <full path>in\PoolOverhead.asi`.

## Notes

- Camera angles in this game's script natives are radians, and `GET_FINAL_RENDERED_CAM_ROT(2)` gives
  pitch in x and yaw in z.
- **Known issue:** if the table isn't fully in the game camera's view when you press R3, the view can
  come out at an odd angle. Look at the table and press again.
- Only tested on one table so far. If the view is off on another, `table_drop` and `height` are the
  settings to try first.

No game code or assets are included. MIT licence.
