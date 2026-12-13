# Steam Deck playtest profile

Use `+exec steamdeck.cfg` to apply the Deck profile at startup. For the
local HLD project, run the editor's installed executable from the Quiver checkout.

```sh
./build/vkquake -basedir ~/Desktop -game hld \
  +vid_fullscreen 1 +vid_desktopfullscreen 1 +vid_fsaa 0 +exec steamdeck.cfg
```

The profile draws the scene at 512×320 and uses KRU to reconstruct the
Deck's 1280×800 image. The interface uses the display resolution. The
profile enables triple-buffered VSync and Split Radiance Cascades
(`r_radiance 2`). Opaque
draws share the full-light resolve, probes are eight world units apart, and
the god-ray pass takes three steps per ray. On supported Vulkan devices, one
god-ray fragment covers a 2×2 block. These settings trade scene and lighting
detail for frame time. The profile sets `r_lensflare_ghost 0` to remove
the mirrored image of bright objects while keeping the flare sprites and bloom.

F9 playtests start in borderless fullscreen with KRU and 2× TENT. The
internal resolution is half the output on each axis, or 640×400 on the
Deck's 1280×800 display. Playtests inherit the editor's other visual
settings, including Radiance and post-processing. Returning from a
playtest restores the editor's video settings. During a scripted playtest,
the editor pauses drawing while its window is unfocused.

## KRU temporal upscaling

Open **Options → Video Options** and set **Upscaler** to **KRU temporal**.
From Native with TENT off, the menu selects a 40% render resolution, or 512×320 on the
Deck panel. You can then change **Render resolution** to trade image
detail for performance. On supported hardware, choosing KRU from the
menu disables MSAA. With TENT already selected, the menu chooses
640×400 and 2× TENT instead. KRU accumulates
jittered scene samples in display-linear color and sharpens the output
before the HUD is drawn. With the Radiance
receiver active, KRU uses tracked rigid-object motion and discards history
where depth or object motion cannot verify the surface.

KRU follows the camera exactly from one frame to the next, so a turn that
speeds up or slows down leaves no copy of an edge behind it. A surface thinner
than one render pixel, such as a wire, keeps its history for the few frames in
which no sample lands on it; a wider surface that is no longer where it was
does not. Beside a nearer surface, each output pixel follows whichever surface
its history shows there, and is remembered as that surface. A wall that a
figure has just uncovered is filled from the wall's own samples only, so
walking past a figure leaves none of it on the wall behind. The view model
stays with the view, not with the world behind it.

KRU needs single-sample depth (`vid_fsaa 0`) and Vulkan
buffer atomics on 64-bit shader integers. When KRU is unavailable for the
current video mode, the game uses the smooth filter. The smooth filter is
also available directly with `r_upscalefilter 1`.

## KRU with 2× TENT

On the Deck panel, select KRU, then **Options → Graphics → Antialiasing →
2x TENT**. The input changes to 640×400 for 1280×800 output. **AA mode**
offers Spatial, Temporal and Auto. Auto currently selects Temporal to
preserve detail at the lower raster cost. This is a provisional choice.
The shipped `steamdeck.cfg` still selects plain KRU at 512×320.

To try the combination after loading the profile, enter

```cfg
r_width 640
r_height 400
r_kru_tent 0
r_tent_lighting 0
r_tent 2
kru_stats
```

Check `kru_stats` again after the next frame to see the active path.
Use `r_kru_tent 1` for Spatial and `r_kru_tent 2` for Temporal.
See [how the filters work](tent.md#kru-with-2-tent).

For [uncapped performance tests](bench-kru.md), keep native no-AA lighting
at scale 0.2 (256×160). Compare `r_radiance_resolution_scale 0.2` (128×80)
and `0.4` (256×160) for both combined methods. Refine the scale for shadow
detail and lighting stability within the +3% median and +5% p95 GPU
limits across every scene. A recommendation needs measurements on the
physical Deck and a final check with normal VSync restored. The results
below cover the existing plain KRU profile.

## Controller controls

For mapping and playtesting from the controller, choose **Map Editor** from
Quiver's main menu. See the [map editor controller controls](map-editor.md#controller).

Use the **Gamepad** template for Quiver in Steam Input if the Deck is
sending desktop mouse and keyboard input. The left stick moves forward and
back and strafes side to side. The right stick aims.

| Button | Action |
| --- | --- |
| A | Jump / swim up |
| B | Crouch |
| X or R3 | Interact |
| Y | Reload the Glock |
| LB / RB | Previous / next weapon |
| LT (L2) | Hold and use the right stick to lean |
| RT | Fire |
| Left stick click | Run |
| D-pad up | Flashlight |
| Menu (☰) | Open the menu |
| View (⧉) | Map and score |

In conversations, use the D-pad or left stick to choose a reply. Press A, X,
or RT to advance or confirm.

The local HLD startup config clears the four keyboard arrow bindings for
movement and turning because Steam's Desktop layout emits those keys from
both the left stick and the D-pad. The arrows still navigate menus, and E,
S, D, and F handle keyboard movement.

New configurations get these bindings automatically. To apply them to a
saved configuration, add `+exec gamepad.cfg` to the launch command or run
`exec gamepad.cfg` in the console once. Use **Options → Controller → Button
Bindings** to change individual buttons.

## Measured on Deck OLED

The editor launched a freshly compiled `hld_e1m1` via F9. KRU reconstructed
the 512×320 scene at the panel's 1280×800 resolution, with Split Radiance
Cascades active. Wayland hardware presentation feedback measured the
physical 90 Hz display during focused play on AC power. Each capture ran
for about 11 to 19 seconds after at least four seconds of warmup.

| Playtest sample | Presented FPS | Missed refresh intervals |
| --- | ---: | ---: |
| Spawn | 90.00 | 0 |
| Rooftop turn | 90.00 | 0 |
| Accident route | 90.00 | 0 |
| Tunnel turn | 89.95 | 1 |
| Door route | 90.00 | 0 |
| Lower shaft route | 90.00 | 0 |
| Southern shelf | 90.00 | 0 |
| Walking and turning around Gus | 89.99 | 0 |
| Walking and turning around Gus with flashlight | 89.78 | 4 |
