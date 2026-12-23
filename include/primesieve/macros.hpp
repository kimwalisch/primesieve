///
/// @file  macros.hpp
///
/// Copyright (C) 2026 Kim Walisch, <kim.walisch@gmail.com>
///
/// This file is distributed under the BSD License. See the COPYING
/// file in the top level directory.
///

#ifndef MACROS_HPP
#define MACROS_HPP

#include <utility>

#ifndef __has_attribute
  #define __has_attribute(x) 0
#endif

#ifndef __has_builtin
  #define __has_builtin(x) 0
#endif

#ifndef __has_cpp_attribute
  #define __has_cpp_attribute(x) 0
#endif

#ifndef __has_include
  #define __has_include(x) 0
#endif

#if __has_attribute(always_inline)
  #define ALWAYS_INLINE inline __attribute__((always_inline))
#elif defined(_MSC_VER)
  #define ALWAYS_INLINE inline __forceinline
#else
  #define ALWAYS_INLINE inline
#endif

/// Some functions in primesieve use a large number of variables
/// at the same time. If such functions are inlined then
/// performance drops because not all variables fit into registers
/// which causes register spilling. We annotate such functions
/// with NOINLINE in order to avoid these issues.
///
#if __has_attribute(noinline)
  #define NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
  #define NOINLINE __declspec(noinline)
#else
  #define NOINLINE
#endif

/// Annotate SIMD functions used for runtime dispatching. GCC/Clang
/// (including clang-cl) use target attributes. Native MSVC must
/// not inline SIMD code into scalar code, as SIMD instructions may
/// leak into the scalar code path. Hence, this macro is NOINLINE
/// with native MSVC, which is fine as primesieve's SIMD functions
/// are long running.
///
/// PRIMESIEVE_TARGET_HELPER annotates small SIMD functions that are
/// only called from SIMD functions of the same instruction set and
/// that must be inlined for performance.
///
#if __has_attribute(target)
  #define PRIMESIEVE_TARGET_ATTRIBUTE(isa) __attribute__((target(isa)))
  #define PRIMESIEVE_TARGET_HELPER(isa) __attribute__((target(isa))) ALWAYS_INLINE
#elif defined(_MSC_VER)
  #define PRIMESIEVE_TARGET_ATTRIBUTE(isa) NOINLINE
  #define PRIMESIEVE_TARGET_HELPER(isa) ALWAYS_INLINE
#endif

#if __cplusplus >= 202002L && \
    __has_cpp_attribute(likely)
  #define if_likely(x) if (x) [[likely]]
#elif defined(__GNUC__) || \
      __has_builtin(__builtin_expect)
  #define if_likely(x) if (__builtin_expect(!!(x), 1))
#else
  #define if_likely(x) if (x)
#endif

#if __cplusplus >= 202002L && \
    __has_cpp_attribute(unlikely)
  #define if_unlikely(x) if (x) [[unlikely]]
#elif defined(__GNUC__) || \
      __has_builtin(__builtin_expect)
  #define if_unlikely(x) if (__builtin_expect(!!(x), 0))
#else
  #define if_unlikely(x) if (x)
#endif

/// Enable expensive debugging assertions.
/// These assertions enable e.g. bounds checks for the
/// Vector and Array types.
///
#if defined(ENABLE_ASSERT)
  namespace primesieve {
  [[noreturn]]
  void assert_failed(const char* assertion,
                     const char* file,
                     unsigned int line,
                     const char* function);
  } // namespace

  #if defined(_MSC_VER)
    #define ASSERT_FUNCTION __FUNCSIG__
  #elif defined(__GNUC__) || defined(__clang__)
    #define ASSERT_FUNCTION __PRETTY_FUNCTION__
  #else
    #define ASSERT_FUNCTION __func__
  #endif

  #define ASSERT(x) \
    do { \
      if_unlikely(!(x)) \
        primesieve::assert_failed(#x, __FILE__, __LINE__, ASSERT_FUNCTION); \
    } while (0)
#else
  #define ASSERT(x) ((void) 0)
#endif

#if __cplusplus >= 201703L && \
    __has_cpp_attribute(fallthrough)
  #define FALLTHROUGH [[fallthrough]]
#elif __has_attribute(fallthrough)
  #define FALLTHROUGH __attribute__((fallthrough))
#else
  #define FALLTHROUGH
#endif

#if defined(__GNUC__) || \
    __has_builtin(__builtin_unreachable)
  #define UNREACHABLE __builtin_unreachable()
#elif defined(_MSC_VER)
  #define UNREACHABLE __assume(0)
#elif __cplusplus >= 202301L && \
      defined(__cpp_lib_unreachable)
  // We prefer __builtin_unreachable() over std::unreachable()
  // because GCC's std::unreachable() implementation uses
  // __builtin_trap() instead of __builtin_unreachable() if
  // _GLIBCXX_ASSERTIONS is defined.
  #define UNREACHABLE std::unreachable()
#else
  #define UNREACHABLE
#endif

#if __cplusplus >= 201703L && \
    __has_cpp_attribute(maybe_unused)
  #define MAYBE_UNUSED [[maybe_unused]]
#elif __has_attribute(unused)
  #define MAYBE_UNUSED __attribute__((unused))
#else
  #define MAYBE_UNUSED
#endif

// Silence GCC < 12 warning:
// warning: 'unused' attribute ignored [-Wattributes]
#if defined(__GNUC__) && \
   !defined(__clang__)
  #if __GNUC__ < 12
    #undef MAYBE_UNUSED
    #define MAYBE_UNUSED
  #endif
#endif

/// By default C++26 (and GCC/Clang's -ftrivial-auto-var-init) zero
/// initializes variables with automatic storage duration. In primesieve
/// we place INDETERMINATE in front of large stack variable declarations
/// whose memory is initialized later, in order to prevent this and
/// avoid the unnecessary memset performance overhead.
///
#if __has_attribute(uninitialized)
  #define INDETERMINATE __attribute__((uninitialized))
#elif __cplusplus >= 202603L && \
      __has_cpp_attribute(indeterminate)
  #define INDETERMINATE [[indeterminate]]
#else
  #define INDETERMINATE
#endif

/// Unrolling loops that execute very few iterations on average
/// tends to deteriorate performance due to increased branch
/// mispredictions. Using the NO_UNROLL_LOOP macro we can disable
/// loop unrolling for such loops.
///
#if defined(__clang__)
  #define NO_UNROLL_LOOP _Pragma("nounroll")
#elif defined(__GNUC__) && __GNUC__ >= 8
  #define NO_UNROLL_LOOP _Pragma("GCC unroll 0")
#else
  #define NO_UNROLL_LOOP
#endif

/// Disable automatic vectorization. Used for loops
/// that execute very few iterations on average.
///
#if defined(__clang__)
  #define NO_VECTORIZE_LOOP _Pragma("clang loop vectorize(disable)")
#elif defined(__GNUC__) && __GNUC__ >= 14
  #define NO_VECTORIZE_LOOP _Pragma("GCC novector")
#elif defined(_MSC_VER)
  #define NO_VECTORIZE_LOOP __pragma(loop(no_vector))
#else
  #define NO_VECTORIZE_LOOP
#endif

#endif
