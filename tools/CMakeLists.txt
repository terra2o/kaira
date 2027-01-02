# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})
set(QT_MAJOR_VERSION 6)
include(KDEInstallDirs6)

find_package(Qt6 REQUIRED COMPONENTS Core Gui)
find_package(KF6 REQUIRED COMPONENTS
    CoreAddons
    I18n
    Archive
)

add_executable(kaira_export
    src/export_main.cpp
    ${CMAKE_SOURCE_DIR}/editor/src/projectexporter.cpp
    ${CMAKE_SOURCE_DIR}/editor/src/winpeicon.cpp
)

target_include_directories(kaira_export PRIVATE
    ${CMAKE_SOURCE_DIR}/editor/src
)

target_link_libraries(kaira_export PRIVATE
    kaira::shared
    Qt6::Core
    Qt6::Gui
    KF6::CoreAddons
    KF6::I18n
    KF6::Archive
)

target_compile_definitions(kaira_export PRIVATE
    KAIRA_VERSION="${PROJECT_VERSION}"
)

add_executable(kaira_asset_pipeline
    src/asset_pipeline_main.cpp
)

target_link_libraries(kaira_asset_pipeline PRIVATE
    kaira::shared
    Qt6::Core
    KF6::CoreAddons
    KF6::I18n
)

target_compile_definitions(kaira_asset_pipeline PRIVATE
    KAIRA_VERSION="${PROJECT_VERSION}"
)

install(TARGETS kaira_export kaira_asset_pipeline
    ${KDE_INSTALL_TARGETS_DEFAULT_ARGS}
)
