///
/// @file   config.hpp
/// @brief  primesieve compile time constants.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef CONFIG_HPP
#define CONFIG_HPP

#include <stdint.h>

namespace {
namespace config {

/// Fallback L1 data cache size per core (in bytes) that will
/// be used if the CpuInfo class is unable to detect the CPU's
/// L1 data cache size at runtime.
///
constexpr uint64_t L1D_CACHE_BYTES = 32 << 10;

/// Bucket size in bytes for EratSmall.cpp, EratMedium.cpp and
/// EratBig.cpp. Larger buckets can reduce branch mispredictions
/// and increase memory usage. For n < 10^11, doubling the bucket
/// size may double memory usage in EratSmall and EratMedium and
/// may reduce multi-threading performance.
///
/// @pre BUCKET_BYTES must be a power of 2.
///
/// - For x86-64 CPUs after  2010 use 8192
/// - For x86-64 CPUs before 2010 use 4096
/// - For PowerPC G4 CPUs    2003 use 2048
///
constexpr uint64_t BUCKET_BYTES = 8 << 10;

/// The MemoryPool allocates at most MAX_ALLOC_BYTES of new
/// memory when it runs out of buckets.
///
constexpr uint64_t MAX_ALLOC_BYTES = 16 << 20;

/// iterator::prev_prime() caches at least MIN_CACHE_ITERATOR
/// bytes of primes. Larger is usually faster but also
/// requires more memory.
///
constexpr uint64_t MIN_CACHE_ITERATOR = 4 << 20;

/// iterator::prev_prime() maximum cache size in bytes, used
/// if pi(sqrt(n)) * 8 bytes > MAX_CACHE_ITERATOR.
///
constexpr uint64_t MAX_CACHE_ITERATOR = 1 << 30;

/// Each thread sieves at least a distance of MIN_THREAD_DISTANCE
/// in order to reduce the initialization overhead.
/// @pre MIN_THREAD_DISTANCE >= 100
///
constexpr uint64_t MIN_THREAD_DISTANCE = (uint64_t) 1e7;

/// Maximum CPU cache line size in bytes (of all CPU types that
/// will be produced over the next few decades).
/// In order to prevent false sharing when using a mutex (or atomic
/// variable) we need to ensure that this mutex is stored on a
/// cache line where no other data is stored. We achieve this by
/// adding MAX_CACHE_LINE_SIZE bytes before and after the mutex.
///
constexpr int MAX_CACHE_LINE_SIZE = 512;

/// sieveSize = sqrt(stop) * FACTOR_SIEVESIZE.
///
/// Using a larger FACTOR_SIEVESIZE increases the segment size in the
/// sieve of Eratosthenes and hence reduces the number of operations
/// used by the algorithm. However, as a drawback a larger segment
/// size is less cache efficient and hence performance may deteriorate
/// on CPUs with limited L2 cache bandwidth (especially when using
/// multi-threading).
///
/// Using FACTOR_SIEVESIZE = 2.0 performs well for counting the
/// primes < 10^11 using multi-threading on both the Apple M3 CPU and
/// the Intel Arrow Lake 245K CPU (from 2024).
///
constexpr double FACTOR_SIEVESIZE = 2.0;

/// If stop > 2^32 and (stop - start) < pi(sqrt(stop)) *
/// FACTOR_BAILLIE_PSW we only sieve using small primes and then
/// test the remaining candidates using the Baillie-PSW primality
/// test. For small distances the sieve of Eratosthenes spends
/// most of its time on its pi(sqrt(stop)) sieving primes. The
/// factor is such that Baillie-PSW was never slower than the
/// sieve in benchmarks on a x64 CPU, using GCC and no SIMD for
/// Baillie-PSW, the slowest variant measured.
///
constexpr double FACTOR_BAILLIE_PSW = 0.45;

/// Without a stop_hint primesieve::iterator first uses tiny
/// sieving distances < sqrt(n) * FACTOR_ITERATOR_BAILLIE_PSW,
/// each twice as large as the previous one. This work is wasted
/// if the user generates many primes, hence this factor limits
/// their total distance to < sqrt(n) / 600.
///
constexpr double FACTOR_ITERATOR_BAILLIE_PSW = 1.0 / 1200;

/// Largest sieving prime used together with Baillie-PSW
constexpr uint64_t BAILLIE_PSW_MAX_SIEVING_PRIME = 1 << 16;

/// Sieving primes <= (L1D_CACHE_BYTES * FACTOR_ERATSMALL) are
/// processed in EratSmall. When FACTOR_ERATSMALL is small fewer
/// sieving primes are processed in EratSmall.cpp and more sieving
/// primes are processed in EratMedium.cpp.
///
/// If (L1D_CACHE_BYTES * FACTOR_ERATSMALL) exceeds the sieve array
/// size in bytes, EratSmall uses sieving primes up to that size.
///
/// When FACTOR_ERATSMALL is small fewer sieving primes are
/// processed in EratSmall.cpp and more sieving primes are
/// processed in EratMedium.cpp. Generally a larger FACTOR_ERATSMALL
/// reduces the number of L1 cache misses, but also increases the
/// number of executed instructions.
///
/// @pre FACTOR_ERATSMALL >= 0
///
constexpr double FACTOR_ERATSMALL = 1.0;

/// Sieving primes > (L1D_CACHE_BYTES * FACTOR_ERATSMALL)
/// and <= (sieveSize in bytes * FACTOR_ERATMEDIUM)
/// are processed in EratMedium.
///
/// The upper limit above is capped at sqrt(stop). EratMedium uses
/// the aligned wheel for its primes up to half the sieve array
/// size in bytes and the unaligned wheel for the rest.
///
/// When FACTOR_ERATMEDIUM is small fewer sieving primes are
/// processed in EratMedium.cpp and more sieving primes are
/// processed in EratBig.cpp. Generally a larger FACTOR_ERATMEDIUM
/// decreases the number of executed instructions, but increases
/// the number of branch mispredictions. On newer CPUs it is more
/// important to reduce the number of branch mispredictions than to
/// aim for the fewest number of executed instructions.
///
/// @pre FACTOR_ERATMEDIUM >= 0 && <= 4.5
/// FACTOR_ERATMEDIUM * max(sieveSize) / 30 * 6 + 6 <= max(multipleIndex)
/// FACTOR_ERATMEDIUM * 2^23 / 30 * 6 + 6 <= 2^23 - 1
/// FACTOR_ERATMEDIUM <= ((2^23 - 7) * 30) / (2^23 * 6)
/// FACTOR_ERATMEDIUM <= 4.99999582
///
constexpr double FACTOR_ERATMEDIUM = 1.5;

} // namespace config
} // namespace

#endif
