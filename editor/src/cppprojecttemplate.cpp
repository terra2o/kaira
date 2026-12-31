// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cppprojecttemplate.h"

namespace cppprojecttemplate
{

QByteArray generateCMakeLists(const QString &projectName, const QString &targetName)
{
    const QString text = QStringLiteral(
                             "cmake_minimum_required(VERSION 3.21)\n"
                             "project(%1 LANGUAGES C CXX)\n"
                             "\n"
                             "set(CMAKE_CXX_STANDARD 20)\n"
                             "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
                             "set(CMAKE_CXX_EXTENSIONS OFF)\n"
                             "\n"
                             "set(KAIRA_BUILD_EDITOR OFF CACHE BOOL \"\" FORCE)\n"
                             "set(KAIRA_BUILD_TOOLS OFF CACHE BOOL \"\" FORCE)\n"
                             "set(KAIRA_BUILD_RUNTIME_RUNNER OFF CACHE BOOL \"\" FORCE)\n"
                             "set(KAIRA_BUILD_TESTS OFF CACHE BOOL \"\" FORCE)\n"
                             "\n"
                             "set(KAIRA_SOURCE_DIR \"\" CACHE PATH \"Path to the Kaira source directory\")\n"
                             "if(KAIRA_SOURCE_DIR AND EXISTS \"${KAIRA_SOURCE_DIR}/CMakeLists.txt\")\n"
                             "    add_subdirectory(\"${KAIRA_SOURCE_DIR}\" \"${CMAKE_BINARY_DIR}/kaira\" EXCLUDE_FROM_ALL)\n"
                             "elseif(EXISTS \"${CMAKE_CURRENT_SOURCE_DIR}/external/kaira/CMakeLists.txt\")\n"
                             "    add_subdirectory(\"${CMAKE_CURRENT_SOURCE_DIR}/external/kaira\" \"${CMAKE_BINARY_DIR}/kaira\" EXCLUDE_FROM_ALL)\n"
                             "else()\n"
                             "    message(FATAL_ERROR \"Set -DKAIRA_SOURCE_DIR=/path/to/kaira or place Kaira at external/kaira\")\n"
                             "endif()\n"
                             "\n"
                             "add_executable(%2\n"
                             "    src/main.cpp\n"
                             ")\n"
                             "\n"
                             "target_link_libraries(%2 PRIVATE kaira::runtime)\n")
                             .arg(projectName, targetName);
    return text.toUtf8();
}

QByteArray generateMainCpp(bool enableLua)
{
    const QString scriptsLine = enableLua ? QStringLiteral(
                                                "    engine.setScriptsEnabled(true);\n"
                                                "    engine.scripts().setBasePath(projectDir.string());\n")
                                          : QStringLiteral("    engine.setScriptsEnabled(false);\n");

    const QString text = QStringLiteral(
                             "#include \"kaira/runtime/engine.hpp\"\n"
                             "#include \"kaira/shared/project_serializer.hpp\"\n"
                             "\n"
                             "#include <filesystem>\n"
                             "#include <iostream>\n"
                             "#include <string>\n"
                             "#include <string_view>\n"
                             "#include <system_error>\n"
                             "\n"
                             "int main(int argc, char *argv[])\n"
                             "{\n"
                             "    std::filesystem::path projectPath = \"project.kaira\";\n"
                             "    for (int i = 1; i < argc; ++i) {\n"
                             "        const std::string_view arg(argv[i]);\n"
                             "        if (arg.starts_with(\"--\")) {\n"
                             "            continue;\n"
                             "        }\n"
                             "        projectPath = std::filesystem::path(arg);\n"
                             "        break;\n"
                             "    }\n"
                             "\n"
                             "    std::error_code ec;\n"
                             "    const std::filesystem::path absProjectPath = std::filesystem::absolute(projectPath, ec);\n"
                             "    const std::filesystem::path projectDir = ec ? projectPath.parent_path() : absProjectPath.parent_path();\n"
                             "\n"
                             "    kaira::shared::Project project;\n"
                             "    const auto loadResult = kaira::shared::loadProject(projectPath.string(), project);\n"
                             "    if (!loadResult.ok) {\n"
                             "        std::cerr << \"failed to load project '\" << projectPath.string() << \"': \" << loadResult.error << '\\n';\n"
                             "        return 1;\n"
                             "    }\n"
                             "\n"
                             "    const std::string title = project.name.empty() ? \"Kaira Game\" : project.name;\n"
                             "    kaira::runtime::Engine engine;\n"
                             "    if (!engine.init(title.c_str(), 1280, 720)) {\n"
                             "        return 1;\n"
                             "    }\n"
                             "\n"
                             "%1"
                             "    engine.resources().setProjectRoot(projectDir);\n"
                             "    engine.resources().setDefaultTextureFilter(project.textureFilter);\n"
                             "    engine.physics().setGravity(project.gravity);\n"
                             "\n"
                             "    engine.setUpdateCallback([](double dt) {\n"
                             "        (void)dt;\n"
                             "    });\n"
                             "\n"
                             "    engine.setFixedUpdateCallback([](double fixedDt) {\n"
                             "        (void)fixedDt;\n"
                             "    });\n"
                             "\n"
                             "    if (!project.entryScene.empty()) {\n"
                             "        std::filesystem::path scenePath(project.entryScene);\n"
                             "        if (scenePath.is_relative()) {\n"
                             "            scenePath = projectDir / scenePath;\n"
                             "        }\n"
                             "        std::string sceneError;\n"
                             "        if (!engine.loadScene(scenePath.string(), &sceneError)) {\n"
                             "            std::cerr << \"failed to load scene '\" << scenePath.string() << \"': \" << sceneError << '\\n';\n"
                             "            engine.shutdown();\n"
                             "            return 1;\n"
                             "        }\n"
                             "    }\n"
                             "\n"
                             "    while (engine.pollEvents()) {\n"
                             "        engine.update();\n"
                             "        engine.renderFrame();\n"
                             "    }\n"
                             "\n"
                             "    engine.shutdown();\n"
                             "    return 0;\n"
                             "}\n")
                             .arg(scriptsLine);
    return text.toUtf8();
}

QByteArray generateHeader(const QString &className)
{
    const QString text = QStringLiteral(
                             "#pragma once\n"
                             "\n"
                             "class %1\n"
                             "{\n"
                             "public:\n"
                             "    %1() = default;\n"
                             "\n"
                             "    void update(double dt);\n"
                             "};\n")
                             .arg(className);
    return text.toUtf8();
}

QByteArray generateSource(const QString &className, const QString &headerFileName)
{
    const QString text = QStringLiteral(
                             "#include \"%1\"\n"
                             "\n"
                             "void %2::update(double dt)\n"
                             "{\n"
                             "    (void)dt;\n"
                             "}\n")
                             .arg(headerFileName, className);
    return text.toUtf8();
}

} // namespace cppprojecttemplate
