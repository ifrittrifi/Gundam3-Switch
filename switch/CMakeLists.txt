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

if(COMMAND nx_generate_nacp)
    nx_generate_nacp(gundam3_harness.nacp NAME "Gundam3 Switch (render test)" AUTHOR "Gundam3-Switch" VERSION "0.1")
    nx_create_nro(gundam3_harness NACP gundam3_harness.nacp)
endif()
