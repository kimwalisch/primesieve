///
/// @file  EratMedium.hpp
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef ERATMEDIUM_HPP
#define ERATMEDIUM_HPP

#include "Wheel.hpp"

#include <primesieve/macros.hpp>
#include <primesieve/Vector.hpp>

#include <stdint.h>

namespace primesieve {

class Bucket;
class MemoryPool;
class SievingPrime;

/// EratMedium is an implementation of the segmented sieve of
/// Eratosthenes optimized for medium sieving primes
/// that have a few multiples per segment.
///
class EratMedium : public Wheel30_t
{
public:
  void init(uint64_t, uint64_t, uint64_t, MemoryPool&);
  bool hasSievingPrimes() const { return hasSievingPrimes_; }
  NOINLINE void crossOff(Vector<uint64_t>& sieve);
private:
  uint64_t maxPrime_ = 0;
  uint64_t maxAlignedPrime_ = 0;
  bool hasSievingPrimes_ = false;
  MemoryPool* memoryPool_ = nullptr;
  /// Sieving primes > maxAlignedPrime_
  SievingPrime* bucket_ = nullptr;
  /// New sieving primes <= maxAlignedPrime_, not yet aligned
  SievingPrime* newBucket_ = nullptr;
  /// Aligned sieving primes, one bucket
  /// list per residue class (prime % 30).
  Array<SievingPrime*, 8> alignedBuckets_ = { };
  void storeSievingPrime(uint64_t, uint64_t, uint64_t);
  void alignNewPrimes(uint8_t*, std::size_t);
  static NOINLINE void crossOff(uint8_t*, std::size_t, Bucket&);
};

} // namespace

#endif
