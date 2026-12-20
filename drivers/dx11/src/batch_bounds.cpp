// batch_bounds.cpp – see batch_bounds.h.

#include "driver.h"
#include "batch_bounds.h"

#include <emmintrin.h>

namespace dx11z
{
    namespace
    {
        // Vertex i of the batch, the last one again behind its end: that changes no smallest or largest value.
        const TlVertex & At( const TlVertex * vertices, std::size_t count, std::size_t i )
        {
            return vertices[i < count ? i : count - 1];
        }

        struct Four
        {
            __m128 m_X, m_Y, m_Z, m_Rhw;
        };

        Four Load( const TlVertex * vertices, std::size_t count, std::size_t i )
        {
            static_assert( offsetof( TlVertex, m_X ) == 0 && offsetof( TlVertex, m_Rhw ) == 12 );
            Four v = { _mm_loadu_ps( &vertices[i].m_X ), _mm_loadu_ps( &At( vertices, count, i + 1 ).m_X ),
                _mm_loadu_ps( &At( vertices, count, i + 2 ).m_X ), _mm_loadu_ps( &At( vertices, count, i + 3 ).m_X ) };
            _MM_TRANSPOSE4_PS( v.m_X, v.m_Y, v.m_Z, v.m_Rhw );
            return v;
        }

        // Smallest and largest of the values so far; the order of the operands lets a NaN drop out, as std::min( so far, value ).
        struct Range
        {
            __m128 m_Low = _mm_set1_ps( 1e30f );
            __m128 m_High = _mm_set1_ps( -1e30f );

            void Add( __m128 value )
            {
                m_Low = _mm_min_ps( value, m_Low );
                m_High = _mm_max_ps( value, m_High );
            }
            void Get( float & low, float & high ) const
            {
                const __m128 low2 = _mm_min_ps( m_Low, _mm_movehl_ps( m_Low, m_Low ) );
                const __m128 high2 = _mm_max_ps( m_High, _mm_movehl_ps( m_High, m_High ) );
                low = _mm_cvtss_f32( _mm_min_ss( low2, _mm_shuffle_ps( low2, low2, 1 ) ) );
                high = _mm_cvtss_f32( _mm_max_ss( high2, _mm_shuffle_ps( high2, high2, 1 ) ) );
            }
        };
    }

    BatchBounds MeasureBatch(
        const TlVertex * vertices,
        std::size_t count
    )
    {
        BatchBounds bounds;
        Range z, rhw;
        std::uint32_t colours = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < count; i += 4)
        {
            const Four v = Load( vertices, count, i );
            z.Add( v.m_Z );
            rhw.Add( v.m_Rhw );
            for (std::size_t k = 0; k < 4; ++k)
                colours &= At( vertices, count, i + k ).m_Diffuse;
        }
        z.Get( bounds.m_Z[0], bounds.m_Z[1] );
        rhw.Get( bounds.m_Rhw[0], bounds.m_Rhw[1] );
        bounds.m_Opaque = (colours >> 24) == 0xFF;
        return bounds;
    }

    bool MeasureViewBox(
        const TlVertex * vertices,
        std::size_t count,
        const float * projection,
        float ( & low )[3],
        float ( & high )[3]
    )
    {
        const __m128 scale_x = _mm_set1_ps( projection[0] ), scale_y = _mm_set1_ps( projection[1] );
        const __m128 centre_x = _mm_set1_ps( projection[2] ), centre_y = _mm_set1_ps( projection[3] );
        const __m128 one = _mm_set1_ps( 1.0f );
        Range box[3];
        for (std::size_t i = 0; i < count; i += 4)
        {
            const Four v = Load( vertices, count, i );
            const __m128 usable = _mm_and_ps( _mm_cmpgt_ps( v.m_Rhw, _mm_setzero_ps() ), _mm_cmplt_ps( v.m_Rhw, _mm_set1_ps( 1e30f ) ) );
            if (_mm_movemask_ps( usable ) != 15)
                return false;
            const __m128 w = _mm_div_ps( one, v.m_Rhw );
            box[0].Add( _mm_div_ps( _mm_mul_ps( _mm_sub_ps( v.m_X, centre_x ), w ), scale_x ) );
            box[1].Add( _mm_div_ps( _mm_mul_ps( _mm_sub_ps( v.m_Y, centre_y ), w ), scale_y ) );
            box[2].Add( w );
        }
        for (int axis = 0; axis < 3; ++axis)
            box[axis].Get( low[axis], high[axis] );
        return true;
    }
}
