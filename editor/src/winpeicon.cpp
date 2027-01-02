// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "winpeicon.h"

#include <KLocalizedString>

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{

constexpr uint16_t kRtIcon = 3;
constexpr uint16_t kRtGroupIcon = 14;

uint16_t readU16Le(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readU32Le(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void writeU16Le(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void writeU32Le(uint8_t *p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void appendU16Le(QByteArray &buf, uint16_t v)
{
    uint8_t raw[2];
    writeU16Le(raw, v);
    buf.append(reinterpret_cast<const char *>(raw), 2);
}

void appendU32Le(QByteArray &buf, uint32_t v)
{
    uint8_t raw[4];
    writeU32Le(raw, v);
    buf.append(reinterpret_cast<const char *>(raw), 4);
}

void appendZeros(QByteArray &buf, qsizetype count)
{
    if (count > 0) {
        buf.append(count, '\0');
    }
}

void alignBuffer(QByteArray &buf, qsizetype alignment)
{
    const qsizetype rem = buf.size() % alignment;
    if (rem != 0) {
        appendZeros(buf, alignment - rem);
    }
}

uint32_t alignUp(uint32_t value, uint32_t alignment)
{
    if (alignment == 0) {
        return value;
    }
    const uint32_t rem = value % alignment;
    return rem == 0 ? value : value + (alignment - rem);
}

QString loadIcoFileEntries(const QByteArray &bytes, const QString &iconPath, QList<winpeicon::IconImage> &outEntries)
{
    if (bytes.size() < 6) {
        return i18n("Icon file is too small: %1", iconPath);
    }
    const auto *data = reinterpret_cast<const uint8_t *>(bytes.constData());
    const uint16_t reserved = readU16Le(data);
    const uint16_t type = readU16Le(data + 2);
    const uint16_t count = readU16Le(data + 4);
    if (reserved != 0 || type != 1 || count == 0) {
        return i18n("Invalid ICO header in: %1", iconPath);
    }
    const qsizetype tableEnd = 6 + static_cast<qsizetype>(count) * 16;
    if (bytes.size() < tableEnd) {
        return i18n("Truncated ICO directory in: %1", iconPath);
    }

    QList<winpeicon::IconImage> entries;
    entries.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t *entryPtr = data + 6 + static_cast<qsizetype>(i) * 16;
        const uint8_t rawW = entryPtr[0];
        const uint8_t rawH = entryPtr[1];
        const uint8_t colorCount = entryPtr[2];
        const uint16_t planes = readU16Le(entryPtr + 4);
        const uint16_t bitCount = readU16Le(entryPtr + 6);
        const uint32_t imageSize = readU32Le(entryPtr + 8);
        const uint32_t imageOffset = readU32Le(entryPtr + 12);

        const uint64_t endOffset = static_cast<uint64_t>(imageOffset) + static_cast<uint64_t>(imageSize);
        if (imageSize == 0 || endOffset > static_cast<uint64_t>(bytes.size())) {
            return i18n("Truncated ICO image entry %1 in: %2", i, iconPath);
        }

        winpeicon::IconImage img;
        img.width = rawW == 0 ? 256u : static_cast<uint16_t>(rawW);
        img.height = rawH == 0 ? 256u : static_cast<uint16_t>(rawH);
        img.colorCount = colorCount;
        img.planes = planes == 0 ? 1u : planes;
        img.bitCount = bitCount == 0 ? 32u : bitCount;
        img.data = bytes.mid(static_cast<qsizetype>(imageOffset), static_cast<qsizetype>(imageSize));
        entries.append(img);
    }

    outEntries = std::move(entries);
    return {};
}

QString loadRasterIconEntries(const QString &iconPath, QList<winpeicon::IconImage> &outEntries)
{
    QImage source(iconPath);
    if (source.isNull()) {
        return i18n("Could not decode icon image: %1", iconPath);
    }

    const QImage rgbaSource = source.convertToFormat(QImage::Format_RGBA8888);
    static constexpr std::array<int, 7> kStandardSizes = {16, 24, 32, 48, 64, 128, 256};

    QList<winpeicon::IconImage> entries;
    entries.reserve(static_cast<qsizetype>(kStandardSizes.size()));
    for (int size : kStandardSizes) {
        const QImage scaled = rgbaSource.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QImage canvas(size, size, QImage::Format_RGBA8888);
        canvas.fill(Qt::transparent);
        const int drawX = (size - scaled.width()) / 2;
        const int drawY = (size - scaled.height()) / 2;
        for (int y = 0; y < scaled.height(); ++y) {
            std::memcpy(canvas.scanLine(drawY + y) + drawX * 4, scaled.constScanLine(y), static_cast<size_t>(scaled.width()) * 4);
        }

        QByteArray pngBytes;
        QBuffer buffer(&pngBytes);
        if (!buffer.open(QIODevice::WriteOnly) || !canvas.save(&buffer, "PNG")) {
            return i18n("Failed to encode %1x%1 PNG icon frame for: %2", size, iconPath);
        }

        winpeicon::IconImage img;
        img.width = static_cast<uint16_t>(size);
        img.height = static_cast<uint16_t>(size);
        img.planes = 1;
        img.bitCount = 32;
        img.colorCount = 0;
        img.data = std::move(pngBytes);
        entries.append(img);
    }

    outEntries = std::move(entries);
    return {};
}

#ifdef Q_OS_WIN

struct ResourceEntryId {
    bool isString = false;
    WORD id = 0;
    std::wstring name;
    WORD langId = 0;
};

struct ExistingIconCollection {
    bool currentNameIsString = false;
    WORD currentNameId = 0;
    std::wstring currentName;
    std::vector<ResourceEntryId> entries;
};

BOOL CALLBACK collectResourceLangProc(HMODULE, LPCWSTR, LPCWSTR, WORD langId, LONG_PTR lParam)
{
    auto *col = reinterpret_cast<ExistingIconCollection *>(lParam);
    ResourceEntryId entry;
    entry.isString = col->currentNameIsString;
    entry.id = col->currentNameId;
    entry.name = col->currentName;
    entry.langId = langId;
    col->entries.push_back(std::move(entry));
    return TRUE;
}

BOOL CALLBACK collectResourceNameProc(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR lParam)
{
    auto *col = reinterpret_cast<ExistingIconCollection *>(lParam);
    if (IS_INTRESOURCE(name)) {
        col->currentNameIsString = false;
        col->currentNameId = static_cast<WORD>(reinterpret_cast<ULONG_PTR>(name));
        col->currentName.clear();
        EnumResourceLanguagesW(module, type, name, collectResourceLangProc, lParam);
    } else {
        col->currentNameIsString = true;
        col->currentNameId = 0;
        col->currentName = name;
        EnumResourceLanguagesW(module, type, name, collectResourceLangProc, lParam);
    }
    return TRUE;
}

QString deleteExistingIconResources(HANDLE update, const QString &exePath, WORD type, const std::vector<ResourceEntryId> &entries)
{
    for (const auto &entry : entries) {
        LPCWSTR namePtr = entry.isString ? entry.name.c_str() : MAKEINTRESOURCEW(entry.id);
        if (!UpdateResourceW(update, MAKEINTRESOURCEW(type), namePtr, entry.langId, nullptr, 0)) {
            const DWORD err = GetLastError();
            EndUpdateResourceW(update, TRUE);
            return i18n("Failed to remove existing resource type %1 (lang %2) from %3 (Win32 error %4).", type, entry.langId, exePath, err);
        }
    }
    return {};
}

QString embedIconWithWin32(const QString &exePath, const QList<winpeicon::IconImage> &entries)
{
    const std::wstring wideExe = exePath.toStdWString();

    ExistingIconCollection existingIcons;
    ExistingIconCollection existingGroups;
    HMODULE module = LoadLibraryExW(wideExe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (module != nullptr) {
        EnumResourceNamesW(module, MAKEINTRESOURCEW(kRtIcon), collectResourceNameProc, reinterpret_cast<LONG_PTR>(&existingIcons));
        EnumResourceNamesW(module, MAKEINTRESOURCEW(kRtGroupIcon), collectResourceNameProc, reinterpret_cast<LONG_PTR>(&existingGroups));
        FreeLibrary(module);
    }

    HANDLE update = BeginUpdateResourceW(wideExe.c_str(), FALSE);
    if (update == nullptr) {
        return i18n("BeginUpdateResource failed for %1 (Win32 error %2).", exePath, GetLastError());
    }

    // delete every discovered (name, language) pair so non-neutral resources from rc.exe/windres do not linger
    if (const QString err = deleteExistingIconResources(update, exePath, kRtIcon, existingIcons.entries); !err.isEmpty()) {
        return err;
    }
    if (const QString err = deleteExistingIconResources(update, exePath, kRtGroupIcon, existingGroups.entries); !err.isEmpty()) {
        return err;
    }

    const WORD neutralLang = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);

    for (qsizetype i = 0; i < entries.size(); ++i) {
        const auto &entry = entries.at(i);
        const WORD iconId = static_cast<WORD>(i + 1);
        if (!UpdateResourceW(update,
                             MAKEINTRESOURCEW(kRtIcon),
                             MAKEINTRESOURCEW(iconId),
                             neutralLang,
                             const_cast<char *>(entry.data.constData()),
                             static_cast<DWORD>(entry.data.size()))) {
            const DWORD err = GetLastError();
            EndUpdateResourceW(update, TRUE);
            return i18n("Failed to write RT_ICON %1 to %2 (Win32 error %3).", iconId, exePath, err);
        }
    }

    const QByteArray groupData = winpeicon::buildGroupIconResource(entries, 1);
    if (!UpdateResourceW(update,
                         MAKEINTRESOURCEW(kRtGroupIcon),
                         MAKEINTRESOURCEW(1),
                         neutralLang,
                         const_cast<char *>(groupData.constData()),
                         static_cast<DWORD>(groupData.size()))) {
        const DWORD err = GetLastError();
        EndUpdateResourceW(update, TRUE);
        return i18n("Failed to write RT_GROUP_ICON to %1 (Win32 error %2).", exePath, err);
    }

    if (!EndUpdateResourceW(update, FALSE)) {
        return i18n("EndUpdateResource failed for %1 (Win32 error %2).", exePath, GetLastError());
    }
    return {};
}

#else

struct ResourceKey {
    bool isString = false;
    uint32_t id = 0;
    std::u16string name;

    bool operator<(const ResourceKey &other) const
    {
        if (isString != other.isString) {
            // PE resource directories list named entries before ID entries
            return isString;
        }
        if (isString) {
            return name < other.name;
        }
        return id < other.id;
    }
};

struct ResourceLeaf {
    uint32_t codePage = 0;
    uint32_t reserved = 0;
    QByteArray data;
};

using ResourceLangMap = std::map<ResourceKey, ResourceLeaf>;
using ResourceNameMap = std::map<ResourceKey, ResourceLangMap>;
using ResourceTypeMap = std::map<ResourceKey, ResourceNameMap>;

struct PeSection {
    size_t headerOffset = 0;
    std::array<char, 8> name{};
    uint32_t virtualSize = 0;
    uint32_t virtualAddress = 0;
    uint32_t sizeOfRawData = 0;
    uint32_t pointerToRawData = 0;
    uint32_t characteristics = 0;
};

struct PeInfo {
    size_t peOffset = 0;
    size_t coffOffset = 0;
    size_t optHeaderOffset = 0;
    uint16_t optHeaderSize = 0;
    bool isPe64 = false;
    size_t dataDirOffset = 0;
    uint32_t numDataDirs = 0;
    uint32_t sectionAlignment = 0;
    uint32_t fileAlignment = 0;
    uint32_t sizeOfImage = 0;
    uint32_t sizeOfHeaders = 0;
    size_t sectionTableOffset = 0;
    uint16_t numSections = 0;
    std::vector<PeSection> sections;
};

bool parsePeHeaders(const QByteArray &pe, PeInfo &out, QString *errorOut)
{
    auto fail = [errorOut](const QString &msg) {
        if (errorOut != nullptr) {
            *errorOut = msg;
        }
        return false;
    };

    if (pe.size() < 64) {
        return fail(i18n("Executable is too small to be a valid PE file."));
    }
    const auto *base = reinterpret_cast<const uint8_t *>(pe.constData());
    if (base[0] != 'M' || base[1] != 'Z') {
        return fail(i18n("Executable is missing the DOS MZ header."));
    }

    const uint32_t peOffset = readU32Le(base + 0x3C);
    if (static_cast<uint64_t>(peOffset) + 24 > static_cast<uint64_t>(pe.size())) {
        return fail(i18n("PE header offset is out of bounds."));
    }
    if (std::memcmp(base + peOffset, "PE\0\0", 4) != 0) {
        return fail(i18n("Executable is missing the PE signature."));
    }

    out.peOffset = peOffset;
    out.coffOffset = peOffset + 4;
    out.numSections = readU16Le(base + out.coffOffset + 2);
    out.optHeaderSize = readU16Le(base + out.coffOffset + 16);
    out.optHeaderOffset = out.coffOffset + 20;

    if (static_cast<uint64_t>(out.optHeaderOffset) + out.optHeaderSize > static_cast<uint64_t>(pe.size()) || out.optHeaderSize < 96) {
        return fail(i18n("PE optional header is truncated."));
    }

    const uint16_t magic = readU16Le(base + out.optHeaderOffset);
    if (magic == 0x010B) {
        out.isPe64 = false;
        out.dataDirOffset = out.optHeaderOffset + 96;
        out.numDataDirs = readU32Le(base + out.optHeaderOffset + 92);
    } else if (magic == 0x020B) {
        if (out.optHeaderSize < 112) {
            return fail(i18n("PE32+ optional header is truncated."));
        }
        out.isPe64 = true;
        out.dataDirOffset = out.optHeaderOffset + 112;
        out.numDataDirs = readU32Le(base + out.optHeaderOffset + 108);
    } else {
        return fail(i18n("Unsupported PE optional header magic: 0x%1", QString::number(magic, 16)));
    }

    out.sectionAlignment = readU32Le(base + out.optHeaderOffset + 32);
    out.fileAlignment = readU32Le(base + out.optHeaderOffset + 36);
    out.sizeOfImage = readU32Le(base + out.optHeaderOffset + 56);
    out.sizeOfHeaders = readU32Le(base + out.optHeaderOffset + 60);
    out.sectionTableOffset = out.optHeaderOffset + out.optHeaderSize;

    const uint64_t sectionsEnd = static_cast<uint64_t>(out.sectionTableOffset) + static_cast<uint64_t>(out.numSections) * 40;
    if (sectionsEnd > static_cast<uint64_t>(pe.size())) {
        return fail(i18n("PE section table is truncated."));
    }

    out.sections.reserve(out.numSections);
    for (uint16_t i = 0; i < out.numSections; ++i) {
        const size_t secOff = out.sectionTableOffset + static_cast<size_t>(i) * 40;
        PeSection sec;
        sec.headerOffset = secOff;
        std::memcpy(sec.name.data(), base + secOff, 8);
        sec.virtualSize = readU32Le(base + secOff + 8);
        sec.virtualAddress = readU32Le(base + secOff + 12);
        sec.sizeOfRawData = readU32Le(base + secOff + 16);
        sec.pointerToRawData = readU32Le(base + secOff + 20);
        sec.characteristics = readU32Le(base + secOff + 36);
        out.sections.push_back(sec);
    }

    return true;
}

int findSectionIndexForRva(const PeInfo &pe, uint32_t rva)
{
    for (size_t i = 0; i < pe.sections.size(); ++i) {
        const PeSection &sec = pe.sections[i];
        const uint32_t span = std::max(sec.virtualSize, sec.sizeOfRawData);
        if (rva >= sec.virtualAddress && rva < sec.virtualAddress + span) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool readResourceKey(const uint8_t *rsrcBase, size_t rsrcSize, uint32_t nameField, ResourceKey &out)
{
    if ((nameField & 0x80000000u) == 0) {
        out.isString = false;
        out.id = nameField;
        return true;
    }
    const size_t off = nameField & 0x7FFFFFFFu;
    if (off + 2 > rsrcSize) {
        return false;
    }
    const uint16_t charCount = readU16Le(rsrcBase + off);
    if (off + 2 + static_cast<size_t>(charCount) * 2 > rsrcSize) {
        return false;
    }
    out.isString = true;
    out.name.resize(charCount);
    for (uint16_t i = 0; i < charCount; ++i) {
        out.name[i] = static_cast<char16_t>(readU16Le(rsrcBase + off + 2 + static_cast<size_t>(i) * 2));
    }
    return true;
}

bool parseResourceTree(const QByteArray &fileBytes, const PeInfo &pe, const PeSection &rsrcSec, uint32_t rsrcRva, ResourceTypeMap &outTree)
{
    if (static_cast<uint64_t>(rsrcSec.pointerToRawData) + rsrcSec.sizeOfRawData > static_cast<uint64_t>(fileBytes.size())) {
        return false;
    }
    const auto *fileData = reinterpret_cast<const uint8_t *>(fileBytes.constData());
    const uint8_t *rsrcBase = fileData + rsrcSec.pointerToRawData;
    const size_t rsrcSize = rsrcSec.sizeOfRawData;
    const uint32_t rootOffset = rsrcRva - rsrcSec.virtualAddress;

    auto readDirEntries = [&](uint32_t dirOffset, std::vector<std::pair<ResourceKey, uint32_t>> &entries) {
        if (static_cast<uint64_t>(dirOffset) + 16 > rsrcSize) {
            return false;
        }
        const uint16_t numNamed = readU16Le(rsrcBase + dirOffset + 12);
        const uint16_t numId = readU16Le(rsrcBase + dirOffset + 14);
        const size_t total = static_cast<size_t>(numNamed) + static_cast<size_t>(numId);
        if (static_cast<uint64_t>(dirOffset) + 16 + total * 8 > rsrcSize) {
            return false;
        }
        entries.clear();
        entries.reserve(total);
        for (size_t i = 0; i < total; ++i) {
            const uint8_t *ep = rsrcBase + dirOffset + 16 + i * 8;
            ResourceKey key;
            if (!readResourceKey(rsrcBase, rsrcSize, readU32Le(ep), key)) {
                return false;
            }
            entries.emplace_back(std::move(key), readU32Le(ep + 4));
        }
        return true;
    };

    std::vector<std::pair<ResourceKey, uint32_t>> typeEntries;
    if (!readDirEntries(rootOffset, typeEntries)) {
        return false;
    }

    for (const auto &[typeKey, typeOffsetRaw] : typeEntries) {
        if ((typeOffsetRaw & 0x80000000u) == 0) {
            continue;
        }
        std::vector<std::pair<ResourceKey, uint32_t>> nameEntries;
        if (!readDirEntries(typeOffsetRaw & 0x7FFFFFFFu, nameEntries)) {
            return false;
        }
        for (const auto &[nameKey, nameOffsetRaw] : nameEntries) {
            if ((nameOffsetRaw & 0x80000000u) == 0) {
                continue;
            }
            std::vector<std::pair<ResourceKey, uint32_t>> langEntries;
            if (!readDirEntries(nameOffsetRaw & 0x7FFFFFFFu, langEntries)) {
                return false;
            }
            for (const auto &[langKey, dataEntryOffsetRaw] : langEntries) {
                if ((dataEntryOffsetRaw & 0x80000000u) != 0) {
                    continue;
                }
                if (static_cast<uint64_t>(dataEntryOffsetRaw) + 16 > rsrcSize) {
                    return false;
                }
                const uint8_t *de = rsrcBase + dataEntryOffsetRaw;
                const uint32_t dataRva = readU32Le(de);
                const uint32_t dataSize = readU32Le(de + 4);
                const uint32_t codePage = readU32Le(de + 8);
                const uint32_t reserved = readU32Le(de + 12);

                const int dataSecIdx = findSectionIndexForRva(pe, dataRva);
                if (dataSecIdx < 0) {
                    return false;
                }
                const PeSection &dataSec = pe.sections[static_cast<size_t>(dataSecIdx)];
                const uint64_t dataFileOff = static_cast<uint64_t>(dataSec.pointerToRawData) + (dataRva - dataSec.virtualAddress);
                if (dataFileOff + dataSize > static_cast<uint64_t>(fileBytes.size())) {
                    return false;
                }

                ResourceLeaf leaf;
                leaf.codePage = codePage;
                leaf.reserved = reserved;
                leaf.data = fileBytes.mid(static_cast<qsizetype>(dataFileOff), static_cast<qsizetype>(dataSize));
                outTree[typeKey][nameKey][langKey] = std::move(leaf);
            }
        }
    }

    return true;
}

QByteArray serializeResourceTree(const ResourceTypeMap &tree, uint32_t sectionRva)
{
    QByteArray out;

    auto countSplit = [](const auto &map) {
        uint16_t named = 0;
        uint16_t ids = 0;
        for (const auto &[k, _] : map) {
            if (k.isString) {
                ++named;
            } else {
                ++ids;
            }
        }
        return std::pair<uint16_t, uint16_t>{named, ids};
    };

    auto reserveDir = [&](uint16_t namedCount, uint16_t idCount) -> qsizetype {
        alignBuffer(out, 4);
        const qsizetype off = out.size();
        appendZeros(out, 16 + static_cast<qsizetype>(namedCount + idCount) * 8);
        auto *dir = reinterpret_cast<uint8_t *>(out.data() + off);
        writeU16Le(dir + 12, namedCount);
        writeU16Le(dir + 14, idCount);
        return off;
    };

    // phase 1: reserve all 3 directory levels and data entry headers
    const auto [typeNamed, typeIds] = countSplit(tree);
    const qsizetype rootDirOff = reserveDir(typeNamed, typeIds);

    struct PendingNameDir {
        const ResourceNameMap *map = nullptr;
        qsizetype dirOff = 0;
        qsizetype parentEntryOff = 0;
        ResourceKey key;
    };
    struct PendingLangDir {
        const ResourceLangMap *map = nullptr;
        qsizetype dirOff = 0;
        qsizetype parentEntryOff = 0;
        ResourceKey key;
    };
    struct PendingLeaf {
        const ResourceLeaf *leaf = nullptr;
        qsizetype dataEntryOff = 0;
        qsizetype parentEntryOff = 0;
        ResourceKey key;
    };

    std::vector<PendingNameDir> nameDirs;
    std::vector<PendingLangDir> langDirs;
    std::vector<PendingLeaf> leaves;

    size_t typeIdx = 0;
    for (const auto &[typeKey, nameMap] : tree) {
        const auto [nn, ni] = countSplit(nameMap);
        const qsizetype nameDirOff = reserveDir(nn, ni);
        const qsizetype parentEntryOff = rootDirOff + 16 + static_cast<qsizetype>(typeIdx) * 8;
        nameDirs.push_back({&nameMap, nameDirOff, parentEntryOff, typeKey});
        ++typeIdx;
    }

    for (const auto &nd : nameDirs) {
        size_t nameIdx = 0;
        for (const auto &[nameKey, langMap] : *nd.map) {
            const auto [ln, li] = countSplit(langMap);
            const qsizetype langDirOff = reserveDir(ln, li);
            const qsizetype parentEntryOff = nd.dirOff + 16 + static_cast<qsizetype>(nameIdx) * 8;
            langDirs.push_back({&langMap, langDirOff, parentEntryOff, nameKey});
            ++nameIdx;
        }
    }

    for (const auto &ld : langDirs) {
        size_t langIdx = 0;
        for (const auto &[langKey, leaf] : *ld.map) {
            alignBuffer(out, 4);
            const qsizetype dataEntryOff = out.size();
            appendZeros(out, 16);
            const qsizetype parentEntryOff = ld.dirOff + 16 + static_cast<qsizetype>(langIdx) * 8;
            leaves.push_back({&leaf, dataEntryOff, parentEntryOff, langKey});
            ++langIdx;
        }
    }

    // phase 2: append UTF-16 string keys and patch directory entry references
    auto writeKeyField = [&](qsizetype entryOff, const ResourceKey &key) {
        if (!key.isString) {
            writeU32Le(reinterpret_cast<uint8_t *>(out.data() + entryOff), key.id);
            return;
        }
        alignBuffer(out, 2);
        const uint32_t strOff = static_cast<uint32_t>(out.size());
        appendU16Le(out, static_cast<uint16_t>(key.name.size()));
        for (char16_t ch : key.name) {
            appendU16Le(out, static_cast<uint16_t>(ch));
        }
        writeU32Le(reinterpret_cast<uint8_t *>(out.data() + entryOff), 0x80000000u | strOff);
    };

    for (const auto &nd : nameDirs) {
        writeKeyField(nd.parentEntryOff, nd.key);
        writeU32Le(reinterpret_cast<uint8_t *>(out.data() + nd.parentEntryOff + 4), 0x80000000u | static_cast<uint32_t>(nd.dirOff));
    }
    for (const auto &ld : langDirs) {
        writeKeyField(ld.parentEntryOff, ld.key);
        writeU32Le(reinterpret_cast<uint8_t *>(out.data() + ld.parentEntryOff + 4), 0x80000000u | static_cast<uint32_t>(ld.dirOff));
    }
    for (const auto &leaf : leaves) {
        writeKeyField(leaf.parentEntryOff, leaf.key);
        writeU32Le(reinterpret_cast<uint8_t *>(out.data() + leaf.parentEntryOff + 4), static_cast<uint32_t>(leaf.dataEntryOff));
    }

    // phase 3: append aligned resource payloads and fill IMAGE_RESOURCE_DATA_ENTRY headers
    for (const auto &leaf : leaves) {
        alignBuffer(out, 4);
        const uint32_t payloadRva = sectionRva + static_cast<uint32_t>(out.size());
        out.append(leaf.leaf->data);
        auto *de = reinterpret_cast<uint8_t *>(out.data() + leaf.dataEntryOff);
        writeU32Le(de, payloadRva);
        writeU32Le(de + 4, static_cast<uint32_t>(leaf.leaf->data.size()));
        writeU32Le(de + 8, leaf.leaf->codePage);
        writeU32Le(de + 12, leaf.leaf->reserved);
    }

    return out;
}

uint32_t detectPreferredLanguage(const ResourceTypeMap &tree)
{
    const ResourceKey groupType{false, kRtGroupIcon, {}};
    const auto typeIt = tree.find(groupType);
    if (typeIt != tree.end() && !typeIt->second.empty() && !typeIt->second.begin()->second.empty()) {
        return typeIt->second.begin()->second.begin()->first.id;
    }
    const ResourceKey iconType{false, kRtIcon, {}};
    const auto iconIt = tree.find(iconType);
    if (iconIt != tree.end() && !iconIt->second.empty() && !iconIt->second.begin()->second.empty()) {
        return iconIt->second.begin()->second.begin()->first.id;
    }
    return 0;
}

bool hasDataDirEntry(const PeInfo &pe, uint32_t index, size_t fileSize)
{
    if (index >= pe.numDataDirs) {
        return false;
    }
    const uint64_t entryEnd = static_cast<uint64_t>(pe.dataDirOffset) + static_cast<uint64_t>(index + 1) * 8;
    const uint64_t optEnd = static_cast<uint64_t>(pe.optHeaderOffset) + pe.optHeaderSize;
    return entryEnd <= optEnd && entryEnd <= static_cast<uint64_t>(fileSize);
}

bool isRsrcSectionName(const std::array<char, 8> &name)
{
    static constexpr std::array<char, 8> kRsrcName = {'.', 'r', 's', 'r', 'c', '\0', '\0', '\0'};
    return name == kRsrcName;
}

bool canReuseLastRsrcSection(const PeInfo &pe, int rsrcSecIdx, uint32_t rsrcRva, size_t fileSize)
{
    if (rsrcSecIdx < 0 || rsrcSecIdx != static_cast<int>(pe.sections.size()) - 1) {
        return false;
    }
    const PeSection &sec = pe.sections.back();
    if (!isRsrcSectionName(sec.name) || rsrcRva != sec.virtualAddress) {
        return false;
    }
    const uint64_t secRawEnd = static_cast<uint64_t>(sec.pointerToRawData) + sec.sizeOfRawData;
    if (secRawEnd != static_cast<uint64_t>(fileSize)) {
        // preserve any trailing overlay bytes (debug data, signatures, or appended packs)
        return false;
    }
    const uint64_t secVirtEnd = static_cast<uint64_t>(sec.virtualAddress) + std::max(sec.virtualSize, sec.sizeOfRawData);
    for (size_t i = 0; i + 1 < pe.sections.size(); ++i) {
        const PeSection &other = pe.sections[i];
        const uint64_t otherRawEnd = static_cast<uint64_t>(other.pointerToRawData) + other.sizeOfRawData;
        const uint64_t otherVirtEnd = static_cast<uint64_t>(other.virtualAddress) + std::max(other.virtualSize, other.sizeOfRawData);
        if (otherRawEnd > sec.pointerToRawData || otherVirtEnd > secVirtEnd) {
            return false;
        }
    }
    return true;
}

QString embedIconInPePortable(const QString &exePath, const QList<winpeicon::IconImage> &entries)
{
    QFile file(exePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return i18n("Could not open executable for reading: %1", exePath);
    }
    const QFileDevice::Permissions originalPerms = file.permissions();
    QByteArray peBytes = file.readAll();
    file.close();

    PeInfo pe;
    QString parseError;
    if (!parsePeHeaders(peBytes, pe, &parseError)) {
        return i18n("Failed to parse PE executable %1: %2", exePath, parseError);
    }
    if (!hasDataDirEntry(pe, 2, static_cast<size_t>(peBytes.size()))) {
        return i18n("PE executable %1 does not have a valid resource data directory.", exePath);
    }

    ResourceTypeMap tree;
    int rsrcSecIdx = -1;
    uint32_t rsrcRva = 0;
    {
        const auto *base = reinterpret_cast<const uint8_t *>(peBytes.constData());
        rsrcRva = readU32Le(base + pe.dataDirOffset + 2 * 8);
        const uint32_t rsrcSize = readU32Le(base + pe.dataDirOffset + 2 * 8 + 4);
        if (rsrcRva != 0 && rsrcSize != 0) {
            rsrcSecIdx = findSectionIndexForRva(pe, rsrcRva);
            if (rsrcSecIdx < 0) {
                return i18n("PE resource directory RVA in %1 does not map to any section.", exePath);
            }
            if (!parseResourceTree(peBytes, pe, pe.sections[static_cast<size_t>(rsrcSecIdx)], rsrcRva, tree)) {
                return i18n("Failed to parse existing PE resource tree in %1.", exePath);
            }
        }
    }

    const uint32_t langId = detectPreferredLanguage(tree);
    const ResourceKey langKey{false, langId, {}};

    // replace all previous RT_ICON and RT_GROUP_ICON entries
    tree.erase(ResourceKey{false, kRtIcon, {}});
    tree.erase(ResourceKey{false, kRtGroupIcon, {}});

    ResourceNameMap iconNames;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        ResourceLeaf leaf;
        leaf.data = entries.at(i).data;
        iconNames[ResourceKey{false, static_cast<uint32_t>(i + 1), {}}][langKey] = std::move(leaf);
    }
    tree[ResourceKey{false, kRtIcon, {}}] = std::move(iconNames);

    ResourceLeaf groupLeaf;
    groupLeaf.data = winpeicon::buildGroupIconResource(entries, 1);
    tree[ResourceKey{false, kRtGroupIcon, {}}][ResourceKey{false, 1, {}}][langKey] = std::move(groupLeaf);

    const bool reuseLastRsrc = canReuseLastRsrcSection(pe, rsrcSecIdx, rsrcRva, static_cast<size_t>(peBytes.size()));

    uint32_t targetSecRva = 0;
    uint32_t targetSecRawOff = 0;
    size_t targetSecHeaderOff = 0;
    if (reuseLastRsrc) {
        const PeSection &sec = pe.sections.back();
        targetSecRva = sec.virtualAddress;
        targetSecRawOff = sec.pointerToRawData;
        targetSecHeaderOff = sec.headerOffset;
    } else {
        const size_t newHeaderOff = pe.sectionTableOffset + static_cast<size_t>(pe.numSections) * 40;
        if (newHeaderOff + 40 > pe.sizeOfHeaders || newHeaderOff + 40 > static_cast<size_t>(peBytes.size())) {
            return i18n("PE header has no space for a new .rsrc section in %1", exePath);
        }
        uint32_t maxEndRva = pe.sizeOfImage;
        for (const auto &sec : pe.sections) {
            maxEndRva = std::max(maxEndRva, sec.virtualAddress + std::max(sec.virtualSize, sec.sizeOfRawData));
        }
        targetSecRva = alignUp(maxEndRva, pe.sectionAlignment);
        targetSecRawOff = alignUp(static_cast<uint32_t>(peBytes.size()), pe.fileAlignment);
        targetSecHeaderOff = newHeaderOff;
    }

    const QByteArray newRsrcData = serializeResourceTree(tree, targetSecRva);
    const uint32_t newVirtualSize = static_cast<uint32_t>(newRsrcData.size());
    const uint32_t newRawSize = alignUp(newVirtualSize, pe.fileAlignment);

    if (reuseLastRsrc && static_cast<qsizetype>(targetSecRawOff) <= peBytes.size()) {
        peBytes.resize(static_cast<qsizetype>(targetSecRawOff));
    } else if (static_cast<qsizetype>(targetSecRawOff) > peBytes.size()) {
        appendZeros(peBytes, static_cast<qsizetype>(targetSecRawOff) - peBytes.size());
    }
    peBytes.append(newRsrcData);
    appendZeros(peBytes, static_cast<qsizetype>(newRawSize - newVirtualSize));

    auto *base = reinterpret_cast<uint8_t *>(peBytes.data());
    if (!reuseLastRsrc) {
        uint8_t *secHdr = base + targetSecHeaderOff;
        std::memset(secHdr, 0, 40);
        std::memcpy(secHdr, ".rsrc", 5);
        writeU32Le(secHdr + 36, 0x40000040u); // IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ
        writeU16Le(base + pe.coffOffset + 2, static_cast<uint16_t>(pe.numSections + 1));
    }

    uint8_t *secHdr = base + targetSecHeaderOff;
    writeU32Le(secHdr + 8, newVirtualSize);
    writeU32Le(secHdr + 12, targetSecRva);
    writeU32Le(secHdr + 16, newRawSize);
    writeU32Le(secHdr + 20, targetSecRawOff);

    const uint32_t newSizeOfImage = alignUp(targetSecRva + newVirtualSize, pe.sectionAlignment);
    writeU32Le(base + pe.optHeaderOffset + 56, newSizeOfImage);
    // clear PE checksum and Authenticode directory since modifying sections invalidates both
    writeU32Le(base + pe.optHeaderOffset + 64, 0);
    if (hasDataDirEntry(pe, 4, static_cast<size_t>(peBytes.size()))) {
        writeU32Le(base + pe.dataDirOffset + 4 * 8, 0);
        writeU32Le(base + pe.dataDirOffset + 4 * 8 + 4, 0);
    }

    writeU32Le(base + pe.dataDirOffset + 2 * 8, targetSecRva);
    writeU32Le(base + pe.dataDirOffset + 2 * 8 + 4, newVirtualSize);

    QSaveFile outFile(exePath);
    if (!outFile.open(QIODevice::WriteOnly)) {
        return i18n("Could not open executable for writing: %1", exePath);
    }
    if (outFile.write(peBytes) != peBytes.size() || !outFile.commit()) {
        outFile.cancelWriting();
        return i18n("Failed to write updated executable: %1", exePath);
    }
    QFile::setPermissions(exePath, originalPerms);
    return {};
}

#endif

} // namespace

namespace winpeicon
{

QString loadIconEntries(const QString &iconPath, QList<IconImage> &outEntries)
{
    const QFileInfo info(iconPath);
    if (!info.exists() || !info.isFile()) {
        return i18n("Icon file does not exist: %1", iconPath);
    }

    if (iconPath.endsWith(QLatin1String(".ico"), Qt::CaseInsensitive)) {
        QFile file(iconPath);
        if (!file.open(QIODevice::ReadOnly)) {
            return i18n("Could not open icon file: %1", iconPath);
        }
        return loadIcoFileEntries(file.readAll(), iconPath, outEntries);
    }

    return loadRasterIconEntries(iconPath, outEntries);
}

QByteArray buildIcoBytes(const QList<IconImage> &entries)
{
    const qsizetype count = std::min<qsizetype>(entries.size(), std::numeric_limits<uint16_t>::max());
    QByteArray out;
    appendU16Le(out, 0);
    appendU16Le(out, 1);
    appendU16Le(out, static_cast<uint16_t>(count));

    uint32_t nextOffset = 6u + static_cast<uint32_t>(count) * 16u;
    for (qsizetype i = 0; i < count; ++i) {
        const auto &entry = entries.at(i);
        out.append(static_cast<char>(entry.width >= 256 ? 0 : entry.width));
        out.append(static_cast<char>(entry.height >= 256 ? 0 : entry.height));
        out.append(static_cast<char>(entry.colorCount));
        out.append('\0');
        appendU16Le(out, entry.planes);
        appendU16Le(out, entry.bitCount);
        appendU32Le(out, static_cast<uint32_t>(entry.data.size()));
        appendU32Le(out, nextOffset);
        nextOffset += static_cast<uint32_t>(entry.data.size());
    }

    for (qsizetype i = 0; i < count; ++i) {
        out.append(entries.at(i).data);
    }
    return out;
}

QByteArray buildGroupIconResource(const QList<IconImage> &entries, uint16_t firstIconId)
{
    const qsizetype maxForIds = static_cast<qsizetype>(std::numeric_limits<uint16_t>::max() - firstIconId) + 1;
    const qsizetype count = std::min<qsizetype>(entries.size(), maxForIds);
    QByteArray out;
    appendU16Le(out, 0);
    appendU16Le(out, 1);
    appendU16Le(out, static_cast<uint16_t>(count));

    for (qsizetype i = 0; i < count; ++i) {
        const auto &entry = entries.at(i);
        out.append(static_cast<char>(entry.width >= 256 ? 0 : entry.width));
        out.append(static_cast<char>(entry.height >= 256 ? 0 : entry.height));
        out.append(static_cast<char>(entry.colorCount));
        out.append('\0');
        appendU16Le(out, entry.planes);
        appendU16Le(out, entry.bitCount);
        appendU32Le(out, static_cast<uint32_t>(entry.data.size()));
        appendU16Le(out, static_cast<uint16_t>(firstIconId + i));
    }

    return out;
}

QString embedIconInWindowsExecutable(const QString &exePath, const QString &iconPath)
{
    const QFileInfo exeInfo(exePath);
    if (!exeInfo.exists() || !exeInfo.isFile()) {
        return i18n("Executable does not exist: %1", exePath);
    }

    QList<IconImage> entries;
    const QString loadError = loadIconEntries(iconPath, entries);
    if (!loadError.isEmpty()) {
        return loadError;
    }
    if (entries.isEmpty()) {
        return i18n("Icon file contains no image entries: %1", iconPath);
    }
    if (entries.size() > std::numeric_limits<uint16_t>::max()) {
        return i18n("Icon file contains too many image entries (%1): %2", entries.size(), iconPath);
    }

#ifdef Q_OS_WIN
    return embedIconWithWin32(exePath, entries);
#else
    return embedIconInPePortable(exePath, entries);
#endif
}

} // namespace winpeicon
