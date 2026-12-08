# Post effects

Elective effects on the composed game image (OpenGL). All of them are off by
default. With none active, nothing below runs and the frame is the stock one.

Every effect is a **chain** of full-screen fragment passes run by one
executor (`runtime/src/gl_postfx.inc`). Three stages run in order, each from
a fresh copy of the image:

| stage | switch | chain |
|---|---|---|
| bloom | `[video] bloom = 0..2` (`PSX_BLOOM`) | built-in `bloom` |
| user | `[video] post_shader = "<file>.pfx"` or `"builtin:<preset>"` (`PSX_POST_SHADER`) | your preset, or built-in `fsr` / `fsr_balanced` / `fsr_performance` / `sharpen` |
| AA | `[video] antialiasing_mode = "fxaa" \| "fxaa_hq"` | built-in `fxaa` / `fxaa_hq` |

They run on whichever thread presents (the render thread included), before
hold-last capture, screenshots and the OSD. Smooth motion's generated frames
run bloom and the user chain; AA stays on real frames, as before. Passes
marked `generated reuse` (bloom's bright and blur passes) are not run again
on generated frames: those reuse the last real frame's glow and mask and run
only the rest (bloom's masked composite, over their own picture).

`source` is a full-size copy of the image, made only when a pass that runs
reads it; `source_down` is the image blitted straight to that pass's size.
Bloom reads only `source_down` and composites with `blend screen`, so it never
copies the full image. The executor
owns targets, programs, uniforms and GL state, and puts back everything it
touches.

## Preset format (`.pfx`)

```
pfx 1                              # required first line
pass <name>                        # the last pass writes the window
  shader <file.glsl|builtin:name>  # file paths resolve next to the preset
  input <sampler> <source|source_down|game|mask|depth|history|previous|<earlier pass>>
  scale <f>                        # target size as a fraction of the game rect (default 1)
  format rgba8|rgba16f             # default rgba8
  filter linear|nearest            # how later passes sample this target
  uniform <name> <f> [f [f [f]]]   # float .. vec4
  blend replace|screen             # last pass: write, or screen o + dst*(1-o)
                                   # onto the window (discard keeps dst exactly)
  generated reuse|run              # Smooth motion generated frames: keep this pass's
                                   # target from the last real frame (default: run)
```

A shader file is a GLSL 330 fragment body. It is appended to this header:

```glsl
in vec2 v_uv; out vec4 o;      // v_uv: 0..1 over the game rect, bottom-up
uniform vec2 u_rcp, u_size;    // this pass's target: 1/size and size in px
uniform ivec2 u_org;           // window origin of the game rect
uniform sampler2D <sampler>;   // one per input
```

Built-in shaders: `blur` (9-tap Gaussian along `u_dir`, in px), `fxaa`,
`bloom_bright`, `bloom_composite`, `fsr_easu`, `fsr_rcas` and `copy`. The built-in
presets are listed in `runtime/src/postfx_chain.c`; `post_shader` selects one
as `builtin:<preset>`:

- `fsr`: AMD FidelityFX Super Resolution 1.0 (MIT, notice in
  `postfx_chain.c`). EASU upscales the `game` input (render resolution) to the
  game rect in the window, then RCAS sharpens at `u_sharp 0.2` (stops; 0 is
  strongest). Most useful at a low internal resolution; at a scale that
  already fills the window EASU is a near copy and RCAS still sharpens.
- `fsr_balanced`, `fsr_performance`: the same two passes, but EASU and RCAS
  run at 0.75 and 0.5 of the game rect; a `copy` pass stretches the result
  bilinearly to the window. EASU costs 12 taps per output pixel, so this
  keeps FSR affordable on a large phone or tablet panel (an Adreno 650 at
  2880x1800 managed 40 instead of 50 fps with full `fsr`).
- `sharpen`: RCAS alone on the finished picture, `u_sharp 0.5`. A preset that fails to parse, or a pass that
fails to compile, is logged and its stage skipped.

Example: invert the image.

```
pfx 1
pass invert
  shader invert.glsl
  input u_tex source
```

with `invert.glsl` containing:

```glsl
void main(){ o = vec4(1.0 - texelFetch(u_tex, ivec2(gl_FragCoord.xy) - u_org, 0).rgb, 1.0); }
```

## The mask input

`mask` is 1 where the last thing drawn was a 3D primitive (proven from GTE
data, so it needs PGXP geometry) or an additive semi-transparent primitive
(blend modes 1 and 3). It is 0 where an opaque 2D primitive drew last, such as
a sprite, a fill or the HUD. Only while an active chain reads `mask` does every
draw keep that mark in stencil bit 1 (bit 0 is the PS1 mask-bit mirror). The
mark follows the picture through native-wide centre copies and Smooth motion
surfaces. At a real frame's present it is resolved in the presented surface's
own pixels (an R8 target sharing that surface's depth-stencil renderbuffer,
so no depth-stencil blit, which costs the CPU milliseconds on macOS) and mapped
to a window-sized R8 texture. Native-wide takes the centre's marks from the
hr surface directly. Generated frames reuse the newer real frame's mask. A chain that
does not read `mask` costs none of this.

Bloom uses the mask at both ends: only lit pixels feed its bright pass, and
only lit pixels take the glow back. HUD pixels are therefore never changed,
even next to a lamp.

## Depth, history, time and live uniforms

- `input <sampler> game`: the game image at render resolution (display size times the
  internal scale) before any upscale to the window, for upscalers such as FSR 1 EASU.
  Size via `textureSize`; the pass itself still covers the game rect in the window
  (`u_size`). Built once per present, only while a loaded chain reads it.

- `input <sampler> depth`: view depth `sz` (GTE screen z) of the presented frame, R32F at window
  size, rebuilt from the surfaces' PGXP depth (`zn = 1 - 512/(sz + 256)`); 0 where nothing 3D drew.
  Only built while a loaded chain reads it.
- `input <sampler> history`: this pass's own target from the last real frame (trails, temporal
  filters), including the final window pass. Generated frames do not update it. History starts empty after loading or resizing.
- `u_time` (host seconds since the chain first drew, reset on reload) and `u_proj` (latest GTE projection: `240/H`, screen
  centre in uv, aspect) are declared in every pass.
- Live uniforms: a title sets a preset `uniform` from game state with
  `psx_host_set_post_uniform(name, x, y, z, w)` (`host_overlay.h`), e.g. a light source projected
  to the screen; the preset value is the default until the first call.

## Tests

- `postfx_chain_test`: the format, built-in presets, errors and file import.
- `gl_bloom_test`: bloom on 2D, additive and 3D primitives, plus a HUD beside
  and over a lamp. Also an imported chain (byte-exact invert), the mask input
  (the HUD unlit, the 3D scene lit), a bad preset, a pass that does not
  compile, and GL state restored with every stage on. It runs on the caller
  thread and on the render thread.
- `gl_pfx_game_input_test`: the `game` input is never built without a chain
  that reads it, has display size times the internal scale (also after a live
  scale change, with the window unchanged), and a copy of it onto a window of
  the same size is byte-identical to the stock frame. Caller thread and
  render thread. The built-in `fsr`, `fsr_balanced`, `fsr_performance` and
  `sharpen` chains load, change the
  image and keep guest VRAM. Then the fixture runs itself on an OpenGL ES 3.0
  context (Android's path) and requires the same pixels for the plain frame,
  and all four chains (skipped without ES contexts and on Windows).
- `gl_post_aa_test`: FXAA on the pipeline. Its output is byte-identical to
  the former fixed pass.

The projection is a coherent latest CPU value. It is not associated with a
queued frame or an individual replay view; shaders requiring an exact camera
for a delayed or stereo image need corresponding frame/view metadata.
