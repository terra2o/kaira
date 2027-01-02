# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})
set(QT_MAJOR_VERSION 6)
include(KDEInstallDirs6)
include(ECMInstallIcons)

find_package(Qt6 REQUIRED COMPONENTS Widgets GuiPrivate)
find_package(KF6 REQUIRED COMPONENTS
    CoreAddons
    I18n
    XmlGui
    Config
    ConfigWidgets
    WidgetsAddons
    KIO
    Crash
    Notifications
    IconThemes
    ColorScheme
    TextEditor
    ThreadWeaver
    FileMetaData
    Archive
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

add_executable(kaira_editor
    src/main.cpp
    src/mainwindow.cpp
    src/notifications.cpp
    src/settingsdialog.cpp
    src/nativewindowhandle.cpp
    src/uipreviewwindow.cpp
    src/uiworkspacewidget.cpp
    src/viewporttools.cpp
    src/viewportwindow.cpp
    src/scenehierarchywidget.cpp
    src/selectionutils.cpp
    src/inspectorwidget.cpp
    src/inspectorwidget_animation.cpp
    src/inspectorwidget_lighting.cpp
    src/inspectorwidget_particles.cpp
    src/inspectorwidget_physics.cpp
    src/inspectorwidget_scripts.cpp
    src/inspectorwidget_signals.cpp
    src/inspectorwidget_sprite.cpp
    src/atlasregiondialog.cpp
    src/luacompletionmodel.cpp
    src/animationtimelinewidget.cpp
    src/filesystemwidget.cpp
    src/jobmanager.cpp
    src/thumbnailprovider.cpp
    src/assetmetadataprovider.cpp
    src/cppprojecttemplate.cpp
    src/exportdialog.cpp
    src/exporttemplatedownloader.cpp
    src/outputlogwidget.cpp
    src/projectbuilder.cpp
    src/projectexporter.cpp
    src/scripteditorwidget.cpp
    src/toolrunner.cpp
    src/undocommands.cpp
    src/updatechecker.cpp
    src/updateinstaller.cpp
    src/updateversion.cpp
    src/winpeicon.cpp
    src/kairaeditor.qrc
)

kconfig_add_kcfg_files(kaira_editor GENERATE_MOC src/kairaeditorsettings.kcfgc)

target_include_directories(kaira_editor PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(kaira_editor PRIVATE
    kaira::runtime
    Qt6::Widgets
    Qt6::GuiPrivate
    KF6::CoreAddons
    KF6::I18n
    KF6::XmlGui
    KF6::ConfigCore
    KF6::ConfigWidgets
    KF6::WidgetsAddons
    KF6::KIOGui
    KF6::KIOWidgets
    KF6::Crash
    KF6::Notifications
    KF6::IconThemes
    KF6::ColorScheme
    KF6::TextEditor
    KF6::ThreadWeaver
    KF6::FileMetaData
    KF6::Archive
)

target_compile_definitions(kaira_editor PRIVATE
    KAIRA_VERSION="${PROJECT_VERSION}"
    KAIRA_DEFAULT_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

if(WIN32)
    target_sources(kaira_editor PRIVATE src/kaira_editor.rc)
endif()

if(WIN32 AND KAIRA_WINDOWS_GUI_SUBSYSTEM)
    set_target_properties(kaira_editor PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MSVC)
        target_link_options(kaira_editor PRIVATE /ENTRY:mainCRTStartup)
    endif()
endif()

install(TARGETS kaira_editor
    ${KDE_INSTALL_TARGETS_DEFAULT_ARGS}
)
install(FILES io.github.terra2o.kaira.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES io.github.terra2o.kaira.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES src/kaira_editor.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
if(WIN32)
    install(FILES
        color-schemes/BreezeLight.colors
        color-schemes/BreezeDark.colors
        DESTINATION ${KDE_INSTALL_DATADIR}/color-schemes
    )
endif()
ecm_install_icons(
    ICONS icons/sc-apps-io.github.terra2o.kaira.svg
    DESTINATION ${KDE_INSTALL_ICONDIR}
    THEME hicolor
)

find_package(KF6DocTools QUIET)
if(KF6DocTools_FOUND)
    add_subdirectory(${CMAKE_SOURCE_DIR}/doc ${CMAKE_BINARY_DIR}/doc)
endif()
