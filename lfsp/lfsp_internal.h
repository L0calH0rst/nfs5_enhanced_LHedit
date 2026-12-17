// lfsp_internal.h – shared declarations of the LFSP plugin (lfsp.asi): game addresses, types, settings
// and functions that more than one source file uses. The definitions are in the .cpp files named above each
// group.

#pragma once

#include <windows.h>
#include <mmsystem.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <map>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "lfsp_addr.h"
#include "lfsp_api.h"
#include "lfsp_hook.h"
#include "lfsp_ini.h"
#include "lfsp_keys.h"
#include "windows_table.h"
#include "carlimit_table.h"

namespace lfsp_weather
{
    void Install(const char * ini, void (*log)(const char *, ...)); // weather.cpp
    void Reload();
    void NoteFrontend();
    int RoofHint();
    bool WeatherState(float * out8);
}

namespace lfsp_coverage
{
    void Install(const char * ini, const char * dir, void (*log)(const char *, ...)); // coverage.cpp
}

namespace lfsp_smoke // tyresmoke.cpp, [TyreSmoke]
{
    void Configure(const char * ini, void (*log)(const char *, ...), bool reload);
    bool Wanted();
    void AfterSetUpdate(void * set, int enable);
    void AfterTick();
    void Forget(void * set);
    void ToggleInfo();
}

namespace lfsp
{
    // ======== Game addresses, constants and types ========

    // model.cpp
    using namespace lfsp_addr;
    constexpr std::uint32_t kExpectedTimestamp = 0x393C2E8F;
    constexpr std::uintptr_t kModelLoad   = 0x441A10; // Modell-vtable Slot 1: Laden(Name)
    constexpr std::uintptr_t kModelUpdate = 0x438440; // Modell-vtable Slot 9: Update je Bild
    constexpr std::uintptr_t kSetAnimSlot = 0x4380D0; // Mesh-Animation: Bild setzen (Modell, Slot, Wert)
    constexpr std::uintptr_t kBuildGeo    = 0x43C1B0; // Render-Schicht: Geometrie-Teile aus .crp nach Varianten-Tabelle

    // Strecken-Abschnitt: gewählte Detailstufe -> Zeiger (RDrawArticleBundle__QueueChunk)
    constexpr std::uintptr_t kTrackLod    = 0x450E86;
    constexpr std::uintptr_t kTrackCutoff = 0x450E7D; // Strecken-Abschnitt: jenseits der letzten Reichweite -> return
    constexpr std::uintptr_t kTrackDist   = 0x450E48; // Strecken-Abschnitt: Entfernung² für den Reichweiten-Vergleich
    constexpr std::uintptr_t kTrackFlags  = 0x450F81; // Strecken-Objekt: Prüfung 0x40000 + Detail-Schalter (sonst verworfen)
    constexpr std::uintptr_t kCrpBase     = 0x59F870; // .crp: Anfang der Eintragstabelle
    constexpr std::uintptr_t kCrpChild    = 0x59F7C0; // .crp-Eintrag: Unter-Eintrag mit Kennung
    constexpr std::uintptr_t kKeyBase     = 0x5E5084; // Kennungs-Vorlage (obere 16 Bit) für Unter-Einträge
    constexpr std::size_t kLayerEntrySize = 0x54;     // Listeneintrag: +0 Teil-Eintrag, +0x44 -> Kopf (Byte 9 = Animation)
    constexpr std::uintptr_t kAlloc       = 0x59EFF0; // Speicher der Engine anlegen (cdecl, Größe), wie 0x43C1B0

    // Speicher freigeben (cdecl); R3DCarLOD__Clear gibt Eintrag + 0x40 so frei
    constexpr std::uintptr_t kFree        = 0x59F050;

    // Offsets Modell-Objekt
    constexpr std::size_t kModelCar       = 0xF4;  // -> Fahrzeug-Objekt
    constexpr std::size_t kModelListOn    = 0x47C; // Teile-Liste aktiv
    constexpr std::size_t kModelAnimSlots = 0x568; // 8 Mesh-Animationen je 0x14: Bild, nächstes Bild, Anteil, max
    constexpr std::size_t kAnimSlotSize   = 0x14;
    constexpr int kAnimSlotCount = 8;
    constexpr int kAnimSlotRoof  = 1;              // Menü: FE_SetCarAnimSlot(…, 1, 0..255)
    constexpr float kRoofEndMargin = 0.001f;       // Abstand zum letzten Bild der Verdeck-Animation

    // Offsets Fahrzeug-Objekt
    constexpr std::size_t kCarConfig      = 0x558;
    constexpr std::size_t kCarStyle       = 0x568; // 0-basiert, .tpg [styleN] = Style + 1
    constexpr std::size_t kCarPartTable   = 0x56C; // 120 int: Variante je Teil
    constexpr std::size_t kCarHasRoof     = 0x594;
    constexpr std::size_t kCarFlags       = 0x52C; // Rennen: Spieler 0x105, Gegner 0xB (Testlauf 8.3)
    constexpr std::size_t kCfgRoof        = 0x510;
    constexpr std::size_t kCarLampBits    = 0xD87; // Bit 0 Lichtschalter, Bit 3/4 Blinker links/rechts (Leuchten-Logik 0x439360)
    constexpr std::size_t kModelTweens    = 0x64;  // -> zeitgesteuerte Kanäle (R3DCar__Update)
    constexpr std::size_t kModelPopUpOpen = 0x70;  // Öffnungswinkel der Klappscheinwerfer, 0 = keine
    constexpr std::size_t kModelPopUpState = 0x567; // letzter Lichtschalter, den die Klappen-Logik gesehen hat
    constexpr std::size_t kPopUpTween     = 0x110; // Klappen-Kanal: Startzeit, Dauer, Von, Ziel
    constexpr std::uintptr_t kGameTime    = 0x53BFD0; // Spielzeit in ms (wie in 0x439531)
    constexpr DWORD kPopUpTimeMs          = 1000;  // Dauer des ganzen Wegs wie im Spiel (0x3E8)
    constexpr std::size_t kCarSpecs       = 0x760; // -> carSpecs: Kopie der .sim (0x1C4), vorn der Name "1956 356 A coupe 1.6L"
    constexpr unsigned kCarFlagPlayer     = 0x100; // Annahme aus 8.3, siehe ApplyTo
    constexpr int kPartWindowOuter = 35;
    constexpr int kPartWindowInner = 47;
    constexpr int kPartStaticRoof  = 41; // starres Verdeck (Rennen), im Menü aus
    constexpr int kGeometryParts   = 0x3C; // Tabelle: 0..0x3B Geometrie, ab 0x3C Texturen
    using LoadFn        = int (__thiscall *)(void * model, const char * name);
    using UpdateFn      = void (__thiscall *)(void * model);
    using SetAnimSlotFn = void (__thiscall *)(void * model, int slot, float value);
    using BuildGeoFn    = void (__thiscall *)(void * layer, void * crp);
    using CrpBaseFn     = unsigned char * (__thiscall *)(void * crp);
    using CrpChildFn    = unsigned char * (__thiscall *)(void * entry, std::uint32_t tag);
    using AllocFn       = void * (__cdecl *)(std::size_t size);
    using FreeFn        = void (__cdecl *)(void * p);

    // config.cpp
    struct WindowValues
    {
        int outer = 0;
        int inner = 0;
    };

    // model.cpp
    struct AnimSlotSnapshot
    {
        int frame = -1;
        float frac = 0.0f;
        float max = 0.0f;
    };

    // Ein Geometrie-Teil aus der .crp (Kopf bei Teil + 0x44)
    struct PartInfo
    {
        int part = 0;
        int variant = 0;
        int slot = 0;   // Mesh-Animation (0 = keine)
        int flags = 0;
    };

    struct Layer
    {
        void * layer = nullptr;
        void * crp = nullptr;
        std::uint32_t vtable = 0; // beim Aufbau; ein gelöschtes Objekt hat danach eine andere
    };

    // Eine Scheibe in einer Render-Schicht: Listeneintrag, Positions-Puffer (Eintrag + 0x40), Höhe auf der Achse
    struct ShiftEntry
    {
        unsigned char * entry = nullptr;
        float * buf = nullptr;
        std::uint32_t n = 0;
        float height = 0.0f;
        float slope = 0.0f; // Änderung der Querachse je Einheit auf der Hochachse (Ausgleichsgerade der Vertices)
        float beltA = 0.0f; // Brüstungslinie (Unterkante der geschlossenen Scheibe): hoch = beltA + beltB · längs
        float beltB = 0.0f;
        std::vector< float > orig; // Positionen beim Sammeln (mit etwaigen Schadens-Verformungen)
        bool own = false; // vom Plugin angelegt (sonst vom Spiel für das Schadensmodell)
    };

    struct ModelState
    {
        std::string name;
        std::vector< Layer > layers;
        std::vector< std::pair< int, int > > roofSaved; // Teil, Original-Variante
        float roofStartValue = -1.0f;                    // Stellung nach dem Einschalten (offen/geschlossen)
        bool roofStartChecked = false;                   // Rennen: starres Start-Verdeck schon ersetzt?
        int jiggle = 0;                                  // 2: nach Neuaufbau Animationen verstellen, 1: zurückstellen
        float jiggleFrom[8] = {};
        float jiggleTo[8] = {};
        float slotValues[8] = {};
        bool windowsOpen = false;
        bool windowShiftOnly = false; // keine offene Variante ([Windows] fehlt): Scheiben bleiben unten in der Tür
        bool reapplyShift = false;    // nach einem Neuaufbau die abgesenkten Scheiben wieder absenken
        WindowValues closed;
        unsigned windowToggleSeen = 0;
        unsigned roofToggleSeen = 0;
        std::vector< ShiftEntry > shifts; // verschobene Scheiben (Messbuild 8.3e)
        float shiftApplied = 0.0f;        // aktuell angewandter Weg in Scheibenhöhen
        float shiftFrom = 0.0f;
        float shiftTo = 0.0f;
        double shiftStart = 0.0; // AnimNowMs
        bool shiftAnimating = false;
        bool roofAnimating = false;
        double roofStart = 0.0;  // AnimNowMs
        float roofFrom = 0.0f;
        float roofTo = 0.0f;
        AnimSlotSnapshot slots[kAnimSlotCount];
        DWORD slotLogged[kAnimSlotCount] = {};
        int roof = 0x7FFFFFFF;
        int style = -1;
        int t35 = -1;
        int t47 = -1;
        bool seen = false;
        bool oppRoofDone = false;          // Gegner: Verdeck nach OpponentRoofs gesetzt (oder nichts zu tun)
        int oppRoofWait = 0;               // Bilder gewartet, bis das Wetter bekannt ist
        int feStyle = -1;                  // Menü: [styleN], zu dem feTable gehört
        std::vector< int > * feTable = nullptr; // Eintrag in g_feTables (Zeiger in std::map bleiben gültig)
        int year = -1;            // Baujahr aus carSpecs (0 = nicht lesbar), -1 = noch nicht gelesen (9.8)
        void * yearCar = nullptr; // Fahrzeug-Objekt, zu dem year gehört
        std::vector< float > pipes; // Auspuff-Mündungen im Modellraum, je Rohr x, y, z (Teil 17, doc/AUSPUFF.md)
        bool pipesRead = false;     // Schicht 1 ausgewertet (leer = Modell ohne Teil 17, dann [Damage]-Werte)
    };

    // config.cpp
    // [Lights] Lichtfarbe nach Baujahr (9.9, doc/LICHT.md §8.3): Stützpunkte Jahr -> Farbe, Helligkeit
    struct YearColour
    {
        int year;
        float rgb[3];
        float strength;
    };

    // Mehr als 9 Autos (12.4, VERKEHR.md §6.6): Tabellen pro Auto liegen dann in eigenem Speicher.
    constexpr int kGameCars = 9;
    constexpr int kMaxCarsLimit = 16;                       // Obergrenze für [Cars] MaxCars

    // debug_render.cpp
    // EAGL_DrawWorldMesh schickt jedes Dreieck, das einen Rand schneidet, an den Clipper (cdecl, 14 Argumente):
    // Indizes a, b, c in die Vertex-Liste v (8 Floats je Vertex: x, y, z im Kamera-Raum mit Sichtfeld |x|, |y| <= z,
    // dann 1/z), OR der Clip-Codes, Guard-Faktor, Attribut-Schalter, near, far; Ausgabe: Zeiger auf das Polygon und Anzahl.
    // LFSP rechnet das Dreieck selbst gegen near/far und |x|, |y| <= z und vergleicht die sichtbare Fläche (x/z, y/z).
    using ClipFn = void(__cdecl *)(int, int, int, unsigned, float, float *, int, int, int, int, float, float, float **, int *);

    // lights.cpp
    // Die Leuchten-Schicht des Automodells (ab 0x43D800) prüft jede Leuchte mit R3DCar__GetLamp(model, Nummer) gegen
    // ihr Byte in [model + 0x2D4] (0x43D8C4; gespiegelte Hälfte mit eigener Nummer an +0x4E bei 0x43DAC9, x negiert).
    // EBP zeigt dabei auf die Leuchte: Lage +0 (x, y, z am Modell), Farbe +0x40 (0xAARRGGBB, das Spiel nimmt RGB).
    // LFSP merkt sich je Modell Nummer, Lage und Farbe; dx11z fragt das über LfspModelLamps ab.
    constexpr std::uintptr_t kLampTest     = 0x443660;
    constexpr std::uintptr_t kLampCall     = 0x43D8C4;
    constexpr std::uintptr_t kLampCallMirr = 0x43DAC9;
    constexpr int kLampSlots = 16;

    struct LampInfo
    {
        const unsigned char * lamp = nullptr;
        float pos[3] = {};
        std::uint32_t colour = 0;
    };

    struct ModelLamps
    {
        LampInfo slots[kLampSlots];
    };

    // Tacho (HSpeedometer__HSpeedometer) und Drehzahlmesser (HTach__HTach) wählen beim Aufbau des HUD Zifferblatt und
    // Zeiger nach dem Nachtflag 0x628A28 aus Namenstabellen [Tag, Nacht] und legen über kGaugeCreate vier Bild-Objekte
    // an (Instrument + 0xC4/0xC8/0xCC/0xD0 = Felder 0x31..0x34; 0x31 Zifferblatt, 0x33/0x34 Zeiger, 0x32 Rahmen
    // gleich). LFSP legt dazu die Bilder der anderen Fassung an und tauscht im Rennen je nach Lichtschalter (car +
    // 0xD87 Bit 0, nur L; die Lichthupe ändert den Schalter nicht). Vor dem Abbau stellt LFSP die Bilder des Spiels
    // zurück und gibt die eigenen über ihren Destruktor (vtable Slot 0, Argument 1) frei, wie kGaugeDtor es mit seinen
    // macht.
    constexpr std::uintptr_t kGaugeCreate     = 0x4212A0;
    constexpr std::uintptr_t kGaugeCallSpeedo = 0x42E7FB;
    constexpr std::uintptr_t kGaugeCallTach   = 0x42F464;
    constexpr std::uintptr_t kGaugeDtorDelete = 0x421580; // vtable 0x5B2AAC Slot 0 (thiscall, Flags)
    constexpr std::uintptr_t kGaugeDtor       = 0x4215F0; // von den Destruktoren der Tacho-/Drehzahl-Klassen
    using DeleteFn      = void (__thiscall *)(void * object, int flags);
    using GaugeDtorFn   = void (__fastcall *)(void * gauge);

    // camera.cpp
    // Kamera-Zustand je Spieler ab 0x627E80 (Abstand 0x10C): +0 Zielauto, +0x24 Position, +0x38 FOV-Ziel, +0x58 FOV
    // (halber Winkel in Grad), +0x7C Drehung 3x3, +0xBC Typ (Wort, Namen wie fe.txt: 2..4 TailCam, 12 TVCam …),
    // +0xBE Platz in der Liste der Kamerataste, +0xC0 Flags (Bit 7 = Wiederholung). Game_CamTick rechnet je Takt die
    // Kamera nach Typ, Game_CamView baut daraus je Bild die View-Matrix, Game_CamCycle ist die Kamerataste.
    // Cinematic nutzt den Regisseur der Wiederholung: Game_CamDirector prüft die Trigger aus *_cameras.scn gegen jedes
    // Auto (car + 0x10E4 = Kamera der letzten Zone) und stellt mit Game_CamApplyTrackCamera die Streckenkamera ein.
    constexpr std::uintptr_t kCamTick     = 0x463C30;
    constexpr std::uintptr_t kCamView     = 0x464F80; // cdecl(Spieler, out, Spiegel)
    constexpr std::uintptr_t kCamCycle    = 0x465A60; // cdecl(Spieler)
    constexpr std::uintptr_t kCamState    = 0x627E80;
    constexpr std::size_t kCarPos = 0x330, kCarVel = 0x33C, kCarRight = 0x364, kCarUp = 0x370, kCarFwd = 0x37C;

    // config.cpp
    // Schalter, nach denen Init Hooks und Patches setzt (dieselben Bedingungen wie dort) bzw. Werte, die Init fest
    // einbaut. Ändert ReloadKey einen davon, wirkt die Änderung erst nach einem Neustart oder nur teilweise.
    // MaxCars und SimTrace meldet LoadConfig selbst, [Weather] und [TyreSmoke] ihre eigenen Lesestellen.
    using HookSetting = std::pair< const char *, std::string >;

    // camera.cpp
    using CamTickFn  = void (__cdecl *)();
    using CamViewFn  = void (__cdecl *)(int player, float * out, int mirror);
    using CamCycleFn = void (__cdecl *)(int player);

    // Motorgeräusch (doc/FENSTER-VERDECK.md §5a): Snd_EngineVoiceOut(Platz, Lautstärke, Tonhöhe, ...) gibt den Motorton
    // aus; in der Innenansicht des eigenen Autos hebt LFSP die Lautstärke bei offenem Verdeck/offenen Fenstern an.
    using EngineVoiceFn = void (__cdecl *)(int, int, int, int, int, int, int, int);

    // TV-Kamera-Ton (doc/KAMERA.md §4): Game_CamListener 0x4654A0 (cdecl Spieler, Hörer, Bewegung) kopiert aus
    // Snd_RaceTick die Kameraposition als Ton-Hörer nach 0x655E50. Die TV-Kamera (Typ 12) steht oft 20–100 m weg;
    // dafür nehmen Motor, Rollgeräusch, Aufprall und Hupe des Hörerautos eigene, weit reichende Kurven (Motor
    // 40000 / (Abstand + 15) statt 2048 / (Abstand + 2), Aufprall 8192 / (Abstand + 1) statt 512 / (Abstand + 2)).
    // Bei 30 m ist das 3–4× so laut wie die Verfolgerkamera. LFSP schaltet diese Kurven ab und setzt den Hörer aller
    // Streckenkameras auf der Linie Kamera → Auto auf genau g_tvSoundDist zum Zielauto, damit der Pegel beim Wechsel
    // nicht vom Kameraabstand abhängt (fahrende Kameras Typ 11 waren sonst bis über 25 m entfernt und viel leiser).
    // Richtung (Panorama) und Tonhöhen-Doppler bleiben die der Kamera. Nur die Ausgabe wird verschoben, die
    // Kollisionsprüfungen in Game_CamListener laufen weiter mit der echten Kameraposition.
    using CamListenerFn = void (__cdecl *)(int player, float * out, int * motion);

    // debug_freecam.cpp
    // Numpad 8/5/4/6 vor/zurück/links/rechts, Numpad 9/3 hoch/runter, Numpad 7/1 Blick hoch/runter,
    // Numpad / und * Blick links/rechts, Maus = Blick (eingefangen, das Spiel bekommt keine Mausnachrichten),
    // Mausrad = Tempo, Numpad + / - = FOV, Numpad 0 = zurück zur Kamera des Spiels; Umschalt schnell, Strg langsam.
    // Das Auto fährt weiter mit den Eingaben des Spiels; der Rückspiegel bleibt beim Auto.
    struct FreeCamState
    {
        bool on = false;
        bool valid = false;
        LARGE_INTEGER last = {};
        float pos[3] = {};
        float rot[9] = {};     // Zeilen wie out + 3: rechts (ggf. gespiegelt), oben, vorn
        float sideSign = 1.0f; // Zeile 0 · tatsächliches Rechts
        float vel[3] = {};     // geglättete Bewegung, m/s
        float speedScale = 1.0f; // Mausrad
        float fov = 75.0f;
        bool captured = false;
    };

    // camera.cpp
    constexpr std::uintptr_t kGameWindow = 0x6B7BF8; // HWND des Spiels

    // Das Frontend zeichnet seinen 3D-Raum (Garage = Hauptmenü, Händler, Streckenwahl …) in FE_DrawDebugInfo mit der
    // View FRONT_END + 0xFC. Deren Kamerablock (+0xB8, Aufbau wie bei Game_ViewSetRotation/-Position) setzt das Spiel
    // im Menü nicht je Bild; LFSP schreibt dort die eigene Kamera hinein. Rechte Maustaste halten: Maus = Blick,
    // Tasten wie bei der Freecam (Numpad 8/5/4/6 vor/zurück/seitlich, 9/3 hoch/runter, 7/1 und / * Blick), Mausrad
    // vor/zurück; Umschalt schnell, Strg langsam. Losgelassen bleibt die Kamera stehen. Numpad 0, mittlere Maustaste
    // oder ein neuer 3D-Raum: zurück zur Kamera des Spiels.
    constexpr std::uintptr_t kFeDraw = 0x4D2F30;
    using FeDrawFn = void (__fastcall *)(void *);

    // traffic.cpp
    // B29: Wasser-Gischt der Autos (System WTSP in GameData/Render/carpart.dat) ist im Original hellblau
    // (color.0 = 0x38599BD0, color.1 = 0x1C5A9ABC, ARGB). R_LoadParticleFiles 0x455570 (fastcall, ecx = Halter der
    // Map Tag -> Definition) liest particle.dat und carpart.dat in eine Map: map = *halter = {Kopf, Anzahl},
    // Kopf = *map, Wurzel = Kopf + 4 (vgl. das Leeren am Anfang: R_ParticleTreeA_EraseSubtree(*(*map + 4)), map[1] = 0),
    // Knoten +8 links, +0xC rechts (leer = 0), +0x10 Tag, ab +0x14 die 124 Byte der Definition (Farben +0x6C/+0x70).
    // Nach dem Laden ersetzt LFSP dort das RGB, Alpha bleibt; nur wenn noch die Originalwerte stehen.
    constexpr std::uintptr_t kLoadParticles = 0x455570;
    using LoadParticlesFn = void (__fastcall *)(void *);

    // ======== Settings, state and functions, by the file that defines them ========

    // lfsp.cpp
    std::uintptr_t CarAddr(std::uintptr_t addr);
    unsigned char * CarAt(std::uint32_t i);
    void Log(const char * fmt, ...);
    bool InFrontend();
    double AnimNowMs();
    bool PatchBytes(const char * name, std::uintptr_t target, const unsigned char * expected, const unsigned char * replacement, std::size_t size);
    bool PatchJump(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size, void * dest);
    bool InstallHook(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size, void * detour, void ** original);

    // config.cpp
    extern int g_measure;
    extern int g_windowKey;
    extern int g_roofKey;
    extern int g_roofTimeMs;
    extern int g_applyTo;
    extern std::string g_soundDir;
    extern std::string g_roofOpenSound;
    extern std::string g_roofCloseSound;
    extern std::string g_windowSound;
    extern int g_roofVolume;
    extern int g_windowVolume;
    extern int g_roofInMenu;
    extern bool g_soundFollowGame;
    extern float g_soundDistance;
    extern int g_oppRoofs;
    extern int g_oppRoofsOpen;
    extern int g_reloadKey;
    extern bool g_reloadKeyDown;
    extern int g_smokeInfoKey;
    extern bool g_smokeInfoKeyDown;
    extern int g_configGeneration;
    extern std::string g_iniPath;
    extern int g_windowAnimate;
    extern int g_windowAxis;
    extern int g_windowDownSign;
    extern float g_windowDepth;
    extern int g_windowTimeMs;
    extern int g_windowSideAxis;
    extern float g_windowTilt;
    extern float g_windowSink;
    extern float g_windowForward;
    extern int g_windowForwardSign;
    extern std::map< std::string, WindowValues > g_openValues;
    extern int g_colourByYear;
    extern int g_trackDetail;
    extern float g_trackRange;
    extern int g_trackFollowView;
    extern int g_trackDiag;
    extern int g_trackDiagKey;
    extern int g_clipDiag;
    extern bool g_guardBand;
    extern float g_cullRadiusScale;
    extern std::vector< YearColour > g_yearColours;
    extern int g_highKey;
    extern int g_highFadeMs;
    extern float g_highBeam;
    extern double g_highTick;
    extern bool g_highLogged;
    extern bool g_highDown;
    extern int g_flashPopUps;
    extern int g_signalsInSync;
    extern int g_thirdBrakeOnly;
    extern float g_highGlow;
    extern float g_lampBoost;
    extern float g_glowMinSize;
    extern bool g_lampHeadGlow;
    extern float g_glowSize;
    extern int g_glowMinLogged;
    extern bool g_highBroken;
    extern int g_gaugesFollowLights;
    extern unsigned char * g_flashCar;
    extern int g_cineInCycle;
    extern int g_cineKey;
    extern int g_cineEngine;
    extern float g_tvSoundDist;
    extern int g_sprayColour;
    extern int g_action;
    extern int g_actionKey;
    extern unsigned g_actionCams;
    extern float g_actSide;
    extern float g_actLook;
    extern float g_actHeight;
    extern float g_actBrake;
    extern float g_actBounce;
    extern float g_actFov;
    extern float g_actShake;
    extern float g_actRoll;
    extern float g_actOvershoot;
    extern float g_actBuildUp;
    extern float g_actSpeedBoost;
    extern float g_cockpitFov;
    extern float g_replayMinFov;
    extern DWORD g_fovLogTick;
    extern float g_engineRoofBoost;
    extern float g_engineWindowBoost;
    extern float g_actImpact;
    extern int g_actWallCheck;
    extern bool g_cineKeyDown;
    extern bool g_actionKeyDown;
    extern int g_freeKey;
    extern float g_freeSpeed;
    extern float g_freeFast;
    extern float g_freeFov;
    extern float g_freeMouse;
    extern bool g_freeKeyDown;
    extern int g_menuCam;
    extern float g_menuCamSpeed;
    extern float g_menuCamMouse;
    extern int g_menuCamStopSpin;
    extern int g_menuCamKeep;
    extern unsigned g_windowToggles;
    extern unsigned g_roofToggles;
    extern bool g_windowKeyDown;
    extern bool g_roofKeyDown;
    extern int g_trafficMeasure;
    extern int g_trafficRandom;
    extern std::vector<std::string> g_trafficPoolNames;
    extern std::vector<std::string> g_trafficTrackOnly;
    extern int g_trafficCount[4];
    extern int g_trafficPorsches;
    extern int g_trafficOvertake;
    extern int g_trafficFollowGap;
    extern int g_trafficFollowTime;
    extern std::vector<std::pair<std::uint32_t, int>> g_trafficColours;
    extern int g_trafficColourRandom;
    extern int g_trafficActive;
    extern int g_maxCars;
    extern std::uint8_t * g_carLimitNew[kCarLimitRegionCount];
    std::string CarKey(const char * name);
    extern int g_exhaustSmoke;
    extern int g_simTrace;
    extern int g_simTraceFields[4];
    extern int g_simTraceFieldCount;
    extern int g_simTraceCar;
    extern int g_simTraceDumpSec;
    extern int g_forceCops;
    extern int g_stateLog;
    extern float g_exhaustStart;
    extern float g_exhaustFull;
    extern float g_exhaustMin;
    extern float g_exhaustMax;
    extern float g_exhaustBack;
    extern float g_exhaustSide;
    extern float g_exhaustHeight;
    extern float g_exhaustIdle;
    extern float g_exhaustRain;
    extern float g_exhaustSnow;
    extern int g_exhaustPipes;
    extern float g_exhaustSpeed;
    extern float g_exhaustRise;
    extern float g_exhaustLifetime;
    extern float g_exhaustStartSize;
    extern float g_exhaustEndSize;
    void LoadConfig(const std::string & iniPath, bool reload = false);
    std::vector< HookSetting > HookSettings();
    extern std::vector< HookSetting > g_hookSettings;
    void ReloadConfig();

    // model.cpp
    extern LoadFn g_origLoad;
    extern UpdateFn g_origUpdate;
    extern BuildGeoFn g_origBuildGeo;
    extern std::map< void *, ModelState > g_models;
    extern std::map< const void *, int > g_yearByCar;
    extern std::map< std::string, std::vector< PartInfo > > g_catalog;
    extern std::map< std::string, std::vector< PartInfo > > g_animParts;
    extern std::map< std::string, std::vector< int > > g_feTables;
    extern int g_playerYear;
    bool IsTarget(void * model, const ModelState & st);
    bool ReadLayerHead(void * layer, std::uint32_t & vtable, void *& model);
    bool LayerValid(void * model, const Layer & l);
    bool ReadSpecsName(unsigned char * car, char (&name)[32]);
    int ParseYear(const char * name);
    std::uint32_t AnimVertexCount(unsigned char * atri, unsigned layerId);
    void RebuildGeometry(void * model, ModelState & st);
    bool ReadPartBase(unsigned char * entry, int & part, int & variant);
    void __fastcall HookBuildGeo(void * layer, void *, void * crp);
    int __fastcall HookLoad(void * model, void *, const char * name);
    extern bool g_soundsOpen;
    extern std::uint32_t g_oppRoofSeed;
    void __fastcall HookUpdate(void * model, void *);

    // roof_windows.cpp
    float SlotValue(void * model, int slot);
    float SlotMax(void * model, int slot);
    extern std::map< std::string, std::map< int, int > > g_tpgStyles;
    int TpgStyleValue(const std::string & name, int style, int part);
    void ReplaceStartRoof(void * model, ModelState & st);
    void ToggleRoof(void * model, ModelState & st);
    void AnimateRoof(void * model, ModelState & st);
    void RecordMenuTable(void * model, ModelState & st);
    const float * VertexData(unsigned char * atri, unsigned layerId, std::uint32_t & count);
    void CollectWindows(void * model, ModelState & st);
    void ApplyShift(void * model, ModelState & st, float fraction);
    void AnimateShift(void * model, ModelState & st);
    void ToggleWindows(void * model, ModelState & st);
    void ApplyOpponentRoof(void * model, ModelState & st);

    // lights.cpp
    bool YearTint(int year, float (&tint)[3]);
    void UpdateFlasher(void * model, ModelState & st);
    void UpdateYear(void * model, ModelState & st);
    float UpdateHighBeam();
    extern std::map< const void *, ModelLamps > g_modelLamps;
    void ForgetModelLamps(const void * model);
    void LampTestDetour();
    void LampTestMirroredDetour();
    void LampGlowBoostDetour();
    void LampGlowAlphaDetour();
    void LampGlowSizeDetour();
    void LampGlowSizeHeightDetour();
    extern DeleteFn g_origGaugeDtorDelete;
    extern GaugeDtorFn g_origGaugeDtor;
    void * __fastcall HookGaugeCreate(void * gauge, void *, std::uint32_t a1, std::uint32_t a2, std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6, std::uint32_t a7, std::uint32_t a8, std::uint32_t a9, std::uint32_t a10, std::uint32_t a11, std::uint32_t a12, std::uint32_t a13, std::uint32_t a14, std::uint32_t a15, std::uint32_t a16, std::uint32_t a17, std::uint32_t a18, std::uint32_t a19, std::uint32_t a20, std::uint32_t a21, std::uint32_t a22, std::uint32_t a23, std::uint32_t a24);
    void __fastcall HookGaugeDtorDelete(void * gauge, void *, int flags);
    void __fastcall HookGaugeDtor(void * gauge);
    void UpdateGauges(void * model, ModelState & st);

    // sound.cpp
    void QueueSound(std::string text, std::string what = std::string());
    void OpenSound(const char * alias, const std::string & file, int volume);
    void PlayCarSound(const char * alias, void * model);
    void UpdateSoundPause();

    // input.cpp
    bool GameKeyDown(int vk);
    bool KeyPressed(int vk, bool & wasDown);
    void PollKeys();

    // camera.cpp
    extern CamTickFn g_origCamTick;
    extern CamViewFn g_origCamView;
    extern CamCycleFn g_origCamCycle;
    extern bool g_cineActive;
    extern DWORD g_camLogTick;
    float Dot(const float * a, const float * b);
    unsigned char * CamState(int player);
    short CamType(int player);
    bool InRace();
    unsigned char * PlayerCar();
    void __cdecl HookCamCycle(int player);
    void __cdecl HookCamTick();
    void Smooth(float & value, float target, float tau, float dt);
    void Yaw(float * v, float s, float c);
    void RebuildView(float * out);
    extern EngineVoiceFn g_origEngineVoice;
    void __cdecl HookEngineVoice(int slot, int volume, int pitch, int a4, int a5, int a6, int a7, int a8);
    extern CamListenerFn g_origCamListener;
    void __cdecl HookCamListener(int player, float * out, int * motion);
    void MenuSpinTimeDetour();
    extern FeDrawFn g_origFeDraw;
    void __fastcall HookFeDraw(void * app);
    void __cdecl HookCamView(int player, float * out, int mirror);

    // world.cpp
    extern void * g_sphereOrig;
    unsigned __fastcall SphereHook(void * self, void *, const float * centre, float radius);
    extern float g_clipMargin;
    extern void * g_clipRectOrig;
    void __fastcall ClipRectHook(unsigned char * self, void *);
    void TrackLevelDetour();
    void TrackFlagDetour();
    void TrackDistDetour();
    void TrackCutoffDetour();
    extern volatile int g_queueList;
    void QueueList1Detour();
    void QueueList2Detour();
    void QueueList3Detour();
    void QueueList4Detour();
    void QueueDrainDetour();

    // traffic.cpp
    void InstallTrafficCount();
    void InstallTrafficSpawn();
    void InstallTrafficOvertake();
    extern LoadParticlesFn g_origLoadParticles;
    void __fastcall HookLoadParticles(void * holder);
    void InstallTrafficFollowGap();
    void InstallTrafficColours();
    void InstallTrafficModels();
    void InstallTrafficMeasure();

    // carlimit.cpp
    void InstallReplayGuard();
    void InstallCarLimit();

    // exhaust.cpp
    void InstallExhaustSmoke();

    // debug_model.cpp
    void LogPoses(void * model, ModelState & st, const char * why);
    void MeasureModel(void * model, ModelState & st);
    void LogLayerParts(void * model, void * layer, const char * why);
    void LogTable(void * model, const ModelState & st);
    void LogCatalog(const std::string & name, const std::vector< PartInfo > & parts);

    // debug_render.cpp
    extern void * g_clipOrig[2];
    void __cdecl ClipCheck(int which, int ia, int ib, int ic, unsigned codes, float guard, const float * v, float nearz, float farz, float * const * outV, const int * outN);

    // debug_freecam.cpp
    extern FreeCamState g_free;
    extern volatile LONG g_freeWheel;
    void FreeCamCapture(bool on);
    bool KeyHeld(int vk);
    void FreeCamView(float * out, unsigned char * view);

    // debug_sim.cpp
    void StartStateLog();
    void InstallForceCops();
    void StartSimTrace(const std::string & base);

    // ======== Templates ========

    template <typename T>
    T & At(void * base, std::size_t offset)
    {
        return *reinterpret_cast<T *>(static_cast<unsigned char *>(base) + offset);
    }

    template <typename F>
    void ForAnimatedEntries(void * layer, F f)
    {
        auto * list = At<unsigned char *>(layer, 0xC);
        const int count = At<int>(layer, 0x10);
        for (int i = 0; list && i < count; ++i)
        {
            auto * e = list + i * kLayerEntrySize;
            auto * hdr = At<unsigned char *>(e, 0x44);
            if (hdr && hdr[9] && At<unsigned char *>(e, 0) && At<float *>(e, 0x40))
            {
                f(e, hdr[9]);
            }
        }
    }

    template < int Which >
    void __cdecl ClipHook(int ia, int ib, int ic, unsigned codes, float guard, float * v, int p7, int p8, int p9, int p10,
                          float nearz, float farz, float ** outV, int * outN)
    {
        reinterpret_cast<ClipFn>(g_clipOrig[Which])(ia, ib, ic, codes, guard, v, p7, p8, p9, p10, nearz, farz, outV, outN);
        ClipCheck(Which, ia, ib, ic, codes, guard, v, nearz, farz, outV, outN);
    }
}
