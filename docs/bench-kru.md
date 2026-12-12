# Benchmarking KRU with Split Radiance

Run `tests/bench_kru.py` on Linux with a Vulkan display, Python 3, a C
compiler, pkg-config and SDL development headers matching the executable.
Use a release build with the editor and map tools and a legal copy of the
Quake PAKs. The ECS case also needs `quiver_ripple/progs.dat` next to the
executable or `--ripple-progs PATH`. Run the parser tests without game data
with `python3 tests/bench_kru_test.py`.

## Reproduce a run

For a quick diagnostic using the stress maps alone, choose a new output
directory and adjust the paths to the local build and PAKs.

```sh
python3 tests/bench_kru.py --binary build/vkquake --basedir ~/id1 \
  --scenes dense lights ecs32768 --pairs 1 --frames 120 --warmup 48 \
  --gpu-stages --capture --output /tmp/kru-stress-pilot
```

For a desktop comparison on the RTX 4080, keep the GPU idle apart from
this test. Record the actual power settings. Use the same build, driver,
workloads, window size, warmup and settings throughout a comparison.

```sh
python3 tests/bench_kru.py --binary build/vkquake --basedir ~/id1 \
  --hld ~/Desktop/hld --hld-lighting --split-spacing 8 \
  --scenes tunnel shaft door gus-flashlight gus accident spawn \
  --modes native spatial temporal --pairs 5 --frames 360 --warmup 144 \
  --power-profile "$POWER_PROFILE" --output /tmp/kru-desktop
```

The HLD project supplies `maps/hld_e1m1.map`, the node file, `progs.dat`,
scripts and model, texture and sound directories. The runner invokes the
editor's playtest build in the isolated output directory and copies the
compiled map, nodes and game code into it. It never uses the player's
saved configuration. To repeat with the same package, pass both
`--hld-bsp /tmp/kru-desktop/hld_e1m1.bsp` and
`--hld-progs /tmp/kru-desktop/progs.dat` alongside `--hld`.

The optional `--hld-lighting` applies `r_radiance_hdr 0`,
`r_radiance_split_hit_lights 1` and `r_radiance_sky_fallback 1` to **every**
HLD mode. The synthetic maps retain their defaults. This reproduces three
lighting settings from the editor profile. Some views, especially the
enclosed spawn, can still be nearly black. Check the flashlight and
synthetic cases for visible foreground detail. `--split-spacing 8` independently
sets probe spacing for every scene and mode. The defaults are 4 on desktop
and 8 on Deck. Treat runs at different spacings as separate experiments.
The example selects a subset because the shelf and rooftop exceeded
probe capacity at spacings 8 and 12 in desktop pilots. Spacing 24 had
zero drops at both timing boundaries on these two routes in a 120-tick
test. That setting reduces probe density and changes lighting quality.
To exercise every scene
at those settings, omit `--scenes` and use `--allow-drops` for a diagnostic
run. For clean timing comparisons, test a larger spacing on every method,
verify zero drops and record the adjusted spacing.

For Deck hardware, pass `--device deck` and record the actual TDP, power
source, limiter and scaling settings in `--power-profile`. Run separate
output directories for `--scale 0.2` and `--scale 0.4`. A desktop run at
Deck resolution only tests the preset. Verify `sessions` in the report
for actual hardware, driver and the per-run lighting backend.

## Compared work

The display is 1920×1080 on desktop and 1280×800 on Deck. KRU takes
960×540 or 640×400 inputs respectively. Every method uses
`r_radiance 2`, no MSAA, no checkerboarding, no depth AA, an uncapped
frame rate and VSync off. The Deck native baseline stays at a 256×160
lighting grid across the scale sweep.

| Mode | Raster | Lighting grid | Purpose |
| --- | --- | --- | --- |
| native | Display | Display on desktop, 256×160 on Deck | Reference |
| repeat | Display | Same as native | Native repeatability |
| matched | Display | Same as KRU | Isolate receiver savings |
| plain | KRU input | KRU input times scale | KRU without TENT |
| spatial | Display | KRU input times scale | Spatial 2× TENT before KRU |
| temporal | KRU input | KRU input times scale | Four temporal phases |

Use `--modes native repeat matched plain spatial temporal` to include
diagnostics. Run `--gpu-stages`, `--validation`, `--no-detail` and
`--no-tiling` separately. `--capture` requests a PNG after each timer
stops. Capture latency may change the precise frame shown. A still cannot
establish temporal stability.

For `--validation`, use a debug build that enables the Khronos layer
or enable it through the Vulkan loader with `VK_LOADER_DEBUG=layer`
and `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation`. The runner checks
for a message confirming the layer loaded.

## Workloads and checks

Each sample reloads the map on a local server. The benchmark-only signon
hook starts a saved input script once the client connects. Each rendered
frame advances simulation by 1/72 second. The warmup follows a separate
untimed receiver coverage check. The script holds gameplay buttons for
four successive intervals. It never teleports the camera inside the timed
window. Shorter pilots can travel less distance because of speed limits.

The nine HLD paths are new scripts for the landmarks named in
[the Deck playtest](steam-deck.md#measured-on-deck-oled). The original
input recordings were unavailable. Exact poses, turns, speeds and keys
are in [kru_routes.py](../tests/kru_routes.py) and the saved CFGs.

- `spawn` holds the map start. `rooftop` accelerates and decelerates a
  turn above the accident. `tunnel` pans across the tunnel model.
- `accident` approaches the vehicle then turns. `door` walks into the
  doorway and uses the interaction key. `shaft` and `shelf` traverse
  the lower shaft and southern shelf. Rooftop, tunnel, shaft and shelf
  use free movement for consistent access.
- `gus` and `gus-flashlight` use the same strafe and turn around Gus.
  A package with no active Gus clip or graph only tests camera motion.
  Such runs are flagged as diagnostic. Check the animation visually.
- `dense` strafes past four staggered rows of thin posts and steps.
  `lights` moves one brush across 16 overlapping lights at 24 units/s.
  `ecs32768` runs the scripted ripple, checks a marker against the wave,
  and records direct and GI shadow selection separately.

Start with `comparison.md` for the paired changes and limitations. Read
`results.json` with the raw per-run logs. A completed run requires
matching routes across methods, requested rendering paths and dimensions,
active Split work, receiver coverage and submissions, complete GPU queries
and no fallback or temporal reset. Probe drops are checked at the two
timing boundaries. `--allow-drops` preserves diagnostic results where
capacity is exceeded. `--allow-existing` permits another vkQuake process
and marks the run diagnostic. A run interrupted before validation leaves
`complete` false.

## Reading timings

Whole-frame Vulkan timestamp samples measure GPU execution. Presentation
cadence, CPU time and image quality need separate checks. Exactly two
submitted frames are still in flight at timer stop. For example, a
360-tick window yields 358 completed timestamp samples. Per-stage work
can overlap, so the stage durations need separate interpretation.

Each pair shares one native sample. The runner reverses the order on
alternating pairs. For each scene and candidate, it computes
`100 × (candidate / native − 1)` within each pair for median and p95 GPU
time separately, then takes the median of those changes. Positive
headroom in milliseconds means the candidate finished inside the budget.
The limits are +3% for median and +5% for p95. A 95% interval from 10,000
paired bootstrap resamples wholly within a limit yields `within`, wholly
above yields `over`, and crossing it yields `repeat`. Fewer than five
pairs yield `pilot`. Check each scene and both metrics. Avoid a performance
claim from incomplete or diagnostic runs, including runs with missing
power metadata, or when the hardware, workload or visuals are unverified.
