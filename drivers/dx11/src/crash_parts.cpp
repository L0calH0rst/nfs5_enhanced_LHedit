#include "crash_parts.h"

#include <algorithm>
#include <cmath>

namespace dx11z
{
    namespace
    {
        constexpr float GRAVITY = 9.81f;
        constexpr float SHRINK = 1.5f; // seconds in which a part on the ground goes
        constexpr float LARGEST = 0.5f; // metres, size byte 255 (shaders_crash.h)

        float Dot( const float * a, const float * b ) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

        void Unit( float * v, int count )
        {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i)
                sum += v[i] * v[i];
            sum = sum > 1e-12f ? 1.0f / std::sqrt( sum ) : 0.0f;
            for (int i = 0; i < count; ++i)
                v[i] *= sum;
        }

        void Times( const float a[4], const float b[4], float out[4] ) // quaternions, b first
        {
            const float q[4] = { a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2] };
            std::copy( q, q + 4, out );
        }

        // Turns the flat side (y of the part, either face) by 'share' of the way to the ground.
        void LieDown( float turn[4], const float normal[3], float share )
        {
            const float x = turn[0], y = turn[1], z = turn[2], w = turn[3];
            float up[3] = { 2.0f * (x * y - w * z), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + w * x) };
            if (Dot( up, normal ) < 0.0f)
                for (float & u : up)
                    u = -u;
            const float half = std::max( 1.0f + Dot( up, normal ), 1e-3f );
            float by[4] = { (up[1] * normal[2] - up[2] * normal[1]) * share, (up[2] * normal[0] - up[0] * normal[2]) * share, (up[0] * normal[1] - up[1] * normal[0]) * share, half };
            Unit( by, 4 );
            Times( by, turn, turn );
            Unit( turn, 4 );
        }

        std::uint8_t Byte( float share ) { return static_cast<std::uint8_t>(std::lround( std::clamp( share, 0.0f, 1.0f ) * 255.0f )); }
    }

    void CrashParts::Reset()
    {
        m_Parts.clear();
        m_Drawn.clear();
        m_Known.clear();
        m_Moving = 0;
    }

    float CrashParts::Lift( const Part & part )
    {
        return part.m_Kind == SCREW ? 0.20f * part.m_Size : 0.004f + 0.04f * part.m_Size;
    }

    void CrashParts::Break( const Car & car, float strength, float fresh, const TrackGround * ground, const Settings & settings )
    {
        ++m_Crashes;
        const float * right = car.m_Turn, * up = car.m_Turn + 3, * forward = car.m_Turn + 6;
        // The point can lie in the middle between two cars: from there to the skin of this one.
        const float d[3] = { car.m_HitPlace[0] - car.m_Place[0], car.m_HitPlace[1] - car.m_Place[1], car.m_HitPlace[2] - car.m_Place[2] };
        float at[3] = { Dot( d, right ) / car.m_Half[0], Dot( d, up ) / car.m_Half[1], Dot( d, forward ) / car.m_Half[2] };
        float reach = std::max( std::abs( at[0] ), std::abs( at[2] ) );
        if (!(reach > 0.05f && Dot( d, d ) < 100.0f))
        {
            at[0] = 0.0f;
            at[2] = Dot( car.m_Speed, forward ) < 0.0f ? -1.0f : 1.0f;
            reach = 1.0f;
        }
        at[0] /= reach;
        at[2] /= reach;
        at[1] = std::clamp( at[1], -0.4f, 0.5f );
        float out[3];
        for (int j = 0; j < 3; ++j)
            out[j] = right[j] * at[0] * car.m_Half[0] + forward[j] * at[2] * car.m_Half[2];
        Unit( out, 3 );
        const bool lamps = std::abs( at[2] ) > 0.75f, front = at[2] > 0.0f;

        float height = car.m_Place[1] - car.m_Half[1], normal[3] = { 0.0f, 1.0f, 0.0f };
        std::uint8_t light[3] = { 200, 200, 200 };
        if (ground != nullptr)
            ground->At( car.m_Place[0], car.m_Place[2], car.m_Place[1] + 0.8f, height, normal, light );

        const float burst = std::min( 1.2f + strength * 0.055f, 9.0f );
        const int count = static_cast<int>(settings.m_Amount * std::min( 5.0f + 1.1f * (fresh - WEAKEST), 220.0f ) + Chance());
        for (int i = 0; i < count && m_Parts.size() < MOST; ++i)
        {
            Part p = {};
            const float pick = Chance(), few = Chance(), glass = lamps ? 0.30f : 0.08f;
            p.m_Kind = pick < glass ? GLASS : pick < glass + 0.24f ? PLASTIC : pick < glass + 0.46f ? SHEET : pick < glass + 0.60f ? SCREW : STRIP;
            // Mostly small; hard impacts also tear off larger ones.
            const float large = few * few * few * (0.5f + std::min( strength / 120.0f, 1.0f ));
            float tint[3];
            const auto set = [&tint]( float r, float g, float b ) { tint[0] = r; tint[1] = g; tint[2] = b; };
            switch (p.m_Kind)
            {
            case SHEET:
                p.m_Size = 0.05f + 0.20f * large;
                if (Chance() < 0.65f)
                    set( car.m_Paint[0], car.m_Paint[1], car.m_Paint[2] );
                else
                    set( 0.55f, 0.56f, 0.58f );
                break;
            case PLASTIC:
                p.m_Size = 0.04f + 0.17f * large;
                if (Chance() < 0.25f)
                    set( car.m_Paint[0], car.m_Paint[1], car.m_Paint[2] );
                else
                    set( 0.13f, 0.13f, 0.14f );
                break;
            case GLASS:
                p.m_Size = 0.018f + 0.04f * few * few;
                if (!lamps || (front && Chance() < 0.75f))
                    set( 0.80f, 0.88f, 0.90f );
                else if (front || Chance() < 0.25f)
                    set( 0.95f, 0.42f, 0.05f );
                else
                    set( 0.75f, 0.04f, 0.03f );
                break;
            case SCREW:
                p.m_Size = 0.018f + 0.035f * few * few;
                Chance() < 0.75f ? set( 0.62f, 0.62f, 0.64f ) : set( 0.62f, 0.50f, 0.26f );
                break;
            default:
                p.m_Size = 0.08f + 0.22f * large;
                Chance() < 0.7f ? set( 0.09f, 0.09f, 0.09f ) : set( 0.66f, 0.67f, 0.69f );
                break;
            }
            p.m_Size = std::min( p.m_Size * settings.m_Size, LARGEST );
            const float shade = 0.85f + 0.3f * Chance(), along = 0.35f + 0.75f * Chance();
            // Any way but into what was hit, more up than down.
            float way[3] = { Chance() - 0.5f, 0.05f + 0.75f * Chance(), Chance() - 0.5f };
            Unit( way, 3 );
            const float into = std::max( Dot( way, out ), 0.0f ) * 0.8f, fast = burst * (0.25f + 0.75f * Chance());
            const float side = (Chance() - 0.5f) * 1.1f, high = at[1] * car.m_Half[1] + (Chance() - 0.4f) * 0.35f;
            const float across[3] = { out[2], 0.0f, -out[0] };
            for (int j = 0; j < 3; ++j)
            {
                p.m_Tint[j] = Byte( tint[j] * shade );
                p.m_Light[j] = light[j];
                p.m_Speed[j] = car.m_Speed[j] * along + (way[j] - out[j] * into) * fast;
                p.m_Place[j] = car.m_Place[j] + right[j] * at[0] * car.m_Half[0] + forward[j] * at[2] * car.m_Half[2] + out[j] * 0.04f + across[j] * side + up[j] * high;
                p.m_Spin[j] = (Chance() - 0.5f) * (14.0f + 5.0f * burst);
            }
            for (float & q : p.m_Turn)
                q = Chance() - 0.5f;
            Unit( p.m_Turn, 4 );
            p.m_Ground = height;
            p.m_Place[1] = std::max( p.m_Place[1], height + 0.05f );
            p.m_Chance = Byte( Chance() );
            p.m_Bend = Byte( Chance() );
            p.m_Stay = settings.m_Stay * (0.4f + 0.6f * Chance());
            m_Parts.push_back( p );
        }
    }

    void CrashParts::Step( float seconds, const std::vector<Car> & cars, const TrackGround * ground, const Settings & settings )
    {
        if (seconds <= 0.0f)
            return;
        for (Known & known : m_Known)
            known.m_Seen = false;
        for (const Car & car : cars)
        {
            auto known = std::find_if( m_Known.begin(), m_Known.end(), [&]( const Known & k ) { return k.m_Car == car.m_Id; } );
            if (known == m_Known.end())
            {
                // What it had before it came near does not count.
                m_Known.push_back( { car.m_Id, car.m_HitStep, 0.0f, true } );
                continue;
            }
            known->m_Seen = true;
            known->m_Recent = std::max( known->m_Recent - 45.0f * seconds, 0.0f );
            if (known->m_Step == car.m_HitStep)
                continue;
            known->m_Step = car.m_HitStep;
            const float strength = std::min( car.m_Hit, 400.0f ), fresh = strength - known->m_Recent;
            if (fresh >= WEAKEST) // false as well for broken numbers
                Break( car, strength, fresh, ground, settings );
            if (strength > known->m_Recent)
                known->m_Recent = strength;
        }
        std::erase_if( m_Known, []( const Known & k ) { return !k.m_Seen; } );

        const float hurry = 1.0f + 12.0f * std::clamp( static_cast<float>(m_Parts.size()) / static_cast<float>(MOST) - 0.6f, 0.0f, 0.4f );
        m_Drawn.clear();
        m_Moving = 0;
        for (std::size_t i = 0; i < m_Parts.size();)
        {
            Part & part = m_Parts[i];
            bool there = true;
            if (part.m_State == State::LIES)
                there = (part.m_Stay -= seconds * hurry) > 0.0f;
            else
                ++m_Moving;
            for (float left = seconds; left > 1e-5f && there && part.m_State != State::LIES; left -= 1.0f / 120.0f)
                there = Move( part, std::min( left, 1.0f / 120.0f ), ground );
            if (!there)
            {
                part = m_Parts.back();
                m_Parts.pop_back();
                continue;
            }
            Touch( part, seconds, cars );
            GrassPiece & out = m_Drawn.emplace_back();
            std::copy_n( part.m_Place, 3, out.m_Position );
            for (int j = 0; j < 4; ++j)
                out.m_Turn[j] = static_cast<std::int16_t>(std::lround( std::clamp( part.m_Turn[j], -1.0f, 1.0f ) * 32767.0f ));
            std::copy_n( part.m_Light, 3, out.m_Light );
            out.m_Light[3] = part.m_State == State::FLIES ? 255 : 0;
            out.m_Look[0] = Byte( part.m_Size / LARGEST * (part.m_State == State::LIES ? std::min( part.m_Stay / SHRINK, 1.0f ) : 1.0f) );
            out.m_Look[1] = part.m_Kind;
            out.m_Look[2] = part.m_Chance;
            out.m_Look[3] = part.m_Bend;
            std::copy_n( part.m_Tint, 3, out.m_Tint );
            out.m_Ground = part.m_Ground;
            ++i;
        }
    }

    bool CrashParts::Move( Part & p, float seconds, const TrackGround * ground )
    {
        p.m_Age += seconds;
        const bool flies = p.m_State == State::FLIES;
        // Thin parts are held by the air, screws hardly.
        const float slower = std::exp( -seconds * (p.m_Kind == SCREW ? 0.05f : p.m_Kind == GLASS ? 0.15f : 0.45f) );
        for (int j = 0; j < 3; ++j)
        {
            p.m_Speed[j] = p.m_Speed[j] * slower - (j == 1 && flies ? GRAVITY * seconds : 0.0f);
            p.m_Place[j] += p.m_Speed[j] * seconds;
        }
        const float spin[4] = { p.m_Spin[0] * seconds * 0.5f, p.m_Spin[1] * seconds * 0.5f, p.m_Spin[2] * seconds * 0.5f, 1.0f };
        Times( spin, p.m_Turn, p.m_Turn );
        Unit( p.m_Turn, 4 );

        float normal[3] = { 0.0f, 1.0f, 0.0f }, height = p.m_Ground;
        if (ground != nullptr && !ground->At( p.m_Place[0], p.m_Place[2], p.m_Place[1] + 0.8f, height, normal, p.m_Light ))
        {
            p.m_State = State::FLIES;
            return p.m_Age < 1.5f; // over an edge
        }
        p.m_Ground = height;
        const float floor = height + Lift( p );
        if (flies)
        {
            if (p.m_Place[1] > floor)
                return p.m_Age < 12.0f;
            p.m_Place[1] = floor;
            const float into = Dot( p.m_Speed, normal );
            if (into >= 0.0f)
                return true;
            const float back = into < -0.7f ? (p.m_Kind == PLASTIC || p.m_Kind == STRIP ? 0.25f : 0.32f) + 0.2f * Chance() : 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                // It catches on the road: slower, and turned another way.
                p.m_Speed[j] = (p.m_Speed[j] - normal[j] * into) * 0.78f - normal[j] * into * back;
                p.m_Spin[j] = p.m_Spin[j] * 0.5f + (Chance() - 0.5f) * std::min( -into, 6.0f ) * 3.0f;
            }
            if (back == 0.0f)
            {
                p.m_State = State::SLIDES;
                p.m_Spin[0] = p.m_Spin[2] = 0.0f;
            }
            return normal[1] > 0.3f;
        }
        // Slides along the ground until it is stopped. Where that falls away it flies again.
        if (p.m_Place[1] > floor + 0.10f)
        {
            p.m_State = State::FLIES;
            return true;
        }
        p.m_Place[1] = floor;
        const float into = Dot( p.m_Speed, normal );
        for (int j = 0; j < 3; ++j)
            p.m_Speed[j] -= normal[j] * into;
        LieDown( p.m_Turn, normal, 1.0f - std::exp( -seconds * 14.0f ) );
        const float fast = std::sqrt( Dot( p.m_Speed, p.m_Speed ) ), brake = (p.m_Kind == SCREW ? 4.0f : 6.5f) * seconds;
        p.m_Spin[1] *= std::exp( -seconds * 3.0f );
        for (float & s : p.m_Speed)
            s *= fast > brake ? 1.0f - brake / fast : 0.0f;
        if (fast <= brake)
        {
            LieDown( p.m_Turn, normal, 1.0f );
            p.m_State = State::LIES;
        }
        return normal[1] > 0.3f;
    }

    // A car hits what flies before it and throws up what it drives over.
    void CrashParts::Touch( Part & p, float seconds, const std::vector<Car> & cars )
    {
        for (const Car & car : cars)
        {
            const float d[3] = { p.m_Place[0] - car.m_Place[0], p.m_Place[1] - car.m_Place[1], p.m_Place[2] - car.m_Place[2] };
            const float x = Dot( d, car.m_Turn ), y = Dot( d, car.m_Turn + 3 ), z = Dot( d, car.m_Turn + 6 );
            if (std::abs( x ) > car.m_Half[0] || std::abs( z ) > car.m_Half[2] || std::abs( y ) > 1.4f * car.m_Half[1])
                continue;
            if (p.m_State != State::FLIES)
            {
                const float speed = std::sqrt( Dot( car.m_Speed, car.m_Speed ) );
                if (speed < 6.0f || p.m_Age < 1.0f || Chance() > 9.0f * seconds)
                    continue;
                for (int j = 0; j < 3; ++j)
                {
                    p.m_Speed[j] = car.m_Speed[j] * (0.1f + 0.35f * Chance()) + (Chance() - 0.5f) * 2.0f + (j == 1 ? 0.6f + 1.6f * Chance() : 0.0f);
                    p.m_Spin[j] = (Chance() - 0.5f) * 20.0f;
                }
                p.m_State = State::FLIES;
                return;
            }
            if (p.m_Age < 0.2f || y < -0.3f * car.m_Half[1] || y > car.m_Half[1])
                continue;
            // Out through the nearest side, and off it.
            const float deep[3] = { car.m_Half[0] - std::abs( x ), car.m_Half[1] - y, car.m_Half[2] - std::abs( z ) };
            const int k = deep[0] < deep[1] && deep[0] < deep[2] ? 0 : deep[1] < deep[2] ? 1 : 2;
            const float sign = k == 0 ? (x < 0.0f ? -1.0f : 1.0f) : k == 2 ? (z < 0.0f ? -1.0f : 1.0f) : 1.0f;
            const float * axis = car.m_Turn + 3 * k;
            const float off[3] = { p.m_Speed[0] - car.m_Speed[0], p.m_Speed[1] - car.m_Speed[1], p.m_Speed[2] - car.m_Speed[2] };
            const float into = Dot( off, axis ) * sign;
            for (int j = 0; j < 3; ++j)
            {
                p.m_Place[j] += axis[j] * sign * deep[k];
                if (into < 0.0f)
                    p.m_Speed[j] -= axis[j] * sign * into * 1.3f;
            }
            return;
        }
    }
}
