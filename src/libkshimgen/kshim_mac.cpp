/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#include "kshim_p.h"

#include <libproc.h>
#include <unistd.h>

KShimLib::string KShimLibPrivate::binaryName()
{
    KShimLib::string out(PROC_PIDPATHINFO_MAXSIZE, 0);
    const size_t size = proc_pidpath(getpid(), const_cast<char *>(out.data()), out.size());
    out.resize(size);
    return out;
}
