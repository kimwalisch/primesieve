///
/// @file   Mod30Wheel.hpp
/// @brief  Modulo 30 wheel used by EratSmall.cpp and EratMedium.cpp.
///         A wheel turn crosses off the 8 multiples
///         prime * (30 * t + { 7, 11, 13, 17, 19, 23, 29, 31 }).
///         Like the bits of each sieve byte, a wheel turn starts
///         at 7 (not 1), which yields the shortest wheel turn: it
///         spans 24 * prime instead of 28 * prime integers.
///
///         Everything in this header is defined in an anonymous
///         namespace so that each source file gets its own copy of
///         the lookup tables. This avoids one definition rule
///         violations and the compiler can use the bit masks as
///         immediate values in the generated sieving loops.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef MOD30WHEEL_HPP
#define MOD30WHEEL_HPP

#include "Bucket.hpp"

#include <primesieve/bits.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/Vector.hpp>

#include <stdint.h>
#include <cstddef>

namespace {

/// For each wheelIndex, the mask unsetBit[k]
/// clears the bit at byte index:
/// multipleIndex + sievingPrime * factor[k] + add[k],
/// where k = 0...7 and sievingPrime = prime / 30.
///
struct alignas(32) Mod30Wheel
{
  uint8_t factor[8];
  uint8_t add[8];
  uint8_t unsetBit[8];
};

/// 8 rows per residue class (prime % 30), one for each
/// position (0...7) of the next multiple in its wheel turn.
///
constexpr primesieve::Array<Mod30Wheel, 64> wheel30 =
{{
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  1,  1,  2,  3,  4,  5,  6 }, { BIT4, BIT3, BIT7, BIT6, BIT2, BIT1, BIT5, BIT0 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  0,  1,  2,  3,  4,  5,  6 }, { BIT3, BIT7, BIT6, BIT2, BIT1, BIT5, BIT0, BIT4 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  1,  2,  3,  4,  5,  6,  7 }, { BIT7, BIT6, BIT2, BIT1, BIT5, BIT0, BIT4, BIT3 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  1,  2,  3,  4,  5,  6,  6 }, { BIT6, BIT2, BIT1, BIT5, BIT0, BIT4, BIT3, BIT7 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  1,  2,  3,  4,  5,  5,  6 }, { BIT2, BIT1, BIT5, BIT0, BIT4, BIT3, BIT7, BIT6 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  1,  2,  3,  4,  4,  5,  6 }, { BIT1, BIT5, BIT0, BIT4, BIT3, BIT7, BIT6, BIT2 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  1,  2,  3,  3,  4,  5,  6 }, { BIT5, BIT0, BIT4, BIT3, BIT7, BIT6, BIT2, BIT1 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  1,  2,  2,  3,  4,  5,  6 }, { BIT0, BIT4, BIT3, BIT7, BIT6, BIT2, BIT1, BIT5 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  1,  2,  4,  4,  6,  8,  9 }, { BIT3, BIT7, BIT5, BIT0, BIT6, BIT2, BIT4, BIT1 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  1,  3,  3,  5,  7,  8, 10 }, { BIT7, BIT5, BIT0, BIT6, BIT2, BIT4, BIT1, BIT3 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  2,  2,  4,  6,  7,  9, 10 }, { BIT5, BIT0, BIT6, BIT2, BIT4, BIT1, BIT3, BIT7 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  0,  2,  4,  5,  7,  8,  9 }, { BIT0, BIT6, BIT2, BIT4, BIT1, BIT3, BIT7, BIT5 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  2,  4,  5,  7,  8,  9, 11 }, { BIT6, BIT2, BIT4, BIT1, BIT3, BIT7, BIT5, BIT0 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  2,  3,  5,  6,  7,  9,  9 }, { BIT2, BIT4, BIT1, BIT3, BIT7, BIT5, BIT0, BIT6 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  1,  3,  4,  5,  7,  7,  9 }, { BIT4, BIT1, BIT3, BIT7, BIT5, BIT0, BIT6, BIT2 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  2,  3,  4,  6,  6,  8, 10 }, { BIT1, BIT3, BIT7, BIT5, BIT0, BIT6, BIT2, BIT4 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  2,  3,  5,  6,  7, 10, 11 }, { BIT7, BIT5, BIT4, BIT1, BIT0, BIT6, BIT3, BIT2 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  1,  3,  4,  5,  8,  9, 11 }, { BIT5, BIT4, BIT1, BIT0, BIT6, BIT3, BIT2, BIT7 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  2,  3,  4,  7,  8, 10, 12 }, { BIT4, BIT1, BIT0, BIT6, BIT3, BIT2, BIT7, BIT5 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  1,  2,  5,  6,  8, 10, 11 }, { BIT1, BIT0, BIT6, BIT3, BIT2, BIT7, BIT5, BIT4 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  1,  4,  5,  7,  9, 10, 12 }, { BIT0, BIT6, BIT3, BIT2, BIT7, BIT5, BIT4, BIT1 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  3,  4,  6,  8,  9, 11, 12 }, { BIT6, BIT3, BIT2, BIT7, BIT5, BIT4, BIT1, BIT0 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  1,  3,  5,  6,  8,  9, 10 }, { BIT3, BIT2, BIT7, BIT5, BIT4, BIT1, BIT0, BIT6 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  2,  4,  5,  7,  8,  9, 12 }, { BIT2, BIT7, BIT5, BIT4, BIT1, BIT0, BIT6, BIT3 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  3,  4,  6,  7,  9, 13, 14 }, { BIT6, BIT0, BIT1, BIT4, BIT5, BIT7, BIT2, BIT3 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  1,  3,  4,  6, 10, 11, 14 }, { BIT0, BIT1, BIT4, BIT5, BIT7, BIT2, BIT3, BIT6 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  2,  3,  5,  9, 10, 13, 16 }, { BIT1, BIT4, BIT5, BIT7, BIT2, BIT3, BIT6, BIT0 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  1,  3,  7,  8, 11, 14, 15 }, { BIT4, BIT5, BIT7, BIT2, BIT3, BIT6, BIT0, BIT1 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  2,  6,  7, 10, 13, 14, 16 }, { BIT5, BIT7, BIT2, BIT3, BIT6, BIT0, BIT1, BIT4 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  4,  5,  8, 11, 12, 14, 15 }, { BIT7, BIT2, BIT3, BIT6, BIT0, BIT1, BIT4, BIT5 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  1,  4,  7,  8, 10, 11, 13 }, { BIT2, BIT3, BIT6, BIT0, BIT1, BIT4, BIT5, BIT7 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  3,  6,  7,  9, 10, 12, 16 }, { BIT3, BIT6, BIT0, BIT1, BIT4, BIT5, BIT7, BIT2 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  2,  4,  6,  7, 10, 14, 15 }, { BIT2, BIT6, BIT0, BIT5, BIT7, BIT3, BIT1, BIT4 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  2,  4,  5,  8, 12, 13, 17 }, { BIT6, BIT0, BIT5, BIT7, BIT3, BIT1, BIT4, BIT2 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  2,  3,  6, 10, 11, 15, 17 }, { BIT0, BIT5, BIT7, BIT3, BIT1, BIT4, BIT2, BIT6 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  1,  4,  8,  9, 13, 15, 17 }, { BIT5, BIT7, BIT3, BIT1, BIT4, BIT2, BIT6, BIT0 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  3,  7,  8, 12, 14, 16, 18 }, { BIT7, BIT3, BIT1, BIT4, BIT2, BIT6, BIT0, BIT5 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  4,  5,  9, 11, 13, 15, 16 }, { BIT3, BIT1, BIT4, BIT2, BIT6, BIT0, BIT5, BIT7 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  1,  5,  7,  9, 11, 12, 15 }, { BIT1, BIT4, BIT2, BIT6, BIT0, BIT5, BIT7, BIT3 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  4,  6,  8, 10, 11, 14, 18 }, { BIT4, BIT2, BIT6, BIT0, BIT5, BIT7, BIT3, BIT1 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  3,  4,  7,  9, 12, 17, 18 }, { BIT1, BIT2, BIT6, BIT7, BIT3, BIT4, BIT0, BIT5 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  1,  4,  6,  9, 14, 15, 20 }, { BIT2, BIT6, BIT7, BIT3, BIT4, BIT0, BIT5, BIT1 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  3,  5,  8, 13, 14, 19, 22 }, { BIT6, BIT7, BIT3, BIT4, BIT0, BIT5, BIT1, BIT2 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  2,  5, 10, 11, 16, 19, 20 }, { BIT7, BIT3, BIT4, BIT0, BIT5, BIT1, BIT2, BIT6 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  3,  8,  9, 14, 17, 18, 21 }, { BIT3, BIT4, BIT0, BIT5, BIT1, BIT2, BIT6, BIT7 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  5,  6, 11, 14, 15, 18, 20 }, { BIT4, BIT0, BIT5, BIT1, BIT2, BIT6, BIT7, BIT3 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  1,  6,  9, 10, 13, 15, 18 }, { BIT0, BIT5, BIT1, BIT2, BIT6, BIT7, BIT3, BIT4 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  5,  8,  9, 12, 14, 17, 22 }, { BIT5, BIT1, BIT2, BIT6, BIT7, BIT3, BIT4, BIT0 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  4,  6, 10, 12, 16, 21, 23 }, { BIT5, BIT4, BIT3, BIT2, BIT1, BIT0, BIT7, BIT6 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  2,  6,  8, 12, 17, 19, 25 }, { BIT4, BIT3, BIT2, BIT1, BIT0, BIT7, BIT6, BIT5 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  4,  6, 10, 15, 17, 23, 27 }, { BIT3, BIT2, BIT1, BIT0, BIT7, BIT6, BIT5, BIT4 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  2,  6, 11, 13, 19, 23, 25 }, { BIT2, BIT1, BIT0, BIT7, BIT6, BIT5, BIT4, BIT3 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  4,  9, 11, 17, 21, 23, 27 }, { BIT1, BIT0, BIT7, BIT6, BIT5, BIT4, BIT3, BIT2 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  5,  7, 13, 17, 19, 23, 25 }, { BIT0, BIT7, BIT6, BIT5, BIT4, BIT3, BIT2, BIT1 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  2,  8, 12, 14, 18, 20, 24 }, { BIT7, BIT6, BIT5, BIT4, BIT3, BIT2, BIT1, BIT0 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  6, 10, 12, 16, 18, 22, 27 }, { BIT6, BIT5, BIT4, BIT3, BIT2, BIT1, BIT0, BIT7 } },
  { {  0,  4,  6, 10, 12, 16, 22, 24 }, {  0,  0,  0,  0,  0,  0,  0,  0 }, { BIT0, BIT1, BIT2, BIT3, BIT4, BIT5, BIT6, BIT7 } },
  { {  0,  2,  6,  8, 12, 18, 20, 26 }, {  0,  0,  0,  0,  0,  0,  0,  1 }, { BIT1, BIT2, BIT3, BIT4, BIT5, BIT6, BIT7, BIT0 } },
  { {  0,  4,  6, 10, 16, 18, 24, 28 }, {  0,  0,  0,  0,  0,  0,  1,  1 }, { BIT2, BIT3, BIT4, BIT5, BIT6, BIT7, BIT0, BIT1 } },
  { {  0,  2,  6, 12, 14, 20, 24, 26 }, {  0,  0,  0,  0,  0,  1,  1,  1 }, { BIT3, BIT4, BIT5, BIT6, BIT7, BIT0, BIT1, BIT2 } },
  { {  0,  4, 10, 12, 18, 22, 24, 28 }, {  0,  0,  0,  0,  1,  1,  1,  1 }, { BIT4, BIT5, BIT6, BIT7, BIT0, BIT1, BIT2, BIT3 } },
  { {  0,  6,  8, 14, 18, 20, 24, 26 }, {  0,  0,  0,  1,  1,  1,  1,  1 }, { BIT5, BIT6, BIT7, BIT0, BIT1, BIT2, BIT3, BIT4 } },
  { {  0,  2,  8, 12, 14, 18, 20, 24 }, {  0,  0,  1,  1,  1,  1,  1,  1 }, { BIT6, BIT7, BIT0, BIT1, BIT2, BIT3, BIT4, BIT5 } },
  { {  0,  6, 10, 12, 16, 18, 22, 28 }, {  0,  1,  1,  1,  1,  1,  1,  1 }, { BIT7, BIT0, BIT1, BIT2, BIT3, BIT4, BIT5, BIT6 } }
}};

/// prime % 30 for each wheelIndex
constexpr primesieve::Array<uint8_t, 64> wheel30Residue =
{
   7,  7,  7,  7,  7,  7,  7,  7,
  11, 11, 11, 11, 11, 11, 11, 11,
  13, 13, 13, 13, 13, 13, 13, 13,
  17, 17, 17, 17, 17, 17, 17, 17,
  19, 19, 19, 19, 19, 19, 19, 19,
  23, 23, 23, 23, 23, 23, 23, 23,
  29, 29, 29, 29, 29, 29, 29, 29,
   1,  1,  1,  1,  1,  1,  1,  1
};

/// Align a new sieving prime to the start of a wheel turn.
/// To avoid branches, we always cross off 7 multiples: the
/// remaining multiples of its current wheel turn and up to
/// 6 multiples of the next one, which crossOffAligned()
/// crosses off again. These 7 multiples span <= 24 * prime
/// integers, no more than a full wheel turn, hence they
/// fit into the overflow area. Returns false if its next
/// multiple is located in a later segment.
///
ALWAYS_INLINE bool alignSievingPrime(uint8_t* sieve,
                                     std::size_t sieveBytes,
                                     primesieve::SievingPrime& prime)
{
  std::size_t i = prime.getMultipleIndex();
  std::size_t wheelIndex = prime.getWheelIndex();
  std::size_t pos = wheelIndex % 8;

  if (i < sieveBytes && pos != 0)
  {
    std::size_t sievingPrime = prime.getSievingPrime();
    const Mod30Wheel& wheel = wheel30[wheelIndex];

    sieve[i] &= wheel.unsetBit[0];
    sieve[i + sievingPrime * wheel.factor[1] + wheel.add[1]] &= wheel.unsetBit[1];
    sieve[i + sievingPrime * wheel.factor[2] + wheel.add[2]] &= wheel.unsetBit[2];
    sieve[i + sievingPrime * wheel.factor[3] + wheel.add[3]] &= wheel.unsetBit[3];
    sieve[i + sievingPrime * wheel.factor[4] + wheel.add[4]] &= wheel.unsetBit[4];
    sieve[i + sievingPrime * wheel.factor[5] + wheel.add[5]] &= wheel.unsetBit[5];
    sieve[i + sievingPrime * wheel.factor[6] + wheel.add[6]] &= wheel.unsetBit[6];

    // 1st multiple of the next wheel turn
    std::size_t remaining = 8 - pos;
    i += sievingPrime * wheel.factor[remaining] + wheel.add[remaining];
    wheelIndex -= pos;
  }

  if (i >= sieveBytes)
  {
    prime.set(i - sieveBytes, wheelIndex);
    return false;
  }

  prime.set(i);
  return true;
}

/// Cross off the multiples of the aligned sieving primes
/// in the bucket of the given residue class (prime % 30).
///
template <std::size_t RESIDUE_CLASS>
void crossOffAligned(uint8_t* sieve,
                     std::size_t sieveBytes,
                     primesieve::Bucket& bucket)
{
  constexpr const Mod30Wheel& wheel = wheel30[RESIDUE_CLASS * 8];
  constexpr std::size_t residue = wheel30Residue[RESIDUE_CLASS * 8];

  for (auto& prime : bucket)
  {
    std::size_t sievingPrime = prime.getSievingPrime();
    std::size_t i = prime.getMultipleIndex();
    std::size_t prime30 = sievingPrime * 30 + residue;
    std::size_t offset1 = sievingPrime * wheel.factor[1] + wheel.add[1];
    std::size_t offset2 = sievingPrime * wheel.factor[2] + wheel.add[2];
    std::size_t offset3 = sievingPrime * wheel.factor[3] + wheel.add[3];
    std::size_t offset4 = sievingPrime * wheel.factor[4] + wheel.add[4];
    std::size_t offset5 = sievingPrime * wheel.factor[5] + wheel.add[5];
    std::size_t offset6 = sievingPrime * wheel.factor[6] + wheel.add[6];
    std::size_t offset7 = sievingPrime * wheel.factor[7] + wheel.add[7];

    // Only the 1st multiple of each wheel turn is checked
    // against the end of the sieve array.
    for (; i < sieveBytes; i += prime30)
    {
      sieve[i] &= wheel.unsetBit[0];
      sieve[i + offset1] &= wheel.unsetBit[1];
      sieve[i + offset2] &= wheel.unsetBit[2];
      sieve[i + offset3] &= wheel.unsetBit[3];
      sieve[i + offset4] &= wheel.unsetBit[4];
      sieve[i + offset5] &= wheel.unsetBit[5];
      sieve[i + offset6] &= wheel.unsetBit[6];
      sieve[i + offset7] &= wheel.unsetBit[7];
    }

    prime.set(i - sieveBytes);
  }
}

} // namespace

#endif
