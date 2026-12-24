# Runtime dispatch selects ARM SVE when supported by the CPU and OS,
# and uses the default algorithm otherwise. The kernels use target
# attributes with GCC/Clang (including clang-cl), and noinline with
# native MSVC.

include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

cmake_push_check_state()
set(CMAKE_REQUIRED_INCLUDES
    "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/src")

check_cxx_source_compiles("
    #define ENABLE_MULTIARCH_ARM_SVE
    #include <primesieve/cpu_arch_macros.hpp>

    // Runtime dispatch for ARM SVE is not needed
    // if the user compiles with -march=armv8-a+sve.
    // Runtime dispatch generally causes a minor overhead,
    // hence we disable it if it is not needed.
    #if !defined(ENABLE_MULTIARCH_ARM_SVE)
      Error: ARM SVE multiarch not needed!
    #endif

    // GCC < 14 bug: functions following a target(\"+sve\")
    // function may also be compiled with SVE enabled, which
    // crashes on CPUs without SVE.
    #if defined(__GNUC__) && \
        !defined(__clang__) && \
        __GNUC__ < 14
      Error: ARM SVE multiarch requires GCC >= 14!
    #endif

    #include <include/primesieve/macros.hpp>
    #include <src/arch/arm/sve.cpp>
    #include <src/BailliePSW_arm_sve.hpp>
    #include <arm_sve.h>
    #include <stdint.h>
    #include <cstddef>

    PRIMESIEVE_TARGET_ATTRIBUTE(\"+sve\")
    void presieve1_arm_sve(const uint8_t* __restrict preSieved0,
                           const uint8_t* __restrict preSieved1,
                           const uint8_t* __restrict preSieved2,
                           const uint8_t* __restrict preSieved3,
                           uint8_t* __restrict sieve,
                           std::size_t bytes)
    {
        for (std::size_t i = 0; i < bytes; i += svcntb())
        {
            svbool_t pg = svwhilelt_b8(i, bytes);

            svst1_u8(pg, &sieve[i],
                svand_u8_x(svptrue_b64(),
                    svand_u8_z(pg, svld1_u8(pg, &preSieved0[i]), svld1_u8(pg, &preSieved1[i])),
                    svand_u8_z(pg, svld1_u8(pg, &preSieved2[i]), svld1_u8(pg, &preSieved3[i]))));
        }
    }

    void presieve1_default(const uint8_t* __restrict preSieved0,
                           const uint8_t* __restrict preSieved1,
                           const uint8_t* __restrict preSieved2,
                           const uint8_t* __restrict preSieved3,
                           uint8_t* __restrict sieve,
                           std::size_t bytes)
    {
        for (std::size_t i = 0; i < bytes; i++)
            sieve[i] = preSieved0[i] & preSieved1[i] & preSieved2[i] & preSieved3[i];
    }

    int main()
    {
        uint8_t sieve[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        uint8_t PreSieveTable1[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        uint8_t PreSieveTable2[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        uint8_t PreSieveTable3[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        uint8_t PreSieveTable4[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };

        if (primesieve::has_arm_sve())
            presieve1_arm_sve(&PreSieveTable1[0], &PreSieveTable2[0], &PreSieveTable3[0], &PreSieveTable4[0], &sieve[0], 10);
        else
            presieve1_default(&PreSieveTable1[0], &PreSieveTable2[0], &PreSieveTable3[0], &PreSieveTable4[0], &sieve[0], 10);

        primesieve::SimdCandidates c = {};
        c.allBits = 1;
        uint64_t isPrp = 0;

        if (primesieve::has_arm_sve())
            isPrp = strongTests_arm_sve(c, 1, true);

        return (sieve[0] == 0 && isPrp == 0) ? 0 : 1;
    }
" PRIMESIEVE_MULTIARCH_ARM_SVE)

if(PRIMESIEVE_MULTIARCH_ARM_SVE)
    list(APPEND PRIMESIEVE_COMPILE_DEFINITIONS "ENABLE_MULTIARCH_ARM_SVE")
endif()

cmake_pop_check_state()
