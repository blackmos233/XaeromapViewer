cmake_minimum_required(VERSION 3.25)
project(XaeromapViewer VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- zlib & libpng (vendored in third_party/ locally, or system/MSYS2 in CI) ---
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/zlib/CMakeLists.txt" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libpng/CMakeLists.txt")
    set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/zlib EXCLUDE_FROM_ALL)

    set(PNG_SHARED OFF CACHE BOOL "" FORCE)
    set(PNG_STATIC ON CACHE BOOL "" FORCE)
    set(PNG_TESTS OFF CACHE BOOL "" FORCE)
    set(PNG_TOOLS OFF CACHE BOOL "" FORCE)
    set(PNG_EXECUTABLES OFF CACHE BOOL "" FORCE)
    set(ZLIB_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/zlib;${CMAKE_CURRENT_BINARY_DIR}/third_party/zlib" CACHE PATH "" FORCE)
    set(ZLIB_LIBRARY "${CMAKE_CURRENT_BINARY_DIR}/third_party/zlib/libzlibstatic.a" CACHE FILEPATH "" FORCE)
    add_subdirectory(third_party/libpng EXCLUDE_FROM_ALL)

    set(XAERO_PNG_TARGET png_static)
    set(XAERO_ZLIB_TARGET zlibstatic)
    set(XAERO_ZLIB_PNG_INCLUDES
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zlib
        ${CMAKE_CURRENT_BINARY_DIR}/third_party/zlib
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libpng
        ${CMAKE_CURRENT_BINARY_DIR}/third_party/libpng
    )
else()
    find_package(ZLIB REQUIRED)
    find_package(PNG REQUIRED)
    set(XAERO_PNG_TARGET PNG::PNG)
    set(XAERO_ZLIB_TARGET ZLIB::ZLIB)
    set(XAERO_ZLIB_PNG_INCLUDES "")
endif()

# --- xaero_core ---
add_library(xaero_core STATIC
    src/zip_reader.cpp
    src/region_parser.cpp
    src/color_resolver.cpp
    src/block_textures.cpp
    src/region_renderer.cpp
    src/png_writer.cpp
    src/map_scanner.cpp
    src/tile_cache.cpp
    src/map_exporter.cpp
)
target_include_directories(xaero_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${XAERO_ZLIB_PNG_INCLUDES}
)
target_link_libraries(xaero_core PUBLIC ${XAERO_PNG_TARGET} ${XAERO_ZLIB_TARGET})
target_compile_options(xaero_core PRIVATE -Wall -Wextra -Wpedantic)

# --- xaero_cli ---
add_executable(xaero_cli src/cli_main.cpp)
target_link_libraries(xaero_cli PRIVATE xaero_core)
target_compile_options(xaero_cli PRIVATE -Wall -Wextra -Wpedantic)
add_custom_command(TARGET xaero_cli POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:xaero_cli>/assets"
)

# --- test_core ---
enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE xaero_core)
target_compile_options(test_core PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME test_core COMMAND test_core WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

# --- XaeromapViewer (Qt 6 GUI) ---
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt6/6.8.3/mingw_64")
    list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt6/6.8.3/mingw_64")
endif()

find_package(Qt6 COMPONENTS Widgets Concurrent QUIET)
if(Qt6_FOUND)
    set(CMAKE_AUTOMOC ON)
    qt_add_executable(xaero_map_viewer WIN32
        src/gui/main.cpp
        src/gui/main_window.hpp
        src/gui/main_window.cpp
        src/gui/map_canvas_widget.hpp
        src/gui/map_canvas_widget.cpp
    )
    set_target_properties(xaero_map_viewer PROPERTIES OUTPUT_NAME "XaeromapViewer")
    target_link_libraries(xaero_map_viewer PRIVATE
        xaero_core
        Qt6::Widgets
        Qt6::Concurrent
    )
    target_compile_options(xaero_map_viewer PRIVATE -Wall -Wextra -Wpedantic)
    add_custom_command(TARGET xaero_map_viewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "$<TARGET_FILE_DIR:xaero_map_viewer>/assets"
    )
    message(STATUS "Qt6 found: building XaeromapViewer.exe GUI")
else()
    message(STATUS "Qt6 not found: skipping XaeromapViewer GUI")
endif()
