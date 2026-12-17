// Debug: measure log of the car models ([Debug] Measure, formerly [General]) – parts, tables, poses.

#include "lfsp_internal.h"

namespace lfsp
{
    // Measure log: first vertex of every animated part of layer 1 (without the roof)
    void LogPoses(void * model, ModelState & st, const char * why)
    {
        for (const auto & l : st.layers)
        {
            if (!LayerValid(model, l) || At<unsigned>(l.layer, 8) != 1)
            {
                continue;
            }
            ForAnimatedEntries(l.layer, [&](unsigned char * e, int slot) {
                if (slot == kAnimSlotRoof)
                {
                    return;
                }
                const float * v = At<float *>(e, 0x40);
                Log("  pose %s: model %p animation %d buffer %p (%u vertices) v0 = %.3f %.3f %.3f, value %.2f", why,
                    model, slot, v, AnimVertexCount(At<unsigned char *>(e, 0), 1), v[0], v[1], v[2],
                    SlotValue(model, slot));
            });
        }
    }

    // ---- Measure log ----
    void MeasureModel(void * model, ModelState & st)
    {
        const bool fe = InFrontend();
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car || st.name == "garage")
        {
            return;
        }
        auto * cfg = *reinterpret_cast<unsigned char **>(car + kCarConfig);
        const int style = *reinterpret_cast<int *>(car + kCarStyle);
        const int roof = cfg ? *reinterpret_cast<int *>(cfg + kCfgRoof) : -999;
        const int * table = reinterpret_cast<int *>(car + kCarPartTable);

        if (!st.seen && IsTarget(model, st))
        {
            LogTable(model, st);
        }
        if (!st.seen || roof != st.roof || style != st.style || table[35] != st.t35 || table[47] != st.t47)
        {
            Log("Model %p '%s' %s: [style%d], Car.Roof(+0x510) %d, +0x594 %d, 35=%d 47=%d, list %d, flags 0x%X",
                model, st.name.c_str(), fe ? "menu" : "race", style + 1, roof,
                *reinterpret_cast<int *>(car + kCarHasRoof), table[35], table[47],
                At<unsigned char>(model, kModelListOn), *reinterpret_cast<unsigned *>(car + kCarFlags));
            st.roof = roof;
            st.style = style;
            st.t35 = table[35];
            st.t47 = table[47];
        }

        // Mesh animations; in the race 4–7 run all the time (needles, lights), so there only 1 and 2.
        const DWORD now = GetTickCount();
        for (int s = 0; s < kAnimSlotCount; ++s)
        {
            if (!fe && s != 1 && s != 2)
            {
                continue;
            }
            const std::size_t base = kModelAnimSlots + s * kAnimSlotSize;
            AnimSlotSnapshot cur{ At<int>(model, base), At<float>(model, base + 8), At<float>(model, base + 0xC) };
            AnimSlotSnapshot & last = st.slots[s];
            const bool changed = cur.frame != last.frame || std::fabs(cur.frac - last.frac) > 1e-3f
                                 || cur.max != last.max;
            if (changed && (now - st.slotLogged[s] >= 100 || !st.seen))
            {
                Log("Model %p '%s' animation %d: frame %d + %.3f (max %.2f)", model, st.name.c_str(), s, cur.frame,
                    cur.frac, cur.max);
                last = cur;
                st.slotLogged[s] = now;
            }
        }
        st.seen = true;
    }

    void LogLayerParts(void * model, void * layer, const char * why)
    {
        auto * list = At<unsigned char *>(layer, 0xC);
        const int count = At<int>(layer, 0x10);
        std::string line;
        for (int i = 0; list && i < count; ++i)
        {
            auto * e = list + i * kLayerEntrySize;
            auto * hdr = At<unsigned char *>(e, 0x44);
            int part = -1;
            int variant = -1;
            if (!At<unsigned char *>(e, 0) || !ReadPartBase(At<unsigned char *>(e, 0), part, variant))
            {
                continue;
            }
            char buf[32];
            if (hdr && hdr[9])
            {
                std::snprintf(buf, sizeof(buf), " %d/%d/A%d", part, variant, hdr[9]);
            }
            else
            {
                std::snprintf(buf, sizeof(buf), " %d/%d", part, variant);
            }
            line += buf;
        }
        Log("Parts layer 1 model %p (%s, %d):%s", model, why, count, line.c_str());
    }

    void LogTable(void * model, const ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car)
        {
            return;
        }
        const int * table = reinterpret_cast<int *>(car + kCarPartTable);
        std::string line;
        for (int i = 0; i < 120; ++i)
        {
            if (table[i] != 0)
            {
                char buf[24];
                std::snprintf(buf, sizeof(buf), " %d=%d", i, table[i]);
                line += buf;
            }
        }
        Log("Table model %p '%s' (%s):%s", model, st.name.c_str(), InFrontend() ? "menu" : "race", line.c_str());
    }

    void LogCatalog(const std::string & name, const std::vector< PartInfo > & parts)
    {
        Log("Catalogue '%s': %u parts (part/variant)", name.c_str(),
            static_cast<unsigned>(parts.size()));
        std::string line;
        for (const auto & p : parts)
        {
            char buf[32];
            if (p.slot)
            {
                std::snprintf(buf, sizeof(buf), " %d/%d/A%d", p.part, p.variant, p.slot);
            }
            else
            {
                std::snprintf(buf, sizeof(buf), " %d/%d", p.part, p.variant);
            }
            line += buf;
            if (line.size() > 150)
            {
                Log(" %s", line.c_str());
                line.clear();
            }
        }
        if (!line.empty())
        {
            Log(" %s", line.c_str());
        }
    }
}
