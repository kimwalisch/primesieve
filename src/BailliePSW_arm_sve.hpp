///
/// @file   BailliePSW_arm_sve.hpp
/// @brief  ARM SVE version of the strong probable prime tests of
///         BailliePSW.cpp for all n < 2^64, using 64-bit
///         Montgomery arithmetic. 12 candidates are tested using
///         SVE and 6 using scalar code in the same loop. SVE and
///         scalar multiplications use different pipelines, e.g.
///         Neoverse V3 has 1 for 64-bit SVE multiplications and 2
///         for scalar ones.
///
///         Interleaving independent computations hides the latency
///         of the multiplications, see P. Fortin, A. Fleury,
///         F. Lemaire and M. Monagan, High performance SIMD modular
///         arithmetic for polynomial evaluation (2021):
///         https://arxiv.org/abs/2004.11571
///
///         If n < 2^61 the residues are signed integers in
///         (-2n, 2n) and no correction is needed after a
///         multiplication (lazy reduction), see D. Harvey, Faster
///         arithmetic for number-theoretic transforms:
///         https://arxiv.org/abs/1205.2926
///         and C. D. Walter, Montgomery exponentiation needs no
///         final subtractions (1999):
///         https://doi.org/10.1049/el:19991230
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef BAILLIEPSW_ARM_SVE_HPP
#define BAILLIEPSW_ARM_SVE_HPP

#include "BailliePSW.hpp"
#include "Montgomery.hpp"

#include <primesieve/cpu_arch_macros.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>

#include <arm_sve.h>
#include <stdint.h>

#define SVE_HELPER PRIMESIEVE_TARGET_HELPER("+sve")

namespace {

/// Lanes [0, SVE_LANES) are tested using SVE, the other
/// lanes [SVE_LANES, SVE_TEST_LANES) using scalar code
constexpr int SVE_LANES = 12;
constexpr int SVE_TEST_LANES = 18;

/// High 64 bits of the signed product a * b
ALWAYS_INLINE int64_t mulhiSigned_arm_sve(int64_t a, int64_t b)
{
#if defined(__SIZEOF_INT128__)
  return (int64_t) (((__int128_t) a * b) >> 64);
#else
  return __mulh(a, b);
#endif
}

/// Montgomery multiplication of a scalar lane. If LAZY, a and b are
/// signed with |a|, |b| < 2n and n < 2^61, the result is in (-n, n).
/// This is the signed reduction of G. Seiler (2018):
/// https://eprint.iacr.org/2018/039
///
template <bool LAZY>
ALWAYS_INLINE uint64_t mulMod_arm_sve(const Montgomery& m, uint64_t a, uint64_t b)
{
  if (!LAZY)
    return m.mul(a, b);

  int64_t high = mulhiSigned_arm_sve((int64_t) a, (int64_t) b);
  uint64_t q = a * b * m.inverse;
  return (uint64_t) (high - mulhiSigned_arm_sve((int64_t) q, (int64_t) m.n));
}

/// Residue in [0, n) of a signed x with |x| < 2n, for n < 2^61
ALWAYS_INLINE uint64_t canonical_arm_sve(uint64_t x, uint64_t n)
{
  x += 2 * n;
  if (x >= 2 * n)
    x -= 2 * n;
  if (x >= n)
    x -= n;
  return x;
}

/// Step of the base-2 test of a scalar lane, see strongStep()
template <bool LAZY>
ALWAYS_INLINE void strongStep_arm_sve(const Montgomery& m,
                                      uint64_t bit,
                                      uint64_t& x)
{
  uint64_t square = mulMod_arm_sve<LAZY>(m, x, x);

  if (LAZY)
    x = square << bit;
  else
  {
    uint64_t twice = m.add(square, square);
    x = bit ? twice : square;
  }
}

/// Step of the Montgomery ladder of a scalar lane, see lucasStep()
template <bool LAZY>
ALWAYS_INLINE void lucasStep_arm_sve(const Montgomery& m,
                                     bool bit,
                                     uint64_t P,
                                     uint64_t two,
                                     uint64_t& v0,
                                     uint64_t& v1)
{
  uint64_t x = bit ? v1 : v0;
  uint64_t mixed = mulMod_arm_sve<LAZY>(m, v0, v1);
  uint64_t square = mulMod_arm_sve<LAZY>(m, x, x);
  mixed = LAZY ? mixed - P : m.sub(mixed, P);
  square = LAZY ? square - two : m.sub(square, two);
  v0 = bit ? mixed : square;
  v1 = bit ? square : mixed;
}

/// SVE version of mulMod_arm_sve()
template <bool LAZY>
SVE_HELPER svuint64_t mulMod_arm_sve(svuint64_t a,
                                     svuint64_t b,
                                     svuint64_t n,
                                     svuint64_t inverse)
{
  svbool_t pg = svptrue_b64();
  svuint64_t q = svmul_u64_x(pg, svmul_u64_x(pg, a, b), inverse);

  if (LAZY)
  {
    svint64_t high = svmulh_s64_x(pg, svreinterpret_s64_u64(a), svreinterpret_s64_u64(b));
    svint64_t qnHigh = svmulh_s64_x(pg, svreinterpret_s64_u64(q), svreinterpret_s64_u64(n));
    return svreinterpret_u64_s64(svsub_s64_x(pg, high, qnHigh));
  }
  else
  {
    svuint64_t high = svmulh_u64_x(pg, a, b);
    svuint64_t qnHigh = svmulh_u64_x(pg, q, n);
    svuint64_t res = svsub_u64_x(pg, high, qnHigh);
    return svadd_u64_m(svcmplt_u64(pg, high, qnHigh), res, n);
  }
}

/// (a - b) mod n for 0 <= a, b < n, if LAZY a - b
template <bool LAZY>
SVE_HELPER svuint64_t subMod_arm_sve(svuint64_t a, svuint64_t b, svuint64_t n)
{
  svbool_t pg = svptrue_b64();
  svuint64_t diff = svsub_u64_x(pg, a, b);

  if (LAZY)
    return diff;
  else
    return svadd_u64_m(svcmplt_u64(pg, a, b), diff, n);
}

/// Vector k of x for k < VECS, lanes >= SVE_LANES are not read.
/// If VECS > 2 all lanes of the vectors are SVE lanes, and the
/// compiler can use faster unpredicated loads.
template <int VECS>
SVE_HELPER svuint64_t load_arm_sve(const uint64_t* x, uint64_t k)
{
  svbool_t pg = (VECS > 2) ? svptrue_b64() : svwhilelt_b64_u64(k * svcntd(), SVE_LANES);
  return svld1_vnum_u64(pg, x, k);
}

/// Vector k of x, only the SVE lanes are loaded
SVE_HELPER svuint64_t loadLanes_arm_sve(const uint64_t* x, uint64_t k)
{
  return svld1_vnum_u64(svwhilelt_b64_u64(k * svcntd(), SVE_LANES), x, k);
}

/// Store the SVE lanes of vector k
SVE_HELPER void storeLanes_arm_sve(uint64_t* x, uint64_t k, svuint64_t v)
{
  svst1_vnum_u64(svwhilelt_b64_u64(k * svcntd(), SVE_LANES), x, k, v);
}

/// Step of the base-2 test of the SVE lanes of vector k
template <bool LAZY, int VECS>
SVE_HELPER svuint64_t strongStep_arm_sve(const primesieve::SimdCandidates& c,
                                         uint64_t k,
                                         uint64_t bit,
                                         svuint64_t x)
{
  svbool_t pg = svptrue_b64();
  svuint64_t n = load_arm_sve<VECS>(c.n, k);
  x = mulMod_arm_sve<LAZY>(x, x, n, load_arm_sve<VECS>(c.inverse, k));
  svuint64_t d = load_arm_sve<VECS>(c.d, k);
  svbool_t isSet = svcmpne_n_u64(pg, svand_n_u64_x(pg, d, bit), 0);

  if (LAZY)
    return svadd_u64_m(isSet, x, x);
  else
  {
    // 2x mod n, see Montgomery::add()
    svuint64_t y = svsub_u64_x(pg, n, x);
    svuint64_t twice = svsub_u64_x(pg, x, y);
    twice = svadd_u64_m(svcmplt_u64(pg, x, y), twice, n);
    return svsel_u64(isSet, twice, x);
  }
}

/// Ladder step of the SVE lanes of vector k, see lucasStep()
template <bool LAZY, int VECS>
SVE_HELPER void lucasStep_arm_sve(const primesieve::SimdCandidates& c,
                                  uint64_t k,
                                  uint64_t bit,
                                  svuint64_t& v0,
                                  svuint64_t& v1)
{
  svbool_t pg = svptrue_b64();
  svuint64_t n = load_arm_sve<VECS>(c.n, k);
  svuint64_t inverse = load_arm_sve<VECS>(c.inverse, k);
  svuint64_t d = load_arm_sve<VECS>(c.d, k);
  svbool_t isSet = svcmpne_n_u64(pg, svand_n_u64_x(pg, d, bit), 0);
  svuint64_t x = svsel_u64(isSet, v1, v0);

  // c.a = 2 and c.b = P
  svuint64_t P = load_arm_sve<VECS>(c.b, k);
  svuint64_t two = load_arm_sve<VECS>(c.a, k);
  svuint64_t mixed = subMod_arm_sve<LAZY>(mulMod_arm_sve<LAZY>(v0, v1, n, inverse), P, n);
  svuint64_t square = subMod_arm_sve<LAZY>(mulMod_arm_sve<LAZY>(x, x, n, inverse), two, n);
  v0 = svsel_u64(isSet, mixed, square);
  v1 = svsel_u64(isSet, square, mixed);
}

// GCC 14 and 15 with -fsanitize=address,undefined miscompile
// functions which have both SVE stack slots and local arrays.
// Hence the next 2 functions get the arrays of their callers as
// pointers and must not be inlined into them.

/// x = 2^d mod n of the SVE_TEST_LANES candidates, on input x = 1
/// in Montgomery form. The SVE lanes use VECS vectors, each in its
/// own variable as arrays of SVE vectors don't exist.
///
template <bool LAZY, int VECS>
#if defined(ENABLE_MULTIARCH_ARM_SVE)
  PRIMESIEVE_TARGET_ATTRIBUTE("+sve")
#endif
#if defined(__GNUC__)
  NOINLINE
#endif
void powMod_arm_sve(const primesieve::SimdCandidates& c,
                    const Montgomery* m,
                    uint64_t* x)
{
  svuint64_t x0 = loadLanes_arm_sve(x, 0);
  svuint64_t x1 = loadLanes_arm_sve(x, 1);
  svuint64_t x2 = loadLanes_arm_sve(x, 2);
  svuint64_t x3 = loadLanes_arm_sve(x, 3);
  svuint64_t x4 = loadLanes_arm_sve(x, 4);
  svuint64_t x5 = loadLanes_arm_sve(x, 5);
  // Scalar lanes
  uint64_t y0 = x[12], y1 = x[13], y2 = x[14];
  uint64_t y3 = x[15], y4 = x[16], y5 = x[17];

  // x = 2^d, leading 0 bits of a shorter d keep x = 1
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    uint64_t bit = 1ull << j;

    x0 = strongStep_arm_sve<LAZY, VECS>(c, 0, bit, x0);
    if (VECS > 1)
      x1 = strongStep_arm_sve<LAZY, VECS>(c, 1, bit, x1);
    if (VECS > 2)
      x2 = strongStep_arm_sve<LAZY, VECS>(c, 2, bit, x2);
    if (VECS > 3)
    {
      x3 = strongStep_arm_sve<LAZY, VECS>(c, 3, bit, x3);
      x4 = strongStep_arm_sve<LAZY, VECS>(c, 4, bit, x4);
      x5 = strongStep_arm_sve<LAZY, VECS>(c, 5, bit, x5);
    }

    strongStep_arm_sve<LAZY>(m[12], (c.d[12] >> j) & 1, y0);
    strongStep_arm_sve<LAZY>(m[13], (c.d[13] >> j) & 1, y1);
    strongStep_arm_sve<LAZY>(m[14], (c.d[14] >> j) & 1, y2);
    strongStep_arm_sve<LAZY>(m[15], (c.d[15] >> j) & 1, y3);
    strongStep_arm_sve<LAZY>(m[16], (c.d[16] >> j) & 1, y4);
    strongStep_arm_sve<LAZY>(m[17], (c.d[17] >> j) & 1, y5);
  }

  storeLanes_arm_sve(x, 0, x0);
  storeLanes_arm_sve(x, 1, x1);
  storeLanes_arm_sve(x, 2, x2);
  storeLanes_arm_sve(x, 3, x3);
  storeLanes_arm_sve(x, 4, x4);
  storeLanes_arm_sve(x, 5, x5);
  x[12] = y0, x[13] = y1, x[14] = y2;
  x[15] = y3, x[16] = y4, x[17] = y5;
}

/// Montgomery ladder of the SVE_TEST_LANES candidates, from
/// (v0, v1) = (V_0, V_1) to (V_d, V_d+1), see strongLucasTest()
///
template <bool LAZY, int VECS>
#if defined(ENABLE_MULTIARCH_ARM_SVE)
  PRIMESIEVE_TARGET_ATTRIBUTE("+sve")
#endif
#if defined(__GNUC__)
  NOINLINE
#endif
void lucasLadder_arm_sve(const primesieve::SimdCandidates& c,
                         const Montgomery* m,
                         uint64_t* v0,
                         uint64_t* v1)
{
  // a, s = V_k and b, t = V_k+1
  svuint64_t a0 = loadLanes_arm_sve(v0, 0);
  svuint64_t a1 = loadLanes_arm_sve(v0, 1);
  svuint64_t a2 = loadLanes_arm_sve(v0, 2);
  svuint64_t a3 = loadLanes_arm_sve(v0, 3);
  svuint64_t a4 = loadLanes_arm_sve(v0, 4);
  svuint64_t a5 = loadLanes_arm_sve(v0, 5);
  svuint64_t b0 = loadLanes_arm_sve(v1, 0);
  svuint64_t b1 = loadLanes_arm_sve(v1, 1);
  svuint64_t b2 = loadLanes_arm_sve(v1, 2);
  svuint64_t b3 = loadLanes_arm_sve(v1, 3);
  svuint64_t b4 = loadLanes_arm_sve(v1, 4);
  svuint64_t b5 = loadLanes_arm_sve(v1, 5);
  // Scalar lanes
  uint64_t s0 = v0[12], s1 = v0[13], s2 = v0[14];
  uint64_t s3 = v0[15], s4 = v0[16], s5 = v0[17];
  uint64_t t0 = v1[12], t1 = v1[13], t2 = v1[14];
  uint64_t t3 = v1[15], t4 = v1[16], t5 = v1[17];

  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    uint64_t bit = 1ull << j;

    lucasStep_arm_sve<LAZY, VECS>(c, 0, bit, a0, b0);
    if (VECS > 1)
      lucasStep_arm_sve<LAZY, VECS>(c, 1, bit, a1, b1);
    if (VECS > 2)
      lucasStep_arm_sve<LAZY, VECS>(c, 2, bit, a2, b2);
    if (VECS > 3)
    {
      lucasStep_arm_sve<LAZY, VECS>(c, 3, bit, a3, b3);
      lucasStep_arm_sve<LAZY, VECS>(c, 4, bit, a4, b4);
      lucasStep_arm_sve<LAZY, VECS>(c, 5, bit, a5, b5);
    }

    lucasStep_arm_sve<LAZY>(m[12], c.d[12] & bit, c.b[12], c.a[12], s0, t0);
    lucasStep_arm_sve<LAZY>(m[13], c.d[13] & bit, c.b[13], c.a[13], s1, t1);
    lucasStep_arm_sve<LAZY>(m[14], c.d[14] & bit, c.b[14], c.a[14], s2, t2);
    lucasStep_arm_sve<LAZY>(m[15], c.d[15] & bit, c.b[15], c.a[15], s3, t3);
    lucasStep_arm_sve<LAZY>(m[16], c.d[16] & bit, c.b[16], c.a[16], s4, t4);
    lucasStep_arm_sve<LAZY>(m[17], c.d[17] & bit, c.b[17], c.a[17], s5, t5);
  }

  storeLanes_arm_sve(v0, 0, a0);
  storeLanes_arm_sve(v0, 1, a1);
  storeLanes_arm_sve(v0, 2, a2);
  storeLanes_arm_sve(v0, 3, a3);
  storeLanes_arm_sve(v0, 4, a4);
  storeLanes_arm_sve(v0, 5, a5);
  storeLanes_arm_sve(v1, 0, b0);
  storeLanes_arm_sve(v1, 1, b1);
  storeLanes_arm_sve(v1, 2, b2);
  storeLanes_arm_sve(v1, 3, b3);
  storeLanes_arm_sve(v1, 4, b4);
  storeLanes_arm_sve(v1, 5, b5);
  v0[12] = s0, v0[13] = s1, v0[14] = s2;
  v0[15] = s3, v0[16] = s4, v0[17] = s5;
  v1[12] = t0, v1[13] = t1, v1[14] = t2;
  v1[15] = t3, v1[16] = t4, v1[17] = t5;
}

/// Strong probable prime test to base 2 of SVE_TEST_LANES
/// candidates, c.a = 2^64 mod n
///
template <bool LAZY, int VECS>
uint64_t strongTest_arm_sve(const primesieve::SimdCandidates& c)
{
  Montgomery m[SVE_TEST_LANES];
  uint64_t x[SVE_TEST_LANES];

  for (int i = 0; i < SVE_TEST_LANES; i++)
  {
    m[i].n = c.n[i];
    m[i].inverse = c.inverse[i];
    m[i].one = c.a[i];
    m[i].minusOne = c.n[i] - c.a[i];
    x[i] = c.a[i];
  }

  powMod_arm_sve<LAZY, VECS>(c, m, x);

  uint64_t result = 0;

  for (int i = 0; i < SVE_TEST_LANES; i++)
  {
    uint64_t y = LAZY ? canonical_arm_sve(x[i], m[i].n) : x[i];
    bool pass = y == m[i].one || y == m[i].minusOne;

    for (uint64_t r = 1; r < c.s[i] && !pass; r++)
    {
      y = m[i].mul(y, y);
      pass = y == m[i].minusOne;
    }

    result |= (uint64_t) pass << i;
  }

  return result;
}

/// Strong Lucas probable prime test of SVE_TEST_LANES candidates,
/// c.a = 2 and c.b = P in Montgomery form
///
template <bool LAZY, int VECS>
uint64_t strongLucasTest_arm_sve(const primesieve::SimdCandidates& c)
{
  Montgomery m[SVE_TEST_LANES];
  // V_k and V_k+1 of the Lucas sequence with Q = 1
  uint64_t v0[SVE_TEST_LANES];
  uint64_t v1[SVE_TEST_LANES];

  for (int i = 0; i < SVE_TEST_LANES; i++)
  {
    m[i].n = c.n[i];
    m[i].inverse = c.inverse[i];
    v0[i] = c.a[i];
    v1[i] = c.b[i];
  }

  lucasLadder_arm_sve<LAZY, VECS>(c, m, v0, v1);

  uint64_t result = 0;

  for (int i = 0; i < SVE_TEST_LANES; i++)
  {
    // U_d = 0 or V_d = 0 of the sequence with P = 1
    uint64_t x = LAZY ? canonical_arm_sve(v0[i], m[i].n) : v0[i];
    uint64_t y = LAZY ? canonical_arm_sve(v1[i], m[i].n) : v1[i];
    uint64_t two = c.a[i];
    uint64_t P = c.b[i];
    bool pass = (x == two && y == P) ||
                (x == m[i].sub(0, two) && y == m[i].sub(0, P));

    // V_(d * 2^r) = 0 with 0 < r < s
    for (uint64_t r = 1; r < c.s[i] && !pass; r++)
    {
      pass = x == 0;
      x = m[i].sub(m[i].mul(x, x), two);
    }

    result |= (uint64_t) pass << i;
  }

  return result;
}

template <int VECS>
uint64_t strongTests_arm_sve(const primesieve::SimdCandidates& c,
                             uint64_t maxN,
                             bool isBase2)
{
  // The lazy reduction requires n < 2^61
  if (maxN < (1ull << 61))
    return isBase2 ? strongTest_arm_sve<true, VECS>(c)
                   : strongLucasTest_arm_sve<true, VECS>(c);
  else
    return isBase2 ? strongTest_arm_sve<false, VECS>(c)
                   : strongLucasTest_arm_sve<false, VECS>(c);
}

/// Test the SVE_TEST_LANES candidates of c, returns a bit mask of
/// the candidates which pass the test. maxN is the largest of these
/// candidates. c must have been initialized with R = 2^64.
///
#if defined(ENABLE_MULTIARCH_ARM_SVE)
  PRIMESIEVE_TARGET_ATTRIBUTE("+sve")
#endif
uint64_t strongTests_arm_sve(const primesieve::SimdCandidates& c,
                             uint64_t maxN,
                             bool isBase2)
{
  // Vectors needed for the SVE lanes, 6 with 128-bit SVE
  uint64_t vl = svcntd();

  if (vl == 2)
    return strongTests_arm_sve<6>(c, maxN, isBase2);
  else if (vl == 4)
    return strongTests_arm_sve<3>(c, maxN, isBase2);
  else if (vl < SVE_LANES)
    return strongTests_arm_sve<2>(c, maxN, isBase2);
  else
    return strongTests_arm_sve<1>(c, maxN, isBase2);
}

} // namespace

#undef SVE_HELPER

#endif
