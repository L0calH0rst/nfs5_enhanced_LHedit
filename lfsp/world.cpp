// Track: detail level and range of the track sections ([World] TrackDetail, TrackRange), object culling for the
// water reflection (B15) and the queue list export for dx11z.

#include "lfsp_internal.h"

namespace lfsp
{
    // B15: EAGL__Camera__SphereVisible (thiscall: Kamera, Kugelmitte, Radius) verwirft Objekte, deren Kugel ganz
    // außerhalb des Sichtfelds liegt. Knapp neben dem Bild stehende Objekte spiegeln sich aber ins Bild
    // (Wasserspiegelung, dx11z).
    void * g_sphereOrig = nullptr;
    unsigned __fastcall SphereHook(void * self, void *, const float * centre, float radius)
    {
        using Fn = unsigned(__fastcall *)(void *, void *, const float *, float);
        return reinterpret_cast<Fn>(g_sphereOrig)(self, nullptr, centre, radius * g_cullRadiusScale);
    }
    // B15: EAGL_ResetClip (thiscall) legt das Clip-Rechteck der Polygone fest (+0x2C/+0x30 min, +0x38/+0x3C max in
    // Bildpunkten) = Bildrand. Gespiegelt endet alles an dieser Kante; erweitert um [World] ClipMargin (Anteil der
    // Bildgröße je Seite) kommen die Teile neben dem Bild bei dx11z an, das sie selbst am Bildrand abschneidet.
    float g_clipMargin = 0.5f;
    void * g_clipRectOrig = nullptr;
    void __fastcall ClipRectHook(unsigned char * self, void *)
    {
        using Fn = void(__fastcall *)(void *, void *);
        reinterpret_cast<Fn>(g_clipRectOrig)(self, nullptr);
        float * min = reinterpret_cast<float *>(self + 0x2C);
        float * max = reinterpret_cast<float *>(self + 0x38);
        for (int i = 0; i < 2; ++i)
        {
            const float extra = (max[i] - min[i]) * g_clipMargin;
            min[i] -= extra;
            max[i] += extra;
        }
    }

    // B19: Entfernung² des Abschnitts vor dem Vergleich mit den Reichweiten skalieren (ersetzt 0x450E48..0x450E50:
    // FILD qword [EBP-0x10]; LEA EAX,[ESI+ESI*2]; FSTP float [EBP-0xC]). [EBP-0xC] dient nur diesem Vergleich,
    // die Sortier-Entfernung der Warteschlange (param_2) bleibt unverändert.
    // B21: Strecken-Objekte ohne 0x20000/0x10000/0x100000 kommen hier an (0x450F81). Das Spiel zeichnet sie nur
    // mit 0x40000 und gesetztem Detail-Schalter 0x6197E6, alle anderen verwirft es stillschweigend.
    // Rückgabe 1 = zeichnen (weiter bei 0x450F91, deckende Warteschlange), 0 = verwerfen (0x450FA0).
    std::set< std::uint32_t > g_skipFlagsSeen;
    std::set< const void * > g_skipDumped;
    DWORD g_skipKeyTick = 0;
    DWORD g_skipDumpUntil = 0;
    bool g_skipKeyDown = false;
    unsigned g_skipDumpCount = 0;

    // B21: Auswahl der Detailstufe je Abschnitt (ersetzt 0x450E86..0x450E8C: LEA EAX,[ESI+ESI*2];
    // LEA EDX,[EDI+EAX*4+0x64]). header = Kopf des Abschnitts (EDI), chosen = Stufe des Spiels (ESI),
    // dist2 = Entfernung² (param_2). Rückgabe: zu zeichnende Stufe. Auf Taste werden die Stufen-Tabellen
    // der Abschnitte nahe der Kamera protokolliert.
    std::set< const void * > g_levelDumped;
    DWORD g_levelKeyTick = 0;
    DWORD g_levelDumpUntil = 0;
    bool g_levelKeyDown = false;
    unsigned g_levelDumpCount = 0;

    unsigned __cdecl TrackLevelSelect(const std::uint8_t * header, unsigned chosen, float dist2)
    {
        const unsigned count = *reinterpret_cast<const std::uint32_t *>(header + 0x0C);
        unsigned use = chosen;
        if (g_trackDetail == 1 || g_trackDetail == 2)
        {
            use = 0;
        }
        else if (g_trackDetail == 3 && count > 0)
        {
            use = count - 1;
        }

        const DWORD now = GetTickCount();
        if (now - g_levelKeyTick >= 15)
        {
            g_levelKeyTick = now;
            const bool down = GameKeyDown(g_trackDiagKey);
            if (down && !g_levelKeyDown)
            {
                g_levelDumpUntil = now + 100;
                g_levelDumped.clear();
                g_levelDumpCount = 0;
                const auto * cam = reinterpret_cast<const float *>(
                    *reinterpret_cast<const std::uintptr_t *>(*reinterpret_cast<const std::uintptr_t *>(0x628130) + 0x10) +
                    0x34);
                Log("B21: Messung (Taste), Kamera %.1f %.1f %.1f, TrackDetail %d", cam[0], cam[1], cam[2], g_trackDetail);
            }
            g_levelKeyDown = down;
        }
        const float dist = dist2 > 0.0f ? std::sqrt(dist2) : 0.0f;
        if (static_cast<int>(g_levelDumpUntil - now) > 0 && dist < 150.0f && g_levelDumpCount < 200 &&
            g_levelDumped.insert(header).second)
        {
            ++g_levelDumpCount;
            Log("B21:   Abschnitt %p Flags 0x%08X, Abstand %.1f, %u Stufen, Spiel %u, gezeichnet %u", static_cast<const void *>(header),
                *reinterpret_cast<const std::uint32_t *>(header), dist, count, chosen, use);
            for (unsigned i = 0; i < count && i < 8; ++i)
            {
                const std::uint8_t * e = header + 0x64 + i * 12;
                Log("B21:     Stufe %u: Objekte %u, Meshes %u, Ids %u..%u, Reichweite %u", i, e[0], e[1],
                    *reinterpret_cast<const std::uint16_t *>(e + 4), *reinterpret_cast<const std::uint16_t *>(e + 6),
                    *reinterpret_cast<const std::uint16_t *>(e + 10));
            }
        }
        return use;
    }

    __declspec(naked) void TrackLevelDetour()
    {
        __asm
        {
            pushad
            push dword ptr [ebp + 0x0C]
            push esi
            push edi
            call TrackLevelSelect
            add esp, 12
            mov [esp + 28], eax
            popad
            lea eax, [eax + eax * 2]
            lea edx, [edi + eax * 4 + 0x64]
            push 0x450E8D
            ret
        }
    }

    int __cdecl TrackSkipCheck(std::uint32_t flags, const float * item)
    {
        const bool detail = *reinterpret_cast<const volatile std::uint8_t *>(0x6197E6) != 0;
        if ((flags & 0x40000) != 0 && detail)
        {
            return 1;
        }
        if (g_skipFlagsSeen.insert(flags).second)
        {
            Log("B21: verworfenes Strecken-Objekt, neue Flags 0x%08X (Detail-Schalter %d), erstes %p bei %.1f %.1f %.1f",
                flags, detail ? 1 : 0, static_cast<const void *>(item), item[2], item[3], item[4]);
        }

        // Taste: ein kurzes Fenster lang alle verworfenen Objekte nahe der Kamera protokollieren.
        const DWORD now = GetTickCount();
        if (now - g_skipKeyTick >= 15)
        {
            g_skipKeyTick = now;
            const bool down = GameKeyDown(g_trackDiagKey);
            if (down && !g_skipKeyDown)
            {
                g_skipDumpUntil = now + 100;
                g_skipDumped.clear();
                g_skipDumpCount = 0;
                const auto * cam = reinterpret_cast<const float *>(
                    *reinterpret_cast<const std::uintptr_t *>(*reinterpret_cast<const std::uintptr_t *>(0x628130) + 0x10) +
                    0x34);
                Log("B21: Messung (Taste), Kamera %.1f %.1f %.1f", cam[0], cam[1], cam[2]);
            }
            g_skipKeyDown = down;
        }
        if (static_cast<int>(g_skipDumpUntil - now) > 0 && g_skipDumpCount < 300 && g_skipDumped.insert(item).second)
        {
            const auto * cam = reinterpret_cast<const float *>(
                *reinterpret_cast<const std::uintptr_t *>(*reinterpret_cast<const std::uintptr_t *>(0x628130) + 0x10) + 0x34);
            const float dx = item[2] - cam[0];
            const float dy = item[3] - cam[1];
            const float dz = item[4] - cam[2];
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist < 200.0f)
            {
                ++g_skipDumpCount;
                Log("B21:   verworfen %p Flags 0x%08X +4 0x%08X bei %.1f %.1f %.1f, Abstand %.1f", static_cast<const void *>(item),
                    flags, reinterpret_cast<const std::uint32_t *>(item)[1], item[2], item[3], item[4], dist);
            }
        }
        return g_trackDiag == 2 ? 1 : 0;
    }

    // Ersetzt 0x450F81..0x450F90 (TEST EAX,0x40000; JZ; MOV AL,[0x6197E6]; TEST AL,AL; JZ). EAX = Flags, ESI = Objekt.
    __declspec(naked) void TrackFlagDetour()
    {
        __asm
        {
            pushad
            push esi
            push eax
            call TrackSkipCheck
            add esp, 8
            mov [esp + 28], eax
            popad
            test eax, eax
            jz skip
            push 0x450F91
            ret
        skip:
            push 0x450FA0
            ret
        }
    }

    // 3C.4 F2 (doc/BUGS.md §2.1, M2): Faktor auf die Entfernung² für den Reichweiten-Vergleich in QueueChunk.
    // D ist die Sichtweite der Ansicht, die gerade gezeichnet wird: R_ViewBegin legt sie in [Kontext + 0x10] ab,
    // R_DrawMainView setzt dort +0x124 = [0x6197CC], R_DrawMirrorView +0x124 = max([0x6197CC] / 3, 50).
    // [0x6197CC] selbst bleibt im Spiegel gleich, deshalb gilt der Wert der Ansicht. ctx = [0x628130] (QueueChunk [EBP-4]).
    constexpr float kStockViewMax = 600.0f; // höchste Sichtweite im Original (.key-Werte 149..600 m, ohne Datei 600)
    float g_trackScaleD = -1.0f;            // D der letzten Berechnung (Zwischenspeicher)
    float g_trackScaleOut = 1.0f;           // 1/f² dazu
    DWORD g_trackScaleLogTick = 0;
    float g_trackLogD[2] = {};              // je Ansicht (0 Haupt, 1 Spiegel, Kontext +0x64): letztes D und f fürs Log
    float g_trackLogF[2] = {};

    float __cdecl TrackDistScaleNow(const std::uint8_t * ctx)
    {
        const float base = g_trackDetail == 1 ? g_trackRange : 1.0f;
        if (!g_trackFollowView || ctx == nullptr)
        {
            return 1.0f / (base * base);
        }
        float d = 0.0f;
        const auto * view = *reinterpret_cast<const std::uint8_t * const *>(ctx + 0x10);
        if (view != nullptr)
        {
            d = *reinterpret_cast<const float *>(view + 0x124);
        }
        if (!(d > 0.0f))
        {
            d = *reinterpret_cast<const volatile float *>(0x6197CC);
        }
        if (d != g_trackScaleD)
        {
            const float f = std::max(base, d / kStockViewMax);
            g_trackScaleD = d;
            g_trackScaleOut = 1.0f / (f * f);
        }
        if (g_measure)
        {
            const int kind = *reinterpret_cast<const std::int32_t *>(ctx + 0x64) == 1 ? 1 : 0;
            g_trackLogD[kind] = d;
            g_trackLogF[kind] = std::max(base, d / kStockViewMax);
            const DWORD now = GetTickCount();
            if (now - g_trackScaleLogTick >= 10000)
            {
                g_trackScaleLogTick = now;
                Log("3C.4 F2: TrackDetail %d, TrackRange %.2f; Haupt D %.0f m, f %.2f; Spiegel D %.0f m, f %.2f", g_trackDetail,
                    g_trackRange, g_trackLogD[0], g_trackLogF[0], g_trackLogD[1], g_trackLogF[1]);
            }
        }
        return g_trackScaleOut;
    }

    // TrackDetail = 1: ersetzt 0x450E48..0x450E50 (FILD qword [EBP-0x10]; LEA EAX,[ESI+ESI*2]; FSTP float [EBP-0xC]).
    // EAX, ECX, EDX werden danach neu gesetzt (0x450E4B/0x450E51/0x450E55), der FPU-Stapel ist hier leer; der
    // cdecl-Aufruf darf sie also verbrauchen. Weil die Stufe ohnehin auf 0 steht, wirkt f nur auf die Grenze hinter
    // der letzten Stufe.
    __declspec(naked) void TrackDistDetour()
    {
        __asm
        {
            push dword ptr [ebp - 4]
            call TrackDistScaleNow
            add esp, 4
            fild qword ptr [ebp - 0x10]
            fmulp st(1), st
            lea eax, [esi + esi * 2]
            fstp dword ptr [ebp - 0x0C]
            push 0x450E51
            ret
        }
    }

    // TrackDetail = 0: Die Stufenwahl bleibt wie im Spiel, nur die Grenze hinter der letzten Stufe zieht mit D mit.
    // (Der Detour oben würde alle Stufenwechsel um f nach außen schieben, bei DDS 5 die feinste Stufe fünfmal so weit.)
    // Ersetzt 0x450E7D..0x450E81 (POP EDI; POP ESI; POP EBX; MOV ESP,EBP), erreicht nur nach der Schleife, wenn keine
    // Stufe die Entfernung abdeckt (ESI = Stufenzahl >= 1). Rückgabe 1 = letzte Stufe zeichnen.
    int __cdecl TrackCutoffKeep(const std::uint8_t * header, float dist2, const std::uint8_t * ctx)
    {
        const unsigned count = *reinterpret_cast<const std::uint32_t *>(header + 0x0C);
        if (count == 0)
        {
            return 0;
        }
        const float range = *reinterpret_cast<const std::uint16_t *>(header + 0x6E + (count - 1) * 12);
        return dist2 * TrackDistScaleNow(ctx) < range * range ? 1 : 0;
    }

    __declspec(naked) void TrackCutoffDetour()
    {
        __asm
        {
            push dword ptr [ebp - 4]
            push dword ptr [ebp + 0x0C]
            push edi
            call TrackCutoffKeep
            add esp, 12
            test eax, eax
            jz cut
            mov esi, dword ptr [edi + 0x0C]
            dec esi
            push 0x450E86
            ret
        cut:
            pop edi
            pop esi
            pop ebx
            mov esp, ebp
            push 0x450E82
            ret
        }
    }

    // ---- B15: Welche Liste der Render-Warteschlange zeichnet gerade? (doc/BUGS.md §12) ----
    // R_RenderQueueFlush leert vier Listen nacheinander: 1 = Strecken-Objekte mit Flag 0x20000 (darunter die fertigen
    // Wasserspiegelungen), 2 = Flag 0x100000 (Zustand 0x24 = 0xA0), 3 = 0x10000/0x40000 (deckende Szenerie), 4 = weitere.
    // 0 = außerhalb der Warteschlange (Autos, Himmel, HUD). dx11z fragt das je Draw über LfspQueueList ab.
    volatile int g_queueList = 0;

    // Ersetzt CALL dword ptr [0x6BD97C] (6 Byte) vor Liste 1/2/3: Liste merken, Aufruf mit der alten Rücksprungadresse.
    __declspec(naked) void QueueList1Detour()
    {
        __asm
        {
            mov dword ptr [g_queueList], 1
            push 0x466673
            jmp dword ptr ds:[0x6BD97C]
        }
    }

    __declspec(naked) void QueueList2Detour()
    {
        __asm
        {
            mov dword ptr [g_queueList], 2
            push 0x4666BC
            jmp dword ptr ds:[0x6BD97C]
        }
    }

    __declspec(naked) void QueueList3Detour()
    {
        __asm
        {
            mov dword ptr [g_queueList], 3
            push 0x466709
            jmp dword ptr ds:[0x6BD97C]
        }
    }

    // Ersetzt 0x466744..0x466748 (MOV ECX,[ESI+0x10]; MOV EDX,[ECX]) vor Liste 4.
    __declspec(naked) void QueueList4Detour()
    {
        __asm
        {
            mov dword ptr [g_queueList], 4
            mov ecx, dword ptr [esi + 0x10]
            mov edx, dword ptr [ecx]
            push 0x466749
            ret
        }
    }

    // Ersetzt JMP 0x466660 in R_FlushQueue: Warteschlange leeren lassen, danach Markierung zurücksetzen.
    __declspec(naked) void QueueDrainDetour()
    {
        __asm
        {
            mov eax, 0x466660
            call eax
            mov dword ptr [g_queueList], 0
            ret
        }
    }
}
