#pragma once

// The calculations of the stick camera without any game address, 'tools/test_stick_camera.cpp' checks the same code
// outside the game.
// World: x right, y up, z forward (left handed like the game). Rotation: 9 floats, rows right (x of the picture, negated
// with the mirror setting of the game), up, forward. Angles in degrees.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nfs5::stick_camera
{
    constexpr float DEGREES = 57.2957795f;

    struct Params
    {
        float m_Speed = 150.0f;      // degrees per second to the side at full deflection
        bool m_InvertY = false;      // stick up = look down
        bool m_Return = true;        // back to the view of the game after the stick is let go
        float m_ReturnDelay = 1.0f;  // seconds until then
        float m_HeightShare = 0.25f; // speed up and down as a share of m_Speed
    };

    struct State
    {
        float m_Yaw = 0.0f;          // the view turned to the right of the picture, -180..180
        float m_Pitch = 0.0f;        // the view turned up
        float m_YawSpeed = 0.0f;     // speeds, degrees per second
        float m_PitchSpeed = 0.0f;
        float m_Idle = 1.0e6f;       // seconds since the stick was let go
        float m_Weight = 0.0f;       // 0 = view of the game (and of other plugins), 1 = stick camera

        // Way back after the camera key: seconds since the key, -1 = not under way, and where it started
        float m_Home = -1.0f;
        float m_HomeFrom[5] = {};    // yaw, pitch, their speeds, weight
        float m_HomeLeft = 1.0f;     // 1 -> 0 on the way back, else 1
    };

    // The place of the camera behind the car while the view is turned, see 'Steady'
    struct Base
    {
        bool m_Valid = false;
        float m_Distance = 0.0f;     // from the pivot
        float m_Height = 0.0f;       // height angle seen from the pivot, degrees
        float m_LagLess = 0.0f;      // share of the lag to the side that is taken off
    };

    constexpr float STICK_CURVE = 1.6f;    // fine control near the centre
    constexpr float STICK_MIN = 0.02f;     // below: not touched (the dead zone is already taken off)
    constexpr float ACCEL_TIME = 0.05f;    // seconds, start and stop softly
    constexpr float WEIGHT_TIME = 0.1f;    // seconds, from the view of the game to the stick camera
    constexpr float HOME_TIME = 0.28f;     // seconds, way back after the camera key
    constexpr float TURNED = 1.0f;         // degrees, from here on the view counts as turned away
    constexpr float SIDE_ONLY = 0.35f;     // share of up/down in the movement of the stick: below only the side counts,
    constexpr float HEIGHT_FULL = 0.85f;   // from here on the height counts fully (0.35 = 20 degrees, 0.85 = 58 degrees)
    constexpr float BASE_TIME = 0.8f;      // seconds, turned view: slow change of distance and height behind the car
    constexpr float LAG_LESS = 0.5f;       // turned view: this share of the lag behind the turning car is taken off
    constexpr float BEHIND_PRESS = 0.85f;  // look behind: deflection from which on it starts, and up to 25 degrees off the way
    constexpr float BEHIND_RELEASE = 0.6f; // below it ends, or more than 40 degrees off the way
    constexpr float BEHIND_PRESS_ANGLE = 25.0f;
    constexpr float BEHIND_RELEASE_ANGLE = 40.0f;
    constexpr float RETURN_RATE = 3.0f;    // 1/s, critically damped way back (from 180 degrees at most 200 degrees/s)

    // The way of the right stick an input word of the game uses: 0 left/right, 1 up/down, -1 something else.
    // Word: source type in the low byte (1 analog), axis at bit 24 (2 Z, 5 Rz), device at bit 28.
    inline int RightStickWay( std::uint32_t word, int device )
    {
        if ((word & 0xFF) != 1 || static_cast<int>(word >> 28) != device)
            return -1;

        const std::uint32_t axis = (word >> 24) & 7;
        return axis == 2 ? 0 : (axis == 5 ? 1 : -1);
    }

    inline float Clamp( float v, float lo, float hi )
    {
        return std::fmax( lo, std::fmin( v, hi ) );
    }

    inline float Dot( const float * a, const float * b )
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    inline float Approach( float value, float target, float tau, float dt )
    {
        return target + (value - target) * std::exp( -dt / tau );
    }

    inline float Wrap( float deg )
    {
        deg = std::fmod( deg + 180.0f, 360.0f );
        return (deg <= 0.0f ? deg + 360.0f : deg) - 180.0f; // -180 < result <= 180
    }

    inline bool Touched( float x, float y )
    {
        return x * x + y * y > STICK_MIN * STICK_MIN;
    }

    inline float SmoothStep( float t )
    {
        t = Clamp( t, 0.0f, 1.0f );
        return t * t * (3.0f - 2.0f * t);
    }

    // How much of up/down counts: a movement mostly to the side keeps the height, without a hard step in between.
    inline float HeightPart( float x, float y )
    {
        const float size = std::sqrt( x * x + y * y );
        return size > 0.0f ? SmoothStep( (std::fabs( y ) / size - SIDE_ONLY) / (HEIGHT_FULL - SIDE_ONLY) ) : 0.0f;
    }

    // Does the stick point the way of looking behind? way: -1 = pushed forward (up), 1 = pulled back, 0 = off.
    // angle: how far off that way still counts, degrees.
    inline bool PointsBehind( float x, float y, int way, float angle )
    {
        const float size = std::sqrt( x * x + y * y );
        return way != 0 && size > STICK_MIN && y * static_cast<float>(way) >= size * std::cos( angle / DEGREES );
    }

    // Look behind, held: is it still or again on? The start needs a clear push, the end comes later, so it does not flicker.
    inline bool HoldBehind( bool held, float x, float y, int way )
    {
        const float size = held ? BEHIND_RELEASE : BEHIND_PRESS;
        return x * x + y * y >= size * size && PointsBehind( x, y, way, held ? BEHIND_RELEASE_ANGLE : BEHIND_PRESS_ANGLE );
    }

    // Is there something the camera key can put back? Not once the way back is under way, the next press is for the game.
    inline bool CanGoHome( const State & s )
    {
        return s.m_Home < 0.0f && std::fmax( std::fabs( s.m_Yaw ), std::fabs( s.m_Pitch ) ) > TURNED;
    }

    inline void GoHome( State & s )
    {
        s.m_Home = 0.0f;
        s.m_HomeFrom[0] = s.m_Yaw;
        s.m_HomeFrom[1] = s.m_Pitch;
        s.m_HomeFrom[2] = s.m_YawSpeed;
        s.m_HomeFrom[3] = s.m_PitchSpeed;
        s.m_HomeFrom[4] = s.m_Weight;
        s.m_HomeLeft = 1.0f;
    }

    // Way back to the view of the game in HOME_TIME, starts with the speed the view has and ends at rest.
    inline void StepHome( State & s, float dt )
    {
        s.m_Home += dt;
        const float t = s.m_Home / HOME_TIME;
        if (t >= 1.0f)
        {
            s = State();
            return;
        }
        const float left = 1.0f - SmoothStep( t );
        const float swing = t * (1.0f - t) * (1.0f - t) * HOME_TIME;
        s.m_Yaw = Wrap( s.m_HomeFrom[0] * left + s.m_HomeFrom[2] * swing );
        s.m_Pitch = s.m_HomeFrom[1] * left + s.m_HomeFrom[3] * swing;
        s.m_Weight = s.m_HomeFrom[4] * left;
        s.m_HomeLeft = left;
    }

    // Nothing left to do: the view of the game stays exactly as it is.
    inline bool AtRest( const State & s )
    {
        return s.m_Yaw == 0.0f && s.m_Pitch == 0.0f && s.m_YawSpeed == 0.0f && s.m_PitchSpeed == 0.0f && s.m_Weight == 0.0f;
    }

    // Speed towards target within ACCEL_TIME. The way is the exact integral, so it does not depend on the frame rate.
    inline void Turn( float & angle, float & speed, float target, float dt )
    {
        const float e = std::exp( -dt / ACCEL_TIME );
        angle += target * dt + (speed - target) * ACCEL_TIME * (1.0f - e);
        speed = target + (speed - target) * e;
    }

    // Critically damped spring to 0, exact solution.
    inline void ComeBack( float & angle, float & speed, float dt )
    {
        const float b = speed + RETURN_RATE * angle;
        const float e = std::exp( -RETURN_RATE * dt );
        angle = (angle + b * dt) * e;
        speed = b * e - RETURN_RATE * angle;
    }

    // One frame. x/y: stick -1..1, right and down positive (as SDL). minPitch <= 0 <= maxPitch: limits of pitch.
    inline void Step( State & s, const Params & p, float x, float y, float minPitch, float maxPitch, float dt )
    {
        if (s.m_Home >= 0.0f)
        {
            StepHome( s, dt );
            s.m_Pitch = Clamp( s.m_Pitch, minPitch, maxPitch );
            return;
        }
        const bool touched = Touched( x, y );
        s.m_Idle = touched ? 0.0f : std::fmin( s.m_Idle + dt, 1.0e6f );
        if (!touched && p.m_Return && s.m_Idle > p.m_ReturnDelay)
        {
            ComeBack( s.m_Yaw, s.m_YawSpeed, dt );
            ComeBack( s.m_Pitch, s.m_PitchSpeed, dt );
        }
        else
        {
            float yawT = 0.0f;
            float pitchT = 0.0f;
            if (touched)
            {
                const float size = std::fmin( std::sqrt( x * x + y * y ), 1.0f );
                const float gain = std::pow( size, STICK_CURVE - 1.0f ) * p.m_Speed;
                yawT = x * gain;
                pitchT = (p.m_InvertY ? y : -y) * gain * p.m_HeightShare * HeightPart( x, y );
            }
            Turn( s.m_Yaw, s.m_YawSpeed, yawT, dt );
            Turn( s.m_Pitch, s.m_PitchSpeed, pitchT, dt );
        }
        s.m_Yaw = Wrap( s.m_Yaw );
        const float pitch = Clamp( s.m_Pitch, minPitch, maxPitch );
        if (pitch != s.m_Pitch)
        {
            s.m_Pitch = pitch;
            s.m_PitchSpeed = 0.0f;
        }
        // Weight: 1 as long as the stick is used or the view is turned away, 0 again at the view of the game
        const float away = std::fmin( std::fmax( std::fabs( s.m_Yaw ), std::fabs( s.m_Pitch ) ) / 20.0f, 1.0f );
        const float target = touched ? 1.0f : SmoothStep( away );
        s.m_Weight = Approach( s.m_Weight, target, WEIGHT_TIME, dt );
        if (!touched && std::fabs( s.m_Yaw ) < 0.01f && std::fabs( s.m_Pitch ) < 0.01f && std::fabs( s.m_YawSpeed ) < 0.05f &&
            std::fabs( s.m_PitchSpeed ) < 0.05f && s.m_Weight < 0.002f)
        {
            const float idle = s.m_Idle;
            s = State();
            s.m_Idle = idle;
        }
    }

    // a -> a * c + b * s in the plane of a and b
    inline void RotatePair( float * a, float * b, float deg )
    {
        const float s = std::sin( deg / DEGREES );
        const float c = std::cos( deg / DEGREES );
        for (int i = 0; i < 3; ++i)
        {
            const float x = a[i];
            const float y = b[i];
            a[i] = x * c + y * s;
            b[i] = y * c - x * s;
        }
    }

    // Inside views: look around at the place, in the frame of the car. Right = right of the picture (row 0).
    inline void LookAround( float * rot, float yaw, float pitch )
    {
        RotatePair( rot + 6, rot, yaw );
        RotatePair( rot + 6, rot + 3, pitch );
    }

    // Turn around the vertical axis, positive = from +z towards +x (to the right)
    inline void TurnFlat( float * v, float deg )
    {
        const float s = std::sin( deg / DEGREES );
        const float c = std::cos( deg / DEGREES );
        const float x = v[0];
        const float z = v[2];
        v[0] = x * c + z * s;
        v[2] = z * c - x * s;
    }

    // Turn up (positive) in the vertical plane of the flat unit direction (fx, fz)
    inline void TurnUp( float * v, float fx, float fz, float deg )
    {
        const float s = std::sin( deg / DEGREES );
        const float c = std::cos( deg / DEGREES );
        const float f = v[0] * fx + v[2] * fz;
        const float nf = f * c - v[1] * s;
        v[1] = v[1] * c + f * s;
        v[0] += fx * (nf - f);
        v[2] += fz * (nf - f);
    }

    // +1 when row 0 points to the right of forward, -1 with the mirror setting
    inline float SideSign( const float * rot )
    {
        return rot[0] * rot[8] - rot[2] * rot[6] < 0.0f ? -1.0f : 1.0f;
    }

    // Height angle of the camera seen from the pivot, degrees
    inline float Elevation( const float * pos, const float * pivot )
    {
        const float dx = pos[0] - pivot[0];
        const float dz = pos[2] - pivot[2];
        return std::atan2( pos[1] - pivot[1], std::sqrt( dx * dx + dz * dz ) ) * DEGREES;
    }

    // Outside views: where the camera would stand without the stick, "out". The camera of the game (block) hangs behind the
    // car like on a rubber band and tips up and down with it. From behind that looks natural, but in a turned view it is a
    // swinging to the side and in the height. So distance and height angle change slowly there, and only a part of the lag
    // to the side is left. It starts exactly at the finished view of the game, so touching the stick moves nothing.
    // weight 0 = view of the game.
    inline void Steady( Base & b, const float * pivot, const float * view, const float * block, const float * carForward,
                        float weight, float dt, float * out )
    {
        const float d[3] = { block[0] - pivot[0], block[1] - pivot[1], block[2] - pivot[2] };
        const float distance = std::sqrt( Dot( d, d ) );
        const float height = Elevation( block, pivot );
        if (!b.m_Valid)
        {
            const float v[3] = { view[0] - pivot[0], view[1] - pivot[1], view[2] - pivot[2] };
            b.m_Valid = true;
            b.m_Distance = std::sqrt( Dot( v, v ) );
            b.m_Height = Elevation( view, pivot );
        }
        b.m_Distance = Approach( b.m_Distance, distance, BASE_TIME, dt );
        b.m_Height = Approach( b.m_Height, height, BASE_TIME, dt );
        b.m_LagLess = Approach( b.m_LagLess, LAG_LESS, BASE_TIME, dt );

        // Lag to the side: 0 straight behind the car. The part taken off fades out towards the front of the car, where the
        // shorter side changes, so a spinning car does not make the camera jump.
        const float side = std::atan2( d[0], d[2] ) * DEGREES;
        const float lag = (side - std::atan2( -carForward[0], -carForward[2] ) * DEGREES) / DEGREES;
        const float level = carForward[0] * carForward[0] + carForward[2] * carForward[2];
        const float less = b.m_LagLess * level * std::sin( lag ) * 0.5f * (1.0f + std::cos( lag )) * DEGREES;

        const float a = (side - less) / DEGREES;
        const float flat = b.m_Distance * std::cos( b.m_Height / DEGREES );
        const float steady[3] = { pivot[0] + flat * std::sin( a ), pivot[1] + b.m_Distance * std::sin( b.m_Height / DEGREES ),
                                  pivot[2] + flat * std::cos( a ) };
        for (int i = 0; i < 3; ++i)
        {
            out[i] = view[i] + (steady[i] - view[i]) * weight;
        }
    }

    // Outside views, look behind: where the camera stands before it is turned by 180 degrees. Straight behind the car
    // without the lag, so that it then stands straight in front of it, as with the look key of the game. On a slope the
    // camera behind the car is low and the one in front of it high (both keep their angle to the road): twice the slope.
    // The first frame starts at the right place at once.
    inline void BehindBase( Base & b, const float * pivot, const float * block, const float * carForward, float dt, float * out )
    {
        const float d[3] = { block[0] - pivot[0], block[1] - pivot[1], block[2] - pivot[2] };
        const float distance = std::sqrt( Dot( d, d ) );
        const float slope = std::asin( Clamp( carForward[1], -1.0f, 1.0f ) ) * DEGREES;
        const float height = Clamp( Elevation( block, pivot ) + 2.0f * slope, -20.0f, 85.0f );
        b.m_Distance = b.m_Valid ? Approach( b.m_Distance, distance, BASE_TIME, dt ) : distance;
        b.m_Height = b.m_Valid ? Approach( b.m_Height, height, BASE_TIME, dt ) : height;
        b.m_Valid = true;

        // A car standing on its nose has no direction, then the side of the camera counts.
        const bool level = carForward[0] * carForward[0] + carForward[2] * carForward[2] > 0.05f;
        const float side = level ? std::atan2( -carForward[0], -carForward[2] ) : std::atan2( d[0], d[2] );
        const float flat = b.m_Distance * std::cos( b.m_Height / DEGREES );
        out[0] = pivot[0] + flat * std::sin( side );
        out[1] = pivot[1] + b.m_Distance * std::sin( b.m_Height / DEGREES );
        out[2] = pivot[2] + flat * std::cos( side );
    }

    // Outside views: camera, look target and view turn around the pivot as one solid body, so the distance and the place
    // of the car in the picture stay. yaw: to the right of the picture; pitch up = the camera goes down.
    inline void Orbit( const float * pivot, float * pos, float * look, float * rot, float yaw, float pitch )
    {
        const float world = yaw * SideSign( rot );
        float d[3] = { pos[0] - pivot[0], pos[1] - pivot[1], pos[2] - pivot[2] };
        float l[3] = { look[0] - pivot[0], look[1] - pivot[1], look[2] - pivot[2] };
        TurnFlat( d, world );
        TurnFlat( l, world );
        for (int row = 0; row < 3; ++row)
        {
            TurnFlat( rot + row * 3, world );
        }
        const float flat = std::sqrt( d[0] * d[0] + d[2] * d[2] );
        if (flat > 1.0e-3f)
        {
            const float fx = -d[0] / flat; // from the camera to the pivot
            const float fz = -d[2] / flat;
            TurnUp( d, fx, fz, pitch );
            TurnUp( l, fx, fz, pitch );
            for (int row = 0; row < 3; ++row)
            {
                TurnUp( rot + row * 3, fx, fz, pitch );
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            pos[i] = pivot[i] + d[i];
            look[i] = pivot[i] + l[i];
        }
    }

    // The camera moved from "from" to "to" (wall, ground): turn the view by the change of the direction to the target,
    // so that the target stays at its place in the picture.
    inline void AimAgain( float * rot, const float * look, const float * from, const float * to )
    {
        const float a[3] = { look[0] - from[0], look[1] - from[1], look[2] - from[2] };
        const float b[3] = { look[0] - to[0], look[1] - to[1], look[2] - to[2] };
        const float fa = std::sqrt( a[0] * a[0] + a[2] * a[2] );
        const float fb = std::sqrt( b[0] * b[0] + b[2] * b[2] );
        if (fa < 0.05f || fb < 0.05f)
        {
            return; // straight above the target: no direction
        }
        const float turn = std::atan2( a[2] * b[0] - a[0] * b[2], a[0] * b[0] + a[2] * b[2] ) * DEGREES;
        const float up = (std::atan2( b[1], fb ) - std::atan2( a[1], fa )) * DEGREES;
        for (int row = 0; row < 3; ++row)
        {
            TurnFlat( rot + row * 3, turn );
            TurnUp( rot + row * 3, b[0] / fb, b[2] / fb, up );
        }
    }

    // ---- Sound: the listener turned like the view ----
    // How the stick has changed the view of the game: a turn, seen in the frame of the view (x right, y up, z forward, not
    // mirrored), and the rest of the way in the world. The same change goes to the listener of the sound.

    struct Turned
    {
        float m_Quat[4] = { 0.0f, 0.0f, 0.0f, 1.0f }; // x, y, z, w
        float m_Shift[3] = {};       // metres
    };

    constexpr float LISTEN_TICK = 1.0f / 32.0f; // seconds, the sound of the race runs in every second step of 64 Hz
    constexpr float LISTEN_TURN = 900.0f;  // degrees per second, faster than the stick turns: only the cuts take time
    constexpr float LISTEN_SHIFT = 20.0f;  // metres per second

    // Below zero with the mirror setting, row 0 is then negated
    inline float Handed( const float * rot )
    {
        const float up_forward[3] = { rot[4] * rot[8] - rot[5] * rot[7], rot[5] * rot[6] - rot[3] * rot[8], rot[3] * rot[7] - rot[4] * rot[6] };
        return Dot( rot, up_forward );
    }

    inline void Unmirrored( const float * rot, float * out )
    {
        const float side = Handed( rot ) < 0.0f ? -1.0f : 1.0f;
        for (int i = 0; i < 9; ++i)
        {
            out[i] = i < 3 ? rot[i] * side : rot[i];
        }
    }

    // a * b, rows
    inline void Multiply( const float * a, const float * b, float * out )
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int i = 0; i < 3; ++i)
            {
                out[row * 3 + i] = a[row * 3] * b[i] + a[row * 3 + 1] * b[3 + i] + a[row * 3 + 2] * b[6 + i];
            }
        }
    }

    // Row vector: v given in the frame "rows" -> world, and the other way
    inline void ToWorld( const float * v, const float * rows, float * out )
    {
        for (int i = 0; i < 3; ++i)
        {
            out[i] = v[0] * rows[i] + v[1] * rows[3 + i] + v[2] * rows[6 + i];
        }
    }

    inline void ToFrame( const float * v, const float * rows, float * out )
    {
        for (int i = 0; i < 3; ++i)
        {
            out[i] = Dot( v, rows + i * 3 );
        }
    }

    // Rows m (row vectors) -> unit quaternion, also good at 180 degrees: the largest part is taken from the diagonal
    inline void ToQuat( const float * m, float * q )
    {
        const float part[4] = { m[0] - m[4] - m[8], m[4] - m[0] - m[8], m[8] - m[0] - m[4], m[0] + m[4] + m[8] };
        int k = 3;
        for (int i = 0; i < 3; ++i)
        {
            k = part[i] > part[k] ? i : k;
        }
        const float big = 0.5f * std::sqrt( std::fmax( part[k] + 1.0f, 0.0f ) );
        const float f = 0.25f / std::fmax( big, 0.1f );
        const float skew[3] = { (m[5] - m[7]) * f, (m[6] - m[2]) * f, (m[1] - m[3]) * f };
        if (k == 3)
        {
            q[0] = skew[0];
            q[1] = skew[1];
            q[2] = skew[2];
            q[3] = big;
        }
        else
        {
            const int a = (k + 1) % 3;
            const int b = (k + 2) % 3;
            q[k] = big;
            q[a] = (m[k * 3 + a] + m[a * 3 + k]) * f;
            q[b] = (m[k * 3 + b] + m[b * 3 + k]) * f;
            q[3] = skew[k];
        }
        const float size = std::sqrt( Dot( q, q ) + q[3] * q[3] );
        for (int i = 0; i < 4; ++i)
        {
            q[i] = size > 0.5f ? q[i] / size : (i == 3 ? 1.0f : 0.0f);
        }
    }

    inline void ToRows( const float * q, float * m )
    {
        const float x = q[0];
        const float y = q[1];
        const float z = q[2];
        const float w = q[3];
        const float rows[9] = { 1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w), 2.0f * (x * z - y * w),
                                2.0f * (x * y - z * w), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w),
                                2.0f * (x * z + y * w), 2.0f * (y * z - x * w), 1.0f - 2.0f * (x * x + y * y) };
        for (int i = 0; i < 9; ++i)
        {
            m[i] = rows[i];
        }
    }

    // What the stick has done to a view (position, then the rows of the rotation at "+3"). pivot: the outside views circle
    // around it, nullptr = inside view.
    inline Turned Compare( const float * before, const float * after, const float * pivot )
    {
        float a[9];
        float b[9];
        Unmirrored( before + 3, b );
        Unmirrored( after + 3, a );
        float turn[9];
        for (int row = 0; row < 3; ++row)
        {
            ToFrame( a + row * 3, b, turn + row * 3 );
        }
        Turned t;
        ToQuat( turn, t.m_Quat );
        float moved[3] = { before[0], before[1], before[2] };
        if (pivot != nullptr)
        {
            const float d[3] = { before[0] - pivot[0], before[1] - pivot[1], before[2] - pivot[2] };
            float in_view[3];
            ToFrame( d, b, in_view );
            ToWorld( in_view, a, moved );
            for (int i = 0; i < 3; ++i)
            {
                moved[i] += pivot[i];
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            t.m_Shift[i] = after[i] - moved[i];
        }
        return t;
    }

    // One tick towards the target. The turn takes the short way with an even speed, so the listener swings around the car
    // and a car beside it wanders from one side to the other instead of jumping there.
    inline void Follow( Turned & now, const Turned & target, float dt )
    {
        float dot = Dot( now.m_Quat, target.m_Quat ) + now.m_Quat[3] * target.m_Quat[3];
        const float sign = dot < 0.0f ? -1.0f : 1.0f;
        dot = std::fmin( dot * sign, 1.0f );
        const float half = std::acos( dot );
        const float step = LISTEN_TURN * dt / DEGREES * 0.5f;
        if (half <= step)
        {
            for (int i = 0; i < 4; ++i)
            {
                now.m_Quat[i] = target.m_Quat[i];
            }
        }
        else
        {
            const float s = std::sin( half );
            const float keep = std::sin( half - step ) / s;
            const float take = std::sin( step ) / s * sign;
            for (int i = 0; i < 4; ++i)
            {
                now.m_Quat[i] = now.m_Quat[i] * keep + target.m_Quat[i] * take;
            }
        }
        const float d[3] = { target.m_Shift[0] - now.m_Shift[0], target.m_Shift[1] - now.m_Shift[1], target.m_Shift[2] - now.m_Shift[2] };
        const float way = std::sqrt( Dot( d, d ) );
        const float part = way <= LISTEN_SHIFT * dt ? 1.0f : LISTEN_SHIFT * dt / way;
        for (int i = 0; i < 3; ++i)
        {
            now.m_Shift[i] += d[i] * part;
        }
    }

    // Nothing turned: the listener of the game stays exactly as it is.
    inline bool Straight( const Turned & t )
    {
        return Dot( t.m_Quat, t.m_Quat ) < 1.0e-10f && Dot( t.m_Shift, t.m_Shift ) < 1.0e-8f;
    }

    // The same change to the listener (position, rows at "+3"). Its right axis keeps the sign the game has given it.
    inline void TurnListener( const Turned & t, const float * pivot, float * listener )
    {
        const float side = Handed( listener + 3 ) < 0.0f ? -1.0f : 1.0f;
        float b[9];
        Unmirrored( listener + 3, b );
        float turn[9];
        ToRows( t.m_Quat, turn );
        float a[9];
        Multiply( turn, b, a );
        if (pivot != nullptr)
        {
            const float d[3] = { listener[0] - pivot[0], listener[1] - pivot[1], listener[2] - pivot[2] };
            float in_view[3];
            float moved[3];
            ToFrame( d, b, in_view );
            ToWorld( in_view, a, moved );
            for (int i = 0; i < 3; ++i)
            {
                listener[i] = pivot[i] + moved[i];
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            listener[i] += t.m_Shift[i];
        }
        for (int i = 0; i < 9; ++i)
        {
            listener[3 + i] = i < 3 ? a[i] * side : a[i];
        }
    }

    // Keep the camera out of the car: inside its box (half sizes, 0.7 m room) it is lifted above the roof. The lift grows
    // with the depth from the side, so it does not jump.
    inline void AvoidCar( float * pos, const float * car, const float * right, const float * up, const float * fwd,
                         const float * half, float weight )
    {
        constexpr float ROOM = 0.7f;
        const float d[3] = { pos[0] - car[0], pos[1] - car[1], pos[2] - car[2] };
        const float depth = std::fmin( half[0] + ROOM - std::fabs( Dot( d, right ) ), half[2] + ROOM - std::fabs( Dot( d, fwd ) ) );
        const float lift = half[1] + ROOM - Dot( d, up );
        if (depth > 0.0f && lift > 0.0f)
        {
            pos[1] += lift * std::fmin( depth / ROOM, 1.0f ) * weight;
        }
    }
}
