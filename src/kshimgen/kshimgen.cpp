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
#include "kshimgen.h"
#include "kshimdata.h"
#include "kshimgen_p.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include <cmrc/cmrc.hpp>
CMRC_DECLARE(KShimEmbeddeResource);

namespace {

std::filesystem::path normaliseApplicationName(const std::filesystem::path &app)
{
#ifdef _WIN32
    std::filesystem::path out = app;
    if (KShimLib::hasExecutableExtension(app)) {
        out.replace_extension(KShimLib::exeSuffixW);
    } else {
        out += KShimLib::exeSuffixW;
    }
    return out;
#else
    return app;
#endif
}

#ifndef __APPLE__
std::string normaliseArchitecture(const KShimLib::string_view &arch)
{
    std::string out(arch.size(), 0);
    std::transform(arch.cbegin(), arch.cend(), out.begin(), [](KShimLib::char_t c) {
        const auto code = static_cast<unsigned int>(c);
        return code < 128 ? static_cast<char>(std::tolower(static_cast<int>(code))) : '?';
    });
    if (out == "amd64" || out == "x64") {
        return "x86_64";
    }
    if (out == "x86" || out == "i386" || out == "i486" || out == "i586" || out == "i686") {
        return "x86_32";
    }
    if (out == "aarch64") {
        return "arm64";
    }
    if (out == "arm" || out.starts_with("armv7")) {
        return "arm32";
    }
    return out;
}

std::string availableArchitectures()
{
    std::string out = KSHIM_NATIVE_ARCHITECTURE;
    const auto filesystem = cmrc::KShimEmbeddeResource::get_filesystem();
    if (filesystem.exists("shims")) {
        for (const auto &entry : filesystem.iterate_directory("shims")) {
            out += ", " + entry.filename();
        }
    }
    return out;
}
#endif

std::vector<char> readBinary([[maybe_unused]] bool createGuiApplication,
                             const std::string &architecture)
{
    std::string name = "bin/kshim"s + std::string(KShimLib::exeSuffix);
#ifdef _WIN32
    if (createGuiApplication) {
        name = "bin/kshimgui"s + std::string(KShimLib::exeSuffix);
    }
#endif
    if (!architecture.empty()) {
        name = "shims/" + architecture + "/" + name;
    }
    const auto filesystem = cmrc::KShimEmbeddeResource::get_filesystem();
    const auto binary = filesystem.open(name);
    return std::vector<char>(binary.begin(), binary.end());
}

bool prepareOutput(const std::filesystem::path &name, const std::filesystem::path &target)
{
    std::error_code error;
    bool overwritesTarget = false;
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(name, error))) {
        overwritesTarget = target.is_absolute() && target.filename() == name.filename()
                && std::filesystem::equivalent(target.parent_path(),
                                               std::filesystem::absolute(name).parent_path(), error);
        if (!overwritesTarget
            && !std::filesystem::is_other(std::filesystem::status(name, error))
            && !std::filesystem::remove(name, error)) {
            kLog2(KLog::Type::Error) << "Failed to replace the symlink: " << name;
            return false;
        }
    } else {
        const auto resolved = (name.parent_path() / target).lexically_normal();
        overwritesTarget = std::filesystem::equivalent(name, resolved, error)
                && (target.is_absolute() || resolved != name.lexically_normal());
    }
    if (overwritesTarget) {
        kLog2(KLog::Type::Error) << "The shim would overwrite its target: " << target;
        return false;
    }
    return true;
}

bool writeBinary(const std::filesystem::path &name, const KShimData &shimData,
                 std::vector<char> &&dataOut)
{
#ifndef _WIN32
    KShimGenPrivate::patchBinary(dataOut, shimData.toPayload());
#else
    // we can't use shimData.appAbs() as it depends on the location of the current binary, which
    // atm is kshimgen
    auto src = shimData.app();
    if (!src.is_absolute()) {
        src = name.parent_path() / shimData.app();
    }
    src = KShimLib::findExecutable(src);
    if (src.empty()) {
        src = KShimLib::findInPath(shimData.app());
    }
#endif
    if (!prepareOutput(name, shimData.app())) {
        return false;
    }
    const auto &_name = name;
    {
        std::ofstream out(_name, std::ios::out | std::ios::binary);
        if (!out.is_open()) {
            kLog2(KLog::Type::Error) << "Failed to open out: " << name;
            return false;
        }
        out.write(dataOut.data(), static_cast<std::streamsize>(dataOut.size()));

        kLog << "Wrote: " << name << " " << out.tellp() << " bytes";
        out.close();
        if (!out) {
            kLog2(KLog::Type::Error) << "Failed to write: " << name;
            return false;
        }
    }

#ifndef _WIN32
    const auto mask = umask(0);
    umask(mask);
    chmod(name.string().data(), (S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH) & ~mask);
#ifdef __APPLE__
    const auto codesign = KShimLib::findInPath(std::filesystem::path(KShimLib::string("codesign")));
    const int result = KShimLib::run(KShimData(codesign), { "-s", "-", name.string() });
    if (result != 0) {
        kLog << "Faied to sign" << name.string() << "exit code:" << result;
        return false;
    }
#endif
#else
    KShimGenPrivate::setPayload(name, shimData.toPayload());
    KShimGenPrivate::updateIcon(src, name);
#endif
    return true;
}
}

bool KShimGen::createShim(const KShimLib::string_view &appName, const std::filesystem::path &target,
                          const ShimOptions &options)
{
    std::string arch;
#ifndef __APPLE__
    if (!options.architecture.empty()) {
        arch = normaliseArchitecture(options.architecture);
        if (arch == KSHIM_NATIVE_ARCHITECTURE) {
            arch.clear();
        } else if (!cmrc::KShimEmbeddeResource::get_filesystem().is_directory("shims/" + arch)) {
            kLog2(KLog::Type::Error) << "Unsupported architecture: " << options.architecture
                                     << ", available: " << availableArchitectures();
            return false;
        }
    }
#endif
    std::vector<std::pair<KShimLib::string_view, KShimLib::string_view>> env;
    env.reserve(options.env.size());
    for (const auto &e : options.env) {
        const auto pos = e.find('=');
        env.push_back({ e.substr(0, pos), e.substr(pos + 1) });
    }
    const auto outApp = normaliseApplicationName(appName);
    KShimData shimData;
    shimData.setApp(target);
    shimData.setArgs(options.args);
    shimData.setEnv(env);
    shimData.setEnvOverrideEnabled(options.enableEnvOverride);
    shimData.setKeepArgv0Enabled(options.keepArgv0);
    std::vector<char> binary = readBinary(options.createGuiApplication, arch);
    if (!binary.empty()) {
        return writeBinary(outApp, shimData, std::move(binary));
    }
    return false;
}

int KShimGen::main(const std::vector<KShimLib::string_view> &args)
{
    KShimLib::string_view target;
    KShimLib::string_view app;
    KShimLib::string_view architecture;
    std::vector<KShimLib::string_view> arguments;
    std::vector<KShimLib::string_view> env;
    bool gui = false;
    bool enableEnvOverride = false;
    bool keepArgv0 = false;

    auto help = [](const KShimLib::string_view &msg) {
        kLog2(KLog::Type::Error)
                << msg << "\n"
                << "--create shim target\t\t\tCreate a shim\n"
                << "--env key=val\t\t\t\tadditional environment varriables for the shim\n"
                << "--enable-env-override\t\t\twhether to allow overriding the target with "
                   "the env var KSHIM_shim\n"
                << "--keep-argv0\t\t\t\twhether to keep the original arg0 (emulates symlinks)\n"
#ifndef __APPLE__
                << "--arch arch\t\t\t\tthe architecture of the shim, available: "
                << availableArchitectures() << "\n"
#endif
#ifdef _WIN32
                << "--gui\t\t\t\t\tcreate a gui application (only supported on Windows)\n"
#endif
                << "-- arg1 arg2 arg3...\t\t\targuments that get passed to the target";
    };
    auto nextArg = [&](std::vector<KShimLib::string_view>::const_iterator &it,
                       const KShimLib::string_view &helpText) -> KShimLib::string_view {
        if (it != args.cend()) {
            return *it++;
        } else {
            help(helpText);
            exit(1);
        }
    };

    auto it = args.cbegin() + 1;
    while (it != args.cend()) {
        const auto arg = nextArg(it, ""_ks);
        if (arg == "--create"_ks) {
            const auto msg = "--create shim target"_ks;
            app = nextArg(it, msg);
            target = nextArg(it, msg);
        } else if (arg == "--env"_ks) {
            const auto var = nextArg(it, "--env key=val"_ks);
            const auto pos = var.find('=');
            if (pos == KShimLib::string_view::npos || pos == 0) {
                help("--env key=val"_ks);
                return 1;
            }
            env.push_back(var);
        } else if (arg == "--enable-env-override"_ks) {
            enableEnvOverride = true;
        } else if (arg == "--keep-argv0"_ks) {
            keepArgv0 = true;
        } else if (arg == "--"_ks) {
            while (it != args.cend()) {
                arguments.push_back(nextArg(it, ""_ks));
            }
            break;
#ifndef __APPLE__
        } else if (arg == "--arch"_ks) {
            architecture = nextArg(it, "--arch arch"_ks);
            if (architecture.empty()) {
                help("--arch arch"_ks);
                return 1;
            }
#endif
#ifdef _WIN32
        } else if (arg == "--gui"_ks) {
            gui = true;
#endif
        } else if (arg == "-h"_ks) {
            help(""_ks);
            return 0;
        } else {
            KShimLib::stringstream str;
            str << "Unknown arg " << arg;
            help(str.str());
            return 1;
        }
    }
    if (enableEnvOverride) {
        if (!env.empty()) {
            help("--enable-env-override and --env are mutual exclusive"_ks);
            return 1;
        }
        if (!arguments.empty()) {
            help("When using --enable-env-override it is not supported to provide extra args after --"_ks);
            return 1;
        }
    }
    if (!target.empty()) {
        return KShimGen::createShim(app, target,
                                    { .args = arguments,
                                      .env = env,
                                      .createGuiApplication = gui,
                                      .enableEnvOverride = enableEnvOverride,
                                      .keepArgv0 = keepArgv0,
                                      .architecture = architecture })
                ? 0
                : -1;
    }
    help(""_ks);
    return -1;
}
