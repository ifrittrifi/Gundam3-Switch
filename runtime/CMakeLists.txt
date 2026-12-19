# Host (x86-64 Linux) boot-test executable. Needs clang. Usage:
#   cmake -S runtime -B build-host -DCMAKE_CXX_COMPILER=clang++ -DRECOMP_DIR=<extracted recompiled output> -DSIMDE_DIR=<simde> -DXENON_UTILS=<XenonRecomp/XenonUtils>
cmake_minimum_required(VERSION 3.16)
project(gundam3_host CXX)
set(CMAKE_CXX_STANDARD 20)
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "clang is required (generated code uses __builtin_assume)")
endif()
file(GLOB RECOMP_SRC ${RECOMP_DIR}/ppc_recomp.*.cpp ${RECOMP_DIR}/ppc_func_mapping.cpp)
add_executable(gundam3_host host_main.cpp boot.cpp guest.cpp kernel_core.cpp kernel_sync.cpp gpu_cp.cpp kernel_file.cpp debug_hooks.cpp imports_stubs.cpp ${RECOMP_SRC})
target_include_directories(gundam3_host PRIVATE ${RECOMP_DIR} ${SIMDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${XENON_UTILS})
target_compile_options(gundam3_host PRIVATE -O1 -w -msse4.1 -fno-strict-aliasing)
target_link_libraries(gundam3_host PRIVATE pthread)
