///
/// @file   BailliePSW_x86_avx2.hpp
/// @brief  AVX2 & FMA versions of the strong probable prime tests of
///         BailliePSW.cpp for numbers < 2^50. The residues are stored
///         as doubles and FMA computes their products exactly. Each
///         vector holds 4 candidates and up to 4 vectors are
///         interleaved. For larger numbers AVX2 is not faster than
///         the scalar code.
///
///         The results are exact only if the floating-point
///         operations are performed as written and the CPU rounds
///         to nearest. opaque_x86_avx2() ensures the former even
///         with options such as -ffast-math, and these kernels are
///         only used if isRoundingToNearest_x86_avx2() is true.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef BAILLIEPSW_X86_AVX2_HPP
#define BAILLIEPSW_X86_AVX2_HPP

#include "BailliePSW.hpp"

#include <primesieve/cpu_arch_macros.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>

#include <immintrin.h>
#include <stdint.h>

#define AVX2_HELPER PRIMESIEVE_TARGET_HELPER("avx2,fma")

// MSVC's /fp:fast must not reorder floating-point operations
#if defined(_MSC_VER) && \
   !defined(__clang__)
  #pragma float_control(precise, on, push)
#endif

namespace {

/// GCC and Clang must treat the returned value as unknown, so
/// that they can't use how it was computed to reorder or
/// simplify later floating-point operations.
///
AVX2_HELPER __m256d opaque_x86_avx2(__m256d x)
{
#if defined(__GNUC__) || \
    defined(__clang__)
  __asm__("" : "+x"(x));
#endif
  return x;
}

/// Convert 4 integers < 2^63 to doubles
AVX2_HELPER __m256d loadDouble_x86_avx2(const uint64_t* x)
{
  return _mm256_set_pd((double) (int64_t) x[3],
                       (double) (int64_t) x[2],
                       (double) (int64_t) x[1],
                       (double) (int64_t) x[0]);
}

/// Arithmetic modulo 4 odd n < 2^50, values are in [0, n)
struct ModDouble_x86_avx2
{
  __m256d n;
  /// (1 - 2^-51) / n rounded, this is slightly less than 1/n
  __m256d inverse;

  AVX2_HELPER void init(const uint64_t* mod)
  {
    n = loadDouble_x86_avx2(mod);
    __m256d lessThanOne = _mm256_set1_pd(1.0 - 1.0 / (1ull << 51));
    inverse = _mm256_div_pd(lessThanOne, n);
  }

  /// r mod n for r in (-n, n)
  AVX2_HELPER __m256d addIfNegative(__m256d r) const
  {
    __m256d isNegative = _mm256_cmp_pd(r, _mm256_setzero_pd(), _CMP_LT_OQ);
    return _mm256_add_pd(r, _mm256_and_pd(n, isNegative));
  }

  /// r mod n for r in [0, 2n)
  AVX2_HELPER __m256d subIfGreaterEqual(__m256d r) const
  {
    __m256d isGreaterEqual = _mm256_cmp_pd(r, n, _CMP_GE_OQ);
    return _mm256_sub_pd(r, _mm256_and_pd(n, isGreaterEqual));
  }

  /// a1 * a2 mod n for a1, a2 in [0, n). This is Function 16 of
  /// J. van der Hoeven, G. Lecerf and G. Quintin, Modular SIMD
  /// arithmetic in Mathemagix (2016), with p = n and u = inverse.
  /// As u < 1/p here, b <= a1 * a2 / p and line 8 of Function 16
  /// is not needed. Requires rounding to nearest.
  /// https://arxiv.org/abs/1407.3383
  ///
  AVX2_HELPER __m256d mul(__m256d a1, __m256d a2) const
  {
    // h + l = a1 * a2 exactly. The compiler must not see that
    // h = a1 * a2, or it could use that to rewrite l.
    __m256d h = opaque_x86_avx2(_mm256_mul_pd(a1, a2));
    __m256d l = opaque_x86_avx2(_mm256_fmsub_pd(a1, a2, h));
    __m256d b = _mm256_mul_pd(h, inverse);
    __m256d c = _mm256_floor_pd(b);
    __m256d d = _mm256_fnmadd_pd(c, n, h);
    // b > a1 * a2 / n - 1 as n < 2^50, hence e is in [0, 2n)
    __m256d e = _mm256_add_pd(d, l);
    return subIfGreaterEqual(e);
  }

  AVX2_HELPER __m256d sub(__m256d a, __m256d b) const
  {
    return addIfNegative(_mm256_sub_pd(a, b));
  }
};

AVX2_HELPER uint64_t equalMask_x86_avx2(__m256d a, __m256d b)
{
  return _mm256_movemask_pd(_mm256_cmp_pd(a, b, _CMP_EQ_OQ));
}

/// Lanes with r < s
AVX2_HELPER uint64_t lessMask_x86_avx2(uint64_t r, __m256i s)
{
  __m256i mask = _mm256_cmpgt_epi64(s, _mm256_set1_epi64x((long long) r));
  return _mm256_movemask_pd(_mm256_castsi256_pd(mask));
}

/// All bits of the lanes whose bit is set in d
AVX2_HELPER __m256d bitMask_x86_avx2(__m256i d, __m256i bit)
{
  __m256i mask = _mm256_cmpeq_epi64(_mm256_and_si256(d, bit), bit);
  return _mm256_castsi256_pd(mask);
}

#if defined(ENABLE_MULTIARCH_AVX2_FMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx2,fma")
#endif
bool isRoundingToNearest_x86_avx2()
{
  return _MM_GET_ROUNDING_MODE() == _MM_ROUND_NEAREST;
}

/// Strong probable prime test to base 2
template <int VECS>
#if defined(ENABLE_MULTIARCH_AVX2_FMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx2,fma")
#endif
uint64_t strongTest_x86_avx2(const primesieve::SimdCandidates& c)
{
  ModDouble_x86_avx2 m[VECS];
  __m256d x[VECS];
  __m256i d[VECS];
  __m256d one = _mm256_set1_pd(1);

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 4]);
    d[v] = _mm256_load_si256((const __m256i*) &c.d[v * 4]);
    x[v] = one;
  }

  // x = 2^d
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    __m256i bit = _mm256_set1_epi64x((long long) (1ull << j));

    for (int v = 0; v < VECS; v++)
    {
      __m256d square = m[v].mul(x[v], x[v]);
      __m256d y = _mm256_add_pd(square, _mm256_and_pd(square, bitMask_x86_avx2(d[v], bit)));
      x[v] = m[v].subIfGreaterEqual(y);
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    __m256d minusOne = _mm256_sub_pd(m[v].n, one);
    __m256i s = _mm256_load_si256((const __m256i*) &c.s[v * 4]);
    uint64_t pass = equalMask_x86_avx2(x[v], one) |
                    equalMask_x86_avx2(x[v], minusOne);

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      x[v] = m[v].mul(x[v], x[v]);
      pass |= lessMask_x86_avx2(r, s) & equalMask_x86_avx2(x[v], minusOne);
    }

    result |= pass << (v * 4);
  }

  return result;
}

/// Strong Lucas probable prime test
template <int VECS>
#if defined(ENABLE_MULTIARCH_AVX2_FMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx2,fma")
#endif
uint64_t strongLucasTest_x86_avx2(const primesieve::SimdCandidates& c)
{
  ModDouble_x86_avx2 m[VECS];
  __m256i d[VECS];
  __m256d two[VECS];
  __m256d P[VECS];
  __m256d v0[VECS];
  __m256d v1[VECS];

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 4]);
    d[v] = _mm256_load_si256((const __m256i*) &c.d[v * 4]);
    two[v] = loadDouble_x86_avx2(&c.a[v * 4]);
    P[v] = loadDouble_x86_avx2(&c.b[v * 4]);
    v0[v] = two[v];
    v1[v] = P[v];
  }

  // Montgomery ladder: (v0, v1) = (V_k, V_k+1), k = 0..d
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    __m256i bit = _mm256_set1_epi64x((long long) (1ull << j));

    for (int v = 0; v < VECS; v++)
    {
      __m256d isOne = bitMask_x86_avx2(d[v], bit);
      __m256d x = _mm256_blendv_pd(v0[v], v1[v], isOne);
      __m256d mixed = m[v].sub(m[v].mul(v0[v], v1[v]), P[v]);
      __m256d square = m[v].sub(m[v].mul(x, x), two[v]);
      v0[v] = _mm256_blendv_pd(square, mixed, isOne);
      v1[v] = _mm256_blendv_pd(mixed, square, isOne);
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    __m256d zero = _mm256_setzero_pd();
    __m256i s = _mm256_load_si256((const __m256i*) &c.s[v * 4]);
    __m256d minusTwo = m[v].sub(zero, two[v]);
    __m256d minusP = m[v].sub(zero, P[v]);
    uint64_t pass = (equalMask_x86_avx2(v0[v], two[v]) &
                     equalMask_x86_avx2(v1[v], P[v])) |
                    (equalMask_x86_avx2(v0[v], minusTwo) &
                     equalMask_x86_avx2(v1[v], minusP));

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      pass |= lessMask_x86_avx2(r, s) & equalMask_x86_avx2(v0[v], zero);
      v0[v] = m[v].sub(m[v].mul(v0[v], v0[v]), two[v]);
    }

    result |= pass << (v * 4);
  }

  return result;
}

template <int VECS>
uint64_t strongTests_x86_avx2(const primesieve::SimdCandidates& c, bool isBase2)
{
  if (isBase2)
    return strongTest_x86_avx2<VECS>(c);
  else
    return strongLucasTest_x86_avx2<VECS>(c);
}

/// Test the candidates of the first vecs vectors of c, returns
/// a bit mask of the candidates which pass the test.
///
inline uint64_t strongTests_x86_avx2(const primesieve::SimdCandidates& c,
                                     int vecs,
                                     bool isBase2)
{
  switch (vecs)
  {
    case 1: return strongTests_x86_avx2<1>(c, isBase2);
    case 2: return strongTests_x86_avx2<2>(c, isBase2);
    case 3: return strongTests_x86_avx2<3>(c, isBase2);
    default: return strongTests_x86_avx2<4>(c, isBase2);
  }
}

} // namespace

#if defined(_MSC_VER) && \
   !defined(__clang__)
  #pragma float_control(pop)
#endif

#undef AVX2_HELPER

#endif
