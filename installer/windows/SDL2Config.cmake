# The SDL2 that comes with the installer, beside this file.
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 SHARED IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
        IMPORTED_IMPLIB "${CMAKE_CURRENT_LIST_DIR}/libSDL2.dll.a"
        IMPORTED_LOCATION "${CMAKE_CURRENT_LIST_DIR}/SDL2.dll"
        INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/include")
endif()
set(SDL2_FOUND TRUE)
