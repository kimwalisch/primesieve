///
/// @file  BailliePSW.hpp
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef BAILLIEPSW_HPP
#define BAILLIEPSW_HPP

#include <primesieve/Vector.hpp>
#include <stdint.h>

namespace primesieve {

/// Candidates tested by the SIMD versions of the Baillie-PSW test,
/// one entry per candidate. Numbers are in the Montgomery form
/// of the SIMD kernel that tests them.
///
struct SimdCandidates
{
  static constexpr int SIZE = 32;

  alignas(64) uint64_t n[SIZE];
  // Base-2 test: n - 1 = d * 2^s, Lucas test: n + 1 = d * 2^s
  alignas(64) uint64_t d[SIZE];
  alignas(64) uint64_t s[SIZE];
  // Base-2 test: a = 1, Lucas test: a = 2 and b = P
  alignas(64) uint64_t a[SIZE];
  alignas(64) uint64_t b[SIZE];
  // SVE: n * inverse = 1 (mod 2^64)
  alignas(64) uint64_t inverse[SIZE];
  // Bitwise OR of all d and maximum of all s
  uint64_t allBits;
  uint64_t maxS;
};

/// Unset the bits of the composite numbers in a sieve array whose
/// multiples of primes <= maxSievingPrime have been crossed off.
/// Uses the Baillie-PSW primality test which is exact < 2^64.
/// Sieving with small primes and then testing the remaining
/// numbers is also used by J. Sorenson, The pseudosquares prime
/// sieve (2006): https://doi.org/10.1007/11792086_15
/// @low: Lower bound of the sieve array.
/// @maxSievingPrime: Must be >= 17.
///
void removeComposites(Vector<uint64_t>& sieve,
                      uint64_t low,
                      uint64_t maxSievingPrime);

} // namespace

#endif
