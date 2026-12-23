/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#include "kshim_p.h"

#include <unistd.h>
#include <kvm.h>
#include <sys/param.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <libprocstat.h>

KShimLib::string KShimLibPrivate::binaryName()
{
    KShimLib::string out(PATH_MAX, 0);
    int error, name[4];
    size_t len = PATH_MAX;

    name[0] = CTL_KERN;
    name[1] = KERN_PROC;
    name[2] = KERN_PROC_PATHNAME;
    name[3] = getpid();

    error = sysctl(name, nitems(name), const_cast<char *>(out.data()), &len, NULL, 0);
    len--; // cut off zero-terminator
    out.resize(len);
    return out;
}
