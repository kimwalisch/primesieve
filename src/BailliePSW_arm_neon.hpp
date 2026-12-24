///
/// @file   BailliePSW_arm_neon.hpp
/// @brief  ARM NEON versions of the strong probable prime tests of
///         BailliePSW.cpp for numbers < 2^50. This is a port of
///         BailliePSW_x86_avx2.hpp: the residues are integers in
///         [-n, n] stored as doubles and FMA computes their
///         products exactly, see the comments there for why this is
///         correct. This requires the operations which round to be
///         executed as written, hence they use inline assembly.
///
///         Each vector holds 2 candidates and 8 vectors are
///         interleaved, see P. Fortin, A. Fleury, F. Lemaire and
///         M. Monagan, High performance SIMD modular arithmetic for
///         polynomial evaluation (2021):
///         https://arxiv.org/abs/2004.11571
///         The loops over the vectors are unrolled by hand, which
///         keeps the residues in registers. J. van der Hoeven and
///         G. Lecerf, Implementing number theoretic transforms
///         (2026), use floating-point modular arithmetic with NEON:
///         https://hal.science/hal-04841449
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef BAILLIEPSW_ARM_NEON_HPP
#define BAILLIEPSW_ARM_NEON_HPP

#include "BailliePSW.hpp"

#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>

#include <arm_neon.h>
#include <stdint.h>
#include <cfenv>

// MSVC's /fp:fast must not reorder floating-point operations
#if defined(_MSC_VER) && \
   !defined(__clang__)
  #pragma float_control(precise, on, push)
#endif

namespace {

// Compiler options like -ffast-math allow to reorder and
// simplify floating-point operations, -mlow-precision-div even
// to replace a division by an estimate. Hence with GCC and Clang
// the next 4 functions use inline assembly, which is emitted as
// written and whose result the compiler knows nothing about. For
// such pitfalls see D. Monniaux, The pitfalls of verifying
// floating-point computations (2008):
// https://arxiv.org/abs/cs/0701192
// MSVC has no inline assembly on ARM64, it relies on the
// float_control pragma above.

/// a / b
ALWAYS_INLINE float64x2_t fdiv_arm_neon(float64x2_t a, float64x2_t b)
{
#if defined(__GNUC__) || \
    defined(__clang__)
  float64x2_t x;
  __asm__("fdiv %0.2d, %1.2d, %2.2d" : "=w"(x) : "w"(a), "w"(b));
  return x;
#else
  return vdivq_f64(a, b);
#endif
}

/// a * b
ALWAYS_INLINE float64x2_t fmul_arm_neon(float64x2_t a, float64x2_t b)
{
#if defined(__GNUC__) || \
    defined(__clang__)
  float64x2_t x;
  __asm__("fmul %0.2d, %1.2d, %2.2d" : "=w"(x) : "w"(a), "w"(b));
  return x;
#else
  return vmulq_f64(a, b);
#endif
}

/// x + a * b, rounded once
ALWAYS_INLINE float64x2_t fmla_arm_neon(float64x2_t x, float64x2_t a, float64x2_t b)
{
#if defined(__GNUC__) || \
    defined(__clang__)
  __asm__("fmla %0.2d, %1.2d, %2.2d" : "+w"(x) : "w"(a), "w"(b));
  return x;
#else
  return vfmaq_f64(x, a, b);
#endif
}

/// x - a * b, rounded once
ALWAYS_INLINE float64x2_t fmls_arm_neon(float64x2_t x, float64x2_t a, float64x2_t b)
{
#if defined(__GNUC__) || \
    defined(__clang__)
  __asm__("fmls %0.2d, %1.2d, %2.2d" : "+w"(x) : "w"(a), "w"(b));
  return x;
#else
  return vfmsq_f64(x, a, b);
#endif
}

/// Bit i is set if lane i of mask is all ones
ALWAYS_INLINE uint64_t laneMask_arm_neon(uint64x2_t mask)
{
  return (vgetq_lane_u64(mask, 0) & 1) |
         (vgetq_lane_u64(mask, 1) & 2);
}

/// Bit i is set if lane i of mask[0..7] is all ones
ALWAYS_INLINE uint64_t bitMask_arm_neon(const uint64x2_t* mask)
{
  return laneMask_arm_neon(mask[0]) |
         laneMask_arm_neon(mask[1]) << 2 |
         laneMask_arm_neon(mask[2]) << 4 |
         laneMask_arm_neon(mask[3]) << 6 |
         laneMask_arm_neon(mask[4]) << 8 |
         laneMask_arm_neon(mask[5]) << 10 |
         laneMask_arm_neon(mask[6]) << 12 |
         laneMask_arm_neon(mask[7]) << 14;
}

/// Arithmetic modulo 2 odd n < 2^50 on integers stored as doubles.
/// Residues are in [-n, n], hence they may be negative.
///
struct ModDouble_arm_neon
{
  float64x2_t n;
  /// 1/n, rounded according to the current rounding mode
  float64x2_t inverse;

  ALWAYS_INLINE void init(const uint64_t* mod)
  {
    n = vcvtq_f64_u64(vld1q_u64(mod));
    inverse = fdiv_arm_neon(vdupq_n_f64(1), n);
  }

  /// The argument t of mulSub(a, b, c, t), this is 1/2 - c / n
  ALWAYS_INLINE float64x2_t shift(float64x2_t c) const
  {
    return fmls_arm_neon(vdupq_n_f64(0.5), c, inverse);
  }

  /// (a * b - c) mod n for |a * b| <= n^2 (or <= 2^31 * n) and
  /// 0 <= c < n, the result is in (-n, n). t must be shift(c). This
  /// is the method of ModDouble_x86_avx2::mulSub() with
  /// q = floor(a * b / n + t). With l = h - a * b, computed exactly
  /// by FMA, the result is h - q * n - c - l, all of whose terms
  /// are exact.
  ///
  ALWAYS_INLINE float64x2_t mulSub(float64x2_t a, float64x2_t b, float64x2_t c, float64x2_t t) const
  {
    float64x2_t h = fmul_arm_neon(a, b);
    float64x2_t l = fmls_arm_neon(h, a, b);
    float64x2_t q = vrndmq_f64(fmla_arm_neon(t, h, inverse));
    float64x2_t d = fmls_arm_neon(h, q, n);
    // Exact in any order, as all partial sums are integers < 2^53
    return vsubq_f64(vsubq_f64(d, c), l);
  }

  /// (a * b) mod n, shift(0) = 1/2
  ALWAYS_INLINE float64x2_t mul(float64x2_t a, float64x2_t b) const
  {
    return mulSub(a, b, vdupq_n_f64(0), vdupq_n_f64(0.5));
  }

  /// Lanes with a = b (mod n), for |a - b| <= 2 * n,
  /// see ModDouble_x86_avx2::congruentMask()
  ALWAYS_INLINE uint64x2_t congruent(float64x2_t a, float64x2_t b) const
  {
    float64x2_t diff = vsubq_f64(a, b);
    float64x2_t q = vrndnq_f64(vmulq_f64(diff, inverse));
    float64x2_t r = vfmsq_f64(diff, q, n);
    return vceqzq_f64(r);
  }
};

/// 2^((d >> j) & 31), shift = 52 - j must be >= 0
ALWAYS_INLINE float64x2_t power2_arm_neon(uint64x2_t d, int64x2_t shift)
{
  // Move the 5 bits of d into the exponent of a double
  uint64x2_t bits = vandq_u64(vshlq_u64(d, shift), vdupq_n_u64(31ull << 52));
  return vreinterpretq_f64_u64(vaddq_u64(bits, vdupq_n_u64(1023ull << 52)));
}

/// Step r of the second part of the base-2 test, x = 2^(d*2^(r-1))
ALWAYS_INLINE void strongStep_arm_neon(const ModDouble_arm_neon& m,
                                       uint64x2_t s,
                                       uint64x2_t r,
                                       float64x2_t& x,
                                       uint64x2_t& pass)
{
  x = m.mul(x, x);
  uint64x2_t isMinusOne = m.congruent(x, vdupq_n_f64(-1));
  pass = vorrq_u64(pass, vandq_u64(vcgtq_u64(s, r), isMinusOne));
}

/// Step of the Montgomery ladder for the next bit of d, e is
/// d ^ (d >> 1). Before the step (square, mixed) holds V_k + b and
/// V_k + 1 - b where b is the previous bit of d. The new values are
/// V_2k + 2b' (a square) and V_2k + 1 (a product) where b' is the
/// next bit. Hence only the number to square has to be selected,
/// which depends on whether the bit changes. This is the conditional
/// swap with the XOR of consecutive bits of the ladder in RFC 7748:
/// https://datatracker.ietf.org/doc/html/rfc7748#section-5
///
ALWAYS_INLINE void lucasStep_arm_neon(const ModDouble_arm_neon& m,
                                      uint64x2_t e,
                                      uint64x2_t bit,
                                      float64x2_t P,
                                      float64x2_t shiftP,
                                      float64x2_t two,
                                      float64x2_t shiftTwo,
                                      float64x2_t& square,
                                      float64x2_t& mixed)
{
  float64x2_t x = vbslq_f64(vtstq_u64(e, bit), mixed, square);
  mixed = m.mulSub(square, mixed, P, shiftP);
  square = m.mulSub(x, x, two, shiftTwo);
}

/// Step r of the second part of the Lucas test, v = V_(d*2^(r-1))
ALWAYS_INLINE void lucasTailStep_arm_neon(const ModDouble_arm_neon& m,
                                          uint64x2_t s,
                                          uint64x2_t r,
                                          float64x2_t two,
                                          float64x2_t shiftTwo,
                                          float64x2_t& v,
                                          uint64x2_t& pass)
{
  uint64x2_t isZero = m.congruent(v, vdupq_n_f64(0));
  pass = vorrq_u64(pass, vandq_u64(vcgtq_u64(s, r), isZero));
  v = m.mulSub(v, v, two, shiftTwo);
}

bool isRoundingToNearest_arm_neon()
{
  return std::fegetround() == FE_TONEAREST;
}

/// Strong probable prime test to base 2 of 16 candidates
uint64_t strongTest_arm_neon(const primesieve::SimdCandidates& c)
{
  ModDouble_arm_neon m[8];
  uint64x2_t d[8];
  uint64x2_t s[8];
  uint64x2_t pass[8];
  float64x2_t x[8];
  float64x2_t one = vdupq_n_f64(1);
  float64x2_t minusOne = vdupq_n_f64(-1);

  for (int i = 0; i < 8; i++)
  {
    m[i].init(&c.n[i * 2]);
    d[i] = vld1q_u64(&c.d[i * 2]);
    s[i] = vld1q_u64(&c.s[i * 2]);
    x[i] = one;
  }

  // x = 2^d using 5 bits of d at a time, 2^5-ary method of A.
  // Brauer, On addition chains (1939):
  // https://doi.org/10.1090/S0002-9904-1939-07068-7
  int top = (int) primesieve::ilog2(c.allBits);

  for (int j = top - top % 5; ; j -= 5)
  {
    int64x2_t shift = vdupq_n_s64(52 - j);
    x[0] = m[0].mul(x[0], power2_arm_neon(d[0], shift));
    x[1] = m[1].mul(x[1], power2_arm_neon(d[1], shift));
    x[2] = m[2].mul(x[2], power2_arm_neon(d[2], shift));
    x[3] = m[3].mul(x[3], power2_arm_neon(d[3], shift));
    x[4] = m[4].mul(x[4], power2_arm_neon(d[4], shift));
    x[5] = m[5].mul(x[5], power2_arm_neon(d[5], shift));
    x[6] = m[6].mul(x[6], power2_arm_neon(d[6], shift));
    x[7] = m[7].mul(x[7], power2_arm_neon(d[7], shift));

    if (j == 0)
      break;

    // GCC doesn't know the latency of inline assembly. If this
    // loop were unrolled it would schedule the 5 squarings of each
    // vector back to back, which takes up to 35% longer.
    NO_UNROLL_LOOP
    for (int k = 0; k < 5; k++)
    {
      x[0] = m[0].mul(x[0], x[0]);
      x[1] = m[1].mul(x[1], x[1]);
      x[2] = m[2].mul(x[2], x[2]);
      x[3] = m[3].mul(x[3], x[3]);
      x[4] = m[4].mul(x[4], x[4]);
      x[5] = m[5].mul(x[5], x[5]);
      x[6] = m[6].mul(x[6], x[6]);
      x[7] = m[7].mul(x[7], x[7]);
    }
  }

  for (int i = 0; i < 8; i++)
    pass[i] = vorrq_u64(m[i].congruent(x[i], one), m[i].congruent(x[i], minusOne));

  for (uint64_t r = 1; r < c.maxS; r++)
  {
    uint64x2_t rr = vdupq_n_u64(r);
    strongStep_arm_neon(m[0], s[0], rr, x[0], pass[0]);
    strongStep_arm_neon(m[1], s[1], rr, x[1], pass[1]);
    strongStep_arm_neon(m[2], s[2], rr, x[2], pass[2]);
    strongStep_arm_neon(m[3], s[3], rr, x[3], pass[3]);
    strongStep_arm_neon(m[4], s[4], rr, x[4], pass[4]);
    strongStep_arm_neon(m[5], s[5], rr, x[5], pass[5]);
    strongStep_arm_neon(m[6], s[6], rr, x[6], pass[6]);
    strongStep_arm_neon(m[7], s[7], rr, x[7], pass[7]);
  }

  return bitMask_arm_neon(pass);
}

/// Strong Lucas probable prime test of 16 candidates
uint64_t strongLucasTest_arm_neon(const primesieve::SimdCandidates& c)
{
  ModDouble_arm_neon m[8];
  uint64x2_t e[8];
  uint64x2_t s[8];
  uint64x2_t pass[8];
  float64x2_t P[8];
  float64x2_t shiftP[8];
  float64x2_t shiftTwo[8];
  float64x2_t square[8];
  float64x2_t mixed[8];
  // c.a is 2 as initCandidates() uses radixBits = 0
  float64x2_t two = vdupq_n_f64(2);

  for (int i = 0; i < 8; i++)
  {
    m[i].init(&c.n[i * 2]);
    uint64x2_t d = vld1q_u64(&c.d[i * 2]);
    e[i] = veorq_u64(d, vshrq_n_u64(d, 1));
    s[i] = vld1q_u64(&c.s[i * 2]);
    P[i] = vcvtq_f64_u64(vld1q_u64(&c.b[i * 2]));
    shiftP[i] = m[i].shift(P[i]);
    shiftTwo[i] = m[i].shift(two);
    // (V_0, V_1) and b = 0
    square[i] = two;
    mixed[i] = P[i];
  }

  // Montgomery ladder, see lucasStep_arm_neon()
  for (int j = (int) primesieve::ilog2(c.allBits); j >= 0; j--)
  {
    uint64x2_t bit = vdupq_n_u64(1ull << j);
    lucasStep_arm_neon(m[0], e[0], bit, P[0], shiftP[0], two, shiftTwo[0], square[0], mixed[0]);
    lucasStep_arm_neon(m[1], e[1], bit, P[1], shiftP[1], two, shiftTwo[1], square[1], mixed[1]);
    lucasStep_arm_neon(m[2], e[2], bit, P[2], shiftP[2], two, shiftTwo[2], square[2], mixed[2]);
    lucasStep_arm_neon(m[3], e[3], bit, P[3], shiftP[3], two, shiftTwo[3], square[3], mixed[3]);
    lucasStep_arm_neon(m[4], e[4], bit, P[4], shiftP[4], two, shiftTwo[4], square[4], mixed[4]);
    lucasStep_arm_neon(m[5], e[5], bit, P[5], shiftP[5], two, shiftTwo[5], square[5], mixed[5]);
    lucasStep_arm_neon(m[6], e[6], bit, P[6], shiftP[6], two, shiftTwo[6], square[6], mixed[6]);
    lucasStep_arm_neon(m[7], e[7], bit, P[7], shiftP[7], two, shiftTwo[7], square[7], mixed[7]);
  }

  // As d is odd, (mixed, square) = (V_d, V_d+1)
  float64x2_t minusTwo = vdupq_n_f64(-2);

  for (int i = 0; i < 8; i++)
  {
    float64x2_t minusP = vnegq_f64(P[i]);
    pass[i] = vorrq_u64(vandq_u64(m[i].congruent(mixed[i], two),
                                  m[i].congruent(square[i], P[i])),
                        vandq_u64(m[i].congruent(mixed[i], minusTwo),
                                  m[i].congruent(square[i], minusP)));
  }

  for (uint64_t r = 1; r < c.maxS; r++)
  {
    uint64x2_t rr = vdupq_n_u64(r);
    lucasTailStep_arm_neon(m[0], s[0], rr, two, shiftTwo[0], mixed[0], pass[0]);
    lucasTailStep_arm_neon(m[1], s[1], rr, two, shiftTwo[1], mixed[1], pass[1]);
    lucasTailStep_arm_neon(m[2], s[2], rr, two, shiftTwo[2], mixed[2], pass[2]);
    lucasTailStep_arm_neon(m[3], s[3], rr, two, shiftTwo[3], mixed[3], pass[3]);
    lucasTailStep_arm_neon(m[4], s[4], rr, two, shiftTwo[4], mixed[4], pass[4]);
    lucasTailStep_arm_neon(m[5], s[5], rr, two, shiftTwo[5], mixed[5], pass[5]);
    lucasTailStep_arm_neon(m[6], s[6], rr, two, shiftTwo[6], mixed[6], pass[6]);
    lucasTailStep_arm_neon(m[7], s[7], rr, two, shiftTwo[7], mixed[7], pass[7]);
  }

  return bitMask_arm_neon(pass);
}

} // namespace

#if defined(_MSC_VER) && \
   !defined(__clang__)
  #pragma float_control(pop)
#endif

#endif
