# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(KF6 REQUIRED COMPONENTS CoreAddons)

set(CMAKE_AUTOMOC ON)

add_executable(kaira_editor
    src/main.cpp
)

target_link_libraries(kaira_editor PRIVATE
    kaira::runtime
    Qt6::Widgets
    KF6::CoreAddons
)
