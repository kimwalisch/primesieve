///
/// @file   BailliePSW.cpp
/// @brief  Baillie-PSW primality test: a strong probable prime test
///         to base 2 followed by a strong Lucas probable prime test
///         using Selfridge's parameters. There is no composite
///         < 2^64 that passes both tests, this has been verified
///         using Jan Feitsma's table of base-2 pseudoprimes.
///
///         Multiple candidates are tested at once: using interleaved
///         scalar code, or using AVX512 IFMA or AVX2 if the CPU
///         supports these instruction sets.
///
///         R. Baillie and S. Wagstaff, Lucas pseudoprimes (1980):
///         https://doi.org/10.2307/2006406
///         C. Pomerance, J. Selfridge and S. Wagstaff, The
///         pseudoprimes to 25 * 10^9 (1980):
///         https://doi.org/10.1090/S0025-5718-1980-0572872-7
///         R. Baillie, A. Fiori and S. Wagstaff, Strengthening the
///         Baillie-PSW primality test (2021):
///         https://arxiv.org/abs/2006.14425
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "BailliePSW.hpp"

#include <primesieve/cpu_arch_macros.hpp>
#include <primesieve/forward.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>
#include <primesieve/popcnt.hpp>
#include <primesieve/util.hpp>

#include <stdint.h>
#include <algorithm>
#include <cstddef>

#if !defined(__SIZEOF_INT128__) && \
     defined(_MSC_VER) && \
    (defined(_M_X64) || \
     defined(_M_ARM64))
  #include <intrin.h>
  #define HAS_UMULH
#endif

#if defined(ENABLE_AVX512_IFMA)
  #include "BailliePSW_x86_avx512.hpp"
  #define BAILLIEPSW_DEFAULT_TEST Avx512Test
#elif defined(ENABLE_AVX2_FMA)
  #include "BailliePSW_x86_avx2.hpp"
  #define BAILLIEPSW_DEFAULT_TEST Avx2Test
#else
  #define BAILLIEPSW_DEFAULT_TEST ScalarTest
#endif

#if defined(ENABLE_MULTIARCH_AVX512_IFMA)
  #include <primesieve/cpu_supports_avx512_ifma.hpp>
  #include "BailliePSW_x86_avx512.hpp"
#endif

#if defined(ENABLE_MULTIARCH_AVX2_FMA)
  #include <primesieve/cpu_supports_avx2_fma.hpp>
  #include "BailliePSW_x86_avx2.hpp"
#endif

namespace {

using namespace primesieve;

/// Number of candidates that are tested simultaneously. Each modular
/// multiplication depends on the previous one, hence interleaving
/// independent candidates makes use of the CPU's parallelism. See
/// P. Fortin et al., High performance SIMD modular arithmetic for
/// polynomial evaluation (2021): https://arxiv.org/abs/2004.11571
///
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

/// Montgomery arithmetic modulo an odd n < 2^64, see
/// P. L. Montgomery, Modular multiplication without trial
/// division (1985):
/// https://doi.org/10.1090/S0025-5718-1985-0777282-X
///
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
    // See J. Hurchalla: https://arxiv.org/abs/2204.04342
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

  /// The Montgomery reduction subtracts the high half of m * n,
  /// hence there is no carry from the low halves. This is the
  /// reduction of G. Seiler (2018), here with results in [0, n):
  /// https://eprint.iacr.org/2018/039
  ///
  ALWAYS_INLINE uint64_t mul(uint64_t a, uint64_t b) const
  {
#if defined(__SIZEOF_INT128__)
    // A single 128-bit product is faster than
    // computing its two halves separately
    __uint128_t ab = (__uint128_t) a * b;
    uint64_t high = (uint64_t) (ab >> 64);
    uint64_t m = (uint64_t) ab * inverse;
#else
    uint64_t high = mulhi64(a, b);
    uint64_t m = a * b * inverse;
#endif
    uint64_t mnHigh = mulhi64(m, n);
    uint64_t res = high - mnHigh;
    return (high < mnHigh) ? res + n : res;
  }

  /// Montgomery form of 1/x for a small x != 0,
  /// returns 0 if x and n are not coprime.
  uint64_t reciprocal(int64_t x) const
  {
    uint64_t q = (x < 0) ? -x : x;
    uint64_t r = n % q;

    // (one + k * n) / q with k < q such that it is an integer
    for (uint64_t k = 0; k < q; k++)
    {
      uint64_t rem = one % q + k * r;

      if (rem % q == 0)
      {
        uint64_t res = one / q + k * (n / q) + rem / q;
        return (x < 0) ? n - res : res;
      }
    }

    return 0;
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
/// n must not have any prime factor <= 17.
/// This is method A of Baillie and Wagstaff (1980).
///
int64_t findD(uint64_t n)
{
  // (D/n) = (n/|D|) as D = 1 (mod 4). Hence for small |D| bit
  // n % |D| of a constant tells whether (D/n) = -1. D = 9
  // is skipped since (9/n) is never -1.
  if ((0x0c >> (n % 5)) & 1)
    return 5;
  if ((0x68 >> (n % 7)) & 1)
    return -7;
  if ((0x5c4 >> (n % 11)) & 1)
    return -11;
  if ((0x9e4 >> (n % 13)) & 1)
    return 13;
  if ((0x6880 >> (n % 15)) & 1)
    return -15;
  if ((0x5ce8 >> (n % 17)) & 1)
    return 17;

  for (int64_t D = -19; true; D = (D > 0) ? -(D + 2) : -(D - 2))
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

/// Strong probable prime test to base 2 of LANES numbers,
/// returns a bit mask of the numbers which pass.
///
uint64_t strongTest(const uint64_t* n)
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

  uint64_t result = 0;

  for (int i = 0; i < LANES; i++)
  {
    bool pass = x[i] == m[i].one || x[i] == m[i].minusOne;

    for (uint64_t r = 1; r < s[i] && !pass; r++)
    {
      x[i] = m[i].mul(x[i], x[i]);
      pass = x[i] == m[i].minusOne;
    }

    result |= (uint64_t) pass << i;
  }

  return result;
}

/// Strong Lucas probable prime test with P = 1, Q = (1 - D) / 4.
/// If alpha and beta are the roots of x^2 - x + Q then V_2k / Q^k
/// = (alpha/beta)^k + (beta/alpha)^k. This is V_k of the sequence
/// with P = alpha/beta + beta/alpha = 1/Q - 2 and Q = 1, which is
/// cheaper to compute.
///
uint64_t strongLucasTest(const uint64_t* n)
{
  Montgomery m[LANES];
  uint64_t d[LANES];
  uint64_t s[LANES];
  uint64_t P[LANES];
  uint64_t two[LANES];
  // V_k and V_k+1 of the Lucas sequence with Q = 1
  uint64_t v0[LANES];
  uint64_t v1[LANES];
  uint64_t valid = 0;
  uint64_t allBits = 0;

  for (int i = 0; i < LANES; i++)
  {
    m[i].init(n[i]);
    int64_t D = findD(n[i]);
    uint64_t invQ = (D != 0) ? m[i].reciprocal((1 - D) / 4) : 0;
    valid |= (uint64_t) (invQ != 0) << i;
    s[i] = trailingZeros(n[i] + 1);
    d[i] = (n[i] + 1) >> s[i];
    two[i] = m[i].add(m[i].one, m[i].one);
    P[i] = m[i].sub(invQ, two[i]);
    v0[i] = two[i];
    v1[i] = P[i];
    allBits |= d[i];
  }

  // Montgomery ladder: (v0, v1) = (V_k, V_k+1), k = 0..d
  // P. L. Montgomery (1987):
  // https://doi.org/10.1090/S0025-5718-1987-0866113-7
  for (int j = (int) ilog2(allBits); j >= 0; j--)
  {
    for (int i = 0; i < LANES; i++)
    {
      bool bit = (d[i] >> j) & 1;
      uint64_t x = bit ? v1[i] : v0[i];
      uint64_t mixed = m[i].sub(m[i].mul(v0[i], v1[i]), P[i]);
      uint64_t square = m[i].sub(m[i].mul(x, x), two[i]);
      v0[i] = bit ? mixed : square;
      v1[i] = bit ? square : mixed;
    }
  }

  uint64_t result = 0;

  for (int i = 0; i < LANES; i++)
  {
    // U_d = 0 or V_d = 0 of the sequence with P = 1
    uint64_t minusTwo = m[i].sub(0, two[i]);
    uint64_t minusP = m[i].sub(0, P[i]);
    bool pass = (v0[i] == two[i] && v1[i] == P[i]) ||
                (v0[i] == minusTwo && v1[i] == minusP);

    // V_(d * 2^r) = 0 with 0 < r < s
    for (uint64_t r = 1; r < s[i] && !pass; r++)
    {
      pass = v0[i] == 0;
      v0[i] = m[i].sub(m[i].mul(v0[i], v0[i]), two[i]);
    }

    result |= (uint64_t) pass << i;
  }

  return result & valid;
}

/// Each test has a static test(n, size, isBase2) method which
/// runs the base-2 test or the Lucas test on n[0, size) and returns
/// a bit mask of the numbers which pass. n must have LANES elements.
///
struct ScalarTest
{
  static constexpr int LANES = ::LANES;

  static uint64_t test(const uint64_t* n, int /* size */, bool isBase2)
  {
    return isBase2 ? strongTest(n) : strongLucasTest(n);
  }
};

#if defined(ENABLE_AVX512_IFMA) || \
    defined(ENABLE_AVX2_FMA) || \
    defined(ENABLE_MULTIARCH_AVX512_IFMA) || \
    defined(ENABLE_MULTIARCH_AVX2_FMA)

/// Scalar part of the SIMD tests. The kernel uses Montgomery
/// arithmetic with R = 2^radixBits, radixBits = 0 means ordinary
/// modular arithmetic. Returns a bit mask of the candidates which
/// may be prime.
///
uint64_t initCandidates(SimdCandidates& c,
                        const uint64_t* n,
                        int lanes,
                        bool isBase2,
                        int radixBits)
{
  uint64_t valid = 0;
  uint64_t allBits = 0;
  uint64_t maxS = 0;

  for (int i = 0; i < lanes; i++)
  {
    // m.one = R mod n of the kernel's arithmetic
    Montgomery m;
    m.n = n[i];
    m.one = 1;

    if (radixBits == 52)
      m.one = (1ull << 52) % n[i];
    else if (radixBits == 104)
    {
      // 2^104 = 2^64 * 2^40, m.one = 2^64 mod n
      m.init(n[i]);
      uint64_t x = m.one;
      for (int j = 0; j < 10; j++)
        x = m.add(x, x);
      x = m.mul(x, x);
      m.one = m.mul(x, x);
    }

    uint64_t number = isBase2 ? n[i] - 1 : n[i] + 1;
    c.n[i] = n[i];
    c.s[i] = trailingZeros(number);
    c.d[i] = number >> c.s[i];
    allBits |= c.d[i];
    maxS = std::max(maxS, c.s[i]);

    if (isBase2)
    {
      c.a[i] = m.one;
      valid |= 1ull << i;
    }
    else
    {
      int64_t D = findD(n[i]);
      uint64_t invQ = (D != 0) ? m.reciprocal((1 - D) / 4) : 0;
      c.a[i] = m.add(m.one, m.one);
      c.b[i] = m.sub(invQ, c.a[i]);
      valid |= (uint64_t) (invQ != 0) << i;
    }
  }

  c.allBits = allBits;
  c.maxS = maxS;

  return valid;
}

#endif

#if defined(ENABLE_AVX512_IFMA) || \
    defined(ENABLE_MULTIARCH_AVX512_IFMA)

/// 32 candidates are tested at once using AVX512 IFMA
struct Avx512Test
{
  static constexpr int LANES = SimdCandidates::SIZE;

  static uint64_t test(const uint64_t* n, int size, bool isBase2)
  {
    // Only use as many vectors as needed
    int vecs = (size + 7) / 8;
    uint64_t maxN = *std::max_element(n, n + vecs * 8);
    int radixBits = (maxN < (1ull << 52)) ? 52 : 104;

    SimdCandidates c;
    uint64_t valid = initCandidates(c, n, vecs * 8, isBase2, radixBits);
    return valid & strongTests_x86_avx512(c, vecs, maxN, isBase2);
  }
};

#endif

#if defined(ENABLE_AVX2_FMA) || \
    defined(ENABLE_MULTIARCH_AVX2_FMA)

/// 32 candidates < 2^50 are tested at once using AVX2 & FMA
struct Avx2Test
{
  static constexpr int LANES = SimdCandidates::SIZE;

  static uint64_t test(const uint64_t* n, int size, bool isBase2)
  {
    int vecs = (size + 3) / 4;

    // The AVX2 kernels require n < 2^50 and if the CPU
    // does not round to nearest they require n < 2^49
    uint64_t limit = isRoundingToNearest_x86_avx2() ? 1ull << 50 : 1ull << 49;

    if (*std::max_element(n, n + vecs * 4) >= limit)
    {
      uint64_t result = 0;
      for (int i = 0; i < size; i += ScalarTest::LANES)
        result |= ScalarTest::test(&n[i], ScalarTest::LANES, isBase2) << i;
      return result;
    }

    SimdCandidates c;
    uint64_t valid = initCandidates(c, n, vecs * 4, isBase2, 0);
    return valid & strongTests_x86_avx2(c, vecs, isBase2);
  }
};

#endif

/// Candidates waiting to be tested
template <int SIZE>
struct Batch
{
  Array<uint64_t, SIZE> n;
  Array<uint64_t*, SIZE> word;
  Array<uint64_t, SIZE> bit;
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
template <typename Test>
void testBatch(Batch<Test::LANES>& batch,
               Batch<Test::LANES>* lucas)
{
  // Unused lanes repeat the first candidate
  for (int i = batch.size; i < Test::LANES; i++)
    batch.n[i] = batch.n[0];

  uint64_t isPrp = Test::test(batch.n.data(), batch.size, lucas != nullptr);

  for (int i = 0; i < batch.size; i++)
  {
    if (!((isPrp >> i) & 1))
      *batch.word[i] &= ~batch.bit[i];
    else if (lucas)
    {
      lucas->push(batch.n[i], batch.word[i], batch.bit[i]);
      if (lucas->size == Test::LANES)
        testBatch<Test>(*lucas, nullptr);
    }
  }

  batch.size = 0;
}

template <typename Test>
void testCandidates(Vector<uint64_t>& sieve,
                    uint64_t low,
                    uint64_t maxSievingPrime)
{
  // Smaller candidates have no prime factor, they are primes
  uint64_t maxSquare = maxSievingPrime * maxSievingPrime;
  uint64_t* words = sieve.data();
  std::size_t size = sieve.size();
  Batch<Test::LANES> base2;
  Batch<Test::LANES> lucas;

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
        if (base2.size == Test::LANES)
          testBatch<Test>(base2, &lucas);
      }
    }
  }

  if (base2.size > 0)
    testBatch<Test>(base2, &lucas);
  if (lucas.size > 0)
    testBatch<Test>(lucas, nullptr);
}

} // namespace

namespace primesieve {

void removeComposites(Vector<uint64_t>& sieve,
                      uint64_t low,
                      uint64_t maxSievingPrime)
{
  // findD() requires candidates without prime factors <= 17
  ASSERT(maxSievingPrime >= 17);

#if defined(ENABLE_MULTIARCH_AVX512_IFMA)
  if (cpu_supports_avx512_ifma)
  {
    testCandidates<Avx512Test>(sieve, low, maxSievingPrime);
    return;
  }
#endif

#if defined(ENABLE_MULTIARCH_AVX2_FMA)
  if (cpu_supports_avx2_fma)
  {
    testCandidates<Avx2Test>(sieve, low, maxSievingPrime);
    return;
  }
#endif

  testCandidates<BAILLIEPSW_DEFAULT_TEST>(sieve, low, maxSievingPrime);
}

} // namespace
