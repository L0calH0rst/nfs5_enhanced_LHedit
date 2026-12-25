// Track: detail level and range of the track sections ([World] TrackDetail, TrackRange), object culling for the
// water reflection (B15) and the queue list export for dx11z.

#include "lfsp_internal.h"

namespace lfsp
{
    // B15: EAGL__Camera__SphereVisible (thiscall: camera, sphere centre, radius) drops objects whose sphere lies fully
    // outside the field of view. But objects just next to the picture are mirrored into the picture
    // (water reflection, dx11z).
    void * g_sphereOrig = nullptr;
    unsigned __fastcall SphereHook(void * self, void *, const float * centre, float radius)
    {
        using Fn = unsigned(__fastcall *)(void *, void *, const float *, float);
        return reinterpret_cast<Fn>(g_sphereOrig)(self, nullptr, centre, radius * g_cullRadiusScale);
    }
    // B15: EAGL_ResetClip (thiscall) sets the clip rectangle of the polygons (+0x2C/+0x30 min, +0x38/+0x3C max in
    // pixels) = screen edge. Mirrored, everything ends at this edge; widened by [World] ClipMargin (share of the
    // picture size per side) the parts next to the picture reach dx11z, which cuts them at the screen edge itself.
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

    // B19: scale the distance² of the section before comparing with the ranges (replaces 0x450E48..0x450E50:
    // FILD qword [EBP-0x10]; LEA EAX,[ESI+ESI*2]; FSTP float [EBP-0xC]). [EBP-0xC] only serves this comparison,
    // the sort distance of the queue (param_2) stays unchanged.
    // B21: track objects without 0x20000/0x10000/0x100000 arrive here (0x450F81). The game only draws them
    // with 0x40000 and the detail switch 0x6197E6 set, all others it drops silently.
    // Returns 1 = draw (on at 0x450F91, opaque queue), 0 = drop (0x450FA0).
    std::set< std::uint32_t > g_skipFlagsSeen;
    std::set< const void * > g_skipDumped;
    DWORD g_skipKeyTick = 0;
    DWORD g_skipDumpUntil = 0;
    bool g_skipKeyDown = false;
    unsigned g_skipDumpCount = 0;

    // B21: choice of the detail level per section (replaces 0x450E86..0x450E8C: LEA EAX,[ESI+ESI*2];
    // LEA EDX,[EDI+EAX*4+0x64]). header = head of the section (EDI), chosen = level of the game (ESI),
    // dist2 = distance² (param_2). Returns the level to draw. On a key the level tables
    // of the sections near the camera are logged.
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
                Log("B21: measure (key), camera %.1f %.1f %.1f, TrackDetail %d", cam[0], cam[1], cam[2], g_trackDetail);
            }
            g_levelKeyDown = down;
        }
        const float dist = dist2 > 0.0f ? std::sqrt(dist2) : 0.0f;
        if (static_cast<int>(g_levelDumpUntil - now) > 0 && dist < 150.0f && g_levelDumpCount < 200 &&
            g_levelDumped.insert(header).second)
        {
            ++g_levelDumpCount;
            Log("B21:   section %p flags 0x%08X, distance %.1f, %u levels, game %u, drawn %u", static_cast<const void *>(header),
                *reinterpret_cast<const std::uint32_t *>(header), dist, count, chosen, use);
            for (unsigned i = 0; i < count && i < 8; ++i)
            {
                const std::uint8_t * e = header + 0x64 + i * 12;
                Log("B21:     level %u: objects %u, meshes %u, ids %u..%u, range %u", i, e[0], e[1],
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
            Log("B21: dropped track object, new flags 0x%08X (detail switch %d), first %p at %.1f %.1f %.1f",
                flags, detail ? 1 : 0, static_cast<const void *>(item), item[2], item[3], item[4]);
        }

        // Key: log all dropped objects near the camera for a short time window.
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
                Log("B21: measure (key), camera %.1f %.1f %.1f", cam[0], cam[1], cam[2]);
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
                Log("B21:   dropped %p flags 0x%08X +4 0x%08X at %.1f %.1f %.1f, distance %.1f", static_cast<const void *>(item),
                    flags, reinterpret_cast<const std::uint32_t *>(item)[1], item[2], item[3], item[4], dist);
            }
        }
        return g_trackDiag == 2 ? 1 : 0;
    }

    // Replaces 0x450F81..0x450F90 (TEST EAX,0x40000; JZ; MOV AL,[0x6197E6]; TEST AL,AL; JZ). EAX = flags, ESI = object.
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

    // 3C.4 F2 (doc/BUGS.md §2.1, M2): factor on the distance² for the range comparison in QueueChunk.
    // D is the view distance of the view being drawn now: R_ViewBegin stores it in [context + 0x10],
    // R_DrawMainView sets +0x124 = [0x6197CC] there, R_DrawMirrorView +0x124 = max([0x6197CC] / 3, 50).
    // [0x6197CC] itself stays the same in the mirror, so the value of the view counts. ctx = [0x628130] (QueueChunk [EBP-4]).
    constexpr float kStockViewMax = 600.0f; // highest view distance in the original (.key values 149..600 m, without a file 600)
    // Road and ground of farmland, foothills (500 m) and industrial (400 m) end before 600 m: with D / 600 alone a third to a
    // sixth of the view distance had no road or ground. Pieces whose last level reaches this far are drawn up to D; shorter
    // ones (120..150 m) are small things that may disappear.
    constexpr unsigned kGroundRange = 400;
    float g_trackScaleD = -1.0f;            // D of the last calculation (cache)
    float g_trackScaleOut = 1.0f;           // 1/f² for it
    DWORD g_trackScaleLogTick = 0;
    float g_trackLogD[2] = {};              // per view (0 main, 1 mirror, context +0x64): last D and f for the log
    float g_trackLogF[2] = {};

    // header: head of the object, level count +0xC, range of level i u16 at +0x6E + 12 i.
    float __cdecl TrackDistScaleNow(const std::uint8_t * ctx, const std::uint8_t * header)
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
                Log("3C.4 F2: TrackDetail %d, TrackRange %.2f; main D %.0f m, f %.2f; mirror D %.0f m, f %.2f", g_trackDetail,
                    g_trackRange, g_trackLogD[0], g_trackLogF[0], g_trackLogD[1], g_trackLogF[1]);
            }
        }
        const unsigned count = *reinterpret_cast<const std::uint32_t *>(header + 0x0C);
        const unsigned last = count > 0 ? *reinterpret_cast<const std::uint16_t *>(header + 0x6E + (count - 1) * 12) : 0;
        if (last >= kGroundRange && static_cast<float>(last) < d)
        {
            const float f = d * 1.01f / static_cast<float>(last); // a little more: the game rounds the distance
            return std::min(g_trackScaleOut, 1.0f / (f * f));
        }
        return g_trackScaleOut;
    }

    // TrackDetail = 1: replaces 0x450E48..0x450E50 (FILD qword [EBP-0x10]; LEA EAX,[ESI+ESI*2]; FSTP float [EBP-0xC]).
    // EAX, ECX, EDX are set again after it (0x450E4B/0x450E51/0x450E55), the FPU stack is empty here; so the
    // cdecl call may use them up. Because the level is at 0 anyway, f only works on the limit behind
    // the last level.
    __declspec(naked) void TrackDistDetour()
    {
        __asm
        {
            push edi
            push dword ptr [ebp - 4]
            call TrackDistScaleNow
            add esp, 8
            fild qword ptr [ebp - 0x10]
            fmulp st(1), st
            lea eax, [esi + esi * 2]
            fstp dword ptr [ebp - 0x0C]
            push 0x450E51
            ret
        }
    }

    // TrackDetail = 0: the level choice stays as in the game, only the limit behind the last level moves with D.
    // (The detour above would push all level changes out by f, with DDS 5 the finest level five times as far.)
    // Replaces 0x450E7D..0x450E81 (POP EDI; POP ESI; POP EBX; MOV ESP,EBP), only reached after the loop if no
    // level covers the distance (ESI = level count >= 1). Returns 1 = draw the last level.
    int __cdecl TrackCutoffKeep(const std::uint8_t * header, float dist2, const std::uint8_t * ctx)
    {
        const unsigned count = *reinterpret_cast<const std::uint32_t *>(header + 0x0C);
        if (count == 0)
        {
            return 0;
        }
        const float range = *reinterpret_cast<const std::uint16_t *>(header + 0x6E + (count - 1) * 12);
        return dist2 * TrackDistScaleNow(ctx, header) < range * range ? 1 : 0;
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

    // ---- B15: which list of the render queue is being drawn now? (doc/BUGS.md §12) ----
    // R_RenderQueueFlush empties four lists one after the other: 1 = track objects with flag 0x20000 (among them the finished
    // water reflections), 2 = flag 0x100000 (state 0x24 = 0xA0), 3 = 0x10000/0x40000 (opaque scenery), 4 = others.
    // 0 = outside the queue (cars, sky, HUD). dx11z asks for it at every draw through LfspQueueList.
    volatile int g_queueList = 0;

    // Replaces CALL dword ptr [0x6BD97C] (6 bytes) before list 1/2/3: remember the list, call with the old return address.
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

    // Replaces 0x466744..0x466748 (MOV ECX,[ESI+0x10]; MOV EDX,[ECX]) before list 4.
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

    // Replaces JMP 0x466660 in R_FlushQueue: let it empty the queue, then reset the mark.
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
