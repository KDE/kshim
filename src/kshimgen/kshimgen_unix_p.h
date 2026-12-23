/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#pragma once

#include "kshimgen_p.h"

#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace KShimGenPrivate {
struct Section
{
    uint64_t offset;
    uint64_t size;
};

template<typename T>
T read(std::span<const char> data, uint64_t offset)
{
    if (offset > data.size() || data.size() - offset < sizeof(T)) {
        kLog2(KLog::Type::Error) << "Failed to parse the shim binary";
        exit(1);
    }
    T out;
    std::memcpy(&out, data.data() + offset, sizeof(T));
    return out;
}

/***
 * Returns the payload sections of the shim binary
 */
std::vector<Section> findSections(std::span<const char> data);
}
