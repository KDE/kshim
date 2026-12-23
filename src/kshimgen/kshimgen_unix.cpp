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
#include "kshimgen_unix_p.h"

#include <cstddef>
#include <cstring>

void KShimGenPrivate::patchBinary(std::span<char> dataOut, std::span<const uint8_t> payload)
{
    if (payload.size() > KShimLib::DataStorageSize) {
        kLog2(KLog::Type::Error) << "The target, arguments and environment need " << payload.size()
                                 << " bytes, a shim can only store " << KShimLib::DataStorageSize;
        exit(1);
    }
    const auto sections = KShimGenPrivate::findSections(dataOut);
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
