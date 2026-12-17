// Car models: state per model, reading the .crp parts, rebuilding the geometry and the model hooks
// (load, update each frame, build a render layer).

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Adressen Porsche.exe v3.5 ----

    constexpr std::uintptr_t kCrpFind     = 0x59F530; // .crp: erster Eintrag mit Kennung
    constexpr std::uint32_t kTagAtri      = 0x41727469; // Kennung der Teile-Einträge
    constexpr std::uint32_t kTagBase      = 0x42617365; // Unter-Eintrag eines Teils: +0x44 Teil, +0x45 Variante

    // Render-Schicht (vtable 0x5B36AC): +4 Modell, +8 Schicht-Id, +0xC Liste, +0x10 Anzahl

    using CrpFindFn     = unsigned char * (__thiscall *)(void * crp, std::uint32_t tag, int a, int b);

    LoadFn     g_origLoad     = nullptr;
    UpdateFn   g_origUpdate   = nullptr;
    BuildGeoFn g_origBuildGeo = nullptr;

    // ---- Zustand je Modell ----

    // Einträge werden nicht gelöscht: einen Hook auf den Abbau eines Modells gibt es nicht (Adresse nicht bekannt), und
    // "lange nicht aktualisiert" hieße nicht "abgebaut" (Menü-Modelle könnten ein Rennen überdauern, nicht geprüft).
    // HookLoad setzt einen Eintrag zurück, wenn an derselben Adresse ein neues Modell entsteht.
    std::map< void *, ModelState > g_models;
    // Baujahr je Fahrzeug-Objekt aus dem zuletzt aktualisierten Modell (LfspHeadlightTintForCar, je Bild und Gegner).
    // Einträge alter Modelle (früheres Rennen) können dasselbe Fahrzeug-Objekt nennen, wenn es an derselben Adresse
    // neu entstanden ist; das jeweils letzte UpdateYear gilt.
    std::map< const void *, int > g_yearByCar;
    std::map< std::string, std::vector< PartInfo > > g_catalog;   // je Fahrzeugname: alle Teil/Variante-Paare
    std::map< std::string, std::vector< PartInfo > > g_animParts; // je Fahrzeugname: gebaute Teile mit Mesh-Animation
    std::map< std::string, std::vector< int > > g_feTables;          // "Auto.N": Varianten-Tabelle aus dem Menü
    int g_playerYear = 0; // Baujahr des Spielerautos im Rennen, 0 = unbekannt (Export LfspPlayerCarYear)

    // Wirkt die Taste auf dieses Modell? Menü: jedes Auto; Rennen: Spielerauto (oder alle mit ApplyTo = 1).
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

    // ---- Geometrie neu aufbauen (je Render-Schicht; R3DCarLOD__Build räumt die alte Liste selbst ab) ----
    // Liest vtable und Modell einer Schicht; false, wenn der Speicher nicht lesbar ist.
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

    // Gehört die gemerkte Schicht noch zu diesem Modell? Eine gelöschte Schicht hat eine andere vtable (siehe Layer).
    bool LayerValid(void * model, const Layer & l)
    {
        std::uint32_t vtable = 0;
        void * owner = nullptr;
        return ReadLayerHead(l.layer, vtable, owner) && vtable == l.vtable && owner == model;
    }

    // Name aus carSpecs (car + 0x760, gesetzt von Sim_SetupCarTasks für jedes Rennauto); false, wenn nicht lesbar.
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

    // Baujahr = die ersten vier Ziffern des .sim-Namens (alle 87 Dateien in CarData, auch "1951356 coupe1.3L").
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

    // Nach einem Neuaufbau zeigt die Engine ein animiertes Teil (Heckspoiler) erst wieder, wenn es sich über eine
    // ganze Bildgrenze bewegt: R3DCarLOD__MorphMeshAnims liest die Bilddaten über einen Merker je Listeneintrag, der
    // nur bei einem Wechsel der Bildnummer neu gesucht wird (8.3d; Anstoßen um 0,01 bzw. 0,25 innerhalb desselben
    // Bildes half nicht). Deshalb nach dem Engine-Update jede Animation für ein Bild um ein ganzes Bild verstellen und
    // im nächsten Bild zurückstellen, sofern die Engine sie nicht selbst gesetzt hat.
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
                LogPoses(model, st, "naechstes Bild");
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

    // ---- Verformte Puffer animierter Teile über den Neuaufbau retten ----
    // R3DCarLOD__MorphMeshAnims schreibt die verformten Vertices eines animierten Teils in den Puffer Eintrag + 0x40
    // (16 Byte je Vertex). Für ein Bild ohne Daten (die Engine setzt den Heckspoiler ausgefahren auf Bild = max, z. B.
    // 4 bei 4 Bildern) schreibt sie nichts und lässt den Puffer stehen. Ein frisch aufgebauter Puffer bleibt dann leer,
    // der Spoiler fehlt bis zur nächsten Bewegung (8.3d). Deshalb Puffer vorher sichern und danach zurückschreiben.
    struct SavedPose
    {
        unsigned char * atri = nullptr;
        std::vector< unsigned char > data;
    };

    // Vertexanzahl wie in R3DCarLOD__MorphMeshAnims: Unter-Eintrag (dword[0x5E5084] & 0xFFFF0000 | Schicht-Id), drittes
    // Dword.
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

    // Ab LOD 2 (Schicht 3, 356_1: 28 statt 62 Teile) fehlt das animierte Verdeck-Teil. Mit den Menü-Varianten
    // (Teil 41 aus) fehlte dort das ganze Heck, sichtbar ohne FullCarDetail. Diese Schichten mit den Rennteilen bauen.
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
            Log("  Schicht %p Id 0x%X: ohne animiertes Verdeck, mit Rennteilen aufgebaut", l.layer,
                At<unsigned>(l.layer, 8));
        }
    }

    void RebuildGeometry(void * model, ModelState & st)
    {
        // Der Aufbau gibt Eintrag + 0x40 selbst frei und legt die Puffer aus der .crp neu an
        st.shifts.clear();
        st.shiftApplied = st.shiftFrom = st.shiftTo = 0.0f;
        st.shiftAnimating = false;
        st.reapplyShift = st.windowShiftOnly && st.windowsOpen;
        // Der Aufbau setzt animierte Teile auf Bild 0; Stellungen merken und danach wiederherstellen.
        float slotValues[kAnimSlotCount];
        for (int s = 0; s < kAnimSlotCount; ++s)
        {
            slotValues[s] = SlotValue(model, s);
        }
        unsigned rebuilt = 0;
        // Vorhandene Schichten neu befüllen. Neu anlegen wie das Menü (R3DObject__RecreateLayers) setzt die
        // Varianten-Tabelle zurück, Fenster und Verdeck wirken dann nicht (8.3d v3m, bis v9w RebuildMethod = 2).
        for (auto it = st.layers.begin(); it != st.layers.end();)
        {
            std::uint32_t vtable = 0;
            void * owner = nullptr;
            if (!ReadLayerHead(it->layer, vtable, owner) || vtable != it->vtable || owner != model)
            {
                Log("  Schicht %p nicht mehr gueltig (vtable %08X statt %08X, Modell %p), entfernt", it->layer, vtable,
                    it->vtable, owner);
                it = st.layers.erase(it);
                continue;
            }
            Log("  Schicht %p Id 0x%X: Neuaufbau", it->layer, At<unsigned>(it->layer, 8));
            if (At<unsigned>(it->layer, 8) == 1 && g_measure)
            {
                LogPoses(model, st, "vorher");
            }
            const auto poses = SavePoses(it->layer);
            g_origBuildGeo(it->layer, it->crp);
            const unsigned restored = RestorePoses(it->layer, poses);
            if (!poses.empty())
            {
                Log("  Schicht %p: %u von %u verformten Puffern zurueckgeschrieben", it->layer, restored,
                    static_cast<unsigned>(poses.size()));
            }
            if (At<unsigned>(it->layer, 8) == 1)
            {
                LogLayerParts(model, it->layer, "nach Neuaufbau");
            }
            ++rebuilt;
            ++it;
        }
        RebuildLodsWithoutRoof(model, st);
        for (int s = 0; s < kAnimSlotCount; ++s)
        {
            reinterpret_cast<SetAnimSlotFn>(kSetAnimSlot)(model, s, slotValues[s]);
            st.slotValues[s] = slotValues[s];
        }
        st.jiggle = 2;
        if (g_measure)
        {
            LogPoses(model, st, "nachher");
        }
        Log("  Modell %p: Geometrie neu aufgebaut (%u Schichten), Verdeck-Slot max %.2f", model, rebuilt,
            At<float>(model, kModelAnimSlots + kAnimSlotRoof * kAnimSlotSize + 0xC));
    }

    // ---- Teile-Katalog (alle Geometrie-Teile der .crp, wie R3DCarLOD__Build sie durchläuft) ----
    // Daten eines Teil-Eintrags: Unter-Eintrag 'Base', Teil/Variante bei +0x44/+0x45 (wie 0x43C282)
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

    // Gebaute Liste einer Schicht durchsuchen: Teile mit Mesh-Animation merken (vor allem im Menü).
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
                Log("Animiertes Teil '%s': Teil %d Variante %d -> Mesh-Animation %d", name.c_str(), info.part,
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
    // Auspuff-Endrohre (doc/AUSPUFF.md §3, §6): Teil 17 der feinsten Schicht (Id 1), schon in der Variante des Styles.
    // Punkte nach x sortiert, Gruppen bei Lücken über 0,12 m; je Gruppe x und y = Mitte, z = größtes z (Mündung hinten).
    // Doppelrohre enger als 0,12 m (901/914/930) werden ein Rohr, ihr Rauch liegt ohnehin zusammen.
    constexpr int kPartExhaust = 17;
    void ReadPipes(void * layer, ModelState & st)
    {
        std::vector< std::pair< float, int > > order; // x, Index in pts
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
        Log("Auspuff: Modell '%s' %u Rohr(e)%s%s", st.name.c_str(), static_cast<unsigned>(st.pipes.size() / 3), text,
            st.pipes.empty() ? " - kein Teil 17, Werte aus [Damage]" : "");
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
        // Schichten, die das Spiel inzwischen gelöscht hat (Neuanlage, z. B. Verdeck im Menü), nicht weiter mitführen:
        // sonst läsen LogPoses und Co. später freigegebenen Speicher.
        for (auto l = st.layers.begin(); l != st.layers.end();)
        {
            if (l->layer != layer && !LayerValid(model, *l))
            {
                if (g_measure)
                {
                    Log("Schicht: Modell %p '%s' Schicht %p geloescht, entfernt", model, st.name.c_str(), l->layer);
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
                Log("Schicht: Modell %p '%s' Schicht %p vtable %08X Id 0x%X: %d Teile", model, st.name.c_str(), layer,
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
            LogLayerParts(model, layer, "Aufbau durch Spiel");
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
        // Neues Auto an dieser Adresse: Leuchten und vorderste Scheinwerfer-Lage des alten Autos verwerfen,
        // sonst meldet LfspModelLamps dessen Leuchten weiter und die Scheinwerfer-Erkennung nimmt dessen z.
        ForgetModelLamps(model);
        auto & st = g_models[model];
        st = ModelState{};
        st.name = CarKey(name);
        st.windowToggleSeen = g_windowToggles;
        st.roofToggleSeen = g_roofToggles;
        Log("Laden: Modell %p Name '%s' -> '%s' (%s)", model, name ? name : "(null)", st.name.c_str(),
            InFrontend() ? "Menue" : "Rennen");
        return g_origLoad(model, name);
    }

    bool g_soundsOpen = false;
    bool g_oppRoofFresh = true;     // seit dem letzten Rennen war das Menü offen: neuer Zufall für die Gegner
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
            lfsp_weather::NoteFrontend(); // Zufallswetter erst nach dem Menü neu würfeln (nicht bei Neustart)
            g_oppRoofFresh = true;
        }
        else if (g_oppRoofFresh)
        {
            g_oppRoofFresh = false;
            g_oppRoofSeed = (GetTickCount() * 2654435761u) | 1u;
        }
        // Tasten und Pausenzustand gelten für alle Modelle: einmal je Bild genügt (bis v9u bei jedem Modell-Update).
        // Die Modelle eines Bildes werden kurz nacheinander aktualisiert: höchstens eine Abfrage je Millisekunde.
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
            if (st.reapplyShift && !st.shiftAnimating)
            {
                // Nach einem Neuaufbau (Verdeck, Spiel) die abgesenkten Scheiben wieder absenken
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
