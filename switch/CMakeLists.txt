# Render harness NRO for the Gundam 3 port, using the static NVK Vulkan driver from MesaBO2-Switch.
# Build (devkitA64 + switch-cmake):
#   MESA_SDK=<portlibs path from MesaBO2-Switch tools/fetch-sdk.sh>
#   cmake -S switch -B build -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake \
#         -DMESA_SDK=$MESA_SDK -DMESABO2_DIR=<path to a MesaBO2-Switch checkout>
cmake_minimum_required(VERSION 3.20)
project(gundam3_switch C CXX)

set(MESABO2_DIR "" CACHE PATH "Checkout of ifrittrifi/MesaBO2-Switch")
if(NOT EXISTS "${MESABO2_DIR}/cmake/MesaBO2Switch.cmake")
    message(FATAL_ERROR "Set -DMESABO2_DIR to a MesaBO2-Switch checkout")
endif()
include(${MESABO2_DIR}/cmake/MesaBO2Switch.cmake)

add_executable(gundam3_harness main.cpp)
target_link_libraries(gundam3_harness PRIVATE MesaBO2::Runtime)

# ---- Recompiled game code (from default.xex) ------------------------------------------------------------
# EXPERIMENTAL, clang only (devkitA64's gcc fails: __builtin_assume is missing). CI builds the AArch64 library with
# scripts/build_recomp_aarch64.sh instead. There is no runtime yet, so the code is not linked into the NRO. Needs SIMDe (pinned in the
# XenonRecomp submodule: simd-everywhere/simde-no-tests a532a12ca9bbdc5e6547eb602e6256b71a5377d4).
option(GUNDAM3_BUILD_RECOMP "Build the recompiled game code as a static library" OFF)
set(GUNDAM3_SIMDE_DIR "" CACHE PATH "SIMDe checkout (contains x86/sse.h)")
if(GUNDAM3_BUILD_RECOMP)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "GUNDAM3_BUILD_RECOMP needs clang (set CMAKE_CXX_COMPILER); gcc lacks __builtin_assume")
    endif()
    if(NOT EXISTS "${GUNDAM3_SIMDE_DIR}/x86/sse.h")
        message(FATAL_ERROR "Set -DGUNDAM3_SIMDE_DIR to a SIMDe checkout")
    endif()
    set(_recomp_dir "${CMAKE_BINARY_DIR}/recomp_src")
    set(_recomp_archive "${CMAKE_CURRENT_LIST_DIR}/../recompiled/ppc_recomp_output.tar.xz")
    if(NOT EXISTS "${_recomp_dir}/ppc_func_mapping.cpp")
        file(ARCHIVE_EXTRACT INPUT "${_recomp_archive}" DESTINATION "${_recomp_dir}")
    endif()
    file(GLOB _recomp_sources "${_recomp_dir}/ppc_recomp.*.cpp")
    add_library(gundam3_recomp STATIC ${_recomp_sources} "${_recomp_dir}/ppc_func_mapping.cpp")
    target_include_directories(gundam3_recomp PUBLIC "${_recomp_dir}" "${GUNDAM3_SIMDE_DIR}")
    target_compile_features(gundam3_recomp PUBLIC cxx_std_20)
    target_compile_options(gundam3_recomp PRIVATE -O1 -w)
endif()

if(COMMAND nx_generate_nacp)
    nx_generate_nacp(gundam3_harness.nacp NAME "Gundam3 Switch (render test)" AUTHOR "Gundam3-Switch" VERSION "0.1")
    nx_create_nro(gundam3_harness NACP gundam3_harness.nacp)
endif()
