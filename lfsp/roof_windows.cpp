// Side windows and roof: switching variants, the window animation (lowering the glass), the roof animation and
// the roofs of the opponents ([General] OpponentRoofs).

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Fenster ----
    // Varianten der Seitenscheiben aus [Windows] für dieses Auto und diesen Style; nullptr, wenn keine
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
                Log("Fenster: Modell %p '%s' [style%d]: kein Eintrag [Windows] %s", model, st.name.c_str(), style,
                    key.c_str());
            }
            return nullptr;
        }
        return &it->second;
    }

    // Scheiben-Varianten umschalten (zu <-> offen) und Geometrie neu aufbauen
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
        Log("Fenster: Modell %p '%s' [style%d] Flags 0x%X: %s (35=%d, 47=%d)",
            model, st.name.c_str(), style, *reinterpret_cast<unsigned *>(car + kCarFlags),
            st.windowsOpen ? "AUF" : "ZU", table[kPartWindowOuter], table[kPartWindowInner]);
        RebuildGeometry(model, st);
    }

    // ---- Verdeck (Mesh-Animation Slot 1) ----
    float SlotValue(void * model, int slot)
    {
        const std::size_t base = kModelAnimSlots + slot * kAnimSlotSize;
        return static_cast<float>(At<int>(model, base)) + At<float>(model, base + 8);
    }

    float SlotMax(void * model, int slot)
    {
        return At<float>(model, kModelAnimSlots + slot * kAnimSlotSize + 0xC);
    }

    // Im Rennen fehlt das animierte Verdeck-Teil in der Geometrie (andere Variante als im Menü).
    // Varianten mit Mesh-Animation Slot 1 aus dem Katalog einschalten und neu aufbauen.
    // Wert von geometry <part> in [styleN] der .tpg, -1 wenn nicht genannt.
    // Je Auto und Style wird [styleN] einmal gelesen (GetPrivateProfileInt öffnet die Datei bei jedem Aufruf, bis v9v
    // je Abfrage 2 x count Zugriffe beim Rennstart und bei jedem V). ReloadConfig leert den Speicher.
    std::map< std::string, std::map< int, int > > g_tpgStyles; // "964.1" -> Teil -> Wert (bei mehreren der letzte)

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

    // Das Menü zeigt das animierte Verdeck (Teil 37) ohne starres Verdeck (Teil 41). Nicht animierte
    // Geometrie-Teile, die im Menü aus und im Rennen an sind, werden ausgeschaltet. Nur ausschalten:
    // Teile, die nur das Menü zeigt (Boxster 42), verdecken im Rennen den Heckspoiler (8.3d, v3h).
    // Ausgenommen: Seitenscheiben (vom Plugin geschaltet) und Textur-Einträge.
    // Startstellung: Teil 41 steht im Rennen auf der geschlossenen Variante ([styleN]-Wert, sonst 1)
    // oder auf einer offenen.
    void ApplyMenuParts(void * model, ModelState & st, int * table)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        const int style = *reinterpret_cast<int *>(car + kCarStyle) + 1;
        const auto fe = g_feTables.find(st.name + "." + std::to_string(style));
        if (fe == g_feTables.end())
        {
            Log("Verdeck: Modell %p '%s' [style%d]: keine Menue-Tabelle", model, st.name.c_str(), style);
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
        Log("Verdeck: Modell %p '%s': Teil %d im Rennen %d, geschlossen = %d -> Start %s", model, st.name.c_str(),
            kPartStaticRoof, race41, closedVariant, st.roofStartValue > 0.0f ? "offen" : "geschlossen");

        for (int i = 1; i < kGeometryParts; ++i)
        {
            const int menu = fe->second[i];
            if (menu != 0 || table[i] == 0 || animated.count(i) || i == kPartWindowOuter || i == kPartWindowInner)
            {
                continue;
            }
            Log("Verdeck: Modell %p '%s': Teil %d Variante %d -> %d (wie Menue)", model, st.name.c_str(), i, table[i],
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
            Log("Verdeck: Modell %p '%s': keine animierten Teile bekannt (Auto vorher im Menue ansehen)", model,
                st.name.c_str());
            return;
        }
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);
        // Nur Styles mit Verdeck: [styleN] der .tpg nennt das animierte Teil mit genau dieser Variante (Cabrio 37=1).
        // Coupés desselben Modells (356B CoupeGSCar2) nennen es nicht, Roadster mit einer anderen Variante (8.3e v5c).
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
            Log("Verdeck: Modell %p '%s' [style%d]: Style ohne Verdeck (.tpg nennt kein animiertes Verdeck-Teil)", model,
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
            Log("Verdeck: Modell %p '%s': Teil %d Variante %d -> %d (animiert)", model, st.name.c_str(), p.part,
                table[p.part], p.variant);
            st.roofSaved.emplace_back(p.part, table[p.part]);
            table[p.part] = p.variant;
        }
        if (st.roofSaved.empty())
        {
            Log("Verdeck: Modell %p '%s': kein Teil mit Animation %d umschaltbar", model, st.name.c_str(),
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
            Log("Verdeck: Modell %p '%s': Startstellung %s (Bild %.2f)", model, st.name.c_str(),
                value > 0.0f ? "offen" : "geschlossen", value);
        }
    }

    // Im Rennen zeigt das Spiel das starre Verdeck Teil 41 (offen z. B. 356_1 = 2, geschlossen 356a = 6). Beide Varianten
    // malen einen Teil des Verdecks flach auf den Lack (👤, 2026-10-25); das animierte Menü-Teil hat den Fehler nicht.
    // Deshalb gleich beim ersten Bild auf das animierte Teil umschalten, wie es sonst erst das erste V tut.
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
        Log("Verdeck: Modell %p '%s': Rennstart (Teil %d = %d) -> animiertes Verdeck", model, st.name.c_str(),
            kPartStaticRoof, race41);
        EnableRoofParts(model, st);
    }

    void ToggleRoof(void * model, ModelState & st)
    {
        if (SlotMax(model, kAnimSlotRoof) <= 0.0f && st.roofSaved.empty())
        {
            EnableRoofParts(model, st);
        }
        const float max = SlotMax(model, kAnimSlotRoof);
        if (max <= 0.0f)
        {
            Log("Verdeck: Modell %p '%s': keine Verdeck-Animation (Slot 1 max = %.2f)", model, st.name.c_str(), max);
            return;
        }
        const float now = SlotValue(model, kAnimSlotRoof);
        // Läuft schon eine Animation, kehrt die Taste sie vom aktuellen Bild aus zum anderen Ende um. (Bis v5a ging es
        // zurück zum Startbild der laufenden Animation; nach mehreren Umkehrungen lag das mitten im Weg und das
        // Verdeck blieb halb offen stehen.)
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
        Log("Verdeck: Modell %p '%s': Bild %.2f -> %.2f (max %.2f, %d ms)", model, st.name.c_str(), now, target, max,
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
        // Genau auf dem letzten Bild zeigt die Engine für ein Bild die geschlossene Fassung (Bild 4 + 1,0,
        // Folgebild 5; 8.3c v3f). Knapp darunter bleiben.
        value = std::fmin(value, SlotMax(model, kAnimSlotRoof) - kRoofEndMargin);
        reinterpret_cast<SetAnimSlotFn>(kSetAnimSlot)(model, kAnimSlotRoof, value);
        st.slotValues[kAnimSlotRoof] = value; // ein Neuaufbau während der Animation stellt diesen Wert her
        if (!st.roofAnimating)
        {
            Log("Verdeck: Modell %p '%s': fertig bei Bild %.2f", model, st.name.c_str(), SlotValue(model, kAnimSlotRoof));
        }
    }

    // Menü: Varianten-Tabelle je Auto und [styleN] merken. ApplyMenuParts braucht sie im Rennen, um das starre
    // Verdeck (Teil 41) und andere nur im Rennen sichtbare Teile abzuschalten. Läuft unabhängig von Measure
    // (bis v7x nur im Messlog: mit Measure = 0 blieb Teil 41 neben dem animierten Verdeck stehen).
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
        st.feTable->assign(table, table + 120); // gleiche Größe: ohne neue Speicheranforderung
    }

    // ---- Messbuild 8.4: Scheiben verschieben ----
    // Die Zeichenfunktion R3DCarLOD__Draw nimmt die Vertex-Positionen eines Listeneintrags aus Eintrag + 0x40, wenn
    // dort ein Puffer steht (Strom 'vt', 16 Byte je Vertex), sonst aus der .crp. Nicht animierte Teile haben keinen
    // Puffer. Ein eigener Puffer je Eintrag gehört zur Render-Schicht dieses Modells; Gegner mit demselben Auto
    // teilen nur die .crp-Daten und bleiben unverändert.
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

    // Ursprüngliche Positionen eines Teils in einer Schicht: Unter-Eintrag 'vt' | Schicht-Id (wie
    // R3DCarLOD__MorphMeshAnims Bild 0)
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

    // Scheiben dieses Modells sammeln. Das Spiel legt für Teile mit Kopf-Byte 10 Bit 8 (Scheiben: 0x1A/0x1B) bei
    // aktivem Schadensmodell (dword[0x6197C4] > 0) schon eine Kopie der Positionen in Eintrag + 0x40 an (0x43C58B);
    // sonst legt das Plugin eine an.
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
            // Neigung der Scheibe: Ausgleichsgerade Querachse über Hochachse. Oben sind Scheiben nach innen geneigt,
            // eine absinkende Scheibe wandert so leicht nach außen in die Tür.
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
            // Brüstungslinie: Ausgleichsgerade durch die untersten Vertices (unteres Viertel der Höhe) über der
            // Längsachse. Hier tritt die Scheibe aus der Tür; tiefer als diese Linie wird nichts verschoben, die
            // Scheibe verschwindet also im Türschlitz statt durch das Blech zu stechen.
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
                Log("  Scheibe: Schicht Id 0x%X Eintrag %d Teil %d/%d, %u Vertices, Hoehe %.3f, Neigung %+.3f, Quer %.3f..%.3f, "
                    "Bruestung %.3f %+.3f*laengs, Puffer %p (%s)", id, index, part, variant, n, se.height, se.slope,
                    b.lo[g_windowSideAxis], b.hi[g_windowSideAxis], se.beltA, se.beltB, se.buf,
                    se.own ? "eigener" : "vom Spiel");
            }
        });
        Log("Scheiben: Modell %p '%s': %u Eintraege, Achse %d, unten %+d, Bereich %.3f..%.3f", model, st.name.c_str(),
            static_cast<unsigned>(st.shifts.size()), g_windowAxis, g_windowDownSign,
            glass.empty ? 0.0f : glass.lo[g_windowAxis], glass.empty ? 0.0f : glass.hi[g_windowAxis]);
    }

    // Weg (in Scheibenhöhen) auf alle gesammelten Scheiben anwenden, ausgehend von den gesicherten Positionen.
    // Jeder Vertex sinkt höchstens bis zur Brüstungslinie (ist er schon tiefer, bleibt er stehen); die Querbewegung
    // folgt dem tatsächlichen Weg des Vertex. Bei Weg 0 stehen genau die gesicherten Positionen im Puffer.
    // Grenze: Verformt das Schadensmodell eine Scheibe, während sie fährt (Puffer vom Spiel, se.own = false), schreibt
    // der nächste Schritt die beim Sammeln gesicherten Positionen zurück; diese Verformung ist danach weg. Wie das Spiel
    // in den Puffer schreibt (ganz neu oder nur verschieben), ist nicht gemessen, darum bleibt es so.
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
                // Weg: Brüstung + WindowSink, damit die Oberkante am Ende die Kappungslinie erreicht
                const float delta = down * se.height * fraction * (1.0f + g_windowSink);
                const float sinkBy = down * se.height * g_windowSink;
                for (std::uint32_t i = 0; i < se.n; ++i)
                {
                    const float * o = &se.orig[i * 4u];
                    float * out = se.buf + i * 4u;
                    const float y0 = o[g_windowAxis];
                    // Kappungslinie: Brüstung, um WindowSink abgesenkt. Bis dahin fährt die Scheibe als Ganzes nach
                    // unten (Textur wandert mit), darunter wird sie gestaucht.
                    float belt = se.beltA + (hasLength ? se.beltB * o[lengthAxis] : 0.0f) + sinkBy;
                    belt = down < 0.0f ? std::fmin(belt, y0) : std::fmax(belt, y0);
                    float y = y0 + delta;
                    y = down < 0.0f ? std::fmax(y, belt) : std::fmin(y, belt);
                    out[g_windowAxis] = y;
                    if (g_windowSideAxis != g_windowAxis)
                    {
                        out[g_windowSideAxis] = o[g_windowSideAxis] + se.slope * g_windowTilt * (y - y0);
                    }
                    // Leicht nach vorn, im Verhältnis zum tatsächlichen Weg des Vertex: die Oberkante erreicht am
                    // Ende WindowForward Scheibenhöhen, gekappte Vertices wandern nicht weiter.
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
            Log("Scheiben: Modell %p '%s': fertig bei Weg %.2f", model, st.name.c_str(), st.shiftApplied);
            if (st.shiftTo > 0.0f)
            {
                if (st.windowShiftOnly)
                {
                    // Keine offene Variante: die Scheiben bleiben gestaucht in der Tür.
                    st.windowsOpen = true;
                }
                else
                {
                    // Unten angekommen: auf die Variante "offen" umschalten (der Neuaufbau verwirft die Verschiebung).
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
        Log("Scheiben: Modell %p '%s': Weg %.2f -> %.2f (%d ms)", model, st.name.c_str(), st.shiftFrom, st.shiftTo,
            g_windowTimeMs);
    }

    // Taste F. Öffnen: Scheiben absenken, unten auf "offen" umschalten. Schließen: auf "zu" umschalten, die Scheiben
    // sofort ganz nach unten setzen (vor dem ersten Zeichnen) und hochfahren. Während einer Bewegung kehrt die
    // Taste sie um.
    void ToggleWindows(void * model, ModelState & st)
    {
        if (st.shiftAnimating)
        {
            PlayCarSound("window", model);
            StartShift(model, st, st.shiftTo > 0.0f ? 0.0f : g_windowDepth);
            return;
        }
        // Ohne [Windows]-Eintrag (Coupés, Targas ohne Opener-Werte) gibt es keine offene Variante: die Scheiben
        // werden nur abgesenkt und bleiben gestaucht in der Tür (8.3e v5d).
        if (!st.windowsOpen)
        {
            st.windowShiftOnly = OpenValues(model, st, false) == nullptr;
        }
        if (st.windowShiftOnly)
        {
            if (!g_windowAnimate || g_windowDepth <= 0.0f)
            {
                Log("Fenster: Modell %p '%s': keine offene Variante und WindowAnimate = 0", model, st.name.c_str());
                return;
            }
            PlayCarSound("window", model);
            if (st.shifts.empty())
            {
                CollectWindows(model, st);
                if (st.shifts.empty())
                {
                    Log("Fenster: Modell %p '%s': keine Scheiben in der Geometrie", model, st.name.c_str());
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

    // ---- Verdeck der Gegner (C6, [General] OpponentRoofs) ----
    // Gegner fahren mit dem starren Verdeck Teil 41 (doc/FENSTER-VERDECK.md): geschlossen ist die Variante aus [styleN]
    // der .tpg (sonst 1), offen bisher immer 2 (356_1, 356a, Boxster). LFSP setzt Teil 41 beim ersten Bild nach Wetter
    // und Tageszeit oder zufällig und baut die Geometrie neu auf. Ohne passende Varianten in der .crp bleibt es beim
    // Spiel. Der Zufall hängt am Startplatz und an einem Wert, der nur nach dem Menü neu gewürfelt wird: Neustart und
    // Wiederholung zeigen dieselben Verdecke.
    constexpr int kOpenRoofVariant = 2;
    std::map< std::string, int > g_learnedOpenRoof; // "Auto.N" -> offene Variante, wie das Spiel sie gesetzt hat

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
            return; // Geometrie noch nicht aufgebaut
        }
        const int hint = lfsp_weather::RoofHint(); // -1 = Wetter noch nicht bekannt
        if (hint < 0 && ++st.oppRoofWait < 120)
        {
            return;
        }
        st.oppRoofDone = true;
        const unsigned flags = *reinterpret_cast<unsigned *>(car + kCarFlags);
        if (flags & (kCarFlagPlayer | 0x30)) // Spieler, Verkehr, Polizei
        {
            return;
        }
        auto * table = reinterpret_cast<int *>(car + kCarPartTable);
        const int race41 = table[kPartStaticRoof];
        // 0 und -1: kein starres Verdeck (Coupé, Targa). Bis 2026-12-10 nur 0: Coupés mit -1 (356b [style6], 356_1
        // [style1], 944 [style6]) bekamen das Cabrio-Verdeck, das über der Heckscheibe lag (BUGS.md B42).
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
            Log("Gegner-Verdeck: Modell %p '%s' [style%d]: Teil %d = %d, keine passenden Varianten (zu %d, offen %d), bleibt",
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
        Log("Gegner-Verdeck: Modell %p '%s' [style%d] Platz %d: %s (Modus %d, Wetter %s, Wurf %d), Teil %d %d -> %d", model,
            st.name.c_str(), style, slot, wantOpen ? "offen" : "geschlossen", g_oppRoofs,
            hint < 0 ? "unbekannt" : (hint ? "nass/Nacht" : "trocken/Tag"), roll, kPartStaticRoof, race41, want);
        if (want == race41)
        {
            return;
        }
        table[kPartStaticRoof] = want;
        RebuildGeometry(model, st);
    }
}
