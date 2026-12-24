///
/// @file   Erat.cpp
/// @brief  The Erat class manages prime sieving using the
///         EratSmall, EratMedium, EratBig classes.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "BailliePSW.hpp"
#include "CpuInfo.hpp"
#include "Erat.hpp"
#include "EratSmall.hpp"
#include "EratMedium.hpp"
#include "EratBig.hpp"
#include "PreSieve.hpp"

#include <primesieve/config.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>

#include <stdint.h>
#include <algorithm>
#include <limits>
#include <memory>

namespace {

/// unset bits < start
const primesieve::Array<uint8_t, 37> unsetSmaller =
{
  0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
  0xfe, 0xfe, 0xfe, 0xfe, 0xfc, 0xfc, 0xf8, 0xf8,
  0xf8, 0xf8, 0xf0, 0xf0, 0xe0, 0xe0, 0xe0, 0xe0,
  0xc0, 0xc0, 0xc0, 0xc0, 0xc0, 0xc0, 0x80, 0x80,
  0x00, 0x00, 0x00, 0x00, 0x00
};

/// unset bits > stop
const primesieve::Array<uint8_t, 37> unsetLarger =
{
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
  0x01, 0x01, 0x01, 0x03, 0x03, 0x07, 0x07, 0x07,
  0x07, 0x0f, 0x0f, 0x1f, 0x1f, 0x1f, 0x1f, 0x3f,
  0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x7f, 0x7f, 0xff,
  0xff, 0xff, 0xff, 0xff, 0xff
};

} // namespace

namespace primesieve {

Erat::Erat(uint64_t start, uint64_t stop) :
  start_(start),
  stop_(stop)
{ }

/// @start: Sieve primes >= start.
/// @stop:  Sieve primes <= stop.
/// @maxSieveSize: Maximum sieve array size in KiB.
///
void Erat::init(uint64_t start,
                uint64_t stop,
                uint64_t maxSieveSize,
                MemoryPool& memoryPool)
{
  if_unlikely(start > stop || 
              start >= std::numeric_limits<uint64_t>::max())
    return;

  ASSERT(start >= 7);
  ASSERT(maxSieveSize >= 16);
  ASSERT(maxSieveSize <= 8192);

  start_ = start;
  stop_ = stop;
  maxSievingPrime_ = getSievingLimit(start, stop);
  testPrimality_ = maxSievingPrime_ < isqrt(stop);

  // Convert KiB to bytes
  uint64_t maxSieveBytes = maxSieveSize << 10;
  initAlgorithms(maxSieveBytes, memoryPool);
}

/// EratMedium and EratBig usually run fastest using a sieve
/// size that is slightly smaller than the CPU's L2 cache size.
/// EratSmall however runs fastest using a sieve size that
/// matches the CPU's L1 cache size. Hence we use a smaller
/// sieve size (L1 cache size) in EratSmall and a larger sieve
/// size (< L2 cache size) in both EratMedium and EratBig.
///
uint64_t Erat::getL1CacheSize()
{
  if (cpuInfo.hasL1Cache())
    return cpuInfo.l1CacheBytes();
  else
    return config::L1D_CACHE_BYTES;
}

void Erat::initAlgorithms(uint64_t maxSieveBytes,
                          MemoryPool& memoryPool)
{
  uint64_t l1CacheSize = getL1CacheSize();
  l1CacheSize = inBetween(16 << 10, l1CacheSize, 8192 << 10);

  // ================================================================
  // 1. sieveBytes must satisfy: sieveBytes % sizeof(uint64_t) == 0
  // ================================================================

  l1CacheSize = ceilDiv(l1CacheSize, sizeof(uint64_t)) * sizeof(uint64_t);
  maxSieveBytes = ceilDiv(maxSieveBytes, sizeof(uint64_t)) * sizeof(uint64_t);
  uint64_t minSieveBytes = std::min(l1CacheSize, maxSieveBytes);

  // ================================================================
  // 2. sieveBytes = maxSievingPrime * FACTOR_SIEVESIZE
  // ================================================================

  // Using a larger FACTOR_SIEVESIZE increases the segment size
  // in the sieve of Eratosthenes and hence reduces the number
  // of operations used by the algorithm. However, as a drawback
  // a larger segment size is less cache efficient and hence
  // performance may deteriorate on CPUs with limited L2 cache
  // bandwidth (especially when using multi-threading).
  uint64_t sieveBytes = uint64_t(maxSievingPrime_ * config::FACTOR_SIEVESIZE);

  // ================================================================
  // 3. sieveBytes = minSieveBytes * x
  // ================================================================

  // The EratSmall algorithm uses minSieveBytes as its segment
  // size. If sieveBytes is a multiple of minSieveBytes then
  // there will be no short segments in EratSmall which should
  // provide optimal performance.
  if (sieveBytes > minSieveBytes)
    sieveBytes -= sieveBytes % minSieveBytes;

  // ================================================================
  // 4. L1CacheSize <= sieveBytes <= L2CacheSize
  // ================================================================

  // For small stop numbers a small sieve array size that
  // matches the CPU's L1 data cache size performs best.
  // For larger stop numbers a sieve array size that is ~
  // L2CacheSize usually performs best. Hence our sieve size
  // increases dynamically based on the stop number but it
  // can never exceed the L2CacheSize (or maxSieveBytes).
  sieveBytes = inBetween(minSieveBytes, sieveBytes, maxSieveBytes);
  sieveBytes = inBetween(16 << 10, sieveBytes, 8192 << 10);
  minSieveBytes = std::min(l1CacheSize, sieveBytes);

  // ================================================================
  // 5. Initialize upper bounds for EratSmall & EratMedium
  // ================================================================

  // Small sieving primes are processed using the EratSmall
  // algorithm, medium sieving primes are processed using
  // the EratMedium algorithm and large sieving primes are
  // processed using the EratBig algorithm.
  maxEratSmall_ = (uint64_t) (minSieveBytes * config::FACTOR_ERATSMALL);
  maxEratMedium_ = (uint64_t) (sieveBytes * config::FACTOR_ERATMEDIUM);

  // ================================================================
  // 6. EratBig requires a power of 2 sieve size
  // ================================================================

  if (maxSievingPrime_ > maxEratMedium_)
  {
    sieveBytes = floorPow2(sieveBytes);
    minSieveBytes = std::min(l1CacheSize, sieveBytes);
    maxEratSmall_ = (uint64_t) (minSieveBytes * config::FACTOR_ERATSMALL);
    maxEratMedium_ = (uint64_t) (sieveBytes * config::FACTOR_ERATMEDIUM);
  }

  // ================================================================
  // 7. Ensure we allocate the smallest possible amount of memory
  // ================================================================

  maxEratSmall_ = std::min(maxEratSmall_, maxSievingPrime_);
  maxEratMedium_ = std::min(maxEratMedium_, maxSievingPrime_);

  // ================================================================
  // 8. Initialize segment bounds
  // ================================================================

  // The 8 bits of each byte of the sieve array correspond to
  // the offsets { 7, 11, 13, 17, 19, 23, 29, 31 }. If we
  // would set dist = sieveBytes * 30 we would not include the
  // last bit of the last byte which corresponds to the offset
  // 31. For this reason we set dist = sieveBytes * 30 + 6.
  uint64_t rem = byteRemainder(start_);
  uint64_t dist = sieveBytes * 30 + 6;
  segmentLow_ = start_ - rem;
  segmentHigh_ = saturatingAdd(segmentLow_, dist);
  segmentHigh_ = std::min(segmentHigh_, stop_);

  // ================================================================
  // 9. Overflow area for multiples beyond the end of the segment
  // ================================================================

  // A modulo 30 wheel turn spans 24 * prime integers.
  // Each sieve byte covers 30 integers, so the last turn
  // can use up to ceil(24 * prime / 30) overflow bytes.
  // The overflow is merged into the next segment. Cap
  // aligned sieving primes at sieveBytes so it fits in
  // one full segment, and at sieveBytes / 2 for
  // EratMedium to reduce cache misses.
  maxEratSmall_ = std::min(maxEratSmall_, sieveBytes);
  uint64_t maxAlignedMedium = std::min(maxEratMedium_, sieveBytes / 2);
  uint64_t maxAlignedPrime = std::max(maxEratSmall_, maxAlignedMedium);
  overflowBytes_ = ceilDiv(24 * maxAlignedPrime, 30);
  overflowBytes_ = ceilDiv(overflowBytes_, sizeof(uint64_t)) * sizeof(uint64_t);

  // ================================================================
  // 10. Use tiny sieveBytes if possible
  // ================================================================

  // If we are sieving just a single segment
  // and the EratBig algorithm is not used, then
  // we can allocate a smaller sieve array.
  if (segmentHigh_ >= stop_ &&
      maxSievingPrime_ <= maxEratMedium_)
  {
    uint64_t rem = byteRemainder(stop_);
    uint64_t dist = (stop_ - rem) - segmentLow_;
    sieveBytes = dist / 30 + 1;
    sieveBytes = ceilDiv(sieveBytes, sizeof(uint64_t)) * sizeof(uint64_t);
  }

  // ================================================================
  // 11. Finally, initialize EratSmall, EratMedium & EratBig
  // ================================================================

  ASSERT(sieveBytes % sizeof(uint64_t) == 0);
  ASSERT(overflowBytes_ % sizeof(uint64_t) == 0);

  sieve_.reserve((sieveBytes + overflowBytes_) / sizeof(uint64_t));
  sieve_.resize(sieveBytes / sizeof(uint64_t));

  if (maxSievingPrime_ > PreSieve::getMaxPrime())
    eratSmall_.init(stop_, l1CacheSize, maxEratSmall_, memoryPool);
  if (maxSievingPrime_ > maxEratSmall_)
    eratMedium_.init(stop_, maxEratMedium_, maxAlignedMedium, memoryPool);
  if (maxSievingPrime_ > maxEratMedium_)
    eratBig_.init(stop_, maxSievingPrime_, sieve_, memoryPool);
}

bool Erat::hasNextSegment() const
{
  return segmentLow_ < stop_;
}

/// Sieving with all primes <= sqrt(stop) is inefficient if the
/// sieving distance is smaller than the number of these primes.
/// In this case we sieve using fewer primes and test the
/// remaining candidates using Baillie-PSW. This is only done
/// for sqrt(stop) > BAILLIE_PSW_MAX_SIEVING_PRIME, below that
/// sieving with all primes is faster. Hence SievingPrimes, whose
/// stop is < 2^32, never uses Baillie-PSW.
///
uint64_t Erat::getSievingLimit(uint64_t start, uint64_t stop)
{
  uint64_t sqrtStop = isqrt(stop);
  uint64_t dist = stop - start;
  uint64_t maxLimit = config::BAILLIE_PSW_MAX_SIEVING_PRIME;

  if (sqrtStop <= maxLimit ||
      dist >= (uint64_t) (primeCountUpper(sqrtStop) * config::FACTOR_BAILLIE_PSW))
    return sqrtStop;

  uint64_t minLimit = PreSieve::getMaxPrime();
  return inBetween(minLimit, dist, maxLimit);
}

uint64_t Erat::byteRemainder(uint64_t n)
{
  // Return n % 30 using equivalence classes 7..36
  // instead of the usual 0..29.
  ASSERT(n >= 7);
  return (n - 7) % 30 + 7;
}

void Erat::sieveSegment()
{
  uint64_t low = segmentLow_;

  if (segmentHigh_ < stop_)
  {
    preSieve();
    mergeOverflow();
    crossOff();

    uint64_t dist = sieve_.size() * 240;
    segmentLow_ = saturatingAdd(segmentLow_, dist);
    segmentHigh_ = saturatingAdd(segmentHigh_, dist);
    segmentHigh_ = std::min(segmentHigh_, stop_);
  }
  else
    sieveLastSegment();

  if_unlikely(testPrimality_)
    removeComposites(sieve_, low, maxSievingPrime_);
}

void Erat::sieveLastSegment()
{
  uint64_t rem = byteRemainder(stop_);
  uint64_t dist = (stop_ - rem) - segmentLow_;
  uint64_t sieveBytes = dist / 30 + 1;
  sieve_.resize(ceilDiv(sieveBytes, sizeof(uint64_t)));

  preSieve();
  mergeOverflow();
  crossOff();

  // unset bits > stop
  uint8_t* sieve = (uint8_t*) sieve_.data();
  sieve[sieveBytes - 1] &= unsetLarger[rem];

  // unset bytes > stop
  uint64_t i = sieveBytes;
  for (; i % sizeof(uint64_t); i++)
    sieve[i] = 0;

  segmentLow_ = stop_;
}

/// Pre-sieve multiples of small primes <= 163
/// to speed up the sieve of Eratosthenes
///
void Erat::preSieve()
{
  PreSieve::preSieve(sieve_, segmentLow_);

  // unset bits < start
  if (segmentLow_ <= start_)
  {
    uint64_t rem = byteRemainder(start_);
    uint8_t* sieve = (uint8_t*) sieve_.data();
    sieve[0] &= unsetSmaller[rem];
  }
}

/// EratSmall and EratMedium cross off multiples beyond the
/// end of the sieve array in the overflow area. Merge the
/// previous segment's overflow area into the current
/// segment (after pre-sieving) and reset the overflow area.
///
void Erat::mergeOverflow()
{
  uint64_t* sieve = sieve_.data();
  std::size_t sieveSize = sieve_.size();
  std::size_t overflowSize = overflowBytes_ / sizeof(uint64_t);
  ASSERT(sieve_.capacity() >= sieveSize + overflowSize);

  if (prevSieveBytes_)
  {
    // The previous segment's overflow area must not
    // overlap with the current segment's 1st bytes.
    ASSERT(overflowBytes_ <= prevSieveBytes_);
    const uint64_t* overflow = sieve + prevSieveBytes_ / sizeof(uint64_t);
    std::size_t size = std::min(overflowSize, sieveSize);

    for (std::size_t i = 0; i < size; i++)
      sieve[i] &= overflow[i];
  }

  std::uninitialized_fill_n(sieve + sieveSize, overflowSize, ~0ull);
  prevSieveBytes_ = sieveSize * sizeof(uint64_t);
}

void Erat::crossOff()
{
  if (eratSmall_.hasSievingPrimes())
    eratSmall_.crossOff(sieve_);
  if (eratMedium_.hasSievingPrimes())
    eratMedium_.crossOff(sieve_);
  if (eratBig_.hasSievingPrimes())
    eratBig_.crossOff(sieve_);
}

} // namespace
