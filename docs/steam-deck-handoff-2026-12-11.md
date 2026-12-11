# Steam Deck handoff

Prepared 2026-12-11. This is the state of the Quiver frame-rate work for a
session that continues on the user's Steam Deck. The user has already run
Quiver on SteamOS. Do not treat this as a first launch, and do not rebuild by
default: first find which binary and launch path they use.

Read this file, then [the performance guide](performance.md), then `git status`
and `git diff`. The work is **uncommitted**. Do not reset it or replace it with
the base commit.

You can start a new session with this prompt:

```text
Read docs/steam-deck-handoff-2026-12-11.md and docs/performance.md.
Continue at "First actions on the Deck". Keep the uncommitted changes.
```

## The job

The user plays Quiver on a Steam Deck. The test case is the mod they call
"Half-Life: Dissolution"; confirm its real folder and launch options before
changing paths. They reported about 4 FPS. They want a playable frame rate
without removing too much of the look: Radiance lighting, shadows, bloom,
depth of field, clouds and transparency should stay where the hardware can
afford them.

The previous session added a `quality_preset` command and stopped the
per-frame GPU lightmap and classic ray-shadow work while Radiance draws. The
result builds. The user reported about 4 FPS, but the previous session did not
see the SteamOS run: no backend, GPU time, resolution or settings are recorded
here. Record that run before tuning further.

## Working state

- Checkout: `master`, base commit `89924af2`.
- The tree has uncommitted changes in:
  - `Quake/gl_rmisc.c` — preset tables and `quality_preset`.
  - `Quake/r_brush.c` — skip the classic lightmap and ray-shadow work while
    Radiance is active, and refresh it when Radiance stops.
  - `Quake/gl_rmain.c` — task dependency for that check.
  - `readme.md` — link to the performance guide.
  - `docs/performance.md` — new user-facing guide.
  - `docs/steam-deck-handoff-2026-12-11.md` — this file.
- Unrelated edits also exist in `Misc/vq_pak/default.cfg` and
  `ThirdParty/id1-quakec/weapons.qc`. Preserve them. Do not commit them.
- No commit or push was made. Ask the user before either.

The `build/vkquake` in this checkout is **not portable as built**. It needs
glibc 2.43 and finds libraries under `/home/tremor/miniforge3/...`. Do not
assume it starts on SteamOS; check `ldd` and the launch there. The user already
has a working launch, which may use another binary. Check for the
`quality_preset` command first. Build an AppImage or build on the Deck only if
the command is missing. Details are below.

## What was added

### `quality_preset`

Definitions are at `Quake/gl_rmisc.c:539` (`quality_deck`), the command is at
`:622`, and it is registered at `:6158`.

```text
quality_preset deck
quality_preset performance
quality_preset default
```

The deck preset keeps Radiance on when it was on, then changes the costly
internals. The full table, with the reason for each value, is in
[the performance guide](performance.md#what-the-deck-preset-changes). The
important guards are `r_radiance_backend 0`, `r_tent 0`, `vid_fsaamode 0` and
2× MSAA. A player's `r_ssao 0` stays 0.

If the GPU has no hardware ray queries, the preset turns Radiance off. The
software BVH is for tests; it is not playable here.

`performance` turns Radiance and the optional effects off. `default` restores
the engine's source values for every setting in the tables. It is a reset, not
an undo: it also turns Radiance off and returns to 4× MSAA.

The values are archived cvars. With this build (`do_userdirs` disabled), the
global file is `<basedir>/vkQuake.cfg`; the game file is
`<basedir>/<game>/vkQuake.cfg`. They are written on a clean exit. The game's
`quake.rc` runs `autoexec.cfg` after the configs, so a line
`quality_preset deck` in `autoexec.cfg` applies the preset on every launch and
covers a crash before the config was saved. It is optional.

### Classic work skipped under Radiance

- `R_BuildTopLevelAccelerationStructure` (`Quake/r_brush.c:3861`) returns while
  `R_RadianceActive ()` is true. The classic ray-traced lightmap shadows read
  it, and the debug ray view can show the last built state; Radiance traces its
  own scene.
- `R_UpdateLightmapsAndIndirect` (`Quake/r_brush.c:4712`) still dispatches the
  indirect draw buffers and advances their double-buffer index while Radiance
  is active, then returns before the lightmap work. On the first classic frame
  after that, it marks every lightmap block that still has an active dynamic
  light as modified (`R_ForceLightmapRefresh`, `:4667`) and clears the cached
  light list. The update then removes the stale dynamic light from the texture.
  This is the default GPU lightmap path. With `r_gpulightmapupdate 0`, the CPU
  upload path runs instead and this skip does not cover it.
- The task graph makes the Radiance preparation run before the TLAS build and
  the lightmap update read its state (`Quake/gl_rmain.c:2102`). The lightmap
  task already ran after the entity draw; the direct edge is explicit.

`R_RadianceActive` (`Quake/radiance_runtime.c:342`) is
`r_radiance.value > 0 && radiance_stats.active`. Keep the guard on that
function, not on the cvar alone: a failed preparation must fall back to the
classic path.

## What is checked, and what is not

Checked on the development machine:

- `meson compile -C build vkquake` passes.
- A static check of the three preset tables finds every cvar symbol, no
  missing names, and no mismatch between the `default` table and the source
  defaults.
- The code compiles with the new guard, the refresh function and the task
  edge.

Not checked by the previous session:

- The user's SteamOS run was not seen. The 4 FPS report has no backend, GPU
  time, resolution or settings recorded here.
- No visual check of the preset, or of the lightmap refresh when Radiance is
  turned off.
- No check that the Deck's Mesa driver exposes `VK_KHR_ray_query`. The preset
  handles both answers, but the Radiance path is unproven on Van Gogh.
- No check of the AppImage, or of a fresh native build, was made by the
  previous session.
- No check that the user's mod folder is named `rogue`; confirm it.

## First actions on the Deck

### 1. Use the install the user already runs

Ask for the launch command or Steam shortcut, the base directory and the mod
folder. Do not replace a working setup.

In the console, run:

```text
quality_preset
```

If it prints the usage lines, the binary has the new code. Go to step 4. If it
says `Unknown command`, the binary is older; continue with step 2.

Record what the user already saw as the first row of the measurement table in
step 6. Do not change settings before that.

### 2. Confirm the working tree

Only needed if you must build. The four tracked files above must be present,
plus the two new docs.

```sh
cd "$HOME/Quiver"   # replace with the real path
git status --short
git diff --stat
```

If the files are not there, copy the working tree from the development machine
(without `build/`), or apply a patch the user makes there. Do not clone only
`master`; the changes are not in it.

### 3. Build for SteamOS, only if the command is missing

Use one of these. Do not copy the development binary.

**A. AppImage (preferred for a portable binary).** The scripts are in
`Packaging/AppImage` and build in Ubuntu 22.04, so the result should run on
SteamOS. They need Docker.

```sh
cd Packaging/AppImage
./build-appimage.sh
```

The output is `Packaging/AppImage/vkQuake-*.AppImage`. Make it executable.
If FUSE is missing, run it with `--appimage-extract-and-run`.

**B. Native build on the Deck.** SteamOS has a read-only root. The user must
approve these commands; do not run `sudo` yourself.

```sh
sudo steamos-readonly disable
sudo pacman -S --needed git meson ninja gcc glslang spirv-tools sdl3 \
  vulkan-headers vulkan-icd-loader libgl libvorbis mpg123 flac libx11
sudo steamos-readonly enable
```

If pacman reports missing keys, run `sudo pacman-key --init` and
`sudo pacman-key --populate archlinux` before the install.

Then, from the repository:

```sh
meson setup build-deck --buildtype=release
meson compile -C build-deck vkquake
```

A SteamOS update can remove packages installed this way. Reinstall them after
an update. A container is the other option if the user prefers not to touch the
system.

### 4. Start the game and back up the config

Use the command the user already uses. The example below is for a new build in
this checkout; keep the user's base directory and mod folder. Do not put game
data in the repository.

```sh
BASE="$HOME/Games/Quiver"   # replace
cd "$BASE"
"$HOME/Quiver/build-deck/vkquake" -basedir "$BASE" -game <mod>
```

For the AppImage, replace the executable with the AppImage path. If the test is
Quake Mission Pack 2, the folder is usually `rogue`; "Dissolution of Eternity"
is that mission pack. The user calls it "Half-Life: Dissolution", so confirm
before assuming.

A launch script for a Steam shortcut:

```sh
#!/bin/sh
BASE="$HOME/Games/Quiver"
cd "$BASE" || exit 1
exec "$HOME/Quiver/build-deck/vkquake" -basedir "$BASE" -game <mod> "$@"
```

Back up the config before the first preset:

```sh
cp "$BASE/vkQuake.cfg" "$BASE/vkQuake.cfg.before-deck" 2>/dev/null || true
cp "$BASE/<mod>/vkQuake.cfg" "$BASE/<mod>/vkQuake.cfg.before-deck" 2>/dev/null || true
```

### 5. Apply the preset and read the backend

In the console, after a map has loaded:

```text
quality_preset deck
radiance_stats
```

`radiance_stats` must say `backend=ray-query` and `active=1` for the Radiance
path to be the one being measured. If it says `software`, stop: the software
BVH is not usable here. If it says `active=0` after a map has loaded, read the
reason line that `radiance_stats` prints; it may be a resource or map failure,
not only the driver. Do not tune Radiance until it is active. Set `r_radiance
0` and measure the classic path, or use `quality_preset performance`, when the
hardware path is unavailable.

If Radiance was off in the saved config, the deck preset leaves it off. Set
`r_radiance 1` before the preset if the user wants to test it, then check
`radiance_stats` again.

### 6. Measure before changing more

Use the same save, the same view and the same settings for every run. Stand
still. Warm the shaders for about 30 seconds. Take three windows of about 10
seconds.

```text
gpu_frame_time start
gpu_frame_time stop
radiance_stats
```

Record:

| Run | Config | Backend | GPU ms | FPS | Resolution / scale | TDP | Notes |
| --- | --- | --- | ---: | ---: | --- | --- | --- |
| 1 | user's existing run | | | 4 (reported) | | | baseline |
| 2 | `quality_preset deck` | | | | | | |
| 3 | deck + `r_clouds 0` | | | | | | |
| 4 | deck + `r_ssao 0` | | | | | | |

Keep the TDP limit, the frame limiter and Steam's FSR setting the same for all
runs, or record them. A different TDP or FSR state makes the comparison
worthless. Whole-frame GPU milliseconds and measured FPS are different
numbers; report both.

If Radiance is active and the GPU time is still high, the stepwise settings
and their reasons are in
[the performance guide](performance.md#if-it-is-still-too-slow). Do not lower
`r_radiance_probe_spacing`; smaller spacing makes more probes and longer
traces. Do not raise `r_radiance_quality`.

## How to read the result

- **Backend is software, or `active=0` after a map is loaded:** the Radiance
  path is not running. Measure the classic renderer and tell the user which
  reason the engine reported. The driver may not expose usable ray queries,
  but a resource or map failure has to be ruled out.
- **Backend is ray-query, GPU time is high:** the receiver is the cost. Try
  the scale and cloud steps above before turning Radiance off. If those are
  not enough, profile the stages; do not guess.
- **GPU time is low but FPS is low:** the limit is elsewhere (CPU, mod code,
  the Deck's frame limiter). Radiance cuts will not help. Say so.
- **A stale light or a missing shadow appears after `r_radiance 0`:** the
  refresh path needs a closer look. Capture the view and the console output.
  Do not hide it by turning the skip off without reporting it.

## Risks and traps

- `quality_preset default` turns Radiance off. It is a reset of the shipped
  values, not an undo of only the preset.
- `vid_fsaa` and `vid_fsaamode` have callbacks that restart the video. The
  preset can restart the video once or twice when it changes them. This is
  expected; it is not a crash.
- The deck preset preserves `r_ssao 0`. Do not force SSAO back on.
- The skip depends on `R_RadianceActive ()`. Do not change it to
  `r_radiance.value > 0`: a failed Radiance preparation would then leave the
  classic path with stale lightmaps.
- `R_ForceLightmapRefresh` assumes a block with a light still in the texture
  has a nonzero `active_dlights` entry. That is how the update tracks it. If a
  stale light survives the transition, investigate that assumption before
  disabling the skip.
- The new task edge serializes the TLAS build and the lightmap update after
  the Radiance preparation. It is needed for the state read; do not remove it
  without checking the race.
- Do not assume the development binary is portable. The AppImage is. The
  native Deck build is the other safe path. If the user's existing binary runs,
  keep it and check the command first.
- The Deck is the user's device. Ask before launching the game, taking over
  the display, or installing system packages. Do not run `sudo` without their
  approval.
- Do not commit or push unless the user asks. Do not touch the two unrelated
  files.

## Source map

| Area | Where |
| --- | --- |
| Preset tables, command, registration | `Quake/gl_rmisc.c:539`, `:622`, `:6158` |
| TLAS skip | `Quake/r_brush.c:3861` |
| Lightmap refresh and skip | `Quake/r_brush.c:4667`, `:4712` |
| Radiance/task dependency | `Quake/gl_rmain.c:2102` |
| Active check, backend cvar | `Quake/radiance_runtime.c:12`, `:342` |
| Config write path | `Quake/host.c:453`, `Quake/common.c:3283`, `:3298` |
| `r_tent`, `vid_fsaamode`, `vid_fsaa` and callbacks | `Quake/gl_vidsdl.c:120`, `:144`, `:4732` |
| User guide | `docs/performance.md` |
| AppImage build | `Packaging/AppImage/build-appimage.sh` |

Line numbers are from 2026-12-11 and can move.

## Handoff hygiene

Record the user's existing SteamOS run first, then replace the guesses in this
file with measured numbers: backend, GPU milliseconds, FPS, resolution, TDP,
and the settings that were actually active. Mark what is still unverified. If
the work is later committed or merged, keep this file with the date; do not
leave a stale "uncommitted" claim.

Report to the user in plain terms: what was measured, what was not, and the
next single step. Do not claim a speedup that was not measured.
