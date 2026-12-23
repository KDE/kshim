/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#include "kshim_p.h"

#include <unistd.h>

KShimLib::string KShimLibPrivate::binaryName()
{
    size_t size;
    KShimLib::string out;
    do {
        out.resize(out.size() + 1024);
        size = readlink("/proc/self/exe", const_cast<char *>(out.data()), out.size());
    } while (out.size() == size);
    out.resize(size);
    return out;
}
