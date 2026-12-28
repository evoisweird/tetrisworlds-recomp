cmake_minimum_required(VERSION 3.20)
project(tetrisworlds C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)

# GCC 16+ folds volatile loads into ALU instructions ("and reg, [mem]"). The
# toolkit's fault handler emulates device registers by decoding the faulting
# instruction and only knows plain moves, so keep those loads separate.
include(CheckCCompilerFlag)
check_c_compiler_flag(-fno-fuse-ops-with-volatile-access HAVE_NO_FUSE_VOLATILE)
if(HAVE_NO_FUSE_VOLATILE)
    add_compile_options(-fno-fuse-ops-with-volatile-access)
endif()

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit")
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

file(GLOB GEN CONFIGURE_DEPENDS "src/recomp/gen/*.c")
if(NOT GEN)
    message(FATAL_ERROR "No generated code. Run ./regen.sh first.")
endif()

add_executable(tetrisworlds src/main.c src/recomp_manual.c src/mods.c src/icons.c ${GEN})
target_include_directories(tetrisworlds PRIVATE src src/recomp src/recomp/gen
    ${XBOXRECOMP_DIR}/include ${XBOXRECOMP_DIR}/src/video)
find_package(Threads REQUIRED)
target_link_libraries(tetrisworlds PRIVATE xboxrecomp Threads::Threads ${CMAKE_DL_LIBS} m)
# Exported symbols let the crash handler name guest functions with dladdr.
set_target_properties(tetrisworlds PROPERTIES ENABLE_EXPORTS ON)
# Guest memory is accessed through differently typed pointers, and guest
# integer arithmetic wraps.
target_compile_options(tetrisworlds PRIVATE -fno-strict-aliasing -fwrapv)
# -O1 and no debug info keep rebuilds of the 1.27M generated lines quick.
set_source_files_properties(${GEN} PROPERTIES COMPILE_OPTIONS "-O1;-g0;-w")
