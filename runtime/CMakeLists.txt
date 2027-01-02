# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

find_package(SDL3 REQUIRED)
find_package(Vulkan REQUIRED)
find_package(box2d 3.1...<3.2 REQUIRED)
find_package(Freetype REQUIRED)

find_program(KAIRA_GLSLC glslc NO_CMAKE_FIND_ROOT_PATH)
find_program(KAIRA_GLSLANG_VALIDATOR glslangValidator NO_CMAKE_FIND_ROOT_PATH)

if(NOT KAIRA_GLSLC AND NOT KAIRA_GLSLANG_VALIDATOR)
    message(FATAL_ERROR "No GLSL-to-SPIR-V compiler found. Install glslc (shaderc) or glslangValidator (glslang).")
endif()

set(KAIRA_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(KAIRA_SPV_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
set(KAIRA_SHADER_HEADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated_shaders")

set(KAIRA_GENERATED_SHADER_HEADERS "")

function(kaira_add_shader SHADER_FILE HEADER_FILE ARRAY_NAME)
    set(SHADER_SRC "${KAIRA_SHADER_DIR}/${SHADER_FILE}")
    set(SPV_OUT "${KAIRA_SPV_DIR}/${SHADER_FILE}.spv")
    set(HEADER_OUT "${KAIRA_SHADER_HEADER_DIR}/${HEADER_FILE}")

    if(KAIRA_GLSLC)
        set(COMPILE_CMD "${KAIRA_GLSLC}" -o "${SPV_OUT}" "${SHADER_SRC}")
    else()
        set(COMPILE_CMD "${KAIRA_GLSLANG_VALIDATOR}" -V -o "${SPV_OUT}" "${SHADER_SRC}")
    endif()

    add_custom_command(
        OUTPUT "${SPV_OUT}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${KAIRA_SPV_DIR}"
        COMMAND ${COMPILE_CMD}
        DEPENDS "${SHADER_SRC}"
        COMMENT "Compiling shader ${SHADER_FILE} to SPIR-V"
        VERBATIM
    )

    add_custom_command(
        OUTPUT "${HEADER_OUT}"
        COMMAND ${CMAKE_COMMAND}
            -DINPUT_SPV=${SPV_OUT}
            -DOUTPUT_HPP=${HEADER_OUT}
            -DARRAY_NAME=${ARRAY_NAME}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedSpirv.cmake"
        DEPENDS "${SPV_OUT}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedSpirv.cmake"
        COMMENT "Embedding SPIR-V ${SHADER_FILE}.spv into ${HEADER_FILE}"
        VERBATIM
    )

    set(KAIRA_GENERATED_SHADER_HEADERS "${KAIRA_GENERATED_SHADER_HEADERS};${HEADER_OUT}" PARENT_SCOPE)
endfunction()

kaira_add_shader(sprite.vert sprite_vert.hpp kSpriteVertSpv)
kaira_add_shader(sprite.frag sprite_frag.hpp kSpriteFragSpv)
kaira_add_shader(rmlui.vert rmlui_vert.hpp kRmlUiVertSpv)
kaira_add_shader(rmlui.frag rmlui_frag.hpp kRmlUiFragSpv)
kaira_add_shader(light2d.vert light2d_vert.hpp kLight2DVertSpv)
kaira_add_shader(light2d.frag light2d_frag.hpp kLight2DFragSpv)
kaira_add_shader(shadow2d.vert shadow2d_vert.hpp kShadow2DVertSpv)
kaira_add_shader(shadow2d.frag shadow2d_frag.hpp kShadow2DFragSpv)
kaira_add_shader(lightmap_composite.vert lightmap_composite_vert.hpp kLightmapCompositeVertSpv)
kaira_add_shader(lightmap_composite.frag lightmap_composite_frag.hpp kLightmapCompositeFragSpv)

add_custom_target(kaira_runtime_shaders DEPENDS ${KAIRA_GENERATED_SHADER_HEADERS})

set(KAIRA_UI_THEME_HEADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated_ui")
set(KAIRA_GENERATED_UI_HEADERS "")

function(kaira_embed_ui_text INPUT_PATH HEADER_FILE SYMBOL_NAME)
    set(HEADER_OUT "${KAIRA_UI_THEME_HEADER_DIR}/${HEADER_FILE}")
    add_custom_command(
        OUTPUT "${HEADER_OUT}"
        COMMAND ${CMAKE_COMMAND}
            -DINPUT_FILE=${INPUT_PATH}
            -DOUTPUT_HPP=${HEADER_OUT}
            -DSYMBOL_NAME=${SYMBOL_NAME}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedText.cmake"
        DEPENDS "${INPUT_PATH}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedText.cmake"
        COMMENT "Embedding RmlUi asset ${HEADER_FILE}"
        VERBATIM
    )
    set(KAIRA_GENERATED_UI_HEADERS "${KAIRA_GENERATED_UI_HEADERS};${HEADER_OUT}" PARENT_SCOPE)
endfunction()

function(kaira_embed_ui_binary INPUT_PATH HEADER_FILE SYMBOL_NAME)
    set(HEADER_OUT "${KAIRA_UI_THEME_HEADER_DIR}/${HEADER_FILE}")
    add_custom_command(
        OUTPUT "${HEADER_OUT}"
        COMMAND ${CMAKE_COMMAND}
            -DINPUT_FILE=${INPUT_PATH}
            -DOUTPUT_HPP=${HEADER_OUT}
            -DSYMBOL_NAME=${SYMBOL_NAME}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
        DEPENDS "${INPUT_PATH}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
        COMMENT "Embedding RmlUi binary asset ${HEADER_FILE}"
        VERBATIM
    )
    set(KAIRA_GENERATED_UI_HEADERS "${KAIRA_GENERATED_UI_HEADERS};${HEADER_OUT}" PARENT_SCOPE)
endfunction()

kaira_embed_ui_text("${CMAKE_CURRENT_SOURCE_DIR}/ui/kaira_default.rcss" kaira_default_theme_rcss.hpp kKairaDefaultThemeRcss)
kaira_embed_ui_binary("${CMAKE_CURRENT_SOURCE_DIR}/ui/fonts/Cantarell-Regular.otf" kaira_fallback_font.hpp kKairaFallbackFontBytes)
kaira_embed_ui_text("${CMAKE_CURRENT_SOURCE_DIR}/ui/templates/dialog.rml" kaira_template_dialog_rml.hpp kKairaTemplateDialogRml)
kaira_embed_ui_text("${CMAKE_CURRENT_SOURCE_DIR}/ui/templates/confirm_modal.rml" kaira_template_confirm_modal_rml.hpp kKairaTemplateConfirmModalRml)
kaira_embed_ui_text("${CMAKE_CURRENT_SOURCE_DIR}/ui/templates/card.rml" kaira_template_card_rml.hpp kKairaTemplateCardRml)
kaira_embed_ui_text("${CMAKE_CURRENT_SOURCE_DIR}/ui/templates/stat_chip.rml" kaira_template_stat_chip_rml.hpp kKairaTemplateStatChipRml)
kaira_embed_ui_text("${CMAKE_CURRENT_SOURCE_DIR}/ui/templates/toast.rml" kaira_template_toast_rml.hpp kKairaTemplateToastRml)
add_custom_target(kaira_runtime_ui_theme DEPENDS ${KAIRA_GENERATED_UI_HEADERS})

file(GLOB KAIRA_LUA_SOURCES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/lua/*.c")
file(GLOB KAIRA_TMXLITE_SOURCES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/third_party/tmxlite/src/*.cpp"
    "${PROJECT_SOURCE_DIR}/third_party/tmxlite/src/detail/pugixml.cpp"
)

add_library(kaira_miniz STATIC
    "${PROJECT_SOURCE_DIR}/third_party/miniz/miniz.c"
)
target_include_directories(kaira_miniz
    PUBLIC
        "${PROJECT_SOURCE_DIR}/third_party/miniz"
)

add_library(kaira_tmxlite STATIC ${KAIRA_TMXLITE_SOURCES})
target_include_directories(kaira_tmxlite
    PUBLIC
        ${PROJECT_SOURCE_DIR}/third_party/tmxlite/include
    PRIVATE
        ${PROJECT_SOURCE_DIR}/third_party/tmxlite/src
)
target_compile_definitions(kaira_tmxlite PUBLIC TMXLITE_STATIC)
target_link_libraries(kaira_tmxlite PRIVATE kaira_miniz)

set(KAIRA_PREV_BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
set(RMLUI_FONT_ENGINE "freetype" CACHE STRING "" FORCE)
set(RMLUI_LUA_BINDINGS OFF CACHE BOOL "" FORCE)
set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
set(RMLUI_THIRDPARTY_CONTAINERS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rmlui ${CMAKE_CURRENT_BINARY_DIR}/rmlui EXCLUDE_FROM_ALL)
if(DEFINED KAIRA_PREV_BUILD_SHARED_LIBS)
    set(BUILD_SHARED_LIBS ${KAIRA_PREV_BUILD_SHARED_LIBS} CACHE BOOL "" FORCE)
else()
    unset(BUILD_SHARED_LIBS CACHE)
endif()

add_library(kaira_runtime STATIC
    src/asset_source.cpp
    src/audio_engine.cpp
    src/camera2d_helpers.cpp
    src/directory_asset_source.cpp
    src/engine.cpp
    src/font_loader.cpp
    src/frame_timer.cpp
    src/input.cpp
    src/lighting2d.cpp
    src/particle_system.cpp
    src/physics_world.cpp
    src/property_animation.cpp
    src/resource_manager.cpp
    src/rmlui_builtin_templates.cpp
    src/rmlui_file_interface.cpp
    src/rmlui_input.cpp
    src/rmlui_system_interface.cpp
    src/rmlui_theme_icons.cpp
    src/rmlui_vulkan_backend.cpp
    src/runtime_scene.cpp
    src/script_api.cpp
    src/script_bindings_audio.cpp
    src/script_bindings_components.cpp
    src/script_bindings_entity.cpp
    src/script_bindings_input.cpp
    src/script_bindings_tween.cpp
    src/script_bindings_ui.cpp
    src/script_engine.cpp
    src/shader_loader.cpp
    src/signal_dispatcher.cpp
    src/sprite_animation.cpp
    src/sprite_batch.cpp
    src/system_font.cpp
    src/tilemap_loader.cpp
    src/tween.cpp
    src/ui_context.cpp
    src/vulkan_buffer.cpp
    src/vulkan_renderer.cpp
    src/vulkan_texture.cpp
    src/zip_asset_source.cpp
    ${KAIRA_LUA_SOURCES}
)
add_library(kaira::runtime ALIAS kaira_runtime)
add_dependencies(kaira_runtime kaira_runtime_shaders kaira_runtime_ui_theme)

target_include_directories(kaira_runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/third_party/entt
    PRIVATE
        ${KAIRA_SHADER_HEADER_DIR}
        ${KAIRA_UI_THEME_HEADER_DIR}
        ${PROJECT_SOURCE_DIR}/third_party/lua
        ${PROJECT_SOURCE_DIR}/third_party/miniaudio
        ${PROJECT_SOURCE_DIR}/third_party/stb
)

target_link_libraries(kaira_runtime
    PUBLIC
        kaira::shared
    PRIVATE
        kaira_miniz
        kaira_tmxlite
        rmlui_core
        SDL3::SDL3
        Vulkan::Vulkan
        box2d::box2d
        Freetype::Freetype
)

if(WIN32)
    target_compile_definitions(kaira_runtime PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

if(UNIX AND NOT APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(kaira_runtime PRIVATE Threads::Threads m dl)
endif()

option(KAIRA_MINGW_STATIC_STDLIB "Statically link libgcc, libstdc++, and winpthread on MinGW builds" ON)
option(KAIRA_RUNNER_EMBED_DEFAULT_ICON "Embed the default Kaira logo into kaira_runtime_runner" ON)

if(KAIRA_BUILD_RUNTIME_RUNNER)
    add_executable(kaira_runtime_runner
        runner/main.cpp
    )
    if(KAIRA_RUNNER_EMBED_DEFAULT_ICON)
        set(KAIRA_RUNNER_DEFAULT_ICON_PNG "${PROJECT_SOURCE_DIR}/editor/icons/io.github.terra2o.kaira-128.png")
        set(KAIRA_RUNNER_DEFAULT_ICON_ICO "${PROJECT_SOURCE_DIR}/editor/icons/io.github.terra2o.kaira.ico")
        if(EXISTS "${KAIRA_RUNNER_DEFAULT_ICON_PNG}")
            # keep trademarked Kaira logo out of kaira_runtime so MIT game binaries do not embed it
            set(KAIRA_RUNNER_ICON_HPP "${CMAKE_CURRENT_BINARY_DIR}/generated/kaira_runner_default_icon.hpp")
            add_custom_command(
                OUTPUT "${KAIRA_RUNNER_ICON_HPP}"
                COMMAND ${CMAKE_COMMAND}
                    -DINPUT_FILE=${KAIRA_RUNNER_DEFAULT_ICON_PNG}
                    -DOUTPUT_HPP=${KAIRA_RUNNER_ICON_HPP}
                    -DSYMBOL_NAME=kKairaDefaultWindowIconBytes
                    -DSPDX_LICENSE=LicenseRef-Kaira-Trademark
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
                DEPENDS "${KAIRA_RUNNER_DEFAULT_ICON_PNG}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
                COMMENT "Embedding default Kaira runner window icon"
                VERBATIM
            )
            add_custom_target(kaira_runner_default_icon DEPENDS "${KAIRA_RUNNER_ICON_HPP}")
            add_dependencies(kaira_runtime_runner kaira_runner_default_icon)
            target_include_directories(kaira_runtime_runner PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
            target_compile_definitions(kaira_runtime_runner PRIVATE KAIRA_RUNNER_HAS_DEFAULT_ICON=1)
        endif()
        if(WIN32 AND EXISTS "${KAIRA_RUNNER_DEFAULT_ICON_ICO}")
            target_sources(kaira_runtime_runner PRIVATE runner/kaira_runner.rc)
        endif()
    endif()
    if(WIN32 AND KAIRA_WINDOWS_GUI_SUBSYSTEM)
        set_target_properties(kaira_runtime_runner PROPERTIES WIN32_EXECUTABLE TRUE)
        if(MSVC)
            target_link_options(kaira_runtime_runner PRIVATE /ENTRY:mainCRTStartup)
        endif()
    endif()
    if(MINGW AND KAIRA_MINGW_STATIC_STDLIB)
        target_link_options(kaira_runtime_runner PRIVATE
            -static-libgcc
            -static-libstdc++
            -Wl,-Bstatic,--whole-archive
            -lwinpthread
            -Wl,--no-whole-archive
            -Wl,-Bdynamic
        )
    endif()
    target_link_libraries(kaira_runtime_runner
        PRIVATE
            kaira::runtime
    )
    include(GNUInstallDirs)
    install(TARGETS kaira_runtime_runner
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
