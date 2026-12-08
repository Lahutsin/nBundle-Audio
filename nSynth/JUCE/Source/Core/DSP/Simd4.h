#pragma once

#include <cmath>

#if defined (__aarch64__) || defined (__ARM_NEON)
    #include <arm_neon.h>
    #define NSYNTH_SIMD_NEON 1
#elif defined (__SSE__) || defined (_M_X64) || defined (_M_AMD64)
    #include <xmmintrin.h>
    #define NSYNTH_SIMD_SSE 1
#else
    #define NSYNTH_SIMD_SCALAR 1
#endif

namespace nsynth::simd
{
// Portable 4-wide single-precision SIMD vector (ARM64 NEON, x86 SSE, or scalar fallback).
struct Float4
{
#if defined (NSYNTH_SIMD_NEON)
    float32x4_t v;

    static inline Float4 set1 (float x) noexcept { return { vdupq_n_f32 (x) }; }
    static inline Float4 set (float a, float b, float c, float d) noexcept
    {
        const float tmp[4] = { a, b, c, d };
        return { vld1q_f32 (tmp) };
    }
    static inline Float4 load (const float* p) noexcept { return { vld1q_f32 (p) }; }
    inline void store (float* p) const noexcept { vst1q_f32 (p, v); }

    inline Float4 operator+ (Float4 o) const noexcept { return { vaddq_f32 (v, o.v) }; }
    inline Float4 operator- (Float4 o) const noexcept { return { vsubq_f32 (v, o.v) }; }
    inline Float4 operator* (Float4 o) const noexcept { return { vmulq_f32 (v, o.v) }; }
    static inline Float4 fma (Float4 a, Float4 b, Float4 c) noexcept { return { vmlaq_f32 (c.v, a.v, b.v) }; }
    inline float hsum() const noexcept
    {
        const float32x2_t sum2 = vadd_f32 (vget_low_f32 (v), vget_high_f32 (v));
        return vget_lane_f32 (vpadd_f32 (sum2, sum2), 0);
    }
    inline Float4 flushDenormal() const noexcept
    {
        const uint32x4_t mask = vcgtq_f32 (vabsq_f32 (v), vdupq_n_f32 (1.0e-15f));
        return { vreinterpretq_f32_u32 (vandq_u32 (vreinterpretq_u32_f32 (v), mask)) };
    }

#elif defined (NSYNTH_SIMD_SSE)
    __m128 v;

    static inline Float4 set1 (float x) noexcept { return { _mm_set1_ps (x) }; }
    static inline Float4 set (float a, float b, float c, float d) noexcept { return { _mm_set_ps (d, c, b, a) }; }
    static inline Float4 load (const float* p) noexcept { return { _mm_loadu_ps (p) }; }
    inline void store (float* p) const noexcept { _mm_storeu_ps (p, v); }

    inline Float4 operator+ (Float4 o) const noexcept { return { _mm_add_ps (v, o.v) }; }
    inline Float4 operator- (Float4 o) const noexcept { return { _mm_sub_ps (v, o.v) }; }
    inline Float4 operator* (Float4 o) const noexcept { return { _mm_mul_ps (v, o.v) }; }
    static inline Float4 fma (Float4 a, Float4 b, Float4 c) noexcept { return { _mm_add_ps (_mm_mul_ps (a.v, b.v), c.v) }; }
    inline float hsum() const noexcept
    {
        __m128 shuf = _mm_shuffle_ps (v, v, _MM_SHUFFLE (2, 3, 0, 1));
        __m128 sums = _mm_add_ps (v, shuf);
        shuf = _mm_movehl_ps (shuf, sums);
        sums = _mm_add_ss (sums, shuf);
        return _mm_cvtss_f32 (sums);
    }
    inline Float4 flushDenormal() const noexcept
    {
        const __m128 absMask = _mm_castsi128_ps (_mm_set1_epi32 (0x7fffffff));
        const __m128 mag = _mm_and_ps (v, absMask);
        const __m128 mask = _mm_cmpgt_ps (mag, _mm_set1_ps (1.0e-15f));
        return { _mm_and_ps (v, mask) };
    }

#else
    float v[4];

    static inline Float4 set1 (float x) noexcept { return { { x, x, x, x } }; }
    static inline Float4 set (float a, float b, float c, float d) noexcept { return { { a, b, c, d } }; }
    static inline Float4 load (const float* p) noexcept { return { { p[0], p[1], p[2], p[3] } }; }
    inline void store (float* p) const noexcept { for (int i = 0; i < 4; ++i) p[i] = v[i]; }

    inline Float4 operator+ (Float4 o) const noexcept { return { { v[0] + o.v[0], v[1] + o.v[1], v[2] + o.v[2], v[3] + o.v[3] } }; }
    inline Float4 operator- (Float4 o) const noexcept { return { { v[0] - o.v[0], v[1] - o.v[1], v[2] - o.v[2], v[3] - o.v[3] } }; }
    inline Float4 operator* (Float4 o) const noexcept { return { { v[0] * o.v[0], v[1] * o.v[1], v[2] * o.v[2], v[3] * o.v[3] } }; }
    static inline Float4 fma (Float4 a, Float4 b, Float4 c) noexcept { return a * b + c; }
    inline float hsum() const noexcept { return v[0] + v[1] + v[2] + v[3]; }
    inline Float4 flushDenormal() const noexcept
    {
        return { { std::abs (v[0]) < 1.0e-15f ? 0.0f : v[0], std::abs (v[1]) < 1.0e-15f ? 0.0f : v[1],
                   std::abs (v[2]) < 1.0e-15f ? 0.0f : v[2], std::abs (v[3]) < 1.0e-15f ? 0.0f : v[3] } };
    }
#endif
};
} // namespace nsynth::simd
