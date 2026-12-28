# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

# generates a C++ header containing a UTF-8 text file as an inline constexpr std::string_view.
# expected variables passed via -D:
#   INPUT_FILE  - path to source text file
#   OUTPUT_HPP  - path to generated .hpp file
#   SYMBOL_NAME - C++ identifier for the std::string_view

if(NOT DEFINED INPUT_FILE OR NOT DEFINED OUTPUT_HPP OR NOT DEFINED SYMBOL_NAME)
    message(FATAL_ERROR "EmbedText.cmake requires INPUT_FILE, OUTPUT_HPP, and SYMBOL_NAME")
endif()

file(READ "${INPUT_FILE}" TEXT_DATA)

# normalize line endings and wrap in a raw string literal with a Kaira-specific delimiter
string(REPLACE "\r\n" "\n" TEXT_DATA "${TEXT_DATA}")
string(FIND "${TEXT_DATA}" ")kaira_text\"" HAS_DELIMITER_COLLISION)
if(NOT HAS_DELIMITER_COLLISION EQUAL -1)
    message(FATAL_ERROR "Input file '${INPUT_FILE}' contains reserved raw-string delimiter ')kaira_text\"'")
endif()

set(HEADER_CONTENT
"// SPDX-FileCopyrightText: 2026 Muhammet Taha \"terra2o\" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace kaira::runtime::ui_theme
{

inline constexpr std::string_view ${SYMBOL_NAME} = R\"kaira_text(${TEXT_DATA})kaira_text\";

} // namespace kaira::runtime::ui_theme
")

get_filename_component(OUTPUT_DIR "${OUTPUT_HPP}" DIRECTORY)
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_HPP}" "${HEADER_CONTENT}")
