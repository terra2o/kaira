// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/math.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <istream>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kaira::shared::detail
{

/// upper bound for a single length-prefixed string in cooked binary files (64 MiB)
inline constexpr std::uint32_t kMaxBinaryStringBytes = 64u * 1024u * 1024u;
/// upper bound for a single array/list element count in cooked binary files
inline constexpr std::uint32_t kMaxBinaryContainerCount = 1000000u;

/// little-endian binary writer targeting either a `std::ostream` or a byte vector
class BinaryWriter
{
public:
    explicit BinaryWriter(std::ostream &out)
        : m_stream(&out)
    {
    }

    explicit BinaryWriter(std::vector<std::uint8_t> &out)
        : m_buffer(&out)
    {
    }

    bool writeBytes(const void *data, std::size_t size)
    {
        if (m_failed) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (m_buffer != nullptr) {
            const auto *bytes = static_cast<const std::uint8_t *>(data);
            m_buffer->insert(m_buffer->end(), bytes, bytes + size);
            return true;
        }
        m_stream->write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
        if (!m_stream->good()) {
            m_failed = true;
            m_error = "write error while writing binary data";
            return false;
        }
        return true;
    }

    bool writeU8(std::uint8_t value)
    {
        return writeBytes(&value, 1);
    }

    bool writeBool(bool value)
    {
        return writeU8(value ? 1u : 0u);
    }

    bool writeU32(std::uint32_t value)
    {
        const std::uint8_t bytes[4] = {
            static_cast<std::uint8_t>(value & 0xFFu),
            static_cast<std::uint8_t>((value >> 8) & 0xFFu),
            static_cast<std::uint8_t>((value >> 16) & 0xFFu),
            static_cast<std::uint8_t>((value >> 24) & 0xFFu),
        };
        return writeBytes(bytes, sizeof(bytes));
    }

    bool writeI32(std::int32_t value)
    {
        return writeU32(std::bit_cast<std::uint32_t>(value));
    }

    bool writeU64(std::uint64_t value)
    {
        const std::uint8_t bytes[8] = {
            static_cast<std::uint8_t>(value & 0xFFu),
            static_cast<std::uint8_t>((value >> 8) & 0xFFu),
            static_cast<std::uint8_t>((value >> 16) & 0xFFu),
            static_cast<std::uint8_t>((value >> 24) & 0xFFu),
            static_cast<std::uint8_t>((value >> 32) & 0xFFu),
            static_cast<std::uint8_t>((value >> 40) & 0xFFu),
            static_cast<std::uint8_t>((value >> 48) & 0xFFu),
            static_cast<std::uint8_t>((value >> 56) & 0xFFu),
        };
        return writeBytes(bytes, sizeof(bytes));
    }

    bool writeF32(float value)
    {
        return writeU32(std::bit_cast<std::uint32_t>(value));
    }

    bool writeVec2(const Vec2 &value)
    {
        return writeF32(value.x) && writeF32(value.y);
    }

    bool writeVec4(const Vec4 &value)
    {
        return writeF32(value.x) && writeF32(value.y) && writeF32(value.z) && writeF32(value.w);
    }

    bool writeString(std::string_view value)
    {
        if (value.size() > kMaxBinaryStringBytes) {
            return fail("string exceeds maximum binary size");
        }
        if (!writeU32(static_cast<std::uint32_t>(value.size()))) {
            return false;
        }
        return writeBytes(value.data(), value.size());
    }

    bool writeCount(std::size_t count, const char *label)
    {
        if (count > kMaxBinaryContainerCount) {
            return fail(std::string(label) + " count exceeds maximum binary limit");
        }
        return writeU32(static_cast<std::uint32_t>(count));
    }

    [[nodiscard]] bool failed() const
    {
        return m_failed;
    }

    [[nodiscard]] const std::string &error() const
    {
        return m_error;
    }

    bool fail(std::string message)
    {
        m_failed = true;
        m_error = std::move(message);
        return false;
    }

private:
    std::ostream *m_stream = nullptr;
    std::vector<std::uint8_t> *m_buffer = nullptr;
    bool m_failed = false;
    std::string m_error;
};

/// bounds-checked little-endian binary reader targeting either a `std::istream` or a byte span
class BinaryReader
{
public:
    explicit BinaryReader(std::istream &in)
        : m_stream(&in)
    {
    }

    explicit BinaryReader(std::span<const std::uint8_t> bytes)
        : m_bytes(bytes)
    {
    }

    bool readBytes(void *dst, std::size_t size)
    {
        if (m_failed) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (m_stream != nullptr) {
            m_stream->read(static_cast<char *>(dst), static_cast<std::streamsize>(size));
            if (static_cast<std::size_t>(m_stream->gcount()) != size) {
                return fail("unexpected end of binary data");
            }
            return true;
        }
        if (size > m_bytes.size() - m_offset) {
            return fail("unexpected end of binary buffer");
        }
        std::memcpy(dst, m_bytes.data() + m_offset, size);
        m_offset += size;
        return true;
    }

    bool readU8(std::uint8_t &out)
    {
        return readBytes(&out, 1);
    }

    bool readBool(bool &out)
    {
        std::uint8_t raw = 0;
        if (!readU8(raw)) {
            return false;
        }
        if (raw > 1u) {
            return fail("invalid boolean byte in binary data");
        }
        out = (raw != 0u);
        return true;
    }

    bool readU32(std::uint32_t &out)
    {
        std::uint8_t bytes[4] = {};
        if (!readBytes(bytes, sizeof(bytes))) {
            return false;
        }
        out = static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) | (static_cast<std::uint32_t>(bytes[2]) << 16)
            | (static_cast<std::uint32_t>(bytes[3]) << 24);
        return true;
    }

    bool readI32(std::int32_t &out)
    {
        std::uint32_t raw = 0;
        if (!readU32(raw)) {
            return false;
        }
        out = std::bit_cast<std::int32_t>(raw);
        return true;
    }

    bool readU64(std::uint64_t &out)
    {
        std::uint8_t bytes[8] = {};
        if (!readBytes(bytes, sizeof(bytes))) {
            return false;
        }
        out = static_cast<std::uint64_t>(bytes[0]) | (static_cast<std::uint64_t>(bytes[1]) << 8) | (static_cast<std::uint64_t>(bytes[2]) << 16)
            | (static_cast<std::uint64_t>(bytes[3]) << 24) | (static_cast<std::uint64_t>(bytes[4]) << 32) | (static_cast<std::uint64_t>(bytes[5]) << 40)
            | (static_cast<std::uint64_t>(bytes[6]) << 48) | (static_cast<std::uint64_t>(bytes[7]) << 56);
        return true;
    }

    bool readF32(float &out)
    {
        std::uint32_t raw = 0;
        if (!readU32(raw)) {
            return false;
        }
        out = std::bit_cast<float>(raw);
        return true;
    }

    bool readVec2(Vec2 &out)
    {
        return readF32(out.x) && readF32(out.y);
    }

    bool readVec4(Vec4 &out)
    {
        return readF32(out.x) && readF32(out.y) && readF32(out.z) && readF32(out.w);
    }

    bool readString(std::string &out)
    {
        std::uint32_t length = 0;
        if (!readU32(length)) {
            return false;
        }
        if (length > kMaxBinaryStringBytes) {
            return fail("string length exceeds maximum binary limit");
        }
        // reject bogus huge lengths before allocating when reading from a memory span
        if (m_stream == nullptr && length > m_bytes.size() - m_offset) {
            return fail("truncated string payload in binary buffer");
        }
        std::string result(length, '\0');
        if (length > 0 && !readBytes(result.data(), length)) {
            return false;
        }
        out = std::move(result);
        return true;
    }

    bool readCount(std::uint32_t &out, const char *label)
    {
        if (!readU32(out)) {
            return false;
        }
        if (out > kMaxBinaryContainerCount) {
            return fail(std::string(label) + " count exceeds maximum binary limit");
        }
        return true;
    }

    [[nodiscard]] bool atEnd()
    {
        if (m_stream != nullptr) {
            return m_stream->peek() == std::char_traits<char>::eof();
        }
        return m_offset == m_bytes.size();
    }

    bool fail(std::string message)
    {
        m_failed = true;
        m_error = std::move(message);
        return false;
    }

    [[nodiscard]] const std::string &error() const
    {
        return m_error;
    }

private:
    std::istream *m_stream = nullptr;
    std::span<const std::uint8_t> m_bytes;
    std::size_t m_offset = 0;
    bool m_failed = false;
    std::string m_error;
};

} // namespace kaira::shared::detail
