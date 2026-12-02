///
/// @file   MemoryPool.cpp
/// @brief  MemoryPool supplies EratSmall, EratMedium and EratBig
///         with buckets for storing sieving primes. It reuses freed
///         buckets and allocates a new batch when its stock is empty.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#include "MemoryPool.hpp"
#include "Bucket.hpp"

#include <primesieve/config.hpp>
#include <primesieve/macros.hpp>
#include <primesieve/Vector.hpp>
#include <primesieve/primesieve_error.hpp>

#include <stdint.h>
#include <algorithm>
#include <memory>

namespace primesieve {

void MemoryPool::updateAllocCount()
{
  if (memory_.capacity() == 0)
  {
    // Avoid early reallocations of the vector
    // that tracks memory blocks.
    memory_.reserve(64);
  }

  // Sieving up to 10^10 usually needs <= 32 buckets:
  // about 10 each for EratSmall, SievingPrimes' EratSmall
  // and EratMedium, plus a few when multi-threading.
  // Hence the first 3 allocations provide 10, 10 and 12
  // buckets, then we grow by 1/8 of the total. Each
  // allocation includes one extra bucket for alignment.
  std::size_t minCount = (memory_.size() == 2) ? 12 : 10;
  std::size_t growth = totalCount_ / 8;
  std::size_t maxCount = config::MAX_ALLOC_BYTES / sizeof(Bucket);

  count_ = std::max(minCount, growth) + 1;
  count_ = std::min(count_, maxCount);
}

void MemoryPool::allocateBuckets()
{
  updateAllocCount();

  // Allocate a large chunk of memory
  std::size_t bytes = count_ * sizeof(Bucket);
  memory_.emplace_back(bytes);
  void* ptr = (void*) memory_.back().data();

  // Align pointer address to sizeof(Bucket)
  if_unlikely(!std::align(sizeof(Bucket), sizeof(Bucket), ptr, bytes))
    throw primesieve_error("MemoryPool: failed to align memory!");

  count_ = bytes / sizeof(Bucket);
  totalCount_ += count_;
  initBuckets(ptr);
}

void MemoryPool::initBuckets(void* alignedPtr)
{
  Bucket* buckets = (Bucket*) alignedPtr;

  if_unlikely(uintptr_t(buckets) % sizeof(Bucket) != 0)
    throw primesieve_error("MemoryPool: failed to align memory!");
  if_unlikely(count_ < 8)
    throw primesieve_error("MemoryPool: insufficient buckets allocated!");

  // Start lifetime of each Bucket object using placement new.
  // * new (ptr) Bucket(); -> starts lifetime, zero-initializes members.
  // * new (ptr) Bucket;   -> starts lifetime, members are left uninitialized.
  // Hence, the compiler will optimize away this loop.
  for (std::size_t i = 0; i < count_; i++)
    new (&buckets[i]) Bucket;

  for (std::size_t i = 0; i < count_ - 1; i++)
  {
    buckets[i].reset();
    buckets[i].setNext(&buckets[i + 1]);
  }

  buckets[count_ - 1].reset();
  buckets[count_ - 1].setNext(nullptr);
  stock_ = buckets;
}

void MemoryPool::addBucket(SievingPrime*& sievingPrime)
{
  if (!stock_)
    allocateBuckets();

  Bucket* bucket = stock_;
  stock_ = stock_->next();
  bucket->setNext(nullptr);

  // In case we add a bucket to the front of a
  // non empty bucket list we need to set the
  // next pointer of the new bucket to the bucket
  // that was previously at the front of the list.
  if (sievingPrime)
  {
    Bucket* old = Bucket::get(sievingPrime);
    old->setEnd(sievingPrime);
    bucket->setNext(old);
  }

  sievingPrime = bucket->begin();
}

void MemoryPool::freeBucket(Bucket* bucket)
{
  bucket->reset();
  bucket->setNext(stock_);
  stock_ = bucket;
}

} // namespace
