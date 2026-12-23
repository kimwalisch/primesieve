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

/// Unset the bits of the composite numbers in a sieve array whose
/// multiples of primes <= maxSievingPrime have been crossed off.
/// Uses the Baillie-PSW primality test which is exact < 2^64.
/// @low: Lower bound of the sieve array.
/// @maxSievingPrime: Must be >= 17.
///
void removeComposites(Vector<uint64_t>& sieve,
                      uint64_t low,
                      uint64_t maxSievingPrime);

} // namespace

#endif
