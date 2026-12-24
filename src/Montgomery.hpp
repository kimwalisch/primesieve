///
/// @file   Montgomery.hpp
/// @brief  Scalar Montgomery arithmetic of the Baillie-PSW test,
///         used by BailliePSW.cpp and by the scalar lanes of
///         BailliePSW_arm_sve.hpp.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef MONTGOMERY_HPP
#define MONTGOMERY_HPP

#include <primesieve/macros.hpp>

#include <stdint.h>

#if !defined(__SIZEOF_INT128__) && \
     defined(_MSC_VER) && \
    (defined(_M_X64) || \
     defined(_M_ARM64))
  #include <intrin.h>
  #define HAS_UMULH
#endif

namespace {

/// High 64 bits of a * b
ALWAYS_INLINE uint64_t mulhi64(uint64_t a, uint64_t b)
{
#if defined(__SIZEOF_INT128__)
  return (uint64_t) (((__uint128_t) a * b) >> 64);
#elif defined(HAS_UMULH)
  return __umulh(a, b);
#else
  uint64_t aLow = (uint32_t) a;
  uint64_t bLow = (uint32_t) b;
  uint64_t aHigh = a >> 32;
  uint64_t bHigh = b >> 32;
  uint64_t mid1 = aHigh * bLow + ((aLow * bLow) >> 32);
  uint64_t mid2 = aLow * bHigh + (uint32_t) mid1;
  return aHigh * bHigh + (mid1 >> 32) + (mid2 >> 32);
#endif
}

/// Montgomery arithmetic modulo an odd n < 2^64, see
/// P. L. Montgomery, Modular multiplication without trial
/// division (1985):
/// https://doi.org/10.1090/S0025-5718-1985-0777282-X
///
struct Montgomery
{
  uint64_t n;
  uint64_t inverse;
  uint64_t one;
  uint64_t minusOne;

  void init(uint64_t mod)
  {
    n = mod;
    // n * inverse = 1 (mod 2^64), each Newton
    // iteration doubles the number of correct bits.
    // See J. Hurchalla: https://arxiv.org/abs/2204.04342
    inverse = n;
    for (int i = 0; i < 5; i++)
      inverse *= 2 - n * inverse;
    one = (0 - n) % n;
    minusOne = n - one;
  }

  ALWAYS_INLINE uint64_t add(uint64_t a, uint64_t b) const
  {
    return (a >= n - b) ? a - (n - b) : a + b;
  }

  ALWAYS_INLINE uint64_t sub(uint64_t a, uint64_t b) const
  {
    return (a >= b) ? a - b : a - b + n;
  }

  /// The Montgomery reduction subtracts the high half of m * n,
  /// hence there is no carry from the low halves. This is the
  /// reduction of G. Seiler (2018), here with results in [0, n):
  /// https://eprint.iacr.org/2018/039
  ///
  ALWAYS_INLINE uint64_t mul(uint64_t a, uint64_t b) const
  {
#if defined(__SIZEOF_INT128__)
    // A single 128-bit product is faster than
    // computing its two halves separately
    __uint128_t ab = (__uint128_t) a * b;
    uint64_t high = (uint64_t) (ab >> 64);
    uint64_t m = (uint64_t) ab * inverse;
#else
    uint64_t high = mulhi64(a, b);
    uint64_t m = a * b * inverse;
#endif
    uint64_t mnHigh = mulhi64(m, n);
    uint64_t res = high - mnHigh;
    return (high < mnHigh) ? res + n : res;
  }

  /// Montgomery form of 1/x for a small x != 0,
  /// returns 0 if x and n are not coprime.
  uint64_t reciprocal(int64_t x) const
  {
    uint64_t q = (x < 0) ? -x : x;
    uint64_t r = n % q;

    // (one + k * n) / q with k < q such that it is an integer
    for (uint64_t k = 0; k < q; k++)
    {
      uint64_t rem = one % q + k * r;

      if (rem % q == 0)
      {
        uint64_t res = one / q + k * (n / q) + rem / q;
        return (x < 0) ? n - res : res;
      }
    }

    return 0;
  }
};

} // namespace

#endif
