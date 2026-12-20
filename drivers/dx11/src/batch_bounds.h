// batch_bounds.h – What ApplyPipeline wants to know about all vertices of a batch, four vertices at a time (SSE2).
// Measured once per batch: every pass of it (edges, shore, back faces) and the light culling use the same values.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dx11z
{
    struct TlVertex;

    struct BatchBounds
    {
        float m_Z[2] = { 1e30f, -1e30f };   // smallest, largest; a NaN counts for neither
        float m_Rhw[2] = { 1e30f, -1e30f };
        bool m_Opaque = true;               // vertex alpha 255 everywhere
    };

    BatchBounds MeasureBatch( const TlVertex * vertices, std::size_t count );

    // Box of the batch in view space, 'projection' = scale x, scale y, centre x, centre y of the screen. False when a
    // vertex has no usable rhw.
    bool MeasureViewBox( const TlVertex * vertices, std::size_t count, const float * projection, float ( & low )[3], float ( & high )[3] );
}
