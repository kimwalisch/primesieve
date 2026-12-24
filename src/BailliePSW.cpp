///
/// @file   BailliePSW.cpp
/// @brief  Baillie-PSW primality test: a strong probable prime test
///         to base 2 followed by a strong Lucas probable prime test
///         using Selfridge's parameters. There is no composite
///         < 2^64 that passes both tests, this has been verified
///         using Jan Feitsma's table of base-2 pseudoprimes.
///
///         Multiple candidates are tested at once: using interleaved
///         scalar code, or using AVX512 IFMA, AVX2, ARM NEON or ARM
///         SVE if the CPU supports these instruction sets.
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
#include "Montgomery.hpp"

#include <primesieve/cpu_arch_macros.hpp>
#include <primesieve/forward.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>
#include <primesieve/popcnt.hpp>
#include <primesieve/util.hpp>

#include <stdint.h>
#include <algorithm>
#include <cstddef>

#if defined(ENABLE_AVX512_IFMA)
  #include "BailliePSW_x86_avx512.hpp"
  #define BAILLIEPSW_DEFAULT_TEST Avx512Test
#elif defined(ENABLE_AVX2_FMA)
  #include "BailliePSW_x86_avx2.hpp"
  #define BAILLIEPSW_DEFAULT_TEST Avx2Test
#elif defined(ENABLE_ARM_NEON)
  #include "BailliePSW_arm_neon.hpp"
  #define BAILLIEPSW_DEFAULT_TEST NeonTest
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

#if defined(ENABLE_ARM_SVE)
  #include "BailliePSW_arm_sve.hpp"
#elif defined(ENABLE_MULTIARCH_ARM_SVE)
  #include <primesieve/cpu_supports_arm_sve.hpp>
  #include "BailliePSW_arm_sve.hpp"
#endif

namespace {

using namespace primesieve;

/// Number of candidates that are tested simultaneously. Each modular
/// multiplication depends on the previous one, hence interleaving
/// independent candidates makes use of the CPU's parallelism. See
/// P. Fortin et al., High performance SIMD modular arithmetic for
/// polynomial evaluation (2021): https://arxiv.org/abs/2004.11571
/// The loops over the lanes are unrolled by hand. 64-bit ARM has
/// many registers and uses 8 lanes, 1.1x to 1.35x faster than 4
/// lanes on Neoverse V3.
///
#if defined(__aarch64__)
  #define BAILLIEPSW_LANES 8
#else
  #define BAILLIEPSW_LANES 4
#endif

constexpr int LANES = BAILLIEPSW_LANES;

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

/// Step of the base-2 test: x = x^2 * 2^bit
ALWAYS_INLINE void strongStep(const Montgomery& m,
                              bool bit,
                              uint64_t& x)
{
  uint64_t square = m.mul(x, x);
  uint64_t twice = m.add(square, square);
  x = bit ? twice : square;
}

/// Step of the Montgomery ladder, from (v0, v1) = (V_k, V_k+1)
/// to (V_2k, V_2k+1) or, if bit is set, to (V_2k+1, V_2k+2)
ALWAYS_INLINE void lucasStep(const Montgomery& m,
                             bool bit,
                             uint64_t P,
                             uint64_t two,
                             uint64_t& v0,
                             uint64_t& v1)
{
  uint64_t x = bit ? v1 : v0;
  uint64_t mixed = m.sub(m.mul(v0, v1), P);
  uint64_t square = m.sub(m.mul(x, x), two);
  v0 = bit ? mixed : square;
  v1 = bit ? square : mixed;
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
    strongStep(m[0], (d[0] >> j) & 1, x[0]);
    strongStep(m[1], (d[1] >> j) & 1, x[1]);
    strongStep(m[2], (d[2] >> j) & 1, x[2]);
    strongStep(m[3], (d[3] >> j) & 1, x[3]);

#if BAILLIEPSW_LANES == 8
    strongStep(m[4], (d[4] >> j) & 1, x[4]);
    strongStep(m[5], (d[5] >> j) & 1, x[5]);
    strongStep(m[6], (d[6] >> j) & 1, x[6]);
    strongStep(m[7], (d[7] >> j) & 1, x[7]);
#endif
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
    lucasStep(m[0], (d[0] >> j) & 1, P[0], two[0], v0[0], v1[0]);
    lucasStep(m[1], (d[1] >> j) & 1, P[1], two[1], v0[1], v1[1]);
    lucasStep(m[2], (d[2] >> j) & 1, P[2], two[2], v0[2], v1[2]);
    lucasStep(m[3], (d[3] >> j) & 1, P[3], two[3], v0[3], v1[3]);

#if BAILLIEPSW_LANES == 8
    lucasStep(m[4], (d[4] >> j) & 1, P[4], two[4], v0[4], v1[4]);
    lucasStep(m[5], (d[5] >> j) & 1, P[5], two[5], v0[5], v1[5]);
    lucasStep(m[6], (d[6] >> j) & 1, P[6], two[6], v0[6], v1[6]);
    lucasStep(m[7], (d[7] >> j) & 1, P[7], two[7], v0[7], v1[7]);
#endif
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
    defined(ENABLE_MULTIARCH_AVX2_FMA) || \
    defined(ENABLE_ARM_NEON)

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
    else if (radixBits == 64)
    {
      m.init(n[i]);
      c.inverse[i] = m.inverse;
    }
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

#if defined(ENABLE_AVX2_FMA) || \
    defined(ENABLE_MULTIARCH_AVX2_FMA) || \
    defined(ENABLE_ARM_NEON)

/// The SIMD kernels for n < 2^50 test batches with larger
/// numbers using the scalar code
uint64_t testScalar(const uint64_t* n, int size, bool isBase2)
{
  uint64_t result = 0;
  for (int i = 0; i < size; i += ScalarTest::LANES)
    result |= ScalarTest::test(&n[i], ScalarTest::LANES, isBase2) << i;
  return result;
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
      return testScalar(n, size, isBase2);

    SimdCandidates c;
    uint64_t valid = initCandidates(c, n, vecs * 4, isBase2, 0);
    return valid & strongTests_x86_avx2(c, vecs, isBase2);
  }
};

#endif

#if defined(ENABLE_ARM_NEON)

/// 16 candidates < 2^50 are tested at once using NEON
struct NeonTest
{
  static constexpr int LANES = 16;

  static uint64_t test(const uint64_t* n, int size, bool isBase2)
  {
    // Like AVX2, NEON requires n < 2^50 and if the CPU
    // does not round to nearest it requires n < 2^49
    uint64_t limit = isRoundingToNearest_arm_neon() ? 1ull << 50 : 1ull << 49;

    if (*std::max_element(n, n + LANES) >= limit)
      return testScalar(n, size, isBase2);

    SimdCandidates c;
    uint64_t valid = initCandidates(c, n, LANES, isBase2, 0);

    if (isBase2)
      return valid & strongTest_arm_neon(c);
    else
      return valid & strongLucasTest_arm_neon(c);
  }
};

#endif

#if defined(ENABLE_ARM_SVE) || \
    defined(ENABLE_MULTIARCH_ARM_SVE)

/// 18 candidates are tested at once using SVE and scalar code
struct SveTest
{
  static constexpr int LANES = SVE_TEST_LANES;

  static uint64_t test(const uint64_t* n, int /* size */, bool isBase2)
  {
    SimdCandidates c;
    uint64_t valid = initCandidates(c, n, LANES, isBase2, 64);
    uint64_t maxN = *std::max_element(n, n + LANES);
    return valid & strongTests_arm_sve(c, maxN, isBase2);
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

  // NEON tests n < 2^50, on Neoverse V3 it is slightly faster than
  // SVE there. Larger n are tested using SVE, which is 1.25x to 1.9x
  // faster than the scalar code that NeonTest uses for them.
#if defined(ENABLE_ARM_SVE)
  if (low >= (1ull << 50))
  {
    testCandidates<SveTest>(sieve, low, maxSievingPrime);
    return;
  }
#elif defined(ENABLE_MULTIARCH_ARM_SVE)
  if (low >= (1ull << 50) &&
      cpu_supports_sve)
  {
    testCandidates<SveTest>(sieve, low, maxSievingPrime);
    return;
  }
#endif

  testCandidates<BAILLIEPSW_DEFAULT_TEST>(sieve, low, maxSievingPrime);
}

} // namespace
