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

#include "kshim.h"
#include "kshimdata.h"

#include <algorithm>
#include <comdef.h>
#include <windows.h>

using namespace std;

namespace {
auto formatCommand(const KShimData &data, const std::filesystem::path &app,
                   const std::vector<KShimLib::string_view> &arguments)
{
    const auto argv0 = data.isKeepArgv0Enabled() ? KShimLib::binaryName() : app;
    KShimLib::stringstream cmd;
    cmd << KShimLib::quote(argv0.native()) << data.formatArgs(arguments);
    return cmd.str();
}

BOOL WINAPI ignoreConsoleEvents(DWORD)
{
    return true;
}

std::vector<std::filesystem::path> executableCandidates(const std::filesystem::path &path)
{
    if (KShimLib::hasExecutableExtension(path)) {
        return { path };
    }
    auto withSuffix = path;
    withSuffix += KShimLib::exeSuffixW;
    return { withSuffix, path };
}

HANDLE createKillOnCloseJob()
{
    const auto job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
        // only bind the target itself, processes started by it may outlive the shim
        info.BasicLimitInformation.LimitFlags =
                JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info))) {
            CloseHandle(job);
            return nullptr;
        }
    }
    return job;
}
}

std::filesystem::path KShimLib::binaryName()
{
    static const std::filesystem::path path = [] {
        std::wstring buf;
        size_t size;
        do {
            buf.resize(buf.size() + 1024);
            size = GetModuleFileNameW(nullptr, const_cast<wchar_t *>(buf.data()),
                                      static_cast<DWORD>(buf.size()));
        } while (GetLastError() == ERROR_INSUFFICIENT_BUFFER);
        buf.resize(size);
        return std::filesystem::path(buf);
    }();
    return path;
}

bool KShimLib::exists(const std::filesystem::path &path)
{
    DWORD dwAttrib = GetFileAttributesW(path.wstring().data());

    return (dwAttrib != INVALID_FILE_ATTRIBUTES && !(dwAttrib & FILE_ATTRIBUTE_DIRECTORY));
}

bool KShimLib::hasExecutableExtension(const std::filesystem::path &path)
{
    const auto extension = path.extension().wstring();
    for (const auto *executable : { L".exe", L".com", L".bat", L".cmd" }) {
        if (_wcsicmp(extension.data(), executable) == 0) {
            return true;
        }
    }
    return false;
}

std::filesystem::path KShimLib::findExecutable(const std::filesystem::path &path)
{
    for (const auto &candidate : executableCandidates(path)) {
        if (KShimLib::exists(candidate)) {
            return candidate;
        }
    }
    return {};
}

std::filesystem::path KShimLib::findInPath(const std::filesystem::path &path)
{
    auto find = [](const std::wstring &dir, const std::filesystem::path &name) {
        std::wstring buf;
        size_t size;
        wchar_t *filePart;
        size = SearchPathW(dir.data(), name.wstring().data(), nullptr, 0, nullptr, &filePart);
        if (size == 0) {
            return std::filesystem::path();
        }
        buf.resize(size);
        size = SearchPathW(dir.data(), name.wstring().data(), nullptr,
                           static_cast<DWORD>(buf.size()), buf.data(), &filePart);
        if (size > buf.size()) {
            kLog2(KLog::Type::Fatal) << "SearchPathW failed to find " << name
                                     << " error: " << _com_error(GetLastError()).ErrorMessage()
                                     << buf.size() << " " << size;
        }
        buf.resize(size);
        return std::filesystem::path(buf);
    };
    auto candidates = executableCandidates(path);
    if (!path.has_extension()) {
        candidates.resize(1);
    }
    auto path_env = std::wstringstream(KShimLib::getenv(L"PATH"));
    std::wstring dir;
    while (std::getline(path_env, dir, L';')) {
        for (const auto &candidate : candidates) {
            const auto tmp = find(dir, candidate);
            if (!tmp.empty() && KShimLib::exists(tmp) && !KShimLib::isCurrentBinary(tmp)) {
                kLog << "Found: " << tmp << " for " << path;
                return tmp;
            }
        }
    }
    kLog2(KLog::Type::Fatal) << "Failed to locate" << path;
    return {};
}

int KShimLib::run(const KShimData &data, const std::vector<KShimLib::string_view> &args)
{
    for (auto var : data.env()) {
        kLog << "SetEnvironmentVariable: " << var.first << "=" << var.second;
        SetEnvironmentVariableW(var.first.data(), var.second.empty() ? nullptr : var.second.data());
    }
    // TODO: pass environment
    STARTUPINFOW info = {};
    info.cb = sizeof(info);
    PROCESS_INFORMATION pInfo = {};
    const auto app = data.appAbsWithOverride();
    const auto arguments = formatCommand(data, app, args);
    kLog << app << " " << arguments;
    kLog << "CommandLength: " << arguments.size();

    // let the target decide how to handle ctrl+c
    SetConsoleCtrlHandler(ignoreConsoleEvents, true);
    const auto job = createKillOnCloseJob();
    if (!CreateProcessW(app.wstring().c_str(), const_cast<wchar_t *>(arguments.c_str()), nullptr,
                        nullptr, true, INHERIT_PARENT_AFFINITY | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED,
                        nullptr, nullptr, &info, &pInfo)) {
        const auto error = GetLastError();
        if (job) {
            CloseHandle(job);
        }
        kLog2(KLog::Type::Error) << "Failed to start target" << _com_error(error).ErrorMessage();
        return static_cast<int>(error);
    }
    if (!job || !AssignProcessToJobObject(job, pInfo.hProcess)) {
        kLog << "Failed to assign the target to a job: " << GetLastError();
    }
    ResumeThread(pInfo.hThread);
    WaitForSingleObject(pInfo.hProcess, INFINITE);
    DWORD exitCode;
    GetExitCodeProcess(pInfo.hProcess, &exitCode);

    CloseHandle(pInfo.hProcess);
    CloseHandle(pInfo.hThread);
    if (job) {
        CloseHandle(job);
    }
    return static_cast<int>(exitCode);
}

int KShimLib::exec(const KShimData &data, const std::vector<KShimLib::string_view> &args)
{
    return run(data, args);
}

KShimLib::string KShimLib::getenv(const KShimLib::string_view &var,
                                  const KShimLib::string_view &fallback)
{
    const auto size = GetEnvironmentVariableW(var.data(), nullptr, 0);
    if (!size) {
        return fallback.empty() ? L""s : fallback.data();
    }
    KShimLib::string out(size, 0);
    GetEnvironmentVariableW(var.data(), const_cast<wchar_t *>(out.data()), size);
    out.resize(size - 1);
    return out;
}
