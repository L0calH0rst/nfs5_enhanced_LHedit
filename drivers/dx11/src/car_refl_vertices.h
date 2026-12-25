// car_refl_vertices.h – The inner loops of the car reflections, two vertices at a time (SSE2, double as before): the corners
// of a part whose normals are kept (m_CarReflWeldCache), and the fingerprints that find a part again in the next frame.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace dx11z
{
    struct TlVertex;

    // Vertex of the reflection pass, the layout matches m_CarReflLayout.
    struct CarReflVertex
    {
        float m_Position[4]; // as the game's vertex: x, y in game pixels, z, 1 / w
        float m_View[3];
        float m_Normal[3];
        float m_Uv[3]; // u, v, alpha of the vertex colour
        float m_Object[3]; // position in the space of the part (rain drops and snow, w3: fixed on the car, not mirrored like the UV)
    };

    // Screen -> view -> space of the part.
    struct CarReflSpace
    {
        const float * m_Viewport = nullptr; // scale x, y, centre x, y
        const float * m_ViewOfClip = nullptr; // 4 x 4, row vectors
        const float * m_Origin = nullptr; // origin of the part in view space
        const double * m_ObjectOfView = nullptr; // 3 x 3, view -> part, mirror taken out
        const double * m_ObjectRaw = nullptr; // the same with the mirror, turns the kept normals into view space
        bool m_Blended = false; // the vertex alpha counts
    };

    // A corner that can be taken back from the screen.
    bool CarReflUsable( const TlVertex & vertex );

    // View position of a corner, 0 0 0 without a usable rhw.
    std::array<double, 3> CarReflViewOf( const TlVertex & vertex, const float * viewport, const float * view_of_clip );

    // The vertices of the pass, 'normals' in the space of the part (zero = no face there, the corner then faces the camera).
    void CarReflBuildVertices( const TlVertex * vertices, const std::array<float, 3> * normals, std::size_t count,
        const CarReflSpace & space, CarReflVertex * out );

    // Larger side of the batch on screen.
    float CarReflExtent( const TlVertex * vertices, std::size_t count );

    // Fingerprint of the index list and the texture coordinates, rounded to 1/4096 or 'exact' by their bits.
    std::uint64_t CarReflShape( const TlVertex * vertices, std::size_t count, const std::uint16_t * indices, std::size_t index_count, bool exact );

    // List that only grows and is written in place: no zeroing and no copy as with std::vector.
    template<class T>
    class AppendList
    {
    public:

        std::size_t size() const { return m_Size; }
        const T * data() const { return m_Data.get(); }
        void clear() { m_Size = 0; }

        // Room for 'count' more at the end, to be filled by the caller.
        T * Append( std::size_t count )
        {
            if (m_Size + count > m_Capacity)
            {
                const std::size_t capacity = (m_Size + count) * 2;
                auto larger = std::make_unique_for_overwrite<T[]>( capacity );
                for (std::size_t i = 0; i < m_Size; ++i)
                    larger[i] = m_Data[i];
                m_Data = std::move( larger );
                m_Capacity = capacity;
            }
            T * const at = m_Data.get() + m_Size;
            m_Size += count;
            return at;
        }

    private:

        std::unique_ptr<T[]> m_Data;
        std::size_t m_Size = 0;
        std::size_t m_Capacity = 0;
    };
}
