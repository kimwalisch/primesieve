///
/// @file   BailliePSW.cpp
/// @brief  Baillie-PSW primality test: a strong probable prime test
///         to base 2 followed by a strong Lucas probable prime test
///         using Selfridge's parameters. There is no composite
///         < 2^64 that passes both tests, this has been verified
///         using Jan Feitsma's table of base-2 pseudoprimes.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "BailliePSW.hpp"

#include <primesieve/forward.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>
#include <primesieve/popcnt.hpp>
#include <primesieve/util.hpp>

#include <stdint.h>
#include <cstddef>

#if !defined(__SIZEOF_INT128__) && \
     defined(_MSC_VER) && \
    (defined(_M_X64) || \
     defined(_M_ARM64))
  #include <intrin.h>
  #define HAS_UMULH
#endif

namespace {

using namespace primesieve;

/// Number of candidates that are tested simultaneously. Each modular
/// multiplication depends on the previous one, hence interleaving
/// independent candidates makes use of the CPU's parallelism.
constexpr int LANES = 4;

/// High 64 bits of a * b
ALWAYS_INLINE uint64_t mulhi64(uint64_t a, uint64_t b)
{
#if defined(__SIZEOF_INT128__)
  return (uint64_t) (((__uint128_t) a * b) >> 64);
#elif defined(HAS_UMULH)
  return __umulh(a, b);
#else
  uint64_t aLow = (uint32_t) a;
  uint64_t bLow = (uint32_t) b;
  uint64_t aHigh = a >> 32;
  uint64_t bHigh = b >> 32;
  uint64_t mid1 = aHigh * bLow + ((aLow * bLow) >> 32);
  uint64_t mid2 = aLow * bHigh + (uint32_t) mid1;
  return aHigh * bHigh + (mid1 >> 32) + (mid2 >> 32);
#endif
}

/// Montgomery arithmetic modulo an odd n < 2^64
struct Montgomery
{
  uint64_t n;
  uint64_t inverse;
  uint64_t one;
  uint64_t minusOne;

  void init(uint64_t mod)
  {
    n = mod;
    // n * inverse = 1 (mod 2^64), each Newton
    // iteration doubles the number of correct bits.
    inverse = n;
    for (int i = 0; i < 5; i++)
      inverse *= 2 - n * inverse;
    one = (0 - n) % n;
    minusOne = n - one;
  }

  ALWAYS_INLINE uint64_t add(uint64_t a, uint64_t b) const
  {
    return (a >= n - b) ? a - (n - b) : a + b;
  }

  ALWAYS_INLINE uint64_t sub(uint64_t a, uint64_t b) const
  {
    return (a >= b) ? a - b : a - b + n;
  }

  ALWAYS_INLINE uint64_t mul(uint64_t a, uint64_t b) const
  {
    uint64_t high = mulhi64(a, b);
    uint64_t m = a * b * inverse;
    uint64_t mnHigh = mulhi64(m, n);
    uint64_t res = high - mnHigh;
    return (high < mnHigh) ? res + n : res;
  }

  /// Convert a small integer into Montgomery form
  uint64_t convert(int64_t x) const
  {
    uint64_t res = 0;
    uint64_t power = one;

    for (uint64_t i = (x < 0) ? -x : x; i > 0; i >>= 1)
    {
      if (i & 1)
        res = add(res, power);
      power = add(power, power);
    }

    return (x < 0) ? sub(0, res) : res;
  }
};

/// Number of trailing 0 bits, x > 0
ALWAYS_INLINE uint64_t trailingZeros(uint64_t x)
{
  return ilog2(x & (0 - x));
}

/// Jacobi symbol (a/n) with odd n
int jacobi(int64_t a, uint64_t n)
{
  int res = (a < 0 && n % 4 == 3) ? -1 : 1;
  uint64_t x = (a < 0) ? -a : a;
  x %= n;

  while (x != 0)
  {
    uint64_t zeros = trailingZeros(x);
    x >>= zeros;
    if ((zeros & 1) && (n % 8 == 3 || n % 8 == 5))
      res = -res;
    if (x % 4 == 3 && n % 4 == 3)
      res = -res;
    uint64_t r = n % x;
    n = x;
    x = r;
  }

  return (n == 1) ? res : 0;
}

/// Selfridge's method: find the first D in 5, -7, 9, -11, ...
/// with Jacobi symbol (D/n) = -1. Returns 0 if n is composite.
///
int64_t findD(uint64_t n)
{
  for (int64_t D = 5; true; D = (D > 0) ? -(D + 2) : -(D - 2))
  {
    int j = jacobi(D, n);

    if (j == -1)
      return D;
    if (j == 0 && (uint64_t) ((D > 0) ? D : -D) % n != 0)
      return 0;

    // There is no such D if n is a perfect square
    if (D == -39)
    {
      uint64_t r = isqrt(n);
      if (r * r == n)
        return 0;
    }
  }
}

/// Strong probable prime test to base 2
void strongTest(const Array<uint64_t, LANES>& n,
                Array<bool, LANES>& isPrp)
{
  Montgomery m[LANES];
  uint64_t d[LANES];
  uint64_t s[LANES];
  uint64_t x[LANES];
  uint64_t allBits = 0;

  for (int i = 0; i < LANES; i++)
  {
    m[i].init(n[i]);
    s[i] = trailingZeros(n[i] - 1);
    d[i] = (n[i] - 1) >> s[i];
    x[i] = m[i].one;
    allBits |= d[i];
  }

  // x = 2^d, leading 0 bits of a shorter d keep x = 1
  for (int j = (int) ilog2(allBits); j >= 0; j--)
  {
    for (int i = 0; i < LANES; i++)
    {
      uint64_t square = m[i].mul(x[i], x[i]);
      uint64_t twice = m[i].add(square, square);
      x[i] = ((d[i] >> j) & 1) ? twice : square;
    }
  }

  for (int i = 0; i < LANES; i++)
  {
    isPrp[i] = x[i] == m[i].one || x[i] == m[i].minusOne;

    for (uint64_t r = 1; r < s[i] && !isPrp[i]; r++)
    {
      x[i] = m[i].mul(x[i], x[i]);
      isPrp[i] = x[i] == m[i].minusOne;
    }
  }
}

/// Strong Lucas probable prime test with P = 1, Q = (1 - D) / 4
void strongLucasTest(const Array<uint64_t, LANES>& n,
                     Array<bool, LANES>& isPrp)
{
  Montgomery m[LANES];
  uint64_t d[LANES];
  uint64_t s[LANES];
  uint64_t Q[LANES];
  uint64_t Qk[LANES];
  // V_k and V_k+1 of the Lucas sequence
  uint64_t v0[LANES];
  uint64_t v1[LANES];
  uint64_t allBits = 0;

  for (int i = 0; i < LANES; i++)
  {
    m[i].init(n[i]);
    int64_t D = findD(n[i]);
    isPrp[i] = D != 0;
    s[i] = trailingZeros(n[i] + 1);
    d[i] = (n[i] + 1) >> s[i];
    Q[i] = m[i].convert((1 - D) / 4);
    Qk[i] = m[i].one;
    v0[i] = m[i].add(m[i].one, m[i].one);
    v1[i] = m[i].one;
    allBits |= d[i];
  }

  // Compute V_d, V_d+1 and Q^d
  for (int j = (int) ilog2(allBits); j >= 0; j--)
  {
    for (int i = 0; i < LANES; i++)
    {
      bool bit = (d[i] >> j) & 1;
      uint64_t x = bit ? v1[i] : v0[i];
      uint64_t Qx = bit ? m[i].mul(Qk[i], Q[i]) : Qk[i];
      uint64_t mixed = m[i].sub(m[i].mul(v0[i], v1[i]), Qk[i]);
      uint64_t square = m[i].sub(m[i].mul(x, x), m[i].add(Qx, Qx));
      v0[i] = bit ? mixed : square;
      v1[i] = bit ? square : mixed;
      Qk[i] = m[i].mul(Qk[i], Qx);
    }
  }

  // n passes if U_d = 0 or V_(d * 2^r) = 0 with r < s.
  // U_d = 0 is equivalent to 2 * V_d+1 = V_d.
  for (int i = 0; i < LANES; i++)
  {
    bool pass = m[i].add(v1[i], v1[i]) == v0[i];

    for (uint64_t r = 0; r < s[i] && !pass; r++)
    {
      pass = v0[i] == 0;
      v0[i] = m[i].sub(m[i].mul(v0[i], v0[i]), m[i].add(Qk[i], Qk[i]));
      Qk[i] = m[i].mul(Qk[i], Qk[i]);
    }

    isPrp[i] = isPrp[i] && pass;
  }
}

/// Candidates waiting to be tested
struct Batch
{
  Array<uint64_t, LANES> n;
  Array<uint64_t*, LANES> word;
  Array<uint64_t, LANES> bit;
  int size = 0;

  void push(uint64_t number, uint64_t* sieveWord, uint64_t sieveBit)
  {
    n[size] = number;
    word[size] = sieveWord;
    bit[size] = sieveBit;
    size++;
  }
};

/// Unset the bits of the composites in batch. If lucas is not null
/// batch is tested to base 2 and the candidates which pass are added
/// to lucas, otherwise batch is tested using the Lucas test.
///
void testBatch(Batch& batch, Batch* lucas)
{
  Array<bool, LANES> isPrp;

  // Unused lanes repeat the first candidate
  for (int i = batch.size; i < LANES; i++)
    batch.n[i] = batch.n[0];

  if (lucas)
    strongTest(batch.n, isPrp);
  else
    strongLucasTest(batch.n, isPrp);

  for (int i = 0; i < batch.size; i++)
  {
    if (!isPrp[i])
      *batch.word[i] &= ~batch.bit[i];
    else if (lucas)
    {
      lucas->push(batch.n[i], batch.word[i], batch.bit[i]);
      if (lucas->size == LANES)
        testBatch(*lucas, nullptr);
    }
  }

  batch.size = 0;
}

} // namespace

namespace primesieve {

void removeComposites(Vector<uint64_t>& sieve,
                      uint64_t low,
                      uint64_t maxSievingPrime)
{
  // Smaller candidates have no prime factor, they are primes
  uint64_t maxSquare = maxSievingPrime * maxSievingPrime;
  uint64_t* words = sieve.data();
  std::size_t size = sieve.size();
  Batch base2;
  Batch lucas;

  for (std::size_t i = 0; i < size; i++, low += 8 * 30)
  {
    uint64_t bits = to_littleendian(words[i]);

    for (; bits != 0; bits &= bits - 1)
    {
      uint64_t bit = bits & (0 - bits);
      uint64_t n = low + bitValues[popcnt64(bit - 1)];

      if (n > maxSquare)
      {
        base2.push(n, &words[i], to_littleendian(bit));
        if (base2.size == LANES)
          testBatch(base2, &lucas);
      }
    }
  }

  if (base2.size > 0)
    testBatch(base2, &lucas);
  if (lucas.size > 0)
    testBatch(lucas, nullptr);
}

} // namespace
