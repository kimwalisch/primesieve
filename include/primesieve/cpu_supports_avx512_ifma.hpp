///
/// @file  cpu_supports_avx512_ifma.hpp
/// @brief Detect if the x86 CPU supports AVX512 IFMA.
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef CPU_SUPPORTS_AVX512_IFMA_HPP
#define CPU_SUPPORTS_AVX512_IFMA_HPP

namespace primesieve {

bool has_avx512_ifma();

} // namespace

namespace {

/// Initialized at startup
const bool cpu_supports_avx512_ifma = primesieve::has_avx512_ifma();

} // namespace

#endif
