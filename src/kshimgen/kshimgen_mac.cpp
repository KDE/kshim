/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#include "kshimgen_unix_p.h"

#include <libkern/OSByteOrder.h>
#include <mach-o/fat.h>
#include <mach-o/loader.h>

using namespace KShimGenPrivate;

namespace {
void findMachOSections(std::span<const char> data, uint64_t start, std::vector<Section> &out)
{
    const auto header = read<mach_header_64>(data, start);
    if (header.magic != MH_MAGIC_64) {
        return;
    }
    uint64_t offset = start + sizeof(header);
    for (uint32_t i = 0; i < header.ncmds; ++i) {
        const auto command = read<load_command>(data, offset);
        if (command.cmd == LC_SEGMENT_64) {
            const auto segment = read<segment_command_64>(data, offset);
            for (uint32_t j = 0; j < segment.nsects; ++j) {
                const auto section =
                        read<section_64>(data, offset + sizeof(segment) + j * sizeof(section_64));
                if (std::strncmp(section.segname, KShimPayLoadSegment, sizeof(section.segname)) == 0
                    && std::strncmp(section.sectname, KShimPayLoadSection, sizeof(section.sectname))
                            == 0) {
                    out.push_back({ start + section.offset, section.size });
                }
            }
        }
        offset += command.cmdsize;
    }
}
}

std::vector<KShimGenPrivate::Section> KShimGenPrivate::findSections(std::span<const char> data)
{
    std::vector<Section> out;
    const auto header = read<fat_header>(data, 0);
    if (OSSwapBigToHostInt32(header.magic) != FAT_MAGIC) {
        findMachOSections(data, 0, out);
        return out;
    }
    for (uint32_t i = 0; i < OSSwapBigToHostInt32(header.nfat_arch); ++i) {
        const auto arch = read<fat_arch>(data, sizeof(header) + i * sizeof(fat_arch));
        findMachOSections(data, OSSwapBigToHostInt32(arch.offset), out);
    }
    return out;
}
