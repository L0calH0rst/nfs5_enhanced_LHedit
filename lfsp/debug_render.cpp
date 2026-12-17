// Debug: [Debug] ClipDiag (B21, formerly [World]) checks the triangle clipper of EAGL and logs the visible
// triangles it drops.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- B21: Dreieck-Clipper von EAGL gegenprüfen (ClipDiag) ----
    void * g_clipOrig[2] = {};
    unsigned g_clipLost = 0;
    unsigned g_clipLogged = 0;
    DWORD g_clipTick = 0;
    DWORD g_clipKeyTick = 0;
    DWORD g_clipDumpUntil = 0;
    bool g_clipKeyDown = false;

    struct ClipPt { float x, y, z; };

    int ClipPlane(const ClipPt * in, int n, ClipPt * out, float a, float b, float c, float d)
    {
        // behält a*x + b*y + c*z + d >= 0
        int m = 0;
        for (int i = 0; i < n; ++i)
        {
            const ClipPt & p = in[i];
            const ClipPt & q = in[(i + 1) % n];
            const float dp = a * p.x + b * p.y + c * p.z + d;
            const float dq = a * q.x + b * q.y + c * q.z + d;
            if (dp >= 0.0f)
            {
                out[m++] = p;
            }
            if ((dp >= 0.0f) != (dq >= 0.0f))
            {
                const float t = dp / (dp - dq);
                out[m++] = { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t };
            }
        }
        return m;
    }

    float ScreenArea(const ClipPt * p, int n)
    {
        float area = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const ClipPt & a = p[i];
            const ClipPt & b = p[(i + 1) % n];
            if (a.z <= 0.0f || b.z <= 0.0f)
            {
                return 0.0f;
            }
            area += (a.x / a.z) * (b.y / b.z) - (b.x / b.z) * (a.y / a.z);
        }
        return std::fabs(area) * 0.5f;
    }

    void __cdecl ClipCheck(int which, int ia, int ib, int ic, unsigned codes, float guard, const float * v, float nearz,
                           float farz, float * const * outV, const int * outN)
    {
        ClipPt buf[2][16];
        int n = 3;
        const int idx[3] = { ia, ib, ic };
        for (int i = 0; i < 3; ++i)
        {
            const float * p = v + idx[i] * 8;
            buf[0][i] = { p[0], p[1], p[2] };
        }
        n = ClipPlane(buf[0], n, buf[1], 0.0f, 0.0f, 1.0f, -nearz);
        n = ClipPlane(buf[1], n, buf[0], 0.0f, 0.0f, -1.0f, farz);
        n = ClipPlane(buf[0], n, buf[1], -1.0f, 0.0f, 1.0f, 0.0f);
        n = ClipPlane(buf[1], n, buf[0], 1.0f, 0.0f, 1.0f, 0.0f);
        n = ClipPlane(buf[0], n, buf[1], 0.0f, -1.0f, 1.0f, 0.0f);
        n = ClipPlane(buf[1], n, buf[0], 0.0f, 1.0f, 1.0f, 0.0f);
        const float mine = n >= 3 ? ScreenArea(buf[0], n) : 0.0f;

        const int gn = *outN;
        float game = 0.0f;
        if (gn >= 3 && gn <= 16 && *outV != nullptr)
        {
            ClipPt g[16];
            for (int i = 0; i < gn; ++i)
            {
                const float * p = *outV + i * 8;
                g[i] = { p[0], p[1], p[2] };
            }
            game = ScreenArea(g, gn);
        }

        const DWORD now = GetTickCount();
        if (now - g_clipKeyTick >= 15)
        {
            g_clipKeyTick = now;
            const bool down = GameKeyDown(g_trackDiagKey);
            if (down && !g_clipKeyDown)
            {
                g_clipDumpUntil = now + 100;
                Log("B21 Clip: Messung (Taste)");
            }
            g_clipKeyDown = down;
        }

        // Fläche in (x/z, y/z), das Bild ist 2 x 2; 1e-4 sind grob 20 Pixel.
        if (mine > 1e-4f && game < mine * 0.5f)
        {
            ++g_clipLost;
            const bool dump = static_cast<int>(g_clipDumpUntil - now) > 0;
            if (g_clipLogged < 40 || (dump && g_clipLogged < 400))
            {
                ++g_clipLogged;
                const float * a = v + ia * 8;
                const float * b = v + ib * 8;
                const float * c = v + ic * 8;
                Log("B21 Clip%c: Dreieck verloren, Codes 0x%02X, Guard %.2f, near %.3f far %.1f, Flaeche LFSP %.4f (%d Ecken) Spiel %.4f (%d Ecken)",
                    which ? 'B' : 'A', codes, guard, nearz, farz, mine, n, game, gn);
                Log("B21 Clip:   (%.2f %.2f %.2f) (%.2f %.2f %.2f) (%.2f %.2f %.2f)", a[0], a[1], a[2], b[0], b[1], b[2], c[0],
                    c[1], c[2]);
            }
        }
        if (now - g_clipTick >= 2000)
        {
            if (g_clipLost != 0)
            {
                Log("B21 Clip: %u sichtbare Dreiecke in %u ms verloren", g_clipLost, static_cast<unsigned>(now - g_clipTick));
            }
            g_clipLost = 0;
            g_clipTick = now;
        }
    }
}
