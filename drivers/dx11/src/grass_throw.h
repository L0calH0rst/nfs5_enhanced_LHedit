// grass_throw.h – What the wheels tear out of the grass ('[Grass]'): blades, lumps of earth and a little dust. They fly on their own
// path, bounce and stay on the ground for a while. No Direct3D, so the test tool can use it as well. Drawn by driver_leaves.cpp.

#pragma once

#include "track_ground.h"

#include <cstdint>
#include <random>
#include <vector>

namespace dx11z
{
    // One piece as the vertex shader reads it (shaders_grass.h).
    struct GrassPiece
    {
        float m_Position[3];
        std::int16_t m_Turn[4]; // quaternion xyzw x 32767
        std::uint8_t m_Light[4]; // light baked into the ground below, red first; a = 255 in the air
        std::uint8_t m_Look[4]; // size (blade 17 cm, lump 4.5 cm, dust 4 m), kind (0 blade, 64 tuft, 128 lump), chance, bend or how dense the dust is
        std::uint8_t m_Tint[4]; // colour of the thing itself, red first
        float m_Ground; // height of the ground below
    };
    static_assert( sizeof( GrassPiece ) == 36 );

    class GrassThrow
    {
    public:
        struct Settings
        {
            float m_Amount = 1.0f;
            float m_Dust = 1.0f;
            float m_Stay = 8.0f; // seconds the pieces lie at most
        };

        struct Wheel
        {
            float m_Place[3] = {}; // where it touches the ground
            bool m_Grass = false; // it does, and there is grass
            float m_Slide = 0.0f; // 0 rolls ... 1 slides
        };

        struct Car
        {
            std::uint32_t m_Id = 0;
            float m_Place[3] = {}; // middle
            float m_Turn[9] = {}; // right, up, forward
            float m_Half[3] = {}; // width, height, length
            float m_Speed[3] = {}; // metres per second
            Wheel m_Wheels[4];
        };

        static constexpr std::size_t MOST = 6000, MOST_DUST = 320;

        // 'seconds' of the race; 'ground' nullptr = not known yet, then the ground is level at the height of the wheel;
        // 'wind' in metres per second; 'wet' 0 ... 1.
        void Step( float seconds, const std::vector<Car> & cars, const TrackGround * ground, const float wind[3], float wet, const Settings & settings );
        void Reset();

        // After the last Step. Dust: the one farthest from 'eye' first.
        [[nodiscard]] const std::vector<GrassPiece> & Pieces() const { return m_Drawn; }
        const std::vector<GrassPiece> & Dust( const float eye[3] );
        [[nodiscard]] std::size_t Flying() const { return m_FlyingCount; }

    private:
        enum class Kind : std::uint8_t { BLADE, LUMP, DUST };
        struct Piece
        {
            float m_Place[3], m_Speed[3];
            float m_Air[3]; // the air the car drags along
            float m_Turn[4], m_Spin[3];
            float m_Age, m_Stay; // m_Stay: seconds it is still to lie, or lives as dust
            float m_Size, m_Phase, m_Ground;
            std::uint8_t m_Chance, m_Bend, m_Tint[3], m_Light[3];
            Kind m_Kind;
            bool m_Lies, m_Tuft; // m_Tuft: several blades on one root
        };
        struct Trail // of a wheel: the race moves in steps, the pictures come between them
        {
            std::uint32_t m_Car = 0;
            float m_Last[4][3] = {};
            float m_Waited = 0.0f;
            bool m_Known = false, m_Seen = false;
        };

        [[nodiscard]] float Chance() { return static_cast<float>(m_Random() >> 8) / 8388608.0f; }
        void Throw( const Car & car, const Wheel & wheel, const float from[3], float seconds, const TrackGround * ground, float wet, const Settings & settings );
        bool Move( Piece & piece, float seconds, const TrackGround * ground, const float wind[3], float wet ); // false: it is gone
        [[nodiscard]] GrassPiece Drawn( const Piece & piece ) const;

        std::vector<Piece> m_Pieces, m_Dust;
        std::vector<GrassPiece> m_Drawn, m_DrawnDust;
        std::vector<Trail> m_Trails;
        std::size_t m_FlyingCount = 0;
        std::minstd_rand m_Random{ 11 };
    };
}
