# Changelog

## 1.4.0-LH.3 (draft, not released)

LHedit build on top of upstream 1.4.0.

- Exhaust (LFSP, `[Damage]` in `lfsp.ini`): the smoke of a damaged engine now comes out of the tailpipes of the
  car model, `ExhaustPipes`/`ExhaustSide` only where the model has none. LFSP drives the particle system
  `VehicleExhaust` itself: fixed rate, the damage sets the opacity; its look is set by `ExhaustSpeed`, `ExhaustRise`,
  `ExhaustLifetime`, `ExhaustStartSize` and `ExhaustEndSize`.
- Exhaust steam without damage: a little with the car standing (`ExhaustIdle`), all the time in rain (`ExhaustRain`),
  more in snow (`ExhaustSnow`).
- Renamed in `lfsp.ini`: the section `[TyreSmoke]` is now `[TireSmoke]`, its key `TyreWidth` is now `TireWidth`. The old names are no
  longer read, so own values have to be moved to the new section.
- Tire smoke builds up more slowly and is thinner and brighter, a dense cloud stays longer (`Opacity`, `RampTime`,
  `LifetimeDense`). Your own tires also smoke in the cockpit view (`Cockpit`), and in rain where a roof keeps the road dry.
- Exhaust smoke of a damaged engine starts at less damage and is denser and darker (`ExhaustSmokeStart`, `ExhaustSmokeFull`,
  `ExhaustSmokeMin`, `ExhaustSmokeMax`).
- Skid marks in grass and dirt look like torn up earth in the light of the track, and marks begin and end softly, also between road and
  grass (`[World] SkidMarkSoil`).
- New light for the track by day (dx11z, `[SunShadows]`): a sun with real shadows of rocks, trees, bridges and cars
  (`NewLight`, `Distance`), stronger lamps (`LampColour`, `LampsDay`, `LampsNight`), a visible sun if wanted
  (`VisibleSun`). Tracks without a sun keep the light of the game. Trees are lit as round
  crowns, house fronts, bridges and fences only on the side of the sun; signs, crates, animals and smoke get the new light too, also in mirrored races.
- Baked light (dx11z, `[BakedLight]`): light from the sky and light thrown back by ground, walls and lamps, for the track
  and the cars, at night with moonlight (`Night`, `NightMoon`). Worked out once per track in the background, for all
  tracks ahead while the menu is open (`InMenu`), and kept in `drivers/dx11z_light`;
  from then on it is there from the first picture of a race.
- Water (dx11z, `[Water]`): it mirrors sky and scenery from every view (`ReflectionAnyAngle`, `ReflectionTrack`), and has
  long waves with ripples like a sea (`SeaWaves` and the other `Sea...` keys).
- Wet road (dx11z, `[Wet]`): the road gets wet, mirrors sky, cars and lamps, and dries again; puddles.
- Light of the instruments (dx11z, `[Lights] InstrumentGlow`, `InstrumentGlowColour`): with the light switch on, the scales and
  needles on the dashboard of your car shine.
- Fallen leaves (dx11z, `[Leaves]`): autumn leaves lie among groups of trees, on the road and beside it, and passing cars whirl
  them up as in the intro of the game. Wet leaves stick to the ground.
- Grass (dx11z, `[Grass]`): wheels on grass tear out blades, tufts and lumps of earth that fly on their own path, bounce and
  stay on the ground for a while, with dust when it is dry. In place of the grass effect of the game.
- Crash parts (dx11z, `[Crash]`): in a hard impact sheet metal in the colour of the car, plastic, glass of the lamps, screws
  and rubber strips fly off, stay on the road for a while and are thrown up again by other cars.
- The frame of a hard impact takes less time (dx11z): the new shape of the car reaches reflections and shadow over a few frames.
- Smoke, spray and dust are as bright as the place they are in (`[Particles] TrackLight`) and are mixed with finer steps, no
  hard edges in dense smoke (`FineMix`). They are drawn at half the resolution, dense smoke costs far less (`HalfRes`).
- Traffic cars have the warmer headlights of older cars (`[Lights] TrafficLightYear`, `TrafficLampColour`), lamps of the
  track shine in the paint (`[CarReflections] TrackLamps`), skid marks stay longer (`[World] SkidMarks`).
- Right stick camera (`[StickCamera]` in `nfs5_enhanced.ini`): turns the race camera, looks behind, the sound turns with it.
- A car that touches a wall no longer jumps to the side (`[CarFixes] WallTurnSpeed`, B52).
- The rev counter needle in the cockpit of the 935/78 follows its dial (`[CarFixes] TachNeedleFix`, B53).
- Lights of far cars no longer shine through the ground (`[Dx11] LampGlowDepth`), the reflections of lamps in the rain only
  lie on the road (B55).
- Picture for HDR displays (dx11z, `[Hdr]`, off by default).
- The texts of the INI files are shorter and in plain words.
- Soft particles (dx11z, `[Particles] SoftDistance`): smoke, dust and spray fade out where they meet the road, a car
  or a wall, instead of a hard line.
- Wet cars (dx11z, `[Weather]`): drops keep their real size at any distance (`CarDropMinPixels` now 0). Drops too
  small to draw roughen the mirror of the paint (`CarDropFar`), and now and then one of them glints in a bright light
  (`CarDropGlints`).
- Snow on cars also lies on faces pointing forward, bumper and front, no more hard edge to the bonnet
  (`[Weather] CarSnowFront`, B43).
- Opponents: the rear window is no longer partly see-through (`[Dx11] CarGlassLast`, glass after the other parts of
  a car, B42); coupés no longer get the convertible top.
- Car reflections at dusk, at night and in storms: the sky and the fog colour in the reflection are darkened like
  the world, cars are no longer too bright (B47).
- Car simulation, two sign errors of the original game (`[CarFixes]` in `nfs5_enhanced.ini`):
  - `ObjectDamageSideFix` (on): a diagonal hit on a round obstacle (pole, lamp) dents the corner that hit it, not
    the opposite one (B44).
  - `YawTorqueFix` (off): unequal braking or drive forces left and right turn the car the right way; braking with
    two wheels on grass no longer pulls it towards the grass (B45). Changes the handling at the limit, the game was
    tuned with the error, so it stays opt-in.
- More than 9 cars (`[Cars] MaxCars` in `lfsp.ini`): the interpolation of `nfs5_enhanced` now moves all race cars.
- GT1 camera: works in every view of a split screen and can be turned off (`[CarFixes] Gt1Camera`).
- Fixes: the gamepad enumeration stops at a full device table (the original wrote past it); a late old timer thread
  no longer runs beside the new one; null check in the menu list; on errors `hud_scaling` undoes only the HUD
  redirection, loading screen and speedometer style stay; the crash log names the real dump path.
- A warning in the log when `Porsche.exe` is loaded at another address (`lfsp.asi` and dx11z need the fixed load address), with
  separate messages for a wrong `Porsche.exe` and forced ASLR.
- LFSP: removed the experiments `RebuildMode`/`RebuildMethod` 2; `[Traffic] Heavy` default 12; `TvSoundDistance` 3.
  Every build checks the defaults of `lfsp.ini` against the code and stops on a difference.
- Diagnostics (off by default): `[Dx11] LampGlowMeasure` logs how much of the lamp glows is hidden,
  `[CarFixes] DamageCullFix = 3` skips the plane test for all cars, `[Weather] SnowDebug = 5` shows the far drops.

## 1.4.0-LH.2 (2026-12-06)

LHedit build on top of upstream 1.4.0.

- Package: LFSP (`lfsp.asi`, `lfsp.ini`) is part of every LHedit release, `nfsp_texpool` stays an optional extra
  download. The README says so in its overview, and its installation steps now match the folders of the package.
- Tire smoke (LFSP, new `[TyreSmoke]` in `lfsp.ini`): smoke from tire heat instead of the game's on/off smoke. Only a
  hot, sliding tire smokes; the smoke trails behind the car, rises while warm, drifts with the wind, and a spinning
  wheel throws it back along the ground. `[Debug] SmokeInfoKey` shows its values in a panel.
- Body panels of damaged cars no longer vanish depending on the camera angle (`[CarFixes] DamageCullFix`, B37).
- The steering wheel no longer shows through roof and glass of cars far away (`[Dx11] CarDepthBias`, B39).
- Car reflections: on white, ivory and beige cars the parts with the paint colour shine again (B38).
- Mirrored menu pictures no longer show a thin line or gaps at high resolutions (`[Dx11] MenuFlipFix`, B40).
- LFSP settings: every key of `lfsp.ini` has a built-in default, missing keys and values outside their range are
  reported in `lfsp.log`, and out-of-range values are limited to the range. The reload key is now `END`
  (`F5` hides the HUD in the game); dx11z reads `lfsp.ini` again on reload as well.
- LFSP fixes: the exhaust smoke no longer jumps from one side of the car to the other (`ExhaustSide`: + = right);
  roof and window sounds are played on a thread of their own; replays with up to 9 cars no longer write a side file;
  a crash when reloading with an empty traffic paint list; opponent headlights could take the model year of an old car.

## 1.4.0-LH.1 (2026-11-23)

LHedit build on top of upstream 1.4.0.

- New from upstream: the `[CarFixes]` section with the car and part data fixes, on by default.
- `GameplayRedirect` stays `0` in the shipped INI: LFSP reads the car `.tpg` files itself and would not see
  the replaced ones, and the HD textures of the replaced car textures are not checked yet.
- The LHedit choices for the draw distance stay (`OcclusionEdge`, see 1.3.0-LH.2).
- Car reflections: windows reflect now (a depth offset meant for headlight beams hid the reflection on them), the
  interior stays matte, and the sky is looked up by its direction in the world, so bonnet and roof no longer change
  colour with the camera (`SkyByDirection`).
- Ambient occlusion: no more facet pattern on the road (`AngleBias`), fuller shadow under cars (`Fill`), three quality
  levels (`Quality`), fade distance in metres (`FadeDistance`).
- The action camera stops at track walls (`ActionWallCheck`).
- The in-game settings menu is removed, it broke the Windows screenshot shortcut. All settings stay in the INI files.
- The INI files are in English, grouped and explained. Old measuring code and settings are removed.
- `nfsp_texpool` is now a separate, optional download (`nfsp_texpool_v1.4.0-LH.1.zip`). Recommended for HD textures and
  on PCs with 4 GB RAM or more.

## 1.4.0 (2026-11-23)

- NFS5 Essentials V2 by ND4SPD Racer is included as a data overlay in the new `GameplayFixes` folder,
  which goes next to `Porsche.exe`. The game reads files under `FEData` and `GameData` from there when
  an override exists, the original files on disk stay untouched. It brings the official addon cars
  911 GT2, 911 GT3, 928 GTS and 959, fixed car textures and palettes, the corrected km/h speedometer
  at night and the Essentials `nfs5.car` and `nfs5.prt`, with their balance, price and tuning changes.
  `GameplayRedirect` in `[IO]` turns it off, `GameplayRedirectTrace` logs every redirected file.
  Details, checksums and credits are in `docs/ESSENTIALS_V2_INTEGRATION.md`.
- New `[CarFixes]` section, fixes to the car and part data applied in memory after loading. Entries
  that a data pack such as `GameplayFixes` already corrected are left alone.
  - `FixCarDatabase`: the '96 911 Carrera 4S (993) pointed at a misspelled sim file and drove with
    `default.sim`. The dash and camera offsets of the '92 928 GTS are restored when an older add-on
    pack overwrote them.
  - `FixPartBugs`: the 996 Stage 4 supercharger had a torque value of 1110 instead of 110 at 7500 RPM
    (about 1065 HP), the 930 Turbo High Performance Exhaust had an all zero torque curve, and the
    Heavy Duty Shocks were a downgrade.
  - `FixPartQuirks`: stray drag on the 356 Street Performance Springs and 356A 1300 engine upgrade,
    the Boxster hardtop cut drag by 20% (now 2%), 944 Bumpers #2 had no downforce, the 993 Extra
    Stiff Sway Bar weight and the grip of the 993 slicks.
  - `FixSuperchargerFlag`: supercharger kits never set the forced induction flag, the game looked for
    the subcategory `Supercharged` while the parts say `Supercharger`.
  - `FixEngineSwaps`: an engine swap updates the redline, and is applied before the engine bolt-ons,
    so the order of the part slots no longer wipes their torque gains.
  - `FixSpringLowering`: the ride height slider of the car setup no longer undoes the lowering of
    the springs.
  - `FixWetTireTable`: slicks lose grip on wet asphalt instead of keeping their dry bonus, and rain
    tires stay at least as good as stock tires on wet dirt, grass and snow.
- Intro and menu movies are enlarged once on the GPU, from the original frame, with a bicubic filter
  (`MovieFilter`, `MovieSharpness` in `[Dx11]`). The game doubled every frame in software and the
  graphics driver stretched the result, which left scan lines. The color of a frame is interpolated
  instead of repeated for two pixels. A movie as wide as the screen fills the window, its black bars
  cut and its aspect ratio kept (`MovieFill`). Needs the DX11 driver, `Upscale` in the new `[Movie]`
  section turns it off. Not tested with `ThrashDriver = dx`, where the game keeps scaling the frames.
- The included ini forces 16x anisotropic filtering (`Anisotropy` in `[Dx11]`), it used to leave it
  to the game.

### Fixes

- The plugin works when Windows loads `Porsche.exe` at another address than `0x00400000`, for example
  with Mandatory ASLR (Exploit Protection, "Force randomization for images") turned on. Before, every
  hook failed with `signature mismatch, found <unreadable>`. Game addresses are rebased at run time and
  signatures ignore operands the loader relocated. The build is still identified by timestamp and image size.
- Interpolation did not install on some copies of `Porsche.exe` because the signature of the
  render call site compared the call target. The target is no longer part of the signature.
- The DX11 driver computed exponential fog from the depth buffer value instead of the distance to
  the eye, so its density did not match the stock driver. New `FogEnabled` in `[Dx11]` turns fog off.
- Projected headlight beams flickered against the road surface with the DX11 driver, they are now
  drawn with a small depth bias.
- Scenery floated in the air with a raised draw distance. One of the two object limits that 1.2.0
  tied to the draw distance keeps its stock value again, and the occlusion range is measured to the
  center of an object instead of its edge.
- The bumper camera of the 911 GT1 had the wrong perspective, patch 3.5 sends that view to the routine
  of another camera. The original routine is restored for the GT1 only, every other car and modified
  car data keep the camera of 3.5.
- A menu scroll bar could stay in drag mode after the mouse button was released outside of it, and
  the list kept following the mouse. This is fixed with `Scroll = 0` as well.
- On mirrored tracks the stereo was swapped, a car passing on the left was heard on the right. The game
  mirrors the listener as well as every car, and the two cancel out. Now only the cars are mirrored,
  new `MirrorPanFix` in the new `[Audio]` section.
- An unsupported `Porsche.exe` no longer has its memory touched when the game exits, and the Thrash
  driver leak fix is applied again when the game reloads the driver.

Thanks to [TheGooselinger](https://github.com/TheGooselinger), [glauberlima](https://github.com/glauberlima),
[L0calH0rst](https://github.com/L0calH0rst) and [properly-strawberry](https://github.com/properly-strawberry)
for the contributions.

## 1.3.0-LH.2 (2026-11-12)

LHedit build on top of upstream 1.3.0 plus the merged pull requests up to `8b7acf6` (#21, #23, #25 to #31).

### LHedit

- Stereo on mirrored tracks: a car passing on the left was heard on the right, because the game mirrored
  the sound listener and the car positions. `[Audio] MirrorPanFix` in `nfs5_enhanced.ini`, on by default
  (also sent upstream as a pull request).
- Traffic keeps its distance (B31): the game let traffic always drive a bit faster than the car in front,
  so it closed up and pushed buses and cars ahead of it. LFSP keeps a gap bumper to bumper, with the length
  of the car in front, plus a time gap (`[Traffic] FollowGap`, `FollowTime`).
- Weather in the race (LFSP `[Weather]`): a weather entry (original, rain, snow) in the track selection,
  rain and snow strength, no rain under bridges and in tunnels, windshield drops that run off with the airflow.
- Menu camera (LFSP `[Camera] MenuCam*`): hold the right mouse button in the 3D rooms of the menu to move
  the camera freely; the turntable stops meanwhile.
- Car reflections (dx11z, `[CarReflections]` in `lfsp.ini`): measurement of the game's environment layer and
  an own reflection pass over the car body with Fresnel, blur and matte parts. Experimental, off by default.
- dx11z: batches go into a vertex and index ring, draw constants are only uploaded when they change; the water
  reflection reads stencil and depth single sampled; skid marks in their own batches; GPU timing in the measure log.
- `nfsp_texpool`: `RamPoolMB` enlarges the main memory pool "RAM".
- LFSP measuring tools for reverse engineering, all off by default: `[SimTrace]` (field access of the car
  simulation data), `[Debug]` `ForceCops`, `WeatherLog`, `StateLog`, and `[Coverage]` (first call of each
  function with caller and game state).
- Exponential fog with the eye depth (#23) in the LHedit scene shader as well, the water reflection
  fogs the reflected point.
- Essentials V2 (#21) is included, but `GameplayRedirect = 0` in the shipped INI: LFSP reads the car
  `.tpg` files itself and would not see the replaced ones, and the HD textures of the replaced car
  textures are not checked yet.
- Not taken from #16: the `0x20` objects keep the extended draw distance and `OcclusionRange` stays
  distance minus radius; the far floating pieces are closed by `OcclusionEdge`.
- The addresses of the occlusion edge test are `GameAddr` values (relocated image base, #28). LFSP,
  `nfsp_texpool.asi` and the dx11z hooks still expect `Porsche.exe` at `0x00400000`.

### Upstream

- Intro and menu movies are enlarged once on the GPU, from the original frame, with a bicubic filter
  (`MovieFilter`, `MovieSharpness` in `[Dx11]`). The game doubled every frame in software and the
  graphics driver stretched the result, which left scan lines. The color of a frame is interpolated
  instead of repeated for two pixels. A movie as wide as the screen fills the window, its black bars
  cut and its aspect ratio kept (`MovieFill`). Needs the DX11 driver, `Upscale` in the new `[Movie]`
  section turns it off. Not tested with `ThrashDriver = dx`, where the game keeps scaling the frames.

#### Fixes

- The plugin works when Windows loads `Porsche.exe` at another address than `0x00400000`, for example
  with Mandatory ASLR (Exploit Protection, "Force randomization for images") turned on. Before, every
  hook failed with `signature mismatch, found <unreadable>`. Game addresses are rebased at run time and
  signatures ignore operands the loader relocated. The build is still identified by timestamp and image size.
- Interpolation did not install on some copies of `Porsche.exe` because the signature of the
  render call site compared the call target. The target is no longer part of the signature.
- Exponential fog uses the eye depth again, `FogEnabled` in `[Dx11]` (#23).
- Porsche 911 GT1 bumper camera perspective (#25), anisotropic filtering 16x by default (#26),
  stuck scrollbar drag in the menus released (#27).
- Optional NFS5 Essentials V2 overlay in `GameplayFixes/` with `GameplayRedirect` in `[IO]` (#21).
- No MSVC warnings any more, `/WX` for `nfs5_enhanced` and `dx11z`, CI build for pull requests (#29, #30).

## 1.3.0-LH.1 (2026-10-23)

LHedit build on top of upstream 1.3.0 (menu scrolling, Hor+ culling, `OcclusionRange`, wheel
suspension at LOD 0 and the lamp glow depth fix are now part of upstream).

### Direct3D 11 renderer (dx11z)

- Lighting and water reflections working together with LFSP (`lfsp.asi` / `lfsp.ini`): lamp data,
  headlight tint by model year, high beam, tail/brake/signal/reverse glows, water reflection queue.
  Without LFSP these features stay off.
- The racer list is read through `LfspCarList`.
- Distance measure log.

### Detail

- The sides of distant objects are tested against the occlusion walls as well
  (`OcclusionEdge`, `OcclusionEdgeRange`), no more single track pieces floating in gaps.

### Texture pool

- `nfsp_texpool.asi` (own CMake target, `nfsp_texpool.ini`): the in-race texture pool `DTEX` grows
  from 24 MB to `TexturePoolMB` (default 256 MB), so HD textures no longer crash the game.

### Build

- GitHub Actions workflow builds the release package (Win32, MSVC) for every `v*` tag.

## 1.3.0 (2026-10-23)

- Menu lists (cars, paints, tracks and others) scroll with the mouse wheel over the list, and with
  the arrow keys, `Page Up`, `Page Down` and `Home`, `End`. The game only moved them by dragging the scroll
  bar. New `[Menu]` section: `Scroll`, `WheelRows` (rows per wheel notch, default `3`) and
  `WheelSelect` (the wheel over a closed drop down list picks the next or previous entry).

### Fixes

- Sky and track chunks were culled with the narrow 4:3 field of view even with `HorPlus` on, so
  ground and sky near the screen edges could be missing on wide monitors. Culling now uses the
  same widened field of view as the picture.
- Ground pieces close to the car were dropped by the occlusion test against the track's walls.
  That test runs in the top view without height, so from a slightly raised spot nearby ground was
  hidden although it is in plain sight. New `OcclusionRange` (`[Detail]`, default 220m) keeps
  objects closer than that drawn. `0` restores the original test everywhere.
- Wheels never received their suspension travel at LOD 0, the model `FullCarDetail` selects, and
  stayed fixed to the rolling body instead, sinking into the ground on the outside of a bend and
  lifting on the inside.
- Lamp glow sprites (headlights, tail lights) round their depth bias to 0 beyond about 90m and
  z-fight with the lamp lens of the car model, turning part of the glow black; this also happens
  in the stock game.

  Thanks to [L0calH0rst](https://github.com/L0calH0rst) for the contribution.

## 1.2.0 (2026-10-19)

### Controllers

- New `[Controller]` section: gamepads through SDL3 (`SDL3.dll`, loaded at run time). DualSense,
  DualShock 4, Xbox, Switch Pro and every other pad SDL knows work without DS4Windows or similar.
- Pads can be connected and disconnected at any time, the one pressed last is used.
- The game sees a single controller that is always present and listed right after the keyboard,
  so bindings are no longer lost between starts. The game reset all bindings whenever the
  controller a binding pointed at was missing or listed at another place.
- DirectInput copies of pads SDL reads are left out of the list (`HideHandledDevices`).
- Modern default bindings for the gamepad (`TriggerBindings`): right trigger accelerate, left
  trigger brake, left stick steer, A hand brake, B camera, X look behind, Y reset car, shoulders
  shift up and down.
- Force feedback is played as rumble (`Rumble`, `RumbleStrength`).

### Direct3D 11 renderer

- Much less CPU time per frame: a repeated render state no longer ends the batch, vertices and
  indices go through ring buffers instead of a buffer discard per draw, and constants, states,
  textures and samplers are only rebound when they change.
- The sun glare probe copies only the 4x4 pixels it reads, it used to scale the whole frame, up to
  4K with 4x MSAA, down to the game size five times a second.
- The sun glare probe no longer waits for the GPU. It gets the pixels of its previous read, 200 ms
  earlier. The game turns the lens flare off for the race once these reads average more than
  5 ms, which waiting for a busy GPU easily took.
- Partial clears no longer create a blend state each time.
- Texture handles are looked up instead of read, a stale handle from the game no longer touches
  freed memory, and freeing textures no longer searches the whole list.

### Fixes

- The resolution list in *Options > Graphics* skipped the last mode of the driver table, which is
  the largest display mode in 32 bit, for example 2560x1600x32 on a 2560x1600 display.
- Without saved options the screen size started at 640x480x16, it now starts at the desktop size
  in 32 bit.
- The screen size is saved as the mode itself. The game kept its position in the list, which
  pointed at another mode as soon as the list changed, after a monitor or driver change or with
  `UnlockResolutions`. Positions in older saves are still read.
- The Direct3D 11 driver lists the display modes sorted by size and color depth.
- Distant scenery is drawn consistently. Two kinds of scenery objects had fixed limits of 600 and
  700 m that ignored the draw distance, so with `DrawDistanceScale` above 1 they vanished while
  the rest was still drawn. Buildings floated in the sky and ground was missing under them. Both
  limits now follow the draw distance.
- The far clip plane leaves room for large pieces of scenery, they were sliced at the horizon
  and flickered in and out as single triangles.
- New `MinDrawDistance` draws at least a fixed distance at every spot of the track, the track
  data keeps it short in many places for the hardware of 2000s.
- `DrawDistanceScale` defaults to 2, the included ini used 10.
- `ThrashDriver` and `LodDistanceScale` had different defaults in code and documentation.
- The Thrash Driver registry override could write a longer name than the buffer of the game held.

## 1.1.0 (2026-10-13)

### Direct3D 11 renderer

- New graphics driver `dx11z.dll`, a Direct3D 11 implementation of the game's THRASH driver
  interface that replaces the DirectX 7 `dx7z.dll`. It is now the default (`ThrashDriver = dx11`),
  `ThrashDriver = dx` returns to the stock driver.
- The fixed function pipeline of the original driver is emulated in shaders: two texture stages
  with all combine modes the game uses, specular, alpha test, vertex and table fog, the depth bias
  and flat shading quirks of `dx7z.dll`.
- The 640x480 garage and showroom are rendered at the size they cover on the display, races
  at their own resolution. Previously this needed DDrawCompat.
- Multisample antialiasing (`Antialiasing`, up to 8x) and optional forced anisotropic filtering
  (`Anisotropy`).
- Window modes: borderless, exclusive fullscreen at the desktop resolution, or a resizable window
  with a configurable size (`WindowMode`, `WindowWidth`, `WindowHeight`). The display mode is never
  changed to 640x480.
- `VSync` on or off, with tearing support where the system allows it.
- Alt+Tab: the full screen modes minimize when another program is activated and come back on
  return (`MinimizeOnFocusLoss`). The game's own focus grabbing, which pulled it back in front right
  after Alt+Tab, is ignored while another program is active.
- Intro and menu movies play, through the same front buffer path the game uses with the stock
  driver, in 16 bit menus as well as 32 bit modes.
- The game brightness option is applied on present instead of through the display gamma ramp.
- The window is per monitor DPI aware, so Windows scaling does not stretch the picture.
- Every display mode of the monitor is offered, the stock driver kept only about 30.
- The device is released when the game shuts the driver down, so the process always exits.
- `dx11z.log` next to the driver records the device, window and video mode changes. `Trace` in
  `[Dx11]` adds a call trace for bug reports.
- New `[Dx11]` section in `nfs5_enhanced.ini` with all of the above.

### Other

- DDrawCompat is now optional and only needed with `ThrashDriver = dx`.

## 1.0.0 (2026-10-12)

First release.