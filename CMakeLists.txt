# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.21)

project(kaira VERSION 0.106.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(KAIRA_BUILD_EDITOR "Build the Qt6/KF6 editor" ON)
option(KAIRA_BUILD_TOOLS "Build the CLI tools" ON)
option(KAIRA_BUILD_RUNTIME_RUNNER "Build the standalone runtime runner" ON)
option(KAIRA_WINDOWS_GUI_SUBSYSTEM "Build kaira_runtime_runner and kaira_editor with the Windows GUI subsystem (no console window)" OFF)
option(KAIRA_BUILD_DOCS "Build Doxygen API documentation" OFF)
option(KAIRA_BUILD_TESTS "Build unit tests" ON)

add_subdirectory(shared)
add_subdirectory(runtime)

if(KAIRA_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(KAIRA_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

if(KAIRA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(KAIRA_BUILD_DOCS)
    find_package(Doxygen REQUIRED)
    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in
        ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile
        @ONLY
    )
    add_custom_target(docs
        COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        COMMENT "Generating API documentation with Doxygen"
        VERBATIM
    )
endif()

find_package(ECM QUIET NO_MODULE)
if(ECM_FOUND)
    set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})
    include(KDEClangFormat)
    file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES
        shared/*.cpp shared/*.h shared/*.hpp
        runtime/*.cpp runtime/*.h runtime/*.hpp
        editor/*.cpp editor/*.h editor/*.hpp
        tools/*.cpp tools/*.h tools/*.hpp
        tests/*.cpp tests/*.h tests/*.hpp
    )
    kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})
endif()
