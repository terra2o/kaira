# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

# generates a C++ header containing a binary file as an inline constexpr std::array<uint8_t, N>.
# expected variables passed via -D:
#   INPUT_FILE  - path to source binary file
#   OUTPUT_HPP  - path to generated .hpp file
#   SYMBOL_NAME - C++ identifier for the std::array

if(NOT DEFINED INPUT_FILE OR NOT DEFINED OUTPUT_HPP OR NOT DEFINED SYMBOL_NAME)
    message(FATAL_ERROR "EmbedBinary.cmake requires INPUT_FILE, OUTPUT_HPP, and SYMBOL_NAME")
endif()

if(NOT DEFINED SPDX_LICENSE)
    set(SPDX_LICENSE "MIT")
endif()

file(READ "${INPUT_FILE}" HEX_DATA HEX)
string(LENGTH "${HEX_DATA}" HEX_LEN)
math(EXPR BYTE_COUNT "${HEX_LEN} / 2")

if(BYTE_COUNT EQUAL 0)
    message(FATAL_ERROR "EmbedBinary.cmake: input file '${INPUT_FILE}' is empty")
endif()

# regex transform avoids slow per-byte cmake loops for font-sized binaries
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1, " BYTE_LIST "${HEX_DATA}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f], ){16})" "\\1\n    " BYTE_LIST "${BYTE_LIST}")

set(HEADER_CONTENT
"// SPDX-FileCopyrightText: 2026 Muhammet Taha \"terra2o\" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: ${SPDX_LICENSE}

#pragma once

#include <array>
#include <cstdint>

namespace kaira::runtime::ui_theme
{

inline constexpr std::array<uint8_t, ${BYTE_COUNT}> ${SYMBOL_NAME} = {
    ${BYTE_LIST}
};

} // namespace kaira::runtime::ui_theme
")

get_filename_component(OUTPUT_DIR "${OUTPUT_HPP}" DIRECTORY)
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_HPP}" "${HEADER_CONTENT}")
