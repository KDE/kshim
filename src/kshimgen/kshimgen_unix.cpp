/*
    Copyright Hannah von Reth <vonreth@kde.org>

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions
    are met:
    1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
    ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
    ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
    FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
    DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
    OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
    HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
    LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
    OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
    SUCH DAMAGE.
*/
#include "kshimgen_p.h"

#include <array>
#include <cstddef>
#include <cstring>

#ifdef __APPLE__
#include <libkern/OSByteOrder.h>
#include <mach-o/fat.h>
#include <mach-o/loader.h>
#else
#include <elf.h>
#endif

namespace {
struct Section
{
    uint64_t offset;
    uint64_t size;
};

template<typename T>
T read(const std::vector<char> &data, uint64_t offset)
{
    if (offset > data.size() || data.size() - offset < sizeof(T)) {
        kLog2(KLog::Type::Error) << "Failed to parse the shim binary";
        exit(1);
    }
    T out;
    std::memcpy(&out, data.data() + offset, sizeof(T));
    return out;
}

#ifdef __APPLE__
void findSections(const std::vector<char> &data, uint64_t start, std::vector<Section> &out)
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

std::vector<Section> findSections(const std::vector<char> &data)
{
    std::vector<Section> out;
    const auto header = read<fat_header>(data, 0);
    if (OSSwapBigToHostInt32(header.magic) != FAT_MAGIC) {
        findSections(data, 0, out);
        return out;
    }
    for (uint32_t i = 0; i < OSSwapBigToHostInt32(header.nfat_arch); ++i) {
        const auto arch = read<fat_arch>(data, sizeof(header) + i * sizeof(fat_arch));
        findSections(data, OSSwapBigToHostInt32(arch.offset), out);
    }
    return out;
}
#else
template<typename ElfHeader, typename SectionHeader>
std::vector<Section> findElfSections(const std::vector<char> &data)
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

std::vector<Section> findSections(const std::vector<char> &data)
{
    const auto ident = read<std::array<char, EI_NIDENT>>(data, 0);
    if (std::memcmp(ident.data(), ELFMAG, SELFMAG) != 0) {
        return { };
    }
    return ident[EI_CLASS] == ELFCLASS64 ? findElfSections<Elf64_Ehdr, Elf64_Shdr>(data)
                                         : findElfSections<Elf32_Ehdr, Elf32_Shdr>(data);
}
#endif
}

void KShimGenPrivate::patchBinary(std::vector<char> &dataOut, const std::vector<uint8_t> &payload)
{
    if (payload.size() > KShimLib::DataStorageSize) {
        kLog2(KLog::Type::Error) << "The target, arguments and environment need " << payload.size()
                                 << " bytes, a shim can only store " << KShimLib::DataStorageSize;
        exit(1);
    }
    const auto sections = findSections(dataOut);
    // mac universal binaries contain one section per architecture
    if (sections.size() != KSHIM_MULTI_ARCH_COUNT) {
        kLog2(KLog::Type::Error) << "Expected " << KSHIM_MULTI_ARCH_COUNT
                                 << " payload sections, found " << sections.size();
        exit(1);
    }
    for (const auto &section : sections) {
        if (section.size != sizeof(KShimPayLoad) || section.offset > dataOut.size()
            || dataOut.size() - section.offset < section.size) {
            kLog2(KLog::Type::Error) << "Invalid payload section in the shim binary";
            exit(1);
        }
        const uint64_t size = payload.size();
        char *out = dataOut.data() + section.offset;
        std::memcpy(out + offsetof(KShimPayLoad, size), &size, sizeof(size));
        std::memcpy(out + offsetof(KShimPayLoad, cmd), payload.data(), payload.size());
    }
}
