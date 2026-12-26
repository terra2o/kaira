# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

add_executable(test_project_serializer shared/test_project_serializer.cpp)
target_link_libraries(test_project_serializer PRIVATE kaira::shared)
add_test(NAME shared.project_serializer COMMAND test_project_serializer)

add_executable(test_scene_serializer shared/test_scene_serializer.cpp)
target_link_libraries(test_scene_serializer PRIVATE kaira::shared)
add_test(NAME shared.scene_serializer COMMAND test_scene_serializer)

add_executable(test_shared_math shared/test_shared_math.cpp)
target_link_libraries(test_shared_math PRIVATE kaira::shared)
add_test(NAME shared.math COMMAND test_shared_math)
