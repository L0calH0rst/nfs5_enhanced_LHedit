// Car models: state per model, reading the .crp parts, rebuilding the geometry and the model hooks
// (load, update each frame, build a render layer).

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Addresses Porsche.exe v3.5 ----

    constexpr std::uintptr_t kCrpFind     = 0x59F530; // .crp: first entry with a tag
    constexpr std::uint32_t kTagAtri      = 0x41727469; // tag of the part entries
    constexpr std::uint32_t kTagBase      = 0x42617365; // sub entry of a part: +0x44 part, +0x45 variant

    // Render layer (vtable 0x5B36AC): +4 model, +8 layer id, +0xC list, +0x10 count

    using CrpFindFn     = unsigned char * (__thiscall *)(void * crp, std::uint32_t tag, int a, int b);

    LoadFn     g_origLoad     = nullptr;
    UpdateFn   g_origUpdate   = nullptr;
    BuildGeoFn g_origBuildGeo = nullptr;

    // ---- State per model ----

    // Entries are not deleted: there is no hook on the teardown of a model (address not known), and
    // "not updated for a long time" would not mean "torn down" (menu models could outlive a race, not checked).
    // HookLoad resets an entry when a new model is made at the same address.
    std::map< void *, ModelState > g_models;
    // Model year per car object from the last updated model (LfspHeadlightTintForCar, per frame and opponent).
    // Entries of old models (an earlier race) can name the same car object if it was made again at the same
    // address; the last UpdateYear wins.
    std::map< const void *, int > g_yearByCar;
    std::map< std::string, std::vector< PartInfo > > g_catalog;   // per car name: all part/variant pairs
    std::map< std::string, std::vector< PartInfo > > g_animParts; // per car name: built parts with mesh animation
    std::map< std::string, std::vector< int > > g_feTables;          // "car.N": variant table from the menu
    int g_playerYear = 0; // model year of the player car in the race, 0 = unknown (export LfspPlayerCarYear)

    // Does the key work on this model? Menu: every car; race: the player car (or all with ApplyTo = 1).
    bool IsTarget(void * model, const ModelState & st)
    {
        if (st.name == "garage")
        {
            return false;
        }
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car)
        {
            return false;
        }
        if (InFrontend() || g_applyTo == 1)
        {
            return true;
        }
        return (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) != 0;
    }

    // ---- Build the geometry again (per render layer; R3DCarLOD__Build clears the old list itself) ----
    // Reads vtable and model of a layer; false if the memory cannot be read.
    bool ReadLayerHead(void * layer, std::uint32_t & vtable, void *& model)
    {
        __try
        {
            vtable = *static_cast<std::uint32_t *>(layer);
            model = *reinterpret_cast<void **>(static_cast<unsigned char *>(layer) + 4);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // Does the stored layer still belong to this model? A deleted layer has another vtable (see Layer).
    bool LayerValid(void * model, const Layer & l)
    {
        std::uint32_t vtable = 0;
        void * owner = nullptr;
        return ReadLayerHead(l.layer, vtable, owner) && vtable == l.vtable && owner == model;
    }

    // Name from carSpecs (car + 0x760, set by Sim_SetupCarTasks for every race car); false if it cannot be read.
    bool ReadSpecsName(unsigned char * car, char (&name)[32])
    {
        __try
        {
            const char * specs = *reinterpret_cast<const char **>(car + kCarSpecs);
            if (!specs)
            {
                return false;
            }
            for (std::size_t i = 0; i < sizeof(name); ++i)
            {
                name[i] = specs[i];
            }
            name[sizeof(name) - 1] = 0;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // Model year = the first four digits of the .sim name (all 87 files in CarData, also "1951356 coupe1.3L").
    int ParseYear(const char * name)
    {
        int year = 0;
        for (int i = 0; i < 4; ++i)
        {
            if (name[i] < '0' || name[i] > '9')
            {
                return 0;
            }
            year = year * 10 + (name[i] - '0');
        }
        return year >= 1900 && year <= 2100 ? year : 0;
    }

    // After a rebuild the engine only shows an animated part (rear spoiler) again when it moves over a
    // whole frame border: R3DCarLOD__MorphMeshAnims reads the frame data through a marker per list entry, which
    // is only searched again when the frame number changes (8.3d; nudging by 0.01 or 0.25 inside the same
    // frame did not help). So after the engine update move every animation by a whole frame for one frame and
    // set it back in the next frame, unless the engine has set it itself.
    void JiggleAnimations(void * model, ModelState & st)
    {
        auto set = reinterpret_cast<SetAnimSlotFn>(kSetAnimSlot);
        if (st.jiggle == 2)
        {
            for (int s = 0; s < kAnimSlotCount; ++s)
            {
                st.jiggleTo[s] = -1.0f;
                if (SlotMax(model, s) <= 0.0f || (s == kAnimSlotRoof && st.roofAnimating))
                {
                    continue;
                }
                const float v = SlotValue(model, s);
                const float max = SlotMax(model, s);
                if (max < 1.0f)
                {
                    continue;
                }
                st.jiggleFrom[s] = v;
                st.jiggleTo[s] = v + 1.0f <= max - kRoofEndMargin ? v + 1.0f : v - 1.0f;
                set(model, s, st.jiggleTo[s]);
            }
            st.jiggle = 1;
        }
        else if (st.jiggle == 1)
        {
            if (g_measure)
            {
                LogPoses(model, st, "next frame");
            }
            for (int s = 0; s < kAnimSlotCount; ++s)
            {
                if (st.jiggleTo[s] >= 0.0f && !(s == kAnimSlotRoof && st.roofAnimating)
                    && std::fabs(SlotValue(model, s) - st.jiggleTo[s]) < 1e-3f)
                {
                    set(model, s, st.jiggleFrom[s]);
                }
            }
            st.jiggle = 0;
        }
    }

    // ---- Save the deformed buffers of animated parts over the rebuild ----
    // R3DCarLOD__MorphMeshAnims writes the deformed vertices of an animated part into the buffer entry + 0x40
    // (16 bytes per vertex). For a frame without data (the engine sets the rear spoiler out at frame = max, e.g.
    // 4 with 4 frames) it writes nothing and leaves the buffer as it is. A freshly built buffer then stays empty,
    // the spoiler is missing until the next movement (8.3d). So save the buffers before and write them back after.
    struct SavedPose
    {
        unsigned char * atri = nullptr;
        std::vector< unsigned char > data;
    };

    // Vertex count as in R3DCarLOD__MorphMeshAnims: sub entry (dword[0x5E5084] & 0xFFFF0000 | layer id), third
    // dword.
    std::uint32_t AnimVertexCount(unsigned char * atri, unsigned layerId)
    {
        if (!atri || layerId == 0xFFFFFFFFu)
        {
            return 0;
        }
        const std::uint32_t key = (*reinterpret_cast<std::uint32_t *>(kKeyBase) & 0xFFFF0000u) | (layerId & 0xFFFFu);
        auto * child = reinterpret_cast<CrpChildFn>(kCrpChild)(atri, key);
        auto * first = reinterpret_cast<CrpBaseFn>(kCrpBase)(atri);
        auto * end = first + ((At<std::uint32_t>(atri, 4) >> 5) << 4) + (At<std::uint32_t>(atri, 8) << 4);
        if (!child || child == end)
        {
            return 0;
        }
        const std::uint32_t n = At<std::uint32_t>(child, 8);
        return n < 65536 ? n : 0;
    }

    std::vector< SavedPose > SavePoses(void * layer)
    {
        std::vector< SavedPose > poses;
        const unsigned id = At<unsigned>(layer, 8);
        ForAnimatedEntries(layer, [&](unsigned char * e, int) {
            auto * atri = At<unsigned char *>(e, 0);
            const std::uint32_t n = AnimVertexCount(atri, id);
            if (n == 0)
            {
                return;
            }
            SavedPose pose;
            pose.atri = atri;
            pose.data.resize(n * 16u);
            std::memcpy(pose.data.data(), At<float *>(e, 0x40), pose.data.size());
            poses.push_back(std::move(pose));
        });
        return poses;
    }

    unsigned RestorePoses(void * layer, const std::vector< SavedPose > & poses)
    {
        unsigned restored = 0;
        const unsigned id = At<unsigned>(layer, 8);
        ForAnimatedEntries(layer, [&](unsigned char * e, int) {
            auto * atri = At<unsigned char *>(e, 0);
            for (const auto & pose : poses)
            {
                if (pose.atri == atri && AnimVertexCount(atri, id) * 16u == pose.data.size())
                {
                    std::memcpy(At<float *>(e, 0x40), pose.data.data(), pose.data.size());
                    ++restored;
                    break;
                }
            }
        });
        return restored;
    }

    // From LOD 2 (layer 3, 356_1: 28 instead of 62 parts) the animated roof part is missing. With the menu variants
    // (part 41 off) the whole rear was missing there, visible without FullCarDetail. Build these layers with the race parts.
    void RebuildLodsWithoutRoof(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (st.roofSaved.empty() || !car)
        {
            return;
        }
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);
        for (const auto & l : st.layers)
        {
            if (!LayerValid(model, l))
            {
                continue;
            }
            bool hasRoof = false;
            ForAnimatedEntries(l.layer, [&](unsigned char *, int slot) {
                hasRoof |= slot == kAnimSlotRoof;
            });
            if (hasRoof)
            {
                continue;
            }
            std::vector< std::pair< int, int > > menu;
            for (const auto & s : st.roofSaved)
            {
                menu.emplace_back(s.first, table[s.first]);
                table[s.first] = s.second;
            }
            const auto poses = SavePoses(l.layer);
            g_origBuildGeo(l.layer, l.crp);
            RestorePoses(l.layer, poses);
            for (const auto & m : menu)
            {
                table[m.first] = m.second;
            }
            Log("  layer %p id 0x%X: no animated roof, built with the race parts", l.layer,
                At<unsigned>(l.layer, 8));
        }
    }

    // The far layers keep the roof panel of a Targa (kPanelLastLayer).
    void RebuildLodsWithPanel(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (st.panelSaved.empty() || !car)
        {
            return;
        }
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);
        for (const auto & s : st.panelSaved)
        {
            table[s.first] = s.second;
        }
        for (const auto & l : st.layers)
        {
            if (LayerValid(model, l) && At<unsigned>(l.layer, 8) > kPanelLastLayer)
            {
                const auto poses = SavePoses(l.layer);
                g_origBuildGeo(l.layer, l.crp);
                RestorePoses(l.layer, poses);
            }
        }
        for (const auto & s : st.panelSaved)
        {
            table[s.first] = kNoVariant;
        }
    }

    void RebuildGeometry(void * model, ModelState & st)
    {
        // The build frees entry + 0x40 itself and makes the buffers from the .crp again
        st.shifts.clear();
        st.shiftApplied = st.shiftFrom = st.shiftTo = 0.0f;
        st.shiftAnimating = false;
        st.reapplyShift = st.windowShiftOnly && st.windowsOpen;
        // The build sets animated parts to frame 0; remember the positions and restore them after.
        float slotValues[kAnimSlotCount];
        for (int s = 0; s < kAnimSlotCount; ++s)
        {
            slotValues[s] = SlotValue(model, s);
        }
        unsigned rebuilt = 0;
        // Fill the existing layers again. Making new ones like the menu (R3DObject__RecreateLayers) resets the
        // variant table, then windows and roof do not work (8.3d v3m, until v9w RebuildMethod = 2).
        for (auto it = st.layers.begin(); it != st.layers.end();)
        {
            std::uint32_t vtable = 0;
            void * owner = nullptr;
            if (!ReadLayerHead(it->layer, vtable, owner) || vtable != it->vtable || owner != model)
            {
                Log("  layer %p not valid any more (vtable %08X instead of %08X, model %p), removed", it->layer, vtable,
                    it->vtable, owner);
                it = st.layers.erase(it);
                continue;
            }
            Log("  layer %p id 0x%X: rebuild", it->layer, At<unsigned>(it->layer, 8));
            if (At<unsigned>(it->layer, 8) == 1 && g_measure)
            {
                LogPoses(model, st, "before");
            }
            const auto poses = SavePoses(it->layer);
            g_origBuildGeo(it->layer, it->crp);
            const unsigned restored = RestorePoses(it->layer, poses);
            if (!poses.empty())
            {
                Log("  layer %p: %u of %u deformed buffers written back", it->layer, restored,
                    static_cast<unsigned>(poses.size()));
            }
            if (At<unsigned>(it->layer, 8) == 1)
            {
                LogLayerParts(model, it->layer, "after rebuild");
            }
            ++rebuilt;
            ++it;
        }
        RebuildLodsWithoutRoof(model, st);
        RebuildLodsWithPanel(model, st);
        for (int s = 0; s < kAnimSlotCount; ++s)
        {
            reinterpret_cast<SetAnimSlotFn>(kSetAnimSlot)(model, s, slotValues[s]);
            st.slotValues[s] = slotValues[s];
        }
        st.jiggle = 2;
        if (g_measure)
        {
            LogPoses(model, st, "after");
        }
        Log("  model %p: geometry built again (%u layers), roof slot max %.2f", model, rebuilt,
            At<float>(model, kModelAnimSlots + kAnimSlotRoof * kAnimSlotSize + 0xC));
    }

    // ---- Parts catalogue (all geometry parts of the .crp, as R3DCarLOD__Build goes through them) ----
    // Data of a part entry: sub entry 'Base', part/variant at +0x44/+0x45 (like 0x43C282)
    bool ReadPartBase(unsigned char * entry, int & part, int & variant)
    {
        auto * child = reinterpret_cast<CrpChildFn>(kCrpChild)(entry, kTagBase);
        auto * first = reinterpret_cast<CrpBaseFn>(kCrpBase)(entry);
        auto * end = first + ((At<std::uint32_t>(entry, 4) >> 5) << 4) + (At<std::uint32_t>(entry, 8) << 4);
        if (!child || child == end)
        {
            return false;
        }
        auto offset = At<std::uintptr_t>(child, 0xC);
        const auto * data = reinterpret_cast<unsigned char *>((child[4] & 2) ? reinterpret_cast<std::uintptr_t>(child) + offset
                                                                             : offset);
        part = data[0x44];
        variant = data[0x45];
        return true;
    }

    // Search the built list of a layer: remember parts with mesh animation (mainly in the menu).
    void ScanAnimatedParts(void * layer, const std::string & name)
    {
        auto * list = At<unsigned char *>(layer, 0xC);
        const int count = At<int>(layer, 0x10);
        for (int i = 0; list && i < count; ++i)
        {
            auto * e = list + i * kLayerEntrySize;
            auto * hdr = At<unsigned char *>(e, 0x44);
            auto * entry = At<unsigned char *>(e, 0);
            if (!hdr || !entry || hdr[9] == 0)
            {
                continue;
            }
            PartInfo info;
            if (!ReadPartBase(entry, info.part, info.variant))
            {
                continue;
            }
            info.slot = hdr[9];
            auto & known = g_animParts[name];
            bool seen = false;
            for (const auto & k : known)
            {
                seen = seen || (k.part == info.part && k.variant == info.variant && k.slot == info.slot);
            }
            if (!seen)
            {
                known.push_back(info);
                Log("Animated part '%s': part %d variant %d -> mesh animation %d", name.c_str(), info.part,
                    info.variant, info.slot);
            }
        }
    }

    std::vector< PartInfo > ReadCatalog(void * crp)
    {
        std::vector< PartInfo > parts;
        auto * base = reinterpret_cast<CrpBaseFn>(kCrpBase)(crp);
        auto * end = base + ((At<std::uint32_t>(crp, 4) >> 5) << 4);
        for (auto * e = reinterpret_cast<CrpFindFn>(kCrpFind)(crp, kTagAtri, -1, -1); e && e < end; e += 16)
        {
            std::uint32_t tag = *reinterpret_cast<std::uint32_t *>(e);
            if (e[4] & 1)
            {
                tag = (tag & 0xFFFF2020u) | 0x2020u;
            }
            if (tag != kTagAtri)
            {
                continue;
            }
            PartInfo info;
            if (ReadPartBase(e, info.part, info.variant))
            {
                parts.push_back(info);
            }
        }
        return parts;
    }

    // ---- Detours ----
    // Exhaust tail pipes (doc/AUSPUFF.md §3, §6): part 17 of the finest layer (id 1), already in the variant of the style.
    // Points sorted by x, groups at gaps over 0.12 m; per group x and y = centre, z = largest z (outlet at the back).
    // Twin pipes closer than 0.12 m (901/914/930) become one pipe, their smoke is together anyway.
    constexpr int kPartExhaust = 17;
    void ReadPipes(void * layer, ModelState & st)
    {
        std::vector< std::pair< float, int > > order; // x, index in pts
        std::vector< float > pts;
        auto * list = At<unsigned char *>(layer, 0xC);
        const int count = At<int>(layer, 0x10);
        const unsigned id = At<unsigned>(layer, 8);
        for (int i = 0; list && i < count; ++i)
        {
            auto * atri = At<unsigned char *>(list + i * kLayerEntrySize, 0);
            int part = -1;
            int variant = -1;
            if (!atri || !ReadPartBase(atri, part, variant) || part != kPartExhaust)
            {
                continue;
            }
            std::uint32_t n = 0;
            const float * v = VertexData(atri, id, n);
            for (std::uint32_t k = 0; v && k < n; ++k)
            {
                order.push_back({ v[k * 4], static_cast<int>(pts.size() / 3) });
                pts.insert(pts.end(), { v[k * 4], v[k * 4 + 1], v[k * 4 + 2] });
            }
        }
        st.pipes.clear();
        st.pipesRead = true;
        std::sort(order.begin(), order.end());
        for (std::size_t i = 0; i < order.size();)
        {
            float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, zMax = -1e9f;
            std::size_t j = i;
            for (; j < order.size() && (j == i || order[j].first - order[j - 1].first <= 0.12f); ++j)
            {
                const float * q = &pts[static_cast<std::size_t>(order[j].second) * 3];
                lo[0] = std::fmin(lo[0], q[0]);
                hi[0] = std::fmax(hi[0], q[0]);
                lo[1] = std::fmin(lo[1], q[1]);
                hi[1] = std::fmax(hi[1], q[1]);
                zMax = std::fmax(zMax, q[2]);
            }
            if (st.pipes.size() < 4 * 3)
            {
                st.pipes.insert(st.pipes.end(), { (lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, zMax });
            }
            i = j;
        }
        char text[160] = {};
        int at = 0;
        for (std::size_t k = 0; k + 2 < st.pipes.size() && at < 120; k += 3)
        {
            at += std::snprintf(text + at, sizeof(text) - at, " (%.2f %.2f %.2f)", st.pipes[k], st.pipes[k + 1], st.pipes[k + 2]);
        }
        Log("Exhaust: model '%s' %u pipe(s)%s%s", st.name.c_str(), static_cast<unsigned>(st.pipes.size() / 3), text,
            st.pipes.empty() ? " - no part 17, values from [Damage]" : "");
    }

    void __fastcall HookBuildGeo(void * layer, void *, void * crp)
    {
        g_origBuildGeo(layer, crp);
        void * model = At<void *>(layer, 4);
        auto it = g_models.find(model);
        if (it == g_models.end())
        {
            return;
        }
        auto & st = it->second;
        st.shifts.clear();
        st.shiftApplied = st.shiftFrom = st.shiftTo = 0.0f;
        st.shiftAnimating = false;
        st.reapplyShift = st.windowShiftOnly && st.windowsOpen;
        // Stop tracking layers that the game has deleted by now (made again, e.g. roof in the menu):
        // else LogPoses and co. would later read freed memory.
        for (auto l = st.layers.begin(); l != st.layers.end();)
        {
            if (l->layer != layer && !LayerValid(model, *l))
            {
                if (g_measure)
                {
                    Log("Layer: model %p '%s' layer %p deleted, removed", model, st.name.c_str(), l->layer);
                }
                l = st.layers.erase(l);
            }
            else
            {
                ++l;
            }
        }
        bool known = false;
        for (auto & l : st.layers)
        {
            if (l.layer == layer)
            {
                l.crp = crp;
                l.vtable = At<std::uint32_t>(layer, 0);
                known = true;
            }
        }
        if (!known)
        {
            st.layers.push_back({ layer, crp, At<std::uint32_t>(layer, 0) });
            if (g_measure)
            {
                Log("Layer: model %p '%s' layer %p vtable %08X id 0x%X: %d parts", model, st.name.c_str(), layer,
                    At<unsigned>(layer, 0), At<unsigned>(layer, 8), At<int>(layer, 0x10));
            }
        }
        ScanAnimatedParts(layer, st.name);
        if (At<unsigned>(layer, 8) == 1)
        {
            ReadPipes(layer, st);
        }
        if (g_measure && At<unsigned>(layer, 8) == 1 && IsTarget(model, st))
        {
            LogLayerParts(model, layer, "built by the game");
        }
        if (crp && !g_catalog.count(st.name))
        {
            g_catalog[st.name] = ReadCatalog(crp);
            if (g_measure)
            {
                LogCatalog(st.name, g_catalog[st.name]);
            }
        }
    }

    int __fastcall HookLoad(void * model, void *, const char * name)
    {
        // New car at this address: drop the lamps and the front-most headlight position of the old car,
        // else LfspModelLamps keeps reporting its lamps and the headlight detection uses its z.
        ForgetModelLamps(model);
        auto & st = g_models[model];
        st = ModelState{};
        st.name = CarKey(name);
        st.windowToggleSeen = g_windowToggles;
        st.roofToggleSeen = g_roofToggles;
        Log("Load: model %p name '%s' -> '%s' (%s)", model, name ? name : "(null)", st.name.c_str(),
            InFrontend() ? "menu" : "race");
        return g_origLoad(model, name);
    }

    bool g_soundsOpen = false;
    bool g_oppRoofFresh = true;     // the menu was open since the last race: new chance for the opponents
    std::uint32_t g_oppRoofSeed = 0;

    void __fastcall HookUpdate(void * model, void *)
    {
        if (!g_soundsOpen)
        {
            g_soundsOpen = true;
            OpenSound("roofopen", g_roofOpenSound, g_roofVolume);
            OpenSound("roofclose", g_roofCloseSound, g_roofVolume);
            OpenSound("window", g_windowSound, g_windowVolume);
        }
        if (InFrontend())
        {
            lfsp_weather::NoteFrontend(); // roll the random weather again only after the menu (not on a restart)
            g_oppRoofFresh = true;
        }
        else if (g_oppRoofFresh)
        {
            g_oppRoofFresh = false;
            g_oppRoofSeed = (GetTickCount() * 2654435761u) | 1u;
        }
        // Keys and pause state apply to all models: once per frame is enough (until v9u at every model update).
        // The models of a frame are updated shortly after each other: at most one query per millisecond.
        {
            static LARGE_INTEGER freq = {};
            static LARGE_INTEGER last = {};
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            if (freq.QuadPart == 0)
            {
                QueryPerformanceFrequency(&freq);
            }
            if (last.QuadPart == 0 || now.QuadPart - last.QuadPart >= freq.QuadPart / 1000)
            {
                last = now;
                UpdateSoundPause();
                PollKeys();
            }
        }
        auto it = g_models.find(model);
        if (it != g_models.end())
        {
            auto & st = it->second;
            const bool target = IsTarget(model, st);
            if (st.windowToggleSeen != g_windowToggles)
            {
                st.windowToggleSeen = g_windowToggles;
                if (target)
                {
                    ToggleWindows(model, st);
                }
            }
            if (st.roofToggleSeen != g_roofToggles)
            {
                st.roofToggleSeen = g_roofToggles;
                if (target && (!InFrontend() || g_roofInMenu))
                {
                    ToggleRoof(model, st);
                }
            }
            if (target && !st.roofStartChecked && !InFrontend())
            {
                ReplaceStartRoof(model, st);
            }
            if (!target && !st.oppRoofDone && !InFrontend())
            {
                ApplyOpponentRoof(model, st);
            }
            AnimateRoof(model, st);
            AnimatePanel(model, st);
            if (st.reapplyShift && !st.shiftAnimating)
            {
                // After a rebuild (roof, game) lower the lowered windows again
                st.reapplyShift = false;
                CollectWindows(model, st);
                ApplyShift(model, st, g_windowDepth);
            }
            AnimateShift(model, st);
            UpdateYear(model, st);
            UpdateFlasher(model, st);
            UpdateGauges(model, st);
            RecordMenuTable(model, st);
            if (g_measure)
            {
                MeasureModel(model, st);
            }
        }
        g_origUpdate(model);
        auto after = g_models.find(model);
        if (after != g_models.end() && after->second.jiggle > 0)
        {
            JiggleAnimations(model, after->second);
        }
    }
}
