# dx11z.dll, Direct3D 11 THRASH driver.

Experimental replacement for the stock `dx7z.dll`. It exports all the required entry points, keeps the D3D7
render and texture stage state that dx7z would have set, and draws the game's pre transformed vertices with
a shader that emulates the fixed function pipeline.

* The game renders into an off screen target, by default at the size the picture covers on the
  display and with 4x MSAA, which is fitted with its aspect ratio into a borderless flip model swap
  chain covering the monitor. Locks and rectangle copies see a game sized copy of the frame,
  writes are scaled back onto it.
* Settings live in `[Dx11]` of `nfs5_enhanced.ini`: `ResolutionScale`, `Antialiasing`, `Anisotropy`,
  `WindowMode` (borderless, exclusive fullscreen at the desktop resolution, or a resizable window)
  `WindowWidth` / `WindowHeight` for the window, `VSync` and `MinimizeOnFocusLoss` for Alt+Tab.
* All D3D objects are released in `THRASH_restore`, so the process can exit.
* Brightness (internal state `2E`) is applied on present instead of through the display gamma ramp.
* Lock and read back go through a staging copy of the frame, the lock is 32 bit BGRA.
* Small reads, the sun glare probe, copy only the pixels they need from the render sized frame
  instead of scaling the whole frame down first.
* Repeated render states keep the batch going, geometry is appended to ring buffers with
  `NO_OVERWRITE`, and states, constants and resources are only bound when they change.

## Use

Copy `dx11z.dll` to the game's `Drivers` folder and set `ThrashDriver = dx11` under `[Compat]` in
`nfs5_enhanced.ini`, or set the registry value Thrash Driver to `dx11`. The driver writes `dx11z.log`
next to itself.

## Source files

`src/driver.h` declares the `Driver` class; its methods are spread over files by feature:

| File | Content |
| --- | --- |
| `driver.cpp` | Device, shaders, start up, release and the shared helpers |
| `driver_window.cpp` | Game window, swap chain, render size, video modes |
| `driver_config.cpp` | `[Dx11]` of `nfs5_enhanced.ini`, the dx11z keys of `lfsp.ini`, reload while running |
| `driver_frame.cpp` | THRASH frame buffer calls: clear, page flip, present, lock, movies, read and write |
| `driver_texture.cpp`, `driver_state.cpp` | Textures; D3D7 render states and the state cache |
| `driver_draw.cpp`, `driver_pipeline.cpp` | Batches and `Flush`; `ApplyPipeline` (shaders, blend, depth, constants) |
| `driver_hooks.cpp` | Hooks into `Porsche.exe` and patch helpers |
| `driver_lights.cpp`, `driver_lamps.cpp` | Headlights, tail lights, high beam; lamp glow visibility |
| `driver_car.cpp`, `driver_carrefl.cpp` | Car parts, glass, depth bias; car reflections |
| `driver_reflect.cpp`, `driver_ao.cpp` | Water and mirror reflections, sky edge; ambient occlusion |
| `driver_weather.cpp` | Rain, snow, clouds, wet surfaces |
| `driver_debug.cpp` | Debug and measuring code (trace, pixel probe, smoke panel, measure logs) |
| `texture_cache.cpp` | `dx11z_textures.cache`: hash and alpha facts of large textures, so only the first start computes them |
| `log_writer.cpp` | Writes `dx11z.log` from a thread of its own, so a frame never waits for the disk |
| `state_cache.h`, `state_cache_check.cpp` | The context with a memory: leaves out state calls that change nothing; its test mode |
| `batch_bounds.cpp` | Smallest and largest values of a batch (SSE2) |
| `car_refl_vertices.cpp` | Inner loops of the car reflections: corners, fingerprints of a part (SSE2) |
| `frame_log.cpp`, `cpu_profile.cpp` | Frame log and CPU profile (`[Debug]` in `lfsp.ini`) |
| `paint_mask.cpp`, `formats.cpp` | Paint mask of the cars, pixel formats |
| `thrash_exports.cpp` | The exported THRASH entry points |
| `driver_internal.h` | Helpers that more than one of the files above use |
| `shaders.h` | HLSL sources, one header per feature (`shaders_scene.h`, `shaders_reflect.h`, ...) |
