# primesieve C++ classes overview

* **PrimeSieve** is a high level class that coordinates prime sieving.
  It is used for printing and counting primes and for computing the nth
  prime. PrimeSieve's main method is ```PrimeSieve::sieve(start, stop)```
  which sieves the primes inside the interval [start, stop]. This class
  is mainly used by the primesieve command-line app.

* **ParallelSieve** launches multiple threads using ```std::async```
  and each thread sieves a part of the interval [start, stop] using a
  PrimeSieve object. At the end all partial results are combined to get
  the final result. This class is mainly used by the primesieve
  command-line app.

* **Erat** is an implementation of the segmented sieve of Eratosthenes
  using a bit array with 30 numbers per byte, each byte of the sieve array
  holds the 8 offsets ```k = { 7, 11, 13, 17, 19, 23, 29, 31 }```.
  Its main methods are ```addSievingPrime(prime)``` which is called
  consecutively for all primes ≤ sqrt(n) and ```sieveSegment()``` which
  sieves the next segment. If the sieving distance is tiny only small
  sieving primes are used and ```sieveSegment()``` removes the remaining
  composites using BailliePSW. Erat uses the EratSmall, EratMedium and
  EratBig classes to cross-off multiples.

* **EratSmall** crosses off the multiples of small sieving primes in
  L1-sized chunks using a modulo 30 wheel. Its sieving primes are aligned,
  i.e. they always start at the first multiple of a wheel turn
  ```prime * (30 * t + 7)```, and they are stored in one bucket list per
  residue class (prime % 30). Hence the bit masks and offsets of a wheel
  turn are compile-time constants. Each loop iteration crosses off a full
  wheel turn of 8 multiples with a single bounds check and there is no
  tail loop. The last wheel turn may cross off multiples in the overflow
  area after the sieve array, which Erat::mergeOverflow() merges into the
  next segment.

* **EratMedium** crosses off the multiples of medium sieving primes.
  Its sieving primes ≤ sieve size / 2 are aligned (like in EratSmall)
  and stored in one bucket list per residue class. Larger sieving primes
  are stored in a separate bucket list and crossed off using a
  table-driven modulo 30 wheel with one bounds check per 8 multiples
  and an unrolled tail that checks each remaining multiple.

* **EratBig** is a segmented sieve of Eratosthenes algorithm with Tomás
  Oliveira's improvement for big sieving primes
  [[1]](https://github.com/kimwalisch/primesieve/tree/master/src#references)
  and a modulo 210 wheel that skips multiples of 2, 3, 5 and 7. The
  wheel is implemented using the precomputed ```wheel210``` lookup table.
  EratBig is optimized for big sieving primes that have very few
  multiples per segment.

* **MemoryPool** is used to reduce the number of memory allocations in
  ```EratSmall```, ```EratMedium``` and ```EratBig```. Each bucket holds
  about 1000 sieving primes. Whenever the ```EratSmall```,
  ```EratMedium``` and ```EratBig``` algorithms run out of buckets for
  storing sieving primes they request a new bucket from the MemoryPool.
  The MemoryPool has a stock of buckets and only when there are no more
  buckets in the stock the MemoryPool will allocate new buckets.

* **PreSieve** is used to pre-sieve multiples of small primes ≤ 163 to speed
  up the sieve of Eratosthenes. The ```PreSieveTables.hpp``` header contains
  16 static lookup tables which have been sieved using the primes ≤ 163. The
  total size of all pre-sieve lookup tables is about 123 kilobytes. Whilst
  sieving, we perform a bitwise AND of the pre-sieve lookup tables and store
  the result in the sieve array. Pre-sieving provides a speedup of up to 30%
  when sieving the primes < 10^10.

* **BailliePSW** removes the composites from a sieve array using the
  Baillie-PSW primality test, which is exact for numbers < 2^64. It tests
  multiple candidates at once: the scalar code interleaves 4 candidates (8 on
  64-bit ARM), the AVX512 IFMA and AVX2 kernels (```BailliePSW_x86_*.hpp```)
  test up to 32 candidates and the NEON kernel (```BailliePSW_arm_neon.hpp```)
  tests 16 candidates using SIMD. On ARM CPUs with SVE, candidates ≥ 2^50 are
  tested using SVE and scalar code (```BailliePSW_arm_sve.hpp```). The scalar
  Montgomery arithmetic is in ```Montgomery.hpp```.

* **SievingPrimes** is used to generate the sieving primes ≤ sqrt(stop),
  or fewer if the sieving distance is tiny.
  SievingPrimes is used by the CountPrintPrimes and PrimeGenerator classes.

* **CountPrintPrimes** is used for counting primes and for printing
  primes to stdout. After a segment has been sieved (using Erat)
  CountPrintPrimes is used to reconstruct primes and prime k-tuplets
  from 1 bits of the sieve array. This class is mainly used by the
  primesieve command-line app.

* **PrimeGenerator** is derived from Erat. ```primesieve::iterator``` uses
  PrimeGenerator under the hood: PrimeGenerator generates a few primes
  and stores them in a vector, next ```primesieve::iterator``` iterates over
  the vector and returns the primes. When there are no more primes left
  in the vector PrimeGenerator generates new primes.

* **primesieve::iterator** allows to easily iterate over primes. It
  provides ```next_prime()``` and ```prev_prime()``` methods.
  ```primesieve::iterator``` is also used for storing primes in a vector
  or an array.

* **CpuInfo** is used to get the CPU's L1 and L2 cache sizes. The
  best prime sieving performance is achieved using a sieve array
  size that matches the CPU's L1 or L2 cache size (depending on the
  CPU type).

* **Wheel** factorization is used to skip multiples of small primes ≤ 7
  to speed up the sieve of Eratosthenes. The Wheel class is used to
  initialize sieving primes i.e. ```Wheel::addSievingPrime()```
  calculates the first multiple ≥ start of each sieving prime and the
  position within the sieve array of that multiple.
  The EratSmall, EratMedium and EratBig classes are derived from Wheel.

# References

1. Tomás Oliveira e Silva, "Fast implementation of the segmented
   sieve of Eratosthenes", 2002. <br/>
   http://www.ieeta.pt/~tos/software/prime_sieve.html
