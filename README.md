# NFS5 Enhanced (LHedit) - Need for Speed: Porsche Unleashed Enhanced Patch but expanded


## Overview

### Original Mod (`nfs5_enhanced`)
**NFS5 Enhanced** is an *enhanced vanilla* patch for *Need for Speed: Porsche Unleashed*. It deliberately avoids modifying or expanding the game's visuals, lighting, cars, tracks, or graphics features—focusing strictly on broad compatibility, Hor+ widescreen projection, 640x480 HUD scaling, high-refresh-rate simulation interpolation (64 Hz), native SDL3 controller support, and modern Windows 10/11 crash fixes. It introduced a modern replacement Direct3D 11 THRASH driver (`dx11z.dll`).

For general errors, base setup explanations, or core troubleshooting, please refer to the original [nfs5_enhanced repository](https://github.com/iArtorias/nfs5_enhanced) first.

### LHedit Enhancements (`nfs5_enhanced_LHedit`)
Unlike the original mod which intentionally kept vanilla visuals unchanged, **LHedit** actively expands the visual and features of the game. Built on top of NFS5 Enhanced v1.4.0, LHedit enhances `dx11z.dll` with real-time player and opponent headlight illumination (including high beams), tail/brake/signal light glows, real-time water reflections, special alpha edge (`B4`) and back-face geometry (`B8`) passes, as well as extended Hor+ widescreen sky and world culling hooks.
For new features, the additional plugin **LFSP** ("Love for Speed Porsche", `lfsp.asi` with its settings file `lfsp.ini`) is used. It exists only in nfs5_enhanced_LHedit.

### What you get
Each LHedit release comes as one package with everything needed: `nfs5_enhanced.asi` with `nfs5_enhanced.ini`, the DX11 driver `dx11z.dll` with its low beam light map `headlights_low.bmp`, `SDL3.dll` and **LFSP** (`lfsp.asi`, `lfsp.ini`). LFSP is part of the package, there is nothing extra to download for it.

**nfsp_texpool** (`nfsp_texpool.asi`, `nfsp_texpool.ini`) is offered as an extra download on the same release page (`nfsp_texpool_<version>.zip`). It is optional: recommended for HD textures and on PCs with 4 GB RAM or more, see [Requirements](#requirements).

> [!NOTE]
> **Pipeline Architecture Note:** LHedit does not use the v1.2.0 state cache for pipeline execution (`ApplyPipeline` / `Flush`). Because LHedit's extra rendering passes (headlights, light glows, water reflections, car reflections, B4 alpha edge, B8 back-face) bind state outside of the v1.2.0 state cache assumptions, LHedit rebinds the full render state. Since 1.3.0-LH.2 the batches go into its own vertex and index ring, and the draw constants are only uploaded when they change.
> If not stated otherwise, this fork functions exactly like the original nfs5_enhanced

---

## LHedit Feature Highlights

### Direct3D 11 Lighting & Reflection Enhancements

| Feature | What it does |
|---|---|
| Per-pixel headlights | Real-time headlight rendering for player (including high beams) and opponent cars per pixel (night & day options, customizable light map). |
| Model year headlight tinting | Headlight colours follow the car's model year, using the colour table in `lfsp.ini` (needs LFSP). |
| High beams | Hold the high beam key (default `K`, set in `lfsp.ini`) for longer, wider and brighter light with a short fade; off when the headlights are broken (needs LFSP). |
| Tail, brake & signal glows | Soft light glows rendered on ground and surfaces behind and in front of all vehicles for tail, brake, turn signal (driven by native in-game controls), and reversing lights. |
| Dynamic water reflections | Direct3D 11 water reflections rendered directly into water surfaces, replacing static legacy baked textures. |
| Waves like a sea | Long waves with ripples on them instead of the flat mirror, length and height adjustable (`SeaWaves`, `SeaSwell` and the other `Sea...` keys in `[Water]`). |
| Sun and shadows | A new light for the track by day with real shadows of rocks, trees, bridges and cars (`[SunShadows]`). Tracks without a sun keep the light of the game. |
| Baked light | Light from the sky and light thrown back by ground, walls and lamps, by day and at night, also on the cars. Worked out once per track in the background (`[BakedLight]`). |
| Light of the instruments | With the light switch on, the scales and needles on the dashboard of your car shine (`[Lights] InstrumentGlow`). |
| Fallen leaves | Autumn leaves among groups of trees, on the road and beside it, whirled up by passing cars as in the intro (`[Leaves]`). |
| Grass from the wheels | Blades, tufts, lumps of earth and dust torn out by the wheels, flying on their own path and staying on the ground for a while (`[Grass]`). |
| Crash parts | Small parts of metal, plastic and glass that fly off in a hard impact, bounce and stay on the road for a while (`[Crash]`). |
| Wet road | The road gets wet in rain, mirrors sky, cars and lamps, and dries again (`[Wet]`). |
| HDR | Picture for HDR displays, off by default (`[Hdr]`). |
| Alpha Edge Pass (B4) | Dedicated alpha edge rendering pass (`B4`) for correct transparency edges and foliage alpha testing. |
| Back-Face Pass (B8) | Dedicated back-face pass (`B8`) ensuring correct rendering of double-sided geometry, shadows, and reflections. |
| Distance probe | Crosshair probe (`DistanceKey` in `lfsp.ini`, default `INSERT`) measuring depth under the cursor in game metres. |
| Vehicle lamp detection | LFSP records lamp numbers, positions and colours as the game draws each lamp; dx11z uses them for the signal and reversing glows (needs LFSP). |
| Diagnostic Measure Log | Detailed performance measuring and pass timing recorded in `dx11z.log` when enabled. |
| Opponents light the scene | Opponent headlights light the track at night when their lights are on, and the headlights also light other cars and objects in the beam (`HeadlightsOpponents`, `HeadlightsObjects`). |
| Pop-up flash & high beam glow | Pop-up headlights flash with the high beam key; the lens flare of your own headlights grows with the high beam (`HeadlightsFlashPopUps`, `HeadlightsHighGlow`). |
| Signals & third brake light | Rear turn signals blink in sync with the front ones, the third brake light only lights when braking, damaged lamps cast no glow (`SignalsInSync`, `ThirdBrakeLightBrakingOnly`). |
| Skid marks (B22) | Skid marks are drawn slightly towards the camera so they no longer vanish under the road surface (`SkidDepthBias`). |
| Car reflections (experimental) | A reflection pass over the car body with Fresnel, blur and matte parts (cloth tops, tires), on by default (`[CarReflections]` in `lfsp.ini`). |
| Steering wheel through the body (B39) | The game's fixed depth bias of some car parts grows with distance, so far away the steering wheel showed through roof and glass; beyond `CarDepthBias` metres the shift stays the same (`nfs5_enhanced.ini`). |
| Light paint reflections (B38) | On white, ivory or beige cars the parts with the paint colour shine again instead of staying matte (`[CarReflections] MatteSolid`). |
| Damage gauge lines (B18) | Lines are widened to the game's 640x480 pixel size, so the colour gradient of the HUD damage gauge is a solid bar at high resolutions. |

### Widescreen & Culling Enhancements

| Feature | What it does |
|---|---|
| Hor+ Sky & World Cull Hooks | Widens the half-FOV used during skybox and world geometry culling calculations so distant terrain, objects, and sky elements do not disappear or pop at screen edges on widescreen displays. |
| Track detail (B19) | Always uses the finest track detail level, closing cracks in distant track sections where the sky shone through (`[World] TrackDetail`, `TrackRange`). |
| Track occlusion fixes (B20, B21) | Fixes the game's occlusion test, which hid visible meadow objects close to the car (hole in the ground) and let distant sections float in front of the panorama (`TrackOcclusion*` in `[World]`). |

### Car Features (LFSP)

| Feature | What it does |
|---|---|
| Convertible roof | Open and close the roof of convertibles and Targas live in the race (default key `V`), animated like in the showroom, with sound. Works for all cabrios, also at lower car detail levels (LOD ≥ 1). Settings `RoofKey`, `RoofTime`, `ApplyTo` in `[General]`. |
| Side windows | Lower and raise the side windows in the race (default key `F`), animated, with sound (`WindowKey`, `WindowTime`). |
| Engine sound with open roof | In the cockpit view the engine is louder with the roof or windows open (`EngineRoofBoost`, `EngineWindowBoost`). |
| Instruments follow the light switch | Speedometer and rev counter switch between day and night style with the light switch instead of the time of day (`InstrumentsFollowLights`). |
| Exhaust smoke on engine damage | A damaged engine smokes from the exhaust, more with more damage, using the game's own particle system (`[Damage] ExhaustSmoke*`). |
| Tire smoke | Smoke from tire heat instead of the game's on/off smoke: only a hot, sliding tire smokes; the smoke trails behind the car, rises while warm, drifts with the wind, and a spinning wheel throws it back along the ground (`[TireSmoke]`). In the cockpit view it goes on, seen in the mirror (`Cockpit`). |
| Damaged body panels (B37) | Parts of dented cars no longer vanish depending on the camera angle (`[CarFixes] DamageCullFix` in `nfs5_enhanced.ini`). |

### Camera Features (LFSP)

| Feature | What it does |
|---|---|
| Cinematic camera | A fifth view in the game's camera cycle (`C`) that uses the trackside cameras of the replays (`[Camera] Cinematic*`). |
| Action camera | Chase cameras react to corners, braking, jumps, ground and speed: side offset, looking into the corner, FOV changes, shake and roll (`Action*`, toggle `J`). |
| Right stick camera | The right stick of the gamepad turns the race camera and looks behind, the sound turns with it (`[StickCamera]` in `nfs5_enhanced.ini`). |
| Cockpit FOV & replay zoom limit | Own FOV for the interior views (`CockpitFov`), minimum FOV for replay cameras so distant cars are not zoomed in endlessly (`ReplayMinFov`). |
| Free camera | Free flying camera for testing and screenshots (`FreeCamKey`, default `F9`). |

### Traffic Features (LFSP)

| Feature | What it does |
|---|---|
| More traffic | Number of traffic cars per menu level (`Light`, `Medium`, `Heavy`) and how many drive at the same time (`Active`). |
| Model mix | Traffic models are mixed randomly from all 16 traffic models instead of a fixed set per track (`RandomModels`, `Models`). |
| Porsches in traffic | A share of the traffic are Porsches from the car list (`Porsches`). |
| Realistic paint | Traffic uses typical car colours with weights instead of random colours (`Colours`, `ColourRandom`). |
| No reckless overtaking | Traffic can be kept on its side of the road, no driving side by side and no crashes with oncoming cars (`Overtake = 0`). |
| More than 9 cars | Raises the car limit of a race up to 16 (`[Cars] MaxCars`); saved replays keep the first 9 cars. |
| Keeps distance (B31) | Traffic keeps a gap to the car in front, bumper to bumper with the length of buses and trucks, plus a time gap that grows with speed. The game let traffic close up and push the car in front (`FollowGap`, `FollowTime`). |

### Weather (LFSP)

| Feature | What it does |
|---|---|
| Weather menu | A "Weather" entry (original, rain, snow) in the track selection of the quick race (`[Weather] Menu`). |
| Rain and snow strength | Rain and snow over the whole track with an adjustable strength (`RainAmount`, `SnowAmount`). |
| Cover | No rain or snow under bridges and in tunnels (`Cover*`). |
| Windshield drops | The drops on the windshield run off with the airflow when driving (`Drops`, `DropWind*`). |

### Sound

| Feature | What it does |
|---|---|
| Stereo on mirrored tracks | On mirrored tracks a car passing on the left was heard on the right, the game mirrored the sound twice (`[Audio] MirrorPanFix` in `nfs5_enhanced.ini`, also sent upstream as a pull request). |

### HD Texture Framework

| Feature | What it does |
|---|---|
| Larger texture pool | `nfsp_texpool.asi` enlarges the in-race texture pool so large HD textures do not crash the game (`TexturePoolMB`), and the main memory pool "RAM" (`RamPoolMB`). |
| Texture LOD bias & forced mips | Against shimmering of fine textures at grazing angles: `[World] TextureLodBias` and `ForceMips` in `lfsp.ini`. |

The HD textures themselves and the tools to make them are not part of this repository.

### Menu Enhancements

| Feature | What it does |
|---|---|
| Menu list scrolling | Lists in the menus (cars, paints, tracks) scroll with the mouse wheel over the list and with the arrow, page and home/end keys. The wheel over a closed drop down list picks the next or previous entry. Settings in `[Menu]`. |
| Roof key in the showroom | The roof key can also open and close the roof in the menu (`RoofKeyInMenu`). |
| Mirrored menu pictures (B40) | Mirrored pictures in the menus no longer show a thin line or gaps at high resolutions (`MenuFlipFix` in `nfs5_enhanced.ini`). |
| Menu camera | Hold the right mouse button in the 3D rooms of the menu (garage, dealer, track selection) to move the camera freely with the mouse and `W`/`A`/`S`/`D`/`Q`/`E`; the turntable stops meanwhile (`[Camera] MenuCam*`). |

---

## Requirements

- Windows 10 or 11
- **Need for Speed: Porsche Unleashed**, USA release plus official **v3.5** patch applied over
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) installed as `dinput.dll` in the game folder
- [SDL3](https://github.com/libsdl-org/SDL) (`SDL3.dll`) for gamepad support
- **LFSP**(included in LHedit) (`lfsp.asi` and `lfsp.ini` next to `Porsche.exe`) for the lighting and water features: dx11z reads their settings from `lfsp.ini` and asks `lfsp.asi` for the render queue list (water reflections), lamp data, model year tint and high beam. Without LFSP these features stay off or fall back to plain behaviour.
- Optional **nfsp_texpool** (separate download `nfsp_texpool_<version>.zip` on the release page; `nfsp_texpool.asi` and `nfsp_texpool.ini` next to `Porsche.exe`). Recommended for HD textures: enlarges the in-race texture pool `DTEX` from 24 MB to `TexturePoolMB` (default 256). The game crashes when that pool runs full, a 1024x1024 texture with mips takes 5.6 MB. Also recommended on PCs with 4 GB RAM or more: `TotalPhysFix` corrects the memory query of the game, which otherwise falls back to coarser cars and a lite menu.

---

## Installation

### 1. Get the files
Unzip the release package into a folder. Optionally also download and unzip `nfsp_texpool_<version>.zip`.

### 2. Copy into game folder
Copy `nfs5_enhanced.asi`, `nfs5_enhanced.ini`, `lfsp.asi`, `lfsp.ini` and `SDL3.dll` from the package next to `Porsche.exe`, and the contents of its `Drivers` folder (`dx11z.dll` and `headlights_low.bmp`, the light map of the low beam) into the `Drivers` directory of the game. With the optional extra download, also copy `nfsp_texpool.asi` and `nfsp_texpool.ini` next to `Porsche.exe`.

### 3. Play
Run `Porsche.exe`. Options are configured in `nfs5_enhanced.ini` and, for the LHedit features, in `lfsp.ini`.

---

## Configuration Options

Everything is set in `nfs5_enhanced.ini`, and every setting is explained in the file. The sections:

| Section | Contents |
|---|---|
| `[General]` | Log level, coexistence with `SilentPatchNFS90s`. |
| `[Compat]` | The SilentPatch fixes, the crash fixes, graphics driver selection and fallback. |
| `[Dx11]` | Internal resolution, antialiasing, anisotropic filtering, window mode and size, VSync, Alt+Tab behaviour, movie filter and fill. |
| `[Affinity]` | Which threads are pinned and to which core. |
| `[Timing]` | Precise game clock. |
| `[Widescreen]` | Hor+, field of view, flares, resolution list, race resolution and color depth, car detail distance. |
| `[Framerate]` | Frame caps, interpolation. |
| `[IO]`, `[Loading]` | Read chunk size, free space cache, CPU clock check. |
| `[HudScaling]` | HUD size, text, gauge style, loading screen. |
| `[Text]` | Sharp text, enlargement factor and edge sharpness. |
| `[Detail]` | Draw distance, far clip, distant wheels, occlusion range. |
| `[Controller]` | SDL3 gamepads, rumble, dead zones, default bindings. |
| `[StickCamera]` | Race camera turned with the right stick of the gamepad: speed, direction, return, sound that turns with it. |
| `[Menu]` | Mouse wheel and key scrolling of the menu lists. |
| `[Movie]` | Hands the movie frames to the DX11 driver, which enlarges them. |
| `[Audio]` | Stereo fix for mirrored tracks. |

The LHedit settings are in `lfsp.ini` of LFSP, every setting is explained in the file:

| Section | Contents |
|---|---|
| `[General]` | Roof and window keys, timing, sounds, which cars react. |
| `[Lights]` | Headlights, high beam, tail/brake/signal glows, model year colour, instruments. |
| `[World]` | Track detail and occlusion fixes, distance probe, skid marks, texture LOD bias. |
| `[Water]` | Water reflections. |
| `[Camera]` | Cinematic, Action, cockpit FOV, replay zoom, free camera, engine sound with open roof. |
| `[Traffic]` | Amount, models, Porsches, paint and overtaking of traffic. |
| `[Cars]` | Car limit of a race. |
| `[Damage]` | Exhaust smoke on engine damage. |
| `[TireSmoke]` | Tire smoke from tire heat, its amount, look and motion. |
| `[CarReflections]` | Experimental reflection pass over the car body (on by default). |
| `[Weather]` | Weather menu, rain and snow strength, cover under bridges, windshield drops. |
| `[Debug]` | Measuring tools (forced police, weather and state logs); all off by default. |

 A `[Lights]` key missing there is still read from `[Dx11]` of `nfs5_enhanced.ini`.


---

## Troubleshooting & General Support

For general issues, fundamental errors, or core feature explanations, check the original [nfs5_enhanced repository](https://github.com/iArtorias/nfs5_enhanced) first.

If you have specific problems with features from this build, please use the included debug options.

---

## Tools used

- Ghidra
- Claude Opus 5.5
- Notepad++
- Paint.NET

---

## Credits

- [iArtorias](https://github.com/iArtorias/nfs5_enhanced) for original [nfs5_enhanced](https://github.com/iArtorias/nfs5_enhanced) and bringing me to dive into NFSP again
- Sniper's Windows Down patch for the vehicle window opening intel (cant be found online anymore)
