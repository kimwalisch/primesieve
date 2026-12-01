///
/// @file   CountPrintPrimes.cpp
/// @brief  CountPrintPrimes is used for counting primes and for
///         printing primes to stdout. After a segment has been sieved
///         (using the parent Erat class) CountPrintPrimes is used
///         to reconstruct primes and prime k-tuplets from 1 bits of
///         the sieve array.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "CountPrintPrimes.hpp"
#include "Erat.hpp"
#include "PrimeSieveClass.hpp"
#include "SievingPrimes.hpp"

#include <primesieve/ctz.hpp>
#include <primesieve/forward.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>
#include <primesieve/popcnt.hpp>
#include <primesieve/util.hpp>

#include <stdint.h>
#include <algorithm>
#include <iostream>

using namespace primesieve;

namespace {

/// Each sieve byte represents the numbers 30n + { 7, 11, 13, 17,
/// 19, 23, 29, 31 }, hence a prime k-tuplet corresponds to k
/// adjacent 1 bits within a byte. These masks (repeated in every
/// byte) mark the bits at which a prime k-tuplet can start. Other
/// runs of k adjacent 1 bits, e.g. (7, 11) or runs that cross
/// into the next byte, are not prime k-tuplets.
///
constexpr Array<uint64_t, 6> tupletStarts =
{
  0,                  // Prime numbers, unused
  0x4a4a4a4a4a4a4a4a, // Twin primes: (11, 13), (17, 19), (29, 31)
  0x0f0f0f0f0f0f0f0f, // Prime triplets: (7, 11, 13), (11, 13, 17), ...
  0x0202020202020202, // Prime quadruplets: (11, 13, 17, 19)
  0x0303030303030303, // Prime quintuplets: (7, ..., 19), (11, ..., 23)
  0x0101010101010101  // Prime sextuplets: (7, 11, 13, 17, 19, 23)
};

/// Count the prime k-tuplets with k = SIZE. Bit n of pairs is
/// set if bits n and n + 1 are set. A run of k adjacent 1 bits
/// consists of a pair at its start, a pair at its end and, if
/// k > 4, a pair in the middle. As prime k-tuplets do not cross
/// byte boundaries, the byte order (endianness) does not matter.
///
template <int SIZE>
uint64_t countRuns(const Vector<uint64_t>& sieve)
{
  constexpr uint64_t mask = tupletStarts[SIZE - 1];
  const uint64_t* words = sieve.data();
  uint64_t count = 0;

  for (std::size_t i = 0; i < sieve.size(); i++)
  {
    uint64_t bits = words[i];
    uint64_t pairs = bits & (bits >> 1);
    uint64_t starts = pairs & (pairs >> (SIZE - 2));
    if (SIZE > 4)
      starts &= pairs >> 2;
    count += popcnt64(starts & mask);
  }

  return count;
}

} // namespace

#if __cplusplus >= 201703L && \
    __has_include(<charconv>)

#include <primesieve.hpp>
#include <charconv>

namespace {

/// Appends a uint64_t prime to the char vector as a decimal
/// string. This implementation uses std::to_chars() for
/// fast, zero-allocation and zero-copy conversion directly
/// into the vector's pre-reserved buffer memory.
///
ALWAYS_INLINE void append_prime_as_string(Vector<char>& vect, uint64_t prime)
{
  std::size_t old_size = vect.size();

  // Converting a 64-bit integer to a string
  // requires at most 20 characters.
  vect.resize(old_size + 20);
  char* first = &vect[old_size];
  char* last = vect.end();

  std::to_chars_result res = std::to_chars(first, last, prime);

  if (res.ec == std::errc{})
    vect.resize(vect.size() - (last - res.ptr));
  else
    throw primesieve_error("append_prime_as_string(): failed to convert prime to string!");
}

} // namespace

#else

#include <string>

namespace {

ALWAYS_INLINE void append_prime_as_string(Vector<char>& vect, uint64_t prime)
{
  std::string str = std::to_string(prime);
  vect.insert(vect.end(), str.begin(), str.end());
}

} // namespace

#endif

namespace primesieve {

CountPrintPrimes::CountPrintPrimes(PrimeSieve& ps) :
  counts_(ps.getCounts()),
  ps_(ps)
{
  uint64_t start = ps.getStart();
  uint64_t stop = ps.getStop();
  uint64_t sieveSize = ps.getSieveSize();
  start = std::max<uint64_t>(start, 7);

  Erat::init(start, stop, sieveSize, memoryPool_);
}

void CountPrintPrimes::sieve()
{
  uint64_t sieveSize = ps_.getSieveSize();
  INDETERMINATE SievingPrimes sievingPrimes(this, sieveSize, memoryPool_);
  uint64_t prime = sievingPrimes.next();

  while (hasNextSegment())
  {
    low_ = segmentLow_;
    uint64_t sqrtHigh = isqrt(segmentHigh_);

    for (; prime <= sqrtHigh; prime = sievingPrimes.next())
      addSievingPrime(prime);

    sieveSegment();

    if (ps_.isCountPrimes())
      counts_[0] += popcount(sieve_);
    if (ps_.isCountkTuplets())
      countkTuplets();
    if (ps_.isPrintPrimes())
      printPrimes();
    if (ps_.isPrintkTuplets())
      printkTuplets();
    if (ps_.isStatus())
      ps_.updateStatus(sieve_.size() * 240);
  }
}

void CountPrintPrimes::countkTuplets()
{
  if (ps_.isCount(1))
    counts_[1] += countRuns<2>(sieve_);
  if (ps_.isCount(2))
    counts_[2] += countRuns<3>(sieve_);
  if (ps_.isCount(3))
    counts_[3] += countRuns<4>(sieve_);
  if (ps_.isCount(4))
    counts_[4] += countRuns<5>(sieve_);
  if (ps_.isCount(5))
    counts_[5] += countRuns<6>(sieve_);
}

/// Print primes to stdout
void CountPrintPrimes::printPrimes()
{
  uint64_t low = low_;
  std::size_t i = 0;

  while (i < sieve_.size())
  {
    charBuffer_.clear();
    std::size_t size = i + (1 << 13);
    size = std::min(size, sieve_.size());

    for (; i < size; i++)
    {
      uint64_t bits = to_littleendian(sieve_[i]);

      for (; bits != 0; bits &= bits - 1)
      {
        uint64_t prime = nextPrime(bits, low);
        append_prime_as_string(charBuffer_, prime);
        charBuffer_.push_back('\n');
      }

      low += 8 * 30;
    }

    std::cout.write(charBuffer_.data(), charBuffer_.size());
  }
}

/// Print prime k-tuplets to stdout
void CountPrintPrimes::printkTuplets()
{
  // i = 1 twins, i = 2 triplets, ...
  unsigned i = 1;
  uint64_t low = low_;
  charBuffer_.clear();

  while (!ps_.isPrint(i))
    i++;

  for (std::size_t j = 0; j < sieve_.size(); j++, low += 8 * 30)
  {
    uint64_t bits = to_littleendian(sieve_[j]);
    uint64_t starts = bits & tupletStarts[i];

    // Keep the start bits of runs of i + 1 adjacent 1 bits
    for (unsigned k = 1; k <= i; k++)
      starts &= bits >> k;

    for (; starts != 0; starts &= starts - 1)
    {
      // The i + 1 adjacent bits of the next prime k-tuplet
      #if defined(HAS_CTZ64)
        uint64_t tuplet = ((2ull << i) - 1) << ctz64(starts);
      #else
        // Fallback if CTZ instruction is not available
        uint64_t lowBit = starts & ~(starts - 1);
        uint64_t tuplet = lowBit * ((2ull << i) - 1);
      #endif

      charBuffer_.push_back('(');

      for (; tuplet != 0; tuplet &= tuplet - 1)
      {
        uint64_t prime = nextPrime(tuplet, low);
        append_prime_as_string(charBuffer_, prime);

        if (tuplet & (tuplet - 1))
        {
          charBuffer_.push_back(',');
          charBuffer_.push_back(' ');
        }
        else
        {
          charBuffer_.push_back(')');
          charBuffer_.push_back('\n');
        }
      }
    }
  }

  std::cout.write(charBuffer_.data(), charBuffer_.size());
}

} // namespace
