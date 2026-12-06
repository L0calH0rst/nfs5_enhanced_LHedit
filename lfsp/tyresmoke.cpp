// tyresmoke.cpp – Reifenrauch mit Reifenwärme, Fahrtwind, Auftrieb und Wind ([TyreSmoke] in lfsp.ini).
//
// Das Spiel (R3DCarParticle::Update 0x43EF80) schaltet den Rauch je Rad hart ein, sobald die Rutschstärke des Rads
// (Radblock +0xB8, 0…1) 0,5 erreicht, auf festem Belag (0x5CD964[Belag] = 1) und ohne Regen. Die Teilchen starten mit
// einem Bruchteil der Autogeschwindigkeit, werden waagrecht je Schritt mit airFriction gebremst, steigen mit fester
// Beschleunigung ohne Grenze und leben 12 bzw. 26 Schritte (0,4 bzw. 0,8 s; Systeme SMFT/SMRT in carpart.dat).
//
// Hier, nach dem Spiel (Hooks in lfsp.cpp an Update und Takt der Partikel-Sätze):
//  - Menge: Jedes Rad hat eine Oberflächentemperatur in °C (Start 20). Sie steigt mit der Reibleistung je kg (W/kg =
//    Reifenkraft in m/s² mal Gleitgeschwindigkeit in m/s). Kühlung mit der Zeitkonstante CoolTime bei stehendem Auto,
//    sonst schneller um den Faktor 1 + 0,6·(u / 10 m/s)^0,8 + 0,4·(v / 10 m/s)^0,8: u = Umfangsgeschwindigkeit des
//    Rads (Kontakt mit der kühlen Straße bei jeder Umdrehung, beim blockierten Rad 0), v = Tempo des Autos (Fahrtwind,
//    auch beim blockierten Rad). Exponent 0,8 wie bei erzwungener turbulenter Konvektion (Nu ~ Re^0,8), Anteile
//    0,6/0,4 geschätzt (Kontakt zur Straße leitet weit mehr als Luft). Rauch zwischen
//    SmokeTemp und FullTemp (Gummi verdampft ab etwa 200 °C), nur solange Leistung anliegt, die Rate wächst mit der
//    Menge^1,5 (erst dünn um den Reifen, dann schnell mehr). Anlauf: Die Menge folgt diesem Ziel mit RampTime (steigend)
//    bzw. 0,3 s (fallend). Ohne das sprang sie bei warmen Reifen in unter 1 s von 0 auf 1 (Log 2026-12-06); im
//    Burnout-Vorbild (GTA V) ist der Rauch nach ~0,5 s dünn, nach ~1 s mäßig und nach ~2 s voll.
//    Blockiertes Rad: es rollt nicht (keine Kühlung durch Umdrehung) und die Wärme bleibt in der Aufstandsfläche statt
//    sich über den Umfang zu verteilen: Heizen x kLockHeat (Umfang ~1,9 m zu Aufstandslänge ~0,15 m wären ~13,
//    geschätzt 8). Kern: Die Oberfläche kühlt zur Kerntemperatur des Reifens, nicht zur Umgebung. Der Kern wärmt sich
//    langsam an der Oberfläche (60 s) und durch Walken beim Rollen (+0,1 °C/s bei 30 m/s) und kühlt mit 300 s zur
//    Umgebung (20 °C); warm gefahrene Reifen liegen so bei etwa 50 °C und rauchen früher. Alle drei Zeiten geschätzt. Nässe und Schneedecke ([Wet]) dämpfen ihn, ohne [Wet] gilt die Regen-Sperre des Spiels.
//    Die Rutschstärke des Spiels (Radblock +0xB8) taugt dafür nicht: hinten ist sie (3·B8 + (C − L')·12)/4 und beim
//    Durchdrehen ohne Traktionskontrolle sofort 1 (Sim_WheelFrictionCircle 0x4A1DC0), also schon knapp über der
//    Haftgrenze voll, unabhängig vom Tempo des Rutschens.
//    Gleitgeschwindigkeit je Rad aus dem Spiel (Sim_DriveStep 0x49F160, Sim_WheelForces 0x4A20D0, Sim_EngineStep
//    0x49E440): quer −Haltekraft(+0x9C)/16 (mit Gieranteil, vorn in Radachsen gedreht), längs bei blockiertem Rad
//    (+0xBC) das ganze Längstempo, beim Durchdrehen unter Gas das Tempo, das die Motordrehzahl (+0xDB4) im Gang
//    (+0xD82) vorgibt (Drehzahl / ratios[Gang], carSpecs +0x60, Drehzahl je m/s), minus Längstempo (+0xD60).
//    Kraft = Reifenkraft quer/längs (+0x90/+0x98, m/s²).
//  - Bewegung je Teilchen (Ornstein-Uhlenbeck um eine Zielgeschwindigkeit): v → Ziel + (v − Ziel)·e^(−dt/DragTime)
//    + Zufall mit der Streuung Turbulence. Ziel = Wind waagrecht, Auftrieb Rise·(1 − e^(−t/RiseDelay))·e^(−t/RiseTime)
//    senkrecht: erst flach am Boden, dann steigt der warme Rauch, mischt sich und kühlt ab. Start: Wake x
//    Autogeschwindigkeit (Nachlauf hinter dem Auto).
//  - Neue Teilchen liegen zufällig auf dem Weg des Rads seit dem letzten Schritt und über die Reifenbreite verteilt.
//    Ohne das entstehen sie 32-mal je Sekunde am selben Punkt (Klumpen bei Tempo).
//  - Durchdrehendes Rad (Vorbild: Burnout-Video aus GTA V, 2026-11-29): Die Lauffläche läuft an der Aufstandsfläche
//    mit dem Schlupf nach hinten und wirft den Rauch flach am Boden weg (Throw x Schlupf, höchstens 6 m/s, nach DragTime
//    abgebremst). Ein Anteil Wrap der Teilchen entsteht auf der Lauffläche hinten und oben (bis ~115° ab der
//    Aufstandsfläche, Radius kWheelRadius geschätzt): der drehende Reifen trägt den Rauch mit in den Radkasten.
//    Drift unter Gas: Das Spiel hat keine Raddrehzahl, die Motordrehzahl folgt dem Längstempo (re/05 §3.1), das Log
//    zeigt dort hinten Längsschlupf 0. Ein echtes Hinterrad dreht im Drift unter Gas durch; als Schätzung gilt dann
//    ein Schlupf so groß wie das Quergleiten (kDriftSpin), nur für Wurf und Lauffläche, nicht für die Wärme.
//    Vorbild Drift-Video (BMW M5, 2026-12-06): bei wenig Tempo und ohne Wind eine dichte Wolke direkt hinter dem Rad.
//  - Schneller Drift (Video Rennstrecke, 2026-12-06): Der Rauch entsteht als schmaler Strahl tief an der Aufstandsfläche
//    hinten außen, nicht im Radkasten, und bleibt als durchgehendes Band auf der Fahrlinie liegen. Darum (1) die
//    Lauffläche (Wrap) nur bei wenig Tempo, linear bis 0 bei kWrapFade m/s (der Fahrtwind reißt den Rauch vorher vom
//    Reifen, geschätzt), und (2) bei Tempo mehr Teilchen: höchstens StartSize Abstand auf dem Weg des Rads, sonst bei
//    20 m/s und 20/s je 1 m Abstand bei 0,3 m Startgröße (Perlenkette statt Band).
//  - Aussehen über die gemeinsame Definition der Systeme: Lebensdauer, Größe, Deckkraft; Bremsen und Steigen des
//    Spiels aus (airFriction 1, weight 0), die Bewegung kommt von hier.
//
// Takt: Game_SimStep 0x414FF0 ruft Car_UpdateAll und Car_ParticlesTickAll nur in ungeraden Schritten, also mit 32 Hz
// beim 64-Hz-Spieltakt. [TyreSmoke] Log = 1 schreibt die gemessenen Takte je Sekunde mit ins Log.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <type_traits>

#include "lfsp_api.h"
#include "lfsp_ini.h"

namespace lfsp_weather
{
    bool WeatherState(float * out8);
}

namespace lfsp_smoke
{
    using LogFn = void (*)(const char *, ...);
    void Configure(const char * ini, LogFn log, bool reload);
    bool Wanted();
    void AfterSetUpdate(void * set, int enable);
    void AfterTick();
    void Forget(void * set);
    void ToggleInfo();
}

namespace
{
    // ---- Adressen (Porsche.exe v3.5) ----
    constexpr std::uintptr_t kDetail      = 0x6197E0; // int Partikel-Detail 0…256 (0 = keine Partikel)
    constexpr std::uintptr_t kSmokeTable  = 0x5CD964; // int[16] je Belag: 1 = fest (Rauch trocken)
    constexpr std::uintptr_t kSkyCurrent  = 0x45DD80; // Sky_GetCurrent, cdecl → Himmel
    constexpr std::uintptr_t kSkyRain     = 0x45D000; // Sky_InterpLerp18, thiscall(Himmel) → Regen (LFSP-Wetter)
    constexpr std::uintptr_t kCameraPos   = 0x627EA4; // Kamera 0, Lage
    constexpr std::uintptr_t kPlayerCars  = 0x5E8B34; // Liste der Rennautos, [0] = Spieler
    constexpr std::uint32_t kTagFront     = 0x54464D53; // SMFT
    constexpr std::uint32_t kTagRear      = 0x54524D53; // SMRT

    // Partikel-Satz (R3DCarParticle): +4 Datensätze (je 0x30 Byte: Lage, Boden-y, Achsen, Tag), +8…+0x14 die vier
    // Rauch-Emitter (Rad 0…3), +0x34 Auto. Auto: +0x330 Lage, +0x33C Geschwindigkeit (m/s), +0x364/+0x37C rechts/vor,
    // Radblock i bei +0x7B8 + i·0xC4 mit +0x40 Radpunkt, +0x8C Belag, +0xB8 Rutschstärke.
    // Emitter (RGenericParticleSystem): +0x08 100, +0x10 Abstand² zur Kamera, +0x20 erstes Teilchen, +0x24 Definition,
    // +0x2C an, +0x40 Rate je Schritt, +0x44 Stärke, +0x50 Anzahl, +0x54 höchstens.
    // Definition (Tag 4 Byte davor): +4 Anzahl, +8…+0x1C Start-Streuung/Tempo, +0x20 airFriction, +0x3C/+0x40 Größe
    // Start/Ende, +0x44 Lebensdauer (Schritte), +0x54/+0x58 weight/randweight, +0x6C…+0x78 Farben ARGB.
    // Teilchen: +0 nächstes, +4 Lage, +0x14 Geschwindigkeit (je Schritt), +0x20 Alter (Schritte).
    constexpr std::size_t kDefSize = 0x7C;
    constexpr float kDt = 1.0f / 32.0f;
    constexpr float kWheelRadius = 0.32f; // m, geschätzt (996: 255/40 R17 ≈ 0,32 m)
    constexpr float kWrapFade = 15.0f;    // m/s, ab hier kein Rauch mehr auf der Lauffläche (geschätzt)

    lfsp_smoke::LogFn Log = nullptr;

    struct Config
    {
        bool on = false;
        bool log = false;
        float rate = 20.0f;         // Teilchen je Sekunde und Rad bei vollem Rauch
        int maxParticles = 250;     // je Rad
        float lifetime = 4.0f;      // s
        float fullPower = 30.0f;    // W/kg Reibleistung für die volle Rauchmenge
        float heatTime = 1.3f;      // s, die 150 W/kg (Burnout) für +180 °C brauchen (ohne Kühlung)
        float coolTime = 6.0f;      // s Zeitkonstante der Kühlung bei stehendem Rad
        float smokeTemp = 165.0f;   // °C Rauchbeginn
        float fullTemp = 240.0f;    // °C voller Rauch
        std::uint32_t colour = 0xC8C8C8u;
        float startSize = 0.3f;
        float endSize = 3.0f;
        float opacity = 0.22f;
        float nearDistance = 4.0f;  // m: näher an der Kamera vergehen Teilchen schneller
        float nearLife = 0.5f;      // s Restleben direkt an der Kamera
        float height = 0.15f;       // m über dem Radpunkt
        float tyreWidth = 0.25f;    // m
        float wake = 0.2f;          // Anteil der Autogeschwindigkeit beim Start
        float dragTime = 0.35f;     // s
        float rise = 0.6f;          // m/s
        float riseTime = 2.0f;      // s
        float turbulence = 0.4f;    // m/s
        float riseDelay = 0.8f;     // s bis der Auftrieb wirkt (vorher flach am Boden)
        float rampTime = 0.8f;      // s Anlauf der Rauchmenge
        float throwShare = 0.25f;   // Anteil des Schlupfs, mit dem ein durchdrehendes Rad den Rauch nach hinten wirft
        float wrap = 0.35f;         // Anteil der Teilchen auf der Lauffläche (durchdrehendes Rad)
        float windSpeed = 0.0f;     // m/s
        float windDirection = 35.0f; // Grad, Richtung, in die der Wind weht (0 = +z, 90 = +x)
    };
    Config g_cfg;
    bool g_wanted = false; // beim Start an: Hooks gesetzt
    LfspSmokeInfoData g_info = {}; // Spielerauto für die Anzeige
    unsigned g_infoTick = 0;
    bool g_infoValid = false;
    bool g_infoShown = false;

    struct Wheel
    {
        float vel[3] = {};   // Welt, m/s (Auto)
        float heat = 20.0f; // °C Oberfläche
        float core = 20.0f; // °C Kern
        float coolTau = 6.0f; // s, zuletzt
        float produce = 0.0f; // Menge nach dem Anlauf (0…1), daraus die Rate
        float target = 0.0f;  // Menge aus Wärme und Leistung (0…1)
        float power = 0.0f;  // W/kg
        float slideQ = 0.0f; // m/s quer
        float slideL = 0.0f; // m/s längs
        float throwSpeed = 0.0f; // m/s nach hinten (durchdrehendes Rad), 0 sonst
        float backDir = -1.0f;   // hinten = backDir · vor (Rückwärtsgang +1)
        float where[3] = {}; // Ausstoß in diesem Schritt
    };

    struct SetState
    {
        void * car = nullptr;
        unsigned lastTick = 0;
        bool stepped = false;
        bool live = false;
        Wheel wheel[4];
    };

    std::map<void *, SetState> g_sets;
    std::map<unsigned char *, std::array<unsigned char, kDefSize>> g_defs; // Original je Definition (ab Tag)
    unsigned g_tick = 0;
    unsigned g_rand = 0x2545F491u;
    DWORD g_logTime = 0;
    unsigned g_logTicks = 0;

    float Rand01()
    {
        g_rand = g_rand * 1664525u + 1013904223u;
        return static_cast<float>(g_rand >> 8) * (1.0f / 16777216.0f);
    }

    float RandSym() // gleichverteilt, Varianz 1
    {
        return (Rand01() * 2.0f - 1.0f) * 1.7320508f;
    }

    template <typename T>
    T & At(void * base, std::size_t offset)
    {
        return *reinterpret_cast<T *>(static_cast<unsigned char *>(base) + offset);
    }

    float ReadF(const char * ini, const char * key, const char * fallback, float lo, float hi)
    {
        char text[32] = {};
        lfsp_ini::String("TyreSmoke", key, fallback, text, sizeof(text), ini);
        return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
    }

    bool IsSmokeDef(const unsigned char * def)
    {
        const std::uint32_t tag = *reinterpret_cast<const std::uint32_t *>(def - 4);
        return tag == kTagFront || tag == kTagRear;
    }

    void ApplyDef(unsigned char * def)
    {
        if (g_defs.find(def) == g_defs.end())
        {
            std::memcpy(g_defs[def].data(), def - 4, kDefSize); // Original für RestoreAll
        }
        At<int>(def, 0x04) = g_cfg.maxParticles;
        for (std::size_t off = 0x08; off <= 0x1C; off += 4)
        {
            At<float>(def, off) = 0.0f; // Start-Streuung und Tempo: kommen von hier
        }
        At<float>(def, 0x20) = 1.0f; // kein waagrechtes Bremsen des Spiels
        At<float>(def, 0x3C) = g_cfg.startSize;
        At<float>(def, 0x40) = g_cfg.endSize;
        At<int>(def, 0x44) = std::max(2, static_cast<int>(g_cfg.lifetime / kDt + 0.5f));
        At<float>(def, 0x54) = 0.0f; // kein Steigen des Spiels
        At<float>(def, 0x58) = 0.0f;
        // Vier Farbstufen über die Lebensdauer (Byte +0x32, R_ParticleDraw 0x454430 verteilt sie gleichmäßig):
        // dicht am Reifen, dann weich ausblenden, während das Teilchen wächst.
        At<unsigned char>(def, 0x32) = 4;
        const float alpha[4] = { g_cfg.opacity, g_cfg.opacity * 0.55f, g_cfg.opacity * 0.2f, 0.0f };
        for (int s = 0; s < 4; ++s)
        {
            // Farbe neutral aus [TyreSmoke] Colour (das Spiel hatte Blaugrau 797C8A und Stufen mit Violettstich).
            const std::uint32_t a = static_cast<std::uint32_t>(std::fmin(1.0f, std::fmax(0.0f, alpha[s])) * 255.0f + 0.5f);
            At<std::uint32_t>(def, 0x6C + 4 * s) = (a << 24) | (g_cfg.colour & 0x00FFFFFFu);
        }
    }

    void RestoreAll()
    {
        const int detail = *reinterpret_cast<const int *>(kDetail);
        for (auto & entry : g_defs)
        {
            std::memcpy(entry.first - 4, entry.second.data(), kDefSize);
        }
        for (auto & entry : g_sets)
        {
            for (int i = 0; i < 4; ++i)
            {
                auto * emitter = At<unsigned char *>(entry.first, 8 + 4 * i);
                if (!emitter)
                {
                    continue;
                }
                const auto * def = At<unsigned char *>(emitter, 0x24);
                const int num = At<int>(const_cast<unsigned char *>(def), 0x04);
                const int life = std::max(1, At<int>(const_cast<unsigned char *>(def), 0x44));
                At<float>(emitter, 0x40) = static_cast<float>(num) / static_cast<float>(life);
                At<unsigned>(emitter, 0x54) = static_cast<unsigned>(num * detail) >> 8;
            }
        }
        g_defs.clear();
        g_sets.clear();
    }

    float Smoothstep(float a, float b, float x)
    {
        const float t = std::fmin(1.0f, std::fmax(0.0f, (x - a) / (b - a)));
        return t * t * (3.0f - 2.0f * t);
    }

    // Trockenheit der Straße 0…1: mit [Wet] aus Nässe und Schneedecke, sonst die Regen-Sperre des Spiels.
    float Dryness()
    {
        float state[8] = {};
        if (lfsp_weather::WeatherState(state))
        {
            const float wet = std::fmin(1.0f, std::fmax(0.0f, state[2]));
            const float snow = std::fmin(1.0f, std::fmax(0.0f, state[3]));
            return (1.0f - wet) * (1.0f - wet) * (1.0f - snow);
        }
        void * sky = reinterpret_cast<void *(__cdecl *)()>(kSkyCurrent)();
        if (!sky)
        {
            return 1.0f;
        }
        const float rain = reinterpret_cast<float (__fastcall *)(void *)>(kSkyRain)(sky);
        return rain > 0.1f ? 0.0f : 1.0f;
    }
}

void lfsp_smoke::Configure(const char * ini, LogFn log, bool reload)
{
    Log = log;
    Config c;
    c.on = lfsp_ini::Int("TyreSmoke", "Enabled", 1, ini) != 0;
    c.log = lfsp_ini::Int("TyreSmoke", "Log", 0, ini) != 0;
    c.rate = ReadF(ini, "Rate", "20", 1.0f, 120.0f);
    c.maxParticles = std::clamp(static_cast<int>(lfsp_ini::Int("TyreSmoke", "MaxParticles", 250, ini)), 8, 600);
    c.lifetime = ReadF(ini, "Lifetime", "4", 0.5f, 20.0f);
    c.fullPower = ReadF(ini, "FullPower", "30", 1.0f, 500.0f);
    c.heatTime = ReadF(ini, "HeatTime", "1.3", 0.1f, 30.0f);
    c.coolTime = ReadF(ini, "CoolTime", "6", 0.2f, 60.0f);
    c.smokeTemp = ReadF(ini, "SmokeTemp", "165", 30.0f, 400.0f);
    c.fullTemp = std::fmax(c.smokeTemp + 5.0f, ReadF(ini, "FullTemp", "240", 35.0f, 450.0f));
    {
        char text[32] = {};
        lfsp_ini::String("TyreSmoke", "Colour", "C8C8C8", text, sizeof(text), ini);
        c.colour = static_cast<std::uint32_t>(std::strtoul(text, nullptr, 16)) & 0x00FFFFFFu;
    }
    c.startSize = ReadF(ini, "StartSize", "0.3", 0.05f, 10.0f);
    c.endSize = ReadF(ini, "EndSize", "3", 0.05f, 20.0f);
    c.opacity = ReadF(ini, "Opacity", "0.22", 0.0f, 1.0f);
    c.nearDistance = ReadF(ini, "NearDistance", "4", 0.0f, 20.0f);
    c.nearLife = ReadF(ini, "NearLife", "0.5", 0.05f, 10.0f);
    c.height = ReadF(ini, "Height", "0.15", -0.5f, 1.5f);
    c.tyreWidth = ReadF(ini, "TyreWidth", "0.25", 0.0f, 1.0f);
    c.wake = ReadF(ini, "Wake", "0.2", 0.0f, 1.0f);
    c.dragTime = ReadF(ini, "DragTime", "0.35", 0.05f, 10.0f);
    c.rise = ReadF(ini, "Rise", "0.6", -2.0f, 5.0f);
    c.riseTime = ReadF(ini, "RiseTime", "2", 0.1f, 30.0f);
    c.turbulence = ReadF(ini, "Turbulence", "0.4", 0.0f, 5.0f);
    c.riseDelay = ReadF(ini, "RiseDelay", "0.8", 0.0f, 10.0f);
    c.rampTime = ReadF(ini, "RampTime", "0.8", 0.0f, 10.0f);
    c.throwShare = ReadF(ini, "Throw", "0.25", 0.0f, 1.0f);
    c.wrap = ReadF(ini, "Wrap", "0.35", 0.0f, 1.0f);
    c.windSpeed = ReadF(ini, "WindSpeed", "0", 0.0f, 30.0f);
    c.windDirection = ReadF(ini, "WindDirection", "35", -360.0f, 360.0f);
    if (!reload)
    {
        g_wanted = c.on;
    }
    else if (c.on && !g_wanted && Log)
    {
        Log("Reifenrauch: Enabled = 1 gilt erst nach einem Neustart (Hooks)");
    }
    const bool was = g_cfg.on;
    g_cfg = c;
    g_cfg.on = c.on && g_wanted;
    if (was && !g_cfg.on)
    {
        RestoreAll(); // Spiel-Werte zurück
    }
    else if (g_cfg.on)
    {
        for (auto & entry : g_defs)
        {
            ApplyDef(entry.first);
        }
    }
    if (Log)
    {
        Log("Reifenrauch: %s, %.0f/s, max %d je Rad, %.1f s, voll ab %.0f W/kg, heizen %.2f s, kuehlen %.1f s, Rauch %.0f-%.0f C, Farbe %06X, Groesse "
            "%.2f-%.2f, Deckkraft %.2f, Nachlauf %.2f, Bremsen %.2f s, Auftrieb %.2f m/s (nach %.1f s, %.1f s), Wirbel %.2f m/s, Wind "
            "%.1f m/s %.0f Grad, Kamera-Naehe %.1f m (%.2f s), Wurf %.2f, Laufflaeche %.2f, Anlauf %.1f s",
            g_cfg.on ? "an" : "aus", g_cfg.rate, g_cfg.maxParticles, g_cfg.lifetime, g_cfg.fullPower, g_cfg.heatTime,
            g_cfg.coolTime, g_cfg.smokeTemp, g_cfg.fullTemp, static_cast<unsigned>(g_cfg.colour), g_cfg.startSize, g_cfg.endSize, g_cfg.opacity, g_cfg.wake, g_cfg.dragTime, g_cfg.rise,
            g_cfg.riseDelay, g_cfg.riseTime, g_cfg.turbulence, g_cfg.windSpeed, g_cfg.windDirection, g_cfg.nearDistance,
            g_cfg.nearLife, g_cfg.throwShare, g_cfg.wrap, g_cfg.rampTime);
    }
}

bool lfsp_smoke::Wanted()
{
    return g_wanted;
}

void lfsp_smoke::ToggleInfo()
{
    g_infoShown = !g_infoShown;
    if (Log)
    {
        Log("Reifenrauch: Anzeige %s", g_infoShown ? "an" : "aus");
    }
}

// Export für dx11z: Werte des Spielerautos, solange die Anzeige an ist und das Auto fährt (Wert jünger als 1 s).
extern "C" __declspec(dllexport) int LfspSmokeInfo(LfspSmokeInfoData * out)
{
    if (!out || !g_infoShown || !g_cfg.on || !g_infoValid || g_tick - g_infoTick > 32)
    {
        return 0;
    }
    *out = g_info;
    return 1;
}
static_assert(std::is_same_v<decltype(&LfspSmokeInfo), LfspSmokeInfoFn>);

void lfsp_smoke::Forget(void * set)
{
    g_sets.erase(set);
}

void lfsp_smoke::AfterSetUpdate(void * set, int enable)
{
    const int detail = *reinterpret_cast<const int *>(kDetail);
    if (!g_cfg.on || detail == 0 || !set)
    {
        return;
    }
    auto * car = At<unsigned char *>(set, 0x34);
    if (!car)
    {
        return;
    }
    SetState & s = g_sets[set];
    s.car = car;
    s.live = true;
    // Mehrere Aufrufe im selben Takt (das Log zeigte das Radtempo abwechselnd 0 und echt): Wärme nur einmal je Takt.
    const bool step = !s.stepped || s.lastTick != g_tick;
    s.stepped = true;
    s.lastTick = g_tick;

    const float dry = Dryness();
    const float * cam = reinterpret_cast<const float *>(kCameraPos);
    const auto * smokeTable = reinterpret_cast<const int *>(kSmokeTable);
    const unsigned maxCount = std::max(1u, static_cast<unsigned>(g_cfg.maxParticles * detail) >> 8);
    const auto * specs = At<unsigned char *>(car, 0x760);
    const int gear = static_cast<signed char>(At<unsigned char>(car, 0xD82));
    const float rpm = At<float>(car, 0xDB4);
    const float along = At<float>(car, 0xD60); // Längstempo des Autos, m/s
    float engineSpeed = 0.0f; // Tempo, das Motor und Gang dem angetriebenen Rad vorgeben
    if (specs && gear >= 2 && gear < 8)
    {
        const float ratio = At<float>(const_cast<unsigned char *>(specs), 0x60 + 4 * gear);
        if (ratio > 1.0f)
        {
            engineSpeed = rpm / ratio;
        }
    }
    const bool throttle = At<unsigned char>(car, 0xD7F) > 128;
    const float steerRatio = specs ? At<float>(const_cast<unsigned char *>(specs), 0xFC) : 17.0f;
    const float * carVel = reinterpret_cast<const float *>(car + 0x33C);
    for (int i = 0; i < 4; ++i)
    {
        auto * emitter = At<unsigned char *>(set, 8 + 4 * i);
        if (!emitter)
        {
            continue;
        }
        auto * def = At<unsigned char *>(emitter, 0x24);
        if (!def || !IsSmokeDef(def))
        {
            continue;
        }
        if (g_defs.find(def) == g_defs.end())
        {
            ApplyDef(def);
        }
        Wheel & w = s.wheel[i];
        unsigned char * block = car + 0x7B8 + i * 0xC4;
        const float * p = reinterpret_cast<const float *>(block + 0x40);
        const int surface = At<int>(block, 0x8C) & 0xF;
        if (step)
        {
            const float * hold = reinterpret_cast<const float *>(block + 0x9C);  // −16 · v lokal: quer, hoch, längs
            const float * force = reinterpret_cast<const float *>(block + 0x90); // Reifenkraft quer, 0, längs (m/s²)
            float vq = -hold[0] / 16.0f;
            const float vl = -hold[2] / 16.0f;
            if (At<int>(block, 0xC0) != 0)
            {
                // Vorderrad: Querschlupf in Radachsen. Lenkwinkel ψ = steerRatio · δ / 17 in 1/256 Umdrehung. Der
                // Drehsinn ist nicht belegt; der kleinere der beiden Querwerte zählt (so wird Lenken nie zu Schlupf).
                const float psi = At<float>(block, 0xB4) * steerRatio / 17.0f * (6.2831853f / 256.0f);
                const float a = vq * std::cos(psi) - vl * std::sin(psi);
                const float b = vq * std::cos(psi) + vl * std::sin(psi);
                vq = std::fabs(a) < std::fabs(b) ? a : b;
            }
            float slideL = 0.0f;
            bool spinning = false;
            if (At<int>(block, 0xBC) != 0)
            {
                slideL = std::fabs(vl); // blockiert oder Handbremse: gleitet mit dem ganzen Längstempo
            }
            else if (throttle && engineSpeed > std::fabs(along) + 0.5f && std::fabs(force[2]) > 0.5f)
            {
                slideL = engineSpeed - std::fabs(along); // dreht durch
                spinning = true;
            }
            // Drift unter Gas an einem Hinterrad (Schätzung, siehe Kopf): Schlupf wie das Quergleiten
            constexpr float kDriftSpin = 1.0f;
            float spin = spinning ? std::fmin(slideL, 80.0f) : 0.0f;
            if (throttle && At<int>(block, 0xC0) == 0 && At<int>(block, 0xBC) == 0 && std::fabs(vq) > 1.5f)
            {
                spin = std::fmax(spin, kDriftSpin * std::fmin(std::fabs(vq), 80.0f));
            }
            w.throwSpeed = std::fmin(6.0f, spin * g_cfg.throwShare);
            w.backDir = gear == 0 ? 1.0f : -1.0f; // Gang 0 = Rückwärtsgang
            w.slideQ = std::fabs(vq);
            w.slideL = std::fmin(slideL, 80.0f);
            w.power = std::fabs(force[0]) * std::fmin(w.slideQ, 80.0f) + std::fabs(force[2]) * w.slideL;
            // Temperatur: Heizen P · k mit k aus HeatTime (150 W/kg: +180 °C in HeatTime s), Kühlen zum Kern.
            constexpr float kLockHeat = 8.0f;
            const bool locked = At<int>(block, 0xBC) != 0;
            const float rolling = locked ? 0.0f : std::fabs(vl) + w.slideL; // Umfangsgeschwindigkeit des Rads
            const float air = std::sqrt(carVel[0] * carVel[0] + carVel[1] * carVel[1] + carVel[2] * carVel[2]);
            w.coolTau = g_cfg.coolTime /
                        (1.0f + 0.6f * std::pow(rolling / 10.0f, 0.8f) + 0.4f * std::pow(std::fmin(air, 90.0f) / 10.0f, 0.8f));
            const float k = 180.0f / (150.0f * g_cfg.heatTime) * (locked ? kLockHeat : 1.0f);
            w.heat += kDt * (w.power * k - (w.heat - w.core) / w.coolTau);
            w.heat = std::fmin(330.0f, std::fmax(20.0f, w.heat));
            w.core += kDt * ((w.heat - w.core) / 60.0f + 0.1f * std::fmin(rolling, 60.0f) / 30.0f - (w.core - 20.0f) / 300.0f);
            w.core = std::fmin(w.heat, std::fmax(20.0f, w.core));
            for (int c = 0; c < 3; ++c)
            {
                w.vel[c] = carVel[c];
            }
        }
        const bool hard = smokeTable[surface] == 1;
        w.target = (enable & 0xFF) != 0 && hard
                       ? Smoothstep(g_cfg.smokeTemp, g_cfg.fullTemp, w.heat) * std::fmin(1.0f, w.power / g_cfg.fullPower) * dry
                       : 0.0f;
        if (step)
        {
            const float tau = w.target > w.produce ? g_cfg.rampTime : 0.3f;
            w.produce = tau > 0.01f ? w.produce + (w.target - w.produce) * (1.0f - std::exp(-kDt / tau)) : w.target;
            if (w.produce < 0.0005f && w.target <= 0.0f)
            {
                w.produce = 0.0f;
            }
        }

        w.where[0] = p[0];
        w.where[1] = p[1] + g_cfg.height;
        w.where[2] = p[2];
        float * record = At<float *>(set, 4) + i * 12;
        record[0] = w.where[0];
        record[1] = w.where[1];
        record[2] = w.where[2];
        record[3] = p[1];
        const float dx = w.where[0] - cam[0];
        const float dy = w.where[1] - cam[1];
        const float dz = w.where[2] - cam[2];
        At<unsigned char>(emitter, 0x2C) = w.produce > 0.001f ? 1 : 0;
        At<int>(emitter, 0x08) = 100;
        At<float>(emitter, 0x10) = dx * dx + dy * dy + dz * dz;
        At<float>(emitter, 0x40) = 1.0f;
        // Teilchen je Schritt: Rate, bei Tempo mindestens eines je StartSize Weg (durchgehendes Band)
        const float ground = std::sqrt(w.vel[0] * w.vel[0] + w.vel[2] * w.vel[2]);
        const float perStep = std::fmax(g_cfg.rate * kDt, ground * kDt / g_cfg.startSize);
        At<float>(emitter, 0x44) = perStep * w.produce * std::sqrt(w.produce);
        At<unsigned>(emitter, 0x54) = maxCount;
    }

    if (step && car == *reinterpret_cast<unsigned char **>(kPlayerCars))
    {
        // Werte für die Anzeige in dx11z ([Debug] SmokeInfoKey, Export LfspSmokeInfo)
        g_info.version = 1;
        g_info.dry = dry;
        g_info.smokeTemp = g_cfg.smokeTemp;
        g_info.fullTemp = g_cfg.fullTemp;
        g_info.fullPower = g_cfg.fullPower;
        g_info.rampTime = g_cfg.rampTime;
        for (int i = 0; i < 4; ++i)
        {
            const Wheel & w = s.wheel[i];
            LfspSmokeWheel & o = g_info.wheel[i];
            auto * emitter = At<unsigned char *>(set, 8 + 4 * i);
            o.heat = w.heat;
            o.core = w.core;
            o.power = w.power;
            o.target = w.target;
            o.amount = w.produce;
            o.slideQ = w.slideQ;
            o.slideL = w.slideL;
            o.coolTau = w.coolTau;
            o.throwSpeed = w.throwSpeed;
            o.particles = emitter ? At<int>(emitter, 0x50) : 0;
            o.maxParticles = static_cast<int>(maxCount);
        }
        g_infoTick = g_tick;
        g_infoValid = true;
    }

    if (step && g_cfg.log && Log && car == *reinterpret_cast<unsigned char **>(kPlayerCars))
    {
        const DWORD now = GetTickCount();
        if (now - g_logTime >= 1000)
        {
            char line[1024] = {};
            int n = 0;
            for (int i = 0; i < 4 && n >= 0 && n < static_cast<int>(sizeof(line)); ++i)
            {
                const Wheel & w = s.wheel[i];
                auto * emitter = At<unsigned char *>(set, 8 + 4 * i);
                n += std::snprintf(line + n, sizeof(line) - n, " | Rad %d: quer %.1f, laengs %.1f m/s, %.0f W/kg, %.0f C (Kern %.0f, kuehlt %.1f s), "
                                   "Rauch %.2f, Teilchen %d", i, w.slideQ, w.slideL, w.power, w.heat, w.core, w.coolTau, w.produce,
                                   emitter ? At<int>(emitter, 0x50) : -1);
            }
            Log("Reifenrauch: %u Takte in %.1f s, trocken %.2f, Gang %d, %.0f U/min, Motor-Radtempo %.1f, laengs %.1f m/s, "
                "Gas %s%s", g_logTicks, (now - g_logTime) / 1000.0f, dry, gear, rpm, engineSpeed, along,
                throttle ? "ja" : "nein", line);
            g_logTime = now;
            g_logTicks = 0;
        }
    }
}

void lfsp_smoke::AfterTick()
{
    ++g_tick;
    ++g_logTicks;
    if (!g_cfg.on)
    {
        return;
    }
    const float keep = std::exp(-kDt / g_cfg.dragTime);
    const float kick = g_cfg.turbulence * std::sqrt(std::fmax(0.0f, 1.0f - keep * keep));
    const float rad = g_cfg.windDirection * 0.01745329f;
    const float windX = std::sin(rad) * g_cfg.windSpeed;
    const float windZ = std::cos(rad) * g_cfg.windSpeed;
    const float * cam = reinterpret_cast<const float *>(kCameraPos);
    const float near2 = g_cfg.nearDistance * g_cfg.nearDistance;
    for (auto & entry : g_sets)
    {
        SetState & s = entry.second;
        if (!s.live)
        {
            continue;
        }
        s.live = false;
        const auto * car = static_cast<const unsigned char *>(s.car);
        const float * carVel = reinterpret_cast<const float *>(car + 0x33C);
        const float * right = reinterpret_cast<const float *>(car + 0x364);
        const float * fwd = reinterpret_cast<const float *>(car + 0x37C);
        for (int i = 0; i < 4; ++i)
        {
            auto * emitter = At<unsigned char *>(entry.first, 8 + 4 * i);
            if (!emitter || !IsSmokeDef(At<unsigned char *>(emitter, 0x24)))
            {
                continue;
            }
            const Wheel & w = s.wheel[i];
            const float lifeTicks = static_cast<float>(At<int>(At<unsigned char *>(emitter, 0x24), 0x44));
            for (auto * p = At<unsigned char *>(emitter, 0x20); p; p = At<unsigned char *>(p, 0))
            {
                float * pos = reinterpret_cast<float *>(p + 4);
                float * vel = reinterpret_cast<float *>(p + 0x14);
                const float age = At<float>(p, 0x20);
                if (age <= 1.5f)
                {
                    // neu: zufällig auf dem Weg des Rads seit dem letzten Schritt, über die Reifenbreite verteilt
                    const float back = Rand01() * kDt;
                    const float across = (Rand01() - 0.5f) * g_cfg.tyreWidth;
                    float along = (Rand01() - 0.5f) * 0.2f;
                    float up = 0.0f;
                    float throwV = w.throwSpeed * (0.5f + 0.5f * Rand01());
                    const float speed = std::sqrt(carVel[0] * carVel[0] + carVel[2] * carVel[2]);
                    const float wrapShare = g_cfg.wrap * std::fmax(0.0f, 1.0f - speed / kWrapFade);
                    if (w.throwSpeed > 0.0f && Rand01() < wrapShare)
                    {
                        // auf der Lauffläche hinten/oben, θ ab der Aufstandsfläche; Lage relativ zu Höhe Height
                        const float theta = Rand01() * 2.0f;
                        along = w.backDir * std::sin(theta) * kWheelRadius;
                        up = kWheelRadius * (1.0f - std::cos(theta)) - g_cfg.height * std::cos(theta);
                        throwV *= 0.3f;
                    }
                    const float spread = RandSym() * 0.3f * throwV;
                    for (int c = 0; c < 3; ++c)
                    {
                        pos[c] = w.where[c] - w.vel[c] * back + right[c] * across + fwd[c] * along;
                        vel[c] = (carVel[c] * g_cfg.wake + fwd[c] * w.backDir * throwV + right[c] * spread) * kDt;
                    }
                    pos[1] += up;
                    vel[0] += RandSym() * g_cfg.turbulence * kDt;
                    vel[1] = (0.05f + 0.1f * Rand01()) * kDt; // flach am Boden, der Auftrieb kommt mit RiseDelay
                    vel[2] += RandSym() * g_cfg.turbulence * kDt;
                    continue;
                }
                const float t = age * kDt;
                const float build = g_cfg.riseDelay > 0.01f ? 1.0f - std::exp(-t / g_cfg.riseDelay) : 1.0f;
                const float target[3] = { windX, g_cfg.rise * build * std::exp(-t / g_cfg.riseTime), windZ };
                for (int c = 0; c < 3; ++c)
                {
                    const float v = vel[c] / kDt; // m/s
                    const float next = target[c] + (v - target[c]) * keep + RandSym() * kick;
                    vel[c] = next * kDt;
                }
                vel[1] = std::fmax(vel[1], -0.05f * kDt); // sinkt nicht in die Straße
                // Nahe der Kamera altert das Teilchen schneller (blasser, Ende nach NearLife direkt an der Kamera):
                // sonst liegt die Wolke um ein stehendes Auto als Wand vor dem Bild.
                if (near2 > 0.0f)
                {
                    const float dx = pos[0] - cam[0];
                    const float dy = pos[1] - cam[1];
                    const float dz = pos[2] - cam[2];
                    const float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 < near2)
                    {
                        const float close = 1.0f - std::sqrt(d2) / g_cfg.nearDistance;
                        const float rest = std::fmax(0.0f, lifeTicks - age);
                        At<float>(p, 0x20) = age + close * rest / (g_cfg.nearLife / kDt);
                    }
                }
            }
        }
    }
}
