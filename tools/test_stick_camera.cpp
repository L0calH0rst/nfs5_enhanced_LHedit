// Offline check of the stick camera ('src/subsystems/camera/stick_camera_math.h'), without the game. Not part of a build target:
//   cl /nologo /W4 /WX /EHsc /std:c++20 /utf-8 tools\test_stick_camera.cpp && test_stick_camera.exe
// Exit code 0 = all checks passed.

#include "../src/subsystems/camera/stick_camera_math.h"

#include <cstdio>
#include <cstring>

using namespace nfs5::stick_camera;

namespace
{
    int g_failed = 0;
    int g_checks = 0;

    void Check( bool ok, const char * what, float got, float want )
    {
        ++g_checks;
        if (!ok)
        {
            ++g_failed;
        }
        std::printf( "%s  %-66s %10.4f  (wanted %.4f)\n", ok ? "ok  " : "FAIL", what, got, want );
    }

    void Near( const char * what, float got, float want, float eps )
    {
        Check( std::fabs( got - want ) <= eps, what, got, want );
    }

    float Length( const float * v )
    {
        return std::sqrt( Dot( v, v ) );
    }

    // Rows as Game_CamShake builds them: forward to the target, right = up x forward, up = forward x right
    void LookAt( const float * pos, const float * target, float * rot, bool mirror )
    {
        float f[3] = { target[0] - pos[0], target[1] - pos[1], target[2] - pos[2] };
        const float n = Length( f );
        for (float & v : f)
        {
            v /= n;
        }
        const float h = std::sqrt( f[0] * f[0] + f[2] * f[2] );
        const float r[3] = { f[2] / h, 0.0f, -f[0] / h };
        const float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };
        for (int i = 0; i < 3; ++i)
        {
            rot[i] = mirror ? -r[i] : r[i];
            rot[3 + i] = u[i];
            rot[6 + i] = f[i];
        }
    }

    // Largest error of the rows against an orthonormal matrix
    float OrthoError( const float * rot )
    {
        float worst = 0.0f;
        for (int a = 0; a < 3; ++a)
        {
            for (int b = 0; b < 3; ++b)
            {
                worst = std::fmax( worst, std::fabs( Dot( rot + a * 3, rot + b * 3 ) - (a == b ? 1.0f : 0.0f) ) );
            }
        }
        return worst;
    }

    // Place of a point in the picture: x/z and y/z
    void Project( const float * pos, const float * rot, const float * point, float * xy )
    {
        const float d[3] = { point[0] - pos[0], point[1] - pos[1], point[2] - pos[2] };
        const float z = Dot( d, rot + 6 );
        xy[0] = Dot( d, rot ) / z;
        xy[1] = Dot( d, rot + 3 ) / z;
    }

    struct View
    {
        float m_Position[3];
        float m_Look[3];
        float m_Rotation[9];
    };

    const float PIVOT[3] = { 100.0f, 20.5f, -50.0f };

    View Chase( bool mirror, float height = 1.4f, float back = 5.0f )
    {
        View v = { { 100.0f, 20.0f + height, -50.0f - back }, { 100.0f, 21.3f, -50.0f }, {} };
        LookAt( v.m_Position, v.m_Look, v.m_Rotation, mirror );
        return v;
    }
}

int main()
{
    // 1 Signs: car at the pivot looks along +z, camera behind it
    {
        View v = Chase( false );
        Orbit( PIVOT, v.m_Position, v.m_Look, v.m_Rotation, 90.0f, 0.0f );
        Near( "stick right: the view turns to the right (+x)", v.m_Rotation[6], 1.0f, 0.05f );
        Near( "stick right: the camera moves to the left side of the car", v.m_Position[0], 95.0f, 1e-3f );
        v = Chase( true );
        const float right[3] = { v.m_Rotation[0], v.m_Rotation[1], v.m_Rotation[2] };
        Orbit( PIVOT, v.m_Position, v.m_Look, v.m_Rotation, 90.0f, 0.0f );
        Check( Dot( v.m_Rotation + 6, right ) > 0.95f, "mirror setting: also to the right of the picture", Dot( v.m_Rotation + 6, right ), 1.0f );
        v = Chase( false );
        const float before = v.m_Position[1];
        Orbit( PIVOT, v.m_Position, v.m_Look, v.m_Rotation, 0.0f, -40.0f );
        Check( v.m_Position[1] > before + 2.0f, "look down: the camera goes up", v.m_Position[1] - before, 3.0f );
        Check( v.m_Rotation[7] < -0.5f, "look down: forward points down", v.m_Rotation[7], -0.65f );

        State s;
        Params p;
        for (int i = 0; i < 60; ++i)
        {
            Step( s, p, 0.0f, -1.0f, -80.0f, 80.0f, 1.0f / 60.0f );
        }
        Check( s.m_Pitch > 0.0f, "stick up looks up", s.m_Pitch, 80.0f );
        s = State();
        p.m_InvertY = true;
        for (int i = 0; i < 60; ++i)
        {
            Step( s, p, 0.0f, -1.0f, -80.0f, 80.0f, 1.0f / 60.0f );
        }
        Check( s.m_Pitch < 0.0f, "InvertY: stick up looks down", s.m_Pitch, -80.0f );
    }

    // 2 Inside view: turn right goes to row 0, also with a tilted car and the mirror setting
    for (int mirror = 0; mirror < 2; ++mirror)
    {
        View v = Chase( mirror != 0, 0.2f, 5.0f );
        RotatePair( v.m_Rotation, v.m_Rotation + 3, 12.0f ); // car leans
        float base[9];
        std::memcpy( base, v.m_Rotation, sizeof( base ) );
        LookAround( v.m_Rotation, 90.0f, 0.0f );
        Near( "inside: 90 degrees looks along the old right row", Dot( v.m_Rotation + 6, base ), 1.0f, 1e-5f );
        LookAround( v.m_Rotation, -90.0f, 0.0f );
        LookAround( v.m_Rotation, 0.0f, 80.0f );
        Near( "inside: 80 degrees up", Dot( v.m_Rotation + 6, base + 3 ), std::sin( 80.0f / DEGREES ), 1e-5f );
        Check( OrthoError( v.m_Rotation ) < 1e-5f, "inside: rows stay orthonormal", OrthoError( v.m_Rotation ), 0.0f );
    }

    // 3 Full circle at several heights: distance, place of the car in the picture, no roll, no jump, closes after 360
    for (int mirror = 0; mirror < 2; ++mirror)
    {
        for (const float pitch : { -76.0f, -40.0f, 0.0f, 6.0f })
        {
            const View base = Chase( mirror != 0 );
            float d[3] = { base.m_Position[0] - PIVOT[0], base.m_Position[1] - PIVOT[1], base.m_Position[2] - PIVOT[2] };
            const float dist = Length( d );
            float baseXy[2];
            Project( base.m_Position, base.m_Rotation, PIVOT, baseXy );
            float distError = 0.0f, place = 0.0f, roll = 0.0f, ortho = 0.0f, step = 0.0f;
            View last = base;
            for (int i = 0; i <= 1440; ++i)
            {
                View v = base;
                Orbit( PIVOT, v.m_Position, v.m_Look, v.m_Rotation, Wrap( i * 0.25f ), pitch );
                for (int k = 0; k < 3; ++k)
                {
                    d[k] = v.m_Position[k] - PIVOT[k];
                }
                distError = std::fmax( distError, std::fabs( Length( d ) - dist ) );
                float xy[2];
                Project( v.m_Position, v.m_Rotation, PIVOT, xy );
                place = std::fmax( place, std::fmax( std::fabs( xy[0] - baseXy[0] ), std::fabs( xy[1] - baseXy[1] ) ) );
                roll = std::fmax( roll, std::fabs( v.m_Rotation[1] ) );
                ortho = std::fmax( ortho, OrthoError( v.m_Rotation ) );
                if (i > 0)
                {
                    const float m[3] = { v.m_Position[0] - last.m_Position[0], v.m_Position[1] - last.m_Position[1], v.m_Position[2] - last.m_Position[2] };
                    step = std::fmax( step, Length( m ) );
                }
                last = v;
            }
            std::printf( "      mirror %d, pitch %.0f, distance %.2f m, height above the pivot %.2f m\n", mirror, pitch, dist,
                        last.m_Position[1] - PIVOT[1] );
            Check( distError < 1e-3f, "circle: distance to the car", distError, 0.0f );
            Check( place < 1e-3f, "circle: car stays at its place in the picture", place, 0.0f );
            Check( roll < 1e-4f, "circle: horizon stays level", roll, 0.0f );
            Check( ortho < 1e-4f, "circle: rows stay orthonormal", ortho, 0.0f );
            Check( step < dist * 0.25f / DEGREES * 1.05f, "circle: largest way per 0.25 degrees, also at 180", step,
                  dist * 0.25f / DEGREES );
        }
    }

    // 4 Stick held to the side: wraps at 180 without a jump of the camera, same angle at every frame rate
    {
        float total[3] = {};
        float raw60 = 0.0f;
        const float rates[3] = { 30.0f, 60.0f, 240.0f };
        for (int r = 0; r < 3; ++r)
        {
            State s;
            Params p;
            const float dt = 1.0f / rates[r];
            float lastYaw = 0.0f;
            float worst = 0.0f;
            View last = Chase( false );
            for (int i = 0; i < static_cast<int>(4.0f * rates[r] + 0.5f); ++i)
            {
                Step( s, p, 1.0f, 0.0f, -80.0f, 5.0f, dt );
                total[r] += Wrap( s.m_Yaw - lastYaw );
                lastYaw = s.m_Yaw;
                View v = Chase( false );
                Orbit( PIVOT, v.m_Position, v.m_Look, v.m_Rotation, s.m_Yaw, s.m_Pitch );
                const float m[3] = { v.m_Position[0] - last.m_Position[0], v.m_Position[1] - last.m_Position[1], v.m_Position[2] - last.m_Position[2] };
                worst = std::fmax( worst, Length( m ) / dt );
                last = v;
            }
            Check( worst < 5.1f * 150.0f / DEGREES * 1.02f, "held 4 s: speed of the camera in m/s (no jump)", worst,
                  5.08f * 150.0f / DEGREES );
            raw60 = total[1];
        }
        Near( "held 4 s: way in degrees at 60 fps", raw60, 150.0f * (4.0f - ACCEL_TIME), 0.5f );
        Near( "30 fps against 240 fps", total[0], total[2], 0.05f );
    }

    // 5 Letting go: waits, then comes back smoothly on the shorter way, the same at every frame rate
    for (const float start : { 170.0f, -170.0f, 60.0f })
    {
        float after[3] = {};
        const float rates[3] = { 30.0f, 60.0f, 240.0f };
        for (int r = 0; r < 3; ++r)
        {
            State s;
            Params p;
            s.m_Yaw = start;
            s.m_Pitch = -50.0f;
            s.m_Idle = 0.0f;
            s.m_Weight = 1.0f;
            const float dt = 1.0f / rates[r];
            float atWait = 0.0f, fastest = 0.0f, past = 0.0f, jerk = 0.0f, lastV = 0.0f;
            float done = -1.0f;
            for (int i = 1; i <= static_cast<int>(8.0f * rates[r]); ++i)
            {
                const float yaw = s.m_Yaw;
                Step( s, p, 0.0f, 0.0f, -80.0f, 5.0f, dt );
                const float t = i * dt;
                if (t < 0.95f)
                {
                    atWait = std::fmax( atWait, std::fabs( s.m_Yaw - start ) );
                }
                const float v = (s.m_Yaw - yaw) / dt;
                fastest = std::fmax( fastest, std::fabs( v ) );
                jerk = std::fmax( jerk, std::fabs( v - lastV ) );
                lastV = v;
                past = std::fmax( past, -s.m_Yaw * (start > 0.0f ? 1.0f : -1.0f) );
                if (std::fabs( t - 2.0f ) < dt * 0.5f)
                {
                    after[r] = s.m_Yaw;
                }
                if (done < 0.0f && AtRest( s ))
                {
                    done = t;
                }
            }
            if (r == 2)
            {
                std::printf( "      from %.0f degrees: at rest after %.2f s\n", start, done );
                Near( "return: stands still for the waiting time", atWait, 0.0f, 1e-4f );
                Check( fastest < std::fabs( start ) * RETURN_RATE / 2.718f * 1.02f, "return: fastest turn, degrees/s", fastest,
                      std::fabs( start ) * RETURN_RATE / 2.718f );
                Check( past < 0.01f, "return: does not swing past the middle", past, 0.0f );
                Check( jerk < 10.0f, "return: change of speed per frame, degrees/s", jerk, 6.0f );
                Check( done > 0.0f && done < 6.5f, "return: exactly the view of the game at the end", done, 4.0f );
            }
        }
        Near( "return: 30 fps against 240 fps after 2 s", after[0], after[2], 6.0f );
    }

    // 6 Let go while turning across 180: goes on to the shorter side
    {
        State s;
        Params p;
        p.m_ReturnDelay = 0.0f;
        s.m_Yaw = 178.0f;
        s.m_YawSpeed = 150.0f;
        s.m_Weight = 1.0f;
        float worst = 0.0f;
        for (int i = 0; i < 1200; ++i)
        {
            const float yaw = s.m_Yaw;
            Step( s, p, 0.0f, 0.0f, -80.0f, 5.0f, 1.0f / 240.0f );
            worst = std::fmax( worst, std::fabs( Wrap( s.m_Yaw - yaw ) ) );
        }
        Check( worst < 1.0f, "let go across 180: largest step per frame at 240 fps", worst, 0.8f );
        Near( "let go across 180: back at 0", s.m_Yaw, 0.0f, 0.02f );
    }

    // 7 Return = 0 stays; the limits hold and do not wind up; the pause (dt 0) changes nothing
    {
        State s;
        Params p;
        p.m_Return = false;
        for (int i = 0; i < 600; ++i)
        {
            Step( s, p, 0.7f, 1.0f, -76.0f, 6.0f, 1.0f / 60.0f );
        }
        Near( "limit from above", s.m_Pitch, -76.0f, 1e-4f );
        for (int i = 0; i < 12; ++i)
        {
            Step( s, p, 0.0f, -1.0f, -76.0f, 6.0f, 1.0f / 60.0f );
        }
        Check( s.m_Pitch > -74.0f, "leaves the limit at once (0.2 s)", s.m_Pitch, -70.0f );
        for (int i = 0; i < 120; ++i)
        {
            Step( s, p, 0.0f, 0.0f, -76.0f, 6.0f, 1.0f / 60.0f );
        }
        const State rest = s;
        for (int i = 0; i < 6000; ++i)
        {
            Step( s, p, 0.0f, 0.0f, -76.0f, 6.0f, 1.0f / 60.0f );
        }
        Near( "Return 0: stays turned (side)", s.m_Yaw, rest.m_Yaw, 1e-3f );
        Near( "Return 0: stays turned (height)", s.m_Pitch, rest.m_Pitch, 1e-3f );
        State paused = rest;
        paused.m_YawSpeed = 40.0f;
        for (int i = 0; i < 100; ++i)
        {
            Step( paused, p, 0.0f, 0.0f, -76.0f, 6.0f, 0.0f );
        }
        Near( "pause: angle stands still", paused.m_Yaw, rest.m_Yaw, 1e-4f );
        Near( "pause: speed is kept", paused.m_YawSpeed, 40.0f, 1e-4f );
        State idle;
        Step( idle, Params(), 0.0f, 0.0f, -76.0f, 6.0f, 1.0f / 60.0f );
        Check( AtRest( idle ), "stick never touched: nothing changes", idle.m_Weight, 0.0f );
    }

    // 8 After a wall or the ground moved the camera, the look target keeps its place in the picture
    {
        View v = Chase( false );
        Orbit( PIVOT, v.m_Position, v.m_Look, v.m_Rotation, 130.0f, -25.0f );
        float a[2];
        float b[2];
        Project( v.m_Position, v.m_Rotation, v.m_Look, a );
        const float to[3] = { v.m_Position[0] + 1.2f, v.m_Position[1] + 0.8f, v.m_Position[2] - 0.9f };
        AimAgain( v.m_Rotation, v.m_Look, v.m_Position, to );
        Project( to, v.m_Rotation, v.m_Look, b );
        Near( "wall: target left/right in the picture", b[0], a[0], 1e-4f );
        Near( "wall: target up/down in the picture", b[1], a[1], 1e-4f );
        Check( OrthoError( v.m_Rotation ) < 1e-5f, "wall: rows stay orthonormal", OrthoError( v.m_Rotation ), 0.0f );
    }

    // 9 Out of the car: from the side into the box the height grows without a jump and ends above the roof
    {
        const float car[3] = { 0.0f, 0.0f, 0.0f };
        const float r[3] = { 1.0f, 0.0f, 0.0f }, u[3] = { 0.0f, 1.0f, 0.0f }, f[3] = { 0.0f, 0.0f, 1.0f };
        const float half[3] = { 0.9f, 0.65f, 2.1f };
        float last = 0.2f, step = 0.0f, inside = 10.0f;
        for (int i = 0; i <= 400; ++i)
        {
            float pos[3] = { 4.0f - i * 0.01f, 0.2f, 0.0f };
            AvoidCar( pos, car, r, u, f, half, 1.0f );
            step = std::fmax( step, std::fabs( pos[1] - last ) );
            last = pos[1];
            if (pos[0] < half[0])
            {
                inside = std::fmin( inside, pos[1] );
            }
        }
        Check( step < 0.02f, "car box: largest change of height per cm", step, 0.0164f );
        Check( inside > half[1] + 0.6f, "car box: height above the car's middle inside the box", inside, 1.35f );
    }

    // 10 Input words as the controller menu writes them (0x51CC00), pad = device 1
    {
        const struct { const char * m_Name; std::uint32_t m_Word; int m_Way; } words[] =
        {
            { "word: look left on Z-", 0x12800101u, 0 }, { "word: look right on Z+", 0x1280FF01u, 0 },
            { "word: look behind on Rz+", 0x1580FF01u, 1 }, { "word: look forward on Rz-", 0x15800101u, 1 },
            { "word: accelerate on Ry+", 0x1480FF01u, -1 }, { "word: steer left on X-", 0x10800101u, -1 },
            { "word: button 2", 0x01000202u, -1 }, { "word: key U", 0x00001603u, -1 },
            { "word: Z of another device", 0x2280FF01u, -1 }, { "word: taken by the camera", 0x100u, -1 },
        };

        for (const auto & word : words)
        {
            const int way = RightStickWay( word.m_Word, 1 );
            Check( way == word.m_Way, word.m_Name, static_cast<float>(way), static_cast<float>(word.m_Way) );
        }
    }

    // 11 Up and down: slower than to the side, and a movement mostly to the side keeps the height without a hard step
    {
        const auto after = []( float x, float y )
        {
            State s;
            for (int i = 0; i < 240; ++i)
            {
                Step( s, Params(), x, y, -80.0f, 80.0f, 1.0f / 240.0f );
            }
            return s;
        };
        Near( "height: 1 s straight up, degrees", after( 0.0f, -1.0f ).m_Pitch, 37.5f * (1.0f - ACCEL_TIME), 0.2f );
        Near( "height: 1 s to the side with 0.2 up, height", after( 1.0f, -0.2f ).m_Pitch, 0.0f, 1e-4f );
        Check( after( 1.0f, -0.2f ).m_Yaw > 140.0f, "height: 1 s to the side with 0.2 up, side", after( 1.0f, -0.2f ).m_Yaw, 142.5f );
        Check( after( 0.86f, -0.5f ).m_Pitch < 6.0f, "height: 30 degrees off the side, height", after( 0.86f, -0.5f ).m_Pitch, 3.9f );
        float last = 0.0f, step = 0.0f;
        bool grows = true;
        for (int i = 0; i <= 900; ++i)
        {
            const float a = i * 0.1f / DEGREES;
            const float part = std::sin( a ) * HeightPart( std::cos( a ), std::sin( a ) );
            grows = grows && part >= last;
            step = std::fmax( step, part - last );
            last = part;
        }
        Check( grows && step < 0.01f, "height: grows softly with the direction, largest step per 0.1 degrees", step, 0.005f );
    }

    // 12 Camera key: back at the view of the game in HOME_TIME, softly, the same at every frame rate
    {
        Check( !CanGoHome( State() ), "key: nothing turned, the press goes to the game", 0.0f, 0.0f );
        State s;
        s.m_Yaw = 0.8f;
        Check( !CanGoHome( s ), "key: less than 1 degree, the press goes to the game", s.m_Yaw, 0.0f );
        s.m_Yaw = 0.0f;
        s.m_Pitch = -12.0f;
        Check( CanGoHome( s ), "key: only the height turned, puts back", s.m_Pitch, 0.0f );

        for (const float start : { 178.0f, -90.0f, 15.0f })
        {
            float half[2] = {};
            const float rates[2] = { 30.0f, 240.0f };
            for (int r = 0; r < 2; ++r)
            {
                const float dt = 1.0f / rates[r];
                State h;
                h.m_Yaw = start;
                h.m_Pitch = -20.0f;
                h.m_YawSpeed = 150.0f; // still turning, stick held
                h.m_Weight = 1.0f;
                h.m_Idle = 0.0f;
                GoHome( h );
                Check( !CanGoHome( h ), "key: the second press on the way back goes to the game", 0.0f, 0.0f );
                float done = 0.0f, fastest = 0.0f, weight = 1.0f, lastStep = 0.0f;
                bool falls = true;
                for (int i = 1; i <= 480 && done == 0.0f; ++i)
                {
                    const float yaw = h.m_Yaw;
                    Step( h, Params(), 1.0f, 0.0f, -80.0f, 5.0f, dt );
                    lastStep = std::fabs( Wrap( h.m_Yaw - yaw ) );
                    fastest = std::fmax( fastest, lastStep / dt );
                    falls = falls && h.m_Weight <= weight;
                    weight = h.m_Weight;
                    if (i == static_cast<int>(rates[r] / 10.0f + 0.5f))
                    {
                        half[r] = h.m_Yaw;
                    }
                    if (AtRest( h ))
                    {
                        done = i * dt;
                    }
                }
                Check( done >= HOME_TIME - 1e-3f && done <= HOME_TIME + dt + 1e-3f, "key: at rest after seconds", done, HOME_TIME );
                Check( falls, "key: the weight only falls", weight, 0.0f );
                if (r == 1)
                {
                    Check( lastStep < 0.2f, "key: last step per frame at 240 fps (no jump at the end)", lastStep, 0.1f );
                    Check( fastest < (std::fabs( start ) + 20.0f) * 1.5f / HOME_TIME, "key: fastest turn, degrees/s", fastest,
                          std::fabs( start ) * 1.5f / HOME_TIME );
                }
            }
            Near( "key: 30 fps against 240 fps after 0.1 s", half[0], half[1], 0.01f );
        }
    }

    // 13 Turned view: steady place of the camera behind the car
    {
        const float forward[3] = { 0.0f, 0.0f, 1.0f };
        const float view[3] = { 100.3f, 21.9f, -55.2f };
        const float block[3] = { 100.0f, 21.4f, -55.0f };
        float out[3];
        Base b;
        Steady( b, PIVOT, view, block, forward, 1.0f, 0.0f, out );
        const float jump[3] = { out[0] - view[0], out[1] - view[1], out[2] - view[2] };
        Check( std::fabs( jump[1] ) < 1e-3f && Length( jump ) < 0.35f, "steady: first touch, no jump in the height", jump[1], 0.0f );
        Steady( b, PIVOT, view, block, forward, 0.0f, 0.1f, out );
        Near( "steady: weight 0 is exactly the view of the game", out[1], view[1], 1e-6f );

        // Waves of the road: the camera of the game goes up and down 0.4 m, twice per second, at 240 fps
        b = Base();
        float low = 1000.0f, high = -1000.0f, step = 0.0f, last = 0.0f, lastStep = 0.0f, jerk = 0.0f;
        for (int i = 0; i < 2400; ++i)
        {
            const float wave[3] = { 100.0f, 21.4f + 0.4f * std::sin( i / 240.0f * 2.0f * 6.2831853f ), -55.0f };
            Steady( b, PIVOT, wave, wave, forward, 1.0f, 1.0f / 240.0f, out );
            if (i > 1200)
            {
                low = std::fmin( low, out[1] );
                high = std::fmax( high, out[1] );
                step = std::fmax( step, std::fabs( out[1] - last ) );
                jerk = std::fmax( jerk, std::fabs( out[1] - last - lastStep ) );
            }
            lastStep = out[1] - last;
            last = out[1];
        }
        Check( high - low < 0.12f, "steady: waves of 0.8 m, what is left in m", high - low, 0.08f );
        Check( step < 0.0035f && jerk < 1e-3f, "steady: largest step per frame at 240 fps in m", step, 0.002f );

        // Lag of 20 degrees in a curve: half of it is left; a spinning car makes no jump
        const float a = 200.0f / DEGREES;
        const float curve[3] = { PIVOT[0] + 5.0f * std::sin( a ), 21.4f, PIVOT[2] + 5.0f * std::cos( a ) };
        b = Base();
        for (int i = 0; i < 2400; ++i)
        {
            Steady( b, PIVOT, curve, curve, forward, 1.0f, 1.0f / 240.0f, out );
        }
        Near( "steady: lag of 20 degrees behind the turning car, left", Wrap( std::atan2( out[0] - PIVOT[0], out[2] - PIVOT[2] ) * DEGREES - 180.0f ),
             10.3f, 0.5f );
        float worst = 0.0f, lastSide = 0.0f;
        for (int i = 0; i <= 720; ++i)
        {
            const float f[3] = { std::sin( i * 0.5f / DEGREES ), 0.0f, std::cos( i * 0.5f / DEGREES ) };
            Steady( b, PIVOT, curve, curve, f, 1.0f, 1.0f / 240.0f, out );
            const float side = std::atan2( out[0] - PIVOT[0], out[2] - PIVOT[2] ) * DEGREES;
            worst = i > 0 ? std::fmax( worst, std::fabs( Wrap( side - lastSide ) ) ) : 0.0f;
            lastSide = side;
        }
        Check( worst < 0.27f, "steady: spinning car, largest step per 0.5 degrees", worst, 0.25f );
    }

    // 14 Look behind: when it starts and ends
    {
        const auto at = []( bool held, float size, float off, int way )
        {
            const float a = off / DEGREES;
            return HoldBehind( held, size * std::sin( a ), size * std::cos( a ) * way, way );
        };
        for (const int way : { -1, 1 })
        {
            Check( at( false, 1.0f, 0.0f, way ) && at( false, 0.9f, 20.0f, way ) && at( false, 0.9f, -20.0f, way ), "behind: a clear push starts it", 0.0f, 0.0f );
            Check( !at( false, 0.8f, 0.0f, way ) && !at( false, 1.0f, 30.0f, way ) && !at( false, 1.0f, -45.0f, way ), "behind: a weak or slanted push does not", 0.0f, 0.0f );
            Check( at( true, 0.65f, 0.0f, way ) && at( true, 1.0f, 35.0f, way ), "behind: held through small changes", 0.0f, 0.0f );
            Check( !at( true, 0.55f, 0.0f, way ) && !at( true, 1.0f, 45.0f, way ) && !at( true, 0.0f, 0.0f, way ), "behind: ends when let go", 0.0f, 0.0f );
            Check( !at( false, 1.0f, 180.0f, way ) && !at( false, 1.0f, 90.0f, way ), "behind: not to the other side", 0.0f, 0.0f );
        }
        Check( HoldBehind( false, 0.0f, -1.0f, -1 ) && !HoldBehind( false, 0.0f, 1.0f, -1 ), "behind: way -1 is the stick pushed forward", 0.0f, 0.0f );
        Check( !HoldBehind( false, 0.0f, -1.0f, 0 ) && !PointsBehind( 0.0f, -1.0f, 0, 25.0f ), "behind: switched off", 0.0f, 0.0f );
    }

    // 15 Look behind, outside views: straight in front of the car in the very first frame, looks at it, same distance
    for (const float heading : { 0.0f, 100.0f, -135.0f })
    {
        for (const float slope : { 0.0f, 10.0f, -10.0f })
        {
            const float h = heading / DEGREES;
            const float p = slope / DEGREES;
            const float fwd[3] = { std::sin( h ) * std::cos( p ), std::sin( p ), std::cos( h ) * std::cos( p ) };
            // The camera of the game: 12 degrees above the car's own axis, lags 25 degrees to the side
            const float e = (12.0f - slope) / DEGREES;
            const float side = (heading + 180.0f + 25.0f) / DEGREES;
            const float block[3] = { PIVOT[0] + 5.0f * std::cos( e ) * std::sin( side ), PIVOT[1] + 5.0f * std::sin( e ),
                                     PIVOT[2] + 5.0f * std::cos( e ) * std::cos( side ) };
            float look[3] = { PIVOT[0], PIVOT[1] + 0.8f, PIVOT[2] };
            float f[3] = { look[0] - block[0], look[1] - block[1], look[2] - block[2] };
            const float size = Length( f );
            const float level = std::sqrt( f[0] * f[0] + f[2] * f[2] );
            for (float & v : f) v /= size;
            float rot[9] = { f[2] * size / level, 0.0f, -f[0] * size / level, 0.0f, 0.0f, 0.0f, f[0], f[1], f[2] };
            rot[3] = f[1] * rot[2] - f[2] * rot[1];
            rot[4] = f[2] * rot[0] - f[0] * rot[2];
            rot[5] = f[0] * rot[1] - f[1] * rot[0];
            Base b;
            float pos[3];
            BehindBase( b, PIVOT, block, fwd, 0.0f, pos );
            AimAgain( rot, look, block, pos );
            Orbit( PIVOT, pos, look, rot, 180.0f, 0.0f );
            const float d[3] = { pos[0] - PIVOT[0], pos[1] - PIVOT[1], pos[2] - PIVOT[2] };
            Near( "behind: camera in front of the car, degrees off", Wrap( std::atan2( d[0], d[2] ) * DEGREES - heading ), 0.0f, 0.01f );
            Near( "behind: distance", Length( d ), 5.0f, 0.001f );
            Near( "behind: height angle, the road counts", Elevation( pos, PIVOT ), 12.0f + slope, 0.01f );
            const float to[3] = { look[0] - pos[0], look[1] - pos[1], look[2] - pos[2] };
            Near( "behind: looks at the car", Dot( rot + 6, to ) / Length( to ), 1.0f, 1e-4f );
            Near( "behind: level horizon", rot[1], 0.0f, 1e-4f );
        }
    }

    // 16 Look behind, inside views: exactly the other way, the same up
    {
        float rot[9] = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
        LookAround( rot, 180.0f, 0.0f );
        Check( rot[8] < -0.99999f && rot[0] < -0.99999f && rot[4] > 0.99999f, "behind: inside view turned by 180 degrees", rot[8], -1.0f );
    }

    // 17 Sound: the listener gets the change of the view, whatever sign the right axis has in either of them
    {
        // Direction of a sound as the game works it out from the listener, degrees to the right of forward
        const auto direction = []( const float * listener, const float * at )
        {
            const float d[3] = { at[0] - listener[0], at[1] - listener[1], at[2] - listener[2] };
            return std::atan2( Dot( d, listener + 3 ), Dot( d, listener + 9 ) ) * DEGREES;
        };
        const auto apart = []( const float * a, const float * b )
        {
            const float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
            return Length( d );
        };

        float worst_turn = 0.0f;
        float worst_place = 0.0f;
        float worst_ortho = 0.0f;
        for (const bool mirror : { false, true })
        {
            for (const bool other_sign : { false, true })
            {
                for (const bool outside : { false, true })
                {
                    for (float yaw = -180.0f; yaw <= 180.0f; yaw += 15.0f)
                    {
                        for (const float pitch : { -30.0f, 0.0f, 20.0f })
                        {
                            float before[12] = { PIVOT[0] + 3.0f, PIVOT[1] + 1.4f, PIVOT[2] - 4.5f };
                            float look[3] = { PIVOT[0], PIVOT[1] + 0.8f, PIVOT[2] };
                            LookAt( before, look, before + 3, mirror );
                            float after[12];
                            std::memcpy( after, before, sizeof( after ) );
                            if (outside)
                            {
                                Orbit( PIVOT, after, look, after + 3, yaw, pitch );
                            }
                            else
                            {
                                LookAround( after + 3, yaw, pitch );
                            }
                            after[0] += 0.3f; // a wall and the ground
                            after[1] += 0.2f;
                            float listener[12];
                            std::memcpy( listener, before, sizeof( listener ) );
                            const float sign = other_sign ? -1.0f : 1.0f;
                            for (int i = 3; i < 6; ++i)
                            {
                                listener[i] *= sign;
                            }
                            const Turned t = Compare( before, after, outside ? PIVOT : nullptr );
                            TurnListener( t, outside ? PIVOT : nullptr, listener );
                            worst_place = std::fmax( worst_place, apart( listener, after ) );
                            worst_ortho = std::fmax( worst_ortho, OrthoError( listener + 3 ) );
                            for (int i = 0; i < 9; ++i)
                            {
                                worst_turn = std::fmax( worst_turn, std::fabs( listener[3 + i] * (i < 3 ? sign : 1.0f) - after[3 + i] ) );
                            }
                        }
                    }
                }
            }
        }
        Near( "sound: listener looks as the view, all turns and signs", worst_turn, 0.0f, 1e-4f );
        Near( "sound: listener stands where the view is", worst_place, 0.0f, 1e-3f );
        Near( "sound: axes stay straight", worst_ortho, 0.0f, 1e-4f );

        // Look behind: a car behind on the left is on the right afterwards, the way there has no jump
        for (const bool mirror : { false, true })
        {
            float before[12] = { PIVOT[0], PIVOT[1] + 1.2f, PIVOT[2] - 5.0f };
            float look[3] = { PIVOT[0], PIVOT[1] + 0.8f, PIVOT[2] };
            LookAt( before, look, before + 3, mirror );
            float after[12];
            std::memcpy( after, before, sizeof( after ) );
            Orbit( PIVOT, after, look, after + 3, 180.0f, 0.0f );
            const Turned target = Compare( before, after, PIVOT );
            const float side = mirror ? 1.0f : -1.0f; // left in the picture
            const float other[3] = { PIVOT[0] + side * 6.0f, PIVOT[1], PIVOT[2] - 15.0f };
            const float start = direction( before, other );
            const float end = direction( after, other );
            Check( start < -100.0f && end > 5.0f && end < 60.0f, "sound: car behind left is ahead right when looking behind", end, 17.0f );

            Turned now;
            float last = start;
            float biggest = 0.0f;
            float nearest = 1.0e6f;
            float farthest = 0.0f;
            int ticks = 0;
            for (; ticks < 40; ++ticks)
            {
                Follow( now, target, LISTEN_TICK );
                float listener[12];
                std::memcpy( listener, before, sizeof( listener ) );
                TurnListener( now, PIVOT, listener );
                const float is = direction( listener, other );
                biggest = std::fmax( biggest, std::fabs( Wrap( is - last ) ) );
                last = is;
                nearest = std::fmin( nearest, apart( listener, PIVOT ) );
                farthest = std::fmax( farthest, apart( listener, PIVOT ) );
                if (std::memcmp( now.m_Quat, target.m_Quat, sizeof( now.m_Quat ) ) == 0 && apart( now.m_Shift, target.m_Shift ) == 0.0f)
                    break;
            }
            Near( "sound: look behind, ends at the view", Wrap( last - end ), 0.0f, 0.05f );
            Check( ticks + 1 <= 7, "sound: look behind, ticks of 1/32 s", static_cast<float>(ticks + 1), 7.0f );
            Check( biggest < 60.0f, "sound: look behind, biggest step of the direction", biggest, 60.0f );
            Near( "sound: look behind, own car never nearer", nearest, apart( before, PIVOT ), 0.02f );
            Near( "sound: look behind, own car never farther", farthest, apart( before, PIVOT ), 0.02f );

            for (int i = 0; i < 8; ++i)
            {
                Follow( now, Turned(), LISTEN_TICK );
            }
            Check( Straight( now ), "sound: back again, the listener of the game is left alone", 0.0f, 0.0f );
        }

        // The stick itself, at its fastest setting: no delay
        Turned now;
        float late = 0.0f;
        for (float yaw = 0.0f; yaw < 720.0f; yaw += 500.0f * LISTEN_TICK)
        {
            float before[12] = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
            float after[12];
            std::memcpy( after, before, sizeof( after ) );
            LookAround( after + 3, yaw, 0.0f );
            Follow( now, Compare( before, after, nullptr ), LISTEN_TICK );
            TurnListener( now, nullptr, before );
            for (int i = 0; i < 9; ++i)
            {
                late = std::fmax( late, std::fabs( before[3 + i] - after[3 + i] ) );
            }
        }
        Near( "sound: follows the stick without delay", late, 0.0f, 1e-4f );
        Check( Straight( Turned() ), "sound: nothing turned", 0.0f, 0.0f );
    }

    std::printf( "%d checks, %d failed\n", g_checks, g_failed );
    return g_failed == 0 ? 0 : 1;
}
