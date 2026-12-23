/*
    SPDX-FileCopyrightText: Hannah von Reth <vonreth@kde.org>
    SPDX-License-Identifier: BSD-2-Clause
*/
#pragma once

#include "kshim.h"

namespace KShimLibPrivate {
/***
 * Returns the path of the running binary or an empty string on failure
 */
KShimLib::string binaryName();
}
