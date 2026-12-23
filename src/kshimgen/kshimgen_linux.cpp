/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#include "kshimgen_unix_p.h"

#include <array>

#include <elf.h>

using namespace KShimGenPrivate;

namespace {
template<typename ElfHeader, typename SectionHeader>
std::vector<Section> findElfSections(std::span<const char> data)
{
    const auto header = read<ElfHeader>(data, 0);
    auto readSection = [&](uint64_t index) {
        return read<SectionHeader>(data, header.e_shoff + index * header.e_shentsize);
    };
    const uint64_t names = readSection(header.e_shstrndx).sh_offset;
    std::vector<Section> out;
    for (uint64_t i = 0; i < header.e_shnum; ++i) {
        const auto section = readSection(i);
        if (section.sh_type != SHT_PROGBITS) {
            continue;
        }
        using Name = std::array<char, sizeof(KShimPayLoadSection)>;
        const auto name = read<Name>(data, names + section.sh_name);
        if (std::memcmp(name.data(), KShimPayLoadSection, name.size()) == 0) {
            out.push_back({ section.sh_offset, section.sh_size });
        }
    }
    return out;
}
}

std::vector<KShimGenPrivate::Section> KShimGenPrivate::findSections(std::span<const char> data)
{
    const auto ident = read<std::array<char, EI_NIDENT>>(data, 0);
    if (std::memcmp(ident.data(), ELFMAG, SELFMAG) != 0) {
        return { };
    }
    return ident[EI_CLASS] == ELFCLASS64 ? findElfSections<Elf64_Ehdr, Elf64_Shdr>(data)
                                         : findElfSections<Elf32_Ehdr, Elf32_Shdr>(data);
}
