# BUGS.md – Graphics and game bug analysis, NFS5 (Porsche Unleashed)

> Topic document: description, measurements and reasoning for the bugs B1–B55. **Status and tasks** are in `PLAN.md` (phase 3C, block 3T, local document).
> Setup: mod `nfs5_enhanced` v1.1.0 (dx11z active), Windows 11, monitor 2560×1440, rendered at 3840×2160 (§7.3).
> Signs: ✅ confirmed or fixed, ◐ partly known, ❌ ruled out, 👤 reported or tested by the user in the game.
> Screenshots and logs named here stay local (`doc/screenshots/`, `work/logs/`) and are not in the repository.

---

## 0. Bug catalogue

| ID | Description (user) | Depends on DDS? | Analysis | Evidence |
|---|---|---|---|---|
| **B1** | Smoke from the black exhaust tower of the boat appears far away (≈ 500 px offset) | yes, hidden at DDS = 1; cause ✅ §2.2: offset = error in the original data (emitter 213 m beside the funnel, system `SHIP` missing), open → 3C.3; smoke without the ship = M1, fixed since mod 1.2.0 | §2, §2.2 | `boat smoke wrong location.png`, `boat smoke out of view range.png` (with the user) |
| **B2** | Part of the map (cliff/road) is not loaded, an area further away to the right of it is | yes, hidden at DDS = 1; cause ✅ §2.1 (fixed limits 600/700 m middle ground, fixed since mod 1.2.0; range of the last detail level: fix F2 3C.4 installed 2026-12-15, NOT tested) | §2, §2.1, §2.1.1 | `map part not loaded.png`, `map part nothing view range loaded.png` (with the user) |
| **B3** | Animated lighthouse light floats in the air before the lighthouse is loaded | yes, hidden at DDS = 1; cause ✅ §2.3: M1 (tower middle ground up to 600 m, beam a normal object up to D), fixed since mod 1.2.0, 👤 confirmation open | §2, §2.3 | `lighthouse light floating.png` (with the user) |
| **B4** | Bright fringe on alpha edges when two alpha textures lie behind each other (bush in front of trees) | no; also in the original game | §3, §7, §8 | `screenshots/b4/` |
| **B5** | Triangular grey areas at the outer edge of the sky, only at some places, briefly | no; only with the mod | §4 | `sky glitching behind trees.png`, `sky glitching.png` (with the user) |
| **B6** | Damaged car geometry flickers when the camera moves (rear right) | no, original ✅ fixed with B37 (`DamageCullFix`, 👤 2026-12-06) | §5 | `car broken geometry back right.png` (with the user) |
| **B7** | Thin line at the top edge of bush billboards (both crossed planes) | no; probably also in the original | §9.1 | `screenshots/b7-b9/b7_*` |
| **B8** | Back of opened window shutters invisible | no; original behaviour | §9.2 | `screenshots/b7-b9/b8_*` |
| **B9** | Texture of broken glass only visible from outside, not from inside | no; original behaviour | §9.3 | `screenshots/b7-b9/b9_*` |
| **B10** | Profile list empty at start (entries there, but invisible) – caused by `AlphaEdgeFix = 2` | – | §10 | `work/logs/B10-*.log` |
| **B11** | With `ForceTwoSided = 1` two-sided signs flicker (front and back visible at the same time) | – | §9.4 | `screenshots/b7-b9/b11_*` |
| **B12** | With `ForceTwoSided` a coloured edge around the back of signs (edge of the front shows through) | – | §9.5 | `screenshots/b7-b9/b12_*` |
| **B13** | Map chunks at the screen edge are hidden too early (sharp edge, sky behind) | no; Hor+ | §4.3 | `screenshots/b13_*` |
| **B14** | A single balcony: left part with a smeared, striped texture; 5 balconies nearby are correct | no (also at DDS = 1) | §11 | `screenshots/b14_balcony_left_smear.png` |
| **B15** | Reflection in the water is inexact: reflected objects (boat) appear as a grey, almost untextured silhouette instead of in their colours | cause known (original asset), way to fix open | §12 | `screenshots/b15_water_reflection_boat.png` |
| **B16** | Boxster: roll bar red with a net from the front, black and without net from behind; `ForceTwoSided` does not help | no; also in the original game | §13 | `screenshots/b16_boxster_rollbar_*.png`, `work/logs/b16-measure2/` |
| **B17** | Headlight does not light every geometry: rock wall in front of the car lit on the right, not on the left next to it (hard edge) | open | §14 | `screenshots/b17_headlight_cliff_partial.webp` |
| **B18** | HUD damage display: the green → red gradient under the car icon shows as several thin parallel lines instead of a filled area | ✅ fixed (dx11z `WidenLines`) | §15 | `screenshots/b18_hud_damage_gradient_lines.png` |
| **B19** | Small cracks in the map at middle distance (road side/grass strip), sky colour shows through; sometimes a whole triangle is missing. They go away when you come closer | no (also at DDS = 1, FarClip = 1) | §16 | `screenshots/b19/` |
| **B20** | Alps track: a far away track section (road, hedge, ground) floats freely in front of the mountain panorama | no (also without the LFSP track patches and at DDS = 1), original ✅; much smaller with LFSP `[World] TrackOcclusionEdge` (👤 2026-10-18) | §17 | `screenshots/b20_*.webp` |
| **B21** | Hole in the ground close in front of the car, in the middle of the picture (Alps track, meadow behind the fence) | no (also without the LFSP track patches and at DDS = 1), original ✅; fixed with LFSP `[World] TrackOcclusion = 0`, `TrackOcclusionRange = 220` (👤 2026-10-18) | §18 | `screenshots/b21_ground_hole_near.webp` |
| **B22** | Tire marks partly invisible: the mark stops at a jagged edge, as if it lay under the road | no; also on original tracks | §19 | screenshot 👤 2026-10-22 (chat) |
| **B23** | Headlight glow partly black from ~92 m to the camera | no, also in the original ✅ (the depth offset of the glow rounds to 0 far away); fix nfs5_enhanced `[Detail]` hook `LampGlowDepth` (merged upstream) | `LICHT.md` §9.7 | screenshot 👤 |
| **B24** | Replay: rear view mirror light blue, minimap missing, ESC menu blue | no; cause LFSP `[World] GuardBand = 1` ✅, fixed with `GuardBand` 0 by default (👤 test ✅) | §20 | 👤 2026-10-24 |
| **B25** | Light strips of the garage in the main menu flicker when the camera moves | yes (dx11z), ✅ fixed | §21 | video 👤 2026-11-01 |
| **B26** | Car in the garage brighter on the left than on the right, although the room is symmetric | no, original | §21 | screenshot 👤 2026-11-01 |
| **B27** | Quick race, "opponents": 5th entry "random car" missing in the list (empty place) | no, original ✅ (memory check with a sign, from 4 GB RAM); fix nfsp_texpool `TotalPhysFix`, confirmed in the game 👤 2026-11-14 | §22 | screenshot 👤 2026-11-10 |
| **B28** | Roof of the damaged 356 B glossy on the left, matte on the right | yes (dx11z reflection) ✅ cause; fix `MatteKeep`/`MatteSolid` ✅ 👤 2026-11-22 (rear glossy, roof matte) | §22 | screenshot 👤 2026-11-10 |
| **B29** | Spray in the rain strongly blue/turquoise | no, original data `carpart.dat` ✅; LFSP `[Weather] SprayColour`, confirmed in the game 👤 2026-11-14 | §22 | screenshot 👤 2026-11-10 |
| **B30** | Mirror mode: a car on the left of the picture is heard on the right | no, original ✅ (code); fix in nfs5_enhanced `[Audio] MirrorPanFix` | §22 | 👤 2026-11-10, Monte Carlo 3 reversed + mirrored |
| **B31** | Traffic without gap: car pushes bus, bus pushes car (tunnel at a stone wall) | no, original ✅ (code), old LFSP fix `FollowGap` only half; fix LFSP `[Traffic] FollowGap`/`FollowTime` | §23, confirmed in the game 👤 2026-11-14 | screenshot 👤 2026-11-12 |
| **B32** | Free camera (stronger after F12): the sky ends at the top and bottom with a hard edge, above/below a flat other blue, at the bottom corners of the sea texture | no, original ✅ (code); fix dx11z `[Dx11] SkyEdgeFill` ✅ (86b2921; line at the band gone ✅ 👤 2026-11-22; rest: change texture → flat area still visible, idea: wider `SkyEdgeBlend`) | §24 | 👤 2026-11-14 |
| **B33** | Shore edge visible at dusk; headlights of opponents/traffic too short | yes (dx11z); light ✅ 👤, shore better (rest probably the original map, closed 👤 2026-11-22); fix `WaterEvenColour = 2`, `HeadlightsOpponentsRange`, `CarLightRadius` | §25 | 👤 2026-11-19 |
| **B34** | Blue race car (GT1) in the garage: triangular grille behind the side window shows a bright block pattern | yes (dx11z reflection), ✅ fixed (👤 2026-11-19); `GlassParts`/`GlassStrength`, `SkipAlphaMid` | §26 | screenshot 👤 2026-11-19 |
| **B35** | Ambient occlusion (AO) with filter 2: long, wavy streaks on road/ground, bright halos around trees | yes (dx11z) ◐; fix in the AO filter | §27 | screenshot 👤 2026-11-19 |
| **B36** | Red 996 (opponent/traffic): paint reflection turns matte at once when the distance changes by a few cm | yes (dx11z) ✅ cause; keep the sky picture until the end of the race | §28 | screenshots 👤 2026-11-20 |
| **B37** | Damaged 996: faces at the front bumper (and roof/window) are missing depending on the camera angle, you see the ground through the car | no, original ✅ (code); fix nfs5_enhanced `[CarFixes] DamageCullFix = 2` ✅ confirmed in the game 👤 2026-11-26 | §29 | screenshots 👤 2026-11-25, sample `Game CD/drivers/dx11z.log` |
| **B38** | Opponent 356 A (light colour, "Swift"): whole rear without reflection, only the engine lid reflects (and so looks very bright) | yes (dx11z reflection) ◐ cause (code + log): `MatteSolid` colour rule from B28 fix 4 with light paint; fix dx11z (light main colour counts as paint) installed, 👤 test open | §30 | screenshot 👤 2026-11-26, sample `Game CD/drivers/dx11z.log` lines 3930–4030 |
| **B39** | Steering wheel visible through body and glass at a distance (blue 356) | yes (dx11z: fixed depth offset in z) ◐ cause (code + calculation), measure log in the build; ✅ cause measured (steering wheel 46/1 offset −3); fix dx11z `[Dx11] CarDepthBias = 2` confirmed in the game 👤 2026-12-06; `DepthBiasCap` not needed (off) | §31 | screenshot 👤 2026-12-06 |
| **B40** | Quick race menu: vertical dark line (1 px) in the overlay at x = 383, gap in the arc | ◐ (game UVs of mirrored sprites off by ½ texel; visible through D3D11 pixel centres + 3×) – line ✅ proven (measure log + texture dump), gap ◐ not yet placed; fix dx11z `[Dx11] MenuFlipFix`: quick race ✅ 👤, main menu oval ✅ 👤 2026-12-12 | §32 | 👤 2026-12-06 |
| **B41** | Side marker glow (Moby Dick) shines through the wing at an angle from the front | no, original ✅ (code: glow without an occlusion test); fix plan dx11z §33.1, counter test 👤 open | §33 | 👤 2026-12-06 |
| **B42** | Rear window of the opponents partly see-through (with snow) | in progress, state in §34 and `PLAN.md` | §34 | picture 👤 2026-12-10 |
| **B44** | Damage from round obstacles (posts, lamps) on the wrong corner: front left hit counts as "front right" | no, original ✅ (code); fix nfs5_enhanced `[CarFixes] ObjectDamageSideFix = 1`, 👤 test open | §36 | code finding 2026-12-11 |
| **B45** | Yaw torque from unequal long forces (braking/drive left ≠ right) turns to the wrong side | no, original ✅ (code); fix nfs5_enhanced `[CarFixes] YawTorqueFix` (0 by default, changes the handling), 👤 test open | §37 | code finding 2026-12-11 |
| **B46** | Rear view mirror at night on a day track: sky in the mirror not darkened (main picture dark) | yes (dx11z night darkening 15.1) ◐ guess: sky detection does not work in the mirror | §38 | screenshot 👤 2026-12-11 (`screenshots/15.1/b46_rueckspiegel_himmel_hell.png`) |
| **B47** | Car too bright at dusk (rain): car reflection shows the bright day sky | yes (dx11z car reflection B36 + night darkening 15.1) ✅ cause in the code; fix dx11z built, test 👤 open | §39 | screenshot 👤 2026-12-12 (`screenshots/b47/b47_auto_hell_daemmerung.png`) |
| **B48** | Grey-white spots on the rear lid and rear wing of a 356 (opponent, rain, dusk) | open: candidate dx11z drops on cars 15.3o (roughening/sparkle), not proven; roughening replaced with 15.3q, untested | §40 | screenshot 👤 2026-12-15 (`screenshots/b48/b48_356_heck_flecken_regen.png`) |
| **B49** | Snowflakes fly through the cabin in the cockpit view (above the dashboard, in front of the footwell) | open: dx11z precipitation does not know the car ✅ code | §41 | screenshot 👤 2026-12-15 (`screenshots/fahrt4_20261215/b49_flocken_im_cockpit.webp`) |
| **B50** | Car snow lies upside down under the car (gone on top, a lot at the bottom of the rear), seen with heavy damage | yes (dx11z car snow 15.3): sign of "up" by a global vote, flips ◐ log | §42 | screenshot 👤 2026-12-15 (`screenshots/fahrt4_20261215/b50_schnee_unten_schaden.webp`) |
| **B51** | Reflection on the car windows as bright as the real sky (white streak on the glass roof of the 993 Targa) | partly: the game's own shine layer lies on every window (original) and dx11z added the sky on top, too strong ✅ cause; fix dx11z `[CarReflections] GlassGameShine` and new glass values, 👤 test open | §43 | screenshot 👤 2026-12-24 |
| **B52** | Car jumps when it touches a wall, even when only rolling against it | no; original ✅ cause; fix nfs5_enhanced `[CarFixes] WallTurnSpeed`, 👤 test open | §44 | video 👤 2026-12-25 |
| **B53** | 935/78 "Moby Dick": the rev counter needle in the cockpit starts in the red band and runs almost a full turn | no; original ✅ cause; fix nfs5_enhanced `[CarFixes] TachNeedleFix`, 👤 test open | §45 | screenshot 👤 2026-12-24, `screenshots/b53/` |
| **B54** | Rain at night only inside a rectangle around the car ahead (cinematic camera) | yes (dx11z own rain 16.4 + particle layer `FineMix`) ✅ cause in the code; fix dx11z, 👤 test open | §46 | screenshot 👤 2026-12-25 (`screenshots/b54/b54_rain_rectangle.webp`) |
| **B55** | Lights of far cars seen through the ground, below the guard rail | partly: `LampGlowMinBias` (nfs5_enhanced, B23) and `LampStreakLift` (dx11z) made it worse, the hanging reflection is original ✅ (code, calculated); fix dx11z `[Dx11] LampGlowDepth`, 👤 test open | §47 | screenshot 👤 2026-12-25 |

**Hypotheses H2a/H2b (B1–B3):** H2a = the mod scales the view distance/far clip, but engine internals do not know the factor → fix in the mod. H2b = the engine does not support a larger view distance at all → fix in `gimme.dll` (outdated: `gimme.dll` is only the driver photo converter, the engine is fully in `Porsche.exe`, `re/README.md` §4). Finding: §2.

---

## 1. Baseline matrix (3C.0 ✅)

| Test | Configuration | B1 smoke | B2 map gap | B3 lighthouse | B4 alpha edges | B5 skybox | B6 culling |
|---|---|---|---|---|---|---|---|
| **T0** ✅ | mod 1.1.0, `DrawDistanceScale = 1.0`, `FarClipMultiplier = 1.0` | hidden (out of view) | hidden | hidden | **happens** | happens | happens |
| **T1** ✅ (status quo) | mod 1.1.0, `DrawDistanceScale = 4.0`, `FarClipMultiplier = 2.0` | visible | visible | visible | visible | visible | visible |
| T2 | mod 1.0.0 | dropped – user: "not needed" (B4 already confirmed as a mod bug) | | | | | |

**Conclusion (confirmed by T0):**
- **B1–B3:** depend on DDS → hidden at the original view distance, visible from a higher draw distance. Cause = engine tables/logic that do not know the scale factor (details §2).
- **B4–B6:** **not** related to DDS → independent bugs; B4/B5 confirmed or strongly suspected as mod bugs (dx11z), B6 open.

> ⚠️ The screenshots are with the user (test driver), not in the workspace. Per bug: before/after per configuration as in 3C.9.

---

## 2. B1–B3: main finding of the mod source analysis (3C.1 ✅)

**Question (H2a vs. H2b):** Does the mod scale draw distance/far clip correctly, but the engine does not know the factor (→ cheap mod fix), or does the engine simply not support a larger view distance (→ expensive gimme.dll fix)?

**Finding: the mod scales exactly TWO places – and only these:**

| Hook | Address | Function |
|---|---|---|
| `DrawDistanceHook` | `0x44F1A0` (porsche.exe) | scales the draw distance (`700 * max(1, DDS)`) |
| Far clip operand patch | `0x4677FC` (operand 3) + reset `0x45D501` | scales the far clip (`700 * max(1,DDS) * FarClipMult`, cap 20'000) |

Proven in: `src/game/addresses.h` (`namespace detail`: `DRAW_DISTANCE = 0x44F1A0`, `FAR_CLIP = 0x4677FC`) and `src/subsystems/detail/detail.cpp`.

**Key point:** `addresses.h` has **not a single code hook** on one of the affected engine systems:
- ❌ cell priority / streaming table (B2)
- ❌ particle emitter range / anchoring (B1)
- ❌ light/effect spawn logic (B3)

The mod only hooks `porsche.exe`; `gimme.dll` is only touched in `silent_compat.cpp` (defensive guards, no scaling).

> **Correction 2026-10-25 (phase 14):** `gimme.dll` is only a picture converter (`ConvertFile`), the engine is fully in `Porsche.exe` (`re/README.md` §4). So where this document says "`gimme.dll` fix", read: hook in `Porsche.exe`.

**Decision for B1–B3:**
- **H2a as a "cheap mod fix" is NOT simple:** there is no hook on the affected systems. An H2a fix would in fact be the same as 3C.2 (find new hook places in `gimme.dll`, understand them, scale them).
- **Recommendation: path 3C.2** – start from the checked Ghidra export `GhidraNFSP/export/gimme.dll/function_map.csv` (mainly the CSV; `GHIDRA.md`: 99/110 known hook places mapped, 11 known gaps).
- **Fallback (`PLAN.md` phase 3C, gate 3C):** fix DDS at the highest stable value + raise the priority of the affected cell in the `.scn` by hand – the user decides after 3C.2.

**Hypothesis per bug (for the 3C.2 analysis):**
- **B1 (smoke in the wrong place, ≈500 px offset):** emitter range/anchoring in its own table; with a higher DDS the emitter becomes active, but its anchor position does not match the scaled view distance. → find the particle emitter update function in `gimme.dll`.
- **B2 (cliff/road missing, an area further away IS loaded):** cell priority table sized for the original draw distance; with a higher DDS it runs over its capacity → near segments are skipped. → find the cell load function (frustum cull + priority sort).
- **B3 (lighthouse light without the tower):** light/effect spawn in its own table, independent of the static mesh; with a higher DDS the light position is computed, but the mesh cell is not streamed yet. → find the effect/light spawn logic.

### 2.1 3C.2a B2: finding (2026-12-12)

Signs: ✅ code (or code + data) · ◐ derived · ? guess. Sources: decompiled `Porsche.exe.c`, assembly from `Game CD/Porsche.exe` (Capstone), all 15 original `.crp`, all `*.key`, mod code `src/subsystems/detail/detail.cpp`, LFSP `lfsp/lfsp.cpp`.

**Short:** the hypothesis from §2 ("cell priority table with a fixed size") is **disproved**: on the whole path there is no table, list or recursion with a fixed size ✅. The cause is two **fixed distance limits**. In the original they never apply, because the view distance there is at most 600 m. Only the mod scaling exposes them. Both drop a near object while farther objects are drawn up to the view distance. That is exactly the B2 picture.

**View distance in the original (✅):** `R_RenderFrame` `0x4689C0` → `R_GetTrackRangeValue` `0x44FCB0` gets the value of the section from `<track>_forward.key`/`_backwards.key` (`FORMATE.md` §4.5) → `R_SetDrawDistance` `0x44F1A0`: D = value × F11 factor (0.5/0.67/0.83/1.0), at least 50 m → `0x6197CC`. The values of all 14 tracks lie at 149–600 m, without a file 600 m applies (default `0x44160000` in `0x44FB40`). **So in the original D ≤ 600 m.** The mod hook multiplies the value by DDS: D = DDS × value × factor, at most 600 × DDS. The often quoted formula "700 × DDS" (`SICHTWEITE.md` §1/§2) mixes this up with the far clip (700).

**Path and limits per stage (all ✅ code):**

| Stage | Function | Limit | scaled with DDS? |
|---|---|---|---|
| view wedge, walls | `R_WorldCullVolume` `0x47F550` (radius `view+0x124` = D; 50 m for a steep view), `Trk_ActivateVisWalls` `0x488B00` (active byte per wall, all walls) | D | yes |
| cell tree | `R_OccMap_Walk` `0x47F400` recursive, `R_OccMap_TestCell` `0x47F310`: a cell is dropped when the distance of the cell centre − D > half the diagonal or it lies fully behind a side plane. Tree from `R_OccMap_Build` `0x47B660` (root = hull of all objects, 14 cell sizes). The visible list `VisState+0xA4` is a `std::vector` (start size = object count, grows through `Sys_PtrVecInsert`) | D, **no cap** | yes |
| sphere test | `EAGL::Camera::SphereVisible` `0x539480`: near/far plane + sides | far clip | yes (mod) |
| wall test | `R_OcclusionWallTest` `0x488B50` (B20/B21, own bugs) | – | – |
| **distance** | `R_CullTrackObjects` `0x47F890`: normal objects (d − r) < D; **middle ground flag `0x400000`: d < 600 (centre, `0x47FA08`, constant `0x5B47A8` = 360000), flag `0x20`: d < 700 (`0x47FA3D`, `0x5B47AC` = 490000)**, not related to D | 600/700 fixed | mod from 1.2.0 |
| **detail level** | `RDrawArticleBundle::QueueChunk` `0x450DE0`: first level with range² > (d − r)² (middle ground d²); behind the last level `return` (`0x450E7D`). The range is a u16 per level in `Base` +0x64 + 12·i + 0xA (data, fixed) | **range from data** | no (LFSP `TrackRange` fixed 1.6) |
| queue | `R_QueueOpaque/Alpha/…` → `R_QueueAllocNode` `0x466DB0` (`std::map` node from the STL pool, `Mem_StlRefill`) | **no cap** | – |

Waypoint window: the route only gives the value from the `.key` table (n ≤ 400 entries, searched in `R_ViewDistKeys_Seek`). There is no window or cap on the selection ✅.

**Mechanism M1 – middle ground fixed up to 600/700 m (✅ code + data):**
- `WMidGroundBundle::Collect` `0x47CCE0` takes objects with `Base` flag `0x2000` or `0x4000` (without `tr`/`Anqt`). With `0x2000` they get the cull flag `0x400000` (600 m), otherwise `0x20` (700 m). Their sphere is radius × 2.25, at least 200 m (`0x47CF00`).
- **coastal**, `0x400000` (29): `CLIFF_MID1`, `CLIFF1_MID1`, `CREEK*`, `OUTCROP*`, `ISLAND*`, `LIGHTHOUSE_MID1`, `LIGHTHOUSEBASE_MID1`, `BOAT REF1–4_MID1`, `BACKGROUND*`. `0x20` (39): `WATER_MID2_*`, `ISLAND3/4`, `TANKER2`, `BOAT REF6/9/20`.
- Other tracks (`0x400000`/`0x20`): alps 80/71, autobahn 124/23, industrial 50/0, castle 31/10, monaco1 23/1, foothills 14/13, farmland 3/22, forest 6/15, canyon 4/9.
- In mod 1.1.0 (state of the B2 report, baseline T1 §1) both limits were unchanged. The cliff was dropped beyond 600 m (centre), the static objects behind it stayed up to D (DDS 4: up to 2400 m).
- The limit applies where D > 600 m, so at DDS > 600 / value. On coastal (values 261–600 m) that is the case from DDS 1.0 to 2.3, depending on the place.
- **Fixed since mod 1.2.0 (2026-10-19):** the hooks `ObjectLimit400000`/`ObjectLimit20` (`detail.cpp`) set the limits to max(600·DDS, D) and max(700·DDS, D). Upstream keeps the `0x20` limit at 700 m again since 1.3.0. LHedit scales both.
- ◐ It is likely that the picture `map part not loaded.png` shows exactly M1 ("cliff" = `CLIFF_MID1`). But the picture is not in the workspace.

**Mechanism M2 – the last detail level ends at a fixed range (✅ code + data, still active today):**
- When an object lies behind the range of its last level, it is not drawn. This is also true when it lies within D.
- The original ranges fit D ≤ 600 m. Most objects have 10 000 or 65 535.
- These groups are short (number of objects):

| Track | Group | Range |
|---|---|---|
| coastal | road `RD…` (179) | 150/300/**600** |
| canyon | `RD…` (224) | 1000 |
| castle | `RD…` (412) | 1000 |
| forest | `RD…` (244) | 1000 |
| industrial | `RD…` (285) | 1000 |
| farmland | `RD…` (239) | **500** |
| foothills | ground `CNK…` (394) | **500** |
| industrial | `CNK…` (109) | **400** |
| alps, autobahn, canyon, castle, forest | 34–142 `CNK…` each | 1000 |

- With LFSP `TrackRange = 1.6` the road on coastal ends at (d − r) = 960 m. The ground `CNK…` (10 000) goes on up to D, at DDS 5 up to 1305–3000 m. The result: **road missing, ground behind it is there.**
- The limit applies at DDS > 960 / value. On coastal that is the case from DDS 1.6 to 3.7 depending on the place, everywhere from DDS 3.7.
- ◐ This fits the observation "DDS 3 mostly stable, from DDS 4 visible" (§16). At DDS 3 only places with a value above 320 m are affected, at DDS 4 all.

**Side finding (◐):** `R_OccMap_Insert` `0x47BE30` sorts the entries into the quarters by a single point. So a large object can sit in a cell that the cell test at the screen edge drops, although the object reaches into the picture. This is about the edge (B13 kind), not the distance, and is not part of B2.

**Measurement proposal (no build needed, 👤 only INI):** coastal, place of the B2 picture, installed configuration (DDS 5).
- **Run A:** as installed (nfs5_enhanced 1.4.0-LH.2 with `ObjectLimit…`, `lfsp.ini [World] TrackRange = 1.6`).
  - Cliff there, road missing → M1 fixed, M2 remains.
  - Both there → B2 is done with 1.2.0.
- **Run B:** `TrackRange = 8` (highest value, road up to 4800 m). If the gap is gone, M2 is confirmed.
- If something is still missing: LFSP measure build with one line per dropped object (name, bundle flag, d, r, D, reason: sphere, wall, 600/700 or range). Hooks: `OCCLUSION_RESULT` `0x47F9AE` and the return `0x450E7D`, started by a key like the B20 measurement (LFSP v7c).

**Fix proposal 3C.4:**
- **F1 (M1): already done** since mod 1.2.0. The operand patches at `0x47FA08` (`D8 1D A8 47 5B 00 DF E0 F6 C4 01`) and `0x47FA3D` (`D8 1D AC 47 5B 00 …`) point to own values that `DrawDistanceHook` updates every frame. Only the 👤 confirmation is open (run A).
- **F2 (M2), recommended** – done 2026-12-15, §2.1.1: the range of each object follows the view distance. LFSP `TrackDistDetour` (`0x450E48`, pattern `DF 6D F0 8D 04 76 D9 5D F4`, already owned by LFSP) today multiplies the distance² by 1/`TrackRange`². New: factor f = max(`TrackRange`, D / 600) with D = `[0x6197CC]` per call, so distance² × 1/f².
  - Reason: in the original D ≤ 600 m, and all ranges are sized for that. With D/600 every object keeps its ratio to the view distance: road 600 → ends at D, small parts 120–150 → at D/5 to D/4.
  - The rear view mirror (D/3) stays protected by the minimum `TrackRange`.
  - Today the detour only runs with `TrackDetail = 1`. With `TrackDetail = 0` and DDS > 1 it would have to run as well.
  - Risks: more geometry (frame rate; with `TrackDetail = 1` always LOD 0). Far road pieces in front of missing surroundings (B20 kind) are caught by `OcclusionEdge`.
  - Place: LFSP, because the spot is already patched there. A second hook in nfs5_enhanced at `0x450E48` would collide. This fits the rule "own feature → LFSP"; the user decides.
  - Effort: small (about 20 lines, one build, runs A/B).
- **F2b (not recommended):** at `0x450E7D`, instead of `return`, draw the last level as long as (d − r) < D. `R_CullTrackObjects` limits static objects to D anyway, so this is the same as `TrackDetail = 2` (§16). Small parts with 120–150 m would then also go up to D.
- **Fallbacks rated:**
  - Fix DDS: for M2, DDS is only safe everywhere up to `TrackRange` × 600 / 600 = 1.6. DDS 3 is only safe at places with a small value. Not a good replacement for F2.
  - `.scn` priority: **does not exist** ✅. `.scn` only holds cameras, triggers, particles and sound (`re/03-STRECKE.md` §3.5) and has no effect on the selection.
  - Data fix as an alternative to F2: raise the ranges in `Base` (u16 at +0x64 + 12·i + 0xA) in the `.crp` (`work/track` tools). This works per track, but is tied to DDS.

**👤 picture 2026-12-12 (`screenshots/b2/b2_coastal_schwebend_20261212.webp`, installed configuration DDS 5, `OcclusionRange 220`, `OcclusionEdge 1.0/300`, `TrackRange 1.6`):** coastal, view over a headland to the sea, crosshair at the road side of the headland 361 m. Above the headland a greenish piece floats with no ground below it; behind it only water and sky. At 361 m neither M1 nor M2 applies. The floating piece lies further away, its distance is not measured. Candidates, not yet proven:
- (a) occlusion walls like B20: the ground around the piece is dropped at a wall.
- (b) a result of F1: the middle ground is only dropped at walls of type 1 (coastal: one wall) and is now drawn up to D, but static ground next to it at every wall (?).
- (c) M2.
Separation by INI: `OcclusionRange = 5000` (walls off) and `TrackRange = 8`.

**Measurement Insert key (👤 2026-12-12, `Game CD/drivers/dx11z.log` "Distance probe", run with `TrackRange = 8.00` according to `lfsp.log`, `OcclusionRange = 220`):**
- The probes in the area of the floating piece (pixels 1884–1908 / 608–638) hit an opaque object with texture hash `FA262D13` (60 corners) at **1294–1318 m**. Also alpha faces with 6 corners (`57FB5FF0`, `64189194`, tree billboards) at 1300–1333 m. Next to it the probes only hit sky (`00000000`, `3170E0C5`) or water (`28A6F8AA`, 564–1013 m).
- With `TrackRange = 8` the range limit of the roads is at 4800 m and that of the ground `CNK…` at 10 000 × 8 m. At 1300 m **M2 is ruled out**. M1 is at max(3000, D) and is ruled out as well.
- Still open: (a) occlusion walls (active from 220 m in that run, edge test from 300 m); (d) the edge of the view distance itself. On coastal D = 5 × `.key` value (261–600 m) = 1305–3000 m. If the place lies in a section with a small value, 1300 m is exactly the limit, and there the cut is jagged by whole objects (see §16 "jagged edge").
- Missing for the separation: the camera position, from which the section, the `.key` value and so D follow offline through `SimD`; and run 1 with `OcclusionRange = 5000`. An offline match needs the camera position (`lfsp.ini [Debug] TrackDiag = 1`, key G → `B21: Messung (Taste), Kamera x y z` in the log) and the distance to the piece (crosshair).

**Note for 3C.2b/3C.2c (?):** `LIGHTHOUSE_MID1`, `LIGHTHOUSEBASE_MID1` and `BOAT REF1–4_MID1` are middle ground with `0x400000`. So in mod 1.1.0 they were dropped beyond 600 m, but the light or the smoke of another object was not. Check whether B1/B3 also belong to M1. → Checked in §2.2 (B1) and §2.3 (B3). The boats `BOAT REF…` play no part: the smoke hangs on the water `WATER_MID2_28`, the ship is the tanker `TANKER2_MID2`.

#### 2.1.1 Fix 3C.4 F2 (2026-12-15) – built and installed, **NOT tested**

**What:** the limit behind the last detail level (M2) follows the view distance. LFSP, `lfsp/lfsp.cpp` (`TrackDistScaleNow`, `TrackDistDetour`, `TrackCutoffKeep`/`TrackCutoffDetour`), new switch `[World] TrackRangeFollowsView = 1` (0 = old fixed `TrackRange`). Installed `Game CD/lfsp.asi` MD5 `a978cda3513c970dfb404d63d8e15140`; before `c220647b…` (package D) in `Game CD/_backup/paketE/lfsp.asi.vor-paketE`, INI before in `lfsp.ini.vor-paketE` (MD5 `41174f9c…`; before the backup the INI only got the new block, otherwise the same). Build 0 warnings, defaults 378 keys, 0 errors.

**Evidence in the code (✅, Capstone on `Game CD/Porsche.exe` + decompiled code):**
- D: `R_SetDrawDistance` `0x44F1A0` writes `[0x6197CC]` = value × F11 factor, at least 50 (`0x44F1EE`/`0x44F207`); the mod hook passes in the value × DDS.
- **D per view:** `R_ViewBegin` stores the view in `[context + 0x10]` (context = `[0x628130]`, set once in `R_Init` `0x4676C8`). `R_DrawMainView` sets view `+0x124` = `[0x6197CC]` (`0x468C0B`), `R_DrawMirrorView` `+0x124` = max(`[0x6197CC]` × 1/3, 50) (`0x468D45`…`0x468D73`). **`[0x6197CC]` itself stays unchanged in the mirror**, so F2 reads the view (`[[context+0x10]+0x124]`, like `R_CullScene` `0x47FB40` for the view wedge), with `[0x6197CC]` as fallback when it is empty. Main view/mirror: `[context + 0x64]` = 0/1.
- `QueueChunk` `0x450DE0`: `[EBP-4]` = context (`0x450DF8`), `[EBP+0xC]` = distance² (normal objects (d − r)², middle ground d²), `[EBP-0x10]` = ftol of it, `[EBP-0xC]` = compare value. At `0x450E48` the FPU stack is empty, EAX/ECX/EDX are set again afterwards (`0x450E4B`/`0x450E51`/`0x450E55`) → a cdecl call in the detour is safe. Loop end `0x450E7D`: ESI = level count, EDI = head, count `[EDI+0xC]`, range u16 `[EDI + 0x6E + 12·i]`.
- **Callers:** `QueueChunk` has no direct call; the only data reference is the vtable `0x5B3CF0` (slot 1, RTTI `0x5B3CEC`). Called through `call [vt+4]` from `R_CullTrackObjects` (`0x47FA26` middle ground `0x400000`, `0x47FA5B` `0x20`, `0x47FAB8` normal objects), which only runs in `R_CullScene` ← `R_DrawScene` ← main/mirror view. ◐ Other virtual calls through slot 1 were not searched; the fallback through `[0x6197CC]` covers a missing view.

**Factor:** f = max(base, D/600), distance² × 1/f². 600 = highest original view distance (§2.1). Only computed again when D changes.

| `TrackDetail` | Patch | Base | Effect |
|---|---|---|---|
| 1 (default) | `TrackDistDetour` `0x450E48` (as before, now also with `TrackRange` = 1) | `TrackRange` | the level is 0 anyway → f only acts on the limit behind the last level. Road coastal (600) ends at max(960 m, D). Up to D = 600 × `TrackRange` (960 m) as before. |
| 0 | **new** `TrackCutoffDetour` `0x450E7D` (`5F 5E 5B 8B E5`) | 1 | level choice unchanged as in the game; only when no level applies, the last level is drawn as long as distance² / f² < range². Reason: the detour at `0x450E48` would push all level changes out by f (DDS 5: finest level five times as far) – more geometry with no use for M2. At D ≤ 600 m like the game (smooth, no jump at 600 × `TrackRange`; differs from the task "base `TrackRange`": `TrackRange` never applied at 0). |
| 2 | unchanged (no limit) | – | – |
| 3 (test) | unchanged | – | – |

- With `TrackDiag` ≥ 1, `TrackCutoffDetour` jumps to `0x450E86`, where `TrackLevelDetour` sits; it gets ESI = last level and draws it unchanged with `TrackDetail = 0`.
- **Rear view mirror:** own D (D/3) → f = max(`TrackRange`, D/1800). At DDS 5 (D ≤ 3000) at most 1.67, so hardly more than before (1.6). If F2 read `[0x6197CC]`, the mirror would get f = 5.
- `TrackLevelSelect` (B21) and the sort distance of the queue still get the unscaled distance.
- Frame rate risk: with `TrackDetail = 1` roads and short groups (small parts 120–150 → D/5…D/4) are drawn in LOD 0 up to the new limit.

**Log:** with `[Debug] Measure = 1` every 10 s `3C.4 F2: TrackDetail …, TrackRange …; Haupt D … m, f …; Spiegel D … m, f …` in `lfsp.log`. Start line `Strecke: … TrackRangeFollowsView 1 …`, patch line `Strecke Reichweite x max(TrackRange, D/600)` or `Strecke letzte Stufe bis D/600 (TrackDetail 0)`. (These log texts are now in English, see the code.)

**👤 test (open):** `Game CD/lfsp.ini` still has **`TrackRange = 8`** from the measurement on 2026-12-12; with it f = 8 > D/600 and F2 has no effect. For the test:
1. coastal, DDS 5, `TrackRange = 1.6`, `TrackRangeFollowsView = 1`, `Measure = 1`: road up to the horizon without a gap? Log: main D and f ≈ D/600 (1305–3000 m → 2.2–5).
2. Same place with `TrackRangeFollowsView = 0`: gap as before (counter test), compare the fps of both runs.
3. Optional `TrackDetail = 0`: road up to the horizon, near level changes as in the game.
4. Look at the rear view mirror briefly (no missing parts, no fps loss).

#### 2.1.2 Rest of M2: road and ground on three tracks (2026-12-24) – built and installed, **NOT tested**

**Finding (✅ data, all 14 tracks, `work/re/tools/track_range/gaps.py`):** the fix 3C.4 F2 divides the view distance by 600 m. Three groups of road and ground end earlier than that, so their share of the view distance stayed too short on every section:

| Track | Group | Range | drawn up to, before | now |
|---|---|---|---|---|
| farmland | road `RD…` (239) | 500 m | 83 % of D | D |
| foothills | ground `CNK…` (394) | 500 m | 83 % of D | D |
| industrial | ground `CNK…` (109) | 400 m | 67 % of D | D |

The original only has this gap on sections with a view distance above 500 / 400 m. With the larger draw distance and D / 600 it was on every section.

**Fix (LFSP, `TrackDistScaleNow` in `lfsp/world.cpp`):** the function now also gets the head of the object (EDI in `QueueChunk`). If its last level ends at 400 m or later but before D, the factor is at least 1.01 · D / range, so road and ground reach D. Small things with 120–150 m keep the old factor. It applies with `[World] TrackRangeFollowsView = 1` (default). Installed `lfsp.asi` MD5 `2b006f31eb76bc717f3e7575ea753708`, before `8a9d004f…` in `Game CD/_backup/sonnenschatten/`.

**👤 test:** farmland, foothills, industrial by day with a far view: no missing road or ground before the horizon.

### 2.2 3C.2b B1: finding (2026-12-14)

Signs as in §2.1: ✅ code (or code + data) · ◐ derived · ? guess.

Sources:
- decompiled `Porsche.exe.c`, assembly from `Game CD/Porsche.exe` (`R_LoadParticleFiles`).
- coastal: original `coastal-orig.crp` (2000) and `coastal.crp.orig`, `.bak_redsmoke` and the installed `coastal.crp`. All four have the same emitter values. But in the installed build the tanker is moved (§2.2.1).
- `Render/particle.dat(.orig)` and `carpart.dat`, plus the emitters of all 17 `.crp`.
- mod code `src/subsystems/detail/detail.cpp`.
- scripts (temporary, not kept): `eflist.py`, `verts.py`, `road.py`, `band.py`.

**Short:** B1 is two separate bugs.

1. **Offset** ✅: an error of the original track, independent of DDS and mod. The emitter lies 213 m beside the funnel and names a particle system that does not exist. **Not fixed**, fix 3C.3.
2. **Smoke without the ship** (`boat smoke out of view range.png`) ✅: this is M1. Smoke and tanker hang on two different middle ground objects whose centres are 160 m apart. **Fixed in LHedit since mod 1.2.0**, except for a rest at the edge of the view distance D.

**Path of the track smoke (✅ code):**
- **Emitter:** an emitter is an `ef` leaf of type 3 on the object (`knowledge.md` §4, line "Emitter `ef`").
- **No own test:** `RDrawArticleBundle::QueueChunk` `0x450DE0` only puts the `ef` leaves of an object into list 4 (`R_QueueList4`) when two things are true: the object has passed all tests, and its chosen detail level has byte +1 ≠ 0. So the emitter is active exactly when its carrier object is drawn.
- **Creation:** `RDrawArticleBundle::DrawEffect` (formerly `DrawDecal`) `0x450D10` calls `R_ParticleMap_GetOrCreate` `0x455150` for type 3. The key is the pointer to the emitter data. On the first call the system is created (`RGenericParticleCreator::Create` → `RParticleEmitter::Ctor` `0x454250`). Each call sets +8 = 100 and +0x10 = distance² of the carrier (for middle ground d² to its centre).
- **Position:** the system stands at the stored world position `ef`+8, without a matrix. Only `R_DrawTrackObject` `0x450980` (objects with their own matrix) transforms a position. An offset from a camera, mirror or animation matrix is therefore ruled out.
- **Lifetime and drawing:** `R_ParticleTickAll` `0x4551E0` counts +8 down each tick and deletes the system at 0. `R_ParticleDrawAll` `0x455260` only draws systems with +8 = 100, so only in frames in which the carrier was in the queue.
- **Emission** (`RGenericParticleSystem::Update` `0x454C30`): up to the distance D × `volumeScalePct` the full rate applies. After that it falls linearly to 0 at D (`0x6197CC`). So the range of the particles depends on D and scales with DDS.
- **System lookup:** `RParticleEmitter::Ctor` looks for the tag `ef`+0x30 in the tree from `particle.dat` and `carpart.dat` (`R_ParticleDefMap_Find` `0x455D20`, exact search). If the tag is missing, the ctor takes the **first system of the tree**, so the smallest tag as u32 (`FE_Tree_Begin`). The game reads the files with the path prefix `[0x65B30C]`, only from the folder `Render` (◐).

**coastal data (✅ data):**

| Object | No. | Base flags | Class | Centre (x / y / z) | r | Detail levels |
|---|---|---|---|---|---|---|
| `TANKER2_MID2` (ship, static, without `tr`/`Anim`) | 645 | 0x4611 | middle ground 0x4000 → cull flag 0x20 (700 m) | 3306 / −9 / 469 | 107 | 1 level, 10 000 |
| `WATER_MID2_28` (water surface, carrier of the emitter) | 686 | 0x4701 | middle ground 0x4000 → 0x20 (700 m) | 3163 / −7 / 541 | 224 | 1 level, 10 000, byte +1 = 1 |
| `ef` 0 on no. 686, type 3 | – | – | – | position 3336.5 / 42.1 / 614.9 | – | system **`SHIP`**, axis A (0.50 / 0.09 / −0.86), axis B (−0.04 / 1 / 0.08) |

- **Funnel:** the tanker has a narrow tower of 19 corners at x 3339–3344, z 400–404, y 18–51 m. ◐ This is the "black exhaust tower" of the report; the colour is not checked.
- **Distance:** the emitter lies **212.8 m** from the funnel, horizontally almost only in z (x differs by at most 5 m). It sits 9 m lower than the top of the tower and 81 m beyond the other end of the ship over open water (tanker box z 378–534).
- **Direction:** axis A points in x/z (0.50 / −0.86). The long axis of the tanker points from the mast (3277 / 505) to the funnel (3341 / 402) in the direction (0.53 / −0.85). ◐ So the emitter was placed for this funnel; tanker or emitter were moved by about 213 m in z afterwards.
- **System `SHIP` missing:**
  - It is in no `particle.dat` (original 62 systems) and not in `carpart.dat`. In all 17 tracks it is the only emitter with an unknown tag.
  - So the game takes **`WF01` "WaterfallTop"**: 34 particles, texture `LAFW`, colour white, then light grey. ◐ In the game it looks like white haze.
  - With the own additions (`RSMK`, `effekte_eigen.json`) `WF01` stays the smallest tag. If an own system with a smaller tag is added later, the look of this "smoke" changes with it.

**Question 2 – is the picture in mod 1.1.0 explained by M1?**
- **Part 2 yes (✅ code + data).** Both objects have the 700 m limit, measured to their own centre.
  - The water centre is closer to the road: at least 224 m, the tanker centre at least 277 m.
  - On the road pieces **RD1160C–RD1192C** (behind the tanker) d(water) = 601–679 m < 700 m ≤ d(tanker) = 761–832 m. The smoke is there, the tanker is missing.
  - With DDS 4, D there is larger than 1000 m, so the emission runs at the full rate.
  - ◐ This fits the picture `boat smoke out of view range.png`, which is not in the workspace.
- **Since mod 1.2.0** `ObjectLimit20` sets the limit to max(700·DDS, D) ≥ D. Both objects then only end at the cell test against D (`R_OccMap_TestCell`).
  - A rest of "smoke without tanker" only stays in a narrow band at the edge of D: where the cell of the water centre still counts and that of the tanker no longer does (?, not measured). There the emission goes towards 0 anyway.
  - Occlusion walls test the same walls for both (both middle ground), but on different lines of sight (? rare).
- **Upstream** nfs5_enhanced keeps the 0x20 limit at 700 m again from 1.3.0 (comment on upstream #16 in `detail.cpp`). There the band RD1160–RD1192 remains. LHedit scales both limits.
- **Part 1 (offset) no:** it has nothing to do with M1.

**Question 3 – where does the offset come from (✅ data + code)?**
- The offset is the position of the emitter 213 m beside the funnel.
- Ruled out:
  - anchoring to a wrong matrix: the system stands at the world position, without a matrix.
  - boat animated, emitter fixed: the tanker is static.
  - rear view mirror or camera matrix: it does not go into the position.
- ◐ Calculation: 213 m across the view direction at 700–1000 m distance give 12–17°. At 3840 px render width (§7.3) and about 75° field of view this is roughly 600–900 px; if part of the offset lies along the view direction, correspondingly less. This fits "≈ 500 px".
- "Hidden at DDS = 1" (§1, T0): with DDS 1, D at the tanker is 373–503 m (`.key` values from section 994–1088; ◐ assumption: number in the RD name = section). The emission needs d(water centre) < D, and the water centre is at least 224 m away.
  - ? So the offset smoke should also be visible with DDS 1 near RD1024–RD1088, weaker or only briefly. Counter test in the 👤 test below.
- **M2 has no effect (✅ data):** tanker, carrier, all `BOAT REF…`, lighthouse and beam each have one single detail level with range 10 000.

**Fix proposal 3C.3:**
- **F-B1a, data (recommended):** in coastal put the emitter `ef` 0 on object 686 at the top of the funnel (≈ 3341.5 / 51 / 402.2) and enter an existing smoke system.
  - System: e.g. `SSTK` ("SmokeStack"), or create `SHIP` as a new own system (copy of `SSTK`, darker).
  - The tools exist: `work/track/szene.py` (move the Blender object `EMIT_0686_0_<system>_…` and choose the system, `apply_emitters`) and `effekte.py` (own type in `particle.dat`).
  - Optionally also hang it on the tanker: `NEUEMIT_` at the funnel lands on the object with the smallest enclosing box, which is the tanker (645); the tool also sets LOD byte +1 there. Then the smoke follows exactly the visibility of the tanker. The tool does not delete the old emitter; it would have to be moved or emptied.
  - Place: track mod (`work/track`), not LHedit/LFSP. Small effort, about 1 h with build and 👤 test.
  - Low risk: `particle.dat` applies to all tracks, but only coastal uses `SHIP`.
- **F-B1b, code (not recommended):**
  - Variants: LFSP corrects the emitter data in memory after loading the track (position and tag), or `RParticleEmitter::Ctor` gets a fallback for missing tags.
  - That would be code for a data error of a single track: more effort and risk than F-B1a.
- **Part 2:** no fix needed, F1 from §2.1 is done. No measure build needed.

**👤 test (confirmation, no build):** coastal, installed configuration (DDS 5), forward, section at the tanker (road pieces RD1024–RD1192, the tanker lies to the side on the sea).
- **Expected, part 2 fixed:** tanker and "smoke" appear and disappear together. Behind the tanker there is no smoke without the ship any more.
- **Expected, part 1 open (→ 3C.3):** the smoke is not at the funnel, but about 210 m beside it over open water, beyond the other end of the ship. It is whitish (WaterfallTop).
- **Counter test DDS 1** (`DrawDistanceScale = 1.0`, same place close to the tanker): if the offset smoke is visible then too, this proves that the offset does not depend on DDS.
- **To place it:** `lfsp.ini [Debug] TrackDiag = 1`, press key G at the place (camera position in the log).

#### 2.2.1 Fix 3C.3 F-B1a (2026-12-15) – built, **NOT installed, NOT tested**

**Fix (✅ data):** emitter `ef` 0 on `WATER_MID2_28` (686) on the **original** track:

| Field | before | after |
|---|---|---|
| position `ef`+8 | 3336.505 / 42.084 / 614.872 | **3341.495 / 51.010 / 402.856** |
| system `ef`+0x30 | `SHIP` (missing → `WF01`) | **`SSTK`** ("SmokeStack") |

- **Position** checked on the model: centre of the 3 top corners (cap) of the funnel of `TANKER2_MID2` (645), corners 3341.90/51.02/402.19 · 3340.66/51.01/402.81 · 3341.93/51.01/403.57. The proposal above (z ≈ 402.2) was the one corner, the centre of the cap is at z 402.86.
- **`SSTK`** is in `Render/particle.dat` (installed) and in `particle.dat.orig`. Otherwise it is only used in industrial (8 emitters, axis B there (0/1/0)). No new `SHIP` created, `particle.dat` stays unchanged.
- **Unchanged:** type 3, carrier 686, axes A/B, LOD byte, all other data. So it still holds: the smoke is active as long as the water 686 is drawn, not the tanker (§2.2 path). Centre 686 (3163.4 / −7.4 / 541.4) and funnel are 233 m apart. The emission uses d² to the centre of 686, the new position does not change that.

**Files (track mod):**

| File | MD5 | Size |
|---|---|---|
| input `Game CD/GameData/Track/coastal-orig.crp` (original 2000) | `4fb068ffe48cb266525e06643ff98f0d` | 1 735 195 B |
| output `out/3c3/coastal.crp` | `393985f9e4243414f895cb5d8fbf2ae3` | 1 882 801 B |
| script `out/3c3/b1_schiffsrauch.py` (`python -I b1_schiffsrauch.py <in.crp> <out.crp>`) | `3e093d1959dccba291b56aca8e295570` | – |

**Counter check (✅):**
- Unpacked, both files have the same length (4 698 112 B). Only 12 bytes differ, all in the leaf `ef` 0 on 686: position (+8…+0x13) and system (+0x31…+0x33; the `S` at +0x30 is the same).
- With `szene.emitters`: 69 emitters in both files, only this one changed. Packing again and unpacking again gives the same bytes.
- The output is packed with `qfs.compress`, like every `strecke.py` output. So the packed file differs everywhere; the larger file is normal.

**Not installed – reason (✅ data):** the installed `coastal.crp` (`755699927254cccdb36a5f32252c75f8`, 2 131 322 B, build 2026-11-25) is not the original but the track mod build (`strecke.py bauen` with target smoke, boat, freighter, wall lines). Two results:

1. **Original fix replaces the mod:** the output here is based on the original. Installing it would remove the whole track mod. Also the next `strecke.py bauen coastal` builds again from `coastal-orig.crp` plus Blender OBJ and overwrites any direct change. The emitter 686 is in no OBJ (`coastal_extras.obj` has 31 `EMIT_`, not 686).
2. **Tanker moved in the mod:** in the build `TANKER2_MID2` is no longer at the original place.

   | Build | Funnel cap (centre) |
   |---|---|
   | original up to `vor-bau-20261116-224153` | 3341.5 / 51.0 / 402.9 |
   | from `vor-bau-20261120-205600` up to installed | **4991.7 / 45.8 / −1697.0** |

   In between it was moved step by step. So in the mod the emitter (unchanged 3336/42/615) lies about 2.8 km beside the funnel, not 213 m. The coordinates of this fix would put the smoke at a place without a tanker there.
- **Side finding (✅ data, ◐ effect):** in the installed build **the Base box and centre of 645 still have the original values** (box 3252.7…3362.1 / −47.7…53.4 / 377.6…534.0, centre x 3306.4), but the corners lie at x 4968…5117, z −1720…−1674. ◐ So the middle ground test of the tanker computes from the old place (§2.2: d² to the centre). The moved tanker appears and disappears by the camera distance to the old place. Untested. The tool (`trak_obj` import, "264 values changed, 0 objects rebuilt") obviously does not adjust the Base when moving. ◐ `NEUEMIT_` also picks the carrier by the Base box and so would not find the moved tanker.

**Way to the test (👤 decision open):**
- **(a) Check the original fix:** use `out/3c3/coastal.crp` for a while instead of the installed file. Back it up to `Game CD\_backup\3c3\` first and restore it afterwards. The track mod is missing during the test.
- **(b) Fix in the track mod:** this is more than F-B1a:
  - First the tool must adjust the Base of 645 when moving.
  - Then add an emitter at the tanker funnel in Blender (`NEUEMIT_SSTK_…` at 4991.7/45.8/−1697.0, carrier then the tanker).
  - Plus an `EMIT_0686_0_…` object in the OBJ, so that the old emitter stays moved or changed.
  - Then `strecke.py bauen coastal`.

**👤 test (after (a)):** coastal, forward, tanker (road pieces RD1024–RD1192), DDS 5 and counter test DDS 1 (`DrawDistanceScale = 1.0`).
- **Expected:** the smoke rises from the top of the funnel. It is darker and smoke-like (`SSTK`), no more white haze. It no longer sits 210 m beside it over the water.
- **Still known:** the smoke hangs on the water 686. ? At the edge of the view distance smoke and tanker may briefly appear apart (§2.2 part 2, rest band).
- **Report:** whether the position is right and whether `SSTK` fits the size of the tanker (in industrial it sits on factory chimneys). Otherwise an own `SHIP` through `effekte.py` is possible, as a copy of `SSTK` (larger or darker).

#### 2.2.2 Mod variant: smoke moves with the tanker (2026-12-16) – installed, 👤 test ❌ (no smoke)

Reason: 👤 in the track mod the tanker drives on a path. It is object **770** `NEU_0456_-_frachter-moving` (`OBJECT01+K3`), a new object with an Anim/Anqt path (2829 m, 783 s). It has the same 10 materials as `TANKER2_MID2` and the same funnel cap (3 corners, 98.7 m above the bottom edge).

**Moving particles (assumption before the test; disproved for objects with a path, see "Cause" below):**
- Objects with a path are drawn by `RDrawAnimArticleBundle::Draw` `0x450010`.
- **Lights** (type 2) go there through `R_DrawTrackChunkNight` `0x450380` → `R_DrawLightSprite`. This function does not handle particles (type 3).
- **Particles** go through `R_DrawTrackObject` `0x450980`. It calls `Draw` every frame with the matrix of the object when element +8 of the bundle table is set:
  - type 3 leaves → `R_ParticleMap_GetOrCreate` with **`RGenericMovableParticleCreator`** `0x455030`.
  - `Mat4_TransformPoint(matrix, ef+8)` → vtable +0x10 (`0x4550B0`, writes the position to +0x58, which the emitter points to).
  - So the position follows the object every frame. The axes are **not** rotated, they stay in world direction.
- **When +8 is set:** `WAnimatableBundle::UpdateAll` `0x476810` sets +8 = article as long as the animation controller has state 1. For paths that is `QuatAnim` (`QuatAnim::Evaluate` `0x4715A0`: 0 resting, 1 running, 2 end). At 0, +8 is cleared.
- **Only used for props so far:** the original only uses this path for parts that can be knocked over: 291 type 3 emitters on hydrants, boxes and bins (`SmackAnim`, state 1 after the hit). No track of the 17 has a particle emitter on an object with a path (✅ data).
- **Tool wrong:** `szene.py` / `apply_emitters` says "particles do not move along". That is only true for the static path (`DrawEffect`).

**Patch (base: installed mod build `755699927254cccdb36a5f32252c75f8`):**
- **New** on 770: `ef` 01, type 3, system **`SSTK`**, position **local 62.148 / 98.714 / 1.558** (centre of the cap corners of 770), axis A (1/0/0), B (0/1/0) as `NEUEMIT_`. Leaf and new child list are added at the end of the file, entry 770 points to the new list (same way as `apply_emitters`). LOD byte +1 of 770 was already 1.
- **Off:** `ef` 0 on 686 (`SHIP`, fixed over the water) type 3 → **0**. ✅ code: `DrawEffect` only handles 2, 3 and 4. `R_DrawTrackObject` tests for 3, `R_DrawTrackChunkNight` for 2.
- **Counter check (✅):** in the old part of the file only the type word of 686 and the Arti entry 770 (count, offset) differ. Plus 384 B at the end. All other 73 emitters are the same, and all leaves except at 686/770 are the same.

| File | MD5 | Size |
|---|---|---|
| input = installed before, backup `Game CD\_backup\3c3\coastal.crp.vor-3c3-mitfahrend` | `755699927254cccdb36a5f32252c75f8` | 2 131 322 B |
| `work/track/out/3c3/mod/coastal.crp` = **installed** `Game CD/GameData/Track/coastal.crp` (2026-12-16) | `d98942b4bd9ff293fb9b1a98d18c39e9` | 2 131 472 B |
| script `work/track/out/3c3/b1_rauch_mitfahrend.py` | – | – |

**Note:** the next `strecke.py bauen coastal` builds again from `coastal-orig.crp` plus OBJ and drops this patch. To keep it, the tool must be able to do two things:
- hang `NEUEMIT_` on an object with a path (local like `NEULICHT_`, add-on: `light_host`/`write_lichter`),
- switch off an original emitter.

**👤 test:** coastal, installed configuration (DDS 5), where the tanker drives. Going back: copy the backup above back.
- **Expected:** the smoke rises from the funnel and follows the moving tanker. Older particles stay behind as a trail. Over the water at 3336/615 there is no white haze any more.
- **If no smoke is visible:** then the path animation does not set state 1 as assumed, or 770 does not go through this path. Then `TrackDiag` and key G (position in the log) help to place it. An LFSP hook would be the way out.
- **If smoke appears at a fixed place or near the world centre:** please report picture and position.

**Result 👤 test (2026-12-16) ❌:**
- No smoke and no other emitter can be seen on the moving freighter. The picture shows the freighter at dusk in the rain, without smoke at the funnel.
- The old haze over the sea is gone ✅. So type 0 switches an emitter off.

**Cause (✅ code + 👤 test, corrects the reasoning above):**
- `UpdateAll` only sets element +8 of the bundle table when the element has a controller (+0x1c ≠ 0) and it reports state 1.
- There is a controller only in two cases:
  - **(a)** the `animdefs.txt` entry of the object has type 3. Then `WAnimatableBundle::Build` `0x4772F0` builds a `SmackAnim` controller. It only has state 1 after being knocked over (`SmackAnim::Update` `0x4711E0`, `Trk_InstRange_IsOutside`).
  - **(b)** a car hits the object. Then `Sim_CarHitObjects` → `WTreeElem_Object::UpdateAnimated` `0x487290` → `WAnimatableBundle::EvalIfDynamic` `0x4767D0` → `Evaluate` `0x476380` runs. It picks a hit animation by the impact speed and creates `QuatAnim` controllers for it (`Anim_Start` `0x4716E0` → state 1).
- Otherwise `Build` only calls `Evaluate` when the `Anim` value +4 ≠ 0. For 770 it is 0 (`Anim` = `991e0000 0…`).
- 770 has the key `Base`+0x44 = `N500`. In `animdefs.txt` `N500` only has an audio section, no `ANIM`.
- So objects with a path move **without a controller**: `Draw` takes the matrix through vtable +0x14 of the bundle. +8 stays 0, `R_DrawTrackObject` never runs, and type 3 leaves on objects with a path have no effect.
- The moving path through `RGenericMovableParticleCreator` only applies to props after a hit: hydrant fountain, box explosion.
- ⇒ With data alone, smoke cannot be bound to an object with a path.

**State of the file:** the installed file (`d98942b4…`) stays for now. The old emitter is off, the new one on 770 has no effect but is ready. Going back works with `Game CD\_backup\3c3\coastal.crp.vor-3c3-mitfahrend`.

**Way to moving smoke (code; 👤 2026-12-16: do not do it, leave it as it is):** an LFSP extension (e.g. `[World] AnimEmitters = 1`):
- In `RDrawAnimArticleBundle::Draw` `0x450010`, for elements **without a controller** (+0x1c = 0) call `R_DrawTrackObject(ctx, matrix of the frame, article, 0)` ourselves.
- The matrix is the same one `Draw` uses to draw the object.
- Props with a controller (hydrants, boxes) stay untouched.
- In the 17 original tracks there is no type 3 emitter on an object with a path (✅ data). So original content does not change.
- The existing emitter on 770 would then work at once.

### 2.3 3C.2c B3: finding (2026-12-14)

Signs and sources as in §2.2.

**Short:** B3 is M1 ✅ (code + data) and so **fixed since mod 1.2.0**, in LHedit as upstream. The "light" is neither a light emitter nor a flare. It is the rotating beam, an own animated object without the middle ground flag. The tower, however, is middle ground with the fixed 600 m limit.

**Where the light comes from (✅ data):**
- **No emitter, no flare:** the lighthouse has no `ef` leaf, so neither a light sprite (type 2) nor a flare from `flare.dat`. The type 2 lights of coastal are only `bldy` dome lamps on houses and the running and warning lights of the templates (`EndWall`, `Pilon`, `SawHorse`). The `.scn` have no light elements.
- **Beam:** the animated objects `BOX01` (no. 16, Base 0x611, r 71.6) and `OBJECT01` (no. 456, 0x601, r 67.4). Both have 401 frames `Anqt` and the anchor 3247.5 / 75.7 / −255.4 (`knowledge.md` §4, line "object animation"). The anchor lies exactly on the axis of the tower; the top of the tower is at 3247.5 / 94.4 / −255.4.
- **Tower:** `LIGHTHOUSE_MID1` (no. 444, 0x2611, centre 3247 / 28 / −260, r 66.5) and the base `LIGHTHOUSEBASE_MID1` (no. 445, 0x2610). Both are middle ground 0x2000 and get the cull flag 0x400000.
- **Installed `coastal.crp`:** same values. The own objects 769/770 (`BOX01+K2`, `OBJECT01+K3`) are not middle ground and do not matter for B3.

**Culling (✅ code, `R_CullTrackObjects` `0x47F890`):**
- **Beam:** it has neither 0x2000 nor 0x4000 but has `Anqt`, so it is a normal object. It is drawn as long as (d − r) < D (r ≈ 70 m; ◐ the sphere of the anim bundle is not recalculated). Its detail level reaches 10 000, so there is no M2 limit.
- **Tower:** it is drawn as long as d < 600 m to the centre (360 000 at `0x47FA08`), in mod 1.1.0 independent of D.
- **Mod 1.1.0, DDS 4:** on 106 road pieces (among them RD0000–RD0100 right after the start, up to RD1392 in total) the tower is ≥ 600 m away, but the beam is still in range with (d − r) < 2400 m. The beam then floats without the tower (◐ view cone and walls not recalculated).
- **Original:** there this practically does not happen. On coastal the `.key` value forward is at most 503 m, backwards 533 m (from section 1342) or 600 m (sections 0–113). With D ≤ 533 m the beam ends before 600 m. Only at value 600 and full F11 level a band of 70 m remains at the edge of D.
- **Since mod 1.2.0 (✅ calculation):** `ObjectLimit400000` sets the limit to max(600·DDS, D). With D = DDS × value × F11 factor, 600·DDS lies DDS × (600 − value × F11) above D.
  - At value ≤ 533 m that is at least 67·DDS m, so at least as far as the end of the beam (d < D + 70). The tower then stays at least as long as the beam.
  - Rest (◐): backwards in sections 0–113 (value 600, F11 full) the gap is 0. There the beam can stand without the tower in a 70 m band exactly at the edge of D. This only happens when the lighthouse is exactly D away there (from RD0000–RD0016 1.0–1.2 km, so at DDS ≈ 1.7–2). With DDS 5 (D = 3000 m) it does not happen.
- **At the edge of D** the same cell test decides for both. They stand at the same point (5 m apart), so they drop together (◐).
- **Walls:** `R_OcclusionWallTest` `0x488B50` only drops middle ground at walls whose byte +0 ≠ 0; normal objects drop at every active wall ✅. So a wall can at most remove the beam and leave the tower, not the other way round.

**Fix 3C.5:** not needed, B3 is fixed with F1 (mod 1.2.0). Only the 👤 confirmation is open.

**👤 test (confirmation, no build):** coastal, installed configuration (DDS 5, nfs5_enhanced 1.4.0-LH.2), forward.
- **Place:** right after the start (road pieces RD0000–RD0100) the lighthouse is 1.0–1.2 km away. ◐ This is probably the place of the report.
- **Expected:** lighthouse and base stand, the beam turns at the top of the tower. No beam without the tower can be seen anywhere.
- **If it does happen:** note the camera position (`TrackDiag = 1`, key G). Then there is another cause, e.g. at the cell edge at D.

---

## 3. B4: alpha edges on the bush (dx11z analysis, 3C.6 ✅)

**Symptom:** upper half of the bush with white edges; trees with an alpha map behind it partly show through correctly → the alpha discard works PARTLY, edge pixels come out wrong (white instead of discarded).

### 3.1 Alpha test pipeline: logic correct ✅

- `shaders.h` → `AlphaPasses(a)`: switches over `g_Flags.z` (1 = NEVER … 7 = GEQUAL, default/8 = ALWAYS), `MainPS` does `if (!AlphaPasses(current.a)) discard;`.
- `driver.cpp` SetState: case `0x24` (ALPHAREF) → `ALPHAFUNC = stored(0x40)+1 : 5u` (default GREATER – correct for the D3D7 default); case `0x40` → `ALPHAFUNC = v+1`.
- `ApplyPipeline`: `m_Flags[2] = ALPHATESTENABLE ? ALPHAFUNC : 8`, `m_AlphaRef[0] = (ALPHAREF & 0xFF) / 255.0f`.

→ **The cause of B4 is NOT in the alpha discard itself.**

### 3.2 Prime suspect: forced alpha for palette textures (P4/P8)

`formats.cpp` → `ConvertLevel`:

```cpp
case P4:
    out[i] = palette != nullptr ? (palette[index] | 0xFF000000u) : Pack(255, index*17, index*17, index*17);
case P8:
    out[i] = palette != nullptr ? (palette[index] | 0xFF000000u) : Pack(255, index, index, index);
```

**Effect:** every palette entry is forced to **alpha = 255 (opaque)**. So a palette slot with A = 0 (transparent slot, typically white RGB) renders **white instead of transparent** – exactly the B4 symptom "white edges".

**Important detail:** in real D3D7, `PALETTEENTRY` has no alpha field (only BGR + flags) – P4/P8 are opaque formats there, and the forcing would be a *faithful* emulation. But the texture layer here passes palettes as `uint32_t[]` (`TextureUpdate(texture, pixels, palette)`), which CAN carry alpha. Whether gimme.dll relies on palette alpha **cannot be decided without runtime data**.

### 3.3 Deciding test (👤 user, needs a mod rebuild)

Temporary log in `Driver::TextureUpdate` (driver.cpp ~line 2057): for P4/P8 entries log the format, size and the alpha values of the palettes. Drive the bush scene:
- **Palettes with A = 0 exist** → H-B4a confirmed → fix: use the palette alpha instead of the forced FF (`out[i] = palette[index];` or `palette[index] | (palette[index] & 0xFF) ? ... : 0xFF000000u`).
- **All palette entries A = 255** → H-B4a disproved → the bush texture uses ARGB1555/DXT1; the bug is then in the stage op/`m_WhiteDiffuse`/sampler – more analysis needed.

### 3.4 Clarified: the log error `palette count … not valid`

**Clarified (2026-10-14):** the log string does **NOT** come from dx11z, but from `src/subsystems/patch_silent_compat/silent_compat.cpp` (feature `FixPictureConversion = 1`): when converting the driver picture (`AllDrivr.fsh` → `pic16.fsh`), the shape parser in `gimme.dll` (RVA `0x1054A0`) reads a palette count from a block that is too short and would read heap garbage. The mod rejects invalid counts and logs `'gimme.dll' shape palette count {} is not valid, palette ignored`.

→ **Independent of B4**, it concerns the frontend picture conversion after the race and is already an active bug fix of the mod. PLAN.md phase 3C (at that time) "open points (a)" can be closed with this: no dx11z path, no separate tracking needed.

---

## 4. B5: grey triangles at the edge of the sky (dx11z analysis, 3C.7 ✅ – hypothesis)

**Symptom:** triangular grey areas at the outer edge of the sky, only at some places of the map, for short moments; **only with the mod** (compared with vanilla: no bug without the mod).

**Findings:**
- The sky is rendered as normal geometry (no separate skybox path in dx11z); the VS does `saturate(z) * w` (no W projection for infinitely far geometry).
- Depth: `ClearWindow` uses `m_ClearDepthValue` (case `0x43`, clamp 0–1); `DEPTH_BIAS_UNIT = 1/32768`; `m_DepthBias` through case `0x18`/`0x66`.
- Rasterizer: `FrontCounterClockwise = FALSE` (D3D7 CW front), `DepthClipEnable = TRUE`, cull mode mapping `2→FRONT, 3→BACK, else NONE`.

**Hypothesis (not finally placed):** depth precision conflict with a large far clip distance (T1: `700 * 4 * 2 = 5600`) OR missing depth write suppression for the sky geometry → single sky triangle pieces win the depth test against already drawn geometry and appear as grey triangles.

**Next step:** when there is time, read `ClearWindow` (driver.cpp ~lines 1516–1600) + the depth bias handling in detail; maybe log the sky pipeline state (Z func, depth write) in the affected scene. Fix candidates: force the sky Z func / depth write off for sky passes / adjust the depth bias.


### 4.1 Update 2026-10-16: new finding and hypothesis H-B5w

**Observation** (`doc/screenshots/b5_sky_hole_edge.png`):
- At the **left and right screen edge** a **triangular piece of sky** is briefly missing at some angles. Instead you see the grey or purple clear colour.
- Most visible in corners.
- Also happens with `DrawDistanceScale = 1.0` / `FarClipMultiplier = 1.0`.
- Not there without the mod (§4).

**Hypothesis H-B5w (widescreen):**
- `[Widescreen] HorPlus = 1` opens the field of view to the sides beyond 4:3. The mod only adjusts the **vertical** culling angle of the camera (`widescreen.cpp`, `m_TanHalfVertical`); it does not treat the sky separately.
- The engine drops large sky triangles by its 4:3 logic, typically those whose corner lies behind the camera (no clip handling). In the 4:3 picture these areas were outside the picture; with Hor+ they become visible at the edges.
- The earlier hypothesis (depth precision, §4) does not fit the independence from the view distance and the position at the screen edges.

**Test:** `HorPlus = 0` (picture stretched, field of view as in the original). INI backup: `nfs5_enhanced.ini.before-b5test`.
- Holes gone → H-B5w confirmed. Ways to fix: (a) widen the engine culling for the sky (hook in `gimme.dll`/`porsche.exe`), (b) in dx11z match the clear colour to the horizon (only hides it), (c) `FovMultiplier < 1` as a compromise.
- Holes stay → follow the cause in the renderer (dx11z depth path, §4).

**Result ✅ (2026-10-16):** with `HorPlus = 0` the holes are gone → **H-B5w confirmed**, B5 is a result of the wider field of view. INI back to `HorPlus = 1`.

**What the mod already does right:** the culling planes of the EAGL camera (`m_TanHalfHorizontal`/`m_CosHalfHorizontal` at +0xF8) are computed by the original function `SetPerspective` from the new, wider FOV. So the main camera culls correctly. The sky must therefore be sorted out somewhere else, with its own logic and probably a fixed 4:3 angle.

**Starting points in `porsche.exe`** (Ghidra export): `FUN_00459660` (Sky_ConfigCtor)/`FUN_00459700` (Sky_LoadConfig) load the sky configuration (`SkyCnfig`, `Sky\%s.bin`), `FUN_0045dbd0` (Sky_Load) loads `Sky\%s.fsh` (called from `FUN_0045dd00` (Sky_LoadDefault), `FUN_00468fb0` (R_InitRace)). The draw and cull function of the sky is probably close by. The export has no decompiled code; Ghidra 12.1.4 and the project `GhidraNFSP/NFSP.gpr` are there, a headless decompilation of single functions is possible.

**Ways to fix:**
1. **Engine patch (clean):** find the sky culling and widen it to the real Hor+ field of view (new hook, like `SetPerspectiveHook`).
2. **Hide it in dx11z:** match the clear colour to the horizon colour before each frame. The hole is then less visible, but stays.
3. **`FovMultiplier < 1`:** less side view, fewer holes; only a compromise.

### 4.2 Cause in the code and fix (2026-10-16, engine way)

Decompiled with Ghidra headless (`GhidraNFSP/decompile.cmd`; the output in `work/re/` stays local).

**Draw path:**
- The frame `FUN_00468ae0` (R_DrawScene) calls `FUN_0045d7d0` (Sky_FrameUpdateDraw) before the world, which in turn calls `FUN_0045d030 (Sky_Animate)` (movement) and `FUN_0045d4f0 (Sky_Draw)` (drawing).
- `FUN_0045d4f0` (Sky_Draw) sets near/far to 0.15/700, moves the camera to the origin and draws the sky layers through `FUN_0045d470 (Sky_DrawLevels)` (virtual, vtable +4).
- Layer classes: vtables `0x5B3E8C`, `0x5B3EA0`, `0x5B3EB8`.
- The draw methods `0x45B380` and `0x45BD40` (not detected as functions in Ghidra, analysis gap) split each layer into **9 patches** of 10×10 vertices each. For each patch `FUN_0045abb0` (SkyLevel::CullPatch) tests four corners and four edge centres against a wedge.
- Exception: with a steep view (`view+0x104 ≥ 0.5`, middle patch from 0.4/0.35) it always draws.

**The wedge:** `FUN_0045aaf0` (SkyLevel::BuildCullPlanes) builds two horizontal planes at ±(90° + half angle) around the view direction (`view+0x100/0x108`). The half angle comes from **`view+0x130` = half FOV in degrees**, at least 37.5° (`0.104166 × 360`).
- The mod only widens the field of view in `SetPerspective` (`0x5391B0`). The engine passes this value to `SetPerspective` itself (`view+0x130 × 2`), so it stays at 4:3.
- Result: in the 16:9 picture (Hor+) patches at the left and right edge are cut away. Because only corners and edge centres are tested, this only happens at some angles, so briefly in corners.

**Fix (ASI, `work/patches/asi/asi-nfsp.patch`):**
- New hook `SkyCullPlanes` on `0x45AAF0` in the widescreen part. Signature `A1 30 81 62 00 83 EC 18 56 8B`, only active with `HorPlus = 1`.
- For the duration of the original call it sets `view+0x130` to the Hor+ half angle (`atan(tan(h) · side correction · FovMultiplier)`, +5 % reserve) and restores the original value afterwards. Otherwise the field would feed `SetPerspective` again, where the mod would widen twice.
- Built with MSVC/NMake through `work/patches/asi/build_asi.cmd`. Installed as `Game CD/nfs5_enhanced.asi` (MD5 `306ef8bb3401de68df4fc6cb2350ef1c`), original backed up as `nfs5_enhanced.asi.bak` (`55f778dc…`).
- **Note:** this is the first own ASI build. The release was probably built with another compiler (different file size). During the test also look for problems outside the sky, and the mod log must show `Hook SkyCullPlanes installed at 0045AAF0`.


**Result B5 ✅ (2026-10-16):** with the hook `SkyCullPlanes` the sky holes are gone (log: `Hook SkyCullPlanes installed at 0045AAF0`, `work/logs/b5-skycull-*`).

### 4.3 B13 – map chunks at the screen edge hidden too early (2026-10-16)

**Symptom** (`doc/screenshots/b13_chunk_cut_right_a.webp`, `…_b.png`): at the right screen edge the track geometry (rocks, trees) ends with a vertical edge, behind it only sky. A chunk is not drawn although it lies in the picture.

**Cause (same pattern as B5):** a search for all readers of `view+0x130` (`GhidraNFSP/FindDisplacement.java`) finds `FUN_0047f550 (R_WorldCullVolume)` (called from `FUN_0047fb40` (R_CullScene) in the frame `FUN_00468ae0` (R_DrawScene)).
- The function builds the 2D view pyramid with `FUN_0047f210` (R_Build2DFrustum) (`tan(half angle) · distance`, height × 0.75) and two side planes (rotation by ±half angle). The track chunks are selected with it.
- Here too it is the **4:3 half angle**.
- Other hits: the sun functions `0x460290`/`0x460460` read `+0x130` of the sun object, not of the camera (false hit), plus a frontend function `0x4D3420`.

**Fix:** second hook `WorldCullVolume` on `0x47F550` (signature `81 EC FC 00 00 00 53 8B 9C 24 04 01 00 00`), the same method as for `SkyCullPlanes`: set the half angle to the Hor+ value for the duration of the call, then back. Both hooks share `WidenViewHalfFov()`. ASI build MD5 `fffd41ab49df85f466e6573d862cb3ec`, previous `nfs5_enhanced.asi.b5`.

**Result ✅ (2026-10-16, `work/logs/b13-worldcull-*`):** the chunks at the screen edge stay, the sky is fine, no problems. **B13 fixed.**

**Possible side effect:** more chunks are selected (a bit more load). For B2 (map gap, depends on DDS) a counter test is worth it, because the same selection could be involved.

---

## 5. B6: flickering of damaged car geometry ✅ fixed

**State 2026-12-06:** fixed with the fix of B37 (nfs5_enhanced `[CarFixes] DamageCullFix`), 👤 confirmed. The guess below was right at its core: the engine drops parts of the deformed geometry with data of the undeformed model. The code is in `Porsche.exe`, not in `gimme.dll`.

**Symptom:** damaged car geometry flickers when the camera moves (rear right corner); only with a damaged car; not related to DDS.

**dx11z finding:**
- dx11z has **no frustum culling** – it renders what it is given. The rasterizer cull only works by side (FRONT/BACK/NONE) and cannot explain flickering when the camera moves.
- → **B6 is very likely on the engine side:** static bounding boxes in `gimme.dll` vs. the deformed (damage based) mesh. If the engine culls away parts of the deformed geometry because the culling volume is not deformed with it → flickering when the camera moves.

**Next step (3C.8):** `gimme.dll` analysis through the Ghidra export: find the bounding box/frustum cull function of the car render path; check whether the box is recomputed every frame from the deformed geometry or stays static. Fix candidates: (a) switch off/widen the culling for damaged cars, (b) bounding box recompute hook.

---

## 6. Status

The status of the tasks is in `PLAN.md`. Earlier open points of this section moved there (2026-10-16).

---

## 7. Update 2026-10-16: B4 test result & config check

### 7.1 B4 test (§3.3) – result: H-B4a practically disproved

**Setup:** temporary `B4TEST` log in `Driver::TextureUpdate` (`drivers/dx11/src/driver.cpp` ~lines 2053–2090, marked "REMOVE AFTER TESTING"). Rebuilt on 2026-10-14 23:12, installed as `Game CD/Drivers/dx11z.dll` (MD5 `7f09ac45681f2301f4d3759513874cce`, same as `drivers/dx11/build/dx11z.dll`; original release backed up as `dx11z.dll.bak`, MD5 `5863c16195ace78838675e86a30c48b0`). The `B4TEST` format strings are in the installed binary.

**Observation:** `dx11z.log` of the last run (2026-10-15, incl. a race at 3840×2160) has **not a single `B4TEST` line**, although other log lines (`setvideomode`, `Swap chain`, …) were written.

**Explanation from the code:** `Driver::About()` only reports these texture formats to the game as supported:

```cpp
m_FormatFlags[formats::ARGB1555] = 1;
m_FormatFlags[formats::RGB565]   = 1;
m_FormatFlags[formats::ARGB8888] = 1;
m_FormatFlags[formats::ARGB4444] = 1;
```

`P4` (1) and `P8` (2) are **not** offered → the game uploads no palette textures → the path `ConvertLevel` P4/P8 with `| 0xFF000000u` (§3.2) never runs. The empty log and the code finding agree.

**Conclusion:** H-B4a (forced alpha for palettes) is **not** the cause of B4.
**Caveat:** `dx11z.log` is created anew with `"w"` at every start. If no scene with bushes was driven in the logged run, the test is formally not finished – but the code finding (`About()`) holds anyway.

**New suspects for B4 (next analysis):**
1. Conversion **ARGB1555 / ARGB4444** in `formats.cpp` (1-bit or 4-bit alpha → edge texels with RGB = white and A just above the alpha reference).
2. **Texture filtering + alpha test:** bilinear filtering (or anisotropy/mip creation) mixes the RGB of transparent texels (often white) into the edge pixels; the alpha test lets these mixed texels pass → bright/white fringe. In the original D3D7 with 16-bit textures and other filtering maybe not visible. Candidate fix: premultiplied/edge padding at upload (fill the RGB of transparent texels with the neighbour colour) or check the alpha reference.
3. Texture stage ops (`m_WhiteDiffuse`, ALPHAOP/COLOROP) – still open.

👉 The temporary `B4TEST` log can be removed or `dx11z.dll.bak` restored as soon as the next test variant is built.

### 7.2 New screenshots (`doc/screenshots/b4/`, 2026-10-15)

| File | Content |
|---|---|
| `bush_wide_context.png` | bush on the right: bright/white fringe along the **upper** leaf edges; bush on the left without a problem; trees in the background with correct alpha |
| `bush_white_fringe_zoom_a.png`, `bush_white_fringe_zoom_b.png` | zoom on the white fringe |
| `boat_railing_overlap.png` | boat (coastal): (a) rope on the right also with a bright fringe (same pattern as B4); (b) inside the railing a background billboard (trees/houses) is visible that lies in front of sky/sea → possible overlap/sort problem; whether it belongs to B4 or is an own bug is still open |

→ The fringe does not only appear on vegetation but also on the rope → points to a **general** alpha edge problem in the dx11z path (see 7.1, suspects 1/2).

### 7.3 Config check (actual state `Game CD/nfs5_enhanced.ini`, 2026-10-15 19:04)

| Key | PLAN.md / §1 (T1) | **Actual** | Note |
|---|---|---|---|
| `[Detail] DrawDistanceScale` | 4.0 | **3.0** | T1 baseline no longer current |
| `[Detail] FarClipMultiplier` | 2.0 | **3.0** | far clip = 700·3·3 = 6300 (before 5600) |
| `[Widescreen] LodDistanceScale` | – | 4.0 | car LOD scaling (log: "car LOD scale 4.0") |
| `[Dx11] Antialiasing` | 4 (default, "MSAA 4×") | **1 = off** | log confirms "rendered … with 1 samples" |
| `[Dx11] Anisotropy` | – | 0 (as the game asks for) | |
| render resolution | 2560×1440 | 3840×2160 on a 2560×1440 monitor | log: "Frame 3840x2160 rendered at 3840x2160" (downsampling) |

→ For the next validation (3C.9) name the configuration used; the T1 line in §1 refers to DDS=4/FarClip=2.

### 7.4 Other corrections
- `PLAN.md` said at that time `Porsche.exe` = 249 KB (launcher stub). Installed is the **v3.5 build from the mod release** (2,129,965 bytes, MD5 `316f33a59db48a7db2a75cc4b3bd03dc`).
- The Ghidra export is now versioned (`GhidraNFSP/export/*/function_map.csv` + `GhidraNFSP/ExportNFS5FunctionMap.java`); the JSONL files (same content, ~25 MB) stay local (open point 4 done).

---

## 8. Update 2026-10-16: B4 is an original bug – new working model H-B4c

**New insight (👤 user):** the alpha fringe between two alpha textures behind each other is **also in the original game**. There it is hardly visible because of the low resolution and 16-bit output. So B4 is **not a dx11z emulation bug** (§3/§7 looked for that), but a weakness of the original rendering that dx11z makes visible at 4K. The goal is now a **fix**, no more bug hunting (PLAN.md block 3T).

### 8.1 Working model H-B4c: blending with Z write without sorting

1. The bush is drawn with alpha blending (`SRCALPHA`/`INVSRCALPHA`) **and** active Z write. The alpha test also lets half transparent edge texels pass (low or no reference).
2. The edge texels (bilinear filtering creates alpha values between 0 and 1) mix with what is in the frame buffer **at that time**. Behind the upper half of the bush that is the sky. At the same time they write depth.
3. The trees behind (also alpha) are drawn **afterwards** and fail the depth test at these edge pixels. There the sky colour stays.

**Compared with the screenshots (`doc/screenshots/b4/`):**
- The fringe in `bush_white_fringe_zoom_a.png` is pink-white, so exactly the colour of the evening sky, not pure white. ✔
- "Only the upper half": below, opaque rock (drawn earlier) lies behind the bush. The edge mixes with the rock colour and does not stand out. ✔
- The rope on the boat (`boat_railing_overlap.png`) shows the same pattern in front of the sky. ✔
- Also in the original (user) – fits, because the draw order and blend state come from the game, not from dx11z. ✔

**Making it worse:** the game only uploads ARGB1555/4444/565/8888 (§7.1). With 1-bit alpha (1555), fully transparent texels often have white/bright RGB that filtering pulls into the edge → an extra bright fringe, even without the depth problem (= suspect 2 from §7.1).

**Not yet proven:** the real blend and Z write state of the bush draw. 3T.1 (state log) measures it before the fix is built.

### 8.2 Fix options (done in PLAN.md 3T.2/3T.4)

| Variant | Effect | Cost |
|---|---|---|
| Threshold: with blend + Z write drop `a < 0.5` | depth holes at soft edges go away; edges get harder | trivial (shader) |
| **Two passes** (recommended): `a ≥ 0.5` with Z write, then `a < 0.5` without Z write | soft edges stay, no depth holes | double draws only for blend + Z write draws |
| Alpha to coverage | best edge quality | needs MSAA (currently `Antialiasing = 1`) |
| Edge padding at upload | removes the white RGB of the transparent texels | once per upload, CPU |

All variants behind INI switches; switch off = original behaviour.

### 8.3 Relation to HD textures

The texture upload (`Driver::TextureUpdate`) is the place where both edge padding and a **runtime texture replacement** (hash → HD PNG/DDS, 32-bit alpha, own mips) can start. An HD replacement by FSH repack would lose the alpha quality again with a 16-bit upload. Details and decision: PLAN.md block 3T (3T.0).

### 8.4 Measure build 3T.1 (built and installed 2026-10-16)

**State:** built, installed, **not yet run in the game**.

| What | Where |
|---|---|
| patch (against the B4TEST state) | `work/patches/dx11z/3T1-measure.patch` (base: `work/patches/dx11z/pre-3T1/`) |
| build script (MSVC BuildTools 18, x86) | `work/patches/dx11z/build_dx11z.cmd` |
| installed | `Game CD/Drivers/dx11z.dll` (MD5 `0161465bed2faef388fa49081ebea4d4`); previous B4TEST build → `dx11z.dll.b4test`, original release still `dx11z.dll.bak` |
| switch | `Game CD/nfs5_enhanced.ini` `[Dx11] Measure = 2` (backup: `nfs5_enhanced.ini.pre-3T1`) |

**What the build does** (only with `Measure ≥ 1`; with `0` original behaviour):
- `M3T draw #n …` – at the first appearance of each state combination of textured draws: texture format, blend on/off, src/dest blend, Z, Z write, Z func, alpha test on/off, func, ref, stage 0 ops. Combinations with blend + Z + Z write are marked **`SUSPECT`** (pattern H-B4c).
- `M3T talloc …` – each new combination of format × size × mip levels (answer to the F risk: does the game load alpha textures as 1555/4444 or as 8888?).
- `M3T dynamic texture …` – textures uploaded more than once.
- `M3T report …` – every 3600 frames and at every texture reset (track change): counters per state combination and format distribution.
- `Measure = 2` also tints all **SUSPECT** draws magenta. If the bush (or its upper edge) is magenta, the game draws it with blending and Z write → H-B4c confirmed.

**👤 test steps:**
1. Start the game and drive the track from `bush_wide_context.png`; stop at the bush.
2. Screenshot of the bush place and the boat place (`boat_railing_overlap.png`), both with the magenta tint.
3. Quit the game and **at once** copy `Game CD/Drivers/dx11z.log` to `work/logs/3T1-dx11z.log` (✅ done, result §8.5) (the log is overwritten at every start).
4. Then set `Measure = 0` (or copy `nfs5_enhanced.ini.pre-3T1` back).

### 8.5 Result 3T.1 (test run 2026-10-16) – H-B4c confirmed ✅

Evidence: `work/logs/3T1-dx11z.log` (race at 3840×2160, ~11,700 frames) and `doc/screenshots/b4/3t1_bush_measure_tint.png` (`Measure = 2`).

**Screenshot:** the bush and the wall of trees behind it are magenta, so both are SUSPECT draws (blend + Z write). The upper edge of the bush has an **untinted, sky coloured outline**. This is exactly the mechanism from §8.1:
1. The bush is drawn **before** the trees.
2. Its half transparent edge pixels mix with the sky and write depth.
3. The trees drawn later fail the depth test there.

The outline is sky coloured and not magenta because it is frame buffer content from *before* the bush draw. The rock (`blend 0`, draw #18) is not tinted, as expected.

**Log – draw states (extract, counters 3600–7200 frames):**

| # | Format | Blend | Z write | Alpha test | Batches | Primitives |
|---|---|---|---|---|---|---|
| 2 | ARGB1555 | SRCALPHA/INVSRCALPHA | **1** | GREATER 10 | 1,019,762 | 27.7 million |
| 4 | ARGB4444 | SRCALPHA/INVSRCALPHA | **1** | GREATER 10 | 731,383 | 9.6 million |
| 8 | ARGB8888 | SRCALPHA/INVSRCALPHA | **1** | GREATER 10 | 377,573 | 4.4 million |
| 18 | ARGB8888 | **off** | 1 | GREATER 10 | 496,159 | 10.7 million |
| 19/20 | 8888/4444 | SRCALPHA/INVSRCALPHA | 0 | GREATER 10 | 375,411 | 4.8 million |

**Findings:**
- **17 of 24 state combinations are SUSPECT.** Most of the world is drawn with blending **and** Z write, also mostly opaque surfaces.
- The alpha test is `GREATER` with reference **10/255 ≈ 0.04** (sometimes 16 or 1). So almost every edge step from 4 % coverage writes depth. With bilinear filtering every edge has a wide band of half transparent pixels with a depth entry.
- This is **original game behaviour** (the states come from the game; dx11z translates them 1:1). It fits the user's observation "also in the original".

**Log – texture formats (`talloc`, whole session):** ARGB4444 1010 · ARGB8888 426 · ARGB1555 173 · RGB565 54.
*(Corrected 2026-10-16: the first evaluation said "up to 1024² in the race" and "no mipmaps". Both were wrong because menu and race phase were not separated.)*

| Phase (log lines) | Largest texture | Mip chains |
|---|---|---|
| frontend/menu 640×480 (up to `setvideomode 48`) | ARGB8888 **512×512 and 1024×1024**, 1 level each | none |
| race 3840×2160 | **256×256** (ARGB8888, 4444, 1555, 565) | **yes**, complete down to 1×1 (e.g. 256² with 8 levels, 64² with 6) |

- **No texture above 256×256 in the race.** This matches the user's knowledge "NFS5 only supports textures up to 256×256" (`doc/knowledge.md`). Whether that is a hard engine limit or only due to the original assets, the log does not show. The frontend loads larger textures, so the driver path can handle them. → PLAN.md 2.0.
- Upload format and FSH type: see `FSH-REPACK.md` §11.3. The ARGB4444 textures mostly come from palette car textures (`7B`); track textures (`7D`) arrive as ARGB8888.
- **Dynamic textures:** 18 textures are uploaded several times, almost all RGB565 128²/256² (probably menu/video/mirror surfaces). Not relevant for B4.

**Conclusions for 3T.2:**
- A fix that draws every SUSPECT draw twice (two passes) would create ~2.1 million extra batches per 3600 frames (~600 per frame). That is possible, but not free.
- Plan: (1) **threshold** as a shader variant (no extra cost): with blend + Z write drop pixels with `a < AlphaEdgeRef`. (2) **Two passes only for textures with partial transparency**: at upload a flag "has alpha < 255" is found per texture; opaque textures stay at one pass.

### 8.6 Fix 3T.2 (built and installed 2026-10-16, not yet tested in the game)

| What | Where |
|---|---|
| patch | `work/patches/dx11z/3T2-alpha-edge-fix.patch` (chain: `pre-3T1/` → `3T1-measure.patch` → `3T2-alpha-edge-fix.patch`) |
| installed | `Game CD/Drivers/dx11z.dll` (MD5 `39f16bb8fd3030bb7afe422d53daed96`); measure build 3T.1 → `dx11z.dll.3t1` |
| switch | `[Dx11] AlphaEdgeFix = 2`, `AlphaEdgeRef = 128` (INI default in the code: `AlphaEdgeFix = 0` → original behaviour) |

**How it works:**
- **Upload:** each texture gets a flag `m_Translucent` (level 0 has texels with alpha < 255; DXT always). So RGB565, for example, is opaque.
- **Draw:** a batch is only handled when the game has set blending **and** Z write **and** the batch is partly transparent: texture 0/1 translucent **or** a vertex with diffuse alpha < 255 (fading through the vertex colour). All other draws run unchanged.
- **`AlphaEdgeFix = 1` (threshold):** pixels with `a < AlphaEdgeRef/255` are dropped. This costs nothing extra. Edges get harder, and objects faded by vertex alpha disappear earlier below the threshold.
- **`AlphaEdgeFix = 2` (two passes):** pass 1 draws `a ≥ Ref` as before with Z write. Pass 2 draws `a < Ref` with blending but **without Z write**. Soft edges stay, and trees drawn later paint over the fringe instead of failing the depth test. Cost: one extra draw per affected batch.
- The HLSL shader was checked offline with `fxc` (ps_4_0/vs_4_0); the game compiles it at runtime.

**Known limit:** pass 2 writes no depth. If a fringe lies in front of geometry that is drawn *later* and lies *behind* it, that geometry covers the fringe (the fringe "disappears" instead of shining bright). That is the usual compromise without depth sorting and does not stand out.

**👤 test 3T.3:**
1. Drive the bush scene and the boat scene each with `AlphaEdgeFix = 0`, `1` and `2` (change the INI, restart the game). Screenshots to `doc/screenshots/b4/3t3_<scene>_fix<N>.png`.
2. Look for new artefacts: fences, signs, smoke/particles, shadows, headlight cones, HUD, menus.
3. FPS impression per variant (at 3840×2160).
4. `Game CD/Drivers/dx11z.log` must show `Config AlphaEdgeFix …` with the set value. If the log starts with a shader error, copy `dx11z.dll.3t1` back at once and report.

### 8.7 Result 3T.3 (2026-10-16) – bush scene with `AlphaEdgeFix = 2` ✅

`doc/screenshots/b4/3t3_szene_fix2.png`: the bush in front of the wall of trees is **without a bright fringe**, and the trees are visible all along the leaf edges. User verdict: "Test was successful."

**Not covered:** comparison with `AlphaEdgeFix = 0/1`, boat scene (rope), search for new artefacts on other tracks, FPS comparison. These points stay open for a later run; B4 is accepted on the basis of this screenshot.

### 8.8 Result 3T.3 – variant `AlphaEdgeFix = 1` (threshold) ❌ dropped

Screenshots (2026-10-16, `doc/screenshots/b4/`):

| File | Finding (user) | Explanation |
|---|---|---|
| `3t3_szene_fix1.png` | original bug picture at the bush **still there** | pixels with `a ≥ 0.5` are still blended **and** write depth. The fringe only gets narrower, it does not go away. |
| `3t3_szene_fix1_car_reflection.png` | **reflections on the car** wrong: hard pink spots instead of a soft reflection | the reflection is a blended overlay with mostly low alpha. The threshold drops everything below 0.5, only the brightest spots remain as hard spots. |
| `3t3_szene_fix1_shore_blending.png` | **change shore → sea** wrong: hard edge instead of a gradient | the change is faded through alpha (vertex colour/texture). The threshold turns the gradient into a step. |

**Conclusion:** variant 1 does not fix B4 and damages every surface that is blended half transparent on purpose. That is the risk named in §8.6, only much larger than expected, because the game draws almost everything with blend + Z write (§8.5). **Do not use variant 1.** It only stays in the code as a compare switch. Candidate for removal at the next patch step.

**Variant 2 is in principle not affected by this:** both passes together draw all pixels with unchanged blending, only the weak part writes no depth. **Not yet checked explicitly:** car reflections and shore/sea with `AlphaEdgeFix = 2`. This is part of accepting 3T.3 (boat scene, car reflection, shore line, one screenshot each).

**Recommended setting:** `AlphaEdgeFix = 2`, `AlphaEdgeRef = 128` (current INI state).

### 8.9 B4 closed (2026-10-16) ✅

Counter check of `AlphaEdgeFix = 2` on the car reflection, the shore/sea change and the boat scene: **no problems** (user). So **B4 is fixed** and gate 3T is passed (PLAN.md).

- **Valid configuration:** `[Dx11] AlphaEdgeFix = 2`, `AlphaEdgeRef = 128`, dx11z build with the patch chain `pre-3T1` → `3T1-measure.patch` → `3T2-alpha-edge-fix.patch` (MD5 `39f16bb8fd3030bb7afe422d53daed96`).
- **Clean up at the next patch step:** remove variant 1 (§8.8). Keep the measure code (`Measure`) as a diagnosis; it has no effect at `Measure = 0`.
- **3T.4 (edge padding)** is put back, because no rest of the fringe is visible. Pick it up again if HD textures (phase 2) show bright edges.

---

## 9. B7–B9: more display bugs (reported 2026-10-16)

The user guesses: also in the original, hardly visible because of the low resolution. Evidence: `doc/screenshots/b7-b9/`.

### 9.1 B7 – thin line at the top edge of bush billboards

**Symptom** (`b7_bush_top_edge.png`): the bush is made of two equal planes, turned by 90°. At the **top edge of both planes** a thin dark/green line is visible.

**Hypothesis H-B7 (texture wrapping):** the game sets the texture addressing to `WRAP` (tiling). Bilinear filtering at the top edge (v ≈ 0) then mixes in the **bottom** texel row. If the bush is opaque green at the bottom, an opaque green line appears at the top, although the top row of the texture is transparent. This is a known weakness of billboards with wrap addressing and fits the pattern "only at the top, the same on both planes".

**Counter hypothesis:** the texture itself has opaque pixels in the top row (asset error).

**Texture finding (2026-10-16, `work/hd/edge_scan.py` on coastal):** object `0110` "shrb" (shrub, 256², type `7D`):
- The top row is almost transparent (alpha max. 51 ≈ 0.2). That is still above the alpha reference of the game (≈ 0.04), so the alpha test lets it pass.
- The **bottom** row has exactly **two opaque runs** (columns 62–79 and 185–195).
- With wrap addressing these two runs are mixed into the top edge. Two short, thin lines per plane appear. This fits `b7_bush_top_edge.png` and supports H-B7 strongly.
- In the smaller mip levels the coverage of the top row rises a bit (64²: 2 % … 4²: 50 %), so the effect rather gets stronger from far away.

**Test:** switch `[Dx11] ClampUnitUv = 1`. For draws whose texture coordinates lie fully in 0…1, it switches to `CLAMP`. For such draws the result inside is the same, only the edges no longer mix in the opposite side. Tiled surfaces (coordinates above 1) stay at `WRAP`. If the line goes away → H-B7 confirmed and the switch is the fix. If it stays → asset error; then correct the edge rows (set the top and bottom row of `0110` to alpha 0 or create the mips again).

**Test state:** runs 1 and 2 (2026-10-16) ran **without** the test switches. The INI had its own heading `[Test]`, but dx11z only reads the switches from `[Dx11]`. So `AlphaEdgeFix` (B4 fringe visible again) and `Measure` were off as well. Corrected; runs 2 and 3 must be repeated.

### 9.2 B8 – back of window shutters invisible

**Symptom** (`b8_shutter_back_missing_a.png`, `…_b.png`): opened window shutters are only visible from the front. From behind you see through them.

**Cause (very likely):** the shutters are one-sided faces, and the game draws with backface culling. Back faces are dropped. That is original behaviour.

**Test:** switch `[Dx11] ForceTwoSided = 1` draws all faces on both sides. The lighting is in the vertex colours (pre-transformed vertices), so the back looks like the front.

**Risks of forcing it for everything:**
- Inner sides of closed bodies are drawn as well. That is mostly invisible, but costs fill rate.
- Faces meant to be visible from one side only, e.g. windows from the cockpit view or inner sides of the body, can suddenly block the view.
- If the engine already sorts out back faces **before** handing them to dx11z, the switch has no effect there. Then the bug stays, and the cause is in `gimme.dll`.

**Rating:** "force for everything" is only worth it if the test shows no such side effects. Otherwise the selection must be more targeted (e.g. only track geometry, not cars).

### 9.3 B9 – broken glass only visible from outside

**Symptom** (`b9_broken_glass_outside.png`, `b9_cockpit_view.webp`, `b9_rear_inside.png`): the texture for shattered glass is visible from outside, not from inside.

**Cause:** as B8. The window is a one-sided face, from inside it is the back. In the original this makes sense: the texture is opaque, and an opaque window from inside would block the view.

**With `ForceTwoSided = 1`** the glass becomes visible from inside, but **opaque**. From the cockpit view the windscreen could then block the view (also the intact window, if it has an opaque texture). Watch exactly that in the test.

**Half transparency:** possible, but it is an asset change in the car texture (`.crp` → `.fsh`, tool `NFSPUTexture.exe`, untested). Note: for car textures, alpha is a material mask (`knowledge.md` §1). An arbitrary value in between like 50 % is not intended there and can be read as a wrong material. Whether and how the engine draws glass half transparent must be measured first (measure log: blend state of the glass draw). → Belongs to the car textures in phase 2, not to the switch test.


### 9.4 Result of the test run `ClampUnitUv = 1` + `ForceTwoSided = 1` (2026-10-16)

Configuration according to the log: `AlphaEdgeFix 2`, `ClampUnitUv 1`, `ForceTwoSided 1`, `Measure 1` (`work/logs/3C11-twosided-clamp-*.log`).

| Bug | Result | Evidence |
|---|---|---|
| B4 | still fixed (user) | – |
| B7 | **not fixed** with `ClampUnitUv = 1`. User observation: only visible when looking **up** at the bush (against the sky); not from above, because the lower part of the texture is in the ground | `b7_bush_top_edge_clamp1.png` |
| B8 | window shutters are visible from behind | `b8_shutters_twosided_a.png`, `…_b.png` |
| B9 | **not fixed**, car windows still invisible from inside | `b9_glass_inside_twosided.png`, `b9_glass_outside_twosided.webp` |
| **B11 (new)** | signs whose back is already modelled as an own face flicker. Front and back lie in the same plane and fight for the depth (Z fighting) | `b11_sign_zfight_twosided.webp` |

**Result `ForceTwoSided = 2` (2026-10-16, `work/logs/3C12-twosided2-*.log`):** the signs no longer flicker (B11 ✅), the window shutters are correct from behind (B8 ✅).

**Rest effect:** on the back of the test sign `0043` a purple fringe is visible at the edge top left (`b11_sign_back_twosided2_rim.png`). Cause: the back face pass also drew the weak edge part of the mirrored front (two passes from `AlphaEdgeFix`). This part writes no depth, so the real back does not cover it. It appears purple because the magenta stripe of the test texture runs over the edge there. With normal textures it would be a red fringe. It gets stronger because the 512 front and the 256 back filter their edge a bit differently.

**Fix 3C.14** (`work/patches/dx11z/3C14-backface-solid-only.patch`, build MD5 `790ac900231c13d648a71e5e41c8f5cd`): for partly transparent textures the back face pass now only draws the opaque part (alpha ≥ `AlphaEdgeRef`). This part lies exactly behind the opaque real back and loses the depth test there.

**B7 – state:** still open whether `ClampUnitUv` applies to the bush at all. It only does when **all** texture coordinates of the batch lie in 0…1. Check: build 3C.13 with `Measure = 3` tints every draw green where clamp is active. If the bush is green and the line is still there, H-B7 (wrap) is disproved. Other candidates:
- content of the top texel row: in `0110` a branch reaches up to the edge (columns 83–92, alpha up to 206 in the second row).
- another object (wire, edge of a neighbour face) that only stands out against the sky.

**Result `Measure = 3` (2026-10-16, `b7_bush_measure3_not_green.png`, `work/logs/3C13-greentint-*.log`):** the bush is **not** green, the lines are still there. So `ClampUnitUv` does not apply to the bush at all, because its texture coordinates are not in 0…1. So H-B7 is still **untested**, not disproved. Large surfaces like sea and sky are green.

**Next step – build 3C.15** (`work/patches/dx11z/3C15-uv-range-log.patch`): the measure log writes the span of the texture coordinates for each partly transparent texture from 128 px (`M3T   uv tex <hash> … u … v …`). `work/hd/texture_hash.py` maps the hash to an object, e.g. `0110` shrb = `CE33539A`. The span tells the right fix:
- the coordinates lie in a shifted unit range (e.g. v in 1…2) → clamp after shifting by whole numbers.
- the texture is tiled on purpose → asset fix of the edge rows.

**Result of the coordinate log (normal run 3C.16, 2026-10-16, `work/logs/normalbetrieb-3C16-dx11z.log`):** the shrub texture `CE33539A` (= `0110` shrb) is drawn with **u 0.000…0.490 and v 0.000…1.250** (165 000 batches, 0 clamped).
- v goes up to 1.25. So the bottom quarter of the face (in the ground) repeats the upper part of the texture. That is why the addressing is wrap, and `ClampUnitUv = 1` could never apply.
- The face only uses the **left half** of the texture (u ≤ 0.49). In the bottom texel row there is exactly **one** opaque run there (columns 61–83).
- At the top edge (v = 0) the wrap mixes in this bottom row. A short line per face appears, so two lines on the crossed bush, a bit left of the centre.
- **H-B7 confirmed.**

**Fix 3C.17 `ClampUnitUv = 2` (edge guard)** (`work/patches/dx11z/3C17-edge-guard.patch`, build MD5 `9d4271ee4e4a6600c679d5ae474783da`):
- Only for partly transparent textures and only at the sides where the coordinates of a batch end **exactly** at the texture edge (0 or 1, ±0.002): there the shader reads at most up to the centre of the edge texel.
- The distance depends on the mip level: half a texel, at least half the pixel width in texture coordinates.
- Other sides (for the shrub v up to 1.25) and all tiled surfaces stay unchanged.
- Expected for the shrub: guard at u = 0 and v = 0, no more line at the top edge.

**Result 3C.17 (2026-10-16, `b7_bush_edgeguard_3c17.png`, `work/logs/3C17-edgeguard-dx11z.log`):** line **still there**, although the guard should apply to `CE33539A` (u and v start at exactly 0.000).

Side finding from the coordinate log: most track billboards (ARGB1555, another track) lie at 0.002…0.998. So there the game already sets a half texel distance itself. The shrub lacks this distance (0.000).

Open explanations:
- (a) the anisotropic filtering (`Anisotropy = 16`) reaches beyond the edge at the slanted view from below.
- (b) the line does not come from the wrap at all.

**Diagnosis 3C.18** (`work/patches/dx11z/3C18-hard-clamp-diag.patch`, build MD5 `c2d9b8282e68712a2368a62e5f7b8393`): `ClampUnitUv = 3` hard clamps every partly transparent texture (test only), `Measure = 3` tints these draws green.
- Test 1: `ClampUnitUv = 3`, `Measure = 3`. Bush green and line gone → wrap confirmed, then test 2. Bush green and line there → (b).
- Test 2: `ClampUnitUv = 2`, `Measure = 1`, `Anisotropy = 0`. Line gone → the cause is (a).

**Result test 1 ✅ (2026-10-16, `b7_test1_hardclamp_a/b.png`):** bush green, **line gone** → wrap is the cause of B7 (H-B7 finally confirmed). The vertical bars are the expected side effect of the hard clamp on surfaces with u > 1 (stretched edge column); so this mode is only good for diagnosis.

**Result test 2 (2026-10-16, `b7_test2_aniso0.png`):** with `Anisotropy = 0` the line is still there. So anisotropy is not the cause.

**Cause found – `shrb` is a texture atlas** (`b7_shrb_atlas_preview.png`):
- On the left **four bushes lie above each other** (64 px each), on the right **two trees** (128 px each).
- Each bush only uses its own part. The top bush is addressed with **v 1.00…1.24**, so one repeat higher (hence the maximum 1.24 in the coordinate log).
- At its top edge (v = 1.0) the wrap mixes in the **bottom atlas row**, the stem foot of the yellow bush at the very bottom (columns 61–83). Those are the lines.
- The same can happen at every inner cell border: the top edge of a bush reads the foot of the bush above.
- The edge guard (3C.17) only checks 0/1 over the whole batch and reaches neither v = 1.0 nor the inner borders.
- The hard clamp (test 1) did remove the line, but stretched the bush with v > 1 into the vertical bars.

**Fix (asset, 2026-10-16):** `work/hd/atlas_gutter.py coastal-b7 110 0:128:4 128:256:2`
- Sets the **bottom row of each atlas cell** to alpha 0 in all mip levels, 764 texels in total.
- This row is the foot in the ground and invisible. Then there is nothing left that can be mixed in.
- Repack with `fshtool` ok, round trip identical.
- Installed as `Game CD/GameData/Track/coastal.fsh` (MD5 `ad633612da2faab2cf68d9ed5c882fa3`, still contains the 512 test sign). Previous state: `coastal.fsh.512test`.
- `ClampUnitUv` is set to 0 for the test.

**Result ✅ (2026-10-16, `b7_fixed_atlas_gutter.png`):** the line is gone, and nothing visible is missing on the bush. **B7 fixed** (for coastal `shrb`; other tracks with similar atlases follow with the HD pipeline).

**Conclusion for phase 2:** atlases with wrap addressing need **transparent gaps at the cell borders** (and at the atlas edge). This belongs into the HD pipeline (2.2) as a fixed step. The dx11z modes `ClampUnitUv` 1–3 have no effect for B7 or are diagnosis only and can go at the next clean-up.

**B9 – conclusion:** if the back faces do not appear even with culling switched off in dx11z, the engine does not hand over these triangles at all. It probably drops back faces of cars itself, in software in `gimme.dll`. A fix is then only possible in the engine (3C.2 area) and not through dx11z. The track geometry (window shutters), however, is handed over unfiltered.

**B11 – fix `ForceTwoSided = 2`** (build 3C.12, `work/patches/dx11z/3C12-backface-pass.patch`):
- Instead of switching culling off, dx11z draws every triangle batch normally and then **a second time with only the back faces that would be dropped otherwise**.
- This second pass is moved back in depth by a tiny amount (`DepthBias 64` ≈ 4·10⁻⁶ plus `SlopeScaledDepthBias 1.0`).
- If an object already has its own back in the same plane, that always wins. If it is missing, the mirrored back appears.
- That is the wanted effect "only for objects where it was not active before". No per object detection is needed for it.
- Cost: double draws for triangles with culling.
- Limit: if the own back does not lie exactly in the same plane but further away than the offset, both can overlap. Then raise the offset.


### 9.5 B12 – coloured edge around the back of signs (2026-10-16)

**Symptom** (`b12_sign_back_rim_a.png`, `b12_sign_back_rim_b.webp`): on the back of round and triangular signs a red edge is visible, on the 512 test sign a purple edge. The front is correct (`b12_sign_front.png`).

**Cause:**
- `ForceTwoSided` draws the front mirrored and moved back a tiny bit behind the real back.
- The back texture is cut out a bit **smaller** than the front (an inaccuracy in the asset).
- So at the edge there is no real back that could cover it, and the edge of the front becomes visible. 3C.14 (opaque part only) is not enough for this.
- Without `ForceTwoSided` this does not happen, because the game does not draw the front from behind.

**Fix 3C.20** (build MD5 `7e1a536614358cf0089bf8953d7b6331`, part of the full patch): the back face pass now only runs for **opaque** textures (without an alpha cut-out), e.g. window shutters. Cut-out objects (signs, fences, vegetation) no longer get an added back. Limit: one-sided, cut-out faces without their own back stay invisible from behind as in the original.

**Check start ✅ (2026-10-16):** sign backs without an edge, window shutters still visible, bush ok. **B12 fixed.**

---

## 10. B10 – profile sometimes missing in the profile selection

**Symptom:** at game start the profile "Sam" is missing in the profile selection. At a later start it is back.

| Session (2026-10-16) | dx11z switches | Profile visible? |
|---|---|---|
| ~11:26 | build 3T.2, `AlphaEdgeFix = 2`, `Measure = 1`, `RaceColorDepth = 32` | ❌ |
| runs 1–3 (11:34–11:48) | all switches without effect = 0 (`[Test]` heading), `Measure` off | ✅ |
| ~11:55 | `AlphaEdgeFix = 2`, `Measure = 1`, `ClampUnitUv = 1`, `ForceTwoSided = 1` | ❌ |
| ~12:15 | `AlphaEdgeFix = 2`, `Measure = 1`, `ClampUnitUv = 1`, `ForceTwoSided = 2` | ❌ |
| ~12:29 | `AlphaEdgeFix = 2`, `Measure = 3`, `ClampUnitUv = 1`, `ForceTwoSided = 2` | ❌ |
| ~12:50 start 1 | all switches 0 (log confirms), build 3C.15 | ❓ not recorded (misunderstanding: "bug is there" meant B7) |
| ~13:00 start A | original `dx11z.dll` from the release | ✅ (`work/logs/B10-startA-*`) |
| start 1b | build 3C.15, all switches 0 | ✅ (`work/logs/B10-start1b-*`) |
| start 2 | only `Measure = 1` | ✅ (`work/logs/B10-start2-*`) |
| start 3 | only `AlphaEdgeFix = 2` | ❌ (`work/logs/B10-start3-*`) – list empty, but moving the mouse over it plays the selection sound; with a second profile you can switch in the "empty" list |

**Findings:**
- The save files are intact every time. `2Sam.sav` is still written by the game, `player.lst` = `2Sam`, `pic16.fsh` unchanged.
- Neither dx11z nor the rest of the mod touch `SaveData`. The dx11z switches only act on drawing.
- The mod log shows already **6 s after the start**, so before or in the profile selection: `'gimme.dll' shape palette count … is not valid, palette ignored`. That is the known original bug in the picture parser of `gimme.dll` (`BUGS.md` §3.4). It reads an **uninitialised value from the heap**, and the mod drops it. What is there depends on the memory layout of the session, so also on how much memory our builds and switches use.

**Hypotheses:**
- **H-B10a:** an original bug that depends on the memory content by chance, e.g. the named parser for the profile picture. The mod and our changes would then only be involved indirectly, through a different memory layout.
- **H-B10b:** one of the dx11z switches (most likely `Measure` or `AlphaEdgeFix`) makes the profile entry in the list invisible. The entry would then exist but not be drawn.

**Cause found (2026-10-16): `AlphaEdgeFix = 2`** (start 3). The profile list is loaded and can be used, it is just **not drawn**. So H-B10b is confirmed.

**Mechanism (very likely):** the menu masks the list through the depth. It first draws a fully transparent face **without alpha test**, but with Z write, and then the entries with a depth test against it. The edge fix treated this face as "partly transparent": pass 1 dropped it, pass 2 drew it without depth. The mask was missing, so the entries fail the depth test. In the measure log 3T.1 there are exactly two blend + Z write states **without** alpha test (#10, #14), both only in the menu. The world (B4), however, is always drawn with alpha test.

**Fix 3C.16** (`work/patches/dx11z/3C16-edgefix-alphatest-only.patch`, build MD5 `130986f21fe5afc3cc264e10565ab356`): edge split and back face edge drop only with **active alpha test**. **Counter test ✅ (2026-10-16, `work/logs/B10-3C16-gegenprobe-*`):** with `AlphaEdgeFix = 2` the profile list is visible, and the bush fringe (B4) stays fixed. **B10 fixed.**

**Side finding B7:** the lines on the bush are also there with **all switches at 0** (start 1) and with the **original `dx11z.dll`** (start A, `b7_bush_original_dx11z.png`). So B7 is not a bug of our dx11z changes.

**Narrowing down (👤):** at each start note whether the profile is visible, and then save `Game CD/nfs5_enhanced.log` + `Drivers/dx11z.log`.
1. All four switches at 0, start twice.
2. Only `Measure = 1`.
3. Only `AlphaEdgeFix = 2`.

Extra question for H-B10b: when the profile is missing, is the list shorter (entry missing), or is there an empty line that can be selected?

---

## 11. B14 – smeared texture on a single balcony (reported 2026-10-16)

**Symptom** (`doc/screenshots/b14_balcony_left_smear.png`): on a wooden balcony the left part is shown with a horizontally smeared, striped texture. Five balconies of the same kind nearby are correct. The bug happens at every view distance.

**Classification:** the pattern fits texture coordinates that almost collapse in one direction on this face. Then a single texel column is stretched over the whole face. Because only one instance is affected, a mapping error in the track geometry is likely (original asset).

**Counter test:** look at the same place with `ForceTwoSided = 0`. If the bug stays, it is the original asset. If it goes away, it is a back face added by dx11z: then find this face through the texture hash in the measure log and check the back face pass for it.

**Result of the counter test (2026-10-16):** the bug also happens with `ForceTwoSided = 0` → **original asset** (mapping error of the track). Rated not urgent by the user, put back.

**Way to fix for an original asset:** the texture coordinates are in the track geometry, not in the texture. An HD texture set does not fix it. It would be a change in the track format, which is not documented yet, so low priority.

## 12. B15 – inexact reflection in the water (reported 2026-10-16)

**Symptom** (`doc/screenshots/b15_water_reflection_boat.png`, taken with a new skybox texture): under the red fishing boat lies a mirrored copy. It is flipped the right way (cabin at the bottom, mast as a thin line downwards), but grey and almost without texture, more a shadow than a reflection.

**Working model (user's guess, fits the picture):** the engine has no real reflection (no render to texture). It draws objects on the water a second time, mirrored at the water height, and lays the half transparent water surface over it.

**Possible causes of the grey:**
1. **Normals not mirrored:** the copy is lit as if it pointed down and gets dark → original bug.
2. **Intended tint:** material/fog of the copy dark on purpose, plus the water covers strongly → original design.
3. **Side effect of the mods:** mirroring turns the winding order. `ForceTwoSided` or the light emulation in dx11z could interfere.

**Narrowing down (👤, open):**

| Test | Setting | Meaning |
|---|---|---|
| T1 | `ForceTwoSided = 0`, `AlphaEdgeFix = 0` | if the picture changes, it is our fixes (cause 3) |
| T2 | original `dx11z.dll` + `nfs5_enhanced.asi.bak` | grey there as well → not our builds |
| T3 | original renderer without the mod or an old screenshot | bug original → cause 1 or 2 |

**If original:** search the mirror path in Ghidra (matrix with scale (1, −1, 1), change of the cull mode) and check whether normals and light are mirrored as well. Possible fix: an option that lights the copy correctly and tunes the opacity of the water.

**Static search (2026-10-18):** dx11z has no water or mirror code. `porsche.exe`/`gimme.dll` have no strings "reflect"/"mirror". "water" only appears as a layer mode of the sky configuration (`FUN_0045fb80` (Sky_ParseTxt): `basicwater` `0x202`, `multinormalwater` `0x204` … flag `0x200`), that is the reflection of the sky. The only candidate "−1.0 + cull mode" (`FUN_0043cdd0` (Car_DrawLampGlow)) is a light billboard. New hypothesis **H-B15a:** the copy is ready-made, dark geometry in the track asset (own texture), not a mirror pass of the engine. T1 skipped at the user's request.

**Measure run M-B15 (dx11z, in the full patch):** the snapshot with the Scroll Lock key (`Measure = 1`) now also writes per texture the cull mode of the game (own group per mode), the share of faces in clockwise order (`cw %`) and the screen rectangle (`rect x0,y0-x1,y1`). Of the 40 largest groups the texture is saved as `m3t_<hash>_<w>x<h>.bmp` next to `dx11z.log` (at most 64 per session).

**Evaluation:** compare the group with the rectangle of the boat and the group right below it.

| Finding | Meaning |
|---|---|
| same hash, but another cull mode or reversed `cw %` | the engine draws the boat again mirrored (cause 1/2) → search the mirror path through the callers (`M3T caller`) |
| own hash, dark/grey texture in the BMP | H-B15a: the copy is in the asset → fix through a texture replacement for this hash (dx11z) or the track format |
| no group under the boat | the copy belongs to the water itself (water texture with the boat painted in) |

**Result M-B15 (2026-10-18, snapshot #1, `doc/screenshots/b15/`):** H-B15a confirmed, the reflection is an **original asset**.

| Group | Texture | Rectangle (800×600) | Vertex colour | Cull |
|---|---|---|---|---|
| boat | `BF250B72` 128×128 ARGB8888 (hull, cabin, portholes) | 394,244–450,301 | 128,6 95,3 107,3 | 1 |
| reflection | `41C66523` **64×64**, own, ready-made picture of the boat (windows, red hull, portholes), alpha as a soft gradient | 394,300–450,357, right below | **66,0 59,0 82,0** | 2 |
| rock reflection (same idea) | `92CDBBAB` 64×64, green rock colour with alpha gradient | 262,289–523,350 | 74,5 63,2 81,4 | 2 |

- The copy is own geometry with an own texture. The engine mirrors nothing, and no pass with reversed cull lies in the water area. The groups with cull 3 all lie at 294–504 × 0–73, that is the rear view mirror.
- Callers: both go through the render queue `FUN_00466660 (R_RenderQueueFlush)` (from `FUN_00467290` (R_FlushQueue) < `FUN_00468ae0` (R_DrawScene)). The reflection comes from the **first list** (`this+4`, through `FUN_004668d0` (R_QueueEntryDraw), return `0x466699`), the boat from the third (`this+0xC`, return `0x46672E`). So the reflections are drawn before the rest of the scenery.
- Why it looks grey: the texture is a quarter the size of the boat's and stretched to ~56×57 px, the vertex colour is about half as bright and bluish, and the alpha gradient fades it out on top. That is original design for 640×480. So B15 is not a mod bug, a fix is an improvement of the original.

**Ways to fix:**

| Way | Content | Rating |
|---|---|---|
| A | HD mirror texture: create `41C66523` (and per track the other mirror textures) again from the boat texture (mirrored, higher resolution, original alpha gradient scaled up), by FSH repack (way F, `FSH-REPACK.md` §10) | sharpest reflection; part of phase 2, manual work per object, the `.fsh` of the track must be found |
| B | dx11z: raise the vertex colour of the mirror draws (hash list or detection through the first queue list via `lfsp.asi`) | works at once and on all tracks; stays blurry |
| C | A + B | best result, largest effort |

**👤 decision (2026-10-18):** way **E**: leave out the ready-made reflections, draw the original objects again mirrored at the water plane and lay a water colour filter over them (the user's proposal). A/B keep the shading errors of the asset.

**Measure run M-B15b (2026-10-18, lfsp v7f + dx11z `62522553…`, `work/logs/b15_queue_dx11z.log`):** `lfsp` tells dx11z through `LfspQueueList` which list of the queue `FUN_00466660` (R_RenderQueueFlush) is being drawn (marks at `0x46666D`, `0x4666B6`, `0x466703`, `0x466744`, reset after `0x467293`). The snapshot also groups by list.

| List | Filled by (`FUN_00450de0` (RDrawArticleBundle::QueueChunk)) | Content at the boat place |
|---|---|---|
| 0 | outside the queue | sky, rear view mirror frame, HUD |
| 1 | flag `0x20000` (`FUN_004668f0` (R_QueueOpaque)) | **opaque track** (road, rock, ground: `47A9E41D`, `E32211E0`, `DE8EA703`, `F7697B03` …) **and** the reflections `41C66523` (boat) and `92CDBBAB` (rock). In list 1 only these two are half transparent |
| 2 | flag `0x100000` | empty at this place |
| 3 | `0x10000`/`0x40000` | everything half transparent: **water `28A6F8AA`** (64×64, even alpha), shore change `63B3CF44` (alpha gradient), boat `BF250B72`, cars, buildings, shadow `66252345` |

- List 1 must not be dropped as a whole (objection of the B21 session confirmed). The reflections are recognised by **list 1 + alpha blending**. The vertex colour is strikingly fixed (66 59 82 and 74 63 82).
- `51347DAA` (rock, opaque, list 1) has the same vertex colour 66 59 82 and is probably also mirror geometry without alpha. Open.
- The water surface is drawn in list 3 after the opaque track. The boat is also in list 3 and can come before or after the water.
- **Side effect 👤 (2026-10-18):** "list 1 + alpha blending" is not enough as a marker. At other places the tree strips on rock ridges also lie half transparent in list 1 and were dropped with `RemoveBakedReflections = 1` (rock edge without trees). Fix: only the textures from `[Water] BakedTextures` are removed now (default `41C66523,92CDBBAB`). Other mirror textures of other tracks must be added through the measure log.

## 13. B16 – Boxster: net in the roll bar only visible from the front (reported 2026-10-16)

**Symptom:** from the front the red bar is filled with a checked net (`b16_boxster_rollbar_front.png`). From behind the bar is black and the net is missing, you see through it to the seat (`b16_boxster_rollbar_back.png`). Also happens in the original game; `ForceTwoSided = 1` does not fix it.

**Classification:**
- The net is a one-sided face with an alpha cut-out. `ForceTwoSided` doubles only **opaque** textures on purpose (because of B11/B12, §9.4/§9.5), so the net is skipped.
- The black back of the bar is own, simplified geometry. The net was not rebuilt there → model error in the original.

**Measure run `Measure = 2` (2026-10-16, `work/logs/b16-measure2/`):**
- The installed measure build (state of the light measurements) only writes hashes for light passes and for half transparent textures from 128 px (`uv tex`). It does not give a mapping draw ↔ texture for the net.
- Car textures appear as **256×256 ARGB4444** (candidates in the log among others `1D94F06A`, `15F0BCDC`, `A5ED93E8`, `02742C36`, `44850823`, `A3DDE0F0`). These are whole car texture pages; the net is only a part of one.
- `boxsterD.fsh`/`boxsterL.fsh` only hold dirt/damage or light pieces (palette `7B`, at positions on two 256 pages). The paint/interior textures with the net are in `boxster.crp`.

**Result for the fix:** a hash list for `ForceTwoSided` would make the **whole texture page** of the Boxster two-sided, not only the net. On closed bodies that is mostly invisible (back faces lie behind front faces), but it risks B11/B12 on faces that lie on each other.

**Ways:**

| Way | Content | Rating |
|---|---|---|
| A | dx11z: hash list `ForceTwoSidedHashes`, also for cut-out textures | simple; works on the whole texture page, a test run must rule out B11/B12 on the Boxster |
| A' | as A, plus only inside a UV rectangle (the net in the page) | targeted; needs the position of the net in the page |
| B | model: duplicate the net face reversed in `boxster.crp` | cleanest solution, but a change in the `.crp` format (`FENSTER-VERDECK.md`, parts `Atri`) |

**Next step:** find the texture page of the net, either with a measure build that dumps the textures of the car draws when F11 is pressed, or by unpacking the textures from `boxster.crp` (CRPInspector/`NFSPUTexture.exe` in the editing kit). Because the measure build is made in the same source tree as the light work of the other session, agree on it first.

## 14. B17 – headlight does not reach every geometry (reported 2026-10-17)

**Symptom** (`doc/screenshots/b17_headlight_cliff_partial.webp`): the car drives towards a rock wall. The right wall face is lit by the headlight (yellow-green), the left one right next to it is not (grey-violet). A hard vertical edge runs between the two faces.

**State:** only recorded, not yet examined at the user's request. Relation: headlight feature of the light work (`Headlights`/`HeadlightsDay` in `[Dx11]`, `doc/LICHT.md`).

## 15. B18 – damage display: gradient breaks into lines (reported 2026-10-17)

**Symptom** (`doc/screenshots/b18_hud_damage_gradient_lines.png`): in the HUD element "damage" there is a gradient from green to red between "0%" and "100%". It should be a filled area, but appears as several thin parallel lines with gaps between them.

**Finding (2026-10-23):**
- The gradient is no texture: `GameData/DashHud/car.fsh` only holds the parts of the car (`C1`–`C6`, `CarN`), `FEData/Art/hud.fsh` and `hud.psh` (PlayStation pictures) have no bar. So it is drawn as line primitives (`THRASH_drawline`/`drawlinestrip`, pointers `0x6BD950`/`0x6BD93C`).
- Lines in dx11z (`D3D11_PRIMITIVE_TOPOLOGY_LINELIST`) are always exactly 1 pixel thick, as in the original. But the game spaces the lines with the resolution (base 640×480). According to `dx11z.log` the race runs at 2560×1440 with factor 1 without supersampling, so with 3 pixels spacing: one line, two pixels gap. The same applies to menus with 640×480 rendered at 1920×1440.

**Fix (dx11z, `Driver::WidenLines` in `Flush`):** each line is drawn as a quad, `max(1, height/480)` game pixels wide across the main direction (at 1440: 3 pixels). The triangles are wound to match the cull mode of the game. Only active when the height is above 480 or supersampling runs. No switch (renderer fix). Installed `Game CD/Drivers/dx11z.dll` (MD5 `325d91a2fbdbbcac4aa2c1f21e8bb6bd`), before `dx11z.dll.pre-b18`.

**Result 👤 (2026-10-23):** the bar is a filled area ✅.

**To watch:** possible side effect: other lines (if the game uses some, e.g. on the map) get thicker as well. With a non-integer factor (1080 → 2.25) neighbouring lines overlap a bit; with a half transparent gradient thin brighter stripes could remain.

## 16. B19 – cracks in the track from far away (reported 2026-10-17)

**Symptom** (`doc/screenshots/b19/`): at middle distance small bright dots in the sky colour along the edge road/grass strip (`b19_gap_far_marked.webp`); at another place a large triangle of ground is missing (`b19_triangle_missing.png`). Driving closer, the cracks get smaller (`b19_gap_near.png`) and then go away completely. Happens with `DrawDistanceScale = 1.0` and `FarClipMultiplier = 1.0`.

**Finding:**
- Sky colour instead of ground colour → a real gap between faces, no Z fighting. The shader in dx11z changes no positions (only colours), so the driver is ruled out.
- Depends on the distance → change of the detail level. `FUN_00450de0 (RDrawArticleBundle::QueueChunk)` (track section into the draw queue): head `FUN_0043c7d0 (R_GetLodEntry)(this, 4, -1)`, number of levels at `+0x0C`, level entries of 12 bytes from `+0x64`, range as `ushort` at entry `+0x0A`. The loop `0x450E2D–0x450E7B` takes the **first level with range² > distance**; if the section lies beyond the last level, it is not drawn. With `DAT_006197e5` set (probably low track detail) the search starts at level 1.
- The coarser levels obviously do not close tightly against the neighbours (original bug, hardly visible at 640×480).

**Fix (LFSP v6f, `lfsp.ini [World] TrackDetail = 1`):** byte patch at `0x450E86`: `LEA EAX,[ESI+ESI*2]; LEA EDX,[EDI+EAX*4+0x64]` → `LEA EDX,[EDI+0x64]; NOP×4`. The range loop stays (sections beyond the last range are still dropped), but level 0 is always drawn. Log: `Patch Strecke feinste Detailstufe @00450E86 installiert` (now in English).

**Result 👤 (2026-10-17):** the small cracks are gone with `TrackDetail = 1` ✅. The large missing triangle (ground with trees, sky behind) stays (`b19_triangle_after_fix.png`) → own cause, not the detail level. 👤: the triangle happens at DDS = 1, also before `TrackDetail = 1`; a few metres closer it is gone (test A, `b19_triangle_missing.png`).

**Hypothesis H-B19b:** the section lies beyond the range of its last detail level and is dropped in `FUN_00450de0` (RDrawArticleBundle::QueueChunk) (loop end `0x450E7D` → `return`), while the neighbours with a larger range are still drawn. Possibly related to B2.

**Test LFSP v6g, `TrackDetail = 2`:** also `0x450E7D` `POP EDI; POP ESI` → `JMP 0x450E86`, i.e. selected sections are drawn regardless of their range (only together with the patch from level 1). Triangle gone → H-B19b confirmed. If it stays → cause in the chunk selection `0x47F550` (B13 hook `WorldCullVolume`) or before.

**Result v6g/v6h `TrackDetail = 2` (👤 2026-10-17, DDS = 1):** the triangle is gone (`b19_triangle_fixed_td2.png`) → **H-B19b confirmed**. Side effects:
- Above the row of trees, trees of later track parts appear (intended: now visible what the chunk selection gives; 👤 not a bug).
- At the coast a part (rock island) is drawn far away, with track missing in front of it (`b19_coast_edge_td2.webp`). Reading: without the range per section only the chunk selection `0x47F550` decides the edge. It takes whole chunks whose area touches the view wedge (radius = view distance `0x6197CC`, `FUN_0044f1a0` (R_SetDrawDistance)); a large chunk reaches in and is drawn completely, a closer one lying outside is not. So the edge is jagged instead of round.
- Possible refinement (level 3, not built): cut sections not by their own range but uniformly by the view distance `0x6197CC` (round edge, scales with DDS). First check in the log whether the distance (`param_2`, squared) and `0x6197CC` have the same unit.

**Result DDS = 3 (👤 2026-10-17, `b19_coast_dds3.png`):** the part at the coast does not appear too early; the build-up looks as in the original, only further away. So level 3 is not needed for now. At DDS = 4 the behaviour changes a bit → belongs to B2 (`§2`, fixed engine tables), not to B19.

**State after the DDS 3 test:** default `TrackDetail = 2` (code and INI template, commit `a262335`).

**Setback (👤 2026-10-17, `b20_floating_section.webp`):** with `TrackDetail = 2` a far away section (hedge/ground) floats freely in front of the mountain panorama on an Alps/Normandy track. Reading: the range per section is **intentionally** short there, so that far parts that the chunk selection also gives do not appear in front of the background. Level 2 removes that → not suitable as the default.

**Level "range × factor" (LFSP v6j, `TrackDetail = 1`, `TrackRange = 1.5`):** the limit per section stays, but lies further out by the factor. Done like this: `0x450E48–0x450E50` (`FILD qword [EBP-0x10]; LEA; FSTP [EBP-0xC]`) jumps into `TrackDistDetour`, which multiplies the distance² by `1/TrackRange²` before the comparison. `[EBP-0xC]` is only used for the comparison; the sort distance `param_2` of the queue stays unchanged. Log: `Strecke: TrackDetail 1, TrackRange 1.50`, `Patch Strecke Reichweite x TrackRange @00450E48 installiert` (now in English). Default in code and INI now `TrackDetail = 1`, `TrackRange = 1.5`.

**Result v6j (👤 2026-10-17, DDS = 3):** the floating section stays; plus a hole in the ground close in front of the car. Counter test with `TrackDetail = 0` (no track patches): **both also happen without LFSP** → not B19, own bugs B20/B21 (§17, §18). So the reading "range intentionally short" above is not proven. INI back to `TrackDetail = 1`, `TrackRange = 1.5`.

**Result (👤 2026-10-17):** the triangle (coast track, DDS 1) stays gone with `TrackDetail = 1` + `TrackRange = 1.5` ✅.

**State B19:** ✅ fixed with the LFSP v6j default `[World] TrackDetail = 1`, `TrackRange = 1.5`.

## 17. B20 – far track section floats in front of the panorama (reported 2026-10-17)

**Symptom** (`screenshots/b20_floating_section.webp`, `b20_floating_section_close.webp`): Alps track, view over the fence into the valley. In front of the mountain panorama a piece of track with road, hedge and ground floats, without a connection to the ground.

**State:** happens with and without the LFSP track patches (👤 counter test `TrackDetail = 0`), also at DDS = 1 (👤 2026-10-17) → not the higher view distance. Open: does it happen in the game without the mod (original bug) or through the other changes (Hor+ hooks `WorldCullVolume`/`SkyCullPlanes`, dx11z)?

**Cause (measurement LFSP v7c, 👤 2026-10-18, camera 400 37 −118, view 128°):** for objects from 260–360 m the measurement shows a small group whose line of sight to the centre goes exactly through a **gap between two occlusion walls** (ids 1020–1023, 265–268, 1186 around 590…690 / −290…−340, "wall 0 → drawn"). The ground right next to it, only 5–10° further to the side and as far away (ids 262–274, 1024–1027), is dropped at the wall. What remains is an island without surroundings in front of the panorama. The occlusion test `FUN_00488b50` (R_OcclusionWallTest) only checks the line to the object centre (see B21). The list has two passes (main camera 128° and probably the rear view mirror −52°); the angle filter takes the view of the running pass each time.

**Fix LFSP v7d, `[World] TrackOcclusionEdge = 1.0`:** from `TrackOcclusionRange`, `OcclusionReject` also calls the game's wall test for the two edge points of the object sphere (centre ± radius × factor, across the line of sight in the top view; same flag switch `0x400020`, byte `[ESP+0x20]` at the jump point). If one of the three lines crosses a wall, the object is dropped. So objects at the end of a wall disappear together with their neighbours. `0` = only the centre as in the game. The B20 measurement shows `Rand` for this (bit 0 left, bit 1 right).

**Result v7d (👤 2026-10-18, `screenshots/b20_edge_v7d.png`):** the floating part is much smaller (one object with trees remains). Side effect: closer track parts (from 150 m) appear too late because their edges already lie at a wall. **LFSP v7e:** the edge test only applies from `TrackOcclusionEdgeRange` (default 300 m, distance minus radius); `TrackOcclusionEdge` stays the factor on the radius.

**Measuring tool (dx11z, `[World] DistanceKey` in lfsp.ini, default `INSERT`):** the key switches on a crosshair at the mouse position, next to it the distance in metres (seven segment digits through `ID3D11DeviceContext1::ClearView` on the back buffer, after the blit). It measures like the depth test: in `Flush`, `ProbeBatch` checks every triangle with depth test whether it contains the point under the mouse (in game pixels), and takes the largest interpolated `rhw`; shown is `1 / rhw` = depth along the view direction in game metres (the same units as the view distance and the B20 measurement). At the screen edge a bit smaller than the direct distance.

**Defaults (👤 2026-10-18):** `TrackOcclusionRange = 220` (hole stays closed, near parts appear in time), `TrackOcclusionEdge = 1.0`, `TrackOcclusionEdgeRange = 300`; taken over into the code default and the INI template (works from the next LFSP build; the INI sets the value anyway).

## 18. B21 – hole in the ground close in front of the car (reported 2026-10-17)

**Symptom** (`screenshots/b21_ground_hole_near.webp`): Alps track, right hand corner with a fence; behind the fence on the meadow, in the middle of the picture and not far away, a strip of ground is missing.

**State:** happens with and without the LFSP track patches (👤 counter test `TrackDetail = 0`), also at DDS = 1 (👤 2026-10-17). Open: does it go away when coming closer? Does it happen in the game without the mod?

**Counter tests (👤 2026-10-17):** stays with `AlphaEdgeFix = 0` and with `HorPlus = 0` (without the Hor+ hooks `WorldCullVolume`/`SkyCullPlanes`). `ForceTwoSided = 1` is active → no dropped back faces. Without the ASI mods (`dinput.dll` renamed, dx11z still active as the game driver): **hole stays** (👤 2026-10-17) → bug of the game or the track data, not of the ASI mods. dx11z is ruled out as well: the hole can be seen in videos about 6 years old, before dx11z (👤 2026-10-17). **B21 is a bug of the original game.**

**Analysis 2026-10-17 (`FUN_00450de0` (RDrawArticleBundle::QueueChunk), object loop `0x450EEA–0x450FCF`):** per section the objects (id 5) in the range of the detail level (`+4`/`+6` of the level entry) are walked. Only objects with flag `0x20000` (`FUN_004668f0` (R_QueueOpaque)), `0x10000` (`FUN_00466a90` (R_QueueAlpha)), `0x100000` (`FUN_004669c0` (R_QueueList2)) or `0x40000` **and** the detail switch `0x6197E6` (`FUN_00466a90` (R_QueueAlpha)) go into a draw queue. The game drops all others without drawing. `0x6197E6` is set by `FUN_0044ed10` (R_ApplyDetailLevel): 1 only at graphics detail level `0x657D6C` ≥ 2 and driver id (`About+0x6C`, `0x6197B0`) ≠ 0xE; dx11z reports 0x10. Hypothesis H-B21a: the missing piece of ground is such a dropped object.

**Diagnosis LFSP v6t, `[World] TrackDiag`:** jump at `0x450F81` (16 bytes up to `0x450F91`) to `TrackFlagDetour` → `TrackSkipCheck`. Level 1: each new flag combination of dropped objects once into the log; key `TrackDiagKey` (G): for 100 ms all dropped objects within 200 of the camera with flags, position and distance. Level 2: also draw them (opaque queue) → if the hole goes away, H-B21a is confirmed.

**Result v6t/v6v (👤 2026-10-17):** hole stays with `TrackDiag = 1` and `2`; patch installed according to the log, but **not a single `B21:` line** → no track object runs into the drop branch. **H-B21a disproved.**

**Next measurement LFSP v6w:** `0x450E86–0x450E8C` jumps with `TrackDiag ≥ 1` or `TrackDetail = 3` to `TrackLevelDetour` → `TrackLevelSelect(head, level of the game, distance²)`. Key G: for 100 ms per section within 150: head flags, distance, number of levels, chosen level and per level object/mesh byte, id range `+4..+6` and range `+0xA`. New `TrackDetail = 3`: always the coarsest level. Hypothesis H-B21b: the piece of ground is only in a coarser level (id ranges of the levels do not match) → with `TrackDetail = 3` the hole would be closed.

**👤 clarification:** the hole goes away when coming closer → depends on the distance. Since `TrackDetail = 1` forces the finest level, the most likely cause is the range limit per section (like the triangle in B19, H-B19b), which with `TrackRange = 1.5` is not yet enough there (H-B21c). Test: `TrackDetail = 2` at the place; with key G cut sections then also show (level of the game = number of levels), distance and range show the needed factor.

**Result v6w, `TrackDetail = 2` (👤 2026-10-17, `screenshots/b21_approach_*.png`):** hole unchanged; it closes **piece by piece** while driving closer. Measurement (camera 414.8 41.8 −72.8): ~45 sections within 150, all with the game's level inside their range (none cut), drawn level 0. Level tables: sections with 1 level (range 10000), 2 levels (150/500 or 150/65535) or 3 levels (130/600/65535, head flag 0x10000); ids per level 0..4095, 4096..8191, 8192..12287. **H-B21c disproved.**

**Reading (H-B21d):** no section and no object is missing; the gradual closing when coming closer fits a **real gap in the track mesh** (two faces do not meet, e.g. a step between meadow and verge), which only shows through at a flat view angle. Only fixable through the geometry: edit the track file or move vertices in memory after loading; both need the track format (section/object → vertex data) and the exact place. High effort for a small artefact.

INI back to `TrackDetail = 1`, `TrackDiag = 0`.

**👤:** the gap goes away completely when you are close enough. **New hypothesis H-B21e:** the strip of ground is an alpha tested texture (cut-out edge meadow/verge). In the smaller mip levels alpha is averaged and falls below the alpha reference → the edge becomes transparent far away and closes step by step when coming closer (fits the piece by piece closing; finding on small mip levels already in §9.1). This also happened in the original, because the game uses the same mip levels.

**Test dx11z (state 11.5d + B21), `[Dx11] AlphaMipScale`:** in the pixel shader, with active alpha test, the alpha of texture 0 is multiplied by `1 + mip level × AlphaMipScale` (mip level from `ddx/ddy` of the texel coordinates); `g_Debug.w`, no new cbuffer field. 0 = off. Test with 0.5. If the hole closes at a distance → H-B21e confirmed, fine tuning of the factor (side effect: soft alpha edges a bit stronger far away).

**Result (👤 2026-10-17):** with `AlphaMipScale = 0.5` and `1.0` the hole is the same size, the distance from which it closes as well; otherwise no problems. **H-B21e (alpha test in small mip levels) disproved** (only applies to alpha tested draws).

**Next tests (dx11z, `[Dx11]`, one at a time):** `TestNoMips = 1` (sampler `MaxLOD = 0`, only the top mip level for all textures; also covers blended draws) and `TestVertexAlpha = 1` (vertex alpha in the pixel shader = 1; checks H-B21f: the game fades in a piece of ground by vertex alpha with the distance, and the base face below is missing). New cbuffer field `g_Test` at the end (offset 2448).

**Result (👤 2026-10-18):** `TestNoMips = 1` and `TestVertexAlpha = 1` change nothing → neither mip levels (also blended) nor vertex alpha.

**Next test, `TestNoZBias = 1`:** hypothesis H-B21g: a farther face is drawn with the game's Z bias (state 0x18/0x66, dx11z: constant `v / 32768` on z). A constant offset in z means a large distance in world coordinates far away; the face then comes in front of the nearer piece of ground and covers it. When coming closer the world offset shrinks and the hole closes step by step. D3D7 ZBIAS works just as constantly → also in the original. dx11z logs `Depth bias … first used` for each new bias value.


**Result (👤 2026-10-18):** with `TestNoZBias = 1` the gap is unchanged; instead the shadow under the car flickers, and the light spots on textures partly turn black (so the offsets are needed). The game uses offsets from 5 to −76 (`dx11z.log`, state 0x18). **H-B21g disproved.** `TestNoZBias` back to 0.

**Picture finding (`b21_ground_hole_near.webp`):** in the gap no sky is visible, but ground further behind (rocks, fence, road). Either the nearer meadow is missing, or farther ground is drawn over it without depth test (H-B21h). Both close step by step when coming closer.

**Next test dx11z (B21 TestDraw), `[Dx11] TestDraw`:** `1` = opaque triangles (without blending) always with depth test `LESSEQUAL` and depth write; `2` = everything as wireframe. In both levels dx11z logs each texture that is drawn opaque without a full depth test once (`B21 opaque draw without depth`). If the gap closes with `1` → H-B21h confirmed. With `2` the wireframe shows whether triangles of the meadow lie at the place or there is a crack in the mesh (H-B21d).

**Result (👤 2026-10-18):** `TestDraw = 1` changes nothing → no opaque ground without depth test; **H-B21h disproved**. In the log only one draw without depth write (texture 0, 134 triangles, `zfunc 8`, probably sky/overlay). With `TestDraw = 2` (wireframe) the place is still empty (`screenshots/b21_wire_*.png`).

**Analysis 2026-10-18, EAGL pipeline (statically linked in `Porsche.exe`):**
- `FUN_005385b0` (EAGL_SetTransformMode) transforms into camera space (field of view `|x|, |y| ≤ z`, mode `0x20B`), the clip codes are computed by the routine `0x538350` (table `0x5DE9CC`): `0x01` z < near, `0x02` z > far, `0x04/0x08` y, `0x10/0x20` x; byte 1 = strict field of view, byte 0 = guard band (`0x5DEA60`, exponent offset) plus near/far.
- `FUN_005408f0` (EAGL_CullMesh) only drops a mesh when all vertices lie behind the same plane (AND of the codes `& 0x3C03`), per triangle the same (`0x540A48…0x540B53`). Recalculated (simulation of the bit routine): vertices behind the camera also get the right plane codes → this drop is correct.
- Triangles with OR code `& 0x3F ≠ 0` go to the clipper `FUN_0054c030` (EAGL_ClipTri2) or `FUN_005498b0 (EAGL_ClipTri)` (cdecl, 14 arguments, ~10 KB each); if it returns < 3 corners, the triangle is dropped. This is the last place where the CPU drops triangles.
- Guard band: `FUN_00549220` (EAGL_QueryGuardBand) asks the driver (`setstate 0x3F`); dx11z reports none → guard 0, every triangle over the screen edge is cut on the CPU. Large meadow triangles almost always reach over the edge.

**Hypothesis H-B21i:** the clipper loses large triangles that cut several edges (or near); depending on the camera position this hits other triangles → the hole closes piece by piece when coming closer.

**Measurement LFSP v6z, `[World] ClipDiag = 1`:** inline hook on both clippers; after the original, LFSP cuts the triangle itself against near/far and `|x|, |y| ≤ z` and compares the visible area in `(x/z, y/z)`. If its own area is > 1e-4 and the game's is less than half → `B21 Clip…: Dreieck verloren` (now "triangle lost") with codes, guard, near/far, corners; every 2 s a sum. The first 40 cases always, key G: all for 100 ms.

**Result v6z (👤 2026-10-18):** the clipper runs (key G registered), but **not a single "triangle lost" line** → the clipper loses nothing visible. **H-B21i disproved.**

**Analysis of the object selection 2026-10-18 (`FUN_0047fb40` (R_CullScene) → `FUN_0047f550` (R_WorldCullVolume), `FUN_0047f890` (R_CullTrackObjects)):**
- `FUN_0047f550` (R_WorldCullVolume) builds a 2D field of view from the view distance and half the FOV, encloses it with a circle and marks the **occlusion walls** of the map (`map+0x2C`, 0x1C bytes each: point `+4/+8`, direction `+0xC/+0x10`, byte 0 = kind) in the circle as active through `FUN_004873b0` (R_CircleInFrustum).
- `FUN_0047f890` (R_CullTrackObjects) checks per object of the sections: sphere against the EAGL field of view (`FUN_00539480` (EAGL::Camera::SphereVisible)), then **`FUN_00488b50` (R_OcclusionWallTest)**: line object centre → camera in the top view (x, z) against every active wall (`FUN_00489cc0` (R_SegmentIntersect2D), segment cut); if it crosses one, **the whole object is dropped** (`0x47F9AE TEST AL,AL; JNZ 0x47FAD1`). After that distance − radius against the view distance.
- The test knows no height. If a meadow object lies behind a wall (e.g. a slope in the hairpin) that you can see over from the road, it is missing anyway; since only the object centre counts, one object after the other appears as soon as the line of sight no longer crosses the wall → **H-B21j**, fits all findings (game logic, independent of driver, LOD, mods; piece by piece closing; the G measurement only saw objects already selected).

**Fix test LFSP v7a, `[World] TrackOcclusion = 0`:** `0x47F9AE` `84 C0 0F 85 1B 01 00 00` → `84 C0 90×6`; the occlusion test still runs, its result does not count. The GPU then removes hidden parts correctly through the depth buffer; cost: more objects per frame (no problem on today's hardware). `1` = original.

**Result v7a (👤 2026-10-18):** with `TrackOcclusion = 0` **the hole is gone** (`screenshots/b21_fixed_noocclusion.png`). **H-B21j confirmed: the cause is the 2D occlusion test `FUN_00488b50` (R_OcclusionWallTest).** Side effect: far track parts that were sorted out behind the walls so far now appear without the ground around them, floating in front of the mountain background (`screenshots/b21_noocclusion_far_track.webp`, related to B20). So the walls serve a purpose for the distance.

**Refinement (LFSP v7b, planned):** the occlusion test stays for far objects and only no longer applies nearby: `TrackOcclusionRange` (m), objects with distance − radius below it are drawn despite a wall.

**LFSP v7b:** `[World] TrackOcclusionRange` (default 250 m). With `TrackOcclusion = 0`, `0x47F9AE` jumps to `OcclusionDetour` → `OcclusionReject(result, sphere [ESP+0x3C], camera [ESP+0x14])`: an object is only dropped when the wall crosses the view **and** distance − radius ≥ range. `0` = test nowhere (like v7a). Also contains the changed defaults of the tail light session (`CockpitFov` 90, `HeadlightsHighFade` 100).

**Result v7b (👤 2026-10-18):** with `TrackOcclusionRange = 150` the hole stays closed → default 150 (INI template, installed INI, code default; the code default works from the next build). But the floating far track part stays visible even with 100 m; so there the test applies as in the original. Open: is it the same part as B20 (also visible without mods)? Counter test `TrackOcclusion = 1` at the same place.

**👤 counter test:** the floating part also appears with `TrackOcclusion = 1` → **B20 is independent of the B21 fix**.

**B20 measurement LFSP v7c (`TrackDiag = 1`, key G):** in `OcclusionReject` (runs for every object after the field of view test) LFSP logs for 100 ms all objects from 200 m within ±30° of the view direction: entry, flags, id, sphere, distance, angle to the view direction, wall result and decision. Expected: the floating part passes without a wall ("drawn"), the ground around it is dropped at a wall (or does not even get here). After that the distance check follows (objects with flag `0x400000` up to 600 m, `0x20` up to 700 m, else distance − radius < view distance).

## 19. B22 – tire marks partly invisible (reported 2026-10-22)

**Picture (👤):** behind the rear wheel the mark ends at a jagged edge made of straight pieces; above the edge it is complete, below it is missing. Also happens on original tracks.

**Reading:** the road covers the mark along its triangle edges, so the mark lies a bit below the drawn LOD 0. The simulation rate is ruled out (it would create gaps in the driving direction, not straight cut edges).

**Measurement (`SICHTWEITE.md` §2d):** the waypoints `SimD` of the physics have no side slope and lie up to more than 1 m beside LOD 0 away from the road centre; LOD 1/2 of the road differ by some cm up to decimetres. Which face gives the mark height is not yet proven in the code.

**Way:** matching the physics is only possible roughly (a plane every 6 m, the AI depends on it). Proposal: draw the mark draws in dx11z with a depth bias, or LFSP lifts the mark vertices. Open: find the place where the marks are drawn.

### 19.1 Ghidra: creation and height of the marks (2026-10-22)

- **Texture:** `SKDP` in `GameData/Render/common.fsh`; table `0x5D00E8` (16 × `SKDP`, index = surface `& 0xF`).
- **Call per frame:** `FUN_004a2880 (Sim_EmitSkidmarks)(car)` calls for the 4 wheels (step 0xC4) `FUN_00478f30 (Skid_AddWheelPoint)(mark, car+0x7F8+i·0xC4, slip, surface, car+0x348, …)`. Only at detail level ≥ 2 (`DAT_006197e7`, detail switch `DAT_00657d6c`, export `Porsche.exe.c` line 60680).
- **Wheel point:** ⚠ corrected 2026-11-26 (package 17.5, `re/05-SIMULATION.md` §3.5): `0x496860` (now `Sim_CarCarImpulse`) sets **no** wheel points; the collision only moves the wheel ground points by the push (`Sim_ResolveImpact`, `Sim_ApplyObjectImpulse`, `Sim_CarCollideCorners`). Original statement: `FUN_00496860` (Sim_CarBoxOverlap) sets `car+0x7F8`/`+0x8BC`/`+0x980`/`+0xA44` = car position `+0x330` ± axes `+0x364`/`+0x370`/`+0x37C` × half sizes (`+0x3A8`/`+0x3AC`/`+0x3B0`). These are the corners of the car box at ground height, **no sampled wheel contact**. The ground plane at the car comes from `FUN_00474060` (TrkPos::Update) → `FUN_00473240 (TrkPos::FindSurface)` (space tree `DAT_00628960+0x24`, face piece with the smallest height distance) and the normal `FUN_00474420` (TrkPos::GetSurfaceNormal, up to 2026-11-27 `GetGroundPoint`).
- **Mark vertices:** `FUN_00479190` (Skid_AddQuad) sets two corners per point = wheel point ± width (`mark+0`) across the driving direction `car+0x348`, **both at the same height** (wheel point y). So across, the mark is always level and follows no side slope.
- **Distance of the points:** a new point only when `counter & DAT_006197ec` = 0 (level 2/3: mask 7 → every 8th call; level 0/1: 15). In between the mark runs as a straight band. At 100 km/h and 8 calls of 1/60 s ≈ 3.7 m; over a curved road the mesh cuts through in the middle.
- **Storage/drawing:** management `FUN_00479900 (WLineBundle::Ctor)` (vtable `0x5B4750`, one of the six sorters from `SICHTWEITE.md` §2c, `DAT_00628b70`); buffer per track section (record 0x50 bytes, `+0x38` list of 20 marks, `FUN_00479140` (R_SkidReset), section through `FUN_0047bad0` (R_OccMap_PointInCell)). Drawn with the scenery of this sorter; the exact draw function is not traced yet.

**Causes of the covering (all three work together):**
1. Height from the box plane of the car, not from the mesh under the wheel (suspension travel, tilt of the car, plane of the face piece).
2. Mark level across, road sloped/curved across.
3. Straight pieces over several metres (every 8th call) over a curved road.

**Simulation rate:** point 3 depends on the call rate: if `FUN_004a2880` (Sim_EmitSkidmarks) runs more often, the pieces get shorter and the mark follows the road better. So it is involved, but not the main cause.

**Ways to fix:** (a) dx11z: draw draws with the texture `SKDP` with a depth bias (simple, works for all three causes up to the bias amount); (b) LFSP: in `FUN_00479190` (Skid_AddQuad) take the height per corner from the mesh or lift it; (c) smaller mask `DAT_006197ec` (e.g. 1 or 3) → shorter pieces (more vertices).

### 19.2 Fix dx11z: depth bias for tire marks (2026-10-22)

- Draw place: table `0x5B3D28` (class from `FUN_004513d0` (RDrawLineBundle::Ctor), only created for the mark management), entry 2 `0x5B3D30` = `0x451420` → `FUN_0047a060` (RDrawLineBundle::DrawSkids) → per mark `FUN_00478aa0` (R_SkidBuildVerts). Same structure as the track draw `0x5B3CF8`.
- dx11z replaces the entry (`SkidDrawHook`, checks the original value first) and in `PushVertex` moves the depth of all vertices in this call: `z' = z − b·(1 − z)`. With the usual projection `1 − z` ≈ near/distance, so the mark moves forward by the share `b` of its distance to the camera (b = 0.003: 10 m → 3 cm, 50 m → 15 cm). Also applies to strips/fans, which do not get the game's bias.
- Setting `[World] SkidDepthBias` in `lfsp.ini` (default 0.003, 0 = off, max 0.1). Log: `Config SkidDepthBias …`, `Skid hook installed at 005B3D30 …`.
- Build `nfs5_enhanced_LHedit/drivers/dx11/build/dx11z.dll` (MD5 `ef350018…`), installed 2026-10-22 in `Game CD/drivers/` (old DLL: `drivers/_backup/dx11z.dll.vor-b22.dll`, MD5 `b1a09b00…`), `SkidDepthBias = 0.003` in the installed `lfsp.ini`. **👤 test (2026-10-22) ✅:** looks correct; only covered in rare situations.

### 19.3 Marks in grass and dirt, change from road to grass (reported 2026-12-26)

- **Cause ✅ code:** the game has one fixed colour per surface (table `0x5D00A8`, 3 = grass `785C27`, 5 = dirt `4E330D`), without any light, so the mark is a bright yellow stripe in the shade. At a change of surface the old piece ends and the new one begins at half opacity (`AND 7FFFFFFF` at `0x479310` and `0x4794F1`): a hard cut.
- **Change (`[World] SkidMarkSoil` = 1, LFSP and dx11z):** both ends go to opacity 0, so the marks fade into each other over one step (about 0.125 s); the last corners also fade when the wheel grips again. Grass and dirt get the colour of dark earth, their corners lie on the ground (+0.02 m), v counts the steps. dx11z draws them as torn earth with ragged sides and gaps (`SoilMark` in `shaders_scene.h`), in the light of the ground below, and moves them forward five times as far (`SkidDepthBias` × 5). Black marks on the road keep their look.
- **State:** installed 2026-12-26. Patch places checked against `Porsche.exe` ✅, all shader variants compile ✅. Tested in the game, looks good ✅.

## 20. B24 – rear view mirror, minimap and ESC menu in the replay (reported 2026-10-24)

**Picture:** rear view mirror light blue, minimap missing, ESC menu blue in the replay camera; happened now and then before, lately always, on all tracks.

- **Cause:** `[World] GuardBand = 1` (LFSP, B15). With it the game drops meshes and triangles only behind the guard band instead of at the screen edge, in **every** view – also in the rear view mirror, minimap and replay. Exclusion tests 2026-10-24/25: dx11z back to the state of 19.10., nfs5_enhanced.asi, lfsp.asi v8f, particle files, default `nfs5_enhanced.ini`, HUD files, new profile – the bug was still there each time; gone with `GuardBand = 0`, and also gone with `CullRadiusScale = 2.0` alone.
- **Fix:** `GuardBand` 0 by default (LFSP, dx11z, `config/lfsp.ini`). The water reflection no longer needs it (sky fill at the screen edge). 👤 test ✅.
- **Follow-up bug, edge in the rear view mirror:** afterwards one pixel column or row in the clear colour at the mirror edge. The game cuts the polygons of a sub-picture about one game pixel inside its clip rectangle, dx11z clears the whole rectangle; the half pixel offset (D3D7 pixel centres) was computed in game pixels and became a whole render pixel at a larger render resolution. dx11z: offset 0 (clip edges lie on render pixel edges) and corners up to 1 game pixel before a clip edge go onto the edge (`g_Clip` in the draw constants, `MainVS`). 👤 test ✅.

## 21. B25/B26 – garage in the menu: flicker and uneven light (reported 2026-11-01)

- **B25 finding (measurement `Measure = 1`, `Game CD/drivers/dx11z.log` 2026-11-01):** the room model `garage.crp` is an `FE3DObject` (`FESpinning3DRoom` `+0x2EC`) and is drawn like a car through `R3DCarLOD::Draw` (pass `0x50`, only part 0/0). So dx11z puts the car reflection (9.12b) on the walls: 256 texture (hash different per run: `6503F22A`, `89FD5432`, `531DCB7E`), `0FB0C2B4`, `ABAD7276` (blend 5/6). Light strip `4A0B6BAD` (= `light.fsh`) and floor cone `793ED57D` (= `spotlite.fsh`) are additive (5/2) and stay excluded anyway. Also the picture copy for the reflection was made at the room (first "car" draw in the frame), so before the garage was drawn.
- **B25 try 1 ❌:** hashes in `SkipTextures`: no effect, because the hash of the 256 texture changes per run. Taken back.
- **B25 try 2 (dx11z, 2026-11-01):** `IsMenuRoom` in the hook `CarLodDrawHook`: in the menu (`FRONT_END` `0x65B928` ≠ 0) and all entries of the layer part 0 / variant 0 → no reflection, no picture copy (log `Car reflections: menu room left out`). Build `dx11z.dll` MD5 `fa4a62b3…`, installed (old: `drivers/_backup/dx11z.dll.vor-b25.dll`). **👤 test 2026-11-01 ✅:** flicker gone.
- **B26 finding (code):** `FESpinning3DRoom::DrawParts` `0x4E9FF0` calls `FE3DRoom::DrawCar` `0x4E84C0` twice: room (flag 0, direction from room `+0x2B8…`, garage (−0.14; −0.98; 0.114)) and **car** (flag 1: ambient 0.3, diffuse 0.7, direction (0; −0.707; 0.707), symmetric in x). Lighting `R3DLightLayer::Apply` `0x446530`. `FEGarage3DRoom::DrawParts` `0x4E9CE0` also projects a texture (`FESH`) with the rotation `+0x288` onto the room (light spot/shadow). The light cone on the floor is only a texture.
- **B26 try 1 ❌:** LFSP `GarageLightCentred` (x part `0x4E9BC4` → 0) only hit the light of the walls, not that of the car. Taken back. Cause of the asymmetry on the car open; candidates: reflection of dx11z (picture copy, now with the garage instead of empty), environment picture (chrome) of the game, light direction in world coordinates with a turned car. Test: `Reflections = 0`.
- **B26 result (👤 2026-11-01):** with `Reflections = 0` still asymmetric, the brighter side changes with the camera; close to the car hard brightness edges at the triangle borders. With **Options → Graphics → "Car Chrome" at the lowest level** both are gone. Cause: the chrome layer of the game (view dependent, texture coordinates per corner, edgy on large triangles from close up), not a dx11z/LFSP bug. What remains with `Reflections = 1` is the dx11z reflection at flat angles (Fresnel, `Reflectance` 0.15). Recommendation: Car Chrome low + dx11z reflection.
- **B26 addendum (👤 2026-11-01):** with `Reflections = 0` and "Car Chrome" low, soft brightness kinks remain at the triangle borders from close up: lighting per corner of the game (original, only fixable with own per pixel lighting in dx11z).
- **dx11z reflection too uneven (👤 2026-11-01, race screenshot):** in places very strong and streaky (bonnet in front of the windscreen), otherwise hardly visible. Causes: a reflection direction outside the picture copy was clamped to the last pixel row (streaks); steep Fresnel (exponent 5) × strength 0.8. Change: blurrier towards the edge (up to mip 6) and beyond the edge towards the mean of the picture; exponent adjustable `[CarReflections] Fresnel` (default 3), installed `Strength = 0.6`. Build `dx11z.dll` MD5 `2ded23ba…`, installed. Open: 👤 test.


## 22. B27–B30 – reports from 2026-11-10 (opponent choice, roof, spray, stereo)

### 22.1 B27 – "random car" missing in the opponent choice ✅ original, LFSP fix
- **Data ✅:** `QuickRace.lay` section.5 `accessor=OpponentCar.Car(SHORT)`. `FEOpponentCarAccessor` `0x4F4E50` creates **5 entries** through `FEPositionableAccessor_CtorBase(…, 5, …)` (`+0x14`, `GetCount` `0x4BC4A0`). Texts through slot 12 `0x4F5720`: 0 → 0x280 "same car", 1 → 0x282 "same era", 2 → 0x283 "same class", 3 → 0x284 "same era/class", **4 → 0x281 "random car"**. `festrings.loc` block 0 (English) and block 2 hold 640–644 completely, also the same in `_backup/combined-patch-orig`. "(SHORT)" only picks the short text in the head (`FEPositionableAccessor__Refresh` `0x4BC500`), it does not shorten the list.
- **Height ✅:** `GetTotalHeight` `0x4F5870` = 0x46 = 70 = 5 × 14 (`GetEntryHeight` `0x4F5880`). `FEComboBox__UpdateScrollState` `0x4C53A0` sets the view height `+0x1C4` = min(70, box `+0x1C0`), the draw loop in `FEComboBox` (end ~`0x4C6A60`) draws while sum ≤ `+0x1C4` and index < count → 5 rows. In the screenshot the box is exactly 5 rows high (row spacing 42 px, box ~205 px), row 5 stays empty.
- **LFSP ✅ not involved:** the weather menu only inserts into `QuickRace.lay` when `MenuPosQuickRace` is set (empty in `lfsp.ini`), the model would be `Game.NumOpponents`. The LFSP hook on `FE_GetLocText` `0x4E06D0` only applies to IDs 64000+.
- ~~Open: draw bug dx11z/HD font~~ → disproved (2026-11-12). The draw loop `FEComboBox__DrawList` `0x4C5810` (`0x4C670B…0x4C691B`) and the hit test `LIST_MOVE` `0x4C6F60` run up to `GetCount`; the empty space at the bottom is only the edge of the box.
- **Cause (code ✅, 2026-11-12):** `FEOpponentCarAccessor::SyncFromData` `0x4F5820` (vtable slot 2, at every opening from `FEComboBox__UpdateScrollState`) sets the count to **4** when `FE_IsLowMemory` `0x4E35D0` is true, else 5 – "random car" is entry 4 and drops out. `FE_IsLowMemory`: `Sys_GetTotalPhys` (`GlobalMemoryStatus.dwTotalPhys`) `cmp eax,0x2100000; setl al` – **signed**. `Porsche.exe` is Large Address Aware (characteristics `0x12E`); from 4 GB RAM `GlobalMemoryStatus` then returns `0xFFFFFFFF` = −1 < 33 MB → "low memory". Bug of the original game that only shows with a LAA exe and a lot of RAM.
- **More results of the same query `Sys_GetTotalPhys` `0x53C3D0`** (all callers compare signed): `R3DCar__SelectLod` `0x439F90` (< 40 MB → cars one LOD level coarser, no finer level in replays), graphics level detection `TEXTURE_DETAIL_DETECT` `0x44E370` and `R_Detect*` `0x44E410…0x44E670` (sky, special effects, resolution, sound, car detail, view distance: "0 MB"), `FE_IsLowMemory`: `FEShapePart__LoadShape` `0x4E6AA0` (simplified shapes), `FE_GetScreenByID` `0x4E1470` (`screenoptionovallite`), `FEPlayerBadge__DrawParts` `0x4CF3E0`.
- **Fix (nfsp_texpool, done 2026-11-12):** `[General] TotalPhysFix=1` in `nfsp_texpool.ini` → `jmp` from `Sys_GetTotalPhys` `0x53C3D0` (bytes `83 EC 20 8D 44` checked) to an own function: `GlobalMemoryStatusEx`, limited to `0x7FFFFFFF` (2 GB). Fixes all callers at once. A first LFSP patch only for `FE_IsLowMemory` (`setl`→`setb` `0x4E35DA`, `LowMemoryFix`) is removed again. Built, `Game CD/nfsp_texpool.asi` MD5 `324ad8f1…`, `lfsp.asi` MD5 `74aa3fe3…`; old in `Game CD/_backup/b27-b29/` (`*.vor-b27`, `nfsp_texpool.asi.vor-totalphys`, `lfsp.asi.mit-lowmemoryfix`). **👤 test:** `nfsp_texpool.log` "memory query: 2047 MB reported"; quick race → opponents with 5 entries, "random car" selectable; cars finer in race/replay; look at menu graphics (full instead of lite shapes) and options for problems.

### 22.2 B28 – roof of the damaged 356 B half glossy (fix 2026-11-15)
- **Cause (code dx11z, ◐ without log):** roofs 37/41 are in `[CarReflections] MatteParts`. `Driver::CarReflBatch` still reflects triangles in matte parts that (1) lie on texture cells used by a glossy part, or (2) are **similar in colour** to the paint: palette = colours of the paint cells with ≥ 2 % share, distance < 40 (`like_paint`, 3 of 4 samples). The cell colours (`CarReflCellColours`) are read per texture hash from the current content. Damage is painted by `Car_TexPart::PaintDamage` `0x448110` (strength damage × 3.5, per zone `car+0x4E4…`) into the texture page → scratched cloth on the damaged side gets brighter/greyer and falls into the paint palette (grey cells of bumper/trim, stripes). These triangles are reflected as paint → one half shines.
- **Get evidence (👤):** `[CarReflections] Debug` log or `drivers/dx11z.log` line "matte part 37/… N of M triangles reflected as paint" damaged vs. intact.
- ~~Fix proposal: colour match only against saturated paint colours / switch `MattePaintByColour`~~ → replaced by the fix below.

- **Evidence (dx11z.log, 2026-11-15):** the roof is made of parts 37 and 41 (one side each). Part 41: `texture A76E3ADC 1024x1024 (paint), 0 of 22 triangles reflected as paint` (undamaged, HD texture), after damage `texture A652B674 256x256 (paint), 22 of 22` → the whole side shines. The HD page is BC compressed, `CarReflCellColours` gives no colours for it (only the cell rule). The damage paints the page anew (`Car_TexPart::PaintDamage` `0x448110`), the game uploads it as a 256² texture under a new hash. Then the colour rule applies, and the scratched cloth counts as paint.
- **Why the first fix (commit 890e9b8, "baseline" in `CarReflCellColours`) was not enough:** it takes the colours of the first, undamaged page **of the same size**. With HD textures there is no readable undamaged page (1024², compressed) and none of the same size → no comparison.
- **Fix (dx11z, done 2026-11-15):** `CarReflBatch` remembers per car (`R3DCarLOD` object from `CarLodDrawHook`), part/variant and geometry (triangle count, UVs at 1/4096) the first paint/cloth decision per triangle (`m_CarReflMatteKeep`) and uses it again for every later texture of this part. A painted damage page can then no longer overturn it. Log once per part: `matte part 41/1 texture … (was …): N of 22 triangles kept as decided first (B28)`. Switch `[CarReflections] MatteKeep = 1` in `lfsp.ini` (0 = old logic). Built with the open changes of others (water 9.14b, sky edge B32), `Game CD/drivers/dx11z.dll` MD5 `1b6baca3…`, old: `Game CD/_backup/b28/dx11z.dll.vor-b28` (+ `lfsp.ini.vor-b28`). Limit: if the car is already damaged at the first draw (damage from the career), the damaged state counts as the first.
- **Retest 👤 2026-11-15:** own roof matte after a lot of damage ✅, roof of the opponent (purple 356) half glossy. Log: opponent part 41 on its own 256² page `17BB4E6C` already **undamaged** `22 of 22 triangles reflected as paint` (own car: part 41 on the HD page, 0 of 22). The cell rule only depends on the UVs and is the same for both, so the **colour rule** fails: the palette of the paint cells (≥ 2 %) contains dark grey tones (trim, shadows), the dark cloth lies below them at a distance < 40. MatteKeep then held this wrong decision.
- **Fix 2 (dx11z, 2026-11-15):** palette colours with a channel spread < 32 (grey) only count when they are the largest group (black/grey/silver/white car). Switch `[CarReflections] MatteGrey = 0` (1 = all colours as before). Log once per paint page `paint colours of texture …: RRGGBB n% [grey] …`. Built and installed, `Game CD/drivers/dx11z.dll` MD5 `c9ece33a…`; previous state backed up as `Game CD/_backup/b28/dx11z.dll.b28-v1`.
- **Retest 👤 2026-11-19 (v2):** the opponent roof (violet 356 Speedster) still shines, bright stripes at the top edge. The log sent along was overwritten by a restart.
- **Cause made precise:** part 37 = animated roof, part 41 = fixed roof (`FENSTER-VERDECK.md` §6.4–§6.5, task 8.3c). LFSP replaces 41 with 37 at the race start, but only on the own car (`[General] ApplyTo = 0`). The opponents drive with **part 41**, on their own 256² paint page without HD; there all 22 triangles count as paint (log 11-15: `17BB4E6C … 22 of 22`). The cell rule hits because the cells are coarse (4 px), and the colour rule hits with dark paint: shadow tones like `001738` (channel spread > 32, not "grey") lie close to black cloth. So MatteGrey does not help. Part 41 holds no paint (own car: always 0 of 22).
- **Fix 3 (dx11z, 2026-11-19):** `[CarReflections] MatteSolid = 41` – parts of this list are always fully matte, without the paint split (37 keeps it because of the rear). Also dx11z keeps the log of the previous start as `drivers/dx11z.prev.log`. Built, ready as `Game CD/_backup/b28/dx11z.dll.b28-v3-neu`, rebuilt with sky SkyEdgeFill v5 (`SkyEdgeBlend`); install after the game ends (DLL locked), previous state then as `dx11z.dll.vor-b28-v3`.
- **Regression 👤 2026-11-19 (build `29f33d55`):** red opponent 356 with a black hardtop/roof: roof correctly matte, but the red rear matte as well. Part 41 (fixed roof/hardtop) also contains the rear lid in some variants; `MatteSolid` made the whole part matte.
- **Fix 4 (dx11z, 2026-11-19):** in `MatteSolid` parts only triangles with a clearly **coloured** texture tone shine (channel spread ≥ 48 in 3 of 4 samples, cell colours from `CarReflCellColours`); grey/black/scratched cloth stays matte (damage makes cloth grey, not colourful). Without readable colours (BC compressed HD texture) the part stays fully matte. Limit: on black, grey, white or silver cars the rear in part 41 stays matte. Log `matte solid part 41/… texture …: N of M coloured triangles reflected as paint (B28)`. In the same build as B34 fix 5.
- **👤 test fix 4:** red (or other colour) opponent 356 with hardtop/roof from behind: rear shines again, roof stays matte, also after damage.
  - Game test 👤 2026-11-22 ✅: rear of the red 356 shines again, roof stays matte. **B28 done.**
- **👤 test:** 356 B with cloth roof (closed), HD textures on, e.g. quick race Côte d'Azur. Get damage: scrape the guard rail/wall several times sideways (left and right) until the damage display shows both sides. Watch: roof equally matte on both sides, rear lid/wing next to it still glossy. Log `drivers/dx11z.log`: line "kept as decided first (B28)". Counter test with `MatteKeep = 0`: then one side glossy again.
- **Matte rear again, dark 356 A Speedster with closed cloth roof (👤 2026-12-24, seen in the replay):**
  - **Evidence (✅ Insert probe in the replay, `work/logs/mattes_heck_20261224/dx11z.log` lines 11375–11533, 10 points):** the rear is part 41/3 on texture `C4B9D3BB`, result `interior, matte (InteriorMatte)`; part 12/0 on the same texture as well. Parts 16/0 and 22/0 on it are reflected (they are not in `MatteParts`). So neither the 48 colour rule nor `MatteDarkDistance` decided here, and the paint mask (B42) was never asked.
  - **Cause (✅ code + log):** for a part 41 this result is only possible when the texture is in the list of interior pages (B34 fix 2: one batch of an interior part with 60 or more triangles was enough, kept until the game ends). But `C4B9D3BB` is the paint page: parts 41, 12, 16, 22, 35 and 47 lie on it in `356a.crp`. The line `is the interior page` is missing because the shared limit of 400 lines was used up exactly at line 7792, in the first frames of this race.
  - **Not proven:** which draw put the page on the list. In `356a.crp` only the rear view mirror (part 25, 34 triangles) of the interior lies on the paint page, too few for the rule. Cutting at the screen edge does not explain it either (`work/re/mattes_heck/clip_sim.py`: at most 32). By the model data the traffic cars `eas2` (76) and `eas8` (60) can reach the limit on their paint page.
  - **Race or replay:** the code does not tell them apart and the list lasts until the game ends. Whether the rear was matte in the race already is not measured.
  - **Fix (dx11z, 2026-12-24, `CarReflSplitMatte` in `driver_carrefl.cpp`):** the body votes against the interior. Per texture, batches of interior parts with 60 or more triangles and batches of the body (part 1) with 40 or more are counted; it is an interior page only while the interior has more votes. Basis (`work/re/mattes_heck/body_vs_interior.py`, all car models, finest level, before back faces are dropped): the body has at least 132 triangles on every paint page and at most 38 on any other page. A single wrong batch is outvoted after a few frames. Part 41 then goes through the paint mask as on other cars (B42); the rules for cloth are unchanged.
  - **Log (own limit of 200 lines):** `texture … is the interior page` / `is a paint page (part …, … triangles; votes interior …, body …) (B34/B28)`. A line `is a paint page` with an interior part names the draw that caused it.
  - Compiled alone with the flags of the build, no warnings. **Not built into the DLL, NOT tested in the game.**
  - **👤 test:** race and replay with a dark 356 A Speedster/Cabriolet with closed roof: rear lid shines like the wings, cloth matte; red 356 rear still glossy; dashboard, seats and door trim still matte (B34).

### 22.3 B29 – blue spray in the rain ✅ original
- `GameData/Render/carpart.ini`/`carpart.dat` (date 2000, unchanged), system `tag=1347638359` = **`WTSP`** (in the .ini wrongly "CAR: Skid smoke (rear tires)", 2 emitters per car, `04-FAHRZEUG.md` `R3DCarParticle`): texture `ktss` (smoke, like tire smoke), `blendmode=0`, `color.0 = 0x38599BD0` = RGB(89,155,208) α 56, `color.1 = 0x1C5A9ABC` = RGB(90,154,188) α 28. Same bytes in `carpart.dat` (+628/+632). Tire smoke for comparison grey (121,124,138). dx11z has no special particle handling → the same colour in the original (dx6); 35 particles overlap, so it is strong.
- **Fix (LFSP, done 2026-11-12):** hook on `R_LoadParticleFiles` `0x455570` (fastcall, ecx = holder of the map tag → definition; head `*ecx`, root head+4, node +8/+0xC children, +0x10 tag, +0x14 definition, colours +0x6C/+0x70). After loading, the RGB of `WTSP` is replaced, alpha stays (56/28), only while the original values are still there. Key `[Weather] SprayColour = B4BCC4` (light grey, a bit cool; empty = original). Log `Gischt: Farbe 38B4BCC4/1CB4BCC4` (now in English). **Addendum 2026-11-12:** the first version crashed while loading: holder → map `{head, count}` → head; the code read the map object as the head and the count 0x47 at +4 as the root. Corrected (head = `**ecx`, proven by the clearing at the start of `R_LoadParticleFiles`), the pointer check/`__try` stays as protection. **👤 test:** rain race, spray behind the cars grey-white instead of turquoise.

### 22.4 B30 – stereo swapped in mirror mode ✅ original, LFSP fix
- **Cause (code ✅):** `Game_CamListener` `0x4654A0` (from the `Snd_*` tick, listener `0x655E50`: position, axes from `0x655E5C`) negates the right axis when `Game_gMirror` `0x65742C` ≠ 0 (`0x46564F mov ecx,[gMirror]; test; jz +16`), as `Game_CamView` does for the picture. After that `Snd_CalcPan` `0x4A6FE0` (`0x4A704F`), `Snd_UpdateNearCar` and `Snd_UpdateCarAudio` (each `if (Game_gMirror) x = -x`) negate the side component **once more** → the panning follows the unmirrored world, the picture is mirrored. Only the mirror switch has an effect; `REVERSE` only changes the driving direction, no sound path.
- **Fix (nfs5_enhanced, 2026-11-10, built and installed, not yet heard in the game):** `src/main.cpp` `FixMirrorPan`, place `game::fn::MIRROR_LISTENER` (`src/game/addresses.h`), switch `nfs5_enhanced.ini` `[Audio] MirrorPanFix = 1` (for a pull request to nfs5_enhanced; removed from LFSP). Earlier: **fix (LFSP, done, not built/tested):** `[General] MirrorPanFix = 1` → `PatchBytes` `0x465657` `74 16` → `EB 16` (listener axis stays unmirrored, the sound functions mirror once). `Game_CamListener` has only this one caller (sound). **👤 test:** Monte Carlo mirrored, a car overtakes on the left → heard on the left; unchanged without mirror.

## 23. B31 – traffic drives bumper to bumper and pushes (reported 2026-11-12)

Screenshot 👤 (tunnel at a stone wall, LFSP v8v with `FollowGap = 12`, `Heavy = 12`, `Active = 6`, `MaxCars = 15`): a car pushes a bus, the bus pushes another car.

- **Cause in the game (code ✅, `AI_ScoreCarsInLanes` `0x401F20`, `VERKEHR.md` §4c):** the top speed behind a car in front is `v_front + max(0, round(d) − 2) · k`. `d` is centre to centre (`AI_RouteDistExact` `0x40E860`). For traffic (flag `0x10`) this means: with any real gap faster than the car in front, even when touching (`d` ≈ 4.5 m → +0.33 m/s; more behind a bus with a larger `d`). There is no term that lets the follower fall back. In the original the swerving onto the oncoming lane (−12) hides the bug; with `Overtake = 0` the traffic stays behind and pushes.
- **Why the old LFSP fix (12.7b, `FollowGap = 12`) was not enough (code ✅):**
  - Target gap centre to centre without length: behind a bus (half length `+0x3B0` clearly above 2.25 m) only a few metres of gap remain at 12 m.
  - `AI_RouteDistExact` only computes exactly up to ±12 m, above that in 6 m sections: at `d` = 18 m the rule still allowed car in front +7.5 m/s, from ≤ 12 m at once only its speed. The follower must shed 7.5 m/s in one step; but the simplified physics brakes with a fixed deceleration (`AI_SimpleAccelerate` `0x408A50`, `[+0x1014]+0x80`), so it slides up.
  - Below the target gap the rule cut off negative additions: once it has run up, the follower stays at the car in front.
  - Side effect: the byte patch also applied to opponents and police (flags `0x28`), whose raise to at least +1 it switched off. The statement "traffic and police (0x28)" in `VERKEHR.md` §4c was wrong: `0x08` = opponent, `0x20` = police (`re/06-KI.md` §kind flags).
- **Fix (LFSP, 2026-11-12, built and installed, MD5 `fee8ffe9…`, old: `Game CD/lfsp.asi.vor-b31.bak`):** hook `0x402095` (`CMP ECX,1 / JNZ`, 5 bytes) → `TrafficFollowLimits`, continue at `0x402118`. Only for traffic:
  - Gap = |d| − own half length − half length of the car in front (both `+0x3B0`), so bumper to bumper.
  - Target = `FollowGap` (default 6 m) + `FollowTime`/10 s × own speed (default 1 s).
  - Above the target: `v_front + √(2 · a · (gap − target))`, a = half the brake deceleration from `[+0x1014]+0x80` (limited to 0.75–6). Below the target: `v_front − 0.5 · (target − gap)`, never below 0 (no reversing).
  - Second limit (B) in the ratio k_B/k_A as in the game. Opponents and police compute exactly as the game again.
  - Log: the first 3 cases (with `[Traffic] Measure = 1` 8) as `Verkehr Abstand: halbe Laengen …` (now in English) in `lfsp.log`.
- **Still open / second candidate:** `AI_CheckLaneChangeBlocked` `0x402BE0` sets the target speed to at least 6.67 m/s when a lane change is due and the car in front in the own lane is slower than 10 m/s. If the change does not happen, this can push a standing car in front. Not patched, only if the test shows it.
- **Game test 👤:** track with tunnel/stone wall (like the screenshot), traffic heavy. Expected: traffic keeps a visible gap (about 20 m at 50 km/h), also behind buses; after a jam it falls back instead of pushing. Counter test original: `FollowGap = 0` → cars run up again. `lfsp.log` must show the patch line for the traffic gap at `@00402095` and three traffic gap lines; the brake values there show whether `[+0x1014]+0x80` is in m/s² (plausible 2–10).

## 24. B32 – edge in the sky at the top and bottom (reported 2026-11-14)

👤 With the free camera you see a clear edge at the top (the sky texture fades out) and at the bottom the hard end of the sea texture with corners; above and below a flat colour. Stronger after pressing F12 once: the colour then does not match at all (another blue).

- **Cause (code ✅, `re/02-RENDERER.md` §3.7):** the sky dome is only a band around the horizon. What it does not cover shows the clear colour of the view: `R_View_SetCamera(view, Sky_GetClearColor(Sky_gColorEntryPtr))`, a **flat** colour from the sky colour table (2 colour keys per time of day, mixed), not the edge colour of the dome. From the normal driver view the edge lies outside the picture, with the freecam not. F12 (`Sky_RenderOff`) sets the colour pointer to entry 0 of the table → the clear colour comes from another set.
- **Choice of the way:** closing the band up to the poles would only be possible in the engine (dx11z gets finished screen corner points without a 3D position and without the grid structure; the dome comes in several calls with different textures). A single clear colour never fits the top **and** the bottom. So dx11z, in the picture: per column the edge colour of the sky above and below the band. Small effort, works on all tracks and also after F12.
- **Fix (dx11z, 2026-11-15, `[Dx11] SkyEdgeFill`, default 1, 0 = original):**
  1. At a full clear: alpha of the clear colour = 1, remember the clear colour.
  2. Sky calls (as in the profile: depth compare ALWAYS, z ≥ 0.99, rhw < 0.05) right after the clear: the alpha channel keeps the **share of the clear colour** still in the pixel (alpha mix only with the destination factor: opaque → 0, normally mixed → × (1 − a), additive → stays).
  3. At the first call after that (world): copy the picture (MSAA resolved, once per frame), pass 1 (width × 2 pixels) looks per column from the top and the bottom for the first fully covered pixel and takes the sky colour two pixels further in. Pass 2 (full screen, only reads the copy, no MSAA read) replaces the clear colour share: colour + (edge colour − clear colour) × share. Above the band the upper edge colour, below it the lower one, gaps in between mixed. So the fade at the top ends in the sky's own colour, at the bottom the sea continues, the corners disappear.
  - Columns without any sky (camera steeply up/down) stay as in the original. Rear view mirror unchanged (own clear only in its part).
  - Built and installed 2026-11-15 (`Game CD/drivers/dx11z.dll`, old in `Game CD/_backup/himmel-kante/`, there also `nfs5_enhanced.ini` before the new key). Shader checked with d3dcompiler_47 (ps_4_0).
  - Note: the build also contains the water changes running at the same time and not committed (9.14b) from `driver.cpp`/`shaders.h`.
- **Game test 👤 (open):** Côte d'Azur (sea, dusk as with F11), freecam, tilt the camera slowly up and down. Expected: no hard edge above the sky, change into an even sky colour; at the bottom sea colour up to the screen edge, no corners. Then F12: the edge stays gone (the colour comes from the sky, not from the table). Counter test `SkyEdgeFill = 0`. Watch for flicker at the band edge when turning fast, stripes above the sun and the fps. Log `dx11z.log`: `Config SkyEdgeFill 1`.
- **Improvement 2026-11-15 (game test 👤: vertical stripes 1–3 px in the filled area, always at the bottom above the water, at the top after F12; thin bright line at the band edge):**
  - Edge colour per column now the mean of 8 rows (2…9 pixels inside the band) instead of 1 pixel, then an own pass (width × 2) with a mean over ±12 columns (at 2560 width, scaled, min. 4); the edge row stays per column.
  - Soft seam: ±6 rows (at 1440, min. 3) around the nearer edge are blended to the edge colour (fully at the edge, 0 at 6 px). Covers the bright fringe of the sky texture (filtered texels at the alpha edge, see B4) and MSAA mixed pixels.
  - Particles (rain) are not yet in the picture at the pass: they are world calls and come after the sky. Stars/sun as additive sky layers do not lower the clear colour share and do not count as an edge, but go into the averaged colour.
  - Built 02:13; the game was running, the locked DLL was moved to `_backup/himmel-kante/dx11z.dll.v1` (545 280 B, so no longer my first build 539 136 B, probably a build of the water session in between), the new DLL applies from the next start. Original DLL before B32: `_backup/himmel-kante/dx11z.dll`.
  - Game test 2 👤 (open): as above, plus: no more stripes over the water, no stripes at the top after F12, no bright line at the band edge (maybe a slightly softer change over 6 px).
- **Game test 2 👤 (2026-11-15):** stripes gone, but above the clouds still a step (brighter and flatter above, another light blue below, straight/slightly curved like a band edge), although the user built a fade into the sky texture → probably not the alpha edge of the texture, but another layer, vertex colour/fog at the edge or a wrongly measured fill colour. Measure first.
  - **Debug `SkyEdgeFill = 2` (removed since 2026-11-22, see INI-formats.md §6) (build 14:08, old DLL `_backup/himmel-kante/dx11z.dll.v2`):** fill in red (brightness = replaced share of the clear colour, bright red = pure fill), soft seam green, found edge row blue. Every 10 s the sky calls of one frame in `dx11z.log` (`SkyEdge draw n: texture, size, blend, alpha test, fog, corners, y range, ARGB/UV of the top and bottom corner, vertex alpha, fog factor`, then `SkyEdge: n sky draws, clear …`).
  - Evaluation: if the visible step lies **on** the blue line → the fill colour does not fit (c). If it lies **inside** the sky (under red/green) → step in the sky itself (a/b), the log then shows the layer that ends there.
- **Measurement `SkyEdgeFill = 2` 👤 (Côte d'Azur, dusk, rain):** normal (Sky_RenderOn) no red, after F12 everything red at the top, seam and edge follow the band → detection correct, but in the normal case no clear colour is visible. Log (`dx11z.log`, `SkyEdge draw`): **2 sky calls** per frame:
  - Call 0: **without texture**, opaque (blend off, alpha test on), all corners vertex colour `FFBCD0DE` = (188, 208, 222), no fog, 250–500 corners, covers the whole picture. That is the flat area above the band (drops with F12, so a layer without material bit 0x80).
  - Call 1: the band, texture `3170E0C5` 1024² **ARGB1555** (atlas, according to the M3T dump), SrcAlpha/InvSrcAlpha, vertex colour white, top edge at v ≈ 0.505 (row 517).
  - Texture dump `Game CD/drivers/m3t_3170E0C5_1024x1024.bmp`: the stripe starts at row 512; rows 512–519 = (189, **214**, 222), from 520 (189, **206**, 222), above it (≤ 511) another dark stripe. 1555 has green in steps of 8: the 208 of the flat area cannot be shown → the edge is either brighter/more turquoise (214) or darker (206). That is the 2–3 px bright line (3 texel rows, enlarged) at the polygon edge; the user's fade is also rounded to these steps when loaded as 1555. No fog, no vertex alpha involved.
- **Fix v4 (build 14:18, old DLL `_backup/himmel-kante/dx11z.dll.v3`):** if the first sky call is an opaque area without texture with a single vertex colour, it counts as the clear colour (alpha 1 again). The shader takes the clear colour per column from the picture itself (top or bottom pixel with full share, else the remembered one), so a darkened/tinted area fits too. So fill (band edge colour instead of area colour) and soft seam (±6 px) also apply in the normal case; the 1555 line is blended into the edge. The log line now shows `(flat 1)` for the area.
  - Game test 3 👤 (open): same scene, `SkyEdgeFill = 1`. Expected: no bright line and no step above the clouds, even at the top. Counter test `SkyEdgeFill = 2`: now red at the top also without F12. Watch: at the top a slightly different blue than before (band edge colour instead of (188,208,222)), change between cloud band and area.
- **Report 👤 2026-11-18 (screenshot):** under the band, depending on the camera angle, still a **dark blue** field (≈ (0, 10, 35)), next to it the fill in sea colour. The field has vertical sides, reaches down to the bottom screen edge and lies **over** the lower part of the band (top edge about at eye height, ≈ picture centre). It cannot be the fill: that only changes pixels with a clear colour share, not opaque band pixels. So something draws after it (world) or a sky call over the band. Not clear what.
  - **Measure build 22:22 (old DLL `_backup/himmel-kante/dx11z.dll.v4`):** the distance measurement (`lfsp.ini [World] DistanceKey`, Insert) now also takes calls without depth test (up to 160) and writes one line per call: `SKY` (BatchIsSky), z, depth test/compare, ARGB at the probe point, fog on/factor/colour, corners, SkyEdge state (2 = sky running, 3 = fill already done).
  - Game test 👤 (open): same place, press Insert, crosshair 2 s in the dark field, then 2 s in the sea colour next to it. `dx11z.log` → `Distance probe draws`. Counter test `SkyEdgeFill = 2` (field red = fill, else drawn).
  - **Measurement 👤 2026-11-19:** with `SkyEdgeFill = 2` everything under the band is bright red (pure clear colour share), so the field is **not** drawn. Log: the flat area (call 0, (188, 208, 222)) only covers the upper part depending on the view angle (`y 0..435`, `0..722` …), under the band lies the real clear colour (0.416 0.525 0.600 = (106, 134, 153)).
  - **Cause ✅:** `ClearOf(x)` took the **top** pixel first as the clear colour of the column. If the area reaches the top, the bottom computed fill + (clear colour − area colour) ≈ fill − 75 → dark blue, only in the columns where the area lies at the top (vertical sides).
  - **Fix v5a (build 2026-11-19 21:20, old DLL `_backup/himmel-kante/dx11z.dll.v5`):** a pixel with a full clear colour share is its own base colour (result = fill colour). Partly covered pixels take the clear colour of their side: above the middle between the edges the top pixel, below it the bottom pixel of the column (else the remembered clear colour); the same for the edge search (pass 1) per side.
  - Game test 👤 2026-11-19 ✅: dark blue field gone. Commit LHedit 86b2921 (only B32: SkyEdgeFill incl. SkyEdgeBlend; the measurement extension stays uncommitted with the distance measurement).
- **Game test 3 👤:** much better, hard step gone; at the polygon edge of the cloud band a fine, slightly brighter line remains (~1 px, with kinks), below it a narrow, slightly brighter area. Fits the 1555 rows 512–519 (green 214), which lie about 9 picture rows **inside** the band at the enlargement of the band (~250 texels to ~800 px): the old seam (±6 px around the edge) only reached them halfway.
- **Fix v5 (build 2026-11-19 21:27, old DLL `_backup/himmel-kante/dx11z.dll.v4`, the game was running → DLL moved, applies from restart):** uneven seam: outside still 6 px (at 1440), inside new `[Dx11] SkyEdgeBlend` (default 12 px at 1440, 0 = only outside, max. 64), gradient with an S curve (smoothstep); fully edge colour at the edge, MSAA mixed pixels outside lie in the outer seam. Key in both INIs.
  - Game test 4 👤 (open): same scene. No line, no brighter stripe at the band. If something remains: try `SkyEdgeBlend = 20`; if the cloud band looks too soft/washed out at the top: 8.
  - Game test 4 👤 2026-11-22: fine line at the cloud band gone ✅. **Rest:** the change from the sky texture to the flat area is still quite visible. Ideas (not built): `SkyEdgeBlend` much wider (30–60 px at 1440, the limit in the code today is 64) or a softer gradient over more rows (e.g. edge colour averaged from several rows, flatter gradient than smoothstep).

## 25. B33 – shore edge at dusk, short headlights of opponents and traffic (reported 2026-11-19)

### 25.1 Shore edge ◐
- **Picture 👤:** dusk, dark water, diagonal polygon edge: shore area darker/greyer on the left, water more bluish with reflection on the right. Hardly visible by day.
- **Cause (code, ◐ without measurement):** `[Water] WaterEvenColour = 1` gives all water corners (`28A6F8AA`) the running **mean** of their game colours (`driver.cpp`, draw path after `IsWaterTexture`). The game brightens the water in a circle around the car; at dusk/night that is (probably) the own headlight. This circle raises the mean, the whole water surface gets brighter than its surroundings. The shore textures (`63B3CF44`, `A1C11FBF`) keep the game colours of the corners (darker) → jump at the polygon edge. By day the circle is small against the ambient light. Reflection and tint already blend in softly through the shore weighting (1 − alpha, averaged over 24 px); EdgeFade only concerns water against sky, not the shore.
- **Fix (dx11z, 2026-11-19):** `WaterEvenColour = 2` (new default): instead of the mean the **base brightness** = mean of the darkest quarter of the corners per draw call (brightness 2R+5G+B), still smoothed. 1 = old mean, 0 = original. Limit: close to the car, where the game brightens the shore itself, the shore can now be brighter than the water.

### 25.2 Headlights of opponents and traffic too short
- **Cause (code ✅):** `CollectCarLights` only took cars in a fixed radius of 100 around the camera (`reach2 = 100²`). Opponents shone with the game's light map (range like the own light, no own value), traffic with 0.5 of it (`TrafficHeadlightRange`).
- **Fix (dx11z, 2026-11-19):** `[Lights] HeadlightsOpponentsRange = 1.5` (0.25–4): stretches the forward axis of the light space of the opponents, as before only for traffic (the lamp start stays). `TrafficHeadlightRange` now counts as a share of it, default 1.0 (so 1.5 like opponents). `[Lights] CarLightRadius = 250` (50–1000) instead of a fixed 100. Light culling computes in the stretched light space and adapts. Cost: more cars in the radius → more active lights (at most `MaxCarLights` 16, one map lookup per pixel per light); log every 600 frames "Car lights: … active on average (limit …, reach 250 …)". If the frame rate drops `CarLightRadius` 150 or `MaxCarLights` 8.
- **Installed:** `Game CD/drivers/dx11z.dll` MD5 `10a748a8…` (with all open changes of the sources), before `Game CD/_backup/ufer-licht/dx11z.dll.vor-ufer-licht`. `lfsp.ini` (config and Game CD) changed: `HeadlightsOpponentsRange = 1.5` new, `TrafficHeadlightRange` 0.5 → 1.0, `CarLightRadius = 250` new, `WaterEvenColour` 1 → 2.
- **Result 👤 2026-11-19:** headlights ✅ confirmed: range of opponents/traffic better, fps still good. Shore: good in general, but at the place of the screenshot (dusk, diagonal edge shore/water) as before ◐. The log does not show whether this shore area is one of the `ShoreTextures`: the probe (`[World] DistanceKey = INSERT`, textures under the mouse pointer) only ran once, at the sky.
- **Next 👤 test shore:** at the place in the game press `Insert`, hold the mouse pointer 2 s on the dark shore area left of the edge, then 2 s on the water right of it, `Insert` again. Quit the game, send `Game CD/drivers/dx11z.log`. The lines "Distance probe draws … in drawing order" name per area the texture hash, `water`/`shore` and the corner colour (ARGB). If `shore` is missing, the hash belongs into `[Water] ShoreTextures`; if the corner colours differ in brightness, it is the water colour (WaterEvenColour).
- **Measurement 👤 2026-11-19 (probe `Insert`, picture centre 1280/720):** shore area = `A1C11FBF` (`shore`, alpha mid 0.43) ✅ in `ShoreTextures`; corner colour shore **`8A625C`** (warm, bright), water `28A6F8AA` **`443C53`/`4C4156`** (cool, dark). At dusk the shore is about twice as bright and reddish as the water; the half transparent water part of the shore texture is coloured with the warm shore light, the water next to it with the dark water light → edge. By day both light colours are almost white. WaterEvenColour 2 rather made the water darker, so no improvement at this place.
- **Fix 2 (dx11z, 2026-11-19):** `[Water] ShoreWaterLight = 1` (0–1, 0 = off): in the scene shader the transparent part of a shore texture (after `ShoreFade`) gets the light colour of the water: `diffuse = lerp(diffuse, water colour, ShoreWaterLight × (1 − alpha))`; the opaque ground keeps its light. Water colour = running colour of `WaterEvenColour` (only with 1 or 2), passed in `g_Test.z` (RGB packed) / `g_Test.w`. Shader checked with `fxc`. Installed 2026-11-19 together with B34 fix 4 (`dx11z.dll` MD5 `29f33d55…`, before `_backup/ufer-licht/dx11z.dll.vor-ufer2`).
- **👤 test fix 2:** the same place at dusk: change shore → water without a bright, reddish edge; the shore ground itself stays the same. Counter test `ShoreWaterLight = 0`.
  - Game test 👤 2026-11-22: better, but the edge is still visible. The user suspects an error in the original map (shore texture/geometry) that cannot be fixed by script. **Shore part closed: improved, rest probably the original map.**
- **👤 test:** (1) track with water at the shore at dusk (e.g. Côte d'Azur, time dusk): edge shore/water hardly visible any more? Compare `WaterEvenColour = 1`. (2) Night race with opponents and traffic: light cones of the others reach further, cars further away already shine; compare fps (log line "Car lights").

## 26. B34 – grille field on the blue race car with a bright block pattern (reported 2026-11-19)

- **Picture 👤:** garage/workshop lift, blue prototype with a flat bonnet (GT1). The triangular field behind the side window (grille/air intake) shows a coarse, bright mosaic of white, light blue and purple. The window next to it is normally dark.
- **Evidence (dx11z.log 2026-11-19, garage):** after the blue paint `6D2F4C16` (`00387A`) the car draws part 27/0 with texture `BDEEB74A`, 64×64, 4 triangles, `alpha 32..224 share 0.579` (AlphaEdgeFix line). That is a grille/net texture with mostly half transparent texels. The car reflection (`CarReflBatch`, pass 0x50) takes it like paint. The shader reflects opaque and half opaque pixels (glass only applies below the glass threshold), the tiny texture is strongly enlarged and reflects the bright garage lamps → block pattern. ◐: without a debug picture, matched through part, size and alpha share.
- **Fix (dx11z, 2026-11-19):** `[CarReflections] SkipAlphaMid = 0.3` (0–1, 0 = off): textures whose share of half transparent texels is at least this large get no reflection (not with `Glass = 1`). Paint pages lie at 0 %. BC compressed HD textures have no measured value and stay untouched. Log once per texture: `texture … part …/… left out, N% half transparent (… B34)`. Built, `Game CD/_backup/b34/dx11z.dll.neu` (MD5 `4fca9b25…`), install after the game ends (DLL locked), backup before `dx11z.dll.vor-b34`. Key in both `lfsp.ini`.
- **Addendum 👤 2026-11-19 (2nd picture, at an angle from above):** only one half of the triangle reflects (bright, striped), the half towards the window is dark, the border like a triangle edge. The paint/cloth split per triangle only applies to `MatteParts`, part 27 is not one of them. More likely: the field is the rear side window (part 35/47). Glass is detected per pixel through alpha; if part of the window lies on opaque texels of the paint page, that half reflects like paint. ◐ (part number in the log still to be confirmed).
- **Fix 2 (dx11z, 2026-11-19):** `[CarReflections] GlassParts = 35,47,48`: as long as `Glass = 0`, these parts get no reflection as a whole. Log once per part: `glass part …/… texture … left out (GlassParts, B34)`. `SkipAlphaMid` stays as well. Rebuilt, `Game CD/_backup/b34/dx11z.dll.neu` (MD5 `9b28eaa4…`), install after the game ends.
- **Feedback 👤 2026-11-19:** glass without any reflection looks unrealistic.
- **Fix 3 (dx11z, 2026-11-19):** glass parts (`GlassParts = 35,47,48`) now reflect evenly as a whole **as glass**: no alpha threshold (`g_Glass.x = -1`, id −2 in `CarReflPending::m_GlassRef`, own draw group), own strength `[CarReflections] GlassStrength = 0.35` (flat view, 0 = glass parts without reflection) and `GlassReflectance = 0.06` (straight view), Fresnel exponent 5, no HighlightBoost, no ClearCoat, no paint classification. `SkipAlphaMid` stays for grilles. Log once per part: `glass part …/… texture … reflected as glass (GlassParts, B34)`. Installed `Game CD/drivers/dx11z.dll` MD5 `6e6fcad9…` (from all current sources), before `Game CD/_backup/b34/dx11z.dll.vor-b34` (MD5 `320a0663…`). Key in both `lfsp.ini`.
- **Result 👤 2026-11-19 ✅:** "glass and vent panel look good now": field evenly dark with a light, smooth reflection, mosaic gone.
- **Addendum 👤 2026-11-19:** the large side window does not reflect at all (interior clearly visible, no reflection), the vent panel lightly. Log: glass parts are detected (`glass part 35/0 … reflected as glass`), but their textures then fall out through `SkipAlphaMid`, because glass is half transparent almost everywhere: e.g. `DBAE5953` 256² part 35 100 %, `4BE49C65` part 47 56 %, `7EDFCE9C`/`ADC36988`/`BDEEB74A` part 35 ~60 %.
- **Fix 4 (dx11z, 2026-11-19):** glass parts (`GlassParts`) are exempt from the `SkipAlphaMid` filter. The glass reflection (strength 0.35 flat / 0.06 straight) is laid over the drawn window with this opacity, the interior stays visible. Fully transparent texels (below the alpha test limit) stay left out. Installed together with `ShoreWaterLight` (B33): `Game CD/drivers/dx11z.dll` MD5 `29f33d55…`, before `Game CD/_backup/ufer-licht/dx11z.dll.vor-ufer2`.
- **👤 test fix 4:** garage, GT1 from the side: a subtle reflection on the large side window (green wall, lamps), interior still well visible; vent panel unchanged. Too strong/weak: `GlassStrength` 0.2–0.5.
- **Finding 👤 2026-11-19 (build `29f33d55`):** no window reflects, on no car (also before B34). Cause (code): the glass parts 35/47/48 arrive in pass 0x50 or 0x10 and are drawn (log "reflected as glass"). But the opacity was `GlassStrength × Fresnel(F0 = GlassReflectance, exponent 5)` = 0.35 × 0.06 … ≈ 2–3 % at usual angles, so invisible. (Pass 0x80 is only driver/hands, no windows.)
- **Fix 5 (dx11z, 2026-11-19):** glass opacity = `GlassStrength × (F0 + (1 − F0) × (1 − cos)^3)` with F0 = `GlassReflectance / GlassStrength`: so `GlassReflectance` (new 0.12) straight from the front, `GlassStrength` (new 0.5) at a flat view, soft change (exponent 3). Log per car and glass part: `car <object> glass part …/… texture … reflected as glass (… B34)`. Built `Game CD/_backup/b35/dx11z.dll.neu` (MD5 `41a740c7…`), install after the game ends, backup before `_backup/b35/dx11z.dll.vor-b35`.
- **👤 test fix 5:** any car in the race and in the garage: a visible, subtle reflection on front and side windows (rock wall, sky), clearer at a flat view; driver/steering wheel still well visible. Too strong: `GlassStrength` 0.35 / `GlassReflectance` 0.08.
- **👤 test:** garage, blue GT1 from the side: the field behind the window shows the grille as in the original, no bright mosaic. Log: line "left out … B34" with `BDEEB74A`. Counter test `SkipAlphaMid = 0`. Other cars: paint shines unchanged.

- **👤 2026-11-22:** car windows shine on no car, also not with the glass fix.
  - Code/log: the glass parts 35/47/48 land in the reflection pass ("reflected as glass", all cars), are not in `MatteParts` and hang on the sky like the paint (`SkyHold`). But: on many cars the front and rear windows are no own glass parts. The rear window is part 50 (`BackWindow`, in `996.crp`), the roof glass inside 54; both were missing in `GlassParts`. The windscreen mostly sits as half transparent pixels in the paint texture of a body part. The shader cut these pixels off as "glass" (texture alpha × vertex alpha < 0.95, not reflected with `Glass = 0`). So the largest windows never reflected. Also glass parts had no highlights (`HighlightBoost` 0), so the reflection on a dark interior looked dull.
  - **Fix:** half transparent pixels of blended paint parts now reflect like glass (strength `GlassStrength`, straight share `GlassReflectance`, Fresnel exponent 3, no clear coat) instead of being cut off (`GlassStrength 0` = cut off as before). `GlassParts` default `35,47,48,50,54`. Glass parts get the highlights like the paint. Shader: `g_Glass.z/w` (constants[50]/[51]).
  - Built together with AO `Fill`: MD5 `65b2a148…`. Porsche.exe was running → ready as `Game CD/_backup/b34-glas/dx11z.dll.neu-glas-fill` (installed is `19eb99c7…`, back it up first). Both `lfsp.ini` extended.
  - **Game test:** windscreen, rear window and side windows on opponents and on the own car (chase camera): sky and bright surroundings should shine visibly in them, stronger at flat angles. If it is too strong: lower `GlassStrength`/`GlassReflectance`. If a window stays matte: Insert on the window, hold at least 1 s; the log names part and result.

- **Follow-up bug 👤 2026-11-23 (glass fix of 2026-11-22):** door handle, edge of the tail light and edge of the side marker on the red 996 reflect too strongly, above all in the garage.
- **Cause (code + textures of all 44 cars, not measured in the game):** the glass fix treated every paint pixel with alpha < 0.95 as glass. On the paint pages these are mostly the soft edges of cut-out parts (handle `hand`, lamps `li*`/`lit*`, stickers). The real windows, however, lie in the own texture `glas` (`glass.fsh`, 64×64, alpha mostly 128, frame 255) on body parts. `SkipAlphaMid` left this texture out completely (log: "64x64 part 1/0 left out, 61 %"), so the windows got no reflection at all on this path.
- **Fix 6 (dx11z, 2026-11-23):** new detection `Texture::m_GlassPage`: at least 45 % of the texels with alpha 96–176 and under 2 % fully transparent. Over all 44 models this only hits `glas` (on 42 cars; `f901` and `postship` have no hit). This texture now reflects as glass, also on body parts, its opaque frame does not. On all other textures half transparent pixels are cut off again as before the glass fix. No new switch, `GlassStrength`/`GlassReflectance` unchanged. Shader checked with `fxc`. Ready: `Game CD/_backup/b34-glas/dx11z.dll.neu-glasseite` (MD5 `2dc145b9…`), installed before: `dx11z.dll.vor-glasseite` (`4323ca83…`).
- **👤 test fix 6:** red 996 in the garage: door handle and lamp edges without a bright ring. Front, rear and side windows shine, the rubber frame does not. Because the windows only now really reflect, the strength may feel different than before (`GlassStrength`).

- **👤 2026-11-23 (tested with the installed build `4323ca83…`, so still without fix 6):** headlights and tail lights reflect, the windows still do not.
- **Finding (log + code):** the window draws arrive in `CarReflBatch` (pass 50, blend 5/6). The outer windows lie with the texture `glas` on body parts (e.g. 0/0, 1/0, 7/0) and were dropped by `SkipAlphaMid` (log "64x64 part 1/0 left out, 61 %"). Only the `GlassParts` were reflected; they probably lie behind the outer window, which writes depth, and so stay invisible (not measured). Fix 6 fixes both: `glas` also reflects on body parts, lamp edges no longer.
- **Build with log line (2026-11-23):** `Game CD/_backup/b34-glas/dx11z.dll.neu-fenster` (MD5 `c7bc21a0…`), fix 6 plus the log line "is a glass texture, reflected as glass". Porsche.exe was running, not installed.
- **If the windows stay empty after that:** hold Insert for 1 s each on windscreen, side window and rear window, then evaluate `drivers/dx11z.log` (lines "car pass … part …: reflected as glass").

- **Measurement 👤 2026-11-23 (build `f9aaa5db`, `_backup/b34-glas/dx11z.log.messung-fenster`):** windows still do not shine, door handle and lamp edges keep the bright ring. Each window is drawn twice with the same corners: `DB5878E5` (glass), then `DBAE5953` (second layer). (Added 2026-12-25: this second layer is the game's own shine picture `carcmn.fsh` `SPC3`, see §43.)
- **Finding windows (code + log):** the reflection arrives: `CarReflDrawPending` draws it at the end of the car call, so after both layers; depth `LESS_EQUAL`, later draws at the place lie behind it. It is only invisible by the numbers: opacity from the front 0.5 × 0.24 = 12 %, sky (fog colour 0.49) and bright interior window are about equally bright, the mix changes the picture by 0–15 of 255.
- **Finding ring:** the shape of ring and bar = alpha mask of the texture `hand` (part 40 `Handle`). Part 40 and the lamps 19/21 are in no matte list and reflect like paint. Also parts without their own state were put into one batch with the neighbour and counted as its part. A probe exactly on the handle is missing in the log; the share of the original texture in the bright ring is not measured.
- **Fix 7 (dx11z, 2026-11-23):** (1) `[CarReflections] GlassSkyBoost = 3`: sky counts brighter on glass, the excess goes into the opacity (computed +22 to +69 of 255 instead of 0 to +20). (2) Each window only reflects once (second layer off). (3) `SkipParts = 19,20,21,40`: lamps and door handle without reflection. (4) Glass and SkipParts parts get their own batches. `GlassStrength`/`GlassReflectance` unchanged. Shader checked with `fxc`. Ready: `_backup/b34-glas/dx11z.dll.neu-fenster2` (MD5 `91ba0365…`), state before `dx11z.dll.vor-fenster2` (`f9aaa5db…`). Not tested in the game.
- **👤 test fix 7:** red 996: windows show a bright sky shimmer. If the ring stays: set `Reflections = 0`. If it is still there, it is the original texture; otherwise Insert 1 s exactly on the ring. The side marker can lie on another part: also Insert.

- **Check picture 👤 2026-11-23 (`[CarReflections] Debug = 2`):** the paint shows the reflection opaque, the windows still show the interior in all 5 pictures. So the reflection does not arrive on glass at all; the fixes through filters and strength could not solve that.
  - **Cause in the code:** the depth offset for headlight cones (`projected_candidate`, upstream `caaa305`, DepthBias −8) applies to every blended draw with exactly one 64×64 texture. The window textures (`DB5878E5` etc.) are 64×64. So the window lies in the depth buffer a tiny bit in front of the reflection (without offset, LESS_EQUAL), the reflection fails. The same for the second glass layer `DBAE5953` (256×256, without offset).
  - **Fix:** `projected_candidate` only outside R3DCarLOD::Draw (`m_CarLodMask == 0`). Build `09bcfd74…` installed, before `_backup/b34-glas/dx11z.dll.vor-tiefenfix`. **Confirmed in the game 👤 2026-11-23:** in the check picture the windows now show the reflection, from inside the windscreen stays see-through.
  - **Newly visible 👤 2026-11-23:** in the cockpit view the interior reflects as well (dashboard, door panel). The inside view draws through pass 10/40 (log: pass 10 about 23 600 reflected draws, hardly any matte parts). Measurement 👤 (`_backup/b34-glas/dx11z.log.messung-cockpit`): dashboard, door and A pillar are parts 24, 26, 29, 33, 44 on the interior texture `DEF1B2A7`, all in `MatteParts`, still "reflected".
  - **Cause:** body part 1 uses a corner of `DEF1B2A7` (log: "paint texture DEF1B2A7 (body)"). So the interior texture counts as a paint page, its colours as paint colours, and the paint split of the matte parts lets almost everything shine (e.g. part 24: 235 of 257 triangles). Before this line it said "0 of … reflected" there each time.
  - **Fix (build `c30b2a5d…`, ready as `_backup/b34-glas/dx11z.dll.neu-innenraum`):** a texture that matte parts use more than the body does not count as paint for these parts. Roofs 37/41 keep the split (B28). Log: "is mostly interior".
  - **Regression of this fix 👤 2026-11-23:** red paint triangle on the 356 in the garage (check picture). The rule classed the real paint page of the 356 `9C3CA8D3` as interior (body 220, matte parts 277 triangles), so the paint triangles of parts 23/44 stayed without reflection. Which part exactly the triangle is was not measured.
  - **Fix 2 (build `7f26b198…`, ready as `_backup/b34-glas/dx11z.dll.neu-innenraum2`):** interior page = texture on which a pure interior part (9, 24–26, 28–30, 43, 45, 46, 49, 56, 59) has at least 60 triangles. Checked against 13 saved logs: of 40 paint pages only `DEF1B2A7` hits (up to 257 triangles), on all others such a part has at most 20. Log: "is the interior page". **Interior confirmed in the game 👤 2026-11-23** (no longer reflects). `[CarReflections] Debug` back to 0.
  - **Correction on the red triangle:** it stayed with fix 2 as well. Measurement in the race (`_backup/b34-glas/dx11z.log.messung-dreieck`): part **37/1**, texture `CCA073D1`. The distance measurement only writes the normal line for kept triangles, here it is missing: the triangle was classed "no paint" by the paint split of the roof part (64 of 87 triangles kept). Part 37 was always exempt from the interior rule, so the guess "regression through the interior fix" was wrong for this triangle. Why it falls out (cells, colour compare) is not measured.
  - Measuring tool in the menu: the crosshair stops at 640×480 (screenshot 500/375 at 2000 px width = 640/480 at 2560×1440); the game limits the mouse position (`Sys_MouseSetPos`), the limit itself is not read out.
  - **Open separately (B36):** upwards the reflection only reads one edge row of the sky picture, so the colour jumps with the camera (pink/turquoise of the texture `3170E0C5`). Wish 👤: the surroundings should always reflect → lookup by direction instead of screen row.
  - **Sky rebuilt by direction (2026-11-23, build `2850b0ad…`, `[CarReflections] SkyByDirection = 1`):** dx11z reads the game's horizon ring (`SkyHorizon`, last layer of `Sky_Current` `0x627E48`: 16 segments, position `+0x2C`, UV `+0x34`, colours `+0x3C`), detects its texture by the UV of the sky draws and draws it once into a 512×256 panorama (x = direction around the horizon, y = height of the direction; above it the flat sky colour, softly blended). `CAR_REFLECT` looks up there with the real reflection direction in world axes (`g_EnvX/Y/Z`). Ground and directions inside the picture still come from the picture as before. Shader checked with fxc, **not yet tested in the game**. Before: `Game CD/_backup/himmel-richtung/`. Log: "sky panorama built".
  - **Game test 👤 2026-11-23 (Cinematic, a few cm difference):** windscreen once opaque white, once fine. Measurement `_backup/himmel-richtung/dx11z.log.messung-scheibe`: same direction (facing 0.55, upward +0.85). The log shows the panorama alternating with the colour above the band `BCD0DE` and `6A8699`: the flat sky plane is not drawn in every view, then the code fell back to the clear colour.
    - Recomputed with the shader formula: `BCD0DE` gives 100 % coverage (highlight and `GlassSkyBoost` 3 multiply), `6A8699` 28 %. This fits both pictures.
    - **Fix (build `51c11648…`, installed, before `_backup/himmel-richtung/dx11z.dll.vor-glasfix`):** the colour of the plane is kept per sky; on glass the highlight no longer counts for the sky share; `GlassSkyBoost` 3 → 2 (both `lfsp.ini`). By the numbers 27 % coverage at `BCD0DE`. **Confirmed in the game 👤 2026-11-23** (window even, sky by direction fits).
  - Not solved yet: tunnels (the sky still reflects there), side/down directions outside the picture (picture mean; plan 9.15k rear view map).

## 27. B35 – AO filter 2: streaks and bright halos (reported 2026-11-19)

- **Settings 👤:** AO on, quality High, half shading rate (checkerboard) on, radius 1.893 growing with distance, strength 1.0, fade 0.333, filter 2, check picture "shadow only". Picture: long, smeared, wavy stripes across road and ground, soft bright halos around trees.
- **Cause (code `shaders::AO` `FilterAt`, ◐ without a comparison picture):** filter 1/2 is a linear regression "occlusion over depth" per 4×4 block (pass 2 shifted, in the ApplyPS). (1) The variance of the depth only had the fixed lower limit 2⁻³⁰. On flat, far ground the (ReShade linearised) depth hardly changes in the block, the slope became huge and amplified the noise along the depth contour lines → wavy bands in the view direction. The result was not limited → overshoots as bright halos at depth edges (trees). (2) With the checkerboard the skipped half keeps occlusion **and** depth of the last frame without reprojection; the regression mixed them in → dragged structures when moving. There is no other temporal part beyond that.
- **Fix (dx11z, 2026-11-19):** with the checkerboard, pass 1 only takes the half computed in this frame (parity = frame counter). Variance lower limit relative to the depth: max(1e-4 × mean depth², old limit), so on flat surfaces the filter works like smoothing. Result limited to the minimum/maximum of the values used. Shader checked with `fxc`. Built, `Game CD/_backup/ao-b35/dx11z.dll.neu` (MD5 `86ba85ab…`, also contains glass fix 5 and the 356 rear), install after the game ends, backup before `_backup/ao-b35/dx11z.dll.vor-b35`.
- **Addendum 👤 2026-11-19 (circled):** meant is a sloped bank between two trees: many short, thin, dark, parallel strokes at regular spacing (like stair steps), between them single bright pixels.
- **Cause 2 (code, ◐):** depth quantisation. The AO shader reads the D24 depth (through `PackStencil` in R32_FLOAT, the value stays 24 bit). One step in w is w²/n × 2⁻²⁴ (at w = 300 a few centimetres); sloped, farther surfaces become terraces. The normal from the direct neighbours (±1 px) followed the steps, the nearest samples (1–2 px) saw every step edge as a horizon, and the only lift was `p × 0.996` along the view ray (hardly lifts on surfaces seen flat) → dashed lines along the surface.
- **Fix 2 (dx11z `shaders::AO` MainPS, 2026-11-19):** normal = mean of the ±1 and ±2 pixel neighbours (`NormalAt(…, step)`), so smoothed over the steps. Samples from the point lifted by 3 depth quanta (3 × w²/n × 2⁻²⁴) along the normal (normal offset). Built together with fix 1 (filter), checked with `fxc`, `Game CD/_backup/ao-b35/dx11z.dll.neu` (MD5 `b24b0d76…`, also contains glass fix 5 and the 356 rear), install after the game ends.
- **👤 test fix 2:** the same bank, same settings, check picture: surface smooth and bright, no dashed lines. If strokes remain, try half shading rate off and filter 0 to narrow it down, and report.
- **👤 test:** same settings, check picture on, road with trees, once standing, once driving. Expected: no long wavy stripes, no bright halos around trees. To narrow down if something remains: (a) half shading rate off, (b) filter 1, (c) filter 0 – note each time whether the streaks stay. If they stay with filter 0 and without checkerboard, it is the AO computation itself (normals/radius), not the filter.
- **AO levels simplified (👤 wish 2026-11-20):** instead of 7 MXAO levels (Low 2×2 … IDGAF 8×20) only **Low** 2×4, **Medium** 2×10, **High** 4×14 (slices × samples per side → 16 / 40 / 112 depth reads per pixel, half per frame with the checkerboard). New key `[AmbientOcclusion] Quality` 0–2; if it is missing, the old `SampleQuality` is mapped (0/1 → Low, 2 → Medium, 3–6 → High); the menu saves `Quality` and deletes `SampleQuality`. Both `lfsp.ini` changed (2 → `Quality = 1`). Installed `Game CD/drivers/dx11z.dll` MD5 `c3ca7aee…`, before `Game CD/_backup/ao-stufen/dx11z.dll.vor-ao-stufen` (`b24b0d76…`).
- **Facets on the road (👤 2026-11-20, AO check picture):** large sloped, triangular bright/dark areas, one grey value per road triangle with a hard jump at the edges; cars fine. Cause: the road is made of flat triangles tilted a few degrees against each other. The radius (`SampleRadius` 1.8 with `IncreaseRadiusWithDistance` → 5 % of the picture width) reaches over several triangles; each sees its neighbours just above its own plane and so gets its own even occlusion (stronger with `Amount = 2`). Not a depth problem: z = 1 − n·rhw is flat over the triangle. Fix: `[AmbientOcclusion] AngleBias` (degrees, 0–30, default 10, like the angle bias of HBAO): the horizon of each sample is moved towards the surface by this angle; flatter bumps occlude nothing, steep ones (cars, walls, kerbs) only lose this angle. Menu: ambient occlusion → "angle threshold". Constant g_Method.w (constants[39]). Built MD5 `4ce68ed0…`; the game was running, so ready as `Game CD/_backup/ao-b35/dx11z.dll.neu-anglebias`, installed DLL backed up as `dx11z.dll.vor-anglebias` (`23fb89d3…`).

- **Game test 👤 2026-11-22:** `AngleBias` – the triangles on the road are gone ✅.
- **Fill "Exact" (👤 wish 2026-11-22):** with GT-VBAO (`Method 1`) the shadow under the cars was thinner than with MXAO; the light came through flat between car floor and road (assumed thickness `log(1+radius)/3` ≈ 0.2 m at 1 m radius). New `[AmbientOcclusion] Fill` (0–1, default 0.35, menu "fill near (Exact)"): occluders closer than half the radius count up to 1 + 4 × Fill thicker, farther ones normal (no halos around objects in front of a far background). Only works with "Exact". Constant `g_Apply.y`.

## 28. B36 – paint reflection switches to matte at once (reported 2026-11-20)

- **Picture:** red 996, glossy close up, matte a tiny bit further away (same size in the picture, same geometry).
- **Checked and ruled out:** in dx11z there is no distance limit for the car reflection (`MinSize = 0`, the size limit of 65536 vertices is never reached). The pass mask (0x50 body, 0x80 driver) does not depend on the distance. LOD: in `996.crp` the body parts are the same in LOD 0 and LOD 1 (layer 1/2: DoorOut 0, HoodOut 34, TrunkOut 16, Skirts 4/5, same vertex counts); only from LOD 2 (layer 3) the body differs (SkirtS part 3 instead of door/bonnet). None of these parts is in `MatteParts`. So LOD 0↔1 cannot remove the gloss; LOD 2 only comes far away (LFSP `LodMeasure`: opponents change 0→1 at ~105 m).
- **Cause (likely ◐):** `[CarReflections] Sky = 1` takes the sky picture of the water reflection. It only exists while water is in the picture (`CarSkyImageUsable`: at most 2 frames old). If it is missing, the paint takes the flat fog colour upwards. The sky is bright and strongly raises the highlights with `HighlightBoost 3.4` / `HighlightThreshold 0.69`; the fog colour lies below the threshold. If a rest of water at the screen edge comes into or goes out of the picture (a few cm of camera movement), the paint jumps between glossy and matte in one frame.
- **Fix:** `[CarReflections] SkyHold` (seconds, default 2, 0 = as before): the last sky picture stays in use that long, then it blends into the fog colour in 0.75 s (and back in the same way). Shader CAR_REFLECT: `g_SkyColour.w` 1…2 = share of the sky picture. Log: "Car reflections: sky image gone, held / back (flip …, B36)" at every change (at most 200 lines), to match with the moment of the change.
- **Installed:** `Game CD/drivers/dx11z.dll` MD5 `20f5d4a3…` (also contains AO `AngleBias`), before `Game CD/_backup/b36/dx11z.dll.vor-b36` (`4ce68ed0…`). Both `lfsp.ini`: `SkyHold = 2`.
- **Game test:** drive to the same place. The paint should no longer jump; at most get a bit more matte slowly over almost a second when the water is out of the picture for longer than 2 s. If the jump stays and the log has no "sky image" line at the same time → then it is not the sky (next step: measure log per car with LOD and reflected triangles). Counter test without a rebuild: in the dx11z menu switch "real sky" off for the car reflection → if it no longer jumps then, the sky is confirmed.

- **Correction 👤 2026-11-20:** the gloss disappeared when **coming closer** (picture 24 further away glossy, picture 25 closer matte).
  - Checked: in the shader CAR_REFLECT there is no near or distance limit, no fading by depth/distance, and clear coat/HighlightBoost do not depend on the distance. The paint detection does not work with mip levels. LOD 1→0 when coming closer: the outer skin of the 996 is the same in layers 1 and 2 (see above), only interior, driver, DoorIn etc. are added (all in `MatteParts`).
  - Finding from the user's distance measurement (`dx11z.log`, "Distance probe", d ≈ 10 m): the matte paint is texture `CDACD3D1` (blend 5/6, vertex alpha FF, 459 vertices). This texture appears in no line of the car reflection and also not in the M3T texture list, so it was only created late (content hash; the game repaints the paint page on damage, `Car_TexParts::Paint`). What the reflection does with it is not in the log because of the line limit (300).
  - A candidate the code allows: paint is cut away in the shader where texture alpha × vertex alpha is below 0.95 (glass detection for blended parts). If the repainted page had an alpha just below 1, the whole paint would be "glass" and matte.
  - **Measure build** `dx11z.dll` MD5 `4890996d…` (installed, before `_backup/b36/dx11z.dll.vor-b36-messung` = `20f5d4a3…`): the distance measurement (Insert) now writes for each car part under the mouse pointer the pass, part, smallest texture alpha and the result of the car reflection ("reflected", "matte part", "SkipAlphaMid", "other blend" …) with the glass threshold.
  - **Test:** measure the opponent once further away (glossy) and once close (matte) with Insert, hold the mouse pointer at least 1 s on the paint each time.

- **Evaluation of measurement 1 (👤 2026-11-20, `_backup/b36/dx11z.log.b36-messung`):** far (glossy) and close (matte) both give part 1/0 for the paint, texture `5AD564D3`, vertex alpha FF, result **"reflected"** (glass threshold 0.95). So the reflection is drawn in both cases; part detection, matte lists, SkipAlphaMid and blend are ruled out.
  - Distance at the measured point d = 14.1 m in both cases. According to LFSP `LodMeasure` the cars in this session change between LOD 0 and 1 at about 14–17 m. The body batch has 459 vertices close, 486 far → **when turning matte the model changes to LOD 0**. In the picture only the upward facing surfaces change (bonnet, roof), not the sides. So something flips that only affects the reflection upwards: the normal of the LOD 0 bonnet, the "up" of the car (from the matrix of the last drawn part) or the lookup above the screen edge (only fog colour there instead of sky).
  - **Measure build 2** `dx11z.dll` MD5 `ac0af2a5…` (installed, before `_backup/b36/dx11z.dll.vor-b36-messung2` = `87fba8b2…`): for the measured paint point the distance measurement now also writes the normal, up vector, normal·up, reflection direction, upward share and the position of the picture lookup (|value| > 1 = above the picture).

- **Evaluation of measurement 2 (👤 2026-11-20, `_backup/b36/dx11z.log.b36-messung2`), cause ✅:** bonnet = part 0/0, texture `BC4EFF87`, "reflected" both times. Normal (·up +0.96…0.98), up vector, reflection direction (upward share +0.35…0.59) are practically the same close and far; the lookup lies far above the picture both times (y −5…−10), so in the "sky". The difference is made by the "sky image" lines: before the matte measurement the water was out of the picture for longer than the 2 s `SkyHold` ("gone, held"), before the glossy one the sky picture was just "back". Close/far and LOD only happened at the same time.
  - **In simple words:** bonnet and roof reflect the sky. dx11z only has a real sky picture while there is water somewhere in the picture; otherwise it takes the grey fog colour, and that is too dark for highlights. When the water disappears from the picture, the paint turns matte.
  - **Fix:** `[CarReflections] SkyHold` default now **−1** = keep the last sky picture until the end of the race (the menu deletes it, as does a newly created sky picture); a number = seconds to hold and fade out softly, 0 = as before. Both `lfsp.ini`: `SkyHold = -1`. Rest: until water was in the picture for the first time in the race there is no sky picture yet (fog colour as before); an own sky pass without water would be the next step.
  - Built MD5 `a433bc88…` (contains the measure output of the distance measurement, it only runs with Insert). Porsche.exe was running → ready as `Game CD/_backup/b36/dx11z.dll.neu-skyhold`; installed is currently `dc7db25a…` (from another session) – back it up before swapping.
  - **Installed 👤 2026-11-20** (before `_backup/b36/dx11z.dll.vor-skyhold`). User: "fits for now" (2026-11-22).
  - **Later options (👤 2026-11-22 put back):**
    - Sky directly from the sky draws (flat quad = sky colour, cloud band `3170E0C5`) as an own reflection sky sphere. Then there would always be a sky, also before the first water.
    - Tunnel: with SkyHold a car in a tunnel probably still reflects the held sky, the tunnel ceiling lies outside the picture. The game has car env entries per track section with a tunnel marker and own tunnel pictures (dx11z only reads them for the log, "Car env section … tunnel"). Idea: in a tunnel section take the game's tunnel picture instead of the sky, softly blended.

- B28 (red 356, 👤 2026-11-22): roof stays matte, rear shines again ✅ (entry in §22).

## 29. B37 – faces of dented car parts missing depending on the camera angle (reported 2026-11-25)

**Symptom:** red 996 (player, `lfsp.log` flags 0x105) with front damage: parts of the front bumper and of the roof/windscreen are missing depending on the view angle, ground behind.

**Measurement (dx11z distance probe, `dx11z.log` ~lines 5261–5405):** `ProbeBatch` tests every triangle without a winding check. At the hole places (e.g. 1536/1048, 1642/1058, 1670/1070) only ground `50412476` and car shadow `2CE6CAD8`; right next to them part 5/1 or 39/0. → The faces do not reach dx11z at all (no GPU culling, no Z problem, `ForceTwoSided` without effect).

**Cause (code ✅):**
- `LayerTransformCoords::Apply` `0x448F80` / `LayerTransformIndexCoords::Apply` `0x449390`: software backface culling per face, `dot(n, camera in object space) − d < 0` → dropped. n, d from the stream `0x246E0001` ("$n", 16 bytes per face), fixed in the `.crp` (`996.crp`: 1070 sections, e.g. `-0.096 0.015 -0.995 | 2.225`).
- `R3DCarLOD::ApplyDamage` `0x43E390` only writes positions (buffer part+0x40), the planes stay those of the intact model.
- `R3DCarLOD::Draw` at `0x43CBC9…0x43CC04`: the stream is only detached when `(part+0x50 ≠ 0 and FRONT_END ≠ 0) or TINYCAR (description+0x518)`. Part+0x50 only with zone damage > 25, reset at each ApplyDamage call and only set for changed zones (`0x43E41A`/`0x43E587`), the only reader is `0x43CBC9`.
- Applied damage per zone: `R3DCar+0x6A8` float[10] (`R3DCar::UpdateDamage` `0x438230`).

**Fix (nfs5_enhanced, `src/subsystems/car_fixes/damage_cull.cpp`, 2026-11-26):** `nfs5_enhanced.ini [CarFixes] DamageCullFix` (original bug → nfs5_enhanced, 👤 wish; first built as an LFSP module, removed again). Independent of `[CarFixes] Enabled`.
- `1`: `0x43CBD1` `A1 ? ? ? ? 85 C0 75 19` → `EB 20 90 90 90` (the game's menu rule also in the race; depends on the unreliable part+0x50).
- `2` (default): 17 bytes from `0x43CBC9` → `push [ebp-0x28]; call CarIsDamaged; add esp,4; test eax,eax; jne 0x43CBF3` (stream off), else 2 NOP in `0x43CBDA` (TINYCAR check). Without inline assembler, relative call (also runs when moved). CarIsDamaged: any `R3DCar+0x6A8[i] > 0`.
- Log `nfs5_enhanced.log`: `Byte patch DamageCullFix 2 (damaged cars) at 0043CBC9, 17 bytes`, `DamageCullFix 2: active`, at the first dented car `DamageCullFix: car … damaged`. Installed 2026-11-26, `nfs5_enhanced.asi` MD5 `3b8668e56c820cb95ed12f0d0541a39d` (`lfsp.asi` again without the fix, `1783b336…`), backup `Game CD/_backup/schaden-culling/`.
- **Test 👤 2026-11-26 ✅:** mode 2, damaged 996 from above at an angle: bumper and front complete, no holes, no visible inner sides. Log: patch active, 6 damaged cars reported, player `0B6EBA98` with the largest zone damage **14.8** – below the threshold 25 of part+0x50, so mode 1 would not have repaired this car.
- **Open earlier (done by the test):** dx11z gets `cull 1` (D3D NONE) for some car parts, `cull 2` for others. If inner sides/back faces become visible without the plane test → force CULL_BACK for car parts in dx11z. B6 (flicker rear right) is probably the same cause.

## 30. B38 – rear of the opponent 356 A without reflection, only the engine lid reflects (reported 2026-11-26)

**Symptom:** light coloured 356 A (opponent "Swift", evening light) from behind: wings, rear panel and the area around the lid are evenly shaded and show no reflection. Only the engine lid reflects. Because it looks almost straight up into the bright zenith, it looks almost white. The first reading "only the lid too bright" was too narrow; corrected after a hint 👤 2026-11-26.

**Picture values (screenshot 471×299):** lid top ≈ (150,133,131). Rear panel below the lid and wings ≈ (125–131, 93–97, 83–88), almost the same over large areas (no reflection structure).

**Measurement (Insert, `dx11z.log` lines 3930–4030, pass 0x50):**
- **Part 41/2** (fixed roof, open variant, on the 356 with a painted rear, `LICHT.md` run 5, §22.2 regression) is the front most face at 4 of 5 probe points: 1696/696, 1608/634 (the only car part there), 1376/674, 1366/702. Result each time **"matte part (MatteParts)"**.
- 41/2 also uses the texture `2746EA94`. Body parts 0/0 and 1/0 carry the same texture with the result "reflected". So 41/2 lies on the paint page (painted rear), not only on cloth.
- **Part 16/0** (rear lid outside) at 1386/708: "reflected". Normal·up +0.87, reflection direction up +0.83, lookup above the picture → sky path. Part 16 is not in `MatteParts`.
- Flat sky plane (zenith) of this scene: `BCD0DE` (probe 1608/634, brightness ≈ 0.80).
- There are no decision lines (`matte solid part …`) for `F82C5BBF`/`2746EA94`, because they only appeared after the 300 line limit.

**Cause (◐, code + data; which of the two ways is not in the log):**
- `MatteSolid = 41` (B28 fix 4, `CarReflBatch`): in part 41 a triangle only shines when 3 of 4 samples of the texture cells have a channel spread ≥ 48. If there are no readable colours, the part also stays fully matte. Both cases give "matte part (MatteParts)".
- Paint colours `356a.clr` (color1 per section): ivory 252/255/242 (spread 13), white, blue-white 242/242/255 (13), beige-pink 211/181/167 (44). Every light colour of this car lies below 48. The pink in the picture mostly comes from the evening light (vertex colour `DF9BA5`).
- This is the limit of fix 4 already noted in §22.2 ("on black, grey, white or silver cars the rear in part 41 stays matte"). Here it applies to a light, low saturated paint.
- Why the lid looks so bright: it reflects the zenith `BCD0DE`. `HighlightBoost` (3.4 from 0.69) also boosts the sky on paint, only glass is exempt. Next to the matte rear this stands out twice.
- **In simple words:** on the opponent 356 the painted rear belongs to the roof part 41. dx11z only lets "clearly colourful" spots in it shine, so that the black cloth stays matte. A light paint (white, ivory, beige) does not count as colourful, so the whole rear stays matte. Only the engine lid is an own part and reflects.

**Counter test (👤, live with F5, `MatteSolid` is read on reload):** `MatteSolid =` (empty) in `Game CD/lfsp.ini`, F5. Then the rear shines again, but probably also the roof (the B28 bug comes back).

**Fix proposal (dx11z):** in `MatteSolid` parts a triangle also counts as paint when its colour is close to the **main colour of the body** (largest group of the paint cells of glossy parts, distance < 40) and this main colour is **light** (e.g. brightness > 0.35). That fits white, ivory and beige cars. Black and grey cloth lies far from a light main colour and stays matte. On black and dark grey cars the limit stays. Plus a measure line for part 41 in the distance measurement (spread and main colour at the measured triangle) and the `matte solid` line not behind the 300 line limit.
- Separately, if the lid still looks too bright afterwards: weaken the sky share of `HighlightBoost` on paint (live counter test: `HighlightThreshold = 0.85` + F5).

**Fix (dx11z, done 2026-11-27, `Driver::CarReflBatch`, branch `matte_solid`):**
- Main colour per paint page: largest colour group (steps of 16 per channel) of the cells that glossy parts of the same texture cover (`m_CarReflPaintCells`). Only valid with at least 32 covered cells and a group share of at least 10 %. Remembered per texture in `m_CarReflMainColours`, computed again when the covered cells change.
- "Light" = brightness (Rec. 709) of the main colour ≥ 96/255.
- A sample counts as paint when it is clearly colourful (spread ≥ 48, as before) **or**, with a light main colour, lies at a colour distance < 48 to it. A triangle still shines with 3 of 4 samples.
- Black and grey cloth lies far away from a light main colour and stays matte. On dark cars the old rule applies (limit as before).
- Log with its own limit (200 lines instead of the shared 300): `matte solid part T/V texture …: N of M triangles reflected as paint (a coloured, b like the light paint; main colour RRGGBB light|dark) (B28/B38)`.
- The distance measurement (Insert) now names the reason for matte `MatteSolid` parts: "colours not readable", "no coloured or light paint triangles" or "no coloured triangles (main colour dark or unknown)".
- Comment on `MatteSolid` in both `lfsp.ini` extended. No new setting.
- Built with `build-asi` (nmake, target `dx11z`), without warnings. Installed `Game CD/drivers/dx11z.dll` MD5 `d92b92bf…`, before `Game CD/_backup/b38/dx11z.dll.vor-b38` (`1bdf8922…`).
- **Limits:** a light cloth roof on an equally light car (e.g. beige cloth on beige paint) would shine as well. On dark cars the rear in part 41 stays matte.
- **👤 test:** race with the light 356 A as an opponent, from behind: wings and rear panel reflect like the sides, the black roof stays matte. Then check against a dark 356 opponent (roof matte). Log: line `matte solid part 41/2 … like the light paint; main colour … light`. If the rear stays matte, measure the rear with Insert; the probe names the reason.

## 31. B39 – steering wheel visible through body and glass at a distance (reported 2026-12-06)

**Symptom (👤, screenshot blue 356 at an angle from the front, a few dozen metres):** the steering wheel is visible through roof/body and window, not from close up.

**Checked and ruled out:**
- **LOD data (`work/car/356a/356a.crp.raw`, own reading of the `Atri`/`Base`/`tr`/`vt` entries):** part 46 (steering wheel) lies in layers 1–4 (= LOD 0–3), head byte 10 = `0x49` (pass bit 0x40, so with the body in pass 0x50, not in pass 0x80 like driver 9, arms 43, hands 56). Position and size after `tr` the same in all four layers (x 0.08…0.50, y 0.53…0.93, z −0.75…−0.17 m; layer 1: 261 points with scale 1.13, layers 2–4: 20 points with scale 39.37). So the steering wheel does not poke through a coarser body.
- **Draw path (`R3DObject::Draw` `0x444E00`):** outside view at LOD < 4 first pass 0x80 from layer `0x5CDB28[LOD]` = {1, 1, 1, 2, …} (driver/arms/hands from the finer layer), then pass 0x50 from the LOD layer, then wheels. The steering wheel comes from the same layer as the body.

**Cause (◐, code + calculation):**
- dx11z computes the game's depth offset (state 0x18, `R_StateBlock_SetDepthBias` `0x5379A0`) as a fixed value on z: `m_Z += v / 32768` (`Driver::PushVertex`).
- dx11z depth is z = 1 − n/w (n = 0.5 m chase cam, 0.15 m bonnet/cockpit; comment in `ApplyPipeline`). A fixed offset Δz moves a face by Δw = Δz · w²/n. For −10 units at n = 0.5: 6 cm at 10 m, 24 cm at 20 m, 55 cm at 30 m. The steering wheel lies about 25 cm under the roof and behind door/window and so comes to the front from about 20–30 m.
- The game knows the problem itself: it scales the glow of the lamps with 1/d² (`LICHT.md` §9.7, B23).
- Open: which offset the steering wheel really carries. The measure log of this build writes it (see below).

**Fix (dx11z, 2026-12-06, `Driver::PushVertex`):** `nfs5_enhanced.ini [Dx11] CarDepthBias` (metres, default 2, 0 = as before). Inside `R3DCarLOD::Draw` (hook `CarLodDrawHook`, now also installed without the car reflection; menu rooms excluded) the offset stays as the game set it up to this distance. Beyond it, it is scaled with (CarDepthBias/w)², so the shift stays the same in metres (at −10 units ≈ 2.4 mm). Lower limit a quarter unit (against flicker of decals far away, lesson from B23).
- Measure log, once per pass/part/value, at most 300 lines: `Car depth bias: pass PP part T/V bias N (B39, CarDepthBias 2.00 m)`; addition "raw draw, not applied" for raw draws (`DrawRaw`, no offset applies there).
- Built with `build-asi` (nmake, target `dx11z`), without warnings. Installed `Game CD/drivers/dx11z.dll` MD5 `3cc2bed7…` (contains B38), before `Game CD/_backup/b39/dx11z.dll.vor-b39` (`d92b92bf…`).
- **👤 test:** race against a 356 (or any car), look from 20–60 m at an angle from the front/side: no steering wheel through roof, door or window. From close up and in the cockpit decals, instruments, start numbers without flicker. Counter test `CarDepthBias = 0` (restart the game): steering wheel visible again. Log: lines `Car depth bias: pass 50 part 46/…`.
- **If the steering wheel stays:** if there is no line for part 46 in the log, it carries no offset, then the cause is another one (next step: Insert distance probe on the place, draw order and depth per part).

**Step 2: depth offset in the whole game (wish 👤 2026-12-06, "fix it in general"):**
- Not one formula for all: flat overlays (car shadow, light spots, tire marks) rather need a larger offset far away (the depth buffer inaccuracy also grows with d²; B21: the shadow flickers without offset; B22). Only parts *behind* a near face (interior) suffer. The glow already scales itself (1/d², `LampGlowMinBias`).
- **Measurement (dx11z, since 2026-12-06 only with `[Dx11] DepthBiasMeasure = 1`, also the part log above):** `Depth bias shift (B39): <kind>[ part T/V] texture HHHHHHHH bias N: X m at W m (near n m), applied Y m (…; cap 0.003 would allow Z m)`. Kind = world / car part / skid / lamp glow. One line per kind, texture and value, a new one only when the shift in metres doubles (at most 800 lines). Shift = |Δz| · w/(1 − z).
- **Glow detected:** calls of `Car_DrawLampGlow` `0x43CDD0` at `0x43DA77` and `0x43DD62` go through `LampGlowHook` (the glow draws at once through `R_DrawImmediateMesh`). Log `Lamp glow draws marked at 2 of 2 calls`.
- **Upper limit `nfs5_enhanced.ini [Dx11] DepthBiasCap`** (share of the distance, default 0 = off, proposal 0.003): |Δz| ≤ cap · (1 − z), so at most cap · w metres, like `SkidDepthBias`. No effect from close up, at 30 m at most 9 cm. Glow excluded; car parts first `CarDepthBias`, then the upper limit.
- Built (nmake, without warnings), installed MD5 `ed4093a1…`. Also contains the tire smoke panel (`DrawSmokeInfo`) of a parallel session (only through `[Debug] SmokeInfoKey`).
- **👤 steps:** (1) drive a race with `DepthBiasCap = 0` (day and night, opponents near and far, shadows, headlights), then save `Game CD/drivers/dx11z.log` → evaluate which kinds/textures have large shifts far away. (2) `DepthBiasCap = 0.003`, restart: watch for flicker of shadows, light spots, decals and glows.

## 32. B40 – quick race menu: vertical line and gap in the arc (reported 2026-12-06)

- **Symptom (👤):** in the overlay of the quick race menu (not in the 3D garage) a dark vertical line 1 render pixel wide at screen x ≈ 1162 (game x 383, y 0 … ≈ 107); also a small gap in the arc to the right below "location setup…".
- **Structure:** overlay = `FEData/Layouts/screenempty.lay`, 14 tiles from `FEData/Art/CnstLyr.fsh` (flags `flip` 1 = horizontal, 2 = vertical, 3 = both). Tile 1 (64×112) mirrored at x 320 … 384, tile 0 (256×256) mirrored from x 384. Put together from the `.fsh`, the picture has neither a dark column nor a gap at the seam → not an error of the texture itself.
- **Measurement `[Dx11] MenuSpriteMeasure = 1`** (dx11z, 2026-12-06, log `MenuSprite tex …`, dumps `Game CD/drivers/menu_*.tga`): menu 640×480, render 1920×1440 (factor 3). Overlay tiles with **clamp (3/3), point filter (1/1/1)**, alpha test on, blend 5/6. The tiles lie in atlas pages of the game (tile 1 in `02742C36` at texel u 187 … 250, v 5 … 116; tile 0 alone in `15F0BCDC`).
  - Not mirrored (x 256.01 … 320.01): u 187.000 … 251.000.
  - **Mirrored (x 320.01 … 384.01): u 250.500 … 186.500**, the same for tile 0 mirrored 255.5 … −0.5 and vertically mirrored sprites (v 232.5 … 26.5). The game shifts the mirrored axis by ½ texel.
- **Cause of the line ✅:** the last render pixel of the mirrored tile 1 has its centre at game x 383.833 → u = 250.5 − 63.82 = 186.68 → texel **186**, transparent in the atlas (dump: columns 185/186 alpha 0, 187 … 250 content). The alpha test drops it; the overlay is missing there, the darker garage shows through. The two other render pixels of the same game column hit texel 187. The following tile 0 only starts at 384.01. Also with D3D7 pixel centres (integers) game pixel 384 would still hit u 186.51 → probably also a 1 game pixel gap in the original at 640×480 (not checked).
- **Gap in the arc ◐:** not yet matched to a draw; the right arc parts are also drawn mirrored (same ½ texel offset), match open.
- **Fix dx11z `[Dx11] MenuFlipFix = 1` (default 1, build 2026-12-06, `Driver::MenuFlipFix` in `Flush`):** only menu (`FRONT_END`), point filter (mag/min 1), pure quad batches (indices 0 1 2 0 2 3), axis aligned. If the texture coordinate falls along x or y and lies on .5 texel at all corners, it is shifted by +0.5 texel (mirrored then like not mirrored: 251 … 187). Log `MenuFlipFix: n mirrored menu quads …` at 1, 10, 100 … Key in `config/nfs5_enhanced.ini` and `Game CD/nfs5_enhanced.ini`. Installed `Game CD/drivers/dx11z.dll` (MD5 `496447af…`), old: `drivers/_backup/dx11z.dll.vor-b40-messung.dll`.
  - Recomputed with the atlas dump (point sampling at render pixel centres, factor 3): without the fix render pixel 1151 (= screen x 1162 in the screenshot) hits texel 186 (alpha 0), with the fix all 192 pixels hit texels 187 … 250, like the unmirrored tile.
  - **Improvement 1:** the first build never applied (log without `shifted`): the menu sends each picture as **two single triangles with six corners** (batch 12 corners/12 indices = 2 pictures), the check for groups of four did not fit. Now per triangle (axis aligned, right angled), shared corners shifted once (`m_MenuFlipMarks`). The measurement groups by six corners since then.
  - **👤 test 2026-12-06 ✅:** quick race menu: line and gap in the arc gone (so the gap was the same bug).
  - **Main menu (👤 2026-12-06):** a see-through vertical stripe in the outer grey oval bottom right. Overlay `ScreenMovieOval.lay`, parts from `MovieOval.fsh` (texture `A5ED93E8`). The bottom right part (x 320 … 551, `flip=3`) stayed at u 242.5 … 11.5: the game cuts the bottom parts at y = 480, the triangles have corners in the picture (`triangle left out (not axis aligned)` in the log). The last pixel before x = 551 hits texel 11 (transparent).
  - **👤 test 2026-12-12 ✅:** main menu with improvement 2: no see-through stripe in the grey oval bottom right any more (`screenshots/b40/b40_hauptmenue_oval_20261212.webp`). In the film itself fine bright lines are visible (vertical and horizontal, ending at the oval edge); whether they belong to the original is not checked (counter test `MenuFlipFix = 0`). **👤 2026-12-12: the lines belong to the film, intended.**
  - **Improvement 2:** cut triangles through their linear mapping: the coordinate falls 1 texel per game pixel along the axis, constant across it, texel + position at ½ (measured 250.5 + 320.01) → also +0.5 texel. 👤 test open.
- The switch `MenuSpriteMeasure` stays as a measurement (default 0).

**Result of the measure race (👤 2026-12-06, `DepthBiasCap = 0`, `CarDepthBias = 2`; "looks good in game", steering wheel no longer through the body):**
- **Steering wheel proven ✅:** `Car depth bias: pass 50 part 46/1 bias -3`. This confirms the cause from the calculation.
- **Fixed values (−10, −3, −2, −1, +1, +3, +5) only appear on car parts:** pass 50: headlights/lamps 19–22, decals 18/27/31 and part 0 each −3, part 40 −10, instruments 28 −1 / 29 −3 / 30 −2, interior 24/25 +3, boot 33 +5, door panel 44 +1, steering wheel 46/1 −3. Plus tire marks `FDE31DC5` with −10 (own fix `SkidDepthBias`, B22). Track/world: not a single fixed value.
- **Without the fix (raw values):** car parts up to 3–31 m shift at 120 m (bonnet camera, near plane 0.15 m); applied with `CarDepthBias` ≤ 0.78 m (lower limit ¼ unit).
- **Variable, scaled by the game itself by distance:** glow `E1FD7F61`/`10D45A01` (−6 to −221) and **car shadow `2CE6CAD8`** (−1 to −6361, 674 values, 681 of the 800 log lines). The shadow is pushed forward by about 0.9–1.45 m at every distance, so intentionally world constant like the glow.
- **Conclusion:** the bug "fixed offset grows with d²" only exists on car parts, and there it is fixed with `CarDepthBias`. `DepthBiasCap` would only still hit the shadow (at 5 m from 1.45 m to 1.6 cm, it would disappear into the road or flicker, see B21 `TestNoZBias`) and so stays **off (0)**.
- Log budget: 800 lines reached at log line 8647 of 9420, almost the whole session recorded.
- **Open (small):** the lower limit ¼ unit is still 0.77 m in metres with the bonnet camera at 120 m; a lower limit as a share of the distance would be better (e.g. 0.05 % · w ≈ 6 cm at 120 m). Bonnet camera, because its near plane is n = 0.15 m instead of 0.5 m: the same offset unit gives 3.3 times the metres there (shift = Δz · w²/n).
- **Done 2026-12-06:** measure log (part log and shift log) only with `[Dx11] DepthBiasMeasure = 1` (default 0, in both INIs).

## 33. B41 – side marker glow shines through the body (reported 2026-12-06)

- **Symptom (👤):** on the Porsche "Moby Dick" the white front side marker can be seen through the wing at an angle from the front. When the camera moves further to the left, it disappears.
- **Cause (disassembly `Car_DrawLampGlow` `0x43CDD0`, 2026-12-06): bug of the game, also in the original.**
  - **No occlusion test.** The glow (two sprites `CARG` and `SPIK`, loop `0x43D3DD`–`0x43D477`, plus an extra flare `0x451D60`) is drawn with the depth offset `round(−20000 × b × [[0x628130] + 0xC] / d²)` (`0x43D419`–`0x43D45C`, d² = `[ebp − 0x1C]` from `0x43D39F`). So at every distance it lies about the same way in metres in front of the lamp (B39: −6 to −221, same kind as the car shadow with 0.9 to 1.45 m) and so in front of the metal.
  - **Visibility only by angle** (`0x43D0BE`–`0x43D1A3`): the normal of the lamp n = cross(v20, v10) (entry `+0x20`, `+0x10`, transformed) is compared with the **view axis of the camera** (`[[0x628130] + 0x10] + 0x100`), not with the line from the camera to the lamp: b = min(−n·f, 1). Glow types 4 and 5 (table `0x5CD738`, byte +4 = 1; the code reads `[type·24 + 0x5CD73C]`) also compute (b − 0.95) × 20, so they are only visible almost head-on (cone of about ±17°). Types 0–3 (byte +4 = 0) shine in a cone up to about ±84°. *Corrected 2026-12-12: first it said "0, 2, 3 narrow, 1 wide" here; that was byte +5 instead of +4.* After that it is multiplied by the strength; at b ≤ 0.1 nothing is drawn.
  - **Share of the model:** direction and glow type (`+0x4C`) of the marker decide in which angle range it shines through. For headlights behind glass the bug does not stand out, for a marker on a curved flank it does.
  - The mod does not cause it: `LampGlowMinBias` (B23) only works far away, `CarDepthBias` (B39) not on the glow. Counter test 👤 with `[Detail] Enabled = 0` still pending.
  - Side finding (not checked): the mirrored lamp half (`0x43DAEA`–`0x43DB32`) turns v10 around completely (x, y, z) and only mirrors x for v20 and v30. Its normal is only exactly mirrored when v10.x = 0. So on slanted lamps the mirrored half may point in a slightly different direction.

### 33.1 Fix plan (dx11z, occlusion test per lamp)

**Goal:** the glow of a lamp is hidden when its centre (without the offset) is covered. This applies to all cars, and also when another car or the track covers the lamp (with the offset of about 1 m, glows today also shine through near walls and cars).

**Approach:** occlusion queries at the end of the main queue, evaluated in the next frame.
- At the end of the queue (`NoteQueueList`, change to list 0, fallback at the end of the frame `driver.cpp` ~2793) track, cars and glass are in the depth buffer, regardless of the order in which the game draws body and glow.
- Per lamp a small quad at the picture centre of the glow: depth z' = 1 − n/(w − tolerance) (n = `[[0x628130] + 0x10] + 0x18`, like `m_ReflNear`), depth test LESSEQUAL, no colour and no depth write, wrapped in a `D3D11_QUERY_OCCLUSION`.
- Results in a ring over 3 frames, `GetData` with `DONOTFLUSH`, never wait.
- Visibility v = samples that pass the test / (pixels × MSAA samples), smoothed over time per lamp. In the next frame the alpha (with additive blend also RGB) of the glow vertices is multiplied by v; at v = 0 nothing is drawn. Unknown lamp (first frame) → v = 1, so as before.
- No shader reads of the MSAA depth buffer (rule `game-render-setup`).
- **Dropped:** predication in the same frame (depends on the order, only on/off, no fade in). Reading the depth in the shader (would need a copy of the 8× MSAA depth buffer every frame). Making the offset smaller (the black quads from B23 would come back).

**Steps:**
1. **Measure build B41a** (`[Dx11] LampGlowMeasure = 1`):
   - Naked thunk at both calls (`0x43DA77`, `0x43DD62`) instead of the old `LampGlowHook`. On entry it reads EBX (LOD object, model = `[ebx + 4]`) and EBP (original entry of the lamp, also for the mirrored call; the argument `lamp` points to a copy on the stack there and is no good as a key). Key = (model, entry, call site, view).
   - Log: glows per frame, whether the keys are unique and stable, lamp number (`[entry + 0x44] + 0xC`), type `+0x4C`, quads per glow, whether `0x451D60` draws inside the hook or later, blend state, queue list at the time of drawing.
   - Tolerance test: three queries per lamp (0.05 / 0.15 / 0.40 m), log which levels pass, per model and lamp number. This gives the default for the tolerance.
2. **Implementation B41b:**
   - `PushVertex` collects the quads with centre (xy mean), z without offset and rhw while `m_LampGlowDraw` is set.
   - Queries at the end of the queue before `DrawReflections`/`DrawAmbientOcclusion`. The early return in `NoteQueueList` (only with reflection or AO) gets `m_ConfigLampGlowOcclusion` as a third condition.
   - v is applied at the flush of the glow vertices. Check that the water copy (`m_ReflLight`, 9.14a) gets the factor as well.
   - Rear view mirror without the test in the first version (v = 1).
   - INI `nfs5_enhanced.ini [Dx11]` (bug of the original): `LampGlowOcclusion` (0/1), `LampGlowOcclusionDepth` (tolerance in m, default from step 1, estimated 0.15), `LampGlowOcclusionSize` (edge length of the test quad in pixels at 1440p, about 3), `LampGlowOcclusionFade` (fade in time in ms, about 60).
3. **👤 test:** Moby Dick at the angle from the report. At night headlights, tail and brake lights, indicators of all cars, also pop-up headlights (944/928). Lamps behind other cars and behind track. Far around 100 m (no return of B23). Bonnet camera (n = 0.15 m) and cockpit.

**Risks:**
- The glass writes depth (B23). If the lamp centre lies deeper behind the glass than the tolerance (set back headlights), the glow disappears. Step 1 measures that per lamp.
- One frame delay (4 ms at 240 fps). The fade in smooths it.
- Cost: at most 8 cars × about 20 glows, so about 160 mini draws and queries per frame, negligible.

## 34. B42 – rear window of the opponents partly see-through (reported 2026-12-10)

**Symptom (👤, picture blue 356 from behind, ~5 m, snow):** in the rear window you see the interior at the top, at the bottom you see through the car onto the road.

**Finding (Insert distance probe, `drivers/dx11z.log` 2026-12-10, 6 probes on the rear window):**
- The window is part 54/0 (texture `E21B6565`, "reflected as glass"), pass 0x50, blending on **and depth write on** (`zw 1`). Part 7/0 (textures `7AC6D148`, `DBAE5953`) lies at the same depth on it.
- The window is drawn **in the middle of the pass**, parts behind it partly only afterwards. Example probe at 1682/1118: road `50412476` d 8.1 → **window d 4.9** → part 24/2 d 6.5 → part 12/0 d 6.9 → part 41/1 → part 7. Parts 24/2 and 12/0 lie 1.6–2 m behind the window and fail the depth test, because the window has already written its depth. Through the window you still see what was drawn before (road, sky, part 44/1 in the probes at 1724/1022, 1680/1038 and 1844/1288).
- This explains "partly": where the interior part came before the window, you see it, otherwise the road.

**Not proven:** whether the original game (same draw order and states) shows the same; whether dx11z changes the order when batching (not expected from the code, not checked).

**Game code (`R3DCarLOD__Draw` `0x43C830`):** two runs; in the second only meshes with bit 0x10000 in the first mesh word (for entries with flag +0x4C & 1). So the game knows a late run, but part 54 of the 356 is in the first.

**Fix (dx11z, 2026-12-10, `nfs5_enhanced.ini [Dx11] CarGlassLast = 1`):** in `Flush`, batches of blended glass parts (`[CarReflections] GlassParts`, blending on, depth write on, inside `R3DCarLOD::Draw` without menu room) are held back with their state (`m_D3D`, textures, part markers, finished vertices) (`CarGlassKeep`) and drawn in `EndCarLodDraw` before the car reflections (`CarGlassReplay`, then state back and `InvalidatePipeline`). `OnCarPart` ends the batch before each part change. Log: `Car glass last (B42): pass PP part T/V drawn at the end of its car (texture …)`, once per part. Built (nmake, without warnings), installed `drivers/dx11z.dll` MD5 `2f929108…`, before `_backup/b42/dx11z.dll.vor-b42` (`c1559b96…`).
- **👤 test 2026-12-10: problem stays** (picture: grey triangles bottom left/right, middle clear with interior, "as if a triangle were missing"). Log: glass parts 35/47/48/54 are moved. New finding from the probes of 10.12.: at four of five window points part 41/1 (`6A3D8785`, all texels half transparent, depth write) lies about 0.0002 in z **in front of** part 7 (`7AC6D148`, grey glass, alpha mid 0.61), e.g. 0.8983 against 0.8985 at 4.9 m; part 7 comes afterwards and fails the depth test. Where 41/1 does not lie (corners), part 7 is visible grey. **Guess, not proven:** the clear middle is the area of 41/1, the grey glass is missing there. Whether the gap comes from the depth offset (B39 scaling) or from the model is open. Tests: `CarDepthBias = 0`; `GlassParts` + 41; `DepthBiasMeasure = 1` (offset per part).
- **👤 test 2026-12-10:** problem still there, "as if a triangle is not rendered". Log: fix active (`Car glass last (B42)` for parts 35, 47, 48, 54).
- **Measurement 2 (Insert, `dx11z.log` 2026-12-10 21:03, opponent "Skid", 356 with paint `E3A0679A`):** the rear window is made of three layers on top of each other: part 7 with window texture `7AC6D148` (half transparent), part 7 with grille texture `DBAE5953` and glass part 54 (`E21B6565`), 54 corners each. At 1060/894 and 1160/794 all three are there (54 now last). At 1112/834, 1244/764 and 1372/823 (face sloped back and up, normal e.g. −0.01 +0.65 +0.76, interior parts 24/44/45 behind it) **no** window layer arrives, only part 7/41 with paint texture `E3A0679A` (has fully transparent texels). Which probe points 👤 set in the clear and in the bright part is not matched.
- **Measurement 3 (opponent "Swift", 356 A, window texture `752D60C0` in part 7, no part 54):** at all 7 points of the window part 7 with the window texture is there; the interior (24/26/28/33/45) comes before. According to the log nothing is missing there; the window is as transparent as its texture alpha.
- **Measurement 4 (Targa, 964, window texture `629D55D5` in part 7/1, 2026-12-10 21:08):** 👤 asks whether only the reflection is missing. Where the window texture arrives (1404/658, 1428/642, 1432/672), it is "reflected, glass ref 0.90": it reflects there. At 1234/614 only part 7/1 with paint texture `A0E16D96` arrives (27 corners, has fully transparent texels), no window layer; nothing can reflect there. **The corner count of the window layer changes per frame:** 51 corners (1404/658, 1428/642) against 54 corners (1432/672) on the same car, the same for the grille texture `DBAE5953` 51/54. So the game delivers 17 or 18 triangles of the window depending on the view: one triangle is dropped before dx11z. Part 48/0 (`E21B6565`, 1.2–1.6 m behind it, normal down/back) is another glass face (probably inside front/roof), not the rear window.
- **Guess (not proven):** on the first car a part of the window faces does not reach dx11z at all. That fits the plane test of the game (B37, `LayerTransformCoords::Apply`), which throws away faces against planes stored in the model, also on undamaged cars.
- **Counter test built (nfs5_enhanced, 2026-12-10):** `[CarFixes] DamageCullFix = 3` = no plane test for any car (test). Ready `_backup/b42/nfs5_enhanced.asi.modus3` (MD5 `30d48f10…`), installed is still `…vor-modus3` (game was running). If the window is complete with 3, the plane test is proven.
- **👤 2026-12-10:** with the original weather the bug is not visible, only with snow.
- **Code dx11z (`shaders.h`, car reflection, "Snow on the car" 15.3/w9):** snow lies on every upward facing face of the reflection draw, coverage k up to 0.9 (`slope = smoothstep(0.15; 0.95; up)`), **without an exception for glass**. The rear window has up ≈ +0.85 (measurements 2–4), so it gets almost full snow cover. **Reading (code + measurement, not cross checked in the picture):** the bright wedge is snow on the window; where the game does not deliver a window triangle (17 instead of 18, measurement 4), glass and so snow is missing → clear. Without snow the window is almost transparent, the missing triangle hardly stands out. Counter test: `lfsp.ini [Weather] CarSnow = 0`.
- **Orange car (original weather, paint `C6AA0072`, window `CD264510`, 2026-12-10 21:12):** at the bottom edge of the rear window (1414/823, 1314/778) no window layer, but part 41/2 (66 corners, normal back-down, e.g. +0.09 −0.35 +0.93) and part 7/0 with paint. Whether that is the shape of the model (vent slots) or a bug is open; counter test garage/menu and `CarGlassLast = 0`.
- **👤 2026-12-10:** in the garage the same car looks normal (rear window complete, frame, no paint in front of it); another 356 opponent ("Gearhead") shows paint over the bottom half of the rear window in the race. Question 👤: a cabrio part that is also drawn with a fixed roof?
- **Finding (log + `FENSTER-VERDECK.md` §6.5, task 8.3c):** yes, very likely part 41 = rigid roof. In the race the game takes another variant table than in the menu: 356_1 `[style2]` menu `41` off (0), race `41=1` or `41=2` ("open with painted rear"); already proven on 2026-10-25 that this variant "paints a part of the roof flat onto the paint". In the measurements part 41 lies exactly in the window plane: "Skid" 41/1 with cloth texture `6A3D8785` (= `cabrio.fsh`, `LICHT.md` run 5) at every window point at the same depth as the window; orange car 41/2 with paint at the bottom window edge (66 corners, normal back-down). For the player car LFSP replaces part 41 at race start since v8j (roof function 8.3c), not for opponents. Not checked: which part table coupé styles have in the menu (only 356_1 `[style2]` logged).
- **Cause proven (lfsp.log, code):** not the game, but LFSP "opponent roof" (`ApplyOpponentRoof`, `[General] OpponentRoofs`). Coupés have part 41 = −1 in the race (player 993 coupé: `41=-1`, "style without roof"); the check only skipped 0. Log: `Gegner-Verdeck: '356b' [style6] … geschlossen … Teil 41 -1 -> 1`, `'356_1' [style1] … offen … -1 -> 2`, `'944' [style6] … -1 -> 1` (now in English). So LFSP gave coupés the cabrio roof. **Fix (LFSP, 2026-12-10):** `race41 <= 0` → change nothing. Built `lfsp.asi` MD5 `51f589fb…`, installed 2026-12-10 (before `_backup/b42/lfsp.asi.vor-coupe`, `3213802a…`). Test 👤 open: 356 coupé opponent without paint/cloth over the rear window, log without `-1 ->`.
- **👤 2026-12-10 (picture red 356 cabrio "Swift", open):** the lowered roof shines. dx11z.log: `matte solid part 41/2 texture 93160073: 22 of 22 triangles reflected as paint (main colour 690700)` – whether that is the shiny spot (paint page of 41/2) or the cloth is not matched without an Insert probe on the roof (B28/B38, `MatteSolid = 41`).
- **👤 2026-12-10 (picture black 356 "Franky", roof closed):** whole rear matte. Fits the known limit of B28 fix 4 / B38 (`MatteSolid = 41`: in part 41 only triangles with colour spread ≥ 48 shine; black paint cannot be told from black cloth by this, §22.2). Not proven for this car (no Insert probe). Hint from lfsp.log: opponent roof sets part 41 `1 -> 2` and `3 -> 2` for 356a "closed" (closed = `[styleN]` value 2?), not checked.
- **Test 👤 2026-12-10 (through the main session):** "in the last 2 races no car with a matte rear". New: own car (green 356 B cabrio S-90, damaged) has a single too dark triangle on the rear lid left and right of the engine grille. lfsp.log: for the player `Teil 41 Variante 1 -> 0 (wie Menue)` (now in English), so part 41 is not drawn → not the matte rule of part 41. Cause open; candidates (not proven): normal of these triangles pointing the wrong way after damage (DamageCullFix 2 detaches the planes, dx11z aligns normals "by culling") → reflection points down. Next step: Insert on a dark and a normal neighbour triangle (line `normal … reflected … upward`).
- **Installed 2026-12-10:** `nfs5_enhanced.asi` with mode 3 (MD5 `30d48f10…`, ini still `DamageCullFix = 2`, behaves as before).
- **Fix 2 (dx11z, 2026-12-10, wish 👤 "no snow on glass"):** glass parts get snow amount 0 in the reflection draw (`constants[64]`), window texels of a glass texture on a body part (`glass_pixel`) skip the snow in the shader. Rain drops stay. fxc ps_4_0 checked, built without warnings, installed `drivers/dx11z.dll` MD5 `8c21669c…`, before `_backup/b42/dx11z.dll.glas-zuletzt` (`2f929108…`). The missing window triangle itself stays (cause open, counter test `DamageCullFix = 3`), but hardly stands out without snow. **Test 👤 open.**
- **Limit:** windscreens that are only half transparent pixels in the paint texture of a body part stay in their place.
- **👤 test:** 356 (and other cars) from behind and at an angle: rear window shows the interior, not the road; gloss on the window still there; interior in the cockpit unchanged. Counter test `CarGlassLast = 0` (restart the game). Insert probe: part 54 now comes after parts 24/12/41.
- **👤 drive 4 (2026-12-15, snow, 356s, picture `screenshots/fahrt4_20261215/b42_franky_heck_matt.webp`):** 6 of 7 opponents ok ✅ (rear window). Open: black 356 Speedster "Franky" with a matte rear lid; own car (turquoise, open) "seemingly partly matte" from the engine lid to the roof.
  - **Franky (◐ log):** `lfsp.log` opponent roof sets part 41 to 2 on four 356a/356b. Variant 2 is "open with painted rear" (§34 above): part 41 then carries the painted rear lid. `dx11z.log`: `matte solid part 41/2` with textures `174FD553`/`219ABDF6`, main colour `313131 dark`, **0 of 9 triangles reflected as paint**. That is the known limit of B28 fix 4 / B38 (`MatteSolid = 41`: only triangles with colour spread ≥ 48 shine; black/dark grey paint cannot be told from black cloth, §22.2). Texture ↔ Franky not proven by Insert.
  - **Odd (◐):** the line says "closed", but the picture shows Franky open. Whether variant 2 on the 356a Speedster is a closed roof at all is open (already noted as "not checked" on 2026-12-10).
  - **Own car (?):** for the player LFSP sets part 41 to 0 (`Variante 1 -> 0 (wie Menue)`, now in English), so part 41 is not drawn; the matte rule is ruled out. Probably it is the car snow on the upward facing faces (intended, brighter and more matte). Counter test without a build: `lfsp.ini [Weather] SnowDebug = 1` (snow share grey) or `CarSnow = 0`.
  - **Fix proposal Franky:** apply the matte rule for part 41 only to cloth texels instead of per triangle by colour spread: texels near the main paint colour of the car (which dx11z already knows, "main colour") shine also with dark paint; or exempt variant 2 (painted rear) from `MatteSolid` completely.
  - **Weighing (code, log, `.tpg`, 2026-12-15):** on the 356 the cloth of part 41 mostly comes on the own cloth texture `6A3D8785` (`cabrio.fsh`, 32×32; `356a.tpg` `file7`, `LICHT.md` run 5). Log drive 4: 41/2 with 22 triangles on the paint page `E778F4C0` plus 6 on `6A3D8785`, 41/1 with 22 plus 10. No glossy part covers cells of this texture, so there is no main colour there, it stays matte. **But:** in B28 (356 B, purple Speedster) cloth also lay on the paint page (scratched or dark, distance < 40 to shadow tones). So the texture alone does not separate safely. Exempting variant 2 completely does not separate either: according to `FENSTER-VERDECK.md` (finding 2026-10-25, section race start open) variant 2 paints a part of the roof flat onto the paint. Chosen: a narrow colour rule only for dark paint, switchable, with distances in the log.
  - **Fix (dx11z, 2026-12-15, package A, released 👤 2026-12-15):** if the main colour of the paint page is dark (not "light"), a triangle in `MatteSolid` parts also counts as paint when **all four** colour samples lie closer than `[CarReflections] MatteDarkDistance` to the main colour (RGB distance, default 20, 0 = off; light colours B38: 48 with 3 of 4). The paint page tints rear lid and body the same, cloth has its own colours. New key in `config/lfsp.ini` and `lfsp_defaults.h`; the installed `Game CD/lfsp.ini` does not have it yet, then 20 applies. Log once per part and texture: `matte solid part 41/2 texture … WxH: N of M triangles reflected as paint (… coloured, … like the light paint, … like the dark paint; main colour 313131 dark, distances to it a..b, limit 20) (B28/B38/B42)`. Here a..b is the smallest and largest distance of the triangles, per triangle the largest of its four samples.
  - Built and installed with B50 (§42): `Game CD/drivers/dx11z.dll` MD5 `63bd48c01c26de362975f5ce1e3b9a0b`, before `Game CD/_backup/paketA/dx11z.dll.vor-paketA`. **NOT tested.**
  - **Limit (not proven):** black cloth on the paint page of a black car can lie within 20 and then shine. Whether there are such cloth triangles shows in the log: if on a dark car lid and cloth triangles are not clearly apart in distance, lower `MatteDarkDistance` or set it to 0.
  - **Finding 2026-12-16 (code + game files) – the game knows the paint areas itself:** `R3DObject__LoadMirror` `0x443F60` puts the paint page together from the sub-pictures of `exterior.fsh` (in the `.crp`, position per sub-picture in the shape header). Each sub-picture comes through `Car_BlitShape` `0x444130`, tinted when the virtual method `+0x30` asks for it. The alpha of each source texel is a **colour mask**: `i = ((a + 1)·20) >> 8`. At i = 0, 10 or 20 (a = 0, ≈128, 255) the texel stays untinted. Otherwise the colour slot is `19 − i` (above 9: `18 − i`) from the colour table of the car (`this + 0x1C`, 18 entries from the package, `R3DCar__SetStyle`). Result = colour × red channel/256. The alpha of the finished page becomes 0 or 255, the mask is lost there.
    - Levels on the 356a (`work/car/356a/exterior`): 204 → slot 3 (main paint, 55–80 % of each area), 230 → 1, 179 → 5, 153 → 7, 166 → 6, 77 → 12; 255 and 0 untinted.
    - Roof: `top ` is fully tinted (hardtop), `top1`/`top2` have 32 % alpha 255 with colour **`242526`/`212122` = untinted cloth**. The tinted areas have grey value `D8`.
    - **Consequence for the fix of 15.12.:** on a black car paint lies at about colour × 0.85 (at `313131` about `29–31`), cloth at `21–26`. The distance is about 15–25, so **`MatteDarkDistance = 20` does not separate safely**: cloth on the paint page (356a `top1`/`top2`) can shine. Only the mask separates safely.
    - **General fix proposal:** dx11z hooks `Car_BlitShape` and writes a paint mask per page window along with it (slot per texel, untinted, transparent). After that it maps the mask to the uploaded page. With the mask, matte parts decide per triangle or per pixel; the colour and cell rules (B28, B38, B42) go away.
  - **Fix 2 "paint mask" (dx11z, 2026-12-16, package A2, wish 👤 "catch it earlier, separate in general"):**
    - **Mapping (✅ code):** `R3DObject__LoadTexPages` creates a window per page, fills it through the virtual method `+0x28` (`LoadMirror`) and passes it to `R_TexSlot_Bind` `0x447920` (call `0x442CBF`). In the menu it goes through `R_TexSlot_Upload` `0x4479F0` (call `0x44301D` in `ReloadTexPages`). After that the slot holds the texture object (`+0x18`), whose pool entry (`+8`) holds the pool pixels (`+0x18`). Exactly these pixels are later passed by the game to dx11z with `THRASH_tupdate(entry+0x10, entry+0x18, …)` (`Tex_SlotEvict` `0x554F60` and when binding a dirty texture). The upload is delayed (`Tex_MarkDirty`), so the mapping is fixed before. All car pages of the game files are shapes `0x7D` (32 bit); `0x7B` (8 bit with palette) are in `f901`, `fboxster`, `gt3`, `eas8`, those are evaluated too.
    - **Implementation:** new file `drivers/dx11/src/paint_mask.cpp/.h`. Hooks at `0x44407E`/`0x4440BA` (`Car_BlitShape` from `LoadMirror`) call the original and record the texel class per window (tinted, untinted, transparent, formula as in the game). Hooks at `0x442CBF`/`0x44301D` pass the mask (up to 256×256 cells, paint share per cell) on under the pool pixel pointer. `TextureUpdate` attaches it to the dx11z texture object. This also stays for damage pages with a new hash (B28) and for shrunk pages of the opponents (mask by UV). In `CarReflBatch`, in matte parts (`MatteParts`) a triangle is paint when 3 of 4 samples lie on cells with a paint share ≥ 0.5. `MatteSolid`, cell and colour rules only apply without a mask now. Glossy parts are unchanged.
    - **Switch** `lfsp.ini [CarReflections] PaintMask = 1` (0 = old rules, only read at game start); `MatteDarkDistance` default now **0** (rule of 15.12. off, does not separate safely).
    - **Log:** per page `Paint mask (B42): page WxH to pool pixels …, N blits (M tinted): paint x %, plain y %`; per texture `Paint mask (B42): texture … takes the mask of a WxH page`; per matte part `matte part 41/2 texture …: N of M triangles paint by the game's paint mask (B42)`; hooks `Car reflections: paint mask (B42) blits hooked at 2 of 2 calls, page bind hooked, page upload hooked`.
    - **Built 2026-12-16** (`bld.cmd`, without warnings, defaults 394 keys, 0 errors): `dx11z.dll` MD5 `97a7b25abd1aa725ec208058dfd02f34`, `lfsp.asi` `7943738b207942e4b3f90362d78b2fd1`. Both also contain package B2 (drops, not installed) and the other uncommitted packages. This build was not installed. **Installed** is the paint mask with the later build of package W1 (16.12. 11:14, from the same working tree): `dx11z.dll` `e52e57e33ff6038fb727f09f3586cab9`, `lfsp.asi` `779bcb0b50bfbea225b1277766ad9cc1` (backups before in `_backup/paketW1/` and `_backup/paketA2/*.vor-paketA2`). **NOT tested.**
    - **Not proven:** that every car page is made by `LoadMirror` (global pages like `cabrio.fsh` have no mask and stay with the old rules); that the pool pointer does not change until the upload (log: every paint page must have a line `takes the mask`).
    - **👤 test:** race with 356 opponents (black and coloured, open and closed) and a 356 as own car, also after damage: rear lid shines, cloth roof matte, interior matte. Save `dx11z.log`. Counter test `PaintMask = 0` (restart the game).
  - **👤 test:** race with a black or dark 356 Speedster/Cabrio as an opponent ("Franky"), from behind: rear lid shines like the wings, roof (open and closed) stays matte. Dark blue/dark red 356 with closed roof: cloth matte. Save `dx11z.log` (lines `matte solid part 41/…` with `like the dark paint` and `distances`). Counter test `MatteDarkDistance = 0`: lid matte again.

## 35. B43 – no snow on the bumper (reported 2026-12-10)

**Symptom (👤, picture red 911 from the front above, snow):** bonnet white, bumper and front without snow; hard edge between the two. In reality the front gets a lot of snow when driving.

**Cause (code):** the car snow in the shader `CAR_REFLECT` only depends on the upward slope (`smoothstep( 0.15, 0.95, dot( n, up ) )`); vertical faces like the bumper get nothing.

**Fix (dx11z, 2026-12-10, built, fxc checked, NOT tested in the game):** new constant `g_CarFront` (front of the car in view space = −z of the part from the model matrix, model z+ = rear according to `AUSPUFF.md`); faces pointing forward get snow `smoothstep( 0.2, 0.85, dot( n, front ) )` × `[Weather] CarSnowFront` (lfsp.ini, default 0.8), faces pointing down less. Constant buffer 432 → 448 bytes. Installed `drivers/dx11z.dll` MD5 `f9d45acf…`, before `_backup/b42/dx11z.dll.vor-frontschnee` (`8c21669c…`).
- **Not proven:** that −z of the part always points forward (derived from model space, not checked on screen). If the snow lies on the rear instead of the front, the sign is wrong.
- **✅ 👤 2026-12-10:** "snow looks good", snow lies on the front (so the sign of −z is proven).
- **👤 test:** snow race: bumper, front and headlights white, soft change to the bonnet; vertical rear without snow. `CarSnowFront = 0` = as before.

### 33.2 Measure build B41a (dx11z, 2026-12-10)

- **Built:** `dx11z.dll` MD5 `188c55b340ba3f13da411bdceec56dc2` (CMake target `dx11z\fast`; the full target currently stops at `lfsp_check_defaults`: `[Camera] TvSoundDistance` 3 in INI and LFSP, 4 in the table, not part of B41). Lies in `work/builds/b41a/`, **not installed** (game was running). Backup of the installed DLL: `Game CD/drivers/_backup/dx11z.dll.vor-b41a.dll` (`783a58ff…`). Switch `[Dx11] LampGlowMeasure`: installed INI 1, template 0.
- **Hook:** naked thunk `LampGlowThunk` at `0x43DA77`/`0x43DD62` remembers EBX (LOD, model `[ebx + 4]`) and EBP (entry of the lamp) and jumps into `LampGlowHook`. The call site comes from the return address. Lamp data is read from the entry (position +0, number `[+0x44] + 0xC` or `+0x4E` mirrored, flags `+0x48`, type `+0x4C`); for the mirrored call x is negated.
- **Collect:** `PushVertex` remembers per glow the vertices at the depth of the first vertex (centre of the sprites) and z, rhw and offset unchanged; vertices at another depth count as "other" (extra flare).
- **Test:** at the end of the queue (`NoteQueueList` before `DrawReflections`, fallback in `PageFlip`) per glow a 4×4 pixel quad with the CLEAR shader, LESSEQUAL, without writing, one occlusion query each for 5 depths: like the game (z + offset), lamp (z), 5 / 15 / 40 cm in front (z' = 1 − n/(w − t), n = (1 − z)·w). Results are fetched without waiting in the next frame.
- **Log (every 10 s, at most 3000 lines):**
  - `Lamp glow B41a: N frames, … glows per frame, … without vertex, … keys twice before one queue end, … probes not tested, … queries pending, … lamps known` (check of the keys).
  - Once per lamp: `Lamp glow B41a new: model … entry … call … lamp … type … flags … at x y z strength …, … vertices at the lamp depth + … other, blend …/… zwrite … zfunc …, queue list …`.
  - Per lamp and 10 s: `… draws (… main view), distance, shift (offset in m) | visible: game …%, lamp …%, 5 cm …%, 15 cm …%, 40 cm …% (share …)`.
- **Evaluation:** a side marker that shines through shows "game" visible, but "40 cm" covered. Headlights behind glass show which tolerance is needed so that they stay visible (smallest level with ~100 %).
- **👤 steps:** (1) quit the game, copy `work/builds/b41a/dx11z.dll` to `Game CD/drivers/`. (2) Moby Dick, night race with lights on: hold the camera about 20 s so that the white marker shines through the wing, then 20 s head-on/from the side without shining through. (3) A normal night race with opponents (headlights, tail and brake lights, indicators, a car with pop-up headlights), also opponents behind other cars. (4) Save `Game CD/drivers/dx11z.log`. Then `LampGlowMeasure = 0`.


### 33.3 Result of measure drive B41a (👤 2026-12-11, drive 2)

- **👤:** on the Moby Dick the side marker shines through the body, the **tire** however covers it. Night race with opponents and pop-up headlights without anything odd.
- **Log** (`dx11z.log` 2026-12-11 21:31, 1227 lines B41a, 0 double keys, 0 untested probes): side marker of the player car = type 4 at x 0.994 y 0.148 z 0.727, offset 0.05–0.60 m, distance 3.6–4.2 m. In all four 10 s blocks: **game, lamp, 5, 15 and 40 cm each 100 % visible**.
- **Contradiction to the observation:** at the side marker also the level "lamp" (probe exactly at the lamp depth) reports 100 %, although the marker should lie behind the wing when shining through. For the opponents the shares lie at 4–40 % (lamp) to 30–70 % (game), so the probe works there in principle. The player car (model pointer `1DB7B690`) reports 100 % in all blocks and levels. **Corrected 2026-12-12:** this does not mean that the probe never sees the player car; the log does not show where the camera was, and from the chase camera the lamps of the own car are mostly really free. Only the side marker case is open.
- **Code checked (2026-12-12):** the probe runs in `NoteQueueList` when the queue goes back to list 0, so after all four lists (`R_RenderQueueFlush`; cars through `R_QueueAlpha`, glow in the same list). Probe depth "lamp" = z of the glow centre (`NoteLampGlowVertex`), "game" = z + offset. The game's depth clear in the middle of the frame (`R_Display_ClearDepth` `0x538CC0`, window 3) never ran in the capture (`re/symbols.csv`). A reason why the wing is missing in the probe cannot be seen in the code. Possible (not proven): the wing writes no depth there, or the marker does not really lie behind it, and only the edge of the large glow sprite covers the body.
- **Clarification without a new build (👤):** Insert probe (`[World] DistanceKey`) with the mouse pointer on the spot where the marker shines through the wing. `dx11z.log` then shows every second all draws at this pixel in draw order with distance `d`, depth write `zw`, `z` and car part (`car pass … part …`). This answers: does the wing lie in front of the lamp there and does it write depth? Does the glow come before or after it? How far in front of the lamp does the glow lie?
- **Reading of the observation ◐:** an offset up to 0.6 m forward is larger than the thickness of the wing between marker and camera, but smaller than the distance to the tire further out. That fits the cause in §33 (world constant offset), but is not measured.
- **Next step:** Insert probe as above; then fix after §33.1.

## 36. B44 – damage from round obstacles on the wrong corner (code finding 2026-12-11)

- **Place:** `Sim_ApplyObjectImpulse` `0x498380`, zone choice `0x4985DC…0x49866C` (caller `Sim_CarHitCylinder` `0x498AA0`). `n` = car centre − obstacle (horizontal, normalised), `f = n·forward`, `r = n·right`, limits ±0.95 (`0x5B49D0`/`0x5B2610`).
- **Finding (assembler):** `f < −0.95` → zone 1, `f > 0.95` → 5, `r < −0.95` → 3 (right), `r > 0.95` → 7 (left): the middles match `Sim_CarHitWallDir`. At an angle: front with `r < 0` (obstacle right) zone 0 "front left", else 2; rear with `r < 0` zone 6, else 4. So the four angled zones are mirrored left/right (`re/05-SIMULATION.md` §3.5.4, OPEN no. 89).
- **Fix** nfs5_enhanced `[CarFixes] ObjectDamageSideFix = 1` (`src/subsystems/car_fixes/sim_fixes.cpp`): `0x498655` `74 04` → `75 04`, `0x49866A` `75 05` → `74 05`. After that 0 front left / 2 front right / 4 rear right / 6 rear left like for wall and car. Signature and patched code checked against the original exe (script, disassembler).
- **👤 test:** OPEN no. 89 (night, left front corner at an angle against a post: with the fix the left headlight fails).

## 37. B45 – yaw torque from longitudinal forces the wrong way round (code finding 2026-12-11)

- **Place:** `Sim_DriveStep` `0x49F160`, `0x49F9A0…0x49F9E3`: `τ = (Fx₀ + Fx₁ − Fx₂ − Fx₃)·k − (Fz₀ + Fz₂ − Fz₁ − Fz₃)·k` with `k` = `+0x1B8`, wheels 0/2 left.
- **Finding:** a positive `τ` turns the nose to the right (+x); the lateral term at the front fits that. A forward force on the left wheels must also turn the nose to the right, but the code subtracts the longitudinal term (`fsubp st(1)` `0x49F9E1`). So braking with two wheels on grass pulls towards the grass instead of towards the tarmac (`re/05-SIMULATION.md` §3.3.1 point 6, OPEN no. 85).
- **Fix** nfs5_enhanced `[CarFixes] YawTorqueFix` (default 0): `0x49F9E2` `E9` → `C1` (`faddp st(1)`). Changes the handling at the limit for all cars including the AI (braking into the corner calmer, more turn-in under load at the corner exit); the game is tuned with the bug. Signature and patched code checked against the original exe.
- **👤 test:** compare OPEN no. 85 with `YawTorqueFix = 0` and `1`.

## 38. B46 – sky in the rear view mirror not darkened at night (reported 2026-12-11)

- **Symptom (👤, drive 2, Coastal with time of day night):** the scene gets dark (15.1 ✅), in the rear view mirror the sky stays bright and colourful (`screenshots/15.1/b46_rueckspiegel_himmel_hell.png`).
- **Code dx11z (`driver.cpp`, night classes, "Night grade"):** sky = draw with `ZFUNC` ALWAYS (8) and all vertices at z ≥ 0.99 and rhw < 0.05 → factor `SkyDarken`. Every other draw with ALWAYS counts as flat (HUD/2D) and stays bright (`flat_draw`).
- **Guess (not proven):** the mirror draws the sky with another projection or another viewport, so z/rhw do not fall into these limits; the mirror sky then lands in the HUD class. Proof missing: log z/rhw of the ALWAYS draws in the mirror (measure line per draw with viewport, z and rhw range) or Insert probe in the mirror.
- **Fix direction (after proof):** detect the sky in the mirror through the mirror's viewport or through the sky texture, not through fixed z/rhw limits.
- **👤 drive 5 (2026-12-15, storm, picture `screenshots/fahrt5_20261215/b46_spiegel_himmel_sturm.webp`):** also in the storm the mirror sky stays bright; wish: the colour fix of the sky should apply in the mirror as well. In the picture the mirror is **flat light blue** top left and right (no dome draws there, that is the clear colour), in between a distorted band of the sky dome.
- **Code (✅):** `ClearWindow` cleared with the game's background colour without the night/storm factor. The mirror is cleared with a part rectangle, the colour stays visible where the dome does not reach.
- **Fix 1 (dx11z, 2026-12-15, built, installed, NOT tested):** clear colour × sky factor of the last graded draw in the frame (`m_CarReflSkyGrade`, B47), back to 1 after each frame change (main view as before, menu unchanged). dx11z.dll MD5 `964723e7…29dc` (state LHedit `84fce96` + this change, so it also contains B47), before `Game CD/_backup/b46_sturm/dx11z.dll.vor` (`3744a4d2…`).
- **Measurement for the dome (in the same build):** log line `B46 mirror: ALWAYS draw not taken as sky …` (first 24 per session) for draws with depth test ALWAYS in a part rectangle that do not count as sky, with z/rhw range and texture. If the dome is among them, it shows which limit it misses.
- **👤 test:** night or storm, rear view mirror: corners dark like the sky in front; then send `dx11z.log` (lines `B46 mirror`).

## 39. B47 – car too bright at dusk, car reflection with the day sky (reported 2026-12-12)

- **Symptom (👤, Coastal, time of day dusk, rain):** scene and sky dark, the red 911 looks very bright, above all the side (`screenshots/b47/b47_auto_hell_daemmerung.png`).
- **Cause (code dx11z, proven):** the car reflection mixes three sources. (1) Picture copy `CopyCarReflSource`: after drawing, so already darkened. (2) Sky panorama `CarSkyBuildPanorama` (`SkyByDirection = 1`, B36): texture, corner colours and zenith colour of the horizon band straight from game memory, shader `CAR_SKY_PANO` = texture × colour. The sky factor (`SkyDarken`, mode 2, storm `m_WeatherFx[3..5]`) is only applied in the scene shader for the sky draw and never reaches the panorama. (3) Fog colour as fallback sky: passed raw, while the scene shader computes `g_FogColor × nightMul`.
- **Why the side in particular:** there the reflection points behind the camera; with `SkyByDirection` that counts as "outside" (`outside = max( outside, -along * 5 )`) and takes about half the panorama for a horizontal direction.
- **Fix dx11z (2026-12-12, MD5 `406793189BA5B9BAFD8F9BE226E942FB`):** the night block in `driver.cpp` remembers world and sky factor per draw (`m_CarReflWorldGrade`, `m_CarReflSkyGrade`, 1 without night/storm). `CarReflBatch` multiplies the fog colour by the world factor and passes the sky factor in `g_CarDrop.yzw`; `CAR_REFLECT` multiplies the panorama lookup by it. The sky picture of the water reflection (fallback without panorama) stays unchanged, it is drawn with the constants of the sky draw (not checked whether it is darkened there). Day without weather: factor 1, picture as before. Log line once: `Car reflections: sky graded …, fog … (B47, panorama on/off)`. No new INI key.
- **Open:** test 👤 at dusk and by day (compare with the picture above).

### 33.3 Lamps of the 935 "Moby Dick" from `935.crp` (2026-12-12)

- **Measurement B41a did not run:** another session rebuilt and installed dx11z afterwards (`406793…`, contains the measure code). The installed INI had `LampGlowMeasure = 0` then. So there is no line `Lamp glow B41a` in the `dx11z.log` of 2026-12-12 01:17.
- **Data instead of measurement:** read with `work/car/exhaust/crp.py` (`ef` type 5: position +8, axes v10 +0x18 and v20 +0x28, colours +0x48, flags +0x50, glow type +0x54, channel mirrored +0x56, channel `Base` +0x50). Normal n = v20 × v10 (check: headlight (0, 0, −1) = front, tail light (0, 0, +1) = rear; model space x+ left, z+ rear). Every lamp is in the file twice (parts 91–104 and 105–124, probably two detail levels).

| Lamp | Channel | Type | Position x, y, z | Normal | Cone |
|---|---|---|---|---|---|
| GlareSideLight (front) | 0/1 | 0 | 0.658, 0.161, −2.054 | (0.985, 0.173, 0.01) to the side | wide (±84°) |
| GlareSignalRear1 (rear indicator) | 6/7 | **5** / 3 | 0.629, 0.376, 1.645 | (0.704, 0, 0.711), 45° slanted back and outward | **narrow (±17°)** / wide |
| GlareBrake1 | 2/3 | 1 | 0.475, 0.316…0.372, 1.74 | (0, −0.19…0, 0.98…1) backwards | wide |
| ReartailLight | 0/1 | 0 | 0.512, 0.27, 1.819 | backwards | wide |

- **Rear indicator (report 👤 2026-12-12: only from the side in a narrow range through the body, not visible from behind under the cover):** the model points it 45° slanted back and outward and gives it the narrow type 5 in one of the two parts. So it only shines when the camera looks about 30–60° at an angle from behind; from straight behind −n·f ≈ 0.71 → (0.71 − 0.95) × 20 < 0 → no glow. Its position lies 0.1–0.2 m in front of the brake and tail lights (z 1.645 against 1.74–1.82) and further out (x 0.63 against 0.48–0.51), according to the picture 👤 under the widened rear cover. In the narrow angle it shines through because the game does not test for occlusion. ◐ That the part with type 5 (91–104) is the near one only follows from the picture (with type 3 it would also be visible from behind); measurement B41a would show the type per glow.
- **Consequence:** for the rear indicator a model error (direction, narrow type, position behind the cover) and the game bug (no occlusion test) come together. The occlusion fix alone would also hide it in the narrow angle; it would then never be visible. Making it shine from behind would only work through changed model data (normal backwards, type 3, position at the surface), as a patch of `935.crp` or as a runtime override per model and lamp.
- **Front side marker (report 2026-12-06):** type 0 (wide) and pointing to the side. Its position fits the geometry of the marker (part 27 `Light4`, point x 0.657, z −2.099). So it shines in an angle of almost ±84° around the side, also when the wing is in front of it. Here the missing occlusion test is the cause, not the model data.

### 33.4 Measure drive B41a (👤 2026-12-12, log `work/logs/b41a/dx11z-moby-dick.log`)

- **Run:** 935 Moby Dick (model `0B5DBA98`), at night, camera aimed at the rear indicator and at the front side marker through the wing; opponents with 7 more models. 10–60 glows per frame, no key twice, no test lost → keys (model, entry, mirrored) are usable. Glow sprites: blend 5/2 (SrcAlpha/One), without depth write, ZFUNC 4 (LESSEQUAL), 2 sprites of 6 vertices each.
- **Flaws of the measure log:** the lamp number of the first half is not in the entry (`[ebp + 0x44]` is not a head pointer; in `DrawLamps` the channel comes from `[list entry + 0x44] + 0xC`, `0x43D866`/`0x43D8B4`), so it shows as −1. The 10 s lines do not name the entry. Matched through the sorting (same draw count → ascending key) and the entries from the "new" lines: headlight `…0008`, fog `…0128`, brake `…0188`, indicator `…01E8`, side marker `…0248`, tail light `…0548` (+1 = mirrored). Type 5 proven: the indicator part with the narrow type is the one drawn (§33.3 ◐ → ✅).
- **Result per lamp** (visible in % of frames; "game" = as the game draws):

| Lamp (Moby Dick) | Distance | game | lamp | 5 cm | 15 cm | 40 cm |
|---|---|---|---|---|---|---|
| Side marker left (5 windows) | 27–34 m | 29–100 | 0 | 0 | 0 | 15–90 |
| Fog or headlight left (6 windows) | 26–34 m | 81–100 | 0 | 0 | 0 | 81–100 |
| Indicator left, shining through (1 window) | 32 m | 95 | 0 | 0 | 0 | 19 |
| Indicator left, other windows | 24–31 m | 0–8 | 0 | 0 | 0 | 0–72 |
| Tail/brake light right (towards the camera) | 25–32 m | 45–100 | 0–100 | 45–100 | = game | = game |
| Tail/brake light left (facing away) | 24–31 m | 0 | 0 | 0 | 0 | 0 |

- **Reading:** side marker and fog lamp left (both at the nose, x 0.66, z −1.95/−2.05, pointing to the side) lie 15–40 cm behind the body in the view direction. The game's offset (0.37–0.46 m in these windows) brings them in front → shining through ✅ proven. The indicator mostly lies more than 40 cm behind the cover, in the narrow angle of type 5 it shines through (95 % visible, 0 % at the lamp).
- **Tolerance (all windows with ≥ 100 draws and game ≥ 50 %, all 8 models):** 46 windows already visible at the lamp, 5 at 5 cm, 5 only at 15 cm, 21 only at 40 cm, 2 not even at 40 cm. **All cases above 5 cm are lamps of the Moby Dick**, the other 7 models (headlights, brakes, tail lights) need at most 5 cm. The 5 windows "only at 15 cm" are Moby Dick lamps close by (1–6 m) or left front (23–26 m), match open.
- **Conclusion for B41b:** tolerance 15 cm as default. It hides the marker, the fog lamp and the indicator in the measured case and keeps all visible lamps of the other cars and the ones of the Moby Dick facing the camera. Between 5 and 15 cm there are no measure points; so the tolerance goes into the INI. The partial share at the lamp itself lies around 0.5 for visible lamps (the test quad fights with the glass); with tolerance it is 1.0.

## 40. B48 – grey-white spots on the rear of a 356 in the rain (reported 2026-12-15)

- **Report 👤:** green 356 coupé (start number 23, opponent) at an angle from behind, coastal, rain, dusk. On the rear lid around the vent grille and on the rear wing there are irregular grey-white spots, like a camouflage pattern.
- **Installed state (✅ log/file):** `dx11z.dll` MD5 `3744A4D2…7DC` = 15.3o (roughening far `CarDropFar = 1`, sparkle `CarDropGlints = 1`), driven like this for the first time. `dx11z.log`: `cars: … drops 0.70`, draws with drops > 0, wetness 0.8. So the drop chain ran on the cars.
- **Candidates (not proven):**
  - (a) 15.3o roughening (`shaders.h`, branch `g_CarDropFar.x`): mixes in up to 60 % of a blurred picture of the frame at the reflection position `p`; on rounded faces `p` changes fast → bright spots of the scene (sky, guard rail) as spots.
  - (b) Sparkle: random points, rather small; unlikely as a large pattern.
  - (c) Car reflection (B36/B47, installed without the B47 fix) or the opponent's paint itself.
- **Separation without a build (👤, same place):** (1) `lfsp.ini [Weather] SnowDebug = 5`: red = roughening, green = sparkle; if the spots lie in the red, it is (a). (2) Counter test `CarDropFar = 0`, then `CarDrops = 0`. (3) If the spots are also there in the dry, it is (c). Fits release test R3.2 (`PLAN.md`).
- **Package B (15.3q, 2026-12-15, `REFLEXION-WETTER.md` §7.3):** the roughening (candidate a) is replaced. `CarDropFar` now means: the area share of faded out beads (at density 1 ≤ ≈ 0.12 instead of up to 0.6) swaps that much sharp reflection for the softer picture. There is no brightening any more (× 1.3 dropped) and no minimum sky of 30 %; the paint below gets slightly darker. dx11z MD5 `df4bf800…9f53` installed, **NOT tested**.
  - New separation: `SnowDebug = 5` now has red = darkening by beads, green = gloss/sparkle, blue = share of far beads (× 5).
  - Counter test as above (`CarDropFar = 0`, `CarDropFilm = 0`, `CarDrops = 0`).
  - If the spots are gone with 15.3q, it was (a).

## 41. B49 – snowflakes in the cockpit (reported 2026-12-15)

- **Report 👤 (drive 4, cockpit camera, 356 Speedster open, snow, ≈ 100 km/h):** falling flakes fly through the interior: in the footwell, left of the steering wheel and on the right on the dashboard.
- **Code (✅ `shaders.h` `PrecipVS`, `driver.cpp`):** the own flakes/streaks lie in a cube around the camera (centre 0.3 × edge length in front of it). Only what lies closer than 0.6 to the camera is dropped (`ch.z < 0.6`), plus the depth test against the picture. The precipitation knows no car, no cabin and no camera kind; dx11z does not detect the cockpit view anywhere. Flakes between camera and dashboard (0.6–0.9 m) lie in front of all geometry and so stay visible.
- **Consequence:** applies just the same to closed cars and to rain (not reported, expected from the code). In an open car snow in the cabin is possible as such, but not directly behind the window and not in this amount while driving (the air flows over the window).
- **Fix proposal:** LFSP gives dx11z the camera kind (cockpit yes/no), position and matrix of the player car and roof open/closed (LFSP knows this, roof function 8.3c). `PrecipVS` drops particles in a cabin box in car space (about window to seat back, doors, floor to roof): with a closed roof all, with an open one only below the window top edge and further back with speed (slipstream). Effort medium (LFSP export + shader). Simpler stopgap: in the cockpit drop everything closer than ≈ 1.2 m (but that also hits the flakes in front of the window).
- **Proof in the game code (✅ Ghidra export, 2026-12-15):** (1) camera types 0 and 1 both sit at the driver's head: `Game_CamInitRace` `0x4640B0` writes `drivercampos` of the player car (`car + 0x10E8`) to `0x5CF620` (offset type 1), `Game_CamBumper0` `0x461D50` also copies it to type 0 before `Game_CamBumper` `0x461A30`; camera = car position + rotation × offset (smoothed). (2) The rear view mirror draws the precipitation too: `R_DrawMirrorView` `0x468CA0` calls `R_DrawScene` → `R_WeatherUpdateDraw` → `R_DrawPrecipitation`, with bit `0x10` in `[0x627F43]` (flags of camera 0, `+0xC3`) set. (3) The precipitation takes the camera of the current view (`R_UpdatePrecipitation` `0x4567D0`: `view + 0xE8` rotation, `+ 0x10C` position). (4) Half sizes of the bounding box `Car_tObj + 0x3A8/0x3AC/0x3B0` (width, height, length; `Sim_GetHalfWidthOnRoute` `0x417680` pairs them with the axes `+0x364/0x370/0x37C`). (5) Roof: `R3DCar::IsOpenTop` `0x443EE0` = `noroof` (model `+0x2BC`, only `550.tpg`) or config `+0x50C`; in the race LFSP plays the roof itself (slot 1, FENSTER-VERDECK §3.1).
- **Fix (package D, 2026-12-15, released 👤 2026-12-15 "yes, do it", cabin box):**
  - **LFSP v9x:** new export `LfspCabin(LfspCabinData *)` (`lfsp_api.h`, version 1, 88 bytes, `static_assert`). Asked at every precipitation draw: camera type, driver's view yes/no (type 0/1, not the rear view mirror pass, not freecam, not cinematic; also in the replay), axes and half sizes of the camera's target car, eye point = camera `+0x24` in car space, forward speed, roof 0…1 with source: LFSP roof animation (slot 1, value/max), else `noroof`, else race variant of the rigid roof part 41 (open = not the closed variant, like `ApplyMenuParts`), else closed.
  - **dx11z:** `PrecipConstants` 256 → 352 bytes (`g_CabinOrigin/Right/Up/Fwd/Shield/Top`, offset 256–351). `PrecipVS` drops particles whose head or tail lies in the cabin box (`CabinCut`, 6 cm soft edge), only in the driver's view; rear view mirror and outside cameras unchanged. Box in car space, centre = camera of this draw − eye point (no offset against a smoothed camera). Applies to rain and snow.
  - **Sizes (fixed, chosen for the 356 Speedster of the picture and usual Porsche cabins, not measured per model):** doors at half width − 0.12 m (at least |eye x| + 0.25, at most + 0.6), floor = bottom edge of the bounding box, window top edge 0.45 m in front of and 0.15 m above the eye, slope 0.8 m forward per m down, at most 1.0 m in front of the eye (dashboard). **Closed:** roof = top edge of the bounding box (at least eye + 0.2), rear 1.1 m behind the eye (rear window). **Open:** at the top the window top edge, rear 0.35 m behind the eye (seat back); slipstream with speed (full at 25 m/s = 90 km/h): rises behind the window by 0.6 m per m up to 0.45 m and reaches 1.2 m further back. During the roof animation linear in between. If the eye lies outside the bounding box, dx11z drops nothing (log `eye outside the car`). Calculation for the 356 (eye −0.29/0.39/−0.22, half sizes estimated 0.83/0.65/2.0): footwell, above the dashboard, left of the steering wheel dropped; in front of the window above the bonnet and next to the car not; at the head ⅔ faded out when standing, fully at 100 km/h.
  - **INI:** `[Weather] PrecipCabin = 1` (0 off, 2 check picture: particles in the box red instead of dropped) in `config/lfsp.ini`, `lfsp_defaults.h` (377 keys, 0 errors) and `Game CD/lfsp.ini` (only inserted, user values unchanged).
  - **Log every 10 s** (`dx11z.log`, not from the mirror pass): `Precipitation cabin (B49): snow driver's view, camera type …, roof … (source), … km/h, eye …, half …; left out N of M particles (… %), within 3 m K of L; draws driver's view …, mirror …, other …`. The CPU recomputes the count with the same distribution as `PrecipVS`. Once: `LFSP export LfspCabin found`.
  - fxc vs_4_0/ps_4_0 without errors (VS 149 → 212, PS 65 → 82 slots). Built with `bld.cmd` without warnings. Installed `Game CD/drivers/dx11z.dll` MD5 `5295b10e9a99348697ca227624f145b0` and `Game CD/lfsp.asi` MD5 `c220647b7642544e0e258a1745654b93`; backed up before in `Game CD/_backup/paketD/` (`dx11z.dll.vor-paketD` = package C `24da49f5…`, `lfsp.asi.vor-paketD` `e60f3eaa…`, `lfsp.ini.vor-paketD`). The same build contains the other, uncommitted changes (B46, storm, packages A–C).
  - **NOT tested.** Not proven: that `[0x627F43] & 0x10` is still set at the precipitation draw of the mirror (according to the code yes, all around `R_DrawScene`), position and size of the box in the picture, roof source for cars without LFSP roof animation.
  - **👤 test:** snow and rain, 356 Speedster (open) and a coupé (closed), cockpit camera (both inside views), standing and at ≈ 100 km/h. Expected: no flakes/streaks above the dashboard, in the footwell, next to the steering wheel; precipitation still in front of the window. Open, standing: above window height flakes fall until just in front of the head; while driving the space above the cabin stays free. Close/open the roof with V: change without a jump. Outside camera and rear view mirror unchanged. Check picture `PrecipCabin = 2`: red particles only in the interior. `dx11z.log`: line `Precipitation cabin (B49)` with `driver's view`, fitting `roof` (Speedster 1, coupé 0), `eye` near `drivercampos` (356: −0.29/0.39/−0.22).

## 42. B50 – car snow upside down, lies under the car (reported 2026-12-15)

- **Report 👤 (drive 4, turquoise 356 Speedster, badly damaged):** on top of the car the snow is gone, at the bottom of the rear a lot of snow; correction 👤: "the snow has moved under the car, so upside down". In the normal view the rear bumper does not have that much snow.
- **Code (✅ `driver.cpp` ≈ 9590–9620, constant 72; `shaders.h` `upness = dot(n, g_Up * g_CarWeather3.x)`):** "up" is row 1 of object × view of the last drawn part. Its sign was never checked on the picture; so every part votes on which side of the camera it lies (`side`), and a smoothed vote `m_CarUpVote` **shared by all cars** sets the sign. If the vote flips, the snow lies on the downward facing faces on all cars.
- **Log (✅ `dx11z.log` drive 4, lines `car up: camera on its side …, on the other …, sign`):** until ≈ 150 s clearly +1 (e.g. 233 860 to 21 041). At 165.7 s sign **−1** (26 994 to 17 365), at 373–390 s almost a tie and again **−1** at 380.3 s (91 750 to 94 282). Towards the end of the race, so with heavy damage and many collisions, many parts vote "wrong".
- **Reading (◐):** the picture was taken in a stretch with sign −1. Why damaged parts vote differently (part matrix, camera close to or inside the car, cars on the roof) is not proven; it does not matter for the fix.
- **Fix proposal (dx11z, small):** no more voting. Get the sign per draw from the world position: the track is y-up (like LFSP coverage, `TrkPos`). World up in view space from the game's camera matrix, then `sign(dot(up_part, up_world))`, or take world up for the snow straight away (snow falls from above, also on a turned car). Applies to the drops as well (`upness`, density higher on top), not to the front snow (that depends on −z of the part).
- **Fix (dx11z, 2026-12-15, package A, released 👤 2026-12-15):** `m_CarUpVote` is dropped. At each `R3DCarLOD::Draw`, `BeginCarLodDraw` reads the world position of the camera (`ReadWorldCamera`, 9.14b, `view + 0xE8`; view space = right, up, −forward like `CarFlowTrackFor` and B36) and forms world y in view space = (right.y, up.y, −forward.y). New constant `g_SnowUp` (offset 480, buffer 480 → 496 bytes). In the shader `CAR_REFLECT`, snow (`upDot`), drop density (`upness`), drop highlight and check view `SnowDebug = 3` take world up instead of `g_Up × sign`. So snow also falls from above onto a car on its side or roof. `g_CarWeather3.x` is now `sign(dot(up_part, up_world))` per draw, only for the running direction of the drops (−y of the part). Front snow (B43) takes −z of the part without a sign (= state of the confirmation 👤 2026-12-10). Without a readable camera in the same frame the part up applies as before with +1. Log every 10 s: `car up (B50, snow from the world up): parts upright N, upside down M, world up unknown K`.
  - fxc ps_4_0/vs_4_0 without errors (`g_SnowUp` offset 480). Built with `bld.cmd` without warnings (defaults check 366 keys, 0 errors). Installed `Game CD/drivers/dx11z.dll` MD5 `63bd48c01c26de362975f5ce1e3b9a0b`, before `Game CD/_backup/paketA/dx11z.dll.vor-paketA` (`964723e7…`). Same build: B42 Franky (§34) and the other, uncommitted changes in the working tree (B46 clear colour/measurement, storm/thunderstorm colours in LFSP).
  - **NOT tested.** Not proven: that world y is up in this view space. 9.14b (water, "world y up") and B36 (sky by direction) speak for it, it is not checked on the car snow. If the snow then lies at the bottom on all cars, the sign is wrong; the log shows it too: on upright cars `upright` must clearly win.
  - **👤 test:** snow race, damage the car badly (like drive 4): snow stays on top of bonnet, roof and rear lid, none at the bottom of the rear, also towards the end of the race. Front still snowy. A car on its side or roof (if it happens): snow on the side facing up. Rear view mirror: snow on top. `dx11z.log`: `car up (B50 …)` with `upright` ≫ `upside down`, `world up unknown` small. Counter test check view `[Weather] SnowDebug = 3`: red = up, blue = down.

## 43. B51 – window reflections as bright as the sky (reported 2026-12-24)

- **Report 👤:** the reflections in the windows do not lose any strength against what they reflect, the sky in the glass is partly as bright as the real one. Picture: red 993 Targa from behind, coastal, day, dry; near-white streak on the glass roof, rear and side windows evenly bright.
- **Cause, three parts that add up:**
  1. ✅ **The game's own shine layer.** The game draws every window twice with the same corners: the glass and then a fixed picture of a sky (`carcmn.fsh`, `SPC3` = `DBAE5953` in the race, `FESH` = `E70BA43F` in the garage; compared byte by byte with the file in 4444). Cover 17–44 %, white at the edge. Its coordinates come from the normal in view space (`R3DSpecularTextureLayer::Apply` `0x445520`), so a pane that faces up (glass roof) always gets the white edge with about 43 % cover, whatever the real sky looks like.
  2. ✅ (code) `GlassSkyBoost = 2` counted the sky twice: 24 % of its light straight on, 33 % at 60°.
  3. ✅ (code) where the reflected sky lies in the frame, `HighlightBoost` made it brighter and more opaque once more: 37 % straight on, 48 % at 60° (measured with the real shader, sky 0.80).
- HDR plays no part (off here). Applies to all windows with the `glas` texture (42 of 44 models), not only the 993.
- **Fix (dx11z, 2026-12-25, built, not installed, NOT tested in the game):**
  - New key `GlassGameShine` (share of the game's shine layer that stays, default 0). Only on windows that get the own reflection, seen from outside; with `Reflections = 0` or `GlassStrength = 0` the layer stays as in the original. Paint keeps it. `Driver::CarGameShineBatch`.
  - `GlassStrength` 0.5 → 0.85, `GlassReflectance` 0.12 → 0.08, `GlassSkyBoost` 2 → 1, Fresnel exponent on windows 3 → 3.5. The highlight on glass only counts what is brighter than the sky (lamps, sun).
  - Windows seen from inside (cockpit) keep the old values.
- **Share of the sky's light on the window** (real shader, sky 0.80, own reflection only, sky in the frame):

  | Angle | 0° | 45° | 60° | 75° | 80° | 85° |
  |---|---|---|---|---|---|---|
  | before | 37 % | 43 % | 48 % | 62 % | 70 % | 80 % |
  | after | 8 % | 9 % | 15 % | 34 % | 47 % | 63 % |

- **Check picture** (`screenshots/b51/b51_glas_vorher_nachher.png`, real 993 Targa mesh, textures and shaders; sky and ground rebuilt): brightness of the window, reflected picture 0.80: rear window at 45° 0.50 → 0.26, glass roof at 67° 0.61 → 0.43, side window at 55° 0.38 → 0.27 (without any reflection 0.21 / 0.33 / 0.20). Glass roof at 83°: 0.65 → 0.47, the reflected picture there is 0.64.
- **Unchanged, checked with the real shader:** paint and cockpit glass (difference 0). Lamps at night on the windows from 45° on (0.99 → 0.96), straight on weaker (0.10 → 0.04). Drops on wet windows keep their area, their light is 21–29 % lower by day and 7–8 % lower at night, because the pane reflects less.
- **Side effect:** the rubber frame of the windows also loses the shine layer and is darker.
- **👤 test:** day, coastal, 993 Targa from behind, from the side and from above; another car; garage; night with lamps; rain; cockpit. `dx11z.log`: `… is the game's shine layer on a window, 0% of it kept (GlassGameShine)`. Too dull: `GlassReflectance = 0.12`. Counter test: `GlassGameShine = 1`.

## 44. B52 – car jumps when it touches a wall (reported 2026-12-25)

- **Report 👤 (video):** the car "jumps" as soon as it touches a wall, even when it only rolls against it.
- **Cause ✅ (code, and the original physics code run outside the game):** after a contact with a wall or a round obstacle `Sim_ImpactYawKick` `0x493F10` (callers `0x494348`, `0x498582`) sets the yaw rate to a fixed value that depends only on the angle to the wall, up to 64° per second, not on the speed. The tires stop that after about 5 frames, then comes the next contact. Turn per contact: video 4.15° and 3.57°, original code 3.8° and about 3.5°.
- **Fix nfs5_enhanced** `[CarFixes] WallTurnSpeed = 2.0` (`src/subsystems/car_fixes/sim_fixes.cpp`, `wall_turn_math.h`, check `tools/test_wall_turn.cpp`): the turn grows with the root of the speed into the wall and is full from 2 m/s on. 0 = original, up to 10 = softer. Only cars of players, off in network games.
- **Outside the game (996 coupe):** turn per slow contact 3.5° → 0.3°. Free at full throttle at 35° to the wall 1.4 → 1.6 s, nearly head-on (85°) 3.5 → 7.6 s (356: 4.6 → 13.6 s).
- **Side effect:** replays store only the controls. A replay with a slow wall contact runs right only with the value it was recorded with.
- **Hit box (measured, not changed):** one box around the whole car including the mirrors. The rounded corners are missing, so at an angle 20 cm (356 A) to 39 cm (996 Turbo, Boxster) of air stay between body and wall. With cut corners it would be 7–8 cm.
- Installed 2026-12-25 (nfs5_enhanced `2da36d47…`), **NOT tested in the game**.
- **👤 test:** roll slowly against a wall at an angle (calm), full throttle at the wall at an angle and head-on (comes free), brush a guard rail fast (as before), then `WallTurnSpeed = 0`.

## 45. B53 – rev counter needle of the 935 starts in the red band (reported 2026-12-24)

- **Report 👤:** in the cockpit of the 935/78 "Moby Dick" the needle starts in the red band and turns clockwise from there.
- **Cause ✅ (code and files):** `R3DCar::Update` `0x438534` turns every needle with a straight line, angle = `TACH0RPM` + `TACH1000RPM` · rpm / 1000 (`nfs5.car` record +0x2F0/+0x2F4, for the 935 −0.12 / 0.11 turns). The dial (`gal1` in `935.crp`) has two scales: 18° per 1000 rpm up to the 5, 45° from there on. The line gives 78.2° + 39.6° per 1000 rpm (clockwise from the top): it fits near 7000, but 0 rpm lies at the start of the red band. Screenshot: 78.1°.
- **Other cars:** 25 more pairs of model and values drawn, none starts in the red band (959 not judged, dial hidden in the check picture).
- Two numbers cannot describe this dial, so `nfs5.car` alone is not enough.
- **Fix nfs5_enhanced** `[CarFixes] TachNeedleFix = 1` (`src/subsystems/car_fixes/tach_needle.cpp`): hook at `0x43855C`, the line is bent at 5000 rpm. Only for the pair −0.12 / 0.11, which only the 935 has.
- **Assumption:** the dots below the 5 have no numbers, the lowest one is taken as 0 (five dots 18° apart).
- **Checked outside the game** with the original code bytes. Built 2026-12-25, **NOT installed, NOT tested in the game**.
- **👤 test:** 935, cockpit view: standing, the needle points straight down; at 5000, 7000 and 8000 rpm it points at the numbers. Another car: as before.

## 46. B54 – rain only inside a rectangle (reported 2026-12-25)

- **Report 👤:** night, rain, cinematic camera: at times the rain is only seen in a rectangle around the car, with sharp edges.
- **Cause ✅ (code):** `Driver::PrecipDrawOwn` draws with the clip rectangle (scissor) switched on but never set one, it took what the draw before had left. Just before it, `OnPrecipDraw` ends the particle layer (`EndParticleLayer`, `[Particles] FineMix`), which is laid over the frame only in the rectangle around all smoke and spray of the view (`m_LayerArea`). The rain was cut to that rectangle. Without smoke in the picture the clip was the whole view, so it only happened at times. Not tied to night or to the cinematic camera: there the smoke is small in the picture, so the edge shows.
- **Fix (dx11z, `driver_weather.cpp`):** the rain and snow set their own viewport and clip (`ScaledClip`, the view of the game), as the cloud layers do. The rear view mirror keeps its own clip.
- Full build without warnings. Installed 2026-12-25 `Game CD/drivers/dx11z.dll` MD5 `53501d37…`, before `Game CD/_backup/b54-regen-rechteck/`. **NOT tested in the game**.
- **👤 test:** rain, night, cinematic camera with spray or smoke of a car in the picture: rain over the whole picture. Also snow, and the rear view mirror in the cockpit view. Counter test for the cause with the old DLL: `[Particles] FineMix = 0`, no rectangle.

## 47. B55 – lights of far cars through the ground (reported 2026-12-25)

- **Report 👤:** night, a car far away on a road above a cliff: weaker points of light below the guard rail, on the slope. The upper points at the rail are right.
- **Cause ✅ (code, calculated), two sources.** Which of them made the points in the screenshot is not measured.
  - **Glow of the lamp:** `LampGlowMinBias = 6` (B23) is a fixed step in z = 1 − n/w. In metres it grows with w²: at n = 0.5 m 3 m at 92 m, 14 m at 200 m, 51 m at 400 m; at n = 0.15 m 9, 39 and 131 m. Everything thinner than that in front of the lamp did not hide it. The original offset rounds to 0 there.
  - **Reflection on the wet road** (`R_DrawGlowSprite` `0x451D60`, only in rain): one flat quad from the road at the car towards the camera. With the camera below the lamp the code (`0x451DCA`–`0x451DEB`) leads it straight to the camera, 1.6 × lamp size of the whole way, so past the edge of the road it hangs in the air below the lamp (also in the original). In addition `LampStreakLift` pulled it forward by up to 30 % of the distance, always the full 30 % with the camera below the road at the car.
- **Fix (dx11z):**
  - `nfs5_enhanced.ini [Dx11] LampGlowDepth = 1.5` (m, 0 = no limit): the glow lies at most this far in front of the lamp, plus the quarter unit that the glass of the car keeps (`CarDepthBias`, B39). Now at n = 0.5 m 1.6 m at 92 m, 2.1 m at 200 m; at n = 0.15 m 1.9 and 3.5 m; always more than the glass. Off without `CarDepthBias`.
  - The reflection only lands on pixels marked as wet road (stencil value 8, as `DrawWetRoad`). Without the wet road pass (`[Wet] Reflectivity = 0`) it stays as before. Log once: `Lamp reflections on the road: only on marked road pixels (B55)`.
  - The pull of `LampStreakLift` also counts the height of the camera above its own road (`0x61BCBC`), so it is smaller from below.
- Full build without warnings. Installed 2026-12-25 `Game CD/drivers/dx11z.dll` MD5 `6e26b469…`, before `Game CD/_backup/b55-lampen-boden/`. **NOT tested in the game**.
- **👤 test:** (1) same place, night, rain and dry: no points below the rail. (2) Headlights at 90–200 m: no black squares (B23). (3) Rain, opponent from the front at 20–80 m, also uphill: the reflections on the road are still there.
