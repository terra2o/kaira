add_library(kaira_shared INTERFACE)
add_library(kaira::shared ALIAS kaira_shared)

target_include_directories(kaira_shared INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
