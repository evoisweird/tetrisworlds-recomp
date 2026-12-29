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

# The same window, renderer and input on Windows as on Linux
set(XBOXRECOMP_SDL_WINDOW ON CACHE BOOL "" FORCE)
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit")
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

file(GLOB GEN CONFIGURE_DEPENDS "src/recomp/gen/*.c")
if(NOT GEN)
    message(FATAL_ERROR "No generated code. Run ./regen.sh first.")
endif()

# On Windows, reach the sound chip's registers without exceptions, and have the
# loops that wait for the graphics chip answered on the spot (src/apu_direct.h)
if(WIN32)
    set(changed)
    # 0xFE8xxxxxu, or the same as a negative number; the calls check the range
    set(address "0xFE8[0-9A-F]+u|-2[45][0-9][0-9][0-9][0-9][0-9][0-9]")
    foreach(file IN LISTS GEN)
        file(READ "${file}" text)
        if(text MATCHES "MEM32\\((${address})\\)|\\+ 0x100410\\)")
            foreach(loop 00140620 00140670 00140750)
                string(REPLACE "loc_${loop}: ;" "loc_${loop}: ; xbox_Nv2aFlushNow();"
                    text "${text}")
            endforeach()
            string(REGEX REPLACE "MEM32\\(edi \\+ 0x600100\\) = (ecx|1);"
                "\\0 xbox_VblankAckNow();" text "${text}")
            string(REGEX REPLACE "MEM32\\((${address})\\) = ([^;]+);"
                "apu_direct_write(\\1, \\2);" text "${text}")
            string(REGEX REPLACE "MEM32\\((${address})\\)"
                "apu_direct_read(\\1)" text "${text}")
            string(REPLACE "#include \"recomp_funcs.h\"\n"
                "#include \"recomp_funcs.h\"\n#include \"apu_direct.h\"\n" text "${text}")
            get_filename_component(name "${file}" NAME)
            file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/${name}" CONTENT "${text}" @ONLY)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
            set(file "${CMAKE_BINARY_DIR}/gen/${name}")
        endif()
        list(APPEND changed "${file}")
    endforeach()
    set(GEN ${changed})
endif()

add_executable(tetrisworlds src/main.c src/recomp_manual.c src/mods.c src/icons.c ${GEN})
target_include_directories(tetrisworlds PRIVATE src src/recomp src/recomp/gen
    ${XBOXRECOMP_DIR}/include ${XBOXRECOMP_DIR}/src/video)
find_package(Threads REQUIRED)
target_link_libraries(tetrisworlds PRIVATE xboxrecomp Threads::Threads ${CMAKE_DL_LIBS} m)
if(WIN32)
    # The installer brings the icon compiled: windres fails in folders with a
    # space or other letters in their names.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/windows/tetrisworlds.o")
        target_sources(tetrisworlds PRIVATE src/windows/tetrisworlds.o)
        set_source_files_properties(src/windows/tetrisworlds.o PROPERTIES EXTERNAL_OBJECT ON)
    else()
        enable_language(RC)
        target_sources(tetrisworlds PRIVATE src/windows/tetrisworlds.rc)
    endif()
    target_link_options(tetrisworlds PRIVATE -mwindows -static-libgcc)
endif()
# Exported symbols let the crash handler name guest functions with dladdr.
if(NOT WIN32)
    set_target_properties(tetrisworlds PROPERTIES ENABLE_EXPORTS ON)
endif()
# Guest memory is accessed through differently typed pointers, and guest
# integer arithmetic wraps.
target_compile_options(tetrisworlds PRIVATE -fno-strict-aliasing -fwrapv)
# -O1 and no debug info keep rebuilds of the 1.27M generated lines quick.
set_source_files_properties(${GEN} PROPERTIES COMPILE_OPTIONS "-O1;-g0;-w")
