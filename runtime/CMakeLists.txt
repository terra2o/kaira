find_package(SDL3 REQUIRED)
find_package(Vulkan REQUIRED)

add_library(kaira_runtime STATIC
    src/engine.cpp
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
