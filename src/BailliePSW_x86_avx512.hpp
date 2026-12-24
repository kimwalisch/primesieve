///
/// @file   BailliePSW_x86_avx512.hpp
/// @brief  AVX512 IFMA versions of the strong probable prime tests
///         of BailliePSW.cpp. Each vector holds 8 candidates and up
///         to 4 vectors are interleaved. Numbers < 2^52 use a single
///         52-bit limb, larger numbers use two 52-bit limbs.
///
///         Below 2^50, and even more below 2^48, the single limb
///         ladders skip corrections and use residues >= n, see
///         D. Harvey, Faster arithmetic for number-theoretic
///         transforms (2012): https://arxiv.org/abs/1205.2926
///
///         For arithmetic using IFMA see S. Gueron and V. Krasnov,
///         Accelerating big integer arithmetic using Intel IFMA
///         extensions (2016):
///         https://doi.org/10.1109/ARITH.2016.22
///         For a different modulus in each lane see B. Buhrow,
///         B. Gilbert and C. Haider, Parallel modular
///         multiplication using 512-bit advanced vector
///         instructions (2021):
///         https://doi.org/10.1007/s13389-021-00256-9
///         For interleaving independent computations see P. Fortin
///         et al. (2021): https://arxiv.org/abs/2004.11571
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef BAILLIEPSW_X86_AVX512_HPP
#define BAILLIEPSW_X86_AVX512_HPP

#include "BailliePSW.hpp"

#include <primesieve/cpu_arch_macros.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>

#include <immintrin.h>
#include <stdint.h>

#define AVX512_HELPER PRIMESIEVE_TARGET_HELPER("avx512f,avx512ifma")

namespace {

AVX512_HELPER __m512i set1_x86_avx512(uint64_t x)
{
  return _mm512_set1_epi64((long long) x);
}

/// 1/n mod 2^52 for 8 odd n, using Newton iterations,
/// see J. Hurchalla: https://arxiv.org/abs/2204.04342
///
AVX512_HELPER __m512i inverse52_x86_avx512(__m512i n)
{
  __m512i zero = _mm512_setzero_si512();
  __m512i two = set1_x86_avx512(2);
  __m512i x = n;

  for (int i = 0; i < 5; i++)
  {
    __m512i nx = _mm512_madd52lo_epu64(zero, n, x);
    x = _mm512_madd52lo_epu64(zero, x, _mm512_sub_epi64(two, nx));
  }

  return x;
}

/// Montgomery arithmetic modulo 8 odd n < 2^52 / K^2, R = 2^52.
/// The ladders use values in [0, K * n) with K = 1, 2 or 4. As
/// R is much larger than n, a larger K saves corrections, see
/// C. D. Walter (1999): https://doi.org/10.1049/el:19991230
/// Uses the same reduction as Montgomery::mul() in
/// BailliePSW.cpp.
///
template <int K>
struct Montgomery52_x86_avx512
{
  __m512i n;
  __m512i inverse;

  AVX512_HELPER void init(const uint64_t* mod)
  {
    n = _mm512_load_si512(mod);
    inverse = inverse52_x86_avx512(n);
  }

  /// a * b / R mod n in (-n, n), for a, b in [0, K * n)
  AVX512_HELPER __m512i mulSigned(__m512i a, __m512i b) const
  {
    __m512i zero = _mm512_setzero_si512();
    __m512i low = _mm512_madd52lo_epu64(zero, a, b);
    __m512i high = _mm512_madd52hi_epu64(zero, a, b);
    __m512i m = _mm512_madd52lo_epu64(zero, low, inverse);
    __m512i mnHigh = _mm512_madd52hi_epu64(zero, m, n);
    return _mm512_sub_epi64(high, mnHigh);
  }

  /// a * b / R mod n in [0, n)
  AVX512_HELPER __m512i mul(__m512i a, __m512i b) const
  {
    __m512i res = mulSigned(a, b);
    return _mm512_min_epu64(res, _mm512_add_epi64(res, n));
  }

  /// Multiplication of the ladders, the result is in [0, n)
  /// or, if K = 4, in (0, 2n) which is one instruction less
  AVX512_HELPER __m512i mulLadder(__m512i a, __m512i b) const
  {
    if (K == 4)
      return _mm512_add_epi64(mulSigned(a, b), n);
    else
      return mul(a, b);
  }

  /// a mod n for a in [0, 2n). If a < n then a - n wraps
  /// around and the unsigned minimum is a, see Intel HEXL:
  /// https://arxiv.org/abs/2103.16400
  ///
  AVX512_HELPER __m512i reduce(__m512i a) const
  {
    return _mm512_min_epu64(a, _mm512_sub_epi64(a, n));
  }

  /// a mod n for a in [0, K * n)
  AVX512_HELPER __m512i reduceLadder(__m512i a) const
  {
    if (K == 4)
      a = _mm512_min_epu64(a, _mm512_sub_epi64(a, _mm512_add_epi64(n, n)));

    return reduce(a);
  }

  AVX512_HELPER __m512i sub(__m512i a, __m512i b) const
  {
    __m512i res = _mm512_sub_epi64(a, b);
    return _mm512_min_epu64(res, _mm512_add_epi64(res, n));
  }
};

/// A 104-bit number made of two 52-bit limbs
struct Uint104_x86_avx512
{
  __m512i low;
  __m512i high;

  /// Propagate the carry of the low limb
  AVX512_HELPER static Uint104_x86_avx512 normalize(__m512i low, __m512i high)
  {
    return { _mm512_and_si512(low, set1_x86_avx512((1ull << 52) - 1)),
             _mm512_add_epi64(high, _mm512_srli_epi64(low, 52)) };
  }

  AVX512_HELPER Uint104_x86_avx512 add(const Uint104_x86_avx512& b) const
  {
    return normalize(_mm512_add_epi64(low, b.low), _mm512_add_epi64(high, b.high));
  }

  /// *this - b for b <= *this
  AVX512_HELPER Uint104_x86_avx512 sub(const Uint104_x86_avx512& b) const
  {
    __m512i diff = _mm512_sub_epi64(low, b.low);
    __m512i borrow = _mm512_srai_epi64(diff, 63);

    return { _mm512_and_si512(diff, set1_x86_avx512((1ull << 52) - 1)),
             _mm512_add_epi64(_mm512_sub_epi64(high, b.high), borrow) };
  }

  /// *this - b if *this >= b, else *this
  AVX512_HELPER Uint104_x86_avx512 subIfGreaterEqual(const Uint104_x86_avx512& b) const
  {
    Uint104_x86_avx512 res = sub(b);
    __mmask8 less = _mm512_cmplt_epi64_mask(res.high, _mm512_setzero_si512());
    return res.blend(less, *this);
  }

  /// Use the lanes of b whose bit in mask is set
  AVX512_HELPER Uint104_x86_avx512 blend(__mmask8 mask, const Uint104_x86_avx512& b) const
  {
    return { _mm512_mask_blend_epi64(mask, low, b.low),
             _mm512_mask_blend_epi64(mask, high, b.high) };
  }

  AVX512_HELPER __mmask8 equal(const Uint104_x86_avx512& b) const
  {
    return (__mmask8) (_mm512_cmpeq_epi64_mask(low, b.low) &
                       _mm512_cmpeq_epi64_mask(high, b.high));
  }
};

/// Montgomery arithmetic modulo 8 odd n < 2^64, R = 2^104.
/// The inputs of mul() and sqr() may be in [0, 4n), their
/// results are in [0, 2n). As R is much larger than n there
/// is no final subtraction, see C. D. Walter (1999):
/// https://doi.org/10.1049/el:19991230
///
struct Montgomery104_x86_avx512
{
  Uint104_x86_avx512 n;
  /// -1/n mod 2^52
  __m512i inverse;

  AVX512_HELPER void init(const uint64_t* mod)
  {
    __m512i m = _mm512_load_si512(mod);
    n = Uint104_x86_avx512::normalize(m, _mm512_setzero_si512());
    inverse = _mm512_sub_epi64(_mm512_setzero_si512(), inverse52_x86_avx512(m));
  }

  /// (t0 + t1 * 2^52 + t2 * 2^104) / R mod n
  AVX512_HELPER Uint104_x86_avx512 redc(__m512i t0, __m512i t1, __m512i t2) const
  {
    __m512i zero = _mm512_setzero_si512();
    __m512i one = set1_x86_avx512(1);
    __m512i mask = set1_x86_avx512((1ull << 52) - 1);
    __m512i m = _mm512_madd52lo_epu64(zero, t0, inverse);

    // t0 + low52(m * n.low) = 0 (mod 2^52), there is a carry if t0 != 0
    t1 = _mm512_add_epi64(t1, _mm512_min_epu64(t0, one));
    t1 = _mm512_madd52hi_epu64(t1, m, n.low);
    t1 = _mm512_madd52lo_epu64(t1, m, n.high);
    t2 = _mm512_madd52hi_epu64(t2, m, n.high);

    m = _mm512_madd52lo_epu64(zero, t1, inverse);
    __m512i carry = _mm512_add_epi64(_mm512_srli_epi64(t1, 52),
                    _mm512_min_epu64(_mm512_and_si512(t1, mask), one));
    t2 = _mm512_add_epi64(t2, carry);
    t2 = _mm512_madd52hi_epu64(t2, m, n.low);
    t2 = _mm512_madd52lo_epu64(t2, m, n.high);
    __m512i t3 = _mm512_madd52hi_epu64(zero, m, n.high);

    return Uint104_x86_avx512::normalize(t2, t3);
  }

  AVX512_HELPER Uint104_x86_avx512 mul(const Uint104_x86_avx512& a,
                                       const Uint104_x86_avx512& b) const
  {
    __m512i zero = _mm512_setzero_si512();
    __m512i t0 = _mm512_madd52lo_epu64(zero, a.low, b.low);
    __m512i t1 = _mm512_madd52hi_epu64(zero, a.low, b.low);
    t1 = _mm512_madd52lo_epu64(t1, a.low, b.high);
    t1 = _mm512_madd52lo_epu64(t1, a.high, b.low);
    __m512i t2 = _mm512_madd52lo_epu64(zero, a.high, b.high);
    t2 = _mm512_madd52hi_epu64(t2, a.low, b.high);
    t2 = _mm512_madd52hi_epu64(t2, a.high, b.low);
    return redc(t0, t1, t2);
  }

  /// Montgomery squaring using IFMA, see N. Drucker and
  /// S. Gueron (2018): https://eprint.iacr.org/2018/335
  ///
  AVX512_HELPER Uint104_x86_avx512 sqr(const Uint104_x86_avx512& a) const
  {
    __m512i zero = _mm512_setzero_si512();
    __m512i high2 = _mm512_add_epi64(a.high, a.high);
    __m512i t0 = _mm512_madd52lo_epu64(zero, a.low, a.low);
    __m512i t1 = _mm512_madd52hi_epu64(zero, a.low, a.low);
    t1 = _mm512_madd52lo_epu64(t1, a.low, high2);
    __m512i t2 = _mm512_madd52lo_epu64(zero, a.high, a.high);
    t2 = _mm512_madd52hi_epu64(t2, a.low, high2);
    return redc(t0, t1, t2);
  }

  /// a mod n for a in [0, 4n)
  AVX512_HELPER Uint104_x86_avx512 reduce(const Uint104_x86_avx512& a) const
  {
    return a.subIfGreaterEqual(n.add(n)).subIfGreaterEqual(n);
  }
};

/// Load numbers < 2^64 into two 52-bit limbs
AVX512_HELPER Uint104_x86_avx512 load104_x86_avx512(const uint64_t* x)
{
  return Uint104_x86_avx512::normalize(_mm512_load_si512(x), _mm512_setzero_si512());
}

/// Strong probable prime test to base 2 for n < 2^52 / K^2
template <int VECS, int K>
#if defined(ENABLE_MULTIARCH_AVX512_IFMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx512f,avx512ifma")
#endif
uint64_t strongTest52_x86_avx512(const primesieve::SimdCandidates& c)
{
  Montgomery52_x86_avx512<K> m[VECS];
  __m512i x[VECS];
  __m512i d[VECS];

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 8]);
    d[v] = _mm512_load_si512(&c.d[v * 8]);
    x[v] = _mm512_load_si512(&c.a[v * 8]);
  }

  // x = 2^d in Montgomery form, x is in [0, K * n)
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    __m512i bit = set1_x86_avx512(1ull << j);

    for (int v = 0; v < VECS; v++)
    {
      __m512i square = m[v].mulLadder(x[v], x[v]);
      __mmask8 isOne = _mm512_test_epi64_mask(d[v], bit);
      x[v] = _mm512_mask_add_epi64(square, isOne, square, square);

      if (K == 1)
        x[v] = m[v].reduce(x[v]);
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    __m512i one = _mm512_load_si512(&c.a[v * 8]);
    __m512i minusOne = _mm512_sub_epi64(m[v].n, one);
    __m512i s = _mm512_load_si512(&c.s[v * 8]);
    x[v] = m[v].reduceLadder(x[v]);
    uint64_t pass = _mm512_cmpeq_epi64_mask(x[v], one) |
                    _mm512_cmpeq_epi64_mask(x[v], minusOne);

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      x[v] = m[v].mul(x[v], x[v]);
      pass |= _mm512_cmplt_epu64_mask(set1_x86_avx512(r), s) &
              _mm512_cmpeq_epi64_mask(x[v], minusOne);
    }

    result |= pass << (v * 8);
  }

  return result;
}

/// Strong Lucas probable prime test for n < 2^52 / K^2
template <int VECS, int K>
#if defined(ENABLE_MULTIARCH_AVX512_IFMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx512f,avx512ifma")
#endif
uint64_t strongLucasTest52_x86_avx512(const primesieve::SimdCandidates& c)
{
  Montgomery52_x86_avx512<K> m[VECS];
  __m512i d[VECS];
  __m512i two[VECS];
  __m512i P[VECS];
  __m512i v0[VECS];
  __m512i v1[VECS];
  // n - 2 and n - P, or 2n - 2 and 2n - P if K = 4
  __m512i negTwo[VECS];
  __m512i negP[VECS];

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 8]);
    d[v] = _mm512_load_si512(&c.d[v * 8]);
    two[v] = _mm512_load_si512(&c.a[v * 8]);
    P[v] = _mm512_load_si512(&c.b[v * 8]);
    v0[v] = two[v];
    v1[v] = P[v];
    __m512i offset = (K == 4) ? _mm512_add_epi64(m[v].n, m[v].n) : m[v].n;
    negTwo[v] = _mm512_sub_epi64(offset, two[v]);
    negP[v] = _mm512_sub_epi64(offset, P[v]);
  }

  // Montgomery ladder: (v0, v1) = (V_k, V_k+1), k = 0..d.
  // v0 and v1 are in [0, K * n). P. L. Montgomery (1987):
  // https://doi.org/10.1090/S0025-5718-1987-0866113-7
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    __m512i bit = set1_x86_avx512(1ull << j);

    for (int v = 0; v < VECS; v++)
    {
      __mmask8 isOne = _mm512_test_epi64_mask(d[v], bit);
      __m512i x = _mm512_mask_blend_epi64(isOne, v0[v], v1[v]);
      __m512i mixed = _mm512_add_epi64(m[v].mulLadder(v0[v], v1[v]), negP[v]);
      __m512i square = _mm512_add_epi64(m[v].mulLadder(x, x), negTwo[v]);

      if (K == 1)
      {
        mixed = m[v].reduce(mixed);
        square = m[v].reduce(square);
      }

      v0[v] = _mm512_mask_blend_epi64(isOne, square, mixed);
      v1[v] = _mm512_mask_blend_epi64(isOne, mixed, square);
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    __m512i zero = _mm512_setzero_si512();
    __m512i s = _mm512_load_si512(&c.s[v * 8]);
    __m512i minusTwo = m[v].sub(zero, two[v]);
    __m512i minusP = m[v].sub(zero, P[v]);
    v0[v] = m[v].reduceLadder(v0[v]);
    v1[v] = m[v].reduceLadder(v1[v]);
    uint64_t pass = (_mm512_cmpeq_epi64_mask(v0[v], two[v]) &
                     _mm512_cmpeq_epi64_mask(v1[v], P[v])) |
                    (_mm512_cmpeq_epi64_mask(v0[v], minusTwo) &
                     _mm512_cmpeq_epi64_mask(v1[v], minusP));

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      pass |= _mm512_cmplt_epu64_mask(set1_x86_avx512(r), s) &
              _mm512_cmpeq_epi64_mask(v0[v], zero);
      v0[v] = m[v].sub(m[v].mul(v0[v], v0[v]), two[v]);
    }

    result |= pass << (v * 8);
  }

  return result;
}

/// Strong probable prime test to base 2 for n < 2^64
template <int VECS>
#if defined(ENABLE_MULTIARCH_AVX512_IFMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx512f,avx512ifma")
#endif
uint64_t strongTest104_x86_avx512(const primesieve::SimdCandidates& c)
{
  Montgomery104_x86_avx512 m[VECS];
  Uint104_x86_avx512 x[VECS];
  __m512i d[VECS];

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 8]);
    d[v] = _mm512_load_si512(&c.d[v * 8]);
    x[v] = load104_x86_avx512(&c.a[v * 8]);
  }

  // x = 2^d in Montgomery form, x is in [0, 4n)
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    __m512i bit = set1_x86_avx512(1ull << j);

    for (int v = 0; v < VECS; v++)
    {
      Uint104_x86_avx512 sq = m[v].sqr(x[v]);
      __mmask8 isOne = _mm512_test_epi64_mask(d[v], bit);
      x[v] = Uint104_x86_avx512::normalize(
          _mm512_mask_add_epi64(sq.low, isOne, sq.low, sq.low),
          _mm512_mask_add_epi64(sq.high, isOne, sq.high, sq.high));
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    Uint104_x86_avx512 one = load104_x86_avx512(&c.a[v * 8]);
    Uint104_x86_avx512 minusOne = m[v].n.sub(one);
    __m512i s = _mm512_load_si512(&c.s[v * 8]);
    x[v] = m[v].reduce(x[v]);
    uint64_t pass = x[v].equal(one) | x[v].equal(minusOne);

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      x[v] = m[v].sqr(x[v]).subIfGreaterEqual(m[v].n);
      pass |= _mm512_cmplt_epu64_mask(set1_x86_avx512(r), s) &
              x[v].equal(minusOne);
    }

    result |= pass << (v * 8);
  }

  return result;
}

/// Strong Lucas probable prime test for n < 2^64
template <int VECS>
#if defined(ENABLE_MULTIARCH_AVX512_IFMA)
  PRIMESIEVE_TARGET_ATTRIBUTE("avx512f,avx512ifma")
#endif
uint64_t strongLucasTest104_x86_avx512(const primesieve::SimdCandidates& c)
{
  Montgomery104_x86_avx512 m[VECS];
  __m512i d[VECS];
  Uint104_x86_avx512 v0[VECS];
  Uint104_x86_avx512 v1[VECS];
  // 2n - 2 and 2n - P
  Uint104_x86_avx512 negTwo[VECS];
  Uint104_x86_avx512 negP[VECS];

  for (int v = 0; v < VECS; v++)
  {
    m[v].init(&c.n[v * 8]);
    d[v] = _mm512_load_si512(&c.d[v * 8]);
    v0[v] = load104_x86_avx512(&c.a[v * 8]);
    v1[v] = load104_x86_avx512(&c.b[v * 8]);
    Uint104_x86_avx512 n2 = m[v].n.add(m[v].n);
    negTwo[v] = n2.sub(v0[v]);
    negP[v] = n2.sub(v1[v]);
  }

  // Montgomery ladder: (v0, v1) = (V_k, V_k+1), k = 0..d.
  // v0 and v1 are in [0, 4n).
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    __m512i bit = set1_x86_avx512(1ull << j);

    for (int v = 0; v < VECS; v++)
    {
      __mmask8 isOne = _mm512_test_epi64_mask(d[v], bit);
      Uint104_x86_avx512 x = v0[v].blend(isOne, v1[v]);
      Uint104_x86_avx512 mixed = m[v].mul(v0[v], v1[v]).add(negP[v]);
      Uint104_x86_avx512 square = m[v].sqr(x).add(negTwo[v]);
      v0[v] = square.blend(isOne, mixed);
      v1[v] = mixed.blend(isOne, square);
    }
  }

  uint64_t result = 0;

  for (int v = 0; v < VECS; v++)
  {
    Uint104_x86_avx512 two = load104_x86_avx512(&c.a[v * 8]);
    Uint104_x86_avx512 P = load104_x86_avx512(&c.b[v * 8]);
    Uint104_x86_avx512 minusTwo = m[v].reduce(negTwo[v]);
    Uint104_x86_avx512 minusP = m[v].reduce(negP[v]);
    Uint104_x86_avx512 zero = { _mm512_setzero_si512(), _mm512_setzero_si512() };
    Uint104_x86_avx512 u = m[v].reduce(v0[v]);
    Uint104_x86_avx512 w = m[v].reduce(v1[v]);
    __m512i s = _mm512_load_si512(&c.s[v * 8]);
    uint64_t pass = (u.equal(two) & w.equal(P)) |
                    (u.equal(minusTwo) & w.equal(minusP));

    for (uint64_t r = 1; r < c.maxS; r++)
    {
      pass |= _mm512_cmplt_epu64_mask(set1_x86_avx512(r), s) & u.equal(zero);
      u = m[v].reduce(m[v].sqr(u).add(negTwo[v]));
    }

    result |= pass << (v * 8);
  }

  return result;
}

template <int VECS, int K>
uint64_t strongTests52_x86_avx512(const primesieve::SimdCandidates& c, bool isBase2)
{
  if (isBase2)
    return strongTest52_x86_avx512<VECS, K>(c);
  else
    return strongLucasTest52_x86_avx512<VECS, K>(c);
}

template <int VECS>
uint64_t strongTests_x86_avx512(const primesieve::SimdCandidates& c, uint64_t maxN, bool isBase2)
{
  // The 52-bit kernels require n < 2^52 / K^2
  if (maxN < (1ull << 48))
    return strongTests52_x86_avx512<VECS, 4>(c, isBase2);
  if (maxN < (1ull << 50))
    return strongTests52_x86_avx512<VECS, 2>(c, isBase2);
  if (maxN < (1ull << 52))
    return strongTests52_x86_avx512<VECS, 1>(c, isBase2);

  if (isBase2)
    return strongTest104_x86_avx512<VECS>(c);
  else
    return strongLucasTest104_x86_avx512<VECS>(c);
}

/// Test the candidates of the first vecs vectors of c, returns
/// a bit mask of the candidates which pass the test. maxN is the
/// largest of these candidates. c must have been initialized
/// with R = 2^52 if maxN < 2^52, else with R = 2^104.
///
inline uint64_t strongTests_x86_avx512(const primesieve::SimdCandidates& c,
                                       int vecs,
                                       uint64_t maxN,
                                       bool isBase2)
{
  switch (vecs)
  {
    case 1: return strongTests_x86_avx512<1>(c, maxN, isBase2);
    case 2: return strongTests_x86_avx512<2>(c, maxN, isBase2);
    case 3: return strongTests_x86_avx512<3>(c, maxN, isBase2);
    default: return strongTests_x86_avx512<4>(c, maxN, isBase2);
  }
}

} // namespace

#undef AVX512_HELPER

#endif
