# Runtime dispatch selects the AVX2 & FMA Baillie-PSW kernels when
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
    #define ENABLE_MULTIARCH_AVX2_FMA
    #include <primesieve/cpu_arch_macros.hpp>

    // Runtime dispatch is not needed if the compiler flags
    // already enable AVX2 with FMA, or AVX512 IFMA.
    #if !defined(ENABLE_MULTIARCH_AVX2_FMA)
      Error: AVX2_FMA multiarch not needed!
    #endif

    #include <include/primesieve/macros.hpp>
    #include <src/arch/x86/cpuid.cpp>
    #include <src/BailliePSW_x86_avx2.hpp>

    int main()
    {
        primesieve::SimdCandidates c = {};
        c.allBits = 1;
        return (int) (primesieve::has_avx2_fma() && isRoundingToNearest_x86_avx2() ? strongTests_x86_avx2(c, 1, true) : 0);
    }
" PRIMESIEVE_MULTIARCH_AVX2_FMA)

if(PRIMESIEVE_MULTIARCH_AVX2_FMA)
    list(APPEND PRIMESIEVE_COMPILE_DEFINITIONS "ENABLE_MULTIARCH_AVX2_FMA")
endif()

cmake_pop_check_state()
