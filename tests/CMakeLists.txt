# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

add_executable(test_project_serializer shared/test_project_serializer.cpp)
target_link_libraries(test_project_serializer PRIVATE kaira::shared)
add_test(NAME shared.project_serializer COMMAND test_project_serializer)

add_executable(test_scene_serializer shared/test_scene_serializer.cpp)
target_link_libraries(test_scene_serializer PRIVATE kaira::shared)
add_test(NAME shared.scene_serializer COMMAND test_scene_serializer)

add_executable(test_scene_resolver shared/test_scene_resolver.cpp)
target_link_libraries(test_scene_resolver PRIVATE kaira::shared)
add_test(NAME shared.scene_resolver COMMAND test_scene_resolver)

add_executable(test_binary_serializer shared/test_binary_serializer.cpp)
target_link_libraries(test_binary_serializer PRIVATE kaira::shared)
add_test(NAME shared.binary_serializer COMMAND test_binary_serializer)

add_executable(test_shared_math shared/test_shared_math.cpp)
target_link_libraries(test_shared_math PRIVATE kaira::shared)
add_test(NAME shared.math COMMAND test_shared_math)

add_executable(test_frame_timer runtime/test_frame_timer.cpp)
target_link_libraries(test_frame_timer PRIVATE kaira::runtime)
add_test(NAME runtime.frame_timer COMMAND test_frame_timer)

add_executable(test_resource_cache runtime/test_resource_cache.cpp)
target_link_libraries(test_resource_cache PRIVATE kaira::runtime)
add_test(NAME runtime.resource_cache COMMAND test_resource_cache)

add_executable(test_asset_source runtime/test_asset_source.cpp)
target_link_libraries(test_asset_source PRIVATE kaira::runtime kaira_miniz)
add_test(NAME runtime.asset_source COMMAND test_asset_source)

add_executable(test_audio_loader runtime/test_audio_loader.cpp)
target_link_libraries(test_audio_loader PRIVATE kaira::runtime kaira_miniz)
add_test(NAME runtime.audio_loader COMMAND test_audio_loader)

add_executable(test_font_loader runtime/test_font_loader.cpp)
target_link_libraries(test_font_loader PRIVATE kaira::runtime)
add_test(NAME runtime.font_loader COMMAND test_font_loader)

add_executable(test_shader_loader runtime/test_shader_loader.cpp)
target_include_directories(test_shader_loader PRIVATE
    ${CMAKE_SOURCE_DIR}/runtime/src
)
target_link_libraries(test_shader_loader PRIVATE kaira::runtime)
add_test(NAME runtime.shader_loader COMMAND test_shader_loader)

add_executable(test_runtime_scene runtime/test_runtime_scene.cpp)
target_link_libraries(test_runtime_scene PRIVATE kaira::runtime)
add_test(NAME runtime.runtime_scene COMMAND test_runtime_scene)

add_executable(test_physics_world runtime/test_physics_world.cpp)
target_link_libraries(test_physics_world PRIVATE kaira::runtime)
add_test(NAME runtime.physics_world COMMAND test_physics_world)

find_package(SDL3 REQUIRED)

add_executable(test_script_engine runtime/test_script_engine.cpp)
target_include_directories(test_script_engine PRIVATE
    ${CMAKE_SOURCE_DIR}/runtime/src
)
target_link_libraries(test_script_engine PRIVATE kaira::runtime SDL3::SDL3)
add_test(NAME runtime.script_engine COMMAND test_script_engine)

add_executable(test_signals runtime/test_signals.cpp)
target_link_libraries(test_signals PRIVATE kaira::runtime)
add_test(NAME runtime.signals COMMAND test_signals)

add_executable(test_sprite_animation runtime/test_sprite_animation.cpp)
target_link_libraries(test_sprite_animation PRIVATE kaira::runtime)
add_test(NAME runtime.sprite_animation COMMAND test_sprite_animation)

add_executable(test_particle_system runtime/test_particle_system.cpp)
target_link_libraries(test_particle_system PRIVATE kaira::runtime)
add_test(NAME runtime.particle_system COMMAND test_particle_system)

add_executable(test_lighting2d runtime/test_lighting2d.cpp)
target_link_libraries(test_lighting2d PRIVATE kaira::runtime)
add_test(NAME runtime.lighting2d COMMAND test_lighting2d)

add_executable(test_camera2d_helpers runtime/test_camera2d_helpers.cpp)
target_link_libraries(test_camera2d_helpers PRIVATE kaira::runtime)
add_test(NAME runtime.camera2d_helpers COMMAND test_camera2d_helpers)

add_executable(test_property_animation runtime/test_property_animation.cpp)
target_link_libraries(test_property_animation PRIVATE kaira::runtime)
add_test(NAME runtime.property_animation COMMAND test_property_animation)

add_executable(test_tween runtime/test_tween.cpp)
target_link_libraries(test_tween PRIVATE kaira::runtime)
add_test(NAME runtime.tween COMMAND test_tween)

add_executable(test_rmlui_backend runtime/test_rmlui_backend.cpp)
target_include_directories(test_rmlui_backend PRIVATE
    ${CMAKE_SOURCE_DIR}/runtime/src
    ${CMAKE_SOURCE_DIR}/third_party/rmlui/Include
)
target_compile_definitions(test_rmlui_backend PRIVATE
    RMLUI_STATIC_LIB
    RMLUI_NO_THIRDPARTY_CONTAINERS
)
target_link_libraries(test_rmlui_backend PRIVATE kaira::runtime)
add_test(NAME runtime.rmlui_backend COMMAND test_rmlui_backend)

add_executable(test_pack_discovery runtime/test_pack_discovery.cpp)
target_include_directories(test_pack_discovery PRIVATE
    ${CMAKE_SOURCE_DIR}/runtime/runner
)
add_test(NAME runtime.pack_discovery COMMAND test_pack_discovery)

option(KAIRA_BUILD_GPU_TESTS "Build GPU/Vulkan tests (requires a Vulkan ICD and display)" OFF)
if(KAIRA_BUILD_GPU_TESTS)
    add_executable(test_vulkan_renderer runtime/test_vulkan_renderer.cpp)
    target_include_directories(test_vulkan_renderer PRIVATE
        ${CMAKE_SOURCE_DIR}/runtime/src
        ${CMAKE_SOURCE_DIR}/third_party/rmlui/Include
        ${CMAKE_BINARY_DIR}/runtime/generated_shaders
    )
    target_link_libraries(test_vulkan_renderer PRIVATE kaira::runtime SDL3::SDL3)
    add_test(NAME runtime.vulkan_renderer COMMAND test_vulkan_renderer)
    set_tests_properties(runtime.vulkan_renderer PROPERTIES LABELS "gpu")
endif()

if(KAIRA_BUILD_EDITOR)
    find_package(ECM REQUIRED NO_MODULE)
    set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    find_package(KF6 REQUIRED COMPONENTS I18n Notifications)

    add_executable(test_project_builder
        editor/test_project_builder.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/cppprojecttemplate.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/notifications.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/outputlogwidget.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/projectbuilder.cpp
    )
    set_target_properties(test_project_builder PROPERTIES AUTOMOC ON)
    target_include_directories(test_project_builder PRIVATE
        ${CMAKE_SOURCE_DIR}/editor/src
    )
    target_link_libraries(test_project_builder PRIVATE
        kaira::shared
        Qt6::Widgets
        KF6::I18n
        KF6::Notifications
    )
    add_test(NAME editor.project_builder COMMAND test_project_builder)

    find_package(KF6 REQUIRED COMPONENTS Archive)
    add_executable(test_project_exporter
        editor/test_project_exporter.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/projectexporter.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/winpeicon.cpp
    )
    target_include_directories(test_project_exporter PRIVATE
        ${CMAKE_SOURCE_DIR}/editor/src
    )
    target_link_libraries(test_project_exporter PRIVATE
        kaira::shared
        Qt6::Core
        Qt6::Gui
        KF6::I18n
        KF6::Archive
    )
    add_test(NAME editor.project_exporter COMMAND test_project_exporter)

    add_executable(test_update_version
        editor/test_update_version.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/updateversion.cpp
    )
    target_include_directories(test_update_version PRIVATE
        ${CMAKE_SOURCE_DIR}/editor/src
    )
    target_link_libraries(test_update_version PRIVATE
        Qt6::Core
        KF6::I18n
    )
    add_test(NAME editor.update_version COMMAND test_update_version)

    add_executable(test_multi_selection
        editor/test_multi_selection.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/selectionutils.cpp
        ${CMAKE_SOURCE_DIR}/editor/src/undocommands.cpp
    )
    target_include_directories(test_multi_selection PRIVATE
        ${CMAKE_SOURCE_DIR}/editor/src
    )
    target_link_libraries(test_multi_selection PRIVATE
        kaira::shared
        Qt6::Widgets
        KF6::I18n
    )
    add_test(NAME editor.multi_selection COMMAND test_multi_selection)
endif()
