///
/// @file   EratMedium.cpp
/// @brief  EratMedium is a segmented sieve of Eratosthenes
///         implementation optimized for medium sieving primes. It
///         uses a modulo 30 wheel, a wheel turn crosses off the 8
///         multiples prime * (30 * t + { 7, 11, 13, 17, 19, 23, 29, 31 })
///         which span less than prime bytes in the sieve array.
///
///         Sieving primes <= maxAlignedPrime are aligned, i.e. their
///         next multiple is always the 1st multiple of a wheel turn
///         (wheelIndex % 8 == 0), and stored in one bucket list per
///         residue class (prime % 30). Hence the bit masks and
///         offsets of a wheel turn are compile-time constants and we
///         cross off full wheel turns without a tail loop. The last
///         wheel turn may cross off multiples in the overflow area
///         after the sieve array, which Erat::mergeOverflow() merges
///         into the next segment. Larger sieving primes are not
///         aligned, they use one bounds check per 8 multiples and an
///         unrolled tail that checks each remaining multiple.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "EratMedium.hpp"
#include "Bucket.hpp"
#include "MemoryPool.hpp"
#include "Mod30Wheel.hpp"

#include <primesieve/macros.hpp>
#include <primesieve/Vector.hpp>

#include <stdint.h>

namespace primesieve {

/// @stop:            Upper bound for sieving
/// @maxPrime:        Sieving primes <= maxPrime
/// @maxAlignedPrime: Sieving primes <= maxAlignedPrime are aligned
///                   to the start of a wheel turn.
///
void EratMedium::init(uint64_t stop,
                      uint64_t maxPrime,
                      uint64_t maxAlignedPrime,
                      MemoryPool& memoryPool)
{
  static_assert(config::FACTOR_ERATMEDIUM <= 4.5,
                "config::FACTOR_ERATMEDIUM > 4.5 causes multipleIndex overflow 23-bits!");

  // Largest multipleIndex of an unaligned sieving prime
  ASSERT((maxPrime / 30) * getMaxFactor() + getMaxFactor() <= SievingPrime::MAX_MULTIPLEINDEX);

  // The multipleIndex of an aligned sieving prime
  // is < prime after crossing off a wheel turn.
  ASSERT(maxAlignedPrime <= SievingPrime::MAX_MULTIPLEINDEX + 1);

  stop_ = stop;
  maxPrime_ = maxPrime;
  maxAlignedPrime_ = maxAlignedPrime;
  memoryPool_ = &memoryPool;
}

/// Add a new sieving prime to EratMedium
void EratMedium::storeSievingPrime(uint64_t prime,
                                   uint64_t multipleIndex,
                                   uint64_t wheelIndex)
{
  ASSERT(prime <= maxPrime_);
  uint64_t sievingPrime = prime / 30;
  hasSievingPrimes_ = true;

  SievingPrime*& bucket = (prime <= maxAlignedPrime_) ? newBucket_ : bucket_;

  if (Bucket::isFull(bucket))
    memoryPool_->addBucket(bucket);

  bucket++->set(sievingPrime, multipleIndex, wheelIndex);
}

/// Align the new sieving primes whose next multiple is
/// located in the current segment and move them to the
/// bucket list of their residue class.
///
void EratMedium::alignNewPrimes(uint8_t* sieve, std::size_t sieveBytes)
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

void EratMedium::crossOff(Vector<uint64_t>& sieve)
{
  uint8_t* sieve8 = (uint8_t*) sieve.data();
  std::size_t sieveBytes = sieve.size() * sizeof(uint64_t);

  if (newBucket_)
    alignNewPrimes(sieve8, sieveBytes);

  for (std::size_t i = 0; i < alignedBuckets_.size(); i++)
  {
    if (alignedBuckets_[i])
    {
      Bucket* bucket = Bucket::get(alignedBuckets_[i]);
      bucket->setEnd(alignedBuckets_[i]);

      for (; bucket; bucket = bucket->next())
      {
        switch (i)
        {
          case 0: crossOffAligned<0>(sieve8, sieveBytes, *bucket); break;
          case 1: crossOffAligned<1>(sieve8, sieveBytes, *bucket); break;
          case 2: crossOffAligned<2>(sieve8, sieveBytes, *bucket); break;
          case 3: crossOffAligned<3>(sieve8, sieveBytes, *bucket); break;
          case 4: crossOffAligned<4>(sieve8, sieveBytes, *bucket); break;
          case 5: crossOffAligned<5>(sieve8, sieveBytes, *bucket); break;
          case 6: crossOffAligned<6>(sieve8, sieveBytes, *bucket); break;
          case 7: crossOffAligned<7>(sieve8, sieveBytes, *bucket); break;
          default: UNREACHABLE;
        }
      }
    }
  }

  if (bucket_)
  {
    // Refresh the head bucket's end to include newly added primes
    Bucket* bucket = Bucket::get(bucket_);
    bucket->setEnd(bucket_);

    for (; bucket; bucket = bucket->next())
      crossOff(sieve8, sieveBytes, *bucket);
  }
}

void EratMedium::crossOff(uint8_t* sieve,
                          std::size_t sieveBytes,
                          Bucket& bucket)
{
  #define CHECK_FINISHED(k, i) \
    if (i >= sieveBytes) \
    { \
      std::size_t nextWheelIndex = (wheelIndex & 56) | ((wheelIndex + k) & 7); \
      prime.set(i - sieveBytes, nextWheelIndex); \
      continue; \
    }

  for (auto& prime : bucket)
  {
    std::size_t sievingPrime = prime.getSievingPrime();
    std::size_t wheelIndex = prime.getWheelIndex();
    const auto& wheel = wheel30[wheelIndex];

    std::size_t i0 = prime.getMultipleIndex();
    std::size_t i1 = i0 + sievingPrime * wheel.factor[1] + wheel.add[1];
    std::size_t i2 = i0 + sievingPrime * wheel.factor[2] + wheel.add[2];
    std::size_t i3 = i0 + sievingPrime * wheel.factor[3] + wheel.add[3];
    std::size_t i4 = i0 + sievingPrime * wheel.factor[4] + wheel.add[4];
    std::size_t i5 = i0 + sievingPrime * wheel.factor[5] + wheel.add[5];
    std::size_t i6 = i0 + sievingPrime * wheel.factor[6] + wheel.add[6];
    std::size_t i7 = i0 + sievingPrime * wheel.factor[7] + wheel.add[7];
    std::size_t prime30 = sievingPrime * 30 + wheel30Residue[wheelIndex];

    while (i7 < sieveBytes)
    {
      sieve[i0] &= wheel.unsetBit[0]; i0 += prime30;
      sieve[i1] &= wheel.unsetBit[1]; i1 += prime30;
      sieve[i2] &= wheel.unsetBit[2]; i2 += prime30;
      sieve[i3] &= wheel.unsetBit[3]; i3 += prime30;
      sieve[i4] &= wheel.unsetBit[4]; i4 += prime30;
      sieve[i5] &= wheel.unsetBit[5]; i5 += prime30;
      sieve[i6] &= wheel.unsetBit[6]; i6 += prime30;
      sieve[i7] &= wheel.unsetBit[7]; i7 += prime30;
    }

    CHECK_FINISHED(0, i0); sieve[i0] &= wheel.unsetBit[0];
    CHECK_FINISHED(1, i1); sieve[i1] &= wheel.unsetBit[1];
    CHECK_FINISHED(2, i2); sieve[i2] &= wheel.unsetBit[2];
    CHECK_FINISHED(3, i3); sieve[i3] &= wheel.unsetBit[3];
    CHECK_FINISHED(4, i4); sieve[i4] &= wheel.unsetBit[4];
    CHECK_FINISHED(5, i5); sieve[i5] &= wheel.unsetBit[5];
    CHECK_FINISHED(6, i6); sieve[i6] &= wheel.unsetBit[6];

    std::size_t nextWheelIndex = (wheelIndex & 56) | ((wheelIndex + 7) & 7);
    prime.set(i7 - sieveBytes, nextWheelIndex);
  }
}

} // namespace
