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

constexpr uint64_t bitmasks[6][5] =
{
  { ~0ull },                         // Prime numbers, unused
  { 0x06, 0x18, 0xc0, ~0ull },       // Twin primes: b00000110, b00011000, b11000000
  { 0x07, 0x0e, 0x1c, 0x38, ~0ull }, // Prime triplets: b00000111, b00001110, ...
  { 0x1e, ~0ull },                   // Prime quadruplets: b00011110
  { 0x1f, 0x3e, ~0ull },             // Prime quintuplets: b00011111, b00111110
  { 0x3f, ~0ull }                    // Prime sextuplets: b00111111
};

constexpr uint64_t tupleStarts(int size)
{
  uint64_t starts = 0;
  for (const uint64_t* mask = bitmasks[size - 1]; *mask != ~0ull; mask++)
    starts |= *mask & -*mask;
  return starts;
}

/// Count runs of adjacent set bits at the allowed starting positions.
/// Repeating the byte mask keeps runs from crossing byte boundaries.
template <int Size>
uint64_t countRuns(const Vector<uint64_t>& sieve)
{
  constexpr uint64_t mask = tupleStarts(Size) * 0x0101010101010101;
  const uint64_t* words = sieve.data();
  uint64_t count = 0;

  for (std::size_t i = 0; i < sieve.size(); i++)
  {
    uint64_t bits = words[i];
    uint64_t pairs = bits & (bits >> 1);
    uint64_t runs = pairs;
    if (Size == 3)
      runs &= bits >> 2;
    if (Size >= 4)
      runs &= pairs >> 2;
    if (Size == 5)
      runs &= bits >> 4;
    if (Size == 6)
      runs &= pairs >> 4;
    count += popcnt64(runs & mask);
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
  const uint8_t* sieve = (const uint8_t*) sieve_.data();
  std::size_t sieveBytes = sieve_.size() * sizeof(uint64_t);

  while (!ps_.isPrint(i))
    i++;

  if (i == 1)
  {
    constexpr uint64_t twinStarts = tupleStarts(2) * 0x0101010101010101;

    for (std::size_t j = 0; j < sieve_.size(); j++, low += 8 * 30)
    {
      uint64_t bits = to_littleendian(sieve_[j]);
      uint64_t pairs = bits & (bits >> 1) & twinStarts;

      for (; pairs != 0; pairs &= pairs - 1)
      {
        uint64_t prime = nextPrime(pairs, low);
        charBuffer_.push_back('(');
        append_prime_as_string(charBuffer_, prime);
        charBuffer_.push_back(',');
        charBuffer_.push_back(' ');
        append_prime_as_string(charBuffer_, prime + 2);
        charBuffer_.push_back(')');
        charBuffer_.push_back('\n');
      }
    }

    std::cout.write(charBuffer_.data(), charBuffer_.size());
    return;
  }

  for (std::size_t j = 0; j < sieveBytes; j++, low += 30)
  {
    for (auto* bitmask = bitmasks[i]; *bitmask <= sieve[j]; bitmask++)
    {
      if ((sieve[j] & *bitmask) == *bitmask)
      {
        charBuffer_.push_back('(');
        uint64_t bits = *bitmask;

        for (; bits != 0; bits &= bits - 1)
        {
          uint64_t prime = nextPrime(bits, low);
          append_prime_as_string(charBuffer_, prime);

          if (bits & (bits - 1))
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
  }

  std::cout.write(charBuffer_.data(), charBuffer_.size());
}

} // namespace
