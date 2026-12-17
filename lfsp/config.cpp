// Settings from lfsp.ini: the variables, LoadConfig/CheckConfig at start-up and ReloadConfig on the reload key.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Konfiguration ----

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

    int g_maxCars = kGameCars;                              // [Cars] MaxCars; 9 = Spiel unverändert
    std::uint8_t * g_carLimitNew[kCarLimitRegionCount] = {}; // neuer Ort je Bereich (nullptr = nicht verlegt)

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
    void LoadConfig(const std::string & iniPath, bool reload)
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
}
