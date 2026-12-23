#pragma once

#include <cmath>

#if defined(__AVX__) || defined(__SSE4_1__)
#define TRE_SIMD_SSE
#include <smmintrin.h>
#endif

namespace tre {

namespace simd {

// float overloads ============================================================
// They allow to write a kernel once, "template <class T>", with T = float or T = f4.

inline float min(float a, float b) { return a < b ? a : b; }
inline float max(float a, float b) { return a > b ? a : b; }
inline float floor(float a) { return std::floor(a); }

// f4 =========================================================================

/**
 * @brief struct f4: 4 packed floats.
 */
#ifdef TRE_SIMD_SSE

struct f4
{
  __m128 v;
  f4() = default;
  f4(__m128 a) : v(a) {}
  f4(float a) : v(_mm_set1_ps(a)) {}
  f4(float a, float b, float c, float d) : v(_mm_setr_ps(a, b, c, d)) {}
};

inline f4   operator+(f4 a, f4 b) { return _mm_add_ps(a.v, b.v); }
inline f4   operator-(f4 a, f4 b) { return _mm_sub_ps(a.v, b.v); }
inline f4   operator*(f4 a, f4 b) { return _mm_mul_ps(a.v, b.v); }
inline f4   operator/(f4 a, f4 b) { return _mm_div_ps(a.v, b.v); }
inline f4   min(f4 a, f4 b) { return _mm_min_ps(a.v, b.v); }
inline f4   max(f4 a, f4 b) { return _mm_max_ps(a.v, b.v); }
inline f4   floor(f4 a) { return _mm_floor_ps(a.v); }

inline f4   load4(const float *p) { return _mm_loadu_ps(p); } ///< no alignment required
inline void store4(float *p, f4 a) { _mm_storeu_ps(p, a.v); } ///< no alignment required
inline void transpose4(f4 &a, f4 &b, f4 &c, f4 &d) { _MM_TRANSPOSE4_PS(a.v, b.v, c.v, d.v); }

inline int  maskLessEqual(f4 a, f4 b) { return _mm_movemask_ps(_mm_cmple_ps(a.v, b.v)); } ///< bit i: a[i] <= b[i]

#else

struct f4
{
  float v[4];
  f4() = default;
  f4(float a) : v{a, a, a, a} {}
  f4(float a, float b, float c, float d) : v{a, b, c, d} {}
};

inline f4   operator+(const f4 &a, const f4 &b) { return f4(a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3]); }
inline f4   operator-(const f4 &a, const f4 &b) { return f4(a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2], a.v[3] - b.v[3]); }
inline f4   operator*(const f4 &a, const f4 &b) { return f4(a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3]); }
inline f4   operator/(const f4 &a, const f4 &b) { return f4(a.v[0] / b.v[0], a.v[1] / b.v[1], a.v[2] / b.v[2], a.v[3] / b.v[3]); }
inline f4   min(const f4 &a, const f4 &b) { return f4(min(a.v[0], b.v[0]), min(a.v[1], b.v[1]), min(a.v[2], b.v[2]), min(a.v[3], b.v[3])); }
inline f4   max(const f4 &a, const f4 &b) { return f4(max(a.v[0], b.v[0]), max(a.v[1], b.v[1]), max(a.v[2], b.v[2]), max(a.v[3], b.v[3])); }
inline f4   floor(const f4 &a) { return f4(floor(a.v[0]), floor(a.v[1]), floor(a.v[2]), floor(a.v[3])); }

inline f4   load4(const float *p) { return f4(p[0], p[1], p[2], p[3]); }
inline void store4(float *p, const f4 &a) { p[0] = a.v[0]; p[1] = a.v[1]; p[2] = a.v[2]; p[3] = a.v[3]; }
inline void transpose4(f4 &a, f4 &b, f4 &c, f4 &d)
{
  const f4 a0 = a, b0 = b, c0 = c, d0 = d;
  a = f4(a0.v[0], b0.v[0], c0.v[0], d0.v[0]);
  b = f4(a0.v[1], b0.v[1], c0.v[1], d0.v[1]);
  c = f4(a0.v[2], b0.v[2], c0.v[2], d0.v[2]);
  d = f4(a0.v[3], b0.v[3], c0.v[3], d0.v[3]);
}

inline int  maskLessEqual(const f4 &a, const f4 &b)
{
  return int(a.v[0] <= b.v[0]) | (int(a.v[1] <= b.v[1]) << 1) | (int(a.v[2] <= b.v[2]) << 2) | (int(a.v[3] <= b.v[3]) << 3);
}

#endif

// math =======================================================================

/**
 * @brief fastSin: polynomial approximation of sin(x). The error is below 1e-4 for |x| < 2000.
 */
template <class T> inline T fastSin(const T &x)
{
  const T q = floor(x * 0.318309886f + 0.5f); // x = q pi + r, with r in [-pi/2, pi/2]
  const T r = (x - q * 3.140625f) - q * 9.67653589793e-4f;
  const T sign = 1.f - 4.f * (q * 0.5f - floor(q * 0.5f)); // q even: 1, q odd: -1
  const T r2 = r * r;
  return sign * r * (1.f + r2 * (-0.1666666f + r2 * (8.33303e-3f + r2 * (-1.98e-4f + r2 * 2.6e-6f))));
}

/**
 * @brief fastCos: polynomial approximation of cos(x), T = float or f4. The error is below 1e-4 for |x| < 2000.
 */
template <class T> inline T fastCos(const T &x) { return fastSin<T>(x + 1.57079633f); }

} // namespace simd

} // namespace tre
