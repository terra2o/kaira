# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

find_package(SDL3 REQUIRED)
find_package(Vulkan REQUIRED)

add_library(kaira_runtime STATIC
    src/engine.cpp
    src/vulkan_renderer.cpp
)
add_library(kaira::runtime ALIAS kaira_runtime)

target_include_directories(kaira_runtime PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(kaira_runtime
    PUBLIC
        kaira::shared
    PRIVATE
        SDL3::SDL3
        Vulkan::Vulkan
)

if(KAIRA_BUILD_RUNTIME_RUNNER)
    add_executable(kaira_runtime_runner
        runner/main.cpp
    )
    target_link_libraries(kaira_runtime_runner
        PRIVATE
            kaira::runtime
    )
endif()
