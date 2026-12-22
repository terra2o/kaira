find_package(glm REQUIRED)

add_library(kaira_shared INTERFACE)
add_library(kaira::shared ALIAS kaira_shared)

target_include_directories(kaira_shared INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_definitions(kaira_shared INTERFACE
    GLM_FORCE_RADIANS
    GLM_FORCE_DEPTH_ZERO_TO_ONE
)

target_link_libraries(kaira_shared INTERFACE
    glm::glm
)
