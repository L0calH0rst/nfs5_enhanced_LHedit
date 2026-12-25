// crash_parts.h – Small parts that break off a car in a crash ('[Crash]'): painted sheet metal, plastic, glass of the lamps, screws and
// strips. They bounce, slide and stay on the ground for a while; a car that drives over them throws them up again. No Direct3D, so the
// test tool can use it as well. Drawn with the grass (grass_draw.h) by driver_leaves.cpp.

#pragma once

#include "grass_throw.h"

#include <cstdint>
#include <random>
#include <vector>

namespace dx11z
{
    class CrashParts
    {
    public:
        struct Settings
        {
            float m_Amount = 1.0f;
            float m_Size = 1.0f;
            float m_Stay = 15.0f; // seconds the parts lie at most
        };

        struct Car
        {
            std::uint32_t m_Id = 0;
            float m_Place[3] = {}; // middle
            float m_Turn[9] = {}; // right, up, forward
            float m_Half[3] = {}; // width, height, length
            float m_Speed[3] = {}; // metres per second
            float m_Paint[3] = { 0.5f, 0.5f, 0.5f };
            // The last impact as the game keeps it: step of the race, strength (at a wall 3 x metres per second), point in the world.
            std::int32_t m_HitStep = 0;
            float m_Hit = 0.0f;
            float m_HitPlace[3] = {};
        };

        static constexpr std::size_t MOST = 1200;
        static constexpr float WEAKEST = 18.0f; // below this nothing breaks; a sign or box that is run over has 9 or 15

        // 'seconds' of the race; 'ground' nullptr = not known yet, then it is level below the car.
        void Step( float seconds, const std::vector<Car> & cars, const TrackGround * ground, const Settings & settings );
        void Reset();

        [[nodiscard]] const std::vector<GrassPiece> & Pieces() const { return m_Drawn; } // after the last Step
        [[nodiscard]] std::size_t Moving() const { return m_Moving; }
        [[nodiscard]] std::size_t Crashes() const { return m_Crashes; }

    private:
        // As shaders_crash.h has them, in m_Look[1].
        enum Kind : std::uint8_t { SHEET = 0, PLASTIC = 50, GLASS = 100, SCREW = 150, STRIP = 200 };
        enum class State : std::uint8_t { FLIES, SLIDES, LIES };
        struct Part
        {
            float m_Place[3], m_Speed[3], m_Turn[4], m_Spin[3];
            float m_Age, m_Stay, m_Size, m_Ground;
            std::uint8_t m_Chance, m_Bend, m_Tint[3], m_Light[3];
            Kind m_Kind;
            State m_State;
        };
        struct Known // what a car had last
        {
            std::uint32_t m_Car = 0;
            std::int32_t m_Step = 0;
            float m_Recent = 0.0f; // strength of the last impacts, fades: grinding along a wall is not a crash in every step
            bool m_Seen = false;
        };

        [[nodiscard]] float Chance() { return static_cast<float>(m_Random() >> 8) / 8388608.0f; }
        void Break( const Car & car, float strength, float fresh, const TrackGround * ground, const Settings & settings );
        bool Move( Part & part, float seconds, const TrackGround * ground ); // false: it is gone
        void Touch( Part & part, float seconds, const std::vector<Car> & cars );
        [[nodiscard]] static float Lift( const Part & part ); // of its middle over the ground

        std::vector<Part> m_Parts;
        std::vector<GrassPiece> m_Drawn;
        std::vector<Known> m_Known;
        std::size_t m_Moving = 0, m_Crashes = 0;
        std::minstd_rand m_Random{ 23 };
    };
}
