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

#ifndef KSHIMSTRING_H
#define KSHIMSTRING_H

#include <cstddef>
#include <string>
#include <string_view>
using namespace std::string_literals;

namespace KShimLib {
#ifdef _WIN32
using char_t = wchar_t;
using string = std::wstring;
using string_view = std::wstring_view;
using stringstream = std::wstringstream;
#else
using char_t = char;
using string = std::string;
using string_view = std::string_view;
using stringstream = std::stringstream;
#endif

void stringLiteralIsNotAscii();

template<size_t N>
struct StringLiteral
{
    char_t data[N];

    consteval StringLiteral(const char (&in)[N])
    {
        for (size_t i = 0; i < N; ++i) {
            if (static_cast<unsigned char>(in[i]) > 0x7f) {
                stringLiteralIsNotAscii();
            }
            data[i] = static_cast<char_t>(in[i]);
        }
    }
};

inline namespace Literals {
template<StringLiteral S>
constexpr string_view operator""_ks()
{
    return { S.data, sizeof(S.data) / sizeof(char_t) - 1 };
}
}
}
using namespace KShimLib::Literals;
#endif // KSHIMSTRING_H
