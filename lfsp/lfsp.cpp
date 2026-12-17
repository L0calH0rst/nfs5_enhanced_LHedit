// lfsp.asi – LFSP (Love for Speed Porsche, bis v6a nfsp_carparts.asi): Erweiterungen für Need for Speed Porsche.
// Seitenscheiben und Verdeck im Rennen per Taste (Phase 8), Fahrzeug-Seite des Lichts (Phase 9.8 ff.), Messlog.
// Ziel: Porsche.exe v3.5 (TimeDateStamp 0x393C2E8F). Herleitung: doc/FENSTER-VERDECK.md.
// Eigene Inline-Hooks ohne Fremdbibliotheken; jede Hook-Stelle wird vor dem Schreiben gegen ihre Bytes geprüft.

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

namespace
{
    using namespace lfsp_addr;
    // ---- Adressen Porsche.exe v3.5 ----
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
    constexpr std::uintptr_t kCrpFind     = 0x59F530; // .crp: erster Eintrag mit Kennung
    constexpr std::uintptr_t kCrpBase     = 0x59F870; // .crp: Anfang der Eintragstabelle
    constexpr std::uint32_t kTagAtri      = 0x41727469; // Kennung der Teile-Einträge
    constexpr std::uint32_t kTagBase      = 0x42617365; // Unter-Eintrag eines Teils: +0x44 Teil, +0x45 Variante
    constexpr std::uintptr_t kCrpChild    = 0x59F7C0; // .crp-Eintrag: Unter-Eintrag mit Kennung
    constexpr std::uintptr_t kKeyBase     = 0x5E5084; // Kennungs-Vorlage (obere 16 Bit) für Unter-Einträge
    constexpr std::size_t kLayerEntrySize = 0x54;     // Listeneintrag: +0 Teil-Eintrag, +0x44 -> Kopf (Byte 9 = Animation)
    constexpr std::uintptr_t kAlloc       = 0x59EFF0; // Speicher der Engine anlegen (cdecl, Größe), wie 0x43C1B0
    // Speicher freigeben (cdecl); R3DCarLOD__Clear gibt Eintrag + 0x40 so frei
    constexpr std::uintptr_t kFree        = 0x59F050;

    // Render-Schicht (vtable 0x5B36AC): +4 Modell, +8 Schicht-Id, +0xC Liste, +0x10 Anzahl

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
    using CrpFindFn     = unsigned char * (__thiscall *)(void * crp, std::uint32_t tag, int a, int b);
    using CrpBaseFn     = unsigned char * (__thiscall *)(void * crp);
    using CrpChildFn    = unsigned char * (__thiscall *)(void * entry, std::uint32_t tag);
    using AllocFn       = void * (__cdecl *)(std::size_t size);
    using FreeFn        = void (__cdecl *)(void * p);

    LoadFn     g_origLoad     = nullptr;
    UpdateFn   g_origUpdate   = nullptr;
    BuildGeoFn g_origBuildGeo = nullptr;

    // ---- Konfiguration ----
    struct WindowValues
    {
        int outer = 0;
        int inner = 0;
    };

    int g_measure     = 0;
    int g_windowKey   = 'F';
    int g_roofKey     = 'V';
    int g_roofTimeMs  = 2200;
    int g_applyTo     = 0; // 0 = im Rennen nur Spielerauto, 1 = alle Autos
    // Geräusche über MCI (WAV und MP3, mehrere gleichzeitig); Dateien relativ zum Plugin-Ordner
    std::string g_soundDir;
    std::string g_roofOpenSound  = "lfsp_roof_open.wav";  // fesfx.bnk Nr. 14
    std::string g_roofCloseSound = "lfsp_roof_close.wav"; // fesfx.bnk Nr. 15
    std::string g_windowSound    = "lfsp_window.wav";
    int g_roofVolume   = 40; // Prozent
    int g_windowVolume = 50;
    int g_roofInMenu  = 0; // 1 = Verdeck-Taste auch im Menü (das Menü setzt am Ende seinen eigenen Stand)
    bool g_soundFollowGame = true; // Geräusche mit dem Effekte-Regler des Spiels (0x5D1744) und leiser mit Abstand
    float g_soundDistance = 4.0f;  // bis zu diesem Abstand Hörer–Auto volle Lautstärke (m), darüber ∝ 1/Abstand
    int g_oppRoofs = 1;            // Verdeck der Gegner: 0 Spiel, 1 nach Wetter und Tageszeit, 2 Zufall
    int g_oppRoofsOpen = 80;       // OpponentRoofs 1: Anteil offener Verdecke im Trockenen bei Tag (%)
    int g_reloadKey = VK_END;      // lfsp.ini neu laden, 0 = keine Taste (F5 blendet im Spiel das HUD aus)
    bool g_reloadKeyDown = false;
    int g_smokeInfoKey = 0;        // [Debug] SmokeInfoKey: Reifenrauch-Anzeige in dx11z, 0 = keine Taste
    bool g_smokeInfoKeyDown = false;
    int g_configGeneration = 0;    // Zähler der Neuladungen (Export LfspConfigGeneration für dx11z)
    std::string g_iniPath;
    // Scheiben-Animation (8.3e): beim Öffnen absenken, dann Variante "offen"; beim Schließen umgekehrt
    int g_windowAnimate   = 1;     // 0 = Scheiben ohne Bewegung umschalten
    int g_windowAxis      = 1;     // Achse "oben" der Modelldaten (y, Log v4a)
    int g_windowDownSign  = -1;    // Richtung "unten" auf dieser Achse
    float g_windowDepth   = 1.05f; // Weg in Scheibenhöhen (etwas mehr als 1: Oberkante verschwindet sicher in der Tür)
    int g_windowTimeMs    = 1200;  // Dauer für den ganzen Weg
    int g_windowSideAxis  = 0;     // Querachse (x): Scheibe folgt beim Absenken ihrer Neigung
    float g_windowTilt    = 1.0f;  // Anteil der gemessenen Neigung (0 = senkrecht nach unten)
    float g_windowSink    = 0.33f; // so weit (Scheibenhöhen) darf die Unterkante unter die Brüstung sinken
    float g_windowForward = 0.15f; // Versatz nach vorn (Scheibenhöhen) am Ende des Wegs der Oberkante
    int g_windowForwardSign = -1;  // Richtung "vorn" auf der Längsachse (z; Heckspoiler Boxster bei z +1,9)
    std::map< std::string, WindowValues > g_openValues; // Schlüssel "964.1" = Fahrzeug.[styleN]

    // ---- Zustand je Modell ----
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

    // [Lights] Lichtfarbe nach Baujahr (9.9, doc/LICHT.md §8.3): Stützpunkte Jahr -> Farbe, Helligkeit
    struct YearColour
    {
        int year;
        float rgb[3];
        float strength;
    };
    int g_colourByYear = 1;
    // [World] TrackDetail (B19, doc/BUGS.md §16): 1 = Strecke immer in der feinsten Detailstufe,
    // 2 = zusätzlich ohne Reichweiten-Grenze je Abschnitt
    int g_trackDetail = 1;
    // [World] TrackRange: Faktor auf die Reichweite je Abschnitt (nur TrackDetail = 1); als 1/Faktor² auf die Entfernung²
    float g_trackRange = 1.5f;
    float g_trackDistScale = 1.0f;
    // [World] TrackRangeFollowsView (3C.4 F2, doc/BUGS.md §2.1): Reichweite je Abschnitt mit der Sichtweite D der
    // gerade gezeichneten Ansicht mitziehen, Faktor f = max(Basis, D / 600); Basis = TrackRange (TrackDetail = 1)
    // bzw. 1 (TrackDetail = 0). Die Reichweiten in den Daten sind auf D <= 600 m (Original) bemessen.
    int g_trackFollowView = 1;
    // [World] TrackDiag (B21, doc/BUGS.md §18): 1 = vom Spiel verworfene Strecken-Objekte auf Taste protokollieren,
    // 2 = zusätzlich zeichnen (wie deckende Objekte)
    int g_trackDiag = 0;
    int g_trackDiagKey = 'G';
    // [World] ClipDiag (B21): Dreieck-Clipper von EAGL (0x54C030/0x5498B0) gegenprüfen; verworfene sichtbare Dreiecke ins Log
    int g_clipDiag = 0;
    bool g_guardBand = true; // [World] GuardBand (B15): Verwerfen erst am Guard-Band
    float g_cullRadiusScale = 2.0f; // [World] CullRadiusScale (B15): Kugeltest der Objektauswahl mit größerem Radius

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
    std::vector< YearColour > g_yearColours;

    // [Lights] Fernlicht (9.10, doc/LICHT.md §8.4): Taste gedrückt halten; L ist im Spiel der Lichtschalter.
    int g_highKey = 'K';
    int g_highFadeMs = 90;
    float g_highBeam = 0.0f;   // 0 = Abblendlicht, 1 = Fernlicht, weich überblendet
    double g_highTick = -1.0;  // AnimNowMs beim letzten Bild, < 0 = noch keins
    bool g_highLogged = false;
    bool g_highDown = false;   // Taste gerade gedrückt (ohne Überblenden)
    // Lichthupe öffnet Klappscheinwerfer (9.10e), ohne den Lichtschalter zu ändern
    int g_flashPopUps = 1;
    int g_signalsInSync = 1; // 11.5f: Blinker hinten (6/7) im Takt der vorderen statt gegenphasig
    int g_thirdBrakeOnly = 1; // 11.5i: mittiges 3. Bremslicht nur beim Bremsen, nicht als Rücklicht bei Licht an
    float g_highGlow = 1.6f;      // 9.10f: Glow der Scheinwerfer am Spielerauto bei Fernlicht × diesen Faktor
    float g_lampBoost = 1.0f;     // Faktor für die gerade geprüfte Leuchte (LampTest → Glow 0x43CDD0)
    // 9.11e: kleinste Größe des Scheinwerfer-Glows auf dem Bild (Pixel bei 1440 Zeilen, 0 = wie das Spiel)
    float g_glowMinSize = 2.0f;
    bool g_lampHeadGlow = false;  // die gerade geprüfte Leuchte ist ein Scheinwerfer (LampTest → Glow 0x43CDD0)
    float g_glowSize = 1.0f;      // Größenfaktor des laufenden Glows (0x43D26D, gilt auch für 0x43D284)
    int g_glowMinLogged = 0;
    bool g_highBroken = false; // 11.5i: beide Scheinwerfer des Spielerautos kaputt, kein Fernlicht
    int g_gaugesFollowLights = 1; // HUD-Instrumente folgen dem Lichtschalter (11.3)
    unsigned char * g_flashCar = nullptr; // Auto, dessen Klappen LFSP gerade für die Lichthupe geöffnet hat
    // [Camera] Cinematic (11.1) und Action (11.2), doc/KAMERA.md
    int g_cineInCycle = 1;     // Cinematic als fünfte Ansicht der Kamerataste des Spiels (C)
    int g_cineKey = 0;         // eigene Taste zum Umschalten, 0 = keine
    int g_cineEngine = 1;      // Motor in Cinematic laut wie in der Wiederholung
    float g_tvSoundDist = 3.0f; // Streckenkameras: Hörer genau so weit vom Auto (m), gleicher Pegel; 0 = Original
    int g_sprayColour = -1;    // B29: RGB der Wasser-Gischt (WTSP), -1 = Original
    int g_action = 1;          // Verfolgerkameras reagieren auf die Fahrt
    int g_actionKey = 0;       // Taste: Action an/aus, 0 = keine
    unsigned g_actionCams = (1u << 2) | (1u << 3) | (1u << 4); // Kameratypen mit Action-Verhalten (TailCam0..2)
    float g_actSide = 1.0f;    // Seitversatz in Kurven, Meter bei voller Querbeschleunigung
    float g_actLook = 7.0f;    // Blick in die Kurve, Grad bei voller Querbeschleunigung
    float g_actHeight = 0.25f; // Kamera höher als im Spiel, Meter
    float g_actBrake = 0.8f;   // Heranrücken beim Bremsen, Meter bei voller Verzögerung
    float g_actBounce = 1.5f;  // Mitschwingen bei Sprüngen, Anteil (0 = aus)
    float g_actFov = 0.25f;    // FOV-Zuwachs bei hoher Geschwindigkeit (Anteil)
    float g_actShake = 1.0f;   // Wackeln auf unebenem Grund, Anteil (0 = aus)
    float g_actRoll = 2.5f;    // Rollen zur Kurveninnenseite, Grad bei voller Querbeschleunigung
    float g_actOvershoot = 0.5f; // Schwung beim Einlenken und Nachschwingen (0 = ohne, 2 = stark)
    float g_actBuildUp = 1.2f; // Sekunden, bis der Kurven-Effekt beim Lenken aufgebaut ist
    float g_actSpeedBoost = 0.35f; // Kurven-Effekte bei hohem Tempo stärker (Anteil)
    float g_cockpitFov = 88.0f; // Innenansichten: FOV in Grad (Spiel: 75), 0 = unverändert
    float g_replayMinFov = 30.0f; // Außenansichten/Wiederholung: Mindest-FOV in Grad, 0 = aus
    DWORD g_fovLogTick = 0;
    float g_engineRoofBoost = 0.6f;    // Innenansicht: Motor lauter bei offenem Verdeck (Anteil)
    float g_engineWindowBoost = 0.25f; // Innenansicht: Motor lauter bei offenen Fenstern (Anteil)
    float g_actImpact = 1.0f;  // Stoß-Wackeln bei Aufprall und Landung, Anteil (0 = aus)
    int g_actWallCheck = 1;    // Action-Versatz noch einmal gegen die Streckenwände prüfen (wie Game_CamView)
    bool g_cineKeyDown = false;
    bool g_actionKeyDown = false;
    // Freecam zum Testen: Kamera frei bewegen (Numpad), Blick mit der Maus
    int g_freeKey = VK_F9;     // Taste: Freecam an/aus, 0 = keine
    float g_freeSpeed = 15.0f; // m/s, mit Umschalt × g_freeFast, mit Strg × 0,2
    float g_freeFast = 10.0f;  // Faktor mit Umschalt
    float g_freeFov = 75.0f;   // FOV in Grad
    float g_freeMouse = 0.15f; // Grad je Mauspixel
    bool g_freeKeyDown = false;
    // Menükamera: rechte Maustaste halten = Kamera im 3D-Raum des Menüs frei bewegen
    int g_menuCam = 1;            // 1 = an
    float g_menuCamSpeed = 2.0f;  // m/s mit dem Numpad wie die Freecam, mit Umschalt × 4, mit Strg × 0,2
    float g_menuCamMouse = 0.2f;  // Grad je Mauspixel (negativ = Blick links/rechts umgekehrt)
    int g_menuCamStopSpin = 1;    // 1 = Drehscheibe (Auto, Licht, Händler-Bühne) hält an, solange die Kamera frei ist
    int g_menuCamKeep = 0;        // 1 = Kamera bleibt beim Menüwechsel im selben 3D-Raum stehen
    unsigned g_windowToggles = 0;
    unsigned g_roofToggles = 0;
    bool g_windowKeyDown = false;
    bool g_roofKeyDown = false;

    // Verkehr (Phase 12): Messung von Anzahl und Modellwahl
    int g_trafficMeasure = 1; // 1 = Rennaufbau, Modell-Lookup und Simulationsautos ins Log
    int g_trafficRandom = 1;  // 1 = Verkehrsmodelle zufällig aus dem Pool statt fest aus der Strecke (i % 7)
    std::vector<std::string> g_trafficPoolNames; // leer = alle Verkehrsmodelle des Spiels
    std::vector<std::string> g_trafficTrackOnly;  // nur auf Strecken, die das Modell selbst eintragen (Schneepflug EAS4)
    int g_trafficCount[4] = { 0, 2, 5, 12 };      // Verkehrsautos je Menüstufe Kein/Leicht/Mittel/Schwer (Spiel: 0/2/5/7)
    int g_trafficPorsches = 2;                    // Anteil Porsches im Verkehr in Prozent (0 = nur Verkehrsmodelle)
    int g_trafficOvertake = 0;                    // 1 = Verkehr überholt über die Gegenfahrbahn (Spiel), 0 = nie
    int g_trafficFollowGap = 6;                   // Mindestlücke zum Vordermann in m, Stoßstange zu Stoßstange (0 = Spiel)
    int g_trafficFollowTime = 10;                 // zusätzliche Zeitlücke in 1/10 s (10 = 1 s × eigenes Tempo)
    // Lacke des Verkehrs (12.8): Farbe 0xRRGGBB mit Gewicht; leer = Zufallsfarbe des Spiels
    std::vector<std::pair<std::uint32_t, int>> g_trafficColours;
    int g_trafficColourRandom = 10;               // Anteil in Prozent, der die Zufallsfarbe des Spiels behält
    int g_trafficActive = 6;                      // höchstens gleichzeitig fahrende Verkehrsautos (Spiel: 5)

    // Mehr als 9 Autos (12.4, VERKEHR.md §6.6): Tabellen pro Auto liegen dann in eigenem Speicher.
    constexpr int kGameCars = 9;
    constexpr int kMaxCarsLimit = 16;                       // Obergrenze für [Cars] MaxCars
    int g_maxCars = kGameCars;                              // [Cars] MaxCars; 9 = Spiel unverändert
    std::uint8_t * g_carLimitNew[kCarLimitRegionCount] = {}; // neuer Ort je Bereich (nullptr = nicht verlegt)

    // Alte Spieladresse -> aktuelle Adresse (verlegt oder unverändert). Für alle festen Adressen in LFSP,
    // die in einem verlegten Bereich liegen (Liste aller Autos 0x5E8B34, Beschreibungen ab 0x65808C).
    std::uintptr_t CarAddr(std::uintptr_t addr)
    {
        for (std::uint32_t r = 0; r < kCarLimitRegionCount; ++r)
        {
            if (g_carLimitNew[r] && addr >= kCarLimitRegionStart[r] && addr < kCarLimitRegionEnd[r])
            {
                return reinterpret_cast<std::uintptr_t>(g_carLimitNew[r]) + (addr - kCarLimitRegionStart[r]);
            }
        }
        return addr;
    }

    // Auto Nr. i aus der Liste aller Autos (0x5E8B34, Zähler 0x5E8B58), nullptr außerhalb
    unsigned char * CarAt(std::uint32_t i)
    {
        if (i >= static_cast<std::uint32_t>(g_maxCars))
        {
            return nullptr;
        }
        return reinterpret_cast<unsigned char **>(CarAddr(kCarList))[i];
    }

    FILE * g_log = nullptr;
    SRWLOCK g_logLock = SRWLOCK_INIT; // Log kommt auch aus SimTrace, StateLog und Coverage (eigene Threads)

    // Eine Zeile wird erst ganz zusammengesetzt und dann unter der Sperre mit einem Aufruf geschrieben, damit sich
    // Zeilen verschiedener Threads nicht mischen.
    void Log(const char * fmt, ...)
    {
        if (!g_log)
        {
            return;
        }
        char stack[1024];
        int head = std::snprintf(stack, sizeof(stack), "[%10lu] ", GetTickCount());
        head = head < 0 ? 0 : head;
        va_list args;
        va_start(args, fmt);
        va_list copy;
        va_copy(copy, args);
        const int body = std::vsnprintf(stack + head, sizeof(stack) - static_cast<std::size_t>(head), fmt, args);
        va_end(args);
        std::vector< char > big;
        const char * text = stack;
        std::size_t length = static_cast<std::size_t>(head);
        if (body > 0 && static_cast<std::size_t>(head + body) + 2 > sizeof(stack))
        {
            big.resize(static_cast<std::size_t>(head + body) + 2);
            std::memcpy(big.data(), stack, static_cast<std::size_t>(head));
            std::vsnprintf(big.data() + head, big.size() - static_cast<std::size_t>(head), fmt, copy);
            text = big.data();
            length += static_cast<std::size_t>(body);
            big[length] = '\n';
        }
        else
        {
            length += body > 0 ? static_cast<std::size_t>(body) : 0;
            stack[length] = '\n';
        }
        va_end(copy);
        AcquireSRWLockExclusive(&g_logLock);
        std::fwrite(text, 1, length + 1, g_log);
        std::fflush(g_log);
        ReleaseSRWLockExclusive(&g_logLock);
    }

    template <typename T>
    T & At(void * base, std::size_t offset)
    {
        return *reinterpret_cast<T *>(static_cast<unsigned char *>(base) + offset);
    }

    bool InFrontend()
    {
        return *reinterpret_cast<int *>(kFeGlobal) != 0;
    }

    // Uhr der LFSP-Animationen (Verdeck, Scheiben, Fernlicht) in ms. GetTickCount (und kGameTime, das nur
    // GetTickCount aufruft) springt in 15,6-ms-Stufen, bei 240 fps also nur etwa jedes 4. Bild. Diese Uhr nimmt
    // QueryPerformanceCounter und steht im Rennen still, sobald Sim_gStepCount (64 Hz) nicht weiterzählt
    // (Pausenmenü; Wiederholungen zählen weiter, weather.cpp). Im Menü läuft sie immer.
    double AnimNowMs()
    {
        static LARGE_INTEGER freq = {};
        static LARGE_INTEGER last = {};
        static double clock = 0.0;
        static double real = 0.0;
        static double stepAt = 0.0; // real, als Sim_gStepCount zuletzt weiterzählte
        static int step = 0;
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (freq.QuadPart == 0)
        {
            QueryPerformanceFrequency(&freq);
            last = now;
        }
        const double dt = static_cast<double>(now.QuadPart - last.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        last = now;
        real += dt;
        if (InFrontend())
        {
            clock += dt;
            return clock;
        }
        const int cur = *reinterpret_cast<const int *>(kSimStepCount);
        if (cur != step)
        {
            step = cur;
            stepAt = real;
        }
        if (real - stepAt < 50.0) // drei Spieltakte Spielraum
        {
            clock += std::fmin(dt, 100.0);
        }
        return clock;
    }

    // "964.tpg", ".\\gamedata\\carmodel\\964" -> "964"
    std::string CarKey(const char * name)
    {
        std::string s = name ? name : "";
        const auto slash = s.find_last_of("\\/");
        if (slash != std::string::npos)
        {
            s.erase(0, slash + 1);
        }
        const auto dot = s.find('.');
        if (dot != std::string::npos)
        {
            s.erase(dot);
        }
        for (auto & c : s)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    }

    // Tastennamen wie in lfsp_keys.h (auch für dx11z DistanceKey): F, 7, F5, 0x46, INSERT, PAGEUP, NUMPAD4 ...
    int ParseKey(const char * text)
    {
        return LfspParseKey(text);
    }

    // Taste aus der INI. Fehlt der Schlüssel: Vorgabe. Leer: keine Taste (0, Funktion ohne Taste). Unbekannter
    // Name: Vorgabe mit Meldung.
    int ReadKey(const char * ini, const char * name, const char * fallback, const char * section = "General")
    {
        fallback = LfspDefaultText(section, name, fallback);
        if (!lfsp_ini::Has(section, name, ini))
        {
            lfsp_ini::Missing(section, name, fallback);
            return ParseKey(fallback);
        }
        char text[64] = {};
        GetPrivateProfileStringA(section, name, "", text, sizeof(text), ini);
        bool empty = true;
        for (const char * c = text; *c; ++c)
        {
            empty = empty && std::isspace(static_cast<unsigned char>(*c));
        }
        if (empty)
        {
            return 0;
        }
        const int vk = ParseKey(text);
        if (vk == 0)
        {
            Log("INI: [%s] %s '%s' unbekannt, nehme '%s'", section, name, text, fallback);
            return ParseKey(fallback);
        }
        return vk;
    }

    // Kommagetrennte Namensliste aus der INI (Leerzeichen am Rand werden entfernt)
    std::vector<std::string> ReadNameList(const char * ini, const char * section, const char * key, const char * fallback)
    {
        char list[512] = {};
        IniString(section, key, fallback, list, sizeof(list), ini);
        std::vector<std::string> names;
        std::string cur;
        for (const char * c = list;; ++c)
        {
            if (*c == ',' || *c == 0)
            {
                while (!cur.empty() && std::isspace(static_cast<unsigned char>(cur.back())))
                {
                    cur.pop_back();
                }
                if (!cur.empty())
                {
                    names.push_back(cur);
                }
                cur.clear();
                if (*c == 0)
                {
                    break;
                }
            }
            else if (!cur.empty() || !std::isspace(static_cast<unsigned char>(*c)))
            {
                cur += *c;
            }
        }
        return names;
    }

    // Auspuffrauch bei Motorschaden ([Damage], InstallExhaustSmoke)
    int g_exhaustSmoke = 1;
    // [SimTrace]: Zugriffe auf carSpecs-Felder per Hardware-Haltepunkt (StartSimTrace)
    int g_simTrace = 0;
    int g_simTraceFields[4] = {};
    int g_simTraceFieldCount = 0;
    int g_simTraceCar = 0;       // 0 = Spielerauto, n = Platz n in der Liste der Rennautos
    int g_simTraceDumpSec = 10;
    // [Debug] ForceCops: Polizei in jedem Rennen (Test der .cop-Dateien, InstallForceCops)
    int g_forceCops = 0;
    // [Debug] StateLog: Menü- und Modusvariablen bei jeder Änderung ins Log (StartStateLog)
    int g_stateLog = 0;
    float g_exhaustStart = 45.0f, g_exhaustFull = 200.0f, g_exhaustMin = 0.25f, g_exhaustMax = 1.8f;
    float g_exhaustBack = 0.9f, g_exhaustSide = 0.62f, g_exhaustHeight = -0.05f;
    // Abgasdampf ohne Schaden: im Stand (Leerlauf), bei Regen und bei Schnee (kalte Luft)
    float g_exhaustIdle = 0.12f, g_exhaustRain = 0.1f, g_exhaustSnow = 0.25f;
    // Aussehen des Auspuffrauchs: Rohre, Strahl nach hinten, Steigen, Lebensdauer, Größe
    int g_exhaustPipes = 2;
    float g_exhaustSpeed = 1.0f, g_exhaustRise = 0.3f, g_exhaustLifetime = 1.5f;
    float g_exhaustStartSize = 0.08f, g_exhaustEndSize = 0.3f;

    void CheckConfig(const char * ini);

    // reload = true: [General] ReloadKey. MaxCars und SimTrace bleiben dann (Speicher und Faden vom Start).
    void LoadConfig(const std::string & iniPath, bool reload = false)
    {
        const char * ini = iniPath.c_str();
        const int keepMaxCars = g_maxCars;
        // Diagnose-Schalter stehen in [Debug]; Dateien vor v9u haben sie noch in [General]/[World]/[Traffic]
        g_measure = lfsp_ini::IntMoved("Debug", "Measure", "General", "Measure", 0, ini);
        g_applyTo = IniInt("General", "ApplyTo", 0, ini);
        g_roofTimeMs = IniInt("General", "RoofTime", 2200, ini);
        char file[MAX_PATH] = {};
        IniString("General", "RoofSoundOpen", g_roofOpenSound.c_str(), file, sizeof(file), ini);
        g_roofOpenSound = file;
        IniString("General", "RoofSoundClose", g_roofCloseSound.c_str(), file, sizeof(file), ini);
        g_roofCloseSound = file;
        IniString("General", "WindowSound", g_windowSound.c_str(), file, sizeof(file), ini);
        g_windowSound = file;
        g_roofVolume = std::clamp(static_cast<int>(IniInt("General", "RoofVolume", 40, ini)), 0, 100);
        g_windowVolume = std::clamp(static_cast<int>(IniInt("General", "WindowVolume", 50, ini)), 0, 100);
        g_soundFollowGame = IniInt("General", "SoundFollowGame", 1, ini) != 0;
        {
            char text[32] = {};
            IniString("General", "SoundDistance", "4", text, sizeof(text), ini);
            g_soundDistance = std::clamp(static_cast<float>(std::atof(text)), 0.0f, 100.0f);
        }
        g_oppRoofs = std::clamp(static_cast<int>(IniInt("General", "OpponentRoofs", 1, ini)), 0, 2);
        g_oppRoofsOpen = std::clamp(static_cast<int>(IniInt("General", "OpponentRoofsOpen", 80, ini)), 0, 100);
        g_reloadKey = ReadKey(ini, "ReloadKey", "END");
        g_roofInMenu = IniInt("General", "RoofKeyInMenu", 0, ini);
        if (g_roofTimeMs < 1)
        {
            g_roofTimeMs = 1;
        }
        g_windowKey = ReadKey(ini, "WindowKey", "F");
        g_roofKey = ReadKey(ini, "RoofKey", "V");
        g_windowAnimate = IniInt("General", "WindowAnimate", 1, ini);
        g_windowAxis = IniInt("General", "WindowAxis", 1, ini);
        // GetPrivateProfileIntA liefert UINT: -1 kommt als 0xFFFFFFFF an (v4b fuhr deshalb nach oben)
        g_windowDownSign = static_cast<int>(IniInt("General", "WindowDownSign", -1, ini)) < 0 ? -1 : 1;
        g_windowTimeMs = IniInt("General", "WindowTime", 1200, ini);
        g_windowSideAxis = IniInt("General", "WindowSideAxis", 0, ini);
        char tilt[32] = {};
        IniString("General", "WindowTilt", "1.0", tilt, sizeof(tilt), ini);
        g_windowTilt = static_cast<float>(std::atof(tilt));
        char sink[32] = {};
        IniString("General", "WindowSink", "0.33", sink, sizeof(sink), ini);
        g_windowSink = static_cast<float>(std::atof(sink));
        if (g_windowSink < 0.0f)
        {
            g_windowSink = 0.0f;
        }
        char forward[32] = {};
        IniString("General", "WindowForward", "0.15", forward, sizeof(forward), ini);
        g_windowForward = static_cast<float>(std::atof(forward));
        // UINT-Rückgabe: -1 kommt als 0xFFFFFFFF an
        g_windowForwardSign =
            static_cast<int>(IniInt("General", "WindowForwardSign", -1, ini)) < 0 ? -1 : 1;
        if (g_windowSideAxis < 0 || g_windowSideAxis > 2)
        {
            g_windowSideAxis = 0;
        }
        char depth[32] = {};
        IniString("General", "WindowDepth", "1.05", depth, sizeof(depth), ini);
        g_windowDepth = static_cast<float>(std::atof(depth));
        if (g_windowAxis < 0 || g_windowAxis > 2)
        {
            g_windowAxis = 1;
        }
        if (g_windowTimeMs < 1)
        {
            g_windowTimeMs = 1;
        }

        g_trackDetail = IniInt("World", "TrackDetail", 1, ini);
        char range[32] = {};
        IniString("World", "TrackRange", "1.6", range, sizeof(range), ini);
        g_trackRange = std::clamp(static_cast<float>(std::atof(range)), 1.0f, 8.0f);
        g_trackDistScale = 1.0f / (g_trackRange * g_trackRange);
        g_trackFollowView = IniInt("World", "TrackRangeFollowsView", 1, ini) != 0 ? 1 : 0;
        g_trackDiag =lfsp_ini::IntMoved("Debug", "TrackDiag", "World", "TrackDiag", 0, ini);
        {
            const char * sec = lfsp_ini::Has("Debug", "TrackDiagKey", ini) || !lfsp_ini::Has("World", "TrackDiagKey", ini)
                                   ? "Debug" : "World";
            g_trackDiagKey = ReadKey(ini, "TrackDiagKey", "G", sec);
        }
        g_smokeInfoKey = ReadKey(ini, "SmokeInfoKey", "", "Debug");
        g_clipDiag = lfsp_ini::IntMoved("Debug", "ClipDiag", "World", "ClipDiag", 0, ini);
        g_guardBand = IniInt("World", "GuardBand", 0, ini) != 0;
        {
            char scale[32] = {};
            IniString("World", "CullRadiusScale", "2.0", scale, sizeof(scale), ini);
            g_cullRadiusScale = std::min(std::max(static_cast<float>(std::atof(scale)), 1.0f), 8.0f);
            // Der größere Radius ist nur für die Wasserspiegelung da (Teile neben dem Bild); ohne sie kostet er nur
            if (g_cullRadiusScale > 1.0f && GetPrivateProfileIntA("Water", "Reflections", LfspDefaultInt("Water", "Reflections", 1), ini) == 0)
            {
                Log("Strecke: CullRadiusScale %.2f ohne Wirkung ([Water] Reflections = 0), bleibt 1", g_cullRadiusScale);
                g_cullRadiusScale = 1.0f;
            }
        }
        {
            char margin[32] = {};
            IniString("World", "ClipMargin", "1", margin, sizeof(margin), ini);
            g_clipMargin = std::min(std::max(static_cast<float>(std::atof(margin)), 0.0f), 2.0f);
        }
        Log("Strecke: TrackDetail %d, TrackRange %.2f, TrackRangeFollowsView %d, TrackDiag %d (Taste 0x%02X), ClipDiag %d",
            g_trackDetail, g_trackRange, g_trackFollowView, g_trackDiag, g_trackDiagKey, g_clipDiag);

        auto readFloat = [ini](const char * name, const char * fallback, float lo, float hi) {
            char text[32] = {};
            IniString("Camera", name, fallback, text, sizeof(text), ini);
            return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
        };
        g_cineInCycle = IniInt("Camera", "CinematicInCycle", 1, ini);
        g_cineKey = ReadKey(ini, "CinematicKey", "", "Camera");
        g_cineEngine = IniInt("Camera", "CinematicEngineSound", 1, ini);
        g_tvSoundDist = readFloat("TvSoundDistance", "3", 0.0f, 100.0f);
        {
            char text[32] = {};
            IniString("Weather", "SprayColour", "B4BCC4", text, sizeof(text), ini);
            char * end = nullptr;
            const unsigned long rgb = std::strtoul(text, &end, 16);
            g_sprayColour = text[0] && end && *end == 0 ? static_cast<int>(rgb & 0xFFFFFF) : -1;
        }
        g_action = IniInt("Camera", "Action", 1, ini);
        g_actionKey = ReadKey(ini, "ActionKey", "J", "Camera");
        char cams[128] = {};
        IniString("Camera", "ActionCams", "2, 3, 4", cams, sizeof(cams), ini);
        g_actionCams = 0;
        for (const char * p = cams; *p;)
        {
            char * end = nullptr;
            const long type = std::strtol(p, &end, 10);
            if (end == p)
            {
                ++p;
                continue;
            }
            if (type >= 0 && type < 32)
            {
                g_actionCams |= 1u << type;
            }
            p = end;
        }
        g_actSide = readFloat("ActionSide", "1.0", 0.0f, 3.0f);
        g_actLook = readFloat("ActionLook", "7.0", 0.0f, 15.0f);
        g_actHeight = readFloat("ActionHeight", "0.25", -0.5f, 1.5f);
        g_actBrake = readFloat("ActionBrake", "0.8", 0.0f, 3.0f);
        g_actBounce = readFloat("ActionBounce", "1.5", 0.0f, 3.0f);
        g_actFov = readFloat("ActionFov", "0.25", 0.0f, 0.5f);
        g_actShake = readFloat("ActionShake", "1.0", 0.0f, 3.0f);
        g_actRoll = readFloat("ActionRoll", "2.5", -10.0f, 10.0f);
        g_actOvershoot = readFloat("ActionOvershoot", "0.5", 0.0f, 2.0f);
        g_actBuildUp = readFloat("ActionBuildUp", "1.2", 0.05f, 5.0f);
        g_actSpeedBoost = readFloat("ActionSpeedBoost", "0.35", 0.0f, 2.0f);
        g_cockpitFov = readFloat("CockpitFov", "88", 0.0f, 150.0f);
        if (g_cockpitFov > 0.0f && g_cockpitFov < 40.0f)
        {
            g_cockpitFov = 40.0f;
        }
        g_replayMinFov = readFloat("ReplayMinFov", "30", 0.0f, 90.0f);
        g_engineRoofBoost = readFloat("EngineRoofBoost", "0.6", 0.0f, 2.0f);
        g_engineWindowBoost = readFloat("EngineWindowBoost", "0.25", 0.0f, 2.0f);
        Log("Kamera: EngineRoofBoost %.2f, EngineWindowBoost %.2f", g_engineRoofBoost, g_engineWindowBoost);
        Log("Kamera: SpeedBoost %.2f, CockpitFov %.0f, ReplayMinFov %.0f", g_actSpeedBoost, g_cockpitFov, g_replayMinFov);
        g_actImpact = readFloat("ActionImpact", "1.0", 0.0f, 3.0f);
        g_actWallCheck = IniInt("Camera", "ActionWallCheck", 1, ini);
        Log("Kamera: Roll %.1f, Overshoot %.2f, BuildUp %.2f, Impact %.2f, WallCheck %d", g_actRoll, g_actOvershoot,
            g_actBuildUp, g_actImpact, g_actWallCheck);
        Log("Kamera: CinematicInCycle %d, CinematicKey 0x%02X, Action %d, ActionKey 0x%02X, ActionCams 0x%X, "
            "Side %.2f Look %.1f Height %.2f Brake %.2f Bounce %.2f Fov %.2f Shake %.2f",
            g_cineInCycle, g_cineKey, g_action, g_actionKey, g_actionCams, g_actSide, g_actLook, g_actHeight, g_actBrake,
            g_actBounce, g_actFov, g_actShake);

        g_freeKey = ReadKey(ini, "FreeCamKey", "F9", "Camera");
        g_freeSpeed = readFloat("FreeCamSpeed", "15", 0.5f, 500.0f);
        g_freeFast = readFloat("FreeCamFast", "10", 1.0f, 100.0f);
        g_freeFov = readFloat("FreeCamFov", "75", 10.0f, 150.0f);
        g_freeMouse = readFloat("FreeCamMouse", "0.15", 0.01f, 2.0f);
        Log("Kamera: FreeCamKey 0x%02X, Speed %.1f, Fov %.0f, Mouse %.2f", g_freeKey, g_freeSpeed, g_freeFov,
            g_freeMouse);
        g_menuCam = IniInt("Camera", "MenuCam", 1, ini);
        g_menuCamSpeed = readFloat("MenuCamSpeed", "2", 0.1f, 100.0f);
        g_menuCamMouse = readFloat("MenuCamMouse", "0.2", -2.0f, 2.0f);
        g_menuCamStopSpin = IniInt("Camera", "MenuCamStopSpin", 1, ini);
        g_menuCamKeep = IniInt("Camera", "MenuCamKeep", 0, ini);
        Log("Kamera: MenuCam %d, Speed %.1f, Mouse %.2f, StopSpin %d, Keep %d", g_menuCam, g_menuCamSpeed,
            g_menuCamMouse, g_menuCamStopSpin, g_menuCamKeep);

        g_highKey = ReadKey(ini, "HeadlightsHighKey", "K", "Lights");
        g_highFadeMs = IniInt("Lights", "HeadlightsHighFade", 90, ini);
        g_flashPopUps = IniInt("Lights", "HeadlightsFlashPopUps", 1, ini);
        g_signalsInSync = IniInt("Lights", "SignalsInSync", 1, ini);
        g_thirdBrakeOnly = IniInt("Lights", "ThirdBrakeLightBrakingOnly", 1, ini);
        {
            char glow[32] = {};
            IniString("Lights", "HeadlightsHighGlow", "1.6", glow, sizeof(glow), ini);
            g_highGlow = std::fmin(4.0f, std::fmax(1.0f, static_cast<float>(std::atof(glow))));
        }
        {
            char size[32] = {};
            IniString("Lights", "LampGlowMinSize", "2", size, sizeof(size), ini);
            g_glowMinSize = std::fmin(8.0f, std::fmax(0.0f, static_cast<float>(std::atof(size))));
            Log("Licht: Scheinwerfer-Glow mindestens %.1f px (bei 1440 Zeilen)%s", g_glowMinSize,
                g_glowMinSize > 0.0f ? "" : ", aus (wie das Spiel)");
        }
        g_gaugesFollowLights = IniInt("Lights", "InstrumentsFollowLights", 1, ini);
        Log("Licht: Fernlicht-Taste 0x%02X, Ueberblenden %d ms", g_highKey, g_highFadeMs);
        g_colourByYear = IniInt("Lights", "HeadlightsColourByYear", 1, ini);
        g_yearColours.clear();
        for (int i = 1; i <= 16; ++i)
        {
            char key[16] = {};
            char value[64] = {};
            std::snprintf(key, sizeof(key), "Year%d", i);
            // Year1..Year4 mit eingebautem Wert (lfsp_defaults.h), weitere Stützpunkte nur, wenn sie in der Datei stehen
            if (i <= 4)
            {
                IniString("Lights", key, "", value, sizeof(value), ini);
            }
            else
            {
                GetPrivateProfileStringA("Lights", key, "", value, sizeof(value), ini);
            }
            YearColour stop = {};
            unsigned rgb = 0;
            if (std::sscanf(value, " %d , %x , %f", &stop.year, &rgb, &stop.strength) != 3)
            {
                continue;
            }
            stop.rgb[0] = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
            stop.rgb[1] = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
            stop.rgb[2] = static_cast<float>(rgb & 0xFF) / 255.0f;
            stop.strength = std::fmax(0.0f, std::fmin(stop.strength, 4.0f));
            auto at = g_yearColours.begin();
            while (at != g_yearColours.end() && at->year < stop.year)
            {
                ++at;
            }
            g_yearColours.insert(at, stop);
            Log("Licht: Stuetzpunkt %d = %06X, Helligkeit %.2f", stop.year, rgb, stop.strength);
        }
        Log("Licht: HeadlightsColourByYear=%d, %u Stuetzpunkte", g_colourByYear,
            static_cast<unsigned>(g_yearColours.size()));

        // Fenster-Tabelle fest eingebaut (windows_table.h); [Windows] in der INI ersetzt oder ergänzt Einträge
        g_openValues.clear();
        for (const auto & e : kWindowTable)
        {
            g_openValues[e.key] = WindowValues{ e.outer, e.inner };
        }
        static char section[32768];
        const DWORD len = GetPrivateProfileSectionA("Windows", section, sizeof(section), ini);
        for (const char * p = section; p < section + len && *p; p += std::strlen(p) + 1)
        {
            const char * eq = std::strchr(p, '=');
            if (!eq || *p == ';')
            {
                continue;
            }
            WindowValues v;
            if (std::sscanf(eq + 1, " %d , %d", &v.outer, &v.inner) != 2)
            {
                continue;
            }
            std::string k(p, eq);
            while (!k.empty() && std::isspace(static_cast<unsigned char>(k.back())))
            {
                k.pop_back();
            }
            for (auto & c : k)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            g_openValues[k] = v;
        }
        g_trafficMeasure = lfsp_ini::IntMoved("Debug", "TrafficMeasure", "Traffic", "Measure", 0, ini);
        g_trafficRandom = IniInt("Traffic", "RandomModels", 1, ini);
        g_trafficPoolNames = ReadNameList(ini, "Traffic", "Models", "");
        g_trafficTrackOnly = ReadNameList(ini, "Traffic", "TrackOnly", "EAS4");
        g_maxCars = static_cast<int>(IniInt("Cars", "MaxCars", 15, ini));
        g_maxCars = std::clamp(g_maxCars, kGameCars, kMaxCarsLimit);
        if (reload)
        {
            g_maxCars = keepMaxCars; // Tabellen sind beim Start verlegt worden
        }
        Log("Autos: MaxCars %d%s", g_maxCars, reload ? " (unveraendert bis zum Neustart)" : "");
        g_trafficCount[1] = IniInt("Traffic", "Light", 2, ini);
        g_trafficCount[2] = IniInt("Traffic", "Medium", 5, ini);
        g_trafficCount[3] = IniInt("Traffic", "Heavy", 12, ini);
        for (int i = 1; i < 4; ++i)
        {
            // Obergrenze MaxCars - 1 (Spieler); das Spiel kürzt ohnehin auf MaxCars Autos gesamt (VERKEHR.md §2)
            const int most = g_maxCars - 1;
            g_trafficCount[i] = g_trafficCount[i] < 0 ? 0 : (g_trafficCount[i] > most ? most : g_trafficCount[i]);
        }
        Log("Verkehr: Stufen Leicht %d, Mittel %d, Schwer %d", g_trafficCount[1], g_trafficCount[2], g_trafficCount[3]);
        g_trafficPorsches = IniInt("Traffic", "Porsches", 2, ini);
        g_trafficPorsches = g_trafficPorsches < 0 ? 0 : (g_trafficPorsches > 100 ? 100 : g_trafficPorsches);
        Log("Verkehr: Porsches %d %%", g_trafficPorsches);
        g_trafficOvertake = IniInt("Traffic", "Overtake", 0, ini) != 0;
        Log("Verkehr: Overtake %d", g_trafficOvertake);
        g_trafficFollowGap = IniInt("Traffic", "FollowGap", 6, ini);
        g_trafficFollowGap = g_trafficFollowGap <= 0 ? 0 : (g_trafficFollowGap < 2 ? 2 : (g_trafficFollowGap > 50 ? 50 : g_trafficFollowGap));
        g_trafficFollowTime = IniInt("Traffic", "FollowTime", 10, ini);
        g_trafficFollowTime = g_trafficFollowTime < 0 ? 0 : (g_trafficFollowTime > 40 ? 40 : g_trafficFollowTime);
        Log("Verkehr: FollowGap %d m Luecke + FollowTime %d/10 s (0 = Spiel)", g_trafficFollowGap, g_trafficFollowTime);
        // Colours = RRGGBB:Gewicht, ... (Vorgabe: Lacke, wie sie um 2000 auf der Straße häufig waren)
        g_trafficColours.clear();
        for (const auto & entry : ReadNameList(ini, "Traffic", "Colours", LfspDefaultText("Traffic", "Colours", "")))
        {
            unsigned colour = 0;
            int weight = 1;
            if (std::sscanf(entry.c_str(), "%x:%d", &colour, &weight) >= 1 && weight > 0)
            {
                // Obergrenze je Gewicht: die Summe (TrafficColourTotal) bleibt so sicher im int-Bereich
                g_trafficColours.emplace_back(colour & 0xFFFFFF, std::min(weight, 1000000));
            }
        }
        g_trafficColourRandom = IniInt("Traffic", "ColourRandom", 10, ini);
        g_trafficColourRandom = g_trafficColourRandom < 0 ? 0 : (g_trafficColourRandom > 100 ? 100 : g_trafficColourRandom);
        Log("Verkehr: %u Lacke (leer = Zufallsfarbe des Spiels), %d %% Zufallsfarbe",
            static_cast<unsigned>(g_trafficColours.size()), g_trafficColourRandom);
        g_trafficActive = IniInt("Traffic", "Active", 6, ini);
        g_trafficActive = g_trafficActive < 1 ? 1 : (g_trafficActive > g_maxCars - 1 ? g_maxCars - 1 : g_trafficActive);
        Log("Verkehr: gleichzeitig hoechstens %d", g_trafficActive);
        Log("Verkehr: Measure %d, RandomModels %d, Models %u Namen (leer = alle), TrackOnly %u Namen", g_trafficMeasure,
            g_trafficRandom, static_cast<unsigned>(g_trafficPoolNames.size()),
            static_cast<unsigned>(g_trafficTrackOnly.size()));
        g_simTrace = reload ? g_simTrace : static_cast<int>(IniInt("SimTrace", "Enabled", 0, ini));
        if (g_simTrace && !reload)
        {
            char list[128] = {};
            IniString("SimTrace", "Fields", "0x134,0x138,0x13C,0x144", list, sizeof(list), ini);
            for (const char * p = list; *p;)
            {
                char * end = nullptr;
                const long off = std::strtol(p, &end, 0);
                if (end == p)
                {
                    ++p;
                    continue;
                }
                p = end;
                if (off < 0 || off >= 0x1C4 || (off & 3) != 0)
                {
                    Log("SimTrace: Feld 0x%lX ungueltig (0..0x1C0, durch 4 teilbar), uebergangen", off);
                }
                else if (g_simTraceFieldCount == 4)
                {
                    Log("SimTrace: mehr als 4 Felder, 0x%lX uebergangen", off);
                }
                else
                {
                    g_simTraceFields[g_simTraceFieldCount++] = static_cast<int>(off);
                }
            }
            g_simTraceCar = IniInt("SimTrace", "Car", 0, ini);
            g_simTraceDumpSec = IniInt("SimTrace", "DumpSeconds", 10, ini);
            g_simTraceDumpSec = g_simTraceDumpSec < 1 ? 1 : g_simTraceDumpSec;
            Log("SimTrace: an, %d Felder, Car %d, DumpSeconds %d", g_simTraceFieldCount, g_simTraceCar,
                g_simTraceDumpSec);
            if (g_simTraceFieldCount == 0)
            {
                g_simTrace = 0;
            }
        }
        g_forceCops = IniInt("Debug", "ForceCops", 0, ini);
        g_stateLog = IniInt("Debug", "StateLog", 0, ini);
        g_exhaustSmoke = IniInt("Damage", "ExhaustSmoke", 1, ini);
        {
            auto readDamage = [ini](const char * name, const char * fallback, float lo, float hi) {
                char text[32] = {};
                IniString("Damage", name, fallback, text, sizeof(text), ini);
                return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
            };
            g_exhaustStart = readDamage("ExhaustSmokeStart", "45", 0.0f, 300.0f);
            g_exhaustFull = readDamage("ExhaustSmokeFull", "200", 0.0f, 300.0f);
            g_exhaustMin = readDamage("ExhaustSmokeMin", "0.25", 0.0f, 4.0f);
            g_exhaustMax = readDamage("ExhaustSmokeMax", "1.8", 0.0f, 4.0f);
            g_exhaustBack = readDamage("ExhaustBack", "0.9", -3.0f, 3.0f);
            g_exhaustSide = readDamage("ExhaustSide", "0.62", -1.5f, 1.5f);
            g_exhaustHeight = readDamage("ExhaustHeight", "-0.05", -1.0f, 1.0f);
            g_exhaustIdle = readDamage("ExhaustIdle", "0.12", 0.0f, 4.0f);
            g_exhaustRain = readDamage("ExhaustRain", "0.1", 0.0f, 4.0f);
            g_exhaustSnow = readDamage("ExhaustSnow", "0.25", 0.0f, 4.0f);
            g_exhaustPipes = static_cast<int>(readDamage("ExhaustPipes", "2", 1.0f, 2.0f) + 0.5f);
            g_exhaustSpeed = readDamage("ExhaustSpeed", "1.0", 0.0f, 10.0f);
            g_exhaustRise = readDamage("ExhaustRise", "0.3", 0.0f, 3.0f);
            g_exhaustLifetime = readDamage("ExhaustLifetime", "1.5", 0.2f, 8.0f);
            g_exhaustStartSize = readDamage("ExhaustStartSize", "0.08", 0.02f, 3.0f);
            g_exhaustEndSize = readDamage("ExhaustEndSize", "0.3", 0.02f, 5.0f);
        }
        Log("Schaden: Auspuffrauch %d ab %.0f, voll ab %.0f, Staerke %.2f..%.2f, Lage %.2f/%.2f/%.2f, Dampf Stand %.2f "
            "Regen %.2f Schnee %.2f, %d Rohr(e), %.1f m/s, Steigen %.2f m/s, %.1f s, Groesse %.2f..%.2f", g_exhaustSmoke, g_exhaustStart, g_exhaustFull, g_exhaustMin, g_exhaustMax,
            g_exhaustBack, g_exhaustSide, g_exhaustHeight, g_exhaustIdle, g_exhaustRain, g_exhaustSnow, g_exhaustPipes,
            g_exhaustSpeed, g_exhaustRise, g_exhaustLifetime, g_exhaustStartSize, g_exhaustEndSize);
        lfsp_smoke::Configure(ini, &Log, reload);
        Log("Konfig:Measure=%d WindowKey=0x%02X RoofKey=0x%02X RoofTime=%d ApplyTo=%d, %u Fenster-Eintraege",
            g_measure, g_windowKey, g_roofKey, g_roofTimeMs, g_applyTo,
            static_cast<unsigned>(g_openValues.size()));
        Log("Konfig: ReloadKey 0x%02X, OpponentRoofs %d (offen %d %%), SoundFollowGame %d, SoundDistance %.1f m",
            g_reloadKey, g_oppRoofs, g_oppRoofsOpen, g_soundFollowGame ? 1 : 0, g_soundDistance);
        CheckConfig(ini);
    }

    // Bericht beim Laden: doppelt belegte Tasten, Tasten des Spiels und Schalter, die einen anderen brauchen.
    // Liest nur, ändert nichts.
    void CheckConfig(const char * ini)
    {
        // Ohne Bericht lesen, eingebaute Werte aus lfsp_defaults.h
        auto f = [ini](const char * sec, const char * key) {
            char text[64] = {};
            GetPrivateProfileStringA(sec, key, LfspDefaultText(sec, key, "0"), text, sizeof(text), ini);
            return static_cast<float>(std::atof(text));
        };
        auto n = [ini](const char * sec, const char * key) {
            return static_cast<int>(GetPrivateProfileIntA(sec, key, LfspDefaultInt(sec, key, 0), ini));
        };
        int warnings = 0;
        auto warn = [&warnings](const char * text) {
            ++warnings;
            Log("INI-Hinweis: %s", text);
        };

        // Tasten
        struct KeyUse
        {
            const char * name;
            int vk;
        };
        int distanceKey = 0;
        {
            char text[64] = {};
            GetPrivateProfileStringA("World", "DistanceKey", LfspDefaultText("World", "DistanceKey", ""), text, sizeof(text), ini);
            distanceKey = ParseKey(text);
        }
        const KeyUse keys[] = {
            { "[General] WindowKey", g_windowKey },        { "[General] RoofKey", g_roofKey },
            { "[General] ReloadKey", g_reloadKey },        { "[Lights] HeadlightsHighKey", g_highKey },
            { "[Camera] CinematicKey", g_cineKey },        { "[Camera] ActionKey", g_actionKey },
            { "[Camera] FreeCamKey", g_freeKey },          { "[World] DistanceKey (dx11z)", distanceKey },
            { "[Debug] TrackDiagKey", g_trackDiag ? g_trackDiagKey : 0 },
            { "[Debug] SmokeInfoKey", g_smokeInfoKey },
        };
        // Standardbelegung des Spiels (SaveData/*.sav, doc/LICHT.md §9.10)
        const KeyUse game[] = {
            { "Licht", 'L' }, { "Warnblinker", 'T' }, { "Blinker links", 'W' }, { "Blinker rechts", 'E' }, { "Hupe", 'H' },
            { "Blick zurueck", 'B' }, { "Kamera", 'C' }, { "Zuruecksetzen", 'R' }, { "Pause", 'P' }, { "Hochschalten", 'A' },
            { "Runterschalten", 'Z' }, { "Blick links/rechts/vorn", 'Y' }, { "Blick", 'U' }, { "Blick", 'I' },
            { "Handbremse", VK_SPACE },
            // Rennen und Pause (doc/re/10-EINGABE.md §3.5, Tastenhilfe im Pausenmenü)
            { "HUD und Pausenmenue aus", VK_F1 }, { "Pausenkamera rechts", VK_F2 }, { "Pausenkamera stopp", VK_F3 },
            { "Pausenkamera links", VK_F4 }, { "HUD an/aus", VK_F5 }, { "Rueckspiegel", VK_F6 }, { "Karte", VK_F7 },
            { "HUD durchsichtig", VK_F8 }, { "Musik an/aus", VK_F9 }, { "Toneffekte an/aus", VK_F10 },
            { "Sichtweite", VK_F11 }, { "Himmel", VK_F12 }, { "HUD-Modus", VK_TAB },
        };
        char line[256];
        for (std::size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        {
            if (keys[i].vk == 0)
            {
                continue;
            }
            for (std::size_t j = i + 1; j < sizeof(keys) / sizeof(keys[0]); ++j)
            {
                if (keys[j].vk == keys[i].vk)
                {
                    std::snprintf(line, sizeof(line), "Taste 0x%02X ist doppelt belegt: %s und %s", keys[i].vk, keys[i].name,
                                  keys[j].name);
                    warn(line);
                }
            }
            for (const KeyUse & g : game)
            {
                if (g.vk == keys[i].vk)
                {
                    std::snprintf(line, sizeof(line), "%s = 0x%02X ist im Spiel (Standardbelegung) die Taste fuer %s",
                                  keys[i].name, keys[i].vk, g.name);
                    warn(line);
                }
            }
            if (g_freeKey && keys[i].vk >= VK_NUMPAD0 && keys[i].vk <= VK_DIVIDE)
            {
                std::snprintf(line, sizeof(line), "%s liegt auf dem Ziffernblock, den die Freecam und die Menuekamera nutzen",
                              keys[i].name);
                warn(line);
            }
        }

        // Abhängigkeiten
        const int headlights = n("Lights", "Headlights");
        const int headlightsDay = n("Lights", "HeadlightsDay");
        const int carRefl = n("CarReflections", "Reflections");
        if (f("Weather", "SnowWhite") > 0.0f && headlights == 0)
        {
            warn("[Weather] SnowWhite wirkt nur mit [Lights] Headlights 1 oder 2");
        }
        if (f("Weather", "SnowSlope") > 0.0f && headlightsDay == 0)
        {
            warn("[Weather] SnowSlope wirkt nur mit [Lights] HeadlightsDay 1 oder 2");
        }
        if ((f("Weather", "CarSnow") > 0.0f || f("Weather", "CarDrops") > 0.0f) && carRefl == 0)
        {
            warn("[Weather] CarSnow/CarDrops wirken nur mit [CarReflections] Reflections 1");
        }
        if (!g_guardBand && std::fabs(g_clipMargin - LfspDefaultFloat("World", "ClipMargin", 1.0f)) > 1e-3f)
        {
            warn("[World] ClipMargin wirkt nur mit [World] GuardBand 1");
        }
        if (n("CarReflections", "Sky") && !n("CarReflections", "SkyByDirection") && !n("Water", "ReflectionSky"))
        {
            warn("[CarReflections] Sky braucht [Water] ReflectionSky 1 oder [CarReflections] SkyByDirection 1");
        }
        if (n("CarReflections", "SeamFix") && !n("CarReflections", "ObjectNormals"))
        {
            warn("[CarReflections] SeamFix wirkt nur mit [CarReflections] ObjectNormals 1");
        }
        if (f("Water", "ShoreWaterLight") > 0.0f && n("Water", "WaterEvenColour") == 0)
        {
            warn("[Water] ShoreWaterLight wirkt nur mit [Water] WaterEvenColour 1 oder 2");
        }
        if (n("Wet", "Grip") && !n("Wet", "Enabled") && n("Weather", "Grip"))
        {
            warn("[Wet] Grip braucht [Wet] Enabled 1, die Haftung folgt so fest dem Wettermodus");
        }
        if (n("Weather", "Grip") && !n("Weather", "Enabled"))
        {
            warn("[Weather] Grip wirkt nur mit [Weather] Enabled 1");
        }
        if (g_oppRoofs == 1 && !n("Weather", "Enabled"))
        {
            warn("[General] OpponentRoofs 1 kennt ohne [Weather] Enabled nur die Tageszeit, nicht Regen und Schnee");
        }
        Log("INI: %d Hinweise, %d fehlende Schluessel (eingebaute Werte, siehe oben)", warnings, lfsp_ini::g_missing);
    }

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

    // Farbton für ein Baujahr: Stützpunkte linear überblendet, außerhalb der erste/letzte. Auf Luminanz 1 normiert
    // (gleiche Helligkeit wie das graue Licht des Spiels) und mit der Helligkeit des Stützpunkts multipliziert.
    bool YearTint(int year, float (&tint)[3])
    {
        if (g_yearColours.empty() || year <= 0)
        {
            return false;
        }
        const YearColour * a = &g_yearColours.front();
        const YearColour * b = a;
        float t = 0.0f;
        if (year >= g_yearColours.back().year)
        {
            a = b = &g_yearColours.back();
        }
        else if (year > a->year)
        {
            for (std::size_t i = 1; i < g_yearColours.size(); ++i)
            {
                if (year < g_yearColours[i].year)
                {
                    a = &g_yearColours[i - 1];
                    b = &g_yearColours[i];
                    t = static_cast<float>(year - a->year) / static_cast<float>(b->year - a->year);
                    break;
                }
            }
        }
        float rgb[3] = {};
        for (int c = 0; c < 3; ++c)
        {
            rgb[c] = a->rgb[c] + (b->rgb[c] - a->rgb[c]) * t;
        }
        const float strength = a->strength + (b->strength - a->strength) * t;
        const float luma = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
        if (luma <= 0.0f)
        {
            return false;
        }
        for (int c = 0; c < 3; ++c)
        {
            tint[c] = rgb[c] / luma * strength;
        }
        return true;
    }

    float UpdateHighBeam();
    void UpdateGauges(void * model, struct ModelState & st);

    // Lichthupe öffnet Klappscheinwerfer (9.10e, doc/LICHT.md §9.4): Die Leuchten-Logik des Spiels (0x439360) startet
    // bei einem Wechsel des Lichtschalters die Klappen-Animation im Kanal [model + 0x64] + 0x110 (Startzeit, Dauer,
    // Von, Ziel; Ziel = Öffnungswinkel model + 0x70 bzw. 0, 1000 ms, Zeit kGameTime). LFSP fährt bei ausgeschaltetem
    // Licht nur diese Animation selbst, der Lichtschalter (und damit die Heckleuchten) bleibt unberührt. Das Spiel
    // greift nicht ein, solange Schalter und model + 0x567 gleich bleiben.
    float PopUpValue(const unsigned char * tween, DWORD now)
    {
        const DWORD start = *reinterpret_cast<const DWORD *>(tween);
        const DWORD duration = *reinterpret_cast<const DWORD *>(tween + 4);
        const float from = *reinterpret_cast<const float *>(tween + 8);
        const float to = *reinterpret_cast<const float *>(tween + 0xC);
        if (duration == 0 || now - start >= duration)
        {
            return to;
        }
        return from + (to - from) * static_cast<float>(now - start) / static_cast<float>(duration);
    }

    void StartPopUp(unsigned char * tween, float target, float open, DWORD now)
    {
        const float current = PopUpValue(tween, now);
        const float way = open != 0.0f ? std::fabs(target - current) / std::fabs(open) : 1.0f;
        *reinterpret_cast<float *>(tween + 8) = current;
        *reinterpret_cast<float *>(tween + 0xC) = target;
        *reinterpret_cast<DWORD *>(tween) = now;
        *reinterpret_cast<DWORD *>(tween + 4) = static_cast<DWORD>(kPopUpTimeMs * std::fmin(1.0f, way)) + 1;
    }

    void UpdateFlasher(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!g_flashPopUps || !car || st.name == "garage" || InFrontend() ||
            (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) == 0)
        {
            return;
        }
        auto * tweens = At<unsigned char *>(model, kModelTweens);
        const float open = At<float>(model, kModelPopUpOpen);
        if (!tweens || open == 0.0f)
        {
            return; // kein Auto mit Klappscheinwerfern
        }
        UpdateHighBeam();
        unsigned char * tween = tweens + kPopUpTween;
        const DWORD now = reinterpret_cast<DWORD(__cdecl *)()>(kGameTime)();
        const bool switchOn = (car[kCarLampBits] & 1) != 0;
        if (switchOn || At<unsigned char>(model, kModelPopUpState) != 0)
        {
            // Licht mit L an (oder das Spiel ist noch im Wechsel): die Klappen gehören dem Spiel.
            if (g_flashCar == car)
            {
                g_flashCar = nullptr;
                Log("Licht: Lichthupe endet, Lichtschalter an (Klappen wie im Spiel)");
            }
            return;
        }
        if (g_highDown && g_flashCar != car)
        {
            g_flashCar = car;
            StartPopUp(tween, open, open, now);
            Log("Licht: Lichthupe oeffnet die Klappscheinwerfer (Modell %p '%s', Winkel %.3f)", model, st.name.c_str(), open);
        }
        else if (!g_highDown && g_flashCar == car)
        {
            g_flashCar = nullptr;
            StartPopUp(tween, 0.0f, open, now);
            Log("Licht: Lichthupe schliesst die Klappscheinwerfer");
        }
    }

    void UpdateYear(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car || st.name == "garage" || InFrontend())
        {
            return;
        }
        const bool player = (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) != 0;
        if (st.yearCar != car)
        {
            char name[32] = {};
            st.yearCar = car;
            st.year = ReadSpecsName(car, name) ? ParseYear(name) : 0;
            Log("Baujahr: Modell %p '%s' %s: carSpecs '%s' -> %d", model, st.name.c_str(), player ? "Spieler" : "Gegner",
                name, st.year);
            float tint[3] = {};
            if (player && g_colourByYear && YearTint(st.year, tint))
            {
                Log("Licht: Spielerauto %d -> Farbton %.2f %.2f %.2f", st.year, tint[0], tint[1], tint[2]);
            }
        }
        g_yearByCar[car] = st.year;
        if (player)
        {
            g_playerYear = st.year;
        }
    }

    void LogLayerParts(void * model, void * layer, const char * why);
    void LogPoses(void * model, struct ModelState & st, const char * why);
    float SlotMax(void * model, int slot);
    float SlotValue(void * model, int slot);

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

    void LogTable(void * model, const ModelState & st);
    float SlotValue(void * model, int slot);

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

    // Messlog: erster Vertex jedes animierten Teils der Schicht 1 (ohne Verdeck)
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
                Log("  Pose %s: Modell %p Animation %d Puffer %p (%u Vertices) v0 = %.3f %.3f %.3f, Wert %.2f", why,
                    model, slot, v, AnimVertexCount(At<unsigned char *>(e, 0), 1), v[0], v[1], v[2],
                    SlotValue(model, slot));
            });
        }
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

    // ---- Geräusche über MCI in einem eigenen Faden ----
    // mciSendString kann mit mpegvideo (DirectShow) beim Öffnen und Abspielen blockieren; bis v9v lief das im Spiel-Faden
    // (Tastendruck, erstes Bild). Jetzt stellt der Spiel-Faden Befehle in eine Schlange, ein eigener Faden führt sie der
    // Reihe nach aus. mpegvideo braucht in dem Faden, der das Gerät öffnet, eine Nachrichtenschleife: der Faden wartet
    // deshalb mit MsgWaitForMultipleObjects und verteilt Nachrichten. Mit Measure kommen langsame Befehle (> 5 ms) ins Log.
    struct SoundCommand
    {
        std::string text;
        std::string what; // Text für eine Fehlermeldung ("" = Fehler nur mit Measure melden)
    };

    SRWLOCK g_soundLock = SRWLOCK_INIT;
    std::vector< SoundCommand > g_soundQueue;
    HANDLE g_soundWake = nullptr;
    bool g_soundThreadFailed = false;

    void RunSoundCommand(const SoundCommand & c)
    {
        LARGE_INTEGER t0, t1, freq;
        QueryPerformanceCounter(&t0);
        const MCIERROR err = mciSendStringA(c.text.c_str(), nullptr, 0, nullptr);
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&freq);
        const double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        if (err != 0 && (!c.what.empty() || g_measure))
        {
            char text[256] = {};
            mciGetErrorStringA(err, text, sizeof(text));
            Log("Geraeusch: '%s' fehlgeschlagen (%s)%s%s", c.text.c_str(), text, c.what.empty() ? "" : ": ",
                c.what.c_str());
        }
        if (g_measure && ms > 5.0)
        {
            Log("Geraeusch: '%s' dauerte %.1f ms", c.text.c_str(), ms);
        }
    }

    DWORD WINAPI SoundThread(void *)
    {
        for (;;)
        {
            MsgWaitForMultipleObjects(1, &g_soundWake, FALSE, INFINITE, QS_ALLINPUT);
            MSG msg;
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            std::vector< SoundCommand > todo;
            AcquireSRWLockExclusive(&g_soundLock);
            todo.swap(g_soundQueue);
            ReleaseSRWLockExclusive(&g_soundLock);
            for (const SoundCommand & c : todo)
            {
                RunSoundCommand(c);
            }
        }
    }

    // Befehl einreihen; der Faden entsteht beim ersten Befehl (nicht in DllMain). Ohne Faden wie bis v9v direkt.
    void QueueSound(std::string text, std::string what = std::string())
    {
        if (!g_soundWake && !g_soundThreadFailed)
        {
            g_soundWake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
            HANDLE t = g_soundWake ? CreateThread(nullptr, 0, &SoundThread, nullptr, 0, nullptr) : nullptr;
            if (t)
            {
                CloseHandle(t);
            }
            else
            {
                if (g_soundWake)
                {
                    CloseHandle(g_soundWake);
                    g_soundWake = nullptr;
                }
                g_soundThreadFailed = true;
            }
            Log("Geraeusch: eigener Faden %s", t ? "gestartet" : "fehlgeschlagen, Befehle im Spiel-Faden");
        }
        SoundCommand c{ std::move(text), std::move(what) };
        if (!g_soundWake)
        {
            RunSoundCommand(c);
            return;
        }
        AcquireSRWLockExclusive(&g_soundLock);
        g_soundQueue.push_back(std::move(c));
        ReleaseSRWLockExclusive(&g_soundLock);
        SetEvent(g_soundWake);
    }

    // Geräusch unter einem MCI-Alias öffnen (Typ mpegvideo spielt WAV und MP3 und kann die Lautstärke setzen).
    void OpenSound(const char * alias, const std::string & file, int volume)
    {
        if (file.empty())
        {
            return;
        }
        const std::string path = (file.find(':') != std::string::npos ? "" : g_soundDir) + file;
        std::string use = path;
        if (GetFileAttributesA(use.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            const auto dot = use.find_last_of('.');
            const std::string ext = dot == std::string::npos ? "" : use.substr(dot);
            const std::string other = _stricmp(ext.c_str(), ".mp3") == 0 ? ".wav" : ".mp3";
            use = (dot == std::string::npos ? use : use.substr(0, dot)) + other;
            if (GetFileAttributesA(use.c_str()) == INVALID_FILE_ATTRIBUTES)
            {
                Log("Geraeusch %s: %s fehlt (auch %s)", alias, path.c_str(), other.c_str());
                return;
            }
        }
        QueueSound("open \"" + use + "\" type mpegvideo alias " + alias, std::string(alias) + " nicht geoeffnet");
        QueueSound(std::string("setaudio ") + alias + " volume to " + std::to_string(volume * 10));
        Log("Geraeusch %s: %s (Lautstaerke %d %%)", alias, use.c_str(), volume);
    }

    float CarSoundGain(void * model); // weiter unten (braucht Kamera und Autoliste)

    // Lautstärke beim Abspielen: RoofVolume/WindowVolume × Effekte-Regler des Spiels × Abstand (SoundFollowGame)
    void PlayCarSound(const char * alias, void * model)
    {
        const int base = std::strcmp(alias, "window") == 0 ? g_windowVolume : g_roofVolume;
        const float gain = g_soundFollowGame ? CarSoundGain(model) : 1.0f;
        const int volume = std::clamp(static_cast<int>(static_cast<float>(base) * 10.0f * gain + 0.5f), 0, 1000);
        QueueSound(std::string("setaudio ") + alias + " volume to " + std::to_string(volume));
        if (g_measure)
        {
            Log("Geraeusch %s: Lautstaerke %d von 1000 (Grundwert %d %%, Faktor %.2f)", alias, volume, base, gain);
        }
        if (volume == 0)
        {
            return;
        }
        QueueSound(std::string("play ") + alias + " from 0");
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

    // ---- Tasten ----
    bool GameInForeground()
    {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    // Taste gedrückt und das Spielfenster vorn (sonst wirkt sie auch beim Tippen in anderen Programmen)
    bool GameKeyDown(int vk)
    {
        return vk != 0 && GameInForeground() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool KeyPressed(int vk, bool & wasDown)
    {
        const bool down = GameKeyDown(vk);
        const bool pressed = down && !wasDown;
        wasDown = down;
        return pressed;
    }

    // Menü: Beim Tippen (Fahrername, Spielstand) sollen F und V nicht Fenster oder Verdeck schalten. Im Menü gilt
    // ein Druck erst, wenn kTypingGapMs davor und danach keine andere Zeichentaste kam; geschaltet wird darum
    // kTypingGapMs später. Im Rennen sofort.
    constexpr DWORD kTypingGapMs = 400;
    DWORD g_charKeyTick[256] = {}; // letzter Druck je Zeichentaste (GetTickCount | 1), 0 = noch keiner
    bool g_charKeyDown[256] = {};
    DWORD g_windowPending = 0;     // Zeitpunkt des Drucks im Menü, 0 = keiner
    DWORD g_roofPending = 0;

    bool IsCharKey(int vk)
    {
        // Satzzeichen-Tasten (VK_OEM_1..VK_OEM_3 = 0xBA..0xC0, VK_OEM_4..VK_OEM_8 = 0xDB..0xDF, VK_OEM_102 = 0xE2)
        // tippen ebenfalls Zeichen, seit lfsp_keys.h ihre Namen kennt
        return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == VK_SPACE || vk == VK_BACK ||
               (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_8) || vk == VK_OEM_102;
    }

    void TrackTyping(DWORD now)
    {
        if (!GameInForeground())
        {
            return;
        }
        for (int vk = 0; vk < 256; ++vk)
        {
            if (!IsCharKey(vk))
            {
                continue;
            }
            const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
            if (down && !g_charKeyDown[vk])
            {
                g_charKeyTick[vk] = now | 1;
            }
            g_charKeyDown[vk] = down;
        }
    }

    bool TypedNear(int key, DWORD at)
    {
        for (int vk = 0; vk < 256; ++vk)
        {
            if (vk == key || !g_charKeyTick[vk] || !IsCharKey(vk))
            {
                continue;
            }
            const int diff = static_cast<int>(g_charKeyTick[vk] - at);
            if (diff > -static_cast<int>(kTypingGapMs) && diff < static_cast<int>(kTypingGapMs))
            {
                return true;
            }
        }
        return false;
    }

    void ReloadConfig();

    void PollKeys()
    {
        const DWORD now = GetTickCount();
        const bool fe = InFrontend();
        if (fe)
        {
            TrackTyping(now);
        }
        if (KeyPressed(g_windowKey, g_windowKeyDown))
        {
            if (fe && IsCharKey(g_windowKey))
            {
                g_windowPending = now | 1;
            }
            else
            {
                ++g_windowToggles;
                Log("Fenster-Taste gedrueckt (%s)", fe ? "Menue" : "Rennen");
            }
        }
        if (KeyPressed(g_roofKey, g_roofKeyDown))
        {
            if (fe && IsCharKey(g_roofKey))
            {
                g_roofPending = now | 1;
            }
            else
            {
                ++g_roofToggles;
                Log("Verdeck-Taste gedrueckt (%s)", fe ? "Menue" : "Rennen");
            }
        }
        if (!fe)
        {
            g_windowPending = g_roofPending = 0;
        }
        if (g_windowPending && now - g_windowPending >= kTypingGapMs)
        {
            if (TypedNear(g_windowKey, g_windowPending))
            {
                Log("Fenster-Taste im Menue beim Tippen, nicht geschaltet");
            }
            else
            {
                ++g_windowToggles;
                Log("Fenster-Taste gedrueckt (Menue)");
            }
            g_windowPending = 0;
        }
        if (g_roofPending && now - g_roofPending >= kTypingGapMs)
        {
            if (TypedNear(g_roofKey, g_roofPending))
            {
                Log("Verdeck-Taste im Menue beim Tippen, nicht geschaltet");
            }
            else
            {
                ++g_roofToggles;
                Log("Verdeck-Taste gedrueckt (Menue)");
            }
            g_roofPending = 0;
        }
        if (KeyPressed(g_reloadKey, g_reloadKeyDown) && !(fe && IsCharKey(g_reloadKey) && TypedNear(g_reloadKey, now)))
        {
            ReloadConfig();
        }
        if (KeyPressed(g_smokeInfoKey, g_smokeInfoKeyDown) && !(fe && IsCharKey(g_smokeInfoKey) && TypedNear(g_smokeInfoKey, now)))
        {
            lfsp_smoke::ToggleInfo();
        }
    }

    // Schaden der Scheinwerfer wie in der Leuchten-Logik des Spiels (0x4398C6, doc/LICHT.md §9.3): Ist der Wert
    // [[car + 0x74C] + 0xF4] + 0x4E4 (links) bzw. + 0x4EC (rechts) größer als [0x5B2408], setzt das Spiel Byte 0 bzw. 1
    // auf 0. Das Licht des Spiels brennt, solange eines der beiden Bytes an ist; das Fernlicht ebenso (11.5i).
    bool PlayerHeadlightsBroken()
    {
        const auto player = *reinterpret_cast<const std::uint32_t *>(0x65741C);
        const auto car = CarAt(player);
        auto * model = car ? At<unsigned char *>(car, 0x74C) : nullptr;
        auto * state = model ? At<unsigned char *>(model, kModelCar) : nullptr;
        if (!state)
        {
            return false;
        }
        const float limit = *reinterpret_cast<const float *>(0x5B2408);
        return At<float>(state, 0x4E4) > limit && At<float>(state, 0x4EC) > limit;
    }

    // Fernlicht: solange die Taste gehalten wird (nur Rennen, Spielfenster aktiv), weich über g_highFadeMs.
    // Sind beide Scheinwerfer kaputt, bleibt es aus wie das Licht des Spiels; die Lichthupe öffnet die Klappen trotzdem.
    float UpdateHighBeam()
    {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        const bool down = !InFrontend() && pid == GetCurrentProcessId() && g_highKey != 0 &&
                          (GetAsyncKeyState(g_highKey) & 0x8000) != 0;
        const double now = AnimNowMs();
        const float step = g_highTick >= 0.0 && g_highFadeMs > 0
            ? static_cast<float>(now - g_highTick) / static_cast<float>(g_highFadeMs) : 1.0f;
        g_highTick = now;
        g_highDown = down;
        const bool broken = !InFrontend() && PlayerHeadlightsBroken();
        if (broken != g_highBroken)
        {
            g_highBroken = broken;
            Log("Licht: Scheinwerfer des Spielerautos %s", broken ? "kaputt, kein Fernlicht" : "wieder heil");
        }
        g_highBeam = broken ? 0.0f : down ? std::fmin(1.0f, g_highBeam + step) : std::fmax(0.0f, g_highBeam - step);
        if (down && !g_highLogged)
        {
            g_highLogged = true;
            Log("Licht: Fernlicht zum ersten Mal eingeschaltet");
        }
        return g_highBeam;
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

    // ---- Messlog ----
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
            Log("Modell %p '%s' %s: [style%d], Car.Roof(+0x510) %d, +0x594 %d, 35=%d 47=%d, Liste %d, Flags 0x%X",
                model, st.name.c_str(), fe ? "Menue" : "Rennen", style + 1, roof,
                *reinterpret_cast<int *>(car + kCarHasRoof), table[35], table[47],
                At<unsigned char>(model, kModelListOn), *reinterpret_cast<unsigned *>(car + kCarFlags));
            st.roof = roof;
            st.style = style;
            st.t35 = table[35];
            st.t47 = table[47];
        }

        // Mesh-Animationen; im Rennen laufen 4–7 ständig (Nadeln, Lichter), dort nur 1 und 2.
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
                Log("Modell %p '%s' Animation %d: Bild %d + %.3f (max %.2f)", model, st.name.c_str(), s, cur.frame,
                    cur.frac, cur.max);
                last = cur;
                st.slotLogged[s] = now;
            }
        }
        st.seen = true;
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
        Log("Teile Schicht 1 Modell %p (%s, %d):%s", model, why, count, line.c_str());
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
        Log("Tabelle Modell %p '%s' (%s):%s", model, st.name.c_str(), InFrontend() ? "Menue" : "Rennen", line.c_str());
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

    void LogCatalog(const std::string & name, const std::vector< PartInfo > & parts)
    {
        Log("Katalog '%s': %u Teile (Teil/Variante)", name.c_str(),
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

    void ForgetModelLamps(const void * model); // Leuchten-Abschnitt weiter unten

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

    void ApplyOpponentRoof(void * model, ModelState & st); // weiter unten
    void UpdateSoundPause();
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

    // ---- Byte-Patch: nur wenn die Originalbytes passen (lfsp_hook.h) ----
    bool PatchBytes(const char * name, std::uintptr_t target, const unsigned char * expected,
                    const unsigned char * replacement, std::size_t size)
    {
        return lfsp_hook::PatchBytes(&Log, "", name, target, expected, replacement, size);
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

    // ---- B21: Dreieck-Clipper von EAGL gegenprüfen (ClipDiag) ----
    // EAGL_DrawWorldMesh schickt jedes Dreieck, das einen Rand schneidet, an den Clipper (cdecl, 14 Argumente):
    // Indizes a, b, c in die Vertex-Liste v (8 Floats je Vertex: x, y, z im Kamera-Raum mit Sichtfeld |x|, |y| <= z,
    // dann 1/z), OR der Clip-Codes, Guard-Faktor, Attribut-Schalter, near, far; Ausgabe: Zeiger auf das Polygon und Anzahl.
    // LFSP rechnet das Dreieck selbst gegen near/far und |x|, |y| <= z und vergleicht die sichtbare Fläche (x/z, y/z).
    using ClipFn = void(__cdecl *)(int, int, int, unsigned, float, float *, int, int, int, int, float, float, float **, int *);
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

    template < int Which >
    void __cdecl ClipHook(int ia, int ib, int ic, unsigned codes, float guard, float * v, int p7, int p8, int p9, int p10,
                          float nearz, float farz, float ** outV, int * outN)
    {
        reinterpret_cast<ClipFn>(g_clipOrig[Which])(ia, ib, ic, codes, guard, v, p7, p8, p9, p10, nearz, farz, outV, outN);
        ClipCheck(Which, ia, ib, ic, codes, guard, v, nearz, farz, outV, outN);
    }

    // ---- Sprung in eigenen Code und Inline-Hook: nur wenn die Originalbytes passen (lfsp_hook.h) ----
    bool PatchJump(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size, void * dest)
    {
        return lfsp_hook::PatchJump(&Log, "", name, target, expected, size, dest);
    }

    bool InstallHook(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size,
                     void * detour, void ** original)
    {
        return lfsp_hook::InstallHook(&Log, "", name, target, expected, size, detour, original);
    }

    // ---- Leuchten am Modell (11.5d, doc/LICHT.md §9.6) ----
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

    std::map< const void *, ModelLamps > g_modelLamps;
    int g_lampLogLines = 0;

    void __cdecl RecordLamp(int mirrored, const void * model, unsigned number, const unsigned char * lamp)
    {
        if (number >= static_cast<unsigned>(kLampSlots) || !model || !lamp)
        {
            return;
        }
        LampInfo & slot = g_modelLamps[model].slots[number];
        if (slot.lamp == lamp)
        {
            return;
        }
        const auto * f = reinterpret_cast<const float *>(lamp);
        slot.lamp = lamp;
        slot.pos[0] = mirrored ? -f[0] : f[0];
        slot.pos[1] = f[1];
        slot.pos[2] = f[2];
        slot.colour = *reinterpret_cast<const std::uint32_t *>(lamp + 0x40);
        if (g_measure && g_lampLogLines < 400)
        {
            ++g_lampLogLines;
            Log("Leuchten: Modell %p Nr %2u%s bei %6.2f %6.2f %6.2f, Farbe %08X / %08X, Typ %u, Flags %02X", model, number,
                mirrored ? " (gespiegelt)" : "", slot.pos[0], slot.pos[1], slot.pos[2], slot.colour,
                *reinterpret_cast<const std::uint32_t *>(lamp + 0x44), lamp[0x4C], lamp[0x48]);
        }
    }

    // 11.5i: Bei eingeschaltetem Licht setzt das Spiel die Bremsleuchten 2/3 und 10/11 auch ohne Bremsen auf 1, nur mit
    // gedimmter Stärke [0x5B35A8] = 0,6 in [model + 0x2D8] (0x4396FC, doc/LICHT.md §9.3), damit sie als Rücklicht
    // leuchten. Das mittige 3. Bremslicht (|x| < kThirdBrakeX) hat keine Rücklicht-Aufgabe: LFSP meldet es dann als aus.
    // Beim Bremsen (und bei 10/11 als Blinker) ist die Stärke 1. Im Menü (Garage) bleibt es wie im Spiel.
    constexpr float kThirdBrakeX = 0.25f;
    std::set< const unsigned char * > g_thirdBrakeLogged;

    // Vorderste Lage (kleinstes z) der Leuchten 0/1 je Modell. Seitenmarkierungen hängen ebenfalls an 0/1, liegen aber
    // weiter hinten an der Flanke: Nur Leuchten bis kHeadlightDepth hinter der vordersten gelten als Scheinwerfer.
    constexpr float kHeadlightDepth = 0.25f;
    std::map< const void *, float > g_headlightZ;

    void ForgetModelLamps(const void * model)
    {
        g_modelLamps.erase(model);
        g_headlightZ.erase(model);
    }

    std::uint32_t __cdecl LampTest(int mirrored, void * model, unsigned number, const unsigned char * lamp)
    {
        RecordLamp(mirrored, model, number, lamp);
        bool headlight = false;
        if ((number == 0 || number == 1) && lamp)
        {
            const float z = reinterpret_cast<const float *>(lamp)[2];
            const auto ins = g_headlightZ.emplace(model, z);
            if (!ins.second && z < ins.first->second)
            {
                ins.first->second = z;
            }
            headlight = z <= ins.first->second + kHeadlightDepth;
        }
        const std::uint32_t on = reinterpret_cast<std::uint32_t (__thiscall *)(void *, unsigned)>(kLampTest)(model, number);
        // 9.10f: Der Glow dieser Leuchte folgt gleich (0x43DA77 → 0x43CDD0); Scheinwerfer des Spielerautos bei Fernlicht heller
        g_lampBoost = 1.0f;
        // 9.11e: Mindestgröße nur für die Scheinwerfer (vorderste Leuchten 0/1) aller Autos, nicht im Menü
        g_lampHeadGlow = headlight && g_glowMinSize > 0.0f && !InFrontend();
        if (headlight && g_highBeam > 0.0f && g_highGlow > 1.0f && !InFrontend())
        {
            auto * car = CarAt(*reinterpret_cast<const std::uint32_t *>(0x65741C));
            if (car && At<void *>(car, 0x74C) == model)
            {
                g_lampBoost = 1.0f + (g_highGlow - 1.0f) * g_highBeam;
            }
        }
        // Fernlicht ohne Lichtschalter (Lichthupe): Das Spiel setzt die Scheinwerfer-Leuchten 0/1 nur bei Licht an,
        // LFSP meldet sie am Spielerauto an, solange das Fernlicht brennt und die Seite heil ist (wie 0x4398C6).
        if ((number == 0 || number == 1) && (on & 0xFF) == 0 && g_highBeam > 0.0f && !InFrontend())
        {
            auto * car = CarAt(*reinterpret_cast<const std::uint32_t *>(0x65741C));
            auto * state = At<unsigned char *>(model, kModelCar);
            if (car && At<void *>(car, 0x74C) == model && state &&
                At<float>(state, number == 0 ? 0x4E4 : 0x4EC) <= *reinterpret_cast<const float *>(0x5B2408))
            {
                auto * strength = At<float *>(model, 0x2D8);
                if (strength && strength[number] < 1.0f)
                {
                    strength[number] = 1.0f;
                }
                return (on & ~0xFFu) | 1u;
            }
        }
        if (!g_thirdBrakeOnly || (on & 0xFF) == 0 || !lamp ||
            (number != 2 && number != 3 && number != 10 && number != 11) ||
            std::fabs(*reinterpret_cast<const float *>(lamp)) >= kThirdBrakeX || InFrontend())
        {
            return on;
        }
        const auto * strength = At<const float *>(model, 0x2D8);
        if (!strength || strength[number] > 0.99f)
        {
            return on;
        }
        if (g_thirdBrakeLogged.size() < 32 && g_thirdBrakeLogged.insert(lamp).second)
        {
            Log("Leuchten: 3. Bremslicht Modell %p Nr %u bei x %.2f, Staerke %.2f -> nur beim Bremsen", model, number,
                *reinterpret_cast<const float *>(lamp), strength[number]);
        }
        return on & ~0xFFu;
    }

    // Ersetzt CALL R3DCar__GetLamp (thiscall, 1 Argument) an beiden Stellen: ECX = Modell, [ESP + 4] = Lampennummer,
    // EBP = Leuchte. LampTest prüft die Leuchte über das Original, Rückgabe in AL.
    __declspec(naked) void LampTestDetour()
    {
        __asm
        {
            push ebp
            push dword ptr [esp + 8]
            push ecx
            push 0
            call LampTest
            add esp, 16
            ret 4
        }
    }

    __declspec(naked) void LampTestMirroredDetour()
    {
        __asm
        {
            push ebp
            push dword ptr [esp + 8]
            push ecx
            push 1
            call LampTest
            add esp, 16
            ret 4
        }
    }

    // ---- Glow der Leuchten Car_DrawLampGlow (9.10f, doc/LICHT.md §9.7) ----
    // Helligkeit b = Winkelfaktor × Stärke [ebp + 0x10]: Größe ∝ b, Alpha = (int)(b × 255) & 0xFF (0x43D3BA),
    // Tiefenversatz = round(−20000 × b × [[0x628130] + 0xC] / Abstand²) (0x43D44C, Sprite +0x10 → State 0x18).
    // Ab ~92 m rundet der Versatz auf 0 (B23); das behebt nfs5_enhanced selbst ([Detail], Hook LampGlowDepth).
    const float kLampAlphaMax = 255.0f;

    // 0x43D195: FST [EBP+0x10]; FCOMP [0x5B2604] → Helligkeit × g_lampBoost
    __declspec(naked) void LampGlowBoostDetour()
    {
        __asm
        {
            fmul dword ptr [g_lampBoost]
            fst dword ptr [ebp + 0x10]
            fcomp dword ptr ds:[0x5B2604]
            ret
        }
    }

    // 0x43D3BA: FLD [EBP+0x10]; FMUL [0x5B3710] → Alpha höchstens 255 (sonst läuft das Byte bei b > 1 über)
    __declspec(naked) void LampGlowAlphaDetour()
    {
        __asm
        {
            fld dword ptr [ebp + 0x10]
            fmul dword ptr ds:[0x5B3710]
            fcom dword ptr [kLampAlphaMax]
            fnstsw ax
            test ah, 0x41
            jnz done
            fstp st(0)
            fld dword ptr [kLampAlphaMax]
        done:
            ret
        }
    }

    // ---- Mindestgröße des Scheinwerfer-Glows (9.11e, doc/LICHT.md §8.4c) ----
    // Car_DrawLampGlow skaliert ein Viereck mit den Ecken ±1 (Startwert −1.0 bei 0x43CDDE) mit b × L (0x43D26D, L =
    // Länge von lamp + 0x10, 0x43CF77–0x43CFB7, in [EBP + 8]); b = [EBP + 0x10]. Ein Abstandsglied gibt es nicht, der Glow
    // ist weltfest und schrumpft auf dem Bild mit 1/d. [EBP − 0x10/−0xC/−8] ist der Weg Kamera → Leuchte (sein Quadrat
    // nimmt das Spiel bei 0x43D39F für den Tiefenversatz). Unterschreitet der Durchmesser 2 × b × L × fx / d (Renderer
    // [0x69E0D4] + 0x2C = fx, + 0x3C = cy, auf 1440 Zeilen umgerechnet) die Mindestgröße, wird nur die Größe angehoben;
    // Helligkeit, Alpha und Tiefenversatz bleiben beim Wert des Spiels.
    float __cdecl GlowSizeFactor(const unsigned char * ebp)
    {
        if (!g_lampHeadGlow || g_glowMinSize <= 0.0f)
        {
            return 1.0f;
        }
        __try
        {
            const float b = *reinterpret_cast<const float *>(ebp + 0x10);
            const float size = *reinterpret_cast<const float *>(ebp + 8);
            const auto * to = reinterpret_cast<const float *>(ebp - 0x10);
            const float d = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
            const auto renderer = *reinterpret_cast<const std::uintptr_t *>(0x69E0D4);
            if (renderer == 0 || !(b > 0.0f) || !(size > 0.0f) || !(d > 1.0f))
            {
                return 1.0f;
            }
            const float fx = std::fabs(*reinterpret_cast<const float *>(renderer + 0x2C));
            const float cy = *reinterpret_cast<const float *>(renderer + 0x3C);
            if (!(fx > 1.0f) || !(cy > 1.0f))
            {
                return 1.0f;
            }
            const float pixels = 2.0f * b * size * fx / d * (1440.0f / (2.0f * cy));
            if (pixels >= g_glowMinSize)
            {
                return 1.0f;
            }
            const float factor = std::fmin(64.0f, g_glowMinSize / std::fmax(pixels, 1e-3f));
            if (g_glowMinLogged < 3)
            {
                ++g_glowMinLogged;
                Log("Licht: Scheinwerfer-Glow bei %.0f m: b %.2f, Groesse %.2f m, %.2f px (1440) -> x %.2f (fx %.0f, cy %.0f)", d, b,
                    size, pixels, factor, fx, cy);
            }
            return factor;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return 1.0f;
        }
    }

    // 0x43D26D: FLD [EBP+0x10]; FMUL [EBP+8] → b × L × Größenfaktor (Breite des Vierecks)
    __declspec(naked) void LampGlowSizeDetour()
    {
        __asm
        {
            pushad
            push ebp
            call GlowSizeFactor
            add esp, 4
            fstp dword ptr [g_glowSize]
            popad
            fld dword ptr [ebp + 0x10]
            fmul dword ptr [ebp + 8]
            fmul dword ptr [g_glowSize]
            ret
        }
    }

    // 0x43D284: FADD [EBP+8]; FMUL [EBP+0x10] → Höhe des Vierecks, derselbe Größenfaktor
    __declspec(naked) void LampGlowSizeHeightDetour()
    {
        __asm
        {
            fadd dword ptr [ebp + 8]
            fmul dword ptr [ebp + 0x10]
            fmul dword ptr [g_glowSize]
            ret
        }
    }

    // ---- HUD-Instrumente nach Lichtschalter (11.3, doc/LICHT.md §10) ----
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
    constexpr std::uintptr_t kHudImage        = 0x422DF0; // Bild-Objekt anlegen und Grafik laden (thiscall, 10 Args)
    constexpr std::size_t kGaugeSlots[3]      = { 0xC4, 0xCC, 0xD0 };
    // Bildnummer: kHudImage vergibt image + 0x100 = [0x60C9A0]++; Hud_QueueRectList schreibt die Quads jedes Bildes in
    // einen Puffer mit fünf Plätzen je Nummer (0x60AB18 …), angelegt für die Bilder des HUD. Zusätzliche Bilder dürfen
    // keine neuen Nummern verbrauchen (v6k: Absturz 0x53879E, weil spätere HUD-Bilder hinter den Puffer kamen).
    constexpr std::uintptr_t kHudImageIndex   = 0x60C9A0;
    constexpr std::size_t kImageIndex         = 0x100;
    // Ein Bild darf im Rennen nicht freigegeben werden: sein Destruktor (HGraphicVisual__Destroy) leert den ganzen
    // Grafik-Cache 0x60C99C aller HUD-Bilder. Die eigenen Bilder entstehen deshalb beim Aufbau und gehen erst mit dem
    // Instrument. Namenstabellen [Tag, Nacht]: tach, needle, speedK, speedM, needle2
    constexpr std::uintptr_t kGaugeNames[5]   = { 0x5CCFCC, 0x5CCFD4, 0x5CCEFC, 0x5CCF04, 0x5CCF0C };

    using GaugeCreateFn = void * (__thiscall *)(void * gauge, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t);
    using HudAllocFn    = void * (__cdecl *)(std::size_t size);
    using HudImageFn    = void * (__thiscall *)(void * image, const char * name, std::uint32_t, std::uint32_t, std::uint32_t,
                                                std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                                std::uint32_t);
    using DeleteFn      = void (__thiscall *)(void * object, int flags);
    using GaugeDtorFn   = void (__fastcall *)(void * gauge);

    struct GaugeVariants
    {
        unsigned char * gauge = nullptr;
        int created = 0;                 // Fassung, die das Spiel angelegt hat (0 Tag, 1 Nacht)
        int shown = 0;
        void * images[2][3] = {};
        bool complete = true; // false: andere Fassung unvollständig, nicht umschalten (Bilder bleiben bis zum Abbau)
    };
    std::vector< GaugeVariants > g_gauges;
    DeleteFn g_origGaugeDtorDelete = nullptr;
    GaugeDtorFn g_origGaugeDtor = nullptr;

    // Anderer Name zum Tabellenzeiger name: 0 Tag / 1 Nacht als variant, nullptr wenn unbekannt.
    const char * OtherGaugeName(std::uint32_t name, int & variant)
    {
        for (std::uintptr_t table : kGaugeNames)
        {
            const auto * pair = reinterpret_cast<const std::uint32_t *>(table);
            for (int v = 0; v < 2; ++v)
            {
                if (pair[v] == name)
                {
                    variant = v;
                    return reinterpret_cast<const char *>(pair[1 - v]);
                }
            }
        }
        return nullptr;
    }

    void * NewHudImage(const char * name, std::uint32_t p2, std::uint32_t p3, std::uint32_t p4, std::uint32_t p5,
                       std::uint32_t p6, std::uint32_t p10)
    {
        void * memory = reinterpret_cast<HudAllocFn>(kGameNew)(0x10C);
        if (!memory)
        {
            return nullptr;
        }
        return reinterpret_cast<HudImageFn>(kHudImage)(memory, name, p2, p3, p4, p5, p6, 0, 1, 0, p10);
    }

    void * __fastcall HookGaugeCreate(void * gauge, void *, std::uint32_t a1, std::uint32_t a2, std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6, std::uint32_t a7, std::uint32_t a8, std::uint32_t a9, std::uint32_t a10, std::uint32_t a11, std::uint32_t a12, std::uint32_t a13, std::uint32_t a14, std::uint32_t a15, std::uint32_t a16, std::uint32_t a17, std::uint32_t a18, std::uint32_t a19, std::uint32_t a20, std::uint32_t a21, std::uint32_t a22, std::uint32_t a23, std::uint32_t a24)
    {
        void * result = reinterpret_cast<GaugeCreateFn>(kGaugeCreate)(gauge, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, a17, a18, a19, a20, a21, a22, a23, a24);
        // Argumente wie kGaugeCreate: a3 Zifferblatt (Feld 0x31), a5 Zeiger (0x34), a7 Zeiger (0x33)
        int vDial = -1;
        int vNeedle = -1;
        int vNeedle2 = -1;
        const char * dial = OtherGaugeName(a3, vDial);
        const char * needle = OtherGaugeName(a5, vNeedle);
        const char * needle2 = OtherGaugeName(a7, vNeedle2);
        if (!g_gaugesFollowLights)
        {
            Log("Instrumente: Instrument %p wie im Spiel (InstrumentsFollowLights 0)", gauge);
            return result;
        }
        if (!dial || !needle || !needle2 || vDial != vNeedle || vDial != vNeedle2)
        {
            Log("Instrumente: Instrument %p ohne Tag-/Nacht-Paar (%s), nicht umschaltbar", gauge,
                a3 ? reinterpret_cast<const char *>(a3) : "-");
            return result;
        }
        GaugeVariants g;
        g.gauge = static_cast<unsigned char *>(gauge);
        g.created = vDial;
        g.shown = vDial;
        for (int k = 0; k < 3; ++k)
        {
            g.images[vDial][k] = At<void *>(gauge, kGaugeSlots[k]);
        }
        const int other = 1 - vDial;
        auto & nextIndex = *reinterpret_cast<int *>(kHudImageIndex);
        const int savedIndex = nextIndex;
        g.images[other][0] = NewHudImage(dial, a4, a9, a10, a22, a23, 1);
        g.images[other][1] = NewHudImage(needle2, a8, a9, a10, a15, a16, 0);
        g.images[other][2] = NewHudImage(needle, a6, a9, a10, 0x14, 0x14, 0);
        // Gleiche Nummer wie das Bild, das ersetzt wird (es zeichnet immer nur eines davon), Zähler wie im Original.
        nextIndex = savedIndex;
        for (int k = 0; k < 3; ++k)
        {
            if (g.images[other][k] && g.images[vDial][k])
            {
                At<int>(g.images[other][k], kImageIndex) = At<int>(g.images[vDial][k], kImageIndex);
            }
        }
        if (!g.images[other][0] || !g.images[other][1] || !g.images[other][2])
        {
            // Nicht gleich freigeben: der Destruktor eines Bildes leert den Grafik-Cache aller HUD-Bilder (siehe oben),
            // und das Rennen wird gerade aufgebaut. Die angelegten Bilder gehen erst mit dem Instrument (ReleaseGauge).
            g.complete = false;
            g_gauges.push_back(g);
            Log("Instrumente: Instrument %p: andere Fassung nicht vollstaendig angelegt, nicht umschaltbar", gauge);
            return result;
        }
        g_gauges.push_back(g);
        Log("Instrumente: Instrument %p '%s' (%s): auch '%s' geladen, Bildnummern %d/%d/%d, naechste %d", gauge,
            reinterpret_cast<const char *>(a3), vDial ? "Nacht" : "Tag", dial, At<int>(g.images[other][0], kImageIndex),
            At<int>(g.images[other][1], kImageIndex), At<int>(g.images[other][2], kImageIndex), savedIndex);
        return result;
    }

    // Vor dem Abbau: Bilder des Spiels zurück, eigene freigeben, Eintrag entfernen.
    void ReleaseGauge(void * gauge)
    {
        for (auto it = g_gauges.begin(); it != g_gauges.end(); ++it)
        {
            if (it->gauge != gauge)
            {
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                At<void *>(gauge, kGaugeSlots[k]) = it->images[it->created][k];
            }
            for (void * image : it->images[1 - it->created])
            {
                if (image)
                {
                    reinterpret_cast<DeleteFn>(**reinterpret_cast<void ***>(image))(image, 1);
                }
            }
            g_gauges.erase(it);
            Log("Instrumente: Instrument %p abgebaut, eigene Bilder freigegeben", gauge);
            return;
        }
    }

    void __fastcall HookGaugeDtorDelete(void * gauge, void *, int flags)
    {
        ReleaseGauge(gauge);
        g_origGaugeDtorDelete(gauge, flags);
    }

    void __fastcall HookGaugeDtor(void * gauge)
    {
        ReleaseGauge(gauge);
        g_origGaugeDtor(gauge);
    }

    // Je Modell-Update des Spielerautos: Fassung nach dem Lichtschalter (Bit 0 von car + 0xD87).
    void UpdateGauges(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (g_gauges.empty() || !car || st.name == "garage" || InFrontend() ||
            (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) == 0)
        {
            return;
        }
        const int lights = (car[kCarLampBits] & 1) != 0 ? 1 : 0;
        for (auto & g : g_gauges)
        {
            // InstrumentsFollowLights per ReloadKey ausgeschaltet: wieder die Fassung, die das Spiel angelegt hat
            const int want = g_gaugesFollowLights && g.complete ? lights : g.created;
            if (g.shown == want)
            {
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                At<void *>(g.gauge, kGaugeSlots[k]) = g.images[want][k];
            }
            g.shown = want;
            Log("Instrumente: Instrument %p auf %s-Fassung (%s)", g.gauge, want ? "Nacht" : "Tag",
                !g_gaugesFollowLights ? "InstrumentsFollowLights 0, wie im Spiel" : lights ? "Lichtschalter an"
                                                                                           : "Lichtschalter aus");
        }
    }

    // ---- Kamera: Cinematic (11.1) und Action (11.2), doc/KAMERA.md ----
    // Kamera-Zustand je Spieler ab 0x627E80 (Abstand 0x10C): +0 Zielauto, +0x24 Position, +0x38 FOV-Ziel, +0x58 FOV
    // (halber Winkel in Grad), +0x7C Drehung 3x3, +0xBC Typ (Wort, Namen wie fe.txt: 2..4 TailCam, 12 TVCam …),
    // +0xBE Platz in der Liste der Kamerataste, +0xC0 Flags (Bit 7 = Wiederholung). Game_CamTick rechnet je Takt die
    // Kamera nach Typ, Game_CamView baut daraus je Bild die View-Matrix, Game_CamCycle ist die Kamerataste.
    // Cinematic nutzt den Regisseur der Wiederholung: Game_CamDirector prüft die Trigger aus *_cameras.scn gegen jedes
    // Auto (car + 0x10E4 = Kamera der letzten Zone) und stellt mit Game_CamApplyTrackCamera die Streckenkamera ein.
    constexpr std::uintptr_t kCamTick     = 0x463C30;
    constexpr std::uintptr_t kCamView     = 0x464F80; // cdecl(Spieler, out, Spiegel)
    constexpr std::uintptr_t kCamCycle    = 0x465A60; // cdecl(Spieler)
    constexpr std::uintptr_t kCamSet      = 0x465790; // cdecl(Spieler, Typ)
    constexpr std::uintptr_t kCamDirector = 0x413B80; // cdecl(char anwenden)
    constexpr std::uintptr_t kCamApplyElem = 0x413960; // cdecl(short Kamera-Element)
    constexpr std::uintptr_t kCamFirstElem = 0x46D890; // erstes passendes Kamera-Element
    constexpr std::uintptr_t kCamState    = 0x627E80;
    constexpr std::uintptr_t kCamElems    = 0x628168; // -> vector der Kamera-Elemente
    constexpr std::uintptr_t kCamTriggers = 0x628174; // -> vector der Trigger
    constexpr std::uintptr_t kCars        = 0x5E8C00; // Autos im Rennen
    constexpr std::uintptr_t kCarCount    = 0x5E8BFC;
    constexpr std::uintptr_t kPlayerIndex = 0x65741C;
    constexpr std::uintptr_t kFollowIndex = 0x606858; // Auto, dem der Regisseur folgt
    constexpr std::uintptr_t kFrameViews  = 0x628140; // -> +4 Haupt-View (View + 0x130 = halbes FOV)
    constexpr std::uintptr_t kCamList     = 0x658294; // car[0].camera: vier Kameratypen der Kamerataste
    constexpr std::size_t kCarPos = 0x330, kCarVel = 0x33C, kCarRight = 0x364, kCarUp = 0x370, kCarFwd = 0x37C;

    // ---- Geräusche: Effekte-Regler des Spiels und Abstand zum Hörer (C7) ----
    // Snd_PlaySample nimmt den Effekte-Regler 0x5D1744 als Faktor / 128 (DAT_005d1744 * x >> 7); Game_SimStep blendet ihn
    // zum Rennstart ein, Snd_ToggleMute setzt ihn auf 0. 0x657C94 != 0 = Ton aus. Hörer: 0x655E50 (Game_CamListener,
    // mit TvSoundDistance schon ans Auto gerückt).
    constexpr std::uintptr_t kSfxLevel = 0x5D1744;
    constexpr std::uintptr_t kAudioOff = 0x657C94;
    constexpr std::uintptr_t kSoundListener = 0x655E50;

    unsigned char * SimCarOfModel(void * model)
    {
        for (int i = 0; i < g_maxCars; ++i)
        {
            unsigned char * car = CarAt(static_cast<std::uint32_t>(i));
            if (car && At<void *>(car, 0x74C) == model)
            {
                return car;
            }
        }
        return nullptr;
    }

    float CarSoundGain(void * model)
    {
        if (*reinterpret_cast<const int *>(kAudioOff) != 0)
        {
            return 0.0f;
        }
        float gain = std::clamp(static_cast<float>(*reinterpret_cast<const int *>(kSfxLevel)) / 128.0f, 0.0f, 1.0f);
        if (InFrontend() || g_soundDistance <= 0.0f)
        {
            return gain;
        }
        const unsigned char * car = SimCarOfModel(model);
        if (car)
        {
            const float * p = &At<float>(const_cast<unsigned char *>(car), kCarPos);
            const float * l = reinterpret_cast<const float *>(kSoundListener);
            const float d = std::sqrt((p[0] - l[0]) * (p[0] - l[0]) + (p[1] - l[1]) * (p[1] - l[1]) + (p[2] - l[2]) * (p[2] - l[2]));
            gain *= d > g_soundDistance ? g_soundDistance / d : 1.0f;
        }
        return gain;
    }

    // Pausenmenü: Sim_gStepCount steht still (wie in AnimNowMs). Laufende Verdeck- und Scheibengeräusche halten an.
    void UpdateSoundPause()
    {
        static int lastStep = 0;
        static DWORD lastChange = 0;
        static bool paused = false;
        const DWORD now = GetTickCount();
        const int step = *reinterpret_cast<const int *>(kSimStepCount);
        if (step != lastStep || InFrontend())
        {
            lastStep = step;
            lastChange = now;
        }
        const bool pause = now - lastChange > 100;
        if (pause == paused || !g_soundsOpen)
        {
            return;
        }
        paused = pause;
        for (const char * alias : { "roofopen", "roofclose", "window" })
        {
            QueueSound(std::string(pause ? "pause " : "resume ") + alias);
        }
    }

    // Schalter, nach denen Init Hooks und Patches setzt (dieselben Bedingungen wie dort) bzw. Werte, die Init fest
    // einbaut. Ändert ReloadKey einen davon, wirkt die Änderung erst nach einem Neustart oder nur teilweise.
    // MaxCars und SimTrace meldet LoadConfig selbst, [Weather] und [TyreSmoke] ihre eigenen Lesestellen.
    using HookSetting = std::pair< const char *, std::string >;

    std::vector< HookSetting > HookSettings()
    {
        auto b = [](bool v) { return std::string(v ? "1" : "0"); };
        return {
            { "[Debug] TrafficMeasure/ForceCops", b(g_trafficMeasure || g_forceCops) },
            { "[Debug] ForceCops", b(g_forceCops != 0) },
            { "[Debug] StateLog", b(g_stateLog != 0) },
            { "[Damage] ExhaustSmoke", b(g_exhaustSmoke || lfsp_smoke::Wanted()) },
            { "[Traffic] Light/Medium/Heavy",
              b(g_trafficCount[1] != 2 || g_trafficCount[2] != 5 || g_trafficCount[3] != 7) },
            { "[Traffic] Active", std::to_string(g_trafficActive) },
            { "[Traffic] Overtake", b(!g_trafficOvertake) },
            { "[Traffic] FollowGap", b(g_trafficFollowGap > 0) },
            { "[Traffic] Colours", b(!g_trafficColours.empty()) },
            { "[Traffic] RandomModels/Porsches", b(g_trafficMeasure || g_trafficRandom || g_trafficPorsches > 0) },
            { "[Camera] EngineRoofBoost/EngineWindowBoost", b(g_engineRoofBoost > 0.0f || g_engineWindowBoost > 0.0f) },
            { "[Camera] CinematicEngineSound", b(g_cineEngine != 0) },
            { "[Camera] TvSoundDistance", b(g_tvSoundDist > 0.0f) },
            { "[Weather] SprayColour", std::to_string(g_sprayColour) },
            { "[Camera] CinematicInCycle/CinematicKey/Action/CockpitFov/ReplayMinFov",
              b(g_cineInCycle || g_cineKey || g_action || g_cockpitFov > 0.0f || g_replayMinFov > 0.0f) },
            { "[Camera] MenuCam", b(g_menuCam != 0) },
            { "[Lights] InstrumentsFollowLights", b(g_gaugesFollowLights != 0) },
            { "[Lights] HeadlightsHighGlow", b(g_highGlow > 1.0f) },
            { "[Lights] LampGlowMinSize", b(g_glowMinSize > 0.0f) },
            { "[Lights] SignalsInSync", b(g_signalsInSync != 0) },
            { "[World] TrackDetail/TrackRange",
              b(g_trackDetail >= 1 || g_trackDiag >= 1) + b(g_trackDiag >= 1 || g_trackDetail == 3) +
                  b(g_trackDetail == 2) + b(g_trackDetail == 1 && g_trackRange > 1.0f) },
            { "[Debug] TrackDiag", b(g_trackDiag >= 1) },
            { "[Debug] ClipDiag", b(g_clipDiag >= 1) },
            { "[World] GuardBand", b(g_guardBand) },
            { "[World] ClipMargin", b(g_guardBand && g_clipMargin > 0.0f) },
            { "[World] CullRadiusScale", b(g_cullRadiusScale > 1.0f) },
        };
    }

    std::vector< HookSetting > g_hookSettings; // Stand bei Init (leer: Init hat keine Hooks gesetzt)

    // [General] ReloadKey: lfsp.ini neu lesen. dx11z sieht den Zähler (LfspConfigGeneration) und liest seine Werte nach.
    void ReloadConfig()
    {
        Log("INI: neu laden (%s)", g_iniPath.c_str());
        LoadConfig(g_iniPath, true);
        if (!g_hookSettings.empty())
        {
            const std::vector< HookSetting > now = HookSettings();
            std::string changed;
            for (std::size_t i = 0; i < now.size() && i < g_hookSettings.size(); ++i)
            {
                if (now[i].second != g_hookSettings[i].second)
                {
                    changed += changed.empty() ? "" : ", ";
                    changed += now[i].first;
                }
            }
            if (!changed.empty())
            {
                Log("INI: geaendert, wirkt erst nach einem Neustart ganz (Hooks beim Start): %s", changed.c_str());
            }
        }
        lfsp_weather::Reload();
        for (const char * alias : { "roofopen", "roofclose", "window" })
        {
            QueueSound(std::string("close ") + alias);
        }
        g_soundsOpen = false; // beim nächsten Bild mit den neuen Dateien öffnen
        g_tpgStyles.clear();  // geänderte .tpg neu lesen
        ++g_configGeneration;
        Log("INI: neu geladen (Nr. %d). Schalter, die Hooks oder Speicher brauchen, gelten erst nach einem Neustart",
            g_configGeneration);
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
    constexpr std::size_t kCarCamElem = 0x10E4;
    constexpr std::uintptr_t kCamElemVtable = 0x5B4228; // CCameraElem: +8 Position, +0x78 Typ, +0x7C setzt Kamera

    using CamTickFn  = void (__cdecl *)();
    using CamViewFn  = void (__cdecl *)(int player, float * out, int mirror);
    using CamCycleFn = void (__cdecl *)(int player);
    using CamSetFn   = void (__cdecl *)(int player, int type);
    using DirectorFn = void (__cdecl *)(int apply);
    using ApplyElemFn = void (__cdecl *)(int elem);
    using FirstElemFn = unsigned (__cdecl *)();
    using TransposeFn = void (__cdecl *)(const float * src, float * dst);
    using VecMatFn    = void (__cdecl *)(int count, const float * vec, const float * mat, float * out);
    using SetRotFn    = void (__thiscall *)(float * matrix, const float * rot);
    using SetPosFn    = void (__thiscall *)(float * matrix, const float * pos);

    CamTickFn  g_origCamTick = nullptr;
    CamViewFn  g_origCamView = nullptr;
    CamCycleFn g_origCamCycle = nullptr;

    bool g_cineActive = false;
    int g_cineLastElem = -1;
    bool g_actionOn = true;
    DWORD g_camLogTick = 0;

    struct ActionState
    {
        bool valid = false;
        LARGE_INTEGER last = {};
        float carPos[3] = {};
        float fwd[3] = {};
        float vel[3] = {};
        float sampleAge = 0.0f;   // Sekunden seit der letzten Änderung der Fahrzeugdaten
        float accFwd = 0.0f;      // Längsbeschleunigung m/s² (geglättet)
        float accUp = 0.0f;
        float accUpSlow = 0.0f;
        float bump = 0.0f;        // Unebenheit (Hochpass der Vertikalbeschleunigung)
        float lat = 0.0f;         // Querbeschleunigung m/s², + = Rechtskurve
        float side = 0.0f, look = 0.0f, pull = 0.0f, fov = 0.0f, roll = 0.0f;
        float sideV = 0.0f, lookV = 0.0f, rollV = 0.0f; // Geschwindigkeiten der Kurven-Federn
        float latSlow = 0.0f;     // träge Querbeschleunigung, Differenz = Anstoß beim Einlenken
        float latBuild = 0.0f;    // allmählich aufgebaute Querbeschleunigung (ActionBuildUp)
        float impact = 0.0f;      // Stoß-Wackeln, klingt ab
        float springY = 0.0f, springV = 0.0f; // nachschwingende Höhe der Kamera
        float shakeAmpS = 0.0f;   // geglätteter Ausschlag des Wackelns auf unebenem Grund
        float shakeT = 0.0f;
        float wallCorr[3] = {};   // Verschiebung durch die Wandprüfung (geglättet beim Lösen)
        bool wallHit = false;
    } g_act;

    float Dot(const float * a, const float * b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    unsigned char * CamState(int player)
    {
        return reinterpret_cast<unsigned char *>(kCamState + static_cast<std::size_t>(player) * 0x10C);
    }

    short CamType(int player)
    {
        return At<short>(CamState(player), 0xBC);
    }

    bool InRace()
    {
        return !InFrontend() && *reinterpret_cast<int *>(kGameMode) < 2;
    }

    int VectorCount(std::uintptr_t global)
    {
        const auto * v = *reinterpret_cast<int **>(global);
        return v ? (v[1] - v[0]) / 4 : 0;
    }

    unsigned char * PlayerCar()
    {
        const int index = *reinterpret_cast<int *>(kPlayerIndex);
        if (index < 0 || index >= *reinterpret_cast<int *>(kCarCount))
        {
            return nullptr;
        }
        return reinterpret_cast<unsigned char **>(kCars)[index];
    }

    // Regisseur der Wiederholung im Rennen: folgt dem Spielerauto; apply = 0 merkt nur die Zonen.
    void RunDirector(bool apply)
    {
        int & follow = *reinterpret_cast<int *>(kFollowIndex);
        const int saved = follow;
        follow = *reinterpret_cast<int *>(kPlayerIndex);
        reinterpret_cast<DirectorFn>(kCamDirector)(apply ? 1 : 0);
        follow = saved;
    }

    void EnterCinematic()
    {
        unsigned char * car = PlayerCar();
        const int elems = VectorCount(kCamElems);
        if (!car || elems <= 0 || VectorCount(kCamTriggers) <= 0)
        {
            Log("Kamera: Cinematic nicht moeglich (Auto %p, %d Kameras, %d Trigger)", car, elems,
                VectorCount(kCamTriggers));
            return;
        }
        RunDirector(false);
        // Zonen-Kamera, wenn sie eine Streckenkamera setzt und nah ist; sonst die nächste Streckenkamera (v6l blieb
        // bis zur ersten Zone auf der Verfolgerkamera, car + 0x10E4 ist zu Rennbeginn 0)
        const float * carPos = &At<float>(car, kCarPos);
        // [0x628168] -> vector { Anfang, Ende, Kapazität } (wie Trk_ScnGetCamera); v6n las den Vektor selbst als Liste
        auto * const * list = *reinterpret_cast<unsigned char * const * const *>(*reinterpret_cast<std::uintptr_t *>(kCamElems));
        auto distance2 = [&](int i) {
            unsigned char * e = list[i];
            if (!e || At<std::uintptr_t>(e, 0) != kCamElemVtable || At<int>(e, 0x7C) == 0)
            {
                return -1.0f; // kein CCameraElem oder setzt keine Kamera
            }
            const float d[3] = { At<float>(e, 8) - carPos[0], At<float>(e, 0xC) - carPos[1], At<float>(e, 0x10) - carPos[2] };
            return Dot(d, d);
        };
        int elem = At<int>(car, kCarCamElem);
        if (elem < 0 || elem >= elems || distance2(elem) < 0.0f || distance2(elem) > 250.0f * 250.0f)
        {
            int best = -1;
            float bestD = 0.0f;
            for (int i = 0; i < elems; ++i)
            {
                const float d = distance2(i);
                if (d >= 0.0f && (best < 0 || d < bestD))
                {
                    best = i;
                    bestD = d;
                }
            }
            elem = best >= 0 ? best : static_cast<int>(reinterpret_cast<FirstElemFn>(kCamFirstElem)());
            At<int>(car, kCarCamElem) = elem;
        }
        g_cineActive = true;
        g_cineLastElem = elem;
        reinterpret_cast<ApplyElemFn>(kCamApplyElem)(elem);
        Log("Kamera: Cinematic an, Streckenkamera %d von %d (Typ %d), %d Trigger", elem, elems, CamType(0),
            VectorCount(kCamTriggers));
    }

    void LeaveCinematic(bool restore)
    {
        g_cineActive = false;
        if (restore)
        {
            // zurück auf die Ansicht des aktuellen Platzes der Kamerataste (Liste je Kamera ab 0x658294, Abstand 0x580)
            const int slot = At<short>(CamState(0), 0xBE) & 3;
            reinterpret_cast<CamSetFn>(kCamSet)(0, *reinterpret_cast<short *>(CarAddr(kCamList) + slot * 4));
        }
        Log("Kamera: Cinematic aus, Typ %d", CamType(0));
    }

    void __cdecl HookCamCycle(int player)
    {
        if (player == 0 && InRace())
        {
            if (g_cineActive)
            {
                LeaveCinematic(false); // das Spiel schaltet gleich auf den nächsten Platz (3 -> 0)
            }
            else if (g_cineInCycle && (At<short>(CamState(0), 0xBE) & 3) == 3 &&
                     (At<unsigned char>(CamState(0), 0xC0) & 0x80) == 0)
            {
                EnterCinematic();
                if (g_cineActive)
                {
                    return; // Platz bleibt 3, der nächste Druck geht auf Platz 0
                }
            }
        }
        g_origCamCycle(player);
        g_act.valid = false;
    }

    void __cdecl HookCamTick()
    {
        g_origCamTick();
        if (!InRace())
        {
            g_cineActive = false;
            return;
        }
        if (g_cineKey && KeyPressed(g_cineKey, g_cineKeyDown))
        {
            if (g_cineActive)
            {
                LeaveCinematic(true);
            }
            else
            {
                EnterCinematic();
            }
        }
        if (g_actionKey && KeyPressed(g_actionKey, g_actionKeyDown))
        {
            g_actionOn = !g_actionOn;
            g_act.valid = false;
            Log("Kamera: Action %s", g_actionOn ? "an" : "aus");
        }
        if (g_cineActive)
        {
            RunDirector(true); // wechselt die Streckenkamera, sobald das Auto in eine neue Zone fährt
            unsigned char * car = PlayerCar();
            if (car && At<int>(car, kCarCamElem) != g_cineLastElem)
            {
                g_cineLastElem = At<int>(car, kCarCamElem);
                Log("Kamera: Cinematic wechselt auf Streckenkamera %d (Typ %d)", g_cineLastElem, CamType(0));
            }
        }
        else if (g_cineInCycle || g_cineKey)
        {
            RunDirector(false); // Zonen mitführen, damit Cinematic sofort die passende Kamera hat
        }
    }

    // Glättung unabhängig von der Bildrate: nähert value in tau Sekunden an target an.
    void Smooth(float & value, float target, float tau, float dt)
    {
        value += (target - value) * (1.0f - std::exp(-dt / std::fmax(tau, 1e-3f)));
    }

    // Gedämpfte Feder (w in rad/s, zeta < 1 schwingt über), halbimplizit.
    void Spring(float & value, float & speed, float target, float w, float zeta, float dt)
    {
        speed += (w * w * (target - value) - 2.0f * zeta * w * speed) * dt;
        value += speed * dt;
    }

    // Dreht v um die senkrechte Weltachse; sin/cos des Winkels.
    void Yaw(float * v, float s, float c)
    {
        const float x = v[0];
        const float z = v[2];
        v[0] = x * c + z * s;
        v[2] = -x * s + z * c;
    }

    // Rest der View wie am Ende von Game_CamView neu aufbauen (nach Änderung von Position/Drehung in out)
    void RebuildView(float * out)
    {
        reinterpret_cast<TransposeFn>(0x532A00)(out + 3, out + 0xF);
        std::memcpy(out + 0x18, out + 0xF, 9 * sizeof(float));
        reinterpret_cast<SetRotFn>(0x466280)(out + 0x21, out + 3);
        reinterpret_cast<SetPosFn>(0x466220)(out + 0x21, out);
        const float negPos[3] = { -out[0], -out[1], -out[2] };
        reinterpret_cast<VecMatFn>(0x532A40)(1, negPos, out + 0xF, out + 0xC);
    }

    // Motorgeräusch (doc/FENSTER-VERDECK.md §5a): Snd_EngineVoiceOut(Platz, Lautstärke, Tonhöhe, ...) gibt den Motorton
    // aus; in der Innenansicht des eigenen Autos hebt LFSP die Lautstärke bei offenem Verdeck/offenen Fenstern an.
    using EngineVoiceFn = void (__cdecl *)(int, int, int, int, int, int, int, int);
    EngineVoiceFn g_origEngineVoice = nullptr;
    DWORD g_engineLogTick = 0;

    void __cdecl HookEngineVoice(int slot, int volume, int pitch, int a4, int a5, int a6, int a7, int a8)
    {
        if (slot == 0 && volume > 0 && InRace() && !g_cineActive && CamType(0) <= 1)
        {
            unsigned char * car = *reinterpret_cast<unsigned char **>(kCamState);
            void * model = car ? At<void *>(car, 0x74C) : nullptr;
            const auto it = model ? g_models.find(model) : g_models.end();
            if (it != g_models.end())
            {
                const ModelState & st = it->second;
                const float max = SlotMax(model, kAnimSlotRoof);
                const float roof =
                    max > 0.0f ? std::fmin(std::fmax(SlotValue(model, kAnimSlotRoof) / max, 0.0f), 1.0f) : 0.0f;
                float win = st.windowsOpen ? 1.0f : 0.0f;
                if (st.shiftApplied > 0.0f && g_windowDepth > 0.0f)
                {
                    win = std::fmin(st.shiftApplied / g_windowDepth, 1.0f);
                }
                const float gain = 1.0f + roof * g_engineRoofBoost + win * g_engineWindowBoost;
                const int boosted = std::min(127, static_cast<int>(volume * gain + 0.5f));
                const DWORD tick = GetTickCount();
                if (g_measure && tick - g_engineLogTick >= 1000)
                {
                    g_engineLogTick = tick;
                    Log("Motor: Verdeck %.2f, Fenster %.2f -> Lautstaerke %d -> %d", roof, win, volume, boosted);
                }
                volume = boosted;
            }
        }
        g_origEngineVoice(slot, volume, pitch, a4, a5, a6, a7, a8);
    }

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
    CamListenerFn g_origCamListener = nullptr;
    DWORD g_tvSoundLogTick = 0;

    // Cinematic: alle Kameras des Regisseurs. Wiederholung: nur die reinen Streckentypen, die Verfolger bleiben normal.
    bool UsesTrackCamSound(short type)
    {
        if (type == 12)
        {
            return true;
        }
        if (g_cineActive)
        {
            return type >= 2;
        }
        return *reinterpret_cast<int *>(kGameMode) >= 2 && type >= 8 && type <= 11;
    }

    void __cdecl HookCamListener(int player, float * out, int * motion)
    {
        g_origCamListener(player, out, motion);
        unsigned char * cam = CamState(player);
        unsigned char * car = At<unsigned char *>(cam, 0);
        const short type = At<short>(cam, 0xBC);
        if (g_tvSoundDist <= 0.0f || !car || !UsesTrackCamSound(type))
        {
            return;
        }
        const float * carPos = &At<float>(car, kCarPos);
        const float d[3] = { out[0] - carPos[0], out[1] - carPos[1], out[2] - carPos[2] };
        const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (dist < 0.01f)
        {
            return; // keine Richtung zum Auto
        }
        const float k = g_tvSoundDist / dist;
        for (int i = 0; i < 3; ++i)
        {
            out[i] = carPos[i] + d[i] * k;
        }
        const DWORD tick = GetTickCount();
        if (g_measure && tick - g_tvSoundLogTick >= 1000)
        {
            g_tvSoundLogTick = tick;
            Log("Ton: Kamera Typ %d, %.1f m vom Auto, Hoerer auf %.1f m", type, dist, g_tvSoundDist);
        }
    }

    // ---- Freecam (Testzwecke): ersetzt Position und Drehung der fertigen Kamera ----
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
    } g_free;

    constexpr std::uintptr_t kGameWindow = 0x6B7BF8; // HWND des Spiels
    // Fenster, deren Prozedur LFSP ersetzt hat, mit der Prozedur davor. Legt das Spiel (oder ein Wrapper) das Fenster
    // neu an, steht an kGameWindow ein anderes HWND; das wird dann ebenfalls umgestellt (bis v9u nur das erste).
    struct SubclassedWindow
    {
        HWND window;
        WNDPROC orig;
    };
    SubclassedWindow g_wndProcs[4] = {};

    WNDPROC OrigWndProc(HWND window)
    {
        for (const auto & w : g_wndProcs)
        {
            if (w.window == window)
            {
                return w.orig;
            }
        }
        return nullptr;
    }
    volatile LONG g_freeWheel = 0;

    // ---- Menükamera (doc/KAMERA.md §6) ----
    // Das Frontend zeichnet seinen 3D-Raum (Garage = Hauptmenü, Händler, Streckenwahl …) in FE_DrawDebugInfo mit der
    // View FRONT_END + 0xFC. Deren Kamerablock (+0xB8, Aufbau wie bei Game_ViewSetRotation/-Position) setzt das Spiel
    // im Menü nicht je Bild; LFSP schreibt dort die eigene Kamera hinein. Rechte Maustaste halten: Maus = Blick,
    // Tasten wie bei der Freecam (Numpad 8/5/4/6 vor/zurück/seitlich, 9/3 hoch/runter, 7/1 und / * Blick), Mausrad
    // vor/zurück; Umschalt schnell, Strg langsam. Losgelassen bleibt die Kamera stehen. Numpad 0, mittlere Maustaste
    // oder ein neuer 3D-Raum: zurück zur Kamera des Spiels.
    constexpr std::uintptr_t kFeDraw = 0x4D2F30;
    constexpr std::size_t kFeRoom = 0xE8;  // aktiver 3D-Raum (FE3DRoom), 0 = keiner
    constexpr std::size_t kFeView = 0xFC;  // View des 3D-Raums
    constexpr std::size_t kViewCam = 0xB8; // Kamerablock: +0 Drehung transponiert, +0x24 Verschiebung, +0x30 Drehung
                                           // (Zeilen rechts, oben, vorn), +0x54 Lage

    struct MenuCamState
    {
        bool dragging = false; // rechte Maustaste gehalten
        bool active = false;   // eigene Kamera im Kamerablock
        bool reset = false;    // mittlere Maustaste
        POINT anchor = {};     // Mauszeiger beim Drücken (Bildschirm), bleibt während des Ziehens dort
        void * view = nullptr;
        void * room = nullptr;
        void * screen = nullptr; // aktuelles Menü (FeScreen)
        float saved[24] = {};  // Kamerablock des Spiels
        float pos[3] = {};
        float yaw = 0.0f;      // Grad, um die Welt-Hochachse
        float pitch = 0.0f;    // Grad
        float sideSign = 1.0f; // Zeile 0 des Spiels · berechnetes Rechts
        float vel[3] = {};     // geglättete Bewegung, m/s
        LARGE_INTEGER last = {};
    } g_menu;
    volatile LONG g_menuWheel = 0;

    unsigned char * FeApp()
    {
        return *reinterpret_cast<unsigned char **>(kFeGlobal);
    }

    // Ziehen beginnen/beenden: Mauszeiger unsichtbar, im Fenster gehalten und am Ende an die Stelle des Drückens
    void MenuCamDrag(bool on)
    {
        if (on == g_menu.dragging)
        {
            return;
        }
        g_menu.dragging = on; // vor ReleaseCapture: WM_CAPTURECHANGED kommt sofort zurück
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (on)
        {
            GetCursorPos(&g_menu.anchor);
            InterlockedExchange(&g_menuWheel, 0);
            if (window)
            {
                SetCapture(window);
                RECT rc = {};
                GetClientRect(window, &rc);
                MapWindowPoints(window, nullptr, reinterpret_cast<POINT *>(&rc), 2);
                ClipCursor(&rc);
            }
            ShowCursor(FALSE);
        }
        else
        {
            ClipCursor(nullptr);
            if (window && GetCapture() == window)
            {
                ReleaseCapture();
            }
            SetCursorPos(g_menu.anchor.x, g_menu.anchor.y);
            ShowCursor(TRUE);
        }
    }

    // Nachrichten im Menü mit 3D-Raum; true = verwerfen (das Menü sieht rechte und mittlere Maustaste nie,
    // während des Ziehens auch keine Mausbewegung, kein Rad und keine Tastendrücke)
    bool MenuCamMessage(UINT message, WPARAM wparam)
    {
        unsigned char * app = FeApp();
        if (!app || !At<void *>(app, kFeRoom))
        {
            MenuCamDrag(false);
            return false;
        }
        switch (message)
        {
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            MenuCamDrag(true);
            return true;
        case WM_RBUTTONUP:
            MenuCamDrag(false);
            return true;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
            g_menu.reset = true;
            return true;
        case WM_MBUTTONUP:
            return true;
        case WM_CAPTURECHANGED:
        case WM_KILLFOCUS:
            MenuCamDrag(false);
            return false;
        case WM_ACTIVATEAPP:
            if (!wparam)
            {
                MenuCamDrag(false);
            }
            return false;
        default:
            break;
        }
        if (!g_menu.dragging)
        {
            return false;
        }
        if (message == WM_MOUSEWHEEL)
        {
            InterlockedExchangeAdd(&g_menuWheel, static_cast<short>(HIWORD(wparam)));
            return true;
        }
        // Tastenloslassen geht durch, sonst bliebe eine vor dem Ziehen gedrückte Taste im Menü hängen
        return (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || message == WM_KEYDOWN || message == WM_CHAR;
    }

    // Fensterprozedur des Spiels: in der Freecam erreicht die Maus das Spiel nicht (HUD verschieben, Rechtsklick =
    // Pausenmenü); das Mausrad ändert das Tempo. Im Menü die Nachrichten der Menükamera.
    LRESULT CALLBACK GameWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    {
        const WNDPROC orig = OrigWndProc(window);
        // Freecam und Menükamera gelten nur für das aktuelle Spielfenster; ein älteres, noch lebendes Fenster bekommt
        // seine Nachrichten unverändert.
        if (window == *reinterpret_cast<HWND *>(kGameWindow))
        {
            if (g_menuCam && !g_free.on && MenuCamMessage(message, wparam))
            {
                return 0;
            }
            if (g_free.on && message >= WM_MOUSEFIRST && message <= WM_MOUSELAST)
            {
                if (message == WM_MOUSEWHEEL)
                {
                    InterlockedExchangeAdd(&g_freeWheel, static_cast<short>(HIWORD(wparam)));
                }
                return 0;
            }
            if (g_free.on && message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT)
            {
                SetCursor(nullptr);
                return TRUE;
            }
        }
        return orig ? CallWindowProcA(orig, window, message, wparam, lparam)
                    : DefWindowProcA(window, message, wparam, lparam);
    }

    void InstallGameWndProc()
    {
        static HWND failed = nullptr; // nicht jedes Bild neu versuchen (und loggen), wenn es einmal scheiterte
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (!window || window == failed)
        {
            return;
        }
        // Jedes Fenster höchstens einmal umstellen, auch wenn dort inzwischen eine andere Prozedur steht: hat sich ein
        // anderes Modul (dx11z, SDL, DDrawCompat) danach eingehängt, ruft dessen Prozedur GameWndProc auf; ein zweites
        // Umstellen ergäbe eine Schleife GameWndProc -> fremde Prozedur -> GameWndProc.
        if (OrigWndProc(window))
        {
            return;
        }
        // Platz eines Fensters, das es nicht mehr gibt, wiederverwenden
        SubclassedWindow * slot = nullptr;
        for (auto & w : g_wndProcs)
        {
            if (!w.window || !IsWindow(w.window))
            {
                slot = &w;
                break;
            }
        }
        if (!slot)
        {
            return; // vier Fenster umgestellt und alle noch da: nichts weiter
        }
        // Erst eintragen, dann umstellen: schon die erste Nachricht an GameWndProc findet die alte Prozedur.
        // GetWindowLongPtrA liefert sie in derselben Form, in der SetWindowLongPtrA sie danach zurückgibt.
        slot->window = window;
        slot->orig = reinterpret_cast<WNDPROC>(GetWindowLongPtrA(window, GWLP_WNDPROC));
        const auto previous = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&GameWndProc)));
        if (!previous)
        {
            slot->window = nullptr;
            slot->orig = nullptr;
            failed = window;
        }
        else
        {
            slot->orig = previous;
        }
        Log("Kamera: Fensterprozedur (Freecam/Menuekamera) fuer Fenster %p %s", static_cast<void *>(window),
            previous ? "aktiv" : "fehlgeschlagen");
    }

    // Maus einfangen (unsichtbar, im Fenster gehalten) bzw. freigeben
    void FreeCamCapture(bool on)
    {
        if (on == g_free.captured)
        {
            return;
        }
        g_free.captured = on;
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (on && window)
        {
            RECT rc = {};
            GetClientRect(window, &rc);
            MapWindowPoints(window, nullptr, reinterpret_cast<POINT *>(&rc), 2);
            ClipCursor(&rc);
            SetCursorPos((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
            SetCursor(nullptr);
        }
        else
        {
            ClipCursor(nullptr);
        }
    }

    bool KeyHeld(int vk)
    {
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    // Dreht die Zeilen a und b in ihrer Ebene: a -> a·c + b·s
    void RotatePair(float * a, float * b, float s, float c)
    {
        for (int i = 0; i < 3; ++i)
        {
            const float x = a[i];
            const float y = b[i];
            a[i] = x * c + y * s;
            b[i] = y * c - x * s;
        }
    }

    void FreeCamView(float * out, unsigned char * view)
    {
        FreeCamState & f = g_free;
        LARGE_INTEGER now = {};
        LARGE_INTEGER freq = {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        if (!f.valid)
        {
            f.valid = true;
            f.last = now;
            std::memcpy(f.pos, out, sizeof(f.pos));
            std::memcpy(f.rot, out + 3, sizeof(f.rot));
            unsigned char * car = *reinterpret_cast<unsigned char **>(kCamState);
            f.sideSign = car && Dot(f.rot, &At<float>(car, kCarRight)) < 0.0f ? -1.0f : 1.0f;
            std::memset(f.vel, 0, sizeof(f.vel));
            if (view)
            {
                f.fov = g_freeFov;
            }
            InterlockedExchange(&g_freeWheel, 0);
            Log("Kamera: Freecam an bei %.1f %.1f %.1f", f.pos[0], f.pos[1], f.pos[2]);
        }
        const float dt =
            std::fmin(0.1f, static_cast<float>(now.QuadPart - f.last.QuadPart) / static_cast<float>(freq.QuadPart));
        f.last = now;

        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        const bool active = pid == GetCurrentProcessId();
        FreeCamCapture(active); // Alt+Tab gibt die Maus frei
        if (active && dt > 0.0f)
        {
            float * right = f.rot;
            float * up = f.rot + 3;
            float * fwd = f.rot + 6;
            // Numpad 0: zurück an die Kamera des Spiels
            static bool resetDown = false;
            if (KeyPressed(VK_NUMPAD0, resetDown))
            {
                f.valid = false;
                return;
            }
            // Blick: Gieren um die senkrechte Weltachse, Nicken um die Kamera-Querachse
            float yaw = 0.0f;   // Grad, + = nach rechts
            float pitch = 0.0f; // Grad, + = nach oben
            const float turn = 90.0f * dt;
            yaw += (KeyHeld(VK_MULTIPLY) ? turn : 0.0f) - (KeyHeld(VK_DIVIDE) ? turn : 0.0f);
            pitch += (KeyHeld(VK_NUMPAD7) ? turn : 0.0f) - (KeyHeld(VK_NUMPAD1) ? turn : 0.0f);
            // Maus ohne Taste: Abstand zur Fenstermitte, danach zurück in die Mitte
            if (const HWND window = *reinterpret_cast<HWND *>(kGameWindow))
            {
                RECT rc = {};
                GetClientRect(window, &rc);
                POINT center = { (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2 };
                ClientToScreen(window, &center);
                POINT cursor = {};
                GetCursorPos(&cursor);
                yaw += (cursor.x - center.x) * g_freeMouse;
                pitch -= (cursor.y - center.y) * g_freeMouse;
                SetCursorPos(center.x, center.y);
            }
            // Mausrad: Tempo je Raste × 1,25; Numpad + / -: FOV
            const LONG wheel = InterlockedExchange(&g_freeWheel, 0);
            if (wheel != 0)
            {
                f.speedScale = std::fmax(0.02f, std::fmin(f.speedScale * std::pow(1.25f, wheel / 120.0f), 50.0f));
                Log("Kamera: Freecam Tempo %.1f m/s", g_freeSpeed * f.speedScale);
            }
            f.fov += ((KeyHeld(VK_SUBTRACT) ? 30.0f : 0.0f) - (KeyHeld(VK_ADD) ? 30.0f : 0.0f)) * dt;
            f.fov = std::fmax(10.0f, std::fmin(f.fov, 150.0f));
            if (yaw != 0.0f)
            {
                // Richtung so, dass "vorn" zum tatsächlichen Rechts wandert (Händigkeit der Engine unbekannt)
                float probe[3] = { fwd[0], fwd[1], fwd[2] };
                const float a = yaw * 0.0174533f;
                Yaw(probe, std::sin(a), std::cos(a));
                const float d[3] = { probe[0] - fwd[0], probe[1] - fwd[1], probe[2] - fwd[2] };
                const float sign = Dot(d, right) * f.sideSign * yaw > 0.0f ? 1.0f : -1.0f;
                const float sa = std::sin(a * sign);
                const float ca = std::cos(a * sign);
                for (int row = 0; row < 3; ++row)
                {
                    Yaw(f.rot + row * 3, sa, ca);
                }
            }
            if (pitch != 0.0f)
            {
                // nicht über die Senkrechte hinaus nicken
                const float cur = std::asin(std::fmax(-1.0f, std::fmin(fwd[1], 1.0f))) * 57.2958f;
                const float next = std::fmax(-89.0f, std::fmin(cur + pitch, 89.0f));
                const float a = (next - cur) * 0.0174533f;
                RotatePair(fwd, up, std::sin(a), std::cos(a));
            }
            float speed = g_freeSpeed * f.speedScale;
            if (KeyHeld(VK_SHIFT))
            {
                speed *= g_freeFast;
            }
            if (KeyHeld(VK_CONTROL))
            {
                speed *= 0.2f;
            }
            const float mf = (KeyHeld(VK_NUMPAD8) ? 1.0f : 0.0f) -
                             (KeyHeld(VK_NUMPAD5) || KeyHeld(VK_NUMPAD2) ? 1.0f : 0.0f);
            const float ms = ((KeyHeld(VK_NUMPAD6) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD4) ? 1.0f : 0.0f)) * f.sideSign;
            const float mu = (KeyHeld(VK_NUMPAD9) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD3) ? 1.0f : 0.0f);
            // weich anfahren und abbremsen (0,12 s)
            for (int i = 0; i < 3; ++i)
            {
                const float target = (fwd[i] * mf + right[i] * ms + (i == 1 ? mu : 0.0f)) * speed;
                Smooth(f.vel[i], target, 0.12f, dt);
                f.pos[i] += f.vel[i] * dt;
            }
        }

        std::memcpy(out, f.pos, sizeof(f.pos));
        std::memcpy(out + 3, f.rot, sizeof(f.rot));
        RebuildView(out);
        if (view)
        {
            At<float>(view, 0x130) = f.fov * 0.5f;
        }
        const DWORD tick = GetTickCount();
        if (g_measure && tick - g_camLogTick >= 1000)
        {
            g_camLogTick = tick;
            Log("Kamera: Freecam %.1f %.1f %.1f, vorn %.2f %.2f %.2f", f.pos[0], f.pos[1], f.pos[2], f.rot[6],
                f.rot[7], f.rot[8]);
        }
    }

    // Drehscheibe im Menü: FECar3DControl::Update dreht das Auto nach der Zeit (Sys_TimerGetTicks an 0x4C086C), die
    // Räume drehen Licht/Schatten (FESpinning3DRoom 0x4EA0AE) bzw. die Bühne des Händlers (0x4E8CF5) mit. Diese drei
    // Aufrufe holen die Zeit hier: solange die Menükamera aktiv ist, steht sie still, danach läuft sie ohne Sprung
    // weiter.
    constexpr std::uintptr_t kTimerNow = 0x6B7C7C; // Zeit des Spiels (Sys_TimerGetTicks liest nur diesen Wert)
    bool g_spinStopped = false;
    int g_spinFrozen = 0; // Drehzeit beim Anhalten
    int g_spinOffset = 0; // insgesamt angehaltene Zeit

    int __cdecl MenuSpinTime()
    {
        const int now = *reinterpret_cast<int *>(kTimerNow);
        const bool stop = g_menu.active && g_menuCamStopSpin;
        if (stop && !g_spinStopped)
        {
            g_spinStopped = true;
            g_spinFrozen = now - g_spinOffset;
        }
        else if (!stop && g_spinStopped)
        {
            g_spinStopped = false;
            g_spinOffset = now - g_spinFrozen;
        }
        return stop ? g_spinFrozen : now - g_spinOffset;
    }

    // Ersatz für CALL Sys_TimerGetTicks: das Original ändert nur EAX
    __declspec(naked) void MenuSpinTimeDetour()
    {
        __asm
        {
            push ecx
            push edx
            call MenuSpinTime
            pop edx
            pop ecx
            ret
        }
    }

    // Aktuelles Menü der untersten Ebene (FRONT_END + 0xD8: vector der Ebenen, Ebene +0 = aktuelles Menü);
    // Dialoge liegen in eigenen Ebenen darüber
    void * FeScreen(unsigned char * app)
    {
        const auto * layers = At<std::uintptr_t *>(app, 0xD8); // {Anfang, Ende, Kapazität}
        if (!layers || layers[0] == layers[1])
        {
            return nullptr;
        }
        const auto * layer = *reinterpret_cast<std::uintptr_t **>(layers[0]);
        return layer ? reinterpret_cast<void *>(layer[0]) : nullptr;
    }

    // Je Bild vor dem Zeichnen des Menüs: Kamerablock der Menü-View setzen
    void MenuCamFrame(unsigned char * app)
    {
        MenuCamState & m = g_menu;
        unsigned char * view = At<unsigned char *>(app, kFeView);
        void * room = At<void *>(app, kFeRoom);
        // derselbe Raum bleibt über mehrere Menüs bestehen (👤: Kamera blieb beim Menüwechsel stehen)
        void * screen = g_menuCamKeep ? nullptr : FeScreen(app);
        float * cam = view ? reinterpret_cast<float *>(view + kViewCam) : nullptr;
        // Numpad 0: zurück zur Kamera des Spiels (wie bei der Freecam)
        static bool resetDown = false;
        if (KeyPressed(VK_NUMPAD0, resetDown) && m.active)
        {
            m.reset = true;
        }
        if (view != m.view || room != m.room || screen != m.screen || m.reset)
        {
            if (m.active && view == m.view && cam)
            {
                std::memcpy(cam, m.saved, sizeof(m.saved));
                Log("Menuekamera: zurueck zur Kamera des Spiels (%s)",
                    m.reset ? "Numpad 0 / mittlere Maustaste" : room != m.room ? "neuer 3D-Raum" : "anderes Menue");
            }
            m.active = false;
            m.reset = false;
            m.view = view;
            m.room = room;
            m.screen = screen;
        }
        if (!cam || !room)
        {
            MenuCamDrag(false);
            return;
        }
        InstallGameWndProc();

        LARGE_INTEGER now = {};
        LARGE_INTEGER freq = {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        const float dt = m.last.QuadPart ? std::fmin(0.1f, static_cast<float>(now.QuadPart - m.last.QuadPart) /
                                                                static_cast<float>(freq.QuadPart))
                                         : 0.0f;
        m.last = now;

        if (m.dragging)
        {
            // Loslassen verpasst (Nachricht ging woanders hin) oder Alt+Tab
            HWND fg = GetForegroundWindow();
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            if (pid != GetCurrentProcessId() || !KeyHeld(VK_RBUTTON))
            {
                MenuCamDrag(false);
            }
        }
        if (m.dragging && !m.active)
        {
            // Start an der Kamera des Spiels (im Menü sonst fest: Lage 0, Blick +z)
            std::memcpy(m.saved, cam, sizeof(m.saved));
            std::memcpy(m.pos, cam + 0x15, sizeof(m.pos));
            const float * right = cam + 0xC;
            const float * fwd = cam + 0x12;
            m.yaw = std::atan2(fwd[0], fwd[2]) * 57.2958f;
            m.pitch = std::asin(std::fmax(-1.0f, std::fmin(fwd[1], 1.0f))) * 57.2958f;
            const float a = m.yaw * 0.0174533f;
            const float r[3] = { std::cos(a), 0.0f, -std::sin(a) };
            m.sideSign = Dot(right, r) < 0.0f ? -1.0f : 1.0f;
            std::memset(m.vel, 0, sizeof(m.vel));
            m.active = true;
            Log("Menuekamera an bei %.2f %.2f %.2f, Blick %.1f / %.1f Grad, Seite %.0f", m.pos[0], m.pos[1], m.pos[2],
                m.yaw, m.pitch, m.sideSign);
        }
        if (!m.active)
        {
            return;
        }

        float mf = 0.0f; // vor
        float ms = 0.0f; // rechts
        float mu = 0.0f; // hoch
        float step = 0.0f; // Mausrad: Sprung nach vorn, m
        float speed = g_menuCamSpeed;
        if (m.dragging)
        {
            POINT cursor = {};
            GetCursorPos(&cursor);
            // Blick: Maus, dazu Numpad / * links/rechts und 7/1 hoch/runter mit 90 Grad/s wie bei der Freecam
            const float turn = 90.0f * dt;
            const float keyYaw = (KeyHeld(VK_MULTIPLY) ? turn : 0.0f) - (KeyHeld(VK_DIVIDE) ? turn : 0.0f);
            const float keyPitch = (KeyHeld(VK_NUMPAD7) ? turn : 0.0f) - (KeyHeld(VK_NUMPAD1) ? turn : 0.0f);
            m.yaw += ((cursor.x - m.anchor.x) * g_menuCamMouse + keyYaw) * m.sideSign;
            m.pitch = std::fmax(-89.0f, std::fmin(m.pitch - (cursor.y - m.anchor.y) * std::fabs(g_menuCamMouse) +
                                                      keyPitch, 89.0f));
            if (cursor.x != m.anchor.x || cursor.y != m.anchor.y)
            {
                SetCursorPos(m.anchor.x, m.anchor.y);
            }
            if (KeyHeld(VK_SHIFT))
            {
                speed *= 4.0f;
            }
            if (KeyHeld(VK_CONTROL))
            {
                speed *= 0.2f;
            }
            // Bewegung wie bei der Freecam
            mf = (KeyHeld(VK_NUMPAD8) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD5) || KeyHeld(VK_NUMPAD2) ? 1.0f : 0.0f);
            ms = (KeyHeld(VK_NUMPAD6) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD4) ? 1.0f : 0.0f);
            mu = (KeyHeld(VK_NUMPAD9) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD3) ? 1.0f : 0.0f);
            step = InterlockedExchange(&g_menuWheel, 0) / 120.0f * speed * 0.15f;
        }

        const float a = m.yaw * 0.0174533f;
        const float p = m.pitch * 0.0174533f;
        const float fwd[3] = { std::sin(a) * std::cos(p), std::sin(p), std::cos(a) * std::cos(p) };
        const float right[3] = { std::cos(a), 0.0f, -std::sin(a) };
        const float up[3] = { fwd[1] * right[2] - fwd[2] * right[1], fwd[2] * right[0] - fwd[0] * right[2],
                              fwd[0] * right[1] - fwd[1] * right[0] };
        // weich anfahren und abbremsen (0,12 s), nach dem Loslassen gleitet die Kamera aus
        for (int i = 0; i < 3; ++i)
        {
            const float target = (fwd[i] * mf + right[i] * ms + (i == 1 ? mu : 0.0f)) * speed;
            Smooth(m.vel[i], target, 0.12f, dt);
            m.pos[i] += m.vel[i] * dt + fwd[i] * step;
        }

        float rot[9] = {};
        for (int i = 0; i < 3; ++i)
        {
            rot[i] = right[i] * m.sideSign;
            rot[3 + i] = up[i];
            rot[6 + i] = fwd[i];
        }
        reinterpret_cast<SetRotFn>(0x466280)(cam, rot);
        reinterpret_cast<SetPosFn>(0x466220)(cam, m.pos);
        const DWORD tick = GetTickCount();
        if (g_measure && m.dragging && tick - g_camLogTick >= 1000)
        {
            g_camLogTick = tick;
            Log("Menuekamera %.2f %.2f %.2f, Blick %.1f / %.1f Grad", m.pos[0], m.pos[1], m.pos[2], m.yaw, m.pitch);
        }
    }

    using FeDrawFn = void (__fastcall *)(void *);
    FeDrawFn g_origFeDraw = nullptr;

    void __fastcall HookFeDraw(void * app)
    {
        if (app)
        {
            MenuCamFrame(static_cast<unsigned char *>(app));
        }
        g_origFeDraw(app);
    }

    void __cdecl HookCamView(int player, float * out, int mirror)
    {
        g_origCamView(player, out, mirror);
        if (player != 0 || mirror == 1)
        {
            return; // Rückspiegel und zweiter Spieler bleiben wie im Spiel
        }
        if (g_freeKey && !InFrontend() && KeyPressed(g_freeKey, g_freeKeyDown))
        {
            g_free.on = !g_free.on;
            g_free.valid = false;
            g_act.valid = false;
            if (g_free.on)
            {
                InstallGameWndProc();
                g_free.speedScale = 1.0f;
            }
            else
            {
                FreeCamCapture(false);
                Log("Kamera: Freecam aus");
            }
        }
        if (g_free.on && InFrontend())
        {
            g_free.on = false;
            g_free.valid = false;
            FreeCamCapture(false);
        }
        if (g_free.on)
        {
            unsigned char * view = nullptr;
            if (const auto frame = *reinterpret_cast<unsigned char **>(kFrameViews))
            {
                view = At<unsigned char *>(frame, 4);
            }
            FreeCamView(out, view);
            return;
        }
        unsigned char * car = *reinterpret_cast<unsigned char **>(kCamState);
        unsigned char * view = nullptr;
        if (const auto frame = *reinterpret_cast<unsigned char **>(kFrameViews))
        {
            view = At<unsigned char *>(frame, 4);
        }
        // Cockpit-FOV (Innenansichten BumperCam/BumperCam2): view + 0x130 = halber Winkel, das Spiel nimmt 37,5
        // fester Wert, kein Zuwachs mit dem Tempo (👤: der gehört nur zur Action-Kamera)
        if (g_cockpitFov > 0.0f && view && car && !g_cineActive && InRace() && CamType(0) <= 1)
        {
            At<float>(view, 0x130) = g_cockpitFov * 0.5f;
        }
        // Mindest-FOV für Außenansichten: der Zoom der Streckenkameras (Game_CamTrackZoom) verengt das FOV
        // mit dem Abstand ohne Untergrenze; gilt auch in der Wiederholung (daher nicht InRace()).
        // (Heranfahren an das Auto statt weiterem FOV wurde getestet und verworfen, 👤.)
        if (g_replayMinFov > 0.0f && view && car && !InFrontend() && CamType(0) > 1)
        {
            const float half = At<float>(view, 0x130);
            const float minHalf = g_replayMinFov * 0.5f;
            if (half > 0.1f && half < minHalf)
            {
                const DWORD tick = GetTickCount();
                if (g_measure && tick - g_fovLogTick >= 1000)
                {
                    g_fovLogTick = tick;
                    Log("MinFov: Typ %d, FOV/2 %.2f -> %.2f, Near %.2f", CamType(0), half, minHalf,
                        At<float>(view, 0x18));
                }
                At<float>(view, 0x130) = minHalf;
                // Near-Plane: der Zoom schiebt sie mit (37,5 - FOV/2) / (FOV/2) weit nach vorn (Game_CamTrackZoom,
                // view + 0x18); bei bis zu ~12 m schnitt sie das herangefahrene Auto und die Straße ab (👤 Screenshot).
                // Hier denselben Wert wie das Spiel für das Mindest-FOV nehmen, dann Game_ViewApplyNear wie das
                // Original.
                const float nearPlane = minHalf < 37.5f ? std::fmax((37.5f - minHalf) / minHalf, 0.2f) : 0.5f;
                if (At<float>(view, 0x18) > nearPlane)
                {
                    At<float>(view, 0x18) = nearPlane;
                    reinterpret_cast<void (__fastcall *)(void *)>(0x4670F0)(view);
                }
            }
        }
        if (!g_action || !g_actionOn || g_cineActive || !InRace() || !car ||
            (g_actionCams & (1u << (CamType(0) & 31))) == 0)
        {
            g_act.valid = false;
            return;
        }
        ActionState & s = g_act;
        LARGE_INTEGER now = {};
        LARGE_INTEGER freq = {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        const float * pos = &At<float>(car, kCarPos);
        const float * vel = &At<float>(car, kCarVel);
        const float * right = &At<float>(car, kCarRight);
        const float * fwd = &At<float>(car, kCarFwd);
        if (!s.valid)
        {
            s = ActionState();
            s.valid = true;
            s.last = now;
            std::memcpy(s.carPos, pos, sizeof(s.carPos));
            std::memcpy(s.fwd, fwd, sizeof(s.fwd));
            std::memcpy(s.vel, vel, sizeof(s.vel));
            s.springY = pos[1];
            s.springV = vel[1];
            return;
        }
        const float dt = std::fmin(0.1f, static_cast<float>(now.QuadPart - s.last.QuadPart) / static_cast<float>(freq.QuadPart));
        s.last = now;
        if (dt <= 0.0f)
        {
            return;
        }

        // Fahrzeugdaten ändern sich nur mit dem Simulationstakt; Ableitungen nur bei neuen Werten bilden.
        s.sampleAge += dt;
        if (std::memcmp(s.carPos, pos, sizeof(s.carPos)) != 0)
        {
            const float h = std::fmax(s.sampleAge, 1e-3f);
            float dv[3] = { (vel[0] - s.vel[0]) / h, (vel[1] - s.vel[1]) / h, (vel[2] - s.vel[2]) / h };
            float df[3] = { fwd[0] - s.fwd[0], fwd[1] - s.fwd[1], fwd[2] - s.fwd[2] };
            const float yawRate = Dot(df, right) / h; // + = Rechtskurve
            const float vFwd = Dot(vel, fwd);
            Smooth(s.accFwd, Dot(dv, fwd), 0.12f, h);
            Smooth(s.accUp, dv[1], 0.04f, h);
            Smooth(s.accUpSlow, dv[1], 0.4f, h);
            Smooth(s.lat, vFwd * yawRate, 0.15f, h);
            Smooth(s.bump, std::fabs(s.accUp - s.accUpSlow), 0.25f, h);
            // Stoß (Aufprall, Landung): Geschwindigkeitssprung zwischen zwei Simulationswerten. v6o teilte durch die
            // Zeit seit dem letzten neuen Wert; das machte Rauschen im Stand und beim Bremsen zum Stoß (👤 "immer beim
            // Bremsen, auch langsam"). Vollbremsung ≈ 0,2 m/s je Schritt, Aufprall/Landung mehrere m/s.
            const float jump2 = (pos[0] - s.carPos[0]) * (pos[0] - s.carPos[0]) + (pos[2] - s.carPos[2]) * (pos[2] - s.carPos[2]);
            if (jump2 > 20.0f * 20.0f)
            {
                s.valid = false; // Auto versetzt (Neustart nach Unfall): nicht als Stoß werten, Federn neu
                return;
            }
            const float dvel[3] = { vel[0] - s.vel[0], vel[1] - s.vel[1], vel[2] - s.vel[2] };
            const float hitDv = std::sqrt(Dot(dvel, dvel));
            if (hitDv > 3.0f)
            {
                if (s.impact < 0.05f)
                {
                    Log("Kamera: Stoss %.1f m/s bei %.1f m/s", hitDv, std::sqrt(Dot(vel, vel)));
                }
                s.impact = std::fmax(s.impact, std::fmin((hitDv - 3.0f) / 9.0f, 1.0f));
            }
            std::memcpy(s.carPos, pos, sizeof(s.carPos));
            std::memcpy(s.fwd, fwd, sizeof(s.fwd));
            std::memcpy(s.vel, vel, sizeof(s.vel));
            s.sampleAge = 0.0f;
        }
        const float speed = std::sqrt(Dot(vel, vel));

        // 1 Kurve: Kamera nach außen, Auto bleibt zur Kurveninnenseite im Bild, Blick leicht in die Kurve, leichtes
        // Rollen zur Innenseite. Unterdämpfte Federn: beim Einlenken nimmt die Kamera den Schwung mit (Anstoß aus der
        // Änderung der Querbeschleunigung), schwingt etwas über und folgt dann ruhig der Kurve.
        const float latN = std::fmax(-1.0f, std::fmin(s.lat / 9.81f, 1.0f)); // 1 g = voll
        Smooth(s.latSlow, latN, 0.5f, dt);
        // v6p fühlte sich gummiartig an (👤): Anstoß 0,6 auch beim Aufrichten (zielte über die Mitte hinaus) und
        // Dämpfung 0,5. Seit v6q: Anstoß 0,3 nur beim Einlenken (Querbeschleunigung nimmt zu), Dämpfung 0,7;
        // zurück zur Mitte ohne Überschwingen (kritisch gedämpft; 2,2 rad/s, seit v7y 2,7 rad/s, 👤: etwas schneller).
        // v6r: Mit der Tastatur springt die Querbeschleunigung fast sofort auf ihren Wert (👤: Einlenken zu heftig).
        // Der Effekt baut sich deshalb über ActionBuildUp auf, wird also mit längerem Lenken stärker; Abbau 0,5 s (bis v7x 0,6 s).
        const bool turningIn = latN * (latN - s.latSlow) > 0.0f;
        const bool building = std::fabs(latN) > std::fabs(s.latBuild) && latN * s.latBuild >= 0.0f;
        Smooth(s.latBuild, latN, building ? g_actBuildUp : 0.5f, dt);
        const float kick = turningIn ? 0.3f * g_actOvershoot : 0.0f;
        const float latT = std::fmax(-1.3f, std::fmin(s.latBuild + (latN - s.latSlow) * kick, 1.3f));
        const float zetaIn = std::fmax(0.35f, std::fmin(1.0f - 0.3f * g_actOvershoot, 1.0f));
        auto turnSpring = [&](float & value, float & speed, float target) {
            const bool back = std::fabs(target) < std::fabs(value);
            Spring(value, speed, target, back ? 2.7f : 4.0f, back ? 1.0f : zetaIn, dt);
        };
        // v6s: mit dem Tempo etwas stärker (ab 10 m/s, voll bei 60 m/s)
        const float speedN = std::fmax(0.0f, std::fmin((speed - 10.0f) / 50.0f, 1.0f));
        const float boost = 1.0f + g_actSpeedBoost * speedN;
        turnSpring(s.side, s.sideV, -latT * g_actSide * boost);
        turnSpring(s.look, s.lookV, latT * g_actLook * boost);
        turnSpring(s.roll, s.rollV, latT * g_actRoll * boost);
        // 2 Bremsen/Aufprall: heranrücken (schnell hin, langsam zurück)
        const float brakeN = std::fmax(0.0f, std::fmin((-s.accFwd - 2.0f) / 10.0f, 1.0f));
        const float pullTarget = brakeN * g_actBrake;
        Smooth(s.pull, pullTarget, pullTarget > s.pull ? 0.15f : 0.6f, dt);
        // 3 Sprünge/Kuppen: Kamerahöhe als gedämpfte Feder hinter dem Auto her. Die Feder folgt auch der
        // Steiggeschwindigkeit des Autos, gleichmäßige Steigungen ergeben also keinen Versatz (v6l hing bergauf
        // bis 0,8 m tiefer); sie schwingt nur bei Änderungen (Kuppe, Absprung, Landung). Nach unten nur wenig,
        // damit der Blick nach vorn frei bleibt.
        // v6y: Die Fahrzeughöhe ändert sich nur im Simulationstakt. Gegen die gestufte Höhe gerechnet sprang der
        // Versatz je Schritt um Steiggeschwindigkeit × Schrittzeit (👤: Zittern ab ≈ 200 km/h, bei hohen FPS wie
        // Unschärfe). Deshalb zwischen den Schritten mit der Steiggeschwindigkeit fortschreiben.
        const float yNow = pos[1] + vel[1] * std::fmin(s.sampleAge, 0.05f);
        const float w = 7.0f;
        const float zeta = std::fmax(0.25f, std::fmin(0.85f - 0.3f * g_actOvershoot, 1.0f));
        s.springV += (w * w * (yNow - s.springY) + 2.0f * zeta * w * (vel[1] - s.springV)) * dt;
        s.springY += s.springV * dt;
        const float bounce = std::fmax(-0.25f, std::fmin((s.springY - yNow) * g_actBounce, 0.8f)) + g_actHeight;
        // 4 FOV: weiter mit der Geschwindigkeit, ab 8 m/s, voll bei 60 m/s (v6l–v6r linear bis 70 m/s, 👤 zu wenig)
        Smooth(s.fov, std::fmax(0.0f, std::fmin((speed - 8.0f) / 52.0f, 1.0f)) * g_actFov, 0.8f, dt);
        // 5 Wackeln auf unebenem Grund (Offroad, Randsteine)
        s.shakeT += dt;
        // v6y: erst über einer Schwelle (Rauschen der Fahrdaten wächst mit dem Tempo), Ausschlag geglättet, 4–7 Hz
        // statt 7–13 Hz (👤: Zittern offroad, bei hohen FPS wie Unschärfe)
        Smooth(s.shakeAmpS, std::fmax(0.0f, std::fmin((s.bump - 4.0f) / 36.0f, 1.0f)) * 0.04f * g_actShake, 0.3f, dt);
        const float shakeAmp = s.shakeAmpS;
        // 6 Stoß bei Aufprall und Landung: kräftiger, langsamer und schnell abklingend
        s.impact *= std::exp(-dt / 0.35f);
        const float hit = s.impact * g_actImpact;
        const float shakeX = shakeAmp * (std::sin(s.shakeT * 41.0f) * 0.6f + std::sin(s.shakeT * 26.0f + 1.3f) * 0.4f) +
                             hit * 0.12f * (std::sin(s.shakeT * 47.0f + 0.4f) * 0.7f + std::sin(s.shakeT * 29.0f) * 0.3f);
        const float shakeY = shakeAmp * (std::sin(s.shakeT * 45.0f + 0.7f) * 0.6f + std::sin(s.shakeT * 29.0f) * 0.4f) +
                             hit * 0.12f * (std::sin(s.shakeT * 53.0f + 2.1f) * 0.7f + std::sin(s.shakeT * 31.0f + 1.0f) * 0.3f);
        const float rollDeg = s.roll + hit * 0.8f * std::sin(s.shakeT * 41.0f + 0.9f);

        float toCar[3] = { pos[0] - out[0], pos[1] - out[1], pos[2] - out[2] };
        const float dist = std::sqrt(Dot(toCar, toCar));
        if (dist > 0.5f)
        {
            const float pull = std::fmin(s.pull, dist - 1.5f > 0.0f ? dist - 1.5f : 0.0f) / dist;
            for (int i = 0; i < 3; ++i)
            {
                out[i] += toCar[i] * pull;
            }
        }
        out[0] += right[0] * (s.side + shakeX);
        out[1] += right[1] * (s.side + shakeX) + bounce + shakeY;
        out[2] += right[2] * (s.side + shakeX);

        // Blick in die Kurve: alle Zeilen der Drehung um die Hochachse drehen; Richtung so, dass "vorn" zur
        // Kurveninnenseite wandert (unabhängig von der Händigkeit der Engine).
        if (std::fabs(s.look) > 0.01f)
        {
            float probe[3] = { fwd[0], fwd[1], fwd[2] };
            const float a = s.look * 0.0174533f;
            Yaw(probe, std::sin(a), std::cos(a));
            const float sign = (Dot(probe, right) - Dot(fwd, right)) * s.look > 0.0f ? 1.0f : -1.0f;
            const float sa = std::sin(a * sign);
            const float ca = std::cos(a * sign);
            for (int row = 0; row < 3; ++row)
            {
                Yaw(out + 3 + row * 3, sa, ca);
            }
        }

        // Rollen: Zeile 0 (rechts) und Zeile 1 (oben) um die Blickachse drehen; Richtung so, dass "oben" zur
        // Kurveninnenseite kippt (Zeile 0 kann durch die Spiegel-Einstellung des Spiels umgedreht sein).
        if (std::fabs(rollDeg) > 0.01f)
        {
            float * r0 = out + 3;
            float * r1 = out + 6;
            // "oben" wandert um sin(a) · (Zeile 0 · rechts) nach rechts; gewünscht: nach rechts, wenn rollDeg > 0
            const float a = std::fabs(rollDeg) * 0.0174533f * (Dot(r0, right) * rollDeg >= 0.0f ? 1.0f : -1.0f);
            const float sa = std::sin(a);
            const float ca = std::cos(a);
            for (int i = 0; i < 3; ++i)
            {
                const float x = r0[i];
                const float y = r1[i];
                r0[i] = x * ca - y * sa;
                r1[i] = y * ca + x * sa;
            }
        }

        // Wände (doc/KAMERA.md §4): Game_CamView prüft nur die Position des Spiels; Seitversatz, Heranrücken und
        // Wackeln gingen danach durch Streckenwände (👤). Dieselben Prüfungen wie im Original noch einmal mit der neuen
        // Position: bei Kameraflag 0x10 Game_CamCollideEdges (Randlinien) und Game_CamCollideWorld (Wände; spiegelt die
        // Höhe, daher die Action-Höhe danach zurück; Game_CamGroundHeight meldet nie einen Treffer und entfällt), bei
        // Typ > 1 außer 12 Game_CamAvoidObjects (hebt nur an). Die Wand schiebt die Kamera sofort heraus; gibt sie die
        // Kamera frei, klingt die Verschiebung in 0,15 s ab, damit es an der Wand nicht flackert.
        if (g_actWallCheck && (At<unsigned char>(CamState(0), 0xC0) & 0x10) != 0)
        {
            const float wanted[3] = { out[0], out[1], out[2] };
            reinterpret_cast<void (__cdecl *)(int, float *)>(0x4649E0)(0, out);
            reinterpret_cast<char (__cdecl *)(int, float *)>(0x464500)(0, out);
            out[1] = wanted[1];
            const short type = CamType(0);
            if (type > 1 && type != 12)
            {
                reinterpret_cast<void (__cdecl *)(int, float *)>(0x464330)(0, out);
            }
            float corr[3] = { out[0] - wanted[0], out[1] - wanted[1], out[2] - wanted[2] };
            const bool wallNow = Dot(corr, corr) > 1e-6f;
            if (Dot(corr, corr) >= Dot(s.wallCorr, s.wallCorr))
            {
                std::memcpy(s.wallCorr, corr, sizeof(corr));
            }
            else
            {
                for (int i = 0; i < 3; ++i)
                {
                    Smooth(s.wallCorr[i], corr[i], 0.15f, dt);
                }
            }
            for (int i = 0; i < 3; ++i)
            {
                out[i] = wanted[i] + s.wallCorr[i];
            }
            if (wallNow != s.wallHit)
            {
                s.wallHit = wallNow;
                if (g_measure)
                {
                    Log("Kamera: Wand %s (Verschiebung %.2f %.2f %.2f)", wallNow ? "beruehrt" : "frei", corr[0], corr[1],
                        corr[2]);
                }
            }
        }

        RebuildView(out);
        if (view)
        {
            At<float>(view, 0x130) *= 1.0f + s.fov;
        }

        const DWORD tick = GetTickCount();
        if (g_measure && tick - g_camLogTick >= 1000)
        {
            g_camLogTick = tick;
            Log("Kamera: Typ %d v %.1f m/s, quer %.1f, laengs %.1f, Unebenheit %.1f -> seitlich %.2f, Blick %.1f, "
                "Rollen %.1f, heran %.2f, Hoehe %.2f, FOV +%.0f%%, Wackeln %.3f, Stoss %.2f",
                CamType(0), speed, s.lat, s.accFwd, s.bump, s.side, s.look, s.roll, s.pull, bounce, s.fov * 100.0f,
                shakeAmp, s.impact);
        }
    }

    // Menü-Listen scrollen (10.1, doc/MENU.md): seit v7s in nfs5_enhanced (LHedit, [Menu] in nfs5_enhanced.ini).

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

    // ---- Mehr als 9 Autos (12.4, VERKEHR.md §6.6) ----
    // Die Beschreibungen (0x65808C, 9 x 0x580) sind das Ende des Rennzustands 0x6573E8 (0x3E24 Byte). Der Block wird
    // gelöscht (2 x PUSH 0x3E24) und für Wiederholung/Neustart nach 0x5E9A20 kopiert (3 x sichern, 1 x zurück). Der
    // Rennzustand bleibt am Platz; an diesen Stellen gleicht LFSP die verlegten Beschreibungen ab: 0..8 mit dem alten
    // Bereich (damit die Kopie und damit Wiederholungsdateien die ersten 9 enthalten), 9.. mit einem Schattenpuffer.
    constexpr std::uint32_t kDescRegion = 7;           // Index von DESC in carlimit_table.h
    constexpr std::uintptr_t kDescOld = 0x65808C;
    constexpr std::uint32_t kDescSize = 0x580;
    std::uint8_t * g_descShadow = nullptr;

    std::uint32_t RegionNewSize(std::uint32_t r)
    {
        return kCarLimitRegionElem[r] * kCarLimitRegionFactor[r] * static_cast<std::uint32_t>(g_maxCars);
    }

    void __cdecl DescSave()
    {
        std::memcpy(reinterpret_cast<void *>(kDescOld), g_carLimitNew[kDescRegion], kGameCars * kDescSize);
        std::memcpy(g_descShadow, g_carLimitNew[kDescRegion] + kGameCars * kDescSize, (g_maxCars - kGameCars) * kDescSize);
    }

    void __cdecl DescRestore()
    {
        std::memcpy(g_carLimitNew[kDescRegion], reinterpret_cast<void *>(kDescOld), kGameCars * kDescSize);
        std::memcpy(g_carLimitNew[kDescRegion] + kGameCars * kDescSize, g_descShadow, (g_maxCars - kGameCars) * kDescSize);
    }

    void __cdecl DescClear()
    {
        std::memset(g_carLimitNew[kDescRegion], 0, static_cast<std::size_t>(g_maxCars) * kDescSize);
    }

    // Ersetzt MOV ECX,0xF89 vor REP MOVSD Rennzustand -> 0x5E9A20
    __declspec(naked) void DescSaveStub()
    {
        __asm {
            pushad
            pushfd
            call DescSave
            popfd
            popad
            mov ecx, 0xF89
            ret
        }
    }

    // Ersetzt MOV dword ptr [0x5E99FC],0 / REP MOVSD (0x5E9A20 -> Rennzustand, 0x413DC5) und gleicht danach ab
    __declspec(naked) void DescRestoreStub()
    {
        __asm {
            mov dword ptr ds:[0x5E99FC], 0
            rep movsd
            pushad
            pushfd
            call DescRestore
            popfd
            popad
            ret
        }
    }

    // Ersetzt PUSH 0x3E24 (Länge beim Löschen des Rennzustands): legt 0x3E24 unter die Rücksprungadresse
    __declspec(naked) void DescClearStub()
    {
        __asm {
            push dword ptr [esp]
            mov dword ptr [esp + 4], 0x3E24
            pushad
            pushfd
            call DescClear
            popfd
            popad
            ret
        }
    }

    // dx11z und nfs5_enhanced (Interpolation) holen die verlegte Liste über LfspCarList. Wer die alte Stelle 0x5E8B34
    // liest (tyresmoke.cpp, dx11z und nfs5_enhanced ohne den Export), findet dort die ersten 9 Einträge.
    // Nach jedem Eintrag (Sim_SortCarIntoLists, cdecl) spiegelt LFSP die ersten 9 der verlegten Liste dorthin zurück.
    using CarAddFn = void(__cdecl *)(int);
    CarAddFn g_origCarAdd = nullptr;

    void __cdecl HookCarAdd(int car)
    {
        g_origCarAdd(car);
        std::memcpy(reinterpret_cast<void *>(kCarList), g_carLimitNew[0], kGameCars * 4);
    }

    // Gespeicherte Wiederholungen: die Datei enthält nur die Rennzustands-Kopie mit 9 Beschreibungen. LFSP legt
    // die übrigen in lfsp_replays\<Prüfsumme der Kopie>.bin ab und lädt sie wieder (File_GameSaveQuiet schreibt,
    // Game_LoadReplayFile lädt nach 0x5E9A20). Fehlt die Datei bei mehr als 9 Autos, wird NUMCARS der Kopie auf 9
    // gekürzt; hat die Wiederholung mehr Autos als MaxCars jetzt erlaubt, auf MaxCars (auch bei MaxCars = 9, dann ohne
    // Datei). Hinter den Beschreibungen steht der Dateiname der Wiederholung; fehlt diese Datei, löscht LFSP die
    // Begleitdatei beim nächsten Speichern (CleanReplaySidecars).
    constexpr std::uintptr_t kReplayBuf = 0x5E9A20;
    constexpr std::uint32_t kRaceStateSize = 0x3E24;
    constexpr std::uint32_t kReplayNumCars = 0x658080 - 0x6573E8; // NUMCARS in der Rennzustands-Kopie
    using FileWriteFn = void(__cdecl *)(const char *, const void *, std::uint32_t);
    using ReplayLoadFn = void(__cdecl *)();
    FileWriteFn g_origFileWrite = nullptr;
    ReplayLoadFn g_origReplayLoad = nullptr;

    std::string ReplaySidecarDir()
    {
        return g_soundDir + "lfsp_replays\\";
    }

    std::string ReplaySidecar()
    {
        std::uint32_t h = 2166136261u; // FNV-1a über die Rennzustands-Kopie
        const auto * b = reinterpret_cast<const unsigned char *>(kReplayBuf);
        for (std::uint32_t i = 0; i < kRaceStateSize; ++i)
        {
            h = (h ^ b[i]) * 16777619u;
        }
        char name[32] = {};
        std::snprintf(name, sizeof(name), "%08X.bin", h);
        const std::string dir = ReplaySidecarDir();
        CreateDirectoryA(dir.c_str(), nullptr);
        return dir + name;
    }

    // Name der Wiederholung in der Begleitdatei: relativ zum Spielordner (g_soundDir, Ordner von lfsp.asi), wenn sie
    // darin liegt; so bleibt die Zuordnung, wenn der Spielordner verschoben wird. Sonst der volle Pfad.
    std::string ReplayNameForSidecar(const char * full)
    {
        const std::size_t n = g_soundDir.size();
        if (n > 0 && std::strlen(full) > n && _strnicmp(full, g_soundDir.c_str(), n) == 0)
        {
            return full + n;
        }
        return full;
    }

    // Gespeicherter Name -> Pfad: relative Namen (ab v9v) gelten ab dem Spielordner, volle (bis v9u) unverändert
    std::string ReplayPathFromSidecar(const std::string & stored)
    {
        const bool absolute = (stored.size() > 1 && stored[1] == ':') || stored.rfind("\\\\", 0) == 0;
        return absolute ? stored : g_soundDir + stored;
    }

    // Gibt es den Ordner, in dem die Wiederholung lag? Fehlt er (Spielordner verschoben, Laufwerk weg), lässt sich nicht
    // sagen, ob die Wiederholung gelöscht wurde: die Begleitdatei bleibt dann.
    bool ReplayFolderExists(const std::string & path)
    {
        const std::size_t slash = path.find_last_of("\\/");
        if (slash == std::string::npos)
        {
            return false;
        }
        const DWORD attr = GetFileAttributesA(path.substr(0, slash).c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    // Begleitdateien, deren Wiederholung nicht mehr existiert, löschen. Dateien ohne Namen (vor v8a) bleiben, ebenso
    // solche, deren Ordner fehlt (ReplayFolderExists).
    void CleanReplaySidecars()
    {
        const std::string dir = ReplaySidecarDir();
        WIN32_FIND_DATAA fd = {};
        HANDLE find = FindFirstFileA((dir + "*.bin").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE)
        {
            return;
        }
        int removed = 0;
        do
        {
            const std::string path = dir + fd.cFileName;
            FILE * f = std::fopen(path.c_str(), "rb");
            if (!f)
            {
                continue;
            }
            std::uint32_t head[2] = {};
            std::string replay;
            if (std::fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x5053464Cu && head[1] > kGameCars &&
                head[1] <= 16 && std::fseek(f, static_cast<long>((head[1] - kGameCars) * kDescSize), SEEK_CUR) == 0)
            {
                std::uint32_t len = 0;
                if (std::fread(&len, sizeof(len), 1, f) == 1 && len > 0 && len < MAX_PATH)
                {
                    replay.resize(len);
                    if (std::fread(&replay[0], 1, len, f) != len)
                    {
                        replay.clear();
                    }
                }
            }
            std::fclose(f);
            const std::string replayPath = replay.empty() ? std::string() : ReplayPathFromSidecar(replay);
            if (!replayPath.empty() && GetFileAttributesA(replayPath.c_str()) == INVALID_FILE_ATTRIBUTES &&
                ReplayFolderExists(replayPath) && DeleteFileA(path.c_str()))
            {
                ++removed;
                Log("Autos: Begleitdatei %s geloescht, Wiederholung '%s' gibt es nicht mehr", path.c_str(),
                    replayPath.c_str());
            }
        } while (FindNextFileA(find, &fd));
        FindClose(find);
        if (removed)
        {
            Log("Autos: %d alte Begleitdateien in %s geloescht", removed, dir.c_str());
        }
    }

    void __cdecl HookFileWrite(const char * name, const void * data, std::uint32_t size)
    {
        g_origFileWrite(name, data, size);
        if (reinterpret_cast<std::uintptr_t>(data) != kReplayBuf || !g_descShadow)
        {
            return;
        }
        // Mit höchstens 9 Autos steht alles in der Wiederholung selbst; HookReplayLoad liest dann keine Begleitdatei
        const int numCars = *reinterpret_cast<const int *>(kReplayBuf + kReplayNumCars);
        if (numCars <= kGameCars)
        {
            CleanReplaySidecars();
            return;
        }
        const std::string path = ReplaySidecar();
        if (FILE * f = std::fopen(path.c_str(), "wb"))
        {
            const std::uint32_t head[2] = { 0x5053464Cu /* LFSP */, static_cast<std::uint32_t>(g_maxCars) };
            std::fwrite(head, sizeof(head), 1, f);
            std::fwrite(g_descShadow, kDescSize, g_maxCars - kGameCars, f);
            // Name der Wiederholung (für CleanReplaySidecars); ältere LFSP lesen nur bis zu den Beschreibungen
            char full[MAX_PATH] = {};
            const DWORD n = name ? GetFullPathNameA(name, MAX_PATH, full, nullptr) : 0;
            const std::string stored = n > 0 && n < MAX_PATH ? ReplayNameForSidecar(full) : std::string();
            const std::uint32_t len = static_cast<std::uint32_t>(stored.size());
            std::fwrite(&len, sizeof(len), 1, f);
            std::fwrite(stored.data(), 1, len, f);
            std::fclose(f);
            Log("Autos: Wiederholung '%s' gespeichert, Beschreibungen ab Auto 10 in %s", name ? name : "", path.c_str());
        }
        CleanReplaySidecars();
    }

    void __cdecl HookReplayLoad()
    {
        g_origReplayLoad();
        auto & numCars = *reinterpret_cast<int *>(kReplayBuf + kReplayNumCars);
        if (numCars <= kGameCars)
        {
            return;
        }
        if (!g_descShadow)
        {
            // MaxCars = 9: die Tabellen haben nur 9 Plätze, eine größere Wiederholung liefe über ihr Ende
            Log("Autos: Wiederholung mit %d Autos, MaxCars 9 -> gekuerzt auf 9", numCars);
            numCars = kGameCars;
            return;
        }
        const std::string path = ReplaySidecar(); // Prüfsumme vor dem Kürzen (wie beim Speichern)
        std::uint32_t head[2] = {};
        FILE * f = std::fopen(path.c_str(), "rb");
        const bool ok = f && std::fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x5053464Cu &&
                        static_cast<int>(head[1]) >= numCars && head[1] <= 16;
        if (ok)
        {
            // Mehr Autos als MaxCars jetzt erlaubt: die ersten MaxCars laden
            const int load = numCars < g_maxCars ? numCars : g_maxCars;
            const int stored = static_cast<int>(head[1]) - kGameCars;
            const int want = load - kGameCars;
            std::memset(g_descShadow, 0, (g_maxCars - kGameCars) * kDescSize);
            std::fread(g_descShadow, kDescSize, want < stored ? want : stored, f);
            Log("Autos: Wiederholung mit %d Autos, %d geladen (MaxCars %d), Beschreibungen aus %s", numCars, load,
                g_maxCars, path.c_str());
            numCars = load;
        }
        else
        {
            Log("Autos: Wiederholung mit %d Autos ohne passende %s, gekuerzt auf 9", numCars, path.c_str());
            numCars = kGameCars;
        }
        if (f)
        {
            std::fclose(f);
        }
    }

    // Anfang von Game_LoadReplayFile (0x4146F0), Hook-Stelle von HookReplayLoad
    constexpr unsigned char kReplayLoadBytes[] = { 0x83, 0xEC, 0x54, 0xA1, 0x60, 0xB3, 0x65, 0x00 };

    // Nach InstallCarLimit, mit jedem MaxCars: Begleitdatei laden (MaxCars > 9) bzw. eine mit mehr Autos
    // gespeicherte Wiederholung kürzen (HookReplayLoad)
    void InstallReplayGuard()
    {
        InstallHook("Autos Wiederholung laden", 0x4146F0, kReplayLoadBytes, sizeof(kReplayLoadBytes),
                    reinterpret_cast<void *>(&HookReplayLoad), reinterpret_cast<void **>(&g_origReplayLoad));
    }

    struct CarLimitCode
    {
        std::uintptr_t at;
        unsigned char expected[12];
        std::uint32_t size;
        void * stub;     // nullptr: nur Direktwert ersetzen (value)
        int value;       // neuer Wert für imm8/imm32 bei stub == nullptr
        std::uint32_t immOffset;
        std::uint32_t immSize;
    };

    void InstallCarLimit()
    {
        if (g_maxCars <= kGameCars)
        {
            return;
        }
        const CarLimitCode code[] = {
            // Menü: Summe aller Autos höchstens 9 (kRaceSetup)
            { 0x4ED389, { 0x83, 0xF9, 0x09 }, 3, nullptr, g_maxCars, 2, 1 },
            { 0x4ED38E, { 0xB8, 0x09, 0x00, 0x00, 0x00 }, 5, nullptr, g_maxCars, 1, 4 },
            // Ton je Auto 0x6563C8: Löschlänge 8 Dwords
            { 0x4A876E, { 0xB9, 0x08, 0x00, 0x00, 0x00 }, 5, nullptr, g_maxCars, 1, 4 },
            // Pool der KI-Zustände (AI_StatePoolClear/AI_StatePoolClear2): Löschlänge 10 Belegt-Flags
            { 0x40B491, { 0xB9, 0x0A, 0x00, 0x00, 0x00 }, 5, nullptr, 2 * g_maxCars, 1, 4 },
            { 0x40B4B1, { 0xB9, 0x0A, 0x00, 0x00, 0x00 }, 5, nullptr, 2 * g_maxCars, 1, 4 },
            // Beschreibungen: sichern, zurückholen, löschen
            { 0x413E7A, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x413FF1, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x414687, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x413DC5, { 0xC7, 0x05, 0xFC, 0x99, 0x5E, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF3, 0xA5 }, 12,
              reinterpret_cast<void *>(&DescRestoreStub), 0, 0, 0 },
            { 0x4B4DAA, { 0x68, 0x24, 0x3E, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescClearStub), 0, 0, 0 },
            { 0x4B6AB3, { 0x68, 0x24, 0x3E, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescClearStub), 0, 0, 0 },
        };

        // 1. Alles prüfen, bevor etwas geschrieben wird
        int bad = 0;
        for (const auto & site : kCarLimitSites)
        {
            if (*reinterpret_cast<const std::uint32_t *>(site.site) != site.value)
            {
                if (bad++ < 5)
                {
                    Log("Autos: Stelle %08X hat %08X statt %08X", site.site,
                        *reinterpret_cast<const std::uint32_t *>(site.site), site.value);
                }
            }
        }
        for (const auto & c : code)
        {
            if (std::memcmp(reinterpret_cast<const void *>(c.at), c.expected, c.size) != 0)
            {
                Log("Autos: Code %08X passt nicht", static_cast<unsigned>(c.at));
                ++bad;
            }
        }
        // Die Hooks aus Schritt 3 ebenso: ohne sie liefe MaxCars ohne Begleitdateien der Wiederholungen und ohne
        // Spiegel der Liste an 0x5E8B34 (Leser der alten Stelle).
        static const unsigned char kCarAddBytes[] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C };
        static const unsigned char kFileWriteBytes[] = { 0x8B, 0x44, 0x24, 0x04, 0x81, 0xEC, 0x04, 0x01, 0x00, 0x00 };
        struct HookSite
        {
            std::uintptr_t at;
            const unsigned char * bytes;
            std::size_t size;
        };
        const HookSite hookSites[] = {
            { 0x59E170, kFileWriteBytes, sizeof(kFileWriteBytes) },
            { 0x4146F0, kReplayLoadBytes, sizeof(kReplayLoadBytes) },
            { 0x40F160, kCarAddBytes, sizeof(kCarAddBytes) },
        };
        for (const auto & h : hookSites)
        {
            if (std::memcmp(reinterpret_cast<const void *>(h.at), h.bytes, h.size) != 0)
            {
                Log("Autos: Hook-Stelle %08X passt nicht", static_cast<unsigned>(h.at));
                ++bad;
            }
        }
        if (bad)
        {
            Log("Autos: %d Abweichungen, MaxCars bleibt 9 (nichts geändert)", bad);
            g_maxCars = kGameCars;
            return;
        }

        // 2. Neuen Speicher anlegen und bisherigen Inhalt übernehmen
        g_descShadow = static_cast<std::uint8_t *>(VirtualAlloc(nullptr, (g_maxCars - kGameCars) * kDescSize,
                                                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!g_descShadow)
        {
            Log("Autos: kein Speicher fuer den Schattenpuffer, MaxCars bleibt 9");
            g_maxCars = kGameCars;
            return;
        }
        for (std::uint32_t r = 0; r < kCarLimitRegionCount; ++r)
        {
            const std::uint32_t oldSize = kCarLimitRegionEnd[r] - kCarLimitRegionStart[r];
            const std::uint32_t newSize = RegionNewSize(r);
            auto * mem = static_cast<std::uint8_t *>(VirtualAlloc(nullptr, newSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            if (!mem)
            {
                Log("Autos: kein Speicher, MaxCars bleibt 9");
                g_maxCars = kGameCars;
                for (std::uint32_t k = 0; k < r; ++k)
                {
                    VirtualFree(g_carLimitNew[k], 0, MEM_RELEASE);
                    g_carLimitNew[k] = nullptr;
                }
                VirtualFree(g_descShadow, 0, MEM_RELEASE);
                g_descShadow = nullptr;
                return;
            }
            std::memcpy(mem, reinterpret_cast<const void *>(kCarLimitRegionStart[r]), oldSize < newSize ? oldSize : newSize);
            g_carLimitNew[r] = mem;
        }
        // 3. Code umschreiben
        auto write = [](std::uintptr_t at, const void * bytes, std::size_t size)
        {
            DWORD old = 0;
            VirtualProtect(reinterpret_cast<void *>(at), size, PAGE_EXECUTE_READWRITE, &old);
            std::memcpy(reinterpret_cast<void *>(at), bytes, size);
            VirtualProtect(reinterpret_cast<void *>(at), size, old, &old);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(at), size);
        };
        for (const auto & site : kCarLimitSites)
        {
            // Schleifenende (CMP reg,Ende): neues Ende; sonst gleicher Abstand zum Anfang des zugeordneten Bereichs.
            // Der Abstand kann negativ sein (gefaltete Basis, z. B. [ESI*4 + Liste - 0x48] im Ton, VERKEHR.md §6.7).
            const auto base = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(g_carLimitNew[site.region]));
            const std::uint32_t value = site.end ? base + RegionNewSize(site.region)
                                                 : base + (site.value - kCarLimitRegionStart[site.region]);
            write(site.site, &value, 4);
        }
        for (const auto & c : code)
        {
            if (c.stub)
            {
                unsigned char call[12];
                std::memset(call, 0x90, sizeof(call));
                call[0] = 0xE8;
                const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(c.stub) - (c.at + 5));
                std::memcpy(call + 1, &rel, 4);
                write(c.at, call, c.size);
            }
            else if (c.immSize == 1)
            {
                const auto v = static_cast<unsigned char>(c.value);
                write(c.at + c.immOffset, &v, 1);
            }
            else
            {
                write(c.at + c.immOffset, &c.value, 4);
            }
        }

        InstallHook("Autos Wiederholung speichern", 0x59E170, kFileWriteBytes, sizeof(kFileWriteBytes),
                    reinterpret_cast<void *>(&HookFileWrite), reinterpret_cast<void **>(&g_origFileWrite));
        // Game_LoadReplayFile hakt InstallReplayGuard ein (auch mit MaxCars = 9)
        InstallHook("Autos Liste spiegeln", 0x40F160, kCarAddBytes, sizeof(kCarAddBytes),
                    reinterpret_cast<void *>(&HookCarAdd), reinterpret_cast<void **>(&g_origCarAdd));

        // 4. Befehlstabelle des Menüs (0x5D1E40…): schon eingetragene Adressen der Beschreibungen umrechnen
        int table = 0;
        for (std::uintptr_t at = 0x5D1E40; at < 0x5D4000; at += 4)
        {
            auto & v = *reinterpret_cast<std::uint32_t *>(at);
            if (v >= kCarLimitRegionStart[kDescRegion] && v < kCarLimitRegionEnd[kDescRegion])
            {
                v = static_cast<std::uint32_t>(CarAddr(v));
                ++table;
            }
        }
        Log("Autos: MaxCars %d aktiv, %u Code-Stellen, %u Sonderstellen, %d Tabelleneinträge umgerechnet", g_maxCars,
            static_cast<unsigned>(sizeof(kCarLimitSites) / sizeof(kCarLimitSites[0])),
            static_cast<unsigned>(sizeof(code) / sizeof(code[0])), table);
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

    // B29: Wasser-Gischt der Autos (System WTSP in GameData/Render/carpart.dat) ist im Original hellblau
    // (color.0 = 0x38599BD0, color.1 = 0x1C5A9ABC, ARGB). R_LoadParticleFiles 0x455570 (fastcall, ecx = Halter der
    // Map Tag -> Definition) liest particle.dat und carpart.dat in eine Map: map = *halter = {Kopf, Anzahl},
    // Kopf = *map, Wurzel = Kopf + 4 (vgl. das Leeren am Anfang: R_ParticleTreeA_EraseSubtree(*(*map + 4)), map[1] = 0),
    // Knoten +8 links, +0xC rechts (leer = 0), +0x10 Tag, ab +0x14 die 124 Byte der Definition (Farben +0x6C/+0x70).
    // Nach dem Laden ersetzt LFSP dort das RGB, Alpha bleibt; nur wenn noch die Originalwerte stehen.
    constexpr std::uintptr_t kLoadParticles = 0x455570;
    constexpr std::uint32_t kSprayTag = 0x50535457; // WTSP
    using LoadParticlesFn = void (__fastcall *)(void *);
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

    // ---- Auspuffrauch bei Motorschaden (doc/knowledge.md) ----
    // Jedes Auto hat einen Partikel-Satz (R3DCarParticle__Ctor, car + 0x704) mit 11 fest verdrahteten Emittern
    // (Reifenrauch, Funken, Wasser, Staub). Er wird je Bild in R3DCarParticle__Update gefüllt und in eine Menge
    // eingetragen; Car_ParticlesDrawAll zeichnet (vtable +4), Car_ParticlesTickAll rechnet weiter (vtable +8) und leert
    // die Menge. LFSP legt je Satz einen zwölften Emitter mit dem System "VehicleExhaust" aus
    // GameData/Render/particle.dat (Tag VEXH) an und hängt ihn an dieselben drei Stellen. Motorschaden =
    // kEngineDamage(car), 0..300 (Leistung x (1 - Schaden / 300)). Dazu Abgasdampf ohne Schaden (Wunsch 2026-12-07):
    // leicht im Stand (Leerlauf, ausgeblendet bis kIdleFade m/s), dauerhaft bei Regen, mehr bei Schnee (kalte Luft, das
    // Wasser im Abgas kondensiert). Regen/Schnee 0..1 aus
    // [Wet] (vor der Abdeckung), sonst aus dem Himmel des Spiels. Das System ist hellgrau (particle.ini color.0..2
    // 0x30AAAAAA/0x648C8C8C/0x696969), passt also auch als Dampf. Die Stärken addieren sich zum Schadensrauch.
    constexpr std::uintptr_t kPartSetUpdate = 0x43EF80; // thiscall(set, char an), ret 4
    constexpr std::uintptr_t kPartSetDtor   = 0x43EF20; // thiscall(set, flags), ret 4
    constexpr std::uintptr_t kPartDrawAll   = 0x43F6E0;
    constexpr std::uintptr_t kPartTickAll   = 0x43F660;
    constexpr std::uintptr_t kEmitterCtor   = 0x454250; // thiscall(emitter, 0, record, prime), ret 0xC
    constexpr std::uintptr_t kEngineDamage  = 0x4938A0; // cdecl(car) -> float
    constexpr std::uint32_t kExhaustTag     = 0x48584556; // VEXH
    constexpr float kIdleFade = 2.0f;                   // m/s, ab hier kein Standdampf mehr (geschätzt)

    // Dampf ohne Schaden aus Wetter und Stand (Stärke wie ExhaustSmokeMin/Max)
    // cold = Kälte 0..1 für das Aussehen (Regen zählt halb, Schnee ganz).
    float ExhaustSteam(const unsigned char * car, float * cold)
    {
        float rain = 0.0f;
        float snow = 0.0f;
        float state[8] = {};
        if (lfsp_weather::WeatherState(state))
        {
            rain = state[0];
            snow = state[1];
        }
        else if (void * sky = reinterpret_cast<void *(__cdecl *)()>(kSkyCurrent)())
        {
            rain = reinterpret_cast<float (__fastcall *)(void *)>(kSkyRain)(sky);
            snow = reinterpret_cast<float (__fastcall *)(void *)>(kSkySnow)(sky);
        }
        rain = std::fmin(1.0f, std::fmax(0.0f, rain));
        snow = std::fmin(1.0f, std::fmax(0.0f, snow));
        const float * vel = reinterpret_cast<const float *>(car + kCarVel);
        const float speed = std::sqrt(vel[0] * vel[0] + vel[2] * vel[2]);
        const float stand = std::fmax(0.0f, 1.0f - speed / kIdleFade);
        *cold = std::fmax(0.5f * rain, snow);
        return g_exhaustIdle * stand + std::fmax(g_exhaustRain * rain, g_exhaustSnow * snow);
    }

    // Eigene Steuerung des Systems VehicleExhaust (Befund 2026-12-07, RGenericParticleSystem__Update 0x454C30,
    // RParticle__Init 0x454860, Ctor 0x454250): Das System stößt laut Definition 10 Schritte aus und pausiert 10
    // (Def +0x48/+0x4C), die Rate (Emitter +0x40 = Anzahl / Lebensdauer) gab bei Stärke 0,1 nur alle ~13 Schritte ein
    // Teilchen, und es stieg mit 0,035 m je Schritt (32 je s) auf. Darum setzt LFSP die Definition (nur von diesem
    // Rauch benutzt) und die Rate je Bild selbst. Teilchen: Lage ± Def +8/+0x10, Tempo = Achse y (Datensatz +0x1C)
    // × (Def +0xC ± +0x18) + Achse x (+0x10) × ±Def +0x14 + Emitter +0x30 × ±Def +0x1C, je Schritt vy −= weight·0,005,
    // vx/vz × airFriction (Def +0x20), Lebensdauer Def +0x44 Schritte, Größe Def +0x3C → +0x40.
    constexpr float kExhaustDt = 1.0f / 32.0f;
    // Menge: feste Teilchenrate, die Stärke wirkt auf die Deckkraft (Farben Def +0x6C…+0x78 liest
    // RGenericParticleSystem__Draw 0x454430 beim Zeichnen, LFSP setzt sie vor jedem Rohr). Bis 11.11c wirkte die Stärke
    // auf die Rate bei voller Deckkraft des Spiels: beim Rennstart (9 Autos, Dampf 0,22) eine dichte Wand.
    constexpr float kExhaustRate = 0.35f;  // Teilchen je Schritt und Rohr (11 je s)
    constexpr int kExhaustMaxParticles = 100; // je Rohr, mal Partikel-Detail / 256
    constexpr float kExhaustDragTime = 0.4f;  // s, Abbremsen des Abgasstrahls (geschätzt)

    struct ExhaustPipe
    {
        unsigned char * emitter = nullptr;
        float strength = 0.0f; // Deckkraft-Faktor auf die Farben des Spiels (1 = wie particle.ini)
        float look = 0.0f;     // 0 trocken/warm … 1 Schnee oder Motorschaden (ExhaustDefine)
        float record[12] = {}; // +0 Lage, +0xC Boden-y, +0x10 Achse x, +0x1C Achse y, +0x28 Tag
    };

    struct ExhaustEmitter
    {
        ExhaustPipe pipe[4];
        bool live = false; // in diesem Bild vom Spiel gefüllt
    };

    std::map<void *, ExhaustEmitter> g_exhaust;
    bool g_exhaustBroken = false;
    std::uint32_t g_exhaustColours[4] = {}; // Original-Farben der Definition VehicleExhaust (ARGB)
    bool g_exhaustColoursSaved = false;
    float g_exhaustLogged = -100.0f;
    float g_exhaustSteamLogged = -1.0f;

    using PartSetFn = void *(__fastcall *)(void *, void *, int);
    using VoidFn = void (*)();
    PartSetFn g_origPartSetUpdate = nullptr;
    PartSetFn g_origPartSetDtor = nullptr;
    VoidFn g_origPartDrawAll = nullptr;
    VoidFn g_origPartTickAll = nullptr;

    void DestroyExhaust(ExhaustEmitter & e)
    {
        for (ExhaustPipe & p : e.pipe)
        {
            if (p.emitter)
            {
                using DtorFn = void *(__fastcall *)(void *, void *, int);
                reinterpret_cast<DtorFn>(**reinterpret_cast<void ***>(p.emitter))(p.emitter, nullptr, 1);
                p.emitter = nullptr;
            }
        }
    }

    // Auspuff hinter der Mitte der Hinterachse: Räder car + 0x7F8 + i * 0xC4, vorwärts car + 0x37C (x, y, z),
    // y = oben. Hinterräder = die zwei mit der kleinsten Lage entlang vorwärts. out = Mitte, side = rechts waagrecht.
    void ExhaustPosition(const unsigned char * car, float * out, float * side)
    {
        const float * pos = reinterpret_cast<const float *>(car + 0x330);
        const float * fwd = reinterpret_cast<const float *>(car + 0x37C);
        const float * wheel[4];
        float along[4];
        for (int i = 0; i < 4; ++i)
        {
            wheel[i] = reinterpret_cast<const float *>(car + 0x7F8 + i * 0xC4);
            along[i] = (wheel[i][0] - pos[0]) * fwd[0] + (wheel[i][1] - pos[1]) * fwd[1] + (wheel[i][2] - pos[2]) * fwd[2];
        }
        int a = 0;
        int b = 1;
        if (along[b] < along[a])
        {
            std::swap(a, b);
        }
        for (int i = 2; i < 4; ++i)
        {
            if (along[i] < along[a])
            {
                b = a;
                a = i;
            }
            else if (along[i] < along[b])
            {
                b = i;
            }
        }
        // Seite aus dem Rechts-Vektor des Autos (car + 0x364), waagrecht: + = rechts. Bis v9v kam sie aus der Differenz
        // der beiden Hinterräder; welches davon minimal weiter hinten liegt, wechselt beim Lenken und Einfedern, und
        // der Rauch sprang dann um 2 x ExhaustSide auf die andere Seite.
        const float * right = reinterpret_cast<const float *>(car + kCarRight);
        side[0] = right[0];
        side[1] = 0.0f;
        side[2] = right[2];
        const float len = std::sqrt(side[0] * side[0] + side[2] * side[2]);
        if (len > 0.01f)
        {
            side[0] /= len;
            side[2] /= len;
        }
        else
        {
            side[0] = side[2] = 0.0f;
        }
        for (int c = 0; c < 3; ++c)
        {
            out[c] = (wheel[a][c] + wheel[b][c]) * 0.5f - fwd[c] * g_exhaustBack;
        }
        out[1] += g_exhaustHeight;
    }

    // Definition VehicleExhaust nach [Damage] setzen, je Rohr vor Takt und Zeichnen (die Definition teilen alle Rohre).
    // look 0..1: trocken und warm (0) verdunstet der Dampf schnell und bleibt klein, Lebensdauer und Endgröße
    // kDryShare von ExhaustLifetime/ExhaustEndSize; Kälte (Schnee) und Motorschaden (1) die vollen Werte.
    // Grund (👤-Bild 2026-12-07, Rechnung): bei 2,5 s lagen je Rohr ~28 Teilchen fast übereinander (Strahl nach 0,6 m
    // abgebremst); je 4 % Deckkraft ergaben zusammen rund 90 %.
    constexpr float kDryShare = 0.5f;
    void ExhaustDefine(unsigned char * def, float look)
    {
        const float share = kDryShare + (1.0f - kDryShare) * std::fmin(1.0f, std::fmax(0.0f, look));
        const int life = std::max(4, static_cast<int>(g_exhaustLifetime * share / kExhaustDt + 0.5f));
        *reinterpret_cast<float *>(def + 0x08) = 0.02f;  // Lage ± x
        *reinterpret_cast<float *>(def + 0x10) = 0.02f;  // Lage ± z
        *reinterpret_cast<float *>(def + 0x0C) = 1.0f;   // Tempo = Achse y (Strahl, im Datensatz)
        *reinterpret_cast<float *>(def + 0x18) = 0.25f;  // ± 25 %
        *reinterpret_cast<float *>(def + 0x14) = 0.08f * g_exhaustSpeed * kExhaustDt; // seitlich ± (👤 2026-12-10: Wolken schmaler, nah am Rohr)
        *reinterpret_cast<float *>(def + 0x1C) = 0.04f * g_exhaustSpeed * kExhaustDt; // senkrecht ±
        *reinterpret_cast<float *>(def + 0x20) = std::exp(-kExhaustDt / kExhaustDragTime);
        *reinterpret_cast<float *>(def + 0x3C) = g_exhaustStartSize;
        *reinterpret_cast<float *>(def + 0x40) = std::fmax(g_exhaustStartSize, g_exhaustEndSize * share);
        *reinterpret_cast<int *>(def + 0x44) = life;
        *reinterpret_cast<int *>(def + 0x4C) = 0; // keine Pause
        // Steigen: am Ende der Lebensdauer ExhaustRise m/s nach oben, gleichmäßig beschleunigt
        const float accel = g_exhaustRise * kExhaustDt / static_cast<float>(life); // m je Schritt²
        *reinterpret_cast<float *>(def + 0x54) = -accel / 0.005f;
        *reinterpret_cast<float *>(def + 0x58) = -0.3f * accel / 0.005f;
    }

    void * __fastcall HookPartSetUpdate(void * set, void *, int enable)
    {
        void * result = g_origPartSetUpdate(set, nullptr, enable);
        lfsp_smoke::AfterSetUpdate(set, enable);
        if (!g_exhaustSmoke || g_exhaustBroken || *reinterpret_cast<int *>(0x6197E0) == 0)
        {
            return result;
        }
        auto * car = *reinterpret_cast<unsigned char **>(static_cast<unsigned char *>(set) + 0x34);
        if (!car)
        {
            return result;
        }
        const float damage = reinterpret_cast<float (__cdecl *)(void *)>(kEngineDamage)(car);
        float cold = 0.0f;
        const float steam = ExhaustSteam(car, &cold);
        const bool smoke = (enable & 0xFF) != 0 && (damage > g_exhaustStart || steam > 0.005f);
        auto it = g_exhaust.find(set);
        if (!smoke && it == g_exhaust.end())
        {
            return result;
        }
        ExhaustEmitter & e = g_exhaust[set];

        float center[3] = {};
        float side[3] = {};
        ExhaustPosition(car, center, side);
        const float * fwd = reinterpret_cast<const float *>(car + kCarFwd);
        float back[3] = { -fwd[0], 0.0f, -fwd[2] };
        const float blen = std::sqrt(back[0] * back[0] + back[2] * back[2]);
        if (blen > 0.01f)
        {
            back[0] /= blen;
            back[2] /= blen;
        }
        // Rohre aus dem Modell (ReadPipes), sonst aus [Damage]. Modell → Welt (doc/AUSPUFF.md §4, R3DObject::Render
        // 0x4432B0): Welt = Lage − oben·[car+0x3AC] − x·rechts + y·oben − z·vor (Modell: x + = links, z + = hinten).
        float spot[4][3] = {};
        int pipes = 0;
        {
            void * model = At<void *>(car, 0x74C);
            const auto mit = model ? g_models.find(model) : g_models.end();
            if (mit != g_models.end() && !mit->second.pipes.empty())
            {
                const auto & mp = mit->second.pipes;
                const float * pos = reinterpret_cast<const float *>(car + 0x330);
                const float * up = reinterpret_cast<const float *>(car + 0x370);
                const float * right = reinterpret_cast<const float *>(car + kCarRight);
                const float half = At<float>(car, 0x3AC);
                for (std::size_t k = 0; k + 2 < mp.size() && pipes < 4; k += 3, ++pipes)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        spot[pipes][c] = pos[c] - up[c] * half - mp[k] * right[c] + mp[k + 1] * up[c] - mp[k + 2] * fwd[c];
                    }
                }
            }
            else
            {
                pipes = g_exhaustPipes;
                for (int k = 0; k < pipes; ++k)
                {
                    // ein Rohr: ExhaustSide rechts (- = links), zwei Rohre: rechts und links gespiegelt
                    const float s = k == 0 ? g_exhaustSide : -g_exhaustSide;
                    for (int c = 0; c < 3; ++c)
                    {
                        spot[k][c] = center[c] + side[c] * s;
                    }
                }
            }
        }
        const float t = std::fmin(1.0f, std::fmax(0.0f, (damage - g_exhaustStart) / std::fmax(1.0f, g_exhaustFull - g_exhaustStart)));
        const float hurt = damage > g_exhaustStart ? g_exhaustMin + (g_exhaustMax - g_exhaustMin) * t : 0.0f;
        const float strength = hurt + steam;
        const int detail = *reinterpret_cast<int *>(0x6197E0);
        const float vBack = g_exhaustSpeed * kExhaustDt;
        const float vUp = 0.05f * kExhaustDt; // kaum Auftrieb am Rohr, das Steigen kommt mit der Zeit

        for (int k = 0; k < 4; ++k)
        {
            ExhaustPipe & p = e.pipe[k];
            if (k >= pipes)
            {
                if (p.emitter)
                {
                    p.emitter[0x2C] = 0;
                }
                continue;
            }
            for (int c = 0; c < 3; ++c)
            {
                p.record[c] = spot[k][c];
            }
            p.record[3] = p.record[1] - 1.0f;
            p.record[4] = side[0]; // Achse x: rechts (Streuung seitlich)
            p.record[5] = 0.0f;
            p.record[6] = side[2];
            p.record[7] = back[0] * vBack; // Achse y: Tempo je Schritt (nach hinten, kaum nach oben)
            p.record[8] = vUp;
            p.record[9] = back[2] * vBack;
            if (!p.emitter)
            {
                reinterpret_cast<std::uint32_t *>(p.record)[10] = kExhaustTag;
                void * mem = reinterpret_cast<void *(__cdecl *)(unsigned)>(kGameNew)(0x58);
                if (!mem)
                {
                    continue;
                }
                using CtorFn = void *(__fastcall *)(void *, void *, unsigned, void *, int);
                reinterpret_cast<CtorFn>(kEmitterCtor)(mem, nullptr, 0, p.record, 1);
                p.emitter = static_cast<unsigned char *>(mem);
                // Fehlt das System, nimmt RParticleEmitter__Ctor irgendeins; der Schlüssel steht 4 Byte vor der
                // Definition.
                const auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
                if (*reinterpret_cast<const std::uint32_t *>(def - 4) != kExhaustTag)
                {
                    Log("Auspuffrauch: System VehicleExhaust nicht geladen, aus");
                    DestroyExhaust(e);
                    g_exhaust.erase(set);
                    g_exhaustBroken = true;
                    return result;
                }
                if (k == 0)
                {
                    Log("Auspuffrauch: Emitter fuer Auto %08X, Motorschaden %.0f, Dampf %.2f",
                        static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(car)), damage, steam);
                }
            }
            auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
            if (!g_exhaustColoursSaved)
            {
                std::memcpy(g_exhaustColours, def + 0x6C, sizeof(g_exhaustColours));
                g_exhaustColoursSaved = true;
            }
            p.strength = strength;
            p.look = damage > g_exhaustStart ? 1.0f : cold;
            ExhaustDefine(def, p.look);
            const float dx = p.record[0] - *reinterpret_cast<float *>(0x627EA4);
            const float dy = p.record[1] - *reinterpret_cast<float *>(0x627EA8);
            const float dz = p.record[2] - *reinterpret_cast<float *>(0x627EAC);
            p.emitter[0x2C] = smoke ? 1 : 0;
            *reinterpret_cast<float *>(p.emitter + 0x30) = 0.0f; // senkrechte Streuung
            *reinterpret_cast<float *>(p.emitter + 0x34) = 1.0f;
            *reinterpret_cast<float *>(p.emitter + 0x38) = 0.0f;
            *reinterpret_cast<float *>(p.emitter + 0x40) = kExhaustRate;
            *reinterpret_cast<float *>(p.emitter + 0x44) = 1.0f;
            *reinterpret_cast<int *>(p.emitter + 0x54) = std::max(1, kExhaustMaxParticles * detail / 256);
            *reinterpret_cast<int *>(p.emitter + 0x08) = 100;
            *reinterpret_cast<float *>(p.emitter + 0x10) = dx * dx + dy * dy + dz * dz;
        }
        e.live = true;

        if (car == *reinterpret_cast<unsigned char **>(CarAddr(kCarList)) &&
            (std::fabs(damage - g_exhaustLogged) >= 10.0f || std::fabs(steam - g_exhaustSteamLogged) >= 0.05f))
        {
            g_exhaustLogged = damage;
            g_exhaustSteamLogged = steam;
            // Lage von Rohr 1 und der alten festen Stelle im Auto: rechts, oben, vor gegen car+0x330 (Prüfung 11.11e)
            const float * pos = reinterpret_cast<const float *>(car + 0x330);
            const float * up = reinterpret_cast<const float *>(car + 0x370);
            const float * right = reinterpret_cast<const float *>(car + kCarRight);
            auto local = [&](const float * w, int axis) {
                const float * a = axis == 0 ? right : (axis == 1 ? up : fwd);
                return (w[0] - pos[0]) * a[0] + (w[1] - pos[1]) * a[1] + (w[2] - pos[2]) * a[2];
            };
            Log("Auspuffrauch: Spieler Motorschaden %.0f, Dampf %.2f, Rauch %s %.2f, %d Rohr(e); Rohr 1 rechts %.2f oben %.2f vor %.2f, "
                "alte Stelle Mitte oben %.2f vor %.2f, halbe Hoehe %.2f", damage, steam, smoke ? "an" : "aus", strength, pipes,
                local(spot[0], 0), local(spot[0], 1), local(spot[0], 2), local(center, 1), local(center, 2), At<float>(car, 0x3AC));
        }
        return result;
    }

    void * __fastcall HookPartSetDtor(void * set, void *, int flags)
    {
        lfsp_smoke::Forget(set);
        const auto it = g_exhaust.find(set);
        if (it != g_exhaust.end())
        {
            DestroyExhaust(it->second);
            g_exhaust.erase(it);
        }
        return g_origPartSetDtor(set, nullptr, flags);
    }

    void CallEmitters(int slot)
    {
        for (auto & entry : g_exhaust)
        {
            if (!entry.second.live)
            {
                continue;
            }
            for (ExhaustPipe & p : entry.second.pipe)
            {
                if (p.emitter)
                {
                    ExhaustDefine(*reinterpret_cast<unsigned char **>(p.emitter + 0x24), p.look);
                    if (slot == 1 && g_exhaustColoursSaved)
                    {
                        // Deckkraft dieses Rohrs: Alpha der Spielfarben × Stärke
                        auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
                        for (int i = 0; i < 4; ++i)
                        {
                            const std::uint32_t c = g_exhaustColours[i];
                            const float a = static_cast<float>(c >> 24) * p.strength;
                            const std::uint32_t ai = static_cast<std::uint32_t>(std::fmin(255.0f, std::fmax(0.0f, a)) + 0.5f);
                            *reinterpret_cast<std::uint32_t *>(def + 0x6C + 4 * i) = (ai << 24) | (c & 0x00FFFFFFu);
                        }
                    }
                    auto ** vtbl = *reinterpret_cast<void ***>(p.emitter);
                    reinterpret_cast<void (__fastcall *)(void *)>(vtbl[slot])(p.emitter);
                }
            }
        }
    }

    void HookPartDrawAll()
    {
        g_origPartDrawAll();
        CallEmitters(1);
    }

    void HookPartTickAll()
    {
        g_origPartTickAll();
        CallEmitters(2);
        lfsp_smoke::AfterTick();
        for (auto & entry : g_exhaust)
        {
            entry.second.live = false;
        }
    }

    void InstallExhaustSmoke()
    {
        // Dieselben Hooks tragen den Reifenrauch (tyresmoke.cpp).
        if (!g_exhaustSmoke && !lfsp_smoke::Wanted())
        {
            return;
        }
        static const unsigned char kUpdate[] = { 0xA1, 0xE0, 0x97, 0x61, 0x00 };
        static const unsigned char kDtor[]   = { 0x53, 0x56, 0x57, 0x8B, 0xF9 };
        static const unsigned char kDraw[]   = { 0xA1, 0xC0, 0x15, 0x61, 0x00 };
        static const unsigned char kTick[]   = { 0x83, 0xEC, 0x08, 0xA1, 0xC0, 0x15, 0x61, 0x00 };
        // Erst Abbau, Zeichnen und Takt: ohne sie darf kein Emitter entstehen.
        if (InstallHook("Partikel-Satz Abbau", kPartSetDtor, kDtor, sizeof(kDtor), reinterpret_cast<void *>(&HookPartSetDtor),
                        reinterpret_cast<void **>(&g_origPartSetDtor)) &&
            InstallHook("Partikel zeichnen", kPartDrawAll, kDraw, sizeof(kDraw), reinterpret_cast<void *>(&HookPartDrawAll),
                        reinterpret_cast<void **>(&g_origPartDrawAll)) &&
            InstallHook("Partikel Takt", kPartTickAll, kTick, sizeof(kTick), reinterpret_cast<void *>(&HookPartTickAll),
                        reinterpret_cast<void **>(&g_origPartTickAll)))
        {
            InstallHook("Partikel-Satz Auto", kPartSetUpdate, kUpdate, sizeof(kUpdate), reinterpret_cast<void *>(&HookPartSetUpdate),
                        reinterpret_cast<void **>(&g_origPartSetUpdate));
        }
    }

    // ---- carSpecs-Tracer ([SimTrace], Phase 14 Stufe 2, doc/TOOLS.md) ----
    // Bis zu 4 Felder der carSpecs eines Rennautos ([car + 0x760] + Offset) als Daten-Haltepunkte DR0–DR3
    // (Lesen/Schreiben, 4 Byte) auf allen Threads des Spiels. Der Exception-Handler zählt nur: je Feld und EIP,
    // getrennt nach "Wert danach unverändert" (Lesen oder Schreiben desselben Werts) und "Wert geändert" (Schreiben).
    // Ein eigener Thread setzt die Haltepunkte im Rennen, erneuert sie jede Sekunde (neue Threads), entfernt sie beim
    // Verlassen des Rennens und schreibt die Tabelle alle DumpSeconds nach lfsp_simtrace.log.
    // EIP ist der Befehl NACH dem Zugriff (Daten-Haltepunkte sind Traps).
    constexpr int kTraceSlots = 2048; // je Feld, offene Adressierung über EIP
    struct TraceHit
    {
        volatile LONG eip;
        volatile LONG same;
        volatile LONG changed;
    };
    TraceHit g_traceHits[4][kTraceSlots] = {};
    volatile LONG g_traceLost = 0;   // Treffer, für die kein Platz mehr frei war
    volatile LONG g_traceTotal = 0;
    volatile LONG g_traceArmed = 0;  // 1 = Adressen gültig, Treffer zählen
    std::uintptr_t g_traceAddr[4] = {};
    std::uintptr_t g_tracePrev[4] = {};  // Adressen des vorigen Rennens (gelten nicht als fremd)
    volatile LONG g_traceValue[4] = {}; // letzter gesehener Wert je Feld
    std::string g_tracePath;
    DWORD g_traceSelfBase = 0;  // Abbild von lfsp.asi (Treffer durch den Handler selbst erkennen)
    DWORD g_traceSelfSize = 0;

    void TraceCount(int field, std::uintptr_t eip, bool changed)
    {
        TraceHit * table = g_traceHits[field];
        const LONG key = static_cast<LONG>(eip);
        unsigned i = static_cast<unsigned>((eip * 2654435761u) >> 21) & (kTraceSlots - 1);
        for (int probe = 0; probe < kTraceSlots; ++probe, i = (i + 1) & (kTraceSlots - 1))
        {
            const LONG seen = table[i].eip;
            if (seen == key || (seen == 0 && (InterlockedCompareExchange(&table[i].eip, key, 0) == 0 || table[i].eip == key)))
            {
                InterlockedIncrement(changed ? &table[i].changed : &table[i].same);
                return;
            }
        }
        InterlockedIncrement(&g_traceLost);
    }

    // Debug-Register Nr. slot aus einem Kontext
    DWORD & TraceDr(CONTEXT & c, int slot)
    {
        DWORD * dr[4] = { &c.Dr0, &c.Dr1, &c.Dr2, &c.Dr3 };
        return *dr[slot];
    }

    LONG CALLBACK SimTraceVeh(EXCEPTION_POINTERS * info)
    {
        if (info->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        CONTEXT & c = *info->ContextRecord;
        // Der Handler liest das Feld selbst, dabei löst derselbe Haltepunkt erneut aus (DR7 bleibt während der
        // Ausnahme aktiv). Treffer aus LFSP selbst nur quittieren, sonst ruft sich der Handler endlos auf.
        if (c.Eip - g_traceSelfBase < g_traceSelfSize && (c.Dr6 & ((1u << g_simTraceFieldCount) - 1)) != 0)
        {
            c.Dr6 = 0;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        const bool hasDr = (c.ContextFlags & CONTEXT_DEBUG_REGISTERS) == CONTEXT_DEBUG_REGISTERS;
        bool mine = false;
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            // nur Treffer auf eigenen Slots mit eigener Adresse (dx11z benutzt DR0 für seinen Mess-Snapshot)
            if ((c.Dr6 & (1u << i)) == 0 ||
                (hasDr && ((c.Dr7 & (3u << (2 * i))) == 0 ||
                           (TraceDr(c, i) != g_traceAddr[i] && TraceDr(c, i) != g_tracePrev[i]))))
            {
                continue;
            }
            mine = true;
            if (!g_traceArmed || (hasDr && TraceDr(c, i) != g_traceAddr[i]))
            {
                // nach dem Entfernen: der Kontext dieser Exception setzte den Slot sonst beim Fortsetzen wieder
                if (hasDr)
                {
                    c.Dr7 &= ~(3u << (2 * i));
                }
                continue;
            }
            LONG now = 0;
            __try
            {
                now = *reinterpret_cast<volatile LONG *>(g_traceAddr[i]);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                continue;
            }
            const LONG before = InterlockedExchange(&g_traceValue[i], now);
            TraceCount(i, c.Eip, now != before);
            InterlockedIncrement(&g_traceTotal);
        }
        if (!mine)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        c.Dr6 = 0;
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    // DR0..DR(n-1)/DR7 auf allen Threads des Spiels außer dem eigenen setzen (arm) bzw. die eigenen Slots löschen.
    // foreign: Threads mit fremdem Haltepunkt auf einem unserer Slots (dort setzt LFSP nichts).
    struct TraceApply
    {
        int threads = 0;
        int changed = 0;
        int foreign = 0;
        int failed = 0;
    };

    TraceApply SimTraceApply(bool arm)
    {
        TraceApply r;
        const DWORD pid = GetCurrentProcessId();
        const DWORD self = GetCurrentThreadId();
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE)
        {
            r.failed = -1;
            return r;
        }
        THREADENTRY32 te = {};
        te.dwSize = sizeof(te);
        for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == self)
            {
                continue;
            }
            HANDLE t = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
            if (!t)
            {
                ++r.failed;
                continue;
            }
            ++r.threads;
            // zwischen Suspend und Resume nichts, was Sperren nimmt (kein Log, kein Speicher)
            if (SuspendThread(t) != static_cast<DWORD>(-1))
            {
                CONTEXT c = {};
                c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
                if (GetThreadContext(t, &c))
                {
                    DWORD dr7 = c.Dr7;
                    bool foreign = false;
                    for (int i = 0; i < g_simTraceFieldCount; ++i)
                    {
                        if ((c.Dr7 & (3u << (2 * i))) != 0 && TraceDr(c, i) != g_traceAddr[i] &&
                            TraceDr(c, i) != g_tracePrev[i])
                        {
                            foreign = true;
                        }
                    }
                    if (foreign)
                    {
                        ++r.foreign;
                    }
                    else
                    {
                        for (int i = 0; i < g_simTraceFieldCount; ++i)
                        {
                            dr7 &= ~((3u << (2 * i)) | (0xFu << (16 + 4 * i)));
                            if (arm)
                            {
                                dr7 |= (1u << (2 * i)) | (0xFu << (16 + 4 * i)); // L, RW = 11, LEN = 11 (4 Byte)
                            }
                        }
                        bool change = dr7 != c.Dr7;
                        for (int i = 0; arm && i < g_simTraceFieldCount; ++i)
                        {
                            change = change || TraceDr(c, i) != g_traceAddr[i];
                            TraceDr(c, i) = static_cast<DWORD>(g_traceAddr[i]);
                        }
                        if (change)
                        {
                            c.Dr7 = dr7;
                            if (SetThreadContext(t, &c))
                            {
                                ++r.changed;
                            }
                            else
                            {
                                ++r.failed;
                            }
                        }
                    }
                }
                else
                {
                    ++r.failed;
                }
                ResumeThread(t);
            }
            else
            {
                ++r.failed;
            }
            CloseHandle(t);
        }
        CloseHandle(snap);
        return r;
    }

    // carSpecs des beobachteten Autos im Rennen, sonst nullptr
    unsigned char * SimTraceSpecs()
    {
        __try
        {
            if (!InRace())
            {
                return nullptr;
            }
            unsigned char * car = nullptr;
            if (g_simTraceCar <= 0)
            {
                car = PlayerCar();
            }
            else
            {
                // Liste aller Autos (mit Gegnern), nicht kCars: dort stehen nur die Spielerautos
                car = CarAt(static_cast<std::uint32_t>(g_simTraceCar - 1));
            }
            return car ? *reinterpret_cast<unsigned char **>(car + kCarSpecs) : nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    // Name und Ausgangswerte der Felder lesen; false, wenn die carSpecs nicht lesbar sind
    bool SimTraceRead(const unsigned char * specs, char (&name)[32])
    {
        __try
        {
            std::memcpy(name, specs, sizeof(name) - 1);
            name[sizeof(name) - 1] = 0;
            for (int i = 0; i < g_simTraceFieldCount; ++i)
            {
                g_traceValue[i] = *reinterpret_cast<const volatile LONG *>(specs + g_simTraceFields[i]);
            }
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void SimTraceDump(int races, const std::string & names)
    {
        FILE * f = std::fopen(g_tracePath.c_str(), "w");
        if (!f)
        {
            return;
        }
        std::fprintf(f, "; LFSP SimTrace: Zugriffe auf carSpecs (= [Auto + 0x760], .sim bis 0x147), Daten-Haltepunkte "
                        "Lesen/Schreiben\n");
        std::fprintf(f, "; EIP = Befehl NACH dem Zugriff. Art R = Wert danach unveraendert (Lesen oder Schreiben desselben "
                        "Werts), W = Wert geaendert (Schreiben)\n");
        std::fprintf(f, "; Funktionsnamen: python simtrace_report.py lfsp_simtrace.log function_map.csv\n");
        std::fprintf(f, "; Car %d, Felder", g_simTraceCar);
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            std::fprintf(f, " 0x%03X", g_simTraceFields[i]);
        }
        std::fprintf(f, "\n; Rennen %d (%s), Treffer %ld, ohne Platz %ld, Stand %lu ms\n", races, names.c_str(),
                     g_traceTotal, g_traceLost, GetTickCount());
        std::fprintf(f, "; Feld  EIP         Art  Anzahl\n");
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            std::vector<std::pair<LONG, std::pair<std::uint32_t, char>>> rows;
            for (const TraceHit & h : g_traceHits[i])
            {
                if (h.eip && h.same)
                {
                    rows.push_back({ h.same, { static_cast<std::uint32_t>(h.eip), 'R' } });
                }
                if (h.eip && h.changed)
                {
                    rows.push_back({ h.changed, { static_cast<std::uint32_t>(h.eip), 'W' } });
                }
            }
            std::sort(rows.begin(), rows.end(), [](const auto & a, const auto & b) { return a.first > b.first; });
            if (rows.empty())
            {
                std::fprintf(f, "; 0x%03X ohne Zugriff\n", g_simTraceFields[i]);
            }
            for (const auto & row : rows)
            {
                std::fprintf(f, "0x%03X 0x%08X  %c  %ld\n", g_simTraceFields[i], row.second.first, row.second.second,
                             row.first);
            }
        }
        std::fclose(f);
    }

    DWORD WINAPI SimTraceThread(void *)
    {
        unsigned char * specs = nullptr; // beobachtete carSpecs, nullptr = nicht gesetzt
        bool vehAdded = false;
        int races = 0;
        std::string names;
        DWORD lastApply = 0;
        DWORD lastDump = GetTickCount();
        LONG dumpedTotal = 0;
        for (;;)
        {
            Sleep(100);
            unsigned char * now = SimTraceSpecs();
            const DWORD tick = GetTickCount();
            if (specs && now != specs)
            {
                g_traceArmed = 0;
                const TraceApply r = SimTraceApply(false);
                Log("SimTrace: Haltepunkte entfernt (%d Threads, %d geaendert, %d Fehler), Treffer bisher %ld", r.threads,
                    r.changed, r.failed, g_traceTotal);
                for (int i = 0; i < g_simTraceFieldCount; ++i)
                {
                    g_tracePrev[i] = g_traceAddr[i];
                }
                specs = nullptr;
                SimTraceDump(races, names);
                dumpedTotal = g_traceTotal;
            }
            char name[32] = {};
            if (!specs && now && SimTraceRead(now, name))
            {
                if (!vehAdded)
                {
                    // erst jetzt: ein später angemeldeter Handler steht vorn in der Kette (vor dem von dx11z)
                    AddVectoredExceptionHandler(1, &SimTraceVeh);
                    vehAdded = true;
                }
                for (int i = 0; i < g_simTraceFieldCount; ++i)
                {
                    g_traceAddr[i] = reinterpret_cast<std::uintptr_t>(now) + g_simTraceFields[i];
                }
                g_traceArmed = 1;
                const TraceApply r = SimTraceApply(true);
                specs = now;
                ++races;
                names += names.empty() ? "" : "; ";
                names += name;
                lastApply = tick;
                Log("SimTrace: Rennen %d, '%s', carSpecs %p: Haltepunkte auf %d Threads (%d gesetzt, %d fremd belegt, %d "
                    "Fehler)", races, name, now, r.threads, r.changed, r.foreign, r.failed);
                if (r.foreign)
                {
                    Log("SimTrace: WARNUNG %d Threads haben schon Haltepunkte auf DR0-DR%d, dort wird nicht gemessen",
                        r.foreign, g_simTraceFieldCount - 1);
                }
            }
            else if (specs && tick - lastApply >= 1000)
            {
                // neue Threads (Laden, Ton) und verlorene DR7 nachziehen
                const TraceApply r = SimTraceApply(true);
                lastApply = tick;
                if (r.changed || r.foreign)
                {
                    Log("SimTrace: Haltepunkte erneuert auf %d von %d Threads (%d fremd belegt)", r.changed, r.threads,
                        r.foreign);
                }
            }
            if (specs && tick - lastDump >= static_cast<DWORD>(g_simTraceDumpSec) * 1000u)
            {
                lastDump = tick;
                if (g_traceTotal != dumpedTotal)
                {
                    dumpedTotal = g_traceTotal;
                    SimTraceDump(races, names);
                }
            }
        }
    }

    // ---- Polizei erzwingen ([Debug] ForceCops) ----
    // Das Spiel lädt die Polizei-Stellen (.cop) und setzt Polizei nur, wenn COPS (0x657414) beim Rennstart gesetzt ist.
    // Polizeiautos legt der Rennaufbau (kRaceSetup) an: im Einzelrennen nur mit Cheat 5, sonst in einzelnen
    // Veranstaltungen. ForceCops setzt Cheat 5 in RaceSetupBefore und zur Sicherheit COPS = 1 am Anfang von
    // Sim_RaceInit (0x414DB0, vor AI_LoadCopFile).
    constexpr std::uintptr_t kSimRaceInit = 0x414DB0;
    void * g_origSimRaceInit = nullptr;

    void __cdecl ForceCopsBefore()
    {
        int & cops = *reinterpret_cast<int *>(kCops);
        Log("ForceCops: Rennstart, COPS %d -> 1", cops);
        cops = 1;
    }

    __declspec(naked) void HookSimRaceInit()
    {
        __asm {
            pushad
            pushfd
            call ForceCopsBefore
            popfd
            popad
            jmp  g_origSimRaceInit
        }
    }

    // ---- Menü- und Modusvariablen mitschreiben ([Debug] StateLog) ----
    // Alle 100 ms lesen, jede Änderung ins Log (doc/re/OFFEN.md Prüfzeilen 10, 11, 14): FEGAME_TYPE, RACE_TYPE,
    // Rückgabe des Menüs, Ergebnis PlayGame, Car Chrome, Car Detail, Modus kFeMode.
    struct StateVar
    {
        const char * name;
        uintptr_t addr;
    };
    const StateVar kStateVars[] = {
        { "FEGAME_TYPE 0x6573E8", 0x6573E8 }, { "RACE_TYPE 0x6573EC", 0x6573EC },
        { "Menue-Code 0x5DC1C0", 0x5DC1C0 },  { "PlayGame 0x699FC8", 0x699FC8 },
        { "CarChrome 0x657D60", 0x657D60 },   { "CarDetail 0x657D68", 0x657D68 },
        { "COPS 0x657414", 0x657414 },
    };

    // MSVC verlangt die Rückgabe am Ende (C4716) und meldet sie zugleich als unerreichbar (C4702). C4702 kommt vom
    // Optimierer, daher gilt die Abschaltung für die ganze Funktion.
#pragma warning(push)
#pragma warning(disable : 4702)
    DWORD WINAPI StateLogThread(void *)
    {
        int last[sizeof(kStateVars) / sizeof(kStateVars[0])];
        bool have = false;
        for (;;)
        {
            for (size_t i = 0; i < sizeof(kStateVars) / sizeof(kStateVars[0]); ++i)
            {
                int v = 0;
                __try
                {
                    v = *reinterpret_cast<const int *>(kStateVars[i].addr);
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    v = -1;
                }
                if (!have || v != last[i])
                {
                    Log("StateLog: %s = %d (0x%X)%s", kStateVars[i].name, v, v, InRace() ? " im Rennen" : "");
                    last[i] = v;
                }
            }
            have = true;
            Sleep(100);
        }
        return 0;
    }
#pragma warning(pop)

    void StartStateLog()
    {
        if (!g_stateLog)
        {
            return;
        }
        HANDLE t = CreateThread(nullptr, 0, &StateLogThread, nullptr, 0, nullptr);
        Log("StateLog: Thread %s", t ? "gestartet" : "fehlgeschlagen");
        if (t)
        {
            CloseHandle(t);
        }
    }

    void InstallForceCops()
    {
        if (!g_forceCops)
        {
            return;
        }
        static const unsigned char kBytes[] = { 0x56, 0x57, 0xBE, 0x01, 0x00, 0x00, 0x00 }; // push esi; push edi; mov esi, 1
        InstallHook("Polizei erzwingen", kSimRaceInit, kBytes, sizeof(kBytes), reinterpret_cast<void *>(&HookSimRaceInit),
                    &g_origSimRaceInit);
    }

    void StartSimTrace(const std::string & base)
    {
        if (!g_simTrace)
        {
            return;
        }
        g_tracePath = base + "_simtrace.log";
        HMODULE self = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(&SimTraceVeh), &self))
        {
            const auto * dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(self);
            const auto * nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(reinterpret_cast<const char *>(self) + dos->e_lfanew);
            g_traceSelfBase = reinterpret_cast<DWORD>(self);
            g_traceSelfSize = nt->OptionalHeader.SizeOfImage;
        }
        HANDLE t = CreateThread(nullptr, 0, &SimTraceThread, nullptr, 0, nullptr);
        Log("SimTrace: Thread %s, Ausgabe %s", t ? "gestartet" : "fehlgeschlagen", g_tracePath.c_str());
        if (t)
        {
            CloseHandle(t);
        }
    }

    void Init(HMODULE self)
    {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(self, path, MAX_PATH);
        std::string base = path;
        base.erase(base.find_last_of('.'));
        g_log = std::fopen((base + ".log").c_str(), "w");
        Log("LFSP v9z gestartet");

        auto * exe = reinterpret_cast<unsigned char *>(GetModuleHandleA(nullptr));
        const auto * dos = reinterpret_cast<IMAGE_DOS_HEADER *>(exe);
        const auto * nt = reinterpret_cast<IMAGE_NT_HEADERS32 *>(exe + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != kExpectedTimestamp)
        {
            Log("Falsche Porsche.exe (TimeDateStamp 0x%08X), keine Hooks", nt->FileHeader.TimeDateStamp);
            return;
        }
        // LFSP nimmt alle Adressen so, wie sie in der Datei stehen (nfs5_enhanced rechnet sie um)
        if (reinterpret_cast<std::uintptr_t>(exe) != 0x400000)
        {
            Log("Porsche.exe liegt an %08X statt 00400000 (erzwungenes ASLR), keine Hooks",
                static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(exe)));
            return;
        }

        g_iniPath = base + ".ini";
        lfsp_ini::Begin(g_iniPath.c_str(), &Log);
        Log("INI: %s", g_iniPath.c_str());
        LoadConfig(g_iniPath);
        // 12.4: vor allen anderen Eingriffen und bevor das Spiel die Tabellen benutzt
        InstallCarLimit();
        InstallReplayGuard();
        StartSimTrace(base);
        InstallForceCops();
        lfsp_weather::Install((base + ".ini").c_str(), &Log);
        StartStateLog();
        g_soundDir = base.substr(0, base.find_last_of("\\/") + 1);
        lfsp_coverage::Install((base + ".ini").c_str(), g_soundDir.c_str(), &Log);

        static const unsigned char kLoadBytes[]    = { 0x81, 0xEC, 0xB4, 0x00, 0x00, 0x00 };
        static const unsigned char kUpdateBytes[]  = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x8C, 0x00, 0x00, 0x00 };
        InstallHook("Modell-Laden", kModelLoad, kLoadBytes, sizeof(kLoadBytes),
                    reinterpret_cast<void *>(&HookLoad), reinterpret_cast<void **>(&g_origLoad));
        InstallHook("Modell-Update", kModelUpdate, kUpdateBytes, sizeof(kUpdateBytes),
                    reinterpret_cast<void *>(&HookUpdate), reinterpret_cast<void **>(&g_origUpdate));
        InstallExhaustSmoke();
        static const unsigned char kBuildGeoBytes[] = { 0x83, 0xEC, 0x1C, 0x53, 0x8B, 0xD9 };
        InstallHook("Geometrie-Aufbau", kBuildGeo, kBuildGeoBytes, sizeof(kBuildGeoBytes),
                    reinterpret_cast<void *>(&HookBuildGeo), reinterpret_cast<void **>(&g_origBuildGeo));

        // Phase 12: Verkehr messen
        if (g_trafficMeasure || g_forceCops)
        {
            InstallTrafficMeasure();
        }
        // 12.2: Verkehrsautos je Menüstufe
        if (g_trafficCount[1] != 2 || g_trafficCount[2] != 5 || g_trafficCount[3] != 7)
        {
            InstallTrafficCount();
        }
        // 12.4g: Wartezeit beim Einsetzen und Zahl gleichzeitig fahrender Verkehrsautos
        if (g_maxCars > kGameCars || g_trafficActive != 5)
        {
            InstallTrafficSpawn();
        }
        // 12.7: Verkehr überholt nicht über die Gegenfahrbahn
        if (!g_trafficOvertake)
        {
            InstallTrafficOvertake();
        }
        // 12.7b: Verkehr hält Abstand zum Vordermann
        if (g_trafficFollowGap > 0)
        {
            InstallTrafficFollowGap();
        }
        // 12.8: Lacke des Verkehrs
        if (!g_trafficColours.empty())
        {
            InstallTrafficColours();
        }
        // 12.3: Verkehrsmodelle zufällig
        if (g_trafficMeasure || g_trafficRandom || g_trafficPorsches > 0)
        {
            InstallTrafficModels();
        }

        // Motorgeräusch bei TV-Kamera (Typ 12): Snd_UpdateCarEngine nimmt die weit reichende Abschwächung der
        // Wiederholung nur bei Modus [0x5E99F4] >= 2; im Rennen (Cinematic) fällt der Motor sonst mit
        // 2048 / (Abstand + 2) ab, die Reifen (Snd_PlayCollision) mit 8192 / (Abstand + 1). Typ 12 gibt es im
        // Rennen nur durch Cinematic, daher fällt die Moduspruefung (jl) ganz weg.
        if (g_engineRoofBoost > 0.0f || g_engineWindowBoost > 0.0f)
        {
            static const unsigned char kVoiceBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C };
            InstallHook("Motorgeraeusch", 0x4AC780, kVoiceBytes, sizeof(kVoiceBytes),
                        reinterpret_cast<void *>(&HookEngineVoice), reinterpret_cast<void **>(&g_origEngineVoice));
        }
        if (g_cineEngine)
        {
            static const unsigned char kOld[] = { 0x7C, 0x1A };
            static const unsigned char kNew[] = { 0x90, 0x90 };
            PatchBytes("Cinematic Motorgeraeusch", 0x4AA083, kOld, kNew, sizeof(kOld));
        }
        if (g_tvSoundDist > 0.0f)
        {
            static const unsigned char kListener[] = { 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00 };
            InstallHook("TV-Kamera Hoerer", 0x4654A0, kListener, sizeof(kListener),
                        reinterpret_cast<void *>(&HookCamListener), reinterpret_cast<void **>(&g_origCamListener));
            // Sonderkurven für Typ 12 abschalten: jne nach "cmp word [0x627F3C], 0xC" wird jmp.
            struct TvJump { const char * name; std::uintptr_t at; unsigned char rel; };
            static const TvJump kJumps[] = {
                { "TV-Ton Motor", 0x4AA07A, 0x23 },     // Snd_UpdateCarEngine: Motorkurve
                { "TV-Ton Rollen", 0x4AA3BC, 0x26 },    // Snd_UpdateCarEngine: Rollgeräusch
                { "TV-Ton Aufprall", 0x4A93D8, 0x1C },  // Snd_PlayCollision
                { "TV-Ton Hupe", 0x4AAC18, 0x1C },      // Snd_PlayHorn
                { "Ton Gegner Typ 11", 0x4AA97E, 0x10 }, // Snd_UpdateNearCarEngine: 4096 / (d + 1) nur bei Typ 11
            };
            for (const TvJump & j : kJumps)
            {
                const unsigned char oldJ[] = { 0x75, j.rel };
                const unsigned char newJ[] = { 0xEB, j.rel };
                PatchBytes(j.name, j.at, oldJ, newJ, sizeof(oldJ));
            }
            // Snd_UpdateCarEngine teilt den Motorpegel bei Typ 12 durch den Doppler-Faktor (bei 60 m/s rund ±1,5 dB,
            // kippt beim Vorbeifahren). Die Tonhöhe behält den Doppler, nur dieser Pegelzweig entfällt.
            // Code: "jnz Teilung" (Argument [ebp+20], Typ 12), sonst "cmp word [0x627F3C], 0Bh; jnz weiter" (Kameratyp
            // 11). Der Sprung nach 0x4AA415 überspringt die Teilung in beiden Fällen, also auch bei Kameratyp 11.
            static const unsigned char kDopOld[] = { 0x75, 0x0A };
            static const unsigned char kDopNew[] = { 0xEB, 0x15 };
            PatchBytes("Ton Doppler-Pegel", 0x4AA3FE, kDopOld, kDopNew, sizeof(kDopOld));
        }

        if (g_sprayColour >= 0)
        {
            static const unsigned char kLoad[] = { 0x81, 0xEC, 0x34, 0x02, 0x00, 0x00 };
            InstallHook("Gischt-Farbe", kLoadParticles, kLoad, sizeof(kLoad), reinterpret_cast<void *>(&HookLoadParticles),
                        reinterpret_cast<void **>(&g_origLoadParticles));
        }

        // 11.1/11.2: Kamera (Takt für Cinematic und Tasten, View-Aufbau für Action, Kamerataste für den Wechsel)
        if (g_cineInCycle || g_cineKey || g_action || g_cockpitFov > 0.0f || g_replayMinFov > 0.0f)
        {
            static const unsigned char kCamTickBytes[]  = { 0xA0, 0x40, 0x7F, 0x62, 0x00 };
            static const unsigned char kCamViewBytes[]  = { 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00 };
            static const unsigned char kCamCycleBytes[] = { 0x53, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10 };
            InstallHook("Kamera-Takt", kCamTick, kCamTickBytes, sizeof(kCamTickBytes),
                        reinterpret_cast<void *>(&HookCamTick), reinterpret_cast<void **>(&g_origCamTick));
            InstallHook("Kamera-View", kCamView, kCamViewBytes, sizeof(kCamViewBytes),
                        reinterpret_cast<void *>(&HookCamView), reinterpret_cast<void **>(&g_origCamView));
            InstallHook("Kamerataste", kCamCycle, kCamCycleBytes, sizeof(kCamCycleBytes),
                        reinterpret_cast<void *>(&HookCamCycle), reinterpret_cast<void **>(&g_origCamCycle));
        }

        // Menükamera: Zeichnen des Menüs (FE_DrawDebugInfo, fastcall FRONT_END)
        if (g_menuCam)
        {
            static const unsigned char kFeDrawBytes[] = { 0x83, 0xEC, 0x0C, 0x53, 0x56 };
            InstallHook("Menue zeichnen (Menuekamera)", kFeDraw, kFeDrawBytes, sizeof(kFeDrawBytes),
                        reinterpret_cast<void *>(&HookFeDraw), reinterpret_cast<void **>(&g_origFeDraw));
            // Drehscheibe: Auto (FECar3DControl), Licht/Schatten der Räume, Bühne des Händlers
            for (std::uintptr_t site : { 0x4C086Cu, 0x4EA0AEu, 0x4E8CF5u })
            {
                unsigned char expected[5] = { 0xE8 };
                unsigned char replacement[5] = { 0xE8 };
                const auto rel = static_cast<std::int32_t>(0x53C2E0 - (site + 5));
                const auto relHook =
                    static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&MenuSpinTimeDetour) - (site + 5));
                std::memcpy(expected + 1, &rel, 4);
                std::memcpy(replacement + 1, &relHook, 4);
                PatchBytes("Menue-Drehscheibe (Menuekamera)", site, expected, replacement, sizeof(expected));
            }
        }

        // 11.3: HUD-Instrumente nach Lichtschalter (Aufbau an beiden Aufrufstellen, Abbau an beiden Destruktoren)
        if (g_gaugesFollowLights)
        {
            static const unsigned char kGaugeDtorBytes[] = { 0x56, 0x8B, 0xF1, 0x8B, 0x8E, 0xC4, 0x00, 0x00, 0x00 };
            const bool dtors =
                InstallHook("Instrument-Abbau", kGaugeDtorDelete, kGaugeDtorBytes, sizeof(kGaugeDtorBytes),
                            reinterpret_cast<void *>(&HookGaugeDtorDelete), reinterpret_cast<void **>(&g_origGaugeDtorDelete)) &&
                InstallHook("Instrument-Abbau 2", kGaugeDtor, kGaugeDtorBytes, sizeof(kGaugeDtorBytes),
                            reinterpret_cast<void *>(&HookGaugeDtor), reinterpret_cast<void **>(&g_origGaugeDtor));
            for (std::uintptr_t site : { kGaugeCallSpeedo, kGaugeCallTach })
            {
                if (!dtors)
                {
                    break; // ohne Abbau-Hook keine eigenen Bilder (sonst Zeiger auf freigegebenen Speicher)
                }
                unsigned char expected[5] = { 0xE8 };
                unsigned char replacement[5] = { 0xE8 };
                const auto rel = static_cast<std::int32_t>(kGaugeCreate - (site + 5));
                const auto relHook = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&HookGaugeCreate) - (site + 5));
                std::memcpy(expected + 1, &rel, 4);
                std::memcpy(replacement + 1, &relHook, 4);
                PatchBytes("Instrument-Aufbau", site, expected, replacement, sizeof(expected));
            }
        }

        // 11.5d: Lage und Farbe jeder Leuchte für den Glow von dx11z (Blinker vorn und hinten, Farbe der Leuchte)
        for (const auto & site : { std::make_pair(kLampCall, reinterpret_cast<void *>(&LampTestDetour)),
                                   std::make_pair(kLampCallMirr, reinterpret_cast<void *>(&LampTestMirroredDetour)) })
        {
            unsigned char expected[5] = { 0xE8 };
            unsigned char replacement[5] = { 0xE8 };
            const auto rel = static_cast<std::int32_t>(kLampTest - (site.first + 5));
            const auto relHook = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(site.second) - (site.first + 5));
            std::memcpy(expected + 1, &rel, 4);
            std::memcpy(replacement + 1, &relHook, 4);
            PatchBytes("Leuchten-Abfrage", site.first, expected, replacement, sizeof(expected));
        }

        // 9.10f: Glow der Leuchten bei Fernlicht heller. Je 9 Bytes → CALL + 4 × NOP.
        {
            struct GlowSite { const char * name; std::uintptr_t at; unsigned char orig[9]; void * hook; bool on; };
            const GlowSite sites[] = {
                { "Leuchten-Glow Fernlicht", 0x43D195, { 0xD9, 0x55, 0x10, 0xD8, 0x1D, 0x04, 0x26, 0x5B, 0x00 },
                  reinterpret_cast<void *>(&LampGlowBoostDetour), g_highGlow > 1.0f },
                { "Leuchten-Glow Alpha", 0x43D3BA, { 0xD9, 0x45, 0x10, 0xD8, 0x0D, 0x10, 0x37, 0x5B, 0x00 },
                  reinterpret_cast<void *>(&LampGlowAlphaDetour), g_highGlow > 1.0f },
            };
            for (const auto & s : sites)
            {
                if (!s.on)
                {
                    continue;
                }
                unsigned char replacement[9] = { 0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90 };
                const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(s.hook) - (s.at + 5));
                std::memcpy(replacement + 1, &rel, 4);
                PatchBytes(s.name, s.at, s.orig, replacement, sizeof(replacement));
            }
        }

        // 9.11e: Mindestgröße des Scheinwerfer-Glows. Je 6 Bytes → CALL + NOP.
        if (g_glowMinSize > 0.0f)
        {
            struct SizeSite { const char * name; std::uintptr_t at; unsigned char orig[6]; void * hook; };
            const SizeSite sites[] = {
                { "Leuchten-Glow Groesse", 0x43D26D, { 0xD9, 0x45, 0x10, 0xD8, 0x4D, 0x08 },
                  reinterpret_cast<void *>(&LampGlowSizeDetour) },
                { "Leuchten-Glow Groesse Hoehe", 0x43D284, { 0xD8, 0x45, 0x08, 0xD8, 0x4D, 0x10 },
                  reinterpret_cast<void *>(&LampGlowSizeHeightDetour) },
            };
            for (const auto & s : sites)
            {
                unsigned char replacement[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
                const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(s.hook) - (s.at + 5));
                std::memcpy(replacement + 1, &rel, 4);
                PatchBytes(s.name, s.at, s.orig, replacement, sizeof(replacement));
            }
        }

        // 11.5f: Die Leuchten-Logik (0x439360) setzt die Blinker vorn (4/5) auf den Takt P, hinten (6/7) auf "nicht P"
        // (MOV EAX,EDI; NOT EAX; AND EAX,1). Ohne das NOT blinken alle Leuchten einer Seite gleichzeitig.
        if (g_signalsInSync)
        {
            static const unsigned char kNotBytes[] = { 0x8B, 0xC7, 0xF7, 0xD0, 0x83, 0xE0, 0x01 };
            static const unsigned char kNotPatch[] = { 0x8B, 0xC7, 0x90, 0x90, 0x83, 0xE0, 0x01 };
            PatchBytes("Blinker hinten links im Takt", 0x439438, kNotBytes, kNotPatch, sizeof(kNotBytes));
            PatchBytes("Blinker hinten rechts im Takt", 0x439470, kNotBytes, kNotPatch, sizeof(kNotBytes));
        }

        // B19: Das Spiel nimmt je Strecken-Abschnitt die erste Detailstufe, deren Reichweite die Entfernung
        // abdeckt; die gröberen Stufen schließen nicht dicht an (Himmel scheint durch). Die Schleife davor
        // bleibt (jenseits der letzten Reichweite wird nichts gezeichnet), nur der Zeiger zeigt immer auf Stufe 0:
        // LEA EAX,[ESI+ESI*2]; LEA EDX,[EDI+EAX*4+0x64]  ->  LEA EDX,[EDI+0x64]; NOP x4
        if (g_trackDetail >= 1 || g_trackDiag >= 1)
        {
            static const unsigned char kLodBytes[] = { 0x8D, 0x04, 0x76, 0x8D, 0x54, 0x87, 0x64 };
            static const unsigned char kLodPatch[] = { 0x8D, 0x57, 0x64, 0x90, 0x90, 0x90, 0x90 };
            // Mit Diagnose (B21) oder TrackDetail = 3 (gröbste Stufe, Test) wählt TrackLevelSelect die Stufe,
            // sonst reicht der Byte-Patch auf Stufe 0.
            const bool lod = (g_trackDiag >= 1 || g_trackDetail == 3)
                                 ? PatchJump("Strecke Detailstufe (Diagnose)", kTrackLod, kLodBytes, sizeof(kLodBytes),
                                             reinterpret_cast<void *>(&TrackLevelDetour))
                                 : PatchBytes("Strecke feinste Detailstufe", kTrackLod, kLodBytes, kLodPatch, sizeof(kLodBytes));

            // TrackDetail = 2: Liegt der Abschnitt jenseits der letzten Reichweite, zeichnet das Spiel ihn nicht
            // (POP EDI; POP ESI -> return). Stattdessen zum Zeichnen springen; das geht nur zusammen mit dem
            // Patch oben, denn ESI zeigt dann hinter die Tabelle. Welche Abschnitte in Frage kommen, entscheidet
            // weiter die Chunk-Auswahl (0x47F550) bzw. DrawDistanceScale.
            if (g_trackDetail == 2 && lod)
            {
                static const unsigned char kCutBytes[] = { 0x5F, 0x5E, 0x5B };
                static const unsigned char kCutPatch[] = { 0xEB, 0x07, 0x5B }; // JMP 0x450E86
                PatchBytes("Strecke ohne Reichweiten-Grenze", kTrackCutoff, kCutBytes, kCutPatch, sizeof(kCutBytes));
            }

            // TrackDetail = 1 mit TrackRange > 1: Die Grenze je Abschnitt bleibt, liegt aber um den Faktor weiter.
            // Fängt Abschnitte, die knapp vor ihren Nachbarn wegfallen (fehlendes Dreieck), ohne alles Ausgewählte
            // ungefiltert zu zeichnen wie TrackDetail = 2.
            // 3C.4 F2: Mit TrackRangeFollowsView = 1 ist der Faktor max(TrackRange, D / 600) und wird je Aufruf aus der
            // Sichtweite der Ansicht berechnet; der Detour läuft dann auch bei TrackRange = 1.
            if (g_trackDetail == 1 && lod && (g_trackRange > 1.0f || g_trackFollowView))
            {
                static const unsigned char kDistBytes[] = { 0xDF, 0x6D, 0xF0, 0x8D, 0x04, 0x76, 0xD9, 0x5D, 0xF4 };
                PatchJump(g_trackFollowView ? "Strecke Reichweite x max(TrackRange, D/600)" : "Strecke Reichweite x TrackRange",
                          kTrackDist, kDistBytes, sizeof(kDistBytes), reinterpret_cast<void *>(&TrackDistDetour));
            }
        }

        // 3C.4 F2 bei TrackDetail = 0: nur die Grenze hinter der letzten Stufe mit max(1, D / 600) mitziehen, die
        // Stufenwahl bleibt wie im Spiel. Gleiche Stelle wie TrackDetail = 2, das sich mit 0 ausschließt.
        if (g_trackDetail == 0 && g_trackFollowView)
        {
            static const unsigned char kCutBytes0[] = { 0x5F, 0x5E, 0x5B, 0x8B, 0xE5 };
            PatchJump("Strecke letzte Stufe bis D/600 (TrackDetail 0)", kTrackCutoff, kCutBytes0, sizeof(kCutBytes0),
                      reinterpret_cast<void *>(&TrackCutoffDetour));
        }

        // B21-Diagnose: Dreieck-Clipper von EAGL gegenprüfen.
        if (g_clipDiag >= 1)
        {
            static const unsigned char kClipA[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14 };
            static const unsigned char kClipB[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x18 };
            InstallHook("EAGL-Clipper A (B21)", 0x54C030, kClipA, sizeof(kClipA), reinterpret_cast<void *>(&ClipHook<0>),
                        &g_clipOrig[0]);
            InstallHook("EAGL-Clipper B (B21)", 0x5498B0, kClipB, sizeof(kClipB), reinterpret_cast<void *>(&ClipHook<1>),
                        &g_clipOrig[1]);
        }

        // B21-Diagnose: verworfene Strecken-Objekte protokollieren (1) bzw. zusätzlich zeichnen (2).
        if (g_trackDiag >= 1)
        {
            static const unsigned char kFlagBytes[] = { 0xA9, 0x00, 0x00, 0x04, 0x00, 0x74, 0x18, 0xA0, 0xE6, 0x97,
                                                        0x61, 0x00, 0x84, 0xC0, 0x74, 0x0F };
            PatchJump("Strecke Objekt-Diagnose (B21)", kTrackFlags, kFlagBytes, sizeof(kFlagBytes),
                      reinterpret_cast<void *>(&TrackFlagDetour));
        }

        // B15: Listen der Render-Warteschlange für dx11z markieren (nur Markierung, das Spiel zeichnet unverändert).
        {
            static const unsigned char kStateCall[] = { 0xFF, 0x15, 0x7C, 0xD9, 0x6B, 0x00 };
            static const unsigned char kList4[] = { 0x8B, 0x4E, 0x10, 0x8B, 0x11 };
            static const unsigned char kDrain[] = { 0xE9, 0xC8, 0xF3, 0xFF, 0xFF };
            PatchJump("Warteschlange Liste 1 (B15)", 0x46666D, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList1Detour));
            PatchJump("Warteschlange Liste 2 (B15)", 0x4666B6, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList2Detour));
            PatchJump("Warteschlange Liste 3 (B15)", 0x466703, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList3Detour));
            PatchJump("Warteschlange Liste 4 (B15)", 0x466744, kList4, sizeof(kList4), reinterpret_cast<void *>(&QueueList4Detour));
            PatchJump("Warteschlange Ende (B15)", 0x467293, kDrain, sizeof(kDrain), reinterpret_cast<void *>(&QueueDrainDetour));
        }

        // B15: Mit Guard-Band (dx11z, [World] GuardBand) verwirft EAGL_CullMesh Meshes und Dreiecke erst hinter den
        // Guard-Grenzen (Clip-Code Byte 0, 0x3C) statt schon hinter dem Bildrand (Byte 1, 0x3C00). Teile knapp außerhalb
        // des Bildes kommen so bei dx11z an und erscheinen in der Wasserspiegelung. near/far (0x03) bleiben.
        if (g_guardBand)
        {
            static const unsigned char kMeshBytes[] = { 0xF7, 0xC3, 0x00, 0x00, 0x03, 0x3C };
            static const unsigned char kMeshPatch[] = { 0xF7, 0xC3, 0x00, 0x00, 0x3F, 0x00 };
            static const unsigned char kTriBytes[] = { 0x81, 0xE3, 0x03, 0x3C, 0x00, 0x00 };
            static const unsigned char kTriPatch[] = { 0x81, 0xE3, 0x3F, 0x00, 0x00, 0x00 };
            PatchBytes("Mesh-Verwerfen am Guard-Band (B15)", 0x5409E4, kMeshBytes, kMeshPatch, sizeof(kMeshBytes));
            for (std::uintptr_t site : { 0x540A79u, 0x540AD1u, 0x540B34u, 0x540B84u })
                PatchBytes("Dreieck-Verwerfen am Guard-Band (B15)", site, kTriBytes, kTriPatch, sizeof(kTriBytes));
        }

        if (g_guardBand && g_clipMargin > 0.0f)
        {
            static const unsigned char kClipRect[] = { 0x8B, 0x01, 0x57, 0xBA, 0x01, 0x00, 0x00, 0x00 };
            InstallHook("Clip-Rechteck mit Rand (B15)", 0x540820, kClipRect, sizeof(kClipRect), reinterpret_cast<void *>(&ClipRectHook),
                        &g_clipRectOrig);
            Log("B15: Clip-Rechteck + %.2f je Seite", g_clipMargin);
        }

        if (g_cullRadiusScale > 1.0f)
        {
            static const unsigned char kSphere[] = { 0x83, 0xEC, 0x0C, 0x8D, 0x44, 0x24, 0x00, 0x56 };
            InstallHook("Objekt-Kugeltest mit Rand (B15)", 0x539480, kSphere, sizeof(kSphere), reinterpret_cast<void *>(&SphereHook),
                        &g_sphereOrig);
            Log("B15: Kugeltest-Radius x %.2f", g_cullRadiusScale);
        }

        // Stand der Schalter, nach denen oben Hooks gesetzt wurden (ReloadConfig meldet Änderungen daran)
        g_hookSettings = HookSettings();
    }
}

// 12.4: Liste aller Autos (Spiel: 0x5E8B34, Zähler 0x5E8B58) und ihre Kapazität (9 oder [Cars] MaxCars), für
// dx11z und nfs5_enhanced (Interpolation), die die Liste selbst lesen. *list zeigt danach auf die aktuelle Liste.
extern "C" __declspec(dllexport) int LfspCarList(void *** list)
{
    if (list)
    {
        *list = reinterpret_cast<void **>(CarAddr(kCarList));
    }
    return g_maxCars;
}

// Zähler der Neuladungen von lfsp.ini ([General] ReloadKey). dx11z liest bei einer Änderung seine Werte nach.
extern "C" __declspec(dllexport) int LfspConfigGeneration()
{
    return g_configGeneration;
}

// B15: Liste der Render-Warteschlange, die gerade gezeichnet wird (0 = keine), für dx11z.
extern "C" __declspec(dllexport) int LfspQueueList()
{
    return g_queueList;
}

// Baujahr des Spielerautos im laufenden Rennen (0 = unbekannt / Menü), für dx11z (Lichtfarbe nach Baujahr, 9.9).
extern "C" __declspec(dllexport) int LfspPlayerCarYear()
{
    return InFrontend() ? 0 : g_playerYear;
}

// Farbton des Scheinwerferlichts nach Baujahr des Spielerautos (9.9): rgb[3] = Faktoren für die Lichtfarbe
// des Treibers. Rückgabe: Baujahr, 0 = kein Farbton (aus, Menü, Jahr unbekannt); rgb bleibt dann unverändert.
extern "C" __declspec(dllexport) int LfspHeadlightTint(float * rgb)
{
    float tint[3] = {};
    if (!rgb || !g_colourByYear || InFrontend() || !YearTint(g_playerYear, tint))
    {
        return 0;
    }
    rgb[0] = tint[0];
    rgb[1] = tint[1];
    rgb[2] = tint[2];
    return g_playerYear;
}

// Farbton für ein beliebiges Rennauto (Gegner-Scheinwerfer, 9.11): car = Fahrzeug-Objekt aus 0x5E8B34.
// Rückgabe: Baujahr, 0 = kein Farbton (aus, Menü, Auto unbekannt); rgb bleibt dann unverändert.
extern "C" __declspec(dllexport) int LfspHeadlightTintForCar(const void * car, float * rgb)
{
    if (!car || !rgb || !g_colourByYear || InFrontend())
    {
        return 0;
    }
    // Baujahr aus dem zuletzt aktualisierten Modell dieses Fahrzeug-Objekts (UpdateYear)
    const auto it = g_yearByCar.find(car);
    float tint[3] = {};
    if (it == g_yearByCar.end() || !YearTint(it->second, tint))
    {
        return 0;
    }
    rgb[0] = tint[0];
    rgb[1] = tint[1];
    rgb[2] = tint[2];
    return it->second;
}

// Fernlicht des Spielerautos (9.10): 0 = Abblendlicht, 1 = Fernlicht, dazwischen beim Überblenden.
// dx11z fragt das je Bild ab; die Taste wird bei jedem Aufruf gelesen.
extern "C" __declspec(dllexport) float LfspHighBeam()
{
    return UpdateHighBeam();
}

// Leuchten eines Modells (11.5d), model = [car + 0x74C]: je bekannte Leuchte Nummer (Byte in [model + 0x2D4]),
// Lage am Modell und Farbe 0xAARRGGBB. Bekannt ist eine Leuchte, sobald das Spiel sie einmal gezeichnet hat.
// Rückgabe: Anzahl der Einträge in out (höchstens max). LfspLamp steht in lfsp_api.h (gemeinsam mit dx11z).
extern "C" __declspec(dllexport) int LfspModelLamps(const void * model, LfspLamp * out, int max)
{
    const auto it = g_modelLamps.find(model);
    if (!out || max <= 0 || it == g_modelLamps.end())
    {
        return 0;
    }
    int count = 0;
    for (int n = 0; n < kLampSlots && count < max; ++n)
    {
        const LampInfo & slot = it->second.slots[n];
        if (!slot.lamp)
        {
            continue;
        }
        out[count].number = n;
        out[count].pos[0] = slot.pos[0];
        out[count].pos[1] = slot.pos[1];
        out[count].pos[2] = slot.pos[2];
        out[count].colour = slot.colour;
        ++count;
    }
    return count;
}

namespace
{
    // B49: Verdeck des Modells für den Niederschlag im Cockpit, 0 zu … 1 offen. Reihenfolge: Verdeck-Animation von LFSP
    // (Slot 1, Wert / max wie beim Motorgeräusch), noroof der .tpg (Modell + 0x2BC, R3DCar::IsOpenTop, 550 Spyder),
    // starres Verdeck Teil 41 der Rennvariante (offen = nicht die geschlossene Variante, wie ApplyMenuParts), sonst zu.
    float CabinRoof(void * model, int & source)
    {
        source = 0;
        const float max = SlotMax(model, kAnimSlotRoof);
        if (max > 0.0f)
        {
            source = 1;
            return std::fmin(std::fmax(SlotValue(model, kAnimSlotRoof) / max, 0.0f), 1.0f);
        }
        if (At<unsigned char>(model, 0x2BC) != 0)
        {
            source = 2;
            return 1.0f;
        }
        auto * car = At<unsigned char *>(model, kModelCar);
        const auto it = g_models.find(model);
        if (car && it != g_models.end())
        {
            const int race41 = reinterpret_cast<const int *>(car + kCarPartTable)[kPartStaticRoof];
            if (race41 != 0)
            {
                const int style = *reinterpret_cast<const int *>(car + kCarStyle) + 1;
                const int closed41 = TpgStyleValue(it->second.name, style, kPartStaticRoof);
                source = 3;
                return race41 != (closed41 > 0 ? closed41 : 1) ? 1.0f : 0.0f;
            }
        }
        return 0.0f;
    }
}

// B49 (BUGS.md §41): Blick vom Fahrersitz für den Niederschlag von dx11z, bei jedem Niederschlags-Draw gefragt.
// Fahrersitz = Kameratyp 0/1 (beide an drivercampos, Game_CamInitRace → 0x5CF620, KAMERA.md §1), nicht im
// Rückspiegel-Durchgang (Bit 0x10 in [0x627F43], R_DrawMirrorView), nicht Freecam oder Cinematic. Auch in der
// Wiederholung (Kamera-Liste 0, 2, 5). Lage und Achsen vom Zielauto der Kamera (CAMERA_BLOCKS[0] + 0).
extern "C" __declspec(dllexport) int LfspCabin(LfspCabinData * out)
{
    if (!out)
    {
        return 0;
    }
    *out = LfspCabinData{};
    out->version = 1;
    unsigned char * state = CamState(0);
    out->cameraType = CamType(0);
    unsigned reasons = 0;
    if (InFrontend())
    {
        out->reasons = 1;
        return 0;
    }
    if (out->cameraType < 0 || out->cameraType > 1)
    {
        reasons |= 2;
    }
    if ((At<unsigned char>(state, 0xC3) & 0x10) != 0)
    {
        reasons |= 4;
    }
    if (g_free.on)
    {
        reasons |= 8;
    }
    if (g_cineActive)
    {
        reasons |= 16;
    }
    unsigned char * car = At<unsigned char *>(state, 0);
    void * model = car ? At<void *>(car, 0x74C) : nullptr;
    if (!car || !model)
    {
        out->reasons = reasons | 32;
        return 0;
    }
    const float * pos = reinterpret_cast<const float *>(car + kCarPos);
    const float * vel = reinterpret_cast<const float *>(car + kCarVel);
    const float * axes[3] = { reinterpret_cast<const float *>(car + kCarRight), reinterpret_cast<const float *>(car + kCarUp),
                              reinterpret_cast<const float *>(car + kCarFwd) };
    float * outAxes[3] = { out->right, out->up, out->forward };
    const float * cam = reinterpret_cast<const float *>(state + 0x24);
    const float d[3] = { cam[0] - pos[0], cam[1] - pos[1], cam[2] - pos[2] };
    for (int a = 0; a < 3; ++a)
    {
        for (int j = 0; j < 3; ++j)
        {
            outAxes[a][j] = axes[a][j];
        }
        out->eye[a] = d[0] * axes[a][0] + d[1] * axes[a][1] + d[2] * axes[a][2];
        out->half[a] = At<float>(car, 0x3A8 + 4 * a);
    }
    out->speed = vel[0] * axes[2][0] + vel[1] * axes[2][1] + vel[2] * axes[2][2];
    out->roof = CabinRoof(model, out->roofSource);
    out->reasons = reasons;
    out->cockpit = reasons == 0 ? 1 : 0;
    return out->cockpit;
}

// Die Exporte müssen zu den Typen in lfsp_api.h passen, die dx11z benutzt.
static_assert(std::is_same_v<decltype(&LfspCabin), LfspCabinFn>);
static_assert(std::is_same_v<decltype(&LfspCarList), LfspCarListFn>);
static_assert(std::is_same_v<decltype(&LfspConfigGeneration), LfspConfigGenerationFn>);
static_assert(std::is_same_v<decltype(&LfspQueueList), LfspQueueListFn>);
static_assert(std::is_same_v<decltype(&LfspPlayerCarYear), LfspPlayerCarYearFn>);
static_assert(std::is_same_v<decltype(&LfspHeadlightTint), LfspHeadlightTintFn>);
static_assert(std::is_same_v<decltype(&LfspHeadlightTintForCar), LfspHeadlightTintForCarFn>);
static_assert(std::is_same_v<decltype(&LfspHighBeam), LfspHighBeamFn>);
static_assert(std::is_same_v<decltype(&LfspModelLamps), LfspModelLampsFn>);

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        Init(module);
    }
    return TRUE;
}
