///
/// @file   EratSmall.cpp
/// @brief  EratSmall is a segmented sieve of Eratosthenes
///         implementation optimized for small sieving primes with
///         many multiples per segment. It crosses off multiples in
///         chunks that fit in the L1 data cache using a modulo 30
///         wheel. A wheel turn crosses off the 8 multiples
///         prime * (30 * t + { 7, 11, 13, 17, 19, 23, 29, 31 })
///         which span less than prime bytes in the sieve array.
///
///         The sieving primes are aligned, i.e. their next multiple
///         is always the 1st multiple of a wheel turn
///         (wheelIndex % 8 == 0), and stored in one bucket list per
///         residue class (prime % 30). Hence the bit masks and
///         offsets of a wheel turn are compile-time constants and we
///         cross off full wheel turns without a tail loop. The last
///         wheel turn may cross off multiples in the overflow area
///         after the sieve array, which Erat::mergeOverflow() merges
///         into the next segment.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "EratSmall.hpp"
#include "Bucket.hpp"
#include "MemoryPool.hpp"
#include "Mod30Wheel.hpp"

#include <primesieve/macros.hpp>
#include <primesieve/Vector.hpp>

#include <stdint.h>
#include <algorithm>

namespace primesieve {

/// @stop:        Upper bound for sieving
/// @l1CacheSize: CPU L1 cache size
/// @maxPrime:    Sieving primes <= maxPrime
///
void EratSmall::init(uint64_t stop,
                     uint64_t l1CacheSize,
                     uint64_t maxPrime,
                     MemoryPool& memoryPool)
{
  // The multipleIndex of an aligned sieving prime
  // is < prime after crossing off a wheel turn.
  ASSERT(maxPrime <= SievingPrime::MAX_MULTIPLEINDEX + 1);

  stop_ = stop;
  maxPrime_ = maxPrime;
  l1CacheSize_ = (std::size_t) l1CacheSize;
  memoryPool_ = &memoryPool;
}

/// Add a new sieving prime to EratSmall
void EratSmall::storeSievingPrime(uint64_t prime,
                                  uint64_t multipleIndex,
                                  uint64_t wheelIndex)
{
  ASSERT(prime <= maxPrime_);
  uint64_t sievingPrime = prime / 30;
  hasSievingPrimes_ = true;

  if (Bucket::isFull(newBucket_))
    memoryPool_->addBucket(newBucket_);

  newBucket_++->set(sievingPrime, multipleIndex, wheelIndex);
}

/// Align the new sieving primes whose next multiple is
/// located in the current segment and move them to the
/// bucket list of their residue class.
///
void EratSmall::alignNewPrimes(uint8_t* sieve, std::size_t sieveBytes)
{
  MemoryPool& memoryPool = *memoryPool_;
  Bucket* bucket = Bucket::get(newBucket_);
  bucket->setEnd(newBucket_);
  newBucket_ = nullptr;

  while (bucket)
  {
    for (SievingPrime prime : *bucket)
    {
      std::size_t residueClass = prime.getWheelIndex() / 8;
      SievingPrime*& list = alignSievingPrime(sieve, sieveBytes, prime)
        ? alignedBuckets_[residueClass] : newBucket_;

      if (Bucket::isFull(list))
        memoryPool.addBucket(list);

      *list++ = prime;
    }

    Bucket* processed = bucket;
    bucket = bucket->next();
    memoryPool.freeBucket(processed);
  }
}

/// Both EratMedium and EratBig usually run fastest using a
/// sieve size that is slightly smaller than the CPU's L2 cache
/// size. EratSmall however, runs fastest using a smaller sieve
/// size that matches the CPU's L1 cache size.
///
void EratSmall::crossOff(Vector<uint64_t>& sieve)
{
  uint8_t* sieve8 = (uint8_t*) sieve.data();
  std::size_t sieveBytes = sieve.size() * sizeof(uint64_t);

  if (newBucket_)
    alignNewPrimes(sieve8, sieveBytes);

  // The last wheel turn of a sieving prime may cross off
  // multiples in the next chunk (which has already been
  // pre-sieved) or in the overflow area.
  for (std::size_t i = 0; i < sieveBytes; i += l1CacheSize_)
  {
    uint8_t* chunk = &sieve8[i];
    std::size_t chunkSize = std::min(l1CacheSize_, sieveBytes - i);

    for (std::size_t j = 0; j < alignedBuckets_.size(); j++)
    {
      if (alignedBuckets_[j])
      {
        Bucket* bucket = Bucket::get(alignedBuckets_[j]);
        bucket->setEnd(alignedBuckets_[j]);

        for (; bucket; bucket = bucket->next())
        {
          switch (j)
          {
            case 0: crossOffAligned<0>(chunk, chunkSize, *bucket); break;
            case 1: crossOffAligned<1>(chunk, chunkSize, *bucket); break;
            case 2: crossOffAligned<2>(chunk, chunkSize, *bucket); break;
            case 3: crossOffAligned<3>(chunk, chunkSize, *bucket); break;
            case 4: crossOffAligned<4>(chunk, chunkSize, *bucket); break;
            case 5: crossOffAligned<5>(chunk, chunkSize, *bucket); break;
            case 6: crossOffAligned<6>(chunk, chunkSize, *bucket); break;
            case 7: crossOffAligned<7>(chunk, chunkSize, *bucket); break;
            default: UNREACHABLE;
          }
        }
      }
    }
  }
}

} // namespace
