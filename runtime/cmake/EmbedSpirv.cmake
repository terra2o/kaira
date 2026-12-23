# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: MIT

# generates a C++ header containing a SPIR-V binary as a uint32_t array.
# expected variables passed via -D:
#   INPUT_SPV   - path to compiled .spv file
#   OUTPUT_HPP  - path to generated .hpp file
#   ARRAY_NAME  - C++ identifier for the array

if(NOT DEFINED INPUT_SPV OR NOT DEFINED OUTPUT_HPP OR NOT DEFINED ARRAY_NAME)
    message(FATAL_ERROR "EmbedSpirv.cmake requires INPUT_SPV, OUTPUT_HPP, and ARRAY_NAME")
endif()

file(READ "${INPUT_SPV}" HEX_DATA HEX)
string(LENGTH "${HEX_DATA}" HEX_LEN)

math(EXPR BYTE_COUNT "${HEX_LEN} / 2")
math(EXPR REMAINDER "${BYTE_COUNT} % 4")
if(NOT REMAINDER EQUAL 0)
    message(FATAL_ERROR "SPIR-V binary '${INPUT_SPV}' size (${BYTE_COUNT} bytes) is not a multiple of 4")
endif()

math(EXPR WORD_COUNT "${BYTE_COUNT} / 4")

set(WORDS "")
math(EXPR LAST_INDEX "${WORD_COUNT} - 1")
foreach(I RANGE 0 ${LAST_INDEX})
    math(EXPR OFFSET "${I} * 8")
    string(SUBSTRING "${HEX_DATA}" ${OFFSET} 8 WORD_LE)
    # SPIR-V is little-endian; swap bytes from raw hex stream into a 32-bit literal
    string(SUBSTRING "${WORD_LE}" 0 2 B0)
    string(SUBSTRING "${WORD_LE}" 2 2 B1)
    string(SUBSTRING "${WORD_LE}" 4 2 B2)
    string(SUBSTRING "${WORD_LE}" 6 2 B3)
    string(APPEND WORDS "0x${B3}${B2}${B1}${B0}, ")
    math(EXPR WRAP "(${I} + 1) % 8")
    if(WRAP EQUAL 0)
        string(APPEND WORDS "\n    ")
    endif()
endforeach()

set(HEADER_CONTENT
"// SPDX-FileCopyrightText: 2026 Muhammet Taha \"terra2o\" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstdint>

namespace kaira::runtime::shaders
{

inline constexpr std::array<uint32_t, ${WORD_COUNT}> ${ARRAY_NAME} = {
    ${WORDS}
};

} // namespace kaira::runtime::shaders
")

get_filename_component(OUTPUT_DIR "${OUTPUT_HPP}" DIRECTORY)
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_HPP}" "${HEADER_CONTENT}")
