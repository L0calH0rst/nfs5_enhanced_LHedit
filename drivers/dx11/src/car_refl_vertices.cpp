// car_refl_vertices.cpp – see car_refl_vertices.h.

#include "driver.h"
#include "car_refl_vertices.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <emmintrin.h>

namespace dx11z
{
    namespace
    {
        static_assert( sizeof( CarReflVertex ) == 64 && offsetof( CarReflVertex, m_View ) == 16 && offsetof( CarReflVertex, m_Normal ) == 28 &&
            offsetof( CarReflVertex, m_Uv ) == 40 && offsetof( CarReflVertex, m_Object ) == 52 );
        static_assert( offsetof( TlVertex, m_X ) == 0 && offsetof( TlVertex, m_Rhw ) == 12 && offsetof( TlVertex, m_V0 ) == offsetof( TlVertex, m_U0 ) + 4 );

        // x * a + y * b + z * c of two vertices, added in this order as the plain loop does.
        __m128d Dot( const __m128d ( & v )[3], double a, double b, double c )
        {
            return _mm_add_pd( _mm_add_pd( _mm_mul_pd( v[0], _mm_set1_pd( a ) ), _mm_mul_pd( v[1], _mm_set1_pd( b ) ) ),
                _mm_mul_pd( v[2], _mm_set1_pd( c ) ) );
        }

        __m128d Pair( float first, float second )
        {
            return _mm_cvtps_pd( _mm_unpacklo_ps( _mm_set_ss( first ), _mm_set_ss( second ) ) );
        }

        // Two floats each of two vertices: first.a first.b second.a second.b.
        __m128 TwoOfTwo( const float * first, const float * second )
        {
            return _mm_loadh_pi( _mm_loadl_pi( _mm_setzero_ps(), reinterpret_cast<const __m64 *>(first) ), reinterpret_cast<const __m64 *>(second) );
        }

        // Two 64 bit sums side by side, each step (sum ^ value) x odd number is reversible: no value gets lost on the way.
        class Fingerprint
        {
        public:

            explicit Fingerprint( std::uint32_t seed ) : m_Sum( _mm_set_epi32( 0x6A09E667, 0x3C6EF372, static_cast<int>(seed), 0x510E527F ) )
            {
            }

            void Add( __m128i value )
            {
                const __m128i factor = _mm_set1_epi64x( 0x9E3779B1 );
                m_Sum = _mm_xor_si128( m_Sum, value );
                m_Sum = _mm_add_epi64( _mm_mul_epu32( m_Sum, factor ), _mm_slli_epi64( _mm_mul_epu32( _mm_srli_epi64( m_Sum, 32 ), factor ), 32 ) );
                m_Sum = _mm_xor_si128( m_Sum, _mm_srli_epi64( m_Sum, 29 ) );
            }

            std::uint64_t Get() const
            {
                alignas( 16 ) std::uint64_t sum[2];
                _mm_store_si128( reinterpret_cast<__m128i *>(sum), m_Sum );
                std::uint64_t both = sum[0] * 0xC2B2AE3D27D4EB4Full ^ (sum[1] >> 31 | sum[1] << 33) * 0x9E3779B97F4A7C15ull;
                both ^= both >> 32;
                return both * 0xD6E8FEB86659FD93ull;
            }

        private:

            __m128i m_Sum;
        };
    }

    bool CarReflUsable(
        const TlVertex & vertex
    )
    {
        return vertex.m_Rhw > 0.0f && vertex.m_Rhw < 1e30f;
    }

    std::array<double, 3> CarReflViewOf(
        const TlVertex & vertex,
        const float * viewport,
        const float * view_of_clip
    )
    {
        std::array<double, 3> out = { 0.0, 0.0, 0.0 };
        if (!CarReflUsable( vertex ))
            return out;
        // Camera space: screen -> clip (xc, yc, wc) -> view, as the water reflections.
        const double w = 1.0 / vertex.m_Rhw;
        const double clip[4] = { (vertex.m_X - viewport[2]) * w / viewport[0], (vertex.m_Y - viewport[3]) * w / viewport[1], w, 1.0 };
        for (std::size_t j = 0; j < 3; ++j)
            out[j] = clip[0] * view_of_clip[j] + clip[1] * view_of_clip[4 + j] + clip[2] * view_of_clip[8 + j] + clip[3] * view_of_clip[12 + j];
        return out;
    }

    void CarReflBuildVertices(
        const TlVertex * vertices,
        const std::array<float, 3> * normals,
        std::size_t count,
        const CarReflSpace & space,
        CarReflVertex * out
    )
    {
        const float * const m = space.m_ViewOfClip;
        const double * const raw = space.m_ObjectRaw;
        const double * const object = space.m_ObjectOfView;
        const __m128d zero = _mm_setzero_pd();
        const __m128d one = _mm_set1_pd( 1.0 );
        for (std::size_t i = 0; i < count; i += 2)
        {
            // An odd last corner is worked out twice, its second result is not stored.
            const std::size_t second = i + 1 < count ? i + 1 : i;
            const TlVertex & a = vertices[i];
            const TlVertex & b = vertices[second];

            // View position, 0 0 0 without a usable rhw.
            const __m128d rhw = Pair( a.m_Rhw, b.m_Rhw );
            const __m128d usable = _mm_and_pd( _mm_cmpgt_pd( rhw, zero ), _mm_cmplt_pd( rhw, _mm_set1_pd( static_cast<double>(1e30f) ) ) );
            const __m128d w = _mm_div_pd( one, rhw );
            const __m128d clip[3] = {
                _mm_div_pd( _mm_mul_pd( Pair( a.m_X - space.m_Viewport[2], b.m_X - space.m_Viewport[2] ), w ), _mm_set1_pd( space.m_Viewport[0] ) ),
                _mm_div_pd( _mm_mul_pd( Pair( a.m_Y - space.m_Viewport[3], b.m_Y - space.m_Viewport[3] ), w ), _mm_set1_pd( space.m_Viewport[1] ) ), w };
            __m128d view[3], from_origin[3];
            for (int j = 0; j < 3; ++j)
            {
                view[j] = _mm_and_pd( usable, _mm_add_pd( Dot( clip, m[j], m[4 + j], m[8 + j] ), _mm_set1_pd( m[12 + j] ) ) );
                from_origin[j] = _mm_sub_pd( view[j], _mm_set1_pd( space.m_Origin[j] ) );
            }

            // Normal: turned from the part into view space. Without a face there: towards the camera.
            const auto & na = normals[i];
            const auto & nb = normals[second];
            const __m128d kept[3] = { Pair( na[0], nb[0] ), Pair( na[1], nb[1] ), Pair( na[2], nb[2] ) };
            __m128d normal[3];
            for (int j = 0; j < 3; ++j)
                normal[j] = Dot( kept, raw[j * 3], raw[j * 3 + 1], raw[j * 3 + 2] );
            const auto length_of = []( const __m128d ( & v )[3] )
            {
                return _mm_sqrt_pd( _mm_add_pd( _mm_add_pd( _mm_mul_pd( v[0], v[0] ), _mm_mul_pd( v[1], v[1] ) ), _mm_mul_pd( v[2], v[2] ) ) );
            };
            const __m128d length = length_of( normal );
            const __m128d long_enough = _mm_cmpgt_pd( length, _mm_set1_pd( 1e-20 ) );
            __m128d any = zero;
            for (__m128d & x : normal)
            {
                x = _mm_and_pd( long_enough, _mm_div_pd( x, length ) );
                any = _mm_or_pd( any, _mm_cmpneq_pd( x, zero ) );
            }
            if (_mm_movemask_pd( any ) != 3)
            {
                const __m128d distance = length_of( view );
                const __m128d away = _mm_cmpgt_pd( distance, zero );
                for (int j = 0; j < 3; ++j)
                {
                    const __m128d back = _mm_and_pd( away, _mm_div_pd( _mm_xor_pd( view[j], _mm_set1_pd( -0.0 ) ), distance ) );
                    normal[j] = _mm_or_pd( _mm_and_pd( any, normal[j] ), _mm_andnot_pd( any, back ) );
                }
            }

            // Two vertices of 16 floats: position | view, normal x | normal y z, uv | alpha, object.
            const auto floats = []( __m128d first, __m128d then ) { return _mm_movelh_ps( _mm_cvtpd_ps( first ), _mm_cvtpd_ps( then ) ); };
            const __m128 view_xy = floats( view[0], view[1] ); // x0 x1 y0 y1
            const __m128 view_z_normal_x = floats( view[2], normal[0] );
            const __m128 normal_yz = floats( normal[1], normal[2] );
            const __m128 object_xy = floats( Dot( from_origin, object[0], object[3], object[6] ), Dot( from_origin, object[1], object[4], object[7] ) );
            const __m128 object_z = _mm_cvtpd_ps( Dot( from_origin, object[2], object[5], object[8] ) );
            const __m128 uv = TwoOfTwo( &a.m_U0, &b.m_U0 );
            const float alpha_a = space.m_Blended ? static_cast<float>(a.m_Diffuse >> 24) / 255.0f : 1.0f;
            const float alpha_b = space.m_Blended ? static_cast<float>(b.m_Diffuse >> 24) / 255.0f : 1.0f;
            const __m128 alpha = _mm_unpacklo_ps( _mm_set_ss( alpha_a ), _mm_set_ss( alpha_b ) );
            const __m128 alpha_object = _mm_unpacklo_ps( alpha, object_xy ); // alpha0 x0 alpha1 x1
            const __m128 object_yz = _mm_unpacklo_ps( _mm_movehl_ps( object_xy, object_xy ), object_z ); // y0 z0 y1 z1

            float * at = out[i].m_Position;
            _mm_storeu_ps( at, _mm_loadu_ps( &a.m_X ) );
            _mm_storeu_ps( at + 4, _mm_shuffle_ps( view_xy, view_z_normal_x, _MM_SHUFFLE( 2, 0, 2, 0 ) ) );
            _mm_storeu_ps( at + 8, _mm_shuffle_ps( normal_yz, uv, _MM_SHUFFLE( 1, 0, 2, 0 ) ) );
            _mm_storeu_ps( at + 12, _mm_movelh_ps( alpha_object, object_yz ) );
            if (second == i)
                break;
            at = out[second].m_Position;
            _mm_storeu_ps( at, _mm_loadu_ps( &b.m_X ) );
            _mm_storeu_ps( at + 4, _mm_shuffle_ps( view_xy, view_z_normal_x, _MM_SHUFFLE( 3, 1, 3, 1 ) ) );
            _mm_storeu_ps( at + 8, _mm_shuffle_ps( normal_yz, uv, _MM_SHUFFLE( 3, 2, 3, 1 ) ) );
            _mm_storeu_ps( at + 12, _mm_movehl_ps( object_yz, alpha_object ) );
        }
    }

    float CarReflExtent(
        const TlVertex * vertices,
        std::size_t count
    )
    {
        // The order of the operands lets a NaN drop out, as std::min( so far, value ).
        __m128 low = _mm_set1_ps( 1e30f );
        __m128 high = _mm_set1_ps( -1e30f );
        for (std::size_t i = 0; i < count; i += 2)
        {
            const __m128 xy = TwoOfTwo( &vertices[i].m_X, &vertices[i + 1 < count ? i + 1 : i].m_X );
            low = _mm_min_ps( xy, low );
            high = _mm_max_ps( xy, high );
        }
        low = _mm_min_ps( low, _mm_movehl_ps( low, low ) );
        high = _mm_max_ps( high, _mm_movehl_ps( high, high ) );
        alignas( 16 ) float size[4];
        _mm_store_ps( size, _mm_sub_ps( high, low ) );
        return std::max( size[0], size[1] );
    }

    std::uint64_t CarReflShape(
        const TlVertex * vertices,
        std::size_t count,
        const std::uint16_t * indices,
        std::size_t index_count,
        bool exact
    )
    {
        Fingerprint print( static_cast<std::uint32_t>(count * 0x10001u + index_count) );
        std::size_t i = 0;
        for (; i + 8 <= index_count; i += 8)
            print.Add( _mm_loadu_si128( reinterpret_cast<const __m128i *>(indices + i) ) );
        if (i < index_count)
        {
            alignas( 16 ) std::uint16_t rest[8] = {};
            std::memcpy( rest, indices + i, (index_count - i) * sizeof( std::uint16_t ) );
            print.Add( _mm_load_si128( reinterpret_cast<const __m128i *>(rest) ) );
        }
        const __m128 scale = _mm_set1_ps( 4096.0f );
        for (i = 0; i < count; i += 2)
        {
            const __m128 uv = TwoOfTwo( &vertices[i].m_U0, &vertices[i + 1 < count ? i + 1 : i].m_U0 );
            print.Add( exact ? _mm_castps_si128( uv ) : _mm_cvtps_epi32( _mm_mul_ps( uv, scale ) ) );
        }
        return print.Get();
    }
}
