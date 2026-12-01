///
/// @file  EratSmall.hpp
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef ERATSMALL_HPP
#define ERATSMALL_HPP

#include "Wheel.hpp"

#include <primesieve/macros.hpp>
#include <primesieve/Vector.hpp>

#include <cstddef>
#include <stdint.h>

namespace primesieve {

class MemoryPool;
class SievingPrime;

/// EratSmall is an implementation of the segmented sieve
/// of Eratosthenes optimized for small sieving primes that
/// have many multiples per segment.
///
class EratSmall : public Wheel30_t
{
public:
  void init(uint64_t, uint64_t, uint64_t, MemoryPool&);
  NOINLINE void crossOff(Vector<uint64_t>& sieve);
  bool hasSievingPrimes() const { return hasSievingPrimes_; }
private:
  uint64_t maxPrime_ = 0;
  std::size_t l1CacheSize_ = 0;
  bool hasSievingPrimes_ = false;
  MemoryPool* memoryPool_ = nullptr;
  /// New sieving primes, not yet aligned
  SievingPrime* newBucket_ = nullptr;
  /// Aligned sieving primes, one bucket
  /// list per residue class (prime % 30).
  Array<SievingPrime*, 8> alignedBuckets_ = { };
  void storeSievingPrime(uint64_t, uint64_t, uint64_t);
  void alignNewPrimes(uint8_t*, std::size_t);
};

} // namespace

#endif
