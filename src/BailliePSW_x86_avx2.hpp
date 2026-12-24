///
/// @file   BailliePSW_x86_avx2.hpp
/// @brief  AVX2 & FMA versions of the strong probable prime tests of
///         BailliePSW.cpp for numbers < 2^50. The residues are
///         integers stored as doubles and FMA computes their products
///         exactly. Each vector holds 4 candidates and up to 8
///         vectors are interleaved. For larger numbers AVX2 is not
///         faster than the scalar code.
///
///         Interleaving independent computations keeps the FMA units
///         busy, see P. Fortin, A. Fleury, F. Lemaire and M. Monagan,
///         High performance SIMD modular arithmetic for polynomial
///         evaluation (2021): https://arxiv.org/abs/2004.11571
///
///         The residues are in [-n, n] instead of [0, n). Such a
///         redundant representation is used e.g. by D. Harvey,
///         Faster arithmetic for number-theoretic transforms:
///         https://arxiv.org/abs/1205.2926
///         Hence no correction is needed after a multiplication,
///         which is faster. opaque_x86_avx2() keeps the results exact
///         with options such as -ffast-math. If the CPU does not
///         round to nearest the numbers must be < 2^49.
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
/// simplify later floating-point operations. For such pitfalls
/// see D. Monniaux, The pitfalls of verifying floating-point
/// computations (2008): https://arxiv.org/abs/cs/0701192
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

/// Arithmetic modulo 4 odd n < 2^50 on integers stored as doubles.
/// Residues are in [-n, n], hence they may be negative.
struct ModDouble_x86_avx2
{
  __m256d n;
  /// 1/n, rounded according to the current rounding mode
  __m256d inverse;

  AVX2_HELPER void init(const uint64_t* mod)
  {
    n = loadDouble_x86_avx2(mod);
    inverse = _mm256_div_pd(_mm256_set1_pd(1), n);
  }

  /// The argument s of mulSub(a, b, c), this is c / n - 1/2
  AVX2_HELPER __m256d shift(__m256d c) const
  {
    __m256d half = _mm256_set1_pd(0.5);
    return opaque_x86_avx2(_mm256_fmsub_pd(c, inverse, half));
  }

  /// (a * b - c) mod n for |a|, |b| <= n and 0 <= c < n, the result
  /// is in (-n, n). s must be shift(c).
  ///
  /// This is Function 16 of J. van der Hoeven, G. Lecerf and
  /// G. Quintin, Modular SIMD arithmetic in Mathemagix (2016),
  /// https://arxiv.org/abs/1407.3383, but the quotient is shifted
  /// by 1/2 so that the remainder is in (-n, n) and the corrections
  /// of lines 7 and 8 are not needed.
  ///
  /// Apart from the subtraction of c this is the mul_mod algorithm
  /// with signed residues of J. van der Hoeven and G. Lecerf,
  /// Implementing number theoretic transforms (2026):
  /// https://hal.science/hal-04841449
  ///
  /// Subtracting c before the only reduction is called delayed
  /// reduction, see J.-G. Dumas, P. Giorgi and C. Pernet, Dense
  /// linear algebra over word-size prime fields (2008):
  /// https://arxiv.org/abs/cs/0601133
  ///
  /// Why this is correct: a rounded operation has a relative error
  /// of at most eps, which is 2^-53 when rounding to nearest and
  /// 2^-52 otherwise. Let t = (a * b - c) / n and let v be
  /// h * inverse - s as computed. The 3 main rounding errors (of h,
  /// inverse and v) apply to values of size at most about
  /// |a * b| / n <= n, hence v = t + 1/2 + e where |e| is at most
  /// 3 * n * eps plus a negligible term. This is < 0.4 since
  /// n < 2^50 when rounding to nearest and n < 2^49 otherwise.
  /// q = floor(v) then satisfies |t - q| < 0.9, hence the result
  /// r = a * b - c - q * n has |r| < 0.9 * n and can be used as
  /// a or b again.
  ///
  /// r is computed exactly: h + l = a * b holds in all rounding
  /// modes and |l| < 2^48. Hence h - q * n = r + c - l and l - c
  /// are integers of size < 2^53, which doubles represent exactly,
  /// and so is their sum r.
  ///
  AVX2_HELPER __m256d mulSub(__m256d a, __m256d b, __m256d c, __m256d s) const
  {
    // h + l = a * b exactly. The compiler must not see that
    // h = a * b, or it could use that to rewrite l.
    __m256d h = opaque_x86_avx2(_mm256_mul_pd(a, b));
    __m256d l = _mm256_fmsub_pd(a, b, h);
    __m256d q = _mm256_floor_pd(_mm256_fmsub_pd(h, inverse, s));
    // (h - q * n) + (l - c)
    __m256d d = _mm256_fnmadd_pd(q, n, h);
    return _mm256_add_pd(d, _mm256_sub_pd(l, c));
  }

  /// Lanes with a = b (mod n), for |a - b| <= 2 * n. If a - b is
  /// k * n then diff * inverse is very close to k, hence q = k and
  /// r = 0. Otherwise diff - q * n != 0 for every integer q.
  /// This reduction is the normalize algorithm of van der Hoeven
  /// and Lecerf (2026), see mulSub().
  ///
  AVX2_HELPER uint64_t congruentMask(__m256d a, __m256d b) const
  {
    __m256d diff = _mm256_sub_pd(a, b);
    __m256d q = _mm256_round_pd(_mm256_mul_pd(diff, inverse),
                                _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
    __m256d r = _mm256_fnmadd_pd(q, n, diff);
    return _mm256_movemask_pd(_mm256_cmp_pd(r, _mm256_setzero_pd(), _CMP_EQ_OQ));
  }
};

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
  __m256d zero = _mm256_setzero_pd();
  __m256d one = _mm256_set1_pd(1);
  __m256d minusOne = _mm256_set1_pd(-1);
  __m256d shiftZero = _mm256_set1_pd(-0.5);
  __m256d signBit = _mm256_castsi256_pd(_mm256_set1_epi64x((long long) (1ull << 63)));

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
      __m256d square = m[v].mulSub(x[v], x[v], zero, shiftZero);
      // Multiply by 2 if the bit of d is set. As |square| < n,
      // 2 * square - copysign(n, square) is in [-n, n].
      __m256d signedN = _mm256_or_pd(m[v].n, _mm256_and_pd(square, signBit));
      __m256d diff = _mm256_sub_pd(square, signedN);
      x[v] = _mm256_add_pd(square, _mm256_and_pd(diff, bitMask_x86_avx2(d[v], bit)));
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    __m256i s = _mm256_load_si256((const __m256i*) &c.s[v * 4]);
    uint64_t pass = m[v].congruentMask(x[v], one) |
                    m[v].congruentMask(x[v], minusOne);

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      x[v] = m[v].mulSub(x[v], x[v], zero, shiftZero);
      pass |= lessMask_x86_avx2(r, s) & m[v].congruentMask(x[v], minusOne);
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
  __m256d shiftTwo[VECS];
  __m256d shiftP[VECS];
  __m256d v0[VECS];
  __m256d v1[VECS];

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 4]);
    d[v] = _mm256_load_si256((const __m256i*) &c.d[v * 4]);
    two[v] = loadDouble_x86_avx2(&c.a[v * 4]);
    P[v] = loadDouble_x86_avx2(&c.b[v * 4]);
    shiftTwo[v] = m[v].shift(two[v]);
    shiftP[v] = m[v].shift(P[v]);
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
      __m256d mixed = m[v].mulSub(v0[v], v1[v], P[v], shiftP[v]);
      __m256d square = m[v].mulSub(x, x, two[v], shiftTwo[v]);
      v0[v] = _mm256_blendv_pd(square, mixed, isOne);
      v1[v] = _mm256_blendv_pd(mixed, square, isOne);
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    __m256d zero = _mm256_setzero_pd();
    __m256i s = _mm256_load_si256((const __m256i*) &c.s[v * 4]);
    __m256d minusTwo = _mm256_sub_pd(zero, two[v]);
    __m256d minusP = _mm256_sub_pd(zero, P[v]);
    uint64_t pass = (m[v].congruentMask(v0[v], two[v]) &
                     m[v].congruentMask(v1[v], P[v])) |
                    (m[v].congruentMask(v0[v], minusTwo) &
                     m[v].congruentMask(v1[v], minusP));

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      pass |= lessMask_x86_avx2(r, s) & m[v].congruentMask(v0[v], zero);
      v0[v] = m[v].mulSub(v0[v], v0[v], two[v], shiftTwo[v]);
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
    case 4: return strongTests_x86_avx2<4>(c, isBase2);
    case 5: return strongTests_x86_avx2<5>(c, isBase2);
    case 6: return strongTests_x86_avx2<6>(c, isBase2);
    case 7: return strongTests_x86_avx2<7>(c, isBase2);
    default: return strongTests_x86_avx2<8>(c, isBase2);
  }
}

} // namespace

#if defined(_MSC_VER) && \
   !defined(__clang__)
  #pragma float_control(pop)
#endif

#undef AVX2_HELPER

#endif
