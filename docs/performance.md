# Frame rate on a small machine

Quiver draws a lot: real-time Radiance lighting, ray-traced shadows,
order-independent transparency, depth of field, glow and volumetric clouds.
A handheld such as a Steam Deck can run all of it, but not at the settings a
desktop uses. `quality_preset deck` changes the internals that cost the most
while it keeps the light and the effects that make the picture.

```text
quality_preset deck
```

The settings are saved to the engine's config file, which this installation
shares with every game, so this is done once. To go back to the engine's own
settings:

```text
quality_preset default
```

That is a reset, not an undo: it also turns Radiance off and returns the
sample count to 4×. There is also `quality_preset performance`, for a machine
that cannot draw the lighting at all. It uses classic lightmaps and turns off
the optional effects.

## What the deck preset changes

| Setting | Value | Why |
| --- | --- | --- |
| `r_radiance_resolution_scale` | `0.5` | Lighting is found for blocks of pixels, then spread over the picture with the geometry-guided filter. The filter hides most of it on a small screen. This is a large saving. |
| `r_radiance_receiver_filter` | `1` | Keeps the filtered upscale, which is what makes the half-resolution lighting look close to full resolution. |
| `r_radiance_split_stride` | `4` | One split-cascade ray per 4×4 pixels instead of 2×2. The temporal denoiser (default `0.9`) fills the rest. |
| `r_radiance_split_probe_rays` | `32` | Half the probe rays. The history blends them across frames. |
| `r_radiance_quality` | `0` | The smallest interval budget. |
| `r_radiance_probe_gaussian` | `0` | The wide probe kernel costs much more and is not validated for play. |
| `r_radiance_soft_shadows` | `0` | No extra visibility rays for the dominant light. Radiance still casts shadows. |
| `r_radiance_deferred` | `0` | The deferred receiver path is experimental and costs more on this class of GPU. |
| `r_radiance_checkerboard` | `0` | The per-fragment probe tests made checkerboarding slower in the recorded tests, not faster. |
| `r_radiance_backend` | `0` | Automatic. A saved `1` forces the software BVH, which is not playable here. |
| `r_tent` | `0` | The 2×2 tent draws the picture up to four times its size. It is a slow way to smooth edges on this GPU. |
| `vid_fsaamode` | `0` | Multisampling, not supersampling. |
| `r_ssao` | `1` when it was higher | Half-resolution SSAO. A player who turned it off keeps it off. |
| `vid_fsaa` | `2` | 2× MSAA instead of 4×. Edges stay smooth and the picture uses less bandwidth. |
| `r_clouds_looks` | `20` | Each sky pixel marches 20 steps instead of 40. The grain and the shape stay. |
| `r_dof_rings` | `6` | Slightly coarser out-of-focus discs. |
| `r_smoke_blocks` / `r_smoke_rate` / `r_smoke_stride` | `256` / `20` / `1` | Less smoke, stepped less often, looked through in larger steps. |

Everything else stays: Radiance is still on (if it was on), shadows still
fall, and bloom, depth of field, clouds, transparency and full-resolution
models are unchanged.

## Work that is skipped while Radiance is on

With GPU lightmap updates on (the default), the classic renderer updates the
lightmap textures and the brush-model acceleration structure for its
ray-traced lightmap shadows every frame. The Radiance path does not read
either of them: it traces its own scene. Quiver now skips that work while
Radiance is active and refreshes the lightmap blocks that could hold a dynamic
light when Radiance stops. A map drawn with Radiance therefore does not pay
for classic shadows twice.

The skip is for the lightmap and classic-shadow work only. Indirect draw
buffers and meshlet work still run every frame, because the world draw uses
them on both paths.

The hardware path needs ray queries from the GPU driver. The software BVH is
for tests and desktop debugging; it is not fast enough to play on a Deck.
`quality_preset deck` turns Radiance off when the device has no ray queries.
`radiance_stats` reports the backend that actually ran. If it says software,
set `r_radiance 0` or use `quality_preset performance` until the driver
provides ray queries.

## Measuring, instead of guessing

```text
gpu_frame_time start
gpu_frame_time stop
```

reports whole-frame GPU samples. `gpu_stage_time start` / `stop` adds the world
and opaque-entity ranges. Stage ranges can overlap, so do not add them
together. Warm the shaders first, stand still, and compare the same view.

```text
radiance_stats
```

reports the active backend, receiver scale, interval budget and GPU
allocations. Run it after the map has loaded.

## If it is still too slow

Change one step at a time and look at the same view:

1. `r_radiance_resolution_scale 0.333` — one third instead of one half.
   The filter keeps the edges.
2. `r_clouds 0` — the painted sky of the map instead of the volume. This is a
   large fixed cost in an open view.
3. `r_ssao 0` — removes the contact darkening pass.
4. `r_oit 0` — classic alpha sorting instead of order-independent transparency.
5. `r_dof 0` and `r_bloom 0` — removes the lens and the glow. Both need the
   floating-point scene, so they only cost anything while Radiance is on.
6. `quality_preset performance` — classic lighting.

Do not lower `r_radiance_probe_spacing` to make it faster; it makes the probes
denser and the traces longer. `r_radiance_quality` above `0` also costs more.

## Continuing on a Steam Deck

If you are picking this work up on a Deck, read [the Steam Deck
handoff](steam-deck-handoff-2026-12-11.md). It has the build, config,
measurement and next-step details for that machine.

