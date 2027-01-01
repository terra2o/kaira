# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(KAIRA_MINGW_PREFIX "x86_64-w64-mingw32" CACHE STRING "MinGW target triplet")

set(CMAKE_C_COMPILER "${KAIRA_MINGW_PREFIX}-gcc")
set(CMAKE_CXX_COMPILER "${KAIRA_MINGW_PREFIX}-g++")
set(CMAKE_RC_COMPILER "${KAIRA_MINGW_PREFIX}-windres")

if(NOT DEFINED CMAKE_FIND_ROOT_PATH)
    set(CMAKE_FIND_ROOT_PATH "/usr/${KAIRA_MINGW_PREFIX}/sys-root/mingw" "/usr/${KAIRA_MINGW_PREFIX}")
endif()

# keep host tools (glslc, glslangValidator, cmake) resolvable while scoping libs/headers to target sysroot
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
