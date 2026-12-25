// Side windows and roof: switching variants, the window animation (lowering the glass), the roof animation, the roof
// panel of the Targas and the roofs of the opponents ([General] OpponentRoofs).

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Windows ----
    // Variants of the side windows from [Windows] for this car and this style; nullptr if there are none
    const WindowValues * OpenValues(void * model, const ModelState & st, bool log = true)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        const std::string key = st.name + "." + std::to_string(style);
        const auto it = g_openValues.find(key);
        if (it == g_openValues.end())
        {
            if (log)
            {
                Log("Windows: model %p '%s' [style%d]: no entry [Windows] %s", model, st.name.c_str(), style,
                    key.c_str());
            }
            return nullptr;
        }
        return &it->second;
    }

    // Switch the window variants (closed <-> open) and build the geometry again
    void SwitchWindowVariants(void * model, ModelState & st)
    {
        const WindowValues * open = OpenValues(model, st);
        if (!open)
        {
            return;
        }
        auto * car = At<unsigned char *>(model, kModelCar);
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);

        if (!st.windowsOpen)
        {
            st.closed = { table[kPartWindowOuter], table[kPartWindowInner] };
            if (open->outer)
            {
                table[kPartWindowOuter] = open->outer;
            }
            if (open->inner)
            {
                table[kPartWindowInner] = open->inner;
            }
            st.windowsOpen = true;
        }
        else
        {
            table[kPartWindowOuter] = st.closed.outer;
            table[kPartWindowInner] = st.closed.inner;
            st.windowsOpen = false;
        }
        Log("Windows: model %p '%s' [style%d] flags 0x%X: %s (35=%d, 47=%d)",
            model, st.name.c_str(), style, *reinterpret_cast<unsigned *>(car + kCarFlags),
            st.windowsOpen ? "OPEN" : "CLOSED", table[kPartWindowOuter], table[kPartWindowInner]);
        RebuildGeometry(model, st);
    }

    // ---- Roof (mesh animation slot 1) ----
    float SlotValue(void * model, int slot)
    {
        const std::size_t base = kModelAnimSlots + slot * kAnimSlotSize;
        return static_cast<float>(At<int>(model, base)) + At<float>(model, base + 8);
    }

    float SlotMax(void * model, int slot)
    {
        return At<float>(model, kModelAnimSlots + slot * kAnimSlotSize + 0xC);
    }

    // In the race the animated roof part is missing from the geometry (another variant than in the menu).
    // Switch on the variants with mesh animation slot 1 from the catalogue and build again.
    // Value of geometry <part> in [styleN] of the .tpg, -1 if not named.
    // [styleN] is read once per car and style (GetPrivateProfileInt opens the file on every call; until v9v that was
    // 2 x count accesses per query at the race start and at every V). ReloadConfig clears the store.
    std::map< std::string, std::map< int, int > > g_tpgStyles; // "964.1" -> part -> value (with several the last one)

    int TpgStyleValue(const std::string & name, int style, int part)
    {
        const std::string sec = "style" + std::to_string(style);
        auto found = g_tpgStyles.find(name + "." + std::to_string(style));
        if (found == g_tpgStyles.end())
        {
            char exe[MAX_PATH] = {};
            GetModuleFileNameA(nullptr, exe, MAX_PATH);
            std::string tpg = exe;
            tpg.erase(tpg.find_last_of("\\/") + 1);
            tpg += "GameData\\CarModel\\" + name + ".tpg";
            std::map< int, int > values;
            const int count = IniInt(sec.c_str(), "count", 0, tpg.c_str());
            for (int i = 1; i <= count; ++i)
            {
                char key[32];
                std::snprintf(key, sizeof(key), "geometry%d", i);
                const int geometry = static_cast<int>(IniInt(sec.c_str(), key, -1, tpg.c_str()));
                if (geometry >= 0)
                {
                    std::snprintf(key, sizeof(key), "type%d", i);
                    values[geometry] = static_cast<int>(IniInt(sec.c_str(), key, 0, tpg.c_str()));
                }
            }
            found = g_tpgStyles.emplace(name + "." + std::to_string(style), std::move(values)).first;
        }
        const auto value = found->second.find(part);
        return value == found->second.end() ? -1 : value->second;
    }

    // The menu shows the animated roof (part 37) without the rigid roof (part 41). Geometry parts that are not
    // animated and are off in the menu but on in the race are switched off. Only switch off:
    // parts that only the menu shows (Boxster 42) cover the rear spoiler in the race (8.3d, v3h).
    // Not included: side windows (switched by the plugin) and texture entries.
    // Start position: in the race part 41 is on the closed variant ([styleN] value, else 1)
    // or on an open one.
    void ApplyMenuParts(void * model, ModelState & st, int * table)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        const auto fe = g_feTables.find(st.name + "." + std::to_string(style));
        if (fe == g_feTables.end())
        {
            Log("Roof: model %p '%s' [style%d]: no menu table", model, st.name.c_str(), style);
            return;
        }
        std::set< int > animated;
        for (const auto & p : g_animParts[st.name])
        {
            animated.insert(p.part);
        }

        const int closed41 = TpgStyleValue(st.name, style, kPartStaticRoof);
        const int closedVariant = closed41 > 0 ? closed41 : 1;
        const int race41 = table[kPartStaticRoof];
        st.roofStartValue = (race41 != 0 && race41 != closedVariant) ? 1.0f : 0.0f;
        Log("Roof: model %p '%s': part %d in the race %d, closed = %d -> start %s", model, st.name.c_str(),
            kPartStaticRoof, race41, closedVariant, st.roofStartValue > 0.0f ? "open" : "closed");

        for (int i = 1; i < kGeometryParts; ++i)
        {
            const int menu = fe->second[i];
            if (menu != 0 || table[i] == 0 || animated.count(i) || i == kPartWindowOuter || i == kPartWindowInner)
            {
                continue;
            }
            Log("Roof: model %p '%s': part %d variant %d -> %d (as in the menu)", model, st.name.c_str(), i, table[i],
                menu);
            st.roofSaved.emplace_back(i, table[i]);
            table[i] = menu;
        }
    }

    void EnableRoofParts(void * model, ModelState & st)
    {
        const auto it = g_animParts.find(st.name);
        auto * car = At<unsigned char *>(model, kModelCar);
        if (it == g_animParts.end() || !car)
        {
            Log("Roof: model %p '%s': no animated parts known (look at the car in the menu first)", model,
                st.name.c_str());
            return;
        }
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);
        // Only styles with a roof: [styleN] of the .tpg names the animated part with exactly this variant (cabrio 37=1).
        // Coupés of the same model (356B CoupeGSCar2) do not name it, roadsters name another variant (8.3e v5c).
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        std::set< int > done;
        bool styleHasRoof = false;
        for (const auto & p : it->second)
        {
            if (p.slot == kAnimSlotRoof && p.part >= 0 && p.part < 120
                && TpgStyleValue(st.name, style, p.part) == p.variant)
            {
                styleHasRoof = true;
            }
        }
        if (!styleHasRoof)
        {
            Log("Roof: model %p '%s' [style%d]: style without a roof (.tpg names no animated roof part)", model,
                st.name.c_str(), style);
            return;
        }
        for (const auto & p : it->second)
        {
            if (p.slot != kAnimSlotRoof || p.part < 0 || p.part >= 120 || done.count(p.part)
                || TpgStyleValue(st.name, style, p.part) != p.variant)
            {
                continue;
            }
            done.insert(p.part);
            if (table[p.part] == p.variant)
            {
                continue;
            }
            Log("Roof: model %p '%s': part %d variant %d -> %d (animated)", model, st.name.c_str(), p.part,
                table[p.part], p.variant);
            st.roofSaved.emplace_back(p.part, table[p.part]);
            table[p.part] = p.variant;
        }
        if (st.roofSaved.empty())
        {
            Log("Roof: model %p '%s': no part with animation %d can be switched", model, st.name.c_str(),
                kAnimSlotRoof);
            return;
        }
        ApplyMenuParts(model, st, table);
        RebuildGeometry(model, st);
        if (st.roofStartValue >= 0.0f)
        {
            const float value = st.roofStartValue > 0.0f ? SlotMax(model, kAnimSlotRoof) - kRoofEndMargin : 0.0f;
            reinterpret_cast<SetAnimSlotFn>(kSetAnimSlot)(model, kAnimSlotRoof, value);
            st.slotValues[kAnimSlotRoof] = value;
            Log("Roof: model %p '%s': start position %s (frame %.2f)", model, st.name.c_str(),
                value > 0.0f ? "open" : "closed", value);
        }
    }

    // In the race the game shows the rigid roof part 41 (open e.g. 356_1 = 2, closed 356a = 6). Both variants
    // paint a part of the roof flat onto the paint (👤, 2026-10-25); the animated menu part does not have the fault.
    // So switch to the animated part at the first frame already, as the first V would do otherwise.
    void ReplaceStartRoof(void * model, ModelState & st)
    {
        st.roofStartChecked = true;
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car || !st.roofSaved.empty() || SlotMax(model, kAnimSlotRoof) > 0.0f || !g_animParts.count(st.name))
        {
            return;
        }
        const int * table = reinterpret_cast<int *>(car + kCarPartTable);
        const int race41 = table[kPartStaticRoof];
        if (race41 == 0)
        {
            return;
        }
        Log("Roof: model %p '%s': race start (part %d = %d) -> animated roof", model, st.name.c_str(),
            kPartStaticRoof, race41);
        EnableRoofParts(model, st);
    }

    // ---- Roof panel of the Targas (doc/FENSTER-VERDECK.md §7) ----
    // The panel is a part of its own without an animation. dx11z asks for its share at every draw of a car (PartShares) and
    // fades it; the geometry stays, so damage and spoiler are not touched. With another driver nobody asks: then the
    // panel is taken out of the geometry and put back at once.
    bool g_driverFades = false;

    bool HasPanel(void * model, const ModelState & st)
    {
        const auto * car = At<unsigned char *>(model, kModelCar);
        const auto parts = g_catalog.find(st.name);
        if (!car || parts == g_catalog.end())
        {
            return false;
        }
        if (!st.panelSaved.empty())
        {
            return true;
        }
        // Only styles that show the part: coupes name a variant that does not exist (901: 3) or none (964, 993, GT2: 0).
        const int variant = reinterpret_cast<const int *>(car + kCarPartTable)[kPartPanel];
        for (const auto & p : parts->second)
        {
            if (p.part == kPartPanel && p.variant == variant)
            {
                return true;
            }
        }
        return false;
    }

    // Other driver: take the panel out of the variant table or put it back, then build the geometry again.
    void SwitchPanelParts(void * model, ModelState & st, bool open)
    {
        auto * table = reinterpret_cast<int *>(At<unsigned char *>(model, kModelCar) + kCarPartTable);
        if (open)
        {
            for (const int part : { kPartPanel, kPartPanelInside })
            {
                st.panelSaved.emplace_back(part, table[part]);
                table[part] = kNoVariant;
            }
        }
        else
        {
            for (const auto & s : st.panelSaved)
            {
                table[s.first] = s.second;
            }
            st.panelSaved.clear();
        }
        RebuildGeometry(model, st);
        // The new geometry has no dents: let the game put the damage on it again.
        for (std::size_t zone = 0; zone < 10; ++zone)
        {
            At<float>(model, kModelDamage + zone * 4) = -1.0f;
        }
    }

    void TogglePanel(void * model, ModelState & st)
    {
        const float target = (st.panelAnimating ? st.panelTo : st.panelOpen) > 0.5f ? 0.0f : 1.0f;
        const bool rebuild = !g_driverFades || !st.panelSaved.empty();
        st.panelFrom = st.panelOpen;
        st.panelTo = target;
        st.panelStart = AnimNowMs();
        st.panelAnimating = !rebuild && g_panelTimeMs > 0;
        if (!st.panelAnimating)
        {
            st.panelOpen = target;
        }
        if (rebuild)
        {
            SwitchPanelParts(model, st, target > 0.5f);
        }
        Log("Roof panel: model %p '%s': %.2f -> %.0f (%s)", model, st.name.c_str(), st.panelFrom, target,
            rebuild ? "geometry built again, the driver does not fade" : "faded by the driver");
    }

    void AnimatePanel(void * model, ModelState & st)
    {
        if (!st.panelAnimating)
        {
            return;
        }
        // Reversed on the way, it takes only the share of the time that it needs back.
        const float duration = static_cast<float>(g_panelTimeMs) * std::fabs(st.panelTo - st.panelFrom);
        const float t = duration > 0.0f ? static_cast<float>(AnimNowMs() - st.panelStart) / duration : 1.0f;
        st.panelAnimating = t < 1.0f;
        st.panelOpen = st.panelAnimating ? st.panelFrom + (st.panelTo - st.panelFrom) * std::fmax(t, 0.0f) : st.panelTo;
        if (!st.panelAnimating)
        {
            Log("Roof panel: model %p '%s': %s", model, st.name.c_str(), st.panelOpen > 0.5f ? "gone" : "there");
        }
    }

    // For the export LfspPartShares (lfsp_api.h).
    int PartShares(const void * layer, LfspPartShare * out, int max)
    {
        g_driverFades = true;
        if (!layer || !out || max < 2)
        {
            return 0;
        }
        const auto * head = static_cast<const unsigned char *>(layer);
        void * model = *reinterpret_cast<void * const *>(head + 4);
        const auto it = g_models.find(model);
        if (it == g_models.end() || it->second.panelOpen <= 0.0f || !it->second.panelSaved.empty()
            || *reinterpret_cast<const unsigned *>(head + 8) > kPanelLastLayer)
        {
            return 0;
        }
        const float share = 1.0f - it->second.panelOpen;
        out[0] = { kPartPanel, share };
        out[1] = { kPartPanelInside, share };
        return 2;
    }

    void ToggleRoof(void * model, ModelState & st)
    {
        if (HasPanel(model, st))
        {
            TogglePanel(model, st);
            return;
        }
        if (SlotMax(model, kAnimSlotRoof) <= 0.0f && st.roofSaved.empty())
        {
            EnableRoofParts(model, st);
        }
        const float max = SlotMax(model, kAnimSlotRoof);
        if (max <= 0.0f)
        {
            Log("Roof: model %p '%s': no roof animation (slot 1 max = %.2f)", model, st.name.c_str(), max);
            return;
        }
        const float now = SlotValue(model, kAnimSlotRoof);
        // If an animation is already running, the key reverses it from the current frame to the other end. (Until v5a it
        // went back to the start frame of the running animation; after several reversals that was in the middle of the way
        // and the roof stayed half open.)
        const float target = st.roofAnimating ? (st.roofTo > 0.0f ? 0.0f : max) : (now < max * 0.5f ? max : 0.0f);
        st.roofFrom = now;
        st.roofTo = target;
        st.roofStart = AnimNowMs();
        st.roofAnimating = true;
        if (st.jiggle == 1)
        {
            st.jiggle = 0;
        }
        PlayCarSound(target > now ? "roofopen" : "roofclose", model);
        Log("Roof: model %p '%s': frame %.2f -> %.2f (max %.2f, %d ms)", model, st.name.c_str(), now, target, max,
            g_roofTimeMs);
    }

    void AnimateRoof(void * model, ModelState & st)
    {
        if (!st.roofAnimating)
        {
            return;
        }
        const float span = std::fabs(st.roofTo - st.roofFrom) / (SlotMax(model, kAnimSlotRoof) > 0.0f
                                                                     ? SlotMax(model, kAnimSlotRoof) : 1.0f);
        const float duration = static_cast<float>(g_roofTimeMs) * (span > 0.0f ? span : 1.0f);
        float t = static_cast<float>(AnimNowMs() - st.roofStart) / duration;
        if (t >= 1.0f)
        {
            t = 1.0f;
            st.roofAnimating = false;
        }
        const float eased = t * t * (3.0f - 2.0f * t);
        float value = st.roofFrom + (st.roofTo - st.roofFrom) * eased;
        // Exactly on the last frame the engine shows the closed version for one frame (frame 4 + 1.0,
        // next frame 5; 8.3c v3f). Stay just below it.
        value = std::fmin(value, SlotMax(model, kAnimSlotRoof) - kRoofEndMargin);
        reinterpret_cast<SetAnimSlotFn>(kSetAnimSlot)(model, kAnimSlotRoof, value);
        st.slotValues[kAnimSlotRoof] = value; // a rebuild during the animation restores this value
        if (!st.roofAnimating)
        {
            Log("Roof: model %p '%s': done at frame %.2f", model, st.name.c_str(), SlotValue(model, kAnimSlotRoof));
        }
    }

    // Menu: remember the variant table per car and [styleN]. ApplyMenuParts needs it in the race to switch off the rigid
    // roof (part 41) and other parts only visible in the race. Runs no matter what Measure is
    // (until v7x only in the measure log: with Measure = 0 part 41 stayed next to the animated roof).
    void RecordMenuTable(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car || st.name == "garage" || !InFrontend())
        {
            return;
        }
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        if (!st.feTable || style != st.feStyle)
        {
            st.feStyle = style;
            st.feTable = &g_feTables[st.name + "." + std::to_string(style)];
        }
        const int * table = reinterpret_cast<int *>(car + kCarPartTable);
        st.feTable->assign(table, table + 120); // same size: no new memory request
    }

    // ---- Window animation (8.4, first a measure build): moving the glass ----
    // The draw function R3DCarLOD__Draw takes the vertex positions of a list entry from entry + 0x40 if a buffer is
    // there (stream 'vt', 16 bytes per vertex), else from the .crp. Parts that are not animated have no buffer. An own
    // buffer per entry belongs to the render layer of this model; opponents with the same car only share the .crp
    // data and stay unchanged.
    struct Box
    {
        float lo[3] = { 1e30f, 1e30f, 1e30f };
        float hi[3] = { -1e30f, -1e30f, -1e30f };
        bool empty = true;
        void Add(const float * v)
        {
            for (int a = 0; a < 3; ++a)
            {
                lo[a] = std::fmin(lo[a], v[a]);
                hi[a] = std::fmax(hi[a], v[a]);
            }
            empty = false;
        }
        void Add(const Box & b)
        {
            if (!b.empty)
            {
                Add(b.lo);
                Add(b.hi);
            }
        }
        float Size(int a) const { return hi[a] - lo[a]; }
        float Mid(int a) const { return (hi[a] + lo[a]) * 0.5f; }
    };

    // Original positions of a part in a layer: sub entry 'vt' | layer id (like
    // R3DCarLOD__MorphMeshAnims frame 0)
    const float * VertexData(unsigned char * atri, unsigned layerId, std::uint32_t & count)
    {
        count = 0;
        if (!atri || layerId == 0xFFFFFFFFu)
        {
            return nullptr;
        }
        const std::uint32_t key = (*reinterpret_cast<std::uint32_t *>(kKeyBase) & 0xFFFF0000u) | (layerId & 0xFFFFu);
        auto * child = reinterpret_cast<CrpChildFn>(kCrpChild)(atri, key);
        auto * first = reinterpret_cast<CrpBaseFn>(kCrpBase)(atri);
        auto * end = first + ((At<std::uint32_t>(atri, 4) >> 5) << 4) + (At<std::uint32_t>(atri, 8) << 4);
        if (!child || child == end)
        {
            return nullptr;
        }
        const std::uint32_t n = At<std::uint32_t>(child, 8);
        auto offset = At<std::uintptr_t>(child, 0xC);
        if (n == 0 || n >= 65536)
        {
            return nullptr;
        }
        count = n;
        return reinterpret_cast<const float *>((child[4] & 2) ? reinterpret_cast<std::uintptr_t>(child) + offset : offset);
    }

    Box VertexBox(const float * v, std::uint32_t n)
    {
        Box b;
        for (std::uint32_t i = 0; v && i < n; ++i)
        {
            b.Add(v + i * 4);
        }
        return b;
    }

    template <typename F>
    void ForLayerEntries(void * model, ModelState & st, F f)
    {
        for (const auto & l : st.layers)
        {
            std::uint32_t vtable = 0;
            void * owner = nullptr;
            if (!ReadLayerHead(l.layer, vtable, owner) || vtable != l.vtable || owner != model)
            {
                continue;
            }
            auto * list = At<unsigned char *>(l.layer, 0xC);
            const int count = At<int>(l.layer, 0x10);
            for (int i = 0; list && i < count; ++i)
            {
                auto * e = list + i * kLayerEntrySize;
                int part = -1;
                int variant = -1;
                if (At<unsigned char *>(e, 0) && ReadPartBase(At<unsigned char *>(e, 0), part, variant))
                {
                    f(l.layer, i, e, part, variant);
                }
            }
        }
    }

    bool IsWindowPart(int part)
    {
        return part == kPartWindowOuter || part == kPartWindowInner;
    }

    // Collect the windows of this model. For parts with head byte 10 bit 8 (windows: 0x1A/0x1B) the game already makes
    // a copy of the positions in entry + 0x40 when the damage model is active (dword[0x6197C4] > 0) (0x43C58B);
    // else the plugin makes one.
    void CollectWindows(void * model, ModelState & st)
    {
        Box glass;
        ForLayerEntries(model, st, [&](void * layer, int index, unsigned char * e, int part, int variant) {
            if (!IsWindowPart(part))
            {
                return;
            }
            const unsigned id = At<unsigned>(layer, 8);
            auto * atri = At<unsigned char *>(e, 0);
            std::uint32_t n = 0;
            const float * v = VertexData(atri, id, n);
            if (!v)
            {
                return;
            }
            const Box b = VertexBox(v, n);
            glass.Add(b);
            ShiftEntry se;
            se.entry = e;
            se.n = n;
            se.height = b.Size(g_windowAxis);
            // Tilt of the glass: best fit line of the side axis over the up axis. At the top windows lean inwards,
            // so a glass going down moves slightly outwards into the door.
            if (g_windowSideAxis != g_windowAxis)
            {
                double my = 0.0;
                double mx = 0.0;
                for (std::uint32_t i = 0; i < n; ++i)
                {
                    my += v[i * 4 + g_windowAxis];
                    mx += v[i * 4 + g_windowSideAxis];
                }
                my /= n;
                mx /= n;
                double cov = 0.0;
                double var = 0.0;
                for (std::uint32_t i = 0; i < n; ++i)
                {
                    const double dy = v[i * 4 + g_windowAxis] - my;
                    cov += dy * (v[i * 4 + g_windowSideAxis] - mx);
                    var += dy * dy;
                }
                const double slope = var > 1e-9 ? cov / var : 0.0;
                se.slope = static_cast<float>(slope > 1.0 ? 1.0 : (slope < -1.0 ? -1.0 : slope));
            }
            se.buf = At<float *>(e, 0x40);
            if (!se.buf)
            {
                se.buf = static_cast<float *>(reinterpret_cast<AllocFn>(kAlloc)(n * 16u));
                if (!se.buf)
                {
                    return;
                }
                std::memcpy(se.buf, v, n * 16u);
                At<float *>(e, 0x40) = se.buf;
                se.own = true;
            }
            se.orig.assign(se.buf, se.buf + n * 4u);
            // Belt line: best fit line through the lowest vertices (lower quarter of the height) over the
            // long axis. Here the glass comes out of the door; nothing is moved lower than this line, so the
            // glass disappears in the door slot instead of going through the metal.
            const int lengthAxis = 3 - g_windowAxis - g_windowSideAxis;
            const float down = static_cast<float>(g_windowDownSign);
            const float edge = down < 0.0f ? b.lo[g_windowAxis] : b.hi[g_windowAxis];
            se.beltA = edge;
            if (lengthAxis >= 0 && lengthAxis <= 2 && lengthAxis != g_windowAxis)
            {
                double sz = 0.0, sy = 0.0, szz = 0.0, szy = 0.0;
                int m = 0;
                for (std::uint32_t i = 0; i < n; ++i)
                {
                    const float y = v[i * 4 + g_windowAxis];
                    if (std::fabs(y - edge) <= se.height * 0.25f)
                    {
                        const double z = v[i * 4 + lengthAxis];
                        sz += z;
                        sy += y;
                        szz += z * z;
                        szy += z * y;
                        ++m;
                    }
                }
                const double den = m * szz - sz * sz;
                if (m >= 2 && std::fabs(den) > 1e-9)
                {
                    se.beltB = static_cast<float>((m * szy - sz * sy) / den);
                    se.beltA = static_cast<float>((sy - se.beltB * sz) / m);
                }
                else if (m >= 1)
                {
                    se.beltA = static_cast<float>(sy / m);
                }
            }
            st.shifts.push_back(se);
            if (g_measure)
            {
                Log("  glass: layer id 0x%X entry %d part %d/%d, %u vertices, height %.3f, tilt %+.3f, side %.3f..%.3f, "
                    "belt %.3f %+.3f*long, buffer %p (%s)", id, index, part, variant, n, se.height, se.slope,
                    b.lo[g_windowSideAxis], b.hi[g_windowSideAxis], se.beltA, se.beltB, se.buf,
                    se.own ? "own" : "from the game");
            }
        });
        Log("Glass: model %p '%s': %u entries, axis %d, down %+d, range %.3f..%.3f", model, st.name.c_str(),
            static_cast<unsigned>(st.shifts.size()), g_windowAxis, g_windowDownSign,
            glass.empty ? 0.0f : glass.lo[g_windowAxis], glass.empty ? 0.0f : glass.hi[g_windowAxis]);
    }

    // Apply the way (in window heights) to all collected windows, starting from the saved positions.
    // Each vertex sinks at most to the belt line (if it is already lower, it stays); the side movement
    // follows the real way of the vertex. At way 0 exactly the saved positions are in the buffer.
    // Limit: if the damage model deforms a window while it moves (buffer from the game, se.own = false), the
    // next step writes back the positions saved when collecting; this deformation is then gone. How the game
    // writes into the buffer (all new or only moving) is not measured, so it stays like this.
    void ApplyShift(void * model, ModelState & st, float fraction)
    {
        if (fraction == st.shiftApplied)
        {
            return;
        }
        const int lengthAxis = 3 - g_windowAxis - g_windowSideAxis;
        const bool hasLength = lengthAxis >= 0 && lengthAxis <= 2 && lengthAxis != g_windowAxis;
        const float down = static_cast<float>(g_windowDownSign);
        ForLayerEntries(model, st, [&](void *, int, unsigned char * e, int, int) {
            for (const auto & se : st.shifts)
            {
                if (se.entry != e || At<float *>(e, 0x40) != se.buf || se.orig.size() != se.n * 4u)
                {
                    continue;
                }
                // way: belt + WindowSink, so that the top edge reaches the cut line at the end
                const float delta = down * se.height * fraction * (1.0f + g_windowSink);
                const float sinkBy = down * se.height * g_windowSink;
                for (std::uint32_t i = 0; i < se.n; ++i)
                {
                    const float * o = &se.orig[i * 4u];
                    float * out = se.buf + i * 4u;
                    const float y0 = o[g_windowAxis];
                    // Cut line: belt, lowered by WindowSink. Down to it the glass moves down as a whole
                    // (the texture moves with it), below it it is squeezed.
                    float belt = se.beltA + (hasLength ? se.beltB * o[lengthAxis] : 0.0f) + sinkBy;
                    belt = down < 0.0f ? std::fmin(belt, y0) : std::fmax(belt, y0);
                    float y = y0 + delta;
                    y = down < 0.0f ? std::fmax(y, belt) : std::fmin(y, belt);
                    out[g_windowAxis] = y;
                    if (g_windowSideAxis != g_windowAxis)
                    {
                        out[g_windowSideAxis] = o[g_windowSideAxis] + se.slope * g_windowTilt * (y - y0);
                    }
                    // Slightly forward, in relation to the real way of the vertex: the top edge reaches
                    // WindowForward window heights at the end, cut vertices do not move further.
                    if (hasLength && lengthAxis != g_windowSideAxis)
                    {
                        out[lengthAxis] = o[lengthAxis] + static_cast<float>(g_windowForwardSign) * g_windowForward
                                                              * std::fabs(y - y0) / (1.0f + g_windowSink);
                    }
                }
            }
        });
        st.shiftApplied = fraction;
    }

    void ReleaseShift(void * model, ModelState & st)
    {
        ForLayerEntries(model, st, [&](void *, int, unsigned char * e, int, int) {
            for (const auto & se : st.shifts)
            {
                if (se.own && se.entry == e && At<float *>(e, 0x40) == se.buf)
                {
                    At<float *>(e, 0x40) = nullptr;
                    reinterpret_cast<FreeFn>(kFree)(se.buf);
                }
            }
        });
        st.shifts.clear();
    }

    void AnimateShift(void * model, ModelState & st)
    {
        if (!st.shiftAnimating)
        {
            return;
        }
        const float span = std::fabs(st.shiftTo - st.shiftFrom) / (g_windowDepth > 0.0f ? g_windowDepth : 1.0f);
        const float duration = static_cast<float>(g_windowTimeMs) * (span > 0.0f ? span : 1.0f);
        float t = static_cast<float>(AnimNowMs() - st.shiftStart) / duration;
        if (t >= 1.0f)
        {
            t = 1.0f;
            st.shiftAnimating = false;
        }
        const float eased = t * t * (3.0f - 2.0f * t);
        ApplyShift(model, st, st.shiftFrom + (st.shiftTo - st.shiftFrom) * eased);
        if (!st.shiftAnimating)
        {
            Log("Glass: model %p '%s': done at way %.2f", model, st.name.c_str(), st.shiftApplied);
            if (st.shiftTo > 0.0f)
            {
                if (st.windowShiftOnly)
                {
                    // No open variant: the windows stay squeezed in the door.
                    st.windowsOpen = true;
                }
                else
                {
                    // At the bottom: switch to the variant "open" (the rebuild drops the offset).
                    SwitchWindowVariants(model, st);
                }
            }
            else
            {
                if (st.windowShiftOnly)
                {
                    st.windowsOpen = false;
                }
                ReleaseShift(model, st);
            }
        }
    }

    void StartShift(void * model, ModelState & st, float target)
    {
        st.shiftFrom = st.shiftApplied;
        st.shiftTo = target;
        st.shiftStart = AnimNowMs();
        st.shiftAnimating = true;
        Log("Glass: model %p '%s': way %.2f -> %.2f (%d ms)", model, st.name.c_str(), st.shiftFrom, st.shiftTo,
            g_windowTimeMs);
    }

    // Key F. Opening: lower the windows, at the bottom switch to "open". Closing: switch to "closed", put the
    // windows right down at once (before the first draw) and move them up. During a movement the key
    // reverses it.
    void ToggleWindows(void * model, ModelState & st)
    {
        if (st.shiftAnimating)
        {
            PlayCarSound("window", model);
            StartShift(model, st, st.shiftTo > 0.0f ? 0.0f : g_windowDepth);
            return;
        }
        // Without a [Windows] entry (coupés, targas without opener values) there is no open variant: the windows
        // are only lowered and stay squeezed in the door (8.3e v5d).
        if (!st.windowsOpen)
        {
            st.windowShiftOnly = OpenValues(model, st, false) == nullptr;
        }
        if (st.windowShiftOnly)
        {
            if (!g_windowAnimate || g_windowDepth <= 0.0f)
            {
                Log("Windows: model %p '%s': no open variant and WindowAnimate = 0", model, st.name.c_str());
                return;
            }
            PlayCarSound("window", model);
            if (st.shifts.empty())
            {
                CollectWindows(model, st);
                if (st.shifts.empty())
                {
                    Log("Windows: model %p '%s': no windows in the geometry", model, st.name.c_str());
                    return;
                }
                if (st.windowsOpen)
                {
                    ApplyShift(model, st, g_windowDepth);
                }
            }
            StartShift(model, st, st.windowsOpen ? 0.0f : g_windowDepth);
            return;
        }
        PlayCarSound("window", model);
        if (!g_windowAnimate || g_windowDepth <= 0.0f)
        {
            SwitchWindowVariants(model, st);
            return;
        }
        if (!st.windowsOpen)
        {
            CollectWindows(model, st);
            if (st.shifts.empty())
            {
                SwitchWindowVariants(model, st);
                return;
            }
            StartShift(model, st, g_windowDepth);
        }
        else
        {
            SwitchWindowVariants(model, st);
            CollectWindows(model, st);
            if (st.shifts.empty())
            {
                return;
            }
            ApplyShift(model, st, g_windowDepth);
            StartShift(model, st, 0.0f);
        }
    }

    // ---- Roofs of the opponents (C6, [General] OpponentRoofs) ----
    // Opponents drive with the rigid roof part 41 (doc/FENSTER-VERDECK.md): closed is the variant from [styleN]
    // of the .tpg (else 1), open so far always 2 (356_1, 356a, Boxster). LFSP sets part 41 at the first frame by weather
    // and time of day or by chance and builds the geometry again. Without matching variants in the .crp the game's
    // choice stays. The chance depends on the start place and on a value that is only rolled again after the menu:
    // restart and replay show the same roofs.
    constexpr int kOpenRoofVariant = 2;
    std::map< std::string, int > g_learnedOpenRoof; // "car.N" -> open variant, as the game has set it

    void ApplyOpponentRoof(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (g_oppRoofs == 0 || !car || st.name == "garage")
        {
            st.oppRoofDone = true;
            return;
        }
        if (st.layers.empty() || !g_catalog.count(st.name))
        {
            return; // geometry not built yet
        }
        const int hint = lfsp_weather::RoofHint(); // -1 = weather not known yet
        if (hint < 0 && ++st.oppRoofWait < 120)
        {
            return;
        }
        st.oppRoofDone = true;
        const unsigned flags = *reinterpret_cast<unsigned *>(car + kCarFlags);
        if (flags & (kCarFlagPlayer | 0x30)) // player, traffic, police
        {
            return;
        }
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);
        const int race41 = table[kPartStaticRoof];
        // 0 and -1: no rigid roof (coupé, targa). Until 2026-12-10 only 0: coupés with -1 (356b [style6], 356_1
        // [style1], 944 [style6]) got the cabrio roof, which lay over the rear window (BUGS.md B42).
        if (race41 <= 0)
        {
            return;
        }
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        const std::string key = st.name + "." + std::to_string(style);
        const int tpg = TpgStyleValue(st.name, style, kPartStaticRoof);
        const int closed = tpg > 0 ? tpg : 1;
        bool hasClosed = false;
        bool hasOpen = false;
        for (const auto & p : g_catalog[st.name])
        {
            hasClosed |= p.part == kPartStaticRoof && p.variant == closed;
            hasOpen |= p.part == kPartStaticRoof && p.variant == kOpenRoofVariant;
        }
        if (race41 != closed)
        {
            g_learnedOpenRoof[key] = race41;
        }
        int open = hasOpen && kOpenRoofVariant != closed ? kOpenRoofVariant : 0;
        if (!open && g_learnedOpenRoof.count(key))
        {
            open = g_learnedOpenRoof[key];
        }
        if (!hasClosed || !open)
        {
            Log("Opponent roof: model %p '%s' [style%d]: part %d = %d, no matching variants (closed %d, open %d), stays",
                model, st.name.c_str(), style, kPartStaticRoof, race41, closed, open);
            return;
        }
        int slot = -1;
        for (int i = 0; i < g_maxCars; ++i)
        {
            unsigned char * c = CarAt(static_cast<std::uint32_t>(i));
            if (c && At<void *>(c, 0x74C) == model)
            {
                slot = i;
            }
        }
        std::uint32_t h = g_oppRoofSeed ^ (static_cast<std::uint32_t>(slot + 1) * 0x9E3779B9u);
        h ^= h >> 15;
        h *= 0x2C1B3C6Du;
        h ^= h >> 12;
        const int roll = static_cast<int>(h % 100u);
        bool wantOpen = false;
        if (g_oppRoofs == 2)
        {
            wantOpen = roll < 50;
        }
        else
        {
            wantOpen = hint <= 0 && roll < g_oppRoofsOpen;
        }
        const int want = wantOpen ? open : closed;
        Log("Opponent roof: model %p '%s' [style%d] place %d: %s (mode %d, weather %s, roll %d), part %d %d -> %d", model,
            st.name.c_str(), style, slot, wantOpen ? "open" : "closed", g_oppRoofs,
            hint < 0 ? "unknown" : (hint ? "wet/night" : "dry/day"), roll, kPartStaticRoof, race41, want);
        if (want == race41)
        {
            return;
        }
        table[kPartStaticRoof] = want;
        RebuildGeometry(model, st);
    }
}
