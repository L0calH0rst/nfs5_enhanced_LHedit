#include "grass_throw.h"

#include <algorithm>
#include <cmath>

namespace dx11z
{
    namespace
    {
        constexpr float FALL_BLADE = 3.2f; // metres per second a blade falls in still air
        constexpr float GRAVITY = 9.81f;
        constexpr float LIFT = 0.012f; // metres over the ground
        constexpr float SHRINK = 1.2f; // seconds in which a piece on the ground goes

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

        std::uint8_t Byte( float share ) { return static_cast<std::uint8_t>(std::lround( std::clamp( share, 0.0f, 1.0f ) * 255.0f )); }
    }

    void GrassThrow::Reset()
    {
        m_Pieces.clear();
        m_Dust.clear();
        m_Drawn.clear();
        m_DrawnDust.clear();
        m_Trails.clear();
        m_FlyingCount = 0;
    }

    // One wheel that came from 'from' to its place in 'seconds'.
    void GrassThrow::Throw( const Car & car, const Wheel & wheel, const float from[3], float seconds, const TrackGround * ground, float wet, const Settings & settings )
    {
        const float * right = car.m_Turn, * forward = car.m_Turn + 6;
        const float speed = std::sqrt( Dot( car.m_Speed, car.m_Speed ) );
        const float along = Dot( car.m_Speed, forward );
        const float slide = std::clamp( (wheel.m_Slide - 0.15f) / 0.65f, 0.0f, 1.0f ) * std::min( 0.25f + speed / 8.0f, 1.0f );
        const float roll = std::clamp( (speed - 3.0f) / 32.0f, 0.0f, 1.0f );
        // Per second. A rolling wheel tears out little, a sliding one ploughs.
        const float rates[3] = { settings.m_Amount * (30.0f * roll + 540.0f * slide) * (1.0f - 0.25f * wet), settings.m_Amount * (3.0f * roll * roll + 110.0f * slide) * (1.0f + 0.4f * wet),
            settings.m_Dust * (6.0f * roll + 36.0f * slide) * std::clamp( 1.0f - 2.0f * wet, 0.0f, 1.0f ) };
        if (rates[0] + rates[1] + rates[2] <= 0.0f)
            return;

        // Colour of the grass there: that of its texture, drawn a little towards fresh green.
        float height = 0.0f, normal[3] = { 0.0f, 1.0f, 0.0f }, albedo[3] = { 0.30f, 0.33f, 0.17f };
        std::uint8_t light[3] = { 200, 200, 200 };
        if (ground != nullptr)
            ground->At( wheel.m_Place[0], wheel.m_Place[2], wheel.m_Place[1] + 0.8f, height, normal, light, albedo );
        static constexpr float FRESH[3] = { 0.52f, 0.70f, 0.22f }, EARTH[3] = { 0.42f, 0.31f, 0.21f }, POWDER[3] = { 0.80f, 0.71f, 0.56f };

        for (int k = 0; k < 3; ++k)
        {
            const Kind kind = static_cast<Kind>(k);
            const int count = static_cast<int>(rates[k] * seconds + Chance());
            for (int i = 0; i < count; ++i)
            {
                std::vector<Piece> & list = kind == Kind::DUST ? m_Dust : m_Pieces;
                if (list.size() >= (kind == Kind::DUST ? MOST_DUST : MOST))
                    break;
                Piece p = {};
                p.m_Kind = kind;
                p.m_Ground = wheel.m_Place[1];
                p.m_Chance = Byte( Chance() );
                p.m_Phase = Chance() * 6.2832f;
                std::copy_n( light, 3, p.m_Light );
                // Stuck to the tread for a part of the turn, then let go: up and a little forward over the ground.
                const float angle = Chance() * Chance() * 1.2f, grip = (0.2f + 0.45f * Chance()) * (kind == Kind::DUST ? 0.3f : 0.6f);
                float up = std::abs( along ) * std::sin( angle ) * grip + slide * (0.8f + 5.6f * Chance() * std::sqrt( Chance() )) * std::min( speed / 9.0f, 1.0f ) + 0.3f * Chance();
                const float ahead = along * ((1.0f - std::cos( angle )) * grip + 0.22f * Chance() + slide * (0.08f + 0.5f * Chance()) * std::min( speed / 14.0f, 1.0f ));
                // A wheel that spins on the spot throws backward, one that slides pushes the pieces before it.
                const float back = slide * std::max( 1.0f - speed / 9.0f, 0.0f ) * (1.5f + 4.0f * Chance()), pushed = slide * (0.15f + 0.65f * Chance());
                const float aside = (Chance() - 0.5f) * (0.8f + 0.05f * speed), at = Chance(), wide = (Chance() - 0.5f) * 0.22f;
                up = std::min( up, 7.0f ) * (kind == Kind::DUST ? 0.35f : 1.0f);
                const float drag = 0.10f + 0.24f * Chance();
                for (int j = 0; j < 3; ++j)
                {
                    const float across = car.m_Speed[j] - forward[j] * along;
                    p.m_Speed[j] = forward[j] * (ahead - back) + across * pushed + right[j] * aside + (j == 1 ? up : 0.0f);
                    p.m_Air[j] = car.m_Speed[j] * drag;
                    p.m_Place[j] = from[j] + (wheel.m_Place[j] - from[j]) * at + right[j] * wide - forward[j] * 0.12f + (j == 1 ? 0.03f : 0.0f);
                    p.m_Spin[j] = (Chance() - 0.5f) * (12.0f + 0.7f * speed);
                }
                for (float & q : p.m_Turn)
                    q = Chance() - 0.5f;
                Unit( p.m_Turn, 4 );
                const float brightness = kind == Kind::DUST ? 1.0f : 0.72f + 0.55f * Chance(), dry = kind == Kind::BLADE && Chance() < 0.10f ? 0.65f : 0.0f;
                static constexpr float STRAW[3] = { 0.72f, 0.62f, 0.34f };
                for (int j = 0; j < 3; ++j)
                {
                    float own = kind == Kind::BLADE ? albedo[j] * 0.7f + FRESH[j] * 0.45f : kind == Kind::LUMP ? albedo[j] * 0.15f + EARTH[j] * 0.85f : albedo[j] * 0.2f + POWDER[j] * 0.8f;
                    own += (STRAW[j] - own) * dry;
                    p.m_Tint[j] = Byte( own * brightness );
                }
                const float few = Chance();
                if (kind == Kind::BLADE)
                {
                    p.m_Tuft = Chance() < 0.15f + 0.25f * slide;
                    p.m_Size = p.m_Tuft ? 0.35f + 0.4f * few : 0.25f + 0.6f * few;
                }
                else if (kind == Kind::LUMP)
                    p.m_Size = 0.10f + 0.6f * few * few * few;
                else
                    p.m_Size = 0.08f + 0.05f * few;
                p.m_Bend = Byte( Chance() );
                p.m_Stay = kind == Kind::DUST ? 1.1f + 1.1f * Chance() : settings.m_Stay * (0.2f + 0.8f * Chance());
                list.push_back( p );
            }
        }
    }

    void GrassThrow::Step( float seconds, const std::vector<Car> & cars, const TrackGround * ground, const float wind[3], float wet, const Settings & settings )
    {
        if (seconds <= 0.0f)
            return;
        for (Trail & trail : m_Trails)
            trail.m_Seen = false;
        for (const Car & car : cars)
        {
            auto trail = std::find_if( m_Trails.begin(), m_Trails.end(), [&]( const Trail & t ) { return t.m_Car == car.m_Id; } );
            if (trail == m_Trails.end())
            {
                m_Trails.emplace_back().m_Car = car.m_Id;
                trail = m_Trails.end() - 1;
            }
            trail->m_Seen = true;
            trail->m_Waited += seconds;
            // The wheels only move with the steps of the race.
            bool moved = false;
            for (int w = 0; w < 4; ++w)
                for (int j = 0; j < 3; ++j)
                    moved = moved || trail->m_Last[w][j] != car.m_Wheels[w].m_Place[j];
            if (!moved && trail->m_Waited < 0.05f)
                continue;
            for (int w = 0; w < 4; ++w)
            {
                const Wheel & wheel = car.m_Wheels[w];
                float way = 0.0f;
                for (int j = 0; j < 3; ++j)
                    way += (wheel.m_Place[j] - trail->m_Last[w][j]) * (wheel.m_Place[j] - trail->m_Last[w][j]);
                if (trail->m_Known && wheel.m_Grass && way < 12.0f * 12.0f)
                    Throw( car, wheel, trail->m_Last[w], std::min( trail->m_Waited, 0.1f ), ground, wet, settings );
                std::copy_n( wheel.m_Place, 3, trail->m_Last[w] );
            }
            trail->m_Known = true;
            trail->m_Waited = 0.0f;
        }
        std::erase_if( m_Trails, []( const Trail & t ) { return !t.m_Seen; } );

        // Crowded: those on the ground go sooner.
        const float hurry = 1.0f + 12.0f * std::clamp( static_cast<float>(m_Pieces.size()) / static_cast<float>(MOST) - 0.6f, 0.0f, 0.4f );
        m_Drawn.clear();
        m_DrawnDust.clear();
        m_FlyingCount = 0;
        for (std::vector<Piece> * list : { &m_Pieces, &m_Dust })
            for (std::size_t i = 0; i < list->size();)
            {
                Piece & piece = (*list)[i];
                bool there = true;
                if (piece.m_Lies)
                    there = (piece.m_Stay -= seconds * hurry) > 0.0f;
                else
                {
                    for (float left = seconds; left > 1e-5f && there && !piece.m_Lies; left -= 1.0f / 60.0f)
                        there = Move( piece, std::min( left, 1.0f / 60.0f ), ground, wind, wet );
                    ++m_FlyingCount;
                    // What would fly through a car stays in its wheel arch.
                    for (const Car & car : cars)
                    {
                        const float d[3] = { piece.m_Place[0] - car.m_Place[0], piece.m_Place[1] - car.m_Place[1], piece.m_Place[2] - car.m_Place[2] };
                        if (std::abs( Dot( d, car.m_Turn ) ) < car.m_Half[0] - 0.05f && std::abs( Dot( d, car.m_Turn + 6 ) ) < car.m_Half[2] - 0.05f &&
                            Dot( d, car.m_Turn + 3 ) > 0.0f && Dot( d, car.m_Turn + 3 ) < car.m_Half[1])
                            there = false;
                    }
                }
                if (there)
                {
                    (list == &m_Dust ? m_DrawnDust : m_Drawn).push_back( Drawn( piece ) );
                    ++i;
                    continue;
                }
                piece = list->back();
                list->pop_back();
            }
    }

    bool GrassThrow::Move( Piece & p, float seconds, const TrackGround * ground, const float wind[3], float wet )
    {
        p.m_Age += seconds;
        const float over = std::max( p.m_Place[1] - p.m_Ground, 0.0f ), windy = std::clamp( over / 1.5f, 0.0f, 1.0f );
        const float calm = std::exp( -seconds / 0.7f );
        if (p.m_Kind == Kind::LUMP)
        {
            const float slower = std::exp( -seconds * 0.25f );
            for (float & s : p.m_Speed)
                s *= slower;
            p.m_Speed[1] -= GRAVITY * seconds;
        }
        else
        {
            const bool dust = p.m_Kind == Kind::DUST;
            const float still = dust ? 0.12f : -FALL_BLADE * (1.0f + 0.4f * wet);
            float off[3];
            for (int j = 0; j < 3; ++j)
                off[j] = p.m_Speed[j] - (p.m_Air[j] + wind[j] * windy + (j == 1 ? still : 0.0f));
            // The faster it goes against the air, the harder that holds it.
            const float hold = dust ? 3.0f : GRAVITY / FALL_BLADE * (0.6f + 0.4f * std::sqrt( Dot( off, off ) ) / FALL_BLADE);
            const float rest = std::exp( -hold * seconds ), flutter = dust ? 0.0f : 1.6f * std::min( p.m_Age * 2.0f, 1.0f ) * seconds * hold;
            for (int j = 0; j < 3; ++j)
                p.m_Speed[j] += off[j] * (rest - 1.0f);
            p.m_Speed[0] += flutter * 0.5f * std::sin( p.m_Phase + p.m_Age * 9.0f );
            p.m_Speed[2] += flutter * 0.5f * std::cos( p.m_Phase + p.m_Age * 7.6f );
            if (dust)
                p.m_Size += seconds * 0.17f * std::exp( -p.m_Age * 0.8f );
        }
        for (int j = 0; j < 3; ++j)
        {
            p.m_Air[j] *= calm;
            p.m_Place[j] += p.m_Speed[j] * seconds;
        }
        if (p.m_Kind == Kind::DUST && p.m_Age > p.m_Stay)
            return false;
        const float spin[4] = { p.m_Spin[0] * seconds * 0.5f, p.m_Spin[1] * seconds * 0.5f, p.m_Spin[2] * seconds * 0.5f, 1.0f };
        Times( spin, p.m_Turn, p.m_Turn );
        Unit( p.m_Turn, 4 );

        float normal[3] = { 0.0f, 1.0f, 0.0f };
        float height = p.m_Ground;
        if (ground != nullptr && !ground->At( p.m_Place[0], p.m_Place[2], p.m_Place[1] + 0.8f, height, normal, p.m_Light ))
            return p.m_Age < 1.0f; // over an edge
        p.m_Ground = height;
        if (p.m_Kind == Kind::DUST)
        {
            p.m_Place[1] = std::max( p.m_Place[1], p.m_Ground + 0.05f );
            return true;
        }
        if (p.m_Place[1] > p.m_Ground + LIFT)
            return p.m_Age < 10.0f;
        p.m_Place[1] = p.m_Ground + LIFT;
        const float into = Dot( p.m_Speed, normal );
        if (p.m_Kind == Kind::LUMP && into < -1.0f)
        {
            // It bounces, the soft ground takes most of it.
            const float back = 0.15f + 0.2f * Chance();
            for (int j = 0; j < 3; ++j)
            {
                p.m_Speed[j] = (p.m_Speed[j] - normal[j] * into) * 0.55f - normal[j] * into * back;
                p.m_Spin[j] *= 0.6f;
            }
            return true;
        }
        p.m_Lies = true;
        p.m_Place[1] += p.m_Kind == Kind::LUMP ? 0.02f * p.m_Size : 0.006f * Chance();
        if (p.m_Kind == Kind::BLADE)
        {
            // Flat on the slope, turned any way.
            const float turn = Chance() * 3.1416f, lean = (Chance() - 0.5f) * 0.5f;
            float tilt[4] = { normal[2] + lean, 0.0f, -normal[0] + lean, 1.0f + normal[1] };
            Unit( tilt, 4 );
            const float yaw[4] = { 0.0f, std::sin( turn ), 0.0f, std::cos( turn ) };
            Times( tilt, yaw, p.m_Turn );
        }
        return normal[1] > 0.5f;
    }

    GrassPiece GrassThrow::Drawn( const Piece & piece ) const
    {
        GrassPiece out = {};
        std::copy_n( piece.m_Place, 3, out.m_Position );
        for (int j = 0; j < 4; ++j)
            out.m_Turn[j] = static_cast<std::int16_t>(std::lround( std::clamp( piece.m_Turn[j], -1.0f, 1.0f ) * 32767.0f ));
        std::copy_n( piece.m_Light, 3, out.m_Light );
        out.m_Light[3] = piece.m_Lies ? 0 : 255;
        out.m_Look[1] = piece.m_Kind == Kind::LUMP ? 128 : piece.m_Tuft ? 64 : 0;
        out.m_Look[2] = piece.m_Chance;
        out.m_Look[3] = piece.m_Bend;
        float size = piece.m_Size;
        if (piece.m_Lies)
            size *= std::min( piece.m_Stay / SHRINK, 1.0f );
        if (piece.m_Kind == Kind::DUST)
        {
            const float life = piece.m_Age / piece.m_Stay;
            out.m_Look[3] = Byte( std::min( piece.m_Age * 9.0f, 1.0f ) * (1.0f - life) * (1.0f - life * 0.5f) );
        }
        out.m_Look[0] = Byte( size );
        std::copy_n( piece.m_Tint, 3, out.m_Tint );
        out.m_Ground = piece.m_Ground;
        return out;
    }

    const std::vector<GrassPiece> & GrassThrow::Dust( const float eye[3] )
    {
        const auto away = [eye]( const GrassPiece & p )
        {
            const float d[3] = { p.m_Position[0] - eye[0], p.m_Position[1] - eye[1], p.m_Position[2] - eye[2] };
            return Dot( d, d );
        };
        std::sort( m_DrawnDust.begin(), m_DrawnDust.end(), [&]( const GrassPiece & a, const GrassPiece & b ) { return away( a ) > away( b ); } );
        return m_DrawnDust;
    }
}
