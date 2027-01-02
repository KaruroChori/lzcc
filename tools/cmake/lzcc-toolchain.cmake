# CMake toolchain file for the lzcc GCC/Clang-compatible driver.
#
# Usage:
#   cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=/path/to/lzcc/tools/cmake/lzcc-toolchain.cmake \
#         -DLZCC_COMPILER=/path/to/lzcc
#
# If LZCC_COMPILER is omitted, lzcc is searched in PATH.
# The driver needs the FTLC runtime (install it with `xmake install`, or set
# LZCC_RUNTIME_DIR to a writable cache directory).

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES LZCC_COMPILER)

if(NOT LZCC_COMPILER)
    find_program(LZCC_COMPILER NAMES lzcc)
endif()
if(NOT LZCC_COMPILER)
    message(FATAL_ERROR "lzcc not found; put it in PATH or pass -DLZCC_COMPILER=/path/to/lzcc")
endif()

set(CMAKE_C_COMPILER "${LZCC_COMPILER}" CACHE FILEPATH "lzcc C compiler" FORCE)
set(CMAKE_CXX_COMPILER "${LZCC_COMPILER}" CACHE FILEPATH "lzcc C++ compiler" FORCE)

# CMake compiles one translation unit at a time, so cross-TU C++ virtual support
# needs the driver's expert opt-in. See docs/interoperability.md for its limits.
set(CMAKE_CXX_FLAGS_INIT "--allow-cross-tu-virtual")
