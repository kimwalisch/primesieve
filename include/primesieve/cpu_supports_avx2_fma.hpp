///
/// @file  cpu_supports_avx2_fma.hpp
/// @brief Detect if the x86 CPU supports AVX2 and FMA.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef CPU_SUPPORTS_AVX2_FMA_HPP
#define CPU_SUPPORTS_AVX2_FMA_HPP

namespace primesieve {

bool has_avx2_fma();

} // namespace

namespace {

/// Initialized at startup
const bool cpu_supports_avx2_fma = primesieve::has_avx2_fma();

} // namespace

#endif
