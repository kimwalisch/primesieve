# Runtime dispatch selects the AVX512 IFMA Baillie-PSW kernels when
# supported by the CPU and OS. The kernels use target attributes
# with GCC/Clang (including clang-cl), and noinline with native MSVC.

include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

cmake_push_check_state()
set(CMAKE_REQUIRED_INCLUDES
    "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/src")

check_cxx_source_compiles("
    #define ENABLE_MULTIARCH_AVX512_IFMA
    #include <primesieve/cpu_arch_macros.hpp>

    // Runtime dispatch is not needed if the compiler flags
    // already enable AVX512 IFMA.
    #if !defined(ENABLE_MULTIARCH_AVX512_IFMA)
      Error: AVX512_IFMA multiarch not needed!
    #endif

    #include <include/primesieve/macros.hpp>
    #include <src/arch/x86/cpuid.cpp>
    #include <src/BailliePSW_x86_avx512.hpp>

    int main()
    {
        primesieve::SimdCandidates c = {};
        c.allBits = 1;
        return (int) (primesieve::has_avx512_ifma() ? strongTests_x86_avx512(c, 1, c.n[0], true) : 0);
    }
" PRIMESIEVE_MULTIARCH_AVX512_IFMA)

if(PRIMESIEVE_MULTIARCH_AVX512_IFMA)
    list(APPEND PRIMESIEVE_COMPILE_DEFINITIONS "ENABLE_MULTIARCH_AVX512_IFMA")
endif()

cmake_pop_check_state()
