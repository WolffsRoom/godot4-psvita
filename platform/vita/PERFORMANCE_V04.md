# Godot 4 Vita v0.4: performance groundwork

Techniques taken from a commercial-style PS Vita port (RE4 GameCube → Vita)
and applied to this runtime. Every item can be switched off for A/B runs on
the console.

## 1. Measure on the console

- `godot_stdout.log` is line-buffered now. `print()` used to stay in the
  buffer and the file was left empty on the device.
- `[vita-prof]` (every 300 frames, `godot_stderr.log`) also reports
  `frame_avg`, `frame_max`, `physics_ticks_per_frame`, `slow33` and `slow50`
  (frames over 33/50 ms). `physics_ticks_per_frame` above 1 at 60 Hz means
  the game fell behind and the engine is running extra physics ticks, which
  makes it fall further behind.
- `debug/vita/profile_nodes` (project setting, off by default): prints the 8
  slowest nodes of each window as `[vita-prof-nodes]`, with `_process` and
  `_physics_process` time per frame and the script file.
- Performance custom monitors for an on-screen HUD:
  `vita/frame_ms`, `vita/frame_max_ms`, `vita/process_ms`,
  `vita/physics_scripts_ms`, `vita/physics3d_ms`, `vita/render_ms`,
  `vita/physics_ticks_per_frame`, `vita/slow_frames_33ms`
  (`Performance.get_custom_monitor(&"vita/frame_ms")`).

## 2. Textures

The GXM path samples level 0 only. `texture_2d_initialize` now extracts
level 0 before decompressing and converting, instead of decoding the whole
mip chain and discarding it. Loads over 20 ms are logged as `[gxm-tex]` with
the time spent copying, decoding, converting and scanning alpha.

## 3. Shader binaries

`vita_gxm_canvas_shader_create` keeps compiled fragment programs:

1. `app0:shadercache/<hash>.gxp` (shipped in the VPK; used even when the
   on-device compiler is off),
2. `ux0:data/<game>/shadercache/<hash>.gxp` (written after the first
   successful compile),
3. `ux0:data/<game>/shadercache/<hash>.fail` (a source that failed is not
   compiled again).

Entries are checked with `sceGxmProgramCheck` and their size before they
reach the shader patcher. To ship a harvested cache, copy the device's
`shadercache` folder into the VPK root. Delete the folder after changing the
translator.

## 4. Build flags

`vita_hot_o2=yes` (default) builds GDScript, Godot Physics 3D and the fog
module with `-O2` in the `optimize=size` template. The rest stays `-Os`.
`vita_hot_o2=no` restores the previous build for comparison.

## 5. Work on another core

`FogFluidSim.set_async(true)` runs `step()`+`build()` on a worker thread
pinned to user core 2 (main thread on 0, audio on 1). `post_step_build()`
queues a frame, `take_result()` returns the last finished one. Any call that
touches the simulation first waits for the job; if the worker has not
started it yet, the caller runs it itself, so it cannot deadlock. Physics
queries (`bake_rows`, `shift`) stay on the main thread.

Not done yet (planned): render thread with a command ring, GPU fence based
freeing, textures converted to GXM formats at export time.
