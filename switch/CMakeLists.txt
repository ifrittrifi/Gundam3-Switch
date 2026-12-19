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

# The NRO contains the harness (Vulkan clear loop), the HLE runtime (runtime/*.cpp, built here with devkitA64 gcc) and the recompiled game code
# (libgundam3_recomp.a, built with clang by scripts/build_recomp_aarch64.sh because gcc lacks __builtin_assume).
set(GUNDAM3_RECOMP_LIB "" CACHE FILEPATH "libgundam3_recomp.a from scripts/build_recomp_aarch64.sh")
set(GUNDAM3_RECOMP_INC "" CACHE PATH "Extracted recompiled sources (ppc_context.h, ppc_config.h, ...)")
set(GUNDAM3_SIMDE_DIR "" CACHE PATH "SIMDe checkout (contains x86/sse.h)")
foreach(_v GUNDAM3_RECOMP_LIB GUNDAM3_RECOMP_INC GUNDAM3_SIMDE_DIR)
    if(NOT ${_v})
        message(FATAL_ERROR "Set -D${_v}=... (see scripts/build_recomp_aarch64.sh and .github/workflows/_build.yml)")
    endif()
endforeach()
set(_rt ${CMAKE_CURRENT_LIST_DIR}/../runtime)
add_executable(gundam3_harness main.cpp
    ${_rt}/guest.cpp ${_rt}/boot.cpp ${_rt}/kernel_core.cpp ${_rt}/kernel_sync.cpp ${_rt}/kernel_file.cpp ${_rt}/gpu_cp.cpp ${_rt}/imports_stubs.cpp)
target_include_directories(gundam3_harness PRIVATE ${_rt} ${GUNDAM3_RECOMP_INC} ${GUNDAM3_SIMDE_DIR})
target_compile_features(gundam3_harness PRIVATE cxx_std_20)
target_compile_options(gundam3_harness PRIVATE -O2 -w -fno-strict-aliasing)
target_link_libraries(gundam3_harness PRIVATE MesaBO2::Runtime -Wl,--start-group ${GUNDAM3_RECOMP_LIB} -Wl,--end-group)

if(COMMAND nx_generate_nacp)
    nx_generate_nacp(gundam3_harness.nacp NAME "Gundam3 Switch (experimental)" AUTHOR "Gundam3-Switch" VERSION "0.2")
    nx_create_nro(gundam3_harness NACP gundam3_harness.nacp)
endif()
