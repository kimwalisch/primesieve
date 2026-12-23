///
/// @file   tiny_intervals.cpp
/// @brief  Test sieving tiny intervals, where primesieve only
///         sieves using small primes and then tests the remaining
///         candidates using the Baillie-PSW primality test.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include <primesieve.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/pmath.hpp>
#include <primesieve/Vector.hpp>

#include <stdint.h>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace primesieve;

/// Composites without small prime factors
const Array<uint64_t, 10> composites =
{
  1194649,                // 1093^2
  12327121,               // 3511^2
  // Strong pseudoprimes to base 2
  9839449621,             // 70141 * 140281
  2003444481781,          // 1000861 * 2001721
  341550071728321,        // 10670053 * 32010157
  20000334701400301,      // 100000837 * 200001673
  3825123056546413051,    // 149491 * 747451 * 34233211
  18398184269211534061ull, // 3033000517 * 6066001033
  18446744030759878681ull, // 4294967291^2
  18446743979220271189ull  // 4294967291 * 4294967279
};

void check(bool OK)
{
  std::cout << "   " << (OK ? "OK" : "ERROR") << "\n";
  if (!OK)
    std::exit(1);
}

int main()
{
  for (uint64_t n : composites)
  {
    uint64_t count = count_primes(n, n);
    std::cout << "count_primes(" << n << ", " << n << ") = " << count;
    check(count == 0);
  }

  // Largest 64-bit prime
  uint64_t max = std::numeric_limits<uint64_t>::max();
  uint64_t prime = max - 58;
  uint64_t count = count_primes(prime, prime);
  std::cout << "count_primes(" << prime << ", " << prime << ") = " << count;
  check(count == 1);
  count = count_primes(prime + 1, max);
  std::cout << "count_primes(" << prime + 1 << ", " << max << ") = " << count;
  check(count == 0);

  // Known number of primes inside [10^n, 10^n + 10^6]
  // for n = 17, 18 and 19
  uint64_t pow10 = (uint64_t) 1e17;
  for (uint64_t knownCount : { 25463, 24280, 23069 })
  {
    count = count_primes(pow10, pow10 + 1000000);
    std::cout << "count_primes(" << pow10 << ", " << pow10 + 1000000 << ") = " << count;
    check(count == knownCount);
    pow10 *= 10;
  }

  // Compare tiny intervals with a long interval which
  // is sieved using the sieve of Eratosthenes.
  for (uint64_t x : { (uint64_t) 1e12, (uint64_t) 1e14, (uint64_t) 1e16 })
  {
    uint64_t longStop = x + isqrt(x) / 10;
    std::vector<uint64_t> primes;
    generate_primes(x, longStop, &primes);

    for (uint64_t dist : { 0, 100, 1000, 4000 })
    {
      for (uint64_t start = x; start + dist <= longStop; start += longStop / 7 - x / 7 + 1)
      {
        uint64_t stop = start + dist;
        auto first = std::lower_bound(primes.begin(), primes.end(), start);
        auto last = std::upper_bound(primes.begin(), primes.end(), stop);
        std::vector<uint64_t> expected(first, last);
        uint64_t twins = 0;

        for (std::size_t i = 1; i < expected.size(); i++)
          twins += (expected[i] - expected[i - 1] == 2);

        std::vector<uint64_t> result;
        generate_primes(start, stop, &result);
        std::cout << "Primes inside [" << start << ", " << stop << "]: " << result.size();
        check(result == expected &&
              count_primes(start, stop) == expected.size() &&
              count_twins(start, stop) == twins);
      }
    }

    // next_prime() & prev_prime() with a stop hint
    std::size_t i = primes.size() / 2;
    primesieve::iterator it(primes[i], primes[i] + 1000);
    std::size_t j = i;
    for (; j < i + 20; j++)
      if (it.next_prime() != primes[j])
        break;
    std::cout << "next_prime() from " << primes[i];
    check(j == i + 20);

    it.jump_to(primes[i], primes[i] - 1000);
    for (j = i; j > i - 20; j--)
      if (it.prev_prime() != primes[j])
        break;
    std::cout << "prev_prime() from " << primes[i];
    check(j == i - 20);

    // Without a stop hint next_prime() & prev_prime() first sieve
    // tiny intervals and then switch to long sieving distances
    it.jump_to(x);
    for (j = 0; j < primes.size(); j++)
      if (it.next_prime() != primes[j])
        break;
    std::cout << "next_prime() from " << x << " without stop hint";
    check(j == primes.size());

    it.jump_to(longStop);
    for (j = primes.size(); j > 0; j--)
      if (it.prev_prime() != primes[j - 1])
        break;
    std::cout << "prev_prime() from " << longStop << " without stop hint";
    check(j == 0);

    // Change direction while sieving tiny intervals
    it.jump_to(x);
    bool OK = it.next_prime() == primes[0];
    j = 0;

    for (std::size_t steps : { 10, 30, 100, 300, 1000 })
    {
      for (std::size_t k = 0; k < steps; k++)
        OK &= it.next_prime() == primes[++j];
      for (std::size_t k = 0; k < steps / 2; k++)
        OK &= it.prev_prime() == primes[--j];
    }

    std::cout << "next_prime() & prev_prime() from " << x;
    check(OK);
  }

  std::cout << std::endl;
  std::cout << "All tests passed successfully!" << std::endl;

  return 0;
}
