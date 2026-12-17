// Traffic (phase 12): count per menu level, traffic models and colours, following distance, measurement log.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Verkehr (Phase 12): Messung ----
    // Rennaufbau im Menü kRaceSetup schreibt die Befehlsliste für das Rennen; Verkehrsautos legt er mit
    // kRaceCar (Typ 4, Name "Traffic") an, Modell aus dem Strecken-Datensatz +0x7C (7 IDs, i % 7).
    constexpr std::uintptr_t kRaceSetup   = 0x4ECF00;
    constexpr std::uintptr_t kRaceCar     = 0x4EEDA0;
    constexpr std::uintptr_t kModelById   = 0x4F4400;
    constexpr std::uintptr_t kSimAiConfig = 0x4068F0;
    constexpr std::uintptr_t kFeMode      = 0x690AAC; // Spielart im Menü (0 Einzelrennen, 4 Turnier ...)
    constexpr std::uintptr_t kCarModels   = 0x6919FC; // Zeiger auf Vektor der Fahrzeugmodelle (erstes short = ID)
    // Porsches (Art +0x1F4 = 0) mit vorhandener .crp (FE_RefreshCarListsForGameType)
    constexpr std::uintptr_t kPorscheModels = 0x6919F0;

    using RaceSetupFn   = void(__cdecl *)(int *);
    using RaceCarFn     = void(__fastcall *)(void *, void *, int, int *, int, const char *, int, char, char, char);
    using ModelByIdFn   = void *(__cdecl *)(short);
    using SimAiConfigFn = void(__cdecl *)();
    RaceSetupFn g_origRaceSetup = nullptr;
    RaceCarFn g_origRaceCar = nullptr;
    ModelByIdFn g_origModelById = nullptr;
    SimAiConfigFn g_origSimAiConfig = nullptr;
    std::uint32_t g_raceSetupEcx = 0;

    // Erste lesbare Zeichenkette in den ersten 0x100 Byte eines Datensatzes (nur Messung, Layout unbekannt)
    std::string FirstText(const void * rec)
    {
        const auto * b = static_cast<const unsigned char *>(rec);
        for (int i = 0; b && i < 0x100; ++i)
        {
            int n = 0;
            while (i + n < 0x100 && b[i + n] >= 0x20 && b[i + n] < 0x7F)
            {
                ++n;
            }
            if (n >= 3 && i + n < 0x100 && b[i + n] == 0)
            {
                char buf[64] = {};
                std::snprintf(buf, sizeof(buf), "+0x%X '%.*s'", i, n > 40 ? 40 : n, reinterpret_cast<const char *>(b + i));
                return buf;
            }
            i += n;
        }
        return "-";
    }

    void LogModelList()
    {
        static bool done = false;
        auto * vec = *reinterpret_cast<void ***>(kCarModels);
        if (done || !vec)
        {
            return;
        }
        done = true;
        auto ** begin = static_cast<void **>(vec[0]);
        auto ** end = static_cast<void **>(vec[1]);
        Log("Verkehr: %d Fahrzeugmodelle", static_cast<int>(end - begin));
        for (auto ** it = begin; it < end; ++it)
        {
            Log("Verkehr:  Modell ID %d @%08X %s", *static_cast<short *>(*it), reinterpret_cast<unsigned>(*it),
                FirstText(*it).c_str());
        }
    }

    // Name eines Verkehrsmodells: Zeichenkette ab Datensatz + 2 (wie FEData/Data/nfs5.car, z. B. "EAS10", "Eden 1 Traffic")
    const char * ModelName(void * rec)
    {
        return static_cast<const char *>(rec) + 2;
    }

    bool NameInList(const std::vector<std::string> & list, void * rec)
    {
        for (const auto & n : list)
        {
            if (_stricmp(n.c_str(), ModelName(rec)) == 0)
            {
                return true;
            }
        }
        return false;
    }

    // Darf das Modell auf dieser Strecke fahren? track = Strecken-Datensatz (7 Verkehrs-IDs bei +0x7C, nfs5.trk)
    bool InTrafficPool(void * rec, const char * track)
    {
        if (!g_trafficPoolNames.empty() && !NameInList(g_trafficPoolNames, rec))
        {
            return false;
        }
        if (!NameInList(g_trafficTrackOnly, rec))
        {
            return true;
        }
        const short id = *static_cast<short *>(rec);
        const auto * ids = reinterpret_cast<const short *>(track + 0x7C);
        for (int i = 0; track && i < 7; ++i)
        {
            if (ids[i] == id)
            {
                return true;
            }
        }
        return false;
    }

    // Zufälliges Verkehrsmodell aus dem Pool; Beutel-Verfahren: jedes Modell einmal, dann neu mischen.
    // Der Beutel gilt je Strecke: neue Strecke = neu füllen (Schneepflug-Regel hängt an der Strecke).
    void * PickTrafficModel(const char * track)
    {
        static std::vector<void *> bag;
        static const char * bagTrack = nullptr;
        static void * bagModels = nullptr; // Anfang der Modellliste beim Füllen: neue Liste = Zeiger im Beutel ungültig
        static int bagGeneration = -1;     // g_configGeneration beim Füllen: Models/TrackOnly per ReloadKey geändert
        static std::uint32_t seed = GetTickCount() | 1;
        auto * vec = *reinterpret_cast<void ***>(kCarModels);
        if (!vec)
        {
            return nullptr;
        }
        if (track != bagTrack || vec[0] != bagModels || bagGeneration != g_configGeneration)
        {
            bag.clear();
            bagTrack = track;
            bagModels = vec[0];
            bagGeneration = g_configGeneration;
        }
        if (bag.empty())
        {
            for (auto ** it = static_cast<void **>(vec[0]); it < static_cast<void **>(vec[1]); ++it)
            {
                if (*it && InTrafficPool(*it, track))
                {
                    bag.push_back(*it);
                }
            }
            if (bag.empty())
            {
                Log("Verkehr: Models passt auf kein Modell, nehme die Strecke");
                return nullptr;
            }
        }
        seed = seed * 1664525u + 1013904223u;
        const std::size_t i = (seed >> 8) % bag.size();
        void * rec = bag[i];
        bag.erase(bag.begin() + static_cast<std::ptrdiff_t>(i));
        return rec;
    }

    // Rücksprung des Modell-Lookups in der Verkehrsschleife von kRaceSetup (Aufruf bei 0x4ED4DB)
    constexpr std::uintptr_t kTrafficLookupReturn = 0x4ED4E0;

    // ESI an der Aufrufstelle 0x4ED4DB = Strecken-Datensatz (das Spiel liest dort mov dx,[esi+edx*2+0x7C])
    std::uintptr_t g_lookupEsi = 0;

    // 12.6: Porsche statt Verkehrsmodell. Alle Fahrzeuge aus nfs5.car haben denselben Datensatz (Art +0x1F4:
    // 0 Porsche, 1 Verkehr, 2 Polizei); die Polizei-Porsches gehen schon denselben Weg (kCarInstance, kRaceCar).
    // Beutel wie oben, über alle verfügbaren Porsches.
    std::uint32_t g_porscheSeed = GetTickCount() | 1;

    void * PickPorsche()
    {
        static std::vector<void *> bag;
        static void * bagModels = nullptr; // wie PickTrafficModel
        auto * vec = *reinterpret_cast<void ***>(kPorscheModels);
        if (!vec)
        {
            return nullptr;
        }
        if (vec[0] != bagModels)
        {
            bag.clear();
            bagModels = vec[0];
        }
        if (bag.empty())
        {
            for (auto ** it = static_cast<void **>(vec[0]); it < static_cast<void **>(vec[1]); ++it)
            {
                if (*it && *reinterpret_cast<short *>(static_cast<char *>(*it) + 0x1F4) == 0)
                {
                    bag.push_back(*it);
                }
            }
            if (bag.empty())
            {
                return nullptr;
            }
        }
        g_porscheSeed = g_porscheSeed * 1664525u + 1013904223u;
        const std::size_t i = (g_porscheSeed >> 8) % bag.size();
        void * rec = bag[i];
        bag.erase(bag.begin() + static_cast<std::ptrdiff_t>(i));
        return rec;
    }

    void * __cdecl HookModelById(short id)
    {
        void * rec = g_origModelById(id);
        const bool traffic = reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == kTrafficLookupReturn;
        void * pick = (traffic && g_trafficRandom) ? PickTrafficModel(reinterpret_cast<const char *>(g_lookupEsi)) : nullptr;
        if (traffic && g_trafficPorsches > 0)
        {
            g_porscheSeed = g_porscheSeed * 1664525u + 1013904223u;
            if (static_cast<int>((g_porscheSeed >> 8) % 100) < g_trafficPorsches)
            {
                if (void * porsche = PickPorsche())
                {
                    pick = porsche;
                    Log("Verkehr: Porsche '%s' (ID %d) als Verkehrsauto", ModelName(pick), *static_cast<short *>(pick));
                }
            }
        }
        if (g_trafficMeasure)
        {
            const bool found = rec && *static_cast<short *>(rec) == id;
            Log("Verkehr: Modell-Lookup ID %d -> @%08X%s %s%s%s", id, reinterpret_cast<unsigned>(rec),
                found ? "" : " (nicht gefunden, erstes Modell)", rec ? FirstText(rec).c_str() : "",
                pick ? ", zufaellig ersetzt durch " : "", pick ? ModelName(pick) : "");
        }
        return pick ? pick : rec;
    }

    // ---- Verkehr (12.2): Anzahl je Menüstufe ----
    // kTrackRecord (cdecl, ECX wird durchgereicht) liefert in *traffic die Anzahl; im Einzelrennen 0/2/5/7 je Stufe.
    // Nur der Aufruf im Rennaufbau (0x4ED2B5) wird umgerechnet, danach kürzt das Spiel auf 9 Autos gesamt bzw. mit
    // [Cars] MaxCars auf MaxCars (InstallCarLimit setzt die Grenze in kRaceSetup).
    constexpr std::uintptr_t kTrackRecord = 0x4FC0B0;
    constexpr std::uintptr_t kTrafficCountReturn = 0x4ED2BA;
    using TrackRecordFn = char *(__cdecl *)(int, int *, char *, char *, int *);
    void * g_origTrackRecord = nullptr;
    std::uint32_t g_trackRecordEcx = 0;

    __declspec(naked) void TrackRecordOrig()
    {
        __asm {
            mov ecx, g_trackRecordEcx
            jmp g_origTrackRecord
        }
    }

    char * __cdecl HookTrackRecord(int mode, int * laps, char * rev, char * mirror, int * traffic)
    {
        const bool setup = reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == kTrafficCountReturn;
        char * rec = reinterpret_cast<TrackRecordFn>(&TrackRecordOrig)(mode, laps, rev, mirror, traffic);
        // Spielart 0/1 Einzelrennen, 2 Knockout: Menüwert. Turnier/Karriere (Tabellen 0/2/4/8) bleiben.
        if (setup && traffic && mode >= 0 && mode <= 2)
        {
            static const int kGame[4] = { 0, 2, 5, 7 };
            for (int stage = 1; stage < 4; ++stage)
            {
                if (*traffic == kGame[stage])
                {
                    Log("Verkehr: Stufe %d, Spiel %d -> %d Autos", stage, *traffic, g_trafficCount[stage]);
                    *traffic = g_trafficCount[stage];
                    break;
                }
            }
        }
        return rec;
    }

    __declspec(naked) void HookTrackRecordStub()
    {
        __asm {
            mov g_trackRecordEcx, ecx
            jmp HookTrackRecord
        }
    }

    // Vorstufe: ESI des Aufrufers sichern, dann normal in HookModelById (cdecl, gleiche Argumente)
    __declspec(naked) void HookModelByIdStub()
    {
        __asm {
            mov g_lookupEsi, esi
            jmp HookModelById
        }
    }

    void __fastcall HookRaceCar(void * obj, void *, int slot, int * cursor, int type, const char * name, int mode,
                                char p6, char p7, char p8)
    {
        if (obj)
        {
            Log("Verkehr: Auto Slot %d Typ %d Name '%s' Datei '%s' Spec '%s'", slot, type, name ? name : "",
                static_cast<char *>(obj) + 0x38, static_cast<char *>(obj) + 0x83);
        }
        g_origRaceCar(obj, nullptr, slot, cursor, type, name, mode, p6, p7, p8);
    }

    void __cdecl RaceSetupBefore(int *)
    {
        Log("Verkehr: Rennaufbau beginnt, Spielart %d", *reinterpret_cast<int *>(kFeMode));
        if (g_forceCops)
        {
            // [Debug] ForceCops: Cheat 5 (Maske 0x65B940) macht aus dem Einzelrennen (Spielart 0) eine Verfolgungsjagd:
            // kRaceSetup legt dann 4 Polizeiautos (Modelle Strecke +0x8A) an und schreibt COPS = 1 (Befehl 0x15)
            *reinterpret_cast<unsigned *>(0x65B940) |= 1u << 5;
            Log("ForceCops: Cheat 5 gesetzt (Verfolgungsjagd im Einzelrennen)");
        }
        LogModelList();
    }

    void __cdecl RaceSetupAfter(int * cursor)
    {
        // Letzter Befehl des Aufbaus ist (0x26, Gesamtzahl der Autos)
        const int * end = reinterpret_cast<int *>(*cursor);
        Log("Verkehr: Rennaufbau fertig, letzter Befehl 0x%X = %d", end[-2], end[-1]);
    }

    // kRaceSetup endet mit ret (cdecl, ein Argument), Ghidra zeigt es als thiscall. v7k/v7l hängten sich als
    // thiscall ein (ret 4) und zerstörten den Stapel. ECX wird unverändert ans Original weitergegeben.
    __declspec(naked) void HookRaceSetup()
    {
        __asm {
            mov  g_raceSetupEcx, ecx
            push dword ptr [esp + 4]
            call RaceSetupBefore
            add  esp, 4
            mov  ecx, g_raceSetupEcx
            push dword ptr [esp + 4]
            call g_origRaceSetup
            add  esp, 4
            push dword ptr [esp + 4]
            call RaceSetupAfter
            add  esp, 4
            ret
        }
    }

    void __cdecl HookSimAiConfig()
    {
        g_origSimAiConfig();
        const int count = *reinterpret_cast<int *>(kCarListCount);
        Log("Verkehr: Simulation %d Autos (NUMCARS %d, Objekte %d), TRAFFIC_DENSITY %d", count,
            *reinterpret_cast<int *>(0x658080), *reinterpret_cast<int *>(0x65807C), *reinterpret_cast<int *>(0x657420));
        for (int i = 0; i < count && i < g_maxCars; ++i)
        {
            auto * car = reinterpret_cast<char *>(CarAt(static_cast<std::uint32_t>(i)));
            if (car)
            {
                const unsigned flags = *reinterpret_cast<unsigned *>(car + 0x52C);
                Log("Verkehr:  Auto %d @%08X Flags 0x%X%s", i, reinterpret_cast<unsigned>(car), flags,
                    (flags & 0x10) ? " (Verkehr)" : (flags & 0x20) ? " (Polizei)" : "");
            }
        }
    }

    void InstallTrafficCount()
    {
        static const unsigned char kTrackBytes[] = { 0x81, 0xEC, 0xD8, 0x00, 0x00, 0x00 };
        InstallHook("Verkehr Anzahl je Stufe", kTrackRecord, kTrackBytes, sizeof(kTrackBytes),
                    reinterpret_cast<void *>(&HookTrackRecordStub), &g_origTrackRecord);
    }

    // 12.4g: Einsetzen der Verkehrsautos (VERKEHR.md §4d). Ein Auto, das aus dem Bild fällt, wartet im Zustand
    // AIState_Purgatory zufällig 1..Tabelle[Anzahl Verkehrsautos] Takte (0x5CC4A0, 12 Einträge 25..1200) und fährt
    // wieder ein, solange weniger als Tabelle 0x5CC480 (5, im Modus 1: 1) fahren. Ab 12 Verkehrsautos las das Spiel
    // hinter der Tabelle (Index 15 = 12 Takte): alle warteten fast nicht, mehrere setzten an derselben Stelle ein.
    // Index ist die Anzahl der Verkehrsautos, höchstens MaxCars - 1; ein Eintrag Reserve.
    std::int32_t g_trafficDelay[kMaxCarsLimit + 1] = {};
    std::int32_t g_trafficActiveTable[8] = {};

    void InstallTrafficSpawn()
    {
        static const unsigned char kDelayBytes[]  = { 0x0F, 0xAF, 0x04, 0x8D, 0xA0, 0xC4, 0x5C, 0x00 };
        static const unsigned char kActiveBytes[] = { 0x8B, 0x3C, 0x95, 0x80, 0xC4, 0x5C, 0x00 };
        const auto * game = reinterpret_cast<const std::int32_t *>(0x5CC4A0);
        for (int i = 0; i <= kMaxCarsLimit; ++i)
        {
            g_trafficDelay[i] = i < 12 ? game[i] : game[11] + 100 * (i - 11);
        }
        const auto * active = reinterpret_cast<const std::int32_t *>(0x5CC480);
        for (int i = 0; i < 8; ++i)
        {
            g_trafficActiveTable[i] = active[i] == 5 ? g_trafficActive : active[i];
        }
        unsigned char delay[sizeof(kDelayBytes)];
        unsigned char act[sizeof(kActiveBytes)];
        std::memcpy(delay, kDelayBytes, sizeof(delay));
        std::memcpy(act, kActiveBytes, sizeof(act));
        const auto delayAddr = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(g_trafficDelay));
        const auto activeAddr = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(g_trafficActiveTable));
        std::memcpy(delay + 4, &delayAddr, 4);
        std::memcpy(act + 3, &activeAddr, 4);
        if (g_maxCars > kGameCars)
        {
            PatchBytes("Verkehr Wartezeit je Anzahl", 0x40DEA0, kDelayBytes, delay, sizeof(delay));
        }
        if (g_trafficActive != 5)
        {
            PatchBytes("Verkehr gleichzeitig", 0x40E09C, kActiveBytes, act, sizeof(act));
        }
    }

    // 12.7: Spurwahl (VERKEHR.md §4c). AI_ScoreOncomingLane zieht von der Wertung der Spuren auf der Gegenfahrbahn für
    // Verkehrsautos nur 12 ab; ein langsameres Auto davor wiegt mehr, also schert der Verkehr aus, ohne schneller zu
    // sein. Mit Overtake = 0 wird der Abzug -1000: Verkehr bleibt auf seiner Seite und kehrt sonst dorthin zurück.
    void InstallTrafficOvertake()
    {
        static const unsigned char kOld[] = { 0xC7, 0x44, 0x24, 0x08, 0x00, 0x00, 0x40, 0xC1 }; // MOV [ESP+8],-12.0f
        static const unsigned char kNew[] = { 0xC7, 0x44, 0x24, 0x08, 0x00, 0x00, 0x7A, 0xC4 }; // MOV [ESP+8],-1000.0f
        PatchBytes("Verkehr nicht ueber die Gegenfahrbahn", 0x401A21, kOld, kNew, sizeof(kOld));
    }

    // 12.7b/B31: Folgeregel (VERKEHR.md §4c, BUGS.md B31). AI_ScoreCarsInLanes 0x401F20 gibt je Spur ein Höchsttempo
    // = Tempo des Vordermanns + max(0, round(d) − 2) · k. d ist Mitte zu Mitte (AI_RouteDistExact), über ±12 m nur in
    // 6-m-Abschnitten. Folgen: Verkehr ist bei jeder echten Lücke schneller als der Vordermann (bei Berührung
    // d ≈ 4,5 m noch +0,33 m/s, hinter einem Bus mehr), und unter dem Sollabstand gibt es nichts, was ihn zurückfallen
    // lässt. Der alte Byte-Patch (Sollabstand G statt 2) half nur halb: Mitte zu Mitte ohne Länge, bei 18 m (Abschnitt)
    // noch +7,5 m/s, ab 12 m sofort Tempo des Vordermanns ohne Bremsweg, danach kein Zurückfallen.
    // Hook an 0x402095 (nach der Fensterprüfung, vor der Zuschlagsrechnung): für Verkehr (Flag 0x10) Lücke Stoßstange
    // zu Stoßstange (halbe Längen +0x3B0 beider Autos abziehen), Soll = FollowGap + Zeitlücke × eigenes Tempo,
    // darüber Annäherung mit halber Bremsverzögerung (trafcfg [+0x1014]+0x80), darunter langsamer als der Vordermann,
    // nie rückwärts. Gegner und Polizei rechnen wie das Spiel.
    int g_followLogCount = 0;

    void __cdecl TrafficFollowLimits(const std::uint8_t * self, const std::uint8_t * other, std::uint8_t * frame)
    {
        auto & outA = *reinterpret_cast<float *>(frame - 0x08); // rein: Abstand roh (AI_RouteDistExact), raus: Grenze A
        auto & outB = *reinterpret_cast<float *>(frame - 0x14); // raus: Grenze B
        const float kA = *reinterpret_cast<const float *>(frame - 0x0C);
        const float kB = *reinterpret_cast<const float *>(frame - 0x10);
        const float raw = outA;
        const int dir = *reinterpret_cast<const std::int32_t *>(self + 0xEB0);
        const float vLead = *reinterpret_cast<const float *>(other + 0xEC0);
        const std::uint32_t flags = *reinterpret_cast<const std::uint32_t *>(self + 0x52C);
        // FollowGap 0 (per ReloadKey, der Hook bleibt bis zum Neustart) heißt wie bei Verkehr "wie das Spiel"
        if ((flags & 0x10) == 0 || g_trafficFollowGap <= 0)
        {
            // wie das Spiel (0x402095..0x402115)
            int s;
            if (dir == 1)
            {
                s = static_cast<int>(std::lrint(raw)) - 2;
                if ((flags & 0x28) != 0 && s < 1)
                {
                    s = 1;
                }
                if (s < 0)
                {
                    s = 0;
                }
            }
            else
            {
                s = static_cast<int>(std::lrint(raw)) + 2;
                if ((flags & 0x28) != 0 && s > 1)
                {
                    s = -1;
                }
                if (s > 0)
                {
                    s = 0;
                }
            }
            outA = static_cast<float>(s) * kA + vLead;
            outB = static_cast<float>(s) * kB + vLead;
            return;
        }
        const float sign = dir == 1 ? 1.0f : -1.0f;
        const float halfSelf = *reinterpret_cast<const float *>(self + 0x3B0);
        const float halfOther = *reinterpret_cast<const float *>(other + 0x3B0);
        const float vOwn = std::fabs(*reinterpret_cast<const float *>(self + 0xEC0));
        const float vLeadF = sign * vLead;
        const float gap = sign * raw - halfSelf - halfOther;
        const float want = static_cast<float>(g_trafficFollowGap) + vOwn * static_cast<float>(g_trafficFollowTime) * 0.1f;
        float brake = 3.0f;
        const auto cfg = *reinterpret_cast<const std::uintptr_t *>(self + 0x1014);
        if (cfg != 0)
        {
            brake = *reinterpret_cast<const float *>(cfg + 0x80);
            const float boost = *reinterpret_cast<const float *>(self + 0x108C);
            if (boost > 1.0f)
            {
                brake *= boost;
            }
        }
        const float decel = std::clamp(0.5f * brake, 0.75f, 6.0f);
        float vA = gap > want ? vLeadF + std::sqrt(2.0f * decel * (gap - want)) : vLeadF - 0.5f * (want - gap);
        if (vA < 0.0f)
        {
            vA = 0.0f;
        }
        const float ratio = kA != 0.0f ? kB / kA : 0.45f;
        float vB = vLeadF + (vA - vLeadF) * ratio;
        if (vB < 0.0f)
        {
            vB = 0.0f;
        }
        outA = sign * vA;
        outB = sign * vB;
        if (g_followLogCount < 8 && (g_trafficMeasure || g_followLogCount < 3))
        {
            ++g_followLogCount;
            Log("Verkehr Abstand: halbe Laengen %.2f/%.2f, Luecke %.1f m, Soll %.1f m, Bremse %.2f, Vordermann %.1f m/s, "
                "eigen %.1f m/s -> %.1f m/s", halfSelf, halfOther, gap, want, brake, vLeadF, vOwn, vA);
        }
    }

    // Ersetzt 0x402095 CMP ECX,1 / JNZ (5 Byte). ESI = eigenes Auto, EDI = Vordermann, EBP = Rahmen.
    // Weiter bei 0x402118 mit den Flags von TEST [EDI+0xEA8],[EBP-0x2C] und EAX = Maske der eigenen Spur.
    __declspec(naked) void TrafficFollowDetour()
    {
        __asm
        {
            push ebp
            push edi
            push esi
            call TrafficFollowLimits
            add esp, 12
            mov eax, [ebp - 0x2C]
            mov ecx, [edi + 0xEA8]
            test ecx, eax
            push 0x402118
            ret
        }
    }

    constexpr std::uint32_t kSprayTag = 0x50535457; // WTSP
    LoadParticlesFn g_origLoadParticles = nullptr;

    unsigned char * FindParticleNode(unsigned char * node, unsigned char * head, std::uint32_t tag, int depth)
    {
        // Zur Sicherheit: jeder Zeiger wird geprueft, Fehlgriffe werden abgefangen
        __try
        {
            while (node && node != head && depth < 64)
            {
                if (reinterpret_cast<std::uintptr_t>(node) < 0x10000 || IsBadReadPtr(node, 0x14 + 0x74))
                {
                    return nullptr;
                }
                const std::uint32_t key = *reinterpret_cast<std::uint32_t *>(node + 0x10);
                if (key == tag)
                {
                    return node;
                }
                node = *reinterpret_cast<unsigned char **>(node + (tag < key ? 8 : 0xC));
                ++depth;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        return nullptr;
    }

    void __fastcall HookLoadParticles(void * holder)
    {
        g_origLoadParticles(holder);
        // Erste Fassung nahm map als Kopf und las bei +4 die Anzahl (0x47) als Wurzel -> Absturz.
        auto * map = holder && !IsBadReadPtr(holder, 4) ? *static_cast<unsigned char **>(holder) : nullptr;
        auto * head = map && !IsBadReadPtr(map, 8) ? *reinterpret_cast<unsigned char **>(map) : nullptr;
        unsigned char * node = head && !IsBadReadPtr(head, 0x10) ? FindParticleNode(*reinterpret_cast<unsigned char **>(head + 4), head, kSprayTag, 0) : nullptr;
        if (!node)
        {
            Log("Gischt: System WTSP nicht gefunden (%u Systeme), Farbe unveraendert", map && !IsBadReadPtr(map, 8) ? reinterpret_cast<unsigned *>(map)[1] : 0u);
            return;
        }
        auto * colour = reinterpret_cast<std::uint32_t *>(node + 0x14 + 0x6C);
        if (colour[0] != 0x38599BD0u || colour[1] != 0x1C5A9ABCu)
        {
            Log("Gischt: Farben %08X/%08X nicht original, unveraendert", colour[0], colour[1]);
            return;
        }
        const std::uint32_t rgb = static_cast<std::uint32_t>(g_sprayColour);
        colour[0] = (colour[0] & 0xFF000000u) | rgb;
        colour[1] = (colour[1] & 0xFF000000u) | rgb;
        Log("Gischt: Farbe %08X/%08X", colour[0], colour[1]);
    }

    void InstallTrafficFollowGap()
    {
        static const unsigned char kOld[] = { 0x83, 0xF9, 0x01, 0x75, 0x2A }; // CMP ECX,1 / JNZ 0x4020C4
        PatchJump("Verkehr Abstand (Luecke + Zeitluecke)", 0x402095, kOld, sizeof(kOld),
                  reinterpret_cast<void *>(&TrafficFollowDetour));
    }

    // 12.8: Lacke des Verkehrs (VERKEHR.md §3). Die Verkehrsschleife von kRaceSetup würfelt vier Zufallsbytes
    // (Sys_Rand) und gibt sie als alle vier Farben (ARGB, wie car[N].colorconfig in fe_out.txt) an kCarInstance
    // (thiscall, ret 0x1C). LFSP leitet nur diesen Aufruf (0x4ED542) um und setzt eine Farbe aus [Traffic] Colours,
    // nach Gewicht gezogen und in der Helligkeit leicht gestreut.
    constexpr std::uintptr_t kCarInstance = 0x4EE3B0;
    constexpr std::uintptr_t kTrafficColourCall = 0x4ED542;
    std::uint32_t g_colourSeed = GetTickCount() | 1;

    // Gewichte aller Lacke; 0 = keine Lacke (Liste leer, z. B. nach dem Neuladen mit leerem Colours)
    int TrafficColourTotal()
    {
        int total = 0;
        for (const auto & c : g_trafficColours)
        {
            total += c.second;
        }
        return total;
    }

    // Nur mit TrafficColourTotal() > 0 aufrufen
    std::uint32_t PickTrafficColour(int total)
    {
        g_colourSeed = g_colourSeed * 1664525u + 1013904223u;
        int roll = static_cast<int>((g_colourSeed >> 8) % static_cast<std::uint32_t>(total));
        std::uint32_t rgb = g_trafficColours.back().first;
        for (const auto & c : g_trafficColours)
        {
            if (roll < c.second)
            {
                rgb = c.first;
                break;
            }
            roll -= c.second;
        }
        // Helligkeit ±6 %, damit gleiche Lacke nicht völlig gleich aussehen
        g_colourSeed = g_colourSeed * 1664525u + 1013904223u;
        const float scale = 0.94f + 0.12f * static_cast<float>((g_colourSeed >> 8) & 0xFF) / 255.0f;
        std::uint32_t out = 0xFF000000u;
        for (int shift = 0; shift <= 16; shift += 8)
        {
            const float v = static_cast<float>((rgb >> shift) & 0xFF) * scale;
            out |= static_cast<std::uint32_t>(v > 255.0f ? 255.0f : v) << shift;
        }
        return out;
    }

    void * __fastcall HookTrafficColour(void * self, void *, int * rec, int c0, int c1, int c2, int c3, int p6, int p7)
    {
        using CarInstanceFn = void *(__fastcall *)(void *, void *, int *, int, int, int, int, int, int);
        // ColourRandom: dieser Anteil behält die Zufallsfarbe des Spiels. Ohne Lacke (Colours nach dem Neuladen leer)
        // immer die Zufallsfarbe, sonst teilte PickTrafficColour durch 0.
        const int total = TrafficColourTotal();
        g_colourSeed = g_colourSeed * 1664525u + 1013904223u;
        if (total <= 0 || static_cast<int>((g_colourSeed >> 8) % 100) < g_trafficColourRandom)
        {
            return reinterpret_cast<CarInstanceFn>(kCarInstance)(self, nullptr, rec, c0, c1, c2, c3, p6, p7);
        }
        const int colour = static_cast<int>(PickTrafficColour(total));
        return reinterpret_cast<CarInstanceFn>(kCarInstance)(self, nullptr, rec, colour, colour, colour, colour, p6, p7);
    }

    void InstallTrafficColours()
    {
        static const unsigned char kOld[] = { 0xE8, 0x69, 0x0E, 0x00, 0x00 }; // CALL 0x4EE3B0
        unsigned char call[5] = { 0xE8 };
        const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&HookTrafficColour) -
                                                   (kTrafficColourCall + 5));
        std::memcpy(call + 1, &rel, 4);
        PatchBytes("Verkehr Lacke", kTrafficColourCall, kOld, call, sizeof(call));
    }

    void InstallTrafficModels()
    {
        static const unsigned char kModelBytes[] = { 0xA1, 0xFC, 0x19, 0x69, 0x00 };
        InstallHook("Verkehr Modell-Lookup", kModelById, kModelBytes, sizeof(kModelBytes),
                    reinterpret_cast<void *>(&HookModelByIdStub), reinterpret_cast<void **>(&g_origModelById));
    }

    void InstallTrafficMeasure()
    {
        static const unsigned char kSetupBytes[] = { 0x83, 0xEC, 0x2C, 0x53, 0x55 };
        static const unsigned char kCarBytes[]   = { 0x81, 0xEC, 0x28, 0x01, 0x00, 0x00 };
        static const unsigned char kSimBytes[]   = { 0x83, 0xEC, 0x64, 0x53, 0x56 };
        InstallHook("Verkehr Rennaufbau", kRaceSetup, kSetupBytes, sizeof(kSetupBytes),
                    reinterpret_cast<void *>(&HookRaceSetup), reinterpret_cast<void **>(&g_origRaceSetup));
        InstallHook("Verkehr Auto-Befehle", kRaceCar, kCarBytes, sizeof(kCarBytes),
                    reinterpret_cast<void *>(&HookRaceCar), reinterpret_cast<void **>(&g_origRaceCar));
        InstallHook("Verkehr KI-Aufbau", kSimAiConfig, kSimBytes, sizeof(kSimBytes),
                    reinterpret_cast<void *>(&HookSimAiConfig), reinterpret_cast<void **>(&g_origSimAiConfig));
    }
}
